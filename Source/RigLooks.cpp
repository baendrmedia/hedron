// My looks follow the rig (read as intent, built again for other lights) and the set's rigs.
#include "Model.h"
#include "AutoLook.h"

#include <set>

namespace sl
{

namespace
{
    const ChannelKind colourKinds[] = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Amber, ChannelKind::UV };

    bool sameFx (const ChannelFx& a, const ChannelFx& b)
    {
        if (a.shape != b.shape) return false;
        if (a.shape == FxShape::None) return true;
        float dp = std::abs (a.phase - b.phase);
        dp = juce::jmin (dp, 1.0f - dp);
        return std::abs ((int) a.high - (int) b.high) <= 1 && std::abs (a.rate - b.rate) < 1.0e-4f && dp < 1.0e-3f;
    }

    /** One light of the rig, as the reading sees it. */
    struct Light
    {
        int index = -1;
        const Fixture* f = nullptr;
        const FixtureType* t = nullptr;
        FixtureRole role = FixtureRole::Front;
        char side = 'C';
        int first = 0;                               // its first channel in the frame

        int ch (ChannelKind k, int occurrence = 0) const { const int i = t->indexOfKind (k, occurrence); return i < 0 ? -1 : first + i; }
        bool has (ChannelKind k) const { return t->indexOfKind (k) >= 0; }
        /** Its channels in two looks are the same (values within 1 DMX step, the same effects). */
        bool same (const Preset& a, const Preset& b) const
        {
            for (int i = 0; i < t->numChannels(); ++i)
            {
                const auto c = (size_t) (first + i);
                if (std::abs ((int) a.values[c] - (int) b.values[c]) > 1 || ! sameFx (a.fx[c], b.fx[c])) return false;
            }
            return true;
        }
        bool dark (const Preset& p) const
        {
            for (int i = 0; i < t->numChannels(); ++i)
            {
                const auto c = (size_t) (first + i);
                if (p.values[c] != 0 || p.fx[c].shape != FxShape::None) return false;
            }
            return true;
        }
    };

    /** An effect a light has, as a look step would write it. onColour: a dimmer effect on a light without a dimmer,
        done on its colour (`colour` is the colour under it, `base` what the colour is brought down to). */
    struct Effect
    {
        ChannelKind kind = ChannelKind::Dimmer;
        ChannelFx fx;
        bool onColour = false;
        int base = -1;
        std::array<int, 4> colour {};
    };

    bool rawKind (ChannelKind k)
    {
        // values that only mean something on the type they were set on
        return k == ChannelKind::Gobo || k == ChannelKind::Prism || k == ChannelKind::Generic || k == ChannelKind::ColorWheel;
    }

    /** The name of a wheel slot with this value: the plainest one when several share it. */
    juce::String slotName (const FixtureType& t, int value)
    {
        for (auto* n : { "white", "red", "blue", "orange", "purple", "teal", "warm", "sunset" })
            if (const auto it = t.wheel.find (n); it != t.wheel.end() && it->second == value) return n;
        for (const auto& [name, v] : t.wheel)
        {
            std::array<int, 4> rgbw;
            if (v == value && lookColourRgbw (name, rgbw)) return name;
        }
        return {};
    }

    /** A colour as a look step names it: a look colour's name where it's exactly that one, else the exact colour. */
    juce::String colourWord (const std::array<int, 4>& rgbw, bool hasWhite)
    {
        for (auto* n : { "red", "orange", "white", "warm", "sunset", "blue", "teal", "purple" })
        {
            std::array<int, 4> c;
            lookColourRgbw (n, c);
            if (hasWhite ? c == rgbw : (c[3] == 0 && c[0] == rgbw[0] && c[1] == rgbw[1] && c[2] == rgbw[2])) return n;
        }
        return hexLookColour (rgbw[0], rgbw[1], rgbw[2], hasWhite ? rgbw[3] : 0);
    }

    Preset darkLook (const Preset& made)
    {
        Preset d;
        d.name = made.name;
        d.fadeMs = made.fadeMs;
        d.fadeBeats = made.fadeBeats;
        d.autoMade = made.autoMade;
        return d;
    }
}

