#pragma once

#include "Tube.h"

/** The Plain look's painter (Tube.h): what the pages asked Screen for, painted at the screen's full sharpness. */
namespace sl::tube::plain
{

/** The parts of the window, in points, where what is painted now isn't what was painted last time. */
juce::RectangleList<int> changes (std::vector<Screen::Cmd>& now, const std::vector<Screen::Cmd>& before, float k);

/** Paints it all, k points a tube pixel, as far as it lies in the graphics' clip. hole: paints the stage view into this
    box (in points). */
void paint (juce::Graphics&, const std::vector<Screen::Cmd>&, const Palette&, float k,
            const std::function<void (juce::Graphics&, juce::Rectangle<float>)>& hole);

/** The points a tube pixel has in the Plain look (before the app's own UI size). */
constexpr float unit = 1.75f;

}
