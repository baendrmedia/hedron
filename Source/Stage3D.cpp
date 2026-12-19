#include "Stage3D.h"
#include "BandFigures.h"
#include "LookPreview.h"

#include <algorithm>
#include <numeric>
#include <tuple>

namespace sl::stage3d
{

static constexpr float kFloorY = 0.86f, kMetresHigh = 4.0f;       // the front view's floor, and what its height stands for
static constexpr float kKitDepth = 0.27f;

Size stageSize (const VisualSettings& v) { return { v.stageWidth, v.stageWidth * 0.7f }; }
float xOf (float showX, Size s)  { return (showX - 0.5f) * s.width; }
float zOf (float depth, Size s)  { return (depth - 1.0f) * s.depth; }
float heightOf (float showY)     { return juce::jmax (0.0f, (kFloorY - showY) * kMetresHigh); }
float showYOf (float height)     { return juce::jlimit (0.0f, 1.0f, kFloorY - height / kMetresHigh); }

bool isHanging (const Fixture& f, const FixtureType&) { return ! f.onStand && heightOf (f.y) > 2.0f; }

float guessDepth (const Fixture& f, const FixtureType& t)
{
    if (f.behindDrums) return 0.14f;
    if (f.faceBand) return 1.25f;
    if (isHanging (f, t)) return 0.52f;
    return 0.36f;
}
float depthOf (const Fixture& f, const FixtureType& t) { return f.depth >= 0.0f ? f.depth : guessDepth (f, t); }

V3 placeOf (const Fixture& f, const FixtureType& t, Size s)
{
    float h = heightOf (f.y);
    if (f.faceBand && f.onStand) h = juce::jmax (h, 1.6f);
    if (t.shape == FixtureShape::MovingHead && ! f.onStand && h < 0.45f && std::cos (juce::degreesToRadians (f.aim)) < 0.0f) h = 0.0f;   // on the floor
    return { xOf (f.x, s), juce::jmax (t.shape == FixtureShape::MovingHead ? 0.0f : 0.12f, h), zOf (depthOf (f, t), s) };
}

/** The direction its body stands in, 0 = down, 180 = up, 90 = to the right, as in the front view. */
static V3 bodyAxis (const Fixture& f)
{
    const float a = juce::degreesToRadians (f.aim);
    return { std::sin (a), -std::cos (a), 0.0f };
}

static V3 fixedDirection (const Fixture& f, const FixtureType& t, Size s)
{
    const V3 place = placeOf (f, t, s);
    if (f.aimedAt)
        if (const V3 d = V3 { xOf (f.aimX, s), f.aimHeight, zOf (f.aimDepth, s) } - place; length (d) > 0.02f) return norm (d);
    const V3 base = bodyAxis (f);
    if (f.faceAudience) return norm ({ base.x * 0.5f, -0.10f, 1.0f });
    if (f.faceBand) return norm ({ base.x, 0.15f, -1.0f });
    if (f.behindDrums) return norm ({ base.x, base.y, 0.55f });       // up and over the drummer
    return norm ({ base.x, base.y, 0.25f });
}

static int channelValue (const Fixture& f, const FixtureType& t, const DmxFrame& frame, ChannelKind k)
{
    const int i = t.indexOfKind (k), ch = f.firstChannel() + i;
    return i < 0 ? -1 : juce::isPositiveAndBelow (ch, kChannels) ? (int) frame[(size_t) ch] : 0;
}

V3 headDirection (const Fixture& f, float panDeg, float tiltDeg)
{
    // tilt swings the beam away from the way it stands, pan turns that swing round (0 = to the audience)
    const float th = juce::degreesToRadians (tiltDeg), ph = juce::degreesToRadians (panDeg), aim = juce::degreesToRadians (f.aim);
    const V3 across { std::cos (aim), std::sin (aim), 0.0f }, front { 0.0f, 0.0f, 1.0f };
    return norm (bodyAxis (f) * std::cos (th) + (across * std::sin (ph) + front * std::cos (ph)) * std::sin (th));
}

/** A moving head's pose: where it points, and which way its head leans as pan turns it (the yoke's front). */
struct HeadPose { V3 dir, lean; bool moves = false; };
static HeadPose headPoseOf (const Fixture& f, const FixtureType& t, const DmxFrame& frame)
{
    HeadPose p;
    const int pan = channelValue (f, t, frame, ChannelKind::Pan), tilt = channelValue (f, t, frame, ChannelKind::Tilt);
    if (pan < 0 && tilt < 0) return p;
    // tilt swings the beam away from the way it stands, pan turns that swing round (0 = to the audience)
    const auto a = headAngles (f.cal, pan, tilt);
    const float ph = juce::degreesToRadians (a.pan), aim = juce::degreesToRadians (f.aim);
    const V3 across { std::cos (aim), std::sin (aim), 0.0f }, front { 0.0f, 0.0f, 1.0f };
    p.lean = across * std::sin (ph) + front * std::cos (ph);
    p.dir = headDirection (f, a.pan, a.tilt);
    p.moves = true;
    return p;
}

V3 directionOf (const Fixture& f, const FixtureType& t, const DmxFrame& frame, Size s)
{
    const auto pose = headPoseOf (f, t, frame);
    return pose.moves ? pose.dir : fixedDirection (f, t, s);
}

/** What a light's gobo channel shows (a generic wheel, as most cheap spots have it: 0-7 open, then a slot every 8
    values; from 64 the wheel shakes, from 128 it spins round its slots), and its prism (more than 7: on, its value
    turning it). */
static void goboOf (const Fixture& f, const FixtureType& t, const DmxFrame& frame, double time, Beam& b, int& prism, float& prismTurn)
{
    prism = 0; prismTurn = 0.0f;
    const int g = channelValue (f, t, frame, ChannelKind::Gobo);
    if (g >= 8)
    {
        if (g < 64) b.gobo = 1 + ((g - 8) / 8) % 7;
        else if (g < 128) { b.gobo = 1 + ((g - 64) / 9) % 7; b.goboTurn = 0.015f * (float) std::sin (time * 18.0); }   // shaking
        else b.gobo = 1 + (int) std::fmod (time * (0.4 + (double) (g - 128) / 40.0), 7.0);                            // spinning round
    }
    const int pr = channelValue (f, t, frame, ChannelKind::Prism);
    if (pr >= 8)
    {
        prism = 3;
        prismTurn = pr >= 128 ? (float) std::fmod (time * (double) (pr - 120) / 200.0, 1.0) : 0.0f;
    }
    if (b.gobo > 0) b.goboTurn += (float) (f.firstChannel() % 5) * 0.07f;    // (two heads with one gobo aren't cut alike)
}

/** Where a line from a place meets the floor or the back wall, at most 7 m out. */
static V3 landing (V3 from, V3 dir, Size s)
{
    float t = 7.0f;
    if (dir.y < -1.0e-3f) t = juce::jmin (t, -from.y / dir.y);
    if (dir.z < -1.0e-3f) t = juce::jmin (t, (-s.depth - from.z) / dir.z);
    return from + dir * juce::jmax (0.3f, t);
}

V3 landingOf (const Fixture& f, const FixtureType& t, Size s) { return landing (placeOf (f, t, s), fixedDirection (f, t, s), s); }

V3 spotOf (const Fixture& f, const FixtureType& t, Size s)
{
    if (f.aimedAt) return { xOf (f.aimX, s), f.aimHeight, zOf (f.aimDepth, s) };
    return landing (placeOf (f, t, s), fixedDirection (f, t, s), s);
}

void aimAt (Fixture& f, const FixtureType& t, V3 spot, Size s)
{
    f.aimedAt = true;
    f.aimX = spot.x / s.width + 0.5f;
    f.aimHeight = spot.y;
    f.aimDepth = spot.z / s.depth + 1.0f;
    const V3 d = norm (spot - placeOf (f, t, s));
    f.faceAudience = d.z > 0.75f;
    f.faceBand = d.z < -0.75f && depthOf (f, t) > 0.95f;
    if (std::abs (d.x) + std::abs (d.y) > 0.05f) f.aim = juce::radiansToDegrees (std::atan2 (d.x, -d.y));
}

//==============================================================================
// editing

bool isHead (const FixtureType& t) { return t.indexOfKind (ChannelKind::Pan) >= 0 || t.indexOfKind (ChannelKind::Tilt) >= 0; }

V3 axisVector (Axis a) { return a == Axis::X ? V3 { 1, 0, 0 } : a == Axis::Y ? V3 { 0, 0, -1 } : V3 { 0, 1, 0 }; }

V3 turned (V3 v, V3 axis, float degrees)
{
    const V3 k = norm (axis);
    const float a = juce::degreesToRadians (degrees), c = std::cos (a), s = std::sin (a);
    return v * c + cross (k, v) * s + k * (dot (k, v) * (1.0f - c));
}

V3 directionOf (const Fixture& f, const FixtureType& t, Size s) { return fixedDirection (f, t, s); }

void setDirection (Fixture& f, const FixtureType& t, V3 direction, Size s)
{
    aimAt (f, t, placeOf (f, t, s) + norm (direction) * 3.0f, s);
}

void moveBy (Fixture& f, const FixtureType& t, V3 by, Size s)
{
    const V3 before = placeOf (f, t, s);
    f.x = juce::jlimit (0.0f, 1.0f, f.x + by.x / s.width);
    if (std::abs (by.y) > 1.0e-4f) f.y = showYOf (juce::jlimit (0.0f, 3.4f, heightOf (f.y) + by.y));
    if (std::abs (by.z) > 1.0e-4f || f.depth >= 0.0f) f.depth = juce::jlimit (0.0f, 1.6f, depthOf (f, t) + by.z / s.depth);
    if (f.aimedAt)
    {
        const V3 moved = placeOf (f, t, s) - before;
        f.aimX += moved.x / s.width;
        f.aimHeight += moved.y;
        f.aimDepth += moved.z / s.depth;
    }
}

bool turnBy (Fixture& f, const FixtureType& t, V3 axis, float degrees, Size s)
{
    const float round = norm (axis).z;                              // how much of the turn is round the line to the audience
    if (isHead (t))
    {
        if (std::abs (round) < 0.3f) return false;
        f.aim = std::remainder (f.aim + degrees * (round > 0.0f ? 1.0f : -1.0f), 360.0f);
        return true;
    }
    const V3 was = fixedDirection (f, t, s);
    if (t.shape == FixtureShape::Bar || t.shape == FixtureShape::Strobe)
    {
        const float a = juce::degreesToRadians (f.rotation);
        const V3 along = turned ({ std::cos (a), -std::sin (a), 0.0f }, axis, degrees);
        if (std::abs (along.x) + std::abs (along.y) > 0.2f)
        {
            float r = juce::radiansToDegrees (std::atan2 (-along.y, along.x));
            while (r > 90.0f) r -= 180.0f;
            while (r < -90.0f) r += 180.0f;
            f.rotation = r;
        }
    }
    setDirection (f, t, turned (was, axis, degrees), s);
    return true;
}

static auto placeFields (const Fixture& f)
{
    return std::tie (f.x, f.y, f.depth, f.aim, f.rotation, f.beamWidth, f.faceAudience, f.faceBand, f.onStand, f.behindDrums, f.aimedAt, f.aimX, f.aimHeight, f.aimDepth);
}
bool samePlace (const Fixture& a, const Fixture& b) { return placeFields (a) == placeFields (b); }
void copyPlace (Fixture& to, const Fixture& from)
{
    std::tie (to.x, to.y, to.depth, to.aim, to.rotation, to.beamWidth, to.faceAudience, to.faceBand, to.onStand, to.behindDrums, to.aimedAt, to.aimX, to.aimHeight, to.aimDepth) = placeFields (from);
}

int partnerOf (const Show& show, int light)
{
    if (! juce::isPositiveAndBelow (light, (int) show.fixtures.size())) return -1;
    const auto& f = show.fixtures[(size_t) light];
    if (std::abs (f.x - 0.5f) < 0.02f) return -1;
    for (int i = 0; i < (int) show.fixtures.size(); ++i)
    {
        const auto& o = show.fixtures[(size_t) i];
        if (i == light || o.typeIndex != f.typeIndex) continue;
        const auto* t = show.typeOf (o);
        if (t != nullptr && std::abs (o.x - (1.0f - f.x)) < 0.03f && std::abs (o.y - f.y) < 0.03f && std::abs (depthOf (o, *t) - depthOf (f, *t)) < 0.05f) return i;
    }
    return -1;
}

void mirrorPlace (Fixture& to, const Fixture& from)
{
    copyPlace (to, from);
    to.x = 1.0f - from.x;
    to.aim = -from.aim;
    to.rotation = -from.rotation;
    to.aimX = 1.0f - from.aimX;
}

//==============================================================================
static V3 linear (juce::Colour c)
{
    return { std::pow (c.getFloatRed(), 2.2f), std::pow (c.getFloatGreen(), 2.2f), std::pow (c.getFloatBlue(), 2.2f) };
}

namespace
{
struct Mesh
{
    std::vector<Vertex>& out;
    float r = 0.5f, g = 0.5f, b = 0.5f, glow = 0.0f, gloss = 0.0f;

