#include "PatchCanvas.h"
#include <algorithm>
#include <cmath>
#include <utility>

using namespace patch;

namespace {
bool commandDown(const juce::ModifierKeys& keys) {
    return keys.isCtrlDown() || keys.isCommandDown();
}
}

juce::PopupMenu PatchCanvas::addMenu(Point position) {
    juce::PopupMenu result;
    juce::PopupMenu category;
    juce::String title;
    const auto owner = SafePointer<PatchCanvas>(this);
    for (const auto& type : widgetTypes()) {
        if (title != type.category) {
            if (title.isNotEmpty()) result.addSubMenu(title, category);
            title = type.category;
            category.clear();
        }
        const bool available = std::none_of(mDocument.widgets.begin(), mDocument.widgets.end(), [&](const Widget& widget) {
            return (type.id == std::string_view("input") || type.id == std::string_view("output")) && widget.type == type.id;
        });
        category.addItem(type.name, available, false, [owner, id = std::string(type.id), position] {
            if (auto* canvas = owner.getComponent()) {
                if (id == "input" || id == "output") {
                    canvas->addWidget(id, {});
                    return;
                }
                canvas->mPlacement = id;
                canvas->mPlacementPressed = false;
                canvas->mPointer = position;
                canvas->setControlsInteractive(false);
                canvas->grabKeyboardFocus();
                canvas->repaintPatch();
            }
        });
    }
    result.addSubMenu(title, category);
    return result;
}

void PatchCanvas::showAddMenu(juce::Component* anchor, Point position) {
    auto options = juce::PopupMenu::Options();
    if (anchor) options = options.withTargetComponent(anchor);
    addMenu(position).showMenuAsync(options);
}

void PatchCanvas::showContext(int id, Point position, bool atPointer) {
    juce::PopupMenu menu;
    const auto owner = SafePointer<PatchCanvas>(this);
    const auto* widget = mDocument.find(id);
    if (!widget) {
        menu.addSubMenu("Add widget", addMenu(position));
    } else {
        const auto* group = mDocument.parent(id);
        if (!group && !widget->isEndpoint())
            menu.addItem(widget->size == GroupSize::small ? "Expand" : "Collapse", [owner, id] {
                if (auto* c = owner.getComponent()) c->toggleCollapse(id);
            });
        if (widget->isGroup()) {
            menu.addItem("Rename group...", [owner, id] { if (auto* c = owner.getComponent()) c->renameGroup(id); });
            juce::PopupMenu sizes;
            const std::array names{"Small - title", "Medium - widget list", "Large - full controls"};
            for (size_t i = 0; i < names.size(); ++i) {
                const auto mode = static_cast<GroupSize>(i);
                sizes.addItem(names[i], true, mode == widget->size, [owner, id, mode, orientation = widget->orientation] {
                    if (auto* c = owner.getComponent()) c->setGroupSize(id, mode, orientation);
                });
            }
            menu.addSubMenu("Group size", sizes);
            juce::PopupMenu layout;
            const std::array directions{"Automatic (longest side)", "Horizontal", "Vertical"};
            for (size_t i = 0; i < directions.size(); ++i) {
                const auto direction = static_cast<Orientation>(i);
                layout.addItem(directions[i], true, direction == widget->orientation, [owner, id, direction] {
                    if (auto* c = owner.getComponent())
                        if (const auto* current = c->mDocument.find(id)) c->setGroupSize(id, current->size, direction);
                });
            }
            menu.addSubMenu("List direction", layout);
            menu.addItem("Ungroup", [owner, id] { if (auto* c = owner.getComponent()) c->ungroup(id); });
        } else {
            menu.addItem(widget->bypassed || widget->inactive ? "Enable processing" : "Bypass", [owner, id] {
                if (auto* c = owner.getComponent())
                    if (const auto* w = c->mDocument.find(id)) c->setBypass(id, !(w->bypassed || w->inactive));
            });
            if (group)
                menu.addItem("Remove from group", [owner, id, position] {
                    if (auto* c = owner.getComponent()) {
                        auto before = c->mDocument;
                        c->mGesture.id = id;
                        c->detachMember(position);
                        c->mGesture = {};
                        c->sync();
                        c->record(std::move(before));
                    }
                });
        }

        if (!group) {
            juce::PopupMenu output, input;
            for (const auto& other : mDocument.widgets) {
                if (mDocument.canConnect(id, other.id))
                    output.addItem(other.name(), [owner, id, target = other.id] {
                        if (auto* c = owner.getComponent()) c->connect({id, Port::right}, {target, Port::left});
                    });
                if (mDocument.canConnect(other.id, id))
                    input.addItem(other.name(), [owner, id, source = other.id] {
                        if (auto* c = owner.getComponent()) c->connect({source, Port::right}, {id, Port::left});
                    });
            }
            if (widget->hasOutput()) menu.addSubMenu("Connect output to", output, output.getNumItems() > 0);
            if (widget->hasInput()) menu.addSubMenu("Connect input from", input, input.getNumItems() > 0);
            if (std::any_of(mDocument.cables.begin(), mDocument.cables.end(), [id](Cable cable) {
                    return cable.from == id || cable.to == id;
                }))
                menu.addItem("Disconnect", [owner, id] { if (auto* c = owner.getComponent()) c->disconnect(id); });
        }
        menu.addSeparator();
        menu.addItem(mSelected.size() > 1 ? "Delete selected widgets" : "Delete widget", [owner] {
            if (auto* c = owner.getComponent()) c->removeSelected();
        });
    }
    if (canGroup())
        menu.addItem("Group selected widgets...", [owner] { if (auto* c = owner.getComponent()) c->groupSelection(); });
    if (!widget && !mSelected.empty())
        menu.addItem("Delete selected widgets", [owner] { if (auto* c = owner.getComponent()) c->removeSelected(); });
    auto options = juce::PopupMenu::Options().withTargetComponent(this);
    options = atPointer ? options.withMousePosition()
                        : options.withTargetScreenArea(juce::Rectangle<int>{}.withPosition(
                              localPointToGlobal(position.transformedBy(patchTransform()))));
    menu.showMenuAsync(options);
}

