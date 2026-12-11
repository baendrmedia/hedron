#include "AppSet.h"

#include <cmath>
#include <limits>

namespace sl
{

//==============================================================================
TempoMap::TempoMap() { set ({ TempoPoint { 0.0, 120.0, 4, 4, false } }); }
TempoMap::TempoMap (std::vector<TempoPoint> p) { set (std::move (p)); }

void TempoMap::set (std::vector<TempoPoint> p)
{
    std::stable_sort (p.begin(), p.end(), [] (const TempoPoint& a, const TempoPoint& b) { return a.time < b.time; });
    if (p.empty()) p.push_back ({ 0.0, 120.0, 4, 4, false });
    p.front().time = 0.0;
    if (p.front().num <= 0) p.front().num = 4;
    if (p.front().den <= 0) p.front().den = 4;
    for (auto& x : p) x.bpm = juce::jlimit (1.0, 999.0, x.bpm);
    pts = std::move (p);
    build();
}

double TempoMap::segmentLength (size_t i) const
{
    return i + 1 < segs.size() ? segs[i + 1].time - segs[i].time : std::numeric_limits<double>::infinity();
}

void TempoMap::build()
{
    segs.clear();
    sigStart.clear();
    takesOver.clear();
    double from = 0.0;
    double qn = 0.0;
    int num = 4, den = 4;
    // bars: counted from 1 at time 0; a time signature change starts a new bar (at the next whole bar if it falls
    // inside one, as REAPER does)
    double barStartQN = 0.0, barQN = 4.0;
    int bar = 1;
    for (size_t i = 0; i < pts.size(); ++i)
    {
        const auto& p = pts[i];
        if (i > 0)
        {
            const auto& s = segs.back();
            const double dt = p.time - s.time;
            const double T = dt;
            qn = s.qn + (s.bpm == s.bpmEnd ? dt * s.bpm / 60.0 : (s.bpm * dt + (s.bpmEnd - s.bpm) * dt * dt / (2.0 * T)) / 60.0);
        }
        bool stretch = i == 0;
        if (p.barPhase >= 0.0)
        {
            // the bars start anew: a bar line barPhase after this point, counted from the bar that's running here
            const double oldBarQN = barQN;
            if (p.num > 0 && p.den > 0) { num = p.num; den = p.den; barQN = num * 4.0 / den; }
            double start = qn + p.barPhase;
            while (start > qn + 1.0e-9) start -= barQN;
            bar += (int) std::max (0.0, std::ceil ((start - barStartQN) / oldBarQN - 1.0e-6));
            barStartQN = start;
            from = qn;   // the lines before the point stay the ones of what was played before
            stretch = true;
        }
        else if (p.num > 0 && p.den > 0 && (p.num != num || p.den != den || i == 0))
        {
            stretch = true;
            // the bar this change falls in: whole bars from the last signature's first bar
            const double barsSoFar = std::ceil ((qn - barStartQN) / barQN - 1.0e-6);
            if (i > 0)
            {
                bar += (int) barsSoFar;
                barStartQN += barsSoFar * barQN;
            }
            num = p.num;
            den = p.den;
            barQN = num * 4.0 / den;
            from = barStartQN;
        }
        const double bpmEnd = p.linear && i + 1 < pts.size() ? pts[i + 1].bpm : p.bpm;
        segs.push_back ({ p.time, qn, p.bpm, bpmEnd, num, den, barQN, bar, stretch });
        sigStart.push_back (barStartQN);
        takesOver.push_back (from);
    }
}

const TempoMap::Segment& TempoMap::segmentAtTime (double t) const
{
    size_t i = 0;
    while (i + 1 < segs.size() && segs[i + 1].time <= t) ++i;
    return segs[i];
}

const TempoMap::Segment& TempoMap::segmentAtQN (double q) const
{
    size_t i = 0;
    while (i + 1 < segs.size() && segs[i + 1].qn <= q) ++i;
    return segs[i];
}

double TempoMap::timeToQN (double t) const
{
    const auto& s = segmentAtTime (t);
    const size_t i = (size_t) (&s - segs.data());
    const double dt = t - s.time;
    if (s.bpm == s.bpmEnd || dt <= 0.0) return s.qn + dt * s.bpm / 60.0;
    const double T = segmentLength (i);
    if (dt > T) return s.qn + (s.bpm * T + (s.bpmEnd - s.bpm) * T / 2.0) / 60.0 + (dt - T) * s.bpmEnd / 60.0;
    return s.qn + (s.bpm * dt + (s.bpmEnd - s.bpm) * dt * dt / (2.0 * T)) / 60.0;
}

double TempoMap::qnToTime (double q) const
{
    const auto& s = segmentAtQN (q);
    const size_t i = (size_t) (&s - segs.data());
    const double dq = q - s.qn;
    if (s.bpm == s.bpmEnd || dq <= 0.0) return s.time + dq * 60.0 / s.bpm;
    const double T = segmentLength (i);
    const double a = (s.bpmEnd - s.bpm) / (2.0 * T);   // qn*60 = b dt + a dt^2
    const double disc = s.bpm * s.bpm + 4.0 * a * 60.0 * dq;
    if (disc < 0.0) return s.time + dq * 60.0 / s.bpm;
    return s.time + (-s.bpm + std::sqrt (disc)) / (2.0 * a);
}

double TempoMap::bpmAt (double t) const
{
    const auto& s = segmentAtTime (t);
    if (s.bpm == s.bpmEnd) return s.bpm;
    const size_t i = (size_t) (&s - segs.data());
    const double T = segmentLength (i);
    return s.bpm + (s.bpmEnd - s.bpm) * juce::jlimit (0.0, 1.0, (t - s.time) / T);
}

void TempoMap::timeSigAt (double t, int& num, int& den) const
{
    const auto& s = segmentAtTime (t);
    num = s.num;
    den = s.den;
}

std::vector<GridLine> TempoMap::grid (double t0, double t1) const
{
    std::vector<GridLine> out;
    if (t1 < t0) return out;
    const double q0 = timeToQN (std::max (0.0, t0)), q1 = timeToQN (std::max (0.0, t1));
    // walk the stretches of bars (segments where the bars start anew: a new signature, a moved song's start)
    for (size_t i = 0; i < segs.size(); ++i)
    {
        if (i > 0 && ! segs[i].stretch) continue;
        size_t j = i + 1;
        while (j < segs.size() && ! segs[j].stretch) ++j;
        const double startQN = sigStart[i], firstQN = takesOver[i];
        const double endQN = j < segs.size() ? takesOver[j] : std::numeric_limits<double>::infinity();
        const double barQN = segs[i].barQN;
        const int num = segs[i].num;
        if (endQN <= q0 || startQN > q1) continue;
        long k = (long) std::floor (std::max (0.0, q0 - startQN) / barQN);
        for (;; ++k)
        {
            const double barAt = startQN + (double) k * barQN;
            if (barAt >= endQN - 1.0e-9 || barAt > q1 + 1.0e-9) break;
            for (int b = 0; b < num; ++b)
            {
                const double q = barAt + b * barQN / num;
                if (q < q0 - 1.0e-9 || q > q1 + 1.0e-9 || q >= endQN - 1.0e-9 || q < firstQN - 1.0e-9) continue;
                out.push_back ({ qnToTime (q), segs[i].bar + (int) k, b, barQN / num, q });
            }
        }
    }
    std::sort (out.begin(), out.end(), [] (const GridLine& a, const GridLine& b) { return a.time < b.time; });
    return out;
}

//==============================================================================
const char* roleName (Role r)
{
    switch (r)
    {
        case Role::Song:    return "Backing track";
        case Role::Samples: return "Samples";
        case Role::Click:   return "Click";
        case Role::Cues:    return "Cues";
        case Role::Other:   return "Other";
        case Role::Original: return "Original song";
    }
    return "";
}

const char* roleKey (Role r)
{
    switch (r)
    {
        case Role::Song:    return "Song";
        case Role::Samples: return "Samples";
        case Role::Click:   return "Click";
        case Role::Cues:    return "Cues";
        case Role::Other:   return "Other";
        case Role::Original: return "Original";
    }
    return "";
}

const char* roleWord (Role r)
{
    switch (r)
    {
        case Role::Song:    return "song";
        case Role::Samples: return "samples";
        case Role::Click:   return "click";
        case Role::Cues:    return "cues";
        case Role::Other:   return "other";
        case Role::Original: return "original";
    }
    return "";
}

std::vector<OutputLayout> defaultLayouts()
{
    OutputLayout home { "Home", {} };
    for (auto& o : home.outputs) o = { TrackOutput { 0, false, 1.0f } };   // the original song too
    return { home };
}

std::vector<OutputLayout> exampleLayouts()
{
    auto mono = [] (int ch) { return TrackOutput { ch, true, 1.0f }; };
    auto stereo = [] (int ch) { return TrackOutput { ch, false, 1.0f }; };
    std::vector<OutputLayout> out;

    OutputLayout x32 { "Rehearsal X32", {} };
    x32.outputs[(size_t) Role::Song]    = { stereo (4) };   // 5/6 with the samples
    x32.outputs[(size_t) Role::Samples] = { stereo (4) };   // 5/6
    x32.outputs[(size_t) Role::Click]   = { mono (2) };     // 3
    x32.outputs[(size_t) Role::Cues]    = { mono (3) };     // 4
    x32.outputs[(size_t) Role::Other]   = { stereo (0) };   // 1/2: the computer's own sound
    // (the original song: nowhere, the band plays it)
    out.push_back (x32);

    OutputLayout concert { "Concert (2 outputs)", {} };
    concert.outputs[(size_t) Role::Click]   = { mono (0) }; // 1: click and cues to the in-ears
    concert.outputs[(size_t) Role::Cues]    = { mono (0) };
    concert.outputs[(size_t) Role::Song]    = { mono (1) }; // 2: samples to the PA
    concert.outputs[(size_t) Role::Samples] = { mono (1) };
    // (the original song: nowhere, never to the PA)
    out.push_back (concert);

    OutputLayout laptop { "Laptop (everything on 1/2)", {} };
    for (auto& o : laptop.outputs) o = { stereo (0) };  // the original song too: programming the lights at home
    out.push_back (laptop);
    return out;
}

const SongOptions* ShowSet::findOptions (int region) const
{
    for (const auto& o : songOptions) if (o.region == region) return &o;
    return nullptr;
}

SongOptions& ShowSet::optionsFor (int region)
{
    for (auto& o : songOptions) if (o.region == region) return o;
    SongOptions o;
    o.region = region;
    songOptions.push_back (o);
    return songOptions.back();
}

bool ShowSet::cueOpens (double clipStart, double clipLength, double regionStart)
{
    const double before = regionStart - clipStart, into = clipStart + clipLength - regionStart;
    return before > 0.0 && before <= 4.0 && into >= std::min (1.0, 0.5 * clipLength);
}

double ShowSet::songEntry (double regionStart, double after) const
{
    double at = regionStart;
    // where the song before falls quiet: the end of its sounds (not the cues) that start before this region
    double quietFrom = -1.0e18;
    for (const auto& t : tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.role == Role::Cues || t.muted) continue;
        for (const auto& c : t.clips)
            if (! c.muted && c.position < regionStart - 0.010)
                quietFrom = std::max (quietFrom, std::min (c.position + c.length, regionStart));
    }
    // what announces or counts in the song in that quiet (at most 8 s before its region, after the song before's
    // start): a spoken cue, the song's own tempo starting (its count-in). Regions often start a bar late.
    const double from = std::max ({ quietFrom - 0.050, regionStart - 8.0, after + 1.0e-6 });
    for (const auto& t : tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.role != Role::Cues || t.muted) continue;
        for (const auto& c : t.clips)
            if (! c.muted && c.position > after
                && (cueOpens (c.position, c.length, regionStart) || (c.position >= from && c.position < regionStart - 1.0e-6)))
                at = std::min (at, c.position);
    }
    for (const auto& p : tempo.points())
        if (p.time >= from && p.time < regionStart - 1.0e-6 && p.time > 1.0e-6)
            at = std::min (at, p.time);
    return at;
}

