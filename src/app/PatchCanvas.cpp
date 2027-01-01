#include "PatchCanvas.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>

using namespace patch;

PatchCanvas::PatchCanvas(AudioEngine& audio, std::function<void()> showNAMFolders, std::function<void()> changed)
    : mAudio(audio), mShowNAMFolders(std::move(showNAMFolders)), mChanged(std::move(changed)) {
    setName("Signal routing canvas");
    setWantsKeyboardFocus(true);
    sync();
}

PatchCanvas::~PatchCanvas() {
    stopTimer();
    if (mInputPanel) mInputPanel->removeMouseListener(this);
    if (mOutputPanel) mOutputPanel->removeMouseListener(this);
    for (auto& [id, editor] : mEditors) editor->removeMouseListener(this);
}

void PatchCanvas::setNAMModels(const std::vector<juce::File>& files, bool scanning) {
    mNAMFiles = files;
    mScanning = scanning;
    for (auto& [id, editor] : mEditors) editor->setNAMModels(files, scanning);
}

void PatchCanvas::setSettings(Settings settings) {
    mSettings = settings;
    if (settings.animationSpeed == 0.0f) mFolds.clear();
    fitReadableWidgets();
    for (auto& [id, editor] : mEditors) editor->setAppearance(settings.fontSize, settings.highlight);
    layoutEndpointPanels();
    updateLayout();
}

void PatchCanvas::setEndpointPanels(juce::Component& input, juce::Component& output, juce::Component& overlay) {
    mInputPanel = &input;
    mOutputPanel = &output;
    mPanelOverlay = &overlay;
    input.addMouseListener(this, false);
    output.addMouseListener(this, false);
    layoutEndpointPanels();
}

const Widget* PatchCanvas::endpoint(bool input) const {
    for (const auto& widget : mDocument.widgets)
        if (widget.type == (input ? "input" : "output")) return &widget;
    return nullptr;
}

bool PatchCanvas::isDocked(int id) const {
    const auto* widget = mDocument.find(id);
    return widget && widget->isEndpoint();
}

std::optional<Rect> PatchCanvas::displayBounds(int id) const {
    if (const auto* widget = mDocument.find(id); widget && widget->isEndpoint()) {
        auto* panel = widget->type == "input" ? mInputPanel : mOutputPanel;
        if (!panel || panel->getLocalBounds().isEmpty()) return {};
        return getLocalArea(panel, panel->getLocalBounds().reduced(11)).toFloat()
            .transformedBy(patchTransform().inverted()).toNearestInt();
    }
    const auto it = mBounds.find(id);
    if (it == mBounds.end()) return {};
    return it->second;
}

Port PatchCanvas::displayPort(Endpoint port) const {
    const auto* widget = mDocument.find(port.id);
    if (!widget || !widget->isEndpoint()) return port.port;
    const bool input = widget->type == "input";
    return mSettings.endpointPanels == EndpointPanels::sides
        ? (input ? Port::right : Port::left) : (input ? Port::bottom : Port::top);
}

Cable PatchCanvas::displayCable(Cable cable) const {
    // Keep an opposing pair of jacks facing each other when the signal axis flips.
    const auto outlet = displayPort({cable.from, cable.outlet});
    const auto inlet = displayPort({cable.to, cable.inlet});
    const bool paired = (sideOf(cable.outlet) == Port::right && sideOf(cable.inlet) == Port::left)
        || (sideOf(cable.outlet) == Port::bottom && sideOf(cable.inlet) == Port::top);
    if (paired && outlet != cable.outlet && !isDocked(cable.to))
        return {cable.from, cable.to, outlet, outlet == Port::bottom ? Port::top : Port::left};
    if (paired && inlet != cable.inlet && !isDocked(cable.from))
        return {cable.from, cable.to, inlet == Port::top ? Port::bottom : Port::right, inlet};
    return {cable.from, cable.to, outlet, inlet};
}

void PatchCanvas::refreshAudioDevices() {
    for (auto& [id, editor] : mEditors) editor->refreshAudioDevices();
}

int PatchCanvas::expandedPanelExtent() const {
    return mSettings.endpointPanels == EndpointPanels::sides
        ? 224 + std::max(0, juce::roundToInt(mSettings.fontSize) - 14) * 4 : 104;
}

