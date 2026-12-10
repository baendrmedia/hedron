// The starter light show's section finder (Source/SongSections): sections of made-up songs (quiet intro, verses,
// loud choruses, an outro, silence around them), with and without a drum stem, on the bars of their tempo. And a tool:
// HedronTests --sections-set <a .hedronset> prints what it finds in each song next to the song's own markers.
#include "AppTests.h"
#include "../Source/SongSections.h"
#include "../Source/AppSet.h"
#include "../Source/AppLogic.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <random>

using namespace sl;
using namespace sl::app;

namespace
{
constexpr double kPi = 3.14159265358979323846;

/** A made-up song: sections of chords and drums, bar by bar. */
struct Synth
{
    int sr = 22050;
    double bpm = 120.0, start = 0.0;   // start: where bar 0 begins (seconds of silence before it)
    int beatsPerBar = 4;
    std::vector<float> mix, drums;
    std::vector<double> bars;
    std::mt19937 rng { 7 };

    double barLen() const { return beatsPerBar * 60.0 / bpm; }
    void ensure (size_t n) { if (mix.size() < n) { mix.resize (n, 0.0f); drums.resize (n, 0.0f); } }

    void chord (double t0, double t1, std::initializer_list<double> hz, float level, int harmonics)
    {
        const auto s0 = (size_t) (t0 * sr), s1 = (size_t) (t1 * sr);
        ensure (s1);
        for (size_t s = s0; s < s1; ++s)
        {
            const double t = (double) s / sr;
            double v = 0.0;
            for (double f : hz)
                for (int h = 1; h <= harmonics; ++h) v += std::sin (2.0 * kPi * f * h * t) / h;
            mix[s] += (float) (v * level / (double) hz.size());
        }
    }
    void hit (double t, int kind, float level)   // 0 kick, 1 snare, 2 crash (with a kick under it)
    {
        const double len = kind == 0 ? 0.12 : kind == 1 ? 0.15 : 0.6;
        const auto s0 = (size_t) (t * sr), s1 = (size_t) ((t + len) * sr);
        ensure (s1 + 1);
        std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
        float prev = 0.0f;
        for (size_t s = s0; s < s1; ++s)
        {
            const double x = (double) (s - s0) / sr;
            float v = 0.0f;
            if (kind == 0) v = (float) (std::sin (2.0 * kPi * (55.0 + 60.0 * std::exp (-x * 30.0)) * x) * std::exp (-x * 25.0));
            if (kind == 1) v = (float) ((noise (rng) * 0.8 + std::sin (2.0 * kPi * 190.0 * x) * 0.5) * std::exp (-x * 30.0));
            if (kind == 2) { const float n = noise (rng); v = (float) ((n - prev) * 0.7 * std::exp (-x * 5.0)); prev = n; }
            drums[s] += v * level;
            mix[s] += v * level;
        }
        if (kind == 2) hit (t, 0, level);
    }
    /** Bars [from, to): a section. kind: 0 quiet pad, 1 verse, 2 chorus, 3 silence */
    void section (int from, int to, int kind)
    {
        for (int b = from; b < to; ++b)
        {
            const double t0 = start + b * barLen(), beat = 60.0 / bpm;
            if (kind == 0) chord (t0, t0 + barLen(), { 220.0, 330.0 }, 0.04f, 1);
            if (kind == 1)
            {
                chord (t0, t0 + barLen(), { 220.0, 277.2, 329.6 }, 0.10f, 2);
                for (int k = 0; k < beatsPerBar; ++k) hit (t0 + k * beat, k % 2 == 0 ? 0 : 1, 0.25f);
            }
            if (kind == 2)
            {
                chord (t0, t0 + barLen(), { 196.0, 246.9, 293.7, 392.0 }, 0.30f, 6);
                for (int k = 0; k < beatsPerBar * 2; ++k)
                {
                    const double t = t0 + k * beat * 0.5;
                    if (k == 0 && (b - from) % 4 == 0) hit (t, 2, 0.6f);
                    else if (k % 4 == 2) hit (t, 1, 0.6f);
                    else hit (t, 0, 0.6f);
                }
            }
        }
        ensure ((size_t) ((start + to * barLen()) * sr));
    }
    void finishBars (int n)
    {
        bars.clear();
        for (int b = 0; b <= n; ++b) bars.push_back (start + b * barLen());
        ensure ((size_t) (bars.back() * sr) + 1);
    }
    SectionAudio audio (bool withDrums) const
    {
        SectionAudio a;
        a.mix = mix;
        if (withDrums) a.drums = drums;
        a.sampleRate = sr;
        a.bars = bars;
        a.beatsPerBar = beatsPerBar;
        return a;
    }
};

juce::String rolesOf (const SectionAnalysis& a)
{
    juce::StringArray s;
    for (const auto& x : a.sections) if (! x.silent()) s.add (juce::String (sectionRoleName (x.role)) + "@" + juce::String (x.startBar) + "e" + juce::String (x.energy));
    return s.joinIntoString (" ");
}

/** The song every test plays: 2 bars count-in, intro 8, verse 8, chorus 8, verse 8, chorus 8, outro 8, 2 bars silent. */
Synth songWithSections (double bpm, double start)
{
    Synth s;
    s.bpm = bpm;
    s.start = start;
    s.section (2, 10, 0);
    s.section (10, 18, 1);
    s.section (18, 26, 2);
    s.section (26, 34, 1);
    s.section (34, 42, 2);
    s.section (42, 50, 0);
    s.finishBars (52);
    return s;
}

void checkSong (int& failures, const SectionAnalysis& a, const char* what)
{
    const auto markers = starterMarkers (a);
    juce::StringArray words;
    for (const auto& [bar, w] : markers) words.add (juce::String (bar) + ":" + w);
    std::printf ("  sections (%s): %s\n", what, words.joinIntoString (", ").toRawUTF8());
    APP_CHECK (a.firstSoundBar == 2 && a.lastSoundBar == 49);
    // the boundaries are the song's own, on its bars
    std::vector<int> starts;
    for (const auto& [bar, w] : markers) starts.push_back (bar);
    APP_CHECK ((starts == std::vector<int> { 2, 10, 18, 26, 34, 42, 50 }));
    // what they are: an intro, the verse and the chorus twice each (the same words: the same part), an outro, lights out
    APP_CHECK (markers.size() == 7);
    if (markers.size() != 7) return;
    APP_CHECK (markers[0].second.startsWith ("Intro "));
    APP_CHECK (markers[1].second.startsWith ("Verse ") && markers[3].second == markers[1].second);
    APP_CHECK (markers[2].second.startsWith ("Chorus ") && markers[4].second == markers[2].second);
    APP_CHECK (markers[5].second.startsWith ("Outro "));
    APP_CHECK (markers[6].second == "End dark");
    // quiet by default: calm intro and outro, the verse under the chorus, nothing flat out
    auto energy = [] (const juce::String& w) { return w.getTrailingIntValue(); };
    APP_CHECK (energy (markers[0].second) <= 2 && energy (markers[5].second) <= 2);
    APP_CHECK (energy (markers[1].second) < energy (markers[2].second));
    APP_CHECK (energy (markers[2].second) == 4);
    APP_CHECK (a.names().joinIntoString (", ") == "Intro, Verse, Chorus, Verse, Chorus, Outro, End");
}

void testSections (int& failures)
{
    {   // with a drum stem: the sections, and the flashes from the drums (snares and big hits, no plain kicks)
        auto s = songWithSections (120.0, 0.0);
        const auto in = s.audio (true);
        const auto a = findSongSections (in);
        std::printf ("  roles: %s\n", rolesOf (a).toRawUTF8());
        APP_CHECK (a.fromDrumStem);
        checkSong (failures, a, "with drums");
        const auto picks = starterDrumPicks (a, in);
        int snares = 0, big = 0, inVerse = 0, inQuiet = 0;
        for (const auto& p : picks)
        {
            APP_CHECK (p.kind == DrumKind::Snare || p.kind == DrumKind::Crash);
            if (p.kind == DrumKind::Snare) ++snares; else ++big;
            const int bar = (int) (p.time / s.barLen());
            if ((bar >= 10 && bar < 18) || (bar >= 26 && bar < 34)) ++inVerse;
            if (bar < 10 || bar >= 42) ++inQuiet;
        }
        std::printf ("  starter flashes: %d snares, %d big hits (%d in the verses)\n", snares, big, inVerse);
        // the choruses: a snare on 2 and 4 of every bar (16 bars), a big hit every 4 bars; nothing in the quiet parts
        APP_CHECK (snares >= 28 && snares <= 70);
        APP_CHECK (big >= 3 && big <= 6);
        APP_CHECK (inQuiet == 0);
        // the chorus has 6 kicks a bar: none of them is a flash
        APP_CHECK ((int) picks.size() < 16 * 6);
    }
    {   // no drum stem: the drums are heard in the mix, the sections are the same
        auto s = songWithSections (120.0, 0.0);
        const auto a = findSongSections (s.audio (false));
        APP_CHECK (! a.fromDrumStem);
        checkSong (failures, a, "no drums");
    }
    {   // another tempo, and bar 1 a moment into the audio: the sections start on the song's bar lines
        auto s = songWithSections (137.0, 0.37);
        const auto in = s.audio (false);
        const auto a = findSongSections (in);
        checkSong (failures, a, "137 BPM, bar 1 at 0.37 s");
        for (const auto& sec : a.sections) APP_CHECK (sec.startBar >= 0 && sec.endBar <= (int) in.bars.size() - 1 && sec.startBar < sec.endBar);
    }
    {   // nothing to go by: silence, too short, no bars
        Synth s;
        s.finishBars (16);
        APP_CHECK (findSongSections (s.audio (false)).sections.empty());
        SectionAudio none;
        none.mix.assign (22050, 0.1f);
        none.bars = { 0.0, 0.5 };
        APP_CHECK (findSongSections (none).sections.empty());
    }
    {   // stopped halfway
        auto s = songWithSections (120.0, 0.0);
        APP_CHECK (findSongSections (s.audio (false), [] { return true; }).cancelled);
    }
}

//==============================================================================
// the tool: a set's songs, what the finder makes of them against the song's own markers

std::vector<float> readSongAudio (const ShowSet& set, const SongInfo& song, int sr, bool drumsOnly)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::vector<float> out ((size_t) ((song.end - song.start) * sr) + 1, 0.0f);
    bool haveOriginal = false;
    for (const auto& t : set.tracks)
        for (const auto& c : t.clips) haveOriginal = haveOriginal || (t.role == Role::Original && c.position < song.end && c.position + c.length > song.start);
    for (const auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.role == Role::Click || t.role == Role::Cues || t.role == Role::Samples) continue;
        for (const auto& c : t.clips)
        {
            if (c.muted || c.position >= song.end || c.position + c.length <= song.start) continue;
            const bool drums = (t.name + " " + c.name).containsIgnoreCase ("drum");
            if (drums != drumsOnly) continue;
            if (! drumsOnly && haveOriginal && t.role != Role::Original) continue;
            std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (set.resolve (c.file)));
            if (r == nullptr) continue;
            juce::AudioBuffer<float> buf ((int) std::min (2u, r->numChannels), (int) r->lengthInSamples);
            r->read (&buf, 0, (int) r->lengthInSamples, 0, true, buf.getNumChannels() > 1);
            const double step = r->sampleRate / sr;
            for (size_t i = 0; i < out.size(); ++i)
            {
                const double t = song.start + (double) i / sr;
                if (t < c.position || t >= c.position + c.length) continue;
                const double x = (c.offset + (t - c.position)) * r->sampleRate;
                const int k = (int) x;
                if (k + 1 >= buf.getNumSamples()) continue;
                float v = 0.0f;
                for (int ch = 0; ch < buf.getNumChannels(); ++ch) v += buf.getSample (ch, k);
                out[i] += v / (float) buf.getNumChannels() * c.gain;
            }
            juce::ignoreUnused (step);
        }
    }
    return out;
}
}

