#pragma once
#include "AudioEndpointSelector.h"

#include <juce_gui_basics/juce_gui_basics.h>
#include "guitarfx/NAMProcessor.h"
#include "guitarfx/WaveformProcessor.h"
#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

// Middle-button gestures belong to the workspace even when they start over a control.
template <typename Control>
class PatchControl : public Control {
public:
    using Control::Control;
    void mouseDown(const juce::MouseEvent& e) override {
        mPanning = e.mods.isMiddleButtonDown();
        if (!mPanning) Control::mouseDown(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!mPanning) Control::mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!std::exchange(mPanning, false)) Control::mouseUp(e);
    }

private:
    bool mPanning = false;
};

class ProcessorEditor : public juce::Component {
public:
    struct Actions {
        std::function<void()> beginParameter;
        std::function<void()> endParameter;
        std::function<void(int, float)> parameter;
        std::function<void(bool)> bypass;
        std::function<void(const std::string&)> asset;
        std::function<void()> folders;
        std::function<void()> reset;
    };

    ProcessorEditor(std::shared_ptr<Processor> processor, juce::AudioDeviceManager* devices, SineInput* sine, Actions actions)
        : mProcessor(std::move(processor)), mActions(std::move(actions)),
          mNAM(std::dynamic_pointer_cast<NAMProcessor>(mProcessor)),
          mWaveform(std::dynamic_pointer_cast<WaveformProcessor>(mProcessor)) {
        if (devices) {
            mRouting = std::make_unique<AudioEndpointSelector>(*devices, sine);
            addAndMakeVisible(*mRouting);
        }
        mBypass.setButtonText("Bypass");
        mBypass.setClickingTogglesState(true);
        mBypass.onClick = [this] { mActions.bypass(mBypass.getToggleState()); };
        addAndMakeVisible(mBypass);
        mReset.setButtonText("Reset");
        mReset.setName("Reset widget");
        mReset.setTooltip("Restore default parameters, bypass and asset");
        mReset.onClick = mActions.reset;
        addAndMakeVisible(mReset);
        const auto type = mProcessor->getIdentifier();

        if (mNAM) {
            mModels.setName("NAM model");
            mModels.setScrollWheelEnabled(false);
            mModels.onChange = [this] {
                const int item = mModels.getSelectedItemIndex();
                if (item >= 0 && static_cast<size_t>(item) < mFiles.size()) {
                    mAssetStatus.setText("Loading model...", juce::dontSendNotification);
                    mActions.asset(mFiles[static_cast<size_t>(item)].getFullPathName().toStdString());
                }
            };
            mAssetButton.setButtonText("Folders...");
            mAssetButton.onClick = mActions.folders;
            addAndMakeVisible(mModels);
        } else if (type == "cabinet") {
            mAssetButton.setButtonText("Load IR...");
            mAssetButton.onClick = [this] {
                mChooser = std::make_unique<juce::FileChooser>("Choose a cabinet IR", juce::File{}, "*.wav");
                mChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [owner = SafePointer<ProcessorEditor>(this)](const juce::FileChooser& chooser) {
                        auto* editor = owner.getComponent();
                        const auto file = chooser.getResult();
                        if (editor && file.existsAsFile()) {
                            editor->mActions.asset(file.getFullPathName().toStdString());
                            editor->refresh();
                        }
                    });
            };
        }
        mHasAsset = mNAM || type == "cabinet";
        if (mHasAsset) {
            addAndMakeVisible(mAssetButton);
            addAndMakeVisible(mAssetStatus);
        }