//==============================================================================
LookReading Show::readLook (const Preset& look) const
{
    LookReading out;

    std::vector<Light> lights;
    for (size_t i = 0; i < fixtures.size(); ++i)
    {
        Light l;
        l.index = (int) i;
        l.f = &fixtures[i];
        l.t = typeOf (fixtures[i]);
        if (l.t == nullptr) continue;
        l.first = l.f->firstChannel();
        if (l.first < 0 || l.first + l.t->numChannels() > kChannels) continue;
        l.role = effectiveRole (*l.f, l.t);
        l.side = fixtureSide (*l.f);
        lights.push_back (l);
    }

    // each light's effects, as look steps would write them
    std::map<int, std::vector<Effect>> effects;
    for (const auto& l : lights)
    {
        auto& list = effects[l.index];
        bool onColour = false;
        if (! l.has (ChannelKind::Dimmer))
        {
            // a light without a dimmer: a dimmer effect (chase, pulse, strobe) is done on its colour channels, each
            // scaled to its colour; read it back as one dimmer effect when it is one
            std::vector<int> chans;
            for (auto k : colourKinds) if (const int c = l.ch (k); c >= 0) chans.push_back (c);
            const ChannelFx* ref = nullptr;
            bool uniform = true;
            for (int c : chans)
                if (const auto& fx = look.fx[(size_t) c]; fx.shape != FxShape::None)
                {
                    if (ref == nullptr) ref = &fx;
                    else if (fx.shape != ref->shape || std::abs (fx.rate - ref->rate) > 1.0e-4f || std::abs (fx.phase - ref->phase) > 1.0e-4f) uniform = false;
                }
            if (ref != nullptr && uniform)
            {
                auto valueOf = [&look] (int c) { return (int) look.values[(size_t) c]; };
                auto highOf = [&look] (int c) { return (int) look.fx[(size_t) c].high; };
                auto hasFx = [&look] (int c) { return look.fx[(size_t) c].shape != FxShape::None; };
                Effect e;
                e.kind = ChannelKind::Dimmer;
                e.onColour = true;
                e.fx = *ref;
                bool found = false;
                // the colour is the effect's top (it goes up to full), the value under it the colour brought down
                {
                    bool ok = true;
                    int top = -1;
                    for (int c : chans)
                    {
                        if (hasFx (c) && highOf (c) == 0) ok = false;
                        if (! hasFx (c) && valueOf (c) != 0) ok = false;
                        if (hasFx (c) && (top < 0 || highOf (c) > highOf (top))) top = c;
                    }
                    if (ok && top >= 0)
                    {
                        bool plain = true;
                        for (int c : chans) if (hasFx (c) && valueOf (c) != highOf (c)) plain = false;
                        int base = -1;
                        if (! plain)
                        {
                            const int guess = juce::roundToInt (valueOf (top) * 255.0f / (float) highOf (top));
                            for (int b = juce::jmax (0, guess - 2); b <= juce::jmin (255, guess + 2) && base < 0; ++b)
                            {
                                bool all = true;
                                for (int c : chans)
                                    if (hasFx (c) && juce::roundToInt (highOf (c) * b / 255.0f) != valueOf (c)) all = false;
                                if (all) base = b;
                            }
                        }
                        if (plain || base >= 0)
                        {
                            e.fx.high = 255;
                            e.base = plain ? -1 : base;
                            found = true;
                        }
                    }
                }
                // or: the colour is the value, the effect's top the colour scaled
                if (! found)
                {
                    bool ok = true;
                    int top = -1;
                    for (int c : chans)
                    {
                        if (hasFx (c) != (valueOf (c) != 0)) ok = false;
                        if (hasFx (c) && (top < 0 || valueOf (c) > valueOf (top))) top = c;
                    }
                    if (ok && top >= 0)
                    {
                        const int guess = juce::roundToInt (highOf (top) * 255.0f / (float) valueOf (top));
                        for (int h = juce::jmax (0, guess - 2); h <= juce::jmin (255, guess + 2) && ! found; ++h)
                        {
                            bool all = true;
                            for (int c : chans)
                                if (hasFx (c) && juce::roundToInt (valueOf (c) * h / 255.0f) != highOf (c)) all = false;
                            if (all) { e.fx.high = (uint8_t) h; e.base = -1; found = true; }
                        }
                    }
                }
                if (found)
                {
                    // the colour under the effect, as R, G, B, W
                    const ChannelKind rgbwKinds[] = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White };
                    for (size_t i = 0; i < 4; ++i)
                        if (const int c = l.ch (rgbwKinds[i]); c >= 0)
                            e.colour[i] = e.base >= 0 || (e.fx.high == 255 && hasFx (c)) ? (hasFx (c) ? highOf (c) : 0) : valueOf (c);
                    list.push_back (e);
                    onColour = true;
                }
            }
        }
        for (int i = 0; i < l.t->numChannels(); ++i)
        {
            const auto& fx = look.fx[(size_t) (l.first + i)];
            if (fx.shape == FxShape::None) continue;
            const auto k = l.t->channels[(size_t) i];
            if (onColour && isColourKind (k)) continue;
            if (l.t->indexOfKind (k) != i) continue;   // a second channel of a kind: can't be named (the check says so)
            Effect e;
            e.kind = k;
            e.fx = fx;
            list.push_back (e);
        }
    }

    // chases: an effect whose phases follow the lights' places across the stage runs across any rig
    std::map<ChannelKind, int> spreadOf;   // -1: the phases as they are
    {
        std::array<std::vector<float>, 4> stage;
        for (int s = 0; s < 4; ++s) stage[(size_t) s] = stagePhases (s);
        std::map<ChannelKind, std::vector<std::pair<int, float>>> byKind;
        for (const auto& [fi, list] : effects)
            for (const auto& e : list) byKind[e.kind].push_back ({ fi, e.fx.phase });
        for (const auto& [kind, phases] : byKind)
        {
            int spread = -1;
            const bool allSame = std::all_of (phases.begin(), phases.end(), [&phases] (const auto& p) { return std::abs (p.second - phases.front().second) < 1.0e-4f; });
            if (! allSame)
                for (int s = 0; s < 4 && spread < 0; ++s)
                    if (std::all_of (phases.begin(), phases.end(), [&] (const auto& p)
                    {
                        float d = std::abs (p.second - stage[(size_t) s][(size_t) p.first]);
                        return juce::jmin (d, 1.0f - d) < 1.0e-3f;
                    }))
                        spread = s;
            spreadOf[kind] = spread;
        }
    }

    LookSpec spec;
    spec.name = look.name;
    spec.fadeBeats = look.fadeBeats;
    auto render = [this, &spec] { return renderSpec (spec); };
    Preset now = render();

    // the steps for one light, on top of what the steps before give it
    auto stepsFor = [&] (const Light& l, FixtureRole role, char side, const juce::String& lightName = {}, const juce::String& groupName = {})
    {
        auto add = [&] (LookOp op)
        {
            op.role = role; op.side = side; op.light = lightName; op.group = groupName;
            spec.ops.push_back (op);
            return spec.ops.size() - 1;
        };
        const auto& list = effects[l.index];
        const Effect* dimOnColour = nullptr;
        for (const auto& e : list) if (e.onColour) dimOnColour = &e;
        auto value = [&look] (int c) { return c >= 0 ? (int) look.values[(size_t) c] : 0; };

        const bool hasDim = l.has (ChannelKind::Dimmer), hasWheel = l.has (ChannelKind::ColorWheel);
        const bool hasColour = l.has (ChannelKind::Red) || l.has (ChannelKind::Green) || l.has (ChannelKind::Blue) || l.has (ChannelKind::White);
        // a dimmer that moves (a chase, a pulse from dark): the colour at full, the effect brings the dimmer down to
        // where it is, so a light without a dimmer elsewhere gets the same movement on its colour (not a dark colour)
        const bool dimmerMoves = hasDim && std::any_of (list.begin(), list.end(), [] (const Effect& e) { return e.kind == ChannelKind::Dimmer && ! e.onColour; });
        if (hasDim || hasWheel || hasColour)
        {
            LookOp c;
            c.type = LookOp::Type::Colour;
            c.level = hasDim && ! dimmerMoves ? value (l.ch (ChannelKind::Dimmer)) : 255;
            if (hasWheel)
            {
                const auto name = slotName (*l.t, value (l.ch (ChannelKind::ColorWheel)));
                c.colour = name.isNotEmpty() ? name : juce::String ("white");
            }
            else if (hasColour)
            {
                std::array<int, 4> rgbw { value (l.ch (ChannelKind::Red)), value (l.ch (ChannelKind::Green)), value (l.ch (ChannelKind::Blue)),
                                          value (l.ch (ChannelKind::White)) };
                if (dimOnColour != nullptr) rgbw = dimOnColour->colour;
                c.colour = colourWord (rgbw, l.has (ChannelKind::White));
            }
            else
                c.colour = "white";
            add (c);
        }
        std::vector<std::pair<size_t, ChannelKind>> fxSteps;
        for (const auto& e : list)
        {
            LookOp x;
            x.type = LookOp::Type::Fx;
            x.kind = e.kind;
            x.shape = e.fx.shape;
            x.high = e.fx.high;
            x.rate = e.fx.rate;
            const int spread = spreadOf.count (e.kind) ? spreadOf[e.kind] : -1;
            x.stagePhase = spread >= 0;
            x.spread = juce::jmax (0, spread);
            x.phase = x.stagePhase ? 0.0f : e.fx.phase;
            x.base = e.onColour ? e.base : e.kind == ChannelKind::Dimmer && hasDim ? value (l.ch (ChannelKind::Dimmer)) : -1;
            if (rawKind (e.kind)) x.forType = l.t->name;
            fxSteps.push_back ({ add (x), e.kind });
        }
        // the value under each effect, where the steps don't give it already
        auto got = render();
        for (const auto& [at, kind] : fxSteps)
        {
            if (spec.ops[at].base >= 0 || (spec.ops[at].kind == ChannelKind::Dimmer && ! hasDim)) continue;
            const int c = l.ch (kind);
            if (c >= 0 && std::abs ((int) got.values[(size_t) c] - value (c)) > 1) spec.ops[at].base = value (c);
        }
        got = render();
        // a moving head standing still where it was aimed for a head position: the position by name, so the look
        // follows when the heads are aimed again (another room) and lands on the other heads' own aims
        if (l.has (ChannelKind::Pan) && l.has (ChannelKind::Tilt))
        {
            const int pc = l.ch (ChannelKind::Pan), tc = l.ch (ChannelKind::Tilt);
            const bool still = look.fx[(size_t) pc].shape == FxShape::None && look.fx[(size_t) tc].shape == FxShape::None;
            if (still && (std::abs ((int) got.values[(size_t) pc] - value (pc)) > 1 || std::abs ((int) got.values[(size_t) tc] - value (tc)) > 1))
                for (const auto& name : headPositions)
                {
                    const auto it = l.f->aims.find (name);
                    if (it == l.f->aims.end() || std::abs (it->second.pan - value (pc)) > 1 || std::abs (it->second.tilt - value (tc)) > 1) continue;
                    LookOp at;
                    at.type = LookOp::Type::Position;
                    at.colour = name;
                    add (at);
                    got = render();
                    break;
                }
        }
        // every other channel that isn't right yet: its value (the first channel of each kind)
        for (int i = 0; i < l.t->numChannels(); ++i)
        {
            const auto k = l.t->channels[(size_t) i];
            if (l.t->indexOfKind (k) != i) continue;
            const int c = l.first + i;
            if (std::abs ((int) got.values[(size_t) c] - value (c)) <= 1) continue;
            if (k == ChannelKind::Dimmer && ! hasDim) continue;
            LookOp v;
            v.type = LookOp::Type::Set;
            v.kind = k;
            v.value = value (c);
            if (rawKind (k)) v.forType = l.t->name;
            add (v);
        }
    };

    // by kind and side: one light of each says it for all of them
    for (auto role : { FixtureRole::Front, FixtureRole::Back, FixtureRole::Bar, FixtureRole::Centre, FixtureRole::Head })
        for (char side : { 'L', 'R', 'C' })
        {
            std::vector<const Light*> group;
            for (const auto& l : lights) if (l.role == role && l.side == side) group.push_back (&l);
            if (group.empty()) continue;
            if (std::all_of (group.begin(), group.end(), [&] (const Light* l) { return l->same (now, look); })) continue;
            const Light* rep = group.front();
            for (const auto* l : group) if (! l->dark (look)) { rep = l; break; }
            stepsFor (*rep, role, side);
            now = render();
        }

    // what kinds and sides can't say: one of the band's groups whose lights all differ from the rest the same way (its
    // steps by the group's name, so they land on its lights on any rig), then each light that's still off by its name
    for (int g = 0; g < (int) groups.size(); ++g)
    {
        const auto members = groupLights (g);
        if (members.size() < 2) continue;   // (one light: by its name, below)
        std::vector<const Light*> in;
        for (int m : members) for (const auto& l : lights) if (l.index == m) in.push_back (&l);
        if (in.size() != members.size()) continue;
        if (! std::all_of (in.begin(), in.end(), [&] (const Light* l) { return ! l->same (now, look); })) continue;
        const size_t before = spec.ops.size();
        stepsFor (*in.front(), in.front()->role, in.front()->side, {}, groups[(size_t) g].name);
        now = render();
        if (! std::all_of (in.begin(), in.end(), [&] (const Light* l) { return l->same (now, look); }))
        {
            spec.ops.resize (before);
            now = render();
        }
    }
    for (const auto& l : lights)
    {
        if (l.same (now, look)) continue;
        stepsFor (l, l.role, l.side, l.f->name);
        now = render();
    }

    // still off: why
    juce::StringArray reasons;
    for (const auto& l : lights)
    {
        if (l.same (now, look)) continue;
        // a light whose type has a kind of channel more than once (a pixel bar's segments): only the first one of each
        // kind can be named; two lights of one name can't be told apart
        bool twice = false;
        for (int i = 0; i < l.t->numChannels() && ! twice; ++i)
        {
            const auto k = l.t->channels[(size_t) i];
            const auto c = (size_t) (l.first + i);
            if (l.t->indexOfKind (k) != i && (std::abs ((int) now.values[c] - (int) look.values[c]) > 1 || ! sameFx (now.fx[c], look.fx[c])))
                twice = true;
        }
        const bool sameName = std::count_if (lights.begin(), lights.end(), [&l] (const Light& o) { return o.f->name == l.f->name; }) > 1;
        reasons.addIfNotAlreadyThere (l.f->name + (twice ? " has channels only that light knows"
                                                         : sameName ? " shares its name with another light" : " comes out different"));
    }

    out.ops = spec.ops;
    bool exact = true;
    for (const auto& l : lights) exact = exact && l.same (now, look);
    out.exact = exact;
    if (! exact)
        out.reason = reasons.isEmpty() ? juce::String ("it comes out different") : reasons[0] + (reasons.size() > 1 ? ", and more" : "");
    return out;
}

