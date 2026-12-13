#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Timeline.h"

using namespace sl;

HedronProcessor::HedronProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "params", createLayout())
{
    masterParam   = params.getRawParameterValue (paramMaster);
    blackoutParam = params.getRawParameterValue (paramBlackout);

    engine.setStandStill (&standStill);
    {
        const juce::ScopedLock sl (showLock);
        addFactoryLibraryLocked();   // a fresh Hedron starts with the factory looks and pads
        rebuildMasksLocked();
    }

    output = std::make_unique<OutputThread> ([this] (DmxFrame& f, ChannelMask& m)
    {
        const juce::SpinLock::ScopedLockType l (frameLock);
        pickLocked (juce::Time::getMillisecondCounterHiRes(), &f, nullptr);
        m = latestPatched;
    });

    weakSelf = this;
    lastTimerMs = juce::Time::getMillisecondCounterHiRes();
    startTimer (25);

    // Standalone app: open a .slshow passed on the command line ("Open with", or a double-click on Windows).
    // Deferred so it wins over the state the standalone wrapper restores right after construction.
    if (juce::PluginHostType::getPluginLoadedAs() == wrapperType_Standalone)
        juce::MessageManager::callAsync ([safe = juce::WeakReference<HedronProcessor> (this)]
        {
            if (safe == nullptr) return;
            for (auto arg : juce::JUCEApplicationBase::getCommandLineParameterArray())
            {
                juce::File f = juce::File::isAbsolutePath (arg.unquoted()) ? juce::File (arg.unquoted())
                                                                           : juce::File::getCurrentWorkingDirectory().getChildFile (arg.unquoted());
                if ((f.hasFileExtension ("hedron") || f.hasFileExtension ("slshow")) && f.existsAsFile())
                {
                    juce::String err;
                    safe->loadShowFile (f, err);
                    break;
                }
            }
        });
}

HedronProcessor::~HedronProcessor()
{
    stopTimer();
    weakSelf = nullptr;
    masterReference.clear();   // calls still on their way to the message thread find nothing
    output.reset();
}

juce::AudioProcessorValueTreeState::ParameterLayout HedronProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { paramMaster, 1 }, "Master",
                                                             juce::NormalisableRange<float> (0.0f, 1.0f), 1.0f));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { paramBlackout, 1 }, "Blackout", false));
    return layout;
}

bool HedronProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo() && ! out.isDisabled())
        return false;
    return layouts.getMainInputChannelSet() == out || layouts.getMainInputChannelSet().isDisabled();
}

void HedronProcessor::prepareToPlay (double sr, int)
{
    sampleRate = sr > 0 ? sr : 44100.0;
    updateLatency();
    resetPluginEncoder.store (true);
    pendingMidiIn.ensureSize (8192);   // no allocation on the audio thread when cues have to wait
    liveMidiIn.ensureSize (4096);
    pendingLiveIn.ensureSize (8192);
}

//==============================================================================
void HedronProcessor::rebuildMasksLocked()
{
    show.buildMasks (intensityMask, patchedMask);
    standStill.rebuild (show);   // the between-songs look for these lights
    corrections = show.buildCorrections();
    {
        const juce::SpinLock::ScopedLockType l (frameLock);
        latestPatched = patchedMask;
    }
    // (pluginOutSettings is the audio thread's alone: processBlock takes its copy of show.output at every block)
    resetPluginEncoder.store (true);
}

