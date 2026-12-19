#pragma once

#include <set>

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

#include <array>
#include <vector>
#include <map>

namespace sl
{

constexpr int kUniverse    = 512;                       // channels in one DMX universe
constexpr int kUniverses   = 8;                         // Art-Net and sACN send up to eight; the DoReMiDi box drives two
                                                         // (DMX 513+ = universe 2), the Open DMX cable and the USB Pro one
constexpr int kChannels    = kUniverse * kUniverses;    // channels Hedron computes, both universes back to back
constexpr int kBanks       = 8;
constexpr int kPadsPerBank = 16;
constexpr int kNumPresets  = kBanks * kPadsPerBank; // 128 factory looks, one per MIDI note
/** After the factory looks come the band's own ("My looks", another 128): the shipped library can be regenerated
    without touching them. Song parts and flashes point at either. */
constexpr int kAllPresets  = kNumPresets * 2;
inline bool isUserPreset (int index) { return index >= kNumPresets; }

using DmxFrame = std::array<uint8_t, kChannels>;
using ChannelMask = std::array<bool, kChannels>;

/** A name nothing has yet: `base` itself, else "base 2", "base 3" ... (taken (name): is it in use?). */
template <typename Taken>
juce::String numberedName (const juce::String& base, Taken&& taken)
{
    auto name = base;
    for (int n = 2; taken (name); ++n) name = base + " " + juce::String (n);
    return name;
}

//==============================================================================
enum class ChannelKind : uint8_t
{
    Generic, Dimmer, Red, Green, Blue, White, Amber, UV, Strobe,
    Pan, PanFine, Tilt, TiltFine, ColorWheel, Gobo, Speed, Haze, Fan,
    Program,     // built-in programs / function select; most fixtures need it at 0 for DMX control
    Prism,
    NumKinds
};

juce::String kindName (ChannelKind);
ChannelKind kindFromName (const juce::String&, bool* ok = nullptr);
juce::StringArray allKindNames();
bool isColourKind (ChannelKind);

enum class FixtureShape : uint8_t { Par, Bar, MovingHead, Strobe, Wash, Haze, NumShapes };
juce::String shapeName (FixtureShape);
FixtureShape shapeFromName (const juce::String&);
juce::StringArray allShapeNames();

//==============================================================================
/** What a light is for on stage. Factory looks are written for roles ("front left red"), so Hedron can rebuild
    them for any rig. Auto works it out from the light's type and place. */
enum class FixtureRole : uint8_t { Auto, Front, Back, Bar, Head, Centre, NumRoles };
juce::String roleName (FixtureRole);          // "auto", "front", ...
juce::String roleLabel (FixtureRole);         // "Front", "Moving head", ...
FixtureRole roleFromName (const juce::String&);

/** Dimmer curve: how a light's brightness (0..1, as the show means it) becomes what's sent to it. Linear sends it as
    it is; LED (square law) makes an LED's fades even to the eye, as a lamp's would be (half way = a quarter of the
    power); S-curve eases in and out (smooth at both ends of a fade). Applied to the dimmer channel, or the colour
    channels of a light without one, on the way out (the stage view shows the light as the show means it). */
enum class DimmerCurve : uint8_t { Linear, Led, SCurve, NumCurves };
juce::String curveName (DimmerCurve);        // "linear", "led", "s-curve" (saved)
juce::String curveLabel (DimmerCurve);       // "Linear", "LED (square law)", "S-curve"
DimmerCurve curveFromName (const juce::String&);
/** 0..1 in, 0..1 out. */
float applyCurve (DimmerCurve, float level);

struct FixtureType
{
    juce::String name;
    FixtureShape shape = FixtureShape::Par;
    std::vector<ChannelKind> channels;
    /** Colour wheel: DMX value of each colour's slot ("red" -> 14). Empty: Hedron uses the open (white) slot. */
    std::map<juce::String, int> wheel;

    int numChannels() const { return (int) channels.size(); }
    int indexOfKind (ChannelKind k, int occurrence = 0) const;
    juce::String channelListString() const;            // "Dimmer, Red, Green, Blue"
    static bool parseChannelList (const juce::String&, std::vector<ChannelKind>& out, juce::String& error);
};

/** Per-light calibration.
    Output side (changes what's sent to the light): colour gains, maximum dimmer, pan/tilt invert and limits.
    Geometry (only for the preview): pan/tilt range in degrees (and, from old sets, the centres below). */
struct Calibration
{
    float gainR = 1.0f, gainG = 1.0f, gainB = 1.0f, gainW = 1.0f, gainA = 1.0f, gainUV = 1.0f;
    float dimmerMax = 1.0f;

    float panRange = 540.0f, tiltRange = 270.0f;   // degrees across the full DMX range
    /** Legacy: the DMX values the stage view takes as facing the audience (pan) and straight along the base axis
        (tilt), for a head without a movement range. Only a set saved by the old Calibrate page can hold anything but
        128 (no control sets them now); the output never uses them; saved only when not 128. */
    int panCentre = 128, tiltCentre = 128;
    bool panInvert = false, tiltInvert = false;
    int panMin = 0, panMax = 255, tiltMin = 0, tiltMax = 255;
    /** Output: added to pan / tilt (after invert) so the real head points where the look means it to:
        set by the alignment steps on the Calibrate tab. Looks are written for 128 = facing the audience /
        straight up; the stage view draws that, and these make the real head match. */
    int panOffset = 0, tiltOffset = 0;

