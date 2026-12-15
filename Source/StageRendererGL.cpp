// The 3D stage view's drawing with OpenGL (StageRenderer.h): what Windows and Linux use. The same four passes as the
// Mac's Metal (StageRendererMac.mm) and the same arithmetic in its shaders: the stage and the band (4x multisampled, into
// a half-float picture), the beams in the haze and the glow round each lamp (added on), and the tone (into 8 bits). It
// draws off-screen in a context of its own (EGL on Linux, a hidden window's WGL on Windows; CGL on the Mac, where it's
// only used to compare with Metal: HEDRON_3D_OPENGL=1), made current only while it draws, and gives back the pixels.

#if defined (__APPLE__)
 #define GL_SILENCE_DEPRECATION 1
#endif
#include "StageRenderer.h"
#include <juce_opengl/juce_opengl.h>
#include <cstring>
#include <cmath>
#include <cstdio>

#if JUCE_MAC
 #include <OpenGL/OpenGL.h>
#elif JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX 1
 #endif
 #include <windows.h>
#else
 #include <EGL/egl.h>
 #include <EGL/eglext.h>
#endif

using namespace juce::gl;

namespace sl::stage3d
{
namespace
{
// the shaders: the Metal ones (StageRendererMac.mm) line by line, in GLSL 1.50 (OpenGL 3.2); window y is up here
const char* const kCommon = R"GLSL(
struct L { vec4 pos, dir, col, misc; };   // pos.w cos outer, dir.w tan, col.w level, misc: lens, reach, shaft, gobo
layout(std140) uniform U { mat4 vp, ivp; vec4 cam, par, right, up; L l[60]; };   // par: haze, n, w, h; right.w: flare
float sat (float x) { return clamp (x, 0.0, 1.0); }
// a gobo: how much light gets through at q (the beam's cross-section, 1 at its edge); g = misc.w: the gobo's number,
// the fraction its turn (0: open)
float goboShape (int k, vec2 q)
{
    float r = length (q), th = atan (q.y, q.x), m = 1.0;
    if (k == 1) { m = smoothstep (0.20, 0.15, r); for (int i = 0; i < 6; ++i) m = max (m, smoothstep (0.19, 0.14, length (q - 0.58 * vec2 (cos (float (i) * 1.0472), sin (float (i) * 1.0472))))); }
    else if (k == 2) m = smoothstep (0.34, 0.20, abs (sin (3.0 * th))) * smoothstep (0.04, 0.12, r);
    else if (k == 3) m = smoothstep (-0.06, 0.06, sin (q.x * 7.0 + sin (q.y * 5.0) * 1.7) * sin (q.y * 6.0 + sin (q.x * 4.0) * 1.3));
    else if (k == 4) m = smoothstep (0.16, 0.24, abs (fract (q.x * 2.0 + 0.5) - 0.5));
    else if (k == 5) m = smoothstep (0.36, 0.42, r) * smoothstep (0.80, 0.74, r) + smoothstep (0.16, 0.11, r);
    else if (k == 6) m = smoothstep (0.15, 0.30, cos (3.0 * th)) * smoothstep (0.12, 0.22, r);
    else if (k >= 7) m = max (smoothstep (0.17, 0.11, abs (q.x)), smoothstep (0.17, 0.11, abs (q.y)));
    return 0.02 + 0.98 * m;
}
float goboAt (float g, vec3 rel, vec3 V, float tn)   // rel: from the cone's point to the place
{
    int k = int (floor (g));
    if (k <= 0) return 1.0;
    vec3 a = normalize (abs (V.y) < 0.95 ? cross (V, vec3 (0.0, 1.0, 0.0)) : cross (V, vec3 (1.0, 0.0, 0.0))), b = cross (V, a);
    float h = max (dot (rel, V), 1e-3), t = fract (g) * 6.2831853, c = cos (t), s = sin (t);
    vec2 q = vec2 (dot (rel, a), dot (rel, b)) / (h * tn);
    return goboShape (k, vec2 (c * q.x - s * q.y, s * q.x + c * q.y));
}
#ifdef FRAGMENT
vec3 worldAt (float depth)   // the place in the room at this pixel, at the depth the stage left there
{
    vec4 w = ivp * vec4 (2.0 * gl_FragCoord.x / par.z - 1.0, 2.0 * gl_FragCoord.y / par.w - 1.0, depth * 2.0 - 1.0, 1.0);
    return w.xyz / w.w;
}
#endif
)GLSL";

const char* const kSceneV = R"GLSL(
in vec3 aP; in vec3 aN; in vec4 aC; in vec4 aM;
out vec3 vW; out vec3 vN; out vec4 vC; out vec4 vM;
void main() { gl_Position = vp * vec4 (aP, 1.0); vW = aP; vN = aN; vC = aC; vM = aM; }
)GLSL";

