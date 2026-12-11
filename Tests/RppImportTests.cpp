#include "AppTests.h"
#include "../Source/RppImport.h"
#include "../Source/AppLogic.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <cstdlib>

using namespace sl;

namespace
{

bool near (double a, double b, double tol = 1.0e-4) { return std::abs (a - b) < tol; }

/** A Hedron plugin state as REAPER writes it: a 60-byte header line, the component state, the program's line. */
juce::String hedronState (const juce::String& json)
{
    juce::MemoryOutputStream comp;
    const auto utf8 = json.toRawUTF8();
    const int jsonBytes = (int) std::strlen (utf8);
    const int size = 8 + jsonBytes + 1 + 24;
    comp.writeInt (size - 16);
    comp.writeInt (1);
    comp.write (utf8, (size_t) jsonBytes);
    comp.writeByte (0);
    for (int i = 0; i < 24; ++i) comp.writeByte ((char) i);
    juce::MemoryBlock head (60, true);
    const juce::uint32 n = (juce::uint32) comp.getDataSize();
    head.copyFrom (&n, 48, 4);

    juce::String out;
    out << "        " << juce::Base64::toBase64 (head.getData(), head.getSize()) << "\n";
    const auto b64 = juce::Base64::toBase64 (comp.getData(), comp.getDataSize());
    for (int i = 0; i < b64.length(); i += 128) out << "        " << b64.substring (i, i + 128) << "\n";
    out << "        AAAQAAAA\n";
    return out;
}

const char* const kProjectTop = R"RPP(<REAPER_PROJECT 0.1 "7.72/win64" 1796497496 0
  <NOTES 0 2
    |a note with > and < in it
  >
  TEMPO 120 4 4 0
  <TEMPOENVEX
    EGUID {53F3DB8E-A3C8-41FB-B8BC-99960BCB6AA1}
    ACT 0 -1
    PT 0.000000000000 120.0000000000 1 262148 0 1 0 "" 0 170 0 BBBB
    PT 8.000000000000 60.0000000000 1 262147 0 5 0 "" 0 170 0 BBBB
    PT 20.000000000000 60.0000000000 0
    PT 24.000000000000 120.0000000000 1
  >
  MARKER 1 0 "Song One" 1 0 1 R {9A81603B-17A4-405B-B08A-B994FF9C587F} 0
  MARKER 1 8 "" 1
  MARKER 2 8.5 Two 1 16711680 1 R {9A81603B-17A4-405B-B08A-B994FF9C587A} 0 1
  MARKER 2 20 "" 1
  MARKER 1 2 Verse 0 0 1 R {9A81603B-17A4-405B-B08A-B994FF9C587B} 0
  MARKER 7 4 "big chorus, all" 0 33023 1 R {9A81603B-17A4-405B-B08A-B994FF9C587C} 0 2
  MARKER 8 5 'say "hi"' 0 0 1
  MASTER_VOLUME 0.5 0 -1 -1 1
  MASTERHWOUT 2 0 1 0 0 0 0 -1
  <TRACK {50B20C16-FFD0-4271-A074-91EA3E8839C9}
    NAME Backing
    VOLPAN 0.8 -0.25 -1 -1 1
    MUTESOLO 0 0 0
    ISBUS 0 0
    MIDIOUT -1
    MAINSEND 1 0
    HWOUT 4 0 1 0 0 0 0 -1:U -1
    <FXCHAIN
      SHOW 0
      BYPASS 0 0 0
      <VST "VST: ReaLimit (Cockos)" realimit.dll 0 "" 1919708532<565354726C6D747265616C696D697400> ""
        bW1scu5e7f4CAAAAAQAAAAAAAAACAAAAAAAAAAIAAAABAAAAAAAAAAIAAAAAAAAAGAAAAAAAAAAAABAA
        AAAQAAAA
      >
      WAK 0 0
    >
    <ITEM
      POSITION 1.5
      SNAPOFFS 0
      LENGTH 10
      LOOP 1
      ALLTAKES 0
      FADEIN 1 0.01 0 1 0 0 0
      FADEOUT 1 0.5 0 1 0 0 0
      MUTE 0 0
      SEL 0
      NAME "one.wav"
      VOLPAN 0.5 0 0.5 -1
      SOFFS 0.25
      PLAYRATE 1 1 0 -1 0 0.0025
      CHANMODE 0
      <SOURCE WAVE
        FILE "Media\one.wav"
      >
      TAKE SEL
      NAME "second take"
      TAKEVOLPAN 0 2 -1
      SOFFS 1
      PLAYRATE 1.5 0 0 -1 0 0.0025
      <SOURCE MP3
        FILE "Media\two.mp3" 1
      >
    >
    <ITEM
      POSITION 20
      LENGTH 3
      LOOP 0
      FADEIN 1 0 0 1 0 0 0
      FADEOUT 1 0 0.25 1 0 0 0
      MUTE 1 0
      NAME gone
      VOLPAN 1 0 1 -1
      SOFFS 0
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE FLAC
        FILE "Media\sub folder\gone.flac"
      >
    >
    <ITEM
      POSITION 30
      LENGTH 1
      VOLPAN 1
      TAKE NULL
      TAKE
      NAME "not this"
      <SOURCE WAVE
        FILE "Media\one.wav"
      >
    >
  >
  <TRACK {7A1A3765-2A59-48CE-ABE0-15F4E7678141}
    NAME "Click (in-ears)"
    VOLPAN 1 0 -1 -1 1
    MUTESOLO 0 0 0
    ISBUS 0 0
    MIDIOUT -1
    MAINSEND 0 0
    HWOUT 1026 0 0.5 0 0 0 0 -1:U -1
    HWOUT 1027 0 1 0 1 0 0 -1:U -1
    <ITEM
      POSITION 0
      LENGTH 1
      LOOP 1
      NAME part
      VOLPAN 1 0 1 -1
      SOFFS 0.5
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE SECTION
        LENGTH 2
        MODE 0
        STARTPOS 3
        OVERLAP 0.01
        <SOURCE MP3
          FILE "Media\two.mp3"
        >
      >
    >
    <ITEM
      POSITION 2
      LENGTH 1
      NAME click
      <SOURCE CLICK
        BPM 120
      >
    >
  >
  <TRACK
    NAME "Guide"
    MUTESOLO 0 0 0
    ISBUS 0 0
    MIDIOUT -1
  >
  <TRACK
    NAME "Old lights"
    VOLPAN 0.5 0 -1 -1 1
    MUTESOLO 1 0 0
    ISBUS 1 1
    MIDIOUT -1
    MAINSEND 1 0
  >
  <TRACK
    NAME "Par FX"
    VOLPAN 0.5 0 -1 -1 1
    MUTESOLO 0 0 0
    ISBUS 2 -1
    MIDIOUT 304
    MAINSEND 1 0
    AUXRECV 0 0 1 0 0 0 0 0 0 -1:U 0 -1 ''
  >
  <TRACK
    NAME "Midi In Helix Jan"
    VOLPAN 1 0 -1 -1 1
    MUTESOLO 0 0 0
    PLAYOFFS -0.067 0
    ISBUS 0 0
    MIDIOUT 357
    MAINSEND 1 0
    <ITEM
      POSITION 2
      LENGTH 4
      LOOP 0
      MUTE 0 0
      NAME Crunch
      VOLPAN 1 0 1 -1
      SOFFS 0 0
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE MIDI
        HASDATA 1 960 QN
        CCINTERP 32
        POOLEDEVTS {700A4E72-D91D-4C22-8178-2AC720304C23}
        E 0 b0 45 02
        E 480 c0 05 00
        E 480 90 3c 64
        e 960 80 3c 00
        Em 0 90 3e 40
        <X 480 0 0 0 0 3 "Hedron cues"
          /wNIZWRyb24gY3Vlcw==
        >
        E 480 80 3e 00
        E 0 e0 00 40
        E 0 b0 07 7f 0.25
        E 960 b0 7b 00
        CCINTERP 32
        IGNTEMPO 0 120 4 4
        EVTFILTER 0 -1 -1 -1 -1 0 0 0 0 -1 -1 -1 -1 0 -1 0 -1 -1
      >
    >
    <ITEM
      POSITION 12
      LENGTH 4
      LOOP 0
      NAME "from a file"
      SOFFS 0 0
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE MIDI
        FILE "Media\part.mid"
      >
    >
    <ITEM
      POSITION 16
      LENGTH 1
      MUTE 1 0
      NAME "muted"
      <SOURCE MIDI
        HASDATA 1 960 QN
        E 0 90 3c 64
        E 960 b0 7b 00
      >
    >
  >
  <TRACK
    NAME "Pools"
    MUTESOLO 0 0 0
    ISBUS 0 0
    MIDIOUT 288
    MAINSEND 1 0
    <ITEM
      POSITION 4
      LENGTH 2
      LOOP 0
      NAME "pool B"
      SOFFS 0.5 1
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE MIDIPOOL
        POOLEDEVTS {AAAAAAAA-D91D-4C22-8178-2AC720304C23}
        IGNTEMPO 0 120 4 4
      >
    >
    <ITEM
      POSITION 0
      LENGTH 2
      LOOP 0
      NAME "pool A"
      SOFFS 0 0
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE MIDI
        HASDATA 1 960 QN
        POOLEDEVTS {AAAAAAAA-D91D-4C22-8178-2AC720304C23}
        E 0 90 28 64
        E 480 80 28 00
        E 1440 90 29 64
        E 480 80 29 00
        E 1440 b0 7b 00
        IGNTEMPO 0 120 4 4
      >
    >
    <ITEM
      POSITION 0.25
      LENGTH 4
      LOOP 0
      NAME "own tempo"
      SOFFS 0 0
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE MIDI
        HASDATA 1 480 QN
        E 480 90 2a 64
        E 240 80 2a 00
        E 480 b0 7b 00
        IGNTEMPO 1 60 4 4
      >
    >
  >
  <TRACK {1F417A68-27B2-4174-AAE5-078F95396F62}
    NAME Hedron
    VOLPAN 1 0 -1 -1 1
    MUTESOLO 0 0 0
    ISBUS 0 0
    MIDIOUT 288
    MAINSEND 1 0
    <FXCHAIN
      BYPASS 0 0 0
      <VST "VST3: Hedron (Hedron)" Hedron.vst3 0 "" 1217765949{ABCDEF019182FAEB4864726E4864726E} ""
)RPP";