    /** Where the head may move (the band's choice, Calibrate's step 4): the span its looks use (fitted once:
        lookTiltLo..Hi, lookPanLo..Hi, look values) is spread over these angles, for the real head and the stage view
        alike, so looks that only sway a little use the whole range. Off: the looks move it as written. */
    bool rangeOn = false;
    /** Not saved: the guided set-up (Calibrate > Heads) lifts the range while it aligns the head, so its steps point
        the head at real angles (straight up, level ...); the range is back on as soon as the set-up leaves those steps. */
    bool rangePaused = false;
    /** The movement range as it works right now (on, and not lifted by the set-up). */
    bool ranged() const { return rangeOn && ! rangePaused; }
    /** The guided set-up (Calibrate > Heads) went through to its end for this head (saved). */
    bool aligned = false;
    float tiltFrom = 0.0f, tiltTo = 90.0f;     // degrees from straight up, + = forwards (the way pan points)
    float panFrom = -45.0f, panTo = 45.0f;     // degrees from facing the audience (+ = pan value above 128's side)
    int lookTiltLo = 0, lookTiltHi = 255, lookPanLo = 0, lookPanHi = 255;
    /** A look's tilt / pan value as an angle within the range (degrees from up / from the audience). */
    float rangedTiltDeg (float lookValue) const { return spread (lookValue, lookTiltLo, lookTiltHi, tiltFrom, tiltTo); }
    float rangedPanDeg (float lookValue) const  { return spread (lookValue, lookPanLo, lookPanHi, panFrom, panTo); }
    /** The same as a look value again (128 = up / at the audience), as the alignment's offsets expect. */
    float rangedTilt (float lookValue) const { return juce::jlimit (0.0f, 255.0f, 128.0f + rangedTiltDeg (lookValue) / juce::jmax (1.0f, tiltRange) * 255.0f); }
    /** A pan / tilt value as the looks mean it, as far as the real head goes: what's sent (turned round, shifted by the
        alignment) is held inside the limits; this is that, seen from the look's side again. */
    float heldPan (float lookValue) const  { return held (lookValue, panInvert, panOffset, panMin, panMax); }
    float heldTilt (float lookValue) const { return held (lookValue, tiltInvert, tiltOffset, tiltMin, tiltMax); }
    static float held (float v, bool invert, int offset, int lo, int hi)
    {
        const float sent = juce::jlimit ((float) lo, (float) hi, (invert ? 255.0f - v : v) + (float) offset) - (float) offset;
        return invert ? 255.0f - sent : sent;
    }
    float rangedPan (float lookValue) const  { return juce::jlimit (0.0f, 255.0f, 128.0f + rangedPanDeg (lookValue) / juce::jmax (1.0f, panRange) * 255.0f); }
    static float spread (float v, int lo, int hi, float from, float to)
    {
        const float t = hi > lo ? juce::jlimit (0.0f, 1.0f, (v - (float) lo) / (float) (hi - lo)) : 0.5f;
        return from + t * (to - from);
    }

    /** What goes out to the head for a look's pan / tilt value: the range (when it works), then turned round and
        shifted by the alignment, held inside the limits (Corrections::apply, for these two channels). */
    int sentPan (float lookValue) const;
    int sentTilt (float lookValue) const;
    /** The look value that sends `sent` (the other way round, without the limits; may be outside 0-255, or, with a range,
        outside the looks' span when the range can't reach it). */
    float lookForSentPan (float sent) const;
    float lookForSentTilt (float sent) const;

    bool isDefault() const;
    float gainFor (ChannelKind) const;
};

/** The set-up's flip check: the head reached one spot two ways, half a turn of pan apart (`steps` DMX values between
    them): its whole pan range in degrees. And its level step: the head leaned from straight up to level (`steps` DMX
    values above or below 128): its whole tilt range. Both held to what a moving head can have. */
float panRangeFromHalfTurn (int steps);
float tiltRangeFromLevel (int steps);

struct Fixture
{
    juce::String name;
    int typeIndex = 0;
    int address   = 1;      // DMX start address within its universe, 1-based

    /** 0-based index into Hedron's frame, which holds universe 1 then universe 2. */
    int firstChannel() const { return (universe - 1) * kUniverse + address - 1; }
    /** "9" on universe 1, "2/9" on universe 2. */
    juce::String addressText() const { return universe > 1 ? juce::String (universe) + "/" + juce::String (address) : juce::String (address); }
    float x = 0.5f;         // stage position, 0..1
    float y = 0.15f;
    float aim = 0.0f;       // beam direction in degrees, 0 = straight down, positive = to the right
    float size = 1.0f;
    float rotation = 0.0f;     // body rotation in degrees (90 = a bar standing upright)
    float beamWidth = 1.0f;    // beam spread for this light, times the global beam width
    bool faceAudience = false; // light points at the audience: drawn as a glowing face, no beam
    bool faceBand = false;     // light in front of the stage pointing back at the band: drawn from behind, its light
                               // washing over the band and the back wall (Aim turns it left or right)
    bool onStand = false;      // draw a stand from the fixture down to the floor
    bool houseLight = false;   // colour locked to a warm white: only its brightness follows the show (no strobe)
    bool behindDrums = false;  // drawn behind the drum kit (e.g. drum backlights)
    Calibration cal;
    int universe = 1;       // 1 or 2: which DMX line (cable run) the light is on (kept last so older {name, type, address, ...} initialisers still work)
    FixtureRole role = FixtureRole::Auto;
    /** A moving head: where it points for each named head position (Show::headPositions), as the looks write pan and
        tilt (128 = facing the audience / straight up; the calibration makes the real head match). Set on the
        Calibrate tab by aiming the head; a position it has no aim for uses a first guess (headPositionGuess). */
    struct Aim { int pan = 128, tilt = 128; bool operator== (const Aim& o) const { return pan == o.pan && tilt == o.tilt; } };
    std::map<juce::String, Aim> aims;
    /** How its brightness is sent out (the dimmer, or the colours of a light without one). Linear for lights from
        before curves (a show looks as it did); a light added now gets LED when its type mixes colour (defaultCurveFor). */
    DimmerCurve curve = DimmerCurve::Linear;
    /** The 3D stage view: how far from the back wall it stands (0 the back wall, 1 the stage's front edge, up to 1.6 in
        front of the stage); < 0: not set, Hedron guesses (stage3d::guessDepth). Left to right and how high are x and y:
        the front view is what the audience sees of the same place. */
    float depth = -1.0f;
    /** A light that doesn't move, aimed in the 3D view: the spot its beam is on (x as `x`, metres above the stage, depth
        as `depth`). Not aimed there: from its aim and what it faces. */
    bool aimedAt = false;
    float aimX = 0.5f, aimHeight = 0.0f, aimDepth = 0.5f;
    /** The band's own gear, which goes with it to every room: the same light (by name) on every rig of the set, kept
        the same there (its type, address, place, calibration); a new rig for a venue can start with just these. */
    bool travels = false;
};

/** The curve a newly added light of this type gets: LED for types that mix colour (red, green, blue, white, amber
    channels), linear for the rest (a plain dimmer, a hazer). */
DimmerCurve defaultCurveFor (const FixtureType&);

/** A light's role, with Auto worked out (moving head, bar, behind the drums, in the middle, else front). */
FixtureRole effectiveRole (const Fixture&, const FixtureType*);
/** A role as a word in a look's or pad's name: "Bars", "Front", "Drums", "Heads", "Centre". */
juce::String roleWord (FixtureRole);
/** Moving heads stand in for nothing: when a rig has none, the lights that take their place (the first the rig has). */
std::vector<FixtureRole> headStandIns();
/** A name about moving heads ("Heads flicker 1/16") about other lights instead ("Bars flicker 1/16"); "" when it
    doesn't mention heads. */
juce::String nameForStandIn (const juce::String& name, FixtureRole standIn);
/** 'L', 'R' or 'C' (middle of the stage). */
char fixtureSide (const Fixture&);

/** Brightness trims: one per kind of light (Front, Back, Bar, Head, Centre; indexed by FixtureRole, Auto unused),
    1 = as the looks say, 0.5 = half as bright, 1.5 = half as bright again (up to full). The engine applies them last,
    after the looks and pads and before the master: a small club needs the front down and the back up. */
constexpr float kMaxTrim = 1.5f;
using Trims = std::array<float, (size_t) FixtureRole::NumRoles>;
inline Trims neutralTrims() { Trims t; t.fill (1.0f); return t; }
inline bool isNeutral (const Trims& t) { for (float v : t) if (std::abs (v - 1.0f) > 1.0e-4f) return false; return true; }
/** The roles that have a trim, in the order the Calibrate tab lists them. */
constexpr FixtureRole kTrimRoles[] = { FixtureRole::Front, FixtureRole::Back, FixtureRole::Bar, FixtureRole::Head, FixtureRole::Centre };
/** Trims as text for a file ({"front": 0.8, "back": 1.2}: only the ones that aren't 100 %) and back. */
juce::var trimsToVar (const Trims&);
Trims trimsFromVar (const juce::var&);
/** One light's channels with its trim applied (`channels`: its values in the type's order, 0-255 and up): the dimmer
    when it has one, else its colour channels, pushed up no further than the brightest one reaching full so the colour
    stays the same. */
void applyTrim (const FixtureType&, float trim, float* channels);

/** Named head positions ("Singer", "Drummer", "Audience"...) the moving heads can be aimed at. */
juce::StringArray defaultHeadPositions();
constexpr int kMaxHeadPositions = 8;
/** Where a head points for a position nobody aimed it at yet: a first guess from the name and the head's side of the
    stage (Singer: the middle of the front, Drummer: behind, Audience: out over the crowd, Up: straight up). */
Fixture::Aim headPositionGuess (const juce::String& position, char side);

/** Output corrections for one universe, flattened from the lights' calibration so the audio thread
    can apply them cheaply. */
struct Corrections
{
    std::array<float, kChannels> gain;
    std::array<uint8_t, kChannels> lo, hi;
    std::array<bool, kChannels> invert;
    std::array<int16_t, kChannels> offset;
    std::array<DimmerCurve, kChannels> curve;   // on the light's intensity channels (before the gain)
    // a head's movement range (Calibration::rangeOn): spanLo..spanHi spread over rangeFrom..rangeTo (look values)
    std::array<bool, kChannels> ranged;
    std::array<uint8_t, kChannels> spanLo, spanHi;
    std::array<float, kChannels> rangeFrom, rangeTo;
    bool any = false;

