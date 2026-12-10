#include "SongSections.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>

namespace sl
{

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr int fftSize = 2048, hop = 512;
    constexpr int kBands = 24, kCoeffs = 13;
    constexpr float kSilentDb = -40.0f;     // bars quieter than this (under the loudest moment) are silence
    constexpr float kFloorDb = -80.0f;
    constexpr float kSameGroup = 0.75f;     // relative similarity at which a section repeats another

    /** In-place radix-2 FFT (n a power of two). */
    void fft (std::vector<std::complex<float>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -2.0 * pi / (double) len;
            const std::complex<float> wl ((float) std::cos (ang), (float) std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<float> w (1.0f, 0.0f);
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const auto u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;
                }
            }
        }
    }

    using Matrix = std::vector<std::vector<float>>;

    /** Column-wise z-scores (each feature over the bars), times a weight. */
    void zscore (Matrix& m, size_t col, size_t cols, float weight)
    {
        const size_t n = m.size();
        if (n == 0) return;
        for (size_t c = col; c < col + cols; ++c)
        {
            double mean = 0.0, sq = 0.0;
            for (const auto& row : m) mean += row[c];
            mean /= (double) n;
            for (const auto& row : m) sq += (row[c] - mean) * (row[c] - mean);
            const double sd = std::sqrt (sq / (double) n) + 1.0e-9;
            for (auto& row : m) row[c] = (float) ((row[c] - mean) / sd * weight);
        }
    }

    struct Section
    {
        FoundSection out;
        bool silent = false;
    };

    float blockMean (const Matrix& s, const FoundSection& a, const FoundSection& b)
    {
        double sum = 0.0;
        int count = 0;
        for (int i = a.startBar; i < a.endBar; ++i)
            for (int j = b.startBar; j < b.endBar; ++j) { sum += s[(size_t) i][(size_t) j]; ++count; }
        return count > 0 ? (float) (sum / count) : 0.0f;
    }

    /** How alike two sections are, against how alike each is to itself (a busy verse is only ever "0.4 similar" to
        itself, so it matches another verse at 0.4 as well as a steady chorus does at 0.87). */
    float relSim (const Matrix& s, const FoundSection& a, const FoundSection& b)
    {
        return blockMean (s, a, b) / std::sqrt (std::max (blockMean (s, a, a), 1.0e-6f) * std::max (blockMean (s, b, b), 1.0e-6f));
    }
}

const char* sectionRoleName (SectionRole r)
{
    switch (r)
    {
        case SectionRole::Intro:  return "Intro";
        case SectionRole::Riff:   return "Riff";
        case SectionRole::Verse:  return "Verse";
        case SectionRole::Chorus: return "Chorus";
        case SectionRole::Bridge: return "Bridge";
        case SectionRole::Break:  return "Break";
        case SectionRole::Build:  return "Build";
        case SectionRole::Peak:   return "Peak";
        case SectionRole::Outro:  return "Outro";
        case SectionRole::Silence: break;
    }
    return "";
}

juce::String FoundSection::marker() const
{
    if (silent()) return {};
    return juce::String (sectionRoleName (role)) + " " + juce::String (juce::jlimit (1, 5, energy));
}

juce::StringArray SectionAnalysis::names() const
{
    juce::StringArray out;
    for (const auto& [bar, words] : starterMarkers (*this))
    {
        juce::ignoreUnused (bar);
        out.add (words.upToFirstOccurrenceOf (" ", false, false));
    }
    return out;
}

