#pragma once

#include "UiCommon.h"
#include "LookPreview.h"
#include "Stage3D.h"

#include <array>

namespace sl::ui
{

/** The stage view, as the audience sees it (2D) or as a place you can look round (3D, Stage3D.h): the 2D / 3D buttons in
    its corner switch every stage view, remembered on this computer.

    2D: fixtures hang where you put them, beams show colour, intensity,
    strobe and moving-head position from the live DMX frame. Click to select, shift-click to add,
    drag on empty space to rubber-band select, and (with "Edit layout" on) drag fixtures around. */
class Visualizer : public juce::Component
{
public:
    Visualizer (HedronProcessor&, UiState&);

    void setFrame (const DmxFrame& f) { frame = f; if (showing3D != wants3D()) updateButtons(); repaint(); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    using Look = LightLook;   // (LookPreview.h)

    /** How a fixture looks for a given frame; also used for the little swatches elsewhere. */
    static Look lookFor (const FixtureType&, const Fixture&, const DmxFrame&, double timeSeconds);

private:
    /** The lights' places as they are now, for Undo: noteMove() after a change makes it a step (none when nothing moved). */
    std::vector<Fixture> placesNow() const;
    void noteMove (const std::vector<Fixture>& before, const juce::String& name);
    std::vector<Fixture> placesAtGrab;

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

    // --- 3D
    /** The 2D / 3D switch (one for all stage views, kept on this computer). */
    static bool& threeD();
    bool wants3D() const { return threeD() && stage3d::Renderer::available() && ! failed3D; }
    void updateButtons();
    void showView (stage3d::View);
    void paintFront (juce::Graphics&);
    bool paint3D (juce::Graphics&);
    void paintHandles (juce::Graphics&, const stage3d::Lens&);
    int lightAt3D (juce::Point<float>) const;
    stage3d::Lens lens() const;
    enum class Grab { None, Around, Move, Lift, Aim };
    Grab handleAt (juce::Point<float>) const;
    void mouseDown3D (const juce::MouseEvent&);
    void mouseDrag3D (const juce::MouseEvent&);
    void mouseUp3D (const juce::MouseEvent&);
    void lightMenu (int light);
    bool editing() const;

    juce::TextButton flatButton { "2D" }, deepButton { "3D" }, moveButton { "Move lights" };
    std::array<juce::TextButton, 4> viewButtons;
    bool showing3D = false, failed3D = false;
    juce::String whyNo3D;
    std::unique_ptr<stage3d::Renderer> renderer;
    juce::Image picture;
    stage3d::Scene scene;
    stage3d::Look look3D;
    stage3d::Size size3D;
    /** What's drawn over the picture for each light, as of the last one painted. */
    struct Tag { juce::String label; bool selected = false, moves = false, up = false; stage3d::V3 place, spot; };
    std::vector<Tag> tags;

    // a drag in 3D
    Grab grab = Grab::None;
    stage3d::Look lookAtGrab;
    struct Start { int light; float x, y, depth; };
    std::vector<Start> starts;
    juce::Point<float> grabAt;          // where the grabbed thing was in the picture
    juce::String snappedTo;
};

} // namespace sl::ui
