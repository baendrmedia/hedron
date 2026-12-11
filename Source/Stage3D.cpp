#include "Stage3D.h"
#include "LookPreview.h"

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
        if (const V3 d = V3 { xOf (f.aimX, s), f.aimHeight, zOf (f.aimDepth, s) } - place; length (d) > 0.05f) return norm (d);
    const V3 base = bodyAxis (f);
    if (f.faceAudience) return norm ({ base.x * 0.5f, -0.10f, 1.0f });
    if (f.faceBand) return norm ({ base.x, 0.15f, -1.0f });
    if (f.behindDrums) return norm ({ base.x, base.y, 0.55f });       // up and over the drummer
    return norm ({ base.x, base.y, 0.25f });
}

V3 directionOf (const Fixture& f, const FixtureType& t, const DmxFrame& frame, Size s)
{
    auto value = [&] (ChannelKind k) -> int
    {
        const int i = t.indexOfKind (k), ch = f.firstChannel() + i;
        return i < 0 ? -1 : juce::isPositiveAndBelow (ch, kChannels) ? (int) frame[(size_t) ch] : 0;
    };
    const int pan = value (ChannelKind::Pan), tilt = value (ChannelKind::Tilt);
    if (pan < 0 && tilt < 0) return fixedDirection (f, t, s);

    // a moving head: tilt swings the beam away from the way it stands, pan turns that swing round (0 = to the audience)
    const auto a = headAngles (f.cal, pan, tilt);
    const float th = juce::degreesToRadians (a.tilt), ph = juce::degreesToRadians (a.pan), aim = juce::degreesToRadians (f.aim);
    const V3 across { std::cos (aim), std::sin (aim), 0.0f }, front { 0.0f, 0.0f, 1.0f };
    return norm (bodyAxis (f) * std::cos (th) + across * (std::sin (th) * std::sin (ph)) + front * (std::sin (th) * std::cos (ph)));
}

/** Where a line from a place meets the floor or the back wall, at most 7 m out. */
static V3 landing (V3 from, V3 dir, Size s)
{
    float t = 7.0f;
    if (dir.y < -1.0e-3f) t = juce::jmin (t, -from.y / dir.y);
    if (dir.z < -1.0e-3f) t = juce::jmin (t, (-s.depth - from.z) / dir.z);
    return from + dir * juce::jmax (0.3f, t);
}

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
static V3 linear (juce::Colour c)
{
    return { std::pow (c.getFloatRed(), 2.2f), std::pow (c.getFloatGreen(), 2.2f), std::pow (c.getFloatBlue(), 2.2f) };
}

namespace
{
struct Mesh
{
    std::vector<Vertex>& out;
    float r = 0.5f, g = 0.5f, b = 0.5f, glow = 0.0f;

