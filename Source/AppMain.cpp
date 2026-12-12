// The Hedron app: the standalone that plays the set itself (no REAPER). This file is only in the Standalone target
// (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1): the application, its window around Hedron's own editor, the menu.

#include "DrumPluginApp.h"
#include "SetPage.h"
#include "AppStage.h"
#include "MixerPage.h"
#include "PluginEditor.h"
#include "HostText.h"
#include "AppStress.h"
#include "AppScript.h"
#include "SetCollect.h"
#include "MidiGuard.h"
#include "ChartReader.h"
#include "AppLogic.h"
#include "Updater.h"
#include "DemoSet.h"
#include "DemoData.h"
#include "KeyText.h"
#include "TubeView.h"
#include "TubePages.h"
#include "AppAsk.h"
#include "TubeSheetsSetup.h"

#include <juce_audio_plugin_client/detail/juce_CreatePluginFilter.h>

namespace sl::app
{

using namespace sl::ui;

/** The window's content: Hedron's editor (with the app's Set tab in front) and the transport along the bottom. */
class Shell : public juce::Component, private juce::Timer
{
public:
    Shell (AppSession& s, juce::AudioProcessorEditor& e) : session (s), editor (e), transport (s)
    {
        addAndMakeVisible (editor);
        addAndMakeVisible (transport);
        setWantsKeyboardFocus (true);
        setSize (editor.getWidth(), editor.getHeight() + TransportBar::height);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (tube != nullptr) tube->setBounds (r);
        if (transport.isVisible()) transport.setBounds (r.removeFromBottom (TransportBar::height));
        editor.setBounds (r);
    }

    /** The tube: the new interface, one picture over the whole window (TubeView.h). The editor and the transport stay
        alive under it, out of sight: they keep what they keep going, and they are there again when the tube goes. */
    bool tubeOn() const { return tube != nullptr; }
    ~Shell() override { if (tube != nullptr) Boxes::shown = nullptr; }

    void setTube (bool on)
    {
        if (on == tubeOn()) return;
        if (on)
        {
            tube = std::make_unique<sl::tube::TubeView> (session, session.processor);
            tube->appKeys = [this] (const juce::KeyPress& k) { return appKeys ? appKeys (k) : session.keyPressed (k); };
            tube->onLeave = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Shell> (this)] { if (safe != nullptr) { safe->setTube (false); if (safe->onTubeChanged) safe->onTubeChanged(); } }); };
            tube->frontend().onLook = [this] (bool plain) { if (onTheme) onTheme (plain ? sl::ui::Theme::Plain : sl::ui::Theme::Terminal); };
            tube->frontend().uiSizes = [this] { return uiSizes ? uiSizes() : std::vector<int> { 100 }; };
            tube->frontend().uiSize = [this] { return uiSize ? uiSize() : 100; };
            tube->frontend().setUiSize = [this] (int percent) { if (setUiSize) setUiSize (percent); };
            tube->frontend().onStage = [this] { if (stageKey) stageKey(); };
            tube->frontend().onClassicSheet = [this] (std::unique_ptr<Sheet> s) { if (classicSheet) classicSheet (std::move (s)); };
            tube->frontend().classicUp = [this] { return classicBusy && classicBusy(); };
            // the app's questions and messages are sheets of the tube while it is the one on screen
            Boxes::shown = [this] (const juce::MessageBoxOptions& box, std::function<void (int)> done)
            {
                if (tube == nullptr || ! tube->isVisible() || tube->frontend().stageMode()) return false;
                const auto buttons = box.getButtons();
                std::vector<sl::tube::Answer> answers;
                int escape = -1;
                for (int i = 0; i < (int) buttons.size(); ++i) if (buttons[(size_t) i].getCode() == 0) escape = i;
                for (int i = 0; i < (int) buttons.size(); ++i)
                {
                    sl::tube::Answer a;
                    const int code = buttons[(size_t) i].getCode();
                    a.label = buttons[(size_t) i].getText();
                    a.icon = code == 0 ? "close" : "check";
                    a.esc = i == escape;
                    a.act = [done, code] { if (done) done (code); };
                    answers.push_back (a);
                }
                if (escape < 0 && ! answers.empty())
                {
                    // (Esc on an alert window gives 0, whatever its buttons are)
                    sl::tube::Answer a; a.label = "Cancel"; a.icon = "close"; a.esc = true; a.act = [done] { if (done) done (0); };
                    answers.push_back (a);
                }
                tube->frontend().askOver (box.getTitle(), box.getMessage(), std::move (answers));
                return true;
            };
            addAndMakeVisible (*tube);
            tube->setVisible (! stageUp);
            startTimerHz (15);
        }
        else { stopTimer(); Boxes::shown = nullptr; tube = nullptr; }
        editor.setVisible (! on);
        transport.setVisible (! on && ! stageUp);
        resized();
        if (tube != nullptr && tube->isVisible()) tube->grabKeyboardFocus(); else editor.grabKeyboardFocus();
    }
    std::function<void()> onTubeChanged;
    // for the tube's Settings page: the app's theme and its size
    std::function<void (sl::ui::Theme)> onTheme;
    std::function<std::vector<int>()> uiSizes;
    std::function<int()> uiSize;
    std::function<void (int)> setUiSize;
    sl::tube::TubeView* tubeView() { return tube.get(); }
    /** The old interface has something up that the tube doesn't have yet (a sheet of the Set tab): the tube steps
        aside for it and is back when it is closed. */
    std::function<bool()> classicBusy;
    std::function<void()> onClassicShown;
    /** Opens a sheet of the old interface's Set tab for the tube (which then steps aside for it). */
    std::function<void (std::unique_ptr<Sheet>)> classicSheet;

    void timerCallback() override
    {
        if (tube == nullptr || stageUp) return;
        const bool busy = classicBusy && classicBusy();
        if (busy != tube->isVisible()) return;
        tube->setVisible (! busy);
        editor.setVisible (busy);
        transport.setVisible (busy);
        resized();
        if (busy) { if (onClassicShown) onClassicShown(); editor.grabKeyboardFocus(); } else tube->grabKeyboardFocus();
    }

    /** Stage mode has the whole window: its own PLAY and STOP are the transport, the bar along the bottom goes.
        With the tube on, the tube draws it (TubeStage.cpp); the editor holds a stand-in for it (TubeStageHost). */
    void setStage (bool up)
    {
        stageUp = up;
        transport.setVisible (! up && tube == nullptr);
        editor.setVisible (tube == nullptr);
        if (tube != nullptr)
        {
            tube->frontend().setStageMode (up);
            tube->setVisible (true);
        }
        resized();
        if (tube != nullptr) tube->grabKeyboardFocus();
    }
    /** Stage mode up or away, as F12 does it in the editor (the tube's Stage mode button and F12). */
    std::function<void()> stageKey;

    void paint (juce::Graphics& g) override { g.fillAll (colours::bg); }
    bool keyPressed (const juce::KeyPress& k) override { return appKeys ? appKeys (k) : session.keyPressed (k); }
    /** The app's keys (Space, the song jumps, Save...), as the editor hears them too. */
    std::function<bool (const juce::KeyPress&)> appKeys;
    /** The keyboard to Hedron's editor, where F12, the F keys and the app's keys are heard. */
    void focusEditor() { if (tube != nullptr && tube->isVisible()) tube->grabKeyboardFocus(); else editor.grabKeyboardFocus(); }
    bool keyStateChanged (bool) override { session.keysChanged(); return false; }

private:
    AppSession& session;
    juce::AudioProcessorEditor& editor;
    TransportBar transport;
    std::unique_ptr<sl::tube::TubeView> tube;
    bool stageUp = false;
};

/** Stage mode while the tube is on: the tube draws it (TubeStage.cpp), and the editor holds this in the place of the
    classic AppStage (AppHooks::createStage). It does what AppStage does for the rest of the app: session.stageUp
    while it lives, and the keys that reach it (AppHooks::keyPressed, the editor) go to the tube's Stage mode. */
class TubeStageHost : public juce::Component
{
public:
    TubeStageHost (AppSession& s, Shell& sh) : session (s), shell (&sh)
    {
        setTitle ("Stage mode");
        session.stageUp = true;
    }
    ~TubeStageHost() override
    {
        session.stageUp = false;
        session.stageSays = {};
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        auto* tube = shell != nullptr ? shell->tubeView() : nullptr;
        return tube != nullptr && tube->frontend().keyPressed (k);
    }
    bool keyStateChanged (bool) override { session.keysChanged(); return false; }

private:
    AppSession& session;
    juce::Component::SafePointer<Shell> shell;
};

/** Windows 10 and 11 draw a native title bar light, whatever the app looks like: Hedron's dark one asks for the dark
    one (DWMWA_USE_IMMERSIVE_DARK_MODE: 20 since Windows 10 20H1, 19 before). dwmapi.dll is looked up when it's
    needed, so nothing changes where it isn't there. Nothing elsewhere. */
inline void useDarkTitleBar (juce::Component& window)
{
   #if JUCE_WINDOWS
    auto* peer = window.getPeer();
    if (peer == nullptr || peer->getNativeHandle() == nullptr) return;
    static juce::DynamicLibrary dwm ("dwmapi.dll");
    using SetAttribute = long (__stdcall*) (void*, unsigned long, const void*, unsigned long);
    if (auto set = (SetAttribute) dwm.getFunction ("DwmSetWindowAttribute"))
    {
        const int on = 1;   // (a BOOL)
        if (set (peer->getNativeHandle(), 20, &on, sizeof (on)) < 0) set (peer->getNativeHandle(), 19, &on, sizeof (on));
    }
   #else
    juce::ignoreUnused (window);
   #endif
}

/** About Hedron: the build, and Steinberg's ASIO Compatible logo with its notices (the ASIO licence asks for them in the
    About box). */
