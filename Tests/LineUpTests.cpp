// Lining up an original song with the click (Source/LineUp.h): made-up drums a known amount off the beat, and (with
// HEDRON_RPP_FILES naming the Post Void project) the band's real songs.

#include "AppTests.h"
#include "../Source/LineUp.h"
#include "../Source/RppImport.h"
#include "../Source/AppLogic.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

using namespace sl;

namespace
{
/** Kicks and snares on the 8th notes of bpm from `first`, `late` seconds late, as a wav. */
juce::File drums (const juce::File& dir, const juce::String& name, double bpm, double first, double late, double seconds)
{
    const int sr = 44100;
    juce::AudioBuffer<float> b (2, (int) (seconds * sr));
    b.clear();
    juce::Random rnd (7);
    const double eighth = 30.0 / bpm;
    int k = 0;
    for (double t = first + late; t < seconds - 0.3; t += eighth, ++k)
    {
        const int at = (int) std::round (t * sr);
        const bool kick = k % 4 == 0, snare = k % 4 == 2;
        for (int i = 0; i < (int) (0.25 * sr) && at + i < b.getNumSamples(); ++i)
        {
            const double x = i / (double) sr;
            double v = 0.0;
            if (kick) v += std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * x * (1.0 + 2.0 * std::exp (-x * 40.0))) * std::exp (-x * 18.0);
            if (snare) v += (rnd.nextFloat() * 2.0 - 1.0) * std::exp (-x * 30.0) * 0.8;
            v += (rnd.nextFloat() * 2.0 - 1.0) * std::exp (-x * 120.0) * 0.25;   // a hi-hat on every 8th
            for (int ch = 0; ch < 2; ++ch) b.addSample (ch, at + i, (float) (v * 0.5));
        }
    }
    auto f = dir.getChildFile (name + ".wav");
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), sr, 2, 24, {}, 0));
    if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

void realSongs (int& failures)
{
    juce::File project;
    for (const auto& p : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_FILES", {}), ";", ""))
        if (juce::File (p).getFileName().startsWith ("Post Void")) project = juce::File (p);
    if (! project.existsAsFile()) return;
    ShowSet set;
    RppImportReport report;
    juce::String error;
    if (! importRpp (project, set, report, error)) return;
    const auto clips = lineUpClips (set);
    int originals = 0;
    for (const auto& [ti, ci] : clips) if (set.tracks[(size_t) ti].role == Role::Original) ++originals;
    APP_CHECK (originals == 6);
    const auto result = measureLineUp (set, clips);
    std::printf ("  line up (Post Void):\n%s\n", ("    " + lineUpReport (result).replace ("\n", "\n    ")).toRawUTF8());
    for (const auto& l : result) std::printf ("    %s: %+.1f ms, %d hits, %.0f %% in the pile, first %+.1f last %+.1f\n", l.song.toRawUTF8(), l.offset * 1000.0, l.hits, l.share * 100.0, l.first * 1000.0, l.last * 1000.0);
    for (const auto& l : result)
        APP_CHECK (l.sure ? std::abs (l.offset) < 0.03 : l.problem.isNotEmpty());   // a few ms to 20 ms late (measured apart with librosa)
    // measured again after the move: on the click
    auto moved = set;
    applyLineUp (moved, result);
    const auto again = measureLineUp (moved, clips);
    for (size_t i = 0; i < again.size() && i < result.size(); ++i)
        if (result[i].sure) APP_CHECK (again[i].sure && std::abs (again[i].offset) < 0.003);
}
} // namespace