    void colour (float R, float G, float B, float light = 0.0f, float shine = 0.0f) { r = R; g = G; b = B; glow = light; gloss = shine; }
    void colour (V3 c, float light = 0.0f) { colour (c.x, c.y, c.z, light); }
    void tri (V3 a, V3 c, V3 d, V3 na, V3 nc, V3 nd)
    {
        for (const auto& [p, n] : { std::pair (a, na), std::pair (c, nc), std::pair (d, nd) })
            out.push_back ({ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, glow, 0.0f, 0.0f, gloss, 0.0f });
    }
    void quad (V3 a, V3 c, V3 d, V3 e)
    {
        const V3 n = norm (cross (c - a, d - a));
        tri (a, c, d, n, n, n);
        tri (a, d, e, n, n, n);
    }
    /** A flat sheet facing the audience, `w` x `h` round `c`, with the logo `logoW` x `logoH` in its middle. */
    void logoSheet (V3 c, float w, float h, float logoW, float logoH)
    {
        auto put = [&] (float x, float y)
        {
            out.push_back ({ c.x + x, c.y + y, c.z, 0, 0, 1, r, g, b, glow, 0.5f + x / logoW, 0.5f - y / logoH, gloss, 1.0f });
        };
        put (-w * 0.5f, -h * 0.5f); put (w * 0.5f, -h * 0.5f); put (w * 0.5f, h * 0.5f);
        put (-w * 0.5f, -h * 0.5f); put (w * 0.5f, h * 0.5f); put (-w * 0.5f, h * 0.5f);
    }
    void box (V3 c, V3 s)
    {
        const V3 h = s * 0.5f;
        auto p = [&] (float x, float y, float z) { return V3 { c.x + h.x * x, c.y + h.y * y, c.z + h.z * z }; };
        quad (p (-1, -1, 1), p (1, -1, 1), p (1, 1, 1), p (-1, 1, 1));
        quad (p (1, -1, -1), p (-1, -1, -1), p (-1, 1, -1), p (1, 1, -1));
        quad (p (1, -1, 1), p (1, -1, -1), p (1, 1, -1), p (1, 1, 1));
        quad (p (-1, -1, -1), p (-1, -1, 1), p (-1, 1, 1), p (-1, 1, -1));
        quad (p (-1, 1, 1), p (1, 1, 1), p (1, 1, -1), p (-1, 1, -1));
        quad (p (-1, -1, -1), p (1, -1, -1), p (1, -1, 1), p (-1, -1, 1));
    }
    /** A box turned any way: its middle and its three half sides (at right angles). */
    void obox (V3 c, V3 ex, V3 ey, V3 ez)
    {
        auto p = [&] (float x, float y, float z) { return c + ex * x + ey * y + ez * z; };
        quad (p (-1, -1, 1), p (1, -1, 1), p (1, 1, 1), p (-1, 1, 1));
        quad (p (1, -1, -1), p (-1, -1, -1), p (-1, 1, -1), p (1, 1, -1));
        quad (p (1, -1, 1), p (1, -1, -1), p (1, 1, -1), p (1, 1, 1));
        quad (p (-1, -1, -1), p (-1, -1, 1), p (-1, 1, 1), p (-1, 1, -1));
        quad (p (-1, 1, 1), p (1, 1, 1), p (1, 1, -1), p (-1, 1, -1));
        quad (p (-1, -1, -1), p (1, -1, -1), p (1, -1, 1), p (-1, -1, 1));
    }
    void tube (V3 a, V3 c, float r0, float r1, int n = 14, bool caps = true)
    {
        const V3 ax = norm (c - a), u = norm (std::abs (ax.y) < 0.95f ? cross (ax, { 0, 1, 0 }) : cross (ax, { 1, 0, 0 })), w = cross (ax, u);
        for (int i = 0; i < n; ++i)
        {
            const float t0 = juce::MathConstants<float>::twoPi * (float) i / (float) n, t1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) n;
            const V3 e0 = u * std::cos (t0) + w * std::sin (t0), e1 = u * std::cos (t1) + w * std::sin (t1), back = ax * -1.0f;
            tri (a + e0 * r0, a + e1 * r0, c + e1 * r1, e0, e1, e1);
            tri (a + e0 * r0, c + e1 * r1, c + e0 * r1, e0, e1, e0);
            if (! caps) continue;
            tri (a, a + e1 * r0, a + e0 * r0, back, back, back);
            tri (c, c + e0 * r1, c + e1 * r1, ax, ax, ax);
        }
    }
    /** Turned on a lathe: a profile of (radius, how far along the axis) pairs round the axis. */
    void lathe (V3 at, V3 axis, std::initializer_list<std::pair<float, float>> profile, int n = 28)
    {
        const V3 ax = norm (axis), u = norm (std::abs (ax.y) < 0.95f ? cross (ax, { 0, 1, 0 }) : cross (ax, { 1, 0, 0 })), w = cross (ax, u);
        for (auto p = profile.begin(); std::next (p) != profile.end(); ++p)
        {
            const auto [r0, h0] = *p;
            const auto [r1, h1] = *std::next (p);
            const float dr = r1 - r0, dh = h1 - h0, len = juce::jmax (1.0e-5f, std::sqrt (dr * dr + dh * dh));
            for (int i = 0; i < n; ++i)
            {
                const float t0 = juce::MathConstants<float>::twoPi * (float) i / (float) n, t1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) n;
                const V3 e0 = u * std::cos (t0) + w * std::sin (t0), e1 = u * std::cos (t1) + w * std::sin (t1);
                const V3 n0 = e0 * (dh / len) - ax * (dr / len), n1 = e1 * (dh / len) - ax * (dr / len);
                const V3 a = at + ax * h0, b2 = at + ax * h1;
                if (r1 > 1.0e-5f) tri (a + e0 * r0, b2 + e0 * r1, b2 + e1 * r1, n0, n0, n1);
                if (r0 > 1.0e-5f) tri (a + e0 * r0, b2 + e1 * r1, a + e1 * r0, n0, n1, n1);
            }
        }
    }
    /** A round skin facing `axis` with the logo on it, `wide` x `high` (u, v over that much of it, v down). */
    void logoDisc (V3 at, V3 axis, V3 across, float radius, float wide, float high, int n = 48)
    {
        const V3 up = norm (cross (axis, across));
        auto put = [&] (V3 p)
        {
            const V3 d = p - at;
            out.push_back ({ p.x, p.y, p.z, axis.x, axis.y, axis.z, r, g, b, glow, 0.5f + dot (d, across) / wide, 0.5f - dot (d, up) / high, gloss, 1.0f });
        };
        for (int i = 0; i < n; ++i)
        {
            const float t0 = juce::MathConstants<float>::twoPi * (float) i / (float) n, t1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) n;
            put (at);
            put (at + across * (radius * std::cos (t0)) + up * (radius * std::sin (t0)));
            put (at + across * (radius * std::cos (t1)) + up * (radius * std::sin (t1)));
        }
    }
    void ball (V3 c, V3 s, int n = 12)
    {
        auto p = [&] (int i, int j)
        {
            const float th = juce::MathConstants<float>::pi * (float) i / (float) n, ph = juce::MathConstants<float>::twoPi * (float) j / (float) n;
            return V3 { std::sin (th) * std::cos (ph), std::cos (th), std::sin (th) * std::sin (ph) };
        };
        auto at = [&] (V3 q) { return V3 { c.x + q.x * s.x, c.y + q.y * s.y, c.z + q.z * s.z }; };
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
            {
                const V3 A = p (i, j), B = p (i + 1, j), C = p (i + 1, j + 1), D = p (i, j + 1);
                tri (at (A), at (B), at (C), A, B, C);
                tri (at (A), at (C), at (D), A, C, D);
            }
    }
};

enum class Plays { Mic, Guitar, Bass, Drums };

