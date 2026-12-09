// Small self-checks for the parts that don't need a host: effects, fades, master,
// the MIDI-to-DMX encoding and show files. Run: build/StageLightsTests_artefacts/Release/StageLightsTests

#include "../Source/OflImport.h"
#include "../Source/Engine.h"
#include "../Source/MidiDmxEncoder.h"
#include "../Source/NetDmx.h"
#include "../Source/OpenDmx.h"
#include "../Source/FineSlider.h"
#include "../Source/Timeline.h"
#include "../Source/DrumHits.h"
#include "../Source/AutoLook.h"

#include <cstdio>
#include "AppTests.h"

using namespace sl;

static int failures = 0;

#define CHECK(cond) do { if (! (cond)) { std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static Show makeShow()
{
    Show s;
    // RGB par (no dimmer) at 1, dim+RGB par at 10
    s.fixtures.push_back ({ "Par A", 1, 1 });
    s.fixtures.push_back ({ "Par B", 3, 10 });
    return s;
}

static void testWaves()
{
    CHECK (std::abs (Engine::wave (FxShape::Sine, 0.0, 0) - 0.0f) < 1e-4f);
    CHECK (std::abs (Engine::wave (FxShape::Sine, 0.5, 0) - 1.0f) < 1e-4f);
    CHECK (std::abs (Engine::wave (FxShape::Triangle, 0.25, 0) - 0.5f) < 1e-4f);
    CHECK (Engine::wave (FxShape::Square, 0.2, 0) == 1.0f);
    CHECK (Engine::wave (FxShape::Square, 0.7, 0) == 0.0f);
    CHECK (Engine::wave (FxShape::Random, 3.1, 5) == Engine::wave (FxShape::Random, 3.9, 5));   // steady within a cycle
    for (double p = 0; p < 20; p += 0.37)
    {
        auto v = Engine::wave (FxShape::SmoothRandom, p, 2);
        CHECK (v >= 0.0f && v <= 1.0f);
    }
}

static void testPresetAndMaster()
{
    auto show = makeShow();
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);

    CHECK (patched[0] && patched[1] && patched[2] && ! patched[3]);
    CHECK (intensity[0]);            // RGB par without dimmer: colours follow the master
    CHECK (intensity[9]);            // dimmer of the dim+RGB par
    CHECK (! intensity[10]);         // its red does not

    auto& p = show.presets[0];
    p.values[0] = 200;
    p.values[9] = 255;
    p.values[10] = 128;

    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.01;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[0] == 200 && f[9] == 255 && f[10] == 128);

    e.compute (show, intensity, 0.5f, false, c, f);
    CHECK (f[0] == 100 && f[9] == 128 && f[10] == 128);

    e.compute (show, intensity, 1.0f, true, c, f);
    CHECK (f[0] == 0 && f[9] == 0 && f[10] == 128);   // blackout kills intensity, leaves colour
}

static void testFade()
{
    auto show = makeShow();
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    show.presets[0].values[10] = 0;
    show.presets[1].values[10] = 200;
    show.presets[1].fadeMs = 1000.0f;

    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.0;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[10] == 0);

    e.requestPreset (1);
    c.dtSeconds = 0.5;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (std::abs ((int) f[10] - 100) <= 2);
    CHECK (e.getActivePreset() == 1);

    c.dtSeconds = 0.6;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[10] == 200);
}

static void testFxFollowsBeat()
{
    auto show = makeShow();
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    auto& p = show.presets[0];
    p.values[10] = 0;
    p.fx[10] = { FxShape::Square, 255, 1.0f, 0.0f };

    Engine e;
    DmxFrame f {};
    Engine::Clock c;
    c.hostBpm = 120.0;
    c.hostPpq = 0.25;   // first half of the beat: square is high
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[10] == 255);
    c.hostPpq = 0.75;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[10] == 0);
    CHECK (std::abs (e.getBpm() - 120.0) < 1e-9);

    // a part change's own speed: twice as fast, the square is already low a quarter beat later
    p.fx[10] = { FxShape::Square, 255, 1.0f, 0.0f };
    c.hostPpq = 0.3;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[10] == 255);
    e.setLookSpeed (2.0f);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[10] == 0);
    e.setLookSpeed (1.0f);

    // fade, then off (a head dive over 2 beats): full on the beat, half way down at half a beat, dark from beat 1
    p.fx[10] = { FxShape::FadeHalf, 255, 2.0f, 0.0f };
    for (auto [ppq, lo, hi] : { std::tuple (0.0, 250, 255), std::tuple (0.5, 120, 135), std::tuple (1.25, 0, 0), std::tuple (2.0, 250, 255) })
    {
        c.hostPpq = ppq;
        e.compute (show, intensity, 1.0f, false, c, f);
        CHECK (f[10] >= lo && f[10] <= hi);
    }
}

static void testMidiEncoding()
{
    OutputSettings os;
    os.encode = MidiEncodeMode::NoteVelocity;
    os.baseChannel = 1;

    juce::MidiMessage m;
    CHECK (MidiDmxEncoder::messageFor (os, 0, 127, m));
    CHECK (m.isNoteOn() && m.getChannel() == 1 && m.getNoteNumber() == 0 && m.getVelocity() == 127);
    CHECK (MidiDmxEncoder::messageFor (os, 129, 10, m));
    CHECK (m.getChannel() == 2 && m.getNoteNumber() == 1);
    CHECK (MidiDmxEncoder::messageFor (os, 5, 0, m));
    CHECK (m.isNoteOff());

    os.encode = MidiEncodeMode::ControlChange;
    CHECK (MidiDmxEncoder::messageFor (os, 120, 64, m));
    CHECK (m.isController() && m.getChannel() == 2 && m.getControllerNumber() == 0 && m.getControllerValue() == 64);

    CHECK (MidiDmxEncoder::to7 (0) == 0 && MidiDmxEncoder::to7 (255) == 127 && MidiDmxEncoder::to7 (128) == 64);

    // only changes are sent, only patched channels
    auto show = makeShow();
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    MidiDmxEncoder enc;
    DmxFrame f {};
    f[0] = 255;
    f[100] = 255; // not patched
    os.encode = MidiEncodeMode::NoteVelocity;

    int count = 0; bool sawUnpatched = false;
    enc.encode (os, f, patched, [&] (const juce::MidiMessage& msg) { ++count; if (msg.getNoteNumber() == 100) sawUnpatched = true; });
    CHECK (! sawUnpatched);
    const int first = count;
    count = 0;
    enc.encode (os, f, patched, [&] (const juce::MidiMessage&) { ++count; });
    CHECK (count < first);   // second frame only carries the slow refresh
}

static void testShowRoundTrip()
{
    auto show = makeShow();
    show.presets[5].name = "Chorus";
    show.presets[5].values[3] = 77;
    show.presets[5].fx[3] = { FxShape::Triangle, 200, 2.0f, 0.25f };
    show.visual.glow = 0.3f;
    show.output.mode = OutputMode::OpenDmx;

    auto json = juce::JSON::toString (show.toVar());
    juce::var parsed;
    CHECK (juce::JSON::parse (json, parsed).wasOk());

    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (back.fixtures.size() == 2 && back.fixtures[1].address == 10);
    CHECK (back.presets[5].name == "Chorus" && back.presets[5].values[3] == 77);
    CHECK (back.presets[5].fx[3].shape == FxShape::Triangle && back.presets[5].fx[3].high == 200);
    CHECK (std::abs (back.visual.glow - 0.3f) < 1e-6f);
    CHECK (back.output.mode == OutputMode::OpenDmx);
    CHECK (back.types.size() == show.types.size());

    std::vector<ChannelKind> ch;
    CHECK (FixtureType::parseChannelList ("Dimmer, R, G, B, strobe, Pan fine", ch, err) && ch.size() == 6);
    CHECK (! FixtureType::parseChannelList ("Dimmer, Banana", ch, err));
}

static void testSongs()
{
    auto show = makeShow();
    show.presets[3].name = "Chorus look";
    show.songs.push_back ({ "Song A", { { "Intro", 0 }, { "Chorus", 3 } } });
    show.songs.push_back ({ "Song B", {} });

    CHECK (show.presetForPart (0, 1) == 3);
    CHECK (show.presetForPart (0, 2) == -1);
    CHECK (show.presetForPart (1, 0) == -1);
    CHECK (show.presetForPart (5, 0) == -1);
    CHECK (show.timesUsed (3) == 1 && show.timesUsed (7) == 0);

    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (back.songs.size() == 2 && back.songs[0].name == "Song A");
    CHECK (back.songs[0].parts.size() == 2 && back.songs[0].parts[1].label == "Chorus" && back.songs[0].parts[1].preset == 3);
    CHECK (back.songs[1].parts.empty());
    CHECK (back.midiIn.notesSelectParts && back.midiIn.nextCC == 20 && back.midiIn.prevCC == 21);

    auto demo = Show::demoRig();
    CHECK (! demo.songs.empty() && demo.presetForPart (0, 0) >= 0);
}

static void testTempoAndBeatFades()
{
    auto show = makeShow();
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    show.presets[0].values[10] = 0;
    show.presets[1].values[10] = 200;
    show.presets[1].fadeBeats = 4.0f;   // a whole note

    Engine e;
    DmxFrame f {};
    Engine::Clock c;
    c.hostBpm = 120.0;                   // 4 beats = 2 seconds
    c.dtSeconds = 0.0;
    e.compute (show, intensity, 1.0f, false, c, f);
    e.requestPreset (1);
    c.dtSeconds = 1.0;                   // half way
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (std::abs ((int) f[10] - 100) <= 2);
    c.hostBpm = 60.0;                    // tempo halves mid-fade: the rest takes twice as long
    c.dtSeconds = 1.0;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (std::abs ((int) f[10] - 150) <= 2);
    c.dtSeconds = 2.0;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[10] == 200);

    // not following the host: host tempo and song position are ignored
    show.midiIn.followHost = false;
    show.midiIn.freeBpm = 90.0f;
    c.hostBpm = 140.0;
    c.hostPpq = 100.0;
    c.dtSeconds = 0.01;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (std::abs (e.getBpm() - 90.0) < 1e-9);
    CHECK (e.getBeat() < 50.0);

    CHECK (fadeDescription (0.0f, 4.0f).startsWith ("Whole"));
    CHECK (fadeDescription (250.0f, 0.0f) == "250 ms");
}

static void testFlashes()
{
    auto show = makeShow();             // Par A: RGB at 1-3, Par B: dim+RGB at 10-13
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    show.presets[0].values[0] = 50;     // main look: Par A red 50, Par B dimmer 60
    show.presets[0].values[9] = 60;
    show.presets[5].values[0] = 255;    // flash look: everything full
    show.presets[5].values[9] = 255;
    show.flashes[2] = { "Hit", 5, { 0 }, false };   // only Par A

    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.01;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[0] == 50 && f[9] == 60);

    e.setFlash (2, true);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[0] == 255);                // Par A taken over
    CHECK (f[9] == 60);                 // Par B untouched
    e.compute (show, intensity, 0.5f, false, c, f);
    CHECK (f[0] == 128);                // master still applies

    e.setFlash (2, false);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[0] == 50);                 // straight back, no fade

    e.toggleFlash (2);
    CHECK (e.isFlashOn (2));
    e.toggleFlash (2);
    CHECK (! e.isFlashOn (2));

    // saved and loaded
    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (back.flashes.size() == (size_t) kNumFlashes && back.flashes[2].preset == 5 && back.flashes[2].fixtures == std::vector<int> { 0 });

    // deleting a light fixes the flashes
    show.flashes[3] = { "Both", 5, { 0, 1 }, false };
    show.removeFixtures ({ 0 });
    CHECK (show.flashes[2].fixtures.empty());
    CHECK (show.flashes[3].fixtures == std::vector<int> { 0 });
}

static void testValueEncodings()
{
    // standard base64 (what tools/make_library.py writes) and JUCE's old encoding both load
    std::array<uint8_t, kChannels> vals {};
    vals[0] = 255; vals[1] = 7; vals[511] = 99;
    juce::MemoryBlock old (vals.data(), vals.size());
    for (auto text : { juce::Base64::toBase64 (vals.data(), vals.size()), old.toBase64Encoding() })
    {
        auto obj = std::make_unique<juce::DynamicObject>();
        obj->setProperty ("format", "stagelights-show");
        auto preset = std::make_unique<juce::DynamicObject>();
        preset->setProperty ("index", 0);
        preset->setProperty ("values", text);
        juce::Array<juce::var> arr;
        arr.add (preset.release());
        obj->setProperty ("presets", arr);
        Show s;
        juce::String err;
        CHECK (Show::fromVar (juce::var (obj.release()), s, err));
        CHECK (s.presets[0].values[0] == 255 && s.presets[0].values[1] == 7 && s.presets[0].values[511] == 99);
    }
}

