#include "TubeView.h"
#include "TubePages.h"
#include "AppSession.h"
#include "TubePlain.h"

namespace sl::tube
{

using namespace juce::gl;

static const char* const vertexSource = R"(
attribute vec2 p;
varying vec2 uv;
void main() { uv = vec2 (p.x * .5 + .5, .5 - p.y * .5); gl_Position = vec4 (p, 0., 1.); }
)";

static const char* const fragmentSource = R"(
varying vec2 uv;
uniform sampler2D src;
uniform vec2 res;         // the framebuffer's size
uniform float plain;      // 1: no tube, the pixels as they are
uniform float hardScan;   // how tight the beam is across a line
uniform float hardPix;    // how tight it is along the line
uniform float scanMix;    // 0: no scan lines, 1: full
uniform float bloomAmount;
uniform float bloomSize;  // its Gaussian's sigma, in tube pixels
uniform float mask;       // how strong the color tube's aperture grille is; 0 on a monochrome tube
uniform float phase;      // puts a scan line's middle on a screen pixel
uniform float time;
uniform float hum;
uniform float gain;       // the monitor's brightness knob
uniform sampler2D stage;  // the stage view's picture: where the framebuffer has a hole, as it is
uniform vec4 stageBox;    // where, in tube pixels
uniform float stageTube;  // 1: the stage view goes through the tube as well (in 3D): scan lines, glow, grille, flicker
bool fromStage = false;   // this point is in the stage view's hole: the pixels come from its picture
vec3 ToLinear (vec3 c) { return mix (c / 12.92, pow ((c + .055) / 1.055, vec3 (2.4)), step (.04045, c)); }
vec3 ToSrgb (vec3 c) { return mix (c * 12.92, 1.055 * pow (c, vec3 (.41666)) - .055, step (.0031308, c)); }
vec3 Fetch (vec2 pos, vec2 off)
{
    pos = (floor (pos * res + off) + .5) / res;
    // (for the glow: from the middle of a tube pixel, between the stage picture's four pixels under it)
    if (fromStage) return ToLinear (texture2D (stage, clamp ((pos * res - stageBox.xy) / stageBox.zw, 0., 1.)).rgb);
    if (pos.x < 0. || pos.x > 1. || pos.y < 0. || pos.y > 1.) return vec3 (0.);
    return ToLinear (texture2D (src, pos).rgb);
}
vec2 Dist (vec2 pos) { pos = pos * res; return -((pos - floor (pos)) - .5); }
float Gaus (float pos, float scale) { return exp2 (scale * pos * pos); }
vec3 Horz3 (vec2 pos, float off, float h)
{
    vec3 b = Fetch (pos, vec2 (-1., off)), c = Fetch (pos, vec2 (0., off)), d = Fetch (pos, vec2 (1., off));
    float dst = Dist (pos).x, wb = Gaus (dst - 1., h), wc = Gaus (dst, h), wd = Gaus (dst + 1., h);
    return (b * wb + c * wc + d * wd) / (wb + wc + wd);
}
float Scan (vec2 pos, float off, float h) { return Gaus (Dist (pos).y + off, h); }
vec3 Tri (vec2 pos)   // the three nearest scan lines light this point
{
    vec3 a = Horz3 (pos, -1., hardPix), b = Horz3 (pos, 0., hardPix), c = Horz3 (pos, 1., hardPix);
    float wa = Scan (pos, -1., hardScan), wb = Scan (pos, 0., hardScan), wc = Scan (pos, 1., hardScan);
    // without scan lines the rows blend only as much as the pixels along a line do (the softness)
    float sa = Scan (pos, -1., hardPix), sb = Scan (pos, 0., hardPix), sc = Scan (pos, 1., hardPix);
    return mix ((a * sa + b * sb + c * sc) / (sa + sb + sc), a * wa + b * wb + c * wc, scanMix);
}
vec3 Bloom (vec2 pos)   // light spreading in the glass: a Gaussian of the picture, bloomSize tube pixels wide
{
    vec2 d = Dist (pos); vec3 sum = vec3 (0.); float all = 0.;
    for (int j = -4; j <= 4; j++) for (int i = -4; i <= 4; i++)
    {
        vec2 o = vec2 (float (i), float (j)), q = d + o; float w = exp (-dot (q, q) / (2. * bloomSize * bloomSize));
        if (w < .004) continue;   // a small glow needs only the taps near the middle
        sum += Fetch (pos, o) * w; all += w;
    }
    return sum / all;
}
vec3 Mask (vec2 p)
{
    vec3 m = vec3 (.72); float x = fract (p.x / 3.);
    if (x < .333) m.r = 1.3; else if (x < .666) m.g = 1.3; else m.b = 1.3;
    return m;
}
void main()
{
    fromStage = stageBox.z > 0. && texture2D (src, (floor (uv * res) + .5) / res).a < .5;
    if (fromStage && (stageTube < .5 || plain > .5))
    {
        gl_FragColor = vec4 (texture2D (stage, clamp ((uv * res - stageBox.xy) / stageBox.zw, 0., 1.)).rgb * gain, 1.);
        return;
    }
    if (plain > .5) { gl_FragColor = vec4 (texture2D (src, (floor (uv * res) + .5) / res).rgb * gain, 1.); return; }
    vec2 pos = uv + vec2 (0., phase / res.y);
    // glow is light that leaks into the dark around something bright; where nearly everything around is lit
    // already there is little dark left to leak into, so it fades out there
    vec3 bl = Bloom (pos); float full = max (bl.r, max (bl.g, bl.b));
    // the stage view: its own picture at its own sharpness (the buttons' small letters stay readable), the scan lines
    // only shading it, gently; the glow and the rest as everywhere
    vec3 c = fromStage ? ToLinear (texture2D (stage, clamp ((uv * res - stageBox.xy) / stageBox.zw, 0., 1.)).rgb)
                         * mix (1., .62 + .45 * Gaus (Dist (pos).y, hardScan), scanMix)
                       : Tri (pos);
    c += bl * bloomAmount * (1. - smoothstep (.25, .7, full));
    c *= mix (vec3 (1.), Mask (gl_FragCoord.xy), mask);
    // the flicker: a soft darker band that drifts down the picture, slowly enough to follow, and a slow breathing
    float band = .5 - .5 * cos (6.2832 * clamp (fract (uv.y - time * .16) / .4, 0., 1.));
    c *= 1. - hum * (.07 * band + .012 * (.5 + .25 * (sin (time * 2.1) + sin (time * 3.7))));
    gl_FragColor = vec4 (ToSrgb (clamp (c, 0., 1.)) * gain, 1.);
}
)";

