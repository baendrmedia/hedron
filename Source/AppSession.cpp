#include "FilePick.h"
#include "AppSession.h"
#include "RigChanges.h"
#include "AppAsk.h"
#include "RppExport.h"
#include "HostText.h"
#include "LineUp.h"
#include "Timeline.h"
#include "SetCollect.h"
#include "SongLevels.h"
#include <thread>
#include "DemoSet.h"

namespace sl::app
{

//==============================================================================
/** Makes the spoken cues that aren't there yet with the computer's own voice, one after the other. */
/** one .. eight: the count, said quicker than the rest. */
static bool isCountWord (const juce::String& stem)
{
    return juce::StringArray { "one", "two", "three", "four", "five", "six", "seven", "eight" }.contains (stem.toLowerCase());
}

struct AppSession::VoiceThread final : juce::Thread
{
    VoiceThread (juce::File f, std::vector<CueWord> w, juce::String v) : juce::Thread ("Hedron voice"), folder (std::move (f)), words (std::move (w)), voice (std::move (v)) {}
    ~VoiceThread() override { stopThread (4000); }

    static bool has (const juce::File& folder, const juce::String& stem)
    {
        for (auto* ext : { ".wav", ".aiff", ".aif", ".mp3", ".flac", ".ogg" })
            if (folder.getChildFile (stem + ext).existsAsFile()) return true;
        return false;
    }

    void run() override
    {
        folder.createDirectory();
        for (const auto& w : words)
        {
            if (threadShouldExit()) return;
            if (has (folder, w.stem)) continue;
            juce::StringArray args;
            juce::File out;
           #if JUCE_MAC
            out = folder.getChildFile (w.stem + ".aiff");
            args = { "/usr/bin/say", "-o", out.getFullPathName() };
            if (voice.isNotEmpty()) { args.add ("-v"); args.add (voice); }
            if (isCountWord (w.stem)) { args.add ("-r"); args.add ("320"); }   // quick, so a count fits between the beats
            args.add (w.text);
           #elif JUCE_WINDOWS
            out = folder.getChildFile (w.stem + ".wav");
            auto quote = [] (const juce::String& s) { return "'" + s.replace ("'", "''") + "'"; };
            juce::String script = "Add-Type -AssemblyName System.Speech; $s = New-Object System.Speech.Synthesis.SpeechSynthesizer; ";
            if (voice.isNotEmpty()) script << "$s.SelectVoice(" << quote (voice) << "); ";
            if (isCountWord (w.stem)) script << "$s.Rate = 5; ";
            script << "$s.SetOutputToWaveFile(" << quote (out.getFullPathName()) << "); $s.Speak(" << quote (w.text) << "); $s.Dispose()";
            args = { "powershell", "-NoProfile", "-NonInteractive", "-Command", script };
           #else
            out = folder.getChildFile (w.stem + ".wav");
            const bool ng = juce::File ("/usr/bin/espeak-ng").existsAsFile() || juce::File ("/usr/local/bin/espeak-ng").existsAsFile();
            const bool old = juce::File ("/usr/bin/espeak").existsAsFile() || juce::File ("/usr/local/bin/espeak").existsAsFile();
            if (! ng && ! old) { problem = "This computer has no voice: install espeak-ng, or put your own recordings in the cue folder."; return; }
            args = { ng ? "espeak-ng" : "espeak", "-w", out.getFullPathName() };
            if (isCountWord (w.stem)) { args.add ("-s"); args.add ("280"); }
            if (voice.isNotEmpty()) { args.add ("-v"); args.add (voice); }
            args.add (w.text);
           #endif
            juce::ChildProcess p;
            if (! p.start (args) || ! p.waitForProcessToFinish (20000) || ! out.existsAsFile() || out.getSize() < 100)
            {
                p.kill();
                out.deleteFile();
                failed.add (w.stem);
            }
            else
                ++made;
        }
    }

    juce::File folder;
    std::vector<CueWord> words;
    juce::String voice, problem;
    juce::StringArray failed;
    int made = 0;
};

//==============================================================================
/** Asks the system which voices it has (a child process: `say` on the Mac, PowerShell on Windows), away from the
    message thread so the window never waits for it. */
struct AppSession::VoiceListThread final : juce::Thread
{
    explicit VoiceListThread (juce::WeakReference<AppSession> s) : juce::Thread ("Hedron voices"), session (std::move (s)) {}
    ~VoiceListThread() override
    {
        signalThreadShouldExit();
        process.kill();   // Hedron is closing: the read below comes back at once
        stopThread (3000);
    }

    /** The process's output (read as it comes: a long list mustn't fill the pipe and stall the process). */
    juce::String ask (const juce::StringArray& args)
    {
        if (! process.start (args)) return {};
        juce::MemoryOutputStream text;
        char buffer[4096];
        for (;;)
        {
            const int n = process.readProcessOutput (buffer, (int) sizeof (buffer));
            if (n <= 0 || threadShouldExit()) break;
            text.write (buffer, (size_t) n);
        }
        return text.toString();
    }
    juce::ChildProcess process;

    void run() override
    {
        juce::StringArray found;
       #if JUCE_MAC
        for (const auto& line : juce::StringArray::fromLines (ask ({ "/usr/bin/say", "-v", "?" })))
        {
            // "Anna                de_DE    # Hallo! ..." : the name is everything before the language
            const auto head = line.upToFirstOccurrenceOf ("#", false, false).trimEnd();
            const auto name = head.upToLastOccurrenceOf (" ", false, false).trim();
            if (name.isNotEmpty()) found.add (name);
        }
       #elif JUCE_WINDOWS
        for (const auto& line : juce::StringArray::fromLines (ask ({ "powershell", "-NoProfile", "-NonInteractive", "-Command",
                                                                    "Add-Type -AssemblyName System.Speech; (New-Object System.Speech.Synthesis.SpeechSynthesizer).GetInstalledVoices() | ForEach-Object { $_.VoiceInfo.Name }" })))
            if (line.trim().isNotEmpty()) found.add (line.trim());
       #endif
        if (threadShouldExit()) return;
        juce::MessageManager::callAsync ([weak = session, found]
        {
            if (weak == nullptr) return;
            weak->voiceList = found;
            weak->voiceListRead = true;
            weak->sendChangeMessage();
        });
    }

    juce::WeakReference<AppSession> session;
};

//==============================================================================
/** Writes the autosave's file away from the message thread (an SD card can take its time): the window, and Stage
    mode with it, never waits for the disk. The text was made on the message thread. */
struct AppSession::SaveThread final : juce::Thread
{
    SaveThread (juce::File f, juce::String t) : juce::Thread ("Hedron autosave"), file (std::move (f)), text (std::move (t)) {}
    ~SaveThread() override { waitForThreadToExit (-1); }   // a write is never cut off halfway
    void run() override
    {
        juce::String error;
        ok = writeSetText (text, file, error, false);
    }
    const juce::File file;
    const juce::String text;
    bool ok = false;                               // read once the thread is done
};

//==============================================================================
namespace
{
/** The light show as text, for telling whether it changed since it was saved. Where a part starts isn't part of
    that: the light engine learns it from the part's note whenever the note is heard, so playing a song whose parts
    come more than once (or whose saved times were stale, as in sets from REAPER) left the set "changed" after every
    run-through, and closing asked to save. A real change to a part's place also changes the Hedron track, which the
    set counts. */
juce::String showTextForChanges (Show copy)
{
    for (auto& song : copy.songs) for (auto& part : song.parts) part.seconds = -1.0;
    // which rig plays isn't a change to the set (each place picks its own): compared as if the first one did
    if (copy.activeRig != 0) copy.useRig (0);
    return juce::JSON::toString (copy.toVar(), true);
}
}

struct AppSession::DirtyCheck final : juce::Thread
{
    DirtyCheck (Show s, juce::String saved, int r, juce::WeakReference<AppSession> o)
        : juce::Thread ("Hedron changes check"), show (std::move (s)), savedText (std::move (saved)), round (r), owner (std::move (o)) {}
    ~DirtyCheck() override { waitForThreadToExit (-1); }
    void run() override
    {
        changed = showTextForChanges (std::move (show)) != savedText;
        juce::MessageManager::callAsync ([o = owner] { if (auto* s = o.get()) s->dirtyCheckDone(); });
    }
    Show show;
    const juce::String savedText;
    const int round;
    const juce::WeakReference<AppSession> owner;
    bool changed = false;                          // read once the thread is done
};

//==============================================================================
/** Save as's copying (or the zip's packing), away from the window: the set's files into the new folder, each piece
    of a file at a time, so it can be stopped. The set file itself is written by the session once it's done. */
struct AppSession::CollectThread final : juce::Thread
{
    bool song = false;   // a song file (exportSong), not the set
    CollectThread (ShowSet s, juce::File target, juce::File z)
        : juce::Thread ("Hedron save as"), set (std::move (s)), setFile (std::move (target)), zip (std::move (z)) {}
    ~CollectThread() override { signalThreadShouldExit(); waitForThreadToExit (-1); }   // a stopped copy cleans up after itself

    void run() override
    {
        plan = planCollect (set, setFile, zip == juce::File());
        {
            const juce::SpinLock::ScopedLockType l (lock);
            now = { 0, (int) plan.copies.size(), 0, plan.totalBytes };
        }
        const int pace = scriptedFiles().copyPaceMs;   // (the scripted click-through: slow enough to stop it)
        auto go = [this] { return ! threadShouldExit(); };
        auto progress = [this, pace] (const CollectProgress& p)
        {
            {
                const juce::SpinLock::ScopedLockType l (lock);
                now = p;
            }
            if (pace > 0 && p.bytes > 0) wait (pace);
        };
        if (zip != juce::File())
        {
            auto copy = set;
            relinkCollected (copy, plan);
            ok = writeCollectedZip (plan, setToText (copy), zip, go, progress, error);
        }
        else
            ok = copyCollected (plan, go, progress, error, &written);
        stopped = ! ok && error.isEmpty();
    }

    CollectProgress progressNow() const
    {
        const juce::SpinLock::ScopedLockType l (lock);
        return now;
    }

    const ShowSet set;                             // as it was when Save as was asked for (for the plan)
    const juce::File setFile, zip;
    // read once the thread is done
    CollectPlan plan;
    juce::StringArray written;
    juce::String error;
    bool ok = false, stopped = false;

private:
    mutable juce::SpinLock lock;
    CollectProgress now;
};

//==============================================================================
AppSession::AppSession (HedronProcessor& p) : processor (p)
{
    formats.registerBasicFormats();
    doc.onChanged = [this] (const ShowSet&) { pushSet(); };
    host.onSave = [this] { save(); };
    host.onUndo = [this] (bool again) { if (again) redo(); else undo(); };
    host.sendMidi = [this] (const juce::String& device, const std::vector<juce::MidiMessage>& m) { return engine.sendNow (device, m); };
    processor.getReaper().attachApp (&host);
    sl::appAddSong() = [safe = juce::WeakReference<AppSession> (this)] { if (safe != nullptr) safe->addSongFromFiles(); };
    doc.addChangeListener (this);
    engine.addChangeListener (this);
    processor.addChangeListener (this);
    engine.onControl = [this] (Control c) { control (c); };
    followTimer.fn = [this] { followPlace(); };
    collectTimer.fn = [this] { if (collector != nullptr && ! collector->isThreadRunning()) finishCollect(); };
    processor.rehearsalLights.store (settings.file().getBoolValue ("rehearsalLights", false));
}

bool AppSession::makingVoices() const { return voiceThread != nullptr && voiceThread->isThreadRunning(); }

AppSession::~AppSession()
{
    stopTimer();
    collectTimer.stopTimer();
    collector.reset();   // (stopped: it removes what it copied)
    finishAutosave (true);
    voiceLister.reset();
    lineUpper.reset();
    replacer.reset();
    copiers.clear();
    voiceThread.reset();
    roleVoiceThread.reset();
    dirtyCheck.reset();
    processor.removeChangeListener (this);
    engine.removeChangeListener (this);
    doc.removeChangeListener (this);
    sl::appAddSong() = nullptr;
    processor.getReaper().attachApp (nullptr);
    settings.flush();
}

void AppSession::start()
{
    drums.start();
    engine.start();
    player.setLayout (layout());
    engine.setDrums (set(), layout());
    followMixer();
    followRig();
    followTrims (true);

    juce::File last;
    for (const auto& path : settings.recentSets())
        if (juce::File (path).existsAsFile()) { last = juce::File (path); break; }
    replaceSet (emptySet(), false);
    if (last != juce::File()) openSetFile (last);

    // a set that was never saved (a new one, or one just brought over from REAPER) when Hedron or the computer went
    // down: its copy has no saved set to be offered with, so it's offered here
    const juce::File kept (settings.file().getValue ("lastAutosave"));
    if (kept.existsAsFile() && (last == juce::File() || kept != juce::File (last.getFullPathName() + ".autosave")))
    {
        const auto target = kept.getFullPathName().upToLastOccurrenceOf (".autosave", false, false);
        if (! juce::File (target).existsAsFile())   // (a saved set's copy is offered when that set is opened)
            Boxes::ask (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                              .withTitle ("A set that wasn't saved")
                                              .withMessage ("Hedron kept a copy of \"" + juce::File (target).getFileNameWithoutExtension() + "\" from "
                                                            + kept.getLastModificationTime().toString (true, true, false, true)
                                                            + ". It was never saved as a set. Open that copy?")
                                              .withButton ("Open the copy", 1).withButton ("Throw it away", 2).withButton ("Later", 0),
                                          [safe = juce::WeakReference<AppSession> (this), kept, target] (int result)
            {
                if (safe == nullptr) return;
                if (result == 2) { kept.deleteFile(); safe->settings.file().removeValue ("lastAutosave"); return; }
                if (result != 1) return;
                ShowSet s;
                juce::String error;
                if (! loadSet (kept, s, error))
                {
                    Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't open the copy", error);
                    return;
                }
                // a new set has no file yet; one from REAPER keeps the place it will be saved to (its paths count from there)
                s.file = kept.getParentDirectory() == AppSettings::voiceFolder().getParentDirectory() ? juce::File() : juce::File (target);
                safe->lastReport.clear();
                safe->replaceSet (std::move (s), true);
                safe->doc.markUnsaved();   // it still has to be saved
            });
    }
    readVoices();   // (on a thread: the Voice... menu has them when it's asked for)
    makeRoleVoices();   // "click", "cues", "song", "samples" for the places' Test buttons
    startTimer (1000);
    processor.brightnessLimit.store (layout().lightLimit);
    refreshAway();
    if (placeAway().isNotEmpty()) followTimer.startTimer (250);   // the place's interface isn't the open one: when it comes
    updateInputs();
}

void AppSession::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &engine)
    {
        player.setLayout (layout());   // another interface: the layout that fits it
        engine.setDrums (set(), layout());
        // an interface was plugged in: offer the place that knows it (or ask which place this is). Not a Helix, a
        // MIDI device the set uses, or anything with fewer than two outputs (app::worthOffering).
        if (const auto came = engine.takeArrivedInterface(); came.isNotEmpty())
        {
            const auto type = came.upToFirstOccurrenceOf ("|", false, false), name = came.fromFirstOccurrenceOf ("|", false, false);
            auto midi = midiDevicesOf (set());
            midi.add (engine.lightsDevice());
            midi.add (engine.controlMap().input);
            midi.addArray (engine.padInputs());
            // (by its name first: a Helix isn't even asked for its outputs)
            if (worthOffering (name, -1, midi) && worthOffering (name, engine.interfaceOutputs (type, name), midi))
            {
                offer.type = type;
                offer.name = name;
            }
        }
        if (offer.name.isNotEmpty())
        {
            offer.place = placeForInterface (layouts(), offer.name);
            // unplugged again, or it is the one in use now, or the place in use is waiting for it (followPlace
            // opens it): nothing to offer
            if (! engine.hasInterface (offer.type, offer.name) || engine.deviceName() == offer.name
                || (placeChosen() && layout().deviceName == offer.name))
                offer = {};
        }
        followPlace();
        refreshAway();
    }
    if (source == &processor)
    {
        // a light show that came in (imported, loaded): the place's own rig of it plays
        if (const int pv = processor.getPatchVersion(); pv != rigPatchSeen) { rigPatchSeen = pv; followRig(); }
        player.setFirstPadNote (processor.readShow ([] (const Show& s) { return s.midiIn.flashFirstNote; }));
        syncLightsLead();
        checkShowLater();   // (the light show may have changed: the star follows in a moment)
    }
    sendChangeMessage();
}

