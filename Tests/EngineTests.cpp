// Small self-checks for the parts that don't need a host: effects, fades, master,
// the MIDI-to-DMX encoding and show files. Run: build/StageLightsTests_artefacts/Release/StageLightsTests

#include "../Source/OflImport.h"
#include "../Source/Engine.h"
#include "../Source/StandStill.h"
#include "../Source/MidiDmxEncoder.h"
#include "../Source/NetDmx.h"
#include "../Source/OpenDmx.h"
#include "../Source/FineSlider.h"
#include "../Source/Timeline.h"
#include "../Source/ShowHealth.h"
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
    show.presets[0].values[9] = 255;    // the par lit (a dark one moves in black: testMusicalFades)
    show.presets[1].values[9] = 255;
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

//==============================================================================
// Musical fades: a part's own fade in, fade out and ramp, move in black, dimmer curves

static void testMusicalFades()
{
    // Par B (Dim RGB at 10: dimmer 9, red 10, green 11, blue 12), Par A (RGB at 1, no dimmer)
    auto show = makeShow();
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    show.midiIn.followHost = false;
    show.midiIn.freeBpm = 120.0f;            // a beat is half a second
    auto& a = show.presets[0];
    auto& b = show.presets[1];
    a.values[9] = 255; a.values[12] = 255;   // lit blue
    b.values[9] = 255; b.values[10] = 255;   // lit red
    b.fadeMs = 1000.0f;                      // the look's own fade
    show.songs.push_back ({ "Song", {}, -1 });
    auto& parts = show.songs[0].parts;
    SongPart intro; intro.label = "Intro"; intro.preset = 0;
    SongPart chorus; chorus.label = "Chorus"; chorus.preset = 1;
    parts = { intro, chorus };

    auto run = [&] (Engine& e, double seconds, Engine::Clock c, DmxFrame& f)
    {
        c.dtSeconds = 0.01;
        for (int i = 0; i < juce::roundToInt (seconds / 0.01); ++i) e.compute (show, intensity, 1.0f, false, c, f);
    };
    DmxFrame f {};
    Engine::Clock clock;

    {
        // no fade of its own: the look's (1 s), as before
        Engine e;
        e.requestPart (0, 0, 0);
        run (e, 0.1, clock, f);
        e.requestPart (0, 1, 1);
        run (e, 0.5, clock, f);
        CHECK (std::abs ((int) f[10] - 128) <= 4);
        CHECK (std::abs ((int) f[12] - 128) <= 4);
        run (e, 0.6, clock, f);
        CHECK (f[10] == 255 && f[12] == 0);
    }
    {
        // the part's own: a cut (the same look fades softly in another part)
        parts[1].ownFade = true; parts[1].fadeBeats = 0.0f; parts[1].fadeMs = 0.0f;
        Engine e;
        e.requestPart (0, 0, 0);
        run (e, 0.1, clock, f);
        e.requestPart (0, 1, 1);
        run (e, 0.01, clock, f);
        CHECK (f[10] == 255 && f[12] == 0);
        // ... 2 bars, following the tempo: 8 beats = 4 s at 120
        parts[1].fadeBeats = 8.0f;
        e.requestPart (0, 0, 0);
        run (e, 0.01, clock, f);   // (back to the intro with the look's own fade: a cut, look 0 has none)
        CHECK (f[12] == 255);
        e.requestPart (0, 1, 1);
        run (e, 2.0, clock, f);
        CHECK (std::abs ((int) f[10] - 128) <= 4);
        run (e, 2.1, clock, f);
        CHECK (f[10] == 255);
        // ... in ms
        parts[1].fadeBeats = 0.0f; parts[1].fadeMs = 200.0f;
        e.requestPart (0, 0, 0);
        run (e, 0.01, clock, f);
        e.requestPart (0, 1, 1);
        run (e, 0.1, clock, f);
        CHECK (std::abs ((int) f[10] - 128) <= 15);
        run (e, 0.15, clock, f);
        CHECK (f[10] == 255);
        parts[1].ownFade = false; parts[1].fadeMs = 0.0f;
    }
    {
        // the same look in another part, neither with a fade out or ramp: nothing restarts (as before)
        parts.push_back (chorus);   // part 3: the same look as part 2
        Engine e;
        e.requestPart (0, 1, 1);
        run (e, 0.1, clock, f);
        b.fx[11] = { FxShape::SawUp, 255, 4.0f, 0.0f };   // an effect, to see that it isn't faded
        run (e, 0.3, clock, f);
        const int before = f[11];
        e.requestPart (0, 2, 1);
        run (e, 0.3, clock, f);
        CHECK ((int) f[11] - before >= 30);   // the effect runs on (a new fade would hold it back to a third)
        b.fx[11] = {};
        parts.pop_back();
    }
    {
        // fade out over 4 beats (2 s) before the next part: placed in the song from 0 to 10 s
        parts[0].fadeOutBeats = 4.0f;
        Engine e;
        Engine::Clock c;
        c.partStart = 0.0; c.partEnd = 10.0;
        e.requestPart (0, 0, 0);
        c.songSeconds = 5.0; run (e, 0.01, c, f);
        CHECK (f[9] == 255);
        c.songSeconds = 9.0; run (e, 0.01, c, f);   // 2 beats left of 4: half
        CHECK (std::abs ((int) f[9] - 128) <= 2);
        CHECK (f[12] == 255);                        // only the brightness fades
        c.songSeconds = 10.0; run (e, 0.01, c, f);
        CHECK (f[9] == 0);
        // not placed (live, stopped): no fade out
        Engine::Clock live;
        run (e, 0.01, live, f);
        CHECK (f[9] == 255);
        // RGB lights without a dimmer: their colours fade
        a.values[0] = 200;
        c.songSeconds = 9.0; run (e, 0.01, c, f);
        CHECK (std::abs ((int) f[0] - 100) <= 2);
        a.values[0] = 0;
        CHECK (std::abs (e.getPartLevel() - 0.5f) < 0.02f);

        // after fading out to black, the next part comes up from black: in its colour at once (move in black)
        c.songSeconds = 10.0; run (e, 0.01, c, f);
        CHECK (f[9] == 0);
        e.requestPart (0, 1, 1);
        Engine::Clock next;
        run (e, 0.5, next, f);
        CHECK (std::abs ((int) f[9] - 128) <= 4);   // the dimmer fades up (the look's 1 s)
        CHECK (f[10] == 255 && f[12] == 0);          // the colour was there at once: no blue smear
        parts[0].fadeOutBeats = 0.0f;
    }
    {
        // a ramp (build-up) from 30 % to full over the part
        parts[0].rampFrom = 0.3f; parts[0].rampTo = 1.0f;
        Engine e;
        Engine::Clock c;
        c.partStart = 20.0; c.partEnd = 30.0;
        e.requestPart (0, 0, 0);
        c.songSeconds = 20.0; run (e, 0.01, c, f);
        CHECK (std::abs ((int) f[9] - 77) <= 2);
        c.songSeconds = 25.0; run (e, 0.01, c, f);
        CHECK (std::abs ((int) f[9] - 166) <= 2);
        c.songSeconds = 30.0; run (e, 0.01, c, f);
        CHECK (f[9] == 255);
        // not placed: over 8 bars (32 beats = 16 s at 120) from when the part came on
        Engine live;
        live.requestPart (0, 0, 0);
        run (live, 8.0, Engine::Clock(), f);
        CHECK (std::abs ((int) f[9] - 166) <= 3);
        run (live, 9.0, Engine::Clock(), f);
        CHECK (f[9] == 255);
        // a ramp in a part with the same look as the part before: it fades into the ramp's start (no jump)
        parts.push_back (intro);   // part 3: look 0 without a ramp
        Engine same;
        same.requestPart (0, 2, 0);
        run (same, 0.1, Engine::Clock(), f);
        CHECK (f[9] == 255);
        parts[0].ownFade = true; parts[0].fadeBeats = 2.0f;   // a 1 s fade into the ramp
        same.requestPart (0, 0, 0);
        run (same, 0.5, Engine::Clock(), f);
        CHECK (f[9] > 130 && f[9] < 250);
        parts.pop_back();
        parts[0].ownFade = false; parts[0].fadeBeats = 0.0f;
        parts[0].rampFrom = parts[0].rampTo = 1.0f;
    }
    {
        // move in black: a dark light (dimmer 0) takes the new colour at once, only its brightness fades
        a.values[9] = 0;                          // dark, blue
        Engine e;
        e.requestPreset (0);
        run (e, 0.1, clock, f);
        e.requestPreset (1);
        run (e, 0.5, clock, f);
        CHECK (std::abs ((int) f[9] - 128) <= 4);
        CHECK (f[10] == 255 && f[12] == 0);
        // lit, it crossfades as before
        a.values[9] = 255;
        Engine lit;
        lit.requestPreset (0);
        run (lit, 0.1, clock, f);
        lit.requestPreset (1);
        run (lit, 0.5, clock, f);
        CHECK (std::abs ((int) f[10] - 128) <= 4 && std::abs ((int) f[12] - 128) <= 4);
    }
    {
        // a moving head that's dark doesn't swing into place lit: it's there before it comes up
        Show s;
        s.fixtures.push_back ({ "Head", 8, 1 });   // Moving head spot (9ch): pan 1, tilt 3, dimmer 6, wheel 8
        ChannelMask in, pa;
        s.buildMasks (in, pa);
        s.presets[0].values[0] = 0;   s.presets[0].values[5] = 0;
        s.presets[1].values[0] = 200; s.presets[1].values[2] = 90; s.presets[1].values[5] = 255; s.presets[1].values[7] = 30;
        s.presets[1].fadeMs = 1000.0f;
        Engine e;
        DmxFrame g {};
        Engine::Clock c; c.dtSeconds = 0.01;
        e.requestPreset (0);
        e.compute (s, in, 1.0f, false, c, g);
        e.requestPreset (1);
        e.compute (s, in, 1.0f, false, c, g);
        CHECK (g[0] == 200 && g[2] == 90 && g[7] == 30);   // pan, tilt, colour at once
        CHECK (g[5] < 10);                                  // the dimmer only just starting
        // lit, it moves (a visible move, as the look asks)
        s.presets[0].values[5] = 255;
        Engine lit;
        lit.requestPreset (0);
        lit.compute (s, in, 1.0f, false, c, g);
        lit.requestPreset (1);
        lit.compute (s, in, 1.0f, false, c, g);
        CHECK (g[0] < 10);
    }

    // a part fade as words
    SongPart p;
    CHECK (partFadeDescription (p) == "look's own");
    p.ownFade = true;
    CHECK (partFadeDescription (p) == "cut");
    p.fadeBeats = 4.0f;
    CHECK (partFadeDescription (p) == "Whole note (1 bar)");
    p.fadeBeats = 0.0f; p.fadeMs = 500.0f;
    CHECK (partFadeDescription (p) == "500 ms");
}