//==============================================================================
TubeView::TubeView (sl::app::AppSession& s, HedronProcessor& p) : session (s)
{
    look.load();
    pages = std::make_unique<Frontend> (s, p, look);
    pages->onLeave = [this] { if (onLeave) onLeave(); };
    // developer aid: HEDRON_TUBE_TAB=<0..6> starts on that page (for a picture of it, see HEDRON_TUBE_SHOT below)
    if (const auto t = juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_TAB", {}); t.isNotEmpty())
        pages->setTab (t.getIntValue());
    setOpaque (true);
    setWantsKeyboardFocus (true);
    stage = std::make_unique<LiveStage> (p);
    addChildComponent (*stage);
    started = juce::Time::getMillisecondCounterHiRes() * 0.001;

    const auto shot = juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_SHOT", {});
    if (shot.isNotEmpty()) { shotFile = juce::File (shot); tube.still = true; }
    useGl = juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_SOFTWARE", {}).isEmpty();
    context.setRenderer (this);
    context.setComponentPaintingEnabled (false);
    context.setContinuousRepainting (false);
    plainNow = ! plainLook();   // (so useLook sets everything up)
    useLook();
    // frames on the screen's beat; the timer only stands in when the screen gives none (no window yet, a hidden one)
    vblank = juce::VBlankAttachment (this, [this] (double screenTime)
    {
        // which pictures to draw goes by the screen's own times (even, unlike when this call comes)
        vblankAt = juce::Time::getMillisecondCounterHiRes() * 0.001;
        tick (vblankAt, screenTime);
    });
    startTimerHz (60);
}

TubeView::~TubeView()
{
    stopTimer();
    if (context.isAttached()) context.detach();
}

void TubeView::useLook()
{
    if (plainNow == plainLook()) return;
    plainNow = plainLook();
    look.plain = plainNow;
    shown.clear();
    if (plainNow) { if (context.isAttached()) context.detach(); }
    else if (useGl) context.attachTo (*this);
    setMouseCursor (juce::MouseCursor::NormalCursor);   // (the computer's own pointer in both themes: Ui::pointer)
    stage->themeChanged();
    repaint();
}

float TubeView::pixelScale() const
{
    float sc = juce::Component::getApproximateScaleFactorForComponent (this);
    if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds())) sc *= (float) d->scale;
    return juce::jmax (0.5f, sc);
}

