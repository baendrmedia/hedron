#include "AppTests.h"
#include "../Source/RppExport.h"
#include "../Source/RppImport.h"
#include "../Source/AppPlayer.h"
#include "../Source/AppLogic.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <map>

using namespace sl;

namespace
{

bool near (double a, double b, double tol = 1.0e-6) { return std::abs (a - b) < tol; }

juce::File tempFolder (const char* what)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile (juce::String ("hedron-") + what + "-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    dir.createDirectory();
    return dir;
}

/** A mono 48 kHz WAV: silence, then a tone (so a spoken number's attack is known). */
void writeTone (const juce::File& f, double seconds, double silence = 0.0)
{
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    const int n = (int) (seconds * 48000.0), quiet = (int) (silence * 48000.0);
    std::vector<float> d ((size_t) n, 0.0f);
    for (int i = quiet; i < n; ++i) d[(size_t) i] = 0.3f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / 48000.0);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (16)))
    {
        const float* ch[] = { d.data() };
        w->writeFromFloatArrays (ch, 1, n);
    }
}

const SetTrack* trackNamed (const ShowSet& set, const juce::String& name)
{
    for (const auto& t : set.tracks)
        if (t.name == name) return &t;
    return nullptr;
}

bool hasLine (const std::vector<juce::String>& lines, const char* text)
{
    for (const auto& l : lines) if (l.contains (text)) return true;
    return false;
}

/** The text is REAPER's chunk format: one thing per line, two spaces per level, every < closed by a > on its own line. */
bool wellFormed (const juce::String& text, juce::String& why)
{
    juce::StringArray lines;
    lines.addLines (text);
    while (! lines.isEmpty() && lines[lines.size() - 1].isEmpty()) lines.remove (lines.size() - 1);
    int depth = 0;
    for (int i = 0; i < lines.size(); ++i)
    {
        const auto& l = lines[i];
        const auto body = l.trimStart();
        const int indent = l.length() - body.length();
        if (body.isEmpty()) { why = "empty line " + juce::String (i + 1); return false; }
        if (l.containsChar ('\t') || l.endsWithChar (' ') || l.containsChar ('\r')) { why = "tab or trailing space, line " + juce::String (i + 1); return false; }
        const bool closes = body == ">";
        const int want = (closes ? depth - 1 : depth) * 2;
        if (indent != want) { why = "indent " + juce::String (indent) + " not " + juce::String (want) + " at line " + juce::String (i + 1) + ": " + l; return false; }
        if (closes) { if (--depth < 0) { why = "> without < at line " + juce::String (i + 1); return false; } }
        else if (body.startsWithChar ('<'))
        {
            if (! juce::CharacterFunctions::isUpperCase (body[1])) { why = "block name at line " + juce::String (i + 1); return false; }
            ++depth;
        }
        else if (i == 0) { why = "doesn't start with a block"; return false; }
    }
    if (depth != 0) { why = juce::String (depth) + " block(s) not closed"; return false; }
    if (! lines[0].startsWith ("<REAPER_PROJECT ")) { why = "not a REAPER project"; return false; }
    return true;
}

juce::int64 tickOf (const TempoMap& tempo, double itemStart, double t)
{
    return (juce::int64) std::llround ((tempo.timeToQN (t) - tempo.timeToQN (itemStart)) * 960.0);
}

/** The MIDI of two tracks to the tick: every item's notes (pitch, velocity, mute, start and end) and CC / program changes. */
void sameMidi (const SetTrack& a, const TempoMap& ta, const SetTrack& b, const TempoMap& tb, int& failures)
{
    APP_CHECK (a.midiItems.size() == b.midiItems.size());
    if (a.midiItems.size() != b.midiItems.size()) return;
    for (size_t i = 0; i < a.midiItems.size(); ++i)
    {
        const auto& x = a.midiItems[i];
        const auto& y = b.midiItems[i];
        APP_CHECK (x.name == y.name && near (x.start, y.start, 1.0e-6) && near (x.end, y.end, 1.0e-6));
        APP_CHECK (x.notes.size() == y.notes.size() && x.ccs.size() == y.ccs.size());
        if (x.notes.size() != y.notes.size() || x.ccs.size() != y.ccs.size()) { std::printf ("  item %s: %d/%d notes, %d/%d cc\n", x.name.toRawUTF8(), (int) x.notes.size(), (int) y.notes.size(), (int) x.ccs.size(), (int) y.ccs.size()); continue; }
        int bad = 0;
        for (size_t k = 0; k < x.notes.size(); ++k)
        {
            const auto& n = x.notes[k];
            const auto& m = y.notes[k];
            if (n.pitch != m.pitch || n.velocity != m.velocity || n.muted != m.muted
                || tickOf (ta, x.start, n.start) != tickOf (tb, y.start, m.start) || tickOf (ta, x.start, n.end) != tickOf (tb, y.start, m.end)) ++bad;
        }
        for (size_t k = 0; k < x.ccs.size(); ++k)
        {
            const auto& c = x.ccs[k];
            const auto& d = y.ccs[k];
            if (c.status != d.status || c.number != d.number || c.value != d.value || tickOf (ta, x.start, c.time) != tickOf (tb, y.start, d.time)) ++bad;
        }
        APP_CHECK (bad == 0);
        if (bad > 0) std::printf ("  item %s: %d event(s) differ\n", x.name.toRawUTF8(), bad);
    }
}

