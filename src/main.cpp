#include <Arduino.h>

#include <Adafruit_NeoPixel.h>
#include <Preferences.h>
#include <tusb.h>
#include "TrolleyBLE.h"

using namespace TrolleyProtocol;

#include "SPIFFS.h"

#include "AudioFileSourceSPIFFS.h"
#include "AudioGeneratorWAV.h"
#include "AudioGeneratorMP3.h"
#include "AudioOutputI2S.h"
#include "AudioOutputI2SClock.h"
#include "AudioOutputMixerWithStop.h"
#include "AudioOutputFFT.h"
#include "WinterBells.h"
#include "HolidayAnimations.h"
#include "PassengerAnimation.h"
#include "SpaceAnimation.h"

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
// BLE-controlled ESP32 trolley with motor, RGBW lights, and mixed audio.
// The iOS app reads the theme catalog and current state from the trolley.
// Manual signed speed (-100...100) overrides automatic trips.
// See protocol/BLEProtocol.md and AGENTS.md for controls and theme behavior.
//
//--------------------------------------------

bool autoMode = false;

uint8_t lightingPercent = 50;
uint8_t volumePercent = 100;
Preferences controlPreferences;
bool preferencesReady = false;
bool settingsDirty = false;
uint32_t lastSettingChange = 0;
bool bluetoothReady = false;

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

constexpr float controlFullScale = 100.0;

//--------------------------------------------

constexpr uint16_t motorUpdateRate = 30;
constexpr uint32_t motorUpdatePeriodMS = 1000 / motorUpdateRate;
constexpr float motorAccelerationTime = 2.0; // Time in seconds to go from 0 to full speed
constexpr float motorAcceleration = controlFullScale / (motorAccelerationTime * motorUpdateRate); // Speed change per loop iteration

uint8_t motorPWMIndex = 2;
uint16_t motorPWMFrequency = 500;

constexpr uint8_t motorPWMResolution = 10;
constexpr uint16_t motorPWMFullScale = (1 << motorPWMResolution) - 1;

float minMotorSpeed = 30.0f;
float maxMotorSpeed = 75.0f;
uint8_t defaultSpeedPercent = 5;

MotorSettings currentMotorSettings() {
	return {uint8_t(minMotorSpeed), uint8_t(maxMotorSpeed), motorPWMIndex, defaultSpeedPercent};
}

float currentSpeed = 0.0;
float targetSpeed = 0.0;
float lastTargetSpeed = 0.0;
bool usbMotorInhibited = false;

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
	audioFileCarolBells,
	audioFileSugarPlum,
	audioFileWizards,
	audioFileWarpDeparture,
	audioFileWarpArrival,
	audioFileWarpAmbience,
	audioFileWarpFlip,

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
	{ "/CarolBells.mp3", soundChannelMusic },
	{ "/sugarplum.mp3", soundChannelMusic },
	{ "/wizards.mp3", soundChannelMusic },
	{ "/warp.wav", soundChannelSFX2 },
	{ "/warp-out.wav", soundChannelSFX2 },
	{ "/warp-ambience.mp3", soundChannelMusic },
	{ "/warp-flip.wav", soundChannelSFX2 },
};

constexpr uint32_t mixerSampleCount = 64;
// Match ESP8266Audio's existing DMA defaults explicitly, and use the same
// configuration to align Space's visual timeline with audible WAV playback.
constexpr uint32_t audioDMABufferCount = 5;
constexpr uint32_t audioDMAFramesPerBuffer = 576;
constexpr uint32_t spaceAudioSampleRate = 11025;
constexpr float spaceAudioOutputLatency = float(audioDMABufferCount * audioDMAFramesPerBuffer + mixerSampleCount)
    / spaceAudioSampleRate;

AudioOutputI2SClock* audioI2S = NULL;
AudioOutputFFT* audioFFT = NULL;
AudioOutputMixerWithStop* mixer = NULL;
AudioOutput* audioOuts[mixerInputCount] = { NULL };
AudioGenerator* audioGens[mixerInputCount] = { NULL };
AudioFileSource* audioFiles[mixerInputCount] = { NULL };

void stopSound(SoundChannelType channel) {
	if (channel<mixerInputCount && audioGens[channel]!=NULL && audioOuts[channel]!=NULL) {
		if (audioGens[channel]->isRunning()) {
			audioGens[channel]->stop();
		}
		// Also cancel this channel's natural-EOF drain when a new command
		// or theme explicitly stops it after its decoder has already finished.
		audioOuts[channel]->stop();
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
			mixer->setDrainOnStop(true);
			if (!audioGens[i]->loop()) {
				SerPrintf("Generator %s finished.\n", soundChannelNames[i]);
				audioGens[i]->stop();
				audioOuts[i]->stop();
				audioFiles[i]->close();
			}
			mixer->setDrainOnStop(false);
		}
	}
	mixer->loop();
}

