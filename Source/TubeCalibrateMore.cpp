#include "TubeCalibrate.h"

// The Calibrate section's Brightness and Timing faces and the set-up's movement range (the section: TubeCalibrate.h).

namespace sl::tube
{

using namespace sl::app;

namespace
{
    juce::String trimRoleLabel (FixtureRole r)
    {
        switch (r)
        {
            case FixtureRole::Back:   return "Back (drums)";
            case FixtureRole::Bar:    return "Bars";
            case FixtureRole::Head:   return "Moving heads";
            case FixtureRole::Centre: return "Center";
            case FixtureRole::Front:
            case FixtureRole::Auto:
            case FixtureRole::NumRoles: break;
        }
        return "Front";
    }

    juce::String signedText (int v) { return (v > 0 ? "+" : "") + juce::String (v); }
}

int CalibrateSection::nudgeRow (Ui& u, const std::string& base, int x, int y, const juce::String& what, std::function<void (int)> act)
{
    int bx = x;
    for (int amount : { -10, -1, 1, 10 })
    {
        BtnOpts o; o.icon = amount < 0 ? "minus" : "plus";
        o.tip = what + (std::abs (amount) == 1 ? ": a small step " : ": a big step ") + (amount < 0 ? "down" : "up") + " (each step is kept)";
        o.act = [act, amount] { act (amount); };
        bx += u.btn (base + (amount > 0 ? "+" : "") + std::to_string (amount), bx, y, juce::String (std::abs (amount)), o) + 3;
    }
    return bx - x;
}

//==============================================================================
// brightness per kind of light (the show's trims; the app keeps them per place)

void CalibrateSection::brightFace (Ui& u, const Box& p)
{
    const auto& c = u.c;
    struct Kind { FixtureRole role; juce::StringArray lights; float trim; };
    const auto kinds = processor.readShow ([] (const Show& sh)
    {
        std::vector<Kind> out;
        for (auto role : kTrimRoles)
        {
            Kind k { role, {}, sh.trims[(size_t) role] };
            for (const auto& f : sh.fixtures)
            {
                // (a light with no brightness of its own, a hazer, isn't one the trim changes)
                const auto* t = sh.typeOf (f);
                const bool bright = t != nullptr && std::any_of (t->channels.begin(), t->channels.end(),
                                                                 [] (ChannelKind ch) { return ch == ChannelKind::Dimmer || isColourKind (ch); });
                if (bright && effectiveRole (f, t) == role) k.lights.add (f.name);
            }
            if (! k.lights.isEmpty()) out.push_back (k);
        }
        return out;
    });
    juce::String place;
    if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->placeName) place = hooks->placeName();
    int y = p.y;
    const auto title = place.isNotEmpty() ? "Brightness at " + place : juce::String ("Brightness");
    u.tx (p.x, y, Ui::fit (title, p.w / 6), c.info);
    u.region ("calbrighttitle", p.x, y, juce::jmin (p.w, textWidth (title)), 12).tip = place.isNotEmpty() ? "These are kept for " + place + ": each place its own"
                                                                                                         : juce::String ("Pick a place on the Set page: each place keeps its own");
    y += 15;
    if (kinds.empty()) { u.wrap (p.x, y, p.w, "No lights in the patch yet.", c.dim); return; }
    const juce::String hint ("Each kind of light brighter or darker than the looks make it, here: in a small club the front down, the back up. "
                             "After the looks and pads, before the master. Double-click: 100 %.");
    const int hh = u.wrap (p.x, y, p.w, hint, c.dim, false);
    if (p.y + p.h - y - hh - 6 >= (int) kinds.size() * 27) { u.wrap (p.x, y, p.w, hint, c.dim); y += hh + 6; }
    const int lw = 78;
    for (const auto& k : kinds)
    {
        const auto label = trimRoleLabel (k.role);
        u.tx (p.x, y, label, c.ink);
        SliderOpts o; o.def = 1.0f / kMaxTrim; o.snap = o.def;
        o.tip = "How bright the " + label.toLowerCase() + " lights are here, against what the looks say: below 100 % darker, above brighter (up to full). "
                "Double-click: 100 %";
        u.slider (id ("caltrim", (int) k.role), p.x + lw, y, p.w - lw - 42, k.trim / kMaxTrim,
                  [this, role = k.role] (float v) { setTrim (role, std::round (v * kMaxTrim * 100.0f) / 100.0f); }, o);
        u.txr (p.x + p.w, y, juce::String (juce::roundToInt (k.trim * 100.0f)) + " %", c.num);
        u.tx (p.x + lw, y + 12, Ui::fit (k.lights.joinIntoString (", "), (p.w - lw) / 6), c.dim);
        y += 27;
    }
}

