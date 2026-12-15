#include "Model.h"
#include "AutoLook.h"

#include <algorithm>
#include <iterator>

namespace sl
{

//==============================================================================
static const char* const kKindNames[] = {
    "Generic", "Dimmer", "Red", "Green", "Blue", "White", "Amber", "UV", "Strobe",
    "Pan", "Pan fine", "Tilt", "Tilt fine", "Colour wheel", "Gobo", "Speed", "Haze", "Fan", "Program", "Prism"
};
static_assert (std::size (kKindNames) == (size_t) ChannelKind::NumKinds);

juce::String kindName (ChannelKind k)
{
    auto i = (size_t) k;
    return i < std::size (kKindNames) ? kKindNames[i] : "Generic";
}

ChannelKind kindFromName (const juce::String& raw, bool* ok)
{
    auto s = raw.trim().toLowerCase().removeCharacters (" _-");

    for (size_t i = 0; i < std::size (kKindNames); ++i)
        if (juce::String (kKindNames[i]).toLowerCase().removeCharacters (" _-") == s)
        {
            if (ok) *ok = true;
            return (ChannelKind) i;
        }

    // a few common aliases
    struct Alias { const char* name; ChannelKind kind; };
    static const Alias aliases[] = {
        { "dim", ChannelKind::Dimmer }, { "intensity", ChannelKind::Dimmer }, { "master", ChannelKind::Dimmer },
        { "r", ChannelKind::Red }, { "g", ChannelKind::Green }, { "b", ChannelKind::Blue },
        { "w", ChannelKind::White }, { "a", ChannelKind::Amber }, { "uv", ChannelKind::UV },
        { "shutter", ChannelKind::Strobe }, { "strobo", ChannelKind::Strobe },
        { "color", ChannelKind::ColorWheel }, { "colour", ChannelKind::ColorWheel }, { "colorwheel", ChannelKind::ColorWheel },
        { "panfine", ChannelKind::PanFine }, { "tiltfine", ChannelKind::TiltFine },
        { "fog", ChannelKind::Haze }, { "smoke", ChannelKind::Haze }, { "generic", ChannelKind::Generic },
        { "other", ChannelKind::Generic }, { "macro", ChannelKind::Program }, { "mode", ChannelKind::Program },
        { "programme", ChannelKind::Program }, { "function", ChannelKind::Program }, { "functionselect", ChannelKind::Program },
        { "effect", ChannelKind::Program }, { "programspeed", ChannelKind::Speed }, { "effectspeed", ChannelKind::Speed },
    };

    for (auto& a : aliases)
        if (s == a.name)
        {
            if (ok) *ok = true;
            return a.kind;
        }

    if (ok) *ok = false;
    return ChannelKind::Generic;
}

juce::StringArray allKindNames()
{
    juce::StringArray a;
    for (auto* n : kKindNames) a.add (n);
    return a;
}

bool isColourKind (ChannelKind k)
{
    return k == ChannelKind::Red || k == ChannelKind::Green || k == ChannelKind::Blue
        || k == ChannelKind::White || k == ChannelKind::Amber || k == ChannelKind::UV;
}

static const char* const kShapeNames[] = { "Par", "Bar", "Moving head", "Strobe", "Wash", "Hazer" };
static_assert (std::size (kShapeNames) == (size_t) FixtureShape::NumShapes);

juce::String shapeName (FixtureShape s)
{
    auto i = (size_t) s;
    return i < std::size (kShapeNames) ? kShapeNames[i] : "Par";
}

FixtureShape shapeFromName (const juce::String& n)
{
    for (size_t i = 0; i < std::size (kShapeNames); ++i)
        if (n.equalsIgnoreCase (kShapeNames[i]))
            return (FixtureShape) i;
    return FixtureShape::Par;
}

juce::StringArray allShapeNames()
{
    juce::StringArray a;
    for (auto* n : kShapeNames) a.add (n);
    return a;
}

juce::StringArray allFxShapeNames()
{
    return { "No FX", "Sine", "Triangle", "Saw up", "Saw down", "Square", "Pulse", "Random", "Smooth random", "Fade, then off" };
}

namespace
{
    const float speedCodes[] = { 0.25f, 0.5f, 2.0f / 3.0f, 1.5f, 2.0f, 4.0f };   // velocity 1, 2, ... 6
}

float speedForVelocity (int velocity)
{
    return velocity >= 1 && velocity <= 6 ? speedCodes[velocity - 1] : 1.0f;
}

int velocityForSpeed (float speed)
{
    for (int i = 0; i < 6; ++i)
        if (std::abs (speedCodes[i] - speed) < 1.0e-3f) return i + 1;
    return kNormalVelocity;
}

const std::vector<float>& noteSpeeds()
{
    static const std::vector<float> s { 0.25f, 0.5f, 2.0f / 3.0f, 1.0f, 1.5f, 2.0f, 4.0f };
    return s;
}

juce::String speedLabel (float speed)
{
    if (std::abs (speed - 1.0f) < 1.0e-3f) return {};
    if (std::abs (speed - 0.25f) < 1.0e-3f) return "1/4x";
    if (std::abs (speed - 0.5f) < 1.0e-3f) return "1/2x";
    if (std::abs (speed - 2.0f / 3.0f) < 1.0e-3f) return "2/3x";
    return juce::String (speed, speed == std::floor (speed) ? 0 : 1) + "x";
}

juce::StringArray allOutputModeNames()
{
    return { "Output off", "MIDI out of plugin (DoReMiDi via host)", "MIDI device (DoReMiDi direct)", "Open DMX (USB)", "Art-Net (network)", "sACN / E1.31 (network)", "Enttec DMX USB Pro" };
}

const std::vector<float>& fxRates()
{
    static const std::vector<float> r { 0.0625f, 0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f };
    return r;
}

const std::vector<FadeNote>& fadeNotes()
{
    static const std::vector<FadeNote> n {
        { 0.25f, "1/16 note" }, { 0.5f, "1/8 note" }, { 1.0f, "1/4 note (1 beat)" }, { 2.0f, "1/2 note" },
        { 4.0f, "Whole note (1 bar)" }, { 8.0f, "2 bars" }, { 16.0f, "4 bars" },
    };
    return n;
}

juce::String fadeDescription (float fadeMs, float fadeBeats)
{
    if (fadeBeats > 0.0f)
    {
        for (auto& n : fadeNotes())
            if (std::abs (n.beats - fadeBeats) < 1e-3f) return n.name;
        return juce::String (fadeBeats, 2) + " beats";
    }
    return fadeMs <= 0.0f ? juce::String ("no fade") : juce::String (juce::roundToInt (fadeMs)) + " ms";
}

juce::String partFadeDescription (const SongPart& part, const Preset* look)
{
    if (part.ownFade)
        return part.fadeBeats <= 0.0f && part.fadeMs <= 0.0f ? juce::String ("cut") : fadeDescription (part.fadeMs, part.fadeBeats);
    if (look == nullptr) return "look's own";
    return "look's own (" + (look->fadeBeats <= 0.0f && look->fadeMs <= 0.0f ? juce::String ("cut") : fadeDescription (look->fadeMs, look->fadeBeats)) + ")";
}

juce::String curveName (DimmerCurve c)
{
    switch (c)
    {
        case DimmerCurve::Led:    return "led";
        case DimmerCurve::SCurve: return "s-curve";
        case DimmerCurve::Linear:
        case DimmerCurve::NumCurves:
        default:                  return "linear";
    }
}

juce::String curveLabel (DimmerCurve c)
{
    switch (c)
    {
        case DimmerCurve::Led:    return "LED (square law)";
        case DimmerCurve::SCurve: return "S-curve";
        case DimmerCurve::Linear:
        case DimmerCurve::NumCurves:
        default:                  return "Linear";
    }
}

DimmerCurve curveFromName (const juce::String& name)
{
    for (int i = 0; i < (int) DimmerCurve::NumCurves; ++i)
        if (curveName ((DimmerCurve) i).equalsIgnoreCase (name.trim())) return (DimmerCurve) i;
    return DimmerCurve::Linear;
}

float applyCurve (DimmerCurve c, float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    switch (c)
    {
        case DimmerCurve::Led:    return v * v;
        case DimmerCurve::SCurve: return v * v * (3.0f - 2.0f * v);
        case DimmerCurve::Linear:
        case DimmerCurve::NumCurves:
        default:                  return v;
    }
}

DimmerCurve defaultCurveFor (const FixtureType& t)
{
    for (auto k : t.channels)
        if (k == ChannelKind::Red || k == ChannelKind::Green || k == ChannelKind::Blue || k == ChannelKind::White || k == ChannelKind::Amber)
            return DimmerCurve::Led;
    return DimmerCurve::Linear;
}

juce::String fxRateName (float beats)
{
    if (beats >= 1.0f)
    {
        auto b = juce::roundToInt (beats);
        return juce::String (b) + (b == 1 ? " beat" : " beats");
    }
    return "1/" + juce::String (juce::roundToInt (1.0f / beats)) + " beat";
}

//==============================================================================
int FixtureType::indexOfKind (ChannelKind k, int occurrence) const
{
    for (int i = 0; i < (int) channels.size(); ++i)
        if (channels[(size_t) i] == k && occurrence-- == 0)
            return i;
    return -1;
}

juce::String FixtureType::channelListString() const
{
    juce::StringArray parts;
    for (auto k : channels) parts.add (kindName (k));
    return parts.joinIntoString (", ");
}

bool FixtureType::parseChannelList (const juce::String& text, std::vector<ChannelKind>& out, juce::String& error)
{
    out.clear();
    juce::StringArray parts;
    parts.addTokens (text, ",;\n", "");
    parts.trim();
    parts.removeEmptyStrings();

    for (auto& p : parts)
    {
        bool ok = false;
        auto k = kindFromName (p, &ok);
        if (! ok)
        {
            error = "Unknown channel \"" + p + "\". Use one of: " + allKindNames().joinIntoString (", ");
            return false;
        }
        out.push_back (k);
    }

    if (out.empty())  { error = "A fixture type needs at least one channel."; return false; }
    if (out.size() > 64) { error = "That's more than 64 channels; split it into several fixtures."; return false; }
    return true;
}

//==============================================================================
bool Preset::isEmpty() const
{
    if (name.isNotEmpty()) return false;
    for (auto v : values) if (v != 0) return false;
    for (auto& f : fx) if (f.shape != FxShape::None) return false;
    return true;
}

void Preset::clear()
{
    name = {};
    fadeMs = 0.0f;
    fadeBeats = 0.0f;
    autoMade = false;
    values.fill (0);
    fx.fill (ChannelFx {});
}

juce::String presetLabel (int i)
{
    const auto label = juce::String::charToString ((juce::juce_wchar) ('A' + (i % kNumPresets) / kPadsPerBank)) + juce::String (i % kPadsPerBank + 1);
    return isUserPreset (i) ? "My " + label : label;
}

//==============================================================================
bool flashPartTakes (FlashPart part, ChannelKind k)
{
    const bool position = k == ChannelKind::Pan || k == ChannelKind::PanFine || k == ChannelKind::Tilt
                       || k == ChannelKind::TiltFine || k == ChannelKind::Speed;
    switch (part)
    {
        case FlashPart::Position: return position;
        case FlashPart::Look:     return ! position;
        case FlashPart::Beam:     return k == ChannelKind::Gobo || k == ChannelKind::Prism;
        case FlashPart::All:      break;
    }
    return true;
}

juce::String flashPartName (FlashPart p)
{
    switch (p)
    {
        case FlashPart::Position: return "position";
        case FlashPart::Look:     return "look";
        case FlashPart::Beam:     return "beam";
        case FlashPart::All:      break;
    }
    return {};
}

FlashPart flashPartFromName (const juce::String& s)
{
    if (s == "position") return FlashPart::Position;
    if (s == "look")     return FlashPart::Look;
    if (s == "beam")     return FlashPart::Beam;
    return FlashPart::All;
}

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

//==============================================================================
// JSON (de)serialisation

static juce::var colourToVar (juce::Colour c) { return c.toString(); }
static juce::Colour colourFromVar (const juce::var& v, juce::Colour fallback)
{
    return v.isString() ? juce::Colour::fromString (v.toString()) : fallback;
}

template <typename T>
static T getOr (const juce::var& obj, const char* key, T fallback)
{
    auto v = obj.getProperty (key, juce::var());
    if (v.isVoid()) return fallback;
    if constexpr (std::is_same_v<T, bool>)  return (bool) v;
    else if constexpr (std::is_same_v<T, int>) return (int) v;
    else if constexpr (std::is_same_v<T, float>) return (float) (double) v;
    else if constexpr (std::is_same_v<T, double>) return (double) v;
    else return T (v.toString());
}

//==============================================================================
// Roles and factory looks as intent

juce::String roleName (FixtureRole r)
{
    static const char* n[] = { "auto", "front", "back", "bar", "head", "centre" };
    return n[juce::jlimit (0, (int) FixtureRole::NumRoles - 1, (int) r)];
}

juce::String roleLabel (FixtureRole r)
{
    static const char* n[] = { "Auto", "Front", "Back (behind the drummer)", "Bar", "Moving head", "Centre" };
    return n[juce::jlimit (0, (int) FixtureRole::NumRoles - 1, (int) r)];
}

FixtureRole roleFromName (const juce::String& name)
{
    for (int i = 0; i < (int) FixtureRole::NumRoles; ++i)
        if (roleName ((FixtureRole) i).equalsIgnoreCase (name.trim())) return (FixtureRole) i;
    return FixtureRole::Auto;
}

FixtureRole effectiveRole (const Fixture& f, const FixtureType* t)
{
    if (f.role != FixtureRole::Auto) return f.role;
    if (t != nullptr && t->shape == FixtureShape::MovingHead) return FixtureRole::Head;
    if (t != nullptr && t->shape == FixtureShape::Bar) return FixtureRole::Bar;
    if (f.behindDrums) return FixtureRole::Back;
    if (std::abs (f.x - 0.5f) < 0.05f) return FixtureRole::Centre;
    return FixtureRole::Front;
}

char fixtureSide (const Fixture& f)
{
    return f.x < 0.45f ? 'L' : f.x > 0.55f ? 'R' : 'C';
}

//==============================================================================
// brightness trims per kind of light

juce::var trimsToVar (const Trims& t)
{
    auto o = std::make_unique<juce::DynamicObject>();
    for (auto role : kTrimRoles)
        if (const float v = t[(size_t) role]; std::abs (v - 1.0f) > 1.0e-4f)
            o->setProperty (roleName (role), (double) juce::roundToInt (v * 100.0f) / 100.0);
    return juce::var (o.release());
}

Trims trimsFromVar (const juce::var& v)
{
    auto t = neutralTrims();
    if (auto* o = v.getDynamicObject())
        for (auto role : kTrimRoles)
            if (o->hasProperty (roleName (role)))
                t[(size_t) role] = juce::jlimit (0.0f, kMaxTrim, (float) (double) o->getProperty (roleName (role)));
    return t;
}

void applyTrim (const FixtureType& type, float trim, float* ch)
{
    if (std::abs (trim - 1.0f) < 1.0e-4f) return;
    const int n = type.numChannels();
    if (const int d = type.indexOfKind (ChannelKind::Dimmer); d >= 0)
    {
        ch[d] *= trim;
        return;
    }
    // no dimmer: the colour carries the brightness. Up: only until the brightest colour is at full, so a mix keeps
    // its colour (a dim orange gets brighter, a full one stays orange)
    float factor = trim, peak = 0.0f;
    for (int i = 0; i < n; ++i)
        if (isColourKind (type.channels[(size_t) i])) peak = juce::jmax (peak, ch[i]);
    if (trim > 1.0f) factor = peak > 0.0f ? juce::jmin (trim, juce::jmax (1.0f, 255.0f / peak)) : 1.0f;
    for (int i = 0; i < n; ++i)
        if (isColourKind (type.channels[(size_t) i])) ch[i] *= factor;
}

//==============================================================================
// head positions

juce::StringArray defaultHeadPositions()
{
    return { "Singer", "Drummer", "Guitar L", "Guitar R", "Audience", "Floor", "Up" };
}

Fixture::Aim headPositionGuess (const juce::String& position, char side)
{
    // the looks' numbers: pan 128 faces the audience, tilt 128 is straight up (or down, hung), above 128 the head leans
    // forward, below backwards. A head on the left reaches the middle with pan below 128 (as "heads audience" does).
    const auto n = position.toLowerCase();
    auto bySide = [side] (int l, int c, int r) { return side == 'L' ? l : side == 'R' ? r : c; };
    if (n.contains ("sing") || n.contains ("vocal") || n.contains ("vox")) return { bySide (116, 128, 140), 165 };
    if (n.contains ("drum")) return { bySide (140, 128, 116), 95 };   // behind: leaning back turns the side round
    if (n.contains ("guitar") || n.contains ("bass") || n.contains ("keys"))
    {
        const bool right = n.endsWith (" r") || n.contains ("right") || n.contains ("bass");
        return right ? Fixture::Aim { bySide (104, 116, 124), 165 } : Fixture::Aim { bySide (132, 140, 152), 165 };
    }
    if (n.contains ("audience") || n.contains ("crowd")) return { bySide (120, 128, 136), 185 };
    if (n.contains ("floor")) return { bySide (124, 128, 132), 145 };
    if (n.contains ("up") || n.contains ("sky")) return { 128, 128 };
    return { 128, 150 };
}

Fixture::Aim Show::aimFor (int fixture, const juce::String& position) const
{
    if (! juce::isPositiveAndBelow (fixture, (int) fixtures.size())) return {};
    const auto& f = fixtures[(size_t) fixture];
    if (const auto it = f.aims.find (position); it != f.aims.end()) return it->second;
    return headPositionGuess (position, fixtureSide (f));
}

std::array<int, 4> Show::lookSpanOf (int fixture) const
{
    std::array<int, 4> span { 255, 0, 255, 0 };
    if (! juce::isPositiveAndBelow (fixture, (int) fixtures.size())) return { 0, 255, 0, 255 };
    const auto& f = fixtures[(size_t) fixture];
    const auto* t = typeOf (f);
    const int pi = t != nullptr ? t->indexOfKind (ChannelKind::Pan) : -1, ti = t != nullptr ? t->indexOfKind (ChannelKind::Tilt) : -1;
    const int pc = pi < 0 ? -1 : f.firstChannel() + pi, tc = ti < 0 ? -1 : f.firstChannel() + ti;
    auto take = [&span] (int which, int v) { span[(size_t) which * 2] = juce::jmin (span[(size_t) which * 2], v); span[(size_t) which * 2 + 1] = juce::jmax (span[(size_t) which * 2 + 1], v); };
    for (const auto& p : presets)
    {
        const bool panIn = juce::isPositiveAndBelow (pc, kChannels), tiltIn = juce::isPositiveAndBelow (tc, kChannels);
        // a look that leaves the head alone has 0 and 0 there (and no effect): not a place it points
        const bool moves = (panIn && (p.values[(size_t) pc] != 0 || p.fx[(size_t) pc].shape != FxShape::None))
                        || (tiltIn && (p.values[(size_t) tc] != 0 || p.fx[(size_t) tc].shape != FxShape::None));
        if (! moves) continue;
        for (auto [which, c] : { std::pair (0, tc), std::pair (1, pc) })
        {
            if (! juce::isPositiveAndBelow (c, kChannels)) continue;
            take (which, p.values[(size_t) c]);
            if (p.fx[(size_t) c].shape != FxShape::None) take (which, p.fx[(size_t) c].high);
        }
    }
    for (const auto& [name, aim] : f.aims) { take (0, aim.tilt); take (1, aim.pan); }
    for (int which = 0; which < 2; ++which)
    {
        auto& lo = span[(size_t) which * 2];
        auto& hi = span[(size_t) which * 2 + 1];
        if (lo > hi) { lo = 120; hi = 136; }              // nothing moves it: around the middle
        if (hi - lo < 16) { const int mid = (lo + hi) / 2; lo = juce::jmax (0, mid - 8); hi = juce::jmin (255, lo + 16); }
    }
    return span;
}

juce::StringArray Show::aimedPositions() const
{
    juce::StringArray out;
    for (const auto& name : headPositions)
        for (const auto& f : fixtures)
            if (f.aims.count (name) > 0) { out.add (name); break; }
    return out;
}

juce::String Show::headPosition (const juce::String& anyCase) const
{
    for (const auto& name : headPositions)
        if (name.equalsIgnoreCase (anyCase.trim())) return name;
    return {};
}

namespace
{
    template <typename Fn> void forEachPositionOp (Show& s, Fn&& fn)
    {
        for (auto& spec : s.lookSpecs) for (auto& op : spec.ops) if (op.type == LookOp::Type::Position) fn (op);
        for (auto& h : s.handLooks) for (auto& op : h.spec.ops) if (op.type == LookOp::Type::Position) fn (op);
    }
}

bool Show::renameHeadPosition (const juce::String& from, const juce::String& wanted)
{
    const auto to = wanted.trim();
    if (to.isEmpty() || from == to || ! headPositions.contains (from)) return false;
    if (headPosition (to).isNotEmpty() && ! headPosition (to).equalsIgnoreCase (from)) return false;
    headPositions.set (headPositions.indexOf (from), to);
    auto renameIn = [&] (std::vector<Fixture>& list)
    {
        for (auto& f : list)
            if (const auto it = f.aims.find (from); it != f.aims.end())
            {
                const auto aim = it->second;
                f.aims.erase (it);
                f.aims[to] = aim;
            }
    };
    renameIn (fixtures);
    for (auto& r : rigs) renameIn (r.fixtures);
    forEachPositionOp (*this, [&] (LookOp& op) { if (op.colour == from) op.colour = to; });
    // the position pads Calibrate made, and their looks, are named for it
    for (auto& h : handLooks)
        if (h.made.name == "Heads at " + from && juce::isPositiveAndBelow (h.spec.index, (int) presets.size()))
        {
            h.spec.name = h.made.name = h.shown.name = "Heads at " + to;
            presets[(size_t) h.spec.index].name = h.made.name;
        }
    for (auto& fl : flashes)
        if (fl.name == "Heads: " + from) fl.name = "Heads: " + to;
    return true;
}

void Show::removeHeadPosition (const juce::String& name)
{
    headPositions.removeString (name);
    for (auto& f : fixtures) f.aims.erase (name);
    for (auto& r : rigs) for (auto& f : r.fixtures) f.aims.erase (name);
    rebuildFactoryLooks();
}

void Show::setAim (int fixture, const juce::String& position, Fixture::Aim aim)
{
    if (! juce::isPositiveAndBelow (fixture, (int) fixtures.size())) return;
    aim.pan = juce::jlimit (0, 255, aim.pan);
    aim.tilt = juce::jlimit (0, 255, aim.tilt);
    fixtures[(size_t) fixture].aims[position] = aim;
    rebuildFactoryLooks();   // the looks that aim at it (factory ones and My looks) point there now
}

bool Show::keepAims (int fixture, const Calibration& before)
{
    if (! juce::isPositiveAndBelow (fixture, (int) fixtures.size())) return false;
    auto& f = fixtures[(size_t) fixture];
    bool changed = false;
    for (auto& [name, aim] : f.aims)
    {
        const Fixture::Aim to { juce::jlimit (0, 255, juce::roundToInt (f.cal.lookForSentPan ((float) before.sentPan ((float) aim.pan)))),
                                juce::jlimit (0, 255, juce::roundToInt (f.cal.lookForSentTilt ((float) before.sentTilt ((float) aim.tilt)))) };
        if (! (to == aim)) { aim = to; changed = true; }
    }
    if (changed) rebuildFactoryLooks();
    return changed;
}

int Show::addPositionPad (const juce::String& position)
{
    auto spec = positionLook (position);
    // its look: the one of My looks that has it already, else an empty slot
    int slot = -1;
    for (int i = kNumPresets; i < kAllPresets && slot < 0; ++i)
        if (const auto* h = handLook (i); h != nullptr && presets[(size_t) i].name == spec.name
            && std::any_of (h->spec.ops.begin(), h->spec.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Position; }))
            slot = i;
    for (int i = kNumPresets; i < kAllPresets && slot < 0; ++i)
        if (presets[(size_t) i].isEmpty() && handLook (i) == nullptr) slot = i;
    if (slot < 0) return -1;

