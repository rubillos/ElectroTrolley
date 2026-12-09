#pragma once

#include <algorithm>

namespace PassengerAnimation {

constexpr float fadeSeconds = 0.2f;

// Fade shadow opacity rather than changing its width. Both endpoints are
// transparent so starting/finishing the animation cannot pop a dark pixel.
inline float opacity(float elapsedSeconds, float remainingSeconds) {
    const float t = std::clamp(std::min(elapsedSeconds, remainingSeconds) / fadeSeconds, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

} // namespace PassengerAnimation
