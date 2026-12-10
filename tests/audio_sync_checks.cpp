#include "AudioOutputFFT.h"
#include "AudioOutputI2SClock.h"
#include "AudioOutputMixerWithStop.h"
#include <esp_timer.h>
#include <cassert>
#include <iostream>
#include <memory>
#include <vector>

uint32_t clockUS = 0;
bool insideDMAInterrupt = false;
uint32_t micros() {
    // Arduino's micros() lives in flash in the installed ESP32 SDK. It must
    // not be called by an IRAM-safe interrupt, even through an IRAM wrapper.
    assert(!insideDMAInterrupt && "Flash-resident micros() called from I2S ISR");
    return clockUS;
}
int64_t esp_timer_get_time() { return clockUS; }

struct DeviceClock : AudioOutputI2SClock {
    MockI2S& device() { return *_tx_handle; }
    void complete(unsigned frames) {
        if (device().availableFrames != SIZE_MAX) device().availableFrames += frames;
        i2s_event_data_t event{frames * sizeof(uint32_t)};
        assert(device().callbacks.on_sent != nullptr);
        insideDMAInterrupt = true;
        assert(!device().callbacks.on_sent(_tx_handle, &event, device().context));
        insideDMAInterrupt = false;
    }
};

struct TimedSink : AudioOutput, AudioOutputTiming {
    AudioFramePosition next{1, 10000, true}, playing{1, 0, true};
    bool accept = true;
    std::vector<int16_t> output;
    TimedSink() { hertz = 11025; channels = 1; SetGain(1); }
    bool begin() override { next.running = playing.running = true; return true; }
    bool stop() override { next.running = playing.running = false; return true; }
    bool ConsumeSample(int16_t sample[2]) override {
        if (!accept) return false;
        ++next.frame;
        output.push_back(sample[0]);
        return true;
    }
    AudioFramePosition nextAudioFrame() const override { return next; }
    AudioFramePosition playingAudioFrame() const override { return playing; }
};

void feed(AudioOutputFFT& fft, unsigned count, float amplitude = 5000) {
    for (unsigned i = 0; i < count; ++i) {
        const auto value = int16_t(amplitude * std::sin(float(i) * 2 * 3.14159265f * 5 / fftBufferSize));
        int16_t sample[2]{value, value};
        assert(fft.ConsumeSample(sample));
    }
}

bool anyBeat(AudioOutputFFT& fft) {
    return std::any_of(fft.beatResults(), fft.beatResults() + fftBandCount, [](bool value) { return value; });
}

void checkDeviceClock() {
    DeviceClock output;
    output.SetRate(1000);
    assert(output.SetBuffers(3, 100 * sizeof(uint32_t)));
    assert(output.begin());
    const auto firstGeneration = output.nextAudioFrame().generation;
    assert(output.nextAudioFrame().frame == 300 && output.playingAudioFrame().frame == 0);
    int16_t sample[2]{};
    output.device().accept = false;
    assert(!output.ConsumeSample(sample) && output.nextAudioFrame().frame == 300);
    output.device().accept = true;
    assert(output.ConsumeSample(sample) && output.nextAudioFrame().frame == 301);
    clockUS = 25000;
    assert(output.playingAudioFrame().frame == 25);
    clockUS = 100000;
    output.complete(100);
    assert(output.playingAudioFrame().frame == 100);
    clockUS = 125000;
    assert(output.playingAudioFrame().frame == 125);
    clockUS = 999999;
    assert(output.playingAudioFrame().frame == 200); // No invented DMA completions.
    assert(output.stop() && !output.playingAudioFrame().running);
    assert(output.begin());
    assert(output.nextAudioFrame().generation != firstGeneration && output.nextAudioFrame().frame == 300);
    output.stop();

    clockUS = UINT32_MAX - 100;
    assert(output.begin());
    clockUS += 50100;
    assert(output.playingAudioFrame().frame == 50); // micros() wrap.
    output.stop();
    failAudioRegistration = true;
    assert(!output.begin() && !output.playingAudioFrame().running);
    failAudioRegistration = false;
    failAudioEnable = true;
    assert(!output.begin() && !output.playingAudioFrame().running);
    failAudioEnable = false;
}

