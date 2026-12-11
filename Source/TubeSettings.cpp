#include "TubePages.h"
#include "AppSession.h"
#include "PluginProcessor.h"

namespace sl::tube
{

using namespace sl::app;

/** The Settings page: the monitor (its type, brightness, contrast, the tube simulation), the theme or phosphor, a preview. */
class SettingsPage final : public Page
{
public:
    explicit SettingsPage (Frontend& f) : Page (f) {}

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        auto& s = u.s; const auto& c = u.c;
        const bool color = look.colour, custom = look.phosphor == "custom";
        const int Lw = juce::jlimit (294, 420, juce::roundToInt ((float) w * 0.36f / 6.0f) * 6);
        auto saved = [this] { look.save(); };

        // the monitor, top to bottom: what kind it is, its two knobs, and the tube it can pretend to be
        PaneTab reset; reset.id = "defaults"; reset.icon = "undo"; reset.label = "Reset"; reset.tip = "Everything on this page back to how it came";
        reset.act = [this] { look = Look(); look.save(); };
        auto p = u.pane (x, y, Lw, h, "Monitor", {}, { reset });
        const int cx = p.x + 102, right = p.x + p.w;
        struct Kid { const char* key; const char* name; juce::String text; float* value; bool na; };
        const std::vector<Kid> kids {
            { "scan", "Scanlines", "The dark gaps between scan lines.", &look.scan, false },
            { "grille", "Grille", color ? "The upright color stripes." : "Color monitors only.", &look.grille, ! color },
            { "soft", "Softness", "How far pixels run into each other.", &look.soft, false },
            { "glow", "Glow", "Light spilling around bright things.", &look.glow, false },
            { "glowSize", "Glow size", "How far the light spills.", &look.glowSize, false },
            { "flicker", "Flicker", "A soft band drifting down the picture.", &look.flicker, false } };
        const juce::String tType = color ? "White text; color shows meaning." : "One phosphor, a few brightness levels.", tBright = "Dims the whole picture.", tContrast = "Lower lifts the dark screen.", tCrt = "Draws the screen the way a tube does.";
        // the explanations are written out where there is room for them; otherwise they are the tips in the bottom line
        auto cost = [&] (const juce::String& t) { return u.wrap (0, 0, right - cx, t, 0, false) + 3; };
        const int base = 3 + 21 + 15 + 15 + 6 + 21 + (int) kids.size() * 18, mainCost = cost (tType) + cost (tBright) + cost (tContrast) + cost (tCrt);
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
        u.tx (p.x, cy + 3, "Type", c.hi);
        {
            BtnOpts a; a.on = color; a.act = [this] { look.colour = true; look.save(); }; a.tip = "A color monitor: white text, color shows meaning";
            BtnOpts b; b.on = ! color; b.act = [this] { look.colour = false; look.save(); }; b.tip = "A monochrome monitor: one phosphor, a few brightness levels";
            const int used = u.btn ("typecolor", cx, cy, "Color", a);
            u.btn ("typemono", cx + used + 3, cy, "Monochrome", b);
        }
        cy += 21; cy += note (cy, tType, notes, c.dim);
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

        // the phosphor of the monochrome monitor, the theme of the color one
        const auto& list = phosphors();
        const int rx = x + Lw + 6, rw = w - Lw - 6, cols = juce::jmax (1, (rw - 12 + 6) / 156), cw = (rw - 12 - (cols - 1) * 6) / cols, n = (int) list.size() + 1, prow = (n + cols - 1) / cols, ph = 18 + prow * 21 - 3 + (custom ? 21 : 0);
        p = u.pane (rx, y, rw, ph, color ? "Theme" : "Phosphor", {}, {}, rw >= 300 ? (color ? "the accent color of the screen" : "the color of the tube") : "");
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
            SliderOpts a; a.def = 0.08f; a.colour = cc; a.tip = "The color of Custom";
            SliderOpts b; b.def = 0.8f; b.colour = cc; b.tip = "How strong the color of Custom is";
            u.tx (p.x, sy, "Hue", c.hi); u.slider ("hue", p.x + 30, sy, half - 30, look.hue, [this] (float v) { look.hue = v; look.save(); }, a);
            u.tx (p.x + half + 12, sy, "Strength", c.hi); u.slider ("sat", p.x + half + 12 + 54, sy, half - 54, look.sat, [this] (float v) { look.sat = v; look.save(); }, b);
        }

        // a sample of everything the settings change, in the room that is left
        const int py = y + ph + 12, qh = h - ph - 12;
        if (qh < 48) return;
        p = u.pane (rx, py, rw, qh, "Preview");
        const int end = p.y + p.h; int qy = p.y;
        s.clip (p.x, p.y, p.w, p.h);
        s.text (bigFont(), p.x, qy, clockText (session.position()), c.run);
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
        if (end - qy >= 36) front.stage (u, p.x - 3, qy, p.w + 6, end - qy + 3);
    }

private:
    float previewSlider = 0.5f;
};

std::unique_ptr<Page> makeSettingsPage (Frontend& f) { return std::make_unique<SettingsPage> (f); }

}