bool PatchCanvas::compatible(Endpoint start, Endpoint end) const {
    if (isOutputPort(start.port) == isOutputPort(end.port)) return false;
    if (!isOutputPort(start.port)) std::swap(start, end);
    return mDocument.canConnect(start.id, end.id);
}

void PatchCanvas::connect(Endpoint start, Endpoint end) {
    if (!compatible(start, end)) return;
    if (!isOutputPort(start.port)) std::swap(start, end);
    auto before = mDocument;
    mDocument.connect({start.id, end.id, start.port, end.port});
    mDraft.reset();
    sync();
    record(std::move(before));
}

std::optional<PatchCanvas::Endpoint> PatchCanvas::portAt(Point point) const {
    std::optional<Endpoint> nearest;
    float best = 11.0f;
    const auto* viewport = findParentComponentOfClass<juce::Viewport>();
    for (const auto& widget : mDocument.widgets) {
        if (!isTopLevel(widget.id)) continue;
        if (viewport && widget.isEndpoint() == viewport->getViewArea().contains(point.transformedBy(patchTransform()))) continue;
        for (const auto port : ports) {
            if (isOutputPort(port) ? !widget.hasOutput() : !widget.hasInput()) continue;
            if (widget.isEndpoint() && displayPort({widget.id, port}) != port) continue;
            const Endpoint endpoint{widget.id, port};
            const auto distance = portPosition(endpoint).getDistanceFrom(point.toFloat()) * (widget.isEndpoint() ? mZoom : 1.0f);
            if (distance < best) {
                best = distance;
                nearest = endpoint;
            }
        }
    }
    return nearest;
}

int PatchCanvas::widgetAt(Point point) const {
    for (const bool input : {true, false})
        if (const auto* node = endpoint(input); node && displayBounds(node->id).value_or(Rect{}).contains(point))
            return node->id;
    for (const bool member : {true, false})
        for (const auto& [id, bounds] : mBounds)
            if (member != isTopLevel(id) && bounds.contains(point)) return id;
    return 0;
}

Point PatchCanvas::eventPosition(const juce::MouseEvent& event) {
    return event.getEventRelativeTo(this).position.transformedBy(patchTransform().inverted()).roundToInt();
}

