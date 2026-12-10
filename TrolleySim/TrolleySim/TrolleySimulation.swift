import Foundation
import Observation

enum SimulatorTheme: Int, CaseIterable, Identifiable {
    case basic = 1, festive, holidays, party, spooky, storm, space, emergency, winterBells
    case sugarPlum, northernLights

    var id: Int { rawValue }
    static var displayOrder: [Self] { allCases.sorted { $0.name < $1.name } }
    var name: String {
        switch self {
        case .basic: "Basic"
        case .festive: "Festive"
        case .holidays: "Holidays"
        case .party: "Party"
        case .spooky: "Spooky"
        case .storm: "Storm"
        case .space: "Space"
        case .emergency: "Emergency"
        case .winterBells: "Winter Bells"
        case .sugarPlum: "Sugar Plum"
        case .northernLights: "Northern Lights"
        }
    }
    var music: String? {
        switch self {
        case .festive: "believe.mp3"
        case .holidays: "jingle.mp3"
        case .party: "sandstorm.mp3"
        case .storm: "heavy-rain.mp3"
        case .emergency: "siren.mp3"
        case .winterBells: "CarolBells.mp3"
        case .sugarPlum: "sugarplum.mp3"
        case .northernLights: "wizards.mp3"
        case .space: "warp-ambience.mp3"
        default: nil
        }
    }
    var accent: LampColor {
        switch self {
        case .basic: .cyan
        case .festive: .hue(0.1)
        case .holidays: .green
        case .party: .hue(0.85)
        case .spooky: .purple
        case .storm: .init(0.2, 0.4, 1)
        case .space: .init(0.3, 0.5, 1)
        case .emergency: .blue
        case .winterBells: .init(0.72, 0.9, 1)
        case .sugarPlum: .init(0.8, 0.3, 0.85)
        case .northernLights: .init(0.1, 0.8, 0.65)
        }
    }
}

struct LampColor: Equatable {
    var red: Double
    var green: Double
    var blue: Double
    var whiteChannel: Double

    init(_ red: Double, _ green: Double, _ blue: Double, white: Double = 0) {
        self.red = red; self.green = green; self.blue = blue
        whiteChannel = white
    }
    static let black = Self(0, 0, 0)
    static let white = Self(1, 1, 1)
    static let warmWhite = Self(0, 0, 0, white: 1)
    static let rgbwWhite = Self(1, 1, 1, white: 1)
    static let red = Self(1, 0, 0)
    static let green = Self(0, 1, 0)
    static let blue = Self(0, 0, 1)
    static let cyan = Self(0, 1, 1)
    static let purple = Self(0.5, 0, 1)

    func scaled(_ amount: Double) -> Self {
        Self(red * amount, green * amount, blue * amount, white: whiteChannel * amount)
    }
    func mixed(with other: Self, amount: Double) -> Self {
        let t = max(0, min(1, amount))
        return Self(red + (other.red - red) * t, green + (other.green - green) * t,
                    blue + (other.blue - blue) * t,
                    white: whiteChannel + (other.whiteChannel - whiteChannel) * t)
    }
    // Approximate the strip's warm-white emitter in linear display RGB.
    // Keep W separate through gamma/mixing so RGB effects retain their own colors.
    var displayRGB: (red: Double, green: Double, blue: Double) {
        (red + whiteChannel, green + whiteChannel * 0.64, blue + whiteChannel * 0.32)
    }
    // Screen values are normalized for visibility; retain the firmware's gamma curve.
    func lit(at percent: Int, direct: Bool = false) -> Self {
        let gain = Double(percent) / 100
        return Self(pow(max(0, red), direct ? 1 : 2.4) * gain,
                    pow(max(0, green), direct ? 1 : 2.4) * gain,
                    pow(max(0, blue), direct ? 1 : 2.4) * gain,
                    white: pow(max(0, whiteChannel), direct ? 1 : 2.4) * gain)
    }
    static func hue(_ value: Double) -> Self {
        let h = (value - floor(value)) * 6
        let x = 1 - abs(h.truncatingRemainder(dividingBy: 2) - 1)
        switch Int(h) {
        case 0: return Self(1, x, 0)
        case 1: return Self(x, 1, 0)
        case 2: return Self(0, 1, x)
        case 3: return Self(0, x, 1)
        case 4: return Self(x, 0, 1)
        default: return Self(1, 0, x)
        }
    }
}

