#include "HolidayAnimations.h"
#include <cassert>
#include <fstream>
#include <iomanip>

bool near(float actual, float expected) { return std::fabs(actual - expected) < 0.00001f; }
bool white(HolidayAnimations::Color color) { return color.r == 1 && color.g == 1 && color.b == 1 && color.w == 1; }

int main(int argc, char** argv) {
    assert(argc == 2);
    HolidayAnimations::SugarPlum sugar;
    const auto plum = sugar.upper(2);
    const auto lavender = sugar.lower(3);
    sugar.advance(0.1f, true, 1, 0);
    assert(sugar.upper(2).r == plum.r);
    sugar.advance(0.1f, true, 1, 0.4f);
    assert(sugar.upper(2).r > plum.r && sugar.lower(3).b > lavender.b);
    sugar.advance(0.1f, true, 0, 1);
    assert(sugar.upper(2).r == plum.r && sugar.lower(3).b == lavender.b);
    sugar.advance(0.1f, false, 1, 1);
    assert(sugar.upper(2).r == plum.r && sugar.lower(3).b == lavender.b);

    // Even soft musical attacks reach the full pink/gold accent and a full
    // RGBW-white interior head. Brightness changes the decay, not the peak.
    for (float level : {0.04f, 1.0f}) {
        sugar.reset();
        sugar.advance(0.1f, true, 1, level);
        assert(sugar.upper(2).r == 1 && near(sugar.upper(2).g, 0.4f) && near(sugar.upper(2).b, 0.72f));
        assert(white(sugar.lower(4)));
        assert(sugar.lower(3).w > lavender.w && sugar.lower(3).w < 1);
        assert(near(sugar.lower(3).w, sugar.lower(5).w));
        assert(sugar.lower(1).w == lavender.w);
        sugar.advance(0.05f, true, 1, 0);
        assert(sugar.upper(2).r > plum.r && sugar.upper(2).r < 1);
        assert(sugar.lower(4).w > lavender.w && sugar.lower(4).w < 1);
        sugar.advance(0.1f, true, 0, 0);
        assert(sugar.upper(2).r == plum.r && sugar.lower(4).w == lavender.w);
    }

    // Successive attacks place localized twinkles throughout all 24 passenger
    // pixels, rather than illuminating an entire three-pixel section equally.
    sugar.reset();
    bool interiorGroups[8] = {};
    for (unsigned attack = 0; attack < 8; ++attack) {
        sugar.advance(0.06f, true, 1, 0);
        sugar.advance(0.06f, true, 1, 0.4f);
        unsigned heads = 0;
        for (unsigned i = 0; i < 24; ++i) {
            if (!white(sugar.lower(i))) continue;
            assert(i % 3 == 1);
            assert(!interiorGroups[i / 3]);
            interiorGroups[i / 3] = true;
            assert(sugar.upper(i / 3 * 2).r == 1);
            assert(sugar.lower(i - 1).w < 1 && sugar.lower(i + 1).w < 1);
            ++heads;
        }
        assert(heads == 1);
    }
    for (bool visited : interiorGroups) assert(visited);
    sugar.reset();
    sugar.advance(0.1f, true, 0.4f, 1);
    assert(near(sugar.upper(2).r, plum.r + (1 - plum.r) * 0.4f));
    assert(near(sugar.lower(4).w, lavender.w + (1 - lavender.w) * 0.4f));
    sugar.advance(0.1f, false, 1, 1);
    assert(sugar.upper(2).r == plum.r && sugar.lower(4).w == lavender.w);

    // Stopped upper lamps stay fully on for most of each four-second cycle,
    // with a brief fade through black and back. The interior stays lavender.
    sugar.reset();
    float previousBlue = plum.b;
    unsigned fullyOn = 0;
    for (unsigned frame = 0; frame <= 160; ++frame) {
        if (frame != 0) sugar.advance(0.05f, false, 1, 1);
        const auto color = sugar.upper(0);
        for (unsigned i = 0; i < 16; ++i) {
            const auto pixel = sugar.upper(i);
            assert(near(pixel.r, color.r) && near(pixel.g, color.g) && near(pixel.b, color.b) && pixel.w == 0);
            assert(sugar.upperPulse(i) == 0);
        }
        for (unsigned i = 0; i < 24; ++i) {
            const auto pixel = sugar.lower(i);
            assert(pixel.r == lavender.r && pixel.g == lavender.g && pixel.b == lavender.b && pixel.w == lavender.w);
            assert(sugar.lowerPulse(i) == 0);
        }
        const unsigned cycleFrame = frame % 80;
        const float gain = cycleFrame <= 60 ? 1 : cycleFrame == 65 || cycleFrame == 75 ? 0.5f : cycleFrame == 70 ? 0 : -1;
        if (gain >= 0) {
            assert(near(color.r, plum.r * gain) && near(color.g, plum.g * gain) && near(color.b, plum.b * gain));
        }
        if (cycleFrame <= 60) ++fullyOn;
        if (cycleFrame > 60 && cycleFrame <= 70) assert(color.b <= previousBlue + 0.00001f);
        if (cycleFrame > 70 || (cycleFrame == 0 && frame != 0)) assert(color.b >= previousBlue - 0.00001f);
        previousBlue = color.b;
    }
    assert(fullyOn >= 120); // At least three quarters of the sampled time stays fully lit.
    // Motion restores the normal plum base and a later stop restarts the breath.
    for (unsigned frame = 0; frame < 70; ++frame) sugar.advance(0.05f, false, 1, 1);
    assert(near(sugar.upper(0).b, 0));
    sugar.advance(0.05f, true, 1, 0);
    assert(sugar.upper(0).r == plum.r && sugar.upper(0).b == plum.b);
    sugar.advance(0, false, 1, 1);
    assert(sugar.upper(0).r == plum.r && sugar.upper(0).b == plum.b);
    HolidayAnimations::SugarPlum clamped, reference;
    clamped.advance(-1, false, 1, 1);
    assert(clamped.upper(0).r == plum.r);
    for (unsigned frame = 0; frame < 30; ++frame) {
        clamped.advance(0.1f, false, 1, 1);
        reference.advance(0.1f, false, 1, 1);
    }
    clamped.advance(10, false, 1, 1);
    reference.advance(0.1f, false, 1, 1);
    assert(clamped.upper(0).r == reference.upper(0).r);

    HolidayAnimations::NorthernLights quiet, accent;
    quiet.advance(0.1f, true, 1, 0);
    accent.advance(0.1f, true, 1, 1);
    assert(accent.upper(7).r > quiet.upper(7).r);
    assert(accent.lower(11).b > quiet.lower(11).b);
    accent.advance(0.1f, false, 1, 1);
    assert(accent.lower(11).r == 0 && accent.lower(11).w == 0.78f);
    const auto idle = accent.upper(7);
    for (unsigned i = 0; i < 10; ++i) accent.advance(0.1f, false, 1, 1);
    assert(accent.upper(7).b != idle.b); // A quiet aurora continues when stopped.

    // Compare both firmware animations with Swift through music, stopping,
    // rest, restart, and input clamping; all emitted channels must stay valid.
    sugar.reset(); accent.reset();
    std::ofstream fixture(argv[1]);
    fixture << std::setprecision(9);
    for (unsigned frame = 0; frame < 540; ++frame) {
        const bool moving = (frame >= 4 && frame < 320) || frame >= 500;
        const float fade = frame < 300 || frame >= 500 ? 1 : std::max(0.0f, float(320 - int(frame)) / 20);
        const float energy = frame == 50 ? -0.5f : frame == 100 ? 1.5f
            : frame % 7 == 0 ? (frame % 21 == 0 ? 0.9f : 0.35f) : 0.04f;
        sugar.advance(0.05f, moving, fade, energy);
        accent.advance(0.05f, moving, fade, energy);
        fixture << 0.05f << ' ' << moving << ' ' << fade << ' ' << energy;
        const auto output = [&](HolidayAnimations::Color color) {
            for (float value : {color.r, color.g, color.b, color.w}) {
                assert(std::isfinite(value) && value >= 0 && value <= 1);
                fixture << ' ' << value;
            }
        };
        for (unsigned i = 0; i < 16; ++i) output(sugar.upper(i));
        for (unsigned i = 0; i < 24; ++i) output(sugar.lower(i));
        for (unsigned i = 0; i < 16; ++i) output(accent.upper(i));
        for (unsigned i = 0; i < 24; ++i) output(accent.lower(i));
        fixture << '\n';
    }
}
