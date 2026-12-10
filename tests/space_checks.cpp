#include "SpaceAnimation.h"
#include <cassert>
#include <fstream>
#include <iomanip>
#include <vector>

using Space::Phase;
using Space::Sound;

bool white(Space::Color color) { return color.r == 1 && color.g == 1 && color.b == 1 && color.w == 1; }
bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }
std::vector<Sound> advance(Space::Animation& warp, unsigned frames) {
    std::vector<Sound> sounds;
    for (unsigned i = 0; i < frames; ++i) {
        const auto sound = warp.advance(0.01f);
        if (sound != Sound::none) sounds.push_back(sound);
    }
    return sounds;
}

int main(int argc, char** argv) {
    assert(argc == 2);
    assert(Space::Animation::boostedControl(5) == 15);
    assert(Space::Animation::boostedControl(-5) == -15);
    assert(Space::Animation::boostedControl(100) == 70);
    assert(Space::Animation::boostedControl(-100) == -70);
    Space::Animation warp;
    assert(warp.command(0, 5) == Sound::departure);
    assert(advance(warp, 130).empty());
    assert(near(warp.motorSpeed, 36.75f * 0.3f / 2) && !warp.ambience);
    assert(advance(warp, 129).empty());
    const float beforeJump = warp.motorSpeed;
    assert(near(beforeJump, 36.75f * 0.3f * 2.59f / 2.6f));
    assert(warp.phase == Phase::charging && warp.impactFlash() == 0);
    assert(advance(warp, 1) == std::vector<Sound>{Sound::ambience});
    assert(near(warp.motorSpeed, 36.75f) && warp.requested == 5 && warp.phase == Phase::jump);
    assert(warp.motorSpeed - beforeJump > 36.75f * 0.7f);
    for (unsigned i = 0; i < 16; ++i) assert(white(warp.upper(i)));
    for (unsigned i = 0; i < 24; ++i) assert(white(warp.lower(i)));
    advance(warp, 4);
    assert(white(warp.upper(0)) && white(warp.lower(23)));
    float previousWhite = 1;
    for (unsigned i = 0; i < 3; ++i) {
        advance(warp, 10);
        assert(warp.lower(0).w < previousWhite && warp.lower(0).w > 0.45f);
        previousWhite = warp.lower(0).w;
    }
    advance(warp, 6);
    assert(warp.phase == Phase::cruise && warp.impactFlash() == 0);
    assert(warp.command(warp.motorSpeed, 50) == Sound::none);
    advance(warp, 100);
    assert(warp.motorSpeed == 61.5f); // 70% on the control scale, not PWM.
    assert(warp.command(warp.motorSpeed, 0) == Sound::arrival && !warp.ambience);
    advance(warp, 150);
    assert(near(warp.motorSpeed, 30.75f));
    assert(warp.command(warp.motorSpeed, 0) == Sound::none); // Stop cannot restart warp-out.
    advance(warp, 150);
    assert(warp.motorSpeed == 0 && warp.phase == Phase::idle);
    assert(Space::arrivalClipSeconds > Space::stopSeconds); // Sound tail finishes independently.

    // The 30% buildup is a fraction of final mapped PWM, including reverse
    // departures, the 70% control cap, and custom motor limits.
    for (float control : {-100.0f, -5.0f, 5.0f, 100.0f}) {
        warp.reset();
        const float finalPWM = Space::Animation::boostedPWM(control, 20, 80);
        assert(warp.command(0, control, 20, 80) == Sound::departure);
        assert(advance(warp, 259).empty());
        assert(near(warp.motorSpeed, finalPWM * 0.3f * 2.59f / 2.6f));
        assert(warp.phase == Phase::charging && warp.impactFlash() == 0);
        assert(advance(warp, 1) == std::vector<Sound>{Sound::ambience});
        assert(near(warp.motorSpeed, finalPWM) && warp.impactFlash() == 1);
    }

    // Retarget a charging trip without replaying warp.wav or moving its cue.
    warp.reset();
    warp.command(0, 5);
    advance(warp, 100);
    const auto before = warp.motorSpeed;
    assert(warp.command(before, 10) == Sound::none && warp.motorSpeed == before);
    assert(advance(warp, 159).empty());
    assert(near(warp.motorSpeed, before + (43.5f * 0.3f - before) * 1.59f / 1.6f));
    assert(warp.phase == Phase::charging && warp.impactFlash() == 0);
    assert(advance(warp, 1) == std::vector<Sound>{Sound::ambience});
    assert(near(warp.motorSpeed, 43.5f) && warp.phase == Phase::jump);

    // Reversal plays one flip and follows the normal 50 PWM points/s ramp,
    // keeping ambience without warp-out, another startup, or a white flash.
    assert(warp.command(warp.motorSpeed, -5) == Sound::reverse);
    assert(warp.phase == Phase::cruise && warp.ambience && near(warp.motorSpeed, 43.5f));
    assert(advance(warp, 50).empty());
    assert(near(warp.motorSpeed, 18.5f));
    assert(warp.command(warp.motorSpeed, -5) == Sound::none);
    assert(warp.command(warp.motorSpeed, -10) == Sound::none); // Still physically moving forward.
    assert(advance(warp, 37).empty());
    assert(near(warp.motorSpeed, 0) && warp.phase == Phase::cruise && warp.ambience);
    for (unsigned frame = 0; frame < 87; ++frame) {
        assert(warp.advance(0.01f) == Sound::none);
        assert(warp.impactFlash() == 0 && warp.phase == Phase::cruise && warp.ambience);
    }
    assert(near(warp.motorSpeed, -43.5f));

    // A flip during startup replaces its remaining timed ramp immediately.
    warp.reset(); warp.command(0, 5); advance(warp, 50);
    const auto chargingSpeed = warp.motorSpeed;
    assert(warp.command(chargingSpeed, -5) == Sound::reverse);
    assert(warp.motorSpeed == chargingSpeed && warp.ambience);
    assert(advance(warp, 10).empty());
    assert(near(warp.motorSpeed, chargingSpeed - 5));
    assert(advance(warp, 300).empty());
    assert(near(warp.motorSpeed, -36.75f) && warp.impactFlash() == 0);

    // Flipping a target back before the motor crosses zero is another reversal.
    assert(warp.command(warp.motorSpeed, 5) == Sound::reverse);
    advance(warp, 10);
    assert(warp.command(warp.motorSpeed, -5) == Sound::reverse);
    assert(advance(warp, 100).empty() && near(warp.motorSpeed, -36.75f));

    // The physical lead delays both acceleration and the flash. Ambience is
    // queued ahead of the flash by that same lead, for an audible handoff.
    constexpr float latency = float(5 * 576 + 64) / 11025;
    warp.reset();
    warp.command(0, 100, 30, 75, latency);
    float flashAt = 0, ambienceAt = 0;
    for (unsigned frame = 1; frame <= 400; ++frame) {
        const float elapsed = frame * 0.01f;
        const float previousPWM = warp.motorSpeed;
        const auto sound = warp.advance(0.01f);
        if (sound == Sound::ambience) ambienceAt = elapsed;
        if (elapsed < latency) assert(warp.motorSpeed == 0);
        if (elapsed < latency + 2.6f) {
            assert(warp.impactFlash() == 0 && warp.motorSpeed <= 61.5f * 0.3f);
            assert(near(warp.motorSpeed, 61.5f * 0.3f * std::max(0.0f, elapsed - latency) / 2.6f));
        }
        if (flashAt == 0 && warp.impactFlash() == 1) {
            flashAt = elapsed;
            assert(warp.motorSpeed == 61.5f);
            assert(previousPWM <= 61.5f * 0.3f && warp.motorSpeed - previousPWM >= 61.5f * 0.7f);
        }
    }
    assert(near(ambienceAt, 2.6f));
    assert(flashAt >= latency + 2.6f && flashAt < latency + 2.61f);
    assert(warp.command(warp.motorSpeed, 0, 30, 75, latency) == Sound::arrival);
    advance(warp, 26);
    assert(warp.motorSpeed == 61.5f);
    advance(warp, 300);
    assert(warp.motorSpeed > 0);
    advance(warp, 1);
    assert(warp.motorSpeed == 0);

    // Normal reversal has no hardware audio lead or stop-tail pause.
    warp.reset(61.5f, 100, 30, 75, latency);
    assert(warp.command(warp.motorSpeed, -100, 30, 75, latency) == Sound::reverse);
    advance(warp, 10);
    assert(near(warp.motorSpeed, 56.5f) && warp.ambience);
    assert(advance(warp, 236).empty());
    assert(near(warp.motorSpeed, -61.5f) && warp.phase == Phase::cruise);

    // Stop still has its timed ramp; an opposite command replaces it with a flip.
    assert(warp.command(warp.motorSpeed, 0) == Sound::arrival);
    advance(warp, 100);
    const auto stoppingSpeed = warp.motorSpeed;
    assert(warp.command(stoppingSpeed, 5) == Sound::reverse);
    assert(warp.motorSpeed == stoppingSpeed && warp.phase == Phase::cruise && warp.ambience);
    advance(warp, 10);
    assert(near(warp.motorSpeed, stoppingSpeed + 5));
    assert(warp.command(warp.motorSpeed, 5) == Sound::none);

    // Interrupt a departure, then override a stop without an instantaneous PWM jump.
    warp.reset(); warp.command(0, 5); advance(warp, 50);
    const auto interrupted = warp.motorSpeed;
    assert(warp.command(interrupted, 0) == Sound::arrival);
    advance(warp, 100);
    assert(near(warp.motorSpeed, interrupted * 2 / 3));
    const auto resuming = warp.motorSpeed;
    assert(warp.command(resuming, 10) == Sound::departure && warp.motorSpeed == resuming);
    warp.reset(50, 5);
    assert(warp.ambience && warp.phase == Phase::cruise && warp.impactFlash() == 0);
    advance(warp, 100);
    assert(near(warp.motorSpeed, 36.75f));

    // Cross-language fixtures exercise complete motion/sound/RGBW sequences,
    // live speed/limit edits, reversals, interrupted launches and theme adoption.
    std::ofstream fixture(argv[1]);
    fixture << std::setprecision(9);
    warp.reset();
    float control = 0, minimum = 30, maximum = 75;
    for (unsigned frame = 0; frame < 3700; ++frame) {
        bool command = false, reset = false;
        float beforePWM = warp.motorSpeed;
        switch (frame) {
            case 5: control = 5; command = true; break;
            case 200: control = 10; command = true; break;
            case 400: control = 40; command = true; break;
            case 500: control = -5; command = true; break;
            case 510: control = -5; command = true; break;
            case 520: control = -10; command = true; break;
            case 530: control = 5; command = true; break;
            case 540: control = -5; command = true; break;
            case 1300: case 1800: case 2800: control = 0; command = true; break;
            case 1400: control = 5; command = true; break;
            case 1500: control = 0; command = true; break;
            case 1750: control = -30; command = true; break;
            case 1760: control = 20; command = true; break;
            case 1900: control = 20; command = true; break;
            case 2500: beforePWM = 55; control = 20; minimum = 10; maximum = 65; reset = true; break;
            case 2600: minimum = 15; maximum = 75; command = true; break;
            default: break;
        }
        if (reset) warp.reset(beforePWM, control, minimum, maximum);
        const auto commandSound = command ? warp.command(beforePWM, control, minimum, maximum) : Sound::none;
        const auto sound = warp.advance(0.01f);
        fixture << reset << ' ' << command << ' ' << beforePWM << ' ' << control << ' ' << minimum << ' ' << maximum
                << ' ' << int(commandSound) << ' ' << int(sound) << ' ' << int(warp.phase)
                << ' ' << warp.motorSpeed << ' ' << warp.ambience;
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
