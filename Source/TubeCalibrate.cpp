#include "TubeCalibrate.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    double nowSeconds() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

    struct ColourDef { const char* sid; const char* name; float Calibration::* member; ChannelKind kind; const char* tip; };
    const ColourDef colourDefs[] = {
        { "calred",    "Red",        &Calibration::gainR,     ChannelKind::Red,    "How much of its red goes out" },
        { "calgreen",  "Green",      &Calibration::gainG,     ChannelKind::Green,  "How much of its green goes out" },
        { "calblue",   "Blue",       &Calibration::gainB,     ChannelKind::Blue,   "How much of its blue goes out" },
        { "calwhite",  "White",      &Calibration::gainW,     ChannelKind::White,  "How much of its white goes out" },
        { "calamber",  "Amber",      &Calibration::gainA,     ChannelKind::Amber,  "How much of its amber goes out" },
        { "caluv",     "UV",         &Calibration::gainUV,    ChannelKind::UV,     "How much of its UV goes out" },
        { "caldimmer", "Max dimmer", &Calibration::dimmerMax, ChannelKind::Dimmer, "The most its dimmer gets: a light that is too bright for the others" },
    };

    /** What the section shows of the first picked light, read once a frame. */
    struct Picked
    {
        bool ok = false;
        juce::String name, typeName;
        Calibration cal;
        std::vector<ChannelKind> kinds;
        bool has (ChannelKind k) const { return std::find (kinds.begin(), kinds.end(), k) != kinds.end(); }
        bool moving() const { return ok && (has (ChannelKind::Pan) || has (ChannelKind::Tilt)); }
    };

    Picked readPicked (HedronProcessor& processor, const std::vector<int>& sel)
    {
        return processor.readShow ([&] (const Show& s)
        {
            Picked in;
            if (sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) s.fixtures.size())) return in;
            const auto& f = s.fixtures[(size_t) sel.front()];
            in.ok = true;
            in.name = sel.size() == 1 ? f.name : f.name + " + " + juce::String ((int) sel.size() - 1) + " more";
            in.cal = f.cal;
            if (auto* t = s.typeOf (f)) { in.typeName = t->name; in.kinds = t->channels; }
            return in;
        });
    }

    /** A labelled slider with its value written at the right; a row of 15. */
    void numRow (Ui& u, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, float lo, float hi, float now, float def,
                 const juce::String& text, std::function<void (float)> set, const juce::String& tip, bool off, bool snap = true)
    {
        const auto& c = u.c;
        u.tx (x, y, label, off ? c.line : c.dim);
        const float range = hi - lo;
        SliderOpts o; o.def = (def - lo) / range; o.snap = snap ? o.def : -1.0f; o.off = off;
        o.tip = tip + ": drag, Shift for fine, double-click for " + (snap ? "the usual" : "the middle");
        u.slider (sid, x + lw, y, w - lw - 42, (now - lo) / range, [set, lo, range] (float val) { set (lo + val * range); }, o);
        u.txr (x + w, y, text, off ? c.line : c.num);
        y += 15;
    }
}

juce::String msText (float ms)
{
    const int v = juce::roundToInt (ms);
    return (v > 0 ? "+" : "") + juce::String (v) + " ms";
}

CalibrateSection::CalibrateSection (Frontend& f) : Page (f) {}

CalibrateSection::~CalibrateSection()
{
    stopTimer();
    if (testing()) processor.stopTest();
}

