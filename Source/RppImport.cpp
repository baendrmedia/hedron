#include "RppImport.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <map>
#include <memory>

namespace sl
{

namespace
{

//==============================================================================
// REAPER's chunk text: one thing per line, "<TAG a b c" opens a block and ">" closes it. Values are separated by
// spaces; a value with spaces is quoted with ", ' or ` (whichever it doesn't contain).

struct RppNode;

struct RppEntry
{
    juce::StringArray t;                   // the line's values (a block: its opening line without the '<')
    std::unique_ptr<RppNode> child;        // set for a block
};

struct RppNode
{
    juce::StringArray head;
    std::vector<RppEntry> entries;         // lines and blocks in file order (MIDI events and sysex blocks need it)

    const juce::String& type() const { static const juce::String none; return head.isEmpty() ? none : head.getReference (0); }

    const juce::StringArray* line (const char* key) const
    {
        for (const auto& e : entries)
            if (e.child == nullptr && e.t.size() > 0 && e.t.getReference (0) == key) return &e.t;
        return nullptr;
    }
    const RppNode* block (const char* key) const
    {
        for (const auto& e : entries)
            if (e.child != nullptr && e.child->type() == key) return e.child.get();
        return nullptr;
    }
};

void tokenize (const juce::String& line, juce::StringArray& out)
{
    auto p = line.getCharPointer();
    for (;;)
    {
        while (*p == ' ' || *p == '\t') ++p;
        if (p.isEmpty()) break;
        const juce::juce_wchar c = *p;
        if (c == '"' || c == '\'' || c == '`')
        {
            ++p;
            const auto start = p;
            while (! p.isEmpty() && *p != c) ++p;
            out.add (juce::String (start, p));
            if (! p.isEmpty()) ++p;
        }
        else
        {
            const auto start = p;
            while (! p.isEmpty() && *p != ' ' && *p != '\t') ++p;
            out.add (juce::String (start, p));
        }
    }
}

constexpr size_t kMaxDepth = 64;   // REAPER nests about 8 deep (FX chain > container > FX > ...); more is a damaged file

/** nullptr when the blocks are nested absurdly deep (a damaged file; the tree's destructor would overflow the stack). */
std::unique_ptr<RppNode> parseChunks (const juce::String& text)
{
    auto root = std::make_unique<RppNode>();
    std::vector<RppNode*> stack { root.get() };
    auto p = text.getCharPointer();
    while (! p.isEmpty())
    {
        auto start = p;
        while (! p.isEmpty() && *p != '\n' && *p != '\r') ++p;
        auto end = p;
        while (*p == '\n' || *p == '\r') ++p;
        while (start != end && (*start == ' ' || *start == '\t')) ++start;
        if (start == end) continue;

        if (*start == '<')
        {
            if (stack.size() >= kMaxDepth) return nullptr;
            ++start;
            RppEntry e;
            tokenize (juce::String (start, end), e.t);
            e.child = std::make_unique<RppNode>();
            e.child->head = e.t;
            auto* node = e.child.get();
            stack.back()->entries.push_back (std::move (e));
            stack.push_back (node);
        }
        else if (*start == '>' && juce::String (start, end).trim() == ">")
        {
            if (stack.size() > 1) stack.pop_back();
        }
        else
        {
            RppEntry e;
            tokenize (juce::String (start, end), e.t);
            stack.back()->entries.push_back (std::move (e));
        }
    }
    return root;
}

// Numbers from a damaged or hostile file: never NaN or infinite, never so large that a cast or a loop goes wrong.
constexpr double kMaxNumber = 1.0e12;

/** JUCE's getDoubleValue overflows an int on an exponent like 1e99999999999 (undefined behaviour); a number with a
    very long exponent is no number REAPER wrote. */
double parseNumber (const juce::String& s, double fallback)
{
    const int e = juce::jmax (s.indexOfChar ('e'), s.indexOfChar ('E'));
    if (s.length() > 64 || (e >= 0 && s.length() - e > 6)) return fallback;
    return s.getDoubleValue();
}

double num (const juce::StringArray* t, int index, double fallback = 0.0)
{
    if (t == nullptr || index >= t->size()) return fallback;
    const double v = parseNumber (t->getReference (index), fallback);
    return std::isfinite (v) ? juce::jlimit (-kMaxNumber, kMaxNumber, v) : fallback;
}

int inum (const juce::StringArray* t, int index, double fallback = 0.0)
{
    return (int) juce::jlimit (-2147483647.0, 2147483647.0, num (t, index, fallback));
}

juce::String str (const juce::StringArray* t, int index)
{
    return t != nullptr && index < t->size() ? t->getReference (index) : juce::String();
}

void addOnce (std::vector<juce::String>& list, const juce::String& s)
{
    if (std::find (list.begin(), list.end(), s) == list.end()) list.push_back (s);
}

//==============================================================================
// MIDI sources

struct MidiEvent
{
    juce::int64 tick = 0;
    int status = 0, d1 = 0, d2 = 0;
    bool muted = false;
};

struct MidiSource
{
    bool hasData = false;
    int ticksPerQN = 960;
    std::vector<MidiEvent> events;
    juce::int64 endTick = 0;               // the source's length (REAPER's closing all-notes-off)
    bool ignoreTempo = false;              // ticks at a fixed tempo instead of the project's
    double ownBpm = 120.0;
    juce::String pool;                     // POOLEDEVTS: sources with the same one share their events
    juce::String file;                     // a .mid file source
    int sysex = 0;
};

// E = an event, e = a selected one, with an m = muted
bool isEventKey (const juce::String& k)
{
    return k == "E" || k == "e" || k == "Em" || k == "em";
}

// A delta in ticks; a damaged file can't push the running position past what a double holds exactly (or overflow it).
juce::int64 advance (juce::int64 tick, juce::int64 delta)
{
    return std::min<juce::int64> (tick + juce::jlimit<juce::int64> (0, 1000000000000LL, delta), 1000000000000000LL);
}

MidiSource readMidiSource (const RppNode& src)
{
    MidiSource m;
    juce::int64 tick = 0;
    for (const auto& e : src.entries)
    {
        if (e.t.isEmpty()) continue;
        const auto& key = e.t.getReference (0);
        if (e.child != nullptr)
        {
            // <X delta ...: sysex or a text event; it moves the position like any event
            if (key.equalsIgnoreCase ("X") || key.equalsIgnoreCase ("Xm"))
            {
                tick = advance (tick, e.t.size() > 1 ? e.t.getReference (1).getLargeIntValue() : 0);
                ++m.sysex;
            }
            continue;
        }
        if (isEventKey (key))
        {
            if (e.t.size() < 3) continue;
            tick = advance (tick, e.t.getReference (1).getLargeIntValue());
            MidiEvent ev;
            ev.tick = tick;
            ev.status = e.t.getReference (2).getHexValue32();
            ev.d1 = e.t.size() > 3 ? e.t.getReference (3).getHexValue32() : 0;
            ev.d2 = e.t.size() > 4 ? e.t.getReference (4).getHexValue32() : 0;
            ev.muted = key.length() > 1;
            m.events.push_back (ev);
        }
        else if (key == "HASDATA")
        {
            m.hasData = e.t.size() > 1 && e.t.getReference (1).getIntValue() != 0;
            if (e.t.size() > 2 && e.t.getReference (2).getIntValue() > 0) m.ticksPerQN = e.t.getReference (2).getIntValue();
        }
        else if (key == "IGNTEMPO")
        {
            m.ignoreTempo = e.t.size() > 1 && e.t.getReference (1).getIntValue() != 0;
            if (const double bpm = num (&e.t, 2); bpm > 0.0) m.ownBpm = bpm;
        }
        else if (key == "POOLEDEVTS") m.pool = e.t.size() > 1 ? e.t.getReference (1) : juce::String();
        else if (key == "FILE")       m.file = e.t.size() > 1 ? e.t.getReference (1) : juce::String();
    }
    m.endTick = tick;
    // REAPER closes a source with an all-notes-off at its end: that's the source's length, not a CC to send
    if (! m.events.empty() && (m.events.back().status & 0xF0) == 0xB0 && m.events.back().d1 == 0x7B)
        m.events.pop_back();
    return m;
}

bool readMidiFile (const juce::File& f, MidiSource& m)
{
    juce::FileInputStream in (f);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in) || mf.getTimeFormat() <= 0) return false;
    m.ticksPerQN = mf.getTimeFormat();
    m.events.clear();
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        const auto* seq = mf.getTrack (t);
        for (int i = 0; i < seq->getNumEvents(); ++i)
        {
            const auto& msg = seq->getEventPointer (i)->message;
            if (msg.isMetaEvent() || msg.isSysEx()) continue;
            const auto* d = msg.getRawData();
            MidiEvent ev;
            ev.tick = (juce::int64) std::llround (msg.getTimeStamp());
            ev.status = d[0];
            ev.d1 = msg.getRawDataSize() > 1 ? d[1] : 0;
            ev.d2 = msg.getRawDataSize() > 2 ? d[2] : 0;
            m.events.push_back (ev);
        }
    }
    std::stable_sort (m.events.begin(), m.events.end(), [] (const MidiEvent& a, const MidiEvent& b) { return a.tick < b.tick; });
    m.endTick = (juce::int64) std::llround (mf.getLastTimestamp());
    m.hasData = true;
    return true;
}

