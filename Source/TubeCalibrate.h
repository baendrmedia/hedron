#pragma once

#include "TubeLightsStage.h"
#include "AppSession.h"
#include "PluginProcessor.h"

namespace sl::tube
{

/** The Lights page's Calibrate section: how these lights behave (the old Lights tab's Calibrate section,
    CalibratePage). On the left the stage, to pick lights; on the right one pane with six faces: Color (test the
    picked lights in a color, each color channel's level out, the most the dimmer gives), Head (a moving head's
    range, centers, invert and limits), Brightness (each kind of light against the looks, kept per place), Positions
    (the named spots the heads point at, each head aimed there), Align (the guided steps that make a real head point
    where the stage view shows it) and Timing (the lights and the stage view earlier or later than the sound). With
    room to spare Color and Head get a pane of their own. Every change goes through processor.editShow and the
    processor's test, as the old page's do; the test stops when the section is left.

    The section is in two files: TubeCalibrate.cpp (the layout, the stage, Color and Head, the test) and
    TubeCalibrateMore.cpp (Brightness, Positions, Align and Timing). */
class CalibrateSection final : public Page, private juce::Timer
{
public:
    explicit CalibrateSection (Frontend&);
    ~CalibrateSection() override;

    void draw (Ui&, int x, int y, int w, int h) override;

private:
    using TestMode = HedronProcessor::TestMode;
    enum Face { faceColor, faceHead, faceBright, facePositions, faceAlign, faceTiming, numFaces };

    lights::StagePick st;
    std::vector<int> lastSel;              // the picked lights the test was last made for
    int face = faceColor, faceA = faceColor, faceB = faceBright;   // one pane: face; two panes: faceA and faceB

    // the test: the picked lights in a test color or position, over whatever plays
    bool testOn = false;
    TestMode mode = TestMode::White;
    int testPan = 128, testTilt = 128;
    int rangeHandle = 0;                   // the limits' handle being dragged: 0 the low one, 1 the high one

    // the guided alignment of a moving head (step 0: not aligning)
    int alignFixture = -1, alignStep = 0;
    double sweepPhase = 0.0;

    // aiming the heads at a head position ("": not aiming), the head the buttons move, what Pad said last
    juce::String aimingAt, posNote;
    int aimHead = -1;

    double lastDrawn = 0.0;
    bool away = false;                     // the section was left while it was testing

    // TubeCalibrate.cpp
    void timerCallback() override;
    void stagePane (Ui&, int x, int y, int w, int h);
    void facePane (Ui&, int x, int y, int w, int h, const std::vector<int>& faces, int current);
    void colorFace (Ui&, const Box&);
    void headFace (Ui&, const Box&);
    void testRow (Ui&, int x, int& y, bool moving);
    void bottomRow (Ui&, const Box&, const juce::String& typeName, int compactY);
    void rangeRow (Ui&, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, int lo, int hi, bool off,
                   std::function<void (int, int)> set, const juce::String& tip);
    void applyTest();
    bool testing() const { return testOn || alignStep > 0 || aimingAt.isNotEmpty(); }
    void stopTesting();
    void editCal (std::function<void (Calibration&)>);
    std::vector<int> movingHeads() const;

    // TubeCalibrateMore.cpp
    void brightFace (Ui&, const Box&);
    void positionsFace (Ui&, const Box&);
    void aimingPanel (Ui&, const Box&);
    void alignFace (Ui&, const Box&);
    void timingFace (Ui&, const Box&);
    void startAlign (int fixture);
    void setStep (int step);
    void sendAlignPosition();
    void nudge (bool pan, int amount);
    void moveRange (Ui&, const Box&, int& y);
    void setMoveRange (std::function<void (Calibration&)>);
    void startAiming (const juce::String& position);
    void pickAimHead (int fixture);
    void aimTest();
    void nudgeAim (bool pan, int amount);
    void removePosition (const juce::String& position);
    void setTrim (FixtureRole, float);
    /** A range in whole steps between two numbers, its two ends dragged (rangeRow's, for other numbers). */
    void spanRow (Ui&, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, float lo, float hi, float least, float most, float step,
                  std::function<void (float, float)> set, const juce::String& tip);
    /** A row of four: -10, -1, +1, +10 (ids <base>-10 ...). */
    int nudgeRow (Ui&, const std::string& base, int x, int y, const juce::String& what, std::function<void (int)> act);
};

/** "+20 ms", "-5 ms", "0 ms" */
juce::String msText (float ms);

}
