#pragma once

#include "AppSet.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>

namespace sl
{

/** Where each region's song starts: its first audio clip inside the region (not a click or cues track), on the
    nearest bar line; the region's start when it has none. Same order as the set's regions. */
std::vector<double> findSongStarts (const ShowSet&);

/** One sound of the spoken cues and the count-ins, where the player plays it. */
struct PlannedCue
{
    double time = 0.0;          // the moment (or the beat) it belongs to, project seconds
    juce::File file;            // the voice file (none for a beep)
    bool beep = false;          // a count-in's beep (countInBeep)
    bool onBeat = false;        // a counted number: it starts soundAttack (file) earlier, so its vowel is on the beat
    juce::String key;           // the word, as the voice file's name is matched ("redshift", "one")
};
/** The spoken cues and count-ins of a set in time order of the set's lists (not sorted): song names, the spoken
    count before each song, part names, the Say lane's words, the count-ins. The voice files are looked up in the set's
    cues.folder, or fallbackVoiceFolder when that's empty (its recordings first, kRecordedVoiceFolder). A song's name
    that runs into its count-in leaves out the numbers it would be said over (the last two always stay). missing: the
    words without a voice file (once each). */
std::vector<PlannedCue> planCues (const ShowSet&, const juce::File& fallbackVoiceFolder, std::vector<juce::String>* missing = nullptr);
/** The voice folder's own recordings ("Record the voice") are in this folder inside it. They win over the files the
    computer's voice made (the same name in the voice folder itself), and making the voice files again never
    touches them. */
inline const char* const kRecordedVoiceFolder = "Recorded";
/** A word's voice file in a voice folder: the recording if there is one, else the made one; none: no file. */
juce::File voiceFileFor (const juce::File& voiceFolder, const juce::String& stem);
/** Where a sound ends, in seconds from its start: the last moment it is still loud (more than 40 dB under its
    loudest), so a spoken name's trailing silence doesn't count. Remembered per file (its size and time). */
double soundEnd (const juce::File&);
/** Where a sound gets loud, in seconds from its start (the vowel of a spoken number); what the player moves a counted
    number earlier by. */
double soundAttack (const juce::File&);
/** The count-ins' beep (1760 Hz, 40 ms, the band's REAPER beep), mono, at this sample rate. */
std::vector<float> countInBeep (double sampleRate);

/** Plays a set: the audio clips to their outputs, the metronome, the spoken cues, the MIDI tracks' events (for the
    MIDI devices) and the Hedron track's notes (for the light engine), all on the audio device's clock.

    Threads: setSet, prepare and the transport calls come from the message thread; process() runs on the audio thread
    and never waits for a lock, a file or memory. Audio is read from disk ahead of the playhead on a background thread;
    the start of every region (song) is kept in memory so jumping to a song starts at once. */
class AppPlayer
{
public:
    AppPlayer();
    ~AppPlayer();

    /** A new or changed set (copied; the old one is let go safely). Keeps the position. */
    void setSet (const ShowSet&);

    /** Where each role goes (the venue's layout); tracks with ownOutputs keep theirs. Any time. */
    void setLayout (const OutputLayout&);

    /** Before playing, and whenever the device changes. */
    void prepare (double sampleRate, int maxBlockSize, int numOutputChannels);

    /** The pitch below which the Hedron track's notes are part changes (the show's first flash pad note): on play and
        after a jump the last part change before the position (and the last song CC) are sent again, so the lights
        are in the right part straight away. */
    void setFirstPadNote (int pitch);

    /** Light timing earlier than the sound (seconds, >= 0): the Hedron track's events go out this much before
        their place on the timeline, and head() is that much ahead, so the light engine works on the moment that
        is about to sound (what a host does for a plugin that reports latency). position() stays with the sound. */
    void setLightsLead (double seconds);

    /** One audio block. outputs: numOutputs channels, cleared and filled. hedronMidi: the Hedron track's events in
        this block (sample offsets), for the light engine. trackMidi: called once per MIDI track that has events in this
        block (track index, events with sample offsets). */
    void process (float* const* outputs, int numOutputs, int numSamples, juce::MidiBuffer& hedronMidi,
                  const std::function<void (int track, const juce::MidiBuffer&)>& trackMidi);