void AppSession::syncLightsLead()
{
    // Light timing below zero: the lights lead the sound. In REAPER the plugin reports that much latency and REAPER
    // sends it the song ahead; here the player does the same for the Hedron track and the engine's play head.
    player.setLightsLead (juce::jmax (0.0, -(double) processor.getLightDelay()) * 0.001);

    // What Hedron sends to the lights itself (the Open DMX cable, a MIDI device of its own, Art-Net, sACN) leaves when the audio
    // callback runs, the sound only comes out one buffer and the interface's latency later: those frames wait that
    // long. The lights' MIDI the app sends itself ("MIDI out of plugin") is timed with the audio already. Without
    // sound there is nothing to wait for.
    const auto mode = processor.readShow ([] (const Show& s) { return s.output.mode; });
    const bool direct = mode == OutputMode::OpenDmx || mode == OutputMode::MidiDevice || mode == OutputMode::ArtNet || mode == OutputMode::Sacn
                      || mode == OutputMode::UsbPro;
    const float lag = direct && engine.soundRunning() ? (float) (host.outputLatency.load() * 1000.0) : 0.0f;
    if (std::abs (lag - processor.getOutputLag()) > 0.05f) processor.setOutputLag (lag);
}

void AppSession::dragEdit (bool first, const juce::String& what, const std::function<void (ShowSet&)>& fn)
{
    if (first) dragSteps = 0;
    if (dragSteps++ > 0) doc.undo();   // the step before of the same drag: this one replaces it
    doc.edit (what, fn);
}

// one history for the Set tab's changes and the Timeline tab's (ReaperBridge::undoInOrder)
void AppSession::undo() { afterUndo ([this] { processor.getReaper().undoInOrder (false); }); }
void AppSession::redo() { afterUndo ([this] { processor.getReaper().undoInOrder (true); }); }

void AppSession::afterUndo (const std::function<void()>& step)
{
    // The cursor stays with the song it was in: a song move that is undone takes the cursor back with the song
    // (it stood where the song had been, and PLAY started whatever was there now).
    const bool still = ! isPlaying();
    const auto before = songsOf (set());
    const double at = position();
    const int song = songAt (before, at);
    step();
    if (! still || song < 0) return;
    const auto after = songsOf (set());
    auto count = [] (const std::vector<SongInfo>& songs, const juce::String& name)
    {
        return std::count_if (songs.begin(), songs.end(), [&] (const SongInfo& s) { return s.name == name; });
    };
    const auto& was = before[(size_t) song];
    if (count (before, was.name) != 1 || count (after, was.name) != 1) return;
    for (const auto& now : after)
        if (now.name == was.name)
        {
            const double to = now.start + juce::jlimit (0.0, juce::jmax (0.0, now.end - now.start), at - was.start);
            if (std::abs (to - at) > 1.0e-6) seek (to);
            break;
        }
}

//==============================================================================
int AppSession::layoutIndex()
{
    const auto all = layouts();
    const auto name = settings.layoutName();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == name) return (int) i;
    // nothing picked yet (or a place that was deleted): everything on 1/2 until the user says where they are
    return startLayout (all, juce::jmax (2, engine.numOutputs()));
}

OutputLayout AppSession::layout()
{
    const auto all = layouts();
    const int i = layoutIndex();
    return juce::isPositiveAndBelow (i, (int) all.size()) ? all[(size_t) i] : OutputLayout { "Home", {} };
}

bool AppSession::placeChosen()
{
    const auto all = layouts();
    if (all.size() == 1) return true;   // there's only one place to be (a new user's Home)
    const auto name = settings.layoutName();
    if (name.isEmpty()) return false;
    for (const auto& l : all) if (l.name == name) return true;
    return false;
}

void AppSession::chooseLayout (const juce::String& name)
{
    engine.lookNow();   // (not while playing: then it goes by the last look)
    juce::String type, device;
    for (const auto& l : layouts())
        if (l.name == name) { type = l.deviceType; device = l.deviceName; }
    if (placeSwitch (device, engine.deviceName(), engine.hasInterface (type, device), isPlaying()) != PlaceSwitch::Ask)
    {
        setPlace (name);
        return;
    }
    // mid-song: the interface is closed and another one opened, the sound is gone for that long
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("The set is playing")
                                      .withMessage ("Switching to " + name + " changes the interface (to \"" + device + "\"): the sound stops for a moment.")
                                      .withButton ("Switch now", 1).withButton ("After this song", 2).withButton ("Cancel", 0),
                                  [safe = juce::WeakReference<AppSession> (this), name] (int result)
    {
        if (safe == nullptr) return;
        if (result == 1) safe->setPlace (name);
        else if (result == 2 && safe->isPlaying())
        {
            safe->pendingPlace = name;
            safe->followTimer.startTimer (250);
        }
        else if (result == 2) safe->setPlace (name);   // (it stopped while the question was up)
        safe->sendChangeMessage();   // (cancelled: the place's box shows the place in use again)
    });
    sendChangeMessage();
}

void AppSession::setPlace (const juce::String& name)
{
    pendingPlace.clear();
    followFailed.clear();
    followTries = 0;
    settings.setLayoutName (name);
    processor.brightnessLimit.store (layout().lightLimit);   // the place's own brightness limit
    applyPlaceInterface();
    player.setLayout (layout());
    engine.setDrums (set(), layout());
    updateInputs();
    acknowledged.clear();
    refreshAway();
    if (placeAway().isNotEmpty()) followTimer.startTimer (250);
    followMixer();
    followRig();
    followTrims (false);   // the place's brightness trims (100 % where it has none)
    sendChangeMessage();
}

void AppSession::refreshAway()
{
    awayNow = placeChosen() ? placeAwayLine (layout().deviceName, engine.deviceName()) : juce::String();
}

void AppSession::followPlace()
{
    if (isPlaying()) return;
    if (pendingPlace.isNotEmpty())
    {
        // "After this song": the set stands still now (it waits for PLAY, or was stopped)
        const auto name = pendingPlace;
        pendingPlace.clear();
        bool there = false;
        for (const auto& l : layouts()) there = there || l.name == name;
        if (there) setPlace (name);
        return;
    }
    if (! placeChosen()) { followTimer.stopTimer(); return; }
    const auto place = layout();
    if (place.deviceName.isEmpty() || place.deviceName == engine.deviceName()) { followTimer.stopTimer(); return; }
    if (! engine.hasInterface (place.deviceType, place.deviceName)) { followFailed.clear(); followTries = 0; return; }
    // the place's interface is there (it was plugged in, or the song is over): open it. One that doesn't open is
    // tried again after 10 seconds, three times in all (a try can take the open interface away for a moment);
    // after that when it was unplugged and plugged in again, or the place is picked again.
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (followFailed == place.deviceName && (followTries >= 3 || now - followFailedMs < 10000.0)) return;
    const auto error = engine.useDevice (place.deviceType, place.deviceName);
    if (error.isEmpty() && engine.deviceName() == place.deviceName)
    {
        followFailed.clear();
        followTimer.stopTimer();
        player.setLayout (layout());
        engine.setDrums (set(), layout());
        acknowledged.clear();
    }
    else
    {
        followFailed = place.deviceName;
        followFailedMs = now;
        ++followTries;
    }
    refreshAway();
    sendChangeMessage();
}

void AppSession::applyPlaceInterface()
{
    if (! placeChosen()) return;
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    auto& place = all[(size_t) at];
    if (place.deviceName.isNotEmpty())
    {
        switch (placeSwitch (place.deviceName, engine.deviceName(), engine.hasInterface (place.deviceType, place.deviceName), false))
        {
            case PlaceSwitch::RoutingOnly:
                engine.keepCurrentDevice();   // (it may have been standing in for the interface of the place before)
                break;
            case PlaceSwitch::OpenNow:
            case PlaceSwitch::Ask:            // (asked and answered, see chooseLayout)
                if (engine.useDevice (place.deviceType, place.deviceName).isNotEmpty())
                {
                    followFailed = place.deviceName;
                    followFailedMs = juce::Time::getMillisecondCounterHiRes();
                    followTries = 1;
                }
                break;
            case PlaceSwitch::Away:           // the open interface keeps playing; followPlace switches when it's there
                break;
        }
        return;
    }
    // a place without an interface yet remembers the one that's open, if the place fits on it
    if (! engine.isOpen() || outputsNeeded (place) > engine.numOutputs()) return;
    place.deviceType = engine.deviceType();
    place.deviceName = engine.deviceName();
    settings.setLayouts (all);
    engine.keepCurrentDevice();   // (it may have been standing in for the interface of the place before)
}

juce::String AppSession::useInterface (const juce::String& type, const juce::String& name)
{
    const auto error = engine.useDevice (type, name);
    if (error.isEmpty() && engine.deviceName() == name) rememberInterfaceHere (true);
    return error;
}

void AppSession::rememberInterfaceHere (bool remember)
{
    if (! placeChosen()) return;
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    all[(size_t) at].deviceType = remember ? engine.deviceType() : juce::String();
    all[(size_t) at].deviceName = remember ? engine.deviceName() : juce::String();
    settings.setLayouts (all);
    if (remember) engine.keepCurrentDevice();
    refreshAway();
    sendChangeMessage();
}

void AppSession::dismissOffer()
{
    offer = {};
    sendChangeMessage();
}

void AppSession::acceptOffer (const juce::String& place)
{
    const auto taken = offer;
    offer = {};
    auto all = layouts();
    for (auto& l : all)
        if (l.name == place) { l.deviceType = taken.type; l.deviceName = taken.name; }
    settings.setLayouts (all);
    chooseLayout (place);
}

juce::String AppSession::newPlace()
{
    auto all = layouts();
    auto copy = layout();
    juce::String base = "New place", n = base;
    for (int i = 2; std::any_of (all.begin(), all.end(), [&n] (const OutputLayout& l) { return l.name == n; }); ++i) n = base + " " + juce::String (i);
    copy.name = n;
    copy.deviceType.clear();
    copy.deviceName.clear();
    copy.mixer = {};   // (another room: its own mixer, if any)
    copy.trims = neutralTrims();   // (and its own brightness trims, once set there)
    copy.hasTrims = false;
    copy.drumInput.clear();        // (and its own drum outputs)
    copy.drumOutputs.clear();
    all.push_back (copy);
    settings.setLayouts (all);
    return n;
}

void AppSession::saveLayouts (const std::vector<OutputLayout>& edited, const juce::String& current)
{
    // (the place editor saves as the user types: what goes where changes, the interface isn't switched here)
    // A place's mixer is the Mixer tab's: the editor's copy may be older than what the Mixer tab set meanwhile.
    auto all = edited;
    const auto before = layouts();
    // (the same for its light rig: the Lights tab's)
    for (auto& l : all)
        for (const auto& b : before)
            if (b.name == l.name) { l.mixer = b.mixer; l.rig = b.rig; l.drumInput = b.drumInput; l.drumOutputs = b.drumOutputs; }
    settings.setLayouts (all);
    settings.setLayoutName (current);
    player.setLayout (layout());
    engine.setDrums (set(), layout());
    updateInputs();
    acknowledged.clear();
    refreshAway();
    followMixer();
    followRig();
    followTrims (false);
    sendChangeMessage();
}

void AppSession::followMixer() { mixer.use (layout().mixer); }

void AppSession::followTrims (bool adopt)
{
    auto all = layouts();
    const int at = layoutIndex();
    const auto showTrims = processor.readShow ([] (const Show& sh) { return sh.trims; });
    if (! juce::isPositiveAndBelow (at, (int) all.size()))
        return;
    auto& place = all[(size_t) at];
    if (! place.hasTrims && adopt && ! isNeutral (showTrims))
    {
        // a set (or a plugin show) brought trims to a place that has none of its own yet: they are its own now
        place.trims = showTrims;
        place.hasTrims = true;
        settings.setLayouts (all);
        return;
    }
    const auto wanted = place.hasTrims ? place.trims : neutralTrims();
    if (wanted != showTrims)
        processor.editShow ([wanted] (Show& sh) { sh.trims = wanted; });
}

void AppSession::setPlaceTrims (const Trims& t)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].hasTrims && all[(size_t) at].trims == t) return;
    all[(size_t) at].trims = t;
    all[(size_t) at].hasTrims = true;
    settings.setLayouts (all);
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
}

void AppSession::followRig()
{
    const auto wanted = layout().rig;
    const int at = processor.readShow ([&wanted] (const Show& sh) { return rigForPlace (sh, wanted); });
    if (processor.readShow ([] (const Show& sh) { return sh.activeRig; }) == at) return;
    // the other rig's lights, the factory looks and My looks built for them
    processor.editShow ([at] (Show& sh) { sh.useRig (at); }, true);
}

juce::String AppSession::placeRigMissing()
{
    juce::String missing;
    const auto wanted = layout().rig;
    processor.readShow ([&] (const Show& sh) { return rigForPlace (sh, wanted, &missing); });
    return missing;
}

void AppSession::setPlaceRig (const juce::String& rig)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].rig != rig)
    {
        all[(size_t) at].rig = rig;
        settings.setLayouts (all);
    }
    // (a place that wasn't picked yet is picked by giving it a rig)
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    followRig();
    acknowledged.clear();
    sendChangeMessage();
}

void AppSession::placesRigRenamed (const juce::String& from, const juce::String& to)
{
    if (from.isEmpty()) return;
    auto all = layouts();
    bool changed = false;
    for (auto& l : all)
        if (l.rig == from) { l.rig = to; changed = true; }
    if (changed) settings.setLayouts (all);
    followRig();
    sendChangeMessage();
}

void AppSession::setPlaceDrumInput (const juce::String& input)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    all[(size_t) at].drumInput = input;
    settings.setLayouts (all);
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    engine.setDrums (set(), layout());
    sendChangeMessage();
}

void AppSession::setPlaceDrumOutputs (const juce::String& drum, const std::vector<TrackOutput>& outs)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    auto& list = all[(size_t) at].drumOutputs;
    auto found = std::find_if (list.begin(), list.end(), [&drum] (const DrumOutput& d) { return d.drum == drum; });
    if (found == list.end()) list.push_back ({ drum, outs });
    else found->outputs = outs;
    settings.setLayouts (all);
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    engine.setDrums (set(), layout());
    sendChangeMessage();
}

void AppSession::setPlaceMixer (const PlaceMixer& m)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].mixer != m)
    {
        all[(size_t) at].mixer = m;
        settings.setLayouts (all);
    }
    // (a place that wasn't picked yet is picked by giving it a mixer)
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    followMixer();
    sendChangeMessage();
}

std::vector<int> AppSession::inEarMixes()
{
    const auto m = placeMixer();
    std::vector<int> buses;
    if (! m.isSet()) return buses;
    for (int b = 1; b <= deskBuses (deskKindOf (m.model)); ++b)
        if (std::find (m.notInEars.begin(), m.notInEars.end(), b) == m.notInEars.end()) buses.push_back (b);
    return buses;
}

void AppSession::setOutputNames (const OutputNames& n)
{
    settings.setOutputNames (engine.deviceName(), n);
    sendChangeMessage();
}

//==============================================================================
juce::String AppSession::setName() const
{
    return set().file == juce::File() ? juce::String ("New set") : set().file.getFileNameWithoutExtension();
}

juce::String AppSession::showJson (bool withState) const
{
    if (withState)
    {
        juce::MemoryBlock block;
        processor.getStateInformation (block);
        return juce::MemoryInputStream (block, false).readString();
    }
    return showTextForChanges (processor.readShow ([] (const Show& s) { return s; }));
}

bool AppSession::isDirty()
{
    if (doc.isDirty()) return true;
    if (showBaselinePending) return false;
    showChangedSeen = showJson (false) != savedShow;   // (what's on screen catches up too)
    return showChangedSeen;
}

bool AppSession::looksDirty() const
{
    return doc.isDirty() || (! showBaselinePending && showChangedSeen);
}

void AppSession::setSavedShow (juce::String text)
{
    savedShow = std::move (text);
    ++savedShowRound;
    showChangedSeen = false;
    showBaselinePending = false;
}

void AppSession::checkShowLater()
{
    if (showBaselinePending) return;
    if (dirtyCheck != nullptr) { dirtyCheckAgain = true; return; }   // (one at a time; the next starts when it's done)
    dirtyCheckAgain = false;
    // a copy under the lock here (quick), the text and the comparison on the check's own thread
    dirtyCheck = std::make_unique<DirtyCheck> (processor.readShow ([] (const Show& s) { return s; }), savedShow, savedShowRound, this);
    dirtyCheck->startThread (juce::Thread::Priority::low);
}

void AppSession::dirtyCheckDone()
{
    if (dirtyCheck == nullptr || dirtyCheck->isThreadRunning()) return;
    const bool counts = dirtyCheck->round == savedShowRound, changed = dirtyCheck->changed;
    dirtyCheck.reset();
    if (counts && changed != showChangedSeen)
    {
        showChangedSeen = changed;
        sendChangeMessage();
    }
    if (dirtyCheckAgain) checkShowLater();
}

