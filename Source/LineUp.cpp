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

//==============================================================================
// a new recording in place of the old one

namespace
{
constexpr int kMatchSr = 8000, kHop = 40;          // onsets every 5 ms
constexpr double kFrame = (double) kHop / kMatchSr;

/** Where sounds start: how much louder each 5 ms is than the one before (in dB, only what rises). */
std::vector<float> onsets (const std::vector<float>& mono)
{
    const size_t n = mono.size() / kHop;
    std::vector<float> e (n), out (n, 0.0f);
    for (size_t i = 0; i < n; ++i)
    {
        double sum = 0.0;
        for (int k = 0; k < kHop; ++k) { const float v = mono[i * kHop + (size_t) k]; sum += (double) v * v; }
        e[i] = (float) std::log10 (1.0e-7 + sum / kHop);
    }
    for (size_t i = 1; i < n; ++i) out[i] = std::max (0.0f, e[i] - e[i - 1]);
    return out;
}

/** A little blurred (over 25 ms), so two recordings a few ms apart in places still meet. */
std::vector<float> smooth (const std::vector<float>& v)
{
    std::vector<float> out (v.size(), 0.0f);
    const float k[5] = { 0.25f, 0.5f, 1.0f, 0.5f, 0.25f };
    for (size_t i = 0; i < v.size(); ++i)
        for (int d = -2; d <= 2; ++d)
            if (const long j = (long) i + d; j >= 0 && j < (long) v.size()) out[i] += k[d + 2] * v[(size_t) j];
    return out;
}

/** Every 4 frames as one (the loudest rise of them): 20 ms steps, for a quick look over the whole file. */
std::vector<float> coarse (const std::vector<float>& v)
{
    std::vector<float> out (v.size() / 4);
    for (size_t i = 0; i < out.size(); ++i) out[i] = std::max ({ v[4 * i], v[4 * i + 1], v[4 * i + 2], v[4 * i + 3] });
    return out;
}

/** How alike win (frames a .. a + len of `o`) is to `n` from frame j on (frames before `n`'s start count as silence):
    their correlation, -1 .. 1. */
struct Corr
{
    const std::vector<float>& o; size_t a, len;
    const std::vector<float>& n;
    double mo = 0.0, so = 0.0;
    std::vector<double> sum, sq;   // n's running sums

    Corr (const std::vector<float>& o_, size_t a_, size_t len_, const std::vector<float>& n_) : o (o_), a (a_), len (len_), n (n_)
    {
        for (size_t i = 0; i < len; ++i) mo += o[a + i];
        mo /= (double) len;
        for (size_t i = 0; i < len; ++i) so += (o[a + i] - mo) * (o[a + i] - mo);
        sum.assign (n.size() + 1, 0.0); sq.assign (n.size() + 1, 0.0);
        for (size_t i = 0; i < n.size(); ++i) { sum[i + 1] = sum[i] + n[i]; sq[i + 1] = sq[i] + (double) n[i] * n[i]; }
    }