void PatchCanvas::layoutEndpointPanels() {
    if (!mInputPanel || !mOutputPanel) return;
    for (const bool input : {true, false}) {
        auto& panel = input ? *mInputPanel : *mOutputPanel;
        const auto* node = endpoint(input);
        if (!node || !mEditors.contains(node->id)) continue;
        auto& editor = *mEditors.at(node->id);
        if (editor.getParentComponent() != &panel) {
            panel.addAndMakeVisible(editor);
            editor.toBack();
        }
        const bool horizontal = mSettings.endpointPanels == EndpointPanels::topBottom;
        auto frame = panel.getLocalBounds();
        const int extent = horizontal ? frame.getHeight() : frame.getWidth();
        if (horizontal) frame.setHeight(expandedPanelExtent());
        else frame.setWidth(expandedPanelExtent());
        editor.setHorizontalLayout(horizontal);
        editor.setBounds(frame.reduced(11));
        editor.setAlpha(std::clamp(static_cast<float>(extent - 46) / static_cast<float>(expandedPanelExtent() - 46), 0.0f, 1.0f));
        editor.setVisible(extent > 46);
    }
    mInputPanel->repaint();
    mOutputPanel->repaint();
    repaintPatch();
}

void PatchCanvas::viewportMoved() {
    repaintPatch();
}

void PatchCanvas::repaintPatch() {
    repaint();
    if (mPanelOverlay) mPanelOverlay->repaint();
}

void PatchCanvas::fitReadableWidgets() {
    for (auto& widget : mDocument.widgets) {
        if (widget.isEndpoint() || !isTopLevel(widget.id)) continue;
        auto minimum = widget.isGroup()
            ? groupSize(mDocument, widget, GroupSize::small, widget.isVertical(), mSettings.fontSize)
            : minimumWidgetSize(*widgetType(widget.type), mSettings.fontSize);
        if (!widget.isGroup() && widget.size == GroupSize::small) minimum.y = 44;
        if (!fits(minimum, widget.bounds)) {
            const auto grown = widget.bounds.withSize(std::max(minimum.x, widget.bounds.getWidth()),
                                                      std::max(minimum.y, widget.bounds.getHeight()));
            widget.bounds = freePlace(grown, obstacles(widget.id), mSettings.grid);
        }
        if (widget.isGroup()) {
            const auto fitting = groupModeFor(mDocument, widget, widget.bounds, mSettings.fontSize);
            if (widget.size > fitting) widget.size = fitting;
        }
    }
}

void PatchCanvas::setViewSize(Point size) {
    if (mViewSize == size || size.x <= 0 || size.y <= 0) return;
    const bool first = mViewSize.isOrigin();
    mViewSize = size;
    updateLayout();
    if (first) {
        if (auto* view = findParentComponentOfClass<juce::Viewport>())
            view->setViewPosition(Point{}.transformedBy(patchTransform()));
    }
}

juce::AffineTransform PatchCanvas::patchTransform() const {
    return juce::AffineTransform::translation(static_cast<float>(canvasPadding), static_cast<float>(canvasPadding)).scaled(mZoom);
}

Point PatchCanvas::viewToPatch(Point position) const {
    if (const auto* view = findParentComponentOfClass<juce::Viewport>()) position += view->getViewPosition();
    return position.toFloat().transformedBy(patchTransform().inverted()).roundToInt();
}

void PatchCanvas::setZoom(float factor) {
    zoomAround(factor, mViewSize / 2);
}

void PatchCanvas::zoomAround(float factor, Point anchor) {
    auto* viewport = findParentComponentOfClass<juce::Viewport>();
    if (!viewport || mGesture.kind != Drag::none || mPan || !std::isfinite(factor)) return;
    const float next = std::clamp(factor, 0.25f, 3.0f);
    if (juce::approximatelyEqual(next, mZoom)) return;
    const auto fixed = (viewport->getViewPosition() + anchor).toFloat().transformedBy(patchTransform().inverted());
    mZoom = next;
    updateLayout();
    viewport->setViewPosition(fixed.transformedBy(patchTransform()).roundToInt() - anchor);
    mPointer = viewToPatch(anchor);
    mHover = portAt(mPointer);
    repaintPatch();
    if (mChanged) mChanged();
}

void PatchCanvas::updateMeters() {
    for (auto& [id, editor] : mEditors) {
        if (!editor->isVisible()) continue;
        editor->refreshNAMLoadStatus();
        const auto* widget = mDocument.find(id);
        if (widget->type == "input") editor->setLevels(mAudio.getLeftInputPeak());
        if (widget->type == "output") editor->setLevels(mAudio.getLeftOutputPeak(), mAudio.getRightOutputPeak());
        if (widget->type == "waveform") editor->repaint();
    }
}

