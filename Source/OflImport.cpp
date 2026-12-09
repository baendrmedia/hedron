#include "OflImport.h"

namespace sl::ofl
{

namespace
{
    juce::Array<juce::var> capabilitiesOf (const juce::var& channel)
    {
        juce::Array<juce::var> caps;
        if (channel.hasProperty ("capability")) caps.add (channel["capability"]);
        if (auto* arr = channel["capabilities"].getArray()) caps.addArray (*arr);
        return caps;
    }

    ChannelKind fromColour (const juce::String& colour)
    {
        const auto c = colour.toLowerCase();
        if (c == "red") return ChannelKind::Red;
        if (c == "green") return ChannelKind::Green;
        if (c == "blue") return ChannelKind::Blue;
        if (c.contains ("white")) return ChannelKind::White;     // White, Warm White, Cold White
        if (c == "amber") return ChannelKind::Amber;
        if (c == "uv") return ChannelKind::UV;
        return ChannelKind::Generic;                               // cyan, magenta, lime, indigo...
    }

    /** Hedron's meaning for a library channel: from its capabilities, the wheel it turns, then its name. */
    ChannelKind kindFor (const juce::String& name, const juce::var& channel, const juce::var& fixture, bool& shared)
    {
        juce::StringArray types;
        juce::String colour, wheel;
        for (auto& c : capabilitiesOf (channel))
        {
            const auto t = c["type"].toString();
            if (t == "NoFunction" || t.isEmpty()) continue;
            types.addIfNotAlreadyThere (t);
            if (t == "ColorIntensity" && colour.isEmpty()) colour = c["color"].toString();
            if (t.startsWith ("Wheel") && wheel.isEmpty()) wheel = c["wheel"].toString().isNotEmpty() ? c["wheel"].toString() : name;
        }
        shared = types.contains ("Intensity") && types.contains ("ShutterStrobe");

        auto has = [&types] (const char* t) { return types.contains (t); };
        if (has ("Intensity")) return ChannelKind::Dimmer;
        if (has ("ColorIntensity")) return fromColour (colour);
        if (has ("Pan")) return ChannelKind::Pan;
        if (has ("Tilt")) return ChannelKind::Tilt;
        if (has ("ShutterStrobe")) return ChannelKind::Strobe;
        if (has ("WheelSlot") || has ("WheelShake") || has ("WheelSlotRotation"))
        {
            const auto w = (wheel + " " + name).toLowerCase();
            if (w.contains ("gobo")) return ChannelKind::Gobo;
            if (w.contains ("prism")) return ChannelKind::Prism;
            if (w.contains ("colo")) return ChannelKind::ColorWheel;
            juce::ignoreUnused (fixture);
            return ChannelKind::Generic;
        }
        if (has ("Prism")) return ChannelKind::Prism;
        if (has ("Fog") || has ("FogOutput") || has ("FogType")) return ChannelKind::Haze;
        if (has ("PanTiltSpeed") || has ("Speed") || has ("EffectSpeed") || has ("EffectDuration")) return ChannelKind::Speed;
        if (has ("Effect") || has ("ColorPreset") || has ("SoundSensitivity")) return ChannelKind::Program;   // macros: 0 = DMX
        if (! types.isEmpty()) return ChannelKind::Generic;                                                    // maintenance, rotation...

        // no capabilities (e.g. a mode's own channel name): go by the name
        const auto n = name.toLowerCase();
        if (n.contains ("fine")) return n.contains ("tilt") ? ChannelKind::TiltFine : n.contains ("pan") ? ChannelKind::PanFine : ChannelKind::Generic;
        if (n.contains ("dimmer") || n.contains ("intensity")) return ChannelKind::Dimmer;
        if (n.contains ("strobe") || n.contains ("shutter")) return ChannelKind::Strobe;
        if (n == "red") return ChannelKind::Red;
        if (n == "green") return ChannelKind::Green;
        if (n == "blue") return ChannelKind::Blue;
        if (n.contains ("white")) return ChannelKind::White;
        if (n.contains ("speed")) return ChannelKind::Speed;
        if (n.contains ("pan")) return ChannelKind::Pan;
        if (n.contains ("tilt")) return ChannelKind::Tilt;
        if (n.contains ("gobo")) return ChannelKind::Gobo;
        if (n.contains ("prism")) return ChannelKind::Prism;
        if (n.contains ("colo")) return ChannelKind::ColorWheel;
        if (n.contains ("mode") || n.contains ("macro") || n.contains ("program") || n.contains ("effect")) return ChannelKind::Program;
        return ChannelKind::Generic;
    }