float TubeView::unit() const { return plainNow ? plain::unit : (float) scale / pixelScale(); }

void TubeView::resized() { drawFrame(); }
void TubeView::visibilityChanged() { if (isShowing()) { grabKeyboardFocus(); } }

void TubeView::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (now - vblankAt > 0.1) tick (now, now);
}

void TubeView::tick (double now, double beat)
{
    if (! isShowing()) return;
    useLook();
    // sixty times a second while a hand is on it or the lights move (a fast strobe looks uneven at 30), thirty
    // otherwise, five while nobody can be looking; on a faster screen (120 Hz) every second of its pictures
    const bool fast = now - touchedAt < 0.6 || session.isPlaying() || stage->lively();
    const bool away = ! juce::Process::isForegroundProcess() && ! session.isPlaying();
    const double hz = fast ? 60.0 : away ? 5.0 : 30.0;
    if (shotFile == juce::File() && std::abs (beat - drewAt) < 0.75 / hz) return;
    drewAt = beat;
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    drawFrame();
    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
    for (auto* times : { &drawTimes, &stageTimes })
        while (! times->empty() && now - times->front() > 1.0) times->pop_front();
    for (auto* cost : { &frameCost, &stageCost })
        while (! cost->empty() && now - cost->front().first > 1.0) cost->pop_front();
    drawTimes.push_back (now);
    frameCost.push_back ({ now, ms });
    if (stageDrewNow) { stageTimes.push_back (now); stageCost.push_back ({ now, stageMsNow }); }
    if (shotFile != juce::File() && ++shotFrames == 90)
    {
        // a picture of the framebuffer as it is; the tube's own picture follows from the thread that draws it
        if (auto out = shotFile.getSiblingFile (shotFile.getFileNameWithoutExtension() + "-pixels.png").createOutputStream()) { out->setPosition (0); out->truncate(); juce::PNGImageFormat().writeImageToStream (picture(), *out); }
        if (useGl && context.isAttached()) shotWanted = true; else shotDone = true;
    }
    if (shotDone.load() || (shotFile != juce::File() && shotFrames > 600))
        if (auto* app = juce::JUCEApplicationBase::getInstance()) { shotFile = juce::File(); shotDone = false; juce::ignoreUnused (app); juce::JUCEApplicationBase::quit(); }   // (no question about the unsaved set)
}

bool TubeView::stageFrame()
{
    const auto& ask = pages->stageAsk;
    const float k = unit();
    stage->setColours (tube.c);
    // (a sheet or a menu over it: the mouse is theirs)
    stage->place (ask, juce::Rectangle<float> ((float) ask.x, (float) ask.y, (float) ask.w, (float) ask.h) * k, ! pages->sheetOpen() && ! tube.menuOpen());
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    // Terminal: a pixel a point (its own pixels are two points; at the screen's full resolution the stage took most of
    // the frame's time, its glows above all); Plain: sharp, at the screen's resolution
    const bool fresh = ask.on && stage->render (plainNow ? pixelScale() : 1.0f);
    stageMsNow = juce::Time::getMillisecondCounterHiRes() - t0;
    return fresh;
}

double TubeView::frameMs (bool stageOnly, bool slowest) const
{
    const auto& cost = stageOnly ? stageCost : frameCost;
    double most = 0.0, sum = 0.0;
    for (const auto& c : cost) { most = juce::jmax (most, c.second); sum += c.second; }
    return slowest ? most : (cost.empty() ? 0.0 : sum / (double) cost.size());
}