juce::String AppSession::showChange() const
{
    if (showBaselinePending) return {};
    const auto now = showJson (false);
    if (now == savedShow) return {};
    int i = 0;
    for (auto a = now.getCharPointer(), b = savedShow.getCharPointer(); ! a.isEmpty() && ! b.isEmpty() && *a == *b; ++a, ++b) ++i;
    return "..." + savedShow.substring (juce::jmax (0, i - 70), i) + "[" + savedShow.substring (i, i + 30) + " -> " + now.substring (i, i + 30) + "]";
}

ShowSet AppSession::withShow() const
{
    auto s = set();
    s.show = showJson (true);
    return s;
}

void AppSession::pushSet()
{
    // the player gets the set with the voice folder filled in (an empty one means the app's own)
    auto s = set();
    if (s.cues.folder.isEmpty()) s.cues.folder = voiceFolder().getFullPathName();
    player.setSet (s);
    engine.setSet (set());
    engine.setDrums (set(), layout());
    if (engine.recorder.armed()) engine.recorder.setSet (set());
    voiceCountdown = 2;
}

void AppSession::replaceSet (ShowSet s, bool loadShow)
{
    const auto show = s.show;
    if (processor.getReaper().isApp()) processor.getReaper().stop();
    importedFrom = juce::File();
    doc.replace (std::move (s));
    if (loadShow && show.isNotEmpty())
    {
        juce::MemoryOutputStream out;
        out.writeString (show);
        processor.setStateInformation (out.getData(), (int) out.getDataSize());
    }
    player.setFirstPadNote (processor.readShow ([] (const Show& sh) { return sh.midiIn.flashFirstNote; }));
    followRig();                  // (the place's own light rig, before the "saved" state is taken)
    followTrims (true);           // (and its trims: the set's own, for a place that has none yet)
    processor.getReaper().seek (0.0);
    // before the first song (the doors are open): the between-songs look, or dark, as the set says
    processor.standStill.set (set().darkBeforeFirstSong ? StandStill::Mode::Dark : StandStill::Mode::Between);
    showBaselinePending = true;   // taken in a moment, once the setlist has followed the set's songs
    ticks = 0;
    loadingTicks = 2;             // a new set: "still reading" shows at once (after an edit only if it takes a while)
    acknowledged.clear();
    voiceFailed.clear();
    sendChangeMessage();
}

void AppSession::newSet()
{
    askToSave ([this]
    {
        lastReport.clear();
        // the light show keeps the rig, the looks and the pads, but not the last set's songs and their parts: they
        // aren't this set's (in REAPER a song may stay without its region; in the app every song is one of the set's)
        processor.editShow ([] (Show& sh) { sh.songs.clear(); });
        processor.setSongPointer (0, -1);
        replaceSet (emptySet(), false);
    });
}

void AppSession::openSet()
{
    askToSave ([this]
    {
        pickFiles (chooser, "Open a set", set().file != juce::File() ? set().file.getParentDirectory()
                                                                        : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedronset",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
               [this] (const juce::Array<juce::File>& picked)
        {
            if (picked.getFirst().exists()) openSetFile (picked.getFirst());   // (a set folder too)
        });
    });
}

juce::File AppSession::autosaveFile() const
{
    if (set().file != juce::File()) return juce::File (set().file.getFullPathName() + ".autosave");
    return AppSettings::voiceFolder().getSiblingFile ("Unsaved set.hedronset.autosave");
}

void AppSession::openSetFile (const juce::File& picked)
{
    // a set folder (Save as makes them): the set in it
    auto file = picked;
    if (picked.isDirectory())
    {
        file = setInFolder (picked);
        if (file == juce::File())
        {
            Boxes::say (juce::MessageBoxIconType::WarningIcon, "No set in that folder",
                                                    "\"" + picked.getFileName() + "\" has no Hedron set (.hedronset) in it.");
            return;
        }
    }
    auto load = [this, file] (const juce::File& from, bool restored)
    {
        ShowSet s;
        juce::String error;
        if (! loadSet (from, s, error))
        {
            Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't open the set", error);
            return;
        }
        s.file = file;
        lastReport.clear();
        replaceSet (std::move (s), true);
        if (restored) doc.markUnsaved();   // it still has to be saved
        settings.addRecentSet (file);
    };

    // changes that were never saved (the computer or Hedron went down)?
    const juce::File autosave (file.getFullPathName() + ".autosave");
    if (autosave.existsAsFile() && autosave.getLastModificationTime() > file.getLastModificationTime())
    {
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Changes that weren't saved")
                                          .withMessage ("Hedron kept a copy of \"" + file.getFileNameWithoutExtension() + "\" from "
                                                        + autosave.getLastModificationTime().toString (true, true, false, true)
                                                        + ", newer than the saved set. Open that copy?")
                                          .withButton ("Open the copy", 1).withButton ("Open the saved set", 0),
                                      [load, file, autosave] (int result) { load (result == 1 ? autosave : file, result == 1); });
        return;
    }
    load (file, false);
}

void AppSession::openReaperProject()
{
    askToSave ([this]
    {
        pickFiles (chooser, "Open a REAPER project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.rpp;*.RPP",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this] (const juce::Array<juce::File>& picked)
        {
            if (picked.getFirst().existsAsFile()) importReaperFile (picked.getFirst());
        });
    });
}

namespace
{
/** A line of the REAPER import's list of what it left out, in words a musician reads: Hedron (not "the app"),
    sounds and changes (not clips and items), an effect or a volume curve said as what it does. */
juce::String importLineInWords (juce::String line)
{
    // "Track 'Click': automation (VOLENV2)" / "Track 'Samples': FX 'VST: ReaLimit (Cockos)'"
    const bool track = line.startsWith ("Track '");
    const auto name = track ? line.fromFirstOccurrenceOf ("'", false, false).upToFirstOccurrenceOf ("': ", false, false) : juce::String();
    const auto what = track ? line.fromFirstOccurrenceOf ("': ", false, false) : line;
    if (track && what.startsWith ("automation ("))
        return name + ": something changed over time in REAPER (" + (what.contains ("VOL") ? "its volume" : what.contains ("PAN") ? "its pan" : what.contains ("MUTE") ? "its mute" : "an automation curve")
               + "). In Hedron it stays as it is set.";
    if (track && what.startsWith ("FX '"))
    {
        auto fx = what.fromFirstOccurrenceOf ("'", false, false).upToLastOccurrenceOf ("'", false, false);
        if (fx.contains (": ")) fx = fx.fromFirstOccurrenceOf (": ", false, false);
        return name + ": REAPER had the effect \"" + fx + "\" on this track. Hedron plays the files as they are: it may sound louder or different.";
    }
    if (line.startsWith ("Master: FX '"))
    {
        auto fx = line.fromFirstOccurrenceOf ("'", false, false).upToLastOccurrenceOf ("'", false, false);
        if (fx.contains (": ")) fx = fx.fromFirstOccurrenceOf (": ", false, false);
        return "The master had the effect \"" + fx + "\" in REAPER. Hedron has none (its limiter only keeps the outputs from clipping).";
    }
    if (track) line = name + ": " + what;
    const char* pairs[][2] = {
        { "the app doesn't", "Hedron changes it with the speed" }, { "the app can't play", "Hedron can't play" }, { "(plays in the app)", "(it plays in Hedron)" },
        { "the app", "Hedron" }, { "clip(s)", "sound(s)" }, { "audio item(s)", "sound(s)" },
        { "MIDI item(s)", "block(s) of MIDI changes" }, { "MIDI items", "MIDI changes" }, { "MIDI event(s)", "MIDI message(s)" },
        { "click-source items", "of REAPER's own clicks" }, { "click-source item(s)", "of REAPER's own clicks" }, { "(click source, video, empty)", "(REAPER's own click, video, empty)" },
        { "item(s)", "sound(s)" }, { "Only in the count-in", "Only to count the song in" } };
    for (auto& p : pairs) line = line.replace (p[0], p[1]);
    return line;
}
}

void AppSession::importReaperFile (const juce::File& project)
{
    ShowSet s;
    RppImportReport report;
    juce::String error;
    if (! importRpp (project, s, report, error))
    {
        lastReport = "Hedron couldn't read \"" + project.getFileName() + "\": " + error;
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't open the REAPER project", error);
        sendChangeMessage();
        return;
    }

    // a set from REAPER usually has its cues recorded on a Guide track: then the app's own voice stays quiet
    bool hasGuide = false;
    for (auto& t : s.tracks)
        if (t.kind == SetTrack::Kind::Audio && guessRole (t.name) == Role::Cues && ! t.clips.empty())
        {
            hasGuide = true;
            if (! t.ownOutputs) t.role = Role::Cues;
        }
    if (hasGuide) s.cues.on = false;

    auto plural = [] (int n, const char* one, const char* many) { return juce::String (n) + " " + (n == 1 ? one : many); };
    juce::String text;
    text << "Came over from \"" << project.getFileName() << "\":\n"
         << "  " << plural (report.regions, "song (a region in REAPER)", "songs (the regions in REAPER)") << "\n"
         << "  " << plural (report.tracks, "track", "tracks") << " with " << plural (report.audioClips, "audio file", "audio files")
         << " and " << plural (report.midiItems, "block of MIDI changes", "blocks of MIDI changes") << "\n"
         << "  " << plural (report.markers, "marker", "markers") << ", " << plural (report.tempoPoints, "tempo change", "tempo changes") << "\n"
         << "  " << (report.hasShow ? "the light show from the Hedron track" : "no light show (the project has no Hedron track with a show)") << "\n";
    if (hasGuide) text << "  The Guide track has your recorded cues, so Hedron's own spoken cues are off for this set.\n";
    if (report.goOnSongs > 0)
        text << "  " << plural (report.goOnSongs, "song goes", "songs go") << " on into the next one: the project stops with stop markers, and has none after "
             << (report.goOnSongs == 1 ? "it" : "them") << " (the others wait for PLAY)\n";
    else if (report.stopMarkers > 0)
        text << "  " << plural (report.stopMarkers, "stop marker", "stop markers") << ": after each song Hedron waits for PLAY anyway\n";
    if (! report.missingFiles.empty())
    {
        text << "\nFiles the project names that aren't there (press Find missing files... on the Set tab):\n";
        for (const auto& f : report.missingFiles) text << "  " << f << "\n";
    }
    if (! report.skipped.empty())
    {
        text << "\nDone differently, or left out (Hedron plays the files as they are: listen to these at rehearsal):\n";
        for (const auto& line : report.skipped) text << "  " << importLineInWords (line) << "\n";
    }
    text << "\nThe tracks keep REAPER's names: double-click a name on the Set tab to change it. What each track is (above) decides where it plays."
         << "\nThe REAPER project isn't changed. Save the set to keep it as a Hedron set (the button under this text saves it next to the project): "
            "the audio files stay where they are, the set file is small and only points at them. Save as... makes a folder with the set "
            "and a copy of every file, to take to another computer.";
    lastReport = text;

    replaceSet (std::move (s), true);
    doc.markUnsaved();   // not saved as a set yet
    importedFrom = project;
    if (onShowReport) onShowReport();
}

juce::File AppSession::reaperExportTarget()
{
    const auto base = set().file != juce::File() ? set().file.getParentDirectory()
                                                 : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    return base.getChildFile (juce::File::createLegalFileName (setName()) + " (from Hedron).RPP");
}

bool AppSession::exportReaperProject (const juce::File& project, const juce::String& placeName, juce::String& report)
{
    RppExportOptions opt;
    opt.place = layout();
    for (const auto& l : layouts())
        if (l.name == placeName) opt.place = l;
    opt.voiceFolder = voiceFolder();
    const auto s = withShow();
    RppExportReport r;
    juce::String error;
    if (! exportRpp (s, project, opt, r, error))
    {
        report = "Hedron couldn't write the REAPER project: " + error;
        return false;
    }
    lastExport = project;

    auto plural = [] (int n, const char* one, const char* many) { return juce::String (n) + " " + (n == 1 ? one : many); };
    int waits = 0;
    const auto songs = songsOf (s);
    juce::String text;
    text << "Written: \"" << project.getFileName() << "\" in " << project.getParentDirectory().getFullPathName() << "\n"
         << "Outputs as in the place \"" << opt.place.name << "\". Open it in REAPER (it doesn't change your set).\n\n"
         << "Came over to REAPER:\n"
         << "  " << plural (r.regions, "song (a region)", "songs (the regions)") << ", in the set's order, with " << plural (r.markers, "part marker", "part markers") << "\n"
         << "  the tempo map: " << plural (r.tempoPoints, "tempo point", "tempo points") << ", with the time signatures\n";
    for (size_t i = 0; i + 1 < songs.size(); ++i)
        if (const auto* o = s.findOptions (s.markers[(size_t) songs[i].marker].number); o == nullptr || ! o->goOn) ++waits;
    text << "  Wait for PLAY: a stop marker (\"!1016\", REAPER's Transport: Stop) before the next song, " << plural (waits, "song waits", "songs wait")
         << (r.stopMarkers > waits ? ", and one at the end of the set" : "") << "; songs that go on into the next one have none\n"
         << "  " << plural (r.tracks, "track", "tracks") << " with " << plural (r.audioClips, "audio file", "audio files") << " and "
         << plural (r.midiItems, "block of MIDI changes", "blocks of MIDI changes") << " (Helix changes, the lights' notes), each track with its volume, mute and outputs\n"
         << "  " << (r.hasShow ? "the light show: the Hedron plugin on the Hedron track, with your show in it" : "no light show (the set has none)") << "\n";
    if (r.clickItems > 0)
        text << "  Hedron's metronome: REAPER's click on the track \"Metronome (Hedron)\" (" << (s.metronome.countInOnly ? "only to count the songs in" : "every beat of the set")
             << (s.metronome.accent ? ", the one higher" : ", every beat the same") << "), on the click's output\n";
    if (r.cueItems + r.beepItems > 0)
        text << "  the spoken cues and count-ins: " << plural (r.cueItems + r.beepItems, "sound", "sounds") << " on the track \"Cues\", where Hedron plays them"
             << " (the files are copied to the folder \"" << r.cueFolder.getFileName() << "\" next to the project)\n";
    if (r.padItems > 0) text << "  the sample pads' files: on a muted track at the end, to have them (REAPER has no pads)\n";

    juce::StringArray other;
    for (const auto& n : r.notes) other.add (n);
    for (const auto& l : rppExportLosses (s, opt.place))
        if (! l.startsWith ("the original song") && ! l.startsWith ("which MIDI output") && ! l.contains ("sample pad"))   // (said above)
            other.addIfNotAlreadyThere (l);
    if (! other.isEmpty())
    {
        text << "\nNot in REAPER, or done differently:\n";
        for (const auto& l : other) text << "  " << l << "\n";
    }
    text << "\nTo do in REAPER:\n";
    for (const auto& l : r.todo) text << "  " << l << "\n";
    text << "  pick your audio interface (Preferences > Audio > Device): the outputs are numbered as in \"" << opt.place.name << "\"\n"
         << "  the first time: let REAPER find the Hedron plugin (VST3) if it asks\n";
    if (! r.missingFiles.empty())
    {
        text << "\nFiles the set names that aren't there (REAPER will ask for them):\n";
        for (const auto& f : r.missingFiles) text << "  " << f << "\n";
    }
    report = text;
    return true;
}

void AppSession::saveNextToProject (std::function<void (bool)> done)
{
    if (importedFrom == juce::File()) { save (std::move (done)); return; }
    const auto target = importedFrom.getSiblingFile (importedFrom.getFileNameWithoutExtension() + ".hedronset");
    auto go = [this, target, done] { const bool ok = write (target); if (done) done (ok); };
    if (! target.existsAsFile()) { go(); return; }
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("\"" + target.getFileName() + "\" is there already")
                                      .withMessage ("A Hedron set of that name is next to the REAPER project (from an earlier time you brought it over?). "
                                                    "Replace it with this one?")
                                      .withButton ("Replace it", 1).withButton ("Cancel", 0),
                                  [go, done] (int r) { if (r == 1) go(); else if (done) done (false); });
}