    int pad = -1;
    for (int i = 0; i < (int) flashes.size() && pad < 0; ++i)
        if (flashes[(size_t) i].preset == slot) pad = i;
    for (int i = 0; i < (int) flashes.size() && pad < 0; ++i)
        if (flashes[(size_t) i].isEmpty()) pad = i;
    if (pad < 0) return -1;

    spec.index = slot;
    HandLook h;
    h.spec = spec;
    h.follows = true;
    h.rig = rigName();
    h.rigKey = rigKey();
    h.made = renderSpec (spec);
    h.made.name = spec.name;
    h.made.fadeBeats = spec.fadeBeats;
    h.shown = h.made;
    h.hasShown = true;
    presets[(size_t) slot] = h.made;
    if (auto* old = handLook (slot)) *old = h;
    else handLooks.push_back (h);

    auto& fl = flashes[(size_t) pad];
    if (fl.preset != slot)
    {
        fl = Flash {};
        fl.name = "Heads: " + position;
        fl.preset = slot;
        fl.part = FlashPart::Position;
        for (int i = 0; i < (int) fixtures.size(); ++i)
            if (const auto* t = typeOf (fixtures[(size_t) i]); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0)
                fl.fixtures.push_back (i);
    }
    return pad;
}

LookSpec Show::positionLook (const juce::String& position)
{
    LookSpec spec;
    spec.name = "Heads at " + position;
    spec.fadeBeats = 1.0f;
    for (char side : { 'L', 'R', 'C' })
    {
        LookOp op;
        op.type = LookOp::Type::Position;
        op.role = FixtureRole::Head;
        op.side = side;
        op.colour = position;
        spec.ops.push_back (op);
    }
    return spec;
}

static juce::var specToVar (const LookSpec& spec)
{
    juce::Array<juce::var> ops;
    for (auto& op : spec.ops)
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("op", op.type == LookOp::Type::Colour ? "colour" : op.type == LookOp::Type::Fx ? "fx"
                              : op.type == LookOp::Type::Position ? "position" : "set");
        o->setProperty ("role", roleName (op.role));
        o->setProperty ("side", juce::String::charToString ((juce::juce_wchar) op.side));
        // (a step for one light or a group: older Hedrons read it as its role and side)
        if (op.light.isNotEmpty()) o->setProperty ("light", op.light);
        if (op.group.isNotEmpty()) o->setProperty ("group", op.group);
        if (op.type == LookOp::Type::Position)
            o->setProperty ("position", op.colour);
        else if (op.type == LookOp::Type::Colour)
        {
            o->setProperty ("colour", op.colour);
            o->setProperty ("level", op.level);
            if (op.slot.isNotEmpty()) o->setProperty ("slot", op.slot);
        }
        else
        {
            o->setProperty ("kind", kindName (op.kind));
            if (op.forType.isNotEmpty()) o->setProperty ("for", op.forType);
            if (op.type == LookOp::Type::Set) o->setProperty ("value", op.value);
            else
            {
                o->setProperty ("shape", (int) op.shape);
                o->setProperty ("high", op.high);
                o->setProperty ("rate", op.rate);
                static const char* spreads[] = { "stage", "stage-rl", "stage-out", "stage-in" };
                o->setProperty ("phase", op.stagePhase ? juce::var (spreads[juce::jlimit (0, 3, op.spread)]) : juce::var (op.phase));
                if (op.base >= 0) o->setProperty ("base", op.base);
            }
        }
        ops.add (o.release());
    }
    return ops;
}

static LookSpec specFromVar (int index, const Preset& preset, const juce::Array<juce::var>& ops)
{
    LookSpec spec;
    spec.index = index;
    spec.name = preset.name;
    spec.fadeBeats = preset.fadeBeats;
    for (auto& v : ops)
    {
        LookOp op;
        const auto type = v.getProperty ("op", "set").toString();
        op.type = type == "colour" ? LookOp::Type::Colour : type == "fx" ? LookOp::Type::Fx
                : type == "position" ? LookOp::Type::Position : LookOp::Type::Set;
        op.role = roleFromName (v.getProperty ("role", "front").toString());
        if (op.role == FixtureRole::Auto) op.role = FixtureRole::Front;
        op.side = (char) v.getProperty ("side", "C").toString()[0];
        op.colour = v.getProperty (op.type == LookOp::Type::Position ? "position" : "colour", "").toString();
        op.level = juce::jlimit (0, 255, (int) v.getProperty ("level", 255));
        op.kind = kindFromName (v.getProperty ("kind", "Dimmer").toString());
        op.value = juce::jlimit (0, 255, (int) v.getProperty ("value", 0));
        op.shape = (FxShape) juce::jlimit (0, (int) FxShape::NumShapes - 1, (int) v.getProperty ("shape", 0));
        op.high = juce::jlimit (0, 255, (int) v.getProperty ("high", 255));
        op.rate = juce::jlimit (1.0f / 64.0f, 64.0f, (float) (double) v.getProperty ("rate", 1.0));
        const auto ph = v.getProperty ("phase", 0.0);
        op.stagePhase = ph.isString() && ph.toString().startsWith ("stage");
        op.spread = ! op.stagePhase ? 0 : ph.toString() == "stage-rl" ? 1 : ph.toString() == "stage-out" ? 2 : ph.toString() == "stage-in" ? 3 : 0;
        op.phase = op.stagePhase ? 0.0f : juce::jlimit (0.0f, 1.0f, (float) (double) ph);
        op.base = v.hasProperty ("base") ? juce::jlimit (0, 255, (int) v.getProperty ("base", 0)) : -1;
        op.forType = v.getProperty ("for", {}).toString();
        if (op.type == LookOp::Type::Colour) op.slot = v.getProperty ("slot", {}).toString();
        op.light = v.getProperty ("light", {}).toString();
        op.group = v.getProperty ("group", {}).toString();
        spec.ops.push_back (op);
    }
    return spec;
}

juce::String roleWord (FixtureRole r)
{
    switch (r)
    {
        case FixtureRole::Bar:    return "Bars";
        case FixtureRole::Back:   return "Drums";
        case FixtureRole::Head:   return "Heads";
        case FixtureRole::Centre: return "Centre";
        case FixtureRole::Front:
        case FixtureRole::Auto:
        case FixtureRole::NumRoles: break;
    }
    return "Front";
}

std::vector<FixtureRole> headStandIns() { return { FixtureRole::Bar, FixtureRole::Front, FixtureRole::Back, FixtureRole::Centre }; }

juce::String nameForStandIn (const juce::String& name, FixtureRole standIn)
{
    juce::StringArray words;
    words.addTokens (name, " ", "");
    bool changed = false;
    for (auto& w : words)
        if (w.equalsIgnoreCase ("heads") || w.equalsIgnoreCase ("head"))
        {
            const auto to = roleWord (standIn);
            w = juce::CharacterFunctions::isUpperCase (w[0]) ? to : to.toLowerCase();
            changed = true;
        }
    return changed ? words.joinIntoString (" ") : juce::String();
}

std::vector<int> Show::lightsFor (const LookOp& op) const
{
    if (op.light.isNotEmpty())
    {
        std::vector<int> named;
        for (int i = 0; i < (int) fixtures.size(); ++i) if (fixtures[(size_t) i].name == op.light) named.push_back (i);
        return named;
    }
    if (op.group.isNotEmpty()) return groupLights (op.group);
    return fixturesFor (op.role, op.side);
}