//==============================================================================
HandLook* Show::handLook (int presetIndex)
{
    for (auto& h : handLooks) if (h.spec.index == presetIndex) return &h;
    return nullptr;
}

const HandLook* Show::handLook (int presetIndex) const
{
    for (const auto& h : handLooks) if (h.spec.index == presetIndex) return &h;
    return nullptr;
}

juce::String Show::rigKey() const
{
    juce::String text;
    for (const auto& f : fixtures)
    {
        const auto* t = typeOf (f);
        if (t != nullptr)
        {
            text << t->name << ":" << t->channelListString();
            for (const auto& [name, v] : t->wheel) text << "," << name << "=" << v;
        }
        text << "@" << f.universe << "/" << f.address << " " << juce::roundToInt (f.x * 1000.0f) << " " << roleName (effectiveRole (f, t)) << ";";
    }
    return juce::String::toHexString (text.hashCode64());
}

void Show::readHandLooks()
{
    // slots that were cleared forget their looks (not one Hedron left dark itself: a look without a name, made for
    // another rig, on a rig with nothing it can light)
    handLooks.erase (std::remove_if (handLooks.begin(), handLooks.end(), [this] (const HandLook& h)
    {
        if (! isUserPreset (h.spec.index) || ! juce::isPositiveAndBelow (h.spec.index, (int) presets.size())) return true;
        const auto& p = presets[(size_t) h.spec.index];
        return p.isEmpty() && ! (h.hasShown && samePreset (p, h.shown));
    }), handLooks.end());

    juce::String key;   // (worked out once, when something is read)
    for (int i = kNumPresets; i < kAllPresets && i < (int) presets.size(); ++i)
    {
        const auto& p = presets[(size_t) i];
        if (p.isEmpty()) continue;
        auto* h = handLook (i);
        if (h != nullptr && h->hasShown && samePreset (p, h->shown)) continue;

        // new, or changed by hand: read (again) on the rig in use
        HandLook fresh;
        fresh.readAgain = true;   // (read just now)
        if (h != nullptr) fresh.keep = h->keep;
        const auto r = readLook (p);
        fresh.spec.index = i;
        fresh.spec.name = p.name;
        fresh.spec.fadeBeats = p.fadeBeats;
        fresh.spec.ops = r.ops;
        fresh.follows = r.exact;
        fresh.reason = r.exact ? juce::String() : r.reason;
        fresh.rig = rigName();
        if (key.isEmpty()) key = rigKey();
        fresh.rigKey = key;
        fresh.made = p;
        fresh.shown = p;
        fresh.hasShown = true;
        if (h != nullptr) *h = std::move (fresh);
        else handLooks.push_back (std::move (fresh));
    }

    // a look that didn't follow, on the rig it was made on with its lights as they were: read once more, as a set from
    // before steps for single lights and groups said why not (it follows now if those can say it)
    for (auto& h : handLooks)
    {
        if (h.follows || h.keep || h.readAgain || h.rig != rigName()) continue;
        if (key.isEmpty()) key = rigKey();
        if (h.rigKey != key) continue;
        h.readAgain = true;
        const auto r = readLook (h.made);
        if (! r.exact) continue;
        h.spec.ops = r.ops;
        h.follows = true;
        h.reason.clear();
    }
}

