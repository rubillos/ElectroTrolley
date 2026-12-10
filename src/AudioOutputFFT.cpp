/*
	AudioOutputFFT
	Performs a Fast Fourier Transform on the audio stream and outputs the results to a sink AudioOutput object.
*/

#include <Arduino.h>
#include "AudioOutputFFT.h"

AudioOutputFFT::AudioOutputFFT(AudioOutput *dest, AudioOutputTiming *clock) {
	sink = dest;
	timing = clock;
	enabled = true;
	fftCount = 0;
	deltaThreshold = 1.0f;
	beatHoldTime = 2;
	hertz = fftSampleFrequency;
	channels = 2;
	SetGain(1);
	reset();
}

void AudioOutputFFT::reset() {
	bufferCount = 0;
	readIndex = 0;
	writeIndex = fftOverlapCount;
	outputReady = false;
	energy = 0;
	latestEnergy = 0;
	pendingHead = 0;
	pendingCount = 0;
	dropped = 0;
	publishedGeneration = timing->playingAudioFrame().generation;
	for (auto i = 0; i < fftBufferSize; i++) {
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
	if (hz <= 0 || hz > 65535) return false;
	if (fft != NULL && hz == hertz) {
		// Serial.printf("AudioOutputFFT::SetRate(%d) - already allocated\n", hz);
		return sink->SetRate(hz);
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
				AnalysisFrame frame{};
				const auto next = timing->nextAudioFrame();
				frame.generation = next.generation;
				// The last accepted PCM frame is next-1. Associate the trailing
				// 512-sample window with its center, not its final sample.
				frame.frame = next.frame - 1 - fftBufferSize / 2;
				frame.energy = min(1.0f, sqrtf(sumSquares / fftBufferSize) / 32768.0f * 5.0f);
				
				fft->windowing(FFT_WIN_TYP_HAMMING, FFT_FORWARD, true);
				fft->compute(FFT_FORWARD);
				fft->complexToMagnitude();
				
				for (auto i = 0; i < fftBandCount; i++) {
					float binMax = 0.0f;
					for (auto j = fftBandIndexes[i]; j < fftBandIndexes[i + 1]; j++) {
						binMax = max(binMax, vReal[j]);
					}
					binMax *= fftScaleFactor;
					frame.spectrum[i] = binMax;
				}
				for (auto i = 0; i < fftBandCount; i++) {
					float value = frame.spectrum[i];
					if (beatHold[i] == 0) {
						float delta = value - lastResults[i];
						if (delta > deltaThreshold) {
							beatHold[i] = beatHoldTime;
							frame.beats[i] = true;
						}
					}
					else {
						beatHold[i]--;
					}
					lastResults[i] = value;
				}
				// Bounded memory even if LED consumption is stalled. Dropping
				// an old entry never publishes a future beat early.
				if (pendingCount == fftPendingFrameCount) {
					pendingHead = (pendingHead + 1) % fftPendingFrameCount;
					--pendingCount;
					++dropped;
				}
				pending[(pendingHead + pendingCount) % fftPendingFrameCount] = frame;
				++pendingCount;
				fftCount++;
			}
			readIndex = (readIndex + fftSampleCount) % fftBufferSize;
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

void AudioOutputFFT::updatePlayback() {
	const auto playing = timing->playingAudioFrame();
	outputReady = false;
	for (auto& beat : beats) beat = false;
	if (!playing.running || publishedGeneration != playing.generation) {
		for (auto& result : results) result = 0;
		energy = latestEnergy = 0;
		publishedGeneration = playing.generation;
	}
	if (!playing.running) {
		pendingCount = 0;
		return;
	}
	energy = latestEnergy;
	while (pendingCount != 0) {
		const auto& frame = pending[pendingHead];
		if (frame.generation == playing.generation) {
			if (int32_t(playing.frame - frame.frame) < 0) break;
			for (unsigned i = 0; i < fftBandCount; ++i) {
				results[i] = frame.spectrum[i];
				beats[i] = beats[i] || frame.beats[i];
			}
			// Preserve an attack if two frames became due between LED ticks,
			// but return to the newest frame's level on the following tick.
			energy = outputReady ? max(energy, frame.energy) : frame.energy;
			latestEnergy = frame.energy;
			outputReady = true;
		}
		pendingHead = (pendingHead + 1) % fftPendingFrameCount;
		--pendingCount;
	}
}

void AudioOutputFFT::setEnabled(bool enable) {
	if (enabled == enable) return;
	enabled = enable;
	reset();
}

bool AudioOutputFFT::stop() {
	reset();
	return sink->stop();
}

uint32_t AudioOutputFFT::getFFTCount() {
	uint32_t count = fftCount;
	fftCount = 0;
	return count;
}