SectionAnalysis findSongSections (const SectionAudio& in, const std::function<bool()>& stop)
{
    SectionAnalysis a;
    const int sr = in.sampleRate;
    const int nBars = (int) in.bars.size() - 1;
    if (sr <= 0 || nBars < 2 || in.mix.size() < (size_t) fftSize) return a;
    auto cancelled = [&] { if (stop && stop()) { a.cancelled = true; return true; } return false; };

    //==========================================================================
    // frames: loudness, a spectral envelope (log band energies, then a DCT: a rough MFCC) and chroma
    const size_t nFrames = in.mix.size() / hop + 1;
    std::vector<float> window (fftSize);
    for (int i = 0; i < fftSize; ++i) window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / fftSize));
    // the bands: log-spaced 60 Hz - 10 kHz
    std::vector<int> bandEdges (kBands + 1);
    for (int b = 0; b <= kBands; ++b)
    {
        const double hz = 60.0 * std::pow (10000.0 / 60.0, (double) b / kBands);
        bandEdges[(size_t) b] = juce::jlimit (1, fftSize / 2, (int) std::round (hz * fftSize / sr));
    }
    // chroma: each bin from 65 Hz to 2.1 kHz to its pitch class
    std::vector<int> pitchClass (fftSize / 2 + 1, -1);
    for (int k = 1; k <= fftSize / 2; ++k)
    {
        const double hz = (double) k * sr / fftSize;
        if (hz < 65.0 || hz > 2100.0) continue;
        const int midi = (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0));
        pitchClass[(size_t) k] = ((midi % 12) + 12) % 12;
    }
    std::vector<float> rms (nFrames);
    Matrix frameMfcc (nFrames, std::vector<float> (kCoeffs)), frameChroma (nFrames, std::vector<float> (12));
    std::vector<std::complex<float>> buf (fftSize);
    std::vector<float> power (fftSize / 2 + 1), bandLog (kBands);
    for (size_t f = 0; f < nFrames; ++f)
    {
        if ((f & 1023) == 0 && cancelled()) return a;
        const long centre = (long) f * hop;
        double sq = 0.0;
        for (int i = 0; i < fftSize; ++i)
        {
            const long s = centre - fftSize / 2 + i;
            const float x = s >= 0 && s < (long) in.mix.size() ? in.mix[(size_t) s] : 0.0f;
            sq += (double) x * x;
            buf[(size_t) i] = { x * window[(size_t) i], 0.0f };
        }
        rms[f] = (float) std::sqrt (sq / fftSize);
        fft (buf);
        for (int k = 0; k <= fftSize / 2; ++k) power[(size_t) k] = std::norm (buf[(size_t) k]);
        for (int b = 0; b < kBands; ++b)
        {
            double e = 0.0;
            for (int k = bandEdges[(size_t) b]; k < std::max (bandEdges[(size_t) b] + 1, bandEdges[(size_t) b + 1]); ++k) e += power[(size_t) k];
            bandLog[(size_t) b] = (float) std::log10 (e + 1.0e-10);
        }
        for (int c = 0; c < kCoeffs; ++c)
        {
            double v = 0.0;
            for (int b = 0; b < kBands; ++b) v += bandLog[(size_t) b] * std::cos (pi * c * (b + 0.5) / kBands);
            frameMfcc[f][(size_t) c] = (float) v;
        }
        auto& ch = frameChroma[f];
        for (int k = 1; k <= fftSize / 2; ++k) if (pitchClass[(size_t) k] >= 0) ch[(size_t) pitchClass[(size_t) k]] += power[(size_t) k];
        const float peak = *std::max_element (ch.begin(), ch.end());
        if (peak > 1.0e-12f) for (auto& v : ch) v /= peak;
    }
    const float maxRms = *std::max_element (rms.begin(), rms.end());
    if (maxRms < 1.0e-4f) return a;   // nothing above -80 dBFS: no song in it

    //==========================================================================
    // per bar
    auto frameOf = [&] (double seconds) { return (long) std::ceil (seconds * sr / hop); };   // the first frame at or after
    a.barDb.assign ((size_t) nBars, kFloorDb);
    Matrix feats ((size_t) nBars, std::vector<float> (kCoeffs + 12 + 3, 0.0f));
    for (int b = 0; b < nBars; ++b)
    {
        const long f0 = std::max (0L, frameOf (in.bars[(size_t) b])), f1 = std::min ((long) nFrames, frameOf (in.bars[(size_t) b + 1]));
        if (f1 <= f0) continue;
        double db = 0.0;
        std::vector<double> m (kCoeffs, 0.0), c (12, 0.0);
        for (long f = f0; f < f1; ++f)
        {
            db += std::max (kFloorDb, 20.0f * std::log10 (std::max (1.0e-9f, rms[(size_t) f]) / maxRms));
            for (int k = 0; k < kCoeffs; ++k) m[(size_t) k] += frameMfcc[(size_t) f][(size_t) k];
            for (int k = 0; k < 12; ++k) c[(size_t) k] += frameChroma[(size_t) f][(size_t) k];
        }
        const double n = (double) (f1 - f0);
        a.barDb[(size_t) b] = (float) (db / n);
        for (int k = 0; k < kCoeffs; ++k) feats[(size_t) b][(size_t) k] = (float) (m[(size_t) k] / n);
        for (int k = 0; k < 12; ++k) feats[(size_t) b][(size_t) (kCoeffs + k)] = (float) (c[(size_t) k] / n);
    }
    if (cancelled()) return a;

    // the drums: from the stem if there is one, else from the mix. Hits per beat (kick and snare, at most one each
    // per sixteenth), and how loud the drums are
    a.fromDrumStem = in.drums.size() >= (size_t) fftSize;
    const auto& drumSource = a.fromDrumStem ? in.drums : in.mix;
    a.drumHits = findDrumHits (drumSource, sr);
    if (cancelled()) return a;
    const int bpb = std::max (1, in.beatsPerBar);
    a.barDensity.assign ((size_t) nBars, 0.0f);
    std::vector<float> drumDb ((size_t) nBars, kFloorDb);
    {
        size_t h = 0;
        for (int b = 0; b < nBars; ++b)
        {
            const double t0 = in.bars[(size_t) b], t1 = in.bars[(size_t) b + 1], slot = (t1 - t0) / (bpb * 4);
            std::vector<uint8_t> kick ((size_t) bpb * 4, 0), snare ((size_t) bpb * 4, 0);
            while (h < a.drumHits.size() && a.drumHits[h].time < t0) ++h;
            for (size_t j = h; j < a.drumHits.size() && a.drumHits[j].time < t1; ++j)
            {
                const auto s = (size_t) juce::jlimit (0, bpb * 4 - 1, (int) ((a.drumHits[j].time - t0) / slot));
                if (a.drumHits[j].kick > 0.35f) kick[s] = 1;
                if (a.drumHits[j].snare > 0.35f) snare[s] = 1;
            }
            a.barDensity[(size_t) b] = (float) (std::accumulate (kick.begin(), kick.end(), 0) + std::accumulate (snare.begin(), snare.end(), 0)) / bpb;
        }
        float loudest = 1.0e-9f;
        std::vector<float> barRms ((size_t) nBars, 0.0f);
        for (int b = 0; b < nBars; ++b)
        {
            const auto s0 = (size_t) std::max (0.0, in.bars[(size_t) b] * sr), s1 = std::min (drumSource.size(), (size_t) std::max (0.0, in.bars[(size_t) b + 1] * sr));
            double sq = 0.0;
            for (size_t s = s0; s < s1; ++s) sq += (double) drumSource[s] * drumSource[s];
            barRms[(size_t) b] = s1 > s0 ? (float) std::sqrt (sq / (double) (s1 - s0)) : 0.0f;
            loudest = std::max (loudest, barRms[(size_t) b]);
        }
        for (int b = 0; b < nBars; ++b) drumDb[(size_t) b] = std::max (kFloorDb, 20.0f * std::log10 (std::max (1.0e-9f, barRms[(size_t) b]) / loudest));
    }
    for (int b = 0; b < nBars; ++b)
    {
        auto& row = feats[(size_t) b];
        row[kCoeffs + 12] = a.barDb[(size_t) b];
        row[kCoeffs + 13] = a.barDensity[(size_t) b];
        row[kCoeffs + 14] = drumDb[(size_t) b];
    }

    //==========================================================================
    // self-similarity and novelty: a checkerboard kernel (8 bars each way, tapered) along the diagonal
    zscore (feats, 0, kCoeffs, 1.0f);
    zscore (feats, kCoeffs, 12, 0.7f);
    zscore (feats, kCoeffs + 12, 1, 2.0f);
    zscore (feats, kCoeffs + 13, 1, 2.0f);
    zscore (feats, kCoeffs + 14, 1, 1.5f);
    for (auto& row : feats)
    {
        double n = 0.0;
        for (float v : row) n += (double) v * v;
        n = std::sqrt (n) + 1.0e-9;
        for (auto& v : row) v = (float) (v / n);
    }
    Matrix sim ((size_t) nBars, std::vector<float> ((size_t) nBars));
    for (int i = 0; i < nBars; ++i)
        for (int j = i; j < nBars; ++j)
        {
            double d = 0.0;
            for (size_t k = 0; k < feats[(size_t) i].size(); ++k) d += (double) feats[(size_t) i][k] * feats[(size_t) j][k];
            sim[(size_t) i][(size_t) j] = sim[(size_t) j][(size_t) i] = (float) d;
        }
    const int k = 8;
    std::vector<float> hann (2 * k);
    for (int i = 0; i < 2 * k; ++i) hann[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / (2 * k - 1)));
    a.novelty.assign ((size_t) nBars, 0.0f);
    float novMax = 0.0f;
    for (int i = 0; i < nBars; ++i)
    {
        double v = 0.0;
        for (int p = 0; p < 2 * k; ++p)
            for (int q = 0; q < 2 * k; ++q)
            {
                const int r = juce::jlimit (0, nBars - 1, i - k + p), c = juce::jlimit (0, nBars - 1, i - k + q);
                const float sign = (p < k) == (q < k) ? 1.0f : -1.0f;
                v += sign * hann[(size_t) p] * hann[(size_t) q] * sim[(size_t) r][(size_t) c];
            }
        a.novelty[(size_t) i] = std::max (0.0f, (float) v);
        novMax = std::max (novMax, a.novelty[(size_t) i]);
    }
    for (auto& v : a.novelty) v /= novMax + 1.0e-9f;

    //==========================================================================
    // section starts: phrase-grid bars (every 4 bars from the first sound) where the novelty peaks, plus where the
    // sound starts and stops
    int first = -1, last = -1;
    for (int b = 0; b < nBars; ++b) if (a.barDb[(size_t) b] > kSilentDb) { if (first < 0) first = b; last = b; }
    a.firstSoundBar = first;
    a.lastSoundBar = last;
    if (first < 0) return a;
    std::vector<int> starts { 0 };
    if (first > 0) starts.push_back (first);
    if (last + 1 < nBars) starts.push_back (last + 1);
    {
        std::vector<std::pair<float, int>> grid;
        for (int g = first + 4; g <= last; g += 4)
        {
            float s = 0.0f;
            for (int i = std::max (g - 1, 0); i <= std::min (g + 1, nBars - 1); ++i) s = std::max (s, a.novelty[(size_t) i]);
            grid.push_back ({ s, g });
        }
        std::stable_sort (grid.begin(), grid.end(), [] (const auto& x, const auto& y) { return x.first > y.first; });
        for (const auto& [score, g] : grid)
        {
            if (score < 0.3f) break;
            if (std::all_of (starts.begin(), starts.end(), [&, g = g] (int s) { return s < first || std::abs (g - s) >= 4; })) starts.push_back (g);
        }
    }
    // the drums stopping near the end start the outro, even off the grid
    {
        int stopAt = -1;
        for (int b = last; b >= first; --b) if (a.barDensity[(size_t) b] >= 1.5f) { stopAt = b + 1; break; }
        if (stopAt > first && stopAt <= last)
        {
            starts.erase (std::remove_if (starts.begin(), starts.end(), [&] (int s) { return (stopAt - 3 < s && s < stopAt) || (stopAt < s && s <= last); }), starts.end());
            starts.push_back (stopAt);
        }
    }
    std::sort (starts.begin(), starts.end());
    starts.erase (std::unique (starts.begin(), starts.end()), starts.end());
    // a section longer than 16 bars (a loud, compressed mix changes less than the quiet start did, so its changes can
    // stay under the threshold): split where its own novelty peaks, on its four-bar phrases
    for (bool split = true; split;)
    {
        split = false;
        for (size_t i = 0; i < starts.size(); ++i)
        {
            const int s0 = starts[i], s1 = i + 1 < starts.size() ? starts[i + 1] : last + 1;
            if (s1 - s0 <= 16 || s0 < first || s0 > last) continue;
            int best = -1;
            float bestScore = -1.0f;
            for (int g = s0 + 4; g <= s1 - 4; g += 4)
            {
                float v = 0.0f;
                for (int b = std::max (g - 1, 0); b <= std::min (g + 1, nBars - 1); ++b) v = std::max (v, a.novelty[(size_t) b]);
                if (v > bestScore) { bestScore = v; best = g; }
            }
            if (best < 0) continue;
            starts.insert (starts.begin() + (long) i + 1, best);
            split = true;
            break;
        }
    }

    //==========================================================================
    // describe them, and group the ones that sound alike
    std::vector<FoundSection> secs;
    for (size_t i = 0; i < starts.size(); ++i)
    {
        FoundSection s;
        s.startBar = starts[i];
        s.endBar = i + 1 < starts.size() ? starts[i + 1] : nBars;
        const int n = s.endBar - s.startBar, half = std::max (1, n / 2);
        auto meanDb = [&] (int from, int to) { double v = 0.0; for (int b = from; b < to; ++b) v += a.barDb[(size_t) b]; return (float) (v / std::max (1, to - from)); };
        s.db = meanDb (s.startBar, s.endBar);
        s.dbFirst = meanDb (s.startBar, s.startBar + half);
        s.dbLast = meanDb (s.startBar + n / 2, s.endBar);
        double d = 0.0;
        for (int b = s.startBar; b < s.endBar; ++b) d += a.barDensity[(size_t) b];
        s.density = (float) (d / std::max (1, n));
        bool silent = true;
        for (int b = s.startBar; b < s.endBar; ++b) silent = silent && a.barDb[(size_t) b] < kSilentDb;
        s.role = silent ? SectionRole::Silence : SectionRole::Bridge;   // (named below)
        secs.push_back (s);
    }
    std::vector<std::vector<int>> groups;
    for (int i = 0; i < (int) secs.size(); ++i)
    {
        auto& s = secs[(size_t) i];
        if (s.silent()) continue;
        int best = -1;
        float bestSim = 0.0f;
        for (int g = 0; g < (int) groups.size(); ++g)
        {
            double sum = 0.0;
            for (int j : groups[(size_t) g]) sum += relSim (sim, s, secs[(size_t) j]);
            const auto m = (float) (sum / (double) groups[(size_t) g].size());
            const bool sameSize = std::abs (secs[(size_t) groups[(size_t) g].front()].db - s.db) < 3.0f;
            if (m > bestSim && sameSize) { best = g; bestSim = m; }
        }
        if (best >= 0 && bestSim > kSameGroup) { groups[(size_t) best].push_back (i); s.group = best; }
        else { groups.push_back ({ i }); s.group = (int) groups.size() - 1; }
        s.similarity = bestSim;
    }

    //==========================================================================
    // names: the chorus is the loudest group that comes back, the verse the other one that comes back the most (in
    // bars). A section that sounds like them is one too; one that sounds like a quiet intro is a break.
    float top = kFloorDb;
    int firstSound = -1, lastSound = -1;
    std::vector<float> densities;
    for (int i = 0; i < (int) secs.size(); ++i)
        if (! secs[(size_t) i].silent())
        {
            top = std::max (top, secs[(size_t) i].db);
            if (firstSound < 0) firstSound = i;
            lastSound = i;
            densities.push_back (secs[(size_t) i].density);
        }
    if (firstSound < 0) return a;
    std::sort (densities.begin(), densities.end());
    const float medianDensity = densities[densities.size() / 2];
    auto groupMean = [&] (const std::vector<int>& g, bool db) { double v = 0.0; for (int i : g) v += db ? secs[(size_t) i].db : secs[(size_t) i].density; return (float) (v / (double) g.size()); };
    auto groupBars = [&] (const std::vector<int>& g) { int n = 0; for (int i : g) n += secs[(size_t) i].endBar - secs[(size_t) i].startBar; return n; };
    int chorusGroup = -1, verseGroup = -1;
    for (int g = 0; g < (int) groups.size(); ++g)
        if (groups[(size_t) g].size() >= 2 && (chorusGroup < 0 || groupMean (groups[(size_t) g], true) > groupMean (groups[(size_t) chorusGroup], true))) chorusGroup = g;
    for (int g = 0; g < (int) groups.size(); ++g)
    {
        if (g == chorusGroup || groups[(size_t) g].size() < 2) continue;
        // (not the quiet intro's group: that's the intro coming back, a break)
        if (secs[(size_t) firstSound].group == g && secs[(size_t) firstSound].db - top < -4.0f) continue;
        if (verseGroup < 0 || groupBars (groups[(size_t) g]) > groupBars (groups[(size_t) verseGroup])
            || (groupBars (groups[(size_t) g]) == groupBars (groups[(size_t) verseGroup]) && groupMean (groups[(size_t) g], true) > groupMean (groups[(size_t) verseGroup], true)))
            verseGroup = g;
    }
    const float chorusDb = chorusGroup >= 0 ? groupMean (groups[(size_t) chorusGroup], true) : top;
    const float chorusDensity = chorusGroup >= 0 ? groupMean (groups[(size_t) chorusGroup], false) : medianDensity;
    auto simTo = [&] (const FoundSection& s, int g)
    {
        if (g < 0) return 0.0f;
        double v = 0.0;
        for (int j : groups[(size_t) g]) v += relSim (sim, s, secs[(size_t) j]);
        return (float) (v / (double) groups[(size_t) g].size());
    };
    const bool quietIntro = secs[(size_t) firstSound].db - top < -4.0f;
    const int introGroup = quietIntro ? secs[(size_t) firstSound].group : -1;
    int firstChorus = (int) secs.size();
    for (int i = 0; i < (int) secs.size(); ++i) if (secs[(size_t) i].group == chorusGroup && chorusGroup >= 0) { firstChorus = i; break; }
    // flat out: the drums busier than the song usually is, and as loud as it gets (from the mix, guitars count as hits
    // too: hence against the song's own middle, not a fixed number)
    auto flatOut = [&] (const FoundSection& s)
    {
        return s.db - top > -1.5f && s.density >= std::max (4.6f, medianDensity * 1.15f) && s.density >= chorusDensity + 0.5f;
    };
    std::vector<float> loudness;
    for (const auto& s : secs) if (! s.silent()) loudness.push_back (s.db + s.density);
    std::sort (loudness.begin(), loudness.end());
    const float middle = loudness[loudness.size() / 2];
    for (int i = 0; i < (int) secs.size(); ++i)
    {
        auto& s = secs[(size_t) i];
        if (s.silent()) continue;
        const float rel = s.db - top;
        const bool hasNext = i + 1 < (int) secs.size();
        if (i == firstSound && rel < -4.0f) s.role = SectionRole::Intro;
        else if (i == lastSound && i > 0 && (s.density < 1.5f || rel < -6.0f)) s.role = SectionRole::Outro;
        else if (s.group == chorusGroup && chorusGroup >= 0) s.role = SectionRole::Chorus;
        else if (s.group == verseGroup && verseGroup >= 0) s.role = SectionRole::Verse;
        else if (s.group == introGroup && introGroup >= 0) s.role = SectionRole::Break;
        else if (rel < -6.0f) s.role = SectionRole::Break;
        else if (s.dbLast - s.dbFirst > 4.0f && hasNext && secs[(size_t) i + 1].db > s.db + 3.0f) s.role = SectionRole::Build;
        else if (flatOut (s)) s.role = SectionRole::Peak;
        else if (simTo (s, chorusGroup) >= 0.6f && std::abs (s.db - chorusDb) < 2.0f) s.role = SectionRole::Chorus;
        else if (simTo (s, verseGroup) >= 0.6f) s.role = SectionRole::Verse;
        else if (chorusGroup < 0) s.role = s.db + s.density >= middle ? SectionRole::Chorus : SectionRole::Verse;   // nothing comes back
        else if (i < firstChorus) s.role = SectionRole::Riff;
        else s.role = SectionRole::Bridge;
    }

    //==========================================================================
    // energy 1-5 for the looks, from how loud the section is against the song's loudest and how busy its drums are;
    // the same for every chorus, every verse (so they're one part each). Quiet by default: the chorus gets 4; 5 only
    // for the one section that's flat out (the song's peak, maybe its one strobe).
    auto energyOf = [&] (float db, float density, SectionRole role)
    {
        const float rel = db - top;
        int e = rel <= -10.0f ? 1 : rel <= -5.0f ? 2 : rel <= -2.0f ? 3 : 4;
        if (density < 1.0f) e = std::min (e, 3);
        switch (role)
        {
            case SectionRole::Break:  e = std::min (e, 2); break;
            case SectionRole::Build:  e = 3; break;
            case SectionRole::Intro:
            case SectionRole::Outro:  e = std::min (e, 3); break;
            case SectionRole::Chorus: e = juce::jlimit (3, 4, e); break;
            case SectionRole::Verse:
            case SectionRole::Riff:
            case SectionRole::Bridge:
            case SectionRole::Peak:   e = std::min (e, 4); break;
            case SectionRole::Silence: break;
        }
        return juce::jlimit (1, 5, e);
    };
    for (auto role : { SectionRole::Intro, SectionRole::Riff, SectionRole::Verse, SectionRole::Chorus, SectionRole::Bridge,
                       SectionRole::Break, SectionRole::Build, SectionRole::Peak, SectionRole::Outro })
    {
        const bool shared = role == SectionRole::Chorus || role == SectionRole::Verse || role == SectionRole::Break;
        double db = 0.0, dens = 0.0;
        int n = 0;
        for (const auto& s : secs) if (s.role == role) { db += s.db; dens += s.density; ++n; }
        for (auto& s : secs)
            if (s.role == role) s.energy = shared ? energyOf ((float) (db / n), (float) (dens / n), role) : energyOf (s.db, s.density, role);
    }
    // the verse is calmer than the chorus
    int chorusEnergy = 0;
    for (const auto& s : secs) if (s.role == SectionRole::Chorus) chorusEnergy = std::max (chorusEnergy, s.energy);
    if (chorusEnergy > 0)
        for (auto& s : secs) if (s.role == SectionRole::Verse) s.energy = std::max (1, std::min (s.energy, chorusEnergy - 1));
    // the song's peak: the one section most flat out gets 5
    {
        int peak = -1;
        for (int i = 0; i < (int) secs.size(); ++i)
            if (secs[(size_t) i].role == SectionRole::Peak && flatOut (secs[(size_t) i])
                && (peak < 0 || secs[(size_t) i].density + secs[(size_t) i].db > secs[(size_t) peak].density + secs[(size_t) peak].db)) peak = i;
        if (peak >= 0) secs[(size_t) peak].energy = 5;
    }

    // a quiet section that swells into the next one is a build in its second half: split it there
    std::vector<FoundSection> out;
    for (int i = 0; i < (int) secs.size(); ++i)
    {
        const auto& s = secs[(size_t) i];
        const int n = s.endBar - s.startBar;
        if (s.role == SectionRole::Break && n >= 8 && s.dbLast - s.dbFirst > 4.0f && i + 1 < (int) secs.size() && secs[(size_t) i + 1].db > s.db + 3.0f)
        {
            int half = s.startBar + (n / 2 / 4) * 4;
            if (half == s.startBar) half = s.startBar + n / 2;
            auto x = s, y = s;
            x.endBar = half;
            y.startBar = half;
            y.role = SectionRole::Build;
            y.group = -1;
            y.energy = 3;
            out.push_back (x);
            out.push_back (y);
        }
        else out.push_back (s);
    }
    a.sections = std::move (out);
    return a;
}

