#include "Visualizer.h"
#include "HostText.h"
#include "LookPreview.h"
#include "ReaperBridge.h"

#include <tuple>

namespace sl::ui
{

Visualizer::Visualizer (HedronProcessor& p, UiState& s) : processor (p), state (s)
{
    setOpaque (true);
    markTrueColour (*this);   // the light colours as they are: no scanlines or tint from the CRT overlay
    setTitle ("Lights on stage");

    static const char* const names[] = { "Audience", "Drummer", "Side", "Top" };
    static const char* const tips[] = { "The stage as the audience sees it.", "Out over the band, from behind the drummer.", "From the side.", "From above: easiest for moving lights." };
    for (int i = 0; i < 4; ++i)
    {
        auto& b = viewButtons[(size_t) i];
        b.setButtonText (names[i]);
        b.setTooltip (tips[i]);
        b.onClick = [this, i] { showView ((stage3d::View) i); };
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
    moveButton.setTooltip ("Move the lights: drag one along the floor, its arrow lifts it, its ring aims it. The same as Edit layout on the "
                           "Lights tab.");
    moveButton.onClick = [this] { processor.editShow ([on = ! editing()] (Show& s) { s.visual.editLayout = on; }); updateButtons(); repaint(); };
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

void Visualizer::paintFront (juce::Graphics& g)
{
    const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const auto bounds = getLocalBounds().toFloat();

    processor.readShow ([&] (const Show& show)
    {
        const auto& vs = show.visual;
        g.fillAll (vs.background);

        // floor
        const float floorY = bounds.getY() + bounds.getHeight() * 0.78f;
        g.setGradientFill (juce::ColourGradient (vs.floor.darker (0.4f), 0, floorY, vs.floor, 0, bounds.getBottom(), false));
        g.fillRect (bounds.withTop (floorY));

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
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.0f), 0, bounds.getY(),
                                                     juce::Colours::white.withAlpha (0.05f * haze), 0, floorY, false));
            g.fillRect (bounds);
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
                    for (auto p : centres)
                    {
                        g.setGradientFill (juce::ColourGradient (lk.colour.withAlpha (a), p, lk.colour.withAlpha (0.0f), p.translated (rr, 0), true));
                        g.fillEllipse (juce::Rectangle<float> (rr * 2, rr * 2).withCentre (p));
                    }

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
            if (vs.kickLogo != kickLogoSource)
            {
                // the band's logo, decoded once
                kickLogoSource = vs.kickLogo;
                juce::MemoryOutputStream png;
                kickLogo = juce::Base64::convertFromBase64 (png, vs.kickLogo) ? juce::ImageFileFormat::loadFrom (png.getData(), png.getDataSize())
                                                                             : juce::Image();
            }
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
    });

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
    auto place = [] (const Fixture& f) { return std::tuple (f.x, f.y, f.depth, f.aim, f.faceAudience, f.faceBand, f.onStand, f.behindDrums, f.aimedAt, f.aimX, f.aimHeight, f.aimDepth); };
    const auto after = placesNow();
    if (before.size() != after.size() || std::equal (before.begin(), before.end(), after.begin(), [&] (const Fixture& a, const Fixture& b) { return place (a) == place (b); })) return;

