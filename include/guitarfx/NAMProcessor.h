#pragma once
#include "guitarfx/Processor.h"
#include "guitarfx/ParameterSmoother.h"
#include "guitarfx/AsyncAssetLoader.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>
#include <string>

class NAMProcessor : public Processor {
public:
    enum class LoadStatus { empty, loading, ready, failed };

    NAMProcessor(std::shared_ptr<AsyncAssetLoader> loader);
    ~NAMProcessor() override;

    void prepare(double sampleRate, int maxBlockSize) override;
    void process(const float* const* inputChannels, int numInputChannels,
                 float* const* outputChannels, int numOutputChannels,
                 int numSamples) override;
    void reset() override;

    void setParameter(int index, float value) override;
    float getParameter(int index) const override;
    std::string getParameterName(int index) const override;
    int getNumParameters() const override;

    void setSetting(std::string_view key, std::string_view value) override;
    std::string getSetting(std::string_view key) const override;
    LoadStatus getLoadStatus() const { return mLoad->status.load(); }

    bool isBypassed() const override { return mBypassed; }
    void setBypass(bool bypassed) override { mBypassed = bypassed; }

    std::string getIdentifier() const override { return "nam"; }
    std::string getName() const override { return "Neural Amp Modeler"; }

private:
    struct ModelLoad {
        ~ModelLoad() { delete pending.load(); }
        std::mutex mutex;
        std::uint64_t request = 0;
        std::atomic<NAMModelChange*> pending{nullptr};
        std::atomic<LoadStatus> status{LoadStatus::empty};
    };

    std::shared_ptr<AsyncAssetLoader> mLoader;
    std::atomic<bool> mBypassed{false};

    std::unique_ptr<NAMModelChange> mCurrentModel;
    std::unique_ptr<NAMModelChange> mNewModel;
    std::shared_ptr<ModelLoad> mLoad = std::make_shared<ModelLoad>();

    std::string mModelPath;

    int mCrossfadeDurationSamples = 512;
    int mCrossfadeCounter = 0;

    std::vector<float> mCurrentModelBuffer;
    std::vector<float> mNewModelBuffer;

    std::atomic<double> mSampleRate{48000.0};
    int mMaxBlockSize = 512;

    ParameterSmoother mBypassSmoother;
};
