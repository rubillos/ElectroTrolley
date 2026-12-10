#include "TrolleyProtocol.h"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using namespace TrolleyProtocol;
using std::min;

struct PreferencesDouble {
    std::map<std::string, uint8_t> values;
    bool failWrites = false;
    bool begin(const char*, bool) { return true; }
    uint8_t getUChar(const char* key, uint8_t fallback) {
        return values.count(key) ? values[key] : fallback;
    }
    size_t putUChar(const char* key, uint8_t value) {
        if (failWrites) return 0;
        values[key] = value;
        return 1;
    }
} controlPreferences;

bool preferencesReady = false, settingsDirty = false, autoMode = false;
uint32_t lastSettingChange = 0, clockMS = 0;
uint8_t lightingPercent = 50, volumePercent = 100, motorPWMIndex = 2, defaultSpeedPercent = 5;
uint16_t motorPWMFrequency = 500;
float minMotorSpeed = 30, maxMotorSpeed = 75, targetSpeed = 0, currentSpeed = 0;
ThemeType lightingTheme = Theme_Basic;
constexpr uint8_t pinDRV8871ForwardPWM = 1, pinDRV8871ReversePWM = 2, motorPWMResolution = 10;
constexpr uint16_t motorPWMFullScale = 1023;
uint16_t duties[3]{};
std::vector<uint32_t> frequencies;
bool failPWM = false;
bool usbConnected = false, usbSuspended = false, usbMotorInhibited = false;

bool tud_connected() { return usbConnected; }
bool tud_suspended() { return usbSuspended; }

uint32_t millis() { return clockMS; }
void ledcWrite(uint8_t pin, uint16_t duty) { duties[pin] = duty; }
uint32_t ledcChangeFrequency(uint8_t pin, uint32_t frequency, uint8_t resolution) {
    assert(duties[1] == 0 && duties[2] == 0 && resolution == 10);
    frequencies.push_back(frequency);
    return failPWM && pin == 1 && frequency == 5000 ? 0 : frequency;
}
void setTheme(ThemeType theme) { lightingTheme = theme; }
void startAutoMode() {}
void applyLighting() {}
void applyVolume() {}
void setMotorSpeed(float speed);

#include "MotorSettingsFirmware.inc"

void setMotorSpeed(float speed) { targetSpeed = controlSpeedToMotorSpeed(speed); }

Status apply(Setting setting, uint8_t value) {
    const uint8_t packet[]{version, 0, uint8_t(setting), value};
    Command command;
    const auto status = decode(packet, sizeof(packet), command);
    return status == Status::OK ? applyControlCommand(command) : status;
}

