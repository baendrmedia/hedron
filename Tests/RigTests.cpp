// My looks follow the rig (read as intent, built back, kept as made when they don't come back the same) and a set
// with several rigs (one per place).
#include "AppTests.h"
#include "../Source/AppSet.h"
#include "../Source/AppLogic.h"
#include "../Source/AutoLook.h"
#include "../Source/Engine.h"
#include "../Source/RigChanges.h"
#include <set>

using namespace sl;

namespace
{
/** HEDRON_RIG_REPORT=<a .hedronset or .hedron> (a copy): how its My looks come out when read (a check, not a test). */
void reportRealSet()
{
    const juce::File file (juce::SystemStats::getEnvironmentVariable ("HEDRON_RIG_REPORT", {}));
    if (! file.existsAsFile()) return;
    juce::var root;
    if (juce::JSON::parse (file.loadFileAsString(), root).failed()) { std::printf ("  %s: can't read\n", file.getFileName().toRawUTF8()); return; }
    if (root.hasProperty ("show"))   // a set: the light show is inside, as text
    {
        const auto show = root.getProperty ("show", {});
        juce::var inner;
        if (show.isString()) juce::JSON::parse (show.toString(), inner);
        else inner = show;
        root = inner;
    }
    Show s;
    juce::String err;
    if (! Show::fromVar (root, s, err)) { std::printf ("  %s: %s\n", file.getFileName().toRawUTF8(), err.toRawUTF8()); return; }
    int follow = 0, kept = 0;
    juce::StringArray why;
    std::map<juce::String, int> reasons;
    for (const auto& h : s.handLooks)
    {
        if (h.follows) ++follow;
        else
        {
            ++kept;
            ++reasons[h.reason];
            why.add ("      " + presetLabel (h.spec.index) + " " + h.made.name + ": " + h.reason);
        }
    }
    // built back from what was read, on this rig: to the value, or within the 1 DMX step the check allows
    int toTheValue = 0;
    for (const auto& h : s.handLooks)
        if (h.follows)
        {
            const auto back = s.renderHandLook (h);
            bool same = true;
            for (const auto& f : s.fixtures)
                if (const auto* t = s.typeOf (f))
                    for (int i = 0; i < t->numChannels(); ++i)
                    {
                        const auto c = (size_t) (f.firstChannel() + i);
                        same = same && back.values[c] == h.made.values[c] && back.fx[c].shape == h.made.fx[c].shape
                            && (back.fx[c].shape == FxShape::None || (back.fx[c].high == h.made.fx[c].high && back.fx[c].rate == h.made.fx[c].rate));
                    }
            if (same) ++toTheValue;
        }
    std::printf ("  %s: %d lights, %d of My looks: %d follow the rig (%d of them to the value), %d stay as made\n", file.getFileName().toRawUTF8(),
                 (int) s.fixtures.size(), (int) s.handLooks.size(), follow, toTheValue, kept);
    for (const auto& [r, n] : reasons) std::printf ("    %3d x %s\n", n, r.toRawUTF8());
    for (const auto& w : why) std::printf ("%s\n", w.toRawUTF8());
    // on a small rig (two RGB pars, left and right, nothing else): how many of them light something there
    {
        auto small = s;
        const int at = small.addRig ("Two pars", false);
        small.useRig (at);
        for (int i = 0; i < 2; ++i)
        {
            Fixture f;
            f.name = i == 0 ? "Par L" : "Par R";
            for (int t = 0; t < (int) small.types.size(); ++t) if (small.types[(size_t) t].name == "RGB Par (3ch)") f.typeIndex = t;
            f.address = 1 + 3 * i;
            f.x = i == 0 ? 0.25f : 0.75f;
            small.fixtures.push_back (f);
        }
        small.rebuildFactoryLooks();
        int lit = 0;
        juce::StringArray dark;
        for (const auto& h : small.handLooks)
        {
            if (lightsSomething (small, small.presets[(size_t) h.spec.index])) ++lit;
            else dark.add (h.made.name + (lightsSomething (s, h.made) ? "" : " (dark on its own rig too)"));
        }
        std::printf ("    on two RGB pars instead: %d of %d light something%s%s\n", lit, (int) small.handLooks.size(),
                     dark.isEmpty() ? "" : ", dark: ", dark.joinIntoString (", ").toRawUTF8());
        // the flash pads there: does pressing one change the lights (over a dark stage, and over a lit look)?
        int pads = 0, work = 0;
        juce::StringArray still;
        for (int i = 0; i < kNumFlashes && i < (int) small.flashes.size(); ++i)
        {
            const auto& fl = small.flashes[(size_t) i];
            if (fl.isEmpty()) continue;
            ++pads;
            bool changes = false;
            // over a dark look and over a lit one (the engine starts on look 0)
            int darkLook = -1;
            for (int p = 0; p < kAllPresets && darkLook < 0; ++p)
                if (! small.presets[(size_t) p].isEmpty() && ! lightsSomething (small, small.presets[(size_t) p])) darkLook = p;
            for (int under : { darkLook, 0 })
            {
                Engine e;
                DmxFrame off {}, on {};
                ChannelMask mask {};
                Engine::Clock c;
                c.dtSeconds = 0.05;
                if (under >= 0) e.requestPreset (under);
                for (int k = 0; k < 40; ++k) e.compute (small, mask, 1.0f, false, c, off);
                e.setFlash (i, true);
                for (int k = 0; k < 4; ++k) e.compute (small, mask, 1.0f, false, c, on);
                changes = changes || on != off;
            }
            if (changes) ++work;
            else still.add (fl.name + " [" + juce::String ((int) fl.fixtures.size()) + " lights]");
        }
        std::printf ("    flash pads there: %d of %d change the lights%s%s\n", work, pads, still.isEmpty() ? "" : "; no change: ",
                     still.joinIntoString (", ").toRawUTF8());
    }
    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_RIG_REPORT_OPS", {}).isNotEmpty())
        for (const auto& h : s.handLooks)
        {
            std::printf ("    %s %s:\n", presetLabel (h.spec.index).toRawUTF8(), h.made.name.toRawUTF8());
            for (const auto& op : h.spec.ops)
                std::printf ("        %s %s %c %s%s\n", op.type == LookOp::Type::Colour ? "colour" : op.type == LookOp::Type::Fx ? "fx" : "set",
                             roleName (op.role).toRawUTF8(), op.side,
                             (op.type == LookOp::Type::Colour ? op.colour + " level " + juce::String (op.level)
                              : op.type == LookOp::Type::Set ? kindName (op.kind) + " " + juce::String (op.value)
                              : kindName (op.kind) + " shape " + juce::String ((int) op.shape) + " high " + juce::String (op.high) + " rate " + juce::String (op.rate)
                                + (op.stagePhase ? " stage " + juce::String (op.spread) : " phase " + juce::String (op.phase)) + " base " + juce::String (op.base)).toRawUTF8(),
                             op.forType.isNotEmpty() ? (" (for " + op.forType + ")").toRawUTF8() : "");
        }
}

int typeNamed (const Show& s, const juce::String& name)
{
    for (int i = 0; i < (int) s.types.size(); ++i) if (s.types[(size_t) i].name == name) return i;
    return -1;
}

int fixtureNamed (const Show& s, const juce::String& name)
{
    for (int i = 0; i < (int) s.fixtures.size(); ++i) if (s.fixtures[(size_t) i].name == name) return i;
    return -1;
}

/** A rig built like the band's: RGBW pars left and right in front, RGB pars behind the drums, two 5ch bars, the
    Ignition in the middle, two 12ch moving heads (with the wheel slots measured on them), on two universes. */
Show bandRig()
{
    Show s;
    const int par = typeNamed (s, "RGBW Par 14x4in1 (8ch)"), back = typeNamed (s, "RGB Par (7ch)"), bar = typeNamed (s, "LED pixel bar (5ch)"),
              ign = typeNamed (s, "Ignition Mini Studio PAR One (7ch)"), head = typeNamed (s, "Moving head spot (12ch)");
    s.types[(size_t) head].wheel = { { "blue", 54 }, { "orange", 24 }, { "purple", 64 }, { "red", 14 }, { "sunset", 24 }, { "teal", 74 }, { "warm", 4 }, { "white", 4 } };
    auto add = [&s] (const char* name, int type, int universe, int address, float x, float y, FixtureRole role, bool behind = false)
    {
        Fixture f;
        f.name = name; f.typeIndex = type; f.universe = universe; f.address = address; f.x = x; f.y = y; f.role = role; f.behindDrums = behind;
        s.fixtures.push_back (f);
    };
    using R = FixtureRole;
    add ("RGBW Par L", par, 1, 9, 0.19f, 0.425f, R::Front);
    add ("RGBW Par R", par, 2, 9, 0.81f, 0.425f, R::Front);
    add ("Drum back L", back, 1, 1, 0.42f, 0.79f, R::Back, true);
    add ("Drum back R", back, 2, 1, 0.58f, 0.79f, R::Back, true);
    add ("Bar L", bar, 1, 25, 0.19f, 0.57f, R::Bar);
    add ("Bar R", bar, 2, 25, 0.81f, 0.57f, R::Bar);
    add ("Ignition", ign, 1, 17, 0.5f, 0.12f, R::Centre);
    add ("Head L", head, 1, 45, 0.31f, 0.79f, R::Head, true);
    add ("Head R", head, 2, 45, 0.69f, 0.79f, R::Head, true);
    return s;
}

void set (const Show& s, Preset& p, const juce::String& light, ChannelKind k, int v)
{
    const int f = fixtureNamed (s, light);
    if (f < 0) return;
    const auto& fx = s.fixtures[(size_t) f];
    const int i = s.typeOf (fx)->indexOfKind (k);
    if (i >= 0) p.values[(size_t) (fx.firstChannel() + i)] = (uint8_t) v;
}

void setFx (const Show& s, Preset& p, const juce::String& light, ChannelKind k, ChannelFx fx)
{
    const int f = fixtureNamed (s, light);
    if (f < 0) return;
    const auto& fix = s.fixtures[(size_t) f];
    const int i = s.typeOf (fix)->indexOfKind (k);
    if (i >= 0) p.fx[(size_t) (fix.firstChannel() + i)] = fx;
}

/** A light's channels in a look: "255 120 50 0". */
juce::String channels (const Show& s, const Preset& p, const juce::String& light)
{
    const int f = fixtureNamed (s, light);
    if (f < 0) return "no such light";
    const auto& fx = s.fixtures[(size_t) f];
    juce::StringArray v;
    for (int i = 0; i < s.typeOf (fx)->numChannels(); ++i) v.add (juce::String (p.values[(size_t) (fx.firstChannel() + i)]));
    return v.joinIntoString (" ");
}

bool sameValues (const Show& s, const Preset& a, const Preset& b)
{
    for (const auto& f : s.fixtures)
        for (int i = 0; i < s.typeOf (f)->numChannels(); ++i)
        {
            const auto c = (size_t) (f.firstChannel() + i);
            if (a.values[c] != b.values[c] || a.fx[c].shape != b.fx[c].shape) return false;
            if (a.fx[c].shape != FxShape::None && (a.fx[c].high != b.fx[c].high || a.fx[c].rate != b.fx[c].rate || std::abs (a.fx[c].phase - b.fx[c].phase) > 1.0e-3f))
                return false;
        }
    return true;
}

/** Puts a look into My looks (slot `n`, 0-based) and reads it, as the app does after an edit. */
const HandLook* putMine (Show& s, int n, const Preset& p)
{
    s.presets[(size_t) (kNumPresets + n)] = p;
    s.readHandLooks();
    return s.handLook (kNumPresets + n);
}

void testColours (int& failures)
{
    std::array<int, 4> c {};
    APP_CHECK (lookColourRgbw ("#FF8000", c) && c == (std::array<int, 4> { 255, 128, 0, 0 }));
    APP_CHECK (lookColourRgbw ("#10203040", c) && c == (std::array<int, 4> { 16, 32, 48, 64 }));
    APP_CHECK (lookColourRgbw ("red", c) && c == (std::array<int, 4> { 255, 0, 0, 0 }));
    APP_CHECK (! lookColourRgbw ("#12", c) && ! lookColourRgbw ("nonsense", c));
    APP_CHECK (hexLookColour (255, 128, 0) == "#FF8000" && hexLookColour (1, 2, 3, 4) == "#01020304");

    // a colour wheel: the named slot nearest to an exact colour (a dim red is still red)
    const auto band = bandRig();
    const auto& head = band.types[(size_t) typeNamed (band, "Moving head spot (12ch)")];
    APP_CHECK (nearestWheelSlot (head, { 120, 0, 0, 0 }) == 14);      // red
    APP_CHECK (nearestWheelSlot (head, { 0, 180, 140, 0 }) == 74);    // teal
    APP_CHECK (nearestWheelSlot (head, { 120, 0, 255, 0 }) == 64);    // purple
    APP_CHECK (nearestWheelSlot (head, { 255, 60, 0, 0 }) == 24);     // orange
    APP_CHECK (nearestWheelSlot (head, { 0, 0, 0, 255 }) == 4);       // white
    FixtureType noNames = head;
    noNames.wheel.clear();
    APP_CHECK (nearestWheelSlot (noNames, { 255, 0, 0, 0 }) < 0);

    // built for lights: an exact colour on the heads' wheel, on RGBW pars, with its white mixed in on an RGB par
    LookSpec spec;
    spec.ops.push_back ({ LookOp::Type::Colour, FixtureRole::Head, 'L', "#C80000", 255 });
    spec.ops.push_back ({ LookOp::Type::Colour, FixtureRole::Front, 'L', "#0AC85A1E", 200 });
    spec.ops.push_back ({ LookOp::Type::Colour, FixtureRole::Back, 'L', "#40000080", 255 });
    const auto p = band.renderSpec (spec);
    APP_CHECK (channels (band, p, "Head L").startsWith ("128 0 170 0 0 255 0 14 0"));
    APP_CHECK (channels (band, p, "RGBW Par L") == "200 10 200 90 30 0 0 0");
    APP_CHECK (channels (band, p, "Drum back L") == "255 192 128 128 0 0 0");
    // a slot or value for one type only: other heads leave it open
    LookSpec gobo;
    gobo.ops.push_back ({ LookOp::Type::Colour, FixtureRole::Head, 'L', "white", 255 });
    LookOp g;
    g.type = LookOp::Type::Set; g.role = FixtureRole::Head; g.side = 'L'; g.kind = ChannelKind::Gobo; g.value = 30; g.forType = "Some other head";
    gobo.ops.push_back (g);
    APP_CHECK (channels (band, band.renderSpec (gobo), "Head L").startsWith ("128 0 170 0 0 255 0 4 0"));
    gobo.ops.back().forType = "Moving head spot (12ch)";
    APP_CHECK (channels (band, band.renderSpec (gobo), "Head L").startsWith ("128 0 170 0 0 255 0 4 30"));
}

void testDemoRig (int& failures)
{
    // the demo rig's own looks, as My looks: read as intent and built back
    auto demo = Show::demoRig();
    const juce::StringArray names { "Warm wash", "Red chase", "Blue sweep", "Strobe hit", "Rainbow drift" };
    for (int i = 0; i < 5; ++i)
    {
        const auto* h = putMine (demo, i, demo.presets[(size_t) i]);
        APP_CHECK (h != nullptr);
        if (h == nullptr) continue;
        // (Rainbow drift: the colours drift with a phase for each channel of each par, which the rig's roles can't say;
        // each par's own steps, under its name, do)
        APP_CHECK (h->follows && h->reason.isEmpty());
        APP_CHECK (sameValues (demo, demo.renderHandLook (*h), demo.presets[(size_t) i]));
        if (! h->follows) std::printf ("  demo look %s: %s\n", names[i].toRawUTF8(), h->reason.toRawUTF8());
        if (i == 4) APP_CHECK (std::any_of (h->spec.ops.begin(), h->spec.ops.end(), [] (const LookOp& op) { return op.light.isNotEmpty(); }));
    }
    // the red chase runs across the stage: written as a chase, not as each par's own phase
    const auto* chase = demo.handLook (kNumPresets + 1);
    APP_CHECK (chase != nullptr && std::any_of (chase->spec.ops.begin(), chase->spec.ops.end(), [] (const LookOp& op) { return op.stagePhase; }));
    // nothing changes on the rig they were made on
    const auto before = demo.presets;
    demo.rebuildFactoryLooks();
    for (int i = 0; i < 5; ++i) APP_CHECK (samePreset (demo.presets[(size_t) (kNumPresets + i)], before[(size_t) (kNumPresets + i)]));
}

void testCommonPars (int& failures)
{
    // the cheap LED pars' channel modes the Patch page offers first: built-in pars, as many channels as their names
    // say, no two alike, fewest channels first, in every new show and rig
    const Show fresh;
    const auto common = Show::commonParTypes();
    APP_CHECK (common.size() >= 12 && common[0] == "RGB Par (3ch)");
    std::set<std::vector<ChannelKind>> seen;
    int last = 0;
    for (const auto& name : common)
    {
        const int t = typeNamed (fresh, name);
        APP_CHECK (t >= 0);
        if (t < 0) { std::printf ("  no built-in type %s\n", name.toRawUTF8()); continue; }
        const auto& type = fresh.types[(size_t) t];
        APP_CHECK (type.shape == FixtureShape::Par);
        APP_CHECK (name.contains ("(" + juce::String (type.numChannels()) + "ch)"));
        APP_CHECK (type.numChannels() >= last);
        last = type.numChannels();
        APP_CHECK (seen.insert (type.channels).second);
        // four of them in a row: a look written for the front lights lights them orange
        Show s;
        const int ti = typeNamed (s, name);
        int addr = 1;
        for (int i = 0; i < 4; ++i)
        {
            Fixture f;
            f.name = "Par " + juce::String (i + 1); f.typeIndex = ti; f.address = addr; f.x = 0.1f + 0.8f * (float) i / 3.0f;
            s.fixtures.push_back (f);
            addr += type.numChannels();
        }
        APP_CHECK (effectiveRole (s.fixtures[0], s.typeOf (s.fixtures[0])) == FixtureRole::Front);
        // an orange look on the front lights, as the factory looks write it
        LookSpec spec;
        spec.index = 0;
        for (char side : { 'L', 'R' })
        {
            LookOp op;
            op.type = LookOp::Type::Colour; op.role = FixtureRole::Front; op.side = side; op.colour = "orange";
            spec.ops.push_back (op);
        }
        const auto look = s.renderSpec (spec);
        const auto* orange = &look;
        APP_CHECK (lightsSomething (s, *orange));
        auto value = [&] (ChannelKind k)
        {
            const auto& ch = type.channels;
            const auto at = std::find (ch.begin(), ch.end(), k);
            return at == ch.end() ? -1 : (int) orange->values[(size_t) (s.fixtures[0].firstChannel() + (int) (at - ch.begin()))];
        };
        APP_CHECK (value (ChannelKind::Red) > 200 && value (ChannelKind::Blue) < 20);
        APP_CHECK (value (ChannelKind::Dimmer) != 0);
        APP_CHECK (value (ChannelKind::Program) <= 0);   // the mode channel at 0: DMX control
        if (value (ChannelKind::Red) <= 200 || value (ChannelKind::Dimmer) == 0)
            std::printf ("  %s orange: red %d dimmer %d\n", name.toRawUTF8(), value (ChannelKind::Red), value (ChannelKind::Dimmer));
    }
    // a new rig has them too
    Show withRig;
    withRig.addRig ("Club", false);
    for (const auto& name : common)
        APP_CHECK (std::any_of (withRig.rigs.back().types.begin(), withRig.rigs.back().types.end(), [&] (const FixtureType& t) { return t.name == name; }));
}

void testBandRig (int& failures)
{
    auto band = bandRig();
    // a still look: warm front, blue drums, red bars, the Ignition white and strobing, the heads blue with a gobo,
    // pointing in
    Preset still;
    still.name = "Hand made";
    still.fadeMs = 300.0f;
    for (auto* n : { "RGBW Par L", "RGBW Par R" }) { set (band, still, n, ChannelKind::Dimmer, 255); set (band, still, n, ChannelKind::Red, 255);
                                                     set (band, still, n, ChannelKind::Green, 140); set (band, still, n, ChannelKind::Blue, 40); set (band, still, n, ChannelKind::White, 200); }
    for (auto* n : { "Drum back L", "Drum back R" }) { set (band, still, n, ChannelKind::Dimmer, 200); set (band, still, n, ChannelKind::Blue, 255); }
    for (auto* n : { "Bar L", "Bar R" }) { set (band, still, n, ChannelKind::Dimmer, 255); set (band, still, n, ChannelKind::Red, 255); }
    for (auto k : { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White }) set (band, still, "Ignition", k, 255);
    set (band, still, "Ignition", ChannelKind::Strobe, 180);
    for (auto* n : { "Head L", "Head R" }) { set (band, still, n, ChannelKind::Dimmer, 255); set (band, still, n, ChannelKind::ColorWheel, 54);
                                             set (band, still, n, ChannelKind::Gobo, 30); set (band, still, n, ChannelKind::Tilt, 60); }
    set (band, still, "Head L", ChannelKind::Pan, 100);
    set (band, still, "Head R", ChannelKind::Pan, 156);
    const auto* h = putMine (band, 0, still);
    APP_CHECK (h != nullptr && h->follows && h->rig == "Our rig");
    if (h != nullptr)
    {
        APP_CHECK (sameValues (band, band.renderHandLook (*h), still));
        APP_CHECK (band.renderHandLook (*h).fadeMs == 300.0f && band.renderHandLook (*h).name == "Hand made");
        // the front's colour is the look colour "warm", the gobo only for this kind of head
        APP_CHECK (std::any_of (h->spec.ops.begin(), h->spec.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Colour && op.colour == "warm"; }));
        APP_CHECK (std::any_of (h->spec.ops.begin(), h->spec.ops.end(), [] (const LookOp& op) { return op.kind == ChannelKind::Gobo && op.forType == "Moving head spot (12ch)"; }));
    }