constexpr double kMaxItemWork = 5.0e7;      // note visits for one MIDI item (rounds of a loop times its events)
constexpr size_t kMaxItemEvents = 3000000;  // notes and controller events one MIDI item may end up with

/** A source's notes and controller events, in quarter notes from the source's start. */
struct SourceNotes
{
    struct Note { double start, end; int pitch, velocity; bool muted; };
    struct CC { double qn; int status, number, value; };
    std::vector<Note> notes;
    std::vector<CC> ccs;
    double lengthQN = 0.0;
    int others = 0;                        // pitch bend, aftertouch: left out
};

SourceNotes notesOf (const MidiSource& m)
{
    SourceNotes out;
    const double tpq = (double) juce::jmax (1, m.ticksPerQN);
    out.lengthQN = (double) m.endTick / tpq;
    struct Sounding { std::vector<size_t> notes; size_t next = 0; };   // oldest first: next is the one a note-off ends
    std::map<int, Sounding> open;   // channel and pitch -> the notes sounding
    for (const auto& ev : m.events)
    {
        const int type = ev.status & 0xF0, chan = ev.status & 0x0F;
        const double qn = (double) ev.tick / tpq;
        if (type == 0x90 && ev.d2 > 0)
        {
            open[chan * 128 + ev.d1].notes.push_back (out.notes.size());
            out.notes.push_back ({ qn, -1.0, ev.d1, ev.d2, ev.muted });
        }
        else if (type == 0x80 || type == 0x90)
        {
            auto& o = open[chan * 128 + ev.d1];
            if (o.next < o.notes.size()) out.notes[o.notes[o.next++]].end = qn;
        }
        else if (type == 0xB0) { if (! ev.muted) out.ccs.push_back ({ qn, 0xB0, ev.d1, ev.d2 }); }
        else if (type == 0xC0) { if (! ev.muted) out.ccs.push_back ({ qn, 0xC0, ev.d1, 0 }); }
        else ++out.others;
    }
    for (auto& n : out.notes)
        if (n.end < 0.0) n.end = std::max (n.start, out.lengthQN);   // never released: until the source ends
    return out;
}

//==============================================================================
struct Take
{
    bool selected = false, null = false;
    juce::String name;
    double offset = 0.0, offsetQN = -1.0;  // SOFFS: seconds, and for MIDI the same in quarter notes
    double rate = 1.0;
    bool keepPitch = true;
    double volume = 1.0;
    const RppNode* source = nullptr;
    bool hasFx = false;
    int stretchMarkers = 0;
    double pitch = 0.0;                    // PLAYRATE's pitch adjust, in semitones
};

bool isAudioType (const juce::String& type)
{
    for (auto* a : { "WAVE", "MP3", "FLAC", "VORBIS", "OGG", "WAVPACK", "OPUS", "AIFF" })
        if (type == a) return true;
    return false;
}

bool isFxBlock (const juce::String& type)
{
    return type == "VST" || type == "JS" || type == "AU" || type == "CLAP" || type == "LV2" || type == "DX" || type == "VIDEO_EFFECT";
}

