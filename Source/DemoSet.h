#pragma once

#include "AppSet.h"
#include <functional>

namespace sl::app
{

/** The demo for a newcomer ("Try the demo" on the empty Set tab and in Setup step 3): two songs of the bands Hedron
    was made for, "Whispers in the Void" (Post Void) and "MAGA Quark" (Banshee), with their real light shows on their
    rig. Played on the computer's own outputs, no lights needed: the stage view shows the show. The songs are
    (c) Post Void and Banshee, all rights reserved, included only as Hedron's demo (Resources/demo/README.md).

    The set (Resources/demo/Hedron demo.hedronset) is built into every Hedron; the songs' audio (two MP3s, about
    9 MB) only into the app, which hands it over with setDemoMedia. tools/demo/README.md says how the demo is made. */

/** The set as built into Hedron (its text; its audio as "Media/<file>"). Empty when it isn't built in. */
juce::String demoSetText();

/** Where the demo's audio files come from: the file's name ("MAGA Quark.mp3") into `data`, false when it isn't
    there. The app sets it at start (the plugins have no demo). */
void setDemoMedia (std::function<bool (const juce::String& fileName, juce::MemoryBlock& data)>);

/** The demo's audio files in `media` (written only when missing). False with a reason when one can't be. */
bool writeDemoMedia (const ShowSet& demo, const juce::File& media, juce::String& error);

/** The demo where it lives (~/Documents/Hedron demo/): its audio written when missing, its set written when it
    isn't there yet (a demo the user changed and saved stays as it is). Returns the set file, File() with a reason
    when it couldn't. */
juce::File prepareDemo (const juce::File& folder, juce::String& error);

} // namespace sl::app
