#include "Timeline.h"
#include "AutoLook.h"
#include <map>

#include <algorithm>
#include <cmath>

namespace sl
{

int songOfItem (const TimelineItem& item, const Show& show)
{
    const int songCC = show.midiIn.songCC;
    if (songCC >= 0)
        for (const auto& cc : item.ccs)
            if (cc.status == 0xB0 && cc.number == songCC && juce::isPositiveAndBelow (cc.value, (int) show.songs.size()))
                return cc.value;

    // "Hedron parts - Blutmond", "Hedron cues - Blutmond" or just "Blutmond"
    const auto name = item.name.trim();
    int best = -1, bestLength = 0;
    for (int i = 0; i < (int) show.songs.size(); ++i)
    {
        const auto& song = show.songs[(size_t) i].name;
        if (song.isEmpty()) continue;
        const bool match = name.equalsIgnoreCase (song) || name.endsWithIgnoreCase (" - " + song);
        if (match && song.length() > bestLength) { best = i; bestLength = song.length(); }
    }
    return best;
}

TimelineLanes buildLanes (const TimelineData& data, const Show& show)
{
    TimelineLanes lanes;
    const auto& mi = show.midiIn;
    const int flash0 = mi.flashFirstNote;
    const int partTop = flash0 >= 0 ? flash0 : 128;   // part notes stop where the pads start

    for (int itemIndex = 0; itemIndex < (int) data.items.size(); ++itemIndex)
    {
        const auto& item = data.items[(size_t) itemIndex];
        const int song = songOfItem (item, show);
        lanes.itemSong.push_back (song);

        std::vector<const TimelineNote*> partNotes;
        for (const auto& n : item.notes)
        {
            if (flash0 >= 0 && n.pitch >= flash0 && n.pitch < flash0 + kNumFlashes)
            {
                const int pad = n.pitch - flash0;
                lanes.hits.push_back ({ n.start, std::max (n.end, n.start), pad, itemIndex, n.muted, n.velocity });
                ++lanes.hitsPerPad[(size_t) pad];
            }
            else if (n.pitch >= mi.firstNote && n.pitch < partTop && ! n.muted)
                partNotes.push_back (&n);
            else
                ++lanes.otherNotes;
        }

        std::stable_sort (partNotes.begin(), partNotes.end(), [] (auto* a, auto* b) { return a->start < b->start; });
        for (size_t i = 0; i < partNotes.size(); ++i)
        {
            // two part notes at the same moment: the later one in the item wins, as it would when played
            if (i + 1 < partNotes.size() && std::abs (partNotes[i + 1]->start - partNotes[i]->start) < 1.0e-6)
                continue;

            PartBlock b;
            b.start = std::max (partNotes[i]->start, item.start);
            b.end = item.end;
            for (size_t j = i + 1; j < partNotes.size(); ++j)
                if (partNotes[j]->start > partNotes[i]->start + 1.0e-6) { b.end = std::min (b.end, partNotes[j]->start); break; }
            b.item = itemIndex;
            b.pitch = partNotes[i]->pitch;
            b.velocity = partNotes[i]->velocity;
            const int number = partNotes[i]->pitch - mi.firstNote;

            if (mi.notesSelectParts)
            {
                b.song = song;
                if (song >= 0 && number < (int) show.songs[(size_t) song].parts.size())
                {
                    const auto& part = show.songs[(size_t) song].parts[(size_t) number];
                    b.part = number;
                    b.label = part.label;
                    b.preset = part.preset;
                    b.keep = part.keep;
                    b.ownColours = part.ownColours;
                    b.ownFade = part.ownFade;
                    const auto* look = juce::isPositiveAndBelow (part.preset, (int) show.presets.size()) ? &show.presets[(size_t) part.preset] : nullptr;
                    b.fadeBeats = part.ownFade ? part.fadeBeats : look != nullptr ? look->fadeBeats : 0.0f;
                    b.fadeMs = part.ownFade ? part.fadeMs : look != nullptr ? look->fadeMs : 0.0f;
                    b.fadeOutBeats = part.fadeOutBeats;
                    b.rampFrom = part.rampFrom;
                    b.rampTo = part.rampTo;
                }
                else
                    b.label = "Part " + juce::String (number + 1) + " (not in the song)";
            }
            else if (juce::isPositiveAndBelow (number, (int) show.presets.size()))
            {
                b.preset = number;
                b.label = show.presets[(size_t) number].name;
            }

            if (b.end > b.start) lanes.parts.push_back (b);
        }
    }

    std::stable_sort (lanes.parts.begin(), lanes.parts.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    std::stable_sort (lanes.hits.begin(), lanes.hits.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    return lanes;
}

std::vector<StrobeUse> strobeUse (const TimelineLanes& lanes, const Show& show)
{
    std::map<int, bool> strobes;   // look -> does it strobe (measured once)
    auto isStrobe = [&] (int preset)
    {
        if (! juce::isPositiveAndBelow (preset, (int) show.presets.size())) return false;
        auto it = strobes.find (preset);
        if (it == strobes.end())
            it = strobes.emplace (preset, ! show.presets[(size_t) preset].isEmpty()
                                          && tagLook (show, show.presets[(size_t) preset]).motion == Motion::Strobe).first;
        return it->second;
    };
    std::map<int, std::vector<std::pair<double, double>>> spans;   // song -> strobe stretches
    for (const auto& b : lanes.parts)
        if (b.song >= 0 && isStrobe (b.preset)) spans[b.song].push_back ({ b.start, b.end });
    for (const auto& h : lanes.hits)
    {
        if (h.muted || ! juce::isPositiveAndBelow (h.item, (int) lanes.itemSong.size())) continue;
        const int song = lanes.itemSong[(size_t) h.item];
        if (song >= 0 && juce::isPositiveAndBelow (h.pad, (int) show.flashes.size()) && isStrobe (show.flashes[(size_t) h.pad].preset))
            spans[song].push_back ({ h.start, std::max (h.end, h.start + 0.05) });
    }
    std::vector<StrobeUse> out;
    for (auto& [song, list] : spans)
    {
        std::sort (list.begin(), list.end());
        StrobeUse use;
        use.song = song;
        double from = list.front().first, to = list.front().second;
        auto close = [&] { use.seconds += to - from; ++use.stretches; };
        for (size_t i = 1; i < list.size(); ++i)
        {
            if (list[i].first <= to + 1.0) { to = std::max (to, list[i].second); continue; }
            close();
            from = list[i].first; to = list[i].second;
        }
        close();
        out.push_back (use);
    }
    return out;
}

bool tooMuchStrobe (const StrobeUse& u) { return u.seconds > 16.0 || u.stretches >= 3; }

juce::String fixtureGroupName (const juce::String& fixtureName)
{
    auto words = juce::StringArray::fromTokens (fixtureName.trim(), " ", "");
    static const juce::StringArray sides { "l", "r", "c", "left", "right", "centre", "center", "mid", "middle" };
    while (words.size() > 1)
    {
        const auto last = words[words.size() - 1].toLowerCase();
        if (sides.contains (last) || last.containsOnly ("0123456789")) words.remove (words.size() - 1);
        else break;
    }
    return words.joinIntoString (" ");
}

std::vector<PadGroup> padGroups (const Show& show)
{
    std::vector<PadGroup> groups;
    std::vector<int> groupOrder;   // the patch position of each group's first light, to sort by
    auto groupFor = [&] (const juce::String& name, int order) -> PadGroup&
    {
        for (size_t i = 0; i < groups.size(); ++i)
            if (groups[i].name == name) { groupOrder[i] = std::min (groupOrder[i], order); return groups[i]; }
        groups.push_back ({ name, {} });
        groupOrder.push_back (order);
        return groups.back();
    };
    const juce::String all = "All lights";

    for (int pad = 0; pad < kNumFlashes && pad < (int) show.flashes.size(); ++pad)
    {
        const auto& f = show.flashes[(size_t) pad];
        if (f.isEmpty()) continue;
        juce::StringArray names;
        int first = 1 << 20;
        for (int fx : f.fixtures)
            if (juce::isPositiveAndBelow (fx, (int) show.fixtures.size()))
            {
                names.addIfNotAlreadyThere (fixtureGroupName (show.fixtures[(size_t) fx].name));
                first = std::min (first, fx);
            }
        if (names.isEmpty() || names.size() >= 3) groupFor (all, -1).pads.push_back (pad);
        else groupFor (names.joinIntoString (" + "), first).pads.push_back (pad);
    }

    // "All lights" first, then in patch order
    std::vector<size_t> order (groups.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return groupOrder[a] < groupOrder[b]; });
    std::vector<PadGroup> sorted;
    for (auto i : order) sorted.push_back (groups[i]);
    return sorted;
}

namespace
{
    juce::Colour wheelColour (const juce::String& name)
    {
        const auto n = name.toLowerCase();
        if (n.contains ("red"))    return juce::Colour::fromFloatRGBA (1.0f, 0.1f, 0.08f, 1.0f);
        if (n.contains ("orange")) return juce::Colour::fromFloatRGBA (1.0f, 0.45f, 0.05f, 1.0f);
        if (n.contains ("yellow")) return juce::Colour::fromFloatRGBA (1.0f, 0.85f, 0.1f, 1.0f);
        if (n.contains ("green"))  return juce::Colour::fromFloatRGBA (0.1f, 1.0f, 0.2f, 1.0f);
        if (n.contains ("cyan") || n.contains ("teal")) return juce::Colour::fromFloatRGBA (0.1f, 0.9f, 0.9f, 1.0f);
        if (n.contains ("blue"))   return juce::Colour::fromFloatRGBA (0.15f, 0.3f, 1.0f, 1.0f);
        if (n.contains ("purple") || n.contains ("magenta") || n.contains ("pink")) return juce::Colour::fromFloatRGBA (0.75f, 0.2f, 1.0f, 1.0f);
        return juce::Colours::white;
    }
}

juce::Colour lookColour (const Show& show, int preset, const std::vector<int>& fixtures)
{
    if (! juce::isPositiveAndBelow (preset, (int) show.presets.size())) return juce::Colours::transparentBlack;
    const auto& values = show.presets[(size_t) preset].values;

    std::vector<int> which = fixtures;
    if (which.empty())
        for (int i = 0; i < (int) show.fixtures.size(); ++i) which.push_back (i);

    float r = 0, g = 0, b = 0, weight = 0;
    for (int f : which)
    {
        if (! juce::isPositiveAndBelow (f, (int) show.fixtures.size())) continue;
        const auto& fx = show.fixtures[(size_t) f];
        if (! juce::isPositiveAndBelow (fx.typeIndex, (int) show.types.size())) continue;
        const auto& type = show.types[(size_t) fx.typeIndex];

        // a channel's value, or where its effect goes if it has one (a strobe: dimmer at 0, square wave up to full)
        const auto& effects = show.presets[(size_t) preset].fx;
        auto value = [&] (ChannelKind k) -> float
        {
            const int i = type.indexOfKind (k);
            const int ch = fx.firstChannel() + i;
            if (i < 0 || ! juce::isPositiveAndBelow (ch, kChannels)) return -1.0f;
            const auto& e = effects[(size_t) ch];
            return std::max ((int) values[(size_t) ch], e.shape != FxShape::None ? (int) e.high : 0) / 255.0f;
        };

        const float dim = value (ChannelKind::Dimmer);
        float cr = 0, cg = 0, cb = 0;
        const float red = value (ChannelKind::Red), green = value (ChannelKind::Green), blue = value (ChannelKind::Blue);
        const float white = std::max (0.0f, value (ChannelKind::White)), amber = std::max (0.0f, value (ChannelKind::Amber));
        if (red >= 0 || green >= 0 || blue >= 0)
        {
            cr = std::max (0.0f, red) + white + amber;
            cg = std::max (0.0f, green) + white + 0.5f * amber;
            cb = std::max (0.0f, blue) + white;
        }
        else
        {
            // a colour wheel (or a white light): the wheel slot nearest the value, white when there is none
            juce::Colour c = juce::Colours::white;
            const int wi = type.indexOfKind (ChannelKind::ColorWheel);
            if (wi >= 0 && ! type.wheel.empty())
            {
                const int v = values[(size_t) (fx.firstChannel() + wi)];
                int bestDist = 1 << 20;
                for (const auto& [name, slot] : type.wheel)
                    if (std::abs (slot - v) < bestDist) { bestDist = std::abs (slot - v); c = wheelColour (name); }
            }
            cr = c.getFloatRed(); cg = c.getFloatGreen(); cb = c.getFloatBlue();
        }

        const float level = (dim >= 0 ? dim : 1.0f) * std::max ({ cr, cg, cb });
        if (level < 0.04f) continue;
        const float peak = std::max ({ cr, cg, cb });
        r += cr / peak * level; g += cg / peak * level; b += cb / peak * level;
        weight += level;
    }

    if (weight < 0.04f) return juce::Colours::transparentBlack;
    const float peak = std::max ({ r, g, b });
    return juce::Colour::fromFloatRGBA (r / peak, g / peak, b / peak, 1.0f);
}

const std::vector<GridSize>& gridSizes()
{
    static const std::vector<GridSize> sizes {
        { 0.0, "Adaptive" }, { -1.0, "1 bar" }, { 2.0, "1/2" }, { 1.0, "1/4" }, { 0.5, "1/8" }, { 0.25, "1/16" },
        { 0.125, "1/32" }, { 1.0 / 3.0, "1/8 T" }, { 1.0 / 6.0, "1/16 T" } };
    return sizes;
}

namespace
{
    /** Calls fn (time) for every grid line in [t0, t1]: bar lines for qn < 0, else each beat cut into qn steps
        (or every n-th beat when qn is longer than a beat), counted from the bar line. */
    template <typename Fn> void forEachGridLine (const std::vector<GridLine>& grid, double qn, double t0, double t1, Fn&& fn)
    {
        if (grid.empty()) return;
        auto it = std::upper_bound (grid.begin(), grid.end(), t0, [] (double t, const GridLine& l) { return t < l.time; });
        if (it != grid.begin()) --it;
        while (it != grid.begin() && it->beat != 0) --it;   // start at a bar line, so longer steps count from it
        for (; it != grid.end() && it->time <= t1; ++it)
        {
            if (qn < 0.0) { if (it->beat == 0) fn (it->time); continue; }
            const double beatQN = it->beatQN > 0 ? it->beatQN : 1.0;
            if (qn >= beatQN - 1.0e-9)
            {
                const double posQN = it->beat * beatQN;   // from the bar line
                const double k = posQN / qn;
                if (std::abs (k - std::round (k)) < 1.0e-6) fn (it->time);
                continue;
            }
            const auto next = std::next (it);
            const double end = next != grid.end() ? next->time : it->time + 0.5;   // last beat: a guess at its length
            const int steps = std::max (1, (int) std::round (beatQN / qn));
            for (int i = 0; i < steps; ++i)
                fn (it->time + (end - it->time) * i / steps);
        }
    }
}

std::vector<double> gridLinesBetween (const std::vector<GridLine>& grid, double qn, double t0, double t1)
{
    std::vector<double> out;
    forEachGridLine (grid, qn, t0, t1, [&] (double t) { if (t >= t0 && t <= t1) out.push_back (t); });
    return out;
}

double snapToGrid (const std::vector<GridLine>& grid, double qn, double t)
{
    double best = t, bestDist = 1.0e9;
    forEachGridLine (grid, qn, t - 8.0, t + 8.0, [&] (double line) { if (std::abs (line - t) < bestDist) { bestDist = std::abs (line - t); best = line; } });
    return best;
}

double gridLineAtOrBefore (const std::vector<GridLine>& grid, double qn, double t)
{
    double best = t;
    bool found = false;
    forEachGridLine (grid, qn, t - 16.0, t + 1.0e-6, [&] (double l) { if (l <= t + 1.0e-6) { best = l; found = true; } });
    return found ? best : t;
}

double nextGridLine (const std::vector<GridLine>& grid, double qn, double t)
{
    double best = -1.0;
    forEachGridLine (grid, qn, t, t + 16.0, [&] (double line) { if (line > t + 1.0e-6 && (best < 0 || line < best)) best = line; });
    return best > 0 ? best : t + 0.25;
}

double barAtOrBefore (const std::vector<GridLine>& grid, double t)
{
    double best = 0.0;
    for (const auto& l : grid)
    {
        if (l.time > t + 1.0e-6) break;
        if (l.beat == 0) best = l.time;
    }
    return best;
}

double barsBefore (const std::vector<GridLine>& grid, double t, int bars, int* countedIn)
{
    std::vector<double> barLines;
    for (const auto& l : grid) if (l.beat == 0) barLines.push_back (l.time);
    if (countedIn != nullptr) *countedIn = 0;
    if (barLines.empty()) return std::max (0.0, t);
    // the bar t is in (t itself on a bar line)
    int at = 0;
    for (int i = 0; i < (int) barLines.size(); ++i) if (barLines[(size_t) i] <= t + 1.0e-6) at = i;
    const int back = std::min (std::max (0, bars), at);
    if (countedIn != nullptr) *countedIn = back;
    return barLines[(size_t) (at - back)];
}

double barAfter (const std::vector<GridLine>& grid, double t)
{
    for (const auto& l : grid)
        if (l.beat == 0 && l.time > t + 1.0e-6) return l.time;
    return t;
}

double downbeatEnd (const std::vector<GridLine>& grid, double start, double end)
{
    for (const auto& l : grid)
        if (l.beat == 0 && l.time > start + 0.01) return l.time;
    return end;
}

void holdToDownbeats (std::vector<PadHit>& hits, const std::vector<GridLine>& grid, const std::array<bool, kNumFlashes>& toDownbeat)
{
    auto holds = [&] (const PadHit& h) { return juce::isPositiveAndBelow (h.pad, kNumFlashes) && toDownbeat[(size_t) h.pad]; };
    for (auto& h : hits)
        if (holds (h)) h.end = downbeatEnd (grid, h.start, h.end);
    // one hit per stretch: a later one that starts while the one before still holds is left out (a painted stroke)
    std::stable_sort (hits.begin(), hits.end(), [] (const PadHit& a, const PadHit& b) { return a.start < b.start; });
    std::array<double, kNumFlashes> until;
    until.fill (-1.0e9);
    hits.erase (std::remove_if (hits.begin(), hits.end(), [&] (const PadHit& h)
    {
        if (! holds (h)) return false;
        auto& u = until[(size_t) h.pad];
        if (h.start < u - 1.0e-6) return true;
        u = h.end;
        return false;
    }), hits.end());
}

std::vector<NoteAdd> paintStroke (const std::vector<GridLine>& grid, double qn, double t0, double t1, int pitch,
                                  const std::vector<PadHit>& existing, int pad)
{
    if (t1 < t0) std::swap (t0, t1);
    std::vector<NoteAdd> out;
    // from the grid line at or before the stroke's start, to the end of it
    double first = t0;
    forEachGridLine (grid, qn, t0 - 16.0, t0 + 1.0e-6, [&] (double l) { if (l <= t0 + 1.0e-6) first = l; });
    std::vector<double> lines;
    forEachGridLine (grid, qn, first - 1.0e-6, t1, [&] (double l) { if (l >= first - 1.0e-6 && l <= t1 + 1.0e-6) lines.push_back (l); });
    if (lines.empty()) lines.push_back (first);
    for (double l : lines)
    {
        const bool taken = std::any_of (existing.begin(), existing.end(), [&] (const PadHit& h)
                                        { return h.pad == pad && std::abs (h.start - l) < 1.0e-3; });
        if (taken) continue;
        const double step = nextGridLine (grid, qn, l) - l;
        out.push_back ({ l, l + std::max (0.01, step * 0.5), pitch });
    }
    return out;
}

EditPlan moveHits (const std::vector<PadHit>& hits, double dt, int dPad, int flashFirstNote)
{
    EditPlan plan;
    for (const auto& h : hits)
    {
        plan.remove.push_back ({ h.start, h.end, flashFirstNote + h.pad, h.velocity });
        const int pad = juce::jlimit (0, kNumFlashes - 1, h.pad + dPad);
        plan.add.push_back ({ std::max (0.0, h.start + dt), std::max (0.0, h.end + dt), flashFirstNote + pad, h.velocity });
    }
    return plan;
}

EditPlan copyHits (const std::vector<PadHit>& hits, double dt, int flashFirstNote)
{
    EditPlan plan;
    for (const auto& h : hits)
        plan.add.push_back ({ h.start + dt, h.end + dt, flashFirstNote + h.pad, h.velocity });
    return plan;
}

MarkerMove renameMarker (const TimelineMarker& m, const juce::String& newName)
{
    return { m.number, m.time, m.time, newName, m.colour, true, m.name };
}

EditPlan EditPlan::inverse() const
{
    EditPlan inv;
    inv.name = name;
    inv.remove = add;
    inv.add = remove;
    inv.removeEvents = addEvents;
    inv.addEvents = removeEvents;
    for (const auto& m : markers)
        inv.markers.push_back ({ m.number, m.to, m.from, m.renamed ? m.fromName : m.name, m.colour, m.renamed, m.renamed ? m.name : juce::String() });
    inv.addMarkers = removeMarkers;
    inv.removeMarkers = addMarkers;
    return inv;
}

namespace
{
    const TimelineNote* noteAt (const TimelineItem& item, double t, int pitch)
    {
        for (const auto& n : item.notes)
            if (n.pitch == pitch && std::abs (n.start - t) < 2.0e-3) return &n;
        return nullptr;
    }
}

EditPlan setNoteVelocity (const TimelineItem& item, double t, int pitch, int velocity)
{
    EditPlan p;
    if (auto* n = noteAt (item, t, pitch))
    {
        p.remove.push_back ({ n->start, n->end, pitch, n->velocity });
        p.add.push_back ({ n->start, n->end, pitch, juce::jlimit (1, 127, velocity) });
    }
    return p;
}

juce::String noteValueName (double beats)
{
    struct V { double beats; const char* name; };
    static const V values[] = { { 4.0, "1 bar" }, { 2.0, "1/2" }, { 3.0, "1/2." }, { 4.0 / 3.0, "1/2T" }, { 1.0, "1/4" }, { 1.5, "1/4." },
                                { 2.0 / 3.0, "1/4T" }, { 0.5, "1/8" }, { 0.75, "1/8." }, { 1.0 / 3.0, "1/8T" }, { 0.25, "1/16" },
                                { 0.375, "1/16." }, { 1.0 / 6.0, "1/16T" }, { 0.125, "1/32" }, { 1.0 / 12.0, "1/32T" }, { 0.0625, "1/64" },
                                { 8.0, "2 bars" }, { 16.0, "4 bars" } };
    for (const auto& v : values)
        if (std::abs (v.beats - beats) < 1.0e-3) return v.name;
    return juce::String (beats, beats < 1.0 ? 3 : 2) + " beats";
}

EditPlan movePartChange (const TimelineItem& item, const std::vector<TimelineMarker>& markers, double oldStart, double newStart, int partPitch)
{
    EditPlan p;
    p.name = "Hedron: move part change";
    double length = 0.05;
    int velocity = kNormalVelocity;
    if (auto* n = noteAt (item, oldStart, partPitch)) { length = std::max (0.01, n->end - n->start); velocity = n->velocity; }
    p.remove.push_back ({ oldStart, oldStart + length, partPitch, velocity });
    p.add.push_back ({ newStart, newStart + length, partPitch, velocity });
    for (const auto& e : item.ccs)
        if (std::abs (e.time - oldStart) < 2.0e-3)
        {
            p.removeEvents.push_back ({ e.time, e.status, e.number, e.value });
            p.addEvents.push_back ({ newStart, e.status, e.number, e.value });
        }
    for (const auto& m : markers)
        if (! m.region && std::abs (m.time - oldStart) < 0.1)
        {
            p.markers.push_back ({ m.number, m.time, newStart + (m.time - oldStart), m.name, m.colour, false, {} });
            break;
        }
    return p;
}

EditPlan addPartChange (double t, int partPitch, int song, int songCC)
{
    EditPlan p;
    p.name = "Hedron: new part change";
    p.add.push_back ({ t, t + 0.05, partPitch });
    if (song >= 0)
    {
        p.addEvents.push_back ({ t, 0xC0, song, 0 });
        if (songCC >= 0) p.addEvents.push_back ({ t, 0xB0, songCC, song });
    }
    return p;
}

EditPlan removePartChange (const TimelineItem& item, double t, int partPitch)
{
    EditPlan p;
    p.name = "Hedron: remove part change";
    double length = 0.05;
    int velocity = kNormalVelocity;
    if (auto* n = noteAt (item, t, partPitch)) { length = std::max (0.01, n->end - n->start); velocity = n->velocity; }
    p.remove.push_back ({ t, t + length, partPitch, velocity });
    for (const auto& e : item.ccs)
        if (std::abs (e.time - t) < 2.0e-3) p.removeEvents.push_back ({ e.time, e.status, e.number, e.value });
    return p;
}

EditPlan swapPartNote (const TimelineItem& item, double t, int oldPitch, int newPitch)
{
    EditPlan p;
    p.name = "Hedron: other part";
    double length = 0.05;
    int velocity = kNormalVelocity;
    if (auto* n = noteAt (item, t, oldPitch)) { length = std::max (0.01, n->end - n->start); velocity = n->velocity; }
    p.remove.push_back ({ t, t + length, oldPitch, velocity });
    p.add.push_back ({ t, t + length, newPitch, velocity });
    return p;
}

namespace
{
    /** Each line's position in quarter notes (from the bridge, or counted along the lines). */
    double lineQN (const std::vector<GridLine>& grid, size_t i)
    {
        if (grid[i].qn >= 0.0) return grid[i].qn;
        double q = 0.0;
        for (size_t k = 1; k <= i; ++k) q += grid[k - 1].beatQN > 0 ? grid[k - 1].beatQN : 1.0;
        return q;
    }
}

double timeToQN (const std::vector<GridLine>& grid, double t)
{
    if (grid.size() < 2) return t * 2.0;   // no grid: 120 bpm
    auto it = std::upper_bound (grid.begin(), grid.end(), t, [] (double v, const GridLine& l) { return v < l.time; });
    size_t i = it == grid.begin() ? 0 : (size_t) (it - grid.begin()) - 1;
    if (i + 1 >= grid.size()) i = grid.size() - 2;
    const double q0 = lineQN (grid, i), q1 = lineQN (grid, i + 1);
    const double span = grid[i + 1].time - grid[i].time;
    return q0 + (span > 0 ? (t - grid[i].time) / span : 0.0) * (q1 - q0);
}

double qnToTime (const std::vector<GridLine>& grid, double qn)
{
    if (grid.size() < 2) return qn * 0.5;
    size_t i = 0;
    while (i + 2 < grid.size() && lineQN (grid, i + 1) <= qn) ++i;
    const double q0 = lineQN (grid, i), q1 = lineQN (grid, i + 1);
    return grid[i].time + (q1 > q0 ? (qn - q0) / (q1 - q0) : 0.0) * (grid[i + 1].time - grid[i].time);
}

EditPlan mirrorToRepeats (const EditPlan& plan, const TimelineLanes& lanes, const std::vector<GridLine>& grid, int flashFirstNote)
{
    EditPlan extra;
    auto blockAt = [&] (double t) -> const PartBlock*
    {
        for (const auto& b : lanes.parts) if (t >= b.start - 1.0e-6 && t < b.end - 1.0e-6) return &b;
        return nullptr;
    };
    auto mirror = [&] (const NoteAdd& n, std::vector<NoteAdd>& out)
    {
        if (n.pitch < flashFirstNote || n.pitch >= flashFirstNote + kNumFlashes) return;
        const auto* src = blockAt (n.start);
        if (src == nullptr || src->part < 0) return;
        const double from = timeToQN (grid, src->start);
        const double offset = timeToQN (grid, n.start) - from, length = timeToQN (grid, n.end) - timeToQN (grid, n.start);
        for (const auto& b : lanes.parts)
        {
            if (&b == src || b.song != src->song || b.part != src->part) continue;
            const double start = qnToTime (grid, timeToQN (grid, b.start) + offset);
            if (start >= b.end - 1.0e-6) continue;   // this time the part is too short for it
            const double end = std::min (b.end, qnToTime (grid, timeToQN (grid, start) + length));
            out.push_back ({ start, std::max (end, start + 0.005), n.pitch, n.velocity });
        }
    };
    for (const auto& n : plan.remove) mirror (n, extra.remove);
    for (const auto& n : plan.add) mirror (n, extra.add);
    return extra;
}

const std::vector<HitPattern>& hitPatterns()
{
    static const std::vector<HitPattern> patterns {
        { "Every grid step", {} },
        { "1 (the downbeat)", { 0.0 } },
        { "1 and 3", { 0.0, 2.0 } },
        { "Backbeat (2 and 4)", { 1.0, 3.0 } },
        { "Quarters", { 0.0, 1.0, 2.0, 3.0 } },
        { "8ths", { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 } },
        { "Offbeat 8ths (the ands)", { 0.5, 1.5, 2.5, 3.5 } },
        { "16ths", { 0.0, 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0, 2.25, 2.5, 2.75, 3.0, 3.25, 3.5, 3.75 } },
        { "Gallop (1, and-a)", { 0.0, 0.5, 0.75, 1.0, 1.5, 1.75, 2.0, 2.5, 2.75, 3.0, 3.5, 3.75 } },
        { "Push (1, 2-and, 4)", { 0.0, 1.5, 3.0 } },
        { "Dotted 8ths", { 0.0, 0.75, 1.5, 2.25, 3.0, 3.75 } },
    };
    return patterns;
}

std::vector<NoteAdd> patternStroke (const std::vector<GridLine>& grid, const HitPattern& pattern, double t0, double t1, int pitch,
                                    const std::vector<PadHit>& existing, int pad)
{
    if (t1 < t0) std::swap (t0, t1);
    std::vector<NoteAdd> out;
    if (pattern.qn.empty()) return out;
    // from the bar the stroke starts in; a hit counts when it's from the 16th the stroke starts in to its end
    const double from = gridLineAtOrBefore (grid, 0.25, t0) - 1.0e-6;
    double bar = barAtOrBefore (grid, t0);
    for (int guard = 0; guard < 2000 && bar <= t1; ++guard)
    {
        const double barQN = timeToQN (grid, bar);
        const double next = barAfter (grid, bar + 1.0e-4);
        const double barLengthQN = next > bar ? timeToQN (grid, next) - barQN : 4.0;
        for (size_t k = 0; k < pattern.qn.size(); ++k)
        {
            const double q = pattern.qn[k];
            if (q >= barLengthQN - 1.0e-6) continue;
            const double t = qnToTime (grid, barQN + q);
            if (t < from || t > t1 + 1.0e-6) continue;
            if (std::any_of (existing.begin(), existing.end(), [&] (const PadHit& h) { return h.pad == pad && std::abs (h.start - t) < 1.0e-3; }))
                continue;
            const double nextQ = k + 1 < pattern.qn.size() ? pattern.qn[k + 1] : barLengthQN + pattern.qn.front();
            const double len = std::min (1.0, (nextQ - q) * 0.5);
            out.push_back ({ t, qnToTime (grid, barQN + q + len), pitch });
        }
        if (next <= bar) break;
        bar = next;
    }
    return out;
}

std::vector<PadHit> takeToHits (const std::vector<LivePress>& presses, const std::vector<GridLine>& grid, double qn, bool quantize,
                                const std::vector<PadHit>& existing, double from)
{
    std::vector<PadHit> out;
    std::array<double, kNumFlashes> down;
    down.fill (-1.0);
    auto taken = [&] (int pad, double t, double tol)
    {
        for (const auto& h : existing) if (h.pad == pad && std::abs (h.start - t) < tol) return true;
        for (const auto& h : out) if (h.pad == pad && std::abs (h.start - t) < tol) return true;
        return false;
    };
    auto finish = [&] (int pad, double end)
    {
        const double start = down[(size_t) pad];
        down[(size_t) pad] = -1.0;
        if (start < from - 1.0e-6) return;
        if (taken (pad, start, 0.025)) return;   // the item playing back, or pressed twice
        double s = quantize ? snapToGrid (grid, qn, start) : start;
        const double step = nextGridLine (grid, qn, s) - s;
        double e = std::max (end - start + s, s + step * 0.5);
        if (quantize && taken (pad, s, 1.0e-3)) return;
        out.push_back ({ s, e, pad });
    };
    for (const auto& p : presses)
    {
        if (! juce::isPositiveAndBelow (p.pad, kNumFlashes)) continue;
        if (p.on)
        {
            if (down[(size_t) p.pad] >= 0.0) finish (p.pad, p.time);   // on again without an off: close the first
            down[(size_t) p.pad] = p.time;
        }
        else if (down[(size_t) p.pad] >= 0.0)
            finish (p.pad, p.time);
    }
    // still held when the take ended: half a step
    for (int pad = 0; pad < kNumFlashes; ++pad)
        if (down[(size_t) pad] >= 0.0) finish (pad, down[(size_t) pad]);
    std::sort (out.begin(), out.end(), [] (const PadHit& a, const PadHit& b) { return a.start < b.start; });
    return out;
}

juce::String barBeatText (const std::vector<GridLine>& grid, double time)
{
    auto it = std::upper_bound (grid.begin(), grid.end(), time, [] (double t, const GridLine& l) { return t < l.time; });
    if (it == grid.begin()) return "0";
    --it;
    return juce::String (it->bar) + "." + juce::String (it->beat + 1);
}

bool followRegions (std::vector<Song>& songs, const std::vector<TimelineMarker>& markers)
{
    std::vector<const TimelineMarker*> regions;
    for (const auto& m : markers) if (m.region) regions.push_back (&m);
    std::sort (regions.begin(), regions.end(), [] (auto* a, auto* b) { return a->time < b->time; });
    bool changed = false;

    // songs whose region is gone let go of it
    for (auto& song : songs)
        if (song.region >= 0 && std::none_of (regions.begin(), regions.end(), [&] (auto* r) { return r->number == song.region; }))
        {
            song.region = -1;
            song.regionName = {};
            changed = true;
        }

    auto unlinked = [&songs] (auto pred)
    {
        return std::find_if (songs.begin(), songs.end(), [&] (const Song& s) { return s.region < 0 && pred (s); });
    };
    auto startsWithWord = [] (const juce::String& longer, const juce::String& shorter)
    {
        return shorter.length() >= 3 && longer.startsWithIgnoreCase (shorter)
            && (longer.length() == shorter.length() || ! juce::CharacterFunctions::isLetterOrDigit (longer[shorter.length()]));
    };

    for (size_t k = 0; k < regions.size(); ++k)
    {
        const auto* r = regions[k];
        const auto name = r->name.trim();
        auto it = std::find_if (songs.begin(), songs.end(), [&] (const Song& s) { return s.region == r->number; });
        // linked only by its place in the setlist (its name was never the region's), while a song of exactly the
        // region's name is free: that one is the region's (a light show brought over from another set paired its
        // first song with this set's first region)
        if (it != songs.end() && name.isNotEmpty() && ! it->name.trim().equalsIgnoreCase (name) && it->regionName.trim().equalsIgnoreCase (name))
        {
            const auto exact = unlinked ([&] (const Song& s) { return s.name.trim().equalsIgnoreCase (name); });
            if (exact != songs.end())
            {
                it->region = -1;
                it->regionName = {};
                it = exact;
                changed = true;
            }
        }
        if (it == songs.end() && name.isNotEmpty())
        {
            // the first time: the same name, else one name starting the other ("Whispers" / "Whispers in the Void")
            it = unlinked ([&] (const Song& s) { return s.name.trim().equalsIgnoreCase (name); });
            if (it == songs.end())
                it = unlinked ([&] (const Song& s) { return startsWithWord (s.name.trim(), name) || startsWithWord (name, s.name.trim()); });
        }
        // else the song in the same place in the setlist (regions in set order), if it's free
        if (it == songs.end() && k < songs.size() && songs[k].region < 0
            && std::none_of (regions.begin(), regions.end(), [&] (auto* o) { return o != r && o->name.trim().equalsIgnoreCase (songs[k].name.trim()); }))
            it = songs.begin() + (long) k;
        if (it != songs.end() && it->region < 0)
        {
            it->region = r->number;
            it->regionName = name;   // linked: neither name changes
            changed = true;
            continue;
        }
        if (it == songs.end())
        {
            Song song;
            song.name = name.isNotEmpty() ? name : "Song " + juce::String ((int) songs.size() + 1);
            song.region = r->number;
            song.regionName = name;
            songs.push_back (song);
            changed = true;
            continue;
        }
        // renamed in REAPER since: the song follows
        if (name.isNotEmpty() && name != it->regionName)
        {
            if (it->name != name) it->name = name;
            it->regionName = name;
            changed = true;
        }
    }
    return changed;
}

juce::String songNameFromFile (const juce::String& fileOrTake)
{
    auto name = fileOrTake.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    if (name.containsChar ('.') && name.fromLastOccurrenceOf (".", false, false).length() <= 5)
        name = name.upToLastOccurrenceOf (".", false, false);
    return name.replaceCharacter ('_', ' ').trim();
}

std::vector<DrumPick> snapDrumPicks (std::vector<DrumPick> picks, const std::vector<GridLine>& grid, double snapQN, double timeOffset)
{
    if (grid.empty() || snapQN == kSnapOff) return picks;
    if (snapQN > 0.0)
    {
        for (auto& p : picks) p.time = snapToGrid (grid, snapQN, timeOffset + p.time) - timeOffset;
        return picks;
    }
    constexpr double fastGap = 0.4;     // closer than this (quarter notes) to a neighbour: a fast run
    constexpr double aloneGap = 0.9;    // this far or more from both neighbours: a single hit
    std::vector<DrumPick> out;
    for (int k = 0; k < kDrumKinds; ++k)
    {
        std::vector<DrumPick> of;
        for (const auto& p : picks) if ((int) p.kind == k) of.push_back (p);
        std::stable_sort (of.begin(), of.end(), [] (const DrumPick& a, const DrumPick& b) { return a.time < b.time; });
        std::vector<double> qn;
        for (const auto& p : of) qn.push_back (timeToQN (grid, timeOffset + p.time));
        std::vector<DrumPick> snapped;
        for (size_t i = 0; i < of.size(); ++i)
        {
            const double before = i > 0 ? qn[i] - qn[i - 1] : 1.0e9, after = i + 1 < of.size() ? qn[i + 1] - qn[i] : 1.0e9;
            const double t = timeOffset + of[i].time;
            double to;
            if (std::min (before, after) < fastGap)
                to = snapToGrid (grid, 0.25, t);
            else
            {
                to = snapToGrid (grid, 0.5, t);
                if (std::min (before, after) >= aloneGap)
                {
                    const double beat = snapToGrid (grid, 1.0, t);
                    if (std::abs (timeToQN (grid, beat) - qn[i]) <= 0.25 + 1.0e-9) to = beat;
                }
            }
            auto hit = of[i];
            hit.time = to - timeOffset;
            if (! snapped.empty() && std::abs (snapped.back().time - hit.time) < 1.0e-6)
            {
                if (hit.strength > snapped.back().strength) snapped.back().strength = hit.strength;
            }
            else
                snapped.push_back (hit);
        }
        out.insert (out.end(), snapped.begin(), snapped.end());
    }
    std::stable_sort (out.begin(), out.end(), [] (const DrumPick& a, const DrumPick& b) { return a.time < b.time; });
    return out;
}

std::vector<DrumPadHit> assignDrumPads (const std::vector<DrumPick>& picks, const std::array<DrumKindPads, kDrumKinds>& kinds,
                                    const std::vector<double>& segmentStarts, int runMin, int runMax, unsigned seed)
{
    runMin = std::max (1, runMin);
    runMax = std::max (runMin, runMax);
    auto segmentOf = [&] (double t)
    {
        int s = 0;
        for (size_t i = 0; i < segmentStarts.size(); ++i) if (segmentStarts[i] <= t + 1.0e-6) s = (int) i;
        return s;
    };
    std::vector<DrumPadHit> out;
    for (int k = 0; k < kDrumKinds; ++k)
    {
        const auto& pads = kinds[(size_t) k].pads;
        if (pads.empty()) continue;
        std::vector<DrumPick> of;
        for (const auto& p : picks) if ((int) p.kind == k) of.push_back (p);
        std::stable_sort (of.begin(), of.end(), [] (const DrumPick& a, const DrumPick& b) { return a.time < b.time; });
        const auto mode = pads.size() < 2 ? PadMode::Together : kinds[(size_t) k].mode;
        const unsigned n = (unsigned) pads.size();
        int segment = -1;
        unsigned index = 0, left = 0, current = 0, state = 0;
        auto next = [&] { state = state * 1664525u + 1013904223u; return state >> 8; };   // a small generator: the same on every machine
        for (const auto& p : of)
        {
            if (mode != PadMode::Together && segmentOf (p.time) != segment)
            {
                segment = segmentOf (p.time);
                index = 0;
                left = 0;
                const double start = segment < (int) segmentStarts.size() ? segmentStarts[(size_t) segment] : 0.0;
                state = seed * 2654435761u + (unsigned) (long long) std::llround (start * 1000.0) * 40503u + (unsigned) k * 7919u + 12345u;
                for (int i = 0; i < 4; ++i) next();
                current = next() % n;
            }
            auto put = [&] (int pad) { out.push_back ({ p.time, p.kind, p.strength, pad }); };
            if (mode == PadMode::Together)
                for (int pad : pads) put (pad);
            else if (mode == PadMode::Alternate)
                put (pads[index++ % n]);
            else
            {
                if (left == 0)
                {
                    if (index++ > 0) current = (current + 1 + next() % (n - 1)) % n;   // another pad than the last
                    left = (unsigned) runMin + next() % (unsigned) (runMax - runMin + 1);
                }
                put (pads[current]);
                --left;
            }
        }
    }
    std::stable_sort (out.begin(), out.end(), [] (const DrumPadHit& a, const DrumPadHit& b) { return a.time < b.time; });
    return out;
}

std::vector<NoteAdd> drumPicksToNotes (const std::vector<DrumPick>& picks, const std::vector<GridLine>& grid, const DrumFlashSettings& st,
                                       int flash0, double start, double end)
{
    // per pad, in time order: snapped, nudged, thinned out to one per minGap
    std::map<int, std::vector<double>> times;
    auto snappedPicks = snapDrumPicks (picks, grid, st.snapQN, start);
    for (auto& p : snappedPicks) p.time += start;
    std::array<DrumKindPads, kDrumKinds> kinds;
    for (int k = 0; k < kDrumKinds; ++k)
    {
        auto& kp = kinds[(size_t) k];
        auto add = [&] (int pad) { if (pad >= 0 && std::find (kp.pads.begin(), kp.pads.end(), pad) == kp.pads.end()) kp.pads.push_back (pad); };
        add (st.pads[(size_t) k]);
        for (int pad : st.morePads[(size_t) k]) add (pad);
        kp.mode = st.modes[(size_t) k];
    }
    std::vector<double> segments = st.segmentStarts;
    if (segments.empty()) segments.push_back (start);
    for (const auto& p : assignDrumPads (snappedPicks, kinds, segments, st.runMin, st.runMax, st.seed))
    {
        const int pad = p.pad;
        double t = p.time;   // already snapped
        if (t < start - 1.0e-6 || t >= end) continue;
        t = std::max (start, t + st.nudge);   // nudged earlier at the very start: it stays at the start
        times[pad].push_back (t);
    }
    std::vector<NoteAdd> out;
    for (auto& [pad, ts] : times)
    {
        std::sort (ts.begin(), ts.end());
        std::vector<double> kept;
        for (double t : ts)
        {
            if (! kept.empty())
            {
                const double gap = grid.empty() ? st.minGapQN * 0.5 : timeToQN (grid, t) - timeToQN (grid, kept.back());
                if (gap < std::max (st.minGapQN, 1.0e-3) - 1.0e-6) continue;
            }
            kept.push_back (t);
        }
        for (size_t i = 0; i < kept.size(); ++i)
        {
            const double t = kept[i];
            const double qn = grid.empty() ? t * 2.0 : timeToQN (grid, t);
            auto at = [&] (double q) { return grid.empty() ? q * 0.5 : qnToTime (grid, q); };
            double e;
            if (st.lengthQN < 0.0)
                e = std::min (i + 1 < kept.size() ? kept[i + 1] : end, at (qn + 4.0));   // until the next hit, at most a bar
            else
                e = at (qn + st.lengthQN);
            e = std::min (e, end);
            if (i + 1 < kept.size()) e = std::min (e, kept[i + 1] - 0.005);
            if (e - t < 0.02) e = t + 0.02;
            out.push_back ({ t, e, flash0 + pad });
        }
    }
    std::sort (out.begin(), out.end(), [] (const NoteAdd& a, const NoteAdd& b) { return a.start < b.start; });
    return out;
}

//==============================================================================
std::vector<MidiMarkBox> layoutMidiMarks (const std::vector<float>& xs, const std::vector<float>& longWidths,
                                          const std::vector<float>& shortWidths, int rows, float gap)
{
    std::vector<MidiMarkBox> out (xs.size());
    std::vector<float> rowEnd ((size_t) std::max (1, rows), -1.0e9f);
    for (size_t i = 0; i < xs.size(); ++i)
    {
        auto& box = out[i];
        box.x = xs[i];
        const float next = i + 1 < xs.size() ? xs[i + 1] : 1.0e9f;
        const float longW = i < longWidths.size() ? longWidths[i] : 0.0f;
        const float shortW = i < shortWidths.size() ? shortWidths[i] : longW;
        // the long words when they end before the next mark's tick, else the short ones (the next one's words may
        // still go in another row)
        box.shortForm = box.x + longW + gap > next;
        const float w = box.shortForm ? shortW : longW;
        box.labelled = false;
        box.right = box.x;
        for (size_t r = 0; r < rowEnd.size(); ++r)
            if (rowEnd[r] + gap <= box.x)
            {
                box.row = (int) r;
                box.labelled = true;
                box.right = box.x + w;
                rowEnd[r] = box.right;
                break;
            }
    }
    return out;
}

int midiMarkAt (const std::vector<MidiMarkBox>& boxes, float x, int row, float slop)
{
    int best = -1;
    for (int i = 0; i < (int) boxes.size(); ++i)
    {
        const auto& b = boxes[(size_t) i];
        const bool onTick = std::abs (x - b.x) <= slop;
        const bool onWords = b.labelled && (row < 0 || row == b.row) && x >= b.x - slop && x <= b.right;
        if (onTick || onWords) best = i;
    }
    // a tick right under the point beats words that only run over it
    for (int i = 0; i < (int) boxes.size(); ++i)
        if (std::abs (x - boxes[(size_t) i].x) <= 1.5f) best = i;
    return best;
}

} // namespace sl
