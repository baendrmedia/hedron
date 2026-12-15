#pragma once

#include "Timeline.h"

namespace sl
{

/** The Hedron app's own set: what REAPER's project is for the plugin. One timeline in project seconds, like a
    REAPER project, so the Timeline tab reads it the same way: songs are regions, Hedron's track holds the part and
    flash notes, the other tracks play audio files or send MIDI (the Helix units). */

/** A tempo (and time signature) change. */
struct TempoPoint
{
    double time = 0.0;      // project seconds
    double bpm = 120.0;     // quarter notes per minute
    int num = 0, den = 0;   // time signature from here on; 0 = unchanged
    bool linear = false;    // the tempo ramps linearly to the next point's (REAPER's "gradual" shape)
    double barPhase = -1.0; // >= 0: the bars are counted anew from here, with a bar line this many quarter notes after
                            // this point (0: right on it). A song moved to another place in the set starts with one,
                            // so it keeps its own bar lines whatever was played before it.
};

/** Musical time over the tempo changes: seconds to quarter notes and back, the bar and beat grid. */
class TempoMap
{
public:
    TempoMap();
    explicit TempoMap (std::vector<TempoPoint>);

    void set (std::vector<TempoPoint>);   // sorted by time; the first one is moved to 0 if later
    const std::vector<TempoPoint>& points() const { return pts; }

    double timeToQN (double seconds) const;
    double qnToTime (double qn) const;
    double bpmAt (double seconds) const;
    void timeSigAt (double seconds, int& num, int& den) const;

