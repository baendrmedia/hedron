#pragma once

#include "Model.h"
#include <set>

namespace sl
{

/** Parts from markers: a marker's words ("Chorus 4 blue chase outside in heads sweep") become a part with a look,
    picked from the library or made to order. Quiet by default, as a lighting designer would light it: calm parts
    (energy 1-2) light few lights, dim and still (energy 1: the drums' backlight and one dim front colour; 2: one
    more kind of light); energy 3 lights three kinds and may breathe; only 4 and 5 use the whole rig, at full, and
    move. Movement where the marker asks for it ("chase", "pulse") or the energy is high. Strobe only where asked,
    or once per song on an energy 5 part played once. "dark" is a cue to black (with a fade), "dim" a dim look,
    "silhouette" the drums' backlight with the front nearly dark. */
enum class Motion : uint8_t { Unset, Still, Soft, Pulse, Chase, Strobe, Swap, Build };
juce::String motionName (Motion);

struct PartRequest
{
    juce::String text;                     // the marker as written
    juce::String name;                     // the words that aren't light words: "Chorus"
    int energy = 0;                        // 1-5, 0 = not given
    juce::StringArray colours;             // palette names, in the order written
    Motion motion = Motion::Unset;
    int spread = -1;                       // chase direction (LookOp::spread), -1 = not given
    float speed = 1.0f;                    // effect length factor: 2 = slower, 0.5 = faster
    std::vector<FixtureRole> targets;      // lights asked for ("drums", "bars"), empty = the usual
    juce::String headsMove;                // "sweep", "circle", "nod", "up", "cross", "audience" or empty
    juce::String position;                 // a head position the marker names ("singer", "drummer", "floor"), or empty
    bool wantHeads = false, noHeads = false, gobo = false, prism = false;
    bool dim = false;                      // "dim", "low": a dimmer look
    bool black = false;                    // "dark", "black", "blackout": the part goes to black, with a fade
    bool silhouette = false;               // "silhouette", "backlit": the drums' backlight, the front nearly dark
    juce::String palette;                  // "palette crimson": the song's colour palette (its name), "" = not given

