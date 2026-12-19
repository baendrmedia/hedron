#include "ShowHealth.h"
#include "AutoLook.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace sl
{

namespace
{
    using namespace health;

    /** Two looks that light the rig the same way (their names aside). */
    bool sameValues (const Preset& a, const Preset& b)
    {
        if (a.values != b.values) return false;
        for (size_t c = 0; c < a.fx.size(); ++c)
        {
            const auto& x = a.fx[c];
            const auto& y = b.fx[c];
            if (x.shape != y.shape) return false;
            if (x.shape != FxShape::None && (x.high != y.high || std::abs (x.rate - y.rate) > 1.0e-4f || std::abs (x.phase - y.phase) > 1.0e-4f))
                return false;
        }
        return true;
    }

    // white, warm white and amber (tagLook calls them "white" and "warm") go with anything
    bool neutralColour (const juce::String& c) { return c == "white" || c == "warm"; }
    // hard on a face: the saturated colours that aren't warm (orange is near enough to amber)
    bool hardColour (const juce::String& c) { return c == "red" || c == "blue" || c == "teal" || c == "purple"; }

    juce::String mmss (double s)
    {
        const int t = juce::jmax (0, juce::roundToInt (s));
        return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2);
    }

    juce::String percentOf (double share) { return juce::String (juce::roundToInt (100.0 * share)) + " %"; }

    /** "red", "red and blue", "red, blue and teal". */
    juce::String andList (const juce::StringArray& words)
    {
        if (words.size() <= 1) return words.joinIntoString ("");
        juce::StringArray first (words);
        first.remove (first.size() - 1);
        return first.joinIntoString (", ") + " and " + words[words.size() - 1];
    }

    struct LookFacts
    {
        bool valid = false;            // a look Hedron knows (an empty one is valid: the lights go dark)
        bool fullOn = false;
        juce::StringArray colours;     // the colours that count, with their shares
        std::vector<float> shares;
        juce::String hardFront;        // the front lights' colour when it's hard on faces
        int same = -1;                 // the first used look that lights the rig the same way
    };
}

