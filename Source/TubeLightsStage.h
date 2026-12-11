#pragma once

#include "TubePages.h"

/** The stage of the Lights page's Look and Calibrate sections (TubeLightsStage.cpp): the stage as the lights have it
    (Frontend::stage), with the lights on it to pick and, when the show's Edit layout is on, to drag. */
namespace sl::tube::lights
{

struct StagePick
{
    std::vector<int> sel;   // the picked lights, by their place in the show's list

    bool picked (int i) const { return std::find (sel.begin(), sel.end(), i) != sel.end(); }
    /** A click on a light: it alone, or (Shift or Cmd) added to the picked ones or taken out of them. */
    void pick (int i, const juce::ModifierKeys&);
    /** Drops the picked lights that aren't there any more (another rig, a light deleted elsewhere). */
    void prune (int count);

    struct Opts
    {
        std::string prefix;                 // of the ids: <prefix>map (the floor), <prefix>light<i> (a light)
        bool move = false;                  // the lights can be dragged (the show's Edit layout)
        bool names = false, addresses = false;   // written under each light
        /** Drawn after the stage, before the lights' marks (the drum kit): the stage's box. */
        std::function<void (int x, int y, int w, int h)> under;
        juce::String what;                  // what a picked light is for, in its tip ("its calibration is on the right")
    };
    /** The stage in this box: a click picks a light (Shift-click: more), a box drawn around lights picks them, and with
        move on a picked light drags them all. */
    void draw (Ui&, Frontend&, int x, int y, int w, int h, const Opts&);

    /** Where a place on the stage (0..1) is in a box of this size, as Frontend::stage draws it. */
    static int X (int x, int w, float f) { return x + juce::roundToInt ((float) w * (0.04f + f * 0.92f)); }
    static int Y (int y, int h, float f) { return y + juce::roundToInt ((float) h * (0.05f + f * 0.9f)); }

private:
    bool moved = false, narrowOnUp = false, banding = false;
    int lastX = 0, lastY = 0, bandX0 = 0, bandY0 = 0, bandX1 = 0, bandY1 = 0;
    std::vector<int> bandFrom;
};

}
