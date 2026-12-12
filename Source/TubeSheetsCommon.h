#pragma once

#include "Tube.h"

// Small things the song and record sheets share (TubeSheetsSong.cpp, TubeSheetsRecord.cpp).

namespace sl::tube
{

/** A button that does something: its sign and verb. Off: dim and inert. Danger: red (it takes something away).
    Returns the width. */
int action (Ui&, const std::string& id, int x, int y, const juce::String& label, const char* icon, std::function<void()> act, const juce::String& tip, bool off = false, bool danger = false);
/** Text as lines of at most `chars` characters (a list shows them; the lines a long line is broken into are indented). */
juce::StringArray wrapped (const juce::String& text, int chars);
/** One line of text that may be longer than its room: cut to it, the whole of it in the tip (region `id`). */
void sayLine (Ui&, int x, int y, int w, const juce::String& text, Px colour, const std::string& id);

}