void PatchCanvas::sync() {
    mFolds.clear();
    fitReadableWidgets();
    for (auto it = mEditors.begin(); it != mEditors.end();) {
        if (!mDocument.find(it->first)) it = mEditors.erase(it);
        else ++it;
    }
    std::erase_if(mProcessors, [this](const auto& pair) { return !mDocument.find(pair.first); });
    std::erase_if(mGroupReset, [this](const auto& pair) {
        const auto* widget = mDocument.find(pair.first);
        return !widget || !widget->isGroup();
    });

    std::erase_if(mDisclosure, [this](const auto& entry) {
        const auto* widget = mDocument.find(entry.first);
        return !widget || widget->isEndpoint() || !isTopLevel(entry.first);
    });

    auto& engine = mAudio.getDSPEngine();
    std::vector<std::shared_ptr<Processor>> processors, route;
    for (const auto& widget : mDocument.widgets) {
        if (widget.isGroup()) continue;
        auto& proc = mProcessors[widget.id];
        if (!proc) {
            proc = engine.createProcessor(widget.type);
            // Capture factory values before applying any saved patch, including the shared master output.
            if (!mDefaults.contains(widget.type)) {
                auto& defaults = mDefaults[widget.type];
                for (int i = 0; i < proc->getNumParameters(); ++i) defaults.push_back(proc->getParameter(i));
            }
        }
        processors.push_back(proc);
    }
    const auto path = mDocument.route();
    if (path)
        for (const int id : *path) route.push_back(mProcessors.at(id));

    {
        const juce::ScopedLock lock(mAudio.getDeviceManager().getAudioCallbackLock());
        engine.setPatch(std::move(processors), std::move(route), path.has_value());
        for (auto& widget : mDocument.widgets) {
            if (widget.isGroup()) continue;
            const auto& proc = mProcessors.at(widget.id);
            if (widget.type == "waveform" && (!path || !std::ranges::contains(*path, widget.id)))
                proc->reset();
            proc->setBypass(widget.bypassed || widget.inactive);
            for (int i = 0; i < proc->getNumParameters(); ++i) {
                const auto param = static_cast<size_t>(i);
                if (param < widget.parameters.size()) proc->setParameter(i, widget.parameters[param]);
                else widget.parameters.push_back(proc->getParameter(i));
            }
            const auto* key = widget.type == "nam" ? "model_path" : "ir_path";
            if ((widget.type == "nam" || widget.type == "cabinet") && proc->getSetting(key) != widget.asset)
                proc->setSetting(key, widget.asset);
        }
    }

    for (const auto& widget : mDocument.widgets) {
        if (!widget.isEndpoint() && isTopLevel(widget.id) && !mDisclosure.contains(widget.id)) {
            auto& button = mDisclosure[widget.id];
            button = std::make_unique<DisclosureButton>();
            button->setAlwaysOnTop(true);
            button->onClick = [this, id = widget.id] { toggleCollapse(id); };
            button->addMouseListener(this, false);
            addAndMakeVisible(*button);
        }
        if (widget.isGroup()) {
            auto& reset = mGroupReset[widget.id];
            if (!reset) {
                reset = std::make_unique<PatchControl<juce::TextButton>>("Reset");
                reset->setName("Reset group");
                reset->setTooltip("Reset all effects in this group");
                reset->onClick = [this, id = widget.id] { resetWidget(id); };
                reset->addMouseListener(this, false);
                addAndMakeVisible(*reset);
            }
            continue;
        }
        auto& editor = mEditors[widget.id];
        if (!editor) {
            const int id = widget.id;
            ProcessorEditor::Actions actions{
                [this] { mParameterBefore = mDocument; },
                [this] {
                    if (!mParameterBefore) return;
                    auto before = std::move(*mParameterBefore);
                    mParameterBefore.reset();
                    record(std::move(before));
                },
                [this, id](int index, float value) { setParameter(id, index, value); },
                [this, id](bool value) { setBypass(id, value); },
                [this, id](const std::string& file) { setAsset(id, file); },
                mShowNAMFolders,
                [this, id] { resetWidget(id); }
            };
            auto* devices = widget.isEndpoint() ? &mAudio.getDeviceManager() : nullptr;
            auto* sine = widget.type == "input" ? &mAudio.getSineInput() : nullptr;
            editor = std::make_unique<ProcessorEditor>(mProcessors.at(id), devices, sine, std::move(actions));
            editor->setName(widget.name());
            editor->setComponentID("widget-" + juce::String(id));
            editor->addMouseListener(this, true);
            editor->setAppearance(mSettings.fontSize, mSettings.highlight);
            editor->setNAMModels(mNAMFiles, mScanning);
            addChildComponent(*editor);
        }
        editor->refresh();
    }
    std::erase_if(mSelected, [this](int id) { return !mDocument.find(id); });
    layoutEndpointPanels();
    updateLayout();
    if (mChanged) mChanged();
}

