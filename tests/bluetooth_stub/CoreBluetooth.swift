// Host-only transport double. The app target always uses Apple's CoreBluetooth.
import Foundation

public struct CBUUID: Hashable {
    public let value: String
    public init(string: String) { value = string.lowercased() }
}

public enum CBManagerState { case unknown, resetting, unsupported, unauthorized, poweredOff, poweredOn }
public enum CBCharacteristicWriteType { case withResponse }
public struct CBCharacteristicProperties: OptionSet {
    public let rawValue: UInt
    public init(rawValue: UInt) { self.rawValue = rawValue }
    public static let read = Self(rawValue: 1)
    public static let write = Self(rawValue: 2)
    public static let notify = Self(rawValue: 4)
    public static let indicate = Self(rawValue: 8)
}

public protocol CBCentralManagerDelegate: AnyObject {
    func centralManagerDidUpdateState(_ central: CBCentralManager)
    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral, advertisementData: [String: Any], rssi RSSI: NSNumber)
    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral)
    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?)
    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?)
}

public protocol CBPeripheralDelegate: AnyObject {
    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?)
    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?)
    func peripheral(_ peripheral: CBPeripheral, didUpdateNotificationStateFor characteristic: CBCharacteristic, error: Error?)
    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor characteristic: CBCharacteristic, error: Error?)
    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor characteristic: CBCharacteristic, error: Error?)
}

public final class CBCentralManager {
    public static var latest: CBCentralManager!
    public weak var delegate: CBCentralManagerDelegate?
    public var state: CBManagerState = .poweredOn
    public private(set) var scanCount = 0
    public private(set) var connectCount = 0
    public private(set) var cancelCount = 0

    public init(delegate: CBCentralManagerDelegate?, queue: DispatchQueue?) {
        self.delegate = delegate
        Self.latest = self
    }
    public func scanForPeripherals(withServices services: [CBUUID]?) { scanCount += 1 }
    public func stopScan() {}
    public func connect(_ peripheral: CBPeripheral) { connectCount += 1 }
    public func cancelPeripheralConnection(_ peripheral: CBPeripheral) { cancelCount += 1 }
}

public final class CBCharacteristic {
    public let uuid: CBUUID
    public let properties: CBCharacteristicProperties
    public var value: Data?
    public var isNotifying = false
    public init(uuid: CBUUID, properties: CBCharacteristicProperties) {
        self.uuid = uuid
        self.properties = properties
    }
}

public final class CBService {
    public let uuid: CBUUID
    public var characteristics: [CBCharacteristic]?
    public init(uuid: CBUUID, characteristics: [CBCharacteristic]) {
        self.uuid = uuid
        self.characteristics = characteristics
    }
}

public final class CBPeripheral: NSObject {
    public weak var delegate: CBPeripheralDelegate?
    public var services: [CBService]?
    public private(set) var writes: [Data] = []
    public func discoverServices(_ services: [CBUUID]?) {}
    public func discoverCharacteristics(_ characteristics: [CBUUID]?, for service: CBService) {}
    public func setNotifyValue(_ enabled: Bool, for characteristic: CBCharacteristic) { characteristic.isNotifying = enabled }
    public func readValue(for characteristic: CBCharacteristic) {}
    public func writeValue(_ data: Data, for characteristic: CBCharacteristic, type: CBCharacteristicWriteType) { writes.append(data) }
}
