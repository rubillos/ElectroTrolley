#include "PassengerAnimation.h"
#include <cassert>
#include <cmath>

int main() {
    using PassengerAnimation::opacity;
    assert(opacity(0, 5) == 0 && opacity(5, 0) == 0);
    assert(opacity(-1, 5) == 0 && opacity(5, -1) == 0);
    assert(opacity(1, 1) == 1);
    assert(opacity(0.1f, 5) > 0 && opacity(0.1f, 5) < 1);
    assert(opacity(0.1f, 5) == opacity(5, 0.1f));
    assert(opacity(0.2f, 5) == 1 && opacity(5, 0.2f) == 1);

    // The first/last visible frame is faint at both firmware refresh rates.
    // Fade duration stays 200 ms, independent of the selected theme.
    for (int rate : {30, 100}) {
        const float frame = 1.0f / rate;
        const float first = opacity(frame, 5);
        assert(first > 0 && first < 0.08f);
        assert(std::fabs(first - opacity(5, frame)) < 0.000001f);
        float previous = 0;
        for (int step = 1; step <= rate; ++step) {
            const float current = opacity(float(step) / rate, 5);
            assert(current >= previous && current - previous <= 0.251f);
            previous = current;
        }
        assert(previous == 1);
    }
}
