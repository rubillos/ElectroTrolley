#pragma once

#include <cstdint>

// Frame positions in the shared output stream, including I2S's initial silence.
// generation changes when the output stops/restarts. Frame arithmetic wraps
// after several days; comparisons are valid within half the counter range.
struct AudioFramePosition {
    uint32_t generation = 0;
    uint32_t frame = 0;
    bool running = false;
};

class AudioOutputTiming {
public:
    virtual ~AudioOutputTiming() = default;
    virtual AudioFramePosition nextAudioFrame() const = 0;
    virtual AudioFramePosition playingAudioFrame() const = 0;
};