    // an exact colour, and a chase across the whole stage on the dimmers (the drum pars' too)
    Preset chase;
    chase.name = "Teal chase";
    const auto phases = band.stagePhases (0);
    for (const auto& f : band.fixtures)
    {
        set (band, chase, f.name, ChannelKind::Dimmer, 0);
        setFx (band, chase, f.name, ChannelKind::Dimmer, { FxShape::Pulse, 255, 1.0f, phases[(size_t) fixtureNamed (band, f.name)] });
        set (band, chase, f.name, ChannelKind::Red, 10);
        set (band, chase, f.name, ChannelKind::Green, 200);
        set (band, chase, f.name, ChannelKind::Blue, 90);
        set (band, chase, f.name, ChannelKind::White, 30);
        set (band, chase, f.name, ChannelKind::ColorWheel, 74);
    }
    const auto* hc = putMine (band, 1, chase);
    APP_CHECK (hc != nullptr && hc->follows);
    if (hc != nullptr)
    {
        APP_CHECK (sameValues (band, band.renderHandLook (*hc), chase));
        APP_CHECK (std::any_of (hc->spec.ops.begin(), hc->spec.ops.end(), [] (const LookOp& op) { return op.type == LookOp::Type::Colour && op.colour == "#0AC85A1E"; }));
        APP_CHECK (std::any_of (hc->spec.ops.begin(), hc->spec.ops.end(), [] (const LookOp& op) { return op.stagePhase && op.spread == 0; }));
    }

