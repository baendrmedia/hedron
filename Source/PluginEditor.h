#pragma once

#include "ShowPage.h"
#include "PatchPage.h"
#include "LookPage.h"
#include "MidiPage.h"
#include "CalibratePage.h"
#include "ThemePicker.h"
#include "HelpPage.h"
#include "TimelinePage.h"
#include "StageMode.h"
#include "FixtureLibrary.h"

/** The tabs. The app's one top bar: the tabs span the bar too (the pages start under it), and their buttons sit in
    barArea, between the logo and the bar's right-hand group, a little narrower than the look makes them on their own. */
class HedronTabs : public juce::TabbedComponent
{
public:
    HedronTabs() : juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop) {}
    /** Where the tab buttons go (in the tabs' own coordinates; its height is their depth). Empty: along the top. */
    juce::Rectangle<int> barArea;
    /** Taken off each tab's width in the one top bar (the look's own padding is roomy). */
    int trim = 0;
    /** How wide the tab buttons are together at this depth. */
    int tabsWidth (int depth)
    {
        int w = 0;
        for (int i = 0; i < getNumTabs(); ++i)
            if (auto* b = getTabbedButtonBar().getTabButton (i)) w += b->getBestTabLength (depth);
        return w;
    }
    void resized() override
    {
        juce::TabbedComponent::resized();
        if (! barArea.isEmpty())
            getTabbedButtonBar().setBounds (barArea);
    }

protected:
    juce::TabBarButton* createTabButton (const juce::String& name, int index) override
    {
        struct Tab : juce::TabBarButton
        {
            Tab (const juce::String& n, juce::TabbedButtonBar& b, HedronTabs& t) : juce::TabBarButton (n, b), tabs (t) {}
            int getBestTabLength (int depth) override { return juce::TabBarButton::getBestTabLength (depth) - tabs.trim; }
            HedronTabs& tabs;
        };
        juce::ignoreUnused (index);
        return new Tab (name, getTabbedButtonBar(), *this);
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
    /** The Full button and F11 (the editor moves this into a window of its own over the whole screen; the app's
        window goes full screen itself, AppHooks::toggleFullScreen). */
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
    void paintStatusDot (juce::Graphics&);
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    juce::SharedResourcePointer<sl::Updater> updater;
    juce::TextButton updateButton { "Update" };
    sl::ui::StageButton stageButton { "Stage" };        // drawn as an icon; its text is for scripts and screen readers
    sl::ui::ThemeButton themeButton { "Theme" };     // the other theme, one click
    sl::ui::FullScreenButton fullButton { "Full" };   // drawn as an icon; its text says Full / Back for scripts and screen readers
    bool fullScreen = false;
    bool windowFullScreen = false;   // the app's window is full screen (AppHooks::isFullScreen)
    std::unique_ptr<sl::ui::StageMode> stageMode;
    std::unique_ptr<juce::Component> appStage;   // the Hedron app's own Stage mode (AppHooks::createStage), in its place
    bool stageUp() const { return stageMode != nullptr || appStage != nullptr; }
    /** The CRT overlay belongs on screen: Terminal, the show's CRT tick on, no Stage mode up. */
    bool crtWanted() const;
    void showStage (bool on);
    void setHeaderForStage (bool reduced);        // the app's Stage mode: Master and BLACKOUT only


    HedronProcessor& lights;
    sl::ui::UiState state;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Label outLabel, statusLabel, bpmLabel, bpmSource, masterLabel;
    juce::ComboBox outputMode, device;
    juce::TextButton rescanButton { "SCAN" }, saveButton { "Save" }, loadButton { "Load" };
    juce::TextButton tapButton { "TAP" };
    sl::ui::FineSlider master;
    juce::TextButton blackout { "BLACKOUT" };
    juce::Label blackoutBanner;   // while BLACKOUT is on: across the lights' state, so nobody wonders why it's dark
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> blackoutAttachment;

    // The app's header has what a player needs: the lights' state, Lights brightness, Blackout, Stage. The light
    // show's setup is the Lights tab: Patch, Layout, Calibrate and MIDI as its sections, and a strip with the
    // lights' output boxes, the tempo and Tap, and the light show's own file. (The plugin shows it all in its header
    // and tabs.)
    bool headerReduced = false;   // Stage mode is up, the header shows Master and Blackout only
    bool compactHeader() const;   // the app's header (the plugin's has the output boxes, Tap, Save and Load)
    /** The app: one bar along the top, the logo and the tabs on the left, the lights (their state and brightness),
        GIG CHECK, Stage, BLACKOUT on its own and Full on the right. The plugin keeps its header over a tab row: it has
        the lights' output boxes, the tempo, Tap and the show file in it, which the app has on its Lights tab. */
    static constexpr int barHeight = 44;
    void layoutOneBar (juce::Rectangle<int> bar);
    bool logoWords = true;                      // the one bar: HEDRON next to the gem (not when the window is narrow)
    juce::Component::SafePointer<juce::Component> sheetOver;  // a sheet of the Set tab over another tab (AppHooks::showOver)
    void placeSheetOver();
    juce::Component::SafePointer<juce::Component> gigCheck;   // the Set tab's GIG CHECK button, in the bar
    juce::Rectangle<int> lightsArea;            // the lights' state and brightness in the header (BLACKOUT's banner goes over it)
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
    /** The window in this theme from now on (kept on this computer): everything in it is made again. */
    void setTheme (sl::ui::Theme);
    /** The app's first start: which look? (ThemePicker) */
    void showThemePicker();
    bool themePickerShown() const { return themePicker != nullptr; }
    /** The Hedron app's View menu: a key as the editor hears it (F12: Stage mode, F11: full screen). */
    bool pressKey (const juce::KeyPress& k) { return content != nullptr && content->keyPressed (k); }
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
    std::unique_ptr<sl::ui::ThemePicker> themePicker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HedronEditor)
};
