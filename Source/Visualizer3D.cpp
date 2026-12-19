// The stage view in 3D: the picture, looking round it, and moving and pointing the lights as in Blender. The geometry is
// Stage3D's.

#include "Visualizer.h"
#include "VisualizerPen.h"
#include "BandFigures.h"
#include "HostText.h"

namespace sl::ui
{

using stage3d::V3;
using stage3d::Lens;

namespace
{
/** Blender's colours for X, Y and Z. */
juce::Colour axisColour (int axis)
{
    return axis == 0 ? juce::Colour (0xffff4a5e) : axis == 1 ? juce::Colour (0xff8fd313) : juce::Colour (0xff3f95ff);
}
const juce::Colour kTip (0xffffe14a);
V3 axisOf (int axis) { return stage3d::axisVector ((stage3d::Axis) juce::jlimit (0, 2, axis)); }
const char* axisName (int axis) { return axis == 0 ? "X" : axis == 1 ? "Y" : "Z"; }

float toLine (juce::Point<float> p, juce::Point<float> a, juce::Point<float> b)
{
    const auto d = b - a;
    const float l2 = d.x * d.x + d.y * d.y;
    const float t = l2 < 0.01f ? 0.0f : juce::jlimit (0.0f, 1.0f, ((p.x - a.x) * d.x + (p.y - a.y) * d.y) / l2);
    return p.getDistanceFrom (a + d * t);
}

/** A ring round an axis, in the picture: its points, and for each whether it's on the near side. */
std::vector<std::pair<juce::Point<float>, bool>> ringPoints (const Lens& eye, V3 at, V3 axis, float radius)
{
    const V3 u = stage3d::norm (std::abs (axis.y) < 0.9f ? stage3d::cross (axis, { 0, 1, 0 }) : stage3d::cross (axis, { 1, 0, 0 })), w = stage3d::cross (axis, u);
    std::vector<std::pair<juce::Point<float>, bool>> pts;
    for (int i = 0; i <= 64; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) i / 64.0f;
        const V3 e = u * std::cos (a) + w * std::sin (a);
        juce::Point<float> p;
        if (eye.project (at + e * radius, p)) pts.push_back ({ p, stage3d::dot (e, eye.forward()) < 0.05f });
    }
    return pts;
}

juce::String metres (float m) { return juce::String (std::abs (m) < 0.005f ? 0.0f : m, 2); }
} // namespace

bool Visualizer::editing() const { return processor.readShow ([] (const Show& s) { return s.visual.editLayout; }); }

void Visualizer::updateButtons()
{
    showing3D = wants3D();
    if (! showing3D && doing.op != Op::None) finishDoing (true);
}

void Visualizer::resized() { updateButtons(); }

void Visualizer::moveBand (double time)
{
    // the band plays while the song's own sound does (in the app: not in its count-in, nor in the pause after it), in
    // its tempo; stands ready while the set plays on without it; and when the set stops it waits, bored
    const bool playing = processor.isHostPlaying();
    if (time - songAskedAt > 0.1 || time < songAskedAt)
    {
        songAskedAt = time;
        songSounds = playing && (processor.appHooks == nullptr || ! processor.appHooks->songSounds || processor.appHooks->songSounds());
    }
    const double dt = bandSeenAt > 0.0 ? juce::jlimit (0.0, 0.25, time - bandSeenAt) : 0.0;
    bandSeenAt = time;
    if (songSounds && playing) bandSeconds += dt * juce::jlimit (0.6, 1.6, processor.getEngine().getBpm() / 120.0);
    const float to = playing ? 0.0f : 1.0f;
    bored = to > bored ? juce::jmin (to, bored + (float) dt / 1.2f) : juce::jmax (to, bored - (float) dt / 0.6f);
    if (bored > 0.0f) boredSeconds += dt; else boredSeconds = 0.0;
}

bool Visualizer::wantsFrames() const
{
    return in3D() && (flying || (stage3d::BandFigures::get().there() && ! scene.band.empty()));
}

void Visualizer::setFlying (bool on)
{
    if (flying == on) return;
    flying = on;
    flownFor = flewAt = 0.0;
    updateButtons();
    repaint();
}

void Visualizer::closeUp (bool on)
{
    if (on == closeUpOn) return;
    closeUpOn = on;
    if (on) { lookBefore = look3D; flyingBefore = flying; flying = false; closeUpDue = true; }
    else { look3D = lookBefore; flying = flyingBefore; closeUpDue = false; }
    updateButtons();
    repaint();
}

void Visualizer::showView (stage3d::View v, float yaw)
{
    flying = false;
    look3D = {};
    look3D.view = v;
    look3D.yaw = yaw;
    updateButtons();
    repaint();
}

void Visualizer::useTool (Tool t)
{
    tool = t;
    updateButtons();
    if (editing()) grabKeyboardFocus();
    repaint();
}

Lens Visualizer::lens() const
{
    return { stage3d::cameraFor (look3D, size3D, (float) getWidth(), (float) getHeight()), (float) getWidth(), (float) getHeight() };
}

V3 Visualizer::pivot() const
{
    V3 sum;
    int n = 0;
    for (int i : state.selection)
        if (juce::isPositiveAndBelow (i, (int) tags.size())) { sum = sum + tags[(size_t) i].place; ++n; }
    return n > 0 ? sum * (1.0f / (float) n) : sum;
}

bool Visualizer::anyFixed() const
{
    return std::any_of (state.selection.begin(), state.selection.end(), [this] (int i) { return juce::isPositiveAndBelow (i, (int) tags.size()) && ! tags[(size_t) i].moves; });
}

juce::Point<float> Visualizer::tipOf (int light, const Lens& eye) const
{
    const auto& t = tags[(size_t) light];
    juce::Point<float> p;
    return eye.project (t.place + t.direction * (kRing * 1.25f * eye.metresPerPixel (t.place)), p) ? p : juce::Point<float> (-1000.0f, -1000.0f);
}

//==============================================================================
// the picture

