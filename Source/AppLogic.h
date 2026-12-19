#pragma once

#include "AppSet.h"
#include "ShowHealth.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <functional>
#include <map>

/** The Hedron app's plain logic (no windows, no devices): output names, venue layouts as text, what a track is,
    songs, the gig check's rules, relinking files. Tested in Tests/AppShellTests.cpp. */
namespace sl::app
{

//==============================================================================
// Output names: what the user calls the interface's outputs ("PA", "In-ears"), kept per interface.

/** One choice in an output picker. */
struct NamedOutput
{
    juce::String label;            // "PA (1/2)", "Click (3)", "Outputs 5/6"
    int channel = 0;               // first channel, 0-based
    bool mono = false;
    bool single = false;           // one side of a pair that isn't split: listed under "Single outputs"
};

struct OutputNames
{
    /** Outputs 2i+1 / 2i+2. */
    struct Pair
    {
        juce::String name;         // the pair's name ("PA")
        juce::String left, right;  // when split: each output's own name ("Click", "Cues")
        bool split = false;        // used as two single outputs
    };
    std::vector<Pair> pairs;

    const Pair* pair (int channel) const;
    Pair& pairFor (int channel);   // grows the list

    juce::var toVar() const;
    static OutputNames fromVar (const juce::var&);
};

/** "Outputs 3/4" or "Output 3" (channel 0-based). */
juce::String plainOutputName (int channel, bool mono);

/** What the user sees for an output: "PA (1/2)", "Click (3)", "PA left (1)", "Outputs 5/6". */
juce::String outputLabel (const OutputNames&, int channel, bool mono);

/** The same, saying so when the interface doesn't have that output: "Outputs 7/8 (not on this interface)". */
juce::String outputLabel (const OutputNames&, int numChannels, const TrackOutput&);

/** Where something goes, in words: "Off", "PA (1/2)", "PA (1/2) + In-ears (3/4)". */
juce::String routeLabel (const OutputNames&, int numChannels, const std::vector<TrackOutput>&);

/** Every output a picker offers on an interface with numChannels outputs: the pairs (a split pair as its two
    outputs), then the single outputs of the pairs that aren't split. */
std::vector<NamedOutput> outputChoices (const OutputNames&, int numChannels);

/** Is the output on an interface with this many channels? */
bool outputExists (const TrackOutput&, int numChannels);

//==============================================================================
// Venue layouts (where each role goes), kept in the app's settings.

juce::var layoutsToVar (const std::vector<OutputLayout>&);
std::vector<OutputLayout> layoutsFromVar (const juce::var&);

/** The light rig a place plays with in a set: the one it names, else the set's first (the place names none, or one
    the set doesn't have: then `missing` is that name). */
int rigForPlace (const Show&, const juce::String& placeRig, juce::String* missing = nullptr);

/** The layout that fits an interface best when nothing was chosen: the first whose outputs all exist. */
int bestLayoutFor (const std::vector<OutputLayout>&, int numChannels);

/** The layout in use until the user says where they are: "Laptop" (everything on outputs 1/2: right for headphones
    and the computer's speakers, and nothing ends up on one side only). The one named so, else the first that sends
    every role to 1/2, else bestLayoutFor. */
int startLayout (const std::vector<OutputLayout>&, int numChannels);

/** The place Hedron suggests for an interface, -1 when it has no idea: the rehearsal room's layout for a mixer with
    6 or more outputs that is called X32, X-USB, X18 or XR18. */
int suggestedLayout (const std::vector<OutputLayout>&, const juce::String& deviceName, int numChannels);

/** How many outputs a layout needs (the highest one it uses). */
int outputsNeeded (const OutputLayout&);

/** A layout in one line, the roles that share an output together: "Click: Output 3.  Cues: Output 4.  Song, Samples:
    Outputs 5/6." (roles that go nowhere are left out). */
juce::String layoutInWords (const OutputLayout&, const OutputNames&);

/** One line per role for the Set tab: "Click: Click (3)". */
juce::String layoutSummary (const OutputLayout&, const OutputNames&, int numChannels);

/** A place's routing in one short line for under its box on the Set tab, the roles that share an output together:
    "click > Click (3)    cues > Cues (4)    song + samples > PA (5/6)". Roles that go nowhere are left out; Other
    only withOther (the set has such a track). */
juce::String layoutLine (const OutputLayout&, const OutputNames&, int numChannels, bool withOther);

/** The place that remembers this interface (the first one), -1 when none does. */
int placeForInterface (const std::vector<OutputLayout>&, const juce::String& deviceName);

/** What Hedron says about an interface that was just plugged in. */
struct InterfaceOffer
{
    juce::String type, name;       // the driver and the interface; name empty: nothing to offer
    int place = -1;                // the place that remembers it, -1: no place knows it
    bool operator== (const InterfaceOffer& o) const { return type == o.type && name == o.name && place == o.place; }
};
/** The interfaces that are there now and weren't before (each "driver|name"), the newest last. The interface in use and
    the one the user chose aren't news. */
juce::StringArray newInterfaces (const juce::StringArray& before, const juce::StringArray& now, const juce::String& inUse, const juce::String& chosen);

/** Is the driver Windows' ASIO? Its "interfaces" are the installed drivers, whether or not their box is connected. */
bool isAsioType (const juce::String& driver);

/** Do an ASIO driver's name and a Windows endpoint's name ("Speakers (X-USB Audio)", "OUT 1-2 (XR18)") mean the same
    box? Both are a Behringer X32 (X32, X-USB, X-LIVE) or both an X-Air (X18, XR18, XR16, XR12, X-AIR), or they share
    a word that says who made it or which model it is ("Focusrite", "Scarlett", "UR22"...). Words every driver has
    (USB, Audio, ASIO, Speakers...) don't count, and drivers that stand for any sound card (ASIO4ALL, FlexASIO,
    Realtek...) match nothing. */
bool sameBox (const juce::String& asioDriver, const juce::String& endpoint);

/** Can an ASIO driver's box be told from the endpoints' names at all (has its name a word sameBox goes by)? When
    not, Hedron can't see whether it is connected and takes it as connected. */
bool asioBoxHasName (const juce::String& asioDriver);

/** The installed ASIO driver an endpoint that arrived belongs to ("" when none): `all` are the interfaces listed
    now, each "driver|name". */
juce::String asioDriverFor (const juce::String& endpoint, const juce::StringArray& all);

/** Is this interface connected, going by the list ("driver|name" each)? Listed is connected, except for an ASIO
    driver (always listed): that one counts as connected while an endpoint of the same box is listed under another
    driver, or when its name doesn't say which box it is. driver empty: under any driver. */
bool interfaceConnected (const juce::StringArray& all, const juce::String& driver, const juce::String& name);

/** What Hedron offers for an interface that arrived: on Windows the ASIO driver of the same box instead of its
    WASAPI / DirectSound endpoint (accepting the endpoint would put the place on two outputs). The same id when
    there is no such driver. */
juce::String offerIdFor (const juce::String& arrived, const juce::StringArray& all);

/** Is a newly plugged-in interface worth offering as a place's interface? Not one with fewer than 2 outputs
    (numOutputs < 0: not known, taken as enough), not a Helix / HX (they are USB interfaces too, but nobody plays
    the backing tracks through one by accident), and not a MIDI device the set uses (a track's device, the lights'
    box, the foot switch). The place editor can still point a place at such an interface on purpose. */
bool worthOffering (const juce::String& name, int numOutputs, const juce::StringArray& midiDevicesInUse);

/** The MIDI devices a set sends to (its MIDI tracks' devices), for worthOffering. */
juce::StringArray midiDevicesOf (const ShowSet&);

/** What picking a place does to the interface. */
enum class PlaceSwitch
{
    RoutingOnly,   // the place has no interface of its own, or it is the one that's open: only what goes where changes
    OpenNow,       // its interface is connected and the set stands still: open it
    Ask,           // its interface is connected but the set is playing: switching stops the sound for a moment
    Away           // its interface isn't connected: the open one keeps playing, Hedron switches when it's plugged in
};
PlaceSwitch placeSwitch (const juce::String& placeInterface, const juce::String& openInterface, bool placeInterfaceConnected, bool playing);

/** "<interface> isn't connected: playing on <current> for now; Hedron switches when it's plugged in" ("" when the
    place's interface is the open one, or it has none). */
juce::String placeAwayLine (const juce::String& placeInterface, const juce::String& openInterface);

//==============================================================================
// Tracks and songs

/** A role from a track's or file's name: "Click", "Klick", "Guide", "Cues", "Samples", "FX"... Song otherwise.
    sure: the name said so (a word like "click" or "backing" was in it); false when Song is only the fallback. */
Role guessRole (const juce::String& name, bool* sure = nullptr);

/** What a track is, for the Set tab: Song, Samples, Click, Cues, Other, MIDI, Lights. */
juce::String trackKindLabel (const SetTrack&);

/** Where a track plays: its role's outputs from the layout, or its own. */
std::vector<TrackOutput> trackOutputs (const ShowSet&, const SetTrack&, const OutputLayout&);

/** A song: a region of the set. */
struct SongInfo
{
    int marker = -1;               // index into ShowSet::markers
    juce::String name;
    double start = 0.0, end = 0.0;
};
std::vector<SongInfo> songsOf (const ShowSet&);

/** The song a time is in (-1: before the first; between songs: the one before). The same as songOwning. */
int songAt (const std::vector<SongInfo>&, double seconds);

/** Is the song left out tonight (SongOptions::notTonight)? It stays in the set; PLAY, the song jumps and playing
    through pass over it. */
bool notTonight (const ShowSet&, const SongInfo&);
std::vector<bool> songsLeftOut (const ShowSet&);   // per song of songsOf
/** The nearest song from `from` on (step +1) or back (step -1) that is played tonight, `from` itself included;
    -1 when there is none that way. */
int songTonight (const ShowSet&, const std::vector<SongInfo>&, int from, int step);
/** "6 songs, 26:05", or "5 songs tonight, 21:38  (1 left out)" when songs are left out. */
juce::String setTotalText (const ShowSet&, const std::vector<SongInfo>&);

/** What starts this close before a song's start is the song's: a Helix change REAPER put a fraction of a
    millisecond before the region (its MIDI item sits on the tick grid, the region doesn't) must go where the song goes. */
constexpr double kSongStartSnap = 0.010;
/** The song a clip, MIDI item or marker belongs to by where it starts (-1: before the first song): the last song
    that starts at or before it, or within kSongStartSnap after it. */
int songOwning (const std::vector<SongInfo>&, double seconds);

/** A song moved to another place in the set (see moveSong). */
struct SongMove
{
    bool moved = false;
    std::vector<int> order;        // order[place after] = the song's place before
    std::vector<double> shift;     // per place before: how far the song's content moved (seconds, later > 0)
    SongMove inverse() const;      // the move that puts everything back
};

/** Moves the song at place `from` to place `to` (both as songsOf counts them): its region with everything that starts
    in it up to the next song (all tracks' clips and MIDI items, the Hedron items, the markers, and the pause after
    it; see songOwning) goes there, the songs in between close up or make room. The set still starts where it did, and it is as long
    as before (but for the pause after what is now the last song). The last song goes with everything up to its
    last sound or event, so nothing of it is squeezed against the song that comes after it now.
    Each song keeps its own tempo, tempo changes, time signatures and bar lines: the tempo map is written anew from
    the first song that moved, every song there starting with its own tempo and its own bar (TempoPoint::barPhase).
    The regions' numbers stay with the places (the first song is still number 1 if it was), the names go with the songs. */
SongMove moveSong (ShowSet&, int from, int to);

/** Sounds and MIDI items a move may have put in the wrong place: they start in one song and run more than a second
    into the next (a spoken count-in for the next song, say), and those two songs are no longer one after the other.
    They went with the song they start in. `before`: the set before the move. One line each, for the user to check. */
juce::StringArray soundsLeftBehind (const ShowSet& before, const SongMove&);

/** The show's setlist after such a move: the songs change places as their regions did (a song is its region, found
    by the region's number), and what each part knows about where it starts moves along. regionNumbers: the regions'
    numbers in set order (the same before and after). A region the setlist has no song for (taken out on the Show
    tab) is passed over: the songs that are there change places among themselves. Returns each song's new index
    by its old one (the value of the song select control change on Hedron's track); empty when nothing changes. */
std::vector<int> moveShowSongs (std::vector<Song>&, const std::vector<int>& regionNumbers, const SongMove&);

/** Hedron's track says which song its part changes belong to, twice: a program change, and control change songCC
    (a VST3 host passes only that one on), both the song's index in the setlist. After the setlist changed places, both
    follow. programs: program changes pick songs in this show (picksSongs); else they pick looks and are left alone. */
void remapSongSelects (ShowSet&, int songCC, const std::vector<int>& newIndexByOld, bool programs = true);

//==============================================================================
// A song on its own: the shelf, song files, songs from another set

/** A song with everything that belongs to it, as a set of its own with that one song (its region numbered 1). What
    comes before its region (a spoken cue that opens it) starts at 0. Its tracks: the ones with something in the song,
    and Hedron's. Its tempo: the song's own (its bars start at the region, TempoPoint::barPhase). Its options,
    count-ins, spoken words and part markers. `show` (JSON): the light show with only this song in its setlist (its
    parts' times in the new set's seconds) and only the My looks its parts use. Media paths stay as `set` stores them
    and the new set has `set`'s file, so they point at the same files. A song that isn't there: an empty set. */
ShowSet songAlone (const ShowSet& set, const Show& show, int song);

/** Puts the song of `alone` (a set songAlone made, from this set or another) into `set` at place `place` (0 to the
    number of songs; past that: the end). Its tracks go onto this set's tracks of the same name and kind (made when
    missing), it gets a new region number, its tempo, options, count-ins and words come along. Into `show`'s setlist
    goes its song, with the My looks its parts use: the same look where `show` has it, else into a free My looks
    slot. Returns the song's place, -1 when `alone` has no song. `notes`: what the user should know (looks without a
    free slot). */
int putSong (ShowSet& set, Show& show, const ShowSet& alone, int place, juce::StringArray* notes = nullptr);

/** Takes a song out of the set: everything songAlone takes with it, its region, and its song in `show`'s setlist;
    the songs after it close up. */
void takeOutSong (ShowSet& set, Show& show, int song);

/** The tracks with something in the song. */
std::vector<int> tracksInSong (const ShowSet&, const SongInfo&);

/** "3:07" (or "1:02:03"). */
juce::String timeText (double seconds);

/** Bar and beat at a time, counted from another time (the song's start): "12.3". */
juce::String barText (const TempoMap&, double from, double seconds);

/** Linear gain as the slider shows it and back: 0..1.5 on the slider, 1 = 0 dB, shown as dB. */
juce::String gainText (float gain);

/** A new song at the end of the set from audio files (name, length in seconds): a region, and each file on the
    audio track of its role (made if needed). Returns the region's start. */
struct NewFile
{
    juce::File file;
    double length = 0.0;
    Role role = Role::Song;        // used when roleGiven (the user confirmed it); else guessed from the file's name
    bool roleGiven = false;
    double skip = 0.0;             // seconds of the file left out at its start (silence before the song's first sound)
};
/** How a new song starts: its tempo and time signature, and how many bars of count-in come before its sound. */
struct NewSong { double bpm = 120.0; int num = 4, den = 4; int countInBars = 2; };
/** Without NewSong the song takes the tempo the set has there, on its next bar line, with two bars of count-in. */
double addSong (ShowSet&, const juce::String& name, const std::vector<NewFile>&, double gapSeconds = 4.0, const NewSong* = nullptr);
/** Guesses each file's role from its name. unsure[i]: Hedron had nothing to go by (the user should look). When
    only one file has no telling name, it is the backing track, and that's sure enough. */
void guessRoles (std::vector<NewFile>&, std::vector<bool>& unsure);
/** New songs from files that start with silence: what to cut from every file (file seconds) so the song starts at its
    first sound and the files stay together: the least silence among them (silence[i] from leadingSilence; < 0:
    unknown, then nothing is cut). 0 when that's under kAutoSkipMin. */
double commonSkip (const std::vector<double>& silence);
constexpr double kAutoSkipMin = 0.25;
/** More audio files for a song that's there: each on the track of its role, where the song's sound starts. */
void addFilesToSong (ShowSet&, int song, const std::vector<NewFile>&);
/** One audio file onto a track, in a song (where the song's sound starts). False when the track isn't an audio track. */
bool addFileToTrack (ShowSet&, int track, int song, const NewFile&);
/** A new MIDI track (for a Helix, an amp, an effect board). Returns its index. */
int addMidiTrack (ShowSet&, const juce::String& name);

/** Where a song's sound starts: its first backing track, samples or other clip (else any clip) inside the region;
    -1 when the song has no audio. */
double songSoundStart (const ShowSet&, const SongInfo&);

/** A song's tempo: how it starts, and the changes inside it. */
struct SongTempo
{
    double bpm = 120.0;
    int num = 4, den = 4;
    struct Change
    {
        double qn = 0.0;           // quarter notes after the song's (region's) start
        double bpm = 120.0;
        int num = 0, den = 0;      // 0: the time signature stays
        bool linear = false;       // glides to the next change's tempo (from REAPER)
        int bar = 1; double beat = 1.0;   // where that is, counted in the song (read only: songTempo fills it in)
    };
    std::vector<Change> changes;   // in order
    bool linear = false;           // the start tempo glides to the first change's
    double countIn = -1.0;         // bars from the song's start to its sound, -1: the song has no audio (read only)
};
SongTempo songTempo (const ShowSet&, int song);
/** Sets how a song starts and its tempo changes. The song's sound, MIDI changes, markers and lights keep their
    places against each other (seconds); the bar lines move under them. The count-in keeps its length in beats, or
    becomes countInBars bars (< 0: as it is): the song's sound and everything after it, later songs included, moves
    by the difference, which is returned; so do a recorded click or count in the count-in and a spoken cue that opens
    the song (they lead up to its first beat). The songs after keep their own tempo and bar lines. */
double setSongTempo (ShowSet&, int song, const SongTempo&, int countInBars = -1);
/** A change's place in quarter notes after the song's start, from bar and beat counted in the song (as the user types them). */
double songQnAt (const ShowSet&, int song, int bar, double beat);

/** The tempo of a click track: the spacing of its clicks. mono at sampleRate; 0 when no steady click is found. */
double tempoFromClicks (const std::vector<float>& mono, double sampleRate);
/** A tempo from taps (their times in seconds, the newest last; taps more than 2.5 s apart start anew), 0 with fewer than two. */
double tempoFromTaps (const std::vector<double>& tapTimes);

/** A new, empty set: just Hedron's own track for the lights. */
ShowSet emptySet();

/** A file's path as the set stores it: relative when it's inside the set's folder. */
juce::String storedPath (const ShowSet&, const juce::File&);

//==============================================================================
// MIDI changes: what a MIDI track sends in a song (program and control changes, notes for the Helix units, amps
// and effect boards), as a list at bar and beat.

struct MidiChange
{
    enum class Kind { Program, Control, Note };
    Kind kind = Kind::Program;
    double time = 0.0;             // project seconds
    int number = 0;                // the program, the controller or the note
    int value = 0;                 // Control: its value; Note: its velocity
    double length = 0.25;          // Note: seconds
    int item = -1, index = -1;     // where it is in the track's midiItems (ccs or notes), -1 = new
};

/** The track's changes in the song, in time order. */
std::vector<MidiChange> midiChanges (const SetTrack&, const SongInfo&);

/** "Program 5", "Control 69 = 2", "Note C3 (60), velocity 100". */
juce::String midiChangeText (const MidiChange&);

/** A Line 6 Helix or HX on a MIDI track: its own words for what the changes do. Which model says how its presets are
    named: 01A, 01B... with four to a bank (Helix Floor, LT, Rack, HX Effects, HX Stomp XL) or three (HX Stomp).
    Unknown: a Helix by the track's name, but the device's name doesn't say which. */
enum class HelixModel { None, Unknown, Four, Three };
/** From the names: the device's first ("HX Stomp", "HELIX"), else the track's ("Midi In Helix Jan"). */
HelixModel helixModel (const juce::String& trackName, const juce::String& deviceName);

/** A device track's Timing box: how much early its changes go out (ms; below 0 late). The steps, with `current`
    among them if it is none of them; and how one reads ("On time", "67 ms early", "20 ms late"). */
std::vector<int> midiTimingSteps (int current);
juce::String midiTimingText (int earlyMs);

/** Steinberg's notices, word for word: the ASIO Usage Guidelines' attribution (section 15) and the licence agreement's
    copyright notice (section 3.1 k). Both go in the About box, the manual and the download page. */
inline constexpr const char* kAsioNotice = "ASIO is a registered trademark of Steinberg Media Technologies GmbH. "
                                           "ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.";

/** Where Hedron's source code is (the AGPL asks the app to say so). */
inline constexpr const char* kSourceUrl = "https://github.com/baendrmedia/hedron";

/** The About box: which build this is, and the notices the app has to show (the AGPL's copyright, no warranty and
    where the source is; Steinberg's ASIO notices). 0 is a build made on this computer. */
juce::String aboutText (int build);
/** What a new device track sends early (seconds, as SetTrack::playOffset): a Helix needs 67 ms to switch. */
constexpr double kHelixPlayOffset = -0.067;
/** The preset a program change picks, as the device shows it: program 0 is 01A; 5 is 02B with four to a bank, 02C
    with three. Empty when the model doesn't say, or the device has no such preset (an HX Stomp ends at 42C). */
juce::String helixPresetName (int program, HelixModel);
/** "02B" (or "2b") back to its program, -1 when it isn't a preset's name on that model. */
int helixPresetProgram (const juce::String& name, HelixModel);
/** Control 69 picks the snapshot: value 0 to 7 is snapshot 1 to 8. */
constexpr int kHelixSnapshotCC = 69;
/** Control 49 to 53 press footswitch 1 to 5 (on every Helix and HX): the footswitch for a controller, 0 if none;
    and back (-1 if none). */
int helixFootswitch (int controller);
int helixFootswitchCC (int footswitch);
/** Control 49 to 68 press something on a Helix (footswitches 1-11, the toe switch, the looper, tap tempo, the tuner):
    every message toggles or acts, whatever its value, so playback never sends one again after a jump. */
bool helixPressCC (int controller);
/** The change in the device's words with the plain form after it: "Preset 02B  (program 5)", "Snapshot 3
    (control 69 = 2)", "Footswitch 2  (control 50 = 127)"; anything else, and for HelixModel::None, as midiChangeText. */
juce::String midiChangeText (const MidiChange&, HelixModel);

/** Bar and beat (both from 1, the beat may have a fraction) in a song as a time, and back. */
double barBeatToTime (const TempoMap&, double songStart, int bar, double beat);
void timeToBarBeat (const TempoMap&, double songStart, double seconds, int& bar, double& beat);
/** "Bar 17, beat 1" */
juce::String barBeatText (const TempoMap&, double songStart, double seconds);

/** Adds a change to the track (in the item it falls in; a new item over the song's region if there is none). */
void addMidiChange (SetTrack&, const SongInfo&, const MidiChange&);
/** Takes a change (found by its item and index) out again. */
void removeMidiChange (SetTrack&, const MidiChange&);

/** The change as MIDI messages on a channel (1-16): a note gives its on and off. */
std::vector<juce::MidiMessage> midiChangeMessages (const MidiChange&, int channel);

/** Send now: the change to the track's device straight away, through `send` (the app's engine, which keeps to the
    devices a test run may use). What happened, in words: "Sent Preset 02B  (program 5) to HX Stomp.", or why not. */
juce::String sendMidiChangeNow (const SetTrack&, const MidiChange&, HelixModel,
                                const std::function<bool (const juce::String& device, const std::vector<juce::MidiMessage>&)>& send);

// The editor of one change (the Changes sheet, the timeline's lanes): What, a number box and a value box.
/** The What box: the plain kinds, and for a Helix its own words. */
enum MidiWhat { kWhatProgram = 1, kWhatControl = 2, kWhatNote = 3, kWhatPreset = 4, kWhatSnapshot = 5, kWhatFootswitch = 6 };
/** A change from the boxes (Preset: "02B" as the device shows it, or the program's number). Out of range numbers are
    brought into range. The time is left at 0. */
MidiChange midiChangeFromFields (int what, const juce::String& number, const juce::String& value, HelixModel);
/** What's wrong with the boxes ("No preset 45A on an HX Stomp: 01A to 42C."), empty when they're fine. */
juce::String midiFieldsProblem (int what, const juce::String& number, const juce::String& value, HelixModel);
/** And back: the What a change is in the device's words (a Helix's program change is a Preset), the number box's
    text ("02B") and the value box's. */
void midiChangeToFields (const MidiChange&, HelixModel, int& what, juce::String& number, juce::String& value);
/** The number box's caption: "Preset (01A) or program", "Snapshot (1 to 8)", "Controller"... */
juce::String midiNumberCaption (int what, HelixModel);
/** One line under the boxes: what the Helix words send and what the device will show (empty when nothing to add). */
juce::String midiChangeHint (int what, const MidiChange&, HelixModel);

// The timeline's MIDI lanes (the app): one per MIDI track, its changes as marks on the grid.
/** A change's mark: long ("Preset 02B", "Snapshot 3", "Footswitch 2", "Program 5", "Control 69 = 2", "Note C3") or
    short when it's crowded ("02B", "Snap 3", "FS 2", "PC 5", "CC 69=2", "C3"). */
juce::String midiChangeLabel (const MidiChange&, HelixModel, bool shortForm);
/** A MIDI track's name on its lane, without the MIDI words REAPER sets put in front: "Midi In Helix Jan" -> "Helix Jan". */
juce::String midiLaneName (const juce::String& trackName);
/** Every change on the track in time order, those outside the songs too (item and index filled in). */
std::vector<MidiChange> allMidiChanges (const SetTrack&);
/** Finds a change again by what it is and when it is (kind, number, value, time): fills in its item and index. */
bool findMidiChange (const SetTrack&, MidiChange&);
/** Edits on the track at index `track`, as the timeline makes them. Each says why it didn't (empty: done): a change
    goes inside a song (its MIDI item is the song's), and a moved change stays in the song it's in. */
juce::String addMidiChangeAt (ShowSet&, int track, const MidiChange&);
juce::String replaceMidiChange (ShowSet&, int track, const MidiChange& old, const MidiChange& now);
juce::String removeMidiChanges (ShowSet&, int track, const std::vector<MidiChange>&);
/** Moves the changes dt seconds; `moved` gets them where they are now (in the same order). */
juce::String moveMidiChanges (ShowSet&, int track, const std::vector<MidiChange>&, double dt, std::vector<MidiChange>* moved = nullptr);

// The timeline's Count-ins lane (the app): extra count-ins inside songs (ShowSet::countIns).
/** Does the set count in with the voice anywhere (then it needs the number files, one to eight)? */
bool spokenCountIns (const ShowSet&);
/** Does the Show lanes' sound need voice files (a spoken count-in, a word on the Say lane), cues on or not? */
bool showNeedsVoices (const ShowSet&);
/** A bar's beats where t is (the signature there): how long a new count-in is. */
int beatsInBarAt (const TempoMap&, double t);
/** "4 beeps" / "1 2 3 4" (a long spoken one: "1 2 3 4 5 6 7 8"). */
juce::String countInLabel (const CountIn&);
/** Edits, each one inside a song (a moved one stays in its song); why not, empty when done. Count-ins are found by
    their time. Beats are kept from 1 to 16, spoken ones to 8 (the voice counts to eight). */
juce::String addCountIn (ShowSet&, const CountIn&);
juce::String replaceCountIn (ShowSet&, const CountIn& old, const CountIn& now);
juce::String removeCountIns (ShowSet&, const std::vector<CountIn>&);
juce::String moveCountIns (ShowSet&, const std::vector<CountIn>&, double dt, std::vector<CountIn>* moved = nullptr);

// The timeline's audio lanes (the app): the songs' clips, moved on the grid and started at their first sound.
/** A clip found again: its track, where it starts and its file (as the set stores it). */
struct ClipKey
{
    int track = -1;
    double position = 0.0;
    juce::String file;
    bool operator== (const ClipKey& o) const { return track == o.track && std::abs (position - o.position) < 1.0e-6 && file == o.file; }
};
AudioClip* findClip (ShowSet&, const ClipKey&);
const AudioClip* findClip (const ShowSet&, const ClipKey&);
ClipKey keyOf (int track, const AudioClip&);
/** Moves clips dt seconds as they are (what's in them stays: offsets kept). None goes before 0: the move stops there
    for all of them. moved: their keys now, in the same order. */
juce::String moveClips (ShowSet&, const std::vector<ClipKey>&, double dt, std::vector<ClipKey>* moved = nullptr);
/** Leaves out `seconds` (timeline seconds) at a clip's start: the file starts that much later in it (its rate taken
    into account), the clip is that much shorter, and it stays where it is. */
void cutClipStart (AudioClip&, double seconds);
/** The silence before a clip's first sound, in timeline seconds (firstSound: file seconds; the room before the sound
    is kept). 0 when it starts with its sound or that isn't known (< 0). */
double clipSilence (const AudioClip&, double firstSound);
/** Start at the first sound: firstSound[i] for each clip (file seconds, < 0: not known). together: every clip by the
    same amount, the least silence among them, so stems stay in sync; else each by its own. The clips stay where they
    are, so the music starts where they start (and the song's count-in leads up to that). cut: the most cut. */
juce::String startAtFirstSound (ShowSet&, const std::vector<ClipKey>&, const std::vector<double>& firstSound, bool together, double* cut = nullptr);
/** Every audio clip that starts in the song (index into songsOf), all tracks. */
std::vector<ClipKey> songClips (const ShowSet&, int song);
/** The song every one of these clips starts in, -1 if they're in more than one (or none). */
int songOfClips (const ShowSet&, const std::vector<ClipKey>&);

/** A song whose audio plays a hair slower or faster than it was recorded: clips at 99 % to 101 % of their speed (not
    exactly 100 %). In REAPER that's nearly always by accident (items that follow the beats when a tempo marker is
    changed get a new speed), and they drift from the click: by `drift` seconds at their end, the most of them. */
struct OffSpeed
{
    int song = -1;                             // index into songsOf
    std::vector<ClipKey> clips;                // every such clip of the song
    double slowest = 1.0, fastest = 1.0;       // their rates
    double drift = 0.0;
};
/** The songs whose off-speed clips drift 20 ms or more from the click by their end. */
std::vector<OffSpeed> offSpeedSongs (const ShowSet&);
/** The same for one song (drift 0, no clips: none). */
OffSpeed offSpeed (const ShowSet&, int song);
/** "99.92 %", "99.92 to 99.96 %" */
juce::String offSpeedText (const OffSpeed&);
/** Plays the clips at their own speed (rate 1): the same stretch of their file, from where they start. How many changed. */
int normalSpeed (ShowSet&, const std::vector<ClipKey>&);

// The timeline's Say lane (the app): a word said at a moment of a song (ShowSet::spokenWords), found by its time.
juce::String addSpokenWord (ShowSet&, const SpokenWord&);
juce::String replaceSpokenWord (ShowSet&, const SpokenWord& old, const SpokenWord& now);
juce::String removeSpokenWords (ShowSet&, const std::vector<SpokenWord>&);
juce::String moveSpokenWords (ShowSet&, const std::vector<SpokenWord>&, double dt, std::vector<SpokenWord>* moved = nullptr);

/** The set saved somewhere else: its file is the new one, and every path still finds its file (relative inside the
    new folder, whole otherwise). */
void moveSetTo (ShowSet&, const juce::File& newFile);

//==============================================================================
// Missing files

struct MissingFile { juce::String path; int track = -1, clip = -1, pad = -1; };
std::vector<MissingFile> missingFiles (const ShowSet&, const std::function<bool (const juce::File&)>& exists);

/** Points missing clips and pads at files of the same name found in a folder (lower-case file name -> file).
    Returns how many were found. */
int relink (ShowSet&, const std::map<juce::String, juce::File>& found, const std::function<bool (const juce::File&)>& exists);

//==============================================================================
// Spoken cues: which words the voice folder needs

struct CueWord { juce::String text, stem; };   // what's said, the file's name without extension
juce::String cueStem (const juce::String& text);
std::vector<CueWord> cueWords (const ShowSet&);

/** One of the computer's voices, as the system lists it. */
struct SystemVoice
{
    juce::String name;                         // what the system calls it ("Ava (Premium)", "Microsoft David Desktop")
    juce::String language;                     // "en_US", "en-GB" (as the system writes it)
    int quality = 0;                           // 0 the basic one, 1 Enhanced, 2 Premium (or a Windows Natural voice)
    bool novelty = false;                      // a joke voice (Bells, Zarvox) or an old robotic one (Rocko, Eddy)
    juce::String engine;                       // Windows: "SAPI" or "OneCore"; the Mac: empty
    bool english() const { return language.startsWithIgnoreCase ("en"); }
};
/** The Mac's `say -v ?` list ("Ava (Premium)      en_US    # Hello! My name is Ava."). */
std::vector<SystemVoice> parseSayVoices (const juce::String& list);
/** Windows: one voice a line, "engine|name|language" (the voice list's PowerShell writes it so). */
std::vector<SystemVoice> parseWindowsVoices (const juce::String& list);
/** The voice Hedron speaks with when none is picked ("Best voice"): an English one, Premium before Enhanced before the
    rest, never a joke voice. Empty when there is no English voice (then the system's default speaks). */
juce::String bestVoice (const std::vector<SystemVoice>&);
/** The voices in the order the menu lists them: the English ones, best first, then every other language, then the
    joke voices. */
std::vector<SystemVoice> voicesForMenu (const std::vector<SystemVoice>&);

//==============================================================================
// MIDI device names

/** A device's name without what the system adds to it: Windows' "2- " in front when it's on another USB port, a
    " (2)", " [2]" or " #2" behind. "2- HELIX" and "HELIX (2)" are both "HELIX". Model numbers stay ("X32", "MTD 512"). */
juce::String midiNameCore (const juce::String& name);

/** Which of the connected devices a saved name means: the same name if it's there; else the one device whose name
    is the same apart from what the system adds. -1 when there is none, or more than one could be meant (two
    units of the same kind: the user has to say which). */
int matchMidiDevice (const juce::StringArray& connected, const juce::String& saved);

/** The connected devices' names as Hedron shows and saves them. Two devices with exactly the same name (two HX
    Stomps on a Mac) can only be told apart by the order the computer lists them in: the second is "HX Stomp #2",
    the third "HX Stomp #3". Same length and order as `names`. */
juce::StringArray uniqueDeviceNames (const juce::StringArray& names);
/** Is the device at `index` (of uniqueDeviceNames' result) one of several with the same name? */
bool hasNameTwin (const juce::StringArray& uniqueNames, int index);

/** Devices that couldn't be opened (a MIDI input another program holds): not tried again at every look, only
    when the list of devices changed, or after `patience` looks. */
class OpenBackoff
{
public:
    explicit OpenBackoff (int looksToWait = 15) : patience (looksToWait) {}
    /** Once per look at the devices, before asking mayTry. */
    void look (bool devicesChanged) { if (devicesChanged || ++looks >= patience) { failed.clear(); looks = 0; } }
    bool mayTry (const juce::String& id) const { return ! failed.contains (id); }
    void couldNotOpen (const juce::String& id) { failed.addIfNotAlreadyThere (id); }
private:
    juce::StringArray failed;
    int looks = 0, patience;
};

/** The first input that is named like a pad controller or sampler ("SPD-SX", "nanoPAD2", "MPD218", "Launchpad"),
    empty when none is: what the sample pads listen to until the user says. */
juce::String guessPadInput (const juce::StringArray& inputs);

//==============================================================================
// Gig check

struct GigInput
{
    bool deviceOpen = false;
    juce::String deviceName, deviceError;
    juce::String wantedDevice;                 // the interface the user chose; another one may be standing in for it
    int numOutputs = 0;
    double sampleRate = 0.0;
    int bufferSize = 0;
    double cpu = 0.0;                          // 0..1
    int dropouts = 0;
    juce::StringArray midiOutputs;             // the MIDI devices connected now
    int lightsMode = 0;                        // OutputMode: 0 off, 1 MIDI out of plugin, 2 MIDI device, 3 Open DMX, 4 Art-Net, 5 sACN, 6 DMX USB Pro
    juce::String lightsDevice;                 // the show's device (modes 2, 3)
    juce::String lightsAppDevice;              // the app's lights device (mode 1)
    bool lightsHealthy = false;
    juce::String lightsStatus;                 // what the output says (Art-Net / sACN: "Art-Net to every node, universe 0")
    std::vector<double> fileRates;             // sample rates of the set's audio files (each once, the most used first)
    int voicesMissing = 0;                     // spoken cue files not made yet
    bool loading = false;                      // the player is still reading the songs' first seconds into memory
    bool placeChosen = true;                   // the user said where they are (else the Laptop layout is in use)
    juce::String placeInterface;               // the interface the place in use remembers (empty: none yet)
    juce::StringArray midiInputs;              // the MIDI inputs connected now
    juce::StringArray padInputs;               // the inputs the sample pads listen to (as chosen, or the guess)
    int rigs = 1;                              // the light rigs the set has
    juce::String rigName;                      // the one in use
    juce::String placeRigMissing;              // the rig the place names that the set doesn't have ("": none)
    juce::StringArray looksForOtherRigs;       // My looks kept as made on another rig ("My A3 Heads star"), and
    juce::StringArray looksDarkHere;           // ... those of them that stay dark here
    bool rigChanged = false;                   // the rig in use isn't as it was when the set was opened (Patch: Changes)
    juce::StringArray headsNotSetUp;           // moving heads of the rig in use the set-up never went through (Calibrate > Heads)
    ShowHealth health;                         // the light show's health, song by song (showHealth)
    std::function<bool (const juce::File&)> exists;
};

struct GigItem
{
    enum class Level { Ok, Advice, Problem };
    Level level = Level::Ok;
    juce::String text;                         // what's wrong (or fine), in plain words
    juce::String fix;                          // what to do about it
    /** What the button on this line does, right there: picks a MIDI track's device, the lights' device, the pads'
        input, the place; opens Setup, the place's editor, or the search for missing files. */
    enum class Pick { None, TrackDevice, LightsDevice, PadInput, Place, EditPlace, Setup, FindFiles };
    Pick pick = Pick::None;
    int track = -1;                            // TrackDevice: which track
    juce::String group;                        // the song a light show line is about (shown as a heading over its lines)
};

std::vector<GigItem> gigCheck (const ShowSet&, const OutputLayout&, const OutputNames&, const GigInput&);
/** The button's text for a line ("" for Pick::None). */
juce::String gigPickText (GigItem::Pick);
/** The lines as the Gig check shows them: the problems first, then what's worth knowing, then what's fine. */
std::vector<GigItem> gigSorted (std::vector<GigItem>);
bool gigAllGood (const std::vector<GigItem>&);
int gigProblems (const std::vector<GigItem>&);
/** The problems as one text, to tell whether they changed since the user last said "play anyway". */
juce::String gigFingerprint (const std::vector<GigItem>&);

//==============================================================================
// Safety limiter

/** Keeps one output under a ceiling (about -1 dBFS), so a loud sum (song and samples on one mono output to the PA)
    can't clip the interface. It looks 1.5 ms ahead: the gain is already down when a peak comes out, and comes back
    over about 100 ms. Quiet sound passes unchanged, only later by delaySamples() (also when switched off, so the
    timing never jumps). No memory, no locks: made for the audio callback. */
class SafetyLimiter
{
public:
    static constexpr float ceiling = 0.891f;       // -1 dBFS

