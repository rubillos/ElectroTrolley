#pragma once

#include "AudioOutput.h"

#include "arduinoFFT.h"

constexpr uint16_t fftProcessingRate = 30;
constexpr uint16_t fftSampleFrequency = 11025;
constexpr uint16_t fftSampleCount = (fftSampleFrequency / fftProcessingRate) & ~1u;
constexpr uint16_t fftOverlapCount = (fftSampleCount / 2) & ~1u;
constexpr uint16_t fftBufferSize = fftSampleCount + fftOverlapCount;
constexpr uint16_t fftBandCount = 16;
// constexpr uint16_t fftBandIndex[fftBands + 1] = { 1, 2, 3, 4, 5, 7, 9, 12, 16, 21, 28, 38, 51, 66, 83, 103, 128 };
constexpr uint16_t fftBandIndex[fftBandCount + 1] = { 1, 2, 3, 4, 5, 7, 9, 11, 15, 20, 26, 35, 46, 60, 78, 90, 128 };
const float fftScaleFactor = 2.0f / (256.0f * 0.54f * 32768.0f);

class AudioOutputFFT : public AudioOutput {
public:
    AudioOutputFFT(AudioOutput *dest);
    ~AudioOutputFFT();
    virtual bool SetRate(int hz) override;
    virtual bool SetChannels(int channels) override;
    virtual bool begin() override;
    virtual bool ConsumeSample(int16_t sample[2]) override;
    virtual bool stop() override;
    float* fftResults();
    bool* beatResults();
    bool fftReady();
    void setEnabled(bool enable) { enabled = enable; }
    uint32_t getFFTCount();

protected:
    bool enabled;
    AudioOutput *sink;
    ArduinoFFT<float> *fft = NULL;
    int16_t samples[fftSampleCount];
    float vReal[fftSampleCount];
    float vImag[fftSampleCount];
    float results[fftBandCount];
    float lastResults[fftBandCount];
    bool beats[fftBandCount];
    uint16_t beatHold[fftBandCount];
    bool outputReady;
    int sampleIndex;
    uint32_t fftCount;
};