    // two lights on the same side, different: their kind and side can't say it, the second one's own steps (by its
    // name) do, so the look follows the rig
    auto two = band;
    two.fixtures[(size_t) fixtureNamed (two, "RGBW Par R")].x = 0.3f;   // both front pars on the left now
    Preset odd;
    odd.name = "Odd";
    set (two, odd, "RGBW Par L", ChannelKind::Dimmer, 255);
    set (two, odd, "RGBW Par L", ChannelKind::Red, 255);
    set (two, odd, "RGBW Par R", ChannelKind::Dimmer, 255);
    set (two, odd, "RGBW Par R", ChannelKind::Blue, 255);
    const auto* ho = putMine (two, 2, odd);
    APP_CHECK (ho != nullptr && ho->follows && ho->reason.isEmpty());
    if (ho != nullptr)
    {
        APP_CHECK (sameValues (two, two.renderHandLook (*ho), odd));
        APP_CHECK (std::any_of (ho->spec.ops.begin(), ho->spec.ops.end(), [] (const LookOp& op) { return op.light == "RGBW Par R"; }));
        APP_CHECK (std::none_of (ho->spec.ops.begin(), ho->spec.ops.end(), [] (const LookOp& op) { return op.light == "RGBW Par L"; }));
        // the same on this rig when the patch changes
        two.rebuildFactoryLooks();
        APP_CHECK (sameValues (two, two.presets[(size_t) (kNumPresets + 2)], odd));
        // a rig without that light: its kind and side's steps light the others (no light by that name: nobody)
        auto other = two;
        other.renameFixture (fixtureNamed (other, "RGBW Par R"), "Front 2");
        const auto here = other.renderHandLook (*other.handLook (kNumPresets + 2));
        const auto& f2 = other.fixtures[(size_t) fixtureNamed (other, "Front 2")];
        const auto* t2 = other.typeOf (f2);
        APP_CHECK (here.values[(size_t) (f2.firstChannel() + t2->indexOfKind (ChannelKind::Red))] == 255);
        APP_CHECK (here.values[(size_t) (f2.firstChannel() + t2->indexOfKind (ChannelKind::Blue))] == 0);
    }

    // lights a group of the band's lights the same way: the steps by the group's name, so they land on its lights on
    // any rig
    {
        auto g = two;
        auto copy = g.fixtures[(size_t) fixtureNamed (g, "RGBW Par R")];
        copy.name = "RGBW Par R2";
        copy.address = 200;
        copy.x = 0.32f;
        g.fixtures.push_back (copy);
        APP_CHECK (g.addGroup ("Blues", { fixtureNamed (g, "RGBW Par R"), fixtureNamed (g, "RGBW Par R2") }) == 0);
        Preset blues;
        blues.name = "Blues";
        set (g, blues, "RGBW Par L", ChannelKind::Dimmer, 255);
        set (g, blues, "RGBW Par L", ChannelKind::Red, 255);
        for (auto* n : { "RGBW Par R", "RGBW Par R2" }) { set (g, blues, n, ChannelKind::Dimmer, 255); set (g, blues, n, ChannelKind::Blue, 255); }
        const auto* hb = putMine (g, 4, blues);
        APP_CHECK (hb != nullptr && hb->follows);
        if (hb != nullptr)
        {
            APP_CHECK (sameValues (g, g.renderHandLook (*hb), blues));
            APP_CHECK (std::any_of (hb->spec.ops.begin(), hb->spec.ops.end(), [] (const LookOp& op) { return op.group == "Blues"; }));
            APP_CHECK (std::none_of (hb->spec.ops.begin(), hb->spec.ops.end(), [] (const LookOp& op) { return op.light.isNotEmpty(); }));
            // the group holds another light now: the look's blue goes there
            g.setGroupLights (0, { fixtureNamed (g, "RGBW Par L") });
            const auto moved = g.renderHandLook (*g.handLook (kNumPresets + 4));
            const auto& fl = g.fixtures[(size_t) fixtureNamed (g, "RGBW Par L")];
            APP_CHECK (moved.values[(size_t) (fl.firstChannel() + g.typeOf (fl)->indexOfKind (ChannelKind::Blue))] == 255);
        }
        // saved and read back: the steps' lights and groups come along
        Show again;
        juce::String e;
        APP_CHECK (Show::fromVar (g.toVar(), again, e));
        const auto* ha = again.handLook (kNumPresets + 4);
        APP_CHECK (ha != nullptr && std::any_of (ha->spec.ops.begin(), ha->spec.ops.end(), [] (const LookOp& op) { return op.group == "Blues"; }));
    }

    // a light whose type has a kind of channel twice (a pixel bar's segments): only the first can be named
    {
        auto pixels = band;
        FixtureType seg;
        seg.name = "Pixel bar 2 segments";
        seg.shape = FixtureShape::Bar;
        seg.channels = { ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue };
        pixels.types.push_back (seg);
        pixels.fixtures[(size_t) fixtureNamed (pixels, "Bar L")].typeIndex = (int) pixels.types.size() - 1;
        Preset p;
        p.name = "Segments";
        const auto& f = pixels.fixtures[(size_t) fixtureNamed (pixels, "Bar L")];
        p.values[(size_t) f.firstChannel()] = 255;
        p.values[(size_t) f.firstChannel() + 5] = 255;
        const auto* hp = putMine (pixels, 3, p);
        APP_CHECK (hp != nullptr && ! hp->follows && hp->reason == "Bar L has channels only that light knows");
    }

    // edited again: read again (the lock stays)
    band.setKeepAsMade (kNumPresets, true);
    set (band, band.presets[(size_t) kNumPresets], "Bar L", ChannelKind::Red, 100);
    band.readHandLooks();
    const auto* again = band.handLook (kNumPresets);
    APP_CHECK (again != nullptr && again->keep && again->made.values == band.presets[(size_t) kNumPresets].values);
    band.setKeepAsMade (kNumPresets, false);
}