bool Visualizer::paint3D (juce::Graphics& g)
{
    if (renderer == nullptr)
    {
        std::string error;
        renderer = stage3d::Renderer::create (error);
        if (renderer == nullptr)
        {
            failed3D = true;
            whyNo3D = error;
            juce::Logger::writeToLog ("3D stage view: " + whyNo3D);
            return false;
        }
    }
    const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    ([&] (const Show& show)
    {
        const auto& vs = show.visual;
        size3D = stage3d::stageSize (vs);
        refreshLogo (vs);
        stage3d::buildScene (show, frame, time, scene);
        tags.clear();
        for (size_t i = 0; i < show.fixtures.size(); ++i)
        {
            const auto& f = show.fixtures[i];
            const auto* t = show.typeOf (f);
            Tag tag;
            tag.selected = state.isSelected ((int) i);
            tag.place = scene.places[i];
            if (t != nullptr)
            {
                tag.moves = stage3d::isHead (*t);
                tag.direction = stage3d::directionOf (f, *t, size3D);
                tag.landing = stage3d::landingOf (f, *t, size3D);
            }
            // (from the front the names of the lights behind the kit would lie over it, as in 2D)
            if (! f.behindDrums || tag.selected || vs.editLayout || look3D.view != stage3d::View::Audience)
            {
                if (vs.showLabels) tag.label << f.name;
                if (vs.showAddress) tag.label << (tag.label.isEmpty() ? "" : "  ") << "@" << f.addressText();
            }
            tags.push_back (std::move (tag));
        }
        return 0;
    }) (paintCopy());
    if (closeUpDue && ! state.selection.empty())
    {
        // the picked head close up, seen a little from the side so its yoke and its tilt both show
        closeUpDue = false;
        look3D = {};
        look3D.view = stage3d::View::Audience;
        look3D.yaw = 28.0f;
        look3D.pitch = 8.0f;
        look3D.pan = pivot() - stage3d::cameraFor (look3D, size3D, (float) getWidth(), (float) getHeight()).target;
        look3D.zoom = 0.32f;
    }
    moveBand (time);
    stage3d::finishScene (scene, bandSeconds, boredSeconds, bored);
    if (flying)
    {
        const double dt = flewAt > 0.0 ? juce::jlimit (0.0, 0.25, time - flewAt) : 0.0;
        flewAt = time;
        stage3d::fly (look3D, flownFor += dt, (float) dt);
    }
    scene.picture.camera = stage3d::cameraFor (look3D, size3D, (float) getWidth(), (float) getHeight());
    scene.picture.workLight = editing() ? 0.6f : 0.0f;

    // as sharp as the screen, up to about two million pixels (Lighter drawing: as sharp as the picture it goes into)
    const float into = g.getInternalContext().getPhysicalPixelScaleFactor();
    float k = lighter ? juce::jlimit (0.5f, 2.0f, into) : juce::jlimit (1.0f, 2.0f, into);
    if (const float pixels = (float) getWidth() * (float) getHeight() * k * k; pixels > 2.2e6f) k *= std::sqrt (2.2e6f / pixels);
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * k)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * k));
    if (picture.getWidth() != w || picture.getHeight() != h) picture = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
    bool drawn = false;
    {
        juce::Image::BitmapData d (picture, juce::Image::BitmapData::writeOnly);
        drawn = renderer->render (scene.picture, w, h, d.data, (size_t) d.lineStride);
    }
    if (! drawn)
    {
        // (the graphics chip gave up: the flat view, and a fresh start when 3D is pressed again)
        renderer = nullptr;
        failed3D = true;
        return false;
    }
    g.drawImage (picture, getLocalBounds().toFloat());
    return true;
}

//==============================================================================
// what lies over the picture, drawn by the tube

void Visualizer::drawOver (sl::tube::Ui& u, int x, int y, float k)
{
    tubeK = juce::jmax (0.5f, k);
    Pen pen { u, x, y, (int) std::floor ((float) getWidth() / tubeK), (int) std::floor ((float) getHeight() / tubeK), tubeK };
    if (pen.w < 8 || pen.h < 8) return;
    u.s.clip (x, y, pen.w, pen.h);
    if (in3D())
    {
        const auto eye = lens();
        drawLabels (pen, eye);
        if (editing())
        {
            if (doing.op == Op::None) drawHandles (pen, eye);
            drawDoing (pen, eye);
        }
        if (ballShown()) drawBall (pen, eye);
    }
    else
    {
        drawNames2D (pen);
        if (failed3D && threeD())
        {
            const auto t = "The 3D view doesn't work here" + (whyNo3D.isNotEmpty() ? ": " + whyNo3D : juce::String()) + ". Press 3D to try again.";
            const int hh = pen.words (x + 6, 0, pen.w - 12, t, u.c.hi, false);
            u.s.block (x, y + pen.h - hh - 6, pen.w, hh + 6, u.c.bg);
            pen.words (x + 6, y + pen.h - hh - 3, pen.w - 12, t, u.c.hi);
        }
    }
    if (rubberBanding)
    {
        const auto a = pen.at (rubberBand.getTopLeft()), b = pen.at (rubberBand.getBottomRight());
        u.s.pat ((int) a.x, (int) a.y, (int) (b.x - a.x), (int) (b.y - a.y), u.c.acc, 3);
        u.s.frame ((int) a.x, (int) a.y, juce::jmax (1, (int) (b.x - a.x)), juce::jmax (1, (int) (b.y - a.y)), u.c.acc, 0, true);
    }
    drawButtons (pen);
    u.s.unclip();
}

