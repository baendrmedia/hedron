#include "AppLogic.h"
#include "AudioOverview.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace sl::app
{

//==============================================================================
Role guessRole (const juce::String& name, bool* sure)
{
    const auto n = name.toLowerCase();
    auto has = [&n] (std::initializer_list<const char*> words)
    {
        for (auto* w : words) if (n.contains (w)) return true;
        return false;
    };
    if (sure != nullptr) *sure = true;
    if (has ({ "click", "klick", "metronom" })) return Role::Click;
    if (has ({ "guide", "cue", "count", "ansage", "beep" })) return Role::Cues;
    if (has ({ "sample", "sfx", "fx", "speech", "bell", "atmo", "effect" })) return Role::Samples;
    if (has ({ "original", "reference", "referenz", "mixdown", "master", "album" })) return Role::Original;
    if (sure != nullptr) *sure = has ({ "backing", "playback", "stem" });
    return Role::Song;
}

void guessRoles (std::vector<NewFile>& files, std::vector<bool>& unsure)
{
    unsure.assign (files.size(), false);
    int fallbacks = 0;
    for (size_t i = 0; i < files.size(); ++i)
    {
        bool sure = true;
        const auto role = guessRole (files[i].file.getFileNameWithoutExtension(), &sure);
        if (! files[i].roleGiven) files[i].role = role;
        unsure[i] = ! sure && ! files[i].roleGiven;
        if (unsure[i]) ++fallbacks;
    }
    // one file without a telling name among clicks and guides: that's the backing track
    if (fallbacks == 1) unsure.assign (files.size(), false);
}

juce::String trackKindLabel (const SetTrack& t)
{
    if (t.kind == SetTrack::Kind::Midi) return "MIDI";
    if (t.kind == SetTrack::Kind::Hedron) return "Lights";
    return roleName (t.role);
}

std::vector<TrackOutput> trackOutputs (const ShowSet& set, const SetTrack& t, const OutputLayout& layout)
{
    if (t.kind != SetTrack::Kind::Audio) return {};
    if (! t.ownOutputs) return layout.outputs[(size_t) t.role];
    auto outs = t.outputs;
    if (t.toMaster) outs.insert (outs.begin(), set.masterOutputs.begin(), set.masterOutputs.end());
    return outs;
}

std::vector<SongInfo> songsOf (const ShowSet& set)
{
    std::vector<SongInfo> songs;
    for (size_t i = 0; i < set.markers.size(); ++i)
        if (const auto& m = set.markers[i]; m.region)
            songs.push_back ({ (int) i, m.name.isEmpty() ? "Song " + juce::String (m.number) : m.name, m.time, juce::jmax (m.time, m.end) });
    std::stable_sort (songs.begin(), songs.end(), [] (const SongInfo& a, const SongInfo& b) { return a.start < b.start; });
    return songs;
}

int songAt (const std::vector<SongInfo>& songs, double seconds)
{
    // (kSongStartSnap: after a jump the play head is on a sample, which can be a hair before the region's start)
    return songOwning (songs, seconds);
}

bool notTonight (const ShowSet& set, const SongInfo& song)
{
    if (! juce::isPositiveAndBelow (song.marker, (int) set.markers.size())) return false;
    const auto* o = set.findOptions (set.markers[(size_t) song.marker].number);
    return o != nullptr && o->notTonight;
}

std::vector<bool> songsLeftOut (const ShowSet& set)
{
    std::vector<bool> out;
    for (const auto& sg : songsOf (set)) out.push_back (notTonight (set, sg));
    return out;
}

int songTonight (const ShowSet& set, const std::vector<SongInfo>& songs, int from, int step)
{
    for (int i = from; juce::isPositiveAndBelow (i, (int) songs.size()); i += step < 0 ? -1 : 1)
        if (! notTonight (set, songs[(size_t) i])) return i;
    return -1;
}

juce::String setTotalText (const ShowSet& set, const std::vector<SongInfo>& songs)
{
    int played = 0;
    double total = 0.0;
    for (const auto& sg : songs)
        if (! notTonight (set, sg)) { ++played; total += sg.end - sg.start; }
    const int out = (int) songs.size() - played;
    auto text = juce::String (played) + (played == 1 ? " song" : " songs") + (out > 0 ? " tonight" : "") + ", " + timeText (total);
    if (out > 0) text << "  (" << out << " left out)";
    return text;
}

int songOwning (const std::vector<SongInfo>& songs, double seconds)
{
    int at = -1;
    for (size_t i = 0; i < songs.size(); ++i)
        if (songs[i].start <= seconds + kSongStartSnap) at = (int) i;
    return at;
}

namespace
{
/** The song a spoken cue goes with: the one it starts in, or the next one when it opens that (ShowSet::cueOpens) or
    most of it sounds there. */
/** How a song starts, as a tempo point for its new place (`delta` seconds later): its tempo, its first bar line with
    that bar's signature (barPhase), and whether its tempo glides on (as the old map's point in force there did). */
TempoPoint songHeadPoint (const TempoMap& old, double was, double delta)
{
    constexpr double eps = 1.0e-6;
    const auto& pts = old.points();
    // how the song starts: its tempo, and its first bar line with that bar's signature
    TempoPoint head;
    head.time = was + delta;
    head.bpm = old.bpmAt (was + eps);   // (a tempo marker a hair after the region's start is the song's own)
    old.timeSigAt (was + eps, head.num, head.den);
    head.barPhase = 0.0;
    const double qnAtStart = old.timeToQN (was);
    for (double span : { 30.0, 300.0 })
    {
        const auto grid = old.grid (was - eps, was + span);
        const auto bar = std::find_if (grid.begin(), grid.end(), [] (const GridLine& l) { return l.beat == 0; });
        if (bar == grid.end()) continue;
        int beats = 0;
        for (auto l = bar; l != grid.end() && l->bar == bar->bar; ++l) ++beats;
        const auto after = std::find_if (bar + 1, grid.end(), [] (const GridLine& l) { return l.beat == 0; });
        if (after == grid.end() && span < 100.0) continue;   // the bar isn't whole in this window: look further
        head.barPhase = std::max (0.0, bar->qn - qnAtStart);
        if (bar->beatQN > 0.0) { head.num = juce::jmax (1, beats); head.den = juce::jmax (1, juce::roundToInt (4.0 / bar->beatQN)); }
        break;
    }
    const TempoPoint* inForce = nullptr;   // the old point that says the tempo at the song's start
    for (const auto& p : pts) if (p.time <= was + eps) inForce = &p;
    const TempoPoint* following = inForce != nullptr && inForce + 1 < pts.data() + pts.size() ? inForce + 1 : nullptr;
    head.linear = inForce != nullptr && inForce->linear && following != nullptr;
    return head;
}

int cueSong (const std::vector<SongInfo>& songs, double start, double length)
{
    const int k = songOwning (songs, start);
    if (const int mid = songOwning (songs, start + 0.5 * length); mid != k) return mid;
    if (k + 1 < (int) songs.size() && ShowSet::cueOpens (start, length, songs[(size_t) k + 1].start)) return k + 1;
    return k;
}
}

juce::StringArray soundsLeftBehind (const ShowSet& before, const SongMove& move)
{
    juce::StringArray out;
    const auto songs = songsOf (before);
    const int n = (int) songs.size();
    if (! move.moved || (int) move.order.size() != n) return out;
    std::vector<int> placeNow ((size_t) n, 0);
    for (int p = 0; p < n; ++p) placeNow[(size_t) move.order[(size_t) p]] = p;
    auto check = [&] (const juce::String& track, const juce::String& name, double start, double end)
    {
        const int k = songOwning (songs, start);
        if (k < 0 || k + 1 >= n || end <= songs[(size_t) k + 1].start + 1.0) return;   // (a second of ringing out isn't worth a word)
        const int p = placeNow[(size_t) k];
        if (p + 1 < n && move.order[(size_t) p + 1] == k + 1) return;                  // still followed by the same song
        out.add ("\"" + (name.isNotEmpty() ? name : juce::String ("(no name)")) + "\" on " + track + ": starts in \"" + songs[(size_t) k].name
                 + "\" and runs " + juce::String (end - songs[(size_t) k + 1].start, 1) + " s into \"" + songs[(size_t) k + 1].name + "\"");
    };
    for (const auto& t : before.tracks)
    {
        for (const auto& c : t.clips)
            if (! c.muted && ! (t.role == Role::Cues && cueSong (songs, c.position, c.length) != songOwning (songs, c.position)))   // (a cue that opens the next song goes with it)
                check (t.name, c.name.isNotEmpty() ? c.name : juce::File (c.file).getFileName(), c.position, c.position + c.length);
        for (const auto& it : t.midiItems)
        {
            // an item is as long as its last event: an empty tail doesn't count
            double last = it.start;
            for (const auto& note : it.notes) last = std::max (last, note.start);
            for (const auto& cc : it.ccs) last = std::max (last, cc.time);
            check (t.name, it.name, it.start, std::min (it.end, last));
        }
    }
    return out;
}

SongMove SongMove::inverse() const
{
    SongMove back;
    back.moved = moved;
    back.order.resize (order.size());
    back.shift.resize (shift.size());
    for (size_t p = 0; p < order.size(); ++p)
    {
        back.order[(size_t) order[p]] = (int) p;     // the song now at p goes back to where it was
        back.shift[p] = -shift[(size_t) order[p]];   // (counted by its place before the way back: p)
    }
    return back;
}

SongMove moveSong (ShowSet& set, int from, int to)
{
    SongMove move;
    const auto songs = songsOf (set);
    const int n = (int) songs.size();
    if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to) return move;

    constexpr double eps = 1.0e-6;
    const double inf = std::numeric_limits<double>::infinity();
    auto ownerOf = [&songs] (double t) { return songOwning (songs, t); };

    // What moves is a song with everything up to the next song: its region and the pause after it. The last song has
    // no next one: it goes as far as its region or its last sound or event.
    std::vector<double> block ((size_t) n, 0.0);
    {
        double lastEnd = songs[(size_t) n - 1].end;
        for (const auto& t : set.tracks)
        {
            for (const auto& c : t.clips) if (ownerOf (c.position) == n - 1) lastEnd = std::max (lastEnd, c.position + c.length);
            for (const auto& it : t.midiItems) if (ownerOf (it.start) == n - 1) lastEnd = std::max (lastEnd, it.end);
        }
        for (int k = 0; k < n; ++k)
            block[(size_t) k] = std::max (0.001, (k + 1 < n ? songs[(size_t) k + 1].start : lastEnd) - songs[(size_t) k].start);
    }

    {
        std::vector<int> o;
        for (int i = 0; i < n; ++i) if (i != from) o.push_back (i);
        o.insert (o.begin() + to, from);
        move.order = o;
    }
    std::vector<double> starts ((size_t) n);
    starts[0] = songs[0].start;
    for (int p = 1; p < n; ++p) starts[(size_t) p] = starts[(size_t) p - 1] + block[(size_t) move.order[(size_t) p - 1]];
    move.shift.assign ((size_t) n, 0.0);
    for (int p = 0; p < n; ++p) move.shift[(size_t) move.order[(size_t) p]] = starts[(size_t) p] - songs[(size_t) move.order[(size_t) p]].start;

    // the tempo map: as it was up to the first place that changed; from there each song brings its own
    {
        const TempoMap old = set.tempo;
        const auto& pts = old.points();
        const int first = std::min (from, to);
        std::vector<TempoPoint> out;
        for (const auto& p : pts) if (p.time < songs[(size_t) first].start - eps) out.push_back (p);
        if (! out.empty() && out.back().linear)
        {
            // a gradual change running into the first song that moves: it stops there, at the tempo it had reached
            TempoPoint stop;
            stop.time = songs[(size_t) first].start - eps;
            stop.bpm = old.bpmAt (stop.time);
            if (stop.time > out.back().time + eps) out.push_back (stop);
            else out.back().linear = false;
        }

        for (int place = first; place < n; ++place)
        {
            const int k = move.order[(size_t) place];
            const double was = songs[(size_t) k].start, delta = move.shift[(size_t) k];
            const double oldEnd = k + 1 < n ? songs[(size_t) k + 1].start : inf;       // where its part of the map ended
            const double newEnd = place + 1 < n ? starts[(size_t) place + 1] : inf;   // where the next song starts now
            const double keepUntil = std::min (oldEnd, newEnd - delta);              // (in the old map's time)

            TempoPoint head = songHeadPoint (old, was, delta);
            out.push_back (head);

            // its own tempo and signature changes, as far as the song goes in its new place
            for (const auto& p : pts)
                if (p.time > was + eps && p.time < keepUntil - eps)
                {
                    auto moved = p;
                    moved.time += delta;
                    out.push_back (moved);
                }
            // a gradual change that ran on past the song ends where the song's part of the map ends, at the tempo
            // it had reached there (else it would glide on to the next song's tempo)
            if (out.back().linear && keepUntil < inf)
            {
                TempoPoint stop;
                stop.time = keepUntil + delta - eps;
                stop.bpm = old.bpmAt (keepUntil - eps);
                if (stop.time > out.back().time + eps) out.push_back (stop);
                else out.back().linear = false;
            }
        }
        set.tempo.set (std::move (out));
    }

    // everything that starts in a song goes with it
    auto shiftOf = [&] (double t) { const int k = ownerOf (t); return k >= 0 ? move.shift[(size_t) k] : 0.0; };
    for (auto& t : set.tracks)
    {
        for (auto& c : t.clips)
        {
            // a spoken cue that starts at the end of a song and runs into the next one announces the next one: it
            // goes with the song it opens (the same rule as where a song begins, ShowSet::songEntry)
            const int owner = t.role == Role::Cues ? cueSong (songs, c.position, c.length) : ownerOf (c.position);
            c.position += owner >= 0 ? move.shift[(size_t) owner] : 0.0;
            if (c.position < 0.0)
            {
                // it started a hair before its song, and the song is the set's first now: nothing lies before 0
                c.offset += -c.position * c.rate;
                c.length = std::max (0.0, c.length + c.position);
                c.position = 0.0;
            }
        }
        for (auto& it : t.midiItems)
        {
            const double d = shiftOf (it.start);
            if (d == 0.0) continue;
            it.start = std::max (0.0, it.start + d);
            it.end = std::max (it.start, it.end + d);
            for (auto& note : it.notes) { note.start = std::max (0.0, note.start + d); note.end = std::max (note.start, note.end + d); }
            for (auto& cc : it.ccs) cc.time = std::max (0.0, cc.time + d);
        }
        std::stable_sort (t.clips.begin(), t.clips.end(), [] (const AudioClip& a, const AudioClip& b) { return a.position < b.position; });
        std::stable_sort (t.midiItems.begin(), t.midiItems.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
    }
    std::vector<int> numbers;
    for (const auto& sg : songs) numbers.push_back (set.markers[(size_t) sg.marker].number);
    std::vector<bool> isSong (set.markers.size(), false);
    for (const auto& sg : songs) isSong[(size_t) sg.marker] = true;
    for (size_t i = 0; i < set.markers.size(); ++i)
    {
        if (isSong[i]) continue;
        auto& m = set.markers[i];
        const double d = shiftOf (m.time);
        m.time = std::max (0.0, m.time + d);
        m.end = std::max (0.0, m.end + d);
    }
    for (auto& c : set.countIns) c.time = std::max (0.0, c.time + shiftOf (c.time));
    std::stable_sort (set.countIns.begin(), set.countIns.end(), [] (const CountIn& a, const CountIn& b) { return a.time < b.time; });
    for (auto& w : set.spokenWords) w.time = std::max (0.0, w.time + shiftOf (w.time));
    std::stable_sort (set.spokenWords.begin(), set.spokenWords.end(), [] (const SpokenWord& a, const SpokenWord& b) { return a.time < b.time; });
    for (int p = 0; p < n; ++p)
    {
        const int k = move.order[(size_t) p];
        auto& m = set.markers[(size_t) songs[(size_t) k].marker];
        m.time += move.shift[(size_t) k];
        m.end += move.shift[(size_t) k];
        m.number = numbers[(size_t) p];   // the numbers stay with the places
    }
    // a song's own options (wait or go on, count-in) go with the song, not the place: renumber them the same way
    {
        std::vector<std::pair<int, int>> renumber;   // old number, new number
        for (int p = 0; p < n; ++p) renumber.push_back ({ numbers[(size_t) move.order[(size_t) p]], numbers[(size_t) p] });
        for (auto& o : set.songOptions)
            for (const auto& [from, to] : renumber)
                if (o.region == from) { o.region = to; break; }
    }
    move.moved = true;
    return move;
}

std::vector<int> moveShowSongs (std::vector<Song>& songs, const std::vector<int>& regionNumbers, const SongMove& move)
{
    const size_t n = move.order.size();
    if (! move.moved || regionNumbers.size() != n) return {};
    // each place's song in the setlist, by its region's number; -1: the setlist has none for that region (it was
    // taken out on the Show tab). Two songs for one region: which is meant isn't ours to say
    std::vector<int> slot (n, -1);
    std::vector<int> places;   // the setlist's entries these songs sit in, in the set's order
    for (size_t p = 0; p < n; ++p)
    {
        for (size_t i = 0; i < songs.size(); ++i)
            if (songs[i].region == regionNumbers[p])
            {
                if (slot[p] >= 0) return {};
                slot[p] = (int) i;
            }
        if (slot[p] >= 0) places.push_back (slot[p]);
    }
    if (places.empty()) return {};
    std::vector<int> map (songs.size());
    for (size_t i = 0; i < songs.size(); ++i) map[i] = (int) i;
    const auto before = songs;
    size_t next = 0;
    for (size_t p = 0; p < n; ++p)
    {
        const int was = move.order[p];
        if (slot[(size_t) was] < 0) continue;   // the region that comes here has no song in the setlist
        const int to = places[next++];          // the songs that are there take those entries in the new order
        auto song = before[(size_t) slot[(size_t) was]];
        song.region = regionNumbers[p];
        for (auto& part : song.parts)
            if (part.seconds >= 0.0 && move.shift[(size_t) was] != 0.0) part.seconds = std::max (0.0, part.seconds + move.shift[(size_t) was]);
        songs[(size_t) to] = std::move (song);
        map[(size_t) slot[(size_t) was]] = to;
    }
    return map;
}

void remapSongSelects (ShowSet& set, int songCC, const std::vector<int>& newIndexByOld, bool programs)
{
    if (newIndexByOld.empty()) return;
    for (auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Hedron) continue;
        for (auto& item : t.midiItems)
            for (auto& cc : item.ccs)
            {
                if (songCC >= 0 && cc.status == 0xB0 && cc.number == songCC && juce::isPositiveAndBelow (cc.value, (int) newIndexByOld.size()))
                    cc.value = newIndexByOld[(size_t) cc.value];
                else if (programs && cc.status == 0xC0 && juce::isPositiveAndBelow (cc.number, (int) newIndexByOld.size()))
                    cc.number = newIndexByOld[(size_t) cc.number];
            }
    }
}

