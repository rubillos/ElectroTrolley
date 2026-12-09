import Foundation

@main
struct ProtocolChecks {
    static func rejects(_ action: () throws -> Void) {
        do { try action(); preconditionFailure("Invalid data was accepted") }
        catch {}
    }

    static func main() throws {
        let directory = URL(fileURLWithPath: CommandLine.arguments[1])
        let catalog = try TrolleyTheme.decodeCatalog(Data(contentsOf: directory.appendingPathComponent("catalog.bin")))
        precondition(catalog.count == 11 && catalog[0].name == "Basic")
        precondition(catalog[1].id == 8 && catalog[1].name == "Emergency")
        precondition(catalog.last?.id == 9 && catalog.last?.name == "Winter Bells")
        precondition(catalog.first { $0.id == 10 }?.name == "Sugar Plum")
        precondition(catalog.first { $0.id == 11 }?.name == "Northern Lights")
        precondition(catalog.map(\.name) == catalog.map(\.name).sorted())
        let stateData = try Data(contentsOf: directory.appendingPathComponent("state.bin"))
        let state = try TrolleyState(data: stateData)
        precondition(state.theme == 4 && !state.automatic && state.speed == -50 && state.lighting == 50 && state.volume == 100)

        // Future catalogs are supplied entirely by firmware, including arbitrary IDs and Unicode.
        let futureCatalog = Data([1, 1, 200] + Array("New 🚋".utf8) + [0])
        let future = try TrolleyTheme.decodeCatalog(futureCatalog)
        precondition(future[0].id == 200 && future[0].name == "New 🚋")
        for invalid: [UInt8] in [[], [1], [2, 1, 1, 65, 0], [1, 0], [1, 1, 1, 0],
                                  [1, 1, 1, 65], [1, 1, 1, 255, 0], [1, 1, 1, 65, 0, 9],
                                  [1, 2, 1, 65, 0, 1, 66, 0]] {
            rejects { _ = try TrolleyTheme.decodeCatalog(Data(invalid)) }
        }
        rejects { _ = try TrolleyTheme.decodeCatalog(Data(repeating: 1, count: 513)) }
        for count in 0..<6 {
            rejects { _ = try TrolleyState(data: stateData.prefix(count)) }
        }
        for (offset, invalid) in [(0, 2), (2, 2), (3, 101), (3, 155), (4, 101), (5, 255)] {
            var bytes = Array(stateData)
            bytes[offset] = UInt8(invalid)
            rejects { _ = try TrolleyState(data: Data(bytes)) }
        }
        for speed in [-100, -1, 0, 1, 100] {
            let bytes: [UInt8] = [1, 1, 1, UInt8(truncatingIfNeeded: speed), 0, 0]
            let decoded = try TrolleyState(data: Data(bytes))
            precondition(decoded.speed == speed && decoded.automatic && decoded.lighting == 0 && decoded.volume == 0)
        }

        let result = try TrolleyResult(data: Data([1, 255, 3, 0]))
        precondition(result.sequence == 255 && result.setting == 3 && result.status == 0)
        rejects { _ = try TrolleyResult(data: Data([1, 0, 3])) }
        let pwmFailure = try TrolleyResult(data: Data([1, 0, 8, 7]))
        precondition(pwmFailure.status == 7)
        rejects { _ = try TrolleyResult(data: Data([1, 0, 3, 8])) }
        rejects { _ = try TrolleyResult(data: Data([2, 0, 3, 0])) }

        let motor = try TrolleyMotorSettings(data: Data(contentsOf: directory.appendingPathComponent("motor.bin")))
        precondition(motor.minimum == 12 && motor.maximum == 88 && motor.pwmIndex == 5 && motor.defaultSpeed == 37)
        precondition(motor.value(for: .minMotorSpeed) == 12 && motor.value(for: .maxMotorSpeed) == 88)
        precondition(motor.value(for: .defaultSpeed) == 37 && TrolleyMotorSettings.defaultValue(for: .defaultSpeed) == 5)
        precondition(motor.supportsDefaultSpeed)
        let earlierMotor = try TrolleyMotorSettings(data: Data([1, 30, 75, 2]))
        precondition(!earlierMotor.supportsDefaultSpeed && earlierMotor.defaultSpeed == 5)
        let frequencyBytes = Array(try Data(contentsOf: directory.appendingPathComponent("frequencies.bin")))
        let frequencies = stride(from: 0, to: frequencyBytes.count, by: 2).map {
            Int(frequencyBytes[$0]) | Int(frequencyBytes[$0 + 1]) << 8
        }
        precondition(frequencies == TrolleyMotorSettings.pwmFrequencies)
        for invalid: [UInt8] in [[], [1, 30, 75], [1, 30, 75, 2, 5, 0],
                                  [2, 30, 75, 2, 5], [1, 75, 75, 2, 5], [1, 76, 75, 2, 5],
                                  [1, 0, 101, 2, 5], [1, 30, 75, 6, 5], [1, 30, 75, 2, 4], [1, 30, 75, 2, 51]] {
            rejects { _ = try TrolleyMotorSettings(data: Data(invalid)) }
        }
        for index in TrolleyMotorSettings.pwmFrequencies.indices {
            let limits = try TrolleyMotorSettings(data: Data([1, 0, 100, UInt8(index), 5]))
            precondition(limits.minimum < limits.maximum && limits.pwmIndex == index)
        }

        // Each active side devotes 75% of travel to 0...30 and its last 25% to 30...100.
        for position in [-10.0, -5, 0, 5, 10] {
            precondition(SpeedSliderScale.speed(at: position) == 0)
        }
        for (position, speed) in [(-100.0, -100), (-88.75, -65), (-77.5, -30), (-43.75, -15), (-21.25, -5), (-12.25, -1),
                                   (12.25, 1), (21.25, 5), (43.75, 15), (77.5, 30), (88.75, 65), (100, 100)] {
            precondition(SpeedSliderScale.speed(at: position) == speed)
            precondition(abs(SpeedSliderScale.position(for: speed) - position) < 0.000001)
        }
        // Readback and release center a stop, and never move a nonzero preset into the zero zone.
        precondition(SpeedSliderScale.position(for: 0) == 0)
        for speed in -100...100 {
            let position = SpeedSliderScale.position(for: speed)
            precondition(SpeedSliderScale.speed(at: position) == speed)
            precondition(speed == 0 || abs(position) > SpeedSliderScale.centerLimit)
        }
        let mappedSpeeds = (-1000...1000).map { SpeedSliderScale.speed(at: Double($0) / 10) }
        precondition(mappedSpeeds == mappedSpeeds.sorted())
        precondition(SpeedSliderScale.speed(at: -150) == -100)
        precondition(SpeedSliderScale.speed(at: 150) == 100)
        precondition(SpeedSliderScale.position(for: -150) == -100)
        precondition(SpeedSliderScale.position(for: 150) == 100)

        var detent = SpeedDetent()
        precondition(detent.apply(100) == 100)
        precondition(detent.apply(5) == 5)
        precondition(detent.apply(4) == 0)
        precondition(detent.apply(-7) == 0)
        precondition(detent.apply(-8) == 0)
        precondition(detent.apply(-9) == -9)
        precondition(detent.apply(-4) == 0)
        precondition(detent.apply(8) == 0)
        precondition(detent.apply(9) == 9)
        precondition(detent.apply(-150) == -100)
        precondition(detent.apply(150) == 100)

        var packets = Data()
        var sequence: UInt8 = 254
        for speed in [-100, -1, 0, 1, 100] {
            packets.append(TrolleyProtocol.packet(sequence: sequence, setting: .speed, value: speed))
            sequence &+= 1
        }
        precondition(Array(packets.prefix(4)) == [1, 254, 3, 156])
        precondition(packets[9] == 0) // sequence wraps on the third packet
        let motorCommands: [(TrolleyProtocol.Setting, Int)] = [(.minMotorSpeed, 12), (.maxMotorSpeed, 88), (.motorPWM, 5), (.defaultSpeed, 37)]
        for (setting, value) in motorCommands {
            packets.append(TrolleyProtocol.packet(sequence: sequence, setting: setting, value: value))
            sequence &+= 1
        }
        try packets.write(to: directory.appendingPathComponent("commands.bin"))
        print("Swift protocol checks passed (catalog, signed speed, motor limits/PWM, malformed data, iOS center zone, and simulator sticky zero).")
    }
}