const char* const kSceneF = R"GLSL(
in vec3 vW; in vec3 vN; in vec4 vC; in vec4 vM;   // vM: logo u, v, gloss, logo
uniform sampler2D logo;
out vec4 outColour;
void main()
{
    vec3 n = normalize (vN), view = normalize (cam.xyz - vW);
    if (dot (n, view) < 0.0) n = -n;
    vec3 base = vC.rgb, shine = vec3 (0.0);
    float self = vC.a;
    if (vM.w > 0.5 && all (greaterThanEqual (vM.xy, vec2 (0.0))) && all (lessThanEqual (vM.xy, vec2 (1.0))))
    {
        vec4 t = texture (logo, vM.xy);
        base = mix (base, pow (t.rgb, vec3 (2.2)) * 0.9, t.a);
        self = max (self, t.a * 0.035);
    }
    float gloss = vM.z, sharp = mix (6.0, 90.0, gloss);
    vec3 light = vec3 (0.16, 0.165, 0.18) * cam.w * (0.55 + 0.45 * sat (dot (n, normalize (vec3 (0.3, 0.8, 0.5))))) + vec3 (0.022, 0.024, 0.030) * (0.6 + 0.4 * n.y) + 0.02 * pow (1.0 - sat (dot (n, view)), 3.0);
    for (int k = 0; k < int (par.y); ++k)
    {
        vec3 d = vW - l[k].pos.xyz; float dist = length (d); d /= max (dist, 1e-3);
        float spot = smoothstep (l[k].pos.w, mix (l[k].pos.w, 1.0, 0.6), dot (d, l[k].dir.xyz));
        float tnk = max (l[k].dir.w, 0.01);
        spot *= goboAt (l[k].misc.w, vW - (l[k].pos.xyz - l[k].dir.xyz * (l[k].misc.x / tnk)), l[k].dir.xyz, tnk);
        float lam = sat (dot (n, -d)) * 0.85 + 0.15;
        vec3 hit = l[k].col.rgb * l[k].col.w * spot * 7.0 / (1.0 + 0.45 * dist * dist);
        light += hit * lam;
        if (gloss > 0.0)
        {
            float s = pow (sat (dot (n, normalize (view - d))), sharp);
            shine += (hit * 1.6 + l[k].col.rgb * l[k].col.w * 0.8 / (1.0 + 0.3 * dist * dist)) * s * gloss;
        }
        light += l[k].col.rgb * l[k].col.w * 0.05 * par.x / (1.0 + 0.6 * dist * dist);
    }
    if (gloss > 0.0) shine += gloss * 0.035 * (pow (1.0 - sat (dot (n, view)), 3.0) + 0.5 * sat (n.y));
    outColour = vec4 (base * light * (1.0 - 0.5 * gloss) + base * self + shine * mix (vec3 (1.0), base * 1.5, sat (gloss * 1.2 - 0.3)), 1.0);
}
)GLSL";

const char* const kBeamV = R"GLSL(
out vec3 vW; flat out int vK;
void main()
{
    // a closed cone of 20 sides, a little wider than the beam: side (2 triangles) and the end cap (1)
    const int N = 20; int k = gl_InstanceID;
    vec3 ax = l[k].dir.xyz, a = normalize (abs (ax.y) < 0.95 ? cross (ax, vec3 (0.0, 1.0, 0.0)) : cross (ax, vec3 (1.0, 0.0, 0.0))), b = cross (ax, a);
    int seg = gl_VertexID / 9, c = gl_VertexID - seg * 9;
    float g = 1.03 / cos (3.14159265 / float (N)), r0 = l[k].misc.x * g, r1 = (l[k].misc.x + l[k].dir.w * l[k].misc.y) * g;
    float a0 = 6.2831853 * float (seg) / float (N), a1 = 6.2831853 * float (seg + 1) / float (N);
    vec3 e0 = a * cos (a0) + b * sin (a0), e1 = a * cos (a1) + b * sin (a1);
    vec3 base = l[k].pos.xyz, end = base + ax * l[k].misc.y;
    vec3 p[9] = vec3[9] (base + e0 * r0, end + e0 * r1, end + e1 * r1,  base + e0 * r0, end + e1 * r1, base + e1 * r0,  end, end + e1 * r1, end + e0 * r1);
    vW = p[c]; vK = k; gl_Position = vp * vec4 (vW, 1.0);
}
)GLSL";