void Visualizer::drawButtons (Pen& pen)
{
    auto& u = pen.u;
    using sl::tube::Ui;
    const auto& c = u.c;
    // small buttons, a text row high, so they leave the stage to be seen (the view's corner holds a row of them)
    constexpr int rowH = 14, gap = 2;
    auto chipW = [] (const juce::String& label) { return sl::tube::textWidth (label) + 10; };
    auto chip = [&] (const std::string& id, int bx, int by, const juce::String& label, bool on, std::function<void()> act, const juce::String& tip, int w = 0)
    {
        if (w <= 0) w = chipW (label);
        const bool over = u.hot (id), down = u.held (id);
        if (down) u.s.block (bx, by, w, rowH, c.hi, 1);
        else if (on) u.s.block (bx, by, w, rowH, over ? c.selhi : c.sel, 1);
        else { u.s.block (bx, by, w, rowH, over ? c.faint : c.bg, 1); u.s.frame (bx, by, w, rowH, over ? c.ink : c.line, 1); }
        u.tx (bx + (w - sl::tube::textWidth (label)) / 2, by + 1, label, down ? c.black : on ? c.on : over ? c.hi : c.ink);
        auto& r = u.region (id, bx, by, w, rowH);
        r.click = std::move (act); r.tip = tip; r.on = on;
        return w;
    };
    const int top = pen.y + 3, left = pen.x + 3;
    int right = pen.x + pen.w - 3;
    buttonsBottom = 3 + rowH + 3;
    if (stage3d::Renderer::available())
    {
        right -= chipW ("3D");
        chip ("stage3d", right, top, "3D", threeD(), [this] { pick2D3D (true); }, "The visualizer in 3D: drag to look around, scroll to come closer.");
        right -= gap + chipW ("2D");
        chip ("stage2d", right, top, "2D", ! threeD(), [this] { pick2D3D (false); }, "The visualizer flat, from the front.");
        right -= 6;
    }
    if (! in3D())
    {
        // (2D: lights are moved with the Lights tab's Edit layout on; it says so here)
        if (editing()) u.tx (left + 3, top + 1, Ui::fit ("Edit layout: drag lights to move them", juce::jmax (4, (right - left - 6) / 6)), c.acc);
        return;
    }

    // the view: one dropdown (the keys 1, 3, 7 and 9 and the ball's ends pick one straight away)
    static const char* const names[] = { "Audience", "Drummer", "Side", "Top", "Fly" };
    static const char* const tips[] = { "The stage as the audience sees it (1)", "Out over the band, from behind the drummer (9)", "From the side (3)", "From above: easiest for moving lights (7)",
                                        "The camera goes slowly round the stage by itself, until you turn it or pick a view" };
    const int cur = flying ? 4 : juce::jlimit (0, 3, (int) look3D.view);
    int viewW = 0;
    for (auto* n : names) viewW = juce::jmax (viewW, chipW (n) + 12);
    right -= viewW;
    {
        const std::string vid = "stageview";
        const bool over = u.hot (vid), down = u.held (vid);
        if (down) u.s.block (right, top, viewW, rowH, c.hi, 1);
        else { u.s.block (right, top, viewW, rowH, over ? c.faint : c.bg, 1); u.s.frame (right, top, viewW, rowH, over ? c.ink : c.line, 1); }
        const Px col = down ? c.black : over ? c.hi : c.ink;
        u.tx (right + 5, top + 1, names[cur], col);
        u.icon ("chevdown", right + viewW - 12, top + 2, down ? c.black : c.dim);
        auto& r = u.region (vid, right, top, viewW, rowH);
        r.tip = juce::String ("The view: ") + names[cur] + ". Keys 1, 3, 7 and 9, or the ball's ends, pick one straight away";
        r.click = [this, &u, x0 = right, y0 = top + rowH, w0 = viewW, cur]
        {
            std::vector<sl::tube::MenuItem> m;
            for (int i = 0; i < 5; ++i)
            {
                sl::tube::MenuItem it; it.label = names[i]; it.on = i == cur; it.tip = tips[i];
                it.act = [this, i] { if (i == 4) setFlying (! flying); else showView ((stage3d::View) i); };
                m.push_back (std::move (it));
            }
            u.menu (std::move (m), x0, y0, w0, rowH);
        };
    }
    right -= 6;
    const bool edit = editing();
    const int moveW = chipW ("Move lights");
    if (left + moveW <= right)
        chip ("stagemove", left, top, "Move lights", edit, [this] { toggleMove(); },
              "Move and point the lights, as in Blender: G moves, R turns, T points at the mouse. The same switch as Edit layout on the Lights tab.");

    // the tools down the left, while lights are moved
    if (! edit || pen.h < 110) return;
    static const char* const words[] = { "Move", "Rotate", "Point" };
    static const char* const toolIds[] = { "stagetoolmove", "stagetoolrotate", "stagetoolpoint" };
    static const char* const about[] = { "Drag the lights, or an arrow for one direction. Key: G (then X, Y or Z).",
                                         "Drag a ring to turn the beam, or the yellow dot to swing it. Key: R (then X, Y or Z; twice to swing).",
                                         "Press where the light should go: the singer, the drums, the floor, the wall. Key: T." };
    const int colW = chipW ("Rotate");
    int cy = pen.y + buttonsBottom + 3;
    for (int i = 0; i < 3; ++i)
    {
        chip (toolIds[i], left, cy, words[i], (int) tool == i, [this, i] { useTool ((Tool) i); }, about[i], colW);
        cy += rowH + gap;
    }
    cy += 4;
    chip ("stagemirror", left, cy, "Mirror", mirrorOn, [this] { mirrorOn = ! mirrorOn; grabKeyboardFocus(); repaint(); },
          "The light on the other side of the stage (the same kind, in the same place) does the same, mirrored.", colW);
}

void Visualizer::drawLabels (Pen& pen, const Lens& eye)
{
    auto& u = pen.u;
    // the picked lights' names first (always shown), then the others where they don't lie over one
    for (const bool picked : { true, false })
        for (const auto& t : tags)
        {
            juce::Point<float> at;
            if (t.selected != picked || ! eye.project (t.place, at)) continue;
            const float r = juce::jlimit (9.0f, 60.0f, 0.24f / eye.metresPerPixel (t.place));
            if (t.selected) pen.ring (at, r, u.c.acc);
            if (t.label.isNotEmpty())
            {
                const auto q = pen.at (at);
                pen.textAt (q.x, q.y - r / pen.k - 13.0f, t.label, t.selected ? u.c.hi : u.c.dim, 22, t.selected);
            }
        }
    if (tags.empty())
    {
        const auto t = runningAsApp() ? "No fixtures yet. Add your lights on the Lights tab, Patch." : "No fixtures yet. Add your lights on the Patch tab.";
        const int hh = pen.words (0, 0, pen.w - 24, t, u.c.dim, false);
        pen.words (pen.x + 12, pen.y + (pen.h - hh) / 2, pen.w - 24, t, u.c.dim);
    }
}

void Visualizer::drawHandles (Pen& pen, const Lens& eye)
{
    auto& u = pen.u;
    if (state.selection.empty()) return;
    const V3 mid = pivot();
    juce::Point<float> c;
    if (! eye.project (mid, c)) return;
    const float px = eye.metresPerPixel (mid);
    const auto hot = gripAt (lastMouse);

    // where the beams land, and a ring to drag them by
    for (int i : state.selection)
    {
        if (! juce::isPositiveAndBelow (i, (int) tags.size()) || tags[(size_t) i].moves) continue;
        const auto& t = tags[(size_t) i];
        juce::Point<float> at, spot;
        if (! eye.project (t.place, at) || ! eye.project (t.landing, spot)) continue;
        pen.dashed (at, spot, mixPx (u.c.bg, u.c.acc, 0.6f));
        const bool lit = hot.what == Handle::Spot && hot.light == i;
        pen.disc (spot, 8.0f, u.c.bg);
        pen.ring (spot, 8.0f, lit ? u.c.hi : u.c.acc);
        if (lit) pen.ring (spot, 7.0f, u.c.hi);
        pen.disc (spot, 2.5f, lit ? u.c.hi : u.c.acc);
    }

    if (tool == Tool::Move)
        for (int a = 0; a < 3; ++a)
        {
            juce::Point<float> end;
            if (! eye.project (mid + axisOf (a) * (kArrow * px), end) || end.getDistanceFrom (c) < kArrow * 0.4f) continue;   // (it points at you)
            const bool lit = hot.what == Handle::Arrow && hot.axis == a;
            pen.arrow (c + (end - c) * 0.16f, end, lit ? u.c.white : pen.real (axisColour (a)), true);
        }
    else if (tool == Tool::Turn)
    {
        for (int a = 0; a < 3; ++a)
        {
            const auto pts = ringPoints (eye, mid, axisOf (a), kRing * px);
            const bool lit = hot.what == Handle::Ring && hot.axis == a;
            const Px near = lit ? u.c.white : pen.real (axisColour (a)), far = mixPx (u.c.bg, near, 0.3f);
            for (size_t i = 1; i < pts.size(); ++i)
                pen.line (pts[i - 1].first, pts[i].first, pts[i].second ? near : far, pts[i].second);
        }
        for (int i : state.selection)
        {
            if (! juce::isPositiveAndBelow (i, (int) tags.size()) || tags[(size_t) i].moves) continue;
            juce::Point<float> at;
            if (! eye.project (tags[(size_t) i].place, at)) continue;
            const auto tip = tipOf (i, eye);
            const bool lit = hot.what == Handle::Tip && hot.light == i;
            pen.line (at, tip, pen.real (kTip), true);
            pen.disc (tip, lit ? 8.5f : 6.5f, pen.real (kTip));
        }
    }
}

