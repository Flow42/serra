#include "PatchDocument.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace patch {
namespace {
constexpr int gap = 16;
constexpr int margin = 16 - canvasPadding;

int snap(int value, int grid) {
    return static_cast<int>(std::lround(static_cast<double>(value) / grid)) * grid;
}

Rect inCanvas(Rect bounds) {
    return bounds.withPosition(std::max(margin, bounds.getX()), std::max(margin, bounds.getY()));
}

bool occupied(Rect bounds, const std::vector<Rect>& obstacles) {
    return std::any_of(obstacles.begin(), obstacles.end(), [bounds](Rect other) { return bounds.intersects(other); });
}

int alignAxis(int start, int end, int targetStart, int targetEnd, int tolerance, int best) {
    const std::array shifts{targetStart - start, targetEnd - end, (targetStart + targetEnd - start - end) / 2,
                           targetEnd + gap - start, targetStart - gap - end};
    for (const int shift : shifts)
        if (std::abs(shift) <= tolerance && std::abs(shift) < std::abs(best)) best = shift;
    return best;
}
}

const std::array<WidgetType, 8>& widgetTypes() {
    static const std::array<WidgetType, 8> types{{
        {"input", "Input", "Signal", {192, 144}},
        {"output", "Output", "Signal", {192, 144}},
        {"input_gain", "Gain", "Dynamics", {192, 128}},
        {"noise_gate", "Noise gate", "Dynamics", {280, 216}},
        {"nam", "Neural Amp Modeler", "Amp & cabinet", {336, 128}},
        {"cabinet", "Cabinet IR", "Amp & cabinet", {272, 112}},
        {"eq", "Equalizer", "Tone", {332, 240}},
        {"waveform", "Waveform", "Analysis", {360, 196}},
    }};
    return types;
}

const WidgetType* widgetType(const std::string& id) {
    const auto& types = widgetTypes();
    const auto it = std::find_if(types.begin(), types.end(), [&](const auto& type) { return type.id == id; });
    return it == types.end() ? nullptr : &*it;
}

bool isOutputPort(Port port) {
    return port == Port::right || port == Port::bottom || port == Port::leftOut || port == Port::topOut;
}

Port sideOf(Port port) {
    return static_cast<Port>(static_cast<int>(port) % 4);
}

const Widget* Document::find(int id) const {
    const auto it = std::find_if(widgets.begin(), widgets.end(), [id](const Widget& widget) { return widget.id == id; });
    return it == widgets.end() ? nullptr : &*it;
}

Widget* Document::find(int id) { return const_cast<Widget*>(std::as_const(*this).find(id)); }

const Widget* Document::parent(int id) const {
    const auto it = std::find_if(widgets.begin(), widgets.end(), [id](const Widget& widget) {
        return std::find(widget.members.begin(), widget.members.end(), id) != widget.members.end();
    });
    return it == widgets.end() ? nullptr : &*it;
}

int Document::nextId() const {
    int id = 0;
    for (const auto& widget : widgets) id = std::max(id, widget.id);
    return id + 1;
}

bool Document::canConnect(int from, int to) const {
    const auto* source = find(from);
    const auto* target = find(to);
    if (!source || !target || from == to || parent(from) || parent(to) || !source->hasOutput() || !target->hasInput())
        return false;
    int cursor = to;
    for (size_t i = 0; i <= cables.size(); ++i) {
        if (cursor == from) return false;
        const auto next = std::find_if(cables.begin(), cables.end(), [=](Cable cable) {
            return cable.from == cursor && cable.to != to;
        });
        if (next == cables.end()) return true;
        cursor = next->to;
    }
    return false;
}

void Document::connect(Cable cable) {
    if (!canConnect(cable.from, cable.to)) return;
    std::erase_if(cables, [cable](Cable old) { return old.from == cable.from || old.to == cable.to; });
    cables.push_back(cable);
}

void Document::erase(const std::set<int>& ids, bool ungroup) {
    auto removed = ids;
    for (const auto& widget : widgets)
        if (widget.isGroup() && ids.contains(widget.id) && !ungroup)
            removed.insert(widget.members.begin(), widget.members.end());
    for (auto& widget : widgets)
        std::erase_if(widget.members, [&](int id) { return removed.contains(id); });
    std::erase_if(widgets, [&](const Widget& widget) {
        if (widget.isGroup() && widget.members.empty()) removed.insert(widget.id);
        return removed.contains(widget.id);
    });
    std::erase_if(cables, [&](Cable cable) { return removed.contains(cable.from) || removed.contains(cable.to); });
}