Preset Show::renderHandLook (const HandLook& h) const
{
    std::set<FixtureRole> has;
    for (const auto& f : fixtures) has.insert (effectiveRole (f, typeOf (f)));
    // steps for lights this rig doesn't have land on the nearest ones it has (no bars: the front lights), but not
    // over steps the look has for those lights themselves (front red, bars blue: the front lights stay red)
    LookSpec spec = h.spec;
    std::set<int> ownSteps;   // the lights the look lights with steps of their own (a light it leaves dark can take
                              // the light of lights this rig doesn't have: fronts off, bars red, no bars: red fronts)
    {
        LookSpec own = h.spec;
        own.ops.erase (std::remove_if (own.ops.begin(), own.ops.end(), [&has] (const LookOp& o)
        {
            return o.light.isEmpty() && o.group.isEmpty() && ! has.count (o.role);   // (a light's or a group's: by name)
        }), own.ops.end());
        const auto p = renderSpec (own);
        for (size_t i = 0; i < fixtures.size(); ++i)
        {
            const auto* t = typeOf (fixtures[i]);
            const int first = fixtures[i].firstChannel();
            if (t == nullptr || first < 0 || first + t->numChannels() > kChannels) continue;
            bool moves = false, hasDim = false, dimOn = false, hasColour = false, colour = false;
            for (int c = 0; c < t->numChannels(); ++c)
            {
                const auto k = t->channels[(size_t) c];
                const auto v = p.values[(size_t) (first + c)];
                moves = moves || p.fx[(size_t) (first + c)].shape != FxShape::None;
                if (k == ChannelKind::Dimmer) { hasDim = true; dimOn = dimOn || v > 0; }
                if (isColourKind (k) || k == ChannelKind::ColorWheel) { hasColour = true; colour = colour || v > 0 || k == ChannelKind::ColorWheel; }
            }
            if (moves || (hasDim && dimOn && (colour || ! hasColour)) || (! hasDim && hasColour && colour)) ownSteps.insert ((int) i);
        }
    }
    spec.ops.erase (std::remove_if (spec.ops.begin(), spec.ops.end(), [&] (const LookOp& op)
    {
        if (has.count (op.role) || op.light.isNotEmpty() || op.group.isNotEmpty()) return false;
        const auto landed = fixturesFor (op.role, op.side);
        return std::any_of (landed.begin(), landed.end(), [&ownSteps] (int i) { return ownSteps.count (i) > 0; });
    }), spec.ops.end());
    auto p = renderSpec (spec);
    juce::String name = h.made.name;
    // a look for moving heads on a rig without any: on the lights that stand in for them (as the factory looks)
    const bool forHeads = std::any_of (spec.ops.begin(), spec.ops.end(), [] (const LookOp& op) { return op.role == FixtureRole::Head && op.light.isEmpty() && op.group.isEmpty(); });
    if (forHeads && ! has.count (FixtureRole::Head) && ! lightsSomething (*this, p))
        for (auto standIn : headStandIns())
        {
            if (! has.count (standIn)) continue;
            LookSpec moved = spec;
            for (auto& op : moved.ops) if (op.role == FixtureRole::Head && op.light.isEmpty() && op.group.isEmpty()) op.role = standIn;
            auto q = renderSpec (moved);
            if (! lightsSomething (*this, q)) continue;
            p = q;
            if (const auto renamed = nameForStandIn (name, standIn); renamed.isNotEmpty()) name = renamed;
            break;
        }
    p.name = name;
    p.fadeMs = h.made.fadeMs;
    p.fadeBeats = h.made.fadeBeats;
    p.autoMade = h.made.autoMade;
    return p;
}

