#include "PatchCanvas.h"
#include <algorithm>
#include <cmath>

using namespace patch;

namespace {
using FloatPoint = juce::Point<float>;
using FloatRect = juce::Rectangle<float>;

FloatPoint normal(Port port) {
    switch (sideOf(port)) {
        case Port::left: return {-1, 0};
        case Port::top: return {0, -1};
        case Port::right: return {1, 0};
        case Port::bottom: return {0, 1};
        default: break;
    }
    return {};
}

float distanceTo(FloatRect r, FloatPoint p) {
    const auto nearest = FloatPoint{juce::jlimit(r.getX(), r.getRight(), p.x), juce::jlimit(r.getY(), r.getBottom(), p.y)};
    return p.getDistanceFrom(nearest);
}
}

juce::Point<float> PatchCanvas::portPosition(Endpoint endpoint) const {
    const auto location = displayBounds(endpoint.id);
    if (!location) return {};
    endpoint.port = displayPort(endpoint);
    const auto b = location->toFloat();
    const auto* widget = mDocument.find(endpoint.id);
    const float offset = widget && isTopLevel(endpoint.id) && widget->hasInput() && widget->hasOutput()
        ? (isOutputPort(endpoint.port) ? 6.5f : -6.5f) : 0.0f;
    const auto side = normal(endpoint.port);
    return b.getCentre() + FloatPoint{side.x * b.getWidth() * 0.5f, side.y * b.getHeight() * 0.5f}
        + FloatPoint{std::abs(side.y) * offset, std::abs(side.x) * offset};
}

void PatchCanvas::updateAnimation() {
    if (mGesture.moved && mGesture.kind != Drag::marquee) mGridOpacity = 1.0f;
    if (mSettings.animationSpeed == 0.0f) {
        if (!mGesture.moved) mGridOpacity = 0.0f;
        stopTimer();
        return;
    }
    if ((mGesture.moved || mGridOpacity > 0.0f || !mFolds.empty()) && !isTimerRunning()) startTimerHz(60);
}

void PatchCanvas::timerCallback() {
    if (!mGesture.moved)
        mGridOpacity = mSettings.animationSpeed == 0.0f ? 0.0f
            : std::max(0.0f, mGridOpacity - 0.095f * mSettings.animationSpeed);
    mPhase += 2.8f * mSettings.animationSpeed;
    if (mPhase > 100000.0f) mPhase = 0.0f;
    repaint();
    if (!mFolds.empty()) updateLayout();
    if (!mGesture.moved && mGridOpacity == 0.0f && mFolds.empty()) stopTimer();
}

void PatchCanvas::drawGrid(juce::Graphics& g) {
    const auto clip = g.getClipBounds();
    const int step = std::max(8, mSettings.grid);
    const int coarse = step * (step >= 24 ? 2 : 3);
    g.setColour(juce::Colour(0x283c7180));
    for (int x = clip.getX() / coarse * coarse; x < clip.getRight(); x += coarse)
        for (int y = clip.getY() / coarse * coarse; y < clip.getBottom(); y += coarse)
            g.fillEllipse(static_cast<float>(x) - 0.65f, static_cast<float>(y) - 0.65f, 1.3f, 1.3f);

    const auto* placement = widgetType(mPlacement);
    const auto activeRegion = placement ? placementBounds(*placement, mPointer) : mGridRegion;
    const float visibility = placement ? 0.8f : mGridOpacity;
    if (visibility <= 0.0f || activeRegion.isEmpty()) return;
    constexpr float reach = 184.0f;
    const auto area = activeRegion.expanded(static_cast<int>(reach)).getIntersection(clip);
    if (area.isEmpty()) return;
    const auto region = activeRegion.toFloat();
    for (const bool vertical : {true, false}) {
        const int from = vertical ? area.getX() : area.getY();
        const int to = vertical ? area.getRight() : area.getBottom();
        const float near = vertical ? region.getY() : region.getX();
        const float far = vertical ? region.getBottom() : region.getRight();
        const float start = near - reach, end = far + reach;
        for (int line = from / step * step; line <= to; line += step) {
            const auto point = [vertical, axis = static_cast<float>(line)](float along) {
                return vertical ? FloatPoint{axis, along} : FloatPoint{along, axis};
            };
            const auto transparent = mSettings.highlight.withAlpha(0.0f);
            juce::ColourGradient gradient(transparent, point(start), transparent, point(end), false);
            for (const float along : {near - reach * 0.65f, near - reach * 0.32f, near,
                                     far, far + reach * 0.32f, far + reach * 0.65f}) {
                const auto falloff = std::max(0.0f, 1.0f - distanceTo(region, point(along)) / reach);
                gradient.addColour((along - start) / (end - start),
                                   mSettings.highlight.withAlpha(visibility * 0.31f * falloff * falloff));
            }
            g.setGradientFill(gradient);
            g.drawLine({point(start), point(end)}, 0.8f);
        }
    }
}

