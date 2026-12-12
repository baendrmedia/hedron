#include "Visualizer.h"
#include <map>
#include "HostText.h"
#include "LookPreview.h"
#include "ReaperBridge.h"

namespace sl::ui
{

Visualizer::Visualizer (HedronProcessor& p, UiState& s) : processor (p), state (s)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false);   // (only while lights are being moved: then its keys are Blender's)
    markTrueColour (*this);   // the light colours as they are: no scanlines or tint from the CRT overlay
    setTitle ("Lights on stage");

    static const char* const names[] = { "Audience", "Drummer", "Side", "Top", "Fly" };
    static const char* const tips[] = { "The stage as the audience sees it.", "Out over the band, from behind the drummer.", "From the side.", "From above: easiest for moving lights.",
                                        "The camera goes slowly round the stage by itself, until you turn it or pick a view." };
    for (int i = 0; i < 5; ++i)
    {
        auto& b = viewButtons[(size_t) i];
        b.setButtonText (names[i]);
        b.setTooltip (tips[i]);
        b.onClick = [this, i] { if (i == 4) setFlying (! flying); else showView ((stage3d::View) i); };
        addChildComponent (b);
    }
    flatButton.setTooltip ("The stage view flat, from the front.");
    deepButton.setTooltip ("The stage view in 3D: drag to look around, scroll to come closer.");
    for (auto* b : { &flatButton, &deepButton })
    {
        b->onClick = [this, b]
        {
            threeD() = b == &deepButton;
            failed3D = false;
            uiSettings().setValue ("stage3D", threeD());
            updateButtons();
            repaint();
        };
        addChildComponent (*b);
    }
    moveButton.setTooltip ("Move and point the lights, as in Blender: G moves, R turns, T points at the mouse. The same switch as Edit layout on "
                           "the Lights tab.");
    moveButton.onClick = [this]
    {
        processor.editShow ([on = ! editing()] (Show& s) { s.visual.editLayout = on; });
        updateButtons();
        repaint();
        if (editing()) grabKeyboardFocus();
    };
    {
        static const char* const words[] = { "Move", "Rotate", "Point" };
        static const char* const about[] = { "Drag the lights, or an arrow for one direction. Key: G (then X, Y or Z).",
                                             "Drag a ring to turn the beam, or the yellow dot to swing it. Key: R (then X, Y or Z; twice to swing).",
                                             "Press where the light should go: the singer, the drums, the floor, the wall. Key: T." };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = toolButtons[(size_t) i];
            b.setButtonText (words[i]);
            b.setTooltip (about[i]);
            b.onClick = [this, i] { useTool ((Tool) i); };
            addChildComponent (b);
        }
        mirrorButton.setTooltip ("The light on the other side of the stage (the same kind, in the same place) does the same, mirrored.");
        mirrorButton.setClickingTogglesState (true);
        mirrorButton.onClick = [this] { grabKeyboardFocus(); repaint(); };
        addChildComponent (mirrorButton);
    }
    addChildComponent (moveButton);
    updateButtons();
}

bool& Visualizer::threeD() { static bool on = uiSettings().getBoolValue ("stage3D", false); return on; }

Visualizer::Look Visualizer::lookFor (const FixtureType& t, const Fixture& f, const DmxFrame& frame, double time)
{
    return lightLook (t, f, frame, time);
}

juce::Point<float> Visualizer::fixturePos (const Fixture& f) const
{
    auto area = getLocalBounds().toFloat().reduced (20.0f);
    return { area.getX() + f.x * area.getWidth(), area.getY() + f.y * area.getHeight() };
}

float Visualizer::fixtureRadius (const Fixture& f, const VisualSettings& vs) const
{
    return 11.0f * f.size * vs.fixtureSize * juce::jlimit (0.6f, 1.6f, (float) getHeight() / 500.0f);
}

/** A simple drum kit seen from the front: kick, toms, snare, hi-hat, crash and ride. */
/** The drum kit, seen from the audience, drawn flat like the rest of the stage view: dark bodies outlined in the
    stage light's colour (`rim`), hoops and lugs as lines, cymbals on boom stands, the kick's front head (with the
    band's logo when there is one). `lit`: how much light there is (0-1). */
