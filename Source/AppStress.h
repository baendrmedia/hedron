#pragma once

// Developer aid, only used by AppMain.cpp: HEDRON_APP_STRESS=<seconds> plays the set that was opened (give the
// .hedronset on the command line, e.g. the big one Tests/StressSet.h makes) on the real audio device for that long,
// quietly (HEDRON_APP_TESTGAIN, default 0.02), jumping around every HEDRON_APP_STRESS_JUMP seconds (default 5: a
// song's start, its audio's start, shortly before its end and on into the next song), and writes what it
// measured to HEDRON_APP_PLAYTEST_LOG (default /tmp/hedron-stress.log), then quits:
//
//   - how long opening took, until the window was there and until the songs' starts were in memory, and the memory
//   - after every jump to a song's start: how long until sound came out
//   - CPU (the audio callback's and the whole program's), dropouts, the stand-in clock, how often the lights changed
//   - memory every ten seconds (a leak shows as growth)
//   - the window's thread: the longest waits between two of its turns (a hitch is more than 30 ms)
//   - halfway: Save, the autosave's text, and 50 edits with their undo memory
//   - HEDRON_APP_STRESS_SHOTS=<folder>: pictures of the Set tab with the song list at the top and at the bottom
//   - HEDRON_APP_PLAYTEST_RESTARTS=1: the interface is closed for 0.3 s and opened again every second and a half
//
// Use HEDRON_APP_SETTINGS=<name> with it, so the run doesn't touch the real settings.

#include "AppSession.h"
#include "TubeView.h"
#include "TubePages.h"

#include <chrono>
#include <thread>

#if JUCE_MAC
 #include <mach/mach.h>
 #include <malloc/malloc.h>
#endif
#if JUCE_MAC || JUCE_LINUX
 #include <sys/resource.h>
#endif

namespace sl::app
{

inline const std::chrono::steady_clock::time_point stressProcessStart = std::chrono::steady_clock::now();   // (as the program is loaded)

class StressRun final : private juce::Timer
{
public:
    StressRun (AppSession& s, HedronProcessor& p, juce::Component& shellToUse, std::function<void()> quitToUse, double seconds)
        : session (s), processor (p), shell (shellToUse), quit (std::move (quitToUse)), playSeconds (seconds)
    {
        windowMs = now();
        memoryAtWindow = memoryMB();
        jumpEvery = juce::jmax (0.5, juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_STRESS_JUMP", "5").getDoubleValue());
        restarts = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYTEST_RESTARTS", {}).isNotEmpty();
        session.engine.testGain.store ((float) juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TESTGAIN", "0.02").getDoubleValue());
        lastTick = now();
        startTimer (10);
    }

    ~StressRun() override { stopTimer(); }

private:
    static double now() { return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - stressProcessStart).count(); }   // ms since the program started

    static double memoryMB()
    {
       #if JUCE_MAC
        task_vm_info_data_t info;
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        if (task_info (mach_task_self(), TASK_VM_INFO, (task_info_t) &info, &count) == KERN_SUCCESS)
            return (double) info.phys_footprint / (1024.0 * 1024.0);
       #endif
        return 0.0;
    }

    /** What the program itself has allocated and not given back, in MB: a leak shows here. (memoryMB also counts
        what the system holds for drawing the window, which comes and goes by tens of MB.) */
    static double heapMB()
    {
       #if JUCE_MAC
        malloc_statistics_t st {};
        malloc_zone_statistics (nullptr, &st);
        return (double) st.size_in_use / (1024.0 * 1024.0);
       #else
        return 0.0;
       #endif
    }

    static double cpuSeconds()   // the whole program, all threads
    {
       #if JUCE_MAC || JUCE_LINUX
        rusage u;
        if (getrusage (RUSAGE_SELF, &u) == 0)
            return (double) u.ru_utime.tv_sec + (double) u.ru_stime.tv_sec + 1.0e-6 * ((double) u.ru_utime.tv_usec + (double) u.ru_stime.tv_usec);
       #endif
        return 0.0;
    }

    void line (const juce::String& text) { log << text << "\n"; }
    static juce::String ms (double v) { return (v < 10.0 ? juce::String (v, 1) : juce::String (juce::roundToInt (v))) + " ms"; }
    static juce::String whole (double v) { return juce::String (juce::roundToInt (v)); }
    static juce::String mb (double v) { return juce::String (juce::roundToInt (v)) + " MB"; }

    void picture (const juce::String& name)
    {
        const auto folder = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_STRESS_SHOTS", {});
        if (folder.isEmpty()) return;
        juce::File (folder).createDirectory();
        const double t0 = now();
        const auto image = shell.createComponentSnapshot (shell.getLocalBounds(), true, 1.0f);
        line ("picture " + name + ": the whole window drawn in " + ms (now() - t0));
        juce::FileOutputStream out (juce::File (folder).getChildFile (name + ".png"));
        if (out.openedOk()) { out.setPosition (0); out.truncate(); juce::PNGImageFormat().writeImageToStream (image, out); }
    }

    /** The Set tab's song list: the tallest scrolling list in the window. */
    juce::Viewport* songList()
    {
        juce::Viewport* best = nullptr;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto* v = dynamic_cast<juce::Viewport*> (&c); v != nullptr && v->isShowing() && v->getViewedComponent() != nullptr)
                if (best == nullptr || v->getViewedComponent()->getHeight() > best->getViewedComponent()->getHeight()) best = v;
            for (auto* child : c.getChildren()) walk (*child);
        };
        walk (shell);
        return best;
    }