    // (only the places: what else was changed about the lights since stays; another rig by then: nothing)
    auto put = [&p = processor] (const std::vector<Fixture>& to)
    {
        p.editShow ([&to] (Show& s)
        {
            if (s.fixtures.size() != to.size()) return;
            for (size_t i = 0; i < to.size(); ++i) if (s.fixtures[i].name != to[i].name) return;
            for (size_t i = 0; i < to.size(); ++i)
            {
                auto& f = s.fixtures[i];
                const auto& t = to[i];
                f.x = t.x; f.y = t.y; f.depth = t.depth; f.aim = t.aim;
                f.faceAudience = t.faceAudience; f.faceBand = t.faceBand; f.onStand = t.onStand; f.behindDrums = t.behindDrums;
                f.aimedAt = t.aimedAt; f.aimX = t.aimX; f.aimHeight = t.aimHeight; f.aimDepth = t.aimDepth;
            }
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
                f.x = juce::jlimit (0.0f, 1.0f, f.x + dx);
                f.y = juce::jlimit (0.0f, 1.0f, f.y + dy);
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

//==============================================================================
// 3D

bool Visualizer::editing() const { return processor.readShow ([] (const Show& s) { return s.visual.editLayout; }); }

void Visualizer::updateButtons()
{
    showing3D = wants3D();
    const bool can = stage3d::Renderer::available();
    flatButton.setVisible (can);
    deepButton.setVisible (can);
    flatButton.setToggleState (! threeD(), juce::dontSendNotification);
    deepButton.setToggleState (threeD(), juce::dontSendNotification);
    for (int i = 0; i < 4; ++i)
    {
        viewButtons[(size_t) i].setVisible (showing3D && getWidth() > 330);
        viewButtons[(size_t) i].setToggleState ((int) look3D.view == i, juce::dontSendNotification);
    }
    moveButton.setVisible (showing3D && getWidth() > 420);
    moveButton.setToggleState (editing(), juce::dontSendNotification);
}

void Visualizer::resized()
{
    auto row = getLocalBounds().reduced (6).removeFromTop (24);
    deepButton.setBounds (row.removeFromRight (34));
    flatButton.setBounds (row.removeFromRight (34));
    row.removeFromRight (6);
    for (int i = 4; --i >= 0;) viewButtons[(size_t) i].setBounds (row.removeFromRight (i < 2 ? 70 : 46));
    row.removeFromRight (6);
    moveButton.setBounds (row.removeFromRight (90));
    updateButtons();
}

void Visualizer::showView (stage3d::View v)
{
    look3D = { v, 0.0f, 0.0f, 1.0f };
    updateButtons();
    repaint();
}

stage3d::Lens Visualizer::lens() const
{
    return { stage3d::cameraFor (look3D, size3D, (float) getWidth(), (float) getHeight()), (float) getWidth(), (float) getHeight() };
}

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
    processor.readShow ([&] (const Show& show)
    {
        const auto& vs = show.visual;
        size3D = stage3d::stageSize (vs);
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
                tag.moves = t->indexOfKind (ChannelKind::Pan) >= 0 || t->indexOfKind (ChannelKind::Tilt) >= 0;
                tag.spot = stage3d::spotOf (f, *t, size3D);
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
    });
    scene.picture.camera = stage3d::cameraFor (look3D, size3D, (float) getWidth(), (float) getHeight());

    // as sharp as the screen, up to about two million pixels
    float k = juce::jlimit (1.0f, 2.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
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
    paintHandles (g, lens());
    return true;
}

void Visualizer::paintHandles (juce::Graphics& g, const stage3d::Lens& eye)
{
    const bool edit = editing();
    g.setFont (fonts::mono (11.0f));
    for (const auto& t : tags)
    {
        juce::Point<float> at;
        if (! eye.project (t.place, at)) continue;
        const float r = juce::jlimit (9.0f, 60.0f, 0.24f / eye.metresPerPixel (t.place));
        if (t.selected)
        {
            g.setColour (colours::accent);
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (at), 2.0f);
        }
        if (t.label.isNotEmpty())
        {
            g.setColour (t.selected ? colours::text : colours::dim);
            g.drawFittedText (t.label, juce::Rectangle<int> ((int) at.x - 60, (int) (at.y - r - 15.0f), 120, 14), juce::Justification::centred, 1);
        }
    }

    if (tags.empty())
    {
        g.setColour (colours::dim);
        g.setFont (fonts::mono (15.0f));
        g.drawFittedText (runningAsApp() ? "No fixtures yet. Add your lights on the Lights tab, Patch." : "No fixtures yet. Add your lights on the Patch tab.",
                          getLocalBounds(), juce::Justification::centred, 2);
    }
    if (! edit) return;

    if (state.selection.size() == 1 && juce::isPositiveAndBelow (state.selection.front(), (int) tags.size()))
    {
        const auto& t = tags[(size_t) state.selection.front()];
        juce::Point<float> at, floor, spot;
        if (eye.project (t.place, at))
        {
            const float dashes[] = { 4.0f, 4.0f };
            // where it stands: a line down to the floor
            if (t.place.y > 0.15f && eye.project ({ t.place.x, 0.0f, t.place.z }, floor))
            {
                g.setColour (colours::accent.withAlpha (0.6f));
                g.drawDashedLine ({ at, floor }, dashes, 2, 1.0f);
                g.drawEllipse (juce::Rectangle<float> (12.0f, 5.0f).withCentre (floor), 1.5f);
            }
            // the arrow that lifts it
            {
                const auto c = at.translated (0.0f, -34.0f);
                g.setColour (colours::bg.withAlpha (0.8f));
                g.fillEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (c));
                g.setColour (colours::accent);
                g.drawEllipse (juce::Rectangle<float> (20.0f, 20.0f).withCentre (c), 1.5f);
                g.drawArrow ({ c, c.translated (0.0f, -8.0f) }, 1.5f, 7.0f, 4.5f);
                g.drawArrow ({ c, c.translated (0.0f, 8.0f) }, 1.5f, 7.0f, 4.5f);
            }
            // the ring where its beam lands
            if (! t.moves && eye.project (t.spot, spot))
            {
                g.setColour (colours::accent.withAlpha (0.6f));
                g.drawDashedLine ({ at, spot }, dashes, 2, 1.0f);
                g.setColour (colours::bg.withAlpha (0.8f));
                g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (spot));
                g.setColour (colours::accent);
                g.drawEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (spot), 2.0f);
                g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (spot));
            }
            if (snappedTo.isNotEmpty())
            {
                g.setFont (fonts::mono (13.0f));
                const int wide = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), snappedTo) + 16;
                const auto box = juce::Rectangle<int> (wide, 20).withCentre ({ juce::roundToInt (at.x), juce::roundToInt (at.y) + 34 }).constrainedWithin (getLocalBounds());
                g.setColour (colours::bg.withAlpha (0.85f));
                g.fillRect (box);
                g.setColour (colours::text);
                g.drawText (snappedTo, box, juce::Justification::centred);
            }
        }
    }
    g.setColour (colours::accent);
    g.setFont (fonts::mono (11.0f));
    g.drawFittedText ("MOVE LIGHTS: drag a light along the floor, its arrow to lift it, its ring to aim it. Right-click it for more.",
                      getLocalBounds().reduced (8).removeFromBottom (28), juce::Justification::bottomLeft, 2);
}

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