static void drawDrumKit (juce::Graphics& g, juce::Point<float> base, float s, juce::Colour rim, float lit, const juce::Image& logo, bool leftHanded)
{
    const float x = base.x, y = base.y;
    const float lw = juce::jmax (1.1f, 1.4f * s);
    lit = juce::jlimit (0.0f, 1.0f, lit);

    const auto body = juce::Colour (0xff18191e);
    const auto headFill = juce::Colour (0xff22242b);
    const auto line = rim;                               // outlines
    const auto detail = rim.withMultipliedAlpha (0.55f); // hoops, lugs, stands

    auto tripod = [&] (float sx, float top, float spread = 12.0f)
    {
        g.setColour (detail);
        g.drawLine (sx, top, sx, y - 11 * s, lw);
        g.drawLine (sx, y - 11 * s, sx - spread * s, y, lw);
        g.drawLine (sx, y - 11 * s, sx + spread * s, y, lw);
    };

    // a cymbal: a thin disc seen a little from above, with its bell
    auto cymbal = [&] (float cx, float cy, float w, float tilt)
    {
        const float h = w * 0.15f;
        const auto t = juce::AffineTransform::rotation (tilt).translated (cx, cy);
        juce::Path disc;
        disc.addEllipse (-w / 2, -h / 2, w, h);
        disc.applyTransform (t);
        g.setColour (rim.interpolatedWith (juce::Colour (0xffb89a4a), 0.4f).withMultipliedAlpha (0.35f));
        g.fillPath (disc);
        g.setColour (line);
        g.strokePath (disc, juce::PathStrokeType (lw));
        juce::Path bell;
        bell.addEllipse (-w * 0.08f, -h * 0.5f, w * 0.16f, h * 0.6f);
        bell.applyTransform (t);
        g.setColour (detail);
        g.strokePath (bell, juce::PathStrokeType (lw * 0.8f));
    };

    // a boom stand: up from the floor, an arm across to the cymbal
    auto boom = [&] (float footX, float cx, float cy)
    {
        const float elbow = cy + 26 * s;
        tripod (footX, elbow, 14.0f);
        g.setColour (detail);
        g.drawLine (footX, elbow, cx, cy + 2 * s, lw);
    };

    // a drum as the audience sees it: tilted toward the drummer, so its top head faces away (only the hoop's edge
    // shows, curving up) and its bottom head shows below. eTop / eBottom: how open the two ellipses look.
    auto drum = [&] (float cx, float topY, float w, float h, float eTop, float eBottom, bool bottomHead)
    {
        const float et = w * eTop, eb = w * eBottom;
        const float l = cx - w / 2, r = cx + w / 2, bottomY = topY + h;
        juce::Path shellPath;
        shellPath.startNewSubPath (l, topY);
        shellPath.addCentredArc (cx, topY, w / 2, et, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, false);
        shellPath.lineTo (r, bottomY);
        shellPath.addCentredArc (cx, bottomY, w / 2, eb, 0.0f, juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi * 3.0f, false);
        shellPath.closeSubPath();
        g.setColour (body);
        g.fillPath (shellPath);
        g.setColour (line);
        g.strokePath (shellPath, juce::PathStrokeType (lw));
        // lugs: short lines across the shell
        g.setColour (detail);
        for (int i = 0; i < 5; ++i)
        {
            const float lx = cx + std::sin ((i - 2) * 0.62f) * w * 0.4f;
            const float lh = juce::jmin (h * 0.3f, 6.0f * s);
            g.drawLine (lx, topY + h * 0.45f - lh / 2, lx, topY + h * 0.45f + lh / 2, lw);
        }
        if (bottomHead)
        {
            const auto head = juce::Rectangle<float> (w, 2 * eb).withCentre ({ cx, bottomY });
            g.setColour (headFill);
            g.fillEllipse (head);
            g.setColour (line);
            g.drawEllipse (head, lw);
        }
    };

    // a right-handed drummer seen from the audience: hi-hat, snare and the small tom on the right, floor tom and
    // ride on the left. Everything but the kick (whose logo mustn't turn round) is drawn mirrored for that.
    g.saveState();
    if (! leftHanded) g.addTransform (juce::AffineTransform::scale (-1.0f, 1.0f, x, 0.0f));

    // --- behind the drums: cymbals on their stands
    boom (x - 112 * s, x - 96 * s, y - 136 * s);  cymbal (x - 96 * s, y - 136 * s, 66 * s, -0.16f);   // crash
    boom (x + 118 * s, x + 102 * s, y - 122 * s);  cymbal (x + 102 * s, y - 122 * s, 76 * s, 0.12f);   // ride
    tripod (x - 122 * s, y - 92 * s, 13.0f);                                                            // hi-hat
    cymbal (x - 122 * s, y - 96 * s, 46 * s, 0.0f);
    cymbal (x - 122 * s, y - 91 * s, 46 * s, 0.0f);

    // floor tom on its legs, snare on its stand
    g.setColour (detail);
    for (float dx : { -20.0f, 20.0f })
        g.drawLine (x + (76 + dx) * s, y - 46 * s, x + (76 + dx * 1.25f) * s, y, lw);
    drum (x + 76 * s, y - 88 * s, 54 * s, 44 * s, 0.07f, 0.05f, false);   // floor tom: level
    tripod (x - 76 * s, y - 58 * s, 13.0f);
    drum (x - 76 * s, y - 74 * s, 48 * s, 15 * s, 0.07f, 0.12f, true);    // snare: a little toward the drummer

    // rack toms on a post from the kick
    g.setColour (detail);
    g.drawLine (x, y - 86 * s, x, y - 98 * s, lw * 1.6f);
    g.drawLine (x, y - 98 * s, x - 22 * s, y - 104 * s, lw * 1.2f);
    g.drawLine (x, y - 98 * s, x + 22 * s, y - 106 * s, lw * 1.2f);
    drum (x - 24 * s, y - 120 * s, 36 * s, 24 * s, 0.1f, 0.24f, true);   // rack toms: tilted toward the drummer
    drum (x + 23 * s, y - 123 * s, 40 * s, 27 * s, 0.1f, 0.24f, true);
    g.restoreState();

    // the kick drum, its front head facing the audience
    const float R = 44 * s;
    const juce::Point<float> kc (x, y - R);
    g.setColour (detail);
    g.drawLine (x - R * 0.8f, y - R * 0.35f, x - R * 1.2f, y, lw * 1.2f);   // spurs
    g.drawLine (x + R * 0.8f, y - R * 0.35f, x + R * 1.2f, y, lw * 1.2f);
    const auto hoop = juce::Rectangle<float> (2 * R, 2 * R).withCentre (kc);
    g.setColour (body);
    g.fillEllipse (hoop);
    g.setColour (line);
    g.drawEllipse (hoop, lw * 1.2f);
    // the claws round the hoop
    g.setColour (detail);
    for (int i = 0; i < 10; ++i)
    {
        const float a = (float) i / 10.0f * juce::MathConstants<float>::twoPi + 0.31f;
        const auto p = kc + juce::Point<float> (std::cos (a), std::sin (a)) * (R * 0.93f);
        g.fillEllipse (juce::Rectangle<float> (R * 0.06f, R * 0.06f).withCentre (p));
    }
    const float hr = R * 0.86f;
    const auto headRect = juce::Rectangle<float> (2 * hr, 2 * hr).withCentre (kc);
    g.setColour (headFill);
    g.fillEllipse (headRect);
    if (logo.isValid())
    {
        // the band's logo on the front head, as big as fits
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addEllipse (headRect.reduced (hr * 0.04f));
        g.reduceClipRegion (clip);
        const auto area = headRect.reduced (hr * 0.2f);
        const float scale = juce::jmin (area.getWidth() / (float) logo.getWidth(), area.getHeight() / (float) logo.getHeight());
        const auto dest = juce::Rectangle<float> (logo.getWidth() * scale, logo.getHeight() * scale).withCentre (kc);
        g.setOpacity (juce::jlimit (0.45f, 1.0f, 0.45f + 0.6f * lit));
        g.drawImage (logo, dest, juce::RectanglePlacement::stretchToFit);
    }
    else
    {
        // a port hole, as on most kick front heads
        g.setColour (detail);
        g.drawEllipse (juce::Rectangle<float> (hr * 0.3f, hr * 0.3f).withCentre (kc + juce::Point<float> (hr * 0.42f, hr * 0.38f)), lw);
    }
    g.setColour (line);
    g.drawEllipse (headRect, lw);
}