void HedronProcessor::handleMidiIn (const juce::MidiBuffer& midi, bool live)
{
    // called with showLock held
    const auto& mi = show.midiIn;

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (mi.channel != 0 && m.getChannel() != mi.channel)
            continue;

        const int song = currentSong.load();
        const bool songMode = mi.notesSelectParts && juce::isPositiveAndBelow (song, (int) show.songs.size());

        // flash pads have their own note range
        const int flashIdx = mi.flashFirstNote >= 0 ? m.getNoteNumber() - mi.flashFirstNote : -1;
        if ((m.isNoteOn() || m.isNoteOff()) && juce::isPositiveAndBelow (flashIdx, kNumFlashes))
        {
            const bool latch = show.flashes[(size_t) flashIdx].latch;
            if (m.isNoteOn())
            {
                engine.setFlashSpeed (flashIdx, speedForVelocity (m.getVelocity()));   // the hit's own effect speed
                if (latch) engine.toggleFlash (flashIdx);
                else engine.setFlash (flashIdx, true);
            }
            else if (! latch)
                engine.setFlash (flashIdx, false);
            // recording on the Timeline tab: the press goes to the take (the timeline leaves out the item's own notes)
            if (recordingPresses.load() && learnBlockStart >= 0.0)
            {
                const auto scope = pressFifo.write (1);
                if (scope.blockSize1 > 0)
                    pressBuffer[(size_t) scope.startIndex1] = { learnBlockStart + meta.samplePosition / sampleRateForLearning, flashIdx, m.isNoteOn() };
            }
            continue;
        }

        if (m.isNoteOn())
        {
            const int idx = m.getNoteNumber() - mi.firstNote;
            if (songMode)
            {
                goToPartLocked (song, idx);
                engine.setLookSpeed (speedForVelocity (m.getVelocity()));   // this part change's own effect speed
                // learn where the part starts in the timeline, to the sample: stage mode can then send REAPER there
                // Only from a note inside the song's own region: a song's closing cue that lies on the next song's
                // start (or a part note sent again after a jump there) is heard with the song before still current,
                // and would move that song's part to the next song's start. Not from the app's chase either (the
                // part sent again at the place a jump landed on).
                if (! live && learnBlockStart >= 0.0 && learnPartStarts.load (std::memory_order_relaxed)
                    && juce::isPositiveAndBelow (idx, (int) show.songs[(size_t) song].parts.size()))
                {
                    auto& p = show.songs[(size_t) song].parts[(size_t) idx];
                    const double t = learnBlockStart + meta.samplePosition / sampleRateForLearning;
                    const auto region = juce::isPositiveAndBelow (song, (int) songRegions.size()) ? songRegions[(size_t) song] : std::pair (-1.0, -1.0);
                    const bool inItsSong = region.second <= region.first || (t >= region.first - 0.010 && t < region.second - 1.0e-4);
                    if (inItsSong && std::abs (p.seconds - t) > 0.02) p.seconds = t;
                }
            }
            else if (juce::isPositiveAndBelow (idx, kNumPresets))
            {
                currentPart.store (-1);
                engine.requestPreset (idx);
            }
        }
        else if (m.isProgramChange() && mi.programChange && ! live)
        {
            const int n = m.getProgramChangeNumber();
            if (mi.notesSelectParts && ! show.songs.empty())
                goToPartLocked (n, 0);
            else
            {
                currentPart.store (-1);
                engine.requestPreset (n);
            }
        }
        else if (m.isController())
        {
            const int cc = m.getControllerNumber();
            const float v = (float) m.getControllerValue() / 127.0f;
            const bool rising = m.getControllerValue() >= 64 && lastCCValue[(size_t) cc] < 64;
            lastCCValue[(size_t) cc] = (uint8_t) m.getControllerValue();
            if (live)
            {
                // the app's controller: Tap, Master and Blackout. Play / stop, the song and part steps are the foot
                // switch's commands (the app's own settings), not these numbers.
                if (cc == mi.tapCC && rising) tapLocked();
                if (cc == mi.masterCC)
                    if (auto* p = params.getParameter (paramMaster)) p->setValueNotifyingHost (v);
                if (cc == mi.blackoutCC)
                    if (auto* p = params.getParameter (paramBlackout)) p->setValueNotifyingHost (v >= 0.5f ? 1.0f : 0.0f);
                continue;
            }
            if (cc == mi.songCC && mi.songCC >= 0 && juce::isPositiveAndBelow (m.getControllerValue(), (int) show.songs.size())
                && m.getControllerValue() != currentSong.load())
                goToPartLocked (m.getControllerValue(), 0);
            if (cc == mi.nextCC && rising) { stepPartLocked (+1); pendingStage.store ((int) StageCommand::SeekPart); }
            if (cc == mi.tapCC && rising) tapLocked();
            if (cc == mi.prevCC && rising) { stepPartLocked (-1); pendingStage.store ((int) StageCommand::SeekPart); }
            if (rising)
            {
                // stage commands send OSC, which isn't for the audio thread: the timer runs them
                if (cc == mi.stagePlayCC)     { pendingStage.store ((int) StageCommand::PlayStop); pendingFromMidi = cc; }
                if (cc == mi.stageNextSongCC) { pendingStage.store ((int) StageCommand::NextSong); pendingFromMidi = cc; }
                if (cc == mi.stagePrevSongCC) { pendingStage.store ((int) StageCommand::PrevSong); pendingFromMidi = cc; }
                if (cc == mi.stagePanicCC) { pendingStage.store ((int) StageCommand::Panic); pendingFromMidi = cc; }
            }
            if (cc == mi.masterCC)
                if (auto* p = params.getParameter (paramMaster)) p->setValueNotifyingHost (v);
            if (cc == mi.blackoutCC)
                if (auto* p = params.getParameter (paramBlackout)) p->setValueNotifyingHost (v >= 0.5f ? 1.0f : 0.0f);
        }
    }
}

void HedronProcessor::appTransport (const juce::String& address, double value)
{
    // the Hedron app: Stage mode's REAPER messages move the app's own transport (on the message thread)
    juce::MessageManager::callAsync ([this, address, value]
    {
        auto& r = reaper;
        if (address == "/play" || address == "/record") r.play();
        else if (address == "/stop") r.stop();
        else if (address == "/time") r.seek (value);
        else if (address == "/region")
        {
            std::vector<sl::TimelineMarker> marks;
            r.readMarkers (marks);
            for (const auto& m : marks)
                if (m.region && m.number == (int) value) { r.seek (m.time); break; }
        }
    });
}

void HedronProcessor::sendOsc (const juce::String& address, std::optional<int> value)
{
    if (reaper.isApp()) { appTransport (address, value.value_or (0)); return; }
    const int port = readShow ([] (const sl::Show& s) { return s.midiIn.oscPort; });
    if (port <= 0) return;
    const juce::ScopedLock sl (oscLock);
    if (oscConnectedPort != port)
    {
        osc.disconnect();
        oscConnectedPort = osc.connect ("127.0.0.1", port) ? port : -1;
    }
    if (oscConnectedPort < 0) return;
    juce::OSCMessage m { juce::OSCAddressPattern (address) };
    if (value) m.addInt32 (*value);
    osc.send (m);
}

juce::String HedronProcessor::getStageWarning() const
{
    const juce::ScopedLock sl (warnLock);
    return stageWarning;
}

void HedronProcessor::stageLog (const juce::String& what)
{
    auto f = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Application Support/Hedron/stage.log" : "Hedron/stage.log");
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 200000) f.deleteFile();
    f.appendText (juce::Time::getCurrentTime().toString (true, true, true, true) + "  " + what
                  + "  (REAPER " + (hostPlaying.load() ? "playing" : "stopped") + ", OSC port "
                  + juce::String (readShow ([] (const sl::Show& s) { return s.midiIn.oscPort; })) + ")\n");
}

