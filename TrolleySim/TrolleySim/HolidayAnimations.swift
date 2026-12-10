import Foundation

/// Mirrors src/HolidayAnimations.h; all colors precede gamma and global Lighting.
struct SugarPlumAnimation {
    static let breathSeconds = 4.0
    static let breathDipSeconds = 1.0
    private var idleTime = 0.0
    private var energy = 0.0, previousEnergy = 0.0, motion = 0.0, sinceTinkle = 10.0
    private var ages = [Double](repeating: 10, count: 8)
    private var strengths = [Double](repeating: 0, count: 8)
    private var nextTinkle = 0

    mutating func advance(by delta: Double, moving: Bool, stoppingFade: Double, sourceEnergy: Double) {
        let dt = max(0, min(0.1, delta))
        guard moving else {
            let nextIdleTime = (idleTime + dt).truncatingRemainder(dividingBy: Self.breathSeconds)
            self = Self(); idleTime = nextIdleTime
            return
        }
        idleTime = 0
        let level = max(0, min(1, sourceEnergy))
        sinceTinkle += dt
        for i in ages.indices { ages[i] += dt }
        motion = max(0, min(1, stoppingFade))
        let attack = level > 0.035 && level - previousEnergy > 0.018
        if level > 0.025 && sinceTinkle >= 0.11 && (attack || sinceTinkle >= 0.45) {
            let positions = [1, 5, 3, 7, 0, 4, 2, 6]
            let group = positions[nextTinkle]
            ages[group] = 0
            strengths[group] = 1
            nextTinkle = (nextTinkle + 1) % 8
            sinceTinkle = 0
        }
        energy += (level - energy) * (1 - exp(-dt / 0.18))
        previousEnergy = level
    }

    private func tinkle(_ group: Int) -> Double {
        strengths[group] * exp(-ages[group] / (0.11 + 0.14 * energy)) * motion
    }

    func upperPulse(_ index: Int) -> Double {
        let group = index / 2
        let distance = Double(index) - Double(group) * 2
        return tinkle(group) * exp(-distance * distance / 0.605)
    }

    func upper(_ index: Int) -> LampColor {
        let group = index / 2
        let accent = group % 2 != 0 ? LampColor(1, 0.4, 0.72) : LampColor(1, 0.7, 0.2)
        let dip = max(0, min(1, (idleTime - (Self.breathSeconds - Self.breathDipSeconds)) / Self.breathDipSeconds))
        let breath = 0.5 + 0.5 * cos(dip * 2 * .pi)
        return LampColor(0.36, 0.025, 0.5).scaled(breath).mixed(with: accent, amount: upperPulse(index))
    }

    func lowerPulse(_ index: Int) -> Double {
        let group = index / 3
        let distance = Double(index) - (Double(group) * 3 + 1)
        return tinkle(group) * exp(-distance * distance / 0.605)
    }

    func lower(_ index: Int) -> LampColor {
        return LampColor(0.45, 0.28, 0.65, white: 0.18)
            .mixed(with: .rgbwWhite, amount: lowerPulse(index))
    }
}

struct NorthernLightsAnimation {
    private var time = 0.0, energy = 0.0, previousEnergy = 0.0, motion = 0.0, sinceAccent = 10.0
    private var ages = [Double](repeating: 10, count: 3)
    private var strengths = [Double](repeating: 0, count: 3)
    private var nextRipple = 0

    mutating func advance(by delta: Double, moving: Bool, stoppingFade: Double, sourceEnergy: Double) {
        let dt = max(0, min(0.1, delta))
        motion = moving ? max(0, min(1, stoppingFade)) : 0
        time += dt * (0.22 + 0.78 * motion)
        sinceAccent += dt
        for i in ages.indices { ages[i] += dt }
        let level = moving ? max(0, min(1, sourceEnergy)) : 0
        let attack = level > 0.12 && level - previousEnergy > 0.035
        if attack && sinceAccent >= 0.22 {
            ages[nextRipple] = 0
            strengths[nextRipple] = 0.35 + 0.65 * level
            nextRipple = (nextRipple + 1) % 3
            sinceAccent = 0
        }
        energy += (level - energy) * (1 - exp(-dt / 0.18))
        previousEnergy = level
        if !moving {
            energy = 0
            sinceAccent = 10
            strengths = [Double](repeating: 0, count: 3)
        }
    }

    private func curtain(_ x: Double) -> LampColor {
        let wave = 0.5 + 0.5 * sin(x * 0.42 - time * 0.65 + 0.6 * sin(time * 0.33 + x * 0.18))
        let emerald = LampColor(0.01, 0.7, 0.18)
        let teal = LampColor(0.02, 0.65, 0.72)
        let violet = LampColor(0.44, 0.06, 0.75)
        let color = wave < 0.5 ? emerald.mixed(with: teal, amount: wave * 2)
            : teal.mixed(with: violet, amount: wave * 2 - 1)
        let glow = 0.5 + 0.5 * pow(0.5 + 0.5 * sin(x * 0.68 + time * 0.9), 1.3)
        return color.scaled(glow * (0.65 + 0.35 * energy * motion))
    }

    private func ripple(_ index: Int, count: Int) -> Double {
        let distance = abs((Double(index) + 0.5) / Double(count) * 2 - 1)
        var light = 0.0
        for i in 0..<3 {
            light += strengths[i] * max(0, 1 - abs(distance - ages[i] * 1.8) / 0.18)
                * exp(-ages[i] * 1.7)
        }
        return min(1, light) * motion
    }

    func upper(_ index: Int) -> LampColor {
        curtain(Double(index)).mixed(with: LampColor(0.8, 0.95, 1), amount: ripple(index, count: 16))
    }

    func lower(_ index: Int) -> LampColor {
        let interior = LampColor.warmWhite.scaled(0.78)
            .mixed(with: curtain(Double(index) * 16 / 24), amount: 0.2 * motion)
        return interior.mixed(with: LampColor(0.8, 0.95, 1, white: 0.25), amount: ripple(index, count: 24) * 0.8)
    }
}