void PatchCanvas::layoutGroup(const Widget& group) {
    if (group.size == GroupSize::small || group.members.empty()) return;
    auto area = group.bounds.reduced(15, 11);
    area.removeFromTop(34);
    const bool vertical = group.isVertical();
    const int count = static_cast<int>(group.members.size());
    const int length = vertical ? area.getHeight() : area.getWidth();
    if (group.size == GroupSize::medium) {
        for (int i = 0; i < count; ++i) {
            const int extent = (i + 1) * length / count - i * length / count;
            auto slot = vertical ? area.removeFromTop(extent) : area.removeFromLeft(extent);
            mBounds[group.members[static_cast<size_t>(i)]] = slot.reduced(vertical ? 0 : 4, vertical ? 3 : 0);
        }
        return;
    }

    // Reserve each child's full readable controls before sharing any spare space.
    const auto minimum = groupSize(mDocument, group, GroupSize::large, vertical, mSettings.fontSize);
    int extra = vertical ? group.bounds.getHeight() - minimum.y : group.bounds.getWidth() - minimum.x;
    std::vector<Point> sizes;
    sizes.reserve(group.members.size());
    for (const int id : group.members) {
        const auto& type = *widgetType(mDocument.find(id)->type);
        auto native = minimumWidgetSize(type, mSettings.fontSize);
        if (!vertical) {
            const auto row = minimumWidgetSize(type, mSettings.fontSize, true);
            if (row.y <= area.getHeight() && row.x - native.x <= extra) {
                extra -= row.x - native.x;
                native.x = row.x;
            }
        }
        sizes.push_back(native);
    }
    for (int i = 0; i < count; ++i) {
        const auto id = group.members[static_cast<size_t>(i)];
        const auto native = sizes[static_cast<size_t>(i)];
        const int share = (i + 1) * extra / count - i * extra / count;
        const int extent = (vertical ? native.y : native.x) + share;
        mBounds[id] = vertical ? area.removeFromTop(extent) : area.removeFromLeft(extent);
        if (vertical) area.removeFromTop(16);
        else area.removeFromLeft(16);
    }
}

void PatchCanvas::updateLayout() {
    mBounds.clear();
    auto size = Point{static_cast<int>(std::ceil(static_cast<float>(mViewSize.x) / mZoom)),
                      static_cast<int>(std::ceil(static_cast<float>(mViewSize.y) / mZoom))};
    const auto transform = patchTransform();
    for (const auto& widget : mDocument.widgets) {
        if (!isTopLevel(widget.id) || widget.isEndpoint()) continue;
        auto frame = widget.bounds;
        if (auto fold = mFolds.find(widget.id); fold != mFolds.end()) {
            const float progress = fold->second.animation.progress(mSettings.animationSpeed);
            if (progress >= 1.0f) mFolds.erase(fold);
            else {
                auto& state = fold->second;
                state.opacity = juce::jmap(progress, state.startOpacity, widget.size == GroupSize::small ? 0.0f : 1.0f);
                const auto from = state.origin.toFloat();
                const auto to = widget.bounds.toFloat();
                const auto mix = [progress](float a, float b) { return juce::roundToInt(juce::jmap(progress, a, b)); };
                frame = {mix(from.getX(), to.getX()), mix(from.getY(), to.getY()),
                         mix(from.getWidth(), to.getWidth()), mix(from.getHeight(), to.getHeight())};
            }
        }
        mBounds[widget.id] = frame;
        const bool closed = widget.size == GroupSize::small;
        const int y = frame.getY() + headerHeight(widget) / 2 - 12;
        if (mDisclosure.contains(widget.id)) {
            auto& button = *mDisclosure.at(widget.id);
            button.describe(widget.name(), closed);
            button.setBounds(frame.getX() + 9, y, 24, 24);
            button.setTransform(transform);
            button.setInterceptsMouseClicks(mPlacement.empty(), mPlacement.empty());
        }
        if (widget.isGroup()) {
            if (const auto it = mFolds.find(widget.id); it != mFolds.end()) {
                auto content = widget;
                content.size = it->second.content;
                content.bounds = it->second.fullBounds.withPosition(frame.getPosition());
                layoutGroup(content);
            } else {
                layoutGroup(widget);
            }
            if (mGroupReset.contains(widget.id)) {
                auto& button = *mGroupReset.at(widget.id);
                button.setBounds(frame.getRight() - 69, y, 54, 24);
                button.setTransform(transform);
                button.setInterceptsMouseClicks(mPlacement.empty(), mPlacement.empty());
            }
        }
        size.x = std::max(size.x, widget.bounds.getRight() + 40);
        size.y = std::max(size.y, widget.bounds.getBottom() + 40);
    }
    if (mGesture.kind == Drag::member && mGesture.moved && !mGesture.visual.isEmpty())
        mBounds[mGesture.id] = mGesture.visual;
    for (auto& [id, editor] : mEditors) {
        if (isDocked(id)) continue;
        const auto* group = mDocument.parent(id);
        const auto location = mBounds.find(id);
        const auto& card = group ? *group : *mDocument.find(id);
        const auto fold = mFolds.find(card.id);
        const bool animating = fold != mFolds.end();
        const auto mode = animating ? fold->second.content : card.size;
        auto frame = location != mBounds.end() ? location->second : Rect{};
        if (group && animating) frame = frame.getIntersection(mBounds.at(group->id).reduced(8));
        const bool full = !frame.isEmpty() && mode == GroupSize::large;
        editor->setVisible(full);
        if (full) {
            const auto bounds = animating && !group
                ? fold->second.fullBounds.withPosition(frame.getPosition()) : location->second;
            const float opacity = animating ? fold->second.opacity : 1.0f;
            const auto& type = *widgetType(mDocument.find(id)->type);
            const auto horizontal = minimumWidgetSize(type, mSettings.fontSize, true);
            editor->setHorizontalLayout((!group || !group->isVertical()) && fits(horizontal, bounds));
            editor->setCardBounds(frame, bounds);
            editor->setTransform(transform);
            editor->setInterceptsMouseClicks(!animating && mPlacement.empty(), !animating && mPlacement.empty());
            const bool moving = mGesture.moved && (mGesture.kind == Drag::move || mGesture.kind == Drag::member);
            editor->setAlpha(moving && mGesture.id != id && (!group || group->id != mGesture.id) ? 0.63f : opacity);
            if (mGesture.id == id) editor->toFront(false);
        }
    }
    size = (size + Point{2 * canvasPadding, 2 * canvasPadding}).transformedBy(juce::AffineTransform::scale(mZoom));
    if (getWidth() != size.x || getHeight() != size.y) setSize(size.x, size.y);
    repaintPatch();
}

