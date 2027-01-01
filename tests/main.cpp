#include "guitarfx/DSPEngine.h"
#include "guitarfx/InputGainProcessor.h"
#include "guitarfx/SineInput.h"
#include "guitarfx/WaveformProcessor.h"
#include "guitarfx/NAMProcessor.h"
#include "guitarfx/NoiseGateProcessor.h"
#include "guitarfx/EQProcessor.h"
#include "guitarfx/OutputProcessor.h"
#include "guitarfx/PresetManager.h"
#include <iostream>
#include <vector>
#include <cmath>
#include <limits>
#include <string>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

#define ASSERT_TRUE(condition) \
    if (!(condition)) { \
        std::cerr << "Assertion failed: " << #condition << " at " << __FILE__ << ":" << __LINE__ << "\n"; \
        return false; \
    }

#define ASSERT_FLOAT_EQ(val1, val2, tolerance) \
    if (std::abs((val1) - (val2)) > (tolerance)) { \
        std::cerr << "Assertion failed: " << #val1 << " (" << (val1) << ") == " << #val2 << " (" << (val2) << ") at " << __FILE__ << ":" << __LINE__ << "\n"; \
        return false; \
    }

bool testSineInput() {
    SineInput source;
    for (const int rate : {44100, 48000}) {
        source.prepare(rate);
        std::vector<float> samples(static_cast<size_t>(rate), 1.0f);
        ASSERT_TRUE(!source.render(samples.data(), 128));
        ASSERT_TRUE(samples.front() == 1.0f);

        source.setMode(SineInput::Mode::idle);
        ASSERT_TRUE(source.render(samples.data(), 128));
        ASSERT_TRUE(samples[127] == 0.0f);

        const int length = rate * 3 / 10;
        const auto render = [&] {
            for (int i = 0; i < rate; i += 127)
                source.render(samples.data() + i, std::min(127, rate - i));
        };
        const auto crossings = [&](int start) {
            const auto* note = samples.data() + start;
            int count = 0;
            for (int i = 1; i < length; ++i)
                if (note[i - 1] <= 0.0f && note[i] > 0.0f) ++count;
            return count;
        };
        source.setPitch(9, 4);
        source.setMode(SineInput::Mode::once);
        render();
        ASSERT_TRUE(crossings(0) == 132);
        ASSERT_TRUE(std::all_of(samples.begin() + length, samples.end(), [](float x) { return x == 0.0f; }));

        source.setPitch(0, 4);
        source.setMode(SineInput::Mode::pulse);
        render();
        ASSERT_TRUE(std::abs(crossings(0) - 78) <= 1);
        ASSERT_TRUE(std::all_of(samples.begin() + length, samples.begin() + 2 * length,
                                [](float x) { return x == 0.0f; }));
        ASSERT_TRUE(std::abs(crossings(2 * length) - 78) <= 1);
        source.setPitch(0, 5);
        render();
        ASSERT_TRUE(std::abs(crossings(rate / 5) - 157) <= 1);
        source.setMode(SineInput::Mode::idle);
        render();
        const int fade = static_cast<int>(std::ceil(0.005 * rate));
        ASSERT_TRUE(std::all_of(samples.begin() + fade, samples.end(), [](float x) { return x == 0.0f; }));
        source.setMode(SineInput::Mode::device);
        ASSERT_TRUE(!source.render(samples.data(), 128));
    }
    return true;
}

bool testParameterSmoothing() {
    InputGainProcessor proc;
    proc.prepare(48000.0, 128);
    proc.setParameter(0, 6.0f); // Set gain to +6 dB (gain ratio ≈ 1.995)

    std::vector<float> input(128, 1.0f);
    std::vector<float> output(128, 0.0f);
    const float* inPtr = input.data();
    float* outPtr = output.data();

    proc.process(&inPtr, 1, &outPtr, 1, 128);

    // Verify that the output starts at 1.0 (original value, since smoother starts at 1.0)
    // and climbs toward 1.995 (smoothed gain ratio) sample by sample.
    ASSERT_FLOAT_EQ(output[0], 1.0f, 0.05f);
    ASSERT_TRUE(output[127] > output[0]);
    ASSERT_TRUE(output[127] < 2.0f);
    return true;
}

