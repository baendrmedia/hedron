// The 3D stage view's drawing on the Mac (StageRenderer.h), with Metal.

#include "StageRenderer.h"
#import <Metal/Metal.h>
#include <cstring>
#include <cstdlib>

namespace sl::stage3d
{
static const char* const kShaders = R"MSL(
#include <metal_stdlib>
using namespace metal;
struct L { float4 pos, dir, col, misc; };   // pos.w cos outer, dir.w tan, col.w level, misc: lens, reach, shaft, gobo
struct U { float4x4 vp, ivp; float4 cam, par, right, up; L l[60]; };   // par: haze, n, w, h; right.w: flare
// a gobo: how much light gets through at q (the beam's cross-section, 1 at its edge); g = misc.w: the gobo's number,
// the fraction its turn (0: open)
float goboShape (int k, float2 q)
{
    float r = length (q), th = atan2 (q.y, q.x), m = 1.0;
    if (k == 1) { m = smoothstep (0.20, 0.15, r); for (int i = 0; i < 6; ++i) m = max (m, smoothstep (0.19, 0.14, length (q - 0.58 * float2 (cos (float (i) * 1.0472), sin (float (i) * 1.0472))))); }
    else if (k == 2) m = smoothstep (0.34, 0.20, abs (sin (3.0 * th))) * smoothstep (0.04, 0.12, r);
    else if (k == 3) m = smoothstep (-0.06, 0.06, sin (q.x * 7.0 + sin (q.y * 5.0) * 1.7) * sin (q.y * 6.0 + sin (q.x * 4.0) * 1.3));
    else if (k == 4) m = smoothstep (0.16, 0.24, abs (fract (q.x * 2.0 + 0.5) - 0.5));
    else if (k == 5) m = smoothstep (0.36, 0.42, r) * smoothstep (0.80, 0.74, r) + smoothstep (0.16, 0.11, r);
    else if (k == 6) m = smoothstep (0.15, 0.30, cos (3.0 * th)) * smoothstep (0.12, 0.22, r);
    else if (k >= 7) m = max (smoothstep (0.17, 0.11, abs (q.x)), smoothstep (0.17, 0.11, abs (q.y)));
    return 0.02 + 0.98 * m;
}
float goboAt (float g, float3 rel, float3 V, float tn)   // rel: from the cone's point to the place
{
    int k = int (floor (g));
    if (k <= 0) return 1.0;
    float3 a = normalize (abs (V.y) < 0.95 ? cross (V, float3 (0.0, 1.0, 0.0)) : cross (V, float3 (1.0, 0.0, 0.0))), b = cross (V, a);
    float h = max (dot (rel, V), 1e-3), t = fract (g) * 6.2831853, c = cos (t), s = sin (t);
    float2 q = float2 (dot (rel, a), dot (rel, b)) / (h * tn);
    return goboShape (k, float2 (c * q.x - s * q.y, s * q.x + c * q.y));
}

struct VI { float3 p [[attribute(0)]]; float3 n [[attribute(1)]]; float4 c [[attribute(2)]]; float4 m [[attribute(3)]]; };
struct VO { float4 pos [[position]]; float3 w, n; float4 c, m; };   // m: logo u, v, gloss, logo
vertex VO sceneV (VI v [[stage_in]], constant U& u [[buffer(1)]]) { VO o; o.pos = u.vp * float4 (v.p, 1); o.w = v.p; o.n = v.n; o.c = v.c; o.m = v.m; return o; }
fragment float4 sceneF (VO i [[stage_in]], constant U& u [[buffer(1)]], texture2d<float> logo [[texture(0)]])
{
    constexpr sampler smooth (filter::linear, mip_filter::linear, address::clamp_to_edge);
    float3 n = normalize (i.n), view = normalize (u.cam.xyz - i.w);
    if (dot (n, view) < 0) n = -n;
    float3 base = i.c.rgb, shine = 0;
    float self = i.c.a;
    if (i.m.w > 0.5 && all (i.m.xy >= 0) && all (i.m.xy <= 1))
    {
        float4 t = logo.sample (smooth, i.m.xy);
        base = mix (base, pow (t.rgb, 2.2) * 0.9, t.a);
        self = max (self, t.a * 0.035);                       // (it can just be made out when nothing lights it)
    }
    float gloss = i.m.z, sharp = mix (6.0, 90.0, gloss);
    float3 light = float3 (0.16, 0.165, 0.18) * u.cam.w * (0.55 + 0.45 * saturate (dot (n, normalize (float3 (0.3, 0.8, 0.5))))) + float3 (0.022, 0.024, 0.030) * (0.6 + 0.4 * n.y) + 0.02 * pow (1 - saturate (dot (n, view)), 3);
    for (int k = 0; k < int (u.par.y); ++k)
    {
        constant L& l = u.l[k];
        float3 d = i.w - l.pos.xyz; float dist = length (d); d /= max (dist, 1e-3);
        float spot = smoothstep (l.pos.w, mix (l.pos.w, 1.0, 0.6), dot (d, l.dir.xyz));
        float tnk = max (l.dir.w, 0.01);
        spot *= goboAt (l.misc.w, i.w - (l.pos.xyz - l.dir.xyz * (l.misc.x / tnk)), l.dir.xyz, tnk);
        float lam = saturate (dot (n, -d)) * 0.85 + 0.15;
        float3 hit = l.col.rgb * l.col.w * spot * 7.0 / (1 + 0.45 * dist * dist);
        light += hit * lam;
        if (gloss > 0)
        {
            // the light itself in it, and a little of it wherever it stands (a lamp's face glints on chrome from all sides)
            float s = pow (saturate (dot (n, normalize (view - d))), sharp);
            shine += (hit * 1.6 + l.col.rgb * l.col.w * 0.8 / (1 + 0.3 * dist * dist)) * s * gloss;
        }
        light += l.col.rgb * l.col.w * 0.05 * u.par.x / (1 + 0.6 * dist * dist);          // what the haze throws around
    }
    if (gloss > 0) shine += gloss * 0.035 * (pow (1 - saturate (dot (n, view)), 3) + 0.5 * saturate (n.y));      // a dark room round it
    return float4 (base * light * (1 - 0.5 * gloss) + base * self + shine * mix (float3 (1), base * 1.5, saturate (gloss * 1.2 - 0.3)), 1);
}
struct BO { float4 pos [[position]]; float3 w; uint k [[flat]]; };
vertex BO beamV (uint vid [[vertex_id]], uint iid [[instance_id]], constant U& u [[buffer(1)]])
{
    // a closed cone of 20 sides, a little wider than the beam: side (2 triangles) and the end cap (1)
    const int N = 20; constant L& l = u.l[iid];
    float3 ax = l.dir.xyz, a = normalize (abs (ax.y) < 0.95 ? cross (ax, float3 (0,1,0)) : cross (ax, float3 (1,0,0))), b = cross (ax, a);
    int seg = int (vid) / 9, c = int (vid) % 9;
    float g = 1.03 / cos (M_PI_F / N), r0 = l.misc.x * g, r1 = (l.misc.x + l.dir.w * l.misc.y) * g;
    float a0 = 2 * M_PI_F * seg / N, a1 = 2 * M_PI_F * (seg + 1) / N;
    float3 e0 = a * cos (a0) + b * sin (a0), e1 = a * cos (a1) + b * sin (a1);
    float3 base = l.pos.xyz, end = base + ax * l.misc.y;
    float3 p[9] = { base + e0 * r0, end + e0 * r1, end + e1 * r1,  base + e0 * r0, end + e1 * r1, base + e1 * r0,  end, end + e1 * r1, end + e0 * r1 };
    BO o; o.w = p[c]; o.pos = u.vp * float4 (o.w, 1); o.k = iid; return o;
}
fragment float4 beamF (BO i [[stage_in]], bool front [[front_facing]], constant U& u [[buffer(1)]], depth2d<float> depth [[texture(0)]])
{
    constant L& l = u.l[i.k];
    float3 O = u.cam.xyz, D = normalize (i.w - O), V = l.dir.xyz;
    float tn = max (l.dir.w, 0.01), cs2 = 1 / (1 + tn * tn);
    float back = l.misc.x / tn;                            // the cone's point lies behind the lens
    float3 co = O - (l.pos.xyz - V * back);
    float dv = dot (D, V), cv = dot (co, V);
    float A = dv * dv - cs2, B = 2 * (dv * cv - dot (D, co) * cs2), C = cv * cv - dot (co, co) * cs2, disc = B * B - 4 * A * C;
    float t0 = 0, t1 = 1e4;
    if (abs (dv) > 1e-5)
    {
        float s0 = (back - cv) / dv, s1 = (back + l.misc.y - cv) / dv;
        t0 = max (t0, min (s0, s1)); t1 = min (t1, max (s0, s1));
    }
    if (abs (A) < 1e-6 || disc < 0) discard_fragment();
    float q = sqrt (max (disc, 0.0)), ra = (-B - q) / (2 * A), rb = (-B + q) / (2 * A), lo = min (ra, rb), hi = max (ra, rb);
    if (A < 0) { t0 = max (t0, lo); t1 = min (t1, hi); }
    else if (dv > 0) t0 = max (t0, hi);
    else t1 = min (t1, lo);
    uint2 px = uint2 (i.pos.xy);
    float z = depth.read (px);
    float4 w = u.ivp * float4 (2 * i.pos.x / u.par.z - 1, 1 - 2 * i.pos.y / u.par.w, z, 1);
    t1 = min (t1, length (w.xyz / w.w - O));
    if (t1 <= t0) discard_fragment();
    int S = l.misc.w >= 1 ? 14 : 6; float sum = 0, dt = (t1 - t0) / S;   // (a gobo's shapes need more)
    for (int s = 0; s < S; ++s)
    {
        float3 p = co + D * (t0 + dt * (s + 0.5));
        float h = dot (p, V), rad = length (p - V * h) / max (h * tn, 1e-3), dist = h - back;
        float edge = saturate (1 - rad * rad) * smoothstep (1.0, 0.55, dist / l.misc.y);   // (fades out before its end)
        float e2 = edge * edge * goboAt (l.misc.w, p, V, tn);
        sum += e2 * l.misc.x * l.misc.x / ((l.misc.x + dist * tn) * (l.misc.x + dist * tn)) + e2 * 0.12 / (1 + 0.16 * dist * dist);
    }
    float phase = 0.55 + 0.9 * pow (saturate (dot (V, -D)), 6.0);
    return float4 (l.col.rgb * l.col.w * u.par.x * l.misc.z * phase * sum * dt * 4.2, 0);
}
struct FO { float4 pos [[position]]; float2 q; float3 w; uint k [[flat]]; float s [[flat]]; };
vertex FO flareV (uint vid [[vertex_id]], uint iid [[instance_id]], constant U& u [[buffer(1)]])
{
    float2 c[6] = { {-1,-1},{1,-1},{1,1}, {-1,-1},{1,1},{-1,1} };
    constant L& l = u.l[iid];
    float face = saturate (dot (l.dir.xyz, normalize (u.cam.xyz - l.pos.xyz)));
    FO o; o.q = c[vid]; o.k = iid; o.s = 0.12 + 1.6 * pow (face, 5.0);
    float size = 0.10 + 0.60 * pow (face, 3.0) * l.col.w;
    o.w = l.pos.xyz + (u.right.xyz * o.q.x + u.up.xyz * o.q.y) * size;
    o.pos = u.vp * float4 (o.w, 1); return o;
}
fragment float4 flareF (FO i [[stage_in]], constant U& u [[buffer(1)]], depth2d<float> depth [[texture(0)]])
{
    constant L& l = u.l[i.k];
    float4 w = u.ivp * float4 (2 * i.pos.x / u.par.z - 1, 1 - 2 * i.pos.y / u.par.w, depth.read (uint2 (i.pos.xy)), 1);
    if (length (w.xyz / w.w - u.cam.xyz) < length (l.pos.xyz - u.cam.xyz) - 0.30) discard_fragment();
    float d = length (i.q), g = pow (saturate (1 - d), 3.0) + 1.5 * smoothstep (0.16, 0.05, d);
    return float4 (mix (l.col.rgb, float3 (1), 0.25 * smoothstep (0.16, 0.05, d)) * l.col.w * g * i.s * u.right.w, 0);
}
struct TO { float4 pos [[position]]; };
vertex TO toneV (uint vid [[vertex_id]]) { float2 p = float2 ((vid << 1) & 2, vid & 2); TO o; o.pos = float4 (p * 2 - 1, 0, 1); return o; }
fragment float4 toneF (TO i [[stage_in]], texture2d<float> t [[texture(0)]])
{
    float3 c = t.read (uint2 (i.pos.xy)).rgb * 2.3;
    c = saturate ((c * (2.2 * c + 0.03)) / (c * (2.1 * c + 0.59) + 0.14));
    c = pow (c, 1 / 2.2);
    float n = fract (sin (dot (i.pos.xy, float2 (12.9898, 78.233))) * 43758.5453) - 0.5;   // hides the steps in the dark
    return float4 (c + n / 255.0, 1);
}
)MSL";