std::optional<std::vector<int>> Document::route() const {
    const auto start = std::find_if(widgets.begin(), widgets.end(), [](const Widget& widget) { return widget.type == "input"; });
    if (start == widgets.end()) return std::nullopt;
    std::vector<int> result;
    const Widget* current = &*start;
    for (size_t i = 0; i <= widgets.size(); ++i) {
        if (current->type == "output") return result;
        if (current->isGroup())
            for (const int id : current->members) {
                if (const auto* member = find(id); member && !member->inactive) result.push_back(id);
            }
        else
            result.push_back(current->id);
        const auto next = std::find_if(cables.begin(), cables.end(), [&](Cable cable) { return cable.from == current->id; });
        if (next == cables.end()) break;
        current = find(next->to);
        if (!current) break;
    }
    return std::nullopt;
}

std::vector<int> Document::ordered(const std::set<int>& selected) const {
    std::vector<int> result;
    for (const int id : selected) {
        if (std::any_of(cables.begin(), cables.end(), [&](Cable cable) { return cable.to == id && selected.contains(cable.from); }))
            continue;
        int next = id;
        while (selected.contains(next) && std::find(result.begin(), result.end(), next) == result.end()) {
            const auto outlet = std::find_if(cables.begin(), cables.end(), [&](Cable cable) {
                return cable.from == next && selected.contains(cable.to);
            });
            const bool connected = outlet != cables.end() || next != id;
            if (connected) result.push_back(next);
            if (outlet == cables.end()) break;
            next = outlet->to;
        }
    }
    for (const int id : selected)
        if (std::find(result.begin(), result.end(), id) == result.end()) result.push_back(id);
    return result;
}

Point minimumWidgetSize(const WidgetType& type, float fontSize, bool horizontal) {
    const std::string_view id{type.id};
    const int extra = juce::roundToInt(std::max(0.0f, fontSize - 14.0f));
    if (id == "waveform") return {256 + extra * 6, 132};
    if (id == "nam") return horizontal ? Point{344 + extra * 8, 118} : Point{312 + extra * 8, 132};
    if (id == "cabinet") return horizontal ? Point{264 + extra * 5, 96} : Point{244 + extra * 5, 124};
    const int count = id == "eq" ? 6 : id == "noise_gate" ? 4 : 1;
    const bool meter = id == "input" || id == "output";
    if (horizontal && meter) return {402 + extra * 8, 76};
    if (horizontal && count > 1) return {std::max(234, count * (120 + extra * 3) + 24), 104};
    return {232 + extra * 6, std::max(100, 54 + count * (25 + extra / 2) + (meter ? 40 : 0))};
}

Point groupSize(const Document& document, const Widget& group, GroupSize mode, bool vertical, float fontSize) {
    const int extra = juce::roundToInt(std::max(0.0f, fontSize - 14.0f));
    if (mode == GroupSize::small) return {202 + extra * 4, 56};
    const int count = static_cast<int>(group.members.size());
    if (mode == GroupSize::medium)
        return vertical ? Point{204 + extra * 5, 56 + count * (34 + extra)}
                        : Point{30 + count * (122 + extra * 5), 104};
    Point size{};
    for (const int id : group.members) {
        if (const auto* widget = document.find(id)) {
            const auto* type = widgetType(widget->type);
            if (!type) continue;
            const auto native = minimumWidgetSize(*type, fontSize);
            if (vertical) size = {std::max(size.x, native.x), size.y + native.y + gap};
            else size = {size.x + native.x + gap, std::max(size.y, native.y)};
        }
    }
    return {size.x + (vertical ? 30 : 14), size.y + (vertical ? 40 : 56)};
}

GroupSize groupModeFor(const Document& document, const Widget& group, Rect bounds, float fontSize) {
    const bool vertical = group.orientation == Orientation::vertical
        || (group.orientation == Orientation::automatic && bounds.getHeight() > bounds.getWidth());
    for (const auto mode : {GroupSize::large, GroupSize::medium})
        if (fits(groupSize(document, group, mode, vertical, fontSize), bounds)) return mode;
    return GroupSize::small;
}