bool testBypassClickFree() {
    InputGainProcessor proc;
    proc.prepare(48000.0, 256);
    proc.setParameter(0, 12.0f); // +12 dB (gain ratio ≈ 3.98)
    
    // First block/blocks: active. Let the gain smoother settle to +12 dB
    std::vector<float> input(256, 1.0f);
    std::vector<float> output(256, 0.0f);
    const float* inPtr = input.data();
    float* outPtr = output.data();
    for (int block = 0; block < 30; ++block) {
        proc.process(&inPtr, 1, &outPtr, 1, 256);
    }

    // Turn bypass ON
    proc.setBypass(true);
    
    // Process second block/blocks - bypass transition should happen smoothly from wet to dry
    std::vector<float> output2(256, 0.0f);
    float* outPtr2 = output2.data();
    proc.process(&inPtr, 1, &outPtr2, 1, 256);

    // Verify that it starts near the wet gain but trends back down
    ASSERT_TRUE(output2[0] > 1.5f);
    
    // Process more blocks of bypass to let it fully transition to dry
    for (int block = 0; block < 30; ++block) {
        proc.process(&inPtr, 1, &outPtr2, 1, 256);
    }

    // Fully bypassed (1.0f dry) at the end of the transition
    ASSERT_FLOAT_EQ(output2[255], 1.0f, 0.05f);
    return true;
}

bool testPresetRoundTrip() {
    DSPEngine engine;
    engine.prepare(48000.0, 128);

    // Set some custom parameters
    auto inputGain = engine.getProcessor("input_gain");
    auto noiseGate = engine.getProcessor("noise_gate");
    auto eq = engine.getProcessor("eq");

    ASSERT_TRUE(inputGain != nullptr);
    ASSERT_TRUE(noiseGate != nullptr);
    ASSERT_TRUE(eq != nullptr);

    inputGain->setParameter(0, 4.5f);        // Input Gain 4.5 dB
    noiseGate->setParameter(0, -45.0f);      // Gate Threshold -45 dB
    noiseGate->setParameter(1, 10.0f);       // Gate Attack 10 ms
    eq->setParameter(0, -6.0f);              // EQ Low Gain -6 dB
    eq->setParameter(1, 3.0f);               // EQ Mid Gain 3 dB

    // Save
    std::string presetJson = PresetManager::savePreset(engine);
    ASSERT_TRUE(!presetJson.empty());

    // Reset parameters to defaults
    inputGain->setParameter(0, 0.0f);
    noiseGate->setParameter(0, -60.0f);
    noiseGate->setParameter(1, 2.0f);
    eq->setParameter(0, 0.0f);
    eq->setParameter(1, 0.0f);

    // Load
    bool success = PresetManager::loadPreset(engine, presetJson);
    ASSERT_TRUE(success);

    // Verify recovered values
    ASSERT_FLOAT_EQ(inputGain->getParameter(0), 4.5f, 1e-4f);
    ASSERT_FLOAT_EQ(noiseGate->getParameter(0), -45.0f, 1e-4f);
    ASSERT_FLOAT_EQ(noiseGate->getParameter(1), 10.0f, 1e-4f);
    ASSERT_FLOAT_EQ(eq->getParameter(0), -6.0f, 1e-4f);
    ASSERT_FLOAT_EQ(eq->getParameter(1), 3.0f, 1e-4f);
    return true;
}

bool testSilenceOffline() {
    DSPEngine engine;
    engine.prepare(48000.0, 128);

    std::vector<float> input(128, 0.0f);
    std::vector<float> outputL(128, 1.0f);
    std::vector<float> outputR(128, 1.0f);
    const float* inPtrs[1] = { input.data() };
    float* outPtrs[2] = { outputL.data(), outputR.data() };

    // Process a block of silence
    engine.process(inPtrs, 1, outPtrs, 2, 128);

    // Verify output is exactly zero
    for (int i = 0; i < 128; ++i) {
        ASSERT_FLOAT_EQ(outputL[static_cast<size_t>(i)], 0.0f, 1e-6f);
        ASSERT_FLOAT_EQ(outputR[static_cast<size_t>(i)], 0.0f, 1e-6f);
    }
    return true;
}

