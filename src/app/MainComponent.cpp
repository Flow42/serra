#include "MainComponent.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>

namespace {
constexpr auto namFoldersSetting = "namSearchFolders";

juce::File settingsFile() {
    const auto configHome = juce::SystemStats::getEnvironmentVariable("XDG_CONFIG_HOME", {});
    const auto configDirectory = configHome.startsWithChar(juce::File::getSeparatorChar())
        ? juce::File(configHome)
        : juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    return configDirectory.getChildFile("GuitarFX/GuitarFX.settings");
}

std::vector<juce::File> findNAMModels(const juce::String& folders) {
    std::vector<juce::File> models;
    for (const auto& folder : juce::StringArray::fromLines(folders)) {
        if (!juce::File::isAbsolutePath(folder)) {
            continue;
        }
        for (const auto& entry : juce::RangedDirectoryIterator(juce::File(folder), true, "*",
                 juce::File::findFiles, juce::File::FollowSymlinks::noCycles)) {
            auto file = entry.getFile();
            if (file.getFileExtension().equalsIgnoreCase(".nam")) {
                models.push_back(std::move(file));
            }
        }
    }

    std::sort(models.begin(), models.end(), [](const juce::File& lhs, const juce::File& rhs) {
        const int byName = lhs.getFileName().compareIgnoreCase(rhs.getFileName());
        return byName != 0 ? byName < 0 : lhs.getFullPathName().compare(rhs.getFullPathName()) < 0;
    });
    models.erase(std::unique(models.begin(), models.end()), models.end());
    return models;
}

class NAMFoldersEditor : public juce::Component {
public:
    NAMFoldersEditor(const juce::String& folders,
                     std::function<juce::String(const juce::String&)> save) {
        mInstructions.setText("Enter one absolute folder path per line. Subfolders are included.",
                              juce::dontSendNotification);
        mPaths.setName("NAM search folders");
        mPaths.setMultiLine(true);
        mPaths.setReturnKeyStartsNewLine(true);
        mPaths.setText(folders, false);

        mSave.setButtonText("Save and rescan");
        mSave.onClick = [this, save = std::move(save)] {
            const auto error = save(mPaths.getText());
            if (error.isNotEmpty()) {
                mError.setText(error, juce::dontSendNotification);
            } else if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) {
                dialog->exitModalState(1);
            }
        };
        mCancel.setButtonText("Cancel");
        mCancel.onClick = [this] {
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) {
                dialog->exitModalState(0);
            }
        };
        addAndMakeVisible(mInstructions);
        addAndMakeVisible(mPaths);
        addAndMakeVisible(mError);
        addAndMakeVisible(mSave);
        addAndMakeVisible(mCancel);
        setSize(540, 270);
    }

    void resized() override {
        auto bounds = getLocalBounds().reduced(12);
        mInstructions.setBounds(bounds.removeFromTop(26));
        auto footer = bounds.removeFromBottom(30);
        mSave.setBounds(footer.removeFromRight(135));
        footer.removeFromRight(8);
        mCancel.setBounds(footer.removeFromRight(72));
        mError.setBounds(bounds.removeFromBottom(26));
        mPaths.setBounds(bounds);
    }

private:
    juce::Label mInstructions;
    juce::TextEditor mPaths;
    juce::Label mError;
    juce::TextButton mSave;
    juce::TextButton mCancel;
};
}