namespace
{
constexpr double kPutGap = 4.0;   // seconds of quiet between the set's last sound and a song put at its end

/** The song at place `song` moved to the end of the set, with the show's setlist following (as the Set tab's move
    does). Returns the songs as they are then. */
std::vector<SongInfo> toTheEnd (ShowSet& set, Show& show, int song)
{
    auto songs = songsOf (set);
    const int n = (int) songs.size();
    if (! juce::isPositiveAndBelow (song, n) || song == n - 1) return songs;
    std::vector<int> numbers;
    for (const auto& sg : songs) numbers.push_back (set.markers[(size_t) sg.marker].number);
    const auto move = moveSong (set, song, n - 1);
    const auto map = moveShowSongs (show.songs, numbers, move);
    remapSongSelects (set, show.midiIn.songCC, map, show.midiIn.notesSelectParts);
    return songsOf (set);
}

/** What belongs to the last song of a set (everything from its start on, and a spoken cue that opens it). */
struct LastSong
{
    const std::vector<SongInfo>& songs;
    int last;
    bool clip (const SetTrack& t, const AudioClip& c) const
    {
        return (t.role == Role::Cues ? cueSong (songs, c.position, c.length) : songOwning (songs, c.position)) == last;
    }
    bool at (double t) const { return songOwning (songs, t) == last; }
};

/** The index in the show's setlist of the song for a region number, -1 if none. */
int showSongFor (const Show& show, int region)
{
    for (size_t i = 0; i < show.songs.size(); ++i) if (show.songs[i].region == region) return (int) i;
    return -1;
}

/** Hedron's track says which song its part changes belong to: all of an item's say this one (see remapSongSelects). */
void setSongSelects (TimelineItem& item, const MidiInSettings& midiIn, int value)
{
    for (auto& cc : item.ccs)
    {
        if (midiIn.songCC >= 0 && cc.status == 0xB0 && cc.number == midiIn.songCC) cc.value = value;
        else if (midiIn.notesSelectParts && cc.status == 0xC0) cc.number = value;
    }
}
}