void Visualizer::drawDoing (Pen& pen, const Lens& eye)
{
    auto& u = pen.u;
    juce::String line;
    if (doing.op == Op::None)
    {
        line = state.selection.empty() ? "Click a light to pick it (Shift for more, A for all)." : tool == Tool::Point ? "Press where the light should point: the singer, the drums, the floor..."
                                                                                                 : "G move, R rotate, T point at the mouse, S beam width; then X, Y or Z for one direction. Right-click for more.";
        line << "\nLook round: middle button or two fingers (Shift: sideways), or drag the ball. 1 front, 3 side, 7 top.";
    }
    else
    {
        // the direction it's held to: a line through the whole picture
        if (doing.op != Op::Point && doing.op != Op::Wide && doing.axis >= 0)
            for (int a = 0; a < 3; ++a)
            {
                if (doing.plane == (a == doing.axis)) continue;
                juce::Point<float> p, q;
                if (eye.project (doing.pivot - axisOf (a) * 4.0f, p) && eye.project (doing.pivot + axisOf (a) * 4.0f, q) && p.getDistanceFrom (q) > 4.0f)
                {
                    const auto d = (q - p) / p.getDistanceFrom (q);
                    const float far = (float) (getWidth() + getHeight());
                    pen.line (p - d * far, q + d * far, pen.real (axisColour (a)));
                }
            }
        for (int i : doing.lights)
        {
            juce::Point<float> at, spot;
            if (! juce::isPositiveAndBelow (i, (int) tags.size()) || tags[(size_t) i].moves) continue;
            if (doing.op == Op::Move || doing.op == Op::Wide || ! eye.project (tags[(size_t) i].place, at) || ! eye.project (tags[(size_t) i].landing, spot)) continue;
            if (doing.op == Op::Point && ! eye.project (doing.spot, spot)) continue;
            pen.line (at, spot, pen.real (kTip));
            pen.ring (spot, 7.0f, pen.real (kTip));
        }
        line = doing.says + "\n" + (doing.held ? "Let go to keep it, Esc to undo it. Ctrl: without clicking into place." : doing.op == Op::Point ? "Click or Return to keep it, Esc or right-click to undo it."
                                                      : "Click or Return to keep it, Esc or right-click to undo it. X, Y, Z: one direction; or type a number.");
    }
    // along the bottom, on its own ground: three lines at most (a small view: only what to press now)
    const Px col = doing.op == Op::None ? u.c.dim : u.c.hi;
    if (pen.words (0, 0, pen.w - 12, line, col, false) > 36) line = line.upToFirstOccurrenceOf ("\n", false, false);
    const int hh = juce::jmin (36, pen.words (0, 0, pen.w - 12, line, col, false));
    u.s.clip (pen.x, pen.y + pen.h - hh - 6, pen.w, hh + 6);
    u.s.block (pen.x, pen.y + pen.h - hh - 6, pen.w, hh + 6, u.c.bg);
    u.s.hline (pen.x, pen.y + pen.h - hh - 6, pen.w, u.c.line);
    pen.words (pen.x + 6, pen.y + pen.h - hh - 3, pen.w - 12, line, col);
    u.s.unclip();
}

void Visualizer::drawBall (Pen& pen, const Lens& eye)
{
    auto& u = pen.u;
    const auto c = ballCentre();
    const float R = ballRadius();
    const bool over = lastMouse.getDistanceFrom (c) < R + 5.0f * tubeK;
    if (over) pen.disc (c, R + 9.0f * tubeK, u.c.faint);
    else pen.ring (c, R + 9.0f * tubeK, u.c.line);
    struct End { int axis; bool plus; juce::Point<float> at; float nearness; };
    std::vector<End> ends;
    for (int a = 0; a < 3; ++a)
        for (const bool plus : { true, false })
        {
            const V3 d = axisOf (a) * (plus ? 1.0f : -1.0f);
            ends.push_back ({ a, plus, c + juce::Point<float> (stage3d::dot (d, eye.right()), -stage3d::dot (d, eye.up())) * R, -stage3d::dot (d, eye.forward()) });
        }
    std::sort (ends.begin(), ends.end(), [] (const End& a, const End& b) { return a.nearness < b.nearness; });
    const float dot = 7.0f * tubeK;   // (a letter's height across: X, Y, Z fit in it)
    for (const auto& e : ends)
    {
        const Px colour = pen.real (axisColour (e.axis).withMultipliedBrightness (0.6f + 0.4f * juce::jlimit (0.0f, 1.0f, e.nearness + 0.6f)));
        if (e.plus)
        {
            pen.line (c, e.at, colour, true);
            pen.disc (e.at, dot, colour);
            const auto q = pen.at (e.at);
            u.tx (juce::roundToInt (q.x) - 3, juce::roundToInt (q.y) - 6, axisName (e.axis), u.c.black);
        }
        else
        {
            pen.disc (e.at, dot, mixPx (u.c.bg, colour, 0.3f));
            pen.ring (e.at, dot, colour);
        }
    }
}

//==============================================================================
// what's under the mouse

int Visualizer::lightAt3D (juce::Point<float> p) const
{
    const auto eye = lens();
    int best = -1;
    float bestOff = 1.0e9f;
    for (int i = 0; i < (int) tags.size(); ++i)
    {
        juce::Point<float> at;
        if (! eye.project (tags[(size_t) i].place, at)) continue;
        const float off = at.getDistanceFrom (p);
        if (off < juce::jlimit (14.0f, 60.0f, 0.28f / eye.metresPerPixel (tags[(size_t) i].place)) && off < bestOff) { best = i; bestOff = off; }
    }
    return best;
}

Visualizer::Grip Visualizer::gripAt (juce::Point<float> p) const
{
    if (ballShown() && p.getDistanceFrom (ballCentre()) < ballRadius() + 5.0f * tubeK) return { Handle::Ball, -1, -1 };
    if (! editing() || state.selection.empty()) return {};
    const auto eye = lens();
    const V3 mid = pivot();
    juce::Point<float> c, q;
    if (! eye.project (mid, c)) return {};
    const float px = eye.metresPerPixel (mid);
    if (tool == Tool::Turn)
        for (int i : state.selection)
            if (juce::isPositiveAndBelow (i, (int) tags.size()) && ! tags[(size_t) i].moves && tipOf (i, eye).getDistanceFrom (p) < 11.0f) return { Handle::Tip, -1, i };
    for (int i : state.selection)
        if (juce::isPositiveAndBelow (i, (int) tags.size()) && ! tags[(size_t) i].moves && eye.project (tags[(size_t) i].landing, q) && q.getDistanceFrom (p) < 12.0f)
            return { Handle::Spot, -1, i };
    Grip best;
    float off = 8.0f;
    if (tool == Tool::Move)
        for (int a = 0; a < 3; ++a)
        {
            if (! eye.project (mid + axisOf (a) * (kArrow * px), q) || q.getDistanceFrom (c) < kArrow * 0.4f || p.getDistanceFrom (c) < 13.0f) continue;
            if (const float d = toLine (p, c + (q - c) * 0.2f, q); d < off) { off = d; best = { Handle::Arrow, a, -1 }; }
        }
    else if (tool == Tool::Turn)
        for (int a = 0; a < 3; ++a)
        {
            const auto pts = ringPoints (eye, mid, axisOf (a), kRing * px);
            for (size_t i = 1; i < pts.size(); ++i)
                if (pts[i].second)
                    if (const float d = toLine (p, pts[i - 1].first, pts[i].first); d < off) { off = d; best = { Handle::Ring, a, -1 }; }
        }
    return best;
}

