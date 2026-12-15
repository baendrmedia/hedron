#pragma once

// The stage view's Pen: what lies over its picture is drawn by the tube (Visualizer::drawOver), in the view's points
// turned into the tube's pixels. (Visualizer.cpp and Visualizer3D.cpp)

#include "Visualizer.h"

namespace sl::ui
{

using sl::tube::Px;

/** From the view's points to the tube's pixels, and the few shapes the handles need. */
struct Visualizer::Pen
{
    sl::tube::Ui& u;
    int x, y, w, h;     // the view on the tube, in tube pixels
    float k;            // points a tube pixel

    juce::Point<float> at (juce::Point<float> p) const { return { (float) x + p.x / k, (float) y + p.y / k }; }
    void line (juce::Point<float> a, juce::Point<float> b, Px c, bool thick = false)
    {
        const auto p = at (a), q = at (b);
        u.s.lineFine (p.x, p.y, q.x, q.y, c);
        if (! thick) return;
        // a second line beside it (Plain: about twice as thick; the CRT look: two pixels where the slant allows)
        const auto d = q - p;
        const float l = std::sqrt (d.x * d.x + d.y * d.y);
        if (l < 0.5f) return;
        const juce::Point<float> n (-d.y / l * 0.6f, d.x / l * 0.6f);
        u.s.lineFine (p.x + n.x, p.y + n.y, q.x + n.x, q.y + n.y, c);
    }
    void dashed (juce::Point<float> a, juce::Point<float> b, Px c)
    {
        const auto p = at (a), q = at (b);
        const float l = p.getDistanceFrom (q);
        for (float t = 0.0f; t < l; t += 7.0f)
        {
            const auto s0 = p + (q - p) * (t / l), s1 = p + (q - p) * (juce::jmin (l, t + 4.0f) / l);
            u.s.lineFine (s0.x, s0.y, s1.x, s1.y, c);
        }
    }
    /** An arrow from a to b, its head at b. */
    void arrow (juce::Point<float> a, juce::Point<float> b, Px c, bool thick)
    {
        line (a, b, c, thick);
        const float l = a.getDistanceFrom (b);
        if (l < 1.0f) return;
        const auto d = (b - a) / l;
        const juce::Point<float> n (-d.y, d.x);
        const float len = 7.0f * k, half = 3.5f * k;   // (the head in tube pixels, so it reads in both themes)
        line (b, b - d * len + n * half, c, thick);
        line (b, b - d * len - n * half, c, thick);
    }
    void disc (juce::Point<float> p, float radiusPoints, Px c) { const auto q = at (p); u.s.disc (q.x, q.y, radiusPoints / k, c); }
    void ring (juce::Point<float> p, float radiusPoints, Px c) { const auto q = at (p); u.s.ring (q.x, q.y, radiusPoints / k, c); }
    /** Text centred on x (tube pixels), its top at y, cut to so many letters; not where another name is already
        (unless `always`: a picked light's). */
    void textAt (float cx, float top, const juce::String& t, Px c, int chars = 22, bool always = false)
    {
        const auto shown = sl::tube::Ui::fit (t, chars);
        const juce::Rectangle<int> r (juce::roundToInt (cx) - sl::tube::textWidth (shown) / 2, juce::roundToInt (top), sl::tube::textWidth (shown), 12);
        if (! always && std::any_of (taken.begin(), taken.end(), [&r] (const juce::Rectangle<int>& q) { return q.expanded (2, 0).intersects (r); })) return;
        taken.push_back (r);
        u.tx (r.getX(), r.getY(), shown, c);
    }
    std::vector<juce::Rectangle<int>> taken;   // where names are already written
    /** Lines of words (a new line at each \n), cut to the width; returns the height. */
    int words (int left, int top, int width, const juce::String& t, Px c, bool draw = true)
    {
        int used = 0;
        for (const auto& part : juce::StringArray::fromLines (t)) used += u.wrap (left, top + used, width, part, c, draw);
        return used;
    }
    Px real (juce::Colour c) const { return u.c.real (c); }
};

/** a, so much of the way to b. */
inline Px mixPx (Px a, Px b, float t)
{
    auto ch = [t] (Px p, Px q, int shift) { return (int) std::round ((float) ((p >> shift) & 255) * (1.0f - t) + (float) ((q >> shift) & 255) * t); };
    return sl::tube::rgb (ch (a, b, 16), ch (a, b, 8), ch (a, b, 0));
}


} // namespace sl::ui
