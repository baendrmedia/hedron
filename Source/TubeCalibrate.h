#pragma once

#include "TubeLightsStage.h"
#include "AppSession.h"
#include "PluginProcessor.h"

namespace sl::tube
{

/** The Lights page's Calibrate section: how these lights behave. On the left the stage, to pick lights; on the right the faces: Heads (the guided set-up of each
    moving head, step by step, its spots, and its fine-tuning), Color (test the picked lights in a color, each color
    channel's level out, the most the dimmer gives), Brightness (each kind of light against the looks, kept per place)
    and Timing (the lights and the stage view earlier or later than the sound). With room to spare Heads gets a pane
    of its own. Every change goes through processor.editShow and the processor's test; the test stops when the
    section is left.

    The section is in three files: TubeCalibrate.cpp (the layout, the stage, Color, the fine-tuning, the test),
    TubeCalibrateHeads.cpp (Heads: the set-up, the spots, the aim pad) and TubeCalibrateMore.cpp (Brightness, the
    movement range, Timing). */
class CalibrateSection final : public Page, private juce::Timer
{
public:
    explicit CalibrateSection (Frontend&);
    ~CalibrateSection() override;

    void draw (Ui&, int x, int y, int w, int h) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    using TestMode = HedronProcessor::TestMode;
    enum Face { faceColor, faceHeads, faceBright, faceTiming, numFaces };

    /** The set-up's steps, in order (wizStep; 0: not setting up). */
    enum Step { stepNone, stepFind, stepMount, stepUp, stepAudience, stepSide, stepFlip, stepLevel, stepRange, stepSpots, stepDone };

    lights::StagePick st;
    std::vector<int> lastSel;              // the picked lights the test was last made for
    int face = faceHeads, faceA = faceHeads, faceB = faceColor;   // one pane: face; two panes: faceA and faceB

    // the test: the picked lights in a test color or position, over whatever plays
    bool testOn = false;
    TestMode mode = TestMode::White;
    int testPan = 128, testTilt = 128;
    int rangeHandle = 0;                   // the limits' handle being dragged: 0 the low one, 1 the high one

    // the guided set-up of one moving head (TubeCalibrateHeads.cpp)
    int wizHead = -1, wizStep = stepNone;
    double phase = 0.0;                    // seconds into the step (the nod, the flip, the sweep)
    int flipSteps = 85;                    // the flip check: half a turn of pan, in DMX values
    int levelSteps = 43;                   // the level step: straight up to level, in DMX values
    int spot = 0;                          // the spots step: which head position
    int wizDone = 0;                       // the steps gone through (a bit for each Step), for the path along the top
    juce::String wizNote;                  // what the last answer brought up (Find: another light moves ...)
    juce::String edgeNote;                 // aiming went as far as it can: why (the range, the head's own reach, a limit)
    juce::String fitNote;                  // Done: what working out the turn from the spots found
    bool fitGood = false;                  // ... and whether it was put in
    int fitUndoHead = -1;                  // the head it was put in (-1: nothing to undo), and that head as it was before
    Calibration fitUndoCal;
    std::map<juce::String, Fixture::Aim> fitUndoAims;
    std::function<void()> edgeWiden;       // ... and, when it's the movement range, widening it that way

    // the fine-tuning of one head (its range, invert, limits, the test position): -1 none
    int fineHead = -1;

    // aiming the heads at a head position ("": not aiming), the head the pad moves, what Pad said last
    juce::String aimingAt, posNote;
    int aimHead = -1;
    juce::Point<int> padFrom;              // the aim pad: where the drag was last
    bool padFlipY = false;                 // up on the pad moves the beam up: a standing head tilts the other way round
    float padRest = 0.0f, padRestY = 0.0f; // the drag's leftover fractions of a step

    double lastDrawn = 0.0;
    bool away = false;                     // the section was left while it was testing