//--------------------------------------------

ThemeType lightingTheme = Theme_Basic;

uint32_t lastThemeChangeTime = 0;
int32_t themeIndex = -1;
WinterBells::Animation winterBells;
HolidayAnimations::SugarPlum sugarPlum;
HolidayAnimations::NorthernLights northernLights;
Space::Animation spaceAnimation;
uint32_t spaceLastFrame = 0;
uint32_t musicThemeLastFrame = 0;
void updateMotorPWM();

void handleSpaceSound(Space::Sound sound) {
	switch (sound) {
		case Space::Sound::departure:
			playSound(audioFileWarpDeparture);
			stopSound(soundChannelMusic);
			break;
		case Space::Sound::ambience:
			audioFFT->setEnabled(false);
			playSound(audioFileWarpAmbience);
			break;
		case Space::Sound::arrival:
			// Keep I2S running through the handoff so the queued ambience
			// ends as warp-out reaches the speaker.
			playSound(audioFileWarpArrival);
			stopSound(soundChannelMusic);
			break;
		case Space::Sound::reverse:
			playSound(audioFileWarpFlip);
			// Preserve cruise ambience; an interrupted launch/stop may need
			// it started, but reversing an existing cruise must not restart it.
			if (!soundIsPlaying(soundChannelMusic)) {
				audioFFT->setEnabled(false);
				playSound(audioFileWarpAmbience);
			}
			break;
		case Space::Sound::cancel:
			stopSound(soundChannelSFX2);
			stopSound(soundChannelMusic);
			break;
		default: break;
	}
}

void setTheme(ThemeType theme) {
	if (theme != lightingTheme) {
		if (lightingTheme == Theme_Space || theme == Theme_Space) stopSound(soundChannelSFX2);
		lightingTheme = theme;
		lastThemeChangeTime = millis();
		themeIndex = -1;
		stopSound(soundChannelMusic);
		winterBells.reset();
		sugarPlum.reset();
		northernLights.reset();
		spaceAnimation.reset(currentSpeed, currentMotorSettings().controlSpeed(targetSpeed),
		    minMotorSpeed, maxMotorSpeed, spaceAudioOutputLatency);
		if (theme == Theme_Space && spaceAnimation.ambience) handleSpaceSound(Space::Sound::ambience);
		else if (theme == Theme_Space && targetSpeed != 0) {
			handleSpaceSound(spaceAnimation.command(currentSpeed, currentMotorSettings().controlSpeed(targetSpeed),
			    minMotorSpeed, maxMotorSpeed, spaceAudioOutputLatency));
		}
		spaceLastFrame = millis();
		musicThemeLastFrame = millis();
		SerPrintf("Theme selected: %d\n", lightingTheme);
	}
}

constexpr uint16_t baseUpdateRate = 30;
constexpr uint16_t fastUpdateRate = 100;

uint32_t stripUpdateRate() {
	switch (lightingTheme) {
		case Theme_Storm:
		case Theme_Space:
			return fastUpdateRate;
		default:
			return baseUpdateRate;
	}
}

