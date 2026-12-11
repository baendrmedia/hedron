#include "RppExport.h"
#include "AppPlayer.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <cmath>
#include <map>
#include <set>

/*  Hedron set -> REAPER project. Mirrors what RppImport.cpp reads (and the band's own projects, e.g. Post Void):

    - Tempo: TEMPO and <TEMPOENVEX with PT time bpm shape [signature flags ...]; shape 1 = square, 0 = linear (the
      tempo ramps to the next point), signature = num + den * 65536. Hedron's "bars start anew here" points (a song's
      head, TempoPoint::barPhase) are time signature markers that allow a partial measure before them (flag 4): REAPER
      starts a bar right there, as Hedron does (the importer reads them back as barPhase 0). A song whose first bar
      line is later than its start gets a short bar up to that line first.
    - Songs: MARKER pairs with the region flag 1; part markers: MARKER with flag 0. A song that waits for PLAY gets a
      stop marker "!1016" (REAPER runs a marker's action when playback passes it: 1016 is Transport: Stop) a beat
      before the next song's entry, or at the end of its sound if that runs longer.
    - The Hedron plugin's state: see hedronVst3StateLines.
*/

namespace sl
{

namespace
{

//==============================================================================
// REAPER's text

juce::String fmt (double v)
{
    if (! std::isfinite (v)) v = 0.0;
    if (std::abs (v) < 5.0e-15) v = 0.0;
    auto s = juce::String (v, 14);
    if (s.containsChar ('.'))
    {
        while (s.endsWithChar ('0')) s = s.dropLastCharacters (1);
        if (s.endsWithChar ('.')) s = s.dropLastCharacters (1);
    }
    if (s == "-0") s = "0";
    return s;
}

/** A value as REAPER quotes it: as it is when it has no space and doesn't start with a quote; else in ", ' or `
    (whichever it doesn't contain; a ` in a value that has all three becomes '). */
juce::String quote (juce::String s)
{
    s = s.replaceCharacters ("\r\n\t", "   ");
    const bool plain = s.isNotEmpty() && ! s.containsChar (' ') && ! s.startsWithChar ('"') && ! s.startsWithChar ('\'') && ! s.startsWithChar ('`');
    if (plain) return s;
    if (! s.containsChar ('"')) return "\"" + s + "\"";
    if (! s.containsChar ('\'')) return "'" + s + "'";
    if (! s.containsChar ('`')) return "`" + s + "`";
    return "`" + s.replaceCharacter ('`', '\'') + "`";
}

juce::String guid()
{
    return "{" + juce::Uuid().toDashedString().toUpperCase() + "}";
}

juce::String hex2 (int v) { return juce::String::toHexString (juce::jlimit (0, 255, v)).paddedLeft ('0', 2); }

/** Lines with indentation (two spaces per level, as REAPER writes). */
struct Out
{
    juce::String text;
    int depth = 0;
    Out& line (const juce::String& l) { text << juce::String::repeatedString ("  ", depth) << l << "\n"; return *this; }
    Out& open (const juce::String& l) { line ("<" + l); ++depth; return *this; }
    Out& close() { --depth; return line (">"); }
};

juce::String hwout (const TrackOutput& o)
{
    // dest (0-based first channel, + 1024 for one channel), post-fader, volume, pan 0, not muted, phase, source 1/2
    return "HWOUT " + juce::String ((o.channel & 1023) + (o.mono ? 1024 : 0)) + " 0 " + fmt (o.gain) + " 0 0 0 0 -1:U -1";
}

juce::String sourceType (const juce::File& f)
{
    const auto e = f.getFileExtension().toLowerCase();
    if (e == ".mp3") return "MP3";
    if (e == ".flac") return "FLAC";
    if (e == ".ogg") return "VORBIS";
    return "WAVE";   // also AIFF: REAPER reads it as WAVE
}

/** A media path for the project: relative to its folder when the file is inside it, whole otherwise. A relative one
    always with "/" (REAPER on Windows reads it too), so the set folder plays on a Mac and on Windows alike. */
juce::String mediaPath (const juce::File& f, const juce::File& projectDir)
{
    if (f.isAChildOf (projectDir)) return f.getRelativePathFrom (projectDir).replaceCharacter ('\\', '/');
    return f.getFullPathName();
}

double fileSeconds (juce::AudioFormatManager& fm, const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    return r != nullptr && r->sampleRate > 0.0 ? (double) r->lengthInSamples / r->sampleRate : 0.0;
}

//==============================================================================
// The tempo map

struct OutPoint
{
    double time = 0.0, bpm = 120.0;
    bool linear = false;
    int num = 0, den = 0;
    bool partial = false;   // REAPER's "allow a partial measure before this marker": a bar starts right here
};

/** A signature for a bar this many quarter notes long: the beat's denominator if it fits, else 4, 8 ... 64. */
void signatureFor (double qn, int preferDen, int& num, int& den, bool& exact)
{
    exact = true;
    std::vector<int> dens { preferDen, 4, 8, 16, 32, 64 };
    for (int d : dens)
    {
        if (d <= 0) continue;
        const double n = qn * d / 4.0;
        if (std::abs (n - std::round (n)) < 1.0e-6 && std::round (n) >= 1.0 && std::round (n) <= 255.0)
        {
            num = (int) std::round (n);
            den = d;
            return;
        }
    }
    exact = false;
    den = 64;
    num = juce::jlimit (1, 255, (int) std::round (qn * 16.0));
}

bool segmentLinearAt (const TempoMap& m, double t)
{
    const auto& p = m.points();
    size_t k = 0;
    for (size_t i = 0; i < p.size(); ++i)
        if (p[i].time <= t + 1.0e-9) k = i;
    return ! p.empty() && p[k].linear && k + 1 < p.size();
}

std::vector<OutPoint> tempoPoints (const TempoMap& map, int& approximations)
{
    std::vector<OutPoint> out;
    const auto& pts = map.points();
    int curNum = 4, curDen = 4;
    for (size_t i = 0; i < pts.size(); ++i)
    {
        const auto& p = pts[i];
        OutPoint o;
        o.time = p.time;
        o.bpm = p.bpm;
        o.linear = p.linear && i + 1 < pts.size();
        const int songNum = p.num > 0 ? p.num : curNum, songDen = p.den > 0 ? p.den : curDen;
        if (i == 0)
        {
            o.num = songNum;
            o.den = songDen;
        }
        else if (p.num > 0 && p.den > 0 && (p.num != curNum || p.den != curDen))
        {
            o.num = p.num;
            o.den = p.den;
        }
        if (p.barPhase >= 0.0)
        {
            // the bars start anew here: a time signature marker that allows a partial measure before it (REAPER
            // starts a bar right on it). A first bar line later than the point: a short bar up to it first.
            const double barQN = songNum * 4.0 / songDen;
            double phase = std::fmod (p.barPhase, barQN);
            if (phase < 1.0e-6 || phase > barQN - 1.0e-6) phase = 0.0;
            o.partial = i > 0;
            o.num = songNum;
            o.den = songDen;
            if (phase > 0.0)
            {
                bool exact = true;
                signatureFor (phase, songDen, o.num, o.den, exact);
                if (! exact) ++approximations;
                out.push_back (o);
                OutPoint next;
                next.time = map.qnToTime (map.timeToQN (p.time) + phase);
                next.bpm = map.bpmAt (next.time);
                next.linear = segmentLinearAt (map, next.time);
                next.num = songNum;
                next.den = songDen;
                out.push_back (next);
            }
            else out.push_back (o);
        }
        else out.push_back (o);
        if (p.num > 0 && p.den > 0) { curNum = p.num; curDen = p.den; }
        else if (p.barPhase >= 0.0) { curNum = songNum; curDen = songDen; }
    }
    std::stable_sort (out.begin(), out.end(), [] (const OutPoint& a, const OutPoint& b) { return a.time < b.time; });
    // two points at one time (a short bar's end on the next change): the later one in the list wins
    for (size_t i = 1; i < out.size();)
    {
        if (std::abs (out[i].time - out[i - 1].time) < 1.0e-9)
        {
            if (out[i].num <= 0) { out[i].num = out[i - 1].num; out[i].den = out[i - 1].den; }
            out[i].partial = out[i].partial || out[i - 1].partial;
            out.erase (out.begin() + (long) i - 1);
        }
        else ++i;
    }
    return out;
}

//==============================================================================
// MIDI

struct Ev { juce::int64 tick; int order; juce::String key; int st, d1, d2; };

void writeMidiSource (Out& o, const TempoMap& tempo, const TimelineItem& it)
{
    const double q0 = tempo.timeToQN (it.start);
    auto tick = [&] (double t) { return (juce::int64) std::llround ((tempo.timeToQN (t) - q0) * 960.0); };
    std::vector<Ev> evs;
    for (const auto& n : it.notes)
    {
        const auto on = std::max<juce::int64> (0, tick (n.start)), off = std::max (on, tick (n.end));
        const int pitch = juce::jlimit (0, 127, n.pitch), vel = juce::jlimit (1, 127, n.velocity);
        const juce::String key = n.muted ? "Em" : "E";
        evs.push_back ({ on, 2, key, 0x90, pitch, vel });
        evs.push_back ({ off, off == on ? 3 : 0, key, 0x80, pitch, 0 });
    }
    for (const auto& c : it.ccs)
    {
        const auto t = std::max<juce::int64> (0, tick (c.time));
        const bool program = (c.status & 0xF0) == 0xC0;
        evs.push_back ({ t, 1, "E", program ? 0xC0 : 0xB0, juce::jlimit (0, 127, c.number), program ? 0 : juce::jlimit (0, 127, c.value) });
    }
    std::stable_sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });
    const auto endTick = std::max<juce::int64> (evs.empty() ? 0 : evs.back().tick, tick (it.end));