/// Audio attacks ring four groups of four LEDs; loud passages leave longer
/// trails and send gold ripples from the center. Matches src/WinterBells.h.
struct WinterBellsAnimation {
    private var time = 0.0, energy = 0.0, previousEnergy = 0.0, motion = 0.0
    private var sinceBell = 10.0, accentAge = 10.0
    private var ages = [Double](repeating: 10, count: 4)
    private var strengths = [Double](repeating: 0, count: 4)
    private var nextGroup = 0

    mutating func advance(by delta: Double, moving: Bool, stoppingFade: Double, sourceEnergy: Double) {
        guard moving else { self = Self(); return }
        let dt = max(0, min(0.1, delta))
        let level = max(0, min(1, sourceEnergy))
        time += dt; sinceBell += dt; accentAge += dt
        for i in ages.indices { ages[i] += dt }
        motion = max(0, min(1, stoppingFade))
        let attack = level > 0.07 && level - previousEnergy > 0.04
        if level > 0.025 && sinceBell >= 0.16 && (attack || sinceBell >= 0.38) {
            ages[nextGroup] = 0
            strengths[nextGroup] = 0.65 + 0.35 * level
            nextGroup = (nextGroup + 1) % 4
            sinceBell = 0
        }
        if attack && level > 0.4 && level > energy * 1.25 && accentAge > 0.75 {
            accentAge = 0
        }
        energy += (level - energy) * (1 - exp(-dt / 0.22))
        previousEnergy = level
    }

    func upper(_ index: Int) -> LampColor {
        let blue = LampColor(0.02, 0.07, 0.32)
        let ice = LampColor(0.72, 0.9, 1)
        let gold = LampColor(1, 0.65, 0.12)
        let group = index / 4
        let pulse = strengths[group] * exp(-ages[group] / (0.16 + 0.4 * energy)) * motion
        let distance = abs(Double(index) - 7.5)
        let ripple = max(0, 1 - abs(distance - accentAge * 13) / 1.6) * exp(-accentAge * 2) * motion
        return blue.mixed(with: ice, amount: pulse).mixed(with: gold, amount: ripple)
    }

    func lower(_ index: Int) -> LampColor {
        let candle = 0.78 + (0.18 * energy + 0.035 * sin(time * 2.2)) * motion
        let sparkle = energy > 0.07
            ? pow(max(0, sin(time * 7 + Double(index) * 2.39996)), 20) * 0.32 * motion : 0
        return LampColor.warmWhite.scaled(candle).mixed(with: LampColor(0.72, 0.9, 1), amount: sparkle)
    }
}

/// Matches the firmware's time-based passenger shadow fade in PassengerAnimation.h.
enum PassengerAnimation {
    static let fadeSeconds = 0.2

    static func opacity(elapsed: Double, remaining: Double) -> Double {
        let t = max(0, min(1, min(elapsed, remaining) / fadeSeconds))
        return t * t * (3 - 2 * t)
    }
}

struct TrolleyLights {
    var upper = [LampColor](repeating: .black, count: 16)
    var lower = [LampColor](repeating: .black, count: 24)
    var front = LampColor.black
    var rear = LampColor.black
}

/// A local counterpart of main.cpp. No Bluetooth commands are sent to real hardware.
@MainActor @Observable
final class TrolleySimulation {
    private(set) var theme: SimulatorTheme
    private(set) var automatic = false
    private(set) var speed = 0
    private(set) var lighting: Int
    private(set) var volume: Int
    private(set) var motorSpeed = 0.0
    private(set) var elapsed = 0.0
    private(set) var trackPosition = 0.5
    private(set) var magnetPasses = 0
    private(set) var tripPasses = 0
    private(set) var tripTarget = 0
    private(set) var boardingRemaining = 0.0
    private(set) var lights = TrolleyLights()

    private enum AutoPhase { case stopping, waiting, travelling }
    private var autoPhase = AutoPhase.stopping
    private var waitRemaining = 0.0
    private var targetMotorSpeed = 0.0
    private var lastMovingTarget = 0.0
    private var dotPosition = 0.0
    private var themeTime = 0.0
    private var effectCountdown = 5.0
    private var effectTime = 0.0
    private var lightningPosition = 8.0
    private var lightningDirection = 1.0
    private var winterBells = WinterBellsAnimation()
    private var sugarPlum = SugarPlumAnimation()
    private var northernLights = NorthernLightsAnimation()
    private var space = SpaceAnimation()
    private(set) var effectRevision = 0
    private var sounds: [String] = []
    private var settingsSaveTime: Double?
    private let defaults: UserDefaults?

