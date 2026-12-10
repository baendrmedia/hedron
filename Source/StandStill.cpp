#include "StandStill.h"
#include "Engine.h"

namespace sl
{

namespace
{
    bool leftAlone (ChannelKind k)
    {
        // where a moving head points (and how fast it gets there), a hazer's haze and fan
        return k == ChannelKind::Pan || k == ChannelKind::PanFine || k == ChannelKind::Tilt || k == ChannelKind::TiltFine
            || k == ChannelKind::Speed || k == ChannelKind::Haze || k == ChannelKind::Fan;
    }

    bool isHead (const FixtureType& t)
    {
        return t.indexOfKind (ChannelKind::Pan) >= 0 || t.indexOfKind (ChannelKind::Tilt) >= 0;
    }
}

void StandStill::buildBetweenLook (const Show& show, std::array<uint8_t, kChannels>& values, ChannelMask& keepMask)
{
    values.fill (0);
    keepMask.fill (false);
    for (const auto& fix : show.fixtures)
    {
        const auto* type = show.typeOf (fix);
        if (type == nullptr) continue;
        for (int i = 0; i < type->numChannels(); ++i)
        {
            const int c = fix.firstChannel() + i;
            if (juce::isPositiveAndBelow (c, kChannels) && (type->shape == FixtureShape::Haze || leftAlone (type->channels[(size_t) i])))
                keepMask[(size_t) c] = true;
        }
    }

    // the intent, by role (so it follows whatever rig is patched): the back light low first, then the front wash, so a
    // rig whose only lights stand in for both (a few pars at the front) gets the front wash
    auto light = [&] (FixtureRole role, float level)
    {
        std::vector<int> picked;
        for (char side : { 'L', 'R', 'C' })
            for (int i : show.fixturesFor (role, side))
                if (std::find (picked.begin(), picked.end(), i) == picked.end()) picked.push_back (i);
        for (int i : picked)
        {
            const auto& fix = show.fixtures[(size_t) i];
            const auto* type = show.typeOf (fix);
            const int first = fix.firstChannel();
            if (type == nullptr || first < 0 || first + type->numChannels() > kChannels) continue;
            if (isHead (*type) || type->shape == FixtureShape::Strobe || type->shape == FixtureShape::Haze) continue;
            const bool hasDimmer = type->indexOfKind (ChannelKind::Dimmer) >= 0;
            float ch[64] = {};
            const int n = juce::jmin (type->numChannels(), 64);
            for (int k = 0; k < n; ++k)
            {
                switch (type->channels[(size_t) k])
                {
                    case ChannelKind::Dimmer: ch[k] = 255.0f * level; break;
                    case ChannelKind::Red: case ChannelKind::Green: case ChannelKind::Blue: case ChannelKind::White:
                        ch[k] = hasDimmer ? 255.0f : 255.0f * level; break;
                    default: ch[k] = 0.0f; break;
                }
            }
            applyHouseLight (*type, ch);   // the warm white of the house and rehearsal lights, at that level
            for (int k = 0; k < n; ++k)
                if (! leftAlone (type->channels[(size_t) k]))
                    values[(size_t) (first + k)] = (uint8_t) juce::jlimit (0, 255, juce::roundToInt (ch[k]));
        }
    };
    light (FixtureRole::Back, kBackLevel);
    light (FixtureRole::Front, kFrontLevel);
}

void StandStill::rebuild (const Show& show)
{
    buildBetweenLook (show, between, keep);
}

void StandStill::blend (std::array<float, kChannels>& work, double dt)
{
    const int m = mode.load (std::memory_order_relaxed);
    if (m != applied)
    {
        // a new fade starts from what is on stage now
        if (idle) for (int c = 0; c < kChannels; ++c) shown[(size_t) c] = work[(size_t) c];
        from = shown;
        applied = m;
        done = 0.0;
        length = juce::jmax (0.0f, fade.load (std::memory_order_relaxed));
        idle = false;
    }
    if (idle) { weight.store (0.0f, std::memory_order_relaxed); return; }

    done += dt;
    const float lin = length <= 0.0 ? 1.0f : (float) juce::jlimit (0.0, 1.0, done / length);
    const float t = lin * lin * (3.0f - 2.0f * lin);   // eased at both ends, as a hand on a fader
    for (int c = 0; c < kChannels; ++c)
    {
        auto& v = work[(size_t) c];
        if (keep[(size_t) c]) { shown[(size_t) c] = v; continue; }
        const float target = applied == (int) Mode::Show ? v : applied == (int) Mode::Between ? (float) between[(size_t) c] : 0.0f;
        v = from[(size_t) c] + (target - from[(size_t) c]) * t;
        shown[(size_t) c] = v;
    }
    weight.store (applied == (int) Mode::Show ? 1.0f - lin : lin, std::memory_order_relaxed);
    if (applied == (int) Mode::Show && lin >= 1.0f) idle = true;
}

void applyWorkLight (const Show& show, DmxFrame& out, float level)
{
    level = juce::jlimit (0.0f, 1.0f, level);
    for (const auto& fix : show.fixtures)
    {
        const auto* type = show.typeOf (fix);
        const int first = fix.firstChannel();
        if (type == nullptr || first < 0 || first + type->numChannels() > kChannels) continue;
        if (type->shape == FixtureShape::Haze) continue;   // the haze as it is
        const int n = type->numChannels();
        const bool hasDimmer = type->indexOfKind (ChannelKind::Dimmer) >= 0;
        const bool dark = isHead (*type) || type->shape == FixtureShape::Strobe;   // heads where they point, strobes off
        for (int i = 0; i < n; ++i)
        {
            auto& v = out[(size_t) (first + i)];
            const auto k = type->channels[(size_t) i];
            if (leftAlone (k)) continue;
            if (dark)
            {
                if (k == ChannelKind::Dimmer || k == ChannelKind::Strobe || isColourKind (k)) v = 0;
                continue;
            }
            switch (k)
            {
                case ChannelKind::Dimmer: v = (uint8_t) juce::roundToInt (255.0f * level); break;
                case ChannelKind::Red: case ChannelKind::Green: case ChannelKind::Blue: case ChannelKind::White:
                    v = (uint8_t) juce::roundToInt (hasDimmer ? 255.0f : 255.0f * level); break;
                case ChannelKind::ColorWheel:
                {
                    const auto w = type->wheel.find ("white");
                    v = (uint8_t) (w != type->wheel.end() ? w->second : 0);
                    break;
                }
                default: v = 0; break;   // amber, UV, strobe, program, gobo, prism ... off
            }
        }
    }
}

void applyBrightnessLimit (const ChannelMask& intensity, float limit, DmxFrame& out)
{
    if (limit >= 0.999f) return;
    limit = juce::jlimit (0.0f, 1.0f, limit);
    for (int c = 0; c < kChannels; ++c)
        if (intensity[(size_t) c])
            out[(size_t) c] = (uint8_t) juce::roundToInt ((float) out[(size_t) c] * limit);
}

} // namespace sl
