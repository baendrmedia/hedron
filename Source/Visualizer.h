#pragma once

#include "UiCommon.h"

namespace sl::ui
{

/** 2D front-of-stage view. Fixtures hang where you put them, beams show colour, intensity,
    strobe and moving-head position from the live DMX frame. Click to select, shift-click to add,
    drag on empty space to rubber-band select, and (with "Edit layout" on) drag fixtures around. */
class Visualizer : public juce::Component
{
public:
    Visualizer (HedronProcessor&, UiState&);

    void setFrame (const DmxFrame& f) { frame = f; repaint(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    struct Look
    {
        juce::Colour colour { juce::Colours::black };
        float intensity = 0.0f;   // 0..1, after strobe
        float angle = 0.0f;       // degrees, 0 = down
        float reach = 1.0f;       // 0..1 beam length factor
        bool hasBeam = true;
    };

    /** How a fixture looks for a given frame; also used for the little swatches elsewhere. */
    static Look lookFor (const FixtureType&, const Fixture&, const DmxFrame&, double timeSeconds);

private:
    int fixtureAt (juce::Point<float>) const;
    juce::Point<float> fixturePos (const Fixture&) const;
    float fixtureRadius (const Fixture&, const VisualSettings&) const;

    HedronProcessor& processor;
    UiState& state;
    DmxFrame frame {};
    juce::Image kickLogo;          // the band's logo on the kick drum, decoded from the show
    juce::String kickLogoSource;

    // mouse
    int dragFixture = -1;
    bool narrowOnMouseUp = false;   // plain click on an already-selected light: select only it, unless it turns into a drag
    juce::Point<float> dragLast;
    bool rubberBanding = false;
    juce::Rectangle<float> rubberBand;
    std::vector<int> selectionAtDragStart;
};

} // namespace sl::ui