void PatchCanvas::remember(std::vector<Document>& history, Document doc) {
    if (history.size() >= 80) history.erase(history.begin());
    history.push_back(std::move(doc));
}

void PatchCanvas::record(Document before) {
    if (before == mDocument) return;
    remember(mUndo, std::move(before));
    mRedo.clear();
    if (mChanged) mChanged();
}

void PatchCanvas::restore(Document doc) {
    mGesture = {};
    mDraft.reset();
    mHover.reset();
    mPlacement.clear();
    mPlacementPressed = false;
    mParameterBefore.reset();
    for (const auto& widget : doc.widgets) {
        const auto* current = mDocument.find(widget.id);
        if (current && current->type != widget.type) {
            mEditors.erase(widget.id);
            mProcessors.erase(widget.id);
        }
    }
    mDocument = std::move(doc);
    sync();
}

void PatchCanvas::undo() {
    if (!canUndo()) return;
    remember(mRedo, mDocument);
    auto previous = std::move(mUndo.back());
    mUndo.pop_back();
    restore(std::move(previous));
}

void PatchCanvas::redo() {
    if (!canRedo()) return;
    remember(mUndo, mDocument);
    auto next = std::move(mRedo.back());
    mRedo.pop_back();
    restore(std::move(next));
}

bool PatchCanvas::load(const std::string& data) {
    auto before = mDocument;
    if (auto parsed = Document::parse(data)) {
        mSelected.clear();
        restore(std::move(*parsed));
        record(std::move(before));
        return true;
    }
    // Version 1 stores a linear processor chain. Import it into an equivalent patch.
    try {
        const auto legacy = nlohmann::json::parse(data);
        if (legacy.at("version") != 1) return false;
        Document doc;
        const auto append = [&](const std::string& type, const nlohmann::json& item) {
            const auto* info = widgetType(type);
            Widget w;
            w.id = doc.nextId();
            w.type = type;
            w.bounds = freePlace({48 + ((w.id - 1) % 3) * 352, 48 + ((w.id - 1) / 3) * 272, info->size.x, info->size.y},
                {}, mSettings.grid);
            w.bypassed = item.value("bypassed", false);
            if (type == "nam") w.asset = item.value("model_path", "");
            if (type == "cabinet") w.asset = item.value("ir_path", "");
            auto proc = mAudio.getDSPEngine().createProcessor(type);
            const auto values = item.value("params", nlohmann::json::object());
            for (int i = 0; i < proc->getNumParameters(); ++i)
                w.parameters.push_back(values.value(proc->getParameterName(i), proc->getParameter(i)));
            if (!doc.widgets.empty()) doc.cables.push_back({doc.widgets.back().id, w.id});
            doc.widgets.push_back(std::move(w));
        };
        append("input", nlohmann::json::object());
        bool first = true;
        for (const auto& item : legacy.at("processors")) {
            const auto type = item.at("id").get<std::string>();
            if (!widgetType(type) || type == "input" || type == "output") continue;
            if (first && type == "input_gain") doc.widgets.clear();
            append(first && type == "input_gain" ? "input" : type, item);
            first = false;
        }
        append("output", legacy.value("output_processor", nlohmann::json::object()));
        mSelected.clear();
        restore(std::move(doc));
        record(std::move(before));
        return true;
    } catch (const nlohmann::json::exception&) {
        return false;
    }
}

