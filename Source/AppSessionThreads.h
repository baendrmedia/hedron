#pragma once

// The session's threads (AppSession.h names them), shared by AppSession.cpp and the files it is split into
// (AppSessionFiles.cpp, AppSessionSongs.cpp, AppSessionRecord.cpp ...): nobody else includes this.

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

namespace sl::app
{

//==============================================================================
/** Makes the spoken cues that aren't there yet with the computer's own voice, one after the other. */
/** one .. eight: the count, said quicker than the rest. */
inline bool isCountWord (const juce::String& stem)
{
    return juce::StringArray { "one", "two", "three", "four", "five", "six", "seven", "eight" }.contains (stem.toLowerCase());
}

struct AppSession::VoiceThread final : juce::Thread
{
    VoiceThread (juce::File f, std::vector<CueWord> w, juce::String v, juce::String e = {})
        : juce::Thread ("Hedron voice"), folder (std::move (f)), words (std::move (w)), voice (std::move (v)), engine (std::move (e)) {}
    ~VoiceThread() override { stopThread (4000); }

    /** A word has its file: made, or recorded (voiceFileFor). */
    static bool has (const juce::File& folder, const juce::String& stem) { return voiceFileFor (folder, stem) != juce::File(); }

    /** Says one word into a file with the system's voice (a child process). */
    bool speak (const CueWord& w, const juce::String& withVoice, const juce::String& withEngine, juce::File& out)
    {
        juce::StringArray args;
       #if JUCE_MAC
        juce::ignoreUnused (withEngine);
        out = folder.getChildFile (w.stem + ".aiff");
        args = { "/usr/bin/say", "-o", out.getFullPathName() };
        if (withVoice.isNotEmpty()) { args.add ("-v"); args.add (withVoice); }
        if (isCountWord (w.stem)) { args.add ("-r"); args.add ("320"); }   // quick, so a count fits between the beats
        args.add (w.text);
       #elif JUCE_WINDOWS
        out = folder.getChildFile (w.stem + ".wav");
        auto quote = [] (const juce::String& s) { return "'" + s.replace ("'", "''") + "'"; };
        juce::String script;
        if (withEngine == "OneCore")
        {
            // the newer voices (Windows.Media.SpeechSynthesis): more of them, in more languages, than the old SAPI list
            script << "$ErrorActionPreference = 'Stop'; Add-Type -AssemblyName System.Runtime.WindowsRuntime; "
                      "$null = [Windows.Media.SpeechSynthesis.SpeechSynthesizer,Windows.Media.SpeechSynthesis,ContentType=WindowsRuntime]; "
                      "$null = [Windows.Storage.Streams.DataReader,Windows.Storage.Streams,ContentType=WindowsRuntime]; "
                      "$as = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } | Select-Object -First 1; "
                      "function Wait-Op($op, [Type]$t) { $task = $as.MakeGenericMethod($t).Invoke($null, @($op)); $null = $task.Wait(-1); $task.Result }; "
                      "$s = New-Object Windows.Media.SpeechSynthesis.SpeechSynthesizer; "
                      "$v = [Windows.Media.SpeechSynthesis.SpeechSynthesizer]::AllVoices | Where-Object { $_.DisplayName -eq " << quote (withVoice) << " } | Select-Object -First 1; "
                      "if ($v) { $s.Voice = $v }; ";
            if (isCountWord (w.stem)) script << "try { $s.Options.SpeakingRate = 1.8 } catch {}; ";
            script << "$st = Wait-Op ($s.SynthesizeTextToStreamAsync(" << quote (w.text) << ")) ([Windows.Media.SpeechSynthesis.SpeechSynthesisStream]); "
                      "$r = New-Object Windows.Storage.Streams.DataReader($st.GetInputStreamAt(0)); "
                      "$n = Wait-Op ($r.LoadAsync([uint32]$st.Size)) ([uint32]); "
                      "$b = New-Object byte[] $n; $r.ReadBytes($b); [System.IO.File]::WriteAllBytes(" << quote (out.getFullPathName()) << ", $b)";
        }
        else
        {
            script = "Add-Type -AssemblyName System.Speech; $s = New-Object System.Speech.Synthesis.SpeechSynthesizer; ";
            if (withVoice.isNotEmpty()) script << "$s.SelectVoice(" << quote (withVoice) << "); ";
            if (isCountWord (w.stem)) script << "$s.Rate = 5; ";
            script << "$s.SetOutputToWaveFile(" << quote (out.getFullPathName()) << "); $s.Speak(" << quote (w.text) << "); $s.Dispose()";
        }
        args = { "powershell", "-NoProfile", "-NonInteractive", "-Command", script };
       #else
        juce::ignoreUnused (withEngine);
        out = folder.getChildFile (w.stem + ".wav");
        const bool ng = juce::File ("/usr/bin/espeak-ng").existsAsFile() || juce::File ("/usr/local/bin/espeak-ng").existsAsFile();
        const bool old = juce::File ("/usr/bin/espeak").existsAsFile() || juce::File ("/usr/local/bin/espeak").existsAsFile();
        if (! ng && ! old) { problem = "This computer has no voice: install espeak-ng, or record the voice yourself (Spoken cues > Record the voice)."; return false; }
        args = { ng ? "espeak-ng" : "espeak", "-w", out.getFullPathName() };
        if (isCountWord (w.stem)) { args.add ("-s"); args.add ("280"); }
        if (withVoice.isNotEmpty()) { args.add ("-v"); args.add (withVoice); }
        args.add (w.text);
       #endif
        juce::ChildProcess p;
        if (! p.start (args) || ! p.waitForProcessToFinish (20000) || ! out.existsAsFile() || out.getSize() < 100)
        {
            p.kill();
            out.deleteFile();
            return false;
        }
        return true;
    }

