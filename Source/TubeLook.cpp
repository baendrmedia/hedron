#include "TubeLightsStage.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "FilePick.h"

namespace sl::tube
{

using namespace sl::app;
using lights::StagePick;

namespace
{
    PaneTab paneTab (const char* tid, const char* label, const char* icon, std::function<void()> act, const juce::String& tip, bool on = false)
    {
        PaneTab t; t.id = tid; t.label = label; t.icon = icon; t.act = std::move (act); t.tip = tip; t.on = on;
        return t;
    }

    juce::String hexOf (juce::Colour c) { return "#" + c.toDisplayString (false).toUpperCase(); }

    /** One of the stage view's own colors (the background, the floor, the truss): picked with hue, saturation and
        brightness, or typed as #RRGGBB. It goes into the show while it is dragged, as the old picker did. */
    struct ColourSheet final : Sheet
    {
        Frontend& front;
        juce::Colour VisualSettings::* member;
        float hue = 0.0f, sat = 0.0f, val = 0.0f;

        ColourSheet (Frontend& f, juce::Colour VisualSettings::* m, const juce::String& what) : front (f), member (m)
        {
            title = what + " color";
            width = 360; height = 132;
            const auto now = f.processor.readShow ([m] (const Show& s) { return s.visual.*m; });
            hue = now.getHue(); sat = now.getSaturation(); val = now.getBrightness();
        }
        juce::Colour now() const { return front.processor.readShow ([m = member] (const Show& s) { return s.visual.*m; }); }
        void set (juce::Colour col) { front.processor.editShow ([m = member, col] (Show& s) { s.visual.*m = col; }); }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            const auto col = now();
            int ry = y + 3;
            u.s.block (x + 6, ry, 42, 18, c.real (col), 1);
            u.s.frame (x + 6, ry, 42, 18, c.line, 1);
            FieldOpts f; f.hint = "#RRGGBB"; f.maxChars = 7; f.tip = "The color as #RRGGBB (Return keeps it)";
            f.commit = [this] (const juce::String& typed)
            {
                auto t = typed.trim().trimCharactersAtStart ("#");
                if (t.length() != 6 || ! t.containsOnly ("0123456789abcdefABCDEF")) return;
                const auto v = (juce::uint32) t.getHexValue32();
                const juce::Colour nc ((juce::uint8) ((v >> 16) & 0xff), (juce::uint8) ((v >> 8) & 0xff), (juce::uint8) (v & 0xff));
                set (nc);
                hue = nc.getHue(); sat = nc.getSaturation(); val = nc.getBrightness();
            };
            u.field ("vcolhex", x + 54, ry, 72, hexOf (col), f);
            ry += 27;
            auto slider = [&] (const char* sid, const char* label, float v, std::function<void (float)> put, const char* tip)
            {
                u.tx (x + 6, ry, label, c.dim);
                SliderOpts o; o.def = v; o.tip = tip;
                u.slider (sid, x + 84, ry, w - 84 - 12, v, [this, put] (float nv) { put (nv); set (juce::Colour::fromHSV (hue, sat, val, 1.0f)); }, o);
                ry += 18;
            };
            slider ("vcolhue", "Hue", hue, [this] (float v) { hue = v; }, "Which color: drag around the colors");
            slider ("vcolsat", "Saturation", sat, [this] (float v) { sat = v; }, "How deep the color is: left gray, right the pure color");
            slider ("vcolbright", "Brightness", val, [this] (float v) { val = v; }, "How bright the color is: left black");
            BtnOpts d; d.icon = "check"; d.tip = "Keep this color"; d.act = [this] { front.closeSheet(); };
            u.btn ("vcoldone", x + w - 6 - Ui::btnW ("Done"), y + 3, "Done", d);
        }
    };

