#include "FilePick.h"
#include "PluginEditor.h"
#include "HostText.h"
#include "NetDmx.h"
#include "KeyText.h"

#if JUCE_MAC
 #include <objc/message.h>
 #include <objc/runtime.h>
#elif JUCE_WINDOWS
 #include <windows.h>
#endif

namespace
{
    /** Hides or shows the host's window the editor sits in (REAPER's FX window), so Hedron's full screen window isn't
        under it: REAPER keeps its plugin windows floating above everything else. */
    void setHostWindowShown (juce::Component& editor, bool shown)
    {
        auto* peer = editor.getPeer();
        if (peer == nullptr) return;
       #if JUCE_MAC
        auto send = [] (id target, const char* selector) { return ((id (*) (id, SEL)) objc_msgSend) (target, sel_registerName (selector)); };
        id view = (id) peer->getNativeHandle();
        if (view == nullptr) return;
        id window = send (view, "window");
        if (window == nullptr) return;
        ((void (*) (id, SEL, id)) objc_msgSend) (window, sel_registerName (shown ? "orderFront:" : "orderOut:"), nullptr);
       #elif JUCE_WINDOWS
        if (auto hwnd = (HWND) peer->getNativeHandle())
            if (auto root = GetAncestor (hwnd, GA_ROOT))
                ShowWindow (root, shown ? SW_SHOWNA : SW_HIDE);
       #else
        juce::ignoreUnused (shown);
       #endif
    }
}
#include <cstdio>

using namespace sl;
using namespace sl::ui;

HedronEditor::HedronEditor (HedronProcessor& p) : AudioProcessorEditor (&p), lights (p)
{
    setLookAndFeel (&sharedLnf->lnf);
    build (lights.appHooks != nullptr ? -1 : 0);   // the app opens on its Set tab
    setResizable (true, true);
    setResizeLimits (1180, 660, 2600, 1600);
    setSize (1320, 800);

    // developer aid: HEDRON_SNAPSHOTS=<folder> [HEDRON_SNAPSHOT_SHOW=<show>] renders the tabs in both themes to PNGs and quits
    const auto snapDir = juce::SystemStats::getEnvironmentVariable ("HEDRON_SNAPSHOTS", {});
    if (snapDir.isNotEmpty())
    {
        juce::Component::SafePointer<HedronEditor> safe (this);
        juce::MessageManager::callAsync ([safe, snapDir] { if (safe != nullptr) safe->runSnapshots (juce::File (snapDir)); });
    }
}

void HedronEditor::runSnapshots (juce::File dir)
{
    dir.createDirectory();
    const auto showPath = juce::SystemStats::getEnvironmentVariable ("HEDRON_SNAPSHOT_SHOW", {});
    juce::String err;
    if (showPath.isNotEmpty()) lights.loadShowFile (juce::File (showPath), err);

    // HEDRON_SNAPSHOT_TEST=0,1: those lights lit white (the light test), a moment to draw, then the Show and Look tabs
    // in both themes as lit-*.png, and quit (to look at how lights are drawn)
    const auto testList = juce::SystemStats::getEnvironmentVariable ("HEDRON_SNAPSHOT_TEST", {});
    if (testList.isNotEmpty())
    {
        std::vector<int> fixtures;
        for (const auto& t : juce::StringArray::fromTokens (testList, ",", {})) fixtures.push_back (t.getIntValue());
        lights.setTest (fixtures, HedronProcessor::TestMode::White);
        juce::Component::SafePointer<HedronEditor> safe (this);
        juce::Timer::callAfterDelay (1500, [safe, dir]
        {
            if (safe == nullptr) return;
            // a tab, a moment for the editor's timer to hand it frames, then its picture
            auto capture = [safe, dir] (int tab, const juce::String& name, std::function<void()> next)
            {
                safe->content->setCurrentTab (tab);
                juce::Timer::callAfterDelay (500, [safe, dir, name, next]
                {
                    if (safe == nullptr) return;
                    auto img = safe->content->createComponentSnapshot (safe->content->getLocalBounds(), true, 1.0f);
                    juce::FileOutputStream out (dir.getChildFile (name + ".png"));
                    out.setPosition (0); out.truncate();
                    juce::PNGImageFormat().writeImageToStream (img, out);
                    next();
                });
            };
            capture (tabShow, "lit-show", [safe, capture]
            {
                if (safe == nullptr) return;
                capture (tabLook, "lit-look", [] { juce::JUCEApplicationBase::quit(); });
            });
        });
        return;
    }

    const auto before = themeRef();
    auto shot = [this, &dir] (const juce::String& name)
    {
        content->resized();
        auto img = content->createComponentSnapshot (content->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out (dir.getChildFile (name + ".png"));
        out.setPosition (0); out.truncate();
        juce::PNGImageFormat().writeImageToStream (img, out);
    };
    for (auto t : { Theme::Terminal, Theme::Plain })
    {
        applyTheme (t);
        sharedLnf->lnf.applyColours();
        build (0);
        const juce::String prefix = t == Theme::Plain ? "plain-" : "terminal-";
        const char* names[] = { "1-show", "2-timeline", "3-patch", "4-look", "5-calibrate", "6-midi", "7-help" };
        static_assert (std::size (names) == numEditorTabs);
        for (int tab = 0; tab < numEditorTabs; ++tab)
        {
            content->setCurrentTab (tab);
            shot (prefix + names[tab]);
        }
        content->setCurrentTab (tabCalibrate);
        auto heads = content->getCalibratePage().movingHeads();
        if (! heads.empty())
        {
            content->getCalibratePage().startAlign (heads.front());
            shot (prefix + "5-align-step1");
            content->getCalibratePage().setStep (3);
            shot (prefix + "5-align-step3");
            content->getCalibratePage().setStep (0);
        }
        // the library, factory and My looks
        content->setCurrentTab (tabShow);
        std::function<juce::TextButton* (juce::Component&, const juce::String&)> findButton = [&findButton] (juce::Component& c, const juce::String& text) -> juce::TextButton*
        {
            for (auto* ch : c.getChildren())
            {
                if (auto* b = dynamic_cast<juce::TextButton*> (ch); b != nullptr && b->getButtonText() == text) return b;
                if (auto* found = findButton (*ch, text)) return found;
            }
            return nullptr;
        };
        if (auto* lib = findButton (*content, "Library"))
        {
            lib->setToggleState (true, juce::dontSendNotification);
            if (lib->onClick) lib->onClick();
            shot (prefix + "1-show-library");
            if (auto* mine = findButton (*content, "My looks"); mine != nullptr && mine->onClick)
            {
                mine->onClick();
                mine->onClick();   // the library first follows the playing look once
                shot (prefix + "1-show-mylooks");
            }
        }
        content->setStage (true);
        {
            // part steps in stage mode: from the first part forward, past the end it stays on the last
            lights.goToPart (0, 0);
            juce::String trace;
            for (int i = 0; i < 30; ++i) { lights.stepPart (+1); if (i < 3 || i > 26) trace << lights.getCurrentPart() << " "; }
            lights.stepPart (-1);
            trace << "back " << lights.getCurrentPart();
            std::fprintf (stderr, "stage part steps: %s\n", trace.toRawUTF8());
            lights.goToPart (0, 3);
        }
        shot (prefix + "7-stage");
        content->setStage (false);
        lights.setStageRecording (true);
        content->setStage (true);
        shot (prefix + "7-stage-record");
        content->setStage (false);
        lights.setStageRecording (false);
        content->setCurrentTab (tabHelp);
        content->getHelpPage().show ("playing-a-show-from-reaper");
        shot (prefix + "7-help-midi-table");
        content->setCurrentTab (tabPatch);
        content->getPatchPage().selectFixtureForTest (7);
        shot (prefix + "3-patch-selected");
        content->getPatchPage().newBlankType();
        shot (prefix + "3-patch-newtype");
    }
    // stage commands go out as OSC (checked with a listener on the port)
    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_OSC_TEST", {}).isNotEmpty())
    {
        // never REAPER's port: a real REAPER may be listening there
        const int testPort = juce::SystemStats::getEnvironmentVariable ("HEDRON_OSC_TEST", {}).getIntValue();
        lights.editShow ([testPort] (Show& s) { s.midiIn.oscPort = testPort > 1024 && testPort != 8000 ? testPort : 9100; });
        lights.stageGoToSong (2);
        lights.stage (HedronProcessor::StageCommand::Play);
        lights.stage (HedronProcessor::StageCommand::Stop);
        lights.setStageRecording (true);
        lights.stage (HedronProcessor::StageCommand::Play);
        lights.setStageRecording (false);
        // a part step sends REAPER to where the part starts
        lights.editShow ([] (Show& s) { for (size_t i = 0; i < s.songs[0].parts.size(); ++i) s.songs[0].parts[i].seconds = 10.0 * (double) i; });
        lights.goToPart (0, 2);
        lights.stageStepPart (+1);
    }

    // last: the fixture library: search, pick the first light, wait for the network
    {
        auto* lib = new FixtureLibrary();
        lib->setSize (900, 600);
        lib->setName ("snapshot library");
        juce::Timer::callAfterDelay (8000, [lib, dir, before]
        {
            lib->setSearchForTest ("betopper moving");
            juce::Timer::callAfterDelay (5000, [lib, dir, before]
            {
                auto img3 = lib->createComponentSnapshot (lib->getLocalBounds(), true, 1.0f);
                juce::FileOutputStream o3 (dir.getChildFile ("library-browser.png"));
                o3.setPosition (0); o3.truncate();
                juce::PNGImageFormat().writeImageToStream (img3, o3);
                delete lib;
                applyTheme (before);
                juce::JUCEApplicationBase::quit();
            });
        });
    }
}

HedronEditor::~HedronEditor()
{
    if (fullWindow != nullptr) { fullWindow->clearContentComponent(); fullWindow = nullptr; }
    content = nullptr;
    setLookAndFeel (nullptr);
}

void HedronEditor::build (int tab)
{
    content = nullptr;   // the old one first: going, it takes its hooks out of the app (the gig check, Setup, the file menu)
    content = std::make_unique<EditorContent> (lights);
    content->setCurrentTab (tab);
    content->onThemeChanged = [this] (Theme t)
    {
        // rebuild after this click has finished: the button that was clicked is inside the content
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HedronEditor> (this), t] { if (safe != nullptr) safe->setTheme (t); });
    };
    content->onToggleFullScreen = [this]
    {
        juce::Component::SafePointer<HedronEditor> safe (this);
        juce::MessageManager::callAsync ([safe]
        {
            if (safe == nullptr) return;
            // The app on the Mac: the window's own full screen (as its green button; AppHooks::toggleFullScreen, set
            // there only). Windows and the plugin: the editor's window over the screen, as before; so is the one
            // Stage mode made, which this leaves.
            auto* hooks = safe->lights.appHooks;
            if (safe->fullWindow == nullptr && hooks != nullptr && hooks->toggleFullScreen) { hooks->toggleFullScreen(); return; }
            safe->setFullScreen (safe->fullWindow == nullptr);
        });
    };
    addAndMakeVisible (*content);
    content->setBounds (getLocalBounds());
    content->grabKeyboardFocus();
}