static void testDimmerCurves()
{
    CHECK (applyCurve (DimmerCurve::Linear, 0.5f) == 0.5f);
    CHECK (std::abs (applyCurve (DimmerCurve::Led, 0.5f) - 0.25f) < 1e-5f);
    CHECK (std::abs (applyCurve (DimmerCurve::SCurve, 0.25f) - 0.15625f) < 1e-5f);
    for (auto c : { DimmerCurve::Linear, DimmerCurve::Led, DimmerCurve::SCurve })
    {
        CHECK (applyCurve (c, 0.0f) == 0.0f && applyCurve (c, 1.0f) == 1.0f);
        CHECK (curveFromName (curveName (c)) == c);
    }
    CHECK (curveFromName ("") == DimmerCurve::Linear);

    // new lights: LED for colour-mixing types, linear for the rest
    const auto types = Show::builtinTypes();
    CHECK (defaultCurveFor (types[1]) == DimmerCurve::Led);      // RGB par
    CHECK (defaultCurveFor (types[3]) == DimmerCurve::Led);      // Dim RGB par
    CHECK (defaultCurveFor (types[0]) == DimmerCurve::Linear);   // a plain dimmer
    CHECK (defaultCurveFor (types[11]) == DimmerCurve::Linear);  // the hazer

    // at output: a light's dimmer, or the colours of one without; the rest as they are
    auto show = makeShow();
    CHECK (! show.buildCorrections().any);   // linear, no calibration: nothing to do (a show looks as it did)
    show.fixtures[0].curve = DimmerCurve::Led;   // RGB par at 1
    show.fixtures[1].curve = DimmerCurve::Led;   // Dim RGB par at 10
    const auto corr = show.buildCorrections();
    CHECK (corr.any);
    DmxFrame f {};
    f[0] = 128; f[1] = 255; f[9] = 128; f[10] = 128; f[11] = 255;
    corr.apply (f);
    CHECK (f[0] == 64 && f[1] == 255);   // the RGB par's colours
    CHECK (f[9] == 64);                  // the dimmer
    CHECK (f[10] == 128 && f[11] == 255);   // colours under a dimmer: as they are
    // with calibration too: the curve, then the gain
    show.fixtures[1].cal.dimmerMax = 0.5f;
    f = {}; f[9] = 255;
    show.buildCorrections().apply (f);
    CHECK (f[9] == 128);
    // the preview is the show's own values: the curve is only in the corrections (tested above)

    // saved with the light; a light from before curves loads linear
    auto saved = show.toVar();
    Show back; juce::String err;
    CHECK (Show::fromVar (saved, back, err));
    CHECK (back.fixtures[0].curve == DimmerCurve::Led && back.fixtures[1].curve == DimmerCurve::Led);
    auto old = makeShow().toVar();
    CHECK (! juce::JSON::toString (old).contains ("\"curve\""));
    Show oldBack;
    CHECK (Show::fromVar (old, oldBack, err));
    CHECK (oldBack.fixtures[0].curve == DimmerCurve::Linear);
}

static void testPartFadesSaved()
{
    auto show = makeShow();
    show.songs.push_back ({ "Song", {}, -1 });
    SongPart a; a.label = "Intro"; a.preset = 2;
    SongPart b; b.label = "Build"; b.preset = 3;
    b.ownFade = true; b.fadeBeats = 1.0f; b.fadeByHand = true; b.fadeOutBeats = 4.0f; b.rampFrom = 0.3f; b.rampTo = 1.0f;
    SongPart c; c.label = "Chorus"; c.ownFade = true;   // a cut
    show.songs[0].parts = { a, b, c };
    const auto json = juce::JSON::toString (show.toVar());
    Show back; juce::String err;
    CHECK (Show::fromVar (juce::JSON::parse (json), back, err));
    const auto& p = back.songs[0].parts;
    CHECK (p.size() == 3);
    CHECK (p[0].sameFades (a) && ! p[0].ownFade && ! p[0].ramps() && p[0].fadeOutBeats == 0.0f);
    CHECK (p[1].sameFades (b));
    CHECK (p[2].ownFade && p[2].fadeBeats == 0.0f && p[2].fadeMs == 0.0f);
    // a part without fades is saved as before (an old Hedron reads it the same)
    CHECK (! juce::JSON::toString (show.toVar()).contains ("\"rampFrom\": 1"));
    Show plain = makeShow();
    plain.songs.push_back ({ "Song", { a }, -1 });
    const auto plainJson = juce::JSON::toString (plain.toVar());
    for (auto* key : { "fadeBeats", "fadeMs", "fadeOutBeats", "rampFrom", "rampTo", "fadeByHand" })
        CHECK (! plainJson.contains (key));
}

static void testPartFadeDefaults()
{
    auto fadesFor = [] (const char* marker, int energy)
    {
        SongPart p;
        defaultPartFades (parsePartMarker (marker), energy, p);
        return p;
    };
    auto intro = fadesFor ("Intro 1", 1);
    CHECK (intro.ownFade && intro.fadeBeats == 8.0f);         // soft: 2 bars at low energy
    auto verse = fadesFor ("Verse", 3);
    CHECK (verse.ownFade && verse.fadeBeats == 4.0f);         // 1 bar
    auto outro = fadesFor ("Outro slow", 2);
    CHECK (outro.ownFade && outro.fadeBeats == 16.0f);        // "slow": longer
    auto chorus = fadesFor ("Chorus 5", 5);
    CHECK (chorus.ownFade && chorus.fadeBeats == 0.0f && chorus.fadeMs == 0.0f);   // a cut
    auto softChorus = fadesFor ("Chorus", 3);
    CHECK (softChorus.ownFade && softChorus.fadeBeats == 0.5f);                    // very short
    auto drop = fadesFor ("Drop 4 strobe", 4);
    CHECK (drop.ownFade && drop.fadeBeats == 0.0f);
    auto pre = fadesFor ("Pre-chorus", 3);
    CHECK (pre.ownFade && pre.fadeBeats == 4.0f);             // calm, not a chorus
    for (auto* m : { "Build-up 4", "build", "Riser" })
    {
        auto build = fadesFor (m, 4);
        CHECK (build.ramps() && std::abs (build.rampFrom - 0.3f) < 1e-4f && build.rampTo == 1.0f);
        CHECK (build.ownFade && build.fadeBeats == 1.0f);
    }
    CHECK (! fadesFor ("Verse dark", 2).ownFade);               // to black: the look fades itself
    CHECK (! fadesFor ("Part 7 red", 3).ownFade);               // no word for it: the look's own
    // set by hand: left alone
    SongPart byHand;
    byHand.ownFade = true; byHand.fadeBeats = 3.0f; byHand.fadeByHand = true;
    defaultPartFades (parsePartMarker ("Chorus 5"), 5, byHand);
    CHECK (byHand.fadeBeats == 3.0f);
}

