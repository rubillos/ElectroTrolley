#include <Arduino.h>

#include "HomeSpan.h" 
#include "Wire.h"

#include <WiFi.h>

#include "AudioFileSourcePROGMEM.h"
#include "AudioGeneratorWAV.h"
#include "AudioOutputI2S.h"

#include "bell_1.h"
#include "bell_2.h"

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
//   - Trolley starts moving forward after a random delay of 5-10 seconds after stopping.
//   - Start direction is random (forward or reverse).
//   - Trolley circles the track a random number of loops (1-3) before stopping at the house.
//
//--------------------------------------------

constexpr const char* versionString = "v0.1";

constexpr const char* accessoryName = "Trolley";

constexpr const char* displayName = "ElectroTrolley";
constexpr const char* modelName = "ElectroTrolley-ESP32";

//--------------------------------------------

bool soundOn = true;
bool autoMode = false;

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
constexpr uint8_t forwardPixelIndex = bottomStripStartIndex + bottomStripPixelCount;
constexpr uint8_t reversePixelIndex = forwardPixelIndex + 1;

constexpr uint8_t pixelStripCount = reversePixelIndex + 1;

constexpr uint8_t pinHallSensor = A3;

constexpr uint8_t pin98357_LRC = A2;
constexpr uint8_t pin98357_BCLK = A1;
constexpr uint8_t pin98357_DIN = A0;

//--------------------------------------------

constexpr float homeKitFullScale = 100.0;

//--------------------------------------------

constexpr uint32_t indicatorTimeoutMS = 30 * 1000;

//--------------------------------------------

constexpr uint16_t motorUpdateRate = 30;
constexpr uint32_t motorUpdatePeriodMS = 1000 / motorUpdateRate;
constexpr float motorAccelerationTime = 2.0; // Time in seconds to go from 0 to full speed
constexpr float motorAcceleration = homeKitFullScale / (motorAccelerationTime * motorUpdateRate); // Speed change per loop iteration

LedPin motorForward(pinDRV8871ForwardPWM, 0, 1000);
LedPin motorReverse(pinDRV8871ReversePWM, 0, 1000);

float motorFullScale = homeKitFullScale * 0.5;
float currentSpeed = 0.0;
float targetSpeed = 0.0;

//--------------------------------------------

class AudioGeneratorWAVRepeat : public AudioGeneratorWAV {
	public:
		virtual bool stop() override;
		virtual bool begin(AudioFileSource *source, AudioOutput *output) override;
};

bool AudioGeneratorWAVRepeat::stop() {
	if (running) {
		running = false;
		output->stop();
		file->seek(0, SEEK_SET);
	}

	return true;
}

bool AudioGeneratorWAVRepeat::begin(AudioFileSource *source, AudioOutput *output) {
	stop();
	return AudioGeneratorWAV::begin(source, output);
}

//--------------------------------------------

AudioOutputI2S *audioOut = NULL;
AudioGeneratorWAVRepeat *wav = NULL;
AudioFileSourcePROGMEM *soundBell1 = NULL;
AudioFileSourcePROGMEM *soundBell2 = NULL;

//--------------------------------------------

bool wifiConnected = false;

#if defined(XDEBUG)
// #define SerPrintf(...) Serial.printf(__VA_ARGS__)
#define SerPrintf(...) Serial.printf("%d: ", millis()); Serial.printf(__VA_ARGS__)
#define SerBegin(...) Serial.begin(__VA_ARGS__)
#else
#define SerPrintf(...)
#define SerBegin(...)
#endif

//--------------------------------------------

uint64_t millis64() {
	volatile static uint32_t low32 = 0, high32 = 0;
	uint32_t new_low32 = millis();

	if (new_low32 < low32)
		high32++;

	low32 = new_low32;

	return (uint64_t) high32 << 32 | low32;
}

//--------------------------------------------

constexpr uint16_t stripUpdateRate = 30;
constexpr uint32_t stripUpdatePeriodMS = 1000 / stripUpdateRate;

typedef struct {
	union {
		struct {
			uint8_t r;
			uint8_t g;
			uint8_t b;
			uint8_t w;
		};
		uint8_t col[4];
	};
} TrolleyPixel;

constexpr uint8_t numPixelChannels = sizeof(TrolleyPixel) / sizeof(uint8_t);

TrolleyPixel RGBPixel(uint8_t r, uint8_t g, uint8_t b, uint8_t w=0) {
	TrolleyPixel pixel;

	pixel.r = r;
	pixel.g = g;
	pixel.b = b;
	pixel.w = w;
	
	return pixel;
}

TrolleyPixel colorBlack = RGBPixel(0, 0, 0);
TrolleyPixel colorInterior = RGBPixel(0, 0, 0, 255);

