#include <Arduino.h>

#include "HomeSpan.h" 
#include "Wire.h"

#include <WiFi.h>

#include "SPIFFS.h"

#include "AudioFileSourceSPIFFS.h"
#include "AudioGeneratorWAV.h"
#include "AudioGeneratorMP3.h"
#include "AudioOutputI2S.h"
#include "AudioOutputMixerWithStop.h"
#include "AudioOutputFFT.h"

//--------------------------------------------

// #define SHOW_STATUS

//--------------------------------------------

#if defined(XDEBUG)
// #define SerPrintf(...) Serial.printf(__VA_ARGS__)
#define SerPrintf(...) Serial.printf("%d: ", millis()); Serial.printf(__VA_ARGS__)
#define SerBegin(...) Serial.begin(__VA_ARGS__)
#else
#define SerPrintf(...)
#define SerBegin(...)
#endif

//--------------------------------------------
// 
// ElectroTrolley
// 
// Homekit Accessory for controlling an ESP32 based trolley with motor, lights, and sound.
//
// Track is a loop with a magnet placed at the single house on the track.
//
// Available controls:
//
// - Motor max speed (0-100%)
//
// - Motor on/off
// - Motor speed
// - Motor direction
//   - Front and rear direction indicators are white when traveling in that direction, red when not traveling in that direction.
//   - bell_2 plays when motion starts in either direction, bell_1 plays when stopping begins.
//
// - Sound on/off
// - Sound volume
//
// - Lighting
//   - On/off
//   - Brightness
//
// - Upper light strip (16 pixels)
//   - While the trolley is moving the upper lights are green with a red pixel cycling from front to back in the direction of travel.
//   - When the trolley is stopped these lights are soft blue.
//
// - Lower light strip (24 pixels)
//   - These lights are white
//   - When the trolley stops, some of these lights are turned off, moving towards and away from the ends to simulate moving people boarding and leaving the trolley.
//
// - Automatic mode on/off
//   - Trolley waits for stop and passengers finished
//   - Trolley starts moving forward after a random delay of 1-4 seconds.
//   - Start direction is random (forward or reverse).
//   - Trolley circles the track a random number of loops (2-4) before stopping.
//
//--------------------------------------------

constexpr const char* versionString = "v0.1";

constexpr const char* accessoryName = "Trolley";

constexpr const char* displayName = "ElectroTrolley";
constexpr const char* modelName = "ElectroTrolley-ESP32";

//--------------------------------------------

bool autoMode = false;

bool wifiConnected = false;

//--------------------------------------------

constexpr int16_t indicatorDataPin = PIN_NEOPIXEL;
constexpr int16_t indicatorPowerPin = NEOPIXEL_POWER;

constexpr uint8_t pinDRV8871ForwardPWM = SCK;
constexpr uint8_t pinDRV8871ReversePWM = RX;

constexpr uint8_t pinPixelStripRGBW = SDA;

constexpr uint8_t topStripPixelCount = 16;
constexpr uint8_t bottomStripPixelCount = 24;

constexpr uint8_t topStripStartIndex = 0;
constexpr uint8_t bottomStripStartIndex = topStripStartIndex + topStripPixelCount;
constexpr uint8_t frontPixelIndex = bottomStripStartIndex + bottomStripPixelCount;
constexpr uint8_t rearPixelIndex = frontPixelIndex + 1;

constexpr uint8_t pixelStripCount = rearPixelIndex + 1;

constexpr uint8_t pinHallSensor = A3;

constexpr uint8_t pin98357_LRC = A2;
constexpr uint8_t pin98357_BCLK = A1;
constexpr uint8_t pin98357_DIN = A0;

//--------------------------------------------

constexpr float homeKitFullScale = 100.0;

//--------------------------------------------

constexpr uint16_t motorUpdateRate = 30;
constexpr uint32_t motorUpdatePeriodMS = 1000 / motorUpdateRate;
constexpr float motorAccelerationTime = 2.0; // Time in seconds to go from 0 to full speed
constexpr float motorAcceleration = homeKitFullScale / (motorAccelerationTime * motorUpdateRate); // Speed change per loop iteration

constexpr uint16_t motorPWMFrequency = 500;

LedPin motorForward(pinDRV8871ForwardPWM, 0, motorPWMFrequency);
LedPin motorReverse(pinDRV8871ReversePWM, 0, motorPWMFrequency);

constexpr float minMotorSpeed = 30.0f;
constexpr float maxMotorSpeed = 75.0f;

float currentSpeed = 0.0;
float targetSpeed = 0.0;
float lastTargetSpeed = 0.0;

//--------------------------------------------

void initFS() {
	if (!SPIFFS.begin()) {
		SerPrintf("*** SPIFFS Mount Failed\n");
	}
}

//--------------------------------------------

enum SoundChannelType {
	soundChannelSFX1 = 0,
	soundChannelSFX2,
	soundChannelMusic,
	mixerInputCount
};

constexpr const char* soundChannelNames[mixerInputCount] = {
	"SoundFX1",
	"SoundFX2",
	"Music"
};

enum AudioFileEnum {
	audioFileDing1,
	audioFileDing2,
	audioFileDing3,
	audioFileShortCircuit,
	audioFileJingle,
	audioFileSandstorm,
	audioFileSiren,
	audioFileBelieve,
	audioFileSweep,
	audioFileThunder,
	audioFileRain,

	audioFileCount
};

struct AudioFileRec {
	const char* name;
	SoundChannelType channel;
};

AudioFileRec audioFilesList[audioFileCount] = {
	{ "/ding-1.wav", soundChannelSFX1 },
	{ "/ding-2.wav", soundChannelSFX1 },
	{ "/ding-3.wav", soundChannelSFX1 },
	{ "/short-circuit.wav", soundChannelSFX2 },
	{ "/jingle.mp3", soundChannelMusic },
	{ "/sandstorm.mp3", soundChannelMusic },
	{ "/siren.mp3", soundChannelMusic },
	{ "/believe.mp3", soundChannelMusic },
	{ "/log-sweep.mp3", soundChannelMusic },
	{ "/thunder.wav", soundChannelSFX2 },
	{ "/heavy-rain.mp3", soundChannelMusic },
};

constexpr uint32_t mixerSampleCount = 64;

AudioOutputI2S* audioI2S = NULL;
AudioOutputFFT* audioFFT = NULL;
AudioOutputMixerWithStop* mixer = NULL;
AudioOutput* audioOuts[mixerInputCount] = { NULL };
AudioGenerator* audioGens[mixerInputCount] = { NULL };
AudioFileSource* audioFiles[mixerInputCount] = { NULL };

void stopSound(SoundChannelType channel) {
	if (channel<mixerInputCount && audioGens[channel]!=NULL && audioOuts[channel]!=NULL) {
		if (audioGens[channel]->isRunning()) {
			audioGens[channel]->stop();
			audioOuts[channel]->stop();
		}
		if (audioFiles[channel]!=NULL) {
			audioFiles[channel]->close();
		}
	}
}

bool soundIsPlaying(SoundChannelType channel) {
	if (channel<mixerInputCount && audioGens[channel]!=NULL) {
		return audioGens[channel]->isRunning();
	}
	return false;
}

void setVolume(float volume, SoundChannelType channel) {
	if (channel<mixerInputCount && audioOuts[channel]!=NULL) {
		audioOuts[channel]->SetGain(volume);
	}
}