void collectFx (const RppNode& chain, std::vector<const RppNode*>& out)
{
    for (const auto& e : chain.entries)
    {
        if (e.child == nullptr) continue;
        if (isFxBlock (e.child->type())) out.push_back (e.child.get());
        else if (e.child->type() == "CONTAINER") collectFx (*e.child, out);
    }
}

bool isHedron (const RppNode& fx)
{
    return fx.type() == "VST" && fx.head.size() > 1 && fx.head[1].startsWith ("VST3: Hedron");
}

/** The show JSON inside the Hedron plugin's saved state: base64 lines, a 60-byte header line, the component state
    (int32 size, int32 1, the JSON, a null byte, JUCE's own data), then the program name's line. */
juce::String showFromState (const RppNode& vst)
{
    std::vector<juce::String> lines;
    for (const auto& e : vst.entries)
        if (e.child == nullptr && e.t.size() == 1) lines.push_back (e.t[0]);
    auto decode = [] (const juce::String& b64, juce::MemoryBlock& into)
    {
        juce::MemoryOutputStream out (into, false);
        return juce::Base64::convertFromBase64 (out, b64);
    };
    auto jsonIn = [] (const juce::MemoryBlock& mb, size_t from) -> juce::String
    {
        const auto* d = static_cast<const char*> (mb.getData());
        const size_t n = mb.getSize();
        if (from >= n || d[from] != '{') return {};
        size_t end = from;
        while (end < n && d[end] != 0) ++end;
        if (end >= n) return {};
        auto s = juce::String::fromUTF8 (d + from, (int) (end - from));
        return juce::JSON::parse (s).isObject() ? s : juce::String();
    };

    if (lines.size() >= 3)
    {
        juce::String joined;
        for (size_t i = 1; i + 1 < lines.size(); ++i) joined << lines[i];
        juce::MemoryBlock comp;
        if (decode (joined, comp))
        {
            auto s = jsonIn (comp, 8);
            if (s.isNotEmpty()) return s;
        }
    }
    // another layout: every line on its own, the first JSON object in it
    juce::MemoryBlock all;
    for (const auto& l : lines)
    {
        juce::MemoryBlock part;
        if (decode (l, part)) all.append (part.getData(), part.getSize());
    }
    for (size_t from = 0; from < all.getSize(); ++from)
    {
        auto s = jsonIn (all, from);
        if (s.isNotEmpty()) return s;
    }
    return {};
}

TrackOutput hardwareOut (const juce::StringArray& t)
{
    // HWOUT dest mode volume pan mute ...: dest = the first channel (0-based), + 1024 for one channel only
    const int dest = t.size() > 1 ? t[1].getIntValue() : 0;
    TrackOutput o;
    o.channel = dest & 1023;
    o.mono = (dest & 1024) != 0;
    o.gain = (float) num (&t, 3, 1.0);
    return o;
}

Role roleOfTrack (const juce::String& name)
{
    const auto n = name.toLowerCase();
    auto has = [&n] (std::initializer_list<const char*> words)
    {
        for (auto* w : words)
            if (n.contains (w)) return true;
        return false;
    };
    if (has ({ "click", "klick", "metronom" })) return Role::Click;
    if (has ({ "guide", "cue", "beep", "count", "ansage" })) return Role::Cues;
    if (has ({ "sample", "sfx" })) return Role::Samples;
    juce::StringArray words;
    words.addTokens (n, " -_/.,()[]", {});
    if (words.contains ("fx")) return Role::Samples;
    // the song as recorded, to program the lights to: by its name, or the track nobody named (REAPER calls it
    // "Track"; it's the band's original song in every one of their sets). The import list asks about the latter.
    if (has ({ "original", "reference", "referenz", "mixdown", "album" }) || words.contains ("ref") || isUnnamedTrack (name)) return Role::Original;
    return Role::Song;
}

juce::String quoted (const juce::String& s) { return "'" + s + "'"; }


//==============================================================================
// REAPER's click source (<SOURCE CLICK): the metronome as an item. With AUTO 1 it follows the project's tempo map
// from the item's place on the timeline (SOFFS is only where the item was cut from, it doesn't move the beats);
// with AUTO 0 it clicks at its own BPM / BPI from the source start (SOFFS into it). PATTERNSTR gives each beat of a
// bar: A = accent (FREQ's first pitch, VOL's first level), B or C = normal beat, anything else silent.
// BEATLEN and MULT aren't understood (BEATLEN is 4 or 6 in the Post Void set; no audible difference was found).

struct ClickBeat { double time; bool accent; };

constexpr size_t kMaxBeats = 200000;          // per click item (a 20 minute item at 600 BPM): more is a damaged file
constexpr double kMaxBeepSeconds = 1200.0;    // the WAV is rendered in memory: 20 minutes is 115 MB

std::vector<ClickBeat> clickBeats (const RppNode& src, const TempoMap& tempo, double pos, double len, double soffs)
{
    std::vector<ClickBeat> beats;
    const auto pattern = str (src.line ("PATTERNSTR"), 1).trim();
    auto kindOf = [&] (int beatInBar) -> int   // 0 silent, 1 normal, 2 accent
    {
        if (pattern.isEmpty()) return beatInBar == 0 ? 2 : 1;
        const auto c = pattern[((beatInBar % pattern.length()) + pattern.length()) % pattern.length()];
        return c == 'A' || c == 'a' ? 2 : (c == 'B' || c == 'b' || c == 'C' || c == 'c') ? 1 : 0;
    };
    const double eps = 1.0e-4;
    if (num (src.line ("AUTO"), 1) != 0.0)
    {
        for (const auto& g : tempo.grid (std::max (0.0, pos - 0.01), pos + len + 0.01))
            if (g.time >= pos - eps && g.time < pos + len - eps)
                if (const int k = kindOf (g.beat); k != 0 && beats.size() < kMaxBeats) beats.push_back ({ std::max (pos, g.time), k == 2 });
    }
    else
    {
        const double bpm = std::max (1.0, num (src.line ("BPM"), 1, 120.0));
        const int bpiNum = std::max (1, inum (src.line ("BPI"), 1, 4.0)), bpiDen = std::max (1, inum (src.line ("BPI"), 2, 4.0));
        const double beatSec = 60.0 / bpm * 4.0 / bpiDen;
        for (long k = (long) juce::jlimit (-1.0e12, 1.0e12, std::ceil ((soffs - eps) / beatSec)); ; ++k)
        {
            const double t = pos + (double) k * beatSec - soffs;
            if (t >= pos + len - eps) break;
            if (t < pos - eps)
            {
                if (beatSec < 1.0e-9) break;
                continue;
            }
            if (beats.size() >= kMaxBeats) break;
            if (const int kind = kindOf ((int) (((k % bpiNum) + bpiNum) % bpiNum))) beats.push_back ({ std::max (pos, t), kind == 2 });
        }
    }
    return beats;
}

