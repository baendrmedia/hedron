#include "LineUp.h"
#include "AppLogic.h"
#include "DrumHits.h"
#include "AudioOverview.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>

namespace sl
{

using app::songsOf;
using app::songAt;

bool isDrumClip (const SetTrack& t, const AudioClip& c)
{
    if (t.kind != SetTrack::Kind::Audio || t.role == Role::Click || t.role == Role::Cues) return false;
    if (t.name.containsIgnoreCase ("(drum stem)")) return false;
    return t.name.containsIgnoreCase ("drum") || c.name.containsIgnoreCase ("drum")
        || c.file.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false).containsIgnoreCase ("drum");
}

std::vector<std::pair<int, int>> lineUpClips (const ShowSet& set, const std::vector<int>& songs)
{
    const auto all = songsOf (set);
    std::vector<std::pair<int, int>> out;
    for (size_t ti = 0; ti < set.tracks.size(); ++ti)
    {
        const auto& t = set.tracks[ti];
        if (t.kind != SetTrack::Kind::Audio) continue;
        const bool original = t.role == Role::Original && ! t.ownOutputs;
        for (size_t ci = 0; ci < t.clips.size(); ++ci)
        {
            const auto& c = t.clips[ci];
            if (c.muted || c.length <= 1.0 || c.file.isEmpty()) continue;
            if (! original && ! isDrumClip (t, c)) continue;
            // in one of the songs asked for: the song its middle is in
            const int s = songAt (all, c.position + c.length * 0.5);
            if (! songs.empty() && std::find (songs.begin(), songs.end(), s) == songs.end()) continue;
            out.push_back ({ (int) ti, (int) ci });
        }
    }
    return out;
}

static double median (std::vector<double> v)
{
    if (v.empty()) return 0.0;
    const auto mid = v.begin() + (std::ptrdiff_t) (v.size() / 2);
    std::nth_element (v.begin(), mid, v.end());
    return *mid;
}

/** Where most deviations pile up: the peak of their density (Gaussian, 4 ms wide) between -45 and +45 ms, then the
    median of those within 10 ms of it. share: how many of them are that close. */
static double densityPeak (const std::vector<double>& dev, double* share = nullptr)
{
    if (dev.empty()) { if (share != nullptr) *share = 0.0; return 0.0; }
    double best = -1.0, at = 0.0;
    for (double x = -0.045; x <= 0.045 + 1.0e-9; x += 0.0005)
    {
        double d = 0.0;
        for (double v : dev) { const double z = (v - x) / 0.004; d += std::exp (-0.5 * z * z); }
        if (d > best) { best = d; at = x; }
    }
    std::vector<double> close;
    for (double v : dev) if (std::abs (v - at) <= 0.010) close.push_back (v);
    if (share != nullptr) *share = (double) close.size() / (double) dev.size();
    return close.empty() ? at : median (close);
}

static std::vector<double> deviations (const std::vector<double>& hitTimes, const TempoMap& tempo)
{
    // from the nearest 16th note: metal has plenty of them, and fills; the hits on the grid are the pile
    std::vector<double> dev;
    dev.reserve (hitTimes.size());
    for (double t : hitTimes)
    {
        const double sixteenth = std::round (tempo.timeToQN (t) * 4.0) * 0.25;
        dev.push_back (t - tempo.qnToTime (sixteenth) - kDrumHitLag);
    }
    return dev;
}

double offsetFromClick (const std::vector<double>& hitTimes, const TempoMap& tempo, double* first, double* last, double* share)
{
    const auto dev = deviations (hitTimes, tempo);
    const size_t third = dev.size() / 3;
    if (first != nullptr) *first = densityPeak (third > 10 ? std::vector<double> (dev.begin(), dev.begin() + (std::ptrdiff_t) third) : dev);
    if (last != nullptr) *last = densityPeak (third > 10 ? std::vector<double> (dev.end() - (std::ptrdiff_t) third, dev.end()) : dev);
    return densityPeak (dev, share);
}

/** The clip as it plays, mono at sr (from its start, as long as it is on the timeline). */
static bool readClip (const ShowSet& set, const AudioClip& c, int sr, std::vector<float>& mono)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (set.resolve (c.file)));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0) return false;
    const double step = reader->sampleRate * c.rate / sr;               // file samples per output sample
    const auto outN = (size_t) std::max (0.0, c.length * sr);
    mono.assign (outN, 0.0f);
    const int chans = (int) std::min (2u, reader->numChannels);
    const double srcStart = c.offset * reader->sampleRate;
    constexpr int kBlock = 1 << 16;
    juce::AudioBuffer<float> buf (chans, kBlock + 2);
    juce::int64 bufFrom = -1;
    for (size_t i = 0; i < outN; ++i)
    {
        const double x = srcStart + (double) i * step;
        auto k = (juce::int64) x;
        if (! c.loop && k + 1 >= reader->lengthInSamples) { mono.resize (i); break; }
        if (bufFrom < 0 || k < bufFrom || k + 1 >= bufFrom + kBlock)
        {
            bufFrom = k;
            readLooped (*reader, buf, kBlock + 2, bufFrom, c.loop);
        }
        const auto j = (int) (k - bufFrom);
        const float f = (float) (x - (double) k);
        float v = 0.0f;
        for (int ch = 0; ch < chans; ++ch)
            v += buf.getSample (ch, j) + (buf.getSample (ch, j + 1) - buf.getSample (ch, j)) * f;
        mono[i] = v / (float) chans;
    }
    return true;
}