std::vector<int> Show::fixturesFor (FixtureRole role, char side) const
{
    // the role, or the nearest one this rig has: a rig without bars lights its front pars instead, and so on
    static const std::map<FixtureRole, std::vector<FixtureRole>> fallback {
        { FixtureRole::Front,  { FixtureRole::Front, FixtureRole::Bar, FixtureRole::Centre, FixtureRole::Back } },
        { FixtureRole::Bar,    { FixtureRole::Bar, FixtureRole::Front, FixtureRole::Centre } },
        { FixtureRole::Back,   { FixtureRole::Back, FixtureRole::Centre, FixtureRole::Front, FixtureRole::Bar } },
        { FixtureRole::Centre, { FixtureRole::Centre, FixtureRole::Back, FixtureRole::Front, FixtureRole::Bar } },
        { FixtureRole::Head,   { FixtureRole::Head } },
    };
    std::vector<FixtureRole> roles (fixtures.size());
    for (size_t i = 0; i < fixtures.size(); ++i) roles[i] = effectiveRole (fixtures[i], typeOf (fixtures[i]));

    FixtureRole use = FixtureRole::Auto;
    if (auto it = fallback.find (role); it != fallback.end())
        for (auto r : it->second)
            if (std::find (roles.begin(), roles.end(), r) != roles.end()) { use = r; break; }
    if (use == FixtureRole::Auto) return {};

    std::vector<int> all, onSide, centre;
    for (size_t i = 0; i < fixtures.size(); ++i)
    {
        if (roles[i] != use) continue;
        all.push_back ((int) i);
        const char s = fixtureSide (fixtures[i]);
        if (s == 'C') centre.push_back ((int) i);
        if (s == side || s == 'C') onSide.push_back ((int) i);
    }
    if (side == 'C') return centre.empty() ? all : centre;   // a light for the middle: the middle ones, else all of them
    return onSide;
}

namespace
{
    const std::map<juce::String, std::array<int, 4>>& lookColours()
    {
        // (R, G, B, W) as in the library builder; RGB-only lights make white from R+G+B
        static const std::map<juce::String, std::array<int, 4>> c {
            { "red", { 255, 0, 0, 0 } }, { "orange", { 255, 70, 0, 0 } }, { "white", { 255, 255, 255, 255 } },
            { "warm", { 255, 140, 40, 200 } }, { "sunset", { 255, 30, 0, 0 } }, { "blue", { 0, 0, 255, 0 } },
            { "teal", { 0, 200, 160, 0 } }, { "purple", { 150, 0, 255, 0 } },
        };
        return c;
    }

    float round4 (double x) { x = std::fmod (x, 1.0); if (x < 0) x += 1.0; return (float) (std::round (x * 10000.0) / 10000.0); }

    /** What a colour wheel's slot names look like (R, G, B), for the slot nearest to an exact colour. */
    const std::map<juce::String, std::array<int, 3>>& slotColours()
    {
        static const std::map<juce::String, std::array<int, 3>> c {
            { "red", { 255, 0, 0 } }, { "orange", { 255, 70, 0 } }, { "white", { 255, 255, 255 } }, { "open", { 255, 255, 255 } },
            { "warm", { 255, 170, 90 } }, { "sunset", { 255, 30, 0 } }, { "blue", { 0, 0, 255 } }, { "teal", { 0, 200, 160 } },
            { "purple", { 150, 0, 255 } }, { "pink", { 255, 60, 160 } }, { "magenta", { 255, 0, 255 } }, { "cyan", { 0, 255, 255 } },
            { "green", { 0, 255, 0 } }, { "yellow", { 255, 220, 0 } }, { "amber", { 255, 150, 0 } }, { "uv", { 90, 0, 255 } },
            { "light blue", { 90, 160, 255 } }, { "lavender", { 180, 130, 255 } },
        };
        return c;
    }
}

bool lookColourRgbw (const juce::String& colour, std::array<int, 4>& rgbw)
{
    if (colour.startsWithChar ('#') && (colour.length() == 7 || colour.length() == 9)
        && colour.substring (1).containsOnly ("0123456789abcdefABCDEF"))
    {
        for (int i = 0; i < 4; ++i)
            rgbw[(size_t) i] = 1 + 2 * i < colour.length() - 1 ? colour.substring (1 + 2 * i, 3 + 2 * i).getHexValue32() : 0;
        return true;
    }
    const auto& cols = lookColours();
    if (const auto it = cols.find (colour); it != cols.end()) { rgbw = it->second; return true; }
    // a colour wheel's slot name that isn't one of the look colours ("pink", "green"): as light from RGB
    if (const auto it = slotColours().find (colour.toLowerCase().trim()); it != slotColours().end())
    {
        rgbw = { it->second[0], it->second[1], it->second[2], 0 };
        return true;
    }
    return false;
}

juce::String hexLookColour (int r, int g, int b, int w)
{
    auto h = [] (int v) { return juce::String::toHexString (juce::jlimit (0, 255, v)).paddedLeft ('0', 2).toUpperCase(); };
    return "#" + h (r) + h (g) + h (b) + (w > 0 ? h (w) : juce::String());
}

int nearestWheelSlot (const FixtureType& t, const std::array<int, 4>& rgbw)
{
    // the colour as light: its white mixed in, brought to full (a dim red is still red)
    std::array<float, 3> c { (float) juce::jmin (255, rgbw[0] + rgbw[3]), (float) juce::jmin (255, rgbw[1] + rgbw[3]), (float) juce::jmin (255, rgbw[2] + rgbw[3]) };
    const float top = juce::jmax (c[0], c[1], c[2]);
    if (top <= 0.0f) c = { 255.0f, 255.0f, 255.0f };
    else for (auto& v : c) v = v * 255.0f / top;
    int best = -1;
    float bestD = 0.0f;
    for (const auto& [name, value] : t.wheel)
    {
        const auto it = slotColours().find (name.toLowerCase().trim());
        if (it == slotColours().end()) continue;
        float d = 0.0f;
        for (size_t i = 0; i < 3; ++i) d += (c[i] - (float) it->second[i]) * (c[i] - (float) it->second[i]);
        if (best < 0 || d < bestD) { best = value; bestD = d; }
    }
    return best;
}

std::vector<float> Show::stagePhases (int spread) const
{
    // places across the stage, left to right (lights at the same place share one), for chase phases
    std::vector<float> xs;
    for (auto& f : fixtures)
        if (std::none_of (xs.begin(), xs.end(), [&f] (float x) { return std::abs (x - f.x) < 0.02f; })) xs.push_back (f.x);
    std::sort (xs.begin(), xs.end());
    // distances from the middle, outermost first (lights the same distance out, left and right, share one)
    std::vector<float> ds;
    for (float x : xs)
        if (std::none_of (ds.begin(), ds.end(), [x] (float d) { return std::abs (d - std::abs (x - 0.5f)) < 0.02f; })) ds.push_back (std::abs (x - 0.5f));
    std::sort (ds.begin(), ds.end(), std::greater<float>());
    auto stagePhase = [&xs, &ds] (const Fixture& f, int spread)
    {
        if (spread >= 2)
        {
            for (size_t i = 0; i < ds.size(); ++i)
                if (std::abs (ds[i] - std::abs (f.x - 0.5f)) < 0.02f)
                    return (double) (spread == 2 ? i : ds.size() - 1 - i) / (double) ds.size();
            return 0.0;
        }
        for (size_t i = 0; i < xs.size(); ++i)
            if (std::abs (xs[i] - f.x) < 0.02f) return (double) (spread == 1 ? xs.size() - 1 - i : i) / (double) xs.size();
        return 0.0;
    };

    std::vector<float> out;
    for (const auto& f : fixtures) out.push_back (round4 (stagePhase (f, spread)));
    return out;
}

Preset Show::renderSpec (const LookSpec& spec, const SongPalette* palette) const
{
    Preset p;
    p.name = spec.name;
    p.fadeBeats = spec.fadeBeats;

    // chase phases: each light's place across the stage, for each way a chase can run
    std::array<std::vector<float>, 4> phases;
    for (int spread = 0; spread < 4; ++spread) phases[(size_t) spread] = stagePhases (spread);

    for (auto& op : spec.ops)
        for (int fi : lightsFor (op))
        {
            const auto& f = fixtures[(size_t) fi];
            const auto* t = typeOf (f);
            if (t == nullptr) continue;
            auto chOf = [&] (ChannelKind k) { const int i = t->indexOfKind (k); return i < 0 ? -1 : f.firstChannel() + i; };
            auto put = [&] (ChannelKind k, int v)
            {
                const int c = chOf (k);
                if (juce::isPositiveAndBelow (c, kChannels)) p.values[(size_t) c] = (uint8_t) juce::jlimit (0, 255, v);
            };

            // a slot or a channel that only means something on one type: other lights are left as they are (open)
            if (op.type != LookOp::Type::Colour && op.forType.isNotEmpty() && op.forType != t->name) continue;

            if (op.type == LookOp::Type::Position)
            {
                // where this head was aimed for the position (lights that don't move are left as they are)
                if (chOf (ChannelKind::Pan) < 0 && chOf (ChannelKind::Tilt) < 0) continue;
                const auto aim = aimFor (fi, op.colour);
                put (ChannelKind::Pan, aim.pan);
                put (ChannelKind::Tilt, aim.tilt);
                put (ChannelKind::PanFine, 0);
                put (ChannelKind::TiltFine, 0);
                for (auto k : { ChannelKind::Pan, ChannelKind::Tilt, ChannelKind::PanFine, ChannelKind::TiltFine })
                    if (const int c = chOf (k); juce::isPositiveAndBelow (c, kChannels)) p.fx[(size_t) c] = {};
            }
            else if (op.type == LookOp::Type::Colour)
            {
                // a step that takes a song colour: the palette's, when there is one
                const auto songColour = palette != nullptr && op.slot.isNotEmpty() ? palette->colourFor (op.slot) : juce::String();
                const auto& colour = songColour.isNotEmpty() ? songColour : op.colour;
                const bool exact = colour.startsWithChar ('#');
                std::array<int, 4> rgbw { 255, 255, 255, 255 };
                lookColourRgbw (colour, rgbw);
                const bool hasDimmer = t->indexOfKind (ChannelKind::Dimmer) >= 0;
                put (ChannelKind::Dimmer, op.level);
                if (t->indexOfKind (ChannelKind::ColorWheel) >= 0)
                {
                    // a wheel: the colour's slot (the type's own map); an exact colour: the nearest named slot; else open/white
                    const auto w = t->wheel.find (colour);
                    const int nearest = exact && w == t->wheel.end() ? nearestWheelSlot (*t, rgbw) : -1;
                    put (ChannelKind::ColorWheel, w != t->wheel.end() ? w->second : nearest >= 0 ? nearest : (t->wheel.count ("white") ? t->wheel.at ("white") : 0));
                    put (ChannelKind::Pan, 128);
                    put (ChannelKind::Tilt, 170);
                    continue;
                }
                // an exact colour with white on a light without a white channel: the white mixed into R, G and B
                if (exact && rgbw[3] > 0 && t->indexOfKind (ChannelKind::White) < 0)
                    for (size_t i = 0; i < 3; ++i) rgbw[i] = juce::jmin (255, rgbw[i] + rgbw[3]);
                // without a dimmer channel the colour itself carries the level
                const float scale = hasDimmer ? 1.0f : (float) op.level / 255.0f;
                auto c = [&] (int v) { return juce::roundToInt ((float) v * scale); };
                put (ChannelKind::Red, c (rgbw[0]));
                put (ChannelKind::Green, c (rgbw[1]));
                put (ChannelKind::Blue, c (rgbw[2]));
                if (t->indexOfKind (ChannelKind::White) >= 0) put (ChannelKind::White, c (rgbw[3]));
            }
            else if (op.type == LookOp::Type::Set)
            {
                if (op.kind == ChannelKind::Dimmer && t->indexOfKind (ChannelKind::Dimmer) < 0)
                {
                    // no dimmer channel: the level scales the colour
                    for (auto k : { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Amber, ChannelKind::UV })
                        if (const int c = chOf (k); juce::isPositiveAndBelow (c, kChannels))
                            p.values[(size_t) c] = (uint8_t) juce::roundToInt (p.values[(size_t) c] * op.value / 255.0f);
                }
                else
                    put (op.kind, op.value);
            }
            else if (op.kind == ChannelKind::Dimmer && t->indexOfKind (ChannelKind::Dimmer) < 0)
            {
                // a dimmer effect (chase, strobe, pulse) on a light without a dimmer: the same effect on its colour,
                // scaled to the colour it has, so cheap RGB pars chase and strobe too
                for (auto k : { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Amber, ChannelKind::UV })
                {
                    const int c = chOf (k);
                    if (! juce::isPositiveAndBelow (c, kChannels)) continue;
                    // (the light may get this step more than once: a rig without bars or drum lights lights its front
                    // pars for them too. The colour is then the one the effect already rises to, not the value it was
                    // brought down to, or the look gets darker with every step: 255, 30, 4, 0)
                    auto& fx = p.fx[(size_t) c];
                    const int colour = fx.shape != FxShape::None ? (int) fx.high : (int) p.values[(size_t) c];
                    if (colour == 0) continue;
                    if (op.base >= 0) p.values[(size_t) c] = (uint8_t) juce::roundToInt (colour * op.base / 255.0f);
                    fx.shape = op.shape;
                    fx.high = (uint8_t) juce::roundToInt (colour * op.high / 255.0f);
                    fx.rate = op.rate;
                    fx.phase = op.stagePhase ? phases[(size_t) juce::jlimit (0, 3, op.spread)][(size_t) fi] : op.phase;
                }
            }
            else
            {
                const int c = chOf (op.kind);
                if (! juce::isPositiveAndBelow (c, kChannels)) continue;
                if (op.base >= 0) p.values[(size_t) c] = (uint8_t) op.base;
                auto& fx = p.fx[(size_t) c];
                fx.shape = op.shape;
                fx.high = (uint8_t) op.high;
                fx.rate = op.rate;
                fx.phase = op.stagePhase ? phases[(size_t) juce::jlimit (0, 3, op.spread)][(size_t) fi] : op.phase;
            }
        }
    return p;
}

bool samePreset (const Preset& a, const Preset& b)
{
    if (a.name != b.name || a.fadeMs != b.fadeMs || a.fadeBeats != b.fadeBeats || a.values != b.values) return false;
    for (size_t c = 0; c < a.fx.size(); ++c)
    {
        auto& x = a.fx[c];
        auto& y = b.fx[c];
        if (x.shape != y.shape) return false;
        if (x.shape != FxShape::None && (x.high != y.high || std::abs (x.rate - y.rate) > 1.0e-4f || std::abs (x.phase - y.phase) > 1.0e-4f))
            return false;
    }
    return true;
}

bool Show::addFactoryLibraryIfMissing (const Show& library)
{
    if (! lookSpecs.empty() || library.lookSpecs.empty()) return false;
    for (int i = 0; i < kNumPresets && i < (int) presets.size(); ++i)
        if (! presets[(size_t) i].isEmpty()) return false;
    const bool padsEmpty = std::all_of (flashes.begin(), flashes.end(), [] (const Flash& f) { return f.isEmpty(); });

    lookSpecs = library.lookSpecs;
    for (auto& spec : lookSpecs) spec.hasRendered = false;
    if (padsEmpty)
        for (size_t i = 0; i < flashes.size() && i < library.flashes.size(); ++i)
            if (! library.flashes[i].selectors.empty())   // factory pads follow the patch; the band's hand-made ones don't fit another rig
                flashes[i] = library.flashes[i];
    rebuildFactoryLooks();
    return true;
}