bool AppSession::write (const juce::File& file, std::function<void (ShowSet&)> relink)
{
    finishAutosave (true);   // an autosave on its way to the disk first: never two writes at once, and its copy
                             // mustn't land after this save has cleared it away
    // the setlist follows the set's songs (the editor does that about once a second): now, so what is saved is
    // what it will be, and the title's star doesn't come back a moment after saving
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    auto s = withShow();
    const bool moved = file != s.file || relink != nullptr;
    if (! relink) relink = [file] (ShowSet& d) { moveSetTo (d, file); };
    if (moved) relink (s);
    juce::String error;
    if (! saveSet (s, file, error))
    {
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't save the set", error);
        return false;
    }
    const auto oldAutosave = autosaveFile();
    if (moved) doc.edit ("Save as", relink);
    doc.markSaved();
    importedFrom = juce::File();
    setSavedShow (showJson (false));
    for (const auto& copy : { oldAutosave, autosaveFile() })
    {
        copy.deleteFile();
        copy.getSiblingFile (copy.getFileName() + ".bak").deleteFile();   // (left by Hedron builds that kept one)
    }
    settings.file().removeValue ("lastAutosave");
    settings.addRecentSet (file);
    sendChangeMessage();
    return true;
}

void AppSession::save (std::function<void (bool)> done)
{
    if (set().file == juce::File()) { saveAs (std::move (done)); return; }
    const bool ok = write (set().file);
    if (done) done (ok);
}

void AppSession::saveAs (std::function<void (bool)> done)
{
    if (collecting()) { tell ("Still saving", "Hedron is still saving the set: " + collectLine(), false); if (done) done (false); return; }
    // next to the set's own folder when it is in one (a set folder), else next to the set
    auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    if (set().file != juce::File() && where.getFileName() == set().file.getFileNameWithoutExtension()) where = where.getParentDirectory();
    const auto name = set().file != juce::File() ? set().file.getFileNameWithoutExtension() : juce::String ("My set");
    pickFiles (chooser, "Save the set", where.getChildFile (name + ".hedronset"), "*.hedronset",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
               [this, done] (const juce::Array<juce::File>& picked)
    {
        const auto f = picked.getFirst();
        if (f == juce::File()) { if (done) done (false); return; }
        const auto folder = collectFolderFor (f);
        collectTo (folder.getChildFile (folder.getFileName() + ".hedronset"), {}, done);
    });
}

void AppSession::saveSetFileOnly (std::function<void (bool)> done)
{
    const auto start = set().file != juce::File() ? set().file
                                                  : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("My set.hedronset");
    pickFiles (chooser, "Save the set file only", start, "*.hedronset",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [this, done] (const juce::Array<juce::File>& picked)
    {
        auto f = picked.getFirst();
        if (f == juce::File()) { if (done) done (false); return; }
        if (! f.hasFileExtension ("hedronset")) f = f.withFileExtension ("hedronset");
        const bool ok = write (f);
        if (done) done (ok);
    });
}

void AppSession::saveAsZip()
{
    if (collecting()) { tell ("Still saving", "Hedron is still saving the set: " + collectLine(), false); return; }
    auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    if (set().file != juce::File() && where.getFileName() == set().file.getFileNameWithoutExtension()) where = where.getParentDirectory();
    const auto name = juce::File::createLegalFileName (set().file != juce::File() ? set().file.getFileNameWithoutExtension() : juce::String ("My set"));
    pickFiles (chooser, "Save as a zip to share", where.getChildFile (name + ".zip"), "*.zip",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [this] (const juce::Array<juce::File>& picked)
    {
        auto zip = picked.getFirst();
        if (zip == juce::File()) return;
        if (! zip.hasFileExtension ("zip")) zip = zip.withFileExtension ("zip");
        // the folder in the zip is named like the zip
        const auto folder = zip.getParentDirectory().getChildFile (zip.getFileNameWithoutExtension());
        collectTo (folder.getChildFile (folder.getFileName() + ".hedronset"), zip);
    });
}

void AppSession::collectTo (const juce::File& setFile, const juce::File& zip, std::function<void (bool)> done)
{
    if (collecting()) { if (done) done (false); return; }
    auto go = [safe = juce::WeakReference<AppSession> (this), setFile, zip, done]
    {
        if (safe == nullptr) return;
        auto& self = *safe;
        if (self.collecting()) { if (done) done (false); return; }
        // the setlist follows the set's songs first (as write does): the copy is of the set as it will be saved
        self.processor.editShow ([&self] (Show& sh) { followRegions (sh.songs, self.set().markers); });
        self.collector = std::make_unique<CollectThread> (self.withShow(), setFile, zip);
        self.collectDone = done;
        self.collectSaid.clear();
        self.collector->startThread (juce::Thread::Priority::low);
        self.collectTimer.startTimer (100);
        self.sendChangeMessage();
    };
    // a set of that name in the folder (not the open one): replace it?
    if (zip == juce::File() && setFile.existsAsFile() && setFile != set().file)
    {
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("\"" + setFile.getParentDirectory().getFileName() + "\" has a set already")
                                          .withMessage ("The folder " + setFile.getParentDirectory().getFullPathName() + " has the set \""
                                                        + setFile.getFileName() + "\" in it. Replace it with this set? (The audio files in it stay; "
                                                        "this set's files are copied next to them.)")
                                          .withButton ("Replace it", 1).withButton ("Cancel", 0),
                                      [go, done] (int r) { if (r == 1) go(); else if (done) done (false); });
        return;
    }
    go();
}

juce::String AppSession::collectLine() const
{
    if (collector != nullptr)
    {
        const auto p = collector->progressNow();
        if (p.files == 0 && p.total == 0 && collector->isThreadRunning()) return "Looking at the set's files...";
        return sl::collectLine (p, collector->zip != juce::File());
    }
    return collectSaidAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - collectSaidAt < 8000.0 ? collectSaid : juce::String();
}

void AppSession::stopCollect()
{
    if (collector == nullptr) return;
    collector->signalThreadShouldExit();
    collector->waitForThreadToExit (-1);   // (a piece of a file at most: a moment)
    finishCollect();
}

void AppSession::tell (const juce::String& title, const juce::String& text, bool warning)
{
    if (stageUp) { toldLater.push_back ({ title, text, warning }); return; }   // after Stage mode: never a question over the show
    Boxes::say (warning ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon, title, text);
}

void AppSession::finishCollect()
{
    collectTimer.stopTimer();
    if (collector == nullptr) return;
    collector->waitForThreadToExit (-1);
    const std::unique_ptr<CollectThread> t (std::move (collector));
    auto done = std::move (collectDone);
    collectDone = nullptr;
    const bool zip = t->zip != juce::File();
    const auto& plan = t->plan;
    auto say = [this] (const juce::String& line)
    {
        collectSaid = lastCollect = line;
        collectSaidAt = juce::Time::getMillisecondCounterHiRes();
        notice (line);   // (Stage mode says it too)
    };
    auto files = [] (int n) { return juce::String (n) + (n == 1 ? " file" : " files"); };
    juce::String missingText;
    if (! plan.missing.isEmpty())
    {
        const bool one = plan.missing.size() == 1;
        missingText << "\n\n" << (one ? "This file isn't there, so it isn't in the " : "These files aren't there, so they aren't in the ")
                    << (zip ? "zip" : "folder") << " (the set still points at " << (one ? "it where it was" : "them where they were")
                    << "; the gig check lists missing files):\n";
        for (const auto& m : plan.missing) missingText << "  " << m << "\n";
    }

    if (t->stopped)
    {
        say (zip ? juce::String ("Stopped: no zip was written.") : juce::String ("Stopped: nothing was saved, the set is as it was."));
        sendChangeMessage();
        if (done) done (false);
        return;
    }
    if (! t->ok)
    {
        say ("Couldn't save: " + t->error);
        tell (zip ? "Couldn't write the zip" : "Couldn't save the set as a folder",
              t->error + (zip ? juce::String() : juce::String ("\n\nNothing was saved: the set that's open is as it was.")), true);
        sendChangeMessage();
        if (done) done (false);
        return;
    }
    if (zip)
    {
        say ("Written \"" + t->zip.getFileName() + "\": the " + juce::String (t->song ? "song" : "set") + " and " + files ((int) plan.copies.size()) + ", " + megabytes (plan.totalBytes));
        if (missingText.isNotEmpty())
            tell ("Written, without the missing files", "\"" + t->zip.getFileName() + "\" is written." + missingText, true);
        sendChangeMessage();
        if (done) done (true);
        return;
    }
    // everything is copied: now the set file, and the open set is the one in the folder (edits made meanwhile too)
    const auto collected = plan;
    if (! write (t->setFile, [collected] (ShowSet& s) { relinkCollected (s, collected); }))
    {
        removeCollected (plan, t->written);   // (write said why)
        lastCollect = "Couldn't write the set file";
        if (done) done (false);
        return;
    }
    say ("Saved as the folder \"" + t->setFile.getParentDirectory().getFileName() + "\": the set and " + files ((int) plan.copies.size()) + " copied, "
         + megabytes (plan.totalBytes) + (plan.inFolder > 0 ? " (" + files (plan.inFolder) + " there already)" : juce::String()));
    if (missingText.isNotEmpty())
        tell ("Saved, without the missing files", "The set is saved in " + t->setFile.getParentDirectory().getFullPathName() + "." + missingText, true);
    if (done) done (true);
}

void AppSession::askToSave (std::function<void()> then)
{
    // Everything that comes here replaces the set (a new one, another one, a REAPER project; from the menu, Cmd+N,
    // a file dropped on the window, a double click on a set in the Finder). Mid-song that would end the show at
    // once: asked first, as closing the window is. Return keeps playing.
    if (collecting())
    {
        // Save as is still copying: stop it first (what it copied is removed again), or keep it going
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Hedron is still saving the set")
                                          .withMessage (collectLine() + "\nStop it? Nothing of it is kept, and the set stays as it was.")
                                          .withButton ("Keep saving", 0).withButton ("Stop it", 1),
                                      [safe = juce::WeakReference<AppSession> (this), then] (int result)
        {
            if (safe == nullptr || result != 1) return;
            safe->stopCollect();
            safe->askToSave (then);
        });
        return;
    }
    if (isPlaying())
    {
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("The set is playing")
                                          .withMessage ("Opening another set stops the sound, the MIDI and the lights.")
                                          .withButton ("Keep playing", 0).withButton ("Stop and open", 1).withButton ("Cancel", 0),
                                      [safe = juce::WeakReference<AppSession> (this), then] (int result)
        {
            if (safe == nullptr || result != 1) return;
            safe->stop();
            safe->askToSave (then);
        });
        return;
    }
    if (! isDirty())
    {
        // nothing to keep: a copy the autosave made of changes that were undone since (or is still writing) would be
        // offered as "newer than the saved set" the next time this set is opened
        discardAutosave();
        then();
        return;
    }
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Save the changes?")
                                      .withMessage ("\"" + setName() + "\" has changes that aren't saved.")
                                      .withButton ("Save", 1).withButton ("Don't save", 2).withButton ("Cancel", 0),
                                  [safe = juce::WeakReference<AppSession> (this), then] (int result)
    {
        if (safe == nullptr) return;
        if (result == 1) safe->save ([then] (bool ok) { if (ok) then(); });
        else if (result == 2) { safe->finishAutosave (true); safe->autosaveFile().deleteFile(); safe->settings.file().removeValue ("lastAutosave"); then(); }
    });
}

void AppSession::discardAutosave()
{
    finishAutosave (true);
    if (set().file == juce::File()) return;   // (a never-saved set's copy from before may still be waiting for its "Later")
    const auto copy = autosaveFile();
    if (! copy.existsAsFile()) return;
    copy.deleteFile();
    if (juce::File (settings.file().getValue ("lastAutosave")) == copy) settings.file().removeValue ("lastAutosave");
}

void AppSession::autosave()
{
    finishAutosave (false);
    if (autosaver != nullptr) return;                  // the last one is still writing: the next round tries again
    if (! isDirty()) { discardAutosave(); return; }    // everything was undone since the last copy: it's stale
    // the set as text here (quick), the file on its own thread
    autosaver = std::make_unique<SaveThread> (autosaveFile(), setToText (withShow()));
    autosaver->startThread (juce::Thread::Priority::low);
}

void AppSession::finishAutosave (bool wait)
{
    if (autosaver == nullptr) return;
    if (! wait && autosaver->isThreadRunning()) return;
    autosaver->waitForThreadToExit (-1);
    if (autosaver->ok)   // (it failed: quietly, the next one tries again)
        settings.file().setValue ("lastAutosave", autosaver->file.getFullPathName());
    autosaver.reset();
}

double AppSession::fileRate (const juce::File& f)
{
    const auto key = f.getFullPathName();
    if (auto it = rates.find (key); it != rates.end()) return it->second;
    double rate = 0.0;
    if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) }) rate = reader->sampleRate;
    return rates[key] = rate;
}

void AppSession::addSongFromFiles()
{
    pickFiles (chooser, "A new song: its audio files (backing track, click, guide...)",
                                                   set().file != juce::File() ? set().file.getParentDirectory()
                                                                              : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   audioWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
               [this] (const juce::Array<juce::File>& picked) { offerFiles (picked); });
}

void AppSession::addFilesToSong (int song)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) { addSongFromFiles(); return; }
    pickFiles (chooser, "Audio files for \"" + songs[(size_t) song].name + "\" (a backing track, samples, a click...)",
               set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
               audioWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
               [this, song] (const juce::Array<juce::File>& picked) { if (! picked.isEmpty()) offerFiles (picked, song); });
}

juce::Array<juce::File> AppSession::audioFilesIn (const juce::StringArray& paths)
{
    juce::Array<juce::File> files;
    for (const auto& path : paths)
        if (const juce::File f (path); f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) files.add (f);
    return files;
}

void AppSession::offerFiles (const juce::Array<juce::File>& files, int toSong)
{
    if (files.isEmpty()) return;
    SongRequest request;
    request.toSong = toSong;
    juce::StringArray unreadable;
    for (const auto& f : files)
    {
        std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
        if (reader == nullptr || reader->sampleRate <= 0.0) { unreadable.add (f.getFileName()); continue; }
        request.files.push_back ({ f, (double) reader->lengthInSamples / reader->sampleRate });
    }
    if (! unreadable.isEmpty())
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Hedron can't play these",
                                                "Hedron can't play these: " + unreadable.joinIntoString (", ") + ".\nIt plays wav, aiff, flac, mp3 and ogg.");
    if (request.files.empty()) return;
    guessRoles (request.files, request.unsure);

    // the song's name: the longest backing track's, without "click", "guide" and the like
    auto longest = request.files.front();
    for (const auto& f : request.files)
        if (f.role == Role::Song && (f.length > longest.length || longest.role != Role::Song)) longest = f;
    request.name = longest.file.getFileNameWithoutExtension();
    if (onShowSong) onShowSong (request);
}

void AppSession::addNewSong (const juce::String& name, const std::vector<NewFile>& files, const NewSong& how, bool starterShow)
{
    // the files into the set's Media folder first, then the song with them
    juce::Array<juce::File> picked;
    for (const auto& f : files) picked.add (f.file);
    copyIntoSet (picked, [this, name, files, how, starterShow] (const juce::Array<juce::File>& placed)
    {
        auto moved = files;
        for (size_t i = 0; i < moved.size() && (int) i < placed.size(); ++i) moved[i].file = placed[(int) i];
        addNewSongNow (name, moved, how, starterShow);
    });
}

void AppSession::addFilesToSongCopied (int song, const std::vector<NewFile>& files)
{
    juce::Array<juce::File> picked;
    for (const auto& f : files) picked.add (f.file);
    copyIntoSet (picked, [this, song, files] (const juce::Array<juce::File>& placed)
    {
        auto moved = files;
        for (size_t i = 0; i < moved.size() && (int) i < placed.size(); ++i) moved[i].file = placed[(int) i];
        edit ("Add files to the song", [&] (ShowSet& set) { app::addFilesToSong (set, song, moved); });
    });
}

void AppSession::addNewSongNow (const juce::String& name, const std::vector<NewFile>& files, const NewSong& how, bool starterShow)
{
    double at = 0.0;
    edit ("Add song", [&] (ShowSet& s) { at = addSong (s, name.isEmpty() ? juce::String ("Song") : name, files, 4.0, &how); });
    seek (at);
    // its first light show, from its audio (once the timeline has the new song)
    if (starterShow)
        juce::MessageManager::callAsync ([at] { if (auto& f = sl::appStarterShow()) f (at + 1.0e-3); });
}

