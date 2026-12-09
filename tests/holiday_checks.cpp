#include "HolidayAnimations.h"
#include <cassert>
#include <fstream>
#include <iomanip>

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
    for (unsigned frame = 0; frame < 360; ++frame) {
        const bool moving = (frame >= 4 && frame < 320) || frame >= 340;
        const float fade = frame < 300 || frame >= 340 ? 1 : std::max(0.0f, float(320 - int(frame)) / 20);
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