void CalibrateSection::draw (Ui& u, int x, int y, int w, int h)
{
    lastDrawn = nowSeconds();
    if (! isTimerRunning()) startTimerHz (30);
    st.prune (processor.readShow ([] (const Show& s) { return (int) s.fixtures.size(); }));

    // back after the section was left while it tested: the alignment and the aiming go on where they were
    if (away)
    {
        away = false;
        if (alignStep > 0) sendAlignPosition();
        else if (aimingAt.isNotEmpty()) aimTest();
    }
    // the test follows the picked lights; aiming, a head picked on the stage is the one the buttons move
    if (st.sel != lastSel)
    {
        lastSel = st.sel;
        if (aimingAt.isNotEmpty() && st.sel.size() == 1)
        {
            const auto heads = movingHeads();
            if (std::find (heads.begin(), heads.end(), st.sel.front()) != heads.end() && st.sel.front() != aimHead) pickAimHead (st.sel.front());
        }
        applyTest();
    }

    // the stage on the left, the faces on the right (Color and Head in a pane of their own when there's room)
    const int pw = 372;
    const bool two = w >= 2 * pw + 12 + 340;
    const int stageW = w - (two ? 2 * pw + 12 : pw + 6);
    if (stageW >= 150) stagePane (u, x, y, stageW, h);
    const int px = stageW >= 150 ? x + stageW + 6 : x, pwAll = stageW >= 150 ? pw : w;
    if (two)
    {
        facePane (u, px, y, pw, h, { faceColor, faceHead }, faceA);
        facePane (u, px + pw + 6, y, pw, h, { faceBright, facePositions, faceAlign, faceTiming }, faceB);
    }
    else facePane (u, px, y, pwAll, h, { faceColor, faceHead, faceBright, facePositions, faceAlign, faceTiming }, face);
}

void CalibrateSection::timerCallback()
{
    // only while the section is on the screen (the old Calibrate tab's test stops when it is left, too)
    if (nowSeconds() - lastDrawn > 0.5)
    {
        stopTimer();
        if (testing() && ! away)
        {
            away = true;
            testOn = false;
            processor.stopTest();
        }
        return;
    }
    if (alignStep >= 4)   // the range shown, then the check: the stage view and the real head move together
    {
        sweepPhase += 1.0 / 30.0;
        sendAlignPosition();
    }
}

//==============================================================================
// the stage

void CalibrateSection::stagePane (Ui& u, int x, int y, int w, int h)
{
    const auto& c = u.c;
    const int n = (int) st.sel.size();
    juce::String hi;
    if (n == 1) hi = " " + processor.readShow ([i = st.sel.front()] (const Show& s) { return s.fixtures[(size_t) i].name; });
    else if (n > 1) hi = " " + juce::String (n) + " picked";
    const auto p = u.pane (x, y, w, h, "Visualizer  ", Ui::fit (hi, (w - 24) / 6 - 12));
    if (processor.readShow ([] (const Show& s) { return s.fixtures.empty(); }))
    {
        u.wrap (p.x, p.y + 3, p.w, "No lights yet: add them in the Patch section, then calibrate them here.", c.dim);
        return;
    }
    lights::StagePick::Opts o;
    o.prefix = "cal";
    o.move = false;
    o.what = "its calibration is on the right";
    st.draw (u, front, p.x - 3, p.y - 3, p.w + 6, p.h + 6, o);
}

void CalibrateSection::facePane (Ui& u, int x, int y, int w, int h, const std::vector<int>& faces, int current)
{
    static const char* const names[numFaces] = { "Color", "Head", "Brightness", "Positions", "Align", "Timing" };
    static const char* const tips[numFaces] = {
        "Test the picked lights in a color; each color's level out, and the most the dimmer gives",
        "A moving head: its range, which way is the middle, inverted, and how far it may go",
        "Each kind of light brighter or darker than the looks make it, here (kept per place)",
        "Where the moving heads point, by name: aim each head at each spot once per room",
        "Make each real moving head point where the visualizer shows it, step by step",
        "The lights and the visualizer earlier or later than the sound" };
    if (std::find (faces.begin(), faces.end(), current) == faces.end()) current = faces.front();
    std::vector<PaneTab> tabs;
    for (int f : faces)
    {
        PaneTab t; t.id = id ("calface", f); t.label = names[f]; t.on = f == current; t.tip = tips[f];
        t.act = [this, f] { face = f; (f <= faceHead ? faceA : faceB) = f; };
        tabs.push_back (t);
    }
    if (current == facePositions || current == faceAlign)
    {
        // the manual at this very thing (a sign only: the words before it are the faces)
        PaneTab t; t.id = "calhelp"; t.icon = "help";
        t.tip = current == faceAlign ? "Open the manual at Aligning the moving heads" : "Open the manual at Head positions";
        t.act = [this, current] { showHelp (front, current == faceAlign ? "aligning-the-moving-heads" : "head-positions"); };
        tabs.push_back (t);
    }
    const auto p = u.pane (x, y, w, h, {}, {}, {}, {}, tabs);
    switch (current)
    {
        case faceColor:     colorFace (u, p); break;
        case faceHead:      headFace (u, p); break;
        case faceBright:    brightFace (u, p); break;
        case facePositions: positionsFace (u, p); break;
        case faceAlign:     alignFace (u, p); break;
        default:            timingFace (u, p); break;
    }
}