const char* const kBeamF = R"GLSL(
in vec3 vW; flat in int vK;
uniform sampler2D depth;
out vec4 outColour;
void main()
{
    int k = vK;
    vec3 O = cam.xyz, D = normalize (vW - O), V = l[k].dir.xyz;
    float tn = max (l[k].dir.w, 0.01), cs2 = 1.0 / (1.0 + tn * tn);
    float back = l[k].misc.x / tn;
    vec3 co = O - (l[k].pos.xyz - V * back);
    float dv = dot (D, V), cv = dot (co, V);
    float A = dv * dv - cs2, B = 2.0 * (dv * cv - dot (D, co) * cs2), C = cv * cv - dot (co, co) * cs2, disc = B * B - 4.0 * A * C;
    float t0 = 0.0, t1 = 1e4;
    if (abs (dv) > 1e-5)
    {
        float s0 = (back - cv) / dv, s1 = (back + l[k].misc.y - cv) / dv;
        t0 = max (t0, min (s0, s1)); t1 = min (t1, max (s0, s1));
    }
    if (abs (A) < 1e-6 || disc < 0.0) discard;
    float q = sqrt (max (disc, 0.0)), ra = (-B - q) / (2.0 * A), rb = (-B + q) / (2.0 * A), lo = min (ra, rb), hi = max (ra, rb);
    if (A < 0.0) { t0 = max (t0, lo); t1 = min (t1, hi); }
    else if (dv > 0.0) t0 = max (t0, hi);
    else t1 = min (t1, lo);
    t1 = min (t1, length (worldAt (texelFetch (depth, ivec2 (gl_FragCoord.xy), 0).r) - O));
    if (t1 <= t0) discard;
    int S = l[k].misc.w >= 1.0 ? 14 : 6; float sum = 0.0, dt = (t1 - t0) / float (S);   // (a gobo's shapes need more)
    for (int s = 0; s < S; ++s)
    {
        vec3 p = co + D * (t0 + dt * (float (s) + 0.5));
        float h = dot (p, V), rad = length (p - V * h) / max (h * tn, 1e-3), dist = h - back;
        float edge = sat (1.0 - rad * rad) * smoothstep (1.0, 0.55, dist / l[k].misc.y);
        float e2 = edge * edge * goboAt (l[k].misc.w, p, V, tn);
        sum += e2 * l[k].misc.x * l[k].misc.x / ((l[k].misc.x + dist * tn) * (l[k].misc.x + dist * tn)) + e2 * 0.12 / (1.0 + 0.16 * dist * dist);
    }
    float phase = 0.55 + 0.9 * pow (sat (dot (V, -D)), 6.0);
    outColour = vec4 (l[k].col.rgb * l[k].col.w * par.x * l[k].misc.z * phase * sum * dt * 4.2, 0.0);
}
)GLSL";

const char* const kFlareV = R"GLSL(
out vec2 vQ; out vec3 vW; flat out int vK; flat out float vS;
void main()
{
    vec2 c[6] = vec2[6] (vec2 (-1.0, -1.0), vec2 (1.0, -1.0), vec2 (1.0, 1.0), vec2 (-1.0, -1.0), vec2 (1.0, 1.0), vec2 (-1.0, 1.0));
    int k = gl_InstanceID;
    float face = sat (dot (l[k].dir.xyz, normalize (cam.xyz - l[k].pos.xyz)));
    vQ = c[gl_VertexID]; vK = k; vS = 0.12 + 1.6 * pow (face, 5.0);
    float size = 0.10 + 0.60 * pow (face, 3.0) * l[k].col.w;
    vW = l[k].pos.xyz + (right.xyz * vQ.x + up.xyz * vQ.y) * size;
    gl_Position = vp * vec4 (vW, 1.0);
}
)GLSL";

const char* const kFlareF = R"GLSL(
in vec2 vQ; in vec3 vW; flat in int vK; flat in float vS;
uniform sampler2D depth;
out vec4 outColour;
void main()
{
    int k = vK;
    if (length (worldAt (texelFetch (depth, ivec2 (gl_FragCoord.xy), 0).r) - cam.xyz) < length (l[k].pos.xyz - cam.xyz) - 0.30) discard;
    float d = length (vQ), g = pow (sat (1.0 - d), 3.0) + 1.5 * smoothstep (0.16, 0.05, d);
    outColour = vec4 (mix (l[k].col.rgb, vec3 (1.0), 0.25 * smoothstep (0.16, 0.05, d)) * l[k].col.w * g * vS * right.w, 0.0);
}
)GLSL";

const char* const kToneV = R"GLSL(
void main() { vec2 p = vec2 (float ((gl_VertexID * 2) & 2), float (gl_VertexID & 2)); gl_Position = vec4 (p * 2.0 - 1.0, 0.0, 1.0); }
)GLSL";

const char* const kToneF = R"GLSL(
uniform sampler2D hdr;
out vec4 outColour;
void main()
{
    vec3 c = texelFetch (hdr, ivec2 (gl_FragCoord.xy), 0).rgb * 2.3;
    c = clamp ((c * (2.2 * c + 0.03)) / (c * (2.1 * c + 0.59) + 0.14), 0.0, 1.0);
    c = pow (c, vec3 (1.0 / 2.2));
    float n = fract (sin (dot (gl_FragCoord.xy, vec2 (12.9898, 78.233))) * 43758.5453) - 0.5;   // hides the steps in the dark
    outColour = vec4 (c + n / 255.0, 1.0);
}
)GLSL";

