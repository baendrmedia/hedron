#pragma once

#include "AppHost.h"
#include "AppRecord.h"
#include "DrumTriggers.h"
#include "DrumPlugin.h"
#include "AppSettings.h"
#include "PluginProcessor.h"

#include <juce_audio_devices/juce_audio_devices.h>

namespace sl::app
{

/** The app's sound and MIDI: the audio interface, the callback that runs the player and the light engine on its
    clock, the MIDI devices (Helix units, the lights' box) and the MIDI inputs for the sample pads.

    The audio thread never waits: MIDI for devices goes into a queue with the time it has to leave, a sender thread
    hands it to the device (juce::MidiOutput::sendBlockOfMessages, which delivers on time). */
class AppEngine : public juce::ChangeBroadcaster,
                  private juce::AudioIODeviceCallback,
                  private juce::MidiInputCallback,
                  private juce::ChangeListener,
                  private juce::Timer,
                  private juce::Thread
{
public:
    AppEngine (AppPlayer&, HedronProcessor&, AppHost&, AppSettings&);
    ~AppEngine() override;

    /** Opens the interface from the settings (or the computer's default one). */
    void start();

    juce::AudioDeviceManager& devices() { return manager; }

    // the interface, for the setup steps and the gig check (message thread)
    bool isOpen() const;
    /** Is sound coming out: the interface is open and its callbacks are arriving. */
    bool soundRunning() const;
    /** How many blocks the stand-in clock has run (see idleBlock): 0 while an interface has always been there. */
    int idleBlocksRun() const { return idleBlocks.load(); }
    juce::String deviceName() const;
    juce::String deviceType() const;
    /** The interface the sound really comes out of. The same as deviceName() except in a test run that "opened" a
        made-up interface (see plugFakeInterface). */
    juce::String realDeviceName() const;
    juce::String deviceError() const { return lastError; }
    /** The interface the user chose (in Setup, or the one saved from last time). While it's away (unplugged, not
        switched on yet) the computer's own output may stand in: wantedDevice() != deviceName(). Hedron goes back
        to it by itself when it's there again, and keeps it as the choice. */
    juce::String wantedDevice() const { return chosenName; }
    bool onWantedDevice() const { return chosenName.isEmpty() || deviceName() == chosenName; }
    int numOutputs() const { return outputs.load(); }
    double sampleRate() const { return rate.load(); }
    int bufferSize() const { return block.load(); }
    double cpu() const { return manager.getCpuUsage(); }
    int dropouts() const;
    juce::StringArray deviceTypes();
    juce::StringArray devicesOfType (const juce::String& type);
    /** Opens an interface with all its outputs; the error in plain words, empty when it worked. */
    juce::String useDevice (const juce::String& type, const juce::String& name);
    /** The interface that is open now becomes the user's choice (it was standing in for one that's away), without
        opening it again. */
    void keepCurrentDevice();
    /** Is this interface connected, as of the last look (app::interfaceConnected: an ASIO driver counts while an
        endpoint of its box is there)? */
    bool hasInterface (const juce::String& type, const juce::String& name) const { return interfaceConnected (interfaces, type, name); }
    /** Looks for interfaces now (not while the set plays: asking the drivers mid-song is not done). */
    void lookNow();
    /** An interface that was plugged in since the last call ("driver|name"), empty when none was. On Windows the
        ASIO driver of the box whose endpoint arrived (app::offerIdFor). */
    juce::String takeArrivedInterface() { const auto a = arrived; arrived.clear(); return a; }
    /** How many outputs a connected interface has; -1 when that can't be said without opening it (ASIO: making
        the device loads the driver) or it isn't there. */
    int interfaceOutputs (const juce::String& type, const juce::String& name);
    /** Developer aid (the scripted click-through): an interface that shows up in the list as if it were plugged in,
        with this many outputs. "Opening" it (useDevice) only changes what deviceName() says: the sound stays on
        the real interface, which is never closed or changed for it. */
    void plugFakeInterface (const juce::String& name, bool in, int numOutputs = 2);
    juce::Array<double> sampleRates() const;
    juce::Array<int> bufferSizes() const;
    juce::String setSampleRate (double);
    juce::String setBufferSize (int);
    /** The buffer a new interface starts with: 512 samples (safe for a show), when the interface has that size. */
    static constexpr int kFirstBuffer = 512;

    // Recording (REC): the interface's inputs
    /** The recorder: fed in the audio callback with the inputs, right after the player rendered the same block. */
    TakeRecorder recorder;
    /** Open the interface's inputs too (a place records something, or the record setup is open), or outputs only.
        Opening them restarts the interface for a moment: not while the set plays (the caller's to check). */
    void setInputsWanted (bool);
    bool inputsWanted() const { return wantInputs; }
    /** The inputs that are open (0 when none are), and what the interface calls them. */
    int numInputs() const { return inputs.load(); }
    /** How many inputs the interface has, open or not (as far as can be told without opening them). */
    int inputsOfInterface();
    /** The level of an input since the last call (0..1+), and whether it went to full scale (clipped). */
    float takeInputPeak (int channel, bool* clipped = nullptr);
    /** "Record the voice": one input's sound, as it comes in, for the message thread to take (readVoiceInput) while
        it is on. channel < 0: off. The audio thread never waits for it: what doesn't fit (nobody took it for 20 s) is
        left out. */
    void listenToVoiceInput (int channel);
    int readVoiceInput (float* dest, int max);
    /** The interface's input latency and the output's (with the limiter's look-ahead), samples. */
    int inputLatency() const { return latencyIn.load(); }
    int outputLatencySamples() const { return latencyOut.load(); }
    /** Developer aid (the scripted click-through): HEDRON_APP_FAKE_INPUTS=<n> makes the engine's inputs n made-up
        channels (a quiet tone each, the second one at full scale, the last of three or more silent), whatever the
        interface has: REC can be tried without a mixer. */
    int fakeInputs() const { return fakeIns.load(); }
    void setFakeInputs (int n);

    /** The level of an output since the last call (0..1+). */
    float takePeak (int channel);
    /** The safety limiter on every output (see SafetyLimiter): on unless the user switched it off. */
    bool limiterOn() const { return limiting.load(); }
    void setLimiterOn (bool);
    /** How far the limiter turned an output down since the last call: its lowest gain, 1 = not at all. */
    float takeLimiting (int channel);
    /** A short, quiet tone on an output, to hear which one it is. */
    void testTone (const TrackOutput&);
    std::atomic<float> testGain { 1.0f };   // developer aid (play test): everything quieter

    /** Plays a short sound once on the given outputs (a spoken cue, a sample pad's file) to hear it. */
    void preview (juce::AudioBuffer<float>&& mono, double sourceRate, const std::vector<TrackOutput>& outs);

    // MIDI
    juce::StringArray midiOutputs() const { return midiOutNames; }
    juce::StringArray midiInputs() const { return midiInNames; }
    void rescanMidi();
    /** The set changed: which MIDI track goes to which device, which notes fire sample pads. */
    void setSet (const ShowSet&);
    /** Where the lights' data goes when the show's output is "MIDI out of plugin". */
    void setLightsDevice (const juce::String&);
    juce::String lightsDevice() const { return lightsName; }
    /** Sends messages to a device right now (the Send now buttons). False when the device isn't there. */
    bool sendNow (const juce::String& device, const std::vector<juce::MidiMessage>&);
    /** The last note that came in from any MIDI input (-1: none since the last call), for learning a pad's note;
        from: the input it came from. */
    int takeLastNoteIn (juce::String* from = nullptr);
    /** The connected output a saved device name means ("HELIX" for a saved "2- HELIX"), empty when it isn't there. */
    juce::String connectedOutput (const juce::String& saved) const;
    /** The MIDI inputs the sample pads listen to: what the user chose (also when it isn't connected right now), or,
        until they choose, the first input named like a pad controller. Notes from other inputs don't fire pads. */
    juce::StringArray padInputs() const;
    void setPadInputs (const juce::StringArray&);
    /** How hard that note was played. */
    int lastVelocityIn() const { return lastVelocity.load(); }

    // The drums played live (ShowSet::drums): the trigger module's notes play sounds, whatever the set does
    /** The set or the place changed: which note plays which drum, how it sounds, where it goes. */
    void setDrums (const ShowSet&, const OutputLayout&);
    /** Plays a drum once (Test). */
    void hitDrum (int drum, int velocity);
    const DrumPlayer& drums() const { return drumPlayer; }
    DrumPlugin& drumPlugin() { return drumHost; }
    /** From the module's note to the interface's output, about (milliseconds): a block's wait (the even feel), the
        interface's own latency and the limiter. The module's and the cable's own come on top. */
    double drumDelayMs() const;

    /** Did anything (a note, a control change, a program change) come in from this MIDI input within the last
        `withinMs`? For "press the pedal: is it connected?". */
    bool heardFrom (const juce::String& input, double withinMs) const;

    // The foot switch (or any MIDI controller) that runs the show: control changes, notes and program changes from
    // one chosen input become stage commands (ControlMap, kept in the app's settings).
    ControlMap controlMap() const;
    void setControlMap (const ControlMap&);
    /** The connected input the foot switch is ("" when none is chosen or it isn't there). */
    juce::String controlInputNow() const;
    /** When the last message came from the foot switch (juce::Time::getMillisecondCounterHiRes; 0: never). */
    double controlSeenMs() const { return controlSeen.load(); }
    /** A command from the foot switch (message thread). The sample pads are fired straight away, not through this. */
    std::function<void (Control)> onControl;
    /** Learning: while on, the foot switch's commands aren't carried out, and takeLastControlIn gives what was
        pressed last on any input (false: nothing since the last call). */
    void setControlLearning (bool on) { controlLearning.store (on); takeLastControlIn(); takeControlsIn(); }
    bool takeLastControlIn (ControlTrigger* what = nullptr, juce::String* from = nullptr);
    /** While learning: everything the pedals sent on any input since the last call, in order (presses and releases,
        with the time each arrived), for learnPedal. from: the input each came from. */
    std::vector<LearnStep> takeControlsIn (juce::StringArray* from = nullptr);

    /** The chosen foot switch / controller input also plays the light engine, as a controller on Hedron's track does
        in REAPER: flash pads, Master, Blackout and Tap, as the MIDI tab maps them. What it sends goes to the engine
        on the clock's thread, with the block the Hedron track's own notes are in. Not the messages that are a foot
        switch command's (ControlMap::uses) or that fired a sample pad, and nothing while a pedal is being learned.
        How many messages went to the engine so far (for tests). */
    int liveMidiSent() const { return liveSent.load(); }

    /** The MIDI monitor: the last messages from every input (not MIDI clock and active sensing), each with what Hedron
        did with it. */
    MidiMonitor monitor;

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String&) override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void run() override;

