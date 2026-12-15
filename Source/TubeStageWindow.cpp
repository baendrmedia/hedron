#include "TubeStageWindow.h"
#include "PluginProcessor.h"
#include "UiCommon.h"
#include "Tube.h"
#include "TubeView.h"

namespace sl::tube
{

/** The view: a tube of its own with the stage on all of it (TubeView's window mode), in the main window's look. */
struct StageWindow::View : TubeView
{
    View (HedronProcessor& p, const Look& l) : TubeView (p, l) {}
};

StageWindow::StageWindow (HedronProcessor& p, const Look& look, std::function<void()> closed)
    : juce::DocumentWindow ("Hedron visualizer", juce::Colours::black, juce::DocumentWindow::closeButton | juce::DocumentWindow::maximiseButton),
      onClosed (std::move (closed))
{
    view = std::make_unique<View> (p, look);
    setUsingNativeTitleBar (true);
    setContentNonOwned (view.get(), false);
    setResizable (true, false);
    setResizeLimits (320, 180, 8000, 6000);
    const auto saved = juce::Rectangle<int>::fromString (sl::ui::uiSettings().getValue ("tubeStageWindow"));
    if (! saved.isEmpty() && juce::Desktop::getInstance().getDisplays().getDisplayForRect (saved) != nullptr)
        setBounds (saved);
    else
        centreWithSize (960, 600);
    setVisible (true);
    toFront (true);
}

StageWindow::~StageWindow()
{
    sl::ui::uiSettings().setValue ("tubeStageWindow", getBounds().toString());
    clearContentComponent();
}

void StageWindow::closeButtonPressed()
{
    // (not from inside its own callback: whoever owns it lets it go)
    juce::MessageManager::callAsync ([cb = onClosed] { if (cb) cb(); });
}

}
