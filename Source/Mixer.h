#pragma once

#include "AppSet.h"

#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_osc/juce_osc.h>

#include <map>
#include <optional>

/** The app's mixer: a Behringer X32 (any size, and the Midas M32) or an X-Air desk (X18, XR18, XR16, XR12, Midas
    MR18), reached over the network with OSC (UDP), for the Mixer tab and Stage mode's MIXES: the in-ear mixes (the
    channels' sends to a bus) and the main mix (the channels' faders).

    What it relies on (Behringer's X-Air OSC document and Patrick-Gilles Maillot's unofficial X32 OSC document, and his
    X32 emulator's tables in github.com/pmaillot/X32-Behringer): the X32 listens on UDP 10023, an X-Air on 10024. A
    message with an address and no value is a question, answered with the same address and the value; with a value
    it sets it. "/xinfo" is answered with four strings: the desk's IP, its name, its model, its firmware. "/xremote"
    makes the desk send every change (from its own faders, an app, anyone) to whoever asked, for 10 seconds.
    Levels are floats 0..1 on a curve of four straight pieces (-inf / -90 .. -60 .. -30 .. -10 .. +10 dB at 0, 1/16,
    1/4, 1/2, 1); faders have 1024 steps, sends 161. Mutes are ".../mix/on" (1: on, playing; 0: muted). The X32 has an
    on/off per send (".../mix/NN/on"); an X-Air doesn't, so muting a send there sets it to -inf and Hedron remembers
    the level to bring it back.

    Nothing of this is in the set: a change goes to the desk at once and stays there. */
namespace sl::app
{

//==============================================================================
// The desks

enum class DeskKind { X32, XAir };

/** XAir for an X18, XR18, XR16, XR12 or MR18 (by the model the desk says), X32 for anything else (X32, X32C, X32RACK,
    X32P, M32...). */
DeskKind deskKindOf (const juce::String& model);
/** 10023 (X32) or 10024 (X-Air). */
int deskPort (DeskKind);
/** "X32" or "XR18" (for a desk that hasn't said its model). */
juce::String deskKindName (DeskKind);

int deskInputs (DeskKind);          // 32 / 16
int deskAuxes (DeskKind);           // 8 aux inputs / 1 aux return (the stereo USB / line return)
int deskFxReturns (DeskKind);       // 8 / 4
int deskBuses (DeskKind);           // 16 / 6
/** Every strip Hedron shows: the inputs, then the aux inputs, then the FX returns (0-based, in that order). */
int deskStrips (DeskKind);

/** A strip's own place on the desk: "/ch/08", "/auxin/01", "/fxrtn/03"; an X-Air's "/ch/08", "/rtn/aux", "/rtn/3". */
juce::String stripPath (DeskKind, int strip);
/** "/bus/03" on the X32, "/bus/3" on an X-Air (bus 1-based). */
juce::String busPath (DeskKind, int bus);
/** "/main/st" (X32) or "/lr" (X-Air). */
juce::String mainPath (DeskKind);
/** A strip's send to a bus: "<strip>/mix/03/level" on both (bus 1-based). */
juce::String sendLevelPath (DeskKind, int strip, int bus);
/** The X32's on/off of a send ("<strip>/mix/03/on"); "" on an X-Air, which has none. */
juce::String sendOnPath (DeskKind, int strip, int bus);
/** What the desk shows for a strip without a name: "Ch 8", "Aux 1", "FX 3" ("Aux" for an X-Air's one aux return). */
juce::String defaultStripName (DeskKind, int strip);
/** Everything Hedron reads from a desk when it connects, in the order it asks: names and colours, the buses, the
    main mix, the faders and mutes, then the sends bus by bus. */
juce::StringArray deskReadList (DeskKind);
/** The X32's sixteen colours (also the X-Air's): 0 off, 1 red, 2 green, 3 yellow, 4 blue, 5 magenta, 6 cyan, 7 white,
    8-15 the same inverted (shown as the same colour here). */
juce::Colour deskColour (int index);

//==============================================================================
// The fader law

namespace deskLaw
{
    constexpr int faderSteps = 1023;   // a fader's values are n / 1023
    constexpr int sendSteps = 160;     // a send's n / 160
    constexpr float zeroDb = 0.75f;    // 0 dB
    /** The desk's float (0..1) in dB: -inf at 0, then -90..-60 (to 0.0625), -60..-30 (to 0.25), -30..-10 (to 0.5),
        -10..+10 (to 1). */
    float toDb (float level);
    /** dB (-inf, or -90..+10) as the desk's float. */
    float fromDb (float db);
    /** The nearest value the desk has (n / steps). */
    float quantize (float level, int steps);
    /** "-inf", "+2.0", "0.0", "-12.5" (one decimal, as the desk shows it). */
    juce::String dbText (float level);
    /** -/+: whole dB up or down; under -60 dB it is -inf, and + from -inf comes back at -30 dB. */
    float step (float level, int deltaDb, int steps);
}

//==============================================================================
// The mixes

/** Whose in-ear mix a bus is, from its name: "IEM Rene" -> "Rene", "Mon Drums" -> "Drums", "Jan IEM" -> "Jan";
    "" when the name is only such a word or empty ("Bus 5" -> ""). */
juce::String busOwner (const juce::String& busName);

/** Stage mode's rows for a mix: the strips named like the mix's owner first ("Gtr Rene", "Vox Rene" for "Rene"), then
    the click and the cues (names with click, cue or guide), then the rest in the desk's order; strips without a name
    of their own (names[i] empty) last. Returns strip indices. */
std::vector<int> stageOrder (const juce::String& owner, const juce::StringArray& names);

//==============================================================================
/** What Hedron knows of the desk, by OSC address, and what it sends to it: no network, no thread (tested on its own).

    Throttling: a control (an address) goes out at most 30 times a second; while it is dragged faster, the latest
    value waits and goes out when its turn comes, so the last one always arrives. Echo: a value that came from the
    desk is only taken in, never sent back. While Hedron is moving a control (and a moment after) the desk's answers
    for it are not taken in: those are its own values coming back, or older ones that would make the fader jump. */
class MixerCore
{
public:
    static constexpr double sendGapMs = 1000.0 / 30.0;
    static constexpr double holdMs = 400.0;

