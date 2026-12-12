#pragma once

#include "TubePages.h"

namespace sl::tube
{

// The Set page's own sheets (TubeSetMore.cpp): what the old Set tab folds open in place.
/** The metronome: on, its sound, the beats, count-in only, the accent, the volume. */
std::unique_ptr<Sheet> makeMetronomeSheet (Frontend&);
/** The spoken cues: on, what is said, the volume, the voice, the folder, Listen. song: the song Listen says. */
std::unique_ptr<Sheet> makeCuesSheet (Frontend&, std::function<int()> song);
/** The drums played live (TubeDrums.cpp): each drum's note, sound, output and how hard; the module, the delay, the drum plugin. */
std::unique_ptr<Sheet> makeDrumsSheet (Frontend&);
/** A name, then a new track that sends to a device (a Helix, an amp). */
std::unique_ptr<Sheet> makeDeviceTrackSheet (Frontend&);

/** A box that says what is chosen, with the sign of a list; a click calls open (which shows the menu). */
void pickBox (Ui&, const std::string& id, int x, int y, int w, const juce::String& text, Px colour, std::function<void()> open, const juce::String& tip, bool off = false);
/** A button that chooses: a lamp and what it chooses. Off: dim and inert. Returns the width. */
int lamp (Ui&, const std::string& id, int x, int y, const juce::String& label, bool on, std::function<void()> act, const juce::String& tip, bool off = false);

}