void playSound(const char* soundFileName, SoundChannelType channel, float volume = 1.0f) {
	if (channel<mixerInputCount && audioGens[channel]!=NULL && audioOuts[channel]!=NULL && audioFiles[channel]!=NULL && soundFileName!=NULL) {
		stopSound(channel);
		if (audioFiles[channel]->open(soundFileName)) {
			if (audioGens[channel]->begin(audioFiles[channel], audioOuts[channel])) {
				setVolume(volume, channel);
			}
			else {
				SerPrintf("Failed to start audio generator for file: %s\n", soundFileName);
				audioOuts[channel]->stop();
				audioFiles[channel]->close();
			}
		}
		else {
			SerPrintf("Failed to open audio file: %s\n", soundFileName);
		}
	}
}

void playSound(AudioFileEnum soundIndex, float volume = 1.0f) {
	if (soundIndex<audioFileCount) {
		// SerPrintf("Play sound: %s, channel: %d, volume: %.2f\n", audioFilesList[soundIndex].name, audioFilesList[soundIndex].channel, volume);
		playSound(audioFilesList[soundIndex].name, audioFilesList[soundIndex].channel, volume);
	}
}

void updateAudio() {
	for (auto i=0; i<mixerInputCount; i++) {
		if (audioGens[i]->isRunning()) {
			if (!audioGens[i]->loop()) {
				SerPrintf("Generator %s finished.\n", soundChannelNames[i]);
				audioGens[i]->stop();
				audioOuts[i]->stop();
				audioFiles[i]->close();
			}
		}
	}
}

//--------------------------------------------

enum ThemeType {
	Theme_Basic = 1,
	Theme_Festive,
	Theme_Holidays,
	Theme_Party,
	Theme_Spooky,
	Theme_Storm,
	Theme_Space,
	Theme_Emergency,
};

uint16_t lightingTheme = Theme_Basic;

//--------------------------------------------

constexpr uint16_t stripUpdateRate = 30;
constexpr uint32_t stripUpdatePeriodMS = 1000 / stripUpdateRate;
constexpr uint8_t numPixelChannels = 4;

constexpr uint16_t stormUpdateRate = 100;
constexpr uint32_t stormUpdatePeriodMS = 1000 / stormUpdateRate;

//--------------------------------------------

uint32_t updatePeriod() {
	if (lightingTheme == Theme_Storm) {
		return stormUpdatePeriodMS;
	}
	return stripUpdatePeriodMS;
}

//--------------------------------------------

struct TrolleyPixel {
	union {
		struct {
			uint8_t r;
			uint8_t g;
			uint8_t b;
			uint8_t w;
		};
		uint8_t col[4];
	};
	bool direct;
};

TrolleyPixel RGBWPixel(uint8_t r, uint8_t g, uint8_t b, uint8_t w=0, bool direct=false) {
	TrolleyPixel pixel;

	pixel.r = r;
	pixel.g = g;
	pixel.b = b;
	pixel.w = w;
	pixel.direct = direct;
	return pixel;
}

// hue: 0-360, saturation: 0-1, value: 0-1
TrolleyPixel HSVPixel(float h, float s, float v, uint8_t w=0, bool direct=false) {
	float r, g, b;
	LedPin::HSVtoRGB(h, s, v, &r, &g, &b);

	return RGBWPixel((uint8_t)(r * 255), (uint8_t)(g * 255), (uint8_t)(b * 255), w, direct);
}

TrolleyPixel colorBlack = RGBWPixel(0, 0, 0);
TrolleyPixel colorWhiteRGB = RGBWPixel(255, 255, 255);
TrolleyPixel colorWhiteW = RGBWPixel(0, 0, 0, 255);
TrolleyPixel colorWhiteRGBW = RGBWPixel(255, 255, 255, 255);
TrolleyPixel colorRed = RGBWPixel(255, 0, 0);
TrolleyPixel colorGreen = RGBWPixel(0, 255, 0);
TrolleyPixel colorBlue = RGBWPixel(0, 0, 255);
TrolleyPixel colorCyan = RGBWPixel(0, 255, 255);
TrolleyPixel colorMagenta = RGBWPixel(255, 0, 255);
TrolleyPixel colorYellow = RGBWPixel(255, 255, 0);
TrolleyPixel colorOrange = RGBWPixel(255, 128, 0);
TrolleyPixel colorPurple = RGBWPixel(128, 0, 255);
TrolleyPixel colorPink = RGBWPixel(255, 192, 203);
TrolleyPixel colorBrown = RGBWPixel(165, 42, 42);
TrolleyPixel colorGray = RGBWPixel(128, 128, 128);

TrolleyPixel colorRedBright = RGBWPixel(255, 0, 0, 0, true);
TrolleyPixel colorGreenBright = RGBWPixel(0, 255, 0, 0, true);
TrolleyPixel colorBlueBright = RGBWPixel(0, 0, 255, 0, true);

TrolleyPixel colorInterior = colorWhiteW;

TrolleyPixel colorForward = colorWhiteW;;
TrolleyPixel colorStopped = colorRed;

constexpr float gammaLED = 2.4f;

uint8_t ledBrightness = 0x10;
uint8_t gammaTable[256];
TrolleyPixel trolleyPixels[pixelStripCount];

Pixel lightStrip(pinPixelStripRGBW, "GRBW");
Pixel::Color lightStripPixels[pixelStripCount];

void buildGammaTable() {
	for (auto i=0; i<256; i++) {
		gammaTable[i] = (uint8_t)(pow((float)i / 255.0f, gammaLED) * (float)ledBrightness + 0.5f);
	}
}

void setLEDBrightness(uint8_t brightness) {
	if (ledBrightness != brightness) {
		ledBrightness = brightness;
		buildGammaTable();
	}
}

TrolleyPixel correctedPixel(TrolleyPixel pixel) {
	if (pixel.direct) {
		return pixel;
	}
	else {
		return RGBWPixel(gammaTable[pixel.r], gammaTable[pixel.g], gammaTable[pixel.b], gammaTable[pixel.w], true);
	}
}

void updateStrip() {
	for (auto i=0; i<pixelStripCount; i++) {
		if (trolleyPixels[i].direct) {
			lightStripPixels[i] = lightStrip.RGB(trolleyPixels[i].r, trolleyPixels[i].g, trolleyPixels[i].b, trolleyPixels[i].w);
		}
		else {
			lightStripPixels[i] = lightStrip.RGB(gammaTable[trolleyPixels[i].r], gammaTable[trolleyPixels[i].g], gammaTable[trolleyPixels[i].b], gammaTable[trolleyPixels[i].w]);
		}
	}
	lightStrip.set(lightStripPixels, pixelStripCount);
}

void clearStrip() {
	for (auto i=0; i<pixelStripCount; i++) {
		trolleyPixels[i] = colorBlack;
	}
}

TrolleyPixel* getPixel(uint16_t index) {
	if (index < pixelStripCount) {
		return &trolleyPixels[index];
	}
	return NULL;
}

TrolleyPixel* getUpperPixel(uint16_t index) {
	return getPixel(topStripStartIndex + index);
}

TrolleyPixel* getLowerPixel(uint16_t index) {
	return getPixel(bottomStripStartIndex + bottomStripPixelCount - index - 1);
}

float randomInRange(float min, float max) {
	return min + (max - min) * ((float)random(0, 10000) / 10000.0f);
}

uint8_t clamp8(float value, float min, float max) {
	if (value < min) {
		return (uint8_t)min;
	}
	else if (value > max) {
		return (uint8_t)max;
	}
	else {
		return (uint8_t)value;
	}
}

