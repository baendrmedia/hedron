#pragma once

// What the files of the app's logic (AppLogic.cpp, AppMidiChanges.cpp, AppLanes.cpp ...) share among themselves and
// nobody else needs.

#include "AppLogic.h"

namespace sl::app
{

/** The song the time is in (from its start to its end), -1 between songs. */
inline int songContaining (const std::vector<SongInfo>& songs, double t)
{
    for (size_t i = 0; i < songs.size(); ++i)
        if (t >= songs[i].start - 1.0e-6 && t < songs[i].end - 1.0e-6) return (int) i;
    return -1;
}

} // namespace sl::app
