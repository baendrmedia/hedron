#include "TubeCalibrate.h"
#include "TubeSheetsSetup.h"
#include "LookPreview.h"
#include "Stage3D.h"

// The Calibrate section's Heads face (the section: TubeCalibrate.h): the guided set-up of each moving head, the spots
// (head positions) the heads are aimed at, and the aim pad.
//
// The set-up goes through the steps in one order and each step changes one thing, so a later step never undoes an
// earlier one: Find (is it the head that moves, and does anything arrive), Mount (standing or hanging), Up (tilt
// offset), Audience (pan offset, or half a turn), Side (pan the other way round), Flip (the pan range, from reaching
// one spot two ways), Level (the tilt range, from straight up to level), Range (where the looks may move it), Spots
// (aiming at Singer, Drummer ...) and Done. While it aligns (Find to Level) the head's movement range is lifted, so
// the steps point it at real angles; every change keeps the head's aims where the real head lands (Show::keepAims).
// The path along the top goes straight to any step, to do just that one again: nothing else is reset.

namespace sl::tube
{

using namespace sl::app;

namespace
{
    int degSteps (float deg, float range) { return juce::roundToInt (deg / juce::jmax (1.0f, range) * 255.0f); }

    bool isHanging (const Fixture& f)
    {
        float a = std::fmod (f.aim, 360.0f);
        if (a > 180.0f) a -= 360.0f;
        if (a < -180.0f) a += 360.0f;
        return std::abs (a) < 90.0f;
    }

    /** The head can be sent there: inside 0-255, and what goes out (turned round, shifted) inside its limits. */
    bool reaches (const Calibration& k, int pan, int tilt)
    {
        auto ok = [] (int v, bool inv, int off, int lo, int hi)
        {
            if (v < 0 || v > 255) return false;
            const int raw = (inv ? 255 - v : v) + off;
            return raw >= lo && raw <= hi;
        };
        return ok (pan, k.panInvert, k.panOffset, k.panMin, k.panMax) && ok (tilt, k.tiltInvert, k.tiltOffset, k.tiltMin, k.tiltMax);
    }

    struct HeadInfo { juce::String name; Calibration cal; bool hanging = false; bool ok = false; int address = 1, universe = 1; };

    /** What a spot is for, in a line (the starting ones, by the words in their names; "" for one of the band's own), and
        for a head that can't reach it as it's mounted, that it's best skipped. */
    juce::String spotHint (const juce::String& position, bool hanging)
    {
        const auto n = position.toLowerCase();
        if (n.contains ("sing") || n.contains ("vocal") || n.contains ("vox")) return "Where the singer stands: aim at their face, a little above the mic.";
        if (n.contains ("drum")) return "The drummer: aim at the kit, about at their chest.";
        if (n.contains ("guitar") || n.contains ("bass") || n.contains ("keys")) return "Where that player stands: aim at their chest.";
        if (n.contains ("audience") || n.contains ("crowd")) return "Into the audience, over their heads (the big moments' sweeps start here). Not into their eyes.";
        if (n.contains ("floor"))
            return hanging ? juce::String ("A spot on the stage floor in front of the band, for looks that put the beams on the floor. Where it looks "
                                           "good: the middle at the front is fine.")
                           : juce::String ("A spot on the stage floor in front of the band. A head standing on the floor can't reach it (only the "
                                           "floor right beside itself): Skip it.");
        if (n.contains ("up") || n.contains ("sky"))
            return hanging ? juce::String ("Straight up: a hanging head can't. Aim it as high as it goes (a beam over the band), or Skip it.")
                           : juce::String ("Straight up into the air (the beams as pillars): with haze it shows.");
        return {};
    }
}

//==============================================================================
// the face

void CalibrateSection::headsFace (Ui& u, const Box& p)
{
    const auto heads = movingHeads();
    if (wizStep != stepNone && std::find (heads.begin(), heads.end(), wizHead) == heads.end()) endWizard();
    if (fineHead >= 0 && std::find (heads.begin(), heads.end(), fineHead) == heads.end()) fineHead = -1;
    if (aimingAt.isNotEmpty() && (heads.empty() || processor.readShow ([this] (const Show& sh) { return ! sh.headPositions.contains (aimingAt); })))
        startAiming ({});

    if (wizStep != stepNone) { wizardPane (u, p); return; }
    if (aimingAt.isNotEmpty()) { aimingPanel (u, p); return; }
    if (fineHead >= 0) { fineFace (u, p); return; }
    headList (u, p);
}

void CalibrateSection::headList (Ui& u, const Box& p)
{
    const auto& c = u.c;
    const auto heads = movingHeads();
    int y = p.y;
    if (heads.empty())
    {
        u.wrap (p.x, y + 3, p.w, "No moving heads in the patch. Add them in the Patch section, then set them up here.", c.dim);
        return;
    }
    const juce::String hint ("Set up each head once in every room, with the lights on: Hedron shows where it should point, you steer it "
                             "until the real beam matches. About two minutes a head.");
    const int rows = (int) heads.size() * 21;
    const int hh = u.wrap (p.x, y, p.w, hint, c.dim, false);
    if (p.h >= hh + 6 + rows + 15 + 21 * 3) { u.wrap (p.x, y, p.w, hint, c.dim); y += hh + 6; }

    for (int fi : heads)
    {
        const auto in = processor.readShow ([fi] (const Show& sh)
        {
            const auto& f = sh.fixtures[(size_t) fi];
            // (a head aligned the old way, before the set-up, counts as set up)
            const bool done = f.cal.aligned || f.cal.panOffset != 0 || f.cal.tiltOffset != 0 || f.cal.panInvert;
            return std::make_pair (f.name, done);
        });
        u.tx (p.x, y + 3, Ui::fit (in.first, 14), c.hi);
        u.tx (p.x + 90, y + 3, in.second ? juce::String ("set up") : juce::String ("not set up yet"), in.second ? c.ink : c.warn);
        const juce::String label = in.second ? "Again" : "Set up";
        const int sw = Ui::btnW (label), fw = 18;
        BtnOpts fine; fine.icon = "pencil"; fine.tip = "Fine-tune " + in.first + ": its own numbers (range, invert, limits), for those who know them";
        fine.act = [this, fi] { fineHead = fi; st.sel = { fi }; lastSel = st.sel; };
        u.btn (id ("calheadfine", fi), p.x + p.w - fw, y, {}, fine);
        BtnOpts go; go.icon = "right"; go.on = ! in.second;
        go.tip = (in.second ? "Set up " + in.first + " again" : "Set up " + in.first) + ": step by step, while you look at the real head";
        go.act = [this, fi] { startWizard (fi); };
        u.btn (id ("calheadsetup", fi), p.x + p.w - fw - 3 - sw, y, label, go);
        y += 21;
    }
    y += 6;
    u.tx (p.x, y, "Spots", c.info);
    u.tx (p.x + 42, y, Ui::fit ("where the heads point, by name", (p.w - 42) / 6), c.dim);
    y += 15;
    spotList (u, p.x, y, p.w, p.y + p.h);
}

void CalibrateSection::spotList (Ui& u, int x, int& y, int w, int bottom)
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
    for (int i = 0; i < info.names.size(); ++i)
    {
        const auto name = info.names[i];
        const int aimed = info.aimed[(size_t) i];
        FieldOpts fo; fo.hint = "Name"; fo.tip = "The spot's name: click to rename it (the looks and pads that use it follow)";
        fo.commit = [this, name] (const juce::String& typed)
        {
            const auto to = typed.trim();
            bool ok = false;
            processor.editShow ([&] (Show& sh) { ok = sh.renameHeadPosition (name, to); });
            if (ok) { posNote.clear(); if (aimingAt == name) aimingAt = to; }
        };
        u.field (id ("calposname", i), x, y, 108, name, fo);
        const auto status = info.heads == 0 ? juce::String ("no heads") : aimed == 0 ? juce::String ("not aimed yet")
                                                                                     : "aimed " + juce::String (aimed) + "/" + juce::String (info.heads);
        u.tx (x + 114, y + 3, status, aimed > 0 && aimed == info.heads ? c.ink : c.dim);
        const int dw = 18, pw = Ui::btnW ("Pad"), aw = Ui::btnW ("Aim");
        int bx = x + w - dw;
        BtnOpts del; del.icon = "trash"; del.tip = "Remove " + name + " (asks first)"; del.act = [this, name] { removePosition (name); };
        u.btn (id ("calposdel", i), bx, y, {}, del);
        bx -= pw + 3;
        BtnOpts pad; pad.icon = "plus";
        pad.tip = "A flash pad that points the heads at " + name + " (only where they point: it goes under the looks and colour pads), with its look in My looks";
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
            BtnOpts aim; aim.icon = "pointer"; aim.tip = "Point the heads at " + name + " and aim each one there (in a new room, aim them again)";
            aim.act = [this, name] { startAiming (name); };
            u.btn (id ("calposaim", i), bx, y, "Aim", aim);
        }
        y += 21;
    }
    if (info.names.size() < kMaxHeadPositions)
    {
        BtnOpts add; add.icon = "plus"; add.tip = "A new spot (up to " + juce::String (kMaxHeadPositions) + ")";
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
        u.btn ("calposadd", x, y, "Add", add);
        y += 24;
    }
    if (posNote.isNotEmpty())
    {
        // (as many of its lines as there is room for; the whole of it in the tip)
        const int nh = juce::jmin (u.wrap (x, y, w, posNote, c.ink, false), juce::jmax (12, (bottom - y) / 12 * 12));
        u.s.clip (x, y, w, nh);
        u.wrap (x, y, w, posNote, c.ink);
        u.s.unclip();
        u.region ("calposnote", x, y, w, juce::jmax (12, nh)).tip = posNote;
    }
}

