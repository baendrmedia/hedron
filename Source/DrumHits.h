#pragma once

#include <vector>

namespace sl
{

/** Drum hits found in audio (a drum stem works best, a full mix roughly): when, and how hard each band hit,
    scaled so a hard hit is about 1. The same idea as the show generator's analysis (tools/autoshow/analyse.py):
    the onset strength of a kick band (30-120 Hz), a snare band (150-400 Hz plus 2-5 kHz) and a cymbal band
    (6-11 kHz), and hits where their sum peaks. */
struct DrumHit
{
    double time = 0.0;
    float kick = 0.0f, snare = 0.0f, cymbal = 0.0f;
};

/** mono: the audio at sampleRate (22050 is plenty). Times are seconds from the first sample. */
std::vector<DrumHit> findDrumHits (const std::vector<float>& mono, int sampleRate);

/** What a flash can follow. Audio finds kicks, snares and crashes; MIDI drums all five. */
enum class DrumKind { Kick, Snare, Crash, Toms, HiHat };
constexpr int kDrumKinds = 5;
const char* drumKindName (DrumKind);   // "Kicks", "Snares", "Crashes", "Toms", "Hi-hat and ride"

struct DrumPick
{
    double time = 0.0;
    DrumKind kind = DrumKind::Kick;
    float strength = 1.0f;   // how hard: about 1 for a hard hit (audio), velocity / 127 (MIDI)
};

/** Which hits are kicks, snares and crashes. sensitivity 0-1: 0.5 the usual, higher picks softer hits too.
    A hit can be a crash and a kick at once. */
std::vector<DrumPick> classifyDrumHits (const std::vector<DrumHit>&, float sensitivity);

/** The hits of one drum from its own track (a drum stem: the kick mic, the snare mic, the overheads): every hit is
    that drum, by the strength of its band (kick: the kick band; snare: the snare bands; toms: the louder of the two;
    crashes and hi-hat: the cymbal band). Bleed from the other drums is quieter and stays under the threshold.
    sensitivity 0-1 as for classifyDrumHits. */
std::vector<DrumPick> hitsOfOneDrum (const std::vector<DrumHit>&, DrumKind, float sensitivity);

/** A note of a MIDI drum track. */
struct DrumNote
{
    double time = 0.0;
    int pitch = 36, velocity = 100;
};

/** The General MIDI drum notes of each kind (most drum plugins use them): kick 35 36, snare 38 40, crash 49 52 55
    57, toms 41 43 45 47 48 50, hi-hat and ride 42 44 46 51 53 59. */
std::vector<int> defaultDrumNotes (DrumKind);

/** MIDI drum notes as hits, each kind by its notes. sensitivity 0-1: the softest velocity taken, 0.5 = 55. */
std::vector<DrumPick> drumsFromMidi (const std::vector<DrumNote>&, const std::vector<std::vector<int>>& notesPerKind, float sensitivity);

/** Keeps the loudest share of each kind's hits (1 = all, 0.5 = the louder half). */
void keepLoudest (std::vector<DrumPick>&, float share);

/** "36 38 40" and back. */
std::vector<int> parseNoteList (const char* text);

} // namespace sl
