#pragma once

#include "DrumPlugin.h"
#include "DrumTriggers.h"

namespace sl::app
{

class AppSession;

/** The drums played live, as a screen needs them: what there is to show and everything that can be done, without any
    of the showing (AppSession::drums). Message thread. Changes to the drums are the set's (one step for Undo each);
    which input the module is and where things go belong to the place. AppSession tells its listeners when something
    changed; hits() and poll() are asked by a timer while a screen shows them. */
class LiveDrums
{
public:
    explicit LiveDrums (AppSession& s) : session (s) {}
    /** Once, at the app's start: follows the drum plugin (how it stands, what was set in its window). */
    void start();

    // the drums
    const std::vector<DrumTrigger>& all() const;
    bool any() const { return ! all().empty(); }
    const DrumTrigger* get (int drum) const;          // nullptr: there's none
    juce::String nameOf (int drum) const;             // "Kick", "Drum 3" for one without a name
    bool canAdd() const { return (int) all().size() < kMaxDrums; }
    void setUp();                                     // a set without drums: the kick on 36, the snare on 38
    void add();                                       // one more, waiting for its hit (learning)
    void remove (int drum);
    void change (int drum, const juce::String& what, const std::function<void (DrumTrigger&)>&);
    /** A value that's dragged: one step for Undo (first: the drag's first change). */
    void drag (bool first, int drum, const juce::String& what, const std::function<void (DrumTrigger&)>&);
    /** What it sounds like: one of Hedron's (kBuiltInDrums), a file, the file it had, the plugin. */
    void setBuiltIn (int drum, int sound);
    void setFile (int drum, const juce::File&);
    void useFileAgain (int drum);
    void usePluginFor (int drum);
    bool playedByPlugin (int drum) const;
    std::vector<TrackOutput> goesTo (int drum);
    void sendTo (int drum, const std::vector<TrackOutput>&);
    bool allMuted() const;
    void muteAll (bool);
    void test (int drum);
    /** Hits played so far, and how hard the last one was (1-127). */
    int hits (int drum) const;
    int lastVelocity (int drum) const;

    // what comes in
    /** The drum that takes the next note that comes in (-1: none). */
    void learn (int drum);
    int learning() const { return waiting; }
    /** A screen that shows this asks several times a second: true when a note came in (cameIn() says which). */
    bool poll();
    juce::String cameIn() const;                      // "Came in: note 36, velocity 97, from TD-17", or what to do
    /** A screen opens: what came in before doesn't count. */
    void forgetNotes();
    juce::String module();                            // the module's input, as the place has it; empty: any
    bool moduleThere();
    void setModule (const juce::String& input);

    // the delay, from the module's note to the interface's output
    juce::String delayText();
    bool delayIsHigh();
    bool canBeFaster();                               // the interface offers 128 samples and isn't there yet
    bool mayGoFasterNow();                            // (not while the set plays)
    juce::String goFaster();                          // the error in plain words, empty when it worked

    // the drum plugin
    bool hasPlugin() const;
    juce::String pluginName() const;
    void loadPlugin (const juce::File& vst3);         // it plays all the drums from then on
    void noPlugin();
    enum class Tone { Quiet, Good, Waiting, Bad };
    Tone pluginTone();
    juce::String pluginText();                        // "Playing.", "Loading. Hedron's own sounds play meanwhile."
    bool canOpenPlugin();
    void openPlugin();
    bool canRetryPlugin();
    void retryPlugin();
    int pluginPairs();                                // its pairs of outputs, as far as they're known (1 and up)
    std::vector<TrackOutput> pluginGoesTo (int pair);
    void sendPluginTo (int pair, const std::vector<TrackOutput>&);
    float pluginVolume() const;
    void setPluginVolume (bool first, float gain);

private:
    AppSession& session;
    int waiting = -1;
    juce::String heard;
};

} // namespace sl::app