class AboutBox : public juce::Component
{
public:
    AboutBox()
    {
        logo = juce::ImageCache::getFromMemory (BinaryData::asiocompatible_png, BinaryData::asiocompatible_pngSize);
        text.setFont (fonts::mono (14.0f));
        text.setColour (juce::Label::textColourId, colours::cream);
        text.setJustificationType (juce::Justification::topLeft);
        text.setMinimumHorizontalScale (1.0f);
        text.setText (aboutText (Updater::currentBuild()), juce::dontSendNotification);
        text.setTitle ("About Hedron text");
        addAndMakeVisible (text);
        setSize (600, 290);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg);
        g.setColour (colours::text);
        g.setFont (fonts::display (30.0f));
        g.drawText ("HEDRON", 24, 16, 300, 34, juce::Justification::centredLeft);
        if (logo.isValid()) g.drawImage (logo, logoArea.toFloat(), juce::RectanglePlacement::centred);
    }
    void resized() override
    {
        logoArea = { getWidth() - 24 - 150, 24, 150, 140 };
        text.setBounds (24, 58, logoArea.getX() - 24 - 16, getHeight() - 58 - 16);
    }

private:
    juce::Image logo;
    juce::Rectangle<int> logoArea;
    juce::Label text;
};

class MainWindow : public juce::DocumentWindow, public juce::MenuBarModel, private juce::ChangeListener
{
public:
    /** The smallest window (inside its title bar): what the Set tab and the header need at 100 %. */
    static constexpr int minWidth = 1180, minHeight = 660 + TransportBar::height + 30;
    /** View > UI size: everything bigger or smaller (Desktop::setGlobalScaleFactor), kept in the app's settings. */
    static constexpr int uiSizes[] = { 90, 100, 115, 130, 150 };

    MainWindow (AppSession& s, juce::AudioProcessorEditor& editor)
        : juce::DocumentWindow ("Hedron", colours::bg, juce::DocumentWindow::allButtons), session (s), shell (s, editor)
    {
        setUsingNativeTitleBar (true);
        setContentNonOwned (&shell, true);
        setResizable (true, false);
        setResizeLimits (minWidth, minHeight, 4000, 3000);
        registerKeys();
       #if JUCE_MAC
        juce::PopupMenu appleMenu;   // the Hedron menu's own items, above Services, Hide and Quit
        appleMenu.addItem (50, "About Hedron");
        appleMenu.addSeparator();
        addItem (appleMenu, cmdSettings, "Settings...");
        juce::MenuBarModel::setMacMainMenu (this, &appleMenu);
       #else
        setMenuBar (this);
       #endif
        const auto state = session.settings.windowState();
        if (state.isEmpty() || ! restoreWindowStateFromString (state)) centreWithSize (getWidth(), getHeight());
        fitToScreen();
        session.addChangeListener (this);
        changeListenerCallback (nullptr);
        useDarkTitleBar (*this);
        setVisible (true);
    }

    ~MainWindow() override
    {
        session.removeChangeListener (this);
        session.settings.setWindowState (getWindowStateAsString());
       #if JUCE_MAC
        juce::MenuBarModel::setMacMainMenu (nullptr);
       #else
        setMenuBar (nullptr);
       #endif
        clearContentComponent();
    }

