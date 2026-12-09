#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sl::ui
{

/** A slider you can set precisely: hold Shift while dragging and it moves ten times slower (and starts from
    where the value is, instead of jumping to the mouse). Click it and the arrow keys step by one (Shift: ten);
    the mouse wheel steps evenly, one step per notch with Shift held. */
class FineSlider : public juce::Slider
{
public:
    FineSlider() { setWantsKeyboardFocus (true); }

    void mouseDown (const juce::MouseEvent& raw) override
    {
        const auto e = raw.getEventRelativeTo (this);
        fine = e.mods.isShiftDown();
        anchorReal = anchorVirtual = e.position;
        if (fine)
        {
            // grab the value (or the nearer thumb) where it is, so a fine drag doesn't start with a jump
            const float along = alongAxis (e.position);
            float at = getPositionOfValue (isTwoValue() ? getMinValue() : getValue());
            if (isTwoValue())
            {
                const float hi = getPositionOfValue (getMaxValue());
                if (std::abs (hi - along) < std::abs (at - along)) at = hi;
            }
            setAlongAxis (anchorVirtual, at);
        }
        lastVirtual = anchorVirtual;
        juce::Slider::mouseDown (remap (e, lastVirtual));
    }

    void mouseDrag (const juce::MouseEvent& raw) override
    {
        const auto e = raw.getEventRelativeTo (this);
        if (e.mods.isShiftDown() != fine)   // Shift pressed or let go mid-drag: carry on from here, no jump
        {
            fine = e.mods.isShiftDown();
            anchorReal = e.position;
            anchorVirtual = lastVirtual;
        }
        lastVirtual = anchorVirtual + (e.position - anchorReal) * (fine ? 0.1f : 1.0f);
        juce::Slider::mouseDrag (remap (e, lastVirtual));
    }

    void mouseUp (const juce::MouseEvent& raw) override
    {
        juce::Slider::mouseUp (remap (raw.getEventRelativeTo (this), lastVirtual));
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const int code = k.getKeyCode();
        const int dir = (code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey)   ?  1
                      : (code == juce::KeyPress::leftKey  || code == juce::KeyPress::downKey) ? -1 : 0;
        if (dir == 0 || isTwoValue() || ! isEnabled() || k.getModifiers().isCommandDown() || k.getModifiers().isAltDown())
            return juce::Slider::keyPressed (k);
        setValue (getValue() + dir * step() * (k.getModifiers().isShiftDown() ? 10.0 : 1.0), juce::sendNotificationSync);
        return true;
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (isTwoValue() || ! isEnabled() || ! isScrollWheelEnabled())
        {
            juce::Slider::mouseWheelMove (e, w);
            return;
        }
        float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY;   // Shift turns the wheel sideways on a Mac
        if (w.isReversed) d = -d;
        wheel += d;
        const int notches = (int) (wheel / 0.1f);   // a mouse wheel notch is about 0.1; trackpads add up smaller deltas
        if (notches == 0) return;
        wheel -= (float) notches * 0.1f;
        const double coarse = juce::jmax (step(), (getMaximum() - getMinimum()) / 50.0);
        const double per = e.mods.isShiftDown() ? step() : step() * std::round (coarse / step());
        setValue (getValue() + notches * per, juce::sendNotificationSync);
    }

private:
    bool isTwoValue() const
    {
        const auto st = getSliderStyle();
        return st == TwoValueHorizontal || st == TwoValueVertical || st == ThreeValueHorizontal || st == ThreeValueVertical;
    }
    double step() const { return getInterval() > 0.0 ? getInterval() : (getMaximum() - getMinimum()) / 1000.0; }
    float alongAxis (juce::Point<float> p) const { return isHorizontal() ? p.x : p.y; }
    void setAlongAxis (juce::Point<float>& p, float v) const { (isHorizontal() ? p.x : p.y) = v; }

    static juce::MouseEvent remap (const juce::MouseEvent& e, juce::Point<float> pos)
    {
        return { e.source, pos, e.mods.withoutFlags (juce::ModifierKeys::shiftModifier), e.pressure, e.orientation,
                 e.rotation, e.tiltX, e.tiltY, e.eventComponent, e.originalComponent, e.eventTime, e.mouseDownPosition,
                 e.mouseDownTime, e.getNumberOfClicks(), e.mouseWasDraggedSinceMouseDown() };
    }

    bool fine = false;
    juce::Point<float> anchorReal, anchorVirtual, lastVirtual;
    float wheel = 0.0f;
};

} // namespace sl::ui