static void testStrobeLimits()
{
    // a 1/16 strobe at 240 BPM would flash 16 times a second: with the limit on, the engine keeps it to 8, then holds it steady
    auto show = makeShow();
    CHECK (! show.strobeLimit);   // (off unless the band switches it on)
    show.strobeLimit = true;
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    auto& p = show.presets[1];
    p.name = "Strobe";
    p.values[10] = 0;
    p.fx[10] = { FxShape::Square, 255, 0.25f, 0.0f };
    p.values[11] = 0;
    p.fx[11] = { FxShape::Sine, 255, 0.25f, 0.0f };   // a fast fade isn't a flash: left alone

    Engine e;
    DmxFrame f {};
    Engine::Clock c;
    c.dtSeconds = 0.0;
    show.midiIn.followHost = false;
    show.midiIn.freeBpm = 240.0f;
    e.compute (show, intensity, 1.0f, false, c, f);
    e.requestPreset (1);
    c.dtSeconds = 0.001;
    int flashes = 0, prev = -1, sineMoves = 0, prevSine = -1;
    for (int i = 0; i < 1000; ++i)   // one second
    {
        e.compute (show, intensity, 1.0f, false, c, f);
        if (prev == 0 && f[10] > 128) ++flashes;
        if (prevSine >= 0 && std::abs ((int) f[11] - prevSine) > 0) ++sineMoves;
        prev = f[10] > 128 ? 255 : 0;
        prevSine = f[11];
    }
    CHECK (flashes >= 7 && flashes <= 8);
    CHECK (sineMoves > 100);
    // after 8 seconds in the look: steady, at its average
    c.dtSeconds = 0.01;
    for (int i = 0; i < 800; ++i) e.compute (show, intensity, 1.0f, false, c, f);
    std::set<int> seen;
    for (int i = 0; i < 100; ++i) { e.compute (show, intensity, 1.0f, false, c, f); seen.insert (f[10]); }
    CHECK (seen.size() == 1 && std::abs (*seen.begin() - 128) <= 1);
    // the next look strobes again
    e.requestPreset (0);
    e.compute (show, intensity, 1.0f, false, c, f);
    e.requestPreset (1);
    seen.clear();
    c.dtSeconds = 0.001;
    for (int i = 0; i < 500; ++i) { e.compute (show, intensity, 1.0f, false, c, f); seen.insert (f[10] > 128 ? 1 : 0); }
    CHECK (seen.size() == 2);
    // a slow flash (1 beat at 120 BPM: 2 a second) is never held
    p.fx[10].rate = 1.0f;
    show.midiIn.freeBpm = 120.0f;
    c.dtSeconds = 0.01;
    for (int i = 0; i < 1000; ++i) e.compute (show, intensity, 1.0f, false, c, f);
    seen.clear();
    for (int i = 0; i < 100; ++i) { e.compute (show, intensity, 1.0f, false, c, f); seen.insert (f[10] > 128 ? 1 : 0); }
    CHECK (seen.size() == 2);

    // a pad: its press counts, not the look under it
    show.flashes[0] = { "Strobe pad", 1, { 1 }, false };
    show.presets[1].fx[10].rate = 0.25f;
    show.midiIn.freeBpm = 240.0f;
    e.requestPreset (0);
    e.setFlash (0, true);
    c.dtSeconds = 0.01;
    for (int i = 0; i < 900; ++i) e.compute (show, intensity, 1.0f, false, c, f);
    seen.clear();
    for (int i = 0; i < 100; ++i) { e.compute (show, intensity, 1.0f, false, c, f); seen.insert (f[10]); }
    CHECK (seen.size() == 1);
    e.setFlash (0, false);
    e.compute (show, intensity, 1.0f, false, c, f);
    e.setFlash (0, true);
    seen.clear();
    c.dtSeconds = 0.001;
    for (int i = 0; i < 500; ++i) { e.compute (show, intensity, 1.0f, false, c, f); seen.insert (f[10] > 128 ? 1 : 0); }
    CHECK (seen.size() == 2);

    // the limit switched off (the show's choice): 16 flashes a second, and still strobing after 8 seconds
    {
        auto off = show;
        off.strobeLimit = false;
        off.flashes[0] = {};
        Engine o;
        DmxFrame g {};
        Engine::Clock k;
        k.dtSeconds = 0.0;
        o.compute (off, intensity, 1.0f, false, k, g);
        o.requestPreset (1);
        k.dtSeconds = 0.001;
        int n = 0, was = -1;
        for (int i = 0; i < 1000; ++i)
        {
            o.compute (off, intensity, 1.0f, false, k, g);
            if (was == 0 && g[10] > 128) ++n;
            was = g[10] > 128 ? 255 : 0;
        }
        CHECK (n >= 15 && n <= 16);
        k.dtSeconds = 0.01;
        for (int i = 0; i < 900; ++i) o.compute (off, intensity, 1.0f, false, k, g);
        std::set<int> on;
        k.dtSeconds = 0.001;
        for (int i = 0; i < 300; ++i) { o.compute (off, intensity, 1.0f, false, k, g); on.insert (g[10] > 128 ? 1 : 0); }
        CHECK (on.size() == 2);
        // saved with the show (the limit only when on, the advice only when off)
        off.lightAdvice = false;
        juce::var parsed;
        CHECK (juce::JSON::parse (juce::JSON::toString (off.toVar()), parsed).wasOk());
        Show back;
        juce::String err;
        CHECK (Show::fromVar (parsed, back, err) && ! back.strobeLimit && ! back.lightAdvice);
        CHECK (juce::JSON::parse (juce::JSON::toString (makeShow().toVar()), parsed).wasOk());
        CHECK (Show::fromVar (parsed, back, err) && ! back.strobeLimit && back.lightAdvice);
        CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
        CHECK (Show::fromVar (parsed, back, err) && back.strobeLimit);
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
    show.presets[0].values[9] = 255;    // the par lit (a dark one moves in black)
    show.presets[1].values[9] = 255;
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

    // the movement range: the looks' span (tilt 110-150, pan 100-140) spread over 0-90 forwards and 0-90 to one side,
    // on a head that tilts 180 and pans 540
    hc = Calibration {};
    hc.tiltRange = 180.0f;
    hc.rangeOn = true;
    hc.tiltFrom = 0.0f;  hc.tiltTo = 90.0f;
    hc.panFrom = 0.0f;   hc.panTo = 90.0f;
    hc.lookTiltLo = 110; hc.lookTiltHi = 150;
    hc.lookPanLo = 100;  hc.lookPanHi = 140;
    auto corr3 = show.buildCorrections();
    DmxFrame r {};
    r[9] = 100; r[10] = 77; r[11] = 110; r[12] = 99;    // the low ends: at the audience, straight up (fine channels 0)
    corr3.apply (r);
    CHECK (r[9] == 128 && r[11] == 128 && r[10] == 0 && r[12] == 0);
    r[9] = 140; r[11] = 150;                            // the high ends: 90 to the side (540: +43), 90 forwards (180: +128)
    corr3.apply (r);
    CHECK (std::abs ((int) r[9] - (128 + 43)) <= 1 && r[11] == 255);
    r[9] = 120; r[11] = 130;                            // a little sway in the looks: half way and more in the range
    corr3.apply (r);
    CHECK (std::abs ((int) r[9] - (128 + 21)) <= 1 && std::abs ((int) r[11] - (128 + 64)) <= 1);
    r[11] = 20;                                         // beyond the span: the range's end, not further
    corr3.apply (r);
    CHECK (r[11] == 128);
    CHECK (! hc.isDefault());
    // the stage view sees the same angles
    CHECK (std::abs (hc.rangedTiltDeg (130.0f) - 45.0f) < 0.01f && std::abs (hc.rangedPanDeg (140.0f) - 90.0f) < 0.01f);
    // saved and loaded
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back3;
    CHECK (Show::fromVar (parsed, back3, err));
    const auto& bc = back3.fixtures[1].cal;
    CHECK (bc.rangeOn && bc.tiltTo == 90.0f && bc.panTo == 90.0f && bc.lookTiltLo == 110 && bc.lookPanHi == 140);
    // the span a head's looks use: looks that move it, their effects' tops; looks that leave it alone don't count
    for (auto& p : show.presets) p.clear();
    show.presets[3].values[9] = 90;  show.presets[3].values[11] = 120;
    show.presets[4].values[9] = 160; show.presets[4].values[11] = 128;
    show.presets[4].fx[11] = { FxShape::Sine, 175, 8.0f, 0.0f };
    const auto span = show.lookSpanOf (1);
    CHECK (span[0] == 120 && span[1] == 175 && span[2] == 90 && span[3] == 160);

    // the set-up's helpers: what goes out for a look value, and back; plain, then with a range, then the range lifted
    {
        Calibration k;
        k.panInvert = true; k.panOffset = -20; k.tiltOffset = 12;
        CHECK (k.sentPan (128.0f) == 255 - 128 - 20 && k.sentTilt (128.0f) == 140);
        CHECK (std::abs (k.lookForSentPan ((float) k.sentPan (100.0f)) - 100.0f) < 0.01f);
        CHECK (std::abs (k.lookForSentTilt ((float) k.sentTilt (170.0f)) - 170.0f) < 0.01f);
        k.rangeOn = true; k.tiltRange = 180.0f; k.tiltFrom = 0.0f; k.tiltTo = 90.0f; k.lookTiltLo = 110; k.lookTiltHi = 150;
        CHECK (k.sentTilt (130.0f) == 128 + 64 + 12);      // half way in the span: 45 of 180 degrees, +64; then the offset
        CHECK (std::abs (k.lookForSentTilt ((float) k.sentTilt (130.0f)) - 130.0f) < 0.5f);
        k.rangePaused = true;                               // lifted by the set-up: the look value goes out as it is
        CHECK (! k.ranged() && k.sentTilt (130.0f) == 142);
        // the flip check (half a turn in so many steps) and the level step (a quarter turn of tilt)
        CHECK (std::abs (panRangeFromHalfTurn (85) - 540.0f) < 0.1f && std::abs (panRangeFromHalfTurn (-128) - 358.6f) < 0.1f);
        CHECK (std::abs (tiltRangeFromLevel (85) - 270.0f) < 0.1f && tiltRangeFromLevel (1) == 360.0f && panRangeFromHalfTurn (1000) == 90.0f);
    }
    // a head's aims stay where the real head lands when its calibration changes (they were set by looking at it)
    {
        hc = Calibration {};
        show.fixtures[1].aims.clear();
        show.setAim (1, "Singer", { 100, 170 });
        show.setAim (1, "Drummer", { 150, 95 });
        CHECK (! show.keepAims (1, hc));                    // nothing changed
        auto before = hc;
        hc.panInvert = true; hc.panOffset = 5; hc.tiltOffset = -8;
        CHECK (show.keepAims (1, before));
        auto singer = show.fixtures[1].aims["Singer"], drummer = show.fixtures[1].aims["Drummer"];
        CHECK (hc.sentPan ((float) singer.pan) == before.sentPan (100.0f) && hc.sentTilt ((float) singer.tilt) == before.sentTilt (170.0f));
        CHECK (hc.sentPan ((float) drummer.pan) == before.sentPan (150.0f) && hc.sentTilt ((float) drummer.tilt) == before.sentTilt (95.0f));
        // a movement range set later: the spots still land where they did (to within a step)
        before = hc;
        const int panOut = before.sentPan ((float) singer.pan), tiltOut = before.sentTilt ((float) singer.tilt);
        hc.rangeOn = true; hc.tiltFrom = -40.0f; hc.tiltTo = 90.0f; hc.panFrom = -90.0f; hc.panTo = 90.0f;
        hc.lookTiltLo = 60; hc.lookTiltHi = 220; hc.lookPanLo = 40; hc.lookPanHi = 216;
        show.keepAims (1, before);
        singer = show.fixtures[1].aims["Singer"];
        CHECK (std::abs (hc.sentPan ((float) singer.pan) - panOut) <= 2 && std::abs (hc.sentTilt ((float) singer.tilt) - tiltOut) <= 2);
        // one it can't reach any more is held at the edge
        before = hc;
        hc.rangeOn = false; hc.tiltOffset = 200;
        show.keepAims (1, before);
        CHECK (show.fixtures[1].aims["Singer"].tilt >= 0 && show.fixtures[1].aims["Singer"].tilt <= 255);
        // set up: saved; the range lifted: not saved
        hc.aligned = true; hc.rangePaused = true;
        CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
        Show back4;
        CHECK (Show::fromVar (parsed, back4, err));
        CHECK (back4.fixtures[1].cal.aligned && ! back4.fixtures[1].cal.rangePaused && ! Calibration {}.aligned);
        // what the set-up lifts goes to the light as it is
        hc = Calibration {}; hc.rangeOn = true; hc.tiltRange = 180.0f; hc.tiltFrom = 0.0f; hc.tiltTo = 90.0f; hc.lookTiltLo = 110; hc.lookTiltHi = 150;
        hc.rangePaused = true;
        auto corr5 = show.buildCorrections();
        DmxFrame q {};
        q[11] = 130;
        corr5.apply (q);
        CHECK (q[11] == 130);
    }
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
    // the factory pads' first page: the drum hits first, the blackouts (to the next downbeat, and held) last
    CHECK (band.flashes[0].name == "Kick" && band.flashes[1].name == "Snare" && band.flashes[2].name == "Big hit" && band.flashes[2].bump);
    CHECK (band.flashes[6].name == "Blackout to the 1" && band.flashes[6].toDownbeat && band.flashes[6].part == FlashPart::Look);
    CHECK (band.flashes[7].name == "Blackout" && ! band.flashes[7].toDownbeat);
    for (int i = 0; i < 8; ++i) CHECK (band.flashes[(size_t) i].name != "Blinder" && ! band.flashes[(size_t) i].name.startsWith ("Strobe"));
    auto kick = band.flashes[0];   // pad 1: Kick
    band.rebuildFactoryLooks();
    CHECK (band.flashes[0].fixtures == kick.fixtures);   // flash pads keep their lights too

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
    CHECK (other.flashes[0].fixtures == std::vector<int> { 4 });   // Kick: the light behind the drummer (the wash)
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
        CHECK (tx.send (frame, 2, err));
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
        CHECK (tx.send (frame, 1, err));
        std::vector<uint8_t> one (1024);
        CHECK (rx.waitUntilReady (true, 2000) == 1 && rx.read (one.data(), 1024, false) > 0);
        CHECK (rx.waitUntilReady (true, 150) == 0);
        // a light on universe 5: five packets, the fifth with its channel, as the first universe + 4
        DmxFrame five {};
        five[(size_t) (4 * kUniverse + 9)] = 77;
        CHECK (tx.send (five, 5, err));
        std::vector<uint8_t> last;
        for (int k = 0; k < 5; ++k)
        {
            last.assign (1024, 0);
            CHECK (rx.waitUntilReady (true, 2000) == 1);
            last.resize ((size_t) juce::jmax (0, rx.read (last.data(), (int) last.size(), false)));
        }
        if (mode == OutputMode::ArtNet) CHECK (last.size() == 530 && last[14] == 8 && last[18 + 9] == 77);
        else                            CHECK (last.size() == 638 && last[114] == 8 && last[126 + 9] == 77);
    }

    // sACN's priority: in the packet, kept with the show, said in the status
    {
        const auto hi = netdmx::e131 (1, 1, ch.data(), cid, "Hedron", 150);
        CHECK (hi[108] == 150);
        Show pr = Show::demoRig();
        pr.output.mode = OutputMode::Sacn;
        pr.output.sacnPriority = 150;
        Show back;
        juce::String e2;
        CHECK (Show::fromVar (pr.toVar(), back, e2) && back.output.sacnPriority == 150);
        NetDmxSender tx;
        OutputSettings os;
        os.mode = OutputMode::Sacn; os.deviceName = "127.0.0.1"; os.sacnPriority = 150;
        CHECK (tx.open (os, e2) && tx.describe().endsWith ("priority 150"));
    }

    // eight universes: a light on universe 5 has its channels there; the box can't reach it, Art-Net can
    {
        Show u = Show::demoRig();
        u.fixtures[0].universe = 5;
        u.fixtures[0].address = 10;
        CHECK (u.fixtures[0].firstChannel() == 4 * kUniverse + 9 && u.fixtures[0].firstChannel() < kChannels);
        u.output.mode = OutputMode::MidiDevice;
        CHECK (u.patchProblems().contains ("is on universe 5: only Art-Net and sACN send past universe 2"));
        u.output.mode = OutputMode::ArtNet;
        CHECK (! u.patchProblems().contains ("universe 5"));
        // a look's values past universe 2 are saved and read back; a look on two universes is saved as before (1024)
        u.presets[0].values[(size_t) (4 * kUniverse + 9)] = 200;
        Show back;
        juce::String e3;
        CHECK (Show::fromVar (u.toVar(), back, e3));
        CHECK (back.fixtures[0].universe == 5 && back.presets[0].values[(size_t) (4 * kUniverse + 9)] == 200);
        const auto text = juce::JSON::toString (Show::demoRig().toVar());
        const auto v = juce::JSON::parse (text).getProperty ("presets", {})[0].getProperty ("values", {}).toString();
        CHECK (v.length() == 1368);   // (base64 of 1024 bytes)
        // the box's encoder sends nothing past universe 2
        OutputSettings box;
        box.mode = OutputMode::MidiDevice;
        juce::MidiMessage m;
        CHECK (MidiDmxEncoder::messageFor (box, 2 * kUniverse + 5, 64, m) == false);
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

    // a fade in: pressed, it comes up over 2 beats; let go halfway, it fades out from halfway; a blackout pad with
    // both fades the lights to black and back
    show.flashes[1].attackBeats = 2.0f;
    Engine a;
    c.dtSeconds = 0.0;
    a.setFlash (1, true);
    a.compute (show, intensity, 1.0f, false, c, f);     // just pressed: nothing yet
    CHECK (f[9] == 0);
    c.dtSeconds = 1.0;
    a.compute (show, intensity, 1.0f, false, c, f);     // one beat: half way up
    CHECK (f[9] == 100);
    a.setFlash (1, false);
    c.dtSeconds = 0.0;
    a.compute (show, intensity, 1.0f, false, c, f);     // let go at half: fades out from there
    CHECK (f[9] == 100);
    c.dtSeconds = 0.5;
    a.compute (show, intensity, 1.0f, false, c, f);     // 2 beats from full = 1 beat from half: half a beat later, a quarter
    CHECK (f[9] == 50);
    a.setFlash (1, true);                               // pressed again while fading: back up from a quarter, no dip
    c.dtSeconds = 0.0;
    a.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 50);
    c.dtSeconds = 3.0;
    a.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 200);

    show.presets[0].values[9] = 200;                    // a blackout pad: Par B lit underneath, the pad's look dark
    show.presets[6].values[9] = 0;
    show.flashes[1].bump = false;
    Engine b;
    c.dtSeconds = 0.0;
    b.setFlash (1, true);
    b.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 200);                                // fading to black, not cut
    c.dtSeconds = 1.0;
    b.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 100);
    c.dtSeconds = 2.0;
    b.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 0);
    b.setFlash (1, false);
    c.dtSeconds = 0.0;
    b.compute (show, intensity, 1.0f, false, c, f);     // just let go: still black
    CHECK (f[9] == 0);
    c.dtSeconds = 1.0;
    b.compute (show, intensity, 1.0f, false, c, f);     // and back over its fade out
    CHECK (f[9] == 100);

    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    CHECK (Show::fromVar (parsed, back, err) && std::abs (back.flashes[1].attackBeats - 2.0f) < 0.001f);
}


