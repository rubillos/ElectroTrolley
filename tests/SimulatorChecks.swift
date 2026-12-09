import Foundation

@main struct SimulatorChecks {
    @MainActor static func main() throws {
        func advance(_ trolley: TrolleySimulation, seconds: Double) {
            for _ in 0..<Int(seconds * 30) { trolley.advance(by: 1.0 / 30) }
        }
        let trolley = TrolleySimulation(defaults: nil)
        precondition(trolley.theme == .basic && !trolley.automatic && trolley.speed == 0)
        precondition(trolley.lighting == 50 && trolley.volume == 100)
        precondition(trolley.lights.upper.count == 16 && trolley.lights.lower.count == 24)
        precondition(trolley.lights.lower.allSatisfy { $0.whiteChannel > 0 && $0.red == 0 && $0.green == 0 && $0.blue == 0 })
        let warm = LampColor.warmWhite.lit(at: 50).displayRGB
        precondition(warm.red > warm.green && warm.green > warm.blue)
        let rgbWhite = LampColor.white.lit(at: 50).displayRGB
        precondition(rgbWhite.red == rgbWhite.green && rgbWhite.green == rgbWhite.blue)
        let mixed = LampColor.red.mixed(with: .warmWhite, amount: 0.5)
        precondition(mixed.red == 0.5 && mixed.whiteChannel == 0.5 && mixed.green == 0 && mixed.blue == 0)
        precondition(LampColor.warmWhite.lit(at: 0) == .black)
        trolley.set(.speed, to: 100)
        precondition(trolley.takeSounds() == ["ding-2.wav"])
        trolley.advance(by: 0.1)
        precondition(trolley.motorSpeed == 5 && trolley.speed == 100)
        advance(trolley, seconds: 2)
        precondition(trolley.motorSpeed == 75)
        precondition(trolley.lights.front.whiteChannel > 0 && trolley.lights.rear.whiteChannel == 0)
        trolley.set(.speed, to: -100)
        precondition(trolley.takeSounds() == ["ding-2.wav"])
        var previous = trolley.motorSpeed
        for _ in 0..<100 {
            trolley.advance(by: 1.0 / 30)
            precondition(abs(trolley.motorSpeed - previous) <= 50.0 / 30 + 0.00001)
            previous = trolley.motorSpeed
        }
        precondition(trolley.motorSpeed == -75)
        trolley.set(.speed, to: 0)
        precondition(trolley.takeSounds() == ["ding-1.wav"])
        precondition(trolley.motorSpeed == -75)
        advance(trolley, seconds: 2)
        precondition(trolley.motorSpeed == 0 && trolley.boardingRemaining > 0)

        // Passenger shadows start transparent and fade smoothly back to the
        // unmodified interior before the five-second boarding animation ends.
        precondition(PassengerAnimation.opacity(elapsed: 0, remaining: 5) == 0)
        precondition(PassengerAnimation.opacity(elapsed: 5, remaining: 0) == 0)
        precondition(PassengerAnimation.opacity(elapsed: 0.2, remaining: 5) == 1)
        precondition(PassengerAnimation.opacity(elapsed: 5, remaining: 0.2) == 1)
        precondition(PassengerAnimation.opacity(elapsed: 0.1, remaining: 5) == 0.5)
        precondition(PassengerAnimation.opacity(elapsed: 5, remaining: 0.1) == 0.5)
        let boarding = TrolleySimulation(defaults: nil)
        let normalInterior = boarding.lights.lower
        let normalWhite = normalInterior[0].whiteChannel
        boarding.set(.speed, to: 50)
        advance(boarding, seconds: 2)
        boarding.set(.speed, to: 0)
        while boarding.moving { boarding.advance(by: 0.01) }
        precondition(boarding.boardingRemaining == 5 && boarding.lights.lower == normalInterior)
        boarding.advance(by: 0.05)
        let firstShadow = boarding.lights.lower.map(\.whiteChannel).min()!
        precondition(firstShadow > normalWhite * 0.5 && firstShadow < normalWhite)
        boarding.advance(by: 0.1)
        boarding.advance(by: 0.1)
        precondition(boarding.lights.lower.map(\.whiteChannel).min()! < firstShadow)
        while boarding.boardingRemaining > 0.011 { boarding.advance(by: 0.01) }
        let lastFrame = boarding.lights.lower
        precondition(lastFrame.map(\.whiteChannel).min()! > normalWhite * 0.97)
        boarding.advance(by: 0.02)
        precondition(boarding.boardingRemaining == 0 && boarding.lights.lower == normalInterior)
        precondition(zip(lastFrame, boarding.lights.lower).allSatisfy {
            abs($0.whiteChannel - $1.whiteChannel) < normalWhite * 0.03
        })

        // Each theme, including effects that bypass gamma, obeys global blackout.
        for theme in SimulatorTheme.allCases {
            trolley.set(.theme, to: theme.rawValue)
            trolley.set(.lighting, to: 0)
            advance(trolley, seconds: 0.5)
            precondition((trolley.lights.upper + trolley.lights.lower + [trolley.lights.front, trolley.lights.rear])
                .allSatisfy { $0 == .black })
        }
        trolley.set(.theme, to: SimulatorTheme.party.rawValue)
        trolley.set(.lighting, to: 100)
        trolley.set(.speed, to: 60)
        trolley.set(.volume, to: 0)
        trolley.advance(by: 0.1, spectrum: Array(repeating: 1, count: 16), energy: 1)
        let loudLights = trolley.lights.upper
        trolley.advance(by: 0.1, spectrum: Array(repeating: 0, count: 16), energy: 0)
        precondition(loudLights != trolley.lights.upper && trolley.musicGain == 0 && trolley.moving)

        // The new theme responds to source audio at Volume zero, preserves
        // direction lamps, and fades back to its stopped palette with boarding.
        let winter = TrolleySimulation(defaults: nil)
        winter.set(.theme, to: SimulatorTheme.winterBells.rawValue)
        precondition(winter.theme.music == "CarolBells.mp3")
        let restingUpper = winter.lights.upper
        winter.set(.volume, to: 0)
        winter.set(.speed, to: 60)
        winter.advance(by: 0.1, energy: 0.8)
        precondition(winter.lights.upper != restingUpper && winter.musicGain == 0)
        precondition(winter.lights.front.whiteChannel > 0 && winter.lights.rear.red > 0)
        advance(winter, seconds: 2)
        winter.set(.lighting, to: 0)
        winter.advance(by: 0.1, energy: 1)
        precondition((winter.lights.upper + winter.lights.lower + [winter.lights.front, winter.lights.rear])
            .allSatisfy { $0 == .black })
        winter.set(.lighting, to: 50)
        winter.set(.volume, to: 100)
        winter.set(.speed, to: 0)
        winter.advance(by: 0.1, energy: 0.8)
        precondition(winter.musicGain > 0 && winter.musicGain < 1)
        advance(winter, seconds: 2)
        precondition(!winter.moving && winter.boardingRemaining > 0 && winter.musicGain == 0)
        precondition(winter.lights.upper == restingUpper)
        advance(winter, seconds: 5)
        precondition(winter.lights.lower.allSatisfy { $0.whiteChannel > 0 && $0.blue == 0 })
        winter.set(.theme, to: SimulatorTheme.basic.rawValue)
        winter.set(.theme, to: SimulatorTheme.winterBells.rawValue)
        precondition(winter.lights.upper == restingUpper)

        for theme in [SimulatorTheme.sugarPlum, .northernLights] {
            let holiday = TrolleySimulation(defaults: nil)
            holiday.set(.theme, to: theme.rawValue)
            precondition(holiday.theme.music == (theme == .sugarPlum ? "sugarplum.mp3" : "wizards.mp3"))
            holiday.set(.speed, to: 60)
            holiday.set(.volume, to: 0)
            holiday.advance(by: 0.1, energy: 0)
            let quiet = holiday.lights
            holiday.advance(by: 0.1, energy: 0.8)
            precondition(holiday.lights.upper != quiet.upper && holiday.lights.lower != quiet.lower)
            precondition(holiday.musicGain == 0 && holiday.moving)
            precondition(holiday.lights.front.whiteChannel > 0 && holiday.lights.rear.red > 0)
            holiday.set(.lighting, to: 0)
            holiday.advance(by: 0.1, energy: 1)
            precondition((holiday.lights.upper + holiday.lights.lower + [holiday.lights.front, holiday.lights.rear])
                .allSatisfy { $0 == .black })
            holiday.set(.lighting, to: 50)
            holiday.set(.volume, to: 100)
            advance(holiday, seconds: 2)
            holiday.set(.speed, to: 0)
            holiday.advance(by: 0.1, energy: 0.8)
            precondition(holiday.musicGain > 0 && holiday.musicGain < 1)
            advance(holiday, seconds: 2)
            precondition(!holiday.moving && holiday.musicGain == 0 && holiday.boardingRemaining > 0)
            advance(holiday, seconds: 5)
            if theme == .sugarPlum {
                precondition(holiday.lights.lower.allSatisfy { $0.blue > $0.red && $0.red > $0.green })
            } else {
                precondition(holiday.lights.lower.allSatisfy { $0.whiteChannel > 0 && $0.blue == 0 })
                let idleAurora = holiday.lights.upper
                advance(holiday, seconds: 1)
                precondition(holiday.lights.upper != idleAurora)
            }
        }

        var sugar = SugarPlumAnimation()
        var northern = NorthernLightsAnimation()
        let holidayFrames = try String(contentsOfFile: CommandLine.arguments[3], encoding: .utf8)
        for line in holidayFrames.split(separator: "\n") {
            let values = line.split(separator: " ").map { Double($0)! }
            precondition(values.count == 324)
            sugar.advance(by: values[0], moving: values[1] != 0, stoppingFade: values[2], sourceEnergy: values[3])
            northern.advance(by: values[0], moving: values[1] != 0, stoppingFade: values[2], sourceEnergy: values[3])
            let sugarColors = (0..<16).map { sugar.upper($0) } + (0..<24).map { sugar.lower($0) }
            let northernColors = (0..<16).map { northern.upper($0) } + (0..<24).map { northern.lower($0) }
            let channels = (sugarColors + northernColors).flatMap { [$0.red, $0.green, $0.blue, $0.whiteChannel] }
            for (actual, expected) in zip(channels, values.dropFirst(4)) {
                precondition(abs(actual - expected) < 0.001, "Holiday theme differs from firmware")
            }
        }

        // Compare every RGBW pixel across source-audio attacks, crescendos,
        // deceleration, rest, and restart against the compiled firmware model.
        var animation = WinterBellsAnimation()
        let frames = try String(contentsOfFile: CommandLine.arguments[2], encoding: .utf8)
        for line in frames.split(separator: "\n") {
            let values = line.split(separator: " ").map { Double($0)! }
            precondition(values.count == 164)
            animation.advance(by: values[0], moving: values[1] != 0, stoppingFade: values[2], sourceEnergy: values[3])
            let colors = (0..<16).map { animation.upper($0) } + (0..<24).map { animation.lower($0) }
            let channels = colors.flatMap { [$0.red, $0.green, $0.blue, $0.whiteChannel] }
            for (actual, expected) in zip(channels, values.dropFirst(4)) {
                // C++ uses Float, Swift uses Double; stay below one 8-bit color step.
                precondition(abs(actual - expected) < 0.001, "Winter Bells differs from firmware")
            }
        }

        // Space events follow ramped motion, leave the selected speed alone,
        // and cancel queued/playing effects on Stop, reversal or theme changes.
        let ship = TrolleySimulation(defaults: nil)
        ship.set(.theme, to: SimulatorTheme.space.rawValue)
        precondition(ship.theme.music == nil && ship.takeSounds().isEmpty)
        ship.set(.speed, to: 50)
        precondition(ship.takeSounds() == ["ding-2.wav"])
        ship.advance(by: 0.02)
        precondition(ship.takeSounds() == ["warp-departure.wav"] && ship.motorSpeed == 1)
        let charging = ship.lights.upper
        let launchRevision = ship.effectRevision
        ship.set(.speed, to: 60)
        precondition(ship.takeSounds().isEmpty && ship.effectRevision == launchRevision)
        advance(ship, seconds: 1.4)
        precondition(ship.motorSpeed == 57 && ship.speed == 60 && ship.takeSounds().isEmpty)
        precondition(ship.lights.upper != charging)
        precondition(ship.lights.front.whiteChannel > 0 && ship.lights.rear.red > 0)
        ship.set(.speed, to: -50)
        precondition(ship.takeSounds() == ["ding-2.wav"] && ship.effectRevision > launchRevision)
        var reverseSounds: [String] = []
        while ship.motorSpeed >= 0 {
            ship.advance(by: 0.01)
            reverseSounds += ship.takeSounds()
        }
        precondition(reverseSounds == ["warp-reverse.wav"])
        ship.set(.speed, to: 0)
        precondition(ship.takeSounds() == ["ding-1.wav", "warp-arrival.wav"])
        advance(ship, seconds: 0.2)
        precondition(!ship.moving && ship.boardingRemaining > 0)
        ship.set(.speed, to: 50)
        ship.advance(by: 0.01) // Leave the departure queued, then interrupt it.
        ship.set(.speed, to: 0)
        precondition(ship.takeSounds() == ["ding-2.wav", "ding-1.wav", "warp-arrival.wav"])
        advance(ship, seconds: 0.2)
        ship.set(.speed, to: 50)
        ship.advance(by: 0.01)
        let beforeThemeChange = ship.effectRevision
        ship.set(.theme, to: SimulatorTheme.basic.rawValue)
        precondition(ship.effectRevision > beforeThemeChange && !ship.takeSounds().contains("warp-departure.wav"))
        ship.set(.theme, to: SimulatorTheme.space.rawValue)
        advance(ship, seconds: 0.2)
        precondition(ship.takeSounds().isEmpty) // Selecting Space while moving adopts cruise.
        ship.set(.volume, to: 0)
        let muted = ship.lights.upper
        advance(ship, seconds: 0.2)
        precondition(ship.masterGain == 0 && ship.lights.upper != muted)
        ship.set(.lighting, to: 0)
        advance(ship, seconds: 0.1)
        precondition((ship.lights.upper + ship.lights.lower + [ship.lights.front, ship.lights.rear]).allSatisfy { $0 == .black })

        let autoShip = TrolleySimulation(defaults: nil)
        autoShip.set(.theme, to: SimulatorTheme.space.rawValue)
        autoShip.set(.auto, to: 1)
        var departures = 0, arrivals = 0
        for _ in 0..<9000 {
            autoShip.advance(by: 1.0 / 30)
            let sounds = autoShip.takeSounds()
            departures += sounds.filter { $0 == "warp-departure.wav" }.count
            arrivals += sounds.filter { $0 == "warp-arrival.wav" }.count
            precondition(!sounds.contains("warp-reverse.wav"))
            if departures == 3 { break }
        }
        precondition(departures == 3 && arrivals == 2)

        var warp = SpaceAnimation()
        let spaceFrames = try String(contentsOfFile: CommandLine.arguments[4], encoding: .utf8)
        for (frame, line) in spaceFrames.split(separator: "\n").enumerated() {
            let values = line.split(separator: " ").map { Double($0)! }
            precondition(values.count == 168)
            if values[0] != 0 { warp.reset(speed: values[2], target: values[3]) }
            let commandSound = values[1] != 0 ? warp.command(speed: values[2], target: values[3]) : .none
            precondition(commandSound.rawValue == Int(values[4]), "Space command event differs from firmware")
            let sound = warp.advance(by: 0.01, speed: values[5])
            precondition(sound.rawValue == Int(values[6]) && warp.phase.rawValue == Int(values[7]), "Space phase/event differs from firmware")
            let colors = (0..<16).map { warp.upper($0) } + (0..<24).map { warp.lower($0) }
            let channels = colors.flatMap { [$0.red, $0.green, $0.blue, $0.whiteChannel] }
            for (channel, pair) in zip(channels, values.dropFirst(8)).enumerated() {
                precondition(abs(pair.0 - pair.1) < 0.002,
                             "Space frame \(frame), channel \(channel): Swift \(pair.0), C++ \(pair.1)")
            }
        }

        // Manual laps ring without stopping; Auto waits, travels 2–4 passes, and repeats.
        let manual = TrolleySimulation(defaults: nil)
        manual.set(.speed, to: 100)
        _ = manual.takeSounds()
        advance(manual, seconds: 20)
        precondition(manual.magnetPasses >= 2 && manual.speed == 100)
        precondition(manual.takeSounds().contains("ding-3.wav"))
        manual.set(.auto, to: 1)
        precondition(manual.automatic && manual.speed == 0 && manual.moving)
        var starts = 0
        var lastSpeed = 0
        var sawBoarding = false
        for _ in 0..<9000 {
            manual.advance(by: 1.0 / 30)
            if lastSpeed == 0 && manual.speed != 0 {
                starts += 1
                precondition((40..<80).contains(abs(manual.speed)))
                precondition((2...4).contains(manual.tripTarget))
            }
            if lastSpeed != 0 && manual.speed == 0 {
                precondition(manual.tripPasses == manual.tripTarget)
                let bells = manual.takeSounds()
                precondition(bells.last == "ding-1.wav")
            }
            sawBoarding = sawBoarding || manual.boardingRemaining > 0
            lastSpeed = manual.speed
            if starts >= 3 { break }
        }
        precondition(starts >= 3 && sawBoarding)
        manual.set(.speed, to: -25)
        precondition(!manual.automatic && manual.speed == -25)
        manual.set(.auto, to: 1)
        manual.set(.auto, to: 0)
        precondition(!manual.automatic && manual.speed == 0)

        let suite = "TrolleySimTests.\(UUID().uuidString)"
        let defaults = UserDefaults(suiteName: suite)!
        defer { defaults.removePersistentDomain(forName: suite) }
        let saved = TrolleySimulation(defaults: defaults)
        saved.set(.theme, to: SimulatorTheme.storm.rawValue)
        saved.set(.lighting, to: 37); saved.set(.volume, to: 21)
        saved.set(.auto, to: 1)
        advance(saved, seconds: 1.2)
        let restored = TrolleySimulation(defaults: defaults)
        precondition(restored.theme == .storm && restored.lighting == 37 && restored.volume == 21)
        precondition(!restored.automatic && restored.speed == 0 && restored.motorSpeed == 0)
        precondition(abs(restored.masterGain - pow(10, 0.21) / 10) < 0.000001)

        var detent = SpeedDetent()
        precondition(detent.apply(4) == 0 && detent.apply(8) == 0 && detent.apply(9) == 9)
        let catalog = SimulatorTheme.displayOrder.map { ["id": String($0.rawValue), "name": $0.name] }
        try JSONSerialization.data(withJSONObject: catalog).write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
        print("Simulator checks passed: controls, ramping, Auto, passenger fades, mute, blackout, persistence, Space events/frames, and all three holiday animation models match firmware.")
    }
}