void PatchCanvas::drawCable(juce::Graphics& g, FloatPoint start, FloatPoint end,
                            Port outlet, Port inlet, bool highlighted) const {
    const auto exit = normal(outlet);
    const auto entry = normal(inlet);
    const float pull = juce::jlimit(26.0f, 148.0f, start.getDistanceFrom(end) * 0.44f);
    juce::Path wire;
    wire.startNewSubPath(start);
    wire.cubicTo(start + exit * pull, end + entry * pull, end);
    const auto colour = mSettings.highlight;
    g.setColour(colour.withAlpha(highlighted ? 0.18f : 0.10f));
    g.strokePath(wire, juce::PathStrokeType(highlighted ? 9.0f : 6.0f, juce::PathStrokeType::curved));
    g.setColour(colour.withAlpha(highlighted ? 0.95f : mSettings.light ? 0.78f : 0.52f));
    g.strokePath(wire, juce::PathStrokeType(highlighted ? 2.5f : 1.55f, juce::PathStrokeType::curved));

    const auto distance = wire.getLength();
    if (distance < 19.0f) return;
    const auto head = wire.getPointAlongPath(distance - 10.0f);
    const auto tail = wire.getPointAlongPath(distance - 18.0f);
    const auto axis = (head - tail) / std::max(1.0f, head.getDistanceFrom(tail));
    const auto side = FloatPoint{-axis.y, axis.x} * 4.0f;
    juce::Path arrow;
    arrow.addTriangle(head, tail + side, tail - side);
    g.fillPath(arrow);
}

void PatchCanvas::drawWave(juce::Graphics& g, FloatRect bounds, float radius) const {
    juce::Path track;
    track.addRoundedRectangle(bounds, radius);
    const float length = track.getLength();
    if (length <= 0.0f) return;
    if (mSettings.animationSpeed <= 0.0f) {
        g.setColour(mSettings.highlight.withAlpha(0.86f));
        g.drawRoundedRectangle(bounds, radius, 1.6f);
        return;
    }

    const float position = std::fmod(mPhase, length);
    const float span = std::min(142.0f, length * 0.43f);
    constexpr int segments = 30;
    for (int i = 0; i < segments; ++i) {
        const auto progress = static_cast<float>(i) / static_cast<float>(segments);
        const auto a = std::fmod(position + progress * span, length);
        const auto b = std::fmod(position + (progress + 1.0f / segments) * span, length);
        const auto from = track.getPointAlongPath(a);
        const auto to = track.getPointAlongPath(b);
        const auto alpha = progress * progress;
        const juce::Line<float> line{from, to};
        g.setColour(mSettings.highlight.withAlpha(0.22f * alpha));
        g.drawLine(line, 8.0f);
        g.setColour(mSettings.colour(0xffffffff, 0xff142f40).interpolatedWith(mSettings.highlight, 0.36f).withAlpha(0.95f * alpha));
        g.drawLine(line, 2.1f);
    }
}

