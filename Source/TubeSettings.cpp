#include "TubePages.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "TubeLighter.h"

namespace sl::tube
{

using namespace sl::app;

/** The Settings page: the theme (Terminal or Plain) and how big everything is; in Terminal the monitor (its type,
    brightness, contrast, the tube simulation); the accent color or phosphor, a preview. */
class SettingsPage final : public Page
{
public:
    explicit SettingsPage (Frontend& f) : Page (f) {}

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        auto& s = u.s; const auto& c = u.c;
        const bool plain = plainLook(), color = look.colour || plain, custom = look.phosphor == "custom";
        const int Lw = juce::jlimit (294, 420, juce::roundToInt ((float) w * 0.36f / 6.0f) * 6);
        auto saved = [this] { look.save(); };

        // the monitor, top to bottom: what kind it is, its two knobs, and the tube it can pretend to be
        PaneTab reset; reset.id = "defaults"; reset.icon = "undo"; reset.label = "Reset"; reset.tip = "Everything on this page back to how it came";
        reset.act = [this, plain] { look = Look(); look.plain = plain; look.save(); };
        auto p = u.pane (x, y, Lw, h, "Look", {}, { reset });
        const int cx = p.x + 102, right = p.x + p.w;
        struct Kid { const char* key; const char* name; juce::String text; float* value; bool na; };
        const std::vector<Kid> kids {
            { "scan", "Scanlines", "The dark gaps between scan lines.", &look.scan, false },
            { "grille", "Grille", color ? "The upright colour stripes." : "Colour monitors only.", &look.grille, ! color },
            { "soft", "Softness", "How far pixels run into each other.", &look.soft, false },
            { "glow", "Glow", "Light spilling around bright things.", &look.glow, false },
            { "glowSize", "Glow size", "How far the light spills.", &look.glowSize, false },
            { "flicker", "Flicker", "A soft band drifting down the picture.", &look.flicker, false } };
        const juce::String tType = color ? "White text; colour shows meaning." : "One phosphor, a few brightness levels.", tBright = "Dims the whole picture.", tContrast = "Lower lifts the dark screen.", tCrt = "Draws the screen the way a tube does.", tPixels = "How many of the screen's pixels make one of the tube's.",
                           tTheme = plain ? "Smooth letters and shapes, no effects: the easiest to read." : "An old computer's screen: every pixel is drawn.", tSize = "Everything bigger or smaller.",
                           tLighter = "For slow computers: fewer pictures a second, no glow or flicker. Auto turns it on when drawing is slow.";
        // the explanations are written out where there is room for them; otherwise they are the tips in the bottom line
        auto cost = [&] (const juce::String& t) { return u.wrap (0, 0, right - cx, t, 0, false) + 3; };
        const int base = 3 + 45 + 24 + (plain ? 0 : 21 + 21 + 15 + 15 + 6 + 21 + (int) kids.size() * 18), mainCost = cost (tTheme) + cost (tSize) + cost (tLighter) + (plain ? 0 : cost (tType) + cost (tPixels) + cost (tBright) + cost (tContrast) + cost (tCrt));
        int kidCost = 0; for (const auto& k : kids) kidCost += cost (k.text);
        const bool notes = base + mainCost <= p.h, kidNotes = notes && base + mainCost + kidCost <= p.h;
        auto note = [&] (int cy, const juce::String& t, bool show, Px col) { return show ? u.wrap (cx, cy, right - cx, t, col) + 3 : 0; };
        auto level = [&] (int cy, const char* key, float* value, float def, float snap, bool off, const juce::String& tipText, bool brightness)
        {
            SliderOpts o; o.def = def; o.snap = snap; o.off = off; o.tip = tipText;
            u.slider (std::string ("set") + key, cx, cy, right - cx - 36, *value, [value, saved] (float v) { *value = v; saved(); }, o);
            const float shown = brightness ? 0.3f + 0.7f * *value : *value;
            u.txr (right, cy, juce::String (juce::roundToInt (shown * 100.0f)) + "%", off ? c.line : c.num);
        };
        int cy = p.y + 3;
        u.tx (p.x, cy + 3, "Theme", c.hi);
        {
            BtnOpts a; a.on = ! plain; a.act = [this] { if (front.onLook) front.onLook (false); }; a.tip = "An old computer's screen: the pixels, the scan lines, the glow";
            BtnOpts b; b.on = plain; b.act = [this] { if (front.onLook) front.onLook (true); }; b.tip = "Smooth letters and shapes and no effects, for bright rooms and easy reading";
            const int used = u.btn ("themeterminal", cx, cy, "Terminal", a);
            u.btn ("themeplain", cx + used + 3, cy, "Plain", b);
        }
        cy += 21; cy += note (cy, tTheme, notes, c.dim); cy += 3;
        u.tx (p.x, cy + 3, "Size", c.hi);
        {
            const auto sizes = front.uiSizes ? front.uiSizes() : std::vector<int> { 100 };
            const int now = front.uiSize ? front.uiSize() : 100;
            juce::StringArray names; int at = 0;
            for (int i = 0; i < (int) sizes.size(); ++i) { names.add (juce::String (sizes[(size_t) i]) + "%"); if (sizes[(size_t) i] == now) at = i; }
            u.choice ("uisize", cx, cy, 78, names, at, [this, sizes] (int i) { if (front.setUiSize && juce::isPositiveAndBelow (i, (int) sizes.size())) front.setUiSize (sizes[(size_t) i]); },
                      "How big everything is (View > UI size)");
        }
        cy += 21; cy += note (cy, tSize, notes, c.dim);
        // Lighter drawing, for slow computers (TubeLighter.h): Auto, On, Off
        cy += 3;
        u.tx (p.x, cy + 3, "Lighter drawing", c.hi);
        {
            static const char* const names[] = { "Auto", "On", "Off" };
            static const char* const ids[] = { "lighterauto", "lighteron", "lighteroff" };
            static const char* const tips[] = { "Hedron draws lighter by itself when this computer is slow to draw it",
                                                "Always draw lighter: fewer pictures a second, no glow or flicker",
                                                "Always draw everything, as smoothly as the screen allows" };
            int bx = cx;
            for (int i = 0; i < 3; ++i)
            {
                BtnOpts o; o.on = look.lighter == i; o.tip = tips[i];
                if (i == (int) Lighter::autoChoice && o.on) o.tip << (autoFoundSlow() ? " (on now)" : " (off now)");
                o.act = [this, i] { look.lighter = i; look.save(); };
                bx += u.btn (ids[i], bx, cy, names[i], o) + 3;
            }
            if (look.lighter == (int) Lighter::autoChoice && right - bx - 6 >= 36)
                u.tx (bx + 6, cy + 3, Ui::fit (autoFoundSlow() ? "on now" : "off now", (right - bx - 6) / 6), c.dim);
        }
        cy += 21; cy += note (cy, tLighter, notes, c.dim);
        if (! plain)
        {
        cy += 6;
        u.tx (p.x, cy + 3, "Type", c.hi);
        {
            BtnOpts a; a.on = color; a.act = [this] { look.colour = true; look.save(); }; a.tip = "A colour monitor: white text, colour shows meaning";
            BtnOpts b; b.on = ! color; b.act = [this] { look.colour = false; look.save(); }; b.tip = "A monochrome monitor: one phosphor, a few brightness levels";
            const int used = u.btn ("typecolor", cx, cy, "Colour", a);
            u.btn ("typemono", cx + used + 3, cy, "Monochrome", b);
        }
        cy += 21; cy += note (cy, tType, notes, c.dim);
        u.tx (p.x, cy + 3, "Pixels", c.hi);
        {
            // Auto as this screen has it (2, or 3 on a Retina one), or a size of one's own
            const float ps = (float) juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->scale * juce::Desktop::getInstance().getGlobalScaleFactor();
            const int autoNow = juce::jmax (2, juce::roundToInt (1.5f * ps));
            juce::StringArray names { "Auto (" + juce::String (autoNow) + "x)", "2x", "3x", "4x", "5x", "6x" };
            u.choice ("tubepixels", cx, cy, 90, names, look.pixels >= 2 ? look.pixels - 1 : 0, [this] (int i) { look.pixels = i == 0 ? 0 : i + 1; look.save(); },
                      "How big the tube's pixels are: so many of the screen's across one. Auto: 2, or 3 on a Retina screen");
        }
        cy += 21; cy += note (cy, tPixels, notes, c.dim);
        u.tx (p.x, cy, "Brightness", c.hi); level (cy, "bright", &look.bright, 1.0f, -1.0f, false, "How bright the whole picture is", true); cy += 15;
        cy += note (cy, tBright, notes, c.dim);
        u.tx (p.x, cy, "Contrast", c.hi); level (cy, "contrast", &look.contrast, 1.0f, -1.0f, false, "How dark the screen is behind the text", false); cy += 15;
        cy += note (cy, tContrast, notes, c.dim);
        cy += 6;
        u.tx (p.x, cy + 3, "Tube simulation", c.hi);
        u.onoff ("crt", cx, cy, look.crt, [this] { look.crt = ! look.crt; look.save(); }, "Draw the screen the way a picture tube does");
        cy += 21; cy += note (cy, tCrt, notes, c.dim);
        int from = cy - 3;
        for (const auto& k : kids)
        {
            const bool off = ! look.crt || k.na;
            cy += 3; s.vline (p.x + 3, from, cy + 6 - from, c.line); s.hline (p.x + 3, cy + 6, 7, c.line); from = cy + 6;   // the branch from the switch above
            u.tx (p.x + 15, cy, k.name, off ? c.line : c.hi);
            level (cy, k.key, k.value, 0.5f, 0.5f, off, k.text, false);
            if (off && look.crt) u.region (std::string ("na") + k.key, p.x + 15, cy, right - p.x - 15, 12).tip = k.text;
            cy += 15; cy += note (cy, k.text, kidNotes, off ? c.line : c.dim);
        }
        }