ShowSet songAlone (const ShowSet& from, const Show& fromShow, int song)
{
    ShowSet out;
    out.file = from.file;
    out.tracks.clear();
    auto set = from;
    Show show = fromShow;
    followRegions (show.songs, set.markers);
    const auto songs = toTheEnd (set, show, song);
    const int n = (int) songs.size(), last = n - 1;
    if (! juce::isPositiveAndBelow (song, n)) return out;
    const LastSong owns { songs, last };
    const auto& region = set.markers[(size_t) songs[(size_t) last].marker];
    const double start = region.time;

    // where the song's things begin: at its region, or earlier (a spoken cue that opens it)
    double first = start;
    for (const auto& t : set.tracks)
    {
        for (const auto& c : t.clips) if (owns.clip (t, c)) first = std::min (first, c.position);
        for (const auto& it : t.midiItems) if (owns.at (it.start)) first = std::min (first, it.start);
    }
    first = std::max (0.0, first);
    const double d = -first;

    // the tracks with something in it, and Hedron's
    for (const auto& t : set.tracks)
    {
        auto copy = t;
        copy.clips.clear();
        copy.midiItems.clear();
        for (auto c : t.clips)
            if (owns.clip (t, c)) { c.position += d; copy.clips.push_back (c); }
        for (auto it : t.midiItems)
            if (owns.at (it.start))
            {
                it.start += d; it.end += d;
                for (auto& note : it.notes) { note.start += d; note.end += d; }
                for (auto& cc : it.ccs) cc.time += d;
                if (t.kind == SetTrack::Kind::Hedron) setSongSelects (it, show.midiIn, 0);
                copy.midiItems.push_back (it);
            }
        if (! copy.clips.empty() || ! copy.midiItems.empty() || t.kind == SetTrack::Kind::Hedron) out.tracks.push_back (std::move (copy));
    }
    if (out.hedronTrack() < 0) out.tracks.insert (out.tracks.begin(), emptySet().tracks.front());

    // its region (number 1) and the markers in it
    {
        auto r = region;
        r.time += d; r.end += d; r.number = 1;
        out.markers.push_back (r);
        int number = 1;
        for (const auto& m : set.markers)
            if (! m.region && owns.at (m.time))
            {
                auto copy = m;
                copy.time += d; copy.end += d; copy.number = number++;
                out.markers.push_back (copy);
            }
    }

    // its tempo: how it starts (its bars from its region on), and its own changes
    {
        const auto head = songHeadPoint (set.tempo, start, d);
        std::vector<TempoPoint> pts;
        if (head.time > 1.0e-9)
        {
            TempoPoint lead = head;   // (before the region: the song's tempo, counted from 0)
            lead.time = 0.0; lead.barPhase = -1.0; lead.linear = false;
            pts.push_back (lead);
        }
        pts.push_back (head);
        for (const auto& p : set.tempo.points())
            if (p.time > start + 1.0e-6) { auto q = p; q.time += d; pts.push_back (q); }
        out.tempo.set (std::move (pts));
    }

    for (auto c : set.countIns) if (owns.at (c.time)) { c.time += d; out.countIns.push_back (c); }
    for (auto w : set.spokenWords) if (owns.at (w.time)) { w.time += d; out.spokenWords.push_back (w); }
    if (const auto* o = set.findOptions (region.number)) { auto copy = *o; copy.region = 1; out.songOptions.push_back (copy); }

    // the light show: this song only, and only the My looks it uses (the rig, the factory looks, the pads and the
    // pictures are the set's: a show of its own holds just that)
    {
        Show light;
        light.midiIn.songCC = show.midiIn.songCC;
        light.midiIn.notesSelectParts = show.midiIn.notesSelectParts;
        for (int i = kNumPresets; i < kAllPresets && i < (int) show.presets.size() && i < (int) light.presets.size(); ++i)
            light.presets[(size_t) i] = show.presets[(size_t) i];
        light.handLooks = show.handLooks;
        const int k = showSongFor (show, region.number);
        light.songs.clear();
        if (k >= 0)
        {
            auto sg = show.songs[(size_t) k];
            sg.region = 1;
            for (auto& part : sg.parts) if (part.seconds >= 0.0) part.seconds = std::max (0.0, part.seconds + d);
            light.songs.push_back (sg);
        }
        std::vector<bool> used ((size_t) kAllPresets, false);
        for (const auto& sg : light.songs) for (const auto& part : sg.parts) if (juce::isPositiveAndBelow (part.preset, kAllPresets)) used[(size_t) part.preset] = true;
        for (int i = kNumPresets; i < kAllPresets && i < (int) light.presets.size(); ++i) if (! used[(size_t) i]) light.presets[(size_t) i].clear();
        light.handLooks.erase (std::remove_if (light.handLooks.begin(), light.handLooks.end(), [&used] (const HandLook& h)
                                               { return ! juce::isPositiveAndBelow (h.spec.index, kAllPresets) || ! used[(size_t) h.spec.index]; }),
                               light.handLooks.end());
        out.show = juce::JSON::toString (light.toVar(), true);
    }
    return out;
}

