#include "LookPreview.h"
#include "AutoLook.h"
#include "Engine.h"

#include <set>

namespace sl
{

/** The band's heads (measured 2026-12-01): 10-wide slots, 0 white, 10 red, 20 orange, 30 yellow, 40 green, 50 blue,
    60 pink, 70 cyan, then half/half colours 80-149 (shown as their mix), 150+ cycles. */
static juce::Colour colourWheel (uint8_t v, double time)
{
    static const juce::Colour wheel[] = {
        juce::Colours::white, juce::Colour (0xffff2020), juce::Colour (0xffff8a00), juce::Colour (0xffd8ff20),
        juce::Colour (0xff20ff40), juce::Colour (0xff2040ff), juce::Colour (0xffff40c0), juce::Colour (0xff00e0ff),
    };
    static const int halves[7][2] = { { 1, 0 }, { 1, 2 }, { 2, 3 }, { 4, 3 }, { 5, 4 }, { 5, 6 }, { 7, 6 } };
    if (v >= 150) return wheel[1 + (int) std::fmod (time * 1.5, 7.0)];
    if (v >= 80) { const auto* h = halves[(v - 80) / 10]; return wheel[h[0]].interpolatedWith (wheel[h[1]], 0.5f); }
    return wheel[v / 10];
}

/** A type's own colour wheel: the colour of the slot a value is in, when the type names its slots. Not for the band's
    heads, whose real colours were measured (above). False: not known. */
static bool ownWheelColour (const FixtureType& t, int v, juce::Colour& out)
{
    auto slot = [&t] (const char* n) { const auto it = t.wheel.find (n); return it != t.wheel.end() ? it->second : -1; };
    if (t.wheel.empty() || (slot ("red") == 14 && slot ("blue") == 54 && slot ("teal") == 74)) return false;
    std::set<int> slots;
    for (const auto& [name, at] : t.wheel) slots.insert (at);
    int gap = 24;
    for (auto it = slots.begin(); it != slots.end(); ++it)
        if (const auto next = std::next (it); next != slots.end()) gap = juce::jmin (gap, *next - *it);
    const juce::String* best = nullptr;
    int bestOff = juce::jmax (2, gap / 2) + 1;
    for (const auto& [name, at] : t.wheel)
        if (const int off = std::abs (v - at); off < bestOff || (off == bestOff && best != nullptr && name == "white")) { bestOff = off; best = &name; }
    std::array<int, 4> c {};
    if (best == nullptr || ! lookColourRgbw (*best, c)) return false;
    auto with = [&c] (int i) { return (juce::uint8) juce::jmin (255, c[(size_t) i] + c[3]); };
    out = juce::Colour (with (0), with (1), with (2));
    return out.getBrightness() > 0.0f;
}

HeadAngles headAngles (const Calibration& cal, int pan, int tilt)
{
    HeadAngles a;
    if (pan >= 0)
    {
        const float v = cal.heldPan (cal.ranged() ? cal.rangedPan ((float) pan) : (float) pan);
        a.pan = (v - (float) (cal.ranged() ? 128 : cal.panCentre)) / 255.0f * cal.panRange;
    }
    if (tilt >= 0)
    {
        const float v = cal.heldTilt (cal.ranged() ? cal.rangedTilt ((float) tilt) : (float) tilt);
        a.tilt = (v - (float) (cal.ranged() ? 128 : cal.tiltCentre)) / 255.0f * cal.tiltRange;
    }
    return a;
}

bool changesByItself (const FixtureType& t, const Fixture& f, const DmxFrame& frame)
{
    auto value = [&] (ChannelKind k)
    {
        const int i = t.indexOfKind (k), ch = f.firstChannel() + i;
        return i < 0 ? -1 : juce::isPositiveAndBelow (ch, kChannels) ? (int) frame[(size_t) ch] : 0;
    };
    // (as lightLook and the 3D view's gobos read them: a strobe from 11, the wheel's turning from 150, the gobo
    // shaking from 64 and spinning from 128, the prism turning from 128)
    return value (ChannelKind::Strobe) > 10 || value (ChannelKind::ColorWheel) >= 150 || value (ChannelKind::Gobo) >= 64 || value (ChannelKind::Prism) >= 128;
}

LightLook lightLook (const FixtureType& t, const Fixture& f, const DmxFrame& frame, double time)
{
    auto value = [&] (ChannelKind k, int occurrence = 0) -> int
    {
        const int i = t.indexOfKind (k, occurrence);
        if (i < 0) return -1;
        const int ch = f.firstChannel() + i;
        return juce::isPositiveAndBelow (ch, kChannels) ? frame[(size_t) ch] : 0;
    };

    LightLook look;

    if (t.shape == FixtureShape::Haze)
    {
        look.hasBeam = false;
        look.colour = juce::Colour (0xffb0b8c8);
        look.intensity = juce::jmax (0, value (ChannelKind::Haze)) / 255.0f;
        return look;
    }

    const int r = value (ChannelKind::Red), g = value (ChannelKind::Green), b = value (ChannelKind::Blue);
    const int w = value (ChannelKind::White), a = value (ChannelKind::Amber), uv = value (ChannelKind::UV);
    const int wheel = value (ChannelKind::ColorWheel);
    const bool hasRgb = r >= 0 || g >= 0 || b >= 0;

    float fr = 0, fg = 0, fb = 0;
    if (hasRgb)
    {
        fr = juce::jmax (0, r) / 255.0f;
        fg = juce::jmax (0, g) / 255.0f;
        fb = juce::jmax (0, b) / 255.0f;
    }
    if (w > 0) { fr += w / 255.0f; fg += w / 255.0f; fb += w / 255.0f; }
    if (a > 0) { fr += a / 255.0f; fg += 0.6f * a / 255.0f; }
    if (uv > 0) { fr += 0.35f * uv / 255.0f; fb += uv / 255.0f; }

    if (! hasRgb && w < 0 && a < 0 && uv < 0)
    {
        // a plain dimmer, a strobe or a spot with a colour wheel
        juce::Colour own;
        auto c = wheel >= 0 ? (ownWheelColour (t, wheel, own) ? own : colourWheel ((uint8_t) wheel, time))
                            : (t.shape == FixtureShape::Strobe ? juce::Colours::white : juce::Colour (0xffffe2b8));
        fr = c.getFloatRed(); fg = c.getFloatGreen(); fb = c.getFloatBlue();
    }

    const float peak = juce::jmax (fr, fg, fb);
    float level = juce::jmin (1.0f, peak);
    if (peak > 1.0f) { fr /= peak; fg /= peak; fb /= peak; }
    else if (peak > 0.0f) { fr /= peak; fg /= peak; fb /= peak; }

    const int dim = value (ChannelKind::Dimmer);
    if (dim >= 0)
        level = (hasRgb || w >= 0 || a >= 0 || uv >= 0 ? level : 1.0f) * (dim / 255.0f);

    // Strobe: most fixtures treat low values as "open" and higher values as a rate.
    const int strobe = value (ChannelKind::Strobe);
    if (strobe >= 0)
    {
        if (t.shape == FixtureShape::Strobe && dim < 0)
            level *= strobe > 10 ? 1.0f : 0.0f;

        if (strobe > 10)
        {
            const double hz = juce::jmap ((double) strobe, 10.0, 255.0, 1.0, 20.0);
            const double ph = std::fmod (time * hz, 1.0);
            level *= ph < 0.2 ? 1.0f : 0.0f;
        }
    }

    look.colour = juce::Colour::fromFloatRGBA (fr, fg, fb, 1.0f);
    look.intensity = juce::jlimit (0.0f, 1.0f, level);

    const int pan = value (ChannelKind::Pan), tilt = value (ChannelKind::Tilt);
    look.angle = f.aim;
    if (pan >= 0 || tilt >= 0)
    {
        // A moving head in 3D, seen from the audience. Its base axis is the fixture's aim (up when standing,
        // down when hung). Tilt swings the beam away from that axis; pan turns that swing around it, where 128
        // points it at the audience (an old set's pan centre, for a head without a range). The front view sees the sideways part at full length
        // and the part coming towards you shortened.
        const auto& cal = f.cal;
        // (with a movement range: the looks' span spread over it, as the real head gets it)
        const auto [panDeg, tiltDeg] = headAngles (cal, pan, tilt);
        const float th = juce::degreesToRadians (tiltDeg), ph = juce::degreesToRadians (panDeg);
        // along the base axis (level, 90 degrees, is level: cos's rounding mustn't tip a beam pointing at the audience
        // over into pointing at the floor)
        const float axial = std::abs (std::cos (th)) < 1.0e-4f ? 0.0f : std::cos (th);
        const float side  = std::sin (th) * std::sin (ph); // across the stage
        const float ang = juce::degreesToRadians (f.aim);
        const juce::Point<float> base (std::sin (ang), std::cos (ang)), across (std::cos (ang), -std::sin (ang));
        const auto d = base * axial + across * side;
        const float len = d.getDistanceFromOrigin();
        // straight at the audience (nothing across, nothing along): the short beam drawn the way the head stands
        look.angle = len < 1.0e-3f ? f.aim : juce::radiansToDegrees (std::atan2 (d.x, d.y));
        look.reach = juce::jlimit (0.12f, 1.0f, len);     // pointing at the audience: a short beam
    }

    return look;
}

DmxFrame lookFrame (const Preset& p, double beat)
{
    DmxFrame frame {};
    for (int c = 0; c < kChannels; ++c)
    {
        float v = (float) p.values[(size_t) c];
        const auto& fx = p.fx[(size_t) c];
        if (fx.shape != FxShape::None)
        {
            const double cycle = juce::jmax (1.0 / 64.0, (double) fx.rate);
            v += ((float) fx.high - v) * Engine::wave (fx.shape, beat / cycle + (double) fx.phase, c);
        }
        frame[(size_t) c] = (uint8_t) juce::jlimit (0, 255, juce::roundToInt (v));
    }
    return frame;
}

LookPreview previewLook (const Show& show, const Preset& p)
{
    LookPreview out;

    // where the look's effects run: sample them over 8 beats (the longest usual cycle), finely enough for 1/16 notes;
    // a look without effects is one moment
    std::vector<int> channels;   // the rig's channels, to see whether anything moves there
    for (const auto& f : show.fixtures)
        if (const auto* t = show.typeOf (f))
            for (int i = 0; i < t->numChannels(); ++i)
                if (const int c = f.firstChannel() + i; juce::isPositiveAndBelow (c, kChannels)) channels.push_back (c);
    out.moves = std::any_of (channels.begin(), channels.end(), [&p] (int c) { return p.fx[(size_t) c].shape != FxShape::None; });
    const int samples = out.moves ? 64 : 1;
    std::vector<DmxFrame> frames;
    frames.reserve ((size_t) samples);
    for (int s = 0; s < samples; ++s) frames.push_back (lookFrame (p, 8.0 * s / samples));

    for (const auto& f : show.fixtures)
    {
        const auto* t = show.typeOf (f);
        if (t == nullptr) continue;
        LookPreview::Light l;
        l.x = f.x; l.y = f.y;
        l.shape = t->shape;
        l.role = effectiveRole (f, t);
        l.rotation = f.rotation;
        l.beam = t->shape != FixtureShape::Haze && ! f.faceAudience && ! f.faceBand;

        float r = 0, g = 0, b = 0, sum = 0, angleSum = 0;
        l.angleMin = 1.0e9f; l.angleMax = -1.0e9f;
        juce::Colour brightest;
        for (int s = 0; s < samples; ++s)
        {
            // a strobe channel flashes at its own rate: sampled at times spread over its cycles
            const auto look = lightLook (*t, f, frames[(size_t) s], 0.0173 * s);
            const float k = look.intensity;
            r += look.colour.getFloatRed() * k; g += look.colour.getFloatGreen() * k; b += look.colour.getFloatBlue() * k;
            sum += k;
            if (k > l.peak) { l.peak = k; brightest = look.colour; }
            angleSum += look.angle;
            l.angleMin = juce::jmin (l.angleMin, look.angle);
            l.angleMax = juce::jmax (l.angleMax, look.angle);
            l.reach = look.reach;
            if (! look.hasBeam) l.beam = false;
        }
        l.level = sum / (float) samples;
        l.angle = angleSum / (float) samples;
        if (sum > 0.0f)
        {
            // the colour it has when lit (not darkened by the times it's off); kept bright: the level says how bright
            const float peak = juce::jmax (r, g, b);
            l.colour = juce::Colour::fromFloatRGBA (r / peak, g / peak, b / peak, 1.0f);
        }
        else l.colour = brightest;

        if (t->shape != FixtureShape::Haze)
        {
            ++out.count;
            if (l.level > 0.02f) ++out.lit;
        }
        out.lights.push_back (l);
    }
    return out;
}

//==============================================================================
juce::String LookReach::note() const
{
    if (! nothing) return {};
    return why.isNotEmpty() ? "Lights nothing here: " + why : juce::String ("Lights nothing on this rig");
}

LookReach lookReach (const Show& show, int presetIndex)
{
    if (! juce::isPositiveAndBelow (presetIndex, (int) show.presets.size())) return {};
    return lookReach (show, presetIndex, previewLook (show, show.presets[(size_t) presetIndex]));
}

LookReach lookReach (const Show& show, int presetIndex, const LookPreview& preview)
{
    LookReach reach;
    if (! juce::isPositiveAndBelow (presetIndex, (int) show.presets.size())) return reach;
    const auto& p = show.presets[(size_t) presetIndex];
    if (p.isEmpty() || preview.lit > 0) return reach;

    if (preview.count == 0) return reach;   // no lights at all: the Patch says so, not every look

    // the kinds of light the look is written for (a factory look's steps, a look of mine as read)
    const LookSpec* spec = nullptr;
    for (const auto& s : show.lookSpecs) if (s.index == presetIndex) spec = &s;
    if (spec == nullptr)
        if (const auto* h = show.handLook (presetIndex)) spec = &h->spec;
    auto lightKind = [] (ChannelKind k)
    {
        return k == ChannelKind::Dimmer || k == ChannelKind::Red || k == ChannelKind::Green || k == ChannelKind::Blue
            || k == ChannelKind::White || k == ChannelKind::Amber || k == ChannelKind::UV;
    };
    auto opLights = [&] (const LookOp& op) { return op.type == LookOp::Type::Colour ? op.level > 0 : lightKind (op.kind) && (op.type == LookOp::Type::Fx || op.value > 0); };

    // only a look meant to light something lights "nothing": a blackout (that may park the heads) is meant dark
    bool wantsLight = false;
    if (spec != nullptr && ! spec->ops.empty())
        wantsLight = std::any_of (spec->ops.begin(), spec->ops.end(), opLights);
    else
    {
        // read from the channels: a light's dimmer or colour above 0, or anything set where no light of this rig is
        std::vector<int> kindAt ((size_t) kChannels, -1);
        for (const auto& f : show.fixtures)
            if (const auto* t = show.typeOf (f))
                for (int i = 0; i < t->numChannels(); ++i)
                    if (const int c = f.firstChannel() + i; juce::isPositiveAndBelow (c, kChannels)) kindAt[(size_t) c] = (int) t->channels[(size_t) i];
        for (int c = 0; c < kChannels && ! wantsLight; ++c)
        {
            const bool set = p.values[(size_t) c] != 0 || (p.fx[(size_t) c].shape != FxShape::None && p.fx[(size_t) c].high != 0);
            wantsLight = set && (kindAt[(size_t) c] < 0 || lightKind ((ChannelKind) kindAt[(size_t) c]));
        }
    }
    if (! wantsLight) return reach;
    reach.nothing = true;
    if (spec == nullptr || spec->ops.empty()) return reach;

    std::set<FixtureRole> has, wants;
    for (const auto& f : show.fixtures) has.insert (effectiveRole (f, show.typeOf (f)));
    for (const auto& op : spec->ops)
        if (opLights (op)) wants.insert (op.role == FixtureRole::Auto ? FixtureRole::Front : op.role);
    juce::StringArray missing;
    for (auto r : { FixtureRole::Head, FixtureRole::Bar, FixtureRole::Back, FixtureRole::Centre, FixtureRole::Front })
        if (wants.count (r) && ! has.count (r))
            missing.add (r == FixtureRole::Head ? "moving heads" : r == FixtureRole::Bar ? "bars" : r == FixtureRole::Back ? "lights behind the drums"
                       : r == FixtureRole::Centre ? "centre lights" : "front lights");
    if (! missing.isEmpty())
    {
        juce::String why = "no " + missing[0];
        for (int i = 1; i < missing.size(); ++i) why << (i == missing.size() - 1 ? " or " : ", ") << missing[i];
        reach.why = why;
    }
    return reach;
}

//==============================================================================
const std::vector<StarterLook>& starterLooks()
{
    // a show in the order a set uses it: from the dark to the big hits and back to black. Factory look numbers
    // (A1 = 0, B1 = 16 ... H16 = 127); tools/make_library.py checks the names there (STARTER).
    static const std::vector<StarterLook> looks {
        { 6 * 16 + 15, "Dark intro",   "Before the band starts, or a quiet intro: nearly dark, still." },             // G16 Dark intro
        { 6 * 16 + 14, "Silhouette",   "The band seen against the light from behind: a quiet verse or an outro." },   // G15 Silhouette
        { 1 * 16 + 6,  "Calm blue",    "A soft blue glow: a ballad, a calm verse." },                                 // B7 Glow blue
        { 6 * 16 + 11, "Calm purple",  "A dim purple mood: a calm part." },                                           // G12 Moody purple
        { 0 * 16 + 11, "Verse blue",   "Blue, not too bright: a verse." },                                            // A12 Blue low
        { 0 * 16 + 8,  "Verse red",    "Red, not too bright: a verse." },                                             // A9 Red low
        { 4 * 16 + 3,  "Two colours",  "Purple on one side, orange on the other: a verse or a pre-chorus." },         // E4 Purple|orange split
        { 5 * 16 + 7,  "Breathing",    "Blue that slowly breathes: a calm part that still moves." },                  // F8 Blue breathe
        { 6 * 16 + 8,  "Build-up",     "Gets brighter over the bars: the part before the chorus." },                  // G9 Build-up white
        { 0 * 16 + 0,  "Chorus red",   "The whole rig red, full: a chorus." },                                        // A1 Red
        { 3 * 16 + 0,  "Chorus hit",   "Red that pulses on the beat: a chorus that hits." },                          // D1 Red bars pulse
        { 5 * 16 + 0,  "Chase",        "Red running across the stage: a fast chorus or a solo." },                    // F1 Red chase
        { 2 * 16 + 10, "Big chorus",   "Everything on, in red: the biggest chorus." },                                // C11 Red wash + pillars
        { 4 * 16 + 1,  "Strobe peak",  "White strobe on eighths: the peak of the song, used once." },                 // E2 Strobe 1/8
        { 0 * 16 + 15, "Blinder",      "Everything white at full: one big moment." },                                 // A16 Blinder
        { 0 * 16 + 14, "Blackout",     "All dark: between songs, or the cue to black." },                             // A15 Blackout
    };
    return looks;
}

int starterSlot (int presetIndex)
{
    const auto& s = starterLooks();
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i].index == presetIndex) return (int) i;
    return -1;
}

