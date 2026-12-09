#include "AutoLook.h"

#include <algorithm>
#include <cmath>

namespace sl
{

juce::String motionName (Motion m)
{
    switch (m)
    {
        case Motion::Still:  return "still";
        case Motion::Soft:   return "breathe";
        case Motion::Pulse:  return "pulse";
        case Motion::Chase:  return "chase";
        case Motion::Strobe: return "strobe";
        case Motion::Swap:   return "swap";
        case Motion::Build:  return "build-up";
        case Motion::Unset:  break;
    }
    return {};
}

//==============================================================================
PartRequest parsePartMarker (const juce::String& text)
{
    PartRequest r;
    r.text = text.trim();

    // phrases first, so they read as one word
    auto t = " " + r.text.toLowerCase().replaceCharacters (",;/+", "    ") + " ";
    for (auto [from, to] : { std::pair<const char*, const char*> { " outside in ", " outsidein " }, { " inside out ", " insideout " },
                             { " out in ", " outsidein " }, { " in out ", " insideout " }, { " left to right ", " ltr " },
                             { " right to left ", " rtl " }, { " no heads ", " noheads " }, { " build up ", " buildup " },
                             { " energy ", " " }, { " level ", " " }, { " lvl ", " " } })
        t = t.replace (from, to);

    const auto words = juce::StringArray::fromTokens (t, " ", "");
    const auto originals = juce::StringArray::fromTokens (r.text.replaceCharacters (",;/+", "    "), " ", "");
    juce::StringArray nameWords;

    auto is = [] (const juce::String& w, std::initializer_list<const char*> list)
    {
        for (auto* x : list) if (w == x) return true;
        return false;
    };
    auto addTarget = [&r] (FixtureRole role) { if (std::find (r.targets.begin(), r.targets.end(), role) == r.targets.end()) r.targets.push_back (role); };

    for (const auto& w : words)
    {
        if (w.isEmpty()) continue;
        // energy: a number 1-5 (or e1-e5)
        if ((w.containsOnly ("12345") && w.length() == 1) || (w.length() == 2 && w[0] == 'e' && juce::String ("12345").containsChar (w[1])))
        {
            r.energy = w.getLastCharacters (1).getIntValue();
            continue;
        }
        if (is (w, { "red", "rot" })) { r.colours.addIfNotAlreadyThere ("red"); continue; }
        if (is (w, { "orange" })) { r.colours.addIfNotAlreadyThere ("orange"); continue; }
        if (is (w, { "blue", "blau" })) { r.colours.addIfNotAlreadyThere ("blue"); continue; }
        if (is (w, { "purple", "lila", "violet", "violett", "magenta" })) { r.colours.addIfNotAlreadyThere ("purple"); continue; }
        if (is (w, { "teal", "cyan", "turquoise", "tuerkis" }) || w == juce::String (juce::CharPointer_UTF8 ("t\xc3\xbcrkis"))) { r.colours.addIfNotAlreadyThere ("teal"); continue; }
        if (is (w, { "white", "weiss" }) || w == juce::String (juce::CharPointer_UTF8 ("wei\xc3\x9f"))) { r.colours.addIfNotAlreadyThere ("white"); continue; }
        if (is (w, { "warm", "amber" })) { r.colours.addIfNotAlreadyThere ("warm"); continue; }

        if (is (w, { "still", "static", "steady", "solid" })) { r.motion = Motion::Still; continue; }
        if (is (w, { "breathe", "breathing", "soft", "fade", "glow", "calm", "drift" })) { r.motion = Motion::Soft; continue; }
        if (is (w, { "pulse", "pulsing", "beat", "pump", "bounce" })) { r.motion = Motion::Pulse; continue; }
        if (is (w, { "chase", "chaser", "chasers", "run", "running", "wave" })) { r.motion = Motion::Chase; continue; }
        if (is (w, { "strobe", "strobes", "flash", "blitz" })) { r.motion = Motion::Strobe; continue; }
        if (is (w, { "swap", "alternate", "alternating" })) { r.motion = Motion::Swap; continue; }
        if (is (w, { "build", "buildup", "rise", "riser" })) { r.motion = Motion::Build; continue; }

        if (w == "ltr") { r.spread = 0; continue; }
        if (w == "rtl") { r.spread = 1; continue; }
        if (w == "outsidein") { r.spread = 2; continue; }
        if (w == "insideout") { r.spread = 3; continue; }

        if (is (w, { "slow", "slower", "half" })) { r.speed *= 2.0f; continue; }
        if (is (w, { "fast", "faster", "double", "quick" })) { r.speed *= 0.5f; continue; }

        if (is (w, { "drums", "drum", "back" })) { addTarget (FixtureRole::Back); continue; }
        if (is (w, { "front", "tops", "top", "pars", "par" })) { addTarget (FixtureRole::Front); continue; }
        if (is (w, { "bars", "bar" })) { addTarget (FixtureRole::Bar); continue; }
        if (is (w, { "ignition", "centre", "center", "middle" })) { addTarget (FixtureRole::Centre); continue; }
        if (is (w, { "heads", "head", "movers", "mover", "moving" })) { r.wantHeads = true; continue; }
        if (w == "noheads") { r.noHeads = true; continue; }
        if (is (w, { "sweep", "sway", "pan" })) { r.headsMove = "sweep"; r.wantHeads = true; continue; }
        if (is (w, { "circle", "circles" })) { r.headsMove = "circle"; r.wantHeads = true; continue; }
        if (is (w, { "nod", "tilt" })) { r.headsMove = "nod"; r.wantHeads = true; continue; }
        if (is (w, { "up", "sky", "pillar", "pillars" })) { r.headsMove = "up"; r.wantHeads = true; continue; }
        if (is (w, { "cross", "crossed" })) { r.headsMove = "cross"; r.wantHeads = true; continue; }
        if (is (w, { "audience", "crowd" })) { r.headsMove = "audience"; r.wantHeads = true; continue; }
        if (is (w, { "gobo", "gobos", "star", "flower" })) { r.gobo = true; r.wantHeads = true; continue; }
        if (is (w, { "prism" })) { r.prism = true; r.wantHeads = true; continue; }
        if (is (w, { "dark", "dim", "low" })) { r.dark = true; continue; }

        // not a light word: part of the name (as it was written)
        bool found = false;
        for (const auto& o : originals)
            if (o.toLowerCase() == w) { nameWords.add (o); found = true; break; }
        if (! found) nameWords.add (w);
    }
    r.name = nameWords.joinIntoString (" ");
    return r;
}

//==============================================================================
namespace
{
    struct Rgb { float r, g, b; };