static void testCalibration()
{
    Show show;
    show.fixtures.clear();
    show.fixtures.push_back ({ "Drum par", 1, 1 });        // RGB par at 1-3
    int headType = 0;
    for (int i = 0; i < (int) show.types.size(); ++i)
        if (show.types[(size_t) i].name.startsWith ("Moving head spot (12ch)")) headType = i;
    Fixture head;
    head.name = "Head"; head.typeIndex = headType; head.address = 10;
    show.fixtures.push_back (head);

    show.fixtures[0].cal.gainB = 0.6f;                      // too blue: blue down to 60 %
    auto& hc = show.fixtures[1].cal;
    hc.panInvert = true;
    hc.tiltMin = 20; hc.tiltMax = 200;

    auto corr = show.buildCorrections();
    CHECK (corr.any);
    DmxFrame f {};
    f[0] = 255; f[1] = 255; f[2] = 255;                     // white
    f[9] = 0;                                               // head pan
    f[11] = 250;                                            // head tilt
    corr.apply (f);
    CHECK (f[0] == 255 && f[1] == 255 && f[2] == 153);      // blue scaled
    CHECK (f[9] == 255);                                    // pan inverted
    CHECK (f[11] == 200);                                   // tilt limited

    // uncalibrated lights are left alone
    Show plain;
    plain.fixtures.push_back ({ "Par", 1, 1 });
    CHECK (! plain.buildCorrections().any);

    // saved and loaded
    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (std::abs (back.fixtures[0].cal.gainB - 0.6f) < 1e-6f && back.fixtures[0].cal.gainR == 1.0f);
    CHECK (back.fixtures[1].cal.panInvert && back.fixtures[1].cal.tiltMin == 20 && back.fixtures[1].cal.tiltMax == 200);
    CHECK (back.fixtures[0].cal.isDefault() == false && Calibration {}.isDefault());

    // alignment offsets: added after invert, then limited; kept in the show file
    hc.tiltMin = 0; hc.tiltMax = 255;
    hc.panOffset = -20; hc.tiltOffset = 12;
    auto corr2 = show.buildCorrections();
    DmxFrame g {};
    g[9] = 128; g[11] = 128;
    corr2.apply (g);
    CHECK (g[9] == 255 - 128 - 20);                         // inverted, then offset
    CHECK (g[11] == 140);
    g[9] = 0; g[11] = 250;
    corr2.apply (g);
    CHECK (g[9] == 235 && g[11] == 255);                    // clamped at the top
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back2;
    CHECK (Show::fromVar (parsed, back2, err));
    CHECK (back2.fixtures[1].cal.panOffset == -20 && back2.fixtures[1].cal.tiltOffset == 12);
}

static void testUserLooks()
{
    Show show;
    CHECK ((int) show.presets.size() == kAllPresets);
    CHECK (presetLabel (0) == "A1" && presetLabel (127) == "H16" && presetLabel (128) == "My A1" && presetLabel (145) == "My B2");
    show.presets[130].name = "Mine";
    show.presets[130].values[0] = 200;
    show.songs.push_back ({ "Song", { { "Verse", 130 } } });
    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (back.presets[130].name == "Mine" && back.presets[130].values[0] == 200);
    CHECK (back.presetForPart ((int) back.songs.size() - 1, 0) == 130);
}

static void testOflImport()
{
    using K = ChannelKind;
    auto load = [] (const char* name)
    {
        return juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile (name).loadFileAsString());
    };
    const auto head = load ("ofl-betopper-lm70s.json");
    const auto modes = ofl::modes (head);
    CHECK (modes.size() >= 2 && modes[1].channels == 14);
    juce::StringArray notes;
    const auto t = ofl::toFixtureType (head, 1, "Betopper", &notes);
    const std::vector<K> want { K::Pan, K::PanFine, K::Tilt, K::TiltFine, K::Speed, K::Dimmer, K::Red, K::Green, K::Blue,
                                K::White, K::Program, K::Speed, K::Program, K::Generic };
    CHECK (t.channels == want);
    CHECK (t.shape == FixtureShape::MovingHead);
    CHECK (t.name == "Betopper Mini Moving Head LM70S (14ch)");
    CHECK (notes.joinIntoString ("|").contains ("dimmer and strobe in one"));

    const auto par = load ("ofl-stairville-par56.json");
    const auto p = ofl::toFixtureType (par, 0, "Stairville");
    const std::vector<K> wantPar { K::Red, K::Green, K::Blue, K::Program, K::Strobe, K::Program, K::Dimmer };
    CHECK (p.channels == wantPar);
    CHECK (p.shape == FixtureShape::Par);
}

static void testFactoryLibraryForANewShow()
{
    // a Hedron started from nothing gets the built-in band library, made for its own lights
    juce::var root;
    CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show library;
    juce::String err;
    CHECK (Show::fromVar (root, library, err));

    auto fresh = Show::demoRig();
    for (auto& p : fresh.presets) p = Preset();
    for (auto& f : fresh.flashes) f = Flash();
    fresh.lookSpecs.clear();
    CHECK (fresh.addFactoryLibraryIfMissing (library));
    CHECK (fresh.lookSpecs.size() == (size_t) kNumPresets);
    int lit = 0, named = 0;
    for (int i = 0; i < kNumPresets; ++i)
    {
        const auto& p = fresh.presets[(size_t) i];
        if (p.name.isNotEmpty()) ++named;
        bool any = false;
        for (auto v : p.values) any = any || v != 0;
        for (auto& x : p.fx) any = any || x.shape != FxShape::None;
        if (any) ++lit;
    }
    CHECK (named == kNumPresets);
    CHECK (lit > 100);   // nearly every look does something on these lights (blackout doesn't)
    int pads = 0;
    for (auto& f : fresh.flashes) if (! f.isEmpty()) { ++pads; CHECK (! f.fixtures.empty() || f.selectors.empty()); }
    CHECK (pads > 10);
    std::printf ("  new show: %d of %d factory looks light something, %d pads\n", lit, kNumPresets, pads);

    // only once, and never into a show that has looks of its own
    CHECK (! fresh.addFactoryLibraryIfMissing (library));
    auto own = Show::demoRig();
    for (auto& p : own.presets) p = Preset();
    own.lookSpecs.clear();
    own.presets[3].name = "Mine";
    CHECK (! own.addFactoryLibraryIfMissing (library));
    CHECK (! library.addFactoryLibraryIfMissing (library));
}

static void testFactoryLooksFollowTheRig()
{
    // the band's show: rendered from intent onto the band's own rig, every factory look is exactly what it was
    juce::var root;
    CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show band;
    juce::String err;
    CHECK (Show::fromVar (root, band, err));
    CHECK (band.lookSpecs.size() == (size_t) kNumPresets);
    int mismatches = 0;
    for (auto& spec : band.lookSpecs)
    {
        const auto r = band.renderSpec (spec);
        const auto& want = band.presets[(size_t) spec.index];
        for (int c = 0; c < kChannels; ++c)
        {
            const auto& a = r.fx[(size_t) c];
            const auto& b = want.fx[(size_t) c];
            const bool same = r.values[(size_t) c] == want.values[(size_t) c] && a.shape == b.shape
                           && (a.shape == FxShape::None || (a.high == b.high && std::abs (a.rate - b.rate) < 1e-6f && std::abs (a.phase - b.phase) < 1e-4f));
            if (! same && mismatches++ < 5)
                std::printf ("    look %s (%s) channel %d: %d vs %d, fx %d/%d phase %.4f vs %.4f\n", presetLabel (spec.index).toRawUTF8(),
                             spec.name.toRawUTF8(), c + 1, r.values[(size_t) c], want.values[(size_t) c], (int) a.shape, (int) b.shape, a.phase, b.phase);
        }
    }
    CHECK (mismatches == 0);
    auto kick = band.flashes[2];
    band.rebuildFactoryLooks();
    CHECK (band.flashes[2].fixtures == kick.fixtures);   // flash pads keep their lights too

    // a factory look edited by hand is left alone when the patch changes, and stops following the rig
    {
        Show edited = band;
        const int idx = edited.lookSpecs[3].index;
        edited.presets[(size_t) idx].values[0] = 77;
        edited.fixtures[0].role = FixtureRole::Back;          // a patch change
        edited.rebuildFactoryLooks();
        CHECK (edited.presets[(size_t) idx].values[0] == 77);
        CHECK (edited.lookSpecs.size() == (size_t) kNumPresets - 1);
        int changed = 0;                                       // the rest follow the new role
        for (auto& spec : edited.lookSpecs)
            changed += samePreset (edited.presets[(size_t) spec.index], band.presets[(size_t) spec.index]) ? 0 : 1;
        CHECK (changed > 0);
        // saved and loaded again, the edit is still a plain look
        Show again;
        CHECK (Show::fromVar (edited.toVar(), again, err));
        CHECK (again.presets[(size_t) idx].values[0] == 77);
        CHECK (again.lookSpecs.size() == (size_t) kNumPresets - 1);
    }

    // a different rig: four RGB pars without a dimmer, an RGBW wash in the middle, two heads with their own wheel
    Show other;
    other.types.clear();
    other.types.push_back ({ "RGB par", FixtureShape::Par, { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue } });
    other.types.push_back ({ "RGBW wash", FixtureShape::Par, { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White } });
    FixtureType head { "Spot", FixtureShape::MovingHead, { ChannelKind::Pan, ChannelKind::Tilt, ChannelKind::Dimmer, ChannelKind::ColorWheel } };
    head.wheel = { { "red", 20 }, { "white", 0 } };
    other.types.push_back (head);
    other.fixtures.clear();
    const float xs[] = { 0.1f, 0.3f, 0.7f, 0.9f };
    for (int i = 0; i < 4; ++i) { Fixture f; f.name = "Par " + juce::String (i + 1); f.typeIndex = 0; f.address = 1 + i * 3; f.x = xs[i]; other.fixtures.push_back (f); }
    { Fixture f; f.name = "Wash"; f.typeIndex = 1; f.address = 20; f.x = 0.5f; f.behindDrums = true; other.fixtures.push_back (f); }
    for (int i = 0; i < 2; ++i) { Fixture f; f.name = "Spot"; f.typeIndex = 2; f.address = 30 + i * 4; f.x = i == 0 ? 0.25f : 0.75f; other.fixtures.push_back (f); }
    other.lookSpecs = band.lookSpecs;
    for (auto& spec : other.lookSpecs) spec.hasRendered = false;   // new recipes for this show, not edits
    other.flashes = band.flashes;
    other.rebuildFactoryLooks();

    const auto& red = other.presets[0];                    // A1 Red: everything red at full
    CHECK (red.values[0] == 255 && red.values[1] == 0 && red.values[2] == 0);         // RGB par, no dimmer: full red
    CHECK (red.values[19] == 255 && red.values[20] == 255 && red.values[23] == 0);    // wash: dimmer, red, no white
    CHECK (red.values[29 + 3] == 20 && red.values[29 + 2] == 255);                    // spot: the wheel's red slot, dimmer
    const auto& redLow = other.presets[8];                 // A9 Red low: level 80 -> no-dimmer pars scale the colour
    CHECK (redLow.values[0] == 80);
    int chasePhases = 0;                                    // F1 Red chase: the phase walks across the stage
    for (int i = 0; i < 4; ++i) chasePhases += other.presets[80].fx[(size_t) i * 3].shape != FxShape::None ? 0 : 1;
    CHECK (other.presets[80].fx[0].phase < other.presets[80].fx[9].phase);
    CHECK (other.flashes[2].fixtures == std::vector<int> { 4 });   // Kick: the light behind the drummer (the wash)
    juce::ignoreUnused (chasePhases);
}