//==============================================================================
// the aim pad

void CalibrateSection::aimPad (Ui& u, const std::string& sid, int x, int y, int w, int h, std::function<void (int, int)> moveTilt, const juce::String& what)
{
    // up moves the beam up, whichever way the head hangs: more tilt leans a hanging head's beam up towards level, a
    // standing head's down towards the floor
    auto move = [moveTilt, flip = padFlipY] (int dx, int dy) { moveTilt (dx, flip ? -dy : dy); };
    auto& s = u.s; const auto& c = u.c;
    const bool over = u.hot (sid) || u.held (sid);
    s.frame (x, y, w, h, over ? c.hi : c.line);
    s.dots (x + 4, y + h / 2, w - 8, 1, c.faint);
    s.fill (x + w / 2, y + 4, 1, h - 8, c.faint);
    u.txc (x, w, y + h / 2 - 14, "drag", over ? c.ink : c.dim);
    auto& r = u.region (sid, x, y, w, h);
    r.cursor = Region::cross;
    r.tip = "Drag to move " + what + " (Shift: finely), or the arrow buttons, or the arrow keys (Shift: ten steps at a time)";
    r.down = [this] (const Pointer& m, const juce::ModifierKeys&) { padFrom = { m.x, m.y }; padRest = padRestY = 0.0f; };
    r.drag = [this, move] (const Pointer& m, const juce::ModifierKeys& mods)
    {
        // like a console's trackball: so many steps for so far moved, finely with Shift
        const float k = mods.isShiftDown() ? 0.08f : 0.4f;
        padRest += (float) (m.x - padFrom.x) * k;
        padRestY += (float) (padFrom.y - m.y) * k;
        padFrom = { m.x, m.y };
        const int dx = (int) padRest, dy = (int) padRestY;
        padRest -= (float) dx; padRestY -= (float) dy;
        if (dx != 0 || dy != 0) move (dx, dy);
    };
    // the arrows round it, one step each
    const int bx = x + w + 6, by = y + (h - 18 * 3 - 6) / 2;
    auto arrow = [&] (const char* icon, const char* suffix, int ax, int ay, int dx, int dy, const char* tip)
    {
        BtnOpts b; b.icon = icon; b.tip = juce::String (tip) + " one step (the arrow key, Shift: ten)"; b.act = [move, dx, dy] { move (dx, dy); };
        u.btn (sid + suffix, ax, ay, {}, b);
    };
    arrow ("up", "u", bx + 21, by, 0, 1, "Up");
    arrow ("left", "l", bx, by + 21, -1, 0, "Left");
    arrow ("right", "r", bx + 42, by + 21, 1, 0, "Right");
    arrow ("down", "d", bx + 21, by + 42, 0, -1, "Down");
    padKeys = move;
}

//==============================================================================
// the set-up

void CalibrateSection::startWizard (int fixture)
{
    if (aimingAt.isNotEmpty()) startAiming ({});
    clearPauses();
    fineHead = -1;
    wizHead = fixture;
    wizNote.clear();
    spot = 0;
    // a head set up before: every step counts as done (the path goes straight to the one to do again)
    const bool before = processor.readShow ([fixture] (const Show& sh) { return juce::isPositiveAndBelow (fixture, (int) sh.fixtures.size()) && sh.fixtures[(size_t) fixture].cal.aligned; });
    wizDone = before ? (1 << (stepDone + 1)) - 2 : 0;
    // the stage view reads pan/tilt the way the looks are written (128 = facing the audience / straight up): the
    // set-up makes the real head match that, so the centers are 128 (the old way had them follow the real head)
    editHeadCal (fixture, [] (Calibration& k) { k.panCentre = 128; k.tiltCentre = 128; });
    st.sel = { fixture };
    lastSel = st.sel;
    setWizStep (stepFind);
}

void CalibrateSection::setWizStep (int step)
{
    // on to the next step: the one it leaves is done (a jump along the path, or Back, leaves the steps as they were)
    if (wizStep >= stepFind && step == wizStep + 1) wizDone |= 1 << wizStep;
    wizStep = juce::jlimit ((int) stepNone, (int) stepDone, step);
    if (wizStep == stepDone) wizDone |= 1 << stepDone;
    phase = 0.0;
    wizNote.clear();
    fitNote.clear(); fitUndoHead = -1;
    edgeNote.clear(); edgeWiden = nullptr;
    if (wizStep == stepNone) { endWizard(); return; }
    // while it aligns, the head points at real angles (its range lifted); from Range on the range works again
    pauseRange (wizStep >= stepFind && wizStep <= stepLevel);
    const auto cal = processor.readShow ([fi = wizHead] (const Show& sh) { return juce::isPositiveAndBelow (fi, (int) sh.fixtures.size()) ? sh.fixtures[(size_t) fi].cal : Calibration {}; });
    if (wizStep == stepFlip) flipSteps = degSteps (180.0f, cal.panRange);
    if (wizStep == stepLevel) levelSteps = juce::jlimit (64, 127, degSteps (90.0f, cal.tiltRange));
    if (wizStep == stepDone)
        processor.editShow ([fi = wizHead] (Show& sh) { if (juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) sh.fixtures[(size_t) fi].cal.aligned = true; });
    testOn = true;
    wizSend();
}

