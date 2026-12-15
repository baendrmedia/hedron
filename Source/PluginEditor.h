#pragma once

#include "PluginProcessor.h"
#include "UiCommon.h"

namespace sl::tube { class TubeView; }

/** Hedron's window, in the app and in the plugin: the tube (Tube.h), the whole of it. The app's tube asks the app's
    session (AppHooks::tubeHost); the plugin's asks REAPER and the processor (makePluginHost), and has no Set and no
    Mixer page (REAPER is the set there). */
class HedronEditor : public juce::AudioProcessorEditor
{
public:
    /** The plugin's smallest window: the app's (AppMain's MainWindow without its title bar). */
    static constexpr int kPluginMinWidth = 1180, kPluginMinHeight = 660;

    explicit HedronEditor (HedronProcessor&);
    ~HedronEditor() override;

    sl::tube::TubeView* tubeView() { return tube.get(); }
    /** The window in this theme from now on (kept on this computer); the tube follows it by itself. */
    void setTheme (sl::ui::Theme);

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    /** The plugin's Stage mode: the tube in a window of its own over the whole screen, and back into REAPER's. */
    void setPluginStage (bool up);
    /** The tube in a window over the whole screen (Stage mode's, and the header's Full), or back in REAPER's. */
    void setFullWindow (bool on);
    struct FullWindow : juce::DocumentWindow
    {
        FullWindow();
        void closeButtonPressed() override { if (onClose) onClose(); }
        std::function<void()> onClose;
    };
    std::unique_ptr<FullWindow> fullWindow;

    HedronProcessor& lights;
    juce::SharedResourcePointer<sl::ui::SharedLookAndFeel> sharedLnf;   // first: everything below draws with it
    std::unique_ptr<sl::tube::TubeView> tube;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HedronEditor)
};
