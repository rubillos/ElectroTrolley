#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <vector>

namespace TrolleyProtocol {

inline constexpr uint8_t version = 1;
inline constexpr char serviceUUID[] = "d7b10000-6e89-4b4a-a2c4-3f9049e62410";
inline constexpr char commandUUID[] = "d7b10001-6e89-4b4a-a2c4-3f9049e62410";
inline constexpr char resultUUID[] = "d7b10002-6e89-4b4a-a2c4-3f9049e62410";
inline constexpr char stateUUID[] = "d7b10003-6e89-4b4a-a2c4-3f9049e62410";
inline constexpr char catalogUUID[] = "d7b10004-6e89-4b4a-a2c4-3f9049e62410";
inline constexpr char motorSettingsUUID[] = "d7b10005-6e89-4b4a-a2c4-3f9049e62410";
inline constexpr std::array<uint16_t, 6> motorPWMFrequencies{50, 100, 500, 1000, 2500, 5000};

enum ThemeType : uint8_t {
    Theme_Basic = 1, Theme_Festive, Theme_Holidays, Theme_Party,
    Theme_Spooky, Theme_Storm, Theme_Space, Theme_Emergency, Theme_WinterBells,
    Theme_SugarPlum, Theme_NorthernLights
};

struct Theme { ThemeType id; const char* name; };
// Display order is alphabetical; wire IDs remain stable.
inline constexpr Theme themes[] = {
    {Theme_Basic, "Basic"}, {Theme_Emergency, "Emergency"},
    {Theme_Festive, "Festive"}, {Theme_Holidays, "Holidays"},
    {Theme_NorthernLights, "Northern Lights"}, {Theme_Party, "Party"},
    {Theme_Space, "Space"}, {Theme_Spooky, "Spooky"},
    {Theme_Storm, "Storm"}, {Theme_SugarPlum, "Sugar Plum"},
    {Theme_WinterBells, "Winter Bells"}
};

inline bool validTheme(uint8_t id) {
    for (const auto& theme : themes) if (theme.id == id) return true;
    return false;
}

enum class Setting : uint8_t { Theme = 1, Auto, Speed, Lighting, Volume, MinMotorSpeed, MaxMotorSpeed, MotorPWM, DefaultSpeed };
enum class Status : uint8_t {
    OK = 0, Version, UnknownCommand, Length, Range, UnavailableTheme, Busy, MotorPWMFailed
};

struct Command {
    uint8_t sequence = 0;
    Setting setting = Setting::Theme;
    uint8_t value = 0;
    int signedValue() const { return value <= 127 ? int(value) : int(value) - 256; }
};

inline Status decode(const uint8_t* bytes, size_t count, Command& command) {
    if (count < 3) return Status::Length;
    command.sequence = bytes[1];
    command.setting = static_cast<Setting>(bytes[2]);
    if (bytes[0] != version) return Status::Version;
    if (count != 4) return Status::Length;
    command.value = bytes[3];
    switch (command.setting) {
        case Setting::Theme:
            return validTheme(command.value) ? Status::OK : Status::UnavailableTheme;
        case Setting::Auto:
            return command.value <= 1 ? Status::OK : Status::Range;
        case Setting::Speed:
            return command.signedValue() >= -100 && command.signedValue() <= 100 ? Status::OK : Status::Range;
        case Setting::Lighting:
        case Setting::Volume:
            return command.value <= 100 ? Status::OK : Status::Range;
        case Setting::MinMotorSpeed:
            return command.value < 100 ? Status::OK : Status::Range;
        case Setting::MaxMotorSpeed:
            return command.value > 0 && command.value <= 100 ? Status::OK : Status::Range;
        case Setting::MotorPWM:
            return command.value < motorPWMFrequencies.size() ? Status::OK : Status::Range;
        case Setting::DefaultSpeed:
            return command.value >= 5 && command.value <= 50 ? Status::OK : Status::Range;
        default:
            return Status::UnknownCommand;
    }
}

struct MotorSettings {
    uint8_t minimum = 30;
    uint8_t maximum = 75;
    uint8_t pwmIndex = 2;
    uint8_t defaultSpeed = 5;

    bool valid() const {
        return minimum < maximum && maximum <= 100 && pwmIndex < motorPWMFrequencies.size()
            && defaultSpeed >= 5 && defaultSpeed <= 50;
    }
    Status validate(const Command& command) const {
        if (command.setting == Setting::MinMotorSpeed && command.value >= maximum) return Status::Range;
        if (command.setting == Setting::MaxMotorSpeed && command.value <= minimum) return Status::Range;
        return Status::OK;
    }
    float motorSpeed(float speed) const {
        if (speed == 0) return 0;
        return (minimum + std::abs(speed) / 100.0f * (maximum - minimum)) * (speed < 0 ? -1 : 1);
    }
    float controlSpeed(float speed) const {
        if (speed == 0) return 0;
        return (std::abs(speed) - minimum) / (maximum - minimum) * 100.0f * (speed < 0 ? -1 : 1);
    }
    std::array<uint8_t, 5> bytes() const { return {version, minimum, maximum, pwmIndex, defaultSpeed}; }
};

struct State {
    ThemeType theme = Theme_Basic;
    bool automatic = false;
    int8_t speed = 0;
    uint8_t lighting = 50;
    uint8_t volume = 100;
    MotorSettings motor;

    std::array<uint8_t, 6> bytes() const {
        return {version, uint8_t(theme), uint8_t(automatic), uint8_t(speed), lighting, volume};
    }
};

inline std::vector<uint8_t> catalog() {
    std::vector<uint8_t> bytes{version, uint8_t(sizeof(themes) / sizeof(themes[0]))};
    for (const auto& theme : themes) {
        bytes.push_back(theme.id);
        const char* name = theme.name;
        do { bytes.push_back(*name); } while (*name++);
    }
    return bytes;
}

} // namespace TrolleyProtocol