void Show::rebuildHandLooks()
{
    if (handLooks.empty()) return;
    const auto key = rigKey();
    const auto& here = rigName();
    for (auto& h : handLooks)
    {
        const int i = h.spec.index;
        if (! juce::isPositiveAndBelow (i, (int) presets.size())) continue;
        Preset p;
        const bool aims = std::any_of (h.spec.ops.begin(), h.spec.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Position; });
        if (h.keep || ! h.follows)
            // as made on its own rig; elsewhere what was read of it, or dark when nothing could be
            p = h.rig == here ? h.made : h.spec.ops.empty() ? darkLook (h.made) : renderHandLook (h);
        else if (h.rigKey == key && aims)
        {
            // it aims at head positions: where the heads are aimed now (they may have been aimed again)
            p = renderHandLook (h);
            h.made = p;
        }
        else
            p = h.rigKey == key ? h.made : renderHandLook (h);
        presets[(size_t) i] = p;
        h.shown = p;
        h.hasShown = true;
    }
}

void Show::clearLook (int presetIndex)
{
    if (! juce::isPositiveAndBelow (presetIndex, (int) presets.size())) return;
    presets[(size_t) presetIndex].clear();
    handLooks.erase (std::remove_if (handLooks.begin(), handLooks.end(), [presetIndex] (const HandLook& h) { return h.spec.index == presetIndex; }),
                     handLooks.end());
}

void Show::setKeepAsMade (int presetIndex, bool keep)
{
    readHandLooks();
    if (auto* h = handLook (presetIndex); h != nullptr && h->keep != keep)
    {
        h->keep = keep;
        rebuildHandLooks();
    }
}

std::vector<Show::ForeignLook> Show::looksMadeElsewhere() const
{
    std::vector<ForeignLook> list;
    for (const auto& h : handLooks)
        if ((h.keep || ! h.follows) && h.rig != rigName() && juce::isPositiveAndBelow (h.spec.index, (int) presets.size()))
            list.push_back ({ h.spec.index, h.made.name, h.rig, h.spec.ops.empty() || ! lightsSomething (*this, presets[(size_t) h.spec.index]) });
    std::sort (list.begin(), list.end(), [] (const ForeignLook& a, const ForeignLook& b) { return a.index < b.index; });
    return list;
}

//==============================================================================
int Show::rigIndex (const juce::String& name) const
{
    for (size_t i = 0; i < rigs.size(); ++i) if (rigs[i].name == name) return (int) i;
    return -1;
}

juce::String Show::freeRigName (const juce::String& wanted) const
{
    const auto base = wanted.trim().isEmpty() ? juce::String ("New rig") : wanted.trim();
    auto name = base;
    for (int n = 2; rigIndex (name) >= 0; ++n) name = base + " " + juce::String (n);
    return name;
}

bool Show::useRig (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) rigs.size()) || index == activeRig) return false;
    readHandLooks();   // (a change to a look that wasn't read yet is read on the rig it was made on)
    readHandPads();    // (the same for a pad's lights)
    syncTravelling();  // (the band's own gear, as it is here, on every rig)
    activeRig = juce::jlimit (0, (int) rigs.size() - 1, activeRig);
    auto& was = rigs[(size_t) activeRig];
    was.types = types;
    was.fixtures = fixtures;
    const auto oldName = was.name;
    const auto oldTypes = types;
    const auto oldFixtures = fixtures;

    activeRig = index;
    types = rigs[(size_t) index].types;
    fixtures = rigs[(size_t) index].fixtures;
    if (types.empty()) types = builtinTypes();
    rigs[(size_t) index].types.clear();      // (the live copies are the ones in use)
    rigs[(size_t) index].fixtures.clear();
    const auto& newName = rigs[(size_t) index].name;

    // pads set up by hand: where their lights were set by hand, they're kept for when that rig plays again; on this
    // rig they get the lights set here by hand, else placeHandPads (in rebuildFactoryLooks) works them out
    for (auto& fl : flashes)
    {
        if (fl.isEmpty() || ! fl.selectors.empty()) continue;
        if (fl.handRigs.count (oldName) > 0) fl.rigFixtures[oldName] = fl.fixtures;
        else fl.rigFixtures.erase (oldName);
        if (const auto it = fl.rigFixtures.find (newName); it != fl.rigFixtures.end() && fl.handRigs.count (newName) > 0)
        {
            fl.fixtures = it->second;
            fl.fixtures.erase (std::remove_if (fl.fixtures.begin(), fl.fixtures.end(), [this] (int f) { return ! juce::isPositiveAndBelow (f, (int) fixtures.size()); }),
                               fl.fixtures.end());
        }
        fl.rigFixtures.erase (newName);
        fl.placed = fl.fixtures;
        fl.placedKnown = true;
    }
    rebuildFactoryLooks();
    return true;
}