void HedronEditor::setTheme (Theme t)
{
    saveTheme (t);
    if (t == themeRef() || content == nullptr) return;
    const bool wasFull = fullWindow != nullptr;
    setFullScreen (false);
    const int tab = content->currentTab();
    applyTheme (t);
    sharedLnf->lnf.applyColours();
    build (tab);
    resized();
    if (wasFull) setFullScreen (true);
    if (themePicker != nullptr)
    {
        themePicker->toFront (true);   // (its Start button stays in front of the new content)
        themePicker->themeChanged();
    }
    repaint();
}

void HedronEditor::showThemePicker()
{
    if (themePicker != nullptr || fullWindow != nullptr) return;
    themePicker = std::make_unique<ThemePicker>();
    themePicker->onPick = [this] (Theme t)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HedronEditor> (this), t] { if (safe != nullptr) safe->setTheme (t); });
    };
    themePicker->onDone = [this]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HedronEditor> (this)]
        {
            if (safe == nullptr || safe->themePicker == nullptr) return;
            saveTheme (themeRef());   // picked: not asked again
            safe->themePicker = nullptr;
            if (safe->content != nullptr) safe->content->grabKeyboardFocus();
        });
    };
    addAndMakeVisible (*themePicker);
    themePicker->setBounds (getLocalBounds());
    themePicker->enterModalState (true);   // (the menus and the bar along the bottom wait too)
}

HedronEditor::FullWindow::FullWindow() : juce::DocumentWindow ("Hedron", colours::bg, 0)
{
    setUsingNativeTitleBar (false);
    setTitleBarHeight (0);
    setDropShadowEnabled (false);
    setResizable (false, false);
}

void HedronEditor::setFullScreen (bool on)
{
    if (content == nullptr || on == (fullWindow != nullptr)) return;
    if (on)
    {
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* display = displays.getDisplayForRect (getScreenBounds());
        if (display == nullptr) display = displays.getPrimaryDisplay();
        if (display == nullptr) return;
        removeChildComponent (content.get());
        fullWindow = std::make_unique<FullWindow>();
        fullWindow->setLookAndFeel (&sharedLnf->lnf);
        fullWindow->setContentNonOwned (content.get(), false);
        fullWindow->onClose = [this] { setFullScreen (false); };
        // not always on top: REAPER's own dialogs ("Save project?") have to be able to come up over it
        // the screen without the menu bar and the Dock (or the taskbar): all of Hedron fits
        fullWindow->setBounds (display->userArea);
        fullWindow->setVisible (true);
        fullWindow->toFront (true);
        setHostWindowShown (*this, false);   // REAPER's FX window would float over it
        content->setFullScreenState (true);
        content->grabKeyboardFocus();
    }
    else
    {
        setHostWindowShown (*this, true);
        content->setFullScreenState (false);
        fullWindow->clearContentComponent();
        fullWindow->setLookAndFeel (nullptr);
        fullWindow = nullptr;
        addAndMakeVisible (*content);
        content->setBounds (getLocalBounds());
        content->grabKeyboardFocus();
    }
    repaint();
}

void HedronEditor::resized()
{
    if (content != nullptr && fullWindow == nullptr) content->setBounds (getLocalBounds());
    if (themePicker != nullptr) themePicker->setBounds (getLocalBounds());
}

void HedronEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    if (fullWindow == nullptr) return;
    // the content is in the full screen window: say where it went
    g.setColour (colours::text);
    g.setFont (fonts::mono (20.0f));
    g.drawText ("Hedron is full screen", getLocalBounds().withSizeKeepingCentre (600, 30).translated (0, -20), juce::Justification::centred);
    g.setColour (colours::dim);
    g.setFont (fonts::mono (14.0f));
    g.drawText ("Click here to bring it back (or press Esc or F11 there, or its Full button).",
                getLocalBounds().withSizeKeepingCentre (700, 24).translated (0, 16), juce::Justification::centred);
}

void HedronEditor::mouseUp (const juce::MouseEvent&)
{
    if (fullWindow != nullptr) setFullScreen (false);
}

//==============================================================================
/** The app's Lights tab: the light show's setup in one place. One row on top: the section switch (Patch, Layout,
    Calibrate, MIDI) on the left, and on the right a strip with what the plugin has in its header: the lights' output
    (mode, device, SCAN), the tempo and Tap, and the light show alone as a file (Save..., Load...). The section's page
    fills the rest. */
class LightsTab : public juce::Component, private juce::Timer
{
public:
    static constexpr int rowHeight = 50;

    explicit LightsTab (HedronProcessor& p) : lights (p)
    {
        styleSectionLabel (outCaption, "Out");
        outCaption.setTooltip ("Lights out: how Hedron reaches the lights (a DoReMiDi box over MIDI, or an Open DMX cable), "
                               "and which device. SCAN looks for devices again.");
        styleSectionLabel (fileCaption, "Light show file");
        fileCaption.setTooltip ("The light show alone (looks, pads, parts, rig) as a .hedron file: to another set, or into the "
                                "plugin in REAPER. The set itself is saved with File > Save.");
        for (auto* l : { &outCaption, &fileCaption })
        {
            l->setJustificationType (juce::Justification::centredRight);
            l->setMinimumHorizontalScale (0.8f);
            addAndMakeVisible (*l);
        }
        tempo.setFont (fonts::mono (16.0f));
        tempo.setMinimumHorizontalScale (0.75f);
        tempo.setJustificationType (juce::Justification::centredRight);
        tempo.setTitle ("Lights tempo");
        tempo.setTooltip ("The lights' tempo. (set): they follow the set's tempo. (tapped): your tapped or typed tempo; "
                          "back to the set's in the MIDI section (Tempo: Follow the set).");
        addAndMakeVisible (tempo);

        const char* names[] = { "Patch", "Layout", "Calibrate", "MIDI" };   // (Layout: the plugin's Look tab)
        const char* about[] = { "Your lights: which ones, their types and DMX addresses.",
                                "Where each light sits in the stage view and how it's drawn: beams, haze, the drum kit, the theme.",
                                "Line the real lights up: moving heads' aim, timing, colour balance, a test.",
                                "MIDI in that plays the lights, MIDI out to the DoReMiDi box, the mapping sheet." };
        for (int i = 0; i < 4; ++i)
        {
            auto* b = sections.add (new juce::TextButton (names[i]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (0x11c7);
            b->setMouseClickGrabsKeyboardFocus (false);
            b->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 3 ? juce::Button::ConnectedOnRight : 0));
            b->setTooltip (about[i]);
            b->onClick = [this, i] { if (sections[i]->getToggleState() && onSection) onSection (i); };
            addAndMakeVisible (b);
        }
        startTimerHz (5);
        timerCallback();
    }