    /** Markers with the same words are the same part. */
    juce::String key() const { return text.toLowerCase().replaceCharacters (",;/+", "    ").trim().removeCharacters ("  "); }
};

PartRequest parsePartMarker (const juce::String&);

/** What a look does, measured from its channels. */
struct LookTags
{
    int energy = 1;                        // 1-5
    float coverage = 0.0f, level = 0.0f;   // share of the lights (not heads) lit, and how bright they get
    float bright = 0.0f;                   // how bright the lit lights really come out (dimmer times colour, 0-1), on average
    juce::StringArray colours;             // palette names, most used first
    std::vector<float> colourShares;       // each colour's share of the lit lights' brightness (as `colours`, adding up to 1)
    juce::String frontColour;              // the colour the front lights (role Front) show most; "" when they're dark or there are none
    float frontBright = 0.0f;              // how bright the lit front lights come out (dimmer times colour, 0-1), on average
    Motion motion = Motion::Still;
    bool spread = false;                   // its effects are spread across the stage
    bool heads = false, headsMove = false;
    int roles = 0;                         // kinds of light lit (front, drums, bars, centre; not heads)
};
LookTags tagLook (const Show&, const Preset&);

/** A look made to order for a request, with the colours and energy settled, written as intent (follows the rig).
    `aimed`: the head positions the rig's heads were aimed at (Show::aimedPositions). With them the heads point at
    positions instead of fixed numbers: calm parts at the Singer (else the Drummer), energy 5 out at the Audience,
    "heads audience" / "heads up" at those positions; a position the marker names ("singer") always. Without any,
    the looks are as before. */
LookSpec composeLook (const PartRequest&, const juce::StringArray& colours, int energy, const juce::StringArray& aimed = {});

/** How well a look fits a request (higher is better). */
float scoreLook (const LookTags&, const PartRequest&, const juce::StringArray& colours, int energy, const juce::String& lookName);

/** Two colours for a song that has none written (the band's palette, picked from the song's name). */
juce::StringArray songPalette (const juce::String& songName);

/** The colours a part of a song with a colour palette is lit in, by energy: calm parts (1-3) the main colour only (and
    dim: energy 1-2 light few lights, low), loud parts (4-5) the main colour and the accent. */
juce::StringArray paletteColours (const SongPalette&, int energy);

/** The palette name (AutoLook's) nearest to a look colour: "red" stays "red", "#FF0018" (crimson) is "red", amber
    "orange", cold white "white". For telling which library looks fit a palette's colours. */
juce::String colourTag (const juce::String& colour);

/** The colour palette markers give a song: a "palette <name>" word in any marker, else a colour word in the first
    marker (that colour's palette). nullptr when the markers name none. */
const SongPalette* paletteFromMarkers (const std::vector<PartRequest>& partsInOrder);

struct AutoPart
{
    PartRequest request;
    int energy = 3;
    juce::StringArray colours;
    int preset = -1;                       // a library look, or -1 when `spec` was made for it
    LookSpec spec;
    float score = 0.0f;
};

/** A look for each distinct part, in order: the best fitting library look, or a made-to-order one when that fits
    better. Neighbouring parts don't get the same look. Calm verses may get a silhouette. Strobe budget: a strobe
    look only where the marker asks for one, or for one energy 5 part that's played once (`timesPlayed`: how often
    each part comes in the song, empty = once each); every other part gets a look that doesn't strobe. */
std::vector<AutoPart> planParts (const Show&, const std::vector<PartRequest>& parts, const juce::String& songName,
                                 const std::vector<int>& timesPlayed = {}, const SongPalette* palette = nullptr);

/** The levels a made look lights each kind of light at, for an energy (1-5) when the marker names no lights: the
    roles (in the order lit) and their dimmer levels (0-255). Energy 1: the drums' backlight and the front; 2 adds the
    bars; 3 is those three brighter; 4 and 5 the whole rig. */
std::vector<std::pair<FixtureRole, int>> rolesForEnergy (int energy);

/** A part's musical fades from its marker words and energy (Parts from markers), in place of the look's fade:
    - a calm part (intro, verse, bridge, outro, interlude, breakdown): soft, 2 bars at energy 1-2, 1 bar at 3, a half
      note above;
    - a loud one (chorus, refrain, drop, hit, solo): a cut at energy 4-5, an 1/8 note below;
    - a build-up ("build", "build-up", "rise"): a short fade in (1 beat) and a ramp from 30 % to full over the part.
    "slow" / "fast" in the marker make the fade longer / shorter. A "dark" part, or one with no such word, keeps the
    look's own fade. Leaves a part's fades set by hand (fadeByHand) alone. */
void defaultPartFades (const PartRequest&, int energy, SongPart&);

/** Fade into black for a "dark" part, in beats (2, "slow" longer, "fast" shorter). */
float blackFadeBeats (const PartRequest&);

/** Every candidate for one part, best first: library looks (preset >= 0) and the look made to order (preset -1,
    spec set). For "Another look". */
std::vector<AutoPart> rankLooks (const Show&, const PartRequest&, const juce::StringArray& colours, int energy);

/** Where a made look goes in My looks: the automatic look with that name, an empty slot, or an automatic look (or an
    old "(hits)" look) nothing uses. -1 when My looks is full. `inUse` are looks that must stay. */
int slotForMadeLook (const Show&, const juce::String& name, const std::set<int>& inUse);

/** The factory library fitted to the rig (Show::rebuildFactoryLooks calls it after drawing the looks for the rig).
    Only looks that use lights the rig doesn't have are touched (a full rig keeps the library as it is):
    - one that lights nothing here gets the same look on the lights that stand in for moving heads (bars, else front
      pars...), else a look made for the lights there are;
    - one that comes out the same as another look gets a look made for the rig, unless a song or pad uses it;
    - one whose name is about lights the rig doesn't have ("Heads sweep red", "Ignition white") gets a name for what
      it does here.
    The looks' instructions stay as they were, so a rig that gets those lights back gets those looks back. */
struct RigFit { int dark = 0, duplicates = 0, movedToStandIns = 0, made = 0, renamed = 0; };
RigFit fitFactoryLooksToRig (Show&);

/** Whether a look lights anything on the rig (a light with its dimmer and its colour above 0, or an effect there). */
bool lightsSomething (const Show&, const Preset&);

/** The looks the songs (but `exceptSong`) and the flash pads use. */
std::set<int> looksInUse (const Show&, int exceptSong = -1);

} // namespace sl