void checkMixerPositions() {
    TimedSink output;
    AudioOutputMixerWithStop mixer(64, &output, &output);
    std::unique_ptr<AudioOutputMixerStubWithStop> music(mixer.NewInput()), bell(mixer.NewInput());
    music->SetChannels(1); bell->SetChannels(1);
    music->SetRate(11025); bell->SetRate(11025);
    assert(music->begin() && bell->begin());
    int16_t sample[2]{100, 100};
    for (unsigned i = 0; i < 10; ++i) assert(music->ConsumeSample(sample));
    assert(music->nextAudioFrame().frame == 10010 && bell->nextAudioFrame().frame == 10000);
    for (unsigned i = 0; i < 3; ++i) assert(bell->ConsumeSample(sample));
    mixer.loop();
    assert(output.next.frame == 10003 && music->nextAudioFrame().frame == 10010);
    assert(bell->nextAudioFrame().frame == 10003);
    output.accept = false;
    const auto before = music->nextAudioFrame().frame;
    unsigned accepted = 0;
    while (music->ConsumeSample(sample)) ++accepted;
    assert(accepted <= 63 && music->nextAudioFrame().frame == before + accepted);
    assert(!music->ConsumeSample(sample) && music->nextAudioFrame().frame == before + accepted);
    assert(music->stop());
    assert(music->begin());
    assert(music->nextAudioFrame().frame == output.next.frame); // Restart joins read position.
    output.playing.frame = 9990;
    assert(music->playingAudioFrame().frame == 9990);
}

void checkAnalysis() {
    TimedSink output;
    AudioOutputFFT fft(&output, &output);
    assert(fft.SetRate(11025) && fft.SetChannels(1) && fft.begin());
    fft.setDeltaThreshold(0.05f);
    feed(fft, fftSampleCount);
    const uint32_t firstCenter = 10000 + fftSampleCount - 1 - fftBufferSize / 2;
    output.playing.frame = firstCenter - 1;
    fft.updatePlayback();
    assert(!fft.fftReady() && fft.sourceEnergy() == 0 && !anyBeat(fft));
    output.playing.frame = firstCenter;
    fft.updatePlayback();
    assert(fft.fftReady() && !fft.fftReady());
    assert(fft.sourceEnergy() > 0.3f && anyBeat(fft));
    assert(fft.fftResults()[3] > 0.1f);
    const float firstEnergy = fft.sourceEnergy();
    feed(fft, fftSampleCount, 0);
    feed(fft, fftSampleCount, 0);
    assert(fft.sourceEnergy() == firstEnergy); // Decoding ahead cannot change visible values.
    fft.updatePlayback();
    assert(!fft.fftReady() && !anyBeat(fft));
    output.playing.frame = firstCenter + 2 * fftSampleCount;
    fft.updatePlayback();
    assert(fft.fftReady());
    fft.updatePlayback();
    assert(!fft.fftReady() && fft.sourceEnergy() == 0 && !anyBeat(fft));

    // Delayed LED consumption retains due attacks without combining future
    // windows or keeping an old maximum alive for another LED frame.
    fft.begin();
    const auto restart = output.next.frame;
    feed(fft, fftSampleCount);
    feed(fft, fftSampleCount, 0);
    feed(fft, fftSampleCount, 0);
    output.playing.frame = restart + 3 * fftSampleCount - 1 - fftBufferSize / 2;
    fft.updatePlayback();
    assert(fft.fftReady() && anyBeat(fft) && fft.sourceEnergy() > 0.3f);
    fft.updatePlayback();
    assert(!fft.fftReady() && !anyBeat(fft) && fft.sourceEnergy() == 0);

    // Analyze original PCM at zero channel gain (master gain is downstream).
    fft.begin();
    fft.SetGain(0);
    output.output.clear();
    feed(fft, fftSampleCount);
    assert(std::all_of(output.output.begin(), output.output.end(), [](int16_t value) { return value == 0; }));
    output.playing.frame = output.next.frame;
    fft.updatePlayback();
    assert(fft.fftReady() && fft.sourceEnergy() > 0.3f && anyBeat(fft));
    fft.SetGain(1);

    // Stop/disable/restart discard pending frames and detector history.
    feed(fft, fftSampleCount);
    fft.stop(); fft.updatePlayback();
    assert(!fft.fftReady() && fft.sourceEnergy() == 0 && !anyBeat(fft));
    fft.begin(); feed(fft, fftSampleCount);
    fft.setEnabled(false);
    output.playing.frame = output.next.frame;
    fft.updatePlayback();
    assert(!fft.fftReady() && fft.sourceEnergy() == 0);
    feed(fft, fftSampleCount);
    fft.setEnabled(true); feed(fft, fftSampleCount);
    output.playing.frame = output.next.frame;
    fft.updatePlayback();
    assert(fft.fftReady() && anyBeat(fft));

    // A device restart invalidates old queued analysis even if its timestamp
    // would otherwise look due in the new stream.
    fft.begin(); feed(fft, fftSampleCount);
    ++output.playing.generation;
    output.next.generation = output.playing.generation;
    output.playing.frame = output.next.frame;
    fft.updatePlayback();
    assert(!fft.fftReady() && fft.sourceEnergy() == 0 && !anyBeat(fft));

    // Failed PCM submissions must not create frames or move their timestamp.
    fft.begin(); fft.getFFTCount();
    output.accept = false;
    int16_t sample[2]{5000, 5000};
    for (unsigned i = 0; i < fftSampleCount; ++i) assert(!fft.ConsumeSample(sample));
    assert(fft.getFFTCount() == 0);
    output.accept = true;
    feed(fft, fftSampleCount);
    assert(fft.getFFTCount() == 1);

    // Frame counters wrap safely, independently of the playback generation.
    fft.begin();
    output.next.frame = UINT32_MAX - 80;
    feed(fft, fftSampleCount);
    const auto wrappedCenter = output.next.frame - 1 - fftBufferSize / 2;
    output.playing.frame = wrappedCenter - 1;
    fft.updatePlayback(); assert(!fft.fftReady());
    output.playing.frame = wrappedCenter;
    fft.updatePlayback(); assert(fft.fftReady());

    // Queue bounds and overflow never expose future analysis early.
    output.next.frame = 10000;
    output.playing.frame = 0;
    fft.begin();
    for (unsigned i = 0; i < fftPendingFrameCount + 8; ++i) feed(fft, fftSampleCount);
    assert(fft.droppedFrames() == 8);
    fft.updatePlayback(); assert(!fft.fftReady() && fft.sourceEnergy() == 0);
    output.playing.frame = output.next.frame;
    fft.updatePlayback(); assert(fft.fftReady());
}