void TubeView::drawFrame()
{
    const float ps = pixelScale();
    scale = juce::jmax (2, juce::roundToInt (2.0f * ps));
    const float perUnit = plainNow ? plain::unit * ps : (float) scale;   // screen pixels a tube pixel
    const int w = juce::jmax (1, (int) std::floor ((float) getWidth() * ps / perUnit)), h = juce::jmax (1, (int) std::floor ((float) getHeight() * ps / perUnit));
    if (w != tube.s.W || h != tube.s.H) tube.s.size (w, h);
    tube.now = juce::Time::getMillisecondCounterHiRes() * 0.001 - started;
    look.plain = plainNow;
    tube.c.set (look);
    tube.s.clear (tube.c.bg);
    tube.begin();
    pages->draw (tube);
    tube.end();
    tube.pointer();
    const bool newStage = stageFrame();
    stageDrewNow = newStage;
    if (const auto t = stage->isVisible() ? stage->tip() : juce::String(); t.isNotEmpty()) tube.tip = t;
    {
        const auto* under = tube.mouse.on ? tube.under() : nullptr;
        const auto cursor = under == nullptr ? Region::arrow : under->cursor;
        const auto want = cursor == Region::ew ? juce::MouseCursor::LeftRightResizeCursor : cursor == Region::ns ? juce::MouseCursor::UpDownResizeCursor
                        : cursor == Region::cross ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor;
        if (getMouseCursor() != juce::MouseCursor (want)) setMouseCursor (want);
    }
    if (plainNow)
    {
        auto parts = plain::changes (tube.s.cmds, shown, plain::unit);
        if (shownColours.bg != tube.c.bg || shown.empty()) { parts.clear(); parts.add (getLocalBounds()); }
        shown.swap (tube.s.cmds);
        shownColours = tube.c;
        if (newStage) parts.add (stage->box().getSmallestIntegerContainer());
        for (const auto& r : parts) repaint (r);
        return;
    }
    const bool animated = look.crt && look.flicker > 0.0f && ! tube.still;
    bool changed = newStage;
    {
        const juce::ScopedLock sl (frontLock);
        if (front != tube.s.buf || frontW != w || frontH != h || frontScale != scale || std::memcmp (&frontLook.contrast, &look.contrast, sizeof (float) * 10) != 0 || frontLook.crt != look.crt || frontLook.colour != look.colour)
        {
            front = tube.s.buf; frontW = w; frontH = h; frontScale = scale; frontLook = look;
            frontNew = changed = true;
        }
        frontTime = tube.now; frontStill = tube.still;
        if (const bool t = stage->tube3D(); t != frontStageTube) { frontStageTube = t; changed = true; }
        const auto& ask = pages->stageAsk;
        const juce::Rectangle<float> box = ask.on ? juce::Rectangle<float> ((float) ask.x, (float) ask.y, (float) ask.w, (float) ask.h) : juce::Rectangle<float>();
        if (box != frontStageBox) { frontStageBox = box; changed = true; }
        if (newStage && useGl)
        {
            const auto& img = stage->picture();
            frontStageW = img.getWidth(); frontStageH = img.getHeight();
            frontStage.resize ((size_t) (frontStageW * frontStageH));
            juce::Image::BitmapData data (img, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < frontStageH; ++y) std::memcpy (frontStage.data() + (size_t) (y * frontStageW), data.getLinePointer (y), sizeof (Px) * (size_t) frontStageW);
            frontStageNew = true;
        }
    }
    if (! changed && ! animated) return;
    if (context.isAttached()) context.triggerRepaint(); else repaint();
}