void person (Mesh& m, V3 at, Plays what)
{
    const float seat = what == Plays::Drums ? -0.32f : 0.0f;
    m.colour (0.30f, 0.28f, 0.30f);
    if (what != Plays::Drums)
        for (float s : { -0.11f, 0.11f }) m.tube (at + V3 { s * 1.5f, 0, 0 }, at + V3 { s, 0.85f, 0 }, 0.075f, 0.095f);
    m.tube (at + V3 { 0, 0.82f + seat, 0 }, at + V3 { 0, 1.42f + seat, 0 }, 0.17f, 0.22f);
    for (float s : { -1.0f, 1.0f })
    {
        m.tube (at + V3 { s * 0.23f, 1.38f + seat, 0 }, at + V3 { s * 0.31f, 1.10f + seat, 0.10f }, 0.055f, 0.05f, 8);
        m.tube (at + V3 { s * 0.31f, 1.10f + seat, 0.10f }, at + V3 { s * 0.12f, 1.08f + seat, 0.28f }, 0.05f, 0.04f, 8);
    }
    m.colour (0.50f, 0.42f, 0.38f);
    m.ball (at + V3 { 0, 1.64f + seat, 0.02f }, { 0.10f, 0.135f, 0.115f });
    if (what == Plays::Guitar)
    {
        m.colour (0.42f, 0.10f, 0.08f);
        m.tube (at + V3 { -0.12f, 1.00f, 0.20f }, at + V3 { -0.12f, 1.02f, 0.27f }, 0.19f, 0.19f, 16);
        m.colour (0.25f, 0.18f, 0.12f);
        m.tube (at + V3 { 0, 1.04f, 0.25f }, at + V3 { 0.75f, 1.34f, 0.25f }, 0.03f, 0.025f, 8);
    }
    else if (what == Plays::Mic)
    {
        m.colour (0.30f, 0.30f, 0.32f);
        m.tube (at + V3 { 0, 0, 0.35f }, at + V3 { 0, 1.52f, 0.30f }, 0.012f, 0.012f, 6);
        m.tube (at + V3 { 0, 0, 0.35f }, at + V3 { 0, 0.03f, 0.35f }, 0.15f, 0.15f);
        m.ball (at + V3 { 0, 1.56f, 0.28f }, { 0.04f, 0.05f, 0.04f }, 8);
    }
}

/** The kit from the audience: a right-handed drummer's hi-hat and snare on the right (side = 1), as in the front view.
    A 22" kick with a black front skin (the band's logo on it, `logoShape` its width over its height), two rack toms, a
    floor tom, a snare, hi-hat, two crashes and a ride. */
void drumKit (Mesh& m, V3 c, float side, float logoShape)
{
    auto at = [&] (float x, float y, float z) { return c + V3 { x * side, y, z }; };
    auto chrome = [&] { m.colour (0.42f, 0.42f, 0.44f, 0.0f, 0.95f); };
    auto steel = [&] { m.colour (0.10f, 0.10f, 0.11f, 0.0f, 0.5f); };
    auto shell = [&] { m.colour (0.020f, 0.018f, 0.020f, 0.0f, 0.65f); };                 // black lacquer

    // a drum from `bottom` along `axis`: the shell, a hoop and a skin at either end, lugs and rods round it
    auto drum = [&] (V3 bottom, V3 axis, float radius, float deep, int lugs, bool top = true)
    {
        axis = norm (axis);
        const V3 end = bottom + axis * deep;
        shell();
        m.lathe (bottom, axis, { { radius, 0.0f }, { radius, deep } }, 36);
        chrome();
        for (const float h : { -0.012f, deep - 0.016f })
            m.lathe (bottom + axis * h, axis, { { radius + 0.004f, 0.0f }, { radius + 0.013f, 0.002f }, { radius + 0.013f, 0.026f }, { radius + 0.004f, 0.028f } }, 36);
        const V3 u = norm (std::abs (axis.y) < 0.95f ? cross (axis, { 0, 1, 0 }) : cross (axis, { 1, 0, 0 })), w = cross (axis, u);
        for (int i = 0; i < lugs; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / (float) lugs;
            const V3 e = u * std::cos (a) + w * std::sin (a);
            m.tube (bottom + e * (radius + 0.012f), end + e * (radius + 0.012f), 0.0032f, 0.0032f, 5, false);
            m.tube (bottom + e * (radius + 0.009f) + axis * (deep * 0.36f), bottom + e * (radius + 0.009f) + axis * (deep * 0.64f), 0.011f, 0.011f, 7);
        }
        m.colour (0.60f, 0.59f, 0.56f, 0.0f, 0.10f);                                        // coated white skins
        if (top) m.lathe (end, axis, { { radius, 0.004f }, { 0.0f, 0.004f } }, 32);
        m.lathe (bottom, axis, { { radius, -0.004f }, { 0.0f, -0.004f } }, 32);
    };
    auto tripod = [&] (V3 foot, float spread)
    {
        chrome();
        for (int leg = 0; leg < 3; ++leg)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) leg / 3.0f + 0.4f;
            const V3 out { spread * std::sin (a), 0.0f, spread * std::cos (a) };
            m.tube (foot + V3 { 0, spread * 0.95f, 0 }, foot + out + V3 { 0, 0.012f, 0 }, 0.009f, 0.009f, 6);
            m.tube (foot + V3 { 0, spread * 0.30f, 0 }, foot + out * 0.62f + V3 { 0, spread * 0.36f, 0 }, 0.007f, 0.007f, 5);
            m.colour (0.02f, 0.02f, 0.02f);
            m.ball (foot + out + V3 { 0, 0.012f, 0 }, { 0.016f, 0.012f, 0.016f }, 6);
            chrome();
        }
    };
    auto cymbal = [&] (V3 p, V3 axis, float radius)
    {
        m.colour (0.56f, 0.42f, 0.14f, 0.0f, 0.75f);
        const float bow = radius * 0.11f;
        m.lathe (p, axis, { { 0.010f, 0.030f }, { radius * 0.13f, 0.022f }, { radius * 0.20f, 0.004f }, { radius * 0.60f, -bow * 0.42f }, { radius, -bow }, { radius, -bow - 0.002f },
                            { radius * 0.60f, -bow * 0.42f - 0.004f }, { radius * 0.20f, 0.0f }, { radius * 0.13f, 0.018f } }, 40);
        m.colour (0.03f, 0.03f, 0.03f);
        m.tube (p + norm (axis) * 0.026f, p + norm (axis) * 0.048f, 0.017f, 0.015f, 10);
    };
    auto boomStand = [&] (V3 foot, V3 top, V3 lean)
    {
        const V3 elbow { foot.x, top.y - 0.16f, foot.z };
        tripod (foot, 0.27f);
        m.tube (foot + V3 { 0, 0.05f, 0 }, { foot.x, elbow.y * 0.62f, foot.z }, 0.014f, 0.014f, 9);
        m.tube ({ foot.x, elbow.y * 0.62f, foot.z }, elbow, 0.0105f, 0.0105f, 9);
        m.tube (elbow + (elbow - top) * 0.35f, top, 0.0085f, 0.0085f, 8);
        m.ball (elbow, { 0.024f, 0.028f, 0.024f }, 8);
        m.tube (top, top + norm (lean) * 0.05f, 0.005f, 0.005f, 6);
    };

    // the kick: 22" by 18", its front to the audience
    const float R = 0.285f, floorUp = 0.025f, front = 0.56f, deep = 0.44f;
    const V3 kick = at (0, R + floorUp, front), fwd { 0, 0, 1 };
    shell();
    m.lathe (kick - fwd * deep, fwd, { { R, 0.0f }, { R, deep } }, 48);
    for (const float h : { -deep - 0.01f, -0.035f })                                        // wooden hoops, black with a chrome edge
    {
        m.colour (0.015f, 0.015f, 0.016f, 0.0f, 0.55f);
        m.lathe (kick + fwd * h, fwd, { { R, 0.0f }, { R + 0.018f, 0.0f }, { R + 0.018f, 0.045f }, { R - 0.006f, 0.045f } }, 48);
    }
    chrome();
    m.lathe (kick + fwd * 0.010f, fwd, { { R - 0.008f, 0.0f }, { R - 0.004f, 0.004f }, { R + 0.002f, 0.0f } }, 48);
    for (int i = 0; i < 8; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / 8.0f;
        const V3 e { std::cos (a), std::sin (a), 0 };
        chrome();
        m.tube (kick + e * (R + 0.022f) - fwd * 0.05f, kick + e * (R + 0.022f) + fwd * 0.016f, 0.0045f, 0.0045f, 6);
        m.box (kick + e * (R + 0.020f) + fwd * 0.004f, { 0.034f, 0.034f, 0.020f });            // the claws
        m.tube (kick + e * (R + 0.010f) - fwd * 0.18f, kick + e * (R + 0.010f) - fwd * 0.26f, 0.013f, 0.013f, 8);
    }
    for (float s : { -1.0f, 1.0f })                                                           // its spurs
        m.tube (kick + V3 { s * R * 0.80f, -R * 0.52f, -0.10f }, { kick.x + s * (R + 0.11f), 0.01f, kick.z + 0.03f }, 0.009f, 0.007f, 7);
    m.colour (0.010f, 0.010f, 0.011f, 0.0f, 0.28f);                                           // the black front skin
    const float within = (R - 0.012f) * 2.0f * 0.80f / std::sqrt (1.0f + 1.0f / (logoShape * logoShape));   // (its corners inside the hoop)
    m.logoDisc (kick + fwd * 0.004f, fwd, { 1, 0, 0 }, R - 0.004f, within, within / logoShape);
    m.colour (0.60f, 0.59f, 0.56f, 0.0f, 0.1f);
    m.lathe (kick - fwd * (deep + 0.002f), fwd, { { R, 0.0f }, { 0.0f, 0.0f } }, 32);

    // the toms, leaning to the drummer, on a post out of the kick
    steel();
    m.tube (kick + V3 { 0, R * 0.9f, -0.22f }, kick + V3 { 0, R + 0.20f, -0.24f }, 0.016f, 0.016f, 9);
    for (float s : { -1.0f, 1.0f })
    {
        const float r = s < 0 ? 0.152f : 0.127f;                                              // 12" and 10"
        const V3 lean = norm ({ -s * 0.12f * side, 1.0f, -0.34f }), low = at (s * 0.19f, 0.68f, 0.30f);
        chrome();
        m.tube (kick + V3 { 0, R + 0.17f, -0.24f }, low + lean * 0.10f, 0.010f, 0.010f, 7);
        drum (low, lean, r, s < 0 ? 0.20f : 0.18f, 6);
    }
    // the floor tom, 16", on three legs
    {
        const V3 low = at (-0.66f, 0.28f, -0.06f);
        drum (low, { 0, 1, 0 }, 0.203f, 0.36f, 8);
        chrome();
        for (int i = 0; i < 3; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / 3.0f + 0.7f;
            const V3 e { std::cos (a), 0, std::sin (a) };
            m.tube (low + e * 0.222f + V3 { 0, 0.22f, 0 }, low + e * 0.222f + V3 { 0, -0.15f, 0 }, 0.007f, 0.007f, 6);
            m.tube (low + e * 0.222f + V3 { 0, -0.15f, 0 }, { low.x + e.x * 0.25f, 0.012f, low.z + e.z * 0.25f }, 0.007f, 0.010f, 6);
        }
    }
    // the snare, 14", on its stand
    {
        const V3 low = at (0.37f, 0.60f, -0.02f);
        tripod ({ low.x, 0, low.z }, 0.22f);
        m.tube ({ low.x, 0.05f, low.z }, low - V3 { 0, 0.05f, 0 }, 0.012f, 0.012f, 8);
        for (int i = 0; i < 3; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / 3.0f;
            m.tube (low - V3 { 0, 0.06f, 0 }, low + V3 { 0.185f * std::cos (a), 0.03f, 0.185f * std::sin (a) }, 0.007f, 0.007f, 6);
        }
        drum (low, { 0, 1, -0.06f }, 0.178f, 0.14f, 8);
    }
    // the hi-hat
    {
        const V3 p = at (0.70f, 0.90f, 0.02f);
        tripod ({ p.x, 0, p.z }, 0.24f);
        m.tube ({ p.x, 0.05f, p.z }, p + V3 { 0, -0.02f, 0 }, 0.012f, 0.010f, 8);
        m.tube (p, p + V3 { 0, 0.20f, 0 }, 0.004f, 0.004f, 6);
        cymbal (p, { 0, -1, 0 }, 0.178f);
        cymbal (p + V3 { 0, 0.035f, 0 }, { 0, 1, 0 }, 0.178f);
    }
    // two crashes and the ride, tipped to the drummer
    const struct { float x, y, z, footX, footZ, radius, tip; } cymbals[] = { { 0.56f, 1.30f, 0.22f, 0.86f, 0.36f, 0.215f, -0.20f }, { -0.42f, 1.34f, 0.26f, -0.66f, 0.46f, 0.23f, 0.18f },
                                                                             { -0.82f, 1.06f, 0.16f, -1.02f, 0.30f, 0.265f, 0.24f } };
    for (const auto& y : cymbals)
    {
        const V3 lean = norm ({ y.tip * side, 1.0f, -0.30f }), p = at (y.x, y.y, y.z);
        boomStand (at (y.footX, 0, y.footZ), p, lean);
        cymbal (p, lean, y.radius);
    }
    // the drummer's stool, and a kick pedal's beater would be out of sight
    {
        const V3 p = at (0.10f, 0.02f, -0.37f);
        tripod (p - V3 { 0, 0.02f, 0 }, 0.20f);
        m.tube (p + V3 { 0, 0.04f, 0 }, p + V3 { 0, 0.46f, 0 }, 0.016f, 0.016f, 9);
        m.colour (0.02f, 0.02f, 0.022f, 0.0f, 0.15f);
        m.lathe (p + V3 { 0, 0.45f, 0 }, { 0, 1, 0 }, { { 0.0f, 0.0f }, { 0.155f, 0.0f }, { 0.17f, 0.03f }, { 0.155f, 0.07f }, { 0.0f, 0.075f } }, 24);
    }
}
} // namespace

