#pragma once

#include "WinterBells.h"

// Normalized RGBW models mirrored by the simulator before gamma/Lighting.
namespace HolidayAnimations {

using Color = WinterBells::Color;
using WinterBells::mix;

inline Color scale(Color color, float gain) {
    return {color.r * gain, color.g * gain, color.b * gain, color.w * gain};
}

struct SugarPlum {
    float energy = 0, previousEnergy = 0, motion = 0, sinceTinkle = 10;
    float ages[8] = {10, 10, 10, 10, 10, 10, 10, 10};
    float strengths[8] = {};
    unsigned nextTinkle = 0;

    void reset() { *this = SugarPlum{}; }

    void advance(float delta, bool moving, float stoppingFade, float sourceEnergy) {
        if (!moving) { reset(); return; }
        const float dt = std::clamp(delta, 0.0f, 0.1f);
        const float level = std::clamp(sourceEnergy, 0.0f, 1.0f);
        sinceTinkle += dt;
        for (auto& age : ages) age += dt;
        motion = std::clamp(stoppingFade, 0.0f, 1.0f);
        const bool attack = level > 0.035f && level - previousEnergy > 0.018f;
        if (level > 0.025f && sinceTinkle >= 0.11f && (attack || sinceTinkle >= 0.45f)) {
            constexpr unsigned positions[] = {1, 5, 3, 7, 0, 4, 2, 6};
            const unsigned group = positions[nextTinkle];
            ages[group] = 0;
            strengths[group] = 0.7f + 0.3f * level;
            nextTinkle = (nextTinkle + 1) % 8;
            sinceTinkle = 0;
        }
        energy += (level - energy) * (1 - std::exp(-dt / 0.18f));
        previousEnergy = level;
    }

    float tinkle(unsigned group) const {
        return strengths[group] * std::exp(-ages[group] / (0.11f + 0.14f * energy)) * motion;
    }

    Color upper(unsigned index) const {
        const unsigned group = index / 2;
        const float distance = float(index) - (float(group) * 2 + 0.3f);
        const float pulse = tinkle(group) * std::exp(-distance * distance / 0.605f);
        const Color accent = group % 2 ? Color{1, 0.4f, 0.72f, 0} : Color{1, 0.7f, 0.2f, 0};
        return mix({0.36f, 0.025f, 0.5f, 0}, accent, pulse);
    }

    Color lower(unsigned index) const {
        const Color lavender{0.45f, 0.28f, 0.65f, 0.18f};
        return mix(lavender, {0.7f, 0.8f, 1, 0.4f}, tinkle(index / 3) * 0.26f);
    }
};

struct NorthernLights {
    float time = 0, energy = 0, previousEnergy = 0, motion = 0, sinceAccent = 10;
    float ages[3] = {10, 10, 10};
    float strengths[3] = {};
    unsigned nextRipple = 0;

    void reset() { *this = NorthernLights{}; }

    void advance(float delta, bool moving, float stoppingFade, float sourceEnergy) {
        const float dt = std::clamp(delta, 0.0f, 0.1f);
        motion = moving ? std::clamp(stoppingFade, 0.0f, 1.0f) : 0;
        time += dt * (0.22f + 0.78f * motion);
        sinceAccent += dt;
        for (auto& age : ages) age += dt;
        const float level = moving ? std::clamp(sourceEnergy, 0.0f, 1.0f) : 0;
        const bool attack = level > 0.12f && level - previousEnergy > 0.035f;
        if (attack && sinceAccent >= 0.22f) {
            ages[nextRipple] = 0;
            strengths[nextRipple] = 0.35f + 0.65f * level;
            nextRipple = (nextRipple + 1) % 3;
            sinceAccent = 0;
        }
        energy += (level - energy) * (1 - std::exp(-dt / 0.18f));
        previousEnergy = level;
        if (!moving) {
            energy = 0;
            sinceAccent = 10;
            for (auto& strength : strengths) strength = 0;
        }
    }

    Color curtain(float x) const {
        const float wave = 0.5f + 0.5f * std::sin(x * 0.42f - time * 0.65f + 0.6f * std::sin(time * 0.33f + x * 0.18f));
        const Color emerald{0.01f, 0.7f, 0.18f, 0};
        const Color teal{0.02f, 0.65f, 0.72f, 0};
        const Color violet{0.44f, 0.06f, 0.75f, 0};
        const Color color = wave < 0.5f ? mix(emerald, teal, wave * 2) : mix(teal, violet, wave * 2 - 1);
        const float glow = 0.5f + 0.5f * std::pow(0.5f + 0.5f * std::sin(x * 0.68f + time * 0.9f), 1.3f);
        return scale(color, glow * (0.65f + 0.35f * energy * motion));
    }

    float ripple(unsigned index, unsigned count) const {
        const float distance = std::fabs((float(index) + 0.5f) / count * 2 - 1);
        float light = 0;
        for (unsigned i = 0; i < 3; ++i) {
            light += strengths[i] * std::max(0.0f, 1 - std::fabs(distance - ages[i] * 1.8f) / 0.18f)
                     * std::exp(-ages[i] * 1.7f);
        }
        return std::min(1.0f, light) * motion;
    }

    Color upper(unsigned index) const {
        return mix(curtain(float(index)), {0.8f, 0.95f, 1, 0}, ripple(index, 16));
    }

    Color lower(unsigned index) const {
        const Color interior = mix({0, 0, 0, 0.78f}, curtain(float(index) * 16 / 24), 0.2f * motion);
        return mix(interior, {0.8f, 0.95f, 1, 0.25f}, ripple(index, 24) * 0.8f);
    }
};

} // namespace HolidayAnimations
