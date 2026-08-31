/*
	AudioOutputFFT
	Performs a Fast Fourier Transform on the audio stream and outputs the results to a sink AudioOutput object.
*/

#include <Arduino.h>
#include "AudioOutputFFT.h"

AudioOutputFFT::AudioOutputFFT(AudioOutput *dest) {
	sampleIndex = 0;
	outputReady = false;
	sink = dest;
	enabled = true;
	fftCount = 0;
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
	   Serial.printf("AudioOutputFFT::SetRate(%d) - already allocated\n", hz);
		return true;
	}
	else {
		if (fft) {
			delete fft;
			fft = NULL;
		}
		Serial.printf("AudioOutputFFT::SetRate(%d) - new FFT\n", hz);
		fft = new ArduinoFFT<float>(vReal, vImag, fftSampleCount, hz);
		sampleIndex = 0;
		outputReady = false;
		AudioOutput::SetRate(hz);
		return sink->SetRate(hz);
	}
}

bool AudioOutputFFT::SetChannels(int channels) {
	AudioOutput::SetChannels(channels);
	return sink->SetChannels(channels);
}

bool AudioOutputFFT::begin() {
	sampleIndex = 0;
	outputReady = false;
	return sink->begin();
}

bool AudioOutputFFT::ConsumeSample(int16_t sample[2]) {
	int16_t ms[2] = { sample[0], sample[1] };

	MakeSampleStereo16(ms);
	ms[LEFTCHANNEL] = Amplify(ms[LEFTCHANNEL]);
	ms[RIGHTCHANNEL] = Amplify(ms[RIGHTCHANNEL]);

	if (sink->ConsumeSample(ms)) {
		samples[sampleIndex++] = sample[0];
		if (sampleIndex >= fftSampleCount) {
			if (fft && enabled) {
				for (auto i = 0; i < fftSampleCount; i++) {
					vReal[i] = (float)samples[i];
					vImag[i] = 0.0f;
				}
				fft->windowing(FFT_WIN_TYP_HAMMING, FFT_FORWARD, true);
				fft->compute(FFT_FORWARD);
				fft->complexToMagnitude();
				for (auto i = 0; i < fftBandCount; i++) {
					float binMax = 0.0f;
					for (auto j = fftBandIndex[i]; j < fftBandIndex[i + 1]; j++) {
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
						if (delta > 0.3f) {
							beatHold[i] = 5;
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
			sampleIndex = 0;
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
