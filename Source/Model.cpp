#include "Model.h"
#include "AutoLook.h"
#include "VarRead.h"

#include <algorithm>
#include <iterator>

namespace sl
{

//==============================================================================
Show::Show()
{
    types = builtinTypes();
    presets.resize ((size_t) kAllPresets);
    flashes.resize ((size_t) kNumFlashes);
}

void Show::removeFixtures (std::vector<int> indices)
{
    std::sort (indices.rbegin(), indices.rend());
    indices.erase (std::unique (indices.begin(), indices.end()), indices.end());
    // the band's own gear deleted here goes from every rig (it's the same light everywhere)
    for (int i : indices)
        if (juce::isPositiveAndBelow (i, (int) fixtures.size()) && fixtures[(size_t) i].travels)
            for (int r = 0; r < (int) rigs.size(); ++r)
            {
                if (r == activeRig) continue;
                auto& list = rigs[(size_t) r].fixtures;
                const auto name = fixtures[(size_t) i].name;
                list.erase (std::remove_if (list.begin(), list.end(), [&name] (const Fixture& f) { return f.travels && f.name == name; }), list.end());
            }
    // the groups set up here lose them (unless another light here has the same name)
    std::vector<std::vector<int>> kept;
    for (int g = 0; g < (int) groups.size(); ++g)
    {
        auto lights = groupLights (g);
        lights.erase (std::remove_if (lights.begin(), lights.end(), [&indices] (int f) { return std::find (indices.begin(), indices.end(), f) != indices.end(); }), lights.end());
        for (auto& f : lights) f -= (int) std::count_if (indices.begin(), indices.end(), [f] (int i) { return i < f; });
        kept.push_back (std::move (lights));
    }
    for (int i : indices)
    {
        if (! juce::isPositiveAndBelow (i, (int) fixtures.size())) continue;
        fixtures.erase (fixtures.begin() + i);
        for (auto& fl : flashes)
        {
            auto& fx = fl.fixtures;
            fx.erase (std::remove (fx.begin(), fx.end(), i), fx.end());
            for (auto& f : fx) if (f > i) --f;
        }
    }
    for (int g = 0; g < (int) groups.size(); ++g)
        if (groups[(size_t) g].lights.count (rigName()) > 0) setGroupLights (g, kept[(size_t) g]);
}

std::vector<FixtureType> Show::builtinTypes()
{
    using K = ChannelKind;
    using S = FixtureShape;
    return {
        { "Dimmer (1ch)",                  S::Par,        { K::Dimmer } },
        { "RGB Par (3ch)",                 S::Par,        { K::Red, K::Green, K::Blue } },
        { "RGBW Par (4ch)",                S::Par,        { K::Red, K::Green, K::Blue, K::White } },
        { "Dim RGB Par (4ch)",             S::Par,        { K::Dimmer, K::Red, K::Green, K::Blue } },
        { "Dim RGB Strobe Par (5ch)",      S::Par,        { K::Dimmer, K::Red, K::Green, K::Blue, K::Strobe } },
        { "Dim RGBW Strobe Par (6ch)",     S::Par,        { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Strobe } },
        { "Dim RGBWA UV Strobe Par (8ch)", S::Par,        { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Amber, K::UV, K::Strobe } },
        { "LED bar RGB (3ch)",             S::Bar,        { K::Red, K::Green, K::Blue } },
        { "Moving head spot (9ch)",        S::MovingHead, { K::Pan, K::PanFine, K::Tilt, K::TiltFine, K::Speed, K::Dimmer, K::Strobe, K::ColorWheel, K::Gobo } },
        { "Moving head wash RGBW (11ch)",  S::MovingHead, { K::Pan, K::PanFine, K::Tilt, K::TiltFine, K::Speed, K::Dimmer, K::Strobe, K::Red, K::Green, K::Blue, K::White } },
        { "Strobe (2ch)",                  S::Strobe,     { K::Dimmer, K::Strobe } },
        { "Hazer (2ch)",                   S::Haze,       { K::Haze, K::Fan } },

        // the band's rig (from the manuals)
        { "RGBW Par 14x4in1 (8ch)",        S::Par,        { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Strobe, K::Program, K::Speed } },
        { "RGBW Par 14x4in1 (4ch)",        S::Par,        { K::Red, K::Green, K::Blue, K::White } },
        { "RGB Par (7ch)",                 S::Par,        { K::Dimmer, K::Red, K::Green, K::Blue, K::Strobe, K::Program, K::Speed } },
        { "LED pixel bar (5ch)",           S::Bar,        { K::Dimmer, K::Strobe, K::Red, K::Green, K::Blue } },
        { "LED pixel bar (3ch)",           S::Bar,        { K::Red, K::Green, K::Blue } },
        // AliExpress moving head spot, 12ch: 5 XY speed (0 = fastest), 7 strobe 11+, 11 macro (0-29 off, then auto/sound
        // programs), 12 reset (250+ held 3 s resets the head; Hedron leaves it at 0). Measured on the heads 2026-12-01
        // (the manual's wheel slots were wrong): 8 colour wheel in 10-wide slots, 0 white, 10 red, 20 orange,
        // 30 yellow, 40 green, 50 blue, 60 pink, 70 cyan, 80-149 half/half colours, 150+ auto; 9 gobo, 20 four squares,
        // 30 star, 40 flower, 50 cross, 60 split circle, 70 flower 2, 80 moving circle (faster to 89), then the shapes
        // again moving, 150+ auto; 10 prism, 0-127 off, 128 still, 138+ rotating, faster towards 255.
        { "Moving head spot (12ch)",       S::MovingHead, { K::Pan, K::PanFine, K::Tilt, K::TiltFine, K::Speed, K::Dimmer, K::Strobe,
                                                            K::ColorWheel, K::Gobo, K::Prism, K::Program, K::Generic } },
        // Ignition LED Mini Studio PAR One, 7ch: 6 = strobe 8-255 (or program speed), 7 = program (0-15 = DMX control)
        { "Ignition Mini Studio PAR One (7ch)", S::Par,   { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Strobe, K::Program } },
        // 11ch, checked on the band's bars at rehearsal: 1 dimmer, 2 strobe, 3 program (0-5 = RGB from 6-8,
        // 6 = preset colour from ch 4), 4 colour select, 5 unknown, 6-8 static colour RGB, 9-11 unknown
        { "LED pixel bar (11ch)",          S::Bar,        { K::Dimmer, K::Strobe, K::Program, K::Generic, K::Generic,
                                                            K::Red, K::Green, K::Blue, K::Generic, K::Generic, K::Generic } },

        // more channel modes of cheap LED pars, as their manuals list them ("Mode": the program / auto / sound
        // channel, 0 = DMX control). At the end: a light's type is its place in this list in shows saved before.
        { "Dim RGBW Par (5ch)",                     S::Par, { K::Dimmer, K::Red, K::Green, K::Blue, K::White } },
        { "RGBWA UV Par (6ch)",                     S::Par, { K::Red, K::Green, K::Blue, K::White, K::Amber, K::UV } },
        { "Dim RGB Strobe Mode Par (6ch)",          S::Par, { K::Dimmer, K::Red, K::Green, K::Blue, K::Strobe, K::Program } },
        { "Dim RGBW Strobe Mode Par (7ch)",         S::Par, { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Strobe, K::Program } },
        { "Dim RGBW Strobe Mode Speed Par (8ch)",   S::Par, { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Strobe, K::Program, K::Speed } },
        { "Dim RGBWA UV Strobe Mode Speed Par (10ch)", S::Par, { K::Dimmer, K::Red, K::Green, K::Blue, K::White, K::Amber, K::UV,
                                                                  K::Strobe, K::Program, K::Speed } },
    };
}

juce::StringArray Show::commonParTypes()
{
    return { "RGB Par (3ch)", "Dim RGB Par (4ch)", "RGBW Par (4ch)", "Dim RGB Strobe Par (5ch)", "Dim RGBW Par (5ch)",
             "RGBWA UV Par (6ch)", "Dim RGB Strobe Mode Par (6ch)", "Dim RGBW Strobe Par (6ch)", "RGB Par (7ch)",
             "Dim RGBW Strobe Mode Par (7ch)", "Dim RGBW Strobe Mode Speed Par (8ch)", "Dim RGBWA UV Strobe Par (8ch)",
             "Dim RGBWA UV Strobe Mode Speed Par (10ch)" };
}

Show Show::demoRig()
{
    Show s;
    auto typeIndex = [&s] (const char* name)
    {
        for (int i = 0; i < (int) s.types.size(); ++i)
            if (s.types[(size_t) i].name == name) return i;
        return 0;
    };

    const int par = typeIndex ("Dim RGB Strobe Par (5ch)");
    const int head = typeIndex ("Moving head wash RGBW (11ch)");
    const int strobe = typeIndex ("Strobe (2ch)");
    const int bar = typeIndex ("LED bar RGB (3ch)");
    const int hazer = typeIndex ("Hazer (2ch)");

    int addr = 1;
    auto add = [&] (const juce::String& name, int type, float x, float y, float aim = 0.0f)
    {
        Fixture f;
        f.name = name; f.typeIndex = type; f.address = addr; f.x = x; f.y = y; f.aim = aim;
        s.fixtures.push_back (f);
        addr += s.types[(size_t) type].numChannels();
        return (int) s.fixtures.size() - 1;
    };

    std::vector<int> pars;
    for (int i = 0; i < 4; ++i) pars.push_back (add ("Par " + juce::String (i + 1), par, 0.14f + 0.24f * (float) i, 0.14f));
    const int headL = add ("Head L", head, 0.28f, 0.32f, 15.0f);
    const int headR = add ("Head R", head, 0.72f, 0.32f, -15.0f);
    const int strb = add ("Strobe", strobe, 0.5f, 0.06f);
    const int ledBar = add ("Floor bar", bar, 0.5f, 0.9f, 180.0f);
    add ("Hazer", hazer, 0.92f, 0.9f);

    auto ch = [&s] (int fixture, ChannelKind k) -> int
    {
        auto& f = s.fixtures[(size_t) fixture];
        int i = s.types[(size_t) f.typeIndex].indexOfKind (k);
        return i < 0 ? -1 : f.firstChannel() + i;
    };
    auto setv = [&] (Preset& p, int fixture, ChannelKind k, int v) { if (int c = ch (fixture, k); c >= 0) p.values[(size_t) c] = (uint8_t) v; };
    auto setfx = [&] (Preset& p, int fixture, ChannelKind k, ChannelFx fx) { if (int c = ch (fixture, k); c >= 0) p.fx[(size_t) c] = fx; };
    auto colour = [&] (Preset& p, int fixture, int r, int g, int b)
    {
        setv (p, fixture, ChannelKind::Dimmer, 255);
        setv (p, fixture, ChannelKind::Red, r); setv (p, fixture, ChannelKind::Green, g); setv (p, fixture, ChannelKind::Blue, b);
    };

    { // A1 warm wash
        auto& p = s.presets[0];
        p.name = "Warm wash"; p.fadeMs = 1500;
        for (int f : pars) colour (p, f, 255, 120, 30);
        for (int f : { headL, headR }) { colour (p, f, 255, 140, 60); setv (p, f, ChannelKind::Pan, 128); setv (p, f, ChannelKind::Tilt, 200); }
        colour (p, ledBar, 255, 80, 0);
        setv (p, ledBar, ChannelKind::Red, 255); setv (p, ledBar, ChannelKind::Green, 80);
    }
    { // A2 red chase
        auto& p = s.presets[1];
        p.name = "Red chase"; p.fadeMs = 200;
        for (size_t i = 0; i < pars.size(); ++i)
        {
            colour (p, pars[i], 255, 0, 0);
            setv (p, pars[i], ChannelKind::Dimmer, 0);
            setfx (p, pars[i], ChannelKind::Dimmer, { FxShape::Pulse, 255, 1.0f, (float) i / (float) pars.size() });
        }
        for (int f : { headL, headR }) { colour (p, f, 255, 0, 20); setv (p, f, ChannelKind::Pan, 128); setv (p, f, ChannelKind::Tilt, 230); }
    }
    { // A3 blue sweep
        auto& p = s.presets[2];
        p.name = "Blue sweep"; p.fadeMs = 800;
        for (int f : pars) colour (p, f, 0, 40, 255);
        int k = 0;
        for (int f : { headL, headR })
        {
            colour (p, f, 0, 120, 255);
            setv (p, f, ChannelKind::Pan, 40); setv (p, f, ChannelKind::Tilt, 220);
            setfx (p, f, ChannelKind::Pan, { FxShape::Sine, 215, 8.0f, 0.5f * (float) k++ });
        }
    }
    { // A4 strobe hit
        auto& p = s.presets[3];
        p.name = "Strobe hit";
        setv (p, strb, ChannelKind::Dimmer, 255); setv (p, strb, ChannelKind::Strobe, 220);
        for (int f : pars) { colour (p, f, 255, 255, 255); setv (p, f, ChannelKind::Strobe, 200); }
    }
    { // A5 rainbow drift
        auto& p = s.presets[4];
        p.name = "Rainbow drift"; p.fadeMs = 2000;
        int i = 0;
        for (int f : pars)
        {
            setv (p, f, ChannelKind::Dimmer, 255);
            for (auto kind : { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue })
                setfx (p, f, kind, { FxShape::SmoothRandom, 255, 4.0f, 0.13f * (float) i++ });
        }
        for (int f : { headL, headR }) { colour (p, f, 180, 0, 255); setv (p, f, ChannelKind::Tilt, 180);
                                        setfx (p, f, ChannelKind::Pan, { FxShape::Triangle, 200, 16.0f, 0.0f }); }
    }

    s.flashes[0] = { "Strobe!", 3, { pars[0], pars[1], pars[2], pars[3], strb }, false };
    s.flashes[1] = { "Heads blue", 2, { headL, headR }, true };

    s.songs.push_back ({ "Demo song", { { "Intro", 0 }, { "Verse", 2 }, { "Chorus", 1 }, { "Bridge", 4 }, { "Big ending", 3 } } });
    return s;
}

namespace
{
    // one axis of what goes out (Corrections::apply): the range in look values, then turned round, shifted, held
    float sentOf (float v, bool ranged, float rangedV, bool invert, int offset, int lo, int hi)
    {
        if (ranged) v = rangedV;
        v = juce::jlimit (0.0f, 255.0f, v);
        if (invert) v = 255.0f - v;
        return juce::jlimit ((float) lo, (float) hi, (float) juce::roundToInt (v + (float) offset));
    }

