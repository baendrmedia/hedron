#include "TubeCalibrate.h"

// The Calibrate section's Brightness, Positions, Align and Timing faces (the section: TubeCalibrate.h).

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

void CalibrateSection::positionsFace (Ui& u, const Box& p)
{
    const auto& c = u.c;
    struct Info { juce::StringArray names; std::vector<int> aimed; int heads = 0; };
    const auto info = processor.readShow ([] (const Show& sh)
    {
        Info in;
        in.names = sh.headPositions;
        for (const auto& name : sh.headPositions)
        {
            int n = 0;
            for (const auto& f : sh.fixtures)
                if (const auto* t = sh.typeOf (f); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0 && f.aims.count (name) > 0) ++n;
            in.aimed.push_back (n);
        }
        for (const auto& f : sh.fixtures)
            if (const auto* t = sh.typeOf (f); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0) ++in.heads;
        return in;
    });
    // (a position renamed or removed elsewhere, the heads gone: no more aiming at it)
    if (aimingAt.isNotEmpty() && (info.heads == 0 || ! info.names.contains (aimingAt))) startAiming ({});
    if (aimingAt.isNotEmpty()) { aimingPanel (u, p); return; }

    int y = p.y;
    const juce::String hint ("Where the moving heads point, by name. Aim each head at each spot once per room: looks and pads that use a position "
                             "(and made looks, once a position is aimed) land there.");
    const int hh = u.wrap (p.x, y, p.w, hint, c.dim, false);
    if (p.h - hh - 6 >= (info.names.size() + 1) * 21 + (posNote.isNotEmpty() ? 30 : 0)) { u.wrap (p.x, y, p.w, hint, c.dim); y += hh + 6; }

    for (int i = 0; i < info.names.size(); ++i)
    {
        const auto name = info.names[i];
        const int aimed = info.aimed[(size_t) i];
        FieldOpts fo; fo.hint = "Name"; fo.tip = "The position's name: click to rename it (the looks and pads that use it follow)";
        fo.commit = [this, name] (const juce::String& typed)
        {
            const auto to = typed.trim();
            bool ok = false;
            processor.editShow ([&] (Show& sh) { ok = sh.renameHeadPosition (name, to); });
            if (ok) { posNote.clear(); if (aimingAt == name) aimingAt = to; }
        };
        u.field (id ("calposname", i), p.x, y, 108, name, fo);
        const auto status = info.heads == 0 ? juce::String ("no heads") : aimed == 0 ? juce::String ("not aimed yet")
                                                                                     : "aimed " + juce::String (aimed) + "/" + juce::String (info.heads);
        u.tx (p.x + 114, y + 3, status, aimed > 0 && aimed == info.heads ? c.ink : c.dim);
        const int dw = 18, pw = Ui::btnW ("Pad"), aw = Ui::btnW ("Aim");
        int bx = p.x + p.w - dw;
        BtnOpts del; del.icon = "trash"; del.tip = "Remove " + name + " (asks first)"; del.act = [this, name] { removePosition (name); };
        u.btn (id ("calposdel", i), bx, y, {}, del);
        bx -= pw + 3;
        BtnOpts pad; pad.icon = "plus";
        pad.tip = "A flash pad that points the heads at " + name + " (only where they point: it goes under the looks and color pads), with its look in My looks";
        pad.act = [this, name]
        {
            int made = -1;
            processor.editShow ([&] (Show& sh) { made = sh.addPositionPad (name); });
            posNote = made < 0 ? juce::String ("The pads (or My looks) are full: make room for a pad first.")
                               : "Pad " + juce::String (made + 1) + " (\"Heads: " + name + "\") points the heads at " + name + ". It's on the Show page with the other pads.";
        };
        u.btn (id ("calpospad", i), bx, y, "Pad", pad);
        bx -= aw + 3;
        if (info.heads > 0)
        {
            BtnOpts aim; aim.icon = "pointer"; aim.tip = "Point the heads at " + name + " and aim each one there";
            aim.act = [this, name] { startAiming (name); };
            u.btn (id ("calposaim", i), bx, y, "Aim", aim);
        }
        y += 21;
    }
    if (info.names.size() < kMaxHeadPositions)
    {
        BtnOpts add; add.icon = "plus"; add.tip = "A new head position (up to " + juce::String (kMaxHeadPositions) + ")";
        add.act = [this, &u]
        {
            int made = -1;
            processor.editShow ([&made] (Show& sh)
            {
                if (sh.headPositions.size() >= kMaxHeadPositions) return;
                juce::String name = "Position";
                for (int n = 2; sh.headPosition (name).isNotEmpty(); ++n) name = "Position " + juce::String (n);
                sh.headPositions.add (name);
                made = sh.headPositions.size() - 1;
            });
            posNote.clear();
            if (made >= 0) u.editNow (id ("calposname", made));
        };
        u.btn ("calposadd", p.x, y, "Add", add);
        y += 24;
    }
    if (posNote.isNotEmpty())
    {
        // (as many of its lines as there is room for; the whole of it in the tip)
        const int nh = juce::jmin (u.wrap (p.x, y, p.w, posNote, c.ink, false), (p.y + p.h - y) / 12 * 12);
        u.s.clip (p.x, y, p.w, nh);
        u.wrap (p.x, y, p.w, posNote, c.ink);
        u.s.unclip();
        u.region ("calposnote", p.x, y, p.w, juce::jmax (12, nh)).tip = posNote;
    }
}