void testLockAndOtherRigs (int& failures)
{
    auto band = bandRig();
    // a red front, blue bars, heads pointing at the drummer with a gobo
    Preset look;
    look.name = "Heads star red";
    for (auto* n : { "RGBW Par L", "RGBW Par R" }) { set (band, look, n, ChannelKind::Dimmer, 255); set (band, look, n, ChannelKind::Red, 255); }
    for (auto* n : { "Bar L", "Bar R" }) { set (band, look, n, ChannelKind::Dimmer, 255); set (band, look, n, ChannelKind::Blue, 255); }
    putMine (band, 0, look);
    // only the heads
    Preset heads;
    heads.name = "Heads purple";
    for (auto* n : { "Head L", "Head R" }) { set (band, heads, n, ChannelKind::Dimmer, 255); set (band, heads, n, ChannelKind::ColorWheel, 64); set (band, heads, n, ChannelKind::Tilt, 40); }
    putMine (band, 1, heads);
    // locked: never built again on this rig, even when a light moves
    band.setKeepAsMade (kNumPresets, true);
    APP_CHECK (band.handLook (kNumPresets)->keep);
    band.fixtures[(size_t) fixtureNamed (band, "RGBW Par L")].x = 0.1f;
    band.rebuildFactoryLooks();
    APP_CHECK (samePreset (band.presets[(size_t) kNumPresets], look));
    // the one that follows is built for the moved light (here: the same, the par is still on the left)
    APP_CHECK (sameValues (band, band.presets[(size_t) kNumPresets + 1], heads));
    band.fixtures[(size_t) fixtureNamed (band, "RGBW Par L")].x = 0.19f;
    band.rebuildFactoryLooks();

    // a smaller rig: two RGB pars in front, no bars, no heads
    const int small = band.addRig ("Club", false);
    APP_CHECK (band.rigs.size() == 2 && band.rigs[(size_t) small].name == "Club" && band.rigName() == "Our rig");
    APP_CHECK (band.useRig (small));
    APP_CHECK (band.rigName() == "Club" && band.fixtures.empty());
    for (int i = 0; i < 2; ++i)
    {
        Fixture f;
        f.name = i == 0 ? "Club L" : "Club R";
        f.typeIndex = typeNamed (band, "RGB Par (3ch)");
        f.address = 1 + 3 * i;
        f.x = i == 0 ? 0.25f : 0.75f;
        band.fixtures.push_back (f);
    }
    band.rebuildFactoryLooks();
    // the locked look: its own rig's... not here: Hedron's version (the front red; the bars' blue doesn't land on the
    // front pars, they have their own colour in it)
    APP_CHECK (channels (band, band.presets[(size_t) kNumPresets], "Club L") == "255 0 0");
    APP_CHECK (channels (band, band.presets[(size_t) kNumPresets], "Club R") == "255 0 0");
    // the heads' look on the lights that stand in for them (no bars: the front pars), named for them
    APP_CHECK (channels (band, band.presets[(size_t) kNumPresets + 1], "Club L") == "150 0 255");
    APP_CHECK (band.presets[(size_t) kNumPresets + 1].name == "Front purple");
    // a bars-only look lands on the front pars
    {
        auto back = band;
        back.useRig (0);
        Preset bars;
        bars.name = "Bars teal";
        for (auto* n : { "Bar L", "Bar R" }) { set (back, bars, n, ChannelKind::Dimmer, 255); set (back, bars, n, ChannelKind::Green, 200); set (back, bars, n, ChannelKind::Blue, 160); }
        putMine (back, 2, bars);
        back.useRig (1);
        APP_CHECK (channels (back, back.presets[(size_t) kNumPresets + 2], "Club R") == "0 200 160");
    }
    // fronts off and bars red, on a rig without bars: the red goes to the front pars (they have nothing of their own)
    // and a chase from dark on the dimmers: on pars without a dimmer the chase runs on their colour
    {
        auto back = band;
        back.useRig (0);
        Preset barsOnly;
        barsOnly.name = "Bars red, front off";
        for (auto* n : { "RGBW Par L", "RGBW Par R" }) { set (back, barsOnly, n, ChannelKind::Red, 255); }
        for (auto* n : { "Bar L", "Bar R" }) { set (back, barsOnly, n, ChannelKind::Dimmer, 120); set (back, barsOnly, n, ChannelKind::Red, 255); }
        putMine (back, 3, barsOnly);
        Preset chase;
        chase.name = "Red chase";
        const auto phases = back.stagePhases (0);
        for (auto* n : { "RGBW Par L", "RGBW Par R" })
        {
            set (back, chase, n, ChannelKind::Red, 255);
            setFx (back, chase, n, ChannelKind::Dimmer, { FxShape::Pulse, 230, 1.0f, phases[(size_t) fixtureNamed (back, n)] });
        }
        const auto* hc = putMine (back, 4, chase);
        APP_CHECK (hc != nullptr && hc->follows);
        back.useRig (1);
        APP_CHECK (channels (back, back.presets[(size_t) kNumPresets + 3], "Club L") == "120 0 0");
        const auto& p = back.presets[(size_t) kNumPresets + 4];
        const auto& l = back.fixtures[(size_t) fixtureNamed (back, "Club L")];
        APP_CHECK (channels (back, p, "Club L") == "0 0 0" && p.fx[(size_t) l.firstChannel()].shape == FxShape::Pulse && p.fx[(size_t) l.firstChannel()].high == 230);
    }
    // the gig check's list: the locked look is made for another rig
    auto elsewhere = band.looksMadeElsewhere();
    APP_CHECK (elsewhere.size() == 1 && elsewhere[0].index == kNumPresets && elsewhere[0].rig == "Our rig" && ! elsewhere[0].dark);

    // an empty rig: the locked look is dark there (no lights at all)
    const int empty = band.addRig ("Empty", false);
    band.useRig (empty);
    elsewhere = band.looksMadeElsewhere();
    APP_CHECK (elsewhere.size() == 1 && elsewhere[0].dark);
    APP_CHECK (band.presets[(size_t) kNumPresets].name == "Heads star red");   // dark, but still there by name

    // back on its own rig: as made, to the value, and the factory looks as they were
    band.useRig (0);
    APP_CHECK (samePreset (band.presets[(size_t) kNumPresets], look));
    APP_CHECK (sameValues (band, band.presets[(size_t) kNumPresets + 1], heads));
    APP_CHECK (band.fixtures.size() == 9 && band.rigs[1].fixtures.size() == 2);

    // rename and delete
    APP_CHECK (! band.renameRig (1, "Empty"));                   // taken
    APP_CHECK (band.renameRig (1, "Small club"));
    APP_CHECK (band.rigIndex ("Small club") == 1 && band.rigIndex ("Club") < 0);
    APP_CHECK (band.freeRigName ("Small club") == "Small club 2" && band.freeRigName ("") == "New rig");
    band.useRig (2);
    APP_CHECK (band.removeRig (2));                              // the one in use: the first other one plays
    APP_CHECK (band.rigs.size() == 2 && band.rigName() == "Our rig" && band.fixtures.size() == 9);
    APP_CHECK (band.removeRig (1) && ! band.removeRig (0));     // never the last
    APP_CHECK (band.rigs.size() == 1);
}

void testPadsAndFiles (int& failures)
{
    // the band show (the factory library) on the band's rig, with a pad set up by hand
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show band;
    juce::String err;
    APP_CHECK (Show::fromVar (root, band, err));
    // a set from before rigs: one, called "Our rig"; saved again it has no rig list (an older Hedron reads it as it was)
    APP_CHECK (band.rigs.size() == 1 && band.rigName() == "Our rig" && band.activeRig == 0);
    APP_CHECK (band.handLooks.empty());
    {
        const auto text = juce::JSON::toString (band.toVar());
        APP_CHECK (! text.contains ("\"rigs\"") && ! text.contains ("\"hand\"") && ! text.contains ("\"rigFixtures\""));
        Show again;
        APP_CHECK (Show::fromVar (band.toVar(), again, err));
        APP_CHECK (juce::JSON::toString (again.toVar()) == text);
    }
    band.rebuildFactoryLooks();
    const auto factory = band.presets;
    int pad = -1;
    for (int i = 0; i < kNumFlashes && pad < 0; ++i) if (band.flashes[(size_t) i].isEmpty()) pad = i;
    APP_CHECK (pad >= 0);
    band.flashes[(size_t) pad] = { "Hand pad", 3, { 0, 1 }, false };
    // a look of mine, locked
    Preset mine;
    mine.name = "Mine";
    set (band, mine, band.fixtures[0].name, ChannelKind::Dimmer, 255);
    set (band, mine, band.fixtures[0].name, ChannelKind::Red, 200);
    putMine (band, 5, mine);
    band.setKeepAsMade (kNumPresets + 5, true);

    // a second rig: a copy of this one, moved around; the pad takes the same lights there
    const int copy = band.addRig ("Festival", true);
    band.useRig (copy);
    APP_CHECK (band.flashes[(size_t) pad].fixtures == (std::vector<int> { 0, 1 }));   // the same lights, by name
    band.flashes[(size_t) pad].fixtures = { 2 };                 // set up differently there (by hand: the app reads it after the edit)
    band.readHandPads();
    APP_CHECK (band.flashes[(size_t) pad].handRigs.count ("Festival") == 1);
    // the factory looks are the same on a copy of the rig
    for (int i = 0; i < kNumPresets; ++i) APP_CHECK (samePreset (band.presets[(size_t) i], factory[(size_t) i]));

    // saved and loaded: the rigs, which one plays, the pad's lights on each, the locked look
    Show loaded;
    APP_CHECK (Show::fromVar (band.toVar(), loaded, err));
    APP_CHECK (loaded.rigs.size() == 2 && loaded.rigName() == "Festival" && loaded.activeRig == 1);
    APP_CHECK (loaded.rigs[0].name == "Our rig" && loaded.rigs[0].fixtures.size() == band.fixtures.size());
    APP_CHECK (loaded.flashes[(size_t) pad].fixtures == (std::vector<int> { 2 }));
    APP_CHECK (loaded.flashes[(size_t) pad].rigFixtures["Our rig"] == (std::vector<int> { 0, 1 }));
    const auto* lh = loaded.handLook (kNumPresets + 5);
    APP_CHECK (lh != nullptr && lh->keep && lh->rig == "Our rig" && samePreset (lh->made, mine));
    // loading changes nothing in the looks
    {
        auto rebuilt = loaded;
        rebuilt.rebuildFactoryLooks();
        for (int i = 0; i < kAllPresets; ++i) APP_CHECK (samePreset (rebuilt.presets[(size_t) i], band.presets[(size_t) i]));
    }
    // an older Hedron (or the plugin) reads the rig in use as the show's lights
    {
        const auto v = band.toVar();
        APP_CHECK (v.getProperty ("fixtures", {}).getArray()->size() == (int) band.fixtures.size());
        APP_CHECK (v.getProperty ("rigs", {}).getArray()->size() == 2);
    }
    // back to the first rig: the pad's own lights there
    loaded.useRig (0);
    APP_CHECK (loaded.flashes[(size_t) pad].fixtures == (std::vector<int> { 0, 1 }));
    APP_CHECK (samePreset (loaded.presets[(size_t) kNumPresets + 5], mine));
    // a rig the pad was never set up for: the lights with the same role and side
    const int fresh = loaded.addRig ("Small", false);
    loaded.useRig (fresh);
    APP_CHECK (loaded.flashes[(size_t) pad].fixtures.empty());   // no lights there yet
    loaded.useRig (0);
    APP_CHECK (loaded.flashes[(size_t) pad].fixtures == (std::vector<int> { 0, 1 }));
    // the light show alone (the .hedron export): the rig in use only
    {
        const auto alone = loaded.withRigInUseOnly();
        APP_CHECK (alone.rigs.size() == 1 && alone.rigName() == "Our rig");
        const auto text = juce::JSON::toString (alone.toVar());
        APP_CHECK (! text.contains ("\"rigs\"") && ! text.contains ("\"rigFixtures\""));
        Show back;
        APP_CHECK (Show::fromVar (alone.toVar(), back, err) && back.rigs.size() == 1);
    }
    // the light show file the click-through imports (two rigs, written by hand)
    {
        juce::var v;
        APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("two-rigs.hedron").loadFileAsString(), v).wasOk());
        Show two;
        APP_CHECK (Show::fromVar (v, two, err) && two.rigs.size() == 2 && two.rigName() == "Our rig" && two.fixtures.size() == 9);
        APP_CHECK (two.useRig (1) && two.fixtures.size() == 2 && two.typeOf (two.fixtures[0])->name == "RGB Par (3ch)");
    }
    // a list without the one in use marked (written by hand): the show's lights come first, as "Our rig"
    {
        auto v = loaded.toVar();
        juce::Array<juce::var> list;
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", "Other");
        list.add (juce::var (o));
        v.getDynamicObject()->setProperty ("rigs", list);
        Show odd;
        APP_CHECK (Show::fromVar (v, odd, err) && odd.rigs.size() == 2 && odd.rigName() == "Our rig" && odd.rigs[1].name == "Other");
    }
}

