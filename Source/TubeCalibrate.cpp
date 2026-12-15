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
    clearPauses();
}

bool CalibrateSection::keyPressed (const juce::KeyPress& k)
{
    // the arrow keys move the head the aim pad moves (Shift: ten steps at a time)
    if (! padKeys) return false;
    const int n = k.getModifiers().isShiftDown() ? 10 : 1;
    if (k.isKeyCode (juce::KeyPress::leftKey))  { padKeys (-n, 0); return true; }
    if (k.isKeyCode (juce::KeyPress::rightKey)) { padKeys (n, 0); return true; }
    if (k.isKeyCode (juce::KeyPress::upKey))    { padKeys (0, n); return true; }
    if (k.isKeyCode (juce::KeyPress::downKey))  { padKeys (0, -n); return true; }
    return false;
}

void CalibrateSection::draw (Ui& u, int x, int y, int w, int h)
{
    lastDrawn = nowSeconds();
    if (! isTimerRunning()) startTimerHz (30);
    st.prune (processor.readShow ([] (const Show& s) { return (int) s.fixtures.size(); }));

    padKeys = nullptr;   // (the aim pad drawn below sets it again)
    // back after the section was left while it tested: the set-up and the aiming go on where they were
    if (away)
    {
        away = false;
        if (wizStep != stepNone) { pauseRange (wizStep >= stepFind && wizStep <= stepLevel); wizSend(); }
        else if (aimingAt.isNotEmpty()) aimTest();
    }
    // a range lifted while no set-up aligns (an undo brought one back): back on
    if (wizStep < stepFind || wizStep > stepLevel) clearPauses();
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

    // the stage on the left, the faces on the right (Heads in a pane of its own when there's room)
    const int pw = 372;
    const bool two = w >= 2 * pw + 12 + 340;
    const int stageW = w - (two ? 2 * pw + 12 : pw + 6);
    if (stageW >= 150) stagePane (u, x, y, stageW, h);
    const int px = stageW >= 150 ? x + stageW + 6 : x, pwAll = stageW >= 150 ? pw : w;
    if (two)
    {
        facePane (u, px, y, pw, h, { faceHeads }, faceA);
        facePane (u, px + pw + 6, y, pw, h, { faceColor, faceBright, faceTiming }, faceB);
    }
    else facePane (u, px, y, pwAll, h, { faceHeads, faceColor, faceBright, faceTiming }, face);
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
            clearPauses();   // (the range works again for whatever plays meanwhile)
        }
        return;
    }
    phase += 1.0 / 30.0;
    // the steps where the head moves by itself: the nod, the flip, the sweeps
    if (wizStep == stepFind || wizStep == stepFlip || wizStep == stepRange || wizStep == stepDone) wizSend();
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
    // setting up a head: that head close up in 3D, moving as the real one should
    front.stageCloseUp = wizStep != stepNone;
    lights::StagePick::Opts o;
    o.prefix = "cal";
    o.move = false;
    o.what = "its calibration is on the right";
    st.draw (u, front, p.x - 3, p.y - 3, p.w + 6, p.h + 6, o);
}