static void testBoxSetup()
{
    // the band's real export from the DoReMiDi software
    auto file = juce::File (HEDRON_TEST_DATA).getChildFile ("banshee-setup.txt");
    juce::MemoryBlock data;
    CHECK (file.loadFileAsData (data));

    doremidi::Setup setup;
    juce::String error;
    CHECK (doremidi::parse (data, setup, error));

    int used = 0;
    for (auto& r : setup.rows) if (! r.isEmpty()) ++used;
    CHECK (used == 95);
    CHECK (setup.rows[0].status == 0xbf && setup.rows[0].number == 4 && setup.rows[0].dmx == 0);   // DMX 1 <- ch16 CC 4
    CHECK (setup.rows[1].status == 0x9f && setup.rows[1].number == 1 && setup.rows[1].dmx == 1);   // DMX 2 <- ch16 note 1
    CHECK (setup.rows[512].dmx == 512);                                                           // second block: DMX 513

    // writing it back gives the same bytes, checksum included
    CHECK (doremidi::write (setup) == data);

    // a damaged file is refused
    auto broken = data;
    static_cast<uint8_t*> (broken.getData())[36030] ^= 1;
    doremidi::Setup tmp;
    CHECK (! doremidi::parse (broken, tmp, error));

    // Hedron sends exactly what the box expects
    OutputSettings os;
    auto imp = MidiDmxEncoder::importBoxSetup (setup, os);
    os.encode = MidiEncodeMode::BoxSetup;
    CHECK (imp.mapped == 95 && imp.beyondUniverse == 0);   // 47 rows for universe 1, 48 for universe 2
    juce::MidiMessage m;
    CHECK (MidiDmxEncoder::messageFor (os, 0, 100, m) && m.isController() && m.getChannel() == 16 && m.getControllerNumber() == 4);
    CHECK (MidiDmxEncoder::messageFor (os, 1, 0, m) && m.isNoteOn (true) && m.getChannel() == 16 && m.getNoteNumber() == 1 && m.getVelocity() == 0);
    CHECK (! MidiDmxEncoder::messageFor (os, 23, 50, m));   // DMX 24 isn't mapped on the box

    // a generated setup covers the whole rig and reads back to the same messages
    Show show = Show::demoRig();
    OutputSettings scheme;
    scheme.encode = MidiEncodeMode::NoteVelocity;
    auto made = MidiDmxEncoder::makeBoxSetup (show, scheme);
    doremidi::Setup back;
    CHECK (doremidi::parse (doremidi::write (made), back, error));
    OutputSettings fromBox;
    MidiDmxEncoder::importBoxSetup (back, fromBox);
    fromBox.encode = MidiEncodeMode::BoxSetup;
    CHECK (MidiDmxEncoder::unreachable (show, fromBox).empty());
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    for (int c = 0; c < kChannels; ++c)
    {
        if (! patched[(size_t) c]) continue;
        juce::MidiMessage a, b;
        CHECK (MidiDmxEncoder::messageFor (scheme, c, 77, a) && MidiDmxEncoder::messageFor (fromBox, c, 77, b));
        CHECK (a.getRawDataSize() == b.getRawDataSize() && std::memcmp (a.getRawData(), b.getRawData(), (size_t) a.getRawDataSize()) == 0);
    }

    // the box map survives saving the show
    Show s2 = show;
    s2.output = fromBox;
    Show loaded;
    CHECK (Show::fromVar (s2.toVar(), loaded, error));
    CHECK (loaded.output.encode == MidiEncodeMode::BoxSetup && loaded.output.boxMap == fromBox.boxMap);

    // own table: filled from the numbering, one channel changed by hand, written and read back as text
    OutputSettings own;
    own.baseChannel = 16;
    own.noteOffset = 10;
    const int filled = MidiDmxEncoder::fillTable (show, own, MidiEncodeMode::ControlChange);
    own.encode = MidiEncodeMode::BoxSetup;
    int patchedCount = 0;
    for (int c = 0; c < kChannels; ++c) if (patched[(size_t) c]) ++patchedCount;
    CHECK (filled == patchedCount && MidiDmxEncoder::unreachable (show, own).empty());
    {
        OutputSettings cc = own;
        cc.encode = MidiEncodeMode::ControlChange;
        juce::MidiMessage a, b;
        CHECK (MidiDmxEncoder::messageFor (cc, 0, 50, a) && MidiDmxEncoder::messageFor (own, 0, 50, b) && a.isController() && b.isController()
               && b.getChannel() == 16 && b.getControllerNumber() == 10 && b.getControllerValue() == 50);
    }
    MidiDmxEncoder::setTableEntry (own, 0, 0x90 | 13, 60);         // DMX 1: channel 14, note 60
    MidiDmxEncoder::setTableEntry (own, 1, 0, 0);                  // DMX 2: off
    juce::MidiMessage m1;
    CHECK (MidiDmxEncoder::messageFor (own, 0, 99, m1) && m1.isNoteOn() && m1.getChannel() == 14 && m1.getNoteNumber() == 60 && m1.getVelocity() == 99);
    CHECK (! MidiDmxEncoder::messageFor (own, 1, 99, m1));
    CHECK (MidiDmxEncoder::describe (own, 1) == "!! not in the table");
    CHECK (MidiDmxEncoder::dmxAddress (0) == "1" && MidiDmxEncoder::dmxAddress (520) == "2/9");

    const auto text = MidiDmxEncoder::tableText (show, own);
    CHECK (text.contains ("\n1, 14, note, 60") && ! text.contains ("\n2, "));
    OutputSettings back2;
    const auto read = MidiDmxEncoder::readTableText (text, back2);
    CHECK (read.problems.isEmpty() && read.mapped == filled - 1 && back2.boxMap == own.boxMap);

    // a hand-written file: universe 2, other separators, notes; bad lines are listed and left out
    OutputSettings hand;
    const auto r2 = MidiDmxEncoder::readTableText ("# my box\n"
                                                   "1, 1, note, 0\n"
                                                   "2/9; 3; CC; 20   # fog\n"
                                                   "513\t4\taftertouch\t5\n"
                                                   "1, 2, cc, 7\n"           // DMX 1 again
                                                   "2/600, 1, note, 0\n"     // no such channel
                                                   "3, 17, note, 0\n"        // no such MIDI channel
                                                   "4, 1, pitch, 0\n"        // no such kind
                                                   "5, 1, note, 128\n"       // number too big
                                                   "6, 1, note\n", hand);    // too short
    CHECK (r2.mapped == 3 && r2.problems.size() == 6);
    CHECK (r2.problems[0].startsWith ("Line 5:") && r2.problems[5].startsWith ("Line 10:"));
    CHECK (hand.boxMessageFor (0) == (0x90 << 8) && hand.boxMessageFor (520) == (((0xb0 | 2) << 8) | 20) && hand.boxMessageFor (512) == (((0xa0 | 3) << 8) | 5));
    hand.encode = MidiEncodeMode::BoxSetup;
    CHECK (MidiDmxEncoder::messageFor (hand, 520, 64, m1) && m1.isController() && m1.getChannel() == 3 && m1.getControllerNumber() == 20);
}

/** HedronTests --box-setup <show.hedron> <out.txt>
    Writes a DoReMiDi setup for the show's rig with the show's note / CC numbering. */
static int writeBoxSetup (const juce::File& showFile, const juce::File& out)
{
    Show show;
    juce::String error;
    if (! Show::fromVar (juce::JSON::parse (showFile.loadFileAsString()), show, error))
    {
        std::printf ("can't read %s: %s\n", showFile.getFullPathName().toRawUTF8(), error.toRawUTF8());
        return 1;
    }
    auto scheme = show.output;
    if (scheme.encode == MidiEncodeMode::BoxSetup) scheme.encode = MidiEncodeMode::NoteVelocity;
    auto setup = MidiDmxEncoder::makeBoxSetup (show, scheme);
    const auto bytes = doremidi::write (setup);
    if (! out.replaceWithData (bytes.getData(), bytes.getSize())) { std::printf ("can't write %s\n", out.getFullPathName().toRawUTF8()); return 1; }

    for (size_t i = 0; i < setup.rows.size(); ++i)
        if (! setup.rows[i].isEmpty())
            std::printf ("DMX %3d  %-16s  %s\n", setup.rows[i].dmx + 1, setup.aliases[i].c_str(),
                         doremidi::describeMessage (setup.rows[i].status, setup.rows[i].number).toRawUTF8());
    return 0;
}

static void testNetworkDmx()
{
    std::array<uint8_t, kUniverse> ch {};
    for (int i = 0; i < kUniverse; ++i) ch[(size_t) i] = (uint8_t) (i * 7);

    // Art-Net: ArtDmx, protocol 14, universe 0x0123 = net 1, sub-uni 0x23, 512 channels
    const auto a = netdmx::artDmx (0x0123, 9, ch.data());
    CHECK (a.size() == 530 && std::memcmp (a.data(), "Art-Net\0", 8) == 0);
    CHECK (a[8] == 0x00 && a[9] == 0x50 && a[10] == 0 && a[11] == 14 && a[12] == 9);
    CHECK (a[14] == 0x23 && a[15] == 0x01 && a[16] == 0x02 && a[17] == 0x00);
    CHECK (a[18] == 0 && a[19] == 7 && a[18 + 511] == (uint8_t) (511 * 7));

    // sACN: E1.31 data packet, 638 bytes, the lengths in each layer, universe 7, start code 0
    std::array<uint8_t, 16> cid {};
    for (int i = 0; i < 16; ++i) cid[(size_t) i] = (uint8_t) (0xa0 + i);
    const auto e = netdmx::e131 (7, 200, ch.data(), cid, "Hedron");
    CHECK (e.size() == 638);
    CHECK (e[0] == 0x00 && e[1] == 0x10 && std::memcmp (e.data() + 4, "ASC-E1.17\0\0\0", 12) == 0);
    CHECK (e[16] == 0x72 && e[17] == 0x6e && e[21] == 0x04 && e[22] == 0xa0 && e[37] == 0xaf);    // root: 622 bytes on
    CHECK (e[38] == 0x72 && e[39] == 0x58 && e[43] == 0x02 && std::memcmp (e.data() + 44, "Hedron", 7) == 0);   // framing: 600
    CHECK (e[108] == 100 && e[111] == 200 && e[113] == 0 && e[114] == 7);
    CHECK (e[115] == 0x72 && e[116] == 0x0b && e[117] == 0x02 && e[118] == 0xa1 && e[122] == 0x01);   // DMP: 523
    CHECK (e[123] == 0x02 && e[124] == 0x01 && e[125] == 0 && e[126] == 0 && e[127] == 7 && e[637] == (uint8_t) (511 * 7));
    CHECK (netdmx::multicastGroup (1) == "239.255.0.1" && netdmx::multicastGroup (0x0203) == "239.255.2.3");

    // what's typed as the address
    CHECK (netdmx::validAddress ("") && netdmx::validAddress ("2.0.0.10") && ! netdmx::validAddress ("2.0.0") && ! netdmx::validAddress ("x32.local")
           && ! netdmx::validAddress ("1.2.3.256"));
    CHECK (netdmx::addressFromText (netdmx::everyoneLabel (OutputMode::ArtNet)).isEmpty() && netdmx::addressFromText (" 10.0.0.5 ") == "10.0.0.5");

    // the show keeps the mode and the universes
    Show show = Show::demoRig();
    show.output.mode = OutputMode::Sacn;
    show.output.deviceName = "10.0.0.5";
    show.output.sacnUniverse = 12;
    show.output.artNetUniverse = 3;
    Show loaded;
    juce::String error;
    CHECK (Show::fromVar (show.toVar(), loaded, error));
    CHECK (loaded.output.mode == OutputMode::Sacn && loaded.output.deviceName == "10.0.0.5" && loaded.output.sacnUniverse == 12 && loaded.output.artNetUniverse == 3);

    // sent for real, to a receiver on this computer: both protocols, the second universe only when asked
    for (auto mode : { OutputMode::ArtNet, OutputMode::Sacn })
    {
        juce::DatagramSocket rx (false);
        CHECK (rx.bindToPort (0, "127.0.0.1"));
        NetDmxSender tx;
        tx.portOverride = rx.getBoundPort();
        OutputSettings os;
        os.mode = mode;
        os.deviceName = "127.0.0.1";
        os.artNetUniverse = 4;
        os.sacnUniverse = 4;
        juce::String err;
        CHECK (tx.open (os, err));
        DmxFrame frame {};
        frame[0] = 255; frame[511] = 17; frame[512] = 99;
        CHECK (tx.send (frame, true, err));
        std::vector<uint8_t> got[2];
        for (auto& g : got)
        {
            g.resize (1024);
            CHECK (rx.waitUntilReady (true, 2000) == 1);
            const int n = rx.read (g.data(), (int) g.size(), false);
            g.resize ((size_t) juce::jmax (0, n));
        }
        if (mode == OutputMode::ArtNet)
        {
            CHECK (got[0].size() == 530 && got[0][14] == 4 && got[0][18] == 255 && got[0][18 + 511] == 17);
            CHECK (got[1].size() == 530 && got[1][14] == 5 && got[1][18] == 99);
            CHECK (tx.describe() == "Art-Net to 127.0.0.1, universe 4");
        }
        else
        {
            CHECK (got[0].size() == 638 && got[0][114] == 4 && got[0][126] == 255 && got[0][637] == 17);
            CHECK (got[1].size() == 638 && got[1][114] == 5 && got[1][126] == 99);
            CHECK (tx.describe() == "sACN to 127.0.0.1, universe 4");
        }
        // one universe: one packet
        CHECK (tx.send (frame, false, err));
        std::vector<uint8_t> one (1024);
        CHECK (rx.waitUntilReady (true, 2000) == 1 && rx.read (one.data(), 1024, false) > 0);
        CHECK (rx.waitUntilReady (true, 150) == 0);
    }

    // the Enttec DMX USB Pro's messages: label 6 with the start code and 512 channels; a reply found in what came back
    {
        const auto m = usbpro::dmxMessage (ch.data());
        CHECK (m.size() == 518 && m[0] == 0x7e && m[1] == 6 && m[2] == 0x01 && m[3] == 0x02 && m[4] == 0 && m[5] == 0 && m[6] == 7
               && m[516] == (uint8_t) (511 * 7) && m[517] == 0xe7);
        const uint8_t none[2] = { 0, 0 };
        const auto ask = usbpro::message (usbpro::kGetParameters, none, 2);
        CHECK (ask == (std::vector<uint8_t> { 0x7e, 3, 2, 0, 0, 0, 0xe7 }));
        // (noise first, then the Pro's answer: firmware 1.44 low byte first, break, mark after break, rate)
        const std::vector<uint8_t> back { 0x00, 0x7e, 0x09, 0x7e, 3, 5, 0, 44, 1, 9, 1, 40, 0xe7 };
        std::vector<uint8_t> data;
        CHECK (usbpro::findReply (back, 3, data) && data == (std::vector<uint8_t> { 44, 1, 9, 1, 40 }));
        CHECK (! usbpro::findReply ({ 0x7e, 3, 5, 0, 44, 1 }, 3, data));   // cut off
        CHECK (! usbpro::findReply (back, 10, data));
    }

    // an address that isn't one is refused
    NetDmxSender bad;
    OutputSettings os;
    os.mode = OutputMode::ArtNet;
    os.deviceName = "x32.local";
    juce::String err;
    CHECK (! bad.open (os, err) && err.contains ("isn't an address"));
}