int putSong (ShowSet& set, Show& show, const ShowSet& alone, int place, juce::StringArray* notes)
{
    const auto theirs = songsOf (alone);
    if (theirs.empty()) return -1;
    const auto& region = alone.markers[(size_t) theirs[0].marker];
    followRegions (show.songs, set.markers);
    const auto songs = songsOf (set);
    const int n = (int) songs.size();

    // at the end of the set, after a pause (a set with nothing in it: from its start)
    const double end = set.length();
    const double d = end > 0.0 ? end + kPutGap : 0.0;

    int number = 0, markerNumber = 0;
    for (const auto& m : set.markers) (m.region ? number : markerNumber) = std::max (m.region ? number : markerNumber, m.number);
    ++number;

    // the light show's song and the My looks it uses (read first: its index goes onto Hedron's track)
    Show light;
    juce::String error;
    const bool hasLight = alone.show.isNotEmpty() && Show::fromVar (juce::JSON::parse (alone.show), light, error);
    int showIndex = -1;
    if (hasLight && ! light.songs.empty())
    {
        auto sg = light.songs.front();
        std::map<int, int> slotOf;   // their My looks slot -> ours
        for (auto& part : sg.parts)
        {
            if (! isUserPreset (part.preset) || part.preset >= (int) light.presets.size() || part.preset >= (int) show.presets.size()) continue;
            if (auto it = slotOf.find (part.preset); it != slotOf.end()) { part.preset = it->second; continue; }
            const auto& look = light.presets[(size_t) part.preset];
            int to = -1;
            if (samePreset (show.presets[(size_t) part.preset], look)) to = part.preset;
            for (int i = kNumPresets; to < 0 && i < (int) show.presets.size(); ++i) if (samePreset (show.presets[(size_t) i], look)) to = i;
            for (int i = kNumPresets; to < 0 && i < (int) show.presets.size(); ++i) if (show.presets[(size_t) i].isEmpty()) to = i;
            if (to < 0)
            {
                if (notes != nullptr) notes->add ("My looks are full: \"" + look.name + "\" (part \"" + part.label + "\") uses the look that's in its slot here.");
                to = part.preset;
            }
            else if (! samePreset (show.presets[(size_t) to], look))
            {
                show.presets[(size_t) to] = look;
                for (const auto& h : light.handLooks)
                    if (h.spec.index == part.preset)
                    {
                        auto copy = h;
                        copy.spec.index = to;
                        show.handLooks.erase (std::remove_if (show.handLooks.begin(), show.handLooks.end(), [to] (const HandLook& x) { return x.spec.index == to; }), show.handLooks.end());
                        show.handLooks.push_back (copy);
                    }
            }
            slotOf[part.preset] = to;
            part.preset = to;
        }
        sg.region = number;
        sg.regionName = region.name;
        for (auto& part : sg.parts) if (part.seconds >= 0.0) part.seconds += d;
        show.songs.push_back (sg);
        showIndex = (int) show.songs.size() - 1;
    }

    // the tracks: onto this set's of the same name and kind, made when missing
    for (const auto& t : alone.tracks)
    {
        int to = -1;
        if (t.kind == SetTrack::Kind::Hedron) to = set.hedronTrack();
        for (size_t i = 0; to < 0 && i < set.tracks.size(); ++i)
            if (set.tracks[i].kind == t.kind && set.tracks[i].name.trim().equalsIgnoreCase (t.name.trim())) to = (int) i;
        if (to < 0)
        {
            if (t.clips.empty() && t.midiItems.empty()) continue;
            auto copy = t;
            copy.clips.clear();
            copy.midiItems.clear();
            set.tracks.push_back (copy);
            to = (int) set.tracks.size() - 1;
        }
        auto& into = set.tracks[(size_t) to];
        for (auto c : t.clips)
        {
            c.position += d;
            // (from this set's own shelf, or neither set saved yet: the path stays as it is)
            if (alone.file != set.file && ! (alone.file == juce::File() && ! juce::File::isAbsolutePath (c.file)))
                c.file = storedPath (set, alone.resolve (c.file));
            into.clips.push_back (c);
        }
        for (auto it : t.midiItems)
        {
            it.start += d; it.end += d;
            for (auto& note : it.notes) { note.start += d; note.end += d; }
            for (auto& cc : it.ccs) cc.time += d;
            if (t.kind == SetTrack::Kind::Hedron) setSongSelects (it, show.midiIn, juce::jmax (0, showIndex));
            into.midiItems.push_back (it);
        }
        std::stable_sort (into.clips.begin(), into.clips.end(), [] (const AudioClip& a, const AudioClip& b) { return a.position < b.position; });
        std::stable_sort (into.midiItems.begin(), into.midiItems.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
    }

    for (const auto& m : alone.markers)
    {
        auto copy = m;
        copy.time += d; copy.end += d;
        copy.number = m.region ? (&m == &region ? number : ++number) : ++markerNumber;
        set.markers.push_back (copy);
    }
    std::stable_sort (set.markers.begin(), set.markers.end(), [] (const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });

    // its tempo after what's there (a set with nothing in it: the song's alone)
    {
        std::vector<TempoPoint> pts;
        if (d > 0.0) for (const auto& p : set.tempo.points()) if (p.time < d - 1.0e-6) pts.push_back (p);
        if (! pts.empty() && pts.back().linear) pts.back().linear = false;   // (a glide stops before the song)
        for (auto p : alone.tempo.points()) { p.time += d; pts.push_back (p); }
        set.tempo.set (std::move (pts));
    }
    for (auto c : alone.countIns) { c.time += d; set.countIns.push_back (c); }
    std::stable_sort (set.countIns.begin(), set.countIns.end(), [] (const CountIn& a, const CountIn& b) { return a.time < b.time; });
    for (auto w : alone.spokenWords) { w.time += d; set.spokenWords.push_back (w); }
    std::stable_sort (set.spokenWords.begin(), set.spokenWords.end(), [] (const SpokenWord& a, const SpokenWord& b) { return a.time < b.time; });
    if (const auto* o = alone.findOptions (region.number)) { auto copy = *o; copy.region = number; set.songOptions.push_back (copy); }

    // then to its place
    const int at = juce::jlimit (0, n, place);
    if (at < n)
    {
        std::vector<int> numbers;
        for (const auto& sg : songsOf (set)) numbers.push_back (set.markers[(size_t) sg.marker].number);
        const auto move = moveSong (set, n, at);
        const auto map = moveShowSongs (show.songs, numbers, move);
        remapSongSelects (set, show.midiIn.songCC, map, show.midiIn.notesSelectParts);
    }
    return at;
}

void takeOutSong (ShowSet& set, Show& show, int song)
{
    followRegions (show.songs, set.markers);
    const auto songs = toTheEnd (set, show, song);
    const int n = (int) songs.size(), last = n - 1;
    if (! juce::isPositiveAndBelow (song, n)) return;
    const LastSong owns { songs, last };
    const auto region = set.markers[(size_t) songs[(size_t) last].marker];
    const double start = region.time;

    for (auto& t : set.tracks)
    {
        t.clips.erase (std::remove_if (t.clips.begin(), t.clips.end(), [&] (const AudioClip& c) { return owns.clip (t, c); }), t.clips.end());
        t.midiItems.erase (std::remove_if (t.midiItems.begin(), t.midiItems.end(), [&] (const TimelineItem& it) { return owns.at (it.start); }), t.midiItems.end());
    }
    set.markers.erase (std::remove_if (set.markers.begin(), set.markers.end(), [&] (const TimelineMarker& m)
                                       { return m.region ? m.number == region.number : owns.at (m.time); }), set.markers.end());
    set.countIns.erase (std::remove_if (set.countIns.begin(), set.countIns.end(), [&] (const CountIn& c) { return owns.at (c.time); }), set.countIns.end());
    set.spokenWords.erase (std::remove_if (set.spokenWords.begin(), set.spokenWords.end(), [&] (const SpokenWord& w) { return owns.at (w.time); }), set.spokenWords.end());
    set.songOptions.erase (std::remove_if (set.songOptions.begin(), set.songOptions.end(), [&] (const SongOptions& o) { return o.region == region.number; }), set.songOptions.end());
    {
        std::vector<TempoPoint> pts;
        for (const auto& p : set.tempo.points()) if (p.time < start - 1.0e-6) pts.push_back (p);
        if (! pts.empty() && pts.back().linear) pts.back().linear = false;
        if (pts.empty()) pts.push_back (set.tempo.points().front());
        set.tempo.set (std::move (pts));
    }

    // its song in the setlist goes; the part changes of the songs after it name them one lower
    if (const int k = showSongFor (show, region.number); k >= 0)
    {
        show.songs.erase (show.songs.begin() + k);
        std::vector<int> map;
        for (int i = 0; i <= (int) show.songs.size(); ++i) map.push_back (i < k ? i : juce::jmax (0, i - 1));
        remapSongSelects (set, show.midiIn.songCC, map, show.midiIn.notesSelectParts);
    }
}

std::vector<int> tracksInSong (const ShowSet& set, const SongInfo& song)
{
    std::vector<int> out;
    for (size_t i = 0; i < set.tracks.size(); ++i)
    {
        const auto& t = set.tracks[i];
        bool in = false;
        for (const auto& c : t.clips) in = in || (c.position < song.end && c.position + c.length > song.start);
        for (const auto& m : t.midiItems) in = in || (m.start < song.end && m.end > song.start);
        if (in) out.push_back ((int) i);
    }
    return out;
}

juce::String timeText (double seconds)
{
    const int s = (int) std::floor (juce::jmax (0.0, seconds));
    const int h = s / 3600, m = (s / 60) % 60, sec = s % 60;
    if (h > 0) return juce::String (h) + ":" + juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (sec).paddedLeft ('0', 2);
    return juce::String (m) + ":" + juce::String (sec).paddedLeft ('0', 2);
}

juce::String barText (const TempoMap& tempo, double from, double seconds)
{
    if (seconds < from - 1.0e-6) return "-";
    int bar0 = 1;
    for (const auto& l : tempo.grid (from - 1.0e-6, from + 30.0))
        if (l.beat == 0) { bar0 = l.bar; break; }
    for (double back : { 8.0, 60.0 })
    {
        const auto g = tempo.grid (juce::jmax (0.0, seconds - back), seconds + 1.0e-6);
        if (g.empty()) continue;
        const auto& l = g.back();
        if (l.bar < bar0) return "-";
        return juce::String (l.bar - bar0 + 1) + "." + juce::String (l.beat + 1);
    }
    return "-";
}

juce::String gainText (float gain)
{
    if (gain <= 0.0005f) return "off";
    const double db = 20.0 * std::log10 ((double) gain);
    if (std::abs (db) < 0.05) return "0 dB";
    return (db > 0 ? "+" : "") + juce::String (db, 1) + " dB";
}

juce::String storedPath (const ShowSet& set, const juce::File& f)
{
    if (set.file != juce::File())
    {
        const auto folder = set.file.getParentDirectory();
        if (f.isAChildOf (folder)) return f.getRelativePathFrom (folder).replaceCharacter ('\\', '/');
    }
    return f.getFullPathName();
}

void moveSetTo (ShowSet& set, const juce::File& newFile)
{
    ShowSet moved;
    moved.file = newFile;
    auto path = [&] (const juce::String& p) { return p.isEmpty() ? p : storedPath (moved, set.resolve (p)); };
    const bool hadFile = set.file != juce::File();
    {
        for (auto& t : set.tracks)
            for (auto& c : t.clips)
                if (hadFile || juce::File::isAbsolutePath (c.file)) c.file = path (c.file);
        for (auto& p : set.samplePads)
            if (hadFile || juce::File::isAbsolutePath (p.file)) p.file = path (p.file);
        for (auto& d : set.drums)
            if (hadFile || juce::File::isAbsolutePath (d.file)) d.file = path (d.file);
        if (set.cues.folder.isNotEmpty() && (hadFile || juce::File::isAbsolutePath (set.cues.folder))) set.cues.folder = path (set.cues.folder);
        for (auto& song : set.shelf)
        {
            for (auto& t : song.tracks)
                for (auto& c : t.clips)
                    if (hadFile || juce::File::isAbsolutePath (c.file)) c.file = path (c.file);
            song.file = newFile;
        }
    }
    set.file = newFile;
}

ShowSet emptySet()
{
    ShowSet s;
    SetTrack hedron;
    hedron.name = "Hedron";
    hedron.kind = SetTrack::Kind::Hedron;
    s.tracks.push_back (hedron);
    return s;
}

namespace
{
/** Quarter notes from a time to the first bar line at or after it. */
double barPhaseAt (const TempoMap& tempo, double t)
{
    const double qn = tempo.timeToQN (t);
    for (double span : { 30.0, 300.0 })
        for (const auto& l : tempo.grid (t - 1.0e-6, t + span))
            if (l.beat == 0) return std::max (0.0, l.qn - qn);
    return 0.0;
}

/** A file as a clip on the audio track of its role that is free from `from` to `to` (a new track if none is). */
void placeFile (ShowSet& set, const NewFile& f, Role role, double at, double from, double to)
{
    SetTrack* track = nullptr;
    for (auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.role != role || t.ownOutputs) continue;
        bool free = true;
        for (const auto& c : t.clips) free = free && ! (c.position < to && c.position + c.length > from);
        if (free) { track = &t; break; }
    }
    if (track == nullptr)
    {
        int same = 0;
        for (const auto& t : set.tracks) if (t.kind == SetTrack::Kind::Audio && t.role == role) ++same;
        SetTrack t;
        t.name = juce::String (roleName (role)) + (same > 0 ? " " + juce::String (same + 1) : juce::String());
        t.role = role;
        set.tracks.push_back (t);
        track = &set.tracks.back();
    }
    AudioClip c;
    c.file = storedPath (set, f.file);
    c.name = f.file.getFileNameWithoutExtension();
    c.position = at;
    c.offset = juce::jlimit (0.0, juce::jmax (0.0, f.length - 0.01), f.skip);
    c.length = juce::jmax (0.0, f.length - c.offset);
    track->clips.push_back (c);
    std::stable_sort (track->clips.begin(), track->clips.end(), [] (const AudioClip& x, const AudioClip& y) { return x.position < y.position; });
}

Role roleOf (const NewFile& f) { return f.roleGiven ? f.role : guessRole (f.file.getFileNameWithoutExtension()); }
}