    o.open ("SOURCE MIDI");
    o.line ("HASDATA 1 960 QN");
    o.line ("CCINTERP 32");
    o.line ("POOLEDEVTS " + guid());
    juce::int64 at = 0;
    for (const auto& e : evs)
    {
        o.line (e.key + " " + juce::String (e.tick - at) + " " + hex2 (e.st) + " " + hex2 (e.d1) + " " + hex2 (e.d2));
        at = e.tick;
    }
    o.line ("E " + juce::String (endTick - at) + " b0 7b 00");
    o.line ("CCINTERP 32");
    o.line ("GUID " + guid());
    o.line ("IGNTEMPO 0 120 4 4");
    o.line ("SRCCOLOR 0");
    o.line ("EVTFILTER 0 -1 -1 -1 -1 0 0 0 0 -1 -1 -1 -1 0 -1 0 -1 -1");
    o.close();
}

//==============================================================================
// The Hedron plugin's state

constexpr juce::uint32 kHedronVstId = 1217765949u;   // REAPER's number for the plugin (0x4895A23D)

juce::MemoryBlock componentState (const juce::String& showJson)
{
    // what HedronProcessor::getStateInformation writes (the JSON and a null byte), then JUCE's VST3 wrapper's
    // private data (getStateInformation in juce_audio_plugin_client_VST3.cpp: an int64 0, a ValueTree with the
    // bypass, its size, the magic word)
    juce::MemoryOutputStream c;
    c.writeString (showJson);
    juce::MemoryOutputStream extra;
    extra.writeInt64 (0);
    juce::ValueTree priv ("JUCEPrivateData");
    priv.setProperty ("Bypass", juce::var (false), nullptr);
    priv.writeToStream (extra);
    const auto privateSize = (juce::int64) (extra.getDataSize() - sizeof (juce::int64));
    extra.writeInt64 (privateSize);
    extra << "JUCEPrivateData";
    c.write (extra.getData(), extra.getDataSize());
    return c.getMemoryBlock();
}

} // namespace

