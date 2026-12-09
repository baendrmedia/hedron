#pragma once

#include "UiCommon.h"

namespace sl::ui
{

/** A button for the stage: big, its label sized to the button. */
class BigButton : public juce::TextButton
{
public:
    explicit BigButton (const juce::String& text, const juce::String& sub = {}) : juce::TextButton (text), subText (sub) {}
    void setSubText (const juce::String& s) { if (s != subText) { subText = s; repaint(); } }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::String subText;
};

/** Stage mode: the whole window becomes a few big controls for playing the set. REAPER keeps playing the tracks;
    Hedron tells it to play, stop and go to a song's region over OSC. A lock keeps stray clicks from doing anything;
    a foot switch (MIDI CCs) works either way. */
class StageMode : public juce::Component,
                  private juce::Timer
{
public:
    explicit StageMode (HedronProcessor&);

    std::function<void()> onExit;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void refresh();
    void setLocked (bool);
    int songRowAt (juce::Point<int>) const;

    HedronProcessor& processor;
    BigButton prevSong { "<< SONG" }, playStop { "PLAY" }, nextSong { "SONG >>" };
    BigButton prevPart { "< PART" }, nextPart { "PART >" }, panic { "STOP + BLACKOUT" };
    juce::TextButton lockButton { "Lock" }, exitButton { "Exit stage mode" }, recordButton { "Record: off" };

    bool locked = false;
    double unlockHeldSince = 0.0;   // unlocking takes holding the button for a second
    bool unlockedByHold = false;    // ... and the click that ends that hold isn't "lock"
    juce::Rectangle<int> songArea, setlistArea, statusArea;

    // what's on screen, to repaint only on changes
    int shownSong = -2, shownPart = -2;
    bool shownPlaying = false, shownBlackout = false, shownRecordOn = false, shownRecording = false;
    juce::String shownWarning;
};

} // namespace sl::ui