    /** The banner with the logo on the 3D stage's back wall: on or off, where it hangs, how high, how big. */
    struct BannerSheet final : Sheet
    {
        Frontend& front;
        explicit BannerSheet (Frontend& f) : front (f) { title = "Banner on the back wall"; width = 360; height = 114; }
        void edit (std::function<void (VisualSettings&)> fn) { front.processor.editShow ([&] (Show& s) { fn (s.visual); }); }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            const auto vs = front.processor.readShow ([] (const Show& s) { return s.visual; });
            int ry = y + 3;
            BtnOpts on; on.on = vs.showBanner; on.tip = "The banner on the 3D stage's back wall, with the logo from the kick drum";
            on.act = [this, now = vs.showBanner] { edit ([now] (VisualSettings& v) { v.showBanner = ! now; }); };
            u.btn ("bannershow", x + 6, ry, "Banner", on);
            BtnOpts d; d.icon = "check"; d.tip = "Done"; d.act = [this] { front.closeSheet(); };
            u.btn ("bannerdone", x + w - 6 - Ui::btnW ("Done"), ry, "Done", d);
            ry += 27;
            auto row = [&] (const char* sid, const char* label, float lo, float hi, float now, float def, const juce::String& text,
                            std::function<void (VisualSettings&, float)> put, const char* tip)
            {
                const bool off = ! vs.showBanner;
                u.tx (x + 6, ry, label, off ? c.line : c.dim);
                SliderOpts o; o.def = (def - lo) / (hi - lo); o.snap = o.def; o.off = off;
                o.tip = juce::String (tip) + ": drag, Shift for fine, double-click for the usual";
                u.slider (sid, x + 60, ry, w - 60 - 60, (now - lo) / (hi - lo), [this, put, lo, hi] (float val) { edit ([&] (VisualSettings& v) { put (v, lo + val * (hi - lo)); }); }, o);
                if (! off) u.txr (x + w - 6, ry, text, c.num);
                ry += 18;
            };
            row ("lookbannerx", "Place", 0.0f, 1.0f, vs.bannerX, 0.5f, juce::String (vs.bannerX, 2),
                 [] (VisualSettings& v, float f) { v.bannerX = std::round (f * 100.0f) / 100.0f; }, "Where the banner hangs, left to right");
            row ("lookbannery", "Height", 0.0f, 5.0f, vs.bannerHeight, 1.95f, juce::String (vs.bannerHeight, 2) + " m",
                 [] (VisualSettings& v, float f) { v.bannerHeight = std::round (f * 20.0f) / 20.0f; }, "How high its lower edge is above the floor");
            row ("lookbannersize", "Size", 0.3f, 2.5f, vs.bannerSize, 1.0f, juce::String (vs.bannerSize, 2),
                 [] (VisualSettings& v, float f) { v.bannerSize = std::round (f * 100.0f) / 100.0f; }, "How big the banner is");
        }
    };
}

/** The Lights page's Look section: where each light is on the stage view and how it is drawn (the old Lights tab's
    Layout section, LookPage). The stage, with the lights to pick and drag (Move: the show's Edit layout) and Arrange in
    its frame; the picked lights' beam, size, turn and which way they face; how the stage view draws (its colors, glow,
    beams, haze, names); the drum kit and the band's logo on it. Every change goes through processor.editShow, as the
    old page's do. Not here: the old interface's own theme (Terminal or Plain) and its CRT effect: they are how that
    interface looks; the tube's own look is on the Settings page. */
class LookSection final : public Page
{
public:
    explicit LookSection (Frontend& f) : Page (f) {}

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        const auto v = processor.readShow ([] (const Show& s) { return View { s.fixtures, s.visual }; });
        st.prune ((int) v.fx.size());