Visualizer::Grab Visualizer::handleAt (juce::Point<float> p) const
{
    if (! editing() || state.selection.size() != 1 || ! juce::isPositiveAndBelow (state.selection.front(), (int) tags.size())) return Grab::None;
    const auto& t = tags[(size_t) state.selection.front()];
    const auto eye = lens();
    juce::Point<float> at;
    if (eye.project (t.place, at) && at.translated (0.0f, -34.0f).getDistanceFrom (p) < 13.0f) return Grab::Lift;
    if (! t.moves && eye.project (t.spot, at) && at.getDistanceFrom (p) < 13.0f) return Grab::Aim;
    return Grab::None;
}

void Visualizer::mouseMove (const juce::MouseEvent& e)
{
    if (! wants3D()) { setMouseCursor (juce::MouseCursor::NormalCursor); return; }
    const bool edit = editing();
    const auto h = handleAt (e.position);
    setMouseCursor (h == Grab::Lift ? juce::MouseCursor::UpDownResizeCursor
                    : h == Grab::Aim || (edit && lightAt3D (e.position) >= 0) ? juce::MouseCursor::DraggingHandCursor
                                                                              : juce::MouseCursor::NormalCursor);
}

void Visualizer::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! wants3D()) { Component::mouseWheelMove (e, wheel); return; }
    look3D.zoom = juce::jlimit (0.25f, 2.5f, look3D.zoom * std::exp (-(wheel.isReversed ? -wheel.deltaY : wheel.deltaY) * 0.8f));
    repaint();
}

void Visualizer::mouseMagnify (const juce::MouseEvent& e, float scale)
{
    if (! wants3D()) { Component::mouseMagnify (e, scale); return; }
    look3D.zoom = juce::jlimit (0.25f, 2.5f, look3D.zoom / juce::jlimit (0.2f, 5.0f, scale));
    repaint();
}

void Visualizer::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (wants3D() && lightAt3D (e.position) < 0 && handleAt (e.position) == Grab::None) showView (look3D.view);
}