/** 48 kHz mono 16-bit WAV of the beeps: about 40 ms sines with soft edges, the length of the item. */
juce::MemoryBlock beepWav (const std::vector<ClickBeat>& beats, double pos, double len, double freqHigh, double freqLow, double volHigh, double volLow)
{
    constexpr int rate = 48000;
    const int total = std::max (1, (int) std::ceil (len * rate));
    std::vector<float> buf ((size_t) total, 0.0f);
    const int beepLen = (int) (0.040 * rate), attack = (int) (0.005 * rate), release = (int) (0.015 * rate);
    const double pi = juce::MathConstants<double>::pi;
    for (const auto& b : beats)
    {
        const int start = (int) std::lround ((b.time - pos) * rate);
        const double f = b.accent ? freqHigh : freqLow, amp = b.accent ? volHigh : volLow;
        for (int i = 0; i < beepLen; ++i)
        {
            const int at = start + i;
            if (at < 0 || at >= total) continue;
            double env = 1.0;
            if (i < attack) env = 0.5 - 0.5 * std::cos (pi * i / attack);
            else if (i >= beepLen - release) env = 0.5 - 0.5 * std::cos (pi * (beepLen - 1 - i) / release);
            buf[(size_t) at] += (float) (amp * env * std::sin (2.0 * pi * f * i / rate));
        }
    }
    juce::MemoryOutputStream w;
    w.write ("RIFF", 4); w.writeInt (36 + total * 2); w.write ("WAVE", 4);
    w.write ("fmt ", 4); w.writeInt (16); w.writeShort (1); w.writeShort (1); w.writeInt (rate); w.writeInt (rate * 2); w.writeShort (2); w.writeShort (16);
    w.write ("data", 4); w.writeInt (total * 2);
    for (float v : buf) w.writeShort ((short) std::lround (juce::jlimit (-1.0f, 1.0f, v) * 32767.0f));
    return w.getMemoryBlock();
}

juce::File generatedFolder (const juce::File& project)
{
    const auto env = juce::SystemStats::getEnvironmentVariable ("HEDRON_GENERATED_DIR", {});
    const auto base = env.isNotEmpty() ? juce::File (env)
                                       : juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Hedron").getChildFile ("Generated");
    return base.getChildFile (project.getFileNameWithoutExtension());
}

} // namespace

//==============================================================================
bool isStopAction (int id)
{
    for (int s : { 1016, 40667, 40668, 40044, 40328, 1008, 40073 })
        if (id == s) return true;
    return false;
}

bool isPlainStopAction (int id) { return id == 1016 || id == 40667 || id == 40668; }

int markerAction (const juce::String& name)
{
    const auto n = name.trim();
    if (n.length() < 2 || n.length() > 10 || ! n.startsWithChar ('!') || ! n.substring (1).containsOnly ("0123456789")) return -1;
    return n.substring (1).getIntValue();
}

