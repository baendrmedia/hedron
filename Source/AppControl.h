#pragma once

#include "AppLogic.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace sl::app
{

//==============================================================================
// The foot switch (or any MIDI controller) that runs the show in the app

/** What a pedal or a pad of a controller can do. */
enum class Control
{
    PlayStop, Play, Stop, NextSong, PrevSong, NextPart, PrevPart, HelixAgain, Panic, Record,
    Pad1, Pad2, Pad3, Pad4, Pad5, Pad6, Pad7, Pad8,
    count
};
constexpr int kControls = (int) Control::count;
/** "Play / stop", "Next song", "Sample pad 3"... */
juce::String controlName (Control);
/** One line for the settings: what it does when pressed. */
juce::String controlHint (Control);

/** What has to arrive for a command: a control change going to 64 or more, a note, or a program change. */
struct ControlTrigger
{
    enum class Kind { None, CC, Note, Program };
    Kind kind = Kind::None;
    int number = 0;
    int channel = 0;                           // 0: any channel, else 1-16
    /** A latching pedal: it sends 127 on one press and 0 on the next, so every message of its control change is a
        press (also one that sends the same value on every press, as a Helix command with a set value does). Off: a pedal that is on while it's held (127 down, 0 up): only going up to 64 or more is a press.
        Says nothing for notes and program changes. (Not part of ==: it's the same pedal either way.) */
    bool everyPress = false;

    bool operator== (const ControlTrigger& o) const { return kind == o.kind && (kind == Kind::None || (number == o.number && channel == o.channel)); }
    bool operator!= (const ControlTrigger& o) const { return ! (*this == o); }
    /** "CC 24", "Note 60 (C3)", "Program 5", "-". */
    juce::String text() const;
    /** What this message is as a trigger (a CC of 64 or more, a note-on, a program change); None for anything else. */
    static ControlTrigger from (const juce::MidiMessage&);
    /** The pedal (or pad) this message comes from, whatever its value: a control change up or down, a note on or
        off, a program change. down: it went on (a control change of 64 or more, a note-on, a program change). */
    static ControlTrigger of (const juce::MidiMessage&, bool& down);
};

/** What Learn makes of what a pedal sent since Learn was pressed, in the order it arrived (LearnStep::down: see
    ControlTrigger::of). A control change that starts by going off is a latching pedal (it was on); one that goes on
    and off again within `heldMs` is on while held; one that goes on and stays on is a latching pedal. Notes and
    program changes are taken at once. */
struct LearnStep { ControlTrigger what; bool down = true; double ms = 0.0; };
struct Learned { bool done = false; ControlTrigger trigger; };
Learned learnPedal (const std::vector<LearnStep>&, double nowMs, double heldMs = 800.0);

/** Which input the foot switch is, and what each command listens for. Kept in the app's settings (it belongs to
    the pedal, not to the set). */
struct ControlMap
{
    juce::String input;                        // the MIDI input's name; empty: no foot switch
    std::array<ControlTrigger, kControls> triggers;

    /** The control changes Hedron's plugin listens to in REAPER: 24 play / stop, 25 / 26 next / previous song,
        27 stop + blackout, 20 / 21 next / previous part. */
    static ControlMap defaults();
    juce::var toVar() const;
    static ControlMap fromVar (const juce::var&);
    /** Gives the command this trigger and takes it away from any other command that had it. */
    void learn (Control, const ControlTrigger&);
    /** Is this message one of a command's pedals, whatever its value (a press, a release, a value in between)?
        Such a message is the foot switch's own and goes nowhere else. */
    bool uses (const juce::MidiMessage&) const;
};

/** Reads the foot switch's messages: a press when a control change goes from under 64 to 64 or more (a pedal that
    sends 127 and 0), on a note-on and on a program change; a release when the control change goes back or the note
    ends (a hold pad stops). A latching pedal (ControlTrigger::everyPress): a press on every message of its control
    change (crossing 64 or not: a switch that always sends the same value), and never a release. One per input. */
class ControlReader
{
public:
    struct Hit { Control control = Control::count; bool down = true; };
    /** The commands this message means (none, or one). */
    bool read (const ControlMap&, const juce::MidiMessage&, Hit&);

    /** A switch that bounces (or a controller that sends a press twice) mustn't play and stop at once, or skip a
        song: true when this press of a command comes within bounceMs of the last press of the same command that
        counted. The sample pads aren't held back (they may be hit fast). nowMs: any millisecond clock. */
    bool bounced (Control, double nowMs);
    static constexpr double bounceMs = 120.0;

private:
    std::array<juce::uint8, 16 * 128> last {};
    std::array<double, kControls> pressedMs {};    // per command: when its last press counted (0: never)
};

/** A Helix answers a snapshot or preset change by sending the values of its footswitch commands again (a command whose
    value the snapshots keep): the same control change a press of that footswitch sends. What does that: a program change,
    control 69 (the snapshot) or a control that presses something on a Helix (49 to 68). */
bool changesDevice (const juce::MidiMessage&);
/** How long after such a change a foot switch's control change is taken as the Helix's echo and left alone (from a
    moment before it: the answer to a change sent can come before the time it was due). */
constexpr double kEchoMs = 500.0;
inline bool echoTime (double nowMs, double changeMs) { return nowMs >= changeMs - 50.0 && nowMs <= changeMs + kEchoMs; }

//==============================================================================
// The MIDI monitor (Setup, the foot switch's sheet, Help menu): what came in on every input, newest first, and what
// Hedron did with each message. For "what does my Helix really send?" at rehearsal.

/** One message that came in, as the monitor keeps it. */
struct MidiSeen
{
    /** What Hedron did with it. */
    enum class Did : juce::uint8
    {
        Nothing,       // nothing that has to do with the foot switch, the pads or the drums
        Command,       // a foot switch command (`control`), a sample pad's included
        Release,       // a pedal (or a hold pad's note) let go
        Repeat,        // a pedal's control change on the same side of 64 again: not a press
        Pad,           // a note that fired a sample pad (`pad`)
        Drum,          // a drum played live
        Learn,         // taken by Learn
        Echo,          // a foot switch control change right after a snapshot or preset change: the Helix's echo
        Bounce,        // the same press again within a moment (a switch that bounces)
        OtherInput,    // a foot switch command's message from another input
        NoInput        // a foot switch command's message, but no input is chosen for the foot switch
    };
    juce::uint8 data[3] {};
    int size = 0;                  // of the whole message (a SysEx is longer than the 3 bytes kept)
    double ms = 0.0;               // juce::Time::getMillisecondCounterHiRes when it came
    juce::int64 when = 0;          // the clock on the wall (juce::Time::currentTimeMillis), for the lines
    juce::String from;             // the input, as Hedron shows it
    Did did = Did::Nothing;
    Control control = Control::count;
    int pad = -1;                  // Did::Pad: the sample pad (0-based)

    static MidiSeen of (const juce::MidiMessage&, double ms, juce::int64 when);
    juce::MidiMessage message() const;
    /** "CC 23 = 64", "CC 69 = 2 (Helix snapshot 3)", "Note 36 (C1) on, velocity 100", "Program 5". */
    juce::String what() const;
    /** "ch 1" (empty for a message without a channel). */
    juce::String channel() const;
    /** "Play / stop" for a command; empty when it did nothing (the window draws an arrow before a command). */
    juce::String done() const;
    /** Did Hedron do something with it (a command, a pad, a drum)? Else done() says why not, or nothing. */
    bool acted() const { return did == Did::Command || did == Did::Pad || did == Did::Drum; }
    /** "18:30:05.12" */
    juce::String time() const;
    /** The whole line, for a report: "18:30:05.12  CC 23 = 64 · ch 1 · HX Stomp  → Play / stop". */
    juce::String line() const;
};

/** The last messages that came in. Written on the MIDI inputs' threads, read by the window's timer: a short lock
    (a copy of one message), never a wait for the window. */
class MidiMonitor
{
public:
    static constexpr int kKept = 64;
    void add (const MidiSeen&);
    /** The latest, newest first (at most `most`). */
    std::vector<MidiSeen> latest (int most = kKept) const;
    void clear();
    /** Changes whenever what is kept changes (a message came in, or the list was cleared). */
    juce::uint64 count() const;

private:
    mutable juce::SpinLock lock;
    std::array<MidiSeen, kKept> ring;
    int next = 0, held = 0;
    juce::uint64 added = 0;
};

/** After Learn: does this pedal's control change also arrive with the device's snapshot or preset changes (a Helix
    sending its footswitch commands' values again)? True when, in what the monitor kept (newest first), the trigger's
    control change came from `input` (any input when empty) around a program change or a control 69 from it (within
    echoTime), or Hedron left it alone as the Helix's echo. */
bool echoesWithChanges (const std::vector<MidiSeen>& newestFirst, const ControlTrigger&, const juce::String& input);

//==============================================================================
// What Stage mode shows about where the set is

struct StageView
{
    int song = -1, songs = 0;                  // the song the set is in (by its place in the set), how many there are
    juce::String songName;
    double songTime = 0.0;                     // seconds since the song itself started (under 0: its count-in)
    double songLeft = 0.0;                     // until the song's own sound ends
    double songLength = 0.0;                   // from where it starts to where its sound ends
    bool soundOver = false;                    // the song's own sound has ended: the pause after it
    double setLeft = 0.0;                      // until the set's last sound ends
    bool notTonight = false;                   // the song the set is in is left out tonight
    int next = -1;                             // the song played after it (songs left out tonight are passed over), -1: this is the last
    juce::String nextName;
    bool nextWaits = true;                     // the set stops at the next song's start and waits for PLAY
    double nextIn = 0.0;                       // seconds until this song is over and the next one comes (the start
                                               // of the song after it in the set, played tonight or not)
    std::vector<double> partStarts;            // where the song's part changes are, as a share of the song (0..1)
    double progress = 0.0;                     // 0..1 through the song (count-in to the end of its sound)
    double barFrom = 0.0, barTo = 0.0;         // where progress 0 and 1 are in the set (seconds): a place on the bar to go to
};

/** Where a song's own sound ends: the end of the last sound that starts in it on the tracks that aren't click or
    cues (all tracks when there are no others); the song's end when it has none. Never before the song's start. */
double songSoundEnd (const ShowSet&, const std::vector<SongInfo>&, int song);

/** The song the set is at, for the transport: as songAt, but a song begins where its spoken cue opens it
    (ShowSet::songEntry), which can be a second or two before its region. Waiting there for PLAY, or playing the
    announcement, the set is at that song: SONG >> goes to the one after it, STOP stays with it. */
int songAtPlace (const ShowSet&, const std::vector<SongInfo>&, double position);

/** songStarts: where each song itself starts after its count-in (AppPlayer::songStarts); may be empty.
    firstPartNote / firstPadNote: the Hedron track's notes from firstPartNote up to firstPadNote are part changes. */
StageView stageView (const ShowSet&, const std::vector<double>& songStarts, double position, int firstPartNote, int firstPadNote);

/** Where STOP leaves the set: at the start of the song it is in; in the pause after a song's sound, at the start of
    the next song that is played tonight; before the first song, where it is. */
double stopTarget (const ShowSet&, double position);

/** "1:12", "-0:03" (a count-in), "1:02:10". */
juce::String clockText (double seconds);

} // namespace sl::app