void HedronProcessor::stage (StageCommand c)
{
    {
        const juce::ScopedLock sl (warnLock);
        stageWarning.clear();
    }
    static const char* names[] = { "play/stop", "play", "stop", "next song", "previous song", "stop + blackout", "go to part" };
    stageLog (juce::String ("stage: ") + names[(int) c]);
    // the app: its own rules for play, stop and the song jumps (the same as its transport bar's), on the message thread
    if (reaper.isApp() && appHooks != nullptr && appHooks->stage && c != StageCommand::SeekPart)
    {
        juce::MessageManager::callAsync ([weak = weakSelf, c] { if (weak != nullptr && weak->appHooks != nullptr && weak->appHooks->stage) weak->appHooks->stage (c); });
        return;
    }
    const int songs = readShow ([] (const sl::Show& s) { return (int) s.songs.size(); });
    switch (c)
    {
        case StageCommand::PlayStop:
        {
            // the app: its own transport says (it plays on while a stand-in clock runs the lights with no interface)
            const bool playing = reaper.isApp() ? reaper.transport().playing : hostPlaying.load();
            stage (playing ? StageCommand::Stop : StageCommand::Play);
            return;
        }
        case StageCommand::Play:
            // with Record on, REAPER records the armed tracks (the mixer's channels) while it plays the set
            recordAsked = isStageRecording();
            sendOsc (recordAsked ? "/record" : "/play");
            playAskedAt = juce::Time::getMillisecondCounterHiRes();
            break;
        case StageCommand::Stop:     sendOsc ("/stop"); break;
        case StageCommand::NextSong: if (currentSong.load() + 1 < songs) stageGoToSong (currentSong.load() + 1); break;
        case StageCommand::PrevSong: if (currentSong.load() > 0) stageGoToSong (currentSong.load() - 1); break;
        case StageCommand::SeekPart: stageSeekToCurrentPart(); break;
        case StageCommand::Panic:
            sendOsc ("/stop");
            if (auto* p = params.getParameter (paramBlackout)) p->setValueNotifyingHost (1.0f);
            break;
    }
}

void HedronProcessor::sendOscFloat (const juce::String& address, float value)
{
    if (reaper.isApp()) { appTransport (address, value); return; }
    const int port = readShow ([] (const sl::Show& s) { return s.midiIn.oscPort; });
    if (port <= 0) return;
    const juce::ScopedLock sl (oscLock);
    if (oscConnectedPort != port)
    {
        osc.disconnect();
        oscConnectedPort = osc.connect ("127.0.0.1", port) ? port : -1;
    }
    if (oscConnectedPort < 0) return;
    juce::OSCMessage m { juce::OSCAddressPattern (address) };
    m.addFloat32 (value);
    osc.send (m);
}

void HedronProcessor::stageSeekToCurrentPart()
{
    const int song = currentSong.load(), part = currentPart.load();
    const auto [seconds, label] = readShow ([song, part] (const sl::Show& s)
    {
        if (! juce::isPositiveAndBelow (song, (int) s.songs.size()) || ! juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
            return std::pair (-1.0, juce::String());
        const auto& p = s.songs[(size_t) song].parts[(size_t) part];
        return std::pair (p.seconds, p.label);
    });
    if (part < 0) return;
    stageLog ("stage: go to part " + juce::String (part + 1) + " at " + (seconds >= 0.0 ? juce::String (seconds, 2) + " s" : juce::String ("(unknown)")));
    if (seconds >= 0.0)
        sendOscFloat ("/time", (float) seconds);
    else
    {
        const juce::ScopedLock sl (warnLock);
        stageWarning = "Hedron doesn't know where \"" + label + "\" starts yet: play the song through once.";
        warnedAt = juce::Time::getMillisecondCounterHiRes();
    }
}

void HedronProcessor::stageGoToSong (int song)
{
    stageLog ("stage: go to song " + juce::String (song + 1));
    if (! juce::isPositiveAndBelow (song, readShow ([] (const sl::Show& s) { return (int) s.songs.size(); }))) return;
    if (reaper.isApp() && appHooks != nullptr && appHooks->stageGoToSong && appHooks->stageGoToSong (song)) return;
    if (hostPlaying.load()) sendOsc ("/stop");
    goToSong (song);
    sendOsc ("/region", song + 1);   // REAPER region number = song number (R1 = the first song)
}

void HedronProcessor::flashPressed (int i, float speed)
{
    const bool latch = readShow ([i] (const Show& s) { return juce::isPositiveAndBelow (i, (int) s.flashes.size()) && s.flashes[(size_t) i].latch; });
    engine.setFlashSpeed (i, speed);
    if (latch) engine.toggleFlash (i);
    else engine.setFlash (i, true);
}

void HedronProcessor::popLivePresses (std::vector<sl::LivePress>& out)
{
    const auto scope = pressFifo.read (pressFifo.getNumReady());
    for (int i = 0; i < scope.blockSize1; ++i) out.push_back (pressBuffer[(size_t) (scope.startIndex1 + i)]);
    for (int i = 0; i < scope.blockSize2; ++i) out.push_back (pressBuffer[(size_t) (scope.startIndex2 + i)]);
}

void HedronProcessor::flashReleased (int i)
{
    const bool latch = readShow ([i] (const Show& s) { return juce::isPositiveAndBelow (i, (int) s.flashes.size()) && s.flashes[(size_t) i].latch; });
    if (! latch) engine.setFlash (i, false);
}

void HedronProcessor::tapLocked()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    double bpm = 0.0;
    {
        const juce::SpinLock::ScopedLockType l (tapLock);
        if (numTaps > 0 && now - tapTimes[(size_t) (numTaps - 1)] < 150.0)
            return;        // switch bounce or a double trigger, not a real tap
        if (numTaps > 0 && now - tapTimes[(size_t) (numTaps - 1)] > 2000.0)
            numTaps = 0;   // a pause starts a new count
        if (numTaps == (int) tapTimes.size())
        {
            std::rotate (tapTimes.begin(), tapTimes.begin() + 1, tapTimes.end());
            --numTaps;
        }
        tapTimes[(size_t) numTaps++] = now;
        if (numTaps >= 2)
            bpm = 60000.0 * (numTaps - 1) / (tapTimes[(size_t) (numTaps - 1)] - tapTimes[0]);
    }

    show.midiIn.followHost = false;   // tapping means: use my tempo
    if (bpm > 0.0)
        show.midiIn.freeBpm = (float) juce::jlimit (30.0, 300.0, bpm);
    engine.syncToBeat();
}

