#pragma once

#include "WinterBells.h"

// Space's timed sound cues, PWM ramp, and normalized RGBW animation.
// Keep TrolleySim/SpaceAnimation.swift in agreement with this model.
namespace Space {

using Color = WinterBells::Color;
using WinterBells::mix;
enum class Phase { idle, charging, jump, cruise, arrival };
enum class Sound { none, departure, ambience, arrival, cancel, reverse };
constexpr float chargeSeconds = 2.6f;
constexpr float chargeSpeedFraction = 0.3f;
constexpr float stopSeconds = 3.0f;
constexpr float arrivalClipSeconds = 44786.0f / 11025;

struct Animation {
    Phase phase = Phase::idle;
    float time = 0, age = 0, travel = 0, outputLatency = 0;
    float motorSpeed = 0, requested = 0, target = 0;
    float rampStart = 0, rampAge = 0, rampSeconds = chargeSeconds;
    float speedRatio = 0, fade = 0;
    int direction = 0;
    bool ambience = false;

    static int sign(float value) { return (value > 0) - (value < 0); }

    static float boostedControl(float control) {
        return sign(control) * std::min(70.0f, std::fabs(control) * 3);
    }
    static float boostedPWM(float control, float minimum, float maximum) {
        const float boosted = boostedControl(control);
        return boosted == 0 ? 0 : sign(boosted) * (minimum + std::fabs(boosted) / 100 * (maximum - minimum));
    }
    float audibleAge() const { return std::max(0.0f, age - outputLatency); }

    void reset(float speed = 0, float control = 0, float minimum = 30, float maximum = 75, float latency = 0) {
        *this = Animation{};
        motorSpeed = speed;
        requested = control;
        target = boostedPWM(control, minimum, maximum);
        outputLatency = std::max(0.0f, latency);
        rampStart = speed;
        direction = sign(speed);
        speedRatio = std::clamp(std::fabs(speed) / 75, 0.0f, 1.0f);
        fade = speed != 0 ? 1 : 0;
        phase = speed == 0 ? Phase::idle : control == 0 ? Phase::arrival : Phase::cruise;
        ambience = phase == Phase::cruise;
    }

    Sound depart() {
        phase = Phase::charging;
        age = rampAge = 0;
        rampStart = motorSpeed;
        rampSeconds = chargeSeconds;
        ambience = false;
        return Sound::departure;
    }

    Sound arrive() {
        phase = Phase::arrival;
        age = 0;
        rampStart = motorSpeed;
        ambience = false;
        return Sound::arrival;
    }

    Sound command(float speed, float control, float minimum = 30, float maximum = 75, float latency = 0) {
        const float previous = requested;
        motorSpeed = speed;
        requested = std::clamp(control, -100.0f, 100.0f);
        const float nextTarget = boostedPWM(requested, minimum, maximum);
        const bool changed = nextTarget != target;
        target = nextTarget;
        outputLatency = std::max(0.0f, latency);
        if (requested == 0) {
            if (phase == Phase::arrival || (previous == 0 && speed == 0)) return Sound::none;
            return arrive();
        }
        if (previous * requested < 0 || (previous == 0 && speed * requested < 0)) {
            // Flip straight through zero using the normal cruise ramp. Base
            // the cue on the command change, so edits during the ramp do not
            // keep replaying it while physical motion still opposes the target.
            phase = Phase::cruise;
            age = 0;
            ambience = true;
            return Sound::reverse;
        }
        if (phase == Phase::arrival) return depart();
        if (previous == 0 || phase == Phase::idle) return depart();
        if (changed && phase == Phase::charging) {
            rampStart = motorSpeed;
            rampAge = 0;
            rampSeconds = std::max(0.001f, chargeSeconds - audibleAge());
        }
        return Sound::none;
    }

