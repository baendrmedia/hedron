#pragma once

#include "Model.h"

namespace sl
{

/** How one light looks for a DMX frame, as the stage view draws it (colour, brightness after strobe, where the beam
    points). Shared by the stage view, the window's glow and the library's look previews. */
struct LightLook
{
    juce::Colour colour { juce::Colours::black };
    float intensity = 0.0f;   // 0..1, after strobe
    float angle = 0.0f;       // degrees, 0 = down
    float reach = 1.0f;       // 0..1 beam length factor
    bool hasBeam = true;
};
/** Where a moving head points, in degrees from facing the audience (pan) and from straight up (tilt), for the pan and
    tilt of a frame (-1: the light has none): its movement range, then its limits, as the real head gets them. */
struct HeadAngles { float pan = 0.0f, tilt = 0.0f; };
HeadAngles headAngles (const Calibration&, int pan, int tilt);

LightLook lightLook (const FixtureType&, const Fixture&, const DmxFrame&, double timeSeconds);
/** The light's picture moves by itself at this frame, with no channel changing: a strobe flashing, a colour wheel
    turning round, a gobo shaking or spinning, a prism turning (the stage view draws these from the time). */
bool changesByItself (const FixtureType&, const Fixture&, const DmxFrame&);

/** A look's channels at a moment: its values with its effects where they are `beat` beats in (no fade, no strobe
    limits). */
DmxFrame lookFrame (const Preset&, double beat);

/** A look as a little picture of the rig: every light where it stands on the stage, with the colour and brightness
    the look gives it, averaged over a few bars (a chase lights each light now and then: they all show, dimmer; a
    head that sweeps shows the range it sweeps). What the library's look buttons draw. */
struct LookPreview
{
    struct Light
    {
        float x = 0.5f, y = 0.15f;            // stage position, 0..1 (as the stage view)
        FixtureShape shape = FixtureShape::Par;
        FixtureRole role = FixtureRole::Front;
        float rotation = 0.0f;                // body rotation in degrees (a bar standing upright: 90)
        juce::Colour colour { juce::Colours::black };
        float level = 0.0f;                   // 0..1, averaged
        float peak = 0.0f;                    // 0..1, the brightest it gets
        float angle = 0.0f, angleMin = 0.0f, angleMax = 0.0f;   // beam direction (degrees, 0 = down): average, range
        float reach = 1.0f;
        bool beam = true;                     // draws a beam (not a hazer, not one facing the audience or the band)
    };
    std::vector<Light> lights;
    bool moves = false;                       // something changes over time (an effect)
    int lit = 0;                              // lights (not hazers) the look lights
    int count = 0;                            // lights (not hazers) on the rig
};
LookPreview previewLook (const Show&, const Preset&);

/** Whether a look lights anything on this rig, and if not, why, in a few plain words: "no moving heads" (the look is
    written for lights the rig doesn't have), "" when that can't be said. A look counts as lighting nothing when no
    light (hazers aside) gets above 2% on average: a deliberately dark look (a dim glow) still lights something. */
struct LookReach
{
    bool nothing = false;
    juce::String why;                         // "no moving heads", "no moving heads or bars", ""
    /** "Lights nothing here: no moving heads" (or "Lights nothing on this rig"). */
    juce::String note() const;
};
LookReach lookReach (const Show&, int presetIndex);
LookReach lookReach (const Show&, int presetIndex, const LookPreview&);

/** The Starter page: hand-picked factory looks that make a whole show on any rig, in the order a set uses them, with
    plain names. The indices are factory look numbers (shows refer to looks by number: they never move);
    tools/make_library.py checks that the looks there are still the ones named here. */
struct StarterLook
{
    int index;            // factory look (0-127)
    const char* name;     // plain name shown on the pad
    const char* use;      // what it's for, for the tooltip
};
const std::vector<StarterLook>& starterLooks();
/** The Starter page's place of a look (0-15), or -1. */
int starterSlot (int presetIndex);

/** Mood filters for the library: what a look is like, from tagLook. */
enum class LookMood : uint8_t { All, Calm, Colour, Hit, Strobe };
juce::String moodName (LookMood);
bool lookHasMood (const Show&, const Preset&, LookMood);

} // namespace sl
