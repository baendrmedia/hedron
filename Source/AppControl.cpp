#include "AppControl.h"

namespace sl::app
{

juce::String controlName (Control c)
{
    switch (c)
    {
        case Control::PlayStop:   return "Play / stop";
        case Control::Play:       return "Play";
        case Control::Stop:       return "Stop";
        case Control::NextSong:   return "Next song";
        case Control::PrevSong:   return "Previous song";
        case Control::NextPart:   return "Next part";
        case Control::PrevPart:   return "Previous part";
        case Control::HelixAgain: return "Helix again";
        case Control::Panic:      return "Stop + blackout";
        case Control::Record:     return "Record";
        default: break;
    }
    if ((int) c >= (int) Control::Pad1 && (int) c < kControls) return "Sample pad " + juce::String ((int) c - (int) Control::Pad1 + 1);
    return {};
}

juce::String controlHint (Control c)
{
    switch (c)
    {
        case Control::PlayStop:   return "plays the set from where it is, or stops it at once";
        case Control::Play:       return "plays (does nothing while it plays)";
        case Control::Stop:       return "stops at once, the set goes to the start of the song";
        case Control::NextSong:   return "the next song's start";
        case Control::PrevSong:   return "the start of this song, again: the song before";
        case Control::NextPart:   return "the lights and the set go to the next part";
        case Control::PrevPart:   return "the lights and the set go to the part before";
        case Control::HelixAgain: return "sends this part's sounds to the devices again";
        case Control::Panic:      return "press twice within a second: stops, lights out";
        case Control::Record:     return "REC on (ready: PLAY records) or off (the take ends, the set plays on)";
        default: break;
    }
    return "fires the pad (a hold pad plays while the pedal is down)";
}

juce::String ControlTrigger::text() const
{
    const auto ch = channel > 0 ? " ch " + juce::String (channel) : juce::String();
    switch (kind)
    {
        case Kind::CC:      return "CC " + juce::String (number) + ch;
        case Kind::Note:    return "Note " + juce::String (number) + " (" + juce::MidiMessage::getMidiNoteName (number, true, true, 3) + ")" + ch;
        case Kind::Program: return "Program " + juce::String (number + 1) + ch;
        case Kind::None:    break;
    }
    return "-";
}

ControlTrigger ControlTrigger::from (const juce::MidiMessage& m)
{
    if (m.isController() && m.getControllerValue() >= 64 && m.getControllerNumber() < 120) return { Kind::CC, m.getControllerNumber(), 0 };
    if (m.isNoteOn()) return { Kind::Note, m.getNoteNumber(), 0 };
    if (m.isProgramChange()) return { Kind::Program, m.getProgramChangeNumber(), 0 };
    return {};
}

ControlTrigger ControlTrigger::of (const juce::MidiMessage& m, bool& down)
{
    down = true;
    if (m.isController() && m.getControllerNumber() < 120) { down = m.getControllerValue() >= 64; return { Kind::CC, m.getControllerNumber(), 0 }; }
    if (m.isNoteOnOrOff()) { down = m.isNoteOn(); return { Kind::Note, m.getNoteNumber(), 0 }; }
    if (m.isProgramChange()) return { Kind::Program, m.getProgramChangeNumber(), 0 };
    return {};
}

Learned learnPedal (const std::vector<LearnStep>& steps, double nowMs, double heldMs)
{
    const LearnStep* first = nullptr;
    for (const auto& s : steps)
    {
        if (s.what.kind == ControlTrigger::Kind::None) continue;
        if (first == nullptr)
        {
            if (s.what.kind == ControlTrigger::Kind::Note && ! s.down) continue;   // the end of a note played before
            first = &s;
            auto t = s.what;
            t.everyPress = false;
            if (t.kind != ControlTrigger::Kind::CC) return { true, t };
            if (! s.down) { t.everyPress = true; return { true, t }; }             // it was on: this press switched it off
            continue;
        }
        if (s.what == first->what && ! s.down)                                      // let go: on while held
        {
            auto t = first->what;
            t.everyPress = s.ms - first->ms > heldMs;
            return { true, t };
        }
    }
    if (first != nullptr && nowMs - first->ms > heldMs)
    {
        auto t = first->what;
        t.everyPress = true;                                                        // it stays on: the next press switches it off
        return { true, t };
    }
    return {};
}

ControlMap ControlMap::defaults()
{
    ControlMap m;
    auto cc = [&m] (Control c, int number) { m.triggers[(size_t) c] = { ControlTrigger::Kind::CC, number, 0 }; };
    cc (Control::PlayStop, 24);
    cc (Control::NextSong, 25);
    cc (Control::PrevSong, 26);
    cc (Control::Panic, 27);
    cc (Control::NextPart, 20);
    cc (Control::PrevPart, 21);
    return m;
}

juce::var ControlMap::toVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("input", input);
    juce::Array<juce::var> list;
    for (const auto& t : triggers)
    {
        auto* e = new juce::DynamicObject();
        e->setProperty ("kind", (int) t.kind);
        e->setProperty ("number", t.number);
        e->setProperty ("channel", t.channel);
        if (t.everyPress) e->setProperty ("everyPress", true);
        list.add (juce::var (e));
    }
    o->setProperty ("triggers", list);
    o->setProperty ("version", 2);   // 2: Record before the pads
    return juce::var (o);
}