void CalibrateSection::jumpTo (int step)
{
    if (step == wizStep || step < stepFind || step > stepDone) return;
    edgeNote.clear(); edgeWiden = nullptr;
    // the spots: from the first one this head wasn't aimed at yet (all aimed: the first)
    if (step == stepSpots)
        spot = processor.readShow ([fi = wizHead] (const Show& sh)
        {
            if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return 0;
            for (int i = 0; i < sh.headPositions.size(); ++i)
                if (sh.fixtures[(size_t) fi].aims.count (sh.headPositions[i]) == 0) return i;
            return 0;
        });
    // (nothing is reset: each step starts from what the head has now, the flip and the level from its ranges)
    setWizStep (step);
}

void CalibrateSection::wizPath (Ui& u, const Box& p, int& y, bool hanging)
{
    const auto& c = u.c;
    static const char* const words[] = { "", "Find", "Hangs", "Up", "Front", "Side", "Turn", "Level", "Range", "Spots", "Done" };
    static const char* const titles[] = { "", "Find it", "How it hangs", "Straight up", "Towards the audience", "Left or right", "Check the turn",
                                          "Level", "Where it may move", "Spots", "Done" };
    int x = p.x;
    for (int s = stepFind; s <= stepDone; ++s)
    {
        const juce::String word = s == stepUp && hanging ? juce::String ("Down") : juce::String (words[s]);
        juce::String title = s == stepUp && hanging ? juce::String ("Straight down") : juce::String (titles[s]);
        const int tw = textWidth (word), gap = 8;
        if (x > p.x && x + tw > p.x + p.w) { x = p.x; y += 16; }
        const auto sid = id ("calwizpath", s);
        const bool now = s == wizStep, done = ((wizDone >> s) & 1) != 0, over = u.hot (sid);
        if (now) u.s.block (x - 3, y, tw + 6, 14, c.sel, 1);
        else if (over) u.s.block (x - 3, y, tw + 6, 14, c.faint, 1);
        u.tx (x, y + 1, word, now ? c.on : over ? c.hi : done ? c.ink : c.dim);
        if (done && ! now) u.s.hline (x, y + 13, tw, c.ink);
        auto& r = u.region (sid, x - 3, y, tw + 6, 14);
        r.on = now;
        r.tip = "Step " + juce::String (s) + ": " + title + (now ? juce::String (" (you're here)") : done ? juce::String (" (done)") : juce::String())
              + (now ? juce::String() : juce::String (": click to do just this step again (the others stay as they are)"));
        r.click = [this, s] { jumpTo (s); };
        x += tw;
        if (s < stepDone && x + gap < p.x + p.w) u.s.hline (x + 2, y + 7, gap - 5, c.line);
        x += gap;
    }
    y += 20;
}

void CalibrateSection::fitFromSpots()
{
    const int fi = wizHead;
    // (copied out, so the show isn't held while it works it out)
    struct In { bool ok = false; Fixture f; FixtureType t; stage3d::Size size; std::vector<stage3d::HeadFitSpot> spots; };
    const auto in = processor.readShow ([fi] (const Show& sh)
    {
        In r;
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return r;
        r.f = sh.fixtures[(size_t) fi];
        const auto* t = sh.typeOf (r.f);
        if (t == nullptr) return r;
        r.ok = true;
        r.t = *t;
        r.size = stage3d::stageSize (sh.visual);
        r.spots = stage3d::headFitSpots (sh, fi);
        return r;
    });
    if (! in.ok) return;
    auto f = in.f;
    f.cal.rangePaused = false;
    const auto fit = stage3d::fitHead (f, in.t, in.size, in.spots);
    const auto deg = juce::String::fromUTF8 ("\xc2\xb0");
    const int within = juce::jmax (1, (int) std::ceil (fit.worst));
    fitGood = false;
    using V = stage3d::HeadFit::Verdict;
    if (fit.verdict == V::tooFew)
    {
        fitNote = "It needs 3 or more spots whose places Hedron knows: Singer, Drummer, Guitar L and R (where the visualizer draws the band), "
                  "and Up for a head standing up. " + f.name + " is aimed at " + juce::String (fit.spots) + " of them. Aim it at more (the Spots step), "
                  "then try again. Nothing was changed.";
        return;
    }
    if (fit.verdict == V::unclear)
    {
        fitNote = "The spots are too close together (or in a line from the head) to tell how it turns: aim it at spots further apart, on "
                  "both sides, then try again. Nothing was changed.";
        return;
    }
    if (fit.verdict == V::poor)
    {
        fitNote = "The spots don't agree: up to " + juce::String (within) + deg + " off at " + fit.worstSpot + ". Check that the visualizer has "
                + f.name + " where it really is (Look section, Move), that the band really stands about where it draws them (Stage width "
                  "and the drum kit's Place, on the Look section), and that the beam was right on each spot. Nothing was changed.";
        return;
    }
    // good: put in, its aims kept where the real head lands (they were aimed by looking at it)
    fitUndoHead = fi;
    fitUndoCal = in.f.cal;
    fitUndoAims = in.f.aims;
    editHeadCal (fi, [k = fit.cal] (Calibration& c)
    {
        c.panRange = k.panRange; c.tiltRange = k.tiltRange;
        c.panInvert = k.panInvert; c.tiltInvert = k.tiltInvert;
        c.panOffset = k.panOffset; c.tiltOffset = k.tiltOffset;
        c.panCentre = c.tiltCentre = 128;
    });
    fitGood = true;
    const auto& was = in.f.cal;
    juce::StringArray changed;
    if (fit.panRangeFound && juce::roundToInt (fit.cal.panRange) != juce::roundToInt (was.panRange))
        changed.add ("pan range " + juce::String (juce::roundToInt (fit.cal.panRange)) + deg);
    if (fit.tiltRangeFound && juce::roundToInt (fit.cal.tiltRange) != juce::roundToInt (was.tiltRange))
        changed.add ("tilt range " + juce::String (juce::roundToInt (fit.cal.tiltRange)) + deg);
    if (fit.cal.panInvert != was.panInvert) changed.add ("pan turned the other way round");
    if (fit.cal.panOffset != was.panOffset || fit.cal.tiltOffset != was.tiltOffset || fit.cal.tiltInvert != was.tiltInvert)
        changed.add ("where pan and tilt start");
    fitNote = "Worked out from " + juce::String (fit.spots) + " spots: it fits within " + juce::String (within) + deg + ". "
            + (changed.isEmpty() ? juce::String ("It was right already.") : "Changed: " + changed.joinIntoString (", ") + ".")
            + (fit.panRangeFound && fit.tiltRangeFound ? juce::String() : juce::String (" (The spots couldn't tell the ranges: those stayed as they were.)"))
            + " Its spots stay where you aimed them.";
}

void CalibrateSection::endWizard()
{
    wizStep = stepNone;
    wizNote.clear();
    clearPauses();
    stopTesting();
}

void CalibrateSection::pauseRange (bool on)
{
    const int fi = wizHead;
    const bool is = processor.readShow ([fi] (const Show& sh) { return juce::isPositiveAndBelow (fi, (int) sh.fixtures.size()) && sh.fixtures[(size_t) fi].cal.rangePaused; });
    if (is == on) return;
    processor.editShow ([fi, on] (Show& sh) { if (juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) sh.fixtures[(size_t) fi].cal.rangePaused = on; }, true);
}

void CalibrateSection::clearPauses()
{
    const bool any = processor.readShow ([] (const Show& sh)
    {
        return std::any_of (sh.fixtures.begin(), sh.fixtures.end(), [] (const Fixture& f) { return f.cal.rangePaused; });
    });
    if (any) processor.editShow ([] (Show& sh) { for (auto& f : sh.fixtures) f.cal.rangePaused = false; }, true);
}

