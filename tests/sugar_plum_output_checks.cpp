#include "HolidayAnimations.h"
#include "TrolleyProtocol.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>

// These definitions and the output functions below are extracted from main.cpp.
#include "PixelTypesFirmware.inc"

constexpr int pixelStripCount = 4;
constexpr int frontPixelIndex = 0, rearPixelIndex = 1;
bool bluetoothReady = true;
float currentSpeed = 0;
TrolleyProtocol::ThemeType lightingTheme = TrolleyProtocol::Theme_SugarPlum;
using namespace TrolleyProtocol;
uint32_t millis() { return 0; }
uint8_t lightingPercent = 100;
uint8_t gammaTable[256];
TrolleyPixel trolleyPixels[pixelStripCount];
struct {
    TrolleyPixel pixels[pixelStripCount]{};
    unsigned shows = 0;
    void setPixelColor(int index, uint8_t r, uint8_t g, uint8_t b, uint8_t w) {
        auto& pixel = pixels[index];
        pixel.r = r; pixel.g = g; pixel.b = b; pixel.w = w;
        pixel.direct = true;
    }
    void show() { ++shows; }
} lightStrip;

#include "PixelOutputFirmware.inc"

bool equal(TrolleyPixel first, TrolleyPixel second) {
    for (unsigned i = 0; i < 4; ++i) if (first.col[i] != second.col[i]) return false;
    return true;
}

int main() {
    buildGammaTable();
    assert(ledBrightness == 50 && gammaTable[255] == 50);
    const WinterBells::Color white{1, 1, 1, 1};
    const auto normalWhite = correctedPixel(musicThemePixel(white));
    assert(equal(sugarPlumPixel(white, 0), normalWhite));
    for (auto channel : normalWhite.col) assert(channel == 50);

    HolidayAnimations::SugarPlum sugar;
    const auto base = correctedPixel(musicThemePixel(sugar.lower(4)));
    assert(equal(sugarPlumPixel(sugar.lower(4), sugar.lowerPulse(4)), base));
    sugar.advance(0.1f, true, 1, 0.04f);
    const auto upper = sugarPlumPixel(sugar.upper(2), sugar.upperPulse(2));
    const auto lower = sugarPlumPixel(sugar.lower(4), sugar.lowerPulse(4));
    assert(upper.direct && upper.r == 255);
    assert(upper.g > 0 && upper.g < upper.r && upper.b > upper.g && upper.b < upper.r);
    assert(lower.direct);
    for (auto channel : lower.col) assert(channel == 255);

    // The lift disappears with the musical accent, keeping the resting palette
    // at its existing brightness and all intermediate output within range.
    uint8_t previous = 0;
    for (float pulse : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        const auto pixel = sugarPlumPixel(white, pulse);
        assert(pixel.r > previous && pixel.r >= 50);
        for (auto channel : pixel.col) assert(channel == pixel.r);
        previous = pixel.r;
    }
    assert(previous == 255);
    sugar.advance(0.05f, true, 1, 0);
    const auto fading = sugarPlumPixel(sugar.lower(4), sugar.lowerPulse(4));
    assert(fading.w > base.w && fading.w < 255);
    sugar.advance(0.1f, true, 0, 0);
    assert(equal(sugarPlumPixel(sugar.lower(4), sugar.lowerPulse(4)), base));

    trolleyPixels[0] = upper;
    trolleyPixels[1] = lower;
    trolleyPixels[2] = musicThemePixel(white); // Ordinary themes retain gamma's cap.
    trolleyPixels[3] = sugarPlumPixel(sugar.lower(4), sugar.lowerPulse(4));
    updateStrip();
    assert(lightStrip.shows == 1 && lightStrip.pixels[0].r == 255);
    for (auto channel : lightStrip.pixels[1].col) assert(channel == 255);
    for (auto channel : lightStrip.pixels[2].col) assert(channel == 50);
    assert(equal(lightStrip.pixels[3], base));

    lightingPercent = 50;
    updateStrip();
    assert(lightStrip.pixels[0].r == 127);
    for (auto channel : lightStrip.pixels[1].col) assert(channel == 127);
    for (auto channel : lightStrip.pixels[2].col) assert(channel == 25);
    lightingPercent = 0;
    updateStrip();
    for (auto pixel : lightStrip.pixels) for (auto channel : pixel.col) assert(channel == 0);

    // Exercise the actual direction handler and final strip conversion. Purple
    // replaces only the red lamp; the leading white and BLE failure stay normal.
    const auto purple = correctedPixel(RGBWPixel(128, 0, 255));
    assert(purple.r == gammaTable[128] && purple.g == 0 && purple.b == 50 && purple.w == 0);
    const auto whiteHeadlamp = RGBWPixel(0, 0, 0, 50, true);
    lightingPercent = 100;
    for (float speed : {40.0f, -40.0f, 0.0f}) {
        currentSpeed = speed;
        updateDirectionPixels();
        updateStrip();
        assert(equal(lightStrip.pixels[frontPixelIndex], speed > 0 ? whiteHeadlamp : purple));
        assert(equal(lightStrip.pixels[rearPixelIndex], speed < 0 ? whiteHeadlamp : purple));
        assert(!trolleyPixels[speed > 0 ? rearPixelIndex : frontPixelIndex].direct);
    }
    lightingPercent = 50;
    updateStrip();
    for (int index : {frontPixelIndex, rearPixelIndex}) {
        assert(lightStrip.pixels[index].r == gammaTable[128] / 2 && lightStrip.pixels[index].g == 0);
        assert(lightStrip.pixels[index].b == 25 && lightStrip.pixels[index].w == 0);
    }
    lightingPercent = 0;
    updateStrip();
    for (auto pixel : lightStrip.pixels) for (auto channel : pixel.col) assert(channel == 0);

    lightingPercent = 100;
    lightingTheme = Theme_Basic;
    updateDirectionPixels();
    updateStrip();
    for (int index : {frontPixelIndex, rearPixelIndex}) {
        assert(equal(lightStrip.pixels[index], RGBWPixel(50, 0, 0, 0, true)));
    }
    lightingTheme = Theme_SugarPlum;
    bluetoothReady = false;
    currentSpeed = 40;
    updateDirectionPixels();
    updateStrip();
    for (int index : {frontPixelIndex, rearPixelIndex}) {
        assert(equal(lightStrip.pixels[index], RGBWPixel(0, 0, 50, 0, true)));
    }
    std::cout << "Sugar Plum firmware output checks passed: full PWM twinkles, normal purple direction lamps, base/white/failure colors, and global Lighting.\n";
}