void CalibrateSection::aimingPanel (Ui& u, const Box& p)
{
    const auto& c = u.c;
    int y = p.y;
    u.tx (p.x, y, "Aiming: ", c.info);
    u.tx (p.x + 48, y, Ui::fit (aimingAt, (p.w - 48) / 6), c.hi);
    y += 15;
    y += u.wrap (p.x, y, p.w, "Every head points at " + aimingAt + " (where it was aimed, or a first guess), lit white. Pick a head, then Tilt and Pan "
                              "until its beam lands on the spot. Each step is kept.", c.dim) + 6;
    // the heads: the one the buttons move
    const auto heads = movingHeads();
    if (std::find (heads.begin(), heads.end(), aimHead) == heads.end()) aimHead = heads.empty() ? -1 : heads.front();
    int bx = p.x;
    for (int fi : heads)
    {
        const auto name = processor.readShow ([fi] (const Show& sh) { return sh.fixtures[(size_t) fi].name; });
        BtnOpts o; o.on = fi == aimHead; o.tip = "The head the Tilt and Pan buttons move (or pick it on the stage)";
        o.act = [this, fi] { pickAimHead (fi); };
        const int bw = Ui::btnW (name);
        if (bx + bw > p.x + p.w) { bx = p.x; y += 21; }
        bx += u.btn (id ("calaimhead", fi), bx, y, name, o) + 3;
    }
    y += 24;
    u.tx (p.x, y + 3, "Tilt", c.dim);
    nudgeRow (u, "calaimtilt", p.x + 36, y, "Tilt", [this] (int a) { nudgeAim (false, a); });
    y += 21;
    u.tx (p.x, y + 3, "Pan", c.dim);
    nudgeRow (u, "calaimpan", p.x + 36, y, "Pan", [this] (int a) { nudgeAim (true, a); });
    y += 24;
    const auto readout = processor.readShow ([this] (const Show& sh)
    {
        if (! juce::isPositiveAndBelow (aimHead, (int) sh.fixtures.size())) return juce::String();
        const auto& f = sh.fixtures[(size_t) aimHead];
        const auto aim = sh.aimFor (aimHead, aimingAt);
        return f.name + ": pan " + juce::String (aim.pan) + ", tilt " + juce::String (aim.tilt) + (f.aims.count (aimingAt) > 0 ? juce::String() : juce::String (" (a first guess)"));
    });
    const int dw = Ui::btnW ("Done");
    u.tx (p.x, y + 3, Ui::fit (readout, (p.w - dw - 6) / 6), c.num);
    u.region ("calaimreadout", p.x, y, p.w - dw - 6, 18).tip = readout;
    BtnOpts d; d.icon = "check"; d.tip = "Done aiming: the heads go back to what plays"; d.act = [this] { startAiming ({}); };
    u.btn ("calaimdone", p.x + p.w - dw, y, "Done", d);
}