void PatchCanvas::drawCard(juce::Graphics& g, const Widget& widget, Rect bounds) {
    if (!g.clipRegionIntersects(bounds.expanded(14))) return;
    const auto* group = mDocument.parent(widget.id);
    const auto parentFold = group ? mFolds.find(group->id) : mFolds.end();
    const bool compact = group && (parentFold != mFolds.end() ? parentFold->second.content : group->size) == GroupSize::medium;
    const bool selected = mSelected.contains(widget.id);
    const bool active = mGesture.moved && mGesture.id == widget.id;
    const bool dragging = mGesture.moved && (mGesture.kind == Drag::move || mGesture.kind == Drag::member);
    const float opacity = dragging && !active && (!group || mGesture.id != group->id) ? 0.46f : 1.0f;
    const auto body = bounds.toFloat().expanded(selected ? 2.0f : 0.0f);
    const float radius = compact ? 9.0f : widget.isGroup() ? 18.0f : 14.0f;
    const auto accent = mSettings.highlight;
    if (selected) {
        juce::Path outline;
        outline.addRoundedRectangle(body, radius);
        juce::DropShadow(juce::Colours::black.withAlpha(mSettings.light ? 0.22f : 0.62f), 12, {0, 5}).drawForPath(g, outline);
    }
    for (int width = 8; width >= 2; width -= 2) {
        g.setColour(accent.withAlpha(opacity * (selected || active ? 0.065f : 0.024f)));
        g.drawRoundedRectangle(body, radius, static_cast<float>(width));
    }

    auto top = widget.isGroup() ? mSettings.colour(0xd02c4052, 0xbcddecf6) : mSettings.colour(0xd02a3b4b, 0xedffffff);
    auto bottom = mSettings.colour(0x98141f2e, 0xbcebf5fc);
    if (active) {
        top = top.interpolatedWith(accent, 0.26f);
        bottom = bottom.interpolatedWith(accent, 0.12f);
    }
    g.setGradientFill({top.withMultipliedAlpha(opacity), body.getTopLeft(),
                       bottom.withMultipliedAlpha(opacity), body.getBottomRight(), false});
    g.fillRoundedRectangle(body, radius);

    auto bevel = juce::ColourGradient(juce::Colours::white.withAlpha(opacity * 0.28f), body.getTopLeft(),
        accent.withAlpha(opacity * 0.30f), body.getBottomRight(), false);
    bevel.addColour(0.48, accent.withAlpha(opacity * 0.10f));
    g.setGradientFill(bevel);
    g.drawRoundedRectangle(body.reduced(0.6f), radius, 1.2f);
    if (selected) {
        g.setColour(accent.withAlpha(opacity * 0.75f));
        g.drawRoundedRectangle(body.reduced(0.75f), radius, 1.35f);
    }

    const bool titleOnly = !group && widget.size == GroupSize::small;
    auto header = bounds.reduced(compact ? 9 : 15, 0).removeFromTop(compact ? bounds.getHeight() : headerHeight(widget));
    if (!group) header.removeFromLeft(25);
    if (widget.isGroup()) header.removeFromRight(titleOnly ? 62 : 138);
    else if (!compact && !titleOnly) header.removeFromRight(132);
    g.setFont(juce::Font(juce::FontOptions(mSettings.fontSize + (widget.isGroup() ? 1.0f : 0.0f), juce::Font::bold)));
    g.setColour(mSettings.colour(0xfff0f8fc, 0xff153147).withAlpha(opacity * (widget.inactive ? 0.6f : 1.0f)));
    if (compact) {
        const auto textHeight = juce::roundToInt(mSettings.fontSize) + 6;
        juce::String detail;
        if (widget.inactive || widget.bypassed) detail = "Bypassed";
        else if (!widget.asset.empty()) detail = juce::File::getCurrentWorkingDirectory().getChildFile(widget.asset).getFileName();
        else if (!widget.parameters.empty())
            detail = juce::String(mProcessors.at(widget.id)->getParameterName(0)) + " " + juce::String(widget.parameters.front(), 1);
        auto summary = Rect{};
        if (group->isVertical() && header.getHeight() >= textHeight * 2)
            summary = header.removeFromBottom(header.getHeight() / 2);
        else if (!group->isVertical() && header.getWidth() >= 230)
            summary = header.removeFromRight(header.getWidth() / 2);
        if (!summary.isEmpty() && detail.isNotEmpty()) {
            g.saveState();
            g.setColour(accent.withAlpha(opacity * 0.85f));
            g.setFont(juce::Font(juce::FontOptions(mSettings.fontSize - 1.0f)));
            g.drawFittedText(detail, summary, group->isVertical() ? juce::Justification::centredLeft : juce::Justification::centredRight, 1);
            g.restoreState();
        }
    }
    g.drawFittedText(widget.name(), header, juce::Justification::centredLeft, 1);
    if (widget.isGroup() && widget.size != GroupSize::small) {
        auto meta = bounds.reduced(13, 0).removeFromTop(38);
        meta.removeFromRight(62);
        meta = meta.removeFromRight(76);
        g.setFont(juce::Font(juce::FontOptions(std::max(11.0f, mSettings.fontSize - 2.0f))));
        g.setColour(accent.withAlpha(opacity * 0.8f));
        const auto count = static_cast<int>(widget.members.size());
        g.drawFittedText(juce::String(count) + (count == 1 ? " widget" : " widgets"), meta, juce::Justification::centredRight, 1);
    }

    if (!group && (widget.isGroup() || !titleOnly) && (selected || active)) {
        const auto corner = body.getBottomRight() - FloatPoint{8, 8};
        g.setColour(accent.withAlpha(opacity * 0.7f));
        g.drawLine({corner - FloatPoint{8, 0}, corner - FloatPoint{0, 8}}, 1.2f);
        g.drawLine({corner - FloatPoint{4, 0}, corner - FloatPoint{0, 4}}, 1.2f);
    }
}