    /** A value from the desk (an answer or a change). True when it changed what Hedron shows. */
    bool fromDesk (const juce::String& path, const juce::var& value, double nowMs);
    /** Hedron changes a value: kept, and queued for the desk. */
    void set (const juce::String& path, const juce::var& value, double nowMs);
    /** What is to go out now (each control at most once per sendGapMs). */
    std::vector<std::pair<juce::String, juce::var>> takeDue (double nowMs);
    bool waiting() const;

    bool has (const juce::String& path) const { return values.count (path) > 0; }
    juce::var get (const juce::String& path) const;
    float level (const juce::String& path, float otherwise = 0.0f) const;
    bool isOn (const juce::String& path) const;   // ".../on": 1 (unknown: on)
    juce::String text (const juce::String& path) const;
    size_t size() const { return values.size(); }
    void clear() { values.clear(); outs.clear(); }

    static bool same (const juce::var& a, const juce::var& b);

private:
    std::map<juce::String, juce::var> values;
    struct Out { juce::var value; double lastSent = -1.0e12, setAt = -1.0e12; bool waiting = false; };
    std::map<juce::String, Out> outs;
};

//==============================================================================
/** One OSC message read from a UDP packet (address and int, float and string values; a bundle is not read). */
std::optional<juce::OSCMessage> decodeOscMessage (const void* data, int size);

class FakeDesk;

/** The link to the desk of the place in use. Message thread; the network is read on juce's OSC receiver thread and
    handed to the message thread. Nothing goes out until a desk is picked (use) or Find is pressed (which only asks
    "/xinfo"); on connecting only questions and "/xremote" go out. A test run (HEDRON_APP_SCRIPT, the snapshots)
    never looks on the network and only talks to 127.0.0.1, where the made-up desk is. Listeners hear about every
    change (asynchronously). */
class MixerLink : public juce::ChangeBroadcaster,
                  private juce::Timer,
                  private juce::OSCReceiver::Listener<juce::OSCReceiver::MessageLoopCallback>
{
public:
    MixerLink();
    ~MixerLink() override;

    enum class State { None, Looking, Connected, Lost };

    /** Asks the network who's there ("/xinfo" to everyone, on both ports; in a test run only the made-up desk). */
    void find();
    /** Asks one address ("192.168.1.20", or "127.0.0.1:50123" with its own port). Only an IPv4 address in numbers. */
    void ask (const juce::String& address);
    static bool isAddress (const juce::String&);
    /** The desks that answered (newest answer last). */
    const std::vector<PlaceMixer>& found() const { return foundDesks; }
    bool finding() const;

    /** The desk to talk to (none: !isSet()). The same desk again changes nothing. */
    void use (const PlaceMixer&);
    const PlaceMixer& desk() const { return target; }
    State state() const { return linkState; }
    /** "connected", "looking", "lost", "none" (for the scripts). */
    juce::String stateText() const;
    DeskKind kind() const { return deskKind; }
    /** How much of what Hedron reads on connecting has come (0..1). */
    float readDone() const;
    /** "192.168.1.20" (or "127.0.0.1:50123"). */
    static juce::String addressOf (const PlaceMixer&);

    // The desk's mixes: mix 0 is MAIN (the faders, the main stereo), 1.. the buses.
    int numStrips() const { return deskStrips (deskKind); }
    int numBuses() const { return deskBuses (deskKind); }
    juce::String stripName (int strip) const;          // the desk's name, or "Ch 8"
    bool stripNamed (int strip) const;
    int stripColour (int strip) const;                 // 0-15 (deskColour)
    juce::String busName (int bus) const;              // the desk's name, or "Bus 3"
    juce::String mixName (int mix) const;              // "MAIN", or the bus's
    float level (int mix, int strip) const;            // the desk's float
    bool muted (int mix, int strip) const;
    float mixVolume (int mix) const;                   // MAIN: the main stereo fader; a bus: its master
    bool mixMuted (int mix) const;
    static int stepsOf (int mix) { return mix == 0 ? deskLaw::faderSteps : deskLaw::sendSteps; }
    void setLevel (int mix, int strip, float level);
    void setMuted (int mix, int strip, bool muted);
    void setMixVolume (int mix, float level);
    void setMixMuted (int mix, bool muted);
    /** The paths behind a strip's level and mute in a mix (the scripts). */
    juce::String levelPath (int mix, int strip) const;
    juce::var value (const juce::String& path) const { return core.get (path); }
    /** Value changes sent to the desk so far (not the questions). */
    int sentCount() const { return sent; }

    // The made-up desk (a developer aid: the scripts and the pictures)
    FakeDesk* fake() const { return fakeDesk.get(); }
    /** A made-up desk of this kind on 127.0.0.1 (the one there before goes); returns its address. */
    juce::String startFake (DeskKind);
    /** It goes away (as if unplugged), and comes back on the same port with what it held. */
    void fakeAway();
    bool fakeBack();

    /** A run that clicks through the app by itself: no broadcast, nothing but 127.0.0.1. */
    static bool testRun();

private:
    void timerCallback() override;
    void oscMessageReceived (const juce::OSCMessage&) override;
    bool open();
    void sendTo (const juce::String& ip, int port, const juce::OSCMessage&);
    void sendToDesk (const juce::OSCMessage&);
    void change (const juce::String& path, const juce::var& value);
    void connected();
    void update();
    static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    std::unique_ptr<juce::DatagramSocket> socket;
    juce::OSCSender sender;
    juce::OSCReceiver receiver { "Hedron mixer" };
    MixerCore core;
    PlaceMixer target;
    DeskKind deskKind = DeskKind::X32;
    State linkState = State::None;
    std::vector<PlaceMixer> foundDesks;
    std::map<juce::String, int> askedPorts;           // an asked address's own port, by IP
    double findUntil = 0.0, lastHeard = 0.0, lastPing = 0.0, lastRemote = 0.0, readAgainAt = 0.0;
    bool heardSinceUse = false;
    juce::StringArray toRead;
    int readTotal = 0;
    bool secondPass = false;
    std::map<juce::String, float> xairMuted;          // X-Air sends muted here: their level before
    int sent = 0;
    std::unique_ptr<FakeDesk> fakeDesk;
    int fakePort = 0;
};

//==============================================================================
/** A made-up desk inside the app (a developer aid: the scripts and the pictures): an OSC server on 127.0.0.1 that
    answers "/xinfo", the questions and "/xremote" as a real X32 or XR18 does, keeps its values, and sends every change
    to whoever subscribed (also back to the one who made it, as the desk does). Its band: Kick, Snare ... Click, Cues,
    Samples on 1-16, four in-ear buses (IEM Jan, IEM Rene, IEM Drums, IEM Bass). Its address says its port:
    "127.0.0.1:50123". */
class FakeDesk : private juce::Thread
{
public:
    explicit FakeDesk (DeskKind);
    ~FakeDesk() override;

