#pragma once

#include "DrumHits.h"

#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

namespace sl
{

/** A starter light show's sections, found in a song's audio on its tempo grid (no Python: the same idea as the show
    generator, tools/autoshow): the loudness, the timbre (a rough spectral envelope), the harmony (chroma) and the
    drums of every bar; where they change (a novelty curve over the bars' self-similarity, on a four-bar phrase grid
    from the first sound); which sections sound alike (repeats); then a name for each by where it is, whether it comes
    back and how loud it is (the loudest part that comes back is the chorus, a quieter one that comes back the verse,
    one that swells into a louder one a build...) and an energy 1-5 for its looks. */
struct SectionAudio
{
    std::vector<float> mix;            // the song (an original mix, or the backing track), mono, from the song's start
    std::vector<float> drums;          // the drums alone (a drum stem), same start; empty when there are none
    int sampleRate = 22050;
    std::vector<double> bars;          // the bar lines (seconds from the first sample): bar i is bars[i] to bars[i + 1]
    int beatsPerBar = 4;
};

enum class SectionRole { Silence, Intro, Riff, Verse, Chorus, Bridge, Break, Build, Peak, Outro };
/** "Intro", "Verse", "Break" ... ("" for silence). */
const char* sectionRoleName (SectionRole);

struct FoundSection
{
    int startBar = 0, endBar = 0;      // bars [startBar, endBar)
    SectionRole role = SectionRole::Silence;
    int energy = 0;                    // 1-5 (0: silence)
    int group = -1;                    // sections that sound alike share a group (-1: silence, or a build split off)
    float db = -80.0f, dbFirst = -80.0f, dbLast = -80.0f;   // mean bar loudness (dB under the loudest moment), its halves
    float density = 0.0f;              // drum hits (kick and snare) per beat
    float similarity = 0.0f;           // how much it sounded like its group's first section
    bool silent() const { return role == SectionRole::Silence; }
    /** What its marker says: the name and the energy ("Chorus 4"). */
    juce::String marker() const;
};

struct SectionAnalysis
{
    std::vector<FoundSection> sections;    // every bar in one section, in order
    std::vector<float> barDb, barDensity, novelty;   // per bar
    std::vector<DrumHit> drumHits;         // from the drum stem (or the mix when there is none), seconds
    int firstSoundBar = -1, lastSoundBar = -1;
    bool fromDrumStem = false;
    bool cancelled = false;
    /** The sections with sound, as their markers would name them: "Intro, Verse, Chorus, Verse, Chorus, Outro". */
    juce::StringArray names() const;
};

/** Finds the sections. Slow-ish (a second or two for a song): run it off the message thread. `stop` is asked now and
    then; true leaves it (cancelled set). A song needs bars (two or more) and some sound. */
SectionAnalysis findSongSections (const SectionAudio&, const std::function<bool()>& stop = {});

/** The marker for each section with sound (merging neighbours that would say the same), at its first bar: (bar,
    words). A song whose sound stops before its end gets "End dark" there. */
std::vector<std::pair<int, juce::String>> starterMarkers (const SectionAnalysis&);

/** The drum flashes a starter show gets, kept sparse (the looks do the work): snares and the big hits (a crash on a
    bar's one, with a kick or snare under it), never every kick. Energy 4-5 sections: snares on the eighths and big
    hits; energy 3: the backbeat (snares on 2 and 4) and big hits; calmer ones only a big hit where a phrase starts. Kinds: Snare, and
    Crash for a big hit. Times in seconds from the first sample, strength about 1 for a hard hit. */
std::vector<DrumPick> starterDrumPicks (const SectionAnalysis&, const SectionAudio&);

} // namespace sl