bool AppSession::applySongSettings (int song, const juce::String& name, const SongTempo& tempo, int countInBars)
{
    const auto songs = songsOf (set());
    if (isPlaying() || ! juce::isPositiveAndBelow (song, (int) songs.size())) return false;
    const auto info = songs[(size_t) song];
    const double from = songSoundStart (set(), info) - 1.0e-3;
    double delta = 0.0;
    doc.edit ("Song settings", [&] (ShowSet& s)
    {
        if (juce::isPositiveAndBelow (info.marker, (int) s.markers.size()) && name.trim().isNotEmpty()) s.markers[(size_t) info.marker].name = name.trim();
        delta = setSongTempo (s, song, tempo, countInBars);
    });
    if (std::abs (delta) < 1.0e-9) return true;
    // what the light show knows about where its parts start goes along with the sound (as when a song is moved).
    // Undo puts back exactly the numbers that were there (shifted forth and back they could differ in the last
    // digit, and the title's star would stay), unless the parts were changed in between: then they are shifted back.
    auto read = [this]
    {
        std::vector<double> all;
        processor.readShow ([&all] (const Show& sh) { for (const auto& sg : sh.songs) for (const auto& part : sg.parts) all.push_back (part.seconds); return 0; });
        return all;
    };
    auto shift = [this] (double after, double by)
    {
        processor.editShow ([&] (Show& sh)
        {
            for (auto& sg : sh.songs)
                for (auto& part : sg.parts)
                    if (part.seconds >= after) part.seconds = std::max (0.0, part.seconds + by);
        });
    };
    const auto was = read();
    shift (from, delta);
    const auto now = read();
    auto put = [this, read, shift] (const std::vector<double>& expected, const std::vector<double>& wanted, double after, double by)
    {
        if (read() == expected && expected.size() == wanted.size())
            processor.editShow ([&wanted] (Show& sh) { size_t i = 0; for (auto& sg : sh.songs) for (auto& part : sg.parts) part.seconds = wanted[i++]; });
        else
            shift (after, by);
        sendChangeMessage();
    };
    sendChangeMessage();
    processor.getReaper().appNoteStep ("Song settings", [put, was, now, from, delta] { put (now, was, from + delta, -delta); },
                                       [put, was, now, from, delta] { put (was, now, from, delta); });
    return true;
}

int AppSession::addDeviceTrack (const juce::String& name)
{
    int at = -1;
    edit ("Add a track for a device", [&] (ShowSet& s) { at = addMidiTrack (s, name); });
    return at;
}

void AppSession::addFileToTrack (const juce::File& f, int track, int song)
{
    std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
    if (reader == nullptr || reader->sampleRate <= 0.0)
    {
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Hedron can't play this",
                                                "Hedron can't play this: " + f.getFileName() + ".\nIt plays wav, aiff, flac, mp3 and ogg.");
        return;
    }
    const NewFile file { f, (double) reader->lengthInSamples / reader->sampleRate };
    edit ("Add a sound", [&] (ShowSet& s) { app::addFileToTrack (s, track, song, file); });
}

double AppSession::clickTempo (const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
    if (reader == nullptr || reader->sampleRate <= 0.0) return 0.0;
    // every few samples is enough to see a click (about 11 kHz), the first two minutes enough to measure it
    const int step = juce::jmax (1, (int) (reader->sampleRate / 11000.0));
    const auto total = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 120.0));
    if (total < (int) reader->sampleRate) return 0.0;
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, total);
    reader->read (&buffer, 0, total, 0, true, true);
    std::vector<float> mono;
    mono.reserve ((size_t) (total / step) + 1);
    for (int i = 0; i + step <= total; i += step)
    {
        float peak = 0.0f;   // (the loudest of the samples skipped: a click is short)
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int k = 0; k < step; ++k) peak = std::max (peak, std::abs (buffer.getSample (c, i + k)));
        mono.push_back (peak);
    }
    return tempoFromClicks (mono, reader->sampleRate / step);
}

namespace
{
bool sameSetlist (const std::vector<Song>& a, const std::vector<Song>& b)
{
    return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (const Song& x, const Song& y)
    {
        return x.name == y.name && x.region == y.region && x.regionName == y.regionName && x.parts.size() == y.parts.size()
               && std::equal (x.parts.begin(), x.parts.end(), y.parts.begin(), [] (const SongPart& p, const SongPart& q)
                              { return p.label == q.label && p.preset == q.preset && p.seconds == q.seconds && p.keep == q.keep && p.ownColours == q.ownColours && p.sameFades (q); });
    });
}
}

bool AppSession::moveSong (int from, int to)
{
    const auto songs = songsOf (set());
    const int n = (int) songs.size();
    moveCheck.clear();
    if (isPlaying() || ! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to) return false;

    // the setlist first: every region has its song in it (as the editor does about once a second)
    processor.editShow ([this] (Show& s) { followRegions (s.songs, set().markers); });
    std::vector<int> numbers;
    for (const auto& sg : songs) numbers.push_back (set().markers[(size_t) sg.marker].number);
    const auto [songCC, programs] = processor.readShow ([] (const Show& s) { return std::pair (s.midiIn.songCC, s.midiIn.notesSelectParts); });

    // what the move does to the setlist (worked out on copies: the set's change has to be one step)
    auto trial = set();
    const auto move = app::moveSong (trial, from, to);
    if (! move.moved) return false;
    auto showSongs = processor.readShow ([] (const Show& s) { return s.songs; });
    const auto map = moveShowSongs (showSongs, numbers, move);
    moveCheck = soundsLeftBehind (set(), move);

    const auto showBefore = processor.readShow ([] (const Show& s) { return s.songs; });
    // from -> to: the setlist as it was before this step and as it is after. Undo puts back exactly what was there
    // (a part's start time moved forth and back wouldn't be the same to the last digit, and the title's star would
    // stay), unless the setlist was changed in between: then the songs that are still in it follow the move.
    auto apply = [this, numbers] (const SongMove& m, const std::vector<Song>& from, const std::vector<Song>& to)
    {
        std::vector<int> newIndex;
        processor.editShow ([&] (Show& s)
        {
            if (sameSetlist (s.songs, from))
            {
                auto trial2 = s.songs;
                newIndex = moveShowSongs (trial2, numbers, m);
                s.songs = to;
            }
            else
                newIndex = moveShowSongs (s.songs, numbers, m);
        });
        const int current = processor.getCurrentSong();
        if (juce::isPositiveAndBelow (current, (int) newIndex.size()) && newIndex[(size_t) current] != current)
            processor.setSongPointer (newIndex[(size_t) current], processor.getCurrentPart());
        sendChangeMessage();
    };

    doc.edit ("Move song", [&, cc = songCC, pc = programs] (ShowSet& s)
    {
        app::moveSong (s, from, to);
        remapSongSelects (s, cc, map, pc);
    });
    if (! map.empty())
    {
        apply (move, showBefore, showSongs);
        const auto back = move.inverse();
        processor.getReaper().appNoteStep ("Move song", [apply, back, showBefore, showSongs] { apply (back, showSongs, showBefore); },
                                           [apply, move, showBefore, showSongs] { apply (move, showBefore, showSongs); });
    }
    // (where the song begins: with the spoken cue that opens it, as every song jump)
    const auto now = songsOf (set());
    seek (set().songEntry (now[(size_t) to].start, to > 0 ? now[(size_t) to - 1].start : -1.0e18));
    return true;
}

//==============================================================================
// A song on its own: the shelf, song files, songs from another set

bool AppSession::changeSongs (const juce::String& name, const std::function<bool (ShowSet&, Show&)>& change)
{
    if (isPlaying()) { tell ("Stop the set first", "Songs go on the shelf, back into the set and in from files while the set stands still.", false); return false; }
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    struct Light { std::vector<Song> songs; std::vector<Preset> presets; std::vector<HandLook> handLooks; };
    auto read = [this] { return processor.readShow ([] (const Show& sh) { return Light { sh.songs, sh.presets, sh.handLooks }; }); };
    auto trialSet = set();
    Show trialShow = processor.readShow ([] (const Show& sh) { return sh; });
    if (! change (trialSet, trialShow)) return false;
    const auto before = read();
    const Light after { trialShow.songs, trialShow.presets, trialShow.handLooks };
    auto put = [this] (const Light& l)
    {
        processor.editShow ([&l] (Show& sh) { sh.songs = l.songs; sh.presets = l.presets; sh.handLooks = l.handLooks; });
        const int n = processor.readShow ([] (const Show& sh) { return (int) sh.songs.size(); });
        if (processor.getCurrentSong() >= n) processor.setSongPointer (juce::jmax (0, n - 1), -1);
        sendChangeMessage();
    };
    doc.edit (name, [&trialSet] (ShowSet& s) { s = trialSet; });
    put (after);
    processor.getReaper().appNoteStep (name, [put, before] { put (before); }, [put, after] { put (after); });
    return true;
}

juce::File AppSession::demoFolder() const
{
    // a test run writes nothing into the user's own folders
    if (const auto tmp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_TMP", {}); tmp.isNotEmpty())
        return juce::File (tmp).getChildFile ("Hedron demo");
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Hedron demo");
}

void AppSession::openDemo()
{
    askToSave ([this]
    {
        juce::String error;
        const auto file = prepareDemo (demoFolder(), error);
        if (file == juce::File()) { tell ("Couldn't open the demo", error, true); return; }
        openSetFile (file);
    });
}

bool AppSession::isLeftoverSong (int showSong) const
{
    const int region = processor.readShow ([showSong] (const Show& sh)
    {
        return juce::isPositiveAndBelow (showSong, (int) sh.songs.size()) ? sh.songs[(size_t) showSong].region : -2;
    });
    if (region == -2) return false;
    for (const auto& m : set().markers) if (m.region && m.number == region) return false;
    return true;
}

bool AppSession::removeLeftoverSong (int showSong)
{
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    if (! isLeftoverSong (showSong)) return false;
    const auto name = processor.readShow ([showSong] (const Show& sh) { return sh.songs[(size_t) showSong].name; });
    return changeSongs ("Remove \"" + name + "\" from the light show", [showSong] (ShowSet& s, Show& sh)
    {
        if (! juce::isPositiveAndBelow (showSong, (int) sh.songs.size())) return false;
        sh.songs.erase (sh.songs.begin() + showSong);
        std::vector<int> map;
        for (int i = 0; i <= (int) sh.songs.size(); ++i) map.push_back (i <= showSong ? juce::jmax (0, i == showSong ? i - 1 : i) : i - 1);
        remapSongSelects (s, sh.midiIn.songCC, map, sh.midiIn.notesSelectParts);
        return true;
    });
}

void AppSession::setSongLevel (int song, int track, float gain, bool first)
{
    dragEdit (first, "Song level", [song, track, gain] (ShowSet& s) { setSongTrackLevel (s, song, track, gain); });
}

void AppSession::measureLoudness (int song, std::function<void (double, double)> done)
{
    // the files are read away from the window (a set of mp3s takes a while)
    std::thread ([copy = set(), song, done = std::move (done), safe = juce::WeakReference<AppSession> (this)]
    {
        const double mine = songLoudness (copy, song);
        std::vector<double> others;
        const int n = (int) songsOf (copy).size();
        for (int k = 0; k < n; ++k) if (k != song) others.push_back (songLoudness (copy, k));
        const double target = targetLoudness (others);
        juce::MessageManager::callAsync ([safe, done, mine, target] { if (safe != nullptr && done) done (mine, target); });
    }).detach();
}

double AppSession::matchLoudness (int song, double songLufs, double target)
{
    const double db = loudnessChange (songLufs, target);
    if (std::abs (db) < 0.05) return 0.0;
    double made = 0.0;
    edit ("Match loudness", [&] (ShowSet& s) { made = changeSongLoudness (s, song, db); });
    return made;
}

bool AppSession::takeSongOut (int song)
{
    if (! juce::isPositiveAndBelow (song, (int) songsOf (set()).size())) return false;
    return changeSongs ("Remove song", [song] (ShowSet& s, Show& sh) { takeOutSong (s, sh, song); return true; });
}

bool AppSession::shelveSong (int song)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return false;
    const auto name = songs[(size_t) song].name;
    return changeSongs ("Put \"" + name + "\" on the shelf", [song] (ShowSet& s, Show& sh)
    {
        auto alone = songAlone (s, sh, song);
        if (songsOf (alone).empty()) return false;
        takeOutSong (s, sh, song);
        alone.shelf.clear();
        s.shelf.push_back (std::move (alone));
        return true;
    });
}

bool AppSession::putBackFromShelf (int shelfIndex, int place)
{
    if (! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return false;
    const auto shelved = songsOf (set().shelf[(size_t) shelfIndex]);
    const auto name = shelved.empty() ? juce::String ("the song") : shelved[0].name;
    songNotes.clear();
    juce::StringArray notes;
    const bool done = changeSongs ("Put \"" + name + "\" back", [&] (ShowSet& s, Show& sh)
    {
        const auto alone = s.shelf[(size_t) shelfIndex];
        if (putSong (s, sh, alone, place, &notes) < 0) return false;
        s.shelf.erase (s.shelf.begin() + shelfIndex);
        return true;
    });
    songNotes = notes;
    if (done && ! notes.isEmpty()) tell ("\"" + name + "\" is back", notes.joinIntoString ("\n"), false);
    return done;
}

void AppSession::dropFromShelf (int shelfIndex)
{
    if (! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return;
    const auto shelved = songsOf (set().shelf[(size_t) shelfIndex]);
    const auto name = shelved.empty() ? juce::String ("the song") : shelved[0].name;
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Take \"" + name + "\" off the shelf?")
                                      .withMessage ("It goes out of the set for good, with its lights and MIDI changes (its audio files stay on the disk). "
                                                    "Undo brings it back. To keep a copy, export it as a song file first.")
                                      .withButton ("Take it off", 1).withButton ("Cancel", 0),
                                  [this, shelfIndex, name] (int r)
    {
        if (r != 1 || ! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return;
        doc.edit ("Take \"" + name + "\" off the shelf", [shelfIndex] (ShowSet& s) { s.shelf.erase (s.shelf.begin() + shelfIndex); });
    });
}

void AppSession::exportSong (int song, int shelfIndex)
{
    if (collecting()) { tell ("Still saving", "Hedron is still saving: " + collectLine(), false); return; }
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    ShowSet alone;
    if (shelfIndex >= 0)
    {
        if (! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return;
        alone = set().shelf[(size_t) shelfIndex];
    }
    else
        alone = songAlone (set(), processor.readShow ([] (const Show& sh) { return sh; }), song);
    const auto songs = songsOf (alone);
    if (songs.empty()) return;
    const auto name = juce::File::createLegalFileName (songs[0].name.isNotEmpty() ? songs[0].name : juce::String ("Song"));
    const auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    pickFiles (chooser, "Export the song", where.getChildFile (name + ".hedronsong"), "*.hedronsong",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [this, alone] (const juce::Array<juce::File>& picked)
    {
        auto file = picked.getFirst();
        if (file == juce::File() || collecting()) return;
        if (! file.hasFileExtension ("hedronsong")) file = file.withFileExtension ("hedronsong");
        // a zip like a set's: <name>/<name>.hedronset and <name>/Media/...
        const auto folder = file.getParentDirectory().getChildFile (file.getFileNameWithoutExtension());
        collector = std::make_unique<CollectThread> (alone, folder.getChildFile (folder.getFileName() + ".hedronset"), file);
        collector->song = true;
        collectDone = nullptr;
        collectSaid.clear();
        collector->startThread (juce::Thread::Priority::low);
        collectTimer.startTimer (100);
        sendChangeMessage();
    });
}

juce::File AppSession::songFolderFor (const juce::String& name) const
{
    const auto base = set().file != juce::File() ? set().file.getParentDirectory().getChildFile ("Songs")
                                                 : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Hedron songs");
    return base.getNonexistentChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : juce::String ("Song")), {}, true);
}

void AppSession::importSongFile()
{
    const auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    pickFiles (chooser, "Import a song", where, "*.hedronsong",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this] (const juce::Array<juce::File>& picked) { if (picked.getFirst().existsAsFile()) importSongFile (picked.getFirst()); });
}