    double at (long j) const
    {
        // the part of the window that falls into n
        const long from = std::max (0L, -j), to = std::min ((long) len, (long) n.size() - j);
        if (to - from < (long) len / 2 || so <= 0.0) return -1.0;
        double sn = sum[(size_t) (j + to)] - sum[(size_t) (j + from)], qn = sq[(size_t) (j + to)] - sq[(size_t) (j + from)];
        const double mn = sn / (double) len;   // (outside n: zeros)
        const double vn = qn - 2.0 * mn * sn + mn * mn * (double) len;
        if (vn <= 1.0e-12) return -1.0;
        // (o's deviations sum to zero over the window, so n's mean drops out; outside n it is 0)
        double cross = 0.0;
        for (long i = from; i < to; ++i) cross += (o[a + (size_t) i] - mo) * n[(size_t) (j + i)];
        return cross / std::sqrt (so * vn);
    }
};

struct Peak { double lag = 0.0; double corr = -1.0; };

/** The best lag in [j0, j1] (frames), a fraction of a frame exact. */
Peak bestLag (const Corr& c, long j0, long j1)
{
    long best = j0; double bv = -2.0;
    for (long j = j0; j <= j1; ++j) if (const double v = c.at (j); v > bv) { bv = v; best = j; }
    Peak p; p.corr = bv; p.lag = (double) best;
    if (best > j0 && best < j1)
    {
        const double l = c.at (best - 1), r = c.at (best + 1), d = l - 2.0 * bv + r;
        if (d < 0.0) p.lag += juce::jlimit (-0.5, 0.5, 0.5 * (l - r) / d);
    }
    return p;
}

/** The first and last frame by which most of the sound's rises have happened (1 % and 99 %). */
void soundSpan (const std::vector<float>& v, size_t& first, size_t& last)
{
    double total = 0.0;
    for (float x : v) total += x;
    first = 0; last = v.size();
    double run = 0.0;
    for (size_t i = 0; i < v.size(); ++i)
    {
        run += v[i];
        if (run < 0.01 * total) first = i;
        if (run <= 0.99 * total) last = i + 1;
    }
}
} // namespace