    // the band's palette, for telling which colour a light shows
    const std::vector<std::pair<juce::String, Rgb>>& palette()
    {
        static const std::vector<std::pair<juce::String, Rgb>> p {
            { "red", { 1.0f, 0.0f, 0.0f } }, { "orange", { 1.0f, 0.3f, 0.0f } }, { "blue", { 0.0f, 0.0f, 1.0f } },
            { "purple", { 0.6f, 0.0f, 1.0f } }, { "teal", { 0.0f, 0.8f, 0.65f } }, { "white", { 1.0f, 1.0f, 1.0f } },
            { "warm", { 1.0f, 0.6f, 0.3f } },
        };
        return p;
    }

    juce::String nearestColour (float r, float g, float b)
    {
        const float peak = std::max ({ r, g, b, 1.0e-6f });
        r /= peak; g /= peak; b /= peak;
        juce::String best = "white";
        float bestD = 1.0e9f;
        for (const auto& [name, c] : palette())
        {
            const float d = (r - c.r) * (r - c.r) + (g - c.g) * (g - c.g) + (b - c.b) * (b - c.b);
            if (d < bestD) { bestD = d; best = name; }
        }
        return best;
    }

    int motionRank (Motion m)
    {
        switch (m)
        {
            case Motion::Strobe: return 6;
            case Motion::Chase:  return 5;
            case Motion::Swap:   return 4;
            case Motion::Pulse:  return 3;
            case Motion::Build:  return 2;
            case Motion::Soft:   return 1;
            case Motion::Still:
            case Motion::Unset:  break;
        }
        return 0;
    }
}

LookTags tagLook (const Show& show, const Preset& preset)
{
    LookTags tags;
    std::map<juce::String, float> colourWeight;
    int lights = 0, lit = 0;
    float levelSum = 0.0f;
    std::vector<float> phases;
    Motion motion = Motion::Still;

    for (const auto& f : show.fixtures)
    {
        if (! juce::isPositiveAndBelow (f.typeIndex, (int) show.types.size())) continue;
        const auto& type = show.types[(size_t) f.typeIndex];
        const bool head = effectiveRole (f, &type) == FixtureRole::Head;
        auto ch = [&] (ChannelKind k) { const int i = type.indexOfKind (k); const int c = f.firstChannel() + i; return i >= 0 && juce::isPositiveAndBelow (c, kChannels) ? c : -1; };
        auto value = [&] (int c) { return c < 0 ? 0 : (int) preset.values[(size_t) c]; };
        auto peak = [&] (int c)
        {
            if (c < 0) return 0;
            const auto& fx = preset.fx[(size_t) c];
            return std::max ((int) preset.values[(size_t) c], fx.shape != FxShape::None ? (int) fx.high : 0);
        };

        // what an effect on this channel does
        auto readFx = [&] (int c, bool movementOnly)
        {
            if (c < 0) return;
            const auto& fx = preset.fx[(size_t) c];
            if (fx.shape == FxShape::None) return;
            Motion m = Motion::Soft;
            switch (fx.shape)
            {
                case FxShape::Sine: case FxShape::Triangle: case FxShape::SmoothRandom: m = fx.rate < 0.5f ? Motion::Pulse : Motion::Soft; break;
                case FxShape::Square: case FxShape::Pulse: m = fx.rate <= 0.26f ? Motion::Strobe : Motion::Pulse; break;
                case FxShape::SawDown: case FxShape::FadeHalf: m = Motion::Pulse; break;
                case FxShape::SawUp: m = fx.rate >= 8.0f ? Motion::Build : Motion::Pulse; break;
                case FxShape::Random: m = Motion::Chase; break;
                case FxShape::None: case FxShape::NumShapes: break;
            }
            if (! movementOnly)
            {
                phases.push_back (fx.phase);
                if (motionRank (m) > motionRank (motion)) motion = m;
            }
        };

        const int dim = ch (ChannelKind::Dimmer);
        const int r = ch (ChannelKind::Red), g = ch (ChannelKind::Green), b = ch (ChannelKind::Blue), w = ch (ChannelKind::White);
        float level = dim >= 0 ? peak (dim) / 255.0f : 1.0f;
        float cr = 0, cg = 0, cb = 0;
        if (r >= 0 || g >= 0 || b >= 0)
        {
            const float wv = peak (w) / 255.0f;
            cr = peak (r) / 255.0f + wv; cg = peak (g) / 255.0f + wv; cb = peak (b) / 255.0f + wv;
            if (dim < 0) level = std::min (1.0f, std::max ({ cr, cg, cb }));
        }
        else if (const int wheel = ch (ChannelKind::ColorWheel); wheel >= 0)
        {
            juce::String name = "white";
            int bestDist = 1 << 20;
            for (const auto& [n, slot] : type.wheel)
                if (std::abs (slot - value (wheel)) < bestDist) { bestDist = std::abs (slot - value (wheel)); name = n; }
            for (const auto& [n, c] : palette()) if (n == name) { cr = c.r; cg = c.g; cb = c.b; }
            if (cr + cg + cb <= 0.0f) { cr = cg = cb = 1.0f; }
        }
        else { cr = cg = cb = 1.0f; }

        if (value (ch (ChannelKind::Strobe)) > 10 && ! head) motion = Motion::Strobe;
        if (head)
        {
            if (level > 0.08f) tags.heads = true;
            for (auto k : { ChannelKind::Pan, ChannelKind::Tilt })
                if (const int c = ch (k); c >= 0 && preset.fx[(size_t) c].shape != FxShape::None) tags.headsMove = true;
            continue;
        }

        ++lights;
        if (level * std::max ({ cr, cg, cb }) < 0.08f) continue;
        ++lit;
        levelSum += level;
        colourWeight[nearestColour (cr, cg, cb)] += level;
        readFx (dim, false);
        if (dim < 0 || preset.fx[(size_t) dim].shape == FxShape::None)
            for (int c : { r, g, b, w }) readFx (c, false);
    }

    tags.coverage = lights > 0 ? (float) lit / (float) lights : 0.0f;
    tags.level = lit > 0 ? levelSum / (float) lit : 0.0f;
    std::vector<std::pair<float, juce::String>> sorted;
    for (const auto& [n, wgt] : colourWeight) sorted.push_back ({ wgt, n });
    std::sort (sorted.begin(), sorted.end(), [] (auto& a, auto& b) { return a.first > b.first; });
    for (const auto& [wgt, n] : sorted) tags.colours.add (n);

    std::sort (phases.begin(), phases.end());
    tags.spread = phases.size() >= 2 && phases.back() - phases.front() > 0.05f;
    if (tags.spread && (motion == Motion::Pulse) ) motion = Motion::Chase;   // pulses that run across the stage
    tags.motion = motion;

    float e = 1.0f + tags.coverage * tags.level * 2.6f;
    switch (motion)
    {
        case Motion::Strobe: e += 2.0f; break;
        case Motion::Chase:  e += 1.3f; break;
        case Motion::Swap:   e += 1.0f; break;
        case Motion::Pulse:  e += 1.0f; break;
        case Motion::Build:  e += 0.5f; break;
        case Motion::Soft: case Motion::Still: case Motion::Unset: break;
    }
    if (tags.heads) e += 0.3f;
    tags.energy = juce::jlimit (1, 5, (int) std::round (e));
    return tags;
}

//==============================================================================
LookSpec composeLook (const PartRequest& req, const juce::StringArray& colours, int energy)
{
    LookSpec spec;
    energy = juce::jlimit (1, 5, energy);
    const auto c1 = colours.isEmpty() ? juce::String ("white") : colours[0];
    const auto c2 = colours.size() > 1 ? colours[1] : c1;

    // movement: what was asked, else by energy (moving by default: calm parts breathe, loud ones chase)
    Motion motion = req.motion;
    if (motion == Motion::Unset) motion = energy <= 3 ? Motion::Soft : Motion::Chase;

    static const int levels[] = { 0, 90, 130, 175, 225, 255 };
    int level = levels[energy];
    if (req.dark) level = level * 6 / 10;

    std::vector<FixtureRole> roles = req.targets;
    if (roles.empty()) roles = { FixtureRole::Front, FixtureRole::Centre, FixtureRole::Back, FixtureRole::Bar };

    auto add = [&spec] (LookOp op) { spec.ops.push_back (op); };
    auto colourOp = [&] (FixtureRole role, char side, const juce::String& colour, int lvl)
    {
        LookOp op;
        op.type = LookOp::Type::Colour;
        op.role = role; op.side = side; op.colour = colour; op.level = lvl;
        add (op);
    };
    auto fxOp = [&] (FixtureRole role, char side, ChannelKind kind, FxShape shape, int high, float rate, int base, bool spread, float phase = 0.0f)
    {
        LookOp op;
        op.type = LookOp::Type::Fx;
        op.role = role; op.side = side; op.kind = kind; op.shape = shape; op.high = high; op.rate = rate; op.base = base;
        op.stagePhase = spread;
        op.spread = juce::jlimit (0, 3, req.spread >= 0 ? req.spread : 0);
        op.phase = phase;
        add (op);
    };
    auto setOp = [&] (FixtureRole role, char side, ChannelKind kind, int value)
    {
        LookOp op;
        op.type = LookOp::Type::Set;
        op.role = role; op.side = side; op.kind = kind; op.value = value;
        add (op);
    };

    float rate = 2.0f;
    spec.fadeBeats = 0.0f;
    for (auto role : roles)
        for (char side : { 'L', 'R' })
        {
            // two colours: the front and the middle in the first, drums and bars in the second; swap: left and right
            const bool second = motion == Motion::Swap ? side == 'R' : (role == FixtureRole::Back || role == FixtureRole::Bar);
            const auto colour = second ? c2 : c1;
            colourOp (role, side, colour, level);
            switch (motion)
            {
                case Motion::Soft:
                    // the look stays, and dims a little and back, spread across the stage
                    rate = (energy <= 1 ? 8.0f : energy == 2 ? 4.0f : 2.0f) * req.speed;
                    fxOp (role, side, ChannelKind::Dimmer, FxShape::Sine, level, rate, level * 4 / 10, true);
                    spec.fadeBeats = 1.0f;
                    break;
                case Motion::Pulse:
                    rate = 1.0f * req.speed;
                    fxOp (role, side, ChannelKind::Dimmer, FxShape::SawDown, level, rate, level / 6, req.spread >= 0);
                    break;
                case Motion::Chase:
                    rate = (energy <= 3 ? 2.0f : energy == 4 ? 1.0f : 0.5f) * req.speed;
                    fxOp (role, side, ChannelKind::Dimmer, FxShape::Pulse, level, rate, 0, true);
                    break;
                case Motion::Strobe:
                    rate = 0.25f * req.speed;
                    fxOp (role, side, ChannelKind::Dimmer, FxShape::Square, level, rate, 0, false);
                    break;
                case Motion::Swap:
                    rate = 2.0f * req.speed;
                    fxOp (role, side, ChannelKind::Dimmer, FxShape::Square, level, rate, 0, false, side == 'R' ? 0.5f : 0.0f);
                    break;
                case Motion::Build:
                    rate = 16.0f * req.speed;
                    fxOp (role, side, ChannelKind::Dimmer, FxShape::SawUp, level, rate, 0, false);
                    break;
                case Motion::Still:
                    spec.fadeBeats = 1.0f;
                    break;
                case Motion::Unset:
                    break;
            }
        }

    // moving heads: when asked for, or on loud parts (unless "no heads")
    const bool heads = ! req.noHeads && (req.wantHeads || energy >= 4);
    if (heads)
    {
        const auto move = req.headsMove.isNotEmpty() ? req.headsMove : (energy >= 4 ? juce::String ("sweep") : juce::String ("sway"));
        const int headLevel = energy >= 4 ? 255 : 190;
        for (char side : { 'L', 'R' })
        {
            const bool left = side == 'L';
            colourOp (FixtureRole::Head, side, c1, headLevel);
            const float phase = left ? 0.0f : 0.5f;
            if (move == "sweep" || move == "sway")
            {
                setOp (FixtureRole::Head, side, ChannelKind::Tilt, 150);
                fxOp (FixtureRole::Head, side, ChannelKind::Pan, FxShape::Sine, 170, (move == "sweep" ? 8.0f : 16.0f) * req.speed, 86, false, phase);
            }
            else if (move == "circle")
            {
                fxOp (FixtureRole::Head, side, ChannelKind::Pan, FxShape::Sine, 170, 4.0f * req.speed, 86, false, phase);
                fxOp (FixtureRole::Head, side, ChannelKind::Tilt, FxShape::Sine, 170, 4.0f * req.speed, 110, false, phase + 0.25f);
            }
            else if (move == "nod")
            {
                setOp (FixtureRole::Head, side, ChannelKind::Pan, 128);
                fxOp (FixtureRole::Head, side, ChannelKind::Tilt, FxShape::Sine, 170, 2.0f * req.speed, 110, false, phase);
            }
            else if (move == "cross")
            {
                setOp (FixtureRole::Head, side, ChannelKind::Pan, left ? 86 : 170);
                setOp (FixtureRole::Head, side, ChannelKind::Tilt, 150);
            }
            else if (move == "audience")
            {
                setOp (FixtureRole::Head, side, ChannelKind::Pan, left ? 120 : 136);
                setOp (FixtureRole::Head, side, ChannelKind::Tilt, 185);
            }
            else   // up
            {
                setOp (FixtureRole::Head, side, ChannelKind::Pan, 128);
                setOp (FixtureRole::Head, side, ChannelKind::Tilt, 128);
            }
            if (req.gobo) setOp (FixtureRole::Head, side, ChannelKind::Gobo, 30);
            if (req.prism) setOp (FixtureRole::Head, side, ChannelKind::Prism, 138);
        }
    }

    // its name says what it is: "Red/orange breathe 2"
    juce::StringArray words;
    juce::String cols = c1.substring (0, 1).toUpperCase() + c1.substring (1);
    if (c2 != c1) cols << "/" << c2;
    words.add (cols);
    if (! req.targets.empty())
    {
        juce::StringArray who;
        for (auto role : req.targets) who.add (role == FixtureRole::Back ? "drums" : role == FixtureRole::Bar ? "bars" : role == FixtureRole::Centre ? "ignition" : "front");
        words.add (who.joinIntoString ("+"));
    }
    words.add (motionName (motion));
    static const char* spreads[] = { "", "right-left", "outside-in", "inside-out" };
    if (req.spread > 0 && (motion == Motion::Chase || motion == Motion::Soft)) words.add (spreads[req.spread]);
    if (req.speed > 1.01f) words.add ("slow");
    if (req.speed < 0.99f) words.add ("fast");
    if (heads) words.add ("heads " + (req.headsMove.isNotEmpty() ? req.headsMove : juce::String (energy >= 4 ? "sweep" : "sway")));
    if (req.gobo) words.add ("gobo");
    if (req.prism) words.add ("prism");
    if (req.dark) words.add ("dark");
    words.add (juce::String (energy));
    spec.name = words.joinIntoString (" ");
    return spec;
}

//==============================================================================
float scoreLook (const LookTags& tags, const PartRequest& req, const juce::StringArray& colours, int energy, const juce::String& lookName)
{
    float s = 0.0f;

    // colours
    for (int i = 0; i < colours.size(); ++i)
        if (tags.colours.contains (colours[i])) s += i == 0 && tags.colours[0] == colours[i] ? 4.0f : 3.0f;
    for (const auto& c : tags.colours)
        if (! colours.contains (c)) s -= c == "white" ? 0.7f : 2.0f;
    if (tags.colours.isEmpty()) s -= 6.0f;   // a dark look

    // energy
    s -= 1.3f * (float) std::abs (energy - tags.energy);

    // movement: moving looks first, even for calm parts
    const auto m = tags.motion;
    if (req.motion != Motion::Unset)
    {
        if (m == req.motion) s += 6.0f;
        else s -= req.motion == Motion::Still || m == Motion::Still ? 5.0f : 3.0f;
    }
    else
    {
        static const std::map<Motion, std::array<float, 6>> byEnergy {
            //                      -    E1    E2    E3    E4    E5
            { Motion::Still,  { 0, -4.0f, -4.0f, -4.0f, -4.0f, -5.0f } },
            { Motion::Soft,   { 0,  4.0f,  4.0f,  3.0f,  1.0f, -1.0f } },
            { Motion::Pulse,  { 0,  0.0f,  0.5f,  2.0f,  3.0f,  3.0f } },
            { Motion::Chase,  { 0,  0.0f,  0.5f,  2.0f,  4.0f,  4.0f } },
            { Motion::Swap,   { 0, -1.0f, -0.5f,  1.0f,  3.0f,  3.0f } },
            { Motion::Strobe, { 0, -6.0f, -5.0f, -4.0f,  1.0f,  4.0f } },
            { Motion::Build,  { 0, -2.0f, -1.0f,  0.0f,  1.0f,  1.0f } },
        };
        if (auto it = byEnergy.find (m); it != byEnergy.end()) s += it->second[(size_t) juce::jlimit (1, 5, energy)];
        if (m == Motion::Soft && tags.spread) s += 1.5f;   // the phase spread across the stage
    }
    if (req.spread >= 0 && ! tags.spread) s -= 2.0f;
    if (req.spread > 0) s -= 1.5f;   // a direction other than left to right: only a made look knows

    // heads
    if (req.wantHeads) s += tags.heads ? (req.headsMove.isNotEmpty() && ! tags.headsMove ? 0.5f : 3.0f) : -6.0f;
    if (req.headsMove.isNotEmpty() || req.gobo || req.prism) s -= 1.5f;   // specific moves: only a made look knows
    if (req.noHeads && tags.heads) s -= 3.0f;
    if (! req.wantHeads && energy <= 2 && tags.heads) s -= 1.0f;

    if (req.dark && tags.coverage * tags.level > 0.5f) s -= 3.0f;
    if (! req.targets.empty()) s -= 2.5f;   // only some lights: a made look does that exactly

    // a look named in the marker ("Galaxy", "Fire", "Heartbeat") is what was asked for; words from its name help
    const auto name = lookName.toLowerCase().trim();
    const auto words = " " + req.name.toLowerCase() + " ";
    if (name.length() >= 3 && words.contains (" " + name + " ")) s += 12.0f;
    else
        for (const auto& w : juce::StringArray::fromTokens (req.name.toLowerCase(), " ", ""))
            if (w.length() >= 3 && name.contains (w)) s += 2.5f;
    return s;
}

juce::StringArray songPalette (const juce::String& songName)
{
    static const std::vector<std::pair<const char*, const char*>> pairs {
        { "red", "orange" }, { "blue", "purple" }, { "purple", "teal" }, { "red", "blue" },
        { "teal", "blue" }, { "orange", "purple" }, { "red", "purple" }, { "blue", "white" },
    };
    const auto h = (size_t) (songName.trim().toLowerCase().hashCode64() & 0x7fffffff);
    const auto& p = pairs[h % pairs.size()];
    return { p.first, p.second };
}

std::vector<AutoPart> planParts (const Show& show, const std::vector<PartRequest>& parts, const juce::String& songName)
{
    // the library, measured once
    struct Candidate { int index; LookTags tags; };
    std::vector<Candidate> library;
    for (int i = 0; i < (int) show.presets.size(); ++i)
        if (! show.presets[(size_t) i].isEmpty())
            library.push_back ({ i, tagLook (show, show.presets[(size_t) i]) });

    const auto songColours = songPalette (songName);
    std::vector<AutoPart> out;
    std::vector<juce::String> used;   // looks used so far, by name
    for (const auto& req : parts)
    {
        AutoPart part;
        part.request = req;
        part.energy = req.energy > 0 ? req.energy : 3;
        part.colours = req.colours;
        if (part.colours.isEmpty())
        {
            // the song's two colours: calm parts lead with the second one
            part.colours = part.energy <= 2 ? juce::StringArray { songColours[1], songColours[0] } : songColours;
        }

        auto variety = [&] (const juce::String& name)
        {
            if (! used.empty() && used.back() == name) return -4.0f;   // not the same look as the part before
            return std::find (used.begin(), used.end(), name) != used.end() ? -1.5f : 0.0f;
        };

        float best = -1.0e9f;
        for (const auto& c : library)
        {
            const auto& name = show.presets[(size_t) c.index].name;
            const float s = scoreLook (c.tags, req, part.colours, part.energy, name) + variety (name);
            if (s > best) { best = s; part.preset = c.index; }
        }

        // the look made to order, rendered for this rig and measured like the others
        auto spec = composeLook (req, part.colours, part.energy);
        const auto made = show.renderSpec (spec);
        const float madeScore = scoreLook (tagLook (show, made), req, part.colours, part.energy, spec.name)
                              + (req.targets.empty() ? 0.0f : 2.5f) + (req.spread > 0 ? 1.5f : 0.0f)
                              + (req.headsMove.isNotEmpty() || req.gobo || req.prism ? 1.5f : 0.0f)
                              + variety (spec.name) - 0.5f;   // a library look that fits as well wins
        if (madeScore > best)
        {
            best = madeScore;
            part.preset = -1;
            part.spec = spec;
        }
        part.score = best;
        used.push_back (part.preset >= 0 ? show.presets[(size_t) part.preset].name : spec.name);
        out.push_back (part);
    }
    return out;
}

std::vector<AutoPart> rankLooks (const Show& show, const PartRequest& req, const juce::StringArray& colours, int energy)
{
    std::vector<AutoPart> out;
    for (int i = 0; i < (int) show.presets.size(); ++i)
    {
        const auto& p = show.presets[(size_t) i];
        if (p.isEmpty()) continue;
        AutoPart a;
        a.request = req; a.energy = energy; a.colours = colours; a.preset = i;
        a.score = scoreLook (tagLook (show, p), req, colours, energy, p.name);
        out.push_back (a);
    }
    AutoPart made;
    made.request = req; made.energy = energy; made.colours = colours; made.preset = -1;
    made.spec = composeLook (req, colours, energy);
    made.score = scoreLook (tagLook (show, show.renderSpec (made.spec)), req, colours, energy, made.spec.name)
               + (req.targets.empty() ? 0.0f : 2.5f) + (req.spread > 0 ? 1.5f : 0.0f)
               + (req.headsMove.isNotEmpty() || req.gobo || req.prism ? 1.5f : 0.0f) - 0.5f;
    out.push_back (made);
    std::stable_sort (out.begin(), out.end(), [] (const AutoPart& a, const AutoPart& b) { return a.score > b.score; });
    return out;
}

std::set<int> looksInUse (const Show& show, int exceptSong)
{
    std::set<int> used;
    for (int k = 0; k < (int) show.songs.size(); ++k)
        if (k != exceptSong) for (const auto& part : show.songs[(size_t) k].parts) used.insert (part.preset);
    for (const auto& f : show.flashes) if (f.preset >= 0) used.insert (f.preset);
    return used;
}

int slotForMadeLook (const Show& show, const juce::String& name, const std::set<int>& inUse)
{
    for (int k = kNumPresets; k < (int) show.presets.size(); ++k)
        if (show.presets[(size_t) k].autoMade && show.presets[(size_t) k].name == name) return k;
    for (int k = kNumPresets; k < (int) show.presets.size(); ++k)
        if (show.presets[(size_t) k].isEmpty()) return k;
    for (int k = kNumPresets; k < (int) show.presets.size(); ++k)
    {
        const auto& p = show.presets[(size_t) k];
        if (! inUse.count (k) && (p.autoMade || p.name.endsWith ("(hits)"))) return k;
    }
    return -1;
}

//==============================================================================
// The factory library fitted to the rig

namespace
{
    /** 1: the look lights this light, 0: it leaves it dark, -1: it isn't a light (haze, fans...). */
    int lightsFixture (const Show& show, const Fixture& f, const Preset& p)
    {
        static const ChannelKind colourKinds[] = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White, ChannelKind::Amber, ChannelKind::UV };
        const auto* t = show.typeOf (f);
        if (t == nullptr) return -1;
        auto peak = [&] (ChannelKind k) -> int
        {
            const int i = t->indexOfKind (k);
            const int c = f.firstChannel() + i;
            if (i < 0 || ! juce::isPositiveAndBelow (c, kChannels)) return -1;
            const auto& fx = p.fx[(size_t) c];
            return std::max ((int) p.values[(size_t) c], fx.shape != FxShape::None ? (int) fx.high : 0);
        };
        const int dim = peak (ChannelKind::Dimmer);
        bool hasColour = false, colourOn = false;
        for (auto k : colourKinds)
            if (const int v = peak (k); v >= 0) { hasColour = true; colourOn |= v > 0; }
        if (dim < 0 && ! hasColour) return -1;
        return (dim < 0 || dim > 0) && (! hasColour || colourOn) ? 1 : 0;
    }
}