bool AppSession::importSongFile (const juce::File& file)
{
    auto fail = [this, &file] (const juce::String& why)
    {
        tell ("Couldn't import \"" + file.getFileName() + "\"", why, true);
        return false;
    };
    juce::ZipFile zip (file);
    // the song's set in it: <name>/<name>.hedronset
    int entry = -1;
    for (int i = 0; i < zip.getNumEntries(); ++i)
        if (zip.getEntry (i)->filename.endsWithIgnoreCase (".hedronset")) { entry = i; break; }
    if (entry < 0) return fail ("It isn't a Hedron song file (there is no song in it).");
    const auto inner = zip.getEntry (entry)->filename.replaceCharacter ('\\', '/');
    const auto top = inner.upToFirstOccurrenceOf ("/", false, false);
    const auto folder = songFolderFor (top.isNotEmpty() && inner.contains ("/") ? top : file.getFileNameWithoutExtension());
    // unpacked in a folder of its own: its set file and its Media
    if (! folder.createDirectory()) return fail ("Hedron couldn't make the folder " + folder.getFullPathName() + ".");
    const auto tmp = folder.getChildFile (".unpacking");
    if (zip.uncompressTo (tmp).failed()) { tmp.deleteRecursively(); folder.deleteRecursively(); return fail ("The file is damaged (it couldn't be unpacked)."); }
    const auto from = inner.contains ("/") ? tmp.getChildFile (top) : tmp;
    for (const auto& f : from.findChildFiles (juce::File::findFilesAndDirectories, false)) f.moveFileTo (folder.getChildFile (f.getFileName()));
    tmp.deleteRecursively();
    ShowSet alone;
    juce::String error;
    const auto setFile = folder.getChildFile (inner.fromLastOccurrenceOf ("/", false, false));
    if (! loadSet (setFile, alone, error) || songsOf (alone).empty()) { folder.deleteRecursively(); return fail (error.isNotEmpty() ? error : juce::String ("There is no song in it.")); }
    const auto name = songsOf (alone)[0].name;
    juce::StringArray notes;
    const bool done = changeSongs ("Import \"" + name + "\"", [&] (ShowSet& s, Show& sh) { return putSong (s, sh, alone, 1 << 20, &notes) >= 0; });
    songNotes = notes;
    if (! done) return false;
    tell ("\"" + name + "\" is in the set", "It's at the end of the set, with its tracks, lights and MIDI changes. Its audio files are in "
          + folder.getFullPathName() + "." + (notes.isEmpty() ? juce::String() : "\n\n" + notes.joinIntoString ("\n")), false);
    return true;
}

void AppSession::songsFromAnotherSet()
{
    const auto where = set().file != juce::File() ? set().file.getParentDirectory().getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    pickFiles (chooser, "Songs from another set", where, "*.hedronset",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
               [this] (const juce::Array<juce::File>& picked) { if (picked.getFirst().exists()) songsFromSet (picked.getFirst()); });
}

void AppSession::songsFromSet (const juce::File& picked)
{
    const auto file = picked.isDirectory() ? setInFolder (picked) : picked;
    ShowSet other;
    juce::String error;
    if (file == juce::File() || ! loadSet (file, other, error)) { tell ("Couldn't open that set", error.isNotEmpty() ? error : juce::String ("There's no set in that folder."), true); return; }
    const auto songs = songsOf (other);
    if (songs.empty() && other.shelf.empty()) { tell ("No songs in it", "\"" + file.getFileNameWithoutExtension() + "\" has no songs.", false); return; }
    // which of them: the window asks (a sheet of the tube); with no window to ask, all of its songs
    if (pickSongsOf) { pickSongsOf (other, file.getFileNameWithoutExtension()); return; }
    std::vector<int> all;
    for (int i = 0; i < (int) songs.size(); ++i) all.push_back (i);
    addSongsFrom (other, all, {});
}

bool AppSession::addSongsFrom (const ShowSet& other, const std::vector<int>& songs, const std::vector<int>& shelved)
{
    Show otherShow;
    juce::String error;
    if (other.show.isNotEmpty()) Show::fromVar (juce::JSON::parse (other.show), otherShow, error);
    std::vector<ShowSet> alones;
    for (int k : songs) if (auto a = songAlone (other, otherShow, k); ! songsOf (a).empty()) alones.push_back (std::move (a));
    for (int k : shelved) if (juce::isPositiveAndBelow (k, (int) other.shelf.size())) alones.push_back (other.shelf[(size_t) k]);
    if (alones.empty()) return false;
    // their audio into this set's Media folder first (each file once), then the songs with it
    juce::Array<juce::File> files;
    for (const auto& a : alones)
        for (const auto& t : a.tracks)
            for (const auto& c : t.clips)
                if (c.file.isNotEmpty() && a.resolve (c.file).existsAsFile()) files.addIfNotAlreadyThere (a.resolve (c.file));
    copyIntoSet (files, [this, alones, files] (const juce::Array<juce::File>& placed)
    {
        auto moved = alones;
        for (auto& a : moved)
            for (auto& t : a.tracks)
                for (auto& c : t.clips)
                    if (const int i = files.indexOf (a.resolve (c.file)); i >= 0 && i < placed.size()) c.file = placed[i].getFullPathName();
        putSongsNow (moved);
    });
    return true;
}

bool AppSession::putSongsNow (const std::vector<ShowSet>& alones)
{
    juce::StringArray notes;
    const auto first = songsOf (alones.front())[0].name;
    const bool done = changeSongs (alones.size() == 1 ? "Add \"" + first + "\" from another set" : "Add " + juce::String ((int) alones.size()) + " songs from another set",
                                   [&] (ShowSet& s, Show& sh)
    {
        for (const auto& a : alones) if (putSong (s, sh, a, 1 << 20, &notes) < 0) return false;
        return true;
    });
    songNotes = notes;
    if (done && ! notes.isEmpty()) tell ("Songs added", notes.joinIntoString ("\n"), false);
    return done;
}

//==============================================================================
struct AppSession::LineUpThread final : juce::Thread
{
    LineUpThread (AppSession& s, ShowSet copy, std::vector<std::pair<int, int>> c)
        : juce::Thread ("Hedron line up"), session (&s), set (std::move (copy)), clips (std::move (c)) {}
    ~LineUpThread() override { stopThread (10000); }

    void run() override
    {
        auto result = measureLineUp (set, clips, [this] { return ! threadShouldExit(); });
        if (threadShouldExit()) return;
        juce::MessageManager::callAsync ([weak = session, result]
        {
            if (weak == nullptr) return;
            auto trial = weak->set();
            const int moved = applyLineUp (trial, result);   // nothing to move: no empty step on the undo list
            if (moved > 0) weak->edit ("Line up with the click", [&] (ShowSet& s) { applyLineUp (s, result); });
            Boxes::say (juce::MessageBoxIconType::InfoIcon, "Lined up with the click",
                lineUpReport (result) + "\n\n"
                + (moved > 0 ? juce::String ("Moved ") + juce::String (moved) + (moved == 1 ? " song" : " songs")
                                   + ": the audio only, the lights and everything else stay where they are. Undo takes it back."
                             : juce::String ("Nothing moved.")));
            weak->lineUpper.reset();
            weak->sendChangeMessage();
        });
    }

    juce::WeakReference<AppSession> session;
    ShowSet set;
    std::vector<std::pair<int, int>> clips;
};

bool AppSession::lineUpRunning() const { return lineUpper != nullptr; }

//==============================================================================
struct AppSession::ReplaceThread final : juce::Thread
{
    ReplaceThread (AppSession& s, ShowSet copy, int t, int c, juce::File f, std::function<void (juce::String)> d)
        : juce::Thread ("Hedron replace audio"), session (&s), set (std::move (copy)), track (t), clip (c), file (std::move (f)), done (std::move (d)) {}
    ~ReplaceThread() override { stopThread (10000); }

    void run() override
    {
        const auto old = set.tracks[(size_t) track].clips[(size_t) clip];
        const auto m = matchRecording (set, old, file);
        if (threadShouldExit()) return;
        juce::MessageManager::callAsync ([weak = session, m, old, t = track, c = clip, f = file, d = done]
        {
            if (weak == nullptr) return;
            weak->replacer.reset();
            // the clip, if it's still where it was
            const auto& now = weak->set();
            int at = -1;
            if (juce::isPositiveAndBelow (t, (int) now.tracks.size()))
            {
                const auto& clips = now.tracks[(size_t) t].clips;
                if (juce::isPositiveAndBelow (c, (int) clips.size()) && clips[(size_t) c].file == old.file && std::abs (clips[(size_t) c].position - old.position) < 1.0e-6) at = c;
            }
            juce::String say;
            if (at < 0) say = "The clip was changed while Hedron listened: nothing replaced.";
            else
            {
                auto trial = now;
                say = sl::replaceClipAudio (trial, t, at, f, m);
                if (say.isEmpty())
                {
                    weak->edit ("Replace the audio", [&] (ShowSet& s) { sl::replaceClipAudio (s, t, at, f, m); });
                    const auto name = "\"" + f.getFileName() + "\"";
                    if (! m.found)
                        say = name + " plays from its start where the clip starts: Hedron couldn't hear where it matches the old recording ("
                              + m.problem + "). Drag it into place, or Line up with click. Z takes it back.";
                    else
                    {
                        say = name + " plays in place of the old recording, lined up with it (" + juce::String (juce::roundToInt (m.match * 100.0)) + " % alike)";
                        const double pct = (m.rate - 1.0) * 100.0;
                        if (m.rateMeasured && std::abs (m.rate - 1.0) >= 1.0e-4)
                            say << ", " << juce::String (std::abs (pct), 2) << " % " << (pct < 0.0 ? "slower" : "faster") << " to stay with it to the end";
                        say << ". Z takes it back.";
                    }
                }
            }
            if (d) d (say);
            weak->sendChangeMessage();
        });
    }

    juce::WeakReference<AppSession> session;
    ShowSet set;
    int track, clip;
    juce::File file;
    std::function<void (juce::String)> done;
};

//==============================================================================
struct AppSession::CopyThread final : juce::Thread
{
    CopyThread (AppSession& s, std::vector<std::pair<juce::File, juce::File>> c, juce::Array<juce::File> p, std::function<void (const juce::Array<juce::File>&)> t)
        : juce::Thread ("Hedron copy into media"), session (&s), copies (std::move (c)), places (std::move (p)), then (std::move (t)) {}
    ~CopyThread() override { stopThread (60000); }

    void run() override
    {
        for (const auto& [from, to] : copies)
        {
            if (threadShouldExit()) return;
            juce::String error;
            if (! copyIntoMedia (from, to, error))
            {
                problems.add (error);
                for (auto& p : places) if (p == to) p = from;   // (linked where it is, then)
            }
        }
        juce::MessageManager::callAsync ([weak = session, self = this]
        {
            if (weak == nullptr) return;
            auto& list = weak->copiers;
            auto it = std::find_if (list.begin(), list.end(), [self] (const auto& c) { return c.get() == self; });
            if (it == list.end()) return;
            std::unique_ptr<CopyThread> done (std::move (*it));
            list.erase (it);
            done->waitForThreadToExit (-1);
            if (! done->problems.isEmpty())
                weak->tell ("Not copied into the set's folder", done->problems.joinIntoString ("\n")
                            + "\n\nThe set links to the file where it is: take it along when the set goes to another computer.", true);
            else weak->notice (juce::String ((int) done->copies.size()) + (done->copies.size() == 1 ? " file copied" : " files copied")
                               + " into the set's Media folder.");
            if (done->then) done->then (done->places);
            weak->sendChangeMessage();
        });
    }

    juce::WeakReference<AppSession> session;
    std::vector<std::pair<juce::File, juce::File>> copies;
    juce::Array<juce::File> places;
    std::function<void (const juce::Array<juce::File>&)> then;
    juce::StringArray problems;
};

void AppSession::copyIntoSet (const juce::Array<juce::File>& files, std::function<void (const juce::Array<juce::File>&)> then)
{
    std::vector<std::pair<juce::File, juce::File>> copies;
    juce::Array<juce::File> places;
    juce::int64 bytes = 0;
    for (const auto& f : files)
    {
        bool copy = false;
        auto to = mediaPlaceFor (set().file, f, copy);
        // (the same file twice in one go: copied once)
        for (const auto& [a, b] : copies) if (a == f) { to = b; copy = false; }
        if (copy) { copies.push_back ({ f, to }); bytes += f.getSize(); }
        places.add (to);
    }
    if (copies.empty()) { if (then) then (places); return; }
    notice ("Copying " + juce::String ((int) copies.size()) + (copies.size() == 1 ? " file (" : " files (") + megabytes (bytes)
            + ") into the set's Media folder...");
    auto t = std::make_unique<CopyThread> (*this, std::move (copies), std::move (places), std::move (then));
    t->startThread (juce::Thread::Priority::low);
    copiers.push_back (std::move (t));
    sendChangeMessage();
}

void AppSession::replaceClipAudio (int track, double position, const juce::String& file, std::function<void (juce::String)> done)
{
    if (replacer != nullptr) return;
    int clip = -1;
    if (juce::isPositiveAndBelow (track, (int) set().tracks.size()))
    {
        const auto& clips = set().tracks[(size_t) track].clips;
        for (int i = 0; i < (int) clips.size(); ++i)
            if (clips[(size_t) i].file == file && std::abs (clips[(size_t) i].position - position) < 1.0e-6) clip = i;
    }
    if (clip < 0) return;
    const auto oldFile = set().resolve (file);
    pickFiles (chooser, "The new recording to play instead of \"" + oldFile.getFileName() + "\" (the mix for the demo...)",
               oldFile.getParentDirectory().isDirectory() ? oldFile.getParentDirectory()
                   : set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
               audioWildcard(), juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this, track, clip, done] (const juce::Array<juce::File>& picked)
    {
        if (picked.isEmpty() || replacer != nullptr) return;
        copyIntoSet ({ picked[0] }, [this, track, clip, done] (const juce::Array<juce::File>& placed)
        {
            if (replacer != nullptr || placed.isEmpty()) return;
            if (done) done ("Listening to \"" + placed[0].getFileName() + "\" to find where it matches the old recording...");
            replacer = std::make_unique<ReplaceThread> (*this, set(), track, clip, placed[0], done);
            replacer->startThread();
        });
    });
}

bool AppSession::hasOriginalSongs (const std::vector<int>& songs) const { return ! lineUpClips (set(), songs).empty(); }

void AppSession::lineUpWithClick (const std::vector<int>& songs)
{
    if (lineUpper != nullptr) return;
    auto clips = lineUpClips (set(), songs);
    if (clips.empty())
    {
        Boxes::say (juce::MessageBoxIconType::InfoIcon, "No original song",
            "There's no original song or drum recording to line up. A track's role says what it is: right-click it on the Set tab, or look at "
            "\"What is each track?\" in Setup, step 3.");
        return;
    }
    notice ("Listening to " + juce::String (clips.size()) + (clips.size() == 1 ? " recording" : " recordings") + " to line them up with the click...");
    lineUpper = std::make_unique<LineUpThread> (*this, set(), std::move (clips));
    lineUpper->startThread();
}

void AppSession::findMissingFiles()
{
    pickFiles (chooser, "The folder the missing audio files are in",
                                                   set().file != juce::File() ? set().file.getParentDirectory()
                                                                              : juce::File::getSpecialLocation (juce::File::userMusicDirectory), {},
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
               [this] (const juce::Array<juce::File>& picked)
    {
        const auto folder = picked.getFirst();
        if (! folder.isDirectory()) return;
        std::map<juce::String, juce::File> found;
        int seen = 0;
        for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
        {
            found.emplace (entry.getFile().getFileName().toLowerCase(), entry.getFile());
            if (++seen > 50000) break;   // someone picked the whole disk
        }
        auto exists = [] (const juce::File& f) { return f.existsAsFile(); };
        const int before = (int) missingFiles (set(), exists).size();
        int n = 0;
        auto copy = set();
        n = relink (copy, found, exists);
        if (n > 0) edit ("Find missing files", [&] (ShowSet& s) { relink (s, found, exists); });
        Boxes::say (n == before ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                n == before ? "All found" : "Not all found",
                                                "Found " + juce::String (n) + " of " + juce::String (before) + " missing files in \"" + folder.getFileName() + "\"."
                                                    + (n == before ? "" : "\nPress Find missing files... again for another folder."));
    });
}

//==============================================================================
void AppSession::seek (double seconds) { processor.getReaper().seek (seconds); sendChangeMessage(); }

void AppSession::play()
{
    if (isPlaying())
    {
        // PLAY in the pause after a song (its sound is over, the set runs on to the next song's start): that
        // means "the next song, now"
        if (const auto v = stageView(); v.soundOver && v.next >= 0) goToSong (v.next);
        return;
    }
    // standing in a song that's left out tonight: PLAY means the next song that is played
    if (! playLeftOut)
    {
        const auto songs = songsOf (set());
        if (const int now = songAt (songs, position()); now >= 0 && notTonight (set(), songs[(size_t) now]))
        {
            const int next = songTonight (set(), songs, now + 1, +1);
            if (next < 0)
            {
                notice ("\"" + songs[(size_t) now].name + "\" and what comes after it are left out tonight: nothing to play from here.");
                sendChangeMessage();
                return;
            }
            goToSong (next);
        }
    }
    const auto items = gigCheck();
    if (const int problems = gigProblems (items); problems > 0 && gigFingerprint (items) != acknowledged)
    {
        if (stageUp)
        {
            // Stage mode covers the Set tab: no sheet behind it. It plays, and Stage mode says what's wrong.
            for (const auto& item : items)
                if (item.level == GigItem::Level::Problem)
                {
                    notice ((problems == 1 ? juce::String ("Playing with a problem: ") : "Playing with " + juce::String (problems) + " problems: ") + item.text);
                    break;
                }
            acknowledged = gigFingerprint (items);
        }
        else if (onShowGigCheck)
        {
            onShowGigCheck (true);
            return;
        }
    }
    processor.getReaper().play();
}