struct M4 { float m[16]; };
static M4 mul (const M4& a, const M4& b)
{
    M4 r {};
    for (int c = 0; c < 4; ++c) for (int row = 0; row < 4; ++row)
        for (int k = 0; k < 4; ++k) r.m[c * 4 + row] += a.m[k * 4 + row] * b.m[c * 4 + k];
    return r;
}
static M4 inverse (const M4& in)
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
struct GpuU { M4 vp, ivp; float cam[4], par[4], right[4], up[4]; GpuL l[Renderer::kMaxBeams]; };
static_assert (sizeof (GpuU) <= 4096);     // (what Metal takes with setBytes)

/** The graphics chip and the compiled drawing programs: made once, shared by every 3D view. */
struct Gpu
{
    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> scene, beam, flare, tone;
    id<MTLDepthStencilState> depthState;

    bool init (std::string& error)
    {
        device = MTLCreateSystemDefaultDevice();
        if (device == nil) { error = "this Mac has no Metal graphics"; return false; }
        queue = [device newCommandQueue];
        NSError* e = nil;
        id<MTLLibrary> lib = [device newLibraryWithSource:[NSString stringWithUTF8String:kShaders] options:nil error:&e];
        if (lib == nil) { error = e.localizedDescription.UTF8String; return false; }
        auto pipe = [&] (const char* v, const char* f, MTLPixelFormat fmt, int samples, bool add, bool depthAtt, bool verts)
        {
            auto* d = [MTLRenderPipelineDescriptor new];
            d.vertexFunction = [lib newFunctionWithName:[NSString stringWithUTF8String:v]];
            d.fragmentFunction = [lib newFunctionWithName:[NSString stringWithUTF8String:f]];
            d.colorAttachments[0].pixelFormat = fmt;
            d.rasterSampleCount = (NSUInteger) samples;
            if (depthAtt) d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            if (add)
            {
                auto* c = d.colorAttachments[0];
                c.blendingEnabled = YES;
                c.sourceRGBBlendFactor = c.destinationRGBBlendFactor = MTLBlendFactorOne;
                c.sourceAlphaBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOne;
            }
            if (verts)
            {
                auto* vd = [MTLVertexDescriptor new];
                vd.attributes[0].format = vd.attributes[1].format = MTLVertexFormatFloat3;
                vd.attributes[2].format = vd.attributes[3].format = MTLVertexFormatFloat4;
                vd.attributes[1].offset = 12;
                vd.attributes[2].offset = 24;
                vd.attributes[3].offset = 40;
                vd.layouts[0].stride = sizeof (Vertex);
                d.vertexDescriptor = vd;
            }
            NSError* err = nil;
            id<MTLRenderPipelineState> p = [device newRenderPipelineStateWithDescriptor:d error:&err];
            if (p == nil) error = err.localizedDescription.UTF8String;
            return p;
        };
        scene = pipe ("sceneV", "sceneF", MTLPixelFormatRGBA16Float, 4, false, true, true);
        beam  = pipe ("beamV", "beamF", MTLPixelFormatRGBA16Float, 1, true, false, false);
        flare = pipe ("flareV", "flareF", MTLPixelFormatRGBA16Float, 1, true, false, false);
        tone  = pipe ("toneV", "toneF", MTLPixelFormatBGRA8Unorm, 1, false, false, false);
        auto* dd = [MTLDepthStencilDescriptor new];
        dd.depthCompareFunction = MTLCompareFunctionLess;
        dd.depthWriteEnabled = YES;
        depthState = [device newDepthStencilStateWithDescriptor:dd];
        return scene != nil && beam != nil && flare != nil && tone != nil;
    }
};