TrolleyPixel mixColors(TrolleyPixel color1, TrolleyPixel color2, float fraction) {
	if (color1.direct != color2.direct) {
		if (!color1.direct) {
			color1 = correctedPixel(color1);
		}
		if (!color2.direct) {
			color2 = correctedPixel(color2);
		}
	}

	TrolleyPixel mixedColor;
	uint8_t mul2 = clamp8(fraction * 256.0f, 0.0f, 255.0f);
	uint8_t mul1 = 255 - mul2;

	for (auto i=0; i<numPixelChannels; i++) {
		mixedColor.col[i] = (uint8_t)((color1.col[i] * mul1 + color2.col[i] * mul2) / 255);
	}

	mixedColor.direct = color1.direct && color2.direct;

	return mixedColor;
}

void setPixel(TrolleyPixel color, int16_t index) {
	if (index >= 0 && index < pixelStripCount) {
		trolleyPixels[index] = color;
	}
}

void setPixel(TrolleyPixel color, int16_t index, int16_t minIndex, int16_t maxIndex) {
	if (index >= 0 && index >= minIndex && index < maxIndex && index < pixelStripCount) {
		trolleyPixels[index] = color;
	}
}

void setPixelRange(TrolleyPixel color, uint16_t startIndex = 0, uint16_t count = pixelStripCount) {
	if (startIndex < pixelStripCount) {
		count = min((int)count, pixelStripCount - startIndex);
		for (auto i=startIndex; i<startIndex+count; i++) {
			trolleyPixels[i] = color;
		}
	}
}

void setUpperPixels(TrolleyPixel color, uint16_t startIndex = 0, uint16_t count = topStripPixelCount) {
	setPixelRange(color, topStripStartIndex + startIndex, count);
}

void setLowerPixels(TrolleyPixel color, uint16_t startIndex = 0, uint16_t count = bottomStripPixelCount) {
	setPixelRange(color, bottomStripStartIndex + bottomStripPixelCount - startIndex - count, count);
}

void setPixelWithOpacity(TrolleyPixel color, int16_t index, float opacity, int16_t minIndex, int16_t maxIndex) {
	if (index >= 0 && index >= minIndex && index < maxIndex && index < pixelStripCount) {
		if (opacity == 1.0f) {
			trolleyPixels[index] = color;
		}
		else if (opacity > 0.0f) {
			trolleyPixels[index] = mixColors(trolleyPixels[index], color, opacity);
		}
	}
}

void setDot(TrolleyPixel color, float center, float width, int16_t minIndex, int16_t maxIndex) {
	float left = center - width * 0.5f;
	float right = center + width * 0.5f;
	int16_t leftIndex = (left < 0) ? (int16_t)left-1 : (int16_t)left;
	int16_t rightIndex = (right < 0) ? (int16_t)right-1 : (int16_t)right;
	float leftFraction = left - leftIndex;
	float rightFraction = right - rightIndex;

	if (leftIndex == rightIndex) {
		setPixelWithOpacity(color, leftIndex, rightFraction - leftFraction, minIndex, maxIndex);
	}
	else {
		setPixelWithOpacity(color, leftIndex, 1.0f - leftFraction, minIndex, maxIndex);

		for (auto i=leftIndex+1; i<rightIndex; i++) {
			setPixel(color, i, minIndex, maxIndex);
		}

		setPixelWithOpacity(color, rightIndex, rightFraction, minIndex, maxIndex);
	}
}

void setUpperDot(TrolleyPixel color, float center, float width) {
	setDot(color, topStripStartIndex + center, width, topStripStartIndex, topStripStartIndex + topStripPixelCount);
}

void setLowerDot(TrolleyPixel color, float center, float width) {
	setDot(color, bottomStripStartIndex + bottomStripPixelCount - center, width, bottomStripStartIndex, bottomStripStartIndex + bottomStripPixelCount);
}

//--------------------------------------------

void updateDirectionPixels(bool forward = currentSpeed > 0, bool reverse = currentSpeed < 0) {
	TrolleyPixel frontColor, rearColor;
	if (wifiConnected) {
		switch (lightingTheme) {
			case Theme_Basic:
			case Theme_Festive:
			case Theme_Holidays:
			case Theme_Spooky:
			default: {
				frontColor = forward ? colorForward : colorStopped;
				rearColor = reverse ? colorForward : colorStopped;
				break;
			}
			case Theme_Emergency: {
				uint32_t time = millis();
				if (forward || reverse) {
					bool blink = (time / 125) % 2 == 0;
					frontColor = blink ? (forward ? colorForward : colorStopped) : colorBlack;
					rearColor = reverse ?  colorForward : colorStopped;
				}
				else {				
					frontColor = colorStopped;
					rearColor = colorStopped;
				}
				break;
			}
			case Theme_Party: {
				static float dirHue = 0.0f;
				dirHue += 6.0f;
				if (dirHue >= 360.0f) {
					dirHue -= 360.0f;
				}
				TrolleyPixel color = HSVPixel(dirHue, 1.0f, 1.0f, 0, true);
				frontColor = forward ? color : colorStopped;
				rearColor = reverse ? color : colorStopped;
				break;
			}
		}
	} else {
		frontColor = colorBlue;
		rearColor = colorBlue;
	}
	setPixel(frontColor, frontPixelIndex);
	setPixel(rearColor, rearPixelIndex);
}

//--------------------------------------------

void setTheme(uint16_t theme) {
	if (theme != lightingTheme) {
		lightingTheme = theme;
		stopSound(soundChannelMusic);
		SerPrintf("Theme selected: %d\n", lightingTheme);
	}
}

//--------------------------------------------

struct PassengerRec {
	float position;
	float initialPosition;
	float targetPosition;
	float speed;
	bool moving;
};

constexpr uint16_t passengerCount = 4;
PassengerRec passengers[passengerCount];

void initializePassengers() {
	passengers[0].position = 0;
	passengers[0].targetPosition = random(bottomStripPixelCount / 5, bottomStripPixelCount * 2 / 3);

	passengers[1].position = random(bottomStripPixelCount / 5, bottomStripPixelCount * 2 / 3);
	passengers[1].targetPosition = 0;

	passengers[2].position = bottomStripPixelCount;
	passengers[2].targetPosition = random(bottomStripPixelCount / 3, bottomStripPixelCount * 4 / 5);

	passengers[3].position = random(bottomStripPixelCount / 3, bottomStripPixelCount * 4 / 5);
	passengers[3].targetPosition = bottomStripPixelCount;

	for (auto i=0; i<passengerCount; i++) {
		passengers[i].initialPosition = passengers[i].position;
		passengers[i].speed = randomInRange(0.05f, 0.10f) * (passengers[i].targetPosition > passengers[i].initialPosition ? 1.0f : -1.0f);
		passengers[i].moving = true;
	}
}

void movePassengers() {
	for (auto i=0; i<passengerCount; i++) {
		if (passengers[i].moving) {
			passengers[i].position += passengers[i].speed;

			if ((passengers[i].speed > 0 && passengers[i].position >= passengers[i].targetPosition) ||
				(passengers[i].speed < 0 && passengers[i].position <= passengers[i].targetPosition)) {
				passengers[i].moving = false;
			}
		}
	}
}

bool passengersMoving() {
	for (auto i=0; i<passengerCount; i++) {
		if (passengers[i].moving) {
			return true;
		}
	}
	return false;
}