void HedronProcessor::tap()
{
    {
        const juce::ScopedLock sl (showLock);
        tapLocked();
    }
    sendChangeMessage();
}

void HedronProcessor::restoreActiveLook (int preset, int song, int part)
{
    currentSong.store (song);
    currentPart.store (part);
    // on the part it was on: with the part (its ramp, fade out); else the look alone
    const bool onPart = readShow ([&] (const Show& s) { return s.presetForPart (song, part) == preset; });
    if (onPart) engine.requestPart (song, part, preset);
    else engine.requestPreset (preset);
}

void HedronProcessor::goToPartLocked (int song, int part)
{
    const int preset = show.presetForPart (song, part);
    if (preset < 0) return;
    currentSong.store (song);
    currentPart.store (part);
    engine.requestPart (song, part, preset);   // the part's own fade in, fade out and ramp come along
    engine.setLookSpeed (1.0f);   // a part change note sets its own speed right after
}

void HedronProcessor::stepPartLocked (int delta)
{
    const int song = currentSong.load();
    if (! juce::isPositiveAndBelow (song, (int) show.songs.size())) return;
    const int n = (int) show.songs[(size_t) song].parts.size();
    if (n == 0) return;
    const int cur = currentPart.load();
    const int next = cur < 0 ? (delta > 0 ? 0 : n - 1) : juce::jlimit (0, n - 1, cur + delta);
    goToPartLocked (song, next);
}

void HedronProcessor::goToSongStandingStill (int song)
{
    const auto still = standStill.wanted();
    goToPart (song, 0);
    standStill.set (still);   // (the same mode: the fade under way goes on)
}

void HedronProcessor::goToPart (int song, int part)
{
    standStill.set (StandStill::Mode::Show);   // a part picked by hand: the show's lights
    {
        const juce::ScopedLock sl (showLock);
        if (! juce::isPositiveAndBelow (song, (int) show.songs.size())) return;
        currentSong.store (song);
        if (show.presetForPart (song, part) < 0)
        {
            currentPart.store (-1);   // a song without parts yet: select it, keep the lights as they are
        }
        else
            goToPartLocked (song, part);
    }
    sendChangeMessage();
}

void HedronProcessor::stepPart (int delta)
{
    standStill.set (StandStill::Mode::Show);
    {
        const juce::ScopedLock wl (warnLock);   // a part step is a fresh action: old warnings go
        stageWarning.clear();
    }
    {
        const juce::ScopedLock sl (showLock);
        stepPartLocked (delta);
    }
    sendChangeMessage();
}

void HedronProcessor::computeFrame (double dt, std::optional<double> ppq, std::optional<double> bpm, double songSec)
{
    // called with engineLock held
    DmxFrame frame, preview;
    {
        const juce::ScopedTryLock sl (showLock);
        if (! sl.isLocked())
        {
            pendingDt += dt;   // the UI is editing; catch up next time
            return;
        }

        if (rewindPending.exchange (false))
        {
            Engine::FlashState fs;
            {
                const juce::SpinLock::ScopedLockType fl (frameLock);
                fs = rewindFlashes;
            }
            engine.restoreStoppedAt (fs);
        }

        Engine::Clock clock;
        clock.dtSeconds = dt + pendingDt;
        clock.hostPpq = ppq;
        clock.hostBpm = bpm;
        clock.songSeconds = songSec;
        pendingDt = 0.0;
        if (songSec >= 0.0 && ! partSpans.empty())
        {
            // the part playing: where it starts and ends in the song (the block of the part that's on)
            auto it = std::upper_bound (partSpans.begin(), partSpans.end(), songSec + 1.0e-4,
                                        [] (double t, const PartSpan& p) { return t < p.start; });
            if (it != partSpans.begin())
            {
                const auto& b = *std::prev (it);
                if (songSec < b.end + 0.05 && b.song == currentSong.load() && b.part == currentPart.load())
                {
                    clock.partStart = b.start;
                    clock.partEnd = b.end;
                }
            }
        }

        engine.setSong (currentSong.load());   // the looks that take a song's colours play in its palette
        engine.compute (show, intensityMask, masterParam->load(), blackoutParam->load() >= 0.5f, clock, frame);
        if (blackoutParam->load() < 0.5f)
        {
            if (workLight.load (std::memory_order_relaxed)) applyWorkLight (show, frame, kWorkLightLevel);
            else if (rehearsalShowing.load (std::memory_order_relaxed))
            {
                rehearsalBeat += dt * (bpm.has_value() && *bpm > 1.0 ? *bpm : 120.0) / 60.0;   // (a look's effects run at the tempo)
                applyRehearsalLights (show, frame, rehearsalBeat);
            }
        }
        applyBrightnessLimit (intensityMask, brightnessLimit.load (std::memory_order_relaxed), frame);
        applyTestLocked (frame);
        preview = frame;
        corrections.apply (frame);   // calibration only changes what the lights get, not the preview
    }

    // light timing: the lights later (positive) or the stage view later (negative: the host already sends the song
    // early, see updateLatency), each from the frames of the last moments
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float delay = lightDelayMs.load();
    const juce::SpinLock::ScopedLockType l (frameLock);
    if (songSec >= 0.0)
    {
        const int n = (int) songHistory.size();
        const auto& last = songHistory[(size_t) songHead];
        if (songCount > 0 && (songSec < last.sec - 0.0005 || songSec > last.sec + 0.25))
            songCount = 0;   // a jump (seek, loop): the frames before it aren't this moment's past
        if (songCount == 0 || songSec - last.sec >= 0.002)
        {
            songHead = (songHead + 1) % n;
            songCount = juce::jmin (songCount + 1, n);
        }
        auto& s = songHistory[(size_t) songHead];
        s.sec = songSec;
        s.preview = preview;
        s.flashes = engine.getFlashState();
        s.song = currentSong.load();
        s.part = currentPart.load();
        s.lookSpeed = engine.getLookSpeed();
        songPushedMs = now;
    }
    const float lag = outputLagMs.load();   // the app: the sound's way to the speakers (0 in a plugin)
    const double stamp = frameDueMs > 0.0 ? frameDueMs : now;
    if (delay == 0.0f && lag <= 0.0f && frameDueMs <= 0.0)
    {
        latestFrame = frame;
        previewFrame = preview;
        historyStale = true;
        return;
    }
    if (historyStale)
    {
        for (auto& f : frameHistory) f.ms = 0.0;   // frames from before the delay was on aren't the past of these
        historyStale = false;
    }
    // at most one frame per 2 ms, so the history reaches back half a second whatever the audio buffer size
    if (stamp - frameHistory[(size_t) historyHead].ms >= 2.0)
        historyHead = (historyHead + 1) % (int) frameHistory.size();
    auto& slot = frameHistory[(size_t) historyHead];
    slot.ms = stamp;
    slot.out = frame;
    slot.preview = preview;
    pickLocked (now, &latestFrame, &previewFrame);
}

