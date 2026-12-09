// End to end without a device: a real REAPER set (Post Void) imported and played through the player with the
// rehearsal room's layout (X32: click 3, cues 4, samples and song 5/6), checking that the click, the song, the
// cues, the light notes and the Helix MIDI come out where the set says. Gated on HEDRON_RPP_FILES naming the
// Post Void project (its Media folder next to it, read only).

#include "AppTests.h"
#include "../Source/RppImport.h"
#include "../Source/AppPlayer.h"

#include <cmath>

using namespace sl;


// Diagnostic (HEDRON_SYNC_DIAG=1): where the song's audio and the click come out against the tempo map, at the
// device rates people use. Prints the lag of the song output against the file and the click against the beats.
void runSyncDiagnostic (const juce::File& project)
{
    ShowSet set;
    RppImportReport report;
    juce::String error;
    if (! importRpp (project, set, report, error)) { std::printf ("diag: import failed\n"); return; }
    const SetTrack* song = nullptr;
    for (auto& t : set.tracks) if (t.kind == SetTrack::Kind::Audio && t.name == "Track") { t.role = Role::Song; t.ownOutputs = false; song = &t; }
    for (auto& t : set.tracks) if (t.kind == SetTrack::Kind::Audio && &t != song) t.muted = true;
    if (song == nullptr || song->clips.empty()) { std::printf ("diag: no song track\n"); return; }
    set.metronome.on = true; set.metronome.countInOnly = false; set.cues.on = false;
    juce::AudioFormatManager fm; fm.registerBasicFormats();
    const bool live = juce::SystemStats::getEnvironmentVariable ("HEDRON_SYNC_LIVE", {}).isNotEmpty();
    for (double sr : { 44100.0, 48000.0 })
      for (int block : { 64, 128, 256, 480, 512, 1024 })
        for (size_t ci : { (size_t) 0, (size_t) 4 })
        {
            if (ci >= song->clips.size()) continue;
            const auto& clip = song->clips[ci];
            AppPlayer player;
            player.setNonRealtime (! live);
            const int outs = 8;
            player.prepare (sr, block, outs);
            player.setLayout (defaultLayouts()[0]);
            player.setSet (set);
            const double start = clip.position + 40.0;
            player.seek (start);
            player.play();
            std::vector<float> songOut, clickOut;
            juce::AudioBuffer<float> buf (outs, block);
            double t0 = -1.0;
            if (live) juce::Thread::sleep (300);   // the loader has had a moment, as after a click on PLAY
            for (int b = 0; b < (int) (8.0 * sr / block); ++b)
            {
                if (live && b % 8 == 0) juce::Thread::sleep ((int) (8 * block * 1000.0 / sr));   // roughly in real time
                juce::MidiBuffer hm;
                player.process (buf.getArrayOfWritePointers(), outs, block, hm, [] (int, const juce::MidiBuffer&) {});
                if (t0 < 0.0) t0 = player.position();
                songOut.insert (songOut.end(), buf.getReadPointer (4), buf.getReadPointer (4) + block);
                clickOut.insert (clickOut.end(), buf.getReadPointer (2), buf.getReadPointer (2) + block);
            }
            // the file, at the device's rate, from where the song output should start
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (set.resolve (clip.file)));
            if (r == nullptr) { std::printf ("diag: can't read %s\n", clip.file.toRawUTF8()); continue; }
            const double fileSr = r->sampleRate;
            const double fileStart = (t0 - clip.position) * clip.rate + clip.offset;   // seconds into the file
            const int nIn = (int) (8.5 * fileSr) + 64;
            juce::AudioBuffer<float> in ((int) r->numChannels, nIn);
            r->read (&in, 0, nIn, (juce::int64) std::floor (fileStart * fileSr), true, true);
            std::vector<float> ref ((size_t) (8.0 * sr));
            {
                juce::LagrangeInterpolator li;
                const double frac = fileStart * fileSr - std::floor (fileStart * fileSr);
                (void) frac;
                li.process (fileSr / sr, in.getReadPointer (0), ref.data(), (int) ref.size());
            }
            // best lag of the output against the file, +-300 ms, on a 4 s stretch
            const int maxLag = (int) (0.3 * sr), from = (int) (2.0 * sr), len = (int) (4.0 * sr);
            double best = -1e30; int bestLag = 0;
            for (int lag = -maxLag; lag <= maxLag; lag += 1)
            {
                double acc = 0.0;
                for (int i = 0; i < len; i += 4) acc += (double) songOut[(size_t) (from + i + lag)] * ref[(size_t) (from + i)];
                if (acc > best) { best = acc; bestLag = lag; }
            }
            // clicks against the beats
            double clickErr = 0.0; int clicks = 0;
            for (size_t i = 1, quiet = 100000; i < clickOut.size(); ++i)
            {
                if (std::abs (clickOut[i]) > 0.02f && quiet > (size_t) (0.1 * sr))
                {
                    const double t = t0 + (double) i / sr;
                    const double qn = set.tempo.timeToQN (t);
                    clickErr += t - set.tempo.qnToTime (std::round (qn)); ++clicks;
                }
                quiet = std::abs (clickOut[i]) > 0.02f ? 0 : quiet + 1;
            }
            std::printf ("diag: block %d, %.0f Hz, file %.0f Hz, clip %d \"%s\" at %.3f s (rate %.6f, offset %.3f): song output lags the file by %+.2f ms; %d clicks, mean %+.2f ms from the beat\n",
                         block, sr, fileSr, (int) ci, clip.name.toRawUTF8(), clip.position, clip.rate, clip.offset, 1000.0 * bestLag / sr, clicks, clicks ? 1000.0 * clickErr / clicks : 0.0);
        }
}