//==============================================================================
// doing something to the selected lights

void Visualizer::startDoing (Op op, juce::Point<float> at, bool held, int axis, std::vector<int> only)
{
    if (doing.op != Op::None) finishDoing (true);
    setFlying (false);                           // (nobody can hit a moving light)
    auto lights = only.empty() ? state.selection : only;
    doing = {};
    const bool tooFew = processor.readShow ([&] (const Show& s)
    {
        doing.before = s.fixtures;
        for (int i : lights)
            if (juce::isPositiveAndBelow (i, (int) s.fixtures.size()) && s.typeOf (s.fixtures[(size_t) i]) != nullptr) doing.lights.push_back (i);
        if (mirrorOn)
            for (int i : doing.lights)
                if (const int m = stage3d::partnerOf (s, i); m >= 0 && std::find (doing.lights.begin(), doing.lights.end(), m) == doing.lights.end()) doing.mirrors.push_back ({ i, m });
        return doing.lights.empty();
    });
    if (tooFew) { doing = {}; return; }
    doing.op = op;
    doing.held = held;
    doing.axis = axis;
    doing.from = doing.now = at;
    doing.pivot = pivot();
    if (! only.empty() && juce::isPositiveAndBelow (only.front(), (int) tags.size())) doing.pivot = tags[(size_t) only.front()].place;
    updateDoing();
}

void Visualizer::updateDoing()
{
    if (doing.op == Op::None) return;
    const auto eye = lens();
    const auto size = size3D;
    const auto moved = doing.now - doing.from;
    const bool hasNumber = doing.typed.isNotEmpty() && doing.typed != "-" && doing.typed != ".";
    const float number = doing.typed.getFloatValue();
    bool gone = false, headsDontTurn = false;
    juce::String snapped;

    processor.editShow ([&] (Show& s)
    {
        if (s.fixtures.size() != doing.before.size()) { gone = true; return; }        // (another rig by now)
        auto start = [&] (int i) { return doing.before[(size_t) i]; };
        auto type = [&] (int i) -> const FixtureType& { return *s.typeOf (doing.before[(size_t) i]); };
        auto put = [&] (int i, const Fixture& f)
        {
            stage3d::copyPlace (s.fixtures[(size_t) i], f);
            for (const auto& [light, partner] : doing.mirrors) if (light == i) stage3d::mirrorPlace (s.fixtures[(size_t) partner], f);
        };

        if (doing.op == Op::Move)
        {
            V3 by;
            const V3 f = eye.forward();
            // free: in the plane that faces you most (from the front across and up, from above over the floor)
            int facing = std::abs (f.y) > std::abs (f.x) && std::abs (f.y) > std::abs (f.z) ? 2 : std::abs (f.x) > std::abs (f.z) ? 0 : 1;
            if (doing.axis >= 0 && ! doing.plane)
            {
                const V3 a = axisOf (doing.axis);
                float m0 = 0.0f, m1 = 0.0f;
                float along = eye.alongLine (doing.from, doing.pivot, a, m0) && eye.alongLine (doing.now, doing.pivot, a, m1)
                                  ? m1 - m0 : (moved.x - moved.y) * eye.metresPerPixel (doing.pivot);
                if (hasNumber) along = number;
                by = a * along;
            }
            else
            {
                if (doing.plane) facing = doing.axis;
                V3 p0, p1;
                if (eye.onPlane (doing.from, doing.pivot, axisOf (facing), p0) && eye.onPlane (doing.now, doing.pivot, axisOf (facing), p1)) by = p1 - p0;
                if (hasNumber) by = axisOf (0) * number;
            }
            // the first light clicks into place, the others go along
            if (! doing.free && ! hasNumber)
            {
                const int lead = doing.lights.front();
                const auto was = start (lead);
                auto f1 = was;
                stage3d::moveBy (f1, type (lead), by, size);
                auto ignore = doing.lights;
                for (const auto& m : doing.mirrors) ignore.push_back (m.second);
                const bool across = std::abs (by.x) > 1.0e-4f, deep = std::abs (by.z) > 1.0e-4f, high = std::abs (by.y) > 1.0e-4f;
                float x = f1.x, depth = stage3d::depthOf (f1, type (lead)), height = stage3d::heightOf (f1.y);
                snapped = stage3d::snapPlace (s, ignore, x, depth, size, across, deep);
                if (across) by.x = (x - was.x) * size.width;
                if (deep) by.z = (depth - stage3d::depthOf (was, type (lead))) * size.depth;
                if (high)
                {
                    const auto words = stage3d::snapHeight (height);
                    if (words.isNotEmpty()) snapped << (snapped.isEmpty() ? "" : ", ") << words;
                    by.y = height - stage3d::heightOf (was.y);
                }
            }
            for (int i : doing.lights)
            {
                auto f2 = start (i);
                stage3d::moveBy (f2, type (i), by, size);
                put (i, f2);
            }
            doing.says = "Move";
            if (doing.axis >= 0) doing.says << (doing.plane ? " without " : " along ") << axisName (doing.axis);
            doing.says << ":  X " << metres (by.x) << "   Y " << metres (-by.z) << "   Z " << metres (by.y) << " m";
        }
        else if (doing.op == Op::Turn)
        {
            const V3 toYou = eye.forward() * -1.0f;
            if (doing.swing && ! hasNumber)
            {
                // the stick's end goes where the mouse goes
                const float unit = 1.0f / (kRing * 1.25f);
                for (int i : doing.lights)
                {
                    auto f = start (i);
                    if (stage3d::isHead (type (i))) { headsDontTurn = true; continue; }
                    const V3 d = stage3d::directionOf (f, type (i), size);
                    float x = stage3d::dot (d, eye.right()) + moved.x * unit, y = stage3d::dot (d, eye.up()) - moved.y * unit;
                    const float l = std::sqrt (x * x + y * y);
                    if (l > 1.0f) { x /= l; y /= l; }
                    const float z = std::sqrt (juce::jmax (0.0f, 1.0f - x * x - y * y)) * (stage3d::dot (d, toYou) < 0.0f ? -1.0f : 1.0f);
                    stage3d::setDirection (f, type (i), eye.right() * x + eye.up() * y + toYou * z, size);
                    put (i, f);
                }
                doing.says = "Swing";
            }
            else
            {
                juce::Point<float> c;
                float degrees = 0.0f;
                const V3 axis = doing.axis >= 0 ? axisOf (doing.axis) : toYou;
                const float towards = stage3d::dot (axis, toYou);
                if (hasNumber) degrees = number;
                else if (std::abs (towards) > 0.12f && eye.project (doing.pivot, c))
                {
                    const auto a = doing.from - c, b = doing.now - c;
                    degrees = juce::radiansToDegrees (std::atan2 (-b.y, b.x) - std::atan2 (-a.y, a.x));
                    degrees = std::remainder (degrees, 360.0f) * (towards < 0.0f ? -1.0f : 1.0f);
                }
                else degrees = (moved.x - moved.y) * 0.6f;                                    // (seen from the side, a ring is a line)
                if (! doing.free && ! hasNumber) degrees = (float) juce::roundToInt (degrees);
                for (int i : doing.lights)
                {
                    auto f = start (i);
                    if (! stage3d::turnBy (f, type (i), axis, degrees, size)) headsDontTurn = true;
                    put (i, f);
                }
                doing.says = "Rotate" + (doing.axis >= 0 ? juce::String (" round ") + axisName (doing.axis) : juce::String()) + ":  " + juce::String (degrees, hasNumber ? 1 : 0)
                             + juce::String::fromUTF8 ("\xc2\xb0");
            }
        }
        else if (doing.op == Op::Point)
        {
            V3 at;
            doing.target = stage3d::whatIsAt (s, eye.through (doing.now), at);
            for (int i : doing.lights)
            {
                auto f = start (i);
                if (stage3d::isHead (type (i))) { headsDontTurn = true; continue; }
                stage3d::aimAt (f, type (i), at, size);
                put (i, f);
                doing.spot = at;
            }
            doing.says = "Point at " + doing.target;
        }
        else if (doing.op == Op::Wide)
        {
            juce::Point<float> c;
            float by = 1.0f;
            if (hasNumber) by = number;
            else if (eye.project (doing.pivot, c)) by = juce::jmax (8.0f, doing.now.getDistanceFrom (c)) / juce::jmax (8.0f, doing.from.getDistanceFrom (c));
            for (int i : doing.lights)
            {
                auto f = start (i);
                f.beamWidth = juce::jlimit (0.2f, 3.0f, f.beamWidth * juce::jlimit (0.05f, 20.0f, by));
                put (i, f);
            }
            doing.says = "Beam width:  " + juce::String (by, 2) + juce::String::fromUTF8 (" \xc3\x97");
        }
    });

    if (gone) { doing = {}; repaint(); return; }
    if (doing.typed.isNotEmpty()) doing.says << "   [" << doing.typed << "]";
    if (snapped.isNotEmpty()) doing.says << "   " << snapped;
    if (headsDontTurn) doing.says << "   (the show points moving heads; here they only turn round Y, as they're mounted)";
    repaint();
}

