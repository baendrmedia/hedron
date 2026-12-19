// Part of the show's model (Model.h): roles and factory looks as intent, brightness trims per kind of light, head positions, looks made from their recipe, the factory library.

#include "Model.h"
#include "AutoLook.h"
#include "VarRead.h"

#include <algorithm>
#include <iterator>

namespace sl
{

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

} // namespace sl