ControlMap ControlMap::fromVar (const juce::var& v)
{
    auto m = defaults();
    if (! v.isObject()) return m;
    m.input = v["input"].toString();
    // (saved before there was Record: the pads came right after Stop + blackout)
    const bool before = (int) v.getProperty ("version", 1) < 2;
    if (const auto* list = v["triggers"].getArray())
        for (int i = 0; i < juce::jmin (kControls, list->size()); ++i)
        {
            const auto& e = list->getReference (i);
            const int to = before && i >= (int) Control::Record ? i + 1 : i;
            if (to >= kControls) continue;
            auto& t = m.triggers[(size_t) to];
            t.kind = (ControlTrigger::Kind) juce::jlimit (0, 3, (int) e["kind"]);
            t.number = juce::jlimit (0, 127, (int) e["number"]);
            t.channel = juce::jlimit (0, 16, (int) e["channel"]);
            t.everyPress = t.kind == ControlTrigger::Kind::CC && (bool) e["everyPress"];
        }
    return m;
}

void ControlMap::learn (Control c, const ControlTrigger& t)
{
    if (t.kind != ControlTrigger::Kind::None)
        for (auto& other : triggers)
            if (other == t) other = {};
    triggers[(size_t) c] = t;
}

bool ControlMap::uses (const juce::MidiMessage& m) const
{
    bool down = true;
    const auto what = ControlTrigger::of (m, down);
    if (what.kind == ControlTrigger::Kind::None) return false;
    const int channel = juce::jlimit (1, 16, m.getChannel());
    for (const auto& t : triggers)
        if (t.kind == what.kind && t.number == what.number && (t.channel == 0 || t.channel == channel)) return true;
    return false;
}

bool ControlReader::read (const ControlMap& map, const juce::MidiMessage& m, Hit& hit)
{
    ControlTrigger::Kind kind = ControlTrigger::Kind::None;
    int number = 0;
    bool down = true;
    const int channel = juce::jlimit (1, 16, m.getChannel());
    if (m.isController())
    {
        number = m.getControllerNumber();
        auto& was = last[(size_t) ((channel - 1) * 128 + number)];
        const auto now = (juce::uint8) m.getControllerValue();
        const bool rising = now >= 64 && was < 64, falling = now < 64 && was >= 64;
        was = now;
        kind = ControlTrigger::Kind::CC;
        down = rising;
        if (! rising && ! falling)
        {
            // the same side of 64 again: a switch that sends one fixed value on every press (a Helix command with a
            // set value) is pressed each time; a pedal that's on while held isn't
            for (int i = 0; i < kControls; ++i)
            {
                const auto& t = map.triggers[(size_t) i];
                if (t.kind == kind && t.number == number && (t.channel == 0 || t.channel == channel) && t.everyPress)
                {
                    hit = { (Control) i, true };
                    return true;
                }
            }
            return false;
        }
    }
    else if (m.isNoteOnOrOff())
    {
        kind = ControlTrigger::Kind::Note;
        number = m.getNoteNumber();
        down = m.isNoteOn();
    }
    else if (m.isProgramChange())
    {
        kind = ControlTrigger::Kind::Program;
        number = m.getProgramChangeNumber();
    }
    else
        return false;

    for (int i = 0; i < kControls; ++i)
    {
        const auto& t = map.triggers[(size_t) i];
        if (t.kind == kind && t.number == number && (t.channel == 0 || t.channel == channel))
        {
            // a latching pedal: on or off, each change is a press, and it is never "let go"
            hit = { (Control) i, down || (kind == ControlTrigger::Kind::CC && t.everyPress) };
            return true;
        }
    }
    return false;
}