/** The bar and beat lines of two maps over a stretch: the same times, bars and beats. */
void sameGrid (const TempoMap& a, const TempoMap& b, double t0, double t1, int& failures,
               std::vector<std::pair<double, double>> shortBars = {})
{
    // shortBars: a song whose first bar line is after its start: REAPER makes the stretch before it a short bar of
    // its own (Hedron counts it as the end of the song's first bar): the same lines, numbered as a bar there
    auto inShort = [&] (double t) { for (auto& sb : shortBars) if (t >= sb.first - 1.0e-6 && t < sb.second - 1.0e-6) return true; return false; };
    const auto ga = a.grid (t0, t1), gb = b.grid (t0, t1);
    APP_CHECK (ga.size() == gb.size());
    int bad = 0;
    for (size_t i = 0; i < std::min (ga.size(), gb.size()); ++i)
        if (! near (ga[i].time, gb[i].time, 1.0e-6) || (! inShort (ga[i].time) && (ga[i].bar != gb[i].bar || ga[i].beat != gb[i].beat)))
        {
            if (bad++ < 5) std::printf ("  grid line %d: %.6f bar %d beat %d / %.6f bar %d beat %d\n", (int) i, ga[i].time, ga[i].bar, ga[i].beat, gb[i].time, gb[i].bar, gb[i].beat);
        }
    APP_CHECK (bad == 0);
    for (double t = t0; t < t1; t += 0.37) APP_CHECK (near (a.bpmAt (t), b.bpmAt (t), 1.0e-6));
}

/** Two sets' audio clips on a track, as REAPER keeps them. */
void sameClips (const ShowSet& sa, const SetTrack& a, const ShowSet& sb, const SetTrack& b, int& failures)
{
    APP_CHECK (a.clips.size() == b.clips.size());
    if (a.clips.size() != b.clips.size()) return;
    for (size_t i = 0; i < a.clips.size(); ++i)
    {
        const auto& x = a.clips[i];
        const auto& y = b.clips[i];
        const bool same = sa.resolve (x.file) == sb.resolve (y.file) && near (x.position, y.position) && near (x.length, y.length)
                          && near (x.offset, y.offset) && near (x.rate, y.rate) && x.keepPitch == y.keepPitch && near (x.gain, y.gain) && near (x.fadeIn, y.fadeIn)
                          && near (x.fadeOut, y.fadeOut) && x.loop == y.loop && x.muted == y.muted;
        APP_CHECK (same);
        if (! same) std::printf ("  clip %s on %s: %s %.6f+%.6f off %.6f / %s %.6f+%.6f off %.6f\n", x.name.toRawUTF8(), a.name.toRawUTF8(),
                                 sa.resolve (x.file).getFullPathName().toRawUTF8(), x.position, x.length, x.offset,
                                 sb.resolve (y.file).getFullPathName().toRawUTF8(), y.position, y.length, y.offset);
    }
}

bool sameOutputs (const std::vector<TrackOutput>& a, const std::vector<TrackOutput>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].channel != b[i].channel || a[i].mono != b[i].mono || ! near (a[i].gain, b[i].gain)) return false;
    return true;
}

TimelineItem item (const char* name, double start, double end)
{
    TimelineItem it;
    it.name = name;
    it.start = start;
    it.end = end;
    return it;
}

