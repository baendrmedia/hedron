#include "DrumHits.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace sl
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    /** One RBJ biquad (low or high pass, Q = 0.707). */
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        static Biquad make (bool highPass, double hz, int sampleRate)
        {
            Biquad f;
            const double w = 2.0 * pi * std::min (hz, 0.45 * sampleRate) / sampleRate;
            const double alpha = std::sin (w) / (2.0 * 0.7071);
            const double c = std::cos (w), a0 = 1.0 + alpha;
            if (highPass) { f.b0 = (1.0 + c) / 2.0; f.b1 = -(1.0 + c); f.b2 = (1.0 + c) / 2.0; }
            else          { f.b0 = (1.0 - c) / 2.0; f.b1 = 1.0 - c;    f.b2 = (1.0 - c) / 2.0; }
            f.b0 /= a0; f.b1 /= a0; f.b2 /= a0;
            f.a1 = -2.0 * c / a0;
            f.a2 = (1.0 - alpha) / a0;
            return f;
        }

        double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    constexpr int hop = 128, window = 512;

    /** The band's onset strength per hop: how much its level (dB) rose against a moment before. */
    std::vector<float> bandOnsets (const std::vector<float>& mono, int sr, double lo, double hi)
    {
        // two of each filter: 24 dB per octave
        std::vector<Biquad> chain;
        if (lo > 0.0) { chain.push_back (Biquad::make (true, lo, sr)); chain.push_back (Biquad::make (true, lo, sr)); }
        if (hi > 0.0) { chain.push_back (Biquad::make (false, hi, sr)); chain.push_back (Biquad::make (false, hi, sr)); }
        std::vector<float> sq (mono.size());
        for (size_t i = 0; i < mono.size(); ++i)
        {
            double x = mono[i];
            for (auto& f : chain) x = f.process (x);
            sq[i] = (float) (x * x);
        }
        // level per hop over a window (a running sum)
        const size_t frames = mono.size() > (size_t) window ? (mono.size() - (size_t) window) / hop + 1 : 0;
        std::vector<float> db (frames);
        double sum = 0.0;
        for (size_t i = 0; i < (size_t) window && i < sq.size(); ++i) sum += sq[i];
        for (size_t f = 0; f < frames; ++f)
        {
            if (f > 0)
                for (size_t i = (f - 1) * hop; i < f * hop; ++i) { sum -= sq[i]; sum += sq[i + (size_t) window]; }
            db[f] = (float) (10.0 * std::log10 (std::max (1.0e-10, sum / window)));
        }
        std::vector<float> onset (frames, 0.0f);
        for (size_t f = 2; f < frames; ++f) onset[f] = std::max (0.0f, db[f] - db[f - 2]);
        return onset;
    }

    void normalise (std::vector<float>& v)
    {
        if (v.empty()) return;
        auto sorted = v;
        const size_t k = (size_t) (0.99 * (double) (sorted.size() - 1));
        std::nth_element (sorted.begin(), sorted.begin() + (long) k, sorted.end());
        const float p99 = sorted[k];
        if (p99 > 1.0e-6f) for (auto& x : v) x /= p99;
    }
}

std::vector<DrumHit> findDrumHits (const std::vector<float>& mono, int sr)
{
    std::vector<DrumHit> out;
    if (sr <= 0 || mono.size() < (size_t) window * 4) return out;
    auto kick = bandOnsets (mono, sr, 30.0, 120.0);
    auto snareLow = bandOnsets (mono, sr, 150.0, 400.0);
    auto snareHigh = bandOnsets (mono, sr, 2000.0, 5000.0);
    auto cym = bandOnsets (mono, sr, 6000.0, 0.0);
    normalise (kick);
    normalise (snareLow);
    normalise (snareHigh);
    normalise (cym);
    const size_t n = std::min ({ kick.size(), snareLow.size(), snareHigh.size(), cym.size() });
    std::vector<float> snare (n), env (n);
    for (size_t i = 0; i < n; ++i) snare[i] = snareLow[i] + snareHigh[i];
    normalise (snare);
    for (size_t i = 0; i < n; ++i) env[i] = kick[i] + snare[i] + cym[i];
    normalise (env);

    // peaks: the biggest within ~30 ms, clearly above the ~100 ms around them, at least ~45 ms apart
    const int peakRadius = 5, avgRadius = 17, minGap = 8;
    long last = -1000;
    for (long i = 0; i < (long) n; ++i)
    {
        const float v = env[(size_t) i];
        if (v < 0.15f) continue;
        bool isMax = true;
        for (long j = std::max (0L, i - peakRadius); j <= std::min ((long) n - 1, i + peakRadius) && isMax; ++j)
            if (env[(size_t) j] > v || (env[(size_t) j] == v && j < i)) isMax = false;
        if (! isMax) continue;
        double avg = 0.0;
        int count = 0;
        for (long j = std::max (0L, i - avgRadius); j <= std::min ((long) n - 1, i + avgRadius); ++j) { avg += env[(size_t) j]; ++count; }
        avg /= std::max (1, count);
        if (v < avg + 0.07) continue;
        if (i - last < minGap) continue;
        last = i;
        DrumHit h;
        // the frame's window reaches the attack about at its end: the hit is near the window's end
        h.time = ((double) i * hop + window * 0.85) / sr;
        for (long j = std::max (0L, i - 2); j <= std::min ((long) n - 1, i + 3); ++j)
        {
            h.kick = std::max (h.kick, kick[(size_t) j]);
            h.snare = std::max (h.snare, snare[(size_t) j]);
            h.cymbal = std::max (h.cymbal, cym[(size_t) j]);
        }
        out.push_back (h);
    }
    return out;
}