bool changesDevice (const juce::MidiMessage& m)
{
    if (m.isProgramChange()) return true;
    return m.isController() && (m.getControllerNumber() == kHelixSnapshotCC || helixPressCC (m.getControllerNumber()));
}

bool ControlReader::bounced (Control c, double nowMs)
{
    if ((int) c < 0 || (int) c >= (int) Control::Pad1) return false;
    auto& was = pressedMs[(size_t) c];
    if (was > 0.0 && nowMs >= was && nowMs - was < bounceMs) return true;
    was = nowMs;
    return false;
}

//==============================================================================
MidiSeen MidiSeen::of (const juce::MidiMessage& m, double ms, juce::int64 when)
{
    MidiSeen s;
    s.size = m.getRawDataSize();
    std::memcpy (s.data, m.getRawData(), (size_t) juce::jlimit (0, 3, s.size));
    s.ms = ms;
    s.when = when;
    return s;
}

juce::MidiMessage MidiSeen::message() const
{
    if (size < 1 || size > 3 || data[0] < 0x80 || data[0] == 0xf0) return {};
    return juce::MidiMessage (data, size);
}

juce::String MidiSeen::what() const
{
    if (size < 1) return "-";
    const int status = data[0], type = status & 0xf0, a = data[1], b = data[2];
    auto note = [] (int n) { return "Note " + juce::String (n) + " (" + juce::MidiMessage::getMidiNoteName (n, true, true, 3) + ")"; };
    switch (type)
    {
        case 0x80: return note (a) + " off";
        case 0x90: return b == 0 ? note (a) + " off" : note (a) + " on, velocity " + juce::String (b);
        case 0xa0: return "Aftertouch " + note (a) + " = " + juce::String (b);
        case 0xb0:
        {
            juce::String t = "CC " + juce::String (a) + " = " + juce::String (b);
            if (a == kHelixSnapshotCC && b <= 7) t << " (Helix snapshot " << (b + 1) << ")";
            else if (a == kHelixSnapshotCC && (b == 8 || b == 9)) t << (b == 8 ? " (Helix: next snapshot)" : " (Helix: previous snapshot)");
            return t;
        }
        case 0xc0: return "Program " + juce::String (a + 1);
        case 0xd0: return "Channel pressure " + juce::String (a);
        case 0xe0: return "Pitch bend " + juce::String (a | (b << 7));
        default: break;
    }
    switch (status)
    {
        case 0xf0: return "SysEx (" + juce::String (size) + " bytes)";
        case 0xf2: return "Song position";
        case 0xf3: return "Song select " + juce::String (a + 1);
        case 0xfa: return "Start";
        case 0xfb: return "Continue";
        case 0xfc: return "Stop";
        case 0xff: return "Reset";
        default: break;
    }
    return "MIDI " + juce::String::toHexString (data, juce::jlimit (1, 3, size));
}

juce::String MidiSeen::channel() const
{
    return size >= 1 && data[0] >= 0x80 && data[0] < 0xf0 ? "ch " + juce::String ((data[0] & 0x0f) + 1) : juce::String();
}

juce::String MidiSeen::done() const
{
    const auto name = control != Control::count ? controlName (control) : juce::String();
    switch (did)
    {
        case Did::Command:    return name;
        case Did::Pad:        return "Sample pad " + juce::String (pad + 1);
        case Did::Drum:       return "a drum, played live";
        case Did::Release:    return name.isEmpty() ? juce::String ("let go") : "let go (" + name + ")";
        case Did::Repeat:     return data[2] >= 64 ? juce::String ("not a press: the pedal was down already") : juce::String ("not a press: the pedal was up already");
        case Did::Learn:      return "for Learn";
        case Did::Echo:       return "ignored: Helix echo";
        case Did::Bounce:     return "ignored: the same press twice at once";
        case Did::OtherInput: return "ignored: not the foot switch's input";
        case Did::NoInput:    return "ignored: no input chosen for the foot switch";
        case Did::Nothing:    break;
    }
    return {};
}

