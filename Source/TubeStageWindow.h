#pragma once

#include "Visualizer.h"
#include "Tube.h"

class HedronProcessor;

namespace sl::tube
{

/** The visualizer in a window of its own, for a second screen or a projector: Hedron's own (Visualizer), drawn by a tube
    of its own (TubeView) as the stage view on the pages is, the lights as they are now. It stays open across the pages and Stage mode; closing it
    puts the visualizer back in its place on the page. Where it was is remembered. */
class StageWindow : public juce::DocumentWindow
{
public:
    /** look: the new interface's monitor settings (its colours and theme for the buttons). */
    StageWindow (HedronProcessor&, const Look&, std::function<void()> closed);
    ~StageWindow() override;
    void closeButtonPressed() override;

private:
    struct View;
    std::unique_ptr<View> view;
    std::function<void()> onClosed;
};

}
