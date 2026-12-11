#pragma once

#include "TubePages.h"
#include "AppSession.h"

// The sheets of a song and of the Set page's other parts that the old Set tab showed (AppSheets.cpp), drawn by the
// tube (TubeSheetsSong.cpp, TubeSheetsRecord.cpp). They do their work through the same session and model calls as
// the old ones.

namespace sl::tube
{

/** A sample pad: its sound file, name, volume, hold, its key and MIDI note (learned), the inputs the pads listen to,
    Listen, Clear. */
std::unique_ptr<Sheet> makeSamplePadSheet (Frontend&, int pad);
/** A device track's changes in a song: the song, where it sends, the channel and timing, the list of program and
    control changes and notes; add, change, delete, send now. */
std::unique_ptr<Sheet> makeMidiSheet (Frontend&, int track, int song);
/** A new song from audio files (request.toSong < 0), or more files for a song: what each file is, and for a new song
    its name, tempo, time signature, count-in, the silence at the start, the starter light show. */
std::unique_ptr<Sheet> makeNewSongSheet (Frontend&, const sl::app::AppSession::SongRequest&);
/** A song's settings: name, tempo and time signature at its start (tap, from the click track), count-in, what the
    lights do at its end, its colors, the tempo changes inside it, its tracks, start at the first sound. */
std::unique_ptr<Sheet> makeSongSheet (Frontend&, int song);
/** A song's own level per track, and Match loudness. */
std::unique_ptr<Sheet> makeSongLevelsSheet (Frontend&, int song);
/** REC's setup ("record": the inputs with their meters, tick and name, Check levels, the folder, the whole rehearsal),
    the recordings ("takes") and a take's files as drum tracks ("drums": the last take). */
std::unique_ptr<Sheet> makeRecordSheet (Frontend&, const juce::String& page);
/** Save as a REAPER project: the place whose outputs, what doesn't go over, where; then what came over. */
std::unique_ptr<Sheet> makeRppExportSheet (Frontend&);

/** Another sheet in front, and this one back when it is closed (a song's own colors from its settings). */
std::unique_ptr<Sheet> thenBack (Frontend&, std::unique_ptr<Sheet> inner, std::function<std::unique_ptr<Sheet>()> back);

}
