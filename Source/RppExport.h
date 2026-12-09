#pragma once

#include "RppImport.h"

namespace sl
{

/** How a set is written as a REAPER project. */
struct RppExportOptions
{
    OutputLayout place;                         // whose outputs the role tracks get (HWOUT lines)
    juce::File voiceFolder;                     // the voice files when the set's cues.folder is empty (the app's)
    bool writeCueFiles = true;                  // copy the voice files and the beep next to the project (else: only
                                                // name them; for tests that only look at the text)
    bool stopMarkers = true;                    // "!1016" where a song waits for PLAY and at the set's end (off for a
                                                // recording's project: it is listened to straight through)
};

/** What went over to REAPER, and what didn't. */
struct RppExportReport
{
    int tracks = 0, audioClips = 0, midiItems = 0, regions = 0, markers = 0, tempoPoints = 0;
    int cueItems = 0, beepItems = 0, clickItems = 0, stopMarkers = 0, padItems = 0;
    bool hasShow = false;                       // the Hedron track carries the light show (the plugin's state)
    juce::File cueFolder;                       // where the voice files and the beep were copied to
    std::vector<juce::String> notes;            // done differently in REAPER, or left out (one line each)
    std::vector<juce::String> todo;             // to do in REAPER ("pick the MIDI output for ...")
    std::vector<juce::String> missingVoices;    // spoken cues whose voice file isn't made: not in the project
    std::vector<juce::String> missingFiles;     // audio files the set names that aren't there (still written)
};

/** The set as a REAPER project (.RPP) that REAPER opens and plays like the band's own projects: the tempo map and
    time signatures, the songs as regions, the part markers, a stop marker ("!1016", Transport: Stop) before every
    song that waits for PLAY, the audio tracks with their items and outputs (the place's outputs per role, as HWOUT
    lines), Hedron's metronome as REAPER click sources on a "Metronome (Hedron)" track, the spoken cues and count-ins
    as audio items on a "Cues" track, the MIDI tracks (Helix) with their events, device, channel and play offset, the
    Hedron track with the Hedron plugin (VST3) holding the light show, and the sample pads on a muted track. Media
    paths are relative to the project's folder where they are inside it, whole otherwise. Written through a
    temporary file. False with the error when the file can't be written. */
bool exportRpp (const ShowSet&, const juce::File& project, const RppExportOptions&, RppExportReport&, juce::String& error);

/** The project's text (what exportRpp writes). With writeCueFiles the cue files are copied as a side effect. */
juce::String rppExportText (const ShowSet&, const juce::File& project, const RppExportOptions&, RppExportReport&);

/** What doesn't go over to REAPER, or differently, before saving (short lines for the save sheet). */
juce::StringArray rppExportLosses (const ShowSet&, const OutputLayout& place);

/** The base64 lines REAPER keeps inside the Hedron plugin's <VST block for this show (what the plugin saves as its
    state): REAPER's 60-byte header, then the VST3 component state (the show JSON, JUCE's private data) and the
    controller's, in lines of 128 characters, then the program line "AAAQAAAA". */
juce::StringArray hedronVst3StateLines (const juce::String& showJson);
/** The <VST line REAPER writes for the Hedron plugin. */
juce::String hedronVst3Header();

} // namespace sl