    init(defaults: UserDefaults? = .standard) {
        self.defaults = defaults
        theme = SimulatorTheme(rawValue: defaults?.integer(forKey: "sim.theme") ?? 0) ?? .basic
        lighting = min(100, max(0, defaults?.object(forKey: "sim.lighting") as? Int ?? 50))
        volume = min(100, max(0, defaults?.object(forKey: "sim.volume") as? Int ?? 100))
        updateLights(spectrum: [], energy: 0)
    }

    var moving: Bool { motorSpeed != 0 }
    var masterGain: Double { volume == 0 ? 0 : pow(10, Double(volume) / 100) / 10 }
    private var stoppingFade: Double {
        speed == 0 && lastMovingTarget != 0 ? min(1, abs(motorSpeed / lastMovingTarget)) : 1
    }
    var musicGain: Double {
        if theme == .space { return masterGain }
        guard moving else { return 0 }
        return masterGain * (theme == .storm ? 0.2 : 1) * stoppingFade
    }
    var musicTrack: String? {
        if theme == .space { return space.ambience ? theme.music : nil }
        guard moving else { return nil }
        return theme.music
    }
    var motionLabel: String {
        if !moving {
            if boardingRemaining > 0 { return "Passengers boarding" }
            return automatic ? "Waiting for next trip" : "Stopped"
        }
        if speed == 0 { return "Slowing to a stop" }
        if motorSpeed * Double(speed) < 0 { return "Reversing" }
        return motorSpeed > 0 ? "Travelling forward" : "Travelling in reverse"
    }

    func value(for setting: TrolleyProtocol.Setting) -> Int {
        switch setting {
        case .theme: theme.rawValue
        case .auto: automatic ? 1 : 0
        case .speed: speed
        case .lighting: lighting
        case .volume: volume
        case .minMotorSpeed, .maxMotorSpeed, .motorPWM, .defaultSpeed: TrolleyMotorSettings.defaultValue(for: setting)
        }
    }

    func set(_ setting: TrolleyProtocol.Setting, to value: Int) {
        switch setting {
        case .theme:
            guard let next = SimulatorTheme(rawValue: value), next != theme else { return }
            if theme == .space || next == .space { recordSpaceSound(.cancel) }
            theme = next
            themeTime = 0; effectTime = 0; effectCountdown = Double.random(in: 4...8)
            winterBells = WinterBellsAnimation()
            sugarPlum = SugarPlumAnimation()
            northernLights = NorthernLightsAnimation()
            space.reset(speed: motorSpeed, control: Double(speed))
            if theme == .space && !moving && speed != 0 {
                recordSpaceSound(space.command(speed: motorSpeed, control: Double(speed)))
            }
        case .auto:
            automatic = value != 0
            autoPhase = .stopping
            requestSpeed(0)
        case .speed:
            automatic = false
            requestSpeed(max(-100, min(100, value)))
        case .lighting: lighting = max(0, min(100, value))
        case .volume: volume = max(0, min(100, value))
        case .minMotorSpeed, .maxMotorSpeed, .motorPWM, .defaultSpeed: return
        }
        if setting == .theme || setting == .lighting || setting == .volume {
            settingsSaveTime = elapsed + 1
        }
        updateLights(spectrum: [], energy: 0)
    }

    private func requestSpeed(_ value: Int) {
        if theme != .space {
            if value != 0 && (speed == 0 || value * speed < 0) { sounds.append("ding-2.wav") }
            else if value == 0 && speed != 0 { sounds.append("ding-1.wav") }
        }
        speed = value
        targetMotorSpeed = value == 0 ? 0 : (30 + abs(Double(value)) * 0.45) * (value < 0 ? -1 : 1)
        if targetMotorSpeed != 0 { lastMovingTarget = targetMotorSpeed }
        if theme == .space { recordSpaceSound(space.command(speed: motorSpeed, control: Double(value))) }
    }

    private func recordSpaceSound(_ sound: SpaceAnimation.Sound) {
        guard sound != .none && sound != .ambience else { return }
        effectRevision += 1
        sounds.removeAll { !$0.hasPrefix("ding-") }
        if let filename = sound.filename { sounds.append(filename) }
    }

