#include "TubePlain.h"
#include "UiCommon.h"

#include <unordered_map>

namespace sl::tube
{

bool plainLook() { return sl::ui::isPlain(); }

juce::Font plainFont (int h, float k, bool bold)
{
    return juce::Font (juce::FontOptions (bold ? sl::ui::fonts::plainBoldFace() : sl::ui::fonts::plainFace()).withHeight ((float) h * k * 0.97f).withFeatureEnabled ("tnum"));
}

int textWidth (const juce::String& t, int h, bool bold)
{
    if (! plainLook()) return t.length() * (h / 2);
    if (t.isEmpty()) return 0;
    // measured once for every text there is, in the small type (the others are it, larger)
    static std::unordered_map<juce::String, float> both[2];
    auto& known = both[bold ? 1 : 0];
    const auto it = known.find (t);
    float w = 0.0f;
    if (it != known.end()) w = it->second;
    else
    {
        if (known.size() > 6000) known.clear();
        static const juce::Font faces[2] = { plainFont (12, 8.0f), plainFont (12, 8.0f, true) };
        const auto& f = faces[bold ? 1 : 0];
        // (spaces at the ends count: a text is often put together from pieces)
        const auto bare = t.trim();
        const float ends = (float) (t.length() - bare.length()) * 3.0f;
        w = ends + (bare.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth (f, bare) / 8.0f);
        known[t] = w;
    }
    return (int) std::ceil (w * (float) h / 12.0f - 0.02f);
}

//==============================================================================
// the signs, drawn in a box of 24 x 24

namespace
{
struct Sign { const char* lines; const char* solid; };

const std::map<juce::String, Sign>& signs()
{
    static const std::map<juce::String, Sign> m {
        { "play",     { "", "M7 4.5 L19.5 12 L7 19.5 Z" } },
        { "stop",     { "", "M6 6 H18 V18 H6 Z" } },
        { "prevsong", { "M5.5 5 V19", "M19 5 L8.5 12 L19 19 Z" } },
        { "nextsong", { "M18.5 5 V19", "M5 5 L15.5 12 L5 19 Z" } },
        { "left",     { "M20 12 H4.5 M11 5.5 L4.5 12 L11 18.5", "" } },
        { "right",    { "M4 12 H19.5 M13 5.5 L19.5 12 L13 18.5", "" } },
        { "up",       { "M12 20 V4.5 M5.5 11 L12 4.5 L18.5 11", "" } },
        { "down",     { "M12 4 V19.5 M5.5 13 L12 19.5 L18.5 13", "" } },
        { "save",     { "M5 3.5 H16 L20.5 8 V19 C20.5 19.8 19.8 20.5 19 20.5 H5 C4.2 20.5 3.5 19.8 3.5 19 V5 C3.5 4.2 4.2 3.5 5 3.5 Z M7.5 20.5 V14 H16.5 V20.5 M8 3.5 V8 H14", "" } },
        { "undo",     { "M8.5 14 L3.5 9 L8.5 4 M3.5 9 H14 C17.3 9 20 11.5 20 14.7 C20 18 17.3 20.5 14 20.5 H11", "" } },
        { "redo",     { "M15.5 14 L20.5 9 L15.5 4 M20.5 9 H10 C6.7 9 4 11.5 4 14.7 C4 18 6.7 20.5 10 20.5 H13", "" } },
        { "plus",     { "M12 5 V19 M5 12 H19", "" } },
        { "minus",    { "M5 12 H19", "" } },
        { "pencil",   { "M16.5 3.5 L20.5 7.5 L8 20 L3 21 L4 16 Z M13.5 6.5 L17.5 10.5", "" } },
        { "fullout",  { "M4 9 V4 H9 M15 4 H20 V9 M20 15 V20 H15 M9 20 H4 V15", "" } },
        { "fullin",   { "M9 4 V9 H4 M15 4 V9 H20 M20 15 H15 V20 M9 20 V15 H4", "" } },
        { "screen",   { "M3 4.5 H21 V16 H3 Z M12 16 V20 M7.5 20 H16.5", "" } },
        { "blackout", { "M4 4 H20 V20 H4 Z M8.5 8.5 L15.5 15.5 M15.5 8.5 L8.5 15.5", "" } },
        { "check",    { "M4 12.5 L9.5 18 L20 6.5", "" } },
        { "folder",   { "M3 6.5 C3 5.7 3.6 5 4.5 5 H9 L11.5 8 H19.5 C20.4 8 21 8.7 21 9.5 V17.5 C21 18.4 20.4 19 19.5 19 H4.5 C3.6 19 3 18.4 3 17.5 Z", "" } },
        { "pin",      { "M12 18 C8 13.5 6 11 6 8.5 C6 5.2 8.7 2.8 12 2.8 C15.3 2.8 18 5.2 18 8.5 C18 11 16 13.5 12 18 Z M5 21 H19", "M12 6.5 C13.2 6.5 14 7.4 14 8.5 C14 9.6 13.2 10.5 12 10.5 C10.8 10.5 10 9.6 10 8.5 C10 7.4 10.8 6.5 12 6.5 Z" } },
        { "mute",     { "M15.5 8.5 C17 10.5 17 13.5 15.5 15.5 M18.5 5.5 C21.5 9.3 21.5 14.7 18.5 18.5", "M11.5 4.5 L6.5 8.8 H3 V15.2 H6.5 L11.5 19.5 Z" } },
        { "link",     { "M10 14 C8.6 12.6 8.6 10.6 10 9.2 L14.2 5 C15.6 3.6 17.8 3.6 19.2 5 C20.6 6.4 20.6 8.6 19.2 10 L17 12.2 M14 10 C15.4 11.4 15.4 13.4 14 14.8 L9.8 19 C8.4 20.4 6.2 20.4 4.8 19 C3.4 17.6 3.4 15.4 4.8 14 L7 11.8", "" } },
        { "rec",      { "", "M12 5 C15.9 5 19 8.1 19 12 C19 15.9 15.9 19 12 19 C8.1 19 5 15.9 5 12 C5 8.1 8.1 5 12 5 Z" } },
        { "flag",     { "M5 3 V21", "M5 4 H19 L16 8.5 L19 13 H5 Z" } },
        { "note",     { "M9 18 V5 L19 3.5 V16", "M6.5 15.5 C8.2 15.5 9.5 16.6 9.5 18 C9.5 19.4 8.2 20.5 6.5 20.5 C4.8 20.5 3.5 19.4 3.5 18 C3.5 16.6 4.8 15.5 6.5 15.5 Z M16.5 13.5 C18.2 13.5 19.5 14.6 19.5 16 C19.5 17.4 18.2 18.5 16.5 18.5 C14.8 18.5 13.5 17.4 13.5 16 C13.5 14.6 14.8 13.5 16.5 13.5 Z" } },
        { "grid",     { "M4 4 H20 V20 H4 Z M12 4 V20 M4 12 H20", "" } },
        { "follow",   { "M2.5 12 H14.5 M9.5 6.5 L15 12 L9.5 17.5 M20 4 V20", "" } },
        { "pointer",  { "M14 14 L18.5 20.5", "M5 2.5 L19 13 L12.2 13.8 L8 19.5 Z" } },
        { "paint",    { "M4 4 H20 V11 H4 Z M12 11 V14", "M10 14 H14 V21 H10 Z" } },
        { "erase",    { "M13.5 4 L20 10.5 L11 19.5 H7.5 L3.5 15.5 Z M8.5 9 L15 15.5 M6 20 H20", "" } },
        { "eye",      { "M2 12 C4.5 7.5 8 5.5 12 5.5 C16 5.5 19.5 7.5 22 12 C19.5 16.5 16 18.5 12 18.5 C8 18.5 4.5 16.5 2 12 Z", "M12 9 C13.7 9 15 10.3 15 12 C15 13.7 13.7 15 12 15 C10.3 15 9 13.7 9 12 C9 10.3 10.3 9 12 9 Z" } },
        { "mixer",    { "M5 3 V21 M12 3 V21 M19 3 V21", "M2.5 13.5 H7.5 V17 H2.5 Z M9.5 5.5 H14.5 V9 H9.5 Z M16.5 10.5 H21.5 V14 H16.5 Z" } },
        { "sel",      { "M4 8 V4 H8 M11 4 H13 M16 4 H20 V8 M20 11 V13 M20 16 V20 H16 M13 20 H11 M8 20 H4 V16 M4 13 V11", "" } },
        { "close",    { "M5.5 5.5 L18.5 18.5 M18.5 5.5 L5.5 18.5", "" } },
        { "chevdown", { "M5.5 9 L12 15.5 L18.5 9", "" } },
        { "chevup",   { "M5.5 15 L12 8.5 L18.5 15", "" } },
        { "trash",    { "M3.5 6 H20.5 M9 6 V3.5 H15 V6 M5.5 6 L6.5 20.5 H17.5 L18.5 6 M10 10.5 V16.5 M14 10.5 V16.5", "" } },
        { "paste",    { "M8.5 4.5 H4.5 V21 H19.5 V4.5 H15.5 M8 12 H16 M8 16 H16", "M8.5 2.5 H15.5 V7 H8.5 Z" } },
        { "copy",     { "M9 9 H20.5 V20.5 H9 Z M15 9 V3.5 H3.5 V15 H9", "" } },
        { "open",     { "M3 19 V6.5 C3 5.7 3.6 5 4.5 5 H8.5 L11 8 H18 V11 M3 19 L6.5 11 H22 L18.5 19 Z", "" } },
        { "window",   { "M3 4.5 H21 V19.5 H3 Z", "M3 4.5 H21 V9 H3 Z" } },
        { "help",     { "M8 8.5 C8 6 9.7 4.2 12 4.2 C14.4 4.2 16.2 5.8 16.2 8 C16.2 11 12 11.5 12 15", "M12 18 C12.9 18 13.6 18.7 13.6 19.6 C13.6 20.5 12.9 21.2 12 21.2 C11.1 21.2 10.4 20.5 10.4 19.6 C10.4 18.7 11.1 18 12 18 Z" } },
        { "bulb",     { "M9 16 C9 14 5.8 12.6 5.8 8.8 C5.8 5.4 8.6 2.8 12 2.8 C15.4 2.8 18.2 5.4 18.2 8.8 C18.2 12.6 15 14 15 16 Z M9.5 18.8 H14.5 M10.5 21.3 H13.5", "" } },
        { "clock",    { "M12 3.5 C16.7 3.5 20.5 7.3 20.5 12 C20.5 16.7 16.7 20.5 12 20.5 C7.3 20.5 3.5 16.7 3.5 12 C3.5 7.3 7.3 3.5 12 3.5 Z M12 7 V12 L15.5 14", "" } },
        { "warn",     { "M12 3.5 L22 20.5 H2 Z M12 9.5 V14.5", "M12 16.2 C12.7 16.2 13.2 16.7 13.2 17.4 C13.2 18.1 12.7 18.6 12 18.6 C11.3 18.6 10.8 18.1 10.8 17.4 C10.8 16.7 11.3 16.2 12 16.2 Z" } },
        { "search",   { "M10.5 4 C14.1 4 17 6.9 17 10.5 C17 14.1 14.1 17 10.5 17 C6.9 17 4 14.1 4 10.5 C4 6.9 6.9 4 10.5 4 Z M15.2 15.2 L20.5 20.5", "" } },
        { "theme",    { "M12 3.5 C16.7 3.5 20.5 7.3 20.5 12 C20.5 16.7 16.7 20.5 12 20.5 C7.3 20.5 3.5 16.7 3.5 12 C3.5 7.3 7.3 3.5 12 3.5 Z", "M12 3.5 C7.3 3.5 3.5 7.3 3.5 12 C3.5 16.7 7.3 20.5 12 20.5 Z" } },
        { "stage",    { "M2.5 4 H21.5 V20 H2.5 Z M7.5 8.5 H16.5 V15.5 H7.5 Z", "" } },
        { "lamp",     { "M12 7 C14.8 7 17 9.2 17 12 C17 14.8 14.8 17 12 17 C9.2 17 7 14.8 7 12 C7 9.2 9.2 7 12 7 Z", "" } },
        { "lampon",   { "", "M12 6 C15.3 6 18 8.7 18 12 C18 15.3 15.3 18 12 18 C8.7 18 6 15.3 6 12 C6 8.7 8.7 6 12 6 Z" } },
        { "fxnone",   { "M3 12 H21", "" } },
        { "fxsine",   { "M2.5 12 C4.5 5 8.5 4 12 12 C15.5 20 19.5 19 21.5 12", "" } },
        { "fxtri",    { "M2.5 16 L9 7 L16 17 L21.5 8", "" } },
        { "fxsaw",    { "M2.5 17 L11.5 7 V17 L20.5 7 V17", "" } },
        { "fxsquare", { "M2.5 17 H6 V7 H13 V17 H18 V7 H21.5", "" } },
        { "fxpulse",  { "M2.5 17 H9.5 V6 H13.5 V17 H21.5", "" } },
        { "fxrandom", { "M2.5 16 H6 M7.5 8 H11 M12.5 13 H16 M17.5 6 H21", "" } },
    };
    return m;
}

/** The gear: eight teeth round a ring. */
juce::Path gear()
{
    juce::Path p;
    for (int i = 0; i < 32; ++i)
    {
        const int at = i % 4;
        const float r = at < 2 ? 10.0f : 7.2f, a = juce::MathConstants<float>::twoPi * ((float) (i / 4) + (at == 0 ? -0.2f : at == 1 ? 0.2f : at == 2 ? 0.3f : 0.7f)) / 8.0f;
        const juce::Point<float> q (12.0f + r * std::sin (a), 12.0f - r * std::cos (a));
        if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
    }
    p.closeSubPath();
    p.addEllipse (8.8f, 8.8f, 6.4f, 6.4f);
    return p;
}

struct SignPaths { juce::Path lines, solid; };
const SignPaths& signPaths (const juce::String& name)
{
    static std::map<juce::String, SignPaths> made;
    if (const auto it = made.find (name); it != made.end()) return it->second;
    SignPaths p;
    if (name == "gear") p.lines = gear();
    else if (const auto it = signs().find (name); it != signs().end())
    {
        if (*it->second.lines != 0) p.lines = juce::Drawable::parseSVGPath (it->second.lines);
        if (*it->second.solid != 0) p.solid = juce::Drawable::parseSVGPath (it->second.solid);
    }
    // in the middle of its box, whatever its outline (a triangle pointing right looks centred a little further right)
    if (! p.lines.isEmpty() || ! p.solid.isEmpty())
    {
        auto all = p.lines;   // (as one path: a lone upright line's own bounds count as empty)
        all.addPath (p.solid);
        const auto r = all.getBounds();
        const auto to = juce::AffineTransform::translation (12.0f - r.getCentreX() + (name == "play" ? 0.8f : 0.0f), 12.0f - r.getCentreY());
        p.lines.applyTransform (to); p.solid.applyTransform (to);
    }
    return made[name] = std::move (p);
}

/** A text as glyphs, laid out once (the same words are painted again and again). */
const juce::GlyphArrangement& glyphs (const juce::String& t, int h, float k, bool bold)
{
    static std::unordered_map<juce::String, juce::GlyphArrangement> known;
    const auto key = juce::String (h) + (bold ? "b/" : "/") + juce::String (juce::roundToInt (k * 256.0f)) + "/" + t;
    if (const auto it = known.find (key); it != known.end()) return it->second;
    if (known.size() > 3000) known.clear();
    juce::GlyphArrangement g;
    g.addLineOfText (plainFont (h, k, bold), t, 0.0f, 0.0f);
    return known[key] = std::move (g);
}
}

//==============================================================================
namespace plain
{

static juce::uint64 hashOf (const Screen::Cmd& m)
{
    juce::uint64 h = 1469598103934665603ull;
    auto add = [&h] (juce::uint64 v) { h = (h ^ v) * 1099511628211ull; h ^= h >> 29; };
    add ((juce::uint64) m.type | ((juce::uint64) m.a << 8) | ((juce::uint64) m.c << 16)); add (m.c2);
    add ((juce::uint64) (juce::uint32) m.x | ((juce::uint64) (juce::uint32) m.y << 32)); add ((juce::uint64) (juce::uint32) m.w | ((juce::uint64) (juce::uint32) m.h << 32));
    add ((juce::uint64) (juce::uint32) m.clip.getX() | ((juce::uint64) (juce::uint32) m.clip.getY() << 32)); add ((juce::uint64) (juce::uint32) m.clip.getWidth() | ((juce::uint64) (juce::uint32) m.clip.getHeight() << 32));
    if (m.t.isNotEmpty()) add ((juce::uint64) m.t.hashCode64());
    if (m.image != nullptr) add ((juce::uint64) (juce::pointer_sized_uint) m.image.get());
    if (m.levels != nullptr) for (float v : *m.levels) add ((juce::uint64) juce::roundToInt (v * 2000.0f));
    return h;
}

static juce::Rectangle<int> boxOf (const Screen::Cmd& m, float k)
{
    if (m.type == Screen::Cmd::Disc || m.type == Screen::Cmd::Ring)
        return (juce::Rectangle<float> ((float) m.x, (float) m.y, (float) m.w, (float) m.h) / 16.0f).expanded (1.5f).operator* (k).getSmallestIntegerContainer();
    if (m.type == Screen::Cmd::Line && m.a == 1)
        return (juce::Rectangle<float>::leftTopRightBottom ((float) juce::jmin (m.x, m.w), (float) juce::jmin (m.y, m.h), (float) juce::jmax (m.x, m.w), (float) juce::jmax (m.y, m.h)) / 16.0f).expanded (2.0f).operator* (k).getSmallestIntegerContainer();
    auto r = m.type == Screen::Cmd::Line ? juce::Rectangle<int>::leftTopRightBottom (juce::jmin (m.x, m.w), juce::jmin (m.y, m.h), juce::jmax (m.x, m.w) + 1, juce::jmax (m.y, m.h) + 1)
                                         : juce::Rectangle<int> (m.x, m.y, m.w, m.h);
    // (letters and round ends reach out of their boxes a little)
    return (r.expanded (m.type == Screen::Cmd::Text ? 3 : 2).getIntersection (m.clip.expanded (1)).toFloat() * k).getSmallestIntegerContainer();
}

juce::RectangleList<int> changes (std::vector<Screen::Cmd>& now, const std::vector<Screen::Cmd>& before, float k)
{
    for (auto& m : now) m.hash = hashOf (m);
    // what is the same at the start and at the end doesn't count; of the rest, what is in one and not in the other
    size_t a = 0, b1 = now.size(), b2 = before.size();
    while (a < b1 && a < b2 && now[a].hash == before[a].hash) ++a;
    while (b1 > a && b2 > a && now[b1 - 1].hash == before[b2 - 1].hash) { --b1; --b2; }
    juce::RectangleList<int> out;
    if (a == b1 && a == b2) return out;
    std::unordered_map<juce::uint64, int> count;
    for (size_t i = a; i < b2; ++i) ++count[before[i].hash];
    for (size_t i = a; i < b1; ++i) { auto& n = count[now[i].hash]; if (n > 0) --n; else { n = 0; out.add (boxOf (now[i], k)); } }
    for (size_t i = a; i < b2; ++i) if (auto& n = count[before[i].hash]; n > 0) { --n; out.add (boxOf (before[i], k)); }
    if (out.isEmpty())   // the same things in another order
        for (size_t i = a; i < b1; ++i) out.add (boxOf (now[i], k));
    if (out.getNumRectangles() > 40) return juce::RectangleList<int> (out.getBounds());
    return out;
}

void paint (juce::Graphics& g, const std::vector<Screen::Cmd>& cmds, const Palette& c, float k)
{
    using Cmd = Screen::Cmd;
    const float ds = juce::jmax (0.5f, g.getInternalContext().getPhysicalPixelScaleFactor()), px = 1.0f / ds;
    auto snap = [ds, px] (float v) { return (float) juce::roundToInt (v * ds) * px; };
    auto box = [&] (float x, float y, float w, float h) { const float x0 = snap (x * k), y0 = snap (y * k); return juce::Rectangle<float> (x0, y0, juce::jmax (px, snap ((x + w) * k) - x0), juce::jmax (px, snap ((y + h) * k) - y0)); };
    const float hair = juce::jmax (px, snap (1.0f));   // a line's thickness: a point
    auto radius = [] (int corner) { return corner >= 4 ? 8.0f : corner >= 1 ? 5.0f : 2.0f; };
    auto across = [&] (const Cmd& m, float thick) { const float y = snap (((float) m.y + (float) m.h * 0.5f) * k - thick * 0.5f); const auto r = box ((float) m.x, (float) m.y, (float) m.w, (float) m.h); return r.withY (y).withHeight (thick); };
    auto upright = [&] (const Cmd& m, float thick) { const float x = snap (((float) m.x + (float) m.w * 0.5f) * k - thick * 0.5f); const auto r = box ((float) m.x, (float) m.y, (float) m.w, (float) m.h); return r.withX (x).withWidth (thick); };

    const auto shown = g.getClipBounds();
    juce::Rectangle<int> clipNow;
    bool clipped = false, skip = false;
    for (const auto& m : cmds)
    {
        if (! clipped || m.clip != clipNow)
        {
            if (clipped) g.restoreState();
            g.saveState(); clipped = true; clipNow = m.clip;
            const auto r = box ((float) m.clip.getX(), (float) m.clip.getY(), (float) m.clip.getWidth(), (float) m.clip.getHeight()).getSmallestIntegerContainer();
            skip = ! r.intersects (shown) || ! g.reduceClipRegion (r);
        }
        if (skip || ! g.clipRegionIntersects (boxOf (m, k))) continue;
        const auto r = box ((float) m.x, (float) m.y, (float) m.w, (float) m.h);
        const juce::Colour col (m.c);
        g.setColour (col);
        switch (m.type)
        {
            case Cmd::Fill:
                if (m.c == c.bg && m.h == 1) g.fillRect (r.expanded (0.0f, 1.5f));        // a gap in a frame, for its title
                else if (m.h == 1 && m.w == 1) g.fillEllipse (r);
                else if (m.h == 1) g.fillRect (across (m, hair));
                else if (m.w == 1) g.fillRect (upright (m, hair));
                else if (m.w >= 60 && m.h >= 60) g.fillRect (r);
                else g.fillRoundedRectangle (r, juce::jmin (2.5f, juce::jmin (r.getWidth(), r.getHeight()) * 0.5f));
                break;
            case Cmd::Dots:
                if (m.h <= 2 && m.w > 2)      { g.setColour (col.withMultipliedAlpha (0.75f)); const auto q = across (m, m.h == 1 ? hair : 3.0f); if (m.h == 1) g.fillRect (q); else g.fillRoundedRectangle (q, 1.5f); }
                else if (m.w <= 2 && m.h > 2) { g.setColour (col.withMultipliedAlpha (0.75f)); const auto q = upright (m, m.w == 1 ? hair : 3.0f); if (m.w == 1) g.fillRect (q); else g.fillRoundedRectangle (q, 1.5f); }
                else                          { g.setColour (col.withMultipliedAlpha (m.c == c.bg ? 0.66f : 0.5f)); g.fillRect (r); }
                break;
            case Cmd::Pat:   g.setColour (col.withMultipliedAlpha ((float) m.a / 16.0f)); g.fillRect (r); break;
            case Cmd::Block: g.fillRoundedRectangle (r, juce::jmin (radius (m.a), juce::jmin (r.getWidth(), r.getHeight()) * 0.5f)); break;
            case Cmd::Frame:
            {
                const float thick = m.a & 64 ? snap (2.5f) : hair;
                const auto q = r.reduced (thick * 0.5f);
                const float rad = juce::jmin (radius (m.a & 63), juce::jmin (q.getWidth(), q.getHeight()) * 0.5f);
                if (m.a & 128)
                {
                    juce::Path p, d; p.addRoundedRectangle (q, rad);
                    const float dash[] = { 5.0f, 4.0f };
                    juce::PathStrokeType (hair).createDashedStroke (d, p, dash, 2);
                    g.fillPath (d);
                }
                else g.drawRoundedRectangle (q, rad, thick);
                break;
            }
            case Cmd::Line:
                if (m.a == 1) { const float q = k / 16.0f; g.drawLine ((float) m.x * q, (float) m.y * q, (float) m.w * q, (float) m.h * q, 1.4f); }
                else g.drawLine (((float) m.x + 0.5f) * k, ((float) m.y + 0.5f) * k, ((float) m.w + 0.5f) * k, ((float) m.h + 0.5f) * k, 1.4f);
                break;
            case Cmd::Tri:
            {
                const auto q = juce::Rectangle<float> ((float) m.x * k, (float) m.y * k, (float) m.w * k, (float) m.h * k);
                juce::Path p;
                if (m.a == 0) p.addTriangle (q.getX(), q.getY(), q.getRight(), q.getCentreY(), q.getX(), q.getBottom());
                else if (m.a == 1) p.addTriangle (q.getRight(), q.getY(), q.getX(), q.getCentreY(), q.getRight(), q.getBottom());
                else if (m.a == 2) p.addTriangle (q.getX(), q.getBottom(), q.getCentreX(), q.getY(), q.getRight(), q.getBottom());
                else p.addTriangle (q.getX(), q.getY(), q.getCentreX(), q.getBottom(), q.getRight(), q.getY());
                g.fillPath (p);
                g.strokePath (p, juce::PathStrokeType (juce::jmin (2.0f, q.getWidth() * 0.12f), juce::PathStrokeType::curved));
                break;
            }
            case Cmd::Icon:
            {
                // (its 9 x 9 and a little more: lines are thinner than blocks, so the sign can be larger)
                const float side = 10.5f * (float) m.a * k, scale = side / 24.0f;
                // a sign of 9 pixels can't be in the middle of a button of 18: on the pixel grid it is half a pixel too far
                // up and left, and here it doesn't have to be
                const float half = 4.5f * (float) m.a + (m.a % 2 == 1 ? 0.5f : 0.0f);
                const auto at = juce::AffineTransform::scale (scale).translated (((float) m.x + half) * k - side * 0.5f, ((float) m.y + half) * k - side * 0.5f);
                const auto& p = signPaths (m.t);
                if (! p.solid.isEmpty()) g.fillPath (p.solid, at);
                if (! p.lines.isEmpty()) g.strokePath (p.lines, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), at);
                break;
            }
            case Cmd::Wave:
            {
                const float mid = r.getCentreY(), half = r.getHeight() * 0.5f, step = r.getWidth() / (float) juce::jmax ((size_t) 1, m.levels->size());
                juce::Path p;
                g.setColour (juce::Colour (m.c2)); g.fillRect (r.withY (snap (mid)).withHeight (hair));
                g.setColour (col);
                const auto n = (int) m.levels->size();
                auto reach = [&] (int i) { const float v = (*m.levels)[(size_t) i]; return v <= 0.002f ? 0.0f : juce::jmax (0.5f, std::sqrt (juce::jmin (1.0f, v)) * half); };   // (square root: quiet passages still show)
                p.startNewSubPath (r.getX(), mid);
                for (int i = 0; i < n; ++i) p.lineTo (r.getX() + ((float) i + 0.5f) * step, mid - reach (i));
                p.lineTo (r.getRight(), mid);
                for (int i = n; --i >= 0;) p.lineTo (r.getX() + ((float) i + 0.5f) * step, mid + reach (i));
                p.closeSubPath();
                g.fillPath (p);
                break;
            }
            case Cmd::Text:
            {
                const auto f = plainFont (m.h, k, m.a == 1);
                const float base = snap (((float) m.y + (float) m.h * 0.5f) * k - f.getHeight() * 0.5f + f.getAscent());
                glyphs (m.t, m.h, k, m.a == 1).draw (g, juce::AffineTransform::translation (snap ((float) m.x * k), base));
                break;
            }
            case Cmd::Picture:
            {
                // the stage view's picture is made as sharp as the screen: drawn pixel for pixel it needs no
                // smoothing, and the smoothing made it slow (a picture of the whole stage, every frame, took most of
                // the computer's time on a sharp screen); one of another size is smoothed as before
                const float px = g.getInternalContext().getPhysicalPixelScaleFactor();
                const bool exact = std::abs (r.getWidth() * px - (float) m.image->getWidth()) < 1.5f && std::abs (r.getHeight() * px - (float) m.image->getHeight()) < 1.5f;
                g.setOpacity (1.0f);
                if (exact) g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
                g.drawImage (*m.image, r);
                if (exact) g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
                break;
            }
            case Cmd::Disc: g.fillEllipse ((juce::Rectangle<float> ((float) m.x, (float) m.y, (float) m.w, (float) m.h) / 16.0f) * k); break;
            case Cmd::Ring: g.drawEllipse (((juce::Rectangle<float> ((float) m.x, (float) m.y, (float) m.w, (float) m.h) / 16.0f) * k).reduced (0.7f), 1.4f); break;
        }
    }
    if (clipped) g.restoreState();
}

}
}