void AppSession::playAnyway()
{
    acknowledged = gigFingerprint (gigCheck());
    if (! isPlaying()) processor.getReaper().play();
}

void AppSession::pause()
{
    const bool was = isPlaying();
    const double at = position();
    processor.getReaper().stop();
    if (was) seek (at);   // (the player's stop goes back to where PLAY was pressed: here it stays)
}

void AppSession::stop()
{
    const bool was = isPlaying();
    const double at = position();
    processor.getReaper().stop();
    if (! was) return;
    // editing on the Timeline tab: back to where PLAY started (the bridge's stop did that)
    if (! stageUp && editingTimeline && editingTimeline()) return;
    seek (stopTarget (set(), at));
    processor.standStill.set (StandStill::Mode::Between);   // the set waits at a song's start: the lights between songs
}

bool AppSession::setSongColours (int setSong, const SongPalette& palette)
{
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });   // every song of the set has its light show song
    return setShowSongColours (showSong (setSong), palette);
}

bool AppSession::setShowSongColours (int at, const SongPalette& palette)
{
    if (at < 0 || at >= processor.readShow ([] (const Show& sh) { return (int) sh.songs.size(); })) return false;
    const auto before = processor.readShow ([at] (const Show& sh) { return sh.songs[(size_t) at].palette; });
    if (before.sameColours (palette) && before.name == palette.name) return true;
    auto put = [this, at] (const SongPalette& p)
    {
        processor.editShow ([&p, at] (Show& sh) { if (juce::isPositiveAndBelow (at, (int) sh.songs.size())) sh.songs[(size_t) at].palette = p; });
        sendChangeMessage();
    };
    put (palette);
    // a change to the light show only: a step of its own in the set's history
    EditPlan step;
    step.name = "Song colours";
    processor.getReaper().applyEdit (step, 0, nullptr, [put, before] { put (before); }, [put, palette] { put (palette); });
    return true;
}

SongPalette AppSession::songColours (int setSong)
{
    const int at = showSong (setSong);
    if (at < 0) return {};
    return processor.readShow ([at] (const Show& sh) { return sh.songs[(size_t) at].palette; });
}

int AppSession::showSong (int setSong)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (setSong, (int) songs.size())) return -1;
    const int number = set().markers[(size_t) songs[(size_t) setSong].marker].number;
    return processor.readShow ([number, setSong] (const Show& s)
    {
        for (size_t i = 0; i < s.songs.size(); ++i) if (s.songs[i].region == number) return (int) i;
        return juce::isPositiveAndBelow (setSong, (int) s.songs.size()) && s.songs[(size_t) setSong].region < 0 ? setSong : -1;
    });
}

StageView AppSession::stageView()
{
    const auto mi = processor.readShow ([] (const Show& s) { return s.midiIn; });
    return app::stageView (set(), player.songStarts(), position(), mi.firstNote, mi.flashFirstNote >= 0 ? mi.flashFirstNote : 128);
}

void AppSession::stepPart (int delta)
{
    const auto songs = songsOf (set());
    const int song = songAtPlace (set(), songs, position());
    const int inShow = showSong (song);
    if (inShow < 0) { processor.stageStepPart (delta); return; }
    // the lights: the part before or after in the song the set is in (standing at a song the lights haven't
    // reached yet, e.g. after a song that waited: its first part)
    if (processor.getCurrentSong() != inShow) processor.goToPart (inShow, 0);
    else processor.stepPart (delta);
    // the set: where that part's note is in the song
    const int part = processor.getCurrentPart();
    const int pitch = processor.readShow ([] (const Show& s) { return s.midiIn.firstNote; }) + part;
    const double from = songs[(size_t) song].start, until = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : 1.0e18;
    double at = -1.0;
    if (const int h = set().hedronTrack(); h >= 0 && part >= 0)
        for (const auto& it : set().tracks[(size_t) h].midiItems)
            for (const auto& n : it.notes)
                if (! n.muted && n.pitch == pitch && n.start >= from - kSongStartSnap && n.start < until - kSongStartSnap && (at < 0.0 || n.start < at))
                    at = n.start;
    if (at >= 0.0) seek (at);
    else if (part >= 0) notice ("This part has no place in the song yet (no part note on the Timeline tab): the lights changed, the set stays.");
}

void AppSession::helixAgain()
{
    player.resendMidi();
    if (! engine.soundRunning()) notice ("Nothing was sent: no audio interface is running.");
    else notice ("Sent the sounds again.");
}

bool AppSession::blackout() const
{
    auto* p = processor.params.getParameter (HedronProcessor::paramBlackout);
    return p != nullptr && p->getValue() >= 0.5f;
}

void AppSession::setBlackout (bool on)
{
    if (auto* p = processor.params.getParameter (HedronProcessor::paramBlackout)) p->setValueNotifyingHost (on ? 1.0f : 0.0f);
}

void AppSession::setRehearsalLights (bool on)
{
    processor.rehearsalLights.store (on);
    settings.file().setValue ("rehearsalLights", on);
}

float AppSession::brightnessLimit()
{
    return layout().lightLimit;
}

void AppSession::setBrightnessLimit (float limit)
{
    limit = juce::jlimit (0.1f, 1.0f, limit);
    processor.brightnessLimit.store (limit);
    auto all = layouts();
    if (const int at = layoutIndex(); juce::isPositiveAndBelow (at, (int) all.size()) && all[(size_t) at].lightLimit != limit)
    {
        all[(size_t) at].lightLimit = limit;
        settings.setLayouts (all);
    }
    sendChangeMessage();
}

SongEnd AppSession::songEnd (int song)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return SongEnd::Between;
    const auto* o = set().findOptions (set().markers[(size_t) songs[(size_t) song].marker].number);
    return o != nullptr ? o->atEnd : SongEnd::Between;
}

void AppSession::setSongEnd (int song, SongEnd end)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size()) || songEnd (song) == end) return;
    const int number = set().markers[(size_t) songs[(size_t) song].marker].number;
    edit ("The lights after the song", [number, end] (ShowSet& s) { s.optionsFor (number).atEnd = end; });
}

void AppSession::setDarkBeforeFirstSong (bool dark)
{
    if (darkBeforeFirstSong() == dark) return;
    edit (dark ? "Dark before the first song" : "The between-songs look before the first song", [dark] (ShowSet& s) { s.darkBeforeFirstSong = dark; });
    // standing before the first song (nothing played yet): the lights show it now
    const auto songs = songsOf (set());
    if (! isPlaying() && processor.standStill.wanted() != StandStill::Mode::Show
        && (songs.empty() || position() <= set().songEntry (songs[0].start, -1.0e18) + 0.01))
        processor.standStill.set (dark ? StandStill::Mode::Dark : StandStill::Mode::Between);
}

void AppSession::panic()
{
    stop();
    setBlackout (true);
}

void AppSession::control (Control c)
{
    switch (c)
    {
        case Control::PlayStop:   togglePlay(); break;
        case Control::Play:       play(); break;
        case Control::Stop:       stop(); break;
        case Control::NextSong:   stepSong (+1); break;
        case Control::PrevSong:   stepSong (-1); break;
        case Control::NextPart:   stepPart (+1); break;
        case Control::PrevPart:   stepPart (-1); break;
        case Control::HelixAgain: helixAgain(); break;
        case Control::Record:     toggleRecord(); break;
        case Control::Panic:
        {
            // a foot lands on the wrong switch more often than a finger: twice within a second
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (blackout()) setBlackout (false);
            else if (now - panicArmedAt < 1000.0) { panicArmedAt = 0.0; panic(); }
            else { panicArmedAt = now; notice ("Stop + blackout: press again now."); }
            break;
        }
        default:
            if (const int pad = (int) c - (int) Control::Pad1; pad >= 0) player.triggerSample (pad);
            break;
    }
    sendChangeMessage();
}

void AppSession::notice (const juce::String& text)
{
    noticeText = text;
    noticeAt = juce::Time::getMillisecondCounterHiRes();
}

juce::String AppSession::stageNotice() const
{
    return noticeAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - noticeAt < 6000.0 ? noticeText : juce::String();
}

int AppSession::currentSong()
{
    return songAtPlace (set(), songsOf (set()), position());
}

void AppSession::goToSong (int song, bool andPlay)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return;
    // while it plays: a jump, and it goes on playing (no stop in between, and no gig check in the way: a Helix that
    // came unplugged mid-show mustn't keep the next song from starting)
    seek (set().songEntry (songs[(size_t) song].start, song > 0 ? songs[(size_t) song - 1].start : -1.0e18));   // (with its spoken cue)
    // standing still the lights go to the song too (playing, the song's own song select and part notes take them)
    if (! isPlaying())
        if (const int inShow = showSong (song); inShow >= 0 && inShow != processor.getCurrentSong()) processor.goToSongStandingStill (inShow);
    if (andPlay && ! isPlaying())
    {
        // (asked for by name: also a song that's left out tonight)
        playLeftOut = true;
        play();
        playLeftOut = false;
    }
}

bool AppSession::leftOutTonight (int song)
{
    const auto songs = songsOf (set());
    return juce::isPositiveAndBelow (song, (int) songs.size()) && notTonight (set(), songs[(size_t) song]);
}

void AppSession::stepSong (int delta)
{
    const auto songs = songsOf (set());
    if (songs.empty()) return;
    // (waiting where a spoken cue opens the next song, the set is at that song: SONG >> goes to the one after it)
    int now = songAtPlace (set(), songs, position());
    // back: first to this song's start, then to the one before
    if (delta < 0 && now >= 0 && position() > songs[(size_t) now].start + 1.0) delta = 0;
    const int wanted = juce::jlimit (0, (int) songs.size() - 1, juce::jmax (0, now) + delta);
    if (delta == 0) { goToSong (wanted); return; }
    // the last song (or the first): nothing to go to; say so instead of jumping back to this song's start
    if (wanted == now)
    {
        notice (delta > 0 ? "\"" + songs[(size_t) now].name + "\" is the last song of the set." : "This is the first song of the set.");
        return;
    }
    // songs left out tonight are passed over; none that way: the set stays where it is
    if (const int to = songTonight (set(), songs, wanted, delta); to >= 0) goToSong (to);
    else if (wanted != now) notice (delta > 0 ? "No song after this one is played tonight." : "No song before this one is played tonight.");
}

bool AppSession::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode());
    if (mods.isCommandDown())
    {
        if (c == 's') { if (mods.isShiftDown()) saveAs(); else save(); return true; }
        if (c == 'o') { openSet(); return true; }
        if (c == 'n') { newSet(); return true; }
        if (c == 'z') { if (mods.isShiftDown()) redo(); else undo(); return true; }
        return false;
    }
    if (mods.isAltDown() || mods.isCtrlDown()) return false;
    const int code = k.getKeyCode();
    // the arrows as in Stage mode: Left / Right the song, Up / Down the part (a page that has a use for them, like the
    // Timeline with hits picked, takes them first); Page Up / Down the song too (a laptop may have no such keys)
    const bool arrow = code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey || code == juce::KeyPress::downKey;
    if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey
        || code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey || arrow)
    {
        if (keyRepeated (code)) return true;   // held: the first press was the press
        if (code == juce::KeyPress::spaceKey)         { if (stageUp) togglePlay(); else togglePause(); }
        else if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
        {
            // the first / last song that is played tonight
            const auto songs = songsOf (set());
            const bool home = code == juce::KeyPress::homeKey;
            if (const int to = songTonight (set(), songs, home ? 0 : (int) songs.size() - 1, home ? +1 : -1); to >= 0) goToSong (to);
        }
        else if (code == juce::KeyPress::pageUpKey || code == juce::KeyPress::leftKey)   stepSong (-1);
        else if (code == juce::KeyPress::upKey)                                           stepPart (-1);
        else if (code == juce::KeyPress::downKey)                                         stepPart (+1);
        else                                                                              stepSong (+1);
        return true;
    }
    return padKeyPressed (k);
}

bool AppSession::keyRepeated (int code)
{
    // A repeat: the key was pressed before, is still down, and its last press or repeat isn't long ago (the system's
    // longest wait before it repeats a key is 2 s). The time matters when a release went unheard (the window lost
    // the keyboard while the key was down): the key then looks held for good, and its next real press must count.
    const double now = juce::Time::getMillisecondCounterHiRes();
    const auto at = std::find_if (transportKeysDown.begin(), transportKeysDown.end(), [code] (const HeldKey& k) { return k.code == code; });
    if (at != transportKeysDown.end())
    {
        const bool repeat = keyIsDown (code) && now - at->lastMs < 2500.0;
        at->lastMs = now;
        return repeat;
    }
    transportKeysDown.push_back ({ code, now });
    return false;
}

bool AppSession::padKeyPressed (const juce::KeyPress& k)
{
    if (k.getModifiers().isCommandDown() || k.getModifiers().isAltDown() || k.getModifiers().isCtrlDown()) return false;
    const auto& pads = set().samplePads;
    for (size_t i = 0; i < pads.size(); ++i)
        if (pads[i].key != 0 && pads[i].key == k.getKeyCode() && pads[i].file.isNotEmpty())
        {
            // a key that's held repeats itself: that isn't pressing the pad again
            const int code = pads[i].key;
            if (std::any_of (keysDown.begin(), keysDown.end(), [code] (const KeyDown& d) { return d.code == code; })) return true;
            keysDown.push_back ({ code, (int) i, pads[i].hold });
            player.triggerSample ((int) i);
            return true;
        }
    return false;
}

void AppSession::keysChanged()
{
    transportKeysDown.erase (std::remove_if (transportKeysDown.begin(), transportKeysDown.end(), [this] (const HeldKey& k) { return ! keyIsDown (k.code); }),
                             transportKeysDown.end());
    for (size_t i = keysDown.size(); i-- > 0;)
    {
        if (keyIsDown (keysDown[i].code)) continue;
        if (keysDown[i].hold) player.stopSample (keysDown[i].pad);   // a hold pad plays while its key is held
        keysDown.erase (keysDown.begin() + (long) i);
    }
}