const char* const kProjectEnd = R"RPP(      >
      FLOATPOS 0 0 0 0
    >
    <ITEM
      POSITION 6
      LENGTH 6
      LOOP 1
      MUTE 0 0
      NAME "Hedron parts - Two"
      VOLPAN 1 0 1 -1
      SOFFS 0 0
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE MIDI
        HASDATA 1 960 QN
        E 0 90 24 64
        E 480 80 24 00
        E 1440 90 26 03
        E 1920 80 26 00
        E 0 b0 7b 00
        IGNTEMPO 0 120 4 4
      >
    >
  >
>
)RPP";

const SetTrack* trackNamed (const ShowSet& set, const char* name)
{
    for (const auto& t : set.tracks)
        if (t.name == name) return &t;
    return nullptr;
}

bool skippedHas (const RppImportReport& r, const char* text)
{
    for (const auto& s : r.skipped)
        if (s.contains (text)) return true;
    return false;
}

void syntheticProject (int& failures, bool windowsLines)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("hedron-rpp-test-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    dir.getChildFile ("Media").createDirectory();
    dir.getChildFile ("Media/two.mp3").replaceWithText ("x");
    {
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 90), 480.0);
        seq.addEvent (juce::MidiMessage::noteOff (1, 50), 960.0);
        seq.addEvent (juce::MidiMessage::programChange (1, 7), 960.0);
        juce::MidiFile mf;
        mf.setTicksPerQuarterNote (480);
        mf.addTrack (seq);
        juce::FileOutputStream os (dir.getChildFile ("Media/part.mid"));
        mf.writeTo (os);
    }
    const auto showJson = juce::String::fromUTF8 (R"({"songs":[{"name":"Two"}],"master":255,"note":"\u00e4 \u00f6 ok"})");
    juce::String text = juce::String::fromUTF8 (kProjectTop) + hedronState (showJson) + juce::String::fromUTF8 (kProjectEnd);
    if (windowsLines) text = text.replace ("\n", "\r\n");
    const auto project = dir.getChildFile ("My Set.RPP");
    project.replaceWithText (text, false, false, nullptr);

    ShowSet set;
    RppImportReport report;
    juce::String error;
    APP_CHECK (importRpp (project, set, report, error));
    APP_CHECK (error.isEmpty());
    APP_CHECK (set.file == dir.getChildFile ("My Set.hedronset"));

    // tempo
    APP_CHECK (report.tempoPoints == 4);
    APP_CHECK (set.tempo.points().size() == 4);
    if (set.tempo.points().size() == 4)
    {
        const auto& p = set.tempo.points();
        APP_CHECK (p[0].num == 4 && p[0].den == 4 && ! p[0].linear);
        APP_CHECK (near (p[1].time, 8.0) && near (p[1].bpm, 60.0) && p[1].num == 3 && p[1].den == 4);
        APP_CHECK (p[2].linear && p[2].num == 0);
        APP_CHECK (! p[3].linear);
        APP_CHECK (near (set.tempo.bpmAt (22.0), 90.0));
        APP_CHECK (near (set.tempo.timeToQN (10.0), 18.0));
    }

    // markers and regions
    APP_CHECK (report.regions == 2 && report.markers == 3);
    APP_CHECK (set.markers.size() == 5);
    if (set.markers.size() == 5)
    {
        const auto& m = set.markers;
        APP_CHECK (m[0].region && m[0].number == 1 && m[0].name == "Song One" && near (m[0].time, 0.0) && near (m[0].end, 8.0));
        APP_CHECK (! m[1].region && m[1].number == 1 && m[1].name == "Verse" && near (m[1].time, 2.0));
        APP_CHECK (m[2].name == "big chorus, all" && m[2].colour == 33023 && m[2].number == 7);
        APP_CHECK (m[3].name == "say \"hi\"" && ! m[3].region);
        APP_CHECK (m[4].region && m[4].name == "Two" && m[4].colour == 16711680 && near (m[4].time, 8.5) && near (m[4].end, 20.0));
    }

    // master
    APP_CHECK (near (set.masterVolume, 0.5));
    APP_CHECK (set.masterOutputs.size() == 1 && set.masterOutputs[0].channel == 2 && ! set.masterOutputs[0].mono);

    // tracks
    APP_CHECK (report.tracks == 8 && set.tracks.size() == 8);
    if (const auto* t = trackNamed (set, "Backing"))
    {
        APP_CHECK (t->kind == SetTrack::Kind::Audio && t->role == Role::Song && ! t->ownOutputs);
        APP_CHECK (near (t->volume, 0.8) && near (t->pan, -0.25) && ! t->muted && t->toMaster);
        APP_CHECK (t->outputs.size() == 1 && t->outputs[0].channel == 4 && ! t->outputs[0].mono && near (t->outputs[0].gain, 1.0));
        APP_CHECK (t->clips.size() == 2);   // the item whose first take is empty and has no selected one is left out
        if (t->clips.size() == 2)
        {
            const auto& c = t->clips[0];    // the selected (second) take
            APP_CHECK (c.file == "Media/two.mp3" && c.name == "second take");
            APP_CHECK (near (c.position, 1.5) && near (c.length, 10.0) && near (c.offset, 1.0) && near (c.rate, 1.5) && ! c.keepPitch);
            APP_CHECK (near (c.gain, 1.0));   // item 0.5 * take 2
            APP_CHECK (near (c.fadeIn, 0.01) && near (c.fadeOut, 0.5) && c.loop && ! c.muted);
            const auto& g = t->clips[1];
            APP_CHECK (g.file == "Media/sub folder/gone.flac" && g.muted && ! g.loop && near (g.fadeOut, 0.25) && g.name == "gone");
        }
    }
    else APP_CHECK (false);
    APP_CHECK (skippedHas (report, "Track 'Backing': FX 'VST: ReaLimit (Cockos)'"));
    APP_CHECK (report.missingFiles.size() == 1 && report.missingFiles[0] == "Media/sub folder/gone.flac");

    if (const auto* t = trackNamed (set, "Click (in-ears)"))
    {
        APP_CHECK (t->kind == SetTrack::Kind::Audio && t->role == Role::Click && ! t->toMaster);
        APP_CHECK (t->outputs.size() == 1 && t->outputs[0].channel == 2 && t->outputs[0].mono && near (t->outputs[0].gain, 0.5));
        APP_CHECK (t->clips.size() == 1);
        if (t->clips.size() == 1)   // a section: starts 3 s into the file, plus the take's offset; can't loop
            APP_CHECK (near (t->clips[0].offset, 3.5) && near (t->clips[0].length, 1.0) && ! t->clips[0].loop);
    }
    else APP_CHECK (false);
    APP_CHECK (skippedHas (report, "Track 'Click (in-ears)': 1 item(s) the app can't play"));
    APP_CHECK (skippedHas (report, "a muted hardware output"));

    if (const auto* t = trackNamed (set, "Guide")) APP_CHECK (t->role == Role::Cues && t->toMaster && near (t->volume, 1.0));
    else APP_CHECK (false);

    // a muted folder mutes what's in it; the track after the folder is its own again
    if (const auto* t = trackNamed (set, "Old lights")) APP_CHECK (t->muted);
    if (const auto* t = trackNamed (set, "Par FX"))
    {
        APP_CHECK (t->muted && near (t->volume, 0.25));
        APP_CHECK (t->kind == SetTrack::Kind::Midi && t->reaperMidiOut == 9 && t->midiChannel == 16);
    }
    else APP_CHECK (false);
    APP_CHECK (skippedHas (report, "Track 'Par FX': receives from track 1 'Backing'"));

    if (const auto* t = trackNamed (set, "Midi In Helix Jan"))
    {
        APP_CHECK (t->kind == SetTrack::Kind::Midi && ! t->muted && t->reaperMidiOut == 11 && t->midiChannel == 5);
        APP_CHECK (t->midiItems.size() == 2);
        if (t->midiItems.size() == 2)
        {
            const auto& it = t->midiItems[0];
            APP_CHECK (it.name == "Crunch" && near (it.start, 2.0) && near (it.end, 6.0));
            APP_CHECK (it.notes.size() == 2 && it.ccs.size() == 3);
            if (it.notes.size() == 2 && it.ccs.size() == 3)
            {
                APP_CHECK (it.notes[0].pitch == 60 && near (it.notes[0].start, 2.5) && near (it.notes[0].end, 3.0)
                           && it.notes[0].velocity == 100 && ! it.notes[0].muted);
                // the sysex block's 480 ticks count: the muted note ends at tick 2880
                APP_CHECK (it.notes[1].pitch == 62 && it.notes[1].muted && near (it.notes[1].start, 3.0) && near (it.notes[1].end, 3.5));
                APP_CHECK (it.ccs[0].status == 0xB0 && it.ccs[0].number == 69 && it.ccs[0].value == 2 && near (it.ccs[0].time, 2.0));
                APP_CHECK (it.ccs[1].status == 0xC0 && it.ccs[1].number == 5 && near (it.ccs[1].time, 2.25));
                APP_CHECK (it.ccs[2].number == 7 && it.ccs[2].value == 127 && near (it.ccs[2].time, 3.5));   // the closing all-notes-off isn't one
            }
            const auto& f = t->midiItems[1];   // a .mid file, at 60 BPM from 12 s
            APP_CHECK (f.name == "from a file" && f.notes.size() == 1 && f.ccs.size() == 1);
            if (f.notes.size() == 1 && f.ccs.size() == 1)
            {
                APP_CHECK (f.notes[0].pitch == 50 && f.notes[0].velocity == 90 && near (f.notes[0].start, 13.0) && near (f.notes[0].end, 14.0));
                APP_CHECK (f.ccs[0].status == 0xC0 && f.ccs[0].number == 7 && near (f.ccs[0].time, 14.0));
            }
        }
    }
    else APP_CHECK (false);
    if (const auto* t = trackNamed (set, "Midi In Helix Jan")) APP_CHECK (near (t->playOffset, -0.067));   // REAPER's playback offset, kept
    APP_CHECK (skippedHas (report, "1 MIDI event(s) left out"));
    APP_CHECK (skippedHas (report, "1 sysex / text event(s) left out"));
    APP_CHECK (skippedHas (report, "1 muted MIDI item(s) left out"));

    if (const auto* t = trackNamed (set, "Pools"))
    {
        APP_CHECK (t->kind == SetTrack::Kind::Midi && t->reaperMidiOut == 9 && t->midiChannel == 0);
        APP_CHECK (t->midiItems.size() == 3);
        if (t->midiItems.size() == 3)
        {
            const auto& a = t->midiItems[0];
            APP_CHECK (a.name == "pool A" && a.notes.size() == 2);
            if (a.notes.size() == 2) APP_CHECK (a.notes[0].pitch == 40 && near (a.notes[0].start, 0.0) && near (a.notes[1].start, 1.0) && near (a.notes[1].end, 1.25));
            const auto& own = t->midiItems[1];   // its own 60 BPM, not the project's 120
            APP_CHECK (own.name == "own tempo" && own.notes.size() == 1);
            if (own.notes.size() == 1) APP_CHECK (own.notes[0].pitch == 42 && near (own.notes[0].start, 1.25) && near (own.notes[0].end, 1.75));
            const auto& b = t->midiItems[2];     // the pool's events, one quarter note in: the first note starts before the item
            APP_CHECK (b.name == "pool B" && b.notes.size() == 1);
            if (b.notes.size() == 1) APP_CHECK (b.notes[0].pitch == 41 && near (b.notes[0].start, 4.5) && near (b.notes[0].end, 4.75));
        }
    }
    else APP_CHECK (false);

    // the Hedron track: the show, and a looped item over a tempo change (4 quarter notes of source, 8 of item)
    APP_CHECK (report.hasShow && set.show == showJson);
    APP_CHECK (set.hedronTrack() == 7);
    if (const auto* t = trackNamed (set, "Hedron"))
    {
        APP_CHECK (t->kind == SetTrack::Kind::Hedron && t->midiItems.size() == 1);
        APP_CHECK (! skippedHas (report, "Track 'Hedron': FX"));
        if (t->midiItems.size() == 1)
        {
            const auto& it = t->midiItems[0];
            APP_CHECK (it.name == "Hedron parts - Two" && near (it.start, 6.0) && near (it.end, 12.0));
            APP_CHECK (it.notes.size() == 4 && it.ccs.empty());
            if (it.notes.size() == 4)
            {
                APP_CHECK (it.notes[0].pitch == 36 && near (it.notes[0].start, 6.0) && near (it.notes[0].end, 6.25));
                APP_CHECK (it.notes[1].pitch == 38 && near (it.notes[1].start, 7.0) && near (it.notes[1].end, 8.0) && it.notes[1].velocity == 3);
                APP_CHECK (it.notes[2].pitch == 36 && near (it.notes[2].start, 8.0) && near (it.notes[2].end, 8.5));
                APP_CHECK (it.notes[3].pitch == 38 && near (it.notes[3].start, 10.0) && near (it.notes[3].end, 12.0));
            }
        }
    }
    else APP_CHECK (false);

    APP_CHECK (report.audioClips == 3 && report.midiItems == 6);
    dir.deleteRecursively();
}