static void testTwoUniverses()
{
    // a mirrored rig: the same par at address 1 on both cable runs
    Show s;
    s.fixtures.push_back ({ "Par L", 1, 1 });
    s.fixtures.push_back ({ "Par R", 1, 1 });
    s.fixtures[1].universe = 2;
    CHECK (s.fixtures[0].firstChannel() == 0 && s.fixtures[1].firstChannel() == 512);
    CHECK (s.patchProblems().isEmpty());                 // same address, different universe: no clash
    CHECK (s.nextFreeAddress (2) == 1 + s.types[1].numChannels() && s.fixtures[1].addressText() == "2/1");

    ChannelMask intensity, patched;
    s.buildMasks (intensity, patched);
    CHECK (patched[0] && patched[512] && ! patched[3] && ! patched[515]);

    // the engine computes universe 2 too
    s.presets[0].values[512] = 200;
    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.01;
    e.compute (s, intensity, 1.0f, false, c, f);
    CHECK (f[512] == 200 && f[0] == 0);

    // MIDI: universe 2 either carries on counting or starts on its own channel
    OutputSettings os;
    os.baseChannel = 1;
    juce::MidiMessage m;
    CHECK (MidiDmxEncoder::messageFor (os, 512, 50, m) && m.getChannel() == 5 && m.getNoteNumber() == 0);
    os.baseChannel = 16;
    os.universe2Channel = 14;
    CHECK (MidiDmxEncoder::messageFor (os, 512, 50, m) && m.getChannel() == 14 && m.getNoteNumber() == 0);
    CHECK (MidiDmxEncoder::messageFor (os, 8, 50, m) && m.getChannel() == 16 && m.getNoteNumber() == 8);
    s.output = os;

    // saved and loaded
    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (s.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (back.fixtures[1].universe == 2 && back.fixtures[1].address == 1 && back.output.universe2Channel == 14);
    CHECK (back.presets[0].values[512] == 200);

    // the box setup Hedron writes covers both universes
    auto setup = MidiDmxEncoder::makeBoxSetup (s, os);
    OutputSettings again;
    auto imp = MidiDmxEncoder::importBoxSetup (setup, again);
    CHECK (imp.mapped == 2 * s.types[1].numChannels());
    CHECK (again.boxMessageFor (512) == ((0x90 | 13) << 8 | 0));
    CHECK (! setup.rows[0].isEmpty() && ! setup.rows[512].isEmpty() && setup.rows[512].dmx == 512);   // row = DMX channel, like the DoReMiDi software
}

static juce::MouseEvent mouseAt (juce::Component& c, float x, bool shift, bool dragged)
{
    const auto now = juce::Time::getCurrentTime();
    const juce::ModifierKeys mods (juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0));
    return { juce::Desktop::getInstance().getMainMouseSource(), { x, 10.0f }, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
             &c, &c, now, { x, 10.0f }, now, 1, dragged };
}

static void testFineSlider()
{
    juce::ScopedJuceInitialiser_GUI gui;
    sl::ui::FineSlider s;
    s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (0, 255, 1);
    s.setBounds (0, 0, 256, 20);
    s.setValue (100);
    const double p100 = s.getPositionOfValue (100);

    // Shift-drag from anywhere: no jump, a tenth of the speed
    s.mouseDown (mouseAt (s, 30, true, false));
    s.mouseDrag (mouseAt (s, 130, true, true));
    CHECK (std::abs (s.getValue() - 110) <= 1);
    // let go of Shift mid-drag: carries on at full speed from there, no jump
    const double before = s.getValue();
    s.mouseDrag (mouseAt (s, 130, false, true));
    CHECK (s.getValue() == before);
    s.mouseDrag (mouseAt (s, 150, false, true));
    CHECK (std::abs (s.getValue() - (before + 20)) <= 1);
    s.mouseUp (mouseAt (s, 150, false, true));

    // a plain drag still follows the mouse
    s.mouseDown (mouseAt (s, (float) p100, false, false));
    s.mouseDrag (mouseAt (s, (float) p100 + 50, false, true));
    CHECK (std::abs (s.getValue() - 150) <= 1);
    s.mouseUp (mouseAt (s, (float) p100 + 50, false, true));

    // arrow keys: one step, Shift ten
    s.setValue (100);
    s.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
    CHECK (s.getValue() == 101);
    s.keyPressed (juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier, 0));
    CHECK (s.getValue() == 91);

    // wheel: an even step per notch, one with Shift
    juce::MouseWheelDetails notch {};
    notch.deltaY = 0.1f;
    s.mouseWheelMove (mouseAt (s, 50, false, false).withNewPosition (juce::Point<float> (50, 10)), notch);
    CHECK (s.getValue() == 96);
    s.mouseWheelMove (mouseAt (s, 50, true, false), notch);
    CHECK (s.getValue() == 97);
}

static void testBumpFlash()
{
    auto show = makeShow();             // Par A: RGB at 1-3, Par B: dim+RGB at 10-13
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    show.presets[0].values[0] = 40;     // look underneath: Par A dark red, Par B red at dimmer 20
    show.presets[0].values[9] = 20;
    show.presets[0].values[10] = 255;
    for (int c = 0; c < 16; ++c) show.presets[6].values[(size_t) c] = 255;   // flash look: white, full
    show.flashes[4] = { "Kick", 6, { 0, 1 }, false, true };

    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.01;
    e.setFlash (4, true);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 255 && f[10] == 255 && f[11] == 0 && f[12] == 0);   // Par B: full, still red
    CHECK (f[0] == 255 && f[1] == 0 && f[2] == 0);                     // Par A (no dimmer): red pushed to full
    e.setFlash (4, false);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 20 && f[0] == 40);

    // nothing on underneath: the pad's own look (white) instead of nothing
    {
        auto dark = show;
        for (int ch = 0; ch < 16; ++ch) dark.presets[0].values[(size_t) ch] = 0;
        Engine d;
        DmxFrame g {};
        d.setFlash (4, true);
        d.compute (dark, intensity, 1.0f, false, c, g);
        CHECK (g[0] == 255 && g[1] == 255 && g[2] == 255);                 // Par A (no dimmer) white
        CHECK (g[9] == 255 && g[10] == 0 && g[11] == 0);                   // Par B: its dimmer up, nothing lit to show
    }
    // already at full: halfway to the pad's white (a whiter hit) instead of nothing
    {
        auto full = show;
        full.presets[0].values[0] = 255;
        full.presets[0].values[9] = 255;
        Engine d;
        DmxFrame g {};
        d.setFlash (4, true);
        d.compute (full, intensity, 1.0f, false, c, g);
        CHECK (g[0] == 255 && g[1] > 100 && g[1] < 160);                   // Par A (no dimmer) red to pink-white
        CHECK (g[9] == 255 && g[10] == 255 && g[11] == 0);                 // Par B: stays the red it is
    }

    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err) && back.flashes[4].bump && ! back.flashes[2].bump);
}

static void testFlashRelease()
{
    auto show = makeShow();
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    show.presets[0].values[9] = 0;                      // Par B dark underneath
    show.presets[6].values[9] = 200;                    // flash: Par B dimmer 200
    show.flashes[1] = { "Hit", 6, { 1 }, false, true, 2.0f };   // bump, fades out over 2 beats
    show.midiIn.followHost = false;
    show.midiIn.freeBpm = 60.0f;                        // 1 beat = 1 second

    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.0;
    e.setFlash (1, true);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 200);
    e.setFlash (1, false);
    e.compute (show, intensity, 1.0f, false, c, f);     // just let go: still full
    CHECK (f[9] == 200);
    c.dtSeconds = 1.0;
    e.compute (show, intensity, 1.0f, false, c, f);     // one beat later: half way down
    CHECK (f[9] == 100);
    e.compute (show, intensity, 1.0f, false, c, f);     // two beats: gone
    CHECK (f[9] == 0);
    e.setFlash (1, true);                               // hit again: straight back to full
    c.dtSeconds = 0.0;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 200);

    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err) && std::abs (back.flashes[1].releaseBeats - 2.0f) < 0.001f);
}


static void testLayeredHeadPads()
{
    // a moving head (12 ch at 20) and a par (dim+RGB at 10): position, colour and gobo pads stack
    auto show = makeShow();
    int headType = -1;
    for (int i = 0; i < (int) show.types.size(); ++i)
        if (show.types[(size_t) i].channels.size() >= 10 && show.types[(size_t) i].channels[0] == ChannelKind::Pan) headType = i;
    CHECK (headType >= 0);
    if (headType < 0) return;
    show.fixtures.push_back ({ "Head", headType, 20 });
    const auto& kinds = show.types[(size_t) headType].channels;
    auto ch = [&] (ChannelKind k) { for (int i = 0; i < (int) kinds.size(); ++i) if (kinds[(size_t) i] == k) return 19 + i; return -1; };
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    show.presets[10].values[(size_t) ch (ChannelKind::Pan)] = 90;          // "cross": pan/tilt, dark otherwise
    show.presets[10].values[(size_t) ch (ChannelKind::Tilt)] = 150;
    show.presets[11].values[(size_t) ch (ChannelKind::Dimmer)] = 255;      // "red": dimmer + wheel, pan/tilt 0
    show.presets[11].values[(size_t) ch (ChannelKind::ColorWheel)] = 14;
    show.presets[12].values[(size_t) ch (ChannelKind::Gobo)] = 30;         // "gobo star"
    show.flashes[40] = { "Cross", 10, { 2 } };
    show.flashes[40].part = FlashPart::Position;
    show.flashes[41] = { "Red", 11, { 2 } };
    show.flashes[41].part = FlashPart::Look;
    show.flashes[42] = { "Star", 12, { 2 } };
    show.flashes[42].part = FlashPart::Beam;

    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.01;
    for (int i : { 40, 41, 42 }) e.setFlash (i, true);
    CHECK (e.isFlashOn (42) && ! e.isFlashOn (39));
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[(size_t) ch (ChannelKind::Pan)] == 90 && f[(size_t) ch (ChannelKind::Tilt)] == 150);   // position from "Cross"
    CHECK (f[(size_t) ch (ChannelKind::Dimmer)] == 255 && f[(size_t) ch (ChannelKind::ColorWheel)] == 14);   // colour from "Red"
    CHECK (f[(size_t) ch (ChannelKind::Gobo)] == 30);                     // gobo from "Star"

    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err) && back.flashes[40].part == FlashPart::Position
           && back.flashes[41].part == FlashPart::Look && back.flashes[42].part == FlashPart::Beam && back.flashes[2].part == FlashPart::All);
}

static void testTimelineLanes()
{
    // what the Timeline tab draws from the items on Hedron's track
    auto show = makeShow();
    show.midiIn.firstNote = 10;
    show.midiIn.flashFirstNote = 80;
    show.midiIn.songCC = 23;
    show.songs = { { "Blutmond", { { "A", 5 }, { "B", 6 }, { "C", 7 } } }, { "MAGA Quark", { { "Dark", 6 }, { "Red", 5 } } } };
    show.flashes[0] = { "Blinder", 8, { 0, 1 } };

    // look 5: Par B (dimmer + RGB) full red; look 6 dark
    const auto& parB = show.types[(size_t) show.fixtures[1].typeIndex];
    const int base = show.fixtures[1].firstChannel();
    show.presets[5].values[(size_t) (base + parB.indexOfKind (ChannelKind::Dimmer))] = 255;
    show.presets[5].values[(size_t) (base + parB.indexOfKind (ChannelKind::Red))] = 255;

    TimelineData d;
    TimelineItem a;
    a.name = "Hedron parts - Something else";    // the song CC wins over the name
    a.start = 10; a.end = 50;
    a.ccs = { { 10.0, 23, 0 } };
    a.notes = { { 10, 10.1, 10 }, { 20, 20.1, 12 }, { 30, 30.1, 11 }, { 40, 40.1, 19 },
                { 12, 12.1, 80 }, { 15, 15.5, 81 }, { 16, 16.1, 5 } };
    TimelineItem b;
    b.name = "Hedron parts - MAGA Quark";
    b.start = 60; b.end = 80;
    b.notes = { { 60, 60.1, 10 }, { 60, 60.1, 11 } };   // two part notes at once: the later one wins
    d.items = { a, b };

    const auto lanes = buildLanes (d, show);
    CHECK (lanes.itemSong.size() == 2 && lanes.itemSong[0] == 0 && lanes.itemSong[1] == 1);
    CHECK (songOfItem (b, show) == 1);
    CHECK (lanes.parts.size() == 5);
    if (lanes.parts.size() == 5)
    {
        CHECK (lanes.parts[0].part == 0 && lanes.parts[0].label == "A" && lanes.parts[0].start == 10 && lanes.parts[0].end == 20);
        CHECK (lanes.parts[1].part == 2 && lanes.parts[1].label == "C" && lanes.parts[1].end == 30);
        CHECK (lanes.parts[2].part == 1 && lanes.parts[2].preset == 6);
        CHECK (lanes.parts[3].part == -1 && lanes.parts[3].label.contains ("not in the song") && lanes.parts[3].end == 50);
        CHECK (lanes.parts[4].song == 1 && lanes.parts[4].part == 1 && lanes.parts[4].label == "Red" && lanes.parts[4].end == 80);
    }
    CHECK (lanes.hits.size() == 2 && lanes.hits[0].pad == 0 && lanes.hits[1].pad == 1 && lanes.hits[1].end == 15.5);
    CHECK (lanes.hitsPerPad[0] == 1 && lanes.hitsPerPad[1] == 1 && lanes.hitsPerPad[2] == 0);
    CHECK (lanes.otherNotes == 1);

    const auto red = lookColour (show, 5);
    CHECK (red.getFloatRed() > 0.9f && red.getFloatGreen() < 0.1f && red.getFloatBlue() < 0.1f);
    CHECK (lookColour (show, 6).isTransparent());
    CHECK (lookColour (show, 5, { 0 }).isTransparent());   // Par A isn't in look 5
    // a strobe: the dimmer sits at 0 and a square wave takes it up; it counts as lit
    show.presets[9].values[(size_t) (base + parB.indexOfKind (ChannelKind::Blue))] = 255;
    show.presets[9].fx[(size_t) (base + parB.indexOfKind (ChannelKind::Dimmer))] = { FxShape::Square, 255, 0.25f, 0.0f };
    CHECK (lookColour (show, 9).getFloatBlue() > 0.9f);

    std::vector<GridLine> grid = { { 0.0, 1, 0 }, { 0.5, 1, 1 }, { 1.0, 1, 2 }, { 1.5, 1, 3 }, { 2.0, 2, 0 } };
    CHECK (barBeatText (grid, 0.7) == "1.2" && barBeatText (grid, 2.1) == "2.1" && barBeatText (grid, -1.0) == "0");

    // grid sizes: 4/4 at 120 bpm (a beat = 0.5 s)
    CHECK (gridLinesBetween (grid, -1.0, 0.0, 2.0) == std::vector<double> ({ 0.0, 2.0 }));                 // bars
    CHECK (gridLinesBetween (grid, 2.0, 0.0, 1.9) == std::vector<double> ({ 0.0, 1.0 }));                  // half notes
    CHECK (gridLinesBetween (grid, 0.5, 0.0, 0.9).size() == 4);                                           // eighths
    CHECK (gridLinesBetween (grid, 1.0 / 3.0, 0.0, 0.99).size() == 6);                                    // eighth triplets
    CHECK (std::abs (snapToGrid (grid, 0.25, 0.3) - 0.25) < 1.0e-9 && std::abs (snapToGrid (grid, 1.0, 0.8) - 1.0) < 1.0e-9);

    // editing: paint a stroke of eighths over 0.3..1.1 s on pad 2, where pad 2 already has a hit at 0.5
    std::vector<PadHit> existing = { { 0.5, 0.6, 2 }, { 0.75, 0.8, 3 } };
    const auto painted = paintStroke (grid, 0.5, 0.3, 1.1, 82, existing, 2);
    // eighths = every 0.25 s: from 0.25 (the line before the stroke) to 1.0, minus the taken 0.5
    CHECK (painted.size() == 3);
    if (painted.size() == 3)
        CHECK (std::abs (painted[0].start - 0.25) < 1.0e-9 && std::abs (painted[1].start - 0.75) < 1.0e-9
               && std::abs (painted[2].start - 1.0) < 1.0e-9 && std::abs (painted[0].end - 0.375) < 1.0e-9 && painted[0].pitch == 82);
    CHECK (std::abs (nextGridLine (grid, 1.0, 0.5) - 1.0) < 1.0e-9 && std::abs (nextGridLine (grid, -1.0, 0.1) - 2.0) < 1.0e-9);
    CHECK (std::abs (barAtOrBefore (grid, 1.7)) < 1.0e-9 && std::abs (barAfter (grid, 1.7) - 2.0) < 1.0e-9);

    const auto moved = moveHits ({ { 0.5, 0.6, 2 } }, 0.25, -1, 80);
    CHECK (moved.remove.size() == 1 && std::abs (moved.remove[0].start - 0.5) < 1.0e-9 && std::abs (moved.remove[0].end - 0.6) < 1.0e-9 && moved.remove[0].pitch == 82);
    CHECK (moved.add.size() == 1 && std::abs (moved.add[0].start - 0.75) < 1.0e-9 && moved.add[0].pitch == 81);
    CHECK (moveHits ({ { 0.5, 0.6, 0 } }, 0.0, -3, 80).add[0].pitch == 80);           // can't go above pad 1
    const auto copied = copyHits ({ { 0.5, 0.6, 2 } }, 2.0, 80);
    CHECK (copied.remove.empty() && copied.add.size() == 1 && std::abs (copied.add[0].end - 2.6) < 1.0e-9);
}