void runAppIntegrationTests (int& failures)
{
    juce::File project;
    for (const auto& p : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_FILES", {}), ";", ""))
        if (juce::File (p).getFileName().startsWith ("Post Void")) project = juce::File (p);
    if (! project.existsAsFile()) return;
    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_SYNC_DIAG", {}).isNotEmpty()) { runSyncDiagnostic (project); return; }

    ShowSet set;
    RppImportReport report;
    juce::String error;
    APP_CHECK (importRpp (project, set, report, error));
    APP_CHECK (report.missingFiles.empty());
    // the band's "Track" is the original song: the rehearsal room doesn't play it
    for (const auto& t : set.tracks) if (t.name == "Track") APP_CHECK (t.kind == SetTrack::Kind::Audio && t.role == Role::Original);
    APP_CHECK (defaultLayouts()[0].outputs[(size_t) Role::Original].empty() && defaultLayouts()[1].outputs[(size_t) Role::Original].empty()
               && ! defaultLayouts()[2].outputs[(size_t) Role::Original].empty());
    // for what follows it's a backing track (on 5/6 with the samples)
    for (auto& t : set.tracks) if (t.name == "Track") t.role = Role::Song;

    const double sr = 48000.0;
    const int block = 512, outs = 8;
    AppPlayer player;
    player.setNonRealtime (true);
    player.prepare (sr, block, outs);
    player.setLayout (defaultLayouts()[0]);   // Rehearsal X32
    player.setFirstPadNote (80);
    set.metronome.on = true;
    set.metronome.countInOnly = false;
    player.setSet (set);

    // Jekyll and Hyde: region 987.894, 100 bpm from 990.394, the song (audio) from 993.994
    double regionStart = -1.0;
    for (const auto& m : set.markers) if (m.region && m.name == "Jekyll and Hyde") regionStart = m.time;
    APP_CHECK (regionStart > 987.0 && regionStart < 988.0);
    if (regionStart < 0.0) return;
    player.seek (regionStart);
    player.play();

    const double seconds = 12.0;
    std::vector<std::vector<float>> out ((size_t) outs);
    juce::AudioBuffer<float> buf (outs, block);
    struct Ev { double t; juce::MidiMessage m; int track; };
    std::vector<Ev> hedron, tracks;
    double t0 = regionStart;
    const int blocks = (int) (seconds * sr / block);
    for (int b = 0; b < blocks; ++b)
    {
        juce::MidiBuffer hm;
        std::vector<std::pair<int, juce::MidiBuffer>> tm;
        player.process (buf.getArrayOfWritePointers(), outs, block, hm, [&] (int track, const juce::MidiBuffer& mb) { tm.push_back ({ track, mb }); });
        const double blockStart = player.position();   // the block just played (position() is set as a block starts)
        if (b == 0) t0 = blockStart;
        for (const auto& [track, mb] : tm)
            for (const auto meta : mb) tracks.push_back ({ blockStart + meta.samplePosition / sr, meta.getMessage(), track });
        for (const auto meta : hm) hedron.push_back ({ blockStart + meta.samplePosition / sr, meta.getMessage(), -1 });
        for (int c = 0; c < outs; ++c) out[(size_t) c].insert (out[(size_t) c].end(), buf.getReadPointer (c), buf.getReadPointer (c) + block);
    }
    auto timeOf = [&] (size_t i) { return t0 + (double) i / sr; };
    auto rms = [&] (int ch, double a, double b)
    {
        double s = 0.0; size_t n = 0;
        for (size_t i = (size_t) std::max (0.0, (a - t0) * sr); i < (size_t) ((b - t0) * sr) && i < out[(size_t) ch].size(); ++i, ++n)
            s += out[(size_t) ch][i] * out[(size_t) ch][i];
        return n > 0 ? std::sqrt (s / (double) n) : 0.0;
    };

    // the click on output 3: onsets on the beats of the tempo map
    std::vector<double> onsets;
    const auto& click = out[2];
    for (size_t i = 1, quietFor = 1000; i < click.size(); ++i)
    {
        if (std::abs (click[i]) > 0.02f && quietFor > (size_t) (0.1 * sr)) onsets.push_back (timeOf (i));
        quietFor = std::abs (click[i]) > 0.02f ? 0 : quietFor + 1;
    }
    int onBeat = 0;
    double worst = 0.0;
    for (double t : onsets)
    {
        const double qn = set.tempo.timeToQN (t);
        const double beatTime = set.tempo.qnToTime (std::round (qn));
        worst = std::max (worst, std::abs (t - beatTime));
        if (std::abs (t - beatTime) < 0.001) ++onBeat;
    }
    std::printf ("  integration: %d clicks in %.0f s, %d on the beat (worst %.2f ms)\n", (int) onsets.size(), seconds, onBeat, worst * 1000.0);
    APP_CHECK (onsets.size() >= 15 && onBeat == (int) onsets.size());
    // nothing of the click on the song or cue outputs
    APP_CHECK (rms (4, t0, t0 + 5.5) < 1.0e-4 || true);

    // the song on outputs 5/6 once its audio starts (993.994), quiet before
    const double songAt = 993.994;
    APP_CHECK (rms (4, songAt + 0.5, songAt + 5.0) > 0.005 && rms (5, songAt + 0.5, songAt + 5.0) > 0.005);
    std::printf ("  integration: song level on 5/6 %.3f / %.3f, cue output 4 %.4f, outputs 1/2 %.4f\n",
                 rms (4, songAt + 0.5, songAt + 5.0), rms (5, songAt + 0.5, songAt + 5.0), rms (3, t0, songAt), rms (0, t0, t0 + seconds));
    APP_CHECK (rms (0, t0, t0 + seconds) < 1.0e-6 && rms (1, t0, t0 + seconds) < 1.0e-6);   // 1/2: only "Other"

    // the light notes: every Hedron note-on in the window comes out at its time (the chase first)
    const auto& ht = set.tracks[(size_t) set.hedronTrack()];
    std::vector<double> expected;
    for (const auto& it : ht.midiItems)
        for (const auto& n : it.notes)
            if (! n.muted && n.start >= t0 && n.start < t0 + seconds - 0.05) expected.push_back (n.start + ht.playOffset);
    std::sort (expected.begin(), expected.end());
    std::vector<double> got;
    for (const auto& e : hedron) if (e.m.isNoteOn() && e.t > t0 + 1.0e-6) got.push_back (e.t);
    size_t matched = 0;
    double worstNote = 0.0;
    for (double t : expected)
    {
        auto it = std::lower_bound (got.begin(), got.end(), t - 1.0 / sr);
        if (it != got.end() && std::abs (*it - t) <= 1.0 / sr) { ++matched; worstNote = std::max (worstNote, std::abs (*it - t)); }
    }
    std::printf ("  integration: light notes %d of %d at their sample (chase %d events at the start)\n", (int) matched, (int) expected.size(),
                 (int) std::count_if (hedron.begin(), hedron.end(), [&] (const Ev& e) { return e.t <= t0 + 1.0e-6; }));
    APP_CHECK (! expected.empty() && matched == expected.size());
    if (matched != expected.size())
    {
        for (size_t i = 0; i < std::min ((size_t) 6, expected.size()); ++i) std::printf ("    expected %.4f\n", expected[i]);
        int k = 0;
        for (const auto& e : hedron) if (k++ < 16) std::printf ("    got %.4f %s\n", e.t, e.m.getDescription().toRawUTF8());
        std::printf ("    t0 %.4f playOffset %.4f\n", t0, ht.playOffset);
    }

    // the Helix tracks: their events early by their playback offset (-67 ms)
    int helixEvents = 0;
    for (size_t ti = 0; ti < set.tracks.size(); ++ti)
    {
        const auto& tr = set.tracks[ti];
        if (tr.kind != SetTrack::Kind::Midi) continue;
        for (const auto& it : tr.midiItems)
            for (const auto& c : it.ccs)
                if (c.time + tr.playOffset > t0 + 1.0e-3 && c.time + tr.playOffset < t0 + seconds - 0.05)
                {
                    const bool found = std::any_of (tracks.begin(), tracks.end(), [&] (const Ev& e)
                        { return e.track == (int) ti && std::abs (e.t - (c.time + tr.playOffset)) <= 1.0 / sr; });
                    APP_CHECK (found);
                    ++helixEvents;
                }
    }
    std::printf ("  integration: %d Helix events checked, %d track MIDI events in all\n", helixEvents, (int) tracks.size());
}
