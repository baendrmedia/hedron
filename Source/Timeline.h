#pragma once

#include "Model.h"
#include "DrumHits.h"

namespace sl
{

/** What the Timeline tab shows, read from the host (REAPER) and kept apart from it, so the lane logic can be
    tested without a host. All times are project seconds. */
struct TimelineNote
{
    double start = 0.0, end = 0.0;
    int pitch = 0;
    bool muted = false;
    int velocity = kNormalVelocity;    // 1-6: the note plays its look's effects faster or slower (speedForVelocity)
};

struct TimelineCC
{
    double time = 0.0;
    int number = 0, value = 0;
    int status = 0xB0;                 // 0xB0 control change, 0xC0 program change (number = the program)
};

/** One MIDI item on Hedron's track. */
struct TimelineItem
{
    double start = 0.0, end = 0.0;
    juce::String name;                 // the take's name, e.g. "Hedron parts - Blutmond"
    std::vector<TimelineNote> notes;
    std::vector<TimelineCC> ccs;
};

struct TimelineMarker
{
    double time = 0.0, end = 0.0;      // end > time for regions
    bool region = false;
    int number = 0;
    juce::String name;
    int colour = 0;                    // REAPER's native colour, 0 = default
};

/** A bar or beat line of the project's grid. */
struct GridLine
{
    double time = 0.0;
    int bar = 0;                       // 1-based bar number
    int beat = 0;                      // 0 = the bar line itself
    double beatQN = 1.0;               // length of this bar's beats in quarter notes (1 in x/4, 0.5 in x/8)
    double qn = -1.0;                  // position in quarter notes from the project start (-1: count it from the lines)
};

/** Musical position (quarter notes) of a time and back, through the grid's lines (follows tempo changes). */
double timeToQN (const std::vector<GridLine>&, double t);
double qnToTime (const std::vector<GridLine>&, double qn);

/** Grid sizes in quarter notes; 0 = adaptive (finer the further you zoom in), -1 = whole bars. */
struct GridSize { double qn; const char* name; };
const std::vector<GridSize>& gridSizes();

/** The grid lines between t0 and t1 for a grid size (quarter notes, -1 = bars), from the bar/beat lines. */
std::vector<double> gridLinesBetween (const std::vector<GridLine>&, double qn, double t0, double t1);

/** The nearest grid line to t (t itself when there is no grid there). */
double snapToGrid (const std::vector<GridLine>&, double qn, double t);

struct TimelineData
{
    std::vector<TimelineItem> items;   // sorted by start
    std::vector<TimelineMarker> markers;
    std::vector<GridLine> grid;        // sorted by time
};

/** A part of a song as a block on the parts lane: from its note until the next part note (or the item's end). */
struct PartBlock
{
    double start = 0.0, end = 0.0;
    int song = -1, part = -1;          // -1: Hedron doesn't know it (a note past the song's last part)
    int item = -1;
    juce::String label;
    int preset = -1;
    int pitch = -1;                    // the part change's note
    bool keep = false;                 // its look stays when the parts are built from markers again
    bool ownColours = false;           // its look in its own colours, not the song's palette
    int velocity = kNormalVelocity;    // the part change note's: its own effect speed
    // its part's musical fades (drawn on the block): the fade in as it plays (the part's own, else the look's)
    bool ownFade = false;
    float fadeBeats = 0.0f, fadeMs = 0.0f;
    float fadeOutBeats = 0.0f, rampFrom = 1.0f, rampTo = 1.0f;
};

/** A flash pad note. */
struct PadHit
{
    double start = 0.0, end = 0.0;
    int pad = 0;
    int item = -1;
    bool muted = false;
    int velocity = kNormalVelocity;    // its own effect speed (speedForVelocity)
};

struct TimelineLanes
{
    std::vector<PartBlock> parts;      // sorted by start
    std::vector<PadHit> hits;          // sorted by start
    std::array<int, kNumFlashes> hitsPerPad {};
    std::vector<int> itemSong;         // the song each item plays (-1 = unknown), parallel to TimelineData::items
    int otherNotes = 0;                // notes that are neither parts nor pads
};

/** Works out which song each item plays (its song CC, else its name against the setlist), turns part notes into
    blocks and pad notes into hits, the way Hedron would play them. */
TimelineLanes buildLanes (const TimelineData&, const Show&);

/** How much strobe each song has, as Hedron would play it: its parts whose look strobes, and its hits on pads whose
    look strobes (Hedron's strobe limits shorten what's played; this counts what's written). Stretches closer than a
    second count as one. Songs without strobe aren't listed. */
struct StrobeUse
{
    int song = -1;
    double seconds = 0.0;      // strobe in all
    int stretches = 0;         // separate stretches of strobe
};
std::vector<StrobeUse> strobeUse (const TimelineLanes&, const Show&);
/** A lot of strobe for one song: more than 16 seconds, or three separate stretches or more (a designer keeps it for
    one moment). */
bool tooMuchStrobe (const StrobeUse&);

/** The song an item plays: the first song CC in it, else a setlist song whose name ends the item's name
    ("Hedron parts - Blutmond"). -1 if neither. */
int songOfItem (const TimelineItem&, const Show&);

/** Flash pads grouped by the lights they hit, for the timeline's sections: the group is the lights' name without
    the side ("Drum L" + "Drum R" = "Drum"); pads on three or more groups are "All lights" (first). Groups come in
    patch order, pads in pad order. Only pads with a look. */
struct PadGroup
{
    juce::String name;
    std::vector<int> pads;
};
std::vector<PadGroup> padGroups (const Show&);

/** A light's group name: its name without the side or number at the end ("Head L" -> "Head", "Par 2" -> "Par"). */
juce::String fixtureGroupName (const juce::String& fixtureName);

/** The colour a look gives the given lights (all lights when empty), as the eye would roughly see it: lit
    lights' colours mixed by brightness. Transparent when the look leaves them dark. */
juce::Colour lookColour (const Show&, int preset, const std::vector<int>& fixtures = {});

/** The last grid line at or before t (t itself when the grid has none). */
double gridLineAtOrBefore (const std::vector<GridLine>&, double qn, double t);

/** The first grid line after t (t + 0.25 s when the grid has none). */
double nextGridLine (const std::vector<GridLine>&, double qn, double t);

/** The bar line at or before t, and the one after the bar t ends in (for duplicating whole bars). */
double barAtOrBefore (const std::vector<GridLine>&, double t);
double barAfter (const std::vector<GridLine>&, double t);

/** Where a hit on a pad that holds "until the next downbeat" ends: the first bar line after its start (a hit right on
    a 1 runs to the next bar's 1). `end` when the grid has no bar line after it. */
double downbeatEnd (const std::vector<GridLine>&, double start, double end);
/** Hits on such pads (`toDownbeat`, by pad) end at the next downbeat; the others stay as they are. */
void holdToDownbeats (std::vector<PadHit>&, const std::vector<GridLine>&, const std::array<bool, kNumFlashes>& toDownbeat);

/** The bar line `bars` bars before the bar t is in (a count-in), at most back to the grid's first bar (or 0 without
    a grid). countedIn: how many bars it really went back. */
double barsBefore (const std::vector<GridLine>&, double t, int bars, int* countedIn = nullptr);

//==============================================================================
// Editing: what to change in the host, as plain data. The bridge applies a plan as one undo step.

/** An existing note, found again by its start and pitch. */
struct NoteKey
{
    double start = 0.0;
    int pitch = 0;
    bool operator== (const NoteKey& o) const { return std::abs (start - o.start) < 1.0e-6 && pitch == o.pitch; }
};

struct NoteAdd
{
    double start = 0.0, end = 0.0;
    int pitch = 0;
    int velocity = kNormalVelocity;    // written as it is; kept through moves and copies (it's the effect speed)
};

/** A control or program change (status 0xB0 or 0xC0, number = controller or program). */
struct EventAdd
{
    double time = 0.0;
    int status = 0xB0, number = 0, value = 0;
};

/** A REAPER marker moved from one time to another (found by its number), or renamed (renamed: fromName is the old
    name, name the new one; from == to when it stays where it is). */
struct MarkerMove
{
    int number = 0;
    double from = 0.0, to = 0.0;
    juce::String name;
    int colour = 0;                    // REAPER's native colour, kept
    bool renamed = false;
    juce::String fromName;
};

/** Renames a marker (it stays where it is). */
MarkerMove renameMarker (const TimelineMarker&, const juce::String& newName);

struct EditPlan
{
    juce::String name;                 // the undo step's name, e.g. "Hedron: paint Drum L white"
    std::vector<NoteAdd> remove;       // found again by start and pitch; the end is kept so undo can put it back
    std::vector<NoteAdd> add;
    std::vector<EventAdd> removeEvents, addEvents;   // found again by time, status and number
    std::vector<MarkerMove> markers;
    std::vector<TimelineMarker> addMarkers, removeMarkers;   // REAPER markers (by number), e.g. from Mark mode
    bool isEmpty() const { return remove.empty() && add.empty() && removeEvents.empty() && addEvents.empty() && markers.empty()
                                  && addMarkers.empty() && removeMarkers.empty(); }
    /** What undoes this plan. */
    EditPlan inverse() const;
};

//==============================================================================
// Parts: a part change is the part's note, with the song (CC) and program change written at the same moment, and
// usually a REAPER marker there.

/** Moves the part change at oldStart (its note of pitch partPitch, the events at that moment and a marker within
    0.1 s) to newStart. */
EditPlan movePartChange (const TimelineItem&, const std::vector<TimelineMarker>&, double oldStart, double newStart, int partPitch);

/** A new part change at t: the part's note (a short one), the song CC and the program change. */
EditPlan addPartChange (double t, int partPitch, int song, int songCC);

/** Takes out the part change at t (note and the events at that moment), so the part before carries on. */
EditPlan removePartChange (const TimelineItem&, double t, int partPitch);

/** The note at t (pitch) with another velocity (its effect speed, see speedForVelocity). */
EditPlan setNoteVelocity (const TimelineItem&, double t, int pitch, int velocity);

/** What an effect length is as a note value: 1 -> "1/4", 0.5 -> "1/8", 1/3 -> "1/8T", 0.75 -> "1/8." (beats per cycle). */
juce::String noteValueName (double beats);

/** Plays another part at the change at t: the note gets the other part's pitch. */
EditPlan swapPartNote (const TimelineItem&, double t, int oldPitch, int newPitch);

/** The hits a paint stroke over [t0, t1] on one pad makes: one per grid line (from the line at or before the
    stroke's start), half a step long, leaving out steps where the pad already has a hit. */
std::vector<NoteAdd> paintStroke (const std::vector<GridLine>&, double qn, double t0, double t1, int pitch,
                                  const std::vector<PadHit>& existing, int pad);

/** Moves hits by dt seconds and dPad rows (pad numbers clamped to the pads). */
EditPlan moveHits (const std::vector<PadHit>&, double dt, int dPad, int flashFirstNote);

/** Copies hits dt seconds later (duplicate). */
EditPlan copyHits (const std::vector<PadHit>&, double dt, int flashFirstNote);

//==============================================================================
// Speed tools

/** Linked repeats: the same change in every other time the part comes in the song, at the same musical place from
    the part's start (only flash pad notes; parts the change doesn't fit in are left out). Returns only the extra
    changes, to add to the plan. */
EditPlan mirrorToRepeats (const EditPlan&, const TimelineLanes&, const std::vector<GridLine>&, int flashFirstNote);

/** Rhythm patterns for the Paint tool: hit positions in quarter notes within a 4/4 bar. */
struct HitPattern
{
    juce::String name;
    std::vector<double> qn;            // empty = a hit on every grid step
};
const std::vector<HitPattern>& hitPatterns();

/** The hits a paint stroke with a pattern makes over [t0, t1] on one pad, bar by bar from the bar the stroke starts
    in; each hit lasts half the way to the next one (at most a beat). Steps where the pad has a hit are left out. */
std::vector<NoteAdd> patternStroke (const std::vector<GridLine>&, const HitPattern&, double t0, double t1, int pitch,
                                    const std::vector<PadHit>& existing, int pad);

/** A pad press while recording: on or off, at a time. */
struct LivePress
{
    double time = 0.0;
    int pad = 0;
    bool on = true;
};

/** A recorded take as hits: presses paired into hits, starts snapped to the grid (qn 0 = adaptive not allowed here,
    < 0 bars, use the grid step), held length kept (at least half a step). Presses that match a hit already there
    (the item playing back) or one earlier in the take are left out, and so is anything before `from`. */
std::vector<PadHit> takeToHits (const std::vector<LivePress>&, const std::vector<GridLine>&, double qn, bool quantize,
                                const std::vector<PadHit>& existing, double from);

/** The setlist follows REAPER's regions (a region is a song): a song keeps the region it was matched to (by its
    number, else by name the first time), takes the region's name when it's renamed there, and a region without a
    song gets one at the end of the setlist (songs aren't reordered: their numbers are in the MIDI). A song whose
    region is gone keeps its parts and lets go of the region. True when it changed something. */
bool followRegions (std::vector<Song>&, const std::vector<TimelineMarker>&);

/** A song's name from its audio file or take: no folder, no extension, underscores as spaces. */
juce::String songNameFromFile (const juce::String& fileOrTake);

/** Snap choice for drum hits besides a fixed grid (quarter notes, > 0): 0 = leave them as played. */
constexpr double kSnapOff = 0.0;
constexpr double kSnapAutomatic = -1.0;

/** Snaps drum hits to the grid (hits' times are seconds from `timeOffset`, which is where the grid is read).
    snapQN > 0: every hit to that grid; kSnapOff: untouched. kSnapAutomatic, for each kind of drum on its own: a hit
    in a fast run (the hit before or after it is closer than about an 8th) goes to the nearest 16th, a hit that
    stands alone (both neighbours a beat or more away) and lies within a 16th of a beat goes to that beat, every
    other hit to the nearest 8th. Hits of one kind landing on the same grid point become one (the hardest). */
std::vector<DrumPick> snapDrumPicks (std::vector<DrumPick> picks, const std::vector<GridLine>& grid, double snapQN, double timeOffset = 0.0);

/** Several flash pads for one kind of drum: all at once, in turn, or in random runs. */
enum class PadMode { Together = 0, Alternate = 1, Random = 2 };

struct DrumKindPads
{
    std::vector<int> pads;        // the flash pads, in order (empty = this kind is left out)
    PadMode mode = PadMode::Together;
};

/** A drum hit with the pad it goes on. */
struct DrumPadHit
{
    double time = 0.0;
    DrumKind kind = DrumKind::Kick;
    float strength = 1.0f;
    int pad = 0;
};

/** Gives each hit its pad(s), kind by kind. One pad: that pad. Together: a hit for every pad. Alternate: the pads in
    turn (A B A B, or A B C A B C). Random: a run of runMin to runMax hits on one pad, then another pad at random
    (never the same one twice in a row), a new run length each time. Alternate and Random start over at each of
    segmentStarts (the parts' starts; hits before the first belong to the first one). Random is seeded from
    `seed` and the segment's start, so the same song gives the same result, and each part its own pattern.
    The hits' times are only compared with segmentStarts (use the same base). Result in time order. */
std::vector<DrumPadHit> assignDrumPads (const std::vector<DrumPick>& picks, const std::array<DrumKindPads, kDrumKinds>& kinds,
                                    const std::vector<double>& segmentStarts, int runMin, int runMax, unsigned seed);

/** How drum hits become flash notes. Lengths and spacing are in quarter notes; times in seconds. */
struct DrumFlashSettings
{
    std::array<int, kDrumKinds> pads { { -1, -1, -1, -1, -1 } };   // the pad each kind goes on, -1 = left out
    std::array<std::vector<int>, kDrumKinds> morePads;             // more pads for a kind, after `pads`
    std::array<PadMode, kDrumKinds> modes { { PadMode::Together, PadMode::Together, PadMode::Together, PadMode::Together, PadMode::Together } };
    int runMin = 2, runMax = 6;                                    // Random: hits in a row on one pad
    unsigned seed = 0;                                             // Random: another number, another pattern
    std::vector<double> segmentStarts;                             // Alternate, Random start over here (seconds, as the hits' times)
    double snapQN = kSnapAutomatic;   // the grid hits snap to: > 0 a fixed grid, 0 = where they were played, kSnapAutomatic = by how fast they come
    double minGapQN = 0.25;    // at most one hit per this on a pad (0 = every hit)
    double lengthQN = 0.25;    // how long a hit lasts; < 0 = until the pad's next hit (at most a bar)
    double nudge = 0.0;        // seconds: negative = earlier (for lights that react late)
};

/** The flash notes for drum hits in [start, end) (hits' times are seconds from start). */
std::vector<NoteAdd> drumPicksToNotes (const std::vector<DrumPick>&, const std::vector<GridLine>&, const DrumFlashSettings&,
                                       int flashFirstNote, double start, double end);

/** "12.3": bar and beat of a time from the grid (bar 0 before the first line). */
juce::String barBeatText (const std::vector<GridLine>&, double time);

//==============================================================================
// MIDI lanes (the app's MIDI tracks, e.g. a Helix): each change is a mark on the grid with its words beside it.

/** Where a mark and its words go on a lane: the tick at x, the words from x to `right` in one of the lane's rows
    (the long words when they fit before the next mark, else the short ones), or only the tick where every row is
    taken (labelled false; right = x). */
struct MidiMarkBox
{
    float x = 0.0f, right = 0.0f;
    int row = 0;
    bool shortForm = false, labelled = true;
};

/** Lays out a lane's marks: xs in time order, each mark's long and short words' widths, `rows` rows of words, at least
    `gap` pixels between one mark's words and the next in a row. */
std::vector<MidiMarkBox> layoutMidiMarks (const std::vector<float>& xs, const std::vector<float>& longWidths,
                                          const std::vector<float>& shortWidths, int rows, float gap = 4.0f);

/** The mark under the point: on its words (in row `row`; -1: any row), or within `slop` pixels of its tick. The one
    drawn last (the later) wins. -1 if none. */
int midiMarkAt (const std::vector<MidiMarkBox>&, float x, int row, float slop = 4.0f);

} // namespace sl