namespace
{
struct BandPlace { V3 at; Plays plays; const char* name; };
std::vector<BandPlace> bandPlaces (const VisualSettings& vs, Size s)
{
    const V3 kit { xOf (vs.drumX, s), 0, zOf (kKitDepth, s) };
    const float x = juce::jmin (1.6f, s.width * 0.18f);
    std::vector<BandPlace> b;
    const bool playing = BandFigures::get().there();         // (the ones that play: the drummer's feet at the pedals)
    if (vs.showDrums) b.push_back ({ kit + V3 { 0.0f, 0, playing ? -0.36f : -0.52f }, Plays::Drums, "the drummer" });
    // (the singer to the side: the logo on the kick shows; one that plays walks a metre to the right and back)
    b.push_back ({ { (playing ? -0.62f : -0.40f) * x, 0, zOf (0.78f, s) }, Plays::Mic, "the singer" });
    b.push_back ({ { -1.25f * x, 0, zOf (0.66f, s) }, Plays::Guitar, "the guitarist" });
    b.push_back ({ { x, 0, zOf (0.66f, s) }, Plays::Bass, "the bass player" });
    return b;
}
} // namespace

void buildScene (const Show& show, const DmxFrame& frame, double time, Scene& scene)
{
    auto& pic = scene.picture;
    pic.triangles.clear();
    pic.beams.clear();
    scene.places.clear();
    Mesh m { pic.triangles };
    const auto& vs = show.visual;
    const auto s = stageSize (vs);
    const float W = s.width * 0.5f + 1.0f, D = s.depth;      // the stage goes on a little past the lights' part of it

    pic.background = linear (vs.background) * 0.6f;
    pic.flare = vs.glow / 0.8f;
    float haze = vs.hazeBoost;
    for (const auto& f : show.fixtures)
        if (const auto* t = show.typeOf (f); t != nullptr && t->shape == FixtureShape::Haze)
            haze += 0.7f * lightLook (*t, f, frame, time).intensity;
    pic.haze = juce::jlimit (0.0f, 1.0f, 0.12f + 1.1f * haze);

    // the room
    const V3 floor = linear (vs.floor) * 4.0f + V3 { 0.10f, 0.095f, 0.095f };
    m.colour (floor);
    m.quad ({ -W, 0, 0 }, { W, 0, 0 }, { W, 0, -D }, { -W, 0, -D });
    m.colour (floor * 0.5f);
    for (float x = -std::floor (W); x <= W; x += 1.0f) m.box ({ x, 0.002f, -D * 0.5f }, { 0.012f, 0.004f, D });
    m.colour (0.07f, 0.065f, 0.065f);
    m.quad ({ -W, -0.7f, 0 }, { W, -0.7f, 0 }, { W, 0, 0 }, { -W, 0, 0 });
    m.colour (0.055f, 0.05f, 0.05f);
    m.quad ({ -W - 20.0f, -0.7f, 12 }, { W + 20.0f, -0.7f, 12 }, { W + 20.0f, -0.7f, -D }, { -W - 20.0f, -0.7f, -D });
    m.colour (0.06f, 0.055f, 0.055f);
    for (float x : { -W, W }) m.quad ({ x, -0.7f, -D }, { x, -0.7f, 0 }, { x, 0, 0 }, { x, 0, -D });
    m.colour (linear (vs.background) * 2.0f + V3 { 0.11f, 0.105f, 0.11f });
    m.quad ({ -W - 50.0f, -0.7f, -D }, { W + 50.0f, -0.7f, -D }, { W + 50.0f, 14, -D }, { -W - 50.0f, 14, -D });   // (past the picture's edges)
    if (vs.showBanner && ! scene.logo.rgba.empty() && scene.logo.width > 0 && scene.logo.height > 0)
    {
        // the band's banner on the back wall: black cloth on a pipe, the logo as on the kick; where and how big: the
        // Look page's Drum kit pane
        const float shape = juce::jlimit (0.25f, 4.0f, (float) scene.logo.width / (float) scene.logo.height);
        const float wide = juce::jmin (0.42f * s.width, 4.2f) * vs.bannerSize;
        float logoW = wide * 0.84f, logoH = logoW / shape;
        if (logoH > 1.5f * vs.bannerSize) { logoH = 1.5f * vs.bannerSize; logoW = logoH * shape; }
        const float high = logoH + wide * 0.16f;
        const V3 mid { xOf (vs.bannerX, s), vs.bannerHeight + high * 0.5f, -D + 0.04f };
        m.colour (0.010f, 0.010f, 0.011f, 0.0f, 0.05f);
        m.logoSheet (mid, wide, high, logoW, logoH);
        m.colour (0.05f, 0.05f, 0.055f, 0.0f, 0.6f);
        m.box (mid + V3 { 0, high * 0.5f + 0.02f, 0.01f }, { wide + 0.16f, 0.04f, 0.04f });
    }

    if (vs.showDrums)
    {
        // (the kit is made once: it's most of the picture, and it stands still)
        const V3 kit { xOf (vs.drumX, s), 0, zOf (kKitDepth, s) };
        const float shape = scene.logo.width > 0 && scene.logo.height > 0 ? juce::jlimit (0.25f, 4.0f, (float) scene.logo.width / (float) scene.logo.height) : 1.0f;
        const std::array<float, 4> key { kit.x, kit.z, vs.drumLeftHanded ? -1.0f : 1.0f, shape };
        if (scene.kit.empty() || key != scene.kitKey)
        {
            scene.kitKey = key;
            scene.kit.clear();
            Mesh k { scene.kit };
            drumKit (k, kit, key[2], shape);
        }
    }
    scene.showKit = vs.showDrums;
    pic.logo = scene.logo.rgba.empty() ? nullptr : &scene.logo;
    scene.band.clear();
    if (vs.showBand)
        for (const auto& b : bandPlaces (vs, s)) scene.band.push_back ({ (int) b.plays, b.at, b.plays == Plays::Drums && vs.drumLeftHanded });

    std::vector<V3> trusses;         // x unused: how high and how deep
    const V3 metal { 0.10f, 0.10f, 0.11f };
    for (const auto& f : show.fixtures)
    {
        const auto* t = show.typeOf (f);
        if (t == nullptr) { scene.places.push_back ({ xOf (f.x, s), 0.1f, -D * 0.5f }); continue; }
        const V3 place = placeOf (f, *t, s), dir = directionOf (f, *t, frame, s), axis = bodyAxis (f);
        const auto look = lightLook (*t, f, frame, time);
        const V3 colour = linear (look.colour);
        const float lit = look.intensity, size = juce::jlimit (0.5f, 2.5f, f.size * vs.fixtureSize);

        m.colour (metal);
        if (f.onStand)
        {
            m.tube ({ place.x, 0, place.z - 0.12f }, { place.x, place.y, place.z - 0.12f }, 0.022f, 0.022f, 8);
            for (int leg = 0; leg < 3; ++leg)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) leg / 3.0f + 0.5f;
                m.tube ({ place.x, 0.30f, place.z - 0.12f }, { place.x + 0.32f * std::sin (a), 0.0f, place.z - 0.12f + 0.32f * std::cos (a) }, 0.014f, 0.014f, 6);
            }
        }
        if (isHanging (f, *t))
        {
            const float top = place.y + 0.30f;
            m.tube (place, { place.x, top, place.z }, 0.02f, 0.02f, 8);
            auto same = std::find_if (trusses.begin(), trusses.end(), [&] (V3 k) { return std::abs (k.z - place.z) < 0.35f && std::abs (k.y - top) < 0.35f; });
            if (same == trusses.end()) trusses.push_back ({ 0, top, place.z });
            else same->y = juce::jmax (same->y, top);
        }

        Beam b;
        b.pos = place;
        b.dir = dir;
        b.r = colour.x; b.g = colour.y; b.b = colour.z;
        b.level = look.hasBeam ? lit : 0.0f;
        b.shaft = vs.showBeams ? 1.0f : 0.0f;
        const float spread = juce::jlimit (0.3f, 4.0f, f.beamWidth * vs.beamWidth / 0.35f);
        auto wide = [spread] (float deg) { return juce::jlimit (1.5f, 55.0f, deg * spread); };
        const float longer = juce::jlimit (0.3f, 1.6f, vs.beamLength / 0.65f);
        V3 shownAt = place;

        switch (t->shape)
        {
            case FixtureShape::Haze:
                m.box (place + V3 { 0, 0.02f, 0 }, V3 { 0.45f, 0.28f, 0.35f } * size);
                break;

            case FixtureShape::Bar:
            case FixtureShape::Strobe:
            {
                const float len = (t->shape == FixtureShape::Bar ? 1.0f : 0.45f) * size, turn = juce::degreesToRadians (f.rotation);
                const V3 along { std::cos (turn), -std::sin (turn), 0.0f };
                const float reachDown = std::abs (along.y) * len * 0.5f + 0.05f;            // (none of it under the floor)
                const V3 c { place.x, juce::jmax (place.y, reachDown), place.z };
                m.tube (c - along * (len * 0.5f) - dir * 0.05f, c + along * (len * 0.5f) - dir * 0.05f, 0.05f, 0.05f, 10);
                m.colour (colour, 1.6f * lit);
                m.tube (c - along * (len * 0.49f), c + along * (len * 0.49f), 0.026f, 0.026f, 8);
                b.halfAngleDeg = wide (t->shape == FixtureShape::Bar ? 30.0f : 45.0f);
                b.lens = 0.05f;
                b.reach = 4.0f * longer;
                for (int i = 0; i < 3; ++i)
                {
                    auto part = b;
                    part.pos = c + along * (len * 0.33f * (float) (i - 1)) + dir * 0.03f;
                    part.level = b.level * 0.42f;
                    pic.beams.push_back (part);
                }
                shownAt = c;
                break;
            }

            case FixtureShape::MovingHead:
            {
                // as the real thing is built: a base with its display, a yoke that pans round the base, the head that
                // tilts in the yoke (its back rounded, its lens at the front)
                const auto pose = headPoseOf (f, *t, frame);
                const V3 lean = pose.moves ? pose.lean : V3 { 0, 0, 1 };
                const V3 front0 = norm (V3 { 0, 0, 1 } - axis * dot (V3 { 0, 0, 1 }, axis)), side0 = norm (cross (axis, front0));
                const float k = size;
                const V3 yokeFront = norm (lean - axis * dot (lean, axis)), tiltAxis = norm (cross (axis, yokeFront));
                const V3 baseTop = place + axis * (0.11f * k), pivot = place + axis * (0.36f * k);
                const V3 body { 0.085f, 0.085f, 0.09f };
                m.colour (body.x, body.y, body.z, 0.0f, 0.35f);
                m.obox (place + axis * (0.055f * k), side0 * (0.15f * k), axis * (0.055f * k), front0 * (0.12f * k));          // the base
                m.colour (0.05f, 0.05f, 0.055f, 0.0f, 0.2f);
                m.obox (place + axis * (0.055f * k) - front0 * (0.10f * k) , side0 * (0.11f * k), axis * (0.03f * k), front0 * (0.025f * k));  // its handle side
                m.colour (0.16f, 0.45f, 0.95f, 0.9f);
                m.obox (place + axis * (0.06f * k) + front0 * (0.121f * k), side0 * (0.035f * k), axis * (0.018f * k), front0 * (0.002f * k));  // the display
                m.colour (body.x, body.y, body.z, 0.0f, 0.35f);
                m.lathe (baseTop - axis * (0.005f * k), axis, { { 0.10f * k, 0.0f }, { 0.10f * k, 0.02f * k }, { 0.0f, 0.02f * k } }, 24);  // the turntable
                const V3 plate = baseTop + axis * (0.035f * k);
                m.obox (plate, tiltAxis * (0.135f * k), axis * (0.015f * k), yokeFront * (0.05f * k));                         // the yoke
                for (float sd : { -1.0f, 1.0f })
                {
                    const V3 a0 = plate + tiltAxis * (0.12f * sd * k), a1 = pivot + tiltAxis * (0.12f * sd * k);
                    m.obox ((a0 + a1) * 0.5f, tiltAxis * (0.016f * k), axis * (length (a1 - a0) * 0.5f + 0.012f * k), yokeFront * (0.05f * k));
                    m.colour (0.05f, 0.05f, 0.055f, 0.0f, 0.5f);
                    m.tube (pivot + tiltAxis * (0.095f * sd * k), pivot + tiltAxis * (0.104f * sd * k), 0.032f * k, 0.032f * k, 12);   // the tilt hubs
                    m.colour (body.x, body.y, body.z, 0.0f, 0.35f);
                }
                m.lathe (pivot, dir, { { 0.0f, -0.12f * k }, { 0.05f * k, -0.118f * k }, { 0.08f * k, -0.09f * k }, { 0.092f * k, -0.03f * k },
                                       { 0.092f * k, 0.06f * k }, { 0.082f * k, 0.135f * k }, { 0.078f * k, 0.15f * k }, { 0.062f * k, 0.152f * k } }, 28);
                m.colour (0.03f, 0.03f, 0.035f, 0.0f, 0.1f);
                m.lathe (pivot, dir, { { 0.093f * k, -0.005f * k }, { 0.094f * k, 0.0f }, { 0.094f * k, 0.03f * k }, { 0.093f * k, 0.035f * k } }, 28);  // a vent ring
                b.pos = pivot + dir * (0.153f * k);
                b.halfAngleDeg = wide (5.0f);
                b.lens = 0.055f * k;
                b.reach = 16.0f * longer;
                shownAt = pivot;
                break;
            }

            case FixtureShape::Par:
            case FixtureShape::Wash:
            case FixtureShape::NumShapes:
            default:
            {
                const bool wash = t->shape == FixtureShape::Wash;
                const float r = (wash ? 0.14f : 0.10f) * size;
                m.tube (place - dir * (0.16f * size), place + dir * (0.06f * size), r * 0.9f, r);
                b.pos = place + dir * (0.07f * size);
                b.halfAngleDeg = wide (wash ? 24.0f : 13.0f);
                b.lens = r * 0.85f;
                b.reach = 10.0f * longer;
                break;
            }
        }
        if (look.hasBeam && t->shape != FixtureShape::Bar && t->shape != FixtureShape::Strobe)
        {
            m.colour (colour, 1.5f * lit);
            m.tube (b.pos - dir * 0.004f, b.pos, b.lens, b.lens, 18);
            int prism = 0; float prismTurn = 0.0f;
            goboOf (f, *t, frame, time, b, prism, prismTurn);
            if (b.gobo > 0) b.halfAngleDeg = juce::jmax (b.halfAngleDeg, 7.0f);   // (a gobo needs room to be seen)
            if (prism > 0)
            {
                // a prism splits it into three, a little apart round where it points, turning with the prism
                const V3 u = norm (std::abs (dir.y) < 0.95f ? cross (dir, { 0, 1, 0 }) : cross (dir, { 1, 0, 0 })), w = cross (dir, u);
                const float apart = std::tan (juce::degreesToRadians (b.halfAngleDeg * 1.6f));
                for (int i = 0; i < prism; ++i)
                {
                    const float a = juce::MathConstants<float>::twoPi * ((float) i / (float) prism + prismTurn);
                    auto part = b;
                    part.dir = norm (dir + (u * std::cos (a) + w * std::sin (a)) * apart);
                    part.level = b.level * 0.45f;
                    part.goboTurn = b.goboTurn + (float) i / (float) prism;
                    pic.beams.push_back (part);
                }
            }
            else pic.beams.push_back (b);
        }
        scene.places.push_back (shownAt);
    }

    if (vs.showTruss)
        for (const auto& k : trusses)
        {
            const float x = s.width * 0.5f + 0.6f;
            m.colour (linear (vs.truss) * 1.5f + V3 { 0.08f, 0.08f, 0.085f });
            for (float y : { k.y, k.y + 0.26f }) m.tube ({ -x, y, k.z }, { x, y, k.z }, 0.025f, 0.025f, 8);
            const int n = juce::roundToInt (x * 2.0f / 0.5f);
            for (int i = 0; i < n; ++i)
                m.tube ({ -x + (float) i * 2.0f * x / (float) n, k.y + (i % 2 ? 0.0f : 0.26f), k.z },
                        { -x + (float) (i + 1) * 2.0f * x / (float) n, k.y + (i % 2 ? 0.26f : 0.0f), k.z }, 0.012f, 0.012f, 6, false);
            for (float side : { -x, x }) m.tube ({ side, 0, k.z }, { side, k.y + 0.28f, k.z }, 0.04f, 0.04f, 8);
        }
}