TrolleyPixel colorForward = RGBPixel(0, 0, 0, 255);
TrolleyPixel colorStopped = RGBPixel(255, 0, 0);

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

void updateStrip() {
	for (auto i=0; i<pixelStripCount; i++) {
		lightStripPixels[i] = lightStrip.RGB(gammaTable[trolleyPixels[i].r], gammaTable[trolleyPixels[i].g], gammaTable[trolleyPixels[i].b], gammaTable[trolleyPixels[i].w]);
	}
	lightStrip.set(lightStripPixels, pixelStripCount);
}

void clearStrip() {
	for (auto i=0; i<pixelStripCount; i++) {
		trolleyPixels[i] = colorBlack;
	}
}

void setDirectionPixels(bool forward, bool reverse) {
	trolleyPixels[forwardPixelIndex] = forward ? colorForward : colorStopped;
	trolleyPixels[reversePixelIndex] = reverse ? colorForward : colorStopped;
}

void setPixelRange(TrolleyPixel color, uint8_t startIndex, uint8_t count = 1) {
	for (auto i=startIndex; i<startIndex+count; i++) {
		trolleyPixels[i] = color;
	}
}

void setUpperPixels(TrolleyPixel color, uint8_t startIndex = 0, uint8_t count = topStripPixelCount) {
	setPixelRange(color, topStripStartIndex + startIndex, count);
}

void setLowerPixels(TrolleyPixel color, uint8_t startIndex = 0, uint8_t count = bottomStripPixelCount) {
	setPixelRange(color, bottomStripStartIndex + bottomStripPixelCount - startIndex - count, count);
}

void clearRange(uint8_t startIndex, uint8_t count) {
	setPixelRange(colorBlack, startIndex, count);
}

void clearUpperPixels() {
	clearRange(topStripStartIndex, topStripPixelCount);
}

void clearLowerPixels() {
	clearRange(bottomStripStartIndex, bottomStripPixelCount);
}

float randomInRange(float min, float max) {
	return min + (max - min) * ((float)random(0, 10000) / 10000.0f);
}

TrolleyPixel mixColors(TrolleyPixel color1, TrolleyPixel color2, float fraction) {
	TrolleyPixel mixedColor;
	uint8_t mul2 = (uint8_t)(fraction * 255.0f);
	uint8_t mul1 = 255 - mul2;

	for (auto i=0; i<numPixelChannels; i++) {
		mixedColor.col[i] = (uint8_t)((color1.col[i] * mul1 + color2.col[i] * mul2) / 255);
	}

	return mixedColor;
}

void setPixel(TrolleyPixel color, int16_t index, int16_t minIndex, int16_t maxIndex) {
	if (index >= minIndex && index < maxIndex) {
		trolleyPixels[index] = color;
	}
}

void setPixelWithOpacity(TrolleyPixel color, int16_t index, float opacity, int16_t minIndex, int16_t maxIndex) {
	if (index >= minIndex && index < maxIndex) {
		if (opacity == 1.0f) {
			trolleyPixels[index] = color;
		}
		else if (opacity > 0.0f) {
			trolleyPixels[index] = mixColors(trolleyPixels[index], color, opacity);
		}
	}
}

void setPixel(TrolleyPixel color, float center, float width, int16_t minIndex, int16_t maxIndex) {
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

void setUpperPixel(TrolleyPixel color, float center, float width) {
	setPixel(color, topStripStartIndex + center, width, topStripStartIndex, topStripStartIndex + topStripPixelCount);
}

void setLowerPixel(TrolleyPixel color, float center, float width) {
	setPixel(color, bottomStripStartIndex + bottomStripPixelCount - center, width, bottomStripStartIndex, bottomStripStartIndex + bottomStripPixelCount);
}

typedef struct {
	float position;
	float initialPosition;
	float targetPosition;
	float speed;
	bool moving;
} PassengerRec;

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
		passengers[i].speed = randomInRange(0.07f, 0.12f) * (passengers[i].targetPosition > passengers[i].initialPosition ? 1.0f : -1.0f);
		passengers[i].moving = true;
	}

	// SerPrintf("Initialized passengers:\n");
	// for (auto i=0; i<passengerCount; i++) {
	// 	SerPrintf("Passenger %d: position=%.2f, targetPosition=%.2f, speed=%.2f\n", i, passengers[i].position, passengers[i].targetPosition, passengers[i].speed);
	// }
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

			setLowerPixel(colorBlack, passengers[i].position, width);
		}
	}
}

void updateLowerPixelAnimation() {
	setLowerPixels(colorInterior);
	movePassengers();
	drawPassengers();
}