double addSong (ShowSet& set, const juce::String& name, const std::vector<NewFile>& files, double gap, const NewSong* how)
{
    const double after = set.length() > 0.0 ? set.length() + gap : 0.0;
    double start = after, songStart = -1.0;
    if (how != nullptr)
    {
        // the song brings its own tempo: its bars start with it, the count-in is so many of them
        const int num = juce::jlimit (1, 32, how->num), den = juce::jlimit (1, 32, how->den);
        const double bpm = juce::jlimit (20.0, 400.0, how->bpm);
        auto pts = set.tempo.points();
        if (after > 0.0 && ! pts.empty() && pts.back().linear) pts.back().linear = false;
        pts.erase (std::remove_if (pts.begin(), pts.end(), [start] (const TempoPoint& p) { return p.time >= start - 1.0e-6; }), pts.end());
        TempoPoint p;
        p.time = start;
        p.bpm = bpm;
        p.num = num;
        p.den = den;
        p.barPhase = 0.0;
        pts.push_back (p);
        set.tempo.set (std::move (pts));
        songStart = start + juce::jlimit (0, 16, how->countInBars) * (num * 4.0 / den) * 60.0 / bpm;
    }
    else
    {
        // on a bar line after the last song, the files two bars later: room for the count-in
        const auto grid = set.tempo.grid (after - 1.0e-6, after + 60.0);
        int bars = 0;
        bool haveStart = false;
        for (const auto& l : grid)
        {
            if (l.beat != 0) continue;
            if (! haveStart) { start = l.time; haveStart = true; continue; }
            if (++bars == 2) { songStart = l.time; break; }
        }
        if (songStart < 0.0) songStart = start + 4.0;
    }

    double longest = 0.0;
    for (const auto& f : files) longest = juce::jmax (longest, f.length - juce::jmax (0.0, f.skip));
    const double end = songStart + juce::jmax (1.0, longest);

    for (const auto& f : files) placeFile (set, f, roleOf (f), songStart, start, end);

    TimelineMarker m;
    m.region = true;
    m.time = start;
    m.end = end;
    m.name = name;
    for (const auto& other : set.markers) if (other.region) m.number = juce::jmax (m.number, other.number);
    ++m.number;
    set.markers.push_back (m);
    if (how != nullptr) set.optionsFor (m.number).countInBars = juce::jlimit (0, 16, how->countInBars);
    return start;
}

double commonSkip (const std::vector<double>& silence)
{
    if (silence.empty()) return 0.0;
    double least = 1.0e12;
    for (double s : silence) { if (s < 0.0) return 0.0; least = std::min (least, s); }
    return least >= kAutoSkipMin ? least : 0.0;
}

double songSoundStart (const ShowSet& set, const SongInfo& song)
{
    double first = -1.0, any = -1.0;
    for (const auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio) continue;
        const bool sound = t.role != Role::Click && t.role != Role::Cues;
        for (const auto& c : t.clips)
        {
            if (c.position < song.start - 1.0e-6 || c.position >= song.end) continue;
            if (any < 0.0 || c.position < any) any = c.position;
            if (sound && (first < 0.0 || c.position < first)) first = c.position;
        }
    }
    return first >= 0.0 ? first : any;
}

void addFilesToSong (ShowSet& set, int song, const std::vector<NewFile>& files)
{
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return;
    const auto sg = songs[(size_t) song];
    const double sound = songSoundStart (set, sg);
    const double at = sound >= 0.0 ? sound : sg.start;
    for (const auto& f : files)
    {
        placeFile (set, f, roleOf (f), at, sg.start, juce::jmax (sg.end, at + f.length));
        // a longer file makes the song longer, as far as the next song lets it
        auto& m = set.markers[(size_t) sg.marker];
        const double room = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : std::numeric_limits<double>::infinity();
        m.end = juce::jmax (m.end, juce::jmin (room, at + f.length));
    }
}