        // the stage, and to its right as many columns as there is room for: the picked light, how the stage view
        // draws and the drum kit (each a column of its own, or faces of one pane when there's no room)
        const int colW = 222;
        const int cols = w >= 3 * colW + 18 + 300 ? 3 : w >= 2 * colW + 12 + 220 ? 2 : 1;
        const int sideW = cols * colW + (cols - 1) * 6;
        const int stageW = w - sideW - 6;
        stagePane (u, v, x, y, stageW, h);
        int cx = x + stageW + 6;
        if (cols == 3)
        {
            facePane (u, v, cx, y, colW, h, { faceLight });
            facePane (u, v, cx + colW + 6, y, colW, h, { faceView });
            facePane (u, v, cx + 2 * (colW + 6), y, colW, h, { faceDrums });
        }
        else if (cols == 2)
        {
            facePane (u, v, cx, y, colW, h, { faceLight });
            cx += colW + 6;
            const int viewH = faceHeight (faceView) + 18, drumsH = faceHeight (faceDrums) + 18;
            if (viewH + 18 + drumsH <= h)
            {
                facePane (u, v, cx, y, colW, viewH, { faceView });
                facePane (u, v, cx, y + viewH + 18, colW, h - viewH - 18, { faceDrums });
            }
            else facePane (u, v, cx, y, colW, h, { faceView, faceDrums });
        }
        else facePane (u, v, cx, y, colW, h, { faceLight, faceView, faceDrums });
    }

