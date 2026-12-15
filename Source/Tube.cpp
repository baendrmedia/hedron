#include "Tube.h"
#include "TubeFont.h"
#include "UiCommon.h"

#include <cmath>
#include <map>

namespace sl::tube
{

//==============================================================================
// type

const juce::uint16* Font::glyph (juce::juce_wchar code) const
{
    int lo = 0, hi = count - 1;
    while (lo <= hi)
    {
        const int mid = (lo + hi) / 2;
        if (codes[mid] == (juce::uint32) code) return rows + (size_t) mid * (size_t) h;
        if (codes[mid] < (juce::uint32) code) lo = mid + 1; else hi = mid - 1;
    }
    return code == '?' ? nullptr : glyph ('?');
}

const Font& smallFont()
{
    static const Font f { fontdata::smallW, fontdata::smallH, fontdata::smallCount, fontdata::smallCodes, &fontdata::smallRows[0][0] };
    return f;
}

const Font& bigFont()
{
    static const Font f { fontdata::bigW, fontdata::bigH, fontdata::bigCount, fontdata::bigCodes, &fontdata::bigRows[0][0] };
    return f;
}

//==============================================================================
// the framebuffer

void Screen::size (int w, int h)
{
    W = juce::jmax (1, w); H = juce::jmax (1, h);
    buf.assign ((size_t) (W * H), 0xff000000u);
    cx0 = cy0 = 0; cx1 = W; cy1 = H;
    clips.clear();
}

void Screen::clear (Px c) { std::fill (buf.begin(), buf.end(), c); cx0 = cy0 = 0; cx1 = W; cy1 = H; clips.clear(); runs.clear(); cmds.clear(); }

void Screen::clip (int x, int y, int w, int h)
{
    clips.push_back ({ cx0, cy0, cx1, cy1 });
    cx0 = juce::jmax (cx0, x); cy0 = juce::jmax (cy0, y); cx1 = juce::jmin (cx1, x + w); cy1 = juce::jmin (cy1, y + h);
}

void Screen::unclip()
{
    if (clips.empty()) return;
    const auto c = clips.back(); clips.pop_back();
    cx0 = c.x0; cy0 = c.y0; cx1 = c.x1; cy1 = c.y1;
}

Screen::Cmd* Screen::rec (Cmd::Type type, int x, int y, int w, int h, Px c)
{
    // (nothing of it in the clip: nothing to paint)
    if (cx1 <= cx0 || cy1 <= cy0) return nullptr;
    const int k = type == Cmd::Disc || type == Cmd::Ring ? 16 : 1;   // (their place in sixteenths of a pixel)
    if (type != Cmd::Line && (x >= cx1 * k || y >= cy1 * k || x + w <= cx0 * k || y + h <= cy0 * k)) return nullptr;
    cmds.emplace_back();
    auto& m = cmds.back();
    m.type = type; m.x = x; m.y = y; m.w = w; m.h = h; m.c = c;
    m.clip = { cx0, cy0, cx1 - cx0, cy1 - cy0 };
    return &m;
}

void Screen::fill (int x, int y, int w, int h, Px c)
{
    if (w <= 0 || h <= 0) return;
    if (plainLook()) { rec (Cmd::Fill, x, y, w, h, c); return; }
    const int x0 = juce::jmax (x, cx0), x1 = juce::jmin (x + w, cx1), y0 = juce::jmax (y, cy0), y1 = juce::jmin (y + h, cy1);
    if (x1 <= x0) return;
    for (int r = y0; r < y1; ++r) std::fill_n (buf.begin() + (r * W + x0), x1 - x0, c);
}

void Screen::dots (int x, int y, int w, int h, Px c)
{
    if (w <= 0 || h <= 0) return;
    if (plainLook()) { rec (Cmd::Dots, x, y, w, h, c); return; }
    const int x0 = juce::jmax (x, cx0), x1 = juce::jmin (x + w, cx1), y0 = juce::jmax (y, cy0), y1 = juce::jmin (y + h, cy1);
    for (int r = y0; r < y1; ++r)
        for (int q = x0 + ((x0 + r) & 1); q < x1; q += 2) buf[(size_t) (r * W + q)] = c;
}

int Screen::bayer (int x, int y)
{
    static const int m[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
    return m[((y & 3) << 2) | (x & 3)];
}

void Screen::pat (int x, int y, int w, int h, Px c, int level)
{
    if (w <= 0 || h <= 0) return;
    if (plainLook()) { if (auto* m = rec (Cmd::Pat, x, y, w, h, c)) m->a = (juce::uint8) juce::jlimit (0, 16, level); return; }
    const int x0 = juce::jmax (x, cx0), x1 = juce::jmin (x + w, cx1), y0 = juce::jmax (y, cy0), y1 = juce::jmin (y + h, cy1);
    for (int r = y0; r < y1; ++r)
        for (int q = x0; q < x1; ++q)
            if (bayer (q, r) < level) buf[(size_t) (r * W + q)] = c;
}

// corners are steps: how far each of the first rows is set in
static const std::vector<int>& insets (int corner)
{
    static const std::vector<int> none, one { 1 }, pane { 4, 2, 1, 1 };
    return corner >= 4 ? pane : corner >= 1 ? one : none;
}

void Screen::block (int x, int y, int w, int h, Px c, int corner)
{
    if (w <= 0 || h <= 0) return;
    if (plainLook()) { if (auto* m = rec (Cmd::Block, x, y, w, h, c)) m->a = (juce::uint8) corner; return; }
    const auto& ins = insets (corner);
    const int n = (int) ins.size();
    fill (x, y + n, w, h - 2 * n, c);
    for (int i = 0; i < n; ++i)
    {
        const int a = ins[(size_t) i];
        fill (x + a, y + i, w - 2 * a, 1, c);
        fill (x + a, y + h - 1 - i, w - 2 * a, 1, c);
    }
}

void Screen::frame (int x, int y, int w, int h, Px c, int corner, bool dash)
{
    if (plainLook()) { if (w > 0 && h > 0) if (auto* m = rec (Cmd::Frame, x, y, w, h, c)) m->a = (juce::uint8) (corner | (dash ? 128 : 0)); return; }
    const auto& ins = insets (corner);
    const int n = (int) ins.size(), a0 = n > 0 ? ins[0] : 0;
    auto hrun = [&] (int a, int b, int len) { if (! dash) { fill (a, b, len, 1, c); return; } for (int q = 0; q < len; ++q) if (((a + q) >> 1) & 1) px (a + q, b, c); };
    auto vrun = [&] (int a, int b, int len) { if (! dash) { fill (a, b, 1, len, c); return; } for (int q = 0; q < len; ++q) if (((b + q) >> 1) & 1) px (a, b + q, c); };
    hrun (x + a0, y, w - 2 * a0); hrun (x + a0, y + h - 1, w - 2 * a0);
    vrun (x, y + n, h - 2 * n); vrun (x + w - 1, y + n, h - 2 * n);
    for (int i = 1; i < n; ++i)
    {
        const int a = ins[(size_t) i], len = juce::jmax (1, ins[(size_t) i - 1] - a);
        fill (x + a, y + i, len, 1, c); fill (x + w - a - len, y + i, len, 1, c);
        fill (x + a, y + h - 1 - i, len, 1, c); fill (x + w - a - len, y + h - 1 - i, len, 1, c);
    }
}

void Screen::thickFrame (int x, int y, int w, int h, Px c, int corner, int lines)
{
    if (plainLook()) { if (w > 0 && h > 0) if (auto* m = rec (Cmd::Frame, x, y, w, h, c)) m->a = (juce::uint8) (corner | 64); return; }
    for (int i = 0; i < lines; ++i) frame (x + i, y + i, w - 2 * i, h - 2 * i, c, corner);
}

void Screen::line (int x0, int y0, int x1, int y1, Px c)
{
    if (plainLook()) { rec (Cmd::Line, x0, y0, x1, y1, c); return; }
    const int dx = std::abs (x1 - x0), dy = -std::abs (y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    for (int guard = 0; guard < 100000; ++guard)
    {
        px (x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

void Screen::tri (int x, int y, int w, int h, Px c, int way)
{
    if (w <= 0 || h <= 0) return;
    if (plainLook()) { if (auto* m = rec (Cmd::Tri, x, y, w, h, c)) m->a = (juce::uint8) way; return; }
    const bool upright = way >= 2;
    const int along = upright ? h : w, across = upright ? w : h;
    for (int i = 0; i < across; ++i)
    {
        const int edge = juce::jmin (i, across - 1 - i);
        const int n = juce::jmin (along, edge + 1);
        if (way == 0) fill (x, y + i, n, 1, c);
        else if (way == 1) fill (x + w - n, y + i, n, 1, c);
        else if (way == 2) fill (x + i, y + h - n, 1, n, c);
        else fill (x + i, y, 1, n, c);
    }
}

void Screen::wave (int x, int y, int w, int half, Px c, Px quiet, const std::function<float (float, float)>& level)
{
    const int x0 = juce::jmax (x, cx0), x1 = juce::jmin (x + w, cx1);
    if (x1 <= x0) return;
    if (plainLook())
    {
        auto v = std::make_shared<std::vector<float>>();
        const float step = 1.0f / (float) kWaveFine;
        for (int i = 0; i < (x1 - x0) * kWaveFine; ++i) { const float a = (float) (x0 - x) + (float) i * step; v->push_back (level (a, a + step)); }
        if (auto* m = rec (Cmd::Wave, x0, y - half, x1 - x0, half * 2, c)) { m->c2 = quiet; m->levels = std::move (v); }
        return;
    }
    for (int q = x0; q < x1; ++q)
    {
        const float pk = level ((float) (q - x), (float) (q - x + 1));
        if (pk <= 0.002f) { fill (q, y, 1, 1, quiet); continue; }   // silence: the middle line
        const int hgt = juce::jlimit (1, half, juce::roundToInt (std::sqrt (pk) * (float) half));   // (square root: quiet passages still show)
        fill (q, y - hgt, 1, hgt * 2, c);
    }
}

void Screen::image (int x, int y, int w, int h, const std::shared_ptr<const juce::Image>& img)
{
    if (img == nullptr || ! img->isValid() || w <= 0 || h <= 0) return;
    if (plainLook()) { if (auto* m = rec (Cmd::Picture, x, y, w, h, 0xffffffff)) m->image = img; return; }
    const juce::Image::BitmapData data (*img, juce::Image::BitmapData::readOnly);
    const int r0 = juce::jmax (y, cy0), r1 = juce::jmin (y + h, cy1), q0 = juce::jmax (x, cx0), q1 = juce::jmin (x + w, cx1);
    if (data.width == w && data.height == h && img->getFormat() == juce::Image::ARGB && data.pixelStride == 4)
    {
        // a pixel a tube pixel (the stage view's picture): row by row, as it is (premultiplied: dark where it's clear)
        for (int r = r0; r < r1; ++r)
        {
            const auto* src = reinterpret_cast<const Px*> (data.getLinePointer (r - y)) + (q0 - x);
            auto* dst = buf.data() + (size_t) (r * W + q0);
            for (int q = q0; q < q1; ++q, ++src, ++dst) if ((*src >> 24) > 24) *dst = *src | 0xff000000u;
        }
        return;
    }
    for (int r = r0; r < r1; ++r)
        for (int q = q0; q < q1; ++q)
        {
            const auto c = data.getPixelColour (juce::jlimit (0, data.width - 1, (q - x) * data.width / w), juce::jlimit (0, data.height - 1, (r - y) * data.height / h));
            if (c.getAlpha() > 24) buf[(size_t) (r * W + q)] = rgb (c.withMultipliedBrightness (c.getFloatAlpha()).withAlpha (1.0f));
        }
}

void Screen::disc (float cx, float cy, float r, Px c)
{
    if (r <= 0.0f) return;
    if (plainLook())
    {
        auto f = [] (float v) { return juce::roundToInt (v * 16.0f); };
        rec (Cmd::Disc, f (cx - r), f (cy - r), f (2.0f * r), f (2.0f * r), c);
        return;
    }
    // the pixels whose middles are inside (one at the least)
    const int y0 = (int) std::floor (cy - r), y1 = (int) std::ceil (cy + r);
    bool any = false;
    for (int yy = y0; yy <= y1; ++yy)
    {
        const float dy = (float) yy + 0.5f - cy;
        if (std::abs (dy) > r) continue;
        const float half = std::sqrt (r * r - dy * dy);
        const int xa = (int) std::ceil (cx - half - 0.5f), xb = (int) std::floor (cx + half - 0.5f);
        if (xb >= xa) { fill (xa, yy, xb - xa + 1, 1, c); any = true; }
    }
    if (! any) px ((int) std::floor (cx), (int) std::floor (cy), c);
}

void Screen::ring (float cx, float cy, float r, Px c)
{
    if (r <= 0.0f) return;
    if (plainLook())
    {
        auto f = [] (float v) { return juce::roundToInt (v * 16.0f); };
        rec (Cmd::Ring, f (cx - r), f (cy - r), f (2.0f * r), f (2.0f * r), c);
        return;
    }
    // round the circle in short steps, a pixel at each (no gaps: steps under a pixel)
    const int n = juce::jlimit (8, 2000, (int) std::ceil (r * 7.0f));
    for (int i = 0; i < n; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) i / (float) n;
        px ((int) std::floor (cx + r * std::cos (a)), (int) std::floor (cy + r * std::sin (a)), c);
    }
}

void Screen::lineFine (float x0, float y0, float x1, float y1, Px c)
{
    if (! plainLook()) { line (juce::roundToInt (x0), juce::roundToInt (y0), juce::roundToInt (x1), juce::roundToInt (y1), c); return; }
    auto f = [] (float v) { return juce::roundToInt (v * 16.0f); };
    if (auto* m = rec (Cmd::Line, f (x0), f (y0), f (x1), f (y1), c)) m->a = 1;
}

int Screen::text (const Font& f, int x, int y, const juce::String& t, Px c)
{
    if (plainLook())
    {
        const int used = textWidth (t, f.h, f.bold);
        if (t.isNotEmpty() && x < cx1 && x + used > cx0 && y < cy1 && y + f.h > cy0)
        {
            runs.push_back ({ x, y, t });
            if (auto* m = rec (Cmd::Text, x, y, used, f.h, c)) { m->t = t; m->a = f.bold ? 1 : 0; }
        }
        return used;
    }
    const int fw = f.w, fh = f.h, used = t.length() * fw;
    if (y >= cy1 || y + fh <= cy0) return used;
    if (x < cx1 && x + used > cx0 && t.isNotEmpty()) runs.push_back ({ x, y, t });
    for (auto p = t.getCharPointer(); ! p.isEmpty(); x += fw)
    {
        const auto code = p.getAndAdvance();
        if (x >= cx1) break;
        if (x + fw <= cx0 || code == ' ') continue;
        const auto* rows = f.glyph (code);
        if (rows == nullptr) continue;
        for (int r = 0; r < fh; ++r)
        {
            const int bits = rows[r], yy = y + r;
            if (bits == 0 || yy < cy0 || yy >= cy1) continue;
            for (int q = 0; q < fw; ++q)
                if (bits & (1 << (fw - 1 - q))) { const int xx = x + q; if (xx >= cx0 && xx < cx1) buf[(size_t) (yy * W + xx)] = c; }
        }
    }
    return used;
}

int Screen::textScaled (const Font& f, int x, int y, const juce::String& t, Px c, int k)
{
    if (k <= 1) return text (f, x, y, t, c);
    if (plainLook())
    {
        Font bigger = f;
        bigger.w *= k; bigger.h *= k;
        return text (bigger, x, y, t, c);
    }
    const int fw = f.w * k, fh = f.h * k, used = t.length() * fw;
    if (y >= cy1 || y + fh <= cy0) return used;
    if (x < cx1 && x + used > cx0 && t.isNotEmpty()) runs.push_back ({ x, y, t });
    for (auto p = t.getCharPointer(); ! p.isEmpty(); x += fw)
    {
        const auto code = p.getAndAdvance();
        if (x >= cx1) break;
        if (x + fw <= cx0 || code == ' ') continue;
        const auto* rows = f.glyph (code);
        if (rows == nullptr) continue;
        for (int r = 0; r < f.h; ++r)
            for (int q = 0; q < f.w; ++q)
                if (rows[r] & (1 << (f.w - 1 - q))) fill (x + q * k, y + r * k, k, k, c);
    }
    return used;
}

//==============================================================================
// the monitor's settings and its colors

const std::vector<Phosphor>& phosphors()
{
    static const std::vector<Phosphor> p {
        { "amber", "Amber", 0xffb000, "P3", "Marquee" }, { "deep", "Deep amber", 0xff8a00, "P134", "Ember" }, { "red", "Red-orange", 0xff5a2a, "P27", "Magma" },
        { "yellow", "Yellow-green", 0xd8ff5a, "P28", "Citron" }, { "green", "Green", 0x41ff70, "P1", "Signal" }, { "soft", "Soft green", 0x8cff7a, "P39", "Meadow" },
        { "sea", "Blue-green", 0x4dffa6, "P31", "Lagoon" }, { "cyan", "Cyan", 0x4fe6e6, "P15", "Glacier" }, { "blue", "Blue", 0x6fb6ff, "P11", "Skyline" },
        { "violet", "Violet", 0x9d8cff, "P16", "Ultraviolet" }, { "white", "Cool white", 0xdfe7ff, "P4", "Moonlight" }, { "neutral", "Neutral white", 0xf2f2ea, "P45", "Chalk" },
        { "paper", "Paper white", 0xffe6bd, "P104", "Parchment" } };
    return p;
}

juce::Colour phosphorColour (const Look& l, const juce::String& id)
{
    if (id == "custom")
    {
        auto f = [&] (float n) { const float k = std::fmod (n + l.hue * 6.0f, 6.0f); return (juce::uint8) juce::roundToInt (255.0f * (1.0f - l.sat * juce::jmax (0.0f, juce::jmin (k, 4.0f - k, 1.0f)))); };
        return juce::Colour (f (5.0f), f (3.0f), f (1.0f));
    }
    for (const auto& p : phosphors()) if (id == p.id) return juce::Colour (0xff000000u | p.colour);
    return juce::Colour (0xffffb000);
}

void Look::load()
{
    auto& f = sl::ui::uiSettings();
    const Look d;
    colour = f.getValue ("tube.type", "color") != "mono";
    plain = sl::ui::savedTheme() == sl::ui::Theme::Plain;
    phosphor = f.getValue ("tube.phosphor", d.phosphor);
    crt = f.getBoolValue ("tube.simulation", d.crt);
    pixels = juce::jlimit (0, 6, f.getIntValue ("tube.pixels", 0));
    if (pixels == 1) pixels = 0;
    auto num = [&] (const char* key, float def) { return juce::jlimit (0.0f, 1.0f, (float) f.getDoubleValue (key, def)); };
    contrast = num ("tube.contrast", d.contrast); bright = num ("tube.brightness", d.bright);
    scan = num ("tube.scanlines", d.scan); soft = num ("tube.softness", d.soft); grille = num ("tube.grille", d.grille);
    glow = num ("tube.glow", d.glow); glowSize = num ("tube.glowSize", d.glowSize); flicker = num ("tube.flicker", d.flicker);
    hue = num ("tube.hue", d.hue); sat = num ("tube.strength", d.sat);
}

void Look::save() const
{
    auto& f = sl::ui::uiSettings();
    f.setValue ("tube.type", colour ? "color" : "mono");
    f.setValue ("tube.phosphor", phosphor);
    f.setValue ("tube.simulation", crt);
    f.setValue ("tube.pixels", pixels);
    f.setValue ("tube.contrast", contrast); f.setValue ("tube.brightness", bright);
    f.setValue ("tube.scanlines", scan); f.setValue ("tube.softness", soft); f.setValue ("tube.grille", grille);
    f.setValue ("tube.glow", glow); f.setValue ("tube.glowSize", glowSize); f.setValue ("tube.flicker", flicker);
    f.setValue ("tube.hue", hue); f.setValue ("tube.strength", sat);
    f.saveIfNeeded();
}

void Palette::set (const Look& l)
{
    struct V { float r, g, b; };
    const auto bc = phosphorColour (l, l.phosphor);
    const V b { (float) bc.getRed(), (float) bc.getGreen(), (float) bc.getBlue() }, full { 255.0f, 255.0f, 255.0f };
    const float k = 1.0f - l.contrast;
    auto px = [] (V v) { return rgb (juce::roundToInt (v.r), juce::roundToInt (v.g), juce::roundToInt (v.b)); };
    auto mix = [] (V a, V o, float t) { return V { a.r + (o.r - a.r) * t, a.g + (o.g - a.g) * t, a.b + (o.b - a.b) * t }; };
    auto mul = [] (V a, float f) { return V { a.r * f, a.g * f, a.b * f }; };
    colour = l.colour || l.plain; base = bc;
    black = rgb (0, 0, 0);
    if (l.plain)
    {
        // neutral greys and white text, the chosen color for what is selected and the numbers
        bg = rgb (0x14, 0x16, 0x19); well = rgb (0x0c, 0x0e, 0x10); faint = rgb (0x25, 0x29, 0x2e); line = rgb (0x4d, 0x53, 0x5c); dim = rgb (0xa8, 0xad, 0xb6);
        ink = rgb (0xe6, 0xe8, 0xec); hi = px (full); acc = px (b); num = px (mix (b, full, 0.4f));
        const V dark { 20.0f, 22.0f, 25.0f };
        sel = px (mix (dark, b, 0.34f)); selhi = px (mix (dark, b, 0.48f)); on = px (full); info = px (mix (b, full, 0.35f));
        run = rgb (0x5f, 0xe3, 0x8a); runhi = rgb (0xc4, 0xff, 0xd6); hot = rgb (0xff, 0x8a, 0x3d); ok = run;
        bad = rgb (255, 92, 76); badsel = rgb (160, 38, 30); badhi = rgb (198, 52, 40); go = rgb (24, 116, 58); gohi = rgb (32, 148, 74); warn = rgb (255, 214, 72);
        this->white = px (full);
    }
    else if (! l.colour)
    {
        // one phosphor in a few brightness levels; no role has a color of its own
        const float lift = k * 0.16f;
        auto sh = [&] (float p) { return px (mul (b, std::pow (p, 1.36f))); };
        bg = sh (0.015f + lift); well = sh (0.07f + lift); faint = sh (0.17f + lift); line = sh (0.42f + lift * 0.8f); dim = sh (0.7f + lift * 0.4f);
        ink = px (b); hi = px (mix (b, full, 0.55f));
        acc = ink; num = ink; sel = sh (0.5f + lift * 0.6f); selhi = sh (0.66f + lift * 0.4f); on = hi; info = dim;
        run = hi; runhi = px (mix (b, full, 0.85f)); hot = hi; ok = ink;
        bad = runhi; badsel = sel; badhi = selhi; go = sel; gohi = selhi; warn = hi; this->white = runhi;
    }
    else
    {
        // white text, and the chosen color as the theme: what is selected, numbers, the tint of the screen
        const float m = juce::jmax (b.r, b.g, b.b, 1.0f);
        auto tint = [&] (float lo, float hiAt, float t) { const float lv = lo + (hiAt - lo) * k; return px (V { 255.0f * lv * (1.0f - t + t * b.r / m), 255.0f * lv * (1.0f - t + t * b.g / m), 255.0f * lv * (1.0f - t + t * b.b / m) }); };
        bg = tint (0.012f, 0.13f, 0.5f); well = tint (0.04f, 0.16f, 0.5f); faint = tint (0.1f, 0.22f, 0.5f); line = tint (0.3f, 0.4f, 0.45f); dim = tint (0.68f, 0.72f, 0.25f);
        ink = px (mix (full, b, 0.06f)); hi = px (full); acc = px (b); num = px (mix (b, full, 0.3f));
        sel = px (mul (b, 0.42f + 0.1f * k)); selhi = px (mul (b, 0.6f + 0.06f * k)); on = px (full); info = px (mix (b, full, 0.45f));
        run = rgb (0x5d, 0xff, 0x8f); runhi = rgb (0xc4, 0xff, 0xd6); hot = rgb (0xff, 0x7a, 0x2a); ok = rgb (0x5d, 0xff, 0x8f);
        bad = rgb (255, 74, 54); badsel = rgb (150, 30, 20); badhi = rgb (196, 44, 30); go = rgb (20, 112, 50); gohi = rgb (30, 150, 68); warn = rgb (255, 224, 58);
        this->white = px (full);
    }
}

Px Palette::real (int r, int g, int b) const
{
    if (colour) return rgb (r, g, b);
    const float l = std::pow ((0.6f * (float) juce::jmax (r, g, b) + 0.4f * (0.3f * (float) r + 0.59f * (float) g + 0.11f * (float) b)) / 255.0f, 1.2f);
    return rgb (juce::roundToInt ((float) base.getRed() * l), juce::roundToInt ((float) base.getGreen() * l), juce::roundToInt ((float) base.getBlue() * l));
}

//==============================================================================
// signs: 9 x 9 pictures

static const std::map<std::string, std::vector<const char*>>& icons()
{
    static const std::map<std::string, std::vector<const char*>> m {
        { "play", { "", "..#", "..##", "..###", "..####", "..###", "..##", "..#" } },
        { "stop", { "", ".#######", ".#######", ".#######", ".#######", ".#######", ".#######", ".#######" } },
        { "prevsong", { "", ".#.....#", ".#....##", ".#...###", ".#..####", ".#...###", ".#....##", ".#.....#" } },
        { "nextsong", { "", ".#.....#", ".##....#", ".###...#", ".####..#", ".###...#", ".##....#", ".#.....#" } },
        { "left", { "", "....#", "...#", "..#", ".#######", "..#", "...#", "....#" } },
        { "right", { "", "....#", ".....#", "......#", ".#######", "......#", ".....#", "....#" } },
        { "save", { "#######", "#.#..#.#", "#.#..#..#", "#.####..#", "#.......#", "#.#####.#", "#.#...#.#", "#.#...#.#", "#########" } },
        { "undo", { "", "..#", ".#", "#######", ".#.....#", "..#....#", ".......#", "....###" } },
        { "redo", { "", "......#", ".......#", "..#######", ".#.....#", ".#....#", ".#", "..###" } },
        { "gear", { "...###", ".#.###.#", ".#######", "###...###", "###...###", "###...###", ".#######", ".#.###.#", "...###" } },
        { "plus", { "", "....#", "....#", "....#", ".#######", "....#", "....#", "....#" } },
        { "minus", { "", "", "", "", ".#######" } },
        { "pencil", { "......##", ".....#..#", "....#..#", "...#..#", "..#..#", ".#..#", ".###", ".##" } },
        { "fullout", { "###...###", "#.......#", "#.......#", "", "", "", "#.......#", "#.......#", "###...###" } },
        { "fullin", { "..#...#..", "..#...#..", "###...###", "", "", "", "###...###", "..#...#..", "..#...#.." } },
        { "screen", { "#########", "#.......#", "#.......#", "#.......#", "#.......#", "#########", "....#", "..#####" } },
        { "blackout", { "#########", "##.....##", "#.#...#.#", "#..#.#..#", "#...#...#", "#..#.#..#", "#.#...#.#", "##.....##", "#########" } },
        { "check", { "", "", "........#", ".......#", "#.....#", ".#...#", "..#.#", "...#" } },
        { "folder", { "", ".###", "#...####", "#.......#", "#.......#", "#.......#", "#.......#", "#########" } },
        { "pin", { "..#####", ".#.....#", ".#..#..#", ".#.....#", "..#...#", "...#.#", "....#", "", ".#######" } },
        { "mute", { "....#", "...##..#", ".####...#", ".####.#.#", ".####.#.#", ".####.#.#", ".####...#", "...##..#", "....#" } },
        { "link", { "", ".####", ".#..#", ".#.#####", ".#.##..#", ".####..#", "...#...#", "...#####" } },
        { "rec", { "", "..#####", ".#######", ".#######", ".#######", ".#######", ".#######", "..#####" } },
        { "flag", { ".#", ".######", ".######", ".######", ".######", ".#", ".#", ".#", ".#" } },
        { "note", { "...#####", "...#...#", "...#...#", "...#...#", "...#...#", ".###.###", ".###.###" } },
        { "grid", { "", ".#######", ".#..#..#", ".#..#..#", ".#######", ".#..#..#", ".#..#..#", ".#######" } },
        { "follow", { ".......#", "..#....#", "...#...#", "#####..#", "...#...#", "..#....#", ".......#" } },
        { "pointer", { ".#", ".##", ".###", ".####", ".#####", ".######", ".###", ".#..#", ".....#" } },
        { "paint", { ".#######", ".#######", ".#######", "....#", "....#", "...###", "...###", "...###" } },
        { "erase", { "", "....####", "...#...#", "..#...##", ".#...###", ".#..###", ".####", "", ".#######" } },
        { "eye", { "", "..#####", ".#.....#", "#..###..#", "#..###..#", ".#.....#", "..#####" } },
        { "mixer", { ".#..#..#", ".#..#.###", ".#..#..#", "###.#..#", ".#..#..#", ".#.###.#", ".#..#..#", ".#..#..#" } },
        { "sel", { "##.###.##", "#.......#", "", "#.......#", "#.......#", "#.......#", "", "#.......#", "##.###.##" } },
        { "close", { "", ".#.....#", "..#...#", "...#.#", "....#", "...#.#", "..#...#", ".#.....#" } },
        { "chevdown", { "", "", "", ".#.....#", "..#...#", "...#.#", "....#" } },
        { "chevup", { "", "", "....#", "...#.#", "..#...#", ".#.....#" } },
        { "up", { "....#", "...###", "..#.#.#", ".#..#..#", "....#", "....#", "....#", "....#" } },
        { "down", { "....#", "....#", "....#", "....#", ".#..#..#", "..#.#.#", "...###", "....#" } },
        { "trash", { "...###", ".#######", "", ".#######", ".#.#.#.#", ".#.#.#.#", ".#.#.#.#", ".#.#.#.#", ".#######" } },
        { "paste", { "..#####", "##.###.##", "#.......#", "#.#####.#", "#.......#", "#.#####.#", "#.......#", "#.......#", "#########" } },
        { "copy", { "######", "#....#", "#..######", "#..#.#..#", "#..#.#..#", "####.#..#", "...#....#", "...#....#", "...######" } },
        { "open", { "", ".###", "#...####", "#.......#", "#..######", "#.#......#", "##......#", "########" } },
        { "window", { "", "#########", "#########", "#.......#", "#.......#", "#.......#", "#.......#", "#########" } },
        { "help", { "..#####", ".#.....#", ".......#", "......#", "....##", "....#", "", "....#", "....#" } },
        { "bulb", { "..#####", ".#.....#", ".#.....#", ".#.....#", "..#...#", "...#.#", "...###", "...###", "....#" } },
        { "clock", { "..#####", ".#..#..#", "#...#...#", "#...#...#", "#...###.#", "#.......#", "#.......#", ".#.....#", "..#####" } },
        { "warn", { "....#", "...#.#", "...#.#", "..#.#.#", "..#.#.#", ".#..#..#", ".#.....#", "#...#...#", "#########" } },
        { "search", { "..####", ".#....#", ".#....#", ".#....#", ".#....#", "..####", "......#", ".......#", "........#" } },
        { "theme", { "...###", ".##.#.#", ".##..#.#", "###...#.#", "###....#", "###...#.#", ".##..#.#", ".##.#.#", "...###" } },
        { "stage", { "#########", "#.......#", "#.#####.#", "#.#...#.#", "#.#...#.#", "#.#####.#", "#.......#", "#########" } },
        { "fxnone", { "", "", "", "", "#########" } },
        { "fxsine", { "", "", ".##", "#..#", "....#", ".....#..#", "......##" } },
        { "fxtri", { "", "", "...#", "..#.#", ".#...#", "......#.#", ".......#" } },
        { "fxsaw", { "", "", "....#...#", "...##..##", "..#.#.#.#", ".#..##..#", "#...#...#" } },
        { "fxsquare", { "", "", ".####", ".#..#", ".#..#", ".#..#", "##..#####" } },
        { "fxpulse", { "", "", "..##", "..##", "..##", "..##", "#########" } },
        { "fxrandom", { "", "", "..##", "......##", "........#", "##", "....##" } } };
    return m;
}

std::vector<juce::String> signNames()
{
    std::vector<juce::String> out { "lamp", "lampon" };
    for (const auto& i : icons()) out.push_back (i.first);
    return out;
}

//==============================================================================
// the pointer and the regions

void Ui::begin() { regs.clear(); modalFrom = 0; fieldSeen = false; tipCut.clear(); }

Region& Ui::region (const std::string& id, int x, int y, int w, int h)
{
    regs.push_back ({});
    auto& r = regs.back();
    r.id = id; r.x = x; r.y = y; r.w = w; r.h = h;
    return r;
}

const Region* Ui::pick (bool needWheel, bool needDbl) const
{
    // (a region only the scripts reach: when one aims at it)
    if (! scriptAim.empty())
        for (size_t i = regs.size(); i-- > modalFrom;)
        {
            const auto& r = regs[i];
            if (r.scriptOnly && r.id == scriptAim && mouse.x >= r.x && mouse.x < r.x + r.w && mouse.y >= r.y && mouse.y < r.y + r.h && (! needWheel || r.wheel) && (! needDbl || r.dbl)) return &r;
        }
    for (size_t i = regs.size(); i-- > modalFrom;)
    {
        const auto& r = regs[i];
        if (r.scriptOnly) continue;
        if (mouse.x >= r.x && mouse.x < r.x + r.w && mouse.y >= r.y && mouse.y < r.y + r.h && (! needWheel || r.wheel) && (! needDbl || r.dbl)) return &r;
    }
    return nullptr;
}

const Region* Ui::live() const
{
    if (! activeOn) return nullptr;
    for (auto it = regs.rbegin(); it != regs.rend(); ++it) if (it->id == activeId) return &*it;
    return nullptr;
}

const Region* Ui::regionAt (const juce::String& id) const
{
    const auto want = id.toStdString();
    for (auto it = regs.rbegin(); it != regs.rend(); ++it) if (it->id == want) return &*it;
    return nullptr;
}

bool Ui::hot (const std::string& id) const { return activeOn ? activeId == id : hoverId == id; }

void Ui::end()
{
    if (! focusId.empty() && ! fieldSeen) focusId.clear();   // the field is gone (another page): nothing is kept
    if (popup.open) drawMenu();
    const Region* r = activeOn ? live() : (mouse.on ? pick() : nullptr);
    hoverId = r != nullptr ? r->id : std::string();
    tip = r != nullptr ? r->tip : juce::String();
}

void Ui::pressed (const juce::ModifierKeys& mods)
{
    mouse.on = true;
    const auto* r = pick();
    if (! focusId.empty() && (r == nullptr || r->id != focusId)) stopTyping (true);   // a click elsewhere keeps what was typed
    if (r == nullptr) { activeOn = false; return; }
    activeOn = true; activeId = r->id;
    if (r->down) { auto f = r->down; f (mouse, mods); }
}

void Ui::moved (const juce::ModifierKeys& mods)
{
    mouse.on = true;
    if (const auto* r = live(); r != nullptr && r->drag) { auto f = r->drag; f (mouse, mods); }
}

void Ui::released()
{
    if (! activeOn) return;
    const auto* r = live();
    const auto* over = pick();
    std::function<void()> up, click;
    if (r != nullptr) { up = r->up; if (over != nullptr && over->id == activeId) click = r->click; }
    activeOn = false;
    if (up) up();
    if (click) click();
}

void Ui::contextPressed()
{
    mouse.on = true;
    if (! focusId.empty()) stopTyping (true);
    for (size_t i = regs.size(); i-- > modalFrom;)
    {
        const auto& r = regs[i];
        if (mouse.x >= r.x && mouse.x < r.x + r.w && mouse.y >= r.y && mouse.y < r.y + r.h)
        {
            if (r.context) { auto f = r.context; f(); return; }
            if (r.click || r.down) return;   // a control without a menu of its own: nothing behind it answers
        }
    }
}

bool Ui::otherPressed (const juce::ModifierKeys& mods)
{
    mouse.on = true;
    const auto* r = pick();
    // the middle button goes through what doesn't take it (a name, a tip) to what does behind it (it drags a view along)
    if (mods.isMiddleButtonDown() && r != nullptr && ! (r->anyButton && r->down))
        for (size_t i = regs.size(); i-- > modalFrom;)
            if (const auto& q = regs[i]; q.anyButton && q.down && mouse.x >= q.x && mouse.x < q.x + q.w && mouse.y >= q.y && mouse.y < q.y + q.h) { r = &q; break; }
    if (r == nullptr || ! r->anyButton || ! r->down) return false;
    if (! focusId.empty()) stopTyping (true);
    activeOn = true; activeId = r->id;
    auto f = r->down; f (mouse, mods);
    return true;
}

void Ui::doubleClicked()
{
    if (const auto* r = pick (false, true)) { auto f = r->dbl; f(); }
}

bool Ui::wheeled (float deltaY, const juce::ModifierKeys& mods)
{
    if (const auto* r = pick (true)) { auto f = r->wheel; f (deltaY, mods); return true; }
    return false;
}

void Ui::pointer()
{
    // Both themes use the computer's own pointer for now: one drawn into the picture moves only as often as the
    // picture does, so it lagged behind the hand (and the system's showed over the stage view as well). On again:
    // kOwnPointer, and TubeView's NoCursor in Terminal.
    constexpr bool kOwnPointer = false;
    if (! kOwnPointer || ! mouse.on || still || plainLook()) return;
    const Region* r = activeOn ? live() : pick();
    if (r != nullptr && r->cursor == Region::cross)
    {
        static const char* cross[] = { "    #    ", "    #    ", "    #    ", "         ", "###   ###", "         ", "    #    ", "    #    ", "    #    " };
        for (int j = 0; j < 9; ++j) for (int i = 0; i < 9; ++i) if (cross[j][i] == '#') s.fill (mouse.x - 4 + i, mouse.y - 4 + j, 1, 1, c.white);
        return;
    }
    static const char* arrow[] = { "#", "##", "#o#", "#oo#", "#ooo#", "#oooo#", "#ooooo#", "#oooooo#", "#ooooooo#", "#ooooo###", "#oo#oo#", "#o# #oo#", "##  #oo#", "     #oo#", "      ##" };
    for (int j = 0; j < 15; ++j)
        for (int i = 0; arrow[j][i] != 0; ++i)
            if (arrow[j][i] != ' ') s.fill (mouse.x + i, mouse.y + j, 1, 1, arrow[j][i] == '#' ? c.black : c.white);
}

void Ui::tipBox()
{
    boxShown = false;
    // the tip the bottom line cut, of what the pointer rests on now (not while a button is held: a drag shows its value)
    const bool want = tipCut.isNotEmpty() && tipCut == tip && mouse.on && ! activeOn && ! still;
    if (! want) { boxTip.clear(); return; }
    if (boxTip != tipCut) { boxTip = tipCut; boxSince = now; }
    if (now - boxSince < 0.45) return;
    // as wide as it needs, up to 60 letters; below the pointer and to its right, else where there is room
    const int most = juce::jmin (60 * 6, s.W - 18);
    if (most < 60) return;
    const int textW = juce::jmin (most, textWidth (boxTip));
    const int h = wrap (0, 0, textW, boxTip, c.ink, false) + 6, w = textW + 12;
    int x = mouse.x + 12, y = mouse.y + 18;
    if (x + w > s.W - 3) x = juce::jmax (3, s.W - 3 - w);
    if (y + h > s.H - 3) y = mouse.y - 6 - h;
    if (y < 3) y = juce::jmax (3, juce::jmin (s.H - 3 - h, mouse.y + 18));
    s.block (x, y, w, h, c.well, 1);
    s.frame (x, y, w, h, c.dim, 1);
    wrap (x + 6, y + 3, textW, boxTip, c.ink);
    boxShown = true;
}

//==============================================================================
// text

juce::String Ui::fit (const juce::String& t, int chars)
{
    if (chars <= 0) return {};
    if (plainLook())
    {
        const int room = chars * 6 + 5;   // (the callers count in whole letters: up to five pixels more are there)
        if (textWidth (t) <= room) return t;
        const auto dots = juce::String::charToString (0x2026);
        int lo = 0, hi = t.length();   // the longest start that fits with its dots
        while (lo < hi) { const int mid = (lo + hi + 1) / 2; if (textWidth (t.substring (0, mid).trimEnd() + dots) <= room) lo = mid; else hi = mid - 1; }
        return lo > 0 ? t.substring (0, lo).trimEnd() + dots : juce::String();
    }
    if (t.length() <= chars) return t;
    return t.substring (0, juce::jmax (1, chars - 1)) + (chars > 1 ? juce::String::charToString (0x2026) : juce::String());
}

int Ui::wrap (int x, int y, int w, const juce::String& t, Px col, bool draw)
{
    const int n = juce::jmax (4, w / 6) * 6;
    juce::String ln; int rows = 0;
    for (const auto& word : juce::StringArray::fromTokens (t, " ", ""))
    {
        if (ln.isNotEmpty() && textWidth (ln + " " + word) > n) { if (draw) tx (x, y + rows * 12, ln, col); ++rows; ln = word; }
        else ln = ln.isEmpty() ? word : ln + " " + word;
    }
    if (ln.isNotEmpty()) { if (draw) tx (x, y + rows * 12, ln, col); ++rows; }
    return rows * 12;
}

//==============================================================================
// controls

void Screen::icon (const char* name, int x, int y, Px c, int k)
{
    k = juce::jmax (1, k);
    if (plainLook()) { if (auto* m = rec (Cmd::Icon, x, y, 9 * k, 9 * k, c)) { m->a = (juce::uint8) k; m->t = name; } return; }
    const std::string n (name);
    if (n == "lamp") { frame (x + 2 * k, y + 2 * k, 5 * k, 5 * k, c); if (k > 1) frame (x + 2 * k + 1, y + 2 * k + 1, 5 * k - 2, 5 * k - 2, c); return; }
    if (n == "lampon") { fill (x + 2 * k, y + 2 * k, 5 * k, 5 * k, c); return; }
    const auto it = icons().find (n);
    if (it == icons().end()) return;
    int j = 0;
    for (const char* row : it->second) { for (int i = 0; row[i] != 0; ++i) if (row[i] == '#') fill (x + i * k, y + j * k, k, k, c); ++j; }
}

int Ui::btn (const std::string& id, int x, int y, const juce::String& label, const BtnOpts& o)
{
    const int h = 18, n = label.length(), iw = n > 0 ? 15 : 9, w = o.w > 0 ? o.w : btnW (label);
    const bool over = hot (id), down = held (id);
    const char* ic = o.icon != nullptr ? o.icon : (o.on ? "lampon" : "lamp");
    if (down) s.block (x, y, w, h, c.hi, 1);
    else if (o.on) s.block (x, y, w, h, over ? (o.fillHi ? o.fillHi : c.selhi) : (o.fill ? o.fill : c.sel), 1);
    else { if (over) s.block (x, y, w, h, c.faint, 1); s.frame (x, y, w, h, over ? c.ink : c.line, 1, o.dash); }
    const Px col = down ? c.black : o.on ? (o.onText ? o.onText : c.on) : over ? (o.text ? o.text : c.hi) : (o.text ? o.text : c.ink);
    const int x0 = x + (w - iw - textWidth (label)) / 2;
    icon (ic, x0, y + 4, col);
    tx (x0 + iw, y + 3, label, col);
    auto& r = region (id, x, y, w, h);
    r.click = o.act; r.tip = o.tip; r.up = o.up; r.on = o.on;
    if (o.down) r.down = [f = o.down] (const Pointer&, const juce::ModifierKeys&) { f(); };
    return w;
}

void Ui::playSign (int x, int y, Px col, bool stop)
{
    // (in Plain in the middle of the row; the pixel grid can't)
    if (stop) { if (plainLook()) s.fill (x + 4, y + 3, 6, 6, col); else s.fill (x + 4, y + 4, 5, 5, col); }
    else if (plainLook()) s.tri (x + 5, y + 3, 5, 6, col);
    else s.tri (x + 5, y + 3, 4, 7, col);
}

int Ui::onoff (const std::string& id, int x, int y, bool on, std::function<void()> act, const juce::String& tipText)
{
    BtnOpts o; o.on = on; o.w = 45; o.act = std::move (act); o.tip = tipText;
    return btn (id, x, y, on ? "On" : "Off", o);
}

void Ui::slider (const std::string& id, int x, int y, int w, float value, std::function<void (float)> set, const SliderOpts& o)
{
    const float v = juce::jlimit (0.0f, 1.0f, value);
    const bool over = hot (id);
    const int hx = x + juce::roundToInt (v * (float) (w - 1));
    const Px col = o.colour ? o.colour : c.acc;
    s.dots (x, y + 5, w, 2, o.off ? c.faint : c.line);
    if (o.snap >= 0.0f) { const int sx = x + juce::roundToInt (o.snap * (float) (w - 1)); s.fill (sx, y + 1, 2, 3, o.off ? c.faint : c.dim); s.fill (sx, y + 8, 2, 3, o.off ? c.faint : c.dim); }
    if (o.off) { s.fill (hx - 1, y + 1, 4, 10, c.line); return; }
    s.fill (x, y + 5, hx - x, 2, col);
    s.fill (hx - 2, y, 6, 12, c.bg); s.fill (hx - 1, y + 1, 4, 10, over ? c.white : c.hi);
    auto stick = [snap = o.snap] (float val, const juce::ModifierKeys& m) { return snap >= 0.0f && ! m.isShiftDown() && std::abs (val - snap) < 0.035f ? snap : val; };
    auto& r = region (id, x - 3, y, w + 6, 12);
    r.tip = o.tip; r.cursor = Region::ew; r.value = v;
    r.down = [this, x, w, v, set, stick, began = o.began] (const Pointer& m, const juce::ModifierKeys& mods)
    {
        if (began) began (true);
        const float a = (float) (m.x - x) / (float) (w - 1);
        float start = v;
        if (std::abs (a - v) > 0.06f) { start = stick (juce::jlimit (0.0f, 1.0f, a), mods); set (start); }
        activeV0 = start; activeX0 = m.x;
    };
    r.drag = [this, w, set, stick, began = o.began] (const Pointer& m, const juce::ModifierKeys& mods)
    {
        if (began) began (false);
        set (stick (juce::jlimit (0.0f, 1.0f, activeV0 + (float) (m.x - activeX0) / (float) (w - 1) * (mods.isShiftDown() ? 0.1f : 1.0f)), mods));
    };
    r.dbl = [set, def = o.def, began = o.began] { if (began) began (true); set (def); };
    r.wheel = [set, v, began = o.began] (float dy, const juce::ModifierKeys& mods) { if (began) began (true); set (juce::jlimit (0.0f, 1.0f, v + (dy > 0 ? 1.0f : -1.0f) * (mods.isShiftDown() ? 0.004f : 0.02f))); };
}

void Ui::fader (const std::string& id, int x, int y, int w, int h, float value, std::function<void (float)> set, bool muted, float unity, const juce::String& tipText)
{
    const float v = juce::jlimit (0.0f, 1.0f, value);
    const bool over = hot (id);
    const int cx = x + w / 2 - 1, travel = h - 8, hy = y + h - 4 - juce::roundToInt (v * (float) travel);
    const Px col = muted ? c.dim : c.acc;
    s.dots (cx, y, 2, h, c.line); s.fill (cx, hy, 2, y + h - hy, col);
    s.fill (cx - 4, y + h - 4 - juce::roundToInt (unity * (float) travel), 10, 1, c.dim);
    s.block (cx - 6, hy - 4, 14, 8, over ? c.hi : col, 1); s.fill (cx - 3, hy - 1, 8, 2, c.bg);
    auto& r = region (id, x, y, w, h);
    r.tip = tipText; r.cursor = Region::ns; r.value = v; r.on = muted;
    r.down = [this, y, h, travel, v, set] (const Pointer& m, const juce::ModifierKeys&)
    {
        const float a = (float) (y + h - 4 - m.y) / (float) travel;
        float start = v;
        if (std::abs (a - v) > 0.06f) { start = juce::jlimit (0.0f, 1.0f, a); set (start); }
        activeV0 = start; activeY0 = m.y;
    };
    r.drag = [this, travel, set] (const Pointer& m, const juce::ModifierKeys& mods) { set (juce::jlimit (0.0f, 1.0f, activeV0 + (float) (activeY0 - m.y) / (float) travel * (mods.isShiftDown() ? 0.1f : 1.0f))); };
    r.dbl = [set, unity] { set (unity); };
    r.wheel = [set, v] (float dy, const juce::ModifierKeys& mods) { set (juce::jlimit (0.0f, 1.0f, v + (dy > 0 ? 1.0f : -1.0f) * (mods.isShiftDown() ? 0.004f : 0.02f))); };
}

void Ui::meter (int x, int y, int w, int h, float v)
{
    const int n = (w + 1) / 4, lit = juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * (float) n);
    for (int i = 0; i < n; ++i)
        s.fill (x + i * 4, y, 3, h, i >= lit ? c.faint : (float) i >= (float) n * 0.9f ? c.bad : (float) i >= (float) n * 0.75f ? c.warn : c.colour ? c.ok : c.acc);
}

void Ui::vmeter (int x, int y, int w, int h, float v)
{
    const int n = (h + 1) / 3, lit = juce::roundToInt (juce::jlimit (0.0f, 1.0f, v) * (float) n);
    for (int i = 0; i < n; ++i)
        s.fill (x, y + h - 2 - i * 3, w, 2, i >= lit ? c.faint : (float) i >= (float) n * 0.9f ? c.bad : c.ok);
}

static int tabW (const PaneTab& t) { return textWidth (t.label) + 6 + (t.icon != nullptr ? 15 : 0); }

void Ui::tabs (const std::vector<PaneTab>& list, int x0, int y, int dir)
{
    int all = 0;
    for (const auto& t : list) all += tabW (t) + 6;
    if (dir < 0) x0 -= all - 6;
    s.fill (x0 - 3, y, all, 1, c.bg);
    for (const auto& t : list)
    {
        const int tw = tabW (t);
        const bool over = hot (t.id);
        const Px col = t.on ? c.on : (t.lit || over) ? c.hi : t.icon != nullptr ? c.ink : c.dim;
        if (t.on) s.block (x0, y - 6, tw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (x0, y - 6, tw, 12, c.faint, 1);
        if (t.icon != nullptr) icon (t.icon, x0 + 3, y - 5, col);
        tx (x0 + 3 + (t.icon != nullptr ? 15 : 0), y - 6, t.label, col);
        if (t.act) { auto& r = region (t.id, x0, y - 6, tw, 12); r.click = t.act; r.tip = t.tip; r.on = t.on; }
        x0 += tw + 6;
    }
}

Box Ui::pane (int x, int y, int w, int h, const juce::String& title, const juce::String& titleHi, const std::vector<PaneTab>& rightTabs, const juce::String& note, const std::vector<PaneTab>& leftTabs)
{
    s.frame (x, y, w, h, c.line, 4);
    const int tx0 = x + 12;
    if (! leftTabs.empty()) tabs (leftTabs, tx0, y, 1);
    else if (title.isNotEmpty() || titleHi.isNotEmpty())
    {
        s.fill (tx0 - 3, y, textWidth (title) + textWidth (titleHi) + 6, 1, c.bg);
        const int used = tx (tx0, y - 6, title, c.info);
        tx (tx0 + used, y - 6, titleHi, c.hi);
    }
    if (! rightTabs.empty()) tabs (rightTabs, x + w - 12, y, -1);
    else if (note.isNotEmpty()) { s.fill (x + w - 15 - textWidth (note), y, textWidth (note) + 6, 1, c.bg); txr (x + w - 12, y - 6, note, c.dim); }
    return { x + 6, y + 12, w - 12, h - 18 };
}

void Ui::list (const std::string& id, int x, int y, int w, int h, int n, int rowH, const std::function<void (int, int, int, int)>& draw, int current)
{
    const int rows = juce::jmax (1, h / rowH), max = juce::jmax (0, n - rows);
    int top = juce::jlimit (0, max, scroll[id]);
    if (current >= 0 && seen[id] != current)
    {
        seen[id] = current;
        if (current < top) top = current; else if (current >= top + rows) top = current - rows + 1;
        top = juce::jlimit (0, max, top);
    }
    scroll[id] = top;
    auto& r = region (id, x, y, w, h);
    r.wheel = [this, id, top, max] (float dy, const juce::ModifierKeys&) { scroll[id] = juce::jlimit (0, max, top + (dy < 0 ? 2 : -2)); };
    s.clip (x, y, w, rows * rowH);
    for (int i = top; i < juce::jmin (n, top + rows); ++i) draw (i, x, y + (i - top) * rowH, max > 0 ? w - 6 : w);
    s.unclip();
    if (max > 0)
    {
        const int th = juce::jmax (6, juce::roundToInt ((float) (rows * rowH) * (float) rows / (float) n)), ty = y + juce::roundToInt ((float) (rows * rowH - th) * (float) top / (float) max);
        s.dots (x + w - 2, y, 1, rows * rowH, c.line); s.fill (x + w - 3, ty, 3, th, hot (id + "#bar") ? c.hi : c.dim);
        auto& b = region (id + "#bar", x + w - 6, y, 6, rows * rowH);
        b.cursor = Region::ns;
        b.down = [this, id, y, rows, rowH, th, max] (const Pointer& m, const juce::ModifierKeys&)
        {
            scroll[id] = juce::jlimit (0, max, juce::roundToInt ((float) (m.y - y - th / 2) / (float) juce::jmax (1, rows * rowH - th) * (float) max));
        };
        b.drag = b.down;
    }
}

//==============================================================================
// typing, menus, sheets

void Ui::stopTyping (bool keep)
{
    if (focusId.empty()) return;
    auto f = fieldCommit; const auto t = edit;
    focusId.clear(); fieldCommit = nullptr;
    if (keep && f) f (t);
}

bool Ui::field (const std::string& id, int x, int y, int w, const juce::String& value, const FieldOpts& o)
{
    const int h = o.h >= 18 ? 18 : 12, pad = h >= 18 ? 3 : 0;
    if (wantFocus == id && ! o.off) { wantFocus.clear(); focusId = id; edit = value; caret = edit.length(); selAll = true; }
    const bool focused = focusId == id && ! o.off;
    if (focused) { fieldSeen = true; fieldCommit = o.commit; fieldNumeric = o.numeric; fieldMax = o.maxChars; }
    const bool over = hot (id);
    if (h >= 18) { s.block (x, y, w, h, c.well, 1); s.frame (x, y, w, h, o.off ? c.faint : focused ? c.acc : over ? c.ink : c.line, 1); }
    else if (focused) s.fill (x, y, w, h, c.well);
    else if (over && ! o.off) s.fill (x, y + h - 1, w, 1, c.line);
    const int chars = juce::jmax (1, (w - 6) / 6), tx0 = x + 3, ty0 = y + pad;
    int first = 0;
    if (! focused)
    {
        if (value.isEmpty()) tx (tx0, ty0, fit (o.hint, chars), c.line);
        else tx (tx0, ty0, fit (value, chars), o.off ? c.line : c.ink);
    }
    else
    {
        caret = juce::jlimit (0, edit.length(), caret);
        const int room = (chars - 1) * 6;
        while (first < caret && textWidth (edit.substring (first, caret)) > room) ++first;
        auto shown = edit.substring (first);
        while (shown.isNotEmpty() && textWidth (shown) > room + 6) shown = shown.dropLastCharacters (1);
        if (selAll && shown.isNotEmpty()) s.fill (tx0 - 1, ty0, textWidth (shown) + 2, 12, c.sel);
        tx (tx0, ty0, shown, selAll ? c.on : c.hi);
        if (! selAll && (still || std::fmod (now, 1.0) < 0.6)) s.vline (tx0 + textWidth (edit.substring (first, caret)) - 1, ty0, 12, c.hi);
    }
    auto& r = region (id, x, y, w, h);
    r.tip = o.tip; r.on = focused;
    if (! o.off)
    {
        if (focused) r.down = [this, tx0, first] (const Pointer& m, const juce::ModifierKeys&) 
        {
            selAll = false; caret = first;
            while (caret < edit.length() && textWidth (edit.substring (first, caret + 1)) - 3 <= m.x - tx0) ++caret;
        };
        else r.click = [this, id, value] { focusId = id; edit = value; caret = edit.length(); selAll = true; fieldSeen = true; };
    }
    return focused;
}

bool Ui::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    const auto mods = k.getModifiers();
    if (popup.open)
    {
        const int n = (int) popup.items.size();
        auto step = [&] (int d)
        {
            int i = popup.hi;
            for (int tries = 0; tries < n; ++tries) { i = (i + d + n) % n; if (popup.items[(size_t) i].label.isNotEmpty() && ! popup.items[(size_t) i].off) { popup.hi = i; return; } }
        };
        if (code == juce::KeyPress::escapeKey) popup.open = false;
        else if (code == juce::KeyPress::downKey) step (1);
        else if (code == juce::KeyPress::upKey) { if (popup.hi < 0) popup.hi = 0; step (-1); }
        else if (code == juce::KeyPress::returnKey && juce::isPositiveAndBelow (popup.hi, n))
        {
            auto f = popup.items[(size_t) popup.hi].act; popup.open = false; if (f) f();
        }
        return true;
    }
    if (focusId.empty()) return false;
    if (code == juce::KeyPress::returnKey || code == juce::KeyPress::tabKey) { stopTyping (true); return true; }
    if (code == juce::KeyPress::escapeKey) { stopTyping (false); return true; }
    auto insert = [this] (const juce::String& t)
    {
        if (selAll) { edit.clear(); caret = 0; selAll = false; }
        juce::String add;
        for (auto p = t.getCharPointer(); ! p.isEmpty();)
        {
            const auto ch = p.getAndAdvance();
            if (ch < 32 || ch == 127) continue;
            if (fieldNumeric && ! juce::String ("0123456789.-:,").containsChar (ch)) continue;
            add << juce::String::charToString (ch);
        }
        if (fieldMax > 0) add = add.substring (0, juce::jmax (0, fieldMax - edit.length()));
        edit = edit.substring (0, caret) + add + edit.substring (caret); caret += add.length();
    };
    if (mods.isCommandDown())
    {
        if (code == 'a' || code == 'A') selAll = true;
        else if (code == 'c' || code == 'C') juce::SystemClipboard::copyTextToClipboard (edit);
        else if (code == 'x' || code == 'X') { juce::SystemClipboard::copyTextToClipboard (edit); edit.clear(); caret = 0; selAll = false; }
        else if (code == 'v' || code == 'V') insert (juce::SystemClipboard::getTextFromClipboard().upToFirstOccurrenceOf ("\n", false, false));
        else return false;   // Cmd+S and the like stay the app's
        return true;
    }
    if (code == juce::KeyPress::backspaceKey) { if (selAll) { edit.clear(); caret = 0; selAll = false; } else if (caret > 0) { edit = edit.substring (0, caret - 1) + edit.substring (caret); --caret; } }
    else if (code == juce::KeyPress::deleteKey) { if (selAll) { edit.clear(); caret = 0; selAll = false; } else edit = edit.substring (0, caret) + edit.substring (caret + 1); }
    else if (code == juce::KeyPress::leftKey) { if (selAll) caret = 0; else caret = juce::jmax (0, caret - 1); selAll = false; }
    else if (code == juce::KeyPress::rightKey) { if (selAll) caret = edit.length(); else caret = juce::jmin (edit.length(), caret + 1); selAll = false; }
    else if (code == juce::KeyPress::homeKey) { caret = 0; selAll = false; }
    else if (code == juce::KeyPress::endKey) { caret = edit.length(); selAll = false; }
    else if (const auto ch = k.getTextCharacter(); ch >= 32 && ch != 127) insert (juce::String::charToString (ch));
    return true;   // while a field is typed into, every key is its own (Space doesn't start the song)
}

void Ui::modal()
{
    s.dots (0, 0, s.W, s.H, c.bg);
    modalFrom = regs.size();
    auto& r = region ("modal", 0, 0, s.W, s.H);
    r.wheel = [] (float, const juce::ModifierKeys&) {};
}

void Ui::menu (std::vector<MenuItem> items, int x, int y, int minW, int anchorH)
{
    popup.items = std::move (items); popup.x = x; popup.y = y; popup.minW = minW; popup.anchorH = anchorH; popup.top = 0; popup.hi = -1; popup.open = ! popup.items.empty();
}

void Ui::drawMenu()
{
    modalFrom = regs.size();
    region ("menu-away", 0, 0, s.W, s.H);
    const size_t awayAt = regs.size() - 1;
    int wide = 0; bool signs = false;
    for (const auto& it : popup.items) { wide = juce::jmax (wide, textWidth (it.label)); signs = signs || it.icon != nullptr || it.on; }
    auto rowH = [] (const MenuItem& it) { return it.label.isEmpty() ? 6 : 12; };
    int all = 0; for (const auto& it : popup.items) all += rowH (it);
    const int w = juce::jmin (s.W - 6, juce::jmax (popup.minW, 6 + (signs ? 15 : 0) + wide + 12)), room = s.H - 6, h = juce::jmin (room, all + 6);
    const int x = juce::jlimit (3, juce::jmax (3, s.W - 3 - w), popup.x);
    int y = popup.y;
    if (y + h > s.H - 3) y = popup.y - popup.anchorH - h >= 3 ? popup.y - popup.anchorH - h : juce::jmax (3, s.H - 3 - h);
    s.block (x, y, w, h, c.well, 1); s.frame (x, y, w, h, c.dim, 1);
    const int n = (int) popup.items.size();
    int maxTop = 0; { int hh = 0; for (int i = n; --i >= 0;) { hh += rowH (popup.items[(size_t) i]); if (hh > h - 6) { maxTop = i + 1; break; } } }
    popup.top = juce::jlimit (0, maxTop, popup.top);
    const std::function<void (float, const juce::ModifierKeys&)> wheel = [this] (float dy, const juce::ModifierKeys&) { popup.top += dy < 0 ? 2 : -2; };
    s.clip (x + 1, y + 3, w - 2, h - 6);
    int ry = y + 3;
    for (int i = popup.top; i < n && ry < y + h - 3; ++i)
    {
        const auto& it = popup.items[(size_t) i];
        if (it.label.isEmpty()) { s.hline (x + 3, ry + 2, w - 6, c.line); ry += 6; continue; }
        const auto rid = "menu:" + it.label.toStdString();
        const bool over = ! it.off && (hot (rid) || popup.hi == i);
        if (over) s.fill (x + 1, ry, w - 2, 12, c.sel);
        const Px col = it.off ? c.line : over ? c.on : c.ink;
        if (it.icon != nullptr) icon (it.icon, x + 6, ry + 1, col); else if (it.on) icon ("check", x + 6, ry + 1, col);
        tx (x + 6 + (signs ? 15 : 0), ry, fit (it.label, (w - 12 - (signs ? 15 : 0)) / 6), col);
        auto& r = region (rid, x + 1, ry, w - 2, 12);
        r.tip = it.tip; r.on = it.on;
        r.wheel = wheel;
        if (! it.off) r.click = [this, f = it.act] { popup.open = false; if (f) f(); };
        ry += 12;
    }
    s.unclip();
    if (maxTop > 0) { if (popup.top > 0) icon ("chevup", x + w - 12, y + 1, c.dim); if (popup.top < maxTop) icon ("chevdown", x + w - 12, y + h - 9, c.dim); }
    auto& away = regs[awayAt];
    away.down = [this] (const Pointer&, const juce::ModifierKeys&) { popup.open = false; };
    away.wheel = wheel;
}

int Ui::choice (const std::string& id, int x, int y, int w, const juce::StringArray& items, int current, std::function<void (int)> set, const juce::String& tipText, bool off)
{
    const bool over = ! off && hot (id), down = ! off && held (id);
    if (down) s.block (x, y, w, 18, c.hi, 1);
    else { s.block (x, y, w, 18, c.well, 1); s.frame (x, y, w, 18, off ? c.faint : over ? c.ink : c.line, 1); }
    const Px col = off ? c.line : down ? c.black : over ? c.hi : c.ink;
    tx (x + 6, y + 3, fit (juce::isPositiveAndBelow (current, items.size()) ? items[current] : juce::String ("-"), (w - 6 - 15) / 6), col);
    icon ("chevdown", x + w - 13, y + 4, off ? c.line : down ? c.black : c.dim);
    auto& r = region (id, x, y, w, 18);
    r.tip = tipText;
    if (! off)
        r.click = [this, items, current, set, x, y, w]
        {
            std::vector<MenuItem> list;
            for (int i = 0; i < items.size(); ++i) { MenuItem m; m.label = items[i]; m.on = i == current; m.act = [set, i] { if (set) set (i); }; list.push_back (m); }
            menu (std::move (list), x, y + 18, w, 18);
        };
    return w;
}

bool Ui::bar (const std::string& id, int x, int y, int w, bool current, std::function<void()> act, const juce::String& tipText)
{
    const bool over = hot (id);
    if (current) s.block (x, y, w, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (x, y, w, 12, c.faint, 1);
    auto& r = region (id, x, y, w, 12);
    r.click = std::move (act); r.tip = tipText; r.on = current;
    return current;
}

}
