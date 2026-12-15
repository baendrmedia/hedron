#pragma once

#include "AppSet.h"

#include <functional>

namespace sl
{

/** Lining up an original song with the click: the song as recorded often sits a few milliseconds off the set's
    tempo map (a bounce that started early, an item placed by ear). Its drum hits say by how much; moving the clip by
    that puts the song on the click. The lights and everything else stay where they are. */
struct LineUp
{
    int track = -1, clip = -1;
    double position = 0.0;          // where the clip was when measured, and its file: it's moved only if it's still there
    juce::String file;
    juce::String song;              // the song (region) it's in
    bool drums = false;             // a drum recording (not the original song)
    double offset = 0.0;            // seconds the audio is late against the click (< 0: early); the clip moves by -offset
    int hits = 0;                   // drum hits it was measured on
    double first = 0.0, last = 0.0; // the offset in the song's first and last third: how much it drifts
    double share = 0.0;             // the part of the hits that sit together at that offset
    bool sure = false;              // enough hits, and most of them agree
    juce::String problem;           // why it couldn't tell (the file can't be read, too few hits)
};

/** A drum recording to line up like the original song: an audio clip whose track or file says "drum" ("Drums",
    "end-of-dawn-drums.wav", "In Plain Sight - Drums Solo.mp3"), not on the click's or the cues' track. Not the drum
    stems recorded at rehearsal ("Kick (drum stem)"): they sit where they were played. */
bool isDrumClip (const SetTrack&, const AudioClip&);

/** What Line up moves, in these songs (indices into songsOf; empty: all): the original songs' clips and the drum
    recordings' (isDrumClip), each measured on its own. */
std::vector<std::pair<int, int>> lineUpClips (const ShowSet&, const std::vector<int>& songs = {});

/** How far hits (project seconds) sit from the 16th notes of the tempo map, with the hit finder's own lag taken off;
    + = late: where most of them pile up (off-grid hits, fills and swing don't pull it). first / last: the same for
    the first and last third of the hits; share: the part of the hits in that pile. */
double offsetFromClick (const std::vector<double>& hitTimes, const TempoMap&, double* first = nullptr, double* last = nullptr,
                        double* share = nullptr);

/** Measures each clip (reads its file: not on the message thread). keepGoing is asked between clips. */
std::vector<LineUp> measureLineUp (const ShowSet&, const std::vector<std::pair<int, int>>& clips,
                                   const std::function<bool()>& keepGoing = {});

/** Moves the clips that were measured surely and are 3 ms or more off; returns how many moved. */
int applyLineUp (ShowSet&, const std::vector<LineUp>&);

/** "Whispers: 14 ms earlier", "Whispers (drums): 9 ms earlier", "End of Dawn: already on the click (2 ms)" ... one line
    per clip. */
juce::String lineUpReport (const std::vector<LineUp>&);

/** Where a new recording of a clip's song (the mix for a demo, a new bounce) sits against the clip as it plays now:
    the two are compared by where their sounds start (drums, picking, words), over the clip's first minute and its
    last half minute, so the new one can play in its place without moving anything else. */
struct AudioMatch
{
    bool found = false;
    double offset = 0.0;         // seconds into the new file at the clip's start (< 0: the new file starts after it)
    double rate = 1.0;           // the new file's playback rate, so the two stay together to the end
    bool rateMeasured = false;   // compared at the end too (else the old clip's rate)
    double fileLength = 0.0;     // the new file's, seconds
    double match = 0.0;          // how alike they are where they were compared (0..1)
    bool oldToEnd = false;       // the old clip played its file to the end (the new one then plays to its own end)
    juce::String problem;        // why it couldn't tell
    juce::String detail;         // what each piece matched (for the tests)
};

/** Measures (reads both files: not on the message thread). */
AudioMatch matchRecording (const ShowSet&, const AudioClip& old, const juce::File& newFile);

/** The clip plays newFile instead, where `match` puts it (not found: from the file's start at the clip's start);
    its volume and fades stay, everything else in the set stays where it is. "" or why not. */
juce::String replaceClipAudio (ShowSet&, int track, int clip, const juce::File& newFile, const AudioMatch&);

/** The hit finder's lag: hits on the beat come out this much late (seconds). */
constexpr double kDrumHitLag = 0.005;

} // namespace sl