        for (int i = 0; i < mProcessor->getNumParameters(); ++i) {
            auto slider = std::make_unique<PatchControl<juce::Slider>>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
            const auto name = mProcessor->getParameterName(i);
            slider->setName(name);
            slider->setScrollWheelEnabled(false);
            slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 58, 22);
            if (type == "noise_gate") {
                if (i == 0) slider->setRange(-100, 0, 0.5);
                if (i == 1) slider->setRange(0.1, 100, 0.1);
                if (i == 2) slider->setRange(10, 1000, 1);
                if (i == 3) slider->setRange(0, 500, 1);
                slider->setTextValueSuffix(i == 0 ? " dB" : " ms");
            } else if (type == "eq") {
                if (i < 3) slider->setRange(-12, 12, 0.1);
                if (i == 3) slider->setRange(20, 500, 1);
                if (i == 4) slider->setRange(200, 5000, 1);
                if (i == 5) slider->setRange(2000, 20000, 1);
                slider->setTextValueSuffix(i < 3 ? " dB" : " Hz");
            } else {
                slider->setRange(-60, 24, 0.1);
                slider->setTextValueSuffix(" dB");
            }
            slider->onDragStart = mActions.beginParameter;
            slider->onDragEnd = mActions.endParameter;
            slider->onValueChange = [this, i, control = slider.get()] {
                mActions.parameter(i, static_cast<float>(control->getValue()));
            };
            auto label = std::make_unique<juce::Label>();
            label->setText(name, juce::dontSendNotification);
            label->setInterceptsMouseClicks(false, false);
            addAndMakeVisible(*label);
            addAndMakeVisible(*slider);
            mLabels.push_back(std::move(label));
            mSliders.push_back(std::move(slider));
        }
        refresh();
    }

    void setAppearance(float fontSize, juce::Colour highlight) {
        mHighlight = highlight;
        for (auto& label : mLabels) label->setFont(juce::Font(juce::FontOptions(fontSize - 1.0f)));
        mAssetStatus.setFont(juce::Font(juce::FontOptions(fontSize - 1.0f)));
        for (auto& slider : mSliders) slider->setColour(juce::Slider::trackColourId, highlight);
        repaint();
    }

    void refreshAudioDevices() { if (mRouting) mRouting->refresh(); }

    void setLevels(float left, float right = -1.0f) {
        if (!mRouting) return;
        mLeft = left;
        mRight = right;
        repaint(mMeterBounds);
    }

    // Keep controls at full size while the component clips the closing part of the card.
    void setCardBounds(juce::Rectangle<int> frame, juce::Rectangle<int> expanded) {
        const auto size = expanded.withZeroOrigin();
        const bool changed = size != mLayoutBounds;
        mLayoutBounds = size;
        if (changed && getWidth() == frame.getWidth() && getHeight() == frame.getHeight()) resized();
        setBounds(frame);
    }

    void setHorizontalLayout(bool horizontal) {
        if (mHorizontal == horizontal) return;
        mHorizontal = horizontal;
        resized();
    }

    void setNAMModels(const std::vector<juce::File>& files, bool scanning) {
        if (!mNAM) return;
        mFiles = files;
        mModels.clear(juce::dontSendNotification);
        mModels.setEnabled(!files.empty());
        const auto placeholder = files.empty() ? (scanning ? "Scanning folders..." : "No NAM models found") : "Choose a NAM model";
        mModels.setTextWhenNothingSelected(placeholder);
        for (size_t i = 0; i < files.size(); ++i) {
            const auto& file = files[i];
            const auto name = file.getFileName();
            const bool duplicate = (i > 0 && name.equalsIgnoreCase(files[i - 1].getFileName()))
                || (i + 1 < files.size() && name.equalsIgnoreCase(files[i + 1].getFileName()));
            mModels.addItem(duplicate ? name + " (" + file.getParentDirectory().getFullPathName() + ")" : name,
                            static_cast<int>(i + 1));
        }
        refreshAsset();
    }

    void refreshAsset() {
        if (mNAM) {
            const auto path = mNAM->getSetting("model_path");
            if (path.empty() || mNAM->getLoadStatus() == NAMProcessor::LoadStatus::failed) {
                mModels.setSelectedId(0, juce::dontSendNotification);
            } else {
                const auto file = juce::File::getCurrentWorkingDirectory().getChildFile(path);
                const auto it = std::find(mFiles.begin(), mFiles.end(), file);
                if (it != mFiles.end())
                    mModels.setSelectedItemIndex(static_cast<int>(it - mFiles.begin()), juce::dontSendNotification);
                else
                    mModels.setText(file.getFileName() + " (outside folders)", juce::dontSendNotification);
            }
            refreshNAMLoadStatus();
        } else if (mHasAsset) {
            const auto path = mProcessor->getSetting("ir_path");
            mAssetStatus.setText(path.empty() ? "No impulse response" :
                juce::File::getCurrentWorkingDirectory().getChildFile(path).getFileName(), juce::dontSendNotification);
        }
    }

    void refreshNAMLoadStatus() {
        if (!mNAM) return;
        juce::String status;
        const auto load = mNAM->getLoadStatus();
        if (load == NAMProcessor::LoadStatus::loading) status = "Loading model...";
        if (load == NAMProcessor::LoadStatus::failed) {
            const auto path = mNAM->getSetting("model_path");
            status = "Could not load " + juce::File::getCurrentWorkingDirectory().getChildFile(path).getFileName();
            if (status != mAssetStatus.getText()) mModels.setSelectedId(0, juce::dontSendNotification);
        }
        mAssetStatus.setText(status, juce::dontSendNotification);
    }

    void refresh() {
        mBypass.setToggleState(mProcessor->isBypassed(), juce::dontSendNotification);
        mBypass.setButtonText(mProcessor->isBypassed() ? "Bypassed" : "Bypass");
        for (size_t i = 0; i < mSliders.size(); ++i)
            mSliders[i]->setValue(mProcessor->getParameter(static_cast<int>(i)), juce::dontSendNotification);
        refreshAsset();
    }

    void resized() override {
        auto body = (mLayoutBounds.isEmpty() ? getLocalBounds() : mLayoutBounds).reduced(12, 6);
        auto header = mRouting && mHorizontal ? body.removeFromLeft(160) : body.removeFromTop(32);
        if (mRouting) header = mHorizontal ? header.removeFromBottom(27).withTrimmedRight(16) : body.removeFromTop(28);
        else header = header.reduced(0, 4);
        mBypass.setBounds(header.removeFromRight(72));
        header.removeFromRight(6);
        mReset.setBounds(header.removeFromRight(54));
        body.removeFromTop(mRouting && mHorizontal ? 5 : 6);
        if (mWaveform) {
            mMeterBounds = body;
            return;
        }
        if (mHasAsset) {
            auto row = body.removeFromTop(29);
            if (mHorizontal) {
                mAssetButton.setBounds(row.removeFromRight(86));
                row.removeFromRight(7);
                if (mNAM) mModels.setBounds(row);
                mAssetStatus.setBounds(mNAM ? body.removeFromTop(24) : row);
            } else {
                if (mNAM) mModels.setBounds(row);
                else mAssetStatus.setBounds(row);
                mAssetButton.setBounds(body.removeFromTop(27).withWidth(86));
                if (mNAM) mAssetStatus.setBounds(body.removeFromTop(21));
            }
        }
        if (mRouting && mHorizontal) {
            auto routing = body.removeFromLeft(std::min(324, body.getWidth() * 40 / 100));
            mRouting->setBounds(routing.withSizeKeepingCentre(routing.getWidth(), mRouting->preferredHeight(true)));
            body.removeFromLeft(12);
            mMeterBounds = body.removeFromRight(body.getWidth() * 42 / 100).reduced(12, 12);
            if (!mSliders.empty()) {
                auto row = body.withSizeKeepingCentre(body.getWidth(), 30);
                mLabels.front()->setBounds(row.removeFromLeft(42));
                mSliders.front()->setBounds(row);
            }
            return;
        }
        if (mRouting) {
            mRouting->setBounds(body.removeFromTop(mRouting->preferredHeight(false)));
            body.removeFromTop(5);
            auto controls = body.removeFromTop(34);
            if (!mSliders.empty()) {
                mLabels.front()->setBounds(controls.removeFromLeft(50));
                mSliders.front()->setBounds(controls);
            }
            mMeterBounds = body.reduced(5, 15);
            return;
        }
        if (mHorizontal && mSliders.size() > 1) {
            for (size_t i = 0; i < mSliders.size(); ++i) {
                auto column = body.removeFromLeft(body.getWidth() / static_cast<int>(mSliders.size() - i)).reduced(3, 0);
                mLabels[i]->setBounds(column.removeFromTop(25));
                mSliders[i]->setBounds(column.removeFromTop(26));
            }
            return;
        }
        const int rowHeight = mSliders.empty() ? 0 : std::min(34, body.getHeight() / static_cast<int>(mSliders.size()));
        for (size_t i = 0; i < mSliders.size(); ++i) {
            auto row = body.removeFromTop(rowHeight);
            mLabels[i]->setBounds(row.removeFromLeft(std::min(96, row.getWidth() * 39 / 100)));
            mSliders[i]->setBounds(row);
        }
    }

    void paint(juce::Graphics& g) override {
        if (mWaveform) {
            paintWaveform(g);
            return;
        }
        if (!mRouting) return;
        auto bars = mMeterBounds.toFloat();
        const int count = mRight < 0.0f ? 1 : 2;
        if (!mHorizontal) {
            auto scale = bars.removeFromRight(38);
            bars.removeFromRight(5);
            const auto barWidth = bars.getWidth() / static_cast<float>(count);
            for (int channel = 0; channel < count; ++channel) {
                auto bar = bars.removeFromLeft(barWidth).reduced(4, 0);
                const float peak = channel == 0 ? mLeft : mRight;
                const float fill = std::clamp((juce::Decibels::gainToDecibels(peak, -60.0f) + 60.0f) / 60.0f, 0.0f, 1.0f);
                g.setColour(findColour(juce::Slider::backgroundColourId));
                g.fillRoundedRectangle(bar, 5);
                g.setGradientFill({mHighlight.withAlpha(0.52f), bar.getBottomLeft(),
                    peak > 0.98f ? juce::Colour(0xfff39576) : mHighlight, bar.getTopLeft(), false});
                g.fillRoundedRectangle(bar.withTop(bar.getBottom() - bar.getHeight() * fill), 5);
            }
            g.setFont(juce::Font(juce::FontOptions(12.0f)));
            for (int db : {0, -6, -12, -18, -24, -36, -48, -60}) {
                const auto y = scale.getY() - scale.getHeight() * static_cast<float>(db) / 60.0f;
                g.setColour(juce::Colour(0x344c6c7d));
                g.drawHorizontalLine(juce::roundToInt(y), static_cast<float>(mMeterBounds.getX()), scale.getX() - 3);
                g.setColour(findColour(juce::Label::textColourId));
                g.drawText(juce::String(db), scale.withY(y - 9).withHeight(18), juce::Justification::centredRight);
            }
            return;
        }
        for (int channel = 0; channel < count; ++channel) {
            auto bar = bars.removeFromTop(mMeterBounds.toFloat().getHeight() / static_cast<float>(count)).reduced(0, 3);
            g.setColour(findColour(juce::Slider::backgroundColourId));
            g.fillRoundedRectangle(bar, 3);
            const float peak = channel == 0 ? mLeft : mRight;
            const float fill = std::clamp((20.0f * std::log10(std::max(peak, 0.001f)) + 60.0f) / 60.0f, 0.0f, 1.0f);
            g.setColour(peak > 0.98f ? juce::Colour(0xfff39576) : mHighlight);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * fill), 3);
        }
    }