int countNotes (const TimelineItem& it, int pitch = -1)
{
    int n = 0;
    for (const auto& note : it.notes)
        if (pitch < 0 || note.pitch == pitch) ++n;
    return n;
}

bool hasNote (const TimelineItem& it, int pitch, double start, double tol = 0.002)
{
    for (const auto& note : it.notes)
        if (note.pitch == pitch && std::abs (note.start - start) < tol) return true;
    return false;
}


/** Samples of one of the generated 48 kHz mono 16-bit WAV files (empty when it isn't one). */
std::vector<float> readBeepWav (const juce::File& f)
{
    juce::MemoryBlock data;
    std::vector<float> out;
    if (! f.loadFileAsData (data) || data.getSize() < 44 || std::memcmp (data.getData(), "RIFF", 4) != 0) return out;
    const auto* d = static_cast<const unsigned char*> (data.getData());
    const int rate = d[24] | d[25] << 8 | d[26] << 16;
    if (rate != 48000 || d[22] != 1 || d[34] != 16) return out;
    for (size_t i = 44; i + 1 < data.getSize(); i += 2) out.push_back ((float) (short) (d[i] | d[i + 1] << 8) / 32768.0f);
    return out;
}

void clickSourceBeeps (int& failures)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("hedron-beep-test-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    dir.createDirectory();
    const auto gen = dir.getChildFile ("gen");
    const auto previous = juce::SystemStats::getEnvironmentVariable ("HEDRON_GENERATED_DIR", {});
    auto setGen = [] (const juce::String& v)
    {
#if JUCE_WINDOWS
        _putenv_s ("HEDRON_GENERATED_DIR", v.toRawUTF8());
#else
        setenv ("HEDRON_GENERATED_DIR", v.toRawUTF8(), 1);
#endif
    };
    setGen (gen.getFullPathName());
    auto item = [] (double pos, double len)
    {
        return juce::String ("    <ITEM\n      POSITION ") + juce::String (pos, 9) + "\n      LENGTH " + juce::String (len, 9)
             + "\n      MUTE 0 0\n      VOLPAN 1 0 1 -1\n      SOFFS 426.87\n      <SOURCE CLICK\n        AUTO 1 0\n        BPM 163\n        BPI 4 4\n"
               "        VOL 0.5 0.25\n        BEATLEN 4\n        FREQ 1760 880 1\n        PATTERNSTR ABBB\n      >\n    >\n";
    };
    // 120 BPM until 8 s, then 60 BPM: bars at 0 2 4 6 8 (tempo change) 12
    juce::String text = "<REAPER_PROJECT 0.1 \"7.72/win64\" 1\n  TEMPO 120 4 4 0\n  <TEMPOENVEX\n    PT 0.000000000000 120.0000000000 1\n"
                        "    PT 8.000000000000 60.0000000000 1\n  >\n"
                        "  <TRACK {7A1A3765-2A59-48CE-ABE0-15F4E7678141}\n    NAME Beep\n    MAINSEND 0 0\n    HWOUT 1027 0 1 0 0 0 0 -1:U -1\n"
                        + item (6.0, 6.0) + item (20.0, 0.2142857) + "  >\n"
                        "  <TRACK {7A1A3765-2A59-48CE-ABE0-15F4E7678142}\n    NAME Click\n    MAINSEND 0 0\n" + item (0.0, 4.0) + "  >\n>\n";
    const auto project = dir.getChildFile ("Beep Set.RPP");
    project.replaceWithText (text, false, false, nullptr);

    ShowSet set;
    RppImportReport report;
    juce::String error;
    APP_CHECK (importRpp (project, set, report, error));
    const auto* beep = trackNamed (set, "Beep");
    APP_CHECK (beep != nullptr && beep->kind == SetTrack::Kind::Audio);
    APP_CHECK (skippedHas (report, "Track 'Beep': 2 click-source items on 'Beep' made into beeps"));
    if (const auto* click = trackNamed (set, "Click")) APP_CHECK (click->clips.empty());
    else APP_CHECK (false);
    if (beep != nullptr && beep->clips.size() == 2)
    {
        const auto& c = beep->clips[0];
        APP_CHECK (near (c.position, 6.0) && near (c.length, 6.0) && near (c.offset, 0.0) && near (c.rate, 1.0));
        APP_CHECK (c.file == gen.getChildFile ("Beep Set").getChildFile ("beeps-Beep-1.wav").getFullPathName());
        const auto s = readBeepWav (juce::File (c.file));
        APP_CHECK ((int) s.size() == 6 * 48000);
        // onsets: first sample over a small threshold after 10 ms of silence
        std::vector<double> onsets;
        std::vector<int> crossings;
        int quiet = 1 << 20;
        for (size_t i = 0; i < s.size(); ++i)
        {
            if (std::abs (s[i]) > 0.002f)
            {
                if (quiet > 480)
                {
                    onsets.push_back ((double) i / 48000.0);
                    int z = 0;
                    for (size_t k = i + 1; k < i + 1920 && k < s.size(); ++k) z += (s[k - 1] < 0.0f) != (s[k] < 0.0f);
                    crossings.push_back (z);
                }
                quiet = 0;
            }
            else ++quiet;
        }
        const double expected[] = { 0.0, 0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0 };   // 6 7 7.5 ... in item time: 6 6.5 7 7.5 8 9 10 11
        APP_CHECK (onsets.size() == 8);
        if (onsets.size() == 8)
            for (size_t i = 0; i < 8; ++i)
            {
                APP_CHECK (std::abs (onsets[i] - expected[i]) < 0.001);
                const bool accent = i == 0 || i == 4;   // bar starts (the second bar starts at 8 s, tempo change)
                APP_CHECK (accent ? crossings[i] > 120 : (crossings[i] > 55 && crossings[i] < 85));
            }
        // the same file again is reused, not rewritten
        const auto t0 = juce::File (c.file).getLastModificationTime();
        juce::Thread::sleep (30);
        ShowSet again;
        RppImportReport r2;
        APP_CHECK (importRpp (project, again, r2, error));
        APP_CHECK (juce::File (c.file).getLastModificationTime() == t0);
        // the short item: one accented beep at its start
        const auto s2 = readBeepWav (juce::File (beep->clips[1].file));
        int nonzero = 0;
        for (auto v : s2) nonzero += std::abs (v) > 0.002f;
        APP_CHECK (! s2.empty() && nonzero > 1000 && std::abs (s2[0]) < 0.002f);
    }
    else APP_CHECK (false);
    setGen (previous);
    dir.deleteRecursively();
}