namespace {
class GlassTheme : public juce::LookAndFeel_V4 {
public:
    void configure(const patch::Settings& settings) {
        mFontSize = settings.fontSize;
        mLight = settings.light;
        setColourScheme(mLight ? getLightColourScheme() : getDarkColourScheme());
        const auto text = settings.colour(0xffedf5f8, 0xff142f40);
        const auto field = settings.colour(0xff182a39, 0xfff9fcff);
        const auto outline = settings.colour(0xff52717e, 0xff7893a3);
        const auto selected = settings.colour(0xff365565, 0xffbbdbe9);
        setColour(juce::TextButton::textColourOnId, text);
        setColour(juce::PopupMenu::highlightedTextColourId, text);
        setColour(juce::Slider::backgroundColourId, settings.colour(0xff142632, 0xffbecfdc));
        setColour(juce::Slider::thumbColourId, settings.colour(0xffeaf8fa, 0xff152f44));
        setColour(juce::ToggleButton::tickDisabledColourId, outline);
        setColour(juce::ComboBox::focusedOutlineColourId, settings.highlight);
        setColour(juce::TextEditor::focusedOutlineColourId, settings.highlight);
        setColour(juce::TextButton::buttonColourId, settings.colour(0xff273b4a, 0xfff7fcff));
        setColour(juce::TextButton::buttonOnColourId, selected);
        setColour(juce::TextButton::textColourOffId, text);
        setColour(juce::Label::textColourId, text);
        setColour(juce::ComboBox::backgroundColourId, field);
        setColour(juce::ComboBox::outlineColourId, outline);
        setColour(juce::ComboBox::textColourId, text);
        setColour(juce::ComboBox::arrowColourId, text);
        setColour(juce::TextEditor::backgroundColourId, field);
        setColour(juce::TextEditor::outlineColourId, outline);
        setColour(juce::TextEditor::textColourId, text);
        setColour(juce::PopupMenu::backgroundColourId, field);
        setColour(juce::PopupMenu::textColourId, text);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, selected);
        setColour(juce::PopupMenu::headerTextColourId, settings.colour(0xff90bfc9, 0xff325773));
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, settings.colour(0x50101c29, 0xb0ffffff));
        setColour(juce::Slider::textBoxTextColourId, text);
        setColour(juce::ScrollBar::thumbColourId, outline);
        setColour(juce::ToggleButton::textColourId, text);
        setColour(juce::ToggleButton::tickColourId, settings.highlight);
        setColour(juce::AlertWindow::backgroundColourId, settings.colour(0xff1a2a3a, 0xffecf3fa));
        setColour(juce::AlertWindow::textColourId, text);
    }

    juce::Font getTextButtonFont(juce::TextButton&, int height) override {
        return juce::Font(juce::FontOptions(juce::jlimit(1.0f, mFontSize, static_cast<float>(height) * 0.6f)));
    }

    juce::Font getPopupMenuFont() override { return juce::Font(juce::FontOptions(mFontSize)); }

    juce::Font getComboBoxFont(juce::ComboBox& box) override {
        return juce::Font(juce::FontOptions(juce::jlimit(1.0f, mFontSize, static_cast<float>(box.getHeight()) * 0.6f)));
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& colour,
                              bool hover, bool down) override {
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.6f);
        const bool on = button.getToggleState();
        const float strength = button.isEnabled() ? 1.0f : 0.4f;
        const auto top = colour.brighter(down ? 0.04f : hover ? 0.35f : 0.16f);
        const auto bottom = colour.darker(mLight ? 0.06f : 0.25f);
        g.setGradientFill({top.withAlpha(strength * 0.76f), bounds.getTopLeft(),
                           bottom.withAlpha(strength * 0.60f), bounds.getBottomRight(), false});
        g.fillRoundedRectangle(bounds, 7.0f);
        const auto line = button.hasKeyboardFocus(true) ? findColour(juce::ComboBox::focusedOutlineColourId) :
            on ? juce::Colour(0xff7da7a9) : juce::Colour(0xff57717e);
        g.setColour(line.withAlpha(strength * (hover ? 0.95f : 0.65f)));
        g.drawRoundedRectangle(bounds, 7.0f, 1.0f);
    }

    void drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float position,
                          float minimum, float maximum, juce::Slider::SliderStyle style, juce::Slider& slider) override {
        if (style != juce::Slider::LinearHorizontal) {
            LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, position, minimum, maximum, style, slider);
            return;
        }
        const float left = static_cast<float>(x);
        const float centre = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
        const float right = left + static_cast<float>(width);
        const float value = juce::jlimit(left, right, position);
        const auto accent = slider.findColour(juce::Slider::trackColourId);
        g.setColour(slider.findColour(juce::Slider::backgroundColourId));
        g.fillRoundedRectangle(left, centre - 3.0f, right - left, 6.0f, 3.0f);
        g.setGradientFill({accent.withAlpha(0.42f), left, centre, accent, right, centre, false});
        g.fillRoundedRectangle(left, centre - 2.5f, value - left, 5.0f, 2.5f);
        if (slider.isMouseOverOrDragging() || slider.hasKeyboardFocus(true)) {
            g.setColour(accent.withAlpha(0.23f));
            g.fillEllipse(value - 9.0f, centre - 9.0f, 18.0f, 18.0f);
        }
        g.setColour(slider.findColour(juce::Slider::thumbColourId));
        g.fillRoundedRectangle(value - 3.0f, centre - 6.0f, 6.0f, 12.0f, 3.0f);
    }

private:
    bool mLight = false;
    float mFontSize = 14.0f;
};

class EndpointPanel : public juce::Component {
public:
    EndpointPanel(PatchCanvas& canvas, bool input) : mCanvas(canvas), mInput(input) {
        setName(input ? "Input panel" : "Output panel");
    }
    void paint(juce::Graphics& g) override { mCanvas.paintEndpointPanel(g, mInput); }

private:
    PatchCanvas& mCanvas;
    bool mInput;
};