    /** A section button was clicked. */
    std::function<void (int)> onSection;

    void setStrip (juce::Component& mode, juce::Component& device, juce::Component& scan, juce::Component& tapButton,
                   juce::Component& save, juce::Component& load)
    {
        outBoxes = { &mode, &device, &scan };
        tap = &tapButton;
        saveB = &save;
        loadB = &load;
        for (auto* c : { &mode, &device, &scan, tap, saveB, loadB }) addAndMakeVisible (*c);
    }

    void setPages (std::array<juce::Component*, 4> p)
    {
        pages = p;
        for (auto* c : pages) addChildComponent (*c);
    }

    void showSection (int i)
    {
        for (int k = 0; k < 4; ++k)
        {
            pages[(size_t) k]->setVisible (k == i);
            sections[k]->setToggleState (k == i, juce::dontSendNotification);
        }
        resized();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::panel);
        g.fillRect (stripArea);
        g.setColour (colours::outline);
        g.drawRect (stripArea, 1);
        // thin lines between the strip's three groups
        g.setColour (colours::divider);
        for (int x : separators) g.fillRect (x, stripArea.getY() + 8, 1, stripArea.getHeight() - 16);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto row = r.removeFromTop (rowHeight).reduced (14, 6);
        const int widths[] = { 82, 108, 104, 70 };
        for (int i = 0; i < 4; ++i) sections[i]->setBounds (row.removeFromLeft (widths[i]).reduced (0, 2));
        row.removeFromLeft (14);
        stripArea = row;
        separators.clear();
        if (outBoxes.size() == 3 && tap != nullptr)
        {
            auto strip = row.reduced (10, 0);
            auto mid = [] (juce::Rectangle<int> a, int h) { return a.withSizeKeepingCentre (a.getWidth(), h); };
            // fixed: the caption, the mode box, SCAN, the tempo, Tap and the file's buttons; the device's name gets the rest
            const int captionW = 30, modeW = 172, scanW = 56, tempoW = 104, tapW = 52, fileW = 128, buttonW = 66;
            const int fixed = captionW + 8 + modeW + 6 + 6 + scanW + 8 + 8 + tempoW + 6 + tapW + 8 + 8 + fileW + 8 + buttonW + 6 + buttonW;
            const int deviceW = juce::jlimit (110, 320, strip.getWidth() - fixed);
            outCaption.setBounds (mid (strip.removeFromLeft (captionW), 20));
            strip.removeFromLeft (8);
            outBoxes[0]->setBounds (mid (strip.removeFromLeft (modeW), 28));
            strip.removeFromLeft (6);
            outBoxes[1]->setBounds (mid (strip.removeFromLeft (deviceW), 28));
            strip.removeFromLeft (6);
            outBoxes[2]->setBounds (mid (strip.removeFromLeft (scanW), 28));
            strip.removeFromLeft (8);
            separators.push_back (strip.getX());
            // the light show's own file at the right end
            loadB->setBounds (mid (strip.removeFromRight (buttonW), 28));
            strip.removeFromRight (6);
            saveB->setBounds (mid (strip.removeFromRight (buttonW), 28));
            strip.removeFromRight (8);
            fileCaption.setBounds (mid (strip.removeFromRight (fileW), 20));
            strip.removeFromRight (8);
            separators.push_back (strip.getRight());
            // the tempo and Tap in between
            strip.removeFromRight (8);
            tap->setBounds (mid (strip.removeFromRight (tapW), 28));
            strip.removeFromRight (6);
            strip.removeFromLeft (8);
            tempo.setBounds (mid (strip, 24));
        }
        for (auto* c : pages) if (c != nullptr) c->setBounds (r);
    }

private:
    void timerCallback() override
    {
        const bool host = lights.isUsingHostTempo();
        tempo.setText (juce::String (lights.getEngine().getBpm(), 1) + (host ? " (set)" : " (tapped)"), juce::dontSendNotification);
        tempo.setColour (juce::Label::textColourId, host ? colours::text : colours::hot);
    }

    HedronProcessor& lights;
    juce::Label outCaption, fileCaption, tempo;
    std::vector<juce::Component*> outBoxes;
    juce::Component* tap = nullptr;
    juce::Component* saveB = nullptr;
    juce::Component* loadB = nullptr;
    juce::OwnedArray<juce::TextButton> sections;
    std::array<juce::Component*, 4> pages {};
    std::vector<int> separators;
    juce::Rectangle<int> stripArea;
};