    /** Bar and beat lines from t0 to t1 (bars counted from 1 at time 0; qn set). */
    std::vector<GridLine> grid (double t0, double t1) const;

private:
    struct Segment { double time, qn, bpm, bpmEnd; int num, den; double barQN; int bar; bool stretch; };   // bar: the bar number at its
                                                                 // start; stretch: its bars start anew (signature change, barPhase)
    std::vector<TempoPoint> pts;
    std::vector<Segment> segs;
    std::vector<double> sigStart;   // per segment: the qn where its time signature's bars start
    std::vector<double> takesOver;  // per segment: the qn from which its stretch of bars counts (a barPhase point: the
                                    // point itself, its running bar started before it; else the same as sigStart)
    void build();
    const Segment& segmentAtTime (double) const;
    const Segment& segmentAtQN (double) const;
    double segmentLength (size_t i) const;   // seconds, infinity for the last
};

/** An audio file placed on a track. */
struct AudioClip
{
    juce::String file;             // as stored: relative to the set's folder (Media/x.wav) or absolute
    juce::String name;
    double position = 0.0;         // project seconds
    double length = 0.0;           // seconds on the timeline
    double offset = 0.0;           // seconds into the file where the clip starts (at rate 1)
    double rate = 1.0;             // playback rate: 1.1 = played 10 % faster
    bool keepPitch = true;         // ... at its own pitch, as REAPER does unless told otherwise; false: the pitch follows
    float gain = 1.0f;             // linear
    double fadeIn = 0.0, fadeOut = 0.0;   // seconds
    bool loop = false;             // the file starts again when the clip is longer than it
    bool muted = false;
};

/** Where a track (or the master) goes on the audio interface. */
struct TrackOutput
{
    int channel = 0;               // first output channel, 0-based (2 = outputs 3/4)
    bool mono = false;             // one channel only (the track's sum)
    float gain = 1.0f;             // linear
};

/** What a sound is for. A venue's output layout says where each role goes, so the same set plays right on the
    rehearsal room's X32 (click 3, cues 4, samples 5/6), another room's X18, or a 2-output interface at a concert
    (click and cues on 1, samples on 2). Original: the song as it was recorded, to program the lights to and to play
    along at home; the places for rehearsal and concerts send it nowhere (the band's REAPER sets call it "Track"). */
enum class Role { Song, Samples, Click, Cues, Other, Original };
constexpr int kRoles = 6;
const char* roleName (Role);   // what the user reads: "Backing track", "Samples", "Click", "Cues", "Other", "Original song"
const char* roleKey (Role);    // what files store (sets, the places in the settings): "Song", "Samples", "Click", "Cues", "Other", "Original"
const char* roleWord (Role);   // in a sentence, and what Test says on that role's output: "song", "samples", "click", "cues", "other", "original"
/** A track nobody named: "", "Track", "Track 3", "Spur 2", "Audio 1" (REAPER's and others' names for a new track).
    In the band's REAPER sets that's the original song. */
inline bool isUnnamedTrack (const juce::String& name)
{
    const auto n = name.trim().toLowerCase();
    if (n.isEmpty()) return true;
    for (auto* w : { "track", "spur", "audio" })
        if (n == w || (n.startsWith (juce::String (w) + " ") && n.fromFirstOccurrenceOf (" ", false, false).trim().containsOnly ("0123456789")))
            return true;
    return false;
}

/** The roles in the order the pickers list them (the backing track and the original song together). */
constexpr Role kRolesListed[kRoles] = { Role::Song, Role::Original, Role::Samples, Role::Click, Role::Cues, Role::Other };

/** One input of a place's interface for recording (REC): its number, the name its file gets ("Kick"), and
    whether it is recorded. */
struct RecordInput
{
    int channel = 0;               // 0-based input
    juce::String name;             // "Kick"; empty: "Input <n>"
    bool on = false;               // recorded
    bool operator== (const RecordInput& o) const { return channel == o.channel && name == o.name && on == o.on; }
};

/** The digital mixer a place has (a Behringer X32 or an X18 / XR18), for the Mixer tab and Stage mode's MIXES: how to
    reach it, and which of its buses are in-ear mixes. Nothing of it is in the set. */
struct PlaceMixer
{
    juce::String name;             // what the desk calls itself ("X32 Compact"); empty: no mixer here
    juce::String ip;               // "192.168.1.20"; empty: no mixer here
    juce::String model;            // what the desk said it is ("X32C", "XR18"): X32 or X-Air protocol (Mixer.h)
    int port = 0;                  // 0: the model's own (X32 10023, X-Air 10024); a made-up desk has its own
    std::vector<int> notInEars;    // the buses (1-based) that aren't in-ear mixes; empty: every bus is one
    bool isSet() const { return ip.isNotEmpty(); }
    bool operator== (const PlaceMixer& o) const { return name == o.name && ip == o.ip && model == o.model && port == o.port && notInEars == o.notInEars; }
    bool operator!= (const PlaceMixer& o) const { return ! (*this == o); }
};

/** Where one live drum (DrumTrigger) goes at a place. */
struct DrumOutput
{
    juce::String drum;             // DrumTrigger::id
    std::vector<TrackOutput> outputs;   // empty: not played here
    bool operator== (const DrumOutput& o) const
    {
        if (drum != o.drum || outputs.size() != o.outputs.size()) return false;
        for (size_t i = 0; i < outputs.size(); ++i)
            if (outputs[i].channel != o.outputs[i].channel || outputs[i].mono != o.outputs[i].mono || outputs[i].gain != o.outputs[i].gain) return false;
        return true;
    }
};

/** A place: where each role goes on one interface ("Home", "Rehearsal room"), and the interface it was last played
    with there. The user picks one; kept in the app's settings, not in the set. */
struct OutputLayout
{
    juce::String name;
    std::array<std::vector<TrackOutput>, kRoles> outputs;   // per Role; empty = not played
    juce::String deviceType, deviceName;                    // the place's interface (driver, name); empty: none remembered yet
    std::vector<RecordInput> record;                        // the interface's inputs as the user named them here, and
                                                            // which are recorded (REC); empty: nothing set up yet
    juce::String drumInput;                                 // the drummer's trigger module here (a MIDI input); empty: any
    std::vector<DrumOutput> drumOutputs;                    // where the live drums go; one that isn't listed: with the samples
    PlaceMixer mixer;                                       // the mixer here (the Mixer tab), if any
    juce::String rig;                                       // the set's light rig played here, by name; empty: the set's first
    /** The lights' brightness per kind here (Calibrate's "Brightness by kind of light"): a small club needs the front
        down and the back up. Put into the show when the place is picked. */
    Trims trims = neutralTrims();
    bool hasTrims = false;                                  // set here (else the place plays every kind at 100 %)
    float lightLimit = 1.0f;                                // the lights' brightness here, at most (1 full, 0.7 a club,
                                                            // 0.35 a rehearsal room): every light scaled by it
};

/** The place a new user starts with: "Home", everything on outputs 1/2. More are the user's own to make. */
std::vector<OutputLayout> defaultLayouts();

/** The three places Hedron came with up to build 36: Rehearsal X32, Concert (2 outputs), Laptop (everything on 1/2).
    Only for a computer that plays at one of them, and as examples in the tests (one that uses many outputs, one that
    uses two, one that plays the original song). */
std::vector<OutputLayout> exampleLayouts();

struct SetTrack
{
    enum class Kind { Audio, Midi, Hedron };

