import Foundation

/// Mirrors src/SpaceAnimation.h; the simulator has no I2S hardware lead-in.
struct SpaceAnimation {
    enum Phase: Int { case idle, charging, jump, cruise, arrival }
    enum Sound: Int {
        case none, departure, ambience, arrival, cancel, reverse
        var filename: String? {
            switch self {
            case .departure: "warp.wav"
            case .arrival: "warp-out.wav"
            case .reverse: "warp-flip.wav"
            default: nil
            }
        }
    }
    static let chargeSeconds = 2.6
    static let chargeSpeedFraction = 0.3
    static let stopSeconds = 3.0
    static let arrivalClipSeconds = Double(44786) / 11025
    private(set) var phase = Phase.idle
    private var time = 0.0, age = 0.0, travel = 0.0
    private(set) var motorSpeed = 0.0
    private var requested = 0.0, target = 0.0, rampStart = 0.0, rampAge = 0.0, rampSeconds = 2.6
    private var speedRatio = 0.0, fade = 0.0
    private var direction = 0
    private(set) var ambience = false

    private static func sign(_ value: Double) -> Int { value > 0 ? 1 : value < 0 ? -1 : 0 }
    static func boostedControl(_ control: Double) -> Double {
        Double(sign(control)) * min(70, abs(control) * 3)
    }
    private static func boostedPWM(_ control: Double, minimum: Double, maximum: Double) -> Double {
        let boosted = boostedControl(control)
        return boosted == 0 ? 0 : Double(sign(boosted)) * (minimum + abs(boosted) / 100 * (maximum - minimum))
    }

    mutating func reset(speed: Double = 0, control: Double = 0, minimum: Double = 30, maximum: Double = 75) {
        self = Self()
        motorSpeed = speed; requested = control
        target = Self.boostedPWM(control, minimum: minimum, maximum: maximum)
        rampStart = speed
        direction = Self.sign(speed)
        speedRatio = max(0, min(1, abs(speed) / 75))
        fade = speed != 0 ? 1 : 0
        phase = speed == 0 ? .idle : control == 0 ? .arrival : .cruise
        ambience = phase == .cruise
    }

    private mutating func depart() -> Sound {
        phase = .charging
        age = 0; rampAge = 0; rampStart = motorSpeed; rampSeconds = Self.chargeSeconds
        ambience = false
        return .departure
    }
    private mutating func arrive() -> Sound {
        phase = .arrival; age = 0; rampStart = motorSpeed; ambience = false
        return .arrival
    }

    mutating func command(speed: Double, control: Double, minimum: Double = 30, maximum: Double = 75) -> Sound {
        let previous = requested
        motorSpeed = speed; requested = max(-100, min(100, control))
        let nextTarget = Self.boostedPWM(requested, minimum: minimum, maximum: maximum)
        let changed = nextTarget != target
        target = nextTarget
        if requested == 0 {
            if phase == .arrival || (previous == 0 && speed == 0) { return .none }
            return arrive()
        }
        if previous * requested < 0 || (previous == 0 && speed * requested < 0) {
            phase = .cruise; age = 0; ambience = true
            return .reverse
        }
        if phase == .arrival { return depart() }
        if previous == 0 || phase == .idle { return depart() }
        if changed && phase == .charging {
            rampStart = motorSpeed; rampAge = 0
            rampSeconds = max(0.001, Self.chargeSeconds - age)
        }
        return .none
    }