void Show::rebuildFactoryLooks()
{
    syncTravelling();     // the band's own gear, as it is on this rig, on every rig (after any change to the patch)
    rebuildFactoryLibrary();
    rebuildHandLooks();   // My looks that follow the rig (and those made on another rig)
    placeHandPads();      // pads set up by hand, on a rig where nobody set their lights
    buildPaletteLooks();  // the looks that take a song's colours, in each song's palette
}

void Show::rebuildFactoryLibrary()
{
    ++factoryVersion;
    if (lookSpecs.empty()) return;
    // a factory look edited by hand ("Edit factory") is kept as it is and no longer follows the rig
    lookSpecs.erase (std::remove_if (lookSpecs.begin(), lookSpecs.end(), [this] (const LookSpec& spec)
    {
        return ! juce::isPositiveAndBelow (spec.index, kNumPresets)
            || (spec.hasRendered && ! samePreset (presets[(size_t) spec.index], spec.rendered));
    }), lookSpecs.end());
    for (auto& spec : lookSpecs)
    {
        spec.rendered = renderSpec (spec);
        spec.hasRendered = true;
        presets[(size_t) spec.index] = spec.rendered;
    }
    for (auto& fl : flashes)
        if (! fl.selectors.empty())
        {
            std::vector<int> fx;
            for (auto& sv : fl.selectors)
                for (int i : fixturesFor (sv.role, sv.side))
                    if (std::find (fx.begin(), fx.end(), i) == fx.end()) fx.push_back (i);
            std::sort (fx.begin(), fx.end());
            // a pad for moving heads on a rig without any: the lights that stand in for them, named for them (and back
            // to the heads, and its own name, when the rig has heads again)
            const auto base = fl.factoryName.isNotEmpty() ? fl.factoryName : fl.name;
            if (fx.empty())
            {
                // the first stand-in that doesn't make it a copy of a pad there is (the same look, the same way, on
                // the same lights), else the first one there is
                std::vector<int> first;
                FixtureRole firstRole = FixtureRole::Auto, chosen = FixtureRole::Auto;
                for (auto standIn : headStandIns())
                {
                    std::vector<int> moved;
                    for (auto& sv : fl.selectors)
                        for (int i : fixturesFor (fixturesFor (sv.role, sv.side).empty() ? standIn : sv.role, sv.side))
                            if (std::find (moved.begin(), moved.end(), i) == moved.end()) moved.push_back (i);
                    std::sort (moved.begin(), moved.end());
                    if (moved.empty()) continue;
                    if (first.empty()) { first = moved; firstRole = standIn; }
                    const bool copy = std::any_of (flashes.begin(), flashes.end(), [&] (const Flash& o)
                    {
                        return &o != &fl && o.preset == fl.preset && o.fixtures == moved && o.bump == fl.bump && o.latch == fl.latch
                            && std::abs (o.releaseBeats - fl.releaseBeats) < 1.0e-3f && std::abs (o.attackBeats - fl.attackBeats) < 1.0e-3f
                            && o.part == fl.part;
                    });
                    if (copy) continue;
                    fx = moved;
                    chosen = standIn;
                    break;
                }
                if (fx.empty() && ! first.empty()) { fx = first; chosen = firstRole; }
                if (! fx.empty())
                {
                    // named for the lights it lands on (a rig without bars lights its pars instead, and so on)
                    juce::ignoreUnused (chosen);
                    const auto landsOn = effectiveRole (fixtures[(size_t) fx.front()], typeOf (fixtures[(size_t) fx.front()]));
                    const auto renamed = nameForStandIn (base, landsOn);
                    auto name = renamed.isNotEmpty() ? renamed : base;
                    const auto taken = [&] (const juce::String& n)
                    {
                        return std::any_of (flashes.begin(), flashes.end(), [&] (const Flash& o) { return &o != &fl && ! o.isEmpty() && o.name == n; });
                    };
                    for (int n = 2; taken (name); ++n) name = (renamed.isNotEmpty() ? renamed : base) + " " + juce::String (n);
                    fl.factoryName = base;
                    fl.name = name;
                }
            }
            else if (fl.factoryName.isNotEmpty())
            {
                fl.name = fl.factoryName;
                fl.factoryName = {};
            }
            fl.fixtures = fx;
        }
    fitFactoryLooksToRig (*this);
}

/** How many of a look's channel values a file keeps: two universes always (as Hedron saved them before it had more,
    so a set on two universes is saved byte for byte as before), more up to the last channel that is set. Reading takes
    what's there and leaves the rest at 0, so older Hedrons read the first two universes. */
static size_t savedValueBytes (const Preset& p)
{
    size_t n = p.values.size();
    while (n > (size_t) (2 * kUniverse) && p.values[n - 1] == 0) --n;
    return n;
}

/** A look's values and effects into an object ("values", "fx"), as the presets are saved, and back. */
static void presetToObject (const Preset& p, juce::DynamicObject& o)
{
    o.setProperty ("values", juce::Base64::toBase64 (p.values.data(), savedValueBytes (p)));
    juce::Array<juce::var> fxArr;
    for (int c = 0; c < kChannels; ++c)
    {
        auto& fx = p.fx[(size_t) c];
        if (fx.shape == FxShape::None) continue;
        auto fo = std::make_unique<juce::DynamicObject>();
        fo->setProperty ("ch", c);
        fo->setProperty ("shape", (int) fx.shape);
        fo->setProperty ("high", (int) fx.high);
        fo->setProperty ("rate", fx.rate);
        fo->setProperty ("phase", fx.phase);
        fxArr.add (fo.release());
    }
    o.setProperty ("fx", fxArr);
}

static void presetDataFromVar (const juce::var& p, Preset& pr)
{
    const auto text = p.getProperty ("values", {}).toString();
    juce::MemoryBlock mb;
    juce::MemoryOutputStream mos (mb, false);
    bool ok = juce::Base64::convertFromBase64 (mos, text);
    mos.flush();
    if (! ok || mb.getSize() == 0)
    {
        mb.reset();
        ok = mb.fromBase64Encoding (text);
    }
    if (ok)
        std::memcpy (pr.values.data(), mb.getData(), juce::jmin (mb.getSize(), pr.values.size()));
    if (auto* fxArr = p.getProperty ("fx", {}).getArray())
        for (auto& f : *fxArr)
        {
            int c = (int) f.getProperty ("ch", -1);
            if (! juce::isPositiveAndBelow (c, kChannels)) continue;
            auto& fx = pr.fx[(size_t) c];
            fx.shape = (FxShape) juce::jlimit (0, (int) FxShape::NumShapes - 1, (int) f.getProperty ("shape", 0));
            fx.high  = (uint8_t) juce::jlimit (0, 255, (int) f.getProperty ("high", 255));
            fx.rate  = juce::jlimit (1.0f / 64.0f, 64.0f, (float) (double) f.getProperty ("rate", 1.0));
            fx.phase = juce::jlimit (0.0f, 1.0f, (float) (double) f.getProperty ("phase", 0.0));
        }
}

static juce::var typesToVar (const std::vector<FixtureType>& types)
{
    juce::Array<juce::var> typeArr;
    for (auto& t : types)
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("name", t.name);
        o->setProperty ("shape", shapeName (t.shape));
        juce::Array<juce::var> ch;
        for (auto k : t.channels) ch.add (kindName (k));
        o->setProperty ("channels", ch);
        if (! t.wheel.empty())
        {
            auto w = std::make_unique<juce::DynamicObject>();
            for (auto& [colour, v] : t.wheel) w->setProperty (juce::Identifier (colour), v);
            o->setProperty ("wheel", w.release());
        }
        typeArr.add (o.release());
    }
    return typeArr;
}

static juce::var fixturesToVar (const std::vector<Fixture>& fixtures)
{
    juce::Array<juce::var> fixArr;
    for (auto& f : fixtures)
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("name", f.name);
        o->setProperty ("type", f.typeIndex);
        o->setProperty ("address", f.address);
        if (f.universe != 1) o->setProperty ("universe", f.universe);
        o->setProperty ("x", f.x);
        o->setProperty ("y", f.y);
        o->setProperty ("aim", f.aim);
        o->setProperty ("size", f.size);
        o->setProperty ("rotation", f.rotation);
        o->setProperty ("beamWidth", f.beamWidth);
        o->setProperty ("faceAudience", f.faceAudience);
        if (f.faceBand) o->setProperty ("faceBand", true);
        o->setProperty ("onStand", f.onStand);
        if (f.houseLight) o->setProperty ("houseLight", true);
        if (f.travels) o->setProperty ("travels", true);
        o->setProperty ("behindDrums", f.behindDrums);
        if (f.role != FixtureRole::Auto) o->setProperty ("role", roleName (f.role));
        if (f.curve != DimmerCurve::Linear) o->setProperty ("curve", curveName (f.curve));
        if (f.depth >= 0.0f) o->setProperty ("depth", f.depth);
        if (f.aimedAt) o->setProperty ("aimedAt", juce::Array<juce::var> { f.aimX, f.aimHeight, f.aimDepth });
        if (! f.cal.isDefault())
        {
            auto c = std::make_unique<juce::DynamicObject>();
            auto& k = f.cal;
            c->setProperty ("gainR", k.gainR); c->setProperty ("gainG", k.gainG); c->setProperty ("gainB", k.gainB);
            c->setProperty ("gainW", k.gainW); c->setProperty ("gainA", k.gainA); c->setProperty ("gainUV", k.gainUV);
            c->setProperty ("dimmerMax", k.dimmerMax);
            c->setProperty ("panRange", k.panRange); c->setProperty ("tiltRange", k.tiltRange);
            c->setProperty ("panCentre", k.panCentre); c->setProperty ("tiltCentre", k.tiltCentre);
            c->setProperty ("panInvert", k.panInvert); c->setProperty ("tiltInvert", k.tiltInvert);
            c->setProperty ("panMin", k.panMin); c->setProperty ("panMax", k.panMax);
            c->setProperty ("tiltMin", k.tiltMin); c->setProperty ("tiltMax", k.tiltMax);
            c->setProperty ("panOffset", k.panOffset); c->setProperty ("tiltOffset", k.tiltOffset);
            if (k.aligned) c->setProperty ("aligned", true);
            if (k.rangeOn)
            {
                c->setProperty ("range", juce::Array<juce::var> { k.tiltFrom, k.tiltTo, k.panFrom, k.panTo });
                c->setProperty ("lookSpan", juce::Array<juce::var> { k.lookTiltLo, k.lookTiltHi, k.lookPanLo, k.lookPanHi });
            }
            o->setProperty ("calibration", c.release());
        }
        if (! f.aims.empty())
        {
            auto a = std::make_unique<juce::DynamicObject>();
            for (const auto& [name, aim] : f.aims)
                a->setProperty (juce::Identifier (name), juce::Array<juce::var> { aim.pan, aim.tilt });
            o->setProperty ("aims", a.release());
        }
        fixArr.add (o.release());
    }
    return fixArr;
}