juce::Image TubeView::picture() const
{
    if (plainNow)
    {
        juce::Image img (juce::Image::RGB, juce::jmax (1, getWidth() * 2), juce::jmax (1, getHeight() * 2), true);
        juce::Graphics g (img);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        g.fillAll (juce::Colour (shownColours.bg));
        plain::paint (g, shown, shownColours, plain::unit, [this] (juce::Graphics& gg, juce::Rectangle<float> r) { gg.setOpacity (1.0f); gg.drawImage (stage->picture(), r); });
        return img;
    }
    // every tube pixel 2 x 2, the stage in its hole
    juce::Image img (juce::Image::ARGB, juce::jmax (1, tube.s.W * 2), juce::jmax (1, tube.s.H * 2), true);
    if (const auto& ask = pages->stageAsk; ask.on && stage->picture().isValid())
    {
        juce::Graphics g (img);
        g.drawImage (stage->picture(), juce::Rectangle<int> (ask.x, ask.y, ask.w, ask.h).toFloat() * 2.0f);
    }
    juce::Image::BitmapData data (img, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < tube.s.H * 2; ++y)
        for (int x = 0; x < tube.s.W * 2; ++x)
            if (const Px p = tube.s.buf[(size_t) ((y / 2) * tube.s.W + x / 2)]; (p >> 24) != 0) data.setPixelColour (x, y, juce::Colour (p));
    return img;
}

void TubeView::paint (juce::Graphics& g)
{
    if (plainNow)
    {
        g.fillAll (juce::Colour (shownColours.bg));
        plain::paint (g, shown, shownColours, plain::unit, [this] (juce::Graphics& gg, juce::Rectangle<float> r) { gg.setOpacity (1.0f); gg.drawImage (stage->picture(), r); });
        return;
    }
    // without OpenGL: the framebuffer as it is, every pixel scale x scale screen pixels
    g.fillAll (juce::Colours::black);
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.setOpacity (0.3f + 0.7f * look.bright);
    const auto img = picture();
    g.drawImage (img, juce::Rectangle<float> (0.0f, 0.0f, (float) tube.s.W * unit(), (float) tube.s.H * unit()));
}

//==============================================================================
void TubeView::newOpenGLContextCreated()
{
    shader = std::make_unique<juce::OpenGLShaderProgram> (context);
    const bool ok = shader->addVertexShader (juce::OpenGLHelpers::translateVertexShaderToV3 (vertexSource))
                 && shader->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (fragmentSource))
                 && shader->link();
    if (! ok) { DBG ("tube shader: " + shader->getLastError()); shader.reset(); }
    glGenTextures (1, &texture);
    glBindTexture (GL_TEXTURE_2D, texture);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenTextures (1, &stageTexture);
    glBindTexture (GL_TEXTURE_2D, stageTexture);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);   // (a pixel a point: square, as the tube's)
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    stageTexW = stageTexH = 0;
    if (juce::OpenGLShaderProgram::getLanguageVersion() >= 1.4) { glGenVertexArrays (1, &vao); glBindVertexArray (vao); }
    static const float tri[] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
    glGenBuffers (1, &vbo);
    glBindBuffer (GL_ARRAY_BUFFER, vbo);
    glBufferData (GL_ARRAY_BUFFER, sizeof (tri), tri, GL_STATIC_DRAW);
    texW = texH = 0;
}

void TubeView::openGLContextClosing()
{
    shader.reset();
    if (texture != 0) glDeleteTextures (1, &texture);
    if (stageTexture != 0) glDeleteTextures (1, &stageTexture);
    if (vbo != 0) glDeleteBuffers (1, &vbo);
    if (vao != 0) glDeleteVertexArrays (1, &vao);
    texture = stageTexture = vbo = vao = 0;
}