const HedronProcessor::TimedFrame* HedronProcessor::dueLocked (double nowMs, double ago) const
{
    const int n = (int) frameHistory.size();
    const TimedFrame* oldest = nullptr;
    for (int k = 0; k < n; ++k)
    {
        const auto& f = frameHistory[(size_t) ((historyHead - k + n) % n)];
        if (f.ms <= 0.0) break;
        if (nowMs - f.ms >= ago) return &f;
        oldest = &f;
    }
    return oldest;
}

void HedronProcessor::pickLocked (double nowMs, DmxFrame* out, DmxFrame* preview) const
{
    // (no history in use: the frame as it was worked out)
    if (historyStale || frameHistory[(size_t) historyHead].ms <= 0.0)
    {
        if (out != nullptr && out != &latestFrame) *out = latestFrame;
        if (preview != nullptr && preview != &previewFrame) *preview = previewFrame;
        return;
    }
    const float delay = lightDelayMs.load(), lag = outputLagMs.load();
    if (out != nullptr)     if (const auto* f = dueLocked (nowMs, juce::jmax (0.0f, delay) + juce::jmax (0.0f, lag))) *out = f->out;
    if (preview != nullptr) if (const auto* f = dueLocked (nowMs, juce::jmax (0.0f, -delay))) *preview = f->preview;
}

void HedronProcessor::setLightDelay (float ms)
{
    ms = juce::jlimit (-250.0f, 250.0f, ms);
    editShow ([ms] (Show& s) { s.output.lightDelayMs = ms; });
    lightDelayMs.store (ms);
    updateLatency();
}

void HedronProcessor::updateLatency()
{
    // lights earlier: Hedron says it's that late, so the host sends it the song that much ahead
    const float delay = lightDelayMs.load();
    setLatencySamples (delay < 0.0f ? juce::roundToInt (-delay * 0.001 * sampleRate) : 0);
}

void HedronProcessor::applyTestLocked (DmxFrame& frame) const
{
    const auto mode = (TestMode) testMode.load();
    if (mode == TestMode::Off) return;

    for (int fi : testFixtures)
    {
        if (! juce::isPositiveAndBelow (fi, (int) show.fixtures.size())) continue;
        auto& f = show.fixtures[(size_t) fi];
        auto* t = show.typeOf (f);
        if (t == nullptr) continue;
        const auto aimIt = testAims.find (fi);
        const int pan = aimIt != testAims.end() ? aimIt->second.pan : testPan.load();
        const int tilt = aimIt != testAims.end() ? aimIt->second.tilt : testTilt.load();
        // where it points: the guided alignment's Position test, or a head aimed at a named position (Calibrate's
        // aiming, lit white: it has to point there too, or the beam never moves while it's aimed)
        const bool points = mode == TestMode::Position || aimIt != testAims.end();

        for (int i = 0; i < t->numChannels(); ++i)
        {
            const int c = f.firstChannel() + i;
            if (! juce::isPositiveAndBelow (c, kChannels)) continue;
            auto& v = frame[(size_t) c];
            switch (t->channels[(size_t) i])
            {
                case ChannelKind::Dimmer: v = 255; break;
                case ChannelKind::Red:    v = (mode == TestMode::White || mode == TestMode::Red)   ? 255 : 0; break;
                case ChannelKind::Green:  v = (mode == TestMode::White || mode == TestMode::Green) ? 255 : 0; break;
                case ChannelKind::Blue:   v = (mode == TestMode::White || mode == TestMode::Blue)  ? 255 : 0; break;
                case ChannelKind::White:  v = mode == TestMode::White ? 255 : 0; break;
                case ChannelKind::Amber:
                case ChannelKind::UV:
                case ChannelKind::Strobe:
                case ChannelKind::Program:
                case ChannelKind::Gobo:
                case ChannelKind::Prism:
                case ChannelKind::Speed:  v = 0; break;
                case ChannelKind::ColorWheel: v = 4; break;    // open white (0-9 on the band's heads)
                case ChannelKind::Pan:    if (points) v = (uint8_t) juce::jlimit (0, 255, pan); break;
                case ChannelKind::Tilt:   if (points) v = (uint8_t) juce::jlimit (0, 255, tilt); break;
                case ChannelKind::PanFine:
                case ChannelKind::TiltFine: if (points) v = 0; break;
                default: break;
            }
        }
    }
}

void HedronProcessor::setTest (std::vector<int> fixtures, TestMode mode)
{
    const juce::ScopedLock sl (showLock);
    testFixtures = std::move (fixtures);
    testAims.clear();   // (setTestAims after this sets them again)
    testMode.store ((int) mode);
}

void HedronProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // audio passes straight through
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const double dt = (double) buffer.getNumSamples() / sampleRate;
    lastProcessMs.store (juce::Time::getMillisecondCounterHiRes());

    std::optional<double> ppq, bpm;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            hostPlaying.store (pos->getIsPlaying());
            hostRecording.store (pos->getIsRecording());
            if (auto sec = pos->getTimeInSeconds()) hostSeconds.store (*sec);
            if (pos->getIsPlaying())
                if (auto p = pos->getPpqPosition()) ppq = *p;
        }

    {
        const juce::ScopedTryLock sl (showLock);
        if (sl.isLocked())
        {
            if (! pendingMidiIn.isEmpty())
            {
                handleMidiIn (pendingMidiIn);
                pendingMidiIn.clear();
            }
            learnBlockStart = hostPlaying.load() ? hostSeconds.load() : -1.0;
            sampleRateForLearning = sampleRate;
            handleMidiIn (midi);
            if (! pendingLiveIn.isEmpty())
            {
                handleMidiIn (pendingLiveIn, true);
                pendingLiveIn.clear();
            }
            if (! liveMidiIn.isEmpty()) handleMidiIn (liveMidiIn, true);
            learnBlockStart = -1.0;
            pluginOutSettings = show.output;
            usingHostTempo.store (show.midiIn.followHost && bpm.has_value());
        }
        else if (pendingMidiIn.getNumEvents() < 512)
        {
            // the editor holds the show right now: keep the cues (a part change from REAPER must not get lost)
            for (const auto meta : midi)
                pendingMidiIn.addEvent (meta.getMessage(), 0);
        }
        if (! sl.isLocked() && pendingLiveIn.getNumEvents() < 512)
            pendingLiveIn.addEvents (liveMidiIn, 0, -1, 0);
        liveMidiIn.clear();
    }

    midi.clear(); // incoming notes are consumed; only DMX-as-MIDI leaves the plugin

    {
        const juce::ScopedTryLock el (engineLock);
        if (el.isLocked())
        {
            const double songSec = hostPlaying.load() ? hostSeconds.load() : -1.0;
            if (wrapperType != wrapperType_Standalone)
                computeFrame (dt, ppq, bpm, songSec);
            else
            {
                // the app: the block's moment is right after the last one (also when blocks come in bursts), unless
                // that's past (a stall, the first block) or too far ahead; its lights in steps of at most 5 ms
                const double nowMs = juce::Time::getMillisecondCounterHiRes(), lenMs = dt * 1000.0;
                double due = blockDueMs + blockLenMs;
                if (blockDueMs <= 0.0 || due < nowMs) due = nowMs;
                else if (due > nowMs + juce::jmax (100.0, 4.0 * lenMs))
                {
                    due = nowMs;
                    const juce::SpinLock::ScopedLockType l (frameLock);
                    for (auto& f : frameHistory) f.ms = 0.0;   // (what was stamped for later isn't any more)
                }
                blockDueMs = due; blockLenMs = lenMs;
                const int steps = juce::jlimit (1, 16, (int) std::ceil (lenMs / 5.0));
                const double step = dt / steps;
                for (int k = 0; k < steps; ++k)
                {
                    frameDueMs = due + k * step * 1000.0;
                    std::optional<double> ppqHere = ppq;
                    if (ppq.has_value() && bpm.has_value()) ppqHere = *ppq + k * step * *bpm / 60.0;
                    computeFrame (step, ppqHere, bpm, songSec >= 0.0 ? songSec + k * step : -1.0);
                }
                frameDueMs = 0.0;
            }
        }
    }

    if (pluginOutSettings.mode == OutputMode::MidiPluginOut)
    {
        if (resetPluginEncoder.exchange (false))
            pluginOutEncoder.reset();

        sinceLastMidiFrame += dt;
        DmxFrame f;
        ChannelMask m;
        {
            const juce::SpinLock::ScopedLockType l (frameLock);
            pickLocked (juce::Time::getMillisecondCounterHiRes(), &f, nullptr);
            m = latestPatched;
        }
        // at the frame rate, and at once when a light jumps (at most one frame per 8 ms)
        if (sinceLastMidiFrame >= 1.0 / juce::jmax (5.0f, pluginOutSettings.rateHz)
            || (sinceLastMidiFrame >= 0.008 && MidiDmxEncoder::jumped (lastMidiFrame, f, m)))
        {
            sinceLastMidiFrame = 0.0;
            lastMidiFrame = f;
            pluginOutEncoder.encode (pluginOutSettings, f, m, [&midi] (const juce::MidiMessage& msg) { midi.addEvent (msg, 0); });
        }
    }
}

void HedronProcessor::refreshSongRegions()
{
    // message thread: REAPER's (or the app's) regions, per song of the setlist that is tied to a region (the
    // setlist follows the regions); a song that isn't, or whose region is gone: (-1, -1), and its parts are learned
    // as before
    std::vector<sl::TimelineMarker> marks;
    if (reaper.isApp() || reaper.isConnected()) reaper.readMarkers (marks);
    // the part blocks (the parts' fade outs and ramps follow them), read again only when the project changed
    std::optional<TimelineData> timeline;
    if ((reaper.isApp() || reaper.isConnected()) && reaper.changeCount() != partSpansChange)
    {
        TimelineData d;
        if (reaper.read (d)) timeline = std::move (d);
        partSpansChange = reaper.changeCount();
    }
    const juce::ScopedLock sl (showLock);
    if (timeline.has_value())
    {
        const auto lanes = buildLanes (*timeline, show);
        partSpans.clear();
        for (const auto& b : lanes.parts)
            if (b.song >= 0 && b.part >= 0) partSpans.push_back ({ b.start, b.end, b.song, b.part });
    }
    songRegions.assign (show.songs.size(), std::pair (-1.0, -1.0));
    for (size_t i = 0; i < show.songs.size(); ++i)
    {
        const int number = show.songs[i].region;
        if (number < 0) continue;
        for (const auto& m : marks)
            if (m.region && m.number == number) { songRegions[i] = { m.time, m.end }; break; }
    }
}