constexpr float upperPixelSpeedFactor = 0.5f;
constexpr uint16_t upperPixelCount = 2;

void updateUpperPixelAnimation() {
	static TrolleyPixel upperPixelColor = RGBPixel(0, 255, 255);
	static TrolleyPixel upperDotColor = RGBPixel(255, 0, 0);
	static float pixelIndex = 0;

	setUpperPixels(upperPixelColor);

	if (currentSpeed != 0) {
		pixelIndex += currentSpeed / 100.0f * upperPixelSpeedFactor;
		if (pixelIndex >= topStripPixelCount / upperPixelCount) {
			pixelIndex -= topStripPixelCount / upperPixelCount;
		}
		else if (pixelIndex < 0) {
			pixelIndex += topStripPixelCount / upperPixelCount;
		}

		float width = 3.0f * abs(currentSpeed) / 100.0f;

		for (auto i=-1; i<=upperPixelCount; i++) {
			setUpperPixel(upperDotColor, pixelIndex + i * topStripPixelCount / upperPixelCount, width);
		}
	}
}

//--------------------------------------------

void updateMotorPWM() {
	if (currentSpeed > 0) {
		motorForward.set(currentSpeed / 100.0f * motorFullScale);
		motorReverse.set(0);
	}
	else if (currentSpeed < 0) {
		motorForward.set(0);
		motorReverse.set(-currentSpeed / 100.0f * motorFullScale);
	}
	else {
		motorForward.set(0);
		motorReverse.set(0);
	}
	setDirectionPixels(currentSpeed > 0, currentSpeed < 0);
}

void updateMotorSpeed() {
	static uint64_t lastMotorUpdate = 0;
	uint64_t now = millis64();

	if (now > lastMotorUpdate + motorUpdatePeriodMS) {
		lastMotorUpdate = now;
		float lastSpeed = currentSpeed;

		if (currentSpeed < targetSpeed) {
			currentSpeed = min(currentSpeed + motorAcceleration, targetSpeed);
		}
		else if (currentSpeed > targetSpeed) {
			currentSpeed = max(currentSpeed - motorAcceleration, targetSpeed);
		}
		updateMotorPWM();

		if (lastSpeed != 0 && currentSpeed == 0) {
			SerPrintf("Motor stopped.\n");
			initializePassengers();
		}
		else if (lastSpeed == 0 && currentSpeed != 0) {
			SerPrintf("Motor started.\n");
		}
	}
}

void setMotorSpeed(float speed, bool immediate=false) {
	SerPrintf("Set Motor Speed: %.2f%s\n", speed, immediate ? " (immediate)" : "");

	if (speed > 100.0f) {
		speed = 100.0f;
	}
	else if (speed < -100.0f) {
		speed = -100.0f;
	}

	if (soundOn) {
		if ((speed != 0 && targetSpeed == 0) || (speed > 0 && targetSpeed < 0) || (speed < 0 && targetSpeed > 0)) {
			wav->begin(soundBell2, audioOut);
		}
		else if (speed == 0 && targetSpeed != 0) {
			wav->begin(soundBell1, audioOut);
		}
	}

	targetSpeed = speed;

	if (immediate) {
		currentSpeed = targetSpeed;
		updateMotorPWM();
	}
}

//--------------------------------------------

uint16_t magnetAverage = 1000;

bool isMagnetDetected() {
	static bool lastMagnetDetected = false;
	int16_t sensorValue = analogRead(pinHallSensor);
	bool magnetDetected = abs(sensorValue - magnetAverage) > 200;
	bool newMagnet = magnetDetected && !lastMagnetDetected;

	lastMagnetDetected = magnetDetected;

	// SerPrintf("Magnet Sensor: %d (%s)\n", sensorValue, magnetDetected ? "Detected" : "Not Detected");

	return newMagnet;
}