void drawPassengers() {
	for (auto i=0; i<passengerCount; i++) {
		if (passengers[i].moving) {
			float initialDistance = abs(passengers[i].initialPosition - passengers[i].position);
			float targetDistance = abs(passengers[i].targetPosition - passengers[i].position);
			float minDistance = min(initialDistance, targetDistance);
			float width = min(minDistance * 2.0f, 2.0f);

			setLowerDot(colorBlack, passengers[i].position, width);
		}
	}
}

//--------------------------------------------

float perlinNoise(float x, float y) {
	// 2D gradient noise with deterministic hashing and quintic smoothing.
	auto fade = [](float t) {
		return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
	};

	auto lerp = [](float a, float b, float t) {
		return a + (b - a) * t;
	};

	auto hash2D = [](int32_t ix, int32_t iy) {
		uint32_t h = (uint32_t)ix * 374761393u + (uint32_t)iy * 668265263u;
		h = (h ^ (h >> 13u)) * 1274126177u;
		return h ^ (h >> 16u);
	};

	auto grad = [](uint32_t h, float dx, float dy) {
		switch (h & 7u) {
			case 0: return  dx + dy;
			case 1: return -dx + dy;
			case 2: return  dx - dy;
			case 3: return -dx - dy;
			case 4: return  dx;
			case 5: return -dx;
			case 6: return  dy;
			default: return -dy;
		}
	};

	int32_t x0 = (int32_t)floorf(x);
	int32_t y0 = (int32_t)floorf(y);
	int32_t x1 = x0 + 1;
	int32_t y1 = y0 + 1;

	float tx = x - (float)x0;
	float ty = y - (float)y0;

	float n00 = grad(hash2D(x0, y0), tx, ty);
	float n10 = grad(hash2D(x1, y0), tx - 1.0f, ty);
	float n01 = grad(hash2D(x0, y1), tx, ty - 1.0f);
	float n11 = grad(hash2D(x1, y1), tx - 1.0f, ty - 1.0f);

	float u = fade(tx);
	float v = fade(ty);

	float nx0 = lerp(n00, n10, u);
	float nx1 = lerp(n01, n11, u);
	float nxy = lerp(nx0, nx1, v);

	// Normalized to 0..1 for easier use in brightness/opacity calculations.
	return max(0.0f, min(1.0f, nxy * 0.5f + 0.5f));
}

TrolleyPixel spookyPurple = RGBWPixel(150, 0, 255);
TrolleyPixel spookyGreen = RGBWPixel(100, 255, 20);

constexpr float upperPixelSpeedFactor = 0.5f;

TrolleyPixel rainbowColors[] = {
	colorRed,
	colorOrange,
	colorYellow,
	colorGreen,
	colorBlue,
	colorPurple,
};

constexpr size_t rainbowColorCount = sizeof(rainbowColors) / sizeof(*rainbowColors);

TrolleyPixel rainbowColor(float hue) {
	float segment = (hue * rainbowColorCount) - 0.5f;
	int16_t index1 = max((int16_t)0, (int16_t)segment);
	int16_t index2 = min(index1 + 1, (int16_t)rainbowColorCount - 1);
	float fraction = (segment >= 0.0f) ? segment - index1 : 0.0f;

	return mixColors(rainbowColors[index1], rainbowColors[index2], fraction);
}

TrolleyPixel soundColors[topStripPixelCount];

void setupSoundColors() {
	for (auto i=0; i<topStripPixelCount; i++) {
		soundColors[i] = rainbowColor((float)i / (float)topStripPixelCount);
	}
}

void drawRainbow(float startHue, int16_t startIndex, int16_t endIndex) {
	for (auto i=startIndex; i<endIndex; i++) {
		float hue = startHue + (float)(i - startIndex) / (float)(endIndex - startIndex) * 360.0f;
		setPixel(HSVPixel(hue, 1.0f, 1.0f), i);
	}
}

void drawSparkles(TrolleyPixel sparkleColor, uint16_t count, int16_t startIndex, int16_t rangeSize) {
	uint8_t sparkleSet[(rangeSize+2)] = {0};
	for (auto i=0; i<count; i++) {
		if (random(0, 1000) < 10) {
			int16_t sparkleIndex = random(0, rangeSize);
			if (!sparkleSet[sparkleIndex] && !sparkleSet[sparkleIndex+2]) {
				sparkleSet[sparkleIndex+1] = 1;
				setPixel(sparkleColor, startIndex + sparkleIndex);
			}
		}
	}
}

enum EmergencyLightPosition {
	E_Left = -1,
	E_None = 0,
	E_Right = 1,
};

struct EmergencyLightRec {
	int8_t position;
	uint16_t delay;
	bool rightSide;
};

TrolleyPixel emergencyLightColor = RGBWPixel(0, 0, 255, 0, true);
TrolleyPixel emergencyInteriorColor = RGBWPixel(0, 0, 255);

EmergencyLightRec emergencyLights[] = {
	{ E_Left, 3, false },
	{ E_None, 2, false },
	{ E_Left, 3, false },
	{ E_None, 2, false },
	{ E_Right, 3, true },
	{ E_None, 2, true },
	{ E_Right, 3, true },
	{ E_None, 2, true },
};

constexpr size_t emergencyLightCount = sizeof(emergencyLights) / sizeof(*emergencyLights);

int16_t emergencyLightIndex = -1;
int16_t emergencyLightDelay = 0;

float stormDim = 0.0f;

constexpr float rainbowSpeedFactor = 11.0f;

