#include "AudioOutputMixerWithStop.h"

AudioOutputMixerStubWithStop::AudioOutputMixerStubWithStop(AudioOutputMixerWithStop *sink, int id) : AudioOutputMixerStub(sink, id), parent(sink) {
}

bool AudioOutputMixerStubWithStop::begin() {
    return parent->beginInput(id);
}

bool AudioOutputMixerStubWithStop::stop() {
    return parent->stopInput(id);
}

AudioFramePosition AudioOutputMixerStubWithStop::nextAudioFrame() const {
    return parent->nextAudioFrame(id);
}

AudioFramePosition AudioOutputMixerStubWithStop::playingAudioFrame() const {
    return parent->timing->playingAudioFrame();
}

AudioOutputMixerStubWithStop *AudioOutputMixerWithStop::NewInput() {
    for (int i = 0; i < maxStubs; i++) {
        if (!stubAllocated[i]) {
            stubAllocated[i] = true;
            stubRunning[i] = false;
            writePtr[i] = readPtr;
            AudioOutputMixerStubWithStop *stub = new AudioOutputMixerStubWithStop(this, i);
            return stub;
        }
    }
    return nullptr;
}

AudioOutputMixerWithStop::AudioOutputMixerWithStop(int buffSizeSamples, AudioOutput *dest, AudioOutputTiming *clock)
    : AudioOutputMixer(buffSizeSamples, dest), timing(clock) {
}

AudioFramePosition AudioOutputMixerWithStop::nextAudioFrame(int id) const {
    auto position = timing->nextAudioFrame();
    position.frame += (writePtr[id] - readPtr + buffSize) % buffSize;
    return position;
}

bool AudioOutputMixerWithStop::anyStubsRunning() {
    for (int i = 0; i < maxStubs; i++) {
        if (stubRunning[i]) {
            return true;
        }
    }
    return false;
}

bool AudioOutputMixerWithStop::beginInput(int id) {
    draining = false;
    drainInput = -1;
    if (!sinkStarted) {
        // No previously queued PCM belongs to the newly started I2S stream.
        for (int i = 0; i < buffSize; ++i) leftAccum[i] = rightAccum[i] = 0;
        readPtr = 0;
        for (auto& pointer : writePtr) pointer = 0;
    }
    // A restarted input joins the next unsubmitted mixer frame, rather than
    // retaining the position where its previous track stopped.
    writePtr[id] = readPtr;
    stubRunning[id] = true;

    if (!sinkStarted) {
        sinkStarted = true;
        if (!sink->begin()) {
            stubRunning[id] = false;
            sinkStarted = false;
            return false;
        }
        return true;
    } else {
        return true;
    }
}

bool AudioOutputMixerWithStop::stopInput(int id) {
    if (!stubRunning[id]) {
        if (draining && drainInput == id && !drainOnStop) {
            draining = false;
            drainInput = -1;
            sinkStarted = false;
            return sink->stop();
        }
        return true;
    }
    const auto end = nextAudioFrame(id);
    stubRunning[id] = false;

    if (sinkStarted && !anyStubsRunning()) {
        if (drainOnStop) {
            drainEnd = end;
            drainInput = id;
            draining = true;
            return true;
        }
        draining = false;
        drainInput = -1;
        sinkStarted = false;
        return sink->stop();
    }
    return true;
}

bool AudioOutputMixerWithStop::loop() {
    if (!sinkStarted) return true;
    if (draining) {
        const auto playing = timing->playingAudioFrame();
        if (!playing.running || playing.generation != drainEnd.generation
            || int32_t(playing.frame - drainEnd.frame) >= 0) {
            draining = false;
            drainInput = -1;
            sinkStarted = false;
            return sink->stop();
        }
    }
    // With no active inputs the base mixer flushes pending PCM and fills
    // available slots with silence. It returns as soon as I2S applies pressure.
    return AudioOutputMixer::loop();
}
