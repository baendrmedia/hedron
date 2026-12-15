#include "SongTools.h"
#include "UiCommon.h"
#include "AppHost.h"
#include "AppLogic.h"
#include "AutoLook.h"
#include "PartFades.h"
#include "SongSections.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace sl::ui
{

SongTools::SongTools (HedronProcessor& p) : lights (p)
{
    loadDrumSettings();
}

SongTools::~SongTools()
{
    alive->store (false);
}

void SongTools::reload()
{
    // the light show as the bridge has it now, and the interface reads it again too
    lights.getReaper().read (tl);
    lights.readShow ([&] (const Show& s) { lanes = buildLanes (tl, s); });
    if (onChanged) onChanged();
}

bool SongTools::songSpan (double at, double& start, double& end) const
{
    start = end = -1.0;
    for (const auto& m : tl.markers)
        if (m.region && at >= m.time && at < m.end) { start = m.time; end = m.end; }
    if (start >= 0.0) return true;
    for (const auto& it : tl.items)
        if (at >= it.start && at < it.end) { start = it.start; end = it.end; }
    return start >= 0.0;
}

const PartBlock* SongTools::partAt (double t) const
{
    auto it = std::upper_bound (lanes.parts.begin(), lanes.parts.end(), t, [] (double v, const PartBlock& b) { return v < b.start; });
    if (it == lanes.parts.begin()) return nullptr;
    --it;
    return t < it->end ? &*it : nullptr;
}

bool SongTools::drumSettingsAgain (DrumSettings& st)
{
    loadDrumSettings();
    if (! lastDrums.used) return false;
    st = lastDrums;
    // the drum track by its name (the project may have changed, or be another one); not there: the settings window
    const auto tracks = lights.getReaper().audioTracks();
    const auto byName = std::find_if (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.name == st.trackName; });
    if (byName != tracks.end()) st.track = byName->index;
    else if (st.trackName.isNotEmpty() || std::none_of (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.index == st.track; }))
        return false;
    // each drum's own track by its name too; one that isn't there any more: the settings window
    for (int d = 0; d < kDrumKinds; ++d)
    {
        if (st.kindTrackNames[(size_t) d].isEmpty()) continue;
        const auto own = std::find_if (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.name == st.kindTrackNames[(size_t) d]; });
        if (own == tracks.end()) return false;
        st.kindTracks[(size_t) d] = own->index;
    }
    double a = 0.0, b = 0.0;
    lights.getReaper().getTimeSelection (a, b);
    if (b > a + 0.05) st.where = 2;          // a time selection: that
    else if (st.where == 2) st.where = 0;    // none (any more): the song
    return true;
}

namespace
{
    /** Does a track's (or clip's) name say it's drums: "Drums", "drum stem", "Kick (drum stem)", "OH L", "Schlagzeug". */
    bool saysDrums (const juce::String& name)
    {
        for (auto w : juce::StringArray::fromTokens (name.toLowerCase(), " _-.()[],;:/+0123456789", ""))
        {
            if (w.startsWith ("drum") || w.startsWith ("schlagzeug")) return true;
            for (auto* x : { "kick", "snare", "toms", "tom", "overhead", "overheads", "oh", "hihat", "cymbals", "kit" })
                if (w == x) return true;
        }
        return false;
    }

    /** The flash pad called like this (the factory pads: "Snare", "Big hit"); -1 when the show has none. */
    int padCalled (const Show& s, const juce::String& name)
    {
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
            if (! s.flashes[(size_t) i].isEmpty() && s.flashes[(size_t) i].name.trim().equalsIgnoreCase (name)) return i;
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
        {
            const auto n = s.flashes[(size_t) i].name.toLowerCase();
            if (! s.flashes[(size_t) i].isEmpty() && n.contains (name.toLowerCase()) && ! n.contains ("fade")) return i;
        }
        return -1;
    }
}

void SongTools::saveDrumSettings()
{
    // kept on this computer, so H works after a restart too
    auto o = std::make_unique<juce::DynamicObject>();
    o->setProperty ("track", lastDrums.track);
    o->setProperty ("trackName", lastDrums.trackName);
    o->setProperty ("midi", lastDrums.midi);
    juce::Array<juce::var> pads, notes;
    for (int d = 0; d < kDrumKinds; ++d) { pads.add (lastDrums.pads[(size_t) d]); notes.add (lastDrums.notes[(size_t) d]); }
    o->setProperty ("pads", pads);
    juce::Array<juce::var> more, modes;
    for (int d = 0; d < kDrumKinds; ++d)
    {
        juce::Array<juce::var> m;
        for (int p : lastDrums.morePads[(size_t) d]) m.add (p);
        more.add (juce::var (m));
        modes.add (lastDrums.modes[(size_t) d]);
    }
    o->setProperty ("morePads", more);
    o->setProperty ("modes", modes);
    o->setProperty ("runs", lastDrums.runPreset);
    o->setProperty ("shuffle", lastDrums.shuffle);
    o->setProperty ("notes", notes);
    juce::Array<juce::var> kindTracks, kindNames;
    for (int d = 0; d < kDrumKinds; ++d) { kindTracks.add (lastDrums.kindTracks[(size_t) d]); kindNames.add (lastDrums.kindTrackNames[(size_t) d]); }
    o->setProperty ("kindTracks", kindTracks);
    o->setProperty ("kindTrackNames", kindNames);
    o->setProperty ("sensitivity", lastDrums.sensitivity);
    o->setProperty ("share", lastDrums.share);
    o->setProperty ("snap", lastDrums.snapQN);
    o->setProperty ("gap", lastDrums.minGapQN);
    o->setProperty ("length", lastDrums.lengthQN);
    o->setProperty ("nudge", lastDrums.nudgeMs);
    o->setProperty ("where", lastDrums.where);
    o->setProperty ("replace", lastDrums.replace);
    uiSettings().setValue ("drumFlashes", juce::JSON::toString (juce::var (o.release()), true));
    uiSettings().saveIfNeeded();
}