void PatchCanvas::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) {
    // Events from an editor bubble up and also reach our recursive mouse listener.
    if (event.eventComponent != this) return;
    if (event.mods.isShiftDown() || juce::approximatelyEqual(wheel.deltaY, 0.0f)) {
        Component::mouseWheelMove(event, wheel);
        return;
    }
    if (auto* view = findParentComponentOfClass<juce::Viewport>())
        zoomAround(mZoom * std::exp(wheel.deltaY * 0.9f), event.getEventRelativeTo(view).getPosition());
}

void PatchCanvas::mouseMagnify(const juce::MouseEvent& event, float factor) {
    if (event.eventComponent == this)
        if (auto* view = findParentComponentOfClass<juce::Viewport>())
            zoomAround(mZoom * factor, event.getEventRelativeTo(view).getPosition());
}

void PatchCanvas::mouseDown(const juce::MouseEvent& event) {
    if (event.mods.isMiddleButtonDown()) {
        if (mGesture.kind == Drag::none && (event.originalComponent == this || isParentOf(event.originalComponent))) {
            if (const auto* view = findParentComponentOfClass<juce::Viewport>()) {
                mPan = Pan{view->getViewPosition(), event.getScreenPosition()};
                grabKeyboardFocus();
                setMouseCursor(juce::MouseCursor::DraggingHandCursor);
            }
        }
        return;
    }
    const auto point = eventPosition(event);
    mPointer = point;
    const auto port = portAt(point);
    const int id = port ? port->id : widgetAt(point);
    if (event.mods.isPopupMenu()) {
        if (id && !mSelected.contains(id)) mSelected = {id};
        if (mChanged) mChanged();
        repaintPatch();
        showContext(id, point, true);
        return;
    }
    if (!event.mods.isLeftButtonDown()) return;
    if (isDocked(id) && !port && !mDraft) return;

    if (!mPlacement.empty()) {
        mGesture.start = point;
        mPlacementPressed = true;
        grabKeyboardFocus();
        return;
    }

    if (port) {
        grabKeyboardFocus();
        if (mDraft && compatible(*mDraft, *port)) connect(*mDraft, *port);
        else if (mDraft == port) mDraft.reset();
        else mDraft = port;
        repaintPatch();
        return;
    }
    if (mDraft) { mDraft.reset(); repaintPatch(); return; }

    const bool surface = event.originalComponent == this || dynamic_cast<ProcessorEditor*>(event.originalComponent) != nullptr;
    if (!surface) return;
    grabKeyboardFocus();
    mGesture = {};
    mGesture.id = id;
    mGesture.start = point;
    if (const auto* widget = mDocument.find(id)) {
        const bool toggle = event.mods.isShiftDown() || commandDown(event.mods);
        if (toggle && mSelected.contains(id)) {
            mSelected.erase(id);
            if (mChanged) mChanged();
            repaintPatch();
            return;
        }
        if (!toggle && !mSelected.contains(id)) mSelected.clear();
        mSelected.insert(id);
        if (const auto* parent = mDocument.parent(id); parent && mFolds.contains(parent->id)) return;
        mFolds.erase(id);
        mGesture.origin = isTopLevel(id) ? widget->bounds : mBounds.at(id);
        mGesture.before = mDocument;
        if (!isTopLevel(id)) {
            mGesture.kind = Drag::member;
        } else {
            const auto corner = mGesture.origin.getBottomRight() - point;
            const bool canResize = widget->isGroup() || widget->size != GroupSize::small;
            mGesture.kind = canResize && corner.x <= 18 && corner.y <= 18 ? Drag::resize : Drag::move;
        }
        if (event.getNumberOfClicks() == 2 && isTopLevel(id)) {
            mGesture = {};
            toggleCollapse(id);
        }
    } else {
        if (event.mods.isShiftDown() || commandDown(event.mods)) mGesture.previousSelection = mSelected;
        else mSelected.clear();
        mGesture.kind = Drag::marquee;
        mGesture.marquee = {point, point};
    }
    if (mChanged) mChanged();
    repaintPatch();
}