//==============================================================================
// Color and Head: the picked lights' own calibration

void CalibrateSection::testRow (Ui& u, int x, int& y, bool moving)
{
    BtnOpts t; t.on = testOn;
    t.tip = testOn ? "Stop the test" : "The picked lights show the test color (or position) over whatever is playing: look at the real lights while you adjust";
    t.act = [this, moving]
    {
        testOn = ! testOn;
        if (! moving && mode == TestMode::Position) mode = TestMode::White;   // (no position to show on a light that doesn't move)
        applyTest();
    };
    const int used = u.btn ("caltest", x, y, "Test", t);
    juce::StringArray items { "White", "Red", "Green", "Blue" };
    if (moving) items.add ("Position");
    const int cur = mode == TestMode::Red ? 1 : mode == TestMode::Green ? 2 : mode == TestMode::Blue ? 3 : mode == TestMode::Position ? (moving ? 4 : -1) : 0;
    u.choice ("calmode", x + used + 3, y, 90, items, cur, [this] (int i)
    {
        static const TestMode modes[] = { TestMode::White, TestMode::Red, TestMode::Green, TestMode::Blue, TestMode::Position };
        mode = modes[juce::jlimit (0, 4, i)];
        testOn = true;
        applyTest();
    }, "What the test shows: white (lower the color that's too strong until it looks white), one color, or the test position");
    y += 24;
}

void CalibrateSection::bottomRow (Ui& u, const Box& p, const juce::String& typeName, int compactY)
{
    // along the bottom: Copy, what to, Reset; compact (a low pane): Copy and Reset at the right end of the Test row
    const auto& c = u.c;
    const bool compact = compactY >= 0;
    const int y = compact ? compactY : p.y + p.h - 18;
    const auto shortType = typeName.upToFirstOccurrenceOf (" (", false, false);
    BtnOpts cp; cp.icon = "copy";
    cp.tip = "This calibration to every light of the type " + (shortType.isNotEmpty() ? "\"" + shortType + "\"" : juce::String ("of this light"));
    cp.act = [this]
    {
        const auto sel = st.sel;
        processor.editShow ([&] (Show& sh)
        {
            if (sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) sh.fixtures.size())) return;
            const auto src = sh.fixtures[(size_t) sel.front()];
            for (auto& f : sh.fixtures)
                if (f.typeIndex == src.typeIndex) f.cal = src.cal;
        }, true);
    };
    const int rw = Ui::btnW ("Reset");
    const int used = u.btn ("calcopy", compact ? p.x + p.w - rw - 3 - Ui::btnW ("Copy") : p.x, y, "Copy", cp);
    if (! compact) u.tx (p.x + used + 6, y + 3, Ui::fit ("to all " + (shortType.isNotEmpty() ? shortType : juce::String ("of this type")), (p.w - used - 6 - rw - 6) / 6), c.dim);
    BtnOpts rs; rs.icon = "undo"; rs.tip = "The picked lights' calibration back to the usual: colors and dimmer at 100 %, the heads' range, centers, limits and alignment as they come";
    rs.act = [this] { editCal ([] (Calibration& cal) { cal = Calibration {}; }); };
    u.btn ("calreset", p.x + p.w - rw, y, "Reset", rs);
}

