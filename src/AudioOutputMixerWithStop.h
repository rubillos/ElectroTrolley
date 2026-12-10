#pragma once

#include "AudioOutputMixer.h"
#include "AudioOutputTiming.h"

class AudioOutputMixerWithStop;

class AudioOutputMixerStubWithStop : public AudioOutputMixerStub, public AudioOutputTiming {
public:
    AudioOutputMixerStubWithStop(AudioOutputMixerWithStop *sink, int id);
    virtual bool begin() override;
    virtual bool stop() override;
    AudioFramePosition nextAudioFrame() const override;
    AudioFramePosition playingAudioFrame() const override;
    friend class AudioOutputMixerWithStop;
protected:
    AudioOutputMixerWithStop *parent;
};

class AudioOutputMixerWithStop : public AudioOutputMixer {
public:
    AudioOutputMixerWithStop(int samples, AudioOutput *sink, AudioOutputTiming *timing);
    bool beginInput(int id);
    bool stopInput(int id);
    bool loop() override;
    void setDrainOnStop(bool enable) { drainOnStop = enable; }

    AudioOutputMixerStubWithStop *NewInput();
    friend class AudioOutputMixerStubWithStop;

protected:
    bool anyStubsRunning();
    AudioFramePosition nextAudioFrame(int id) const;
    AudioOutputTiming *timing;
    bool drainOnStop = false, draining = false;
    int drainInput = -1;
    AudioFramePosition drainEnd;
};
