#include "BandFigures.h"

#if HEDRON_BAND_FIGURES
 #include "BinaryData.h"
#endif

namespace sl::stage3d
{

namespace
{
V3 turn (const float q[4], V3 v)
{
    const V3 u { q[0], q[1], q[2] };
    const V3 t = cross (u, v) * 2.0f;
    return v + t * q[3] + cross (u, t);
}
V3 turnBack (const float q[4], V3 v)
{
    const float c[] = { -q[0], -q[1], -q[2], q[3] };
    return turn (c, v);
}
V3 mix (V3 a, V3 b, float t) { return a * (1.0f - t) + b * t; }

// turns as quaternions x, y, z, w (what Pose::q holds)
struct Q { float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f; };
Q times (Q a, Q b)
{
    return { a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
             a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
}
Q inverse (Q a) { return { -a.x, -a.y, -a.z, a.w }; }
Q about (V3 axis, float degrees)
{
    const V3 a = norm (axis);
    const float h = juce::degreesToRadians (degrees) * 0.5f, s = std::sin (h);
    return { a.x * s, a.y * s, a.z * s, std::cos (h) };
}
/** yaw: turned to its left round the upright, pitch: bowed forwards, roll: leant to its right (degrees). */
Q bodyTurn (float yaw, float pitch, float roll = 0.0f)
{
    return times (about ({ 0, 1, 0 }, yaw), times (about ({ 1, 0, 0 }, pitch), about ({ 0, 0, 1 }, roll)));
}
/** The least turn that takes direction a to b. */
Q fromTo (V3 a, V3 b)
{
    a = norm (a); b = norm (b);
    const float d = dot (a, b);
    if (d < -0.9999f) return about (std::abs (a.y) < 0.9f ? V3 { 0, 1, 0 } : V3 { 1, 0, 0 }, 180.0f);
    const V3 c = cross (a, b);
    const float l = std::sqrt (c.x * c.x + c.y * c.y + c.z * c.z + (1.0f + d) * (1.0f + d));
    return { c.x / l, c.y / l, c.z / l, (1.0f + d) / l };
}
Q blend (Q a, Q b, float t)
{
    const float same = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0.0f ? -1.0f : 1.0f;
    Q q { a.x + (b.x * same - a.x) * t, a.y + (b.y * same - a.y) * t, a.z + (b.z * same - a.z) * t, a.w + (b.w * same - a.w) * t };
    const float l = 1.0f / std::sqrt (juce::jmax (1.0e-9f, q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w));
    return { q.x * l, q.y * l, q.z * l, q.w * l };
}
Q asQ (const float q[4]) { return { q[0], q[1], q[2], q[3] }; }
void storeQ (Q q, float out[4]) { out[0] = q.x; out[1] = q.y; out[2] = q.z; out[3] = q.w; }
float smooth (float x) { x = juce::jlimit (0.0f, 1.0f, x); return x * x * (3.0f - 2.0f * x); }
V3 towards (V3 a, V3 b, float t) { return norm (mix (norm (a), norm (b), t)); }

/** The bored while: a few ways of standing (where the upper arm, the forearm and the hand point, as the chest sees
    it: x to the figure's left, y up, z forwards; the left forearm's twist), and when each one is reached. */
struct Stance { V3 arm[6]; float twist; };      // left arm, forearm, hand, then the right ones
enum { crossed, loose, watch, hanging };
const Stance stances[] = {
    { { { 0.22f, -0.90f, 0.32f }, { -0.85f, 0.38f, 0.30f }, { -0.35f, 0.10f, -0.90f },
        { -0.22f, -0.90f, 0.36f }, { 0.85f, 0.30f, 0.42f }, { 0.35f, -0.20f, -0.90f } }, 0.0f },
    { { { 0.18f, -0.95f, 0.20f }, { 0.10f, -0.35f, 0.93f }, { 0.05f, -0.30f, 0.95f },
        { -0.18f, -0.95f, 0.20f }, { -0.10f, -0.35f, 0.93f }, { -0.05f, -0.30f, 0.95f } }, 45.0f },
    { { { 0.30f, -0.85f, 0.40f }, { -0.75f, 0.30f, 0.55f }, { -0.75f, 0.30f, 0.55f },
        { -0.12f, -1.00f, 0.05f }, { -0.05f, -1.00f, 0.15f }, { -0.05f, -1.00f, 0.15f } }, 90.0f },
    { { { 0.14f, -1.00f, 0.02f }, { 0.08f, -1.00f, 0.12f }, { 0.06f, -1.00f, 0.10f },
        { -0.14f, -1.00f, 0.02f }, { -0.08f, -1.00f, 0.12f }, { -0.06f, -1.00f, 0.10f } }, 0.0f },
};
struct Moment { float at; int stance; float yaw, pitch; };   // the head: looking to its left, down (degrees)
const Moment moments[] = {
    { 0.0f, crossed, 8, 6 }, { 4.2f, crossed, 4, 4 }, { 4.7f, loose, 8, 14 }, { 5.3f, watch, 14, 30 },     // arms crossed, then the watch
    { 6.7f, watch, 14, 30 }, { 7.2f, loose, 6, 10 }, { 7.8f, hanging, 0, -4 }, { 8.8f, hanging, -35, 0 },  // a sigh, a look round
    { 10.0f, hanging, 30, 2 }, { 10.6f, loose, 10, 4 }, { 11.2f, crossed, 8, 6 }, { 14.0f, crossed, 8, 6 },
};

/** What they hold, put together in metres in its own place: x along it, y up, z outwards. */
struct Prop
{
    std::vector<Vertex>& out;
    V3 at, x, y, z;                   // where, and its three directions
    float r = 0.1f, g = 0.1f, b = 0.1f, gloss = 0.4f;

    void colour (float R, float G, float B, float shine) { r = R; g = G; b = B; gloss = shine; }
    V3 place (float px, float py, float pz) const { return at + x * px + y * py + z * pz; }
    void tri (V3 a, V3 c, V3 d)
    {
        const V3 n = norm (cross (c - a, d - a));
        for (const V3& p : { a, c, d }) out.push_back ({ p.x, p.y, p.z, n.x, n.y, n.z, r, g, b, 0.0f, 0.0f, 0.0f, gloss, 0.0f });
    }
    void quad (V3 a, V3 c, V3 d, V3 e) { tri (a, c, d); tri (a, d, e); }
    void box (float x0, float x1, float y0, float y1, float z0, float z1)
    {
        auto p = [&] (int i) { return place (i & 1 ? x1 : x0, i & 2 ? y1 : y0, i & 4 ? z1 : z0); };
        quad (p (4), p (5), p (7), p (6)); quad (p (1), p (0), p (2), p (3)); quad (p (5), p (1), p (3), p (7));
        quad (p (0), p (4), p (6), p (2)); quad (p (6), p (7), p (3), p (2)); quad (p (0), p (1), p (5), p (4));
    }
    /** A flat body: an outline that can be seen whole from (cx, cy), so thick, with a bevelled front edge. */
    void body (const std::vector<std::pair<float, float>>& edge, float cx, float cy, float thick)
    {
        const size_t n = edge.size();
        auto in = [&] (size_t i, float k) { return std::pair (cx + (edge[i].first - cx) * k, cy + (edge[i].second - cy) * k); };
        for (size_t i = 0; i < n; ++i)
        {
            const size_t j = (i + 1) % n;
            const auto a = edge[i], c = edge[j], ia = in (i, 0.94f), ic = in (j, 0.94f);
            tri (place (cx, cy, thick * 0.5f), place (ia.first, ia.second, thick * 0.5f), place (ic.first, ic.second, thick * 0.5f));
            tri (place (cx, cy, -thick * 0.5f), place (c.first, c.second, -thick * 0.5f), place (a.first, a.second, -thick * 0.5f));
            quad (place (ia.first, ia.second, thick * 0.5f), place (a.first, a.second, thick * 0.25f), place (c.first, c.second, thick * 0.25f), place (ic.first, ic.second, thick * 0.5f));
            quad (place (a.first, a.second, thick * 0.25f), place (a.first, a.second, -thick * 0.5f), place (c.first, c.second, -thick * 0.5f), place (c.first, c.second, thick * 0.25f));
        }
    }
    void rod (V3 a, V3 c, float r0, float r1, int n = 8)
    {
        const V3 ax = norm (c - a), u = norm (std::abs (ax.y) < 0.95f ? cross (ax, { 0, 1, 0 }) : cross (ax, { 1, 0, 0 })), w = cross (ax, u);
        for (int i = 0; i < n; ++i)
        {
            const float t0 = juce::MathConstants<float>::twoPi * (float) i / (float) n, t1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / (float) n;
            const V3 e0 = u * std::cos (t0) + w * std::sin (t0), e1 = u * std::cos (t1) + w * std::sin (t1);
            quad (a + e0 * r0, a + e1 * r0, c + e1 * r1, c + e0 * r1);
            tri (c, c + e0 * r1, c + e1 * r1);
        }
    }
    void ball (V3 c, float radius)
    {
        for (int i = 0; i < 6; ++i)
            rod (c + V3 { 0, radius * std::cos (0.5236f * (float) i), 0 }, c + V3 { 0, radius * std::cos (0.5236f * (float) (i + 1)), 0 },
                 juce::jmax (0.001f, radius * std::sin (0.5236f * (float) i)), juce::jmax (0.001f, radius * std::sin (0.5236f * (float) (i + 1))), 10);
    }
};

/** A guitar (a V) or a bass, lying along x from the bridge at 0 to the head, its front to z. */
void guitar (Prop& p, bool bass)
{
    const float scale = bass ? 0.80f : 0.64f;
    if (bass) p.colour (0.16f, 0.012f, 0.014f, 0.5f);
    else p.colour (0.012f, 0.012f, 0.014f, 0.6f);
    if (bass)
        p.body ({ { 0.30f, 0.045f }, { 0.34f, 0.12f }, { 0.30f, 0.165f }, { 0.16f, 0.15f }, { 0.04f, 0.135f }, { -0.10f, 0.165f }, { -0.19f, 0.12f }, { -0.21f, 0.0f }, { -0.18f, -0.13f },
                  { -0.08f, -0.17f }, { 0.05f, -0.125f }, { 0.14f, -0.125f }, { 0.23f, -0.155f }, { 0.27f, -0.11f }, { 0.23f, -0.045f } }, 0.06f, 0.0f, 0.042f);
    else
        p.body ({ { 0.17f, 0.035f }, { 0.08f, 0.075f }, { -0.27f, 0.235f }, { -0.335f, 0.205f }, { -0.33f, 0.17f }, { -0.10f, 0.012f }, { -0.10f, -0.012f }, { -0.33f, -0.17f }, { -0.335f, -0.205f },
                  { -0.27f, -0.235f }, { 0.08f, -0.075f }, { 0.17f, -0.035f } }, 0.02f, 0.0f, 0.040f);
    p.colour (0.10f, 0.055f, 0.030f, 0.15f);                                                    // the neck
    p.box (0.10f, scale, -0.024f, 0.024f, -0.004f, 0.030f);
    p.colour (0.012f, 0.012f, 0.014f, 0.5f);                                                    // the head
    p.body ({ { scale, 0.024f }, { scale + 0.05f, 0.045f }, { scale + 0.17f, 0.055f }, { scale + 0.19f, 0.0f }, { scale + 0.15f, -0.035f }, { scale, -0.024f } }, scale + 0.08f, 0.0f, 0.016f);
    p.colour (0.40f, 0.40f, 0.42f, 0.9f);
    for (int i = 0; i < (bass ? 4 : 6); ++i) p.box (scale + 0.03f + 0.022f * (float) i, scale + 0.04f + 0.022f * (float) i, 0.045f, 0.068f, -0.004f, 0.004f);
    p.box (-0.045f, -0.025f, -0.035f, 0.035f, 0.020f, 0.032f);                                  // the bridge
    p.colour (0.02f, 0.02f, 0.02f, 0.3f);
    for (const float at : { 0.02f, 0.10f }) p.box (at, at + 0.034f, -0.036f, 0.036f, 0.020f, 0.029f);   // the pickups
    p.colour (0.45f, 0.45f, 0.46f, 0.7f);
    for (int i = 0; i < (bass ? 4 : 6); ++i)
    {
        const float y = (bass ? 0.010f : 0.0068f) * ((float) i - (bass ? 1.5f : 2.5f));
        p.box (-0.03f, scale, y - 0.0007f, y + 0.0007f, 0.033f, 0.0345f);
    }
}
} // namespace

//==============================================================================
const BandFigures& BandFigures::get()
{
    static const BandFigures f;
    return f;
}

BandFigures::BandFigures()
{
   #if HEDRON_BAND_FIGURES
    if (! load (BinaryData::band_bin, (size_t) BinaryData::band_binSize))
    {
        jassertfalse;
        points.clear(); triangles.clear(); bones.clear(); anims.clear();
    }
   #endif
}

bool BandFigures::load (const void* data, size_t size)
{
    juce::MemoryInputStream packed (data, size, false);
    juce::GZIPDecompressorInputStream in (&packed, false, juce::GZIPDecompressorInputStream::zlibFormat);
    char magic[4] {};
    if (in.read (magic, 4) != 4 || std::memcmp (magic, "HBND", 4) != 0) return false;
    auto u16 = [&] { return (int) (juce::uint16) in.readShort(); };
    if (u16() != 1) return false;
    const int nPoints = u16(), nTris = u16(), nBones = u16(), nAnims = u16();
    if (nPoints < 3 || nTris < 1 || nBones < 1 || nBones > 255 || nAnims != 4) return false;
    auto name = [&] { juce::HeapBlock<char> t (256, true); const int n = (juce::uint8) in.readByte(); in.read (t, n); return juce::String (t.get(), (size_t) n); };

    for (int i = 0; i < nPoints; ++i)
    {
        Point p;
        const float x = in.readShort() * 0.0001f, y = in.readShort() * 0.0001f, z = in.readShort() * 0.0001f;     // (0.01 cm)
        p.at = { x, y, z };
        const float nx = (signed char) in.readByte() / 127.0f, ny = (signed char) in.readByte() / 127.0f, nz = (signed char) in.readByte() / 127.0f;
        p.normal = { nx, ny, nz };
        p.part = (juce::uint8) in.readByte();
        for (auto& b : p.bone) { b = (juce::uint8) in.readByte(); if (b >= nBones) return false; }
        for (auto& w : p.weight) w = (juce::uint8) in.readByte() / 255.0f;
        points.push_back (p);
    }
    for (int i = 0; i < nTris; ++i)
    {
        std::array<juce::uint16, 3> t;
        for (auto& v : t) { v = (juce::uint16) u16(); if (v >= nPoints) return false; }
        triangles.push_back (t);
    }
    for (int i = 0; i < nBones; ++i)
    {
        Bone b;
        b.name = name();
        const float x = in.readFloat() * 0.01f, y = in.readFloat() * 0.01f, z = in.readFloat() * 0.01f;
        b.rest = { x, y, z };
        bones.push_back (b);
    }
    for (int a = 0; a < nAnims; ++a)
    {
        Anim anim;
        anim.name = name();
        anim.frames = u16();
        anim.fps = in.readFloat();
        if (anim.frames < 2 || anim.frames > 2000 || ! (anim.fps > 1.0f)) return false;
        anim.poses.resize ((size_t) (anim.frames * nBones));
        for (auto& p : anim.poses)
        {
            for (auto& q : p.q) q = in.readShort() / 32767.0f;
            const float x = in.readShort() * 0.0002f, y = in.readShort() * 0.0002f, z = in.readShort() * 0.0002f;   // (0.02 cm)
            p.t = { x, y, z };
        }
        anims.push_back (std::move (anim));
    }
    rightHand = boneNamed ("RightHand"); rightKnuckle = boneNamed ("RightHandMiddle1");
    leftHand = boneNamed ("LeftHand"); leftKnuckle = boneNamed ("LeftHandMiddle1");
    chest = boneNamed ("Spine2"); head = boneNamed ("Head");
    if (juce::jmin (rightHand, rightKnuckle, leftHand, juce::jmin (leftKnuckle, chest, head)) < 0) return false;

    // the skeleton (Mixamo's names): who hangs on whom, for the bored while
    parent.assign (bones.size(), -1);
    aimAt.assign (bones.size(), -1);
    for (int b = 0; b < (int) bones.size(); ++b)
    {
        const auto n = bones[(size_t) b].name;
        juce::String up;
        if (n == "Spine") up = "Hips";
        else if (n == "Spine1") up = "Spine";
        else if (n == "Spine2") up = "Spine1";
        else if (n == "Neck" || n.endsWith ("Shoulder")) up = "Spine2";
        else if (n == "Head") up = "Neck";
        else if (n.endsWith ("UpLeg")) up = "Hips";
        for (const auto* side : { "Left", "Right" })
        {
            const juce::String sd (side);
            const juce::StringArray chain { sd + "Shoulder", sd + "Arm", sd + "ForeArm", sd + "Hand", sd + "HandMiddle1" },
                                    leg { sd + "UpLeg", sd + "Leg", sd + "Foot", sd + "ToeBase" };
            for (const auto* c : { &chain, &leg })
                if (const int i = c->indexOf (n); i >= 0)
                {
                    if (i > 0 && up.isEmpty()) up = (*c)[i - 1];
                    if (i + 1 < c->size() && i > 0) aimAt[(size_t) b] = boneNamed ((*c)[i + 1].toRawUTF8());
                }
            if (up.isEmpty() && n.startsWith (sd + "Hand") && n.length() > (sd + "Hand").length() + 1)
            {
                const int k = n.getLastCharacter() - '0';
                up = k <= 1 ? sd + "Hand" : n.dropLastCharacters (1) + juce::String (k - 1);
            }
        }
        if (up.isNotEmpty()) parent[(size_t) b] = boneNamed (up.toRawUTF8());
        if (b > 0 && (parent[(size_t) b] < 0 || parent[(size_t) b] >= b)) return false;   // (parents come first)
    }

    // where a guitar hangs: the middle of where the playing hand goes, as seen from the chest
    for (auto& anim : anims)
    {
        for (int f = 0; f < anim.frames; ++f)
        {
            const auto* pose = anim.poses.data() + f * nBones;
            const auto& hand = pose[rightKnuckle];
            const V3 at = turn (hand.q, bones[(size_t) rightKnuckle].rest) + hand.t;
            anim.strum = anim.strum + turnBack (pose[chest].q, at - pose[chest].t) * (1.0f / (float) anim.frames);
        }
    }
    return true;
}

int BandFigures::boneNamed (const char* n) const
{
    for (int i = 0; i < (int) bones.size(); ++i) if (bones[(size_t) i].name == n) return i;
    return -1;
}

float BandFigures::length (Clip c) const
{
    return there() ? (float) anims[(size_t) c].frames / anims[(size_t) c].fps : 1.0f;
}

void BandFigures::poseAt (const Anim& anim, double seconds, std::vector<Pose>& out) const
{
    const double frame = std::fmod (juce::jmax (0.0, seconds) * anim.fps, (double) anim.frames);
    const int f0 = juce::jlimit (0, anim.frames - 1, (int) frame), f1 = (f0 + 1) % anim.frames;
    const float t = (float) (frame - f0);
    out.resize (bones.size());
    for (size_t b = 0; b < bones.size(); ++b)
    {
        const auto& p = anim.poses[(size_t) f0 * bones.size() + b];
        const auto& q = anim.poses[(size_t) f1 * bones.size() + b];
        const float same = p.q[0] * q.q[0] + p.q[1] * q.q[1] + p.q[2] * q.q[2] + p.q[3] * q.q[3] < 0.0f ? -1.0f : 1.0f;
        float len = 0.0f;
        for (int i = 0; i < 4; ++i) { out[b].q[i] = p.q[i] * (1.0f - t) + q.q[i] * same * t; len += out[b].q[i] * out[b].q[i]; }
        len = 1.0f / std::sqrt (juce::jmax (1.0e-6f, len));
        for (auto& v : out[b].q) v *= len;
        // (between two frames: the bone's own joint goes straight, not the place the turn would swing it to)
        const V3 joint = mix (turn (p.q, bones[b].rest) + p.t, turn (q.q, bones[b].rest) + q.t, t);
        out[b].t = joint - turn (out[b].q, bones[b].rest);
    }
}

V3 BandFigures::jointOf (const std::vector<Pose>& pose, int bone) const
{
    const auto& m = pose[(size_t) bone];
    return turn (m.q, bones[(size_t) bone].rest) + m.t;
}

void BandFigures::boredAt (double seconds, const std::vector<Pose>* base, std::vector<Pose>& out) const
{
    const size_t n = bones.size();
    const bool seated = base != nullptr;
    const float t = (float) std::fmod (juce::jmax (0.0, seconds), idleLength);
    size_t k = 0;
    while (k + 2 < std::size (moments) && t >= moments[k + 1].at) ++k;
    const auto& m0 = moments[k];
    const auto& m1 = moments[k + 1];
    const float u = smooth ((t - m0.at) / (m1.at - m0.at));
    const auto& s0 = stances[m0.stance];
    const auto& s1 = stances[m1.stance];
    const float crossing = (m0.stance == crossed ? 1.0f - u : 0.0f) + (m1.stance == crossed ? u : 0.0f);
    const float yaw = m0.yaw + (m1.yaw - m0.yaw) * u, nod = m0.pitch + (m1.pitch - m0.pitch) * u;

    // what each bone does: kept (as in the rest pose, or the drummer's), turned a little more, or pointed somewhere
    struct Want { int kind = 0; Q q; V3 dir; float twist = 0.0f; };
    std::vector<Want> want (n);
    auto turnMore = [&] (int bone, Q q) { if (bone >= 0) { want[(size_t) bone].kind = 1; want[(size_t) bone].q = q; } };
    const char* arms[] = { "LeftArm", "LeftForeArm", "LeftHand", "RightArm", "RightForeArm", "RightHand" };
    for (int i = 0; i < 6; ++i)
        if (const int b = boneNamed (arms[i]); b >= 0 && aimAt[(size_t) b] >= 0)
        {
            auto& w = want[(size_t) b];
            w.kind = 2;
            w.dir = towards (s0.arm[i], s1.arm[i], u);
            w.twist = i == 1 || i == 2 ? s0.twist + (s1.twist - s0.twist) * u : 0.0f;
        }
    turnMore (boneNamed ("Head"), bodyTurn (yaw * 0.6f, nod * 0.6f, 4.0f * crossing));
    turnMore (boneNamed ("Neck"), bodyTurn (yaw * 0.4f, nod * 0.4f));
    turnMore (chest, bodyTurn (0.0f, 1.2f * std::sin (t * juce::MathConstants<float>::twoPi / 3.5f)));   // breathing
    // a foot tapping while the arms are crossed, twice a second: its toes up and down
    const float tap = crossing * juce::jmax (0.0f, std::sin (t * juce::MathConstants<float>::twoPi * 2.2f));
    turnMore (boneNamed ("RightFoot"), bodyTurn (0.0f, -22.0f * tap));
    V3 shift;
    if (! seated)
    {
        // the weight on one leg, swaying a little; the fingers loosely curled, more so with the arms crossed
        shift = { 0.025f + 0.012f * std::sin (t * juce::MathConstants<float>::twoPi * 2.0f / (float) idleLength), -0.008f, 0.0f };
        turnMore (0, bodyTurn (0.0f, 0.0f, -2.5f));
        turnMore (boneNamed ("Spine"), bodyTurn (0.0f, 0.0f, 3.0f));
        for (int b = 0; b < (int) n; ++b)
        {
            const auto& nm = bones[(size_t) b].name;
            if (! nm.contains ("Hand") || nm.contains ("Thumb") || ! (nm.endsWith ("1") || nm.endsWith ("2") || nm.endsWith ("3"))) continue;
            const float bend = (25.0f + 30.0f * crossing) * (nm.endsWith ("2") ? 1.0f : nm.endsWith ("1") ? 0.8f : 0.7f);
            turnMore (b, about ({ 0, 0, 1 }, nm.startsWith ("Left") ? -bend : bend));
        }
    }

    out.resize (n);
    std::vector<Q> q (n);
    for (size_t b = 0; b < n; ++b)
    {
        const int p = parent[b];
        const Q up = p >= 0 ? q[(size_t) p] : Q {};
        // the bone's own turn under its parent: none in the rest pose, the drummer's as he sits
        const Q own = ! seated ? Q {} : p >= 0 ? times (inverse (asQ ((*base)[(size_t) p].q)), asQ ((*base)[b].q)) : asQ ((*base)[b].q);
        const auto& w = want[b];
        if (w.kind == 2)
        {
            const V3 rest = bones[(size_t) aimAt[b]].rest - bones[b].rest;
            q[b] = times (q[(size_t) chest], times (about (w.dir, w.twist), fromTo (rest, w.dir)));
        }
        else q[b] = w.kind == 1 ? times (times (up, own), w.q) : times (up, own);
        V3 joint;
        if (p >= 0) joint = turn (out[(size_t) p].q, bones[b].rest) + out[(size_t) p].t;
        else joint = seated ? turn ((*base)[b].q, bones[b].rest) + (*base)[b].t : bones[b].rest + shift;
        storeQ (q[b], out[b].q);
        out[b].t = joint - turn (out[b].q, bones[b].rest);
    }
}

void BandFigures::add (std::vector<Vertex>& out, Clip clip, double seconds, V3 at, bool mirrored, const Colours& colours,
                       double boredSeconds, float bored) const
{
    if (! there()) return;
    const auto& anim = anims[(size_t) clip];
    std::vector<Pose> pose;
    poseAt (anim, seconds, pose);
    bored = juce::jlimit (0.0f, 1.0f, bored);
    if (bored > 0.0f)
    {
        std::vector<Pose> sitting, waiting;
        if (clip == Clip::Drums) poseAt (anim, 0.0, sitting);
        boredAt (boredSeconds, clip == Clip::Drums ? &sitting : nullptr, waiting);
        const float k = smooth (bored);
        for (size_t b = 0; b < pose.size(); ++b)
        {
            // (the joints go straight from one place to the other, as between two frames)
            const V3 joint = mix (jointOf (pose, (int) b), jointOf (waiting, (int) b), k);
            storeQ (blend (asQ (pose[b].q), asQ (waiting[b].q), k), pose[b].q);
            pose[b].t = joint - turn (pose[b].q, bones[b].rest);
        }
    }
    const float waits = smooth (bored);
    const size_t first = out.size();

    std::vector<V3> p (points.size()), n (points.size());
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto& v = points[i];
        V3 a, d;
        for (int k = 0; k < 4; ++k)
        {
            if (v.weight[k] <= 0.0f) continue;
            const auto& m = pose[v.bone[k]];
            a = a + (turn (m.q, v.at) + m.t) * v.weight[k];
            d = d + turn (m.q, v.normal) * v.weight[k];
        }
        p[i] = a;
        n[i] = norm (d);
    }
    for (const auto& t : triangles)
    {
        const auto& c = points[t[0]].part == 0 ? colours.body : colours.joints;
        for (const auto v : t) out.push_back ({ p[v].x, p[v].y, p[v].z, n[v].x, n[v].y, n[v].z, c.x, c.y, c.z, 0.0f, 0.0f, 0.0f, 0.12f, 0.0f });
    }