Rect freePlace(Rect wanted, const std::vector<Rect>& obstacles, int grid) {
    wanted = inCanvas(wanted);
    if (!occupied(wanted, obstacles)) return wanted;
    // Search near the requested location before extending the workspace to the right.
    for (int ring = 1; ring <= 80; ++ring) {
        for (int dx = -ring; dx <= ring; ++dx) {
            for (const int dy : {-ring, ring}) {
                const auto next = inCanvas(wanted.translated(dx * grid, dy * grid));
                if (!occupied(next, obstacles)) return next;
            }
        }
        for (int dy = 1 - ring; dy < ring; ++dy) {
            for (const int dx : {-ring, ring}) {
                const auto next = inCanvas(wanted.translated(dx * grid, dy * grid));
                if (!occupied(next, obstacles)) return next;
            }
        }
    }
    int right = wanted.getX();
    for (Rect other : obstacles) right = std::max(right, other.getRight() + gap);
    return wanted.withX(right);
}

Rect snapMove(Rect wanted, const std::vector<Rect>& obstacles, const Settings& settings, Rect fallback) {
    Rect result = settings.gridSnap ? wanted.withPosition(snap(wanted.getX(), settings.grid), snap(wanted.getY(), settings.grid)) : wanted;
    if (settings.widgetSnap) {
        int dx = settings.magnet + 1, dy = dx;
        for (const auto other : obstacles) {
            if (!other.expanded(72).intersects(wanted)) continue;
            dx = alignAxis(wanted.getX(), wanted.getRight(), other.getX(), other.getRight(), settings.magnet, dx);
            dy = alignAxis(wanted.getY(), wanted.getBottom(), other.getY(), other.getBottom(), settings.magnet, dy);
        }
        if (std::abs(dx) <= settings.magnet) result.setX(wanted.getX() + dx);
        if (std::abs(dy) <= settings.magnet) result.setY(wanted.getY() + dy);
    }
    result = inCanvas(result);
    if (!occupied(result, obstacles)) return result;

    Rect best = fallback;
    int bestDistance = std::numeric_limits<int>::max();
    for (const auto other : obstacles) {
        if (!result.intersects(other)) continue;
        const std::array candidates{
            result.withX(other.getX() - result.getWidth() - gap),
            result.withX(other.getRight() + gap),
            result.withY(other.getY() - result.getHeight() - gap),
            result.withY(other.getBottom() + gap)};
        for (Rect candidate : candidates) {
            if (candidate.getX() < margin || candidate.getY() < margin || occupied(candidate, obstacles)) continue;
            const auto delta = candidate.getPosition() - wanted.getPosition();
            const int distance = std::abs(delta.x) + std::abs(delta.y);
            if (distance < bestDistance) { bestDistance = distance; best = candidate; }
        }
    }
    return best;
}

Document Document::initial() {
    Document result;
    const std::array<size_t, 6> types{0, 3, 4, 5, 6, 1};
    const std::array positions{Point{}, Point{32, 48}, Point{368, 48}, Point{32, 368}, Point{352, 368}, Point{}};
    for (size_t i = 0; i < types.size(); ++i) {
        Widget widget;
        widget.id = static_cast<int>(i + 1);
        const auto& type = widgetTypes()[types[i]];
        widget.type = type.id;
        const auto size = minimumWidgetSize(type, 14.0f);
        widget.bounds = {positions[i].x, positions[i].y, std::max(size.x, type.size.x), std::max(size.y, type.size.y)};
        result.widgets.push_back(widget);
    }
    result.cables = {{1, 2}, {2, 3}, {3, 4, Port::bottom, Port::top},
                     {4, 5}, {5, 6}};
    return result;
}

std::string Document::serialise() const {
    using nlohmann::json;
    json data = {{"version", 2}, {"widgets", json::array()}, {"cables", json::array()}};
    for (const auto& widget : widgets) {
        const auto b = widget.bounds;
        json sizes = json::array();
        for (const auto size : widget.sizes) sizes.push_back({size.x, size.y});
        data["widgets"].push_back({
            {"id", widget.id}, {"type", widget.type}, {"bounds", {b.getX(), b.getY(), b.getWidth(), b.getHeight()}},
            {"title", widget.title.toStdString()}, {"parameters", widget.parameters}, {"asset", widget.asset},
            {"bypassed", widget.bypassed}, {"inactive", widget.inactive}, {"mode", static_cast<int>(widget.size)},
            {"expandedMode", static_cast<int>(widget.expandedMode)},
            {"vertical", widget.isVertical()}, {"orientation", static_cast<int>(widget.orientation)},
            {"members", widget.members}, {"sizes", sizes}
        });
    }
    for (auto cable : cables)
        data["cables"].push_back({cable.from, cable.to, static_cast<int>(cable.outlet), static_cast<int>(cable.inlet)});
    return data.dump(2);
}