juce::var Show::toVar() const
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("format", "stagelights-show");
    root->setProperty ("version", 1);

    root->setProperty ("types", typesToVar (types));
    root->setProperty ("fixtures", fixturesToVar (fixtures));

    juce::Array<juce::var> presetArr;
    for (int i = 0; i < (int) presets.size(); ++i)
    {
        auto& p = presets[(size_t) i];
        if (p.isEmpty() && handLook (i) == nullptr) continue;   // (one of My looks left dark here is still a look)

        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("index", i);
        o->setProperty ("name", p.name);
        o->setProperty ("fadeMs", p.fadeMs);
        o->setProperty ("fadeBeats", p.fadeBeats);
        if (p.autoMade) o->setProperty ("auto", true);
        o->setProperty ("values", juce::Base64::toBase64 (p.values.data(), savedValueBytes (p)));   // standard base64

        juce::Array<juce::var> fxArr;
        for (int c = 0; c < kChannels; ++c)
        {
            auto& fx = p.fx[(size_t) c];
            if (fx.shape == FxShape::None) continue;
            auto fo = std::make_unique<juce::DynamicObject>();
            fo->setProperty ("ch", c);
            fo->setProperty ("shape", (int) fx.shape);
            fo->setProperty ("high", (int) fx.high);
            fo->setProperty ("rate", fx.rate);
            fo->setProperty ("phase", fx.phase);
            fxArr.add (fo.release());
        }
        o->setProperty ("fx", fxArr);
        for (auto& spec : lookSpecs)
            if (spec.index == i)
            {
                o->setProperty ("spec", specToVar (spec));
                // fitted to the rig under another name: the recipe's own name, so it can come back
                if (spec.name != presets[(size_t) i].name) o->setProperty ("specName", spec.name);
            }
        if (const auto* h = handLook (i))
        {
            // one of My looks read as intent: how it follows the rig (older Hedrons read the values above, as shown)
            auto ho = std::make_unique<juce::DynamicObject>();
            ho->setProperty ("ops", specToVar (h->spec));
            ho->setProperty ("follows", h->follows);
            if (h->keep) ho->setProperty ("keep", true);
            if (h->reason.isNotEmpty()) ho->setProperty ("reason", h->reason);
            ho->setProperty ("rig", h->rig);
            ho->setProperty ("rigKey", h->rigKey);
            if (! samePreset (h->made, p))
            {
                // shown here as built for another rig: the look as it was made, too
                auto mo = std::make_unique<juce::DynamicObject>();
                presetToObject (h->made, *mo);
                ho->setProperty ("made", mo.release());
            }
            o->setProperty ("hand", ho.release());
        }
        presetArr.add (o.release());
    }
    root->setProperty ("presets", presetArr);

    juce::Array<juce::var> songArr;
    for (auto& song : songs)
    {
        auto so = std::make_unique<juce::DynamicObject>();
        so->setProperty ("name", song.name);
        juce::Array<juce::var> partArr;
        for (auto& part : song.parts)
        {
            auto po = std::make_unique<juce::DynamicObject>();
            po->setProperty ("label", part.label);
            po->setProperty ("preset", part.preset);
            if (part.seconds >= 0.0) po->setProperty ("seconds", part.seconds);
            if (part.keep) po->setProperty ("keep", true);
            if (part.ownColours) po->setProperty ("ownColours", true);
            // musical fades: only what's set (a part without them is saved as before)
            if (part.ownFade)
            {
                po->setProperty ("fadeBeats", part.fadeBeats);
                po->setProperty ("fadeMs", part.fadeMs);
            }
            if (part.fadeByHand) po->setProperty ("fadeByHand", true);
            if (part.fadeOutBeats > 0.0f) po->setProperty ("fadeOutBeats", part.fadeOutBeats);
            if (part.ramps())
            {
                po->setProperty ("rampFrom", part.rampFrom);
                po->setProperty ("rampTo", part.rampTo);
            }
            partArr.add (po.release());
        }
        so->setProperty ("parts", partArr);
        if (song.region >= 0) so->setProperty ("region", song.region);
        if (song.region >= 0 && song.regionName.isNotEmpty()) so->setProperty ("regionName", song.regionName);
        if (song.palette.isSet())
        {
            auto po = std::make_unique<juce::DynamicObject>();
            po->setProperty ("name", song.palette.name);
            po->setProperty ("main", song.palette.main);
            po->setProperty ("accent", song.palette.accent);
            po->setProperty ("neutral", song.palette.neutral);
            so->setProperty ("palette", po.release());
        }
        songArr.add (so.release());
    }
    root->setProperty ("songs", songArr);

    juce::Array<juce::var> flashArr;
    for (int i = 0; i < (int) flashes.size(); ++i)
    {
        auto& fl = flashes[(size_t) i];
        if (fl.isEmpty() && fl.name.isEmpty()) continue;
        auto fo = std::make_unique<juce::DynamicObject>();
        fo->setProperty ("index", i);
        fo->setProperty ("name", fl.name);
        fo->setProperty ("preset", fl.preset);
        fo->setProperty ("latch", fl.latch);
        if (fl.bump) fo->setProperty ("bump", true);
        if (fl.factoryName.isNotEmpty()) fo->setProperty ("factoryName", fl.factoryName);
        if (fl.part != FlashPart::All) fo->setProperty ("only", flashPartName (fl.part));
        if (! fl.rigFixtures.empty())
        {
            auto ro = std::make_unique<juce::DynamicObject>();
            for (const auto& [rig, list] : fl.rigFixtures)
            {
                juce::Array<juce::var> a;
                for (int f : list) a.add (f);
                ro->setProperty (juce::Identifier (rig.isEmpty() ? juce::String ("-") : rig), a);
            }
            fo->setProperty ("rigFixtures", ro.release());
        }
        if (rigs.size() > 1 && fl.selectors.empty() && ! fl.isEmpty())
        {
            // where its lights were set by hand, and what they were (only a set with several rigs needs it)
            juce::Array<juce::var> homeArr, handArr;
            for (const auto& pl : fl.home)
            {
                auto ho = std::make_unique<juce::DynamicObject>();
                ho->setProperty ("name", pl.name);
                ho->setProperty ("role", roleName (pl.role));
                ho->setProperty ("side", juce::String::charToString (pl.side));
                homeArr.add (ho.release());
            }
            for (const auto& r : fl.handRigs) handArr.add (r);
            fo->setProperty ("home", homeArr);
            if (fl.homeAll) fo->setProperty ("homeAll", true);
            fo->setProperty ("handRigs", handArr);
        }
        if (fl.releaseBeats > 0.0f) fo->setProperty ("releaseBeats", fl.releaseBeats);
        if (fl.attackBeats > 0.0f) fo->setProperty ("attackBeats", fl.attackBeats);
        if (fl.toDownbeat) fo->setProperty ("toDownbeat", true);
        if (fl.paletteSlot.isNotEmpty()) fo->setProperty ("palette", fl.paletteSlot);
        if (fl.group.isNotEmpty()) fo->setProperty ("group", fl.group);
        juce::Array<juce::var> fixArr;
        for (int f : fl.fixtures) fixArr.add (f);
        fo->setProperty ("fixtures", fixArr);
        if (! fl.selectors.empty())
        {
            juce::Array<juce::var> sels;
            for (auto& sv : fl.selectors)
            {
                auto so = std::make_unique<juce::DynamicObject>();
                so->setProperty ("role", roleName (sv.role));
                so->setProperty ("side", juce::String::charToString ((juce::juce_wchar) sv.side));
                sels.add (so.release());
            }
            fo->setProperty ("selectors", sels);
        }
        flashArr.add (fo.release());
    }
    root->setProperty ("flashes", flashArr);

    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("background", colourToVar (visual.background));
        o->setProperty ("floor", colourToVar (visual.floor));
        o->setProperty ("truss", colourToVar (visual.truss));
        o->setProperty ("glow", visual.glow);
        o->setProperty ("beamLength", visual.beamLength);
        o->setProperty ("beamWidth", visual.beamWidth);
        o->setProperty ("fixtureSize", visual.fixtureSize);
        o->setProperty ("hazeBoost", visual.hazeBoost);
        o->setProperty ("showLabels", visual.showLabels);
        o->setProperty ("showAddress", visual.showAddress);
        o->setProperty ("showBeams", visual.showBeams);
        o->setProperty ("showTruss", visual.showTruss);
        o->setProperty ("showDrums", visual.showDrums);
        o->setProperty ("crtOverlay", visual.crtOverlay);
        o->setProperty ("drumX", visual.drumX);
        o->setProperty ("drumSize", visual.drumSize);
        if (visual.kickLogo.isNotEmpty()) o->setProperty ("kickLogo", visual.kickLogo);
        if (visual.drumLeftHanded) o->setProperty ("drumLeftHanded", true);
        if (visual.stageWidth != 8.0f) o->setProperty ("stageWidth", visual.stageWidth);
        if (! visual.showBand) o->setProperty ("showBand", false);
        if (! visual.showBanner) o->setProperty ("showBanner", false);
        if (visual.bannerX != 0.5f) o->setProperty ("bannerX", visual.bannerX);
        if (visual.bannerHeight != 1.95f) o->setProperty ("bannerHeight", visual.bannerHeight);
        if (visual.bannerSize != 1.0f) o->setProperty ("bannerSize", visual.bannerSize);
        root->setProperty ("visual", o.release());
    }
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("channel", midiIn.channel);
        o->setProperty ("firstNote", midiIn.firstNote);
        o->setProperty ("masterCC", midiIn.masterCC);
        o->setProperty ("blackoutCC", midiIn.blackoutCC);
        o->setProperty ("programChange", midiIn.programChange);
        o->setProperty ("freeBpm", midiIn.freeBpm);
        o->setProperty ("followHost", midiIn.followHost);
        o->setProperty ("tapCC", midiIn.tapCC);
        o->setProperty ("flashFirstNote", midiIn.flashFirstNote);
        o->setProperty ("notesSelectParts", midiIn.notesSelectParts);
        o->setProperty ("nextCC", midiIn.nextCC);
        o->setProperty ("prevCC", midiIn.prevCC);
        o->setProperty ("songCC", midiIn.songCC);
        o->setProperty ("stagePlayCC", midiIn.stagePlayCC);
        o->setProperty ("stageNextSongCC", midiIn.stageNextSongCC);
        o->setProperty ("stagePrevSongCC", midiIn.stagePrevSongCC);
        o->setProperty ("stagePanicCC", midiIn.stagePanicCC);
        o->setProperty ("oscPort", midiIn.oscPort);
        o->setProperty ("stageRecord", midiIn.stageRecord);
        root->setProperty ("midiIn", o.release());
    }
    {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("mode", (int) output.mode);
        o->setProperty ("device", output.deviceName);
        o->setProperty ("encode", (int) output.encode);
        o->setProperty ("baseChannel", output.baseChannel);
        if (output.universe2Channel > 0) o->setProperty ("universe2Channel", output.universe2Channel);
        o->setProperty ("noteOffset", output.noteOffset);
        o->setProperty ("rateHz", output.rateHz);
        if (output.artNetUniverse != 0) o->setProperty ("artNetUniverse", output.artNetUniverse);
        if (output.sacnUniverse != 1) o->setProperty ("sacnUniverse", output.sacnUniverse);
        if (output.sacnPriority != 100) o->setProperty ("sacnPriority", output.sacnPriority);
        if (output.lightDelayMs != 0.0f) o->setProperty ("lightDelayMs", output.lightDelayMs);
        if (output.stageDelayMs != 0.0f) o->setProperty ("stageDelayMs", output.stageDelayMs);
        if (! output.boxMap.empty())
        {
            // [dmx channel (1-based), MIDI status, number] for every mapped channel
            juce::Array<juce::var> rows;
            for (int c = 0; c < (int) output.boxMap.size(); ++c)
                if (auto m = output.boxMap[(size_t) c])
                    rows.add (juce::Array<juce::var> { c + 1, (int) (m >> 8), (int) (m & 0xff) });
            o->setProperty ("boxMap", rows);
            o->setProperty ("boxSetupName", output.boxSetupName);
        }
        root->setProperty ("output", o.release());
    }

    // the set's rigs: the one in use is the types and fixtures above (what older Hedrons and the plugin read); one rig
    // with the first name: nothing more
    if (rigs.size() > 1 || rigName() != firstRigName())
    {
        juce::Array<juce::var> arr;
        for (int i = 0; i < (int) rigs.size(); ++i)
        {
            auto ro = std::make_unique<juce::DynamicObject>();
            ro->setProperty ("name", rigs[(size_t) i].name);
            if (i == activeRig) ro->setProperty ("inUse", true);
            else
            {
                // (with the band's own gear as it is on the rig in use, should a change there not have reached it yet)
                const auto r = withOurGear (rigs[(size_t) i]);
                ro->setProperty ("types", typesToVar (r.types));
                ro->setProperty ("fixtures", fixturesToVar (r.fixtures));
            }
            arr.add (ro.release());
        }
        root->setProperty ("rigs", arr);
    }

    if (! isNeutral (trims)) root->setProperty ("trims", trimsToVar (trims));
    if (headPositions != defaultHeadPositions())
    {
        juce::Array<juce::var> names;
        for (const auto& n : headPositions) names.add (n);
        root->setProperty ("headPositions", names);
    }
    if (! groups.empty())
    {
        // the band's groups: [{ "name": "Singer special", "lights": [{ "rig": "Our rig", "names": ["Par 1", ...] }] }]
        juce::Array<juce::var> arr;
        for (const auto& g : groups)
        {
            auto go = std::make_unique<juce::DynamicObject>();
            go->setProperty ("name", g.name);
            juce::Array<juce::var> per;
            for (const auto& [rig, names] : g.lights)
            {
                auto ro = std::make_unique<juce::DynamicObject>();
                ro->setProperty ("rig", rig);
                juce::Array<juce::var> list;
                for (const auto& n : names) list.add (n);
                ro->setProperty ("names", list);
                per.add (ro.release());
            }
            go->setProperty ("lights", per);
            arr.add (go.release());
        }
        root->setProperty ("groups", arr);
    }
    {
        if (strobeLimit) root->setProperty ("strobeLimit", true);       // (only when on: off is the default)
        if (! lightAdvice) root->setProperty ("lightAdvice", false);
        if (rehearsalLook >= 0) root->setProperty ("rehearsalLook", rehearsalLook);   // (only when set: older Hedrons ignore it)
    }

    return juce::var (root.release());
}

static std::vector<FixtureType> typesFromVar (const juce::var& v)
{
    std::vector<FixtureType> types;
    if (auto* arr = v.getArray())
        for (auto& t : *arr)
        {
            FixtureType ft;
            ft.name = getOr<juce::String> (t, "name", "Fixture");
            ft.shape = shapeFromName (getOr<juce::String> (t, "shape", "Par"));
            if (auto* ch = t.getProperty ("channels", {}).getArray())
                for (auto& c : *ch)
                    ft.channels.push_back (kindFromName (c.toString()));
            if (ft.channels.empty()) ft.channels.push_back (ChannelKind::Dimmer);
            if (auto* w = t.getProperty ("wheel", {}).getDynamicObject())
                for (auto& p : w->getProperties())
                    ft.wheel[p.name.toString()] = juce::jlimit (0, 255, (int) p.value);
            types.push_back (std::move (ft));
        }

    // keep every built-in type available, even in shows saved before it existed
    for (auto& b : Show::builtinTypes())
        if (std::none_of (types.begin(), types.end(), [&b] (const FixtureType& t) { return t.name == b.name; }))
            types.push_back (b);
    return types;
}

static std::vector<Fixture> fixturesFromVar (const juce::var& v, int numTypes)
{
    std::vector<Fixture> fixtures;
    if (auto* arr = v.getArray())
        for (auto& f : *arr)
        {
            Fixture fx;
            fx.name = getOr<juce::String> (f, "name", "Fixture");
            fx.typeIndex = juce::jlimit (0, numTypes - 1, getOr (f, "type", 0));
            fx.universe = juce::jlimit (1, kUniverses, getOr (f, "universe", 1));
            fx.address = juce::jlimit (1, kUniverse, getOr (f, "address", 1));
            fx.x = juce::jlimit (0.0f, 1.0f, getOr (f, "x", 0.5f));
            fx.y = juce::jlimit (0.0f, 1.0f, getOr (f, "y", 0.15f));
            fx.aim = getOr (f, "aim", 0.0f);
            fx.size = juce::jlimit (0.2f, 4.0f, getOr (f, "size", 1.0f));
            fx.rotation = juce::jlimit (-180.0f, 180.0f, getOr (f, "rotation", 0.0f));
            fx.beamWidth = juce::jlimit (0.1f, 4.0f, getOr (f, "beamWidth", 1.0f));
            fx.faceAudience = getOr (f, "faceAudience", false);
            fx.faceBand = ! fx.faceAudience && (bool) f.getProperty ("faceBand", false);
            fx.onStand = getOr (f, "onStand", false);
            fx.houseLight = (bool) f.getProperty ("houseLight", false);
            fx.travels = (bool) f.getProperty ("travels", false);
            fx.behindDrums = getOr (f, "behindDrums", false);
            fx.role = roleFromName (getOr<juce::String> (f, "role", "auto"));
            fx.curve = curveFromName (getOr<juce::String> (f, "curve", "linear"));   // missing: linear, as before curves
            fx.depth = juce::jlimit (-1.0f, 1.6f, getOr (f, "depth", -1.0f));
            if (const auto* spot = f.getProperty ("aimedAt", {}).getArray(); spot != nullptr && spot->size() == 3)
            {
                fx.aimedAt = true;
                fx.aimX      = juce::jlimit (-6.0f, 7.0f, (float) (*spot)[0]);
                fx.aimHeight = juce::jlimit (-12.0f, 16.0f, (float) (*spot)[1]);
                fx.aimDepth  = juce::jlimit (-4.0f, 7.0f, (float) (*spot)[2]);
            }
            auto cv = f.getProperty ("calibration", {});
            if (cv.isObject())
            {
                auto& k = fx.cal;
                auto g = [&cv] (const char* key, float d) { return juce::jlimit (0.0f, 1.0f, getOr (cv, key, d)); };
                k.gainR = g ("gainR", 1.0f); k.gainG = g ("gainG", 1.0f); k.gainB = g ("gainB", 1.0f);
                k.gainW = g ("gainW", 1.0f); k.gainA = g ("gainA", 1.0f); k.gainUV = g ("gainUV", 1.0f);
                k.dimmerMax = g ("dimmerMax", 1.0f);
                k.panRange = juce::jlimit (30.0f, 720.0f, getOr (cv, "panRange", k.panRange));
                k.tiltRange = juce::jlimit (30.0f, 360.0f, getOr (cv, "tiltRange", k.tiltRange));
                k.panCentre = juce::jlimit (0, 255, getOr (cv, "panCentre", k.panCentre));
                k.tiltCentre = juce::jlimit (0, 255, getOr (cv, "tiltCentre", k.tiltCentre));
                k.panInvert = getOr (cv, "panInvert", false);
                k.tiltInvert = getOr (cv, "tiltInvert", false);
                k.panMin = juce::jlimit (0, 255, getOr (cv, "panMin", 0));
                k.panMax = juce::jlimit (k.panMin, 255, getOr (cv, "panMax", 255));
                k.tiltMin = juce::jlimit (0, 255, getOr (cv, "tiltMin", 0));
                k.tiltMax = juce::jlimit (k.tiltMin, 255, getOr (cv, "tiltMax", 255));
                k.panOffset = juce::jlimit (-255, 255, getOr (cv, "panOffset", 0));
                k.tiltOffset = juce::jlimit (-255, 255, getOr (cv, "tiltOffset", 0));
                k.aligned = getOr (cv, "aligned", false);
                const auto* range = cv.getProperty ("range", {}).getArray();
                const auto* span = cv.getProperty ("lookSpan", {}).getArray();
                if (range != nullptr && span != nullptr && range->size() == 4 && span->size() == 4)
                {
                    k.rangeOn = true;
                    k.tiltFrom = juce::jlimit (-180.0f, 180.0f, (float) (*range)[0]);
                    k.tiltTo   = juce::jlimit (-180.0f, 180.0f, (float) (*range)[1]);
                    k.panFrom  = juce::jlimit (-360.0f, 360.0f, (float) (*range)[2]);
                    k.panTo    = juce::jlimit (-360.0f, 360.0f, (float) (*range)[3]);
                    k.lookTiltLo = juce::jlimit (0, 255, (int) (*span)[0]);
                    k.lookTiltHi = juce::jlimit (k.lookTiltLo, 255, (int) (*span)[1]);
                    k.lookPanLo  = juce::jlimit (0, 255, (int) (*span)[2]);
                    k.lookPanHi  = juce::jlimit (k.lookPanLo, 255, (int) (*span)[3]);
                }
            }
            if (auto* aims = f.getProperty ("aims", {}).getDynamicObject())
                for (const auto& a : aims->getProperties())
                    if (auto* pt = a.value.getArray(); pt != nullptr && pt->size() >= 2 && a.name.toString().trim().isNotEmpty())
                        fx.aims[a.name.toString()] = { juce::jlimit (0, 255, (int) (*pt)[0]), juce::jlimit (0, 255, (int) (*pt)[1]) };
            fixtures.push_back (fx);
        }
    return fixtures;
}