void SongTools::loadDrumSettings()
{
    const auto v = juce::JSON::parse (uiSettings().getValue ("drumFlashes"));
    if (! v.isObject()) return;
    DrumSettings st;
    st.track = v.getProperty ("track", -1);
    st.trackName = v.getProperty ("trackName", {}).toString();
    st.midi = v.getProperty ("midi", false);
    if (auto* pads = v.getProperty ("pads", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < pads->size(); ++d) st.pads[(size_t) d] = (*pads)[d];
    if (auto* more = v.getProperty ("morePads", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < more->size(); ++d)
            if (auto* m = (*more)[d].getArray()) for (const auto& p : *m) st.morePads[(size_t) d].push_back ((int) p);
    if (auto* modes = v.getProperty ("modes", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < modes->size(); ++d) st.modes[(size_t) d] = juce::jlimit (0, 2, (int) (*modes)[d]);
    st.runPreset = juce::jlimit (0, 2, (int) v.getProperty ("runs", 1));
    st.shuffle = v.getProperty ("shuffle", 0);
    if (auto* notes = v.getProperty ("notes", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < notes->size(); ++d) st.notes[(size_t) d] = (*notes)[d].toString();
    if (auto* kt = v.getProperty ("kindTracks", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < kt->size(); ++d) st.kindTracks[(size_t) d] = (*kt)[d];
    if (auto* kn = v.getProperty ("kindTrackNames", {}).getArray())
        for (int d = 0; d < kDrumKinds && d < kn->size(); ++d) st.kindTrackNames[(size_t) d] = (*kn)[d].toString();
    st.sensitivity = (float) (double) v.getProperty ("sensitivity", 0.5);
    st.share = (float) (double) v.getProperty ("share", 1.0);
    st.snapQN = v.getProperty ("snap", kSnapAutomatic);
    st.minGapQN = v.getProperty ("gap", 0.25);
    st.lengthQN = v.getProperty ("length", 0.25);
    st.nudgeMs = v.getProperty ("nudge", 0.0);
    st.where = v.getProperty ("where", 0);
    st.replace = v.getProperty ("replace", true);
    st.used = true;
    lastDrums = st;
}

void SongTools::flashesFromDrums (const DrumSettings& st)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) return;
    reload();
    const auto t = reaper.transport();
    const double at = t.playing ? t.playPosition : t.editCursor;
    double songStart = 0.0, songEnd = 0.0;
    const bool inSong = songSpan (at, songStart, songEnd);
    auto padsOf = [&] (int d) { std::vector<int> v; if (st.pads[(size_t) d] >= 0) { v.push_back (st.pads[(size_t) d]); for (int p : st.morePads[(size_t) d]) v.push_back (p); } return v; };
    if (std::all_of (st.pads.begin(), st.pads.end(), [] (int p) { return p < 0; })) { message ("No pads picked for the drums: nothing written."); return; }

    // where: the song, the part at the cursor, or REAPER's time selection
    double start = songStart, end = songEnd;
    if (st.where == 2)
    {
        reaper.getTimeSelection (start, end);
        if (end <= start + 0.05) { message ("No time selection in REAPER: drag over the ruler there first (or pick another Where)."); return; }
    }
    else if (! inSong) { message ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }
    else if (st.where == 1)
    {
        const auto* b = partAt (at);
        if (b == nullptr) { message ("No part at REAPER's cursor: pick The whole song, or make the parts first."); return; }
        start = b->start;
        end = b->end;
    }

    // the hits: from the track's audio or its MIDI notes
    std::vector<DrumPick> picks;
    if (st.midi)
    {
        std::vector<DrumNote> notes;
        if (! reaper.readTrackMidi (st.track, start, end, notes)) { message ("Couldn't read that track's MIDI."); return; }
        std::vector<std::vector<int>> perKind;
        for (int d = 0; d < kDrumKinds; ++d) perKind.push_back (parseNoteList (st.notes[(size_t) d].toRawUTF8()));
        for (auto& n : notes) n.time -= start;
        picks = drumsFromMidi (notes, perKind, st.sensitivity);
    }
    else
    {
        constexpr int sr = 22050;
        std::vector<float> audio;
        // the drums that come from the track above (classified there), and the ones from their own track (a stem)
        bool fromAbove = false;
        for (int d = 0; d < kDrumKinds; ++d) fromAbove = fromAbove || (st.pads[(size_t) d] >= 0 && st.kindTracks[(size_t) d] < 0);
        if (fromAbove)
        {
            if (! reaper.readTrackAudio (st.track, start, end, sr, audio)) { message ("Couldn't read that track's audio."); return; }
            for (const auto& p : classifyDrumHits (findDrumHits (audio, sr), st.sensitivity))
                if (st.kindTracks[(size_t) p.kind] < 0) picks.push_back (p);
        }
        for (int d = 0; d < kDrumKinds; ++d)
        {
            if (st.pads[(size_t) d] < 0 || st.kindTracks[(size_t) d] < 0) continue;
            if (! reaper.readTrackAudio (st.kindTracks[(size_t) d], start, end, sr, audio))
            {
                message ("Couldn't read the audio of \"" + st.kindTrackNames[(size_t) d] + "\".");
                return;
            }
            for (const auto& p : hitsOfOneDrum (findDrumHits (audio, sr), (DrumKind) d, st.sensitivity)) picks.push_back (p);
        }
        std::stable_sort (picks.begin(), picks.end(), [] (const DrumPick& a, const DrumPick& b) { return a.time < b.time; });
    }
    keepLoudest (picks, st.share);

    // the song's item on Hedron's track: make one if it has none
    {
        const auto& d0 = tl;
        const bool haveItem = std::any_of (d0.items.begin(), d0.items.end(), [&] (const TimelineItem& it) { return it.start < end - 0.05 && it.end > start + 0.05; });
        if (! haveItem && inSong)
        {
            juce::String name = "Song";
            for (const auto& m : d0.markers) if (m.region && std::abs (m.time - songStart) < 1.0e-3) name = m.name;
            if (! reaper.createMidiItem (songStart, songEnd, "Hedron parts - " + name)) { message ("Couldn't make a MIDI item on Hedron's track."); return; }
            reload();
        }
    }
    const auto& data = tl;
    int flash0 = 96, channel = 0;
    lights.readShow ([&] (const Show& s) { flash0 = s.midiIn.flashFirstNote; channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0; });

    DrumFlashSettings fs;
    fs.pads = st.pads;
    fs.morePads = st.morePads;
    for (int d = 0; d < kDrumKinds; ++d) fs.modes[(size_t) d] = (PadMode) st.modes[(size_t) d];
    {
        const int mins[] = { 1, 2, 4 }, maxs[] = { 3, 6, 12 };
        fs.runMin = mins[juce::jlimit (0, 2, st.runPreset)];
        fs.runMax = maxs[juce::jlimit (0, 2, st.runPreset)];
        fs.seed = (unsigned) st.shuffle;
        // Alternate and Random start over at each part of the song
        fs.segmentStarts.push_back (start);
        for (const auto& b : lanes.parts)
            if (b.end > b.start && b.end > start && b.start < end) fs.segmentStarts.push_back (std::max (start, b.start));
        std::sort (fs.segmentStarts.begin(), fs.segmentStarts.end());
    }
    fs.snapQN = st.snapQN;
    fs.minGapQN = st.minGapQN;
    fs.lengthQN = st.lengthQN;
    fs.nudge = st.nudgeMs * 0.001;
    const auto notes = drumPicksToNotes (picks, data.grid, fs, flash0, start, end);

    EditPlan plan;
    plan.name = "Hedron: flashes from the drums";
    auto isOurs = [&] (int pad) { for (int d = 0; d < kDrumKinds; ++d) { const auto v = padsOf (d); if (std::find (v.begin(), v.end(), pad) != v.end()) return true; } return false; };
    if (st.replace)
        for (const auto& h : lanes.hits)
            if (h.start >= start - 1.0e-3 && h.start < end && isOurs (h.pad)) plan.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    std::array<int, kDrumKinds> counts {};
    for (const auto& n : notes)
    {
        // a hit that's there already (not being replaced) isn't written twice
        if (! st.replace && std::any_of (lanes.hits.begin(), lanes.hits.end(),
                                         [&] (const PadHit& h) { return flash0 + h.pad == n.pitch && std::abs (h.start - n.start) < 1.0e-3; }))
            continue;
        plan.add.push_back (n);
        for (int d = 0; d < kDrumKinds; ++d) { const auto v = padsOf (d); if (std::find (v.begin(), v.end(), n.pitch - flash0) != v.end()) { ++counts[(size_t) d]; break; } }
    }
    if (plan.add.empty() && plan.remove.empty()) { message ("No drum hits found there: try another track, Softer hits too, or All of them."); return; }
    int skipped = 0;
    if (! reaper.applyEdit (plan, channel, &skipped)) { message ("Couldn't write the hits: " + reaper.problem()); return; }
    reload();
    juce::StringArray parts;
    for (int d = 0; d < kDrumKinds; ++d)
        if (st.pads[(size_t) d] >= 0) parts.add (juce::String (counts[(size_t) d]) + " " + juce::String (drumKindName ((DrumKind) d)).toLowerCase());
    message (parts.joinIntoString (", ") + " written as flashes"
                 + (plan.remove.empty() ? juce::String() : " (" + juce::String ((int) plan.remove.size()) + " old hits replaced)")
                 + (skipped > 0 ? ", " + juce::String (skipped) + " outside the song's item left out" : juce::String())
                 + ". Z takes them back.");
}

void SongTools::buildPartsFromMarkers (double atTime, std::vector<TimelineMarker> extra, const StarterParts* starter)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) { message (reaper.problem()); return; }
    reload();
    const auto transport = reaper.transport();
    const double at = atTime >= 0.0 ? atTime : (transport.playing ? transport.playPosition : transport.editCursor);

    // the song: the region REAPER's cursor is in, else the Hedron item there
    const auto data = tl;
    double start = -1.0, end = -1.0;
    juce::String regionName;
    for (const auto& m : data.markers)
        if (m.region && at >= m.time && at < m.end) { start = m.time; end = m.end; regionName = m.name; }
    // the song's item: with a region, the item that starts in it (a neighbour's item that runs a little into the
    // region is the other song's); without one, the item under the cursor
    int itemIndex = -1;
    if (start >= 0.0)
    {
        double best = 0.0;
        for (int i = 0; i < (int) data.items.size(); ++i)
        {
            const auto& it = data.items[(size_t) i];
            const double overlap = std::min (end, it.end) - std::max (start, it.start);
            const bool startsIn = it.start >= start - 1.0 && it.start < end - 1.0;
            if ((startsIn || overlap > 0.5 * (it.end - it.start)) && overlap > best) { best = overlap; itemIndex = i; }
        }
    }
    else
    {
        for (int i = 0; i < (int) data.items.size(); ++i)
            if (at >= data.items[(size_t) i].start && at < data.items[(size_t) i].end) itemIndex = i;
        if (itemIndex >= 0) { start = data.items[(size_t) itemIndex].start; end = data.items[(size_t) itemIndex].end; }
    }
    if (start < 0.0 && atTime >= 0.0)
    {
        // a part added where there's no region and no item: the song is the stretch between the songs around it
        start = 0.0;
        end = std::max (reaper.projectLength(), at + 60.0);
        for (const auto& it : data.items)
        {
            if (it.end <= at + 1.0e-6) start = std::max (start, it.end);
            else if (it.start > at) end = std::min (end, it.start);
        }
        for (const auto& m : data.markers)
            if (m.region)
            {
                if (m.end <= at + 1.0e-6) start = std::max (start, m.end);
                else if (m.time > at) end = std::min (end, m.time);
            }
        if (end - start < 1.0) end = start + 60.0;
    }
    if (start < 0.0) { message ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }

    // its markers (REAPER's action markers, "!...", aren't parts)
    struct Mark { double time; juce::String text; };
    std::vector<Mark> marks;
    // (a starter light show: they make way for its own)
    EditPlan markerEdits;
    for (const auto& m : data.markers)
        if (! m.region && m.time >= start - 1.0e-3 && m.time < end && ! m.name.startsWith ("!") && m.name.trim().isNotEmpty())
        {
            if (starter != nullptr) markerEdits.removeMarkers.push_back (m);
            else marks.push_back ({ m.time, m.name });
        }
    // markers to put in first (a part added by hand): one already at that time gets the new words
    {
        int number = 0;
        for (const auto& m : data.markers) if (! m.region) number = std::max (number, m.number);
        for (auto e : extra)
        {
            const auto there = starter != nullptr ? data.markers.end()
                                                  : std::find_if (data.markers.begin(), data.markers.end(), [&] (const TimelineMarker& m)
                                                                  { return ! m.region && ! m.name.startsWith ("!") && std::abs (m.time - e.time) < 0.05; });
            if (there != data.markers.end())
            {
                if (there->name != e.name) markerEdits.markers.push_back (renameMarker (*there, e.name));
                for (auto& mk : marks) if (std::abs (mk.time - there->time) < 1.0e-6) mk.text = e.name;
            }
            else
            {
                e.number = ++number;
                markerEdits.addMarkers.push_back (e);
                marks.push_back ({ e.time, e.name });
            }
        }
    }
    std::sort (marks.begin(), marks.end(), [] (const Mark& a, const Mark& b) { return a.time < b.time; });
    if (marks.empty())
    {
        message ("No markers in this song: put one where each part starts and name it (\"Intro 1\", \"Chorus 4 blue chase\"), then press again.");
        return;
    }

    // the same words are the same part
    std::vector<PartRequest> distinct;
    std::vector<int> partOf;
    for (const auto& m : marks)
    {
        auto r = parsePartMarker (m.text);
        int idx = -1;
        for (int i = 0; i < (int) distinct.size(); ++i) if (distinct[(size_t) i].key() == r.key()) idx = i;
        if (idx < 0) { idx = (int) distinct.size(); distinct.push_back (r); }
        partOf.push_back (idx);
    }

    int song = -1, firstNote = 0, flash0 = 96, songCC = 23, channel = 0;
    juce::String songName = regionName;
    std::vector<AutoPart> plan;
    SongPalette palette;          // the song's colours: as set, or as the markers name them
    bool paletteFromWords = false;
    std::vector<Song> oldSongs;
    lights.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flash0 = s.midiIn.flashFirstNote;
        songCC = s.midiIn.songCC;
        channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0;
        // the song named like the region wins over what the item's notes say
        for (int i = 0; i < (int) s.songs.size(); ++i)
            if (regionName.isNotEmpty() && s.songs[(size_t) i].name.equalsIgnoreCase (regionName.trim())) song = i;
        if (song < 0 && itemIndex >= 0) song = songOfItem (data.items[(size_t) itemIndex], s);
        if (song >= 0) songName = s.songs[(size_t) song].name;
        if (songName.isEmpty()) songName = "New song";
        std::vector<int> times (distinct.size(), 0);   // how often each part comes (the strobe budget)
        for (int i : partOf) ++times[(size_t) i];
        // "palette <name>" in a marker sets it; a colour word on the first part does when the song has none yet
        if (song >= 0) palette = s.songs[(size_t) song].palette;
        const bool named = std::any_of (distinct.begin(), distinct.end(), [] (const PartRequest& r) { return r.palette.isNotEmpty(); });
        if (const auto* fromWords = paletteFromMarkers (distinct); fromWords != nullptr && (named || ! palette.isSet()))
        {
            paletteFromWords = ! palette.sameColours (*fromWords);
            palette = *fromWords;
        }
        plan = planParts (s, distinct, songName, times, palette.isSet() ? &palette : nullptr);
        oldSongs = s.songs;
    });
    if (flash0 >= 0 && firstNote + (int) distinct.size() > flash0)
    {
        message ("Too many different parts (" + juce::String (distinct.size()) + "): their notes would run into the flash pads.");
        return;
    }

    // part names: what's left of the marker, made unique
    juce::StringArray labels;
    for (int i = 0; i < (int) plan.size(); ++i)
    {
        // the marker's name words; a marker of only light words ("Build 3") is called by them, without the energy
        auto label = plan[(size_t) i].request.name;
        if (label.isEmpty())
        {
            juce::StringArray words;
            for (const auto& w : juce::StringArray::fromTokens (plan[(size_t) i].request.text, " ,;/+", ""))
                if (w.isNotEmpty() && ! w.containsOnly ("0123456789")) words.add (w);
            label = words.joinIntoString (" ");
            if (label.isNotEmpty()) label = label.substring (0, 1).toUpperCase() + label.substring (1);
            if (label.length() > 24) label = {};
        }
        if (label.isEmpty()) label = "Part " + juce::String (i + 1);
        auto unique = label;
        for (int n = 2; labels.contains (unique); ++n) unique = label + " " + juce::String (n);
        labels.add (unique);
    }

    // the show: made looks into My looks (the same name reuses its slot), and the song's parts
    std::map<int, Preset> oldPresets;
    int madeCount = 0, songIndex = song;
    bool full = false;
    int recycled = 0, keptCount = 0;
    lights.editShow ([&] (Show& s)
    {
        if (songIndex < 0) { s.songs.push_back ({ songName, {}, -1 }); songIndex = (int) s.songs.size() - 1; }

        // looks in use (by the other songs, the pads, and the parts made here): the rest of the automatic ones can go
        auto inUse = looksInUse (s, songIndex);
        for (const auto& p : plan) if (p.preset >= 0) inUse.insert (p.preset);
        // parts kept from before (by name) keep their look
        std::map<juce::String, int> kept;
        std::map<juce::String, SongPart> fadesByHand;   // parts whose fades were set by hand keep them
        for (const auto& old : s.songs[(size_t) songIndex].parts)
        {
            if (old.keep) { kept[old.label.toLowerCase()] = old.preset; inUse.insert (old.preset); }
            if (old.fadeByHand) fadesByHand[old.label.toLowerCase()] = old;
        }

        std::vector<SongPart> parts;
        for (int i = 0; i < (int) plan.size(); ++i)
        {
            auto& p = plan[(size_t) i];
            int look = p.preset;
            const auto keptIt = kept.find (labels[i].toLowerCase());
            if (keptIt != kept.end()) { look = keptIt->second; ++keptCount; }
            else if (look < 0)
            {
                // the same made look again, an empty slot, or one of the automatic looks nothing uses any more
                look = slotForMadeLook (s, p.spec.name, inUse);
                if (look >= 0 && ! s.presets[(size_t) look].isEmpty() && ! (s.presets[(size_t) look].autoMade && s.presets[(size_t) look].name == p.spec.name))
                    ++recycled;
                if (look < 0) { full = true; look = 0; }
                else
                {
                    if (! oldPresets.count (look)) oldPresets[look] = s.presets[(size_t) look];
                    s.presets[(size_t) look] = s.renderSpec (p.spec);
                    s.presets[(size_t) look].autoMade = true;
                    inUse.insert (look);
                    ++madeCount;
                }
            }
            SongPart part;
            part.label = labels[i];
            part.preset = look;
            part.keep = keptIt != kept.end();
            // its fade in, fade out and ramp: as set by hand before, else from its words and energy
            if (const auto byHand = fadesByHand.find (labels[i].toLowerCase()); byHand != fadesByHand.end())
                part.copyFades (byHand->second);
            else
                defaultPartFades (p.request, p.energy, part);
            for (size_t m = 0; m < marks.size(); ++m) if (partOf[m] == i) { part.seconds = marks[m].time; break; }
            parts.push_back (part);
        }
        s.songs[(size_t) songIndex].parts = parts;
        if (palette.isSet()) s.songs[(size_t) songIndex].palette = palette;
    });
    std::vector<Song> newSongs;
    std::map<int, Preset> newPresets;
    lights.readShow ([&] (const Show& s)
    {
        newSongs = s.songs;
        for (const auto& [k, old] : oldPresets) newPresets[k] = s.presets[(size_t) k];
    });

    // the song's item: make one if it has none
    if (itemIndex < 0)
    {
        if (! reaper.createMidiItem (start, end, "Hedron parts - " + songName)) { message ("Couldn't make a MIDI item on Hedron's track."); return; }
        reload();
        const auto& d = tl;
        for (int i = 0; i < (int) d.items.size(); ++i)
            if (std::abs (d.items[(size_t) i].start - start) < 1.0e-3) itemIndex = i;
        if (itemIndex < 0) { message ("Couldn't find the new MIDI item."); return; }
    }
    const auto item = tl.items[(size_t) itemIndex];

    // the part notes: the old ones (with their song and program changes) out, one per marker in
    EditPlan edit = markerEdits;
    edit.name = "Hedron: parts from markers (" + songName + ")";
    for (const auto& n : item.notes)
        if (n.pitch >= firstNote && (flash0 < 0 || n.pitch < flash0))
        {
            edit.remove.push_back ({ n.start, n.end, n.pitch });
            for (const auto& e : item.ccs)
                if (std::abs (e.time - n.start) < 2.0e-3 && (e.status == 0xC0 || (e.status == 0xB0 && e.number == songCC)))
                    edit.removeEvents.push_back ({ e.time, e.status, e.number, e.value });
        }
    for (size_t m = 0; m < marks.size(); ++m)
    {
        const double t = m == 0 ? item.start : marks[m].time;   // the first part starts with the song
        auto add = addPartChange (t, firstNote + partOf[m], songIndex, songCC);
        edit.add.insert (edit.add.end(), add.add.begin(), add.add.end());
        edit.addEvents.insert (edit.addEvents.end(), add.addEvents.begin(), add.addEvents.end());
    }

    if (starter != nullptr)
    {
        edit.name = "Hedron: starter light show (" + songName + ")";
        edit.add.insert (edit.add.end(), starter->flashes.add.begin(), starter->flashes.add.end());
        edit.remove.insert (edit.remove.end(), starter->flashes.remove.begin(), starter->flashes.remove.end());
    }

    auto setShow = [this] (std::vector<Song> songs, std::map<int, Preset> presets)
    {
        lights.editShow ([songs, presets] (Show& s)
        {
            s.songs = songs;
            for (const auto& [k, p] : presets) if (juce::isPositiveAndBelow (k, (int) s.presets.size())) s.presets[(size_t) k] = p;
        });
    };
    reaper.applyEdit (edit, channel, nullptr,
                      [setShow, oldSongs, oldPresets] { setShow (oldSongs, oldPresets); },
                      [setShow, newSongs, newPresets] { setShow (newSongs, newPresets); });
    reload();
    if (! transport.playing)
        for (size_t m = 0; m < marks.size(); ++m)
            if (marks[m].time <= at + 1.0e-6 && (m + 1 == marks.size() || marks[m + 1].time > at)) lights.goToPart (songIndex, partOf[m]);

    juce::String msg;
    if (starter != nullptr)
    {
        // what it found, what it made of it
        msg << songName << ": found " << starter->sections.size() << (starter->sections.size() == 1 ? " section: " : " sections: ")
            << starter->sections.joinIntoString (", ") << ". " << (int) distinct.size() << (distinct.size() == 1 ? " part" : " parts")
            << " with their looks";
        if (starter->snares + starter->bigHits > 0)
            msg << ", " << starter->snares << " snare and " << starter->bigHits << " big-hit flashes from the drums";
        else if (starter->drumTrack && starter->padsMissing)
            msg << " (no Snare or Big hit flash pad for the drums)";
        else if (! starter->drumTrack)
            msg << " (no drum track: no flashes)";
        msg << ". Double-click a part to change its look; Z takes it all back.";
        if (full) msg << " My looks is full: some parts got look A1 (free some My looks).";
        message (msg);
        return;
    }
    msg << songName << ": " << (int) distinct.size() << (distinct.size() == 1 ? " part" : " parts") << " from " << (int) marks.size()
        << " markers, " << (int) (distinct.size() - (size_t) madeCount - (size_t) keptCount) << " looks from the library, " << madeCount << " made to order"
        << (keptCount > 0 ? ", " + juce::String (keptCount) + " kept." : juce::String ("."));
    if (paletteFromWords) msg << " Colours: " << palette.name << " (from the markers).";
    else if (palette.isSet()) msg << " In its colours: " << palette.name << ".";
    if (recycled > 0) msg << " (" << recycled << " unused automatic looks made room.)";
    if (full) msg << " My looks is full: some parts got look A1 (free some My looks).";
    msg << " Double-click a part to change its look.";
    message (msg);
}