    void colour (float R, float G, float B, float light = 0.0f) { r = R; g = G; b = B; glow = light; }
    void colour (V3 c, float light = 0.0f) { colour (c.x, c.y, c.z, light); }
    void tri (V3 a, V3 c, V3 d, V3 na, V3 nc, V3 nd)
    {
        for (const auto& [p, n] : { std::pair (a, na), std::pair (c, nc), std::pair (d, nd) })
            out.push_back ({ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, glow });
    }
    void quad (V3 a, V3 c, V3 d, V3 e)
    {
        const V3 n = norm (cross (c - a, d - a));
        tri (a, c, d, n, n, n);
        tri (a, d, e, n, n, n);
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

enum class Plays { Mic, Guitar, Drums };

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

/** The kit from the audience: a right-handed drummer's hi-hat and snare on the right (side = 1), as in the front view. */
void drumKit (Mesh& m, V3 c, float side)
{
    auto at = [&] (float x, float y, float z) { return c + V3 { x * side, y, z }; };
    auto drum = [&] (V3 a, V3 b, float r)
    {
        m.colour (0.20f, 0.06f, 0.06f);
        m.tube (a, b, r, r, 24, false);
        const V3 ax = norm (b - a);
        m.colour (0.62f, 0.62f, 0.60f);
        m.tube (b, b + ax * 0.012f, r, r, 24);
        m.tube (a, a - ax * 0.012f, r, r, 24);
    };
    drum (at (0, 0.31f, 0.10f), at (0, 0.31f, 0.58f), 0.30f);                 // kick
    drum (at (-0.22f, 0.66f, 0.20f), at (-0.24f, 0.88f, 0.14f), 0.17f);       // toms
    drum (at (0.22f, 0.66f, 0.20f), at (0.24f, 0.88f, 0.14f), 0.16f);
    drum (at (-0.62f, 0.30f, -0.10f), at (-0.62f, 0.64f, -0.10f), 0.21f);     // floor tom
    drum (at (0.46f, 0.55f, -0.10f), at (0.46f, 0.69f, -0.10f), 0.18f);       // snare
    for (const auto& y : { V3 { 0.82f, 0.88f, -0.02f }, V3 { 0.60f, 1.32f, 0.22f }, V3 { -0.70f, 1.22f, 0.10f }, V3 { -0.40f, 1.40f, 0.24f } })
    {
        const V3 top = at (y.x, y.y, y.z);
        m.colour (0.25f, 0.25f, 0.27f);
        m.tube ({ top.x, 0, top.z }, top, 0.012f, 0.012f, 6);
        m.colour (0.62f, 0.50f, 0.22f);
        m.tube (top, top + V3 { 0, 0.02f, 0.006f }, 0.22f, 0.03f, 20);
    }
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
    m.quad ({ -W - 20.0f, -0.7f, -D }, { W + 20.0f, -0.7f, -D }, { W + 20.0f, 12, -D }, { -W - 20.0f, 12, -D });   // (past the picture's edges)

    if (vs.showDrums)
    {
        const V3 kit { xOf (vs.drumX, s), 0, zOf (kKitDepth, s) };
        const float k = vs.drumLeftHanded ? -1.0f : 1.0f;
        drumKit (m, kit, k);
        if (vs.showBand) person (m, kit + V3 { 0.05f * k, 0, -0.38f }, Plays::Drums);
    }
    if (vs.showBand)
    {
        const float x = juce::jmin (1.6f, s.width * 0.18f);
        person (m, { 0, 0, zOf (0.76f, s) }, Plays::Mic);
        person (m, { -x, 0, zOf (0.66f, s) }, Plays::Guitar);
        person (m, { x, 0, zOf (0.66f, s) }, Plays::Guitar);
    }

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
                const bool upright = std::abs (std::sin (juce::degreesToRadians (f.rotation))) > 0.7f;
                const float len = (t->shape == FixtureShape::Bar ? 1.0f : 0.45f) * size;
                const V3 along = upright ? V3 { 0, 1, 0 } : V3 { 1, 0, 0 };
                const V3 c = upright && place.y < len * 0.5f + 0.05f ? V3 { place.x, len * 0.5f + 0.05f, place.z } : place;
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
                const V3 across = norm (cross (axis, { 0, 0, 1 })), pivot = place + axis * (0.36f * size);
                m.tube (place, place + axis * (0.14f * size), 0.14f * size, 0.14f * size, 4);
                for (float side : { -1.0f, 1.0f })
                    m.tube (place + axis * (0.14f * size) + across * (0.13f * side * size), pivot + across * (0.13f * side * size), 0.022f * size, 0.022f * size, 6);
                m.tube (pivot - dir * (0.13f * size), pivot + dir * (0.16f * size), 0.085f * size, 0.095f * size);
                b.pos = pivot + dir * (0.17f * size);
                b.halfAngleDeg = wide (5.0f);
                b.lens = 0.05f * size;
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
            pic.beams.push_back (b);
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

juce::String snapPlace (const Show& show, const std::vector<int>& dragged, float& x, float& depth, Size s, float reach)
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
    x = toX;
    if (wordX.isNotEmpty()) what.add (wordX);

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
    depth = toD;
    if (wordD.isNotEmpty()) what.add (wordD);
    return what.joinIntoString (", ");
}

juce::String snapHeight (float& metres, float reach)
{
    for (const auto& [at, words] : { std::pair (0.0f, "on the floor"), std::pair (1.7f, "on a stand"), std::pair (3.0f, "on the truss") })
        if (std::abs (metres - at) < reach) { metres = at; return words; }
    return {};
}

void settlePlace (Fixture& f, const VisualSettings& vs)
{
    if (f.depth < 0.0f) return;
    const auto s = stageSize (vs);
    f.behindDrums = f.depth < kKitDepth - 0.05f && std::abs (xOf (f.x, s) - xOf (vs.drumX, s)) < 1.8f;
    if (f.faceBand && f.depth < 0.95f) f.faceBand = false;
}

} // namespace sl::stage3d