//==============================================================================
EditorContent::EditorContent (HedronProcessor& p)
    : lights (p),
      showPage (p, state), timelinePage (p, state), patchPage (p, state), lookPage (p, state), midiPage (p), calibratePage (p, state)
{
    lookPage.onThemeChanged = [this] (Theme t) { if (onThemeChanged) onThemeChanged (t); };
    helpPage.onThemeChanged = lookPage.onThemeChanged;
    if (auto* hooks = lights.appHooks) helpPage.setUiSizes (hooks->uiSize, hooks->stepUiSize);
    if (lights.appHooks != nullptr && lights.appHooks->createSetTab)
    {
        setTab.reset (lights.appHooks->createSetTab (lights));
        tabOffset = setTab != nullptr ? 1 : 0;
    }
    if (lights.appHooks != nullptr && lights.appHooks->createMixerTab)
        mixerTab.reset (lights.appHooks->createMixerTab (lights));
    auto openHelp = [this] (const juce::String& section) { setCurrentTab (tabHelp); helpPage.show (section); };
    calibratePage.onHelp = openHelp;
    patchPage.onHelp = openHelp;
    showPage.onGoToTab = [this] (int tab) { setCurrentTab (tab); };
    timelinePage.onShowMe = [this] { setCurrentTab (tabTimeline); };

    outLabel.setText ("OUT:", juce::dontSendNotification);
    outLabel.setFont (fonts::mono (15.0f));
    addAndMakeVisible (outLabel);

    if (lights.appHooks != nullptr)
        outputMode.addItemList ({ "Lights off", "DoReMiDi box (MIDI)", allOutputModeNames()[(int) OutputMode::OpenDmx],
                                  allOutputModeNames()[(int) OutputMode::ArtNet], allOutputModeNames()[(int) OutputMode::Sacn],
                                  allOutputModeNames()[(int) OutputMode::UsbPro] }, 1);   // the app sends the MIDI itself
    else
        outputMode.addItemList (allOutputModeNames(), 1);
    outputMode.onChange = [this] { if (! updatingControls) { refreshDeviceList(); outputChanged(); } };
    outputMode.setTitle ("Lights output");
    addAndMakeVisible (outputMode);

    device.setTextWhenNothingSelected ("(no device)");
    device.setTitle ("Lights output device");
    device.setTextWhenNoChoicesAvailable ("(no devices found)");
    device.onChange = [this] { if (! updatingControls) outputChanged(); };
    addAndMakeVisible (device);

    rescanButton.onClick = [this] { refreshDeviceList(); outputChanged(); };
    addAndMakeVisible (rescanButton);

    statusLabel.setFont (fonts::mono (14.0f));
    statusLabel.setColour (juce::Label::textColourId, colours::dim);
    statusLabel.setMinimumHorizontalScale (0.7f);
    statusLabel.addMouseListener (this, false);
    statusLabel.setTitle ("Lights state");
    addAndMakeVisible (statusLabel);

    bpmLabel.setFont (fonts::display (36.0f));
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    bpmLabel.setColour (juce::Label::textColourId, colours::text);
    bpmLabel.setTooltip (runningAsApp() ? "SET = following the set's tempo. TAP = your tapped (or typed) tempo; switch back on the MIDI tab."
                                        : "HOST = following the DAW's tempo. TAP = your tapped (or typed) tempo; switch back on the MIDI tab.");
    addAndMakeVisible (bpmLabel);
    bpmSource.setFont (fonts::mono (13.0f));
    bpmSource.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (bpmSource);

    tapButton.setTooltip ("Tap along on the beat (at least twice). Switches to the tapped tempo and lines the effects up with your taps.");
    tapButton.setTriggeredOnMouseDown (true);   // tap on press, not release, for timing
    tapButton.setColour (juce::TextButton::buttonColourId, colours::accent);
    tapButton.setColour (juce::TextButton::textColourOffId, colours::ink);
    tapButton.onClick = [this] { lights.tap(); };
    addAndMakeVisible (tapButton);

    // (in the app it's named for what it does: next to a set's sound, "Master" reads as the volume)
    styleSectionLabel (masterLabel, runningAsApp() ? "Lights brightness" : "Master");
    masterLabel.setMinimumHorizontalScale (0.8f);
    if (runningAsApp())
    {
        masterLabel.setTooltip ("How bright the lights are, all of them together. It doesn't change the sound: the sound's volume is in the Outputs panel on the Set tab.");
        master.setTooltip (masterLabel.getTooltip());
        master.setTitle ("Lights brightness");
    }
    addAndMakeVisible (masterLabel);
    master.setSliderStyle (juce::Slider::LinearBar);
    master.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (master);
    masterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.params, HedronProcessor::paramMaster, master);

    blackout.setClickingTogglesState (true);
    blackout.setColour (juce::TextButton::buttonOnColourId, colours::bad);
    blackout.setColour (juce::TextButton::textColourOffId, colours::bad);
    addAndMakeVisible (blackout);
    blackoutAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.params, HedronProcessor::paramBlackout, blackout);
    blackoutBanner.setText ("BLACKOUT: lights dark", juce::dontSendNotification);
    blackoutBanner.setTitle ("Blackout is on");
    blackoutBanner.setFont (fonts::mono (14.0f));
    blackoutBanner.setJustificationType (juce::Justification::centred);
    blackoutBanner.setMinimumHorizontalScale (0.7f);
    blackoutBanner.setColour (juce::Label::textColourId, colours::ink);
    blackoutBanner.setColour (juce::Label::backgroundColourId, colours::bad);
    blackoutBanner.setInterceptsMouseClicks (false, false);
    addChildComponent (blackoutBanner);

    saveButton.onClick = [this] { saveShow(); };
    loadButton.onClick = [this] { loadShow(); };
    if (runningAsApp())
    {
        // in the app the set (Set tab, File menu) is what you save; these move the light show alone, to and from a .hedron
        saveButton.setButtonText ("Save...");
        loadButton.setButtonText ("Load...");
        saveButton.setTooltip ("The light show alone (looks, pads, parts, rig) as a .hedron file. The set is saved with File > Save. Also: File > Light show alone > Export...");
        loadButton.setTooltip ("A light show from a .hedron file into this set (looks, pads, parts, rig). Also: File > Light show alone > Import...");
        saveButton.setTitle ("Save the light show");
        loadButton.setTitle ("Load a light show");
        tapButton.setButtonText ("Tap");
        if (auto* hooks = lights.appHooks)
        {
            hooks->exportLightShow = [this] { saveShow(); };
            hooks->showOver = [this] (juce::Component& sheet)
            {
                sheetOver = &sheet;
                addAndMakeVisible (sheet);
                sheet.toBehind (&crt);          // (under the monitor glass, as the tabs are)
                placeSheetOver();
            };
            hooks->importLightShow = [this] { loadShow(); };
        }
    }
    addAndMakeVisible (saveButton);
    addAndMakeVisible (loadButton);

    tabs.setTabBarDepth (compactHeader() ? barHeight : 38);
    tabs.setIndent (compactHeader() ? 0 : 14);
    if (compactHeader())
    {
        // the one bar: the tabs span it (their buttons between the logo and the right-hand group), the pages start under it
        tabs.trim = 14;
        tabs.setColour (juce::TabbedComponent::backgroundColourId, juce::Colours::transparentBlack);
    }
    if (runningAsApp())
    {
        // the app: the setup pages are the Lights tab's sections, the output boxes, Tap, Save and Load its strip
        lightsTab = std::make_unique<LightsTab> (p);
        lightsTab->setStrip (outputMode, device, rescanButton, tapButton, saveButton, loadButton);
        lightsTab->setPages ({ &patchPage, &lookPage, &calibratePage, &midiPage });
        lightsTab->onSection = [this] (int i) { showLightsSection (i); };
        lightsSection = juce::jlimit (0, 3, uiSettings().getIntValue ("lightsSection", 0));
        lightsTab->showSection (lightsSection);
    }
    addTabs();
    tabs.setCurrentTabIndex (0);
    addAndMakeVisible (tabs);
    if (compactHeader())
    {
        tabs.toBack();   // under the bar's buttons, which sit over its top row
        outLabel.setVisible (false);   // (the state says "Lights" itself)
        // the Set tab's GIG CHECK goes in the bar, on every tab (a click shows the check over the tab that's up)
        if (setTab != nullptr)
            if (auto* gig = setTab->findChildWithID ("gigCheck"))
            {
                gigCheck = gig;
                addAndMakeVisible (*gig);
            }
    }
    // the manual starts with the app (its quick start); the plugin opens it at its own chapter
    if (! runningAsApp()) helpPage.startAt = "10-using-hedron-inside-reaper";

    addAndMakeVisible (crt);   // last: the monitor glass sits over everything
    crt.setVisible (crtWanted());
    setWantsKeyboardFocus (true);

    // (the app: the window's own full screen, as the Mac's green button; F11 everywhere, Ctrl+Cmd+F on the Mac too)
    fullButton.setTooltip (runningAsApp() ? "Full screen: Hedron over the whole screen (" + juce::String (keys::mac ? "F11 or " + keys::fullScreen() : "F11")
                                              + "). Esc, the same key or this button again brings it back."
                                          : "Full screen: Hedron over the whole screen (F11). Esc, F11 or this button again brings it back. "
                                            "While it's full screen, Space still plays and stops REAPER, Cmd/Ctrl+Z undoes and Cmd/Ctrl+S saves the project.");
    fullButton.setClickingTogglesState (false);
    fullButton.onClick = [this] { if (onToggleFullScreen) onToggleFullScreen(); };
    addAndMakeVisible (fullButton);
    fullButton.toBehind (&crt);   // under the monitor glass like everything else
    themeButton.setButtonText ("Theme: " + themeName (themeRef()));
    themeButton.setTitle ("Theme");
    themeButton.setTooltip ("The look: " + themeName (themeRef()) + " now. Click for " + themeName (otherTheme())
                            + (isPlain() ? " (amber on black, like an old screen)." : " (clear letters on dark grey, no effects: easier to read)."));
    themeButton.setMouseClickGrabsKeyboardFocus (false);
    themeButton.onClick = [this] { if (onThemeChanged) onThemeChanged (otherTheme()); };
    addAndMakeVisible (themeButton);
    themeButton.toBehind (&crt);
    stageButton.setTooltip (runningAsApp() ? "Stage mode: a few big buttons to play the set. F12 or " + keys::stage() + "."
                                           : "Stage mode: a few big buttons to play the set (REAPER plays, Hedron drives it). F12.");
    stageButton.onClick = [this] { showStage (! stageUp()); };
    addAndMakeVisible (stageButton);

    updateButton.setTooltip ("A new version of Hedron is out: open Help to get it.");
    updateButton.setColour (juce::TextButton::buttonColourId, colours::hot);
    updateButton.setColour (juce::TextButton::textColourOffId, colours::ink);
    updateButton.onClick = [this] { setCurrentTab (tabHelp); };
    addChildComponent (updateButton);
    updater->addChangeListener (this);
    updater->check (true);   // quietly, once per session
    updateButton.setVisible (updater->updateAvailable());

    refreshOutputControls();
    startTimerHz (30);
}