std::optional<Document> Document::parse(const std::string& text) {
    try {
        using nlohmann::json;
        const auto data = json::parse(text);
        if (data.at("version") != 2 || !data.at("widgets").is_array() || !data.at("cables").is_array()
            || data.at("widgets").size() > 256 || data.at("cables").size() > 256) return std::nullopt;
        Document doc;
        std::set<int> ids;
        std::set<std::string> endpoints;
        for (const auto& item : data.at("widgets")) {
            Widget w;
            w.id = item.at("id").get<int>();
            w.type = item.at("type").get<std::string>();
            const auto b = item.at("bounds").get<std::array<int, 4>>();
            if (w.id < 1 || w.id > 1000000000 || !ids.insert(w.id).second
                || (!w.isGroup() && !widgetType(w.type))
                || ((w.type == "input" || w.type == "output") && !endpoints.insert(w.type).second)
                || b[0] < -canvasPadding || b[1] < -canvasPadding || b[0] > 65536 || b[1] > 65536
                || b[2] < 1 || b[3] < 1 || b[2] > 65536 || b[3] > 65536) return std::nullopt;
            w.bounds = {b[0], b[1], b[2], b[3]};
            w.title = item.at("title").get<std::string>();
            w.parameters = item.at("parameters").get<std::vector<float>>();
            if (w.parameters.size() > 6 || std::any_of(w.parameters.begin(), w.parameters.end(),
                [](float value) { return !std::isfinite(value); })) return std::nullopt;
            w.asset = item.at("asset").get<std::string>();
            w.bypassed = item.at("bypassed").get<bool>();
            w.inactive = item.at("inactive").get<bool>();
            const int mode = item.at("mode").get<int>();
            if (mode < 0 || mode > 2) return std::nullopt;
            w.size = static_cast<GroupSize>(mode);
            const int expandedMode = item.value("expandedMode", static_cast<int>(GroupSize::large));
            if (expandedMode < 1 || expandedMode > 2) return std::nullopt;
            w.expandedMode = static_cast<GroupSize>(expandedMode);
            const int orientation = item.value("orientation", static_cast<int>(w.isGroup()
                ? (item.value("vertical", false) ? Orientation::vertical : Orientation::horizontal)
                : Orientation::automatic));
            if (orientation < 0 || orientation > 2) return std::nullopt;
            w.orientation = static_cast<Orientation>(orientation);
            w.members = item.at("members").get<std::vector<int>>();
            const auto sizes = item.at("sizes").get<std::array<std::array<int, 2>, 3>>();
            for (size_t i = 0; i < sizes.size(); ++i) {
                if (sizes[i][0] < 0 || sizes[i][1] < 0 || sizes[i][0] > 65536 || sizes[i][1] > 65536) return std::nullopt;
                w.sizes[i] = {sizes[i][0], sizes[i][1]};
            }
            if (w.isGroup() == w.members.empty()) return std::nullopt;
            doc.widgets.push_back(std::move(w));
        }
        std::set<int> grouped;
        for (const auto& widget : doc.widgets)
            for (int id : widget.members) {
                const auto* member = doc.find(id);
                if (!member || member->isGroup() || !member->hasInput() || !member->hasOutput()
                    || !grouped.insert(id).second) return std::nullopt;
            }
        std::vector<Rect> occupiedBounds;
        for (const auto& widget : doc.widgets) {
            if (grouped.contains(widget.id) || widget.isEndpoint()) continue;
            if (occupied(widget.bounds, occupiedBounds)) return std::nullopt;
            occupiedBounds.push_back(widget.bounds);
        }
        for (const auto& cable : data.at("cables")) {
            const auto c = cable.get<std::array<int, 4>>();
            if (c[2] < 0 || c[2] >= static_cast<int>(ports.size()) || c[3] < 0 || c[3] >= static_cast<int>(ports.size())
                || !isOutputPort(static_cast<Port>(c[2])) || isOutputPort(static_cast<Port>(c[3]))
                || !doc.canConnect(c[0], c[1])) return std::nullopt;
            if (std::any_of(doc.cables.begin(), doc.cables.end(), [&](Cable old) { return old.from == c[0] || old.to == c[1]; }))
                return std::nullopt;
            doc.cables.push_back({c[0], c[1], static_cast<Port>(c[2]), static_cast<Port>(c[3])});
        }
        return doc;
    } catch (const nlohmann::json::exception&) {
        return std::nullopt;
    }
}
}