void Visualizer::finishDoing (bool keep)
{
    if (doing.op == Op::None) return;
    const auto was = std::move (doing);
    doing = {};
    processor.editShow ([&] (Show& s)
    {
        if (s.fixtures.size() != was.before.size()) return;
        if (! keep)
        {
            for (size_t i = 0; i < was.before.size(); ++i) stage3d::copyPlace (s.fixtures[i], was.before[i]);
            return;
        }
        if (was.op != Op::Move) return;
        auto settle = [&] (int i)
        {
            auto& f = s.fixtures[(size_t) i];
            if (const auto* t = s.typeOf (f); t != nullptr && f.depth >= 0.0f) stage3d::settlePlace (f, *t, s.visual);
        };
        for (int i : was.lights) settle (i);
        for (const auto& m : was.mirrors) settle (m.second);
    }, true);   // (a light that changed place can change side and role: the factory looks follow)
    if (keep) noteMove (was.before, was.op == Op::Move ? "move lights" : was.op == Op::Wide ? "beam width" : "point lights");
    repaint();
}

//==============================================================================
// keys

bool Visualizer::keyPressed (const juce::KeyPress& k)
{
    if (! wants3D() || ! editing()) return false;
    const auto mods = k.getModifiers();
    const int code = k.getKeyCode();
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code);
    // what it types (a key without its character, as from a script: the key itself)
    const auto types = k.getTextCharacter() != 0 ? k.getTextCharacter()
                       : code >= juce::KeyPress::numberPad0 && code <= juce::KeyPress::numberPad9 ? (juce::juce_wchar) ('0' + code - juce::KeyPress::numberPad0) : (juce::juce_wchar) code;

    if (doing.op != Op::None)
    {
        if (code == juce::KeyPress::escapeKey) { finishDoing (false); return true; }
        if (code == juce::KeyPress::returnKey) { finishDoing (true); return true; }
        if (mods.isCommandDown()) return false;
        if (c == 'x' || c == 'y' || c == 'z')
        {
            const int a = c - 'x';
            const bool plane = mods.isShiftDown();
            if (doing.axis == a && doing.plane == plane) doing.axis = -1;
            else { doing.axis = a; doing.plane = plane; }
            doing.swing = false;
        }
        else if (c == 'r' && doing.op == Op::Turn) { doing.swing = ! doing.swing; doing.axis = -1; }
        else if (code == juce::KeyPress::backspaceKey) doing.typed = doing.typed.dropLastCharacters (1);
        else if (const auto t = types; (t >= '0' && t <= '9') || ((t == '.' || t == ',') && ! doing.typed.containsChar ('.'))) doing.typed << (t == ',' ? juce::String (".") : juce::String::charToString (t));
        else if (types == '-') doing.typed = doing.typed.startsWithChar ('-') ? doing.typed.substring (1) : "-" + doing.typed;
        else return true;                        // (nothing else happens meanwhile)
        updateDoing();
        return true;
    }

    if (mods.isCommandDown() || mods.isCtrlDown()) return false;
    const bool any = ! state.selection.empty();
    if (mods.isAltDown())
    {
        if (c == 'a') { state.setSelection ({}); return true; }
        if ((c == 'g' || c == 'r') && any)
        {
            const auto before = placesNow();
            processor.editShow ([&] (Show& s)
            {
                for (int i : state.selection)
                    if (juce::isPositiveAndBelow (i, (int) s.fixtures.size()))
                    {
                        auto& f = s.fixtures[(size_t) i];
                        if (c == 'g') f.depth = -1.0f;
                        else f.aimedAt = false;
                    }
            }, true);
            noteMove (before, "place a light");
            repaint();
            return true;
        }
        return false;
    }
    if (any && (c == 'g' || c == 'r' || c == 's' || c == 't'))
    {
        startDoing (c == 'g' ? Op::Move : c == 'r' ? Op::Turn : c == 's' ? Op::Wide : Op::Point, lastMouse, false);
        return true;
    }
    if (c == 'a')
    {
        std::vector<int> all;
        for (int i = 0; i < (int) tags.size(); ++i) all.push_back (i);
        state.setSelection (all);
        return true;
    }
    auto is = [code] (int digit) { return code == '0' + digit || code == juce::KeyPress::numberPad0 + digit; };
    if (is (1)) { showView (stage3d::View::Audience); return true; }
    if (is (3)) { showView (stage3d::View::Side); return true; }
    if (is (7)) { showView (stage3d::View::Top); return true; }
    if (is (9) || is (0)) { showView (stage3d::View::Drummer); return true; }
    if ((types == '.' || code == juce::KeyPress::numberPadDecimalPoint) && any)
    {
        setFlying (false);
        look3D.pan = {};
        look3D.pan = pivot() - stage3d::cameraFor (look3D, size3D, (float) getWidth(), (float) getHeight()).target;
        look3D.zoom = 0.45f;
        repaint();
        return true;
    }
    return false;
}