        // the phosphor of the monochrome monitor, the theme of the color one
        const auto& list = phosphors();
        const int rx = x + Lw + 6, rw = w - Lw - 6, cols = juce::jmax (1, (rw - 12 + 6) / 156), cw = (rw - 12 - (cols - 1) * 6) / cols, n = (int) list.size() + 1, prow = (n + cols - 1) / cols, ph = 18 + prow * 21 - 3 + (custom ? 21 : 0);
        p = u.pane (rx, y, rw, ph, color ? "Colour" : "Phosphor", {}, {}, rw >= 300 ? (color ? "the accent colour of the screen" : "the colour of the tube") : "");
        for (int i = 0; i < n; ++i)
        {
            const bool isCustom = i >= (int) list.size();
            const juce::String pid = isCustom ? "custom" : list[(size_t) i].id, name = isCustom ? "Custom" : (color ? list[(size_t) i].theme : list[(size_t) i].name), code = isCustom || color ? "" : list[(size_t) i].code;
            const auto rid = "ph" + pid.toStdString();
            const bool on = look.phosphor == pid, over = u.hot (rid), down = u.held (rid);
            const int bx = p.x + (i % cols) * (cw + 6), by = p.y + (i / cols) * 21;
            if (down) s.block (bx, by, cw, 18, c.hi, 1); else if (on) s.block (bx, by, cw, 18, over ? c.selhi : c.sel, 1); else { if (over) s.block (bx, by, cw, 18, c.faint, 1); s.frame (bx, by, cw, 18, over ? c.ink : c.line, 1); }
            s.fill (bx + 6, by + 5, 18, 8, rgb (phosphorColour (look, pid))); if (on || down) s.frame (bx + 5, by + 4, 20, 10, down ? c.black : c.on);
            u.tx (bx + 30, by + 3, Ui::fit (name, (cw - 36) / 6 - (code.isNotEmpty() ? 5 : 0)), down ? c.black : on ? c.on : over ? c.hi : c.ink);
            u.txr (bx + cw - 6, by + 3, code, down ? c.black : on ? c.on : c.dim);
            auto& reg = u.region (rid, bx, by, cw, 18);
            reg.click = [this, pid] { look.phosphor = pid; look.save(); };
            reg.tip = "Use " + name + (code.isNotEmpty() ? ", phosphor " + code : juce::String());
        }
        if (custom)   // its own color: only while Custom is chosen
        {
            const int sy = p.y + prow * 21 + 3, half = (p.w - 12) / 2;
            const Px cc = rgb (phosphorColour (look, "custom"));
            SliderOpts a; a.def = 0.08f; a.colour = cc; a.tip = "The colour of Custom";
            SliderOpts b; b.def = 0.8f; b.colour = cc; b.tip = "How strong the colour of Custom is";
            u.tx (p.x, sy, "Hue", c.hi); u.slider ("hue", p.x + 30, sy, half - 30, look.hue, [this] (float v) { look.hue = v; look.save(); }, a);
            u.tx (p.x + half + 12, sy, "Strength", c.hi); u.slider ("sat", p.x + half + 12 + 54, sy, half - 54, look.sat, [this] (float v) { look.sat = v; look.save(); }, b);
        }

