#pragma once

#include "Engine.h"
#include "StandStill.h"
#include "MidiDmxEncoder.h"
#include "OutputThread.h"
#include "ReaperBridge.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_osc/juce_osc.h>
#include <optional>

class HedronProcessor : public juce::AudioProcessor,
                             public juce::ChangeBroadcaster,
                             private juce::HighResolutionTimer
{
public:
    HedronProcessor();
    ~HedronProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return &vst3Hook; }

    /** REAPER's API, when Hedron runs as a VST3 in REAPER (the Timeline tab reads the song from it). Message thread. */
    sl::ReaperBridge& getReaper() { return reaper; }
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Hedron"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int size) override;

    //==============================================================================
    // Show access. The UI edits through these so the audio thread never sees a half-made change.

    /** Read-only access under the lock. */
    template <typename Fn> auto readShow (Fn&& fn) const
    {
        const juce::ScopedLock sl (showLock);
        return fn (static_cast<const sl::Show&> (show));
    }

    /** Edits the show under the lock, then tells listeners. Set patchChanged if fixtures or types changed. */
    template <typename Fn> void editShow (Fn&& fn, bool patchChanged = false)
    {
        {
            const juce::ScopedLock sl (showLock);
            fn (show);
            show.readHandLooks();   // My looks made or changed just now: read as intent (only what changed)
            show.readHandPads();    // pads whose lights were set just now: those are theirs on this rig
            if (patchChanged) { addFactoryLibraryLocked(); show.rebuildFactoryLooks(); rebuildMasksLocked(); ++patchVersion; }   // factory looks follow the rig
            show.buildPaletteLooks();   // the looks that take a song's colours, in the songs' palettes (only what changed)
        }
        sendChangeMessage();
    }

    void replaceShow (sl::Show newShow);
    /** A rig as it was when the show came in (a set opened) or when the band last said Got it on the Patch page's
        Changes, by name: what Changes compares the rig with. The rig in use, when it has none yet (a set without a light
        show, a rig made since): as it is now, from now on. None for another rig that has none. */
    std::optional<sl::Rig> rigAsOpened (const juce::String& name)
    {
        const juce::ScopedLock lock (showLock);
        if (const auto it = rigsOpened.find (name); it != rigsOpened.end()) return it->second;
        if (name != show.rigName()) return std::nullopt;
        return rigsOpened[name] = sl::Rig { show.rigName(), show.types, show.fixtures };
    }
    /** The rig in use as it is now is what Changes compares with from now on (Got it). */
    void rigChangesSeen()
    {
        const juce::ScopedLock lock (showLock);
        rigsOpened[show.rigName()] = sl::Rig { show.rigName(), show.types, show.fixtures };
    }
    bool saveShowFile (const juce::File&, juce::String& error) const;
    bool loadShowFile (const juce::File&, juce::String& error);

    sl::Engine& getEngine() { return engine; }

    //==============================================================================
    // Show system: songs (setlist) made of parts that point at library looks.
    //==============================================================================
    // Stage mode: run the show from big buttons (or a foot switch). REAPER stays the player; Hedron tells it what
    // to do over OSC (REAPER: Preferences > Control/OSC/web > Add > OSC, local listen port = the port here).
    enum class StageCommand { PlayStop, Play, Stop, NextSong, PrevSong, Panic, SeekPart };
    void stage (StageCommand);
    /** Moves REAPER to where the current part starts (if Hedron knows it), playing or stopped. */
    void stageSeekToCurrentPart();
    /** A part step from the stage (or a foot switch): the lights change and REAPER goes to the part. */
    void stageStepPart (int delta) { stepPart (delta); stageSeekToCurrentPart(); }
    /** Picks the song in Hedron and moves REAPER to its region (region number = song number). Stops first if playing. */
    void stageGoToSong (int song);
    bool isHostPlaying() const { return hostPlaying.load(); }
    bool isHostRecording() const { return hostRecording.load(); }
    bool isStageRecording() const { return readShow ([] (const sl::Show& s) { return s.midiIn.stageRecord; }); }
    void setStageRecording (bool on) { editShow ([on] (sl::Show& s) { s.midiIn.stageRecord = on; }); }
    double getHostSeconds() const { return hostSeconds.load(); }
    /** Looks up where each song's region is (message thread). A part's start is only learned from a note inside
        its own song's region. Called by itself while the host plays; call it after the regions changed. */
    void refreshSongRegions();
    /** The Hedron app: false for an audio block whose part note is the player's own (sent again after a jump or on
        PLAY, at the place that was jumped to): no part start is learned from it. */
    std::atomic<bool> learnPartStarts { true };
    /** The Hedron app: the rehearsal lights are switched on in Stage mode (rehearsalLights), and the lights show them
        now (rehearsalShowing: switched on and the set isn't playing; set before each block). Blackout still wins. */
    std::atomic<bool> rehearsalLights { false }, rehearsalShowing { false };
    double rehearsalBeat = 0.0;   // (the audio thread's: how far a rehearsal look's effects have run)
    /** The Hedron app: Stage mode's Work light (a clean white over everything, playing or not, until it's switched
        off again; blackout still wins), and the place's brightness limit (1 = full; 0.7 a club, 0.35 a rehearsal
        room) that scales every light's brightness, the work light's and the rehearsal lights' too. */
    std::atomic<bool> workLight { false };
    std::atomic<float> brightnessLimit { 1.0f };
    static constexpr float kWorkLightLevel = 0.8f;
    /** The Hedron app: the lights while the set stands still between songs (StandStill). Nothing in a plugin sets it. */
    sl::StandStill standStill;
    /** The Hedron app: what a MIDI controller played by hand sent since the last block (flash pads, Master, Blackout,
        Tap, part notes, as the MIDI tab maps them). Call it on the thread that calls processBlock, right before it:
        the block handles it together with the Hedron track's events. Unlike those, it never teaches a part where it
        starts, and the commands that are the app's foot switch's own (play / stop, song and part steps, the song by
        control change or program change) aren't taken from it. */
    void addLiveMidi (const juce::MidiBuffer& midi) { liveMidiIn.addEvents (midi, 0, -1, 0); }
    /** Last stage problem to show (e.g. REAPER not reacting), empty when fine. */
    juce::String getStageWarning() const;

    int getCurrentSong() const { return currentSong.load(); }
    int getCurrentPart() const { return currentPart.load(); }   // -1 = not on a part (a library look was picked directly)
    /** Goes to a part of a song and switches to its look. Message thread. */
    void goToPart (int song, int part);
    /** The same, for the set moving there while it stands still (a song jump): the lights between songs stay. A part
        picked by hand (goToPart, stepPart, a look) takes the lights back to the show. */
    void goToSongStandingStill (int song);
    void goToSong (int song) { goToPart (song, 0); }
    /** Next (+1) or previous (-1) part of the current song. Message thread. */
    void stepPart (int delta);
    /** Flash pads, from the UI: press turns on (or toggles a latching flash), release turns a momentary one off. */
    void flashPressed (int i, float speed = 1.0f);
    void flashReleased (int i);
    /** Recording on the Timeline tab: flash pad notes that come in while REAPER plays are kept for the take. */
    void setRecordingPresses (bool on) { recordingPresses.store (on); }
    /** The presses kept since the last call (message thread). */
    void popLivePresses (std::vector<sl::LivePress>& out);

    /** Tap tempo: averages the last taps, switches to the tapped tempo and lines the effects up with the tap. */
    void tap();
    /** True while following the host's tempo and it has one. */
    bool isUsingHostTempo() const { return usingHostTempo.load(); }
    /** Flash hits the timeline last saw in the project (-1: not read yet), for the Show tab's getting-started steps. */
    std::atomic<int> timelineHits { -1 };

    /** Moves the song/part pointer without changing the lights (after reordering or deleting). */
    void setSongPointer (int song, int part) { currentSong.store (song); currentPart.store (part); engine.repointPart (song, part); }
    /** Picks a library look directly (leaves the current part). */
    void selectLibraryPreset (int index) { currentPart.store (-1); engine.requestPreset (index); standStill.set (sl::StandStill::Mode::Show); }
    /** Bumped whenever fixtures, types or the whole show change, so the UI knows to rebuild. */
    int getPatchVersion() const { return patchVersion.load(); }
    void selectPreset (int index) { engine.requestPreset (index); standStill.set (sl::StandStill::Mode::Show); }

    void getLatestFrame (sl::DmxFrame& f) const;   // what goes to the lights (calibrated)
    /** Light timing (ms): > 0 the lights come later than the sound and the stage view, < 0 earlier (Hedron then
        reports that much latency, so the host sends it the song that much ahead). Saved in the show's output. */
    void setLightDelay (float ms);
    float getLightDelay() const { return lightDelayMs.load(); }
    /** The Hedron app only: how long the sound takes from the audio callback to the speakers (ms). What Hedron sends
        to the lights itself (the Open DMX cable, a MIDI device) waits that long too, so the lights line up with what
        is heard, as the MIDI the app sends on the audio clock already does. 0 in a plugin: the host sees to it. */
    void setOutputLag (float ms) { outputLagMs.store (juce::jlimit (0.0f, 250.0f, ms)); }
    float getOutputLag() const { return outputLagMs.load(); }
    /** Stage view timing (ms, -250..250): > 0 the stage view later than the sound, < 0 earlier. Saved in the show. */
    void setStageDelay (float ms);
    float getStageDelay() const { return stageDelayMs.load(); }
    void getPreviewFrame (sl::DmxFrame& f) const;  // what the look means (before calibration), for the stage view
    /** What the editor shows: the stage view's frame, which pads are on, the song and part. REAPER works ahead of
        what you hear (anticipative FX processing, up to 200 ms), so the newest state is early: while it plays, the
        editor passes REAPER's audible position (seconds) and gets the state recorded for that moment; otherwise
        (nothing passed, or nothing recorded there) the newest. Sets what the isFlashShown / getShown* calls give. */
    void updateShown (std::optional<double> audibleSeconds, sl::DmxFrame& f);
    /** REAPER stopped (or paused) at this moment of the song (seconds), but Hedron had already played on to where
        REAPER had worked ahead: the pads, their fade-outs and the part go back to that moment. */
    void rewindTo (double songSeconds);
    bool isFlashShown (int i) const { return juce::isPositiveAndBelow (i, 64) && (shownFlashes.load() & (uint64_t (1) << i)) != 0; }
    int getShownSong() const { return shownSong.load(); }
    int getShownPart() const { return shownPart.load(); }

    //==============================================================================
    // Calibration test: the given lights go to a test colour or position, over whatever is playing.
    enum class TestMode { Off, White, Red, Green, Blue, Position };
    void setTest (std::vector<int> fixtures, TestMode mode);
    void setTestPosition (int pan, int tilt) { testPan.store (pan); testTilt.store (tilt); }
    void stopTest() { setTest ({}, TestMode::Off); }
    /** Position test with each head where it's aimed (the head positions on Calibrate): fixture -> pan/tilt, over the
        one test position. Empty: every head at the test position. */
    void setTestAims (std::map<int, sl::Fixture::Aim> aims) { const juce::ScopedLock sl (showLock); testAims = std::move (aims); }
    TestMode getTestMode() const { return (TestMode) testMode.load(); }

    /** Re-reads show.output and (re)opens the device. Message thread. */
    void applyOutputSettings();
    juce::String getOutputStatus() const;
    bool isOutputHealthy() const;

    /** The Hedron app (the standalone that plays the set itself): what it adds to the plugin's window. Null in a
        plugin; set once, before the editor is made. */
    struct AppHooks
    {
        std::function<bool (const juce::KeyPress&)> keyPressed;             // Space, Home, End, Page Up / Down, sample pads
        std::function<juce::Component* (HedronProcessor&)> createSetTab;    // the app's first tab (the editor owns it)
        std::function<juce::Component* (HedronProcessor&)> createMixerTab;  // the app's Mixer tab, before Help (the editor owns it)
        std::function<juce::String()> lightsDevice;                        // where "MIDI out of plugin" goes in the app
        std::function<void (const juce::String&)> setLightsDevice;
        std::function<bool()> lightsConnected;                             // is that device there right now
        std::function<void()> showDevices;                                 // Setup's devices step (the header's lights line)
        // Stage mode in the app is the app's own screen (the plugin's stays as it is)
        std::function<juce::Component* (HedronProcessor&)> createStage;     // the editor owns it; its keyPressed gets the keys
        std::function<void (bool)> stageShown;                              // Stage mode went up or away
        std::function<bool()> canLeaveStage;                                // Esc and F12 leave it only when this says so
        // the Full button and F11 in the app: the window's own full screen (the Mac's green button), not the editor's
        std::function<void()> toggleFullScreen;
        std::function<bool()> isFullScreen;
        // View > UI size, for the Help tab: the size now in percent, and the next smaller (-1) or bigger (+1) one
        std::function<int()> uiSize;
        std::function<void (int)> stepUiSize;
        std::function<bool (StageCommand)> stage;                           // play, stop, song jumps by the app's rules (message thread)
        std::function<bool (int song)> stageGoToSong;
        // set by the editor while the app's Stage mode is up
        std::function<void()> leaveStage;
        std::function<void (bool)> lockMouse;                               // the header's Master and BLACKOUT don't take clicks
        // set by the editor while it is there: the light show alone to and from a .hedron file (the File menu)
        std::function<void()> exportLightShow, importLightShow;
        // a sheet (the Gig check) over whatever tab is up, as if it were that tab's: for the Set tab's page while another
        // tab shows (it's out of the window then)
        std::function<void (juce::Component&)> showOver;
        // the light rigs: a set can hold several, each place plays with its own (the plugin plays the set's rig in use)
        std::function<juce::String()> placeName;                                       // the place in use ("": none picked yet)
        std::function<void (const juce::String& rig)> useRigHere;                      // the place in use plays with this rig now
        std::function<void (const juce::String& from, const juce::String& to)> rigRenamed;   // to "": deleted
        std::function<juce::String()> placeRigMissing;                                 // the rig the place names that the set lacks
        std::function<void (const sl::Trims&)> trimsHere;                               // the brightness trims were changed: the place in use keeps them
        // a song of the show's setlist that isn't one of the set's songs (left over from another set) out of the
        // setlist, the set's part changes following (one undo step)
        std::function<bool (int song)> removeLeftoverSong;
        // a song's colour palette (the Show tab's Song colours), as one step for the app's Undo
        std::function<void (int song, const sl::SongPalette&)> setSongColours;
        // the song's own sound is playing (not its count-in, nor the pause after it): the 3D band plays only then
        std::function<bool()> songSounds;
    };
    AppHooks* appHooks = nullptr;

    juce::AudioProcessorValueTreeState params;

    static constexpr const char* paramMaster   = "master";
    static constexpr const char* paramBlackout = "blackout";