void Visualizer::mouseEnter (const juce::MouseEvent& e)
{
    lastMouse = e.position;
    // as in Blender the keys go to what the mouse is over, but never away from something being typed
    if (wants3D() && editing() && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr) grabKeyboardFocus();
}

//==============================================================================
// the mouse

void Visualizer::navigate (Nav how, juce::Point<float> by)
{
    setFlying (false);                           // (it stays where it got to, and goes on from there by hand)
    if (how == Nav::Around)
    {
        look3D.yaw -= by.x * 0.35f;
        look3D.pitch = juce::jlimit (-90.0f, 90.0f, look3D.pitch + by.y * 0.3f);
    }
    else if (how == Nav::Sideways)
    {
        const auto eye = lens();
        const float px = eye.metresPerPixel (stage3d::cameraFor (look3D, size3D, (float) getWidth(), (float) getHeight()).target);
        look3D.pan = look3D.pan - eye.right() * (by.x * px) + eye.up() * (by.y * px);
        const float far3 = 15.0f;
        look3D.pan = { juce::jlimit (-far3, far3, look3D.pan.x), juce::jlimit (-2.0f, far3, look3D.pan.y), juce::jlimit (-far3, far3, look3D.pan.z) };
    }
    else if (how == Nav::Closer) look3D.zoom = juce::jlimit (0.15f, 2.5f, look3D.zoom * std::exp (by.y * 0.008f));
    repaint();
}

void Visualizer::mouseMove (const juce::MouseEvent& e)
{
    lastMouse = e.position;
    if (! wants3D()) { setMouseCursor (juce::MouseCursor::NormalCursor); return; }
    if (doing.op != Op::None && ! doing.held)
    {
        doing.now = e.position;
        doing.free = e.mods.isCtrlDown();
        updateDoing();
        return;
    }
    const auto grip = gripAt (e.position);
    setMouseCursor (grip.what != Handle::None ? juce::MouseCursor::PointingHandCursor
                    : editing() && tool == Tool::Point && anyFixed() ? juce::MouseCursor::CrosshairCursor
                    : editing() && lightAt3D (e.position) >= 0 ? juce::MouseCursor::DraggingHandCursor
                                                               : juce::MouseCursor::NormalCursor);
}

void Visualizer::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! wants3D()) { Component::mouseWheelMove (e, wheel); return; }
    const float way = wheel.isReversed ? -1.0f : 1.0f;
    // two fingers on a trackpad look round (Shift: sideways, Cmd or Ctrl: closer), as in Blender; a wheel comes closer
    if (wheel.isSmooth && ! e.mods.isCommandDown() && ! e.mods.isCtrlDown())
        navigate (e.mods.isShiftDown() ? Nav::Sideways : Nav::Around, { wheel.deltaX * way * 420.0f, wheel.deltaY * way * 420.0f });
    else
        navigate (Nav::Closer, { 0.0f, -wheel.deltaY * way * 100.0f });
}

void Visualizer::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    if (! wants3D()) { Component::mouseMagnify (e, scale); return; }
    setFlying (false);
    look3D.zoom = juce::jlimit (0.15f, 2.5f, look3D.zoom / juce::jlimit (0.2f, 5.0f, scale));
    repaint();
}

void Visualizer::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (wants3D() && ! editing() && lightAt3D (e.position) < 0 && gripAt (e.position).what == Handle::None) showView (look3D.view);
}

void Visualizer::mouseDown3D (const juce::MouseEvent& e)
{
    lastMouse = e.position;
    nav = Nav::None;
    swallow = pendingDrag = ballPressed = false;
    dragFixture = -1;
    narrowOnMouseUp = false;

    // something going on with the mouse loose: a click keeps it, a right click doesn't
    if (doing.op != Op::None && ! doing.held)
    {
        finishDoing (! e.mods.isPopupMenu());
        swallow = true;
        return;
    }
    const bool edit = editing();
    if (edit) grabKeyboardFocus();

    if (e.mods.isMiddleButtonDown() || (e.mods.isAltDown() && ! e.mods.isPopupMenu()))
    {
        nav = e.mods.isShiftDown() ? Nav::Sideways : e.mods.isCtrlDown() || e.mods.isCommandDown() ? Nav::Closer : Nav::Around;
        navLast = e.position;
        return;
    }
    const int hit = lightAt3D (e.position);
    if (e.mods.isPopupMenu())
    {
        if (hit < 0) return;
        if (! state.isSelected (hit)) state.setSelection ({ hit });
        lightMenu (hit);
        return;
    }

    const auto grip = gripAt (e.position);
    if (grip.what == Handle::Ball)
    {
        nav = Nav::Around;
        navLast = e.position;
        ballPressed = true;
        return;
    }
    const bool more = e.mods.isShiftDown() || e.mods.isCommandDown();
    if (edit && ! more)
    {
        if (grip.what == Handle::Arrow) { startDoing (Op::Move, e.position, true, grip.axis); return; }
        if (grip.what == Handle::Ring)  { startDoing (Op::Turn, e.position, true, grip.axis); return; }
        if (grip.what == Handle::Tip)   { startDoing (Op::Turn, e.position, true, -1, { grip.light }); doing.swing = true; return; }
        if (grip.what == Handle::Spot)  { startDoing (Op::Point, e.position, true, -1, { grip.light }); return; }
        if (tool == Tool::Point && anyFixed() && (hit < 0 || state.isSelected (hit))) { startDoing (Op::Point, e.position, true); return; }
    }
    if (hit >= 0)
    {
        if (more) state.toggle (hit);
        else if (! state.isSelected (hit)) state.setSelection ({ hit });
        else narrowOnMouseUp = state.selection.size() > 1;
        dragFixture = hit;
        pendingDrag = edit && ! more && tool != Tool::Point;
        if (! edit) { nav = Nav::Around; navLast = e.position; }
    }
    else if (edit)
    {
        rubberBanding = true;
        rubberBand = { e.position, e.position };
        selectionAtDragStart = more ? state.selection : std::vector<int> {};
        if (! more) state.setSelection ({});
    }
    else
    {
        nav = Nav::Around;
        navLast = e.position;
    }
    repaint();
}

void Visualizer::mouseDrag3D (const juce::MouseEvent& e)
{
    lastMouse = e.position;
    if (swallow) return;
    if (nav != Nav::None)
    {
        if (! e.mouseWasDraggedSinceMouseDown()) return;
        navigate (nav, e.position - navLast);
        navLast = e.position;
        return;
    }
    if (doing.held)
    {
        doing.now = e.position;
        doing.free = e.mods.isCtrlDown();
        updateDoing();
        return;
    }
    if (pendingDrag && e.mouseWasDraggedSinceMouseDown())
    {
        pendingDrag = narrowOnMouseUp = false;
        startDoing (tool == Tool::Turn ? Op::Turn : Op::Move, e.mouseDownPosition, true);
        doing.swing = tool == Tool::Turn;
        doing.now = e.position;
        updateDoing();
        return;
    }
    if (rubberBanding)
    {
        rubberBand = juce::Rectangle<float> (e.mouseDownPosition, e.position);
        const auto eye = lens();
        auto sel = selectionAtDragStart;
        for (int i = 0; i < (int) tags.size(); ++i)
            if (juce::Point<float> at; eye.project (tags[(size_t) i].place, at) && rubberBand.contains (at)) sel.push_back (i);
        state.setSelection (sel);
        repaint();
    }
}

