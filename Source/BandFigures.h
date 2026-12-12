#pragma once

#include "StageRenderer.h"

#include <juce_core/juce_core.h>
#include <vector>

namespace sl::stage3d
{

/** The band on the 3D stage: figures that play (Resources/band.bin, made by tools/band/bake.py from Mixamo's Y Bot and
    four of its animations). A build without that file has none: the stage then shows plain figures. */
class BandFigures
{
public:
    enum class Clip { Guitar, Bass, Drums, Sing };
    static const BandFigures& get();
    bool there() const { return ! triangles.empty(); }
    /** How long an animation is before it starts again (seconds). */
    float length (Clip) const;

    struct Colours { V3 body { 0.20f, 0.20f, 0.22f }, joints { 0.035f, 0.035f, 0.04f }; };
    /** Adds a figure `seconds` into its animation, standing at `at` (metres), facing the audience; mirrored: the other
        way round (a left-handed drummer). What it plays or holds comes with it: a guitar, sticks, a microphone.
        bored 0..1: how far it is into waiting for the band to go on (the set stopped): `boredSeconds` into a bored
        while, which loops (idleLength): arms crossed and a foot tapping, a look at the watch, a look round. The
        drummer stays on the stool. In between the two the figure goes from one to the other. */
    void add (std::vector<Vertex>& out, Clip, double seconds, V3 at, bool mirrored, const Colours&,
              double boredSeconds = 0.0, float bored = 0.0f) const;
    static constexpr double idleLength = 14.0;

    int numVertices() const { return (int) points.size(); }
    int numTriangles() const { return (int) triangles.size(); }

private:
    BandFigures();
    bool load (const void* data, size_t size);

    struct Point { V3 at, normal; juce::uint8 part, bone[4]; float weight[4]; };
    struct Pose { float q[4]; V3 t; };                        // a turn and a shift, what it does to the rest pose
    struct Anim { juce::String name; int frames = 0; float fps = 20.0f; std::vector<Pose> poses; V3 strum; };
    struct Bone { juce::String name; V3 rest; };

    void poseAt (const Anim&, double seconds, std::vector<Pose>& out) const;
    /** The bored while, `seconds` into it; seated: from the drummer's pose `base` (his legs and back stay). */
    void boredAt (double seconds, const std::vector<Pose>* base, std::vector<Pose>& out) const;
    V3 jointOf (const std::vector<Pose>& pose, int bone) const;
    int boneNamed (const char*) const;

    std::vector<Point> points;
    std::vector<std::array<juce::uint16, 3>> triangles;
    std::vector<Bone> bones;
    std::vector<Anim> anims;
    int rightHand = -1, rightKnuckle = -1, leftHand = -1, leftKnuckle = -1, chest = -1, head = -1;
    std::vector<int> parent, aimAt;   // each bone's parent (-1: the hips), and the bone its own one points to (-1: none)
};

} // namespace sl::stage3d