void EditorContent::addTabs()
{
    const auto pageBg = colours::bg;
    int key = 0;
    auto addTab = [&] (int tab, const juce::String& name, juce::Component& page)
    {
        // The app's tabs have Cmd+1..6 (Ctrl+1..6) next to F1..F6: a Mac laptop's F keys are its brightness and volume
        // unless fn is held, so on the Mac the tab says its Cmd key ("⌘1 SET"); on Windows it stays "F1 SET". Every
        // tab button keeps "F1 SET" as its title (what a screen reader says, and what the click-through scripts find
        // it by on both).
        const auto fkey = "F" + juce::String (++key);
        const bool app = lights.appHooks != nullptr;
        tabs.addTab ((app && keys::mac ? keys::tab (key) : fkey) + " " + name, pageBg, &page, false);
        if (auto* button = tabs.getTabbedButtonBar().getTabButton (tabs.getNumTabs() - 1))
        {
            button->setTitle (fkey + " " + name);
            if (app) button->setTooltip (fkey + " or " + keys::tab (key) + ": the " + name.substring (0, 1) + name.substring (1).toLowerCase() + " tab.");
        }
        shownTabs.push_back (tab);
    };
    if (setTab != nullptr) addTab (-1, "SET", *setTab);
    addTab (tabShow, "SHOW", showPage);
    addTab (tabTimeline, "TIMELINE", timelinePage);
    if (lightsTab != nullptr)
        addTab (tabLights, "LIGHTS", *lightsTab);
    else
    {
        addTab (tabPatch, "PATCH", patchPage);
        addTab (tabLook, "LOOK", lookPage);
        addTab (tabCalibrate, "CALIBRATE", calibratePage);
        addTab (tabMidi, "MIDI", midiPage);
    }
    if (mixerTab != nullptr) addTab (tabMixer, "MIXER", *mixerTab);
    addTab (tabHelp, "HELP", helpPage);
}

void EditorContent::setCurrentTab (int tab)
{
    if (lightsTab != nullptr && tab >= (int) tabPatch && tab <= (int) tabMidi)
    {
        // the app: a setup page (Getting started > Your lights, a Help button) is the Lights tab on that section
        showLightsSection (tab - (int) tabPatch);
        tab = tabLights;
    }
    const auto at = std::find (shownTabs.begin(), shownTabs.end(), tab);
    tabs.setCurrentTabIndex (at != shownTabs.end() ? (int) (at - shownTabs.begin()) : 0);
}

void EditorContent::showLightsSection (int section)
{
    if (lightsTab == nullptr) return;
    lightsSection = juce::jlimit (0, 3, section);
    lightsTab->showSection (lightsSection);
    // the section is there again at the next start (as the Timeline's Lights / Show)
    if (uiSettings().getIntValue ("lightsSection", 0) != lightsSection)
    {
        uiSettings().setValue ("lightsSection", lightsSection);
        uiSettings().saveIfNeeded();
    }
}

bool EditorContent::compactHeader() const { return runningAsApp(); }

int EditorContent::lightsState() const
{
    const auto out = lights.readShow ([] (const Show& s) { return s.output; });
    if (out.mode == OutputMode::Off) return 0;
    if (appPluginOut())
    {
        // the app sends the lights' MIDI itself: fine only when it has a device for it, and that device is there
        if (lights.appHooks->lightsDevice().isEmpty()) return 1;
        return lights.appHooks->lightsConnected && ! lights.appHooks->lightsConnected() ? 2 : 3;
    }
    if (runningAsApp() && out.mode == OutputMode::MidiDevice && out.deviceName.isEmpty()) return 1;
    return lights.isOutputHealthy() ? 3 : 2;
}

void EditorContent::mouseUp (const juce::MouseEvent& e)
{
    // the app's lights line: a click opens where the lights' device is picked
    if (e.eventComponent == &statusLabel && compactHeader() && e.mouseWasClicked() && lights.appHooks != nullptr && lights.appHooks->showDevices)
        lights.appHooks->showDevices();
}

void EditorContent::showStage (bool on)
{
    const bool wasUp = stageUp();
    auto* hooks = lights.appHooks;
    const bool appOwn = hooks != nullptr && hooks->createStage != nullptr;
    if (on && ! stageUp())
    {
        auto leave = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<EditorContent> (this)] { if (sp != nullptr) sp->showStage (false); }); };
        if (appOwn)
        {
            // the Hedron app: its own Stage mode, and the header down to Master and BLACKOUT
            hooks->leaveStage = leave;
            hooks->lockMouse = [this] (bool locked)
            {
                master.setInterceptsMouseClicks (! locked, ! locked);
                blackout.setInterceptsMouseClicks (! locked, ! locked);
            };
            appStage.reset (hooks->createStage (lights));
            addAndMakeVisible (*appStage);
            appStage->toBehind (&crt);
            setHeaderForStage (true);
        }
        else
        {
            stageMode = std::make_unique<StageMode> (lights);
            stageMode->onExit = leave;
            addAndMakeVisible (*stageMode);
            stageMode->toBehind (&crt);   // under the CRT glass, over everything else
        }
        resized();
        (appStage != nullptr ? appStage.get() : stageMode.get())->grabKeyboardFocus();
        if (appOwn && hooks->stageShown) hooks->stageShown (true);
    }
    else if (! on && stageUp())
    {
        stageMode = nullptr;
        if (appStage != nullptr)
        {
            appStage = nullptr;
            hooks->leaveStage = nullptr;
            if (hooks->lockMouse) hooks->lockMouse (false);
            hooks->lockMouse = nullptr;
            setHeaderForStage (false);
            if (hooks->stageShown) hooks->stageShown (false);
        }
        grabKeyboardFocus();
    }
    // Stage mode is read from a distance on a dark stage: no scanlines, no glow, no curved edge while it's up
    if (stageUp() != wasUp)
    {
        stageModesUp() += stageUp() ? 1 : -1;
        crt.setVisible (crtWanted());
        repaint();
    }
    stageButton.setToggleState (stageUp(), juce::dontSendNotification);
}

bool EditorContent::crtWanted() const
{
    return crtEffectsAllowed() && (crtEverywhereRef() || lights.readShow ([] (const Show& s) { return s.visual.crtOverlay; }));
}

void EditorContent::setHeaderForStage (bool reduced)
{
    for (juce::Component* c : std::initializer_list<juce::Component*> { &outLabel, &statusLabel, &bpmLabel, &bpmSource, &outputMode, &device, &rescanButton,
                                                                         &saveButton, &loadButton, &tapButton, &stageButton, &fullButton, &themeButton })
        c->setVisible (! reduced);
    if (compactHeader())
    {
        // the one bar: no tabs and no GIG CHECK over Stage mode
        outLabel.setVisible (false);
        tabs.getTabbedButtonBar().setVisible (! reduced);
        if (gigCheck != nullptr) gigCheck->setVisible (! reduced);
    }
    updateButton.setVisible (! reduced && updater->updateAvailable());
    headerReduced = reduced;
    resized();
    repaint();
}

void EditorContent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    const bool show = updater->updateAvailable() && appStage == nullptr;
    if (show != updateButton.isVisible()) { updateButton.setVisible (show); resized(); }
}

EditorContent::~EditorContent()
{
    if (stageUp()) --stageModesUp();   // (the effects come back for the other windows)
    if (auto* hooks = lights.appHooks) { hooks->exportLightShow = nullptr; hooks->importLightShow = nullptr; hooks->showOver = nullptr; }
    if (appStage != nullptr)
    {
        // (the app's hooks point back here)
        appStage = nullptr;
        if (auto* hooks = lights.appHooks)
        {
            hooks->leaveStage = nullptr;
            hooks->lockMouse = nullptr;
            if (hooks->stageShown) hooks->stageShown (false);
        }
    }
    stopTimer();
    updater->removeChangeListener (this);
}

static constexpr int headerHeight = 76;