class EndpointConnections : public juce::Component {
public:
    explicit EndpointConnections(PatchCanvas& canvas) : mCanvas(canvas) {
        setInterceptsMouseClicks(false, false);
        setAccessible(false);
    }
    void paint(juce::Graphics& g) override { mCanvas.paintEndpointConnections(g, *this); }

private:
    PatchCanvas& mCanvas;
};

class InterfaceEditor : public juce::Component, private juce::ChangeListener {
    struct Preset {
        const char* name;
        juce::uint32 dark, light;
    };
    static constexpr std::array presets{
        Preset{"Teal", 0xff88dfda, 0xff006963}, Preset{"Blue", 0xff8fc6ff, 0xff1456a5},
        Preset{"Violet", 0xffc7adff, 0xff6435a8}, Preset{"Rose", 0xffffa7bc, 0xffa01f50},
        Preset{"Amber", 0xffffcf78, 0xff854800}
    };

    struct Swatch : juce::TextButton {
        juce::Colour accent, surface;
        void paintButton(juce::Graphics& g, bool hover, bool down) override {
            auto box = getLocalBounds().toFloat().reduced(2);
            const auto ink = surface.contrasting();
            g.setColour(surface.interpolatedWith(ink, hover || down ? 0.10f : 0.0f));
            g.fillRoundedRectangle(box, 7);
            if (getToggleState() || hasKeyboardFocus(true)) {
                g.setColour(hasKeyboardFocus(true) ? ink : accent);
                g.drawRoundedRectangle(box, 7, 1.6f);
            }
            g.setColour(accent);
            g.fillEllipse(10, box.getCentreY() - 6, 12, 12);
            g.setColour(ink);
            g.setFont(juce::Font(juce::FontOptions(14.0f)));
            g.drawText(getButtonText(), box.withTrimmedLeft(26), juce::Justification::centredLeft);
        }
    };
public:
    InterfaceEditor(patch::Settings settings, std::function<void(patch::Settings)> apply) {
        mThemeLabel.setText("Theme", juce::dontSendNotification);
        mTheme.setName("Workspace theme");
        mTheme.addItem("Dark", 1);
        mTheme.addItem("Light", 2);
        mTheme.setSelectedId(settings.light ? 2 : 1, juce::dontSendNotification);
        addAndMakeVisible(mThemeLabel);
        addAndMakeVisible(mTheme);
        mGrid.setButtonText("Snap to grid");
        mWidget.setButtonText("Align to nearby widgets");
        mGrid.setToggleState(settings.gridSnap, juce::dontSendNotification);
        mWidget.setToggleState(settings.widgetSnap, juce::dontSendNotification);
        addAndMakeVisible(mGrid);
        addAndMakeVisible(mWidget);
        mPanelLabel.setText("Input / output panels", juce::dontSendNotification);
        mPanels.setName("Input and output panel placement");
        mPanels.addItem("Left and right", 1);
        mPanels.addItem("Top and bottom", 2);
        mPanels.setSelectedId(settings.endpointPanels == patch::EndpointPanels::sides ? 1 : 2, juce::dontSendNotification);
        addAndMakeVisible(mPanelLabel);
        addAndMakeVisible(mPanels);
        const std::array labels{"Grid spacing", "Alignment distance", "Font size", "Animation speed"};
        const std::array values{static_cast<double>(settings.grid), static_cast<double>(settings.magnet),
            static_cast<double>(settings.fontSize), static_cast<double>(settings.animationSpeed)};
        const std::array lower{8.0, 4.0, 11.0, 0.0};
        const std::array upper{64.0, 32.0, 21.0, 3.0};
        for (size_t i = 0; i < mSliders.size(); ++i) {
            mLabels[i].setText(labels[i], juce::dontSendNotification);
            mSliders[i].setName(labels[i]);
            mSliders[i].setRange(lower[i], upper[i], i == 3 ? 0.1 : 1.0);
            mSliders[i].setValue(values[i], juce::dontSendNotification);
            mSliders[i].setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 24);
            mSliders[i].setTextValueSuffix(i == 3 ? "x" : " px");
            mSliders[i].setColour(juce::Slider::trackColourId, settings.highlight);
            addAndMakeVisible(mLabels[i]);
            addAndMakeVisible(mSliders[i]);
        }
        mColourLabel.setText("Highlight colour", juce::dontSendNotification);
        mColour.setName("Highlight colour");
        mColour.setCurrentColour(settings.highlight);
        for (size_t i = 0; i < presets.size(); ++i) {
            auto& button = mSwatches[i];
            button.setButtonText(presets[i].name);
            button.setName(juce::String(presets[i].name) + " highlight");
            button.onClick = [this, i] { selectColour(mSwatches[i].accent); };
            addAndMakeVisible(button);
        }
        refreshPresets(false);
        mTheme.onChange = [this] { refreshPresets(true); };
        mColour.addChangeListener(this);
        mAdvanced.setButtonText("Advanced");
        mAdvanced.setName("Advanced highlight colour");
        mAdvanced.setClickingTogglesState(true);
        mAdvanced.onClick = [this] {
            auto* dialog = findParentComponentOfClass<juce::DialogWindow>();
            const auto centre = dialog ? dialog->getBounds().getCentre() : juce::Point<int>{};
            mColour.setVisible(mAdvanced.getToggleState());
            setSize(getWidth(), mAdvanced.getToggleState() ? 632 : 458);
            if (dialog) {
                dialog->setCentrePosition(centre);
                const auto usable = juce::Desktop::getInstance().getDisplays().getDisplayForRect(dialog->getBounds());
                if (usable) dialog->setBounds(dialog->getBounds().constrainedWithin(usable->userArea));
            }
        };
        addAndMakeVisible(mAdvanced);
        mSave.setButtonText("Apply");
        mSave.onClick = [this, apply = std::move(apply)] {
            apply({mGrid.getToggleState(), mWidget.getToggleState(), static_cast<int>(mSliders[0].getValue()),
                   static_cast<int>(mSliders[1].getValue()), static_cast<float>(mSliders[2].getValue()),
                   static_cast<float>(mSliders[3].getValue()), mColour.getCurrentColour().withAlpha(1.0f),
                   mPanels.getSelectedId() == 1 ? patch::EndpointPanels::sides : patch::EndpointPanels::topBottom, mTheme.getSelectedId() == 2});
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(1);
        };
        mCancel.setButtonText("Cancel");
        mCancel.onClick = [this] {
            if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState(0);
        };
        addAndMakeVisible(mColourLabel);
        addChildComponent(mColour);
        addAndMakeVisible(mSave);
        addAndMakeVisible(mCancel);
        setSize(480, 458);
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(findColour(juce::AlertWindow::backgroundColourId));
    }

    ~InterfaceEditor() override {
        mColour.removeChangeListener(this);
    }

    void resized() override {
        auto body = getLocalBounds().reduced(16);
        auto theme = body.removeFromTop(34);
        mThemeLabel.setBounds(theme.removeFromLeft(155));
        mTheme.setBounds(theme.reduced(0, 3));
        auto placement = body.removeFromTop(34);
        mPanelLabel.setBounds(placement.removeFromLeft(155));
        mPanels.setBounds(placement.reduced(0, 3));
        mGrid.setBounds(body.removeFromTop(30));
        mWidget.setBounds(body.removeFromTop(30));
        body.removeFromTop(6);
        for (size_t i = 0; i < mSliders.size(); ++i) {
            auto row = body.removeFromTop(34);
            mLabels[i].setBounds(row.removeFromLeft(150));
            mSliders[i].setBounds(row);
        }
        mColourLabel.setBounds(body.removeFromTop(28));
        auto palette = body.removeFromTop(38);
        for (size_t i = 0; i < presets.size(); ++i)
            mSwatches[i].setBounds(palette.removeFromLeft(palette.getWidth() / static_cast<int>(presets.size() - i)));
        mAdvanced.setBounds(body.removeFromTop(34).withWidth(130).reduced(0, 2));
        auto footer = body.removeFromBottom(30);
        mSave.setBounds(footer.removeFromRight(76));
        footer.removeFromRight(8);
        mCancel.setBounds(footer.removeFromRight(76));
        mColour.setBounds(body.reduced(0, 5));
    }