private:
    sl::ReaperBridge reaper;
    std::atomic<bool> recordingPresses { false };
    juce::AbstractFifo pressFifo { 1024 };
    std::array<sl::LivePress, 1024> pressBuffer {};
    struct Vst3Hook final : juce::VST3ClientExtensions
    {
        explicit Vst3Hook (sl::ReaperBridge& r) : bridge (r) {}
        void setIHostApplication (Steinberg::FUnknown* host) override { bridge.setHostApplication (static_cast<void*> (host)); }
        sl::ReaperBridge& bridge;
    } vst3Hook { reaper };

    void hiResTimerCallback() override;
    void restoreActiveLook (int preset, int song, int part);
    void computeFrame (double dtSeconds, std::optional<double> ppq, std::optional<double> bpm, double songSeconds = -1.0);
    void handleMidiIn (const juce::MidiBuffer&, bool live = false);
    juce::MidiBuffer pendingMidiIn;   // cues that arrived while the show was being edited; handled next block
    juce::MidiBuffer liveMidiIn, pendingLiveIn;   // the app's controller (addLiveMidi): the audio thread's alone
    void rebuildMasksLocked();
    /** A show without the factory library gets the one built into Hedron (call with showLock held). */
    void addFactoryLibraryLocked();
    void applyTestLocked (sl::DmxFrame&) const;
    void goToPartLocked (int song, int part);   // showLock must be held
    void tapLocked();                            // showLock must be held
    void stepPartLocked (int delta);
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    mutable juce::CriticalSection showLock;
    std::atomic<int> patchVersion { 0 };
    std::atomic<int> currentSong { 0 }, currentPart { -1 };
    std::array<uint8_t, 128> lastCCValue {};   // for rising-edge next/previous foot switches
    juce::SpinLock tapLock;
    std::array<double, 8> tapTimes {};
    int numTaps = 0;
    std::atomic<bool> usingHostTempo { false };
    std::atomic<bool> hostPlaying { false }, hostRecording { false };
    bool recordAsked = false;
    std::atomic<double> hostSeconds { 0.0 };
    std::atomic<int> pendingStage { -1 };          // a stage CC from the audio thread, run on the timer
    std::atomic<int> pendingFromMidi { -1 };       // which CC it was, for the log
    juce::OSCSender osc;
    int oscConnectedPort = -1;
    juce::CriticalSection oscLock;
    void sendOsc (const juce::String& address, std::optional<int> value = {});
    void appTransport (const juce::String& address, double value);   // the app: OSC to REAPER means the app's transport
    void sendOscFloat (const juce::String& address, float value);
    double learnBlockStart = -1.0;   // host time of the block being read, to learn where parts start (-1 = not playing)
    std::vector<std::pair<double, double>> songRegions;   // per song: its region's start and end (showLock), see refreshSongRegions
    /** The part blocks in the timeline (start, end, song, part), sorted by start (showLock): where each part playing
        starts and ends, for the parts' fade outs and ramps. Read with the regions when the project changed. */
    struct PartSpan { double start, end; int song, part; };
    std::vector<PartSpan> partSpans;
    int partSpansChange = -1;
    int regionTicks = 0;
    bool regionsWerePlaying = false;
    juce::WeakReference<HedronProcessor> weakSelf;
    double sampleRateForLearning = 44100.0;
    double playAskedAt = 0.0;                      // when Play was sent, to notice REAPER not reacting
    double warnedAt = 0.0;                         // when the stage warning was set: it clears itself after a while
    void stageLog (const juce::String& what);      // a small log of stage commands, for finding out what happened
    mutable juce::CriticalSection warnLock;
    juce::String stageWarning;
    sl::Show show;
    sl::ChannelMask intensityMask {}, patchedMask {};
    sl::Corrections corrections;
    std::vector<int> testFixtures;   // under showLock
    std::map<int, sl::Fixture::Aim> testAims;   // under showLock
    std::map<juce::String, sl::Rig> rigsOpened;    // under showLock: the rigs as the show came in (rigAsOpened)
    std::atomic<int> testMode { 0 }, testPan { 128 }, testTilt { 128 };

    sl::Engine engine;
    juce::CriticalSection engineLock;     // processBlock and the idle timer never compute at once
    double pendingDt = 0.0;

    mutable juce::SpinLock frameLock;
    sl::DmxFrame latestFrame {}, previewFrame {};
    // light timing: the last frames, so the lights (or the stage view) can be given a moment from a little while ago
    struct TimedFrame { double ms = 0.0; sl::DmxFrame out {}, preview {}; };
    std::array<TimedFrame, 256> frameHistory {};
    int historyHead = 0;
    bool historyStale = true;
    /** The newest frame at least `ago` ms before nowMs (frames may be stamped for later: not yet), else the oldest kept;
        frameLock held. */
    const TimedFrame* dueLocked (double nowMs, double ago) const;
    /** What goes to the lights and what the stage view shows, as they are due at nowMs (frameLock held). */
    void pickLocked (double nowMs, sl::DmxFrame* out, sl::DmxFrame* preview) const;
    // the app: a long audio block's lights in steps of at most 5 ms, each stamped with its moment (the blocks one after
    // another, also when the audio comes in bursts), so the lights and the stage view change smoothly whatever the
    // buffer (Linux's PipeWire: 1024 samples and more, in bursts)
    double frameDueMs = 0.0;               // the frame being worked out: when it's due (0: now)
    double blockDueMs = 0.0, blockLenMs = 0.0;
    std::atomic<float> lightDelayMs { 0.0f }, outputLagMs { 0.0f };
    // the stage view by song position: the frames of the last second of the song, at most one per 2 ms
    struct SongFrame { double sec = 0.0; sl::DmxFrame preview {}; sl::Engine::FlashState flashes {}; int song = 0, part = -1; float lookSpeed = 1.0f; };
    const SongFrame* songFrameAtLocked (double sec) const;   // frameLock held
    sl::Engine::FlashState rewindFlashes {};   // under frameLock
    std::atomic<bool> rewindPending { false };
    std::atomic<float> stageDelayMs { 0.0f };
    std::atomic<uint64_t> shownFlashes { 0 };
    std::atomic<int> shownSong { 0 }, shownPart { -1 };
    std::array<SongFrame, 512> songHistory {};
    int songHead = 0, songCount = 0;
    double songPushedMs = 0.0;
    void updateLatency();
    sl::ChannelMask latestPatched {};

    sl::MidiDmxEncoder pluginOutEncoder;
    sl::OutputSettings pluginOutSettings;   // the audio thread's copy: written and read in processBlock only
    double sinceLastMidiFrame = 1.0;
    sl::DmxFrame lastMidiFrame {};   // the last frame sent as MIDI
    std::atomic<bool> resetPluginEncoder { true };

    std::atomic<double> lastProcessMs { 0.0 };
    double lastTimerMs = 0.0;
    double sampleRate = 44100.0;

    std::atomic<float>* masterParam = nullptr;
    std::atomic<float>* blackoutParam = nullptr;

    std::unique_ptr<sl::OutputThread> output;

    JUCE_DECLARE_WEAK_REFERENCEABLE (HedronProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HedronProcessor)
};
