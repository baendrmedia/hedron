#pragma once

#include <juce_core/juce_core.h>
#include <functional>

namespace sl
{

/** True in the Hedron app (set once at start), false in the plugin. */
inline bool& runningAsApp() { static bool app = false; return app; }

/** Words for the host Hedron runs in: the plugin's texts name REAPER ("REAPER's cursor"); in the app the same texts
    say "the cursor", "the playhead", "a marker". */
inline juce::String forHost (const juce::String& text)
{
    if (! runningAsApp() || ! text.contains ("REAPER")) return text;
    auto t = text;
    const char* pairs[][2] = {
        { "REAPER's cursor", "the cursor" }, { "REAPER's edit cursor", "the cursor" }, { "REAPER's playhead", "the playhead" },
        { "REAPER's time selection", "the time selection" }, { "REAPER's own time selection", "the time selection" },
        { "REAPER's markers", "the markers" }, { "REAPER's bars", "the bars" }, { "REAPER's undo", "Undo" },
        { "a REAPER marker", "a marker" }, { "REAPER markers", "markers" }, { "REAPER marker", "marker" },
        { "REAPER's regions", "the songs" }, { "REAPER regions", "songs" }, { "REAPER's", "Hedron's" },
        { "in REAPER", "" }, { "stop REAPER", "stop" }, { "Stop REAPER", "Stop" }, { "REAPER", "Hedron" } };
    for (auto& p : pairs) t = t.replace (p[0], p[1]);
    return t.replace ("  ", " ").replace (" .", ".").replace (" :", ":");
}

/** The app's own "add a song" (from audio files, on the Set tab): the Show tab's + Song opens it in the app. */
inline std::function<void()>& appAddSong() { static std::function<void()> f; return f; }

/** The app: a starter light show for the song at this time (the set's seconds), right after + Song. The Timeline tab
    makes it (TimelinePage::makeStarterShow). */
inline std::function<void (double)>& appStarterShow() { static std::function<void (double)> f; return f; }
/** Who set appStarterShow (the tube's Timeline page, else the old one): only that one clears it. */
inline const void*& appStarterShowOwner() { static const void* owner = nullptr; return owner; }

} // namespace sl