void updateUpperPixelAnimation() {
	static float pixelIndex = 0;

	TrolleyPixel dotColor = colorRed;
	uint16_t dotCount = 2;
	float dotWidth = 3.0f * abs(currentSpeed) / maxMotorSpeed;
	bool drawSpeed = true;
	bool alwaysDrawSpeed = false;

	switch (lightingTheme) {
		case Theme_Basic: {
			setUpperPixels(colorCyan);
			break;
		}
		case Theme_Festive: {
			static float rainbowHue = 0.0f;
			rainbowHue += ((currentSpeed==0) ? 10 : -currentSpeed) / maxMotorSpeed * rainbowSpeedFactor;
			if (rainbowHue >= 360.0f) {
				rainbowHue -= 360.0f;
			}
			else if (rainbowHue < 0.0f) {
				rainbowHue += 360.0f;
			}
			drawRainbow(rainbowHue, topStripStartIndex, topStripStartIndex + topStripPixelCount);
			drawSpeed = false;
			break;
		}
		case Theme_Holidays: {
			setUpperPixels(colorGreen);
			dotCount = 1;
			dotWidth = topStripPixelCount / 2.0f;
			if (currentSpeed == 0.0f) {
				pixelIndex += 0.03f;
			}
			alwaysDrawSpeed = true;
			break;
		}
		case Theme_Party: {
			if (!soundIsPlaying(soundChannelMusic)) {
				for (auto i=0; i<topStripPixelCount; i++) {
					setPixel(mixColors(colorBlack, soundColors[i], 0.5), topStripStartIndex + i);
				}
			}
			else if (audioFFT != NULL && audioFFT->fftReady()) {
				float* fftResults = audioFFT->fftResults();

				for (auto i=0; i<topStripPixelCount; i++) {
					setPixel(mixColors(colorBlack, soundColors[i], fftResults[i]), topStripStartIndex + i);
				}
			}
			drawSpeed = false;
			break;
		}
		case Theme_Storm: {
			static TrolleyPixel colorStormTop = RGBWPixel(0, 0, 3, 0, true);
			static TrolleyPixel colorLightning = RGBWPixel(255, 255, 255, 255, true);
			static uint32_t lightningStartDelay = 0;
			static float lightningPosition = -1.0f;
			static float lightningDirection = 1.0f;
			static float lightningWidth = 1.5f;

			setUpperPixels(colorStormTop);
			if (lightningStartDelay > 0) {
				lightningStartDelay--;
				if (lightningStartDelay == 0) {
					lightningPosition = (topStripPixelCount/2);
					lightningDirection = (random(0, 2) == 0) ? -1.0f : 1.0f;
					lightningWidth = randomInRange(1.0f, 4.0f);
				}
			}
			else {
				if (lightningPosition < 0.0f || lightningPosition > topStripPixelCount) {
					lightningStartDelay = random(5, 10) * stormUpdateRate;
					stormDim = randomInRange(0.4f, 0.8f);
				}
				else {
					setUpperDot(colorLightning, lightningPosition, lightningWidth);
					lightningPosition += lightningDirection * randomInRange(-0.3f, 0.45f);
				}
			}
			if (lightningStartDelay == stormUpdateRate / 4) {
				playSound(audioFileThunder);
			}
			break;
		}
		case Theme_Spooky: {
			static float spookyIndex = 0.0f;
			if (currentSpeed != 0) {
				spookyIndex += currentSpeed / maxMotorSpeed * upperPixelSpeedFactor * 4.0f;
			}
			else {
				spookyIndex += 0.3f;
			}
			for (auto i=0; i<topStripPixelCount; i++) {
				float noise = perlinNoise(i, (float)spookyIndex / (float)topStripPixelCount);
				TrolleyPixel color = mixColors(spookyPurple, spookyGreen, noise);
				setPixel(color, topStripStartIndex + i);
			}
			drawSpeed = false;
			break;
		}
		case Theme_Emergency: {
			bool leftOn = true;
			bool rightOn = true;

			if (--emergencyLightDelay <= 0) {
				emergencyLightIndex++;
				if (emergencyLightIndex >= emergencyLightCount) {
					emergencyLightIndex = 0;
				}
				emergencyLightDelay = emergencyLights[emergencyLightIndex].delay;
			}
			if (currentSpeed != 0) {
				leftOn = (emergencyLights[emergencyLightIndex].position == E_Left);
				rightOn = (emergencyLights[emergencyLightIndex].position == E_Right);
			}
			else {
				emergencyLightIndex = -1;
				emergencyLightDelay = 0;
			}

			setUpperPixels(colorBlack);
			if (leftOn) {
				setUpperPixels(emergencyLightColor, 0, 2);
				setUpperPixels(emergencyLightColor, 4, 2);
			}
			if (rightOn) {
				setUpperPixels(emergencyLightColor, topStripPixelCount - 2, 2);
				setUpperPixels(emergencyLightColor, topStripPixelCount - 6, 2);
			}

			drawSpeed = false;
			break;
		}
	}

	if (alwaysDrawSpeed || (drawSpeed && currentSpeed != 0)) {
		pixelIndex += currentSpeed / maxMotorSpeed * upperPixelSpeedFactor;
		if (pixelIndex >= topStripPixelCount / dotCount) {
			pixelIndex -= topStripPixelCount / dotCount;
		}
		else if (pixelIndex < 0) {
			pixelIndex += topStripPixelCount / dotCount;
		}

		for (auto i=-1; i<=dotCount; i++) {
			setUpperDot(dotColor, pixelIndex + i * topStripPixelCount / dotCount, dotWidth);
		}
	}

	switch (lightingTheme) {
		case Theme_Holidays: {
			if (currentSpeed != 0) {
				static TrolleyPixel sparkleColor = RGBWPixel(0, 0, 0, 255, true);
				drawSparkles(sparkleColor, 6, topStripStartIndex, topStripPixelCount);
			}
			break;
		}
	}
}

//--------------------------------------------

struct FlickerRec {
	uint8_t r;
	uint8_t g;
	uint8_t b;
	uint8_t duration;
};

FlickerRec flickerColors[] = {
	{ 205, 255, 220, 0 },
	{ 205, 255, 220, 10 },
	{ 0,   0,   0,   2 },
	{ 235, 255, 245, 1 },
	{ 90,  150, 105, 2 },
	{ 0,   0,   0,   2 },
	{ 90,  150, 105, 2 },
	{ 0,   0,   0,   2 },
	{ 235, 255, 245, 1 },
	{ 90,  150, 105, 2 },
	{ 0,   0,   0,   2 },
	{ 90,  150, 105, 2 },
	{ 0,   0,   0,   4 },
	{ 235, 255, 245, 1 },
	{ 35,  80,  45,  2 },
	{ 0,   0,   0,   3 },
	{ 145, 230, 160, 3 },
	{ 235, 255, 245, 1 },
};

constexpr size_t flickerColorCount = sizeof(flickerColors) / sizeof(*flickerColors);

void updateLowerPixelAnimation() {
	switch (lightingTheme) {
		case Theme_Party: {
			if (currentSpeed == 0) {
				setLowerPixels(colorInterior);
			}
			else {
				for (auto i=0; i<bottomStripPixelCount; i++) {
					TrolleyPixel* color = getLowerPixel(i);
					if (color) {
						for (auto j=0; j<numPixelChannels; j++) {
							if (color->col[j] > 0) {
								color->col[j] *= 0.9f;
							}
						}
					}
				}

				static int16_t partyFlashDelay = 0;
				partyFlashDelay--;
				if (partyFlashDelay <= 0) {
					partyFlashDelay = random(1, 6);
					float flashIndex = randomInRange(0, bottomStripPixelCount);
					setLowerDot(colorWhiteRGBW, flashIndex, randomInRange(1.0f, 3.0f));
				}
			}
			break;
		}
		case Theme_Spooky: {
			static int16_t flickerColorIndex = -1;
			static int16_t flickerDelay = 1;
			if (--flickerDelay <= 0) {
				flickerColorIndex++;
				if (flickerColorIndex >= flickerColorCount) {
					flickerColorIndex = 0;
				}
				else if (flickerColorIndex == 1) {
					playSound(audioFileShortCircuit);
				}
				else if (flickerColorIndex == 10) {
					currentSpeed *= 0.01f;
				}
				flickerDelay = flickerColors[flickerColorIndex].duration;
				if (flickerDelay == 0) {
					flickerDelay = random(4 * stripUpdateRate, 8 * stripUpdateRate);
				}
			}
			setLowerPixels(RGBWPixel(flickerColors[flickerColorIndex].r, flickerColors[flickerColorIndex].g, flickerColors[flickerColorIndex].b, 0));
			break;
		}
		case Theme_Festive: {
			static float beatDim = 0.0f;
			TrolleyPixel interior = colorInterior;

			beatDim *= 0.6f;

			if (audioFFT != NULL && audioFFT->fftReady()) {
				bool* beats = audioFFT->beatResults();

				if (beats[1] || beats[2] || beats[3] || beats[4]) {
					beatDim = 1.0;
				}
			}
			interior = mixColors(interior, colorBlack, beatDim);
			setLowerPixels(interior);
			break;
		}
		case Theme_Storm: {
			TrolleyPixel interior = colorInterior;

			stormDim *= 0.96f;

			if (audioFFT != NULL && audioFFT->fftReady()) {
				bool* beats = audioFFT->beatResults();

				if (beats[1] || beats[2] || beats[3] || beats[4]) {
					stormDim = 1.0;
				}
			}
			interior = mixColors(interior, colorBlack, stormDim);
			setLowerPixels(interior);
			break;
		}
		case Theme_Emergency: {
			if (currentSpeed != 0) {
				bool rightSide = emergencyLights[emergencyLightIndex].rightSide;
				setLowerPixels(!rightSide ? emergencyInteriorColor : colorBlack, 0, bottomStripPixelCount / 2);
				setLowerPixels(rightSide ? emergencyInteriorColor : colorBlack, bottomStripPixelCount / 2, bottomStripPixelCount / 2);
			}
			else {
				setLowerPixels(colorInterior);
			}
			break;
		}
		case Theme_Holidays: {
			static TrolleyPixel sparkleColor = RGBWPixel(0, 0, 0, 255, true);
			static TrolleyPixel directInterior = correctedPixel(colorInterior);
			setLowerPixels(directInterior);
			if (currentSpeed != 0) {
				drawSparkles(sparkleColor, 6, bottomStripStartIndex, bottomStripPixelCount);
				float speedFactor = abs(currentSpeed) / abs(lastTargetSpeed);
				setLowerPixels(mixColors(directInterior, currentSpeed <= 0 ? colorRedBright : colorGreenBright, speedFactor), 0, 4);
				setLowerPixels(mixColors(directInterior, currentSpeed > 0 ? colorRedBright : colorGreenBright, speedFactor), bottomStripPixelCount - 4, 4);
			}
			break;
		}
		case Theme_Basic:
		default: {
			setLowerPixels(colorInterior);
			break;
		}
	}

	movePassengers();
	drawPassengers();
}