    mutating func advance(by delta: Double) -> Sound {
        let dt = max(0, min(0.1, delta))
        time = (time + dt).truncatingRemainder(dividingBy: 2 * .pi / 1.1); age += dt
        var sound = Sound.none
        if phase == .charging || phase == .jump {
            if phase == .charging {
                rampAge += dt
                let progress = max(0, min(1, rampAge / rampSeconds))
                let chargeTarget = target * Self.chargeSpeedFraction
                motorSpeed = rampStart + (chargeTarget - rampStart) * progress
                if age + 0.00001 >= Self.chargeSeconds { motorSpeed = target }
            } else {
                motorSpeed += max(-50 * dt, min(50 * dt, target - motorSpeed))
            }
            if !ambience && age + 0.00001 >= Self.chargeSeconds {
                ambience = true; sound = .ambience
            }
            phase = age + 0.00001 < Self.chargeSeconds ? .charging
                : age + 0.00001 < Self.chargeSeconds + 0.4 ? .jump : .cruise
        } else if phase == .arrival {
            motorSpeed = rampStart * (1 - max(0, min(1, age / Self.stopSeconds)))
            if age + 0.00001 >= Self.stopSeconds { motorSpeed = 0 }
            if motorSpeed == 0 && requested == 0 { phase = .idle }
        } else if phase == .cruise {
            motorSpeed += max(-50 * dt, min(50 * dt, target - motorSpeed))
        } else { motorSpeed = 0 }
        speedRatio = max(0, min(1, abs(motorSpeed) / 75))
        fade = phase == .arrival ? max(0, min(1, 1 - age / Self.stopSeconds)) : motorSpeed == 0 ? 0 : 1
        direction = Self.sign(motorSpeed)
        travel = (travel + dt * 24 * speedRatio * Double(direction)).truncatingRemainder(dividingBy: 16)
        return sound
    }

    private func idle(_ index: Int) -> LampColor {
        let star = index % 4 == 1 ? pow(max(0, sin(time * 1.1 + Double(index) * 2.4)), 18) * 0.55 : 0
        return LampColor(0.08, 0.02, 0.28).mixed(with: LampColor(0.65, 0.8, 1, white: 0.15), amount: star)
    }

    func impactFlash() -> Double {
        guard phase == .jump else { return 0 }
        let t = max(0, min(1, (age - Self.chargeSeconds - 0.05) / 0.35))
        return 1 - t * t * (3 - 2 * t)
    }

    func upper(_ index: Int) -> LampColor {
        let rest = idle(index), ice = LampColor(0.65, 0.85, 1, white: 0.2)
        let distance = abs(Double(index) - 7.5)
        if phase == .idle { return rest }
        if phase == .charging {
            let progress = max(0, min(1, age / Self.chargeSeconds))
            let pulse = pow(max(0, cos(distance * 0.8 + age * 24)), 10)
            return rest.mixed(with: LampColor(1, 0.015, 0.01), amount: 0.25 + 0.65 * progress)
                .mixed(with: LampColor(1, 0.35, 0.12, white: 0.1), amount: pulse * (0.2 + 0.4 * progress))
        }
        if phase == .jump {
            let progress = max(0, min(1, (age - Self.chargeSeconds) / 0.4))
            let radius = progress * 9
            let pulse = max(0, 1 - abs(distance - radius) / 1.8)
            let wake = distance < radius ? max(0, 1 - (radius - distance) / 4) : 0
            return rest.mixed(with: LampColor(0.05, 0.3, 1), amount: wake * 0.8)
                .mixed(with: ice, amount: pulse).mixed(with: .rgbwWhite, amount: impactFlash())
        }
        var color = rest
        for star in [0.6, 6.2, 11.5] {
            var behind = ((star + travel - Double(index)) * Double(direction)).truncatingRemainder(dividingBy: 16)
            if behind < 0 { behind += 16 }
            let headDistance = min(behind, 16 - behind)
            let tail = exp(-behind / (0.45 + 3 * speedRatio * fade)) * fade
            let head = exp(-headDistance * headDistance / 0.4)
            color = color.mixed(with: LampColor(0.08, 0.35, 1), amount: tail * 0.8 * (1 - head))
                .mixed(with: ice, amount: head * fade)
        }
        return color
    }

    func lower(_ index: Int) -> LampColor {
        let warm = LampColor(0, 0, 0, white: 0.65), cool = LampColor(0.28, 0.48, 0.75, white: 0.45)
        if phase == .idle { return warm }
        if phase == .charging { return LampColor(0, 0, 0, white: 0.55 - 0.3 * age / Self.chargeSeconds) }
        if phase == .jump {
            return cool.mixed(with: .rgbwWhite, amount: impactFlash())
        }
        return warm.mixed(with: cool, amount: fade)
    }
}