int Show::addRig (const juce::String& name, bool copyOfThisOne)
{
    Rig r;
    r.name = freeRigName (name);
    if (copyOfThisOne)
    {
        r.types = types;
        r.fixtures = fixtures;
        // (the hand-set pads find the same lights there by name)
    }
    else
        r.types = builtinTypes();
    rigs.push_back (std::move (r));
    return (int) rigs.size() - 1;
}

bool Show::renameRig (int index, const juce::String& wanted)
{
    const auto name = wanted.trim();
    if (! juce::isPositiveAndBelow (index, (int) rigs.size()) || name.isEmpty()) return false;
    const auto old = rigs[(size_t) index].name;
    if (name == old) return true;
    if (rigIndex (name) >= 0) return false;
    rigs[(size_t) index].name = name;
    for (auto& fl : flashes)
        if (const auto it = fl.rigFixtures.find (old); it != fl.rigFixtures.end())
        {
            auto list = it->second;
            fl.rigFixtures.erase (it);
            fl.rigFixtures[name] = list;
        }
    for (auto& fl : flashes)
        if (fl.handRigs.erase (old) > 0) fl.handRigs.insert (name);
    for (auto& h : handLooks) if (h.rig == old) h.rig = name;
    for (auto& g : groups)
        if (const auto it = g.lights.find (old); it != g.lights.end())
        {
            auto list = it->second;
            g.lights.erase (it);
            g.lights[name] = list;
        }
    return true;
}

bool Show::removeRig (int index)
{
    if (rigs.size() <= 1 || ! juce::isPositiveAndBelow (index, (int) rigs.size())) return false;
    if (index == activeRig) useRig (index == 0 ? 1 : 0);
    const auto name = rigs[(size_t) index].name;
    rigs.erase (rigs.begin() + index);
    if (activeRig > index) --activeRig;
    for (auto& fl : flashes) { fl.rigFixtures.erase (name); fl.handRigs.erase (name); }
    for (auto& g : groups)
    {
        // (what it held there is forgotten; a group set up only there keeps it, for the same lights by name)
        if (g.lights.size() > 1) g.lights.erase (name);
    }
    return true;
}

Show Show::withRigInUseOnly() const
{
    Show s = *this;
    s.rigs = { Rig { rigName(), {}, {} } };
    s.activeRig = 0;
    // the groups as they are here (alone, set up on this rig)
    for (int g = 0; g < (int) s.groups.size(); ++g)
    {
        const auto here = groupLights (g);
        s.groups[(size_t) g].lights.clear();
        s.setGroupLights (g, here);
    }
    for (auto& fl : s.flashes)
    {
        // alone, the lights it has here are its own
        fl.rigFixtures.clear();
        fl.handRigs.clear();
        fl.home.clear();
        fl.homeAll = false;
        fl.placedKnown = false;
    }
    s.readHandPads();
    return s;
}

//==============================================================================
// Pads set up by hand follow the rig

void Show::readHandPads()
{
    for (auto& fl : flashes)
    {
        // a pad that lights a group: its lights changed by hand end that (it's set by hand from now on)
        if (fl.group.isNotEmpty())
        {
            if (fl.isEmpty() || ! fl.placedKnown || fl.fixtures == fl.placed) continue;
            fl.group.clear();
            fl.home.clear(); fl.homeAll = false; fl.handRigs.clear(); fl.rigFixtures.clear(); fl.placedKnown = false;
        }
        if (fl.isEmpty() || ! fl.selectors.empty())
        {
            if (fl.isEmpty()) { fl.home.clear(); fl.homeAll = false; fl.handRigs.clear(); fl.rigFixtures.clear(); fl.placedKnown = false; }
            continue;
        }
        const bool fresh = ! fl.placedKnown && fl.home.empty() && fl.handRigs.empty();   // a set from before rigs, a new pad
        if (fl.placedKnown && fl.fixtures == fl.placed) continue;
        if (! fl.placedKnown && ! fresh) { fl.placed = fl.fixtures; fl.placedKnown = true; continue; }
        // set by hand on this rig (just now, or before there were rigs): these are its own lights here
        fl.handRigs.insert (rigName());
        fl.rigFixtures.erase (rigName());
        fl.home.clear();
        for (int f : fl.fixtures)
            if (juce::isPositiveAndBelow (f, (int) fixtures.size()))
            {
                const auto& fx = fixtures[(size_t) f];
                fl.home.push_back ({ fx.name, effectiveRole (fx, typeOf (fx)), fixtureSide (fx) });
            }
        std::vector<int> every;
        for (int i = 0; i < (int) fixtures.size(); ++i) every.push_back (i);
        auto mine = fl.fixtures;
        std::sort (mine.begin(), mine.end());
        mine.erase (std::unique (mine.begin(), mine.end()), mine.end());
        fl.homeAll = ! every.empty() && mine == every;
        fl.placed = fl.fixtures;
        fl.placedKnown = true;
    }
}

std::vector<int> Show::padLightsHere (const Flash& fl) const
{
    std::vector<int> out;
    if (fl.homeAll)
    {
        for (int i = 0; i < (int) fixtures.size(); ++i) out.push_back (i);
        return out;
    }
    for (const auto& pl : fl.home)
    {
        std::vector<int> here;
        for (int i = 0; i < (int) fixtures.size(); ++i)
            if (pl.name.isNotEmpty() && fixtures[(size_t) i].name == pl.name) { here.push_back (i); break; }
        if (here.empty()) here = fixturesFor (pl.role, pl.side);
        if (here.empty() && pl.role == FixtureRole::Head)
            for (auto standIn : headStandIns())
                if (here = fixturesFor (standIn, pl.side); ! here.empty()) break;
        for (int i : here) if (std::find (out.begin(), out.end(), i) == out.end()) out.push_back (i);
    }
    std::sort (out.begin(), out.end());
    return out;
}