static void testBlackoutToDownbeat()
{
    // a pad that holds until the next downbeat: a hit drawn or recorded on it lasts to the 1 of the next bar
    std::vector<GridLine> grid;
    for (int i = 0; i < 16; ++i) grid.push_back ({ i * 0.5, 1 + i / 4, i % 4 });   // 4/4 at 120: a bar every 2 s
    CHECK (std::abs (downbeatEnd (grid, 0.7, 0.8) - 2.0) < 1.0e-9);
    CHECK (std::abs (downbeatEnd (grid, 2.0, 2.1) - 4.0) < 1.0e-9);              // on a 1: to the next one
    CHECK (std::abs (downbeatEnd (grid, 7.6, 7.7) - 7.7) < 1.0e-9);              // past the grid: as it was
    std::array<bool, kNumFlashes> holds {};
    holds[7] = true;
    std::vector<PadHit> hits { { 1.5, 1.6, 7 }, { 1.5, 1.6, 2 }, { 1.75, 1.8, 7 }, { 2.5, 2.6, 7 } };
    holdToDownbeats (hits, grid, holds);
    CHECK (hits.size() == 3);                                                    // 1.75 starts while 1.5 still holds
    if (hits.size() == 3)
    {
        CHECK (hits[0].pad == 7 && std::abs (hits[0].end - 2.0) < 1.0e-9);
        CHECK (hits[1].pad == 2 && std::abs (hits[1].end - 1.6) < 1.0e-9);      // other pads stay as they are
        CHECK (hits[2].pad == 7 && std::abs (hits[2].start - 2.5) < 1.0e-9 && std::abs (hits[2].end - 4.0) < 1.0e-9);
    }
    // saved with the show
    Show show;
    show.flashes[7] = { "Blackout to the 1", 14, { 0 } };
    show.flashes[7].toDownbeat = true;
    Show back;
    juce::String err;
    CHECK (Show::fromVar (show.toVar(), back, err) && back.flashes[7].toDownbeat && ! back.flashes[6].toDownbeat);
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

static void testShowHealth()
{
    // three dim+RGB pars: two front (left, right), one behind the drums
    Show show;
    show.fixtures.push_back ({ "Front L", 3, 1 });
    show.fixtures.push_back ({ "Front R", 3, 10 });
    show.fixtures.push_back ({ "Drum", 3, 20 });
    show.fixtures[0].x = 0.2f;
    show.fixtures[1].x = 0.8f;
    show.fixtures[2].behindDrums = true;
    const auto& par = show.types[3];
    auto paint = [&] (int look, int fixture, int dim, int r, int g, int b)
    {
        const int base = show.fixtures[(size_t) fixture].firstChannel();
        auto& v = show.presets[(size_t) look].values;
        v[(size_t) (base + par.indexOfKind (ChannelKind::Dimmer))] = (uint8_t) dim;
        v[(size_t) (base + par.indexOfKind (ChannelKind::Red))] = (uint8_t) r;
        v[(size_t) (base + par.indexOfKind (ChannelKind::Green))] = (uint8_t) g;
        v[(size_t) (base + par.indexOfKind (ChannelKind::Blue))] = (uint8_t) b;
    };
    show.presets[0].name = "Everything white";
    for (int f = 0; f < 3; ++f) paint (0, f, 255, 255, 255, 255);
    show.presets[1].name = "Verse warm";                                   // the front warm and half, the drums red
    paint (1, 0, 120, 255, 150, 75); paint (1, 1, 120, 255, 150, 75); paint (1, 2, 200, 255, 0, 0);
    show.presets[2].name = "Red faces";                                    // front red, drums blue
    paint (2, 0, 255, 255, 0, 0); paint (2, 1, 255, 255, 0, 0); paint (2, 2, 255, 0, 0, 255);
    show.presets[3].name = "Blue faces";                                   // front blue, drums teal
    paint (3, 0, 200, 0, 0, 255); paint (3, 1, 200, 0, 0, 255); paint (3, 2, 200, 0, 200, 170);
    show.presets[4].name = "Purple drums";                                 // the front warm, the drums purple
    paint (4, 0, 150, 255, 150, 75); paint (4, 1, 150, 255, 150, 75); paint (4, 2, 150, 150, 0, 255);
    show.presets[5].name = "Orange";
    for (int f = 0; f < 3; ++f) paint (5, f, 150, 255, 76, 0);
    show.presets[6] = show.presets[1];
    show.presets[6].name = "Verse again";                                  // the same values under another name
    show.presets[7].name = "Strobe";
    for (int f = 0; f < 2; ++f) paint (7, f, 255, 255, 255, 255);
    show.presets[7].fx[(size_t) (show.fixtures[0].firstChannel() + par.indexOfKind (ChannelKind::Dimmer))] = { FxShape::Square, 255, 0.25f, 0.0f };

    // what tagLook measures for it
    {
        const auto full = tagLook (show, show.presets[0]);
        CHECK (full.bright > 0.99f && full.coverage > 0.99f && full.frontColour == "white");
        const auto verse = tagLook (show, show.presets[1]);
        CHECK (verse.frontColour == "warm" && verse.bright < 0.7f);
        CHECK (verse.colours.size() == 2 && verse.colourShares.size() == 2 && std::abs (verse.colourShares[0] + verse.colourShares[1] - 1.0f) < 1.0e-4f);
        CHECK (tagLook (show, show.presets[2]).frontColour == "red");
        CHECK (tagLook (show, show.presets[3]).frontColour == "blue");
    }

    TimelineLanes lanes;
    auto part = [&] (double from, double to, int preset, int song = -1) { lanes.parts.push_back ({ from, to, song, 0, 0, "x", preset }); };
    std::vector<HealthSong> songs {
        { "Loud", 0, 200 }, { "Rainbow", 200, 400 }, { "Faces", 400, 600 }, { "Late", 600, 800 }, { "Nothing", 800, 900 },
        { "Skipped", 900, 1000, -1, true }, { "Strobes", 1000, 1100, 4 } };
    part (0, 100, 0); part (100, 200, 0);                                  // full on all the way, one look
    part (200, 250, 2); part (250, 300, 3); part (300, 350, 4); part (350, 400, 5);   // five colours
    part (400, 520, 2); part (520, 600, 1);                                // red front for 60 %
    part (625, 700, 1); part (760, 800, 6);                                // starts late, a minute without a part, one look by its values
    part (1000, 1030, 7, 4); part (1030, 1100, 1, 4);                      // 30 s of strobe
    std::sort (lanes.parts.begin(), lanes.parts.end(), [] (const PartBlock& a, const PartBlock& b) { return a.start < b.start; });

    const auto h = showHealth (lanes, show, songs);
    auto linesOf = [&] (const juce::String& song)
    {
        for (const auto& s : h.songs) if (s.song == song) return s.lines;
        return std::vector<HealthLine> {};
    };
    auto has = [&] (const juce::String& song, HealthLine::Kind kind, const juce::String& textBit = {}, const juce::String& fixBit = {})
    {
        for (const auto& l : linesOf (song))
            if (l.kind == kind && l.text.contains (textBit) && l.fix.contains (fixBit)) return true;
        return false;
    };
    using K = HealthLine::Kind;
    CHECK (has ("Loud", K::NoContrast, "100 % of the song", "Try dimmer verses"));
    CHECK (has ("Loud", K::OneLook, "\"Everything white\""));
    CHECK (linesOf ("Loud").size() == 2 && linesOf ("Loud")[0].kind == K::NoContrast);    // brightness before sameness
    CHECK (has ("Rainbow", K::Colours, "5 colours", "Pick one palette"));
    CHECK (! has ("Rainbow", K::Faces));                                    // hard front colours for only half of it
    CHECK (! has ("Rainbow", K::NoContrast) && ! has ("Rainbow", K::OneLook));
    CHECK (has ("Faces", K::Faces, "red for 60 %", "Warm white or amber on the front lights"));
    CHECK (linesOf ("Faces").size() == 1);                                  // red and blue (and warm): no colour overload
    CHECK (has ("Late", K::Gaps, "first part starts 0:25 into the song", "Timeline tab"));
    CHECK (has ("Late", K::Gaps, "1:40-2:40 (60 s)"));
    CHECK (has ("Late", K::OneLook, "Every part plays the same look"));    // "Verse warm" and "Verse again" light the rig the same
    CHECK (linesOf ("Late").size() == 2);
    CHECK (has ("Nothing", K::Gaps, "No light parts at all"));
    CHECK (linesOf ("Skipped").empty());                                    // left out tonight: not judged
    CHECK (has ("Strobes", K::Strobe, "30 s", "one big moment"));
    CHECK (h.set.empty());                                                  // no look most songs share
    CHECK (h.songs.size() == 6 && h.songs[0].song == "Loud" && h.songs[5].song == "Strobes");   // in set order

    // a dim blue wash on the front doesn't light faces: not counted
    {
        show.presets[8].name = "Blue wash";
        paint (8, 0, 40, 0, 0, 255); paint (8, 1, 40, 0, 0, 255); paint (8, 2, 200, 0, 0, 255);
        CHECK (tagLook (show, show.presets[8]).frontColour == "blue" && tagLook (show, show.presets[8]).frontBright < 0.3f);
        TimelineLanes wash;
        wash.parts.push_back ({ 0, 120, -1, 0, 0, "Verse", 8 });
        wash.parts.push_back ({ 120, 180, -1, 1, 0, "Chorus", 1 });
        const auto w = showHealth (wash, show, { { "Wash", 0, 180 } });
        CHECK (w.songs.empty());
        show.presets[8].clear();
    }

    // a show that's fine: a verse, a chorus, white for the peak, in two colours
    {
        TimelineLanes good;
        good.parts.push_back ({ 0, 60, -1, 0, 0, "Verse", 1 });
        good.parts.push_back ({ 60, 90, -1, 1, 0, "Chorus", 2 });
        good.parts.push_back ({ 90, 150, -1, 0, 0, "Verse", 1 });
        good.parts.push_back ({ 150, 180, -1, 2, 0, "Peak", 0 });
        CHECK (showHealth (good, show, { { "Fine", 0, 185 } }).empty());
    }

    // the set: most songs play the same few looks
    {
        TimelineLanes same;
        std::vector<HealthSong> five;
        for (int i = 0; i < 5; ++i)
        {
            const double t = i * 100.0;
            five.push_back ({ "Song " + juce::String (i + 1), t, t + 100 });
            same.parts.push_back ({ t, t + 50, -1, 0, 0, "Verse", i == 4 ? 4 : 1 });
            same.parts.push_back ({ t + 50, t + 100, -1, 1, 0, "Chorus", i == 4 ? 5 : 2 });
        }
        const auto sh = showHealth (same, show, five);
        CHECK (sh.set.size() == 1 && sh.set[0].kind == HealthLine::Kind::FewLooks);
        if (! sh.set.empty())
        {
            CHECK (sh.set[0].text.contains ("4 of 5 songs play only the same 2 looks (\"Verse warm\" and \"Red faces\")"));
            CHECK (sh.set[0].fix.contains ("its own colours"));
        }
    }

    // quick on a big set: 16 songs of 28 parts each, measured a hundred times
    {
        TimelineLanes big;
        std::vector<HealthSong> many;
        for (int s = 0; s < 16; ++s)
        {
            const double t0 = s * 300.0;
            many.push_back ({ "Song " + juce::String (s), t0, t0 + 300.0, s });
            for (int p = 0; p < 28; ++p) big.parts.push_back ({ t0 + p * 10.0, t0 + p * 10.0 + 10.0, s, p % 6, 0, "x", (s + p) % 8 });
        }
        const auto started = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 100; ++i) (void) showHealth (big, show, many);
        CHECK (juce::Time::getMillisecondCounterHiRes() - started < 1000.0);   // well under 10 ms a check
    }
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

    // strobe per song: parts whose look strobes, hits on pads whose look strobes
    {
        auto st = show;
        const int dim = base + parB.indexOfKind (ChannelKind::Dimmer);
        st.presets[7].name = "Strobe";
        st.presets[7].values[(size_t) (base + parB.indexOfKind (ChannelKind::Red))] = 255;
        st.presets[7].fx[(size_t) dim] = { FxShape::Square, 255, 0.25f, 0.0f };
        st.flashes[1] = { "Strobe", 7, { 1 } };
        TimelineLanes l;
        l.itemSong = { 0, 1 };
        l.parts.push_back ({ 20.0, 30.0, 0, 2, 0, "C", 7 });           // 10 s of strobe look
        l.parts.push_back ({ 30.0, 40.0, 0, 0, 0, "A", 5 });
        l.hits.push_back ({ 30.5, 31.0, 1, 0 });                       // closer than a second: the same stretch
        auto uses = strobeUse (l, st);
        CHECK (uses.size() == 1 && uses[0].song == 0 && uses[0].stretches == 1 && std::abs (uses[0].seconds - 11.0) < 1.0e-6);
        CHECK (! tooMuchStrobe (uses[0]));
        l.hits.push_back ({ 35.0, 36.0, 1, 0 });
        l.hits.push_back ({ 38.0, 38.5, 1, 0 });
        l.hits.push_back ({ 39.0, 39.5, 0, 0 });                       // the blinder isn't a strobe
        l.hits.push_back ({ 70.0, 72.0, 1, 1 });                       // the other song's
        uses = strobeUse (l, st);
        CHECK (uses.size() == 2 && uses[0].song == 0 && uses[0].stretches == 3 && tooMuchStrobe (uses[0]));
        CHECK (uses[1].song == 1 && uses[1].stretches == 1 && ! tooMuchStrobe (uses[1]));
        l.hits.back().muted = true;                                    // a muted hit doesn't play
        CHECK (strobeUse (l, st).size() == 1);
    }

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
    applyRehearsalLights (sh, out);
    // RGBW: full dimmer, white full, warmed by red over green, no blue; strobe, program and speed off
    CHECK (out[0] == 255 && out[4] == 255 && out[1] > out[2] && out[3] == 0 && out[5] == 0 && out[6] == 0 && out[7] == 0);
    // the Ignition: pure white (everything full), strobe and program off
    CHECK (out[8] == 255 && out[9] == 255 && out[10] == 255 && out[11] == 255 && out[12] == 255 && out[13] == 0 && out[14] == 0);
    // a bar without white: warm white from its colours
    CHECK (out[16] == 255 && out[17] == 0 && out[18] == 255 && out[19] > out[20] && out[20] > 0);
    // a moving head: dark where it points (pan, tilt and the wheel as they were)
    CHECK (out[24] == 77 && out[26] == 77 && out[29] == 0 && out[30] == 0 && out[31] == 77);
}