AudioMatch matchRecording (const ShowSet& set, const AudioClip& old, const juce::File& newFile)
{
    AudioMatch m;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (newFile));
        if (r == nullptr || r->sampleRate <= 0.0 || r->lengthInSamples <= 0) { m.problem = "can't read " + newFile.getFileName(); return m; }
        m.fileLength = (double) r->lengthInSamples / r->sampleRate;
    }
    {
        std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (set.resolve (old.file)));
        if (r != nullptr && r->sampleRate > 0.0 && r->lengthInSamples > 0)
        {
            // (a looped clip starts where its offset wraps to: REAPER's items can start "past" the end)
            const double len = (double) r->lengthInSamples / r->sampleRate;
            const double from = old.loop ? std::fmod (std::max (0.0, old.offset), len) : old.offset;
            m.oldToEnd = from + old.length * old.rate >= len - 0.05;
        }
    }
    m.rate = old.rate > 0.0 ? old.rate : 1.0;
    std::vector<float> a, b;
    if (! readClip (set, old, kMatchSr, a)) { m.problem = "can't read the old recording"; return m; }
    AudioClip whole;
    whole.file = newFile.getFullPathName();
    whole.length = m.fileLength;
    if (! readClip (set, whole, kMatchSr, b)) { m.problem = "can't read " + newFile.getFileName(); return m; }
    const auto o = smooth (onsets (a)), n = smooth (onsets (b));
    size_t first = 0, last = 0;
    soundSpan (o, first, last);
    const size_t win = (size_t) (8.0 / kFrame);   // 8 s pieces
    if (last < first + win || n.size() < win / 2) { m.problem = "too short to compare"; return m; }

    // pieces of the old recording, spread over its sound, each looked for anywhere in the new file (20 ms steps): the
    // places a piece sounds most alike (a chorus that comes again fits in more than one)
    // t: the piece's middle, frames from the clip's start; at: where its middle is in the new file (a piece of a recording
    // that runs a little faster or slower fits best around its middle)
    struct Piece { size_t start = 0; double t = 0.0; std::vector<Peak> at; };
    std::vector<Piece> pieces;
    const auto oc = coarse (o), nc = coarse (n);
    double mean = 0.0;
    for (size_t i = first; i < last; ++i) mean += o[i];
    mean /= (double) (last - first);
    const int count = (int) juce::jlimit<size_t> (1, 12, (last - first) / win);
    for (int k = 0; k < count; ++k)
    {
        const size_t start = first + (count == 1 ? 0 : (size_t) ((double) (last - first - win) * k / (count - 1)));
        double here = 0.0;
        for (size_t i = start; i < start + win; ++i) here += o[i];
        if (here < 0.2 * mean * (double) win) continue;   // (quiet: nothing to go by)
        Corr c (oc, start / 4, win / 4, nc);
        std::vector<Peak> all;
        for (long j = -(long) (win / 8); j <= (long) nc.size() - (long) (win / 8); ++j) all.push_back ({ (double) j, c.at (j) });
        std::sort (all.begin(), all.end(), [] (const Peak& x, const Peak& y) { return x.corr > y.corr; });
        Piece p; p.start = start; p.t = (double) (start + win / 2);
        for (const auto& pk : all)
        {
            if (p.at.size() >= 12 || pk.corr < 0.15) break;   // (a song's bars that come again fit in many places)
            bool apart = true;
            for (const auto& q : p.at) if (std::abs ((q.lag - (double) (win / 2)) / 4.0 - pk.lag) < 25.0) apart = false;   // half a second
            if (apart) p.at.push_back ({ pk.lag * 4.0 + (double) (win / 2), pk.corr });
        }
        m.detail << "piece at " << juce::String ((double) start * kFrame, 1) << " s:";
        for (const auto& q : p.at) m.detail << " " << juce::String (q.lag * kFrame - (double) (win / 2) * kFrame, 2) << " (" << juce::String (q.corr, 2) << ")";
        m.detail << "\n";
        if (! p.at.empty()) pieces.push_back (std::move (p));
    }
    // (a piece that sounds about as little alike anywhere tells nothing: the new one has nothing there, say a mix
    // without the pad an intro has in the demo)
    pieces.erase (std::remove_if (pieces.begin(), pieces.end(), [] (const Piece& p) { return p.at.front().corr < 0.3; }), pieces.end());
    if (pieces.empty()) { m.problem = "they don't sound alike anywhere"; return m; }

    // first guess: the new one is a mix of the same recording, starting at the same moment of its file (as the old clip
    // plays it): every piece sounds about as alike there as anywhere
    const double tolerance = 0.06 / kFrame;   // 60 ms
    double bestScore = 0.0, bu = 0.0, br = m.rate;
    auto fineAt = [&] (const Piece& p, double expect, long spread)
    {
        Corr c (o, p.start, win, n);
        const long at = (long) std::lround (expect) - (long) (win / 2);
        auto pk = bestLag (c, at - spread, at + spread);
        pk.lag += (double) (win / 2);
        return pk;
    };
    {
        double fileLen = 0.0;
        if (std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (set.resolve (old.file))); r != nullptr && r->sampleRate > 0.0)
            fileLen = (double) r->lengthInSamples / r->sampleRate;
        const double from = old.loop && fileLen > 0.0 ? std::fmod (std::max (0.0, old.offset), fileLen) : old.offset;
        const double u0 = from / kFrame;
        int fits = 0;
        for (const auto& p : pieces)
        {
            const auto pk = fineAt (p, u0 + m.rate * p.t, 4);
            if (pk.corr >= 0.2 && pk.corr >= 0.85 * p.at.front().corr) ++fits;
        }
        if (fits >= juce::jmax (1, (int) std::ceil ((double) pieces.size() * 0.7))) { bu = u0; br = m.rate; bestScore = 1.0e9; }
    }

    // else the line most pieces agree on: new file frame = u0 + rate * (old frame), at most 5 % faster or slower
    auto score = [&] (double u0, double rate)
    {
        double sc = 0.0;
        for (const auto& p : pieces)
        {
            double best = 0.0;
            for (const auto& pk : p.at) if (std::abs (u0 + rate * p.t - pk.lag) <= tolerance) best = std::max (best, pk.corr);
            sc += best;
        }
        return sc;
    };
    for (size_t i = 0; i < pieces.size() && bestScore < 1.0e9; ++i)
        for (const auto& pi : pieces[i].at)
        {
            // as fast as the old clip (one piece is enough for that) ...
            if (const double sc = score (pi.lag - m.rate * pieces[i].t, m.rate); sc > bestScore) { bestScore = sc; bu = pi.lag - m.rate * pieces[i].t; br = m.rate; }
            // ... or as two pieces say
            for (size_t j = i + 1; j < pieces.size(); ++j)
                for (const auto& pj : pieces[j].at)
                {
                    const double rate = (pj.lag - pi.lag) / (pieces[j].t - pieces[i].t);
                    if (rate < 0.95 || rate > 1.05) continue;
                    if (const double sc = score (pi.lag - rate * pieces[i].t, rate); sc > bestScore + 1.0e-9) { bestScore = sc; bu = pi.lag - rate * pieces[i].t; br = rate; }
                }
        }

    // the pieces on that line, each found exactly (5 ms steps, a fraction of one), then the line through them
    std::vector<std::pair<double, double>> on;   // old frame, new frame
    double alike = 0.0;
    for (const auto& p : pieces)
    {
        const auto pk = fineAt (p, bu + br * p.t, 16);
        if (pk.corr < 0.2 || pk.corr < 0.8 * p.at.front().corr) continue;
        on.push_back ({ p.t, pk.lag });
        alike += pk.corr;
    }
    m.detail << "line: " << juce::String (bu * kFrame, 3) << " s + " << juce::String (br, 5) << " x, " << (int) on.size() << " of " << (int) pieces.size() << " pieces on it\n";
    const int needed = juce::jmax (1, (int) std::ceil ((double) pieces.size() * 0.5));
    if ((int) on.size() < needed || (pieces.size() >= 3 && on.size() < 2))
    {
        m.problem = "they don't sound alike enough to tell where";
        m.match = on.empty() ? 0.0 : alike / (double) on.size();
        return m;
    }
    m.match = alike / (double) on.size();
    double rate = m.rate;
    if (on.back().first - on.front().first >= 60.0 / kFrame)
    {
        // far enough apart to tell the speed
        double st = 0.0, su = 0.0, stt = 0.0, stu = 0.0;
        for (const auto& [t, u] : on) { st += t; su += u; stt += t * t; stu += t * u; }
        const double k = (double) on.size();
        rate = (k * stu - st * su) / (k * stt - st * st);
        if (std::abs (rate - m.rate) < 2.0e-4) rate = m.rate;          // as the old one: the same session
        else if (std::abs (rate - 1.0) < 2.0e-4) rate = 1.0;
        m.rateMeasured = true;
    }
    double u0 = 0.0;
    for (const auto& [t, u] : on) u0 += u - rate * t;
    u0 /= (double) on.size();
    m.rate = rate;
    m.offset = u0 * kFrame;   // the new file's second at the clip's start
    m.found = true;
    return m;
}