juce::String MidiSeen::time() const
{
    const juce::Time t (when);
    return t.formatted ("%H:%M:%S") + "." + juce::String (t.getMilliseconds() / 10).paddedLeft ('0', 2);
}

juce::String MidiSeen::line() const
{
    const auto dot = juce::String::fromUTF8 (" \xc2\xb7 ");
    auto l = time() + "  " + what();
    if (const auto ch = channel(); ch.isNotEmpty()) l << dot << ch;
    if (from.isNotEmpty()) l << dot << from;
    if (const auto d = done(); d.isNotEmpty()) l << "  " << (acted() ? juce::String::fromUTF8 ("\xe2\x86\x92 ") : juce::String()) << d;
    return l;
}

void MidiMonitor::add (const MidiSeen& s)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    ring[(size_t) next] = s;
    next = (next + 1) % kKept;
    held = juce::jmin (kKept, held + 1);
    ++added;
}

std::vector<MidiSeen> MidiMonitor::latest (int most) const
{
    std::vector<MidiSeen> out;
    const juce::SpinLock::ScopedLockType sl (lock);
    const int n = juce::jmin (held, juce::jmax (0, most));
    out.reserve ((size_t) n);
    for (int i = 1; i <= n; ++i) out.push_back (ring[(size_t) ((next - i + kKept) % kKept)]);
    return out;
}

void MidiMonitor::clear()
{
    const juce::SpinLock::ScopedLockType sl (lock);
    held = 0;
    ++added;
}

juce::uint64 MidiMonitor::count() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return added;
}

bool echoesWithChanges (const std::vector<MidiSeen>& seen, const ControlTrigger& t, const juce::String& input)
{
    if (t.kind != ControlTrigger::Kind::CC) return false;
    auto fromIt = [&input] (const MidiSeen& s) { return input.isEmpty() || s.from == input; };
    auto isPedal = [&t] (const juce::MidiMessage& m)
    {
        return m.isController() && m.getControllerNumber() == t.number && (t.channel == 0 || t.channel == m.getChannel());
    };
    // the Helix's own snapshot or preset change: a program change, or control 69
    auto isChange = [&isPedal] (const juce::MidiMessage& m)
    {
        return ! isPedal (m) && (m.isProgramChange() || (m.isController() && m.getControllerNumber() == kHelixSnapshotCC));
    };
    for (const auto& s : seen)
    {
        if (! fromIt (s) || ! isPedal (s.message())) continue;
        if (s.did == MidiSeen::Did::Echo) return true;
        for (const auto& c : seen)
            if (&c != &s && fromIt (c) && isChange (c.message()) && echoTime (s.ms, c.ms)) return true;
    }
    return false;
}

//==============================================================================
double songSoundEnd (const ShowSet& set, const std::vector<SongInfo>& songs, int song)
{
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return 0.0;
    const auto& sg = songs[(size_t) song];
    const double until = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : std::numeric_limits<double>::infinity();
    double own = -1.0, any = -1.0;
    for (const auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.muted) continue;
        for (const auto& c : t.clips)
        {
            if (c.muted || c.position < sg.start - kSongStartSnap || c.position >= until - kSongStartSnap) continue;
            const double end = c.position + c.length;
            any = std::max (any, end);
            if (t.role != Role::Click && t.role != Role::Cues) own = std::max (own, end);
        }
    }
    const double end = own >= 0.0 ? own : any >= 0.0 ? any : sg.end;
    return std::max (sg.start, end);
}

int songAtPlace (const ShowSet& set, const std::vector<SongInfo>& songs, double position)
{
    const int song = songAt (songs, position);
    if (song + 1 < (int) songs.size())
    {
        const double entry = set.songEntry (songs[(size_t) song + 1].start, song >= 0 ? songs[(size_t) song].start : -1.0e18);
        if (position >= entry - kSongStartSnap) return song + 1;
    }
    return song;
}

