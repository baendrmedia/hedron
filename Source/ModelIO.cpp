// Part of the show's model (Model.h): the show as JSON and back (the show file), a rig as a file of its own.

#include "Model.h"
#include "AutoLook.h"
#include "VarRead.h"

#include <algorithm>
#include <iterator>

namespace sl
{

//==============================================================================
// JSON (de)serialisation

static juce::var colourToVar (juce::Colour c) { return c.toString(); }
static juce::Colour colourFromVar (const juce::var& v, juce::Colour fallback)
{
    return v.isString() ? juce::Colour::fromString (v.toString()) : fallback;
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

/** A look's "values" read into it: standard base64; shows saved by early versions used JUCE's own "size.data"
    encoding. */
static void presetValuesFromVar (const juce::var& p, Preset& pr)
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
}

static void presetDataFromVar (const juce::var& p, Preset& pr)
{
    presetValuesFromVar (p, pr);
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
            if (k.panCentre != 128) c->setProperty ("panCentre", k.panCentre);   // (legacy: 128 unless an old set had another)
            if (k.tiltCentre != 128) c->setProperty ("tiltCentre", k.tiltCentre);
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
        presetToObject (p, *o);   // "values" (standard base64) and "fx"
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

            presetValuesFromVar (p, pr);

            // (read with getOr: unlike presetDataFromVar's, a null in the file counts as missing)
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
        // (crtOverlay, in sets from before the tube: the old interface's scanlines, no longer anything)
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
