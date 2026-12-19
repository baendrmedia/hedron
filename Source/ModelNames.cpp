// Part of the show's model (Model.h): the names (channel kinds, shapes, curves, flash parts), note speeds and fades,
// a fixture type's channels, an empty look.

#include "Model.h"
#include "AutoLook.h"
#include "VarRead.h"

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

} // namespace sl