    bool start (int port = 0);
    void goAway();
    bool comeBack();
    bool running() const { return isThreadRunning(); }
    int port() const { return boundPort; }
    juce::String address() const { return "127.0.0.1:" + juce::String (boundPort); }
    DeskKind kind() const { return deskKind; }
    juce::String name() const { return deskKind == DeskKind::X32 ? "Made-up X32" : "Made-up XR18"; }
    juce::String model() const { return deskKind == DeskKind::X32 ? "X32C" : "XR18"; }

    juce::var value (const juce::String& path) const;
    /** A move on the desk itself: kept, and sent to everyone subscribed. */
    void move (const juce::String& path, const juce::var& value);
    int subscribers() const;

private:
    void run() override;
    void handle (const juce::OSCMessage&, const juce::String& ip, int port);
    void sendTo (const juce::String& ip, int port, const juce::OSCMessage&);
    void tellSubscribers (const juce::OSCMessage&);

    DeskKind deskKind;
    mutable juce::CriticalSection lock;
    std::map<juce::String, juce::var> values;
    struct Sub { juce::String ip; int port = 0; double until = 0.0; };
    std::vector<Sub> subs;
    std::unique_ptr<juce::DatagramSocket> socket;
    juce::OSCSender sender;
    juce::CriticalSection sendLock;
    int boundPort = 0;
};

/** An OSC message for a value as the desk sends it: floats as float, whole numbers as int, text as string. */
juce::OSCMessage oscFor (const juce::String& path, const juce::var& value);
/** A received message's first value (none: void). */
juce::var valueOf (const juce::OSCMessage&);

} // namespace sl::app