bool lightsSomething (const Show& show, const Preset& p)
{
    return std::any_of (show.fixtures.begin(), show.fixtures.end(), [&] (const Fixture& f) { return lightsFixture (show, f, p) == 1; });
}

namespace
{
    /** What a look does on the rig, as a key: two looks with the same key look the same. */
    std::string presetKey (const Preset& p)
    {
        std::string k (reinterpret_cast<const char*> (p.values.data()), p.values.size());
        for (size_t c = 0; c < p.fx.size(); ++c)
        {
            const auto& fx = p.fx[c];
            if (fx.shape == FxShape::None) continue;
            k += "|" + std::to_string (c) + ":" + std::to_string ((int) fx.shape) + "," + std::to_string ((int) fx.high) + ","
               + std::to_string (juce::roundToInt (fx.rate * 1000.0f)) + "," + std::to_string (juce::roundToInt (fx.phase * 1000.0f));
        }
        return k;
    }

    /** A short name for what a look does: "Red/blue chase", "Teal drums+front low" (which lights when not all). */
    juce::String describeLook (const Show& show, const Preset& p)
    {
        const auto tags = tagLook (show, p);
        juce::StringArray words;
        juce::String cols;
        for (int i = 0; i < tags.colours.size() && i < 2; ++i)
            cols << (i > 0 ? "/" : "") << (i == 0 ? tags.colours[i].substring (0, 1).toUpperCase() + tags.colours[i].substring (1) : tags.colours[i]);
        words.add (cols.isNotEmpty() ? cols : juce::String ("Light"));
        // which kinds of light it lights, when that's not all of them
        std::set<FixtureRole> all, lit;
        for (const auto& f : show.fixtures)
        {
            const auto role = effectiveRole (f, show.typeOf (f));
            all.insert (role);
            if (lightsFixture (show, f, p) == 1) lit.insert (role);
        }
        if (! lit.empty() && lit.size() < all.size())
        {
            juce::StringArray who;
            for (auto r : { FixtureRole::Front, FixtureRole::Back, FixtureRole::Bar, FixtureRole::Centre, FixtureRole::Head })
                if (lit.count (r)) who.add (roleWord (r).toLowerCase());
            words.add (who.joinIntoString ("+"));
        }
        if (tags.motion != Motion::Still) words.add (motionName (tags.motion));
        if (tags.level > 0.0f && tags.level < 0.4f) words.add ("low");
        return words.joinIntoString (" ");
    }