    // transport (message thread)
    void play();
    void stop();                                  // stops and goes back to where play started
    void pause();                                 // stops where it is
    void seek (double seconds);
    void setLoop (double start, double end, bool on);
    bool isPlaying() const { return playing.load(); }
    double position() const { return pos.load(); }   // seconds, at the start of the block being played
    /** Playing stops by itself at the end of the set (the end of its last clip, item or song), where it is.
        And at the start of the next song, exactly there, when the song before it doesn't go on into it
        (SongOptions::goOn off, the default): the set waits for PLAY. Not inside a loop that is running. */
    /** How often playing stopped at a song that waits for PLAY. */
    int waitStops() const;
    /** What the song before the last of those says the lights do while the set waits (SongOptions::atEnd). Read it
        after waitStops() went up. */
    SongEnd lastWaitEnd() const;
    /** For tests: called on the audio thread the moment a wait stops the set (a jump made right then). Empty in use. */
    std::function<void()> onWaitStopForTest;

    /** Sends every MIDI track's device what it would have at the position once more (each channel's last program,
        every controller's last value: what a jump to this place sends), playing or standing still. Not the lights. */
    void resendMidi();
    /** The last process() put the lights back into their part (on play or after a jump): that note is no played
        part change (the light engine doesn't learn the part's start from it). Audio thread. */
    bool chasedInLastBlock() const;

    /** Sample pads (ShowSet::samplePads): start (or, for a hold pad, keep playing until stopSample) / stop.
        Any thread; plays from the next block. */
    void triggerSample (int pad);
    void stopSample (int pad);
    /** Is this pad's sound playing (as of the last audio block)? */
    bool sampleSounding (int pad) const;

    /** Where each region's song starts (its first audio clip in the region, on the nearest bar): the count-in and
        the spoken count are before it. Same order as the set's regions. */
    std::vector<double> songStarts() const;

    /** Offline rendering (tests, bouncing): process() reads the audio it needs itself and waits for it, so every
        block is complete however fast it's called. Off (the default) for a real device. */
    void setNonRealtime (bool);

    /** True once everything kept in memory (the songs' starts, the audio around the play head) is read: a jump to a
        song then starts at once. False for a moment after setSet, prepare or a jump elsewhere. */
    bool loaded() const;

    /** How much of every song's start is kept in memory: kPreloadSeconds (10) from each region's start, less when
        that would be more than 512 MB for the whole set (never under 2 s); megabytes: about how much that is. */
    struct Preload { double seconds = 0.0; double megabytes = 0.0; };
    Preload preload() const;

    /** The voice files' folder when the set's cues.folder is empty: the set's Media/Voice, or the app's own voice
        folder (AppSession::voiceFolder; pushSet tells it). Its Recorded folder wins (planCues). */
    void setVoiceFolder (const juce::File&);

        /** For the light engine's play head in the current block (audio thread). */
    struct Head { bool playing = false; double seconds = 0.0, qn = 0.0, bpm = 120.0; int num = 4, den = 4; };
    Head head() const;

    /** Where the set was during the last process() (audio thread, right after it): from each span's sample
        offset in the block on, the set was at `seconds` (at that offset) and playing or not, until the next span.
        A new span starts wherever the position doesn't simply run on: a jump, a loop, a stop for a song that waits,
        PLAY, STOP. The first span is at offset 0. What the recorder (TakeRecorder) places the inputs by. */
    struct Span { int offset = 0; double seconds = 0.0; bool playing = false; };
    static constexpr int kMaxSpans = 16;
    int lastSpans (Span* out, int max) const;

    /** Levels for meters: peak of each output since the last call (message thread). */
    std::vector<float> takePeaks();

    struct Impl;
private:
    std::unique_ptr<Impl> impl;
    std::atomic<bool> playing { false };
    std::atomic<double> pos { 0.0 };
};

} // namespace sl