/** A small rig for the lights between songs: an RGBW par at the front (1-8), an RGB par at the back (9-11), a moving
    head (12-19), a strobe (20-21) and a hazer (22-23). */
static Show standStillRig()
{
    Show sh;
    FixtureType rgbw;  rgbw.name = "RGBW Par";
    rgbw.channels = { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Strobe, ChannelKind::Program, ChannelKind::Speed };
    FixtureType rgb;   rgb.name = "RGB Par";
    rgb.channels = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue };
    FixtureType head;  head.name = "Moving head"; head.shape = FixtureShape::MovingHead;
    head.channels = { ChannelKind::Pan, ChannelKind::PanFine, ChannelKind::Tilt, ChannelKind::TiltFine, ChannelKind::Speed, ChannelKind::Dimmer, ChannelKind::Strobe, ChannelKind::ColorWheel };
    FixtureType strobe; strobe.name = "Strobe"; strobe.shape = FixtureShape::Strobe;
    strobe.channels = { ChannelKind::Dimmer, ChannelKind::Strobe };
    FixtureType hazer; hazer.name = "Hazer"; hazer.shape = FixtureShape::Haze;
    hazer.channels = { ChannelKind::Haze, ChannelKind::Fan };
    sh.types = { rgbw, rgb, head, strobe, hazer };
    auto add = [&sh] (const char* name, int type, int address, FixtureRole role, float x)
    {
        Fixture f; f.name = name; f.typeIndex = type; f.address = address; f.role = role; f.x = x;
        sh.fixtures.push_back (f);
    };
    add ("Front", 0, 1, FixtureRole::Front, 0.3f);
    add ("Back", 1, 9, FixtureRole::Back, 0.7f);
    add ("Head", 2, 12, FixtureRole::Head, 0.5f);
    add ("Strobe", 3, 20, FixtureRole::Centre, 0.5f);
    add ("Hazer", 4, 22, FixtureRole::Centre, 0.9f);
    return sh;
}

static void testBetweenSongsLook()
{
    // the between-songs look, made from roles: a warm front wash at about 45 %, the back light low and warm, heads,
    // the strobe dark; where the head points and the haze stay as the show has them
    auto sh = standStillRig();
    std::array<uint8_t, kChannels> v {};
    ChannelMask keep {};
    StandStill::buildBetweenLook (sh, v, keep);
    CHECK (v[0] == 115);                                         // the front's dimmer: 45 %
    CHECK (v[4] == 255 && v[1] > v[2] && v[3] == 0);             // warm white: white full, red over green, no blue
    CHECK (v[5] == 0 && v[6] == 0 && v[7] == 0);                 // no strobe, program, speed
    CHECK (v[8] > 0 && v[8] < 60 && v[9] > v[10] && v[10] > 0); // the back: an RGB par without a dimmer, low warm white
    CHECK (v[8] < v[0]);
    CHECK (v[16] == 0 && v[17] == 0);                            // the head's dimmer and strobe
    CHECK (keep[11] && keep[12] && keep[13] && keep[14] && keep[15] && ! keep[16]);   // its pan, tilt, speed stay
    CHECK (v[19] == 0 && v[20] == 0);                            // the strobe dark
    CHECK (keep[21] && keep[22]);                                // the hazer alone
    // no greens or yellows: green never above red, and well under it
    CHECK (v[2] < v[1] && v[9] < v[8]);

    // a rig of front pars only: they get the front wash (the back light's stand-ins are lit by the front op after it)
    Show fronts;
    fronts.types = { sh.types[0] };
    Fixture f; f.name = "Par"; f.typeIndex = 0; f.address = 1; f.role = FixtureRole::Front;
    fronts.fixtures.push_back (f);
    StandStill::buildBetweenLook (fronts, v, keep);
    CHECK (v[0] == 115);
    // no lights: nothing
    Show none;
    StandStill::buildBetweenLook (none, v, keep);
    CHECK (std::all_of (v.begin(), v.end(), [] (uint8_t x) { return x == 0; }));
}

static void testStandStillFades()
{
    auto sh = standStillRig();
    ChannelMask intensity, patched;
    sh.buildMasks (intensity, patched);
    auto& p = sh.presets[0];
    p.values.fill (0);
    p.values[0] = 255; p.values[1] = 255;             // the front: a full red chorus
    p.values[8] = 255;                                // the back: red
    p.values[11] = 200; p.values[13] = 60;            // the head points somewhere,
    p.values[16] = 255;                               // and is on
    p.values[21] = 180;                               // haze
    StandStill still;
    still.rebuild (sh);
    Engine e;
    e.setStandStill (&still);
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.05;
    auto run = [&] (double seconds, float master = 1.0f, bool blackout = false)
    {
        for (double t = 0.0; t < seconds - 1.0e-9; t += c.dtSeconds) e.compute (sh, intensity, master, blackout, c, f);
    };
    run (0.5);
    CHECK (f[0] == 255 && f[16] == 255 && still.shownWeight() == 0.0f);   // the show, untouched

    // the song is over: about 2.5 s to the between-songs look
    still.set (StandStill::Mode::Between);
    run (1.25);
    CHECK (f[0] < 255 && f[0] > 115 && f[16] > 0 && f[16] < 255);         // on its way
    CHECK (still.shownWeight() > 0.3f && still.shownWeight() < 0.7f);
    run (1.4);
    CHECK (f[0] == 115 && f[4] == 255 && f[16] == 0);                     // there
    CHECK (f[11] == 200 && f[13] == 60 && f[21] == 180);                  // the head still points there, the haze stays
    CHECK (still.shownWeight() == 1.0f);
    // the master and the blackout still rule it
    run (0.05, 0.5f);
    CHECK (f[0] == 58);
    run (0.05, 1.0f, true);
    CHECK (f[0] == 0);
    run (0.05);

    // a part picked meanwhile changes nothing on stage (the look underneath changes)
    sh.presets[1] = sh.presets[0];
    sh.presets[1].values[1] = 0; sh.presets[1].values[3] = 255;           // a blue look
    e.requestPreset (1);
    run (0.5);
    CHECK (f[0] == 115 && f[3] == 0);

    // PLAY: back to the show in about a second, from where the lights are
    still.set (StandStill::Mode::Show);
    run (0.5);
    CHECK (f[0] > 115 && f[0] < 255);
    run (0.6);
    CHECK (f[0] == 255 && f[3] == 255 && f[16] == 255 && still.shownWeight() == 0.0f);

    // a song that ends dark: a second to black, the head still where it was
    still.set (StandStill::Mode::Dark);
    run (1.1);
    CHECK (f[0] == 0 && f[3] == 0 && f[16] == 0 && f[11] == 200 && f[21] == 180);
    // and from dark to the between-songs look (a STOP after it)
    still.set (StandStill::Mode::Between);
    run (2.6);
    CHECK (f[0] == 115);
    // the same mode again changes nothing (no new fade)
    still.set (StandStill::Mode::Between);
    run (0.05);
    CHECK (f[0] == 115 && still.shownWeight() == 1.0f);
}

