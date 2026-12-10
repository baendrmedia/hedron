#pragma once

#include "AppSheets.h"

namespace sl::app
{

/** Stage mode in the Hedron app: the screen the set is played from. One big screen to read from a step away, in the
    dark: the song, its part, the time and what comes then; PLAY and STOP apart (STOP by mouse needs a hold of a
    second, Space and the foot switch stop at once); the song and part jumps; HELIX AGAIN; the sample pads; the songs
    to tap; a banner when there is no sound, and a dot per thing a show needs. A lock makes the mouse do nothing
    (keys and the foot switch still work). MIXES (when the place has a mixer) opens the in-ear mixes over it.

    The plugin's Stage mode (StageMode.h, REAPER plays) is another screen and stays as it is: this one is made
    through HedronProcessor::AppHooks::createStage and takes the plugin's place in the app's window. */
class AppStage : public juce::Component,
                 private juce::Timer
{
public:
    AppStage (AppSession&, HedronProcessor&);
    ~AppStage() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool) override { session.keysChanged(); return false; }

    /** How long STOP, STOP + BLACKOUT and the unlock have to be held (milliseconds). */
    static constexpr double holdMs = 1000.0;
    /** "Lock the mouse?" on the lock button: this long after PLAY, for this long. */
    static constexpr double lockOfferAfterMs = 10000.0, lockOfferForMs = 20000.0;

    /** MIXES (the button, M): the in-ear mixes big, over the stage screen; the set keeps playing. */
    void showMixes (bool);
    bool mixesUp() const;

private:
    class Button;
    class Songs;
    class Mixes;
    struct Dot { juce::String name; int state = 0; bool lit = false; };   // 0 fine, 1 trouble, 2 not in use
    struct Banner { juce::String text, more; int kind = 0; bool operator== (const Banner& o) const { return text == o.text && more == o.more && kind == o.kind; } };   // kind: 0 none, 1 trouble (no sound, a device gone), 2 warning, 3 good news

    void timerCallback() override;
    void refresh();
    void rebuildPads();
    void setLocked (bool);
    void leave();
    void pickLimit();
    Banner bannerNow();
    std::vector<Dot> dotsNow();
    float scale() const;

    AppSession& session;
    HedronProcessor& processor;
    std::unique_ptr<Button> prevSong, play, stop, nextSong, prevPart, nextPart, helix, rec, panic, rehearsal, lock, exit, workLight, limit;
    std::vector<std::unique_ptr<Button>> pads;
    std::vector<int> padIndex;
    std::unique_ptr<Songs> songs;
    std::unique_ptr<Button> mixesButton;
    std::unique_ptr<Mixes> mixes;

    bool locked = false;
    juce::Rectangle<int> topArea, bannerArea, songArea, thenArea, padsLabelArea, statusArea;
    Banner banner;
    std::vector<Dot> dots;
    juce::String shown, padsShown, soundWas;
    double backSince = 0.0;       // the interface came back: said for three seconds
    bool hadSound = true;
    // "Lock the mouse?": offered on the lock button for a while when the set plays and the mouse isn't locked (at
    // once when Stage mode opens on a playing set, else ten seconds after PLAY)
    double playingSince = 0.0;    // 0: not playing
    bool lockOffer = false;
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AppStage)
};

/** The foot switch's settings: which input it is, and per command a "press the pedal" Learn. */
std::unique_ptr<Sheet> makeFootSheet (AppSession&);

} // namespace sl::app