    void prepare (double sampleRate);
    /** In place. on = false: the delay only. */
    void process (float* data, int numSamples, bool on);
    int delaySamples() const { return length; }
    /** The lowest gain since the last call (1 = it didn't have to work). */
    float takeLowest() { const float l = lowest; lowest = 1.0f; return l; }

private:
    static constexpr int kMax = 512;
    std::array<float, kMax> held {}, need {};      // the samples on their way out, the gain each one needs
    int length = 72, at = 0, hold = 0;
    float gain = 1.0f, target = 1.0f, slope = 0.0f, release = 0.0002f, lowest = 1.0f;
};

//==============================================================================
// MIDI timing

/** The audio callback's start time, smoothed: callbacks come a little early or late, the audio doesn't. Follows the
    measured time slowly and starts again after a gap (a dropout, a device change). */
struct BlockClock
{
    double next (double measuredMs, double blockMs);
    void reset() { started = false; }
    double time = 0.0;
    bool started = false;
};

/** When a MIDI event in a block has to leave so it's heard with the block's audio (milliseconds on the same clock
    as blockStartMs). */
inline double midiSendTime (double blockStartMs, int sampleOffset, double sampleRate, double outputLatencyMs)
{
    return blockStartMs + outputLatencyMs + 1000.0 * (double) sampleOffset / (sampleRate > 0.0 ? sampleRate : 44100.0);
}

} // namespace sl::app