        // the app: Stage mode on this computer
        int py = y + ph + 12;
        if (app != nullptr && h - (py - y) >= 36 + 12 + 48)
        {
            auto q = u.pane (rx, py, rw, 36, "Stage mode");
            auto& file = app->settings.file();
            // (as the app decides it: a run that clicks through the app by itself leaves the window as it is unless
            // the choice was made in that run's own settings)
            bool scripted = false;
            for (const auto* name : { "HEDRON_APP_SCRIPT", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS" })
                scripted = scripted || juce::SystemStats::getEnvironmentVariable (name, {}).isNotEmpty();
            const bool full = file.containsKey ("stageFullScreen") ? app->settings.stageFullScreen() : ! scripted;
            u.tx (q.x, q.y + 3, "Takes the whole screen", c.hi);
            const int ox = q.x + 24 * 6;
            u.onoff ("stagefull", ox, q.y, full, [this, full] { app->settings.setStageFullScreen (! full); },
                     "Stage mode puts the window over the whole screen by itself (Set menu: Stage mode takes the whole screen)");
            if (q.x + q.w - ox - 48 >= 60) u.tx (ox + 48, q.y + 3, Ui::fit (full ? "the window goes full screen in Stage mode" : "the window stays as it is", (q.x + q.w - ox - 48) / 6), c.dim);
            py += 36 + 12;
        }

        // a sample of everything the settings change, in the room that is left
        const int qh = h - (py - y);
        if (qh < 48) return;
        p = u.pane (rx, py, rw, qh, "Preview");
        const int end = p.y + p.h; int qy = p.y;
        s.clip (p.x, p.y, p.w, p.h);
        s.text (bigFont(), p.x, qy, clockText (host.position()), c.run);
        u.tx (p.x + 96, qy, "Whispers in the Void", c.hi);
        { int tx = p.x + 96; tx += u.tx (tx, qy + 12, "now ", c.dim); tx += u.tx (tx, qy + 12, "Chorus  ", c.hot); tx += u.tx (tx, qy + 12, "then ", c.dim); u.tx (tx, qy + 12, "Verse 2", c.ink); }
        qy += 30;
        if (qy + 12 <= end)
        {
            int tx = p.x;
            const std::pair<const char*, Px> roles[] = { { "Brightest  ", c.hi }, { "Text  ", c.ink }, { "Labels  ", c.dim }, { "-12.5 dB  ", c.num }, { "Titles  ", c.info }, { "Playing  ", c.run }, { "Next  ", c.hot }, { "Muted", c.bad } };
            for (const auto& r : roles) tx += u.tx (tx, qy, r.first, r.second);
            qy += 18;
        }
        if (qy + 18 <= end)
        {
            int bx = p.x;
            BtnOpts e; e.icon = "pencil"; bx += u.btn ("pv1", bx, qy, "Edit", e) + 6;
            BtnOpts ch; ch.on = true; bx += u.btn ("pv2", bx, qy, "Chosen", ch) + 6;
            BtnOpts pl; pl.icon = "play"; pl.on = true; pl.fill = c.go; pl.fillHi = c.gohi; pl.onText = c.white; bx += u.btn ("pv3", bx, qy, "Play", pl) + 6;
            BtnOpts mu; mu.icon = "mute"; mu.on = true; mu.fill = c.badsel; mu.fillHi = c.badhi; mu.onText = c.white; u.btn ("pv4", bx, qy, "Mute", mu);
            qy += 24;
        }
        if (qy + 12 <= end)
        {
            const int sw = juce::jmin (150, (p.w - 12) / 2);
            SliderOpts o; o.def = 0.5f; o.snap = 0.5f;
            u.slider ("pv5", p.x, qy, sw, previewSlider, [this] (float v) { previewSlider = v; }, o);
            u.meter (p.x + sw + 12, qy + 3, juce::jmin (150, p.w - sw - 12), 6, 0.8f);
            qy += 18;
        }
        s.unclip();
        if (end - qy >= 72) front.stage (u, p.x - 3, qy, p.w + 6, end - qy + 3);
    }

private:
    float previewSlider = 0.5f;
};

namespace
{
    /** The very first start: which theme? A click puts the whole window in it straight away; Start keeps it. */
    struct ThemeQuestion final : Sheet
    {
        Frontend& front;
        std::function<void()> then;
        ThemeQuestion (Frontend& f, std::function<void()> t) : front (f), then (std::move (t)) { title = "How should Hedron look?"; width = 420; height = 174; closable = false; }
        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            const bool plain = plainLook();
            u.tx (x + 6, y + 3, "Click one to try it. Both work the same.", c.ink);
            const int cw = (w - 18) / 2, ch = h - 21 - 6 - 24;
            for (int k = 0; k < 2; ++k)
            {
                const bool on = (k == 1) == plain;
                const std::string rid = k == 0 ? "pickterminal" : "pickplain";
                const int bx = x + 6 + k * (cw + 6), by = y + 21;
                const bool over = u.hot (rid);
                if (on) s.block (bx, by, cw, ch, over ? c.selhi : c.sel, 4); else { if (over) s.block (bx, by, cw, ch, c.faint, 4); s.frame (bx, by, cw, ch, over ? c.ink : c.line, 4); }
                u.icon (on ? "lampon" : "lamp", bx + 9, by + 9, on ? c.on : c.ink);
                u.tx (bx + 24, by + 8, k == 0 ? "Terminal" : "Plain", on ? c.on : c.hi);
                u.wrap (bx + 9, by + 27, cw - 18, k == 0 ? "An old computer's screen: pixels, scan lines and a glow." : "Smooth letters and shapes, no effects. The easiest to read.", on ? c.on : c.dim);
                auto& r = u.region (rid, bx, by, cw, ch);
                r.on = on; r.click = [this, k] { if (front.onLook) front.onLook (k == 1); };
                r.tip = k == 0 ? "Hedron as an old computer's screen" : "Hedron plain and smooth";
            }
            BtnOpts ok; ok.icon = "check"; ok.tip = "Keep this one"; ok.act = [this] { done(); };
            u.btn ("themestart", x + 6, y + h - 18, "Start", ok);
            u.tx (x + 6 + Ui::btnW ("Start") + 9, y + h - 15, Ui::fit ("The Settings page (F7) changes it any time.", (w - 24 - Ui::btnW ("Start")) / 6), c.dim);
        }
        void done()
        {
            sl::ui::saveTheme (sl::ui::themeRef());   // picked: not asked again
            auto f = then;
            front.closeSheet();
            if (f) f();
        }
        bool keyPressed (const juce::KeyPress& k) override { if (k.getKeyCode() == juce::KeyPress::returnKey) done(); return true; }
    };
}

void openThemeQuestion (Frontend& f, std::function<void()> then) { f.open (std::make_unique<ThemeQuestion> (f, std::move (then))); }

std::unique_ptr<Page> makeSettingsPage (Frontend& f) { return std::make_unique<SettingsPage> (f); }

}