void SongTools::makeStarterShow (double atTime, StarterFrom from)
{
    auto& reaper = lights.getReaper();
    if (! reaper.isConnected()) { message (reaper.problem()); return; }
    if (starterBusy) { message ("Still listening to the song: a moment..."); return; }
    reload();
    const auto transport = reaper.transport();
    const double at = atTime >= 0.0 ? atTime : (transport.playing ? transport.playPosition : transport.editCursor);
    double start = 0.0, end = 0.0;
    if (! songSpan (at, start, end)) { message ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }
    const auto& data = tl;
    juce::String songName = "the song";
    for (const auto& m : data.markers) if (m.region && std::abs (m.time - start) < 1.0e-3) songName = m.name;

    // what the song has already: parts, part markers. Replaced only when the user says so
    int partMarks = 0, parts = 0;
    for (const auto& m : data.markers)
        if (! m.region && m.time >= start - 1.0e-3 && m.time < end && ! m.name.startsWith ("!") && m.name.trim().isNotEmpty()) ++partMarks;
    lights.readShow ([&] (const Show& s)
    {
        for (const auto& sg : s.songs) if (sg.name.equalsIgnoreCase (songName.trim())) parts = std::max (parts, (int) sg.parts.size());
        for (const auto& it : data.items)
            if (it.start < end - 0.05 && it.end > start + 0.05)
                if (const int song = songOfItem (it, s); juce::isPositiveAndBelow (song, (int) s.songs.size())) parts = std::max (parts, (int) s.songs[(size_t) song].parts.size());
    });
    const bool replacing = parts > 0 || partMarks > 0;
    if (replacing && from == StarterFrom::NewSong) return;
    if (replacing && from == StarterFrom::Menu)
    {
        juce::String what;
        if (parts > 0) what << parts << (parts == 1 ? " part" : " parts");
        if (partMarks > 0) what << (what.isEmpty() ? "" : " and ") << partMarks << (partMarks == 1 ? " marker" : " markers");
        const auto title = juce::String ("Replace the light show?");
        const auto text = songName + " has " + what + " already. A starter light show replaces its markers and parts with the ones "
                          "Hedron finds in the audio (and its snare and big-hit flashes). Z takes it back.";
        auto aliveFlag = alive;
        auto yes = [this, aliveFlag, at] { if (aliveFlag->load()) makeStarterShow (at, StarterFrom::Confirmed); };
        if (askReplace) askReplace (title, text, yes);
        else yes();
        return;
    }

    // the song's audio: its original if it has one, else the backing tracks (and the drums with them); the drums
    // on their own as well, from tracks (or, in the app, files) that say they're drums. Not the click, cues, samples
    std::vector<int> mixTracks, originalTracks, drumTracks;
    auto* app = reaper.appHost();
    for (const auto& t : reaper.audioTracks())
    {
        if (t.audioItems == 0) continue;
        auto role = app::guessRole (t.name);
        auto words = t.name;
        if (app != nullptr)
        {
            const auto& set = app->document().get();
            if (! juce::isPositiveAndBelow (t.index, (int) set.tracks.size())) continue;
            const auto& st = set.tracks[(size_t) t.index];
            role = st.role;
            bool inSong = false;
            for (const auto& c : st.clips)
                if (! c.muted && c.position < end && c.position + c.length > start)
                {
                    inSong = true;
                    words << " " << c.name << " " << juce::File (set.resolve (c.file)).getFileNameWithoutExtension();   // (not its folders)
                }
            if (! inSong) continue;
        }
        if (role == Role::Click || role == Role::Cues || role == Role::Samples) continue;
        if (saysDrums (words)) drumTracks.push_back (t.index);
        else if (role == Role::Original) originalTracks.push_back (t.index);
        else mixTracks.push_back (t.index);
    }
    if (originalTracks.empty()) mixTracks.insert (mixTracks.end(), drumTracks.begin(), drumTracks.end());
    else mixTracks = originalTracks;
    if (mixTracks.empty()) { message ("No audio in " + songName + " to listen to: put the song (its backing track or the original) on a track first."); return; }

    constexpr int sr = 22050;
    auto in = std::make_shared<SectionAudio>();
    in->sampleRate = sr;
    auto readInto = [&] (const std::vector<int>& tracks, std::vector<float>& sum)
    {
        std::vector<float> audio;
        for (int t : tracks)
        {
            if (! reaper.readTrackAudio (t, start, end, sr, audio)) continue;
            if (sum.size() < audio.size()) sum.resize (audio.size(), 0.0f);
            for (size_t i = 0; i < audio.size(); ++i) sum[i] += audio[i];
        }
    };
    readInto (mixTracks, in->mix);
    readInto (drumTracks, in->drums);
    // the song's bars (seconds from its start), the last one up to its end
    {
        std::vector<GridLine> lines;
        for (const auto& l : data.grid) if (l.time >= start - 1.0e-6 && l.time < end) lines.push_back (l);
        int beats = 0;
        for (const auto& l : lines) { if (l.beat == 0 && beats > 0) break; if (l.beat == 0 || beats > 0) ++beats; }
        in->beatsPerBar = std::max (1, beats);
        for (const auto& l : lines) if (l.beat == 0) in->bars.push_back (l.time - start);
        // past the grid REAPER gave (it covers the items): bars of the last bar's length
        const double barLen = in->bars.size() >= 2 ? in->bars.back() - in->bars[in->bars.size() - 2] : 0.0;
        if (barLen > 0.1) while (in->bars.back() + barLen < end - start + 1.0e-6) in->bars.push_back (in->bars.back() + barLen);
        if (! in->bars.empty() && in->bars.back() < end - start - 1.0e-3) in->bars.push_back (end - start);
    }
    if (in->bars.size() < 9) { message (songName + " is too short for a starter light show: it needs 8 bars of music or more."); return; }

    starterBusy = true;
    message ("Listening to " + songName + "...");
    const bool drumTrack = ! drumTracks.empty();
    juce::Thread::launch ([this, in, aliveFlag = alive, at, start, end, from, drumTrack, songName]
    {
        auto found = std::make_shared<SectionAnalysis> (findSongSections (*in, [aliveFlag] { return ! aliveFlag->load(); }));
        auto picks = std::make_shared<std::vector<DrumPick>>();
        if (drumTrack && ! found->cancelled) *picks = starterDrumPicks (*found, *in);
        juce::MessageManager::callAsync ([this, aliveFlag, in, found, picks, at, start, end, from, drumTrack, songName]
        {
            if (! aliveFlag->load()) return;   // (the tools are gone)
            auto& page = *this;
            page.starterBusy = false;
            if (found->cancelled) return;
            if (found->firstSoundBar < 0 || found->lastSoundBar - found->firstSoundBar + 1 < 8)
            {
                page.message (songName + " is too short (or too quiet) for a starter light show: it needs 8 bars of music or more.");
                return;
            }
            page.reload();
            // the markers, on the song's bars
            std::vector<TimelineMarker> markers;
            StarterParts starter;
            starter.drumTrack = drumTrack;
            for (const auto& [bar, words] : starterMarkers (*found))
            {
                TimelineMarker m;
                m.time = m.end = start + in->bars[(size_t) bar];
                m.name = words;
                markers.push_back (m);
                if (words != "End dark") starter.sections.add (words.upToFirstOccurrenceOf (" ", false, false));
            }
            // the flashes: snares and big hits, on the show's Snare and Big hit pads
            int snarePad = -1, bigPad = -1, flash0 = 96;
            page.lights.readShow ([&] (const Show& s) { snarePad = padCalled (s, "Snare"); bigPad = padCalled (s, "Big hit"); flash0 = s.midiIn.flashFirstNote; });
            starter.padsMissing = snarePad < 0 && bigPad < 0;
            if (! picks->empty() && ! starter.padsMissing && flash0 >= 0)
            {
                DrumFlashSettings fs;
                fs.pads[(size_t) DrumKind::Snare] = snarePad;
                fs.pads[(size_t) DrumKind::Crash] = bigPad;
                starter.flashes.add = drumPicksToNotes (*picks, page.tl.grid, fs, flash0, start, end);
                for (const auto& n : starter.flashes.add) (n.pitch == flash0 + snarePad ? starter.snares : starter.bigHits) += 1;
                // the song's old hits on those pads make way
                for (const auto& h : page.lanes.hits)
                    if (h.start >= start - 1.0e-3 && h.start < end && (h.pad == snarePad || h.pad == bigPad))
                        starter.flashes.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
            }
            page.buildPartsFromMarkers (at, markers, &starter);
            // right after + Song: show what was made
            if (from == StarterFrom::NewSong && page.onShowMe) page.onShowMe();
        });
    });
}
} // namespace sl::ui