    Corrections()
    {
        gain.fill (1.0f); lo.fill (0); hi.fill (255); invert.fill (false); offset.fill (0); curve.fill (DimmerCurve::Linear);
        ranged.fill (false); spanLo.fill (0); spanHi.fill (255); rangeFrom.fill (0.0f); rangeTo.fill (255.0f);
    }
    void apply (DmxFrame&) const;
};

//==============================================================================
// FadeHalf: full at the start of the cycle, fading to dark over its first half, dark for the second (a moving head
// that's lit going one way and dark coming back)
enum class FxShape : uint8_t { None, Sine, Triangle, SawUp, SawDown, Square, Pulse, Random, SmoothRandom, FadeHalf, NumShapes };
juce::StringArray allFxShapeNames();

/** Per note effect speed: a part's or a flash hit's note can play its look's effects faster or slower, written in
    the note's velocity. Velocities 1-6 are the speeds (a pad controller hardly ever sends those), everything else is
    normal speed. */
constexpr int kNormalVelocity = 100;
float speedForVelocity (int velocity);       // 1 = the look's own speed
int velocityForSpeed (float speed);          // kNormalVelocity for 1
const std::vector<float>& noteSpeeds();      // 0.25, 0.5, 2/3, 1, 1.5, 2, 4
juce::String speedLabel (float speed);       // "1/4x", "1/2x", "2/3x", "", "1.5x", "2x", "4x"

struct ChannelFx
{
    FxShape shape = FxShape::None;
    uint8_t high  = 255;    // the effect moves between the preset value and this value
    float rate    = 1.0f;   // beats per cycle
    float phase   = 0.0f;   // 0..1, offset within the cycle (use it to build chases)
};

/** Beat lengths offered for effect rates. */
const std::vector<float>& fxRates();

/** Note-value fade lengths in beats (4/4): 1/16 note up to 4 bars, with names. */
struct FadeNote { float beats; const char* name; };
const std::vector<FadeNote>& fadeNotes();
juce::String fadeDescription (float fadeMs, float fadeBeats);
juce::String fxRateName (float beats);

/** One step of a look written as intent: a colour, a channel value or an effect, for the lights with a role on a side. */
struct LookOp
{
    /** Position: the moving heads point at a named head position (`colour` holds its name), each head where it was
        aimed for it on the Calibrate tab, so the beams land on the singer whatever the rig. */
    enum class Type : uint8_t { Colour, Set, Fx, Position } type = Type::Set;
    FixtureRole role = FixtureRole::Front;
    char side = 'C';
    juce::String colour;      // Colour; Position: the position's name
    int level = 255;          // Colour: dimmer
    ChannelKind kind = ChannelKind::Dimmer;   // Set, Fx
    int value = 0;            // Set
    FxShape shape = FxShape::None;            // Fx
    int high = 255;
    float rate = 1.0f, phase = 0.0f;
    bool stagePhase = false;  // Fx: phase follows the light's place across the stage (chases)
    int spread = 0;           // with stagePhase: 0 left to right, 1 right to left, 2 outside in, 3 inside out
    int base = -1;            // Fx: the channel's value under the effect, -1 = leave it
    /** Set, Fx: a value that only means something on this fixture type (a gobo or prism slot, a colour wheel slot
        that has no colour name, an unnamed channel). Lights of other types are left as they are (open, no prism). */
    juce::String forType;
    /** Colour: "main", "accent" or "neutral": in a song with a colour palette the light takes that colour of it
        instead (a factory look that's about something else than its colour); `colour` in a song without one. */
    juce::String slot;
    /** Who the step is for, when not a role and side: one light by name (a light this rig doesn't have: nobody), or one
        of the band's groups by name (its lights on the rig that plays). A light's step beats its group's and its role's,
        as it comes after them. */
    juce::String light, group;
};

/** A song's colours, as a lighting designer gives each song one colour identity: its main colour, an accent for the
    big moments, and a neutral (a warm or a cold white). Colours as looks name them ("red", "#FF8C00"). */
struct SongPalette
{
    juce::String name;                   // "Crimson & amber"
    juce::String main, accent, neutral;