Picture::Logo logoFor (const juce::Image& image, int version)
{
    Picture::Logo l;
    if (! image.isValid()) return l;
    l.width = image.getWidth();
    l.height = image.getHeight();
    l.version = version;
    l.rgba.resize ((size_t) l.width * (size_t) l.height * 4);
    const juce::Image::BitmapData d (image, juce::Image::BitmapData::readOnly);
    double light = 0.0, weight = 0.0;
    bool clear = false;                       // some of it is see-through
    for (int y = 0; y < l.height; ++y)
        for (int x = 0; x < l.width; ++x)
        {
            const auto c = d.getPixelColour (x, y);
            auto* p = l.rgba.data() + ((size_t) y * (size_t) l.width + (size_t) x) * 4;
            p[0] = c.getRed(); p[1] = c.getGreen(); p[2] = c.getBlue(); p[3] = c.getAlpha();
            light += c.getPerceivedBrightness() * c.getFloatAlpha();
            weight += c.getFloatAlpha();
            clear = clear || c.getAlpha() < 128;
        }
    if (clear && weight > 0.0 && light / weight < 0.22)
        for (size_t i = 0; i + 3 < l.rgba.size(); i += 4) l.rgba[i] = l.rgba[i + 1] = l.rgba[i + 2] = 235;
    return l;
}

void finishScene (Scene& scene, double bandSeconds, double boredSeconds, float bored)
{
    auto& out = scene.picture.triangles;
    if (scene.showKit) out.insert (out.end(), scene.kit.begin(), scene.kit.end());
    const auto& figures = BandFigures::get();
    Mesh m { out };
    double ownTime = 0.0;                    // (not all looking at their watches at once)
    for (const auto& f : scene.band)
    {
        ownTime += 4.3;
        const auto plays = (Plays) f.plays;
        if (! figures.there()) { person (m, f.at, plays == Plays::Bass ? Plays::Guitar : plays); continue; }
        const auto clip = plays == Plays::Mic ? BandFigures::Clip::Sing : plays == Plays::Guitar ? BandFigures::Clip::Guitar
                        : plays == Plays::Bass ? BandFigures::Clip::Bass : BandFigures::Clip::Drums;
        figures.add (out, clip, bandSeconds, f.at, f.mirrored, {}, boredSeconds + ownTime, bored);
    }
}

void fly (Look& look, double seconds, float dt)
{
    // it starts from any view: the same place, said as turned from the audience's
    if (look.view == View::Side) { look.yaw += 60.0f; look.pitch += 8.0f; }
    else if (look.view == View::Top) look.pitch += 75.0f;
    else if (look.view == View::Drummer) { look.yaw += 174.0f; look.pitch += 7.5f; }
    look.view = View::Audience;
    look.yaw = std::remainder (look.yaw, 360.0f);

    const double w = juce::MathConstants<double>::twoPi;
    Look to;
    to.yaw = 36.0f * (float) std::sin (w * seconds / 40.0);
    to.pitch = 3.0f + 3.5f * (float) std::sin (w * seconds / 13.0);
    to.zoom = 0.78f + 0.10f * (float) std::cos (w * seconds / 19.0);
    to.pan = { 0.0f, -0.15f, 0.4f };
    const float near1 = 1.0f - std::exp (-juce::jlimit (0.0f, 0.25f, dt) / 0.9f);
    look.yaw += (to.yaw - look.yaw) * near1;
    look.pitch += (to.pitch - look.pitch) * near1;
    look.zoom += (to.zoom - look.zoom) * near1;
    look.pan = look.pan + (to.pan - look.pan) * near1;
}