//==============================================================================
juce::String moodName (LookMood m)
{
    switch (m)
    {
        case LookMood::Calm:   return "Calm";
        case LookMood::Colour: return "Colour";
        case LookMood::Hit:    return "Hits";
        case LookMood::Strobe: return "Strobe";
        case LookMood::All:    break;
    }
    return "All";
}

bool lookHasMood (const Show& show, const Preset& p, LookMood m)
{
    if (m == LookMood::All) return true;
    if (p.isEmpty()) return false;
    const auto tags = tagLook (show, p);
    // strobing: what tagLook calls a strobe, or a light that flashes on eighths or faster (Strobe 1/8)
    bool strobe = tags.motion == Motion::Strobe;
    for (const auto& f : show.fixtures)
        if (const auto* t = show.typeOf (f); t != nullptr && ! strobe)
            for (int i = 0; i < t->numChannels(); ++i)
            {
                const auto k = t->channels[(size_t) i];
                const int c = f.firstChannel() + i;
                if (! juce::isPositiveAndBelow (c, kChannels)) continue;
                const auto& fx = p.fx[(size_t) c];
                const bool flash = fx.shape == FxShape::Square || fx.shape == FxShape::Pulse || fx.shape == FxShape::Random;
                if (flash && fx.rate <= 0.5f && (k == ChannelKind::Dimmer || k == ChannelKind::Red || k == ChannelKind::Green
                                                 || k == ChannelKind::Blue || k == ChannelKind::White))
                    strobe = true;
            }
    switch (m)
    {
        case LookMood::Strobe: return strobe;
        case LookMood::Calm:   return ! strobe && tags.energy <= 2 && (tags.motion == Motion::Still || tags.motion == Motion::Soft);
        case LookMood::Hit:    return ! strobe && (tags.energy >= 4 || tags.motion == Motion::Pulse || tags.motion == Motion::Chase
                                                   || tags.motion == Motion::Swap || tags.motion == Motion::Build);
        case LookMood::Colour:
        {
            // colour looks: lit in colours (not only white), two or more of them, or one at a calm-to-mid level
            const bool coloured = tags.colours.size() > 0 && ! (tags.colours.size() == 1 && (tags.colours[0] == "white" || tags.colours[0] == "warm"));
            return ! strobe && coloured && (tags.colours.size() >= 2 || tags.energy <= 3);
        }
        case LookMood::All: break;
    }
    return true;
}

} // namespace sl