    Sound advance(float delta) {
        const float dt = std::clamp(delta, 0.0f, 0.1f);
        time = std::fmod(time + dt, 6.28318530718f / 1.1f);
        const float previousAudioAge = audibleAge();
        age += dt;
        Sound sound = Sound::none;
        if (phase == Phase::charging || phase == Phase::jump) {
            if (phase == Phase::charging) {
                rampAge += audibleAge() - previousAudioAge;
                const float progress = std::clamp(rampAge / rampSeconds, 0.0f, 1.0f);
                const float chargeTarget = target * chargeSpeedFraction;
                motorSpeed = rampStart + (chargeTarget - rampStart) * progress;
                // The remaining speed arrives as a warp jump on the same
                // compensated frame as the impact flash, never before it.
                if (audibleAge() + 0.00001f >= chargeSeconds) motorSpeed = target;
            } else {
                motorSpeed += std::clamp(target - motorSpeed, -50 * dt, 50 * dt);
            }
            // Queue ambience early enough that it reaches the speaker at the
            // compensated flash, while the tail of warp.wav keeps playing.
            if (!ambience && age + 0.00001f >= chargeSeconds) {
                ambience = true;
                sound = Sound::ambience;
            }
            phase = audibleAge() + 0.00001f < chargeSeconds ? Phase::charging
                : audibleAge() + 0.00001f < chargeSeconds + 0.4f ? Phase::jump : Phase::cruise;
        } else if (phase == Phase::arrival) {
            motorSpeed = rampStart * (1 - std::clamp(audibleAge() / stopSeconds, 0.0f, 1.0f));
            if (audibleAge() + 0.00001f >= stopSeconds) motorSpeed = 0;
            if (motorSpeed == 0 && requested == 0) phase = Phase::idle;
        } else if (phase == Phase::cruise) {
            motorSpeed += std::clamp(target - motorSpeed, -50 * dt, 50 * dt);
        } else {
            motorSpeed = 0;
        }
        speedRatio = std::clamp(std::fabs(motorSpeed) / 75, 0.0f, 1.0f);
        fade = phase == Phase::arrival ? std::clamp(1 - audibleAge() / stopSeconds, 0.0f, 1.0f)
            : motorSpeed == 0 ? 0 : 1;
        direction = sign(motorSpeed);
        // Positive motion leads at the front/left: stars stream to the rear/right.
        travel = std::fmod(travel + dt * 24 * speedRatio * direction, 16.0f);
        return sound;
    }

    Color idle(unsigned index) const {
        const float star = index % 4 == 1
            ? std::pow(std::max(0.0f, std::sin(time * 1.1f + float(index) * 2.4f)), 18) * 0.55f : 0;
        return mix({0.08f, 0.02f, 0.28f, 0}, {0.65f, 0.8f, 1, 0.15f}, star);
    }

    float impactFlash() const {
        if (phase != Phase::jump) return 0;
        // The audio impact starts at chargeSeconds. Hold through its attack
        // and at least one 30 Hz simulator frame, then smoothly fade the flash.
        const float t = std::clamp((audibleAge() - chargeSeconds - 0.05f) / 0.35f, 0.0f, 1.0f);
        return 1 - t * t * (3 - 2 * t);
    }

    Color upper(unsigned index) const {
        const Color rest = idle(index), ice{0.65f, 0.85f, 1, 0.2f};
        const float distance = std::fabs(float(index) - 7.5f);
        if (phase == Phase::idle || (phase == Phase::charging && age < outputLatency)) return rest;
        if (phase == Phase::charging) {
            const float progress = std::clamp(audibleAge() / chargeSeconds, 0.0f, 1.0f);
            const float pulse = std::pow(std::max(0.0f, std::cos(distance * 0.8f + audibleAge() * 24)), 10);
            return mix(mix(rest, {1, 0.015f, 0.01f, 0}, 0.25f + 0.65f * progress),
                       {1, 0.35f, 0.12f, 0.1f}, pulse * (0.2f + 0.4f * progress));
        }
        if (phase == Phase::jump) {
            const float progress = std::clamp((audibleAge() - chargeSeconds) / 0.4f, 0.0f, 1.0f);
            const float radius = progress * 9;
            const float pulse = std::max(0.0f, 1 - std::fabs(distance - radius) / 1.8f);
            const float wake = distance < radius ? std::max(0.0f, 1 - (radius - distance) / 4) : 0;
            const Color warp = mix(mix(rest, {0.05f, 0.3f, 1, 0}, wake * 0.8f), ice, pulse);
            return mix(warp, {1, 1, 1, 1}, impactFlash());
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
        if (phase == Phase::charging && age < outputLatency) return warm;
        if (phase == Phase::charging) return {0, 0, 0, 0.55f - 0.3f * audibleAge() / chargeSeconds};
        if (phase == Phase::jump) {
            return mix(cool, {1, 1, 1, 1}, impactFlash());
        }
        return mix(warm, cool, fade);
    }
};

} // namespace Space