void calibrateMagnetSensor() {
	uint32_t sum = 0;
	const uint16_t sampleCount = 10;

	for (uint16_t i=0; i<sampleCount; i++) {
		sum += analogRead(pinHallSensor);
		delay(10);
	}

	magnetAverage = sum / sampleCount;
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

struct Switch_Auto : Service::Switch {
	SpanCharacteristic *on;

	Switch_Auto() : Service::Switch() {
		new Characteristic::Name("Auto Mode");
		on = new Characteristic::On(false);
	}

	bool update() {
		autoMode = (bool)on->getNewVal();
		SerPrintf("Auto Mode: %s\n", autoMode ? "On" : "Off");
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
		new Characteristic::Name("Sound");
		on = new Characteristic::On(true);
		volume = new Characteristic::Brightness(100, true);
		update();
	}

	bool update() {
		soundOn = (bool)on->getNewVal();
		float value = pow(10, volume->getNewVal<float>() / 100.0) / 10.0;
		SerPrintf("Sound: %s, Volume: %.2f\n", soundOn ? "On" : "Off", value);
		audioOut->SetGain(value);
		return true;
	}
};

//--------------------------------------------

struct Light_Control : Service::LightBulb {
	SpanCharacteristic *on;
	SpanCharacteristic *brightness;

	Light_Control() : Service::LightBulb() {
		new Characteristic::Name("Lighting");
		on = new Characteristic::On(true);
		brightness = new Characteristic::Brightness(50, true);
		update();
	}

	bool update() {
		uint16_t brightnessVal = on->getNewVal<bool>() * (brightness->getNewVal<float>() / 100.0f * 50);
		
		if (brightnessVal != ledBrightness) {
			SerPrintf("LED Brightness: %d\n", brightnessVal);
			setLEDBrightness(brightnessVal);
			updateStrip();
		}
		return true;
	}
};

//--------------------------------------------

struct Motor_MaxSpeed : Service::LightBulb {
	SpanCharacteristic *on;
	SpanCharacteristic *brightness;

	Motor_MaxSpeed() : Service::LightBulb() {
		new Characteristic::Name("Motor Max Speed");
		on = new Characteristic::On(true);
		brightness = new Characteristic::Brightness(50, true);
		update();
	}

	bool update() {
		motorFullScale = brightness->getNewVal<float>();
		SerPrintf("Motor Max Speed: %.2f\n", motorFullScale);
		updateMotorPWM();
		return true;
	}
	void loop() {
		if (!on->getVal<bool>()) {
			on->setVal(false);
		}
	}
};

//--------------------------------------------

struct Motor_Control : Service::Fan {
	SpanCharacteristic *active;
	SpanCharacteristic *speed;
	SpanCharacteristic *direction;

	Motor_Control() : Service::Fan() {
		new Characteristic::Name("Motor");
		active = new Characteristic::Active(false);
		speed = new Characteristic::RotationSpeed(100, true);
		direction = new Characteristic::RotationDirection(true);
	}

	bool update() {
		switchAuto->off();
		setMotorSpeed(active->getNewVal() * (direction->getNewVal() == 1 ? 1.0f : -1.0f) * (float)speed->getNewVal());
		return true;
	}
};

//--------------------------------------------

void createDevices() {
	SPAN_ACCESSORY();   // create Bridge

	SPAN_ACCESSORY(accessoryName);
		switchAuto = new Switch_Auto();
		new Motor_Control();
		new Sound_Control();
		new Light_Control();
		new Motor_MaxSpeed();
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
	flashIndicator(flashColor, 20, 200);
	setIndicator(startColor);
	#endif

	SerBegin(115200);
	SerPrintf("ElectroTrolley Startup\n");

	SerPrintf("Setup LEDs.\n");
	buildGammaTable();
	clearStrip();
	updateStrip();

	calibrateMagnetSensor();

	SerPrintf("Setup Audio.\n");
	audioOut = new AudioOutputI2S();
	audioOut->SetPinout(pin98357_BCLK, pin98357_LRC, pin98357_DIN);

	wav = new AudioGeneratorWAVRepeat();

	soundBell1 = new AudioFileSourcePROGMEM(bell_1_wav, sizeof(bell_1_wav));
	soundBell2 = new AudioFileSourcePROGMEM(bell_2_wav, sizeof(bell_2_wav));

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

void loop() {
	homeSpan.poll();

	uint64_t now = millis64();

	static uint64_t lastStripUpdate = 0;
	if (now > lastStripUpdate + stripUpdatePeriodMS) {
		lastStripUpdate = now;
		updateUpperPixelAnimation();
		updateLowerPixelAnimation();
		updateStrip();
	}

	static uint64_t lastMotorUpdate = 0;
	static int8_t motorState = 3;
	if (autoMode && !passengersMoving() && now > lastMotorUpdate + 8000) {
		lastMotorUpdate = now;
		motorState = (motorState + 1) % 4;
		SerPrintf("Motor State: %d\n", motorState);
		switch (motorState) {
			case 0:
			case 2:
				setMotorSpeed(0);
				break;
			case 1:
				setMotorSpeed(100);
				break;
			case 3:
				setMotorSpeed(-100);
				break;
		}
	}

	updateMotorSpeed();

	if (wav->isRunning()) {
		if (!wav->loop()) {
			SerPrintf("WAV finished.\n");
			wav->stop();
		}
	}

	static uint64_t lastSensorCheck = 0;
	if (now > lastSensorCheck + 500) {
		lastSensorCheck = now;
		if (isMagnetDetected()) {
			SerPrintf("Magnet detected!\n");
		}
	}
}