/** The band's pads (set up by hand) on a venue rig that's made empty and patched afterwards, as at a venue. */
void testHandPadsOnAnotherRig (int& failures)
{
    Show s = bandRig();
    s.rebuildFactoryLooks();
    const int front = s.fixtures.empty() ? -1 : 0;
    APP_CHECK (front == 0);
    auto idx = [&s] (const char* name) { return fixtureNamed (s, name); };
    const int drumL = idx ("Drum back L"), barR = idx ("Bar R"), headL = idx ("Head L"), headR = idx ("Head R");
    APP_CHECK (drumL >= 0 && barR >= 0 && headL >= 0 && headR >= 0);
    std::vector<int> every;
    for (int i = 0; i < (int) s.fixtures.size(); ++i) every.push_back (i);
    // the pads' look: white on every light (one of My looks, so it follows the rig too)
    Preset white;
    white.name = "All white";
    for (const auto& f : s.fixtures)
        for (auto k : { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue, ChannelKind::White })
            set (s, white, f.name, k, 255);
    APP_CHECK (putMine (s, 7, white) != nullptr);
    const int look = kNumPresets + 7;
    s.flashes[0] = { "Blinder", look, every, false };
    s.flashes[1] = { "Drum L white", look, { drumL }, false };
    s.flashes[2] = { "Bar R bright", look, { barR }, false };
    s.flashes[3] = { "Heads white", look, { headL, headR }, false };
    s.readHandPads();   // (what the app does after every edit; a set from before rigs reads them here when it loads)
    APP_CHECK (s.flashes[0].homeAll && s.flashes[1].home.size() == 1 && s.flashes[1].handRigs.count ("Our rig") == 1);

    // a new rig, empty: the pads have nothing to light yet
    const int venue = s.addRig ("Venue", false);
    APP_CHECK (s.useRig (venue));
    for (int i = 0; i < 4; ++i) APP_CHECK (s.flashes[(size_t) i].fixtures.empty());
    // the venue's lights patched afterwards (the patch page changes the patch, then everything is built again)
    for (int i = 0; i < 4; ++i)
    {
        Fixture f;
        f.name = juce::String ("Venue par ") + juce::String (i + 1);
        f.typeIndex = typeNamed (s, "RGB Par (3ch)");
        f.address = 1 + 3 * i;
        f.x = 0.15f + 0.23f * (float) i;
        s.fixtures.push_back (f);
    }
    s.readHandPads();
    s.rebuildFactoryLooks();
    APP_CHECK (s.flashes[0].fixtures == (std::vector<int> { 0, 1, 2, 3 }));            // every light
    APP_CHECK (! s.flashes[1].fixtures.empty());                                        // the drum light: the nearest role, on the left
    for (int f : s.flashes[1].fixtures) APP_CHECK (fixtureSide (s.fixtures[(size_t) f]) != 'R');
    APP_CHECK (! s.flashes[2].fixtures.empty());
    for (int f : s.flashes[2].fixtures) APP_CHECK (fixtureSide (s.fixtures[(size_t) f]) != 'L');
    APP_CHECK (! s.flashes[3].fixtures.empty());                                        // heads: their stand-ins
    // pressing them lights something here
    for (int i = 0; i < 4; ++i)
    {
        Engine e;
        DmxFrame off {}, on {};
        ChannelMask mask {};
        Engine::Clock c;
        c.dtSeconds = 0.02;
        e.compute (s, mask, 1.0f, false, c, off);
        e.setFlash (i, true);
        e.compute (s, mask, 1.0f, false, c, on);
        APP_CHECK (on != off);
    }

    // one more light later: the pads take it as well (all lights; a light in the drum pad's place)
    {
        Fixture f;
        f.name = "Venue wash";
        f.typeIndex = typeNamed (s, "RGB Par (3ch)");
        f.address = 20;
        f.x = 0.5f;
        s.fixtures.push_back (f);
        s.rebuildFactoryLooks();
        APP_CHECK (s.flashes[0].fixtures.size() == 5);
    }

    // set up by hand at the venue: kept there, also when the patch changes again
    APP_CHECK (s.flashes[1].fixtures != (std::vector<int> { 0 }));
    s.flashes[1].fixtures = { 0 };
    s.readHandPads();
    APP_CHECK (s.flashes[1].handRigs.count ("Venue") == 1);
    s.fixtures[4].x = 0.4f;
    s.rebuildFactoryLooks();
    APP_CHECK (s.flashes[1].fixtures == (std::vector<int> { 0 }));
    // home again: the band's own lights; and back to the venue: as set there
    APP_CHECK (s.useRig (0));
    APP_CHECK (s.flashes[1].fixtures == (std::vector<int> { drumL }) && s.flashes[3].fixtures == (std::vector<int> { headL, headR }));
    APP_CHECK (s.flashes[0].fixtures == every);
    APP_CHECK (s.useRig (venue));
    APP_CHECK (s.flashes[1].fixtures == (std::vector<int> { 0 }) && s.flashes[0].fixtures.size() == 5);

    // saved and opened again (on the venue rig): the same, and the band's rig still has its own lights
    Show back;
    juce::String err;
    APP_CHECK (Show::fromVar (s.toVar(), back, err));
    back.rebuildFactoryLooks();
    APP_CHECK (back.flashes[1].fixtures == (std::vector<int> { 0 }) && back.flashes[0].fixtures.size() == 5);
    APP_CHECK (back.flashes[2].fixtures == s.flashes[2].fixtures);
    APP_CHECK (back.useRig (0) && back.flashes[1].fixtures == (std::vector<int> { drumL }));
    // a set saved by the first rigs build (lights per rig, nothing about where they were set): worked out again
    {
        auto v = s.toVar();
        for (auto& fv : *v.getProperty ("flashes", {}).getArray())
            if (auto* o = fv.getDynamicObject()) { o->removeProperty ("home"); o->removeProperty ("homeAll"); o->removeProperty ("handRigs"); }
        Show old;
        APP_CHECK (Show::fromVar (v, old, err));
        // saved on the venue rig: the first rig is where they were set, the venue's lights are worked out again
        APP_CHECK (old.rigName() == "Venue" && old.flashes[1].handRigs == (std::set<juce::String> { "Our rig" }));
        APP_CHECK (old.flashes[1].home.size() == 1 && old.flashes[1].home[0].name == "Drum back L" && old.flashes[0].homeAll);
        old.rebuildFactoryLooks();
        APP_CHECK (old.flashes[0].fixtures.size() == 5 && old.flashes[3].fixtures == s.flashes[3].fixtures);
        APP_CHECK (old.useRig (0) && old.flashes[1].fixtures == (std::vector<int> { drumL }) && old.flashes[0].fixtures == every);
        // saved on the first rig: read from there
        Show onFirst;
        APP_CHECK (Show::fromVar (back.toVar(), onFirst, err) && onFirst.rigName() == "Our rig");
        auto v2 = onFirst.toVar();
        for (auto& fv : *v2.getProperty ("flashes", {}).getArray())
            if (auto* o = fv.getDynamicObject()) { o->removeProperty ("home"); o->removeProperty ("homeAll"); o->removeProperty ("handRigs"); }
        Show old2;
        APP_CHECK (Show::fromVar (v2, old2, err) && old2.flashes[1].handRigs == (std::set<juce::String> { "Our rig" }) && old2.flashes[1].rigFixtures.empty());
        APP_CHECK (old2.useRig (1));
        APP_CHECK (! old2.flashes[1].fixtures.empty() && old2.flashes[0].fixtures.size() == 5);
    }
}

void testPlaces (int& failures)
{
    Show s = bandRig();
    s.addRig ("Club", false);
    juce::String missing;
    APP_CHECK (app::rigForPlace (s, {}, &missing) == 0 && missing.isEmpty());
    APP_CHECK (app::rigForPlace (s, "Club", &missing) == 1 && missing.isEmpty());
    APP_CHECK (app::rigForPlace (s, "Festival", &missing) == 0 && missing == "Festival");

    // a place remembers its rig in the settings (a place without one writes nothing new)
    auto places = exampleLayouts();
    places[0].rig = "Club";
    const auto back = app::layoutsFromVar (app::layoutsToVar (places));
    APP_CHECK (back.size() == places.size() && back[0].rig == "Club" && back[1].rig.isEmpty());
    APP_CHECK (! juce::JSON::toString (app::layoutsToVar (exampleLayouts())).contains ("\"rig\""));
    // and its brightness limit (full writes nothing)
    places[1].lightLimit = 0.7f;
    places[2].lightLimit = 0.35f;
    const auto limits = app::layoutsFromVar (app::layoutsToVar (places));
    APP_CHECK (limits[0].lightLimit == 1.0f && std::abs (limits[1].lightLimit - 0.7f) < 1.0e-4f && std::abs (limits[2].lightLimit - 0.35f) < 1.0e-4f);
    APP_CHECK (! juce::JSON::toString (app::layoutsToVar (exampleLayouts())).contains ("lightLimit"));

    // the gig check: the place's rig the set doesn't have; looks made for another rig
    ShowSet set;
    app::GigInput in;
    in.deviceOpen = true;
    in.deviceName = in.wantedDevice = "X";
    in.numOutputs = 2;
    in.exists = [] (const juce::File&) { return true; };
    in.rigs = 2;
    in.rigName = "Our rig";
    in.placeRigMissing = "Festival";
    in.looksForOtherRigs = { "My A1 Mine (Club)" };
    OutputLayout here;
    here.name = "Concert";
    auto items = app::gigCheck (set, here, {}, in);
    auto says = [&items] (const juce::String& text)
    {
        return std::any_of (items.begin(), items.end(), [&text] (const app::GigItem& g) { return g.text.contains (text) && g.level == app::GigItem::Level::Advice; });
    };
    APP_CHECK (says ("\"Concert\" plays with the light rig \"Festival\", which this set doesn't have: the lights play as \"Our rig\"."));
    APP_CHECK (says ("1 of My looks is made for another rig and kept as made there: My A1 Mine (Club). Here Hedron plays its own version of it."));
    in.looksDarkHere = { "My A1 Mine" };
    items = app::gigCheck (set, here, {}, in);
    APP_CHECK (says ("It stays dark here."));
}
/** Groups of lights: the ones made from the kinds of lights, the band's own, renamed and removed lights, the set
    file, and other rigs. */
