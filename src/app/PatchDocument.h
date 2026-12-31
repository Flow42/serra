#pragma once

#include <juce_graphics/juce_graphics.h>
#include <array>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace patch {
using Rect = juce::Rectangle<int>;
using Point = juce::Point<int>;

// Keep room around the original patch for panning and placing effects on either side.
inline constexpr int canvasPadding = 2048;

enum class Port { left, top, right, bottom, leftOut, topOut, rightIn, bottomIn };
inline constexpr std::array ports{Port::left, Port::top, Port::right, Port::bottom,
                                  Port::leftOut, Port::topOut, Port::rightIn, Port::bottomIn};
enum class GroupSize { small, medium, large };
enum class Orientation { automatic, horizontal, vertical };
enum class EndpointPanels { sides, topBottom };

struct WidgetType {
    const char* id;
    const char* name;
    const char* category;
    Point size;
};

const std::array<WidgetType, 7>& widgetTypes();
const WidgetType* widgetType(const std::string& id);
bool isOutputPort(Port port);
Port sideOf(Port port);

struct Widget {
    int id{};
    std::string type;
    Rect bounds;
    juce::String title;
    std::vector<float> parameters;
    std::string asset;
    bool bypassed = false;
    bool inactive = false;
    GroupSize size = GroupSize::large;
    GroupSize expandedMode = GroupSize::large;
    Orientation orientation = Orientation::automatic;
    std::vector<int> members;
    std::array<Point, 3> sizes{};

    bool isGroup() const { return type == "group"; }
    bool isEndpoint() const { return type == "input" || type == "output"; }
    bool isVertical() const {
        return orientation == Orientation::vertical
            || (orientation == Orientation::automatic && bounds.getHeight() > bounds.getWidth());
    }
    bool hasInput() const { return type != "input"; }
    bool hasOutput() const { return type != "output"; }
    juce::String name() const { return isGroup() ? title : juce::String(widgetType(type)->name); }
    bool operator==(const Widget&) const = default;
};

struct Cable {
    int from{};
    int to{};
    Port outlet = Port::right;
    Port inlet = Port::left;
    bool operator==(const Cable&) const = default;
};

struct Settings {
    bool gridSnap = true;
    bool widgetSnap = true;
    int grid = 16;
    int magnet = 12;
    float fontSize = 14.0f;
    float animationSpeed = 1.0f;
    juce::Colour highlight{0xff88dfda};
    EndpointPanels endpointPanels = EndpointPanels::sides;
    bool light = false;

    juce::Colour colour(juce::uint32 dark, juce::uint32 daylight) const {
        return juce::Colour(light ? daylight : dark);
    }
};

struct Document {
    std::vector<Widget> widgets;
    std::vector<Cable> cables;

    Widget* find(int id);
    const Widget* find(int id) const;
    const Widget* parent(int id) const;
    int nextId() const;
    bool canConnect(int from, int to) const;
    void connect(Cable cable);
    void erase(const std::set<int>& ids, bool ungroup = false);
    std::optional<std::vector<int>> route() const;
    std::vector<int> ordered(const std::set<int>& selected) const;

    std::string serialise() const;
    static std::optional<Document> parse(const std::string& json);
    static Document initial();
    bool operator==(const Document&) const = default;
};

Point minimumWidgetSize(const WidgetType& type, float fontSize, bool horizontal = false);
Point groupSize(const Document& document, const Widget& group, GroupSize mode, bool vertical, float fontSize);
GroupSize groupModeFor(const Document& document, const Widget& group, Rect bounds, float fontSize);
inline bool fits(Point size, Rect bounds) { return size.x <= bounds.getWidth() && size.y <= bounds.getHeight(); }
Rect snapMove(Rect wanted, const std::vector<Rect>& obstacles, const Settings& settings, Rect fallback);
Rect freePlace(Rect wanted, const std::vector<Rect>& obstacles, int grid);
}
