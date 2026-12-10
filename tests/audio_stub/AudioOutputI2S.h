#pragma once
#include "AudioOutput.h"

struct MockI2S;
using i2s_chan_handle_t = MockI2S*;
struct i2s_event_data_t { size_t size; };
struct i2s_event_callbacks_t {
    bool (*on_sent)(i2s_chan_handle_t, i2s_event_data_t*, void*) = nullptr;
};
struct MockI2S {
    i2s_event_callbacks_t callbacks;
    void* context = nullptr;
    bool enabled = false;
    bool accept = true;
    size_t availableFrames = SIZE_MAX;
};
constexpr int ESP_OK = 0;
inline bool failAudioRegistration = false;
inline bool failAudioEnable = false;
inline int i2s_channel_disable(MockI2S* device) { device->enabled = false; return ESP_OK; }
inline int i2s_channel_enable(MockI2S* device) {
    device->enabled = !failAudioEnable;
    return failAudioEnable ? -1 : ESP_OK;
}
inline int i2s_channel_register_event_callback(MockI2S* device, const i2s_event_callbacks_t* callbacks, void* context) {
    if (failAudioRegistration) return -1;
    device->callbacks = *callbacks;
    device->context = context;
    return ESP_OK;
}

// Only the hardware driver is doubled. The tested playback clock is the real
// AudioOutputI2SClock.cpp; FFT, arduinoFFT and the mixer also compile unchanged.
class AudioOutputI2S : public AudioOutput {
public:
    AudioOutputI2S() { hertz = 44100; channels = 2; SetGain(1); }
    ~AudioOutputI2S() override { if (i2sOn) AudioOutputI2S::stop(); }
    bool SetBuffers(int count, int bytes) {
        if (i2sOn || count < 3 || bytes % 4 != 0) return false;
        _buffers = count; _bufferWords = bytes / 4; return true;
    }
    bool begin() override {
        _tx_handle = new MockI2S;
        _tx_handle->enabled = true;
        i2sOn = true;
        return true;
    }
    bool stop() override {
        if (!i2sOn) return false;
        delete _tx_handle; _tx_handle = nullptr; i2sOn = false;
        return true;
    }
    bool ConsumeSample(int16_t[2]) override {
        if (!i2sOn || !_tx_handle->enabled || !_tx_handle->accept || _tx_handle->availableFrames == 0) return false;
        if (_tx_handle->availableFrames != SIZE_MAX) --_tx_handle->availableFrames;
        return true;
    }
protected:
    bool i2sOn = false;
    size_t _buffers = 5, _bufferWords = 576;
    MockI2S* _tx_handle = nullptr;
};