private:
    void refreshPresets(bool switchTheme) {
        const auto current = mColour.getCurrentColour();
        auto next = current;
        for (size_t i = 0; i < presets.size(); ++i) {
            auto& button = mSwatches[i];
            if (switchTheme && current == button.accent)
                next = juce::Colour(mTheme.getSelectedId() == 2 ? presets[i].light : presets[i].dark);
            button.accent = juce::Colour(mTheme.getSelectedId() == 2 ? presets[i].light : presets[i].dark);
            button.surface = juce::Colour(mTheme.getSelectedId() == 2 ? 0xfff9fcff : 0xff233a4a);
            button.repaint();
        }
        selectColour(next);
    }

    void selectColour(juce::Colour colour) {
        mColour.setCurrentColour(colour, juce::dontSendNotification);
        for (auto& swatch : mSwatches)
            swatch.setToggleState(swatch.accent == colour, juce::dontSendNotification);
        for (auto& slider : mSliders) slider.setColour(juce::Slider::trackColourId, colour);
    }

    void changeListenerCallback(juce::ChangeBroadcaster*) override { selectColour(mColour.getCurrentColour()); }

    juce::Label mThemeLabel;
    juce::ComboBox mTheme;
    std::array<Swatch, presets.size()> mSwatches;
    DisclosureButton mAdvanced;
    juce::ToggleButton mGrid, mWidget;
    juce::Label mPanelLabel;
    juce::ComboBox mPanels;
    std::array<juce::Label, 4> mLabels;
    std::array<juce::Slider, 4> mSliders;
    juce::Label mColourLabel;
    juce::ColourSelector mColour{juce::ColourSelector::showColourAtTop | juce::ColourSelector::showColourspace};
    juce::TextButton mSave, mCancel;
};
}

