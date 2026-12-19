// Part of the show's model (Model.h): song colour palettes, looks recoloured by them.

#include "Model.h"
#include "AutoLook.h"
#include "VarRead.h"

#include <algorithm>
#include <iterator>

namespace sl
{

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

} // namespace sl