    void closeButtonPressed() override { juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); }

    // The window itself gets the keyboard when nothing inside had it: at the start, and when a question closes after
    // the control that had it is gone (a new set, another set). The keys must work then too: on to the content.
    void focusGained (FocusChangeType) override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainWindow> (this)]
        {
            if (safe != nullptr && safe->hasKeyboardFocus (false) && ! safe->isCurrentlyBlockedByAnotherModalComponent()) safe->shell.focusEditor();
        });
    }
    bool keyPressed (const juce::KeyPress& k) override { return shell.keyPressed (k); }

    // the menu
    juce::StringArray getMenuBarNames() override { return { "File", "Edit", "Set", "View" }; }

    juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
    {
        juce::PopupMenu menu;
        if (index == 0)
        {
            juce::PopupMenu recent;
            const auto recents = session.settings.recentSets();
            for (int i = 0; i < recents.size(); ++i)
                recent.addItem (100 + i, juce::File (recents[i]).getFileNameWithoutExtension(), juce::File (recents[i]).existsAsFile());
            addItem (menu, 1, "New set");
            addItem (menu, 2, "Open set...");
            menu.addSubMenu ("Open recent", recent, ! recents.isEmpty());
            menu.addSeparator();
            addItem (menu, 3, "Save");
            addItem (menu, 4, "Save as...", ! session.collecting());               // a folder with the set and its files
            menu.addItem (12, "Save the set file only...");                     // the .hedronset alone
            menu.addItem (13, "Save as a zip to share...", ! session.collecting() && ! session.stageUp);
            if (session.collecting()) menu.addItem (14, "Stop saving (" + session.collectLine() + ")");
            menu.addSeparator();
            menu.addItem (5, "Open your REAPER set...");
            menu.addItem (8, "Save as a REAPER project...", ! session.stageUp);
            menu.addItem (6, "New song from audio files...");
            menu.addItem (7, "Find missing files...");
            menu.addSeparator();
            // the light show without the songs' sound: to another set, or into the plugin in REAPER
            juce::PopupMenu lightShow;
            auto* hooks = session.processor.appHooks;
            lightShow.addItem (10, "Export...", hooks != nullptr && hooks->exportLightShow != nullptr && ! session.stageUp);
            lightShow.addItem (11, "Import...", hooks != nullptr && hooks->importLightShow != nullptr && ! session.stageUp);
            menu.addSubMenu ("Light show alone (.hedron)", lightShow);
           #if ! JUCE_MAC
            // (the Mac has Settings and About in the Hedron menu)
            menu.addSeparator();
            addItem (menu, cmdSettings, "Settings...", ! session.stageUp);
            menu.addSeparator();
            menu.addItem (50, "About Hedron...");
            menu.addItem (9, "Quit");
           #endif
        }
        else if (index == 1)
        {
            const auto undo = session.doc.undoName(), redo = session.doc.redoName();
            // one history with the Timeline tab's steps, some of which only change the light show
            auto& timeline = session.processor.getReaper();
            addItem (menu, 20, undo.isEmpty() ? juce::String ("Undo") : "Undo " + undo, undo.isNotEmpty() || timeline.canUndoEdit());
            addItem (menu, 21, redo.isEmpty() ? juce::String ("Redo") : "Redo " + redo, redo.isNotEmpty() || timeline.canRedoEdit());
        }
        else if (index == 2)
        {
            addItem (menu, 30, session.isPlaying() ? "Stop" : "Play");
            addItem (menu, 31, "Previous song");
            addItem (menu, 32, "Next song");
            menu.addSeparator();
            menu.addItem (36, "Send the sounds again (Helix again)");
            menu.addSeparator();
            // (recording is switched in Stage mode, where REC and R are, or with the foot switch)
            menu.addItem (38, session.recState() == AppSession::Rec::Off ? "REC (record, in Stage mode)" : "REC off (end the take, in Stage mode)", session.stageUp);
            menu.addItem (39, "Record... (what to record here)", ! session.stageUp);
            menu.addItem (40, "Record the whole rehearsal", session.recState() == AppSession::Rec::Off, session.settings.recordWhole());
            menu.addItem (41, "Recordings...", ! session.stageUp);
            menu.addSeparator();
            menu.addItem (33, "Gig check...");
            menu.addItem (34, "Setup...");
            menu.addItem (35, "Foot switch...");
            menu.addSeparator();
            {
                // the lights while the doors are open, before the first song (after a song: each song's settings)
                juce::PopupMenu doors;
                const bool dark = session.darkBeforeFirstSong();
                doors.addItem (42, "The between-songs look (a warm front light)", true, ! dark);
                doors.addItem (43, "Dark", true, dark);
                menu.addSubMenu ("Lights before the first song", doors);
            }
            menu.addItem (37, "Stage mode takes the whole screen", true, stageFullScreen && stageFullScreen());
        }
        else
        {
            // View: the tabs and Stage mode by their keys (the F keys and the Cmd / Ctrl ones), the window
            const auto names = tabNames ? tabNames() : juce::StringArray();
            for (int i = 0; i < names.size() && i < 9; ++i)
                addItem (menu, cmdTab + i + 1, names[i] + " tab", ! session.stageUp);
            menu.addSeparator();
            addItem (menu, cmdStage, session.stageUp ? "Leave Stage mode" : "Stage mode");
            menu.addSeparator();
            juce::PopupMenu sizes;
            for (const int pc : uiSizes)
                sizes.addItem (cmdUiSize + pc, juce::String (pc) + " %", uiSizeFits (pc), pc == uiSize());
            menu.addSubMenu ("UI size", sizes);
            juce::PopupMenu themes;
            for (auto t : { sl::ui::Theme::Terminal, sl::ui::Theme::Plain })
                themes.addItem (t == sl::ui::Theme::Plain ? cmdPlain : cmdTerminal, sl::ui::themeName (t), true, t == sl::ui::themeRef());
            menu.addSubMenu ("Theme", themes, ! session.stageUp);
            addItem (menu, cmdFullScreen, fullScreenNow() ? "Exit Full Screen" : "Enter Full Screen");
            menu.addSeparator();
            menu.addItem (51, "The old interface", ! session.stageUp, ! shell.tubeOn());
        }
        return menu;
    }

    void menuItemSelected (int id, int) override
    {
        // A question or a dialog is up: the menus wait for it (as its keys do). The Mac's menu answers its keys
        // (Cmd+S...) when nothing in the window took them, and that is the case under a question.
        // A name being typed into (a label's editor is modal in JUCE) is no question: it's kept, then the menu runs.
        if (auto* typing = dynamic_cast<juce::Label*> (juce::Component::getCurrentlyModalComponent()))
            typing->hideEditor (false);
        if (juce::Component::getCurrentlyModalComponent() != nullptr) return;
        const auto recents = session.settings.recentSets();
        switch (id)
        {
            case 1: session.newSet(); break;
            case 2: session.openSet(); break;
            case 3: session.save(); break;
            case 4: session.saveAs(); break;
            case 12: session.saveSetFileOnly(); break;
            case 13: if (! session.stageUp) session.saveAsZip(); break;
            case 14: session.stopCollect(); break;
            case 5: session.openReaperProject(); break;
            case 6: session.addSongFromFiles(); break;
            case 7: session.findMissingFiles(); break;
            case 8: if (session.onShowRppExport && ! session.stageUp) session.onShowRppExport(); break;
            case 9: juce::JUCEApplicationBase::getInstance()->systemRequestedQuit(); break;
            // (not under Stage mode: no file dialog over a show)
            case 10: if (auto* hooks = session.processor.appHooks; hooks != nullptr && hooks->exportLightShow && ! session.stageUp) hooks->exportLightShow(); break;
            case 11: if (auto* hooks = session.processor.appHooks; hooks != nullptr && hooks->importLightShow && ! session.stageUp) hooks->importLightShow(); break;
            case 20: session.undo(); break;
            case 21: session.redo(); break;
            case 30: if (session.stageUp) session.togglePlay(); else session.togglePause(); break;
            case 31: session.stepSong (-1); break;
            case 32: session.stepSong (+1); break;
            // (not under Stage mode: a sheet would open behind it)
            // (the Set tab first: from another tab its sheet would open out of sight)
            case 33: if (session.onShowGigCheck && ! session.stageUp) session.onShowGigCheck (false); break;
            case 34: case cmdSettings: if (session.onShowSetup && ! session.stageUp) { if (onTab) onTab (0); session.onShowSetup(); } break;
            case 35: if (onShowFoot) onShowFoot(); break;
            case 36: session.helixAgain(); break;
            case 37: if (setStageFullScreen && stageFullScreen) setStageFullScreen (! stageFullScreen()); break;
            case 38: if (session.stageUp) session.toggleRecord(); break;
            case 39: if (session.onShowRecord && ! session.stageUp) session.onShowRecord ("record"); break;
            case 40: session.settings.setRecordWhole (! session.settings.recordWhole()); break;
            case 41: if (session.onShowRecord && ! session.stageUp) session.onShowRecord ("takes"); break;
            case 42: session.setDarkBeforeFirstSong (false); break;
            case 43: session.setDarkBeforeFirstSong (true); break;
            case 50: showAbout(); break;
            case 51: if (! session.stageUp) { shell.setTube (! shell.tubeOn()); uiSettings().setValue ("tubeUi", shell.tubeOn()); uiSettings().saveIfNeeded(); } break;
            case cmdStage: if (onStageKey) onStageKey(); break;
            case cmdFullScreen: toggleFullScreen(); break;
            case cmdTerminal: case cmdPlain: if (onTheme && ! session.stageUp) onTheme (id == cmdPlain ? sl::ui::Theme::Plain : sl::ui::Theme::Terminal); break;
            default:
                if (id > cmdTab && id <= cmdTab + 9) { if (onTab && ! session.stageUp) onTab (id - cmdTab - 1); }
                else if (id > cmdUiSize && id <= cmdUiSize + 200) setUiSize (id - cmdUiSize);
                else if (id >= 100 && id - 100 < recents.size())
                {
                    const juce::File f (recents[id - 100]);
                    session.askToSave ([this, f] { session.openSetFile (f); });
                }
                break;
        }
    }

    Shell& getShell() { return shell; }
    std::function<void()> onShowFoot;
    std::function<bool()> stageFullScreen;            // Stage mode goes full screen by itself (the Set menu's tick)
    std::function<void (bool)> setStageFullScreen;
    std::function<juce::StringArray()> tabNames;     // the View menu's tabs ("Set", "Show"...)
    std::function<void (int)> onTab;                 // a tab by its place (0: Set)
    std::function<void (sl::ui::Theme)> onTheme;     // View > Theme
    std::function<void()> onStageKey;                // Stage mode up or away, as F12

    void showAbout()
    {
        if (session.stageUp) return;   // (no box over a show)
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new AboutBox());
        o.dialogTitle = "About Hedron";
        o.dialogBackgroundColour = colours::bg;
        o.useNativeTitleBar = true;
        o.resizable = false;
        if (auto* box = o.launchAsync()) useDarkTitleBar (*box);
    }

    /** Full screen. The Mac: the window's own (as its green button and Ctrl+Cmd+F), in a space of its own. Windows:
        as it was, Hedron's editor in a window of its own over the screen (JUCE's full screen there is only a
        maximised window); the editor says (editorFullScreen, toggleEditorFullScreen). */
    void toggleFullScreen()
    {
       #if JUCE_MAC
        // (a click-through run doesn't take the screen from whoever sits at the computer: it only notes it, unless
        // HEDRON_APP_REAL_FULLSCREEN is set)
        if (pretendFullScreen) { getProperties().set ("scriptedFullScreen", ! (bool) getProperties()["scriptedFullScreen"]); return; }
        setFullScreen (! isFullScreen());
       #else
        if (toggleEditorFullScreen) toggleEditorFullScreen();
       #endif
    }
    bool fullScreenNow() const
    {
       #if JUCE_MAC
        if (pretendFullScreen) return (bool) getProperties()["scriptedFullScreen"];
        return isFullScreen();
       #else
        return editorFullScreen && editorFullScreen();
       #endif
    }
    std::function<void()> toggleEditorFullScreen;
    std::function<bool()> editorFullScreen;
    const bool pretendFullScreen = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT", {}).isNotEmpty()
                                && juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_REAL_FULLSCREEN", {}).isEmpty();

    /** View > UI size, in percent (100: as made). */
    int uiSize() const { return juce::roundToInt (juce::Desktop::getInstance().getGlobalScaleFactor() * 100.0f); }
    /** Is the window's layout still as wide as it needs at that size on this screen? (Up to 130 % always, as ever.) */
    bool uiSizeFits (int percent) const
    {
        if (percent <= 130) return true;
        const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
        if (d == nullptr) return false;
        const auto area = d->userArea.toFloat() * (juce::Desktop::getInstance().getGlobalScaleFactor() * 100.0f / (float) percent);
        return area.getWidth() >= (float) minWidth && area.getHeight() >= (float) minHeight;
    }
    /** The next smaller (-1) or bigger (+1) size. */
    void stepUiSize (int by)
    {
        const auto at = std::find (std::begin (uiSizes), std::end (uiSizes), uiSize());
        const int i = at != std::end (uiSizes) ? (int) (at - std::begin (uiSizes)) + by : 1;
        if (i >= 0 && i < (int) std::size (uiSizes) && uiSizeFits (uiSizes[i])) setUiSize (uiSizes[i]);
    }
    void setUiSize (int percent)
    {
        if (std::find (std::begin (uiSizes), std::end (uiSizes), percent) == std::end (uiSizes) || percent == uiSize()) return;
        session.settings.setUiScale (percent / 100.0);
        juce::Desktop::getInstance().setGlobalScaleFactor ((float) percent / 100.0f);
        // the window stays as many points big, which is more or less of the screen now: it has to fit on it
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainWindow> (this)] { if (safe != nullptr) safe->fitToScreen(); });
    }

    /** The window fits the screen it's on: no smaller than the layout needs (a smaller screen than that: the screen),
        no bigger than the screen. (At the first start on a small screen the UI size is 90 % already, see
        HedronApp::initialise.) */
    void fitToScreen()
    {
        if (isFullScreen() || isMinimised()) return;
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
        if (display == nullptr) display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        if (display == nullptr) return;
        const int titleBar = getPeer() != nullptr ? getPeer()->getFrameSize().getTop() : 0;
        auto area = display->userArea.withTrimmedTop (titleBar);
        setResizeLimits (juce::jmin (minWidth, area.getWidth()), juce::jmin (minHeight, area.getHeight()), 4000, 3000);
        auto r = getBounds();
        r.setSize (juce::jlimit (getConstrainer()->getMinimumWidth(), area.getWidth(), r.getWidth()),
                   juce::jlimit (getConstrainer()->getMinimumHeight(), area.getHeight(), r.getHeight()));
        r = r.constrainedWithin (area);
        if (r != getBounds()) setBounds (r);
    }

private:
    // The menus' keys: the Mac shows a command's key next to it (from an ApplicationCommandManager, its only
    // way), Windows the text each item carries. The keys themselves are the window's (AppSession::keyPressed, the
    // editor's keyPressed); the Mac's menu only answers the ones nothing in the window took.
    enum { cmdSettings = 60, cmdStage = 61, cmdFullScreen = 62, cmdTerminal = 63, cmdPlain = 64, cmdTab = 70, cmdUiSize = 1000 };
    juce::ApplicationCommandManager commands;
    std::map<int, juce::KeyPress> menuKeys;

    void registerKeys()
    {
        const auto cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
        auto key = [this] (int id, const juce::String& name, juce::KeyPress k)
        {
            menuKeys[id] = k;
            juce::ApplicationCommandInfo info (id);
            info.setInfo (name, {}, "Hedron", 0);
            info.addDefaultKeypress (k.getKeyCode(), k.getModifiers());
            commands.registerCommand (info);
        };
        key (1, "New set", { 'n', cmd, 0 });
        key (2, "Open set", { 'o', cmd, 0 });
        key (3, "Save", { 's', cmd, 0 });
        key (4, "Save as", { 's', cmd | shift, 0 });
        key (20, "Undo", { 'z', cmd, 0 });
        key (21, "Redo", { 'z', cmd | shift, 0 });
        key (30, "Play / stop", { juce::KeyPress::spaceKey, 0, 0 });
        key (31, "Previous song", { juce::KeyPress::pageUpKey, 0, 0 });
        key (32, "Next song", { juce::KeyPress::pageDownKey, 0, 0 });
        key (cmdSettings, "Settings", { ',', cmd, 0 });
        key (cmdStage, "Stage mode", { juce::KeyPress::returnKey, cmd, 0 });
        for (int i = 1; i <= 9; ++i) key (cmdTab + i, "Tab " + juce::String (i), { '0' + i, cmd, 0 });
       #if JUCE_MAC
        key (cmdFullScreen, "Full screen", { 'f', cmd | juce::ModifierKeys::ctrlModifier, 0 });
       #else
        key (cmdFullScreen, "Full screen", { juce::KeyPress::F11Key, 0, 0 });
       #endif
    }

    /** A menu item with its key shown, if it has one. Its text stays the item's own (the scripts pick by it). */
    void addItem (juce::PopupMenu& menu, int id, const juce::String& text, bool enabled = true, bool ticked = false)
    {
        juce::PopupMenu::Item item (text);
        item.itemID = id;
        item.isEnabled = enabled;
        item.isTicked = ticked;
        if (const auto k = menuKeys.find (id); k != menuKeys.end())
        {
           #if JUCE_MAC
            item.commandManager = &commands;
           #endif
            item.shortcutKeyDescription = keys::describe (k->second);
        }
        menu.addItem (std::move (item));
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        const auto name = "Hedron - " + session.setName() + (session.looksDirty() ? " *" : "");
        if (name != getName()) setName (name);
    }

    AppSession& session;
    Shell shell;
};