bool addFileToTrack (ShowSet& set, int track, int song, const NewFile& f)
{
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (track, (int) set.tracks.size()) || ! juce::isPositiveAndBelow (song, (int) songs.size())) return false;
    auto& t = set.tracks[(size_t) track];
    if (t.kind != SetTrack::Kind::Audio) return false;
    const auto sg = songs[(size_t) song];
    const double sound = songSoundStart (set, sg);
    AudioClip c;
    c.file = storedPath (set, f.file);
    c.name = f.file.getFileNameWithoutExtension();
    c.position = sound >= 0.0 ? sound : sg.start;
    c.length = juce::jmax (0.0, f.length);
    t.clips.push_back (c);
    std::stable_sort (t.clips.begin(), t.clips.end(), [] (const AudioClip& x, const AudioClip& y) { return x.position < y.position; });
    auto& m = set.markers[(size_t) sg.marker];
    const double room = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : std::numeric_limits<double>::infinity();
    m.end = juce::jmax (m.end, juce::jmin (room, c.position + c.length));
    return true;
}

std::vector<int> midiTimingSteps (int current)
{
    std::vector<int> steps { 200, 150, 100, 80, 67, 60, 50, 40, 30, 20, 10, 5, 0, -5, -10, -20, -30, -50, -100 };
    if (std::find (steps.begin(), steps.end(), current) == steps.end())
    {
        steps.push_back (current);
        std::sort (steps.begin(), steps.end(), std::greater<int>());
    }
    return steps;
}

juce::String aboutText (int build)
{
    juce::String t;
    t << (build > 0 ? "Build " + juce::String (build) : juce::String ("A build made on this computer")) << "\n\n"
      << "The songs, the click, the cues and the light show of a band's set, in one app.\n\n"
      << "Copyright (C) 2026 Jan B" << juce::String (juce::CharPointer_UTF8 ("\xc3\xa4")) << "nder. Hedron is free software under the GNU Affero General "
         "Public License, version 3, and comes with no warranty. Source code and licences: " << kSourceUrl << "\n\n"
      << juce::String (kAsioNotice).replace ("GmbH. ASIO", "GmbH.\nASIO");
    return t;
}

juce::String midiTimingText (int earlyMs)
{
    if (earlyMs == 0) return "On time";
    return juce::String (std::abs (earlyMs)) + " ms " + (earlyMs > 0 ? "early" : "late");
}

int addMidiTrack (ShowSet& set, const juce::String& name)
{
    SetTrack t;
    t.kind = SetTrack::Kind::Midi;
    const juce::String base = name.trim().isEmpty() ? juce::String ("Helix") : name.trim();
    t.name = numberedName (base, [&set] (const juce::String& n) { return std::any_of (set.tracks.begin(), set.tracks.end(), [&n] (const SetTrack& o) { return o.name == n; }); });
    // a Helix takes a moment to switch: its changes go out early, as the band's REAPER tracks had them
    if (helixModel (t.name, {}) != HelixModel::None) t.playOffset = kHelixPlayOffset;
    // before Hedron's own track if that is the last one, so the lights stay at the bottom of the list
    set.tracks.push_back (t);
    return (int) set.tracks.size() - 1;
}

//==============================================================================
SongTempo songTempo (const ShowSet& set, int song)
{
    SongTempo t;
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return t;
    constexpr double eps = 1.0e-6;
    const auto& sg = songs[(size_t) song];
    const double next = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : std::numeric_limits<double>::infinity();
    const auto& tempo = set.tempo;
    t.bpm = tempo.bpmAt (sg.start + eps);
    tempo.timeSigAt (sg.start + eps, t.num, t.den);
    const double qn0 = tempo.timeToQN (sg.start);
    const TempoPoint* head = nullptr;
    for (const auto& p : tempo.points())
    {
        if (p.time <= sg.start + eps) { head = &p; continue; }
        if (p.time >= next - eps) break;
        SongTempo::Change c;
        c.qn = tempo.timeToQN (p.time) - qn0;
        c.bpm = p.bpm;
        c.num = p.num;
        c.den = p.den;
        c.linear = p.linear;
        timeToBarBeat (tempo, sg.start, p.time, c.bar, c.beat);
        t.changes.push_back (c);
    }
    t.linear = head != nullptr && head->linear && ! t.changes.empty();
    if (const double sound = songSoundStart (set, sg); sound >= 0.0)
    {
        const double barQN = t.num * 4.0 / juce::jmax (1, t.den);
        double phase = barPhaseAt (tempo, sg.start);
        if (phase > barQN - 1.0e-4) phase = 0.0;
        t.countIn = juce::jmax (0.0, (tempo.timeToQN (sound) - qn0 - phase) / barQN);
    }
    return t;
}

double songQnAt (const ShowSet& set, int song, int bar, double beat)
{
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return 0.0;
    const double start = songs[(size_t) song].start;
    return juce::jmax (0.0, set.tempo.timeToQN (barBeatToTime (set.tempo, start, bar, beat)) - set.tempo.timeToQN (start));
}

double setSongTempo (ShowSet& set, int song, const SongTempo& wanted, int countInBars)
{
    const auto songs = songsOf (set);
    const int n = (int) songs.size();
    if (! juce::isPositiveAndBelow (song, n)) return 0.0;
    constexpr double eps = 1.0e-6;
    const double inf = std::numeric_limits<double>::infinity();
    const auto sg = songs[(size_t) song];
    const double next = song + 1 < n ? songs[(size_t) song + 1].start : inf;
    const TempoMap old = set.tempo;
    const auto& pts = old.points();

    const int num = juce::jlimit (1, 32, wanted.num), den = juce::jlimit (1, 32, wanted.den);
    const double bpm = juce::jlimit (20.0, 400.0, wanted.bpm);
    const double barQN = num * 4.0 / den;
    // the first bar line stays as many beats after the song's start as it was (0 for a song made in Hedron)
    int oldNum = 4, oldDen = 4;
    old.timeSigAt (sg.start + eps, oldNum, oldDen);
    double phase = barPhaseAt (old, sg.start);
    if (phase > oldNum * 4.0 / juce::jmax (1, oldDen) - 1.0e-4 || phase < 1.0e-4) phase = 0.0;
    while (phase > barQN - 1.0e-4 && phase > 0.0) phase -= barQN;
    phase = juce::jmax (0.0, phase);

    // the count-in: as long in beats as it was, or the bars asked for
    const double sound = songSoundStart (set, sg);
    const double qn0 = old.timeToQN (sg.start);
    const double countQnWas = sound >= 0.0 ? old.timeToQN (sound) - qn0 : 0.0;
    const double countQn = sound >= 0.0 && countInBars >= 0 ? phase + juce::jlimit (0, 16, countInBars) * barQN : countQnWas;

    // the song's own part of the map, counted from its start
    std::vector<TempoPoint> local;
    {
        TempoPoint head;
        head.bpm = bpm;
        head.num = num;
        head.den = den;
        head.linear = wanted.linear && ! wanted.changes.empty();
        head.barPhase = phase;
        local.push_back (head);
        auto changes = wanted.changes;
        for (auto& c : changes) if (c.qn >= countQnWas - 1.0e-6) c.qn += countQn - countQnWas;   // they go with the song's sound
        std::stable_sort (changes.begin(), changes.end(), [] (const SongTempo::Change& a, const SongTempo::Change& b) { return a.qn < b.qn; });
        for (size_t i = 0; i < changes.size(); ++i)
        {
            const auto& c = changes[i];
            if (c.qn < 1.0e-6) continue;
            TempoPoint p;
            p.time = TempoMap (local).qnToTime (c.qn);
            if (p.time <= local.back().time + 1.0e-6) continue;
            p.bpm = juce::jlimit (20.0, 400.0, c.bpm);
            p.num = c.num > 0 && c.den > 0 ? juce::jlimit (1, 32, c.num) : 0;
            p.den = p.num > 0 ? juce::jlimit (1, 32, c.den) : 0;
            p.linear = c.linear && i + 1 < changes.size();
            local.push_back (p);
        }
    }
    const double soundNow = sound >= 0.0 ? sg.start + TempoMap (local).qnToTime (countQn) : -1.0;
    const double delta = sound >= 0.0 ? soundNow - sound : 0.0;

    // the set's map: as it was before the song, the song's own part, then the songs after with their own tempo and bars
    {
        std::vector<TempoPoint> out;
        for (const auto& p : pts) if (p.time < sg.start - eps) out.push_back (p);
        if (! out.empty() && out.back().linear)
        {
            TempoPoint stop;
            stop.time = sg.start - eps;
            stop.bpm = old.bpmAt (stop.time);
            if (stop.time > out.back().time + eps) out.push_back (stop);
            else out.back().linear = false;
        }
        for (auto p : local)
        {
            p.time += sg.start;
            if (p.time < next + delta - eps) out.push_back (p);
        }
        if (! out.empty() && out.back().linear && next < inf)
        {
            // a glide that ran on past the song ends where the song does, at the tempo it had reached there
            TempoPoint stop;
            stop.time = next + delta - eps;
            stop.bpm = old.bpmAt (next - eps);
            if (stop.time > out.back().time + eps) out.push_back (stop);
            else out.back().linear = false;
        }
        if (next < inf)
        {
            TempoPoint head;
            head.time = next + delta;
            head.bpm = old.bpmAt (next + eps);
            old.timeSigAt (next + eps, head.num, head.den);
            head.barPhase = barPhaseAt (old, next);
            const TempoPoint* inForce = nullptr;
            for (const auto& p : pts) if (p.time <= next + eps) inForce = &p;
            head.linear = inForce != nullptr && inForce->linear && inForce + 1 < pts.data() + pts.size();
            out.push_back (head);
            for (const auto& p : pts)
                if (p.time > next + eps) { auto moved = p; moved.time += delta; out.push_back (moved); }
        }
        set.tempo.set (std::move (out));
    }

    if (std::abs (delta) > 1.0e-9)
    {
        // The song's sound and everything from there on goes along. Of what is in the count-in the MIDI changes, the
        // markers and the lights stay; a recorded click or count there leads up to the song's first beat, so it goes
        // with the sound (left behind, the count would end bars before the song starts), and so does a spoken cue
        // that opens the song from before its region.
        const double from = sound - 1.0e-3;
        const double before = song > 0 ? songs[(size_t) song - 1].start : -inf;
        auto moved = [from, delta] (double t) { return t >= from ? std::max (0.0, t + delta) : t; };
        for (auto& t : set.tracks)
        {
            for (auto& c : t.clips)
            {
                const bool leadsIn = c.position < from
                                     && (c.position >= sg.start - kSongStartSnap
                                         || (t.role == Role::Cues && c.position > before && ShowSet::cueOpens (c.position, c.length, sg.start)));
                c.position = leadsIn ? std::max (0.0, c.position + delta) : moved (c.position);
            }
            for (auto& it : t.midiItems)
            {
                it.start = moved (it.start);
                it.end = std::max (it.start, moved (it.end));
                for (auto& note : it.notes) { note.start = moved (note.start); note.end = std::max (note.start, moved (note.end)); }
                for (auto& cc : it.ccs) cc.time = moved (cc.time);
            }
        }
        for (size_t i = 0; i < set.markers.size(); ++i)
        {
            auto& m = set.markers[i];
            if ((int) i == sg.marker) { m.end = std::max (m.time, m.end + delta); continue; }
            m.time = moved (m.time);
            m.end = moved (m.end);
        }
        for (auto& c : set.countIns) c.time = moved (c.time);
        for (auto& w : set.spokenWords) w.time = moved (w.time);
    }
    if (countInBars >= 0 && sound >= 0.0 && juce::isPositiveAndBelow (sg.marker, (int) set.markers.size()))
        set.optionsFor (set.markers[(size_t) sg.marker].number).countInBars = juce::jlimit (0, 16, countInBars);
    return delta;
}