void HedronProcessor::hiResTimerCallback()
{
    // where the songs' regions are, for learning the parts' starts: looked up when it starts playing and then
    // once a second (the message thread reads them)
    if (const bool playing = hostPlaying.load(); playing && (! regionsWerePlaying || ++regionTicks >= 40))
    {
        const bool starting = ! regionsWerePlaying;
        regionTicks = 0;
        juce::MessageManager::callAsync ([weak = weakSelf, starting]
        {
            if (weak == nullptr) return;
            if (starting) weak->partSpansChange = -1;   // the part blocks read again as it starts (the parts may have changed)
            weak->refreshSongRegions();
        });
    }
    regionsWerePlaying = hostPlaying.load();

    if (const int cmd = pendingStage.exchange (-1); cmd >= 0)
    {
        if (const int cc = pendingFromMidi.exchange (-1); cc >= 0) stageLog ("MIDI CC " + juce::String (cc) + " from the track");
        stage ((StageCommand) cmd);
    }

    // REAPER not starting a second after Play: OSC is probably not set up
    if (playAskedAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - playAskedAt > 1500.0)
    {
        playAskedAt = 0.0;
        juce::String w;
        if (! hostPlaying.load())
            w = reaper.isApp() ? "Nothing is playing: no audio interface is running. (GIG CHECK on the Set tab says more.)"   // the app plays itself:
                               : "REAPER didn't start after PLAY. Is OSC on in REAPER? (Help: Stage mode)";                  // only a missing interface stops it
        else if (recordAsked && ! hostRecording.load() && ! reaper.isApp())
            w = "REAPER plays but didn't start recording (Help: Recording the gig).";
        if (w.isNotEmpty())
        {
            {
                const juce::ScopedLock sl (warnLock);
                stageWarning = w;
            }
            warnedAt = juce::Time::getMillisecondCounterHiRes();
            stageLog ("warning: " + w);
        }
    }

    // warnings don't hang around: gone once REAPER plays, or after ten seconds
    if (warnedAt > 0.0 && (hostPlaying.load() || juce::Time::getMillisecondCounterHiRes() - warnedAt > 10000.0))
    {
        warnedAt = 0.0;
        const juce::ScopedLock sl (warnLock);
        if (! (recordAsked && hostPlaying.load() && ! hostRecording.load()))   // the recording warning stays while it plays
            stageWarning.clear();
    }

    // Keeps the lights running when the host isn't calling processBlock
    // (transport stopped in some hosts, standalone without audio, plugin bypassed).
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = (now - lastTimerMs) / 1000.0;
    lastTimerMs = now;

    if (now - lastProcessMs.load() < 250.0)
        return;

    const juce::ScopedTryLock el (engineLock);
    if (el.isLocked())
        computeFrame (juce::jlimit (0.0, 0.5, dt), std::nullopt, std::nullopt);
}

void HedronProcessor::getLatestFrame (DmxFrame& f) const
{
    const juce::SpinLock::ScopedLockType l (frameLock);
    pickLocked (juce::Time::getMillisecondCounterHiRes(), &f, nullptr);
}

void HedronProcessor::getPreviewFrame (DmxFrame& f) const
{
    const juce::SpinLock::ScopedLockType l (frameLock);
    pickLocked (juce::Time::getMillisecondCounterHiRes(), nullptr, &f);
}

const HedronProcessor::SongFrame* HedronProcessor::songFrameAtLocked (double sec) const
{
    if (songCount == 0) return nullptr;
    const int n = (int) songHistory.size();
    const SongFrame* oldest = nullptr;
    for (int k = 0; k < songCount; ++k)
    {
        const auto& e = songHistory[(size_t) ((songHead - k + n) % n)];
        if (e.sec <= sec + 0.0005) return &e;   // the newest one not after that moment
        oldest = &e;
    }
    return oldest != nullptr && oldest->sec - sec <= 0.5 ? oldest : nullptr;   // just started: the first one there is
}

void HedronProcessor::updateShown (std::optional<double> audibleSec, DmxFrame& f)
{
    const juce::SpinLock::ScopedLockType l (frameLock);
    const SongFrame* found = nullptr;
    if (audibleSec.has_value() && juce::Time::getMillisecondCounterHiRes() - songPushedMs <= 500.0)
        found = songFrameAtLocked (*audibleSec);
    if (found != nullptr)
    {
        f = found->preview;
        shownFlashes.store (found->flashes.mask);
        shownSong.store (found->song);
        shownPart.store (found->part);
        return;
    }
    // not playing (or REAPER stopped calling Hedron): what it is now
    pickLocked (juce::Time::getMillisecondCounterHiRes(), nullptr, &f);
    shownFlashes.store (engine.getFlashMask());
    shownSong.store (currentSong.load());
    shownPart.store (currentPart.load());
}

void HedronProcessor::rewindTo (double sec)
{
    SongFrame e;
    {
        const juce::SpinLock::ScopedLockType l (frameLock);
        const auto* found = songFrameAtLocked (sec);
        if (found == nullptr) return;
        e = *found;
        rewindFlashes = e.flashes;
        songCount = 0;   // the moments after it never happened
    }
    rewindPending.store (true);
    if (e.part >= 0 && (e.song != currentSong.load() || e.part != currentPart.load()))
    {
        {
            const juce::ScopedLock sl (showLock);
            if (juce::isPositiveAndBelow (e.song, (int) show.songs.size()))
                goToPartLocked (e.song, e.part);
        }
        sendChangeMessage();
    }
    engine.setLookSpeed (e.lookSpeed);
}

void HedronProcessor::setStageDelay (float ms)
{
    ms = juce::jlimit (-250.0f, 250.0f, ms);
    editShow ([ms] (Show& s) { s.output.stageDelayMs = ms; });
    stageDelayMs.store (ms);
}