void CalibrateSection::setTrim (FixtureRole role, float value)
{
    Trims now;
    processor.editShow ([&] (Show& sh)
    {
        sh.trims[(size_t) role] = juce::jlimit (0.0f, kMaxTrim, value);
        now = sh.trims;
    });
    // the app: the place in use keeps them (each place its own)
    if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->trimsHere) hooks->trimsHere (now);
}

//==============================================================================
// head positions: where the moving heads point, by name, aimed per head

// step 4: how far the head may lean and turn (Calibration::rangeOn): the looks' movement is spread over it
void CalibrateSection::moveRange (Ui& u, const Box& p, int& y)
{
    const auto& c = u.c;
    struct R { Calibration cal; bool left = true; };
    const auto r = processor.readShow ([fi = wizHead] (const Show& sh)
    {
        R out;
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return out;
        const auto& f = sh.fixtures[(size_t) fi];
        out.cal = f.cal;
        out.left = std::cos (juce::degreesToRadians (f.aim)) < 0.0f;   // + pan is the audience's left (a head standing up)
        return out;
    });
    const auto deg = juce::String::fromUTF8 ("\xc2\xb0");
    auto tiltWords = [deg] (float d) { const int a = juce::roundToInt (std::abs (d)); return a == 0 ? juce::String ("straight up") : juce::String (a) + deg + (d > 0 ? " forwards" : " backwards"); };
    auto panWords = [deg, left = r.left] (float d) { const int a = juce::roundToInt (std::abs (d)); return a == 0 ? juce::String ("at the audience") : juce::String (a) + deg + ((d > 0) == left ? " left" : " right"); };
    // the choice first: the looks as they're written, or a range (and only then its handles, which work at once)
    {
        BtnOpts asLooks; asLooks.on = ! r.cal.rangeOn;
        asLooks.tip = "No range: the looks move this head exactly as they're written";
        asLooks.act = [this]
        {
            processor.editShow ([fi = wizHead] (Show& sh)
            {
                if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
                auto& k = sh.fixtures[(size_t) fi].cal;
                if (! k.rangeOn) return;
                auto before = k; before.rangePaused = false;
                k.rangeOn = false;
                sh.keepAims (fi, before);   // its spots stay where they are
            });
        };
        const int used = u.btn ("calrangelooks", p.x, y, "As my looks move it", asLooks);
        BtnOpts give; give.on = r.cal.rangeOn;
        give.tip = "A range in degrees: the looks' movement is spread over it, so small sways use all of it (it works at once)";
        give.act = [this] { setMoveRange ([] (Calibration&) {}); };
        u.btn ("calrangeon", p.x + used + 6, y, "Give it a range", give);
        y += 24;
    }
    if (! r.cal.rangeOn)
    {
        // what the looks do with it now, in degrees (as they're written, through the head's own angles)
        const auto span = processor.readShow ([fi = wizHead] (const Show& sh) { return sh.lookSpanOf (fi); });
        auto tiltDeg = [&r] (int v) { return ((float) v - 128.0f) / 255.0f * r.cal.tiltRange; };
        auto panDeg = [&r] (int v) { return ((float) v - 128.0f) / 255.0f * r.cal.panRange; };
        const auto text = "Your looks lean it from " + tiltWords (tiltDeg (span[0])) + " to " + tiltWords (tiltDeg (span[1]))
                        + " and turn it from " + panWords (panDeg (span[2])) + " to " + panWords (panDeg (span[3])) + ".";
        y += u.wrap (p.x, y, p.w, text, c.num) + 6;
        return;
    }
    const float tiltHalf = juce::jmax (10.0f, r.cal.tiltRange * 0.5f), panHalf = juce::jmax (10.0f, r.cal.panRange * 0.5f);
    u.tx (p.x, y, Ui::fit ("Tilt: " + tiltWords (r.cal.tiltFrom) + " to " + tiltWords (r.cal.tiltTo), p.w / 6), c.num);
    y += 12;
    spanRow (u, "calrangetilt", p.x, y, p.w, 30, {}, r.cal.tiltFrom, r.cal.tiltTo, -tiltHalf, tiltHalf, 5.0f,
             [this] (float lo, float hi) { setMoveRange ([lo, hi] (Calibration& k) { k.tiltFrom = lo; k.tiltTo = hi; }); },
             "How far the head may lean, in degrees from straight up; more is further forwards, towards the audience");
    u.tx (p.x, y, Ui::fit ("Pan: " + panWords (r.cal.panFrom) + " to " + panWords (r.cal.panTo), p.w / 6), c.num);
    y += 12;
    spanRow (u, "calrangepan", p.x, y, p.w, 30, {}, r.cal.panFrom, r.cal.panTo, -panHalf, panHalf, 5.0f,
             [this] (float lo, float hi) { setMoveRange ([lo, hi] (Calibration& k) { k.panFrom = lo; k.panTo = hi; }); },
             "How far the head may turn, in degrees from facing the audience (left and right as the audience sees it)");
    y += 3;
    BtnOpts fit; fit.icon = "sel"; fit.tip = "Reads how far this head's looks move it and spreads that over the range: small sways then use all of it. Again after you've made new looks";
    fit.act = [this]
    {
        const auto span = processor.readShow ([fi = wizHead] (const Show& sh) { return sh.lookSpanOf (fi); });
        setMoveRange ([span] (Calibration& k) { k.lookTiltLo = span[0]; k.lookTiltHi = span[1]; k.lookPanLo = span[2]; k.lookPanHi = span[3]; });
    };
    int bx = p.x;
    auto next = [&] (const juce::String& word) { const int bw = Ui::btnW (word); if (bx > p.x && bx + bw > p.x + p.w) { bx = p.x; y += 21; } };
    bx += u.btn ("calrangefit", bx, y, "Fit to looks", fit) + 3;
    BtnOpts all; all.icon = "copy"; all.tip = "Gives the other moving heads this range too (each fitted to its own looks; the pan turned round for a head on the other side, so both turn outwards)";
    all.act = [this]
    {
        const int fi = wizHead;
        const auto heads = movingHeads();
        processor.editShow ([fi, heads] (Show& sh)
        {
            if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
            const auto& from = sh.fixtures[(size_t) fi];
            for (int h : heads)
            {
                if (h == fi || ! juce::isPositiveAndBelow (h, (int) sh.fixtures.size())) continue;
                const auto span = sh.lookSpanOf (h);
                auto& k = sh.fixtures[(size_t) h].cal;
                auto before = k; before.rangePaused = false;
                k.rangeOn = from.cal.rangeOn;
                k.tiltFrom = from.cal.tiltFrom; k.tiltTo = from.cal.tiltTo;
                const bool mirrored = (from.x < 0.5f) != (sh.fixtures[(size_t) h].x < 0.5f);
                k.panFrom = mirrored ? -from.cal.panTo : from.cal.panFrom;
                k.panTo = mirrored ? -from.cal.panFrom : from.cal.panTo;
                k.lookTiltLo = span[0]; k.lookTiltHi = span[1]; k.lookPanLo = span[2]; k.lookPanHi = span[3];
                sh.keepAims (h, before);   // its spots stay where they are
            }
        });
    };
    next ("For all heads");
    u.btn ("calrangeall", bx, y, "For all heads", all);
    y += 24;
}