/** Half length / half thickness of a bar body, before rotation. */
/** A light's glow in its colour: full in the middle, nothing at the edge, straight down between (as the round
    gradient it stands in for), drawn at the glow's opacity. A picture per colour (close colours share one), made once:
    a gradient, or a mask filled through, cost the stage view most of its time. */
static const juce::Image& glowDot (juce::Colour colour)
{
    static std::map<juce::uint32, juce::Image> made;
    const juce::uint32 key = colour.getARGB() | 0xff000000u;
    if (auto it = made.find (key & 0xfff8f8f8u); it != made.end()) return it->second;
    if (made.size() > 256) made.clear();
    const juce::Colour base (key & 0xfff8f8f8u);
    constexpr int n = 96;
    juce::Image im (juce::Image::ARGB, n, n, true);
    {
        juce::Image::BitmapData d (im, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                const float dx = (float) x + 0.5f - n * 0.5f, dy = (float) y + 0.5f - n * 0.5f;
                d.setPixelColour (x, y, base.withAlpha (juce::jmax (0.0f, 1.0f - std::sqrt (dx * dx + dy * dy) / (n * 0.5f))));
            }
    }
    return made[key & 0xfff8f8f8u] = im;
}

static juce::Point<float> barHalfExtent (float r) { return { r * 3.0f, r * 0.55f }; }

/** How far the (rotated) body reaches below and above its centre. */
static float bodyHalfHeight (const FixtureType& t, const Fixture& f, float r)
{
    if (t.shape != FixtureShape::Bar) return r;
    const auto e = barHalfExtent (r);
    const float a = juce::degreesToRadians (f.rotation);
    return std::abs (std::sin (a)) * e.x + std::abs (std::cos (a)) * e.y;
}

void Visualizer::paint (juce::Graphics& g)
{
    if (wants3D() && paint3D (g)) return;
    paintFront (g);
    if (failed3D && threeD())
    {
        g.setColour (colours::text);
        g.setFont (fonts::mono (12.0f));
        g.drawFittedText ("The 3D view doesn't work here" + (whyNo3D.isNotEmpty() ? ": " + whyNo3D : juce::String()) + ". Press 3D to try again.",
                          getLocalBounds().reduced (8).removeFromBottom (32), juce::Justification::bottomLeft, 2);
    }
}

void Visualizer::refreshLogo (const VisualSettings& vs)
{
    if (vs.kickLogo == kickLogoSource) return;
    // the band's logo, decoded once
    kickLogoSource = vs.kickLogo;
    juce::MemoryOutputStream png;
    kickLogo = juce::Base64::convertFromBase64 (png, vs.kickLogo) ? juce::ImageFileFormat::loadFrom (png.getData(), png.getDataSize())
                                                                 : juce::Image();
    static int version = 0;
    scene.logo = stage3d::logoFor (kickLogo, ++version);
}

const Show& Visualizer::paintCopy()
{
    // what a picture needs of the show, copied under the lock in a moment; the painting then goes on without it (painting
    // under it, a few ms on Linux's software painter, kept the light engine from working out the lights meanwhile)
    processor.readShow ([this] (const Show& s)
    {
        paintShow.visual = s.visual;
        paintShow.fixtures = s.fixtures;
        paintShow.types = s.types;
    });
    return paintShow;
}

