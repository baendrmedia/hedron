#pragma once

#include "Model.h"
#include "StageRenderer.h"

#include <array>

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
/** Where the beam of a light that doesn't move meets the floor or the back wall (or 7 m out). */
V3 landingOf (const Fixture&, const FixtureType&, Size);
/** Does the show move it (pan, tilt)? Then it can't be aimed here, only mounted. */
bool isHead (const FixtureType&);

//==============================================================================
// Editing, Blender's way. Its axes: X across the stage (to the audience's right), Y into it (away from the audience),
// Z up.
enum class Axis { X, Y, Z };
V3 axisVector (Axis);
/** A direction turned round an axis (degrees, counterclockwise seen from the axis's tip). */
V3 turned (V3 v, V3 axis, float degrees);
/** The way a light that doesn't move points. */
V3 directionOf (const Fixture&, const FixtureType&, Size);
/** Points it that way (both views). */
void setDirection (Fixture&, const FixtureType&, V3 direction, Size);
/** Moves a light by metres; it keeps pointing the same way. */
void moveBy (Fixture&, const FixtureType&, V3 metres, Size);
/** Turns a light round an axis through itself. A moving head only has its mounting to turn, round Y (false: that
    axis does nothing to it). */
bool turnBy (Fixture&, const FixtureType&, V3 axis, float degrees, Size);
/** What editing changes about a light: copied from another state of the same light. */
void copyPlace (Fixture& to, const Fixture& from);
bool samePlace (const Fixture&, const Fixture&);
/** The light on the other side of the stage that mirrors this one (the same type, the same height and depth), -1: none. */
int partnerOf (const Show&, int light);
/** Puts a light where the mirror image of another one is, pointing the mirrored way. */
void mirrorPlace (Fixture& to, const Fixture& from);

/** What a frame looks like on stage. places: one per light of the show, where it's drawn. */
struct Scene
{
    Picture picture;
    std::vector<V3> places;
    Picture::Logo logo;                  // the band's, for the kick (empty: none)
    std::vector<Vertex> kit;             // the drum kit, kept from picture to picture
    std::array<float, 4> kitKey {};
    bool showKit = false;
    /** The band: who stands where. */
    struct Figure { int plays = 0; V3 at; bool mirrored = false; };
    std::vector<Figure> band;
};
/** A logo for the kick's black skin: its pixels, and a dark one turned light (it couldn't be seen on black). */
Picture::Logo logoFor (const juce::Image&, int version);
void buildScene (const Show&, const DmxFrame&, double timeSeconds, Scene&);
/** Then the rest of the picture, which needs nothing more of the show (so nobody waits for it): the drum kit and the
    band, `bandSeconds` into what they play; bored 0..1: waiting instead, `boredSeconds` into it (BandFigures::add),
    each in their own time. */
void finishScene (Scene&, double bandSeconds, double boredSeconds = 0.0, float bored = 0.0f);

//==============================================================================
enum class View { Audience, Drummer, Side, Top };
/** The way a view looks, turned by hand: yaw and pitch in degrees on top of the view's own, zoom (1 = the view's). */
struct Look { View view = View::Audience; float yaw = 0.0f, pitch = 0.0f, zoom = 1.0f; V3 pan {}; };
/** The flying camera: slowly round the stage and back, `seconds` into it; it glides there from where it is. */
void fly (Look&, double seconds, float dt);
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
    /** Where a point in the picture is on a plane through `at`; false when it looks along it or it's behind. */
    bool onPlane (juce::Point<float>, V3 at, V3 normal, V3& out) const;
    /** How far along a line through `at` the point in the picture is (metres); false when it looks along the line. */
    bool alongLine (juce::Point<float>, V3 at, V3 direction, float& metres) const;
    V3 forward() const { return f; }
    V3 right() const { return r; }
    V3 up() const { return u; }

private:
    V3 eye, f, r, u;
    float k, w, h;
};

/** A dragged light clicks into place: x and depth near a place that makes sense (the middle, opposite another
    light, behind the drums, beside them, the front edge...), within `reach` metres. What it clicked to, in words. */
juce::String snapPlace (const Show&, const std::vector<int>& dragged, float& x, float& depth, Size, bool across = true, bool deep = true, float reach = 0.18f);
/** And a height (metres): the floor, a stand, the truss. */
juce::String snapHeight (float& metres, float reach = 0.12f);
/** A depth in words: "behind the drums", "at the front edge"... */
juce::String depthName (float depth);
struct NamedDepth { float depth; const char* name; };
const std::vector<NamedDepth>& namedDepths();
/** After a light was moved in depth: behind the drum kit or not, for the front view and its role. It keeps pointing the
    same way. */
void settlePlace (Fixture&, const FixtureType&, const VisualSettings&);
/** What a line of sight meets first: a band member, the drum kit, the floor, the back wall, or the air 8 m out. In
    words: "the singer", "the floor". */
juce::String whatIsAt (const Show&, const Lens::Ray&, V3& out);

//==============================================================================
// A moving head's turn worked out from the spots it was aimed at (Calibrate > Heads, the set-up's Done step), instead of
// judging "straight up" and "level" by eye.

/** Where a moving head points for its angles (degrees: pan from facing the audience, tilt from the way its body
    stands, + forwards), as the stage view draws it. */
V3 headDirection (const Fixture&, float panDeg, float tiltDeg);
/** A spot whose place the stage view knows (metres): the band where it draws them (Singer at face height, Drummer,
    Guitar L, Guitar R / Bass at chest height), and Up, which is a direction (straight up), not a place. False for the
    rest (Audience, Floor, the band's own names: no place to go by). */
bool spotPlace (const Show&, const juce::String& position, V3& at, bool& isDirection);

/** A spot a head was aimed at, with the values sent to the head there (after its calibration, as the show plays it). */
struct HeadFitSpot { juce::String name; V3 at; bool direction = false; float pan = 128.0f, tilt = 128.0f; };
/** A head's aims at spots spotPlace knows (Up only for a head standing up: a hanging one is aimed as high as it goes). */
std::vector<HeadFitSpot> headFitSpots (const Show&, int fixture);

/** What the fit found. good: `cal` (the head's calibration with pan and tilt offset, range and invert worked out) points
    it within a few degrees of every spot; poor: the spots don't agree (where the head or the band stands in the stage
    view, or an aim, is off); tooFew: fewer than 3 spots; unclear: the spots are too close together, or in a line from
    the head, to tell. Only a good one is meant to be used. */
struct HeadFit
{
    enum class Verdict { good, poor, tooFew, unclear };
    Verdict verdict = Verdict::tooFew;
    Calibration cal;
    int spots = 0;
    float rms = 0.0f, worst = 0.0f;   // degrees between where `cal` points the head and the spots
    juce::String worstSpot;
    bool panRangeFound = false, tiltRangeFound = false;   // the ranges came from the spots (else kept: they couldn't tell)
    bool panInvertFound = false;      // the spots told which way round the pan goes (else kept)
};
/** Least squares over each axis's offset and range (a grid, then Levenberg-Marquardt), pan turned round or not tried
    both ways; of the ways that point the head alike (half a turn of pan with the tilt mirrored, a whole turn) the one
    with the smallest offsets. The fixture's own calibration is where it starts from (and what it keeps when the spots
    can't tell). */
HeadFit fitHead (const Fixture&, const FixtureType&, Size, const std::vector<HeadFitSpot>&);

} // namespace sl::stage3d