    bool isSet() const { return main.isNotEmpty(); }
    /** The colour of a slot ("main", "accent", "neutral"), "" when there's none. */
    juce::String colourFor (const juce::String& slot) const;
    bool sameColours (const SongPalette& o) const { return main == o.main && accent == o.accent && neutral == o.neutral; }
};

/** The palettes Hedron offers (rock and metal stages: no greens or yellows). */
const std::vector<SongPalette>& palettePresets();
/** The palette a name or one word of it names ("Crimson & amber", "crimson", "uv", "deep-blue"), nullptr when none. */
const SongPalette* findPalette (const juce::String& nameOrWord);
/** The palette a song starts in when its first part's marker names a colour ("red" -> Crimson & amber). */
const SongPalette* paletteForColour (const juce::String& colourWord);
/** A look colour as people say it: "red", "amber", "deep blue" (an unknown exact colour: its "#RRGGBB"). */
juce::String colourLabel (const juce::String& colour);

/** A look colour as (R, G, B, W): a named one ("red", "warm") or an exact one, "#RRGGBB" or "#RRGGBBWW". False when
    the name isn't known. */
bool lookColourRgbw (const juce::String& colour, std::array<int, 4>& rgbw);
/** An exact colour for a look: "#RRGGBB", or "#RRGGBBWW" when w > 0. */
juce::String hexLookColour (int r, int g, int b, int w = 0);
/** The slot of a colour wheel (the type's named slots) nearest to a colour, -1 when the wheel names no slot with a
    known colour. */
int nearestWheelSlot (const FixtureType&, const std::array<int, 4>& rgbw);

struct FixtureSelector { FixtureRole role = FixtureRole::Front; char side = 'C'; };

struct Preset
{
    juce::String name;
    float fadeMs = 0.0f;
    float fadeBeats = 0.0f;   // > 0: fade length in beats (follows the tempo) instead of fadeMs
    std::array<uint8_t, kChannels> values {};
    std::array<ChannelFx, kChannels> fx {};
    bool autoMade = false;    // made by "Parts from markers": its slot may be reused once nothing uses it

    bool isEmpty() const;
    void clear();
};

bool samePreset (const Preset&, const Preset&);

/** One light's part of a look as another model takes it: each channel's value and effect (read from `from` at
    fromFirst in `source`) goes to the channel that does the same on `to` (at toFirst in `look`), the first of its kind
    when the new model has more of them (a bar's segments); channels it had nothing for are 0. A model without a dimmer
    before is full where it had colour; one without a dimmer after takes the dimmer (and its effect) into its colours;
    white goes into red, green and blue on a model without it. Only the new channels are written. */
void lightAsModel (const Preset& source, const FixtureType& from, int fromFirst, Preset& look, const FixtureType& to, int toFirst);

/** A factory look as intent, rebuilt for whatever rig is patched. */
struct LookSpec
{
    int index = -1;
    juce::String name;
    float fadeBeats = 0.5f;
    std::vector<LookOp> ops;
    // the look as Hedron last built it (not saved): if the preset no longer matches, someone edited it by hand,
    // and Hedron stops rebuilding it
    Preset rendered;
    bool hasRendered = false;
};

/** A look the band made (My looks), read into intent like a factory look (LookOps by role and side) so it follows
    the rig. Only when the intent builds the look back exactly (within 1 DMX step) on the rig it was made on does it
    follow the rig; otherwise it stays as made, with the reason. */
struct HandLook
{
    LookSpec spec;               // index, name and ops (as read from the look)
    bool follows = false;        // the ops build it back exactly: it follows the rig
    bool keep = false;           // "Keep exactly as made": never rebuilt on the rig it was made on
    juce::String reason;         // why it doesn't follow ("the two left front lights differ"); "" when it does
    juce::String rig;            // the rig it was made (or last changed) on
    juce::String rigKey;         // that rig's lights as they were then (Show::rigKey)
    Preset made;                 // the look as made
    // what Hedron last put in the slot (not saved): a slot that no longer matches was changed by hand, and is read again
    Preset shown;
    bool hasShown = false;
    bool readAgain = false;      // (not saved) read once more with what Hedron can say now (groups, single lights)
};

/** What a look does, read from its channels as intent for the rig it's on. */
struct LookReading
{
    std::vector<LookOp> ops;
    bool exact = false;          // the ops build the look back (values within 1, the same effects)
    juce::String reason;         // when not: why, in a few plain words
};

/** One rig: the lights of one room or stage, their types, where they stand, their roles and calibration. */
struct Rig
{
    juce::String name;
    std::vector<FixtureType> types;
    std::vector<Fixture> fixtures;
};
inline const char* firstRigName() { return "Our rig"; }

/** A group of lights the band names ("Singer special", "Outer bars"), as a lighting desk has them. It belongs to the
    set, and on each rig it holds lights of that rig, in the group's order, by their names: a light that gets a new
    address or type keeps its groups, and a renamed one stays in them under its new name. On a rig where it
    wasn't set up, it holds the lights of the same names (as the first rig it was set up on lists them). The groups
    made from the kinds of lights (All, Front, Front L ...) aren't kept: Show::autoGroups works them out. */
struct LightGroup
{
    juce::String name;
    std::map<juce::String, juce::StringArray> lights;   // by rig name: its lights' names, in the group's order
};

/** A group made from the kinds of lights ("All", "Front", "Front L", "Drums" ...): its lights on the rig in use, left
    to right. */
struct AutoGroup
{
    juce::String name;
    std::vector<int> lights;
};

//==============================================================================
struct VisualSettings
{
    juce::Colour background { 0xff0a0704 };
    juce::Colour floor      { 0xff1a1007 };
    juce::Colour truss      { 0xff6e4f1c };
    float glow        = 0.8f;
    float beamLength  = 0.65f;
    float beamWidth   = 0.35f;
    float fixtureSize = 1.0f;
    float hazeBoost   = 0.3f;   // extra beam visibility, on top of any haze channels
    bool showLabels   = true;
    bool showAddress  = false;
    bool showBeams    = true;
    bool showTruss    = true;
    bool editLayout   = false;  // drag fixtures around
    bool showDrums    = true;   // drum kit silhouette on stage
    float drumX       = 0.5f;   // 0..1 across the stage
    juce::String kickLogo;      // the band's logo on the kick drum: an image (PNG), base64; "" = none
    bool drumLeftHanded = false; // the kit set up for a left-handed drummer (hi-hat on the audience's left)
    float drumSize    = 1.0f;
    float stageWidth  = 8.0f;    // the 3D view's stage, metres across (it's 0.7 times that deep)
    bool showBand     = true;    // figures for the band on the 3D stage
    // the banner with the logo on the 3D stage's back wall
    bool showBanner   = true;
    float bannerX     = 0.5f;    // 0..1 across the stage, where its middle is
    float bannerHeight = 1.95f;  // its lower edge above the floor, metres
    float bannerSize  = 1.0f;    // 1: about 42 % of the stage's width, at most 4.2 m
};

struct MidiInSettings
{
    int channel       = 0;      // 0 = omni, else 1..16
    int firstNote     = 0;      // MIDI note that selects part 1 (or library look A1)
    int masterCC      = 7;      // -1 = off
    int blackoutCC    = 8;      // -1 = off, value >= 64 = blackout
    bool programChange = true;  // program change n selects song n+1 (or library look n+1)
    bool notesSelectParts = true; // notes pick parts of the current song; false = library looks directly
    int nextCC        = 20;     // -1 = off, value >= 64 = next part (a foot switch)
    int prevCC        = 21;     // -1 = off, value >= 64 = previous part
    float freeBpm     = 120.0f; // tapped / fixed tempo; used when not following the host, or the host gives none
    bool followHost   = true;   // use the DAW's tempo and song position when it has them
    int tapCC         = 22;     // -1 = off, value >= 64 = tap
    int flashFirstNote = 96;    // C7: this note and the 15 above it are the flash pads; -1 = off
    int songCC        = 23;     // -1 = off, value n = song n+1 (VST3 hosts don't pass program changes to plugins)

