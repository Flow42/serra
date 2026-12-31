#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <numbers>

class SineInput {
public:
    enum class Mode { device, idle, once, pulse };

    void setMode(Mode mode) { mMode.store(mode); }
    Mode mode() const { return mMode.load(); }
    void setPitch(int note, int octave) { mPitch.store(12 * (octave + 1) + note); }

    void prepare(double sampleRate) {
        mSampleRate = sampleRate;
        mLength = static_cast<int>(std::round(0.3 * sampleRate));
        mFade = std::max(1, static_cast<int>(std::round(0.005 * sampleRate)));
        mPosition = mLength;
        mPhase = 0.0;
        mPulsing = false;
    }

    // Called once per audio block. Return false to use the physical input.
    bool render(float* samples, int count) {
        auto current = mode();
        if (current == Mode::device) {
            mPosition = mLength;
            mPulsing = false;
            return false;
        }

        // Consume a trigger without overwriting a concurrent stop or source change.
        if (current == Mode::once) {
            if (mMode.compare_exchange_strong(current, Mode::idle)) mPosition = 0;
        }
        if (current == Mode::pulse && !mPulsing) mPosition = 0;
        if (current == Mode::idle && mPulsing) mPosition = std::max(mPosition, mLength - mFade);
        mPulsing = current == Mode::pulse;

        if (!mPulsing && mPosition >= mLength) {
            std::fill_n(samples, count, 0.0f);
            return true;
        }

        const double frequency = 440.0 * std::exp2((mPitch.load() - 69) / 12.0);
        constexpr double cycle = 2.0 * std::numbers::pi;
        const double step = cycle * frequency / mSampleRate;
        for (int i = 0; i < count; ++i) {
            samples[i] = 0.0f;
            if (mPosition < mLength) {
                const int ramp = std::min({mPosition, mLength - mPosition, mFade});
                const float envelope = static_cast<float>(ramp) / static_cast<float>(mFade);
                samples[i] = 0.125f * envelope * static_cast<float>(std::sin(mPhase));
                mPhase += step;
                if (mPhase >= cycle) mPhase -= cycle;
            }
            ++mPosition;
            if (mPulsing && mPosition == 2 * mLength) mPosition = 0;
        }
        return true;
    }

private:
    std::atomic<Mode> mMode{Mode::device};
    std::atomic<int> mPitch{69};
    double mSampleRate = 48000.0;
    double mPhase = 0.0;
    int mLength = 14400;
    int mFade = 240;
    int mPosition = mLength;
    bool mPulsing = false;
};