    /** After a jump to a song's start: is the sound there in the very next block? The player posts every block's
        level as the block ends, so looking twice a millisecond for 80 ms shows each block: the first one with sound
        has to come within two blocks of the jump (the one that was being made, then the jump's own), and none after
        it may be silent. (This holds the window's thread for 80 ms: not counted as a wait.) */
    void watchBlocksAfterJump()
    {
        const double blockMs = 1000.0 * juce::jmax (16, session.engine.bufferSize()) / juce::jmax (8000.0, session.engine.sampleRate());
        const double t0 = now();
        session.player.takePeaks();
        double first = -1.0, last = t0, worstGap = 0.0;
        int blocks = 0;
        while (now() - t0 < 80.0)
        {
            float peak = 0.0f;
            for (float v : session.player.takePeaks()) peak = juce::jmax (peak, v);
            const double t = now();
            if (peak > 1.0e-3f)
            {
                if (first < 0.0) first = t - t0;
                else worstGap = juce::jmax (worstGap, t - last);
                last = t;
                ++blocks;
            }
            juce::Thread::sleep (0);
            std::this_thread::sleep_for (std::chrono::microseconds (400));
        }
        ++startJumps.count;
        if (first < 0.0) ++startJumps.silent;
        else
        {
            startJumps.worst = juce::jmax (startJumps.worst, first);
            startJumps.worstGap = juce::jmax (startJumps.worstGap, worstGap);
            if (first > 2.0 * blockMs + 3.0 || worstGap > 1.7 * blockMs) ++startJumps.late;
        }
        lastTick = now();
    }