void TubeView::renderOpenGL()
{
    int w, h, sc, stW, stH; Look l; double t; bool still, fresh, freshStage, stTube; juce::Rectangle<float> stBox;
    {
        const juce::ScopedLock sl (frontLock);
        fresh = frontNew || texW == 0; frontNew = false;
        freshStage = frontStageNew || (stageTexW == 0 && ! frontStage.empty()); frontStageNew = false;
        if (fresh) upload = front;
        if (freshStage) uploadStage = frontStage;
        stW = frontStageW; stH = frontStageH; stBox = frontStageBox; stTube = frontStageTube;
        w = frontW; h = frontH; sc = frontScale; l = frontLook; t = frontTime; still = frontStill;
    }
    juce::OpenGLHelpers::clear (juce::Colours::black);
    if (w <= 0 || h <= 0 || (int) upload.size() < w * h) return;
    const float rs = (float) context.getRenderingScale();
    const int fullH = juce::roundToInt (rs * (float) getHeight());
    glViewport (0, fullH - h * sc, w * sc, h * sc);   // the picture is whole tube pixels; what is left over stays black
    glDisable (GL_BLEND); glDisable (GL_DEPTH_TEST);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, texture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, 4);
    if (! fresh) {}
    else if (w != texW || h != texH) { glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, upload.data()); texW = w; texH = h; }
    else glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, upload.data());
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, stageTexture);
    if (freshStage && stW > 0 && (int) uploadStage.size() >= stW * stH)
    {
        if (stW != stageTexW || stH != stageTexH) { glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA, stW, stH, 0, GL_BGRA, GL_UNSIGNED_BYTE, uploadStage.data()); stageTexW = stW; stageTexH = stH; }
        else glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, stW, stH, GL_BGRA, GL_UNSIGNED_BYTE, uploadStage.data());
    }
    glActiveTexture (GL_TEXTURE0);
    if (shader == nullptr) return;
    shader->use();
    shader->setUniform ("stage", 1);
    shader->setUniform ("stageTube", stTube ? 1.0f : 0.0f);
    shader->setUniform ("stageBox", stBox.getX(), stBox.getY(), stageTexW > 0 ? stBox.getWidth() : 0.0f, stBox.getHeight());
    auto dv = [] (float v) { return juce::jlimit (0.0f, 1.0f, v); };
    shader->setUniform ("src", 0);
    shader->setUniform ("res", (float) w, (float) h);
    shader->setUniform ("plain", l.crt ? 0.0f : 1.0f);
    shader->setUniform ("hardScan", -8.0f - juce::jmax (0.0f, dv (l.scan) - 0.5f) * 16.0f);
    shader->setUniform ("hardPix", -6.0f / juce::jmax (0.03f, dv (l.soft)));
    shader->setUniform ("scanMix", juce::jmin (1.0f, dv (l.scan) * 2.0f));
    shader->setUniform ("bloomAmount", dv (l.glow) * 0.4f);
    shader->setUniform ("bloomSize", 0.4f + 2.2f * dv (l.glowSize) * dv (l.glowSize));
    shader->setUniform ("mask", l.colour ? dv (l.grille) * 2.0f : 0.0f);
    shader->setUniform ("phase", sc == 2 ? 0.25f * juce::jmin (1.0f, dv (l.scan) * 2.0f) : 0.0f);   // the shift belongs to the scan lines
    shader->setUniform ("time", still ? 0.0f : (float) std::fmod (t, 3600.0));
    shader->setUniform ("hum", still ? 0.0f : dv (l.flicker) * 2.0f);
    shader->setUniform ("gain", 0.3f + 0.7f * dv (l.bright));
    if (vao != 0) glBindVertexArray (vao);
    glBindBuffer (GL_ARRAY_BUFFER, vbo);
    const auto at = (GLuint) juce::jmax (0, (int) glGetAttribLocation (shader->getProgramID(), "p"));
    glEnableVertexAttribArray (at);
    glVertexAttribPointer (at, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays (GL_TRIANGLES, 0, 3);
    glDisableVertexAttribArray (at);

    if (shotWanted.exchange (false))
    {
        const int pw = w * sc, ph = h * sc;
        std::vector<juce::uint8> pix ((size_t) (pw * ph * 4));
        glPixelStorei (GL_PACK_ALIGNMENT, 1);
        glReadPixels (0, fullH - ph, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, pix.data());
        juce::Image img (juce::Image::RGB, pw, ph, false);
        {
            juce::Image::BitmapData data (img, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < ph; ++y)
                for (int x = 0; x < pw; ++x) { const auto* q = &pix[(size_t) (((ph - 1 - y) * pw + x) * 4)]; data.setPixelColour (x, y, juce::Colour (q[0], q[1], q[2])); }
        }
        if (auto out = shotFile.createOutputStream()) { out->setPosition (0); out->truncate(); juce::PNGImageFormat().writeImageToStream (img, *out); }
        shotDone = true;
    }
}

//==============================================================================
void TubeView::place (const juce::MouseEvent& e)
{
    const float k = 1.0f / unit();
    touchedAt = juce::Time::getMillisecondCounterHiRes() * 0.001;
    tube.mouse.x = (int) std::floor ((float) e.x * k); tube.mouse.y = (int) std::floor ((float) e.y * k); tube.mouse.on = true;
}

