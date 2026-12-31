#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>

// Sample elapsed time rather than counting timer ticks so a busy frame cannot slow a fold.
struct FoldAnimation {
    double start = juce::Time::getMillisecondCounterHiRes();

    float progress(float speed) const {
        if (speed <= 0.0f) return 1.0f;
        const double t = std::clamp((juce::Time::getMillisecondCounterHiRes() - start) * speed / 180.0, 0.0, 1.0);
        return static_cast<float>(1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t));
    }
};

class DisclosureButton : public juce::TextButton {
public:
    void describe(const juce::String& name, bool collapsed) {
        const auto action = (collapsed ? "Expand " : "Collapse ") + name;
        setName(action);
        setTooltip(action);
        setToggleState(collapsed, juce::dontSendNotification);
    }

    void paintButton(juce::Graphics& g, bool hover, bool down) override {
        const auto ink = findColour(juce::Label::textColourId);
        auto box = getLocalBounds().toFloat().reduced(1);
        g.setColour(ink.withAlpha(down ? 0.19f : hover ? 0.13f : 0.055f));
        g.fillRoundedRectangle(box, 6);
        if (hasKeyboardFocus(true)) {
            g.setColour(ink);
            g.drawRoundedRectangle(box, 6, 1);
        }
        auto centre = box.getCentre();
        const bool labelled = getButtonText().isNotEmpty();
        if (labelled) {
            centre.x = 14.0f;
            g.setColour(ink);
            g.setFont(juce::Font(juce::FontOptions(15.0f)));
            g.drawText(getButtonText(), box.withTrimmedLeft(26), juce::Justification::centredLeft);
        }
        const bool sideways = labelled ? !getToggleState() : getToggleState();
        juce::Path chevron;
        chevron.startNewSubPath(-4, -2);
        chevron.lineTo(0, 2);
        chevron.lineTo(4, -2);
        g.setColour(ink);
        g.strokePath(chevron, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                     juce::AffineTransform::rotation(sideways ? -juce::MathConstants<float>::halfPi : 0.0f)
                         .translated(centre.x, centre.y));
    }
};