class MetalRenderer final : public Renderer
{
public:
    explicit MetalRenderer (std::shared_ptr<Gpu> g) : gpu (std::move (g)) {}

    bool render (const Picture& picture, int w, int h, uint8_t* bgra, size_t stride) override
    {
        const auto& tris = picture.triangles;
        const auto& cam = picture.camera;
        const float haze = picture.haze;
        if (w < 1 || h < 1 || tris.empty()) return false;
        @autoreleasepool
        {
            if (w != width || h != height) makeTargets (w, h);

            GpuU u {};
            const V3 f = norm (cam.target - cam.eye), r = norm (cross (f, { 0, 1, 0 })), up = cross (r, f);
            const float k = 1.0f / std::tan (cam.fovDeg * 0.5f * (float) M_PI / 180.0f), nearZ = 0.1f, farZ = 60.0f;
            const M4 view { { r.x, up.x, -f.x, 0, r.y, up.y, -f.y, 0, r.z, up.z, -f.z, 0, -dot (r, cam.eye), -dot (up, cam.eye), dot (f, cam.eye), 1 } };
            const M4 proj { { k * (float) h / (float) w, 0, 0, 0, 0, k, 0, 0, 0, 0, farZ / (nearZ - farZ), -1, 0, 0, nearZ * farZ / (nearZ - farZ), 0 } };
            u.vp = mul (proj, view); u.ivp = inverse (u.vp);
            auto put = [] (float* d, V3 v, float last) { d[0] = v.x; d[1] = v.y; d[2] = v.z; d[3] = last; };
            put (u.cam, cam.eye, picture.workLight); put (u.right, r, picture.flare); put (u.up, up, 0);
            int n = 0;
            for (const auto& b : picture.beams)
            {
                if (n >= kMaxBeams || b.level <= 0.003f) continue;
                auto& l = u.l[n++];
                const float a = b.halfAngleDeg * (float) M_PI / 180.0f;
                put (l.pos, b.pos, std::cos (a)); put (l.dir, norm (b.dir), std::tan (a));
                l.col[0] = b.r; l.col[1] = b.g; l.col[2] = b.b; l.col[3] = b.level;
                l.misc[0] = b.lens; l.misc[1] = b.reach; l.misc[2] = b.shaft; l.misc[3] = goboCode (b);
            }
            u.par[0] = haze; u.par[1] = (float) n; u.par[2] = (float) w; u.par[3] = (float) h;

            const size_t bytes = tris.size() * sizeof (Vertex);
            if (verts == nil || verts.length < bytes) verts = [gpu->device newBufferWithLength:bytes * 2 options:MTLResourceStorageModeShared];
            std::memcpy (verts.contents, tris.data(), bytes);      // (we wait for each frame, so it's never in use here)

            id<MTLCommandBuffer> cb = [gpu->queue commandBuffer];
            if (cb == nil || pixels == nil) return false;
            useLogo (picture.logo, cb);
            {
                auto* p = [MTLRenderPassDescriptor renderPassDescriptor];
                p.colorAttachments[0].texture = msColour; p.colorAttachments[0].resolveTexture = hdr;
                p.colorAttachments[0].loadAction = MTLLoadActionClear; p.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
                p.colorAttachments[0].clearColor = MTLClearColorMake (picture.background.x, picture.background.y, picture.background.z, 1);
                p.depthAttachment.texture = msDepth; p.depthAttachment.resolveTexture = depth;
                p.depthAttachment.loadAction = MTLLoadActionClear; p.depthAttachment.storeAction = MTLStoreActionMultisampleResolve;
                p.depthAttachment.clearDepth = 1.0;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:p];
                [e setRenderPipelineState:gpu->scene]; [e setDepthStencilState:gpu->depthState];
                [e setVertexBuffer:verts offset:0 atIndex:0];
                [e setFragmentTexture:logo atIndex:0];
                [e setVertexBytes:&u length:sizeof (u) atIndex:1]; [e setFragmentBytes:&u length:sizeof (u) atIndex:1];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:tris.size()];
                [e endEncoding];
            }
            if (n > 0)
            {
                auto* p = [MTLRenderPassDescriptor renderPassDescriptor];
                p.colorAttachments[0].texture = hdr; p.colorAttachments[0].loadAction = MTLLoadActionLoad; p.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:p];
                [e setVertexBytes:&u length:sizeof (u) atIndex:1]; [e setFragmentBytes:&u length:sizeof (u) atIndex:1];
                [e setFragmentTexture:depth atIndex:0];
                [e setRenderPipelineState:gpu->beam];
                // (each pixel once, whether the eye is in the beam or not: only the far side of the cone is drawn; its
                // triangles turn counterclockwise seen from inside)
                [e setFrontFacingWinding:MTLWindingCounterClockwise]; [e setCullMode:MTLCullModeBack];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:20 * 9 instanceCount:(NSUInteger) n];
                [e setRenderPipelineState:gpu->flare]; [e setCullMode:MTLCullModeNone];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:(NSUInteger) n];
                [e endEncoding];
            }
            {
                auto* p = [MTLRenderPassDescriptor renderPassDescriptor];
                p.colorAttachments[0].texture = out; p.colorAttachments[0].loadAction = MTLLoadActionDontCare; p.colorAttachments[0].storeAction = MTLStoreActionStore;
                id<MTLRenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:p];
                [e setRenderPipelineState:gpu->tone]; [e setFragmentTexture:hdr atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                [e endEncoding];
            }
            {
                // the finished picture as plain rows of pixels (much quicker to pick up than asking the texture for them)
                id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
                [e copyFromTexture:out sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake (0, 0, 0) sourceSize:MTLSizeMake ((NSUInteger) w, (NSUInteger) h, 1)
                          toBuffer:pixels destinationOffset:0 destinationBytesPerRow:rowBytes destinationBytesPerImage:rowBytes * (NSUInteger) h];
                [e endEncoding];
            }
            [cb commit];
            [cb waitUntilCompleted];
            if (cb.status != MTLCommandBufferStatusCompleted) return false;
            const auto* from = static_cast<const uint8_t*> (pixels.contents);
            if (stride == rowBytes) std::memcpy (bgra, from, rowBytes * (size_t) h);
            else for (int y = 0; y < h; ++y) std::memcpy (bgra + (size_t) y * stride, from + (size_t) y * rowBytes, (size_t) w * 4);
        }
        return true;
    }

