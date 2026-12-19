// The 3D stage view's geometry (Source/Stage3D): where the lights stand and point, the cameras, dragging, saving.
#include "AppTests.h"
#include "../Source/Stage3D.h"
#include "../Source/LookPreview.h"
#include "../Source/BandFigures.h"
#include "../Source/StageRenderer.h"

using namespace sl;
using namespace sl::stage3d;

namespace
{
Show bandShow3D (int& failures)
{
    juce::var root;
    APP_CHECK (juce::JSON::parse (juce::File (HEDRON_TEST_DATA).getChildFile ("../../examples/band-show.hedron").loadFileAsString(), root).wasOk());
    Show band;
    juce::String err;
    APP_CHECK (Show::fromVar (root, band, err));
    return band;
}

int named (const Show& s, const juce::String& name)
{
    for (int i = 0; i < (int) s.fixtures.size(); ++i) if (s.fixtures[(size_t) i].name == name) return i;
    return -1;
}

bool near (V3 a, V3 b, float by = 0.03f) { return length (a - b) < by; }

void testHeads (int& failures)
{
    auto show = bandShow3D (failures);
    const int h = named (show, "Head L");
    APP_CHECK (h >= 0);
    if (h < 0) return;
    auto& head = show.fixtures[(size_t) h];
    const auto& type = *show.typeOf (head);
    const auto size = stageSize (show.visual);
    auto frameFor = [&] (int pan, int tilt)
    {
        DmxFrame f {};
        f[(size_t) (head.firstChannel() + type.indexOfKind (ChannelKind::Pan))] = (uint8_t) pan;
        f[(size_t) (head.firstChannel() + type.indexOfKind (ChannelKind::Tilt))] = (uint8_t) tilt;
        return f;
    };
    auto points = [&] (int pan, int tilt) { return directionOf (head, type, frameFor (pan, tilt), size); };

    head.cal = {};
    head.cal.tiltRange = 180.0f;
    head.cal.panRange = 540.0f;
    head.aim = 180.0f;                                                  // standing
    APP_CHECK (near (points (128, 128), { 0, 1, 0 }));                  // straight up
    APP_CHECK (near (points (128, 255), { 0, 0, 1 }));                  // flat at the audience
    APP_CHECK (near (points (128, 0), { 0, 0, -1 }));                   // flat at the back wall
    APP_CHECK (points (170, 255).x < -0.9f);                            // pan up from the middle: the audience's left
    head.aim = 0.0f;                                                    // hanging
    APP_CHECK (near (points (128, 128), { 0, -1, 0 }));
    APP_CHECK (near (points (128, 255), { 0, 0, 1 }));
    head.aim = 90.0f;                                                   // on its side
    APP_CHECK (near (points (128, 128), { 1, 0, 0 }));
    head.aim = 180.0f;

    // its limits hold, in both views (as they hold the real head)
    head.cal.tiltMax = 192;
    const auto held = points (128, 255);
    APP_CHECK (held.y > 0.65f && held.y < 0.75f && held.z > 0.65f);
    APP_CHECK (std::abs (headAngles (head.cal, 128, 255).tilt - 45.2f) < 0.5f);
    head.cal.tiltOffset = 20;                                           // the alignment shifts what's sent: held earlier
    APP_CHECK (std::abs (headAngles (head.cal, 128, 255).tilt - (192 - 20 - 128) / 255.0f * 180.0f) < 0.5f);
    head.cal.tiltInvert = true;                                         // sent 255 - v + 20: the limit now stops low values
    APP_CHECK (std::abs (headAngles (head.cal, 128, 255).tilt - 89.6f) < 1.0f);
    APP_CHECK (headAngles (head.cal, 128, 0).tilt > -89.0f);
    head.cal.tiltInvert = false;
    head.cal.tiltOffset = 0;
    head.cal.tiltMax = 255;

    // the movement range
    head.cal.rangeOn = true;
    head.cal.tiltFrom = 0.0f; head.cal.tiltTo = 90.0f;
    head.cal.lookTiltLo = 100; head.cal.lookTiltHi = 156;
    APP_CHECK (near (points (128, 100), { 0, 1, 0 }));
    APP_CHECK (near (points (128, 156), { 0, 0, 1 }));

    // the same way as the front view, whatever the values (seen nearly end-on an angle means little: left out)
    juce::Random r (11);
    float worst = 0.0f;
    int n = 0;
    for (int i = 0; i < 2000; ++i)
    {
        head.cal.rangeOn = r.nextBool();
        head.cal.tiltRange = r.nextBool() ? 180.0f : 270.0f;
        head.cal.tiltMin = r.nextInt (80);
        head.cal.tiltMax = 170 + r.nextInt (86);
        head.aim = (float) (r.nextInt (4) * 90 - 90);
        const auto frame = frameFor (r.nextInt (256), r.nextInt (256));
        const auto d = directionOf (head, type, frame, size);
        if (std::sqrt (d.x * d.x + d.y * d.y) < 0.2f) continue;
        float off = std::abs (juce::radiansToDegrees (std::atan2 (d.x, -d.y)) - lightLook (type, head, frame, 0.0).angle);
        while (off > 180.0f) off = std::abs (off - 360.0f);
        worst = juce::jmax (worst, off);
        ++n;
    }
    APP_CHECK (n > 1000 && worst < 0.5f);
    std::printf ("  3D and the front view agree on %d positions (worst %.2f degrees)\n", n, (double) worst);
}

void testPlaces (int& failures)
{
    auto show = bandShow3D (failures);
    const auto size = stageSize (show.visual);
    auto place = [&] (const char* name) { const auto& f = show.fixtures[(size_t) named (show, name)]; return placeOf (f, *show.typeOf (f), size); };

    // the band's rig, never placed in 3D: the heads and the drum pars behind the kit, the pars beside it, the Ignition up on the truss
    APP_CHECK (place ("Head L").z < place ("RGBW Par L").z && place ("Drum back R").z < place ("Bar R").z);
    APP_CHECK (place ("Head L").y < 0.01f);
    APP_CHECK (std::abs (place ("Head L").x + place ("Head R").x) < 0.01f);     // either side of the middle
    APP_CHECK (place ("Ignition").y > 2.5f && std::abs (place ("Ignition").x) < 0.01f);
    APP_CHECK (isHanging (show.fixtures[(size_t) named (show, "Ignition")], *show.typeOf (show.fixtures[(size_t) named (show, "Ignition")])));
    for (const auto& f : show.fixtures) APP_CHECK (f.depth < 0.0f && ! f.aimedAt);

    // a height is the front view's y, both ways
    for (float y : { 0.1f, 0.4f, 0.79f }) APP_CHECK (std::abs (showYOf (heightOf (y)) - y) < 0.001f);

    // saved and read back, and an old show's file doesn't change
    const auto before = juce::JSON::toString (show.toVar());
    APP_CHECK (! before.contains ("\"depth\"") && ! before.contains ("aimedAt") && ! before.contains ("stageWidth") && ! before.contains ("showBand"));
    auto& par = show.fixtures[(size_t) named (show, "RGBW Par L")];
    par.depth = 0.97f;
    aimAt (par, *show.typeOf (par), { 1.0f, 0.5f, -5.6f }, size);
    show.visual.stageWidth = 12.0f;
    show.visual.showBand = false;
    Show back;
    juce::String err;
    APP_CHECK (Show::fromVar (show.toVar(), back, err));
    const auto& p2 = back.fixtures[(size_t) named (back, "RGBW Par L")];
    APP_CHECK (std::abs (p2.depth - 0.97f) < 0.001f && p2.aimedAt && std::abs (p2.aimHeight - 0.5f) < 0.001f);
    APP_CHECK (back.visual.stageWidth == 12.0f && ! back.visual.showBand);
    APP_CHECK (std::abs (stageSize (back.visual).depth - 8.4f) < 0.01f);

    // aimed at a spot: that way in 3D, and the front view's angle and faces go along
    const auto frame = DmxFrame {};
    auto& bar = show.fixtures[(size_t) named (show, "Drum back L")];
    const auto& bt = *show.typeOf (bar);
    const auto s = stageSize (show.visual);
    for (const V3 spot : { V3 { 2.0f, 0.0f, -3.0f }, V3 { -1.0f, 2.0f, -s.depth }, V3 { 0.0f, 0.0f, 6.0f } })
    {
        aimAt (bar, bt, spot, s);
        APP_CHECK (near (directionOf (bar, bt, frame, s), norm (spot - placeOf (bar, bt, s))));
        APP_CHECK (near (spotOf (bar, bt, s), spot));
    }
    APP_CHECK (bar.faceAudience && ! bar.faceBand);
    aimAt (bar, bt, { -1.0f, 2.0f, -s.depth }, s);
    APP_CHECK (! bar.faceAudience);

    // a light moved behind the kit is behind the drums for the front view too, and one moved out isn't
    auto& head = show.fixtures[(size_t) named (show, "Head L")];
    head.depth = 0.72f;
    settlePlace (head, *show.typeOf (head), show.visual);
    APP_CHECK (! head.behindDrums);
    head.depth = 0.14f;
    head.x = 0.45f;
    settlePlace (head, *show.typeOf (head), show.visual);
    APP_CHECK (head.behindDrums);
    head.x = 0.02f;                                        // at the back, but far out to the side: not hidden by the kit
    settlePlace (head, *show.typeOf (head), show.visual);
    APP_CHECK (! head.behindDrums);
}

void testCameras (int& failures)
{
    const Size sizes[] = { { 5.0f, 3.5f }, { 8.0f, 5.6f }, { 12.0f, 8.4f } };
    for (const auto& s : sizes)
        for (const auto& [w, h] : { std::pair (900.0f, 500.0f), std::pair (300.0f, 600.0f), std::pair (1600.0f, 300.0f) })
            for (auto v : { View::Audience, View::Side, View::Top })
            {
                // the stage's corners and a light on the truss are in the picture
                const Lens lens (cameraFor ({ v }, s, w, h), w, h);
                juce::Point<float> p;
                for (const V3 c : { V3 { -s.width * 0.45f, 0, 0 }, V3 { s.width * 0.45f, 0, 0 }, V3 { -s.width * 0.4f, 0, -s.depth }, V3 { s.width * 0.4f, 0, -s.depth }, V3 { 0, 3.0f, -s.depth * 0.5f } })
                    if (v != View::Side)
                        APP_CHECK (lens.project (c, p) && p.x > -2.0f && p.x < w + 2.0f && p.y > -2.0f && p.y < h + 2.0f);
                // a point in the picture and the place on the floor it shows are each other's
                for (const V3 c : { V3 { 0.5f, 0, -1.0f }, V3 { -1.0f, 0, -s.depth * 0.8f } })
                {
                    V3 q;
                    APP_CHECK (lens.project (c, p) && lens.onFloor (p, q) && near (c, q, 0.02f));
                }
            }
    // the audience's left is the picture's left; the drummer sees it the other way round
    const Size s;
    juce::Point<float> a, b;
    const Lens front (cameraFor ({ View::Audience }, s, 800, 450), 800, 450), back (cameraFor ({ View::Drummer }, s, 800, 450), 800, 450);
    const V3 left { -1.5f, 1.0f, -1.0f }, right { 1.5f, 1.0f, -1.0f };
    APP_CHECK (front.project (left, a) && front.project (right, b) && a.x < b.x);
    APP_CHECK (back.project (left, a) && back.project (right, b) && a.x > b.x);
    // the sky is no floor; the back wall is a surface
    V3 q;
    APP_CHECK (! front.onFloor ({ 400, 5 }, q));
    APP_CHECK (front.onSurface ({ 400, 120 }, s, q) && std::abs (q.z + s.depth) < 0.01f && q.y > 1.0f);
    // flying: from any view it glides (no jumps) to its way round, and goes on round both sides of the stage
    for (auto v : { View::Audience, View::Drummer, View::Side, View::Top })
    {
        Look look;
        look.view = v;
        fly (look, 0.0, 0.0f);
        auto before = cameraFor (look, s, 800, 450);
        APP_CHECK (look.view == View::Audience);
        float step = 0.0f, left = 0.0f, rightmost = 0.0f;
        for (int i = 1; i < 60 * 60; ++i)
        {
            fly (look, i / 60.0, 1.0f / 60.0f);
            const auto now = cameraFor (look, s, 800, 450);
            step = juce::jmax (step, length (now.eye - before.eye));
            before = now;
            if (i > 600) { left = juce::jmin (left, now.eye.x); rightmost = juce::jmax (rightmost, now.eye.x); }
            if (now.eye.y < 0.3f) { APP_CHECK (false); break; }
        }
        APP_CHECK (step < 0.6f && left < -3.0f && rightmost > 3.0f);
    }
    // turned from underneath: never below the floor
    const auto low = cameraFor ({ View::Audience, 0.0f, -80.0f, 1.0f }, s, 800, 450);
    APP_CHECK (low.eye.y > 0.5f);
}

void testDragging (int& failures)
{
    auto show = bandShow3D (failures);
    const auto size = stageSize (show.visual);
    const int l = named (show, "Head L"), rr = named (show, "Head R");
    // near where the other head's mirror image stands: exactly there
    float x = 1.0f - show.fixtures[(size_t) rr].x + 0.01f, depth = 0.145f;
    const auto words = snapPlace (show, { l }, x, depth, size);
    APP_CHECK (std::abs (x - (1.0f - show.fixtures[(size_t) rr].x)) < 0.0001f && std::abs (depth - 0.14f) < 0.0001f);
    APP_CHECK (words.contains ("opposite Head R") && words.contains ("behind the drums"));
    // away from everything: left alone
    x = 0.447f; depth = 0.62f;
    APP_CHECK (snapPlace (show, { l }, x, depth, size).isEmpty() && x == 0.447f && depth == 0.62f);
    // not to itself
    x = show.fixtures[(size_t) l].x + 0.004f; depth = 0.62f;
    APP_CHECK (! snapPlace (show, { l }, x, depth, size).contains ("Head L"));
    float h = 1.64f;
    APP_CHECK (snapHeight (h) == "on a stand" && h == 1.7f);
    h = 2.3f;
    APP_CHECK (snapHeight (h).isEmpty() && h == 2.3f);
    APP_CHECK (depthName (0.95f) == "at the front edge" && depthName (0.0f) == "at the back wall");
}

void testScene (int& failures)
{
    auto show = bandShow3D (failures);
    show.rebuildFactoryLooks();
    Scene scene;
    for (int look : { 0, 1 * 16 + 10, 2 * 16 + 10, 6 * 16 + 14 })
    {
        buildScene (show, lookFrame (show.presets[(size_t) look], 0.5), 0.0, scene);
        finishScene (scene, 0.0);
        APP_CHECK (scene.places.size() == show.fixtures.size());
        APP_CHECK (scene.picture.triangles.size() > 3000 && scene.picture.triangles.size() % 3 == 0);
        APP_CHECK (scene.picture.beams.size() == 7 + 2 * 3);                   // seven lights and two bars of three parts
        bool fine = true;
        for (const auto& v : scene.picture.triangles) fine = fine && std::isfinite (v.px + v.py + v.pz + v.nx + v.ny + v.nz + v.r + v.glow);
        for (const auto& b : scene.picture.beams) fine = fine && std::isfinite (b.pos.x + b.dir.x + b.level) && std::abs (length (b.dir) - 1.0f) < 0.01f;
        APP_CHECK (fine);
    }
    // dark: no light anywhere; no rig: still a stage
    buildScene (show, DmxFrame {}, 0.0, scene);
    for (const auto& b : scene.picture.beams) APP_CHECK (b.level <= 0.001f);
    show.fixtures.clear();
    buildScene (show, DmxFrame {}, 0.0, scene);
    APP_CHECK (scene.places.empty() && scene.picture.beams.empty() && ! scene.picture.triangles.empty());
}

void testEditing (int& failures)
{
    auto show = bandShow3D (failures);
    const auto s = stageSize (show.visual);
    auto light = [&] (const char* name) -> Fixture& { return show.fixtures[(size_t) named (show, name)]; };
    auto type = [&] (const Fixture& f) -> const FixtureType& { return *show.typeOf (f); };

    // Blender's axes, and turning counterclockwise seen from an axis's tip
    APP_CHECK (near (axisVector (Axis::Y), { 0, 0, -1 }) && near (axisVector (Axis::Z), { 0, 1, 0 }));
    APP_CHECK (near (turned ({ 0, 0, 1 }, { 0, 1, 0 }, 90.0f), { 1, 0, 0 }));
    APP_CHECK (near (turned ({ 1, 0, 0 }, { 0, 0, 1 }, 90.0f), { 0, 1, 0 }));

    // a par turned round Z (up): from the audience to their right; each turn can be taken back
    auto par = light ("RGBW Par L");
    const auto was = directionOf (par, type (par), s);
    APP_CHECK (was.z > 0.9f);
    APP_CHECK (turnBy (par, type (par), axisVector (Axis::Z), 90.0f, s));
    APP_CHECK (directionOf (par, type (par), s).x > 0.9f && ! par.faceAudience);
    turnBy (par, type (par), axisVector (Axis::Z), -90.0f, s);
    APP_CHECK (near (directionOf (par, type (par), s), was) && par.faceAudience);
    for (const V3 d : { V3 { 0, 1, 0 }, V3 { 0, -1, 0 }, V3 { 0, 0, -1 }, V3 { 0.6f, 0.5f, 0.62f } })
    {
        setDirection (par, type (par), d, s);
        APP_CHECK (near (directionOf (par, type (par), s), norm (d)));
    }

    // moved, it keeps pointing the same way, aimed at something or not, and through a save
    for (const char* name : { "RGBW Par L", "Drum back R", "Ignition" })
        for (const bool aimed : { false, true })
        {
            auto f = light (name);
            if (aimed) setDirection (f, type (f), { 0.5f, -0.7f, 0.5f }, s);
            const auto d = directionOf (f, type (f), s);
            const auto p = placeOf (f, type (f), s);
            moveBy (f, type (f), { 0.5f, 0.2f, 0.8f }, s);
            settlePlace (f, type (f), show.visual);
            APP_CHECK (near (directionOf (f, type (f), s), d, 0.05f));
            APP_CHECK (near (placeOf (f, type (f), s) - p, { 0.5f, 0.2f, 0.8f }, 0.05f));
            auto copy = show;
            copyPlace (copy.fixtures[(size_t) named (show, name)], f);
            Show back;
            juce::String err;
            APP_CHECK (Show::fromVar (copy.toVar(), back, err));
            APP_CHECK (near (directionOf (back.fixtures[(size_t) named (back, name)], type (f), s), d, 0.06f));
        }

    // a moving head has only its mounting to turn
    auto head = light ("Head L");
    APP_CHECK (! turnBy (head, type (head), axisVector (Axis::Z), 45.0f, s) && head.aim == light ("Head L").aim);
    APP_CHECK (turnBy (head, type (head), axisVector (Axis::Y), 90.0f, s) && std::abs (std::abs (head.aim) - 90.0f) < 0.01f);

    // a bar turned round Y leans as much, in the front view too
    auto bar = light ("Bar L");                                    // upright: 90
    turnBy (bar, type (bar), axisVector (Axis::Y), 30.0f, s);
    APP_CHECK (std::abs (std::abs (bar.rotation) - 60.0f) < 0.5f);

    // the mirror: the light opposite, and what it does
    APP_CHECK (partnerOf (show, named (show, "Head L")) == named (show, "Head R"));
    APP_CHECK (partnerOf (show, named (show, "RGBW Par R")) == named (show, "RGBW Par L"));
    APP_CHECK (partnerOf (show, named (show, "Ignition")) == -1);
    par = light ("RGBW Par L");
    setDirection (par, type (par), { 0.5f, -0.5f, 0.7f }, s);
    auto other = light ("RGBW Par R");
    mirrorPlace (other, par);
    const auto a = directionOf (par, type (par), s), b = directionOf (other, type (other), s);
    APP_CHECK (near ({ -a.x, a.y, a.z }, b) && std::abs (other.x - (1.0f - par.x)) < 0.0001f);
    APP_CHECK (other.name == "RGBW Par R");

    // pointing at what the mouse is over
    const Lens lens (cameraFor ({ View::Audience }, s, 800, 450), 800, 450);
    juce::Point<float> p;
    V3 hit;
    const float mic = (BandFigures::get().there() ? -0.62f : -0.40f) * 8.0f * 0.18f;
    APP_CHECK (lens.project ({ mic, 1.2f, zOf (0.76f, s) }, p) && whatIsAt (show, lens.through (p), hit) == "the singer" && std::abs (hit.y - 1.2f) < 0.15f);
    APP_CHECK (lens.project ({ -1.0f, 0, -0.3f }, p) && whatIsAt (show, lens.through (p), hit) == "the floor" && near (hit, { -1.0f, 0, -0.3f }, 0.05f));
    APP_CHECK (lens.project ({ 2.5f, 3.0f, -s.depth }, p) && whatIsAt (show, lens.through (p), hit) == "the back wall" && near (hit, { 2.5f, 3.0f, -s.depth }, 0.05f));
    show.visual.showBand = false;
    APP_CHECK (lens.project ({ mic, 1.2f, zOf (0.76f, s) }, p) && whatIsAt (show, lens.through (p), hit) != "the singer");

    // along a line, and on a plane
    float m = 0.0f;
    V3 q;
    const V3 at { 1.0f, 1.0f, -2.0f };
    APP_CHECK (lens.project (at + V3 { 0.7f, 0, 0 }, p) && lens.alongLine (p, at, { 1, 0, 0 }, m) && std::abs (m - 0.7f) < 0.01f);
    APP_CHECK (lens.project (at + V3 { 0, 0.5f, 0 }, p) && lens.alongLine (p, at, { 0, 1, 0 }, m) && std::abs (m - 0.5f) < 0.01f);
    APP_CHECK (lens.project (at + V3 { -0.3f, 0.4f, 0 }, p) && lens.onPlane (p, at, { 0, 0, 1 }, q) && near (q, at + V3 { -0.3f, 0.4f, 0 }));
}

void testBand (int& failures)
{
    const auto& band = BandFigures::get();
   #if HEDRON_BAND_FIGURES
    APP_CHECK (band.there());
    if (! band.there()) return;
    using Clip = BandFigures::Clip;
    for (const auto clip : { Clip::Guitar, Clip::Bass, Clip::Drums, Clip::Sing })
    {
        // as big as a person, standing (or sitting) on the floor, whole, the whole animation long
        std::vector<Vertex> last;
        float furthest = 0.0f;
        for (double t = 0.0; t < band.length (clip); t += 0.31)
        {
            std::vector<Vertex> v;
            band.add (v, clip, t, {}, false, {});
            float low = 9.0f, high = -9.0f, wide = 0.0f;
            bool fine = v.size() >= (size_t) band.numTriangles() * 3 && v.size() % 3 == 0;
            for (size_t i = 0; i < (size_t) band.numTriangles() * 3; ++i)
            {
                const auto& p = v[i];
                fine = fine && std::isfinite (p.px + p.py + p.pz + p.nx + p.ny + p.nz);
                low = juce::jmin (low, p.py); high = juce::jmax (high, p.py);
                wide = juce::jmax (wide, std::abs (p.px), std::abs (p.pz));
            }
            APP_CHECK (fine && low > -0.06f && low < 0.06f && high > (clip == Clip::Drums ? 1.2f : 1.4f) && high < 2.0f && wide < 2.0f);
            if (last.size() == v.size())
                for (size_t i = 0; i < v.size(); ++i) furthest = juce::jmax (furthest, length (V3 { v[i].px - last[i].px, v[i].py - last[i].py, v[i].pz - last[i].pz }));
            last = v;
        }
        APP_CHECK (furthest > 0.02f);                                // it moves
        // it starts again where it ends, and the mirrored one is its mirror image
        std::vector<Vertex> a, b, m;
        band.add (a, clip, 0.0, { 1, 0, 0 }, false, {});
        band.add (b, clip, band.length (clip) - 0.001, { 1, 0, 0 }, false, {});
        band.add (m, clip, 0.0, { 1, 0, 0 }, true, {});
        APP_CHECK (a.size() == b.size() && a.size() == m.size());
        float jump = 0.0f;
        for (size_t i = 0; i < a.size(); ++i)
        {
            jump = juce::jmax (jump, length (V3 { a[i].px - b[i].px, a[i].py - b[i].py, a[i].pz - b[i].pz }));
            if (std::abs ((a[i].px - 1.0f) + (m[i].px - 1.0f)) > 1.0e-4f) { APP_CHECK (false); break; }
        }
        APP_CHECK (jump < 0.05f);
    }
    // waiting, bored: whole, on the floor (the drummer on his stool), moving by itself, a while that starts again
    // where it ends, and halfway between playing and that
    for (const auto clip : { Clip::Guitar, Clip::Bass, Clip::Drums, Clip::Sing })
    {
        float furthest = 0.0f;
        std::vector<Vertex> last;
        for (double t = 0.0; t < BandFigures::idleLength; t += 0.37)
        {
            for (const float bored : { 1.0f, 0.5f })
            {
                std::vector<Vertex> v;
                band.add (v, clip, 0.0, {}, false, {}, t, bored);
                float low = 9.0f, high = -9.0f, wide = 0.0f;
                bool fine = v.size() >= (size_t) band.numTriangles() * 3;
                for (size_t i = 0; i < (size_t) band.numTriangles() * 3; ++i)
                {
                    const auto& p = v[i];
                    fine = fine && std::isfinite (p.px + p.py + p.pz + p.nx + p.ny + p.nz);
                    low = juce::jmin (low, p.py); high = juce::jmax (high, p.py); wide = juce::jmax (wide, std::abs (p.px), std::abs (p.pz));
                }
                APP_CHECK (fine && low > -0.08f && low < 0.08f && high > (clip == Clip::Drums ? 1.2f : 1.4f) && high < 2.0f && wide < 1.2f);
                if (bored < 1.0f) continue;
                if (last.size() == v.size())
                    for (size_t i = 0; i < v.size(); ++i) furthest = juce::jmax (furthest, length (V3 { v[i].px - last[i].px, v[i].py - last[i].py, v[i].pz - last[i].pz }));
                last = v;
            }
        }
        APP_CHECK (furthest > 0.02f);
        std::vector<Vertex> a, b, playing, waiting;
        band.add (a, clip, 0.0, {}, false, {}, 0.0, 1.0f);
        band.add (b, clip, 0.0, {}, false, {}, BandFigures::idleLength - 0.001, 1.0f);
        band.add (playing, clip, 0.0, {}, false, {}, 2.0, 0.0f);
        band.add (waiting, clip, 0.0, {}, false, {}, 2.0, 1.0f);
        float jump = 0.0f, apart = 0.0f;
        for (size_t i = 0; i < (size_t) band.numTriangles() * 3 && i < a.size() && i < b.size(); ++i)
        {
            jump = juce::jmax (jump, length (V3 { a[i].px - b[i].px, a[i].py - b[i].py, a[i].pz - b[i].pz }));
            apart = juce::jmax (apart, length (V3 { playing[i].px - waiting[i].px, playing[i].py - waiting[i].py, playing[i].pz - waiting[i].pz }));
        }
        APP_CHECK (jump < 0.05f && apart > 0.2f);
    }
    std::printf ("  the band: %d vertices, %d triangles a figure\n", band.numVertices(), band.numTriangles());
   #else
    APP_CHECK (! band.there());
   #endif
}

void testLogo (int& failures)
{
    juce::Image dark (juce::Image::ARGB, 40, 20, true), whole (juce::Image::ARGB, 40, 20, true);
    { juce::Graphics g (dark); g.setColour (juce::Colours::black); g.fillRect (5, 5, 30, 10); }
    { juce::Graphics g (whole); g.fillAll (juce::Colour (0xff202020)); }
    const auto a = logoFor (dark, 3), b = logoFor (whole, 4);
    APP_CHECK (a.width == 40 && a.height == 20 && a.version == 3 && a.rgba.size() == 40 * 20 * 4);
    APP_CHECK (a.rgba[(10 * 40 + 20) * 4] > 200 && a.rgba[3] == 0);          // a black logo shows on the black skin
    APP_CHECK (b.rgba[0] < 60);                                              // a picture without see-through stays as it is
    APP_CHECK (logoFor ({}, 5).rgba.empty());
    // the kick carries it, the right way round also for a left-handed drummer
    auto show = bandShow3D (failures);
    for (const bool left : { false, true })
    {
        show.visual.drumLeftHanded = left;
        Scene scene;
        scene.logo = a;
        buildScene (show, DmxFrame {}, 0.0, scene);
        finishScene (scene, 0.0);
        APP_CHECK (scene.picture.logo != nullptr);
        int n = 0;
        bool right = true;
        std::vector<Vertex> banner;
        for (const auto& v : scene.picture.triangles)
        {
            if (v.logo < 0.5f) continue;
            if (v.py > 1.5f) { banner.push_back (v); continue; }     // (the banner on the back wall)
            ++n; right = right && (std::abs (v.u - 0.5f) < 0.01f || (v.u > 0.5f) == (v.px > 0.0f)) && (std::abs (v.v - 0.5f) < 0.01f || (v.v < 0.5f) == (v.py > 0.31f));
        }
        APP_CHECK (n > 60 && right);
        // the banner: behind the drums, above the band's heads, the right way round however the drummer plays (u along
        // x, v down), facing the audience
        APP_CHECK (banner.size() == 6);
        if (banner.size() == 6)
        {
            float x0 = 99, x1 = -99, y0 = 99, y1 = -99;
            for (const auto& v : banner) { x0 = juce::jmin (x0, v.px); x1 = juce::jmax (x1, v.px); y0 = juce::jmin (y0, v.py); y1 = juce::jmax (y1, v.py); }
            const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
            bool fine = y0 > 1.9f && x1 - x0 > 1.0f && std::abs (cx - (show.visual.drumX - 0.5f) * show.visual.stageWidth) < 0.01f;
            for (const auto& v : banner) fine = fine && v.nz > 0.99f && (v.u > 0.5f) == (v.px > cx) && (v.v < 0.5f) == (v.py > cy);
            APP_CHECK (fine);
        }
        std::printf ("  the 3D picture: %d triangles, the kit %d\n", (int) scene.picture.triangles.size() / 3, (int) scene.kit.size() / 3);
    }
    // the banner where the Look page puts it, as big as it says, or none; and the show keeps those settings
    {
        auto moved = bandShow3D (failures);
        moved.visual.bannerX = 0.2f; moved.visual.bannerHeight = 1.0f; moved.visual.bannerSize = 0.5f;
        Show back;
        juce::String error;
        APP_CHECK (Show::fromVar (moved.toVar(), back, error));
        APP_CHECK (back.visual.bannerX == 0.2f && back.visual.bannerHeight == 1.0f && back.visual.bannerSize == 0.5f && back.visual.showBanner);
        auto bannerOf = [&] (const Show& sh, float& x0, float& x1, float& y0)
        {
            Scene scene;
            scene.logo = a;
            buildScene (sh, DmxFrame {}, 0.0, scene);
            int n = 0;
            x0 = 99; x1 = -99; y0 = 99;
            for (const auto& v : scene.picture.triangles)
                if (v.logo > 0.5f && v.nz > 0.99f && v.pz < -1.0f) { ++n; x0 = juce::jmin (x0, v.px); x1 = juce::jmax (x1, v.px); y0 = juce::jmin (y0, v.py); }
            return n;
        };
        float x0, x1, y0, bx0, bx1, by0;
        APP_CHECK (bannerOf (bandShow3D (failures), bx0, bx1, by0) == 6);
        APP_CHECK (bannerOf (back, x0, x1, y0) == 6);
        APP_CHECK (std::abs ((x0 + x1) * 0.5f - (0.2f - 0.5f) * back.visual.stageWidth) < 0.01f && std::abs (y0 - 1.0f) < 0.01f
                   && std::abs ((x1 - x0) - (bx1 - bx0) * 0.5f) < 0.01f);
        back.visual.showBanner = false;
        APP_CHECK (bannerOf (back, x0, x1, y0) == 0);
    }
}

void testWheels (int& failures)
{
    // another band's head, whose type names its colour slots: those colours, not the ones measured on the band's heads
    FixtureType t;
    t.shape = FixtureShape::MovingHead;
    t.channels = { ChannelKind::Dimmer, ChannelKind::ColorWheel };
    t.wheel = { { "white", 5 }, { "red", 20 }, { "blue", 40 }, { "green", 60 } };
    Fixture f;
    DmxFrame frame {};
    frame[0] = 255;
    auto colour = [&] (int v) { frame[1] = (uint8_t) v; return lightLook (t, f, frame, 0.0).colour; };
    APP_CHECK (colour (5).getSaturation() < 0.1f);
    APP_CHECK (colour (20).getRed() > 200 && colour (20).getBlue() < 60);
    APP_CHECK (colour (43).getBlue() > 200 && colour (43).getRed() < 60);
    APP_CHECK (colour (60).getGreen() > 100 && colour (60).getRed() < 60);
    // the band's own: as measured (64 is their pink)
    t.wheel = { { "white", 4 }, { "red", 14 }, { "blue", 54 }, { "teal", 74 }, { "purple", 64 } };
    APP_CHECK (colour (64).getRed() > 200 && colour (64).getBlue() > 100);
}
/** The picture itself: the band show with a look on, drawn by OpenGL (what Windows and Linux use), lit where the lights
    are and dark elsewhere; on the Mac also by Metal, and the two nearly the same. A computer without OpenGL (no graphics,
    no Mesa) says so and goes on. HEDRON_3D_PICTURES=<folder> writes the pictures there to look at. */
void testPicture (int& failures)
{
    auto show = bandShow3D (failures);
    show.rebuildFactoryLooks();
    Scene scene;
    buildScene (show, lookFrame (show.presets[(size_t) (1 * 16 + 10)], 0.5), 0.0, scene);
    finishScene (scene, 0.0);
    const int w = 480, h = 270;
    scene.picture.camera = cameraFor (Look {}, stageSize (show.visual), (float) w, (float) h);
    auto draw = [&] (Renderer& r, const char* name)
    {
        juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        bool ok = false;
        {
            juce::Image::BitmapData d (img, juce::Image::BitmapData::writeOnly);
            ok = r.render (scene.picture, w, h, d.data, (size_t) d.lineStride);
        }
        if (const auto folder = juce::SystemStats::getEnvironmentVariable ("HEDRON_3D_PICTURES", {}); ok && folder.isNotEmpty())
            if (auto out = juce::File (folder).getChildFile (juce::String (name) + ".png").createOutputStream()) { out->setPosition (0); out->truncate(); juce::PNGImageFormat().writeImageToStream (img, *out); }
        return ok ? img : juce::Image();
    };
    std::string error;
    auto gl = createOpenGLRenderer (error);
    if (gl == nullptr) { std::printf ("  (no OpenGL here, the 3D picture isn't checked: %s)\n", error.c_str()); return; }
    const auto a = draw (*gl, "opengl");
    APP_CHECK (a.isValid());
    if (! a.isValid()) return;
    // lit: the beams make bright pixels, and much of the room stays dark
    int bright = 0, dark = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
    {
        const auto c = a.getPixelAt (x, y);
        bright += juce::jmax (c.getRed(), c.getGreen(), c.getBlue()) > 140; dark += c.getPerceivedBrightness() < 0.1f;
    }
    std::printf ("  OpenGL 3D picture: %d bright, %d dark of %d\n", bright, dark, w * h);
    APP_CHECK (bright > w * h / 400 && dark > w * h / 5);
    // again, the same size: the same picture
    const auto again = draw (*gl, "opengl-again");
    APP_CHECK (again.isValid() && again.getPixelAt (w / 2, h / 2) == a.getPixelAt (w / 2, h / 2));
   #if JUCE_MAC
    auto metal = Renderer::create (error);
    APP_CHECK (metal != nullptr);
    if (metal == nullptr) return;
    const auto b = draw (*metal, "metal");
    APP_CHECK (b.isValid());
    if (! b.isValid()) return;
    double diff = 0.0; int far = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
    {
        const auto p = a.getPixelAt (x, y), q = b.getPixelAt (x, y);
        const int d = std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue());
        diff += d; far += d > 60;
    }
    diff /= 3.0 * w * h;
    std::printf ("  OpenGL against Metal: %.2f apart on average (of 255), %d pixels far apart\n", diff, far);
    APP_CHECK (diff < 4.0 && far < w * h / 100);
   #endif
}
/** The band's spots with a gobo (Head L) and the prism (Head R) on, pointing at the floor: the floor shows the gobo's
    shape where it was a plain round spot, the prism makes three, and OpenGL and Metal agree. HEDRON_3D_PICTURES=<folder>
    writes them there too (gobo-open, gobo-opengl, gobo-metal). */
