import Foundation
import CoreBluetooth

@main
struct BluetoothChecks {
    @MainActor
    static func establish(_ client: TrolleyBluetooth, central: CBCentralManager, peripheral: CBPeripheral,
                          withMotorSettings: Bool = true) {
        central.delegate!.centralManager(central, didDiscover: peripheral, advertisementData: [:], rssi: -40)
        central.delegate!.centralManager(central, didConnect: peripheral)
        let command = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.command), properties: .write)
        let result = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.result), properties: [.read, .indicate])
        let state = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.state), properties: [.read, .notify])
        let catalog = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.catalog), properties: .read)
        let motor = CBCharacteristic(uuid: CBUUID(string: TrolleyProtocol.motorSettings), properties: [.read, .notify])
        let service = CBService(uuid: CBUUID(string: TrolleyProtocol.service),
                                characteristics: [command, result, state, catalog] + (withMotorSettings ? [motor] : []))
        peripheral.services = [service]
        peripheral.delegate!.peripheral(peripheral, didDiscoverServices: nil)
        peripheral.delegate!.peripheral(peripheral, didDiscoverCharacteristicsFor: service, error: nil)
        for characteristic in [result, state] + (withMotorSettings ? [motor] : []) {
            peripheral.delegate!.peripheral(peripheral, didUpdateNotificationStateFor: characteristic, error: nil)
        }
        state.value = Data([1, 1, 0, 0, 50, 100])
        catalog.value = Data([1, 1, 1] + Array("Basic".utf8) + [0])
        for characteristic in [state, catalog] {
            peripheral.delegate!.peripheral(peripheral, didUpdateValueFor: characteristic, error: nil)
        }
        if withMotorSettings {
            precondition(!client.ready)
            motor.value = Data([1, 30, 75, 2, 5])
            peripheral.delegate!.peripheral(peripheral, didUpdateValueFor: motor, error: nil)
        }
        precondition(client.ready && !client.searching)
    }

    @MainActor
    static func checkMotorSettings() async throws {
        let client = TrolleyBluetooth()
        let central = CBCentralManager.latest!
        let peripheral = CBPeripheral()
        central.delegate!.centralManagerDidUpdateState(central)
        establish(client, central: central, peripheral: peripheral)
        let characteristics = peripheral.services![0].characteristics!
        let command = characteristics.first { $0.uuid == CBUUID(string: TrolleyProtocol.command) }!
        let result = characteristics.first { $0.uuid == CBUUID(string: TrolleyProtocol.result) }!
        let state = characteristics.first { $0.uuid == CBUUID(string: TrolleyProtocol.state) }!
        let motor = characteristics.first { $0.uuid == CBUUID(string: TrolleyProtocol.motorSettings) }!

        func complete(minimum: UInt8, maximum: UInt8, pwm: UInt8 = 2, defaultSpeed: UInt8 = 5,
                      speed: Int = 0, status: UInt8 = 0) {
            let packet = peripheral.writes.last!
            let count = peripheral.writes.count
            result.value = Data([1, packet[1], packet[2], status])
            peripheral.delegate!.peripheral(peripheral, didUpdateValueFor: result, error: nil)
            precondition(peripheral.writes.count == count) // Application result alone is insufficient.
            peripheral.delegate!.peripheral(peripheral, didWriteValueFor: command, error: nil)
            state.value = Data([1, 1, 0, UInt8(truncatingIfNeeded: speed), 50, 100])
            peripheral.delegate!.peripheral(peripheral, didUpdateValueFor: state, error: nil)
            precondition(peripheral.writes.count == count) // Both readbacks must finish.
            motor.value = Data([1, minimum, maximum, pwm, defaultSpeed])
            peripheral.delegate!.peripheral(peripheral, didUpdateValueFor: motor, error: nil)
            precondition(client.motorSettings!.minimum < client.motorSettings!.maximum)
        }
        func expect(_ setting: TrolleyProtocol.Setting, _ value: UInt8) {
            let packet = peripheral.writes.last!
            precondition(packet[2] == setting.rawValue && packet[3] == value)
        }

        // Rapid edits/coalescing must lower minimum before a maximum below the old minimum.
        client.set(.lighting, to: 60)
        client.set(.minMotorSpeed, to: 10)
        client.set(.maxMotorSpeed, to: 20)
        client.set(.minMotorSpeed, to: 15)
        precondition(client.value(for: .minMotorSpeed) == 15 && client.value(for: .maxMotorSpeed) == 20)
        complete(minimum: 30, maximum: 75)
        expect(.minMotorSpeed, 15)
        complete(minimum: 15, maximum: 75)
        expect(.maxMotorSpeed, 20)
        complete(minimum: 15, maximum: 20)

        // The mirrored transition must raise maximum before raising minimum past the old maximum.
        client.set(.lighting, to: 70)
        client.set(.maxMotorSpeed, to: 90)
        client.set(.minMotorSpeed, to: 80)
        client.set(.maxMotorSpeed, to: 85)
        complete(minimum: 15, maximum: 20)
        expect(.maxMotorSpeed, 85)
        complete(minimum: 15, maximum: 85)
        expect(.minMotorSpeed, 80)
        complete(minimum: 80, maximum: 85)

        client.set(.minMotorSpeed, to: 200)
        expect(.minMotorSpeed, 84)
        client.set(.maxMotorSpeed, to: -100)
        precondition(client.value(for: .minMotorSpeed) == 84 && client.value(for: .maxMotorSpeed) == 85)
        complete(minimum: 84, maximum: 85)
        complete(minimum: 84, maximum: 85)
        for index in TrolleyMotorSettings.pwmFrequencies.indices {
            client.set(.motorPWM, to: index)
            expect(.motorPWM, UInt8(index))
            complete(minimum: 84, maximum: 85, pwm: UInt8(index))
        }

        client.set(.defaultSpeed, to: -100)
        expect(.defaultSpeed, 5)
        client.set(.defaultSpeed, to: 100)
        precondition(client.value(for: .defaultSpeed) == 50)
        complete(minimum: 84, maximum: 85, pwm: 5)
        expect(.defaultSpeed, 50)
        complete(minimum: 84, maximum: 85, pwm: 5, defaultSpeed: 50)
        client.set(.speed, to: -client.value(for: .defaultSpeed))
        expect(.speed, UInt8(truncatingIfNeeded: -50))
        complete(minimum: 84, maximum: 85, pwm: 5, defaultSpeed: 50, speed: -50)
        client.set(.defaultSpeed, to: 17)
        complete(minimum: 84, maximum: 85, pwm: 5, defaultSpeed: 17, speed: -50)
        precondition(client.value(for: .speed) == -50 && client.value(for: .defaultSpeed) == 17)
        client.set(.speed, to: client.value(for: .defaultSpeed))
        expect(.speed, 17)
        complete(minimum: 84, maximum: 85, pwm: 5, defaultSpeed: 17, speed: 17)

        client.set(.motorPWM, to: 0)
        client.set(.minMotorSpeed, to: 1)
        let beforeRejection = peripheral.writes.count
        complete(minimum: 84, maximum: 85, pwm: 5, defaultSpeed: 17, speed: 17, status: 7)
        precondition(peripheral.writes.count == beforeRejection && client.ready)
        precondition(client.value(for: .motorPWM) == 5 && client.value(for: .minMotorSpeed) == 84)
        precondition(client.message!.text.contains("PWM"))

        client.set(.motorPWM, to: 0)
        client.set(.minMotorSpeed, to: 1)
        let count = peripheral.writes.count
        central.delegate!.centralManager(central, didDisconnectPeripheral: peripheral, error: nil)
        precondition(client.motorSettings == nil)
        try await Task.sleep(for: .milliseconds(1150))
        establish(client, central: central, peripheral: peripheral)
        precondition(peripheral.writes.count == count && client.value(for: .minMotorSpeed) == 30)
        precondition(client.value(for: .motorPWM) == 2 && client.value(for: .defaultSpeed) == 5)

        // Existing firmware without the added characteristic still exposes its original controls.
        let legacy = TrolleyBluetooth()
        let legacyCentral = CBCentralManager.latest!
        let legacyPeripheral = CBPeripheral()
        legacyCentral.delegate!.centralManagerDidUpdateState(legacyCentral)
        establish(legacy, central: legacyCentral, peripheral: legacyPeripheral, withMotorSettings: false)
        legacy.set(.motorPWM, to: 5)
        precondition(legacy.ready && legacy.motorSettings == nil && legacyPeripheral.writes.isEmpty)

        // Earlier motor-setting firmware remains usable with its fixed 5% button preset.
        let earlier = TrolleyBluetooth()
        let earlierCentral = CBCentralManager.latest!
        let earlierPeripheral = CBPeripheral()
        earlierCentral.delegate!.centralManagerDidUpdateState(earlierCentral)
        establish(earlier, central: earlierCentral, peripheral: earlierPeripheral)
        let earlierMotor = earlierPeripheral.services![0].characteristics!.first {
            $0.uuid == CBUUID(string: TrolleyProtocol.motorSettings)
        }!
        earlierMotor.value = Data([1, 30, 75, 2])
        earlierPeripheral.delegate!.peripheral(earlierPeripheral, didUpdateValueFor: earlierMotor, error: nil)
        earlier.set(.defaultSpeed, to: 50)
        precondition(earlier.ready && earlier.value(for: .defaultSpeed) == 5 && earlierPeripheral.writes.isEmpty)
    }

    @MainActor
    static func main() async throws {
        try await checkMotorSettings()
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
        print("Bluetooth checks passed (motor settings/readback/limit ordering, automatic reconnect, write failures, radio recovery, no command replay, and message replacement/expiry).")
    }
}
