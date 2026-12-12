#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sl::app
{

/** The app's questions and messages ("Save the set first?", "Couldn't open the set"). The old interface shows them
    as alert windows. While the tube is on it shows them itself, as one of its sheets: the Shell sets `shown`, which
    takes the box and says whether it has it (false: the alert window, as before). */
struct Boxes
{
    static inline std::function<bool (const juce::MessageBoxOptions&, std::function<void (int)>)> shown;

    /** A question: `done` gets the code of the button that was pressed (0: Esc). */
    static void ask (const juce::MessageBoxOptions& box, std::function<void (int)> done)
    {
        if (shown && shown (box, done)) return;
        juce::AlertWindow::showAsync (box, std::move (done));
    }

    /** Something to read, with OK. */
    static void say (juce::MessageBoxIconType icon, const juce::String& title, const juce::String& text)
    {
        if (shown && shown (juce::MessageBoxOptions().withIconType (icon).withTitle (title).withMessage (text).withButton ("OK", 0), {})) return;
        juce::AlertWindow::showMessageBoxAsync (icon, title, text);
    }
};

}