bool Show::fromVar (const juce::var& root, Show& out, juce::String& error)
{
    if (root.getProperty ("format", {}).toString() != "stagelights-show")
    {
        error = "This isn't a Hedron show file.";
        return false;
    }

    Show s;
    s.types.clear();
    s.fixtures.clear();

    s.types = typesFromVar (root.getProperty ("types", {}));
    s.fixtures = fixturesFromVar (root.getProperty ("fixtures", {}), (int) s.types.size());
    s.trims = trimsFromVar (root.getProperty ("trims", {}));
    s.strobeLimit = (bool) root.getProperty ("strobeLimit", false);   // (every set without it: off)
    s.lightAdvice = (bool) root.getProperty ("lightAdvice", true);
    s.rehearsalLook = juce::jlimit (-1, kAllPresets - 1, (int) root.getProperty ("rehearsalLook", -1));
    if (auto* arr = root.getProperty ("groups", {}).getArray())
        for (const auto& gv : *arr)
        {
            LightGroup g;
            g.name = gv.getProperty ("name", {}).toString().trim();
            if (g.name.isEmpty() || isAutoGroupName (g.name) || s.groupIndex (g.name) >= 0) continue;
            if (auto* per = gv.getProperty ("lights", {}).getArray())
                for (const auto& rv : *per)
                {
                    const auto rig = rv.getProperty ("rig", {}).toString();
                    if (rig.isEmpty()) continue;
                    juce::StringArray names;
                    if (auto* list = rv.getProperty ("names", {}).getArray())
                        for (const auto& n : *list) if (n.toString().isNotEmpty()) names.addIfNotAlreadyThere (n.toString());
                    g.lights[rig] = names;
                }
            s.groups.push_back (std::move (g));
        }
    if (auto* names = root.getProperty ("headPositions", {}).getArray())
    {
        s.headPositions.clear();
        for (const auto& n : *names)
            if (const auto name = n.toString().trim(); name.isNotEmpty() && s.headPositions.size() < kMaxHeadPositions)
                s.headPositions.addIfNotAlreadyThere (name);
    }

    if (auto* arr = root.getProperty ("presets", {}).getArray())
        for (auto& p : *arr)
        {
            int idx = getOr (p, "index", -1);
            if (! juce::isPositiveAndBelow (idx, kAllPresets)) continue;

            auto& pr = s.presets[(size_t) idx];
            pr.name = getOr<juce::String> (p, "name", {});
            pr.fadeMs = juce::jlimit (0.0f, 60000.0f, getOr (p, "fadeMs", 0.0f));
            pr.fadeBeats = juce::jlimit (0.0f, 64.0f, getOr (p, "fadeBeats", 0.0f));
            pr.autoMade = (bool) p.getProperty ("auto", false);

            // standard base64; shows saved by early versions used JUCE's own "size.data" encoding
            const auto text = p.getProperty ("values", {}).toString();
            juce::MemoryBlock mb;
            juce::MemoryOutputStream mos (mb, false);
            bool ok = juce::Base64::convertFromBase64 (mos, text);
            mos.flush();
            if (! ok || mb.getSize() == 0)
            {
                mb.reset();
                ok = mb.fromBase64Encoding (text);
            }
            if (ok)
                std::memcpy (pr.values.data(), mb.getData(), juce::jmin (mb.getSize(), pr.values.size()));

            if (auto* fxArr = p.getProperty ("fx", {}).getArray())
                for (auto& f : *fxArr)
                {
                    int c = getOr (f, "ch", -1);
                    if (! juce::isPositiveAndBelow (c, kChannels)) continue;
                    auto& fx = pr.fx[(size_t) c];
                    fx.shape = (FxShape) juce::jlimit (0, (int) FxShape::NumShapes - 1, getOr (f, "shape", 0));
                    fx.high  = (uint8_t) juce::jlimit (0, 255, getOr (f, "high", 255));
                    fx.rate  = juce::jlimit (1.0f / 64.0f, 64.0f, getOr (f, "rate", 1.0f));
                    fx.phase = juce::jlimit (0.0f, 1.0f, getOr (f, "phase", 0.0f));
                }

            if (auto* ops = p.getProperty ("spec", {}).getArray(); ops != nullptr && idx < kNumPresets)
            {
                s.lookSpecs.push_back (specFromVar (idx, pr, *ops));
                if (const auto own = p.getProperty ("specName", {}).toString(); own.isNotEmpty()) s.lookSpecs.back().name = own;
            }
            if (const auto hv = p.getProperty ("hand", {}); hv.isObject() && isUserPreset (idx))
            {
                HandLook h;
                h.made = pr;
                if (const auto mv = hv.getProperty ("made", {}); mv.isObject())
                {
                    h.made.values.fill (0);
                    h.made.fx.fill (ChannelFx {});
                    presetDataFromVar (mv, h.made);
                }
                juce::Array<juce::var> none;
                const auto* ops = hv.getProperty ("ops", {}).getArray();
                h.spec = specFromVar (idx, h.made, ops != nullptr ? *ops : none);
                h.follows = (bool) hv.getProperty ("follows", false);
                h.keep = (bool) hv.getProperty ("keep", false);
                h.reason = hv.getProperty ("reason", {}).toString();
                h.rig = hv.getProperty ("rig", {}).toString();
                h.rigKey = hv.getProperty ("rigKey", {}).toString();
                h.shown = pr;
                h.hasShown = true;
                s.handLooks.push_back (std::move (h));
            }
        }

    auto v = root.getProperty ("visual", {});
    if (v.isObject())
    {
        auto& vs = s.visual;
        vs.background  = colourFromVar (v.getProperty ("background", {}), vs.background);
        vs.floor       = colourFromVar (v.getProperty ("floor", {}), vs.floor);
        vs.truss       = colourFromVar (v.getProperty ("truss", {}), vs.truss);
        vs.glow        = getOr (v, "glow", vs.glow);
        vs.beamLength  = getOr (v, "beamLength", vs.beamLength);
        vs.beamWidth   = getOr (v, "beamWidth", vs.beamWidth);
        vs.fixtureSize = getOr (v, "fixtureSize", vs.fixtureSize);
        vs.hazeBoost   = getOr (v, "hazeBoost", vs.hazeBoost);
        vs.showLabels  = getOr (v, "showLabels", vs.showLabels);
        vs.showAddress = getOr (v, "showAddress", vs.showAddress);
        vs.showBeams   = getOr (v, "showBeams", vs.showBeams);
        vs.showTruss   = getOr (v, "showTruss", vs.showTruss);
        vs.showDrums   = getOr (v, "showDrums", vs.showDrums);
        vs.crtOverlay  = getOr (v, "crtOverlay", vs.crtOverlay);
        vs.drumX       = juce::jlimit (0.0f, 1.0f, getOr (v, "drumX", vs.drumX));
        vs.drumSize    = juce::jlimit (0.3f, 2.5f, getOr (v, "drumSize", vs.drumSize));
        vs.kickLogo    = v.getProperty ("kickLogo", {}).toString();
        vs.drumLeftHanded = (bool) v.getProperty ("drumLeftHanded", false);
        vs.stageWidth  = juce::jlimit (3.0f, 20.0f, getOr (v, "stageWidth", vs.stageWidth));
        vs.showBand    = getOr (v, "showBand", vs.showBand);
        vs.showBanner  = getOr (v, "showBanner", vs.showBanner);
        vs.bannerX     = juce::jlimit (0.0f, 1.0f, getOr (v, "bannerX", vs.bannerX));
        vs.bannerHeight = juce::jlimit (0.0f, 5.0f, getOr (v, "bannerHeight", vs.bannerHeight));
        vs.bannerSize  = juce::jlimit (0.3f, 2.5f, getOr (v, "bannerSize", vs.bannerSize));
    }

    auto m = root.getProperty ("midiIn", {});
    if (m.isObject())
    {
        auto& mi = s.midiIn;
        mi.channel       = juce::jlimit (0, 16, getOr (m, "channel", mi.channel));
        mi.firstNote     = juce::jlimit (0, 127, getOr (m, "firstNote", mi.firstNote));
        mi.masterCC      = juce::jlimit (-1, 127, getOr (m, "masterCC", mi.masterCC));
        mi.blackoutCC    = juce::jlimit (-1, 127, getOr (m, "blackoutCC", mi.blackoutCC));
        mi.programChange = getOr (m, "programChange", mi.programChange);
        mi.freeBpm       = juce::jlimit (20.0f, 300.0f, getOr (m, "freeBpm", mi.freeBpm));
        mi.followHost    = getOr (m, "followHost", mi.followHost);
        mi.tapCC         = juce::jlimit (-1, 127, getOr (m, "tapCC", mi.tapCC));
        mi.flashFirstNote = juce::jlimit (-1, 127, getOr (m, "flashFirstNote", mi.flashFirstNote));
        mi.notesSelectParts = getOr (m, "notesSelectParts", mi.notesSelectParts);
        mi.nextCC        = juce::jlimit (-1, 127, getOr (m, "nextCC", mi.nextCC));
        mi.prevCC        = juce::jlimit (-1, 127, getOr (m, "prevCC", mi.prevCC));
        mi.songCC        = juce::jlimit (-1, 127, getOr (m, "songCC", mi.songCC));
        mi.stagePlayCC     = juce::jlimit (-1, 127, getOr (m, "stagePlayCC", mi.stagePlayCC));
        mi.stageNextSongCC = juce::jlimit (-1, 127, getOr (m, "stageNextSongCC", mi.stageNextSongCC));
        mi.stagePrevSongCC = juce::jlimit (-1, 127, getOr (m, "stagePrevSongCC", mi.stagePrevSongCC));
        mi.stagePanicCC    = juce::jlimit (-1, 127, getOr (m, "stagePanicCC", mi.stagePanicCC));
        mi.oscPort         = juce::jlimit (-1, 65535, getOr (m, "oscPort", mi.oscPort));
        mi.stageRecord     = getOr (m, "stageRecord", false);
    }

    std::vector<int> legacyPads;
    if (auto* arr = root.getProperty ("flashes", {}).getArray())
        for (auto& fv : *arr)
        {
            const int idx = getOr (fv, "index", -1);
            if (! juce::isPositiveAndBelow (idx, kNumFlashes)) continue;
            auto& fl = s.flashes[(size_t) idx];
            fl.name = getOr<juce::String> (fv, "name", {});
            fl.preset = juce::jlimit (-1, kAllPresets - 1, getOr (fv, "preset", -1));
            fl.latch = getOr (fv, "latch", false);
            fl.bump = getOr (fv, "bump", false);
            fl.factoryName = getOr<juce::String> (fv, "factoryName", {});
            fl.part = flashPartFromName (getOr<juce::String> (fv, "only", {}));
            fl.releaseBeats = juce::jlimit (0.0f, 64.0f, getOr (fv, "releaseBeats", 0.0f));
            fl.attackBeats = juce::jlimit (0.0f, 64.0f, getOr (fv, "attackBeats", 0.0f));
            fl.toDownbeat = getOr (fv, "toDownbeat", false);
            fl.paletteSlot = fv.getProperty ("palette", {}).toString();
            fl.group = fv.getProperty ("group", {}).toString();
            if (auto* fixArr = fv.getProperty ("fixtures", {}).getArray())
                for (auto& f : *fixArr)
                    if ((int) f >= 0) fl.fixtures.push_back ((int) f);
            if (auto* ro = fv.getProperty ("rigFixtures", {}).getDynamicObject())
                for (auto& rp : ro->getProperties())
                    if (auto* list = rp.value.getArray())
                    {
                        auto& to = fl.rigFixtures[rp.name.toString() == "-" ? juce::String() : rp.name.toString()];
                        for (auto& f : *list) if ((int) f >= 0) to.push_back ((int) f);
                    }
            if (auto* homeArr = fv.getProperty ("home", {}).getArray())
            {
                for (auto& hv : *homeArr)
                    fl.home.push_back ({ hv.getProperty ("name", {}).toString(), roleFromName (hv.getProperty ("role", "front").toString()),
                                         (char) hv.getProperty ("side", "C").toString()[0] });
                fl.homeAll = getOr (fv, "homeAll", false);
                if (auto* handArr = fv.getProperty ("handRigs", {}).getArray())
                    for (auto& r : *handArr) fl.handRigs.insert (r.toString());
            }
            else if (! fl.rigFixtures.empty())
                legacyPads.push_back (idx);   // lights per rig from before Hedron knew where they were set by hand (below)
            if (auto* sels = fv.getProperty ("selectors", {}).getArray())
                for (auto& sv : *sels)
                    fl.selectors.push_back ({ roleFromName (sv.getProperty ("role", "front").toString()),
                                              (char) sv.getProperty ("side", "C").toString()[0] });
        }

    if (auto* arr = root.getProperty ("songs", {}).getArray())
        for (auto& sv : *arr)
        {
            Song song;
            song.name = getOr<juce::String> (sv, "name", "Song");
            if (auto* parts = sv.getProperty ("parts", {}).getArray())
                for (auto& pv : *parts)
                {
                    SongPart part;
                    part.label = getOr<juce::String> (pv, "label", {});
                    part.preset = juce::jlimit (0, kAllPresets - 1, getOr (pv, "preset", 0));
                    part.seconds = getOr (pv, "seconds", -1.0);
                    part.keep = (bool) pv.getProperty ("keep", false);
                    part.ownColours = (bool) pv.getProperty ("ownColours", false);
                    // musical fades: missing = the look's own fade, no fade out, no ramp (as before)
                    part.ownFade = pv.hasProperty ("fadeBeats") || pv.hasProperty ("fadeMs");
                    part.fadeBeats = juce::jlimit (0.0f, 64.0f, getOr (pv, "fadeBeats", 0.0f));
                    part.fadeMs = juce::jlimit (0.0f, 60000.0f, getOr (pv, "fadeMs", 0.0f));
                    part.fadeByHand = (bool) pv.getProperty ("fadeByHand", false);
                    part.fadeOutBeats = juce::jlimit (0.0f, 64.0f, getOr (pv, "fadeOutBeats", 0.0f));
                    part.rampFrom = juce::jlimit (0.0f, 1.0f, getOr (pv, "rampFrom", 1.0f));
                    part.rampTo = juce::jlimit (0.0f, 1.0f, getOr (pv, "rampTo", 1.0f));
                    song.parts.push_back (part);
                }
            song.region = getOr (sv, "region", -1);
            song.regionName = sv.getProperty ("regionName", {}).toString();
            if (const auto pv = sv.getProperty ("palette", {}); pv.isObject())
            {
                song.palette.name = pv.getProperty ("name", {}).toString();
                song.palette.main = pv.getProperty ("main", {}).toString();
                song.palette.accent = pv.getProperty ("accent", {}).toString();
                song.palette.neutral = pv.getProperty ("neutral", {}).toString();
            }
            s.songs.push_back (std::move (song));
        }

    auto o = root.getProperty ("output", {});
    if (o.isObject())
    {
        auto& os = s.output;
        os.mode        = (OutputMode) juce::jlimit (0, (int) OutputMode::UsbPro, getOr (o, "mode", 0));
        os.artNetUniverse = juce::jlimit (0, 32766, getOr (o, "artNetUniverse", 0));
        os.sacnUniverse = juce::jlimit (1, 63998, getOr (o, "sacnUniverse", 1));
        os.sacnPriority = juce::jlimit (0, 200, getOr (o, "sacnPriority", 100));
        os.deviceName  = getOr<juce::String> (o, "device", {});
        os.encode      = (MidiEncodeMode) juce::jlimit (0, 2, getOr (o, "encode", 0));
        os.baseChannel = juce::jlimit (1, 16, getOr (o, "baseChannel", 1));
        os.universe2Channel = juce::jlimit (0, 16, getOr (o, "universe2Channel", 0));
        os.noteOffset  = juce::jlimit (0, 127, getOr (o, "noteOffset", 0));
        os.rateHz      = juce::jlimit (5.0f, 44.0f, getOr (o, "rateHz", 40.0f));
        os.lightDelayMs = juce::jlimit (-250.0f, 250.0f, getOr (o, "lightDelayMs", 0.0f));
        os.stageDelayMs = juce::jlimit (-250.0f, 250.0f, getOr (o, "stageDelayMs", 0.0f));
        os.boxSetupName = getOr<juce::String> (o, "boxSetupName", {});
        if (auto* rows = o.getProperty ("boxMap", {}).getArray())
        {
            os.boxMap.assign ((size_t) kChannels, 0);
            for (auto& r : *rows)
                if (auto* a = r.getArray(); a != nullptr && a->size() == 3)
                {
                    const int c = (int) (*a)[0] - 1, st = (int) (*a)[1], num = (int) (*a)[2];
                    if (juce::isPositiveAndBelow (c, kChannels) && st >= 0x80 && st <= 0xef && juce::isPositiveAndBelow (num, 128))
                        os.boxMap[(size_t) c] = (uint16_t) ((st << 8) | num);
                }
        }
        if (os.encode == MidiEncodeMode::BoxSetup && os.boxMap.empty())
            os.encode = MidiEncodeMode::NoteVelocity;
    }

    // factory looks: remember how each was built, so a later hand edit is noticed. A look that no longer matches
    // its recipe was edited before it was saved: it stays as it is.
    // The recipe as fitted to this rig counts as unedited too (a look Hedron refilled or renamed for these lights).
    Show fitted = s;
    for (auto& spec : fitted.lookSpecs)
    {
        spec.rendered = fitted.renderSpec (spec);
        spec.hasRendered = true;
        if (juce::isPositiveAndBelow (spec.index, (int) fitted.presets.size())) fitted.presets[(size_t) spec.index] = spec.rendered;
    }
    fitFactoryLooksToRig (fitted);
    s.lookSpecs.erase (std::remove_if (s.lookSpecs.begin(), s.lookSpecs.end(), [&s, &fitted] (LookSpec& spec)
    {
        if (! juce::isPositiveAndBelow (spec.index, (int) s.presets.size())) return true;
        const auto& saved = s.presets[(size_t) spec.index];
        const auto plain = s.renderSpec (spec);
        const auto& fit = fitted.presets[(size_t) spec.index];
        spec.hasRendered = true;
        if (samePreset (saved, fit)) { spec.rendered = fit; return false; }
        spec.rendered = plain;
        return ! samePreset (saved, plain);
    }), s.lookSpecs.end());

    // the set's rigs (one called "Our rig" when there's no list: a set from before rigs)
    if (auto* arr = root.getProperty ("rigs", {}).getArray(); arr != nullptr && ! arr->isEmpty())
    {
        std::vector<Rig> rigs;
        int inUse = -1;
        for (const auto& rv : *arr)
        {
            Rig r;
            r.name = rv.getProperty ("name", {}).toString().trim();
            if (r.name.isEmpty() || std::any_of (rigs.begin(), rigs.end(), [&r] (const Rig& o) { return o.name == r.name; })) continue;
            if ((bool) rv.getProperty ("inUse", false) && inUse < 0) inUse = (int) rigs.size();
            else
            {
                r.types = typesFromVar (rv.getProperty ("types", {}));
                r.fixtures = fixturesFromVar (rv.getProperty ("fixtures", {}), (int) r.types.size());
            }
            rigs.push_back (std::move (r));
        }
        if (inUse < 0) { rigs.insert (rigs.begin(), Rig { firstRigName(), {}, {} }); inUse = 0; }
        s.rigs = std::move (rigs);
        s.activeRig = inUse;
    }

    // pads from the first rigs build (their lights per rig, nothing about where they were set by hand): the first rig
    // is where they were set (the band's own; the others were worked out from it), the rest is worked out again
    for (int idx : legacyPads)
    {
        auto& fl = s.flashes[(size_t) idx];
        const auto first = s.rigs.empty() ? juce::String() : s.rigs[0].name;
        std::vector<int> own;
        const bool firstInUse = s.activeRig == 0;
        if (firstInUse) own = fl.fixtures;
        else if (const auto it = fl.rigFixtures.find (first); it != fl.rigFixtures.end()) own = it->second;
        fl.rigFixtures.clear();
        if (firstInUse || s.rigs.empty()) continue;   // (read from the rig in use by readHandPads)
        const auto& rig = s.rigs[0];
        for (int f : own)
            if (juce::isPositiveAndBelow (f, (int) rig.fixtures.size()))
            {
                const auto& fx = rig.fixtures[(size_t) f];
                const FixtureType* t = juce::isPositiveAndBelow (fx.typeIndex, (int) rig.types.size()) ? &rig.types[(size_t) fx.typeIndex] : nullptr;
                fl.home.push_back ({ fx.name, effectiveRole (fx, t), fixtureSide (fx) });
            }
        fl.homeAll = ! rig.fixtures.empty() && (int) own.size() == (int) rig.fixtures.size();
        fl.handRigs.insert (first);
        fl.rigFixtures[first] = own;
        fl.placed = fl.fixtures;
        fl.placedKnown = true;
    }

    // My looks from a set saved before they followed the rig: read once now
    s.readHandLooks();
    s.readHandPads();

    out = std::move (s);
    return true;
}