/** HEDRON_RPP_FILES=a.RPP;b.RPP: what the importer makes of real projects (and the Post Void set's known facts). */
void realProjects (int& failures)
{
    const auto list = juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_FILES", {});
    for (const auto& path : juce::StringArray::fromTokens (list, ";", {}))
    {
        if (path.trim().isEmpty()) continue;
        const juce::File project (path.trim());
        ShowSet set;
        RppImportReport r;
        juce::String error;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const bool ok = importRpp (project, set, r, error);
        std::printf ("\nRPP %s\n", project.getFileName().toRawUTF8());
        APP_CHECK (ok);
        if (! ok) { std::printf ("  error: %s\n", error.toRawUTF8()); continue; }
        std::printf ("  %d tracks, %d audio clips, %d MIDI items, %d regions, %d markers, %d tempo points, show %s, %d skipped, %d missing, %.0f ms\n",
                     r.tracks, r.audioClips, r.midiItems, r.regions, r.markers, r.tempoPoints, r.hasShow ? "yes" : "no",
                     (int) r.skipped.size(), (int) r.missingFiles.size(), juce::Time::getMillisecondCounterHiRes() - t0);
        {
            // A song's settings applied as they are change nothing: the tempo, the bars, the sounds, the songs after
            // (the Song sheet's Apply with no change, e.g. after only renaming it); and four bars of count-in for a
            // song moves its sound and everything after by the same amount, the other songs keeping their tempo.
            using namespace sl::app;
            const auto songs = songsOf (set);
            auto probe = [&] (const ShowSet& s)
            {
                juce::String text;
                const auto now = songsOf (s);
                for (size_t i = 0; i < now.size(); ++i)
                    for (double at : { 0.5, 20.0, 90.0 })
                        text << juce::String (s.tempo.bpmAt (now[i].start + at), 3) << " " << barBeatText (s.tempo, now[i].start, now[i].start + at) << " "
                             << juce::String (songSoundStart (s, now[i]) - now[i].start, 4) << "|";
                return text;
            };
            const auto before = probe (set);
            for (int i = 0; i < (int) songs.size(); ++i)
            {
                auto same = set;
                const double delta = setSongTempo (same, i, songTempo (same, i));
                APP_CHECK (std::abs (delta) < 1.0e-6);
                APP_CHECK (probe (same) == before);
                APP_CHECK (std::abs (same.length() - set.length()) < 1.0e-6);
            }
            if (songs.size() >= 2)
            {
                auto longer = set;
                const auto was = songTempo (longer, 0);
                const double delta = setSongTempo (longer, 0, was, 4);
                const auto now = songsOf (longer);
                APP_CHECK (std::abs (songTempo (longer, 0).countIn - 4.0) < 0.01);
                APP_CHECK (std::abs ((now[1].start - songs[1].start) - delta) < 1.0e-6);
                APP_CHECK (std::abs (longer.tempo.bpmAt (now[1].start + 20.0) - set.tempo.bpmAt (songs[1].start + 20.0)) < 1.0e-6);
                APP_CHECK (barBeatText (longer.tempo, now[1].start, now[1].start + 20.0) == barBeatText (set.tempo, songs[1].start, songs[1].start + 20.0));
                std::printf ("  count-in of \"%s\" %.2f -> 4 bars: its sound and the songs after move by %+.3f s\n", songs[0].name.toRawUTF8(), was.countIn, delta);
            }
        }
        for (const auto& t : set.tracks)
        {
            int notes = 0, ccs = 0;
            for (const auto& it : t.midiItems) { notes += (int) it.notes.size(); ccs += (int) it.ccs.size(); }
            juce::String outs;
            for (const auto& o : t.outputs) outs << (o.mono ? " out " + juce::String (o.channel + 1) : " out " + juce::String (o.channel + 1) + "/" + juce::String (o.channel + 2));
            const char* kind = t.kind == SetTrack::Kind::Hedron ? "Hedron" : t.kind == SetTrack::Kind::Midi ? "Midi" : "Audio";
            std::printf ("  - %-28s %-6s %-7s %s%2d clips, %2d items (%d notes, %d cc) vol %.2f%s%s%s\n", t.name.toRawUTF8(), kind,
                         t.kind == SetTrack::Kind::Audio ? roleName (t.role) : "-", t.muted ? "muted " : "",
                         (int) t.clips.size(), (int) t.midiItems.size(), notes, ccs, t.volume, t.toMaster ? " master" : "", outs.toRawUTF8(),
                         t.reaperMidiOut >= 0 ? (" midi dev " + juce::String (t.reaperMidiOut) + " ch " + juce::String (t.midiChannel)).toRawUTF8() : "");
        }
        for (const auto& m : set.markers)
            if (m.region) std::printf ("  region %d %-22s %.3f - %.3f\n", m.number, m.name.toRawUTF8(), m.time, m.end);
        for (const auto& p : set.tempo.points())
            std::printf ("  tempo %.3f: %.3f BPM%s%s\n", p.time, p.bpm, p.num > 0 ? (" " + juce::String (p.num) + "/" + juce::String (p.den)).toRawUTF8() : "",
                         p.linear ? " ramp" : "");
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_VERBOSE", {}).isNotEmpty())
        {
            for (const auto& s : r.skipped) std::printf ("  skipped: %s\n", s.toRawUTF8());
            for (const auto& s : r.missingFiles) std::printf ("  missing: %s\n", s.toRawUTF8());
        }
        else
        {
            for (size_t i = 0; i < r.skipped.size() && i < 12; ++i) std::printf ("  skipped: %s\n", r.skipped[i].toRawUTF8());
            if (r.skipped.size() > 12) std::printf ("  ... %d more (HEDRON_RPP_VERBOSE=1 for all)\n", (int) r.skipped.size() - 12);
            for (size_t i = 0; i < r.missingFiles.size() && i < 5; ++i) std::printf ("  missing: %s\n", r.missingFiles[i].toRawUTF8());
        }

        if (! project.getFileName().startsWithIgnoreCase ("Post Void")) continue;

        // the Post Void set's facts, from REAPER itself
        std::vector<TimelineMarker> regions;
        for (const auto& m : set.markers)
            if (m.region) regions.push_back (m);
        APP_CHECK (regions.size() == 6);
        if (regions.size() == 6)
        {
            APP_CHECK (regions[0].name == "Whispers" && near (regions[0].time, 0.0, 0.001) && near (regions[0].end, 294.373, 0.001));
            APP_CHECK (regions[1].name.startsWith ("In Plain Sight") && regions[2].name.startsWith ("Silent Thoughts") && regions[3].name.startsWithIgnoreCase ("End of Dawn"));
            APP_CHECK (regions[4].name.startsWith ("Jekyll") && near (regions[4].time, 987.894, 0.001) && near (regions[4].end, 1301.794, 0.001));
            APP_CHECK (regions[5].name == "Redshift" && near (regions[5].time, 1302.394, 0.001) && near (regions[5].end, 1570.394, 0.001));
        }
        APP_CHECK (near (set.tempo.bpmAt (1.0), 140.0) && near (set.tempo.bpmAt (1000.0), 100.0) && near (set.tempo.bpmAt (1303.0), 180.0));
        APP_CHECK (near (set.tempo.bpmAt (990.0), 120.0) && near (set.tempo.bpmAt (990.4), 100.0));
        APP_CHECK (r.hasShow && juce::JSON::parse (set.show).isObject());

        const int h = set.hedronTrack();
        APP_CHECK (h >= 0);
        if (h >= 0)
        {
            const auto& t = set.tracks[(size_t) h];
            const TimelineItem* whispers = nullptr; const TimelineItem* jekyll = nullptr; const TimelineItem* redParts = nullptr;
            for (const auto& it : t.midiItems)
            {
                std::printf ("  Hedron item %-34s %.3f - %.3f  %d notes, %d cc\n", it.name.toRawUTF8(), it.start, it.end, (int) it.notes.size(), (int) it.ccs.size());
                if (it.name.startsWith ("Hedron cues") && it.name.contains ("Whispers")) whispers = &it;
                if (it.name.startsWith ("Hedron cues") && it.name.contains ("Jekyll")) jekyll = &it;
                if (it.name == "Hedron parts - Redshift") redParts = &it;
            }
            APP_CHECK (whispers != nullptr && jekyll != nullptr && redParts != nullptr);
            if (whispers != nullptr)
            {
                APP_CHECK (hasNote (*whispers, 92, 43.071));    // tick 96480 at 140 BPM
                APP_CHECK (hasNote (*whispers, 82, 64.714));
                APP_CHECK (countNotes (*whispers) == 230);
                APP_CHECK (hasNote (*whispers, 104, 133.714));
                APP_CHECK (hasNote (*whispers, 106, 134.143));
            }
            if (jekyll != nullptr) APP_CHECK (countNotes (*jekyll) == 4334);
            if (redParts != nullptr) APP_CHECK (! redParts->notes.empty() && redParts->notes.back().start > redParts->start + (redParts->end - redParts->start) * 0.5);
        }
        for (const char* name : { "Midi In Helix Jan", "Midi In Helix Rene" })
        {
            const auto* t = trackNamed (set, name);
            APP_CHECK (t != nullptr && t->kind == SetTrack::Kind::Midi && t->reaperMidiOut >= 0 && ! t->midiItems.empty());
        }
        int monoThree = 0, monoFour = 0;
        for (const auto& t : set.tracks)
            for (const auto& o : t.outputs)
            {
                if (o.mono && o.channel == 2) ++monoThree;
                if (o.mono && o.channel == 3) ++monoFour;
            }
        APP_CHECK (monoThree >= 1 && monoFour >= 1);

        // the four cue beeps (click-source items on "Beep") are clips on bar starts
        if (const auto* beep = trackNamed (set, "Beep"))
        {
            const double want[] = { 5.142857, 12.0, 190.285714, 197.142857 };
            APP_CHECK (beep->clips.size() == 4);
            if (beep->clips.size() == 4)
                for (size_t i = 0; i < 4; ++i)
                {
                    const auto& c = beep->clips[i];
                    std::printf ("  Beep clip %zu: %.4f len %.4f %s\n", i + 1, c.position, c.length, c.file.toRawUTF8());
                    APP_CHECK (near (c.position, want[i], 0.001) && near (c.length, 0.2142857, 0.001) && juce::File (c.file).existsAsFile());
                }
        }
        else APP_CHECK (false);
    }
}