void Show::placeGroupPads()
{
    for (auto& fl : flashes)
    {
        if (fl.isEmpty() || fl.group.isEmpty()) continue;
        fl.fixtures = groupLights (fl.group);
        fl.placed = fl.fixtures;
        fl.placedKnown = true;
    }
}

void Show::placeHandPads()
{
    placeGroupPads();
    for (auto& fl : flashes)
    {
        if (fl.isEmpty() || ! fl.selectors.empty() || fl.group.isNotEmpty() || fl.handRigs.count (rigName()) > 0) continue;
        if (fl.home.empty() && ! fl.homeAll) continue;   // nothing known about its lights: left as it is
        fl.fixtures = padLightsHere (fl);
        fl.placed = fl.fixtures;
        fl.placedKnown = true;
    }
}

//==============================================================================
// Groups of lights

namespace
{
    const FixtureRole kGroupRoles[] = { FixtureRole::Front, FixtureRole::Back, FixtureRole::Bar, FixtureRole::Head, FixtureRole::Centre };
}

std::vector<int> Show::stageOrder (std::vector<int> lights) const
{
    std::stable_sort (lights.begin(), lights.end(), [this] (int a, int b)
    {
        const float xa = juce::isPositiveAndBelow (a, (int) fixtures.size()) ? fixtures[(size_t) a].x : 0.0f;
        const float xb = juce::isPositiveAndBelow (b, (int) fixtures.size()) ? fixtures[(size_t) b].x : 0.0f;
        return xa < xb;
    });
    return lights;
}

std::vector<AutoGroup> Show::autoGroups() const
{
    std::vector<AutoGroup> list;
    std::vector<int> all;
    for (int i = 0; i < (int) fixtures.size(); ++i) all.push_back (i);
    if (! all.empty()) list.push_back ({ "All", stageOrder (all) });
    for (auto role : kGroupRoles)
    {
        std::vector<int> any, left, right;
        for (int i = 0; i < (int) fixtures.size(); ++i)
        {
            const auto& f = fixtures[(size_t) i];
            if (effectiveRole (f, typeOf (f)) != role) continue;
            any.push_back (i);
            const char side = fixtureSide (f);
            if (side == 'L') left.push_back (i);
            if (side == 'R') right.push_back (i);
        }
        if (any.empty()) continue;
        const auto word = roleWord (role);
        list.push_back ({ word, stageOrder (any) });
        if (role == FixtureRole::Centre) continue;
        if (! left.empty()) list.push_back ({ word + " L", stageOrder (left) });
        if (! right.empty()) list.push_back ({ word + " R", stageOrder (right) });
    }
    return list;
}

bool Show::isAutoGroupName (const juce::String& name)
{
    const auto n = name.trim();
    if (n.equalsIgnoreCase ("All")) return true;
    for (auto role : kGroupRoles)
    {
        const auto word = roleWord (role);
        if (n.equalsIgnoreCase (word) || n.equalsIgnoreCase (word + " L") || n.equalsIgnoreCase (word + " R")) return true;
    }
    return false;
}

int Show::groupIndex (const juce::String& name) const
{
    for (size_t i = 0; i < groups.size(); ++i) if (groups[i].name.equalsIgnoreCase (name.trim())) return (int) i;
    return -1;
}

juce::String Show::freeGroupName (const juce::String& wanted) const
{
    const auto base = wanted.trim().isEmpty() ? juce::String ("Group") : wanted.trim();
    auto name = base;
    for (int n = 2; groupIndex (name) >= 0 || isAutoGroupName (name); ++n) name = base + " " + juce::String (n);
    return name;
}

std::vector<int> Show::groupLights (int group) const
{
    std::vector<int> lights;
    if (! juce::isPositiveAndBelow (group, (int) groups.size())) return lights;
    const auto& g = groups[(size_t) group];
    // set up on this rig, else as the first rig it was set up on (in the set's order) lists them
    const juce::StringArray* names = nullptr;
    if (const auto it = g.lights.find (rigName()); it != g.lights.end()) names = &it->second;
    for (size_t r = 0; names == nullptr && r < rigs.size(); ++r)
        if (const auto it = g.lights.find (rigs[r].name); it != g.lights.end()) names = &it->second;
    if (names == nullptr && ! g.lights.empty()) names = &g.lights.begin()->second;   // (a rig that's gone)
    if (names == nullptr) return lights;
    for (const auto& n : *names)
        for (int i = 0; i < (int) fixtures.size(); ++i)
            if (fixtures[(size_t) i].name == n && std::find (lights.begin(), lights.end(), i) == lights.end()) lights.push_back (i);
    return lights;
}

std::vector<int> Show::groupLights (const juce::String& name) const
{
    if (const int g = groupIndex (name); g >= 0) return groupLights (g);
    for (const auto& a : autoGroups()) if (a.name.equalsIgnoreCase (name.trim())) return a.lights;
    return {};
}

int Show::addGroup (const juce::String& name, const std::vector<int>& lights)
{
    const auto n = name.trim();
    if (n.isEmpty() || groupIndex (n) >= 0 || isAutoGroupName (n)) return -1;
    LightGroup g;
    g.name = n;
    groups.push_back (std::move (g));
    setGroupLights ((int) groups.size() - 1, lights);
    return (int) groups.size() - 1;
}

bool Show::renameGroup (int group, const juce::String& name)
{
    const auto n = name.trim();
    if (! juce::isPositiveAndBelow (group, (int) groups.size()) || n.isEmpty() || isAutoGroupName (n)) return false;
    if (const int other = groupIndex (n); other >= 0 && other != group) return false;
    const auto old = groups[(size_t) group].name;
    groups[(size_t) group].name = n;
    // the pads and look steps that use it go by its new name
    for (auto& fl : flashes) if (fl.group == old) fl.group = n;
    for (auto& h : handLooks) for (auto& op : h.spec.ops) if (op.group == old) op.group = n;
    for (auto& spec : lookSpecs) for (auto& op : spec.ops) if (op.group == old) op.group = n;
    return true;
}