    struct PlayHead final : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override;
        AppPlayer::Head head;
        double sampleRate = 44100.0;
    };

    // MIDI out: a slot per device in use; the audio thread only knows slot numbers
    static constexpr int kSlots = 16, kTracks = 256, kQueue = 4096, kMeters = 64;
    struct Slot { juce::String name; std::unique_ptr<juce::MidiOutput> device; };
    struct Event { double timeMs = 0.0; uint8_t slot = 0, size = 0, data[3] {}; };
    int slotFor (const juce::String& device);                 // message thread; -1 for none
    void openSlots();
    void queue (int slot, const juce::MidiMessage&, double timeMs, int channel);   // audio thread
    void trackMidi (int track, const juce::MidiBuffer&);

    AppPlayer& player;
    HedronProcessor& processor;
    AppHost& host;
    AppSettings& settings;
    juce::AudioDeviceManager manager;
    PlayHead playHead;
    juce::AudioBuffer<float> dummy;
    juce::MidiBuffer hedronMidi;
    std::function<void (int, const juce::MidiBuffer&)> trackMidiFn;
    BlockClock clock;
    double blockStartMs = 0.0, latencyMs = 0.0, callbackRate = 44100.0;

    std::atomic<int> outputs { 0 }, block { 0 }, inputs { 0 }, latencyIn { 0 }, latencyOut { 0 };
    std::array<std::atomic<float>, kMeters> inPeaks {};
    std::array<std::atomic<bool>, kMeters> inClipped {};
    bool wantInputs = false;
    std::atomic<int> fakeIns { 0 };
    juce::AudioBuffer<float> fakeBuffer;
    double fakePhase = 0.0;
    std::array<AppPlayer::Span, AppPlayer::kMaxSpans> spans {};
    std::atomic<int> voiceChannel { -1 };
    juce::AbstractFifo voiceFifo { 1 << 20 };
    std::vector<float> voiceRing = std::vector<float> ((size_t) (1 << 20), 0.0f);
    void applyInputs (juce::AudioDeviceManager::AudioDeviceSetup&);
    std::atomic<double> rate { 0.0 };
    std::array<std::atomic<float>, kMeters> peaks {}, limited {};
    std::array<SafetyLimiter, kMeters> limiters;
    std::atomic<bool> limiting { true };
    std::atomic<int> toneChannel { -1 }, toneChannels { 1 }, toneLeft { 0 };
    int toneLength = 0;
    double tonePhase = 0.0;
    juce::String lastError;
    juce::String chosenType, chosenName;                      // the user's interface (see wantedDevice)
    std::atomic<juce::uint32> callbacks { 0 };                // counts audio callbacks: the timer sees a stalled interface
    juce::uint32 callbacksSeen = 0;
    int stalledTicks = 0, awayTicks = 0;
    void watchDevice();
    void firstTimeBuffer();
    bool reopenChosen();
    void lookForInterfaces (bool first);
    juce::StringArray interfaces, fakeInterfaces;
    juce::Array<int> fakeOutputs;
    juce::String pretend;                                     // a made-up interface a test run "opened"
    juce::String arrived;
    void applyRemembered (juce::AudioDeviceManager::AudioDeviceSetup&, const juce::String& type, const juce::String& name);
    int lookTicks = 0;

    // No audio callbacks (no interface at all, or one that stopped answering): a small thread stands in as the
    // light engine's clock, so the lights and the live pads keep going. Only one of the two is ever in the
    // processor: whoever takes `inBlock` runs, the other skips its turn (the audio thread never waits).
    struct IdleClock;
    std::unique_ptr<IdleClock> idleClock;
    void idleBlock();
    std::atomic<bool> inBlock { false };
    std::atomic<double> lastCallbackMs { 0.0 }, idleAfterMs { 100.0 };