void Visualizer::paintFront (juce::Graphics& g)
{
    const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const auto bounds = getLocalBounds().toFloat();

    ([&] (const Show& show)
    {
        const auto& vs = show.visual;
        const float floorY = bounds.getY() + bounds.getHeight() * 0.78f;
        // the ground and the floor: a picture made once for this size and these colours (gradients over the whole
        // view, every frame, were a good part of its time)
        const float px = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const int pw = juce::jmax (1, juce::roundToInt (bounds.getWidth() * px)), ph = juce::jmax (1, juce::roundToInt (bounds.getHeight() * px));
        if (const auto key = juce::String (pw) + "x" + juce::String (ph) + vs.background.toString() + vs.floor.toString(); key != groundKey || ! groundPicture.isValid())
        {
            groundKey = key;
            groundPicture = juce::Image (juce::Image::RGB, pw, ph, false);
            juce::Graphics pg (groundPicture);
            pg.addTransform (juce::AffineTransform::scale (px).translated (-bounds.getX() * px, -bounds.getY() * px));
            pg.fillAll (vs.background);
            pg.setGradientFill (juce::ColourGradient (vs.floor.darker (0.4f), 0, floorY, vs.floor, 0, bounds.getBottom(), false));
            pg.fillRect (bounds.withTop (floorY));
        }
        g.setOpacity (1.0f);
        g.drawImage (groundPicture, bounds);

        // haze level from hazers + the global boost
        float haze = vs.hazeBoost;
        for (auto& f : show.fixtures)
            if (auto* t = show.typeOf (f); t != nullptr && t->shape == FixtureShape::Haze)
                haze += 0.7f * lookFor (*t, f, frame, time).intensity;
        haze = juce::jlimit (0.0f, 1.0f, haze);

        if (vs.showTruss && std::any_of (show.fixtures.begin(), show.fixtures.end(), [] (const Fixture& f) { return ! f.onStand; }))
        {
            // a truss line through every row of fixtures
            std::vector<float> rows;
            for (auto& f : show.fixtures)
            {
                if (f.onStand) continue;
                auto y = fixturePos (f).y;
                if (std::none_of (rows.begin(), rows.end(), [y] (float r) { return std::abs (r - y) < 6.0f; }))
                    rows.push_back (y);
            }
            g.setColour (vs.truss);
            for (auto y : rows)
                if (y < floorY - 30.0f)
                    g.fillRect (bounds.getX() + 10.0f, y - 14.0f * vs.fixtureSize, bounds.getWidth() - 20.0f, 4.0f);
        }

        std::vector<Look> looks;
        looks.reserve (show.fixtures.size());
        for (auto& f : show.fixtures)
            looks.push_back (show.typeOf (f) ? lookFor (*show.typeOf (f), f, frame, time) : Look {});

        // beams first, so fixtures sit on top
        if (vs.showBeams)
        {
            for (size_t i = 0; i < show.fixtures.size(); ++i)
            {
                auto& f = show.fixtures[i];
                auto& lk = looks[i];
                if (! lk.hasBeam || lk.intensity <= 0.01f || f.faceAudience || f.faceBand) continue;

                const auto o = fixturePos (f);
                const float rad = juce::degreesToRadians (lk.angle);
                const juce::Point<float> dir (std::sin (rad), std::cos (rad));
                const float len = vs.beamLength * bounds.getHeight() * lk.reach * (show.typeOf (f)->shape == FixtureShape::Wash ? 0.8f : 1.0f);
                const float spread = vs.beamWidth * f.beamWidth * (show.typeOf (f)->shape == FixtureShape::Wash ? 1.6f : 1.0f);
                const juce::Point<float> n (-dir.y, dir.x);
                const auto end = o + dir * len;
                const float r0 = fixtureRadius (f, vs) * 0.6f;
                const float r1 = len * spread * 0.5f;

                juce::Path beam;
                if (show.typeOf (f)->shape == FixtureShape::Bar)
                {
                    const float halfW = fixtureRadius (f, vs) * 2.6f;
                    beam.startNewSubPath (o + n * halfW);
                    beam.lineTo (end + n * (halfW + r1 * 0.6f));
                    beam.lineTo (end - n * (halfW + r1 * 0.6f));
                    beam.lineTo (o - n * halfW);
                }
                else
                {
                    beam.startNewSubPath (o + n * r0);
                    beam.lineTo (end + n * r1);
                    beam.lineTo (end - n * r1);
                    beam.lineTo (o - n * r0);
                }
                beam.closeSubPath();

                const float alpha = lk.intensity * (0.12f + 0.45f * haze);
                g.setGradientFill (juce::ColourGradient (lk.colour.withAlpha (alpha), o, lk.colour.withAlpha (0.0f), end, false));
                g.fillPath (beam);

                // pool of light where the beam reaches the floor
                if (end.y >= floorY - 4.0f)
                {
                    const float pr = r1 * 1.1f;
                    auto pool = juce::Rectangle<float> (pr * 2.0f, pr * 0.5f).withCentre ({ end.x, juce::jmin (end.y, bounds.getBottom() - pr * 0.25f) });
                    g.setGradientFill (juce::ColourGradient (lk.colour.withAlpha (0.45f * lk.intensity), pool.getCentre(),
                                                             lk.colour.withAlpha (0.0f), pool.getCentre().translated (pr, 0), true));
                    g.fillEllipse (pool);
                }
            }
        }

        // haze overlay
        if (haze > 0.05f)
        {
            // (as a picture at full haze, drawn at the haze's opacity: the same, far cheaper)
            if (const auto key = juce::String (pw) + "x" + juce::String (ph); key != hazeKey || ! hazePicture.isValid())
            {
                hazeKey = key;
                hazePicture = juce::Image (juce::Image::ARGB, pw, ph, true);
                juce::Graphics pg (hazePicture);
                pg.addTransform (juce::AffineTransform::scale (px).translated (-bounds.getX() * px, -bounds.getY() * px));
                pg.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.0f), 0, bounds.getY(),
                                                          juce::Colours::white.withAlpha (0.05f), 0, floorY, false));
                pg.fillRect (bounds);
            }
            g.setColour (juce::Colours::black.withAlpha (haze));
            g.drawImage (hazePicture, bounds);
        }

        // stands
        for (auto& f : show.fixtures)
        {
            auto* t = show.typeOf (f);
            if (! f.onStand || t == nullptr) continue;
            const auto c = fixturePos (f);
            const float r = fixtureRadius (f, vs);
            const float top = c.y + bodyHalfHeight (*t, f, r);
            const float foot = juce::jmax (top + 10.0f, floorY + (bounds.getBottom() - floorY) * 0.35f);
            const float spread = r * 1.8f;
            g.setColour (vs.truss.brighter (0.1f));
            g.drawLine (c.x, top, c.x, foot - r * 0.9f, 3.0f);
            g.drawLine (c.x, foot - r * 0.9f, c.x - spread, foot, 2.5f);
            g.drawLine (c.x, foot - r * 0.9f, c.x + spread, foot, 2.5f);
            g.drawLine (c.x, foot - r * 0.9f, c.x, foot, 2.5f);
        }

        // fixtures: the ones behind the drum kit first, then the kit, then the rest
        auto drawFixtures = [&] (bool behindKit)
        {
            for (size_t i = 0; i < show.fixtures.size(); ++i)
            {
                if (show.fixtures[i].behindDrums != behindKit) continue;
                auto& f = show.fixtures[i];
                auto* t = show.typeOf (f);
                if (t == nullptr) continue;
                auto& lk = looks[i];

                const auto c = fixturePos (f);
                const float r = fixtureRadius (f, vs);
                const auto litFront = lk.colour.withMultipliedBrightness (0.25f + 0.75f * lk.intensity);
                // facing the band, we see its back: the housing stays dark, a rim of its light shows round it
                const auto lit = f.faceBand ? juce::Colour (0xff2a2c33) : litFront;

                const float rot = juce::degreesToRadians (f.rotation);
                const juce::Point<float> axis (std::cos (rot), std::sin (rot));

                // glow
                if (lk.intensity > 0.01f && vs.glow > 0.0f && lk.hasBeam)
                {
                    const float boost = f.faceAudience ? 1.5f : f.faceBand ? 0.4f : 1.0f;   // from behind: only a little spill
                    const float gr = r * (2.0f + 3.0f * vs.glow) * boost;
                    const float alpha = juce::jmin (1.0f, 0.6f * lk.intensity * vs.glow * boost);

                    std::vector<juce::Point<float>> centres { c };
                    if (t->shape == FixtureShape::Bar)
                    {
                        centres.clear();
                        const float half = barHalfExtent (r).x;
                        for (int k = 0; k < 5; ++k)
                            centres.push_back (c + axis * juce::jmap ((float) k, 0.0f, 4.0f, -half, half));
                    }
                    const float a = centres.size() > 1 ? alpha * 0.55f : alpha;
                    const float rr = centres.size() > 1 ? gr * 0.75f : gr;
                    // one soft round picture, tinted: the same as a round gradient from the middle out, far cheaper
                    const auto& dot = glowDot (lk.colour);
                    g.setColour (juce::Colours::black.withAlpha (a));   // (the picture drawn at this opacity)
                    for (auto p : centres)
                        g.drawImage (dot, juce::Rectangle<float> (rr * 2, rr * 2).withCentre (p), juce::RectanglePlacement::stretchToFit, false);

                    if (f.faceAudience)
                    {
                        // light spilling onto the floor in front of it
                        const float pr = gr * 1.4f;
                        auto pool = juce::Rectangle<float> (pr * 2.0f, pr * 0.45f).withCentre ({ c.x, floorY + (bounds.getBottom() - floorY) * 0.3f });
                        g.setGradientFill (juce::ColourGradient (lk.colour.withAlpha (0.3f * lk.intensity), pool.getCentre(),
                                                                 lk.colour.withAlpha (0.0f), pool.getCentre().translated (pr, 0), true));
                        g.fillEllipse (pool);
                    }
                }

                g.saveState();
                if (f.rotation != 0.0f)
                    g.addTransform (juce::AffineTransform::rotation (rot, c.x, c.y));

                g.setColour (juce::Colour (0xff22242a));
                switch (t->shape)
                {
                    case FixtureShape::Bar:
                    {
                        const auto e = barHalfExtent (r);
                        auto body = juce::Rectangle<float> (e.x * 2.0f, e.y * 2.0f).withCentre (c);
                        g.fillRoundedRectangle (body, 3.0f);
                        g.setColour (lk.intensity > 0.01f ? lit : juce::Colour (0xff3a3d45));
                        auto cells = body.reduced (2.5f);
                        const int n = 12;
                        const float cw = cells.getWidth() / (float) n;
                        for (int k = 0; k < n; ++k)
                            g.fillRect (cells.getX() + (float) k * cw + 0.5f, cells.getY(), cw - 1.0f, cells.getHeight());
                        break;
                    }
                    case FixtureShape::Strobe:
                    {
                        auto body = juce::Rectangle<float> (r * 3.6f, r * 1.6f).withCentre (c);
                        g.fillRoundedRectangle (body, 3.0f);
                        g.setColour (lk.intensity > 0.01f ? juce::Colours::white.withAlpha (lk.intensity) : juce::Colour (0xff3a3d45));
                        g.fillRoundedRectangle (body.reduced (3.0f), 2.0f);
                        break;
                    }
                    case FixtureShape::MovingHead:
                    {
                        // base/yoke on the side away from where it points by default: above when hung, below when standing
                        const float baseRad = juce::degreesToRadians (f.aim);
                        const juce::Point<float> baseDir (-std::sin (baseRad), -std::cos (baseRad));
                        const auto yoke = c + baseDir * r * 1.0f;
                        g.fillRoundedRectangle (juce::Rectangle<float> (r * 2.4f, r * 0.9f).withCentre (yoke), 2.0f);
                        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
                        const float rad = juce::degreesToRadians (lk.angle);
                        auto lens = c + juce::Point<float> (std::sin (rad), std::cos (rad)) * r * 0.45f;
                        g.setColour (lk.intensity > 0.01f ? lit : juce::Colour (0xff3a3d45));
                        g.fillEllipse (juce::Rectangle<float> (r * 1.1f, r * 1.1f).withCentre (lens));
                        break;
                    }
                    case FixtureShape::Haze:
                    {
                        auto body = juce::Rectangle<float> (r * 2.6f, r * 1.6f).withCentre (c);
                        g.fillRoundedRectangle (body, 3.0f);
                        g.setColour (juce::Colour (0xff3a3d45).interpolatedWith (juce::Colour (0xffc0c8d8), lk.intensity));
                        g.fillRect (body.reduced (r * 0.4f, r * 0.55f));
                        break;
                    }
                    case FixtureShape::Wash:
                    case FixtureShape::Par:
                    case FixtureShape::NumShapes:
                    default:
                    {
                        const float rr = t->shape == FixtureShape::Wash ? r * 1.3f : r;
                        g.fillEllipse (juce::Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c));
                        g.setColour (lk.intensity > 0.01f ? lit : juce::Colour (0xff3a3d45));
                        g.fillEllipse (juce::Rectangle<float> (rr * 1.4f, rr * 1.4f).withCentre (c));
                        break;
                    }
                }

                if (f.faceBand && lk.intensity > 0.01f)
                {
                    g.setColour (litFront.withAlpha (0.35f + 0.6f * lk.intensity));
                    if (t->shape == FixtureShape::Bar)
                    {
                        const auto e = barHalfExtent (r);
                        g.drawRoundedRectangle (juce::Rectangle<float> (e.x * 2.0f, e.y * 2.0f).withCentre (c).expanded (1.5f), 3.0f, 2.0f);
                    }
                    else
                    {
                        const float rr = (t->shape == FixtureShape::Wash ? r * 1.3f : r) + 1.5f;
                        g.drawEllipse (juce::Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c), 2.0f);
                    }
                }

                if (state.isSelected ((int) i))
                {
                    g.setColour (colours::accent);
                    if (t->shape == FixtureShape::Bar)
                    {
                        const auto e = barHalfExtent (r);
                        g.drawRoundedRectangle (juce::Rectangle<float> (e.x * 2.0f + r, e.y * 2.0f + r).withCentre (c), 4.0f, 2.0f);
                    }
                    else
                        g.drawEllipse (juce::Rectangle<float> (r * 3.2f, r * 3.2f).withCentre (c), 2.0f);
                }

                g.restoreState();

                // lights tucked behind the kit only get a label while selected, to keep it readable
                if ((vs.showLabels || vs.showAddress) && (! f.behindDrums || state.isSelected ((int) i)))
                {
                    juce::String label;
                    if (vs.showLabels)  label << f.name;
                    if (vs.showAddress) label << (label.isEmpty() ? "" : "  ") << "@" << f.addressText();
                    g.setColour (colours::dim);
                    g.setFont (fonts::mono (11.0f));
                    const bool upright = t->shape == FixtureShape::Bar && std::abs (std::sin (juce::degreesToRadians (f.rotation))) > 0.7f;
                    if (upright)
                    {
                        // standing bars: label beside them, so it doesn't collide with whatever sits on top
                        g.drawFittedText (label, juce::Rectangle<int> ((int) (c.x + r * 1.4f), (int) (c.y - 7.0f), 110, 14),
                                          juce::Justification::centredLeft, 1);
                    }
                    else
                    {
                        const float above = juce::jmax (r * 1.6f, bodyHalfHeight (*t, f, r) + r * 0.6f);
                        g.drawFittedText (label, juce::Rectangle<int> ((int) (c.x - 60), (int) (c.y - above - 16.0f), 120, 14),
                                          juce::Justification::centred, 1);
                    }
                }
            }
        };

        drawFixtures (true);

        // drum kit
        if (vs.showDrums)
        {
            // rim light: the mix of everything that's on, weighted by brightness
            float rr = 0, gg = 0, bb = 0, wsum = 0;
            for (size_t i = 0; i < looks.size(); ++i)
                if (looks[i].hasBeam && looks[i].intensity > 0.01f)
                {
                    const float w = looks[i].intensity;
                    rr += looks[i].colour.getFloatRed() * w; gg += looks[i].colour.getFloatGreen() * w; bb += looks[i].colour.getFloatBlue() * w;
                    wsum += w;
                }
            const float lit = juce::jlimit (0.0f, 1.0f, wsum / 3.0f);
            const auto rim = wsum > 0 ? juce::Colour::fromFloatRGBA (rr / wsum, gg / wsum, bb / wsum, 1.0f).withAlpha (0.35f + 0.6f * lit)
                                      : juce::Colour (0xff3a3d45);
            refreshLogo (vs);
            drawDrumKit (g, { bounds.getX() + 20.0f + vs.drumX * (bounds.getWidth() - 40.0f),
                              floorY + (bounds.getBottom() - floorY) * 0.42f },
                         vs.drumSize * juce::jlimit (0.6f, 1.6f, bounds.getHeight() / 500.0f), rim, lit, kickLogo, vs.drumLeftHanded);
        }

        // lights in front of the stage pointing back at the band: seen from behind, their light washes over the band
        // and the back wall where they aim (over the drum kit), with a pool on the stage floor
        for (size_t i = 0; i < show.fixtures.size() && i < looks.size(); ++i)
        {
            const auto& f = show.fixtures[i];
            const auto& lk = looks[i];
            auto* t = show.typeOf (f);
            if (! f.faceBand || t == nullptr || ! lk.hasBeam || lk.intensity <= 0.01f) continue;
            const auto o = fixturePos (f);
            const float aim = juce::degreesToRadians (f.aim);
            const float tx = juce::jlimit (bounds.getX(), bounds.getRight(), o.x + std::sin (aim) * bounds.getWidth() * 0.4f);
            const float ty = floorY - (floorY - bounds.getY()) * 0.3f;   // about where the band is
            const float spread = vs.beamWidth * f.beamWidth * (t->shape == FixtureShape::Wash ? 1.6f : 1.0f);
            const float rx = bounds.getWidth() * (0.07f + 0.25f * spread), ry = (floorY - bounds.getY()) * 0.3f;
            const float k = lk.intensity;

            if (vs.showBeams)
            {
                // a soft shaft in the haze, from the light up to where it lands
                const juce::Point<float> target (tx, ty);
                const auto dir = (target - o) / std::max (1.0f, o.getDistanceFrom (target));
                const juce::Point<float> n (-dir.y, dir.x);
                juce::Path shaft;
                shaft.startNewSubPath (o + n * fixtureRadius (f, vs) * 0.6f);
                shaft.lineTo (target + n * rx * 0.55f);
                shaft.lineTo (target - n * rx * 0.55f);
                shaft.lineTo (o - n * fixtureRadius (f, vs) * 0.6f);
                shaft.closeSubPath();
                g.setGradientFill (juce::ColourGradient (lk.colour.withAlpha (k * (0.05f + 0.25f * haze)), o, lk.colour.withAlpha (0.0f), target, false));
                g.fillPath (shaft);
            }
            // the wash on the band: an oval glow (a circle squashed to the oval)
            {
                juce::Graphics::ScopedSaveState s (g);
                g.addTransform (juce::AffineTransform::scale (1.0f, ry / rx, tx, ty));
                g.setGradientFill (juce::ColourGradient (lk.colour.withAlpha (0.22f * k), tx, ty, lk.colour.withAlpha (0.0f), tx + rx, ty, true));
                g.fillEllipse (juce::Rectangle<float> (rx * 2.0f, rx * 2.0f).withCentre ({ tx, ty }));
            }
            // and on the stage floor
            {
                const float py = floorY + (bounds.getBottom() - floorY) * 0.3f, prx = rx * 0.9f, pry = (bounds.getBottom() - floorY) * 0.3f;
                juce::Graphics::ScopedSaveState s (g);
                g.addTransform (juce::AffineTransform::scale (1.0f, pry / prx, tx, py));
                g.setGradientFill (juce::ColourGradient (lk.colour.withAlpha (0.22f * k), tx, py, lk.colour.withAlpha (0.0f), tx + prx, py, true));
                g.fillEllipse (juce::Rectangle<float> (prx * 2.0f, prx * 2.0f).withCentre ({ tx, py }));
            }
        }

        drawFixtures (false);

        if (show.fixtures.empty())
        {
            g.setColour (colours::dim);
            g.setFont (fonts::mono (15.0f));
            g.drawFittedText (runningAsApp() ? "No fixtures yet. Add your lights on the Lights tab, Patch." : "No fixtures yet. Add your lights on the Patch tab.",
                              getLocalBounds(), juce::Justification::centred, 2);
        }

        if (vs.editLayout)
        {
            g.setColour (colours::accent);
            g.setFont (fonts::mono (11.0f));
            g.drawText ("EDIT LAYOUT: drag fixtures to move them", getLocalBounds().reduced (8).removeFromTop (16), juce::Justification::topLeft);
        }
    }) (paintCopy());

    if (rubberBanding)
    {
        g.setColour (colours::accent.withAlpha (0.15f));
        g.fillRect (rubberBand);
        g.setColour (colours::accent);
        g.drawRect (rubberBand, 1.0f);
    }
}

