#pragma once

#include "Visualizer.h"

class HedronProcessor;

namespace sl::tube
{

/** The visualizer in a window of its own, for a second screen or a projector: Hedron's own (Visualizer), painted by
    itself at the screen's rate, the lights as they are now. It stays open across the pages and Stage mode; closing it
    puts the visualizer back in its place on the page. Where it was is remembered. */
class StageWindow : public juce::DocumentWindow
{
public:
    StageWindow (HedronProcessor&, std::function<void()> closed);
    ~StageWindow() override;
    void closeButtonPressed() override;

private:
    struct View;
    std::unique_ptr<View> view;
    std::function<void()> onClosed;
};

}