void runSectionTests (int& failures)
{
    testSections (failures);
}

int sectionsTool (const char* setPath)
{
    const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (setPath);
    ShowSet set;
    juce::String error;
    if (! loadSet (file, set, error)) { std::printf ("%s\n", error.toRawUTF8()); return 1; }
    constexpr int sr = 22050;
    for (const auto& song : songsOf (set))
    {
        SectionAudio in;
        in.sampleRate = sr;
        in.mix = readSongAudio (set, song, sr, false);
        in.drums = readSongAudio (set, song, sr, true);
        bool anyDrums = false;
        for (float v : in.drums) anyDrums = anyDrums || v != 0.0f;
        if (! anyDrums) in.drums.clear();
        std::vector<GridLine> barLines;
        for (const auto& l : set.tempo.grid (song.start - 1.0e-6, song.end))
            if (l.beat == 0) barLines.push_back (l);
        int beats = 0;
        for (const auto& l : set.tempo.grid (song.start - 1.0e-6, song.end)) { if (l.beat == 0 && beats > 0) break; ++beats; }
        in.beatsPerBar = std::max (1, beats);
        for (const auto& l : barLines) in.bars.push_back (l.time - song.start);
        in.bars.push_back (song.end - song.start);
        const auto a = findSongSections (in);
        auto barOf = [&] (double t) { int b = 0; while (b + 1 < (int) in.bars.size() && in.bars[(size_t) b + 1] <= t - song.start + 1.0e-3) ++b; return b; };
        std::printf ("\n%s (%d bars, %d beats a bar, %s)\n", song.name.toRawUTF8(), (int) in.bars.size() - 1, in.beatsPerBar, in.drums.empty() ? "no drum stem" : "drum stem");
        std::printf ("  found:\n");
        std::vector<int> found;
        for (const auto& [bar, w] : starterMarkers (a)) { found.push_back (bar); std::printf ("    bar %3d  %s\n", bar + 1, w.toRawUTF8()); }
        for (const auto& s : a.sections)
            std::printf ("      [%3d-%3d] %-7s e%d  %6.1f dB  %4.1f hits/beat  group %d  sim %.2f\n", s.startBar + 1, s.endBar, sectionRoleName (s.role), s.energy, s.db, s.density, s.group, s.similarity);
        std::printf ("  the song's own markers:\n");
        std::vector<int> own;
        for (const auto& m : set.markers)
        {
            if (m.region || m.time < song.start - 1.0e-3 || m.time >= song.end || m.name.startsWith ("!") || m.name.trim().isEmpty()) continue;
            const int bar = barOf (m.time);
            if (own.empty() || own.back() != bar) own.push_back (bar);
            std::printf ("    bar %3d  %s\n", bar + 1, m.name.substring (0, 70).toRawUTF8());
        }
        // how close: the song's part starts that have a found start within a bar, and the other way round
        auto near = [] (const std::vector<int>& xs, int b, int tol) { for (int x : xs) if (std::abs (x - b) <= tol) return true; return false; };
        int hitExact = 0, hitNear = 0, foundRight = 0;
        for (int b : own) { hitExact += near (found, b, 0) ? 1 : 0; hitNear += near (found, b, 1) ? 1 : 0; }
        for (int b : found) foundRight += near (own, b, 1) ? 1 : 0;
        std::printf ("  the song's %d part starts: %d found on the bar, %d within a bar; %d of the %d found starts are the song's (within a bar)\n",
                     (int) own.size(), hitExact, hitNear, foundRight, (int) found.size());
    }
    return 0;
}