void CalibrateSection::editHeadCal (int fixture, std::function<void (Calibration&)> fn)
{
    processor.editShow ([&] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fixture, (int) sh.fixtures.size())) return;
        auto& cal = sh.fixtures[(size_t) fixture].cal;
        auto before = cal;
        fn (cal);
        // (aims are kept where the real head lands as the show plays it: with its range, not lifted)
        const bool paused = cal.rangePaused;
        before.rangePaused = cal.rangePaused = false;
        sh.keepAims (fixture, before);
        cal.rangePaused = paused;
    }, true);   // rebuilds the output corrections
    wizSend();
}

void CalibrateSection::setMount (bool hanging)
{
    processor.editShow ([fi = wizHead, hanging] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
        auto& f = sh.fixtures[(size_t) fi];
        // its base axis (down when hung, up when standing), and where the visualizer draws it, when that contradicts
        if (hanging != isHanging (f)) f.aim = hanging ? 0.0f : 180.0f;
        if (hanging && f.y > 0.6f) { f.y = 0.3f; f.onStand = false; }
        if (! hanging && f.y < 0.45f) f.y = 0.85f;
    });
}

std::pair<int, int> CalibrateSection::flipPoses (bool second) const
{
    // one spot two ways: (pan, tilt) and half a turn of pan further with the tilt mirrored, at about a quarter turn to
    // the side (as far as the head's limits and its alignment allow)
    const auto cal = processor.readShow ([fi = wizHead] (const Show& sh) { return juce::isPositiveAndBelow (fi, (int) sh.fixtures.size()) ? sh.fixtures[(size_t) fi].cal : Calibration {}; });
    const int h = flipSteps, d = degSteps (40.0f, cal.tiltRange);
    const std::pair<int, int> tries[] = { { h / 2, 1 }, { -h / 2, -1 }, { h / 4, 1 }, { -h / 4, -1 }, { 0, 1 }, { 0, -1 } };
    for (const auto& [q, sign] : tries)
    {
        const int ap = 128 + q, bp = 128 + q - sign * h;
        if (reaches (cal, ap, 128 + d) && reaches (cal, bp, 128 - d))
            return second ? std::make_pair (bp, 128 - d) : std::make_pair (ap, 128 + d);
    }
    return { 128, 128 + d };
}

std::pair<int, int> CalibrateSection::levelPose() const
{
    // level towards the audience: tilt forwards, or (no room that way) half a turn round and tilted back
    const auto cal = processor.readShow ([fi = wizHead] (const Show& sh) { return juce::isPositiveAndBelow (fi, (int) sh.fixtures.size()) ? sh.fixtures[(size_t) fi].cal : Calibration {}; });
    const int l = levelSteps, half = degSteps (180.0f, cal.panRange);
    if (reaches (cal, 128, 128 + l)) return { 128, 128 + l };
    if (reaches (cal, 128 + half, 128 - l)) return { 128 + half, 128 - l };
    if (reaches (cal, 128 - half, 128 - l)) return { 128 - half, 128 - l };
    return { 128, juce::jmin (255, 128 + l) };
}

void CalibrateSection::wizSend()
{
    if (wizStep == stepNone || wizHead < 0) return;
    const auto cal = processor.readShow ([fi = wizHead] (const Show& sh) { return juce::isPositiveAndBelow (fi, (int) sh.fixtures.size()) ? sh.fixtures[(size_t) fi].cal : Calibration {}; });
    const int lean = degSteps (45.0f, cal.tiltRange);
    int pan = 128, tilt = 128;
    switch (wizStep)
    {
        case stepFind:     tilt = 128 + juce::roundToInt (14.0 * std::sin (phase * juce::MathConstants<double>::twoPi * 0.7)); break;
        case stepAudience: tilt = 128 + lean; break;
        case stepSide:     pan = 128 + degSteps (60.0f, cal.panRange); tilt = 128 + lean; break;
        case stepFlip:     std::tie (pan, tilt) = flipPoses (std::fmod (phase, 6.0) >= 3.0); break;
        case stepLevel:    std::tie (pan, tilt) = levelPose(); break;
        case stepRange:
        {
            // through the range: the looks' span, as the looks would move it (the range spreads it)
            // one way at a time, so it's clear which is off: 5 seconds tilting (pan in the middle), 5 turning (tilt in
            // the middle); no range: through what the looks do with it, as they're written
            const auto span = cal.rangeOn ? std::array<int, 4> { cal.lookTiltLo, cal.lookTiltHi, cal.lookPanLo, cal.lookPanHi }
                                          : processor.readShow ([fi = wizHead] (const Show& sh) { return sh.lookSpanOf (fi); });
            const bool turning = std::fmod (phase, 10.0) >= 5.0;
            const double sweep = 0.5 - 0.5 * std::cos (std::fmod (phase, 5.0) / 5.0 * juce::MathConstants<double>::twoPi);   // there and back
            pan  = juce::roundToInt (turning ? span[2] + sweep * (span[3] - span[2]) : (span[2] + span[3]) * 0.5);
            tilt = juce::roundToInt (turning ? (span[0] + span[1]) * 0.5 : span[0] + sweep * (span[1] - span[0]));
            break;
        }
        case stepSpots:
        {
            const auto aim = processor.readShow ([this] (const Show& sh)
            {
                return juce::isPositiveAndBelow (spot, sh.headPositions.size()) ? sh.aimFor (wizHead, sh.headPositions[spot]) : Fixture::Aim {};
            });
            pan = aim.pan; tilt = aim.tilt;
            break;
        }
        case stepDone:     pan = 128 + juce::roundToInt (40.0 * std::sin (phase * 1.3)); tilt = 128 + lean; break;
        default: break;   // Mount, Up: straight up (down when hung)
    }
    testPan = pan; testTilt = tilt;
    processor.setTest ({ wizHead }, TestMode::White);   // lit white, and where it points
    processor.setTestAims ({ { wizHead, Fixture::Aim { juce::jlimit (0, 255, pan), juce::jlimit (0, 255, tilt) } } });
}