juce::String noteNameMap (const Show& s)
{
    juce::StringArray lines;
    lines.add ("# MIDI note/CC name map");
    lines.add ("# Hedron: what each note and CC does. In REAPER's MIDI editor: File > Note/CC names > Load.");
    const auto& m = s.midiIn;
    std::map<int, juce::String> notes;

    if (m.notesSelectParts)
    {
        size_t most = 0;
        for (auto& song : s.songs) most = std::max (most, song.parts.size());
        for (int i = 0; i < (int) juce::jmax ((size_t) 16, most); ++i)
            if (m.firstNote + i <= 127) notes[m.firstNote + i] = "Part " + juce::String (i + 1);
    }
    else
        for (int i = 0; i < kNumPresets && m.firstNote + i <= 127; ++i)
        {
            auto& p = s.presets[(size_t) i];
            notes[m.firstNote + i] = "Look " + presetLabel (i) + (p.name.isNotEmpty() ? " " + p.name : juce::String());
        }

    if (m.flashFirstNote >= 0)
        for (int i = 0; i < kNumFlashes && m.flashFirstNote + i <= 127; ++i)
        {
            auto& fl = s.flashes[(size_t) i];
            juce::String name = "Flash " + juce::String (i + 1);
            if (! fl.isEmpty())
                name << " " << (fl.name.isNotEmpty() ? fl.name : s.presets[(size_t) fl.preset].name);
            notes[m.flashFirstNote + i] = name;   // flashes win if the ranges overlap
        }

    for (auto& [n, name] : notes)
        lines.add (juce::String (n) + " " + name);

    struct Cc { int cc; const char* name; };
    const Cc ccs[] = { { m.masterCC, "Master" }, { m.blackoutCC, "Blackout (64+ = on)" }, { m.nextCC, "Next part" },
                       { m.prevCC, "Previous part" }, { m.tapCC, "Tap tempo" }, { m.songCC, "Song select (value = song - 1)" },
                       { m.stagePlayCC, "Stage: play / stop" }, { m.stageNextSongCC, "Stage: next song" },
                       { m.stagePrevSongCC, "Stage: previous song" }, { m.stagePanicCC, "Stage: stop + blackout" } };
    for (auto& c : ccs)
        if (c.cc >= 0 && c.cc <= 127)
            lines.add ("CC" + juce::String (c.cc) + " " + c.name);
    return lines.joinIntoString ("\n") + "\n";
}

//==============================================================================
// Song colour palettes

namespace
{
    // colours the palettes use that looks don't name: (R, G, B, W) as "#RRGGBB" or "#RRGGBBWW", and what people call them
    struct NamedColour { const char* hex; const char* name; };
    const NamedColour namedPaletteColours[] = {
        { "#FF0018", "crimson" }, { "#FF7A00", "amber" }, { "#1000FF", "deep blue" }, { "#00B4FF", "cyan" },
        { "#FF00B4", "magenta" }, { "#5000FF", "UV" }, { "#6496FFC8", "cold white" },
    };
    juce::String hexOf (const char* name)
    {
        for (const auto& c : namedPaletteColours) if (juce::String (c.name).equalsIgnoreCase (name)) return c.hex;
        return name;   // a look colour's own name ("red", "warm")
    }

    struct PaletteDef { const char* key; const char* name; const char* main; const char* accent; const char* neutral; };
    const PaletteDef paletteDefs[] = {
        { "crimson-amber",  "Crimson & amber",   "crimson",    "amber",   "warm" },
        { "deep-blue-cyan", "Deep blue & cyan",  "deep blue",  "cyan",    "cold white" },
        { "teal-amber",     "Teal & amber",      "teal",       "amber",   "warm" },
        { "purple-magenta", "Purple & magenta",  "purple",     "magenta", "warm" },
        { "cold-white",     "Cold white & blue", "cold white", "blue",    "white" },
        { "warm-rock",      "Warm rock",         "amber",      "red",     "warm" },
        { "mono-red",       "Monochrome red",    "red",        "sunset",  "warm" },
        { "uv-magenta",     "UV & magenta",      "UV",         "magenta", "cold white" },
        { "red-blue",       "Red & blue",        "red",        "blue",    "warm" },
        { "orange-teal",    "Orange & teal",     "orange",     "teal",    "warm" },
        { "purple-orange",  "Purple & orange",   "purple",     "orange",  "warm" },
    };

    /** A palette's name or key as one lower-case word: "Crimson & amber" -> "crimsonamber". */
    juce::String paletteWord (const juce::String& s)
    {
        auto t = (" " + s.toLowerCase() + " ").replace (" and ", " ");
        return t.removeCharacters (" &-_/+,").trim();
    }

    bool sameOp (const LookOp& a, const LookOp& b)
    {
        return a.type == b.type && a.role == b.role && a.side == b.side && a.colour == b.colour && a.level == b.level
            && a.kind == b.kind && a.value == b.value && a.shape == b.shape && a.high == b.high
            && std::abs (a.rate - b.rate) < 1.0e-4f && std::abs (a.phase - b.phase) < 1.0e-4f && a.stagePhase == b.stagePhase
            && a.spread == b.spread && a.base == b.base && a.forType == b.forType && a.light == b.light && a.group == b.group;
    }
}

juce::String SongPalette::colourFor (const juce::String& slot) const
{
    if (! isSet()) return {};
    if (slot == "main") return main;
    if (slot == "accent") return accent.isNotEmpty() ? accent : main;
    if (slot == "neutral") return neutral.isNotEmpty() ? neutral : juce::String ("warm");
    return {};
}

const std::vector<SongPalette>& palettePresets()
{
    static const std::vector<SongPalette> list = []
    {
        std::vector<SongPalette> out;
        for (const auto& d : paletteDefs) out.push_back ({ d.name, hexOf (d.main), hexOf (d.accent), hexOf (d.neutral) });
        return out;
    }();
    return list;
}

const SongPalette* findPalette (const juce::String& nameOrWord)
{
    const auto w = paletteWord (nameOrWord);
    if (w.isEmpty()) return nullptr;
    const auto& list = palettePresets();
    for (size_t i = 0; i < list.size(); ++i)
        if (paletteWord (list[i].name) == w || paletteWord (paletteDefs[i].key) == w) return &list[i];
    // one word: the first palette whose key starts with it ("crimson", "uv", "mono", "deep")
    for (size_t i = 0; i < list.size(); ++i)
        if (juce::String (paletteDefs[i].key).upToFirstOccurrenceOf ("-", false, false) == w) return &list[i];
    // the start of a name ("deep blue", "monochrome")
    if (w.length() >= 3)
        for (size_t i = 0; i < list.size(); ++i)
            if (paletteWord (list[i].name).startsWith (w)) return &list[i];
    return nullptr;
}

const SongPalette* paletteForColour (const juce::String& colourWord)
{
    static const std::map<juce::String, const char*> start {
        { "red", "crimson-amber" }, { "orange", "warm-rock" }, { "warm", "warm-rock" }, { "blue", "deep-blue-cyan" },
        { "purple", "purple-magenta" }, { "teal", "teal-amber" }, { "white", "cold-white" },
    };
    const auto it = start.find (colourWord.toLowerCase().trim());
    return it != start.end() ? findPalette (it->second) : nullptr;
}

juce::String colourLabel (const juce::String& colour)
{
    for (const auto& c : namedPaletteColours) if (colour.equalsIgnoreCase (c.hex)) return c.name;
    return colour;
}