void CalibrateSection::facePane (Ui& u, int x, int y, int w, int h, const std::vector<int>& faces, int current)
{
    static const char* const names[numFaces] = { "Color", "Heads", "Brightness", "Timing" };
    static const char* const tips[numFaces] = {
        "Test the picked lights in a color; each color's level out, and the most the dimmer gives",
        "Set up each moving head step by step, and aim it at the spots (Singer, Drummer ...) once per room",
        "Each kind of light brighter or darker than the looks make it, here (kept per place)",
        "The lights and the visualizer earlier or later than the sound" };
    if (std::find (faces.begin(), faces.end(), current) == faces.end()) current = faces.front();
    std::vector<PaneTab> tabs;
    for (int f : faces)
    {
        PaneTab t; t.id = id ("calface", f); t.label = names[f]; t.on = f == current; t.tip = tips[f];
        t.act = [this, f] { face = f; (f == faceHeads ? faceA : faceB) = f; };
        tabs.push_back (t);
    }
    if (current == faceHeads)
    {
        // the manual at this very thing (a sign only: the words before it are the faces)
        PaneTab t; t.id = "calhelp"; t.icon = "help";
        t.tip = "Open the manual at Setting up the moving heads";
        t.act = [this] { showHelp (front, "setting-up-the-moving-heads"); };
        tabs.push_back (t);
    }
    const auto p = u.pane (x, y, w, h, {}, {}, {}, {}, tabs);
    switch (current)
    {
        case faceColor:  colorFace (u, p); break;
        case faceHeads:  headsFace (u, p); break;
        case faceBright: brightFace (u, p); break;
        default:         timingFace (u, p); break;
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
    cp.tip = "This calibration (not where each head points) to every light of the type " + (shortType.isNotEmpty() ? "\"" + shortType + "\"" : juce::String ("of this light"));
    cp.act = [this]
    {
        const auto sel = st.sel;
        processor.editShow ([&] (Show& sh)
        {
            if (sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) sh.fixtures.size())) return;
            const auto src = sh.fixtures[(size_t) sel.front()];
            for (int i = 0; i < (int) sh.fixtures.size(); ++i)
            {
                auto& f = sh.fixtures[(size_t) i];
                if (f.typeIndex != src.typeIndex || i == sel.front()) continue;
                // each head keeps its own alignment (it hangs its own way) and its aims land where they did
                const auto before = f.cal;
                f.cal = src.cal;
                f.cal.panOffset = before.panOffset; f.cal.tiltOffset = before.tiltOffset;
                f.cal.panInvert = before.panInvert; f.cal.tiltInvert = before.tiltInvert;
                f.cal.aligned = before.aligned; f.cal.rangePaused = false;
                auto unpaused = before; unpaused.rangePaused = false;
                sh.keepAims (i, unpaused);
            }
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

void CalibrateSection::fineFace (Ui& u, const Box& p)
{
    // one head's own numbers, for those who know them: the set-up does all of this step by step
    const auto& c = u.c;
    if (st.sel != std::vector<int> { fineHead }) { st.sel = { fineHead }; lastSel = st.sel; }
    const auto in = readPicked (processor, st.sel);
    {
        BtnOpts b; b.icon = "left"; b.tip = "Back to the heads"; b.act = [this] { fineHead = -1; stopTesting(); };
        const int used = u.btn ("calfineback", p.x, p.y, "Back", b);
        u.tx (p.x + used + 6, p.y + 3, Ui::fit ("Fine-tune " + in.name, (p.w - used - 6) / 6), c.hi);
    }
    int y = p.y + 24;
    y += u.wrap (p.x, y, p.w, "The set-up finds all of these by itself; change them here only if you know the head's own numbers. "
                              "Invert and limits change what's sent to the head, the angles only the visualizer and the movement range. "
                              "Spots you aimed stay where they are.", c.dim) + 6;
    const bool mv = in.moving();
    testRow (u, p.x, y, mv);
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
            "How far it pans from one end to the other (the set-up's flip check finds it; for the visualizer and the movement range)", off);
    numRow (u, "caltiltrange", x, y, w, lw, "Tilt range", 90.0f, 360.0f, in.cal.tiltRange, 270.0f, juce::String (juce::roundToInt (in.cal.tiltRange)) + deg,
            [this] (float v) { const float to = std::round (v / 5.0f) * 5.0f; editCal ([to] (Calibration& cal) { cal.tiltRange = to; }); },
            "How far it tilts from one end to the other (the set-up's level step finds it; for the visualizer and the movement range)", off);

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
    bottomRow (u, p, in.typeName, -1);
}

//==============================================================================
// the test

void CalibrateSection::applyTest()
{
    if (aimingAt.isNotEmpty()) { aimTest(); return; }   // aiming: the heads stay at the position
    if (wizStep != stepNone) { wizSend(); return; }     // setting up: the head at the step's position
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
            {
                auto& cal = s.fixtures[(size_t) i].cal;
                auto before = cal;
                fn (cal);
                // (aims are kept where the real head lands as the show plays it: with its range, not lifted)
                const bool paused = cal.rangePaused;
                before.rangePaused = cal.rangePaused = false;
                s.keepAims (i, before);
                cal.rangePaused = paused;
            }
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