static void testPadGroups()
{
    // the timeline's pad sections, from the lights' names
    CHECK (fixtureGroupName ("Drum L") == "Drum" && fixtureGroupName ("Moving head R") == "Moving head");
    CHECK (fixtureGroupName ("Par 2") == "Par" && fixtureGroupName ("Ignition") == "Ignition" && fixtureGroupName ("L") == "L");

    Show show;
    show.fixtures = { { "Drum L", 1, 1 }, { "Drum R", 1, 8 }, { "Bar L", 1, 15 }, { "Bar R", 1, 22 }, { "Ignition", 1, 29 } };
    for (auto& f : show.flashes) f = {};
    show.flashes[0] = { "Blinder", 5, { 0, 1, 2, 3, 4 } };
    show.flashes[1] = { "Bar L white", 6, { 2 } };
    show.flashes[2] = { "Drum L white", 6, { 0 } };
    show.flashes[3] = { "Drums white", 6, { 0, 1 } };
    show.flashes[4] = { "Drums + bars", 6, { 0, 2 } };
    show.flashes[5] = { "Ignition", 6, { 4 } };
    show.flashes[6] = { "Empty", -1, { 4 } };
    const auto groups = padGroups (show);
    CHECK (groups.size() == 5);
    if (groups.size() == 5)
    {
        CHECK (groups[0].name == "All lights" && groups[0].pads == std::vector<int> ({ 0 }));
        CHECK (groups[1].name == "Drum" && groups[1].pads == std::vector<int> ({ 2, 3 }));
        CHECK (groups[2].name == "Drum + Bar" && groups[2].pads == std::vector<int> ({ 4 }));
        CHECK (groups[3].name == "Bar" && groups[3].pads == std::vector<int> ({ 1 }));
        CHECK (groups[4].name == "Ignition" && groups[4].pads == std::vector<int> ({ 5 }));
    }
}

static void testPartChanges()
{
    TimelineItem item;
    item.start = 10.0; item.end = 50.0;
    item.notes = { { 20.0, 20.05, 2 }, { 20.0, 20.5, 81 } };
    item.ccs = { { 20.0, 23, 4, 0xB0 }, { 20.0, 4, 0, 0xC0 }, { 30.0, 23, 4, 0xB0 } };
    std::vector<TimelineMarker> markers = { { 20.02, 20.02, false, 7, "Chorus" }, { 10.0, 50.0, true, 3, "Song" } };

    const auto moved = movePartChange (item, markers, 20.0, 22.0, 2);
    CHECK (moved.remove.size() == 1 && moved.remove[0].pitch == 2 && std::abs (moved.remove[0].end - 20.05) < 1.0e-9);
    CHECK (moved.add.size() == 1 && std::abs (moved.add[0].start - 22.0) < 1.0e-9 && std::abs (moved.add[0].end - 22.05) < 1.0e-9);
    CHECK (moved.removeEvents.size() == 2 && moved.addEvents.size() == 2 && std::abs (moved.addEvents[0].time - 22.0) < 1.0e-9);
    CHECK (moved.markers.size() == 1 && moved.markers[0].number == 7 && std::abs (moved.markers[0].to - 22.02) < 1.0e-9);

    const auto back = moved.inverse();
    CHECK (back.add.size() == 1 && std::abs (back.add[0].start - 20.0) < 1.0e-9 && back.removeEvents.size() == 2
           && back.markers.size() == 1 && std::abs (back.markers[0].to - 20.02) < 1.0e-9);

    const auto added = addPartChange (25.0, 5, 4, 23);
    CHECK (added.add.size() == 1 && added.add[0].pitch == 5 && added.addEvents.size() == 2);
    const auto removed = removePartChange (item, 20.0, 2);
    CHECK (removed.remove.size() == 1 && removed.removeEvents.size() == 2 && removed.add.empty());
    const auto swapped = swapPartNote (item, 20.0, 2, 3);
    CHECK (swapped.remove[0].pitch == 2 && swapped.add[0].pitch == 3 && std::abs (swapped.add[0].end - 20.05) < 1.0e-9);

    // renaming a marker: it stays put, keeps its colour, and undo gives the old name back (a move keeps the name)
    markers[0].colour = 0x1ff0000;
    EditPlan rename;
    rename.markers.push_back (renameMarker (markers[0], "Chorus 4 blue"));
    CHECK (rename.markers[0].name == "Chorus 4 blue" && rename.markers[0].colour == 0x1ff0000
           && std::abs (rename.markers[0].to - 20.02) < 1.0e-9 && std::abs (rename.markers[0].from - 20.02) < 1.0e-9);
    const auto unrename = rename.inverse();
    CHECK (unrename.markers[0].name == "Chorus" && unrename.markers[0].renamed && unrename.markers[0].fromName == "Chorus 4 blue");
    CHECK (unrename.inverse().markers[0].name == "Chorus 4 blue");
    CHECK (back.markers[0].name == "Chorus" && ! back.markers[0].renamed);
}

static void testNoteSpeeds()
{
    // speeds in note velocities: 1-6 are the speeds, everything else plays normally (live pads stay normal)
    for (float sp : noteSpeeds())
        CHECK (std::abs (speedForVelocity (velocityForSpeed (sp)) - sp) < 1.0e-4f);
    CHECK (velocityForSpeed (1.0f) == kNormalVelocity && speedForVelocity (100) == 1.0f && speedForVelocity (127) == 1.0f
           && speedForVelocity (0) == 1.0f && speedForVelocity (5) == 2.0f);
    CHECK (speedLabel (2.0f) == "2x" && speedLabel (0.5f) == "1/2x" && speedLabel (1.0f).isEmpty() && speedLabel (1.5f) == "1.5x");
    CHECK (noteValueName (0.25) == "1/16" && noteValueName (1.0 / 3.0) == "1/8T" && noteValueName (0.75) == "1/8." && noteValueName (1.0) == "1/4");

    // a note's speed changed: the same note with another velocity, and back with undo
    TimelineItem item;
    item.start = 0.0; item.end = 10.0;
    item.notes = { { 2.0, 2.25, 97, false, kNormalVelocity } };
    const auto plan = setNoteVelocity (item, 2.0, 97, velocityForSpeed (2.0f));
    CHECK (plan.remove.size() == 1 && plan.add.size() == 1 && plan.add[0].velocity == 5 && std::abs (plan.add[0].end - 2.25) < 1.0e-9);
    const auto back = plan.inverse();
    CHECK (back.add.size() == 1 && back.add[0].velocity == kNormalVelocity);

    // moving a hit keeps its speed
    const std::vector<PadHit> hits = { { 1.0, 1.1, 2, 0, false, 3 } };
    const auto moved = moveHits (hits, 0.5, 0, 96);
    CHECK (moved.add.size() == 1 && moved.add[0].velocity == 3 && moved.remove[0].velocity == 3);
}

static void testHouseLight()
{
    // with a dimmer: the dimmer stays, the colours go warm white, strobe off
    FixtureType dim;
    dim.channels = { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Strobe };
    float a[] = { 128.0f, 0.0f, 0.0f, 255.0f, 0.0f, 200.0f };   // the show wants a blue strobe at half
    applyHouseLight (dim, a);
    CHECK (a[0] == 128.0f && a[4] == 255.0f && a[1] > a[2] && a[2] > a[3] && a[5] == 0.0f);
    // without one: the brightest colour sets the level of the warm white
    FixtureType rgb;
    rgb.channels = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue };
    float b[] = { 0.0f, 0.0f, 102.0f };   // a 40 % blue
    applyHouseLight (rgb, b);
    CHECK (std::abs (b[0] - 102.0f) < 0.01f && b[1] > b[2] && b[2] > 0.0f && b[1] < b[0]);
    float off[] = { 0.0f, 0.0f, 0.0f };
    applyHouseLight (rgb, off);
    CHECK (off[0] == 0.0f && off[1] == 0.0f && off[2] == 0.0f);
}

static void testWorkLight()
{
    // the rehearsal lights: every light a full warm white, the Ignition a pure white, moving heads dark
    Show sh;
    FixtureType rgbw;  rgbw.name = "RGBW Par 14x4in1 (8ch)";
    rgbw.channels = { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Strobe, ChannelKind::Program, ChannelKind::Speed };
    FixtureType ign;   ign.name = "Ignition Mini Studio PAR One (7ch)";
    ign.channels = { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Strobe, ChannelKind::Program };
    FixtureType bar;   bar.name = "LED pixel bar (5ch)";
    bar.channels = { ChannelKind::Dimmer, ChannelKind::Strobe, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue };
    FixtureType head;  head.name = "Moving head spot (12ch)";
    head.channels = { ChannelKind::Pan, ChannelKind::PanFine, ChannelKind::Tilt, ChannelKind::TiltFine, ChannelKind::Speed, ChannelKind::Dimmer, ChannelKind::Strobe, ChannelKind::ColorWheel };
    sh.types = { rgbw, ign, bar, head };
    auto add = [&sh] (const char* name, int type, int address) { Fixture f; f.name = name; f.typeIndex = type; f.address = address; sh.fixtures.push_back (f); };
    add ("RGBW Par L", 0, 1);
    add ("Ignition", 1, 9);
    add ("Bar L", 2, 17);
    add ("Head L", 3, 25);
    DmxFrame out {};
    out.fill (77);   // what the show had
    applyWorkLight (sh, out);
    // RGBW: full dimmer, white full, warmed by red over green, no blue; strobe, program and speed off
    CHECK (out[0] == 255 && out[4] == 255 && out[1] > out[2] && out[3] == 0 && out[5] == 0 && out[6] == 0 && out[7] == 0);
    // the Ignition: pure white (everything full), strobe and program off
    CHECK (out[8] == 255 && out[9] == 255 && out[10] == 255 && out[11] == 255 && out[12] == 255 && out[13] == 0 && out[14] == 0);
    // a bar without white: warm white from its colours
    CHECK (out[16] == 255 && out[17] == 0 && out[18] == 255 && out[19] > out[20] && out[20] > 0);
    // a moving head: dark where it points (pan, tilt and the wheel as they were)
    CHECK (out[24] == 77 && out[26] == 77 && out[29] == 0 && out[30] == 0 && out[31] == 77);
}