//==============================================================================
class HedronApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JucePlugin_Name; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    // one Hedron at a time, except a test run with its own settings (HEDRON_APP_SETTINGS) or a scripted run
    // (HEDRON_APP_SCRIPT): those neither hand their set to a Hedron that's already open nor take one from the next
    bool moreThanOneInstanceAllowed() override
    {
        return juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SETTINGS", {}).isNotEmpty()
            || juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT", {}).isNotEmpty();
    }

    void initialise (const juce::String&) override
    {
        sl::runningAsApp() = true;   // before any of Hedron's window is made: its texts say "the cursor", not "REAPER's cursor"
        // the demo's songs are in the app (Try the demo): by their file's name
        setDemoMedia ([] (const juce::String& fileName, juce::MemoryBlock& data)
        {
            for (int i = 0; i < DemoData::namedResourceListSize; ++i)
                if (fileName == DemoData::originalFilenames[i])
                {
                    int size = 0;
                    if (const auto* bytes = DemoData::getNamedResource (DemoData::namedResourceList[i], size)) { data.replaceAll (bytes, (size_t) size); return true; }
                }
            return false;
        });
        // developer aid, the scripted click-through (HEDRON_APP_SCRIPT, see below): the focus without being in front,
        // from the first thing the message loop does (before the Set tab opens the setup steps and asks for it)
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT", {}).isNotEmpty())
            juce::MessageManager::callAsync ([this]
            {
                AppScript::ownKeyboard();
                if (window != nullptr) if (auto* peer = window->getPeer()) peer->handleFocusGain();
            });
        // The runs that play the app by themselves (the script, the play test, the stress run, the pictures) never send
        // MIDI to a device that is plugged into the computer: a real Helix or lights box mustn't get a test set's
        // changes. From before the first set is opened (the set of the last run, one given on the command line); only
        // devices that appear during the run (the script's made-up ones) can be sent to.
        for (const auto* aid : { "HEDRON_APP_SCRIPT", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS", "HEDRON_APP_SNAPSHOTS" })
            if (juce::SystemStats::getEnvironmentVariable (aid, {}).isNotEmpty() && ! midiOutputGuard())
            {
                juce::StringArray real;
                for (const auto& d : juce::MidiOutput::getAvailableDevices()) real.add (d.identifier);
                midiOutputGuard() = [real] (const juce::MidiDeviceInfo& d) { return ! real.contains (d.identifier); };
            }
        processor.reset (dynamic_cast<HedronProcessor*> (juce::createPluginFilterOfType (juce::AudioProcessor::wrapperType_Standalone).release()));
        jassert (processor != nullptr);
        session = std::make_unique<AppSession> (*processor);

        hooks.createSetTab = [this] (HedronProcessor&) -> juce::Component*
        {
            auto* page = new SetPage (*session);
            setPage = page;
            // (the old interface built again, the tube up: the tube's sheets stay the ones that open)
            if (auto* t = window != nullptr ? window->getShell().tubeView() : nullptr) t->frontend().takeSessionCallsAgain();
            return page;
        };
        // the Mixer tab: the place's X32 / XR18 (before Help)
        hooks.createMixerTab = [this] (HedronProcessor&) -> juce::Component*
        {
            auto* page = new MixerPage (*session);
            mixerPage = page;
            return page;
        };
        // a sheet over the Set tab keeps the keys wherever the keyboard focus is (Space mustn't start the set under it)
        hooks.keyPressed = [this] (const juce::KeyPress& k)
        {
            // Stage mode has the keys while it's up, wherever the keyboard focus is (F11 and F12 are the window's)
            if (stage != nullptr) return stage->keyPressed (k);
            if (setPage != nullptr && setPage->sheetTitle().isNotEmpty()) return setPage->keyToSheet (k);
            // Cmd+, (Ctrl+,): Setup, the Mac's Settings key (the Mac's menu has it too; Windows' menu bar has no keys)
            if (keys::isSettingsKey (k)) { if (! session->stageUp && session->onShowSetup) { showSetTab(); session->onShowSetup(); } return true; }
            return session->keyPressed (k);
        };
        // Stage mode in the app: its own screen; play, stop and the song jumps by the session's one set of rules
        hooks.createStage = [this] (HedronProcessor& p) -> juce::Component*
        {
            // with the tube on, the tube draws Stage mode itself: the editor holds a stand-in
            if (window != nullptr && window->getShell().tubeOn()) stage = new TubeStageHost (*session, window->getShell());
            else stage = new AppStage (*session, p);
            return stage.getComponent();
        };
        hooks.stageShown = [this] (bool up)
        {
            if (window != nullptr) window->getShell().setStage (up);
            if (window != nullptr && window->getShell().tubeOn())
            {
                // the tube's Stage mode is the window's own picture: the window goes full screen (the editor's own full
                // screen would show the editor, which is out of sight), and back when it goes
                if (quitting) return;
                const bool make = up && stageFullScreen() && ! window->isFullScreen(), back = ! up && stageMadeFull;
                if (! make && ! back) return;
                stageMadeFull = make;
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainWindow> (window.get()), make] { if (safe != nullptr) safe->setFullScreen (make); });
                return;
            }
            // Stage mode takes the whole screen by itself (Set menu: it can be switched off), and gives it back when
            // it goes; a window that was full screen already stays so
            auto* full = dynamic_cast<HedronEditor*> (editor.get());
            if (full == nullptr || quitting) return;
            const bool windowFull = window != nullptr && window->fullScreenNow();
            const bool make = up && stageFullScreen() && ! full->isFullScreen() && ! windowFull, back = ! up && stageMadeFull;
            if (! make && ! back) return;
            stageMadeFull = make;
            // (after this click or key has finished: the content moves to another window)
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HedronEditor> (full), make]
            {
                if (safe != nullptr) safe->showFullScreen (make);
            });
        };
        hooks.canLeaveStage = [this] { return ! session->isPlaying(); };
        hooks.stage = [this] (HedronProcessor::StageCommand c)
        {
            using Cmd = HedronProcessor::StageCommand;
            switch (c)
            {
                case Cmd::PlayStop: session->togglePlay(); return true;
                case Cmd::Play:     session->play(); return true;
                case Cmd::Stop:     session->stop(); return true;
                case Cmd::NextSong: session->stepSong (+1); return true;
                case Cmd::PrevSong: session->stepSong (-1); return true;
                case Cmd::Panic:    session->panic(); return true;
                case Cmd::SeekPart: break;
            }
            return false;
        };
        hooks.stageGoToSong = [this] (int showSong)
        {
            // the setlist's song as a song of the set
            const auto songs = songsOf (session->set());
            for (int i = 0; i < (int) songs.size(); ++i)
                if (session->showSong (i) == showSong) { session->goToSong (i); return true; }
            return false;
        };
        // developer aid: HEDRON_APP_PLUGIN_STAGE=1 shows the plugin's Stage mode in the app (to compare it with the plugin's)
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLUGIN_STAGE", {}).isNotEmpty())
            hooks.createStage = nullptr, hooks.stage = nullptr, hooks.stageGoToSong = nullptr;
        hooks.songSounds = [this]
        {
            if (! session->isPlaying()) return false;
            const auto v = session->stageView();
            return v.song >= 0 && v.songTime >= 0.0 && ! v.soundOver;
        };
        hooks.placeName = [this] { return session->placeChosen() ? session->layout().name : juce::String(); };
        hooks.useRigHere = [this] (const juce::String& rig) { session->setPlaceRig (rig); };
        hooks.removeLeftoverSong = [this] (int song) { return session->removeLeftoverSong (song); };
        hooks.setSongColours = [this] (int song, const SongPalette& p) { session->setShowSongColours (song, p); };
        hooks.rigRenamed = [this] (const juce::String& from, const juce::String& to) { session->placesRigRenamed (from, to); };
        hooks.placeRigMissing = [this] { return session->placeRigMissing(); };
        hooks.trimsHere = [this] (const sl::Trims& t) { session->setPlaceTrims (t); };
        hooks.uiSize = [] { return juce::roundToInt (juce::Desktop::getInstance().getGlobalScaleFactor() * 100.0f); };
        hooks.stepUiSize = [this] (int by) { if (window != nullptr) window->stepUiSize (by); };
        hooks.lightsDevice = [this] { return session->engine.lightsDevice(); };
        hooks.setLightsDevice = [this] (const juce::String& d) { session->engine.setLightsDevice (d); };
        // (the header's More button is gone: the light show's setup is the Lights tab. What it had saved goes.)
        session->settings.file().removeValue ("showMore");
        hooks.lightsConnected = [this] { return session->engine.connectedOutput (session->engine.lightsDevice()).isNotEmpty(); };
        hooks.showDevices = [this]
        {
            // (with the tube on: the tube's Setup, at the devices)
            if (auto* t = window != nullptr ? window->getShell().tubeView() : nullptr) { sl::tube::openSetup (t->frontend(), 3); return; }
            if (setPage != nullptr) { showSetTab(); if (session->onShowSetup) session->onShowSetup(); setPage->openSheet ("setup", 3); }
        };
        processor->appHooks = &hooks;

        session->start();
        openFromCommandLine (getCommandLineParameterArray());

        // developer aid: HEDRON_APP_THEME=glass shows this run in the Glass theme without changing the saved choice
        // (the very first start on this computer: asked which look, once the window is there)
        const bool firstStart = ! sl::ui::themePicked() && ! session->settings.setupDone() && session->settings.recentSets().isEmpty()
                             && session->settings.windowState().isEmpty();
        const auto themeWas = uiSettings().getValue ("theme");
        const bool glassRun = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_THEME", {}) == "glass";
        if (glassRun) uiSettings().setValue ("theme", "glass");
        applyUiSize();
        editor.reset (processor->createEditorAndMakeActive());
        if (glassRun) uiSettings().setValue ("theme", themeWas);
        editor->setResizable (true, false);   // the window resizes it; no corner grip inside
        window = std::make_unique<MainWindow> (*session, *editor);
        window->getShell().appKeys = hooks.keyPressed;
        // the tube is the interface the app starts with; the View menu and its Leave button go to the old one (kept).
        // HEDRON_APP_TUBE=1 or =0 says it for one run. The developer aids click through the old one unless they ask.
        bool developerAid = false;
        for (const auto* aid : { "HEDRON_APP_SCRIPT", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS", "HEDRON_APP_SNAPSHOTS", "HEDRON_APP_SHOT" })
            developerAid = developerAid || juce::SystemStats::getEnvironmentVariable (aid, {}).isNotEmpty();
        window->getShell().onTubeChanged = [] { uiSettings().setValue ("tubeUi", false); uiSettings().saveIfNeeded(); };
        window->getShell().classicBusy = [this] { return setPage != nullptr && setPage->sheetTitle().isNotEmpty(); };
        window->getShell().onClassicShown = [this] { showSetTab(); };
        window->getShell().classicSheet = [this] (std::unique_ptr<Sheet> s) { if (setPage != nullptr) setPage->open (std::move (s)); };
        if (const auto t = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TUBE", {}); t.isNotEmpty() ? t != "0" : uiSettings().getBoolValue ("tubeUi", ! developerAid))
        {
            window->getShell().setTube (true);
            // the first start with the tube on: the tube's Setup instead of the old Set tab's (which opens it a moment
            // before this; not for the developer's pictures)
            if (! session->settings.setupDone() && juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_SHOT", {}).isEmpty())
                juce::MessageManager::callAsync ([this, ask = firstStart && ! developerAid]
                {
                    auto* t = window != nullptr ? window->getShell().tubeView() : nullptr;
                    if (t == nullptr || session->settings.setupDone()) return;
                    if (setPage != nullptr && setPage->sheetTitle().isNotEmpty()) setPage->closeSheet();
                    auto setup = [this] { if (auto* now = window != nullptr ? window->getShell().tubeView() : nullptr) sl::tube::openSetup (now->frontend(), 0); };
                    if (ask) sl::tube::openThemeQuestion (t->frontend(), setup); else setup();   // (which theme? first)
                });
        }
        // developer aid: HEDRON_TUBE_SHOT=<file.png> writes a picture of the tube and quits (TubeView.cpp); with
        // HEDRON_APP_DEMO=1 the made-up set and the demo rig's lights are on it, HEDRON_TUBE_SIZE=<w>x<h> is the window
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_SHOT", {}).isNotEmpty())
        {
            if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_DEMO", {}).isNotEmpty())
            {
                loadDemoSet (juce::File (juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_SHOT", {})).getParentDirectory());
                if (processor->readShow ([] (const Show& sh) { return sh.fixtures.empty(); }))
                {
                    const auto rig = Show::demoRig();
                    processor->editShow ([&rig] (Show& sh) { sh.types = rig.types; sh.fixtures = rig.fixtures; }, true);
                }
            }
            if (const auto size = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_SIZE", {}), "x", {}); size.size() == 2)
                window->setBoundsConstrained (window->getBounds().withSize (size[0].getIntValue(), size[1].getIntValue()));
            // (a first start opens Setup, which the old interface has: closed, so the picture is the tube's)
            for (const int ms : { 50, 400, 900 })
                juce::Timer::callAfterDelay (ms, [this] { if (setPage != nullptr) setPage->closeSheet(); });
        }
        window->stageFullScreen = [this] { return stageFullScreen(); };
        window->setStageFullScreen = [this] (bool on) { session->settings.setStageFullScreen (on); };
        // the View menu: the tabs, Stage mode and full screen as their keys do them
        auto tabsNow = [this] { return appTabs(); };
        window->tabNames = [this, tabsNow]
        {
            juce::StringArray names;
            if (window->getShell().tubeOn())
            {
                for (int i = 0; i < sl::tube::Frontend::numTabs; ++i) names.add (sl::tube::Frontend::tabName (i));
                return names;
            }
            if (auto* tabs = tabsNow())
                for (int i = 0; i < tabs->getNumTabs(); ++i)
                    if (auto* b = tabs->getTabbedButtonBar().getTabButton (i))
                    {
                        const auto name = b->getTitle().fromFirstOccurrenceOf (" ", false, false);   // "F1 SET": Set
                        names.add (name.substring (0, 1) + name.substring (1).toLowerCase());
                    }
            return names;
        };
        window->onTab = [this, tabsNow] (int i) { if (auto* t = window->getShell().tubeView()) { t->frontend().setTab (i); return; } if (auto* tabs = tabsNow(); tabs != nullptr && i < tabs->getNumTabs()) tabs->setCurrentTabIndex (i); };
        window->onTheme = [this] (sl::ui::Theme t) { if (auto* e = dynamic_cast<HedronEditor*> (editor.get())) e->setTheme (t); };
        window->onStageKey = [this] { if (auto* e = dynamic_cast<HedronEditor*> (editor.get())) e->pressKey (juce::KeyPress (juce::KeyPress::F12Key)); };
        window->getShell().stageKey = window->onStageKey;
        window->getShell().onTheme = window->onTheme;
        window->getShell().uiSize = [this] { return window != nullptr ? window->uiSize() : 100; };
        window->getShell().setUiSize = [this] (int percent) { juce::MessageManager::callAsync ([this, percent] { if (window != nullptr) window->setUiSize (percent); }); };
        window->getShell().uiSizes = [this]
        {
            std::vector<int> fit;
            for (const int pc : MainWindow::uiSizes) if (window != nullptr && window->uiSizeFits (pc)) fit.push_back (pc);
            return fit;
        };
        window->toggleEditorFullScreen = [this] { if (auto* e = dynamic_cast<HedronEditor*> (editor.get())) e->pressKey (juce::KeyPress (juce::KeyPress::F11Key)); };
        window->editorFullScreen = [this] { auto* e = dynamic_cast<HedronEditor*> (editor.get()); return e != nullptr && e->isFullScreen(); };
       #if JUCE_MAC
        // the Full button and F11: the window's own full screen on the Mac (Windows keeps the editor's, see MainWindow)
        hooks.toggleFullScreen = [this] { if (window != nullptr) window->toggleFullScreen(); };
        hooks.isFullScreen = [this] { return window != nullptr && window->fullScreenNow(); };
       #endif
        window->onShowFoot = [this]
        {
            if (session->stageUp) return;
            if (auto* t = window->getShell().tubeView()) { sl::tube::openFootSwitch (t->frontend()); return; }
            if (setPage == nullptr) return;
            showSetTab();
            setPage->openSheet ("foot");
        };
        // stopping while the Timeline tab is in front is editing: back to where PLAY started
        session->editingTimeline = [this]
        {
            auto* tabs = setPage != nullptr ? setPage->findParentComponentOfClass<juce::TabbedComponent>() : nullptr;
            return tabs != nullptr && tabs->getCurrentTabName().containsIgnoreCase ("TIMELINE");
        };

        // (not in a run that clicks through the app by itself: `theme picker` in a script shows it)
        bool byItself = glassRun;
        for (const auto* name : { "HEDRON_APP_SCRIPT", "HEDRON_APP_SNAPSHOTS", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS" })
            byItself = byItself || juce::SystemStats::getEnvironmentVariable (name, {}).isNotEmpty();
        if (firstStart && ! byItself && ! window->getShell().tubeOn())
            if (auto* e = dynamic_cast<HedronEditor*> (editor.get())) e->showThemePicker();

        const auto shots = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SNAPSHOTS", {});
        if (shots.isNotEmpty()) juce::Timer::callAfterDelay (1500, [this, shots] { runSnapshots (juce::File (shots)); });
        // developer aid: HEDRON_APP_SCRIPT=<file> clicks through the app from a list of steps (AppScript.h), then quits
        if (const auto steps = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT", {}); steps.isNotEmpty() && shots.isEmpty())
        {
            juce::Timer::callAfterDelay (1500, [this, steps]
            {
                if (window == nullptr) return;
                // HEDRON_APP_DEMO / HEDRON_APP_IMPORT: the set to start with (the script's own `demo` and `import` do the same)
                const juce::File tmp (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_TMP", juce::File (steps).getParentDirectory().getFullPathName()));
                if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_DEMO", {}).isNotEmpty()) loadDemoSet (tmp);
                if (const auto rpp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_IMPORT", {}); rpp.isNotEmpty()) session->importReaperFile (juce::File (rpp));
                ScriptHost host { *session, window->getShell(),
                                  [this] { return setPage != nullptr ? setPage->sheetTitle() : juce::String(); },
                                  [this] (const juce::File& folder) { loadDemoSet (folder); },
                                  [this] (int failedSteps) { setApplicationReturnValue (failedSteps == 0 ? 0 : 1); quitting = true; quit(); },
                                  [this] (bool on) -> sl::tube::TubeView* { window->getShell().setTube (on); return window->getShell().tubeView(); } };
                script = std::make_unique<AppScript> (std::move (host), juce::File (steps));
            });
            return;
        }
        if (const auto secs = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYTEST", {}); secs.isNotEmpty() && shots.isEmpty())
            juce::Timer::callAfterDelay (1000, [this, secs] { runPlayTest (secs.getDoubleValue()); });
        // developer aid: HEDRON_APP_STRESS=<seconds> plays the opened set with jumps and measures (see AppStress.h)
        if (const auto secs = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_STRESS", {}); secs.isNotEmpty() && shots.isEmpty())
            stress = std::make_unique<StressRun> (*session, *processor, window->getShell(), [this] { stress = nullptr; quitting = true; quit(); }, secs.getDoubleValue());
    }

    /** Developer aid: HEDRON_APP_PLAYTEST=<seconds> with HEDRON_APP_IMPORT=<project.RPP> (a copy) plays the set on the
        real audio device from HEDRON_APP_PLAYFROM (seconds, default 0), quietly (HEDRON_APP_TESTGAIN, default 0.05),
        logs the device, CPU, dropouts, output levels and how often the lights' picture changed to
        HEDRON_APP_PLAYTEST_LOG (default /tmp/hedron-playtest.log), then quits. */
    void runPlayTest (double seconds)
    {
        if (session == nullptr) return;
        if (const auto rpp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_IMPORT", {}); rpp.isNotEmpty())
            session->importReaperFile (juce::File (rpp));
        session->engine.testGain.store ((float) juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TESTGAIN", "0.05").getDoubleValue());
        const double from = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYFROM", "0").getDoubleValue();
        auto log = std::make_shared<juce::String>();
        // HEDRON_APP_MOVESONG=<from>,<to> (places counted from 0): moves a song first, takes it back and does it again
        // (the one undo step), and logs the set's and the setlist's order each time
        if (const auto move = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_MOVESONG", {}), ",", {}); move.size() == 2)
        {
            auto orders = [this]
            {
                juce::String text = "set:";
                for (const auto& sg : songsOf (session->set()))
                    text << " [" << sg.name << " " << juce::String (sg.start, 2) << ", " << juce::String (session->set().tempo.bpmAt (sg.start + 0.001), 1) << " bpm, bar "
                         << barText (session->set().tempo, sg.start, sg.start + 0.001) << " / " << barText (session->set().tempo, sg.start, sg.start + 20.0) << "]";
                text << "  setlist:";
                for (const auto& name : processor->readShow ([] (const sl::Show& sh) { juce::StringArray n; for (const auto& so : sh.songs) n.add (so.name + " r" + juce::String (so.region)); return n; }))
                    text << " [" << name << "]";
                return text + "\n";
            };
            *log << "before    " << orders();
            const bool moved = session->moveSong (move[0].getIntValue(), move[1].getIntValue());
            *log << (moved ? "moved     " : "NOT moved ") << orders();
            for (const auto& line : session->moveCheck) *log << "  to check: " << line << "\n";
            session->undo();
            *log << "undo      " << orders();
            session->redo();
            *log << "redo      " << orders();
        }
        auto& dm = session->engine.devices();
        if (auto* d = dm.getCurrentAudioDevice())
            *log << "device " << d->getName() << " (" << d->getTypeName() << "), " << d->getCurrentSampleRate() << " Hz, buffer "
                 << d->getCurrentBufferSizeSamples() << ", outputs " << d->getActiveOutputChannels().countNumberOfSetBits()
                 << ", output latency " << d->getOutputLatencyInSamples() << " samples\n";
        else
            *log << "no audio device open\n";
        // (the play test plays on across the songs: every song goes on into the next)
        session->edit ("Play test: every song goes on", [] (ShowSet& s) { for (const auto& m : s.markers) if (m.region) s.optionsFor (m.number).goOn = true; });
        juce::Timer::callAfterDelay (800, [this, from] { auto& r = processor->getReaper(); r.seek (from); r.play(); });
        auto ticks = std::make_shared<int> (0);
        auto frames = std::make_shared<int> (0);
        auto lastHash = std::make_shared<juce::int64> (0);
        auto cpuMax = std::make_shared<double> (0.0);
        auto peaks = std::make_shared<std::vector<float>>();
        auto tick = std::make_shared<std::function<void()>>();
        const int total = (int) (seconds * 20.0);
        *tick = [this, log, ticks, frames, lastHash, cpuMax, peaks, tick, total]
        {
            if (session == nullptr) return;
            auto& dm = session->engine.devices();
            *cpuMax = std::max (*cpuMax, dm.getCpuUsage());
            const auto p = session->player.takePeaks();
            if (peaks->size() < p.size()) peaks->resize (p.size(), 0.0f);
            for (size_t i = 0; i < p.size(); ++i) (*peaks)[i] = std::max ((*peaks)[i], p[i]);
            sl::DmxFrame f;
            processor->getPreviewFrame (f);
            juce::int64 h = 0;
            for (auto v : f) h = (juce::int64) ((juce::uint64) h * 31u + (juce::uint64) v);   // (wraps: a hash)
            if (h != *lastHash) { ++*frames; *lastHash = h; }
            // HEDRON_APP_PLAYTEST_RESTARTS=1: every second and a half the interface is closed for 0.3 s while it plays
            // and opened again (the audio callback, the stand-in clock and the start of a device meet here)
            if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYTEST_RESTARTS", {}).isNotEmpty())
            {
                if (*ticks % 30 == 20) dm.closeAudioDevice();
                if (*ticks % 30 == 26)
                {
                    dm.restartLastAudioDevice();
                    *log << "interface closed and opened again, now at " << juce::String (session->position(), 3) << " s, stand-in blocks so far "
                         << session->engine.idleBlocksRun() << "\n";
                }
            }
            if (++*ticks < total + 16) { juce::Timer::callAfterDelay (50, *tick); return; }
            const auto t = processor->getReaper().transport();
            processor->getReaper().stop();
            *log << "played to " << juce::String (t.playPosition, 3) << " s, transport " << (t.playing ? "playing" : "stopped") << "\n";
            *log << "CPU max " << juce::String (*cpuMax * 100.0, 1) << " %\n";
            if (auto* d = dm.getCurrentAudioDevice()) *log << "dropouts (xruns) " << d->getXRunCount() << "\n";
            *log << "lights picture changed " << *frames << " times\n";
            *log << "stand-in clock (no audio callbacks) ran " << session->engine.idleBlocksRun() << " blocks\n";
            *log << "output peaks:";
            for (auto v : *peaks) *log << " " << juce::String (v, 3);
            *log << "\n";
            juce::File (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYTEST_LOG", "/tmp/hedron-playtest.log")).replaceWithText (*log);
            quitting = true;
            quit();
        };
        juce::Timer::callAfterDelay (1000, *tick);
    }

    void shutdown() override
    {
        stress = nullptr;
        script = nullptr;
        window = nullptr;
        if (editor != nullptr) processor->editorBeingDeleted (editor.get());
        editor = nullptr;
        if (processor != nullptr) processor->appHooks = nullptr;
        session = nullptr;
        processor = nullptr;
    }

    void systemRequestedQuit() override
    {
        if (session == nullptr || quitting) { quit(); return; }
        if (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0) return;   // a question is already up
        auto close = [this]
        {
            session->stop();
            session->askToSave ([this] { quitting = true; quit(); });
        };
        // a slip on the window's close button or Cmd/Alt+Q mid-song mustn't end the show
        if (session->isPlaying())
        {
            sl::app::Boxes::ask (juce::MessageBoxOptions()
                                              .withIconType (juce::MessageBoxIconType::WarningIcon)
                                              .withTitle ("The set is playing")
                                              .withMessage ("Closing Hedron stops the sound, the MIDI and the lights.")
                                              .withButton ("Keep playing", 0).withButton ("Stop and close", 1).withButton ("Cancel", 0),
                                          [this, close] (int result) { if (result == 1 && session != nullptr) close(); });
            return;
        }
        close();
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (window != nullptr) window->toFront (true);
        openFromCommandLine (juce::StringArray::fromTokens (commandLine, true));
    }

private:
    void openFromCommandLine (const juce::StringArray& args)
    {
        for (const auto& arg : args)
        {
            const auto path = arg.unquoted();
            if (path.isEmpty() || path.startsWith ("-")) continue;
            const auto f = juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File::getCurrentWorkingDirectory().getChildFile (path);
            if (f.isDirectory() && setInFolder (f) != juce::File()) { session->askToSave ([this, f] { session->openSetFile (f); }); return; }   // a set folder
            if (! f.existsAsFile()) continue;
            if (f.hasFileExtension ("hedronset")) { session->askToSave ([this, f] { session->openSetFile (f); }); return; }
            if (f.hasFileExtension ("rpp")) { session->askToSave ([this, f] { session->importReaperFile (f); }); return; }
        }
    }

    /** Developer aid: HEDRON_APP_SNAPSHOTS=<folder> renders the app's own screens to PNGs and quits. With
        HEDRON_APP_DEMO=1 a small made-up set is loaded first (its sounds are written into the folder). */
    void runSnapshots (juce::File dir)
    {
        dir.createDirectory();
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_DEMO", {}).isNotEmpty()) loadDemoSet (dir);
        // HEDRON_APP_IMPORT=<project.RPP>: a real REAPER set instead (import it from a copy: the app autosaves next to it)
        if (const auto rpp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_IMPORT", {}); rpp.isNotEmpty() && session != nullptr)
            session->importReaperFile (juce::File (rpp));
        if (const auto move = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_MOVESONG", {}), ",", {}); move.size() == 2 && session != nullptr)
            session->moveSong (move[0].getIntValue(), move[1].getIntValue());
        struct Shot { juce::String name, sheet; int step; };
        auto shots = std::make_shared<std::vector<Shot>> (std::vector<Shot> {
            { "app-0-as-it-starts", "-", 0 }, { "app-1-set", "", 0 }, { "app-2-setup-1-interface", "setup", 0 }, { "app-2-setup-2-place", "setup", 1 },
            { "app-2-setup-3-set", "setup", 2 }, { "app-2-setup-4-devices", "setup", 3 }, { "app-2-setup-5-try", "setup", 4 }, { "app-3-gig-check", "gig", 0 },
            { "app-3-gig-check-before-play", "gig", 1 }, { "app-4-place", "layout", 0 }, { "app-5-pad", "pad", 0 }, { "app-6-midi-changes", "midi", 0 },
            { "app-7-import-report", "report", 0 }, { "app-7-song-settings", "song", 0 }, { "app-7-new-song", "newsong", 0 },
            { "app-8-foot-switch", "foot", 0 },
            // the Timeline tab in Show mode: a Helix lane with changes close together, and count-ins
            { "app-8-timeline-show", "timeline", 0 },
            // Stage mode: standing still, playing (HEDRON_APP_PLAYFROM seconds into the set, default 75), locked, and with the interface gone
            { "app-9-stage", "stage", 0 }, { "app-9-stage-playing", "stage-play", 0 }, { "app-9-stage-locked", "stage-lock", 0 }, { "app-9-stage-no-sound", "stage-nosound", 0 },
            // the Lights tab's chart reader (Patch) with HEDRON_APP_CHART=<a picture of a DMX chart> (in both themes)
            { "app-10-chart-reader", "chart", 0 },
            // the Lights tab on each section (with HEDRON_APP_DEMO the demo rig's lights are put into the set's light show first)
            { "app-11-lights-patch", "lights", 0 }, { "app-11-lights-layout", "lights", 1 }, { "app-11-lights-calibrate", "lights", 2 },
            { "app-11-lights-midi", "lights", 3 },
            // the Mixer tab with the made-up X32 (127.0.0.1): no mixer yet, MAIN, an in-ear mix, Aux / FX, then Stage mode's MIXES
            { "app-12-mixer-none", "mixer-none", 0 }, { "app-12-mixer-main", "mixer", 0 }, { "app-12-mixer-iem", "mixer", 1 },
            { "app-12-mixer-aux-fx", "mixer-aux", 1 }, { "app-12-stage-mixes", "mixer-stage", 2 },
            // a set with two rigs (the demo rig and a copy, "Club"): a look of mine that follows the rig, one that stays
            // as made (Show tab, the library), and the rig picker (Lights > Patch)
            { "app-13-rigs-look-follows", "rigs-look", 0 }, { "app-13-rigs-look-made", "rigs-look", 1 }, { "app-13-rigs-patch", "rigs-patch", 0 } });
        // HEDRON_APP_SNAPSHOT_ONLY=<name>,<name>...: only the pictures whose names start with one of these ("app-1-set,app-11")
        if (const auto only = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SNAPSHOT_ONLY", {}), ",", {}); ! only.isEmpty())
            shots->erase (std::remove_if (shots->begin(), shots->end(), [&only] (const Shot& sh)
            {
                for (const auto& o : only) if (sh.name.startsWith (o.trim())) return false;
                return true;
            }), shots->end());
        // HEDRON_APP_OFFER=<name>: an interface "plugged in", for the picture of the bar that offers its place
        if (const auto offer = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_OFFER", {}); offer.isNotEmpty() && session != nullptr)
            session->engine.plugFakeInterface (offer, true);
        auto next = std::make_shared<std::function<void (size_t)>>();
        *next = [this, dir, shots, next] (size_t i)
        {
            if (window == nullptr) return;
            if (i >= shots->size()) { quitting = true; quit(); return; }
            const auto shot = (*shots)[i];
            if (shot.sheet == "chart")
            {
                const juce::File chartFile (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_CHART", {}));
                if (chartFile.existsAsFile()) snapshotChartReader (dir, shot.name, chartFile, [next, i] { (*next) (i + 1); });
                else (*next) (i + 1);
                return;
            }
            if (shot.sheet.startsWith ("stage"))
            {
                if (setPage != nullptr) setPage->closeSheet();
                for (auto* c : editor->getChildren())
                    if (auto* content = dynamic_cast<EditorContent*> (c)) content->setStage (true);
                session->engine.testGain.store ((float) juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TESTGAIN", "0.05").getDoubleValue());
                if (shot.sheet == "stage-play")
                {
                    session->seek (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYFROM", "75").getDoubleValue());
                    session->play();
                }
                if (shot.sheet == "stage-lock" && stage != nullptr) stage->keyPressed (juce::KeyPress ('l'));
                if (shot.sheet == "stage-nosound") session->engine.devices().closeAudioDevice();
            }
            else if (shot.sheet == "timeline")
            {
                if (setPage != nullptr) setPage->closeSheet();
                showTimelineForSnapshot();
            }
            else if (shot.sheet == "lights")
            {
                if (setPage != nullptr) setPage->closeSheet();
                // the demo set has no lights of its own: the demo rig's, so the setup pages have something on them
                if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_DEMO", {}).isNotEmpty()
                    && processor->readShow ([] (const Show& sh) { return sh.fixtures.empty(); }))
                {
                    const auto rig = Show::demoRig();
                    processor->editShow ([&rig] (Show& sh) { sh.types = rig.types; sh.fixtures = rig.fixtures; }, true);
                }
                for (auto* c : editor->getChildren())
                    if (auto* content = dynamic_cast<EditorContent*> (c))
                    {
                        content->setCurrentTab (tabPatch + shot.step);
                        // (a moment later: the page first catches up with the new lights)
                        if (shot.step == 0)
                            juce::Timer::callAfterDelay (300, [safe = juce::Component::SafePointer<EditorContent> (content)]
                            {
                                if (safe != nullptr) safe->getPatchPage().selectFixtureForTest (2);
                            });
                    }
            }
            else if (shot.sheet.startsWith ("rigs"))
            {
                if (setPage != nullptr) setPage->closeSheet();
                if (processor->readShow ([] (const Show& sh) { return sh.fixtures.empty(); }))
                {
                    const auto rig = Show::demoRig();
                    processor->editShow ([&rig] (Show& sh) { sh.types = rig.types; sh.fixtures = rig.fixtures; }, true);
                }
                // two of My looks (a copy of the factory's Red; Par 1 red and Par 3 blue alone) and a second rig
                processor->editShow ([] (Show& sh)
                {
                    if (sh.rigs.size() > 1) return;
                    sh.presets[(size_t) kNumPresets] = sh.presets[0];
                    auto& alone = sh.presets[(size_t) kNumPresets + 1];
                    alone.clear();
                    alone.name = "Red and blue, two pars";
                    auto put = [&sh, &alone] (const juce::String& light, ChannelKind k, int v)
                    {
                        for (const auto& f : sh.fixtures)
                            if (f.name == light)
                                if (const int i = sh.typeOf (f)->indexOfKind (k); i >= 0) alone.values[(size_t) (f.firstChannel() + i)] = (uint8_t) v;
                    };
                    put ("Par 1", ChannelKind::Dimmer, 255); put ("Par 1", ChannelKind::Red, 255);
                    put ("Par 3", ChannelKind::Dimmer, 255); put ("Par 3", ChannelKind::Blue, 255);
                    sh.readHandLooks();
                    sh.addRig ("Club", true);
                });
                for (auto* c : editor->getChildren())
                    if (auto* content = dynamic_cast<EditorContent*> (c))
                    {
                        if (shot.sheet == "rigs-patch") { content->setCurrentTab (tabPatch); continue; }
                        content->setCurrentTab (tabShow);
                        std::function<juce::TextButton* (juce::Component&)> library = [&library] (juce::Component& in) -> juce::TextButton*
                        {
                            for (auto* ch : in.getChildren())
                            {
                                if (auto* b = dynamic_cast<juce::TextButton*> (ch); b != nullptr && b->getButtonText() == "Library") return b;
                                if (auto* found = library (*ch)) return found;
                            }
                            return nullptr;
                        };
                        if (auto* lib = library (*content); lib != nullptr && ! lib->getToggleState())
                        {
                            lib->setToggleState (true, juce::dontSendNotification);
                            if (lib->onClick) lib->onClick();
                        }
                        processor->selectLibraryPreset (kNumPresets + shot.step);
                    }
            }
            else if (shot.sheet.startsWith ("mixer"))
            {
                if (setPage != nullptr) setPage->closeSheet();
                if (shot.sheet == "mixer-none") session->setPlaceMixer ({});
                else if (session->mixer.fake() == nullptr)
                {
                    // the made-up X32 is the place's mixer (a picture never talks to a real one)
                    session->mixer.startFake (DeskKind::X32);
                    if (auto* fake = session->mixer.fake())
                    {
                        PlaceMixer m;
                        m.name = fake->name();
                        m.ip = "127.0.0.1";
                        m.model = fake->model();
                        m.port = fake->port();
                        session->setPlaceMixer (m);
                    }
                }
                for (auto* c : editor->getChildren())
                    if (auto* content = dynamic_cast<EditorContent*> (c))
                    {
                        content->setCurrentTab (tabMixer);
                        if (mixerPage != nullptr)
                        {
                            mixerPage->showPage (shot.sheet == "mixer-aux" ? 2 : 0);
                            mixerPage->showMix (shot.step);
                        }
                        if (shot.sheet == "mixer-stage")
                        {
                            content->setStage (true);
                            // a moment later: IEM Rene, a row picked
                            juce::Timer::callAfterDelay (1200, [this]
                            {
                                if (auto* st = dynamic_cast<AppStage*> (stage.getComponent()))
                                {
                                    st->showMixes (true);
                                    st->keyPressed (juce::KeyPress (juce::KeyPress::tabKey));
                                    st->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
                                }
                            });
                        }
                    }
            }
            else if (setPage != nullptr && shot.sheet != "-")
            {
                if (shot.sheet.isEmpty()) setPage->closeSheet();
                else setPage->openSheet (shot.sheet, shot.step);
            }
            // the first picture with a test tone on output 1, to see the callback and the meters work
            if (i == 1) juce::Timer::callAfterDelay (350, [this] { if (session != nullptr) session->engine.testTone ({ 0, true, 1.0f }); });
            // (the made-up mixer needs a moment to answer and be read)
            juce::Timer::callAfterDelay (shot.sheet.startsWith ("mixer") && shot.sheet != "mixer-none" ? 2600 : 700, [this, dir, shot, next, i]
            {
                if (window == nullptr) return;
                auto& shell = window->getShell();
                const auto image = shell.createComponentSnapshot (shell.getLocalBounds(), true, 1.0f);
                juce::FileOutputStream out (dir.getChildFile (shot.name + (isPlain() ? "-plain" : "") + ".png"));
                if (out.openedOk())
                {
                    out.setPosition (0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream (image, out);
                }
                (*next) (i + 1);
            });
        };
        (*next) (0);
    }

    /** The snapshots' chart reader: the sheet reading `chart`, drawn in both themes once it has read it (the theme
        is only switched for the drawing, the setting isn't touched). */
    void snapshotChartReader (juce::File dir, juce::String name, juce::File chart, std::function<void()> done)
    {
        const auto before = sl::ui::themeRef();
        auto step = std::make_shared<std::function<void (int)>>();
        *step = [dir, name, chart, done, before, step] (int k)
        {
            juce::SharedResourcePointer<sl::ui::SharedLookAndFeel> lnf;
            if (k >= 2)
            {
                sl::ui::applyTheme (before);
                lnf->lnf.applyColours();
                auto finished = done;   // (this lambda goes with the line after next: nothing of it is used after that)
                juce::MessageManager::callAsync ([step] { *step = nullptr; });
                finished();
                return;
            }
            sl::ui::applyTheme (k == 0 ? sl::ui::Theme::Terminal : sl::ui::Theme::Plain);
            lnf->lnf.applyColours();
            auto reader = std::make_shared<sl::ui::ChartReader> (chart);
            auto poll = std::make_shared<std::function<void (int)>>();
            *poll = [dir, name, reader, poll, step, k] (int tries)
            {
                if (reader->isReading() && tries < 300) { juce::Timer::callAfterDelay (100, [poll, tries] { if (*poll) (*poll) (tries + 1); }); return; }
                const auto image = reader->createComponentSnapshot (reader->getLocalBounds(), true, 1.0f);
                juce::FileOutputStream out (dir.getChildFile (name + (k == 0 ? "-terminal" : "-glass") + ".png"));
                if (out.openedOk())
                {
                    out.setPosition (0);
                    out.truncate();
                    juce::PNGImageFormat().writeImageToStream (image, out);
                }
                juce::MessageManager::callAsync ([step, poll, k] { *poll = nullptr; if (*step) (*step) (k + 1); });
            };
            (*poll) (0);
        };
        (*step) (0);
    }

    /** The snapshots' Timeline tab in Show mode: the first song's Helix lane gets more changes, some close together
        (with the demo's own set: a real set shows as it is), two count-ins and a word to say. HEDRON_APP_TIMELINE_AT=<seconds>: the
        view there. */
    void showTimelineForSnapshot()
    {
        if (session == nullptr || editor == nullptr) return;
        const auto songs = songsOf (session->set());
        if (songs.empty()) return;
        const bool demo = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_DEMO", {}).isNotEmpty();
        double at = songs[0].start;
        if (demo)
        {
            const auto& tempo = session->set().tempo;
            const double s0 = songs[0].start;
            auto bar = [&] (int b, double beat = 1.0) { return barBeatToTime (tempo, s0, b, beat); };
            session->edit ("Snapshot: show lanes", [&] (ShowSet& s)
            {
                for (int i = 0; i < (int) s.tracks.size(); ++i)
                    if (s.tracks[(size_t) i].name == "Helix Jan")
                    {
                        addMidiChangeAt (s, i, { MidiChange::Kind::Control, bar (1, 3.0), kHelixSnapshotCC, 1 });
                        addMidiChangeAt (s, i, { MidiChange::Kind::Control, bar (2), helixFootswitchCC (2), 127 });
                        addMidiChangeAt (s, i, { MidiChange::Kind::Program, bar (5), 9, 0 });
                        addMidiChangeAt (s, i, { MidiChange::Kind::Control, bar (5), kHelixSnapshotCC, 3 });
                        addMidiChangeAt (s, i, { MidiChange::Kind::Control, bar (5, 2.0), kHelixSnapshotCC, 4 });
                        addMidiChangeAt (s, i, { MidiChange::Kind::Control, bar (9), 1, 64 });
                    }
                addCountIn (s, { bar (3), 4, false });
                addCountIn (s, { bar (6), 4, true });
                addSpokenWord (s, { bar (4, 3.0), "Break" });
            });
        }
        for (auto* c : editor->getChildren())
            if (auto* content = dynamic_cast<EditorContent*> (c))
            {
                content->setCurrentTab (tabTimeline);
                std::function<sl::ui::TimelinePage* (juce::Component&)> find = [&find] (juce::Component& comp) -> sl::ui::TimelinePage*
                {
                    if (auto* p = dynamic_cast<sl::ui::TimelinePage*> (&comp)) return p;
                    for (auto* child : comp.getChildren()) if (auto* p = find (*child)) return p;
                    return nullptr;
                };
                // (HEDRON_APP_TIMELINE_MODE=lights: the picture in Lights mode instead)
                if (auto* page = find (*content)) page->setShowMode (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TIMELINE_MODE", {}) != "lights");
            }
        // HEDRON_APP_TIMELINE_AT=<seconds>: another place of the set
        if (const auto there = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TIMELINE_AT", {}); there.isNotEmpty()) at = there.getDoubleValue();
        session->seek (at);
    }

    void loadDemoSet (const juce::File& dir)
    {
        // a second of quiet tone per file is enough to be "there"; the set says how long the songs are
        const auto media = dir.getChildFile ("Demo set").getChildFile ("Media");
        media.createDirectory();
        auto sound = [&media] (const juce::String& name)
        {
            const auto f = media.getChildFile (name + ".wav");
            if (f.existsAsFile()) return f;
            juce::AudioBuffer<float> buffer (2, 48000);
            for (int i = 0; i < 48000; ++i)
            {
                const float v = 0.05f * std::sin ((float) i * 0.03f);
                buffer.setSample (0, i, v);
                buffer.setSample (1, i, v);
            }
            juce::WavAudioFormat wav;
            if (auto out = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
                if (auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (16)))
                    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
            return f;
        };
        auto set = emptySet();
        set.file = dir.getChildFile ("Demo set").getChildFile ("Demo set.hedronset");
        const char* names[] = { "Blutmond", "Banshee", "Jekyll and Hyde", "Post Void", "Nachtfalter" };
        const double lengths[] = { 232.0, 198.0, 265.0, 301.0, 214.0 };
        for (int i = 0; i < 5; ++i)
            addSong (set, names[i], { { sound (names[i]), lengths[i] }, { sound (juce::String (names[i]) + " click"), lengths[i] }, { sound (juce::String (names[i]) + " samples"), lengths[i] } });
        set.tracks.push_back ({});
        auto& gone = set.tracks.back();
        gone.name = "Guide";
        gone.role = Role::Cues;
        gone.clips.push_back ({ "Media/Blutmond guide.wav", "Blutmond guide", 4.0, 232.0 });
        SetTrack helix;
        helix.name = "Helix Jan";
        helix.kind = SetTrack::Kind::Midi;
        helix.midiDevice = "Helix (demo)";   // made up: a real unit plugged into the computer never gets the demo's changes
        const auto songs = songsOf (set);
        addMidiChange (helix, songs[0], { MidiChange::Kind::Program, songs[0].start, 5, 0 });
        addMidiChange (helix, songs[0], { MidiChange::Kind::Control, barBeatToTime (set.tempo, songs[0].start, 17, 1.0), 69, 2 });
        addMidiChange (helix, songs[0], { MidiChange::Kind::Control, barBeatToTime (set.tempo, songs[0].start, 33, 1.0), 69, 0 });
        set.tracks.push_back (helix);
        set.samplePads.push_back ({ "Church bell", storedPath (set, sound ("Church bell")), 1.0f, false, 'B', -1 });
        set.samplePads.push_back ({ "Speech", storedPath (set, sound ("Speech")), 0.8f, true, 0, 60 });
        session->doc.replace (set);
        session->save();   // and through the file: the next start opens it as the last set
    }

    std::unique_ptr<HedronProcessor> processor;
    std::unique_ptr<AppSession> session;
    HedronProcessor::AppHooks hooks;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    std::unique_ptr<MainWindow> window;
    juce::Component::SafePointer<SetPage> setPage;
    juce::Component::SafePointer<MixerPage> mixerPage;
    juce::Component::SafePointer<juce::Component> stage;   // the app's Stage mode while it's up
    std::unique_ptr<StressRun> stress;
    std::unique_ptr<AppScript> script;
    bool quitting = false;
    bool stageMadeFull = false;                    // Stage mode made the window full screen: back when it goes

    /** The app's tabs. (Not the Set page's parent: a tab's page is out of the window while another tab is in front.) */
    juce::TabbedComponent* appTabs() const
    {
        if (setPage == nullptr) return nullptr;
        if (auto* t = setPage->findParentComponentOfClass<juce::TabbedComponent>()) return t;
        std::function<juce::TabbedComponent* (juce::Component&)> find = [&] (juce::Component& c) -> juce::TabbedComponent*
        {
            if (auto* t = dynamic_cast<juce::TabbedComponent*> (&c))
                for (int i = 0; i < t->getNumTabs(); ++i)
                    if (t->getTabContentComponent (i) == setPage.getComponent()) return t;
            for (auto* child : c.getChildren()) if (auto* t = find (*child)) return t;
            return nullptr;
        };
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
            if (auto* top = juce::Desktop::getInstance().getComponent (i))
                if (auto* t = find (*top)) return t;
        return nullptr;
    }
    void showSetTab() { if (auto* t = appTabs()) t->setCurrentTabIndex (0); }

    /** View > UI size from the settings, before the window is made. At the first start on a screen that can't hold
        the window at 100 % (1280 x 720 points: a 1920 x 1080 laptop at 150 %, less the taskbar), 90 %. (Not in a
        scripted run: those start the same on every screen.) */
    void applyUiSize()
    {
        auto& settings = session->settings;
        if (! settings.uiScaleKept() && settings.windowState().isEmpty()
            && juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT", {}).isEmpty())
            if (const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            {
                const auto area = d->userArea.toFloat() * (1.0f / juce::Desktop::getInstance().getGlobalScaleFactor());
                if (area.getWidth() < (float) MainWindow::minWidth || area.getHeight() < (float) MainWindow::minHeight + 32.0f) settings.setUiScale (0.9);
            }
        juce::Desktop::getInstance().setGlobalScaleFactor ((float) settings.uiScale());
    }
    /** Stage mode takes the whole screen: the user's choice (Set menu), on until they say otherwise. A run that
        clicks through the app by itself (a script, the snapshots, a play test) leaves the window as it is unless
        the choice was made in that run's own settings. */
    bool stageFullScreen() const
    {
        if (session == nullptr) return false;
        auto& file = session->settings.file();
        if (file.containsKey ("stageFullScreen")) return session->settings.stageFullScreen();
        for (const auto* name : { "HEDRON_APP_SCRIPT", "HEDRON_APP_SNAPSHOTS", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS" })
            if (juce::SystemStats::getEnvironmentVariable (name, {}).isNotEmpty()) return false;
        return true;
    }
};

} // namespace sl::app

juce::JUCEApplicationBase* juce_CreateApplication();   // asked for by JUCE's standalone entry point
juce::JUCEApplicationBase* juce_CreateApplication()
{
    if (sl::app::startedAsDrumPlugin()) return sl::app::makeDrumPluginApp();   // (a drum plugin's own program)
    return new sl::app::HedronApp();
}