    // the other way round: the value before the offset and the turn, then back through the range (degrees, then the
    // place in the looks' span)
    float lookOf (float sent, bool invert, int offset, bool ranged, float range, float from, float to, int lookLo, int lookHi)
    {
        float v = sent - (float) offset;
        if (invert) v = 255.0f - v;
        if (! ranged) return v;
        const float deg = (v - 128.0f) / 255.0f * juce::jmax (1.0f, range);
        const float t = std::abs (to - from) > 1.0e-4f ? (deg - from) / (to - from) : 0.5f;
        return (float) lookLo + t * (float) (lookHi - lookLo);
    }
}

int Calibration::sentPan (float look) const
{
    return (int) sentOf (look, ranged(), rangedPan (look), panInvert, panOffset, panMin, panMax);
}

int Calibration::sentTilt (float look) const
{
    return (int) sentOf (look, ranged(), rangedTilt (look), tiltInvert, tiltOffset, tiltMin, tiltMax);
}

float Calibration::lookForSentPan (float sent) const
{
    return lookOf (sent, panInvert, panOffset, ranged(), panRange, panFrom, panTo, lookPanLo, lookPanHi);
}

float Calibration::lookForSentTilt (float sent) const
{
    return lookOf (sent, tiltInvert, tiltOffset, ranged(), tiltRange, tiltFrom, tiltTo, lookTiltLo, lookTiltHi);
}

float panRangeFromHalfTurn (int steps)
{
    return juce::jlimit (90.0f, 720.0f, 180.0f * 255.0f / (float) juce::jmax (1, std::abs (steps)));
}

float tiltRangeFromLevel (int steps)
{
    return juce::jlimit (90.0f, 360.0f, 90.0f * 255.0f / (float) juce::jmax (1, std::abs (steps)));
}

bool Calibration::isDefault() const
{
    const Calibration d;
    return gainR == d.gainR && gainG == d.gainG && gainB == d.gainB && gainW == d.gainW && gainA == d.gainA
        && gainUV == d.gainUV && dimmerMax == d.dimmerMax && panRange == d.panRange && tiltRange == d.tiltRange
        && panCentre == d.panCentre && tiltCentre == d.tiltCentre && panInvert == d.panInvert && tiltInvert == d.tiltInvert
        && panMin == d.panMin && panMax == d.panMax && tiltMin == d.tiltMin && tiltMax == d.tiltMax
        && panOffset == d.panOffset && tiltOffset == d.tiltOffset && ! rangeOn && ! aligned;
}

float Calibration::gainFor (ChannelKind k) const
{
    switch (k)
    {
        case ChannelKind::Red:    return gainR;
        case ChannelKind::Green:  return gainG;
        case ChannelKind::Blue:   return gainB;
        case ChannelKind::White:  return gainW;
        case ChannelKind::Amber:  return gainA;
        case ChannelKind::UV:     return gainUV;
        case ChannelKind::Dimmer: return dimmerMax;
        default:                  return 1.0f;
    }
}

void Corrections::apply (DmxFrame& f) const
{
    if (! any) return;
    for (size_t c = 0; c < (size_t) kChannels; ++c)
    {
        float v = (float) f[c];
        if (ranged[c])
        {
            const float t = spanHi[c] > spanLo[c] ? juce::jlimit (0.0f, 1.0f, (v - (float) spanLo[c]) / (float) (spanHi[c] - spanLo[c])) : 0.5f;
            v = rangeFrom[c] + t * (rangeTo[c] - rangeFrom[c]);
        }
        if (curve[c] != DimmerCurve::Linear) v = 255.0f * applyCurve (curve[c], v / 255.0f);
        if (gain[c] != 1.0f) v *= gain[c];
        if (invert[c]) v = 255.0f - v;
        v += (float) offset[c];
        f[c] = (uint8_t) juce::jlimit ((int) lo[c], (int) hi[c], juce::roundToInt (v));
    }
}

Corrections Show::buildCorrections() const
{
    Corrections c;
    for (auto& f : fixtures)
    {
        auto* t = typeOf (f);
        if (t == nullptr || (f.cal.isDefault() && f.curve == DimmerCurve::Linear)) continue;
        const bool hasDimmer = t->indexOfKind (ChannelKind::Dimmer) >= 0;
        for (int i = 0; i < t->numChannels(); ++i)
        {
            const int ch = f.firstChannel() + i;
            if (! juce::isPositiveAndBelow (ch, kChannels)) continue;
            const auto k = t->channels[(size_t) i];
            // the curve on its brightness: the dimmer, or the colours of a light without one (as the master scales them)
            if (f.curve != DimmerCurve::Linear && (k == ChannelKind::Dimmer || (! hasDimmer && isColourKind (k))))
            {
                c.curve[(size_t) ch] = f.curve;
                c.any = true;
            }
            if (f.cal.isDefault()) continue;
            c.gain[(size_t) ch] = juce::jlimit (0.0f, 1.0f, f.cal.gainFor (k));
            if (k == ChannelKind::Pan || k == ChannelKind::PanFine)   c.invert[(size_t) ch] = f.cal.panInvert;
            if (k == ChannelKind::Tilt || k == ChannelKind::TiltFine) c.invert[(size_t) ch] = f.cal.tiltInvert;
            if (k == ChannelKind::Pan)  { c.lo[(size_t) ch] = (uint8_t) f.cal.panMin;  c.hi[(size_t) ch] = (uint8_t) f.cal.panMax;  c.offset[(size_t) ch] = (int16_t) f.cal.panOffset; }
            if (k == ChannelKind::Tilt) { c.lo[(size_t) ch] = (uint8_t) f.cal.tiltMin; c.hi[(size_t) ch] = (uint8_t) f.cal.tiltMax; c.offset[(size_t) ch] = (int16_t) f.cal.tiltOffset; }
            // the movement range: the looks' span spread over it (first, in look values), the fine channels at 0
            if (f.cal.ranged() && (k == ChannelKind::Pan || k == ChannelKind::Tilt))
            {
                const bool tilt = k == ChannelKind::Tilt;
                c.ranged[(size_t) ch] = true;
                c.spanLo[(size_t) ch] = (uint8_t) (tilt ? f.cal.lookTiltLo : f.cal.lookPanLo);
                c.spanHi[(size_t) ch] = (uint8_t) (tilt ? f.cal.lookTiltHi : f.cal.lookPanHi);
                const int lo = c.spanLo[(size_t) ch], hi = c.spanHi[(size_t) ch];
                c.rangeFrom[(size_t) ch] = tilt ? f.cal.rangedTilt ((float) lo) : f.cal.rangedPan ((float) lo);
                c.rangeTo[(size_t) ch]   = tilt ? f.cal.rangedTilt ((float) hi) : f.cal.rangedPan ((float) hi);
            }
            if (f.cal.ranged() && (k == ChannelKind::PanFine || k == ChannelKind::TiltFine)) c.gain[(size_t) ch] = 0.0f;
            c.any = true;
        }
    }
    return c;
}

int Show::presetForPart (int song, int part) const
{
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return -1;
    auto& parts = songs[(size_t) song].parts;
    if (! juce::isPositiveAndBelow (part, (int) parts.size())) return -1;
    return juce::jlimit (0, kAllPresets - 1, parts[(size_t) part].preset);
}

int Show::timesUsed (int preset) const
{
    int n = 0;
    for (auto& s : songs)
        for (auto& p : s.parts)
            if (p.preset == preset) ++n;
    return n;
}

const FixtureType* Show::typeOf (const Fixture& f) const
{
    return juce::isPositiveAndBelow (f.typeIndex, (int) types.size()) ? &types[(size_t) f.typeIndex] : nullptr;
}

int Show::nextFreeAddress (int universe) const
{
    int next = 1;
    for (auto& f : fixtures)
        if (auto* t = typeOf (f); t != nullptr && f.universe == universe)
            next = juce::jmax (next, f.address + t->numChannels());
    return next;
}

int Show::addressFor (int fixture, int channels) const
{
    if (! juce::isPositiveAndBelow (fixture, (int) fixtures.size())) return -1;
    const auto& me = fixtures[(size_t) fixture];
    const int n = juce::jmax (1, channels);
    auto fits = [&] (int at)
    {
        if (at < 1 || at + n - 1 > kUniverse) return false;
        for (int i = 0; i < (int) fixtures.size(); ++i)
        {
            const auto& f = fixtures[(size_t) i];
            const auto* t = typeOf (f);
            if (i == fixture || t == nullptr || f.universe != me.universe) continue;
            if (at < f.address + t->numChannels() && f.address < at + n) return false;
        }
        return true;
    };
    if (fits (me.address)) return me.address;
    for (int at = me.address + 1; at + n - 1 <= kUniverse; ++at) if (fits (at)) return at;
    for (int at = 1; at < me.address; ++at) if (fits (at)) return at;
    return -1;
}

void lightAsModel (const Preset& source, const FixtureType& from, int fromFirst, Preset& look, const FixtureType& to, int toFirst)
{
    const int n0 = from.numChannels(), n1 = to.numChannels();
    if (fromFirst < 0 || toFirst < 0 || fromFirst + n0 > kChannels || toFirst + n1 > kChannels) return;
    auto value = [&] (int c) { return (int) source.values[(size_t) (fromFirst + c)]; };
    auto effect = [&] (int c) { return source.fx[(size_t) (fromFirst + c)]; };
    bool colourLit = false;   // (a model without a dimmer before: full where it had colour)
    for (int c = 0; c < n0; ++c)
        if (isColourKind (from.channels[(size_t) c]) && (value (c) > 0 || effect (c).shape != FxShape::None)) colourLit = true;

    // each channel from the one that does the same (the first of its kind when the old model has fewer of them)
    std::map<ChannelKind, int> seen;
    for (int c = 0; c < n1; ++c)
    {
        const auto k = to.channels[(size_t) c];
        const int occurrence = seen[k]++;
        int j = from.indexOfKind (k, occurrence);
        if (j < 0 && occurrence > 0) j = from.indexOfKind (k);
        int v = 0;
        ChannelFx fx {};
        if (j >= 0) { v = value (j); fx = effect (j); }
        else if (k == ChannelKind::Dimmer && colourLit) v = 255;
        look.values[(size_t) (toFirst + c)] = (uint8_t) v;
        look.fx[(size_t) (toFirst + c)] = fx;
    }
    // white on a model without it: into red, green and blue
    const int w0 = from.indexOfKind (ChannelKind::White);
    if (w0 >= 0 && to.indexOfKind (ChannelKind::White) < 0 && value (w0) > 0)
        for (int c = 0; c < n1; ++c)
        {
            const auto k = to.channels[(size_t) c];
            if (k != ChannelKind::Red && k != ChannelKind::Green && k != ChannelKind::Blue) continue;
            auto& v = look.values[(size_t) (toFirst + c)];
            v = (uint8_t) juce::jmin (255, (int) v + value (w0));
        }
    // a dimmer on a model without one: into its colours (its effect too: the colours go between the dimmer's levels)
    const int d0 = from.indexOfKind (ChannelKind::Dimmer);
    if (d0 >= 0 && to.indexOfKind (ChannelKind::Dimmer) < 0)
    {
        const int dim = value (d0);
        const auto dimFx = effect (d0);
        for (int c = 0; c < n1; ++c)
        {
            if (! isColourKind (to.channels[(size_t) c])) continue;
            auto& v = look.values[(size_t) (toFirst + c)];
            auto& fx = look.fx[(size_t) (toFirst + c)];
            const int full = v;
            if (dimFx.shape != FxShape::None && fx.shape == FxShape::None && full > 0)
            {
                fx = dimFx;
                fx.high = (uint8_t) juce::roundToInt ((float) full * (float) dimFx.high / 255.0f);
            }
            v = (uint8_t) juce::roundToInt ((float) full * (float) dim / 255.0f);
        }
    }
}

int Show::typeIndexFor (const FixtureType& wanted)
{
    for (int i = 0; i < (int) types.size(); ++i)
    {
        const auto& t = types[(size_t) i];
        // (by its name, or as it was named apart: "RGB Par (7ch) 2")
        const bool named = t.name == wanted.name
                        || (t.name.startsWith (wanted.name + " ") && t.name.substring (wanted.name.length() + 1).containsOnly ("0123456789"));
        if (named && t.shape == wanted.shape && t.channels == wanted.channels && t.wheel == wanted.wheel) return i;
    }
    auto t = wanted;
    if (t.name.trim().isEmpty()) t.name = "Custom fixture";
    t.name = numberedName (t.name, [this] (const juce::String& n) { return std::any_of (types.begin(), types.end(), [&n] (const FixtureType& o) { return o.name == n; }); });
    types.push_back (t);
    return (int) types.size() - 1;
}

Show::ModelChange Show::replaceModel (const std::vector<int>& lights, int typeIndex)
{
    ModelChange out;
    if (! juce::isPositiveAndBelow (typeIndex, (int) types.size())) return out;
    const auto to = types[(size_t) typeIndex];

    // the lights that change, as they were
    struct Was { int fixture; FixtureType type; int first; };
    std::vector<Was> was;
    for (int i : lights)
    {
        if (! juce::isPositiveAndBelow (i, (int) fixtures.size())) continue;
        if (std::any_of (was.begin(), was.end(), [i] (const Was& w) { return w.fixture == i; })) continue;
        auto& f = fixtures[(size_t) i];
        if (f.typeIndex == typeIndex) continue;
        const auto* t = typeOf (f);
        if (t != nullptr) was.push_back ({ i, *t, f.firstChannel() });
        f.typeIndex = typeIndex;
        ++out.replaced;
    }

    // more channels than before that run into another light: along to the next free address
    for (const auto& w : was)
    {
        if (to.numChannels() <= w.type.numChannels()) continue;
        auto& f = fixtures[(size_t) w.fixture];
        const int at = addressFor (w.fixture, to.numChannels());
        if (at == f.address) continue;
        if (at < 0) { out.noRoom.add (f.name); continue; }
        out.moved.push_back ({ f.name, f.universe, f.address, at });
        f.address = at;
    }
    if (was.empty()) return out;

    // the looks that keep their own values: each light's channels moved over by what they do (all the lights' old
    // values are read before any is written: one may move to where another one was)
    auto takeOver = [&] (Preset& look)
    {
        const Preset source = look;
        for (const auto& w : was)
            for (int c = 0; c < w.type.numChannels(); ++c)
                if (const int ch = w.first + c; juce::isPositiveAndBelow (ch, kChannels)) { look.values[(size_t) ch] = 0; look.fx[(size_t) ch] = {}; }
        for (const auto& w : was)
            lightAsModel (source, w.type, w.first, look, to, fixtures[(size_t) w.fixture].firstChannel());
    };
    // factory looks edited by hand (the others are built again for the rig)
    std::set<int> built;
    for (const auto& spec : lookSpecs) built.insert (spec.index);
    for (int i = 0; i < kNumPresets && i < (int) presets.size(); ++i)
        if (! built.count (i) && ! presets[(size_t) i].isEmpty()) takeOver (presets[(size_t) i]);
    // My looks kept as made on this rig (the ones that follow are built from what was read of them)
    for (auto& h : handLooks)
        if ((h.keep || ! h.follows) && h.rig == rigName()) takeOver (h.made);
    return out;
}

juce::String Show::patchProblems() const
{
    std::array<int, kChannels> owner;
    owner.fill (-1);
    juce::StringArray problems;

    for (int i = 0; i < (int) fixtures.size(); ++i)
    {
        auto& f = fixtures[(size_t) i];
        auto* t = typeOf (f);
        if (t == nullptr) { problems.add (f.name + " has no fixture type."); continue; }

        for (int c = 0; c < t->numChannels(); ++c)
        {
            int ch = f.firstChannel() + c;
            if (f.address - 1 + c >= kUniverse || ! juce::isPositiveAndBelow (ch, kChannels))
            {
                problems.add (f.name + " runs past DMX channel 512.");
                break;
            }
            if (owner[(size_t) ch] >= 0)
            {
                problems.add (f.name + " overlaps " + fixtures[(size_t) owner[(size_t) ch]].name + " at DMX "
                              + (f.universe > 1 ? juce::String (f.universe) + "/" : juce::String()) + juce::String (f.address + c) + ".");
                break;
            }
            owner[(size_t) ch] = i;
        }
        // a universe the output can't reach: Art-Net and sACN send all eight, the DoReMiDi box two, the Open DMX cable and
        // the USB Pro one
        const int reach = (output.mode == OutputMode::OpenDmx || output.mode == OutputMode::UsbPro) ? 1
                        : (output.mode == OutputMode::ArtNet || output.mode == OutputMode::Sacn || output.mode == OutputMode::Off) ? kUniverses : 2;
        if (f.universe > reach)
            problems.add (f.name + " is on universe " + juce::String (f.universe) + ": "
                          + (reach == 1 ? juce::String ("this output sends universe 1 only") : juce::String ("only Art-Net and sACN send past universe 2")) + ".");
    }
    return problems.joinIntoString ("\n");
}

void Show::buildMasks (ChannelMask& intensity, ChannelMask& patched) const
{
    intensity.fill (false);
    patched.fill (false);

    for (auto& f : fixtures)
    {
        auto* t = typeOf (f);
        if (t == nullptr) continue;

        const bool hasDimmer = t->indexOfKind (ChannelKind::Dimmer) >= 0;

        for (int c = 0; c < t->numChannels(); ++c)
        {
            int ch = f.firstChannel() + c;
            if (! juce::isPositiveAndBelow (ch, kChannels)) continue;

            patched[(size_t) ch] = true;
            auto k = t->channels[(size_t) c];
            // The grand master scales dimmers; fixtures without a dimmer get their colour channels scaled.
            if (k == ChannelKind::Dimmer || (! hasDimmer && isColourKind (k)))
                intensity[(size_t) ch] = true;
        }
    }
}

} // namespace sl