std::vector<Fixture> Visualizer::placesNow() const { return processor.readShow ([] (const Show& s) { return s.fixtures; }); }

void Visualizer::noteMove (const std::vector<Fixture>& before, const juce::String& name)
{
    const auto after = placesNow();
    if (before.size() != after.size() || std::equal (before.begin(), before.end(), after.begin(), stage3d::samePlace)) return;

    // (only the places: what else was changed about the lights since stays; another rig by then: nothing)
    auto put = [&p = processor] (const std::vector<Fixture>& to)
    {
        p.editShow ([&to] (Show& s)
        {
            if (s.fixtures.size() != to.size()) return;
            for (size_t i = 0; i < to.size(); ++i) if (s.fixtures[i].name != to[i].name) return;
            for (size_t i = 0; i < to.size(); ++i) stage3d::copyPlace (s.fixtures[i], to[i]);
        }, true);
    };
    EditPlan step;
    step.name = "Hedron: " + name;
    processor.getReaper().applyEdit (step, 0, nullptr, [put, before] { put (before); }, [put, after] { put (after); });
}

int Visualizer::fixtureAt (juce::Point<float> p) const
{
    return processor.readShow ([&] (const Show& show)
    {
        int best = -1;
        float bestD = 1e9f;
        for (int i = 0; i < (int) show.fixtures.size(); ++i)
        {
            auto& f = show.fixtures[(size_t) i];
            auto* t = show.typeOf (f);
            const float base = fixtureRadius (f, show.visual);
            const auto c = fixturePos (f);
            float d = c.getDistanceFrom (p);
            if (t != nullptr && t->shape == FixtureShape::Bar)
            {
                // distance to the bar's centre line
                const float rot = juce::degreesToRadians (f.rotation);
                const juce::Point<float> axis (std::cos (rot), std::sin (rot));
                const float half = barHalfExtent (base).x;
                const auto rel = p - c;
                const float along = juce::jlimit (-half, half, rel.x * axis.x + rel.y * axis.y);
                d = p.getDistanceFrom (c + axis * along);
            }
            if (d < base * 2.2f && d < bestD) { best = i; bestD = d; }
        }
        return best;
    });
}