public:
    /** The set's tempo where it stands, for the stand-in clock (no audio interface: nothing else tells the lights). */
    std::atomic<double> standInBpm { 120.0 };
private:
    std::atomic<int> idleBlocks { 0 };
    juce::AudioBuffer<float> idleBuffer;
    juce::MidiBuffer idleMidi;
    double idleLastMs = 0.0;

    juce::SpinLock previewLock;                               // the audio thread only tries it
    juce::AudioBuffer<float> previewBuffer;
    double previewPos = 0.0, previewStep = 1.0;
    std::array<TrackOutput, 4> previewOuts {};
    int previewNumOuts = 0;
    bool previewOn = false;

    juce::CriticalSection slotLock;                           // message thread and sender thread, never the audio thread
    std::array<Slot, kSlots> slots;
    std::array<std::atomic<int>, kTracks> trackSlot {}, trackChannel {};
    // MIDI clock: the devices that get it (a MIDI track's "Send MIDI clock"), and where the next tick is (the clock's
    // thread: the audio callback or the stand-in clock, never both at once)
    std::array<std::atomic<bool>, kSlots> clockSlot {};
    double clockPhase = 0.0;
    void sendClock (int numSamples, double sampleRate, double bpm, double startMs, double latency);
    std::atomic<int> lightsSlot { -1 };
    juce::String lightsName;
    juce::StringArray wanted;                                 // the devices the set and the lights use
    juce::StringArray midiOutNames, midiInNames;
    juce::StringArray midiInIds;                              // the inputs that were there at the last look (rescanMidi)
    juce::AbstractFifo fifo { kQueue };
    std::array<Event, kQueue> events;

    std::array<std::atomic<int>, 128> notePad {};             // MIDI note -> sample pad + 1 (0: none), bit 16: hold
    std::atomic<int> lastNoteIn { -1 };
    juce::CriticalSection padLock;                            // the MIDI inputs' threads and the message thread
    juce::StringArray padInputsNow;                           // the connected inputs the pads listen to (padLock)
    juce::StringArray inputIdsNow, inputNamesNow;             // the connected inputs and the names shown for them (padLock)
    OpenBackoff inputBackoff;                                 // inputs that couldn't be opened
    juce::String lastNoteFrom;                                // (padLock)
    std::vector<double> inputHeardMs;                         // per connected input: when it last sent anything (padLock)
    void resolvePadInputs();
    ControlMap controls;                                      // (padLock)
    ControlReader controlReader;                              // (padLock)
    juce::String controlNow;                                  // the connected input the foot switch is (padLock)
    ControlTrigger lastControl;                               // (padLock)
    juce::String lastControlFrom;                             // (padLock)
    bool lastControlNew = false;                              // (padLock)
    std::atomic<double> controlSeen { 0.0 };
    /** When the last change that makes a Helix send its footswitch commands again left Hedron or came in from the foot
        switch (changesDevice): its control changes just after it are that echo, not presses (echoTime). */
    std::atomic<double> deviceChangeMs { -1.0e9 };
    std::atomic<bool> controlLearning { false };
    std::vector<LearnStep> learnSteps;                        // (padLock)
    juce::StringArray learnFrom;                              // (padLock)
    std::atomic<int> lastVelocity { 0 };
    DrumPlayer drumPlayer;
    DrumPlugin drumHost;
    DrumMap drumMap;                                          // (padLock)
    juce::String drumInput;                                   // (padLock) the module, as the place names it; empty: any input
    bool drumNote (const juce::String& from, const juce::MidiMessage&, bool firesPad);   // (padLock)
    juce::AudioFormatManager drumFormats;
    struct DrumFile { juce::Time changed; std::shared_ptr<const DrumSample> sample; };
    std::map<juce::String, DrumFile> drumFiles;               // the sound files in use, by path
    // the controller's messages for the light engine: written on its MIDI input's thread (under padLock), read on
    // the clock's thread
    static constexpr int kLive = 512;
    struct LiveEvent { juce::uint8 size = 0, data[3] {}; };
    juce::AbstractFifo liveFifo { kLive };
    std::array<LiveEvent, kLive> liveEvents;
    juce::MidiBuffer liveMidi;                                // the clock's thread
    std::atomic<int> liveSent { 0 };
    void feedLiveMidi();
    /** The lights between songs, on the clock's thread before each block of the light engine: PLAY lets the show back
        in, a song that's over (the set waits for PLAY) fades them to what the song says (SongOptions::atEnd). */
    void followStandStill();
    bool standStillPlaying = false;                           // (the clock's thread)
    int standStillWaits = 0;
    std::array<std::atomic<bool>, 64> padHolds {};            // which sample pads are hold pads
    juce::WeakReference<AppEngine> selfRef;                   // made on the message thread, copied on the MIDI inputs'

    JUCE_DECLARE_WEAK_REFERENCEABLE (AppEngine)
};

} // namespace sl::app
