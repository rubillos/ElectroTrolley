#include "AudioOutputMixerWithStop.h"

AudioOutputMixerStubWithStop::AudioOutputMixerStubWithStop(AudioOutputMixerWithStop *sink, int id) : AudioOutputMixerStub(sink, id), parent(sink) {
}

bool AudioOutputMixerStubWithStop::begin() {
    return parent->begin(id);
}

bool AudioOutputMixerStubWithStop::stop() {
    return parent->stop(id);
}

AudioOutputMixerStubWithStop *AudioOutputMixerWithStop::NewInput() {
    for (int i = 0; i < maxStubs; i++) {
        if (!stubAllocated[i]) {
            Serial.printf("AudioOutputMixerWithStop::NewInput() - Allocating stub %d\n", i);
            stubAllocated[i] = true;
            stubRunning[i] = false;
            writePtr[i] = readPtr;
            AudioOutputMixerStubWithStop *stub = new AudioOutputMixerStubWithStop(this, i);
            return stub;
        }
    }
    return nullptr;
}

AudioOutputMixerWithStop::AudioOutputMixerWithStop(int buffSizeSamples, AudioOutput *dest) : AudioOutputMixer(buffSizeSamples, dest) {
}

bool AudioOutputMixerWithStop::anyStubsRunning() {
    for (int i = 0; i < maxStubs; i++) {
        if (stubRunning[i]) {
            return true;
        }
    }
    return false;
}

bool AudioOutputMixerWithStop::begin(int id) {
    stubRunning[id] = true;

    if (!sinkStarted) {
        sinkStarted = true;
        return sink->begin();
    } else {
        return true;
    }
}

bool AudioOutputMixerWithStop::stop(int id) {
    stubRunning[id] = false;

    if (sinkStarted && !anyStubsRunning()) {
        sinkStarted = false;
        return sink->stop();
    }
    return true;
}