void testGoboPicture (int& failures)
{
    auto show = bandShow3D (failures);
    const int hl = named (show, "Head L"), hr = named (show, "Head R");
    APP_CHECK (hl >= 0 && hr >= 0);
    if (hl < 0 || hr < 0) return;
    const auto& type = *show.typeOf (show.fixtures[(size_t) hl]);
    auto set = [&] (DmxFrame& f, int light, ChannelKind k, int v) { f[(size_t) (show.fixtures[(size_t) light].firstChannel() + type.indexOfKind (k))] = (uint8_t) v; };
    DmxFrame open {};
    for (int light : { hl, hr })
    {
        show.fixtures[(size_t) light].cal = {};
        set (open, light, ChannelKind::Dimmer, 255);
        set (open, light, ChannelKind::Pan, 128);
        set (open, light, ChannelKind::Tilt, 150);
    }
    auto withGobo = open;
    set (withGobo, hl, ChannelKind::Gobo, 18);    // the second slot: the star
    set (withGobo, hr, ChannelKind::Gobo, 42);    // the fifth: the ring
    set (withGobo, hr, ChannelKind::Prism, 20);
    const int w = 480, h = 270;
    auto picture = [&] (const DmxFrame& frame, Renderer& r, const char* name)
    {
        Scene scene;
        buildScene (show, frame, 0.0, scene);
        finishScene (scene, 0.0);
        scene.picture.camera = cameraFor (Look {}, stageSize (show.visual), (float) w, (float) h);
        juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        bool ok = false;
        {
            juce::Image::BitmapData d (img, juce::Image::BitmapData::writeOnly);
            ok = r.render (scene.picture, w, h, d.data, (size_t) d.lineStride);
        }
        if (const auto folder = juce::SystemStats::getEnvironmentVariable ("HEDRON_3D_PICTURES", {}); ok && folder.isNotEmpty())
            if (auto out = juce::File (folder).getChildFile (juce::String (name) + ".png").createOutputStream()) { out->setPosition (0); out->truncate(); juce::PNGImageFormat().writeImageToStream (img, *out); }
        return std::make_pair (ok ? img : juce::Image(), (int) scene.picture.beams.size());
    };
    std::string error;
    auto gl = createOpenGLRenderer (error);
    if (gl == nullptr) { std::printf ("  (no OpenGL here, the gobo picture isn't checked: %s)\n", error.c_str()); return; }
    const auto [a, beamsOpen] = picture (open, *gl, "gobo-open");
    const auto [b, beamsGobo] = picture (withGobo, *gl, "gobo-opengl");
    APP_CHECK (a.isValid() && b.isValid());
    APP_CHECK (beamsGobo == beamsOpen + 2);       // the prism: three beams where there was one
    if (! a.isValid() || ! b.isValid()) return;
    int changed = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        changed += std::abs (a.getPixelAt (x, y).getPerceivedBrightness() - b.getPixelAt (x, y).getPerceivedBrightness()) > 0.08f;
    std::printf ("  gobo and prism: %d pixels changed of %d\n", changed, w * h);
    APP_CHECK (changed > w * h / 200);
    // to look at (with HEDRON_3D_PICTURES): the gobos on the back wall, and a head close up
    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_3D_PICTURES", {}).isNotEmpty())
    {
        auto wall = withGobo;
        for (int light : { hl, hr }) { set (wall, light, ChannelKind::Pan, 128 + 85); set (wall, light, ChannelKind::Tilt, 128 + 30); }
        set (wall, hr, ChannelKind::Prism, 0);
        picture (wall, *gl, "gobo-wall");
        Scene scene;
        buildScene (show, withGobo, 0.0, scene);
        finishScene (scene, 0.0);
        const auto at = scene.places[(size_t) hl];
        scene.picture.camera.eye = at + V3 { 0.9f, 0.25f, 1.4f };
        scene.picture.camera.target = at;
        scene.picture.camera.fovDeg = 30.0f;
        scene.picture.workLight = 1.0f;
        juce::Image img (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        {
            juce::Image::BitmapData d (img, juce::Image::BitmapData::writeOnly);
            gl->render (scene.picture, w, h, d.data, (size_t) d.lineStride);
        }
        if (auto out = juce::File (juce::SystemStats::getEnvironmentVariable ("HEDRON_3D_PICTURES", {})).getChildFile ("head-close.png").createOutputStream())
            { out->setPosition (0); out->truncate(); juce::PNGImageFormat().writeImageToStream (img, *out); }
    }
   #if JUCE_MAC
    auto metal = Renderer::create (error);
    APP_CHECK (metal != nullptr);
    if (metal == nullptr) return;
    const auto [c, beamsMetal] = picture (withGobo, *metal, "gobo-metal");
    APP_CHECK (c.isValid() && beamsMetal == beamsGobo);
    if (! c.isValid()) return;
    double diff = 0.0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
    {
        const auto p = b.getPixelAt (x, y), q = c.getPixelAt (x, y);
        diff += std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue());
    }
    diff /= 3.0 * w * h;
    std::printf ("  gobos, OpenGL against Metal: %.2f apart on average (of 255)\n", diff);
    APP_CHECK (diff < 4.0);
   #endif
}