//==============================================================================
void HedronProcessor::applyOutputSettings()
{
    OutputSettings os;
    {
        const juce::ScopedLock sl (showLock);
        os = show.output;
    }
    resetPluginEncoder.store (true);
    output->configure (os);
    stageDelayMs.store (os.stageDelayMs);
    if (lightDelayMs.load() != os.lightDelayMs)
    {
        lightDelayMs.store (os.lightDelayMs);
        updateLatency();
    }
}

juce::String HedronProcessor::getOutputStatus() const { return output->getStatus(); }
bool HedronProcessor::isOutputHealthy() const         { return output->isHealthy(); }

void HedronProcessor::addFactoryLibraryLocked()
{
    // the band library (examples/band-show.hedron) is built into Hedron: its factory looks and pads as intent
    static const Show library = []
    {
        Show s;
        juce::String error;
        Show::fromVar (juce::JSON::parse (juce::String::fromUTF8 (BinaryData::bandshow_hedron, BinaryData::bandshow_hedronSize)), s, error);
        return s;
    }();
    show.addFactoryLibraryIfMissing (library);
    show.adoptPaletteSlots (library);   // a show from before song palettes: its factory looks and pads that take a song's colours
}

void HedronProcessor::replaceShow (Show newShow)
{
    {
        const juce::ScopedLock sl (showLock);
        show = std::move (newShow);
        addFactoryLibraryLocked();   // a show saved without the library (started from nothing) gets it
        show.rebuildFactoryLooks();  // fitted to its rig (as this Hedron fits them)
        rebuildMasksLocked();
        // the rigs as they came in: what the Patch page's Changes compares with
        rigsOpened.clear();
        for (int i = 0; i < (int) show.rigs.size(); ++i)
            rigsOpened[show.rigs[(size_t) i].name] = i == show.activeRig ? Rig { show.rigName(), show.types, show.fixtures } : show.rigs[(size_t) i];
        ++patchVersion;
    }

    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        applyOutputSettings();
    else
        juce::MessageManager::callAsync ([safe = juce::WeakReference<HedronProcessor> (this)]
        {
            if (auto* p = safe.get()) p->applyOutputSettings();
        });

    sendChangeMessage();
}

static juce::var showWithState (const Show& s, float master, bool blackout, int active, int song, int part)
{
    auto v = s.toVar();
    if (auto* o = v.getDynamicObject())
    {
        o->setProperty ("master", master);
        o->setProperty ("blackout", blackout);
        o->setProperty ("activePreset", active);
        o->setProperty ("currentSong", song);
        o->setProperty ("currentPart", part);
    }
    return v;
}

bool HedronProcessor::saveShowFile (const juce::File& file, juce::String& error) const
{
    // the light show alone: with the rig in use only (a set's other rigs stay in the set)
    auto json = readShow ([this] (const Show& s)
    {
        return juce::JSON::toString (showWithState (s.rigs.size() > 1 ? s.withRigInUseOnly() : s, masterParam->load(), blackoutParam->load() >= 0.5f,
                                                    engine.getActivePreset(), currentSong.load(), currentPart.load()));
    });

    if (! file.replaceWithText (json))
    {
        error = "Couldn't write " + file.getFullPathName();
        return false;
    }
    return true;
}

bool HedronProcessor::loadShowFile (const juce::File& file, juce::String& error)
{
    juce::var root;
    auto result = juce::JSON::parse (file.loadFileAsString(), root);
    if (result.failed()) { error = "Not valid JSON: " + result.getErrorMessage(); return false; }

    Show s;
    if (! Show::fromVar (root, s, error)) return false;

    // A show file without an output (the shipped band show, a show from another machine set to Off) keeps the output
    // this machine already has, so loading a show never silently turns the lights off.
    if (s.output.mode == OutputMode::Off)
        s.output = readShow ([] (const Show& cur) { return cur.output; });

    // a show without any of My looks (e.g. the shipped band show) keeps the ones you already made
    bool hasUserLooks = false;
    for (int i = kNumPresets; i < kAllPresets; ++i) hasUserLooks = hasUserLooks || ! s.presets[(size_t) i].isEmpty();
    if (! hasUserLooks)
        readShow ([&s] (const Show& cur)
        {
            for (int i = kNumPresets; i < kAllPresets; ++i) s.presets[(size_t) i] = cur.presets[(size_t) i];
            return 0;
        });

    // A show file moved between machines points at another machine's device; keep the mode, find the device again.
    replaceShow (std::move (s));
    restoreActiveLook ((int) root.getProperty ("activePreset", 0), (int) root.getProperty ("currentSong", 0),
                       (int) root.getProperty ("currentPart", -1));
    return true;
}

void HedronProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto json = readShow ([this] (const Show& s)
    {
        return juce::JSON::toString (showWithState (s, masterParam->load(), blackoutParam->load() >= 0.5f, engine.getActivePreset(), currentSong.load(), currentPart.load()), true);
    });
    juce::MemoryOutputStream mos (dest, false);
    mos.writeString (json);
}

void HedronProcessor::setStateInformation (const void* data, int size)
{
    juce::MemoryInputStream mis (data, (size_t) size, false);
    auto json = mis.readString();

    juce::var root;
    if (juce::JSON::parse (json, root).failed()) return;

    Show s;
    juce::String err;
    if (! Show::fromVar (root, s, err)) return;

    replaceShow (std::move (s));

    if (auto* p = params.getParameter (paramMaster))
        p->setValueNotifyingHost ((float) (double) root.getProperty ("master", 1.0));
    if (auto* p = params.getParameter (paramBlackout))
        p->setValueNotifyingHost ((bool) root.getProperty ("blackout", false) ? 1.0f : 0.0f);
    restoreActiveLook ((int) root.getProperty ("activePreset", 0), (int) root.getProperty ("currentSong", 0),
                       (int) root.getProperty ("currentPart", -1));
}

juce::AudioProcessorEditor* HedronProcessor::createEditor()
{
    return new HedronEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new HedronProcessor();
}