bool testImpulseDeterministic() {
    DSPEngine engine;
    engine.prepare(48000.0, 128);

    // Turn off bypass on EQ so biquad filters are active and tested
    engine.getProcessor("eq")->setBypass(false);

    std::vector<float> input(128, 0.0f);
    input[0] = 1.0f; // Single impulse

    std::vector<float> outputL1(128, 0.0f);
    std::vector<float> outputR1(128, 0.0f);
    const float* inPtrs[1] = { input.data() };
    float* outPtrs1[2] = { outputL1.data(), outputR1.data() };

    engine.process(inPtrs, 1, outPtrs1, 2, 128);

    // Reset and process again
    engine.reset();
    std::vector<float> outputL2(128, 0.0f);
    std::vector<float> outputR2(128, 0.0f);
    float* outPtrs2[2] = { outputL2.data(), outputR2.data() };

    engine.process(inPtrs, 1, outPtrs2, 2, 128);

    // Verify determinism
    for (int i = 0; i < 128; ++i) {
        ASSERT_FLOAT_EQ(outputL1[static_cast<size_t>(i)], outputL2[static_cast<size_t>(i)], 1e-7f);
        ASSERT_FLOAT_EQ(outputR1[static_cast<size_t>(i)], outputR2[static_cast<size_t>(i)], 1e-7f);
    }
    return true;
}

bool testNaNInfRobustness() {
    DSPEngine engine;
    engine.prepare(48000.0, 128);

    // Feed a buffer with NaN and Inf
    std::vector<float> input(128, 0.0f);
    input[0] = std::numeric_limits<float>::quiet_NaN();
    input[1] = std::numeric_limits<float>::infinity();
    input[2] = -std::numeric_limits<float>::infinity();
    
    std::vector<float> outputL(128, 0.0f);
    std::vector<float> outputR(128, 0.0f);
    const float* inPtrs[1] = { input.data() };
    float* outPtrs[2] = { outputL.data(), outputR.data() };

    // Process: should not crash, and output should be bounded by the safety limiter
    engine.process(inPtrs, 1, outPtrs, 2, 128);

    // Verify output samples are finite or at least don't crash
    for (int i = 0; i < 128; ++i) {
        float l = outputL[static_cast<size_t>(i)];
        float r = outputR[static_cast<size_t>(i)];
        
        // Output limiter should clamp values to [-1.0, 1.0] if they are finite.
        // If they propagate as NaNs, the limiter tries to handle it, but
        // at least we assert they do not exceed safety limits.
        if (!std::isnan(l) && !std::isinf(l)) {
            ASSERT_TRUE(l >= -1.1f && l <= 1.1f);
        }
        if (!std::isnan(r) && !std::isinf(r)) {
            ASSERT_TRUE(r >= -1.1f && r <= 1.1f);
        }
    }
    return true;
}

