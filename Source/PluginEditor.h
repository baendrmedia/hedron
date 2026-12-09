#pragma once

#include "ShowPage.h"
#include "PatchPage.h"
#include "LookPage.h"
#include "MidiPage.h"
#include "CalibratePage.h"
#include "HelpPage.h"
#include "TimelinePage.h"
#include "StageMode.h"
#include "FixtureLibrary.h"

/** The tabs. In Glass the tab bar starts where the header starts, so the two line up. */
class HedronTabs : public juce::TabbedComponent
{
public:
    HedronTabs() : juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop) {}
    void resized() override
    {
        juce::TabbedComponent::resized();
        if (sl::ui::isGlass())
            getTabbedButtonBar().setBounds (getTabbedButtonBar().getBounds().withTrimmedLeft (10));
    }
};

/** The plugin's tabs, in order (F1 to F7). The app has Set, Show, Timeline, Lights, Mixer and Help (F1 to F6): Patch, Look,
    Calibrate and MIDI are the Lights tab's sections there (Look is called Layout), and asking for one of them opens
    the Lights tab on that section. */
enum EditorTab { tabShow, tabTimeline, tabPatch, tabLook, tabCalibrate, tabMidi, tabHelp, numEditorTabs };
/** The app's Lights tab, on the section it was left on (a getting-started step asks for it as 7, see SongPanel). */
constexpr int tabLights = numEditorTabs;
/** The app's Mixer tab (the place's X32 / XR18: the in-ear mixes and the main mix). */
constexpr int tabMixer = numEditorTabs + 1;

class LightsTab;

/** Everything inside the plugin window. Rebuilt from scratch when the theme changes, so every label,
    font and colour is set up again in the new theme. */