const char* drumKindName (DrumKind k)
{
    switch (k)
    {
        case DrumKind::Kick:  return "Kicks";
        case DrumKind::Snare: return "Snares";
        case DrumKind::Crash: return "Crashes";
        case DrumKind::Toms:  return "Toms";
        case DrumKind::HiHat: return "Hi-hat and ride";
    }
    return "";
}

std::vector<DrumPick> classifyDrumHits (const std::vector<DrumHit>& hits, float sensitivity)
{
    // the show generator's thresholds (tools/autoshow/cues.py) at 0.5; more sensitive = lower
    const float f = 1.4f - 0.8f * std::clamp (sensitivity, 0.0f, 1.0f);
    std::vector<DrumPick> out;
    for (const auto& h : hits)
    {
        const bool kick = h.kick > 0.6f * f && h.kick >= h.snare;
        const bool snare = h.snare > 0.75f * f && h.snare > 1.2f * h.kick;
        const bool crash = h.cymbal > 0.9f * f && (h.kick > 0.4f * f || h.snare > 0.5f * f);
        if (crash) out.push_back ({ h.time, DrumKind::Crash, h.cymbal });
        if (kick) out.push_back ({ h.time, DrumKind::Kick, h.kick });
        else if (snare) out.push_back ({ h.time, DrumKind::Snare, h.snare });
    }
    return out;
}

std::vector<DrumPick> hitsOfOneDrum (const std::vector<DrumHit>& hits, DrumKind kind, float sensitivity)
{
    const float f = 1.4f - 0.8f * std::clamp (sensitivity, 0.0f, 1.0f);
    std::vector<DrumPick> out;
    for (const auto& h : hits)
    {
        const float v = kind == DrumKind::Kick ? h.kick : kind == DrumKind::Snare ? h.snare : kind == DrumKind::Toms ? std::max (h.kick, h.snare) : h.cymbal;
        if (v > 0.4f * f) out.push_back ({ h.time, kind, v });
    }
    return out;
}

std::vector<int> defaultDrumNotes (DrumKind k)
{
    switch (k)
    {
        case DrumKind::Kick:  return { 35, 36 };
        case DrumKind::Snare: return { 38, 40 };
        case DrumKind::Crash: return { 49, 52, 55, 57 };
        case DrumKind::Toms:  return { 41, 43, 45, 47, 48, 50 };
        case DrumKind::HiHat: return { 42, 44, 46, 51, 53, 59 };
    }
    return {};
}

std::vector<DrumPick> drumsFromMidi (const std::vector<DrumNote>& notes, const std::vector<std::vector<int>>& notesPerKind, float sensitivity)
{
    const int minVelocity = (int) std::lround (100.0f - 90.0f * std::clamp (sensitivity, 0.0f, 1.0f));
    std::vector<DrumPick> out;
    for (const auto& n : notes)
    {
        if (n.velocity < minVelocity) continue;
        for (int k = 0; k < (int) notesPerKind.size() && k < kDrumKinds; ++k)
            if (std::find (notesPerKind[(size_t) k].begin(), notesPerKind[(size_t) k].end(), n.pitch) != notesPerKind[(size_t) k].end())
            {
                out.push_back ({ n.time, (DrumKind) k, (float) n.velocity / 127.0f });
                break;
            }
    }
    std::sort (out.begin(), out.end(), [] (const DrumPick& a, const DrumPick& b) { return a.time < b.time; });
    return out;
}

void keepLoudest (std::vector<DrumPick>& picks, float share)
{
    if (share >= 0.999f) return;
    for (int k = 0; k < kDrumKinds; ++k)
    {
        std::vector<float> s;
        for (const auto& p : picks) if ((int) p.kind == k) s.push_back (p.strength);
        if (s.empty()) continue;
        std::sort (s.begin(), s.end(), std::greater<float>());
        const size_t keep = std::max ((size_t) 1, (size_t) std::lround (share * (float) s.size()));
        const float floor = s[std::min (keep, s.size()) - 1];
        picks.erase (std::remove_if (picks.begin(), picks.end(), [&] (const DrumPick& p) { return (int) p.kind == k && p.strength < floor; }),
                     picks.end());
    }
}

std::vector<int> parseNoteList (const char* text)
{
    std::vector<int> out;
    int value = -1;
    for (const char* c = text; ; ++c)
    {
        if (*c >= '0' && *c <= '9') value = (value < 0 ? 0 : value * 10) + (*c - '0');
        else
        {
            if (value >= 0 && value <= 127) out.push_back (value);
            value = -1;
            if (*c == 0) break;
        }
    }
    return out;
}

} // namespace sl