void Visualizer::mouseDown3D (const juce::MouseEvent& e)
{
    grab = Grab::None;
    snappedTo = {};
    lookAtGrab = look3D;
    dragFixture = -1;
    narrowOnMouseUp = false;
    starts.clear();

    const int hit = lightAt3D (e.position);
    if (e.mods.isPopupMenu())
    {
        if (hit < 0) return;
        if (! state.isSelected (hit)) state.setSelection ({ hit });
        lightMenu (hit);
        return;
    }

    grab = handleAt (e.position);
    if (grab == Grab::None && hit >= 0)
    {
        if (e.mods.isShiftDown() || e.mods.isCommandDown()) state.toggle (hit);
        else if (! state.isSelected (hit)) state.setSelection ({ hit });
        else narrowOnMouseUp = state.selection.size() > 1;
        dragFixture = hit;
        grab = editing() ? Grab::Move : Grab::Around;
    }
    else if (grab == Grab::None) grab = Grab::Around;
    else dragFixture = state.selection.front();

    if (dragFixture >= 0)
    {
        processor.readShow ([&] (const Show& show)
        {
            for (int i : state.selection)
                if (juce::isPositiveAndBelow (i, (int) show.fixtures.size()))
                    if (const auto& f = show.fixtures[(size_t) i]; const auto* t = show.typeOf (f))
                        starts.push_back ({ i, f.x, f.y, stage3d::depthOf (f, *t) });
            return 0;
        });
        if (juce::isPositiveAndBelow (dragFixture, (int) tags.size()))
        {
            // moving goes by the place on the floor under it: a light up high is as easy to push back as one on the floor
            const auto& t = tags[(size_t) dragFixture];
            if (! lens().project (grab == Grab::Aim ? t.spot : stage3d::V3 { t.place.x, 0.0f, t.place.z }, grabAt)) grab = Grab::None;
        }
    }
    repaint();
}

void Visualizer::mouseDrag3D (const juce::MouseEvent& e)
{
    const auto moved = e.getOffsetFromDragStart().toFloat();
    if (grab == Grab::None || (! e.mouseWasDraggedSinceMouseDown())) return;
    if (grab == Grab::Around)
    {
        look3D.yaw = lookAtGrab.yaw - moved.x * 0.35f;
        look3D.pitch = juce::jlimit (-90.0f, 90.0f, lookAtGrab.pitch + moved.y * 0.3f);
        repaint();
        return;
    }
    const auto eye = lens();
    const bool free = e.mods.isAltDown();
    const auto size = size3D;
    const auto first = std::find_if (starts.begin(), starts.end(), [this] (const Start& s) { return s.light == dragFixture; });
    if (first == starts.end()) return;
    const auto& lead = *first;
    stage3d::V3 at;
    snappedTo = {};

    if (grab == Grab::Aim)
    {
        if (! eye.onSurface (grabAt + moved, size, at)) return;
        processor.editShow ([&] (Show& s)
        {
            if (! juce::isPositiveAndBelow (dragFixture, (int) s.fixtures.size())) return;
            auto& f = s.fixtures[(size_t) dragFixture];
            if (const auto* t = s.typeOf (f)) stage3d::aimAt (f, *t, at, size);
        });
    }
    else if (grab == Grab::Lift)
    {
        const float up = -moved.y * eye.metresPerPixel (tags[(size_t) dragFixture].place);
        float height = juce::jlimit (0.0f, 3.4f, stage3d::heightOf (lead.y) + up);
        if (! free) snappedTo = stage3d::snapHeight (height);
        if (snappedTo.isEmpty()) snappedTo = juce::String (height, 1) + " m up";
        processor.editShow ([&] (Show& s)
        {
            if (juce::isPositiveAndBelow (dragFixture, (int) s.fixtures.size())) s.fixtures[(size_t) dragFixture].y = stage3d::showYOf (height);
        });
    }
    else if (grab == Grab::Move)
    {
        if (! eye.onFloor (grabAt + moved, at)) return;
        float x = juce::jlimit (0.0f, 1.0f, at.x / size.width + 0.5f), depth = juce::jlimit (0.0f, 1.6f, at.z / size.depth + 1.0f);
        const auto sel = state.selection;
        processor.editShow ([&] (Show& s)
        {
            if (! free) snappedTo = stage3d::snapPlace (s, sel, x, depth, size);
            for (const auto& st : starts)
                if (juce::isPositiveAndBelow (st.light, (int) s.fixtures.size()))
                {
                    auto& f = s.fixtures[(size_t) st.light];
                    f.x = juce::jlimit (0.0f, 1.0f, st.x + x - lead.x);
                    f.depth = juce::jlimit (0.0f, 1.6f, st.depth + depth - lead.depth);
                }
        });
    }
    repaint();
}