    // stage mode: buttons (and these CCs, value 64+) drive REAPER over OSC
    int stagePlayCC     = 24;   // play / stop
    int stageNextSongCC = 25;
    int stagePrevSongCC = 26;
    int stagePanicCC    = 27;   // stop and blackout
    int oscPort         = 8000; // REAPER's OSC listen port on this computer, -1 = don't send
    bool stageRecord    = false;// PLAY records too (the armed tracks, e.g. every channel of the mixer)
};

//==============================================================================
/** One part of a song (Intro, Verse, Chorus...): a label and the library look it uses. */
struct SongPart
{
    juce::String label;
    int preset = 0;   // index into Show::presets (the library)
    double seconds = -1.0;   // where the part starts in the DAW's timeline (from the generated cues, or learned while
                             // playing), so stage mode can send REAPER there; -1 = not known yet
    bool keep = false;       // "Parts from markers" leaves its look alone
    bool ownColours = false; // its look plays in the look's own colours, not in the song's palette

    // musical fades (all optional: a part without them changes looks as its look says)
    /** Its own fade in, over the look's: fadeBeats > 0 is that many beats (follows the tempo), else fadeMs (0 = a cut).
        Off (ownFade false): the look's own fade. */
    bool ownFade = false;
    float fadeBeats = 0.0f, fadeMs = 0.0f;
    bool fadeByHand = false;      // its fade, fade out or ramp were set by hand: building from markers again keeps them
    /** > 0: the lights fade to black over this many beats before the next part starts (where Hedron knows when that
        is: the song playing with its parts placed in the timeline). */
    float fadeOutBeats = 0.0f;
    /** Brightness at the part's start and at its end, 0..1 (a build-up: 0.3 to 1). Over the part as placed in the
        timeline; where that isn't known, over kRampBeatsUnknown beats. 1 and 1: none. */
    float rampFrom = 1.0f, rampTo = 1.0f;
    static constexpr float kRampBeatsUnknown = 32.0f;   // 8 bars

    bool ramps() const { return rampFrom < 0.999f || rampTo < 0.999f; }
    bool sameFades (const SongPart& o) const
    {
        return ownFade == o.ownFade && fadeBeats == o.fadeBeats && fadeMs == o.fadeMs && fadeByHand == o.fadeByHand
               && fadeOutBeats == o.fadeOutBeats && rampFrom == o.rampFrom && rampTo == o.rampTo;
    }
    void copyFades (const SongPart& o)
    {
        ownFade = o.ownFade; fadeBeats = o.fadeBeats; fadeMs = o.fadeMs; fadeByHand = o.fadeByHand;
        fadeOutBeats = o.fadeOutBeats; rampFrom = o.rampFrom; rampTo = o.rampTo;
    }
};
/** A part's fade in as words: "look's own (1 bar)", "cut", "1 bar", "500 ms". */
juce::String partFadeDescription (const SongPart&, const Preset* look = nullptr);

struct Song
{
    juce::String name;
    std::vector<SongPart> parts;
    int region = -1;         // the REAPER region it is (its number), -1 = none known
    juce::String regionName; // that region's name when last seen: a rename in REAPER renames the song
    /** Its colours: Parts from markers lights it in them, and the factory looks and pads that take a song's colour
        play in them. Not set: the looks show their own colours (as before palettes). */
    SongPalette palette;
};

/** A flash (bump) button: while on, the listed lights take their channels from a library look,
    overriding whatever the main look does with them. */
/** Which channels of its lights a flash pad takes, so pads can be layered: a position pad (where the moving heads
    point) under a colour pad under a gobo pad. */
enum class FlashPart : uint8_t
{
    All,        // every channel
    Position,   // pan, tilt and their speed only
    Look,       // everything except the position (colour, brightness, gobo, strobe)
    Beam        // gobo and prism only
};
bool flashPartTakes (FlashPart, ChannelKind);
juce::String flashPartName (FlashPart);       // "", "position", "look", "beam"
FlashPart flashPartFromName (const juce::String&);

struct Flash
{
    juce::String name;
    int preset = -1;                 // library look, -1 = empty pad
    std::vector<int> fixtures;       // lights it overrides
    bool latch = false;              // press on / press off instead of only while held
    bool bump = false;               // dimmers only: the lights flash in the colours of the look that's on
    float releaseBeats = 0.0f;       // > 0: after letting go it fades out over this many beats instead of cutting off
    FlashPart part = FlashPart::All; // which of its lights' channels it takes (e.g. only where moving heads point)
    /** Until the next downbeat: a hit drawn or recorded on the Timeline lasts until the 1 of the next bar (a
        blackout that holds to the downbeat, then the look comes back). */
    bool toDownbeat = false;
    std::vector<FixtureSelector> selectors;   // factory pads: which roles they take, so they follow the patch
    /** "main", "accent" or "neutral": in a song with a colour palette the pad hits in that colour of it (a factory
        look's colours replaced); "" = its look's own colours. */
    juce::String paletteSlot;
    juce::String factoryName;        // a factory pad moved to other lights (the rig has none of its own): its name before
    /** A pad set up by hand (no selectors): its lights on the other rigs where they were set by hand too, by rig name
        (the rig in use has them in `fixtures`). */
    std::map<juce::String, std::vector<int>> rigFixtures;
    /** A pad set up by hand: its lights as they were where they were last set by hand (by name, role and side), so on
        a rig where nobody set them it takes the same lights (by name), else the lights with the same role and side, and
        takes them again whenever that rig's patch changes. homeAll: it had every light there (takes every light). */
    struct PadLight { juce::String name; FixtureRole role = FixtureRole::Front; char side = 'C'; };
    std::vector<PadLight> home;
    bool homeAll = false;
    /** The rigs where its lights were set by hand. */
    std::set<juce::String> handRigs;
    /** Not saved: the lights Hedron last knew it had on the rig in use (a difference is a change by hand). */
    std::vector<int> placed;
    bool placedKnown = false;
    /** > 0: pressed, it fades in over this many beats instead of cutting in (a blackout pad with this and a fade out:
        the lights fade to black and back). Last, so the pads written out in braces keep their order. */
    float attackBeats = 0.0f;
    /** A pad that lights a group (the band's own or one made from the kinds of lights): on every rig it takes the group's
        lights there, and follows when the group changes. Lights set by hand on the pad end it. */
    juce::String group;