/** HEDRON_RPP_SWEEP=<file with one path per line>: imports each project and prints one line per file (counts, time).
    A project that fails to import is a fine result (the error is printed); a crash or a hang is the bug.
    Meant to be run on its own (the process exits after it) with HEDRON_GENERATED_DIR set to a scratch folder. */
void sweepProjects (const juce::String& listPath, int& failures)
{
    juce::StringArray paths;
    paths.addLines (juce::File (listPath).loadFileAsString());
    int imported = 0, refused = 0;
    for (const auto& line : paths)
    {
        if (line.trim().isEmpty()) continue;
        const juce::File project (line.trim());
        std::fprintf (stderr, "START %s\n", project.getFullPathName().toRawUTF8());
        std::fflush (stderr);
        ShowSet set;
        RppImportReport r;
        juce::String error;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        bool ok = false;
        try { ok = importRpp (project, set, r, error); }
        catch (...) { error = "EXCEPTION"; ++failures; }
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        if (! ok)
        {
            ++refused;
            std::printf ("REFUSED\t%s\t%s\t%.0f ms\n", project.getFullPathName().toRawUTF8(), error.toRawUTF8(), ms);
            continue;
        }
        ++imported;
        int notes = 0, ccs = 0, items = 0;
        for (const auto& t : set.tracks)
            for (const auto& it : t.midiItems) { ++items; notes += (int) it.notes.size(); ccs += (int) it.ccs.size(); }
        std::printf ("OK\t%s\ttracks %d clips %d midi %d notes %d cc %d regions %d markers %d tempo %d missing %d skipped %d  %.0f ms\n",
                     project.getFullPathName().toRawUTF8(), r.tracks, r.audioClips, items, notes, ccs, r.regions, r.markers, r.tempoPoints,
                     (int) r.missingFiles.size(), (int) r.skipped.size(), ms);
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_VERBOSE", {}).isNotEmpty())
            for (const auto& s : r.skipped) std::printf ("    skipped: %s\n", s.toRawUTF8());
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_DUMP", {}).isNotEmpty())   // for checking against the file's text by hand
        {
            for (const auto& m : set.markers)
                std::printf ("    %s %d \"%s\" %.6f %.6f\n", m.region ? "region" : "marker", m.number, m.name.toRawUTF8(), m.time, m.end);
            for (const auto& p : set.tempo.points())
                std::printf ("    tempo %.6f %.6f %d/%d %s\n", p.time, p.bpm, p.num, p.den, p.linear ? "ramp" : "step");
            for (const auto& t : set.tracks)
            {
                for (const auto& c : t.clips)
                    std::printf ("    clip \"%s\" pos %.6f len %.6f off %.6f rate %.4f\n", t.name.toRawUTF8(), c.position, c.length, c.offset, c.rate);
                for (const auto& it : t.midiItems)
                {
                    std::printf ("    midi \"%s\" %.6f-%.6f %d notes %d cc\n", t.name.toRawUTF8(), it.start, it.end, (int) it.notes.size(), (int) it.ccs.size());
                    for (size_t i = 0; i < it.notes.size() && i < 4; ++i)
                        std::printf ("      note %d vel %d %.6f-%.6f\n", it.notes[i].pitch, it.notes[i].velocity, it.notes[i].start, it.notes[i].end);
                }
            }
        }
    }
    std::printf ("SWEEP imported %d refused %d\n", imported, refused);
    std::fflush (stdout);
}