std::vector<std::pair<int, juce::String>> starterMarkers (const SectionAnalysis& a)
{
    std::vector<std::pair<int, juce::String>> out;
    for (const auto& s : a.sections)
    {
        if (s.silent())
        {
            // the sound has stopped before the song's end: lights out there (not the outro's look on and on)
            if (a.lastSoundBar >= 0 && s.startBar > a.lastSoundBar && ! out.empty()) out.push_back ({ s.startBar, "End dark" });
            continue;
        }
        const auto words = s.marker();
        if (! out.empty() && out.back().second == words) continue;   // the same part goes on
        out.push_back ({ s.startBar, words });
    }
    return out;
}

std::vector<DrumPick> starterDrumPicks (const SectionAnalysis& a, const SectionAudio& in)
{
    std::vector<DrumPick> out;
    const int nBars = (int) in.bars.size() - 1;
    if (nBars < 1 || a.sections.empty()) return out;
    const int bpb = std::max (1, in.beatsPerBar);
    std::vector<int> sectionOf ((size_t) nBars, -1);
    for (int i = 0; i < (int) a.sections.size(); ++i)
        for (int b = a.sections[(size_t) i].startBar; b < a.sections[(size_t) i].endBar && b < nBars; ++b) sectionOf[(size_t) b] = i;
    double lastBig = -1.0e9;
    int bar = 0;
    for (const auto& h : a.drumHits)
    {
        while (bar < nBars && h.time >= in.bars[(size_t) bar + 1]) ++bar;
        if (bar >= nBars) break;
        if (h.time < in.bars[(size_t) bar]) continue;
        const int si = sectionOf[(size_t) bar];
        if (si < 0) continue;
        const auto& s = a.sections[(size_t) si];
        if (s.silent()) continue;
        const double beatLen = (in.bars[(size_t) bar + 1] - in.bars[(size_t) bar]) / bpb;
        const double pos = (h.time - in.bars[(size_t) bar]) / beatLen;   // beats into the bar
        const bool onBeat = std::abs (pos - std::round (pos)) < 0.12, on8th = std::abs (pos * 2.0 - std::round (pos * 2.0)) < 0.2;
        const int beat = (int) std::lround (pos) % bpb;
        // every hit has some snare-band energy: the stronger band says what it was
        const bool kick = h.kick > 0.6f && h.kick >= h.snare;
        const bool snare = h.snare > 0.75f && h.snare > 1.2f * h.kick;
        const bool crash = h.cymbal > 0.9f;
        // a crash on a bar's one, with the kick (or the snare) under it; snares land on 2 and 4, and their wires
        // ring in the cymbal band too, so a crash elsewhere is taken for one
        const bool big = crash && (h.kick > 0.6f || h.snare > 0.75f) && onBeat && beat == 0;
        const bool phraseStart = (bar - s.startBar) % 4 == 0 && onBeat && beat == 0;
        if (big && (s.energy >= 3 || phraseStart) && h.time - lastBig > beatLen * 0.9)
        {
            out.push_back ({ h.time, DrumKind::Crash, h.cymbal });
            lastBig = h.time;
            continue;
        }
        juce::ignoreUnused (kick);
        if (! snare) continue;
        if (s.energy >= 4 && on8th) out.push_back ({ h.time, DrumKind::Snare, h.snare });
        else if (s.energy == 3 && onBeat && beat % 2 == 1) out.push_back ({ h.time, DrumKind::Snare, h.snare });
    }
    return out;
}

} // namespace sl
