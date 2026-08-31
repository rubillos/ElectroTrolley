#pragma once

#include "AudioOutputMixer.h"

class AudioOutputMixerWithStop;

class AudioOutputMixerStubWithStop : public AudioOutputMixerStub {
public:
    AudioOutputMixerStubWithStop(AudioOutputMixerWithStop *sink, int id);
    virtual bool begin() override;
    virtual bool stop() override;
    friend class AudioOutputMixerWithStop;
protected:
    AudioOutputMixerWithStop *parent;
};

class AudioOutputMixerWithStop : public AudioOutputMixer {
public:
    AudioOutputMixerWithStop(int samples, AudioOutput *sink);
	bool begin(int id);
    bool stop(int id);

    AudioOutputMixerStubWithStop *NewInput();
    friend class AudioOutputMixerStubWithStop;

protected:
    bool anyStubsRunning();
};