void PatchCanvas::paint(juce::Graphics& g) {
    g.fillAll(mSettings.colour(0xff101924, 0xffdfebf6));
    g.addTransform(patchTransform());
    const auto clip = g.getClipBounds().toFloat();
    const FloatPoint focus{0, 20};
    g.setGradientFill({mSettings.colour(0xff233a4a, 0xffc3dfec), focus, mSettings.colour(0xff101924, 0xffdfebf6),
                      FloatPoint{std::max(700.0f, clip.getWidth()), 480}, true});
    g.fillRect(clip);
    g.setGradientFill({mSettings.colour(0x77583f65, 0x548e96cc), FloatPoint{mViewSize.toFloat().x, 40},
                      mSettings.colour(0x00583f65, 0x008e96cc), FloatPoint{mViewSize.toFloat().x - 560.0f, 400}, true});
    g.fillRect(clip);
    drawGrid(g);

    for (const auto& saved : mDocument.cables) {
        const auto cable = displayCable(saved);
        const Endpoint source{cable.from, cable.outlet}, target{cable.to, cable.inlet};
        drawCable(g, portPosition(source), portPosition(target), cable.outlet, cable.inlet,
                  mSelected.contains(cable.from) || mSelected.contains(cable.to));
    }

    for (const auto& widget : mDocument.widgets) {
        const auto placed = mBounds.find(widget.id);
        if (placed != mBounds.end() && isTopLevel(widget.id)) drawCard(g, widget, placed->second);
    }
    for (const auto& group : mDocument.widgets) {
        if (!group.isGroup()) continue;
        const auto fold = mFolds.find(group.id);
        if (group.size == GroupSize::small && fold == mFolds.end()) continue;
        juce::Graphics::ScopedSaveState savedState(g);
        if (fold != mFolds.end()) {
            if (!g.reduceClipRegion(mBounds.at(group.id).reduced(4).withTrimmedTop(36))) continue;
            g.beginTransparencyLayer(fold->second.opacity);
        }
        const auto outlet = group.isVertical() ? Port::bottom : Port::right;
        const auto inlet = group.isVertical() ? Port::top : Port::left;
        const auto opposite = [](Port port) { return static_cast<Port>((static_cast<int>(sideOf(port)) + 2) % 4); };
        int previous = 0;
        for (const int id : group.members) {
            if (!mBounds.contains(id)) continue;
            const auto focused = mGesture.kind == Drag::member && (mGesture.id == id || mGesture.id == previous);
            if (previous)
                drawCable(g, portPosition({previous, outlet}), portPosition({id, inlet}), outlet, inlet, focused);
            previous = id;
        }
        if (!group.members.empty()) {
            for (const auto& saved : mDocument.cables) {
                const auto cable = displayCable(saved);
                if (cable.to == group.id && mBounds.contains(group.members.front()))
                    drawCable(g, portPosition({group.id, cable.inlet}), portPosition({group.members.front(), inlet}),
                              opposite(cable.inlet), inlet, false);
                if (cable.from == group.id && mBounds.contains(group.members.back()))
                    drawCable(g, portPosition({group.members.back(), outlet}), portPosition({group.id, cable.outlet}),
                              outlet, opposite(cable.outlet), false);
            }
        }
        for (const int id : group.members) {
            if (mBounds.contains(id) && mGesture.id != id) drawCard(g, *mDocument.find(id), mBounds.at(id));
        }
        if (fold != mFolds.end()) g.endTransparencyLayer();
    }
    if (mGesture.kind == Drag::member && mBounds.contains(mGesture.id))
        drawCard(g, *mDocument.find(mGesture.id), mBounds.at(mGesture.id));
}