    bool isEmpty() const { return preset < 0; }
};

constexpr int kNumFlashes = 48;               // 6 pages of 8; MIDI reaches as many as fit above the first note

enum class OutputMode : uint8_t { Off, MidiPluginOut, MidiDevice, OpenDmx, ArtNet, Sacn, UsbPro };   // (saved by number: add at the end)
juce::StringArray allOutputModeNames();

enum class MidiEncodeMode : uint8_t { NoteVelocity, ControlChange, BoxSetup };

struct OutputSettings
{
    OutputMode mode = OutputMode::Off;
    juce::String deviceName;          // MIDI output or Open DMX device; Art-Net / sACN: the address (empty: everyone)
    MidiEncodeMode encode = MidiEncodeMode::NoteVelocity;
    int baseChannel = 1;              // MIDI channel used for DMX 1..128 (next one for 129..256, ...)
    int universe2Channel = 0;         // MIDI channel universe 2 starts on; 0 = carry on counting from universe 1
    int noteOffset  = 0;              // MIDI note (or CC) used for DMX channel 1
    float rateHz    = 40.0f;          // frames per second sent out
    int artNetUniverse = 0;           // Art-Net: the universe DMX 1-512 goes out as (513-1024 as the next one)
    int sacnUniverse = 1;             // sACN (E1.31): the same, counted from 1
    int sacnPriority = 100;           // sACN: how much Hedron's data counts against other senders of the same universe
                                      // (0-200; a venue's desk at 100 and Hedron above it: Hedron's wins, below: the desk's)
    float lightDelayMs = 0.0f;        // light timing: > 0 the lights later, < 0 earlier (Hedron then reports that much
                                      // latency to the host); the stage view stays with the sound either way
    float stageDelayMs = 0.0f;        // stage view timing: > 0 the stage view later, < 0 earlier than the sound
                                      // (while REAPER plays: it follows REAPER's audible position plus this)

    /** BoxSetup mode: the message the box listens to for each DMX channel, read from the box's own
        setup file. Entry = MIDI status << 8 | number, 0 = the box has no mapping for that channel. */
    std::vector<uint16_t> boxMap;
    juce::String boxSetupName;        // file it came from, shown in the UI

    uint16_t boxMessageFor (int dmxChannel) const
    {
        return juce::isPositiveAndBelow (dmxChannel, (int) boxMap.size()) ? boxMap[(size_t) dmxChannel] : (uint16_t) 0;
    }
};

//==============================================================================
struct Show
{
    Show();

    std::vector<FixtureType> types;     // the rig in use: its types and lights (the set's other rigs are in `rigs`)
    std::vector<Fixture> fixtures;
    std::vector<Preset> presets;        // the look library, always kAllPresets long: factory looks, then My looks
    std::vector<LookSpec> lookSpecs;    // the factory looks as intent (from the library builder); empty = none
    std::vector<HandLook> handLooks;    // My looks read as intent, by slot
    /** The set's rigs, at least one. rigs[activeRig] is the rig in use: its types and lights are `types` and
        `fixtures` (its own copies here aren't kept up to date). Looks, pads, parts and songs are shared. */
    std::vector<Rig> rigs { Rig { firstRigName(), {}, {} } };
    int activeRig = 0;
    std::vector<Song> songs;            // the setlist
    std::vector<Flash> flashes;         // always kNumFlashes long
    VisualSettings visual;
    MidiInSettings midiIn;
    OutputSettings output;
    /** Brightness per kind of light (the app keeps them per place and puts the place's here; the plugin keeps them
        with the show). */
    Trims trims = neutralTrims();
    /** The named head positions, in order (at most kMaxHeadPositions). Each moving head's aim for one is in its
        Fixture::aims. */
    juce::StringArray headPositions = defaultHeadPositions();
    /** The band's own groups of lights (the Patch page's Groups), in the order the band keeps them. */
    std::vector<LightGroup> groups;
    /** The strobe limits (Engine::kMaxStrobeHz, kMaxStrobeSeconds) for this show: off unless the band switches them on
        (Lights > Calibrate), for a gig where fast, long strobe could set off seizures in photosensitive people. */
    bool strobeLimit = false;
    /** What the rehearsal lights show (the app's Stage mode, while the set is stopped): a look of the library (its index),
        or -1 for Hedron's own (every light a warm white, the Ignition a pure white, the heads dark). */
    int rehearsalLook = -1;
    /** Gig check's advice on the light show (Show health: full on all the way, too many colours, a lot of strobe...).
        Off: those lines aren't shown; problems and the sound's and devices' lines still are. */
    bool lightAdvice = true;

    juce::var toVar() const;
    static bool fromVar (const juce::var&, Show& out, juce::String& error);

    static std::vector<FixtureType> builtinTypes();
    /** The usual channel modes of cheap LED pars (built-in types' names), fewest channels first: the Patch page
        lists them first and picks them by channel count. */
    static juce::StringArray commonParTypes();
    /** A small example rig with a few presets, to try things out before the real rig is patched. */
    static Show demoRig();

