#include "SpaceAnimation.h"
#include <cassert>
#include <fstream>
#include <iomanip>

int main(int argc, char** argv) {
    using Space::Phase;
    using Space::Sound;
    assert(argc == 2);
    Space::Animation warp;
    assert(warp.command(0, 52.5f) == Sound::none);
    assert(warp.advance(0.01f, 1) == Sound::departure && warp.phase == Phase::charging);
    for (unsigned i = 0; i < 80; ++i) assert(warp.advance(0.01f, 40) == Sound::none);
    assert(warp.phase == Phase::jump);
    for (unsigned i = 0; i < 40; ++i) warp.advance(0.01f, 52.5f);
    assert(warp.phase == Phase::cruise);
    assert(warp.command(52.5f, 65) == Sound::none);
    assert(warp.advance(0.01f, 54) == Sound::none);
    assert(warp.command(54, -40) == Sound::cancel);
    assert(warp.advance(0.01f, 1) == Sound::none);
    assert(warp.advance(0.01f, 0) == Sound::none); // Preserve reversal through exact zero.
    assert(warp.advance(0.01f, -1) == Sound::reverse && warp.phase == Phase::jump);
    assert(warp.advance(0.01f, -2) == Sound::none);
    assert(warp.command(-2, 0) == Sound::arrival && warp.phase == Phase::arrival);
    warp.advance(0.01f, -1);
    const float fade = warp.fade;
    assert(warp.command(-1, 0) == Sound::none); // Repeated Stop cannot restart the fade/sound.
    assert(warp.fade == fade);
    warp.advance(0.01f, 0);
    assert(warp.phase == Phase::idle && warp.lower(0).w == 0.65f);
    warp.command(0, -50);
    assert(warp.advance(0.01f, -1) == Sound::departure);
    assert(warp.command(-1, 0) == Sound::arrival); // Stop interrupts charging.
    warp.advance(0.01f, 0);
    assert(warp.phase == Phase::idle);

    warp.reset(50, 50); // Selecting Space while moving adopts cruise silently.
    assert(warp.phase == Phase::cruise && warp.advance(0.01f, 50) == Sound::none);
    warp.command(50, -50);
    warp.advance(0.01f, 0.5f);
    assert(warp.advance(0.01f, -0.5f) == Sound::reverse); // A ramp can skip zero.
    warp.command(-0.5f, 0);
    assert(warp.command(-0.5f, -50) == Sound::cancel); // Resume without a fresh departure.
    assert(warp.advance(0.01f, -1) == Sound::none);

    // Run actual ramped trips at 100 Hz and compare every state/event and RGBW
    // channel with Swift. Include slider changes, both directions, interrupted
    // departures, Auto-like repetitions, and selecting Space during motion.
    std::ofstream fixture(argv[1]);
    fixture << std::setprecision(9);
    warp.reset();
    float speed = 0, target = 0;
    for (unsigned frame = 0; frame < 1400; ++frame) {
        bool command = false, reset = false;
        switch (frame) {
            case 5: case 600: case 900: target = 52.5f; command = true; break;
            case 190: target = 75; command = true; break;
            case 210: target = 38; command = true; break;
            case 250: case 620: case 1000: target = -52.5f; command = true; break;
            case 430: case 440: case 700: case 905: case 1190: target = 0; command = true; break;
            case 850: warp.reset(speed = 50, target = 50); reset = true; break;
            default: break;
        }
        const auto commandSound = command ? warp.command(speed, target) : Sound::none;
        fixture << reset << ' ' << command << ' ' << speed << ' ' << target << ' ' << int(commandSound);
        speed += std::clamp(target - speed, -0.5f, 0.5f);
        const auto sound = warp.advance(0.01f, speed);
        fixture << ' ' << speed << ' ' << int(sound) << ' ' << int(warp.phase);
        const auto output = [&](Space::Color color) {
            for (float value : {color.r, color.g, color.b, color.w}) {
                assert(std::isfinite(value) && value >= 0 && value <= 1);
                fixture << ' ' << value;
            }
        };
        for (unsigned i = 0; i < 16; ++i) output(warp.upper(i));
        for (unsigned i = 0; i < 24; ++i) output(warp.lower(i));
        fixture << '\n';
    }
}
