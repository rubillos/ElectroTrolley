#pragma once

#include <algorithm>
#include <cmath>

// Normalized, pre-gamma RGBW colors. The caller applies global Lighting.
// Keep the simulator's WinterBellsAnimation in agreement with this model.
namespace WinterBells {

struct Color { float r, g, b, w; };

inline Color mix(Color a, Color b, float amount) {
    const float t = std::clamp(amount, 0.0f, 1.0f);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t, a.w + (b.w - a.w) * t};
}

struct Animation {
    float time = 0, energy = 0, previousEnergy = 0, motion = 0;
    float sinceBell = 10, accentAge = 10;
    float ages[4] = {10, 10, 10, 10};
    float strengths[4] = {};
    unsigned nextGroup = 0;

    void reset() { *this = Animation{}; }

    void advance(float delta, bool moving, float stoppingFade, float sourceEnergy) {
        if (!moving) { reset(); return; }
        const float dt = std::clamp(delta, 0.0f, 0.1f);
        const float level = std::clamp(sourceEnergy, 0.0f, 1.0f);
        time += dt; sinceBell += dt; accentAge += dt;
        for (auto& age : ages) age += dt;
        motion = std::clamp(stoppingFade, 0.0f, 1.0f);

        // Advance four bell groups on source-audio attacks, with a gentle
        // repeating cadence between attacks. Silence produces no new pulses.
        const bool attack = level > 0.07f && level - previousEnergy > 0.04f;
        if (level > 0.025f && sinceBell >= 0.16f && (attack || sinceBell >= 0.38f)) {
            ages[nextGroup] = 0;
            strengths[nextGroup] = 0.65f + 0.35f * level;
            nextGroup = (nextGroup + 1) % 4;
            sinceBell = 0;
        }
        if (attack && level > 0.4f && level > energy * 1.25f && accentAge > 0.75f) {
            accentAge = 0;
        }
        energy += (level - energy) * (1 - std::exp(-dt / 0.22f));
        previousEnergy = level;
    }

    Color upper(unsigned index) const {
        const Color blue{0.02f, 0.07f, 0.32f, 0};
        const Color ice{0.72f, 0.9f, 1, 0};
        const Color gold{1, 0.65f, 0.12f, 0};
        const unsigned group = index / 4;
        const float pulse = strengths[group] * std::exp(-ages[group] / (0.16f + 0.4f * energy)) * motion;
        const float distance = std::fabs(float(index) - 7.5f);
        const float ripple = std::max(0.0f, 1 - std::fabs(distance - accentAge * 13) / 1.6f)
                             * std::exp(-accentAge * 2) * motion;
        return mix(mix(blue, ice, pulse), gold, ripple);
    }

    Color lower(unsigned index) const {
        const float candle = 0.78f + (0.18f * energy + 0.035f * std::sin(time * 2.2f)) * motion;
        const float sparkle = energy > 0.07f
            ? std::pow(std::max(0.0f, std::sin(time * 7 + float(index) * 2.39996f)), 20) * 0.32f * motion : 0;
        return mix({0, 0, 0, candle}, {0.72f, 0.9f, 1, 0}, sparkle);
    }
};

} // namespace WinterBells
