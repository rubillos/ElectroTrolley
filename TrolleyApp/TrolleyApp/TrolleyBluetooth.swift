import Foundation
import Combine
import CoreBluetooth

@MainActor
final class TrolleyBluetooth: NSObject, ObservableObject {
    struct Message: Identifiable {
        let id = UUID()
        let text: String
    }

    @Published private(set) var ready = false
    @Published private(set) var searching = false
    @Published private(set) var status = "Starting Bluetooth…"
    @Published private(set) var themes: [TrolleyTheme] = []
    @Published private(set) var state: TrolleyState?
    @Published private(set) var message: Message?

    private var central: CBCentralManager!
    private var peripheral: CBPeripheral?
    private var attributes: [CBUUID: CBCharacteristic] = [:]
    private var subscribed: Set<CBUUID> = []
    private var deadline: DispatchWorkItem?
    private var sequence: UInt8 = 0
    private struct Command {
        let setting: TrolleyProtocol.Setting
        let value: Int
    }
    private struct Pending {
        let command: Command
        let sequence: UInt8
        var acknowledged = false
        var result: UInt8?
    }
    private var pending: Pending?
    private var queue: [Command] = []
    private var refreshing = false
    private var confirming: Command?
    private var scanning = false
    private var reconnect: DispatchWorkItem?
    private var disconnecting = false
    private var messageDismissal: Task<Void, Never>?

