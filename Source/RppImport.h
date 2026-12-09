#pragma once

#include "AppSet.h"

namespace sl
{

/** What an import found and what it left out. */
struct RppImportReport
{
    int tracks = 0, audioClips = 0, midiItems = 0, regions = 0, markers = 0, tempoPoints = 0;
    bool hasShow = false;                       // the Hedron track's show was read into ShowSet::show
    int stopMarkers = 0;                        // markers that stop REAPER's transport ("!1016"): not parts
    int goOnSongs = 0;                          // songs set to go on into the next one (the project has stop markers,
                                                // and none between them and the next song)
    std::vector<juce::String> skipped;          // things the app doesn't do, one line each ("Track 'Beep': FX 'Saturn 2'")
    std::vector<juce::String> missingFiles;     // audio files the project names that aren't there
};

/** A marker named "!" and a command id runs that REAPER action when playback passes it. These ids stop (or pause)
    the transport: 1016 Transport: Stop, 40667 / 40668 Stop (save / delete recorded media), 40044 Play/stop, 40328
    Play/stop (move edit cursor on stop), 1008 Pause, 40073 Play/pause (REAPER 7's action list). */
bool isStopAction (int commandId);
/** The ones that only stop (what Hedron's export writes: "!1016"). A project with one of these uses stop markers
    on purpose: there, a song with none before the next one goes on into it. */
bool isPlainStopAction (int commandId);
/** "!1016" -> 1016; -1 when the name isn't an action marker ("!" and a number). */
int markerAction (const juce::String& name);

/** Reads a REAPER project (.RPP) into a set: tracks with their audio items (offset, length, playrate, gain, fades,
    loop, mute), MIDI items (notes and CC / program changes in project seconds, through the tempo map), the tempo map
    and time signatures, markers and regions, each track's volume, pan, mute (folders included), where it goes (master
    send, hardware outputs, MIDI hardware output), and the show inside the Hedron plugin's state. Action markers
    ("!1016") aren't markers in the set: stop markers say which songs wait for PLAY (SongOptions::goOn).
    out.file is set to <project folder>/<project name>.hedronset so relative media paths resolve. */
bool importRpp (const juce::File& project, ShowSet& out, RppImportReport& report, juce::String& error);

} // namespace sl