Preset Show::recolouredLook (const Preset& look, const SongPalette& pal) const
{
    Preset out = look;
    std::array<int, 4> mainRgbw {}, accentRgbw {};
    if (! lookColourRgbw (pal.colourFor ("main"), mainRgbw)) return out;
    if (! lookColourRgbw (pal.colourFor ("accent"), accentRgbw)) accentRgbw = mainRgbw;

    // what colour each light has (the brighter of the look's value and its effect's top), as light
    struct Lit { const Fixture* fix; const FixtureType* t; float hue; float weight; bool wheel; };
    std::vector<Lit> lit;
    const auto colourKinds = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Amber, ChannelKind::UV };
    auto at = [&] (const Fixture& f, const FixtureType& t, ChannelKind k, bool high) -> float
    {
        const int i = t.indexOfKind (k);
        const int c = i < 0 ? -1 : f.firstChannel() + i;
        if (! juce::isPositiveAndBelow (c, kChannels)) return 0.0f;
        const auto& fx = look.fx[(size_t) c];
        return high && fx.shape != FxShape::None ? (float) fx.high : (float) look.values[(size_t) c];
    };
    auto asLight = [&] (const Fixture& f, const FixtureType& t, bool high)
    {
        const float r = at (f, t, ChannelKind::Red, high), g = at (f, t, ChannelKind::Green, high), b = at (f, t, ChannelKind::Blue, high);
        const float w = at (f, t, ChannelKind::White, high), a = at (f, t, ChannelKind::Amber, high), u = at (f, t, ChannelKind::UV, high);
        return std::array<float, 3> { r + w + a + u * 0.35f, g + w + a * 0.63f, b + w + u };
    };
    auto hueSat = [] (const std::array<float, 3>& c, float& hue, float& sat, float& top)
    {
        top = juce::jmax (c[0], c[1], c[2]);
        const float low = juce::jmin (c[0], c[1], c[2]);
        sat = top > 0.0f ? (top - low) / top : 0.0f;
        hue = top > 0.0f ? juce::Colour::fromFloatRGBA (c[0] / top, c[1] / top, c[2] / top, 1.0f).getHue() : 0.0f;
    };
    // a wheel slot's colour by its value (the slot it's in)
    auto wheelColour = [] (const FixtureType& t, int value, std::array<int, 3>& rgb)
    {
        const juce::String* name = nullptr;
        int best = -1;
        for (const auto& [n, v] : t.wheel)
            if (v <= value && v > best) { best = v; name = &n; }
        if (name == nullptr) return false;
        std::array<int, 4> rgbw {};
        if (! lookColourRgbw (*name, rgbw)) return false;
        rgb = { juce::jmin (255, rgbw[0] + rgbw[3]), juce::jmin (255, rgbw[1] + rgbw[3]), juce::jmin (255, rgbw[2] + rgbw[3]) };
        return true;
    };

    for (const auto& f : fixtures)
    {
        const auto* t = typeOf (f);
        if (t == nullptr) continue;
        float hue = 0.0f, sat = 0.0f, top = 0.0f;
        bool wheel = false;
        if (const int wi = t->indexOfKind (ChannelKind::ColorWheel); wi >= 0)
        {
            const int c = f.firstChannel() + wi;
            std::array<int, 3> rgb {};
            if (! juce::isPositiveAndBelow (c, kChannels) || ! wheelColour (*t, look.values[(size_t) c], rgb)) continue;
            hueSat ({ (float) rgb[0], (float) rgb[1], (float) rgb[2] }, hue, sat, top);
            wheel = true;
        }
        else
        {
            const auto base = asLight (f, *t, false), high = asLight (f, *t, true);
            hueSat (juce::jmax (base[0], base[1], base[2]) >= juce::jmax (high[0], high[1], high[2]) ? base : high, hue, sat, top);
        }
        if (top < 8.0f || sat < 0.35f) continue;   // dark or white-ish: stays as it is
        float level = 1.0f;
        if (const int di = t->indexOfKind (ChannelKind::Dimmer); di >= 0)
            if (const int c = f.firstChannel() + di; juce::isPositiveAndBelow (c, kChannels))
                level = juce::jmax ((float) look.values[(size_t) c], look.fx[(size_t) c].shape != FxShape::None ? (float) look.fx[(size_t) c].high : 0.0f) / 255.0f;
        lit.push_back ({ &f, t, hue, top * level + 1.0f, wheel });
    }
    if (lit.empty()) return out;

    // the look's main colour: the hue with the most light near it; a colour clearly away from it is the accent
    auto apart = [] (float a, float b) { const float d = std::abs (a - b); return juce::jmin (d, 1.0f - d); };
    float mainHue = lit.front().hue, most = -1.0f;
    for (const auto& l : lit)
    {
        float near = 0.0f;
        for (const auto& o : lit) if (apart (l.hue, o.hue) < 0.085f) near += o.weight;
        if (near > most) { most = near; mainHue = l.hue; }
    }

    for (const auto& l : lit)
    {
        const bool accent = apart (l.hue, mainHue) > 0.11f;
        const auto& rgbwIn = accent ? accentRgbw : mainRgbw;
        const auto& f = *l.fix;
        const auto& t = *l.t;
        if (l.wheel)
        {
            const auto name = pal.colourFor (accent ? "accent" : "main");
            const auto it = t.wheel.find (name);
            const int slot = it != t.wheel.end() ? it->second : nearestWheelSlot (t, rgbwIn);
            if (slot >= 0)
                out.values[(size_t) (f.firstChannel() + t.indexOfKind (ChannelKind::ColorWheel))] = (uint8_t) slot;
            continue;
        }
        // the palette colour at the light's own brightness (its base and its effect's top each), white mixed into
        // R, G and B where the light has no white channel; amber and UV off (they'd tint it back)
        auto rgbw = rgbwIn;
        const bool hasWhite = t.indexOfKind (ChannelKind::White) >= 0;
        if (! hasWhite && rgbw[3] > 0) { for (size_t i = 0; i < 3; ++i) rgbw[i] = juce::jmin (255, rgbw[i] + rgbw[3]); rgbw[3] = 0; }
        const float colTop = (float) juce::jmax (1, juce::jmax (rgbw[0], rgbw[1], rgbw[2], rgbw[3]));
        float baseTop = 0.0f, highTop = 0.0f;
        const ChannelFx* fxTemplate = nullptr;
        for (auto k : colourKinds)
        {
            const int i = t.indexOfKind (k);
            const int c = i < 0 ? -1 : f.firstChannel() + i;
            if (! juce::isPositiveAndBelow (c, kChannels)) continue;
            baseTop = juce::jmax (baseTop, (float) look.values[(size_t) c]);
            const auto& fx = look.fx[(size_t) c];
            highTop = juce::jmax (highTop, fx.shape != FxShape::None ? (float) fx.high : (float) look.values[(size_t) c]);
            if (fx.shape != FxShape::None && fxTemplate == nullptr) fxTemplate = &fx;
        }
        const std::array<std::pair<ChannelKind, int>, 6> to { { { ChannelKind::Red, rgbw[0] }, { ChannelKind::Green, rgbw[1] }, { ChannelKind::Blue, rgbw[2] },
                                                               { ChannelKind::White, rgbw[3] }, { ChannelKind::Amber, 0 }, { ChannelKind::UV, 0 } } };
        for (const auto& [k, v] : to)
        {
            const int i = t.indexOfKind (k);
            const int c = i < 0 ? -1 : f.firstChannel() + i;
            if (! juce::isPositiveAndBelow (c, kChannels)) continue;
            out.values[(size_t) c] = (uint8_t) juce::jlimit (0, 255, juce::roundToInt ((float) v * baseTop / colTop));
            if (fxTemplate != nullptr)
            {
                out.fx[(size_t) c] = *fxTemplate;
                out.fx[(size_t) c].high = (uint8_t) juce::jlimit (0, 255, juce::roundToInt ((float) v * highTop / colTop));
            }
        }
    }
    return out;
}

void Show::buildPaletteLooks()
{
    // the palettes the songs use, once each
    std::vector<SongPalette> used;
    std::vector<int> bySong (songs.size(), -1);
    for (size_t i = 0; i < songs.size(); ++i)
    {
        const auto& pal = songs[i].palette;
        if (! pal.isSet()) continue;
        auto it = std::find_if (used.begin(), used.end(), [&pal] (const SongPalette& u) { return u.sameColours (pal); });
        if (it == used.end()) { used.push_back (pal); it = used.end() - 1; }
        bySong[i] = (int) (it - used.begin());
    }

    // a factory look that's as Hedron made it (not changed by hand) can be made in a palette
    auto specFor = [this] (int index) -> const LookSpec*
    {
        for (const auto& spec : lookSpecs)
            if (spec.index == index && juce::isPositiveAndBelow (index, (int) presets.size())
                && (! spec.hasRendered || samePreset (presets[(size_t) index], spec.rendered)))
                return &spec;
        return nullptr;
    };
    auto takesSongColour = [] (const LookSpec& spec)
    {
        return std::any_of (spec.ops.begin(), spec.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Colour && op.slot.isNotEmpty(); });
    };

    // what they're made from, as a key: nothing is made again while it's the same (every edit calls this)
    juce::String key;
    key << factoryVersion << "|" << (int) fixtures.size();
    std::vector<const LookSpec*> looks;
    if (! used.empty())
    {
        for (const auto& spec : lookSpecs)
            if (takesSongColour (spec) && specFor (spec.index) == &spec) { looks.push_back (&spec); key << " l" << spec.index; }
        for (size_t i = 0; i < flashes.size(); ++i)
            if (flashes[i].paletteSlot.isNotEmpty() && specFor (flashes[i].preset) != nullptr)
                key << " p" << (int) i << ":" << flashes[i].preset << flashes[i].paletteSlot;
        for (const auto& u : used) key << " " << u.main << "," << u.accent << "," << u.neutral;
        // every other look is recoloured from what it is: a change to any of them makes them again
        uint64_t h = 1469598103934665603ull;
        auto mix = [&h] (uint64_t v) { h = (h ^ v) * 1099511628211ull; };
        for (const auto& p : presets)
            for (int c = 0; c < kChannels; ++c)
            {
                mix (p.values[(size_t) c]);
                const auto& fx = p.fx[(size_t) c];
                if (fx.shape != FxShape::None) { mix ((uint64_t) fx.shape + 7); mix (fx.high); mix ((uint64_t) (fx.rate * 1000.0f)); mix ((uint64_t) (fx.phase * 1000.0f)); }
            }
        for (const auto& f : fixtures)
        {
            mix ((uint64_t) (f.firstChannel() + 1));
            if (const auto* t = typeOf (f)) mix ((uint64_t) t->name.hashCode64() ^ (uint64_t) t->channels.size());
        }
        key << " h" << juce::String::toHexString ((juce::int64) h);
    }
    songPaletteLooks = bySong;
    if (key == paletteKey && paletteLooks.size() == used.size()) return;
    paletteKey = key;

    paletteLooks.clear();
    for (const auto& pal : used)
    {
        PaletteLooks pl;
        pl.palette = pal;
        pl.lookAt.assign ((size_t) kAllPresets, -1);
        pl.padAt.assign ((size_t) kNumFlashes, -1);
        for (const auto* spec : looks)
        {
            // only where the look is the plain intent here (a look fitted to this rig some other way stays as it is)
            if (spec->hasRendered && ! samePreset (renderSpec (*spec), spec->rendered)) continue;
            pl.lookAt[(size_t) spec->index] = (int) pl.looks.size();
            pl.looks.push_back (renderSpec (*spec, &pal));
        }
        // every other look (My looks, a band's own, factory looks about one colour) recoloured by what's on its lights
        for (int i = 0; i < (int) presets.size() && i < kAllPresets; ++i)
        {
            if (pl.lookAt[(size_t) i] >= 0 || presets[(size_t) i].isEmpty()) continue;
            auto rec = recolouredLook (presets[(size_t) i], pal);
            if (samePreset (rec, presets[(size_t) i])) continue;
            pl.lookAt[(size_t) i] = (int) pl.looks.size();
            pl.looks.push_back (std::move (rec));
        }
        for (size_t i = 0; i < flashes.size() && i < (size_t) kNumFlashes; ++i)
        {
            const auto& fl = flashes[i];
            const auto* spec = fl.paletteSlot.isNotEmpty() ? specFor (fl.preset) : nullptr;
            if (spec == nullptr || (spec->hasRendered && ! samePreset (renderSpec (*spec), spec->rendered))) continue;
            // the pad's look with every colour in the pad's palette colour
            auto inColour = *spec;
            for (auto& op : inColour.ops) if (op.type == LookOp::Type::Colour) op.slot = fl.paletteSlot;
            pl.padAt[i] = (int) pl.looks.size();
            pl.looks.push_back (renderSpec (inColour, &pal));
        }
        paletteLooks.push_back (std::move (pl));
    }
}

const Preset& Show::lookToPlay (int preset, int song) const
{
    const int k = paletteLooksFor (song);
    if (juce::isPositiveAndBelow (k, (int) paletteLooks.size()))
    {
        const auto& pl = paletteLooks[(size_t) k];
        if (juce::isPositiveAndBelow (preset, (int) pl.lookAt.size()))
            if (const int at = pl.lookAt[(size_t) preset]; juce::isPositiveAndBelow (at, (int) pl.looks.size())) return pl.looks[(size_t) at];
    }
    return presets[(size_t) juce::jlimit (0, (int) presets.size() - 1, preset)];
}

const Preset& Show::padLookToPlay (int pad, int song) const
{
    const int k = paletteLooksFor (song);
    if (juce::isPositiveAndBelow (k, (int) paletteLooks.size()))
    {
        const auto& pl = paletteLooks[(size_t) k];
        if (juce::isPositiveAndBelow (pad, (int) pl.padAt.size()))
            if (const int at = pl.padAt[(size_t) pad]; juce::isPositiveAndBelow (at, (int) pl.looks.size())) return pl.looks[(size_t) at];
    }
    return lookToPlay (flashes[(size_t) pad].preset, song);
}

bool Show::adoptPaletteSlots (const Show& library)
{
    bool any = false;
    for (auto& spec : lookSpecs)
    {
        if (std::any_of (spec.ops.begin(), spec.ops.end(), [] (const LookOp& op) { return op.slot.isNotEmpty(); })) continue;
        for (const auto& lib : library.lookSpecs)
        {
            if (lib.index != spec.index || lib.name != spec.name || lib.ops.size() != spec.ops.size()) continue;
            if (std::none_of (lib.ops.begin(), lib.ops.end(), [] (const LookOp& op) { return op.slot.isNotEmpty(); })) break;
            bool same = true;
            for (size_t i = 0; i < spec.ops.size() && same; ++i) same = sameOp (spec.ops[i], lib.ops[i]);
            if (! same) break;
            for (size_t i = 0; i < spec.ops.size(); ++i) spec.ops[i].slot = lib.ops[i].slot;
            any = true;
            break;
        }
    }
    for (size_t i = 0; i < flashes.size() && i < library.flashes.size(); ++i)
    {
        auto& fl = flashes[i];
        const auto& lib = library.flashes[i];
        if (fl.paletteSlot.isEmpty() && lib.paletteSlot.isNotEmpty() && ! fl.selectors.empty() && fl.name == lib.name && fl.preset == lib.preset)
        {
            fl.paletteSlot = lib.paletteSlot;
            any = true;
        }
    }
    return any;
}

//==============================================================================
// a rig as a file of its own

juce::var Show::rigToVar() const
{
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty ("format", "hedronrig");
    root->setProperty ("version", 1);
    root->setProperty ("name", rigName());
    root->setProperty ("types", typesToVar (types));
    root->setProperty ("fixtures", fixturesToVar (fixtures));
    juce::Array<juce::var> gs;
    for (int g = 0; g < (int) groups.size(); ++g)
    {
        const auto lights = groupLights (g);
        if (lights.empty()) continue;
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty ("name", groups[(size_t) g].name);
        juce::Array<juce::var> names;
        for (int i : lights) if (juce::isPositiveAndBelow (i, (int) fixtures.size())) names.add (fixtures[(size_t) i].name);
        o->setProperty ("lights", names);
        gs.add (o.release());
    }
    root->setProperty ("groups", gs);
    juce::Array<juce::var> positions;
    for (const auto& p : headPositions) positions.add (p);
    root->setProperty ("headPositions", positions);
    return root.release();
}

int Show::addRigFromVar (const juce::var& v, juce::String& error)
{
    if (! v.isObject() || v.getProperty ("format", {}).toString() != "hedronrig") { error = "It isn't a Hedron rig file."; return -1; }
    if ((int) v.getProperty ("version", 1) > 1) { error = "It's from a newer Hedron: update this one to read it."; return -1; }
    Rig r;
    r.name = freeRigName (v.getProperty ("name", {}).toString().trim().isNotEmpty() ? v.getProperty ("name", {}).toString().trim() : juce::String ("Imported rig"));
    r.types = typesFromVar (v.getProperty ("types", {}));
    r.fixtures = fixturesFromVar (v.getProperty ("fixtures", {}), (int) r.types.size());
    if (r.fixtures.empty()) { error = "There are no lights in it."; return -1; }
    // the head positions its heads are aimed at: the set's own of those names, a new one where there's room
    if (auto* arr = v.getProperty ("headPositions", {}).getArray())
        for (const auto& p : *arr)
        {
            const auto name = p.toString().trim();
            if (name.isEmpty() || headPositions.contains (name, true)) continue;
            bool used = false;
            for (const auto& f : r.fixtures) used = used || f.aims.count (name) > 0;
            if (used && headPositions.size() < kMaxHeadPositions) headPositions.add (name);
        }
    // its groups, by the lights' names
    if (auto* arr = v.getProperty ("groups", {}).getArray())
        for (const auto& gv : *arr)
        {
            const auto name = gv.getProperty ("name", {}).toString().trim();
            if (name.isEmpty() || isAutoGroupName (name)) continue;
            juce::StringArray lights;
            if (auto* la = gv.getProperty ("lights", {}).getArray())
                for (const auto& l : *la)
                    if (std::any_of (r.fixtures.begin(), r.fixtures.end(), [&l] (const Fixture& f) { return f.name == l.toString(); })) lights.add (l.toString());
            if (lights.isEmpty()) continue;
            if (const int g = groupIndex (name); g >= 0) groups[(size_t) g].lights[r.name] = lights;
            else { LightGroup lg; lg.name = name; lg.lights[r.name] = lights; groups.push_back (std::move (lg)); }
        }
    rigs.push_back (std::move (r));
    return (int) rigs.size() - 1;
}

} // namespace sl