void PatchCanvas::paintEndpointPanel(juce::Graphics& g, bool input) {
    auto& panel = input ? *mInputPanel : *mOutputPanel;
    const auto bounds = panel.getLocalBounds();
    g.setGradientFill({mSettings.colour(0xff203646, 0xfff7fbff), bounds.toFloat().getTopLeft(),
                       mSettings.colour(0xff14212f, 0xffd6e5f1), bounds.toFloat().getBottomRight(), false});
    g.fillAll();
    const auto card = bounds.reduced(11).toFloat();
    g.setGradientFill({mSettings.highlight.withAlpha(0.08f), card.getTopLeft(),
                       mSettings.colour(0x76121f30, 0x92ffffff), card.getBottomRight(), false});
    g.fillRoundedRectangle(card, 13);
    g.setColour(mSettings.highlight.withAlpha(0.23f));
    g.drawRoundedRectangle(card.reduced(0.5f), 13, 1);
    const bool sides = mSettings.endpointPanels == EndpointPanels::sides;
    const int extent = sides ? bounds.getWidth() : bounds.getHeight();
    auto label = sides ? Rect{47, 11, std::max(0, bounds.getWidth() - 56), 38} : Rect{51, 4, 110, 38};
    if (sides && extent <= 46) {
        g.setFont(juce::Font(juce::FontOptions(mSettings.fontSize, juce::Font::bold)));
        g.setColour(mSettings.colour(0xffedf8fb, 0xff173347));
        g.addTransform(juce::AffineTransform::rotation(juce::MathConstants<float>::halfPi).translated(23, 54));
        g.drawText(input ? "Input" : "Output", 0, -14, 110, 28, juce::Justification::centredLeft);
        return;
    }

    g.setFont(juce::Font(juce::FontOptions(mSettings.fontSize, juce::Font::bold)));
    g.setColour(mSettings.colour(0xffedf8fb, 0xff173347));
    g.drawText(input ? "Input" : "Output", label, juce::Justification::centredLeft);
    if (!endpoint(input) && extent > 46) {
        g.setColour(mSettings.colour(0xffbed5df, 0xff355567));
        g.drawFittedText("Add from the widget menu", bounds.reduced(22), juce::Justification::centred, 2);
    }
}

void PatchCanvas::paintEndpointConnections(juce::Graphics& g, juce::Component& overlay) {
    const auto offset = overlay.getLocalPoint(this, Point{});
    g.addTransform(patchTransform().translated(offset.toFloat()));
    // The canvas draws the middle section under the cards. Only bridge the fixed panel margins here.
    g.saveState();
    if (const auto* viewport = findParentComponentOfClass<juce::Viewport>())
        g.excludeClipRegion(getLocalArea(viewport, viewport->getLocalBounds()).toFloat()
                                .transformedBy(patchTransform().inverted()).getSmallestIntegerContainer());
    // A jack can scroll behind a dock. Keep the curve out of the fixed meter and control areas.
    for (const bool input : {true, false})
        if (const auto* node = endpoint(input))
            if (const auto card = displayBounds(node->id)) g.excludeClipRegion(*card);
    for (const auto& saved : mDocument.cables) {
        if (!isDocked(saved.from) && !isDocked(saved.to)) continue;
        const auto cable = displayCable(saved);
        const Endpoint source{cable.from, cable.outlet}, target{cable.to, cable.inlet};
        drawCable(g, portPosition(source), portPosition(target), cable.outlet, cable.inlet,
                  mSelected.contains(cable.from) || mSelected.contains(cable.to));
    }
    g.restoreState();
    for (const bool input : {true, false})
        if (const auto* node = endpoint(input)) drawPorts(g, *node);
    drawConnectionPreview(g);
}