    juce::String name;
    Kind kind = Kind::Audio;
    std::vector<AudioClip> clips;              // Audio
    std::vector<TimelineItem> midiItems;       // Midi and Hedron: notes and CC / program changes in project seconds
    float volume = 1.0f;                       // linear
    float pan = 0.0f;                          // -1 left .. 1 right
    bool muted = false;
    Role role = Role::Song;                    // Audio: goes where the layout sends this role
    bool ownOutputs = false;                   // Audio: ignore the layout, use `outputs` (and the master if toMaster)
    bool toMaster = true;                      // with ownOutputs: plays through the master's outputs
    std::vector<TrackOutput> outputs;          // with ownOutputs: straight to these outputs
    juce::String midiDevice;                   // Midi: the output device's name (empty: none chosen yet)
    int reaperMidiOut = -1;                    // Midi: REAPER's device index from an imported project, -1 = none
    int midiChannel = 0;                       // Midi: 0 = as recorded, 1-16 = everything on that channel
    bool sendClock = false;                    // Midi: MIDI clock (24 a beat) to its device, at the set's tempo where it
                                               // is, playing or not (a Helix's delays and modulation follow it)
    double playOffset = 0.0;                   // Midi and Hedron: the track's events go out this much later (seconds;
                                               // < 0 earlier, e.g. -0.067 so a Helix switches on the beat), as REAPER's
                                               // track playback offset; the timeline still shows them on the grid
};

/** The app's own click, made from the tempo map (no audio file needed). */
struct Metronome
{
    bool on = true;
    bool countInOnly = false;                  // only before a song: from its region start to where the song starts
    float volume = 0.5f;                       // linear
    int sound = 0;                             // 0 click, 1 beep, 2 woodblock, 3 cowbell
    bool accent = false;                       // the first beat of a bar higher (off: the same click on every beat,
                                               // so a song with unmarked time signature changes doesn't throw anyone)
    int subdivision = 1;                       // clicks per beat: 1, 2 (8ths), 3 (triplets), 4 (16ths)
    // goes where the layout sends Role::Click
};

/** Spoken cues for the in-ears, in the count-in before each song: the song's name at the start of its region, then
    "one, two, three, four" (or beeps) over the last bar before the song starts (where its first audio clip starts, on
    the bar).
    Optional: a part marker's first word ("Chorus" for "Chorus 2 blue") a little before the marker.
    The voice: files in `folder` (<song name>.wav, one.wav .. eight.wav, chorus.wav ...; wav/aiff/mp3/flac); the app
    makes missing ones with the computer's own voice. */
struct SpokenCues
{
    bool on = true;
    bool songNames = true;
    bool countIn = true;
    bool countBeeps = false;                   // the count-in as beeps instead of the voice's "one, two, three, four"
    bool partNames = false;
    juce::String folder;                       // relative to the set's folder or absolute; empty = the app's voice folder
    double leadBeats = 2.0;                    // part names: this many beats before the marker
    float volume = 0.7f;
    // goes where the layout sends Role::Cues
};

/** A sample to fire by hand (a speech, a bell): from the Set tab, a key or a MIDI note. */
struct SamplePad
{
    juce::String name;
    juce::String file;                         // like AudioClip::file
    float gain = 1.0f;
    bool hold = false;                         // plays while held (else to the end; pressing again stops it)
    int key = 0;                               // keyboard key code, 0 = none
    int midiNote = -1;                         // a note from a MIDI input, -1 = none
    // goes where the layout sends Role::Samples
};

/** A drum the drummer plays live: a note from the trigger module (a MIDI input) plays its sound, at any time, whatever
    the set does (STOP, BLACKOUT and the set's volume don't touch it). Where it goes, and which input the module is,
    belong to the place (OutputLayout::drumOutputs, drumInput). */
struct DrumTrigger
{
    juce::String id;                           // what the places know it by ("kick"); stays when it's renamed
    juce::String name;
    int note = -1;                             // the MIDI note that plays it, -1 = none yet. Two drums may have the same: both sound
    int channel = 0;                           // the MIDI channel it listens to, 0 = any
    juce::String file;                         // its sound, like AudioClip::file; empty: the built-in one
    int sound = 0;                             // the built-in sound: 0 kick, 1 snare, 2 tom
    float gain = 1.0f;                         // linear
    float dynamics = 1.0f;                     // 1: as hard as it's hit; 0: every hit as loud as the hardest
    int softest = 1;                           // hits softer than this velocity don't play (crosstalk); 1: all do
    int apartMs = 25;                          // a hit this soon after the last one is the same hit; 0: off
    bool muted = false;
    bool usePlugin = false;                    // the set's drum plugin plays it (its own sound is then the backup)
    int pluginNote = -1;                       // the note the plugin gets; -1: the one that came in
};
constexpr int kMaxDrums = 12;

/** The drum plugin (a VST3) that plays the live drums, if any: it runs in a program of its own (DrumPlugin). Where it
    goes belongs to the place, like a drum's (drumOutputs: "plugin" its main outputs, "plugin 2" to "plugin 4" the others). */
struct DrumKitPlugin
{
    juce::String file;                         // the .vst3 on the computer it was picked on
    juce::String name;                         // "Kontakt 8"
    juce::String state;                        // what it was set to (base 64)
    float gain = 1.0f;                         // linear
    bool isSet() const { return file.isNotEmpty(); }
};
constexpr int kPluginPairs = 4;
/** The drums a set starts with: Kick on note 36, Snare on note 38. */
std::vector<DrumTrigger> defaultDrums();
/** Where a drum goes at a place: what the place says, else with the samples. */
std::vector<TrackOutput> drumOutputs (const OutputLayout&, const DrumTrigger&);
/** Where the drum plugin's outputs go (pair 0: its main ones; the others go with them unless the place says otherwise). */
std::vector<TrackOutput> pluginOutputs (const OutputLayout&, int pair);
inline juce::String pluginPairId (int pair) { return pair == 0 ? juce::String ("plugin") : "plugin " + juce::String (pair + 1); }

/** An extra count-in inside a song (before a break, after a stop), set on the Timeline tab's Show lanes: beats from
    its time on, on the Cues output, in time with the tempo map (also with the metronome off or on count-in only). */
struct CountIn
{
    double time = 0.0;                         // its first beat (project seconds)
    int beats = 4;                             // how many beats (1 to 16; spoken: up to 8)
    bool voice = false;                        // false: beeps (the metronome's sound, the first one higher);
                                               // true: "one, two, three, four" (the voice files of the spoken count)
};

/** A word said at a moment of a song ("Break", "Chorus", "Stop"), set on the Timeline tab's Say lane: the computer's
    voice says it (made once like the songs' names, a file in the voice folder), on the Cues output. */
struct SpokenWord
{
    double time = 0.0;                         // project seconds
    juce::String text;
};

/** The times of a count-in's beats: from its time on, a beat as long as the signature there says (a quarter in x/4,
    an eighth in x/8), following tempo changes. */
std::vector<double> countInBeatTimes (const TempoMap&, const CountIn&);

/** Per song (a region, found by its number): what happens after it and how it starts. */
/** What the lights do when a song is over and the set waits for PLAY at the next song's start: fade to the
    between-songs look (a warm front wash, the band can talk to the crowd), keep the song's last look, or go dark. */
enum class SongEnd : uint8_t { Between, Hold, Blackout };

struct SongOptions
{
    int region = 0;                            // the region's number
    bool goOn = false;                         // after the song, play on into the next one (else stop at the next
                                               // song's start and wait for PLAY: the band's default, decision 12)
    int countInBars = 2;                       // bars between the region's start and where the song starts (new songs)
    bool notTonight = false;                   // left out tonight: it stays in the set, PLAY and the song jumps pass
                                               // over it (playing arrives at the next song that is played)
    SongEnd atEnd = SongEnd::Between;          // the lights after it, while the set waits (a song that goes on: none)
};

struct ShowSet
{
    juce::File file;                           // the .hedronset; media paths are relative to its folder
    std::vector<SetTrack> tracks;
    std::vector<TimelineMarker> markers;       // markers and regions (= the songs)
    TempoMap tempo;
    float masterVolume = 1.0f;                 // REAPER's master track (tracks with ownOutputs + toMaster)
    float outputVolume = 1.0f;                 // "Volume (all outputs)" on the Set tab: the whole set's sound,
                                               // every output, before the limiter (linear, 0 .. 2 = +6 dB)
    std::vector<TrackOutput> masterOutputs { TrackOutput {} };   // tracks with ownOutputs + toMaster: outputs 1/2
    juce::String show;                         // the Hedron show as JSON (what the plugin saves as its state)
    Metronome metronome;
    SpokenCues cues;
    std::vector<SamplePad> samplePads;
    std::vector<DrumTrigger> drums;            // the drums played live (at most kMaxDrums)
    DrumKitPlugin drumPlugin;                  // the plugin that plays them, if any
    std::vector<SongOptions> songOptions;      // songs without an entry: the defaults
    bool darkBeforeFirstSong = false;          // the lights before the first song (the doors open): dark, else the
                                               // between-songs look
    std::vector<CountIn> countIns;             // extra count-ins inside songs, by time
    std::vector<SpokenWord> spokenWords;       // words said inside songs, by time
    /** Songs put on the shelf (not played for now): each one a set of its own with that one song and everything that
        is its (app::songAlone), its file this set's, so its media paths are stored as this set's are. */
    std::vector<ShowSet> shelf;
    const SongOptions* findOptions (int region) const;   // nullptr: the song has the defaults
    SongOptions& optionsFor (int region);      // made with the defaults if missing

