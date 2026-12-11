#pragma once

#include "Visualizer.h"

namespace sl::ui
{

/** Per-light calibration: colour gains and maximum dimmer (what the light gets), moving-head range, centres,
    invert and limits. Test mode drives the selected lights so you can tune them while looking at them. */
class CalibratePage : public juce::Component,
                      private juce::ChangeListener
{
public:
    CalibratePage (HedronProcessor&, UiState&);
    ~CalibratePage() override;

    void tick (const DmxFrame&);
    void stopTesting();
    std::function<void (const juce::String& section)> onHelp;   // opens the manual at a section
    /** Starts the guided alignment for a moving head (also used by the snapshot tool). */
    void startAlign (int fixture);
    void setStep (int step);
    std::vector<int> movingHeads() const;
    /** Aims the moving heads at a head position (every head where it's aimed, the first one picked to move); "" stops
        (also used by the snapshot tool). */
    void startAiming (const juce::String& position);
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void load();
    void updateTimingHint();

    // the guided alignment for moving heads
    void rebuildHeadButtons();
    void nudge (bool pan, int amount);
    void sendAlignPosition();
    void applyTest();
    template <typename Fn> void edit (Fn&&);

    HedronProcessor& processor;
    UiState& state;
    Visualizer visualizer;

    juce::Viewport viewport;
    juce::Component content;
    bool loading = false;

    juce::Label title, selectionLabel, testTitle, colourTitle, moveTitle, hint;
    juce::ToggleButton testToggle { "Test the selected lights" };
    juce::OwnedArray<juce::TextButton> modeButtons;
    HedronProcessor::TestMode mode = HedronProcessor::TestMode::White;

    struct Row { juce::Label label; FineSlider slider; };
    juce::OwnedArray<Row> colourRows;   // R, G, B, W, A, UV, max dimmer

    juce::Label testPanLbl, testTiltLbl, panRangeLbl, tiltRangeLbl, panCentreLbl, tiltCentreLbl, panLimLbl, tiltLimLbl;
    FineSlider testPan, testTilt, panRange, tiltRange, panCentre, tiltCentre, panLimits, tiltLimits;
    juce::TextButton usePan { "Use test pan" }, useTilt { "Use test tilt" };
    juce::ToggleButton panInvert { "Invert pan" }, tiltInvert { "Invert tilt" };

    juce::TextButton copyToType { "Copy to all of this type" }, resetButton { "Reset" };

    juce::Label alignTitle, alignHint, stepTitle, stepText, alignReadout, fineTitle, tiltNudgeLbl, panNudgeLbl;
    // light timing: the lights earlier or later than the sound (the stage view stays with the sound)
    juce::Label timingTitle, timingLbl, timingHint, stageTimingLbl;
    // the show's strobe limit (on by default; off says why it's there)
    juce::Label strobeTitle, strobeHint;
    juce::ToggleButton strobeLimit { "Strobe limit: 8 flashes a second, 8 seconds at a time" };
    void updateStrobeHint();
    FineSlider timing, stageTiming;   // the lights; the stage view
    juce::OwnedArray<juce::TextButton> headButtons, tiltNudges, panNudges;
    juce::TextButton turnRound { "Turn round 180" }, sameSide { "Yes, same side" }, otherSide { "No, the other side" };
    juce::TextButton backStep { "Back" }, nextStep { "Next" }, alignHelp { "Help" };
    // step 4: where the head may move (its movement range), the looks' span spread over it
    juce::Label rangeTiltLbl, rangePanLbl, rangeTiltText, rangePanText;
    juce::Slider rangeTilt, rangePan;
    juce::TextButton fitLooks { "Fit my looks into it" }, rangeOff { "No range" }, rangeToAll { "Same for the other heads" };
    void showRange();                                        // the head's range on the step 4 controls
    void setRange (std::function<void (Calibration&)> change); // a change to the head's range (on, fitted if new)
    int alignFixture = -1, alignStep = 0;   // step 0 = not aligning

    // brightness per kind of light (the show's trims; the app keeps them per place)
    juce::Label trimTitle, trimHint;
    struct TrimRow { FixtureRole role = FixtureRole::Front; juce::Label label, lights; FineSlider slider; };
    juce::OwnedArray<TrimRow> trimRows;
    juce::String trimRowsKey;                 // the kinds of light and their lights the rows were made for
    void rebuildTrimRows();
    void showTrims();                         // the sliders as the show has them (a place picked, a show loaded)
    void setTrim (FixtureRole, float);

    // head positions: where the moving heads point, by name, aimed per head
    juce::Label posTitle, posHint, aimTitle, aimText, aimReadout, aimTiltLbl, aimPanLbl;
    struct PosRow { juce::String name; juce::Label label, status; juce::TextButton aim { "Aim" }, pad { "Pad" }, remove { "x" }; };
    juce::OwnedArray<PosRow> posRows;
    juce::TextButton addPosition { "Add position" }, aimDone { "Done" }, posHelp { "Help" };
    juce::OwnedArray<juce::TextButton> aimHeadButtons, aimTiltNudges, aimPanNudges;
    juce::String aimingAt, positionsKey;      // the position being aimed ("": none); what the rows were made for
    int aimHead = -1;                         // the head the buttons move
    void rebuildPositionRows();
    juce::String currentPositionsKey() const;
    void aimTest();                           // every head at its aim for the position, lit white
    void nudgeAim (bool pan, int amount);
    void pickAimHead (int fixture);
    void makePositionPad (const juce::String& position);
    void removePosition (const juce::String& position);
    int shownHeadsVersion = -1;
    double sweepPhase = 0.0;
};

} // namespace sl::ui
