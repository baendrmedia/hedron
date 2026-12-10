#pragma once

#include "AppLogic.h"

namespace sl::app
{

/** Each song's own level per track: demos next to mastered songs are far apart in loudness. A song's level on a track
    is the gain of its clips there (AudioClip::gain), so nothing new is saved: the clips that start in the song carry it. */
struct SongTrackLevel
{
    int track = -1;        // index into ShowSet::tracks (audio tracks with a clip that starts in the song)
    float gain = 1.0f;     // linear: the gain of the song's first clip on the track
    int clips = 0;         // the song's clips on the track
};
std::vector<SongTrackLevel> songTrackLevels (const ShowSet&, int song);

/** The song's level on a track: its clips there are scaled together so the first is at `gain` (clips that were set apart
    from each other stay apart). False when the song has no clip on the track. */
bool setSongTrackLevel (ShowSet&, int song, int track, float gain);

/** Does a role count for how loud a song is to the audience (the backing track, samples, other sounds, the original
    song)? The click and the cues are for the band's ears: they keep their level. */
bool countsForLoudness (Role);

/** The highest gain a song's level goes to (+12 dB): a quiet demo can be brought up that far. */
constexpr float kMaxSongGain = 3.98f;

/** How loud a song is: its clips on the tracks that count for loudness, as played (their gains, offsets, lengths),
    in LUFS (ITU-R BS.1770: K-weighting, 400 ms blocks, absolute and relative gates). Several tracks: their loudness
    added up (as if uncorrelated). -inf: no audio, or its files can't be read. Reads the files: not on the message thread
    for a whole set. */
double songLoudness (const ShowSet&, int song);

/** Match loudness: the level change (dB) that brings a song of `loudness` to `target` (both LUFS); 0 when either is
    unknown. */
double loudnessChange (double loudness, double target);

/** The level change applied to the song's tracks that count for loudness (their gains times the change, up to
    kMaxSongGain). Returns the change actually made (less when a track hit the top). */
double changeSongLoudness (ShowSet&, int song, double db);

/** The set's loudness to match: the median of the other songs' loudness (unknown ones left out), -14 LUFS when there
    are none. */
double targetLoudness (const std::vector<double>& otherSongs);

} // namespace sl::app