int ShowSet::hedronTrack() const
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].kind == SetTrack::Kind::Hedron) return (int) i;
    return -1;
}

double ShowSet::length() const
{
    double end = 0.0;
    for (const auto& t : tracks)
    {
        for (const auto& c : t.clips) end = std::max (end, c.position + c.length);
        for (const auto& it : t.midiItems) end = std::max (end, it.end);
    }
    for (const auto& m : markers) end = std::max (end, m.region ? m.end : m.time);
    return end;
}

juce::File ShowSet::resolve (const juce::String& path) const
{
    const auto p = path.replaceCharacter ('\\', '/');
    if (juce::File::isAbsolutePath (p)) return juce::File (p);
    if (p.length() > 1 && p[1] == ':') return juce::File (p);   // a Windows drive path read on another system
    return file.getParentDirectory().getChildFile (p);
}

std::vector<double> countInBeatTimes (const TempoMap& tempo, const CountIn& c)
{
    std::vector<double> out;
    int num = 4, den = 4;
    tempo.timeSigAt (c.time + 1.0e-6, num, den);
    const double beatQN = 4.0 / juce::jmax (1, den);
    const double qn0 = tempo.timeToQN (c.time);
    for (int i = 0; i < juce::jlimit (1, 16, c.beats); ++i)
        out.push_back (i == 0 ? c.time : tempo.qnToTime (qn0 + beatQN * i));
    return out;
}

} // namespace sl