    /** The tube, in the window. */
    sl::tube::TubeView* tube()
    {
        sl::tube::TubeView* found = nullptr;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (auto* t = dynamic_cast<sl::tube::TubeView*> (&c)) found = t;
            for (auto* child : c.getChildren()) if (found == nullptr) walk (*child);
        };
        walk (shell);
        return found;
    }

    void timerCallback() override
    {
        // the window's thread: how long since its last turn here (10 ms is the timer's own step)
        const double t = now();
        const double gap = t - lastTick;
        lastTick = t;
        if (gap > worstGap[phaseIndex]) worstGap[phaseIndex] = gap;
        if (gap > 30.0) { ++hitches[phaseIndex]; if (hitchLines.size() < 40) hitchLines.add ("  " + whole (gap) + " ms at " + juce::String ((t - startedMs) * 0.001, 1) + " s, " + juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " (" + phaseNames[phaseIndex] + (inWork.isEmpty() ? juce::String() : ", " + inWork) + ")"); }
        ++turns[phaseIndex];
        inWork.clear();

        switch (stage)
        {
            case Stage::waitLoaded:     waitLoaded (t); break;
            case Stage::pictures:       pictures (t); break;
            case Stage::playing:        playing (t); break;
            case Stage::done:           break;
        }
    }

    void waitLoaded (double t)
    {
        const int songs = (int) songsOf (session.set()).size();
        if ((songs == 0 || ! session.player.loaded()) && t < 60000.0) return;
        startedMs = t;
        line ("set \"" + session.setName() + "\": " + juce::String (songs) + " songs, " + timeText (session.set().length()) + ", " + juce::String ((int) session.set().tracks.size()) + " tracks");
        line ("opening: the window was there " + ms (windowMs) + " after the program started (memory " + mb (memoryAtWindow) + "), every song's start in memory after "
              + ms (t) + " (memory " + mb (memoryMB()) + ")" + (session.player.loaded() ? "" : "  NOT LOADED after a minute"));
        auto& dm = session.engine.devices();
        if (auto* d = dm.getCurrentAudioDevice())
            line ("device " + d->getName() + " (" + d->getTypeName() + "), " + whole (d->getCurrentSampleRate()) + " Hz, buffer " + juce::String (d->getCurrentBufferSizeSamples())
                  + ", outputs " + juce::String (d->getActiveOutputChannels().countNumberOfSetBits()) + ", output latency " + juce::String (d->getOutputLatencyInSamples()) + " samples");
        else
            line ("no audio device open");
        if (auto* t = tube()) t->frontend().closeSheet();   // (a first start shows Setup)
        stage = Stage::pictures;
        stageAt = t;
        phaseIndex = 1;
    }

    void pictures (double t)
    {
        // a second of the window just sitting there with the set open, then the pictures
        if (t - stageAt < 1500.0) return;
        if (pictureStep == 0)
        {
            inWork = "picture";
            picture ("stress-1-set-top");
            if (auto* v = songList()) { v->setViewPosition (0, juce::jmax (0, v->getViewedComponent()->getHeight() - v->getHeight())); }
            pictureStep = 1;
            stageAt = t - 1200.0;
            return;
        }
        if (pictureStep == 1)
        {
            inWork = "picture";
            picture ("stress-2-set-bottom");
            if (auto* v = songList())
            {
                line ("song list: " + juce::String (v->getViewedComponent()->getHeight()) + " px of songs in a " + juce::String (v->getHeight()) + " px window");
                v->setViewPosition (0, 0);
            }
            pictureStep = 2;
            stageAt = t - 1200.0;
            return;
        }
        // play: from the given place, or twenty seconds before the first song's end
        const auto songs = songsOf (session.set());
        starts = session.player.songStarts();
        double from = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYFROM", "-1").getDoubleValue();
        if (from < 0.0) from = songs.empty() ? 0.0 : juce::jmax (0.0, songs.front().end - 20.0);
        auto& r = processor.getReaper();
        // this run is about playing on and on: every song goes on into the next (else the set would wait for PLAY
        // after each song, as it does for the band)
        session.edit ("Stress run: every song goes on", [] (ShowSet& s) { for (const auto& m : s.markers) if (m.region) s.optionsFor (m.number).goOn = true; });
        r.seek (from);
        r.play();
        stage = Stage::playing;
        stageAt = playAt = t;
        nextJump = t + jumpEvery * 1000.0;
        nextSample = t + 1000.0;
        cpuAtPlay = cpuSeconds();
        memoryAtPlay = memoryMB();
        heapAtPlay = heapMB();
        phaseIndex = 2;
    }

    void playing (double t)
    {
        auto& dm = session.engine.devices();
        const double sincePlay = t - playAt;

        // a jump's sound: what came out since a little after the jump (the old sound's 3 ms fade is over by then)
        if (jumpAt > 0.0)
        {
            if (! jumpCleared && t - jumpAt >= 20.0) { session.player.takePeaks(); jumpCleared = true; }
            else if (jumpCleared)
            {
                float peak = 0.0f;
                for (float v : session.player.takePeaks()) peak = juce::jmax (peak, v);
                if (peak > 1.0e-3f || t - jumpAt > 3000.0)
                {
                    auto& j = jumpKind == 2 ? midJumps : startJumps;
                    const double took = peak > 1.0e-3f ? t - jumpAt : -1.0;
                    ++j.count;
                    if (took < 0.0) ++j.silent;
                    else { j.worst = juce::jmax (j.worst, took); if (took > 60.0) ++j.late; }
                    jumpAt = 0.0;
                }
            }
        }

        // the next jump
        const auto songs = songsOf (session.set());
        if (t >= nextJump && jumpAt == 0.0 && ! songs.empty() && sincePlay < playSeconds * 1000.0 - 1500.0 && ! editing)
        {
            const int n = (int) songs.size();
            const int song = (jumpNumber / 4 * 17 + 5) % n;
            const int kind = jumpNumber % 4;
            ++jumpNumber;
            nextJump = t + jumpEvery * 1000.0;
            if (kind != 3 && ! (restarts && ! session.engine.isOpen()))
            {
                inWork = "jump";
                if (kind == 0) session.goToSong (song);                                                       // as PgUp / PgDn do
                else if (kind == 1) session.seek ((size_t) song < starts.size() ? starts[(size_t) song] : songs[(size_t) song].start);
                else
                {
                    // shortly before a song's end, and on across into the next song (not the last one's: the set ends there, and playing with it)
                    const auto& sg = songs[(size_t) (song == n - 1 ? 0 : song)];
                    session.seek (juce::jmax (sg.start, sg.end - juce::jmax (3.0, 1.5 * jumpEvery)));
                    ++crossings;
                }
                jumpKind = kind;
                if (! session.isPlaying()) { ++foundStopped; processor.getReaper().play(); }   // (it shouldn't have stopped: counted, and on it goes)
                if (kind == 2 || ! session.engine.soundRunning()) { jumpAt = now(); jumpCleared = false; }
                else watchBlocksAfterJump();
            }
        }

        // once a second: CPU, memory, the lights, the interface going away and coming back
        if (t >= nextSample)
        {
            nextSample += 1000.0;
            const double cpu = dm.getCpuUsage();
            cpuMax = juce::jmax (cpuMax, cpu);
            cpuSum += cpu;
            ++cpuCount;
            if (++seconds % 10 == 0) { memory.push_back (memoryMB()); heap.push_back (heapMB()); }
            if (! session.isPlaying()) ++secondsStopped;
        }
        if (t >= nextFrame)
        {
            nextFrame = t + 50.0;
            sl::DmxFrame f;
            processor.getPreviewFrame (f);
            juce::int64 h = 0;
            for (auto v : f) h = (juce::int64) ((juce::uint64) h * 31u + (juce::uint64) v);   // (wraps: a hash)
            if (h != lastHash) { ++frames; lastHash = h; }
            if (restarts)
            {
                const int k = restartTick++ % 30;
                if (k == 20) { inWork = "interface closed"; dm.closeAudioDevice(); }
                if (k == 26) { inWork = "interface opened"; dm.restartLastAudioDevice(); ++restartsDone; }
            }
        }

        // halfway: saving and editing while it plays
        if (! halfDone && sincePlay > playSeconds * 500.0 && jumpAt == 0.0)
        {
            halfDone = true;
            phaseIndex = 3;
            inWork = "save";
            const int dropsBefore = session.engine.dropouts();
            session.edit ("Stress: a volume", [] (ShowSet& s) { if (! s.tracks.empty()) s.tracks[0].volume *= 0.99f; });
            double t0 = now();
            bool saved = false;
            if (session.set().file != juce::File()) session.save ([&saved] (bool ok) { saved = ok; });   // (a set without a file would ask where to)
            const double tSave = now() - t0;
            t0 = now();
            juce::MemoryBlock state;
            processor.getStateInformation (state);
            auto copy = session.set();
            copy.show = juce::MemoryInputStream (state, false).readString();
            const auto text = setToText (copy);
            const double tText = now() - t0;
            line ("save while playing: " + ms (tSave) + (saved ? "" : " (NOT saved)") + "; the autosave's text (the part on the window's thread) " + ms (tText) + ", "
                  + juce::String ((int) (text.getNumBytesAsUTF8() / 1024)) + " KB with the light show; dropouts during it " + juce::String (session.engine.dropouts() - dropsBefore));
            editing = true;
            editsLeft = 50;
            memoryBeforeEdits = memoryMB();
            nextEdit = t + 300.0;
        }
        if (editing && t >= nextEdit)
        {
            inWork = "edit";
            nextEdit = t + 100.0;
            const double t0 = now();
            const int n = editsLeft;
            session.edit ("Stress: edit " + juce::String (51 - n), [n] (ShowSet& s)
            {
                if (s.tracks.empty()) return;
                auto& tr = s.tracks[(size_t) n % s.tracks.size()];
                tr.volume = juce::jlimit (0.2f, 1.0f, tr.volume + (n % 2 == 0 ? -0.01f : 0.01f));
            });
            const double took = now() - t0;
            editWorst = juce::jmax (editWorst, took);
            editSum += took;
            if (--editsLeft == 0)
            {
                editing = false;
                editsDoneAt = t;
            }
        }
        if (editsDoneAt > 0.0 && t - editsDoneAt > 1500.0)
        {
            line ("50 edits while playing: " + ms (editSum / 50.0) + " each on the window's thread (longest " + ms (editWorst) + "), undo memory +"
                  + juce::String (memoryMB() - memoryBeforeEdits, 1) + " MB = " + juce::String ((memoryMB() - memoryBeforeEdits) / 50.0, 2) + " MB a step");
            inWork = "undo";
            const double t0 = now();
            for (int i = 0; i < 50; ++i) session.undo();
            line ("50 undos: " + ms (now() - t0) + " in all");
            editsDoneAt = 0.0;
            phaseIndex = 2;
            nextJump = t + 1000.0;
        }

        if (sincePlay < playSeconds * 1000.0) return;

        // the end
        const auto tr = processor.getReaper().transport();
        const double cpuAll = cpuSeconds() - cpuAtPlay;
        processor.getReaper().stop();
        line ("played " + whole (sincePlay * 0.001) + " s with " + juce::String (jumpNumber) + " jump turns (every " + juce::String (jumpEvery, 1) + " s), ended at "
              + juce::String (tr.playPosition, 1) + " s, transport " + (tr.playing ? "playing" : "STOPPED") + "; found stopped at a jump " + juce::String (foundStopped) + " times, seconds stopped " + juce::String (secondsStopped)
              + "; played across " + juce::String (crossings) + " song ends into the next song");
        line ("jumps to a song's start (region or audio): " + juce::String (startJumps.count) + ", sound in the very next block and in every block after it for "
              + juce::String (startJumps.count - startJumps.late - startJumps.silent) + ", a silent block for " + juce::String (startJumps.late) + ", no sound within 80 ms for "
              + juce::String (startJumps.silent) + "; the first block with sound ended at most " + ms (startJumps.worst) + " after the jump, the longest time between two blocks with sound "
              + ms (startJumps.worstGap) + " (a block is " + juce::String (1000.0 * session.engine.bufferSize() / juce::jmax (8000.0, session.engine.sampleRate()), 1) + " ms)");
        line ("jumps to shortly before a song's end (not in memory), playing on into the next song: " + juce::String (midJumps.count) + ", the longest until sound " + ms (midJumps.worst) + ", none within 3 s for " + juce::String (midJumps.silent));
        line ("CPU: the audio callback " + juce::String (cpuSum / juce::jmax (1, cpuCount) * 100.0, 1) + " % on average, " + juce::String (cpuMax * 100.0, 1) + " % at most; the whole program "
              + juce::String (cpuAll / (sincePlay * 0.001) * 100.0, 1) + " % of one core");
        if (auto* d = session.engine.devices().getCurrentAudioDevice()) line ("dropouts: the interface reports " + juce::String (d->getXRunCount()) + " (-1: it doesn't say), callbacks that took longer than their block "
                                                                              + juce::String (session.engine.devices().getXRunCount()) + ", the gig check's count " + juce::String (session.engine.dropouts()));
        line ("lights picture changed " + juce::String (frames) + " times");
        line ("stand-in clock (no audio callbacks) ran " + juce::String (session.engine.idleBlocksRun()) + " blocks" + (restarts ? "; the interface was closed and opened " + juce::String (restartsDone) + " times" : juce::String()));
        auto series = [this] (const juce::String& what, const std::vector<double>& values, const juce::String& first)
        {
            const size_t step = values.size() > 45 ? 3 : 1;   // a long run: every 30 s
            juce::String text = what + ": " + first + "; every " + juce::String (10 * (int) step) + " s:";
            for (size_t i = step - 1; i < values.size(); i += step) text << " " << juce::roundToInt (values[i]);
            line (text);
            if (values.size() >= 8)
            {
                // growth over the second half, a straight line through it
                const size_t a = values.size() / 2, n = values.size() - a;
                double sx = 0, sy = 0, sxx = 0, sxy = 0;
                for (size_t i = 0; i < n; ++i) { const double x = (double) i, y = values[a + i]; sx += x; sy += y; sxx += x * x; sxy += x * y; }
                const double slope = ((double) n * sxy - sx * sy) / ((double) n * sxx - sx * sx);
                line (what + ", growth over the second half: " + juce::String (slope * 6.0, 2) + " MB a minute");
            }
        };
        series ("memory (all of it, with what the system keeps for drawing the window)", memory, mb (memoryAtPlay) + " as play started");
        series ("memory the program allocated itself", heap, mb (heapAtPlay) + " as play started");
        for (int i = 0; i < 4; ++i)
            if (turns[i] > 0)
                line ("window's thread, " + juce::String (phaseNames[i]) + ": the longest wait between two turns " + ms (worstGap[i]) + ", " + juce::String (hitches[i]) + " over 30 ms in "
                      + juce::String (turns[i]) + " turns");
        for (const auto& h : hitchLines) line (h);
        juce::File (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYTEST_LOG", "/tmp/hedron-stress.log")).replaceWithText (log);
        stage = Stage::done;
        stopTimer();
        juce::MessageManager::callAsync (quit);
    }

    AppSession& session;
    HedronProcessor& processor;
    juce::Component& shell;
    std::function<void()> quit;
    const double playSeconds;
    juce::String log;

    enum class Stage { waitLoaded, pictures, playing, done };
    Stage stage = Stage::waitLoaded;
    double windowMs = 0.0, memoryAtWindow = 0.0, startedMs = 0.0, stageAt = 0.0, playAt = 0.0;
    int pictureStep = 0;

    // the window's thread
    const char* phaseNames[4] = { "while the set loads", "set open, not playing", "playing with jumps", "saving and editing while playing" };
    int phaseIndex = 0;
    double lastTick = 0.0, worstGap[4] = {};
    int hitches[4] = {}, turns[4] = {};
    juce::StringArray hitchLines;
    juce::String inWork;

    // playing
    double jumpEvery = 5.0, nextJump = 0.0, nextSample = 0.0, nextFrame = 0.0, jumpAt = 0.0;
    bool jumpCleared = false, restarts = false;
    int jumpKind = 0, jumpNumber = 0, foundStopped = 0, crossings = 0, restartTick = 0, restartsDone = 0;
    struct Jumps { int count = 0, late = 0, silent = 0; double worst = 0.0, worstGap = 0.0; } startJumps, midJumps;
    std::vector<double> starts, memory, heap;
    double heapAtPlay = 0.0;
    double cpuMax = 0.0, cpuSum = 0.0, cpuAtPlay = 0.0, memoryAtPlay = 0.0;
    int cpuCount = 0, seconds = 0, secondsStopped = 0, frames = 0;
    juce::int64 lastHash = 0;

    // halfway
    bool halfDone = false, editing = false;
    int editsLeft = 0;
    double nextEdit = 0.0, editWorst = 0.0, editSum = 0.0, memoryBeforeEdits = 0.0, editsDoneAt = 0.0;
};

} // namespace sl::app