//==============================================================================
/** A set made in Hedron, written as a REAPER project and read back: everything REAPER can hold comes back as it was. */
void roundTrip (int& failures)
{
    const auto dir = tempFolder ("rpp-export");
    const auto media = dir.getChildFile ("Media"), voice = dir.getChildFile ("Voice");
    for (auto* n : { "alpha.wav", "bravo.wav", "charlie.wav", "click.wav", "guide.wav", "keys.wav", "speech.wav", "orig.wav" })
        writeTone (media.getChildFile (n), 6.0);
    for (auto* n : { "alpha", "bravo", "charlie", "one", "two", "three", "four", "break" })
        writeTone (voice.getChildFile (juce::String (n) + ".wav"), 0.6, 0.05);   // loud from 50 ms on
    const auto elsewhere = tempFolder ("rpp-export-elsewhere");
    writeTone (elsewhere.getChildFile ("far away.wav"), 2.0);

    ShowSet s;
    s.file = dir.getChildFile ("My Set.hedronset");
    // tempo: 120 4/4, a ramp from 10 s to 20 s (100 -> 140), 3/4 at 20 s; Bravo's head at 40.3 s (bars start anew there),
    // Charlie's at 70 s with its first bar line 2 beats in
    {
        std::vector<TempoPoint> p;
        p.push_back ({ 0.0, 120.0, 4, 4, false, -1.0 });
        p.push_back ({ 10.0, 100.0, 0, 0, true, -1.0 });
        p.push_back ({ 20.0, 140.0, 3, 4, false, -1.0 });
        p.push_back ({ 40.3, 110.0, 4, 4, false, 0.0 });
        p.push_back ({ 70.0, 128.0, 4, 4, false, 2.0 });
        s.tempo.set (p);
    }
    auto region = [&] (int n, const char* name, double a, double b, int colour)
    {
        TimelineMarker m;
        m.region = true; m.number = n; m.name = name; m.time = a; m.end = b; m.colour = colour;
        s.markers.push_back (m);
    };
    auto marker = [&] (int n, const char* name, double a)
    {
        TimelineMarker m;
        m.number = n; m.name = juce::String::fromUTF8 (name); m.time = m.end = a;
        s.markers.push_back (m);
    };
    region (1, "Alpha", 0.0, 38.0, 0);
    marker (1, "Verse", 2.0);
    marker (2, "Chorus, all \"big\"", 12.0);
    region (2, "Bravo", 40.3, 68.0, 16711680);
    marker (3, "Br\xc3\xbc" "cke", 45.0);
    region (3, "Charlie", 70.0, 100.0, 33023);
    std::stable_sort (s.markers.begin(), s.markers.end(), [] (const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });

    auto clip = [] (const juce::String& file, double pos, double len)
    {
        AudioClip c;
        c.file = file; c.name = juce::File::createFileWithoutCheckingPath ("/" + file).getFileName(); c.position = pos; c.length = len;
        return c;
    };
    SetTrack backing;
    backing.name = "Backing track";
    backing.role = Role::Song;
    backing.volume = 0.8f;
    backing.pan = -0.25f;
    backing.clips.push_back (clip ("Media/alpha.wav", 2.0, 5.5));
    backing.clips.back().offset = 0.25; backing.clips.back().fadeIn = 0.01; backing.clips.back().fadeOut = 0.5; backing.clips.back().gain = 0.7f;
    backing.clips.push_back (clip ("Media/bravo.wav", 42.0, 12.0));
    backing.clips.back().loop = true; backing.clips.back().rate = 1.01; backing.clips.back().keepPitch = false;
    backing.clips.push_back (clip ("Media/charlie.wav", 72.0, 5.0));
    backing.clips.back().muted = true;
    backing.clips.push_back (clip (elsewhere.getChildFile ("far away.wav").getFullPathName(), 80.0, 2.0));
    s.tracks.push_back (backing);

    SetTrack click; click.name = "Click"; click.role = Role::Click; click.clips.push_back (clip ("Media/click.wav", 2.0, 6.0)); s.tracks.push_back (click);
    SetTrack guide; guide.name = "Guide"; guide.role = Role::Cues; guide.volume = 1.5f; guide.clips.push_back (clip ("Media/guide.wav", 38.5, 3.0)); s.tracks.push_back (guide);
    SetTrack samples; samples.name = "Samples"; samples.role = Role::Samples; samples.muted = true; samples.clips.push_back (clip ("Media/speech.wav", 50.0, 4.0)); s.tracks.push_back (samples);
    SetTrack orig; orig.name = "Original song"; orig.role = Role::Original; orig.clips.push_back (clip ("Media/orig.wav", 2.0, 6.0)); s.tracks.push_back (orig);
    SetTrack keys; keys.name = "Keys"; keys.ownOutputs = true; keys.toMaster = true; keys.outputs = { TrackOutput { 6, true, 0.5f }, TrackOutput { 8, false, 1.0f } };
    keys.clips.push_back (clip ("Media/keys.wav", 74.0, 6.0)); s.tracks.push_back (keys);

    SetTrack jan;
    jan.name = "Midi In Helix Jan";
    jan.kind = SetTrack::Kind::Midi;
    jan.reaperMidiOut = 11;
    jan.midiChannel = 5;
    jan.playOffset = -0.067;
    {
        auto it = item ("Crunch", 0.0, 8.0);
        it.ccs.push_back ({ 0.0, 69, 2, 0xB0 });
        it.ccs.push_back ({ 0.25, 5, 0, 0xC0 });
        it.ccs.push_back ({ 3.5, 7, 127, 0xB0 });
        it.notes.push_back ({ 0.5, 1.0, 60, false, 100 });
        it.notes.push_back ({ 11.0 / 3.0, 4.0, 62, true, 64 });   // off the grid: to the tick
        jan.midiItems.push_back (it);
        auto ramp = item ("Lead", 12.0, 30.0);                    // across the ramp and the 3/4
        ramp.ccs.push_back ({ 15.123456, 69, 3, 0xB0 });
        ramp.ccs.push_back ({ 21.0, 70, 1, 0xB0 });
        jan.midiItems.push_back (ramp);
    }
    s.tracks.push_back (jan);
    SetTrack rene; rene.name = "Helix Rene"; rene.kind = SetTrack::Kind::Midi; rene.midiChannel = 2; rene.midiDevice = "HX Stomp";
    { auto it = item ("Clean", 40.3, 50.0); it.ccs.push_back ({ 40.3, 69, 0, 0xB0 }); rene.midiItems.push_back (it); }
    s.tracks.push_back (rene);

    SetTrack lights;
    lights.name = "Hedron";
    lights.kind = SetTrack::Kind::Hedron;
    lights.reaperMidiOut = 9;
    {
        auto it = item ("Hedron parts - Alpha", 0.0, 38.0);
        it.notes.push_back ({ 0.0, 0.25, 36, false, 100 });
        it.notes.push_back ({ 2.0, 2.0, 37, false, 3 });            // no length
        it.notes.push_back ({ 12.0, 14.0, 80, true, 100 });
        lights.midiItems.push_back (it);
        auto b = item ("Hedron parts - Bravo", 40.3, 68.0);
        b.notes.push_back ({ 41.0, 42.0, 38, false, 100 });
        lights.midiItems.push_back (b);
    }
    s.tracks.push_back (lights);
    s.show = juce::String::fromUTF8 (R"({"format": "stagelights-show", "songs": [{"name": "Alpha"}], "note": "ä ö ok <> ` ' \"", "master": 1.0})");

    s.metronome.on = true;
    s.metronome.volume = 0.4f;
    s.metronome.accent = true;
    s.cues.on = true;
    s.cues.folder = voice.getFullPathName();
    s.cues.volume = 0.6f;
    s.countIns.push_back ({ 50.0, 4, false });   // beeps
    s.countIns.push_back ({ 60.0, 2, true });    // "one, two"
    s.spokenWords.push_back ({ 55.0, "Break" });
    s.optionsFor (2).goOn = true;                // Bravo goes on into Charlie
    s.optionsFor (3).notTonight = true;
    SamplePad pad; pad.name = "Speech"; pad.file = "Media/speech.wav"; s.samplePads.push_back (pad);

    const auto place = exampleLayouts()[0];   // Rehearsal X32
    RppExportOptions opt;
    opt.place = place;
    const auto project = dir.getChildFile ("My Set.RPP");
    RppExportReport rep;
    juce::String error;
    APP_CHECK (exportRpp (s, project, opt, rep, error));
    APP_CHECK (project.existsAsFile());
    const auto text = project.loadFileAsString();
    juce::String why;
    APP_CHECK (wellFormed (text, why));
    if (why.isNotEmpty()) std::printf ("  RPP not well-formed: %s\n", why.toRawUTF8());
    APP_CHECK (text.contains ("FILE \"Media/alpha.wav\"") || text.contains ("FILE Media/alpha.wav"));     // relative to the project
    APP_CHECK (text.contains (elsewhere.getChildFile ("far away.wav").getFullPathName()));                 // outside it: whole
    APP_CHECK (text.contains ("MAINSEND 0 0\n    HWOUT 1026 0 1 0 0 0 0 -1:U -1"));                       // the click: X32 out 3, mono
    APP_CHECK (text.contains ("HWOUT 1027 0 1 0 0 0 0 -1:U -1"));                                           // the cues: out 4
    APP_CHECK (text.contains ("PLAYOFFS -0.067 0") && text.contains ("MIDIOUT 357") && text.contains ("MIDIOUT 288"));
    APP_CHECK (text.contains ("<VST \"VST3: Hedron (Hedron)\" Hedron.vst3 0 \"\" 1217765949{ABCDEF019182FAEB4864726E4864726E} \"\""));
    APP_CHECK (text.contains ("PATTERNSTR ABBB") && text.contains ("PATTERNSTR ABB\n"));                   // accent on: per bar
    APP_CHECK (rep.stopMarkers == 2 && rep.regions == 3 && rep.markers == 3 && rep.hasShow);
    APP_CHECK (rep.cueItems > 0 && rep.beepItems == 4 && rep.padItems == 1 && rep.missingVoices.empty() && rep.missingFiles.empty());
    APP_CHECK (rep.cueFolder.getChildFile ("beep.wav").existsAsFile() && rep.cueFolder.getChildFile ("one.wav").existsAsFile());
    APP_CHECK (hasLine (rep.todo, "Helix Rene") && hasLine (rep.todo, "channel 2"));
    APP_CHECK (hasLine (rep.notes, "Original song"));

    ShowSet back;
    RppImportReport imp;
    APP_CHECK (importRpp (project, back, imp, error));
    APP_CHECK (back.file == s.file);

    // the tempo map: the same bars and beats, the same tempo everywhere
    sameGrid (s.tempo, back.tempo, 0.0, 110.0, failures, { { 70.0, s.tempo.qnToTime (s.tempo.timeToQN (70.0) + 2.0) } });
    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_EXPORT_DEBUG", {}).isNotEmpty())
    {
        std::printf ("%s\n", text.upToFirstOccurrenceOf ("<TRACK", false, false).toRawUTF8());
        for (const auto& p : s.tempo.points()) std::printf ("  app %.6f %.3f %d/%d %s phase %.3f\n", p.time, p.bpm, p.num, p.den, p.linear ? "ramp" : "", p.barPhase);
        for (const auto& g : s.tempo.grid (30.0, 45.0)) if (g.beat == 0) std::printf ("  bar %d at %.6f qn %.4f\n", g.bar, g.time, g.qn);
    }

    // songs and markers
    APP_CHECK (imp.regions == 3 && imp.markers == 3 && imp.stopMarkers == 2);
    APP_CHECK (back.markers.size() == s.markers.size());
    if (back.markers.size() == s.markers.size())
        for (size_t i = 0; i < s.markers.size(); ++i)
        {
            const auto& a = s.markers[i];
            const auto& b = back.markers[i];
            APP_CHECK (a.region == b.region && a.number == b.number && a.name == b.name && a.colour == b.colour && near (a.time, b.time) && near (a.end, b.end));
        }
    // wait for PLAY: Alpha waits (a stop marker before Bravo), Bravo goes on (none before Charlie)
    APP_CHECK (back.findOptions (1) == nullptr || ! back.findOptions (1)->goOn);
    APP_CHECK (back.findOptions (2) != nullptr && back.findOptions (2)->goOn);
    APP_CHECK (imp.goOnSongs == 1);

    // tracks: volume, pan, mute, the clips, the role (from the name) and the outputs (the place's for its role)
    for (const auto& t : s.tracks)
    {
        const auto* b = trackNamed (back, t.name);
        APP_CHECK (b != nullptr);
        if (b == nullptr) { std::printf ("  track %s didn't come back\n", t.name.toRawUTF8()); continue; }
        APP_CHECK (b->kind == t.kind && near (b->volume, t.volume) && near (b->pan, t.pan) && b->muted == t.muted);
        if (t.kind == SetTrack::Kind::Audio)
        {
            sameClips (s, t, back, *b, failures);
            if (t.ownOutputs) APP_CHECK (sameOutputs (b->outputs, t.outputs) && b->toMaster == t.toMaster);
            else
            {
                APP_CHECK (b->role == t.role);
                APP_CHECK (sameOutputs (b->outputs, place.outputs[(size_t) t.role]) && ! b->toMaster);
            }
        }
        else
        {
            sameMidi (t, s.tempo, *b, back.tempo, failures);
            APP_CHECK (near (b->playOffset, t.playOffset));
            APP_CHECK (b->reaperMidiOut == t.reaperMidiOut && (t.reaperMidiOut < 0 || b->midiChannel == t.midiChannel));
        }
    }
    APP_CHECK (back.show == s.show && imp.hasShow);
    APP_CHECK (back.hedronTrack() >= 0);

    // Hedron's metronome: click sources on its own track (Hedron's metronome plays them again), on the click's output
    if (const auto* m = trackNamed (back, "Metronome (Hedron)"))
        APP_CHECK (m->role == Role::Click && m->clips.empty() && sameOutputs (m->outputs, place.outputs[(size_t) Role::Click]));
    else APP_CHECK (false);

    // the cues: where the player plays them (a counted number its attack earlier), on the cues' output
    if (const auto* c = trackNamed (back, "Cues"))
    {
        APP_CHECK (c->role == Role::Cues && near (c->volume, 0.6) && sameOutputs (c->outputs, place.outputs[(size_t) Role::Cues]));
        auto planned = planCues (s, {});
        std::stable_sort (planned.begin(), planned.end(), [] (const PlannedCue& a, const PlannedCue& b) { return a.time < b.time; });
        APP_CHECK (c->clips.size() == planned.size());
        const double attack = soundAttack (voice.getChildFile ("one.wav"));
        APP_CHECK (attack > 0.03 && attack < 0.06);
        if (c->clips.size() == planned.size())
            for (size_t i = 0; i < planned.size(); ++i)
            {
                const auto& p = planned[i];
                const double want = std::max (0.0, p.time - (p.onBeat ? soundAttack (p.file) : 0.0));
                APP_CHECK (near (c->clips[i].position, want, 1.0e-6));
                APP_CHECK (back.resolve (c->clips[i].file).getFileName() == (p.beep ? juce::String ("beep.wav") : p.file.getFileName()));
                APP_CHECK (back.resolve (c->clips[i].file).isAChildOf (dir));   // copied next to the project
            }
    }
    else APP_CHECK (false);
    if (const auto* p = trackNamed (back, "Sample pads (Hedron, muted)")) APP_CHECK (p->muted && p->clips.size() == 1);
    else APP_CHECK (false);

    // what the importer says about it: nothing unexpected (Hedron's metronome is REAPER's click, said so)
    for (const auto& line : imp.skipped)
    {
        const bool expected = line.contains ("REAPER's own click isn't an audio file") || line.contains ("item(s) the app can't play (click source")
                              || line == "Track 'Helix Rene': MIDI items but no MIDI output in REAPER";   // (none picked in Hedron's REAPER)
        APP_CHECK (expected);
        if (! expected) std::printf ("  unexpected in the import report: %s\n", line.toRawUTF8());
    }
    APP_CHECK (imp.missingFiles.empty());

    // a set without stop markers anywhere: every song waits (as before)
    {
        auto all = s;
        all.optionsFor (2).goOn = false;
        RppExportReport r2;
        const auto p2 = dir.getChildFile ("All wait.RPP");
        APP_CHECK (exportRpp (all, p2, opt, r2, error));
        ShowSet b2;
        RppImportReport i2;
        APP_CHECK (importRpp (p2, b2, i2, error));
        APP_CHECK (i2.goOnSongs == 0 && i2.stopMarkers == 3);
        for (const auto& o : b2.songOptions) APP_CHECK (! o.goOn);
    }

    // the same encoding of the light show as the importer reads, for an empty show too
    APP_CHECK (hedronVst3StateLines ("{}").size() == 3);
    dir.deleteRecursively();
    elsewhere.deleteRecursively();
}

/** Stop markers in a project: none = every song waits (the band's sets); "!1016" between two songs = that one waits,
    the others go on; the band's "!40328" (play/stop) makes its song wait but doesn't switch the rest to go on. */
void stopMarkerImport (int& failures)
{
    auto project = [] (const juce::String& extra)
    {
        return juce::String ("<REAPER_PROJECT 0.1 \"7.72/macOS-arm64\" 1\n  TEMPO 120 4 4 0\n"
                             "  MARKER 1 0 One 1 0 1 B {9A81603B-17A4-405B-B08A-B994FF9C5870} 0\n  MARKER 1 10 \"\" 1\n"
                             "  MARKER 2 12 Two 1 0 1 B {9A81603B-17A4-405B-B08A-B994FF9C5871} 0\n  MARKER 2 20 \"\" 1\n"
                             "  MARKER 3 22 Three 1 0 1 B {9A81603B-17A4-405B-B08A-B994FF9C5872} 0\n  MARKER 3 30 \"\" 1\n"
                             "  MARKER 5 3 Verse 0 0 1 B {9A81603B-17A4-405B-B08A-B994FF9C5873} 0\n")
             + extra + ">\n";
    };
    auto load = [&] (const juce::String& text, ShowSet& set, RppImportReport& r)
    {
        auto f = juce::File::createTempFile (".RPP");
        f.replaceWithText (text);
        juce::String error;
        const bool ok = importRpp (f, set, r, error);
        f.deleteFile();
        return ok;
    };
    {
        ShowSet set; RppImportReport r;
        APP_CHECK (load (project ({}), set, r));
        APP_CHECK (r.stopMarkers == 0 && r.goOnSongs == 0 && set.songOptions.empty() && r.markers == 1);
    }
    {
        ShowSet set; RppImportReport r;
        APP_CHECK (load (project ("  MARKER 6 11 !1016 0 0 1 B {9A81603B-17A4-405B-B08A-B994FF9C5874} 0\n"), set, r));
        APP_CHECK (r.stopMarkers == 1 && r.goOnSongs == 1 && r.markers == 1 && set.markers.size() == 4);
        APP_CHECK ((set.findOptions (1) == nullptr || ! set.findOptions (1)->goOn) && set.findOptions (2) != nullptr && set.findOptions (2)->goOn);
    }
    {
        ShowSet set; RppImportReport r;
        APP_CHECK (load (project ("  MARKER 6 11 !40328 0 0 1 B {9A81603B-17A4-405B-B08A-B994FF9C5874} 0\n  MARKER 7 25 !40157 0 0 1\n"), set, r));
        APP_CHECK (r.stopMarkers == 1 && r.goOnSongs == 0 && r.markers == 1 && set.songOptions.empty());
        bool said = false;
        for (const auto& l : r.skipped) said = said || l.contains ("1 action marker(s) left out");
        APP_CHECK (said);
    }
}

/** A time signature marker that allows a partial measure before it (flags 4) starts a bar right on it, mid-bar. */
void partialMeasureImport (int& failures)
{
    const juce::String text = "<REAPER_PROJECT 0.1 \"7.72/macOS-arm64\" 1\n  TEMPO 120 4 4 0\n  <TEMPOENVEX\n"
                              "    PT 0 120 1 262148 0 1\n    PT 3 120 1 262148 0 5\n    PT 9 120 1 262147 0 1\n  >\n>\n";
    auto f = juce::File::createTempFile (".RPP");
    f.replaceWithText (text);
    ShowSet set;
    RppImportReport r;
    juce::String error;
    APP_CHECK (importRpp (f, set, r, error));
    f.deleteFile();
    juce::String bars;
    for (const auto& g : set.tempo.grid (0.0, 11.9)) if (g.beat == 0) bars << juce::String (g.time, 2) << " ";
    // 0 2 (a bar cut short at 3) 3 5 7, then 3/4 from the next bar line (9): 9 10.5
    APP_CHECK (bars.trim() == "0.00 2.00 3.00 5.00 7.00 9.00 10.50");
    if (bars.trim() != "0.00 2.00 3.00 5.00 7.00 9.00 10.50") std::printf ("  partial measure bars: %s\n", bars.toRawUTF8());
}

/** Lines of the Hedron plugin's <VST block in a project's text (without the indentation), and its <VST line. */
juce::StringArray vstBlock (const juce::String& text, juce::String& header)
{
    juce::StringArray lines, out;
    lines.addLines (text);
    for (int i = 0; i < lines.size(); ++i)
    {
        const auto l = lines[i].trim();
        if (! l.startsWith ("<VST \"VST3: Hedron")) continue;
        header = l.substring (1);
        for (int k = i + 1; k < lines.size() && lines[k].trim() != ">"; ++k) out.add (lines[k].trim());
        break;
    }
    return out;
}

/** HEDRON_RPP_FILES with the band's Post Void project: the plugin state re-encoded is byte for byte REAPER's, and the
    project made from its import imports the same again. */
void realProjectRoundTrip (int& failures)
{
    const auto list = juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_FILES", {});
    for (const auto& path : juce::StringArray::fromTokens (list, ";", {}))
    {
        const juce::File project (path.trim());
        if (! project.getFileName().startsWithIgnoreCase ("Post Void") || ! project.existsAsFile()) continue;
        ShowSet set;
        RppImportReport r;
        juce::String error;
        APP_CHECK (importRpp (project, set, r, error));
        if (! r.hasShow) { APP_CHECK (false); continue; }

        // the VST3 state: REAPER's own lines (header, component and controller state, program) re-made from the show
        juce::String header;
        const auto real = vstBlock (project.loadFileAsString(), header);
        const auto mine = hedronVst3StateLines (set.show);
        APP_CHECK (header == hedronVst3Header());
        APP_CHECK (real.size() == mine.size() && real.size() > 3);
        int differ = 0;
        for (int i = 0; i < std::min (real.size(), mine.size()); ++i)
            if (real[i] != mine[i]) { if (differ++ < 3) std::printf ("  VST3 state line %d differs:\n    %s\n    %s\n", i, real[i].toRawUTF8(), mine[i].toRawUTF8()); }
        APP_CHECK (differ == 0);
        std::printf ("\nRPP export: Hedron's VST3 state of %s re-encoded: %d lines, %d differ from REAPER's\n", project.getFileName().toRawUTF8(), real.size(), differ);

        // Post Void -> REAPER project -> Hedron: the same songs, tracks, clips and MIDI
        const auto dir = tempFolder ("rpp-export-pv");
        RppExportOptions opt;
        opt.place = exampleLayouts()[2];   // the laptop: every role on 1/2
        opt.writeCueFiles = true;
        const auto out = dir.getChildFile ("Post Void again.RPP");
        RppExportReport rep;
        APP_CHECK (exportRpp (set, out, opt, rep, error));
        juce::String why;
        APP_CHECK (wellFormed (out.loadFileAsString(), why));
        ShowSet back;
        RppImportReport imp;
        APP_CHECK (importRpp (out, back, imp, error));
        sameGrid (set.tempo, back.tempo, 0.0, set.length() + 10.0, failures);
        APP_CHECK (back.show == set.show);
        const auto songs = sl::app::songsOf (set), songs2 = sl::app::songsOf (back);
        APP_CHECK (songs.size() == songs2.size());
        for (size_t i = 0; i < std::min (songs.size(), songs2.size()); ++i)
            APP_CHECK (songs[i].name == songs2[i].name && near (songs[i].start, songs2[i].start) && near (songs[i].end, songs2[i].end));
        APP_CHECK (back.markers.size() == set.markers.size());
        // every song still waits for PLAY (stop markers before each next song)
        for (const auto& o : back.songOptions) APP_CHECK (! o.goOn);
        int clips = 0, items = 0, notes = 0;
        for (const auto& t : set.tracks)
        {
            const auto* b = trackNamed (back, t.name);
            APP_CHECK (b != nullptr);
            if (b == nullptr) continue;
            APP_CHECK (b->kind == t.kind && b->muted == t.muted && near (b->volume, t.volume));
            if (t.kind == SetTrack::Kind::Audio) { sameClips (set, t, back, *b, failures); APP_CHECK (b->role == t.role); }
            else sameMidi (t, set.tempo, *b, back.tempo, failures);
            APP_CHECK (near (b->playOffset, t.playOffset) && b->reaperMidiOut == t.reaperMidiOut);
            clips += (int) t.clips.size();
            items += (int) t.midiItems.size();
            for (const auto& it : t.midiItems) notes += (int) it.notes.size();
        }
        std::printf ("RPP export: Post Void -> %s -> Hedron: %d songs, %d tracks, %d clips, %d MIDI items (%d notes), %d stop markers; "
                     "%d new tracks (metronome, cues), skipped %d\n", out.getFileName().toRawUTF8(), (int) songs2.size(), (int) back.tracks.size(),
                     clips, items, notes, rep.stopMarkers, (int) (back.tracks.size() - set.tracks.size()), (int) imp.skipped.size());
        for (const auto& l : imp.skipped) std::printf ("  skipped: %s\n", l.toRawUTF8());
        const auto keep = juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_EXPORT_KEEP", {});
        if (keep.isNotEmpty())
        {
            const juce::File k (keep);
            k.createDirectory();
            // as the app writes it: the Guide track has the cues, so Hedron's own are off (AppSession::importReaperFile)
            auto asApp = set;
            asApp.cues.on = false;
            for (int pl : { 2, 0 })
            {
                RppExportOptions ko;
                ko.place = exampleLayouts()[(size_t) pl];
                RppExportReport kr;
                exportRpp (asApp, k.getChildFile ("Post Void from Hedron (" + juce::String (pl == 2 ? "Laptop" : "Rehearsal X32") + ").RPP"), ko, kr, error);
            }
        }
        dir.deleteRecursively();
    }
}

} // namespace

void runRppExportTests (int& failures)
{
    roundTrip (failures);
    stopMarkerImport (failures);
    partialMeasureImport (failures);
    realProjectRoundTrip (failures);
}