double tempoFromTaps (const std::vector<double>& taps)
{
    // the taps of the last run (a pause of 2.5 s starts a new one)
    size_t first = taps.empty() ? 0 : taps.size() - 1;
    while (first > 0 && taps[first] - taps[first - 1] < 2.5 && taps[first] > taps[first - 1]) --first;
    const size_t count = taps.size() - first;
    if (taps.empty() || count < 2) return 0.0;
    const double span = taps.back() - taps[first];
    return span > 0.0 ? juce::jlimit (20.0, 400.0, 60.0 * (double) (count - 1) / span) : 0.0;
}

double tempoFromClicks (const std::vector<float>& mono, double sampleRate)
{
    if (sampleRate <= 0.0 || mono.size() < (size_t) sampleRate) return 0.0;
    float peak = 0.0f;
    for (float v : mono) peak = std::max (peak, std::abs (v));
    if (peak < 1.0e-4f) return 0.0;
    // a click: the level jumps over a third of the loudest one, after 80 ms of quiet
    const float threshold = peak * 0.33f;
    const auto quiet = (size_t) (0.08 * sampleRate);
    std::vector<double> clicks;
    size_t lastLoud = 0;
    bool any = false;
    for (size_t i = 0; i < mono.size(); ++i)
    {
        if (std::abs (mono[i]) < threshold) continue;
        if (! any || i - lastLoud > quiet) clicks.push_back ((double) i / sampleRate);
        lastLoud = i;
        any = true;
    }
    if (clicks.size() < 8) return 0.0;
    std::vector<double> gaps;
    for (size_t i = 1; i < clicks.size(); ++i) gaps.push_back (clicks[i] - clicks[i - 1]);
    auto sorted = gaps;
    std::sort (sorted.begin(), sorted.end());
    const double median = sorted[sorted.size() / 2];
    if (median <= 0.0) return 0.0;
    // steady: most gaps are the median (or a whole number of them, where a click was left out)
    double sum = 0.0;
    int steady = 0, beats = 0;
    for (double g : gaps)
    {
        const double k = std::round (g / median);
        if (k < 1.0 || k > 8.0 || std::abs (g - k * median) > 0.04 * median * k) continue;
        ++steady;
        sum += g;
        beats += (int) k;
    }
    if (steady < (int) gaps.size() * 6 / 10 || beats == 0) return 0.0;
    double bpm = 60.0 * beats / sum;
    while (bpm > 240.0) bpm *= 0.5;    // clicks on the 8ths
    while (bpm < 50.0) bpm *= 2.0;
    const double whole = std::round (bpm);
    return std::abs (bpm - whole) < 0.12 ? whole : std::round (bpm * 10.0) / 10.0;
}

//==============================================================================
std::vector<MissingFile> missingFiles (const ShowSet& set, const std::function<bool (const juce::File&)>& exists)
{
    std::vector<MissingFile> out;
    for (size_t t = 0; t < set.tracks.size(); ++t)
        for (size_t c = 0; c < set.tracks[t].clips.size(); ++c)
            if (const auto& clip = set.tracks[t].clips[c]; clip.file.isNotEmpty() && ! exists (set.resolve (clip.file)))
                out.push_back ({ clip.file, (int) t, (int) c, -1 });
    for (size_t p = 0; p < set.samplePads.size(); ++p)
        if (const auto& pad = set.samplePads[p]; pad.file.isNotEmpty() && ! exists (set.resolve (pad.file)))
            out.push_back ({ pad.file, -1, -1, (int) p });
    return out;
}

int relink (ShowSet& set, const std::map<juce::String, juce::File>& found, const std::function<bool (const juce::File&)>& exists)
{
    int n = 0;
    for (const auto& m : missingFiles (set, exists))
    {
        const auto fileName = m.path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false).toLowerCase();
        const auto it = found.find (fileName);
        if (it == found.end()) continue;
        const auto path = storedPath (set, it->second);
        if (m.pad >= 0) set.samplePads[(size_t) m.pad].file = path;
        else set.tracks[(size_t) m.track].clips[(size_t) m.clip].file = path;
        ++n;
    }
    return n;
}

//==============================================================================
juce::String cueStem (const juce::String& text)
{
    return juce::File::createLegalFileName (text.trim().toLowerCase()).trim();
}

std::vector<CueWord> cueWords (const ShowSet& set)
{
    std::vector<CueWord> out;
    std::set<juce::String> seen;
    auto add = [&] (const juce::String& text)
    {
        const auto stem = cueStem (text);
        if (stem.isNotEmpty() && seen.insert (stem).second) out.push_back ({ text.trim(), stem });
    };
    if (set.cues.songNames)
        for (const auto& s : songsOf (set)) add (s.name);
    const bool spokenCountIns = std::any_of (set.countIns.begin(), set.countIns.end(), [] (const CountIn& c) { return c.voice; });
    if ((set.cues.countIn && ! set.cues.countBeeps) || spokenCountIns)
        for (auto* w : { "one", "two", "three", "four", "five", "six", "seven", "eight" }) add (w);
    if (set.cues.partNames)
        for (const auto& m : set.markers)
            if (! m.region) add (m.name.trim().upToFirstOccurrenceOf (" ", false, false));
    for (const auto& w : set.spokenWords) add (w.text);
    return out;
}