MainComponent::MainComponent() : mSettings(settingsFile(), juce::PropertiesFile::Options{}),
                                 mTheme(std::make_unique<GlassTheme>()) {
    juce::LookAndFeel::setDefaultLookAndFeel(mTheme.get());
    setLookAndFeel(mTheme.get());
    setWantsKeyboardFocus(true);
    for (auto* button : {&mSettingsButton, &mAddButton, &mLoadButton, &mSaveButton, &mUndoButton, &mRedoButton, &mGroupButton,
                         &mZoomOut, &mZoomReset, &mZoomIn})
        addAndMakeVisible(*button);
    mGroupButton.setVisible(false);
    mSettingsButton.onClick = [this] { showSettings(); };
    mAddButton.onClick = [this] { mCanvas->showAddMenu(&mAddButton, mCanvas->viewToPatch({48, 48})); };
    mLoadButton.onClick = [this] { loadPreset(); };
    mSaveButton.onClick = [this] { savePreset(); };
    mUndoButton.onClick = [this] { mCanvas->undo(); };
    mRedoButton.onClick = [this] { mCanvas->redo(); };
    mGroupButton.onClick = [this] { mCanvas->groupSelection(); };
    mZoomOut.setName("Zoom out");
    mZoomIn.setName("Zoom in");
    mZoomReset.setName("Reset zoom");
    mZoomReset.setTooltip("Return to 100% (Ctrl+0)");
    mZoomIn.setTooltip("Zoom in (Ctrl++)");
    mZoomOut.setTooltip("Zoom out (Ctrl+-)");
    mZoomIn.onClick = [this] { mCanvas->setZoom(mCanvas->zoom() * 1.2f); mCanvas->grabKeyboardFocus(); };
    mZoomOut.onClick = [this] { mCanvas->setZoom(mCanvas->zoom() / 1.2f); mCanvas->grabKeyboardFocus(); };
    mZoomReset.onClick = [this] { mCanvas->setZoom(1.0f); mCanvas->grabKeyboardFocus(); };
    mUndoButton.setTooltip("Undo (Ctrl+Z)");
    mRedoButton.setTooltip("Redo (Ctrl+Y)");
#ifndef NDEBUG
    addAndMakeVisible(mDiagnostics);
    mDiagnostics.setJustificationType(juce::Justification::centredRight);
#endif
    mCanvas = std::make_unique<PatchCanvas>(mAudioEngine, [this] { showNAMFolders(); }, [this] { updateToolbar(); });
    mViewport.setViewedComponent(mCanvas.get(), false);
    mViewport.setScrollBarsShown(true, true);
    mViewport.setScrollBarThickness(9);
    addAndMakeVisible(mViewport);
    mInputPanel = std::make_unique<EndpointPanel>(*mCanvas, true);
    mOutputPanel = std::make_unique<EndpointPanel>(*mCanvas, false);
    mCableLayer = std::make_unique<EndpointConnections>(*mCanvas);
    addAndMakeVisible(*mInputPanel);
    addAndMakeVisible(*mOutputPanel);
    addAndMakeVisible(*mCableLayer);
    for (size_t i = 0; i < mPanels.size(); ++i) {
        auto& state = mPanels[i];
        auto& panel = i == 0 ? *mInputPanel : *mOutputPanel;
        state.collapsed = mSettings.getBoolValue(i == 0 ? "inputCollapsed" : "outputCollapsed", false);
        state.openness = state.collapsed ? 0.0f : 1.0f;
        state.toggle.describe(panel.getName(), state.collapsed);
        state.toggle.onClick = [this, i] { togglePanel(i); };
        panel.addAndMakeVisible(state.toggle);
    }
    mCanvas->setEndpointPanels(*mInputPanel, *mOutputPanel, *mCableLayer);
    mViewport.onScroll = [this] { mCanvas->viewportMoved(); };

    mInterface.gridSnap = mSettings.getBoolValue("gridSnap", true);
    mInterface.widgetSnap = mSettings.getBoolValue("widgetSnap", true);
    mInterface.endpointPanels = mSettings.getBoolValue("topBottomPanels", false)
        ? patch::EndpointPanels::topBottom : patch::EndpointPanels::sides;
    mInterface.grid = std::clamp(mSettings.getIntValue("gridSpacing", 16), 8, 64);
    mInterface.magnet = std::clamp(mSettings.getIntValue("widgetSnapDistance", 12), 4, 32);
    mInterface.fontSize = static_cast<float>(std::clamp(mSettings.getDoubleValue("fontSize", 14.0), 11.0, 21.0));
    mInterface.animationSpeed = static_cast<float>(std::clamp(mSettings.getDoubleValue("animationSpeed", 1.0), 0.0, 3.0));
    mInterface.light = mSettings.getBoolValue("lightTheme", false);
    const auto defaultAccent = mInterface.colour(0xff88dfda, 0xff006963);
    mInterface.highlight = juce::Colour::fromString(mSettings.getValue("highlightColour", defaultAccent.toString())).withAlpha(1.0f);
    static_cast<GlassTheme&>(*mTheme).configure(mInterface);
    sendLookAndFeelChange();
    mCanvas->setSettings(mInterface);
    updateToolbar();
    mAudioEngine.initialise();
    mCanvas->refreshAudioDevices();
    scanNAMModels();
    setSize(1220, mInterface.endpointPanels == patch::EndpointPanels::topBottom ? 900 : 760);
    startTimerHz(30);
}