void EditorContent::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);

    // header rule with a little bloom (the app: under its one bar; Plain and Stage mode: the rule alone)
    const bool effects = crtEffectsAllowed();
    const bool one = compactHeader();
    const int hh = one ? barHeight : headerHeight;
    const auto rule = blackout.getToggleState() ? colours::bad : colours::text;   // BLACKOUT on: in the warning colour
    if (effects)
    {
        g.setColour (rule.withAlpha (0.07f));
        g.fillRect (0, hh - (one ? 8 : 12), getWidth(), one ? 8 : 12);
        g.setColour (rule.withAlpha (0.16f));
        g.fillRect (0, hh - (one ? 4 : 6), getWidth(), one ? 4 : 6);
    }
    g.setColour (rule);
    g.fillRect (0, hh - 2, getWidth(), 2);

    // logo: a gem outline and HEDRON in glowing terminal type, with a slight colour fringe (smaller in the one bar,
    // the gem alone when the window is narrow)
    const float k = one ? 0.72f : 1.0f;
    const float x0 = one ? 16.0f : 22.0f, cy = one ? (float) hh * 0.5f : (float) hh * 0.5f - 3.0f;
    juce::Path gem;
    gem.startNewSubPath (x0, cy);
    gem.lineTo (x0 + 13.0f * k, cy - 15.0f * k);
    gem.lineTo (x0 + 26.0f * k, cy);
    gem.lineTo (x0 + 13.0f * k, cy + 15.0f * k);
    gem.closeSubPath();
    gem.startNewSubPath (x0, cy);
    gem.lineTo (x0 + 26.0f * k, cy);
    if (effects)
    {
        g.setColour (colours::hot.withAlpha (0.18f));
        g.strokePath (gem, juce::PathStrokeType (10.0f * k));
        g.setColour (colours::hot.withAlpha (0.35f));
        g.strokePath (gem, juce::PathStrokeType (5.0f * k));
    }
    g.setColour (colours::bright);
    g.strokePath (gem, juce::PathStrokeType (2.0f));

    if (one && ! logoWords) { paintStatusDot (g); return; }
    auto logo = one ? juce::Rectangle<float> (x0 + 28.0f, cy - 16.0f, 110.0f, 32.0f) : juce::Rectangle<float> (x0 + 38.0f, cy - 26.0f, 250.0f, 52.0f);
    // the logo stays in the pixel font
    const auto logoFont = one ? fonts::pixel (34.0f).withExtraKerningFactor (0.1f) : fonts::pixel (60.0f).withExtraKerningFactor (0.18f);
    g.setFont (logoFont);
    if (effects)
    {
        g.setColour (juce::Colour (0x66ff3c14));
        g.drawText ("HEDRON", logo.translated (2.0f, 0.0f), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0x3300b4ff));
        g.drawText ("HEDRON", logo.translated (-2.0f, 0.0f), juce::Justification::centredLeft);
    }
    if (effects)
    {
        // wide halo first, then the glowing letters
        juce::Graphics::ScopedSaveState ss (g);
        g.setColour (colours::hot.withAlpha (0.035f));
        for (int i = 0; i < 12; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / 12.0f;
            g.drawText ("HEDRON", logo.translated (std::cos (a) * 6.0f * k, std::sin (a) * 6.0f * k), juce::Justification::centredLeft);
        }
    }
    drawGlowText (g, "HEDRON", logo, juce::Justification::centredLeft, colours::bright, 1, true, 1.3f);
    g.setColour (colours::cream);   // crisp core on top
    g.drawText ("HEDRON", logo, juce::Justification::centredLeft);

    paintStatusDot (g);
}

void EditorContent::paintStatusDot (juce::Graphics& g)
{
    // output status dot
    if (! statusLabel.isVisible()) return;
    auto dot = statusLabel.getBounds().toFloat().withWidth (10.0f).withSizeKeepingCentre (10.0f, 10.0f).translated (-12.0f, 0.0f);
    const int dotState = lightsState();
    if (dotState == 3 && crtEffectsAllowed())
    {
        g.setColour (colours::ok.withAlpha (0.3f));
        g.fillEllipse (dot.expanded (3.0f));
    }
    drawStatusMark (g, dot, dotState == 3 ? StatusMark::ok : dotState == 0 ? StatusMark::off : StatusMark::trouble);
}

bool EditorContent::keyPressed (const juce::KeyPress& k)
{
    // F1..F7 switch tabs, like the labels say; F12 is Stage mode, F11 full screen. The app has a second key for each
    // (KeyText.h): Cmd+1..6, Cmd+Return, Ctrl+Cmd+F on the Mac, Ctrl+1..6 and Ctrl+Enter on Windows. The plugin
    // leaves the Cmd and Ctrl keys to REAPER.
    const bool app = lights.appHooks != nullptr;
    if (k.getKeyCode() == juce::KeyPress::F12Key || (app && keys::isStageKey (k)))
    {
        // (the app's Stage mode isn't left while the set plays: the show's screen stays up)
        if (appStage != nullptr && lights.appHooks->canLeaveStage && ! lights.appHooks->canLeaveStage()) return true;
        showStage (! stageUp());
        return true;
    }
    if (k.getKeyCode() == juce::KeyPress::F11Key || (app && keys::isFullScreenKey (k))) { if (onToggleFullScreen) onToggleFullScreen(); return true; }
    // Stage mode has the keys while it's up, wherever the keyboard focus is (after a question closed, say)
    if (stageMode != nullptr && ! stageMode->hasKeyboardFocus (true) && stageMode->keyPressed (k)) return true;
    if (appStage != nullptr) return appStage->hasKeyboardFocus (true) ? false : appStage->keyPressed (k);   // nothing else has keys under it
    if (stageMode == nullptr && lights.appHooks != nullptr && lights.appHooks->keyPressed && lights.appHooks->keyPressed (k)) return true;
    if (fullScreen)
    {
        // full screen, REAPER doesn't see the keys: the few that matter go to it from here
        auto& reaper = lights.getReaper();
        const auto mods = k.getModifiers();
        const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode());
        if (k.isKeyCode (juce::KeyPress::escapeKey) && ! stageUp()) { if (onToggleFullScreen) onToggleFullScreen(); return true; }
        if (k.getKeyCode() == juce::KeyPress::spaceKey && ! mods.isAnyModifierKeyDown()) { reaper.runAction (40044); return true; }   // play/stop
        if (mods.isCommandDown() && c == 'z') { reaper.undoInOrder (mods.isShiftDown()); return true; }
        if (mods.isCommandDown() && c == 's') { reaper.runAction (40026); return true; }   // save the project
    }
    const int fkeys[] = { juce::KeyPress::F1Key, juce::KeyPress::F2Key, juce::KeyPress::F3Key, juce::KeyPress::F4Key, juce::KeyPress::F5Key, juce::KeyPress::F6Key, juce::KeyPress::F7Key,
                          juce::KeyPress::F8Key };
    static_assert (std::size (fkeys) == numEditorTabs + 1);   // the app has one tab more
    for (int i = 0; i < tabs.getNumTabs(); ++i)
        if (k.getKeyCode() == fkeys[i]) { tabs.setCurrentTabIndex (i); return true; }
    if (const int n = app ? keys::tabNumber (k) : 0; n > 0 && n <= tabs.getNumTabs()) { tabs.setCurrentTabIndex (n - 1); return true; }
    return false;
}

void EditorContent::layoutOneBar (juce::Rectangle<int> bar)
{
    auto row = bar.reduced (12, 0);
    const int cy = bar.getCentreY() + 1;
    auto place = [cy] (juce::Component& c, juce::Rectangle<int> a, int h) { c.setBounds (a.getX(), cy - h / 2, a.getWidth(), h); };

    // the right-hand group, from the right: Full and the theme, then BLACKOUT on its own (16 px of nothing either side), Stage, GIG CHECK
    if (fullButton.isVisible()) { place (fullButton, row.removeFromRight (34), 28); row.removeFromRight (themeButton.isVisible() ? 6 : 16); }
    if (themeButton.isVisible()) { place (themeButton, row.removeFromRight (34), 28); row.removeFromRight (16); }
    place (blackout, row.removeFromRight (108), 32);
    row.removeFromRight (16);
    if (stageButton.isVisible()) { place (stageButton, row.removeFromRight (38), 28); row.removeFromRight (8); }
    if (updateButton.isVisible()) { place (updateButton, row.removeFromRight (70), 28); row.removeFromRight (8); }
    if (gigCheck != nullptr && gigCheck->isVisible()) { place (*gigCheck, row.removeFromRight (124), 28); row.removeFromRight (12); }

    // the left: the gem (and HEDRON when there's room), then the tabs at the biggest depth that leaves the lights room
    // (the tabs one size smaller rather than no HEDRON; the gem alone only when even the smallest tabs need the room)
    const int gemW = 40, wordsW = 108, lightsMin = 140, lightsMax = 250, gap = 12;
    const bool tabsShown = tabs.getTabbedButtonBar().isVisible();
    auto fits = [&] (int d, bool words) { return gemW + (words ? wordsW : 0) + gap + (tabsShown ? tabs.tabsWidth (d) : 0) + gap + lightsMin <= row.getWidth(); };
    int depth = 30;
    logoWords = false;
    for (int d : { 36, 34, 32 })    if (fits (d, true))  { depth = d; logoWords = true; break; }
    if (! logoWords)
        for (int d : { 36, 34, 32, 30 }) if (fits (d, false) || d == 30) { depth = d; break; }
    const int tabsW = tabsShown ? tabs.tabsWidth (depth) : 0;
    row.removeFromLeft (gemW + (logoWords ? wordsW : 0) + gap);
    if (tabsShown)
    {
        // (in the tabs' coordinates; the tabs span the whole window, the bar included)
        tabs.barArea = juce::Rectangle<int> (row.getX(), bar.getBottom() - depth, juce::jmin (tabsW, row.getWidth() - lightsMin - gap), depth);
        row.removeFromLeft (tabs.barArea.getWidth() + gap);
    }

    // the lights: their state on top (a click picks their device), their brightness under it; in Stage mode the same
    auto lightsBox = row.removeFromRight (juce::jlimit (juce::jmin (lightsMin, row.getWidth()), lightsMax, row.getWidth()));
    lightsArea = lightsBox.withY (cy - 17).withHeight (34);
    auto top = lightsArea.withHeight (18);
    auto under = lightsArea.withTrimmedTop (21).withHeight (12);
    blackoutBanner.setBounds (top.expanded (0, 1));
    // the lights' state alone in the bar (their brightness is on the Set tab, next to the set's volume); in Stage mode
    // the brightness instead, the lights' state being in Stage mode's own bottom line
    master.setVisible (! statusLabel.isVisible());
    masterLabel.setVisible (! statusLabel.isVisible());
    if (statusLabel.isVisible())
    {
        auto line = lightsArea.withSizeKeepingCentre (lightsArea.getWidth(), 18);
        blackoutBanner.setBounds (line.expanded (0, 1));
        line.removeFromLeft (16);   // room for the status dot
        statusLabel.setBounds (line);
    }
    else
    {
        styleSectionLabel (masterLabel, "Lights brightness");
        masterLabel.setBounds (top);
    }
    master.setBounds (under);
}