void Show::removeGroup (int group)
{
    if (! juce::isPositiveAndBelow (group, (int) groups.size())) return;
    const auto name = groups[(size_t) group].name;
    groups.erase (groups.begin() + group);
    // its pads keep the lights they have, set by hand from now on (read as that on this rig)
    for (auto& fl : flashes)
        if (fl.group == name)
        {
            fl.group.clear();
            fl.home.clear(); fl.homeAll = false; fl.handRigs.clear(); fl.rigFixtures.clear(); fl.placedKnown = false;
        }
    readHandPads();
}

void Show::setGroupLights (int group, const std::vector<int>& lights)
{
    if (! juce::isPositiveAndBelow (group, (int) groups.size())) return;
    juce::StringArray names;
    for (int i : lights)
        if (juce::isPositiveAndBelow (i, (int) fixtures.size())) names.addIfNotAlreadyThere (fixtures[(size_t) i].name);
    groups[(size_t) group].lights[rigName()] = names;
    placeGroupPads();   // (its pads light what it holds now)
}

void Show::moveGroup (int group, int to)
{
    if (! juce::isPositiveAndBelow (group, (int) groups.size())) return;
    to = juce::jlimit (0, (int) groups.size() - 1, to);
    if (to == group) return;
    auto g = groups[(size_t) group];
    groups.erase (groups.begin() + group);
    groups.insert (groups.begin() + to, std::move (g));
}

juce::StringArray Show::groupsOf (int fixture) const
{
    juce::StringArray names;
    for (const auto& a : autoGroups())
        if (a.name != "All" && std::find (a.lights.begin(), a.lights.end(), fixture) != a.lights.end()) names.add (a.name);
    for (int g = 0; g < (int) groups.size(); ++g)
    {
        const auto in = groupLights (g);
        if (std::find (in.begin(), in.end(), fixture) != in.end()) names.add (groups[(size_t) g].name);
    }
    return names;
}

void Show::renameFixture (int fixture, const juce::String& name)
{
    // (as given: the old interface renames with every key typed)
    if (! juce::isPositiveAndBelow (fixture, (int) fixtures.size())) return;
    const auto old = fixtures[(size_t) fixture].name;
    if (old == name) return;
    bool shared = false;   // another light here has the old name: the groups keep that one
    for (int i = 0; i < (int) fixtures.size(); ++i) shared = shared || (i != fixture && fixtures[(size_t) i].name == old);
    // the groups it's in here: set up here from now on, with its new name where the old one was
    std::vector<int> in;
    for (int g = 0; g < (int) groups.size(); ++g)
    {
        const auto lights = groupLights (g);
        if (std::find (lights.begin(), lights.end(), fixture) != lights.end()) in.push_back (g);
    }
    for (int g : in)
    {
        if (groups[(size_t) g].lights.count (rigName()) == 0) setGroupLights (g, groupLights (g));
        auto& names = groups[(size_t) g].lights[rigName()];
        const int at = names.indexOf (old);
        if (at < 0) continue;
        if (shared) { if (! names.contains (name)) names.insert (at + 1, name); }
        else if (names.contains (name)) names.remove (at);
        else names.set (at, name);
    }
    fixtures[(size_t) fixture].name = name;
    // the band's own gear: the same light on every rig, renamed there too
    if (fixtures[(size_t) fixture].travels)
        for (int r = 0; r < (int) rigs.size(); ++r)
            if (r != activeRig)
                for (auto& f : rigs[(size_t) r].fixtures) if (f.travels && f.name == old) f.name = name;
}

//==============================================================================
// The band's own gear goes with it to every rig

Rig Show::withOurGear (const Rig& other) const
{
    Rig r = other;
    for (const auto& f : fixtures)
    {
        if (! f.travels) continue;
        const auto* t = typeOf (f);
        if (t == nullptr) continue;
        // its type there: the same one (name and channels), else a copy of it
        int type = -1;
        for (int k = 0; k < (int) r.types.size() && type < 0; ++k)
            if (r.types[(size_t) k].name == t->name && r.types[(size_t) k].channelListString() == t->channelListString()) type = k;
        if (type < 0) { r.types.push_back (*t); type = (int) r.types.size() - 1; }
        auto copy = f;
        copy.typeIndex = type;
        auto it = std::find_if (r.fixtures.begin(), r.fixtures.end(), [&f] (const Fixture& o) { return o.name == f.name; });
        if (it != r.fixtures.end()) *it = copy;
        else r.fixtures.push_back (copy);
    }
    return r;
}

void Show::syncTravelling()
{
    if (std::none_of (fixtures.begin(), fixtures.end(), [] (const Fixture& f) { return f.travels; })) return;
    for (int r = 0; r < (int) rigs.size(); ++r)
    {
        if (r == activeRig) continue;
        auto synced = withOurGear (rigs[(size_t) r]);
        rigs[(size_t) r].types = std::move (synced.types);
        rigs[(size_t) r].fixtures = std::move (synced.fixtures);
    }
}

void Show::setTravels (int fixture, bool on)
{
    if (! juce::isPositiveAndBelow (fixture, (int) fixtures.size())) return;
    const auto name = fixtures[(size_t) fixture].name;
    fixtures[(size_t) fixture].travels = on;
    for (int r = 0; r < (int) rigs.size(); ++r)
        if (r != activeRig)
            for (auto& f : rigs[(size_t) r].fixtures) if (f.name == name) f.travels = on;
    if (on) syncTravelling();
}

int Show::addRigWithOurGear (const juce::String& name)
{
    Rig r;
    r.name = freeRigName (name);
    r.types = builtinTypes();
    r = withOurGear (r);
    r.name = freeRigName (name);
    rigs.push_back (std::move (r));
    return (int) rigs.size() - 1;
}

} // namespace sl