void CalibrateSection::startAiming (const juce::String& position)
{
    if (position.isNotEmpty() && alignStep > 0) setStep (0);
    aimingAt = position;
    posNote.clear();
    if (position.isEmpty())
    {
        testOn = false;
        processor.stopTest();
        return;
    }
    const auto heads = movingHeads();
    if (std::find (heads.begin(), heads.end(), aimHead) == heads.end()) aimHead = heads.empty() ? -1 : heads.front();
    aimTest();
}

void CalibrateSection::pickAimHead (int fixture)
{
    aimHead = fixture;
    aimTest();
}

void CalibrateSection::aimTest()
{
    if (aimingAt.isEmpty()) return;
    const auto heads = movingHeads();
    std::map<int, Fixture::Aim> aims;
    processor.readShow ([&] (const Show& sh) { for (int fi : heads) aims[fi] = sh.aimFor (fi, aimingAt); return 0; });
    processor.setTest (heads, TestMode::White);
    processor.setTestAims (std::move (aims));
}

void CalibrateSection::nudgeAim (bool pan, int amount)
{
    if (aimingAt.isEmpty() || aimHead < 0) return;
    const auto position = aimingAt;
    const int fi = aimHead;
    processor.editShow ([&] (Show& sh)
    {
        auto aim = sh.aimFor (fi, position);
        (pan ? aim.pan : aim.tilt) += amount;
        sh.setAim (fi, position, aim);   // kept at once; the looks that aim there follow
    });
    aimTest();
}

void CalibrateSection::removePosition (const juce::String& position)
{
    Answer rm; rm.label = "Remove"; rm.icon = "trash"; rm.danger = true;
    rm.act = [this, position]
    {
        if (aimingAt == position) startAiming ({});
        posNote.clear();
        processor.editShow ([&] (Show& sh) { sh.removeHeadPosition (position); });
    };
    Answer keep; keep.label = "Cancel"; keep.icon = "close";
    front.ask ("Remove the head position \"" + position + "\"?", "The heads' aims for it go. Looks and pads that use it point where a first guess puts them.", { rm, keep });
}

//==============================================================================
// the guided alignment of the moving heads

