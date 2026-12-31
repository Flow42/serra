#include "AudioEngine.h"
#include "guitarfx/OutputProcessor.h"
#include <cmath>
#include <algorithm>

AudioEngine::AudioEngine() {
}

AudioEngine::~AudioEngine() {
    shutdown();
}

void AudioEngine::initialise() {
    // Request 1 input channel (mono guitar) and 2 output channels (stereo output)
    mDeviceManager.initialise(1, 2, nullptr, true, "", nullptr);
    mDeviceManager.addAudioCallback(this);
}

void AudioEngine::shutdown() {
    mDeviceManager.removeAudioCallback(this);
}

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device) {
    if (device != nullptr) {
        mCurrentSampleRate = device->getCurrentSampleRate();
        mCurrentBlockSize = device->getCurrentBufferSizeSamples();

        mSineInput.prepare(mCurrentSampleRate);
        mDspEngine.prepare(mCurrentSampleRate, mCurrentBlockSize);
    }
}

void AudioEngine::audioDeviceStopped() {
    mDspEngine.reset();
}

void AudioEngine::audioDeviceIOCallbackWithContext(const float* const* inputChannelData, int numInputChannels,
                                                  float* const* outputChannelData, int numOutputChannels,
                                                  int numSamples, const juce::AudioIODeviceCallbackContext& context) {
    (void)context;
    
    // We need at least one valid output channel to do anything.
    if (numOutputChannels == 0 || outputChannelData[0] == nullptr) {
        return;
    }

    // The DSP engine copies its mono input before writing either output.
    const float* in = numInputChannels > 0 ? inputChannelData[0] : nullptr;
    if (mSineInput.render(outputChannelData[0], numSamples)) in = outputChannelData[0];

    // Track input levels for the UI
    float peak = 0.0f;
    float sumSq = 0.0f;
    for (int i = 0; i < numSamples; ++i) {
        float x = in ? in[i] : 0.0f;
        float absX = std::abs(x);
        if (absX > peak) peak = absX;
        sumSq += x * x;
    }
    mInputPeak.store(peak, std::memory_order_relaxed);
    mInputRMS.store(std::sqrt(sumSq / static_cast<float>(numSamples)), std::memory_order_relaxed);

    // Prepare outputs (duplicate to stereo if we only have 1 physical output)
    float* outL = outputChannelData[0];
    float* outR = (numOutputChannels >= 2 && outputChannelData[1] != nullptr) ? outputChannelData[1] : outputChannelData[0];

    const float* inputPtrs[1] = { in };
    float* outputPtrs[2] = { outL, outR };

    // Process DSP chain
    mDspEngine.process(inputPtrs, 1, outputPtrs, 2, numSamples);
}

float AudioEngine::getLeftOutputPeak() const {
    auto outProc = std::dynamic_pointer_cast<OutputProcessor>(mDspEngine.getProcessor("output"));
    return outProc ? outProc->getLeftPeakLevel() : 0.0f;
}

float AudioEngine::getRightOutputPeak() const {
    auto outProc = std::dynamic_pointer_cast<OutputProcessor>(mDspEngine.getProcessor("output"));
    return outProc ? outProc->getRightPeakLevel() : 0.0f;
}

float AudioEngine::getLeftOutputRMS() const {
    auto outProc = std::dynamic_pointer_cast<OutputProcessor>(mDspEngine.getProcessor("output"));
    return outProc ? outProc->getLeftRMSLevel() : 0.0f;
}

float AudioEngine::getRightOutputRMS() const {
    auto outProc = std::dynamic_pointer_cast<OutputProcessor>(mDspEngine.getProcessor("output"));
    return outProc ? outProc->getRightRMSLevel() : 0.0f;
}

float AudioEngine::getLeftInputPeak() const {
    return mInputPeak.load(std::memory_order_relaxed);
}

float AudioEngine::getLeftInputRMS() const {
    return mInputRMS.load(std::memory_order_relaxed);
}
