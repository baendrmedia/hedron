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
    /** It moves by itself even while the lights stand still (the 3D band, waiting or playing; the flying camera):
        whoever feeds it frames repaints it often while this says so. */
    bool wantsFrames() const;
    /** 3D is up (not 2D): the new interface's Terminal look puts its picture tube over it. */
    bool in3D() const { return showing3D && ! failed3D; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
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
    /** The show as far as a picture needs it (its look, lights and their kinds), copied for each picture. */
    const Show& paintCopy();
    Show paintShow;
    // what is the same in every picture, made once for its size and colours: the ground and floor, the haze's light
    juce::Image groundPicture, hazePicture;
    juce::String groundKey, hazeKey;

    // mouse
    int dragFixture = -1;
    bool narrowOnMouseUp = false;   // plain click on an already-selected light: select only it, unless it turns into a drag
    juce::Point<float> dragLast;
    bool rubberBanding = false;
    juce::Rectangle<float> rubberBand;
    std::vector<int> selectionAtDragStart;

    // --- 3D (Visualizer3D.cpp). Moving lights works as in Blender: G moves, R turns, T points at the mouse, S makes the
    // beam wider; X, Y or Z for one direction, a number for exactly that much; click or Return keeps it, Esc doesn't.
    /** The 2D / 3D switch (one for all stage views, kept on this computer). */
    static bool& threeD();
    bool wants3D() const { return threeD() && stage3d::Renderer::available() && ! failed3D; }
    bool editing() const;
    void updateButtons();
    void showView (stage3d::View, float yaw = 0.0f);
    void paintFront (juce::Graphics&);
    bool paint3D (juce::Graphics&);
    void paintLabels (juce::Graphics&, const stage3d::Lens&);
    void paintHandles (juce::Graphics&, const stage3d::Lens&);
    void paintDoing (juce::Graphics&, const stage3d::Lens&);
    void paintBall (juce::Graphics&, const stage3d::Lens&);
    void refreshLogo (const VisualSettings&);
    stage3d::Lens lens() const;
    int lightAt3D (juce::Point<float>) const;
    void lightMenu (int light);

    enum class Tool { Move, Turn, Point };
    Tool tool = Tool::Move;
    void useTool (Tool);
    stage3d::V3 pivot() const;                   // the middle of the selected lights
    bool anyFixed() const;                       // is a light that can be aimed selected?
    juce::Point<float> tipOf (int light, const stage3d::Lens&) const;   // the end of its pointing stick

    enum class Handle { None, Arrow, Ring, Tip, Spot, Ball };
    struct Grip { Handle what = Handle::None; int axis = -1, light = -1; };
    Grip gripAt (juce::Point<float>) const;
    juce::Point<float> ballCentre() const { return { (float) getWidth() - 44.0f, 80.0f }; }
    static constexpr float kBall = 30.0f, kArrow = 74.0f, kRing = 58.0f;

    /** What's being done to the selected lights: with a handle held, or with the mouse loose after a key. */
    enum class Op { None, Move, Turn, Point, Wide };
    struct Doing
    {
        Op op = Op::None;
        bool held = false, plane = false, swing = false, free = false;
        int axis = -1;                           // 0 X, 1 Y, 2 Z, -1 none; plane: the two others
        juce::String typed, says;
        juce::Point<float> from, now;
        std::vector<Fixture> before;             // every light as it was
        std::vector<int> lights;
        std::vector<std::pair<int, int>> mirrors;   // (a light being changed, the one that mirrors it)
        stage3d::V3 pivot, spot;                 // spot: Point's, where it points
        juce::String target;                     // Point: what's under the mouse
    } doing;
    void startDoing (Op, juce::Point<float> at, bool held, int axis = -1, std::vector<int> only = {});
    void updateDoing();
    void finishDoing (bool keep);

    enum class Nav { None, Around, Sideways, Closer };
    void navigate (Nav, juce::Point<float> by);
    void mouseDown3D (const juce::MouseEvent&);
    void mouseDrag3D (const juce::MouseEvent&);
    void mouseUp3D (const juce::MouseEvent&);

    juce::TextButton flatButton { "2D" }, deepButton { "3D" }, moveButton { "Move lights" }, mirrorButton { "Mirror" };
    std::array<juce::TextButton, 5> viewButtons;  // the four views, and Fly
    std::array<juce::TextButton, 3> toolButtons;
    bool showing3D = false, failed3D = false;
    juce::String whyNo3D;
    std::unique_ptr<stage3d::Renderer> renderer;
    juce::Image picture;
    stage3d::Scene scene;
    double bandSeconds = 1.0, bandSeenAt = 0.0;   // how far the band is into what it plays
    double boredSeconds = 0.0;                    // how long it has waited for the set to go on
    float bored = 1.0f;                           // 0: playing (or ready for the song to start), 1: bored
    bool songSounds = false;                      // the song's own sound plays (not its count-in), as of songAskedAt
    double songAskedAt = 0.0;
    /** Moves the band on to `time` (seconds). */
    void moveBand (double time);
    bool flying = false;                         // the camera goes round by itself
    double flownFor = 0.0, flewAt = 0.0;
    void setFlying (bool);
    stage3d::Look look3D;
    stage3d::Size size3D;
    /** What's drawn over the picture for each light, as of the last one painted. */
    struct Tag { juce::String label; bool selected = false, moves = false; stage3d::V3 place, direction, landing; };
    std::vector<Tag> tags;

    // the mouse in 3D
    juce::Point<float> lastMouse, navLast;
    Nav nav = Nav::None;
    bool swallow = false;                        // this press only ended something
    bool pendingDrag = false;                    // pressed on a light: a drag moves (or turns) it
    bool ballPressed = false;
};

} // namespace sl::ui