    /** Does a spoken cue (a clip on a Cues track) that starts before a song's region open that song: it starts up to
        4 s before the region and runs on into it for a second or more (a short one: for half its length or more).
        The band's guides start two seconds before the region and run just under two seconds into it. One rule for
        where a song begins (songEntry) and for which song a cue goes with when songs are moved. */
    static bool cueOpens (double clipStart, double clipLength, double regionStart);
    /** Where a song begins for PLAY, a song jump and a song that waits: its region's start, or earlier where it is
        announced or counted in (one that starts after `after`, the song before's start): a spoken cue that opens it
        (cueOpens), or, in the quiet after the song before's sounds (at most 8 s before the region), a spoken cue or
        the song's tempo starting (its count-in). Regions in REAPER sets often start a bar after the count-in. */
    double songEntry (double regionStart, double after) const;

    int hedronTrack() const;                   // index of the first Hedron track, -1 if none
    double length() const;                     // end of the last clip, item or region
    juce::File resolve (const juce::String& path) const;   // a clip's file: relative to the set's folder, '\' or '/'
};

/** The set as a .hedronset (JSON) and back. */
bool saveSet (const ShowSet&, const juce::File&, juce::String& error);
/** The two halves of saveSet, for saving without holding up the window: the set as text (quick, wherever the set
    lives), and the text into the file (a temporary file first, the version before kept as .bak, then replaced:
    slow on an SD card, any thread, the file is never half-written). keepBak false: no .bak (the autosave's copy:
    nothing reads a .bak of it, and it would be written to the card a second time every three minutes). */
juce::String setToText (const ShowSet&);
bool writeSetText (const juce::String& text, const juce::File&, juce::String& error, bool keepBak = true);
bool loadSet (const juce::File&, ShowSet&, juce::String& error);

/** Repairs which song the part changes on Hedron's track say they belong to. Up to build 37 a song that was moved, or
    copied from another set, had its control changes (songCC) renumbered but not the program changes that say the same:
    a part change without a control change next to it then played another song's part. In an item whose control changes
    all name one song, the program changes name it too. True when something was wrong. */
bool repairSongSelects (ShowSet&, int songCC);
/** A set from its text (a song file's set, read from the zip): `file` is where its media paths count from. */
bool setFromText (const juce::String& text, const juce::File& file, ShowSet&, juce::String& error);

} // namespace sl