void PatchCanvas::mouseDrag(const juce::MouseEvent& event) {
    if (mPan) {
        if (auto* view = findParentComponentOfClass<juce::Viewport>()) {
            const auto local = event.getEventRelativeTo(view).getPosition();
            view->setViewPosition(mPan->origin + mPan->pointer - event.getScreenPosition());
            mPointer = viewToPatch(local);
            mHover = portAt(mPointer);
        }
        return;
    }
    const auto point = eventPosition(event);
    mPointer = point;
    if (mGesture.kind == Drag::none) {
        if (!mDraft && mPlacement.empty()) return;
        mHover = portAt(point);
        repaintPatch();
        return;
    }
    if (!mGesture.moved && point.getDistanceFrom(mGesture.start) < 4.0) return;
    mGesture.moved = true;
    if (auto* viewport = findParentComponentOfClass<juce::Viewport>()) {
        const auto local = event.getEventRelativeTo(viewport).getPosition();
        viewport->autoScroll(local.x, local.y, 24, 12);
    }

    switch (mGesture.kind) {
        case Drag::move: {
            auto* widget = mDocument.find(mGesture.id);
            const auto candidate = mGesture.origin.translated(point.x - mGesture.start.x, point.y - mGesture.start.y);
            widget->bounds = snapMove(candidate, obstacles(widget->id), mSettings, widget->bounds);
            mGridRegion = widget->bounds;
            break;
        }
        case Drag::resize:
            resizeWidget(point);
            break;
        case Drag::marquee:
            mGesture.marquee = {mGesture.start, point};
            mSelected = mGesture.previousSelection;
            for (const auto& widget : mDocument.widgets)
                if (!widget.isEndpoint() && isTopLevel(widget.id) && mGesture.marquee.intersects(widget.bounds)) mSelected.insert(widget.id);
            if (mChanged) mChanged();
            break;
        case Drag::member:
            moveMember(point);
            break;
        case Drag::none:
            break;
    }
    updateAnimation();
    updateLayout();
}

void PatchCanvas::mouseUp(const juce::MouseEvent& event) {
    if (mPan) {
        mPan.reset();
        setMouseCursor(juce::MouseCursor::NormalCursor);
        mouseMove(event);
        return;
    }
    if (event.mods.isPopupMenu()) return;
    if (!mPlacement.empty() && mPlacementPressed) {
        const auto point = eventPosition(event);
        const auto type = std::exchange(mPlacement, {});
        mPlacementPressed = false;
        setControlsInteractive(true);
        addWidget(type, point);
        repaintPatch();
        return;
    }
    if (mDraft && event.mouseWasDraggedSinceMouseDown()) {
        const auto target = portAt(eventPosition(event));
        if (target && compatible(*mDraft, *target)) connect(*mDraft, *target);
        return;
    }
    if (mGesture.kind == Drag::none) return;
    if (mGesture.kind == Drag::member && mGesture.detach >= 1.0f)
        detachMember(eventPosition(event));
    auto before = std::move(mGesture.before);
    const bool routingChanged = mGesture.kind == Drag::member && mGesture.moved;
    mGesture = {};
    if (routingChanged) sync();
    else updateLayout();
    if (before) record(std::move(*before));
    updateAnimation();
}

void PatchCanvas::mouseMove(const juce::MouseEvent& event) {
    mPointer = eventPosition(event);
    const auto previous = mHover;
    mHover = portAt(mPointer);
    if (mHover != previous || mDraft || !mPlacement.empty()) repaintPatch();
    const int id = widgetAt(mPointer);
    if (mHover || !mPlacement.empty()) setMouseCursor(juce::MouseCursor::CrosshairCursor);
    else if (id && !isDocked(id) && isTopLevel(id) && mBounds.at(id).getBottomRight().getDistanceFrom(mPointer) <= 23.0)
        setMouseCursor(juce::MouseCursor::BottomRightCornerResizeCursor);
    else setMouseCursor(juce::MouseCursor::NormalCursor);
}

void PatchCanvas::mouseExit(const juce::MouseEvent& event) {
    if (getLocalBounds().contains(event.getEventRelativeTo(this).getPosition())) return;
    if (mHover) { mHover.reset(); repaintPatch(); }
}

