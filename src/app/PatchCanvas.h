#pragma once

#include "AudioEngine.h"
#include "Disclosure.h"
#include "PatchDocument.h"
#include "ProcessorEditor.h"
#include <map>

class PatchCanvas : public juce::Component, private juce::Timer {
public:
    PatchCanvas(AudioEngine& audio, std::function<void()> showNAMFolders, std::function<void()> changed);
    ~PatchCanvas() override;

    void setNAMModels(const std::vector<juce::File>& files, bool scanning);
    void startNAMScan() { setNAMModels(mNAMFiles, true); }
    void setSettings(patch::Settings settings);
    void setViewSize(patch::Point size);
    float zoom() const { return mZoom; }
    void setZoom(float factor);
    patch::Point viewToPatch(patch::Point point) const;
    void setEndpointPanels(juce::Component& input, juce::Component& output, juce::Component& overlay);
    void layoutEndpointPanels();
    int expandedPanelExtent() const;
    void refreshAudioDevices();
    void paintEndpointPanel(juce::Graphics&, bool input);
    void paintEndpointConnections(juce::Graphics&, juce::Component& overlay);
    void viewportMoved();
    void updateMeters();

    void showAddMenu(juce::Component* anchor, patch::Point position);
    juce::PopupMenu addMenu(patch::Point position);
    bool canGroup() const;
    void groupSelection();
    bool canUndo() const { return !mUndo.empty(); }
    bool canRedo() const { return !mRedo.empty(); }
    void undo();
    void redo();
    std::string serialise() const { return mDocument.serialise(); }
    bool load(const std::string& data);

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify(const juce::MouseEvent&, float scaleFactor) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    struct Endpoint {
        int id{};
        patch::Port port{};
        bool operator==(const Endpoint&) const = default;
    };

    enum class Drag { none, move, resize, marquee, member };
    struct Gesture {
        Drag kind = Drag::none;
        int id{};
        patch::Point start;
        patch::Rect origin;
        patch::Rect visual;
        patch::Rect marquee;
        std::set<int> previousSelection;
        std::optional<patch::Document> before;
        float detach = 0.0f;
        bool moved = false;
    };

    void sync();
    void updateLayout();
    void zoomAround(float factor, patch::Point anchor);
    juce::AffineTransform patchTransform() const;
    patch::Point eventPosition(const juce::MouseEvent&);
    void layoutGroup(const patch::Widget& group);
    void record(patch::Document before);
    void restore(patch::Document doc);
    void remember(std::vector<patch::Document>& history, patch::Document doc);
    void addWidget(const std::string& type, patch::Point position);
    void removeSelected();
    void ungroup(int id);
    void renameGroup(int id);
    void toggleCollapse(int id);
    void animateFold(const patch::Widget& before);
    int headerHeight(const patch::Widget& widget) const;
    void setGroupSize(int id, patch::GroupSize size, patch::Orientation orientation);
    void disconnect(int id);
    void connect(Endpoint start, Endpoint end);
    bool compatible(Endpoint start, Endpoint end) const;
    void showContext(int id, patch::Point position, bool atPointer = false);
    void setControlsInteractive(bool enabled);
    void setParameter(int id, int index, float value);
    void resetWidget(int id);
    void setBypass(int id, bool bypass);
    void setAsset(int id, const std::string& file);
    void resizeWidget(patch::Point position);
    void moveMember(patch::Point position);
    void detachMember(patch::Point position);
    void timerCallback() override;
    void updateAnimation();
    void repaintPatch();
    void fitReadableWidgets();

    bool isTopLevel(int id) const { return mDocument.parent(id) == nullptr; }
    bool isDocked(int id) const;
    const patch::Widget* endpoint(bool input) const;
    std::optional<patch::Rect> displayBounds(int id) const;
    patch::Port displayPort(Endpoint port) const;
    patch::Cable displayCable(patch::Cable cable) const;
    void drawPorts(juce::Graphics&, const patch::Widget&);
    void drawConnectionPreview(juce::Graphics&);
    bool previewUsesPanel() const;
    std::vector<patch::Rect> obstacles(int except = 0) const;
    patch::Rect placementBounds(const patch::WidgetType&, patch::Point position) const;
    int widgetAt(patch::Point point) const;
    std::optional<Endpoint> portAt(patch::Point point) const;
    juce::Point<float> portPosition(Endpoint port) const;
    void drawCard(juce::Graphics&, const patch::Widget&, patch::Rect);
    void drawGrid(juce::Graphics&);
    void drawCable(juce::Graphics&, juce::Point<float>, juce::Point<float>,
                   patch::Port, patch::Port, bool highlighted) const;
    void drawWave(juce::Graphics&, juce::Rectangle<float>, float radius) const;

    AudioEngine& mAudio;
    std::function<void()> mShowNAMFolders;
    std::function<void()> mChanged;
    patch::Document mDocument = patch::Document::initial();
    patch::Settings mSettings;
    std::vector<patch::Document> mUndo;
    std::vector<patch::Document> mRedo;
    std::optional<patch::Document> mParameterBefore;
    std::map<int, std::shared_ptr<Processor>> mProcessors;
    std::map<std::string, std::vector<float>> mDefaults;
    std::map<int, std::unique_ptr<ProcessorEditor>> mEditors;
    std::map<int, std::unique_ptr<PatchControl<juce::TextButton>>> mGroupReset;
    struct Fold {
        patch::Rect origin;
        patch::Rect fullBounds;
        patch::GroupSize content;
        float startOpacity = 1.0f;
        float opacity = 1.0f;
        FoldAnimation animation;
    };
    std::map<int, Fold> mFolds;
    std::map<int, std::unique_ptr<DisclosureButton>> mDisclosure;
    std::map<int, patch::Rect> mBounds;
    juce::Component* mInputPanel = nullptr;
    juce::Component* mOutputPanel = nullptr;
    juce::Component* mPanelOverlay = nullptr;
    std::vector<juce::File> mNAMFiles;
    bool mScanning = false;
    std::set<int> mSelected;
    patch::Point mViewSize;
    float mZoom = 1.0f;
    struct Pan {
        patch::Point origin, pointer;
    };
    std::optional<Pan> mPan;
    patch::Point mPointer;
    Gesture mGesture;
    std::optional<Endpoint> mDraft;
    std::optional<Endpoint> mHover;
    std::string mPlacement;
    bool mPlacementPressed = false;
    float mPhase = 0.0f;
    float mGridOpacity = 0.0f;
    patch::Rect mGridRegion;
};