void CalibrateSection::colorFace (Ui& u, const Box& p)
{
    const auto& c = u.c;
    const auto in = readPicked (processor, st.sel);
    if (! in.ok)
    {
        u.wrap (p.x, p.y + 3, p.w, "Pick lights on the stage (Shift-click for more, or draw a box around them). Turn on Test and look at the real "
                                   "lights while you adjust: lower the color that's too strong until White looks white.", c.dim);
        return;
    }
    int y = p.y;
    const bool compact = p.h < 24 + 15 + 7 * 15 + 24;
    testRow (u, p.x, y, in.moving());
    if (! compact)
    {
        u.tx (p.x, y, "What goes out", c.info);
        u.txr (p.x + p.w, y, Ui::fit (in.name, (p.w - 90) / 6), c.hi);
        y += 15;
    }
    for (const auto& d : colourDefs)
    {
        const bool present = in.has (d.kind);
        const float now = in.cal.*(d.member);
        numRow (u, d.sid, p.x, y, p.w, 72, d.name, 0.0f, 1.0f, now, 1.0f, juce::String (juce::roundToInt (now * 100.0f)) + " %",
                [this, m = d.member] (float val) { const float to = std::round (val * 100.0f) / 100.0f; editCal ([m, to] (Calibration& cal) { cal.*m = to; }); },
                juce::String (d.tip) + (present ? juce::String() : juce::String (" (this light has none)")), ! present);
    }
    bottomRow (u, p, in.typeName, compact ? p.y : -1);
}

void CalibrateSection::rangeRow (Ui& u, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, int lo, int hi, bool off,
                                 std::function<void (int, int)> set, const juce::String& tip)
{
    auto& s = u.s; const auto& c = u.c;
    u.tx (x, y, label, off ? c.line : c.dim);
    const int sx = x + lw, sw = w - lw - 42;
    auto at = [sx, sw] (int v) { return sx + juce::roundToInt ((float) v / 255.0f * (float) (sw - 1)); };
    const int lx = at (lo), hx = at (hi);
    s.dots (sx, y + 5, sw, 2, off ? c.faint : c.line);
    u.txr (x + w, y, juce::String (lo) + "-" + juce::String (hi), off ? c.line : c.num);
    y += 15;
    if (off) return;
    const bool over = u.hot (sid);
    s.fill (lx, y - 15 + 5, hx - lx, 2, c.acc);
    for (int hxx : { lx, hx }) { s.fill (hxx - 2, y - 15, 6, 12, c.bg); s.fill (hxx - 1, y - 14, 4, 10, over ? c.white : c.hi); }
    auto& r = u.region (sid, sx - 3, y - 15, sw + 6, 12);
    r.cursor = Region::ew;
    r.tip = tip + ": drag either end (from 0 to 255)";
    auto valueAt = [sx, sw] (int px) { return juce::jlimit (0, 255, juce::roundToInt ((float) (px - sx) / (float) (sw - 1) * 255.0f)); };
    // the nearer end moves (both at one place: the side the pointer is on); -1 leaves an end as the show has it
    r.down = [this, lo, hi, valueAt, set] (const Pointer& m, const juce::ModifierKeys&)
    {
        const int v = valueAt (m.x), dl = std::abs (v - lo), dh = std::abs (v - hi);
        rangeHandle = dl < dh ? 0 : dl > dh ? 1 : (v < lo ? 0 : 1);
        set (rangeHandle == 0 ? v : -1, rangeHandle == 1 ? v : -1);
    };
    r.drag = [this, valueAt, set] (const Pointer& m, const juce::ModifierKeys&)
    {
        const int v = valueAt (m.x);
        set (rangeHandle == 0 ? v : -1, rangeHandle == 1 ? v : -1);
    };
    r.dbl = [set] { set (0, 255); };
}