juce::String hedronVst3Header()
{
    return "VST \"VST3: Hedron (Hedron)\" Hedron.vst3 0 \"\" " + juce::String (kHedronVstId) + "{ABCDEF019182FAEB4864726E4864726E} \"\"";
}

juce::StringArray hedronVst3StateLines (const juce::String& showJson)
{
    // REAPER's VST3 chunk: the component state's size, 1, the component state, then the controller's (none: 8 zero
    // bytes), as in the band's projects
    const auto comp = componentState (showJson);
    juce::MemoryOutputStream data;
    data.writeInt ((int) comp.getSize());
    data.writeInt (1);
    data.write (comp.getData(), comp.getSize());
    data.writeInt64 (0);

    // REAPER's header: the plugin's number, its magic, the pins (2 in, 2 out, each a channel mask), the data's
    // size, 1, 0x0010FFFF
    juce::MemoryOutputStream head;
    head.writeInt ((int) kHedronVstId);
    head.writeInt ((int) 0xFEED5EEEu);
    head.writeInt (2);
    head.writeInt64 (1); head.writeInt64 (2);
    head.writeInt (2);
    head.writeInt64 (1); head.writeInt64 (2);
    head.writeInt ((int) data.getDataSize());
    head.writeInt (1);
    head.writeInt (0x0010FFFF);

    juce::StringArray lines;
    lines.add (juce::Base64::toBase64 (head.getData(), head.getDataSize()));
    const auto b64 = juce::Base64::toBase64 (data.getData(), data.getDataSize());
    for (int i = 0; i < b64.length(); i += 128) lines.add (b64.substring (i, i + 128));
    lines.add ("AAAQAAAA");   // the program's line (no program name)
    return lines;
}

namespace
{

/** Where each song's sound ends: the end of its last audio clip (not the cues: a guide of the next song lies in it). */
double soundEnd (const ShowSet& s, double from, double to)
{
    double end = -1.0;
    for (const auto& t : s.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.muted || (! t.ownOutputs && t.role == Role::Cues)) continue;
        for (const auto& c : t.clips)
            if (! c.muted && c.position >= from - 1.0e-6 && c.position < to - 1.0e-6) end = std::max (end, c.position + c.length);
    }
    return end;
}

const char* soundName (int sound)
{
    switch (sound) { case 1: return "beep"; case 2: return "woodblock"; case 3: return "cowbell"; default: return "click"; }
}

} // namespace