    override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: .main)
    }

    /// Display local intent until the final queued value has been confirmed.
    func value(for setting: TrolleyProtocol.Setting) -> Int {
        if setting == .auto {
            if let motion = queue.last(where: { $0.setting == .auto || $0.setting == .speed }) {
                return motion.setting == .speed ? 0 : motion.value
            }
            if let motion = pending?.command ?? confirming, motion.setting == .speed { return 0 }
        }
        if let command = queue.last(where: { $0.setting == setting }) { return command.value }
        if pending?.command.setting == setting { return pending!.command.value }
        if confirming?.setting == setting { return confirming!.value }
        return state?.value(for: setting) ?? 0
    }

    func set(_ setting: TrolleyProtocol.Setting, to value: Int) {
        guard ready else { return }
        let maximum = setting == .theme ? 255 : setting == .auto ? 1 : 100
        let value = setting == .speed ? max(-100, min(100, value)) : max(0, min(maximum, value))
        if setting == .theme, !themes.contains(where: { Int($0.id) == value }) { return }
        if let id = message?.id { dismissMessage(id) }
        // Manual speed supersedes an unsent Auto request. Explicitly enabling
        // or disabling Auto supersedes any unsent speed, too.
        if setting == .speed || setting == .auto {
            queue.removeAll { $0.setting == .auto || $0.setting == .speed }
        } else {
            queue.removeAll { $0.setting == setting }
        }
        queue.append(Command(setting: setting, value: value))
        objectWillChange.send()
        sendNext()
    }

    func dismissMessage(_ id: UUID) {
        guard message?.id == id else { return }
        messageDismissal?.cancel()
        messageDismissal = nil
        message = nil
    }

    private func showMessage(_ text: String) {
        messageDismissal?.cancel()
        let notice = Message(text: text)
        message = notice
        messageDismissal = Task { [weak self] in
            do { try await Task.sleep(for: .seconds(3)) }
            catch { return }
            self?.dismissMessage(notice.id)
        }
    }

    private func scan() {
        guard !disconnecting, !scanning, central.state == .poweredOn, peripheral == nil else { return }
        reconnect?.cancel(); reconnect = nil
        searching = true
        scanning = true
        status = "Finding your trolley…"
        central.scanForPeripherals(withServices: [CBUUID(string: TrolleyProtocol.service)])
    }

    private func armTimeout(_ seconds: Double, action: @escaping @MainActor () -> Void) {
        deadline?.cancel()
        let work = DispatchWorkItem { action() }
        deadline = work
        DispatchQueue.main.asyncAfter(deadline: .now() + seconds, execute: work)
    }

    private func fail(_ reason: String) {
        guard !disconnecting else { return }
        showMessage(reason)
        ready = false
        disconnecting = true
        pending = nil; queue = []; refreshing = false; confirming = nil
        deadline?.cancel()
        if let peripheral { central.cancelPeripheralConnection(peripheral) }
        else { clearConnection(); scheduleScan() }
    }

    private func clearConnection() {
        deadline?.cancel(); deadline = nil
        peripheral?.delegate = nil; peripheral = nil
        attributes = [:]; subscribed = []
        pending = nil; queue = []; refreshing = false; confirming = nil
        disconnecting = false; scanning = false; searching = false
        ready = false; state = nil; themes = []
    }

    private func scheduleScan() {
        reconnect?.cancel()
        guard central.state == .poweredOn else { return }
        searching = true
        status = "Finding your trolley…"
        let work = DispatchWorkItem { [weak self] in self?.scan() }
        reconnect = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 1, execute: work)
    }

    private func sendNext() {
        guard ready, pending == nil, !refreshing else { return }
        guard !queue.isEmpty else { objectWillChange.send(); return }
        guard let peripheral, let characteristic = attributes[CBUUID(string: TrolleyProtocol.command)] else { return }
        let command = queue.removeFirst()
        let currentSequence = sequence
        sequence &+= 1
        pending = Pending(command: command, sequence: currentSequence)
        peripheral.writeValue(TrolleyProtocol.packet(sequence: currentSequence, setting: command.setting, value: command.value),
                              for: characteristic, type: .withResponse)
        armTimeout(3) { [weak self] in
            self?.fail("The trolley did not confirm the setting. Reconnecting to read its current state.")
        }
        objectWillChange.send()
    }

    private func finishCommandIfPossible() {
        guard let pending, pending.acknowledged, let result = pending.result else { return }
        deadline?.cancel()
        self.pending = nil
        confirming = pending.command
        if result != 0 {
            queue = []
            showMessage(TrolleyProtocol.rejection(result))
        }
        // Read after both the ATT acknowledgement and application result.
        // Notifications may arrive first and must not end confirmation early.
        refreshing = true
        peripheral?.readValue(for: attributes[CBUUID(string: TrolleyProtocol.state)]!)
        armTimeout(3) { [weak self] in self?.fail("Unable to read the trolley's updated state.") }
        objectWillChange.send()
    }

    private func updateReady() {
        guard !ready, !disconnecting, subscribed.count == 2, !themes.isEmpty, let state else { return }
        guard themes.contains(where: { $0.id == state.theme }) else {
            fail("The current theme is missing from the trolley's catalog."); return
        }
        deadline?.cancel()
        ready = true
        searching = false
        status = "Connected"
        // Always adopt controller state. Reconnecting never sends saved motion.
    }
}

extension TrolleyBluetooth: @preconcurrency CBCentralManagerDelegate {
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        if central.state == .poweredOn { scan(); return }
        reconnect?.cancel()
        if peripheral != nil { showMessage("Disconnected from trolley.") }
        clearConnection(); scanning = false
        switch central.state {
        case .poweredOff: status = "Turn on Bluetooth to find your trolley."
        case .unauthorized: status = "Allow Bluetooth access in Settings to connect to your trolley."
        case .unsupported: status = "Bluetooth LE is unavailable. Connect using a physical iPhone."
        case .resetting: status = "Bluetooth is restarting…"
        default: status = "Starting Bluetooth…"
        }
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        guard scanning, self.peripheral == nil else { return }
        central.stopScan(); scanning = false
        self.peripheral = peripheral
        peripheral.delegate = self
        status = "Connecting to your trolley…"
        central.connect(peripheral)
        armTimeout(15) { [weak self] in self?.fail("Connection timed out. Trying to reconnect…") }
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        guard peripheral == self.peripheral, !disconnecting else { return }
        status = "Reading trolley controls…"
        peripheral.discoverServices([CBUUID(string: TrolleyProtocol.service)])
        armTimeout(10) { [weak self] in self?.fail("Unable to discover trolley controls. Check its firmware.") }
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        guard peripheral == self.peripheral else { return }
        if !disconnecting { showMessage(error?.localizedDescription ?? "Could not connect to the trolley. Retrying…") }
        clearConnection()
        scheduleScan()
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        guard peripheral == self.peripheral else { return }
        if !disconnecting { showMessage("Disconnected from trolley. Reconnecting…") }
        clearConnection()
        scheduleScan()
    }
}