/** Imports a project given as text; false (with the error) when the importer refuses it. */
bool importText (const juce::String& text, ShowSet& set, RppImportReport& report, juce::String& error)
{
    auto f = juce::File::createTempFile (".RPP");
    f.replaceWithText (text);
    const bool ok = importRpp (f, set, report, error);
    f.deleteFile();
    return ok;
}

const char* const kOpen = "<REAPER_PROJECT 0.1 \"7.27/macOS-arm64\" 1\n  TEMPO 120 4 4 0\n";

/** What's left out is said so (several takes, stretch markers, a pitch change), and damaged files fail cleanly. */
void oddAndDamagedProjects (int& failures)
{
    // several takes, stretch markers, a pitch change
    {
        ShowSet set;
        RppImportReport r;
        juce::String error;
        const juce::String text = juce::String (kOpen)
            + "  <TRACK\n    NAME Keys\n    <ITEM\n      POSITION 1\n      LENGTH 4\n      NAME one\n      PLAYRATE 1 1 3 -1 0 0.0025\n"
              "      SM 0 0 1 1\n      SM 1 1\n      <SOURCE WAVE\n        FILE \"a.wav\"\n      >\n"
              "      TAKE SEL\n      NAME two\n      <SOURCE WAVE\n        FILE \"b.wav\"\n      >\n    >\n"
              "    <ITEM\n      POSITION 6\n      LENGTH 2\n      <SOURCE WAVE\n        FILE \"c.wav\"\n      >\n    >\n  >\n>\n";
        APP_CHECK (importText (text, set, r, error));
        APP_CHECK (r.audioClips == 2);
        APP_CHECK (skippedHas (r, "several takes"));
        APP_CHECK (set.tracks.size() == 1 && set.tracks[0].clips.size() == 2 && set.tracks[0].clips[0].file == "b.wav");
    }
    {
        ShowSet set;
        RppImportReport r;
        juce::String error;
        const juce::String text = juce::String (kOpen)
            + "  <TRACK\n    NAME Keys\n    <ITEM\n      POSITION 1\n      LENGTH 4\n      PLAYRATE 1 1 3 -1 0 0.0025\n"
              "      SM 0 0 1 1\n      SM 1 1\n      <SOURCE WAVE\n        FILE \"a.wav\"\n      >\n    >\n  >\n>\n";
        APP_CHECK (importText (text, set, r, error));
        APP_CHECK (skippedHas (r, "stretch markers") && skippedHas (r, "pitch change") && ! skippedHas (r, "several takes"));
    }

    // blocks nested absurdly deep: refused, not a stack overflow
    {
        ShowSet set;
        RppImportReport r;
        juce::String error;
        juce::String text (kOpen);
        for (int i = 0; i < 300000; ++i) text << "<A\n";
        APP_CHECK (! importText (text, set, r, error) && error.isNotEmpty());
    }

    // numbers that aren't: NaN, huge, negative, overflowing casts
    {
        ShowSet set;
        RppImportReport r;
        juce::String error;
        const juce::String text = juce::String ("<REAPER_PROJECT 0.1 \"x\" 1\n  TEMPO nan inf -3 0\n  <TEMPOENVEX\n    PT 0 0 1 0 65540\n    PT 1e300 120 1\n"
              "    PT 2 nan 0 0 -1\n    PT 4 1e99999999999 0\n    PT 3 120 0 0 4294967295\n  >\n  MARKER 1 1e300 x 1\n  MARKER 1 -5 \"\" 1\n"
              "  <TRACK\n    ISBUS 1 -2147483648\n    NAME x\n    VOLPAN nan inf\n    MIDIOUT 1e300\n    PLAYOFFS 1e300 3\n    <ITEM\n      POSITION 1e300\n      LENGTH 1e300\n      LOOP 1\n"
              "      <SOURCE MIDI\n        HASDATA 1 0 QN\n        E 99999999999999999999 90 3c 60\n        E 99999999999999999999 80 3c 00\n      >\n    >\n"
              "    <ITEM\n      POSITION -4\n      LENGTH 1e300\n      SOFFS 1e300\n      <SOURCE WAVE\n        FILE \"a.wav\"\n      >\n    >\n  >\n>\n");
        APP_CHECK (importText (text, set, r, error));   // the point is that it comes back
        APP_CHECK (std::isfinite (set.tempo.timeToQN (100.0)));
    }

    // a note-on that is never released, ten thousand times over: no quadratic bookkeeping, no hang
    {
        ShowSet set;
        RppImportReport r;
        juce::String error;
        juce::String text = juce::String (kOpen) + "  <TRACK\n    NAME Out\n    MIDIOUT 32\n    <ITEM\n      POSITION 0\n      LENGTH 100\n      <SOURCE MIDI\n        HASDATA 1 960 QN\n";
        for (int i = 0; i < 100000; ++i) text << "        E 1 90 3c 60\n";
        for (int i = 0; i < 100000; ++i) text << "        E 1 80 3c 00\n";
        text << "      >\n    >\n  >\n>\n";
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        APP_CHECK (importText (text, set, r, error));
        APP_CHECK (juce::Time::getMillisecondCounterHiRes() - t0 < 5000.0);
        APP_CHECK (set.tracks.size() == 1 && set.tracks[0].midiItems.size() == 1 && set.tracks[0].midiItems[0].notes.size() == 100000);
    }

    // a looped MIDI item that would repeat its notes forever (a damaged length) is cut short, and says so
    {
        ShowSet set;
        RppImportReport r;
        juce::String error;
        const juce::String text = juce::String (kOpen)
            + "  <TRACK\n    NAME Out\n    MIDIOUT 32\n    <ITEM\n      POSITION 0\n      LENGTH 1e12\n      LOOP 1\n      <SOURCE MIDI\n"
              "        HASDATA 1 960 QN\n        E 0 90 3c 60\n        E 1 80 3c 00\n      >\n    >\n  >\n>\n";
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        APP_CHECK (importText (text, set, r, error));
        APP_CHECK (juce::Time::getMillisecondCounterHiRes() - t0 < 10000.0);
        APP_CHECK (skippedHas (r, "cut short"));
    }

    // click sources with an impossible length or tempo: no giant WAV, no endless loop
    {
        auto gen = juce::File::createTempFile ("hedron-gen");
        const auto previous = juce::SystemStats::getEnvironmentVariable ("HEDRON_GENERATED_DIR", {});
        auto setGen = [] (const juce::String& v)
        {
#if JUCE_WINDOWS
            _putenv_s ("HEDRON_GENERATED_DIR", v.toRawUTF8());
#else
            setenv ("HEDRON_GENERATED_DIR", v.toRawUTF8(), 1);
#endif
        };
        setGen (gen.getFullPathName());
        auto click = [] (const char* length, const char* bpm)
        {
            return juce::String (kOpen) + "  <TRACK\n    NAME Beep\n    <ITEM\n      POSITION 0\n      LENGTH " + length
                 + "\n      SOFFS -3\n      <SOURCE CLICK\n        AUTO 0 0\n        BPM " + bpm + "\n        BPI 4 4\n        PATTERNSTR ABBB\n      >\n    >\n  >\n>\n";
        };
        ShowSet set;
        RppImportReport r;
        juce::String error;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        APP_CHECK (importText (click ("1e9", "1e-9"), set, r, error));
        APP_CHECK (skippedHas (r, "longer than 20 minutes") && set.tracks[0].clips.empty());
        APP_CHECK (importText (click ("30", "1e12"), set, r, error));   // 200000 beats at most, not 10^13
        APP_CHECK (set.tracks[0].clips.size() == 1);
        APP_CHECK (juce::Time::getMillisecondCounterHiRes() - t0 < 20000.0);
        setGen (previous);
        gen.deleteRecursively();
    }

    // empty, binary, cut off, bytes flipped: an error or a partial import, never a crash
    {
        const juce::String full = juce::String (kOpen)
            + "  <TRACK\n    NAME Keys\n    VOLPAN 1 0 -1 -1 1\n    <ITEM\n      POSITION 1\n      LENGTH 4\n      <SOURCE MIDI\n        HASDATA 1 960 QN\n"
              "        E 0 90 3c 60\n        E 480 80 3c 00\n      >\n    >\n    <FXCHAIN\n      <VST \"VST3: Hedron (x)\" Hedron.vst3 0 \"\" 1\n        AAAA\n        BBBB\n        CCCC\n      >\n    >\n  >\n>\n";
        juce::Random rnd (42);
        for (int round = 0; round < 300; ++round)
        {
            juce::String text;
            if (round == 0) text = {};
            else if (round == 1) { for (int i = 0; i < 20000; ++i) text << juce::String::charToString ((juce::juce_wchar) rnd.nextInt (256)); }
            else if (round < 150) text = full.substring (0, rnd.nextInt (full.length() + 1));
            else
            {
                auto bytes = full.toStdString();
                for (int k = 0; k < 6; ++k) bytes[(size_t) rnd.nextInt ((int) bytes.size())] = (char) rnd.nextInt (256);
                text = juce::String::fromUTF8 (bytes.data(), (int) bytes.size());
            }
            ShowSet set;
            RppImportReport r;
            juce::String error;
            const bool ok = importText (text, set, r, error);
            APP_CHECK (ok || error.isNotEmpty());
        }
    }
}

} // namespace

void runRppImportTests (int& failures)
{
    if (const auto list = juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_SWEEP", {}); list.isNotEmpty())
    {
        sweepProjects (list, failures);
        std::exit (failures == 0 ? 0 : 1);
    }
    syntheticProject (failures, false);
    syntheticProject (failures, true);

    // not a project, and no file
    {
        ShowSet set;
        RppImportReport report;
        juce::String error;
        auto f = juce::File::createTempFile (".RPP");
        f.replaceWithText ("hello");
        APP_CHECK (! importRpp (f, set, report, error) && error.isNotEmpty());
        f.deleteFile();
        error.clear();
        APP_CHECK (! importRpp (f, set, report, error) && error.isNotEmpty());
    }
    clickSourceBeeps (failures);
    oddAndDamagedProjects (failures);
    realProjects (failures);
}