    // what it plays
    auto joint = [&] (int bone) { const auto& m = pose[(size_t) bone]; return turn (m.q, bones[(size_t) bone].rest) + m.t; };
    const V3 rightPalm = mix (joint (rightHand), joint (rightKnuckle), 0.75f), leftPalm = mix (joint (leftHand), joint (leftKnuckle), 0.75f);
    if (clip == Clip::Guitar || clip == Clip::Bass)
    {
        const auto& m = pose[(size_t) chest];
        const V3 bridge = turn (m.q, anim.strum) + m.t, outwards = turn (m.q, { 0, 0, 1 });
        // (waiting, it hangs on its strap, the neck up to the left)
        const V3 x = towards (leftPalm - bridge, turn (m.q, { 0.80f, 0.50f, 0.15f }), waits);
        V3 z = norm (outwards - x * dot (outwards, x));
        V3 y = cross (z, x);
        Prop g { out, bridge - z * 0.055f - x * 0.02f, x, y, z };
        guitar (g, clip == Clip::Bass);
    }
    else if (clip == Clip::Drums)
    {
        Prop s { out, {}, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        s.colour (0.42f, 0.28f, 0.14f, 0.1f);
        for (const auto& [palm, wrist] : { std::pair (rightPalm, joint (rightHand)), std::pair (leftPalm, joint (leftHand)) })
        {
            const V3 d = norm (norm (palm - wrist) + V3 { 0.0f, 0.10f, 0.55f });
            s.rod (palm - d * 0.07f, palm + d * 0.32f, 0.0075f, 0.0050f, 7);
        }
    }
    else
    {
        const auto& m = pose[(size_t) head];
        const V3 mouth = turn (m.q, bones[(size_t) head].rest + V3 { 0.0f, 0.055f, 0.125f }) + m.t;
        const V3 d = towards (mouth - rightPalm, joint (rightKnuckle) - joint (rightHand), waits);   // (waiting: along the hand)
        Prop mic { out, {}, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        mic.colour (0.02f, 0.02f, 0.022f, 0.4f);
        mic.rod (rightPalm - d * 0.09f, rightPalm + d * 0.075f, 0.013f, 0.018f, 10);
        mic.colour (0.22f, 0.22f, 0.24f, 0.6f);
        mic.ball (rightPalm + d * 0.095f, 0.027f);
    }

    for (size_t i = first; i < out.size(); ++i)
    {
        auto& v = out[i];
        if (mirrored) { v.px = -v.px; v.nx = -v.nx; }
        v.px += at.x; v.py += at.y; v.pz += at.z;
    }
}

} // namespace sl::stage3d