juce::String replaceClipAudio (ShowSet& set, int track, int clip, const juce::File& newFile, const AudioMatch& m)
{
    if (! juce::isPositiveAndBelow (track, (int) set.tracks.size()) || ! juce::isPositiveAndBelow (clip, (int) set.tracks[(size_t) track].clips.size()))
        return "That clip isn't there any more.";
    if (m.fileLength <= 0.0) return m.problem.isNotEmpty() ? m.problem : juce::String ("Can't read ") + newFile.getFileName() + ".";
    auto& c = set.tracks[(size_t) track].clips[(size_t) clip];
    const double rate = m.found ? juce::jlimit (0.5, 2.0, m.rate) : c.rate;
    double pos = c.position, off = m.found ? m.offset : 0.0;
    if (off < 0.0) { pos += -off / rate; off = 0.0; }   // the new one starts later: the clip starts with its sound
    const double fileEnd = pos + (m.fileLength - off) / rate;
    const double end = m.oldToEnd ? fileEnd : std::min (c.position + c.length, fileEnd);
    if (end <= pos + 0.01) return newFile.getFileName() + " ends before the clip starts.";
    c.file = app::storedPath (set, newFile);
    c.name = newFile.getFileNameWithoutExtension();
    c.rate = rate;
    c.offset = off;
    c.position = pos;
    c.length = end - pos;
    c.loop = false;
    c.fadeIn = std::min (c.fadeIn, c.length);
    c.fadeOut = std::min (c.fadeOut, c.length);
    return {};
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