int main() {
    restoreSettings();
    assert(minMotorSpeed == 30 && maxMotorSpeed == 75 && motorPWMFrequency == 500);
    assert(defaultSpeedPercent == 5);
    autoMode = true;
    setMotorSpeed(50);
    currentSpeed = targetSpeed;
    assert(apply(Setting::MinMotorSpeed, 40) == Status::OK);
    assert(targetSpeed == 57.5f && readControlState().speed == 50 && autoMode);
    assert(apply(Setting::MaxMotorSpeed, 80) == Status::OK);
    assert(targetSpeed == 60 && readControlState().speed == 50 && autoMode);
    assert(currentSpeed == 52.5f); // The new target takes effect immediately; motion retains its ramp.
    assert(apply(Setting::DefaultSpeed, 37) == Status::OK);
    assert(readControlState().motor.defaultSpeed == 37 && targetSpeed == 60 && currentSpeed == 52.5f && autoMode);
    const auto before = readControlState().motor.bytes();
    assert(apply(Setting::MinMotorSpeed, 80) == Status::Range);
    assert(apply(Setting::MaxMotorSpeed, 40) == Status::Range);
    assert(apply(Setting::MaxMotorSpeed, 101) == Status::Range);
    assert(apply(Setting::MotorPWM, 6) == Status::Range);
    assert(apply(Setting::DefaultSpeed, 4) == Status::Range);
    assert(apply(Setting::DefaultSpeed, 51) == Status::Range);
    assert(readControlState().motor.bytes() == before);

    for (uint8_t index = 0; index < motorPWMFrequencies.size(); ++index) {
        assert(apply(Setting::MotorPWM, index) == Status::OK);
        assert(motorPWMIndex == index && motorPWMFrequency == motorPWMFrequencies[index]);
        assert(duties[1] == lroundf(currentSpeed / 100 * motorPWMFullScale) && duties[2] == 0);
        assert(readControlState().speed == 50 && autoMode);
    }
    assert(apply(Setting::MotorPWM, 2) == Status::OK);
    failPWM = true;
    assert(apply(Setting::MotorPWM, 5) == Status::MotorPWMFailed);
    assert(motorPWMIndex == 2 && motorPWMFrequency == 500);
    assert(frequencies[frequencies.size() - 1] == 500 && frequencies[frequencies.size() - 2] == 500);
    assert(duties[1] != 0 && duties[2] == 0);
    failPWM = false;
    currentSpeed = -52.5f;
    assert(apply(Setting::MotorPWM, 5) == Status::OK);
    assert(duties[1] == 0 && duties[2] != 0);

    clockMS = 999;
    saveSettingsIfNeeded();
    assert(settingsDirty && controlPreferences.values.empty());
    clockMS = 1000;
    saveSettingsIfNeeded();
    assert(!settingsDirty);
    assert(controlPreferences.values.at("motorMin") == 40 && controlPreferences.values.at("motorMax") == 80);
    assert(controlPreferences.values.at("motorPWM") == 5);
    assert(controlPreferences.values.at("defaultSpeed") == 37);
    defaultSpeedPercent = 5;
    minMotorSpeed = 30; maxMotorSpeed = 75; motorPWMIndex = 2; motorPWMFrequency = 500;
    restoreSettings();
    assert(minMotorSpeed == 40 && maxMotorSpeed == 80 && motorPWMFrequency == 5000);
    assert(defaultSpeedPercent == 37);

    setMotorSpeed(0);
    assert(apply(Setting::MinMotorSpeed, 0) == Status::OK && targetSpeed == 0);
    controlPreferences.failWrites = true;
    clockMS += 1000;
    saveSettingsIfNeeded();
    assert(settingsDirty);
    controlPreferences.failWrites = false;
    clockMS += 1000;
    saveSettingsIfNeeded();
    assert(!settingsDirty && controlPreferences.values.at("motorMin") == 0);

    // Corrupt or partially saved limits never restore an invalid motor range.
    controlPreferences.values["motorMin"] = 90;
    controlPreferences.values["motorMax"] = 20;
    controlPreferences.values["motorPWM"] = 255;
    controlPreferences.values["defaultSpeed"] = 51;
    minMotorSpeed = 30; maxMotorSpeed = 75;
    restoreSettings();
    assert(minMotorSpeed == 30 && maxMotorSpeed == 75 && motorPWMFrequency == 500);
    assert(defaultSpeedPercent == 5);

    // Only the physical motor output is inhibited. Virtual motion and Auto continue.
    currentSpeed = 45;
    targetSpeed = 60;
    autoMode = true;
    updateMotorPWM();
    assert(duties[1] != 0 && duties[2] == 0);
    const auto movingState = readControlState().bytes();
    usbConnected = true;
    updateUSBMotorOutput();
    assert(usbMotorInhibited && duties[1] == 0 && duties[2] == 0);
    assert(currentSpeed == 45 && targetSpeed == 60 && autoMode);
    assert(readControlState().bytes() == movingState);

    currentSpeed = -40;
    updateMotorPWM();
    assert(duties[1] == 0 && duties[2] == 0);
    assert(apply(Setting::Speed, uint8_t(int8_t(-50))) == Status::OK);
    assert(targetSpeed == -52.5f && currentSpeed == -40 && !autoMode);
    assert(apply(Setting::Auto, 1) == Status::OK && autoMode);
    for (uint8_t index = 0; index < motorPWMFrequencies.size(); ++index) {
        assert(apply(Setting::MotorPWM, index) == Status::OK);
        assert(duties[1] == 0 && duties[2] == 0);
        assert(targetSpeed == -52.5f && currentSpeed == -40 && autoMode);
    }
    assert(apply(Setting::Lighting, 20) == Status::OK && lightingPercent == 20);
    assert(apply(Setting::Volume, 30) == Status::OK && volumePercent == 30);

    // Removing USB restores the current duty even when the ramp has not changed.
    usbConnected = false;
    updateUSBMotorOutput();
    assert(!usbMotorInhibited && duties[1] == 0 && duties[2] == lroundf(0.4f * motorPWMFullScale));
    assert(targetSpeed == -52.5f && currentSpeed == -40 && autoMode);

    // Every PWM write checks USB afresh, including before the loop notices a connection.
    currentSpeed = 50;
    usbConnected = true;
    updateMotorPWM();
    assert(!usbMotorInhibited && duties[1] == 0 && duties[2] == 0);
    updateUSBMotorOutput();
    assert(usbMotorInhibited);

    // A suspended bus is inactive; resuming inhibits power again without changing state.
    usbSuspended = true;
    updateUSBMotorOutput();
    assert(!usbMotorInhibited && duties[1] != 0 && duties[2] == 0);
    usbSuspended = false;
    updateUSBMotorOutput();
    assert(usbMotorInhibited && duties[1] == 0 && duties[2] == 0);
    assert(currentSpeed == 50 && targetSpeed == -52.5f && autoMode);
    std::cout << "Firmware motor checks passed (USB output-only interlock, live settings, rollback, NVS debounce, restore, and write retries).\n";
}
