#pragma once

#include "UiCommon.h"
#include "LookPreview.h"
#include "Stage3D.h"
#include "Tube.h"

#include <array>

namespace sl::ui
{

/** The stage view, as the audience sees it (2D) or as a place you can look round (3D, Stage3D.h): the 2D / 3D buttons in
    its corner switch every stage view, remembered on this computer.

    It paints only the stage itself (paint: the picture). Everything over it, its buttons, the lights' names, the
    handles, the ball and the line of help, is drawn by the tube (drawOver), so it looks as the rest of the interface
    does in both themes; the tube passes it the mouse and it has the keys while lights are moved.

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
    /** A light in this frame moves by itself (a strobe, a turning colour wheel, gobo or prism: LookPreview.h's
        changesByItself), so the picture changes while the frame stays the same. */
    bool changesByItself (const DmxFrame&) const;
    /** Lighter drawing (TubeLighter.h): the 3D picture no finer than the one it is drawn into (in the tube's pixels in
        the Terminal theme), not as sharp as the screen. */
    void setLighter (bool on) { lighter = on; }
    /** 3D is up (not 2D). */
    bool in3D() const { return showing3D && ! failed3D; }
    /** What lies over the picture, drawn by the tube in the view's box at (x, y), k points a tube pixel: the buttons,
        the lights' names, the rubber band, the handles, the ball, the line of help. */
    void drawOver (sl::tube::Ui&, int x, int y, float k);
    /** A right-click on a light: its menu, at this place in the view (points); the tube shows it. */
    std::function<void (std::vector<sl::tube::MenuItem>, juce::Point<float>)> onMenu;
    /** The light's menu offers Replace with another model... for the picked lights when this is set (the tube's sheet). */
    std::function<void (const std::vector<int>& lights)> onReplaceModel;
    /** A close look at the picked light in 3D, whatever the 2D / 3D choice (the moving heads' set-up: the head on the
        screen moves as the real one should); off: back to the view as it was. */
    void closeUp (bool on);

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
    bool lighter = false;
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
    bool wants3D() const { return (threeD() || closeUpOn) && stage3d::Renderer::available() && ! failed3D; }
    bool closeUpOn = false, closeUpDue = false, flyingBefore = false;
    stage3d::Look lookBefore;
    bool editing() const;
    void updateButtons();
    void showView (stage3d::View, float yaw = 0.0f);
    void paintFront (juce::Graphics&);
    bool paint3D (juce::Graphics&);
    // what lies over the picture (drawOver); Pen: from the view's points to the tube's pixels
    struct Pen;
    void drawButtons (Pen&);
    void drawNames2D (Pen&);
    void drawLabels (Pen&, const stage3d::Lens&);
    void drawHandles (Pen&, const stage3d::Lens&);
    void drawDoing (Pen&, const stage3d::Lens&);
    void drawBall (Pen&, const stage3d::Lens&);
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
    // the ball and the buttons are the tube's size: tubeK points a tube pixel (as the last drawOver had it)
    float tubeK = 2.0f;
    int buttonsBottom = 20;                      // below the buttons along the top (one row or two), in tube pixels
    static constexpr float kBallT = 20.0f;       // the ball's radius, in tube pixels
    float ballRadius() const { return kBallT * tubeK; }
    juce::Point<float> ballCentre() const { return { (float) getWidth() - (kBallT + 12.0f) * tubeK, ((float) buttonsBottom + kBallT + 10.0f) * tubeK }; }
    bool ballShown() const { return (float) getWidth() > 165.0f * tubeK && (float) getHeight() > 100.0f * tubeK; }
    static constexpr float kArrow = 74.0f, kRing = 58.0f;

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

    bool mirrorOn = false;                       // the Mirror button: the light on the other side does the same
    void pick2D3D (bool deep);
    void toggleMove();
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