void testGroups (int& failures)
{
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show s;
    juce::String err;
    APP_CHECK (Show::fromVar (root, s, err));
    const int n = (int) s.fixtures.size();
    APP_CHECK (n >= 6);

    // made from the kinds of lights: All (left to right), each kind and its sides
    const auto autos = s.autoGroups();
    APP_CHECK (! autos.empty() && autos.front().name == "All" && (int) autos.front().lights.size() == n);
    for (size_t k = 1; k < autos.front().lights.size(); ++k)
        APP_CHECK (s.fixtures[(size_t) autos.front().lights[k - 1]].x <= s.fixtures[(size_t) autos.front().lights[k]].x);
    juce::StringArray autoNames;
    for (const auto& a : autos) autoNames.add (a.name);
    APP_CHECK (autoNames.contains ("Front") && autoNames.contains ("Front L") && autoNames.contains ("Front R"));
    APP_CHECK (autoNames.contains ("Bars") && autoNames.contains ("Drums"));
    APP_CHECK (! autoNames.contains ("Centre L"));
    for (const auto& a : autos)
        for (int i : a.lights)
        {
            const auto& f = s.fixtures[(size_t) i];
            if (a.name == "Front L") APP_CHECK (effectiveRole (f, s.typeOf (f)) == FixtureRole::Front && fixtureSide (f) == 'L');
        }
    APP_CHECK (Show::isAutoGroupName ("front l") && Show::isAutoGroupName ("ALL") && Show::isAutoGroupName (" Heads R "));
    APP_CHECK (! Show::isAutoGroupName ("Singer special") && ! Show::isAutoGroupName ("Front 2"));
    APP_CHECK (s.groupLights ("Front L") == s.groupLights ("front l"));
    APP_CHECK (s.groupLights ("nothing").empty());

    // the band's own
    APP_CHECK (s.groups.empty());
    APP_CHECK (s.addGroup ("Front", { 0 }) == -1);            // a kinds-of-lights name
    APP_CHECK (s.addGroup ("  ", { 0 }) == -1);
    const int singer = s.addGroup ("Singer special", { 2, 0 });
    APP_CHECK (singer == 0);
    APP_CHECK (s.groupLights (singer) == (std::vector<int> { 2, 0 }));       // in the order given
    APP_CHECK (s.addGroup ("singer SPECIAL", { 1 }) == -1);   // taken (case doesn't matter)
    APP_CHECK (s.freeGroupName ("Singer special") == "Singer special 2" && s.freeGroupName ("Front") == "Front 2" && s.freeGroupName ("") == "Group");
    APP_CHECK (s.groupsOf (0).contains ("Singer special") && ! s.groupsOf (1).contains ("Singer special"));
    APP_CHECK (! s.groupsOf (0).contains ("All"));
    const int outer = s.addGroup ("Outer", { n - 1, 0 });
    APP_CHECK (outer == 1);
    s.setGroupLights (outer, s.stageOrder (s.groupLights (outer)));
    APP_CHECK (s.fixtures[(size_t) s.groupLights (outer)[0]].x <= s.fixtures[(size_t) s.groupLights (outer)[1]].x);
    s.moveGroup (outer, 0);
    APP_CHECK (s.groups[0].name == "Outer" && s.groups[1].name == "Singer special");
    s.moveGroup (0, 1);
    APP_CHECK (s.groups[0].name == "Singer special");
    APP_CHECK (! s.renameGroup (0, "Outer") && ! s.renameGroup (0, "Bars") && ! s.renameGroup (0, ""));
    APP_CHECK (s.renameGroup (0, "Singer") && s.groupIndex ("singer") == 0);
    APP_CHECK (s.renameGroup (0, "Singer special"));

    // a light renamed stays in its groups; one removed leaves them, and the rest keep their lights
    const auto oldName = s.fixtures[0].name;
    s.renameFixture (0, "Spot");
    APP_CHECK (s.groupLights (0) == (std::vector<int> { 2, 0 }));
    APP_CHECK (s.groups[0].lights[s.rigName()].contains ("Spot") && ! s.groups[0].lights[s.rigName()].contains (oldName));
    s.renameFixture (0, oldName);
    {
        // two lights of one name: renaming one keeps both in the group
        Show d = s;
        const auto twin = d.fixtures[2].name;
        d.renameFixture (0, twin);
        APP_CHECK (d.groupLights (0) == (std::vector<int> { 0, 2 }) || d.groupLights (0) == (std::vector<int> { 2, 0 }));
        d.renameFixture (0, "Spot");
        const auto after = d.groupLights (0);
        APP_CHECK (after.size() == 2 && std::find (after.begin(), after.end(), 0) != after.end() && std::find (after.begin(), after.end(), 2) != after.end());
    }
    {
        Show r = s;
        r.removeFixtures ({ 0 });
        APP_CHECK (r.groupLights (r.groupIndex ("Singer special")) == (std::vector<int> { 1 }));   // light 2 is light 1 now
        APP_CHECK (r.groupLights (r.groupIndex ("Outer")).size() == 1);
    }

    // the set file: the groups come back as they were; a show without any writes none
    {
        const auto text = juce::JSON::toString (s.toVar());
        APP_CHECK (text.contains ("\"groups\""));
        Show again;
        APP_CHECK (Show::fromVar (s.toVar(), again, err));
        APP_CHECK (again.groups.size() == 2 && again.groups[0].name == "Singer special" && again.groups[1].name == "Outer");
        APP_CHECK (again.groupLights (0) == s.groupLights (0) && again.groupLights (1) == s.groupLights (1));
        APP_CHECK (juce::JSON::toString (again.toVar()) == text);
        Show none;
        APP_CHECK (Show::fromVar (root, none, err));
        APP_CHECK (! juce::JSON::toString (none.toVar()).contains ("\"groups\""));
    }

    // another rig: the same lights by name until the group is set up there; each rig keeps its own
    const auto ours = s.rigName();
    const int fest = s.addRig ("Festival", true);
    s.useRig (fest);
    APP_CHECK (s.groupLights (0) == (std::vector<int> { 2, 0 }));
    s.setGroupLights (0, { 1 });
    APP_CHECK (s.groupLights (0) == (std::vector<int> { 1 }));
    s.useRig (s.rigIndex (ours));
    APP_CHECK (s.groupLights (0) == (std::vector<int> { 2, 0 }));
    APP_CHECK (s.renameRig (s.rigIndex ("Festival"), "Club"));
    APP_CHECK (s.groups[0].lights.count ("Club") == 1 && s.groups[0].lights.count ("Festival") == 0);
    {
        // the plugin keeps the rig in use only: the groups as they are here
        const auto alone = s.withRigInUseOnly();
        APP_CHECK (alone.groups[0].lights.size() == 1 && alone.groups[0].lights.count (ours) == 1);
        APP_CHECK (alone.groupLights (0) == (std::vector<int> { 2, 0 }));
    }
    s.useRig (s.rigIndex ("Club"));
    APP_CHECK (s.groupLights (0) == (std::vector<int> { 1 }));
    // a rig without some of the lights: the group holds the ones it has
    s.removeFixtures ({ 1 });
    APP_CHECK (s.groupLights (0).empty());
    APP_CHECK (s.groupsOf (0).size() >= 1);
    s.removeRig (s.rigIndex ("Club"));
    APP_CHECK (s.rigName() == ours && s.groups[0].lights.count ("Club") == 0);
    APP_CHECK (s.groupLights (0) == (std::vector<int> { 2, 0 }));
    s.removeGroup (0);
    APP_CHECK (s.groups.size() == 1 && s.groups[0].name == "Outer");
}

/** What a rig's changes do to the songs (RigChanges): nothing for the same rig; lights gone, new, of another type, at
    another address, counted as another kind; song parts that went dark. */
void testRigChanges (int& failures)
{
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show s;
    juce::String err;
    APP_CHECK (Show::fromVar (root, s, err));
    s.rebuildFactoryLooks();
    const Rig before { s.rigName(), s.types, s.fixtures };
    APP_CHECK (rigChanges (s, before).empty());
    APP_CHECK (rigSignature (before) == rigSignature (s.types, s.fixtures));
    APP_CHECK (! s.songs.empty());

    // every light is lit somewhere in the songs
    int head = -1;
    for (int i = 0; i < (int) s.fixtures.size() && head < 0; ++i)
        if (const auto* t = s.typeOf (s.fixtures[(size_t) i]); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0) head = i;
    APP_CHECK (head >= 0);
    APP_CHECK (! partsLighting (s, { head }).empty());

    // a head gone, a par of another type at another address, a new light nobody lights
    Show now = s;
    const auto headName = now.fixtures[(size_t) head].name;
    now.removeFixtures ({ head });
    int par = -1;
    for (int i = 0; i < (int) now.fixtures.size() && par < 0; ++i)
        if (const auto* t = now.typeOf (now.fixtures[(size_t) i]); t != nullptr && t->indexOfKind (ChannelKind::Pan) < 0 && t->indexOfKind (ChannelKind::Red) >= 0) par = i;
    APP_CHECK (par >= 0);
    const auto parName = now.fixtures[(size_t) par].name;
    int other = -1;
    for (int t = 0; t < (int) now.types.size() && other < 0; ++t)
        if (t != now.fixtures[(size_t) par].typeIndex && now.types[(size_t) t].indexOfKind (ChannelKind::Red) >= 0 && now.types[(size_t) t].indexOfKind (ChannelKind::Pan) < 0) other = t;
    APP_CHECK (other >= 0);
    now.fixtures[(size_t) par].typeIndex = other;
    now.fixtures[(size_t) par].address = 300;
    Fixture hazer;
    hazer.name = "Smoke";
    hazer.typeIndex = -1;
    for (int t = 0; t < (int) now.types.size(); ++t) if (now.types[(size_t) t].name.startsWith ("Hazer")) hazer.typeIndex = t;
    if (hazer.typeIndex < 0) { now.types.push_back ({ "Hazer (2ch)", FixtureShape::Haze, { ChannelKind::Haze, ChannelKind::Fan } }); hazer.typeIndex = (int) now.types.size() - 1; }
    hazer.address = 400;
    now.fixtures.push_back (hazer);
    now.rebuildFactoryLooks();
    const auto ch = rigChanges (now, before);
    APP_CHECK (! ch.empty());
    const auto text = ch.lights.joinIntoString ("\n");
    APP_CHECK (text.contains ("Gone: " + headName + " (lit in "));
    APP_CHECK (text.contains ("New: Smoke.") && text.contains ("No song part lights Smoke yet."));
    APP_CHECK (text.contains (parName + "'s type is " + now.types[(size_t) other].name + " now (was "));
    APP_CHECK (text.contains (parName + ": DMX 300 now (was ") && text.contains ("Set its display to d300."));

    // another kind of moving head: aim it again
    {
        Show h = s;
        h.fixtures[(size_t) head].aims["Singer"] = { 120, 150 };
        const Rig hb { h.rigName(), h.types, h.fixtures };
        int otherHead = -1;
        for (int t = 0; t < (int) h.types.size() && otherHead < 0; ++t)
            if (t != h.fixtures[(size_t) head].typeIndex && h.types[(size_t) t].indexOfKind (ChannelKind::Pan) >= 0) otherHead = t;
        APP_CHECK (otherHead >= 0);
        h.fixtures[(size_t) head].typeIndex = otherHead;
        h.rebuildFactoryLooks();
        APP_CHECK (rigChanges (h, hb).lights.joinIntoString (" ").contains ("aim it again for Singer"));
    }

    // a light moved to the other side counts as another kind
    {
        Show m = s;
        const float x = m.fixtures[(size_t) par].x;
        m.fixtures[(size_t) par].x = 1.0f - x;
        m.rebuildFactoryLooks();
        if (fixtureSide (m.fixtures[(size_t) par]) != fixtureSide (s.fixtures[(size_t) par]))
            APP_CHECK (rigChanges (m, before).lights.joinIntoString (" ").contains (parName + " counts as "));
    }

    // only one light left: parts go dark or lose light, and the songs say so
    {
        Show one = s;
        std::vector<int> all;
        for (int i = 1; i < (int) one.fixtures.size(); ++i) all.push_back (i);
        one.removeFixtures (all);
        one.rebuildFactoryLooks();
        const auto c1 = rigChanges (one, before);
        APP_CHECK (! c1.songs.isEmpty());
        const auto songs = c1.songs.joinIntoString ("\n");
        APP_CHECK (songs.contains ("dark now") || songs.contains ("fewer lights in"));
    }
}

