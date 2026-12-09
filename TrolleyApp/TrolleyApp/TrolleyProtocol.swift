import Foundation

enum TrolleyProtocol {
    static let version: UInt8 = 1
    static let service = "d7b10000-6e89-4b4a-a2c4-3f9049e62410"
    static let command = "d7b10001-6e89-4b4a-a2c4-3f9049e62410"
    static let result = "d7b10002-6e89-4b4a-a2c4-3f9049e62410"
    static let state = "d7b10003-6e89-4b4a-a2c4-3f9049e62410"
    static let catalog = "d7b10004-6e89-4b4a-a2c4-3f9049e62410"
    static let motorSettings = "d7b10005-6e89-4b4a-a2c4-3f9049e62410"

    enum Setting: UInt8, CaseIterable {
        case theme = 1, auto, speed, lighting, volume, minMotorSpeed, maxMotorSpeed, motorPWM, defaultSpeed

        var isMotorSetting: Bool {
            self == .minMotorSpeed || self == .maxMotorSpeed || self == .motorPWM || self == .defaultSpeed
        }
    }

    static func packet(sequence: UInt8, setting: Setting, value: Int) -> Data {
        Data([version, sequence, setting.rawValue, UInt8(truncatingIfNeeded: value)])
    }

    static func rejection(_ status: UInt8) -> String {
        switch status {
        case 1: "Unsupported Bluetooth protocol version."
        case 2: "The trolley does not recognize this control."
        case 3: "Invalid command length."
        case 4: "The setting is out of range."
        case 5: "That theme is unavailable."
        case 6: "The trolley is busy. Try the control again."
        case 7: "The trolley could not change its motor PWM frequency."
        default: "Unexpected command result (\(status))."
        }
    }
}

enum TrolleyProtocolError: LocalizedError {
    case invalid(String)
    var errorDescription: String? {
        switch self { case .invalid(let message): message }
    }
}

struct TrolleyTheme: Identifiable, Equatable {
    let id: UInt8
    let name: String

    static func decodeCatalog(_ data: Data) throws -> [Self] {
        let bytes = Array(data)
        guard bytes.count >= 2, bytes.count <= 512, bytes[0] == TrolleyProtocol.version, bytes[1] > 0 else {
            throw TrolleyProtocolError.invalid("Unsupported or incomplete theme catalog.")
        }
        var offset = 2
        var themes: [Self] = []
        for _ in 0..<Int(bytes[1]) {
            guard offset + 1 < bytes.count,
                  let end = bytes[(offset + 1)...].firstIndex(of: 0),
                  let name = String(bytes: bytes[(offset + 1)..<end], encoding: .utf8),
                  !name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty else {
                throw TrolleyProtocolError.invalid("Invalid theme in the trolley catalog.")
            }
            themes.append(Self(id: bytes[offset], name: name))
            offset = end + 1
        }
        guard offset == bytes.count, Set(themes.map(\.id)).count == themes.count else {
            throw TrolleyProtocolError.invalid("Invalid theme catalog length or duplicate theme IDs.")
        }
        return themes
    }
}

struct TrolleyState: Equatable {
    let theme: UInt8
    let automatic: Bool
    let speed: Int
    let lighting: Int
    let volume: Int

    init(data: Data) throws {
        let bytes = Array(data)
        guard bytes.count == 6, bytes[0] == TrolleyProtocol.version else {
            throw TrolleyProtocolError.invalid("Unsupported trolley state. Update the app and firmware together.")
        }
        let signedSpeed = Int(Int8(bitPattern: bytes[3]))
        guard bytes[2] <= 1, (-100...100).contains(signedSpeed), bytes[4] <= 100, bytes[5] <= 100 else {
            throw TrolleyProtocolError.invalid("The trolley reported invalid control values.")
        }
        theme = bytes[1]
        automatic = bytes[2] != 0
        speed = signedSpeed
        lighting = Int(bytes[4])
        volume = Int(bytes[5])
    }

    func value(for setting: TrolleyProtocol.Setting) -> Int {
        switch setting {
        case .theme: Int(theme)
        case .auto: automatic ? 1 : 0
        case .speed: speed
        case .lighting: lighting
        case .volume: volume
        case .minMotorSpeed, .maxMotorSpeed, .motorPWM, .defaultSpeed: TrolleyMotorSettings.defaultValue(for: setting)
        }
    }
}