//==============================================================================
Camera cameraFor (const Look& look, Size s, float width, float height)
{
    const float aspect = juce::jlimit (0.3f, 5.0f, width / juce::jmax (1.0f, height));
    Camera c;
    V3 target { 0.0f, 1.45f, -s.depth * 0.5f };
    float yaw = 0.0f, pitch = 3.0f, across = s.width * 1.04f, high = 4.3f, dist = 0.0f;
    c.fovDeg = 36.0f;
    switch (look.view)
    {
        case View::Audience: break;
        case View::Side: yaw = 60.0f; pitch = 11.0f; target.y = 1.2f; break;
        case View::Top: pitch = 78.0f; target.y = 0.0f; high = s.depth * 1.25f; break;
        case View::Drummer:
            c.fovDeg = 62.0f;
            target = { 0.0f, 1.0f, 0.5f };
            yaw = 174.0f;
            pitch = 10.5f;
            dist = s.depth + 0.35f;
            break;
    }
    yaw += look.yaw;
    pitch = juce::jlimit (-2.0f, 88.0f, pitch + look.pitch);
    if (dist == 0.0f)
    {
        // the whole stage fits, whatever the view's shape
        const float t = std::tan (juce::degreesToRadians (c.fovDeg * 0.5f));
        dist = juce::jmax (across * 0.5f / (t * aspect), high * 0.5f / t) + (look.view == View::Top ? 1.0f : s.depth * 0.5f);
    }
    dist *= juce::jlimit (0.25f, 2.5f, look.zoom);
    const float y = juce::degreesToRadians (yaw), p = juce::degreesToRadians (pitch);
    target = target + look.pan;
    c.target = target;
    c.eye = target + V3 { std::sin (y) * std::cos (p), std::sin (p), std::cos (y) * std::cos (p) } * dist;
    return c;
}

Lens::Lens (const Camera& c, float width, float height) : eye (c.eye), w (juce::jmax (1.0f, width)), h (juce::jmax (1.0f, height))
{
    f = norm (c.target - c.eye);
    r = norm (cross (f, { 0, 1, 0 }));
    u = cross (r, f);
    k = h * 0.5f / std::tan (juce::degreesToRadians (c.fovDeg * 0.5f));       // pixels per metre at a metre
}

bool Lens::project (V3 p, juce::Point<float>& out) const
{
    const V3 d = p - eye;
    const float z = dot (d, f);
    if (z < 0.1f) return false;
    out = { w * 0.5f + k * dot (d, r) / z, h * 0.5f - k * dot (d, u) / z };
    return true;
}

Lens::Ray Lens::through (juce::Point<float> p) const
{
    return { eye, norm (f + r * ((p.x - w * 0.5f) / k) + u * ((h * 0.5f - p.y) / k)) };
}

float Lens::metresPerPixel (V3 p) const { return juce::jmax (0.1f, dot (p - eye, f)) / k; }

bool Lens::onFloor (juce::Point<float> p, V3& out) const
{
    const auto ray = through (p);
    if (ray.dir.y > -0.005f) return false;
    out = ray.from + ray.dir * (-ray.from.y / ray.dir.y);
    return true;
}

bool Lens::onSurface (juce::Point<float> p, Size s, V3& out) const
{
    const auto ray = through (p);
    float best = 1.0e9f;
    if (ray.dir.y < -0.005f) best = -ray.from.y / ray.dir.y;
    if (ray.dir.z < -0.005f && ray.from.z > -s.depth)
        best = juce::jmin (best, (-s.depth - ray.from.z) / ray.dir.z);
    if (best > 40.0f) return false;
    out = ray.from + ray.dir * best;
    out.y = juce::jlimit (0.0f, 6.0f, out.y);
    return true;
}

bool Lens::onPlane (juce::Point<float> p, V3 at, V3 normal, V3& out) const
{
    const auto ray = through (p);
    const float d = dot (ray.dir, normal);
    if (std::abs (d) < 0.02f) return false;
    const float t = dot (at - ray.from, normal) / d;
    if (t < 0.05f || t > 80.0f) return false;
    out = ray.from + ray.dir * t;
    return true;
}

bool Lens::alongLine (juce::Point<float> p, V3 at, V3 direction, float& metres) const
{
    // the nearest the line of sight comes to the line
    const auto ray = through (p);
    const V3 d = norm (direction), w0 = at - ray.from;
    const float b = dot (d, ray.dir), den = 1.0f - b * b;
    if (den < 0.01f) return false;
    metres = juce::jlimit (-40.0f, 40.0f, (b * dot (ray.dir, w0) - dot (d, w0)) / den);
    return true;
}


juce::String whatIsAt (const Show& show, const Lens::Ray& ray, V3& out)
{
    const auto& vs = show.visual;
    const auto s = stageSize (vs);
    float best = 8.0f;
    juce::String what = "the air";
    auto take = [&] (float t, const juce::String& name) { if (t > 0.1f && t < best) { best = t; what = name; } };
    if (ray.dir.y < -0.005f)
    {
        const float t = -ray.from.y / ray.dir.y;
        if (t < 40.0f) { best = 40.0f; take (t, "the floor"); }
    }
    if (ray.dir.z < -0.005f && ray.from.z > -s.depth)
        if (const float t = (-s.depth - ray.from.z) / ray.dir.z; t < 40.0f)
        {
            if (what == "the air") best = 40.0f;
            take (t, "the back wall");
        }
    // someone standing there: a post as wide and as high as a person
    auto post = [&] (V3 at, float radius, float height, const juce::String& name)
    {
        const V3 o = ray.from - at;
        const float a = ray.dir.x * ray.dir.x + ray.dir.z * ray.dir.z, b = o.x * ray.dir.x + o.z * ray.dir.z, c = o.x * o.x + o.z * o.z - radius * radius;
        const float disc = b * b - a * c;
        if (a < 1.0e-5f || disc < 0.0f) return;
        const float t = (-b - std::sqrt (disc)) / a;
        if (const float y = o.y + ray.dir.y * t; y >= 0.0f && y <= height) take (t, name);
    };
    if (vs.showBand)
        for (const auto& b : bandPlaces (vs, s)) post (b.at, 0.28f, b.plays == Plays::Drums ? 1.45f : 1.8f, b.name);
    if (vs.showDrums) post ({ xOf (vs.drumX, s), 0, zOf (kKitDepth, s) + 0.1f }, 0.75f, 0.95f, "the drums");
    out = ray.from + ray.dir * best;
    return what;
}

//==============================================================================
const std::vector<NamedDepth>& namedDepths()
{
    static const std::vector<NamedDepth> d { { 0.04f, "at the back wall" }, { 0.14f, "behind the drums" }, { 0.36f, "beside the drums" }, { 0.52f, "in the middle of the stage" },
                                             { 0.72f, "beside the band" }, { 0.97f, "at the front edge" }, { 1.25f, "in front of the stage" } };
    return d;
}

juce::String depthName (float depth)
{
    const NamedDepth* best = nullptr;
    for (const auto& n : namedDepths())
        if (best == nullptr || std::abs (n.depth - depth) < std::abs (best->depth - depth)) best = &n;
    return best->name;
}

juce::String snapPlace (const Show& show, const std::vector<int>& dragged, float& x, float& depth, Size s, bool across, bool deep, float reach)
{
    juce::StringArray what;
    // across: opposite another light (where its mirror image would stand), the middle, or in line with another light
    float bestX = reach / s.width;
    juce::String wordX;
    float toX = x;
    auto tryX = [&] (float to, const juce::String& words)
    {
        if (const float off = std::abs (x - to); off < bestX) { bestX = off; toX = to; wordX = words; }
    };
    tryX (0.5f, "in the middle");
    for (int i = 0; i < (int) show.fixtures.size(); ++i)
    {
        if (std::find (dragged.begin(), dragged.end(), i) != dragged.end()) continue;
        const auto& f = show.fixtures[(size_t) i];
        if (std::abs (f.x - 0.5f) < 0.02f) continue;
        tryX (1.0f - f.x, "opposite " + f.name);
        tryX (f.x, "in line with " + f.name);
    }
    if (across && wordX.isNotEmpty()) { x = toX; what.add (wordX); }

    float bestD = reach / s.depth;
    juce::String wordD;
    float toD = depth;
    for (const auto& n : namedDepths())
        if (const float off = std::abs (depth - n.depth); off < bestD) { bestD = off; toD = n.depth; wordD = n.name; }
    for (int i = 0; i < (int) show.fixtures.size(); ++i)
    {
        if (std::find (dragged.begin(), dragged.end(), i) != dragged.end()) continue;
        const auto& f = show.fixtures[(size_t) i];
        const auto* t = show.typeOf (f);
        if (t == nullptr) continue;
        const float d = depthOf (f, *t);
        if (const float off = std::abs (depth - d); off < bestD) { bestD = off; toD = d; wordD = "level with " + f.name; }
    }
    if (deep && wordD.isNotEmpty()) { depth = toD; what.add (wordD); }
    return what.joinIntoString (", ");
}

juce::String snapHeight (float& metres, float reach)
{
    for (const auto& [at, words] : { std::pair (0.0f, "on the floor"), std::pair (1.7f, "on a stand"), std::pair (3.0f, "on the truss") })
        if (std::abs (metres - at) < reach) { metres = at; return words; }
    return {};
}

void settlePlace (Fixture& f, const FixtureType& t, const VisualSettings& vs)
{
    if (f.depth < 0.0f) return;
    const auto s = stageSize (vs);
    const V3 pointed = fixedDirection (f, t, s);
    const juce::ScopeGuard keep { [&] { if (! isHead (t) && length (fixedDirection (f, t, s) - pointed) > 0.02f) setDirection (f, t, pointed, s); } };
    f.behindDrums = f.depth < kKitDepth - 0.05f && std::abs (xOf (f.x, s) - xOf (vs.drumX, s)) < 1.8f;
    if (f.faceBand && f.depth < 0.95f) f.faceBand = false;
}


//==============================================================================
// a moving head's turn from the spots it was aimed at