    FixtureShape shapeFor (const juce::var& fixture)
    {
        juce::StringArray cats;
        if (auto* arr = fixture["categories"].getArray())
            for (auto& c : *arr) cats.add (c.toString());
        if (cats.contains ("Moving Head") || cats.contains ("Scanner")) return FixtureShape::MovingHead;
        if (cats.contains ("Pixel Bar") || cats.contains ("Linear") || cats.contains ("Matrix")) return FixtureShape::Bar;
        if (cats.contains ("Strobe") || cats.contains ("Blinder")) return FixtureShape::Strobe;
        if (cats.contains ("Smoke") || cats.contains ("Hazer")) return FixtureShape::Haze;
        return FixtureShape::Par;
    }
}

std::vector<ModeInfo> modes (const juce::var& fixture)
{
    std::vector<ModeInfo> out;
    if (auto* arr = fixture["modes"].getArray())
        for (auto& m : *arr)
            out.push_back ({ m["name"].toString(), m["shortName"].toString(), m["channels"].getArray() != nullptr ? m["channels"].getArray()->size() : 0 });
    return out;
}

FixtureType toFixtureType (const juce::var& fixture, int modeIndex, const juce::String& manufacturerName, juce::StringArray* notes)
{
    FixtureType t;
    t.shape = shapeFor (fixture);
    auto* modeArr = fixture["modes"].getArray();
    if (modeArr == nullptr || ! juce::isPositiveAndBelow (modeIndex, modeArr->size())) return t;
    const auto& mode = modeArr->getReference (modeIndex);
    const auto shortName = mode["shortName"].toString().isNotEmpty() ? mode["shortName"].toString() : mode["name"].toString();
    t.name = (manufacturerName.isNotEmpty() ? manufacturerName + " " : juce::String()) + fixture["name"].toString() + " (" + shortName + ")";

    // fine channels are listed on their coarse channel ("Pan" has fineChannelAliases ["Pan fine"])
    std::map<juce::String, ChannelKind> fineOf;
    const auto available = fixture["availableChannels"];
    if (auto* obj = available.getDynamicObject())
        for (auto& p : obj->getProperties())
            if (auto* fines = p.value["fineChannelAliases"].getArray())
                for (auto& f : *fines)
                {
                    bool shared = false;
                    const auto coarse = kindFor (p.name.toString(), p.value, fixture, shared);
                    fineOf[f.toString()] = coarse == ChannelKind::Pan ? ChannelKind::PanFine
                                         : coarse == ChannelKind::Tilt ? ChannelKind::TiltFine : ChannelKind::Generic;
                }

    if (auto* chans = mode["channels"].getArray())
        for (int i = 0; i < chans->size(); ++i)
        {
            const auto& c = chans->getReference (i);
            if (c.isVoid() || c.isUndefined())   // an unused slot in this mode
            {
                t.channels.push_back (ChannelKind::Generic);
                continue;
            }
            const auto name = c.isString() ? c.toString() : c["insert"].toString();
            if (auto it = fineOf.find (name); it != fineOf.end())
            {
                t.channels.push_back (it->second);
                continue;
            }
            bool shared = false;
            const auto kind = kindFor (name, available[juce::Identifier (name.isNotEmpty() ? name : "?")], fixture, shared);
            t.channels.push_back (kind);
            if (notes != nullptr)
            {
                if (shared)
                    notes->add ("Ch " + juce::String (i + 1) + " \"" + name + "\" is dimmer and strobe in one: check which values strobe.");
                else if (kind == ChannelKind::Generic)
                    notes->add ("Ch " + juce::String (i + 1) + " \"" + name + "\" stays at 0 (Generic).");
            }
        }
    return t;
}

} // namespace sl::ofl