MainComponent::~MainComponent() {
    stopTimer();
    mAudioEngine.shutdown();
    mViewport.onScroll = {};
    mViewport.setViewedComponent(nullptr, false);
    mCanvas.reset();
    setLookAndFeel(nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

void MainComponent::paint(juce::Graphics& g) {
    g.fillAll(mInterface.colour(0xff121d2a, 0xffdfebf5));
    const auto bar = getLocalBounds().removeFromTop(60).toFloat();
    g.setGradientFill({mInterface.colour(0xff263848, 0xfffcfdff), bar.getTopLeft(), mInterface.colour(0xff162432, 0xffdae8f3), bar.getBottomRight(), false});
    g.fillRect(bar);
    g.setColour(mInterface.colour(0xff45616c, 0xffa2bdce));
    g.drawHorizontalLine(59, 0, static_cast<float>(getWidth()));
    g.setColour(mInterface.highlight);
    g.fillRoundedRectangle(16, 20, 4, 20, 2);
    g.setColour(mInterface.colour(0xffedf6f7, 0xff183345));
    g.setFont(juce::Font(juce::FontOptions(mInterface.fontSize + 4.0f, juce::Font::bold)));
    g.drawText("GuitarFX", 28, 12, 104, 35, juce::Justification::centredLeft);
}

void MainComponent::resized() {
    auto bounds = getLocalBounds();
    auto bar = bounds.removeFromTop(60).reduced(12, 13);
    bar.removeFromLeft(112);
    const bool narrow = getWidth() < 935;
    const auto place = [&bar, narrow](juce::Component& component, int width) {
        component.setBounds(bar.removeFromLeft(width));
        bar.removeFromLeft(narrow ? 4 : 7);
    };
    place(mAddButton, narrow ? 84 : 100);
    place(mSettingsButton, narrow ? 70 : 84);
    bar.removeFromLeft(narrow ? 5 : 9);
    place(mLoadButton, narrow ? 54 : 64);
    place(mSaveButton, narrow ? 54 : 64);
    bar.removeFromLeft(narrow ? 5 : 9);
    place(mUndoButton, narrow ? 53 : 62);
    place(mRedoButton, narrow ? 53 : 62);
    if (mGroupButton.isVisible()) place(mGroupButton, narrow ? 58 : 69);
    bar.removeFromLeft(narrow ? 5 : 10);
    place(mZoomOut, 31);
    place(mZoomReset, 57);
    place(mZoomIn, 31);
#ifndef NDEBUG
    mDiagnostics.setBounds(bar);
#endif
    if (!mCanvas || !mInputPanel) return;
    mCableLayer->setBounds(bounds);
    const bool sides = mInterface.endpointPanels == patch::EndpointPanels::sides;
    for (size_t i = 0; i < mPanels.size(); ++i) {
        auto& panel = i == 0 ? *mInputPanel : *mOutputPanel;
        auto& state = mPanels[i];
        const int extent = juce::roundToInt(46.0f + static_cast<float>(mCanvas->expandedPanelExtent() - 46) * state.openness);
        if (sides) panel.setBounds(i == 0 ? bounds.removeFromLeft(extent) : bounds.removeFromRight(extent));
        else panel.setBounds(i == 0 ? bounds.removeFromTop(extent) : bounds.removeFromBottom(extent));
        state.toggle.setBounds(sides ? patch::Rect{12, 17, 24, 26} : patch::Rect{17, 11, 26, 24});
        state.toggle.toFront(false);
    }
    mViewport.setBounds(bounds);
    mCanvas->setViewSize({bounds.getWidth() - 9, bounds.getHeight() - 9});
    mCanvas->layoutEndpointPanels();
}

void MainComponent::updateToolbar() {
    if (!mCanvas) return;
    mZoomReset.setButtonText(juce::String(juce::roundToInt(mCanvas->zoom() * 100.0f)) + "%");
    mZoomIn.setEnabled(mCanvas->zoom() < 3.0f);
    mZoomOut.setEnabled(mCanvas->zoom() > 0.25f);
    mUndoButton.setEnabled(mCanvas->canUndo());
    mRedoButton.setEnabled(mCanvas->canRedo());
    const bool group = mCanvas->canGroup();
    if (mGroupButton.isVisible() != group) {
        mGroupButton.setVisible(group);
        resized();
    }
}

void MainComponent::togglePanel(size_t index) {
    auto& state = mPanels[index];
    state.collapsed = !state.collapsed;
    state.from = state.openness;
    state.animation.emplace();
    state.toggle.describe(index == 0 ? "Input panel" : "Output panel", state.collapsed);
    mSettings.setValue(index == 0 ? "inputCollapsed" : "outputCollapsed", state.collapsed);
    if (mInterface.animationSpeed == 0.0f) timerCallback();
    else startTimerHz(60);
}

void MainComponent::timerCallback() {
    bool changing = false;
    bool running = false;
    for (auto& state : mPanels) {
        if (!state.animation) continue;
        changing = true;
        const float progress = state.animation->progress(mInterface.animationSpeed);
        state.openness = juce::jmap(progress, state.from, state.collapsed ? 0.0f : 1.0f);
        if (progress >= 1.0f) state.animation.reset();
        else running = true;
    }
    if (changing) {
        resized();
        if (!running) startTimerHz(30);
    }
    mCanvas->updateMeters();
#ifndef NDEBUG
    const auto& engine = mAudioEngine.getDSPEngine();
    mDiagnostics.setText("CPU " + juce::String(engine.getCPULoad() * 100.0f, 1)
        + "%   XRuns " + juce::String(mAudioEngine.getDeviceManager().getXRunCount()), juce::dontSendNotification);
#endif
}

bool MainComponent::keyPressed(const juce::KeyPress& key) {
    return mCanvas && mCanvas->keyPressed(key);
}

void MainComponent::showSettings() {
    juce::PopupMenu menu;
    const auto owner = SafePointer<MainComponent>(this);
    menu.addItem("Audio interface...", [owner] { if (auto* c = owner.getComponent()) c->showAudioSettings(); });
    menu.addItem("Workspace appearance...", [owner] { if (auto* c = owner.getComponent()) c->showInterfaceSettings(); });
    menu.addItem("NAM search folders...", [owner] { if (auto* c = owner.getComponent()) c->showNAMFolders(); });
    menu.addSeparator();
    menu.addSubMenu("Add widget", mCanvas->addMenu(mCanvas->viewToPatch({48, 48})));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&mSettingsButton));
}

