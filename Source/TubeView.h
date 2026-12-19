#pragma once

#include <deque>

#include "Tube.h"
#include "TubeStageView.h"
#include "TubeHost.h"
#include "TubeLighter.h"
#include <juce_opengl/juce_opengl.h>

class HedronProcessor;
namespace sl::app { class AppSession; }

namespace sl::tube
{

class Frontend;

/** The tube in the window: draws the interface into the framebuffer many times a second (Frontend, on the message
    thread) and shows it through the picture tube's shader (OpenGL; without it, or with HEDRON_TUBE_SOFTWARE=1, the
    same pixels are put on the window as they are, each one scale x scale screen pixels large).

    In the Plain look (Tube.h) there is no framebuffer and no OpenGL: what the pages drew is painted as it is, and only
    where it changed (TubePlain). The stage view (LiveStage) is drawn by the tube too: its picture goes into the
    framebuffer (Screen::image) and what lies over it is the tube's; a press on it goes on to it.

    The shader is Timothy Lottes' public domain crt-lottes (scan lines with a Gaussian beam, a little blend along
    the line, glow, an aperture grille on the color monitor), without the screen's curvature; every part of it has
    its setting on the Settings page, and with all of them at 0 the picture is the framebuffer as it is. */
class TubeView : public juce::Component,
                 public juce::FileDragAndDropTarget,
                 private juce::Timer,
                 private juce::OpenGLRenderer
{
public:
    /** In the app: makeAppHost (session); in the plugin: makePluginHost (processor). */
    TubeView (std::unique_ptr<Host>, HedronProcessor&);
    /** The visualizer's own window (StageWindow): the stage view and nothing else, in the main window's look. */
    TubeView (HedronProcessor&, const Look& mainWindowsLook);
    ~TubeView() override;

    /** The app's keys (Space, the song jumps, Save...): what the tube doesn't use itself goes here. */
    std::function<bool (const juce::KeyPress&)> appKeys;

    /** The framebuffer as it is (before the tube), for pictures and the scripts. */
    juce::Image picture() const;
    Ui& ui() { return tube; }
    Frontend& frontend() { return *pages; }

    // The scripts (AppScript.h, the "tube" steps): the pointer and the keys as a hand would use them, on the
    // regions the controls left, found by their id or by what is written on the screen. Each returns what went
    // wrong, or nothing.
    /** kind: 0 a click, 1 a double click, 2 the right button, 3 press and hold (scriptRelease lets go). */
    juce::String scriptClick (const juce::String& what, int kind);
    void scriptRelease();
    /** From the middle of the control (or fromX, 0..1 across it, when >= 0) to a place 0..1 across (and down)
        it, or by so many tube pixels. */
    juce::String scriptDrag (const juce::String& what, bool byPixels, float x, float y, bool shift, float fromX = -1.0f);
    /** moreMods: other keys held (juce::ModifierKeys flags), such as Ctrl or Alt. */
    juce::String scriptWheel (const juce::String& what, int notches, bool shift, int moreMods = 0);
    void scriptType (const juce::String& text);
    /** Files dropped on the middle of the control. */
    juce::String scriptDrop (const juce::StringArray& files, const juce::String& what);
    bool scriptKey (const juce::KeyPress&);
    /** Everything written on the screen, top to bottom, " | " between; inside one control when `in` is given. */
    juce::String scriptText (const juce::String& in = {});
    void refresh() { drawFrame(); }
    /** Frames drawn, and new pictures of the stage view, in the last second (the scripts check the strobe's rate). */
    int framesPerSecond() const { return perSecond (drawTimes); }
    int stagePicturesPerSecond() const { return perSecond (stageTimes); }
    int lightChangesPerSecond() const { return stage->lightChangesPerSecond(); }
    /** How long a frame took on the message thread in the last second, in ms: the slowest, or on average (whole frame,
        or the stage view's picture alone). */
    double frameMs (bool stageOnly, bool slowest) const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragMove (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void visibilityChanged() override;

private:
    void timerCallback() override;
    /** A beat (the screen's, or the timer's when the screen gives none): draws a frame when one is due. */
    void tick (double now, double beat);   // beat: the screen's time for this picture (the timer's: now)
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;
    void drawFrame();
    void start (HedronProcessor&);
    /** The stage view where the page wants it (Frontend::stage), its picture rendered when it is due. */
    void drawStage (Ui&, const LiveStage::Ask&);
    /** The pointer is on the stage view (nothing of the tube's over it): the stage gets the mouse. */
    bool overStage() const;
    /** The look's way onto the screen: the CRT look by OpenGL, Plain by ordinary painting. */
    void useLook();
    /** The points a tube pixel has. */
    float unit() const;
    void place (const juce::MouseEvent&);
    juce::String aim (const juce::String& what, float fx, float fy);
    float pixelScale() const;

    std::unique_ptr<Host> host;       // (none in the visualizer's window)
    const Look* sharedLook = nullptr; // the visualizer's window: the main window's look, followed
    Ui tube;
    Look look;
    std::unique_ptr<Frontend> pages;
    std::unique_ptr<LiveStage> stage;
    std::vector<Screen::Cmd> shown;   // Plain: what is on the window
    Palette shownColours;
    bool plainNow = false;
    double touchedAt = 0.0;           // when the pointer or a key last did something (seconds)
    double changedAt = 0.0;           // when what is on the screen last changed (seconds)
    double screenHz = 60.0;           // how often the screen shows a new picture
    bool lighterNow = false;          // Lighter drawing is on (TubeLighter.h)
    bool hintDue = false;             // Auto just turned it on: say so once, when the song isn't playing
    SlowWatch slowWatch;
    /** A beat for Lighter drawing's Auto: the frames a second wanted (0: nobody is looking), whether one was drawn
        and what it took (ms). */
    void watch (double now, double hz, bool drew, double ms);
    double drewAt = -1.0e9;           // the beat of the last frame drawn (seconds)
    double vblankAt = -1.0e9;         // when the screen last said it was about to show a new picture (seconds)
    juce::VBlankAttachment vblank;    // the screen's own beat, so each frame lands on one of its pictures
    std::deque<double> drawTimes, stageTimes;   // the last second's frames and stage pictures (seconds)
    bool stageDrewNow = false, stageOn = false;
    bool stageHeld = false;           // the press that is down went to the stage view
    bool stageHover = false;
    bool stageWheeling = false;       // a wheel is with the stage view (one it doesn't use comes back up: the tube's then)
    double stageMsNow = 0.0;
    std::deque<std::pair<double, double>> frameCost, stageCost;   // (when, ms)
    static int perSecond (const std::deque<double>& times)
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        return (int) std::count_if (times.begin(), times.end(), [now] (double t) { return now - t <= 1.0; });
    }
    int scale = 2;                    // one tube pixel is scale x scale screen pixels
    double started = 0.0;

    // what the tube shows, handed from the message thread to the one that draws
    juce::CriticalSection frontLock;
    std::vector<Px> front;
    int frontW = 0, frontH = 0, frontScale = 2;
    int frontTop = 0, frontBottom = 0;   // the rows that changed since the thread that draws last took them
    Look frontLook;
    double frontTime = 0.0;
    bool frontStill = false;

    juce::OpenGLContext context;
    bool useGl = true;
    std::unique_ptr<juce::OpenGLShaderProgram> shader;
    juce::uint32 texture = 0, vbo = 0, vao = 0;
    int texW = 0, texH = 0;
    std::vector<Px> upload;
    bool frontNew = false;

    // developer aid: HEDRON_TUBE_STATS=1 writes how much drawing the tube did to the log every five seconds (frames drawn,
    // pictures put on the screen, the time they took): to measure how hard it works for the computer
    struct Stats
    {
        bool on = false;
        double since = 0.0;
        int frames = 0, stagePictures = 0, paints = 0;
        double ms = 0.0, slowest = 0.0, stageMs = 0.0;
        std::atomic<int> glPictures { 0 }, glUploads { 0 };
        std::atomic<double> glMs { 0.0 };
    } stats;
    void noteStats (double now, double ms);

    juce::File shotFile;              // HEDRON_TUBE_SHOT: the tube's picture goes here after a moment, then the app quits
    int shotFrames = 0;
    std::atomic<bool> shotWanted { false }, shotDone { false };
};

}
