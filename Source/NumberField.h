#pragma once

#include "FineSlider.h"
#include "UiCommon.h"

namespace sl::ui
{

/** A number you type or drag, as on a lighting desk (grandMA, onPC): a box with the value and its unit, right-aligned.
    Click it and type (Return sets it, Esc leaves it); drag up or right to raise it, down or left to lower it (Shift: ten
    times finer); the arrow keys and the mouse wheel step it (FineSlider). For settings that are numbers: DMX
    addresses, how many, angles, sizes. The LED bars stay for what really is a level (volumes, brightness, meters). */
class NumberField : public FineSlider
{
public:
    NumberField()
    {
        // the bar style keeps JUCE's value box over the whole control and hands its mouse to us: a click types, a drag sets
        setSliderStyle (juce::Slider::LinearBarVertical);
        setTextBoxStyle (juce::Slider::TextBoxLeft, false, 80, 20);
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setScrollWheelEnabled (true);
        styleBox();
    }

    /** How far one pixel of dragging goes (default: the whole range in about 300 px, at least one step). */
    void setDragStep (double perPixel) { dragPerPixel = perPixel; }

    void lookAndFeelChanged() override
    {
        FineSlider::lookAndFeelChanged();
        styleBox();
    }

    void paint (juce::Graphics& g) override
    {
        // a field: a recessed box, its outline brighter while the mouse is over it or it's being set
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool live = isEnabled() && (isMouseOverOrDragging (true) || hasKeyboardFocus (true));
        g.setColour (isPlain() ? colours::panelHi : colours::bg);   // (Plain: fields are recessed wells, like the other boxes)
        g.fillRect (r);
        g.setColour (! isEnabled() ? colours::outline.withMultipliedAlpha (0.5f) : live ? colours::text : colours::outline);
        g.drawRect (r, 1.0f);
        // the drag handle: a small up/down mark at the left
        g.setColour ((isEnabled() ? colours::dim : colours::outline));
        const float cx = r.getX() + 9.0f, cy = r.getCentreY();
        juce::Path p;
        p.addTriangle (cx - 3.5f, cy - 2.0f, cx + 3.5f, cy - 2.0f, cx, cy - 6.0f);
        p.addTriangle (cx - 3.5f, cy + 2.0f, cx + 3.5f, cy + 2.0f, cx, cy + 6.0f);
        g.fillPath (p);
    }

    void resized() override
    {
        FineSlider::resized();
        if (auto* box = valueBox()) box->setBounds (getLocalBounds().withTrimmedLeft (18));
    }

    void mouseDown (const juce::MouseEvent& raw) override
    {
        if (! isEnabled()) return;
        const auto e = raw.getEventRelativeTo (this);
        startValue = getValue();
        moved = 0.0;
        lastPos = e.position;
        dragging = false;
    }

    void mouseDrag (const juce::MouseEvent& raw) override
    {
        if (! isEnabled()) return;
        const auto e = raw.getEventRelativeTo (this);
        const auto d = e.position - lastPos;
        lastPos = e.position;
        moved += (double) (d.x - d.y) * (e.mods.isShiftDown() ? 0.1 : 1.0);
        if (! dragging && std::abs (moved) < 3.0) return;   // a click that wobbled is still a click (it types)
        if (! dragging) { dragging = true; startedDragging(); }
        const double per = dragPerPixel > 0.0 ? dragPerPixel : juce::jmax (step(), (getMaximum() - getMinimum()) / 300.0);
        setValue (startValue + moved * per, juce::sendNotificationSync);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging) stoppedDragging();
        dragging = false;
    }

    void mouseDoubleClick (const juce::MouseEvent&) override {}

private:
    juce::Label* valueBox() const
    {
        for (auto* c : getChildren())
            if (auto* l = dynamic_cast<juce::Label*> (c)) return l;
        return nullptr;
    }
    void styleBox()
    {
        if (auto* box = valueBox())
        {
            box->setJustificationType (juce::Justification::centredRight);
            box->setBorderSize ({ 1, 4, 1, 8 });
            box->setEditable (true, true, false);   // a click types (a drag doesn't: the box gets no click then)
            box->setColour (juce::Label::textColourId, colours::bright);
            box->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
            box->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        }
    }
    double step() const { return getInterval() > 0.0 ? getInterval() : (getMaximum() - getMinimum()) / 100.0; }

    double startValue = 0.0, moved = 0.0, dragPerPixel = 0.0;
    juce::Point<float> lastPos;
    bool dragging = false;
};

} // namespace sl::ui