// the values a head whose real turn is `real` is sent to point along `want`, as aiming it by eye would leave them: whole
// steps, the way round (of the two, and the whole turns) that stays inside 0-255 nearest the middle
bool idealSent (const Fixture& f, const Calibration& real, V3 want, int& pan, int& tilt)
{
    const V3 axis = headDirection (f, 0.0f, 0.0f), across = headDirection (f, 90.0f, 90.0f), front = headDirection (f, 0.0f, 90.0f);
    const float th0 = juce::radiansToDegrees (std::acos (juce::jlimit (-1.0f, 1.0f, dot (axis, want))));
    const float ph0 = juce::radiansToDegrees (std::atan2 (dot (across, want), dot (front, want)));
    float best = 1.0e9f;
    for (int flip = 0; flip < 2; ++flip)
        for (int k = -2; k <= 2; ++k)
        {
            const float ph = ph0 + (flip != 0 ? 180.0f : 0.0f) + 360.0f * (float) k, th = flip != 0 ? -th0 : th0;
            const float lp = 128.0f + ph / real.panRange * 255.0f, lt = 128.0f + th / real.tiltRange * 255.0f;
            const float sp = real.panInvert ? 255.0f - lp + (float) real.panOffset : lp + (float) real.panOffset;
            const float st = real.tiltInvert ? 255.0f - lt + (float) real.tiltOffset : lt + (float) real.tiltOffset;
            if (sp < 0.0f || sp > 255.0f || st < 0.0f || st > 255.0f) continue;
            if (const float cost = std::abs (sp - 128.0f) + std::abs (st - 128.0f); cost < best)
            {
                best = cost;
                pan = juce::roundToInt (sp);
                tilt = juce::roundToInt (st);
            }
        }
    return best < 1.0e8f;
}