private:
    StagePick st;
    bool mirror = true;          // several lights picked: the ones right of the middle get the opposite angle
    int shown = 0;               // the face shown where faces share a pane
    std::unique_ptr<juce::FileChooser> logoChooser;

    struct View { std::vector<Fixture> fx; VisualSettings vs; };
    enum Face { faceLight, faceView, faceDrums };

    /** A change to every picked light (as the old Selected light panel's). */
    void editPicked (std::function<void (Fixture&)> fn, bool patchChanged = false)
    {
        const auto sel = st.sel;
        processor.editShow ([&] (Show& s) { for (int i : sel) if (juce::isPositiveAndBelow (i, (int) s.fixtures.size())) fn (s.fixtures[(size_t) i]); }, patchChanged);
    }
    void editVisual (std::function<void (VisualSettings&)> fn) { processor.editShow ([&] (Show& s) { fn (s.visual); }); }

    //==============================================================================
    // the stage
    void stagePane (Ui& u, const View& v, int x, int y, int w, int h)
    {
        const auto& c = u.c;
        std::vector<PaneTab> tabs;
        tabs.push_back (paneTab ("lookarrange", "Arrange", "grid", [this, &u, x, y, w] { arrangeMenu (u, x + w - 90, y + 6); },
                                 "Put the picked lights (none picked: all of them) in a line, an arc, two rows or on the floor"));
        PaneTab mv; mv.id = "lookmove"; mv.label = "Move"; mv.on = v.vs.editLayout;
        mv.act = [this, on = v.vs.editLayout] { editVisual ([on] (VisualSettings& vs) { vs.editLayout = ! on; }); };
        mv.tip = v.vs.editLayout ? "The lights can be dragged on the stage: click to lock them in place" : "Let the lights be dragged on the stage (Edit layout)";
        tabs.push_back (mv);
        const auto p = u.pane (x, y, w, h, w >= 250 ? "Visualizer" : "", {}, tabs);
        if (v.fx.empty())
        {
            u.wrap (p.x, p.y + 3, p.w, "No lights yet: add them in the Patch section, then place them here.", c.dim);
            return;
        }
        StagePick::Opts o;
        o.prefix = "look"; o.move = v.vs.editLayout;
        o.what = "how it is drawn is on the right";
        st.draw (u, front, p.x - 3, p.y - 3, p.w + 6, p.h + 6, o);
    }

    void arrangeMenu (Ui& u, int x, int y)
    {
        std::vector<MenuItem> m;
        auto add = [&] (const char* label, int how, const char* tip) { MenuItem it; it.label = label; it.act = [this, how] { arrange (how); }; it.tip = tip; m.push_back (it); };
        add ("Line up", 0, "Evenly across the stage, at the truss");
        add ("Arc", 1, "In an arc, the ones at the sides a little lower and turned in");
        add ("Two rows", 2, "Half at the truss, half in a row below it");
        add ("Put on the floor", 3, "Evenly across the front of the stage floor, pointing up");
        u.menu (std::move (m), x, y, 120);
    }

    /** As the old Arrange buttons: the picked lights, or all of them when none is picked. */
    void arrange (int how)
    {
        auto sel = st.sel;
        if (sel.empty())
            sel = processor.readShow ([] (const Show& s) { std::vector<int> all; for (int i = 0; i < (int) s.fixtures.size(); ++i) all.push_back (i); return all; });
        if (sel.empty()) return;
        processor.editShow ([&] (Show& s)
        {
            const int n = (int) sel.size();
            for (int k = 0; k < n; ++k)
            {
                if (! juce::isPositiveAndBelow (sel[(size_t) k], (int) s.fixtures.size())) continue;
                auto& f = s.fixtures[(size_t) sel[(size_t) k]];
                const float t = n > 1 ? (float) k / (float) (n - 1) : 0.5f;
                switch (how)
                {
                    case 0: f.x = 0.08f + 0.84f * t; f.y = 0.15f; break;
                    case 1:
                    {
                        const float a = juce::jmap (t, -1.0f, 1.0f);
                        f.x = 0.5f + 0.42f * a;
                        f.y = 0.12f + 0.12f * a * a;
                        f.aim = -a * 25.0f; f.aimedAt = false;
                        break;
                    }
                    case 2:
                    {
                        const int half = (n + 1) / 2;
                        const bool second = k >= half;
                        const int idx = second ? k - half : k;
                        const int cnt = second ? n - half : half;
                        f.x = 0.1f + 0.8f * (cnt > 1 ? (float) idx / (float) (cnt - 1) : 0.5f);
                        f.y = second ? 0.38f : 0.12f;
                        break;
                    }
                    case 3: f.x = 0.08f + 0.84f * t; f.y = 0.86f; f.aim = 180.0f; f.aimedAt = false; break;
                    default: break;
                }
            }
        }, true);   // lights moved: sides change, the factory looks follow
    }

    //==============================================================================
    // the panes on the right
    static int faceHeight (int face) { return face == faceLight ? 132 : face == faceView ? (stage3d::Renderer::available() ? 156 : 150) : 78; }
    static const char* faceName (int face) { return face == faceLight ? "Light" : face == faceView ? "Drawing" : "Drum kit"; }

    void facePane (Ui& u, const View& v, int x, int y, int w, int h, std::vector<int> faces)
    {
        int face = faces.front();
        Box p;
        if (faces.size() > 1)
        {
            // the faces share the pane: plain tabs choose
            if (std::find (faces.begin(), faces.end(), shown) == faces.end()) shown = faces.front();
            face = shown;
            std::vector<PaneTab> tabs;
            for (int f : faces)
            {
                PaneTab t; t.id = id ("lookface", f); t.label = faceName (f); t.on = f == face; t.act = [this, f] { shown = f; };
                t.tip = f == faceLight ? "The picked lights: their beam, size, turn and which way they face"
                      : f == faceView ? "How the visualizer draws: its colors, glow, beams, haze, names" : "The drum kit on the visualizer, your logo on it, and the banner with it on the 3D stage's back wall";
                tabs.push_back (t);
            }
            p = u.pane (x, y, w, h, {}, {}, {}, {}, tabs);
        }
        else
        {
            juce::String hi;
            if (face == faceLight && ! st.sel.empty())
                hi = " " + (st.sel.size() == 1 ? v.fx[(size_t) st.sel.front()].name : juce::String ((int) st.sel.size()) + " picked");
            p = u.pane (x, y, w, h, faceName (face), Ui::fit (hi, (w - 24) / 6 - juce::String (faceName (face)).length()));
        }
        if (face == faceLight) lightFace (u, v, p);
        else if (face == faceView) viewFace (u, v, p);
        else drumsFace (u, v, p);
    }

    /** A labelled slider with its value written at the right; a row of 15. */
    static void numRow (Ui& u, const std::string& sid, int x, int& y, int w, int lw, const juce::String& label, float lo, float hi, float now, float def,
                        const juce::String& text, std::function<void (float)> set, const juce::String& tip, bool off = false)
    {
        const auto& c = u.c;
        u.tx (x, y, label, off ? c.line : c.dim);
        const float range = hi - lo;
        SliderOpts o; o.def = (def - lo) / range; o.snap = o.def; o.off = off;
        o.tip = tip + ": drag, Shift for fine, double-click for the usual";
        u.slider (sid, x + lw, y, w - lw - 36, (now - lo) / range, [set, lo, range] (float val) { set (lo + val * range); }, o);
        if (! off) u.txr (x + w, y, text, c.num);
        y += 15;
    }

    void lightFace (Ui& u, const View& v, const Box& p)
    {
        const auto& c = u.c;
        const int n = (int) st.sel.size();
        if (n == 0)
        {
            u.wrap (p.x, p.y + 3, p.w, v.fx.empty() ? juce::String ("Add the lights in the Patch section first.")
                                                    : juce::String ("Pick a light on the stage (Shift-click for more, or draw a box around them): how it is drawn is here."), c.dim);
            return;
        }
        const auto& f = v.fx[(size_t) st.sel.front()];
        const int x = p.x, w = p.w, lw = 36;
        int y = p.y;
        const auto deg = juce::String::fromUTF8 ("\xc2\xb0"), times = juce::String::fromUTF8 ("\xc3\x97");

        // the beam's angle; with several picked, mirrored for the ones right of the middle (pairs point in together)
        const bool mir = mirror && n > 1 && f.x > 0.5f;
        auto setAim = [this] (float a)
        {
            const float to = std::round (a);
            const bool m = mirror && st.sel.size() > 1;
            editPicked ([to, m] (Fixture& q) { q.aim = (m && q.x > 0.5f) ? -to : to; q.aimedAt = false; });
        };
        const float aimNow = mir ? -f.aim : f.aim;
        numRow (u, "lookaim", x, y, w, lw, "Aim", -180.0f, 180.0f, aimNow, 0.0f, juce::String (juce::roundToInt (aimNow)) + deg, setAim,
                "Where the beam points: 0 straight down, positive to the right");
        {
            BtnOpts d; d.icon = "down"; d.act = [setAim] { setAim (0.0f); }; d.tip = "The beam straight down (0" + deg + ")";
            int bx = x + lw;
            bx += u.btn ("lookdown", bx, y, "Down", d) + 3;
            BtnOpts up; up.icon = "up"; up.act = [setAim] { setAim (180.0f); }; up.tip = "The beam straight up (180" + deg + "): a light on the floor";
            bx += u.btn ("lookup", bx, y, "Up", up) + 3;
            if (n > 1)
            {
                BtnOpts m; m.on = mirror; m.act = [this] { mirror = ! mirror; };
                m.tip = "With several lights picked, the ones right of the middle get the opposite angle, so pairs point in (or out) together";
                u.btn ("lookmirror", bx, y, "Mirror", m);
            }
            y += 24;
        }
        numRow (u, "lookbeam", x, y, w, lw, "Beam", 0.2f, 3.0f, f.beamWidth, 1.0f, juce::String (f.beamWidth, 2) + times,
                [this] (float val) { const float to = std::round (val / 0.05f) * 0.05f; editPicked ([to] (Fixture& q) { q.beamWidth = to; }); },
                "How wide its beam is, times the visualizer's beam width");
        numRow (u, "looksize", x, y, w, lw, "Size", 0.3f, 3.0f, f.size, 1.0f, juce::String (f.size, 2) + times,
                [this] (float val) { const float to = std::round (val / 0.05f) * 0.05f; editPicked ([to] (Fixture& q) { q.size = to; }); },
                "How big it is drawn on the stage, times its type's own size");
        numRow (u, "lookturn", x, y, w, lw, "Turn", -90.0f, 90.0f, f.rotation, 0.0f, juce::String (juce::roundToInt (f.rotation)) + deg,
                [this] (float val) { const float to = std::round (val); editPicked ([to] (Fixture& q) { q.rotation = to; }); },
                "Its body turned (90: a bar standing upright)");
        y += 6;

        u.tx (x, y + 3, "Faces", c.dim);
        BtnOpts a; a.on = f.faceAudience; a.tip = "It points at the audience (on stands behind the band): drawn as a glowing face, no beam";
        a.act = [this, on = f.faceAudience] { editPicked ([on] (Fixture& q) { q.faceAudience = ! on; q.aimedAt = false; if (! on) q.faceBand = false; }); };
        const int used = u.btn ("lookfaceaud", x + lw, y, "Audience", a);
        BtnOpts b; b.on = f.faceBand; b.tip = "In front of the stage, pointing back at the band (a front wash): drawn from behind, lighting the band. Aim turns it left or right";
        b.act = [this, on = f.faceBand] { editPicked ([on] (Fixture& q) { q.faceBand = ! on; q.aimedAt = false; if (! on) q.faceAudience = false; }); };
        u.btn ("lookfaceband", x + lw + used + 3, y, "Band", b);
        y += 21;
        BtnOpts sd; sd.on = f.onStand; sd.tip = "It stands on a stand: drawn with the stand down to the floor";
        sd.act = [this, on = f.onStand] { editPicked ([on] (Fixture& q) { q.onStand = ! on; }); };
        const int used2 = u.btn ("lookstand", x + lw, y, "On stand", sd);
        BtnOpts bd; bd.on = f.behindDrums; bd.tip = "Drawn behind the drum kit (drum backlights). An Auto light behind the kit is a back light: the factory looks follow";
        bd.act = [this, on = f.behindDrums] { editPicked ([on] (Fixture& q) { q.behindDrums = ! on; }, true); };
        u.btn ("lookbehind", x + lw + used2 + 3, y, "Behind kit", bd);
    }

    void viewFace (Ui& u, const View& v, const Box& p)
    {
        const auto& c = u.c;
        const int x = p.x, w = p.w;
        int y = p.y;
        // its own colors: a click picks one
        struct Col { const char* sid; const char* name; const char* what; juce::Colour VisualSettings::* m; };
        const Col cols[] = { { "lookbg", "Back", "Background", &VisualSettings::background }, { "lookfloor", "Floor", "Floor", &VisualSettings::floor },
                             { "looktruss", "Truss", "Truss", &VisualSettings::truss } };
        int cx = x;
        for (const auto& col : cols)
        {
            const juce::Colour now = v.vs.*(col.m);
            const bool over = u.hot (col.sid);
            u.s.block (cx, y, 18, 18, c.real (now), 1);
            u.s.frame (cx, y, 18, 18, over ? c.hi : c.line, 1);
            u.tx (cx + 21, y + 3, col.name, over ? c.hi : c.ink);
            auto& r = u.region (col.sid, cx, y, 21 + 30, 18);
            r.tip = juce::String ("The visualizer's ") + juce::String (col.what).toLowerCase() + " color (" + hexOf (now) + "): click to change it";
            r.click = [this, m = col.m, what = juce::String (col.what)] { front.open (std::make_unique<ColourSheet> (front, m, what)); };
            cx += 21 + 30 + 9;
        }
        y += 24;

        const int lw = 72;
        auto two = [] (float f) { return juce::String (f, 2); };
        numRow (u, "lookglow", x, y, w, lw, "Glow", 0.0f, 1.5f, v.vs.glow, 0.8f, two (v.vs.glow),
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.glow = std::round (val * 100.0f) / 100.0f; }); }, "How much the lights glow on the visualizer");
        numRow (u, "lookbeamlen", x, y, w, lw, "Beam length", 0.1f, 1.2f, v.vs.beamLength, 0.65f, two (v.vs.beamLength),
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.beamLength = std::round (val * 100.0f) / 100.0f; }); }, "How far the beams reach");
        numRow (u, "lookbeamw", x, y, w, lw, "Beam width", 0.05f, 1.2f, v.vs.beamWidth, 0.35f, two (v.vs.beamWidth),
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.beamWidth = std::round (val * 100.0f) / 100.0f; }); }, "How wide the beams are (each light's Beam times this)");
        numRow (u, "looklsize", x, y, w, lw, "Light size", 0.4f, 2.5f, v.vs.fixtureSize, 1.0f, two (v.vs.fixtureSize),
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.fixtureSize = std::round (val * 100.0f) / 100.0f; }); }, "How big all the lights are drawn");
        numRow (u, "lookhaze", x, y, w, lw, "Haze", 0.0f, 1.0f, v.vs.hazeBoost, 0.3f, two (v.vs.hazeBoost),
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.hazeBoost = std::round (val * 100.0f) / 100.0f; }); }, "How much the beams show in the air, on top of a hazer's own");
        y += 3;

        auto toggle = [&] (const std::string& sid, int bx, const char* label, bool VisualSettings::* m, const char* tip)
        {
            BtnOpts o; o.on = v.vs.*m; o.tip = tip;
            o.act = [this, m, on = v.vs.*m] { editVisual ([m, on] (VisualSettings& vs) { vs.*m = ! on; }); };
            return u.btn (sid, bx, y, label, o);
        };
        const int a = toggle ("looknames", x, "Names", &VisualSettings::showLabels, "Each light's name written under it");
        toggle ("lookaddr", x + a + 3, "Addresses", &VisualSettings::showAddress, "Each light's DMX address written under it");
        y += 21;
        const int b = toggle ("lookbeams", x, "Beams", &VisualSettings::showBeams, "The beams drawn (off: only the lights themselves)");
        const int b2 = toggle ("looktrussshow", x + b + 3, "Truss", &VisualSettings::showTruss, "The truss drawn over the stage");
        if (! stage3d::Renderer::available()) return;
        // the 3D view's stage: the band on it, how wide it is
        toggle ("lookband", x + b + 3 + b2 + 3, "Band", &VisualSettings::showBand, "3D: figures for the singer, two guitarists and the drummer, to see whom the lights hit");
        y += 21;
        // the old Look tab's three sizes, one click each, beside the slider
        const struct { const char* id; const char* label; float m; const char* tip; } sizes[] = {
            { "lookstagesmall", "Small", 5.0f, "A rehearsal room: the stage 5 m wide" },
            { "lookstageclub", "Club", 8.0f, "A club stage: 8 m wide" },
            { "lookstagebig", "Big", 12.0f, "A big stage: 12 m wide" } };
        int bw = 0;
        for (const auto& sz : sizes) bw += Ui::btnW (sz.label) + 3;
        const bool room = w - bw - 3 >= lw + 60;
        const int rowY = y;   // (numRow moves y on)
        numRow (u, "lookstagew", x, y, room ? w - bw - 3 : w, lw, "Stage width", 3.0f, 20.0f, v.vs.stageWidth, 8.0f, juce::String (v.vs.stageWidth, 1) + " m",
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.stageWidth = std::round (val * 2.0f) / 2.0f; }); }, "How wide the stage in the 3D view is (a rehearsal room about 5 m, a club 8, a big stage 12): the lights keep their places on it");
        // beside it in a wide pane; always on the slider's right-click
        if (auto* reg = u.lastRegion(); reg != nullptr && reg->id == "lookstagew")
            {
                reg->context = [this, &u]
                {
                    std::vector<MenuItem> m;
                    for (const auto& sz : { std::pair<const char*, float> ("Small: 5 m", 5.0f), std::pair<const char*, float> ("Club: 8 m", 8.0f), std::pair<const char*, float> ("Big: 12 m", 12.0f) })
                    {
                        MenuItem it; it.label = sz.first; it.act = [this, w = sz.second] { editVisual ([w] (VisualSettings& vs) { vs.stageWidth = w; }); };
                        m.push_back (it);
                    }
                    u.menu (std::move (m), u.mouse.x - 6, u.mouse.y + 6, 0, 12);
                };
                reg->tip += ". Right-click: Small, Club or Big";
            }
        if (! room) return;
        int bx = x + w - bw + 3;
        const int by = rowY;
        for (const auto& sz : sizes)
        {
            BtnOpts o; o.on = std::abs (v.vs.stageWidth - sz.m) < 0.01f; o.tip = sz.tip;
            o.act = [this, m = sz.m] { editVisual ([m] (VisualSettings& vs) { vs.stageWidth = m; }); };
            bx += u.btn (sz.id, bx, by, sz.label, o) + 3;
        }
    }

    void drumsFace (Ui& u, const View& v, const Box& p)
    {
        const auto& c = u.c;
        const int x = p.x, w = p.w;
        int y = p.y;
        BtnOpts d; d.on = v.vs.showDrums; d.tip = "The drum kit drawn on the stage";
        d.act = [this, on = v.vs.showDrums] { editVisual ([on] (VisualSettings& vs) { vs.showDrums = ! on; }); };
        const int used = u.btn ("lookdrums", x, y, "Drum kit", d);
        BtnOpts l; l.on = v.vs.drumLeftHanded; l.tip = "A right-handed drummer's hi-hat and snare are on the right as the audience sees them; this turns the kit round";
        l.act = [this, on = v.vs.drumLeftHanded] { editVisual ([on] (VisualSettings& vs) { vs.drumLeftHanded = ! on; }); };
        u.btn ("lookleft", x + used + 3, y, "Left-handed", l);
        y += 24;
        const bool off = ! v.vs.showDrums;
        const int lw = 36;
        numRow (u, "lookdrumx", x, y, w, lw, "Place", 0.0f, 1.0f, v.vs.drumX, 0.5f, juce::String (v.vs.drumX, 2),
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.drumX = std::round (val * 100.0f) / 100.0f; }); }, "Where the kit stands, left to right", off);
        numRow (u, "lookdrumsize", x, y, w, lw, "Size", 0.3f, 2.5f, v.vs.drumSize, 1.0f, juce::String (v.vs.drumSize, 2),
                [this] (float val) { editVisual ([val] (VisualSettings& vs) { vs.drumSize = std::round (val * 100.0f) / 100.0f; }); }, "How big the kit is drawn", off);
        y += 3;
        // the band's logo on the kick drum's front head
        const bool has = v.vs.kickLogo.isNotEmpty();
        u.tx (x, y + 3, "Logo", c.dim);
        int bx = x + lw;
        BtnOpts ch; ch.icon = has ? "open" : "plus"; ch.act = [this] { chooseLogo(); };
        ch.tip = "Your band's logo on the kick drum's front head (a PNG or JPG; a transparent PNG looks best). It's saved in the show";
        bx += u.btn ("looklogo", bx, y, has ? "Change" : "Add", ch) + 3;
        if (has)
        {
            BtnOpts rm; rm.icon = "trash"; rm.tip = "Remove: take the logo off the kick drum (and the banner)";
            rm.act = [this] { editVisual ([] (VisualSettings& vs) { vs.kickLogo = {}; }); };
            // (Remove as its sign only in 3D, to leave room for Banner)
            bx += u.btn ("looklogooff", bx, y, stage3d::Renderer::available() ? "" : "Remove", rm) + 3;
            // the banner on the 3D stage's back wall: the same logo; where it hangs and how big, in its sheet
            if (stage3d::Renderer::available())
            {
                BtnOpts bn; bn.on = v.vs.showBanner;
                bn.tip = "3D: a black banner with your logo on the back wall: on or off, where it hangs and how big it is";
                bn.act = [this] { front.open (std::make_unique<BannerSheet> (front)); };
                u.btn ("lookbanner", bx, y, "Banner", bn);
            }
        }
    }

    void chooseLogo()
    {
        pickFiles (logoChooser, "Your band's logo for the kick drum", juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif",
                   juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::Array<juce::File>& files)
        {
            if (files.isEmpty() || ! files.getFirst().existsAsFile()) return;
            auto image = juce::ImageFileFormat::loadFrom (files.getFirst());
            if (! image.isValid()) { front.say ("Couldn't read that image", "Try a PNG or JPG."); return; }
            // small enough for the show file: at most 400 pixels across
            const int longest = juce::jmax (image.getWidth(), image.getHeight());
            if (longest > 400)
                image = image.rescaled (juce::jmax (1, image.getWidth() * 400 / longest), juce::jmax (1, image.getHeight() * 400 / longest), juce::Graphics::highResamplingQuality);
            juce::MemoryOutputStream png;
            juce::PNGImageFormat().writeImageToStream (image, png);
            const auto encoded = juce::Base64::toBase64 (png.getData(), png.getDataSize());
            editVisual ([encoded] (VisualSettings& vs) { vs.kickLogo = encoded; });
        });
    }
};

std::unique_ptr<Page> makeLookSection (Frontend& f) { return std::make_unique<LookSection> (f); }

}
