// The library's look previews (each look as a little picture of the rig), the "lights nothing here" rule, the Starter
// page and the mood filters.
#include "AppTests.h"
#include "../Source/LookPreview.h"
#include "../Source/AutoLook.h"
#include <set>

using namespace sl;

namespace
{
Show bandShow (int& failures)
{
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show band;
    juce::String err;
    APP_CHECK (Show::fromVar (root, band, err));
    band.rebuildFactoryLooks();
    return band;
}

int typeNamed (const Show& s, const juce::String& name)
{
    for (int t = 0; t < (int) s.types.size(); ++t) if (s.types[(size_t) t].name == name) return t;
    return -1;
}

/** The band show on a rig of four RGB pars in a row, and nothing else (the factory looks built for it). */
Show fourPars (int& failures)
{
    auto s = bandShow (failures);
    s.useRig (s.addRig ("Four pars", false));
    for (int i = 0; i < 4; ++i)
    {
        Fixture f;
        f.name = "Par " + juce::String::charToString ((juce::juce_wchar) ('A' + i));
        f.typeIndex = typeNamed (s, "RGB Par (3ch)");
        f.address = 1 + 3 * i;
        f.x = 0.2f + 0.2f * (float) i;
        s.fixtures.push_back (f);
    }
    APP_CHECK (typeNamed (s, "RGB Par (3ch)") >= 0);
    s.rebuildFactoryLooks();
    return s;
}

int fixtureNamed (const Show& s, const juce::String& name)
{
    for (int i = 0; i < (int) s.fixtures.size(); ++i) if (s.fixtures[(size_t) i].name == name) return i;
    return -1;
}

int channelOf (const Show& s, const juce::String& light, ChannelKind k)
{
    const int f = fixtureNamed (s, light);
    if (f < 0) return -1;
    const auto& fx = s.fixtures[(size_t) f];
    const int i = s.typeOf (fx)->indexOfKind (k);
    return i < 0 ? -1 : fx.firstChannel() + i;
}

const LookPreview::Light* lightOf (const Show& s, const LookPreview& p, const juce::String& name)
{
    const int f = fixtureNamed (s, name);
    return f < 0 || f >= (int) p.lights.size() ? nullptr : &p.lights[(size_t) f];
}

/** The factory look's own name (as the library builder wrote it, before the rig renamed it). */
juce::String factoryName (const Show& s, int index)
{
    for (const auto& spec : s.lookSpecs) if (spec.index == index) return spec.name;
    return s.presets[(size_t) index].name;
}

/** Two previews look alike: every light within a few percent and the same colour. */
bool alike (const LookPreview& a, const LookPreview& b)
{
    if (a.lights.size() != b.lights.size()) return false;
    for (size_t i = 0; i < a.lights.size(); ++i)
    {
        const auto& x = a.lights[i];
        const auto& y = b.lights[i];
        if (std::abs (x.level - y.level) > 0.04f) return false;
        if (x.level > 0.02f && (std::abs (x.colour.getFloatRed() - y.colour.getFloatRed()) > 0.1f
                                || std::abs (x.colour.getFloatGreen() - y.colour.getFloatGreen()) > 0.1f
                                || std::abs (x.colour.getFloatBlue() - y.colour.getFloatBlue()) > 0.1f)) return false;
    }
    return true;
}

void testPreviewData (int& failures)
{
    const auto band = bandShow (failures);
    APP_CHECK (band.fixtures.size() == 9);
    APP_CHECK (fixtureNamed (band, "RGBW Par L") >= 0 && fixtureNamed (band, "Head L") >= 0);

    // A1 Red: every light the look lights is red, at full, in its place on the stage
    {
        const auto p = previewLook (band, band.presets[0]);
        APP_CHECK (p.lights.size() == band.fixtures.size());
        APP_CHECK (! p.moves);
        APP_CHECK (p.count == 9);
        APP_CHECK (p.lit >= 6);
        const auto* par = lightOf (band, p, "RGBW Par L");
        APP_CHECK (par != nullptr && par->level > 0.9f && par->colour.getFloatRed() > 0.9f && par->colour.getFloatGreen() < 0.1f);
        APP_CHECK (par != nullptr && par->x == band.fixtures[(size_t) fixtureNamed (band, "RGBW Par L")].x);
        const auto& parFixture = band.fixtures[(size_t) fixtureNamed (band, "RGBW Par L")];
        APP_CHECK (par != nullptr && par->beam == (! parFixture.faceAudience && ! parFixture.faceBand));
    }
    // the demo rig's hazer: drawn as haze, not a light (not counted)
    {
        const auto demo = Show::demoRig();
        Preset p;
        const auto pv = previewLook (demo, p);
        APP_CHECK (pv.count == (int) demo.fixtures.size() - 1 && pv.lit == 0);
        const auto* haze = lightOf (demo, pv, "Hazer");
        APP_CHECK (haze != nullptr && ! haze->beam && haze->shape == FixtureShape::Haze);
    }
    // A15 Blackout: all dark, and that's what it's meant to be
    {
        const auto p = previewLook (band, band.presets[14]);
        APP_CHECK (p.lit == 0);
        APP_CHECK (! lookReach (band, 14, p).nothing);
    }
    // F1 Red chase: it moves; each light is lit now and then, so on average dimmer than at its brightest
    {
        const auto p = previewLook (band, band.presets[5 * 16]);
        APP_CHECK (p.moves);
        APP_CHECK (p.lit >= 2);
        int chased = 0;
        for (const auto& l : p.lights) if (l.peak > 0.5f && l.level < l.peak * 0.8f) ++chased;
        APP_CHECK (chased >= 2);
    }
    // a head that sweeps shows the range it sweeps (H2 Sweep red)
    {
        const auto p = previewLook (band, band.presets[7 * 16 + 1]);
        const auto* head = lightOf (band, p, "Head L");
        APP_CHECK (head != nullptr && head->level > 0.1f && head->angleMax - head->angleMin > 10.0f);
    }
    // a look of my own, set by hand: one par blue at half
    {
        Preset mine;
        mine.values[(size_t) channelOf (band, "RGBW Par R", ChannelKind::Dimmer)] = 128;
        mine.values[(size_t) channelOf (band, "RGBW Par R", ChannelKind::Blue)] = 255;
        const auto p = previewLook (band, mine);
        APP_CHECK (p.lit == 1);
        const auto* par = lightOf (band, p, "RGBW Par R");
        APP_CHECK (par != nullptr && std::abs (par->level - 128.0f / 255.0f) < 0.01f && par->colour.getFloatBlue() > 0.9f && par->colour.getFloatRed() < 0.1f);
    }
    // the stage view and the preview see a light the same way (one function)
    {
        const auto frame = lookFrame (band.presets[0], 0.0);
        const int f = fixtureNamed (band, "RGBW Par L");
        const auto look = lightLook (*band.typeOf (band.fixtures[(size_t) f]), band.fixtures[(size_t) f], frame, 0.0);
        APP_CHECK (look.intensity > 0.9f && look.colour.getFloatRed() > 0.9f);
    }
    // a head with a movement range (0-90 forwards, 45 either side): its looks' span spread over it, never below
    // level, in the stage view as on the real head
    {
        auto show = band;
        const int h = fixtureNamed (band, "Head L");
        APP_CHECK (h >= 0);
        if (h >= 0)
        {
            auto& f = show.fixtures[(size_t) h];
            f.cal.rangeOn = true;
            f.cal.tiltFrom = 0.0f; f.cal.tiltTo = 90.0f; f.cal.panFrom = -45.0f; f.cal.panTo = 45.0f;
            f.cal.lookTiltLo = 40; f.cal.lookTiltHi = 200; f.cal.lookPanLo = 40; f.cal.lookPanHi = 216;
            const int pc = channelOf (show, "Head L", ChannelKind::Pan), tc = channelOf (show, "Head L", ChannelKind::Tilt);
            const int dc = channelOf (show, "Head L", ChannelKind::Dimmer);
            const auto* type = show.typeOf (f);
            for (int pan : { 40, 128, 216 })
                for (int tilt : { 40, 120, 200 })
                {
                    DmxFrame frame {};
                    frame[(size_t) pc] = (uint8_t) pan; frame[(size_t) tc] = (uint8_t) tilt; frame[(size_t) dc] = 255;
                    const auto look = lightLook (*type, f, frame, 0.0);
                    // standing up (aim 180): 180 is straight up, +-90 level; never pointing down (below level)
                    const float fromUp = std::abs (std::remainder (look.angle - 180.0f, 360.0f));
                    APP_CHECK (fromUp <= 90.5f);
                    if (tilt == 40) APP_CHECK (fromUp < 0.5f);       // the bottom of the span: straight up
                }
        }
    }
    // lookFrame runs a look's effects: a square on a dimmer is at its high value half the time
    {
        Preset p;
        p.values[10] = 0;
        p.fx[10] = { FxShape::Square, 200, 1.0f, 0.0f };
        APP_CHECK (lookFrame (p, 0.25)[10] == 200 && lookFrame (p, 0.75)[10] == 0);
    }
}

void testLightsNothing (int& failures)
{
    // the band rig: every factory look but the blackout lights something
    {
        const auto band = bandShow (failures);
        int nothing = 0;
        for (int i = 0; i < kNumPresets; ++i) if (lookReach (band, i).nothing) ++nothing;
        APP_CHECK (nothing == 0);
        // the dark looks (a dim glow) light something: dark on purpose isn't "nothing"
        for (int i = 16; i < 21; ++i) APP_CHECK (! lookReach (band, i).nothing);   // B1-B5 Dark red ... Dark teal
        APP_CHECK (! lookReach (band, 2 * 16 + 15).nothing);                         // C16 Dark white
    }

    auto pars = fourPars (failures);
    // the factory looks are fitted to the rig: on four pars they all light something (looks for heads move to the pars)
    for (int i = 0; i < kNumPresets; ++i)
        if (i != 14 && lookReach (pars, i).nothing)
        {
            const auto p = previewLook (pars, pars.presets[(size_t) i]);
            float peak = 0, level = 0;
            for (const auto& l : p.lights) { peak = juce::jmax (peak, l.peak); level = juce::jmax (level, l.level); }
            std::printf ("  lights nothing on four pars: %s %s (peak %.3f, level %.3f)\n", presetLabel (i).toRawUTF8(), pars.presets[(size_t) i].name.toRawUTF8(), peak, level);
            APP_CHECK (! lookReach (pars, i).nothing);
        }

    // the breathe looks on lights without a dimmer breathe on their colour, between dim and full: the front pars get
    // the step for the bars and the drum lights too, and that doesn't make them darker each time (F8 Blue breathe)
    {
        const auto pv = previewLook (pars, pars.presets[5 * 16 + 7]);
        const auto& f = pars.fixtures[0];
        const int blue = f.firstChannel() + pars.typeOf (f)->indexOfKind (ChannelKind::Blue);
        APP_CHECK (pars.presets[5 * 16 + 7].fx[(size_t) blue].shape == FxShape::Sine);
        APP_CHECK (pars.presets[5 * 16 + 7].fx[(size_t) blue].high == 255);
        APP_CHECK (pars.presets[5 * 16 + 7].values[(size_t) blue] == 30);
        APP_CHECK (pv.lit == 4 && pv.lights[0].peak > 0.9f);
    }

    // a look written for moving heads, on a rig without any, left as it is: lights nothing here, no moving heads
    {
        LookSpec spec;
        spec.index = 40;
        spec.name = "Heads only";
        LookOp op;
        op.type = LookOp::Type::Colour;
        op.role = FixtureRole::Head;
        op.colour = "red";
        op.level = 255;
        spec.ops.push_back (op);
        auto s = pars;
        for (auto& l : s.lookSpecs) if (l.index == 40) l = spec;
        Preset dark;
        dark.name = "Heads only";
        dark.values[300] = 255;   // a channel no light of this rig has
        s.presets[40] = dark;
        const auto r = lookReach (s, 40);
        APP_CHECK (r.nothing);
        APP_CHECK (r.why == "no moving heads");
        APP_CHECK (r.note() == "Lights nothing here: no moving heads");
        // for heads and bars
        op.role = FixtureRole::Bar;
        for (auto& l : s.lookSpecs) if (l.index == 40) l.ops.push_back (op);
        APP_CHECK (lookReach (s, 40).why == "no moving heads or bars");
    }
    // a look of mine made on another rig (channels where this rig has no light), with nothing to read: why unknown
    {
        auto s = pars;
        Preset mine;
        mine.name = "Other rig";
        mine.values[200] = 255;
        mine.values[201] = 255;
        s.presets[(size_t) kNumPresets + 3] = mine;
        const auto r = lookReach (s, kNumPresets + 3);
        APP_CHECK (r.nothing && r.why.isEmpty() && r.note() == "Lights nothing on this rig");
    }
    // a look that only parks the heads (pan and tilt, no light) is a blackout, not "nothing"
    {
        auto band = bandShow (failures);
        Preset park;
        park.name = "Heads parked";
        park.values[(size_t) channelOf (band, "Head L", ChannelKind::Pan)] = 128;
        park.values[(size_t) channelOf (band, "Head L", ChannelKind::Tilt)] = 40;
        band.presets[(size_t) kNumPresets + 4] = park;
        APP_CHECK (! lookReach (band, kNumPresets + 4).nothing);
        // the same look with the head's dimmer up lights something
        park.values[(size_t) channelOf (band, "Head L", ChannelKind::Dimmer)] = 255;
        band.presets[(size_t) kNumPresets + 4] = park;
        APP_CHECK (previewLook (band, park).lit == 1);
    }
    // a look that lights only at 1% lights nothing (no light above 2%); an empty slot is just empty
    {
        auto s = pars;
        Preset faint;
        faint.values[(size_t) channelOf (s, "Par A", ChannelKind::Red)] = 3;
        s.presets[(size_t) kNumPresets + 5] = faint;
        APP_CHECK (lookReach (s, kNumPresets + 5).nothing);
        APP_CHECK (! lookReach (s, kNumPresets + 6).nothing);
    }
    // no lights at all: no look says so (the Patch does)
    {
        auto s = pars;
        s.fixtures.clear();
        APP_CHECK (! lookReach (s, 0).nothing);
    }
}

void testStarter (int& failures)
{
    const auto& starter = starterLooks();
    APP_CHECK (starter.size() == 16);

    // the factory looks they name are still there (tools/make_library.py keeps them in place)
    const auto band = bandShow (failures);
    const char* expected[] = { "Dark intro", "Silhouette", "Glow blue", "Moody purple", "Blue low", "Red low", "Purple|orange split",
                               "Blue breathe", "Build-up white", "Red", "Red bars pulse", "Red chase", "Red wash + pillars",
                               "Strobe 1/8", "Blinder", "Blackout" };
    std::set<int> indices;
    for (size_t i = 0; i < starter.size(); ++i)
    {
        APP_CHECK (juce::isPositiveAndBelow (starter[i].index, kNumPresets));
        APP_CHECK (factoryName (band, starter[i].index) == expected[i]);
        APP_CHECK (juce::String (starter[i].name).isNotEmpty() && juce::String (starter[i].use).isNotEmpty());
        APP_CHECK (starterSlot (starter[i].index) == (int) i);
        indices.insert (starter[i].index);
    }
    APP_CHECK (indices.size() == starter.size());
    APP_CHECK (starterSlot (kNumPresets) == -1 && starterSlot (1) == -1);

    // a show on any rig: every one lights something (but the blackout) on the band's rig and on four pars, and they
    // don't all look alike there
    auto onRig = [&] (const Show& show, bool bandRig)
    {
        std::vector<LookPreview> previews;
        for (const auto& st : starter)
        {
            const auto p = previewLook (show, show.presets[(size_t) st.index]);
            if (juce::String (st.name) == "Blackout") APP_CHECK (p.lit == 0);
            else if (p.lit == 0) { std::printf ("  Starter %s lights nothing\n", st.name); APP_CHECK (p.lit > 0); }
            APP_CHECK (! lookReach (show, st.index, p).nothing);
            previews.push_back (p);
        }
        int distinct = 0;
        for (size_t i = 0; i < previews.size(); ++i)
        {
            bool same = false;
            for (size_t j = 0; j < i; ++j) same = same || alike (previews[i], previews[j]);
            if (! same) ++distinct;
        }
        std::printf ("  Starter on %s: %d of 16 look different\n", bandRig ? "the band rig" : "four pars", distinct);
        APP_CHECK (distinct >= (bandRig ? 15 : 10));
        // the dark intro is darker than the big chorus
        float intro = 0, big = 0;
        for (const auto& l : previews[0].lights) intro += l.level;
        for (const auto& l : previews[12].lights) big += l.level;
        APP_CHECK (intro < big * 0.5f);
    };
    onRig (band, true);
    onRig (fourPars (failures), false);
}

void testMoods (int& failures)
{
    const auto band = bandShow (failures);
    auto has = [&band] (int index, LookMood m) { return lookHasMood (band, band.presets[(size_t) index], m); };
    APP_CHECK (has (4 * 16 + 1, LookMood::Strobe));                                     // E2 Strobe 1/8
    APP_CHECK (has (4 * 16 + 2, LookMood::Strobe));                                     // E3 Strobe 1/16
    APP_CHECK (! has (4 * 16 + 1, LookMood::Calm) && ! has (4 * 16 + 1, LookMood::Hit));
    APP_CHECK (has (1 * 16 + 6, LookMood::Calm));                                       // B7 Glow blue
    APP_CHECK (has (1 * 16 + 6, LookMood::Colour));
    APP_CHECK (! has (1 * 16 + 6, LookMood::Strobe));
    APP_CHECK (has (5 * 16, LookMood::Hit));                                            // F1 Red chase
    APP_CHECK (has (4 * 16 + 3, LookMood::Colour));                                     // E4 Purple|orange split
    APP_CHECK (! has (0 * 16 + 15, LookMood::Colour));                                  // A16 Blinder: white
    APP_CHECK (has (0, LookMood::All) && ! has (kNumPresets + 7, LookMood::Calm));      // an empty slot has no mood
    int counts[5] {};
    for (int i = 0; i < kNumPresets; ++i)
        for (int m = 0; m < 5; ++m) if (has (i, (LookMood) m)) ++counts[m];
    std::printf ("  Moods of the factory looks: calm %d, colour %d, hits %d, strobe %d\n", counts[1], counts[2], counts[3], counts[4]);
    for (int m = 1; m < 5; ++m) APP_CHECK (counts[m] >= 6 && counts[m] < 100);
}
} // namespace

void runLookPreviewTests (int& failures)
{
    std::printf ("Look previews...\n");
    testPreviewData (failures);
    testLightsNothing (failures);
    testStarter (failures);
    testMoods (failures);
}
