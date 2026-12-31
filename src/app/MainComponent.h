#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "PatchCanvas.h"

class MainComponent : public juce::Component, private juce::Timer {
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    void timerCallback() override;
    void updateToolbar();
    void togglePanel(size_t index);
    struct PanelState {
        bool collapsed = false;
        float openness = 1.0f;
        float from = 1.0f;
        std::optional<FoldAnimation> animation;
        DisclosureButton toggle;
    };
    std::array<PanelState, 2> mPanels;
    void showSettings();
    void showInterfaceSettings();
    void showAudioSettings();
    void showNAMFolders();
    void scanNAMModels();
    void loadPreset();
    void savePreset();
    void applySettings(patch::Settings settings);

    AudioEngine mAudioEngine;
    juce::PropertiesFile mSettings;
    patch::Settings mInterface;
    std::unique_ptr<juce::LookAndFeel_V4> mTheme;
    struct PatchViewport : juce::Viewport {
        std::function<void()> onScroll;
        void visibleAreaChanged(const juce::Rectangle<int>&) override { if (onScroll) onScroll(); }
        bool keyPressed(const juce::KeyPress& key) override {
            // Navigation keys belong to the focused patch or its focused control.
            if (getViewedComponent() && !getViewedComponent()->hasKeyboardFocus(false)) return false;
            return juce::Viewport::keyPressed(key);
        }
    };
    PatchViewport mViewport;
    std::unique_ptr<juce::Component> mInputPanel, mOutputPanel, mCableLayer;
    std::unique_ptr<PatchCanvas> mCanvas;
    juce::TextButton mSettingsButton{"Settings"};
    juce::TextButton mAddButton{"Add widget"};
    juce::TextButton mLoadButton{"Open"};
    juce::TextButton mSaveButton{"Save"};
    juce::TextButton mUndoButton{"Undo"};
    juce::TextButton mRedoButton{"Redo"};
    juce::TextButton mGroupButton{"Group"};
    juce::TextButton mZoomOut{"-"}, mZoomReset{"100%"}, mZoomIn{"+"};
#ifndef NDEBUG
    juce::Label mDiagnostics;
#endif
    std::unique_ptr<juce::FileChooser> mFileChooser;
    size_t mNAMScanRequest = 0;
    juce::ThreadPool mNAMScanPool{1};
};