//==============================================================================
juce::StringArray rppExportLosses (const ShowSet& s, const OutputLayout& place)
{
    juce::StringArray out;
    int pads = 0;
    for (const auto& p : s.samplePads) if (p.file.isNotEmpty()) ++pads;
    if (pads > 0) out.add ("the " + juce::String (pads) + " sample pad" + (pads == 1 ? "" : "s") + ": REAPER has none (their files go on a muted track, to have them)");
    for (const auto& o : s.songOptions)
        if (o.notTonight)
            for (const auto& m : s.markers)
                if (m.region && m.number == o.region) out.add ("\"" + m.name + "\" left out tonight: REAPER has no \"not tonight\", it plays");
    for (const auto& t : s.tracks)
        if (t.kind == SetTrack::Kind::Audio && ! t.ownOutputs && t.role == Role::Original && ! t.clips.empty()
            && place.outputs[(size_t) Role::Original].empty())
        {
            out.add ("the original song (\"" + t.name + "\"): no output in " + place.name + ", so it goes nowhere in REAPER either");
            break;
        }
    if (s.metronome.on && s.metronome.subdivision > 1) out.add ("the metronome's in-between clicks (8ths, triplets, 16ths): REAPER's click plays the beats");
    if (s.metronome.on) out.add ("the metronome's " + juce::String (soundName (s.metronome.sound)) + " sound: REAPER's click source is a beep at the same pitches");
    for (const auto& t : s.tracks)
        if ((t.kind == SetTrack::Kind::Midi || t.kind == SetTrack::Kind::Hedron) && t.reaperMidiOut < 0 && ! t.midiItems.empty())
            out.add ("which MIDI output \"" + t.name + "\" sends to: pick it in REAPER (its MIDI device numbers are REAPER's own)");
    out.add ("the place's interface, the foot switch, Stage mode: REAPER's own settings");
    return out;
}