static void testWorkLightAndLimit()
{
    // the Work light: a clean white at 80 % on every light that can show it; heads dark where they point, the strobe
    // off, the hazer as it is
    auto sh = standStillRig();
    DmxFrame out {};
    out.fill (77);
    applyWorkLight (sh, out, 0.8f);
    CHECK (out[0] == 204 && out[1] == 255 && out[2] == 255 && out[3] == 255 && out[4] == 255);   // dimmer 80 %, white
    CHECK (out[5] == 0 && out[6] == 0 && out[7] == 77);                                         // strobe, program off; speed (a head's pace) alone
    CHECK (out[8] == 204 && out[9] == 204 && out[10] == 204);                                    // no dimmer: the colours
    CHECK (out[11] == 77 && out[13] == 77 && out[15] == 77 && out[16] == 0 && out[17] == 0);     // the head: dark, pointing
    CHECK (out[19] == 0 && out[20] == 0);                                                        // the strobe off
    CHECK (out[21] == 77 && out[22] == 77);                                                      // the hazer

    // the brightness limit: every light's brightness (the master's channels) scaled, colours and positions alone
    ChannelMask intensity, patched;
    sh.buildMasks (intensity, patched);
    DmxFrame f {};
    f.fill (200);
    applyBrightnessLimit (intensity, 0.7f, f);
    CHECK (f[0] == 140 && f[1] == 200);           // a dimmer: scaled; its colour: as it was
    CHECK (f[8] == 140 && f[9] == 140);           // no dimmer: the colours scaled (the mix stays)
    CHECK (f[11] == 200 && f[16] == 140);         // the head's pan alone, its dimmer scaled
    DmxFrame g = f;
    applyBrightnessLimit (intensity, 1.0f, g);
    CHECK (g == f);
    applyBrightnessLimit (intensity, 0.35f, g);
    CHECK (g[0] == 49);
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
    r = parsePartMarker ("Breakdown dark slow");
    CHECK (r.name == "Breakdown" && r.black && ! r.dim && r.speed > 1.5f);
    r = parsePartMarker ("Verse 2 dim");
    CHECK (r.name == "Verse" && r.dim && ! r.black);
    r = parsePartMarker ("Verse 1 silhouette red");
    CHECK (r.name == "Verse" && r.silhouette && r.colours[0] == "red" && r.targets.empty());

    // made looks: quiet when calm, the whole rig only for energy 4 and 5
    {
        auto rolesOf = [] (const LookSpec& spec)
        {
            std::map<FixtureRole, int> levels;   // role -> its dimmer level
            for (const auto& op : spec.ops) if (op.type == LookOp::Type::Colour) levels[op.role] = op.level;
            return levels;
        };
        auto motionsOf = [] (const LookSpec& spec)
        {
            int fx = 0;
            for (const auto& op : spec.ops) fx += op.type == LookOp::Type::Fx ? 1 : 0;
            return fx;
        };
        const PartRequest plain;
        auto e1 = rolesOf (composeLook (plain, { "blue", "purple" }, 1));
        CHECK (e1.size() == 2 && e1.count (FixtureRole::Back) && e1.count (FixtureRole::Front));
        for (auto [role, level] : e1) CHECK (level >= 76 && level <= 128);             // 30-50 %
        CHECK (motionsOf (composeLook (plain, { "blue" }, 1)) == 0);                   // still
        auto e2 = rolesOf (composeLook (plain, { "blue" }, 2));
        CHECK (e2.size() == 3 && ! e2.count (FixtureRole::Centre) && ! e2.count (FixtureRole::Head));
        CHECK (motionsOf (composeLook (plain, { "blue" }, 2)) == 0);
        auto e3 = rolesOf (composeLook (plain, { "blue" }, 3));
        CHECK (e3.size() == 3 && ! e3.count (FixtureRole::Head));
        for (int e : { 4, 5 })
        {
            auto loud = rolesOf (composeLook (plain, { "blue" }, e));
            CHECK (loud.size() == 5 && loud.count (FixtureRole::Head));                // the whole rig
            CHECK (motionsOf (composeLook (plain, { "blue" }, e)) > 0);
        }
        CHECK (rolesOf (composeLook (plain, { "blue" }, 5))[FixtureRole::Front] == 255);
        CHECK (rolesOf (composeLook (plain, { "blue" }, 3))[FixtureRole::Front] < 200);
        // asked for: movement on a calm part
        CHECK (motionsOf (composeLook (parsePartMarker ("Intro 1 chase"), { "blue" }, 1)) > 0);
        // a silhouette: the drums' backlight, the front nearly dark, nothing else
        auto sil = rolesOf (composeLook (parsePartMarker ("Verse silhouette"), { "red", "blue" }, 2));
        CHECK (sil.size() == 2 && sil[FixtureRole::Back] >= 170 && sil[FixtureRole::Front] <= 40);
        // dark: black, with a fade
        const auto black = composeLook (parsePartMarker ("Stop dark"), { "red" }, 3);
        CHECK (black.ops.empty() && std::abs (black.fadeBeats - 2.0f) < 1.0e-4f);
        CHECK (composeLook (parsePartMarker ("Stop dark slow"), { "red" }, 3).fadeBeats > 3.0f);
        // dim: the same lights, dimmer
        CHECK (rolesOf (composeLook (parsePartMarker ("Verse dim"), { "red" }, 2))[FixtureRole::Back] < e2[FixtureRole::Back]);
    }

    // the band show (in the public source): quiet calm parts, the strobe budget, the cue to black
    {
        juce::var root;
        Show band;
        juce::String error;
        CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk()
               && Show::fromVar (root, band, error));
        auto lookOf = [&] (const AutoPart& p) { return p.preset >= 0 ? band.presets[(size_t) p.preset] : band.renderSpec (p.spec); };
        auto tagsOf = [&] (const AutoPart& p) { return tagLook (band, lookOf (p)); };
        std::vector<PartRequest> reqs;
        for (auto m : { "Intro 1", "Verse 2", "Pre 3", "Chorus 4", "Peak 5", "Solo 5", "Breakdown dark", "Last chorus 5", "Outro 1" })
            reqs.push_back (parsePartMarker (m));
        const auto plan = planParts (band, reqs, "Some Song");
        CHECK (plan.size() == reqs.size());
        if (plan.size() == reqs.size())
        {
            for (int i : { 0, 1, 8 })   // calm: still, no heads, little of the rig and dim
            {
                const auto t = tagsOf (plan[(size_t) i]);
                CHECK (t.motion == Motion::Still && ! t.heads && t.coverage * t.level <= 0.45f && t.roles <= (i == 1 ? 3 : 2));
            }
            int strobes = 0;
            for (const auto& p : plan) strobes += tagsOf (p).motion == Motion::Strobe ? 1 : 0;
            CHECK (strobes <= 1);                                                       // once a song at most
            CHECK (tagsOf (plan[3]).motion != Motion::Strobe);                          // energy 4: never
            const auto t4 = tagsOf (plan[3]);
            CHECK (t4.motion != Motion::Still && t4.coverage * t4.level > 0.4f);        // loud parts move, and light a lot
            CHECK (plan[6].preset < 0 && plan[6].spec.ops.empty() && ! lightsSomething (band, lookOf (plan[6])));
            CHECK (plan[6].spec.fadeBeats > 0.0f);                                      // a fade to black
        }
        // the strobe budget: an energy 5 part that comes three times doesn't strobe; a marker that asks for it does
        const auto again = planParts (band, { parsePartMarker ("Peak 5 white") }, "Some Song", { 3 });
        CHECK (again.size() == 1 && tagsOf (again[0]).motion != Motion::Strobe);
        const auto asked = planParts (band, { parsePartMarker ("Solo 3 red strobe") }, "Some Song", { 2 });
        CHECK (asked.size() == 1 && tagsOf (asked[0]).motion == Motion::Strobe);
        // a fast random flicker ("Lightning", 1/16) strobes: it counts against the strobe budget
        for (const auto& look : band.presets)
            if (look.name == "Lightning") CHECK (tagLook (band, look).motion == Motion::Strobe);
        // calm parts light enough to see the band: not a nearly black look
        for (int i : { 0, 1, 8 })
            if ((size_t) i < plan.size()) CHECK (tagsOf (plan[(size_t) i]).level >= 0.25f);
        // "Another look" for a dark part: only black
        const auto ranked = rankLooks (band, parsePartMarker ("End dark"), { "red" }, 2);
        CHECK (ranked.size() == 1 && ranked[0].preset < 0 && ranked[0].spec.ops.empty());
        // a verse can be a silhouette ("Another look" offers it)
        const auto verse = rankLooks (band, parsePartMarker ("Verse 2"), { "red", "blue" }, 2);
        CHECK (std::any_of (verse.begin(), verse.end(), [] (const AutoPart& a) { return a.preset < 0 && a.spec.name.contains ("silhouette"); }));
    }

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
        CHECK (motionOf (plan[0]) == Motion::Still);                                            // calm: still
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
            std::printf ("%-24s -> %-40s %s  [%s, E%d, %s%s, lit %.0f%% at %.0f%%%s] score %.1f\n", p.request.text.toRawUTF8(),
                         (p.preset >= 0 ? look.name : p.spec.name).toRawUTF8(), p.preset >= 0 ? "library" : "made   ",
                         t.colours.joinIntoString ("/").toRawUTF8(), t.energy, motionName (t.motion).toRawUTF8(), t.spread ? " spread" : "",
                         t.coverage * 100.0f, t.level * 100.0f, t.heads ? ", heads" : "", p.score);
            std::printf ("%28s roles lit: %d\n", "", t.roles);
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

static int typeNamed (const Show& s, const juce::String& name)
{
    for (int i = 0; i < (int) s.types.size(); ++i) if (s.types[(size_t) i].name == name) return i;
    return -1;
}

static void testTrims()
{
    // an RGB par in front (no dimmer, at 1), a dim+RGB par at the back (at 10), a moving head (spot 9ch at 30)
    auto show = makeShow();
    show.fixtures[0].role = FixtureRole::Front;
    show.fixtures[1].role = FixtureRole::Back;
    const int spot = typeNamed (show, "Moving head spot (9ch)");
    CHECK (spot >= 0);
    if (spot < 0) return;
    Fixture head { "Head", spot, 30 };
    head.x = 0.2f;
    show.fixtures.push_back (head);
    const int headDim = 29 + 5;   // Pan, PanFine, Tilt, TiltFine, Speed, Dimmer
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);

    auto& p = show.presets[0];
    p.values[0] = 200; p.values[1] = 100;            // front: orange-ish, no dimmer
    p.values[9] = 100; p.values[10] = 255;           // back: dimmer 100, red
    p.values[(size_t) headDim] = 200;
    p.values[29] = 77;                                // the head's pan: not brightness

    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.01;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[0] == 200 && f[1] == 100 && f[9] == 100 && f[(size_t) headDim] == 200);   // all at 100 %: as the look says

    show.trims[(size_t) FixtureRole::Front] = 0.5f;
    show.trims[(size_t) FixtureRole::Back] = 1.5f;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[0] == 100 && f[1] == 50);              // front down: the colour carries it (no dimmer)
    CHECK (f[9] == 150 && f[10] == 255);            // back up: its dimmer, the colour stays
    CHECK (f[(size_t) headDim] == 200 && f[29] == 77);   // the heads untouched, pan never trimmed

    // before the master: the master scales what the trims made
    e.compute (show, intensity, 0.5f, false, c, f);
    CHECK (f[0] == 50 && f[9] == 75);

    // up on a light without a dimmer: only until its brightest colour is at full, so the colour stays the same
    show.trims[(size_t) FixtureRole::Front] = 1.5f;
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[0] == 255 && f[1] == 128);

    // after the pads: a pad's light is trimmed too (a flash at full on the back is 150 % of it, clipped at full)
    show.presets[5].values[9] = 120;
    show.flashes[3] = { "Back hit", 5, { 1 } };
    show.trims[(size_t) FixtureRole::Back] = 0.5f;
    e.setFlash (3, true);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[9] == 60);
    e.setFlash (3, false);

    // saved with the show (only the ones that aren't 100 %), and read back
    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (std::abs (back.trims[(size_t) FixtureRole::Front] - 1.5f) < 1.0e-4f && std::abs (back.trims[(size_t) FixtureRole::Back] - 0.5f) < 1.0e-4f
           && back.trims[(size_t) FixtureRole::Bar] == 1.0f);
    CHECK (! juce::JSON::toString (makeShow().toVar()).contains ("\"trims\""));
    CHECK (trimsFromVar (juce::JSON::parse ("{\"front\": 9}"))[(size_t) FixtureRole::Front] == kMaxTrim);   // out of range: the most there is
}