void CalibrateSection::headFace (Ui& u, const Box& p)
{
    const auto& c = u.c;
    const auto in = readPicked (processor, st.sel);
    if (! in.ok)
    {
        u.wrap (p.x, p.y + 3, p.w, "Pick a moving head on the stage. Its range comes from its manual (only for the visualizer); limits keep it from "
                                   "pointing somewhere it shouldn't. Invert and limits change what's sent to the head; range and centers only "
                                   "the visualizer. Where it points: the Align steps.", c.dim);
        return;
    }
    int y = p.y;
    const bool mv = in.moving();
    const bool compact = p.h < 24 + 15 + 4 * 15 + 2 * 21 + 21 + 2 * 15 + 24;
    testRow (u, p.x, y, mv);
    if (! compact || ! mv)
    {
        u.tx (p.x, y, mv ? "Moving head" : "Not a moving head", mv ? c.info : c.dim);
        u.txr (p.x + p.w, y, Ui::fit (in.name, (p.w - 108) / 6), c.hi);
        y += 15;
    }
    const int lw = 72, x = p.x, w = p.w;
    const bool off = ! mv;
    const auto deg = juce::String::fromUTF8 ("\xc2\xb0");

    // the test position: moving it tests the picked lights there
    auto moveTest = [this] (int pan, int tilt)
    {
        if (pan >= 0) testPan = pan;
        if (tilt >= 0) testTilt = tilt;
        mode = TestMode::Position;
        testOn = true;
        applyTest();
    };
    numRow (u, "caltestpan", x, y, w, lw, "Test pan", 0.0f, 255.0f, (float) testPan, 128.0f, juce::String (testPan),
            [moveTest] (float v) { moveTest (juce::roundToInt (v), -1); }, "Moves the picked heads (the test, in Position)", off, false);
    numRow (u, "caltesttilt", x, y, w, lw, "Test tilt", 0.0f, 255.0f, (float) testTilt, 128.0f, juce::String (testTilt),
            [moveTest] (float v) { moveTest (-1, juce::roundToInt (v)); }, "Tilts the picked heads (the test, in Position)", off, false);
    numRow (u, "calpanrange", x, y, w, lw, "Pan range", 90.0f, 720.0f, in.cal.panRange, 540.0f, juce::String (juce::roundToInt (in.cal.panRange)) + deg,
            [this] (float v) { const float to = std::round (v / 5.0f) * 5.0f; editCal ([to] (Calibration& cal) { cal.panRange = to; }); },
            "How far it pans from one end to the other (its manual says; for the visualizer)", off);
    numRow (u, "caltiltrange", x, y, w, lw, "Tilt range", 90.0f, 360.0f, in.cal.tiltRange, 270.0f, juce::String (juce::roundToInt (in.cal.tiltRange)) + deg,
            [this] (float v) { const float to = std::round (v / 5.0f) * 5.0f; editCal ([to] (Calibration& cal) { cal.tiltRange = to; }); },
            "How far it tilts from one end to the other (its manual says; for the visualizer)", off);

    // the centers, each with Use: what the test is at now
    auto centerRow = [&] (const std::string& sid, const std::string& useId, const char* label, int now, bool pan, const char* tip, const char* useTip)
    {
        u.tx (x, y + 3, label, off ? c.line : c.dim);
        const int uw = Ui::btnW ("Use");
        SliderOpts o; o.def = 128.0f / 255.0f; o.snap = o.def; o.off = off; o.tip = juce::String (tip) + ": drag, Shift for fine, double-click for 128";
        u.slider (sid, x + lw, y + 3, w - lw - 42 - uw - 6, (float) now / 255.0f, [this, pan] (float v)
        {
            const int to = juce::roundToInt (v * 255.0f);
            editCal ([to, pan] (Calibration& cal) { (pan ? cal.panCentre : cal.tiltCentre) = to; });
        }, o);
        if (! off)
        {
            BtnOpts b; b.icon = "check"; b.tip = useTip;
            b.act = [this, pan] { const int to = pan ? testPan : testTilt; editCal ([to, pan] (Calibration& cal) { (pan ? cal.panCentre : cal.tiltCentre) = to; }); };
            u.btn (useId, x + w - 42 - uw, y, "Use", b);
        }
        u.txr (x + w, y + 3, juce::String (now), off ? c.line : c.num);
        y += 21;
    };
    centerRow ("calpancenter", "calusepan", "Pan center", in.cal.panCentre, true, "The pan value that faces the audience (for the visualizer)",
               "Move the real head with Test pan until it faces the audience, then this: that pan is the center");
    centerRow ("caltiltcenter", "calusetilt", "Tilt center", in.cal.tiltCentre, false, "The tilt value that points straight up (or down when hung; for the visualizer)",
               "Move the real head with Test tilt until it points straight up (or down when hung), then this: that tilt is the center");

    if (! off)
    {
        BtnOpts ip; ip.on = in.cal.panInvert; ip.tip = "Pan the other way round (what's sent to the head)";
        ip.act = [this, on = in.cal.panInvert] { editCal ([on] (Calibration& cal) { cal.panInvert = ! on; }); };
        const int used = u.btn ("calinvpan", x + lw, y, "Invert pan", ip);
        BtnOpts it; it.on = in.cal.tiltInvert; it.tip = "Tilt the other way round (what's sent to the head)";
        it.act = [this, on = in.cal.tiltInvert] { editCal ([on] (Calibration& cal) { cal.tiltInvert = ! on; }); };
        u.btn ("calinvtilt", x + lw + used + 3, y, "Invert tilt", it);
    }
    y += 21;
    auto limits = [this] (bool pan)
    {
        return [this, pan] (int lo, int hi)
        {
            editCal ([pan, lo, hi] (Calibration& cal)
            {
                auto& a = pan ? cal.panMin : cal.tiltMin;
                auto& b = pan ? cal.panMax : cal.tiltMax;
                if (lo >= 0) a = juce::jmin (lo, b);
                if (hi >= 0) b = juce::jmax (hi, a);
            });
        };
    };
    rangeRow (u, "calpanlimits", x, y, w, lw, "Pan limits", in.cal.panMin, in.cal.panMax, off, limits (true), "How far the head may pan: it never goes past these");
    rangeRow (u, "caltiltlimits", x, y, w, lw, "Tilt limits", in.cal.tiltMin, in.cal.tiltMax, off, limits (false), "How far the head may tilt: it never goes past these");
    bottomRow (u, p, in.typeName, compact ? p.y : -1);
}

