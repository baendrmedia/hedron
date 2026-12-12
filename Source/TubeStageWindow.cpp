#include "TubeStageWindow.h"
#include "PluginProcessor.h"
#include "UiCommon.h"

namespace sl::tube
{

/** The view: the lights each time the screen shows a new picture, when they changed. */
struct StageWindow::View : juce::Component
{
    explicit View (HedronProcessor& p) : processor (p), visualizer (p, state)
    {
        addAndMakeVisible (visualizer);
        setOpaque (true);
        beat = juce::VBlankAttachment (this, [this]
        {
            DmxFrame f {};
            processor.getPreviewFrame (f);
            if (std::memcmp (&f, &frame, sizeof (f)) == 0) return;
            frame = f;
            visualizer.setFrame (frame);
        });
    }
    void resized() override { visualizer.setBounds (getLocalBounds()); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

    HedronProcessor& processor;
    sl::ui::UiState state;
    sl::ui::Visualizer visualizer;
    DmxFrame frame {};
    juce::VBlankAttachment beat;
};

StageWindow::StageWindow (HedronProcessor& p, std::function<void()> closed)
    : juce::DocumentWindow ("Hedron visualizer", juce::Colours::black, juce::DocumentWindow::closeButton | juce::DocumentWindow::maximiseButton),
      onClosed (std::move (closed))
{
    view = std::make_unique<View> (p);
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