/** Pads that light a group: its lights on every rig, following the group; renamed with it; set by hand or the group
    deleted, they keep their lights; saved with the set. */
void testGroupPads (int& failures)
{
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show s;
    juce::String err;
    APP_CHECK (Show::fromVar (root, s, err));
    s.rebuildFactoryLooks();
    APP_CHECK (s.addGroup ("Singer special", { 2, 0 }) == 0);
    int pad = -1;
    for (int i = 0; i < kNumFlashes && pad < 0; ++i) if (s.flashes[(size_t) i].isEmpty()) pad = i;
    APP_CHECK (pad >= 0);
    s.flashes[(size_t) pad] = { "Singer", 3, { 1 }, false };
    s.flashes[(size_t) pad].group = "Singer special";
    s.placeGroupPads();
    APP_CHECK (s.flashes[(size_t) pad].fixtures == (std::vector<int> { 2, 0 }));
    s.readHandPads();
    APP_CHECK (s.flashes[(size_t) pad].group == "Singer special");   // (Hedron placed them: not a change by hand)

    // the group changes: the pad follows
    s.setGroupLights (0, { 3 });
    APP_CHECK (s.flashes[(size_t) pad].fixtures == (std::vector<int> { 3 }));
    // the patch changes (a light deleted before it): the pad follows
    s.removeFixtures ({ 0 });
    s.rebuildFactoryLooks();
    APP_CHECK (s.flashes[(size_t) pad].fixtures == (std::vector<int> { 2 }));
    // another rig: the group's lights there
    const auto ours = s.rigName();
    const int other = s.addRig ("Club", true);
    s.useRig (other);
    s.setGroupLights (0, { 0, 1 });
    APP_CHECK (s.flashes[(size_t) pad].fixtures == (std::vector<int> { 0, 1 }));
    s.useRig (s.rigIndex (ours));
    APP_CHECK (s.flashes[(size_t) pad].fixtures == (std::vector<int> { 2 }));
    // renamed with the group
    APP_CHECK (s.renameGroup (0, "Vocals"));
    APP_CHECK (s.flashes[(size_t) pad].group == "Vocals");
    // saved and read back
    {
        Show again;
        APP_CHECK (Show::fromVar (s.toVar(), again, err));
        APP_CHECK (again.flashes[(size_t) pad].group == "Vocals");
        APP_CHECK (again.flashes[(size_t) pad].fixtures == (std::vector<int> { 2 }));
    }
    // a pad made from a kinds-of-lights group follows that one
    {
        Show k = s;
        k.flashes[(size_t) pad].group = "Bars";
        k.placeGroupPads();
        APP_CHECK (k.flashes[(size_t) pad].fixtures == k.groupLights ("Bars") && ! k.flashes[(size_t) pad].fixtures.empty());
    }
    // its lights set by hand: it's a hand-set pad from now on
    {
        Show h = s;
        h.flashes[(size_t) pad].fixtures = { 4 };
        h.readHandPads();
        APP_CHECK (h.flashes[(size_t) pad].group.isEmpty());
        APP_CHECK (h.flashes[(size_t) pad].fixtures == (std::vector<int> { 4 }));
        APP_CHECK (h.flashes[(size_t) pad].handRigs.count (h.rigName()) == 1);
    }
    // the group deleted: the pad keeps its lights
    s.removeGroup (0);
    APP_CHECK (s.flashes[(size_t) pad].group.isEmpty());
    APP_CHECK (s.flashes[(size_t) pad].fixtures == (std::vector<int> { 2 }));
}

/** The band's own gear goes with it: the same light on every rig, changed here and changed there, renamed and deleted
    everywhere; a venue's rig started with only that gear; saved so; the patch sheet for the venue's light tech. */
/** A rig as a file of its own: exported from the band's set, read into another set as a new rig, with its lights
    (types, addresses, aims), its groups and its head positions. */
void testRigFile (int& failures)
{
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show band;
    juce::String err;
    APP_CHECK (Show::fromVar (root, band, err));
    band.rebuildFactoryLooks();
    const int barL = fixtureNamed (band, "Bar L"), barR = fixtureNamed (band, "Bar R");
    APP_CHECK (barL >= 0 && barR >= 0);
    APP_CHECK (band.addGroup ("Outer bars", { barL, barR }) >= 0);
    band.headPositions = { "Singer", "Crowd" };
    band.fixtures[(size_t) barL].aims["Singer"] = { 10, 20 };   // (any light keeps what it's given)
    band.fixtures[(size_t) barL].address = 301;
    const auto text = juce::JSON::toString (band.rigToVar());
    APP_CHECK (text.contains ("hedronrig") && text.contains ("Outer bars"));

    // another set, with a rig of that name already and a group of the same name
    Show other = Show::demoRig();
    other.renameRig (0, band.rigName());
    other.headPositions = { "Drums" };
    other.groups.push_back ({ "Outer bars", {} });
    const int rigsBefore = (int) other.rigs.size(), groupsBefore = (int) other.groups.size();
    const int at = other.addRigFromVar (juce::JSON::parse (text), err);
    APP_CHECK (at == rigsBefore && err.isEmpty());
    if (at < 0) return;
    const auto& r = other.rigs[(size_t) at];
    APP_CHECK (r.name == band.rigName() + " 2");                    // (the name was taken)
    APP_CHECK (r.fixtures.size() == band.fixtures.size() && r.types.size() == band.types.size());
    APP_CHECK (r.fixtures[(size_t) barL].name == "Bar L" && r.fixtures[(size_t) barL].address == 301);
    APP_CHECK (r.fixtures[(size_t) barL].aims.count ("Singer") == 1 && r.fixtures[(size_t) barL].aims.at ("Singer").pan == 10);
    APP_CHECK (other.headPositions.contains ("Singer") && ! other.headPositions.contains ("Crowd"));   // (Crowd: no light aims there)
    APP_CHECK ((int) other.groups.size() == groupsBefore);           // (into the group of that name)
    const int g = other.groupIndex ("Outer bars");
    APP_CHECK (g >= 0 && other.groups[(size_t) g].lights[r.name] == juce::StringArray ({ "Bar L", "Bar R" }));
    APP_CHECK (other.activeRig == 0);                                 // the rig in use stays
    // on it: its lights play, the group holds them
    APP_CHECK (other.useRig (at));
    APP_CHECK (other.fixtures.size() == band.fixtures.size() && other.groupLights ("Outer bars").size() == 2);
    // not a rig file, a rig file without lights, one from a newer Hedron
    APP_CHECK (other.addRigFromVar (juce::JSON::parse ("{\"format\":\"hedron\"}"), err) < 0 && err.isNotEmpty());
    APP_CHECK (other.addRigFromVar (juce::JSON::parse ("{\"format\":\"hedronrig\",\"name\":\"X\"}"), err) < 0 && err.contains ("no lights"));
    APP_CHECK (other.addRigFromVar (juce::JSON::parse ("{\"format\":\"hedronrig\",\"version\":2}"), err) < 0 && err.contains ("newer"));
}

void testOurGear (int& failures)
{
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show s;
    juce::String err;
    APP_CHECK (Show::fromVar (root, s, err));
    s.rebuildFactoryLooks();
    const auto ours = s.rigName();
    const int bar = fixtureNamed (s, "Bar L");
    const int drum = fixtureNamed (s, "Drum back L");
    APP_CHECK (bar >= 0 && drum >= 0);
    // a club with lights of its own
    const int club = s.addRig ("Club", false);
    s.useRig (club);
    Fixture house;
    house.name = "House par";
    house.typeIndex = 1;
    house.address = 100;
    s.fixtures.push_back (house);
    s.rebuildFactoryLooks();
    s.useRig (s.rigIndex (ours));
    // the bars and a drum light are our gear: they turn up at the club, its own light stays
    s.setTravels (fixtureNamed (s, "Bar L"), true);
    s.setTravels (fixtureNamed (s, "Drum back L"), true);
    auto names = [] (const std::vector<Fixture>& list) { juce::StringArray n; for (const auto& f : list) n.add (f.name); return n; };
    {
        const auto& c = s.rigs[(size_t) s.rigIndex ("Club")].fixtures;
        APP_CHECK (names (c).contains ("Bar L") && names (c).contains ("Drum back L") && names (c).contains ("House par"));
    }
    // changed here: changed there (after the patch changed)
    s.fixtures[(size_t) fixtureNamed (s, "Bar L")].address = 200;
    s.rebuildFactoryLooks();
    {
        const auto& c = s.rigs[(size_t) s.rigIndex ("Club")].fixtures;
        for (const auto& f : c) if (f.name == "Bar L") APP_CHECK (f.address == 200 && f.travels);
    }
    // a change not followed by a patch change (where it stands) goes along when the rig is switched, and when saved
    s.fixtures[(size_t) fixtureNamed (s, "Bar L")].x = 0.11f;
    {
        const auto saved = s.toVar();
        Show again;
        APP_CHECK (Show::fromVar (saved, again, err));
        const int ci = again.rigIndex ("Club");
        APP_CHECK (ci >= 0);
        bool found = false;
        for (const auto& f : again.rigs[(size_t) ci].fixtures) if (f.name == "Bar L") { found = true; APP_CHECK (std::abs (f.x - 0.11f) < 1.0e-4f && f.travels); }
        APP_CHECK (found);
    }
    s.useRig (s.rigIndex ("Club"));
    APP_CHECK (std::abs (s.fixtures[(size_t) fixtureNamed (s, "Bar L")].x - 0.11f) < 1.0e-4f);
    // edited at the club: back home it's the same
    s.fixtures[(size_t) fixtureNamed (s, "Bar L")].address = 300;
    s.useRig (s.rigIndex (ours));
    APP_CHECK (s.fixtures[(size_t) fixtureNamed (s, "Bar L")].address == 300);
    APP_CHECK (fixtureNamed (s, "House par") < 0);   // (the club's own light stays there)
    // renamed: renamed everywhere
    s.renameFixture (fixtureNamed (s, "Drum back L"), "Kit back L");
    APP_CHECK (names (s.rigs[(size_t) s.rigIndex ("Club")].fixtures).contains ("Kit back L")
               && ! names (s.rigs[(size_t) s.rigIndex ("Club")].fixtures).contains ("Drum back L"));
    // a venue's rig with only our gear
    const int venue = s.addRigWithOurGear ("Festival");
    APP_CHECK (names (s.rigs[(size_t) venue].fixtures) == juce::StringArray ({ "Bar L", "Kit back L" })
               || names (s.rigs[(size_t) venue].fixtures) == juce::StringArray ({ "Kit back L", "Bar L" }));
    // deleted here: gone everywhere
    s.removeFixtures ({ fixtureNamed (s, "Kit back L") });
    APP_CHECK (! names (s.rigs[(size_t) s.rigIndex ("Club")].fixtures).contains ("Kit back L"));
    APP_CHECK (! names (s.rigs[(size_t) venue].fixtures).contains ("Kit back L"));
    // not ours any more: it stops going along (and the club's copy isn't ours either)
    s.setTravels (fixtureNamed (s, "Bar L"), false);
    for (const auto& f : s.rigs[(size_t) s.rigIndex ("Club")].fixtures) if (f.name == "Bar L") APP_CHECK (! f.travels);
    s.fixtures[(size_t) fixtureNamed (s, "Bar L")].address = 400;
    s.rebuildFactoryLooks();
    for (const auto& f : s.rigs[(size_t) s.rigIndex ("Club")].fixtures) if (f.name == "Bar L") APP_CHECK (f.address == 300);

    // the patch sheet: every light, its type, mode and addresses, its groups
    s.addGroup ("Sides", { fixtureNamed (s, "Bar L") });
    const auto html = patchSheetHtml (s, "Our rig: patch sheet");
    APP_CHECK (html.startsWith ("<!DOCTYPE html>") && html.contains ("<h1>Our rig: patch sheet</h1>"));
    for (const auto& f : s.fixtures) APP_CHECK (html.contains ("<td>" + f.name + "</td>"));
    APP_CHECK (html.contains ("<td class=\"n\">400-") && html.contains ("<td>Sides</td>"));
}

}

