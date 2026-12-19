// Part of the app's logic (AppLogic.h): MIDI changes, the Helix, the editor of one change, the timeline's MIDI lanes.

#include "AppLogic.h"
#include "AudioOverview.h"
#include "AppLogicInternal.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace sl::app
{

//==============================================================================
std::vector<MidiChange> midiChanges (const SetTrack& track, const SongInfo& song)
{
    std::vector<MidiChange> out;
    auto inSong = [&song] (double t) { return t >= song.start - 1.0e-6 && t < song.end - 1.0e-6; };
    for (size_t i = 0; i < track.midiItems.size(); ++i)
    {
        const auto& item = track.midiItems[i];
        for (size_t k = 0; k < item.ccs.size(); ++k)
            if (const auto& cc = item.ccs[k]; inSong (cc.time))
            {
                const bool program = (cc.status & 0xF0) == 0xC0;
                out.push_back ({ program ? MidiChange::Kind::Program : MidiChange::Kind::Control, cc.time, cc.number, program ? 0 : cc.value, 0.0, (int) i, (int) k });
            }
        for (size_t k = 0; k < item.notes.size(); ++k)
            if (const auto& n = item.notes[k]; inSong (n.start))
                out.push_back ({ MidiChange::Kind::Note, n.start, n.pitch, n.velocity, juce::jmax (0.0, n.end - n.start), (int) i, (int) k });
    }
    std::stable_sort (out.begin(), out.end(), [] (const MidiChange& a, const MidiChange& b) { return a.time < b.time; });
    return out;
}

juce::String midiChangeText (const MidiChange& c)
{
    switch (c.kind)
    {
        case MidiChange::Kind::Program: return "Program " + juce::String (c.number);
        case MidiChange::Kind::Control: return "Control " + juce::String (c.number) + " = " + juce::String (c.value);
        case MidiChange::Kind::Note:    break;
    }
    return "Note " + juce::MidiMessage::getMidiNoteName (c.number, true, true, 3) + " (" + juce::String (c.number) + "), velocity " + juce::String (c.value);
}

HelixModel helixModel (const juce::String& trackName, const juce::String& deviceName)
{
    auto of = [] (const juce::String& name)
    {
        const auto n = name.toLowerCase();
        if (n.contains ("stomp")) return n.contains ("xl") ? HelixModel::Four : HelixModel::Three;
        if (n.contains ("helix") || n.contains ("hx effects") || n.contains ("hx fx")) return HelixModel::Four;
        return HelixModel::None;
    };
    if (const auto byDevice = of (deviceName); byDevice != HelixModel::None) return byDevice;
    // the device is something else (a MIDI interface the Helix hangs on) or isn't picked yet: the track's name says
    // it's a Helix, and which kind only if it says "Stomp"
    const auto n = trackName.toLowerCase();
    if (n.contains ("stomp")) return of (trackName);
    if (n.contains ("helix") || n.contains ("hx ") || n.endsWith ("hx") || n.contains ("line 6") || n.contains ("line6")) return HelixModel::Unknown;
    return HelixModel::None;
}

juce::String helixPresetName (int program, HelixModel model)
{
    const int perBank = model == HelixModel::Four ? 4 : model == HelixModel::Three ? 3 : 0;
    const int presets = model == HelixModel::Four ? 128 : 126;
    if (perBank == 0 || ! juce::isPositiveAndBelow (program, presets)) return {};
    return juce::String (program / perBank + 1).paddedLeft ('0', 2) + juce::String::charToString ((juce::juce_wchar) ('A' + program % perBank));
}

int helixPresetProgram (const juce::String& name, HelixModel model)
{
    const int perBank = model == HelixModel::Four ? 4 : model == HelixModel::Three ? 3 : 0;
    const auto t = name.trim().toUpperCase();
    if (perBank == 0 || t.length() < 2 || t.length() > 3) return -1;
    const auto digits = t.dropLastCharacters (1);
    const int letter = (int) t.getLastCharacter() - 'A';
    if (! digits.containsOnly ("0123456789") || ! juce::isPositiveAndBelow (letter, perBank)) return -1;
    const int program = (digits.getIntValue() - 1) * perBank + letter;
    return helixPresetName (program, model).isNotEmpty() && digits.getIntValue() >= 1 ? program : -1;
}

int helixFootswitch (int controller) { return controller >= 49 && controller <= 53 ? controller - 48 : 0; }
int helixFootswitchCC (int footswitch) { return footswitch >= 1 && footswitch <= 5 ? footswitch + 48 : -1; }
bool helixPressCC (int controller) { return controller >= 49 && controller <= 68; }

juce::String midiChangeText (const MidiChange& c, HelixModel model)
{
    const auto plain = midiChangeText (c);
    if (model == HelixModel::None) return plain;
    const auto lower = plain.substring (0, 1).toLowerCase() + plain.substring (1);
    if (c.kind == MidiChange::Kind::Program)
    {
        if (const auto name = helixPresetName (c.number, model); name.isNotEmpty()) return "Preset " + name + "  (" + lower + ")";
        if (model == HelixModel::Unknown && c.number < 126)
            return "Preset: program " + juce::String (c.number) + "  (" + helixPresetName (c.number, HelixModel::Four) + " on a Helix, "
                   + helixPresetName (c.number, HelixModel::Three) + " on an HX Stomp)";
        return plain;
    }
    if (c.kind == MidiChange::Kind::Control)
    {
        if (c.number == kHelixSnapshotCC && c.value <= 7) return "Snapshot " + juce::String (c.value + 1) + "  (" + lower + ")";
        if (c.number == kHelixSnapshotCC && (c.value == 8 || c.value == 9)) return juce::String (c.value == 8 ? "Next snapshot" : "Previous snapshot") + "  (" + lower + ")";
        if (const int fs = helixFootswitch (c.number); fs > 0) return "Footswitch " + juce::String (fs) + "  (" + lower + ")";
    }
    return plain;
}

double barBeatToTime (const TempoMap& tempo, double songStart, int bar, double beat)
{
    bar = juce::jmax (1, bar);
    beat = juce::jmax (1.0, beat);
    // far enough for the bar asked for, at any tempo: grow the window until the bar is in it
    for (double span = 120.0; span <= 7680.0; span *= 4.0)
    {
        const auto grid = tempo.grid (songStart - 1.0e-6, songStart + span);
        int bar0 = -1;
        const GridLine* barLine = nullptr;
        int beatsInBar = 0;
        for (const auto& l : grid)
        {
            if (bar0 < 0) { if (l.beat != 0) continue; bar0 = l.bar; }
            if (l.bar == bar0 + bar - 1) { if (l.beat == 0) barLine = &l; ++beatsInBar; }
            else if (l.bar > bar0 + bar - 1) break;
        }
        if (barLine == nullptr || grid.back().bar <= bar0 + bar - 1) continue;
        const double b = juce::jmin (beat, (double) beatsInBar + 0.999);
        return tempo.qnToTime (barLine->qn + (b - 1.0) * barLine->beatQN);
    }
    return songStart;
}

void timeToBarBeat (const TempoMap& tempo, double songStart, double seconds, int& bar, double& beat)
{
    bar = 1; beat = 1.0;
    int bar0 = -1;
    for (const auto& l : tempo.grid (songStart - 1.0e-6, songStart + 60.0))
        if (l.beat == 0) { bar0 = l.bar; break; }
    if (bar0 < 0 || seconds < songStart) return;
    for (double back : { 8.0, 60.0, 600.0 })
    {
        const auto g = tempo.grid (juce::jmax (0.0, seconds - back), seconds + 1.0e-6);
        if (g.empty()) continue;
        const auto& l = g.back();
        if (l.bar < bar0) return;
        bar = l.bar - bar0 + 1;
        const double frac = (tempo.timeToQN (seconds) - l.qn) / (l.beatQN > 0.0 ? l.beatQN : 1.0);
        beat = (double) (l.beat + 1) + juce::jlimit (0.0, 0.999, frac);
        beat = std::round (beat * 100.0) / 100.0;
        return;
    }
}

juce::String barBeatText (const TempoMap& tempo, double songStart, double seconds)
{
    int bar = 1; double beat = 1.0;
    timeToBarBeat (tempo, songStart, seconds, bar, beat);
    const bool whole = std::abs (beat - std::round (beat)) < 0.005;
    return "Bar " + juce::String (bar) + ", beat " + (whole ? juce::String (juce::roundToInt (beat)) : juce::String (beat, 2));
}

void addMidiChange (SetTrack& track, const SongInfo& song, const MidiChange& c)
{
    TimelineItem* item = nullptr;
    for (auto& it : track.midiItems)
        if (c.time >= it.start - 1.0e-6 && c.time < it.end) { item = &it; break; }
    if (item == nullptr)
    {
        TimelineItem it;
        it.start = juce::jmin (song.start, c.time);
        it.end = juce::jmax (song.end, c.time + 1.0);
        // not over its neighbours
        for (const auto& other : track.midiItems)
        {
            if (other.end <= c.time) it.start = juce::jmax (it.start, other.end);
            if (other.start > c.time) it.end = juce::jmin (it.end, other.start);
        }
        it.name = track.name + " - " + song.name;
        track.midiItems.push_back (it);
        std::stable_sort (track.midiItems.begin(), track.midiItems.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
        for (auto& candidate : track.midiItems)
            if (c.time >= candidate.start - 1.0e-6 && c.time < candidate.end) { item = &candidate; break; }
        if (item == nullptr) return;
    }
    if (c.kind == MidiChange::Kind::Note)
    {
        TimelineNote n;
        n.start = c.time;
        n.end = c.time + juce::jmax (0.02, c.length);
        n.pitch = juce::jlimit (0, 127, c.number);
        n.velocity = juce::jlimit (1, 127, c.value);
        item->notes.push_back (n);
        std::stable_sort (item->notes.begin(), item->notes.end(), [] (const TimelineNote& a, const TimelineNote& b) { return a.start < b.start; });
    }
    else
    {
        TimelineCC cc;
        cc.time = c.time;
        cc.number = juce::jlimit (0, 127, c.number);
        cc.value = c.kind == MidiChange::Kind::Program ? 0 : juce::jlimit (0, 127, c.value);
        cc.status = c.kind == MidiChange::Kind::Program ? 0xC0 : 0xB0;
        item->ccs.push_back (cc);
        std::stable_sort (item->ccs.begin(), item->ccs.end(), [] (const TimelineCC& a, const TimelineCC& b) { return a.time < b.time; });
    }
}

void removeMidiChange (SetTrack& track, const MidiChange& c)
{
    if (! juce::isPositiveAndBelow (c.item, (int) track.midiItems.size())) return;
    auto& item = track.midiItems[(size_t) c.item];
    if (c.kind == MidiChange::Kind::Note)
    {
        if (juce::isPositiveAndBelow (c.index, (int) item.notes.size())) item.notes.erase (item.notes.begin() + c.index);
    }
    else if (juce::isPositiveAndBelow (c.index, (int) item.ccs.size()))
        item.ccs.erase (item.ccs.begin() + c.index);
}

std::vector<juce::MidiMessage> midiChangeMessages (const MidiChange& c, int channel)
{
    channel = juce::jlimit (1, 16, channel);
    switch (c.kind)
    {
        case MidiChange::Kind::Program: return { juce::MidiMessage::programChange (channel, juce::jlimit (0, 127, c.number)) };
        case MidiChange::Kind::Control: return { juce::MidiMessage::controllerEvent (channel, juce::jlimit (0, 127, c.number), juce::jlimit (0, 127, c.value)) };
        case MidiChange::Kind::Note:    break;
    }
    return { juce::MidiMessage::noteOn (channel, juce::jlimit (0, 127, c.number), (juce::uint8) juce::jlimit (1, 127, c.value)),
             juce::MidiMessage::noteOff (channel, juce::jlimit (0, 127, c.number)) };
}

juce::String sendMidiChangeNow (const SetTrack& track, const MidiChange& c, HelixModel model,
                                const std::function<bool (const juce::String&, const std::vector<juce::MidiMessage>&)>& send)
{
    if (track.midiDevice.isEmpty()) return "The track has no device yet: pick it on the Set tab, in the track's row.";
    const bool ok = send != nullptr && send (track.midiDevice, midiChangeMessages (c, track.midiChannel > 0 ? track.midiChannel : 1));
    return ok ? "Sent " + midiChangeText (c, model) + " to " + track.midiDevice + "." : "\"" + track.midiDevice + "\" isn't connected.";
}

//==============================================================================
// The editor of one change

MidiChange midiChangeFromFields (int what, const juce::String& numberText, const juce::String& valueText, HelixModel model)
{
    MidiChange c;
    const auto typed = numberText.trim();
    const int n = typed.getIntValue();
    if (what == kWhatPreset)
    {
        // "02B" as the device shows it, or the program's number
        const int byName = helixPresetProgram (typed, model);
        c.kind = MidiChange::Kind::Program;
        c.number = byName >= 0 ? byName : juce::jlimit (0, 127, n);
    }
    else if (what == kWhatSnapshot)
    {
        c.kind = MidiChange::Kind::Control;
        c.number = kHelixSnapshotCC;
        c.value = juce::jlimit (1, 8, n) - 1;
    }
    else if (what == kWhatFootswitch)
    {
        c.kind = MidiChange::Kind::Control;
        c.number = helixFootswitchCC (juce::jlimit (1, 5, n));
        c.value = 127;
    }
    else
    {
        c.kind = what == kWhatControl ? MidiChange::Kind::Control : what == kWhatNote ? MidiChange::Kind::Note : MidiChange::Kind::Program;
        c.number = juce::jlimit (0, 127, n);
        c.value = c.kind == MidiChange::Kind::Program ? 0 : juce::jlimit (c.kind == MidiChange::Kind::Note ? 1 : 0, 127, valueText.trim().getIntValue());
    }
    return c;
}

juce::String midiFieldsProblem (int what, const juce::String& numberText, const juce::String& valueText, HelixModel model)
{
    const auto typed = numberText.trim(), val = valueText.trim();
    auto inRange = [] (const juce::String& s, int lo, int hi) { return s.isNotEmpty() && s.containsOnly ("0123456789") && s.length() <= 3 && s.getIntValue() >= lo && s.getIntValue() <= hi; };
    switch (what)
    {
        case kWhatPreset:
        {
            if (helixPresetProgram (typed, model) >= 0 || inRange (typed, 0, 127)) return {};
            if (model == HelixModel::Four || model == HelixModel::Three)
                return "No preset " + (typed.isEmpty() ? juce::String ("there") : typed.toUpperCase()) + " on " + (model == HelixModel::Three ? "an HX Stomp: 01A to 42C." : "a Helix: 01A to 32D.");
            return "Type the program's number, 0 to 127 (0 is 01A). Which preset that is depends on the model: pick the device to see it.";
        }
        case kWhatSnapshot:   return inRange (typed, 1, 8) ? juce::String() : juce::String ("Snapshots go from 1 to 8.");
        case kWhatFootswitch: return inRange (typed, 1, 5) ? juce::String() : juce::String ("Footswitches go from 1 to 5.");
        case kWhatControl:
            if (! inRange (typed, 0, 127)) return "Controllers go from 0 to 127.";
            return inRange (val, 0, 127) ? juce::String() : juce::String ("Values go from 0 to 127.");
        case kWhatNote:
            if (! inRange (typed, 0, 127)) return "Notes go from 0 to 127 (60 is C3).";
            return inRange (val, 1, 127) ? juce::String() : juce::String ("Velocity goes from 1 to 127.");
        default:
            return inRange (typed, 0, 127) ? juce::String() : juce::String ("Programs go from 0 to 127.");
    }
}

void midiChangeToFields (const MidiChange& c, HelixModel model, int& what, juce::String& number, juce::String& value)
{
    // in the Helix's words when it has some for this change, else as plain numbers
    const bool helix = model != HelixModel::None;
    value = juce::String (c.value);
    if (helix && c.kind == MidiChange::Kind::Program)
    {
        what = kWhatPreset;
        const auto name = helixPresetName (c.number, model);
        number = name.isNotEmpty() ? name : juce::String (c.number);
    }
    else if (helix && c.kind == MidiChange::Kind::Control && c.number == kHelixSnapshotCC && c.value <= 7)
    {
        what = kWhatSnapshot;
        number = juce::String (c.value + 1);
    }
    else if (helix && c.kind == MidiChange::Kind::Control && helixFootswitch (c.number) > 0)
    {
        what = kWhatFootswitch;
        number = juce::String (helixFootswitch (c.number));
    }
    else
    {
        what = c.kind == MidiChange::Kind::Program ? kWhatProgram : c.kind == MidiChange::Kind::Control ? kWhatControl : kWhatNote;
        number = juce::String (c.number);
    }
}

juce::String midiNumberCaption (int what, HelixModel model)
{
    switch (what)
    {
        case kWhatPreset:     return helixPresetName (0, model).isNotEmpty() ? "Preset (01A) or program" : "Program (0 = 01A)";
        case kWhatSnapshot:   return "Snapshot (1 to 8)";
        case kWhatFootswitch: return "Footswitch (1 to 5)";
        case kWhatControl:    return "Controller";
        case kWhatNote:       return "Note (60 = C3)";
        default:              return "Program";
    }
}

juce::String midiChangeHint (int what, const MidiChange& c, HelixModel model)
{
    if (what == kWhatPreset)
    {
        const auto name = helixPresetName (c.number, model);
        if (name.isNotEmpty()) return "Sends program " + juce::String (c.number) + ": preset " + name + ". (A device set to show 000, 001... shows " + juce::String (c.number).paddedLeft ('0', 3) + ".)";
        if (model == HelixModel::Unknown && c.number < 126)
            return "Sends program " + juce::String (c.number) + ": preset " + helixPresetName (c.number, HelixModel::Four) + " on a Helix (four to a bank), "
                   + helixPresetName (c.number, HelixModel::Three) + " on an HX Stomp (three). Pick the device under Sends to: then Hedron knows which.";
        return "Sends program " + juce::String (c.number) + ".";
    }
    if (what == kWhatSnapshot) return "Sends control 69 = " + juce::String (c.value) + ": snapshot " + juce::String (c.value + 1) + " of the preset that's on.";
    if (what == kWhatFootswitch) return "Sends control " + juce::String (c.number) + ": a press on footswitch " + juce::String (helixFootswitch (c.number))
                                        + ". (A Helix's switches 7 to 11: Control change 54 to 58.)";
    if (model != HelixModel::None && midiChangeText (c, model) != midiChangeText (c)) return "On the Helix: " + midiChangeText (c, model).upToFirstOccurrenceOf ("  (", false, false) + ".";
    return {};
}

//==============================================================================
// The timeline's MIDI lanes

juce::String midiChangeLabel (const MidiChange& c, HelixModel model, bool shortForm)
{
    const bool helix = model != HelixModel::None;
    const auto n = juce::String (c.number);
    switch (c.kind)
    {
        case MidiChange::Kind::Program:
            if (const auto name = helixPresetName (c.number, model); helix && name.isNotEmpty()) return shortForm ? name : "Preset " + name;
            return (shortForm ? "PC " : "Program ") + n;
        case MidiChange::Kind::Control:
            if (helix && c.number == kHelixSnapshotCC && c.value <= 7) return (shortForm ? "Snap " : "Snapshot ") + juce::String (c.value + 1);
            if (helix && c.number == kHelixSnapshotCC && (c.value == 8 || c.value == 9))
                return shortForm ? (c.value == 8 ? "Snap +" : "Snap -") : (c.value == 8 ? "Next snapshot" : "Previous snapshot");
            if (const int fs = helixFootswitch (c.number); helix && fs > 0) return (shortForm ? "FS " : "Footswitch ") + juce::String (fs);
            return shortForm ? "CC " + n + "=" + juce::String (c.value) : "Control " + n + " = " + juce::String (c.value);
        case MidiChange::Kind::Note:
            break;
    }
    const auto name = juce::MidiMessage::getMidiNoteName (c.number, true, true, 3);
    return shortForm ? name : "Note " + name;
}

juce::String midiLaneName (const juce::String& trackName)
{
    auto name = trackName.trim();
    for (const char* front : { "midi in ", "midi out ", "midi - ", "midi: ", "midi-", "midi " })
        if (name.startsWithIgnoreCase (front) && name.length() > (int) std::strlen (front)) { name = name.substring ((int) std::strlen (front)).trim(); break; }
    for (const char* back : { " (midi)", " - midi", " midi" })
        if (name.endsWithIgnoreCase (back) && name.length() > (int) std::strlen (back)) { name = name.dropLastCharacters ((int) std::strlen (back)).trim(); break; }
    const bool onlyMidiWords = name.equalsIgnoreCase ("in") || name.equalsIgnoreCase ("out") || name.equalsIgnoreCase ("midi");
    return name.isNotEmpty() && ! onlyMidiWords ? name : trackName.trim();
}

std::vector<MidiChange> allMidiChanges (const SetTrack& track)
{
    SongInfo everything;
    everything.start = -1.0e12;
    everything.end = 1.0e12;
    return midiChanges (track, everything);
}

bool findMidiChange (const SetTrack& track, MidiChange& c)
{
    for (const auto& have : allMidiChanges (track))
        if (have.kind == c.kind && have.number == c.number && (c.kind == MidiChange::Kind::Program || have.value == c.value)
            && std::abs (have.time - c.time) < 1.0e-6)
        {
            c.item = have.item;
            c.index = have.index;
            if (c.kind == MidiChange::Kind::Note) c.length = have.length;
            return true;
        }
    return false;
}

namespace
{
    SetTrack* midiTrack (ShowSet& set, int track)
    {
        if (! juce::isPositiveAndBelow (track, (int) set.tracks.size())) return nullptr;
        auto& t = set.tracks[(size_t) track];
        return t.kind == SetTrack::Kind::Midi ? &t : nullptr;
    }

    /** Takes the changes out (each found again first), the later ones in an item first so the indices hold. */
    bool takeOut (SetTrack& t, std::vector<MidiChange> found)
    {
        for (auto& c : found) if (! findMidiChange (t, c)) return false;
        std::sort (found.begin(), found.end(), [] (const MidiChange& a, const MidiChange& b) { return a.item != b.item ? a.item > b.item : a.index > b.index; });
        for (const auto& c : found) removeMidiChange (t, c);
        return true;
    }

    const char* const notInASong = "Changes go inside a song: here is between songs.";
    const char* const gone = "That change isn't there any more.";
    const char* const noTrack = "That MIDI track isn't in the set any more.";
}

juce::String addMidiChangeAt (ShowSet& set, int track, const MidiChange& c)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    const auto songs = songsOf (set);
    const int s = songContaining (songs, c.time);
    if (s < 0) return notInASong;
    if (auto same = c; findMidiChange (*t, same)) return "That change is there already.";
    addMidiChange (*t, songs[(size_t) s], c);
    return {};
}

juce::String replaceMidiChange (ShowSet& set, int track, const MidiChange& old, const MidiChange& now)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    const auto songs = songsOf (set);
    const int s = songContaining (songs, now.time);
    if (s < 0) return notInASong;
    if (! takeOut (*t, { old })) return gone;
    addMidiChange (*t, songs[(size_t) s], now);
    return {};
}

juce::String removeMidiChanges (ShowSet& set, int track, const std::vector<MidiChange>& which)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    if (which.empty()) return {};
    return takeOut (*t, which) ? juce::String() : juce::String (gone);
}

juce::String moveMidiChanges (ShowSet& set, int track, const std::vector<MidiChange>& which, double dt, std::vector<MidiChange>* moved)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    if (which.empty()) return {};
    if (! takeOut (*t, which)) return gone;
    const auto songs = songsOf (set);
    if (moved != nullptr) moved->clear();
    for (auto c : which)
    {
        // it stays in its song (a change between songs goes where it's put)
        const int s = songContaining (songs, c.time);
        double to = c.time + dt;
        if (s >= 0) to = juce::jlimit (songs[(size_t) s].start, std::max (songs[(size_t) s].start, songs[(size_t) s].end - 0.001), to);
        to = std::max (0.0, to);
        c.time = to;
        SongInfo home;
        if (s >= 0) home = songs[(size_t) s];
        else { home.start = to; home.end = to + 1.0; }
        addMidiChange (*t, home, c);
        if (moved != nullptr) moved->push_back (c);
    }
    return {};
}

} // namespace sl::app