//--------------------------------------------

void updateMotorPWM() {
	if (currentSpeed > 0.0f) {
		motorForward.set(currentSpeed);
		motorReverse.set(0);
	}
	else if (currentSpeed < 0.0f) {
		motorForward.set(0);
		motorReverse.set(-currentSpeed);
	}
	else {
		motorForward.set(0.0f);
		motorReverse.set(0.0f);
	}
}

void updateMotorSpeed() {
	static uint32_t lastMotorUpdate = 0;
	uint32_t now = millis();

	if ((now - lastMotorUpdate) >= motorUpdatePeriodMS) {
		lastMotorUpdate = now;
		float lastSpeed = currentSpeed;

		if (currentSpeed < targetSpeed) {
			currentSpeed = min(currentSpeed + motorAcceleration, targetSpeed);
		}
		else if (currentSpeed > targetSpeed) {
			currentSpeed = max(currentSpeed - motorAcceleration, targetSpeed);
		}

		if (currentSpeed != lastSpeed) {
			updateMotorPWM();
		}

		if (lastSpeed != 0 && currentSpeed == 0) {
			SerPrintf("Motor stopped.\n");
			initializePassengers();
		}
		else if (lastSpeed == 0 && currentSpeed != 0) {
			SerPrintf("Motor started.\n");
		}

		if (currentSpeed != 0) {
			if (audioFFT != NULL && !soundIsPlaying(soundChannelMusic)) {
				audioFFT->setEnabled(false);
				switch (lightingTheme) {
					case Theme_Holidays:
						playSound(audioFileJingle);
						break;
					case Theme_Party:
						audioFFT->setEnabled(true);
						playSound(audioFileSandstorm);
						break;
					case Theme_Emergency:
						playSound(audioFileSiren);
						break;
					case Theme_Festive:
						audioFFT->setEnabled(true);
						playSound(audioFileBelieve);
						// playSound(audioFileSweep);
						break;
					case Theme_Storm:
						playSound(audioFileRain, 0.5f);
						break;
				}
			}
	
			float current = abs(currentSpeed);
			float target = abs(targetSpeed);
	
			if (target != 0 || lastTargetSpeed == 0.0f) {
				setVolume(1.0f, soundChannelMusic);
			}
			else {
				setVolume(current / abs(lastTargetSpeed), soundChannelMusic);
			}
		}
		else if (soundIsPlaying(soundChannelMusic)) {
			stopSound(soundChannelMusic);
		}
	}
}

float motorSpeedToHomekitSpeed(float speed) {
	if (speed == 0) {
		return 0;
	}
	else {
		return (abs(speed) - minMotorSpeed) / (maxMotorSpeed - minMotorSpeed) * 100.f * (speed >= 0 ? 1.0f : -1.0f);
	}
}

void setMotorSpeed(float speed, bool immediate=false) {
	SerPrintf("Set Motor Speed: %.2f%s\n", speed, immediate ? " (immediate)" : "");
	WEBLOG("Set Motor Speed: %.2f%s", speed, immediate ? " (immediate)" : "");

	speed = constrain(speed, -homeKitFullScale, homeKitFullScale);

	if (speed != 0) {
		speed = (abs(speed) / 100.f * (maxMotorSpeed - minMotorSpeed) + minMotorSpeed) * (speed >= 0 ? 1.0f : -1.0f);
	}

	if ((speed != 0 && targetSpeed == 0) || (speed > 0 && targetSpeed < 0) || (speed < 0 && targetSpeed > 0)) {
		playSound(audioFileDing2);
	}
	else if (speed == 0 && targetSpeed != 0) {
		playSound(audioFileDing1);
	}

	if (speed != 0) {
		lastTargetSpeed = speed;
	}
	targetSpeed = speed;

	if (immediate) {
		currentSpeed = targetSpeed;
		updateMotorPWM();
	}
}

//--------------------------------------------

uint32_t magnetCount = 0;

constexpr uint16_t magnetDetectionThreshold = 300;
constexpr uint16_t magnetDetectCount = 2;

constexpr uint16_t magnetAverageCount = 20;
uint16_t magnetAverage;
bool haveMagnet = false;

bool magnetDetected() {
	bool magnet = haveMagnet;
	haveMagnet = false;
	return magnet;
}

void checkMagnetSensor() {
	static bool lastMagnetDetected = false;
	int16_t sensorValue = analogRead(pinHallSensor);
	int16_t delta = sensorValue - magnetAverage;

	if (abs(delta) >= magnetDetectionThreshold) {
		magnetCount++;
	}
	else {
		magnetCount = 0;
	}
	bool magnetDetected = magnetCount >= magnetDetectCount;
	bool newMagnet = magnetDetected && !lastMagnetDetected;

	haveMagnet |= newMagnet;

	lastMagnetDetected = magnetDetected;

	// Serial.printf(">Magnet:%d\n", sensorValue);
}

void calibrateMagnetSensor() {
	uint32_t total = 0;
	for (uint16_t i=0; i<magnetAverageCount; i++) {
		uint16_t reading = analogRead(pinHallSensor);
		total += reading;
		delay(2);
	}
	magnetAverage = total / magnetAverageCount;

	SerPrintf("Magnet Sensor Calibration: Average=%d\n", magnetAverage);
}

//--------------------------------------------

constexpr uint8_t ledStatusLevel = 0x01;
constexpr uint32_t whiteColorFlag = 1 << 24;

#define MAKE_RGB(r, g, b) (r<<16 | g<<8 | b)
#define MAKE_RGB_STATUS(r, g, b) ((r*ledStatusLevel)<<16 | (g*ledStatusLevel)<<8 | (b*ledStatusLevel))
#define R_COMP(c) ((c>>16) & 0xFF)
#define G_COMP(c) ((c>>8) & 0xFF)
#define B_COMP(c) (c & 0xFF)

constexpr uint32_t blackColor = MAKE_RGB_STATUS(0, 0, 0);
constexpr uint32_t flashColor = MAKE_RGB_STATUS(1, 0, 1);
constexpr uint32_t startColor = MAKE_RGB_STATUS(0, 1, 1);
constexpr uint32_t connectingColor = MAKE_RGB_STATUS(0, 0, 1);
constexpr uint32_t readyColor = MAKE_RGB(0, ledStatusLevel, 0);