    const FixtureType* typeOf (const Fixture& f) const;
    /** Library look a song part uses, or -1 if the song or part doesn't exist. */
    int presetForPart (int song, int part) const;
    /** How many song parts use a library look. */
    int timesUsed (int preset) const;
    /** The band's own gear (Fixture::travels) on the rig in use, put on every other rig of the set as it is here (a
        light of the same name there is replaced, a missing one added, with its type). */
    void syncTravelling();
    /** Another rig with the band's own gear as it is on the rig in use (what syncTravelling makes of it). */
    Rig withOurGear (const Rig& other) const;
    /** Marks a light as the band's own gear (or not), on every rig that has a light of its name. */
    void setTravels (int fixture, bool travels);
    /** A new rig that starts with the band's own gear (only): its index. */
    int addRigWithOurGear (const juce::String& name);
    /** Removes lights and fixes flashes that pointed at them or past them. */
    void removeFixtures (std::vector<int> indices);
    int nextFreeAddress (int universe = 1) const;   // first address after the last light on that universe
    /** Where a light would go with this many channels: its own address when they fit there (no other light in the way,
        not past 512), else the next free address on its universe that holds them (from the top again when none
        after it does); -1 when there's no room anywhere. */
    int addressFor (int fixture, int channels) const;
    /** What replaceModel did. */
    struct ModelChange
    {
        struct Move { juce::String light; int universe = 1, from = 0, to = 0; };
        int replaced = 0;               // lights that are of the new model now
        std::vector<Move> moved;        // lights that moved along to a free address
        juce::StringArray noRoom;       // lights the new model's channels run into another light (no free address held them)
    };
    /** Lights of another model (fixture type): each keeps its name, address, place, role, groups, pads, aims and
        calibration, and the looks keep what they do to it by what each channel does (its dimmer, colours, pan, tilt),
        not by where the channel is in the light (the looks Hedron builds follow by themselves; the ones kept as made
        are moved over here). A light with more channels now that would run into another light moves along to the next
        free address on its universe. */
    ModelChange replaceModel (const std::vector<int>& lights, int typeIndex);
    /** The type with this name, shape and channels: the show's own, else added (named apart from one of the same name
        that differs). Its index. */
    int typeIndexFor (const FixtureType&);
    /** Returns a description of overlapping or out-of-range fixtures, or an empty string. */
    juce::String patchProblems() const;

    void buildMasks (ChannelMask& intensity, ChannelMask& patched) const;

    /** The lights a look step or a flash pad means on this rig: the role (or the nearest one the rig has) on that side. */
    std::vector<int> fixturesFor (FixtureRole role, char side) const;
    /** The lights a look step is for on this rig: its light by name, its group, else its role (or the nearest one the
        rig has) on its side. */
    std::vector<int> lightsFor (const LookOp&) const;
    /** Pads that light a group take its lights on this rig (after the group or the patch changed). */
    void placeGroupPads();
    /** A factory look made for this rig from its intent; with a palette, its steps that take a song colour take it. */
    Preset renderSpec (const LookSpec&, const SongPalette* palette = nullptr) const;
    /** Each light's phase in a chase across the stage (LookOp::spread: 0 left to right, 1 right to left, 2 outside
        in, 3 inside out), as renderSpec gives it. */
    std::vector<float> stagePhases (int spread) const;
    /** Remakes every factory look and factory flash pad for the current patch (after lights were added, moved,
        changed). Does nothing without look specs. */
    void rebuildFactoryLooks();
    void rebuildFactoryLibrary();   // the factory looks and pads only (rebuildFactoryLooks does My looks too)
    /** A show with no factory library (a fresh Hedron, a show started from nothing) gets it from `library` (the band
        library built into Hedron): its factory looks and factory flash pads, made for the lights patched here. A show
        that has any factory look or flash pad is left alone. True when it added them. */
    bool addFactoryLibraryIfMissing (const Show& library);
    Corrections buildCorrections() const;

    //==============================================================================
    // head positions
    /** Where a light points for a head position: its aim, else the first guess. */
    Fixture::Aim aimFor (int fixture, const juce::String& position) const;
    /** The span of pan and tilt values a head's looks use (every look that moves it, its effects' tops, its aimed
        positions), for its movement range: { tiltLo, tiltHi, panLo, panHi }, each at least 16 wide. */
    std::array<int, 4> lookSpanOf (int fixture) const;
    /** Positions at least one moving head of the rig in use was aimed at (in the list's order). */
    juce::StringArray aimedPositions() const;
    /** A position's name as the list has it ("singer" -> "Singer"), "" when there's none by that name. */
    juce::String headPosition (const juce::String& anyCase) const;
    /** Renames a position everywhere: the list, every head's aims (every rig), the looks that aim at it. False when
        the new name is empty or taken. */
    bool renameHeadPosition (const juce::String& from, const juce::String& to);
    /** Takes a position out of the list and the heads' aims (looks that aim at it keep its first guess). */
    void removeHeadPosition (const juce::String& name);
    /** Sets one head's aim for a position and rebuilds the looks that aim at it. */
    void setAim (int fixture, const juce::String& position, Fixture::Aim aim);
    /** After a head's calibration changed (it was `before`): its aims are moved so the real head still lands where
        it was aimed (they were set by looking at the real head). Aims the new calibration can't reach are held at
        its edge. False when nothing changed. */
    bool keepAims (int fixture, const Calibration& before);
    /** A look that points the moving heads at a position (for a pad): its look steps. */
    static LookSpec positionLook (const juce::String& position);
    /** A flash pad that points the moving heads at a position (only where they point: it goes under the looks and
        colour pads), with its look in My looks ("Heads at Singer"; it follows the aims). The pad that has it already,
        else the first empty pad; -1 when the pads or My looks are full. */
    int addPositionPad (const juce::String& position);

    //==============================================================================
    // groups of lights
    /** The groups made from the kinds of lights on the rig in use: "All", then each kind ("Front", "Drums", "Bars",
        "Heads", "Centre") and its sides ("Front L", "Front R"); only the ones that hold a light. */
    std::vector<AutoGroup> autoGroups() const;
    /** A name the groups made from the kinds of lights use (on any rig), whatever its case: "All", "front", "Bars R". */
    static bool isAutoGroupName (const juce::String&);
    /** One of the band's groups by name (case doesn't matter), -1 when there's none. */
    int groupIndex (const juce::String& name) const;
    /** A name for a new group: `wanted` (or "Group"), numbered when it's taken or a kinds-of-lights name. */
    juce::String freeGroupName (const juce::String& wanted) const;
    /** The lights a group of the band's holds on the rig in use, in its order (see LightGroup). */
    std::vector<int> groupLights (int group) const;
    /** The lights of a group by name on the rig in use: the band's own, else one made from the kinds of lights; empty
        when there's none by that name. */
    std::vector<int> groupLights (const juce::String& name) const;
    /** A new group with these lights (in this order) on the rig in use: its index, -1 when the name is empty, taken or
        a kinds-of-lights name. */
    int addGroup (const juce::String& name, const std::vector<int>& lights);
    /** False when the new name is empty, another group's or a kinds-of-lights name. */
    bool renameGroup (int group, const juce::String& name);
    void removeGroup (int group);
    /** What a group holds on the rig in use, in this order. */
    void setGroupLights (int group, const std::vector<int>& lights);
    /** Moves a group in the list (to its new place). */
    void moveGroup (int group, int to);
    /** Lights left to right as they stand on stage (the same place: in the list's order). */
    std::vector<int> stageOrder (std::vector<int> lights) const;
    /** The groups a light is in on the rig in use: the kinds-of-lights ones (without "All"), then the band's. */
    juce::StringArray groupsOf (int fixture) const;
    /** Renames a light (to the name as given), and in the band's groups on the rig in use. */
    void renameFixture (int fixture, const juce::String& name);

