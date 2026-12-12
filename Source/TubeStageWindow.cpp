#include "TubeStageWindow.h"
#include "PluginProcessor.h"
#include "UiCommon.h"
#include "Tube.h"
#include "TubeStageView.h"

namespace sl::tube
{

/** The view: the lights each time the screen shows a new picture, when they changed. */
struct StageWindow::View : juce::Component
{
    View (HedronProcessor& p, const Look& l) : processor (p), look (l), visualizer (p, state)
    {
        dressUp();
        setLookAndFeel (&dress);
        addAndMakeVisible (visualizer);
        addChildComponent (crt);   // (Terminal, 3D: scan lines and the tube's edge, as on the screen)
        setOpaque (true);
        beat = juce::VBlankAttachment (this, [this]
        {
            DmxFrame f {};
            processor.getPreviewFrame (f);
            const double now = juce::Time::getMillisecondCounterHiRes();
            dressUp();
            if (const bool tube = ! plainLook() && visualizer.in3D(); tube != crt.isVisible()) crt.setVisible (tube);
            if (std::memcmp (&f, &frame, sizeof (f)) == 0)
            {
                // the band moves by itself: 25 pictures a second
                if (visualizer.wantsFrames() && now - movedAt >= 40.0) { movedAt = now; visualizer.repaint(); }
                return;
            }
            frame = f;
            movedAt = now;
            visualizer.setFrame (frame);
        });
    }
    ~View() override { setLookAndFeel (nullptr); }
    /** The page's colours and theme, when they changed (Settings). */
    void dressUp()
    {
        Palette p;
        p.set (look);
        const bool plain = plainLook();
        if (! dress.setPalette (p) && plain == wasPlain) return;
        wasPlain = plain;
        dress.applyColours();
        sendLookAndFeelChange();
    }
    void resized() override { visualizer.setBounds (getLocalBounds()); crt.setBounds (getLocalBounds()); }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

    HedronProcessor& processor;
    const Look& look;
    StageDress dress;
    bool wasPlain = false;
    sl::ui::UiState state;
    sl::ui::Visualizer visualizer;
    sl::ui::CrtOverlay crt;
    DmxFrame frame {};
    double movedAt = 0.0;
    juce::VBlankAttachment beat;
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