void CalibrateSection::wizardPane (Ui& u, const Box& p)
{
    const auto& c = u.c;
    const auto in = processor.readShow ([fi = wizHead] (const Show& sh)
    {
        HeadInfo h;
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return h;
        const auto& f = sh.fixtures[(size_t) fi];
        h.ok = true; h.name = f.name; h.cal = f.cal; h.hanging = isHanging (f); h.address = f.address; h.universe = f.universe;
        return h;
    });
    if (! in.ok) { endWizard(); return; }
    const auto deg = juce::String::fromUTF8 ("\xc2\xb0");
    const juce::String upWord = in.hanging ? "straight down" : "straight up";

    // the head, the step, Stop
    int y = p.y;
    {
        const int sw = Ui::btnW ("Stop");
        BtnOpts stop; stop.icon = "close"; stop.tip = "Stop the set-up here (what's done so far is kept): the head goes back to what plays";
        stop.act = [this] { endWizard(); };
        u.btn ("calwizstop", p.x + p.w - sw, y, "Stop", stop);
        u.tx (p.x, y + 3, Ui::fit (in.name, 16), c.hi);
        if (wizStep < stepDone) u.tx (p.x + 6 * juce::jmin (16, in.name.length()) + 12, y + 3, "step " + juce::String (wizStep) + " of 9", c.dim);
        y += 23;
    }
    wizPath (u, p, y, in.hanging);

    struct S { const char* title; juce::String text; };
    const juce::String nm = in.name;
    const S steps[] = {
        { "", {} },
        { "Find it", nm + " should now be lit white and nod up and down. Look at your lights: is it that one?" },
        { "How it hangs", "Does " + nm + " stand (on the floor or a stand) or hang (from a truss or a bar)?" },
        { "Straight up", "It should point " + upWord + ", like the picture on the left. Steer it until the real beam does." },
        { "Towards the audience", "Now it leans forward. Steer it sideways until the beam points straight out at the audience, parallel to "
                                  "the side walls, as in the picture. Not towards the middle of the room, even from the side: the head would "
                                  "point inwards in every look. Leaning backwards? Turn it round." },
        { "Left or right", "Now it turns to one side. Does the real beam lean to the same side as in the picture? Left and right as the "
                           "audience sees them." },
        { "Check the turn", "Every 3 seconds the head swaps between two ways of pointing the same way (turned round, its head flipped "
                            "over). The beam should land in the same place both times; the picture stays still. It stays put: Next. It "
                            "jumps sideways: drag left or right. Nearer or further: drag up or down." },
        { "Level", "It should point level now: straight out at the audience, parallel to the floor. Steer it up or down until it is." },
        { "Where it may move", "Either your looks move the head exactly as they're written, or you give it a range in degrees and the looks' "
                               "movement is spread over that (a range works the moment you pick it). The head now moves as it will in the show, "
                               "one way at a time, the real one and the one in the picture together. If they don't move alike, click the step "
                               "that's off in the path above and do it again." },
        { "Spots", "Aim it at each spot once: steer until the beam lands there, then That's it. Skip the spots you don't use." },
        { "Done", "The head sweeps from side to side: the real beam and the picture should move together now." },
    };
    const auto& stp = steps[wizStep];
    u.tx (p.x, y, wizStep == stepUp && in.hanging ? "Straight down" : stp.title, c.info);
    y += 15;
    y += u.wrap (p.x, y, p.w, stp.text, c.ink) + 6;

    const int padW = juce::jmin (150, p.w - 72 - 6), padH = juce::jlimit (44, 66, p.y + p.h - y - 6);   // (smaller when the step's text leaves less room)
    int padY = -1;   // where the step's aim pad is (-1: it has none)
    padFlipY = ! in.hanging;
    bool next = true;   // Next along the bottom (the steps that ask a question move on by its answer)
    switch (wizStep)
    {
        case stepFind:
        {
            next = false;
            const bool off = processor.readShow ([] (const Show& sh) { return sh.output.mode == OutputMode::Off; });
            if (off || ! processor.isOutputHealthy())
            {
                const juce::String why = off ? juce::String ("Hedron isn't sending to any lights: the lights output is off.")
                                             : "The lights output has a problem: " + processor.getOutputStatus();
                y += u.wrap (p.x, y, p.w, why, c.warn) + 3;
                BtnOpts o; o.icon = "warn"; o.tip = "Lights output, in Setup: the box or cable the lights get their signal from";
                o.act = [this] { openSetup (front, 3); };
                u.btn ("calwizoutput", p.x, y, "Lights output", o);
                y += 24;
            }
            BtnOpts yes; yes.icon = "check"; yes.tip = "Yes, that's the head: on to how it hangs"; yes.act = [this] { setWizStep (stepMount); };
            int bx = p.x;
            bx += u.btn ("calwizyes", bx, y, "Yes, that one", yes) + 3;
            BtnOpts other; other.icon = "close"; other.tip = "Another light moves instead";
            other.act = [this, in]
            {
                wizNote = "Then the addresses set on the lights don't match the patch. In the patch " + in.name + " starts at address "
                        + juce::String (in.address) + (in.universe > 1 ? " in universe " + juce::String (in.universe) : juce::String())
                        + ": set the head's own menu to that (often shown as A" + juce::String (in.address).paddedLeft ('0', 3)
                        + " or d" + juce::String (in.address).paddedLeft ('0', 3) + "), and the light that moved to its own address from the patch. Or change the patch to what the lights say. "
                          "Then look again.";
            };
            bx += u.btn ("calwizother", bx, y, "Another one", other) + 3;
            BtnOpts none; none.icon = "close"; none.tip = "Nothing moves at all";
            none.act = [this, in]
            {
                wizNote = "Check, in this order: the lights output (above, or Setup), the box or cable to the first light, the DMX cables between "
                          "the lights, and the head's own menu: DMX mode on (not sound or auto mode), address " + juce::String (in.address)
                        + ". A head that was just switched on first runs through its own start-up moves for a few seconds.";
            };
            next = false;
            if (bx + Ui::btnW ("Nothing moves") > p.x + p.w) { bx = p.x; y += 21; }
            u.btn ("calwiznone", bx, y, "Nothing moves", none);
            y += 24;
            break;
        }
        case stepMount:
        {
            next = false;
            BtnOpts stand; stand.on = ! in.hanging; stand.tip = "It stands on the floor or on a stand: its beam starts pointing up";
            stand.act = [this] { setMount (false); setWizStep (stepUp); };
            const int used = u.btn ("calwizstand", p.x, y, "Standing", stand);
            BtnOpts hang; hang.on = in.hanging; hang.tip = "It hangs from a truss or a bar: its beam starts pointing down";
            hang.act = [this] { setMount (true); setWizStep (stepUp); };
            u.btn ("calwizhang", p.x + used + 6, y, "Hanging", hang);
            y += 24;
            break;
        }
        case stepUp:
            padY = y;
            aimPad (u, "calwizpad", p.x, y, padW, padH, [this] (int, int dt)
            {
                if (dt != 0) editHeadCal (wizHead, [dt] (Calibration& k) { k.tiltOffset = juce::jlimit (-255, 255, k.tiltOffset + dt); });
            }, "the beam up and down");
            y += padH + 6;
            break;
        case stepAudience:
        {
            padY = y;
            aimPad (u, "calwizpad", p.x, y, padW, padH, [this] (int dp, int)
            {
                if (dp != 0) editHeadCal (wizHead, [dp] (Calibration& k) { k.panOffset = juce::jlimit (-255, 255, k.panOffset + dp); });
            }, "the beam sideways");
            y += padH + 6;
            BtnOpts t; t.icon = "redo"; t.tip = "The beam leans backwards, away from the audience: turn the head half way round";
            t.act = [this, range = in.cal.panRange]
            {
                const int half = degSteps (180.0f, range);
                editHeadCal (wizHead, [half] (Calibration& k)
                {
                    // half a turn whichever way has room (what's sent stays inside 0-255)
                    k.panOffset = k.panOffset + half + 128 <= 255 ? k.panOffset + half : k.panOffset - half;
                });
            };
            u.btn ("calwizturn", p.x, y, "Turn it round", t);
            y += 24;
            break;
        }
        case stepSide:
        {
            next = false;
            BtnOpts yes; yes.icon = "check"; yes.tip = "Yes, the same side as the picture"; yes.act = [this] { setWizStep (stepFlip); };
            const int used = u.btn ("calwizsame", p.x, y, "Same side", yes);
            BtnOpts no; no.icon = "close"; no.tip = "No, the other side: Hedron turns this head's pan the other way round (it's mirrored in its own menu, or hung the other way)";
            no.act = [this]
            {
                editHeadCal (wizHead, [] (Calibration& k)
                {
                    k.panInvert = ! k.panInvert;
                    k.panOffset += k.panInvert ? 1 : -1;     // keeps "towards the audience" where the step before put it
                });
                wizNote = "Turned the other way round. Look again: the same side now?";
            };
            u.btn ("calwizother", p.x + used + 6, y, "Other side", no);
            y += 24;
            break;
        }
        case stepFlip:
        {
            padY = y;
            aimPad (u, "calwizpad", p.x, y, padW, padH, [this] (int dp, int dt)
            {
                if (dp != 0)
                {
                    flipSteps = juce::jlimit (32, 250, flipSteps + dp);
                    editHeadCal (wizHead, [s = flipSteps] (Calibration& k) { k.panRange = panRangeFromHalfTurn (s); });
                }
                if (dt != 0) editHeadCal (wizHead, [dt] (Calibration& k) { k.tiltOffset = juce::jlimit (-255, 255, k.tiltOffset + dt); });
            }, "where the second way lands");
            y += padH + 6;
            const bool second = std::fmod (phase, 6.0) >= 3.0;
            u.tx (p.x, y, second ? juce::String ("Now: the second way (turned round, head flipped)") : juce::String ("Now: the first way"), second ? c.hi : c.ink);
            y += 15;
            u.tx (p.x, y, "Pan range: " + juce::String (juce::roundToInt (in.cal.panRange)) + deg, c.num);
            y += 15;
            break;
        }
        case stepLevel:
        {
            padY = y;
            aimPad (u, "calwizpad", p.x, y, padW, padH, [this] (int, int dt)
            {
                if (dt == 0) return;
                levelSteps = juce::jlimit (64, 127, levelSteps + dt);
                editHeadCal (wizHead, [s = levelSteps] (Calibration& k) { k.tiltRange = tiltRangeFromLevel (s); });
            }, "the beam up and down");
            y += padH + 6;
            u.tx (p.x, y, "Tilt range: " + juce::String (juce::roundToInt (in.cal.tiltRange)) + deg, c.num);
            y += 15;
            break;
        }
        case stepRange:
        {
            const bool turning = std::fmod (phase, 10.0) >= 5.0;
            u.tx (p.x, y, turning ? juce::String ("Now: turning to the sides") : juce::String ("Now: leaning forwards and back"), c.hi);
            y += 15;
            moveRange (u, p, y);
            break;
        }
        case stepSpots:
        {
            const auto names = processor.readShow ([] (const Show& sh) { return sh.headPositions; });
            if (names.isEmpty()) { y += u.wrap (p.x, y, p.w, "No spots yet: Stop, then add them under the heads (Add).", c.dim) + 6; break; }
            spot = juce::jlimit (0, names.size() - 1, spot);
            const auto name = names[spot];
            const bool aimed = processor.readShow ([this, name] (const Show& sh) { return sh.fixtures[(size_t) wizHead].aims.count (name) > 0; });
            u.tx (p.x, y, "Spot " + juce::String (spot + 1) + " of " + juce::String (names.size()) + ": ", c.dim);
            u.tx (p.x + 6 * 14, y, Ui::fit (name, (p.w - 84) / 6), c.hi);
            u.txr (p.x + p.w, y, aimed ? juce::String ("aimed") : juce::String ("a first guess"), aimed ? c.ink : c.dim);
            y += 15;
            // the hint, in room for the longest spot's: the pad and the buttons under it stay put from spot to spot
            int hintRoom = 0;
            for (const auto& n : names)
                if (const auto h = spotHint (n, in.hanging); h.isNotEmpty()) hintRoom = juce::jmax (hintRoom, u.wrap (p.x, y, p.w, h, c.dim, false) + 3);
            if (const auto hint = spotHint (name, in.hanging); hint.isNotEmpty()) u.wrap (p.x, y, p.w, hint, c.dim);
            y += hintRoom;
            padY = y;
            aimPad (u, "calwizpad", p.x, y, padW, padH, [this, name] (int dp, int dt) { nudgeAim (wizHead, name, dp, dt); }, "the beam onto " + name);
            y += padH + 6;
            next = false;
            const int count = names.size();
            auto advance = [this, count] { edgeNote.clear(); edgeWiden = nullptr; if (spot + 1 < count) { ++spot; wizSend(); } else setWizStep (stepDone); };
            BtnOpts ok; ok.icon = "check"; ok.tip = "The beam is on " + name + ": keep it, on to the next spot";
            ok.act = [this, name, advance]
            {
                const int fi = wizHead;
                processor.editShow ([fi, name] (Show& sh) { sh.setAim (fi, name, sh.aimFor (fi, name)); });
                advance();
            };
            const int used = u.btn ("calwizthat", p.x, y, "That's it", ok);
            BtnOpts skip; skip.icon = "right"; skip.tip = "Not used here: on to the next spot (this head keeps its first guess for it)";
            skip.act = [advance] { advance(); };
            u.btn ("calwizskip", p.x + used + 6, y, "Skip", skip);
            y += 24;
            // (under the buttons, so they don't move when it shows)
            if (edgeNote.isNotEmpty())
            {
                y += u.wrap (p.x, y, p.w, edgeNote, c.warn) + 3;
                if (edgeWiden) { BtnOpts wb; wb.icon = "plus"; wb.tip = "15 degrees more room that way (the looks spread over it too)"; wb.act = edgeWiden; u.btn ("calwizwiden", p.x, y, "Widen the range", wb); y += 24; }
            }
            break;
        }
        case stepDone:
        {
            next = false;
            const auto heads = movingHeads();
            int other = -1;
            for (int h : heads)
                if (h != wizHead && other < 0)
                    if (! processor.readShow ([h] (const Show& sh) { const auto& k = sh.fixtures[(size_t) h].cal; return k.aligned || k.panOffset != 0 || k.tiltOffset != 0 || k.panInvert; }))
                        other = h;
            BtnOpts fin; fin.icon = "check"; fin.tip = "Done with this head: it goes back to what plays"; fin.act = [this] { endWizard(); };
            const int used = u.btn ("calwizfinish", p.x, y, "Finish", fin);
            if (other >= 0)
            {
                const auto name = processor.readShow ([other] (const Show& sh) { return sh.fixtures[(size_t) other].name; });
                BtnOpts nx; nx.icon = "right"; nx.tip = "Set up " + name + " next"; nx.act = [this, other] { startWizard (other); };
                u.btn ("calwiznexthead", p.x + used + 6, y, "Next: " + Ui::fit (name, 12), nx);
            }
            y += 24;
            // the turn worked out from the spots it was aimed at, instead of judged by eye (with an Undo)
            BtnOpts fit; fit.icon = "sel";
            fit.tip = "Works out how this head turns from the spots it was aimed at (at least 3 of Singer, Drummer, Guitar L and R, "
                      "and Up for a standing head), instead of by eye. Only put in when it fits well";
            fit.act = [this] { fitFromSpots(); };
            int bx = p.x + u.btn ("calwizfit", p.x, y, "Work out the turn from the spots", fit) + 6;
            if (fitUndoHead == wizHead)
            {
                BtnOpts un; un.icon = "undo"; un.tip = "Puts the head back as it was before Work out the turn from the spots";
                un.act = [this]
                {
                    const int fi = fitUndoHead;
                    processor.editShow ([this, fi] (Show& sh)
                    {
                        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
                        auto& f = sh.fixtures[(size_t) fi];
                        const bool paused = f.cal.rangePaused;
                        f.cal = fitUndoCal;
                        f.cal.rangePaused = paused;
                        f.aims = fitUndoAims;
                    }, true);   // (the looks that aim at its spots, and the output's corrections, follow)
                    fitUndoHead = -1;
                    fitGood = false;
                    fitNote = "Put back as it was.";
                    wizSend();
                };
                bx += u.btn ("calwizfitundo", bx, y, "Undo", un) + 6;
            }
            y += 24;
            if (fitNote.isNotEmpty()) y += u.wrap (p.x, y, p.w, fitNote, fitGood ? c.ink : c.warn) + 6;
            break;
        }
        default: break;
    }

    // where the head is pointed, in numbers: beside the pad (the steps that have one), else under the step's buttons
    const int besideX = padW + 6 + 60 + 12;
    if (padY >= 0 && p.w - besideX >= 96) dmxReadout (u, "calwiz", p.x + besideX, padY + 2, p.w - besideX, wizHead, testPan, testTilt, true);
    else y += dmxReadout (u, "calwiz", p.x, y, p.w, wizHead, testPan, testTilt, false) + 6;

    if (wizNote.isNotEmpty()) y += u.wrap (p.x, y, p.w, wizNote, c.ink) + 6;

    // Back and Next along the bottom; when the step runs past the pane's bottom (a small window, a long note), up in the
    // head's row beside Stop instead, so they can always be reached
    const int stopW = Ui::btnW ("Stop");
    const bool up = y + 20 > p.y + p.h;
    const int by = up ? p.y : juce::jmax (y, p.y + p.h - 18);
    const int nextX = up ? p.x + p.w - stopW - 6 - Ui::btnW ("Next") : p.x + p.w - Ui::btnW ("Next");
    const int backX = ! up ? p.x : next ? nextX - 6 - Ui::btnW ("Back") : p.x + p.w - stopW - 6 - Ui::btnW ("Back");
    if (wizStep > stepFind)
    {
        BtnOpts b; b.icon = "left"; b.tip = "Back to the step before (on Spots: the spot before)";
        b.act = [this]
        {
            if (wizStep == stepSpots && spot > 0) { --spot; edgeNote.clear(); edgeWiden = nullptr; wizSend(); }
            else setWizStep (wizStep - 1);
        };
        u.btn ("calwizback", backX, by, "Back", b);
    }
    if (next)
    {
        BtnOpts n; n.icon = "right"; n.tip = "On to the next step"; n.act = [this] { setWizStep (wizStep + 1); };
        u.btn ("calwiznext", nextX, by, "Next", n);
    }
}