//==============================================================================
// the test

void CalibrateSection::applyTest()
{
    if (aimingAt.isNotEmpty()) { aimTest(); return; }   // aiming: the heads stay at the position
    if (alignStep > 0) { sendAlignPosition(); return; } // aligning: the head at the step's position
    if (testOn && ! st.sel.empty())
    {
        processor.setTestPosition (testPan, testTilt);
        processor.setTest (st.sel, mode);
    }
    else
    {
        if (st.sel.empty()) testOn = false;
        processor.stopTest();
    }
}

void CalibrateSection::stopTesting()
{
    testOn = false;
    processor.stopTest();
}

void CalibrateSection::editCal (std::function<void (Calibration&)> fn)
{
    const auto sel = st.sel;
    processor.editShow ([&] (Show& s)
    {
        for (int i : sel)
            if (juce::isPositiveAndBelow (i, (int) s.fixtures.size()))
                fn (s.fixtures[(size_t) i].cal);
    }, true);   // rebuilds the output corrections
}

std::vector<int> CalibrateSection::movingHeads() const
{
    return processor.readShow ([] (const Show& s)
    {
        std::vector<int> out;
        for (int i = 0; i < (int) s.fixtures.size(); ++i)
            if (auto* t = s.typeOf (s.fixtures[(size_t) i]))
                if (t->indexOfKind (ChannelKind::Pan) >= 0)
                    out.push_back (i);
        return out;
    });
}

std::unique_ptr<Page> makeCalibrateSection (Frontend& f) { return std::make_unique<CalibrateSection> (f); }

}