struct M4 { float m[16]; };
M4 mul (const M4& a, const M4& b)
{
    M4 r {};
    for (int c = 0; c < 4; ++c) for (int row = 0; row < 4; ++row)
        for (int k = 0; k < 4; ++k) r.m[c * 4 + row] += a.m[k * 4 + row] * b.m[c * 4 + k];
    return r;
}
M4 inverse (const M4& in)
{
    double a[4][8] {};
    for (int r = 0; r < 4; ++r) { for (int c = 0; c < 4; ++c) a[r][c] = in.m[c * 4 + r]; a[r][4 + r] = 1; }
    for (int c = 0; c < 4; ++c)
    {
        int p = c; for (int r = c + 1; r < 4; ++r) if (std::abs (a[r][c]) > std::abs (a[p][c])) p = r;
        for (int k = 0; k < 8; ++k) std::swap (a[c][k], a[p][k]);
        const double d = a[c][c]; for (int k = 0; k < 8; ++k) a[c][k] /= d;
        for (int r = 0; r < 4; ++r) if (r != c) { const double f = a[r][c]; for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k]; }
    }
    M4 o; for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) o.m[c * 4 + r] = (float) a[r][4 + c];
    return o;
}

struct GpuL { float pos[4], dir[4], col[4], misc[4]; };
struct GpuU { M4 vp, ivp; float cam[4], par[4], right[4], up[4]; GpuL l[Renderer::kMaxBeams]; };   // (std140: as it lies)
static_assert (sizeof (GpuU) == 192 + 64 * Renderer::kMaxBeams);

//==============================================================================
/** An OpenGL context of our own, without a window to show (a hidden one on Windows): current only between begin() and
    end(), which put back whatever was current before (the tube's own drawing has its own). */
class Context
{
public:
    bool make (std::string& error);
    void begin();
    void end();
    ~Context();

private:
   #if JUCE_MAC
    CGLContextObj ctx = nullptr, before = nullptr;
   #elif JUCE_WINDOWS
    HWND wnd = nullptr; HDC dc = nullptr; HGLRC rc = nullptr;
    HDC dcBefore = nullptr; HGLRC rcBefore = nullptr;
   #else
    EGLDisplay dpy = EGL_NO_DISPLAY; EGLContext ctx = EGL_NO_CONTEXT; EGLSurface surface = EGL_NO_SURFACE;
    EGLDisplay dpyBefore = EGL_NO_DISPLAY; EGLContext ctxBefore = EGL_NO_CONTEXT; EGLSurface drawBefore = EGL_NO_SURFACE, readBefore = EGL_NO_SURFACE;
   #endif
};

#if JUCE_MAC
bool Context::make (std::string& error)
{
    const CGLPixelFormatAttribute attrs[] = { kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute) kCGLOGLPVersion_3_2_Core, kCGLPFAAccelerated,
                                              kCGLPFAAllowOfflineRenderers, (CGLPixelFormatAttribute) 0 };
    CGLPixelFormatObj pf = nullptr; GLint count = 0;
    if (CGLChoosePixelFormat (attrs, &pf, &count) != kCGLNoError || pf == nullptr) { error = "no OpenGL 3.2 on this Mac"; return false; }
    const auto made = CGLCreateContext (pf, nullptr, &ctx);
    CGLDestroyPixelFormat (pf);
    if (made != kCGLNoError || ctx == nullptr) { error = "couldn't make an OpenGL context"; return false; }
    return true;
}
void Context::begin() { before = CGLGetCurrentContext(); CGLSetCurrentContext (ctx); }
void Context::end() { CGLSetCurrentContext (before); }
Context::~Context() { if (ctx != nullptr) { if (CGLGetCurrentContext() == ctx) CGLSetCurrentContext (nullptr); CGLDestroyContext (ctx); } }

#elif JUCE_WINDOWS
bool Context::make (std::string& error)
{
    const auto instance = GetModuleHandleW (nullptr);
    WNDCLASSW wc {};
    wc.style = CS_OWNDC; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = instance; wc.lpszClassName = L"HedronStage3D";
    RegisterClassW (&wc);   // (fails harmlessly when it's there from a view before)
    wnd = CreateWindowExW (0, L"HedronStage3D", L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, instance, nullptr);
    if (wnd == nullptr) { error = "couldn't make a window for OpenGL"; return false; }
    dc = GetDC (wnd);
    PIXELFORMATDESCRIPTOR pfd {};
    pfd.nSize = sizeof (pfd); pfd.nVersion = 1; pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24; pfd.iLayerType = PFD_MAIN_PLANE;
    const int format = ChoosePixelFormat (dc, &pfd);
    if (format == 0 || ! SetPixelFormat (dc, format, &pfd)) { error = "this computer's graphics have no OpenGL"; return false; }
    rc = wglCreateContext (dc);
    if (rc == nullptr) { error = "couldn't make an OpenGL context"; return false; }
    return true;
}
void Context::begin() { dcBefore = wglGetCurrentDC(); rcBefore = wglGetCurrentContext(); wglMakeCurrent (dc, rc); }
void Context::end() { wglMakeCurrent (dcBefore, rcBefore); }
Context::~Context()
{
    if (rc != nullptr) { if (wglGetCurrentContext() == rc) wglMakeCurrent (nullptr, nullptr); wglDeleteContext (rc); }
    if (dc != nullptr) ReleaseDC (wnd, dc);
    if (wnd != nullptr) DestroyWindow (wnd);
}

