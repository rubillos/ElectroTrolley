#include <Arduino.h>
#include <esp_timer.h>
#include <algorithm>
#include "AudioOutputI2SClock.h"

bool AudioOutputI2SClock::begin() {
    if (!AudioOutputI2S::begin()) return false;
    // The library initializes and enables the channel. Callbacks must be
    // installed while it is disabled, before any source PCM is submitted.
    if (i2s_channel_disable(_tx_handle) != ESP_OK) {
        AudioOutputI2S::stop();
        return false;
    }
    i2s_event_callbacks_t callbacks{};
    callbacks.on_sent = sent;
    if (i2s_channel_register_event_callback(_tx_handle, &callbacks, this) != ESP_OK) {
        AudioOutputI2S::stop();
        return false;
    }
    portENTER_CRITICAL(&clockMux);
    ++generation;
    completedFrames = 0;
    lastCompletedUS = micros();
    // AudioOutputI2S preloads its entire DMA ring with silence at begin().
    writtenFrames = uint32_t(_buffers * _bufferWords);
    clockRunning = true;
    portEXIT_CRITICAL(&clockMux);
    if (i2s_channel_enable(_tx_handle) != ESP_OK) {
        stop();
        return false;
    }
    return true;
}

bool AudioOutputI2SClock::stop() {
    portENTER_CRITICAL(&clockMux);
    clockRunning = false;
    ++generation;
    portEXIT_CRITICAL(&clockMux);
    return AudioOutputI2S::stop();
}

bool AudioOutputI2SClock::ConsumeSample(int16_t sample[2]) {
    if (!AudioOutputI2S::ConsumeSample(sample)) return false;
    // Only the Arduino loop writes/reads this counter; the ISR never uses it.
    ++writtenFrames;
    return true;
}

bool IRAM_ATTR AudioOutputI2SClock::sent(i2s_chan_handle_t, i2s_event_data_t* event, void* context) {
    auto& output = *static_cast<AudioOutputI2SClock*>(context);
    portENTER_CRITICAL_ISR(&output.clockMux);
    if (output.clockRunning) {
        output.completedFrames += event->size / sizeof(uint32_t);
        // Arduino's micros() is flash-resident when CONFIG_ARDUINO_ISR_IRAM
        // is disabled. This callback must remain callable with cache off.
        output.lastCompletedUS = uint32_t(esp_timer_get_time());
    }
    portEXIT_CRITICAL_ISR(&output.clockMux);
    return false;
}

AudioFramePosition AudioOutputI2SClock::nextAudioFrame() const {
    return {generation, writtenFrames, clockRunning};
}

AudioFramePosition AudioOutputI2SClock::playingAudioFrame() const {
    portENTER_CRITICAL(&clockMux);
    const uint32_t completed = completedFrames;
    const uint32_t elapsed = micros() - lastCompletedUS;
    const bool running = clockRunning;
    portEXIT_CRITICAL(&clockMux);
    // DMA events arrive every ~52 ms. Interpolate inside the current buffer
    // so a 30 Hz LED update is not quantized to those completion boundaries.
    const uint32_t withinBuffer = std::min(uint32_t(_bufferWords),
        uint32_t(uint64_t(elapsed) * hertz / 1000000));
    const uint32_t frame = completed + withinBuffer;
    const uint32_t bounded = int32_t(frame - writtenFrames) > 0 ? writtenFrames : frame;
    return {generation, bounded, running};
}