uint32_t stripUpdatePeriodMS() {
	return 1000 / stripUpdateRate();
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

constexpr uint16_t numPixelChannels = 4;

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
	const float hue = fmodf(fmodf(h, 360.0f) + 360.0f, 360.0f) / 60.0f;
	const float chroma = v * s;
	const float secondary = chroma * (1.0f - fabsf(fmodf(hue, 2.0f) - 1.0f));
	const float offset = v - chroma;
	float red = 0, green = 0, blue = 0;
	switch (int(hue)) {
		case 0: red = chroma; green = secondary; break;
		case 1: red = secondary; green = chroma; break;
		case 2: green = chroma; blue = secondary; break;
		case 3: green = secondary; blue = chroma; break;
		case 4: red = secondary; blue = chroma; break;
		default: red = chroma; blue = secondary; break;
	}
	return RGBWPixel(uint8_t((red + offset) * 255), uint8_t((green + offset) * 255), uint8_t((blue + offset) * 255), w, direct);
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

TrolleyPixel colorSparkle = RGBWPixel(0, 0, 0, 255, true);
TrolleyPixel colorSparklePlus = RGBWPixel(255, 255, 255, 255, true);

TrolleyPixel colorInterior = colorWhiteW;

TrolleyPixel colorForward = colorWhiteW;;
TrolleyPixel colorStopped = colorRed;

constexpr uint8_t ledBrightness = 50;
uint8_t gammaTable[256];
TrolleyPixel trolleyPixels[pixelStripCount];

Adafruit_NeoPixel lightStrip(pixelStripCount, pinPixelStripRGBW, NEO_GRBW + NEO_KHZ800);

constexpr float gammaLED = 2.4f;

void buildGammaTable() {
	for (auto i=0; i<256; i++) {
		gammaTable[i] = (uint8_t)(pow((float)i / 255.0f, gammaLED) * (float)ledBrightness + 0.5f);
	}
}

TrolleyPixel correctedPixel(TrolleyPixel pixel) {
	return pixel.direct ? pixel : RGBWPixel(gammaTable[pixel.r], gammaTable[pixel.g], gammaTable[pixel.b], gammaTable[pixel.w], true);
}

uint8_t clamp8(float value, float min, float max);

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

void updateStrip() {
	for (auto index=0; index<pixelStripCount; index++) {
		const auto& pixel = trolleyPixels[index];
		// Direct effects retain their existing intensity at 100%, but now obey
		// the global slider as well, including a true blackout at zero.
		const auto channel = [&](uint8_t value) -> uint8_t {
			return uint8_t(uint16_t(pixel.direct ? value : gammaTable[value]) * lightingPercent / 100);
		};
		lightStrip.setPixelColor(index, channel(pixel.r), channel(pixel.g), channel(pixel.b), channel(pixel.w));
	}
	lightStrip.show();
}

void clearStrip() {
	for (auto i=0; i<pixelStripCount; i++) {
		trolleyPixels[i] = colorBlack;
	}
}

TrolleyPixel* getPixel(uint16_t index) {
	return &trolleyPixels[index < pixelStripCount ? index : pixelStripCount - 1];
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

template <typename T>
T wrapToRange(T value, T min, T max) {
	T range = max - min;
	while (value < min) {
		value += range;
	}
	while (value > max) {
		value -= range;
	}
	return value;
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

void setDot(TrolleyPixel color, float center, float width, int16_t minIndex, int16_t maxIndex, float opacity = 1.0f) {
	float left = center - width * 0.5f;
	float right = center + width * 0.5f;
	int16_t leftIndex = (int16_t)floor(left);
	int16_t rightIndex = (int16_t)floor(right);
	float leftFraction = left - leftIndex;
	float rightFraction = right - rightIndex;

	if (leftIndex == rightIndex) {
		setPixelWithOpacity(color, leftIndex, (rightFraction - leftFraction) * opacity, minIndex, maxIndex);
	}
	else {
		setPixelWithOpacity(color, leftIndex, (1.0f - leftFraction) * opacity, minIndex, maxIndex);

		for (auto i=leftIndex+1; i<rightIndex; i++) {
			setPixelWithOpacity(color, i, opacity, minIndex, maxIndex);
		}

		setPixelWithOpacity(color, rightIndex, rightFraction * opacity, minIndex, maxIndex);
	}
}

void setUpperDot(TrolleyPixel color, float center, float width) {
	setDot(color, topStripStartIndex + center, width, topStripStartIndex, topStripStartIndex + topStripPixelCount);
}

void setLowerDot(TrolleyPixel color, float center, float width, float opacity = 1.0f) {
	setDot(color, bottomStripStartIndex + bottomStripPixelCount - center, width, bottomStripStartIndex, bottomStripStartIndex + bottomStripPixelCount, opacity);
}

//--------------------------------------------

void updateDirectionPixels(bool forward = currentSpeed > 0, bool reverse = currentSpeed < 0) {
	TrolleyPixel frontColor, rearColor;
	if (bluetoothReady) {
		switch (lightingTheme) {
			case Theme_SugarPlum: {
				frontColor = forward ? colorForward : colorPurple;
				rearColor = reverse ? colorForward : colorPurple;
				break;
			}
			case Theme_Emergency: {
				uint32_t time = millis();
				frontColor = forward ? colorForward : colorStopped;
				rearColor = reverse ? colorForward : colorStopped;
				if ((forward || reverse) && ((time / 125) % 2 == 0)) {
					frontColor = colorBlack;
					rearColor = colorBlack;
				}
				break;
			}
			case Theme_Party: {
				static float dirHue = 0.0f;
				dirHue = wrapToRange(dirHue + 6.0f, 0.0f, 360.0f);
				TrolleyPixel color = HSVPixel(dirHue, 1.0f, 1.0f, 0, true);
				frontColor = forward ? color : colorStopped;
				rearColor = reverse ? color : colorStopped;
				break;
			}
			default: {
				frontColor = forward ? colorForward : colorStopped;
				rearColor = reverse ? colorForward : colorStopped;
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

struct PassengerRec {
	float position;
	float initialPosition;
	float targetPosition;
	float speed;
	uint32_t startedAt;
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
		passengers[i].startedAt = millis();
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
	const uint32_t now = millis();
	for (auto i=0; i<passengerCount; i++) {
		if (passengers[i].moving) {
			const float elapsed = float(now - passengers[i].startedAt) / 1000.0f;
			const float remaining = abs(passengers[i].targetPosition - passengers[i].position)
				/ (abs(passengers[i].speed) * stripUpdateRate());
			const float shadowGain = lightingTheme == Theme_Space ? 1 - spaceAnimation.impactFlash() : 1;
			setLowerDot(colorBlack, passengers[i].position, 2.0f, PassengerAnimation::opacity(elapsed, remaining) * shadowGain);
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
		float hue = wrapToRange(startHue + (float)(i - startIndex) / (float)(endIndex - startIndex) * 360.0f, 0.0f, 360.0f);
		setPixel(HSVPixel(hue, 1.0f, 1.0f), i);
	}
}

void drawSparkles(TrolleyPixel color, uint16_t sparklCount, int16_t startIndex, int16_t count) {
	uint8_t sparkleSet[(count+2)] = {0};
	for (auto i=0; i<sparklCount; i++) {
		if (random(0, 1000) < 10) {
			int16_t sparkleIndex = random(1, count);
			if (!sparkleSet[sparkleIndex] && !sparkleSet[sparkleIndex+2]) {
				sparkleSet[sparkleIndex+1] = 1;
				setPixel(color, startIndex + sparkleIndex);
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

int16_t emergencyLightDelay = 0;

float stormDim = 0.0f;

constexpr float rainbowSpeedFactor = 11.0f;

TrolleyPixel musicThemePixel(WinterBells::Color color) {
	return RGBWPixel(lroundf(color.r * 255), lroundf(color.g * 255),
	                 lroundf(color.b * 255), lroundf(color.w * 255));
}

TrolleyPixel sugarPlumPixel(WinterBells::Color color, float pulse) {
	auto pixel = correctedPixel(musicThemePixel(color));
	// Keep the steady lighting at its normal gamma-corrected level, but
	// raise a twinkle's peak from ledBrightness to the full 255 output.
	const float gain = 1 + (255.0f / ledBrightness - 1) * std::clamp(pulse, 0.0f, 1.0f);
	for (auto& value : pixel.col) value = clamp8(lroundf(value * gain), 0, 255);
	return pixel;
}

void updateUpperPixelAnimation() {
	static float pixelIndex = 0;

	TrolleyPixel dotColor = colorRed;
	uint16_t dotCount = 2;
	float dotWidth = 3.0f * abs(currentSpeed) / maxMotorSpeed;
	bool drawSpeed = true;
	bool alwaysDrawSpeed = false;

	switch (lightingTheme) {
		default:
		case Theme_Basic: {
			setUpperPixels(colorCyan);
			break;
		}
		case Theme_Festive: {
			static float rainbowHue = 0.0f;
			rainbowHue += ((currentSpeed==0) ? 10 : -currentSpeed) / maxMotorSpeed * rainbowSpeedFactor;
			rainbowHue = wrapToRange(rainbowHue, 0.0f, 360.0f);
			drawRainbow(rainbowHue, topStripStartIndex, topStripStartIndex + topStripPixelCount);
			drawSpeed = false;
			break;
		}
		case Theme_WinterBells:
		case Theme_SugarPlum:
		case Theme_NorthernLights: {
			const uint32_t now = millis();
			const float delta = float(now - musicThemeLastFrame) / 1000;
			musicThemeLastFrame = now;
			float energy = 0;
			if (audioFFT != NULL && soundIsPlaying(soundChannelMusic)) {
				audioFFT->fftReady();
				energy = audioFFT->sourceEnergy();
			}
			const float fade = targetSpeed == 0 && lastTargetSpeed != 0
				? min(1.0f, abs(currentSpeed / lastTargetSpeed)) : 1.0f;
			if (lightingTheme == Theme_WinterBells) winterBells.advance(delta, currentSpeed != 0, fade, energy);
			else if (lightingTheme == Theme_SugarPlum) sugarPlum.advance(delta, currentSpeed != 0, fade, energy);
			else northernLights.advance(delta, currentSpeed != 0, fade, energy);
			for (unsigned i = 0; i < topStripPixelCount; ++i) {
				const auto color = lightingTheme == Theme_WinterBells ? winterBells.upper(i)
					: lightingTheme == Theme_SugarPlum ? sugarPlum.upper(i) : northernLights.upper(i);
				const auto pixel = lightingTheme == Theme_SugarPlum
					? sugarPlumPixel(color, sugarPlum.upperPulse(i)) : musicThemePixel(color);
				setPixel(pixel, topStripStartIndex + i);
			}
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
			else if (audioFFT != NULL) {
				audioFFT->fftReady();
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
					lightningStartDelay = random(5, 10) * stripUpdateRate();
					stormDim = randomInRange(0.4f, 0.8f);
				}
				else {
					setUpperDot(colorLightning, lightningPosition, lightningWidth);
					lightningPosition += lightningDirection * randomInRange(-0.3f, 0.45f);
				}
			}
			if (lightningStartDelay == stripUpdateRate() / 4) {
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
			if (themeIndex < 0 || --emergencyLightDelay <= 0) {
				themeIndex++;
				if (themeIndex >= emergencyLightCount) {
					themeIndex = 0;
				}
				emergencyLightDelay = emergencyLights[themeIndex].delay;
			}
			if (currentSpeed != 0) {
				leftOn = (emergencyLights[themeIndex].position == E_Left);
				rightOn = (emergencyLights[themeIndex].position == E_Right);
			}
			else {
				themeIndex = -1;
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
		case Theme_Space: {
			const uint32_t now = millis();
			const bool wasCharging = spaceAnimation.phase == Space::Phase::charging;
			handleSpaceSound(spaceAnimation.advance(float(now - spaceLastFrame) / 1000));
			spaceLastFrame = now;
			if (wasCharging && spaceAnimation.phase == Space::Phase::jump) {
				// Apply the warp jump on the flash frame instead of waiting
				// for the next regular 30 Hz motor update.
				currentSpeed = spaceAnimation.motorSpeed;
				updateMotorPWM();
			}
			for (unsigned i = 0; i < topStripPixelCount; ++i) {
				setPixel(musicThemePixel(spaceAnimation.upper(i)), topStripStartIndex + i);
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
				drawSparkles(colorSparkle, 6, topStripStartIndex, topStripPixelCount);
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
		case Theme_Space: {
			for (unsigned i = 0; i < bottomStripPixelCount; ++i) {
				setLowerPixels(musicThemePixel(spaceAnimation.lower(i)), i, 1);
			}
			break;
		}
		case Theme_WinterBells:
		case Theme_SugarPlum:
		case Theme_NorthernLights: {
			for (unsigned i = 0; i < bottomStripPixelCount; ++i) {
				const auto color = lightingTheme == Theme_WinterBells ? winterBells.lower(i)
					: lightingTheme == Theme_SugarPlum ? sugarPlum.lower(i) : northernLights.lower(i);
				const auto pixel = lightingTheme == Theme_SugarPlum
					? sugarPlumPixel(color, sugarPlum.lowerPulse(i)) : musicThemePixel(color);
				setLowerPixels(pixel, i, 1);
			}
			break;
		}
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
					setLowerDot(colorWhiteRGBW, randomInRange(0, bottomStripPixelCount), randomInRange(1.0f, 3.0f));
				}
			}
			break;
		}
		case Theme_Spooky: {
			static int16_t flickerDelay = 1;
			if (themeIndex < 0 || --flickerDelay <= 0) {
				themeIndex++;
				if (themeIndex >= flickerColorCount) {
					themeIndex = 0;
				}
				else if (themeIndex == 1) {
					playSound(audioFileShortCircuit);
				}
				else if (themeIndex == 10) {
					currentSpeed *= 0.01f;
				}
				flickerDelay = flickerColors[themeIndex].duration;
				if (flickerDelay == 0) {
					flickerDelay = random(4, 8) * stripUpdateRate();
				}
			}
			setLowerPixels(RGBWPixel(flickerColors[themeIndex].r, flickerColors[themeIndex].g, flickerColors[themeIndex].b, 0));
			break;
		}
		case Theme_Festive: {
			static float beatDim = 0.0f;

			beatDim *= 0.6f;

			if (audioFFT != NULL && audioFFT->fftReady()) {
				bool* beats = audioFFT->beatResults();

				if (beats[1] || beats[2] || beats[3] || beats[4]) {
					beatDim = 1.0;
				}
			}
			setLowerPixels(mixColors(colorInterior, colorBlack, beatDim));
			break;
		}
		case Theme_Storm: {
			stormDim *= 0.96f;
			setLowerPixels(mixColors(colorInterior, colorBlack, stormDim));
			break;
		}
		case Theme_Emergency: {
			if (currentSpeed != 0) {
				bool rightSide = emergencyLights[themeIndex].rightSide;
				setLowerPixels(!rightSide ? emergencyInteriorColor : colorBlack, 0, bottomStripPixelCount / 2);
				setLowerPixels(rightSide ? emergencyInteriorColor : colorBlack, bottomStripPixelCount / 2, bottomStripPixelCount / 2);
			}
			else {
				setLowerPixels(colorInterior);
			}
			break;
		}
		case Theme_Holidays: {
			setLowerPixels(colorInterior);
			if (currentSpeed != 0) {
				drawSparkles(colorSparkle, 6, bottomStripStartIndex, bottomStripPixelCount);
				float speedFactor = abs(currentSpeed) / abs(lastTargetSpeed);
				setLowerPixels(mixColors(colorInterior, currentSpeed <= 0 ? colorRedBright : colorGreenBright, speedFactor), 0, 2);
				setLowerPixels(mixColors(colorInterior, currentSpeed > 0 ? colorRedBright : colorGreenBright, speedFactor), bottomStripPixelCount - 2, 2);
			}
			break;
		}
		default: {
			setLowerPixels(colorInterior);
			break;
		}
	}

	movePassengers();
	drawPassengers();
}

//--------------------------------------------

bool usbHostActive() {
	// Detect the USB bus itself, independently of an open CDC serial terminal.
	return tud_connected() && !tud_suspended();
}

void updateMotorPWM() {
	const uint16_t duty = usbHostActive() ? 0 : lroundf(abs(currentSpeed) / 100.0f * motorPWMFullScale);
	// Clear the opposite direction before driving the motor.
	if (currentSpeed > 0) {
		ledcWrite(pinDRV8871ReversePWM, 0);
		ledcWrite(pinDRV8871ForwardPWM, duty);
	}
	else {
		ledcWrite(pinDRV8871ForwardPWM, 0);
		ledcWrite(pinDRV8871ReversePWM, currentSpeed < 0 ? duty : 0);
	}
}

void updateUSBMotorOutput() {
	const bool inhibited = usbHostActive();
	if (inhibited == usbMotorInhibited) return;
	usbMotorInhibited = inhibited;
	// Refresh even at a steady speed; all motion, theme and audio state stays intact.
	updateMotorPWM();
}

bool changeMotorPWM(uint8_t index) {
	const uint16_t frequency = motorPWMFrequencies[index];
	if (frequency == motorPWMFrequency) return true;
	// Reconfigure both directions with their outputs off, then restore the current duty.
	ledcWrite(pinDRV8871ForwardPWM, 0);
	ledcWrite(pinDRV8871ReversePWM, 0);
	const bool forward = ledcChangeFrequency(pinDRV8871ForwardPWM, frequency, motorPWMResolution) != 0;
	const bool reverse = ledcChangeFrequency(pinDRV8871ReversePWM, frequency, motorPWMResolution) != 0;
	if (!forward || !reverse) {
		const bool restoredForward = ledcChangeFrequency(pinDRV8871ForwardPWM, motorPWMFrequency, motorPWMResolution) != 0;
		const bool restoredReverse = ledcChangeFrequency(pinDRV8871ReversePWM, motorPWMFrequency, motorPWMResolution) != 0;
		if (restoredForward && restoredReverse) updateMotorPWM();
		return false;
	}
	motorPWMIndex = index;
	motorPWMFrequency = frequency;
	updateMotorPWM();
	return true;
}

void updateMotorSpeed() {
	static uint32_t lastMotorUpdate = 0;
	uint32_t now = millis();

	if ((now - lastMotorUpdate) >= motorUpdatePeriodMS) {
		lastMotorUpdate = now;
		float lastSpeed = currentSpeed;

		if (lightingTheme == Theme_Space) {
			currentSpeed = spaceAnimation.motorSpeed;
		}
		else if (currentSpeed < targetSpeed) {
			currentSpeed = min(currentSpeed + motorAcceleration, targetSpeed);
		}
		else if (currentSpeed > targetSpeed) {
			currentSpeed = max(currentSpeed - motorAcceleration, targetSpeed);
		}

		if (currentSpeed != lastSpeed) {
			updateMotorPWM();
		}

		if (lastSpeed != 0 && currentSpeed == 0 && targetSpeed == 0) {
			SerPrintf("Motor stopped.\n");
			initializePassengers();
		}
		else if (lastSpeed == 0 && currentSpeed != 0) {
			SerPrintf("Motor started.\n");
		}

		if (currentSpeed != 0 || (lightingTheme == Theme_Space && spaceAnimation.ambience && targetSpeed != 0)) {
			const float musicVolume = lightingTheme == Theme_Storm ? 0.2f : 1.0f;
			if (audioFFT != NULL && !soundIsPlaying(soundChannelMusic)) {
				audioFFT->setEnabled(false);
				switch (lightingTheme) {
					case Theme_Space:
						if (spaceAnimation.ambience) playSound(audioFileWarpAmbience);
						break;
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
					case Theme_WinterBells:
						audioFFT->setEnabled(true);
						playSound(audioFileCarolBells);
						break;
					case Theme_SugarPlum:
						audioFFT->setEnabled(true);
						playSound(audioFileSugarPlum);
						break;
					case Theme_NorthernLights:
						audioFFT->setEnabled(true);
						playSound(audioFileWizards);
						break;
					case Theme_Storm:
						playSound(audioFileRain, musicVolume);
						break;
				}
			}
	
			float current = abs(currentSpeed);
			float target = abs(targetSpeed);
	
			if (target != 0 || lastTargetSpeed == 0.0f) {
				setVolume(musicVolume, soundChannelMusic);
			}
			else {
				setVolume(musicVolume * current / abs(lastTargetSpeed), soundChannelMusic);
			}
		}
		else if (soundIsPlaying(soundChannelMusic)) {
			stopSound(soundChannelMusic);
		}
	}
}

float motorSpeedToControlSpeed(float speed) {
	return currentMotorSettings().controlSpeed(speed);
}

float controlSpeedToMotorSpeed(float speed) {
	return currentMotorSettings().motorSpeed(speed);
}

void setMotorSpeed(float speed, bool immediate=false) {
	SerPrintf("Set Motor Speed: %.2f%s\n", speed, immediate ? " (immediate)" : "");

	speed = constrain(speed, -controlFullScale, controlFullScale);
	speed = controlSpeedToMotorSpeed(speed);

	if (lightingTheme != Theme_Space) {
		if ((speed != 0 && targetSpeed == 0) || (speed > 0 && targetSpeed < 0) || (speed < 0 && targetSpeed > 0)) {
			playSound(audioFileDing2);
		}
		else if (speed == 0 && targetSpeed != 0) {
			playSound(audioFileDing1);
		}
	}

	if (speed != 0) {
		lastTargetSpeed = speed;
	}
	targetSpeed = speed;
	if (lightingTheme == Theme_Space) {
		handleSpaceSound(spaceAnimation.command(currentSpeed, currentMotorSettings().controlSpeed(targetSpeed),
		    minMotorSpeed, maxMotorSpeed, spaceAudioOutputLatency));
	}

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

Adafruit_NeoPixel indicator(1, indicatorDataPin, NEO_GRB + NEO_KHZ800);
uint32_t currentIndicatorColor = 0xFFFFFFFF;

void setIndicator(uint32_t color) {
	if (color != currentIndicatorColor) {
		currentIndicatorColor = color;

		if (color & whiteColorFlag) {
			color &= 0xFF;
			indicator.setPixelColor(0, color, color, color);
		}
		else {
			indicator.setPixelColor(0, R_COMP(color), G_COMP(color), B_COMP(color));
		}
		indicator.show();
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

void applyLighting() {
	updateStrip();
}

void applyVolume() {
	const float gain = volumePercent == 0 ? 0.0f : powf(10.0f, volumePercent / 100.0f) / 10.0f;
	audioI2S->SetGain(gain);
}

State readControlState() {
	State state;
	state.theme = lightingTheme;
	state.automatic = autoMode;
	state.speed = int8_t(lroundf(motorSpeedToControlSpeed(targetSpeed)));
	state.lighting = lightingPercent;
	state.volume = volumePercent;
	state.motor = currentMotorSettings();
	return state;
}

Status applyControlCommand(const Command& command) {
	const auto status = currentMotorSettings().validate(command);
	if (status != Status::OK) return status;
	const float requestedSpeed = motorSpeedToControlSpeed(targetSpeed);
	switch (command.setting) {
		case Setting::Theme:
			setTheme(static_cast<ThemeType>(command.value));
			break;
		case Setting::Auto:
			autoMode = command.value != 0;
			if (autoMode) startAutoMode();
			else setMotorSpeed(0);
			return Status::OK;
		case Setting::Speed:
			autoMode = false;
			setMotorSpeed(command.signedValue());
			return Status::OK;
		case Setting::Lighting:
			lightingPercent = command.value;
			applyLighting();
			break;
		case Setting::Volume:
			volumePercent = command.value;
			applyVolume();
			break;
		case Setting::MinMotorSpeed:
			minMotorSpeed = command.value;
			setMotorSpeed(requestedSpeed);
			break;
		case Setting::MaxMotorSpeed:
			maxMotorSpeed = command.value;
			setMotorSpeed(requestedSpeed);
			break;
		case Setting::MotorPWM:
			if (!changeMotorPWM(command.value)) return Status::MotorPWMFailed;
			break;
		case Setting::DefaultSpeed:
			defaultSpeedPercent = command.value;
			break;
	}
	settingsDirty = true;
	lastSettingChange = millis();
	return Status::OK;
}

void restoreSettings() {
	preferencesReady = controlPreferences.begin("trolley", false);
	if (!preferencesReady) return;
	const uint8_t theme = controlPreferences.getUChar("theme", Theme_Basic);
	lightingTheme = validTheme(theme) ? static_cast<ThemeType>(theme) : Theme_Basic;
	lightingPercent = min(uint8_t(100), controlPreferences.getUChar("lighting", 50));
	volumePercent = min(uint8_t(100), controlPreferences.getUChar("volume", 100));
	const uint8_t minimum = controlPreferences.getUChar("motorMin", 30);
	const uint8_t maximum = controlPreferences.getUChar("motorMax", 75);
	if (minimum < maximum && maximum <= 100) {
		minMotorSpeed = minimum;
		maxMotorSpeed = maximum;
	}
	motorPWMIndex = controlPreferences.getUChar("motorPWM", 2);
	if (motorPWMIndex >= motorPWMFrequencies.size()) motorPWMIndex = 2;
	motorPWMFrequency = motorPWMFrequencies[motorPWMIndex];
	defaultSpeedPercent = controlPreferences.getUChar("defaultSpeed", 5);
	if (defaultSpeedPercent < 5 || defaultSpeedPercent > 50) defaultSpeedPercent = 5;
}

void saveSettingsIfNeeded() {
	// Debounce flash writes while sliders are being dragged. Motion always boots stopped.
	if (!preferencesReady || !settingsDirty || millis() - lastSettingChange < 1000) return;
	const bool savedTheme = controlPreferences.putUChar("theme", lightingTheme) == 1;
	const bool savedLighting = controlPreferences.putUChar("lighting", lightingPercent) == 1;
	const bool savedVolume = controlPreferences.putUChar("volume", volumePercent) == 1;
	const bool savedMinimum = controlPreferences.putUChar("motorMin", uint8_t(minMotorSpeed)) == 1;
	const bool savedMaximum = controlPreferences.putUChar("motorMax", uint8_t(maxMotorSpeed)) == 1;
	const bool savedPWM = controlPreferences.putUChar("motorPWM", motorPWMIndex) == 1;
	const bool savedDefaultSpeed = controlPreferences.putUChar("defaultSpeed", defaultSpeedPercent) == 1;
	settingsDirty = !(savedTheme && savedLighting && savedVolume && savedMinimum && savedMaximum && savedPWM && savedDefaultSpeed);
	lastSettingChange = millis();
}

//--------------------------------------------

void setup() {
	if (indicatorPowerPin != -1) {
		pinMode(indicatorPowerPin, OUTPUT);
		digitalWrite(indicatorPowerPin, HIGH);
	}
	
	indicator.begin();
	lightStrip.begin();
	restoreSettings();
	ledcAttach(pinDRV8871ForwardPWM, motorPWMFrequency, motorPWMResolution);
	ledcAttach(pinDRV8871ReversePWM, motorPWMFrequency, motorPWMResolution);
	updateMotorPWM();

	#ifdef XDEBUG
	flashIndicator(flashColor, 15, 150);
	setIndicator(startColor);
	#endif

	SerBegin(115200);
	SerPrintf("ElectroTrolley Startup\n");

	SerPrintf("Setup LEDs...\n");
	buildGammaTable();
	clearStrip();
	updateDirectionPixels(false, false);
	updateStrip();
	setupSoundColors();

	SerPrintf("Calibrate Magnet Sensor...\n");
	calibrateMagnetSensor();

	SerPrintf("Init SPIFFS...\n");
	initFS();

	SerPrintf("Setup Audio...\n");
	audioI2S = new AudioOutputI2SClock();
	audioI2S->SetBuffers(audioDMABufferCount, audioDMAFramesPerBuffer * sizeof(uint32_t));
	audioI2S->SetRate(fftSampleFrequency);
	audioI2S->SetPinout(pin98357_BCLK, pin98357_LRC, pin98357_DIN);

	mixer = new AudioOutputMixerWithStop(mixerSampleCount, audioI2S, audioI2S);

	audioGens[soundChannelSFX1] = new AudioGeneratorWAV();
	audioOuts[soundChannelSFX1] = mixer->NewInput();
	audioFiles[soundChannelSFX1] = new AudioFileSourceSPIFFS();

	audioGens[soundChannelSFX2] = new AudioGeneratorWAV();
	audioOuts[soundChannelSFX2] = mixer->NewInput();
	audioFiles[soundChannelSFX2] = new AudioFileSourceSPIFFS();

	audioGens[soundChannelMusic] = new AudioGeneratorMP3();
	auto musicOutput = mixer->NewInput();
	audioFFT = new AudioOutputFFT(musicOutput, musicOutput);
	audioOuts[soundChannelMusic] = audioFFT;
	audioFiles[soundChannelMusic] = new AudioFileSourceSPIFFS();

	applyVolume();
	SerPrintf("Init Bluetooth...\n");
	bluetoothReady = TrolleyBLE::begin(readControlState());
	setIndicator(bluetoothReady ? connectingColor : flashColor);
	SerPrintf("Init complete. BLE ready: %d\n", bluetoothReady);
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
	updateUSBMotorOutput();
	TrolleyBLE::poll(readControlState, applyControlCommand);
	setIndicator(bluetoothReady ? (TrolleyBLE::connected() ? readyColor : connectingColor) : flashColor);
	saveSettingsIfNeeded();

	// checkKeyboardInput();

	uint32_t now = millis();

	static uint32_t maxLEDTimeMS = 0;
	static uint32_t lastStripUpdate = 0;
	static uint32_t stripUpdateCount = 0;
	if ((now - lastStripUpdate) >= stripUpdatePeriodMS()) {
		lastStripUpdate = now;
		audioFFT->updatePlayback();
		updateUpperPixelAnimation();
		updateLowerPixelAnimation();
		updateDirectionPixels();
		updateStrip();
		stripUpdateCount++;
	}
	maxLEDTimeMS = max(maxLEDTimeMS, millis() - now);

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
	TrolleyBLE::publish(readControlState());

	static uint32_t maxAudioTimeMS = 0;
	uint32_t audioStartTime = millis();
	updateAudio();
	maxAudioTimeMS = max(maxAudioTimeMS, millis() - audioStartTime);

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

