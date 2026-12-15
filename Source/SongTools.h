#pragma once

// What the Song menu makes out of a song, for whichever interface asks: Parts from markers, Flashes from the drums
// (and again, with the last settings) and the starter light show. They work on ReaperBridge (REAPER in the plugin, the
// app's own set in the app) and on the show; what they say, and the question before a starter show replaces a song's
// parts, go to the interface that asked.

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include "PluginProcessor.h"
#include "Timeline.h"
#include "DrumHits.h"

namespace sl::ui
{

class SongTools
{
public:
    explicit SongTools (HedronProcessor&);
    ~SongTools();

    /** What the tools say ("Intro: 4 parts from 6 markers", "Put REAPER's cursor in a song first."). */
    std::function<void (const juce::String&)> say;
    /** Before a starter light show replaces a song's parts or markers: the interface asks, and calls yes on Replace.
        Not set: it goes ahead. */
    std::function<void (const juce::String& title, const juce::String& text, std::function<void()> yes)> askReplace;
    /** The light show or the set may have changed: the interface reads them again. */
    std::function<void()> onChanged;
    /** A starter show made right after + Song: the interface brings its timeline up. */
    std::function<void()> onShowMe;

    /** Flashes from the drums: the track (REAPER's index), the pad for kicks, snares and crashes (-1: none). */
    struct DrumSettings
    {
        int track = -1;                                  // REAPER's track index
        juce::String trackName;                          // and its name (found again by it in another project)
        std::array<int, kDrumKinds> kindTracks { { -1, -1, -1, -1, -1 } };   // audio: a drum from its own track (a drum
        std::array<juce::String, kDrumKinds> kindTrackNames;                  // stem), -1 = from the track above
        bool midi = false;                               // read its MIDI notes (else its audio)
        std::array<int, kDrumKinds> pads { { -1, -1, -1, -1, -1 } };   // each kind's first pad
        std::array<std::vector<int>, kDrumKinds> morePads;             // and its other pads
        std::array<int, kDrumKinds> modes { { 0, 0, 0, 0, 0 } };       // with 2+ pads: 0 together, 1 alternate, 2 random
        int runPreset = 1;                                             // random runs: 0 short 1-3, 1 medium 2-6, 2 long 4-12
        int shuffle = 0;                                               // Shuffle again counts this up
        std::array<juce::String, kDrumKinds> notes;      // MIDI: the notes of each kind ("35 36")
        float sensitivity = 0.5f, share = 1.0f;          // softer hits too; the loudest share kept
        double snapQN = kSnapAutomatic, minGapQN = 0.25, lengthQN = 0.25, nudgeMs = 0.0;
        int where = 0;                                   // 0 the song, 1 the part at the cursor, 2 REAPER's time selection
        bool replace = true;
        bool used = false;                               // set once: the settings start from these
    };
    /** The last settings, kept on this computer (so H works after a restart too). Load again before using them: the
        other interface may have changed them. */
    DrumSettings lastDrums;
    void saveDrumSettings();
    void loadDrumSettings();
    /** Flashes from the drums with these settings: the hits found in the drum track become flash notes. */
    void flashesFromDrums (const DrumSettings&);
    /** H: the last settings with their tracks found again by name, on the time selection when there is one. False:
        nothing set yet, or a track is gone: the settings window first. */
    bool drumSettingsAgain (DrumSettings& out);

    /** A starter light show's own part of the edit: its flashes, and what the report says. With it, the song's old
        part markers go and only `extra` is used. */
    struct StarterParts
    {
        EditPlan flashes;
        int snares = 0, bigHits = 0;
        juce::StringArray sections;        // "Intro", "Verse", ...
        bool drumTrack = false, padsMissing = false;
    };
    /** The song's parts from its markers. at: the time that says which song (default: the cursor); extra: markers to
        put in first (in the same undo step), e.g. a part added on an empty parts lane. */
    void buildPartsFromMarkers (double at = -1.0, std::vector<TimelineMarker> extra = {}, const StarterParts* starter = nullptr);

    /** Song > Make a starter light show: Hedron listens to the song (its original or backing track, and a drum track
        if there is one), finds its sections on the song's bars (SongSections), writes a marker for each ("Verse 2",
        "Chorus 4"), makes the parts from them (Parts from markers) and, with a drum track, flashes on the snares and the
        big hits. One undo step. A song that has parts or part markers is asked about first (they're replaced); right
        after + Song (NewSong) such a song is left alone, and onShowMe is called when the show is made. */
    enum class StarterFrom { Menu, NewSong, Confirmed };
    void makeStarterShow (double at = -1.0, StarterFrom from = StarterFrom::Menu);
    bool listening() const { return starterBusy; }

private:
    HedronProcessor& lights;
    TimelineData tl;            // as the bridge has it, read again before each tool
    TimelineLanes lanes;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);   // false once the tools are gone
    bool starterBusy = false;

    void reload();
    void message (const juce::String& text) { if (say) say (text); }
    bool songSpan (double at, double& start, double& end) const;
    const PartBlock* partAt (double t) const;

    JUCE_DECLARE_NON_COPYABLE (SongTools)
};

} // namespace sl::ui