std::vector<Rect> PatchCanvas::obstacles(int except) const {
    std::vector<Rect> result;
    for (const auto& widget : mDocument.widgets)
        if (widget.id != except && isTopLevel(widget.id) && !widget.isEndpoint()) result.push_back(widget.bounds);
    return result;
}

Rect PatchCanvas::placementBounds(const WidgetType& type, Point position) const {
    const auto minimum = minimumWidgetSize(type, mSettings.fontSize);
    const Rect wanted{position.x, position.y, std::max(minimum.x, type.size.x), std::max(minimum.y, type.size.y)};
    const auto blocked = obstacles();
    const auto snapped = snapMove(wanted, blocked, mSettings, {});
    return snapped.isEmpty() ? freePlace(wanted, blocked, mSettings.grid) : snapped;
}

void PatchCanvas::addWidget(const std::string& type, Point position) {
    const auto* definition = widgetType(type);
    if (!definition || mDocument.widgets.size() >= 256) return;
    if ((type == "input" || type == "output") && std::any_of(mDocument.widgets.begin(), mDocument.widgets.end(),
        [&](const Widget& w) { return w.type == type; })) return;
    auto before = mDocument;
    Widget widget;
    widget.id = mDocument.nextId();
    widget.type = type;
    widget.bounds = widget.isEndpoint() ? Rect{0, 0, definition->size.x, definition->size.y}
                                        : placementBounds(*definition, position);
    mSelected = {widget.id};
    mDocument.widgets.push_back(std::move(widget));
    sync();
    record(std::move(before));
}

void PatchCanvas::setControlsInteractive(bool enabled) {
    for (auto& [id, editor] : mEditors)
        if (!isDocked(id)) editor->setInterceptsMouseClicks(enabled, enabled);
    for (auto& [id, reset] : mGroupReset) reset->setInterceptsMouseClicks(enabled, enabled);
    for (auto& [id, button] : mDisclosure) button->setInterceptsMouseClicks(enabled, enabled);
}

void PatchCanvas::setParameter(int id, int index, float value) {
    std::optional<Document> before;
    if (!mParameterBefore) before = mDocument;
    const auto param = static_cast<size_t>(index);
    {
        const juce::ScopedLock lock(mAudio.getDeviceManager().getAudioCallbackLock());
        auto& processor = *mProcessors.at(id);
        processor.setParameter(index, value);
        mDocument.find(id)->parameters[param] = processor.getParameter(index);
    }
    if (before) record(std::move(*before));
}

void PatchCanvas::resetWidget(int id) {
    const auto* target = mDocument.find(id);
    if (!target) return;
    auto before = mDocument;
    const auto reset = [this](Widget& widget) {
        if (widget.type == "waveform") mProcessors.at(widget.id)->reset();
        widget.parameters = mDefaults.at(widget.type);
        widget.asset.clear();
        widget.bypassed = false;
    };
    if (target->isGroup()) {
        for (const int member : target->members) reset(*mDocument.find(member));
    } else {
        reset(*mDocument.find(id));
    }
    if (before == mDocument) return;
    sync();
    record(std::move(before));
}

void PatchCanvas::setAsset(int id, const std::string& file) {
    auto before = mDocument;
    auto& widget = *mDocument.find(id);
    widget.asset = file;
    {
        const juce::ScopedLock lock(mAudio.getDeviceManager().getAudioCallbackLock());
        mProcessors.at(id)->setSetting(widget.type == "nam" ? "model_path" : "ir_path", file);
    }
    record(std::move(before));
}

