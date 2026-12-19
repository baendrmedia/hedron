#include "FilePick.h"
#include "AppSession.h"
#include "RigChanges.h"
#include "AppAsk.h"
#include "RppExport.h"
#include "RppImport.h"
#include "HostText.h"
#include "LineUp.h"
#include "Timeline.h"
#include "SetCollect.h"
#include "SongLevels.h"
#include <thread>
#include "DemoSet.h"
#include "AppSessionThreads.h"

namespace sl::app
{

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
    else if (part >= 0) notice ("This part has no place in the song yet (no part note on the Timeline): the lights changed, the set stays.");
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
        if (hearWhenMade.isNotEmpty())
        {
            if (const auto f = voiceFileFor (voiceFolder(), hearWhenMade); f != juce::File()) previewFile (f, Role::Cues);
            hearWhenMade.clear();
        }
        sendChangeMessage();
    }
    // the set was saved (or saved somewhere else): its voice folder is another one now
    if (voiceFolder() != pushedVoiceFolder) pushSet();
    pollVoiceTake();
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

} // namespace sl::app
