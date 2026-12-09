#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace sl
{

/** Developer aid (the app's scripted click-through, HEDRON_APP_SCRIPT): while `on`, a file dialog isn't opened;
    it is answered from `answers` (one entry per dialog, its files; an empty entry or none left = cancelled). */
struct ScriptedFiles
{
    bool on = false;
    std::vector<juce::Array<juce::File>> answers;
    juce::String lastTitle;     // the dialog that was asked for last
    int unanswered = 0;         // dialogs that came up with no answer waiting
    int copyPaceMs = 0;         // Save as waits this long after each piece (1 MB) it copies: slow enough to stop it
};
inline ScriptedFiles& scriptedFiles() { static ScriptedFiles s; return s; }

/** Asks for files (or a folder) with the system's dialog and hands what was picked to `done`: nothing picked is an
    empty array. `chooser` keeps the dialog alive. */
inline void pickFiles (std::unique_ptr<juce::FileChooser>& chooser, const juce::String& title, const juce::File& start,
                       const juce::String& wildcard, int flags, std::function<void (const juce::Array<juce::File>&)> done)
{
    if (auto& s = scriptedFiles(); s.on)
    {
        s.lastTitle = title;
        juce::Array<juce::File> files;
        if (s.answers.empty()) ++s.unanswered;
        else { files = s.answers.front(); s.answers.erase (s.answers.begin()); }
        juce::MessageManager::callAsync ([done, files] { done (files); });   // later, as the real dialog answers
        return;
    }
    chooser = std::make_unique<juce::FileChooser> (title, start, wildcard);
    chooser->launchAsync (flags, [done] (const juce::FileChooser& fc) { done (fc.getResults()); });
}

} // namespace sl