int CalibrateSection::dmxReadout (Ui& u, const std::string& sid, int x, int y, int w, int fixture, int pan, int tilt, bool beside)
{
    const auto& c = u.c;
    struct Out { bool ok = false, left = true, hanging = false; Calibration cal; int pan = -1, tilt = -1, panFine = -1, tiltFine = -1, panCh = 0, tiltCh = 0; };
    const auto o = processor.readShow ([&] (const Show& sh)
    {
        Out r;
        if (! juce::isPositiveAndBelow (fixture, (int) sh.fixtures.size())) return r;
        const auto& f = sh.fixtures[(size_t) fixture];
        const auto* t = sh.typeOf (f);
        if (t == nullptr) return r;
        r.ok = true;
        r.cal = f.cal;
        r.hanging = isHanging (f);
        r.left = std::cos (juce::degreesToRadians (f.aim)) < 0.0f;   // + pan is the audience's left (a head standing up)
        // what goes out: the look's values through the output's corrections, as the head gets them
        auto chOf = [&] (ChannelKind k) { const int i = t->indexOfKind (k), ch = i < 0 ? -1 : f.firstChannel() + i; return juce::isPositiveAndBelow (ch, kChannels) ? ch : -1; };
        const int pc = chOf (ChannelKind::Pan), tc = chOf (ChannelKind::Tilt), pf = chOf (ChannelKind::PanFine), tf = chOf (ChannelKind::TiltFine);
        DmxFrame frame {};
        if (pc >= 0) frame[(size_t) pc] = (uint8_t) juce::jlimit (0, 255, pan);
        if (tc >= 0) frame[(size_t) tc] = (uint8_t) juce::jlimit (0, 255, tilt);
        sh.buildCorrections().apply (frame);
        auto at = [&frame] (int ch) { return ch >= 0 ? (int) frame[(size_t) ch] : -1; };
        r.pan = at (pc); r.tilt = at (tc); r.panFine = at (pf); r.tiltFine = at (tf);
        r.panCh = pc >= 0 ? pc % kUniverse + 1 : 0;
        r.tiltCh = tc >= 0 ? tc % kUniverse + 1 : 0;
        return r;
    });
    if (! o.ok) return 0;
    const auto deg = juce::String::fromUTF8 ("\xc2\xb0");
    const auto a = headAngles (o.cal, pan, tilt);
    auto tiltWords = [&] (float d)
    {
        const int n = juce::roundToInt (std::abs (d));
        return n == 0 ? juce::String (o.hanging ? "straight down" : "straight up") : juce::String (n) + deg + (d > 0 ? " forwards" : " backwards");
    };
    auto panWords = [&] (float d)
    {
        const int n = juce::roundToInt (std::abs (d));
        return n == 0 ? juce::String ("at the audience") : juce::String (n) + deg + ((d > 0) == o.left ? " left" : " right");
    };
    const int lp = juce::jlimit (0, 255, pan), lt = juce::jlimit (0, 255, tilt);
    const auto look = "Look: pan " + juce::String (lp) + " (" + panWords (a.pan) + "), tilt " + juce::String (lt) + " (" + tiltWords (a.tilt) + ")";
    auto value = [] (int v, int fine) { return juce::String (v) + (fine >= 0 ? " (fine " + juce::String (fine) + ")" : juce::String()); };
    const auto sent = "Sent to the head: pan " + value (o.pan, o.panFine) + ", tilt " + value (o.tilt, o.tiltFine);
    const juce::String lookTip = look + ". As the looks are written: pan 128 faces the audience, tilt 128 points "
                               + (o.hanging ? "straight down" : "straight up") + "; the picture on the left shows it so";
    const juce::String sentTip = sent + ": what goes out after the set-up's corrections (turned round, shifted, the range), to compare "
                                 "with the head's own display. Pan on channel " + juce::String (o.panCh) + ", tilt on " + juce::String (o.tiltCh)
                               + " of its universe" + (o.panFine >= 0 ? juce::String (" (the fine ones right after them)") : juce::String());
    if (beside)
    {
        // beside the pad, in short lines (the words in the tips)
        u.tx (x, y, "As written:", c.dim);
        u.tx (x, y + 12, "pan " + juce::String (lp) + ", tilt " + juce::String (lt), c.ink);
        u.region (sid + "look", x, y, w, 24).tip = lookTip;
        int h = 24 + 4;
        u.tx (x, y + h, "Sent:", c.dim);
        u.tx (x, y + h + 12, "pan " + juce::String (o.pan) + ", tilt " + juce::String (o.tilt), c.num);
        int lines = 2;
        if (o.panFine >= 0 || o.tiltFine >= 0)
        {
            u.tx (x, y + h + 24, "fine " + juce::String (juce::jmax (0, o.panFine)) + ", " + juce::String (juce::jmax (0, o.tiltFine)), c.num);
            ++lines;
        }
        u.region (sid + "sent", x, y + h, w, lines * 12).tip = sentTip;
        return h + lines * 12;
    }
    u.tx (x, y, Ui::fit (look, w / 6), c.dim);
    u.region (sid + "look", x, y, w, 12).tip = lookTip;
    u.tx (x, y + 12, Ui::fit (sent, w / 6), c.num);
    u.region (sid + "sent", x, y + 12, w, 12).tip = sentTip;
    return 24;
}