bool spotPlace (const Show& show, const juce::String& position, V3& at, bool& isDirection)
{
    const auto n = position.toLowerCase();
    isDirection = false;
    const auto s = stageSize (show.visual);
    const auto band = bandPlaces (show.visual, s);
    auto who = [&band] (Plays p, V3& out) { for (const auto& b : band) if (b.plays == p) { out = b.at; return true; } return false; };
    V3 base;
    if (n.contains ("sing") || n.contains ("vocal") || n.contains ("vox"))
    {
        if (! who (Plays::Mic, base)) return false;
        at = base + V3 { 0.0f, 1.6f, 0.0f };                  // their face, a little above the mic
        return true;
    }
    if (n.contains ("drum"))
    {
        if (! who (Plays::Drums, base)) base = V3 { xOf (show.visual.drumX, s), 0.0f, zOf (kKitDepth, s) - 0.36f };
        at = base + V3 { 0.0f, 1.0f, 0.0f };                  // the kit, about at the drummer's chest
        return true;
    }
    if (n.contains ("guitar") || n.contains ("bass"))
    {
        // (the left and right the audience sees, as the stage view stands them)
        const bool right = n.endsWith (" r") || n.contains ("right") || n.contains ("bass");
        if (! who (right ? Plays::Bass : Plays::Guitar, base)) return false;
        at = base + V3 { 0.0f, 1.3f, 0.0f };                  // that player's chest
        return true;
    }
    if (n.contains ("up") || n.contains ("sky")) { at = { 0.0f, 1.0f, 0.0f }; isDirection = true; return true; }
    return false;
}

std::vector<HeadFitSpot> headFitSpots (const Show& show, int fixture)
{
    std::vector<HeadFitSpot> out;
    if (! juce::isPositiveAndBelow (fixture, (int) show.fixtures.size())) return out;
    const auto& f = show.fixtures[(size_t) fixture];
    auto cal = f.cal;
    cal.rangePaused = false;   // what's sent as the show plays it (the aims are kept that way)
    const bool standing = bodyAxis (f).y > 0.5f;
    for (const auto& name : show.headPositions)
    {
        const auto it = f.aims.find (name);
        if (it == f.aims.end()) continue;
        HeadFitSpot sp;
        sp.name = name;
        if (! spotPlace (show, name, sp.at, sp.direction)) continue;
        if (sp.direction && ! standing) continue;
        sp.pan = (float) cal.sentPan ((float) it->second.pan);
        sp.tilt = (float) cal.sentTilt ((float) it->second.tilt);
        out.push_back (sp);
    }
    return out;
}

namespace
{
    constexpr double kDeg = juce::MathConstants<double>::pi / 180.0;
    constexpr double kGoodRms = 2.0, kGoodWorst = 4.0;     // degrees: a fit to use
    constexpr double kRangeSpread = 0.08, kAngleSpread = 2.5;   // what the spots must tell (for 1 degree of aiming error)

    struct D3 { double x = 0.0, y = 0.0, z = 0.0; };
    D3 d3 (V3 v) { return { v.x, v.y, v.z }; }

    /** Pan then tilt, each as the angle (degrees) for the value sent: a * sent + b. A negative a: turned round. */
    using FitParams = std::array<double, 4>;

    /** The head's axes, and for each spot where it should point and what was sent there. */
    struct FitProblem
    {
        D3 axis, across, front { 0.0, 0.0, 1.0 };
        std::vector<D3> want;
        std::vector<double> pan, tilt;
        double panMean = 128.0, tiltMean = 128.0;
        int size() const { return (int) want.size(); }
        D3 dir (int i, const FitParams& p) const
        {
            const double ph = (p[0] * pan[(size_t) i] + p[1]) * kDeg, th = (p[2] * tilt[(size_t) i] + p[3]) * kDeg;
            const double ct = std::cos (th), st = std::sin (th), cp = std::cos (ph), sp = std::sin (ph);
            return { axis.x * ct + (across.x * sp + front.x * cp) * st, axis.y * ct + (across.y * sp + front.y * cp) * st,
                     axis.z * ct + (across.z * sp + front.z * cp) * st };
        }
    };

    void residuals (const FitProblem& pr, const FitParams& p, std::vector<double>& r)
    {
        r.resize ((size_t) pr.size() * 3);
        for (int i = 0; i < pr.size(); ++i)
        {
            const auto d = pr.dir (i, p);
            const auto& w = pr.want[(size_t) i];
            r[(size_t) i * 3] = d.x - w.x; r[(size_t) i * 3 + 1] = d.y - w.y; r[(size_t) i * 3 + 2] = d.z - w.z;
        }
    }

    double costOf (const FitProblem& pr, const FitParams& p)
    {
        std::vector<double> r;
        residuals (pr, p, r);
        double c = 0.0;
        for (double v : r) c += v * v;
        return c;
    }

    /** Degrees between where it points and each spot: the root mean square, the worst and which spot that is. */
    std::tuple<double, double, int> errorsOf (const FitProblem& pr, const FitParams& p)
    {
        double sum = 0.0, worst = 0.0;
        int at = 0;
        for (int i = 0; i < pr.size(); ++i)
        {
            const auto d = pr.dir (i, p);
            const auto& w = pr.want[(size_t) i];
            const double c = d.x * w.x + d.y * w.y + d.z * w.z;
            const D3 x { d.y * w.z - d.z * w.y, d.z * w.x - d.x * w.z, d.x * w.y - d.y * w.x };
            const double deg = std::atan2 (std::sqrt (x.x * x.x + x.y * x.y + x.z * x.z), c) / kDeg;
            sum += deg * deg;
            if (deg > worst) { worst = deg; at = i; }
        }
        return { std::sqrt (sum / juce::jmax (1, pr.size())), worst, at };
    }

    /** A x = b for a small n x n A (row by row); false when it's singular. */
    bool solveSmall (std::vector<double> A, std::vector<double> b, int n, std::vector<double>& x)
    {
        double scale = 0.0;
        for (double v : A) scale = juce::jmax (scale, std::abs (v));
        if (scale <= 0.0) return false;
        for (int c = 0; c < n; ++c)
        {
            int piv = c;
            for (int r = c + 1; r < n; ++r) if (std::abs (A[(size_t) (r * n + c)]) > std::abs (A[(size_t) (piv * n + c)])) piv = r;
            if (std::abs (A[(size_t) (piv * n + c)]) < 1.0e-12 * scale) return false;
            if (piv != c) { for (int k = 0; k < n; ++k) std::swap (A[(size_t) (c * n + k)], A[(size_t) (piv * n + k)]); std::swap (b[(size_t) c], b[(size_t) piv]); }
            for (int r = c + 1; r < n; ++r)
            {
                const double m = A[(size_t) (r * n + c)] / A[(size_t) (c * n + c)];
                for (int k = c; k < n; ++k) A[(size_t) (r * n + k)] -= m * A[(size_t) (c * n + k)];
                b[(size_t) r] -= m * b[(size_t) c];
            }
        }
        x.assign ((size_t) n, 0.0);
        for (int r = n - 1; r >= 0; --r)
        {
            double v = b[(size_t) r];
            for (int k = r + 1; k < n; ++k) v -= A[(size_t) (r * n + k)] * x[(size_t) k];
            x[(size_t) r] = v / A[(size_t) (r * n + r)];
        }
        return true;
    }

    /** JᵀJ and Jᵀr over the free numbers (central differences). */
    void normalEquations (const FitProblem& pr, const FitParams& p, const std::vector<int>& free, std::vector<double>& A, std::vector<double>& g)
    {
        const int nf = (int) free.size(), m = pr.size() * 3;
        std::vector<double> r, rp, rm, J ((size_t) (m * nf));
        residuals (pr, p, r);
        for (int k = 0; k < nf; ++k)
        {
            const int j = free[(size_t) k];
            const double h = 1.0e-6 * juce::jmax (1.0, std::abs (p[(size_t) j]));
            auto up = p, down = p;
            up[(size_t) j] += h; down[(size_t) j] -= h;
            residuals (pr, up, rp);
            residuals (pr, down, rm);
            for (int i = 0; i < m; ++i) J[(size_t) (i * nf + k)] = (rp[(size_t) i] - rm[(size_t) i]) / (2.0 * h);
        }
        A.assign ((size_t) (nf * nf), 0.0);
        g.assign ((size_t) nf, 0.0);
        for (int i = 0; i < m; ++i)
            for (int k = 0; k < nf; ++k)
            {
                g[(size_t) k] += J[(size_t) (i * nf + k)] * r[(size_t) i];
                for (int l = 0; l < nf; ++l) A[(size_t) (k * nf + l)] += J[(size_t) (i * nf + k)] * J[(size_t) (i * nf + l)];
            }
    }

    FitParams levenberg (const FitProblem& pr, FitParams p, const std::vector<int>& free)
    {
        const int nf = (int) free.size();
        double cost = costOf (pr, p), lambda = 1.0e-3;
        std::vector<double> A, g, M, d;
        for (int it = 0; it < 200; ++it)
        {
            normalEquations (pr, p, free, A, g);
            bool stepped = false, small = false;
            while (lambda < 1.0e10)
            {
                M = A;
                for (int k = 0; k < nf; ++k) M[(size_t) (k * nf + k)] += lambda * juce::jmax (A[(size_t) (k * nf + k)], 1.0e-12);
                std::vector<double> minusG (g);
                for (auto& v : minusG) v = -v;
                if (solveSmall (M, minusG, nf, d))
                {
                    auto q = p;
                    for (int k = 0; k < nf; ++k) q[(size_t) free[(size_t) k]] += d[(size_t) k];
                    if (const double c = costOf (pr, q); c < cost)
                    {
                        small = cost - c < 1.0e-15 + 1.0e-10 * cost;
                        p = q; cost = c; stepped = true;
                        lambda = juce::jmax (1.0e-9, lambda * 0.3);
                        break;
                    }
                }
                lambda *= 10.0;
            }
            if (! stepped || small) break;
        }
        return p;
    }

