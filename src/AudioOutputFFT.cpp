/*
	AudioOutputFFT
	Performs a Fast Fourier Transform on the audio stream and outputs the results to a sink AudioOutput object.
*/

#include <Arduino.h>
#include "AudioOutputFFT.h"

AudioOutputFFT::AudioOutputFFT(AudioOutput *dest) {
	sink = dest;
	enabled = true;
	fftCount = 0;
	deltaThreshold = 1.0f;
	beatHoldTime = 2;
}

void AudioOutputFFT::reset() {
	bufferCount = 0;
	readIndex = 0;
	writeIndex = fftOverlapCount;
	outputReady = false;
	energy = 0;
	for (auto i = 0; i < fftOverlapCount; i++) {
		samples[i] = 0.0f;
	}
	for (auto i = 0; i < fftBandCount; i++) {
		results[i] = 0.0f;
		lastResults[i] = 0.0f;
		beats[i] = false;
		beatHold[i] = 0;
	}
}

AudioOutputFFT::~AudioOutputFFT() {
	if (fft) {
		delete fft;
		fft = NULL;
	}
}

bool AudioOutputFFT::SetRate(int hz) {
	if (fft != NULL && hz == hertz) {
		// Serial.printf("AudioOutputFFT::SetRate(%d) - already allocated\n", hz);
		return true;
	} 
	else {
		if (fft) {
			delete fft;
			fft = NULL;
		}
		// Serial.printf("AudioOutputFFT::SetRate(%d) - new FFT\n", hz);
		fft = new ArduinoFFT<float>(vReal, vImag, fftBufferSize, hz);
		reset();
		AudioOutput::SetRate(hz);
		return sink->SetRate(hz);
	}
}

bool AudioOutputFFT::SetChannels(int channels) {
	AudioOutput::SetChannels(channels);
	return sink->SetChannels(channels);
}

bool AudioOutputFFT::begin() {
	reset();
	return sink->begin();
}

bool AudioOutputFFT::ConsumeSample(int16_t sample[2]) {
	int16_t ms[2] = { sample[0], sample[1] };

	MakeSampleStereo16(ms);
	ms[LEFTCHANNEL] = Amplify(ms[LEFTCHANNEL]);
	ms[RIGHTCHANNEL] = Amplify(ms[RIGHTCHANNEL]);

	if (sink->ConsumeSample(ms)) {
		samples[writeIndex] = sample[0];
		writeIndex = (writeIndex + 1) % fftBufferSize;
		bufferCount++;
		if (bufferCount >= fftSampleCount) {
			if (fft && enabled) {
				float sumSquares = 0;
				for (auto i = 0; i < fftBufferSize; i++) {
					vReal[i] = (float)samples[(readIndex + i) % fftBufferSize];
					vImag[i] = 0.0f;
					sumSquares += vReal[i] * vReal[i];
				}
				const float rms = min(1.0f, sqrtf(sumSquares / fftBufferSize) / 32768.0f * 5.0f);
				energy = outputReady ? max(energy, rms) : rms;
				readIndex = (readIndex + fftSampleCount) % fftBufferSize;
				
				fft->windowing(FFT_WIN_TYP_HAMMING, FFT_FORWARD, true);
				fft->compute(FFT_FORWARD);
				fft->complexToMagnitude();
				
				for (auto i = 0; i < fftBandCount; i++) {
					float binMax = 0.0f;
					for (auto j = fftBandIndexes[i]; j < fftBandIndexes[i + 1]; j++) {
						binMax = max(binMax, vReal[j]);
					}
					binMax *= fftScaleFactor;
					results[i] = outputReady ? max(binMax, results[i]) : binMax;
				}
				for (auto i = 0; i < fftBandCount; i++) {
					if (!outputReady) {
						beats[i] = false;
					}
					float value = results[i];
					if (beatHold[i] == 0) {
						float delta = value - lastResults[i];
						if (delta > deltaThreshold) {
							beatHold[i] = beatHoldTime;
							beats[i] = true;
						}
					}
					else {
						beatHold[i]--;
					}
					lastResults[i] = value;
				}
				outputReady = true;
				fftCount++;
			}
			bufferCount = 0;
		}
		return true;
	}
	return false;
}

float* AudioOutputFFT::fftResults() {
	return results;
}

bool* AudioOutputFFT::beatResults() {
	return beats;
}

bool AudioOutputFFT::fftReady() {
	bool result = outputReady;
	outputReady = false;
	return result;
}

bool AudioOutputFFT::stop() {
	return sink->stop();
}

uint32_t AudioOutputFFT::getFFTCount() {
	uint32_t count = fftCount;
	fftCount = 0;
	return count;
}