float degreesApart (V3 a, V3 b) { return juce::radiansToDegrees (std::acos (juce::jlimit (-1.0f, 1.0f, dot (norm (a), norm (b))))); }

// the most the stage view (drawing the looks with `fitted`) and the real head (turning as `real` says, sent what
// `fitted` sends) point apart, over the looks' usual span
float worstApart (const Fixture& f, const Calibration& fitted, const Calibration& real)
{
    float worst = 0.0f;
    for (int lp = 64; lp <= 192; lp += 16)
        for (int lt = 64; lt <= 192; lt += 16)
        {
            const auto a = headAngles (fitted, lp, lt);
            const float sp = (float) fitted.sentPan ((float) lp), st = (float) fitted.sentTilt ((float) lt);
            const V3 seen = headDirection (f, (real.lookForSentPan (sp) - 128.0f) / 255.0f * real.panRange,
                                              (real.lookForSentTilt (st) - 128.0f) / 255.0f * real.tiltRange);
            worst = juce::jmax (worst, degreesApart (headDirection (f, a.pan, a.tilt), seen));
        }
    return worst;
}

void testHeadFit (int& failures)
{
    auto show = bandShow3D (failures);
    const int h = named (show, "Head L");
    APP_CHECK (h >= 0);
    if (h < 0) return;
    using V = HeadFit::Verdict;
    auto head = show.fixtures[(size_t) h];
    const auto& type = *show.typeOf (head);
    const auto size = stageSize (show.visual);
    // hanging over the stage, left of the middle; the set-up's numbers as they start (540 and 270, nothing shifted)
    head.aim = 0.0f; head.y = 0.15f; head.onStand = false; head.depth = 0.52f; head.behindDrums = false;
    head.cal = {};
    const V3 place = placeOf (head, type, size);
    Calibration real;   // how the real head turns
    real.panRange = 530.0f; real.tiltRange = 262.0f; real.panOffset = 9; real.tiltInvert = true; real.tiltOffset = -6;
    const std::vector<std::pair<juce::String, V3>> spotsAt {
        { "Singer", { -0.6f, 1.6f, -1.0f } }, { "Drummer", { 0.0f, 1.0f, -3.8f } }, { "Guitar L", { -2.2f, 1.3f, -1.6f } }, { "Guitar R", { 2.0f, 1.3f, -1.6f } } };
    auto aimed = [&] (const Fixture& f, const Calibration& truth, int noise, int count = 4)
    {
        std::vector<HeadFitSpot> out;
        const V3 from = placeOf (f, type, size);
        for (int i = 0; i < count && i < (int) spotsAt.size(); ++i)
        {
            int p = 0, t = 0;
            APP_CHECK (idealSent (f, truth, norm (spotsAt[(size_t) i].second - from), p, t));
            HeadFitSpot sp;
            sp.name = spotsAt[(size_t) i].first;
            sp.at = spotsAt[(size_t) i].second;
            sp.pan = (float) (p + noise * ((i * 7) % 3 - 1));      // (a step off, this way or that, or not)
            sp.tilt = (float) (t + noise * ((i * 5 + 1) % 3 - 1));
            out.push_back (sp);
        }
        return out;
    };

    // known turn -> the aims it leaves -> worked out again: the stage view and the real head agree
    auto fit = fitHead (head, type, size, aimed (head, real, 0));
    APP_CHECK (fit.verdict == V::good);
    APP_CHECK (fit.spots == 4);
    APP_CHECK (fit.rms < 1.5f);
    APP_CHECK (fit.panRangeFound && fit.tiltRangeFound);
    APP_CHECK (std::abs (fit.cal.panRange - 530.0f) < 20.0f);
    APP_CHECK (std::abs (fit.cal.tiltRange - 262.0f) < 12.0f);
    APP_CHECK (! fit.cal.panInvert);
    APP_CHECK (fit.cal.panCentre == 128 && fit.cal.tiltCentre == 128);
    APP_CHECK (worstApart (head, fit.cal, real) < 2.5f);
    APP_CHECK (worstApart (head, head.cal, real) > 5.0f);       // (and it was off before)

    // aimed a step off here and there: still within a few degrees
    fit = fitHead (head, type, size, aimed (head, real, 1));
    APP_CHECK (fit.verdict == V::good);
    APP_CHECK (worstApart (head, fit.cal, real) < 4.0f);

    // a head whose pan goes the other way round (mirrored in its own menu): found
    auto mirrored = real;
    mirrored.panInvert = true; mirrored.panOffset = -3;
    fit = fitHead (head, type, size, aimed (head, mirrored, 0));
    APP_CHECK (fit.verdict == V::good);
    APP_CHECK (fit.cal.panInvert && fit.panInvertFound);
    APP_CHECK (worstApart (head, fit.cal, mirrored) < 2.5f);

    // a head standing on the floor, with Up (straight up, a direction) as one of its spots
    {
        auto floorHead = head;
        floorHead.aim = 180.0f; floorHead.y = 0.86f; floorHead.depth = 0.36f;
        Calibration truth;
        truth.panRange = 545.0f; truth.tiltRange = 185.0f; truth.panOffset = -11; truth.tiltOffset = 4;
        auto spots = aimed (floorHead, truth, 0, 3);
        int p = 0, t = 0;
        APP_CHECK (idealSent (floorHead, truth, { 0.0f, 1.0f, 0.0f }, p, t));
        HeadFitSpot up; up.name = "Up"; up.at = { 0.0f, 1.0f, 0.0f }; up.direction = true; up.pan = (float) p; up.tilt = (float) t;
        spots.push_back (up);
        fit = fitHead (floorHead, type, size, spots);
        APP_CHECK (fit.verdict == V::good);
        APP_CHECK (worstApart (floorHead, fit.cal, truth) < 2.5f);
    }

    // too few spots
    fit = fitHead (head, type, size, aimed (head, real, 0, 2));
    APP_CHECK (fit.verdict == V::tooFew);
    APP_CHECK (fit.cal.panOffset == head.cal.panOffset && fit.cal.panRange == head.cal.panRange);

    // three spots in a line from the head: one direction, nothing to tell
    {
        std::vector<HeadFitSpot> line;
        const V3 d = norm (spotsAt[0].second - place);
        int p = 0, t = 0;
        APP_CHECK (idealSent (head, real, d, p, t));
        for (float m : { 1.5f, 2.5f, 3.5f })
        {
            HeadFitSpot sp; sp.name = "On the line"; sp.at = place + d * m; sp.pan = (float) p; sp.tilt = (float) t;
            line.push_back (sp);
        }
        APP_CHECK (fitHead (head, type, size, line).verdict == V::unclear);
        // two of them in a line (the same direction twice) and one elsewhere: the ranges can't be told, the offsets can
        Calibration rangesKnown;
        rangesKnown.panOffset = 9; rangesKnown.tiltInvert = true; rangesKnown.tiltOffset = -6;
        auto two = aimed (head, rangesKnown, 0, 2);
        HeadFitSpot again = two[0]; again.name = "Singer again"; again.at = place + (two[0].at - place) * 1.6f;
        two.push_back (again);
        fit = fitHead (head, type, size, two);
        APP_CHECK (fit.verdict == V::good);
        // (whether it dares the ranges too is on the edge here: two ways give just enough numbers, and the Mac, Windows
        // and Linux compilers land on either side; what counts is that the head then points right)
        APP_CHECK (worstApart (head, fit.cal, rangesKnown) < 2.5f);
    }

    // a spot the stage view has in the wrong place (the guitarist 1.5 m further out than they stand): the spots don't agree
    {
        auto spots = aimed (head, real, 0);
        spots[2].at = spots[2].at + V3 { -1.5f, 0.0f, 0.0f };
        fit = fitHead (head, type, size, spots);
        APP_CHECK (fit.verdict == V::poor);
        APP_CHECK (fit.worst > 4.0f);
    }

    // in the show: aimed by eye at the band's spots with the starting numbers, worked out, put in: the aims keep landing
    // where they were aimed (what's sent stays), and the stage view now draws them there too
    {
        auto& f = show.fixtures[(size_t) h];
        f.aim = 0.0f; f.y = 0.15f; f.onStand = false; f.depth = 0.52f; f.behindDrums = false;
        f.cal = {};
        const juce::StringArray names { "Singer", "Drummer", "Guitar L", "Guitar R" };
        std::map<juce::String, V3> places;
        std::map<juce::String, std::pair<int, int>> sent;
        for (const auto& name : names)
        {
            V3 at; bool direction = false;
            APP_CHECK (spotPlace (show, name, at, direction) && ! direction);
            int p = 0, t = 0;
            APP_CHECK (idealSent (f, real, norm (at - place), p, t));
            show.setAim (h, name, { juce::roundToInt (f.cal.lookForSentPan ((float) p)), juce::roundToInt (f.cal.lookForSentTilt ((float) t)) });
            places[name] = at;
            sent[name] = { p, t };
        }
        V3 at; bool direction = false;
        APP_CHECK (spotPlace (show, "Up", at, direction) && direction);
        APP_CHECK (! spotPlace (show, "Audience", at, direction) && ! spotPlace (show, "Floor", at, direction));
        const auto spots = headFitSpots (show, h);
        APP_CHECK (spots.size() == 4);            // (Up: it hangs; Audience, Floor: no place to go by; none aimed anyway)
        fit = fitHead (f, type, size, spots);
        APP_CHECK (fit.verdict == V::good);
        const auto before = f.cal;
        f.cal = fit.cal;
        show.keepAims (h, before);
        for (const auto& name : names)
        {
            const auto aim = show.aimFor (h, name);
            APP_CHECK (std::abs (f.cal.sentPan ((float) aim.pan) - sent[name].first) <= 1);
            APP_CHECK (std::abs (f.cal.sentTilt ((float) aim.tilt) - sent[name].second) <= 1);
            const auto a = headAngles (f.cal, aim.pan, aim.tilt);
            APP_CHECK (degreesApart (headDirection (f, a.pan, a.tilt), places[name] - place) < 3.0f);
        }
    }
}
} // namespace

void runStage3DTests (int& failures)
{
    std::printf ("3D stage...\n");
    testHeads (failures);
    testHeadFit (failures);
    testPlaces (failures);
    testCameras (failures);
    testDragging (failures);
    testScene (failures);
    testEditing (failures);
    testLogo (failures);
    testBand (failures);
    testWheels (failures);
    testPicture (failures);
    testGoboPicture (failures);
}