#else
bool Context::make (std::string& error)
{
    // the desktop's display first (X11 or Wayland, as Mesa or the driver finds it); without one (a server, the build
    // machine) Mesa's surfaceless platform
    EGLint major = 0, minor = 0;
    dpy = eglGetDisplay (EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || ! eglInitialize (dpy, &major, &minor))
    {
        dpy = EGL_NO_DISPLAY;
        if (auto platformDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC) eglGetProcAddress ("eglGetPlatformDisplayEXT"))
        {
            dpy = platformDisplay (0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, nullptr);
            if (dpy != EGL_NO_DISPLAY && ! eglInitialize (dpy, &major, &minor)) dpy = EGL_NO_DISPLAY;
        }
    }
    if (dpy == EGL_NO_DISPLAY) { error = "no EGL display (graphics drivers?)"; return false; }
    if (! eglBindAPI (EGL_OPENGL_API)) { error = "EGL has no desktop OpenGL here"; return false; }
    EGLConfig config = nullptr; EGLint count = 0;
    const EGLint withPbuffer[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE };
    const EGLint without[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE };
    bool pbuffer = eglChooseConfig (dpy, withPbuffer, &config, 1, &count) && count > 0;
    if (! pbuffer && ! (eglChooseConfig (dpy, without, &config, 1, &count) && count > 0)) { error = "no OpenGL configuration from EGL"; return false; }
    const EGLint core[] = { 0x3098 /* MAJOR_VERSION */, 3, 0x30FB /* MINOR_VERSION */, 2, 0x30FD /* PROFILE_MASK */, 1 /* core */, EGL_NONE };
    ctx = eglCreateContext (dpy, config, EGL_NO_CONTEXT, core);
    if (ctx == EGL_NO_CONTEXT) ctx = eglCreateContext (dpy, config, EGL_NO_CONTEXT, nullptr);   // (an older EGL: whatever it gives, checked below)
    if (ctx == EGL_NO_CONTEXT) { error = "couldn't make an OpenGL context"; return false; }
    if (pbuffer)
    {
        const EGLint size[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
        surface = eglCreatePbufferSurface (dpy, config, size);   // (none: surfaceless, where EGL allows it)
    }
    return true;
}
void Context::begin()
{
    dpyBefore = eglGetCurrentDisplay(); ctxBefore = eglGetCurrentContext();
    drawBefore = eglGetCurrentSurface (EGL_DRAW); readBefore = eglGetCurrentSurface (EGL_READ);
    eglMakeCurrent (dpy, surface, surface, ctx);
}
void Context::end()
{
    if (dpyBefore != EGL_NO_DISPLAY) eglMakeCurrent (dpyBefore, drawBefore, readBefore, ctxBefore);
    else eglMakeCurrent (dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}
Context::~Context()
{
    if (dpy == EGL_NO_DISPLAY) return;
    if (eglGetCurrentContext() == ctx) eglMakeCurrent (dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surface != EGL_NO_SURFACE) eglDestroySurface (dpy, surface);
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext (dpy, ctx);
}
#endif

//==============================================================================
/** The context and the compiled programs: made once, shared by every 3D view (message thread). */
struct Gpu
{
    Context context;
    GLuint scene = 0, beam = 0, flare = 0, tone = 0, ubo = 0, vao = 0;

    static GLuint compile (GLenum kind, const char* body, std::string& error)
    {
        const GLuint s = glCreateShader (kind);
        const char* parts[] = { "#version 150\n", kind == GL_FRAGMENT_SHADER ? "#define FRAGMENT 1\n" : "", kCommon, body };
        glShaderSource (s, 4, parts, nullptr);
        glCompileShader (s);
        GLint ok = 0; glGetShaderiv (s, GL_COMPILE_STATUS, &ok);
        if (! ok) { char log[2048] {}; glGetShaderInfoLog (s, sizeof (log) - 1, nullptr, log); error = std::string ("a 3D shader didn't compile: ") + log; glDeleteShader (s); return 0; }
        return s;
    }

    GLuint program (const char* v, const char* f, bool sceneAttributes, std::string& error)
    {
        const GLuint vs = compile (GL_VERTEX_SHADER, v, error), fs = vs != 0 ? compile (GL_FRAGMENT_SHADER, f, error) : 0;
        if (vs == 0 || fs == 0) return 0;
        const GLuint p = glCreateProgram();
        glAttachShader (p, vs); glAttachShader (p, fs);
        if (sceneAttributes) { glBindAttribLocation (p, 0, "aP"); glBindAttribLocation (p, 1, "aN"); glBindAttribLocation (p, 2, "aC"); glBindAttribLocation (p, 3, "aM"); }
        glBindFragDataLocation (p, 0, "outColour");
        glLinkProgram (p);
        glDeleteShader (vs); glDeleteShader (fs);
        GLint ok = 0; glGetProgramiv (p, GL_LINK_STATUS, &ok);
        if (! ok) { char log[2048] {}; glGetProgramInfoLog (p, sizeof (log) - 1, nullptr, log); error = std::string ("a 3D shader didn't link: ") + log; return 0; }
        if (const GLuint block = glGetUniformBlockIndex (p, "U"); block != GL_INVALID_INDEX) glUniformBlockBinding (p, block, 0);
        glUseProgram (p);
        for (const char* t : { "logo", "depth", "hdr" }) if (const GLint at = glGetUniformLocation (p, t); at >= 0) glUniform1i (at, 0);
        glUseProgram (0);
        return p;
    }

    bool init (std::string& error)
    {
        if (! context.make (error)) return false;
        context.begin();
        juce::gl::loadFunctions();
        bool ok = false;
        const char* version = (const char*) glGetString (GL_VERSION);
        int major = 0, minor = 0;
        if (version != nullptr) std::sscanf (version, "%d.%d", &major, &minor);   // ("4.6.0 NVIDIA ...", "3.3 (Core Profile) Mesa ...")
        if (major * 10 + minor < 32 || glGenFramebuffers == nullptr || glDrawArraysInstanced == nullptr || glGetUniformBlockIndex == nullptr)
            error = std::string ("the 3D view needs OpenGL 3.2 (this computer has ") + (version != nullptr ? version : "none") + ")";
        else
        {
            scene = program (kSceneV, kSceneF, true, error);
            beam  = scene != 0 ? program (kBeamV, kBeamF, false, error) : 0;
            flare = beam != 0 ? program (kFlareV, kFlareF, false, error) : 0;
            tone  = flare != 0 ? program (kToneV, kToneF, false, error) : 0;
            if (tone != 0)
            {
                glGenBuffers (1, &ubo);
                glBindBuffer (GL_UNIFORM_BUFFER, ubo);
                glBufferData (GL_UNIFORM_BUFFER, sizeof (GpuU), nullptr, GL_DYNAMIC_DRAW);
                glBindBuffer (GL_UNIFORM_BUFFER, 0);
                glGenVertexArrays (1, &vao);
                ok = glGetError() == GL_NO_ERROR;
                if (! ok) error = "OpenGL failed setting up the 3D view";
            }
        }
        context.end();
        return ok;
    }
};

class GlRenderer final : public Renderer
{
public:
    explicit GlRenderer (std::shared_ptr<Gpu> g) : gpu (std::move (g)) {}

    ~GlRenderer() override
    {
        gpu->context.begin();
        freeTargets();
        if (verts != 0) glDeleteBuffers (1, &verts);
        if (logo != 0) glDeleteTextures (1, &logo);
        gpu->context.end();
    }

    bool render (const Picture& picture, int w, int h, uint8_t* bgra, size_t stride) override
    {
        const auto& tris = picture.triangles;
        const auto& cam = picture.camera;
        const float haze = picture.haze;
        if (w < 1 || h < 1 || tris.empty()) return false;
        gpu->context.begin();
        const bool ok = draw (picture, tris, cam, haze, w, h, bgra, stride);
        gpu->context.end();
        return ok;
    }

private:
    bool draw (const Picture& picture, const std::vector<Vertex>& tris, const Camera& cam, float haze, int w, int h, uint8_t* bgra, size_t stride)
    {
        if (w != width || h != height) { freeTargets(); if (! makeTargets (w, h)) return false; }

        GpuU u {};
        const V3 f = norm (cam.target - cam.eye), r = norm (cross (f, { 0, 1, 0 })), up = cross (r, f);
        const float k = 1.0f / std::tan (cam.fovDeg * 0.5f * 3.14159265f / 180.0f), nearZ = 0.1f, farZ = 60.0f;
        const M4 view { { r.x, up.x, -f.x, 0, r.y, up.y, -f.y, 0, r.z, up.z, -f.z, 0, -dot (r, cam.eye), -dot (up, cam.eye), dot (f, cam.eye), 1 } };
        // (OpenGL's depth runs from -1 to 1: its own projection, the same picture)
        const M4 proj { { k * (float) h / (float) w, 0, 0, 0, 0, k, 0, 0, 0, 0, (farZ + nearZ) / (nearZ - farZ), -1, 0, 0, 2.0f * nearZ * farZ / (nearZ - farZ), 0 } };
        u.vp = mul (proj, view); u.ivp = inverse (u.vp);
        auto put = [] (float* d, V3 v, float last) { d[0] = v.x; d[1] = v.y; d[2] = v.z; d[3] = last; };
        put (u.cam, cam.eye, picture.workLight); put (u.right, r, picture.flare); put (u.up, up, 0);
        int n = 0;
        for (const auto& b : picture.beams)
        {
            if (n >= kMaxBeams || b.level <= 0.003f) continue;
            auto& l = u.l[n++];
            const float a = b.halfAngleDeg * 3.14159265f / 180.0f;
            put (l.pos, b.pos, std::cos (a)); put (l.dir, norm (b.dir), std::tan (a));
            l.col[0] = b.r; l.col[1] = b.g; l.col[2] = b.b; l.col[3] = b.level;
            l.misc[0] = b.lens; l.misc[1] = b.reach; l.misc[2] = b.shaft; l.misc[3] = goboCode (b);
        }
        u.par[0] = haze; u.par[1] = (float) n; u.par[2] = (float) w; u.par[3] = (float) h;

        glBindBuffer (GL_UNIFORM_BUFFER, gpu->ubo);
        glBufferSubData (GL_UNIFORM_BUFFER, 0, sizeof (u), &u);
        glBindBufferBase (GL_UNIFORM_BUFFER, 0, gpu->ubo);
        useLogo (picture.logo);

        // 1. the stage and the band, multisampled, then resolved into the picture and the depth the beams look at
        glBindVertexArray (gpu->vao);
        const auto bytes = (GLsizeiptr) (tris.size() * sizeof (Vertex));
        if (verts == 0) glGenBuffers (1, &verts);
        glBindBuffer (GL_ARRAY_BUFFER, verts);
        if (bytes > vertsBytes) { glBufferData (GL_ARRAY_BUFFER, bytes * 2, nullptr, GL_STREAM_DRAW); vertsBytes = bytes * 2; }
        glBufferSubData (GL_ARRAY_BUFFER, 0, bytes, tris.data());
        const auto vstride = (GLsizei) sizeof (Vertex);
        glEnableVertexAttribArray (0); glVertexAttribPointer (0, 3, GL_FLOAT, GL_FALSE, vstride, (const void*) 0);
        glEnableVertexAttribArray (1); glVertexAttribPointer (1, 3, GL_FLOAT, GL_FALSE, vstride, (const void*) 12);
        glEnableVertexAttribArray (2); glVertexAttribPointer (2, 4, GL_FLOAT, GL_FALSE, vstride, (const void*) 24);
        glEnableVertexAttribArray (3); glVertexAttribPointer (3, 4, GL_FLOAT, GL_FALSE, vstride, (const void*) 40);

        glBindFramebuffer (GL_FRAMEBUFFER, msFbo);
        glViewport (0, 0, w, h);
        glDisable (GL_BLEND); glDisable (GL_CULL_FACE);
        glEnable (GL_DEPTH_TEST); glDepthFunc (GL_LESS); glDepthMask (GL_TRUE);
        glClearColor (picture.background.x, picture.background.y, picture.background.z, 1.0f);
        glClearDepth (1.0);
        glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUseProgram (gpu->scene);
        glActiveTexture (GL_TEXTURE0); glBindTexture (GL_TEXTURE_2D, logo);
        glDrawArrays (GL_TRIANGLES, 0, (GLsizei) tris.size());
        for (GLuint a = 0; a < 4; ++a) glDisableVertexAttribArray (a);
        glBindFramebuffer (GL_READ_FRAMEBUFFER, msFbo);
        glBindFramebuffer (GL_DRAW_FRAMEBUFFER, resolveFbo);
        glBlitFramebuffer (0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);

        // 2. the beams and the glow, added onto the picture (depth: only read)
        if (n > 0)
        {
            glBindFramebuffer (GL_FRAMEBUFFER, hdrFbo);
            glDisable (GL_DEPTH_TEST); glDepthMask (GL_FALSE);
            glEnable (GL_BLEND); glBlendFunc (GL_ONE, GL_ONE);
            glActiveTexture (GL_TEXTURE0); glBindTexture (GL_TEXTURE_2D, depthTex);
            glUseProgram (gpu->beam);
            // (each pixel once, whether the eye is in the beam or not: only the far side of the cone is drawn; its
            // triangles turn counterclockwise seen from inside, the way the Metal one keeps them)
            glEnable (GL_CULL_FACE); glFrontFace (GL_CCW); glCullFace (GL_BACK);
            glDrawArraysInstanced (GL_TRIANGLES, 0, 20 * 9, n);
            glDisable (GL_CULL_FACE);
            glUseProgram (gpu->flare);
            glDrawArraysInstanced (GL_TRIANGLES, 0, 6, n);
            glDisable (GL_BLEND);
        }

        // 3. the tone, into 8 bits
        glBindFramebuffer (GL_FRAMEBUFFER, outFbo);
        glDisable (GL_DEPTH_TEST);
        glActiveTexture (GL_TEXTURE0); glBindTexture (GL_TEXTURE_2D, hdrTex);
        glUseProgram (gpu->tone);
        glDrawArrays (GL_TRIANGLES, 0, 3);

        // 4. the pixels, the top row first (OpenGL's first row is the bottom one)
        rows.resize ((size_t) w * 4 * (size_t) h);
        glPixelStorei (GL_PACK_ALIGNMENT, 4);
        glReadPixels (0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, rows.data());
        glUseProgram (0); glBindVertexArray (0);
        glBindFramebuffer (GL_FRAMEBUFFER, 0);
        if (glGetError() != GL_NO_ERROR) return false;
        for (int y = 0; y < h; ++y)
            std::memcpy (bgra + (size_t) y * stride, rows.data() + (size_t) (h - 1 - y) * (size_t) w * 4, (size_t) w * 4);
        return true;
    }

    /** The logo as a texture, made again when it's another one; none: a clear dot. */
    void useLogo (const Picture::Logo* l)
    {
        const int version = l != nullptr && ! l->rgba.empty() ? l->version : 0;
        if (logo != 0 && version == logoVersion) return;
        logoVersion = version;
        if (logo == 0) glGenTextures (1, &logo);
        const uint8_t clear[4] {};
        const int w = version != 0 ? l->width : 1, h = version != 0 ? l->height : 1;
        glBindTexture (GL_TEXTURE_2D, logo);
        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, version != 0 ? l->rgba.data() : clear);
        const bool mips = w > 1 && h > 1;
        if (mips) glGenerateMipmap (GL_TEXTURE_2D);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    static GLuint texture (GLenum format, GLenum base, GLenum type, int w, int h)
    {
        GLuint t = 0;
        glGenTextures (1, &t);
        glBindTexture (GL_TEXTURE_2D, t);
        glTexImage2D (GL_TEXTURE_2D, 0, (GLint) format, w, h, 0, base, type, nullptr);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return t;
    }

    bool makeTargets (int w, int h)
    {
        width = w; height = h;
        glGenRenderbuffers (1, &msColour);
        glBindRenderbuffer (GL_RENDERBUFFER, msColour);
        glRenderbufferStorageMultisample (GL_RENDERBUFFER, 4, GL_RGBA16F, w, h);
        glGenRenderbuffers (1, &msDepth);
        glBindRenderbuffer (GL_RENDERBUFFER, msDepth);
        glRenderbufferStorageMultisample (GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT32F, w, h);
        glBindRenderbuffer (GL_RENDERBUFFER, 0);
        hdrTex   = texture (GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, w, h);
        depthTex = texture (GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, w, h);
        outTex   = texture (GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, w, h);
        bool complete = true;
        auto fbo = [&] (std::initializer_list<std::pair<GLenum, GLuint>> textures, std::initializer_list<std::pair<GLenum, GLuint>> buffers)
        {
            GLuint f = 0;
            glGenFramebuffers (1, &f);
            glBindFramebuffer (GL_FRAMEBUFFER, f);
            for (auto [at, t] : textures) glFramebufferTexture2D (GL_FRAMEBUFFER, at, GL_TEXTURE_2D, t, 0);
            for (auto [at, b] : buffers) glFramebufferRenderbuffer (GL_FRAMEBUFFER, at, GL_RENDERBUFFER, b);
            complete = complete && glCheckFramebufferStatus (GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            return f;
        };
        msFbo      = fbo ({}, { { GL_COLOR_ATTACHMENT0, msColour }, { GL_DEPTH_ATTACHMENT, msDepth } });
        resolveFbo = fbo ({ { GL_COLOR_ATTACHMENT0, hdrTex }, { GL_DEPTH_ATTACHMENT, depthTex } }, {});
        hdrFbo     = fbo ({ { GL_COLOR_ATTACHMENT0, hdrTex } }, {});
        outFbo     = fbo ({ { GL_COLOR_ATTACHMENT0, outTex } }, {});
        glBindFramebuffer (GL_FRAMEBUFFER, 0);
        if (! complete) { freeTargets(); return false; }
        return true;
    }

    void freeTargets()
    {
        for (GLuint* f : { &msFbo, &resolveFbo, &hdrFbo, &outFbo }) if (*f != 0) { glDeleteFramebuffers (1, f); *f = 0; }
        for (GLuint* b : { &msColour, &msDepth }) if (*b != 0) { glDeleteRenderbuffers (1, b); *b = 0; }
        for (GLuint* t : { &hdrTex, &depthTex, &outTex }) if (*t != 0) { glDeleteTextures (1, t); *t = 0; }
        width = height = 0;
    }

    std::shared_ptr<Gpu> gpu;
    GLuint verts = 0; GLsizeiptr vertsBytes = 0;
    GLuint msColour = 0, msDepth = 0, hdrTex = 0, depthTex = 0, outTex = 0;
    GLuint msFbo = 0, resolveFbo = 0, hdrFbo = 0, outFbo = 0;
    GLuint logo = 0; int logoVersion = 0;
    int width = 0, height = 0;
    std::vector<uint8_t> rows;
};

std::shared_ptr<Gpu> sharedGpu (std::string& error)
{
    static std::weak_ptr<Gpu> shared;        // (message thread)
    static std::string failed;               // (a computer that can't once can't later either: not tried again)
    if (! failed.empty()) { error = failed; return nullptr; }
    auto gpu = shared.lock();
    if (gpu == nullptr)
    {
        gpu = std::make_shared<Gpu>();
        if (! gpu->init (error)) { failed = error.empty() ? "no OpenGL" : error; return nullptr; }
        shared = gpu;
    }
    return gpu;
}
} // namespace

std::unique_ptr<Renderer> createOpenGLRenderer (std::string& error)
{
    auto gpu = sharedGpu (error);
    if (gpu == nullptr) return nullptr;
    return std::make_unique<GlRenderer> (std::move (gpu));
}

bool openGLAvailable()
{
    static const bool can = [] { std::string error; return createOpenGLRenderer (error) != nullptr; }();
    return can;
}

#if ! JUCE_MAC
// Windows and Linux: OpenGL is the 3D view's drawing (the Mac has Metal, StageRendererMac.mm)
bool Renderer::available() { return openGLAvailable(); }
std::unique_ptr<Renderer> Renderer::create (std::string& error) { return createOpenGLRenderer (error); }
#endif

} // namespace sl::stage3d