void Visualizer::mouseUp3D (const juce::MouseEvent& e)
{
    const bool dragged = e.mouseWasDraggedSinceMouseDown();
    if (! dragged && ! e.mods.isPopupMenu())
    {
        if (narrowOnMouseUp && dragFixture >= 0) state.setSelection ({ dragFixture });
        else if (grab == Grab::Around && dragFixture < 0 && ! e.mods.isShiftDown() && ! e.mods.isCommandDown()) state.setSelection ({});
    }
    if (dragged && (grab == Grab::Move || grab == Grab::Lift || grab == Grab::Aim))
    {
        processor.editShow ([&] (Show& s)
        {
            if (grab == Grab::Move)
                for (const auto& st : starts)
                    if (juce::isPositiveAndBelow (st.light, (int) s.fixtures.size())) stage3d::settlePlace (s.fixtures[(size_t) st.light], s.visual);
        }, true);   // a light that changed place can change side and role: the factory looks follow
        noteMove (placesAtGrab, grab == Grab::Aim ? "aim a light" : "move lights");
    }
    grab = Grab::None;
    dragFixture = -1;
    narrowOnMouseUp = false;
    snappedTo = {};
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
            moves = t->indexOfKind (ChannelKind::Pan) >= 0 || t->indexOfKind (ChannelKind::Tilt) >= 0;
            depth = stage3d::depthOf (f, *t);
        }
        return true;
    });
    if (! there) return;

    const int way = std::abs (f.aim) > 135.0f ? 180 : f.aim > 45.0f ? 90 : f.aim < -45.0f ? -90 : 0;
    juce::PopupMenu m, where;
    m.addSectionHeader (state.selection.size() > 1 ? juce::String ((int) state.selection.size()) + " lights" : f.name);
    if (moves)
    {
        m.addItem (1, "Standing", true, way == 180);
        m.addItem (2, "Hanging", true, way == 0);
        m.addItem (3, "On its side, pointing to the audience's left", true, way == -90);
        m.addItem (4, "On its side, pointing to the audience's right", true, way == 90);
    }
    else
    {
        m.addItem (5, "Aimed at the audience", true, f.faceAudience);
        m.addItem (6, "Aimed at the band", true, f.faceBand);
        m.addItem (7, "Straight down", true, ! f.aimedAt && ! f.faceAudience && ! f.faceBand && way == 0);
        m.addItem (8, "Straight up", true, ! f.aimedAt && ! f.faceAudience && ! f.faceBand && way == 180);
    }
    m.addItem (9, "On a stand", true, f.onStand);
    m.addSeparator();
    const auto& named = stage3d::namedDepths();
    for (int i = 0; i < (int) named.size(); ++i) where.addItem (100 + i, juce::String (named[(size_t) i].name).replaceSection (0, 1, juce::String (named[(size_t) i].name).substring (0, 1).toUpperCase()),
                                                                true, std::abs (named[(size_t) i].depth - depth) < 0.01f);
    m.addSubMenu ("Put it", where);
    m.addItem (10, "Where Hedron would put it", f.depth >= 0.0f || f.aimedAt);

    m.showMenuAsync (juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<Visualizer> (this)] (int r)
    {
        if (safe == nullptr || r == 0) return;
        const auto sel = safe->state.selection;
        const auto before = safe->placesNow();
        safe->processor.editShow ([&] (Show& s)
        {
            for (int i : sel)
            {
                if (! juce::isPositiveAndBelow (i, (int) s.fixtures.size())) continue;
                auto& l = s.fixtures[(size_t) i];
                auto turn = [&] (float aim, bool audience, bool band) { l.aim = aim; l.faceAudience = audience; l.faceBand = band; l.aimedAt = false; };
                if (r == 1) l.aim = l.x > 0.5f ? -180.0f : 180.0f;
                else if (r == 2) l.aim = 0.0f;
                else if (r == 3) l.aim = -90.0f;
                else if (r == 4) l.aim = 90.0f;
                else if (r == 5) turn (l.aim, true, false);
                else if (r == 6) turn (l.aim, false, true);
                else if (r == 7) turn (0.0f, false, false);
                else if (r == 8) turn (180.0f, false, false);
                else if (r == 9) l.onStand = ! l.onStand;
                else if (r == 10) { l.depth = -1.0f; l.aimedAt = false; }
                else if (r >= 100) { l.depth = stage3d::namedDepths()[(size_t) (r - 100)].depth; stage3d::settlePlace (l, s.visual); }
            }
        }, true);
        safe->noteMove (before, "place a light");
        safe->repaint();
    });
}

} // namespace sl::ui