    //==============================================================================
    // My looks follow the rig
    /** A look read as intent for the lights here (pure: nothing changes). */
    LookReading readLook (const Preset&) const;
    /** My looks that are new or were changed since Hedron last put them in their slots are read again (after every
        edit; cheap when nothing changed). A slot that was cleared forgets its look. */
    void readHandLooks();
    /** Puts each of My looks in its slot as it comes out on the rig in use: as made on the rig it was made on (when its
        lights are as they were, or it's kept as made), else built from its intent (dark when it has none). Called by
        rebuildFactoryLooks. */
    void rebuildHandLooks();
    /** Pads set up by hand: one whose lights were changed just now (by hand) remembers them as its own on this rig
        (after every edit; a set from before rigs takes the rig in use as where they were set). */
    void readHandPads();
    /** Pads set up by hand, on a rig where nobody set their lights: the same lights by name, else by role and side
        (with the stand-ins for moving heads). Called by rebuildFactoryLooks. */
    void placeHandPads();
    /** The lights a pad set up by hand takes on this rig, from what it had where it was set by hand. */
    std::vector<int> padLightsHere (const Flash&) const;
    /** A look read as intent, built for this rig (with the stand-ins for moving heads when it would be dark). */
    Preset renderHandLook (const HandLook&) const;
    HandLook* handLook (int presetIndex);
    const HandLook* handLook (int presetIndex) const;
    /** Clears a look's slot (one of My looks forgets what it was read as, too). */
    void clearLook (int presetIndex);
    /** "Keep exactly as made" for one of My looks. */
    void setKeepAsMade (int presetIndex, bool keep);
    /** The rig's lights as the looks see them (types, addresses, places, roles), as a short key. */
    juce::String rigKey() const;

    // the set's rigs
    const juce::String& rigName() const { return rigs[(size_t) juce::jlimit (0, (int) rigs.size() - 1, activeRig)].name; }
    int rigIndex (const juce::String& name) const;
    /** Switches to another rig: the one in use is kept, the other one's lights come in, hand-set pads take that rig's
        lights, the factory looks and My looks are built for it. False when it's the one in use (or not there). */
    bool useRig (int index);
    /** A new rig (an empty one, or a copy of the one in use) at the end; returns its index. The one in use stays. */
    int addRig (const juce::String& name, bool copyOfThisOne);
    bool renameRig (int index, const juce::String& newName);
    /** Not the last one. The rig in use: the first other one is used. */
    bool removeRig (int index);
    /** A rig name that isn't taken ("Club", "Club 2"). */
    juce::String freeRigName (const juce::String& base) const;
    /** The show with only the rig in use (the "Light show alone" export). */
    Show withRigInUseOnly() const;
    /** The rig in use as a file of its own (.hedronrig: to another set, to a friend's venue): its name, its types and
        lights (addresses, places on the stage, calibration, the heads' aims, which are the band's own gear), the band's
        groups as they are on it, and the head positions' names. */
    juce::var rigToVar() const;
    /** A rig file read in as a new rig of the set (its name, numbered when taken): its types and lights; its groups (a
        group of the same name gets this rig's lights, else a new group is made); its head positions (one the set
        doesn't have is added, as far as there's room). The rig in use stays. Its index, or -1 and why. */
    int addRigFromVar (const juce::var&, juce::String& error);

    //==============================================================================
    // Song colour palettes: the factory looks whose steps take a song colour (LookOp::slot) and the pads that do
    // (Flash::paletteSlot) are made once for each palette the songs use, here; the engine plays those while the song
    // with that palette is on (nothing is remade while playing). Not saved.
    struct PaletteLooks
    {
        SongPalette palette;
        std::vector<int> lookAt;          // by library look: index into `looks`, -1 = the library's own
        std::vector<int> padAt;           // by pad: index into `looks`, -1 = its library look (as lookAt says)
        std::vector<Preset> looks;
    };
    std::vector<PaletteLooks> paletteLooks;
    std::vector<int> songPaletteLooks;    // by song: index into paletteLooks, -1 = no palette
    /** Makes them again when what they depend on changed (cheap otherwise). Called after every edit and rebuild. */
    void buildPaletteLooks();
    /** Which of paletteLooks a song plays with, -1 = none. */
    int paletteLooksFor (int song) const
    {
        return juce::isPositiveAndBelow (song, (int) songPaletteLooks.size()) ? songPaletteLooks[(size_t) song] : -1;
    }
    /** Any look in a palette's colours, by what's on each light: the look's main colour (where most of its light is)
        becomes the palette's main, a clearly other colour its accent; white, dark and what isn't colour (brightness,
        position, gobo, strobe) stay. For the looks without a recipe that takes song colours (My looks, a band's own,
        factory looks about one colour). */
    Preset recolouredLook (const Preset&, const SongPalette&) const;
    /** A library look as it plays in a song (with the song's palette where the look takes it). */
    const Preset& lookToPlay (int preset, int song) const;
    /** A pad's look as it plays in a song. */
    const Preset& padLookToPlay (int pad, int song) const;
    /** The factory looks' and pads' song colour steps from the band library built into Hedron, for a show saved before
        palettes: a look (or pad) that is exactly the library's (but for those) gets them. True when any did. */
    bool adoptPaletteSlots (const Show& library);
    int factoryVersion = 0;               // bumped whenever the factory looks are made again (not saved)
    juce::String paletteKey;              // what paletteLooks were made from
    /** My looks made on another rig and kept as they are there (kept as made, or not read back exactly): on this rig
        Hedron builds them from what was read (`dark` false), or they're dark. */
    struct ForeignLook { int index; juce::String name, rig; bool dark; };
    std::vector<ForeignLook> looksMadeElsewhere() const;
};

juce::String presetLabel (int presetIndex);   // "A1".."H16", "My A1".."My H16"

/** A note/CC name file for DAW MIDI editors (REAPER's format: "# MIDI note/CC name map", then "<note> <name>"
    and "CC<n> <name>" lines): what each note and controller does in this show. */
juce::String noteNameMap (const Show&);

} // namespace sl