void Visualizer::mouseUp3D (const juce::MouseEvent& e)
{
    lastMouse = e.position;
    const bool dragged = e.mouseWasDraggedSinceMouseDown();
    if (swallow) { swallow = false; return; }
    if (doing.held) finishDoing (dragged || doing.op == Op::Point);
    else if (ballPressed && ! dragged)
    {
        // one of the ball's ends: the view from there
        const auto eye = lens();
        int best = -1;
        float off = 8.0f * tubeK, nearest = -2.0f;
        for (int n = 0; n < 6; ++n)
        {
            const V3 d = axisOf (n / 2) * (n % 2 == 0 ? 1.0f : -1.0f);
            const auto at = ballCentre() + juce::Point<float> (stage3d::dot (d, eye.right()), -stage3d::dot (d, eye.up())) * ballRadius();
            const float towards = -stage3d::dot (d, eye.forward());
            if (at.getDistanceFrom (e.position) < off && towards > nearest) { nearest = towards; best = n; }
        }
        if (best == 0) showView (stage3d::View::Side);
        else if (best == 1) showView (stage3d::View::Side, -120.0f);
        else if (best == 2) showView (stage3d::View::Drummer);
        else if (best == 3) showView (stage3d::View::Audience);
        else if (best == 4) showView (stage3d::View::Top);
    }
    else if (! dragged && narrowOnMouseUp && dragFixture >= 0) state.setSelection ({ dragFixture });
    else if (! dragged && nav == Nav::Around && ! ballPressed && dragFixture < 0 && ! e.mods.isMiddleButtonDown() && ! e.mods.isAnyModifierKeyDown()) state.setSelection ({});
    nav = Nav::None;
    pendingDrag = ballPressed = rubberBanding = narrowOnMouseUp = false;
    dragFixture = -1;
    repaint();
}

void Visualizer::lightMenu (int light)
{
    Fixture f;
    bool moves = false;
    float depth = 0.5f;
    const bool there = processor.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (light, (int) s.fixtures.size())) return false;
        f = s.fixtures[(size_t) light];
        if (const auto* t = s.typeOf (f))
        {
            moves = stage3d::isHead (*t);
            depth = stage3d::depthOf (f, *t);
        }
        return true;
    });
    if (! there) return;

    const int way = std::abs (f.aim) > 135.0f ? 180 : f.aim > 45.0f ? 90 : f.aim < -45.0f ? -90 : 0;
    // what a choice does to every picked light (r: as the choices are numbered below)
    auto apply = [safe = juce::Component::SafePointer<Visualizer> (this)] (int r)
    {
        if (safe == nullptr) return;
        const auto sel = safe->state.selection;
        const auto before = safe->placesNow();
        safe->processor.editShow ([&] (Show& s)
        {
            for (int i : sel)
            {
                if (! juce::isPositiveAndBelow (i, (int) s.fixtures.size())) continue;
                auto& l = s.fixtures[(size_t) i];
                const auto* t = s.typeOf (l);
                if (t == nullptr) continue;
                const auto size = stage3d::stageSize (s.visual);
                auto turn = [&] (float aim, bool audience, bool band) { l.aim = aim; l.faceAudience = audience; l.faceBand = band; l.aimedAt = false; };
                if (r == 1) l.aim = l.x > 0.5f ? -180.0f : 180.0f;
                else if (r == 2) l.aim = 0.0f;
                else if (r == 3) l.aim = -90.0f;
                else if (r == 4) l.aim = 90.0f;
                else if (r == 5) turn (l.aim, true, false);
                else if (r == 6) turn (l.aim, false, true);
                else if (r == 7) { turn (0.0f, false, false); stage3d::setDirection (l, *t, { 0, -1, 0 }, size); l.aim = 0.0f; }
                else if (r == 8) { turn (180.0f, false, false); stage3d::setDirection (l, *t, { 0, 1, 0 }, size); l.aim = 180.0f; }
                else if (r == 9) l.onStand = ! l.onStand;
                else if (r == 10) { l.depth = -1.0f; l.aimedAt = false; }
                else if (r >= 100)
                {
                    const float to = stage3d::namedDepths()[(size_t) (r - 100)].depth;
                    stage3d::moveBy (l, *t, { 0, 0, (to - stage3d::depthOf (l, *t)) * size.depth }, size);
                    l.depth = to;
                    stage3d::settlePlace (l, *t, s.visual);
                }
            }
        }, true);
        safe->noteMove (before, "place a light");
        safe->repaint();
    };
    // the tube's menu (onMenu shows it where the mouse is)
    std::vector<sl::tube::MenuItem> m;
    auto add = [&] (int r, const juce::String& label, bool ticked, bool off = false)
    {
        sl::tube::MenuItem it;
        it.label = label; it.on = ticked; it.off = off;
        it.act = [apply, r] { apply (r); };
        m.push_back (std::move (it));
    };
    {
        sl::tube::MenuItem title;
        title.label = state.selection.size() > 1 ? juce::String ((int) state.selection.size()) + " lights" : f.name;
        title.off = true;
        m.push_back (std::move (title));
    }
    if (moves)
    {
        add (1, "Standing", way == 180);
        add (2, "Hanging", way == 0);
        add (3, "On its side, pointing to the audience's left", way == -90);
        add (4, "On its side, pointing to the audience's right", way == 90);
    }
    else
    {
        add (5, "Aimed at the audience", f.faceAudience);
        add (6, "Aimed at the band", f.faceBand);
        add (7, "Straight down", ! f.faceAudience && ! f.faceBand && std::abs (f.aim) < 1.0f);
        add (8, "Straight up", ! f.faceAudience && ! f.faceBand && std::abs (f.aim) > 179.0f);
    }
    add (9, "On a stand", f.onStand);
    m.push_back ({});
    const auto& named = stage3d::namedDepths();
    for (int i = 0; i < (int) named.size(); ++i)
        add (100 + i, "Put it " + juce::String (named[(size_t) i].name), std::abs (named[(size_t) i].depth - depth) < 0.01f);
    add (10, "Where Hedron would put it", false, ! (f.depth >= 0.0f || f.aimedAt));
    if (onReplaceModel)
    {
        // another model for the picked lights (the Patch page's sheet): everything else about them stays
        m.push_back ({});
        sl::tube::MenuItem it;
        it.label = "Replace with another model...";
        it.tip = "Pick the model it really is (your models or the library): its name, DMX address, groups, pads, aims and looks stay";
        it.act = [safe = juce::Component::SafePointer<Visualizer> (this)] { if (safe != nullptr && safe->onReplaceModel) safe->onReplaceModel (safe->state.selection); };
        m.push_back (std::move (it));
    }
    if (onMenu) onMenu (std::move (m), lastMouse);
}

} // namespace sl::ui