void PatchCanvas::setBypass(int id, bool bypass) {
    auto before = mDocument;
    auto& widget = *mDocument.find(id);
    widget.inactive = false;
    widget.bypassed = bypass;
    sync();
    record(std::move(before));
}

void PatchCanvas::removeSelected() {
    if (mSelected.empty()) return;
    auto before = mDocument;
    mDocument.erase(mSelected);
    mSelected.clear();
    mDraft.reset();
    sync();
    record(std::move(before));
}

bool PatchCanvas::canGroup() const {
    return mSelected.size() >= 2 && std::all_of(mSelected.begin(), mSelected.end(), [this](int id) {
        const auto* w = mDocument.find(id);
        return w && isTopLevel(id) && !w->isGroup() && w->hasInput() && w->hasOutput();
    });
}

void PatchCanvas::groupSelection() {
    if (!canGroup()) return;
    auto before = mDocument;
    Widget group;
    group.id = mDocument.nextId();
    group.type = "group";
    int number = 1;
    do {
        group.title = "Group " + juce::String(number++);
    } while (std::any_of(mDocument.widgets.begin(), mDocument.widgets.end(),
        [&](const Widget& widget) { return widget.isGroup() && widget.title == group.title; }));
    group.members = mDocument.ordered(mSelected);
    auto position = mDocument.find(group.members.front())->bounds.getPosition();
    Rect selection;
    for (const int id : group.members) {
        auto* member = mDocument.find(id);
        if (member->size == GroupSize::small) {
            member->size = GroupSize::large;
            const auto expanded = member->sizes[static_cast<size_t>(GroupSize::large)];
            member->bounds.setHeight(std::max(1, expanded.y));
        }
        position.x = std::min(position.x, member->bounds.getX());
        position.y = std::min(position.y, member->bounds.getY());
        selection = selection.getUnion(member->bounds);
        member->inactive = std::none_of(mDocument.cables.begin(), mDocument.cables.end(),
            [id](Cable cable) { return cable.from == id || cable.to == id; });
    }
    const bool vertical = selection.getHeight() > selection.getWidth();
    std::stable_partition(group.members.begin(), group.members.end(), [this](int id) { return !mDocument.find(id)->inactive; });
    std::optional<Cable> incoming, outgoing;
    for (int id : group.members) {
        for (auto cable : mDocument.cables) {
            if (!incoming && cable.to == id && !mSelected.contains(cable.from)) incoming = cable;
            if (cable.from == id && !mSelected.contains(cable.to)) outgoing = cable;
        }
    }
    std::erase_if(mDocument.cables, [this](Cable cable) {
        return mSelected.contains(cable.from) || mSelected.contains(cable.to);
    });
    const auto size = groupSize(mDocument, group, group.size, vertical, mSettings.fontSize);
    mDocument.widgets.push_back(group);
    mDocument.find(group.id)->bounds = freePlace({position.x, position.y, size.x, size.y}, obstacles(group.id), mSettings.grid);
    if (incoming) { incoming->to = group.id; mDocument.connect(*incoming); }
    if (outgoing) { outgoing->from = group.id; mDocument.connect(*outgoing); }
    mSelected = {group.id};
    sync();
    record(std::move(before));
    renameGroup(group.id);
}

void PatchCanvas::ungroup(int id) {
    const auto* group = mDocument.find(id);
    if (!group || !group->isGroup()) return;
    auto before = mDocument;
    const auto members = group->members;
    const auto origin = group->bounds.getPosition();
    auto blocked = obstacles(id);
    std::optional<Cable> incoming, outgoing;
    for (auto cable : mDocument.cables) {
        if (cable.to == id) incoming = cable;
        if (cable.from == id) outgoing = cable;
    }
    mDocument.erase({id}, true);
    std::vector<int> active;
    mSelected.clear();
    for (int child : members) {
        auto* widget = mDocument.find(child);
        const auto size = widgetType(widget->type)->size;
        const auto previous = mBounds.find(child);
        const auto position = previous == mBounds.end() ? origin : previous->second.getPosition();
        widget->bounds = freePlace({position.x, position.y, size.x, size.y}, blocked, mSettings.grid);
        blocked.push_back(widget->bounds);
        if (!widget->inactive) active.push_back(child);
        widget->inactive = false;
        mSelected.insert(child);
    }
    if (!active.empty()) {
        if (incoming) { incoming->to = active.front(); mDocument.connect(*incoming); }
        for (size_t i = 1; i < active.size(); ++i) mDocument.connect({active[i - 1], active[i]});
        if (outgoing) { outgoing->from = active.back(); mDocument.connect(*outgoing); }
    }
    sync();
    record(std::move(before));
}