void Visualizer::mouseDown (const juce::MouseEvent& e)
{
    placesAtGrab = placesNow();
    if (wants3D()) { mouseDown3D (e); return; }
    const int hit = fixtureAt (e.position);
    dragLast = e.position;

    if (hit >= 0)
    {
        narrowOnMouseUp = false;
        if (e.mods.isShiftDown() || e.mods.isCommandDown())
            state.toggle (hit);
        else if (! state.isSelected (hit))
            state.setSelection ({ hit });
        else
            narrowOnMouseUp = state.selection.size() > 1;

        dragFixture = hit;
    }
    else
    {
        dragFixture = -1;
        rubberBanding = true;
        rubberBand = { e.position, e.position };
        selectionAtDragStart = (e.mods.isShiftDown() || e.mods.isCommandDown()) ? state.selection : std::vector<int> {};
        if (selectionAtDragStart.empty())
            state.setSelection ({});
    }
    repaint();
}

void Visualizer::mouseDrag (const juce::MouseEvent& e)
{
    if (wants3D()) { mouseDrag3D (e); return; }
    if (rubberBanding)
    {
        rubberBand = juce::Rectangle<float> (e.mouseDownPosition, e.position);
        auto sel = selectionAtDragStart;
        processor.readShow ([&] (const Show& show)
        {
            for (int i = 0; i < (int) show.fixtures.size(); ++i)
                if (rubberBand.contains (fixturePos (show.fixtures[(size_t) i])))
                    sel.push_back (i);
            return 0;
        });
        state.setSelection (sel);
        repaint();
        return;
    }

    const bool canMove = processor.readShow ([] (const Show& s) { return s.visual.editLayout; });
    if (dragFixture < 0 || ! canMove) return;

    auto area = getLocalBounds().toFloat().reduced (20.0f);
    const float dx = (e.position.x - dragLast.x) / area.getWidth();
    const float dy = (e.position.y - dragLast.y) / area.getHeight();
    dragLast = e.position;

    const auto sel = state.selection;
    processor.editShow ([&] (Show& s)
    {
        for (int i : sel)
            if (juce::isPositiveAndBelow (i, (int) s.fixtures.size()))
            {
                auto& f = s.fixtures[(size_t) i];
                const float x = f.x, up = stage3d::heightOf (f.y);
                f.x = juce::jlimit (0.0f, 1.0f, f.x + dx);
                f.y = juce::jlimit (0.0f, 1.0f, f.y + dy);
                f.aimX += f.x - x;                                   // (aimed in 3D: it keeps pointing the same way)
                f.aimHeight += stage3d::heightOf (f.y) - up;
            }
    });
    repaint();
}

void Visualizer::mouseUp (const juce::MouseEvent& e)
{
    if (wants3D()) { mouseUp3D (e); return; }
    if (narrowOnMouseUp && dragFixture >= 0 && ! e.mouseWasDraggedSinceMouseDown())
        state.setSelection ({ dragFixture });
    // a light moved on stage can change side (and role): the factory looks follow the rig, so build them again
    if (dragFixture >= 0 && e.mouseWasDraggedSinceMouseDown() && processor.readShow ([] (const Show& s) { return s.visual.editLayout; }))
    {
        processor.editShow ([] (Show&) {}, true);
        noteMove (placesAtGrab, "move lights");
    }
    narrowOnMouseUp = false;
    rubberBanding = false;
    dragFixture = -1;
    repaint();
}

} // namespace sl::ui