void PatchCanvas::resizeWidget(Point position) {
    auto& widget = *mDocument.find(mGesture.id);
    const auto origin = mGesture.origin;
    const auto delta = position - mGesture.start;
    const auto minimum = widget.isGroup()
        ? groupSize(mDocument, widget, GroupSize::small, widget.isVertical(), mSettings.fontSize)
        : minimumWidgetSize(*widgetType(widget.type), mSettings.fontSize);
    const auto snap = [this](int value, int lower) {
        if (!mSettings.gridSnap) return std::max(lower, value);
        const auto step = mSettings.grid;
        return std::max((lower + step - 1) / step, juce::roundToInt(static_cast<float>(value) / static_cast<float>(step))) * step;
    };
    Rect bounds;
    if (widget.isGroup()) {
        // Groups can reflow in both axes. Individual processors retain their original aspect ratio.
        bounds = origin.withSize(snap(origin.getWidth() + delta.x, minimum.x),
                                 snap(origin.getHeight() + delta.y, minimum.y));
    } else {
        const double ratio = static_cast<double>(origin.getWidth()) / origin.getHeight();
        const bool horizontal = std::abs(delta.x) >= std::abs(static_cast<double>(delta.y) * ratio);
        const int widthLimit = std::max(minimum.x, static_cast<int>(std::ceil(minimum.y * ratio)));
        const int heightLimit = std::max(minimum.y, static_cast<int>(std::ceil(minimum.x / ratio)));
        const int width = horizontal ? snap(origin.getWidth() + delta.x, widthLimit)
            : juce::roundToInt(snap(origin.getHeight() + delta.y, heightLimit) * ratio);
        bounds = origin.withSize(width, std::max(minimum.y, juce::roundToInt(width / ratio)));
    }
    const auto blocked = obstacles(widget.id);
    if (std::none_of(blocked.begin(), blocked.end(), [bounds](Rect r) { return r.intersects(bounds); })) {
        widget.bounds = bounds;
        if (widget.isGroup()) {
            const auto mode = groupModeFor(mDocument, widget, bounds, mSettings.fontSize);
            if (mode == GroupSize::small && widget.size != mode) widget.expandedMode = widget.size;
            widget.size = mode;
        }
    }
    mGridRegion = widget.bounds;
}

void PatchCanvas::moveMember(Point position) {
    auto* group = const_cast<Widget*>(mDocument.parent(mGesture.id));
    if (!group) return;
    const auto delta = position - mGesture.start;
    const auto last = mGesture.visual.isEmpty() ? mGesture.origin : mGesture.visual;
    const int distance = std::max({group->bounds.getX() - position.x, position.x - group->bounds.getRight(),
        group->bounds.getY() - position.y, position.y - group->bounds.getBottom(), 0});
    mGesture.detach = std::clamp((static_cast<float>(distance) - 18.0f) / 58.0f, 0.0f, 1.0f);
    const int resistance = juce::roundToInt(static_cast<float>(distance) * 0.18f);
    const auto soften = [](int coordinate, int lower, int upper) {
        const int boundary = std::clamp(coordinate, lower, upper);
        return juce::roundToInt(static_cast<float>(coordinate - boundary) * 0.58f);
    };
    mGesture.visual = group->isVertical()
        ? mGesture.origin.translated(position.x < group->bounds.getCentreX() ? -resistance : resistance,
            delta.y - soften(position.y, group->bounds.getY(), group->bounds.getBottom()))
        : mGesture.origin.translated(delta.x - soften(position.x, group->bounds.getX(), group->bounds.getRight()),
            position.y < group->bounds.getCentreY() ? -resistance : resistance);
    auto at = std::find(group->members.begin(), group->members.end(), mGesture.id);
    const auto centre = [group](Rect bounds) { return group->isVertical() ? bounds.getCentreY() : bounds.getCentreX(); };
    const int axis = centre(mGesture.visual) - centre(last);
    const int leading = group->isVertical() ? mGesture.visual.getBottom() : mGesture.visual.getRight();
    const int trailing = group->isVertical() ? mGesture.visual.getY() : mGesture.visual.getX();
    bool shifted = false;
    if (axis > 0) {
        while (std::next(at) != group->members.end() && leading >= centre(mBounds.at(*std::next(at)))) {
            std::iter_swap(at, std::next(at));
            ++at;
            shifted = true;
        }
    } else if (axis < 0) {
        while (at != group->members.begin() && trailing <= centre(mBounds.at(*std::prev(at)))) {
            std::iter_swap(at, std::prev(at));
            --at;
            shifted = true;
        }
    }
    if (shifted && mDocument.find(mGesture.id)->inactive)
        mDocument.find(mGesture.id)->inactive = false;
    mGridRegion = mGesture.visual;
}

