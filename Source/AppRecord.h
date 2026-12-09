#pragma once

#include "AppPlayer.h"
#include "DrumHits.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include <mutex>

namespace sl
{

/** Recording the band from the audio interface's inputs (REC in the app): one folder per take, a mono 24-bit WAV per
    input at the interface's rate, a REAPER project of the take that lines the files up with the songs, and take.txt.

    Threads: arm / disarm / the questions come from the message thread. process() runs in the audio callback, right
    after the player rendered the same block, and never waits: the inputs go into a lock-free buffer (a few seconds
    long), a writer thread of its own takes them from there to the files. If the writer can't keep up (a disk that
    stalls), a block that doesn't fit is dropped, counted, and written as silence of the same length, so the files
    stay in time with the set. The WAV headers are brought up to date every two seconds: a take is readable up to
    then if the computer goes down. JUCE's WAV writer becomes RF64 by itself past 4 GB per file (at 48 kHz mono
    24 bit that is about 8 hours). */
class TakeRecorder
{
public:
    struct Input { int channel = 0; juce::String name; };

    /** What a take is recorded with (fixed when REC is switched on). */
    struct Options
    {
        juce::File root;                       // the recordings folder: a folder per take goes in here
        juce::String setName, place, interfaceName;
        juce::File setFile;
        std::vector<Input> inputs;             // the inputs recorded, in this order
        double sampleRate = 48000.0;
        int latencyIn = 0, latencyOut = 0;     // samples: the interface's input latency and the output's (with the
                                               // limiter's look-ahead): the recording is placed that much earlier
        bool whole = false;                    // "Record the whole rehearsal": one take from the first PLAY until
                                               // REC is switched off, through stops (the talk between songs)
        double bufferSeconds = 6.0;            // how much the buffer between the audio thread and the writer holds
    };

    /** A stretch of a take's files: from `fileStart` (seconds into the files) on, the set was at `setTime` and
        playing (or stopped: the talk between songs, only with `whole`). */
    struct Stretch { double fileStart = 0.0, length = 0.0, setTime = 0.0; bool playing = true; };

    /** Where a stretch goes in the set's timeline (and in the take's REAPER project): `aligned` stretches where they
        were played (the first time a place of the set was played in the take); the rest (stopped stretches, a place
        played again, a loop) one after the other after the end of the set. */
    struct Placed { double fileStart = 0.0, length = 0.0, at = 0.0; bool aligned = true; bool playing = true; juce::String label; };
    static std::vector<Placed> place (const std::vector<Stretch>&, double setEnd);

    /** A take that was written out. */
    struct Take
    {
        juce::File folder, project, info;
        std::vector<juce::File> files;         // one per input, in the inputs' order
        std::vector<Input> inputs;
        std::vector<Stretch> stretches;
        double sampleRate = 48000.0, seconds = 0.0;
        int droppedBlocks = 0;
        double droppedSeconds = 0.0;
        juce::String error;                    // what went wrong (the disk is full...), empty when all went well
    };

    TakeRecorder();
    ~TakeRecorder();

    /** REC on: the buffer is made and the writer started. A take starts with the first block the set plays (at once
        when it is playing). Error in plain words, empty when it's armed. */
    juce::String arm (const Options&);
    /** REC off: a take that is running ends here and everything is written out (the writer finishes it in the
        background; takesDone() says when). */
    void disarm();
    bool armed() const { return isArmed.load() && ! stopAsked.load(); }
    /** A take is being recorded (as of the last audio block). */
    bool recording() const { return inTakeNow.load(); }
    /** How long the take running (or the last one) is, seconds. */
    double takeSeconds() const;
    /** Blocks the writer couldn't take in this take (written as silence). */
    int dropped() const { return droppedNow.load(); }
    juce::String writerError() const;
    /** The folder of the take running, or of the last one. */
    juce::File currentFolder() const;
    /** Takes that were finished since the last call (message thread). */
    std::vector<Take> takesDone();
    /** The set the takes' REAPER projects and take.txt take the tempo and the songs from (copied). Any time. */
    void setSet (const ShowSet&);
    const Options& options() const { return opts; }

