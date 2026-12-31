#pragma once

#include "guitarfx/SineInput.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

// Both docks and the full audio settings dialog edit the same live device setup.
class AudioEndpointSelector : public juce::Component, private juce::ChangeListener {
public:
    AudioEndpointSelector(juce::AudioDeviceManager& manager, SineInput* sine)
        : mManager(manager), mSine(sine) {
        const bool input = sine != nullptr;
        mDeviceLabel.setText(input ? "Source" : "Device", juce::dontSendNotification);
        addAndMakeVisible(mDeviceLabel);
        mDevice.setName(input ? "Input source" : "Output device");
        mDevice.setScrollWheelEnabled(false);
        mDevice.onChange = [this] { chooseDevice(); };
        addAndMakeVisible(mDevice);
        if (input) {
            mChannelLabel.setText("Channel", juce::dontSendNotification);
            addAndMakeVisible(mChannelLabel);
            mChannel.setName("Input channel");
            mChannel.setScrollWheelEnabled(false);
            mChannel.onChange = [this] {
                const auto index = mChannel.getSelectedItemIndex();
                if (index < 0) return;
                auto setup = mManager.getAudioDeviceSetup();
                setup.useDefaultInputChannels = false;
                setup.inputChannels.clear();
                setup.inputChannels.setBit(index);
                apply(setup);
            };
            addAndMakeVisible(mChannel);
            mNote.addItemList({"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}, 1);
            for (int octave = 0; octave <= 8; ++octave) mOctave.addItem(juce::String(octave), octave + 1);
            mNote.setName("Note");
            mOctave.setName("Octave");
            mNote.setSelectedItemIndex(9, juce::dontSendNotification);
            mOctave.setSelectedItemIndex(4, juce::dontSendNotification);
            for (auto* box : {&mNote, &mOctave}) {
                box->setScrollWheelEnabled(false);
                box->setTooltip(box->getName());
                box->onChange = [this] {
                    mSine->setPitch(mNote.getSelectedItemIndex(), mOctave.getSelectedItemIndex());
                };
                addChildComponent(*box);
            }
            mPlay.setTooltip("Play one short note");
            mPlay.onClick = [this] { setPlayback(SineInput::Mode::once); };
            mPulse.setTooltip("Repeat the note until stopped");
            mPulse.onClick = [this] {
                setPlayback(mPulse.getToggleState() ? SineInput::Mode::idle : SineInput::Mode::pulse);
            };
            addChildComponent(mPlay);
            addChildComponent(mPulse);
        }
        mManager.addChangeListener(this);
        refresh();
    }

    ~AudioEndpointSelector() override {
        mManager.removeChangeListener(this);
        if (mSine) mSine->setMode(SineInput::Mode::device);
    }

    void refresh() {
        auto* type = mManager.getCurrentDeviceTypeObject();
        const auto setup = mManager.getAudioDeviceSetup();
        auto devices = type ? type->getDeviceNames(mSine != nullptr) : juce::StringArray{};
        if (mSine) {
            const bool generating = mSine->mode() != SineInput::Mode::device;
            if (devices.isEmpty()) devices.add("Audio input");
            devices.insert(0, "Sine wave");
            populate(mDevice, devices, generating ? 0 : devices.indexOf(setup.inputDeviceName),
                     "Select input", "No inputs");
            mChannel.setVisible(!generating);
            mChannelLabel.setText(generating ? "Note" : "Channel", juce::dontSendNotification);
            mNote.setVisible(generating);
            mOctave.setVisible(generating);
            mPlay.setVisible(generating);
            mPulse.setVisible(generating);
            if (generating) return;
            auto* active = mManager.getCurrentAudioDevice();
            const auto channels = active ? active->getInputChannelNames() : juce::StringArray{};
            populate(mChannel, channels, setup.inputChannels.findNextSetBit(0), "Select channel", "No channels");
        } else {
            populate(mDevice, devices, devices.indexOf(setup.outputDeviceName), "Select output", "No outputs");
        }
    }

    int preferredHeight(bool horizontal) const {
        if (!mSine) return 28;
        return mPlay.isVisible() && !horizontal ? 92 : 60;
    }

    void resized() override {
        auto row = getLocalBounds();
        if (mPlay.isVisible()) {
            if (getHeight() > 60) {
                auto buttons = row.removeFromBottom(32).withTrimmedTop(4);
                mPlay.setBounds(buttons.removeFromLeft(buttons.getWidth() / 2 - 2));
                mPulse.setBounds(buttons.withTrimmedLeft(4));
            } else {
                auto buttons = row.removeFromRight(76).withTrimmedLeft(4);
                mPlay.setBounds(buttons.removeFromTop(28));
                mPulse.setBounds(buttons.removeFromBottom(28));
            }
        }
        if (mSine) {
            auto channel = row.removeFromBottom((row.getHeight() - 4) / 2);
            mChannelLabel.setBounds(channel.removeFromLeft(57));
            mChannel.setBounds(channel);
            mNote.setBounds(channel.removeFromLeft(channel.getWidth() / 2 + 4));
            mOctave.setBounds(channel.withTrimmedLeft(4));
            row.removeFromBottom(4);
        }
        mDeviceLabel.setBounds(row.removeFromLeft(57));
        mDevice.setBounds(row);
    }

private:
    static void populate(juce::ComboBox& box, const juce::StringArray& names, int index,
                         const char* prompt, const char* unavailable) {
        box.clear(juce::dontSendNotification);
        box.addItemList(names, 1);
        box.setTextWhenNothingSelected(names.isEmpty() ? unavailable : prompt);
        box.setEnabled(!names.isEmpty());
        box.setSelectedItemIndex(index, juce::dontSendNotification);
        box.setTooltip(box.getName() + (index >= 0 ? ": " + names[index] : juce::String{}));
    }

    void setPlayback(SineInput::Mode mode) {
        mSine->setMode(mode);
        const bool pulsing = mode == SineInput::Mode::pulse;
        mPulse.setToggleState(pulsing, juce::dontSendNotification);
        mPulse.setButtonText(pulsing ? "Stop" : "Pulse");
    }

    void chooseDevice() {
        const auto name = mDevice.getText();
        if (mDevice.getSelectedItemIndex() < 0 || name.isEmpty()) return;
        if (mSine) {
            const bool generate = mDevice.getSelectedItemIndex() == 0;
            setPlayback(generate ? SineInput::Mode::idle : SineInput::Mode::device);
            refresh();
            if (auto* parent = getParentComponent()) parent->resized();
            resized();
            if (generate || name == mManager.getAudioDeviceSetup().inputDeviceName) return;
        }
        auto* type = mManager.getCurrentDeviceTypeObject();
        if (!type || (mSine && !type->getDeviceNames(true).contains(name))) return;
        auto setup = mManager.getAudioDeviceSetup();
        if (mSine || !type->hasSeparateInputsAndOutputs()) {
            setup.inputDeviceName = name;
            setup.useDefaultInputChannels = true;
        }
        if (!mSine || !type->hasSeparateInputsAndOutputs()) {
            setup.outputDeviceName = name;
            setup.useDefaultOutputChannels = true;
        }
        apply(setup);
    }

    void apply(const juce::AudioDeviceManager::AudioDeviceSetup& setup) {
        const auto previous = mManager.getAudioDeviceSetup();
        auto error = mManager.setAudioDeviceSetup(setup, true);
        if (error.isNotEmpty()) {
            const auto recovery = mManager.setAudioDeviceSetup(previous, true);
            if (recovery.isNotEmpty()) error += "\nCould not restore the previous device. " + recovery;
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                                   "Audio device unavailable", error, {}, this);
        }
        refresh();
    }

    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }

    juce::AudioDeviceManager& mManager;
    SineInput* const mSine;
    juce::Label mDeviceLabel, mChannelLabel;
    juce::ComboBox mDevice, mChannel;
    juce::ComboBox mNote, mOctave;
    juce::TextButton mPlay{"Play"}, mPulse{"Pulse"};
};