void PatchCanvas::detachMember(Point position) {
    auto* group = const_cast<Widget*>(mDocument.parent(mGesture.id));
    if (!group) return;
    const int groupId = group->id;
    std::erase(group->members, mGesture.id);
    auto* widget = mDocument.find(mGesture.id);
    widget->inactive = false;
    const auto& type = *widgetType(widget->type);
    const auto minimum = minimumWidgetSize(type, mSettings.fontSize);
    const Point size{std::max(type.size.x, minimum.x), std::max(type.size.y, minimum.y)};
    widget->bounds = freePlace({position.x - size.x / 2, position.y - 20, size.x, size.y}, obstacles(widget->id), mSettings.grid);
    const int id = widget->id;
    if (group->members.empty()) mDocument.erase({groupId}, true);
    mSelected = {id};
}

bool PatchCanvas::keyPressed(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    const auto mods = key.getModifiers();
    if (commandDown(mods)) {
        if (code == '+' || code == '=' || code == juce::KeyPress::numberPadAdd) { setZoom(mZoom * 1.2f); return true; }
        if (code == '-' || code == juce::KeyPress::numberPadSubtract) { setZoom(mZoom / 1.2f); return true; }
        if (code == '0' || code == juce::KeyPress::numberPad0) { setZoom(1.0f); return true; }
    }
    if (commandDown(mods) && (key.getTextCharacter() == 'z' || key.getTextCharacter() == 'Z' || code == 'Z' || code == 'z')) {
        if (mods.isShiftDown()) redo(); else undo();
        return true;
    }
    if (commandDown(mods) && (key.getTextCharacter() == 'y' || key.getTextCharacter() == 'Y' || code == 'Y' || code == 'y')) {
        redo();
        return true;
    }
    if (code == juce::KeyPress::returnKey && !mPlacement.empty()) {
        const auto type = std::exchange(mPlacement, {});
        mPlacementPressed = false;
        setControlsInteractive(true);
        addWidget(type, mPointer);
        return true;
    }
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
        removeSelected();
        return true;
    }
    if (code == juce::KeyPress::escapeKey) {
        mPlacement.clear();
        mPlacementPressed = false;
        setControlsInteractive(true);
        mDraft.reset();
        if (mGesture.before) restore(std::move(*mGesture.before));
        mGesture = {};
        repaintPatch();
        return true;
    }
    if (code == juce::KeyPress::F10Key && mods.isShiftDown()) {
        showContext(mSelected.empty() ? 0 : *mSelected.begin(), mPointer);
        return true;
    }
    const Point direction{(code == juce::KeyPress::rightKey) - (code == juce::KeyPress::leftKey),
                          (code == juce::KeyPress::downKey) - (code == juce::KeyPress::upKey)};
    if (!direction.isOrigin() && hasKeyboardFocus(false) && !mods.isShiftDown()) {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>()) {
            viewport->setViewPosition(viewport->getViewPosition() + direction * 48);
            return true;
        }
    }
    if (!direction.isOrigin() && hasKeyboardFocus(false) && mods.isShiftDown() && mSelected.size() == 1) {
        auto* widget = mDocument.find(*mSelected.begin());
        if (widget && !widget->isEndpoint() && isTopLevel(widget->id)) {
            auto before = mDocument;
            widget->bounds = snapMove(widget->bounds.translated(direction.x * mSettings.grid, direction.y * mSettings.grid),
                                      obstacles(widget->id), mSettings, widget->bounds);
            updateLayout();
            record(std::move(before));
        }
        return true;
    }
    return false;
}