void CalibrateSection::alignFace (Ui& u, const Box& p)
{
    const auto& c = u.c;
    const auto heads = movingHeads();
    if (alignStep > 0 && std::find (heads.begin(), heads.end(), alignFixture) == heads.end()) setStep (0);
    int y = p.y;
    if (heads.empty()) { u.wrap (p.x, y + 3, p.w, "No moving heads in the patch.", c.dim); return; }
    if (alignStep == 0)
        y += u.wrap (p.x, y, p.w, "Makes each real head point where the visualizer shows it. Do it once per head, at the rehearsal space, with the lights on. "
                                  "Pick a head:", c.dim) + 6;
    int bx = p.x;
    for (int fi : heads)
    {
        const auto name = processor.readShow ([fi] (const Show& sh) { return sh.fixtures[(size_t) fi].name; });
        BtnOpts o; o.on = alignStep > 0 && fi == alignFixture; o.tip = "Align " + name + ": step by step, while you look at the real head";
        o.act = [this, fi] { startAlign (fi); };
        const int bw = Ui::btnW (name);
        if (bx + bw > p.x + p.w) { bx = p.x; y += 21; }
        bx += u.btn (id ("calalignhead", fi), bx, y, name, o) + 3;
    }
    y += 24;
    if (alignStep == 0) return;

    struct S { const char* title; const char* text; bool tilt, pan, question; };
    static const S steps[] = {
        { "", "", false, false, false },
        { "Step 1 of 4: straight up",
          "The head should now point straight up (like the visualizer). Use the Tilt buttons until the real beam points straight up, or straight down "
          "if the head hangs from a truss.", true, false, false },
        { "Step 2 of 4: towards the audience",
          "The head now leans forward. Use the Pan buttons until the real beam leans straight towards the audience (the middle of the room). If it "
          "leans backwards, Turn it round.", false, true, false },
        { "Step 3 of 4: left or right",
          "Now it leans to one side. Compare the real beam with the visualizer: does it lean to the same side of the stage (as seen from the audience)?",
          false, false, true },
        { "Step 4 of 4: where it may move",
          "How far may the head lean forwards and turn to the sides? Hedron spreads the movement your looks use over this range, for the real head and "
          "the visualizer alike. The head moves through it now. (Its own angles, on the Head tab, come from its manual.)", false, false, false },
        { "Done",
          "The head sweeps from side to side: the real beam and the visualizer should move together. Finish, or pick the other head.", false, false, false },
    };
    const auto& stp = steps[alignStep];
    u.tx (p.x, y, stp.title, c.hi);
    y += 15;
    y += u.wrap (p.x, y, p.w, stp.text, c.ink) + 6;
    if (stp.tilt)
    {
        u.tx (p.x, y + 3, "Tilt", c.dim);
        nudgeRow (u, "calaligntilt", p.x + 36, y, "Tilt", [this] (int a) { nudge (false, a); });
        y += 24;
    }
    if (stp.pan)
    {
        u.tx (p.x, y + 3, "Pan", c.dim);
        const int used = nudgeRow (u, "calalignpan", p.x + 36, y, "Pan", [this] (int a) { nudge (true, a); });
        BtnOpts t; t.icon = "redo"; t.tip = "The beam leans backwards instead of forwards: turn the head half way round";
        t.act = [this]
        {
            const auto range = processor.readShow ([this] (const Show& sh) { return juce::isPositiveAndBelow (alignFixture, (int) sh.fixtures.size()) ? sh.fixtures[(size_t) alignFixture].cal.panRange : 540.0f; });
            nudge (true, juce::roundToInt (180.0f / range * 255.0f));
        };
        u.btn ("calalignturn", p.x + 36 + used + 3, y, "Turn", t);
        y += 24;
    }
    if (alignStep == 4) moveRange (u, p, y);
    if (stp.question)
    {
        BtnOpts yes; yes.icon = "check"; yes.tip = "Yes, it leans to the same side: on to where it may move"; yes.act = [this] { setStep (4); };
        const int used = u.btn ("calalignsame", p.x, y, "Same side", yes);
        BtnOpts no; no.icon = "close"; no.tip = "No, the other side: flips the pan direction for this head (one mirrored in its own menu, or hung the other way), then look again";
        no.act = [this]
        {
            const int fi = alignFixture;
            processor.editShow ([fi] (Show& sh)
            {
                if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
                auto& cal = sh.fixtures[(size_t) fi].cal;
                cal.panInvert = ! cal.panInvert;
                cal.panOffset += cal.panInvert ? 1 : -1;     // keeps "facing the audience" where step 2 put it
            }, true);
            setStep (3);   // look again
        };
        u.btn ("calalignother", p.x + used + 6, y, "Other side", no);
        y += 24;
    }
    // Back and Next along the bottom, the offsets so far above them
    const int by = juce::jmax (y, p.y + p.h - 18);
    const auto cal = processor.readShow ([this] (const Show& s)
    {
        return juce::isPositiveAndBelow (alignFixture, (int) s.fixtures.size()) ? s.fixtures[(size_t) alignFixture].cal : Calibration {};
    });
    const auto readout = "Pan offset " + signedText (cal.panOffset) + ", tilt offset " + signedText (cal.tiltOffset)
                       + (cal.panInvert ? ", pan flipped" : "") + (cal.tiltInvert ? ", tilt flipped" : "");
    if (alignStep > 1)
    {
        BtnOpts b; b.icon = "left"; b.tip = "The step before"; b.act = [this] { setStep (alignStep - 1); };
        u.btn ("calalignback", p.x, by, "Back", b);
    }
    if (! stp.question)
    {
        const juce::String label = alignStep == 5 ? "Finish" : "Next";
        BtnOpts n; n.icon = alignStep == 5 ? "check" : "right"; n.tip = alignStep == 5 ? "Done with this head: it goes back to what plays" : "On to the next step";
        n.act = [this] { setStep (alignStep >= 5 ? 0 : alignStep + 1); };
        u.btn ("calalignnext", p.x + p.w - Ui::btnW (label), by, label, n);
    }
    // (on the line above the buttons when there is one, else between them)
    const int bw = Ui::btnW ("Back") + 6, nw = Ui::btnW ("Finish") + 6;
    const bool above = by - 15 >= y;
    const int rx = above ? p.x : p.x + bw, ry = above ? by - 15 : by + 3, rw = above ? p.w : p.w - bw - nw;
    u.tx (rx, ry, Ui::fit (readout, rw / 6), c.num);
    u.region ("calalignreadout", rx, ry, rw, 12).tip = readout;
}