    // TubeCalibrate.cpp
    void timerCallback() override;
    void stagePane (Ui&, int x, int y, int w, int h);
    void facePane (Ui&, int x, int y, int w, int h, const std::vector<int>& faces, int current);
    void colorFace (Ui&, const Box&);
    void fineFace (Ui&, const Box&);
    void testRow (Ui&, int x, int& y, bool moving);
    void bottomRow (Ui&, const Box&, const juce::String& typeName, int compactY);
    void rangeRow (Ui&, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, int lo, int hi, bool off,
                   std::function<void (int, int)> set, const juce::String& tip);
    void applyTest();
    bool testing() const { return testOn || wizStep != stepNone || aimingAt.isNotEmpty(); }
    void stopTesting();
    /** Changes the picked lights' calibration; the heads' aims are kept where the real heads land. */
    void editCal (std::function<void (Calibration&)>);
    std::vector<int> movingHeads() const;

    // TubeCalibrateHeads.cpp
    void headsFace (Ui&, const Box&);
    void headList (Ui&, const Box&);
    void spotList (Ui&, int x, int& y, int w, int bottom);
    void wizardPane (Ui&, const Box&);
    /** The set-up's steps in a row (done ones underlined, the one it's at lit): a click goes to that step. */
    void wizPath (Ui&, const Box&, int& y, bool hanging);
    void startWizard (int fixture);
    void setWizStep (int step);
    /** Straight to a step from the path (the other steps' results stay as they are). */
    void jumpTo (int step);
    void endWizard();
    void wizSend();
    /** Changes the set-up head's calibration (the output corrections rebuilt), its aims kept where the real head lands. */
    void editHeadCal (int fixture, std::function<void (Calibration&)>);
    void setMount (bool hanging);
    void pauseRange (bool on);             // lifts the set-up head's range while it aligns (and puts it back)
    void clearPauses();                    // no head's range lifted (the set-up left, the section left, an undo)
    std::pair<int, int> flipPoses (bool second) const;
    /** Works out the set-up head's pan and tilt (offsets, ranges, which way round) from the spots it was aimed at
        (stage3d::fitHead); puts it in only when it fits well, its aims kept where they land, with an Undo. */
    void fitFromSpots();
    std::pair<int, int> levelPose() const;
    /** What a head is pointed at: the look's pan and tilt (128 = facing the audience / straight up, as the looks are
        written) and what's sent to the head after the corrections (fine channels too). Two lines with words, or beside
        an aim pad in short lines (the words in the tips). Returns the height used. */
    int dmxReadout (Ui&, const std::string& sid, int x, int y, int w, int fixture, int pan, int tilt, bool beside);
    void aimingPanel (Ui&, const Box&);
    void startAiming (const juce::String& position);
    void pickAimHead (int fixture);
    void aimTest();
    void nudgeAim (int fixture, const juce::String& position, int pan, int tilt);
    void removePosition (const juce::String& position);
    /** The aim pad: drag to move the head (Shift: finely), or the arrow buttons; move (pan, tilt) in DMX steps. */
    void aimPad (Ui&, const std::string& sid, int x, int y, int w, int h, std::function<void (int, int)> move, const juce::String& what);
    /** The arrow keys while the pad is up (Shift: ten at a time). */
    std::function<void (int, int)> padKeys;

    // TubeCalibrateMore.cpp
    void brightFace (Ui&, const Box&);
    void timingFace (Ui&, const Box&);
    void moveRange (Ui&, const Box&, int& y);
    void setMoveRange (std::function<void (Calibration&)>);
    void setTrim (FixtureRole, float);
    /** A range in whole steps between two numbers, its two ends dragged (rangeRow's, for other numbers). */
    void spanRow (Ui&, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, float lo, float hi, float least, float most, float step,
                  std::function<void (float, float)> set, const juce::String& tip);
};

/** "+20 ms", "-5 ms", "0 ms" */
juce::String msText (float ms);

}