class EditorContent : public juce::Component,
                      public juce::DragAndDropContainer,
                      private juce::Timer,
                      private juce::ChangeListener
{
public:
    explicit EditorContent (HedronProcessor&);
    ~EditorContent() override;

    std::function<void (sl::ui::Theme)> onThemeChanged;
    /** The tab as an EditorTab; the app's own Set tab, in front of them, is -1, and its Lights tab says its section
        (tabPatch to tabMidi). */
    int currentTab() const
    {
        const int i = tabs.getCurrentTabIndex();
        const int t = juce::isPositiveAndBelow (i, (int) shownTabs.size()) ? shownTabs[(size_t) i] : (int) tabShow;
        return t == tabLights ? (int) tabPatch + lightsSection : t;
    }
    void setCurrentTab (int tab);
    sl::ui::CalibratePage& getCalibratePage() { return calibratePage; }
    sl::ui::PatchPage& getPatchPage() { return patchPage; }
    sl::ui::HelpPage& getHelpPage() { return helpPage; }
    void setStage (bool on) { showStage (on); }
    /** The Full button and F11 (the editor moves this into a window of its own over the whole screen). */
    std::function<void()> onToggleFullScreen;
    void setFullScreenState (bool on);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void refreshOutputControls();
    void refreshDeviceList();
    void outputChanged();
    void saveShow();
    void loadShow();
    void paintGlassBackground (juce::Graphics&);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    juce::SharedResourcePointer<sl::Updater> updater;
    juce::TextButton updateButton { "Update" };
    juce::TextButton stageButton { "Stage" };
    juce::TextButton fullButton { "Full" };
    bool fullScreen = false;
    std::unique_ptr<sl::ui::StageMode> stageMode;
    std::unique_ptr<juce::Component> appStage;   // the Hedron app's own Stage mode (AppHooks::createStage), in its place
    bool stageUp() const { return stageMode != nullptr || appStage != nullptr; }
    void showStage (bool on);
    void setHeaderForStage (bool reduced);        // the app's Stage mode: Master and BLACKOUT only
    void updateGlow (const sl::DmxFrame&);

    // Glass: the lights' colours glowing behind the window, smoothed so flashes pulse instead of flicker
    struct Glow { float x = 0.5f, y = 0.5f, level = 0.0f; juce::Colour colour; };
    std::vector<Glow> glows;
    juce::Image glowImage;      // rendered small, drawn stretched: soft and cheap
    int glowTick = 0;
    juce::Rectangle<int> glowStage;
    double glowTime = 0.0;

    HedronProcessor& lights;
    sl::ui::UiState state;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Label outLabel, statusLabel, bpmLabel, bpmSource, masterLabel;
    juce::ComboBox outputMode, device;
    juce::TextButton rescanButton { "SCAN" }, saveButton { "Save" }, loadButton { "Load" };
    juce::TextButton tapButton { "TAP" };
    sl::ui::FineSlider master;
    juce::TextButton blackout { "BLACKOUT" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> blackoutAttachment;

    // The app's header has what a player needs: the lights' state, Lights brightness, Blackout, Stage. The light
    // show's setup is the Lights tab: Patch, Layout, Calibrate and MIDI as its sections, and a strip with the
    // lights' output boxes, the tempo and Tap, and the light show's own file. (The plugin shows it all in its header
    // and tabs.)
    bool headerReduced = false;   // Stage mode is up, the header shows Master and Blackout only
    bool compactHeader() const;   // the app's header (the plugin's has the output boxes, Tap, Save and Load)
    void addTabs();
    std::vector<int> shownTabs;                 // the tabs on screen as EditorTab values, the app's Set tab as -1
    std::unique_ptr<LightsTab> lightsTab;       // the app only
    int lightsSection = 0;                      // the Lights tab's section: 0 Patch, 1 Layout, 2 Calibrate, 3 MIDI
    void showLightsSection (int section);
    /** The lights' state for the header: 0 off, 1 no device chosen, 2 the device isn't answering, 3 fine. */
    int lightsState() const;

    HedronTabs tabs;
    std::unique_ptr<juce::Component> setTab;   // the app only: the Set tab, first
    std::unique_ptr<juce::Component> mixerTab; // the app only: the Mixer tab, before Help
    int tabOffset = 0;                          // 1 with the Set tab
    /** The header's OUT choices: all of them in the plugin; in the app Off, MIDI device and Open DMX. */
    sl::OutputMode chosenMode() const;
    int modeIndex (sl::OutputMode) const;
    bool appPluginOut() const;                  // the app, and the show sends "MIDI out of plugin": the app picks its device
    sl::ui::ShowPage showPage;
    sl::ui::TimelinePage timelinePage;
    sl::ui::PatchPage patchPage;
    sl::ui::LookPage lookPage;
    sl::ui::MidiPage midiPage;
    sl::ui::CalibratePage calibratePage;
    sl::ui::HelpPage helpPage;
    sl::ui::CrtOverlay crt;

    std::unique_ptr<juce::FileChooser> chooser;
    sl::OutputMode shownMode = sl::OutputMode::Off;
    bool wasPlaying = false;            // REAPER was playing at the last tick
    double heardAt = 0.0, heardWhen = 0.0;   // REAPER's audible position then, and when (seconds)
    juce::String shownDevice;
    int regionsSeenAt = -1;          // REAPER's change count when the setlist last followed the regions
    double regionsCheckedAt = 0.0;
    void followRegions();
    bool updatingControls = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditorContent)
};

class HedronEditor : public juce::AudioProcessorEditor
{
public:
    explicit HedronEditor (HedronProcessor&);
    /** The Hedron app: Stage mode takes the whole screen by itself (as the Full button and F11 do), and gives it back. */
    void showFullScreen (bool on) { setFullScreen (on); }
    bool isFullScreen() const { return fullWindow != nullptr; }
    ~HedronEditor() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void build (int tab);
    /** Full screen: the content moves into a borderless window over the whole display Hedron is on, and back. */
    void setFullScreen (bool on);
    struct FullWindow : juce::DocumentWindow
    {
        FullWindow();
        void closeButtonPressed() override { if (onClose) onClose(); }
        std::function<void()> onClose;
    };
    std::unique_ptr<FullWindow> fullWindow;
    void runSnapshots (juce::File dir);

    HedronProcessor& lights;
    juce::SharedResourcePointer<sl::ui::SharedLookAndFeel> sharedLnf;   // first: everything below draws with it
    std::unique_ptr<EditorContent> content;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HedronEditor)
};