    void run() override
    {
        folder.createDirectory();
        for (const auto& w : words)
        {
            if (threadShouldExit()) return;
            if (has (folder, w.stem)) continue;
            juce::File out;
            bool ok = speak (w, voice, engine, out);
           #if JUCE_WINDOWS
            if (! ok && engine == "OneCore" && ! threadShouldExit()) ok = speak (w, {}, "SAPI", out);   // (the old voices, as before)
           #endif
            if (problem.isNotEmpty()) return;
            if (ok) ++made;
            else failed.add (w.stem);
        }
    }

    juce::File folder;
    std::vector<CueWord> words;
    juce::String voice, engine, problem;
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
        std::vector<SystemVoice> found;
       #if JUCE_MAC
        found = parseSayVoices (ask ({ "/usr/bin/say", "-v", "?" }));
       #elif JUCE_WINDOWS
        // the old SAPI voices and the newer OneCore ones ("engine|name|language" a line)
        found = parseWindowsVoices (ask ({ "powershell", "-NoProfile", "-NonInteractive", "-Command",
                                           "Add-Type -AssemblyName System.Speech; (New-Object System.Speech.Synthesis.SpeechSynthesizer).GetInstalledVoices() | "
                                           "ForEach-Object { 'SAPI|' + $_.VoiceInfo.Name + '|' + $_.VoiceInfo.Culture.Name }; "
                                           "try { $null = [Windows.Media.SpeechSynthesis.SpeechSynthesizer,Windows.Media.SpeechSynthesis,ContentType=WindowsRuntime]; "
                                           "[Windows.Media.SpeechSynthesis.SpeechSynthesizer]::AllVoices | ForEach-Object { 'OneCore|' + $_.DisplayName + '|' + $_.Language } } catch {}" }));
       #endif
        if (threadShouldExit()) return;
        juce::MessageManager::callAsync ([weak = session, found]
        {
            if (weak == nullptr) return;
            weak->voiceInfo = found;
            weak->voiceList.clear();
            for (const auto& v : found) weak->voiceList.add (v.name);
            weak->voiceListRead = true;
            weak->pushSet();   // ("Best voice" is known now: the app's own folder may be another one)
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
/** The light show as text, for telling whether it changed since it was saved. Where a part starts isn't part of
    that: the light engine learns it from the part's note whenever the note is heard, so playing a song whose parts
    come more than once (or whose saved times were stale, as in sets from REAPER) left the set "changed" after every
    run-through, and closing asked to save. A real change to a part's place also changes the Hedron track, which the
    set counts. */
inline juce::String showTextForChanges (Show copy)
{
    for (auto& song : copy.songs) for (auto& part : song.parts) part.seconds = -1.0;
    // which rig plays isn't a change to the set (each place picks its own): compared as if the first one did
    if (copy.activeRig != 0) copy.useRig (0);
    return juce::JSON::toString (copy.toVar(), true);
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

} // namespace sl::app
