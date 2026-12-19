// The Hedron app: the standalone that plays the set itself (no REAPER). This file is only in the Standalone target
// (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1): the application, its window around Hedron's own editor, the menu.

#include "DrumPluginApp.h"
#include "PluginEditor.h"
#include "FilePick.h"
#include "HostText.h"
#include "AppStress.h"
#include "AppScript.h"
#include "SetCollect.h"
#include "MidiGuard.h"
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

/** The window's content: Hedron's editor, which is the tube (the new interface, TubeView.h) over the whole window. */
class Shell : public juce::Component
{
public:
    Shell (AppSession& s, HedronEditor& e) : session (s), editor (e)
    {
        addAndMakeVisible (editor);
        setWantsKeyboardFocus (true);
        setSize (editor.getWidth(), editor.getHeight());
        auto* t = tubeView();
        if (t == nullptr) return;
        auto& f = t->frontend();
        t->appKeys = [this] (const juce::KeyPress& k) { return appKeys ? appKeys (k) : session.keyPressed (k); };
        f.onLook = [this] (bool plain) { if (onTheme) onTheme (plain ? sl::ui::Theme::Plain : sl::ui::Theme::Terminal); };
        f.uiSizes = [this] { return uiSizes ? uiSizes() : std::vector<int> { 100 }; };
        f.uiSize = [this] { return uiSize ? uiSize() : 100; };
        f.setUiSize = [this] (int percent) { if (setUiSize) setUiSize (percent); };
        f.onStage = [this] { if (stageKey) stageKey(); };
        f.onFullScreen = [this] { if (fullScreenKey) fullScreenKey(); };
        f.isFullScreen = [this] { return fullScreenNow && fullScreenNow(); };
        // the app's questions and messages are sheets of the tube
        Boxes::shown = [this] (const juce::MessageBoxOptions& box, std::function<void (int)> done)
        {
            auto* tube = tubeView();
            if (tube == nullptr || tube->frontend().stageMode()) return false;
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
    }
    ~Shell() override { Boxes::shown = nullptr; }

    void resized() override { editor.setBounds (getLocalBounds()); }

    sl::tube::TubeView* tubeView() { return editor.tubeView(); }
    /** Stage mode up or away: the tube's own, over the whole window. */
    void setStage (bool up)
    {
        if (auto* t = tubeView())
        {
            t->frontend().setStageMode (up);
            t->grabKeyboardFocus();
        }
    }
    /** Stage mode up or away, as F12 does it (the tube's Stage mode button, F12, the View menu). */
    std::function<void()> stageKey;
    std::function<void()> fullScreenKey;     // the header's Full / Back (the window's full screen, as F11)
    std::function<bool()> fullScreenNow;
    // for the tube's Settings page: the app's theme and its size
    std::function<void (sl::ui::Theme)> onTheme;
    std::function<std::vector<int>()> uiSizes;
    std::function<int()> uiSize;
    std::function<void (int)> setUiSize;

    void paint (juce::Graphics& g) override { g.fillAll (colours::bg); }
    bool keyPressed (const juce::KeyPress& k) override { return appKeys ? appKeys (k) : session.keyPressed (k); }
    /** The app's keys (Space, the song jumps, Save...), as the tube hears them too. */
    std::function<bool (const juce::KeyPress&)> appKeys;
    /** The keyboard to the tube, where F12, the F keys and the app's keys are heard. */
    void focusEditor() { if (auto* t = tubeView()) t->grabKeyboardFocus(); else editor.grabKeyboardFocus(); }
    bool keyStateChanged (bool) override { session.keysChanged(); return false; }

private:
    AppSession& session;
    HedronEditor& editor;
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

class MainWindow : public juce::DocumentWindow, public juce::MenuBarModel, private juce::ChangeListener
{
public:
    /** The smallest window (inside its title bar): what the Set tab and the header need at 100 %. */
    static constexpr int minWidth = 1180, minHeight = 660 + 30;
    /** View > UI size: everything bigger or smaller (Desktop::setGlobalScaleFactor), kept in the app's settings. */
    static constexpr int uiSizes[] = { 90, 100, 115, 130, 150 };

    MainWindow (AppSession& s, HedronEditor& editor)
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
    juce::StringArray getMenuBarNames() override { return { "File", "Edit", "Set", "View", "Help" }; }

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
        else if (index == 4)
        {
            // Help: when something goes wrong at rehearsal
            menu.addItem (44, "MIDI monitor...", ! session.stageUp);
            menu.addItem (45, "Save a report...", ! session.stageUp);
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
            case 44: if (onShowMonitor && ! session.stageUp) onShowMonitor(); break;
            case 45: if (onSaveReport && ! session.stageUp) onSaveReport(); break;
            case 50: showAbout(); break;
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
    std::function<void()> onShowMonitor, onSaveReport;   // Help > MIDI monitor..., Save a report...
    std::function<bool()> stageFullScreen;            // Stage mode goes full screen by itself (the Set menu's tick)
    std::function<void (bool)> setStageFullScreen;
    std::function<juce::StringArray()> tabNames;     // the View menu's tabs ("Set", "Show"...)
    std::function<void (int)> onTab;                 // a tab by its place (0: Set)
    std::function<void (sl::ui::Theme)> onTheme;     // View > Theme
    std::function<void()> onStageKey;                // Stage mode up or away, as F12

    void showAbout()
    {
        if (session.stageUp) return;   // (no box over a show)
        if (auto* t = shell.tubeView()) sl::tube::openAbout (t->frontend());   // (a sheet of the tube's, over the page)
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
        auto& desk = juce::Desktop::getInstance();
        desk.setKioskModeComponent (desk.getKioskModeComponent() == this ? nullptr : this, false);
       #endif
    }
    bool fullScreenNow() const
    {
       #if JUCE_MAC
        if (pretendFullScreen) return (bool) getProperties()["scriptedFullScreen"];
        return isFullScreen();
       #else
        return juce::Desktop::getInstance().getKioskModeComponent() == this;
       #endif
    }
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
        for (const auto* aid : { "HEDRON_APP_SCRIPT", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS" })
            if (juce::SystemStats::getEnvironmentVariable (aid, {}).isNotEmpty() && ! midiOutputGuard())
            {
                juce::StringArray real;
                for (const auto& d : juce::MidiOutput::getAvailableDevices()) real.add (d.identifier);
                midiOutputGuard() = [real] (const juce::MidiDeviceInfo& d) { return ! real.contains (d.identifier); };
            }
        processor.reset (dynamic_cast<HedronProcessor*> (juce::createPluginFilterOfType (juce::AudioProcessor::wrapperType_Standalone).release()));
        jassert (processor != nullptr);
        session = std::make_unique<AppSession> (*processor);

        // the tube asks the session (the editor makes it with this)
        hooks.tubeHost = [this] { return sl::tube::makeAppHost (*session); };
        hooks.keyPressed = [this] (const juce::KeyPress& k)
        {
            // Cmd+, (Ctrl+,): Setup, the Mac's Settings key (the Mac's menu has it too; Windows' menu bar has no keys)
            if (keys::isSettingsKey (k)) { if (! session->stageUp && session->onShowSetup) session->onShowSetup(); return true; }
           #if ! JUCE_MAC
            // F11: full screen (the Mac has its own key in the View menu)
            if (k.getKeyCode() == juce::KeyPress::F11Key && ! k.getModifiers().isAnyModifierKeyDown()) { if (window != nullptr) window->toggleFullScreen(); return true; }
           #endif
            // Esc out of full screen (Stage mode has its own Esc, which leaves it)
            if (k == juce::KeyPress (juce::KeyPress::escapeKey) && window != nullptr && window->fullScreenNow() && ! session->stageUp) { window->toggleFullScreen(); return true; }
            return session->keyPressed (k);
        };
        // Stage mode leaves by its own Leave key and Esc (not while the set plays)
        hooks.leaveStage = [this] { setStage (false); };
        // the light show alone to and from a .hedron file (File > Light show alone)
        hooks.exportLightShow = [this]
        {
            pickFiles (lightShowChooser, "Export the light show", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedron",
                       juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                       [this] (const juce::Array<juce::File>& picked)
            {
                if (picked.isEmpty() || processor == nullptr) return;
                juce::String err;
                if (! processor->saveShowFile (picked.getFirst().withFileExtension ("hedron"), err))
                    Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't export the light show", err);
            });
        };
        hooks.importLightShow = [this]
        {
            pickFiles (lightShowChooser, "Import a light show", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedron;*.slshow;*.json",
                       juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                       [this] (const juce::Array<juce::File>& picked)
            {
                if (picked.isEmpty() || processor == nullptr) return;
                juce::String err;
                if (! processor->loadShowFile (picked.getFirst(), err))
                    Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't import the light show", err);
            });
        };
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
        hooks.songSounds = [this]
        {
            if (! session->isPlaying()) return false;
            const auto v = session->stageView();
            return v.song >= 0 && v.songTime >= 0.0 && ! v.soundOver;
        };
        hooks.placeName = [this] { return session->placeChosen() ? session->layout().name : juce::String(); };
        hooks.useRigHere = [this] (const juce::String& rig) { session->setPlaceRig (rig); };
        hooks.rigRenamed = [this] (const juce::String& from, const juce::String& to) { session->placesRigRenamed (from, to); };
        hooks.placeRigMissing = [this] { return session->placeRigMissing(); };
        hooks.trimsHere = [this] (const sl::Trims& t) { session->setPlaceTrims (t); };
        hooks.lightsDevice = [this] { return session->engine.lightsDevice(); };
        hooks.setLightsDevice = [this] (const juce::String& d) { session->engine.setLightsDevice (d); };
        // (the header's More button is gone: the light show's setup is the Lights tab. What it had saved goes.)
        session->settings.file().removeValue ("showMore");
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
        editor.reset (dynamic_cast<HedronEditor*> (processor->createEditorAndMakeActive()));
        jassert (editor != nullptr);
        if (glassRun) uiSettings().setValue ("theme", themeWas);
        editor->setResizable (true, false);   // the window resizes it; no corner grip inside
        window = std::make_unique<MainWindow> (*session, *editor);
        window->getShell().appKeys = hooks.keyPressed;
        bool developerAid = false;
        for (const auto* aid : { "HEDRON_APP_SCRIPT", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS" })
            developerAid = developerAid || juce::SystemStats::getEnvironmentVariable (aid, {}).isNotEmpty();
        // the first start: the tube's Setup (which theme? first, for a person; not for the developer's pictures)
        if (! session->settings.setupDone() && juce::SystemStats::getEnvironmentVariable ("HEDRON_TUBE_SHOT", {}).isEmpty())
            juce::MessageManager::callAsync ([this, ask = firstStart && ! developerAid]
            {
                auto* t = window != nullptr ? window->getShell().tubeView() : nullptr;
                if (t == nullptr || session->settings.setupDone()) return;
                auto setup = [this] { if (auto* now = window != nullptr ? window->getShell().tubeView() : nullptr) sl::tube::openSetup (now->frontend(), 0); };
                if (ask) sl::tube::openThemeQuestion (t->frontend(), setup); else setup();
            });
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
        }
        window->stageFullScreen = [this] { return stageFullScreen(); };
        window->setStageFullScreen = [this] (bool on) { session->settings.setStageFullScreen (on); };
        // the View menu: the tabs, Stage mode and full screen as their keys do them
        window->tabNames = []
        {
            juce::StringArray names;
            for (int i = 0; i < sl::tube::Frontend::numTabs; ++i) names.add (sl::tube::Frontend::tabName (i));
            return names;
        };
        window->onTab = [this] (int i) { if (auto* t = window->getShell().tubeView()) t->frontend().setTab (i); };
        window->onTheme = [this] (sl::ui::Theme t) { if (editor != nullptr) editor->setTheme (t); };
        window->onStageKey = [this] { setStage (! session->stageUp); };
        window->getShell().stageKey = window->onStageKey;
        window->getShell().fullScreenKey = [this] { if (window != nullptr) window->toggleFullScreen(); };
        window->getShell().fullScreenNow = [this] { return window != nullptr && window->fullScreenNow(); };
        window->getShell().onTheme = window->onTheme;
        window->getShell().uiSize = [this] { return window != nullptr ? window->uiSize() : 100; };
        window->getShell().setUiSize = [this] (int percent) { juce::MessageManager::callAsync ([this, percent] { if (window != nullptr) window->setUiSize (percent); }); };
        window->getShell().uiSizes = [this]
        {
            std::vector<int> fit;
            for (const int pc : MainWindow::uiSizes) if (window != nullptr && window->uiSizeFits (pc)) fit.push_back (pc);
            return fit;
        };
        window->onShowFoot = [this]
        {
            if (session->stageUp) return;
            if (auto* t = window->getShell().tubeView()) sl::tube::openFootSwitch (t->frontend());
        };
        window->onShowMonitor = [this]
        {
            if (auto* t = window->getShell().tubeView(); t != nullptr && ! session->stageUp) sl::tube::openMidiMonitor (t->frontend());
        };
        window->onSaveReport = [this]
        {
            if (auto* t = window->getShell().tubeView(); t != nullptr && ! session->stageUp) sl::tube::saveReport (t->frontend());
        };
        // stopping while the Timeline page is in front is editing: back to where PLAY started
        session->editingTimeline = [this]
        {
            auto* t = window != nullptr ? window->getShell().tubeView() : nullptr;
            return t != nullptr && ! t->frontend().stageMode() && t->frontend().tab == sl::tube::Frontend::tabTimeline;
        };

        // developer aid: HEDRON_APP_SCRIPT=<file> clicks through the app from a list of steps (AppScript.h), then quits
        if (const auto steps = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT", {}); steps.isNotEmpty())
        {
            juce::Timer::callAfterDelay (1500, [this, steps]
            {
                if (window == nullptr) return;
                // HEDRON_APP_DEMO / HEDRON_APP_IMPORT: the set to start with (the script's own `demo` and `import` do the same)
                const juce::File tmp (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_TMP", juce::File (steps).getParentDirectory().getFullPathName()));
                if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_DEMO", {}).isNotEmpty()) loadDemoSet (tmp);
                if (const auto rpp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_IMPORT", {}); rpp.isNotEmpty()) session->importReaperFile (juce::File (rpp));
                ScriptHost host { *session, window->getShell(),
                                  [this] (const juce::File& folder) { loadDemoSet (folder); },
                                  [this] (int failedSteps) { setApplicationReturnValue (failedSteps == 0 ? 0 : 1); quitting = true; quit(); },
                                  [this] { return window->getShell().tubeView(); } };
                script = std::make_unique<AppScript> (std::move (host), juce::File (steps));
            });
            return;
        }
        if (const auto secs = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_PLAYTEST", {}); secs.isNotEmpty())
            juce::Timer::callAfterDelay (1000, [this, secs] { runPlayTest (secs.getDoubleValue()); });
        // developer aid: HEDRON_APP_STRESS=<seconds> plays the opened set with jumps and measures (see AppStress.h)
        if (const auto secs = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_STRESS", {}); secs.isNotEmpty())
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
    std::unique_ptr<HedronEditor> editor;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<juce::FileChooser> lightShowChooser;
    std::unique_ptr<StressRun> stress;
    std::unique_ptr<AppScript> script;
    bool quitting = false;
    bool stageMadeFull = false;                    // Stage mode made the window full screen: back when it goes

    /** Stage mode up or away (F12, the View menu, the tube's own keys): not left while the set plays. It takes the
        whole screen by itself (Set menu: it can be switched off), and gives it back when it goes; a window that was
        full screen already stays so. */
    void setStage (bool up)
    {
        if (window == nullptr || session == nullptr || up == session->stageUp) return;
        if (! up && session->isPlaying()) { session->notice ("Esc leaves Stage mode only while the set is stopped."); return; }
        session->stageUp = up;
        if (! up) session->stageSays = {};
        window->getShell().setStage (up);
        if (quitting) return;
        const bool make = up && stageFullScreen() && ! window->fullScreenNow(), back = ! up && stageMadeFull;
        if (! make && ! back) return;
        stageMadeFull = make;
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainWindow> (window.get())] { if (safe != nullptr) safe->toggleFullScreen(); });
    }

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
        for (const auto* name : { "HEDRON_APP_SCRIPT", "HEDRON_APP_PLAYTEST", "HEDRON_APP_STRESS" })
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