void EditorContent::placeSheetOver()
{
    if (sheetOver == nullptr || sheetOver->getParentComponent() != this) return;
    if (auto* page = tabs.getCurrentContentComponent()) sheetOver->setBounds (getLocalArea (page, page->getLocalBounds()));
}

void EditorContent::resized()
{
    auto r = getLocalBounds();
    crt.setBounds (r);
    if (compactHeader())
    {
        layoutOneBar (r.removeFromTop (barHeight));
        tabs.setBounds (getLocalBounds());
        tabs.resized();   // (the tab buttons' place may have changed when the window's size didn't)
        if (stageMode != nullptr) stageMode->setBounds (r);
        if (appStage != nullptr) appStage->setBounds (r);
        placeSheetOver();
        for (auto* c : std::initializer_list<juce::Component*> { &bpmSource, &bpmLabel }) c->setVisible (false);
        return;
    }
    tabs.barArea = {};
    auto header = r.removeFromTop (headerHeight).withTrimmedBottom (4).reduced (16, 0);

    header.removeFromLeft (272);   // logo, painted
    // (the app's output boxes, Tap, Save and Load are in the Lights tab's strip)
    const bool compact = compactHeader();
    auto right = header.removeFromRight (compact ? 466 : 658);
    if (! compact)
    {
        loadButton.setBounds (right.removeFromRight (58).withSizeKeepingCentre (58, 32));
        right.removeFromRight (6);
        saveButton.setBounds (right.removeFromRight (58).withSizeKeepingCentre (58, 32));
        right.removeFromRight (6);
    }
    stageButton.setBounds (right.removeFromRight (44).withSizeKeepingCentre (44, 32));
    if (updateButton.isVisible())
    {
        right.removeFromRight (6);
        updateButton.setBounds (right.removeFromRight (70).withSizeKeepingCentre (70, 32));
    }
    right.removeFromRight (12);
    blackout.setBounds (right.removeFromRight (112).withSizeKeepingCentre (112, 42));
    right.removeFromRight (12);
    auto masterArea = right.removeFromRight (130).withSizeKeepingCentre (130, 40);
    masterLabel.setBounds (masterArea.removeFromTop (18));
    master.setBounds (masterArea.withHeight (18));
    right.removeFromRight (12);
    if (! compact)
    {
        tapButton.setBounds (right.removeFromRight (60).withSizeKeepingCentre (60, 42));
        right.removeFromRight (6);
    }
    // the app says the tempo in the bar along the bottom, next to the bar number, and on the Lights tab with Tap
    const bool tempoShown = ! compact && ! headerReduced;
    bpmSource.setVisible (tempoShown);
    bpmLabel.setVisible (tempoShown);
    bpmSource.setBounds (right.removeFromRight (42));
    bpmLabel.setBounds (right);   // what's left, about 120 px

    auto outRow = header.withSizeKeepingCentre (header.getWidth(), 32);
    outLabel.setText (compact ? "LIGHTS:" : "OUT:", juce::dontSendNotification);
    outLabel.setBounds (outRow.removeFromLeft (compact ? 76 : 40));
    if (compact)
    {
        // the lights' state in words (a click picks their device); the boxes are on the Lights tab
        outRow.removeFromLeft (18);   // room for the status dot
        statusLabel.setBounds (outRow);
    }
    else
    {
        statusLabel.setBounds (outRow.removeFromRight (juce::jmin (110, outRow.getWidth() / 4)));
        outRow.removeFromRight (18);   // room for the status dot
        rescanButton.setBounds (outRow.removeFromRight (56));
        outRow.removeFromRight (6);
        const int w = outRow.getWidth();
        // (the app's two boxes need room for "DoReMiDi box (MIDI)" and a device's name)
        outputMode.setBounds (outRow.removeFromLeft (w * (runningAsApp() ? 50 : 56) / 100));
        outRow.removeFromLeft (6);
        device.setBounds (outRow);
    }

    // BLACKOUT's banner: over the lights' state (and its dot)
    blackoutBanner.setBounds (statusLabel.getBounds().withTrimmedLeft (-18).expanded (0, 2));
    tabs.setBounds (r);
    // Full and the theme: at the right end of the tab row, where the tabs leave room
    fullButton.setBounds (r.getRight() - 16 - 34, r.getY() + 5, 34, 28);
    themeButton.setBounds (fullButton.getX() - 6 - 34, r.getY() + 5, 34, 28);
    if (stageMode != nullptr) stageMode->setBounds (r);
    if (appStage != nullptr) appStage->setBounds (r);
}

OutputMode EditorContent::chosenMode() const
{
    const int i = juce::jmax (0, outputMode.getSelectedItemIndex());
    if (lights.appHooks == nullptr) return (OutputMode) i;
    return i == 1 ? OutputMode::MidiDevice : i == 2 ? OutputMode::OpenDmx : i == 3 ? OutputMode::ArtNet : i == 4 ? OutputMode::Sacn : i == 5 ? OutputMode::UsbPro : OutputMode::Off;
}

int EditorContent::modeIndex (OutputMode m) const
{
    if (lights.appHooks == nullptr) return (int) m;
    return m == OutputMode::Off ? 0 : m == OutputMode::OpenDmx ? 2 : m == OutputMode::ArtNet ? 3 : m == OutputMode::Sacn ? 4 : m == OutputMode::UsbPro ? 5 : 1;   // "MIDI out of plugin" is a MIDI device in the app
}

bool EditorContent::appPluginOut() const
{
    return lights.appHooks != nullptr && lights.appHooks->lightsDevice
           && lights.readShow ([] (const Show& s) { return s.output.mode; }) == OutputMode::MidiPluginOut;
}

void EditorContent::refreshDeviceList()
{
    const juce::ScopedValueSetter<bool> sv (updatingControls, true);
    const auto mode = chosenMode();
    const auto wanted = device.getText().isNotEmpty() ? device.getText() : shownDevice;

    device.clear (juce::dontSendNotification);
    const bool network = mode == OutputMode::ArtNet || mode == OutputMode::Sacn;
    device.setEditableText (network);   // the address is typed (or everyone)
    if (network)
    {
        device.addItem (netdmx::everyoneLabel (mode), 1);
        const auto address = netdmx::addressFromText (wanted);
        if (address.isEmpty()) device.setSelectedId (1, juce::dontSendNotification);
        else device.setText (address, juce::dontSendNotification);
        device.setEnabled (true);
        device.setTooltip ("Where the lights' data goes: every node (or receiver) on the network, or type the address of one");
        rescanButton.setEnabled (false);
        return;
    }
    device.setTooltip ({});
    auto names = OutputThread::listDevices (mode);
    device.addItemList (names, 1);
    device.setEnabled (mode == OutputMode::MidiDevice || mode == OutputMode::OpenDmx || mode == OutputMode::UsbPro);
    rescanButton.setEnabled (device.isEnabled());

    int pick = names.indexOf (wanted);
    if (pick < 0 && mode == OutputMode::MidiDevice)
        for (int i = 0; i < names.size(); ++i)
            if (names[i].containsIgnoreCase ("doremidi") || names[i].containsIgnoreCase ("mtd")) { pick = i; break; }
    if (pick < 0 && names.size() == 1) pick = 0;
    device.setSelectedItemIndex (pick, juce::dontSendNotification);
}