void runLineUpTests (int& failures)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-lineup-tests");
    dir.createDirectory();

    // a song at 140 bpm from 2 s, its region from 0; the tempo map from 0
    ShowSet set;
    set.file = dir.getChildFile ("t.hedronset");
    set.tempo.set ({ TempoPoint { 0.0, 140.0, 4, 4 } });
    TimelineMarker region;
    region.region = true; region.number = 1; region.name = "Song"; region.time = 0.0; region.end = 70.0;
    set.markers.push_back (region);
    SetTrack orig;
    orig.name = "Track";
    orig.role = Role::Original;
    AudioClip c;
    c.position = 2.0;
    c.length = 60.0;
    orig.clips.push_back (c);
    set.tracks.push_back (orig);

    for (double late : { 0.0, 0.015, -0.012, 0.040 })
    {
        // the file's first hit is on the beat at 2 s (the clip's start: 2 s = 4.666 beats? no: 140 bpm, 8th = 0.2143 s;
        // 2 s isn't on the grid, so the hits start at the first 8th after it)
        const double firstEighth = std::ceil (2.0 / (30.0 / 140.0)) * (30.0 / 140.0) - 2.0;
        set.tracks[0].clips[0].file = drums (dir, "drums" + juce::String (juce::roundToInt (late * 1000)), 140.0, firstEighth, late, 60.0).getFullPathName();
        set.tracks[0].clips[0].position = 2.0;
        const auto clips = lineUpClips (set);
        APP_CHECK (clips.size() == 1);
        const auto r = measureLineUp (set, clips);
        APP_CHECK (r.size() == 1);
        if (r.empty()) continue;
        std::printf ("  line up: %+.1f ms late made, %+.1f ms measured (%d hits, %s)\n", late * 1000.0, r[0].offset * 1000.0, r[0].hits, r[0].sure ? "sure" : r[0].problem.toRawUTF8());
        APP_CHECK (r[0].sure && std::abs (r[0].offset - late) < 0.002);
        auto moved = set;
        const int n = applyLineUp (moved, r);
        APP_CHECK (n == (std::abs (late) >= 0.003 ? 1 : 0));
        APP_CHECK (std::abs (moved.tracks[0].clips[0].position - (2.0 - r[0].offset * (n > 0 ? 1.0 : 0.0))) < 1.0e-9);
        if (n > 0)
        {
            const auto again = measureLineUp (moved, clips);
            APP_CHECK (! again.empty() && std::abs (again[0].offset) < 0.002);
            APP_CHECK (lineUpReport (r).contains (late > 0 ? "earlier" : "later"));
            // measured, then moved by hand: not moved again
            auto changed = set;
            changed.tracks[0].clips[0].position += 1.0;
            APP_CHECK (applyLineUp (changed, r) == 0);
        }
        else APP_CHECK (lineUpReport (r).contains ("already on the click"));
    }
    // a backing track isn't an original song; a song asked for by index
    {
        auto other = set;
        other.tracks[0].role = Role::Song;
        other.tracks[0].clips[0].file = dir.getChildFile ("song.wav").getFullPathName();
        APP_CHECK (lineUpClips (other).empty());
        APP_CHECK (lineUpClips (set, { 0 }).size() == 1 && lineUpClips (set, { 1 }).empty());
    }
    // drum recordings are lined up too, each on its own: by the track's name or the file's (a muted track as in the
    // band's set: "Samples" with "end-of-dawn-drums.wav"); not the click's or cues' track, nor rehearsal drum stems
    {
        auto withDrums = set;
        SetTrack drumsTrack;
        drumsTrack.name = "Samples";
        drumsTrack.role = Role::Other;
        drumsTrack.muted = true;
        AudioClip d = set.tracks[0].clips[0];
        d.file = drums (dir, "end-of-dawn-drums", 140.0, std::ceil (2.0 / (30.0 / 140.0)) * (30.0 / 140.0) - 2.0, 0.009, 60.0).getFullPathName();
        d.name = "end-of-dawn-drums.wav";
        drumsTrack.clips.push_back (d);
        withDrums.tracks.push_back (drumsTrack);
        APP_CHECK (isDrumClip (drumsTrack, d));
        const auto clips = lineUpClips (withDrums);
        APP_CHECK (clips.size() == 2 && clips[1] == std::make_pair (1, 0));
        const auto r = measureLineUp (withDrums, { clips[1] });
        APP_CHECK (r.size() == 1 && r[0].drums && r[0].sure && std::abs (r[0].offset - 0.009) < 0.002);
        APP_CHECK (lineUpReport (r).startsWith ("Song (drums): 9 ms earlier"));
        APP_CHECK (applyLineUp (withDrums, r) == 1 && std::abs (withDrums.tracks[1].clips[0].position - (2.0 - r[0].offset)) < 1.0e-9);

        auto named = drumsTrack;
        named.name = "Drums";
        named.clips[0].name = "take.wav";
        named.clips[0].file = "Media/take.wav";
        APP_CHECK (isDrumClip (named, named.clips[0]));
        auto plain = named;
        plain.name = "Samples";
        APP_CHECK (! isDrumClip (plain, plain.clips[0]));
        auto windowsPath = plain;
        windowsPath.clips[0].file = "Media\\silent-thoughts-drums.wav";
        APP_CHECK (isDrumClip (windowsPath, windowsPath.clips[0]));
        auto stem = drumsTrack;
        stem.name = "Kick (drum stem)";
        APP_CHECK (! isDrumClip (stem, stem.clips[0]));
        auto click = drumsTrack;
        click.role = Role::Click;
        APP_CHECK (! isDrumClip (click, click.clips[0]));
    }
    // a file that isn't there
    {
        auto missing = set;
        missing.tracks[0].clips[0].file = dir.getChildFile ("nope.wav").getFullPathName();
        const auto r = measureLineUp (missing, lineUpClips (missing));
        APP_CHECK (r.size() == 1 && ! r[0].sure && applyLineUp (missing, r) == 0 && lineUpReport (r).contains ("left as it is"));
    }
    realSongs (failures);
    dir.deleteRecursively();
}
