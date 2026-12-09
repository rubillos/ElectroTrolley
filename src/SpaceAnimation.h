#pragma once

#include "WinterBells.h"

// Timed warp effects, independent of audio playback, motor control and Lighting.
// Keep TrolleySim/SpaceAnimation.swift in agreement with this model.
namespace Space {

using Color = WinterBells::Color;
using WinterBells::mix;
enum class Phase { idle, charging, jump, cruise, arrival };
enum class Sound { none, departure, reverse, arrival, cancel };

struct Animation {
    Phase phase = Phase::idle;
    float time = 0, age = 0, chargeDuration = 0.8f, travel = 0;
    float speedRatio = 0, stopSpeed = 1, fade = 0;
    int direction = 0, requestedDirection = 0;

    static int sign(float value) { return (value > 0) - (value < 0); }

    void reset(float speed = 0, float target = 0) {
        *this = Animation{};
        direction = sign(speed);
        requestedDirection = sign(target);
        speedRatio = std::clamp(std::fabs(speed) / 75, 0.0f, 1.0f);
        stopSpeed = std::max(0.001f, std::fabs(speed));
        fade = speed != 0 ? 1 : 0;
        phase = speed == 0 ? Phase::idle : target == 0 ? Phase::arrival : Phase::cruise;
    }

    // Commands interrupt effects immediately. Launches wait for actual ramped
    // motion in the requested direction, including reversals that skip zero.
    Sound command(float speed, float target) {
        const int next = sign(target), previous = requestedDirection;
        requestedDirection = next;
        if (next == 0) {
            if (previous == 0) return Sound::none;
            phase = speed == 0 ? Phase::idle : Phase::arrival;
            if (speed == 0) direction = 0;
            stopSpeed = std::max(0.001f, std::fabs(speed));
            fade = speed == 0 ? 0 : 1;
            return speed == 0 ? Sound::cancel : Sound::arrival;
        }
        if ((speed * target < 0 && previous != next) || phase == Phase::arrival) {
            phase = speed == 0 ? Phase::idle : Phase::cruise;
            return Sound::cancel;
        }
        return Sound::none;
    }

    Sound advance(float delta, float speed) {
        const float dt = std::clamp(delta, 0.0f, 0.1f);
        time += dt;
        speedRatio = std::clamp(std::fabs(speed) / 75, 0.0f, 1.0f);
        fade = requestedDirection == 0 ? std::clamp(std::fabs(speed) / stopSpeed, 0.0f, 1.0f) : 1;
        const int actual = sign(speed);
        Sound sound = Sound::none;
        if (requestedDirection == 0) {
            phase = actual == 0 ? Phase::idle : Phase::arrival;
            if (actual == 0) direction = 0;
        } else if (actual != 0 && actual == requestedDirection && actual != direction) {
            chargeDuration = direction == 0 ? 0.8f : 0;
            sound = direction == 0 ? Sound::departure : Sound::reverse;
            age = 0;
            phase = chargeDuration > 0 ? Phase::charging : Phase::jump;
        } else {
            age += dt;
            if (phase == Phase::charging || phase == Phase::jump) {
                phase = age + 0.00001f < chargeDuration ? Phase::charging
                    : age + 0.00001f < chargeDuration + 0.4f ? Phase::jump : Phase::cruise;
            }
        }
        if (actual != 0) direction = actual;
        // Positive motion leads at the front/left: stars stream to the rear/right.
        travel = std::fmod(travel + dt * 24 * speedRatio * direction, 16.0f);
        return sound;
    }

    Color idle(unsigned index) const {
        const float star = index % 4 == 1
            ? std::pow(std::max(0.0f, std::sin(time * 1.1f + float(index) * 2.4f)), 18) * 0.55f : 0;
        return mix({0.08f, 0.02f, 0.28f, 0}, {0.65f, 0.8f, 1, 0.15f}, star);
    }

    Color upper(unsigned index) const {
        const Color rest = idle(index), ice{0.65f, 0.85f, 1, 0.2f};
        const float distance = std::fabs(float(index) - 7.5f);
        if (phase == Phase::idle) return rest;
        if (phase == Phase::charging) {
            const float progress = std::clamp(age / chargeDuration, 0.0f, 1.0f);
            const float pulse = std::pow(std::max(0.0f, std::cos(distance * 0.8f + age * 24)), 10);
            return mix(mix(rest, {1, 0.015f, 0.01f, 0}, 0.25f + 0.65f * progress),
                       {1, 0.35f, 0.12f, 0.1f}, pulse * (0.2f + 0.4f * progress));
        }
        if (phase == Phase::jump) {
            const float progress = std::clamp((age - chargeDuration) / 0.4f, 0.0f, 1.0f);
            const float radius = progress * 9;
            const float pulse = std::max(0.0f, 1 - std::fabs(distance - radius) / 1.8f);
            const float wake = distance < radius ? std::max(0.0f, 1 - (radius - distance) / 4) : 0;
            return mix(mix(rest, {0.05f, 0.3f, 1, 0}, wake * 0.8f), ice, pulse);
        }
        Color color = rest;
        constexpr float stars[] = {0.6f, 6.2f, 11.5f};
        for (float star : stars) {
            float behind = std::fmod((star + travel - float(index)) * direction, 16.0f);
            if (behind < 0) behind += 16;
            const float headDistance = std::min(behind, 16 - behind);
            const float tail = std::exp(-behind / (0.45f + 3 * speedRatio * fade)) * fade;
            const float head = std::exp(-headDistance * headDistance / 0.4f);
            // Taper the tail at its head, keeping the wrapped profile continuous
            // even when the head's opacity falls below one during an arrival.
            color = mix(mix(color, {0.08f, 0.35f, 1, 0}, tail * 0.8f * (1 - head)), ice, head * fade);
        }
        return color;
    }

    Color lower(unsigned /*index*/) const {
        const Color warm{0, 0, 0, 0.65f}, cool{0.28f, 0.48f, 0.75f, 0.45f};
        if (phase == Phase::idle) return warm;
        if (phase == Phase::charging) return {0, 0, 0, 0.55f - 0.3f * age / chargeDuration};
        if (phase == Phase::jump) {
            const float progress = std::clamp((age - chargeDuration) / 0.4f, 0.0f, 1.0f);
            return mix(mix({0, 0, 0, 0.25f}, cool, progress), {0.8f, 0.9f, 1, 0.6f},
                       std::sin(progress * 3.14159265f) * 0.9f);
        }
        return mix(warm, cool, fade);
    }
};

} // namespace Space