    func takeSounds() -> [String] {
        defer { sounds.removeAll() }
        return sounds
    }

    /// Advance using monotonic time; a virtual lap takes about 8 seconds at full PWM.
    func advance(by delta: Double, spectrum: [Double] = [], energy: Double = 0) {
        let dt = max(0, min(0.1, delta))
        elapsed += dt; themeTime += dt
        boardingRemaining = max(0, boardingRemaining - dt)
        let previous = motorSpeed
        let step = 50 * dt
        if theme == .space {
            recordSpaceSound(space.advance(by: dt))
            motorSpeed = space.motorSpeed
        }
        else if motorSpeed < targetMotorSpeed { motorSpeed = min(targetMotorSpeed, motorSpeed + step) }
        else if motorSpeed > targetMotorSpeed { motorSpeed = max(targetMotorSpeed, motorSpeed - step) }
        if previous != 0 && motorSpeed == 0 && speed == 0 { boardingRemaining = 5 }
        // A reversal crosses zero safely but does not start a boarding cycle.
        if previous * motorSpeed < 0 { boardingRemaining = 0 }

        let nextPosition = trackPosition + motorSpeed / 75 * dt / 8
        trackPosition = nextPosition - floor(nextPosition)
        if nextPosition >= 1 || nextPosition < 0 { passMagnet() }
        dotPosition += motorSpeed / 75 * 15 * dt
        if theme == .holidays && !moving { dotPosition += 0.9 * dt }

        if automatic {
            switch autoPhase {
            case .stopping:
                if !moving && boardingRemaining == 0 {
                    autoPhase = .waiting; waitRemaining = Double.random(in: 1..<4)
                }
            case .waiting:
                waitRemaining -= dt
                if waitRemaining <= 0 {
                    autoPhase = .travelling; tripPasses = 0; tripTarget = Int.random(in: 2...4)
                    requestSpeed(Int.random(in: 40..<80) * (Bool.random() ? 1 : -1))
                }
            case .travelling: break
            }
        }

        if theme == .spooky || theme == .storm {
            effectCountdown -= dt
            effectTime = max(0, effectTime - dt)
            if effectCountdown <= 0 {
                effectCountdown = Double.random(in: theme == .storm ? 5...10 : 4...8)
                effectTime = theme == .storm ? 1.2 : 1.4
                lightningPosition = 8; lightningDirection = Bool.random() ? 1 : -1
                sounds.append(theme == .storm ? "thunder.wav" : "short-circuit.wav")
                if theme == .spooky { motorSpeed *= 0.01 }
            }
            if theme == .storm { lightningPosition += lightningDirection * dt * 9 }
        }
        if theme == .winterBells {
            winterBells.advance(by: dt, moving: moving, stoppingFade: stoppingFade, sourceEnergy: energy)
        } else if theme == .sugarPlum {
            sugarPlum.advance(by: dt, moving: moving, stoppingFade: stoppingFade, sourceEnergy: energy)
        } else if theme == .northernLights {
            northernLights.advance(by: dt, moving: moving, stoppingFade: stoppingFade, sourceEnergy: energy)
        }
        updateLights(spectrum: spectrum, energy: energy)
        if let deadline = settingsSaveTime, elapsed >= deadline { saveSettings() }
    }

    private func passMagnet() {
        magnetPasses += 1
        if automatic && autoPhase == .travelling {
            tripPasses += 1
            if tripPasses >= tripTarget {
                autoPhase = .stopping
                requestSpeed(0)
                return
            }
        }
        sounds.append("ding-3.wav")
    }

    func saveSettings() {
        defaults?.set(theme.rawValue, forKey: "sim.theme")
        defaults?.set(lighting, forKey: "sim.lighting")
        defaults?.set(volume, forKey: "sim.volume")
        settingsSaveTime = nil
    }

