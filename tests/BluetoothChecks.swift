import Foundation
import CoreBluetooth

@main
struct BluetoothChecks {
    @MainActor
    static func establish(_ client: TrolleyBluetooth, central: CBCentralManager, peripheral: CBPeripheral) {
        central.delegate!.centralManager(central, didDiscover: peripheral, advertisementData: [:], rssi: -40)
        central.delegate!.centralManager(central, didConnect: peripheral)
        let command = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.command), properties: .write)
        let result = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.result), properties: [.read, .indicate])
        let state = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.state), properties: [.read, .notify])
        let catalog = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.catalog), properties: .read)
        let service = CBService(uuid: CBUUID(string: TrolleyProtocol.service), characteristics: [command, result, state, catalog])
        peripheral.services = [service]
        peripheral.delegate!.peripheral(peripheral, didDiscoverServices: nil)
        peripheral.delegate!.peripheral(peripheral, didDiscoverCharacteristicsFor: service, error: nil)
        for characteristic in [result, state] {
            peripheral.delegate!.peripheral(peripheral, didUpdateNotificationStateFor: characteristic, error: nil)
        }
        state.value = Data([1, 1, 0, 0, 50, 100])
        catalog.value = Data([1, 1, 1] + Array("Basic".utf8) + [0])
        for characteristic in [state, catalog] {
            peripheral.delegate!.peripheral(peripheral, didUpdateValueFor: characteristic, error: nil)
        }
        precondition(client.ready && !client.searching)
    }

    @MainActor
    static func main() async throws {
        let client = TrolleyBluetooth()
        let central = CBCentralManager.latest!
        let peripheral = CBPeripheral()
        central.delegate!.centralManagerDidUpdateState(central)
        precondition(central.scanCount == 1 && client.searching)
        establish(client, central: central, peripheral: peripheral)

        client.set(.speed, to: 60)
        client.set(.speed, to: 70) // Unsent intent must not survive disconnect.
        precondition(peripheral.writes.count == 1)
        central.delegate!.centralManager(central, didDisconnectPeripheral: peripheral, error: nil)
        precondition(!client.ready && client.searching && client.state == nil)
        let firstMessage = client.message!.id
        precondition(client.message!.text.contains("Reconnecting"))
        try await Task.sleep(for: .milliseconds(1150))
        precondition(central.scanCount == 2)
        establish(client, central: central, peripheral: peripheral)
        precondition(peripheral.writes.count == 1 && client.value(for: .speed) == 0)

        central.delegate!.centralManager(central, didDisconnectPeripheral: peripheral, error: nil)
        let secondMessage = client.message!.id
        precondition(secondMessage != firstMessage)
        client.dismissMessage(firstMessage)
        precondition(client.message?.id == secondMessage)
        // The first notice's old expiry must not clear its replacement early.
        try await Task.sleep(for: .milliseconds(2150))
        precondition(client.message?.id == secondMessage && central.scanCount == 3)
        try await Task.sleep(for: .milliseconds(1100))
        precondition(client.message == nil)
        establish(client, central: central, peripheral: peripheral)

        // A write error used to block all subsequent automatic reconnects.
        client.set(.speed, to: -40)
        let command = peripheral.services![0].characteristics!.first { $0.uuid == CBUUID(string: TrolleyProtocol.command) }!
        peripheral.delegate!.peripheral(peripheral, didWriteValueFor: command, error: NSError(domain: "TestTransport", code: 1))
        precondition(central.cancelCount == 1 && !client.ready)
        central.delegate!.centralManager(central, didDisconnectPeripheral: peripheral, error: nil)
        try await Task.sleep(for: .milliseconds(1150))
        precondition(central.scanCount == 4)
        establish(client, central: central, peripheral: peripheral)
        precondition(peripheral.writes.count == 2 && client.value(for: .speed) == 0)

        // A failed reconnection also schedules another attempt.
        central.delegate!.centralManager(central, didDisconnectPeripheral: peripheral, error: nil)
        try await Task.sleep(for: .milliseconds(1150))
        central.delegate!.centralManager(central, didDiscover: peripheral, advertisementData: [:], rssi: -40)
        central.delegate!.centralManager(central, didFailToConnect: peripheral, error: nil)
        try await Task.sleep(for: .milliseconds(1150))
        precondition(central.scanCount == 6 && client.searching)
        establish(client, central: central, peripheral: peripheral)

        // Turning Bluetooth back on resumes scanning without user action.
        central.state = .poweredOff
        central.delegate!.centralManagerDidUpdateState(central)
        precondition(!client.ready && !client.searching)
        central.state = .poweredOn
        central.delegate!.centralManagerDidUpdateState(central)
        precondition(central.scanCount == 7 && client.searching)
        print("Bluetooth checks passed (automatic reconnect, write failures, radio recovery, no command replay, and three-second message replacement/expiry).")
    }
}
