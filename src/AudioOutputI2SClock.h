#pragma once

#include "AudioOutputI2S.h"
#include "AudioOutputTiming.h"

// Observe DMA completion without doing analysis, allocation or LED work in ISR.
class AudioOutputI2SClock : public AudioOutputI2S, public AudioOutputTiming {
public:
    bool begin() override;
    bool stop() override;
    bool ConsumeSample(int16_t sample[2]) override;
    AudioFramePosition nextAudioFrame() const override;
    AudioFramePosition playingAudioFrame() const override;

private:
    static bool IRAM_ATTR sent(i2s_chan_handle_t, i2s_event_data_t* event, void* context);
    mutable portMUX_TYPE clockMux = portMUX_INITIALIZER_UNLOCKED;
    uint32_t generation = 0;
    uint32_t completedFrames = 0;
    uint32_t lastCompletedUS = 0;
    uint32_t writtenFrames = 0;
    bool clockRunning = false;
};