    /** Where to start: the best few of a grid over each axis's range (or the one it has) and its angle at the middle of
        what was sent, with the pan turned one way round (sign 1) or the other (-1). */
    std::vector<FitParams> gridStarts (const FitProblem& pr, const FitParams& now, bool fitPan, bool fitTilt, int panSign, int keep)
    {
        struct Combo { double a, b; };
        std::vector<Combo> pans, tilts;
        std::vector<double> panR, tiltR;
        if (fitPan) for (double r = 180.0; r <= 720.5; r += 60.0) panR.push_back (r); else panR.push_back (std::abs (now[0]) * 255.0);
        if (fitTilt) for (double r = 90.0; r <= 360.5; r += 45.0) tiltR.push_back (r); else tiltR.push_back (std::abs (now[2]) * 255.0);
        for (double r : panR)
            for (double c = -180.0; c < 180.0; c += 7.5) { const double a = panSign * r / 255.0; pans.push_back ({ a, c - a * pr.panMean }); }
        for (int sign : { 1, -1 })
            for (double r : tiltR)
                for (double c = -180.0; c < 180.0; c += 7.5) { const double a = sign * r / 255.0; tilts.push_back ({ a, c - a * pr.tiltMean }); }
        const int n = pr.size();
        std::vector<double> A ((size_t) n), B ((size_t) n), C ((size_t) n), P (pans.size() * (size_t) n), ct ((size_t) n), st ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const auto& w = pr.want[(size_t) i];
            A[(size_t) i] = pr.axis.x * w.x + pr.axis.y * w.y + pr.axis.z * w.z;
            B[(size_t) i] = pr.across.x * w.x + pr.across.y * w.y + pr.across.z * w.z;
            C[(size_t) i] = pr.front.x * w.x + pr.front.y * w.y + pr.front.z * w.z;
        }
        for (size_t j = 0; j < pans.size(); ++j)
            for (int i = 0; i < n; ++i)
            {
                const double ph = (pans[j].a * pr.pan[(size_t) i] + pans[j].b) * kDeg;
                P[j * (size_t) n + (size_t) i] = std::sin (ph) * B[(size_t) i] + std::cos (ph) * C[(size_t) i];
            }
        std::vector<std::pair<double, FitParams>> best;
        for (const auto& t : tilts)
        {
            for (int i = 0; i < n; ++i)
            {
                const double th = (t.a * pr.tilt[(size_t) i] + t.b) * kDeg;
                ct[(size_t) i] = std::cos (th); st[(size_t) i] = std::sin (th);
            }
            for (size_t j = 0; j < pans.size(); ++j)
            {
                double cost = 0.0;
                for (int i = 0; i < n; ++i) cost += 1.0 - (ct[(size_t) i] * A[(size_t) i] + st[(size_t) i] * P[j * (size_t) n + (size_t) i]);
                if ((int) best.size() < keep || cost < best.back().first)
                {
                    const std::pair<double, FitParams> e { cost, { pans[j].a, pans[j].b, t.a, t.b } };
                    best.insert (std::upper_bound (best.begin(), best.end(), e, [] (const auto& x, const auto& y) { return x.first < y.first; }), e);
                    if ((int) best.size() > keep) best.pop_back();
                }
            }
        }
        std::vector<FitParams> out;
        for (const auto& [c, p] : best) out.push_back (p);
        return out;
    }

    struct Solved { FitParams p {}; double cost = 1.0e30; };

    /** The best fit with the pan one way round, and the best with it the other way round. */
    std::pair<Solved, Solved> solveBoth (const FitProblem& pr, const FitParams& now, bool fitPan, bool fitTilt)
    {
        std::vector<int> free;
        if (fitPan) free.push_back (0);
        free.push_back (1);
        if (fitTilt) free.push_back (2);
        free.push_back (3);
        Solved pos, neg;
        for (int sign : { 1, -1 })
            for (const auto& start : gridStarts (pr, now, fitPan, fitTilt, sign, 10))
            {
                const auto p = levenberg (pr, start, free);
                const double c = costOf (pr, p);
                auto& into = p[0] >= 0.0 ? pos : neg;
                if (c < into.cost) into = { p, c };
            }
        return { pos, neg };
    }

    /** How well the spots tell each number, for a degree of aiming error: the ranges' spread (a part of them) and the
        angles' at the middle of what was sent (degrees). ok false: they can't tell at all. */
    struct Spread { bool ok = false; double panRange = 0.0, tiltRange = 0.0, panAngle = 0.0, tiltAngle = 0.0; };
    Spread spreadOf (const FitProblem& pr, const FitParams& p, bool fitPan, bool fitTilt)
    {
        std::vector<int> free;
        if (fitPan) free.push_back (0);
        free.push_back (1);
        if (fitTilt) free.push_back (2);
        free.push_back (3);
        const int nf = (int) free.size();
        std::vector<double> A, g;
        normalEquations (pr, p, free, A, g);
        // the covariance: (JᵀJ)⁻¹ for a degree (in radians, as the residuals are) of error at every spot
        std::array<std::array<double, 4>, 4> cov {};
        for (int k = 0; k < nf; ++k)
        {
            std::vector<double> e ((size_t) nf, 0.0), x;
            e[(size_t) k] = 1.0;
            if (! solveSmall (A, e, nf, x)) return {};
            for (int l = 0; l < nf; ++l) cov[(size_t) free[(size_t) l]][(size_t) free[(size_t) k]] = x[(size_t) l] * kDeg * kDeg;
        }
        Spread s;
        s.ok = true;
        s.panRange = std::sqrt (juce::jmax (0.0, cov[0][0])) / juce::jmax (1.0e-9, std::abs (p[0]));
        s.tiltRange = std::sqrt (juce::jmax (0.0, cov[2][2])) / juce::jmax (1.0e-9, std::abs (p[2]));
        auto angle = [&cov] (int a, int b, double m) { return std::sqrt (juce::jmax (0.0, m * m * cov[(size_t) a][(size_t) a] + cov[(size_t) b][(size_t) b] + 2.0 * m * cov[(size_t) a][(size_t) b])); };
        s.panAngle = angle (0, 1, pr.panMean);
        s.tiltAngle = angle (2, 3, pr.tiltMean);
        return s;
    }

    /** A calibration as the fit's numbers. */
    FitParams paramsOf (const Calibration& k)
    {
        auto axis = [] (float range, bool inv, int off) { const double a = (inv ? -1.0 : 1.0) * range / 255.0; return std::pair (a, -a * (off + (inv ? 127.0 : 128.0))); };
        const auto [ap, bp] = axis (k.panRange, k.panInvert, k.panOffset);
        const auto [at, bt] = axis (k.tiltRange, k.tiltInvert, k.tiltOffset);
        return { ap, bp, at, bt };
    }

    /** The offset for an axis's numbers (look 128 at the angle 0: sent = look + offset, or 255 - look + offset turned round). */
    double offsetOf (double a, double b) { return -b / a - (a < 0.0 ? 127.0 : 128.0); }
}

HeadFit fitHead (const Fixture& f, const FixtureType& t, Size size, const std::vector<HeadFitSpot>& spots)
{
    HeadFit out;
    out.cal = f.cal;
    FitProblem pr;
    pr.axis = d3 (bodyAxis (f));
    const double aim = juce::degreesToRadians ((double) f.aim);
    pr.across = { std::cos (aim), std::sin (aim), 0.0 };
    const V3 place = placeOf (f, t, size);
    std::vector<juce::String> names;
    for (const auto& sp : spots)
    {
        const V3 to = sp.direction ? sp.at : sp.at - place;
        if (length (to) < 0.3f) continue;     // (a spot right at the head tells nothing)
        pr.want.push_back (d3 (norm (to)));
        pr.pan.push_back (sp.pan);
        pr.tilt.push_back (sp.tilt);
        names.push_back (sp.name);
    }
    out.spots = pr.size();
    if (pr.size() < 3) { out.verdict = HeadFit::Verdict::tooFew; return out; }
    // spots in a line from the head point it one way: that tells nothing to check against (two ways at least)
    {
        std::vector<D3> ways;
        for (const auto& w : pr.want)
            if (std::none_of (ways.begin(), ways.end(), [&w] (const D3& o) { return o.x * w.x + o.y * w.y + o.z * w.z > std::cos (3.0 * kDeg); }))
                ways.push_back (w);
        if (ways.size() < 2) { out.verdict = HeadFit::Verdict::unclear; return out; }
    }
    pr.panMean = std::accumulate (pr.pan.begin(), pr.pan.end(), 0.0) / pr.size();
    pr.tiltMean = std::accumulate (pr.tilt.begin(), pr.tilt.end(), 0.0) / pr.size();
    const auto now = paramsOf (f.cal);

    // the ranges too, unless the spots can't tell them (close together, or in a line): then the ranges it has
    bool fitPan = true, fitTilt = true;
    auto [pos, neg] = solveBoth (pr, now, true, true);
    auto best = pos.cost <= neg.cost ? pos : neg;
    auto spread = spreadOf (pr, best.p, true, true);
    if (! spread.ok || spread.panRange > kRangeSpread || spread.tiltRange > kRangeSpread)
    {
        fitPan = spread.ok && spread.panRange <= kRangeSpread;
        fitTilt = spread.ok && spread.tiltRange <= kRangeSpread;
        std::tie (pos, neg) = solveBoth (pr, now, fitPan, fitTilt);
        best = pos.cost <= neg.cost ? pos : neg;
        spread = spreadOf (pr, best.p, fitPan, fitTilt);
    }
    out.panRangeFound = fitPan;
    out.tiltRangeFound = fitTilt;
    if (! spread.ok || spread.panAngle > kAngleSpread || spread.tiltAngle > kAngleSpread) { out.verdict = HeadFit::Verdict::unclear; return out; }

    // which way round the pan goes: when the other way fits as well, the spots can't tell (it stays as it was)
    const auto& other = best.p[0] >= 0.0 ? neg : pos;
    out.panInvertFound = true;
    if (other.cost < 1.0e29)
        if (const auto [orms, oworst, oat] = errorsOf (pr, other.p); orms <= kGoodRms && oworst <= kGoodWorst)
        {
            out.panInvertFound = false;
            if ((best.p[0] < 0.0) != f.cal.panInvert) best = other;
        }

    // of the ways that point it alike (half a turn of pan with the tilt mirrored, a whole turn of pan), the one with
    // the smallest offsets: look 128 nearest the middle of what the head can be sent, so the looks reach furthest
    FitParams pick = best.p;
    double pickScore = 1.0e30;
    for (int k = -4; k <= 4; ++k)
    {
        FitParams q = best.p;
        q[1] += 180.0 * k;
        if (k % 2 != 0) { q[2] = -q[2]; q[3] = -q[3]; }
        const double op = offsetOf (q[0], q[1]), ot = offsetOf (q[2], q[3]);
        if (std::abs (op) > 255.0 || std::abs (ot) > 255.0) continue;
        if (const double score = std::abs (op * q[0]) + std::abs (ot * q[2]); score < pickScore) { pickScore = score; pick = q; }
    }
    const double panRange = std::abs (pick[0]) * 255.0, tiltRange = std::abs (pick[2]) * 255.0;
    if (pickScore > 1.0e29 || panRange < 89.0 || panRange > 721.0 || tiltRange < 89.0 || tiltRange > 361.0)
    {
        out.verdict = HeadFit::Verdict::poor;   // (nothing a head can be)
        const auto [rms, worst, at] = errorsOf (pr, best.p);
        out.rms = (float) rms; out.worst = (float) worst; out.worstSpot = names[(size_t) at];
        return out;
    }
    auto& k = out.cal;
    k.panRange = (float) juce::jlimit (90.0, 720.0, panRange);
    k.tiltRange = (float) juce::jlimit (90.0, 360.0, tiltRange);
    k.panInvert = pick[0] < 0.0;
    k.tiltInvert = pick[2] < 0.0;
    k.panOffset = juce::roundToInt (offsetOf (pick[0], pick[1]));
    k.tiltOffset = juce::roundToInt (offsetOf (pick[2], pick[3]));
    k.panCentre = k.tiltCentre = 128;
    // how well it fits, with the offsets in whole steps as they're sent
    const auto [rms, worst, at] = errorsOf (pr, paramsOf (k));
    out.rms = (float) rms;
    out.worst = (float) worst;
    out.worstSpot = names[(size_t) at];
    out.verdict = rms <= kGoodRms && worst <= kGoodWorst ? HeadFit::Verdict::good : HeadFit::Verdict::poor;
    return out;
}

} // namespace sl::stage3d