static void testRigAwareLibrary()
{
    juce::var root;
    CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show band;
    juce::String err;
    CHECK (Show::fromVar (root, band, err));
    band.songs.clear();   // a new show: no songs hold on to looks
    band.rebuildFactoryLooks();
    const auto fullPresets = band.presets;
    const auto fullPads = band.flashes;

    // the band's own rig: nothing changes
    {
        auto again = band;
        again.rebuildFactoryLooks();
        bool same = true;
        for (int i = 0; i < kNumPresets; ++i) same = same && samePreset (again.presets[(size_t) i], fullPresets[(size_t) i]);
        CHECK (same);
    }

    // a rig: the band show's library and pads on other lights
    auto rig = [&band] (std::vector<std::pair<juce::String, std::array<float, 2>>> lights, std::vector<FixtureRole> roles, std::vector<int> types)
    {
        Show s = band;
        FixtureType rgbw;
        rgbw.name = "RGBW Par (4ch)";
        rgbw.channels = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White };
        s.types.push_back (rgbw);
        s.fixtures.clear();
        int address = 1;
        for (size_t i = 0; i < lights.size(); ++i)
        {
            Fixture f;
            f.name = lights[i].first;
            f.typeIndex = types[i] < 0 ? (int) s.types.size() - 1 : types[i];
            f.address = address;
            address += s.types[(size_t) f.typeIndex].numChannels();
            f.x = lights[i].second[0];
            f.y = lights[i].second[1];
            f.role = roles[i];
            s.fixtures.push_back (f);
        }
        s.rebuildFactoryLooks();
        return s;
    };
    auto report = [] (const char* what, const Show& s, int maxShown)
    {
        // every look that's meant to light does, no two of the looks that lost lights look the same, every pad has lights
        int dark = 0, changed = 0, shown = 0, padsMoved = 0, padsWithout = 0;
        std::map<std::string, int> seen;
        int copies = 0;
        juce::StringArray newNames;
        for (const auto& spec : s.lookSpecs)
        {
            const auto& p = s.presets[(size_t) spec.index];
            if (! spec.ops.empty() && ! lightsSomething (s, p)) ++dark;
            std::string key (reinterpret_cast<const char*> (p.values.data()), p.values.size());
            for (size_t c = 0; c < p.fx.size(); ++c)
                if (p.fx[c].shape != FxShape::None) key += std::to_string (c) + "/" + std::to_string ((int) p.fx[c].shape) + "/" + std::to_string (p.fx[c].high)
                                                            + "/" + std::to_string (juce::roundToInt (p.fx[c].rate * 100)) + "/" + std::to_string (juce::roundToInt (p.fx[c].phase * 100));
            if (seen.count (key) && spec.name != "Blackout") ++copies;   // White and Blinder are the same on purpose
            seen[key] = spec.index;
            if (p.name != spec.name) { ++changed; if (shown++ < maxShown) newNames.add (spec.name + " -> " + p.name); }
        }
        for (const auto& f : s.flashes)
        {
            if (f.isEmpty() || f.selectors.empty()) continue;
            if (f.fixtures.empty()) ++padsWithout;
            if (f.factoryName.isNotEmpty()) { ++padsMoved; newNames.add ("pad " + f.factoryName + " -> " + f.name); }
        }
        std::printf ("  %s: %d dark, %d looks the same as another, %d renamed or refilled, %d pads moved, %d pads without lights\n",
                     what, dark, copies, changed, padsMoved, padsWithout);
        for (const auto& n : newNames) std::printf ("      %s\n", n.toRawUTF8());
        return std::array<int, 3> { dark, copies, padsWithout };
    };

    using R = FixtureRole;
    // the 6 lights: 4 RGBW pars (2 behind the drums), 2 pixel bars, no heads, no Ignition
    auto six = rig ({ { "RGBW Par 1", { 0.17f, 0.77f } }, { "RGBW Par 2", { 0.84f, 0.76f } }, { "RGBW Par 3", { 0.07f, 0.15f } },
                      { "RGBW Par 4", { 0.9f, 0.15f } }, { "LED pixel bar 1", { 0.06f, 0.84f } }, { "LED pixel bar 2", { 0.97f, 0.84f } } },
                    { R::Back, R::Back, R::Auto, R::Auto, R::Auto, R::Auto }, { -1, -1, -1, -1, 5, 5 });
    auto r6 = report ("6 lights", six, 40);
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto again = six;
        for (int i = 0; i < 5; ++i) again.rebuildFactoryLooks();
        std::printf ("  rebuilding the library for 6 lights: %.1f ms\n", (juce::Time::getMillisecondCounterHiRes() - t0) / 5.0);
    }
    CHECK (r6[0] == 0 && r6[2] == 0);
    auto bars = rig ({ { "Bar L", { 0.2f, 0.6f } }, { "Bar R", { 0.8f, 0.6f } } }, { R::Bar, R::Bar }, { 5, 5 });
    auto rb = report ("2 bars", bars, 0);
    CHECK (rb[0] == 0 && rb[2] == 0);
    auto pars = rig ({ { "Par L", { 0.3f, 0.4f } }, { "Par R", { 0.7f, 0.4f } } }, { R::Auto, R::Auto }, { 1, 1 });
    auto rp = report ("2 RGB pars", pars, 0);
    CHECK (rp[0] == 0 && rp[2] == 0);
    auto noHeads = band;
    noHeads.fixtures.erase (noHeads.fixtures.begin() + 7, noHeads.fixtures.end());
    noHeads.rebuildFactoryLooks();
    auto rn = report ("band rig without heads", noHeads, 0);
    CHECK (rn[0] == 0 && rn[2] == 0);

    // saved and loaded: the fitted looks still follow the rig (they don't count as edited by hand)
    {
        Show loaded;
        juce::String e;
        CHECK (Show::fromVar (six.toVar(), loaded, e));
        CHECK (loaded.lookSpecs.size() == six.lookSpecs.size());
        loaded.rebuildFactoryLooks();
        bool same = true;
        for (int i = 0; i < kNumPresets; ++i) same = same && samePreset (loaded.presets[(size_t) i], six.presets[(size_t) i]);
        CHECK (same);
    }

    // the same again: nothing moves; heads back: the library and pads as they were
    {
        auto again = six;
        again.rebuildFactoryLooks();
        bool same = true;
        for (int i = 0; i < kNumPresets; ++i) same = same && samePreset (again.presets[(size_t) i], six.presets[(size_t) i]);
        CHECK (same);
    }
    auto back = six;
    back.fixtures = band.fixtures;
    back.types = band.types;
    back.rebuildFactoryLooks();
    bool restored = true;
    for (int i = 0; i < kNumPresets; ++i) restored = restored && samePreset (back.presets[(size_t) i], fullPresets[(size_t) i]);
    for (size_t i = 0; i < back.flashes.size(); ++i) restored = restored && back.flashes[i].name == fullPads[i].name && back.flashes[i].factoryName.isEmpty();
    CHECK (restored);
}

/** HEDRON_FIT_FILES=a.hedron;b.hedron: what a library rebuild changes in those shows (a check, not a test). */
static void reportFitOfFiles()
{
    const auto list = juce::SystemStats::getEnvironmentVariable ("HEDRON_FIT_FILES", {});
    if (list.isEmpty()) return;
    for (const auto& path : juce::StringArray::fromTokens (list, ";", {}))
    {
        juce::var root;
        if (juce::JSON::parse (juce::File (path).loadFileAsString(), root).failed()) { std::printf ("  %s: can't read\n", path.toRawUTF8()); continue; }
        Show s;
        juce::String err;
        if (! Show::fromVar (root, s, err)) { std::printf ("  %s: %s\n", path.toRawUTF8(), err.toRawUTF8()); continue; }
        const auto before = s;
        s.rebuildFactoryLooks();
        int looks = 0, pads = 0;
        juce::StringArray what;
        for (int i = 0; i < (int) s.presets.size(); ++i)
            if (! samePreset (s.presets[(size_t) i], before.presets[(size_t) i]))
            {
                ++looks;
                what.add ("look " + juce::String (i) + ": " + before.presets[(size_t) i].name + " -> " + s.presets[(size_t) i].name);
            }
        for (size_t i = 0; i < s.flashes.size(); ++i)
            if (s.flashes[i].name != before.flashes[i].name || s.flashes[i].fixtures != before.flashes[i].fixtures)
            {
                ++pads;
                what.add ("pad " + juce::String ((int) i + 1) + ": " + before.flashes[i].name + " -> " + s.flashes[i].name);
            }
        std::printf ("  %s: %d lights, %d factory recipes, %d looks and %d pads change\n", juce::File (path).getFileName().toRawUTF8(),
                     (int) s.fixtures.size(), (int) s.lookSpecs.size(), looks, pads);
        for (int i = 0; i < what.size() && i < 60; ++i) std::printf ("      %s\n", what[i].toRawUTF8());
    }
}

static void testFollowRegions()
{
    std::vector<Song> songs;
    songs.push_back ({ "Blutmond", { { "Intro", 0 } } });
    songs.push_back ({ "Old song", { { "Verse", 1 } } });
    std::vector<TimelineMarker> markers = { { 0.0, 200.0, true, 1, "blutmond " }, { 10.0, 10.0, false, 4, "Chorus 4" },
                                            { 200.0, 400.0, true, 2, "Todgeweiht" } };
    CHECK (followRegions (songs, markers));
    // matched by name (remembered by number, neither name changes); the second region takes the second song (the
    // setlist in set order), nothing new, nothing reordered
    CHECK (songs.size() == 2 && songs[0].region == 1 && songs[0].name == "Blutmond" && songs[0].parts.size() == 1);
    CHECK (songs[1].region == 2 && songs[1].name == "Old song");
    CHECK (! followRegions (songs, markers));
    // renamed in REAPER: the song follows; a region gone: the song lets go but keeps its parts
    markers[0].name = "Blutmond (live)";
    markers.pop_back();
    CHECK (followRegions (songs, markers));
    CHECK (songs[0].name == "Blutmond (live)" && songs[1].region == -1 && songs.size() == 2);
    // a short region name for a longer song name, and a region more than there are songs: a new song
    std::vector<Song> set;
    set.push_back ({ "Whispers in the Void", {} });
    set.push_back ({ "Sturm und Drang", {} });
    std::vector<TimelineMarker> regs = { { 0.0, 100.0, true, 1, "Whispers" }, { 100.0, 200.0, true, 2, "S&D" }, { 200.0, 300.0, true, 3, "Encore" } };
    CHECK (followRegions (set, regs));
    CHECK (set.size() == 3 && set[0].region == 1 && set[0].name == "Whispers in the Void" && set[1].region == 2
           && set[1].name == "Sturm und Drang" && set[2].name == "Encore");
    // another set's songs were in the list when this set's song came (an older build): its first song was paired with
    // the region by place, and the region's own song came in last. The region's own song takes it back, the paired
    // one lets go (with its parts: a song left over, which the app's Show tab can remove)
    std::vector<Song> carried;
    carried.push_back ({ "Whispers in the Void", { { "Intro", 3 } }, 1, "Der Kaiser" });
    carried.push_back ({ "In Plain Sight", {} });
    carried.push_back ({ "Der Kaiser", {} });
    std::vector<TimelineMarker> kaiser = { { 0.0, 300.0, true, 1, "Der Kaiser" } };
    CHECK (followRegions (carried, kaiser));
    CHECK (carried[2].region == 1 && carried[2].regionName == "Der Kaiser" && carried[0].region == -1 && carried[0].parts.size() == 1
           && carried[0].name == "Whispers in the Void");
    CHECK (! followRegions (carried, kaiser));

    // the count-in: bars before the bar the audio starts in, as far back as there are bars
    std::vector<GridLine> grid;
    for (int bar = 0; bar < 8; ++bar)
        for (int beat = 0; beat < 4; ++beat)
            grid.push_back ({ bar * 2.0 + beat * 0.5, bar + 1, beat, 1.0, bar * 4.0 + beat });
    int counted = -1;
    CHECK (std::abs (barsBefore (grid, 8.0, 2, &counted) - 4.0) < 1.0e-9 && counted == 2);   // bar 5 -> bar 3
    CHECK (std::abs (barsBefore (grid, 8.7, 2, &counted) - 4.0) < 1.0e-9 && counted == 2);   // mid-bar: from its bar
    CHECK (std::abs (barsBefore (grid, 2.0, 2, &counted)) < 1.0e-9 && counted == 1);         // only one bar of room
    CHECK (std::abs (barsBefore (grid, 0.0, 2, &counted)) < 1.0e-9 && counted == 0);

    CHECK (songNameFromFile ("/Users/x/Music/My_Song.final.mp3") == "My Song.final");
    CHECK (songNameFromFile ("C:\\Audio\\Redshift.wav") == "Redshift");
    CHECK (songNameFromFile ("Untitled") == "Untitled");
}