namespace
{
/** The Mac's joke voices and its old robotic ones (Eloquence: "Rocko (English (US))"): never picked by themselves. */
bool noveltyVoice (const juce::String& name)
{
    static const juce::StringArray joke { "Albert", "Bad News", "Bahh", "Bells", "Boing", "Bubbles", "Cellos", "Good News", "Jester", "Organ",
                                          "Superstar", "Trinoids", "Whisper", "Wobble", "Zarvox", "Fred", "Junior", "Kathy", "Ralph",
                                          "Eddy", "Flo", "Grandma", "Grandpa", "Reed", "Rocko", "Sandy", "Shelley" };
    return joke.contains (name.upToFirstOccurrenceOf (" (", false, false).trim());
}

int voiceQuality (const juce::String& name)
{
    if (name.containsIgnoreCase ("(Premium)") || name.containsIgnoreCase ("Natural")) return 2;
    if (name.containsIgnoreCase ("(Enhanced)")) return 1;
    return 0;
}

/** Among voices of the same quality: the ones that sound best first (the rest after them, as listed). */
int voiceRank (const SystemVoice& v)
{
    static const juce::StringArray liked { "Ava", "Zoe", "Evan", "Nathan", "Jamie", "Serena", "Kate", "Oliver", "Matilda", "Lee", "Joelle", "Noelle",
                                           "Tom", "Allison", "Susan", "Samantha", "Daniel", "Karen", "Moira", "Tessa", "Rishi", "Fiona",
                                           "Alex", "Microsoft Aria", "Microsoft Jenny", "Microsoft Guy", "Microsoft Mark", "Microsoft Zira",
                                           "Microsoft David", "Microsoft Hazel", "Microsoft George" };
    const auto base = v.name.upToFirstOccurrenceOf (" (", false, false).trim();
    for (int i = 0; i < liked.size(); ++i)
        if (base.equalsIgnoreCase (liked[i]) || base.startsWithIgnoreCase (liked[i] + " ")) return i;
    return liked.size();
}
}

std::vector<SystemVoice> parseSayVoices (const juce::String& list)
{
    std::vector<SystemVoice> out;
    for (const auto& line : juce::StringArray::fromLines (list))
    {
        // "Anna                de_DE    # Hallo! ..." : the name is everything before the language
        const auto head = line.upToFirstOccurrenceOf ("#", false, false).trimEnd();
        const auto name = head.upToLastOccurrenceOf (" ", false, false).trim();
        if (name.isEmpty()) continue;
        SystemVoice v;
        v.name = name;
        v.language = head.fromLastOccurrenceOf (" ", false, false).trim();
        v.quality = voiceQuality (name);
        v.novelty = noveltyVoice (name);
        out.push_back (v);
    }
    return out;
}

std::vector<SystemVoice> parseWindowsVoices (const juce::String& list)
{
    std::vector<SystemVoice> out;
    for (const auto& line : juce::StringArray::fromLines (list))
    {
        juce::StringArray parts;
        parts.addTokens (line.trim(), "|", {});
        if (parts.size() < 2 || parts[1].trim().isEmpty()) continue;
        SystemVoice v;
        v.engine = parts[0].trim();
        v.name = parts[1].trim();
        v.language = parts[2].trim();
        v.quality = voiceQuality (v.name);
        out.push_back (v);
    }
    return out;
}

std::vector<SystemVoice> voicesForMenu (const std::vector<SystemVoice>& all)
{
    std::vector<SystemVoice> out;
    for (const auto& v : all)   // (a Mac lists some voices twice under the same name)
        if (std::none_of (out.begin(), out.end(), [&v] (const SystemVoice& o) { return o.name == v.name; })) out.push_back (v);
    auto group = [] (const SystemVoice& v) { return v.novelty ? 2 : v.english() ? 0 : 1; };
    std::stable_sort (out.begin(), out.end(), [&] (const SystemVoice& a, const SystemVoice& b)
    {
        if (group (a) != group (b)) return group (a) < group (b);
        if (group (a) != 0) return false;
        if (a.quality != b.quality) return a.quality > b.quality;
        return voiceRank (a) < voiceRank (b);
    });
    return out;
}

juce::String bestVoice (const std::vector<SystemVoice>& all)
{
    const auto sorted = voicesForMenu (all);
    if (! sorted.empty() && sorted.front().english() && ! sorted.front().novelty) return sorted.front().name;
    return {};
}

//==============================================================================
juce::String midiNameCore (const juce::String& name)
{
    auto n = name.trim();
    // "2- HELIX": digits, a dash, a space
    {
        int i = 0;
        while (i < n.length() && juce::CharacterFunctions::isDigit (n[i])) ++i;
        if (i > 0 && i + 1 < n.length() && n[i] == '-' && n[i + 1] == ' ') n = n.substring (i + 2).trim();
    }
    // "HELIX (2)", "HELIX [2]", "HELIX #2"
    for (;;)
    {
        int end = n.length();
        const bool round = n.endsWithChar (')'), square = n.endsWithChar (']');
        if (round || square) --end;
        int i = end;
        while (i > 0 && juce::CharacterFunctions::isDigit (n[i - 1])) --i;
        if (i == end || i < 2) break;
        const auto before = n[i - 1];
        const bool opened = (round && before == '(') || (square && before == '[') || (! round && ! square && before == '#');
        if (! opened || n[i - 2] != ' ') break;
        n = n.substring (0, i - 2).trim();
    }
    return n;
}

int matchMidiDevice (const juce::StringArray& connected, const juce::String& saved)
{
    if (saved.isEmpty()) return -1;
    if (const int exact = connected.indexOf (saved); exact >= 0) return exact;
    const auto core = midiNameCore (saved);
    if (core.isEmpty()) return -1;
    int found = -1;
    for (int i = 0; i < connected.size(); ++i)
        if (midiNameCore (connected[i]).equalsIgnoreCase (core))
        {
            if (found >= 0) return -1;   // two of them: which one is for the user to say
            found = i;
        }
    return found;
}

juce::StringArray uniqueDeviceNames (const juce::StringArray& names)
{
    juce::StringArray out;
    for (int i = 0; i < names.size(); ++i)
    {
        int before = 0;
        for (int j = 0; j < i; ++j) if (names[j] == names[i]) ++before;
        out.add (before == 0 ? names[i] : names[i] + " #" + juce::String (before + 1));
    }
    return out;
}

bool hasNameTwin (const juce::StringArray& names, int index)
{
    if (! juce::isPositiveAndBelow (index, names.size())) return false;
    const auto name = names[index];
    if (names.contains (name + " #2")) return true;
    // "HX Stomp #2": a twin when the plain "HX Stomp" is there too
    const auto number = name.fromLastOccurrenceOf (" #", false, false);
    return name.contains (" #") && number.isNotEmpty() && number.containsOnly ("0123456789") && names.contains (name.upToLastOccurrenceOf (" #", false, false));
}

juce::String guessPadInput (const juce::StringArray& inputs)
{
    for (const auto& name : inputs)
    {
        const auto n = name.toLowerCase();
        for (auto* word : { "pad", "spd", "mpd", "mpc", "mpx", "lpd", "sampler", "sample", "drum", "trigger", "beatstep", "maschine", "octapad" })
            if (n.contains (word)) return name;
    }
    return {};
}

//==============================================================================
void SafetyLimiter::prepare (double sampleRate)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    length = juce::jlimit (8, (int) kMax, juce::roundToInt (0.0015 * sr));
    release = (float) (1.0 - std::exp (-1.0 / (0.1 * sr)));
    held.fill (0.0f);
    need.fill (1.0f);
    at = hold = 0;
    gain = target = lowest = 1.0f;
    slope = 0.0f;
}

void SafetyLimiter::process (float* data, int numSamples, bool on)
{
    const int L = length;
    for (int i = 0; i < numSamples; ++i)
    {
        // the sample that comes out now went in L samples ago; the new one takes its place
        const float in = data[i];
        const float out = held[(size_t) at];
        const float a = std::abs (in);
        const float r = on && a > ceiling ? ceiling / a : 1.0f;
        held[(size_t) at] = in;
        need[(size_t) at] = r;
        if (++at >= L) at = 0;

        // a peak came in: be down at its gain by the time it comes out (L samples from now), and stay there until then
        if (r < 1.0f && r <= target)
        {
            target = r;
            hold = L;
            slope = juce::jmax (slope, (gain - target) / (float) L);
        }
        if (gain > target) gain = juce::jmax (target, gain - slope);
        else
        {
            slope = 0.0f;
            if (gain < target) gain = juce::jmin (target, gain + (1.0f - gain) * release);
        }
        if (gain < lowest) lowest = gain;
        data[i] = juce::jlimit (-ceiling, ceiling, out * gain);

        // the peak is out: the deepest one still on its way decides from here
        if (hold > 0 && --hold == 0)
        {
            float lowestNeed = 1.0f;
            int age = 0;   // of the newest sample that needs it
            for (int k = 0; k < L; ++k)
            {
                int idx = at - 1 - k;
                if (idx < 0) idx += L;
                if (need[(size_t) idx] < lowestNeed) { lowestNeed = need[(size_t) idx]; age = k; }
            }
            target = lowestNeed;
            hold = lowestNeed < 1.0f ? L - age : 0;
            if (gain > target) slope = juce::jmax (slope, (gain - target) / (float) juce::jmax (1, hold));
        }
    }
}

double BlockClock::next (double measuredMs, double blockMs)
{
    const double predicted = time + blockMs;
    if (! started || std::abs (measuredMs - predicted) > 50.0)
    {
        started = true;
        time = measuredMs;
    }
    else
        time = predicted + 0.05 * (measuredMs - predicted);
    return time;
}

} // namespace sl::app