//==============================================================================
// aiming every head at one spot (a new room, a spot added later)

void CalibrateSection::aimingPanel (Ui& u, const Box& p)
{
    const auto& c = u.c;
    int y = p.y;
    u.tx (p.x, y, "Aiming at ", c.info);
    u.tx (p.x + 60, y, Ui::fit (aimingAt, (p.w - 60) / 6), c.hi);
    y += 15;
    y += u.wrap (p.x, y, p.w, "Every head points at " + aimingAt + " (where it was aimed, or a first guess), lit white. Pick a head, then steer "
                              "it until its beam lands on the spot. Each move is kept.", c.dim) + 3;
    {
        // (in room for either way of hanging: picking another head doesn't move the pad and the buttons)
        const bool hanging = processor.readShow ([this] (const Show& sh) { return juce::isPositiveAndBelow (aimHead, (int) sh.fixtures.size()) && isHanging (sh.fixtures[(size_t) aimHead]); });
        int room = 0;
        for (bool h : { false, true })
            if (const auto hint = spotHint (aimingAt, h); hint.isNotEmpty()) room = juce::jmax (room, u.wrap (p.x, y, p.w, hint, c.ink, false) + 3);
        if (const auto hint = spotHint (aimingAt, hanging); hint.isNotEmpty()) u.wrap (p.x, y, p.w, hint, c.ink);
        y += room;
    }
    y += 3;
    // the heads: the one the pad moves
    const auto heads = movingHeads();
    if (std::find (heads.begin(), heads.end(), aimHead) == heads.end()) aimHead = heads.empty() ? -1 : heads.front();
    int bx = p.x;
    for (int fi : heads)
    {
        const auto name = processor.readShow ([fi] (const Show& sh) { return sh.fixtures[(size_t) fi].name; });
        BtnOpts o; o.on = fi == aimHead; o.tip = "The head the pad moves (or click it in the visualizer)";
        o.act = [this, fi] { pickAimHead (fi); };
        const int bw = Ui::btnW (name);
        if (bx + bw > p.x + p.w) { bx = p.x; y += 21; }
        bx += u.btn (id ("calaimhead", fi), bx, y, name, o) + 3;
    }
    y += 24;
    const int padW = juce::jmin (150, p.w - 72 - 6), padH = juce::jlimit (44, 66, p.y + p.h - y - 6);   // (smaller when the step's text leaves less room)
    padFlipY = ! processor.readShow ([this] (const Show& sh) { return juce::isPositiveAndBelow (aimHead, (int) sh.fixtures.size()) && isHanging (sh.fixtures[(size_t) aimHead]); });
    aimPad (u, "calaimpad", p.x, y, padW, padH, [this] (int dp, int dt) { if (aimHead >= 0) nudgeAim (aimHead, aimingAt, dp, dt); }, "the picked head");
    // where the picked head is pointed, in numbers, beside the pad
    if (const int besideX = padW + 6 + 60 + 12; aimHead >= 0 && p.w - besideX >= 96)
    {
        const auto aim = processor.readShow ([this] (const Show& sh) { return sh.aimFor (aimHead, aimingAt); });
        dmxReadout (u, "calaim", p.x + besideX, y + 2, p.w - besideX, aimHead, aim.pan, aim.tilt, true);
    }
    y += padH + 6;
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
    y += 24;
    // (under the buttons, so they don't move when it shows)
    if (edgeNote.isNotEmpty())
    {
        y += u.wrap (p.x, y, p.w, edgeNote, c.warn) + 3;
        if (edgeWiden) { BtnOpts wb; wb.icon = "plus"; wb.tip = "15 degrees more room that way (the looks spread over it too)"; wb.act = edgeWiden; u.btn ("calaimwiden", p.x, y, "Widen the range", wb); }
    }
}

