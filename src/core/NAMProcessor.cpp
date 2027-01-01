#include "guitarfx/NAMProcessor.h"
#include "NAM/dsp.h"
#include <algorithm>

namespace {
void processModel(nam::DSP& model, float* buffer, int numSamples) {
    // The device block can be larger than the buffer configured on the loader thread.
    // Slimmable WaveNet resets its inner DSP but reports zero on the wrapper.
    const int reportedSize = model.GetMaxBufferSize();
    const int maxBlockSize = reportedSize > 0 ? reportedSize : AsyncAssetLoader::namBlockSize;
    for (int offset = 0; offset < numSamples;) {
        const int blockSize = std::min(maxBlockSize, numSamples - offset);
        float* channels[] = {buffer + offset};
        model.process(channels, channels, blockSize);
        offset += blockSize;
    }
}
}

NAMProcessor::NAMProcessor(std::shared_ptr<AsyncAssetLoader> loader)
    : mLoader(loader) {
    mBypassSmoother.setCurrent(1.0f);
}

NAMProcessor::~NAMProcessor() = default;

void NAMProcessor::prepare(double sampleRate, int maxBlockSize) {
    mSampleRate = sampleRate;
    mMaxBlockSize = maxBlockSize;

    mCurrentModelBuffer.assign(static_cast<size_t>(maxBlockSize), 0.0f);
    mNewModelBuffer.assign(static_cast<size_t>(maxBlockSize), 0.0f);

    mBypassSmoother.reset(sampleRate, 0.02); // 20ms bypass transition
}

void NAMProcessor::process(const float* const* inputChannels, int numInputChannels,
                           float* const* outputChannels, int numOutputChannels,
                           int numSamples) {
    if (numInputChannels == 0 || inputChannels[0] == nullptr ||
        numOutputChannels == 0 || outputChannels[0] == nullptr) {
        return;
    }

    const float* in = inputChannels[0];
    float* out = outputChannels[0];
    float targetBypass = mBypassed.load(std::memory_order_relaxed) ? 0.0f : 1.0f;

    // Check for a new model loaded in the background
    auto* pending = mLoad->pending.exchange(nullptr);
    if (pending != nullptr) {
        mLoader->decommissionModel(mNewModel.release());
        if (!pending->model) {
            mLoader->decommissionModel(mCurrentModel.release());
            mLoader->decommissionModel(pending);
            mCrossfadeCounter = 0;
        } else if (mCurrentModel == nullptr) {
            mCurrentModel.reset(pending);
            mCrossfadeCounter = 0;
        } else {
            mNewModel.reset(pending);
            mCrossfadeCounter = mCrossfadeDurationSamples;
        }
    }

    if (mCrossfadeCounter > 0 && mNewModel != nullptr && mCurrentModel != nullptr) {
        // Copy input to temporary buffers
        std::copy(in, in + numSamples, mCurrentModelBuffer.begin());
        std::copy(in, in + numSamples, mNewModelBuffer.begin());

        processModel(*mCurrentModel->model, mCurrentModelBuffer.data(), numSamples);
        processModel(*mNewModel->model, mNewModelBuffer.data(), numSamples);

        for (int i = 0; i < numSamples; ++i) {
            float fadeIn = static_cast<float>(mCrossfadeDurationSamples - mCrossfadeCounter) / static_cast<float>(mCrossfadeDurationSamples);
            float fadeOut = 1.0f - fadeIn;
            float wet = mCurrentModelBuffer[static_cast<size_t>(i)] * fadeOut + mNewModelBuffer[static_cast<size_t>(i)] * fadeIn;
            
            float bp = mBypassSmoother.next(targetBypass);
            out[i] = in[i] * (1.0f - bp) + wet * bp;

            if (mCrossfadeCounter > 0) {
                mCrossfadeCounter--;
            }
        }

        if (mCrossfadeCounter == 0) {
            mLoader->decommissionModel(mCurrentModel.release());
            mCurrentModel = std::move(mNewModel);
        }
    } else if (mCurrentModel != nullptr) {
        std::copy(in, in + numSamples, mCurrentModelBuffer.begin());
        processModel(*mCurrentModel->model, mCurrentModelBuffer.data(), numSamples);

        for (int i = 0; i < numSamples; ++i) {
            float wet = mCurrentModelBuffer[static_cast<size_t>(i)];
            float bp = mBypassSmoother.next(targetBypass);
            out[i] = in[i] * (1.0f - bp) + wet * bp;
        }
    } else {
        // Fallback bypass
        for (int i = 0; i < numSamples; ++i) {
            mBypassSmoother.next(targetBypass);
            out[i] = in[i];
        }
    }
}

void NAMProcessor::reset() {
    if (mCurrentModel) {
        mCurrentModel->model->Reset(mSampleRate.load(), mMaxBlockSize);
    }
}

void NAMProcessor::setParameter(int index, float value) {
    (void)index;
    (void)value;
}

float NAMProcessor::getParameter(int index) const {
    (void)index;
    return 0.0f;
}

std::string NAMProcessor::getParameterName(int index) const {
    (void)index;
    return "";
}

int NAMProcessor::getNumParameters() const {
    return 0;
}

void NAMProcessor::setSetting(std::string_view key, std::string_view value) {
    if (key != "model_path") {
        return;
    }

    const std::lock_guard lock(mLoad->mutex);
    const auto request = ++mLoad->request;
    mModelPath = std::string(value);
    if (mModelPath.empty()) {
        delete mLoad->pending.exchange(new NAMModelChange(nullptr));
        mLoad->status.store(LoadStatus::empty);
        return;
    }

    mLoad->status.store(LoadStatus::loading);
    mLoader->requestModelLoad(mModelPath, mSampleRate.load(), [weak = std::weak_ptr(mLoad), request](std::unique_ptr<nam::DSP> model) {
        const auto load = weak.lock();
        if (!load) {
            return;
        }
        const std::lock_guard requestLock(load->mutex);
        if (request != load->request) {
            return;
        }
        if (model) {
            delete load->pending.exchange(new NAMModelChange(std::move(model)));
            load->status.store(LoadStatus::ready);
        } else {
            load->status.store(LoadStatus::failed);
        }
    });
}

std::string NAMProcessor::getSetting(std::string_view key) const {
    if (key == "model_path") {
        return mModelPath;
    }
    return "";
}
