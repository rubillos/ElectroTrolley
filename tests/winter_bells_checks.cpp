#include "WinterBells.h"
#include <cassert>
#include <fstream>
#include <iomanip>

int main(int argc, char** argv) {
    assert(argc == 2);
    WinterBells::Animation bells;
    // Each musical attack advances to another four-pixel group.
    for (unsigned group = 0; group < 4; ++group) {
        bells.advance(0.1f, true, 1, 0);
        bells.advance(0.1f, true, 1, 0.2f);
        assert(bells.upper(group * 4).b > 0.7f);
        for (unsigned i = 1; i < 4; ++i) {
            assert(bells.upper(group * 4 + i).b == bells.upper(group * 4).b);
        }
    }
    // Stopping fade removes pulses without dimming the blue/candlelight base.
    bells.advance(0.1f, true, 0, 1);
    assert(bells.upper(0).b == 0.32f && bells.lower(0).w == 0.78f);
    bells.advance(0.1f, false, 1, 1);
    assert(bells.upper(0).b == 0.32f && bells.lower(0).w == 0.78f);

    // Feed the actual C++ animation to Swift to catch preview/firmware drift.
    bells.reset();
    std::ofstream fixture(argv[1]);
    fixture << std::setprecision(9);
    for (unsigned frame = 0; frame < 360; ++frame) {
        const bool moving = (frame >= 4 && frame < 320) || frame >= 340;
        const float fade = frame < 300 || frame >= 340 ? 1 : std::max(0.0f, float(320 - int(frame)) / 20);
        const float energy = frame % 7 == 0 ? (frame % 21 == 0 ? 0.9f : 0.35f) : 0.04f;
        bells.advance(0.05f, moving, fade, energy);
        fixture << 0.05f << ' ' << moving << ' ' << fade << ' ' << energy;
        const auto output = [&](WinterBells::Color color) {
            for (float value : {color.r, color.g, color.b, color.w}) {
                assert(std::isfinite(value) && value >= 0 && value <= 1);
                fixture << ' ' << value;
            }
        };
        for (unsigned i = 0; i < 16; ++i) output(bells.upper(i));
        for (unsigned i = 0; i < 24; ++i) output(bells.lower(i));
        fixture << '\n';
    }
}