static void testHeadPositions()
{
    Show show;
    const int spot = typeNamed (show, "Moving head spot (9ch)");
    CHECK (spot >= 0);
    if (spot < 0) return;
    Fixture l { "Head L", spot, 1 }, r { "Head R", spot, 20 };
    l.x = 0.2f; r.x = 0.8f;
    show.fixtures = { l, r };
    const int panL = 0, tiltL = 2, panR = 19, tiltR = 21;

    CHECK (show.headPositions == defaultHeadPositions() && show.headPositions.contains ("Singer") && show.headPositions.size() <= kMaxHeadPositions);
    CHECK (show.aimedPositions().isEmpty());
    CHECK (show.headPosition ("singer") == "Singer" && show.headPosition ("nobody").isEmpty());

    // not aimed yet: a first guess from the name and the head's side (towards the middle for the singer)
    auto singer = Show::positionLook ("Singer");
    auto p = show.renderSpec (singer);
    const auto gl = headPositionGuess ("Singer", 'L'), gr = headPositionGuess ("Singer", 'R');
    CHECK (p.values[panL] == gl.pan && p.values[tiltL] == gl.tilt && p.values[panR] == gr.pan && p.values[tiltR] == gr.tilt);
    CHECK (gl.pan < 128 && gr.pan > 128);
    CHECK (headPositionGuess ("Up", 'L').pan == 128 && headPositionGuess ("Up", 'L').tilt == 128);

    // aimed: each head where it was aimed
    show.setAim (0, "Singer", { 100, 170 });
    show.setAim (1, "Singer", { 150, 160 });
    p = show.renderSpec (singer);
    CHECK (p.values[panL] == 100 && p.values[tiltL] == 170 && p.values[panR] == 150 && p.values[tiltR] == 160);
    CHECK (show.aimedPositions() == juce::StringArray { "Singer" });
    CHECK (show.aimFor (0, "Audience").pan == headPositionGuess ("Audience", 'L').pan);

    // a pad that aims the heads there: only where they point, with its look in My looks, following the aims
    const int pad = show.addPositionPad ("Singer");
    CHECK (pad == 0);
    if (pad < 0) return;
    const int slot = show.flashes[(size_t) pad].preset;
    CHECK (isUserPreset (slot) && show.flashes[(size_t) pad].part == FlashPart::Position && show.flashes[(size_t) pad].name == "Heads: Singer");
    CHECK (show.flashes[(size_t) pad].fixtures == std::vector<int> ({ 0, 1 }));
    CHECK (show.presets[(size_t) slot].name == "Heads at Singer" && show.presets[(size_t) slot].values[panL] == 100);
    CHECK (show.addPositionPad ("Singer") == pad);   // the same pad again, not a second one
    show.readHandLooks();
    show.setAim (0, "Singer", { 90, 172 });
    CHECK (show.presets[(size_t) slot].values[panL] == 90 && show.presets[(size_t) slot].values[tiltL] == 172);   // aimed again: it follows

    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    Engine e;
    DmxFrame f {};
    Engine::Clock c; c.dtSeconds = 0.01;
    show.presets[0].values[panL] = 10;
    e.setFlash (pad, true);
    e.compute (show, intensity, 1.0f, false, c, f);
    CHECK (f[panL] == 90 && f[tiltL] == 172 && f[panR] == 150);

    // a look of my own with the heads where they were aimed is read as the position (and follows it)
    Preset mine;
    mine.name = "Verse at the singer";
    mine.values[panL] = 90; mine.values[tiltL] = 172; mine.values[panR] = 150; mine.values[tiltR] = 160;
    mine.values[5] = 200; mine.values[24] = 200;   // the dimmers
    const auto reading = show.readLook (mine);
    CHECK (reading.exact);
    CHECK (std::any_of (reading.ops.begin(), reading.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Position && op.colour == "Singer"; }));
    // a look that points elsewhere isn't
    mine.values[panL] = 30;
    const auto other = show.readLook (mine);
    CHECK (std::none_of (other.ops.begin(), other.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Position && op.side == 'L'; }));

    // renamed: the aims, the looks and the pad follow
    CHECK (show.renameHeadPosition ("Singer", "Vocals"));
    CHECK (! show.renameHeadPosition ("Vocals", "drummer"));   // taken (any case)
    CHECK (show.headPositions[0] == "Vocals" && show.aimFor (0, "Vocals").pan == 90 && show.fixtures[0].aims.count ("Singer") == 0);
    CHECK (show.flashes[(size_t) pad].name == "Heads: Vocals" && show.presets[(size_t) slot].name == "Heads at Vocals");
    show.rebuildFactoryLooks();
    CHECK (show.presets[(size_t) slot].values[panL] == 90);

    // saved and read back: the list, the aims, the look's position step
    juce::var parsed;
    CHECK (juce::JSON::parse (juce::JSON::toString (show.toVar()), parsed).wasOk());
    Show back;
    juce::String err;
    CHECK (Show::fromVar (parsed, back, err));
    CHECK (back.headPositions[0] == "Vocals" && back.fixtures[0].aims.count ("Vocals") == 1 && back.fixtures[0].aims.at ("Vocals").tilt == 172);
    const auto* h = back.handLook (slot);
    CHECK (h != nullptr && h != nullptr && std::any_of (h->spec.ops.begin(), h->spec.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Position && op.colour == "Vocals"; }));
    back.setAim (1, "Vocals", { 160, 150 });
    CHECK (back.presets[(size_t) slot].values[panR] == 160);
    CHECK (! juce::JSON::toString (Show().toVar()).contains ("headPositions"));   // the usual list isn't written

    // removed: the aims go
    show.removeHeadPosition ("Vocals");
    CHECK (! show.headPositions.contains ("Vocals") && show.fixtures[0].aims.empty());
}

static void testMadeLooksUsePositions()
{
    auto ops = [] (const LookSpec& s, LookOp::Type t) { return (int) std::count_if (s.ops.begin(), s.ops.end(), [t] (const LookOp& op) { return op.type == t; }); };
    auto position = [] (const LookSpec& s) { for (const auto& op : s.ops) if (op.type == LookOp::Type::Position) return op.colour; return juce::String(); };
    const juce::StringArray cols { "red", "blue" };

    // nothing aimed: the heads as before (no positions)
    const auto verse = parsePartMarker ("Verse heads");
    CHECK (ops (composeLook (verse, cols, 2), LookOp::Type::Position) == 0);
    CHECK (ops (composeLook (parsePartMarker ("Chorus 5"), cols, 5), LookOp::Type::Position) == 0);
    CHECK (composeLook (verse, cols, 2).name == composeLook (verse, cols, 2, {}).name);

    // aimed: calm at the singer (else the drummer), energy 5 at the audience, a move asked for stays a move
    CHECK (position (composeLook (verse, cols, 2, { "Singer", "Audience" })) == "Singer");
    CHECK (composeLook (verse, cols, 2, { "Singer" }).name.contains ("heads singer"));
    CHECK (position (composeLook (verse, cols, 2, { "Drummer" })) == "Drummer");
    CHECK (position (composeLook (parsePartMarker ("Chorus 5"), cols, 5, { "Singer", "Audience" })) == "Audience");
    CHECK (position (composeLook (parsePartMarker ("Chorus 4"), cols, 4, { "Singer", "Audience" })).isEmpty());   // a sweep, as before
    CHECK (position (composeLook (parsePartMarker ("Bridge heads circle"), cols, 3, { "Singer" })).isEmpty());
    CHECK (position (composeLook (parsePartMarker ("Outro heads audience"), cols, 3, { "Audience" })) == "Audience");

    // a position the marker names, aimed or not
    const auto solo = parsePartMarker ("Solo drummer");
    CHECK (solo.position == "Drummer" && solo.wantHeads && solo.name == "Solo");
    CHECK (position (composeLook (solo, cols, 3)) == "Drummer");
    CHECK (position (composeLook (parsePartMarker ("Intro singer"), cols, 2, { "Singer" })) == "Singer");

    // planned for a show whose heads were aimed: the made look aims at the singer
    Show show;
    const int spot = typeNamed (show, "Moving head spot (9ch)");
    if (spot < 0) return;
    Fixture l { "Head L", spot, 1 };
    l.x = 0.2f;
    show.fixtures = { l };
    show.setAim (0, "Singer", { 100, 170 });
    const auto ranked = rankLooks (show, verse, cols, 2);
    const auto made = std::find_if (ranked.begin(), ranked.end(), [] (const AutoPart& a) { return a.preset < 0; });
    CHECK (made != ranked.end() && position (made->spec) == "Singer");
    if (made != ranked.end())
    {
        const auto rendered = show.renderSpec (made->spec);
        CHECK (rendered.values[0] == 100 && rendered.values[2] == 170);
    }
}