//==============================================================================
std::vector<GigItem> AppSession::gigCheck()
{
    GigInput in;
    in.deviceOpen = engine.isOpen();
    in.deviceName = engine.deviceName();
    in.deviceError = engine.deviceError();
    in.wantedDevice = engine.wantedDevice();
    in.numOutputs = engine.numOutputs();
    in.sampleRate = engine.sampleRate();
    in.bufferSize = engine.bufferSize();
    in.cpu = engine.cpu();
    in.dropouts = engine.dropouts();
    in.midiOutputs = engine.midiOutputs();
    in.midiInputs = engine.midiInputs();
    in.padInputs = engine.padInputs();
    const auto out = processor.readShow ([] (const Show& s) { return s.output; });
    in.lightsMode = (int) out.mode;
    in.lightsDevice = out.deviceName;
    in.lightsAppDevice = engine.lightsDevice();
    in.lightsHealthy = processor.isOutputHealthy();
    in.lightsStatus = processor.getOutputStatus();
    in.exists = [] (const juce::File& f) { return f.existsAsFile(); };
    {
        // the files' sample rates, the one most clips have first
        std::vector<std::pair<double, int>> counts;
        for (const auto& t : set().tracks)
            for (const auto& c : t.clips)
                if (const double r = fileRate (set().resolve (c.file)); r > 0.0)
                {
                    auto it = std::find_if (counts.begin(), counts.end(), [r] (const auto& e) { return e.first == r; });
                    if (it == counts.end()) counts.push_back ({ r, 1 });
                    else ++it->second;
                }
        std::stable_sort (counts.begin(), counts.end(), [] (const auto& a, const auto& b) { return a.second > b.second; });
        for (const auto& e : counts) in.fileRates.push_back (e.first);
    }
    in.voicesMissing = voicesMissing();
    in.loading = loadingTicks >= 2 && ! player.loaded();
    in.placeChosen = placeChosen();
    in.placeInterface = layout().deviceName;
    in.placeRigMissing = placeRigMissing();
    TimelineData data;   // the Hedron track, for the strobe in each song
    if (const int t = set().hedronTrack(); t >= 0) data.items = set().tracks[(size_t) t].midiItems;
    std::sort (data.items.begin(), data.items.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
    // the set's songs, for the light show's health (each with the show's song it is, for its strobe)
    std::vector<HealthSong> healthSongs;
    const auto songInfos = songsOf (set());
    for (const auto& sg : songInfos)
        healthSongs.push_back ({ sg.name, sg.start, sg.end, -1, notTonight (set(), sg) });
    const auto& marks = set().markers;
    const auto openedRig = processor.rigAsOpened (processor.readShow ([] (const Show& sh) { return sh.rigName(); }));
    processor.readShow ([&in, &data, &healthSongs, &songInfos, &marks, &openedRig] (const Show& sh)
    {
        in.rigs = (int) sh.rigs.size();
        in.rigName = sh.rigName();
        in.rigChanged = openedRig.has_value() && rigSignature (*openedRig) != rigSignature (sh.types, sh.fixtures);
        for (const auto& f : sh.fixtures)
            if (const auto* t = sh.typeOf (f); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0)
                if (! f.cal.aligned && f.cal.panOffset == 0 && f.cal.tiltOffset == 0 && ! f.cal.panInvert)   // (aligned the old way counts)
                    in.headsNotSetUp.add (f.name);
        for (const auto& look : sh.looksMadeElsewhere())
        {
            const auto name = presetLabel (look.index) + (look.name.isNotEmpty() ? " " + look.name : juce::String());
            in.looksForOtherRigs.add (name + " (" + look.rig + ")");
            if (look.dark) in.looksDarkHere.add (name);
        }
        // the light show's health (the Hedron track's parts and pad hits, measured on the rig in use)
        for (size_t i = 0; i < healthSongs.size(); ++i)
        {
            const auto& info = songInfos[i];
            const int region = juce::isPositiveAndBelow (info.marker, (int) marks.size()) ? marks[(size_t) info.marker].number : -1;
            for (int k = 0; k < (int) sh.songs.size() && healthSongs[i].showSong < 0; ++k)
                if (region >= 0 && sh.songs[(size_t) k].region == region) healthSongs[i].showSong = k;
            for (int k = 0; k < (int) sh.songs.size() && healthSongs[i].showSong < 0; ++k)
                if (sh.songs[(size_t) k].name.equalsIgnoreCase (info.name)) healthSongs[i].showSong = k;
        }
        if (sh.lightAdvice) in.health = showHealth (buildLanes (data, sh), sh, healthSongs);   // (switched off: no advice on the show)
        return 0;
    });
    return app::gigCheck (set(), layout(), outputNames(), in);
}

//==============================================================================
juce::File AppSession::voiceFolder()
{
    if (set().cues.folder.isNotEmpty()) return set().resolve (set().cues.folder);
    const auto voice = settings.voice();
    return AppSettings::voiceFolder().getChildFile (voice.isEmpty() ? juce::String ("Default voice") : juce::File::createLegalFileName (voice));
}

int AppSession::voicesMissing()
{
    if (! set().cues.on && ! showNeedsVoices (set())) return 0;
    const auto folder = voiceFolder();
    int n = 0;
    for (const auto& w : cueWords (set()))
        if (! VoiceThread::has (folder, w.stem)) ++n;
    return n;
}

void AppSession::makeVoices()
{
    if (makingVoices()) return;
    if (voiceThread != nullptr)
    {
        // the last run is done: what it couldn't say isn't tried again and again
        voiceFailed.addArray (voiceThread->failed);
        if (voiceThread->problem.isNotEmpty()) voiceProblem = voiceThread->problem;
        voiceThread.reset();
    }
    std::vector<CueWord> todo;
    const auto folder = voiceFolder();
    // the count made before it was said quicker: made again once (only in Hedron's own voice folder, never in yours)
    if (set().cues.folder.isEmpty() && ! folder.getChildFile (".quick count").existsAsFile())
    {
        if (folder.isDirectory())
            for (const auto& f : folder.findChildFiles (juce::File::findFiles, false))
                if (isCountWord (f.getFileNameWithoutExtension())) f.deleteFile();
        folder.createDirectory();
        folder.getChildFile (".quick count").create();
    }
    for (const auto& w : cueWords (set()))
        if (! VoiceThread::has (folder, w.stem) && ! voiceFailed.contains (w.stem)) todo.push_back (w);
    if (todo.empty()) return;
    voiceProblem.clear();
    voiceThread = std::make_unique<VoiceThread> (folder, std::move (todo), settings.voice());
    voiceThread->startThread();
}

juce::StringArray AppSession::voices() { return voiceList; }

void AppSession::readVoices()
{
    if (voiceListRead || voiceLister != nullptr) return;
    voiceLister = std::make_unique<VoiceListThread> (juce::WeakReference<AppSession> (this));
    voiceLister->startThread (juce::Thread::Priority::low);
}

void AppSession::previewFile (const juce::File& f, Role role)
{
    auto outs = layout().outputs[(size_t) role];
    if (outs.empty()) outs = { TrackOutput {} };   // not in the layout: still hear it, on 1/2
    previewFileTo (f, outs);
}

juce::File AppSession::roleVoiceFolder()
{
    const auto voice = settings.voice();
    return AppSettings::voiceFolder().getChildFile (voice.isEmpty() ? juce::String ("Default voice") : juce::File::createLegalFileName (voice));
}

juce::File AppSession::roleVoiceFile (Role role)
{
    const auto folder = roleVoiceFolder();
    const auto stem = cueStem (roleWord (role));
    for (auto* ext : { ".wav", ".aiff", ".aif", ".mp3", ".flac", ".ogg" })
        if (const auto f = folder.getChildFile (stem + ext); f.existsAsFile()) return f;
    return {};
}

bool AppSession::roleVoicesReady()
{
    for (int r = 0; r < kRoles; ++r) if (roleVoiceFile ((Role) r) == juce::File()) return false;
    return true;
}

void AppSession::makeRoleVoices()
{
    if (roleVoiceThread != nullptr && roleVoiceThread->isThreadRunning()) return;
    std::vector<CueWord> todo;
    for (int r = 0; r < kRoles; ++r)
        if (roleVoiceFile ((Role) r) == juce::File()) todo.push_back ({ roleWord ((Role) r), cueStem (roleWord ((Role) r)) });
    if (todo.empty()) return;
    roleVoiceThread = std::make_unique<VoiceThread> (roleVoiceFolder(), std::move (todo), settings.voice());
    roleVoiceThread->startThread();
}

void AppSession::speakRole (Role role, const std::vector<TrackOutput>& outs)
{
    if (outs.empty()) { lastSpoken = "nothing"; return; }
    if (const auto f = roleVoiceFile (role); f != juce::File())
    {
        lastSpoken = roleWord (role);
        previewFileTo (f, outs);
        return;
    }
    // no voice yet (it's being made), or this computer has none: the tone
    lastSpoken = "tone";
    for (const auto& o : outs) engine.testTone (o);
    makeRoleVoices();
}

void AppSession::previewFileTo (const juce::File& f, std::vector<TrackOutput> outs)
{
    std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
    if (reader == nullptr) return;
    const int length = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 20.0));
    juce::AudioBuffer<float> buffer (1, juce::jmax (1, length));
    juce::AudioBuffer<float> all ((int) reader->numChannels, juce::jmax (1, length));
    reader->read (&all, 0, length, 0, true, true);
    buffer.clear();
    for (int c = 0; c < all.getNumChannels(); ++c)
        buffer.addFrom (0, 0, all, c, 0, length, 1.0f / (float) all.getNumChannels());
    engine.preview (std::move (buffer), reader->sampleRate, outs);
}

void AppSession::previewCue (const juce::String& text)
{
    const auto folder = voiceFolder();
    const auto stem = cueStem (text);
    for (auto* ext : { ".wav", ".aiff", ".aif", ".mp3", ".flac", ".ogg" })
        if (const auto f = folder.getChildFile (stem + ext); f.existsAsFile()) { previewFile (f, Role::Cues); return; }
    makeVoices();
}

//==============================================================================
void AppSession::timerCallback()
{
    ++ticks;
    engine.standInBpm.store (set().tempo.bpmAt (position()));   // (for the lights while no interface runs)
    refreshAway();   // (a place edited, an interface remembered or forgotten)
    if (placeAway().isNotEmpty() && ! followTimer.isTimerRunning()) followTimer.startTimer (250);
    syncLightsLead();   // (does nothing unless Light timing changed)
    if (showBaselinePending && ticks >= 3) setSavedShow (showJson (false));
    if (ticks % 180 == 0) autosave();   // every three minutes
    else finishAutosave (false);
    loadingTicks = player.loaded() ? 0 : loadingTicks + 1;
    watchRecording();

    // the spoken cues: make what's missing, a moment after the set last changed
    if (voiceThread != nullptr && ! voiceThread->isThreadRunning())
    {
        const bool madeSome = voiceThread->made > 0;
        voiceFailed.addArray (voiceThread->failed);
        if (voiceThread->problem.isNotEmpty()) voiceProblem = voiceThread->problem;
        else if (! voiceThread->failed.isEmpty()) voiceProblem = "The computer's voice couldn't say: " + voiceThread->failed.joinIntoString (", ");
        voiceThread.reset();
        if (madeSome) pushSet();   // the player picks up the new files
        sendChangeMessage();
    }
    // (while the set plays it waits for the stop: a word added while playing is made then, not forgotten)
    if (voiceCountdown > 0 && --voiceCountdown == 0 && (set().cues.on || showNeedsVoices (set())))
    {
        if (isPlaying()) voiceCountdown = 1;
        else makeVoices();
    }
    if (! stageUp && ! toldLater.empty())
    {
        const auto told = toldLater;
        toldLater.clear();
        for (const auto& t : told) tell (t.title, t.text, t.warning);
    }
    if (ticks % 2 == 0)
    {
        checkShowLater();     // (a light show changed by the plugin's own pages or the lights' MIDI, its answer comes on its own)
        sendChangeMessage();  // the title's star, the gig check's light
    }
}

//==============================================================================
// Recording (REC)

namespace
{
juce::String recClock (double seconds)
{
    const int s = (int) std::floor (std::max (0.0, seconds));
    return s >= 3600 ? juce::String (s / 3600) + ":" + juce::String ((s / 60) % 60).paddedLeft ('0', 2) + ":" + juce::String (s % 60).paddedLeft ('0', 2)
                     : juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

/** The folder, or the nearest one above it that is there (to ask the disk how full it is). */
juce::File existingAbove (juce::File f)
{
    while (! f.isDirectory() && f.getParentDirectory() != f) f = f.getParentDirectory();
    return f;
}
}

AppSession::Rec AppSession::recState() const
{
    if (! engine.recorder.armed()) return Rec::Off;
    return engine.recorder.recording() ? Rec::Recording : Rec::Ready;
}

juce::String AppSession::recText() const
{
    switch (recState())
    {
        case Rec::Off:       return "REC";
        case Rec::Ready:     return "REC ready";
        case Rec::Recording: return "REC " + recClock (engine.recorder.takeSeconds());
    }
    return "REC";
}

juce::String AppSession::recDetail() const
{
    if (recState() == Rec::Off) return lastTakeSaid;
    juce::StringArray parts;
    if (const auto e = engine.recorder.writerError(); e.isNotEmpty()) parts.add (e);
    if (secondsLeft >= 0.0) parts.add (TakeRecorder::timeLeftText (secondsLeft) + " left on the disk");
    if (const int d = engine.recorder.dropped(); d > 0) parts.add (juce::String (d) + (d == 1 ? " dropout" : " dropouts") + " (the disk is slow)");
    if (engine.recorder.options().whole) parts.add ("the whole rehearsal");
    return parts.joinIntoString (", ");
}

std::vector<RecordInput> AppSession::recordInputs()
{
    auto ins = layout().record;
    const int n = engine.inputsOfInterface();
    for (int c = 0; c < n; ++c)
        if (std::none_of (ins.begin(), ins.end(), [c] (const RecordInput& r) { return r.channel == c; }))
            ins.push_back ({ c, "Input " + juce::String (c + 1), false });
    std::sort (ins.begin(), ins.end(), [] (const RecordInput& a, const RecordInput& b) { return a.channel < b.channel; });
    for (auto& r : ins) if (r.name.trim().isEmpty()) r.name = "Input " + juce::String (r.channel + 1);
    return ins;
}

void AppSession::setRecordInputs (const std::vector<RecordInput>& ins)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].record == ins) return;
    all[(size_t) at].record = ins;
    settings.setLayouts (all);
    // (a place that wasn't picked yet is picked by setting up what it records)
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    updateInputs();
    sendChangeMessage();
}

void AppSession::setRecordSetupOpen (bool open)
{
    recordSetupOpen = open;
    updateInputs();
}

void AppSession::updateInputs()
{
    const auto place = layout();
    const bool ticked = std::any_of (place.record.begin(), place.record.end(), [] (const RecordInput& r) { return r.on; });
    const bool want = ticked || recordSetupOpen || engine.recorder.armed();
    // (opening the inputs restarts the interface for a moment: not while the set plays; the timer tries again)
    if (want != engine.inputsWanted() && ! isPlaying()) engine.setInputsWanted (want);
}

void AppSession::toggleRecord()
{
    auto& rec = engine.recorder;
    if (rec.armed())
    {
        const bool was = rec.recording();
        rec.disarm();
        notice (was ? juce::String ("Recording stopped: the take is written out.") : juce::String ("REC is off."));
        sendChangeMessage();
        return;
    }
    std::vector<TakeRecorder::Input> inputs;
    for (const auto& r : recordInputs())
        if (r.on) inputs.push_back ({ r.channel, r.name });
    if (inputs.empty())
    {
        if (stageUp || ! onShowRecord) notice ("Nothing to record yet: tick the inputs first (Set menu > Record...).");
        else onShowRecord ("record");
        sendChangeMessage();
        return;
    }
    if (engine.numInputs() <= 0)
    {
        updateInputs();
        if (engine.numInputs() <= 0)
        {
            notice (isPlaying() ? juce::String ("The inputs open when the set stands still: press REC again then.")
                                : "\"" + engine.deviceName() + "\" has no inputs open: nothing to record from.");
            sendChangeMessage();
            return;
        }
    }
    const auto root = settings.recordingsFolder();
    const auto free = existingAbove (root).getBytesFreeOnVolume();
    const double left = TakeRecorder::secondsLeft (free, (int) inputs.size(), engine.sampleRate());
    if (left < 60.0)
    {
        notice ("The disk is full: less than a minute of recording fits. Pick another recordings folder (Set menu > Record...).");
        sendChangeMessage();
        return;
    }
    TakeRecorder::Options o;
    o.root = root;
    o.setName = setName();
    o.setFile = set().file;
    o.place = layout().name;
    o.interfaceName = engine.deviceName();
    o.inputs = inputs;
    o.sampleRate = engine.sampleRate();
    o.latencyIn = engine.inputLatency();
    o.latencyOut = engine.outputLatencySamples();
    o.whole = settings.recordWhole();
    rec.setSet (set());
    if (const auto error = rec.arm (o); error.isNotEmpty())
    {
        notice ("REC: " + error);
        sendChangeMessage();
        return;
    }
    secondsLeft = left;
    lastTakeSaid.clear();
    if (left < 30.0 * 60.0) notice ("REC: only " + TakeRecorder::timeLeftText (left) + " of recording fit on the disk.");
    sendChangeMessage();
}

void AppSession::watchRecording()
{
    auto& rec = engine.recorder;
    for (const auto& take : rec.takesDone())
    {
        lastTake = take.folder;
        lastTakeSaid = "Last take: \"" + take.folder.getFileName() + "\", " + recClock (take.seconds)
                     + (take.error.isNotEmpty() ? ". " + take.error : take.droppedBlocks > 0 ? ", " + juce::String (take.droppedBlocks) + " dropouts" : juce::String());
        sendChangeMessage();
    }
    if (rec.armed())
    {
        // the interface changed under it (another rate, unplugged): the take ends here
        if (! engine.soundRunning() || std::abs (engine.sampleRate() - rec.options().sampleRate) > 0.5)
        {
            rec.disarm();
            notice ("Recording stopped: the interface changed (" + (engine.soundRunning() ? juce::String ("another sample rate") : juce::String ("no sound")) + ").");
        }
        // the disk: every few seconds
        if (ticks % 3 == 0)
        {
            const auto free = existingAbove (rec.options().root).getBytesFreeOnVolume();
            secondsLeft = TakeRecorder::secondsLeft (free, (int) rec.options().inputs.size(), rec.options().sampleRate);
            if (secondsLeft < 30.0 && rec.recording()) { rec.disarm(); notice ("Recording stopped: the disk is full."); }
        }
    }
    updateInputs();
}

int AppSession::useAsDrumStems (const TakeRecorder::TakeFolder& take, const std::vector<int>& kinds)
{
    int added = 0;
    edit ("Drum stems from a recording", [&] (ShowSet& s) { added = TakeRecorder::addDrumStems (s, take, kinds); });
    return added;
}

} // namespace sl::app