void PatchCanvas::renameGroup(int id) {
    const auto* group = mDocument.find(id);
    if (!group || !isShowing()) return;
    auto* dialog = new juce::AlertWindow("Group name", "Name this group", juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("title", group->title, "Name");
    dialog->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([owner = SafePointer<PatchCanvas>(this), dialog, id](int result) {
        auto* canvas = owner.getComponent();
        if (!canvas || result != 1) return;
        auto* widget = canvas->mDocument.find(id);
        if (!widget) return;
        const auto title = dialog->getTextEditorContents("title").trim().substring(0, 80);
        if (title.isEmpty()) return;
        auto before = canvas->mDocument;
        widget->title = title;
        canvas->record(std::move(before));
        canvas->repaint();
    }), true);
}

int PatchCanvas::headerHeight(const Widget& widget) const {
    if (widget.size != GroupSize::small) return 40;
    const auto fold = mFolds.find(widget.id);
    if (fold == mFolds.end()) return widget.bounds.getHeight();
    return juce::roundToInt(juce::jmap(fold->second.opacity, static_cast<float>(widget.bounds.getHeight()), 40.0f));
}

void PatchCanvas::animateFold(const Widget& before) {
    const auto& target = *mDocument.find(before.id);
    if (mSettings.animationSpeed > 0.0f && mBounds.contains(before.id) && before != target) {
        const auto& expanded = target.size == GroupSize::small ? before : target;
        const auto prior = mFolds.find(before.id);
        float initial = before.size == GroupSize::small ? 0.0f : 1.0f;
        if (prior != mFolds.end()) initial = prior->second.opacity;
        mFolds[before.id] = {mBounds.at(before.id), expanded.bounds, expanded.size, initial, initial, {}};
        updateAnimation();
    }
    updateLayout();
}

void PatchCanvas::toggleCollapse(int id) {
    auto* widget = mDocument.find(id);
    if (!widget || widget->isEndpoint() || !isTopLevel(id)) return;
    const bool expand = widget->size == GroupSize::small;
    if (widget->isGroup()) {
        setGroupSize(id, expand ? widget->expandedMode : GroupSize::small, widget->orientation);
        return;
    }
    auto before = mDocument;
    auto& expanded = widget->sizes[static_cast<size_t>(GroupSize::large)];
    if (expand) {
        const auto minimum = minimumWidgetSize(*widgetType(widget->type), mSettings.fontSize);
        const auto full = widget->bounds.withSize(std::max(minimum.x, expanded.x), std::max(minimum.y, expanded.y));
        widget->bounds = freePlace(full, obstacles(id), mSettings.grid);
        expanded = {};
        widget->size = GroupSize::large;
    } else {
        expanded = {widget->bounds.getWidth(), widget->bounds.getHeight()};
        widget->bounds.setHeight(44);
        widget->size = GroupSize::small;
    }
    animateFold(*before.find(id));
    record(std::move(before));
}

void PatchCanvas::setGroupSize(int id, GroupSize size, Orientation orientation) {
    auto* group = mDocument.find(id);
    if (!group || !group->isGroup()) return;
    auto before = mDocument;
    group->sizes[static_cast<size_t>(group->size)] = {group->bounds.getWidth(), group->bounds.getHeight()};
    if (group->orientation != orientation) {
        group->sizes[static_cast<size_t>(GroupSize::large)] = {};
        group->sizes[static_cast<size_t>(GroupSize::medium)] = {};
        group->orientation = orientation;
    }
    if (size == GroupSize::small && group->size != GroupSize::small) group->expandedMode = group->size;
    group->size = size;
    auto extent = group->sizes[static_cast<size_t>(size)];
    const auto minimum = groupSize(mDocument, *group, size, group->isVertical(), mSettings.fontSize);
    extent = {std::max(extent.x, minimum.x), std::max(extent.y, minimum.y)};
    if (group->orientation == Orientation::automatic && size != GroupSize::small) {
        if (group->isVertical()) extent.y = std::max(extent.y, extent.x + 1);
        else extent.x = std::max(extent.x, extent.y);
    }
    group->bounds = freePlace(group->bounds.withSize(extent.x, extent.y), obstacles(id), mSettings.grid);
    if (size == GroupSize::small) mSelected = {id};
    animateFold(*before.find(id));
    record(std::move(before));
}

void PatchCanvas::disconnect(int id) {
    auto before = mDocument;
    std::erase_if(mDocument.cables, [id](Cable cable) { return cable.from == id || cable.to == id; });
    sync();
    record(std::move(before));
}