StageView stageView (const ShowSet& set, const std::vector<double>& songStarts, double position, int firstPartNote, int firstPadNote)
{
    StageView v;
    const auto songs = songsOf (set);
    v.songs = (int) songs.size();
    v.song = songAtPlace (set, songs, position);
    {
        // to the end of the last song that is played tonight, without the songs left out on the way
        const int last = songTonight (set, songs, v.songs - 1, -1);
        double left = (songs.empty() ? set.length() : last < 0 ? position : std::max (songSoundEnd (set, songs, last), songs[(size_t) last].start)) - position;
        for (int i = std::max (0, v.song + 1); i < last; ++i)
            if (notTonight (set, songs[(size_t) i])) left -= songs[(size_t) i].end - songs[(size_t) i].start;
        v.setLeft = std::max (0.0, left);
    }
    if (v.song < 0)
    {
        if (const int first = songTonight (set, songs, 0, +1); first >= 0)
        {
            v.next = first; v.nextName = songs[(size_t) first].name; v.nextWaits = false; v.nextIn = songs[0].start - position;
        }
        return v;
    }
    v.notTonight = notTonight (set, songs[(size_t) v.song]);
    const auto& sg = songs[(size_t) v.song];
    v.songName = sg.name;
    // where the song itself starts: the player's list is in the order of the set's regions, as the markers are
    double begins = sg.start;
    {
        size_t r = 0;
        for (size_t i = 0; i < set.markers.size(); ++i)
        {
            if (! set.markers[i].region) continue;
            if ((int) i == sg.marker && r < songStarts.size()) begins = juce::jlimit (sg.start, std::max (sg.start, sg.end), songStarts[r]);
            ++r;
        }
    }
    const double soundEnd = std::max (begins, songSoundEnd (set, songs, v.song));
    v.songTime = position - begins;
    v.songLength = soundEnd - begins;
    v.songLeft = std::max (0.0, soundEnd - position);
    v.soundOver = position >= soundEnd - 1.0e-6 && soundEnd > begins;
    v.progress = soundEnd > sg.start ? juce::jlimit (0.0, 1.0, (position - sg.start) / (soundEnd - sg.start)) : 0.0;
    v.barFrom = sg.start; v.barTo = soundEnd;
    if (const int nextAt = songTonight (set, songs, v.song + 1, +1); nextAt >= 0)
    {
        const auto& nx = songs[(size_t) nextAt];
        v.next = nextAt;
        v.nextName = nx.name;
        v.nextIn = std::max (0.0, songs[(size_t) v.song + 1].start - position);
        const auto* o = juce::isPositiveAndBelow (sg.marker, (int) set.markers.size()) ? set.findOptions (set.markers[(size_t) sg.marker].number) : nullptr;
        v.nextWaits = o == nullptr || ! o->goOn;
    }
    // the part changes: the Hedron track's part notes in the song
    if (const int h = set.hedronTrack(); h >= 0 && soundEnd > sg.start)
    {
        const double until = v.song + 1 < v.songs ? songs[(size_t) v.song + 1].start : std::numeric_limits<double>::infinity();
        for (const auto& it : set.tracks[(size_t) h].midiItems)
            for (const auto& n : it.notes)
                if (! n.muted && n.pitch >= firstPartNote && n.pitch < firstPadNote && n.start >= sg.start - kSongStartSnap && n.start < until - kSongStartSnap
                    && n.start < soundEnd)
                    v.partStarts.push_back (juce::jlimit (0.0, 1.0, (n.start - sg.start) / (soundEnd - sg.start)));
        std::sort (v.partStarts.begin(), v.partStarts.end());
    }
    return v;
}

double stopTarget (const ShowSet& set, double position)
{
    const auto songs = songsOf (set);
    const int song = songAtPlace (set, songs, position);
    if (song < 0) return position;
    if (const int next = songTonight (set, songs, song + 1, +1); next >= 0)
    {
        const double end = songSoundEnd (set, songs, song);
        if (end > songs[(size_t) song].start + 1.0e-6 && position >= end - 1.0e-6)
            return set.songEntry (songs[(size_t) next].start, songs[(size_t) next - 1].start);
    }
    return set.songEntry (songs[(size_t) song].start, song > 0 ? songs[(size_t) song - 1].start : -1.0e18);
}

juce::String clockText (double seconds)
{
    const bool neg = seconds < 0.0;
    const int total = (int) std::floor (std::abs (seconds) + (neg ? 0.999 : 0.0));
    const int h = total / 3600, m = (total / 60) % 60, s = total % 60;
    juce::String t = neg && total > 0 ? "-" : "";
    if (h > 0) t << h << ":" << juce::String (m).paddedLeft ('0', 2);
    else t << m;
    return t + ":" + juce::String (s).paddedLeft ('0', 2);
}

} // namespace sl::app