Pixel indicator(indicatorDataPin, "GRB");
uint32_t currentIndicatorColor = 0xFFFFFFFF;

void setIndicator(uint32_t color) {
	if (color != currentIndicatorColor) {
		currentIndicatorColor = color;

		if (color & whiteColorFlag) {
			color &= 0xFF;
			indicator.set(indicator.RGB(color, color, color), 1);
		}
		else {
			indicator.set(indicator.RGB(R_COMP(color), G_COMP(color), B_COMP(color)), 1);
		}
	}
}

void setIndicator8(uint8_t color8) {
	setIndicator(whiteColorFlag | color8);
}

void flashIndicator(uint32_t color, uint16_t count, uint16_t period) {
	for (auto i=0; i<count; i++) {
		setIndicator(color);
		delay(period/4);
		setIndicator(0);
		delay(period*3/4);
	}
}

//--------------------------------------------

void startAutoMode();

struct Switch_Auto : Service::Switch {
	SpanCharacteristic *on;

	Switch_Auto() : Service::Switch() {
		new Characteristic::ConfiguredName("Auto");
		on = new Characteristic::On(false);
	}

	bool update() {
		autoMode = (bool)on->getNewVal();
		if (autoMode) {
			startAutoMode();
		}
		else {
			setMotorSpeed(0);
		}
		return true;
	}
	void off() {
		on->setVal(false);
		autoMode = false;
	}
};

Switch_Auto *switchAuto = NULL;

//--------------------------------------------

struct Sound_Control : Service::LightBulb {
	SpanCharacteristic *on;
	SpanCharacteristic *volume;

	Sound_Control() : Service::LightBulb() {
		new Characteristic::ConfiguredName("Sound");
		on = new Characteristic::On(true);
		volume = new Characteristic::Brightness(100, true);
		update();
	}

	bool update() {
		float value = pow(10, volume->getNewVal<float>() / 100.0) / 10.0;
		audioI2S->SetGain(on->getNewVal() * value);
		return true;
	}
};

//--------------------------------------------

struct Light_Control : Service::LightBulb {
	SpanCharacteristic *on;
	SpanCharacteristic *brightness;

	Light_Control() : Service::LightBulb() {
		new Characteristic::ConfiguredName("Lighting");
		on = new Characteristic::On(true);
		brightness = new Characteristic::Brightness(50, true);
		update();
	}

	bool update() {
		uint16_t brightnessVal = on->getNewVal<bool>() * (brightness->getNewVal<float>() / 100.0f * 50);
		
		if (brightnessVal != ledBrightness) {
			setLEDBrightness(brightnessVal);
			updateStrip();
		}
		return true;
	}
};

//--------------------------------------------

struct Motor_Control : Service::Fan {
	SpanCharacteristic *active;
	SpanCharacteristic *speed;
	SpanCharacteristic *direction;

	Motor_Control() : Service::Fan() {
		new Characteristic::ConfiguredName("Drive");
		active = new Characteristic::Active(false);
		speed = new Characteristic::RotationSpeed(50, true);
		direction = new Characteristic::RotationDirection(true);
	}

	bool update() {
		if (switchAuto != NULL) {
			switchAuto->off();
		}
		// SerPrintf("Motor Control Update: Active=%d, Speed=%d, Direction=%d\n", active->getNewVal(), speed->getNewVal(), direction->getNewVal());
		setMotorSpeed(active->getNewVal() * (direction->getNewVal() == 1 ? 1.0f : -1.0f) * (float)speed->getNewVal());
		return true;
	}
	void loop() {
		float homekitSpeed = motorSpeedToHomekitSpeed(targetSpeed);
		if (active->getVal() != (homekitSpeed != 0.0f)) {
			// SerPrintf("Motor Control: active:%d\n", homekitSpeed != 0.0f);
			active->setVal(homekitSpeed != 0.0f);
		}
		if (homekitSpeed != 0.0f && direction->getVal() != (homekitSpeed >= 0.0f)) {
			// SerPrintf("Motor Control: direction:%d\n", homekitSpeed >= 0.0f);
			direction->setVal(homekitSpeed >= 0.0f);
		}
		if (homekitSpeed != 0.0f && abs(speed->getVal() - abs(homekitSpeed)) > 0.05f) {
			// SerPrintf("Motor Control: speed:%0.2f (current=%0.2f)\n", abs(homekitSpeed), speed->getVal());
			speed->setVal(abs(homekitSpeed));
		}
	}
};

//--------------------------------------------

struct TVInput : Service::InputSource {

  SpanCharacteristic *inputID;
  SpanCharacteristic *inputName;
  
  TVInput(uint32_t id, const char *name) : Service::InputSource() {

	 inputID = new Characteristic::Identifier(id);
	 inputName = new Characteristic::ConfiguredName(name);
	 new Characteristic::IsConfigured(Characteristic::IsConfigured::CONFIGURED);
	 new Characteristic::CurrentVisibilityState(Characteristic::CurrentVisibilityState::VISIBLE);
  }
};

struct Theme_Control : Service::Television {
	SpanCharacteristic *active;
	SpanCharacteristic *activeID;
	SpanCharacteristic *displayOrder;

	Theme_Control() : Service::Television() {
		new Characteristic::ConfiguredName("Theme");
		active = new Characteristic::Active(true);
		activeID = new Characteristic::ActiveIdentifier(Theme_Basic, false);
		new Characteristic::RemoteKey();
		
		TLV8 orderTLV;

		orderTLV.add(1, Theme_Basic);
		orderTLV.add(0);
		orderTLV.add(1, Theme_Festive);
		orderTLV.add(0);
		orderTLV.add(1, Theme_Holidays);
		orderTLV.add(0);
		orderTLV.add(1, Theme_Party);
		orderTLV.add(0);
		orderTLV.add(1, Theme_Spooky);
		orderTLV.add(0);
		orderTLV.add(1, Theme_Storm);
		orderTLV.add(0);
		orderTLV.add(1, Theme_Space);
		orderTLV.add(0);
		orderTLV.add(1, Theme_Emergency);

		displayOrder = new Characteristic::DisplayOrder(orderTLV);

		this->addLink(new TVInput(Theme_Basic, "Basic"))
			->addLink(new TVInput(Theme_Festive, "Festive"))
			->addLink(new TVInput(Theme_Holidays, "Holidays"))
			->addLink(new TVInput(Theme_Party, "Party"))
			->addLink(new TVInput(Theme_Spooky, "Spooky"))
			->addLink(new TVInput(Theme_Storm, "Storm"))
			->addLink(new TVInput(Theme_Space, "Space"))
			->addLink(new TVInput(Theme_Emergency, "Emergency"));

		updateTheme();
	}
	
	void updateTheme() {
		setTheme(activeID->getNewVal());
	}
	boolean update() override {
		if (activeID->updated()) {
			updateTheme();
		}
		return true;
	}
	void loop() override {
		if (active->getVal() != 1) {
			active->setVal(1);
		}
	}
};

//--------------------------------------------

void createDevices() {
	SPAN_ACCESSORY();   // create Bridge

	SPAN_ACCESSORY(accessoryName);
		switchAuto = new Switch_Auto();
		new Motor_Control();
		new Theme_Control();
		new Light_Control();
		new Sound_Control();
}

//--------------------------------------------