static void testSongPalettes()
{
    // the palettes: about ten, rock and metal colours (no greens, no yellows), found by name or one word
    const auto& presets = palettePresets();
    CHECK (presets.size() >= 10);
    for (const auto& pal : presets)
        for (const auto& c : { pal.main, pal.accent, pal.neutral })
        {
            std::array<int, 4> rgbw;
            CHECK (lookColourRgbw (c, rgbw));
            const bool green = rgbw[1] > rgbw[0] && rgbw[1] > rgbw[2] + 60;   // (teal is blue-green: allowed)
            const bool yellow = rgbw[0] > 150 && rgbw[1] > 150 && rgbw[2] < 100;
            CHECK (! green && ! yellow);
        }
    CHECK (findPalette ("Crimson & amber") != nullptr && findPalette ("crimson")->name == "Crimson & amber");
    CHECK (findPalette ("deep blue") != nullptr && findPalette ("deep blue")->name == "Deep blue & cyan");
    CHECK (findPalette ("uv") != nullptr && findPalette ("UV")->name == "UV & magenta");
    CHECK (findPalette ("mono-red") != nullptr && findPalette ("mono-red")->name == "Monochrome red");
    CHECK (findPalette ("teal and amber") != nullptr && findPalette ("teal and amber")->name == "Teal & amber");
    CHECK (findPalette ("green") == nullptr && findPalette ("") == nullptr);
    CHECK (colourLabel (findPalette ("crimson")->main) == "crimson" && colourLabel ("red") == "red");

    // markers: "palette <name>" (its words aren't colours or the part's name), a colour on the first part
    auto r = parsePartMarker ("Intro 1 palette deep blue");
    CHECK (r.name == "Intro" && r.energy == 1 && r.palette == "Deep blue & cyan" && r.colours.isEmpty());
    r = parsePartMarker ("Chorus 4 palette uv chase");
    CHECK (r.name == "Chorus" && r.palette == "UV & magenta" && r.motion == Motion::Chase);
    CHECK (paletteFromMarkers ({ parsePartMarker ("Intro 1 red"), parsePartMarker ("Verse 2") })->name == "Crimson & amber");
    CHECK (paletteFromMarkers ({ parsePartMarker ("Intro 1"), parsePartMarker ("Verse 2 red") }) == nullptr);   // not the first part
    CHECK (paletteFromMarkers ({ parsePartMarker ("Intro 1 red"), parsePartMarker ("Verse 2 palette teal") })->name == "Teal & amber");
    // energy: calm parts the main colour only, loud ones main and accent
    const auto& crimson = *findPalette ("crimson");
    CHECK (paletteColours (crimson, 1) == juce::StringArray (crimson.main));
    CHECK (paletteColours (crimson, 3) == juce::StringArray (crimson.main));
    CHECK (paletteColours (crimson, 5) == juce::StringArray (crimson.main, crimson.accent));
    CHECK (colourTag (crimson.main) == "red" && colourTag ("teal") == "teal" && colourTag (findPalette ("cold")->main) == "white");

    // the band show: Parts from markers in a palette keeps to its colours
    juce::var root;
    Show band, library;
    juce::String error;
    CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk()
           && Show::fromVar (root, band, error) && Show::fromVar (root, library, error));
    if (band.songs.size() < 2) { CHECK (false); return; }
    {
        std::vector<PartRequest> reqs;
        for (auto m : { "Intro 1", "Verse 2", "Chorus 4", "Peak 5", "Outro 1" }) reqs.push_back (parsePartMarker (m));
        const auto plan = planParts (band, reqs, "Some Song", {}, &crimson);
        CHECK (plan.size() == reqs.size());
        for (const auto& part : plan)
        {
            CHECK (part.colours[0] == crimson.main);
            CHECK (part.colours.size() == (part.energy >= 4 ? 2 : 1));
            const auto look = part.preset >= 0 ? band.presets[(size_t) part.preset] : band.renderSpec (part.spec);
            for (const auto& c : tagLook (band, look).colours) CHECK (c == "red" || c == "orange" || c == "white" || c == "warm");
            if (part.preset < 0) CHECK (part.spec.name.startsWith ("Crimson"));
        }
        // a part that names its colour keeps it
        const auto blue = planParts (band, { parsePartMarker ("Bridge 3 blue") }, "Some Song", {}, &crimson);
        CHECK (blue.size() == 1 && blue[0].colours[0] == "blue");
    }

    auto find = [&band] (const juce::String& name)
    {
        for (int i = 0; i < kNumPresets; ++i) if (band.presets[(size_t) i].name == name) return i;
        return -1;
    };
    auto pad = [&band] (const juce::String& name)
    {
        for (int i = 0; i < (int) band.flashes.size(); ++i) if (band.flashes[(size_t) i].name == name) return i;
        return -1;
    };
    const int lightning = find ("Lightning"), red = find ("Red"), colourHit = pad ("Colour hit"), accentHit = pad ("Accent hit");
    CHECK (lightning >= 0 && red >= 0 && colourHit >= 0 && accentHit >= 0);
    if (lightning < 0 || red < 0 || colourHit < 0 || accentHit < 0) return;
    CHECK (band.flashes[(size_t) colourHit].paletteSlot == "main" && band.flashes[(size_t) accentHit].paletteSlot == "accent");

    // no palette anywhere: every look and pad plays as it is (nothing made)
    band.rebuildFactoryLooks();
    CHECK (band.paletteLooks.empty() && band.paletteLooksFor (0) < 0);
    CHECK (&band.lookToPlay (lightning, 0) == &band.presets[(size_t) lightning]);
    CHECK (&band.padLookToPlay (colourHit, 0) == &band.presets[(size_t) band.flashes[(size_t) colourHit].preset]);

    // song 1 in Crimson & amber: the looks that take a song's colour play in it, in that song only
    band.songs[0].palette = crimson;
    band.buildPaletteLooks();
    CHECK (band.paletteLooks.size() == 1 && band.paletteLooksFor (0) == 0 && band.paletteLooksFor (1) < 0);
    CHECK (! samePreset (band.lookToPlay (lightning, 0), band.presets[(size_t) lightning]));
    CHECK (&band.lookToPlay (lightning, 1) == &band.presets[(size_t) lightning]);         // the other song: as it is
    // every other look turns to the song's colours too: Red in crimson (a white look stays as it is)
    CHECK (! samePreset (band.lookToPlay (red, 0), band.presets[(size_t) red]));
    if (const int white = find ("White"); white >= 0) CHECK (&band.lookToPlay (white, 0) == &band.presets[(size_t) white]);
    CHECK (! samePreset (band.padLookToPlay (colourHit, 0), band.presets[(size_t) red]));
    // a second call with nothing changed makes nothing again (it's called after every edit)
    const auto* made = band.paletteLooks[0].looks.data();
    band.buildPaletteLooks();
    CHECK (band.paletteLooks[0].looks.data() == made);

    // the engine: Colour hit on a par, in the song with the palette and in the one without
    {
        const int par = [&band] { for (int i = 0; i < (int) band.fixtures.size(); ++i) if (band.fixtures[(size_t) i].name == "RGBW Par L") return i; return -1; }();
        CHECK (par >= 0);
        if (par < 0) return;
        const auto* t = band.typeOf (band.fixtures[(size_t) par]);
        const int redCh = band.fixtures[(size_t) par].firstChannel() + t->indexOfKind (ChannelKind::Red);
        const int blueCh = band.fixtures[(size_t) par].firstChannel() + t->indexOfKind (ChannelKind::Blue);
        std::array<int, 4> want;
        lookColourRgbw (crimson.main, want);
        ChannelMask intensity, patched;
        band.buildMasks (intensity, patched);
        Engine::Clock c; c.dtSeconds = 0.01;
        auto hit = [&] (int song)
        {
            Engine e;
            DmxFrame f {};
            e.requestPreset (find ("Blackout"));
            e.setSong (song);
            e.setFlash (colourHit, true);
            e.compute (band, intensity, 1.0f, false, c, f);
            return f;
        };
        const auto inPalette = hit (0), plain = hit (1);
        CHECK (inPalette[(size_t) redCh] == want[0] && inPalette[(size_t) blueCh] == want[2] && want[2] > 0);   // crimson
        CHECK (plain[(size_t) redCh] == 255 && plain[(size_t) blueCh] == 0);                                     // red
        // the song changes under the same look: its colours fade over like a new look
        Engine e;
        DmxFrame f {};
        e.requestPreset (lightning);
        e.setSong (1);
        e.compute (band, intensity, 1.0f, false, c, f);
        e.setSong (0);
        e.compute (band, intensity, 1.0f, false, c, f);
        CHECK (e.getActivePreset() == lightning);

        // a look of the band's own (no recipe): Red on the par in crimson, at its own brightness; a part set to its
        // look's own colours plays it red
        auto playRed = [&] (bool own)
        {
            auto show = band;
            if (show.songs[0].parts.empty()) show.songs[0].parts.push_back ({});
            show.songs[0].parts[0].preset = red;
            show.songs[0].parts[0].ownColours = own;
            show.buildPaletteLooks();
            Engine e2;
            DmxFrame g {};
            e2.setSong (0);
            e2.requestPart (0, 0, red);
            Engine::Clock long_; long_.dtSeconds = 10.0;
            e2.compute (show, intensity, 1.0f, false, long_, g);
            e2.compute (show, intensity, 1.0f, false, long_, g);
            return g;
        };
        const auto inCrimson = playRed (false), own = playRed (true);
        const auto& redLook = band.presets[(size_t) red];
        if (redLook.values[(size_t) redCh] > 0)
        {
            CHECK (inCrimson[(size_t) blueCh] > 0 && inCrimson[(size_t) blueCh] < inCrimson[(size_t) redCh]);   // crimson: red, a little blue
            CHECK (own[(size_t) redCh] == redLook.values[(size_t) redCh] && own[(size_t) blueCh] == 0);           // its own red
        }
        // a recoloured look on its own: the light's brightness kept, white and dark lights left as they are
        Preset look;
        look.values[(size_t) redCh] = 128;
        const auto rec = band.recolouredLook (look, *findPalette ("deep blue"));
        std::array<int, 4> blue;
        lookColourRgbw (findPalette ("deep blue")->main, blue);
        const int top = juce::jmax (blue[0], blue[1], blue[2], blue[3]);
        CHECK (std::abs ((int) rec.values[(size_t) blueCh] - blue[2] * 128 / top) <= 1 && std::abs ((int) rec.values[(size_t) redCh] - blue[0] * 128 / top) <= 1);
        Preset white;
        for (auto k : { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue })
            white.values[(size_t) (band.fixtures[(size_t) par].firstChannel() + t->indexOfKind (k))] = 200;
        CHECK (samePreset (band.recolouredLook (white, *findPalette ("deep blue")), white));
    }

    // saved and read back: the song's palette, the pads' and the looks' song colour steps
    {
        juce::var parsed;
        CHECK (juce::JSON::parse (juce::JSON::toString (band.toVar()), parsed).wasOk());
        Show back;
        CHECK (Show::fromVar (parsed, back, error));
        CHECK (back.songs[0].palette.sameColours (crimson) && back.songs[0].palette.name == crimson.name && ! back.songs[1].palette.isSet());
        CHECK (back.flashes[(size_t) colourHit].paletteSlot == "main");
        bool slotted = false;
        for (const auto& spec : back.lookSpecs)
            if (spec.index == lightning) for (const auto& op : spec.ops) slotted |= op.slot == "main";
        CHECK (slotted);
    }

    // a show from before palettes: the factory looks and pads that are the library's get its song colour steps
    {
        auto old = band;
        for (auto& spec : old.lookSpecs) for (auto& op : spec.ops) op.slot = {};
        for (auto& fl : old.flashes) fl.paletteSlot = {};
        for (auto& spec : old.lookSpecs) if (spec.name == "Heartbeat") spec.ops[0].level = 200;   // changed: not the library's any more
        CHECK (old.adoptPaletteSlots (library));
        auto slotsOf = [&old] (const juce::String& name)
        {
            int n = 0;
            for (const auto& spec : old.lookSpecs) if (spec.name == name) for (const auto& op : spec.ops) n += op.slot.isNotEmpty() ? 1 : 0;
            return n;
        };
        CHECK (slotsOf ("Lightning") > 0 && slotsOf ("Heartbeat") == 0 && slotsOf ("Red") == 0);
        CHECK (old.flashes[(size_t) colourHit].paletteSlot == "main");
        CHECK (! old.adoptPaletteSlots (library));   // once
    }

    // a factory look changed by hand loses its recipe: it's recoloured by what's on its lights, as any other look
    band.presets[(size_t) lightning].values[0] = (uint8_t) (band.presets[(size_t) lightning].values[0] ^ 7);
    band.buildPaletteLooks();
    CHECK (samePreset (band.lookToPlay (lightning, 0), band.recolouredLook (band.presets[(size_t) lightning], crimson)));
}

int main (int argc, char** argv)
{
    if (argc == 4 && juce::String (argv[1]) == "--box-setup")
        return writeBoxSetup (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]),
                              juce::File::getCurrentWorkingDirectory().getChildFile (argv[3]));

    if (argc == 2 && juce::String (argv[1]) == "--sections")   // only the section finder's tests
    {
        runSectionTests (failures);
        std::printf (failures == 0 ? "The section tests passed.\n" : "The section tests FAILED.\n");
        return failures == 0 ? 0 : 1;
    }
    if (argc == 3 && juce::String (argv[1]) == "--sections-set")
        return sectionsTool (argv[2]);

    if (argc == 3 && (juce::String (argv[1]) == "--chart-images" || juce::String (argv[1]) == "--ocr"))
        return chartTool (argc, argv);

    // --looks: only the library's look previews (Tests/LookPreviewTests.cpp), quick while working on them
    if (argc == 2 && juce::String (argv[1]) == "--looks")
    {
        runLookPreviewTests (failures);
        std::printf (failures == 0 ? "The look preview tests passed.\n" : "The look preview tests FAILED.\n");
        return failures == 0 ? 0 : 1;
    }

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
    testBlackoutToDownbeat();
    testTimelineLanes();
    testShowHealth();
    testPadGroups();
    testPartChanges();
    testFollowRegions();
    testRigAwareLibrary();
    reportFitOfFiles();
    testHouseLight();
    testWorkLight();
    testBetweenSongsLook();
    testStandStillFades();
    testWorkLightAndLimit();
    testNoteSpeeds();
    testDrumHits();
    testDrumSnap();
    testDrumPads();
    testSpeedTools();
    testAutoLooks();
    testTrims();
    testHeadPositions();
    testMadeLooksUsePositions();
    testSongPalettes();
    testTempoAndBeatFades();
    testSongs();
    testWaves();
    testPresetAndMaster();
    testFade();
    testMusicalFades();
    testDimmerCurves();
    testPartFadesSaved();
    testPartFadeDefaults();
    testStrobeLimits();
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
    runTriggerTests (failures);
    runAppHostTests (failures);
    runAppIntegrationTests (failures);
    runLineUpTests (failures);
    runAppShellTests (failures);
    runAppControlTests (failures);
    runChartTests (failures);
    runMixerTests (failures);
    runRigTests (failures);
    runLookPreviewTests (failures);
    runStage3DTests (failures);
    runSectionTests (failures);

    if (failures == 0) std::printf ("All Hedron tests passed.\n");
    return failures == 0 ? 0 : 1;
}
