#pragma once

#include "AppSet.h"
#include "AppPlayer.h"
#include "ReaperBridge.h"

#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>

namespace sl
{

/** The set being worked on in the app: the one place it's changed, with a change counter and undo. Message thread.
    Whoever shows the set listens (ChangeBroadcaster); onChanged hands every new state on (to the player). */
class SetDocument : public juce::ChangeBroadcaster
{
public:
    const ShowSet& get() const { return set; }

    /** An undoable change: fn changes the set, what names it for Undo ("Hedron: move hits"). */
    void edit (const juce::String& what, const std::function<void (ShowSet&)>& fn);
    bool undo();
    bool redo();
    juce::String undoName() const;
    juce::String redoName() const;

    /** A whole new set (opened, imported, new): clears the undo history. */
    void replace (ShowSet);

    int changeCount() const { return changes; }

    // For one undo history with the Timeline tab's own steps (ReaperBridge in the app): every step has a number
    // from one counter, newer = higher. tick() takes a number for a step that isn't in the set (a change to the show).
    int topUndoSerial() const { return undoStack.empty() ? 0 : undoStack.back().serial; }
    int topRedoSerial() const { return redoStack.empty() ? 0 : redoStack.back().serial; }
    int tick() { return ++serial; }
    int redoEpoch() const { return epoch; }        // goes up when a new edit throws the redo steps away
    int generation() const { return gen; }         // goes up when a whole new set comes in
    /** Changed since it was saved (or opened)? Undo back to the saved state and it isn't any more. */
    bool isDirty() const { return savedSerial != (undoStack.empty() ? floorSerial : undoStack.back().serial); }
    void markSaved() { savedSerial = undoStack.empty() ? floorSerial : undoStack.back().serial; }
    /** This state isn't in a set file at all (brought over from REAPER, opened from the autosave's copy): it stays
        to be saved whatever is undone. */
    void markUnsaved() { savedSerial = -1; sendChangeMessage(); }

    std::function<void (const ShowSet&)> onChanged;

private:
    struct Step { juce::String name; ShowSet before, after; int serial = 0; };
    int serial = 0, epoch = 0, gen = 0;
    ShowSet set;
    std::vector<Step> undoStack, redoStack;
    int changes = 0;
    int savedSerial = 0;   // the newest undo step when the set was saved (-1: never)
    int floorSerial = 0;   // the newest step that fell out of the history: what "nothing left to undo" stands on
    void changed();
};

/** What Hedron's REAPER bridge asks when Hedron runs as the app: the same questions (the song's MIDI on Hedron's
    track, markers and regions, the grid, the transport, a track's audio for the drum analysis), answered from the
    set and the player. ReaperBridge::attachApp (AppHost*) switches the bridge over, so the Timeline tab, the setlist
    and Stage mode work unchanged. */
class AppHost
{
public:
    AppHost (SetDocument&, AppPlayer&);

    SetDocument& document() { return doc; }
    AppPlayer& player() { return play; }

    /** The device's output latency (seconds), so the transport reports what you hear (set by the app). */
    std::atomic<double> outputLatency { 0.0 };
    /** REAPER actions the app answers itself: Save (40026). */
    std::function<void()> onSave;
    /** Undo (40029) and redo (40030): the app's one history (ReaperBridge::undoInOrder). */
    std::function<void (bool redo)> onUndo;
    /** Send now from the Timeline tab's MIDI lanes: messages to a MIDI device straight away, the way the Changes
        sheet sends them (the app's engine, which keeps to the devices a test run may use). False if it isn't there. */
    std::function<bool (const juce::String& device, const std::vector<juce::MidiMessage>&)> sendMidi;

    /** ReaperBridge's app-mode functions (AppHost.cpp): what each bridge call does in the app. */
    struct Impl;
private:
    SetDocument& doc;
    AppPlayer& play;
    mutable double editCursor = 0.0;
    double selStart = 0.0, selEnd = 0.0, loopStart = 0.0, loopEnd = 0.0;
    mutable int waitStopsSeen = 0;
    mutable double resettleUntilMs = 0.0;      // settle looks at the player's position again until then
    /** Playing stopped by itself at a song that waits for PLAY: the cursor is there now (PLAY starts that song). */
    void settle() const;
    bool loopOn = false;
    juce::String lastProblem;
};

struct AppHost::Impl
{
    static bool isConnected (const AppHost&);
    static juce::String problem (const AppHost&);
    static ReaperBridge::Transport transport (const AppHost&);
    static int changeCount (const AppHost&);
    static bool read (const AppHost&, TimelineData&);
    static bool apply (AppHost&, const EditPlan&, int* skipped);
    static juce::String trackName (const AppHost&);
    static bool createMidiItem (AppHost&, double start, double end, const juce::String& name);
    static double projectLength (const AppHost&);
    static std::vector<ReaperBridge::AudioTrack> audioTracks (const AppHost&);
    static bool readTrackMidi (const AppHost&, int track, double start, double end, std::vector<DrumNote>&);
    static bool readTrackAudio (const AppHost&, int track, double start, double end, int sampleRate, std::vector<float>& mono,
                                const std::function<bool (float)>& progress);
    static ReaperBridge::AudioItem songAudio (const AppHost&, double at);
    static bool addRegion (AppHost&, double start, double end, const juce::String& name);
    static bool renameRegion (AppHost&, int number, double start, double end, const juce::String& name);
    static bool removeRegion (AppHost&, int number);
    static bool readMarkers (const AppHost&, std::vector<TimelineMarker>&);
    static void getTimeSelection (const AppHost&, double& start, double& end);
    static void setTimeSelection (AppHost&, double start, double end);
    static void runAction (AppHost&, int command);
    static void play (AppHost&);
    static void stop (AppHost&);
    static void getLoop (const AppHost&, double& start, double& end, bool& repeat);
    static void setLoop (AppHost&, double start, double end, bool repeat);
    static void seek (AppHost&, double seconds);
};

} // namespace sl
