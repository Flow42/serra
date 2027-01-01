#pragma once

#include "guitarfx/Processor.h"
#include <algorithm>
#include <array>
#include <atomic>

class WaveformProcessor final : public Processor {
public:
    static constexpr size_t windowSize = 2048;
    using Trace = std::array<float, windowSize>;

    void prepare(double, int) override { reset(); }
    void reset() override {
        for (auto& sample : mHistory) sample.store(0.0f, std::memory_order_relaxed);
        mEnd.store(0, std::memory_order_release);
    }

    void process(const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                 int numSamples) override {
        const auto* input = numInputs > 0 ? inputs[0] : nullptr;
        if (numOutputs > 0 && outputs[0] && outputs[0] != input) {
            if (input) std::copy_n(input, numSamples, outputs[0]);
            else std::fill_n(outputs[0], numSamples, 0.0f);
        }
        if (isBypassed()) return;

        auto end = mEnd.load(std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i) {
            mHistory[end].store(input ? input[i] : 0.0f, std::memory_order_relaxed);
            end = (end + 1) % mHistory.size();
        }
        mEnd.store(end, std::memory_order_release);
    }

    // The second half of the ring gives the audio thread room to write during a UI read.
    Trace snapshot() const {
        Trace trace;
        const auto start = mEnd.load(std::memory_order_acquire) + mHistory.size() - windowSize;
        for (size_t i = 0; i < trace.size(); ++i)
            trace[i] = mHistory[(start + i) % mHistory.size()].load(std::memory_order_relaxed);
        return trace;
    }

    int getNumParameters() const override { return 0; }
    void setParameter(int, float) override {}
    float getParameter(int) const override { return 0.0f; }
    std::string getParameterName(int) const override { return {}; }
    bool isBypassed() const override { return mBypassed.load(std::memory_order_relaxed); }
    void setBypass(bool bypassed) override {
        if (mBypassed.exchange(bypassed) != bypassed) reset();
    }
    std::string getIdentifier() const override { return "waveform"; }
    std::string getName() const override { return "Waveform"; }

private:
    static_assert(std::atomic<float>::is_always_lock_free);
    std::array<std::atomic<float>, windowSize * 2> mHistory{};
    std::atomic<size_t> mEnd{0};
    std::atomic<bool> mBypassed{false};
};
