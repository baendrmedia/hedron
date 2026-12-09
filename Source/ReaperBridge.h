#pragma once

#include "Timeline.h"
#include <functional>
#include <memory>

namespace sl
{

/** Hedron's line into REAPER's own API. REAPER hands it to VST3 plugins (IReaperHostApplication), so Hedron can
    read the project it sits in: the MIDI items on its own track, the markers, the bars and beats, where REAPER
    is playing. Everything here runs on the message thread (REAPER's main thread). In other hosts, as an AU or
    standalone there is no such line and isConnected() is false. */
class ReaperBridge
{
public:
    ReaperBridge();
    ~ReaperBridge();

    /** From the VST3 wrapper: REAPER's IHostApplication (a Steinberg::FUnknown*). */
    void setHostApplication (void* funknown);

    /** The Hedron app: answer from the app's set and player instead of REAPER (nullptr: REAPER again). */
    void attachApp (class AppHost* host) { app = host; }
    bool isApp() const { return app != nullptr; }
    /** The app's host (its set and player), nullptr in REAPER. */
    class AppHost* appHost() const { return app; }

    bool isConnected() const;
    /** Why the timeline can't be read, empty when it can. */
    juce::String problem() const;

    struct Transport
    {
        bool playing = false, paused = false, recording = false;
        double playPosition = 0.0;   // where REAPER is playing (latency compensated), or the edit cursor when stopped
        double editCursor = 0.0;
    };
    Transport transport() const;

    /** Goes up every time something in the project changes (REAPER's own counter). */
    int changeCount() const;

    /** Reads the MIDI items on Hedron's track, the project's markers and regions and the bar/beat grid over the
        items (plus a little either side). False with problem() set when it can't. */
    bool read (TimelineData& out) const;

    /** The name of the track Hedron is on. */
    juce::String trackName() const;

    /** Changes the notes on Hedron's track as one undo step: removes the notes in plan.remove (found by start
        and pitch) and adds plan.add, each in the MIDI item it falls in (notes outside every item are left out and
        counted in skipped), the control/program changes in plan.removeEvents / addEvents, and moves markers.
        MIDI channel 0-15. False with problem() set when nothing could be done. */
    bool apply (const EditPlan& plan, int channel, int* skipped = nullptr) const;

    /** apply(), remembered for Hedron's own undo. REAPER keeps no undo points for changes a plugin makes, so the
        timeline has its own: undoEdit() applies the opposite of the last change, redoEdit() the change again.
        Both return the change's name (empty when there's nothing to undo or redo). */
    bool applyEdit (const EditPlan& plan, int channel, int* skipped = nullptr,
                    std::function<void()> undoExtra = {}, std::function<void()> redoExtra = {});
    juce::String undoEdit();
    juce::String redoEdit();
    /** The app: the set's newest change (made by the Set tab, e.g. a song moved to another place) also changed the
        show. The extras take that back and do it again together with the set's step, as one undo step. */
    void appNoteStep (const juce::String& name, std::function<void()> undoExtra, std::function<void()> redoExtra);
    bool canUndoEdit() const { return ! undoStack.empty(); }
    bool canRedoEdit() const { return ! redoStack.empty(); }

    /** A new empty MIDI item on Hedron's track (for a song that has none yet). */
    bool createMidiItem (double start, double end, const juce::String& name) const;

    /** How long the project is (its last item or marker), 0 when unknown. */
    double projectLength() const;

    /** Undo in step with REAPER's own history: REAPER's Undo and Redo (Cmd/Ctrl+Z, the Edit menu, anywhere in
        REAPER) take back Hedron's timeline edits when one of them is the newest change in the project, else REAPER
        does its own. onHostUndo hears about the ones Hedron did (the change's name; redo or undo). */
    std::function<void (const juce::String&, bool redo)> onHostUndo;
    /** Hedron's Undo button and Z: the newest change, Hedron's or REAPER's. What was undone ("" if nothing). */
    juce::String undoInOrder (bool redo);
    /** For the hook: does the undo (or redo) here if Hedron's change is the newest in the current project. */
    bool handleHostUndo (bool redo);

    /** The project's tracks with audio or MIDI items (not Hedron's own): index, name and what's on them. */
    struct AudioTrack { int index = -1; juce::String name; int audioItems = 0, midiItems = 0; };
    std::vector<AudioTrack> audioTracks() const;
    /** A track's MIDI notes between two times (unmuted, project seconds). */
    bool readTrackMidi (int trackIndex, double start, double end, std::vector<DrumNote>& out) const;
    /** REAPER's time selection (end <= start when there is none). */
    void getTimeSelection (double& start, double& end) const;
    void setTimeSelection (double start, double end) const;
    /** Runs one of REAPER's actions (e.g. 40026 save, 40044 play/stop). */
    void runAction (int command) const;
    /** The song's audio: the selected audio item, else the longest one under the time. */
    struct AudioItem { bool found = false, selected = false; double start = 0.0, end = 0.0; juce::String file, takeName; };
    AudioItem songAudio (double at) const;
    /** A new region (a song), and a region renamed (found by its number). */
    bool addRegion (double start, double end, const juce::String& name) const;
    bool renameRegion (int number, double start, double end, const juce::String& name) const;
    bool removeRegion (int number) const;
    /** Just the markers and regions (cheaper than read()). */
    bool readMarkers (std::vector<TimelineMarker>& out) const;
    /** A track's audio (its items mixed, before its effects) as mono samples; progress (0-1) can stop it. */
    bool readTrackAudio (int trackIndex, double start, double end, int sampleRate, std::vector<float>& mono,
                         std::function<bool (float)> progress = {}) const;

    /** REAPER's transport and loop (for recording on the timeline). */
    void play() const;
    void stop() const;
    void getLoop (double& start, double& end, bool& repeat) const;
    void setLoop (double start, double end, bool repeat) const;

    /** Moves REAPER's edit cursor (and the playhead when it's playing). */
    void seek (double seconds) const;

private:
    struct Impl;
    class AppHost* app = nullptr;
    std::unique_ptr<Impl> impl;
    // extras: show changes that go with it; reaperTop: REAPER's newest undo point when it was made (or taken back)
    struct Step { EditPlan plan; int channel = 0; std::function<void()> undoExtra, redoExtra; juce::String reaperTop;
                  int order = 0, docSerial = 0; };   // the app: its place in the set's history, its step there (0: none)
    juce::String appUndo (bool redo);
    void appSync();
    int appGeneration = 0, appRedoEpoch = 0;
    std::vector<Step> undoStack, redoStack;
    int lastCount = -1;              // the project's change count after Hedron's last change, undo or redo
    bool lastWasHedronTop = false;   // then: Hedron's newest change came after REAPER's newest one
    void hook();
    void unhook();
    void noteChange();
    juce::String reaperUndoTop (bool redo) const;
    bool hedronIsNewest (bool redo) const;

    JUCE_DECLARE_NON_COPYABLE (ReaperBridge)
};

} // namespace sl
