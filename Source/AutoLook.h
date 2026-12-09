#pragma once

#include "Model.h"
#include <set>

namespace sl
{

/** Parts from markers: a marker's words ("Chorus 4 blue chase outside in heads sweep") become a part with a look,
    picked from the library or made to order. Movement is the default: even calm parts breathe a little, spread
    across the stage; only "still" asks for a static look. */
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
    bool wantHeads = false, noHeads = false, gobo = false, prism = false, dark = false;

    /** Markers with the same words are the same part. */
    juce::String key() const { return text.toLowerCase().replaceCharacters (",;/+", "    ").trim().removeCharacters ("  "); }
};

PartRequest parsePartMarker (const juce::String&);

/** What a look does, measured from its channels. */
struct LookTags
{
    int energy = 1;                        // 1-5
    float coverage = 0.0f, level = 0.0f;   // share of the lights (not heads) lit, and how bright they get
    juce::StringArray colours;             // palette names, most used first
    Motion motion = Motion::Still;
    bool spread = false;                   // its effects are spread across the stage
    bool heads = false, headsMove = false;
};
LookTags tagLook (const Show&, const Preset&);

/** A look made to order for a request, with the colours and energy settled, written as intent (follows the rig). */
LookSpec composeLook (const PartRequest&, const juce::StringArray& colours, int energy);

/** How well a look fits a request (higher is better). */
float scoreLook (const LookTags&, const PartRequest&, const juce::StringArray& colours, int energy, const juce::String& lookName);

/** Two colours for a song that has none written (the band's palette, picked from the song's name). */
juce::StringArray songPalette (const juce::String& songName);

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
    better. Neighbouring parts don't get the same look. */
std::vector<AutoPart> planParts (const Show&, const std::vector<PartRequest>& parts, const juce::String& songName);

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
