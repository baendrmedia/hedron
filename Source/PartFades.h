#pragma once

#include "Model.h"

namespace sl
{

/** The choices offered for a song part's musical fades (the Show tab's part, the Timeline's part menu), shared so
    both say the same. */
struct PartFadeChoice
{
    const char* name;
    bool own = true;      // false: the look's own fade
    float beats = 0.0f;   // > 0: beats, else ms
    float ms = 0.0f;
};

inline const std::vector<PartFadeChoice>& partFadeInChoices()
{
    static const std::vector<PartFadeChoice> c {
        { "Look's own", false }, { "Cut", true, 0.0f, 0.0f }, { "1/2 beat", true, 0.5f }, { "1 beat", true, 1.0f },
        { "1 bar", true, 4.0f }, { "2 bars", true, 8.0f }, { "4 bars", true, 16.0f },
        { "250 ms", true, 0.0f, 250.0f }, { "500 ms", true, 0.0f, 500.0f }, { "1 s", true, 0.0f, 1000.0f }, { "2 s", true, 0.0f, 2000.0f },
    };
    return c;
}

/** The choice a part's fade in is, -1 when it's none of them (dragged to another length on the Timeline). */
inline int partFadeInChoice (const SongPart& p)
{
    const auto& c = partFadeInChoices();
    for (int i = 0; i < (int) c.size(); ++i)
    {
        const auto& x = c[(size_t) i];
        if (! x.own && ! p.ownFade) return i;
        if (x.own && p.ownFade && std::abs (x.beats - p.fadeBeats) < 1.0e-3f && (p.fadeBeats > 0.0f || std::abs (x.ms - p.fadeMs) < 0.5f))
            return i;
    }
    return -1;
}

inline void setPartFadeIn (SongPart& p, const PartFadeChoice& c)
{
    p.ownFade = c.own;
    p.fadeBeats = c.own ? c.beats : 0.0f;
    p.fadeMs = c.own ? c.ms : 0.0f;
    p.fadeByHand = true;
}

/** Fade out before the next part, in beats (0 = none). */
inline const std::vector<std::pair<float, const char*>>& partFadeOutChoices()
{
    static const std::vector<std::pair<float, const char*>> c {
        { 0.0f, "None" }, { 1.0f, "1 beat" }, { 2.0f, "2 beats" }, { 4.0f, "1 bar" }, { 8.0f, "2 bars" }, { 16.0f, "4 bars" },
    };
    return c;
}

inline int partFadeOutChoice (const SongPart& p)
{
    const auto& c = partFadeOutChoices();
    for (int i = 0; i < (int) c.size(); ++i) if (std::abs (c[(size_t) i].first - p.fadeOutBeats) < 1.0e-3f) return i;
    return -1;
}

/** Ramps over the part: brightness at its start and its end. */
struct PartRampChoice { float from, to; const char* name; };
inline const std::vector<PartRampChoice>& partRampChoices()
{
    static const std::vector<PartRampChoice> c {
        // short: they fit the Show tab's narrow box ("from" - "to", a build-up when it rises)
        { 1.0f, 1.0f, "None" }, { 0.3f, 1.0f, "30-100%" }, { 0.0f, 1.0f, "0-100%" },
        { 0.6f, 1.0f, "60-100%" }, { 1.0f, 0.3f, "100-30%" }, { 0.5f, 0.5f, "50%" },
    };
    return c;
}

inline int partRampChoice (const SongPart& p)
{
    const auto& c = partRampChoices();
    for (int i = 0; i < (int) c.size(); ++i)
        if (std::abs (c[(size_t) i].from - p.rampFrom) < 0.005f && std::abs (c[(size_t) i].to - p.rampTo) < 0.005f) return i;
    return -1;
}

inline juce::String partRampDescription (const SongPart& p)
{
    if (! p.ramps()) return "none";
    return juce::String (juce::roundToInt (p.rampFrom * 100.0f)) + " -> " + juce::String (juce::roundToInt (p.rampTo * 100.0f)) + " %";
}

} // namespace sl
