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
    FineSlider timing, stageTiming;   // the lights; the stage view
    juce::OwnedArray<juce::TextButton> headButtons, tiltNudges, panNudges;
    juce::TextButton turnRound { "Turn round 180" }, sameSide { "Yes, same side" }, otherSide { "No, the other side" };
    juce::TextButton backStep { "Back" }, nextStep { "Next" }, alignHelp { "Help" };
    int alignFixture = -1, alignStep = 0;   // step 0 = not aligning
    int shownHeadsVersion = -1;
    double sweepPhase = 0.0;
};

} // namespace sl::ui