void TubeView::mouseDown (const juce::MouseEvent& e)
{
    place (e); grabKeyboardFocus();
    if ((e.mods.isPopupMenu() || e.mods.isMiddleButtonDown()) && tube.otherPressed (e.mods)) return;   // a region that takes every button
    if (e.mods.isPopupMenu()) tube.contextPressed(); else if (e.mods.isLeftButtonDown()) tube.pressed (e.mods);
}
void TubeView::mouseDrag (const juce::MouseEvent& e) { place (e); tube.moved (e.mods); }
void TubeView::mouseMove (const juce::MouseEvent& e) { place (e); }
void TubeView::mouseUp (const juce::MouseEvent& e) { place (e); tube.released(); }
void TubeView::mouseExit (const juce::MouseEvent&) { tube.mouse.on = false; }
void TubeView::mouseDoubleClick (const juce::MouseEvent& e) { place (e); tube.doubleClicked(); }
void TubeView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& d)
{
    place (e);
    // a trackpad swiped sideways: the wheel with Shift, which is sideways everywhere on the tube
    if (std::abs (d.deltaX) > std::abs (d.deltaY)) tube.wheeled (d.deltaX, e.mods.withFlags (juce::ModifierKeys::shiftModifier));
    else if (std::abs (d.deltaY) > 0.0f) tube.wheeled (d.deltaY, e.mods);
}

// a pinch on a trackpad: the wheel with Ctrl (zoom), by as much as gives the pinch's scale on the Timeline
void TubeView::mouseMagnify (const juce::MouseEvent& e, float pinch)
{
    place (e);
    if (pinch > 0.0f) tube.wheeled ((float) (std::log ((double) pinch) / (256.0 * std::log (1.0025))), e.mods.withFlags (juce::ModifierKeys::ctrlModifier));
}

bool TubeView::keyPressed (const juce::KeyPress& k)
{
    touchedAt = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (tube.keyPressed (k)) return true;    // a text field that is typed into, an open menu
    if (pages->keyPressed (k)) return true;  // a sheet, the tabs, the page
    return appKeys ? appKeys (k) : false;
}

bool TubeView::keyStateChanged (bool) { session.keysChanged(); return false; }

bool TubeView::isInterestedInFileDrag (const juce::StringArray& files) { return pages->wantsFiles (files); }

void TubeView::filesDropped (const juce::StringArray& files, int x, int y)
{
    const float k = 1.0f / unit();
    pages->filesDropped (files, (int) std::floor ((float) x * k), (int) std::floor ((float) y * k));
}

//==============================================================================
// the scripts

juce::String TubeView::aim (const juce::String& what, float fx, float fy)
{
    drawFrame();
    int x = 0, y = 0; std::string want;
    if (const auto* r = tube.regionAt (what))
    {
        x = r->x + juce::jlimit (0, juce::jmax (0, r->w - 1), (int) std::floor (fx * (float) r->w));
        y = r->y + juce::jlimit (0, juce::jmax (0, r->h - 1), (int) std::floor (fy * (float) r->h));
        want = r->id;
    }
    else
    {
        // by what is written: the whole text first, then its start, then anywhere
        const Screen::Run* found = nullptr;
        for (int level = 0; level < 3 && found == nullptr; ++level)
            for (const auto& run : tube.s.runs)
                if (level == 0 ? run.t.trim() == what : level == 1 ? run.t.trim().startsWith (what) : run.t.contains (what)) { found = &run; break; }
        if (found == nullptr) return "nothing on the tube is called or says \"" + what + "\"";
        const int at = juce::jmax (0, found->t.indexOf (what));
        x = found->x + textWidth (found->t.substring (0, at)) + juce::jmax (2, textWidth (what) / 2); y = found->y + 6;
    }
    tube.mouse.x = x; tube.mouse.y = y; tube.mouse.on = true;
    const auto* under = tube.under();
    if (under == nullptr) return "nothing there takes the pointer";
    if (! want.empty() && under->id != want) return "\"" + juce::String (under->id) + "\" is in the way";
    return {};
}