static void testDrumHits()
{
    // a made-up drum track: kicks (60 Hz thumps), snares (noise with body) and a crash (bright noise) at known times
    const int sr = 22050;
    std::vector<float> y ((size_t) (sr * 8), 0.0f);
    juce::Random rng (7);
    auto add = [&] (double t, auto sample, double len)
    {
        const int start = (int) (t * sr);
        for (int i = 0; i < (int) (len * sr) && start + i < (int) y.size(); ++i)
            y[(size_t) (start + i)] += (float) sample (i / (double) sr);
    };
    auto kick = [] (double s) { return 0.9 * std::sin (2.0 * 3.14159265 * 60.0 * s) * std::exp (-s * 25.0); };
    auto snare = [&] (double s) { return (0.5 * (rng.nextDouble() * 2.0 - 1.0) + 0.4 * std::sin (2.0 * 3.14159265 * 220.0 * s)) * std::exp (-s * 30.0); };
    std::vector<double> kicks = { 1.0, 2.0, 3.0, 5.0 }, snares = { 1.5, 2.5, 3.5 };
    for (double t : kicks) add (t, kick, 0.3);
    for (double t : snares) add (t, snare, 0.25);
    add (4.0, [&] (double s) { return 0.6 * (rng.nextDouble() * 2.0 - 1.0) * std::exp (-s * 4.0); }, 0.9);
    add (4.0, kick, 0.3);

    const auto hits = findDrumHits (y, sr);
    const auto picks = classifyDrumHits (hits, 0.5f);
    auto found = [&] (double t, DrumKind k)
    {
        return std::any_of (picks.begin(), picks.end(), [&] (const DrumPick& p) { return p.kind == k && std::abs (p.time - t) < 0.025; });
    };
    int kicksFound = 0, snaresFound = 0;
    for (double t : kicks) kicksFound += found (t, DrumKind::Kick) ? 1 : 0;
    for (double t : snares) snaresFound += found (t, DrumKind::Snare) ? 1 : 0;
    std::printf ("  drum hits: %d found, kicks %d/4, snares %d/3, crash %s\n", (int) hits.size(), kicksFound, snaresFound,
                 found (4.0, DrumKind::Crash) ? "yes" : "no");
    CHECK (kicksFound == 4 && snaresFound == 3 && found (4.0, DrumKind::Crash));
    // nothing where nothing is
    CHECK (std::none_of (picks.begin(), picks.end(), [] (const DrumPick& p) { return p.time < 0.9 || (p.time > 5.2); }));

    // MIDI drums: General MIDI notes, soft notes left out unless asked for
    std::vector<std::vector<int>> gm;
    for (int k = 0; k < kDrumKinds; ++k) gm.push_back (defaultDrumNotes ((DrumKind) k));
    const std::vector<DrumNote> midi = { { 0.0, 36, 110 }, { 0.5, 38, 100 }, { 0.5, 42, 30 }, { 1.0, 49, 120 }, { 1.25, 45, 90 }, { 1.5, 60, 100 } };
    auto mp = drumsFromMidi (midi, gm, 0.5f);
    CHECK (mp.size() == 4 && mp[0].kind == DrumKind::Kick && mp[1].kind == DrumKind::Snare && mp[2].kind == DrumKind::Crash
           && mp[3].kind == DrumKind::Toms);
    CHECK (drumsFromMidi (midi, gm, 1.0f).size() == 5);   // the soft hi-hat too
    CHECK (parseNoteList ("35 36,  40") == std::vector<int> ({ 35, 36, 40 }) && parseNoteList ("").empty());

    // the louder half of each kind
    std::vector<DrumPick> loud = { { 0.0, DrumKind::Kick, 0.2f }, { 1.0, DrumKind::Kick, 0.9f }, { 2.0, DrumKind::Kick, 0.5f },
                                   { 3.0, DrumKind::Kick, 0.7f }, { 0.5, DrumKind::Snare, 0.1f } };
    keepLoudest (loud, 0.5f);
    CHECK (loud.size() == 3 && std::none_of (loud.begin(), loud.end(), [] (const DrumPick& p) { return p.kind == DrumKind::Kick && p.strength < 0.6f; }));

    // into notes: 120 bpm (a beat = 0.5 s), snapped to 16ths, at most one per 8th, a 16th long, nudged
    std::vector<GridLine> grid;
    for (int bar = 0; bar < 4; ++bar)
        for (int beat = 0; beat < 4; ++beat)
            grid.push_back ({ bar * 2.0 + beat * 0.5, bar + 1, beat, 1.0, bar * 4.0 + beat });
    DrumFlashSettings fs;
    fs.pads = { { 2, 3, -1, -1, -1 } };
    fs.snapQN = 0.25;
    fs.minGapQN = 0.5;
    fs.lengthQN = 0.25;
    const std::vector<DrumPick> hitsIn = { { 0.01, DrumKind::Kick }, { 0.13, DrumKind::Kick }, { 0.26, DrumKind::Kick }, { 0.5, DrumKind::Snare },
                                           { 0.7, DrumKind::Crash } };
    auto notes = drumPicksToNotes (hitsIn, grid, fs, 96, 0.0, 8.0);
    CHECK (notes.size() == 3);   // kick at 0 and 0.25 (0.125 is too close), the snare; no pad for the crash
    CHECK (std::abs (notes[0].start) < 1.0e-6 && notes[0].pitch == 98 && std::abs (notes[0].end - 0.125) < 1.0e-6);
    CHECK (std::abs (notes[1].start - 0.25) < 1.0e-6 && notes[2].pitch == 99 && std::abs (notes[2].start - 0.5) < 1.0e-6);
    fs.nudge = -0.02;
    fs.lengthQN = -1.0;
    fs.minGapQN = 0.0;
    notes = drumPicksToNotes (hitsIn, grid, fs, 96, 0.0, 8.0);
    // every kick (as snapped and nudged), each lasting until the next one; the first one stays at the start
    CHECK (notes.size() == 4 && std::abs (notes[0].start) < 1.0e-6 && std::abs (notes[1].start - 0.105) < 1.0e-6
           && notes[1].end <= 0.23 + 1.0e-6);
}

static void testDrumSnap()
{
    auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-6; };
    auto make = [] (const std::vector<std::pair<double, double>>& tempoSpans)
    {
        // 4/4 bars; each pair = (beat length in s, bars)
        std::vector<GridLine> g;
        double t = 0.0, qn = 0.0;
        int bar = 1;
        for (auto [beatSec, bars] : tempoSpans)
            for (int b = 0; b < (int) bars; ++b, ++bar)
                for (int beat = 0; beat < 4; ++beat) { g.push_back ({ t, bar, beat, 1.0, qn }); t += beatSec; qn += 1.0; }
        return g;
    };
    const auto grid = make ({ { 0.5, 8 } });   // 120 bpm: 16th = 0.125 s
    auto snapped = [&] (std::vector<DrumPick> p, double mode) { return snapDrumPicks (std::move (p), grid, mode); };

    // a double-kick run (16ths) played +-12 ms off lands exactly on 16ths
    auto r = snapped ({ { 2.0 + 0.012, DrumKind::Kick }, { 2.125 - 0.012, DrumKind::Kick }, { 2.25 + 0.01, DrumKind::Kick }, { 2.375 - 0.009, DrumKind::Kick } }, kSnapAutomatic);
    CHECK (r.size() == 4 && near (r[0].time, 2.0) && near (r[1].time, 2.125) && near (r[2].time, 2.25) && near (r[3].time, 2.375));
    // a single kick 20 ms late lands on the beat; one near an "and" on the 8th; one a 16th off a beat goes to the beat, further to the 8th
    r = snapped ({ { 1.0 + 0.02, DrumKind::Kick }, { 3.0 + 0.25 + 0.03, DrumKind::Kick }, { 5.0 + 0.1, DrumKind::Kick } }, kSnapAutomatic);
    CHECK (r.size() == 3 && near (r[0].time, 1.0) && near (r[1].time, 3.25) && near (r[2].time, 5.0));
    // snares on 2 and 4 with a kick run between them: each kind its own neighbours
    r = snapped ({ { 0.5 + 0.015, DrumKind::Snare }, { 0.75 + 0.01, DrumKind::Kick }, { 0.875 - 0.01, DrumKind::Kick }, { 1.0 + 0.01, DrumKind::Kick },
                   { 1.5 - 0.02, DrumKind::Snare } }, kSnapAutomatic);
    CHECK (r.size() == 5 && near (r[0].time, 0.5) && near (r[1].time, 0.75) && near (r[2].time, 0.875) && near (r[3].time, 1.0) && near (r[4].time, 1.5));
    // two hits onto one point become one (the harder stays)
    r = snapped ({ { 2.0 + 0.01, DrumKind::Kick, 0.4f }, { 2.0 - 0.01, DrumKind::Kick, 0.9f }, { 2.0, DrumKind::Snare, 0.5f } }, kSnapAutomatic);
    CHECK (r.size() == 2 && near (r[0].time, 2.0) && near (r[1].time, 2.0));
    CHECK (std::abs (std::max (r[0].strength, r[1].strength) - 0.9f) < 1.0e-6f);
    // off leaves times; fixed grids as before
    r = snapped ({ { 1.013, DrumKind::Kick }, { 1.2, DrumKind::Kick } }, kSnapOff);
    CHECK (near (r[0].time, 1.013) && near (r[1].time, 1.2));
    r = snapped ({ { 1.013, DrumKind::Kick }, { 1.2, DrumKind::Kick } }, 0.25);
    CHECK (near (r[0].time, 1.0) && near (r[1].time, 1.25));
    r = snapped ({ { 1.1, DrumKind::Kick } }, 0.5);
    CHECK (near (r[0].time, 1.0));
    r = snapped ({ { 1.13, DrumKind::Kick } }, 1.0);
    CHECK (near (r[0].time, 1.0));

    // a tempo change: 120 bpm for 2 bars (4 s), then 60 bpm (a beat = 1 s, a 16th = 0.25 s)
    const auto g2 = make ({ { 0.5, 2 }, { 1.0, 4 } });
    auto r2 = snapDrumPicks ({ { 4.0 + 0.02, DrumKind::Kick }, { 4.25 - 0.015, DrumKind::Kick }, { 4.5 + 0.02, DrumKind::Kick },
                               { 7.0 + 0.03, DrumKind::Kick } }, g2, kSnapAutomatic);
    CHECK (r2.size() == 4 && near (r2[0].time, 4.0) && near (r2[1].time, 4.25) && near (r2[2].time, 4.5) && near (r2[3].time, 7.0));
    // offset: times are from a start inside the song
    auto r3 = snapDrumPicks ({ { 0.01, DrumKind::Kick }, { 0.135, DrumKind::Kick } }, grid, kSnapAutomatic, 2.0);
    CHECK (near (r3[0].time, 0.0) && near (r3[1].time, 0.125));
    // and through the notes: a run of 16ths and a late single kick
    DrumFlashSettings fs;
    fs.pads = { { 2, -1, -1, -1, -1 } };
    fs.minGapQN = 0.0;
    fs.snapQN = kSnapAutomatic;
    const auto notes = drumPicksToNotes ({ { 0.011, DrumKind::Kick }, { 0.135, DrumKind::Kick }, { 2.02, DrumKind::Kick } }, grid, fs, 96, 0.0, 8.0);
    CHECK (notes.size() == 3 && near (notes[0].start, 0.0) && near (notes[1].start, 0.125) && near (notes[2].start, 2.0));
}

static void testDrumPads()
{
    auto kicks = [] (int n, double from = 0.0) { std::vector<DrumPick> v; for (int i = 0; i < n; ++i) v.push_back ({ from + i * 0.25, DrumKind::Kick, 1.0f }); return v; };
    std::array<DrumKindPads, kDrumKinds> one, together, alt, rnd;
    one[0].pads = { 3 };
    together[0].pads = { 3, 4 };
    alt[0].pads = { 3, 4, 5 };
    alt[0].mode = PadMode::Alternate;
    rnd[0].pads = { 3, 4, 5 };
    rnd[0].mode = PadMode::Random;
    const std::vector<double> seg0 = { 0.0 };

    // one pad: as before, with any mode
    auto r = assignDrumPads (kicks (5), one, seg0, 2, 6, 1);
    CHECK (r.size() == 5 && std::all_of (r.begin(), r.end(), [] (const DrumPadHit& h) { return h.pad == 3; }));
    one[0].mode = PadMode::Random;
    r = assignDrumPads (kicks (5), one, seg0, 2, 6, 1);
    CHECK (r.size() == 5 && std::all_of (r.begin(), r.end(), [] (const DrumPadHit& h) { return h.pad == 3; }));
    // a kind without pads is left out
    CHECK (assignDrumPads ({ { 0.0, DrumKind::Snare } }, one, seg0, 2, 6, 1).empty());

    // together: every pad on every hit
    r = assignDrumPads (kicks (3), together, seg0, 2, 6, 1);
    CHECK (r.size() == 6);
    for (size_t i = 0; i < 3; ++i) CHECK (std::abs (r[i * 2].time - r[i * 2 + 1].time) < 1.0e-9 && r[i * 2].pad != r[i * 2 + 1].pad);

    // alternate: A B C A B C, and over again at a part
    r = assignDrumPads (kicks (8), alt, { 0.0, 1.0 }, 2, 6, 1);   // hits at 0, .25 ... 1.75: the part starts at the fifth hit
    const int want[] = { 3, 4, 5, 3, 3, 4, 5, 3 };
    CHECK (r.size() == 8);
    for (size_t i = 0; i < r.size(); ++i) CHECK (r[i].pad == want[i]);

    // random: runs within the range, varying, never the same pad twice in a row, seeded
    auto runsOf = [] (const std::vector<DrumPadHit>& h)
    {
        std::vector<int> runs;
        int len = 0;
        for (size_t i = 0; i < h.size(); ++i)
        {
            if (i > 0 && h[i].pad != h[i - 1].pad) { runs.push_back (len); len = 0; }
            ++len;
        }
        runs.push_back (len);
        return runs;
    };
    r = assignDrumPads (kicks (200), rnd, seg0, 2, 6, 7);
    auto runs = runsOf (r);
    CHECK (runs.size() > 20);
    bool inRange = true, varies = false;
    for (size_t i = 0; i + 1 < runs.size(); ++i)   // the last run may be cut short
    {
        if (runs[i] < 2 || runs[i] > 6) inRange = false;
        if (runs[i] != runs[0]) varies = true;
    }
    CHECK (inRange && varies);
    CHECK (std::count_if (r.begin(), r.end(), [] (const DrumPadHit& h) { return h.pad == 3; }) > 0 && std::count_if (r.begin(), r.end(), [] (const DrumPadHit& h) { return h.pad == 5; }) > 0);
    auto again = assignDrumPads (kicks (200), rnd, seg0, 2, 6, 7);
    bool same = again.size() == r.size();
    for (size_t i = 0; same && i < r.size(); ++i) same = r[i].pad == again[i].pad;
    CHECK (same);
    auto other = assignDrumPads (kicks (200), rnd, seg0, 2, 6, 8);
    bool differs = false;
    for (size_t i = 0; i < r.size(); ++i) differs = differs || r[i].pad != other[i].pad;
    CHECK (differs);
    // two parts with the same hits get different patterns
    auto two = assignDrumPads (kicks (100), rnd, { 0.0, 25.0 }, 2, 6, 7);
    auto second = assignDrumPads (kicks (100, 25.0), rnd, { 0.0, 25.0 }, 2, 6, 7);
    differs = false;
    for (size_t i = 0; i < 100; ++i) differs = differs || two[i].pad != second[i].pad;
    CHECK (differs);
    // exactly 1..3 and two pads: no repeat across runs, runs of 1 allowed
    rnd[0].pads = { 3, 4 };
    r = assignDrumPads (kicks (60), rnd, seg0, 1, 3, 2);
    runs = runsOf (r);
    CHECK (std::all_of (runs.begin(), runs.end() - 1, [] (int n) { return n >= 1 && n <= 3; }));

    // through the notes: pads in turn, with the same grid as the other drum tests
    std::vector<GridLine> grid;
    for (int bar = 0; bar < 4; ++bar)
        for (int beat = 0; beat < 4; ++beat) grid.push_back ({ bar * 2.0 + beat * 0.5, bar + 1, beat, 1.0, bar * 4.0 + beat });
    DrumFlashSettings fs;
    fs.pads = { { 2, -1, -1, -1, -1 } };
    fs.morePads[0] = { 5 };
    fs.modes[0] = PadMode::Alternate;
    fs.snapQN = kSnapAutomatic;
    fs.minGapQN = 0.0;
    const auto notes = drumPicksToNotes ({ { 0.0, DrumKind::Kick }, { 0.125, DrumKind::Kick }, { 0.25, DrumKind::Kick }, { 0.375, DrumKind::Kick } }, grid, fs, 96, 0.0, 8.0);
    CHECK (notes.size() == 4 && notes[0].pitch == 98 && notes[1].pitch == 101 && notes[2].pitch == 98 && notes[3].pitch == 101);
}