void checkBufferedPipeline() {
    clockUS = 0;
    DeviceClock device;
    device.SetBuffers(5, 576 * sizeof(uint32_t));
    device.SetRate(fftSampleFrequency);
    AudioOutputMixerWithStop mixer(64, &device, &device);
    std::unique_ptr<AudioOutputMixerStubWithStop> input(mixer.NewInput());
    AudioOutputFFT fft(input.get(), input.get());
    fft.SetRate(fftSampleFrequency); fft.SetChannels(1); fft.setDeltaThreshold(0.05f);
    assert(fft.begin());
    device.device().availableFrames = 0; // DMA starts full of preloaded silence.
    uint32_t completed = 0, sourceFrame = 0, nextLED = 0, firstBeatUS = 0;
    const uint32_t center = 5 * 576 + fftSampleCount - 1 - fftBufferSize / 2;
    const uint32_t audibleCenterUS = uint64_t(center) * 1000000 / fftSampleFrequency;
    for (clockUS = 0; clockUS <= 800000; clockUS += 1000) {
        while (clockUS >= uint64_t(completed + 576) * 1000000 / fftSampleFrequency) {
            device.complete(576);
            completed += 576;
        }
        for (;;) {
            const auto value = int16_t(5000 * std::sin(float(sourceFrame) * 2 * 3.14159265f * 5 / fftBufferSize));
            int16_t sample[2]{value, value};
            if (!fft.ConsumeSample(sample)) break;
            ++sourceFrame;
        }
        if (clockUS >= nextLED) {
            fft.updatePlayback();
            if (clockUS < audibleCenterUS) assert(fft.sourceEnergy() == 0 && !anyBeat(fft));
            if (firstBeatUS == 0 && anyBeat(fft)) firstBeatUS = clockUS;
            nextLED += 33000;
        }
    }
    assert(firstBeatUS >= audibleCenterUS && firstBeatUS < audibleCenterUS + 33000);
    const auto finalFrame = input->nextAudioFrame();
    const auto finalAudioUS = uint64_t(finalFrame.frame) * 1000000 / fftSampleFrequency;
    mixer.setDrainOnStop(true);
    fft.stop();
    mixer.setDrainOnStop(false);
    assert(device.playingAudioFrame().running); // EOF must not cut the queued tail.
    for (; clockUS < finalAudioUS + 33000 && device.playingAudioFrame().running; clockUS += 1000) {
        while (clockUS >= uint64_t(completed + 576) * 1000000 / fftSampleFrequency) {
            device.complete(576);
            completed += 576;
        }
        mixer.loop();
    }
    assert(!device.playingAudioFrame().running && clockUS >= finalAudioUS);

    assert(fft.begin());
    feed(fft, fftSampleCount);
    mixer.setDrainOnStop(true);
    fft.stop();
    mixer.setDrainOnStop(false);
    assert(device.playingAudioFrame().running);
    fft.stop(); // A later explicit cancel must still cut an EOF tail.
    assert(!device.playingAudioFrame().running);
}

int main() {
    checkDeviceClock();
    checkMixerPositions();
    checkAnalysis();
    checkBufferedPipeline();
    std::cout << "Audio sync checks passed: real FFT/mixer, DMA clock/interpolation, buffered pipeline within one LED tick, window-center timing, delayed LEDs, mute, resets, backpressure, wrap, and bounded queue.\n";
}