    private func updateLights(spectrum: [Double], energy: Double) {
        var frame = TrolleyLights()
        let emergencyStep = Int(themeTime * 30) % 20
        let leftFlash = emergencyStep < 3 || (5..<8).contains(emergencyStep)
        let rightFlash = (10..<13).contains(emergencyStep) || (15..<18).contains(emergencyStep)
        for i in 0..<16 {
            let x = Double(i)
            var color = LampColor.cyan
            switch theme {
            case .basic, .holidays:
                color = theme == .holidays ? .green : .cyan
                let period = theme == .basic ? 8.0 : 16.0
                let d = abs((x - dotPosition).truncatingRemainder(dividingBy: period))
                let distance = min(d, period - d)
                let width = theme == .holidays ? 4 : max(0.3, 1.5 * abs(motorSpeed) / 75)
                if (moving || theme == .holidays) && distance < width {
                    color = color.mixed(with: .red, amount: min(1, width - distance))
                }
                if theme == .holidays && moving && Int.random(in: 0..<600) == 0 { color = .warmWhite }
            case .festive:
                color = .hue(x / 16 + themeTime * (moving ? -motorSpeed / 75 : 0.13) * 0.9)
            case .party:
                let level = moving && spectrum.count == 16 ? spectrum[i] : 0.5
                color = LampColor.hue(x / 20).scaled(max(0.03, level))
            case .spooky:
                let noise = (sin(x * 1.7 + themeTime * 2) + sin(x * 0.6 - themeTime * 1.3) + 2) / 4
                color = LampColor.purple.mixed(with: .green, amount: noise)
            case .storm:
                color = LampColor(0, 0, 0.035)
                if effectTime > 0 && abs(x - lightningPosition) < 1.5 { color = .rgbwWhite }
            case .winterBells:
                color = winterBells.upper(i)
            case .sugarPlum:
                color = sugarPlum.upper(i)
            case .northernLights:
                color = northernLights.upper(i)
            case .space:
                color = space.upper(i)
            case .emergency:
                let cluster = [0, 1, 4, 5].contains(i) ? -1 : [10, 11, 14, 15].contains(i) ? 1 : 0
                color = cluster != 0 && (!moving || (cluster == -1 ? leftFlash : rightFlash)) ? .blue : .black
            }
            frame.upper[i] = color.lit(at: lighting, direct: theme == .storm || theme == .emergency)
        }
        for i in 0..<24 {
            var color = LampColor.warmWhite
            switch theme {
            case .festive:
                color = color.scaled(moving ? max(0.08, 1 - energy * 0.9) : 1)
            case .holidays:
                if moving && (i < 2 || i >= 22) {
                    color = (i < 2) == (motorSpeed > 0) ? .green : .red
                }
            case .party:
                if moving {
                    let flicker = sin(Double(i) * 12.3 + floor(themeTime * 15) * 3.7)
                    color = LampColor.rgbwWhite.scaled(flicker > 0.78 ? 1 : 0.015)
                }
            case .spooky:
                let flicker = effectTime > 0 ? (Int(effectTime * 30) % 3 == 0 ? 0.0 : 0.6) : 1
                color = LampColor(0.8, 1, 0.86).scaled(flicker)
            case .storm: color = color.scaled(effectTime > 0 ? 0.3 : 1)
            case .winterBells: color = winterBells.lower(i)
            case .sugarPlum: color = sugarPlum.lower(i)
            case .northernLights: color = northernLights.lower(i)
            case .space: color = space.lower(i)
            case .emergency:
                if moving { color = (i < 12) == (emergencyStep < 10) ? .blue : .black }
            default: break
            }
            if boardingRemaining > 0 {
                let boardingElapsed = 5 - boardingRemaining
                let opacity = PassengerAnimation.opacity(elapsed: boardingElapsed, remaining: boardingRemaining)
                let progress = boardingElapsed / 5
                let positions = [progress * 15, 8 * (1 - progress), 24 - progress * 12, 16 + progress * 8]
                for position in positions {
                    let shadow = max(0, 1 - abs(Double(i) - position) / 1.2)
                    let shadowGain = theme == .space ? 1 - space.impactFlash() : 1
                    color = color.scaled(1 - opacity * shadow * shadowGain)
                }
            }
            frame.lower[i] = color.lit(at: lighting)
        }
        let leading = theme == .party ? LampColor.hue(themeTime * 0.5) : .warmWhite
        let trailing = theme == .sugarPlum ? LampColor(128.0 / 255, 0, 1) : .red
        frame.front = (motorSpeed > 0 ? leading : trailing)
            .lit(at: lighting)
        frame.rear = (motorSpeed < 0 ? leading : trailing)
            .lit(at: lighting)
        if theme == .emergency && moving && Int(themeTime * 8) % 2 == 0 {
            frame.front = .black; frame.rear = .black
        }
        lights = frame
    }
}