void MainComponent::showInterfaceSettings() {
    auto content = std::make_unique<InterfaceEditor>(mInterface, [owner = SafePointer<MainComponent>(this)](patch::Settings settings) {
        if (auto* c = owner.getComponent()) c->applySettings(settings);
    });
    juce::DialogWindow::LaunchOptions dialog;
    dialog.content.setOwned(content.release());
    dialog.componentToCentreAround = this;
    dialog.dialogTitle = "Workspace appearance";
    dialog.dialogBackgroundColour = mInterface.colour(0xff1a2a3a, 0xffecf3fa);
    dialog.escapeKeyTriggersCloseButton = true;
    dialog.useNativeTitleBar = true;
    dialog.resizable = false;
    dialog.launchAsync();
}

void MainComponent::applySettings(patch::Settings settings) {
    mInterface = settings;
    static_cast<GlassTheme&>(*mTheme).configure(settings);
    sendLookAndFeelChange();
    mSettings.setValue("lightTheme", settings.light);
    mCanvas->setSettings(settings);
    resized();
    mSettings.setValue("topBottomPanels", settings.endpointPanels == patch::EndpointPanels::topBottom);
    mSettings.setValue("gridSnap", settings.gridSnap);
    mSettings.setValue("widgetSnap", settings.widgetSnap);
    mSettings.setValue("gridSpacing", settings.grid);
    mSettings.setValue("widgetSnapDistance", settings.magnet);
    mSettings.setValue("fontSize", static_cast<double>(settings.fontSize));
    mSettings.setValue("animationSpeed", static_cast<double>(settings.animationSpeed));
    mSettings.setValue("highlightColour", settings.highlight.toString());
    mSettings.saveIfNeeded();
    repaint();
}

