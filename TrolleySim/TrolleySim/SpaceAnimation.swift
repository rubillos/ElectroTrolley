import Foundation

/// Mirrors src/SpaceAnimation.h before gamma/Lighting; audio never drives time.
struct SpaceAnimation {
    enum Phase: Int { case idle, charging, jump, cruise, arrival }
    enum Sound: Int {
        case none, departure, reverse, arrival, cancel
        var filename: String? {
            switch self {
            case .departure: "warp-departure.wav"
            case .reverse: "warp-reverse.wav"
            case .arrival: "warp-arrival.wav"
            default: nil
            }
        }
    }
    private(set) var phase = Phase.idle
    private var time = 0.0, age = 0.0, chargeDuration = 0.8, travel = 0.0
    private var speedRatio = 0.0, stopSpeed = 1.0, fade = 0.0
    private var direction = 0, requestedDirection = 0

    private static func sign(_ value: Double) -> Int { value > 0 ? 1 : value < 0 ? -1 : 0 }

    mutating func reset(speed: Double = 0, target: Double = 0) {
        self = Self()
        direction = Self.sign(speed)
        requestedDirection = Self.sign(target)
        speedRatio = max(0, min(1, abs(speed) / 75))
        stopSpeed = max(0.001, abs(speed))
        fade = speed != 0 ? 1 : 0
        phase = speed == 0 ? .idle : target == 0 ? .arrival : .cruise
    }

    mutating func command(speed: Double, target: Double) -> Sound {
        let next = Self.sign(target), previous = requestedDirection
        requestedDirection = next
        if next == 0 {
            if previous == 0 { return .none }
            phase = speed == 0 ? .idle : .arrival
            if speed == 0 { direction = 0 }
            stopSpeed = max(0.001, abs(speed))
            fade = speed == 0 ? 0 : 1
            return speed == 0 ? .cancel : .arrival
        }
        if (speed * target < 0 && previous != next) || phase == .arrival {
            phase = speed == 0 ? .idle : .cruise
            return .cancel
        }
        return .none
    }

    mutating func advance(by delta: Double, speed: Double) -> Sound {
        let dt = max(0, min(0.1, delta))
        time += dt
        speedRatio = max(0, min(1, abs(speed) / 75))
        fade = requestedDirection == 0 ? max(0, min(1, abs(speed) / stopSpeed)) : 1
        let actual = Self.sign(speed)
        var sound = Sound.none
        if requestedDirection == 0 {
            phase = actual == 0 ? .idle : .arrival
            if actual == 0 { direction = 0 }
        } else if actual != 0 && actual == requestedDirection && actual != direction {
            chargeDuration = direction == 0 ? 0.8 : 0
            sound = direction == 0 ? .departure : .reverse
            age = 0
            phase = chargeDuration > 0 ? .charging : .jump
        } else {
            age += dt
            if phase == .charging || phase == .jump {
                phase = age + 0.00001 < chargeDuration ? .charging
                    : age + 0.00001 < chargeDuration + 0.4 ? .jump : .cruise
            }
        }
        if actual != 0 { direction = actual }
        travel = (travel + dt * 24 * speedRatio * Double(direction)).truncatingRemainder(dividingBy: 16)
        return sound
    }

    private func idle(_ index: Int) -> LampColor {
        let star = index % 4 == 1 ? pow(max(0, sin(time * 1.1 + Double(index) * 2.4)), 18) * 0.55 : 0
        return LampColor(0.08, 0.02, 0.28).mixed(with: LampColor(0.65, 0.8, 1, white: 0.15), amount: star)
    }

    func upper(_ index: Int) -> LampColor {
        let rest = idle(index), ice = LampColor(0.65, 0.85, 1, white: 0.2)
        let distance = abs(Double(index) - 7.5)
        if phase == .idle { return rest }
        if phase == .charging {
            let progress = max(0, min(1, age / chargeDuration))
            let pulse = pow(max(0, cos(distance * 0.8 + age * 24)), 10)
            return rest.mixed(with: LampColor(1, 0.015, 0.01), amount: 0.25 + 0.65 * progress)
                .mixed(with: LampColor(1, 0.35, 0.12, white: 0.1), amount: pulse * (0.2 + 0.4 * progress))
        }
        if phase == .jump {
            let progress = max(0, min(1, (age - chargeDuration) / 0.4))
            let radius = progress * 9
            let pulse = max(0, 1 - abs(distance - radius) / 1.8)
            let wake = distance < radius ? max(0, 1 - (radius - distance) / 4) : 0
            return rest.mixed(with: LampColor(0.05, 0.3, 1), amount: wake * 0.8).mixed(with: ice, amount: pulse)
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
        if phase == .charging { return LampColor(0, 0, 0, white: 0.55 - 0.3 * age / chargeDuration) }
        if phase == .jump {
            let progress = max(0, min(1, (age - chargeDuration) / 0.4))
            return LampColor(0, 0, 0, white: 0.25).mixed(with: cool, amount: progress)
                .mixed(with: LampColor(0.8, 0.9, 1, white: 0.6), amount: sin(progress * .pi) * 0.9)
        }
        return warm.mixed(with: cool, amount: fade)
    }
}