extension TrolleyBluetooth: @preconcurrency CBPeripheralDelegate {
    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard peripheral == self.peripheral, !disconnecting else { return }
        guard error == nil, let service = peripheral.services?.first(where: { $0.uuid == CBUUID(string: TrolleyProtocol.service) }) else {
            fail("The trolley Bluetooth service is unavailable."); return
        }
        peripheral.discoverCharacteristics([TrolleyProtocol.command, TrolleyProtocol.result, TrolleyProtocol.state, TrolleyProtocol.catalog].map { CBUUID(string: $0) }, for: service)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard peripheral == self.peripheral, !disconnecting else { return }
        guard error == nil else { fail("Unable to discover trolley controls."); return }
        for characteristic in service.characteristics ?? [] { attributes[characteristic.uuid] = characteristic }
        let required: [(String, CBCharacteristicProperties)] = [
            (TrolleyProtocol.command, .write), (TrolleyProtocol.result, [.read, .indicate]),
            (TrolleyProtocol.state, [.read, .notify]), (TrolleyProtocol.catalog, .read)
        ]
        guard required.allSatisfy({ attributes[CBUUID(string: $0.0)]?.properties.contains($0.1) == true }) else {
            fail("Required Bluetooth controls are missing. Update the trolley firmware."); return
        }
        for uuid in [TrolleyProtocol.result, TrolleyProtocol.state] {
            peripheral.setNotifyValue(true, for: attributes[CBUUID(string: uuid)]!)
        }
        for uuid in [TrolleyProtocol.state, TrolleyProtocol.catalog] {
            peripheral.readValue(for: attributes[CBUUID(string: uuid)]!)
        }
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?) {
        guard peripheral == self.peripheral, !disconnecting else { return }
        guard error == nil, characteristic.isNotifying else { fail("Unable to subscribe to trolley updates."); return }
        subscribed.insert(characteristic.uuid)
        updateReady()
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?) {
        guard peripheral == self.peripheral, !disconnecting, characteristic.uuid == CBUUID(string: TrolleyProtocol.command), pending != nil else { return }
        guard error == nil else { fail("The setting could not be sent: \(error!.localizedDescription)"); return }
        pending?.acknowledged = true
        finishCommandIfPossible()
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?) {
        guard peripheral == self.peripheral, !disconnecting else { return }
        guard error == nil, let data = characteristic.value else { fail("Unable to read trolley data."); return }
        do {
            switch characteristic.uuid {
            case CBUUID(string: TrolleyProtocol.state):
                state = try TrolleyState(data: data)
                if !themes.isEmpty, !themes.contains(where: { $0.id == state?.theme }) {
                    throw TrolleyProtocolError.invalid("The trolley reported a theme outside its catalog.")
                }
                if refreshing {
                    refreshing = false
                    confirming = nil
                    deadline?.cancel()
                    sendNext()
                }
            case CBUUID(string: TrolleyProtocol.catalog):
                themes = try TrolleyTheme.decodeCatalog(data)
            case CBUUID(string: TrolleyProtocol.result):
                let result = try TrolleyResult(data: data)
                if let pending, result.sequence == pending.sequence, result.setting == pending.command.setting.rawValue, result.status != 255 {
                    self.pending?.result = result.status
                    finishCommandIfPossible()
                }
            default: return
            }
            updateReady()
        } catch { fail(error.localizedDescription) }
    }
}