void statusChanged(HS_STATUS status) {
	if (wifiConnected && status == HS_WIFI_CONNECTING) {
		wifiConnected = false;
		setIndicator(connectingColor);
		SerPrintf("Lost WIFI Connection...\n");
	}
}

void wifiReady(int ready) {
	wifiConnected = true;
	setIndicator(readyColor);
	SerPrintf("WIFI: Connected.\n");
}

//--------------------------------------------

void setup() {
	if (indicatorPowerPin != -1) {
		pinMode(indicatorPowerPin, OUTPUT);
		digitalWrite(indicatorPowerPin, HIGH);
	}
	
	#ifdef XDEBUG
	flashIndicator(flashColor, 10, 150);
	setIndicator(startColor);
	#endif

	SerBegin(115200);
	SerPrintf("ElectroTrolley Startup\n");

	SerPrintf("Setup LEDs...\n");
	buildGammaTable();
	clearStrip();
	updateStrip();
	updateDirectionPixels(false, false);
	setupSoundColors();

	SerPrintf("Calibrate Magnet Sensor...\n");
	calibrateMagnetSensor();

	SerPrintf("Init SPIFFS...\n");
	initFS();

	SerPrintf("Setup Audio...\n");
	audioI2S = new AudioOutputI2S();
	audioI2S->SetPinout(pin98357_BCLK, pin98357_LRC, pin98357_DIN);

	mixer = new AudioOutputMixerWithStop(mixerSampleCount, audioI2S);

	audioGens[soundChannelSFX1] = new AudioGeneratorWAV();
	audioOuts[soundChannelSFX1] = mixer->NewInput();
	audioFiles[soundChannelSFX1] = new AudioFileSourceSPIFFS();

	audioGens[soundChannelSFX2] = new AudioGeneratorWAV();
	audioOuts[soundChannelSFX2] = mixer->NewInput();
	audioFiles[soundChannelSFX2] = new AudioFileSourceSPIFFS();

	audioGens[soundChannelMusic] = new AudioGeneratorMP3();
	audioFFT = new AudioOutputFFT(mixer->NewInput());
	audioOuts[soundChannelMusic] = audioFFT;
	audioFiles[soundChannelMusic] = new AudioFileSourceSPIFFS();

	SerPrintf("Init HomeSpan...\n");
	homeSpan.setSketchVersion(versionString);
	homeSpan.setConnectionCallback(wifiReady);
	homeSpan.setStatusCallback(statusChanged);
	// homeSpan.enableWebLog(50);
	// homeSpan.setSerialInputDisable(true);
	homeSpan.begin(Category::Bridges, displayName, DEFAULT_HOST_NAME, modelName);

	SerPrintf("Create devices...\n");
	createDevices();

	SerPrintf("Init complete.\n");

	SerPrintf("Wait for WiFi...\n");
	setIndicator(connectingColor);
}

enum AutoModeState {
	autoModeStateIdle,
	autoModeStateWaiting,
	autoModeStateMoving,
};

AutoModeState autoModeState = autoModeStateWaiting;
uint32_t loopCount = 0;
uint32_t loopCountTarget = 0;
uint32_t nextAutoActionTime = 0;

void startAutoMode() {
	SerPrintf("Start Auto Mode...\n");
	setMotorSpeed(0);
	autoModeState = autoModeStateIdle;
	nextAutoActionTime = millis();
}

void checkKeyboardInput() {
	if (Serial.available()) {
		float deltaThreshold = audioFFT->getDeltaThreshold();
		uint16_t beatHoldTime = audioFFT->getBeatHoldTime();
		bool updateFFT = false;
		char c = Serial.read();
		switch (c) {
			case '+':
				deltaThreshold += 0.1f;
				updateFFT = true;
				break;
			case '-':
				deltaThreshold -= 0.1f;
				updateFFT = true;
				break;
			case 'u':
				beatHoldTime += 1;
				updateFFT = true;
				break;
			case 'd':
				if (beatHoldTime > 0) {
					beatHoldTime -= 1;
					updateFFT = true;
				}
				break;
		}
		if (updateFFT) {
			audioFFT->setDeltaThreshold(deltaThreshold);
			audioFFT->setBeatHoldTime(beatHoldTime);
			SerPrintf("FFT Settings: Delta Threshold=%.2f, Beat Hold Time=%d\n", deltaThreshold, beatHoldTime);
		}
	}
}

void loop() {
	homeSpan.poll();

	// checkKeyboardInput();

	uint32_t now = millis();

	static uint32_t maxLEDTimeMS = 0;
	static uint32_t lastStripUpdate = 0;
	static uint32_t stripUpdateCount = 0;
	if ((now - lastStripUpdate) >= updatePeriod()) {
		lastStripUpdate = now;
		updateUpperPixelAnimation();
		updateLowerPixelAnimation();
		updateDirectionPixels();
		updateStrip();
		stripUpdateCount++;
	}
	uint32_t ledProcessingTime = millis() - now;
	maxLEDTimeMS = max(maxLEDTimeMS, ledProcessingTime);

	static uint32_t lastSensorCheck = 0;
	if ((now - lastSensorCheck) >= 5) {
		lastSensorCheck = now;
		checkMagnetSensor();
	}

	if (magnetDetected()) {
		loopCount++;
		if (!autoMode || loopCount != loopCountTarget) {
			playSound(audioFileDing3);
		}
	}

	static uint32_t lastMotorUpdate = 0;
	static int8_t motorState = 3;

	if (autoMode && (int32_t)(now - nextAutoActionTime) >= 0) {
		switch (autoModeState) {
			case autoModeStateIdle:
				if (currentSpeed == 0 && !passengersMoving()) {
					autoModeState = autoModeStateWaiting;
					nextAutoActionTime = now + random(1000, 4000);
					SerPrintf("Auto Mode: Waiting to start moving.\n");
				}
				break;
			case autoModeStateWaiting:
				if ((int32_t)(now - nextAutoActionTime) >= 0) {
					autoModeState = autoModeStateMoving;
					loopCount = 0;
					loopCountTarget = random(2, 5);
					setMotorSpeed(randomInRange(40.0, 80.0) * (random(0, 2) == 0 ? 1.0f : -1.0f));
					SerPrintf("Auto Mode: Started moving. Loop count target: %d.\n", loopCountTarget);
				}
				break;
			case autoModeStateMoving:
				if (loopCount >= loopCountTarget) {
					autoModeState = autoModeStateIdle;
					loopCountTarget = 0;
					setMotorSpeed(0);
					SerPrintf("Auto Mode: Reached loop count target. Stopping.\n");
				}
				break;
		}
	}

	updateMotorSpeed();

	static uint32_t maxAudioTimeMS = 0;
	uint32_t audioStartTime = millis();
	updateAudio();
	uint32_t audioProcessingTime = millis() - audioStartTime;
	maxAudioTimeMS = max(maxAudioTimeMS, audioProcessingTime);

	#ifdef SHOW_STATUS
	static uint32_t updateTime = 0;
	if ((now - updateTime) >= 1000) {
		updateTime = now;
		SerPrintf("Updates: %d, Speed: %.2f, Target: %.2f, Max Audio: %dms, Max LED: %dms, FFT Count: %d\n", stripUpdateCount, currentSpeed, targetSpeed, maxAudioTimeMS, maxLEDTimeMS, audioFFT->getFFTCount());
		maxAudioTimeMS = 0;
		maxLEDTimeMS = 0;
		stripUpdateCount = 0;
	}
	#endif
}

