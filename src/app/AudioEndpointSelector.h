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
        mDeviceLabel.setText("Device", juce::dontSendNotification);
        addAndMakeVisible(mDeviceLabel);
        mDevice.setName(input ? "Input device" : "Output device");
        mDevice.setScrollWheelEnabled(false);
        mDevice.onChange = [this] { chooseDevice(); };
        addAndMakeVisible(mDevice);
        if (input) {
            mGenerator.setTooltip("Use the sine generator instead of live input");
            mGenerator.onClick = [this] {
                setPlayback(mGenerator.getToggleState() ? SineInput::Mode::idle : SineInput::Mode::device);
                refresh();
                resized();
            };
            addAndMakeVisible(mGenerator);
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
            mGenerator.setToggleState(generating, juce::dontSendNotification);
            mDeviceLabel.setText(generating ? "Note" : "Device", juce::dontSendNotification);
            mDevice.setVisible(!generating);
            mChannel.setVisible(!generating);
            mChannelLabel.setVisible(!generating);
            mNote.setVisible(generating);
            mOctave.setVisible(generating);
            mPlay.setVisible(generating);
            mPulse.setVisible(generating);
            if (generating) return;
            populate(mDevice, devices, devices.indexOf(setup.inputDeviceName), "Select input", "No inputs",
                     type && type->getTypeName() == "ALSA");
            auto* active = mManager.getCurrentAudioDevice();
            const auto channels = active ? active->getInputChannelNames() : juce::StringArray{};
            populate(mChannel, channels, setup.inputChannels.findNextSetBit(0), "Select channel", "No channels");
        } else {
            populate(mDevice, devices, devices.indexOf(setup.outputDeviceName), "Select output", "No outputs");
        }
    }

    int preferredHeight(bool horizontal) const {
        if (!mSine) return 28;
        return horizontal ? 60 : 92;
    }

    void resized() override {
        auto row = getLocalBounds();
        if (mSine) {
            const bool compact = getHeight() <= 60;
            mGenerator.setButtonText(compact ? "Sine" : "Sine generator");
            if (!compact) mGenerator.setBounds(row.removeFromTop(32).withTrimmedBottom(4));
            auto second = row.removeFromBottom(28);
            if (compact) mGenerator.setBounds(second.removeFromRight(68).withTrimmedLeft(4));
            if (mGenerator.getToggleState()) {
                mPlay.setBounds(second.removeFromLeft(second.getWidth() / 2 - 2));
                mPulse.setBounds(second.withTrimmedLeft(4));
            } else {
                mChannelLabel.setBounds(second.removeFromLeft(57));
                mChannel.setBounds(second);
            }
            row.removeFromBottom(4);
        }
        mDeviceLabel.setBounds(row.removeFromLeft(57));
        if (mGenerator.getToggleState()) {
            mNote.setBounds(row.removeFromLeft(row.getWidth() / 2));
            mOctave.setBounds(row.withTrimmedLeft(4));
        } else {
            mDevice.setBounds(row);
        }
    }

private:
    // JUCE exposes ALSA PCM descriptions, including aliases for the same sound card.
    static bool isSecondaryInput(const juce::String& name) {
        return name.startsWithIgnoreCase("Discard all samples")
            || name.startsWithIgnoreCase("Rate Converter")
            || name.startsWithIgnoreCase("Plugin ")
            || name.containsIgnoreCase("; Front output / input")
            || name.containsIgnoreCase("; Direct sample snooping")
            || name.containsIgnoreCase("; Hardware device with all software conversions")
            || name.containsIgnoreCase("Audio Output")
            || name.containsIgnoreCase("Surround output");
    }

    static void populate(juce::ComboBox& box, const juce::StringArray& names, int index,
                         const char* prompt, const char* unavailable, bool groupAlsaInputs = false) {
        box.clear(juce::dontSendNotification);
        juce::PopupMenu more;
        for (int i = 0; i < names.size(); ++i) {
            if (groupAlsaInputs && i != index && isSecondaryInput(names[i]))
                more.addItem(i + 1, names[i]);
            else
                box.addItem(names[i], i + 1);
        }
        if (more.getNumItems() > 0) box.getRootMenu()->addSubMenu("More inputs", more);
        box.setTextWhenNothingSelected(names.isEmpty() ? unavailable : prompt);
        box.setEnabled(!names.isEmpty());
        box.setSelectedId(index + 1, juce::dontSendNotification);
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
    juce::ToggleButton mGenerator{"Sine generator"};
    juce::ComboBox mNote, mOctave;
    juce::TextButton mPlay{"Play"}, mPulse{"Pulse"};
};