void EditorContent::outputChanged()
{
    auto mode = chosenMode();
    const bool network = mode == OutputMode::ArtNet || mode == OutputMode::Sacn;
    const auto dev = network ? netdmx::addressFromText (device.getText()) : device.isEnabled() ? device.getText() : juce::String();
    if (mode == OutputMode::MidiDevice && appPluginOut() && lights.appHooks->setLightsDevice)
    {
        // a show from REAPER ("MIDI out of plugin") stays as it is: the app sends that MIDI to the device picked here
        lights.appHooks->setLightsDevice (dev);
        mode = OutputMode::MidiPluginOut;
    }
    else
    {
        lights.editShow ([&] (Show& s) { s.output.mode = mode; s.output.deviceName = dev; });
        lights.applyOutputSettings();
    }
    shownMode = mode;
    shownDevice = dev;
    repaint();
}

void EditorContent::refreshOutputControls()
{
    auto os = lights.readShow ([] (const Show& s) { return s.output; });
    {
        const juce::ScopedValueSetter<bool> sv (updatingControls, true);
        outputMode.setSelectedItemIndex (modeIndex (os.mode), juce::dontSendNotification);
    }
    if (appPluginOut()) os.deviceName = lights.appHooks->lightsDevice();
    shownMode = os.mode;
    shownDevice = os.deviceName;
    device.setText ({}, juce::dontSendNotification);
    refreshDeviceList();
    // the app, a show from REAPER and no device picked yet: the box that was found is it
    if (appPluginOut() && shownDevice.isEmpty() && device.getText().isNotEmpty() && lights.appHooks->setLightsDevice)
    {
        lights.appHooks->setLightsDevice (device.getText());
        shownDevice = device.getText();
    }
}

void EditorContent::timerCallback()
{
    // the app's window went full screen or came back (the Full button, F11, the green button, the View menu): the
    // button says so
    if (auto* hooks = lights.appHooks; hooks != nullptr && hooks->isFullScreen)
        if (const bool on = hooks->isFullScreen(); on != windowFullScreen) { windowFullScreen = on; setFullScreenState (on); }
    DmxFrame frame;
    // while REAPER plays, the frame for what you hear right now (REAPER processes ahead of that)
    std::optional<double> audible;
    if (auto& reaper = lights.getReaper(); reaper.isConnected())
    {
        const double nowSec = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (const auto t = reaper.transport(); t.playing)
        {
            audible = t.playPosition - lights.getStageDelay() * 0.001;
            heardAt = t.playPosition;
            heardWhen = nowSec;
            wasPlaying = true;
        }
        else if (wasPlaying)
        {
            // stopped or paused: Hedron had played on to where REAPER had worked ahead; back to where it stopped
            wasPlaying = false;
            lights.rewindTo (heardAt + juce::jmin (0.04, nowSec - heardWhen));
        }
    }
    lights.updateShown (audible, frame);

    // 60 pictures a second while the song plays (a fast strobe looks uneven at 30), 30 otherwise to spare the computer
    if (const int hz = lights.isHostPlaying() ? 60 : 30; getTimerInterval() != 1000 / hz)
        startTimerHz (hz);

    if (showPage.isShowing()) showPage.tick (frame);
    if (timelinePage.needsTicks()) timelinePage.tick (frame);
    if (lookPage.isShowing()) lookPage.tick (frame);
    if (patchPage.isShowing()) patchPage.tick();
    else patchPage.stopLightTest();   // the light test only while you're on the Patch tab
    if (midiPage.isShowing()) midiPage.tick();
    if (calibratePage.isShowing()) calibratePage.tick (frame);
    else calibratePage.stopTesting();   // test mode only while you're on the Calibrate tab

    // a loaded show or host state may have changed the output
    auto os = lights.readShow ([] (const Show& s) { return s.output; });
    if (appPluginOut()) os.deviceName = lights.appHooks->lightsDevice();
    if (os.mode != shownMode || os.deviceName != shownDevice)
        refreshOutputControls();

    // short word in the header, the full message on hover
    // (green only when the lights really get their data: no ONLINE while no device is chosen for them)
    const auto full = lights.getOutputStatus();
    const int state = lightsState();
    juce::String shortStatus = state == 0 ? "OFF" : state == 1 ? "NO DEVICE" : state == 3 ? "ONLINE" : "CHECK";
    if (compactHeader())
    {
        const bool network = shownMode == OutputMode::ArtNet || shownMode == OutputMode::Sacn;
        const auto name = appPluginOut() ? lights.appHooks->lightsDevice() : network ? full : shownDevice;
        shortStatus = state == 0 ? "OFF (no lights)" : state == 1 ? "NO DEVICE: click to pick it" : state == 3 ? "ONLINE  " + name
                    : "CHECK  " + name + (network ? juce::String() : juce::String (" isn't answering"));
    }
    statusLabel.setText (shortStatus, juce::dontSendNotification);
    statusLabel.setTooltip (compactHeader() ? "The lights. Click: pick their device (Setup, Your devices). " + full
                                            : state == 1 ? juce::String ("No device is chosen for the lights: pick it in the box on the left.") : full);
    statusLabel.setColour (juce::Label::textColourId, state == 0 ? colours::dim : state == 3 ? colours::ok : colours::bad);
    const bool host = lights.isUsingHostTempo();
    bpmLabel.setText (juce::String (lights.getEngine().getBpm(), 1), juce::dontSendNotification);
    bpmSource.setText (host ? (runningAsApp() ? "BPM\nSET" : "BPM\nHOST") : "BPM\nTAP", juce::dontSendNotification);
    bpmSource.setColour (juce::Label::textColourId, host ? colours::dim : colours::hot);
    repaint (statusLabel.getBounds().withX (statusLabel.getX() - 20).withWidth (20));

    // BLACKOUT on: its banner across the lights' state and the header's rule in the warning colour
    if (const bool dark = blackout.getToggleState(); dark != blackoutBanner.isVisible())
    {
        blackoutBanner.setVisible (dark);
        repaint();
    }

    const bool crtOn = crtWanted();
    if (crt.isVisible() != crtOn) crt.setVisible (crtOn);

    followRegions();
}

void EditorContent::setFullScreenState (bool on)
{
    fullScreen = on;
    fullButton.setToggleState (on, juce::dontSendNotification);
    fullButton.setButtonText (on ? "Back" : "Full");
}

void EditorContent::followRegions()
{
    // the setlist follows REAPER's regions (about once a second, when the project changed)
    auto& reaper = lights.getReaper();
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (! reaper.isConnected() || now - regionsCheckedAt < 1.0) return;
    regionsCheckedAt = now;
    const int count = reaper.changeCount();
    if (count == regionsSeenAt) return;
    regionsSeenAt = count;
    std::vector<sl::TimelineMarker> markers;
    if (! reaper.readMarkers (markers)) return;
    auto songs = lights.readShow ([] (const Show& s) { return s.songs; });
    if (! sl::followRegions (songs, markers)) return;
    lights.editShow ([&] (Show& s)
    {
        // only names, regions and new songs at the end: what changed meanwhile in the parts stays
        for (size_t i = 0; i < songs.size(); ++i)
        {
            if (i < s.songs.size()) { s.songs[i].name = songs[i].name; s.songs[i].region = songs[i].region; s.songs[i].regionName = songs[i].regionName; }
            else s.songs.push_back (songs[i]);
        }
    });
}

void EditorContent::saveShow()
{
    pickFiles (chooser, runningAsApp() ? "Export the light show" : "Save show", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedron",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [this] (const juce::Array<juce::File>& picked)
    {
        auto f = picked.getFirst();
        if (f == juce::File()) return;
        if (! f.hasFileExtension ("hedron")) f = f.withFileExtension ("hedron");
        juce::String err;
        if (! lights.saveShowFile (f, err))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't save", err);
    });
}

void EditorContent::loadShow()
{
    pickFiles (chooser, runningAsApp() ? "Import a light show" : "Load show", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedron;*.slshow;*.json",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this] (const juce::Array<juce::File>& picked)
    {
        auto f = picked.getFirst();
        if (! f.existsAsFile()) return;
        juce::String err;
        if (! lights.loadShowFile (f, err))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't load", err);
        state.setSelection ({});
        refreshOutputControls();
    });
}
