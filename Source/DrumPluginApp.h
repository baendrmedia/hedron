#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sl::app
{

/** Was the app started to run a drum plugin in a program of its own (DrumPlugin), not to be Hedron? */
bool startedAsDrumPlugin();
juce::JUCEApplicationBase* makeDrumPluginApp();

#if JUCE_MAC
/** No Dock icon, and no napping: the plugin's program has no window, macOS would slow it down. */
void stayAwakeInTheBackground();
#endif

} // namespace sl::app