//==============================================================================
bool importRpp (const juce::File& project, ShowSet& out, RppImportReport& report, juce::String& error)
{
    report = {};
    if (! project.existsAsFile())
    {
        error = "The project file isn't there: " + project.getFullPathName();
        return false;
    }
    const auto root = parseChunks (project.loadFileAsString());
    if (root == nullptr)
    {
        error = "Not a usable REAPER project (blocks nested too deep, the file is damaged): " + project.getFileName();
        return false;
    }
    const auto* proj = root->block ("REAPER_PROJECT");
    if (proj == nullptr)
    {
        error = "Not a REAPER project: " + project.getFileName();
        return false;
    }

    out = ShowSet();
    out.file = project.getParentDirectory().getChildFile (project.getFileNameWithoutExtension() + ".hedronset");

    //==========================================================================
    // tempo and time signatures
    {
        const auto* tempo = proj->line ("TEMPO");
        const double bpm = num (tempo, 1, 120.0);
        const int num0 = inum (tempo, 2, 4.0), den0 = inum (tempo, 3, 4.0);
        std::vector<TempoPoint> pts;
        int badTempoPoints = 0;
        if (const auto* env = proj->block ("TEMPOENVEX"))
            for (const auto& e : env->entries)
            {
                if (e.child != nullptr || e.t.size() < 3 || e.t[0] != "PT") continue;
                TempoPoint p;
                p.time = num (&e.t, 1);
                p.bpm = num (&e.t, 2, 120.0);
                if (p.time > 1.0e7) { ++badTempoPoints; continue; }   // 115 days in: nothing REAPER wrote
                p.time = std::max (0.0, p.time);
                p.linear = e.t.size() > 3 && e.t[3].getIntValue() == 0;
                const int sig = e.t.size() > 4 ? e.t[4].getIntValue() : 0;   // num + den * 65536
                if (sig > 0 && (sig & 0xFFFF) > 0 && (sig >> 16) > 0)
                {
                    p.num = sig & 0xFFFF;
                    p.den = sig >> 16;
                    // flags: 4 = a partial measure allowed before the marker: the bars start anew right on it
                    if (e.t.size() > 6 && (e.t[6].getIntValue() & 4) != 0 && p.time > 0.0) p.barPhase = 0.0;
                }
                pts.push_back (p);
            }
        std::stable_sort (pts.begin(), pts.end(), [] (const TempoPoint& a, const TempoPoint& b) { return a.time < b.time; });
        if (pts.empty() || pts.front().time > 1.0e-9)
            pts.insert (pts.begin(), TempoPoint { 0.0, pts.empty() ? bpm : pts.front().bpm, num0, den0, false });
        if (pts.front().num <= 0 || pts.front().den <= 0)
        {
            pts.front().num = num0 > 0 ? num0 : 4;
            pts.front().den = den0 > 0 ? den0 : 4;
        }
        if (badTempoPoints > 0) report.skipped.push_back ("Tempo map: " + juce::String (badTempoPoints) + " tempo point(s) at impossible times left out");
        report.tempoPoints = (int) pts.size();
        out.tempo.set (std::move (pts));
    }

    //==========================================================================
    // markers and regions: MARKER number position name flags colour ...; a region's end is a second line with its number
    {
        std::map<int, size_t> openRegions;
        std::vector<std::pair<double, int>> actions;   // action markers: time, command id
        for (const auto& e : proj->entries)
        {
            if (e.child != nullptr || e.t.size() < 3 || e.t[0] != "MARKER") continue;
            const int number = e.t[1].getIntValue();
            const double pos = num (&e.t, 2);
            const bool region = e.t.size() > 4 && (e.t[4].getIntValue() & 1) != 0;
            if (region)
            {
                const auto open = openRegions.find (number);
                if (open != openRegions.end())
                {
                    out.markers[open->second].end = pos;
                    openRegions.erase (open);
                    continue;
                }
            }
            if (! region)
                if (const int action = markerAction (e.t.size() > 3 ? e.t[3] : juce::String()); action >= 0)
                {
                    actions.push_back ({ pos, action });
                    continue;
                }
            TimelineMarker m;
            m.time = m.end = pos;
            m.region = region;
            m.number = number;
            m.name = e.t.size() > 3 ? e.t[3] : juce::String();
            m.colour = e.t.size() > 5 ? e.t[5].getIntValue() : 0;
            if (region) openRegions[number] = out.markers.size();
            out.markers.push_back (m);
            ++(region ? report.regions : report.markers);
        }
        std::stable_sort (out.markers.begin(), out.markers.end(), [] (const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });

        // action markers: a stop marker between a song and the next one makes the song wait for PLAY (Hedron's default
        // anyway). A project that has plain stop markers ("!1016", what Hedron writes) uses them on purpose: there a
        // song with none before the next song goes on into it. (Play/stop toggles like the band's "!40328" stop too,
        // but don't switch that on: the band's sets have them only here and there.)
        bool plainStops = false;
        int others = 0;
        for (const auto& a : actions)
        {
            if (isStopAction (a.second)) ++report.stopMarkers;
            else ++others;
            plainStops = plainStops || isPlainStopAction (a.second);
        }
        if (others > 0) report.skipped.push_back (juce::String (others) + " action marker(s) left out (a marker named \"!\" and a number runs a REAPER action)");
        std::vector<const TimelineMarker*> regions;
        for (const auto& m : out.markers) if (m.region) regions.push_back (&m);
        if (plainStops)
            for (size_t r = 0; r + 1 < regions.size(); ++r)
            {
                bool stops = false;
                for (const auto& a : actions)
                    stops = stops || (isStopAction (a.second) && a.first >= regions[r]->time - 1.0e-6 && a.first < regions[r + 1]->time + 0.5);
                if (! stops)
                {
                    out.optionsFor (regions[r]->number).goOn = true;
                    ++report.goOnSongs;
                }
            }
    }

    //==========================================================================
    // master
    {
        out.masterVolume = (float) num (proj->line ("MASTER_VOLUME"), 1, 1.0);
        std::vector<TrackOutput> outs;
        for (const auto& e : proj->entries)
            if (e.child == nullptr && e.t.size() > 1 && e.t[0] == "MASTERHWOUT" && num (&e.t, 5) == 0.0)
                outs.push_back (hardwareOut (e.t));
        if (! outs.empty()) out.masterOutputs = outs;
        if ((inum (proj->line ("MASTERMUTESOLO"), 1) & 1) != 0) report.skipped.push_back ("Master: muted in REAPER (plays in the app)");
        if (const auto* fx = proj->block ("MASTERFXLIST"))
        {
            std::vector<const RppNode*> list;
            collectFx (*fx, list);
            for (auto* f : list) report.skipped.push_back ("Master: FX " + quoted (str (&f->head, 1)));
        }
    }

    //==========================================================================
    // tracks
    std::vector<const RppNode*> trackNodes;
    for (const auto& e : proj->entries)
        if (e.child != nullptr && e.child->type() == "TRACK") trackNodes.push_back (e.child.get());

    // pooled MIDI: sources with the same pool share their events; one of them holds them
    std::map<juce::String, MidiSource> pools;
    for (auto* tn : trackNodes)
        for (const auto& ie : tn->entries)
        {
            if (ie.child == nullptr || ie.child->type() != "ITEM") continue;
            for (const auto& se : ie.child->entries)
            {
                if (se.child == nullptr || se.child->type() != "SOURCE" || se.child->head.size() < 2) continue;
                if (! se.child->head[1].startsWith ("MIDI")) continue;
                auto m = readMidiSource (*se.child);
                if (m.pool.isNotEmpty() && m.hasData && pools.find (m.pool) == pools.end()) pools[m.pool] = std::move (m);
            }
        }

    struct Folder { bool muted; float volume; bool toMaster; std::vector<TrackOutput> outputs; };
    std::vector<Folder> folders;   // the folders the next track is in, outermost first
    juce::StringArray trackNames;
    for (auto* tn : trackNodes) trackNames.add (str (tn->line ("NAME"), 1));

    for (size_t ti = 0; ti < trackNodes.size(); ++ti)
    {
        const auto& tn = *trackNodes[ti];
        SetTrack track;
        track.name = trackNames[(int) ti];
        const auto label = "Track " + quoted (track.name.isNotEmpty() ? track.name : juce::String ((int) ti + 1));
        auto skip = [&] (const juce::String& what) { report.skipped.push_back (label + ": " + what); };

        const auto* volpan = tn.line ("VOLPAN");
        track.volume = (float) num (volpan, 1, 1.0);
        track.pan = (float) juce::jlimit (-1.0, 1.0, num (volpan, 2, 0.0));
        track.muted = (inum (tn.line ("MUTESOLO"), 1) & 1) != 0;
        track.toMaster = num (tn.line ("MAINSEND"), 1, 1.0) != 0.0;

        for (const auto& e : tn.entries)
        {
            if (e.child != nullptr)
            {
                if ((e.child->type().endsWith ("ENV") || e.child->type().endsWith ("ENV2")) && e.child->line ("PT") != nullptr)
                    skip ("automation (" + e.child->type() + ")");
                continue;
            }
            if (e.t.isEmpty()) continue;
            if (e.t[0] == "HWOUT")
            {
                if (num (&e.t, 5) != 0.0) skip ("a muted hardware output");
                else track.outputs.push_back (hardwareOut (e.t));
            }
            else if (e.t[0] == "AUXRECV")
            {
                const int from = inum (&e.t, 1, -1.0);
                skip ("receives from track " + juce::String (from + 1)
                      + (from >= 0 && from < trackNames.size() ? " " + quoted (trackNames[from]) : juce::String()));
            }
        }

        // MIDIOUT: device * 32 + channel (0 = as recorded), -1 = none
        const int midiOut = inum (tn.line ("MIDIOUT"), 1, -1.0);
        if (midiOut >= 0)
        {
            track.reaperMidiOut = midiOut >> 5;
            track.midiChannel = juce::jlimit (0, 16, midiOut & 31);
        }

        // PLAYOFFS amount flags (1 = off, 2 = in samples)
        if (const auto* po = tn.line ("PLAYOFFS"))
        {
            const int flags = inum (po, 2);
            if (num (po, 1) != 0.0 && (flags & 1) == 0)
            {
                // in samples: at the project's rate if it sets one (SAMPLERATE rate use), else 48 kHz (the band's interfaces)
                const auto* sr = proj->line ("SAMPLERATE");
                const bool ownRate = num (sr, 2) != 0.0 && num (sr, 1) >= 8000.0;
                const double rate = ownRate ? num (sr, 1) : 48000.0;
                track.playOffset = (flags & 2) != 0 ? num (po, 1) / rate : num (po, 1);
                if ((flags & 2) != 0 && ! ownRate)
                    skip ("playback offset " + juce::String (num (po, 1), 0) + " samples (taken as 48 kHz)");
            }
        }

        // folders: the track plays through its folder, so the folder's mute, volume and outputs are its own too
        if (! folders.empty())
        {
            const auto& f = folders.back();
            track.muted = track.muted || f.muted;
            if (track.toMaster)   // its send to the folder
            {
                track.volume *= f.volume;
                track.toMaster = f.toMaster;
                track.outputs.insert (track.outputs.end(), f.outputs.begin(), f.outputs.end());
            }
        }
        {
            const auto* bus = tn.line ("ISBUS");
            const int kind = inum (bus, 1), depth = inum (bus, 2);
            if (kind == 1 && depth > 0)
                folders.push_back ({ track.muted, track.volume, track.toMaster, track.outputs });
            else if (depth < 0)
                for (int i = 0; i < -depth && ! folders.empty(); ++i) folders.pop_back();
        }

        // plugins
        bool hedron = false;
        if (const auto* chain = tn.block ("FXCHAIN"))
        {
            std::vector<const RppNode*> list;
            collectFx (*chain, list);
            for (auto* f : list)
            {
                if (isHedron (*f))
                {
                    hedron = true;
                    if (out.show.isEmpty())
                    {
                        out.show = showFromState (*f);
                        report.hasShow = out.show.isNotEmpty();
                        if (! report.hasShow) skip ("the Hedron plugin's show couldn't be read");
                    }
                }
                else skip ("FX " + quoted (str (&f->head, 1)));
            }
        }

        // items
        struct MidiItemSource { double pos, len; bool loop; Take take; };
        std::vector<MidiItemSource> midi;
        int ratedClips = 0, otherSources = 0, clickSources = 0, takeFx = 0, mutedMidiItems = 0, beepItems = 0, beepFailed = 0, longClick = 0, multiTake = 0, stretched = 0, pitched = 0;
        const bool clickTrack = roleOfTrack (track.name) == Role::Click;

        for (const auto& ie : tn.entries)
        {
            if (ie.child == nullptr || ie.child->type() != "ITEM") continue;
            const auto& item = *ie.child;
            const double pos = num (item.line ("POSITION"), 1), len = num (item.line ("LENGTH"), 1);
            const bool loop = num (item.line ("LOOP"), 1) != 0.0;
            const bool muted = (inum (item.line ("MUTE"), 1) & 1) != 0;
            auto fade = [&] (const char* key)   // FADEIN shape length automatic-length ...
            {
                const auto* f = item.line (key);
                const double own = num (f, 2), automatic = num (f, 3);
                return juce::jlimit (0.0, std::max (0.0, len), automatic > 0.0 ? automatic : own);
            };
            double itemVolume = 1.0;

            // the takes: the first one's lines sit in the item itself, each further one starts with a TAKE line
            std::vector<Take> takes;
            bool inItem = true;   // before the first take's lines
            auto current = [&] () -> Take&
            {
                if (inItem) { takes.push_back ({}); inItem = false; }
                return takes.back();
            };
            for (const auto& e : item.entries)
            {
                if (e.t.isEmpty()) continue;
                const auto& key = e.t.getReference (0);
                if (e.child != nullptr)
                {
                    if (key == "SOURCE") current().source = e.child.get();
                    else if (key == "TAKEFX") current().hasFx = true;
                    continue;
                }
                if (key == "TAKE")
                {
                    takes.push_back ({});
                    inItem = false;
                    for (int i = 1; i < e.t.size(); ++i)
                    {
                        if (e.t[i] == "SEL") takes.back().selected = true;
                        if (e.t[i] == "NULL") takes.back().null = true;
                    }
                }
                else if (key == "NAME") current().name = str (&e.t, 1);
                else if (key == "VOLPAN")
                {
                    // item volume, then the first take's pan and volume
                    itemVolume = num (&e.t, 1, 1.0);
                    if (e.t.size() > 3) current().volume = std::abs (num (&e.t, 3, 1.0));
                }
                else if (key == "TAKEVOLPAN") current().volume = std::abs (num (&e.t, 2, 1.0));
                else if (key == "SOFFS")
                {
                    current().offset = num (&e.t, 1);
                    current().offsetQN = e.t.size() > 2 ? num (&e.t, 2) : -1.0;
                }
                else if (key == "PLAYRATE")
                {
                    current().rate = num (&e.t, 1, 1.0);
                    current().keepPitch = num (&e.t, 2, 1.0) != 0.0;
                    current().pitch = num (&e.t, 3);
                }
                else if (key == "SM") ++current().stretchMarkers;
            }
            const Take* take = nullptr;
            for (const auto& t : takes)
                if (t.selected) { take = &t; break; }
            if (take == nullptr && ! takes.empty()) take = &takes.front();
            if (take == nullptr || take->null || take->source == nullptr || take->source->head.size() < 2) continue;
            if (take->hasFx) ++takeFx;
            if (takes.size() > 1) ++multiTake;
            if (take->stretchMarkers > 0) ++stretched;

            const RppNode* src = take->source;
            juce::String type = src->head[1];
            double sectionStart = 0.0, sectionLength = -1.0;
            if (type == "SECTION")
            {
                // a stretch of another source
                const auto* inner = src->block ("SOURCE");
                if (inner == nullptr || inner->head.size() < 2 || ! isAudioType (inner->head[1])
                    || (inum (src->line ("MODE"), 1) & 1) != 0)   // reversed
                {
                    ++otherSources;
                    continue;
                }
                sectionStart = num (src->line ("STARTPOS"), 1);
                sectionLength = num (src->line ("LENGTH"), 1, -1.0);
                src = inner;
                type = inner->head[1];
            }

            if (type.startsWith ("MIDI"))
            {
                if (muted) { ++mutedMidiItems; continue; }
                midi.push_back ({ pos, len, loop, *take });
                midi.back().take.source = src;
            }
            else if (isAudioType (type))
            {
                AudioClip c;
                c.file = str (src->line ("FILE"), 1).replaceCharacter ('\\', '/');
                if (c.file.isEmpty()) { ++otherSources; continue; }
                c.name = take->name.isNotEmpty() ? take->name : c.file.fromLastOccurrenceOf ("/", false, false);
                c.position = pos;
                c.length = len;
                c.offset = sectionStart + take->offset;
                c.rate = take->rate > 0.0 ? take->rate : 1.0;
                c.gain = (float) (itemVolume * take->volume);
                c.fadeIn = fade ("FADEIN");
                c.fadeOut = fade ("FADEOUT");
                c.loop = loop;
                c.muted = muted;
                if (sectionLength > 0.0)
                {
                    // the section ends before the file does: the clip can't play past it (or loop it)
                    const double room = (sectionLength - take->offset) / c.rate;
                    if (c.length > room + 1.0e-6)
                    {
                        if (loop) skip ("clip " + quoted (c.name) + " loops a section of its file: plays it once");
                        c.length = std::max (0.0, room);
                    }
                    c.loop = false;
                }
                if (std::abs (c.rate - 1.0) > 1.0e-4 && take->keepPitch) ++ratedClips;
                if (std::abs (take->pitch) > 1.0e-6) ++pitched;
                track.clips.push_back (std::move (c));
            }
            else if (type == "CLICK" && ! clickTrack && len > kMaxBeepSeconds)
            {
                ++otherSources;
                ++longClick;
            }
            else if (type == "CLICK" && ! clickTrack)
            {
                // beeps for the cues: rendered into a WAV file the clip plays
                const auto beats = clickBeats (*src, out.tempo, pos, len, take->offset);
                const auto* freq = src->line ("FREQ");
                const auto* vol = src->line ("VOL");
                const auto wav = beepWav (beats, pos, len, num (freq, 1, 1760.0), num (freq, 2, 880.0), num (vol, 1, 0.5), num (vol, 2, 0.25));
                ++beepItems;
                juce::String safe;
                for (auto ch : track.name) safe << (juce::CharacterFunctions::isLetterOrDigit (ch) ? juce::String::charToString (ch) : juce::String ("_"));
                const auto file = generatedFolder (project).getChildFile ("beeps-" + safe + "-" + juce::String (beepItems) + ".wav");
                bool ok = file.getParentDirectory().createDirectory().wasOk();
                if (ok)
                {
                    juce::MemoryBlock existing;
                    if (! (file.existsAsFile() && file.loadFileAsData (existing) && existing == wav))
                        ok = file.replaceWithData (wav.getData(), wav.getSize());
                }
                if (! ok) { ++beepFailed; ++otherSources; continue; }
                AudioClip c;
                c.file = file.getFullPathName();
                c.name = "Beeps " + juce::String (beepItems);
                c.position = pos;
                c.length = len;
                c.gain = (float) (itemVolume * take->volume);
                c.muted = muted;
                track.clips.push_back (std::move (c));
            }
            else { ++otherSources; if (type == "CLICK") ++clickSources; }
        }

        // what the track is
        const bool hasMidi = ! midi.empty(), hasAudio = ! track.clips.empty();
        if (hedron) track.kind = SetTrack::Kind::Hedron;
        else if (hasMidi && (midiOut >= 0 || ! hasAudio)) track.kind = SetTrack::Kind::Midi;
        else if (! hasAudio && midiOut >= 0 && tn.line ("HWOUT") == nullptr && otherSources == 0) track.kind = SetTrack::Kind::Midi;
        else track.kind = SetTrack::Kind::Audio;

        if (track.kind == SetTrack::Kind::Audio)
        {
            track.role = roleOfTrack (track.name);
            if (hasMidi) skip (juce::String ((int) midi.size()) + " MIDI item(s) on an audio track");
            midi.clear();
            if (ratedClips > 0) skip (juce::String (ratedClips) + " clip(s) with a play rate: REAPER keeps their pitch, the app doesn't");
        }
        else
        {
            if (hasAudio) skip (juce::String ((int) track.clips.size()) + " audio item(s) on a MIDI track");
            track.clips.clear();
            if (track.kind == SetTrack::Kind::Midi && hasMidi && midiOut < 0) skip ("MIDI items but no MIDI output in REAPER");
        }
        if (otherSources > 0) skip (juce::String (otherSources) + " item(s) the app can't play (click source, video, empty)");
        if (beepItems - beepFailed > 0)
            skip (juce::String (beepItems - beepFailed) + " click-source items on " + quoted (track.name) + " made into beeps");
        if (longClick > 0)
            skip (juce::String (longClick) + " click-source item(s) longer than 20 minutes left out (no beeps made)");
        if (beepFailed > 0)
            skip (juce::String (beepFailed) + " click-source items on " + quoted (track.name) + " couldn't be written as beeps (no sound)");
        if (clickSources > 0 && roleOfTrack (track.name) == Role::Click && ! hasAudio)
            skip ("REAPER's own click isn't an audio file: Hedron's metronome plays instead (Set tab > Metronome: on every beat of the whole set, unless you tick \"Only in the count-in\")");
        if (multiTake > 0) skip (juce::String (multiTake) + " item(s) with several takes: only the active take is played");
        if (stretched > 0) skip (juce::String (stretched) + " item(s) with stretch markers: played without the stretching");
        if (pitched > 0 && track.kind == SetTrack::Kind::Audio) skip (juce::String (pitched) + " clip(s) with a pitch change: played at their own pitch");
        if (takeFx > 0) skip (juce::String (takeFx) + " item(s) with take FX");
        if (mutedMidiItems > 0) skip (juce::String (mutedMidiItems) + " muted MIDI item(s) left out");

        // MIDI items: ticks are quarter notes from the item's start, in the project's tempo
        int otherEvents = 0, sysex = 0, cutShort = 0;
        for (const auto& mi : midi)
        {
            auto source = readMidiSource (*mi.take.source);
            if (source.file.isNotEmpty())
            {
                const auto path = source.file.replaceCharacter ('\\', '/');
                const auto f = out.resolve (path);
                if (! readMidiFile (f, source))
                {
                    if (! f.existsAsFile()) addOnce (report.missingFiles, path);
                    else skip ("MIDI file " + quoted (path) + " couldn't be read");
                    continue;
                }
            }
            else if (! source.hasData && source.events.empty() && source.pool.isNotEmpty())
            {
                const auto p = pools.find (source.pool);
                if (p != pools.end())
                {
                    const bool ign = source.ignoreTempo;
                    const double bpm = source.ownBpm;
                    source = p->second;
                    source.ignoreTempo = ign;
                    source.ownBpm = bpm;
                }
            }
            const auto sn = notesOf (source);
            otherEvents += sn.others;
            sysex += source.sysex;

            const double rate = mi.take.rate > 0.0 ? mi.take.rate : 1.0;
            const double itemEnd = mi.pos + mi.len;
            const double q0 = out.tempo.timeToQN (mi.pos);
            double offQN, spanQN;   // in the source's quarter notes
            if (source.ignoreTempo)
            {
                offQN = mi.take.offset * source.ownBpm / 60.0;
                spanQN = mi.len * rate * source.ownBpm / 60.0;
            }
            else
            {
                offQN = mi.take.offsetQN >= 0.0 ? mi.take.offsetQN : (out.tempo.timeToQN (mi.pos + mi.take.offset) - q0);
                spanQN = (out.tempo.timeToQN (itemEnd) - q0) * rate;
            }
            auto toTime = [&] (double q)   // q: source quarter notes from the item's start
            {
                const double t = source.ignoreTempo ? mi.pos + q * 60.0 / source.ownBpm / rate
                                                    : out.tempo.qnToTime (q0 + q / rate);
                return juce::jlimit (mi.pos, std::max (mi.pos, itemEnd), t);
            };

            TimelineItem item;
            item.start = mi.pos;
            item.end = itemEnd;
            item.name = mi.take.name;
            const double L = sn.lengthQN;
            const bool loops = mi.loop && L > 1.0e-6;
            const double eps = 1.0e-7;
            const long firstRound = loops ? (long) std::floor (offQN / L + eps) : 0;
            double work = 0.0;
            bool cut = false;
            if (loops && (spanQN + std::max (0.0, offQN)) / L > 1000000.0) cut = true;   // the loop below stops after a million rounds
            for (long k = firstRound; k < firstRound + 1000000; ++k)
            {
                // a looped item with a huge length (a damaged file) would repeat a source millions of times
                work += (double) (sn.notes.size() + sn.ccs.size()) + 1.0;
                if (k > firstRound && (work > kMaxItemWork || item.notes.size() + item.ccs.size() > kMaxItemEvents)) { cut = true; break; }
                const double base = (double) k * L - offQN;   // where this round of the source starts in the item
                if (k > firstRound && base >= spanQN - eps) break;
                for (const auto& n : sn.notes)
                {
                    const double s = base + n.start;
                    if (s < -eps || s >= spanQN - eps) continue;   // REAPER doesn't play a note that starts outside
                    double e = base + n.end;
                    if (loops) e = std::min (e, base + L);
                    e = std::min (e, spanQN);
                    TimelineNote note;
                    note.start = toTime (std::max (0.0, s));
                    note.end = std::max (note.start, toTime (e));
                    note.pitch = n.pitch;
                    note.velocity = n.velocity;
                    note.muted = n.muted;
                    item.notes.push_back (note);
                }
                for (const auto& c : sn.ccs)
                {
                    const double s = base + c.qn;
                    if (s < -eps || s >= spanQN - eps) continue;
                    item.ccs.push_back ({ toTime (std::max (0.0, s)), c.number, c.value, c.status });
                }
                if (! loops) break;
            }
            if (cut) ++cutShort;
            std::stable_sort (item.notes.begin(), item.notes.end(), [] (const TimelineNote& a, const TimelineNote& b) { return a.start < b.start; });
            std::stable_sort (item.ccs.begin(), item.ccs.end(), [] (const TimelineCC& a, const TimelineCC& b) { return a.time < b.time; });
            track.midiItems.push_back (std::move (item));
        }
        std::stable_sort (track.midiItems.begin(), track.midiItems.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
        if (otherEvents > 0) skip (juce::String (otherEvents) + " MIDI event(s) left out (pitch bend, aftertouch)");
        if (cutShort > 0) skip (juce::String (cutShort) + " looped MIDI item(s) cut short: they'd repeat their notes millions of times");
        if (sysex > 0) skip (juce::String (sysex) + " sysex / text event(s) left out");

        report.audioClips += (int) track.clips.size();
        report.midiItems += (int) track.midiItems.size();
        for (const auto& c : track.clips)
            if (! out.resolve (c.file).existsAsFile()) addOnce (report.missingFiles, c.file);
        out.tracks.push_back (std::move (track));
    }

    report.tracks = (int) out.tracks.size();
    // (REAPER never passed the program changes on to the plugin: wrong ones went unnoticed there)
    if (const auto in = juce::JSON::parse (out.show).getProperty ("midiIn", {}); in.isObject() && (bool) in.getProperty ("notesSelectParts", true))
        repairSongSelects (out, (int) in.getProperty ("songCC", 23));
    error.clear();
    return true;
}

} // namespace sl
