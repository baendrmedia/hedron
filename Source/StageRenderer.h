#pragma once

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sl::stage3d
{

struct V3
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    V3 operator+ (V3 o) const { return { x + o.x, y + o.y, z + o.z }; }
    V3 operator- (V3 o) const { return { x - o.x, y - o.y, z - o.z }; }
    V3 operator* (float s) const { return { x * s, y * s, z * s }; }
};
inline float dot (V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross (V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline float length (V3 a) { return std::sqrt (dot (a, a)); }
inline V3 norm (V3 a) { const float l = length (a); return l > 1.0e-6f ? a * (1.0f / l) : V3 { 0.0f, 1.0f, 0.0f }; }

/** glow: how much of its colour it shows without any light. gloss 0..1: matt to chrome. logo 1: the logo (Picture::logo)
    lies over its colour at u, v (0..1; nothing outside). */
struct Vertex { float px, py, pz, nx, ny, nz, r, g, b, glow, u = 0.0f, v = 0.0f, gloss = 0.0f, logo = 0.0f; };

/** A light's beam. Metres: x to the audience's right, y up from the stage, z towards the audience (0 = the stage's
    front edge). shaft: how much of the beam shows in the air (0: only what it lands on). */
struct Beam { V3 pos, dir; float r = 0.0f, g = 0.0f, b = 0.0f, level = 0.0f; float halfAngleDeg = 8.0f, lens = 0.06f, reach = 12.0f, shaft = 1.0f;
              /** The gobo it throws (0 open, 1-7 the shapes: dots, star, breakup, bars, ring, triangles, cross) and how far
                  it's turned (turns, 0..1). */
              int gobo = 0; float goboTurn = 0.0f; };
/** A beam's gobo for the shaders, in one number: the shape, and the turn as the fraction. */
inline float goboCode (const Beam& b)
{
    if (b.gobo <= 0) return 0.0f;
    const float t = b.goboTurn - std::floor (b.goboTurn);
    return (float) (b.gobo > 7 ? 7 : b.gobo) + (t < 0.999f ? t : 0.0f);
}

struct Camera { V3 eye { 0.0f, 1.8f, 6.0f }, target { 0.0f, 1.4f, -2.0f }; float fovDeg = 36.0f; };

struct Picture
{
    std::vector<Vertex> triangles;
    std::vector<Beam> beams;
    Camera camera;
    float haze = 0.5f;                       // 0..1
    float flare = 1.0f;                      // the glow round a lamp
    V3 background;                           // linear colour
    float workLight = 0.0f;                  // 0..1: the room lit to see what you're doing while lights are moved
    /** The band's logo: 8-bit R, G, B, A, not premultiplied. version: another number when it's another picture. */
    struct Logo { std::vector<uint8_t> rgba; int width = 0, height = 0, version = 0; };
    const Logo* logo = nullptr;
};

/** Draws the 3D stage on the graphics chip, off-screen: the caller gets a picture and paints it like any other, so
    menus and sheets lie over it as over everything else. Metal on the Mac (StageRendererMac.mm), OpenGL on Windows and
    Linux (StageRendererGL.cpp). */
class Renderer
{
public:
    virtual ~Renderer() = default;
    /** nullptr when this computer can't (error says why). */
    static std::unique_ptr<Renderer> create (std::string& error);
    /** Is there one for this system at all? */
    static bool available();
    static constexpr int kMaxBeams = 60;      // lit at once (a bar is three); more aren't drawn
    /** Into `bgra` (w x h pixels, `stride` bytes a row); waits until it's drawn. False: it didn't work. */
    virtual bool render (const Picture&, int w, int h, uint8_t* bgra, size_t stride) = 0;
};

/** The OpenGL one, whatever the system (the Mac's Renderer::create gives it with HEDRON_3D_OPENGL=1, to compare it with
    Metal; the tests do too): nullptr when this computer can't (error says why). */
std::unique_ptr<Renderer> createOpenGLRenderer (std::string& error);
bool openGLAvailable();

} // namespace sl::stage3d