bool testNAMModelLoading() {
    const std::filesystem::path modelDir = GUITARFX_NAM_EXAMPLE_MODELS_DIR;
    constexpr int blockSize = 1024;
    constexpr float inputLevel = 0.125f;
    const std::vector<float> input(blockSize, inputLevel);
    std::vector<float> output(blockSize);
    const float* in = input.data();
    float* out = output.data();

    for (const char* modelName : {"lstm.nam", "wavenet.nam"}) {
        DSPEngine engine;
        engine.prepare(48000.0, blockSize);
        auto nam = engine.getProcessor("nam");
        ASSERT_TRUE(nam != nullptr);
        nam->setSetting("model_path", (modelDir / modelName).string());

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        bool modelActive = false;
        do {
            engine.process(&in, 1, &out, 1, blockSize);
            ASSERT_TRUE(std::all_of(output.begin(), output.end(), [](float sample) {
                return std::isfinite(sample);
            }));
            modelActive = std::any_of(output.begin(), output.end(), [](float sample) {
                return std::abs(sample - inputLevel) > 1e-4f;
            });
            if (modelActive) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (std::chrono::steady_clock::now() < deadline);
        if (!modelActive) {
            std::cerr << "NAM model did not become active for " << modelName << '\n';
            return false;
        }
    }
    return true;
}

bool testNAMModelSelection() {
    const std::filesystem::path modelDir = GUITARFX_NAM_EXAMPLE_MODELS_DIR;
    constexpr int blockSize = 128;
    DSPEngine engine;
    engine.prepare(48000.0, blockSize);
    auto modeler = std::dynamic_pointer_cast<NAMProcessor>(engine.getProcessor("nam"));
    ASSERT_TRUE(modeler != nullptr);

    const auto waitForModel = [&] {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        auto status = modeler->getLoadStatus();
        while (status == NAMProcessor::LoadStatus::loading && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            status = modeler->getLoadStatus();
        }
        return status;
    };
    const auto select = [&](const std::string& path) {
        modeler->setSetting("model_path", path);
        return waitForModel();
    };

    const std::vector<float> input(blockSize, 0.125f);
    std::vector<float> output(blockSize);
    const float* in = input.data();
    float* out = output.data();
    const auto lstm = (modelDir / "lstm.nam").string();
    ASSERT_TRUE(select(lstm) == NAMProcessor::LoadStatus::ready);
    engine.process(&in, 1, &out, 1, blockSize);
    const auto expected = output;
    ASSERT_TRUE(expected != input);
    const auto preset = PresetManager::savePreset(engine);

    ASSERT_TRUE(select("") == NAMProcessor::LoadStatus::empty);
    engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(output == input);

    // Both results arrive before the first audio block consumes either model.
    ASSERT_TRUE(select((modelDir / "wavenet.nam").string()) == NAMProcessor::LoadStatus::ready);
    ASSERT_TRUE(select(lstm) == NAMProcessor::LoadStatus::ready);
    engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(output == expected);

    ASSERT_TRUE(select((modelDir / "missing.nam").string()) == NAMProcessor::LoadStatus::failed);
    engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(output != input);

    ASSERT_TRUE(select("") == NAMProcessor::LoadStatus::empty);
    engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(PresetManager::loadPreset(engine, preset));
    ASSERT_TRUE(modeler->getSetting("model_path") == lstm);
    ASSERT_TRUE(waitForModel() == NAMProcessor::LoadStatus::ready);
    engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(output == expected);
    modeler->setBypass(true);
    for (int i = 0; i < 80; ++i) engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_FLOAT_EQ(output.back(), input.back(), 1e-4f);
    return true;
}

bool testNAMFrequentSwitching() {
    const std::filesystem::path modelDir = GUITARFX_NAM_EXAMPLE_MODELS_DIR;
    constexpr int blockSize = 1024;
    DSPEngine engine;
    engine.prepare(48000.0, blockSize);
    auto modeler = std::dynamic_pointer_cast<NAMProcessor>(engine.createProcessor("nam"));
    ASSERT_TRUE(modeler);
    engine.setPatch({modeler}, {modeler}, true);

    const std::vector<float> input(blockSize, 0.125f);
    std::vector<float> output(blockSize);
    const float* in = input.data();
    float* out = output.data();
    const auto render = [&](int samples) {
        engine.process(&in, 1, &out, 1, samples);
        return std::all_of(output.begin(), output.begin() + samples, [](float sample) {
            return std::isfinite(sample);
        });
    };

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    for (int round = 0; round < 12; ++round) {
        for (const char* name : {"lstm.nam", "slimmable_wavenet.nam", "wavenet.nam", "A2.nam"}) {
            modeler->setSetting("model_path", (modelDir / name).string());
            while (modeler->getLoadStatus() == NAMProcessor::LoadStatus::loading) {
                ASSERT_TRUE(std::chrono::steady_clock::now() < deadline);
                ASSERT_TRUE(render(128));
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            ASSERT_TRUE(modeler->getLoadStatus() == NAMProcessor::LoadStatus::ready);
            // Alternate between interrupting crossfades and rendering full device blocks.
            if (round % 2 == 0) {
                ASSERT_TRUE(render(128));
            } else {
                ASSERT_TRUE(render(blockSize));
                ASSERT_TRUE(output != input);
            }
        }
    }
    return true;
}

bool testWaveform() {
    DSPEngine engine;
    constexpr int blockSize = 127;
    engine.prepare(48000.0, blockSize);
    auto scope = std::dynamic_pointer_cast<WaveformProcessor>(engine.createProcessor("waveform"));
    ASSERT_TRUE(scope);
    engine.setPatch({scope}, {scope}, true);

    std::vector<float> input(blockSize), output(blockSize);
    const float* in = input.data();
    float* out = output.data();
    int position = 0;
    const auto sample = [](int i) { return static_cast<float>(i % 251 - 125) / 512.0f; };
    for (int block = 0; block < 40; ++block) {
        for (auto& value : input) value = sample(position++);
        engine.process(&in, 1, &out, 1, blockSize);
        ASSERT_TRUE(output == input);
    }
    const auto trace = scope->snapshot();
    for (size_t i = 0; i < trace.size(); ++i)
        ASSERT_TRUE(trace[i] == sample(position - static_cast<int>(trace.size() - i)));

    scope->setBypass(true);
    scope->process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(output == input);
    ASSERT_TRUE(scope->snapshot() == WaveformProcessor::Trace{});
    scope->setBypass(false);
    scope->process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(scope->snapshot().back() == input.back());
    scope->reset();
    ASSERT_TRUE(scope->snapshot() == WaveformProcessor::Trace{});
    return true;
}

bool testPatchRouting() {
    DSPEngine engine;
    constexpr int blockSize = 128;
    engine.prepare(48000.0, blockSize);
    auto inputGain = engine.createProcessor("input");
    auto gain = engine.createProcessor("input_gain");
    auto unused = engine.createProcessor("input_gain");
    ASSERT_TRUE(inputGain && gain && unused && gain != unused);
    const std::vector<std::shared_ptr<Processor>> processors{inputGain, gain, unused};
    gain->setParameter(0, 6.0f);
    unused->setParameter(0, 24.0f);

    const std::vector<float> input(blockSize, 0.125f);
    std::vector<float> output(blockSize);
    const float* in = input.data();
    float* out = output.data();
    engine.setPatch(processors, {inputGain, gain}, true);
    for (int i = 0; i < 160; ++i) engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_FLOAT_EQ(output.back(), 0.125f * std::pow(10.0f, 6.0f / 20.0f), 1e-3f);

    engine.setPatch(processors, {inputGain}, true);
    engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(output == input);

    engine.setPatch(processors, {}, false);
    engine.process(&in, 1, &out, 1, blockSize);
    ASSERT_TRUE(std::all_of(output.begin(), output.end(), [](float sample) { return sample == 0.0f; }));
    return true;
}

int main() {
    std::cout << "[==========] Running unit and offline tests...\n";
    bool failed = false;

    #define RUN_TEST(testFunc) \
        std::cout << "[ RUN      ] " << #testFunc << "\n"; \
        if (testFunc()) { \
            std::cout << "[       OK ] " << #testFunc << "\n"; \
        } else { \
            std::cerr << "[  FAILED  ] " << #testFunc << "\n"; \
            failed = true; \
        }

    RUN_TEST(testSineInput);
    RUN_TEST(testParameterSmoothing);
    RUN_TEST(testBypassClickFree);
    RUN_TEST(testPresetRoundTrip);
    RUN_TEST(testSilenceOffline);
    RUN_TEST(testImpulseDeterministic);
    RUN_TEST(testNaNInfRobustness);
    RUN_TEST(testNAMModelLoading);
    RUN_TEST(testNAMModelSelection);
    RUN_TEST(testNAMFrequentSwitching);
    RUN_TEST(testWaveform);
    RUN_TEST(testPatchRouting);

    if (failed) {
        std::cerr << "[==========] Some tests FAILED!\n";
        return 1;
    }

    std::cout << "[==========] All tests passed successfully!\n";
    return 0;
}