static void testSpeedTools()
{
    // 4/4 at 120 bpm for 4 bars (a beat = 0.5 s, a bar = 2 s)
    std::vector<GridLine> grid;
    for (int bar = 0; bar < 4; ++bar)
        for (int beat = 0; beat < 4; ++beat) grid.push_back ({ bar * 2.0 + beat * 0.5, bar + 1, beat });
    CHECK (std::abs (timeToQN (grid, 3.25) - 6.5) < 1.0e-9 && std::abs (qnToTime (grid, 6.5) - 3.25) < 1.0e-9);

    // linked repeats: part 0 at 0-2 s and again at 4-6 s, part 1 at 2-4 s
    TimelineLanes lanes;
    lanes.parts = { { 0.0, 2.0, 0, 0 }, { 2.0, 4.0, 0, 1 }, { 4.0, 6.0, 0, 0 }, { 6.0, 7.0, 0, 0 } };
    EditPlan plan;
    plan.add = { { 0.5, 0.75, 81 }, { 1.75, 2.0, 81 }, { 2.5, 2.6, 81 }, { 0.5, 0.6, 10 } };
    plan.remove = { { 1.0, 1.1, 82 } };
    const auto extra = mirrorToRepeats (plan, lanes, grid, 80);
    // 0.5 -> 4.5 and 6.5; 1.75 -> 5.75 (6.0's part is too short); 2.5 is part 1 (no repeat); pitch 10 isn't a pad
    CHECK (extra.add.size() == 3);
    if (extra.add.size() == 3)
        CHECK (std::abs (extra.add[0].start - 4.5) < 1.0e-9 && std::abs (extra.add[0].end - 4.75) < 1.0e-9
               && std::abs (extra.add[1].start - 6.5) < 1.0e-9 && std::abs (extra.add[2].start - 5.75) < 1.0e-9);
    CHECK (extra.remove.size() == 1 && std::abs (extra.remove[0].start - 5.0) < 1.0e-9);   // 7.0 doesn't fit the last one

    // patterns: backbeat over bars 1-2 on pad 3 (with a hit already on 2 of bar 2)
    const HitPattern* backbeat = nullptr;
    for (const auto& p : hitPatterns()) if (p.name.startsWith ("Backbeat")) backbeat = &p;
    CHECK (backbeat != nullptr);
    if (backbeat != nullptr)
    {
        const auto hits = patternStroke (grid, *backbeat, 0.1, 3.9, 83, { { 2.5, 2.6, 3 } }, 3);
        CHECK (hits.size() == 3);   // 0.5, 1.5, 3.5 (2.5 is taken)
        if (hits.size() == 3)
            CHECK (std::abs (hits[0].start - 0.5) < 1.0e-9 && std::abs (hits[0].end - 1.0) < 1.0e-9 && std::abs (hits[2].start - 3.5) < 1.0e-9);
    }

    // a recorded take: pad 2 pressed a little late on beat 2 and held, pad 5 played back by the item (already there)
    std::vector<LivePress> take = { { 0.52, 2, true }, { 0.80, 2, false }, { 1.0, 5, true }, { 1.1, 5, false },
                                    { 1.24, 2, true }, { 1.30, 2, false }, { 1.26, 2, true }, { 1.31, 2, false } };
    const auto hits = takeToHits (take, grid, 0.25, true, { { 1.0, 1.1, 5 } }, 0.2);
    CHECK (hits.size() == 2);
    if (hits.size() == 2)
        CHECK (std::abs (hits[0].start - 0.5) < 1.0e-9 && std::abs (hits[0].end - 0.78) < 1.0e-9 && hits[0].pad == 2
               && std::abs (hits[1].start - 1.25) < 1.0e-9 && std::abs (hits[1].end - 1.3125) < 1.0e-9);   // held 0.06 s, at least half a 16th
    CHECK (takeToHits (take, grid, 0.25, true, {}, 2.0).empty());   // all before `from`
}

static void testAutoLooks()
{
    // the marker's words
    auto r = parsePartMarker ("Chorus 4 blue white chase outside in heads sweep");
    CHECK (r.name == "Chorus" && r.energy == 4 && r.colours == juce::StringArray ({ "blue", "white" }) && r.motion == Motion::Chase);
    CHECK (r.spread == 2 && r.headsMove == "sweep" && r.wantHeads);
    r = parsePartMarker ("Intro 1");
    CHECK (r.name == "Intro" && r.energy == 1 && r.colours.isEmpty() && r.motion == Motion::Unset);
    r = parsePartMarker ("Big Bridge e3 rot, slow drums");
    CHECK (r.name == "Big Bridge" && r.energy == 3 && r.colours[0] == "red" && r.speed > 1.5f && r.targets.size() == 1 && r.targets[0] == FixtureRole::Back);
    CHECK (parsePartMarker ("chorus 4 blue").key() == parsePartMarker ("Chorus  4  Blue").key());

    // the Banshee show: its rig, the factory looks and the band's own looks
    const auto file = juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/banshee/banshee-show.hedron");
    if (! file.existsAsFile()) return;   // (the band's show isn't in the public source)
    juce::var parsed;
    Show show;
    juce::String err;
    CHECK (juce::JSON::parse (file.loadFileAsString(), parsed).wasOk() && Show::fromVar (parsed, show, err));
    if (show.fixtures.empty()) return;

    auto motionOf = [&] (const AutoPart& p) { return tagLook (show, p.preset >= 0 ? show.presets[(size_t) p.preset] : show.renderSpec (p.spec)).motion; };
    const auto plan = planParts (show, { parsePartMarker ("Intro 1"), parsePartMarker ("Verse 2 red still"), parsePartMarker ("Chorus 5 blue"),
                                         parsePartMarker ("Bridge 3 purple chase outside in"), parsePartMarker ("Outro 2 red"),
                                         parsePartMarker ("Outro two 2 red") }, "Some Song");
    CHECK (plan.size() == 6);
    if (plan.size() == 6)
    {
        CHECK (motionOf (plan[0]) != Motion::Still && motionOf (plan[0]) != Motion::Strobe);   // calm, but moving
        CHECK (motionOf (plan[1]) == Motion::Still);                                            // asked for still
        const auto loud = motionOf (plan[2]);
        CHECK (loud == Motion::Chase || loud == Motion::Strobe || loud == Motion::Pulse || loud == Motion::Swap);
        CHECK (plan[3].preset < 0);                                                             // only a made look has that direction
        bool outsideIn = false;
        for (const auto& op : plan[3].spec.ops) outsideIn |= op.type == LookOp::Type::Fx && op.stagePhase && op.spread == 2;
        CHECK (outsideIn);
        const auto name = [&] (const AutoPart& p) { return p.preset >= 0 ? show.presets[(size_t) p.preset].name : p.spec.name; };
        CHECK (name (plan[4]) != name (plan[5]));                                               // not the same look twice in a row
        CHECK (plan[0].colours.size() == 2);                                                    // no colour written: the song's palette
    }

    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_PRINT_PLAN", {}).isNotEmpty())
    {
        juce::StringArray markers { "Intro 1", "Verse 2", "Pre 3", "Chorus 4", "Verse 2", "Chorus 4", "Bridge 3 purple heads",
                                    "Breakdown 1 blue", "Solo 5 red strobe", "Chorus 4", "Outro 2 galaxy", "Fire 4", "Drums only 3 drums red" };
        std::vector<PartRequest> reqs;
        for (auto& m : markers) reqs.push_back (parsePartMarker (m));
        for (const auto& p : planParts (show, reqs, "Blutmond"))
        {
            const auto& look = p.preset >= 0 ? show.presets[(size_t) p.preset] : show.renderSpec (p.spec);
            const auto t = tagLook (show, look);
            std::printf ("%-24s -> %-40s %s  [%s, E%d, %s%s] score %.1f\n", p.request.text.toRawUTF8(),
                         (p.preset >= 0 ? look.name : p.spec.name).toRawUTF8(), p.preset >= 0 ? "library" : "made   ",
                         t.colours.joinIntoString ("/").toRawUTF8(), t.energy, motionName (t.motion).toRawUTF8(), t.spread ? " spread" : "", p.score);
        }
    }

    // outside in: the outermost lights start the chase
    PartRequest req = parsePartMarker ("chase outside in red 4");
    const auto made = show.renderSpec (composeLook (req, { "red" }, 4));
    float outer = -1.0f, inner = -1.0f, outerD = -1.0f, innerD = 2.0f;
    for (const auto& f : show.fixtures)
    {
        const auto& t = show.types[(size_t) f.typeIndex];
        const int d = t.indexOfKind (ChannelKind::Dimmer);
        if (d < 0 || effectiveRole (f, &t) == FixtureRole::Head) continue;
        const auto& fx = made.fx[(size_t) (f.firstChannel() + d)];
        if (fx.shape == FxShape::None) continue;
        const float dist = std::abs (f.x - 0.5f);
        if (dist > outerD) { outerD = dist; outer = fx.phase; }
        if (dist < innerD) { innerD = dist; inner = fx.phase; }
    }
    CHECK (outer >= 0.0f && std::abs (outer) < 1.0e-4f && inner > outer);
}

int main (int argc, char** argv)
{
    if (argc == 4 && juce::String (argv[1]) == "--box-setup")
        return writeBoxSetup (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]),
                              juce::File::getCurrentWorkingDirectory().getChildFile (argv[3]));

    if (argc == 3 && (juce::String (argv[1]) == "--chart-images" || juce::String (argv[1]) == "--ocr"))
        return chartTool (argc, argv);

    // the stress tests (HEDRON_STRESS_DIR, see Tests/StressTests.cpp) run alone: their memory numbers are the player's own
    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_STRESS_DIR", {}).isNotEmpty())
    {
        runStressTests (failures);
        std::printf (failures == 0 ? "The stress tests passed.\n" : "The stress tests FAILED.\n");
        return failures == 0 ? 0 : 1;
    }

    testFineSlider();
    testTwoUniverses();
    testBoxSetup();
    testNetworkDmx();
    testCalibration();
    testUserLooks();
    testOflImport();
    testFactoryLooksFollowTheRig();
    testFactoryLibraryForANewShow();
    testValueEncodings();
    testFlashes();
    testBumpFlash();
    testFlashRelease();
    testLayeredHeadPads();
    testTimelineLanes();
    testPadGroups();
    testPartChanges();
    testFollowRegions();
    testRigAwareLibrary();
    reportFitOfFiles();
    testHouseLight();
    testWorkLight();
    testNoteSpeeds();
    testDrumHits();
    testDrumSnap();
    testDrumPads();
    testSpeedTools();
    testAutoLooks();
    testTempoAndBeatFades();
    testSongs();
    testWaves();
    testPresetAndMaster();
    testFade();
    testFxFollowsBeat();
    testMidiEncoding();
    testShowRoundTrip();
    runTempoMapTests (failures);
    runSetIoTests (failures);
    runSetCollectTests (failures);
    runRppImportTests (failures);
    runRppExportTests (failures);
    runPlayerTests (failures);
    runRecordTests (failures);
    runAppHostTests (failures);
    runAppIntegrationTests (failures);
    runLineUpTests (failures);
    runAppShellTests (failures);
    runAppControlTests (failures);
    runChartTests (failures);
    runMixerTests (failures);
    runRigTests (failures);

    if (failures == 0) std::printf ("All Hedron tests passed.\n");
    return failures == 0 ? 0 : 1;
}
