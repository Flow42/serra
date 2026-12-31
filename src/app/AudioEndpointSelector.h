#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

// Both docks and the full audio settings dialog edit the same live device setup.
class AudioEndpointSelector : public juce::Component, private juce::ChangeListener {
public:
    AudioEndpointSelector(juce::AudioDeviceManager& manager, bool input)
        : mManager(manager), mInput(input) {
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
        }
        mManager.addChangeListener(this);
        refresh();
    }

    ~AudioEndpointSelector() override { mManager.removeChangeListener(this); }

    void refresh() {
        auto* type = mManager.getCurrentDeviceTypeObject();
        const auto setup = mManager.getAudioDeviceSetup();
        const auto devices = type ? type->getDeviceNames(mInput) : juce::StringArray{};
        populate(mDevice, devices, devices.indexOf(mInput ? setup.inputDeviceName : setup.outputDeviceName),
                 mInput ? "Select input" : "Select output", mInput ? "No inputs" : "No outputs");
        if (mInput) {
            auto* active = mManager.getCurrentAudioDevice();
            const auto channels = active ? active->getInputChannelNames() : juce::StringArray{};
            populate(mChannel, channels, setup.inputChannels.findNextSetBit(0), "Select channel", "No channels");
        }
    }

    int preferredHeight() const { return mInput ? 60 : 28; }

    void resized() override {
        auto row = getLocalBounds();
        if (mInput) {
            auto channel = row.removeFromBottom((row.getHeight() - 4) / 2);
            mChannelLabel.setBounds(channel.removeFromLeft(57));
            mChannel.setBounds(channel);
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

    void chooseDevice() {
        auto* type = mManager.getCurrentDeviceTypeObject();
        const auto name = mDevice.getText();
        if (!type || mDevice.getSelectedItemIndex() < 0 || name.isEmpty()) return;
        auto setup = mManager.getAudioDeviceSetup();
        if (mInput || !type->hasSeparateInputsAndOutputs()) {
            setup.inputDeviceName = name;
            setup.useDefaultInputChannels = true;
        }
        if (!mInput || !type->hasSeparateInputsAndOutputs()) {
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
    const bool mInput;
    juce::Label mDeviceLabel, mChannelLabel;
    juce::ComboBox mDevice, mChannel;
};