juce::String TubeView::scriptClick (const juce::String& what, int kind)
{
    if (const auto problem = aim (what, 0.5f, 0.5f); problem.isNotEmpty()) return problem;
    if (kind == 2) tube.contextPressed();
    else if (kind == 1) { tube.pressed ({}); tube.released(); drawFrame(); tube.doubleClicked(); }
    else { tube.pressed ({}); if (kind == 0) tube.released(); }
    drawFrame();
    return {};
}

void TubeView::scriptRelease() { tube.released(); drawFrame(); }

juce::String TubeView::scriptDrag (const juce::String& what, bool byPixels, float x, float y, bool shift, float fromX)
{
    if (const auto problem = aim (what, fromX >= 0.0f ? fromX : 0.5f, 0.5f); problem.isNotEmpty()) return problem;
    const auto* r = tube.regionAt (what);
    const juce::ModifierKeys mods (shift ? juce::ModifierKeys::shiftModifier | juce::ModifierKeys::leftButtonModifier : juce::ModifierKeys::leftButtonModifier);
    const int x0 = tube.mouse.x, y0 = tube.mouse.y;
    int x1 = x0 + juce::roundToInt (x), y1 = y0 + juce::roundToInt (y);
    if (! byPixels)
    {
        if (r == nullptr) return "a place across a control needs the control's id";
        x1 = r->x + juce::roundToInt (x * (float) (r->w - 1)); y1 = y < 0.0f ? y0 : r->y + juce::roundToInt (y * (float) (r->h - 1));
    }
    tube.pressed (mods);
    for (int i = 1; i <= 4; ++i)
    {
        tube.mouse.x = x0 + (x1 - x0) * i / 4; tube.mouse.y = y0 + (y1 - y0) * i / 4;
        tube.moved (mods); drawFrame();
    }
    tube.released();
    drawFrame();
    return {};
}

juce::String TubeView::scriptWheel (const juce::String& what, int notches, bool shift, int moreMods)
{
    if (const auto problem = aim (what, 0.5f, 0.5f); problem.isNotEmpty()) return problem;
    const juce::ModifierKeys mods ((shift ? juce::ModifierKeys::shiftModifier : 0) | moreMods);
    for (int i = 0; i < std::abs (notches); ++i)
    {
        if (! tube.wheeled (notches > 0 ? 0.1f : -0.1f, mods)) return "nothing there turns with the wheel";
        drawFrame();
    }
    return {};
}

void TubeView::scriptType (const juce::String& text)
{
    for (auto p = text.getCharPointer(); ! p.isEmpty();)
    {
        const auto ch = p.getAndAdvance();
        keyPressed (juce::KeyPress ((int) ch, juce::ModifierKeys(), ch));
    }
    drawFrame();
}

juce::String TubeView::scriptDrop (const juce::StringArray& files, const juce::String& what)
{
    if (const auto problem = aim (what, 0.5f, 0.5f); problem.isNotEmpty()) return problem;
    if (! pages->wantsFiles (files)) return "nothing there takes these files";
    pages->filesDropped (files, tube.mouse.x, tube.mouse.y);
    drawFrame();
    return {};
}

bool TubeView::scriptKey (const juce::KeyPress& k) { const bool used = keyPressed (k); drawFrame(); return used; }

juce::String TubeView::scriptText (const juce::String& in)
{
    drawFrame();
    auto runs = tube.s.runs;
    if (in.isNotEmpty())
    {
        const auto* r = tube.regionAt (in);
        if (r == nullptr) return "(no \"" + in + "\")";
        runs.erase (std::remove_if (runs.begin(), runs.end(), [r] (const Screen::Run& q) { return q.x < r->x || q.x >= r->x + r->w || q.y < r->y - 3 || q.y >= r->y + r->h; }), runs.end());
    }
    std::stable_sort (runs.begin(), runs.end(), [] (const Screen::Run& a, const Screen::Run& b) { return a.y != b.y ? a.y < b.y : a.x < b.x; });
    juce::StringArray all;
    for (const auto& q : runs) if (q.t.trim().isNotEmpty()) all.add (q.t.trim());
    return all.joinIntoString (" | ");
}

}