void CalibrateSection::setMoveRange (std::function<void (Calibration&)> change)
{
    processor.editShow ([fi = wizHead, change] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
        auto& k = sh.fixtures[(size_t) fi].cal;
        auto before = k; before.rangePaused = false;
        if (! k.rangeOn && k.lookTiltLo == 0 && k.lookTiltHi == 255 && k.lookPanLo == 0 && k.lookPanHi == 255)
        {
            // the first time: fitted to the head's looks
            const auto span = sh.lookSpanOf (fi);
            k.lookTiltLo = span[0]; k.lookTiltHi = span[1]; k.lookPanLo = span[2]; k.lookPanHi = span[3];
        }
        k.rangeOn = true;
        change (k);
        sh.keepAims (fi, before);   // its spots stay where they are
    });
}

void CalibrateSection::spanRow (Ui& u, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, float lo, float hi, float least, float most, float step,
                                std::function<void (float, float)> set, const juce::String& tip)
{
    auto& s = u.s; const auto& c = u.c;
    u.tx (x, y, label, c.dim);
    const int sx = x + lw, sw = w - lw - 6;
    auto at = [=] (float v) { return sx + juce::roundToInt ((juce::jlimit (least, most, v) - least) / (most - least) * (float) (sw - 1)); };
    const int lx = at (lo), hx = at (hi), mid = at (0.0f);
    const bool over = u.hot (sid);
    s.dots (sx, y + 5, sw, 2, c.line);
    s.fill (mid, y + 1, 1, 10, c.line);
    s.fill (lx, y + 5, hx - lx, 2, c.acc);
    for (int hxx : { lx, hx }) { s.fill (hxx - 2, y, 6, 12, c.bg); s.fill (hxx - 1, y + 1, 4, 10, over ? c.white : c.hi); }
    auto& r = u.region (sid, sx - 3, y, sw + 6, 12);
    r.cursor = Region::ew;
    r.tip = tip + ": drag either end";
    auto valueAt = [=] (int px) { return juce::jlimit (least, most, std::round ((least + (float) (px - sx) / (float) (sw - 1) * (most - least)) / step) * step); };
    auto move = [this, lo, hi, set] (float v) { if (rangeHandle == 0) set (juce::jmin (v, hi), hi); else set (lo, juce::jmax (v, lo)); };
    r.down = [this, lo, hi, valueAt, move] (const Pointer& m, const juce::ModifierKeys&)
    {
        const float v = valueAt (m.x), dl = std::abs (v - lo), dh = std::abs (v - hi);
        rangeHandle = dl < dh ? 0 : dl > dh ? 1 : (v < lo ? 0 : 1);
        move (v);
    };
    r.drag = [valueAt, move] (const Pointer& m, const juce::ModifierKeys&) { move (valueAt (m.x)); };
    y += 15;
}