private:
    void paintWaveform(juce::Graphics& g) const {
        if (mMeterBounds.isEmpty()) return;
        const auto bounds = mMeterBounds.toFloat();
        g.setColour(findColour(juce::Slider::backgroundColourId));
        g.fillRoundedRectangle(bounds, 5.0f);
        g.setColour(mHighlight.withAlpha(0.18f));
        for (int i = 1; i < 8; ++i) {
            const auto x = bounds.getX() + bounds.getWidth() * static_cast<float>(i) / 8.0f;
            g.drawVerticalLine(juce::roundToInt(x), bounds.getY(), bounds.getBottom());
        }
        g.drawHorizontalLine(mMeterBounds.getCentreY(), bounds.getX(), bounds.getRight());
        if (mWaveform->isBypassed()) return;

        const auto trace = mWaveform->snapshot();
        const int width = std::min(mMeterBounds.getWidth(), static_cast<int>(trace.size()));
        const float step = bounds.getWidth() / static_cast<float>(width);
        const auto y = [bounds](float sample) {
            return bounds.getCentreY() - std::clamp(sample, -1.0f, 1.0f) * (bounds.getHeight() * 0.5f - 2.0f);
        };
        // Keep both peaks in each pixel column so short transients stay visible.
        g.setColour(mHighlight);
        float previous = trace.front();
        for (int i = 0; i < width; ++i) {
            const auto first = trace.begin() + i * static_cast<int>(trace.size()) / width;
            const auto last = trace.begin() + (i + 1) * static_cast<int>(trace.size()) / width;
            const auto [low, high] = std::minmax_element(first, last);
            const float top = y(std::max(previous, *high));
            const float bottom = y(std::min(previous, *low));
            g.fillRect(bounds.getX() + step * static_cast<float>(i), top, step, bottom - top + 1.0f);
            previous = *(last - 1);
        }
    }

    std::shared_ptr<Processor> mProcessor;
    Actions mActions;
    std::shared_ptr<NAMProcessor> mNAM;
    std::shared_ptr<WaveformProcessor> mWaveform;
    std::unique_ptr<AudioEndpointSelector> mRouting;
    bool mHasAsset = false;
    bool mHorizontal = false;
    juce::Rectangle<int> mLayoutBounds;
    float mLeft = 0.0f;
    float mRight = -1.0f;
    juce::Colour mHighlight;
    juce::Rectangle<int> mMeterBounds;
    PatchControl<juce::TextButton> mBypass, mReset;
    PatchControl<juce::ComboBox> mModels;
    PatchControl<juce::TextButton> mAssetButton;
    juce::Label mAssetStatus;
    std::vector<juce::File> mFiles;
    std::vector<std::unique_ptr<juce::Slider>> mSliders;
    std::vector<std::unique_ptr<juce::Label>> mLabels;
    std::unique_ptr<juce::FileChooser> mChooser;
};
