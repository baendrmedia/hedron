#pragma once

#include "Model.h"
#include "StageRenderer.h"

namespace sl::stage3d
{

/** The 3D stage, from the show: where everything stands, where the lights point, the cameras, and what a drag with the
    mouse means. No drawing (StageRenderer.h) and no windows, so the tests can ask it anything.

    A light's place is the front view's: x is left to right, y how high (its floor is at 0.86, a full view height
    is 4 m); only how deep it stands is the 3D view's own (Fixture::depth). So the two can't disagree. */

/** The stage's size in metres. */
struct Size { float width = 8.0f, depth = 5.6f; };
Size stageSize (const VisualSettings&);

// Metres: x to the audience's right (0 the middle), y up from the stage, z towards the audience (0 the front edge)
float xOf (float showX, Size);             // Fixture::x -> metres
float zOf (float depth, Size);             // Fixture::depth -> metres
float heightOf (float showY);              // Fixture::y -> metres above the stage
float showYOf (float height);              // and back
/** How deep a light stands that nobody placed yet: behind the drums, beside the kit, on the truss, in front. */
float guessDepth (const Fixture&, const FixtureType&);
float depthOf (const Fixture&, const FixtureType&);
/** Hangs from the truss (drawn with one): high up and not on a stand. */
bool isHanging (const Fixture&, const FixtureType&);
V3 placeOf (const Fixture&, const FixtureType&, Size);

/** Where a light points for a frame (unit vector). */
V3 directionOf (const Fixture&, const FixtureType&, const DmxFrame&, Size);
/** The spot a light that doesn't move is on: where its beam meets the floor, the back wall, or 7 m out. */
V3 spotOf (const Fixture&, const FixtureType&, Size);
/** Aims a light that doesn't move at a spot, for both views (its angle in the front view, what it faces). */
void aimAt (Fixture&, const FixtureType&, V3 spot, Size);

/** What a frame looks like on stage. places: one per light of the show, where it's drawn. */
struct Scene { Picture picture; std::vector<V3> places; };
void buildScene (const Show&, const DmxFrame&, double timeSeconds, Scene&);

//==============================================================================
enum class View { Audience, Drummer, Side, Top };
/** The way a view looks, turned by hand: yaw and pitch in degrees on top of the view's own, zoom (1 = the view's). */
struct Look { View view = View::Audience; float yaw = 0.0f, pitch = 0.0f, zoom = 1.0f; bool turned() const { return yaw != 0.0f || pitch != 0.0f || zoom != 1.0f; } };
/** The camera for a picture that wide and high: the whole stage fits. */
Camera cameraFor (const Look&, Size, float width, float height);

/** Between places on the stage and points in the picture. */
class Lens
{
public:
    Lens (const Camera&, float width, float height);
    /** False: behind the camera. */
    bool project (V3, juce::Point<float>& out) const;
    struct Ray { V3 from, dir; };
    Ray through (juce::Point<float>) const;
    /** Metres per pixel at a place. */
    float metresPerPixel (V3) const;
    /** Where a point in the picture is on the floor; false above the horizon. */
    bool onFloor (juce::Point<float>, V3& out) const;
    /** Where a point in the picture meets the floor (the audience's too) or the back wall. */
    bool onSurface (juce::Point<float>, Size, V3& out) const;

private:
    V3 eye, f, r, u;
    float k, w, h;
};

/** A dragged light clicks into place: x and depth near a place that makes sense (the middle, opposite another
    light, behind the drums, beside them, the front edge...), within `reach` metres. What it clicked to, in words. */
juce::String snapPlace (const Show&, const std::vector<int>& dragged, float& x, float& depth, Size, float reach = 0.18f);
/** And a height (metres): the floor, a stand, the truss. */
juce::String snapHeight (float& metres, float reach = 0.12f);
/** A depth in words: "behind the drums", "at the front edge"... */
juce::String depthName (float depth);
struct NamedDepth { float depth; const char* name; };
const std::vector<NamedDepth>& namedDepths();
/** After a light was moved in depth: behind the drum kit or not, for the front view and its role. */
void settlePlace (Fixture&, const VisualSettings&);

} // namespace sl::stage3d