// step 4: how far the head may lean and turn (Calibration::rangeOn): the looks' movement is spread over it
void CalibrateSection::moveRange (Ui& u, const Box& p, int& y)
{
    const auto& c = u.c;
    struct R { Calibration cal; bool left = true; };
    const auto r = processor.readShow ([fi = alignFixture] (const Show& sh)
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
    const float tiltHalf = juce::jmax (10.0f, r.cal.tiltRange * 0.5f), panHalf = juce::jmax (10.0f, r.cal.panRange * 0.5f);
    u.tx (p.x, y, Ui::fit ("Tilt: " + (r.cal.rangeOn ? tiltWords (r.cal.tiltFrom) + " to " + tiltWords (r.cal.tiltTo) : juce::String ("as the looks say")), p.w / 6), r.cal.rangeOn ? c.num : c.dim);
    y += 12;
    spanRow (u, "calrangetilt", p.x, y, p.w, 30, {}, r.cal.tiltFrom, r.cal.tiltTo, -tiltHalf, tiltHalf, 5.0f,
             [this] (float lo, float hi) { setMoveRange ([lo, hi] (Calibration& k) { k.tiltFrom = lo; k.tiltTo = hi; }); },
             "How far the head may lean, in degrees from straight up; more is further forwards, towards the audience");
    u.tx (p.x, y, Ui::fit ("Pan: " + (r.cal.rangeOn ? panWords (r.cal.panFrom) + " to " + panWords (r.cal.panTo) : juce::String ("as the looks say")), p.w / 6), r.cal.rangeOn ? c.num : c.dim);
    y += 12;
    spanRow (u, "calrangepan", p.x, y, p.w, 30, {}, r.cal.panFrom, r.cal.panTo, -panHalf, panHalf, 5.0f,
             [this] (float lo, float hi) { setMoveRange ([lo, hi] (Calibration& k) { k.panFrom = lo; k.panTo = hi; }); },
             "How far the head may turn, in degrees from facing the audience (left and right as the audience sees it)");
    y += 3;
    BtnOpts fit; fit.icon = "sel"; fit.tip = "Reads how far this head's looks move it and spreads that over the range: small sways then use all of it. Again after you've made new looks";
    fit.act = [this]
    {
        const auto span = processor.readShow ([fi = alignFixture] (const Show& sh) { return sh.lookSpanOf (fi); });
        setMoveRange ([span] (Calibration& k) { k.lookTiltLo = span[0]; k.lookTiltHi = span[1]; k.lookPanLo = span[2]; k.lookPanHi = span[3]; });
    };
    int bx = p.x;
    auto next = [&] (const juce::String& word) { const int bw = Ui::btnW (word); if (bx > p.x && bx + bw > p.x + p.w) { bx = p.x; y += 21; } };
    bx += u.btn ("calrangefit", bx, y, "Fit to looks", fit) + 3;
    BtnOpts all; all.icon = "copy"; all.tip = "Gives the other moving heads this range too (each fitted to its own looks; the pan turned round for a head on the other side, so both turn outwards)";
    all.act = [this]
    {
        const int fi = alignFixture;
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
                k.rangeOn = from.cal.rangeOn;
                k.tiltFrom = from.cal.tiltFrom; k.tiltTo = from.cal.tiltTo;
                const bool mirrored = (from.x < 0.5f) != (sh.fixtures[(size_t) h].x < 0.5f);
                k.panFrom = mirrored ? -from.cal.panTo : from.cal.panFrom;
                k.panTo = mirrored ? -from.cal.panFrom : from.cal.panTo;
                k.lookTiltLo = span[0]; k.lookTiltHi = span[1]; k.lookPanLo = span[2]; k.lookPanHi = span[3];
            }
        });
    };
    next ("For all heads");
    bx += u.btn ("calrangeall", bx, y, "For all heads", all) + 3;
    if (r.cal.rangeOn)
    {
        BtnOpts off; off.icon = "close"; off.tip = "No movement range for this head: the looks move it exactly as they're written";
        off.act = [this]
        {
            processor.editShow ([fi = alignFixture] (Show& sh) { if (juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) sh.fixtures[(size_t) fi].cal.rangeOn = false; });
        };
        next ("No range");
        u.btn ("calrangeoff", bx, y, "No range", off);
    }
    y += 24;
}

