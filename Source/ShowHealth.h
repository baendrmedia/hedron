#pragma once

#include "Timeline.h"

namespace sl
{

/** Show health: what a touring lighting designer would point at in a band's light show before the gig. Measured
    from the looks' values on the rig in use (tagLook), never from their names, over the parts as they play on
    Hedron's track. Each finding is worth knowing, never a reason not to play; each comes with its fix. */
namespace health
{
    // ---- the thresholds, all in one place ----

    // No contrast: a look is "full on" when its lit lights come out at 85 % or more on most of the rig, or when the
    // whole rig is lit at 60 % or more...
    constexpr float kFullBright = 0.85f;
    constexpr float kFullBrightCoverage = 0.7f;
    constexpr float kWholeRig = 0.95f;
    constexpr float kWholeRigBright = 0.6f;
    // ... and a song is "full on all the way" when that's 85 % of its time or more.
    constexpr double kNoContrastShare = 0.85;

    // Colour overload: more colours than this in one song (white, warm white and amber don't count)...
    constexpr int kMaxColours = 3;
    // ... counting a colour when it is at least this share of a look's light ...
    constexpr float kColourShareInLook = 0.2f;
    // ... for at least this much of the song (and at least kColourMinSeconds).
    constexpr double kColourMinShare = 0.05;
    constexpr double kColourMinSeconds = 6.0;

    // Faces in hard colours: the front lights in red, blue, teal (green) or purple for this much of the song or more,
    // counting only where they come out at kFacesBright or more (a dim coloured wash isn't what lights a face).
    constexpr double kFacesShare = 0.6;
    constexpr float kFacesBright = 0.3f;

    // Same look everywhere: a song of at least this length (part time) on one look; ...
    constexpr double kOneLookSeconds = 60.0;
    // ... a set of at least kSetMinSongs judged songs where kSetSongShare of them play (kSongOnFewShare of their
    // time) only the kFewLooks looks most songs use (each of them in two songs or more).
    constexpr int kSetMinSongs = 4;
    constexpr int kFewLooks = 3;
    constexpr double kSetSongShare = 0.6;
    constexpr double kSongOnFewShare = 0.8;

    // Dark gaps: the song's first part this long after the song starts (a count-in of a few bars is fine), or a
    // stretch this long inside the song where no part of its own is set.
    constexpr double kLateStart = 10.0;
    constexpr double kGap = 30.0;

    // Songs with less part time than this aren't judged on their looks (too short to say).
    constexpr double kMinPartSeconds = 20.0;
}

/** A song of the set as the health check sees it. */
struct HealthSong
{
    juce::String name;
    double start = 0.0, end = 0.0;     // its region, project seconds
    int showSong = -1;                 // which of the show's songs it is (for the strobe; -1: none)
    bool leftOut = false;              // not played tonight: not judged
};

struct HealthLine
{
    enum class Kind { Strobe, NoContrast, Colours, Faces, OneLook, Gaps, FewLooks };
    Kind kind = Kind::NoContrast;
    juce::String text, fix;
};

struct SongHealth
{
    juce::String song;
    std::vector<HealthLine> lines;     // one per kind at most
};

struct ShowHealth
{
    std::vector<SongHealth> songs;     // only songs with something to say, in set order
    std::vector<HealthLine> set;       // about the whole set (FewLooks)
    bool empty() const { return songs.empty() && set.empty(); }
};

/** The show's health, song by song. `lanes` from buildLanes over Hedron's track, `songs` the set's songs in order. */
ShowHealth showHealth (const TimelineLanes&, const Show&, const std::vector<HealthSong>& songs);

} // namespace sl