struct TrolleyResult {
    let sequence: UInt8
    let setting: UInt8
    let status: UInt8

    init(data: Data) throws {
        let bytes = Array(data)
        guard bytes.count == 4, bytes[0] == TrolleyProtocol.version,
              bytes[3] <= 7 || bytes[3] == 255 else {
            throw TrolleyProtocolError.invalid("Invalid trolley command confirmation.")
        }
        sequence = bytes[1]
        setting = bytes[2]
        status = bytes[3]
    }
}

struct TrolleyMotorSettings: Equatable {
    static let pwmFrequencies = [50, 100, 500, 1000, 2500, 5000]

    let minimum: Int
    let maximum: Int
    let pwmIndex: Int
    let defaultSpeed: Int
    let supportsDefaultSpeed: Bool

    init(data: Data) throws {
        let bytes = Array(data)
        guard (bytes.count == 4 || bytes.count == 5), bytes[0] == TrolleyProtocol.version,
              bytes[1] < bytes[2], bytes[2] <= 100,
              Int(bytes[3]) < Self.pwmFrequencies.count else {
            throw TrolleyProtocolError.invalid("The trolley reported invalid motor settings.")
        }
        let defaultSpeed = bytes.count == 5 ? Int(bytes[4]) : 5
        guard (5...50).contains(defaultSpeed) else {
            throw TrolleyProtocolError.invalid("The trolley reported an invalid Default Speed.")
        }
        minimum = Int(bytes[1])
        maximum = Int(bytes[2])
        pwmIndex = Int(bytes[3])
        self.defaultSpeed = defaultSpeed
        supportsDefaultSpeed = bytes.count == 5
    }

    func value(for setting: TrolleyProtocol.Setting) -> Int {
        switch setting {
        case .minMotorSpeed: minimum
        case .maxMotorSpeed: maximum
        case .motorPWM: pwmIndex
        case .defaultSpeed: defaultSpeed
        default: 0
        }
    }

    static func defaultValue(for setting: TrolleyProtocol.Setting) -> Int {
        switch setting {
        case .minMotorSpeed: 30
        case .maxMotorSpeed: 75
        case .motorPWM: 2
        case .defaultSpeed: 5
        default: 0
        }
    }
}

enum SpeedSliderScale {
    // Positions use -100...100, so ±10 occupies 10% of the full slider travel.
    static let centerLimit = 10.0
    static let slowTravelFraction = 0.75
    static let slowSpeedLimit = 30.0

    static func speed(at position: Double) -> Int {
        let position = max(-100, min(100, position))
        let travel = max(0, abs(position) - centerLimit) / (100 - centerLimit)
        let magnitude = travel <= slowTravelFraction
            ? travel / slowTravelFraction * slowSpeedLimit
            : slowSpeedLimit + (travel - slowTravelFraction) / (1 - slowTravelFraction) * (100 - slowSpeedLimit)
        let speed = Int(magnitude.rounded())
        return position < 0 ? -speed : speed
    }

    static func position(for speed: Int) -> Double {
        let speed = max(-100, min(100, speed))
        guard speed != 0 else { return 0 }
        let speedMagnitude = Double(abs(speed))
        let travel = speedMagnitude <= slowSpeedLimit
            ? speedMagnitude / slowSpeedLimit * slowTravelFraction
            : slowTravelFraction + (speedMagnitude - slowSpeedLimit) / (100 - slowSpeedLimit) * (1 - slowTravelFraction)
        let magnitude = centerLimit + travel * (100 - centerLimit)
        return speed < 0 ? -magnitude : magnitude
    }
}

struct SpeedDetent {
    private(set) var atCenter = false

    mutating func apply(_ proposed: Double) -> Int {
        let value = max(-100, min(100, Int(proposed.rounded())))
        // Hold at zero until the thumb leaves the wider release zone.
        let threshold = atCenter ? 8 : 4
        atCenter = abs(value) <= threshold
        return atCenter ? 0 : value
    }
}