void MainComponent::showNAMFolders() {
    const auto folders = mSettings.getValue(namFoldersSetting, GUITARFX_NAM_EXAMPLE_MODELS_DIR);
    auto content = std::make_unique<NAMFoldersEditor>(folders,
        [owner = juce::Component::SafePointer<MainComponent>(this)](const juce::String& text) -> juce::String {
            auto* component = owner.getComponent();
            if (component == nullptr) {
                return {};
            }

            juce::StringArray paths;
            for (const auto& line : juce::StringArray::fromLines(text)) {
                const auto path = line.trim();
                if (path.isEmpty()) {
                    continue;
                }
                if (!juce::File::isAbsolutePath(path)) {
                    return "Use absolute folder paths or paths starting with ~/.";
                }
                paths.addIfNotAlreadyThere(juce::File(path).getFullPathName());
            }

            auto& settings = component->mSettings;
            const auto previous = settings.getValue(namFoldersSetting, GUITARFX_NAM_EXAMPLE_MODELS_DIR);
            settings.setValue(namFoldersSetting, paths.joinIntoString("\n"));
            if (!settings.saveIfNeeded()) {
                settings.setValue(namFoldersSetting, previous);
                return "Could not save search folders.";
            }
            component->scanNAMModels();
            return {};
        });

    juce::DialogWindow::LaunchOptions dialog;
    dialog.content.setOwned(content.release());
    dialog.componentToCentreAround = this;
    dialog.dialogTitle = "NAM Search Folders";
    dialog.dialogBackgroundColour = mInterface.colour(0xff22222a, 0xffecf3fa);
    dialog.escapeKeyTriggersCloseButton = true;
    dialog.useNativeTitleBar = true;
    dialog.resizable = false;
    dialog.launchAsync();
}

void MainComponent::scanNAMModels() {
    const auto request = ++mNAMScanRequest;
    mCanvas->startNAMScan();
    const auto folders = mSettings.getValue(namFoldersSetting, GUITARFX_NAM_EXAMPLE_MODELS_DIR);
    mNAMScanPool.addJob([folders, request, owner = SafePointer<MainComponent>(this)] {
        juce::MessageManager::callAsync([files = findNAMModels(folders), request, owner] {
            auto* component = owner.getComponent();
            if (component && request == component->mNAMScanRequest) component->mCanvas->setNAMModels(files, false);
        });
    });
}

void MainComponent::showAudioSettings() {
    auto selector = std::make_unique<juce::AudioDeviceSelectorComponent>(
        mAudioEngine.getDeviceManager(),
        1, 2, // input channels range
        2, 2, // output channels range
        true, true, // show input/output channel checkboxes
        true, false // show midi select, show levels
    );
    selector->setSize(500, 450);

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(selector.release());
    o.dialogTitle = "Audio Interface Settings";
    o.dialogBackgroundColour = mInterface.colour(0xff22222a, 0xffecf3fa);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    
    // Launches a modal dialog window
    o.launchAsync();
}

void MainComponent::loadPreset() {
    mFileChooser = std::make_unique<juce::FileChooser>("Open a patch", juce::File{}, "*.json");
    mFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [owner = SafePointer<MainComponent>(this)](const juce::FileChooser& chooser) {
            auto* c = owner.getComponent();
            const auto file = chooser.getResult();
            if (c && file.existsAsFile() && !c->mCanvas->load(file.loadFileAsString().toStdString()))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Could not open patch",
                                                       "The file does not describe a valid GuitarFX patch.", {}, c);
        });
}

void MainComponent::savePreset() {
    mFileChooser = std::make_unique<juce::FileChooser>("Save patch", juce::File{}, "*.json");
    mFileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [owner = SafePointer<MainComponent>(this)](const juce::FileChooser& chooser) {
            auto* c = owner.getComponent();
            const auto file = chooser.getResult();
            if (c && file != juce::File{} && !file.withFileExtension("json").replaceWithText(c->mCanvas->serialise()))
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Could not save patch",
                                                       "Check that the folder is writable and try again.", {}, c);
        });
}
