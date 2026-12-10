#pragma once

#include "AudioOutput.h"
#include "AudioOutputTiming.h"

// #define sqrt_internal sqrtf
// #define FFT_SPEED_OVER_PRECISION
#include "arduinoFFT.h"

constexpr uint16_t fftProcessingRate = 30;
constexpr uint16_t fftSampleFrequency = 11025;
constexpr uint16_t fftSampleCount = (fftSampleFrequency / fftProcessingRate) & ~1u;
constexpr uint16_t fftOverlapCount = 512 - fftSampleCount;
constexpr uint16_t fftBufferSize = fftSampleCount + fftOverlapCount;
constexpr uint16_t fftBandCount = 16;
constexpr uint16_t fftBandIndexes[fftBandCount + 1] = { 2, 3, 4, 5, 7, 9, 12, 16, 22, 30, 40, 55, 75, 102, 138, 188, 255 };

constexpr float fftScaleFactor = 2.0f / (256.0f * 0.54f * 32768.0f);
constexpr uint16_t fftPendingFrameCount = 32;

class AudioOutputFFT : public AudioOutput {
public:
    AudioOutputFFT(AudioOutput *dest, AudioOutputTiming *timing);
    ~AudioOutputFFT();
    virtual bool SetRate(int hz) override;
    virtual bool SetChannels(int channels) override;
    virtual bool ConsumeSample(int16_t sample[2]) override;
    virtual bool begin() override;
    virtual bool stop() override;
    float* fftResults();
    bool* beatResults();
    bool fftReady();
    // Call once before drawing both strips. Publish only frames whose window
    // center has reached the physical output's playback position.
    void updatePlayback();
    // Normalized RMS from source PCM, before channel/master volume.
    float sourceEnergy() const { return energy; }
    void setEnabled(bool enable);
    uint32_t droppedFrames() const { return dropped; }
    uint32_t getFFTCount();
    float getDeltaThreshold() { return deltaThreshold; }
    void setDeltaThreshold(float threshold) { deltaThreshold = constrain(threshold, 0.0f, 1.0f); }
    uint16_t getBeatHoldTime() { return beatHoldTime; }
    void setBeatHoldTime(uint16_t time) { beatHoldTime = time; }

protected:
    void reset();

    bool enabled;
    bool outputReady;
    float energy = 0;
    AudioOutput *sink;
    AudioOutputTiming *timing;
    ArduinoFFT<float> *fft = NULL;

    int16_t samples[fftBufferSize];
    float vReal[fftBufferSize];
    float vImag[fftBufferSize];
    
    float results[fftBandCount];
    float lastResults[fftBandCount];
    bool beats[fftBandCount];
    uint16_t beatHold[fftBandCount];

    struct AnalysisFrame {
        uint32_t generation, frame;
        float spectrum[fftBandCount];
        bool beats[fftBandCount];
        float energy;
    };
    AnalysisFrame pending[fftPendingFrameCount];
    uint16_t pendingHead = 0, pendingCount = 0;
    uint32_t publishedGeneration = 0, dropped = 0;
    float latestEnergy = 0;

    float deltaThreshold;
    uint16_t beatHoldTime;

    uint16_t readIndex;
    uint16_t writeIndex;
    uint16_t bufferCount;
    uint32_t fftCount;
};