ShowHealth showHealth (const TimelineLanes& lanes, const Show& show, const std::vector<HealthSong>& songs)
{
    ShowHealth out;
    if (songs.empty()) return out;

    // every look the parts use, measured once
    std::map<int, LookFacts> looks;
    std::vector<int> used;
    auto facts = [&] (int preset) -> const LookFacts&
    {
        auto it = looks.find (preset);
        if (it != looks.end()) return it->second;
        LookFacts f;
        if (juce::isPositiveAndBelow (preset, (int) show.presets.size()))
        {
            const auto& p = show.presets[(size_t) preset];
            f.valid = true;
            f.same = preset;
            for (int u : used)
                if (sameValues (show.presets[(size_t) u], p)) { f.same = looks[u].same; break; }
            used.push_back (preset);
            if (! p.isEmpty())
            {
                const auto tags = tagLook (show, p);
                f.fullOn = (tags.bright >= kFullBright && tags.coverage >= kFullBrightCoverage)
                        || (tags.coverage >= kWholeRig && tags.bright >= kWholeRigBright);
                for (int i = 0; i < tags.colours.size(); ++i)
                    if (! neutralColour (tags.colours[i]) && i < (int) tags.colourShares.size() && tags.colourShares[(size_t) i] >= kColourShareInLook)
                    {
                        f.colours.add (tags.colours[i]);
                        f.shares.push_back (tags.colourShares[(size_t) i]);
                    }
                if (hardColour (tags.frontColour) && tags.frontBright >= kFacesBright) f.hardFront = tags.frontColour;
            }
        }
        return looks.emplace (preset, f).first->second;
    };
    auto lookName = [&] (int preset)
    {
        const auto& name = show.presets[(size_t) preset].name;
        return name.isNotEmpty() ? "\"" + name + "\"" : presetLabel (preset);
    };

    // the parts, each to the song it starts in (as the set's songs own what starts in them)
    std::vector<std::vector<const PartBlock*>> owned (songs.size());
    for (const auto& b : lanes.parts)
    {
        int owner = -1;
        for (int i = 0; i < (int) songs.size(); ++i)
            if (songs[(size_t) i].start <= b.start + 0.010) owner = i;
        if (owner >= 0 && b.start < songs[(size_t) owner].end) owned[(size_t) owner].push_back (&b);
    }

    const auto strobe = strobeUse (lanes, show);

    struct Judged { int song; std::map<int, double> lookTime; double partTime; };
    std::vector<Judged> judged;

    for (size_t si = 0; si < songs.size(); ++si)
    {
        const auto& song = songs[si];
        if (song.leftOut || song.end <= song.start) continue;
        SongHealth health;
        health.song = song.name;
        auto add = [&health] (HealthLine::Kind kind, const juce::String& text, const juce::String& fix) { health.lines.push_back ({ kind, text, fix }); };

        double partTime = 0.0, fullTime = 0.0, hardTime = 0.0;
        std::map<juce::String, double> colourTime, hardColourTime;
        std::map<int, double> lookTime;     // by `same`
        std::vector<std::pair<double, double>> covered;
        for (const auto* b : owned[si])
        {
            const auto& f = facts (b->preset);
            if (! f.valid) continue;        // a part Hedron doesn't know: the look before stays
            const double from = std::max (b->start, song.start), to = std::min (b->end, song.end);
            if (to <= from) continue;
            covered.push_back ({ from, to });
            const double t = to - from;
            partTime += t;
            if (f.fullOn) fullTime += t;
            for (int i = 0; i < f.colours.size(); ++i) colourTime[f.colours[i]] += t;
            if (f.hardFront.isNotEmpty()) { hardTime += t; hardColourTime[f.hardFront] += t; }
            lookTime[f.same] += t;
        }

        // dark gaps: where no part of the song's own is set, the look before stays on
        {
            juce::StringArray said;
            if (covered.empty())
            {
                if (song.end - song.start >= kMinPartSeconds)
                    add (HealthLine::Kind::Gaps, "No light parts at all: the look before stays on for the whole song.",
                         "Build its parts from markers (Show page), or set a part at its start (on the Timeline).");
            }
            else
            {
                std::sort (covered.begin(), covered.end());
                if (covered.front().first - song.start >= kLateStart)
                    said.add ("the first part starts " + mmss (covered.front().first - song.start) + " into the song");
                juce::StringArray stretches;
                double reach = covered.front().second;
                auto gap = [&] (double from, double to)
                {
                    if (to - from >= kGap) stretches.add (mmss (from - song.start) + "-" + mmss (to - song.start) + " (" + juce::String (juce::roundToInt (to - from)) + " s)");
                };
                for (size_t i = 1; i < covered.size(); ++i)
                {
                    gap (reach, covered[i].first);
                    reach = std::max (reach, covered[i].second);
                }
                gap (reach, song.end);
                if (! stretches.isEmpty())
                {
                    const int n = stretches.size();
                    while (stretches.size() > 2) stretches.remove (stretches.size() - 1);
                    said.add ("no part is set at " + andList (stretches) + (n > 2 ? " and " + juce::String (n - 2) + " more" : juce::String()));
                }
                if (! said.isEmpty())
                {
                    auto text = said.joinIntoString ("; ");
                    add (HealthLine::Kind::Gaps, text.substring (0, 1).toUpperCase() + text.substring (1) + ". Meanwhile the look before stays on.",
                         "Set a part where the song starts and in those stretches (on the Timeline), or build the parts from markers again.");
                }
            }
        }

        if (partTime >= kMinPartSeconds)
        {
            // no contrast
            if (fullTime >= kNoContrastShare * partTime)
                add (HealthLine::Kind::NoContrast, "Full on all the way: " + percentOf (fullTime / partTime) + " of the song has most of the rig at full.",
                     "Try dimmer verses: fewer lights, or the front alone at half, so the choruses hit harder.");

            // faces in hard colours
            if (hardTime >= kFacesShare * partTime)
            {
                std::vector<std::pair<double, juce::String>> byTime;
                for (const auto& [c, t] : hardColourTime) byTime.push_back ({ t, c });
                std::sort (byTime.begin(), byTime.end(), [] (auto& a, auto& b) { return a.first > b.first; });
                juce::StringArray names;
                for (const auto& [t, c] : byTime) names.add (c == "teal" ? juce::String ("teal (green)") : c);
                add (HealthLine::Kind::Faces, "The front lights are " + andList (names).replace (" and ", " or ") + " for " + percentOf (hardTime / partTime)
                                                  + " of the song: faces look ill in hard colours, on photos too.",
                     "Warm white or amber on the front lights in the verses; keep the colour on the drums, bars and heads.");
            }

            // colour overload
            {
                std::vector<std::pair<double, juce::String>> counted;
                for (const auto& [c, t] : colourTime)
                    if (t >= std::max (kColourMinSeconds, kColourMinShare * partTime)) counted.push_back ({ t, c });
                std::sort (counted.begin(), counted.end(), [] (auto& a, auto& b) { return a.first > b.first; });
                if ((int) counted.size() > kMaxColours)
                {
                    juce::StringArray names;
                    for (const auto& [t, c] : counted) names.add (c);
                    add (HealthLine::Kind::Colours, juce::String ((int) counted.size()) + " colours across its parts: " + andList (names) + ".",
                         "Pick one palette: one or two colours that go together for the whole song, with white, warm white or amber.");
                }
            }

            // one look for the whole song
            if (lookTime.size() == 1 && partTime >= kOneLookSeconds)
                add (HealthLine::Kind::OneLook, (owned[si].size() > 1 ? "Every part plays the same look (" : "One look for the whole song (")
                                                    + lookName (lookTime.begin()->first) + ").",
                     "Give the choruses a look of their own (Show page, the song's parts), or build the parts from markers.");

            judged.push_back ({ (int) si, lookTime, partTime });
        }

        // strobe (from the strobe count Hedron's limits use)
        for (const auto& use : strobe)
            if (use.song >= 0 && use.song == song.showSong && tooMuchStrobe (use))
                add (HealthLine::Kind::Strobe, "A lot of strobe: " + juce::String (juce::roundToInt (use.seconds)) + " s"
                                                   + (use.stretches > 1 ? " in " + juce::String (use.stretches) + " places." : juce::String (".")),
                     "Keep it for one big moment: give the other parts a look that doesn't strobe, or take strobe hits out (on the Timeline).");

        if (! health.lines.empty())
        {
            // the order a designer would go through them: what's missing, then brightness, faces, colour, strobe, sameness
            auto rank = [] (HealthLine::Kind k)
            {
                switch (k)
                {
                    case HealthLine::Kind::Gaps:       return 0;
                    case HealthLine::Kind::NoContrast: return 1;
                    case HealthLine::Kind::Faces:      return 2;
                    case HealthLine::Kind::Colours:    return 3;
                    case HealthLine::Kind::Strobe:     return 4;
                    case HealthLine::Kind::OneLook:    return 5;
                    case HealthLine::Kind::FewLooks:   break;
                }
                return 6;
            };
            std::stable_sort (health.lines.begin(), health.lines.end(), [&] (const HealthLine& a, const HealthLine& b) { return rank (a.kind) < rank (b.kind); });
            out.songs.push_back (std::move (health));
        }
    }

    // the same few looks all through the set
    if ((int) judged.size() >= kSetMinSongs)
    {
        std::map<int, std::pair<int, double>> songsAndTime;   // look -> songs using it, time
        for (const auto& j : judged)
            for (const auto& [look, t] : j.lookTime) { ++songsAndTime[look].first; songsAndTime[look].second += t; }
        std::vector<std::pair<std::pair<int, double>, int>> ranked;
        for (const auto& [look, st] : songsAndTime) ranked.push_back ({ st, look });
        std::sort (ranked.begin(), ranked.end(), [] (auto& a, auto& b) { return a.first.first != b.first.first ? a.first.first > b.first.first
                                                                                         : a.first.second != b.first.second ? a.first.second > b.first.second : a.second < b.second; });
        std::set<int> few;
        juce::StringArray names;
        for (int i = 0; i < kFewLooks && i < (int) ranked.size() && ranked[(size_t) i].first.first >= 2; ++i) { few.insert (ranked[(size_t) i].second); names.add (lookName (ranked[(size_t) i].second)); }
        int onFew = 0;
        for (const auto& j : judged)
        {
            double t = 0.0;
            for (const auto& [look, lt] : j.lookTime) if (few.count (look) > 0) t += lt;
            if (t >= kSongOnFewShare * j.partTime) ++onFew;
        }
        if (! few.empty() && onFew >= kSetSongShare * (double) judged.size())
            out.set.push_back ({ HealthLine::Kind::FewLooks,
                                 juce::String (onFew) + " of " + juce::String ((int) judged.size()) + " songs play only the same " + juce::String ((int) few.size())
                                     + (few.size() == 1 ? " look (" : " looks (") + andList (names) + "): the set looks the same all night.",
                                 "Give each song its own colours and looks: a song palette, or other looks for its parts (Show page)." });
    }
    return out;
}

} // namespace sl