//==============================================================================
// light timing: the lights earlier or later than the sound (the stage view stays with the sound)

void CalibrateSection::timingFace (Ui& u, const Box& p)
{
    const auto& c = u.c;
    int y = p.y + 3;
    const float ms = processor.getLightDelay(), stage = processor.getStageDelay();
    auto row = [&] (const char* sid, const char* label, float now, std::function<void (float)> set, const char* tip)
    {
        u.tx (p.x, y, label, c.dim);
        SliderOpts o; o.def = 0.5f; o.snap = 0.5f; o.tip = juce::String (tip) + " Double-click: back to 0";
        u.slider (sid, p.x + 72, y, p.w - 72 - 54, (now + 250.0f) / 500.0f, [set] (float v) { set (std::round ((v * 500.0f - 250.0f) / 5.0f) * 5.0f); }, o);
        u.txr (p.x + p.w, y, msText (now), c.num);
        y += 18;
    };
    row ("callighttiming", "Lights", ms, [this] (float v) { processor.setLightDelay (v); }, "Left: the lights earlier, right: later, than the sound.");
    row ("calstagetiming", "Visualizer", stage, [this] (float v) { processor.setStageDelay (v); }, "Left: the visualizer earlier, right: later, than the sound.");
    y += 6;
    juce::String s = juce::roundToInt (ms) == 0 ? juce::String ("Lights: they go out as the show plays. If they come late (the box, the fixtures), move left; if they come early, right.")
                   : ms > 0.0f ? "Lights: " + juce::String (juce::roundToInt (ms)) + " ms later than the sound."
                               : "Lights: " + juce::String (juce::roundToInt (-ms)) + " ms earlier than the sound.";
    y += u.wrap (p.x, y, p.w, s, c.ink) + 6;
    const juce::String st2 = "Visualizer: " + (juce::roundToInt (stage) == 0 ? juce::String ("with what you hear. If it looks late or early on this computer, move it.")
                                                             : juce::String (juce::roundToInt (std::abs (stage))) + (stage > 0.0f ? " ms later" : " ms earlier")
                                                                   + " than what you hear (the lights don't change).");
    y += u.wrap (p.x, y, p.w, st2, c.ink) + 12;

    // the strobe limit (the show's)
    const bool limit = processor.readShow ([] (const Show& sh) { return sh.strobeLimit; });
    u.tx (p.x, y + 3, "Strobe limit", c.dim);
    u.onoff ("calstrobelimit", p.x + 78, y, limit, [this, limit]
    {
        auto setTo = [&pr = processor] (bool v) { pr.editShow ([v] (Show& sh) { sh.strobeLimit = v; }); };
        setTo (! limit);
        EditPlan step;
        step.name = ! limit ? "Hedron: strobe limit on" : "Hedron: strobe limit off";
        processor.getReaper().applyEdit (step, 0, nullptr, [setTo, limit] { setTo (limit); }, [setTo, limit] { setTo (! limit); });
    }, "On: no strobe faster than 8 flashes a second, and one holds steady after 8 seconds. Off: they flash as the looks and pads say. Saved with the show");
    y += 21;
    u.wrap (p.x, y, p.w, limit ? "Keeps strobes kind to the audience's eyes. Switch it off for a show that wants long, fast strobe."
                               : "Off: strobes flash as fast and as long as the looks say. Fast, long strobe can set off seizures in photosensitive people: tell the venue, which may put "
                                 "a strobe warning at the door.", limit ? c.dim : c.hot);
}

}