juce::String rppExportText (const ShowSet& s, const juce::File& project, const RppExportOptions& opt, RppExportReport& report)
{
    report = {};
    const auto dir = project.getParentDirectory();
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    Out o;
    int iid = 1;

    o.open ("REAPER_PROJECT 0.1 \"7.0/Hedron\" " + juce::String ((juce::int64) (juce::Time::currentTimeMillis() / 1000)) + " 0");
    o.open ("NOTES 0 2");
    o.line ("|Written by Hedron from the set \"" + (s.file != juce::File() ? s.file.getFileNameWithoutExtension() : juce::String ("New set"))
            + "\" (outputs as in the place \"" + opt.place.name + "\").");
    o.close();
    o.line ("RIPPLE 0 0");
    o.line ("AUTOXFADE 129");
    o.line ("PANLAW 1");
    o.line ("PROJOFFS 0 0 0");
    o.line ("MAXPROJLEN 0 0");
    o.line ("GRID 3199 8 1 8 1 0 0 0");
    o.line ("TIMEMODE 1 5 -1 30 0 0 -1 0");
    o.line ("PANMODE 3");
    o.line ("RECORD_PATH \"Media\" \"\"");
    o.line ("SAMPLERATE 48000 0 0");
    o.line ("LOCK 1");

    // tempo
    int approx = 0;
    const auto pts = tempoPoints (s.tempo, approx);
    report.tempoPoints = (int) pts.size();
    {
        const auto& p0 = pts.front();
        o.line ("TEMPO " + fmt (p0.bpm) + " " + juce::String (p0.num > 0 ? p0.num : 4) + " " + juce::String (p0.den > 0 ? p0.den : 4) + " 0");
    }
    o.line ("PLAYRATE 1 0 0.25 4");
    o.line ("MASTERAUTOMODE 0");
    o.line ("MASTERMUTESOLO 0");
    for (const auto& m : s.masterOutputs) o.line ("MASTER" + hwout (m).replace (" 0 0 0 0 -1:U -1", " 0 0 0 0 -1"));
    o.line ("MASTER_NCH 2 2");
    o.line ("MASTER_VOLUME " + fmt (s.masterVolume) + " 0 -1 -1 1");
    o.line ("MASTER_PANMODE 3");
    o.line ("MASTER_FX 1");
    o.line ("MASTER_SEL 0");
    o.open ("TEMPOENVEX");
    o.line ("EGUID " + guid());
    o.line ("ACT 0 -1");
    o.line ("VIS 1 0 1");
    o.line ("LANEHEIGHT 0 0");
    o.line ("ARM 0");
    o.line ("DEFSHAPE 1 -1 -1");
    for (const auto& p : pts)
    {
        auto l = "PT " + juce::String (p.time, 12) + " " + juce::String (p.bpm, 10) + " " + (p.linear ? "0" : "1");
        // signature = num + den * 65536; flags: 1 a time signature, 4 a partial measure allowed before it
        if (p.num > 0 && p.den > 0) l << " " << (p.num + p.den * 65536) << " 0 " << (p.partial ? 5 : 1);
        o.line (l);
    }
    o.close();
    if (approx > 0) report.notes.push_back (juce::String (approx) + " bar(s) where a song's first bar line isn't on a 64th: REAPER's bar there is a little different");

    // markers, regions, stop markers
    {
        int maxMarker = 0;
        for (const auto& m : s.markers) if (! m.region) maxMarker = std::max (maxMarker, m.number);
        struct Mk { double time; juce::String line; };
        std::vector<Mk> lines;
        for (const auto& m : s.markers)
        {
            if (m.region)
            {
                lines.push_back ({ m.time, "MARKER " + juce::String (m.number) + " " + fmt (m.time) + " " + quote (m.name) + " 1 " + juce::String (m.colour) + " 1 B " + guid() + " 0" });
                lines.push_back ({ m.end, "MARKER " + juce::String (m.number) + " " + fmt (m.end) + " \"\" 1" });
                ++report.regions;
            }
            else
            {
                lines.push_back ({ m.time, "MARKER " + juce::String (m.number) + " " + fmt (m.time) + " " + quote (m.name) + " 0 " + juce::String (m.colour) + " 1 B " + guid() + " 0" });
                ++report.markers;
            }
        }
        // wait for PLAY: a stop marker a beat before where the next song begins (not before the end of this one's sound)
        std::vector<const TimelineMarker*> regions;
        for (const auto& m : s.markers) if (m.region) regions.push_back (&m);
        std::stable_sort (regions.begin(), regions.end(), [] (const TimelineMarker* a, const TimelineMarker* b) { return a->time < b->time; });
        auto stop = [&] (double t)
        {
            if (! opt.stopMarkers) return;
            lines.push_back ({ t, "MARKER " + juce::String (++maxMarker) + " " + fmt (std::max (0.0, t)) + " !1016 0 0 1 B " + guid() + " 0" });
            ++report.stopMarkers;
        };
        for (size_t r = 0; r < regions.size(); ++r)
        {
            const auto* m = regions[r];
            const double next = r + 1 < regions.size() ? regions[r + 1]->time : 1.0e12;
            const double end = soundEnd (s, m->time, next);
            if (r + 1 == regions.size())
            {
                stop (std::max (end, m->end));   // the end of the set
                continue;
            }
            const auto* song = s.findOptions (m->number);
            if (song != nullptr && song->goOn) continue;
            const double entry = s.songEntry (regions[r + 1]->time, m->time);
            int num = 4, den = 4;
            s.tempo.timeSigAt (entry, num, den);
            double at = s.tempo.qnToTime (std::max (0.0, s.tempo.timeToQN (entry) - 4.0 / juce::jmax (1, den)));
            if (end > at) at = end;
            stop (at);
        }
        std::stable_sort (lines.begin(), lines.end(), [] (const Mk& a, const Mk& b) { return a.time < b.time; });
        for (const auto& l : lines) o.line (l.line);
    }

    // tracks
    auto trackHead = [&] (const juce::String& name, float volume, float pan, bool muted, double playOffset, int midiOut, bool mainSend,
                          const std::vector<TrackOutput>& outs)
    {
        const auto id = guid();
        o.open ("TRACK " + id);
        o.line ("NAME " + quote (name));
        o.line ("PEAKCOL 16576");
        o.line ("BEAT -1");
        o.line ("AUTOMODE 0");
        o.line ("PANLAWFLAGS 3");
        o.line ("VOLPAN " + fmt (volume) + " " + fmt (pan) + " -1 -1 1");
        o.line ("MUTESOLO " + juce::String (muted ? 1 : 0) + " 0 0");
        o.line ("IPHASE 0");
        o.line (std::abs (playOffset) > 1.0e-9 ? "PLAYOFFS " + fmt (playOffset) + " 0" : juce::String ("PLAYOFFS 0 1"));
        o.line ("ISBUS 0 0");
        o.line ("BUSCOMP 0 0 0 0 0");
        o.line ("SHOWINMIX 1 0.6667 0.5 1 0.5 0 0 0 0");
        o.line ("SEL 0");
        o.line ("REC 0 0 0 0 0 0 0 0");
        o.line ("VU 2");
        o.line ("TRACKHEIGHT 0 0 0 0 0 0 0");
        o.line ("INQ 0 0 0 0.5 100 0 0 100");
        o.line ("NCHAN 2");
        o.line ("FX 1");
        o.line ("TRACKID " + id);
        o.line ("PERF 0");
        o.line ("MIDIOUT " + juce::String (midiOut));
        o.line ("MAINSEND " + juce::String (mainSend ? 1 : 0) + " 0");
        for (const auto& out : outs) o.line (hwout (out));
        ++report.tracks;
    };
    auto itemHead = [&] (double pos, double len, bool loop, double fadeIn, double fadeOut, bool muted, const juce::String& name, double gain)
    {
        o.open ("ITEM");
        o.line ("POSITION " + fmt (pos));
        o.line ("SNAPOFFS 0");
        o.line ("LENGTH " + fmt (len));
        o.line ("LOOP " + juce::String (loop ? 1 : 0));
        o.line ("ALLTAKES 0");
        o.line ("FADEIN 1 " + fmt (fadeIn) + " 0 1 0 0 0");
        o.line ("FADEOUT 1 " + fmt (fadeOut) + " 0 1 0 0 0");
        o.line ("MUTE " + juce::String (muted ? 1 : 0) + " 0");
        o.line ("SEL 0");
        o.line ("IGUID " + guid());
        o.line ("IID " + juce::String (iid++));
        o.line ("NAME " + quote (name));
        o.line ("VOLPAN " + fmt (gain) + " 0 1 -1");
    };
    auto audioItem = [&] (double pos, double len, double offset, double rate, bool keepPitch, bool loop, double fadeIn, double fadeOut, bool muted,
                          const juce::String& name, double gain, const juce::File& file)
    {
        itemHead (pos, len, loop, fadeIn, fadeOut, muted, name, gain);
        o.line ("SOFFS " + fmt (offset));
        o.line ("PLAYRATE " + fmt (rate) + (keepPitch ? " 1" : " 0") + " 0 -1 0 0.0025");   // 1: at its own pitch; 0: the pitch follows the rate
        o.line ("CHANMODE 0");
        o.line ("GUID " + guid());
        o.open ("SOURCE " + sourceType (file));
        o.line ("FILE " + quote (mediaPath (file, dir)));
        o.close();
        o.close();
    };
    auto midiItem = [&] (const TimelineItem& it)
    {
        itemHead (it.start, std::max (0.0, it.end - it.start), false, 0.0, 0.0, false, it.name, 1.0);
        o.line ("SOFFS 0 0");
        o.line ("PLAYRATE 1 1 0 -1 0 0.0025");
        o.line ("CHANMODE 0");
        o.line ("GUID " + guid());
        writeMidiSource (o, s.tempo, it);
        o.close();
        ++report.midiItems;
    };
    auto midiOutOf = [] (const SetTrack& t) { return t.reaperMidiOut >= 0 ? t.reaperMidiOut * 32 + juce::jlimit (0, 16, t.midiChannel) : -1; };

    for (const auto& t : s.tracks)
    {
        if (t.kind == SetTrack::Kind::Audio)
        {
            const bool own = t.ownOutputs;
            const auto& outs = own ? t.outputs : opt.place.outputs[(size_t) juce::jlimit (0, kRoles - 1, (int) t.role)];
            trackHead (t.name, t.volume, t.pan, t.muted, 0.0, -1, own && t.toMaster, outs);
            for (const auto& c : t.clips)
            {
                const auto f = s.resolve (c.file);
                if (! f.existsAsFile() && std::find (report.missingFiles.begin(), report.missingFiles.end(), c.file) == report.missingFiles.end())
                    report.missingFiles.push_back (c.file);
                audioItem (c.position, c.length, c.offset, c.rate > 0.0 ? c.rate : 1.0, c.keepPitch, c.loop, c.fadeIn, c.fadeOut, c.muted,
                           c.name.isNotEmpty() ? c.name : f.getFileName(), c.gain, f);
                ++report.audioClips;
            }
            o.close();
            if (! own && outs.empty() && ! t.clips.empty())
                report.notes.push_back ("\"" + t.name + "\" (" + roleName (t.role) + ") has no output in " + opt.place.name
                                        + ": in REAPER it goes nowhere (no master send, no hardware output), as in Hedron");
            continue;
        }

        const bool hedron = t.kind == SetTrack::Kind::Hedron;
        trackHead (t.name, t.volume, t.pan, t.muted, t.playOffset, midiOutOf (t), true, {});
        if (hedron)
        {
            report.hasShow = s.show.isNotEmpty();
            o.open ("FXCHAIN");
            o.line ("SHOW 0");
            o.line ("LASTSEL 0");
            o.line ("DOCKED 0");
            o.line ("BYPASS 0 0 0");
            o.open (hedronVst3Header());
            for (const auto& l : hedronVst3StateLines (s.show.isNotEmpty() ? s.show : juce::String ("{}"))) o.line (l);
            o.close();
            o.line ("FLOATPOS 0 0 0 0");
            o.line ("FXID " + guid());
            o.line ("WAK 0 0");
            o.close();
            if (! report.hasShow) report.notes.push_back ("the set has no light show: the Hedron plugin on \"" + t.name + "\" starts empty");
        }
        for (const auto& it : t.midiItems) midiItem (it);
        o.close();
        if (t.reaperMidiOut < 0 && ! t.midiItems.empty())
            report.todo.push_back ("\"" + t.name + "\": pick its MIDI output in REAPER (the track's routing button)"
                                   + (t.midiChannel > 0 ? ", channel " + juce::String (t.midiChannel) : juce::String())
                                   + (t.midiDevice.isNotEmpty() ? " (in Hedron: \"" + t.midiDevice + "\")" : juce::String()));
    }

    // Hedron's metronome: REAPER click sources on their own track, on the click's output
    const auto& clickOuts = opt.place.outputs[(size_t) Role::Click];
    if (s.metronome.on && s.metronome.volume > 0.0f)
    {
        const auto& me = s.metronome;
        trackHead ("Metronome (Hedron)", me.volume, 0.0f, false, 0.0, -1, false, clickOuts);
        const double freqs[][2] = { { 2600.0, 1700.0 }, { 1760.0, 880.0 }, { 1150.0, 820.0 }, { 800.0, 540.0 } };
        const auto& f = freqs[juce::jlimit (0, 3, me.sound)];
        // the item's stretches: the whole set (between songs too, as Hedron clicks) or each song's count-in, cut where
        // the time signature changes (the accent pattern is a bar long)
        std::vector<std::pair<double, double>> spans;
        std::vector<const TimelineMarker*> regions;
        for (const auto& m : s.markers) if (m.region) regions.push_back (&m);
        if (me.countInOnly)
        {
            const auto starts = findSongStarts (s);
            for (size_t r = 0; r < regions.size(); ++r)
                if (starts[r] > regions[r]->time + 1.0e-6) spans.push_back ({ regions[r]->time, starts[r] });
        }
        else
        {
            std::vector<double> cuts { 0.0 };
            for (const auto* m : regions) cuts.push_back (m->time);
            std::sort (cuts.begin(), cuts.end());
            const double end = s.length();
            for (size_t i = 0; i < cuts.size(); ++i)
            {
                const double b = i + 1 < cuts.size() ? cuts[i + 1] : end;
                if (b > cuts[i] + 1.0e-6) spans.push_back ({ cuts[i], b });
            }
        }
        std::vector<std::pair<double, double>> pieces;
        for (const auto& sp : spans)
        {
            double a = sp.first;
            for (const auto& p : pts)
                if (p.num > 0 && p.time > a + 1.0e-6 && p.time < sp.second - 1.0e-6) { pieces.push_back ({ a, p.time }); a = p.time; }
            pieces.push_back ({ a, sp.second });
        }
        for (const auto& pc : pieces)
        {
            int num = 4, den = 4;
            s.tempo.timeSigAt (pc.first + 1.0e-6, num, den);
            const int beats = juce::jlimit (1, 16, num);
            juce::String pattern;
            juce::int64 bits = 0;
            for (int b = 0; b < beats; ++b)
            {
                const bool accent = me.accent && b == 0;
                pattern << (accent ? "A" : "B");
                bits |= (juce::int64) (accent ? 1 : 2) << (2 * b);
            }
            itemHead (pc.first, pc.second - pc.first, true, 0.0, 0.0, false, "Click source", 1.0);
            o.line ("SOFFS 0");
            o.line ("PLAYRATE 1 1 0 -1 0 0.0025");
            o.line ("CHANMODE 0");
            o.line ("GUID " + guid());
            o.open ("SOURCE CLICK");
            o.line ("AUTO 1 0");
            o.line ("BPM " + fmt (s.tempo.bpmAt (pc.first)));
            o.line ("BPI " + juce::String (num) + " " + juce::String (den));
            o.line ("VOL " + fmt (me.accent ? 1.0 : 0.85) + " 0.85");
            o.line ("BEATLEN 4");
            o.line ("FREQ " + fmt (me.accent ? f[0] : f[1]) + " " + fmt (f[1]) + " 5");
            o.line ("SAMPLES \"\" \"\" \"\" \"\"");
            o.line ("SPLIGNORE 0 0");
            o.line ("SPLDEF 2 660 \"\" 0 \"\"");
            o.line ("SPLDEF 3 440 \"\" 0 \"\"");
            o.line ("PATTERN 0 " + juce::String (bits));
            o.line ("PATTERNSTR " + pattern);
            o.line ("MULT 1");
            o.close();
            o.close();
            ++report.clickItems;
        }
        o.close();
        if (clickOuts.empty()) report.notes.push_back ("the metronome has no output in " + opt.place.name + ": its track in REAPER goes nowhere");
    }

    // the spoken cues and the count-ins: audio items where the player plays them
    {
        std::vector<juce::String> missing;
        auto cues = planCues (s, opt.voiceFolder, &missing);
        report.missingVoices = missing;
        if (! cues.empty())
        {
            std::stable_sort (cues.begin(), cues.end(), [] (const PlannedCue& a, const PlannedCue& b) { return a.time < b.time; });
            const auto folder = dir.getChildFile (project.getFileNameWithoutExtension() + " cues");
            report.cueFolder = folder;
            if (opt.writeCueFiles) folder.createDirectory();
            std::map<juce::String, std::pair<juce::File, double>> copied;   // source path -> copy, length
            std::map<juce::String, double> attacks;
            auto fileFor = [&] (const PlannedCue& c) -> std::pair<juce::File, double>
            {
                const auto key = c.beep ? juce::String ("<beep>") : c.file.getFullPathName();
                if (auto it = copied.find (key); it != copied.end()) return it->second;
                juce::File target;
                double len = 0.0;
                if (c.beep)
                {
                    target = folder.getChildFile ("beep.wav");
                    const auto beep = countInBeep (48000.0);
                    len = (double) beep.size() / 48000.0;
                    if (opt.writeCueFiles)
                    {
                        target.deleteFile();
                        if (auto stream = target.createOutputStream())
                        {
                            juce::WavAudioFormat wav;
                            std::unique_ptr<juce::OutputStream> os (stream.release());
                            if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
                            {
                                const float* ch[] = { beep.data() };
                                w->writeFromFloatArrays (ch, 1, (int) beep.size());
                            }
                        }
                    }
                }
                else
                {
                    target = opt.writeCueFiles ? folder.getChildFile (c.file.getFileName()) : c.file;
                    if (opt.writeCueFiles && target != c.file) c.file.copyFileTo (target);
                    len = fileSeconds (fm, c.file);
                }
                copied[key] = { target, len };
                return copied[key];
            };
            trackHead ("Cues", s.cues.volume, 0.0f, false, 0.0, -1, false, opt.place.outputs[(size_t) Role::Cues]);
            for (const auto& c : cues)
            {
                const auto [file, len] = fileFor (c);
                double at = c.time;
                if (c.onBeat)
                {
                    auto a = attacks.find (c.file.getFullPathName());
                    if (a == attacks.end()) a = attacks.insert ({ c.file.getFullPathName(), soundAttack (c.file) }).first;
                    at -= a->second;
                }
                audioItem (std::max (0.0, at), len, 0.0, 1.0, true, false, 0.0, 0.0, false, c.beep ? juce::String ("beep") : c.key, 1.0, file);
                ++(c.beep ? report.beepItems : report.cueItems);
            }
            o.close();
            if (opt.place.outputs[(size_t) Role::Cues].empty()) report.notes.push_back ("the cues have no output in " + opt.place.name + ": the Cues track goes nowhere");
        }
        if (! missing.empty())
            report.notes.push_back (juce::String ((int) missing.size()) + " spoken cue(s) without a voice file yet, not in the project: " + juce::StringArray (missing.data(), (int) missing.size()).joinIntoString (", "));
    }

    // the sample pads: REAPER has none; their files on a muted track, one after the other, to have them
    {
        std::vector<const SamplePad*> pads;
        for (const auto& p : s.samplePads) if (p.file.isNotEmpty()) pads.push_back (&p);
        if (! pads.empty())
        {
            trackHead ("Sample pads (Hedron, muted)", 1.0f, 0.0f, true, 0.0, -1, false, opt.place.outputs[(size_t) Role::Samples]);
            double at = 0.0;
            for (const auto* p : pads)
            {
                const auto f = s.resolve (p->file);
                const double len = std::max (0.5, fileSeconds (fm, f));
                audioItem (at, len, 0.0, 1.0, true, false, 0.0, 0.0, false, p->name.isNotEmpty() ? p->name : f.getFileNameWithoutExtension(), p->gain, f);
                at += len + 1.0;
                ++report.padItems;
            }
            o.close();
        }
    }

    o.close();   // REAPER_PROJECT
    return o.text;
}

bool exportRpp (const ShowSet& s, const juce::File& project, const RppExportOptions& opt, RppExportReport& report, juce::String& error)
{
    if (! project.getParentDirectory().createDirectory().wasOk())
    {
        error = "Couldn't make the folder " + project.getParentDirectory().getFullPathName();
        return false;
    }
    const auto text = rppExportText (s, project, opt, report);
    juce::TemporaryFile tmp (project);
    if (! tmp.getFile().replaceWithText (text, false, false, "\n") || ! tmp.overwriteTargetFileWithTemporary())
    {
        error = "Couldn't write " + project.getFullPathName() + " (is the folder writable, the disk full?)";
        return false;
    }
    error.clear();
    return true;
}

} // namespace sl