    bool mentionsHeads (const juce::String& name)
    {
        for (auto w : { "heads", "head", "gobo", "gobos", "sweep", "sway", "ballyhoo", "fan", "crowd", "scan", "prism", "circle", "nod", "spot", "pillars" })
        {
            juce::StringArray words;
            words.addTokens (name.toLowerCase(), " ", "");
            if (words.contains (w)) return true;
        }
        return false;
    }
}

RigFit fitFactoryLooksToRig (Show& show)
{
    RigFit fit;
    if (show.fixtures.empty() || show.lookSpecs.empty()) return fit;

    // the kinds of lights the rig has
    std::set<FixtureRole> has;
    for (const auto& f : show.fixtures) has.insert (effectiveRole (f, show.typeOf (f)));
    auto missingIn = [&has] (const LookSpec& spec)
    {
        return std::any_of (spec.ops.begin(), spec.ops.end(), [&has] (const LookOp& op) { return ! has.count (op.role); });
    };
    FixtureRole standIn = FixtureRole::Auto;
    for (auto r : headStandIns()) if (has.count (r)) { standIn = r; break; }

    // what's there: every factory look's key and name
    std::map<std::string, int> keys;
    std::set<juce::String> names;
    for (const auto& spec : show.lookSpecs)
        names.insert (show.presets[(size_t) spec.index].name);
    auto unique = [&names] (juce::String name)
    {
        // taken: a word that tells it apart, then a number
        const auto base = name;
        for (auto extra : { " wash", " glow" })
            if (names.count (name)) name = base + extra;
        for (int n = 2; names.count (name); ++n) name = base + " " + juce::String (n);
        return name;
    };
    const auto used = looksInUse (show);

    auto put = [&show] (LookSpec& spec, Preset p)
    {
        spec.rendered = p;
        spec.hasRendered = true;
        show.presets[(size_t) spec.index] = p;
    };

    // the slots to fill: dark ones, and copies of looks before them (the first one stays)
    std::vector<LookSpec*> dark, copies;
    for (auto& spec : show.lookSpecs)
    {
        const auto& p = show.presets[(size_t) spec.index];
        const bool missing = missingIn (spec);
        if (missing && ! spec.ops.empty() && ! lightsSomething (show, p)) { dark.push_back (&spec); continue; }
        const auto k = presetKey (p);
        if (keys.count (k) && missing && ! used.count (spec.index)) { copies.push_back (&spec); continue; }
        keys.emplace (k, spec.index);
    }
    fit.dark = (int) dark.size();
    fit.duplicates = (int) copies.size();
    for (auto* spec : dark) names.erase (show.presets[(size_t) spec->index].name);
    for (auto* spec : copies) names.erase (show.presets[(size_t) spec->index].name);

    // 1. a dark look about moving heads: the same look on the lights that stand in for them
    std::vector<LookSpec*> toMake = copies;
    for (auto* spec : dark)
    {
        bool done = false;
        if (standIn != FixtureRole::Auto)
        {
            LookSpec moved = *spec;
            for (auto& op : moved.ops) if (op.role == FixtureRole::Head) op.role = standIn;
            auto p = show.renderSpec (moved);
            const auto k = presetKey (p);
            if (lightsSomething (show, p) && ! keys.count (k))
            {
                const auto renamed = nameForStandIn (spec->name, standIn);
                p.name = unique (renamed.isNotEmpty() ? renamed : describeLook (show, p));
                names.insert (p.name);
                keys.emplace (k, spec->index);
                put (*spec, p);
                ++fit.movedToStandIns;
                done = true;
            }
        }
        if (! done) toMake.push_back (spec);
    }

    // 2. the rest: looks made for the lights there are, each one different from everything in the library
    if (! toMake.empty())
    {
        std::vector<FixtureRole> roles;
        for (auto r : { FixtureRole::Front, FixtureRole::Back, FixtureRole::Bar, FixtureRole::Centre }) if (has.count (r)) roles.push_back (r);
        std::vector<std::vector<FixtureRole>> targets { {} };
        for (auto r : roles) targets.push_back ({ r });
        for (size_t a = 0; a < roles.size(); ++a)
            for (size_t b = a + 1; b < roles.size(); ++b) targets.push_back ({ roles[a], roles[b] });
        struct Move { Motion motion; int spread; int energy; };
        const Move moves[] = { { Motion::Soft, -1, 2 }, { Motion::Pulse, -1, 3 }, { Motion::Chase, 0, 4 }, { Motion::Swap, -1, 4 },
                               { Motion::Strobe, -1, 5 }, { Motion::Chase, 2, 4 }, { Motion::Build, -1, 4 }, { Motion::Still, -1, 3 },
                               { Motion::Chase, 3, 4 }, { Motion::Soft, 2, 2 }, { Motion::Pulse, -1, 4 } };
        const juce::StringArray pairs[] = { { "red" }, { "blue" }, { "purple", "orange" }, { "teal", "red" }, { "orange", "blue" },
                                            { "white" }, { "purple", "teal" }, { "red", "blue" }, { "teal" }, { "orange", "purple" },
                                            { "blue", "white" }, { "red", "orange" }, { "purple" }, { "teal", "blue" }, { "warm" } };
        const int nM = (int) std::size (moves), nP = (int) std::size (pairs), nT = (int) targets.size();
        size_t next = 0;
        std::vector<std::pair<LookSpec, Preset>> spare;   // lit, but the same as a look there is: only if nothing new is left
        static const float speeds[] = { 1.0f, 2.0f, 0.5f };
        for (int i = 0; i < 6000 && next < toMake.size(); ++i)
        {
            const auto& mv = moves[i % nM];
            PartRequest req;
            req.motion = mv.motion;
            req.spread = mv.spread;
            req.speed = speeds[(i / (nM * nP)) % 3];
            req.targets = targets[(size_t) ((i / nM + i * 3) % nT)];
            req.noHeads = ! has.count (FixtureRole::Head);
            const auto& cols = pairs[(i * 7 + i / nM) % nP];
            auto made = composeLook (req, cols, mv.energy);
            // the name without the energy number at the end
            if (made.name.lastIndexOfChar (' ') > 0 && made.name.getLastCharacters (1).containsOnly ("0123456789"))
                made.name = made.name.upToLastOccurrenceOf (" ", false, false);
            if (made.name.endsWith (" still")) made.name = made.name.dropLastCharacters (6);
            auto* spec = toMake[next];
            made.index = spec->index;
            auto p = show.renderSpec (made);
            const auto k = presetKey (p);
            if (! lightsSomething (show, p)) continue;
            if (keys.count (k)) { if (spare.size() < toMake.size()) spare.emplace_back (made, p); continue; }
            p.name = unique (made.name.substring (0, 1).toUpperCase() + made.name.substring (1));
            names.insert (p.name);
            keys.emplace (k, spec->index);
            put (*spec, p);
            ++fit.made;
            ++next;
        }
        // a very small rig runs out of new looks: a lit one again beats a dark slot
        for (size_t s = 0; next < toMake.size() && s < spare.size(); ++s)
        {
            auto* spec = toMake[next++];
            auto p = spare[s].second;
            p.name = unique (spare[s].first.name.substring (0, 1).toUpperCase() + spare[s].first.name.substring (1));
            names.insert (p.name);
            put (*spec, p);
            ++fit.made;
        }
    }

    // 3. names about lights the rig doesn't have: what the look does here
    if (! has.count (FixtureRole::Head) || ! has.count (FixtureRole::Centre))
        for (auto& spec : show.lookSpecs)
        {
            auto& p = show.presets[(size_t) spec.index];
            if (p.name != spec.name || ! missingIn (spec)) continue;   // refilled above, or nothing missing
            const bool aboutHeads = ! has.count (FixtureRole::Head) && mentionsHeads (spec.name)
                                    && std::any_of (spec.ops.begin(), spec.ops.end(), [] (const LookOp& op) { return op.role == FixtureRole::Head; });
            const bool aboutIgnition = ! has.count (FixtureRole::Centre) && spec.name.containsIgnoreCase ("ignition");
            if (! aboutHeads && ! aboutIgnition) continue;
            names.erase (p.name);
            auto q = p;
            q.name = unique (describeLook (show, p));
            names.insert (q.name);
            put (spec, q);
            ++fit.renamed;
        }
    return fit;
}

} // namespace sl