void CalibrateSection::startAiming (const juce::String& position)
{
    if (position.isNotEmpty() && wizStep != stepNone) endWizard();
    aimingAt = position;
    posNote.clear();
    edgeNote.clear(); edgeWiden = nullptr;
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
    edgeNote.clear(); edgeWiden = nullptr;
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

void CalibrateSection::nudgeAim (int fixture, const juce::String& position, int pan, int tilt)
{
    if (position.isEmpty() || fixture < 0) return;
    Calibration cal;
    Fixture::Aim before, after;
    processor.editShow ([&] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fixture, (int) sh.fixtures.size())) return;
        cal = sh.fixtures[(size_t) fixture].cal;
        before = sh.aimFor (fixture, position);
        auto aim = before;
        aim.pan += pan;
        aim.tilt += tilt;
        sh.setAim (fixture, position, aim);   // kept at once; the looks that aim there follow
        after = sh.aimFor (fixture, position);
    });
    // as far as it goes that way: say why (the real head gets nothing new), and offer more room when it's the range
    edgeNote.clear();
    edgeWiden = nullptr;
    const auto deg = juce::String::fromUTF8 ("\xc2\xb0");
    auto stuck = [&] (bool isPan, int asked)
    {
        if (asked == 0) return false;
        const int was = isPan ? cal.sentPan ((float) before.pan) : cal.sentTilt ((float) before.tilt);
        const int now = isPan ? cal.sentPan ((float) after.pan) : cal.sentTilt ((float) after.tilt);
        if (was != now) return false;
        const int look = isPan ? after.pan : after.tilt;
        const int lo = isPan ? cal.lookPanLo : cal.lookTiltLo, hi = isPan ? cal.lookPanHi : cal.lookTiltHi;
        const juce::String what = isPan ? "turn" : "lean";
        if (cal.ranged() && (look <= lo || look >= hi))
        {
            const float edge = isPan ? (look >= hi ? cal.panTo : cal.panFrom) : (look >= hi ? cal.tiltTo : cal.tiltFrom);
            edgeNote = "That's the edge of where it may move (the range set in Where it may move: " + juce::String (juce::roundToInt (edge)) + deg
                     + "). Widen the range to " + what + " further:";
            edgeWiden = [this, fixture, isPan, high = look >= hi]
            {
                processor.editShow ([fixture, isPan, high] (Show& sh)
                {
                    if (! juce::isPositiveAndBelow (fixture, (int) sh.fixtures.size())) return;
                    auto& k = sh.fixtures[(size_t) fixture].cal;
                    auto keep = k; keep.rangePaused = false;
                    const float half = (isPan ? k.panRange : k.tiltRange) * 0.5f;
                    float& end = isPan ? (high ? k.panTo : k.panFrom) : (high ? k.tiltTo : k.tiltFrom);
                    end = juce::jlimit (-half, half, end + (high ? 15.0f : -15.0f));
                    sh.keepAims (fixture, keep);   // its other spots stay where they are
                });
                edgeNote.clear();
                edgeWiden = nullptr;
                if (wizStep != stepNone) wizSend(); else aimTest();
            };
        }
        else if (look <= 0 || look >= 255)
        {
            const float reach = (isPan ? cal.panRange : cal.tiltRange) * 0.5f;
            edgeNote = "That's as far as the head goes: it " + what + "s " + juce::String (juce::roundToInt (reach)) + deg + " each way from "
                     + (isPan ? "facing the audience" : "straight up (down when it hangs)") + " (its " + (isPan ? "pan" : "tilt") + " range is "
                     + juce::String (juce::roundToInt (isPan ? cal.panRange : cal.tiltRange)) + deg + (isPan ? ")." : "). Skip the spots it can't "
                       "reach: a standing head with a 180" + deg + " tilt can't point below level.");
        }
        else edgeNote = "The " + juce::String (isPan ? "pan" : "tilt") + " limit set in Fine-tune (the pencil on the head's row) stops it here.";
        return true;
    };
    if (! stuck (false, tilt)) stuck (true, pan);
    if (wizStep != stepNone) wizSend(); else aimTest();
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
    front.ask ("Remove the spot \"" + position + "\"?", "The heads' aims for it are forgotten. Looks and pads that use it fall back to a first guess.", { rm, keep });
}

}