private:
    /** The logo as a texture, made again when it's another one; none: a clear dot. */
    void useLogo (const Picture::Logo* l, id<MTLCommandBuffer> cb)
    {
        const int version = l != nullptr && ! l->rgba.empty() ? l->version : 0;
        if (logo != nil && version == logoVersion) return;
        logoVersion = version;
        const uint8_t clear[4] {};
        const int w = version != 0 ? l->width : 1, h = version != 0 ? l->height : 1;
        auto* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:(NSUInteger) w height:(NSUInteger) h mipmapped:w > 1 && h > 1];
        d.usage = MTLTextureUsageShaderRead;
        logo = [gpu->device newTextureWithDescriptor:d];
        [logo replaceRegion:MTLRegionMake2D (0, 0, (NSUInteger) w, (NSUInteger) h) mipmapLevel:0 withBytes:version != 0 ? l->rgba.data() : clear bytesPerRow:(NSUInteger) w * 4];
        if (logo.mipmapLevelCount > 1)
        {
            id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
            [e generateMipmapsForTexture:logo];
            [e endEncoding];
        }
    }

    void makeTargets (int w, int h)
    {
        width = w; height = h;
        auto tex = [&] (MTLPixelFormat fmt, int samples, MTLTextureUsage use, MTLStorageMode mode)
        {
            auto* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt width:(NSUInteger) w height:(NSUInteger) h mipmapped:NO];
            d.usage = use; d.storageMode = mode;
            if (samples > 1) { d.textureType = MTLTextureType2DMultisample; d.sampleCount = (NSUInteger) samples; }
            return [gpu->device newTextureWithDescriptor:d];
        };
        const MTLTextureUsage rt = MTLTextureUsageRenderTarget, rd = (MTLTextureUsage) (MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
        msColour = tex (MTLPixelFormatRGBA16Float, 4, rt, MTLStorageModePrivate);
        msDepth  = tex (MTLPixelFormatDepth32Float, 4, rt, MTLStorageModePrivate);
        hdr      = tex (MTLPixelFormatRGBA16Float, 1, rd, MTLStorageModePrivate);
        depth    = tex (MTLPixelFormatDepth32Float, 1, rd, MTLStorageModePrivate);
        out      = tex (MTLPixelFormatBGRA8Unorm, 1, rt, MTLStorageModePrivate);
        rowBytes = ((size_t) w * 4 + 255) & ~(size_t) 255;
        pixels = [gpu->device newBufferWithLength:rowBytes * (size_t) h options:MTLResourceStorageModeShared];
    }

    std::shared_ptr<Gpu> gpu;
    id<MTLBuffer> verts, pixels;
    size_t rowBytes = 0;
    id<MTLTexture> msColour, msDepth, hdr, depth, out;
    id<MTLTexture> logo;
    int logoVersion = 0;
    int width = 0, height = 0;
};

bool Renderer::available() { return true; }

std::unique_ptr<Renderer> Renderer::create (std::string& error)
{
    // developer aid: HEDRON_3D_OPENGL=1 draws with the OpenGL one Windows and Linux use (StageRendererGL.cpp), to compare
    static const bool openGL = std::getenv ("HEDRON_3D_OPENGL") != nullptr;
    if (openGL) return createOpenGLRenderer (error);
    static std::weak_ptr<Gpu> shared;        // (message thread)
    auto gpu = shared.lock();
    if (gpu == nullptr)
    {
        gpu = std::make_shared<Gpu>();
        if (! gpu->init (error)) return nullptr;
        shared = gpu;
    }
    return std::make_unique<MetalRenderer> (std::move (gpu));
}

} // namespace sl::stage3d