void PatchCanvas::drawPorts(juce::Graphics& g, const Widget& widget) {
    const bool accepts = mDraft && widget.hasInput() && compatible(*mDraft, {widget.id, Port::left});
    const bool supplies = mDraft && widget.hasOutput() && compatible(*mDraft, {widget.id, Port::right});
    for (const auto port : ports) {
        if (isOutputPort(port) ? !widget.hasOutput() : !widget.hasInput()) continue;
        if (widget.isEndpoint() && displayPort({widget.id, port}) != port) continue;
        const Endpoint endpoint{widget.id, port};
        const bool hover = mHover == endpoint || mDraft == endpoint;
        const bool candidate = isOutputPort(port) ? supplies : accepts;
        const float size = (hover ? 7.0f : candidate ? 5.3f : 3.2f) / (widget.isEndpoint() ? mZoom : 1.0f);
        const auto point = portPosition(endpoint);
        if (hover || candidate) {
            g.setColour(mSettings.highlight.withAlpha(0.22f));
            g.fillEllipse({point.x - size - 4.0f, point.y - size - 4.0f, 2.0f * size + 8.0f, 2.0f * size + 8.0f});
        }
        const auto dot = FloatRect{point.x - size, point.y - size, 2.0f * size, 2.0f * size};
        g.setColour(isOutputPort(port) ? mSettings.highlight.withAlpha(hover || candidate ? 1.0f : 0.76f) : mSettings.colour(0xff13232e, 0xfff8fcff));
        g.fillEllipse(dot);
        if (!isOutputPort(port)) {
            g.setColour(mSettings.highlight.withAlpha(hover || candidate ? 1.0f : 0.7f));
            g.drawEllipse(dot, 1.4f);
        }
    }
}

void PatchCanvas::drawConnectionPreview(juce::Graphics& g) {
    if (mDraft) {
        const auto target = mHover && compatible(*mDraft, *mHover) ? portPosition(*mHover) : mPointer.toFloat();
        if (isOutputPort(mDraft->port))
            drawCable(g, portPosition(*mDraft), target, displayPort(*mDraft), mHover ? displayPort(*mHover) : Port::left, true);
        else
            drawCable(g, target, portPosition(*mDraft), mHover ? displayPort(*mHover) : Port::right, displayPort(*mDraft), true);
    }
}

void PatchCanvas::paintOverChildren(juce::Graphics& g) {
    g.addTransform(patchTransform());
    for (const auto& widget : mDocument.widgets) {
        if (widget.isEndpoint() || !isTopLevel(widget.id)) continue;
        if (!g.clipRegionIntersects(mBounds.at(widget.id).expanded(12))) continue;
        drawPorts(g, widget);
    }
    if (!mPanelOverlay) drawConnectionPreview(g);
    if (!mPlacement.empty()) {
        const auto* type = widgetType(mPlacement);
        const auto frame = placementBounds(*type, mPointer).toFloat();
        g.setColour(mSettings.highlight.withAlpha(0.12f));
        g.fillRoundedRectangle(frame, 14);
        g.setColour(mSettings.highlight.withAlpha(0.8f));
        g.drawRoundedRectangle(frame, 14, 1.6f);
        g.setFont(juce::Font(juce::FontOptions(mSettings.fontSize)));
        g.drawText(type->name, frame.reduced(12), juce::Justification::centred, false);
    }

    if (!mGesture.moved) return;
    if (mGesture.kind == Drag::marquee) {
        const auto selection = mGesture.marquee.toFloat();
        g.setColour(mSettings.highlight.withAlpha(0.12f));
        g.fillRoundedRectangle(selection, 5);
        g.setColour(mSettings.highlight.withAlpha(0.55f));
        g.drawRoundedRectangle(selection, 5, 1);
        drawWave(g, selection, 5);
    } else if (mBounds.contains(mGesture.id)) {
        if (const auto* group = mDocument.parent(mGesture.id); group && mGesture.detach < 1.0f) {
            const auto outlet = group->isVertical() ? Port::bottom : Port::right;
            const auto inlet = group->isVertical() ? Port::top : Port::left;
            const auto member = std::find(group->members.begin(), group->members.end(), mGesture.id);
            if (member != group->members.begin())
                drawCable(g, portPosition({*std::prev(member), outlet}), portPosition({*member, inlet}), outlet, inlet, true);
            if (std::next(member) != group->members.end())
                drawCable(g, portPosition({*member, outlet}), portPosition({*std::next(member), inlet}), outlet, inlet, true);
        }
        drawWave(g, mBounds.at(mGesture.id).toFloat().expanded(1.4f), 14);
        if (mGesture.detach > 0.0f) {
            const auto position = mPointer.toFloat() + FloatPoint{14, 16};
            const auto box = FloatRect{position.x, position.y, 26, 26};
            g.setColour(juce::Colour(0xff14212c).withAlpha(mGesture.detach));
            g.fillRoundedRectangle(box, 7);
            g.setColour(juce::Colour(0xffffb48e).withAlpha(mGesture.detach));
            g.drawRoundedRectangle(box, 7, 1);
            g.drawArrow({position + FloatPoint{7, 19}, position + FloatPoint{19, 7}}, 1.5f, 6, 6);
        }
    }
}