    /** One block of the inputs, after the player rendered the same block (audio thread). inputs: numInputs channels
        (null pointers are silence). spans: where the set was in this block (AppPlayer::lastSpans). */
    void process (const float* const* inputs, int numInputs, int numSamples, const AppPlayer::Span* spans, int numSpans);

    // the folder's name: "2026-12-07 20.31 Post Void (Rehearsal X32)", without characters a file name can't have
    static juce::String folderName (juce::Time, const juce::String& setName, const juce::String& place);
    // a file's name: "01 Kick.wav" (the input's number, from 1, and its name)
    static juce::String fileName (const Input&);
    /** Seconds of recording that fit in `bytesFree`: channels x rate x 3 bytes per second. */
    static double secondsLeft (juce::int64 bytesFree, int channels, double sampleRate);
    /** "2 h 10 min", "45 min", "under a minute". */
    static juce::String timeLeftText (double seconds);
    /** The take as a REAPER project: one track per file, each stretch an item where it was played (placeTake), the
        set's tempo map and songs (regions) over the same time. */
    static juce::String projectText (const ShowSet&, const Take&, const juce::File& project);
    /** take.txt */
    static juce::String infoText (const ShowSet&, const Options&, const Take&, juce::Time started);

    /** A take's folder as it lies on the disk (after a restart too): its files and where each stretch was played,
        read back from its REAPER project. */
    struct TakeFolder
    {
        juce::File folder, project;
        std::vector<juce::File> files;
        std::vector<Placed> placed;            // the same for every file
    };
    static bool readTakeFolder (const juce::File& folder, TakeFolder&, juce::String& error);
    /** The takes in the recordings folder, newest first (folders with a take.txt). */
    static juce::Array<juce::File> takesIn (const juce::File& root);

    /** "Use these as drum tracks for the light show": per drum kind one muted track ("Kick (drum stem)", role Other)
        with the take's files of that kind where they were recorded in the set (the aligned stretches; a file of a
        kind on the track already gives way where the new one lies). Muted: a stem never sounds, at no place, but
        the Timeline's Flashes from the drums reads it. kinds: per file of the take, the kind or -1 (not a drum).
        Returns how many clips went in. */
    static int addDrumStems (ShowSet&, const TakeFolder&, const std::vector<int>& kinds);
    /** The track a drum kind's stems go on: "Kick (drum stem)", "Snare (drum stem)", "Toms (drum stem)",
        "Overheads (drum stem)" (crashes), "Hi-hat (drum stem)". */
    static juce::String stemTrackName (DrumKind);
    /** What a file's name says it is: Kick, Snare, Toms, Crash (overheads, cymbals), HiHat, or -1. */
    static int guessDrumKind (const juce::String& name);

    // for tests: the writer waits (as a disk that stalls) while held; wait until the writer has written everything
    void holdWriter (bool hold) { writerHeld.store (hold); }
    bool waitUntilWritten (int timeoutMs = 10000);
    /** For tests: the take's start time (else the clock's). */
    std::function<juce::Time()> clock;

private:
    enum class Ev : int { Start, Stretch, Gap, End };
    struct Event { Ev kind = Ev::Start; juce::int64 at = 0; juce::int64 file = 0; double setTime = 0.0; bool playing = false; juce::int64 length = 0; juce::int64 wallMs = 0; };

    struct Writer;
    std::unique_ptr<Writer> writer;
    Options opts;
    std::atomic<bool> isArmed { false }, inTakeNow { false };
    std::atomic<int> droppedNow { 0 };
    std::atomic<juce::int64> takeFrames { 0 };

    // the audio thread's
    juce::AbstractFifo* ring = nullptr;
    juce::AudioBuffer<float>* ringBuffer = nullptr;
    juce::AbstractFifo* events = nullptr;
    Event* eventSlots = nullptr;
    bool inTake = false, started = false, inTail = false;
    juce::int64 stream = 0, inFile = 0, tailLeft = 0;
    double lastSet = 0.0;
    bool lastPlaying = false;
    std::atomic<bool> stopAsked { false }, writerHeld { false }, audioBusy { false };
    bool push (const Event&);
    void writeFrames (const float* const* inputs, int numInputs, int from, int n);

    mutable std::mutex setLock;                   // the set, the take's folder, the finished takes
    ShowSet set;
    juce::File folderNow;
    std::vector<Take> done;
    friend struct Writer;
};

} // namespace sl