/** Replace with another model: a light of another type keeps its name, address, groups, pads, aims and calibration;
    the looks kept as made move its channels over by what they do; more channels that run into the next light move
    it along to the next free address. */
void testReplaceModel (int& failures)
{
    Show s;
    const int dimRgb = typeNamed (s, "Dim RGB Par (4ch)"), rgb = typeNamed (s, "RGB Par (3ch)"), rgb7 = typeNamed (s, "RGB Par (7ch)"),
              rgbw = typeNamed (s, "RGBW Par (4ch)");
    APP_CHECK (dimRgb >= 0 && rgb >= 0 && rgb7 >= 0 && rgbw >= 0);
    auto add = [&s] (const char* name, int type, int address, float x)
    {
        Fixture f;
        f.name = name; f.typeIndex = type; f.address = address; f.x = x;
        s.fixtures.push_back (f);
    };
    add ("Par 1", dimRgb, 1, 0.2f);
    add ("Par 2", dimRgb, 5, 0.5f);
    add ("Par 3", rgb, 9, 0.8f);
    APP_CHECK (s.addGroup ("Middle", { 1 }) == 0);
    s.fixtures[1].aims["Singer"] = { 100, 140 };
    s.fixtures[1].cal.dimmerMax = 0.8f;
    s.fixtures[1].role = FixtureRole::Centre;
    s.flashes[0].preset = kNumPresets;
    s.flashes[0].fixtures = { 1 };

    // a look of mine kept as made, and a factory slot with its own values (nothing builds them again for the rig)
    Preset look;
    look.name = "Mine";
    set (s, look, "Par 1", ChannelKind::Dimmer, 128);
    setFx (s, look, "Par 1", ChannelKind::Dimmer, { FxShape::Pulse, 255, 1.0f, 0.0f });
    set (s, look, "Par 1", ChannelKind::Red, 200);
    set (s, look, "Par 2", ChannelKind::Dimmer, 200);
    set (s, look, "Par 2", ChannelKind::Red, 255);
    set (s, look, "Par 2", ChannelKind::Green, 40);
    set (s, look, "Par 3", ChannelKind::Red, 100);
    APP_CHECK (putMine (s, 0, look) != nullptr);
    s.setKeepAsMade (kNumPresets, true);
    s.presets[5] = look;
    s.rebuildFactoryLooks();
    auto mine = [&s] { return s.presets[(size_t) kNumPresets]; };
    APP_CHECK (channels (s, mine(), "Par 2") == "200 255 40 0");

    // the same model: nothing
    APP_CHECK (s.replaceModel ({ 0 }, dimRgb).replaced == 0);
    APP_CHECK (s.replaceModel ({ 0 }, -1).replaced == 0);

    // 7 channels from DMX 5 run into Par 3 (9-11): along to the next free address, 12
    auto done = s.replaceModel ({ 1 }, rgb7);
    s.readHandLooks();
    s.rebuildFactoryLooks();
    APP_CHECK (done.replaced == 1 && done.noRoom.isEmpty());
    APP_CHECK (done.moved.size() == 1 && done.moved[0].light == "Par 2" && done.moved[0].from == 5 && done.moved[0].to == 12);
    const auto& p2 = s.fixtures[1];
    APP_CHECK (p2.name == "Par 2" && p2.typeIndex == rgb7 && p2.address == 12 && p2.universe == 1);
    APP_CHECK (p2.aims.count ("Singer") == 1 && p2.aims.at ("Singer") == (Fixture::Aim { 100, 140 }));
    APP_CHECK (std::abs (p2.cal.dimmerMax - 0.8f) < 1.0e-6f && p2.role == FixtureRole::Centre && std::abs (p2.x - 0.5f) < 1.0e-6f);
    APP_CHECK (s.groupLights ("Middle") == (std::vector<int> { 1 }) && s.groupsOf (1).contains ("Middle"));
    APP_CHECK (s.flashes[0].fixtures == (std::vector<int> { 1 }) && s.flashes[0].preset == kNumPresets);
    APP_CHECK (s.patchProblems().isEmpty());
    // the looks light it the same way: dimmer, red and green on its new channels; strobe, mode and speed 0
    APP_CHECK (channels (s, mine(), "Par 2") == "200 255 40 0 0 0 0");
    APP_CHECK (channels (s, s.presets[5], "Par 2") == "200 255 40 0 0 0 0");
    for (int c = 4; c < 8; ++c) APP_CHECK (mine().values[(size_t) c] == 0);   // where it was: nothing left
    APP_CHECK (channels (s, mine(), "Par 3") == "100 0 0" && channels (s, mine(), "Par 1") == "128 200 0 0");

    // a model without a dimmer: the dimmer goes into the colours (fewer channels: it stays where it is)
    done = s.replaceModel ({ 1 }, rgb);
    s.readHandLooks();
    s.rebuildFactoryLooks();
    APP_CHECK (done.replaced == 1 && done.moved.empty() && s.fixtures[1].address == 12);
    APP_CHECK (channels (s, mine(), "Par 2") == "200 31 0");
    // its dimmer's effect too: the colours go between the dimmer's levels
    done = s.replaceModel ({ 0 }, rgbw);
    s.readHandLooks();
    s.rebuildFactoryLooks();
    APP_CHECK (done.replaced == 1 && done.moved.empty() && s.fixtures[0].address == 1);
    APP_CHECK (channels (s, mine(), "Par 1") == "100 0 0 0");
    APP_CHECK (mine().fx[0].shape == FxShape::Pulse && mine().fx[0].high == 200 && mine().fx[1].shape == FxShape::None);
    // white on a model without it: into red, green and blue; a model with a dimmer where there was none: full where it
    // had colour
    {
        Preset w;
        set (s, w, "Par 1", ChannelKind::Red, 50);
        set (s, w, "Par 1", ChannelKind::White, 100);
        Preset out;
        lightAsModel (w, s.types[(size_t) rgbw], 0, out, s.types[(size_t) dimRgb], 20);
        APP_CHECK (out.values[20] == 255 && out.values[21] == 150 && out.values[22] == 100 && out.values[23] == 100);
        Preset dark;
        lightAsModel (dark, s.types[(size_t) rgb], 0, out, s.types[(size_t) dimRgb], 20);
        APP_CHECK (out.values[20] == 0 && out.values[21] == 0);
    }

    // Par 3 with a dimmer now: 9-12 runs into Par 2 (12-14); the first free room after it is 15
    done = s.replaceModel ({ 2 }, dimRgb);
    s.readHandLooks();
    s.rebuildFactoryLooks();
    APP_CHECK (done.moved.size() == 1 && done.moved[0].from == 9 && done.moved[0].to == 15);
    APP_CHECK (channels (s, mine(), "Par 3") == "255 100 0 0");
    APP_CHECK (s.patchProblems().isEmpty());

    // no room after it: from the top again; none anywhere: it stays, and says so
    {
        Show t;
        const int four = typeNamed (t, "Dim RGB Par (4ch)"), seven = typeNamed (t, "RGB Par (7ch)");
        Fixture a; a.name = "A"; a.typeIndex = four; a.address = 1; t.fixtures.push_back (a);
        Fixture b; b.name = "B"; b.typeIndex = four; b.address = 509; t.fixtures.push_back (b);
        APP_CHECK (t.addressFor (1, 7) == 5);
        const auto r = t.replaceModel ({ 1 }, seven);
        APP_CHECK (r.moved.size() == 1 && r.moved[0].to == 5 && t.fixtures[1].address == 5);
        Show full;
        for (int i = 0; i < kUniverse / 4; ++i)
        {
            Fixture f; f.name = "P" + juce::String (i); f.typeIndex = four; f.address = 1 + i * 4;
            full.fixtures.push_back (f);
        }
        APP_CHECK (full.addressFor (3, 7) == -1);
        const auto none = full.replaceModel ({ 3 }, seven);
        APP_CHECK (none.replaced == 1 && none.moved.empty() && none.noRoom == juce::StringArray ("P3") && full.fixtures[3].address == 13);
    }

    // a model from the library: the show's own when it has it, else added (named apart from another of the same name)
    {
        const int before = (int) s.types.size();
        APP_CHECK (s.typeIndexFor (s.types[(size_t) rgb7]) == rgb7);
        FixtureType other = s.types[(size_t) rgb7];
        other.channels.pop_back();
        const int added = s.typeIndexFor (other);
        APP_CHECK (added == before && s.types[(size_t) added].name == "RGB Par (7ch) 2" && (int) s.types.size() == before + 1);
        APP_CHECK (s.typeIndexFor (other) == added);
    }
}


void runRigTests (int& failures)
{
    testColours (failures);
    testDemoRig (failures);
    testCommonPars (failures);
    testBandRig (failures);
    testLockAndOtherRigs (failures);
    testPadsAndFiles (failures);
    testHandPadsOnAnotherRig (failures);
    testPlaces (failures);
    testGroups (failures);
    testRigChanges (failures);
    testGroupPads (failures);
    testOurGear (failures);
    testRigFile (failures);
    testReplaceModel (failures);
    reportRealSet();
}