void CalibrateSection::setMoveRange (std::function<void (Calibration&)> change)
{
    processor.editShow ([fi = alignFixture, change] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
        auto& k = sh.fixtures[(size_t) fi].cal;
        if (! k.rangeOn && k.lookTiltLo == 0 && k.lookTiltHi == 255 && k.lookPanLo == 0 && k.lookPanHi == 255)
        {
            // the first time: fitted to the head's looks
            const auto span = sh.lookSpanOf (fi);
            k.lookTiltLo = span[0]; k.lookTiltHi = span[1]; k.lookPanLo = span[2]; k.lookPanHi = span[3];
        }
        k.rangeOn = true;
        change (k);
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

void CalibrateSection::startAlign (int fixture)
{
    if (aimingAt.isNotEmpty()) startAiming ({});
    alignFixture = fixture;
    // the stage view reads pan/tilt the way the looks are written: 128 = facing the audience / straight up
    processor.editShow ([fixture] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fixture, (int) sh.fixtures.size())) return;
        auto& cal = sh.fixtures[(size_t) fixture].cal;
        cal.panCentre = 128;
        cal.tiltCentre = 128;
    }, true);
    st.sel = { fixture };
    lastSel = st.sel;
    setStep (1);
}

void CalibrateSection::setStep (int step)
{
    alignStep = juce::jlimit (0, 5, step);
    if (alignStep > 0)
    {
        mode = TestMode::Position;
        testOn = true;
        sweepPhase = 0.0;
        sendAlignPosition();
    }
    else stopTesting();
}

void CalibrateSection::sendAlignPosition()
{
    // where the look-side values ask the head to point in each step (the stage view draws exactly this)
    int pan = 128, tilt = 128;
    if (alignStep == 2) tilt = 170;
    if (alignStep == 3) { pan = 168; tilt = 170; }
    if (alignStep == 4)
    {
        // through the range: the looks' span, as the looks would move it (the range spreads it)
        const auto cal = processor.readShow ([this] (const Show& s) { return juce::isPositiveAndBelow (alignFixture, (int) s.fixtures.size()) ? s.fixtures[(size_t) alignFixture].cal : Calibration {}; });
        const double a = 0.5 + 0.5 * std::sin (sweepPhase * 0.9), b = 0.5 + 0.5 * std::sin (sweepPhase * 0.55);
        pan  = cal.rangeOn ? juce::roundToInt (cal.lookPanLo + a * (cal.lookPanHi - cal.lookPanLo)) : 128;
        tilt = cal.rangeOn ? juce::roundToInt (cal.lookTiltLo + b * (cal.lookTiltHi - cal.lookTiltLo)) : 170;
    }
    if (alignStep == 5) { pan = 128 + juce::roundToInt (40.0 * std::sin (sweepPhase * 1.3)); tilt = 170; }
    testPan = pan; testTilt = tilt;
    processor.setTestPosition (pan, tilt);
    processor.setTest ({ alignFixture }, TestMode::Position);
}

void CalibrateSection::nudge (bool pan, int amount)
{
    const int fi = alignFixture;
    processor.editShow ([fi, pan, amount] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
        auto& cal = sh.fixtures[(size_t) fi].cal;
        auto& v = pan ? cal.panOffset : cal.tiltOffset;
        v = juce::jlimit (-255, 255, v + amount);
    }, true);   // rebuilds the output corrections
    sendAlignPosition();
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