std::vector<LineUp> measureLineUp (const ShowSet& set, const std::vector<std::pair<int, int>>& clips, const std::function<bool()>& keepGoing)
{
    const auto songs = songsOf (set);
    std::vector<LineUp> out;
    for (const auto& [ti, ci] : clips)
    {
        if (keepGoing && ! keepGoing()) break;
        if (! juce::isPositiveAndBelow (ti, (int) set.tracks.size()) || ! juce::isPositiveAndBelow (ci, (int) set.tracks[(size_t) ti].clips.size())) continue;
        const auto& c = set.tracks[(size_t) ti].clips[(size_t) ci];
        LineUp l;
        l.track = ti;
        l.clip = ci;
        l.position = c.position;
        l.file = c.file;
        const int s = songAt (songs, c.position + c.length * 0.5);
        l.song = juce::isPositiveAndBelow (s, (int) songs.size()) ? songs[(size_t) s].name : c.name;
        l.drums = set.tracks[(size_t) ti].role != Role::Original && isDrumClip (set.tracks[(size_t) ti], c);
        constexpr int sr = 22050;
        std::vector<float> mono;
        if (! readClip (set, c, sr, mono)) { l.problem = "can't read " + c.file; out.push_back (l); continue; }
        auto hits = findDrumHits (mono, sr);
        // the clear ones: the louder half of the kicks and snares
        std::vector<float> strength;
        for (const auto& h : hits) strength.push_back (h.kick + h.snare);
        std::vector<double> times;
        if (! strength.empty())
        {
            auto sorted = strength;
            std::sort (sorted.begin(), sorted.end());
            const float cut = sorted[sorted.size() / 2];
            for (size_t i = 0; i < hits.size(); ++i)
                if (strength[i] >= cut) times.push_back (c.position + hits[i].time);
        }
        l.hits = (int) times.size();
        if (l.hits < 30) { l.problem = "too few drum hits to tell"; out.push_back (l); continue; }
        double share = 0.0;
        l.offset = offsetFromClick (times, set.tempo, &l.first, &l.last, &share);
        l.share = share;
        // sure: a clear pile (hits spread evenly put about a quarter within 10 ms of any spot at 180 bpm, an eighth at
        // 100 bpm; the band's songs have a third to a half there), not at the edge of what's looked at
        l.sure = share >= 0.3 && std::abs (l.offset) <= 0.045;
        if (! l.sure) l.problem = std::abs (l.offset) > 0.045 ? "more than 45 ms off: is the song's tempo right?" : "its drum hits don't sit on the click clearly enough to tell";
        out.push_back (l);
    }
    return out;
}

int applyLineUp (ShowSet& set, const std::vector<LineUp>& lineUps)
{
    int moved = 0;
    for (const auto& l : lineUps)
    {
        if (! l.sure || std::abs (l.offset) < 0.003) continue;
        if (! juce::isPositiveAndBelow (l.track, (int) set.tracks.size())) continue;
        auto& clips = set.tracks[(size_t) l.track].clips;
        if (! juce::isPositiveAndBelow (l.clip, (int) clips.size())) continue;
        auto& c = clips[(size_t) l.clip];
        if (c.file != l.file || std::abs (c.position - l.position) > 1.0e-9) continue;   // changed since it was measured
        const double to = c.position - l.offset;
        if (to >= 0.0) c.position = to;
        else { c.offset += -to * c.rate; c.length = std::max (0.0, c.length + to); c.position = 0.0; }   // keep it at the set's start
        ++moved;
    }
    return moved;
}

juce::String lineUpReport (const std::vector<LineUp>& lineUps)
{
    juce::StringArray lines;
    for (const auto& l : lineUps)
    {
        const auto ms = juce::roundToInt (std::abs (l.offset) * 1000.0);
        juce::String line = l.song + (l.drums ? " (drums): " : ": ");
        if (l.problem.isNotEmpty() && ! l.sure) line << "left as it is (" << l.problem << ")";
        else if (std::abs (l.offset) < 0.003) line << "already on the click (" << ms << " ms)";
        else line << ms << " ms " << (l.offset > 0.0 ? "earlier" : "later");
        // a song that drifts against the click: lined up on the middle
        if (l.sure && std::abs (l.last - l.first) >= 0.008)
            line << ", drifts from " << juce::roundToInt (l.first * 1000.0) << " to " << juce::roundToInt (l.last * 1000.0) << " ms: lined up on the middle";
        lines.add (line);
    }
    return lines.joinIntoString ("\n");
}

} // namespace sl
