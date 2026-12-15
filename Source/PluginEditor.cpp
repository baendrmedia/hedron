#include "PluginEditor.h"
#include "TubeView.h"
#include "TubePages.h"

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

using namespace sl;
using namespace sl::ui;

HedronEditor::HedronEditor (HedronProcessor& p) : AudioProcessorEditor (&p), lights (p)
{
    setLookAndFeel (&sharedLnf->lnf);
    auto* hooks = lights.appHooks;
    const bool app = hooks != nullptr && hooks->tubeHost != nullptr;
    tube = std::make_unique<sl::tube::TubeView> (app ? hooks->tubeHost() : sl::tube::makePluginHost (lights), lights);
    auto& f = tube->frontend();
    // Terminal or Plain: kept on this computer, the tube follows it by itself (the app adds its own to this)
    f.onLook = [this] (bool plain) { setTheme (plain ? Theme::Plain : Theme::Terminal); };
    // Stage mode: the plugin's is the tube's own, over the whole window (the app has its rules for it: AppMain)
    if (! app) f.onStage = [this, &f] { setPluginStage (! f.stageMode()); };
    // the header's Full / Back: the same window over the screen, the page as it is
    if (! app)
    {
        f.onFullScreen = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HedronEditor> (this)] { if (safe != nullptr) safe->setFullWindow (safe->fullWindow == nullptr); }); };
        f.isFullScreen = [this] { return fullWindow != nullptr; };
        // keys the tube doesn't use: F11 is Full / Back; while Full, REAPER doesn't see the keys, so the few that
        // matter go to it from here (as the old plugin window did)
        tube->appKeys = [this, &f] (const juce::KeyPress& k)
        {
            if (k.getKeyCode() == juce::KeyPress::F11Key && ! f.stageMode()) { f.onFullScreen(); return true; }
            if (fullWindow == nullptr || f.stageMode()) return false;
            auto& reaper = lights.getReaper();
            const auto mods = k.getModifiers();
            const auto ch = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode());
            if (k.getKeyCode() == juce::KeyPress::spaceKey && ! mods.isAnyModifierKeyDown()) { reaper.runAction (40044); return true; }   // play/stop
            if (mods.isCommandDown() && ch == 'z') { reaper.undoInOrder (mods.isShiftDown()); return true; }
            if (mods.isCommandDown() && ch == 's') { reaper.runAction (40026); return true; }   // save the project
            return false;
        };
    }
    // REAPER passes Delete, the arrows and Cmd shortcuts to the tube while it has the keyboard (Hedron's JUCE patch);
    // what the tube doesn't use (Space) stays with REAPER
    if (! app) tube->getProperties().set ("hostKeys", true);
    addAndMakeVisible (*tube);

    setResizable (true, true);
    if (app)
    {
        // the app's window sizes it (MainWindow keeps its size)
        setResizeLimits (820, 520, 4000, 2600);
        setSize (1320, 800);
    }
    else
    {
        // the plugin: as big as it was last time, never smaller than the app's window (the tube's pages are laid out
        // for that: smaller, the headings and the pads run into each other), unless the screen itself is smaller
        int minW = kPluginMinWidth, minH = kPluginMinHeight;
        if (const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            minW = juce::jmin (minW, d->userArea.getWidth() - 40);
            minH = juce::jmin (minH, d->userArea.getHeight() - 120);   // REAPER's FX window has its own bar and buttons
        }
        setResizeLimits (minW, minH, 3200, 2000);
        const auto size = juce::StringArray::fromTokens (uiSettings().getValue ("pluginWindow", "1320x800"), "x", {});
        setSize (juce::jlimit (minW, 3200, size[0].getIntValue()), juce::jlimit (minH, 2000, size.size() > 1 ? size[1].getIntValue() : 800));
    }
    juce::Component::SafePointer<juce::Component> view (tube.get());
    juce::MessageManager::callAsync ([view] { if (view != nullptr && view->isShowing()) view->grabKeyboardFocus(); });
}

HedronEditor::FullWindow::FullWindow() : juce::DocumentWindow ("Hedron", colours::bg, 0)
{
    setUsingNativeTitleBar (false);
    setTitleBarHeight (0);
    setDropShadowEnabled (false);
    setResizable (false, false);
}

void HedronEditor::setPluginStage (bool up)
{
    auto& f = tube->frontend();
    if (up == f.stageMode()) return;
    f.setStageMode (up);
    setFullWindow (up);
}

void HedronEditor::setFullWindow (bool on)
{
    if (on == (fullWindow != nullptr)) { tube->grabKeyboardFocus(); return; }
    if (on)
    {
        // over the screen Hedron is on (without the menu bar and the Dock or the taskbar)
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* display = displays.getDisplayForRect (getScreenBounds());
        if (display == nullptr) display = displays.getPrimaryDisplay();
        if (display == nullptr) return;
        removeChildComponent (tube.get());
        fullWindow = std::make_unique<FullWindow>();
        fullWindow->setLookAndFeel (&sharedLnf->lnf);
        fullWindow->setContentNonOwned (tube.get(), false);
        fullWindow->onClose = [this] { if (tube->frontend().stageMode()) setPluginStage (false); else setFullWindow (false); };
        // not always on top: REAPER's own dialogs ("Save project?") have to be able to come up over it
        fullWindow->setBounds (display->userArea);
        fullWindow->setVisible (true);
        fullWindow->toFront (true);
        setHostWindowShown (*this, false);   // REAPER's FX window would float over it
    }
    else
    {
        setHostWindowShown (*this, true);
        fullWindow->clearContentComponent();
        fullWindow->setLookAndFeel (nullptr);
        fullWindow = nullptr;
        addAndMakeVisible (*tube);
        tube->setBounds (getLocalBounds());
    }
    tube->grabKeyboardFocus();
    repaint();
}

HedronEditor::~HedronEditor()
{
    if (fullWindow != nullptr) { fullWindow->clearContentComponent(); fullWindow = nullptr; }
    tube = nullptr;
    setLookAndFeel (nullptr);
}

void HedronEditor::setTheme (Theme t)
{
    saveTheme (t);
    applyTheme (t);
    sharedLnf->lnf.applyColours();
    repaint();
}

void HedronEditor::resized()
{
    if (tube != nullptr && fullWindow == nullptr) tube->setBounds (getLocalBounds());
    if (lights.appHooks == nullptr) uiSettings().setValue ("pluginWindow", juce::String (getWidth()) + "x" + juce::String (getHeight()));
}

void HedronEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    if (fullWindow == nullptr) return;
    // Stage mode is in its own window over the screen: say where Hedron went
    g.setColour (colours::text);
    g.setFont (fonts::mono (20.0f));
    g.drawText ("Hedron is in Stage mode, over the whole screen", getLocalBounds().withSizeKeepingCentre (700, 30), juce::Justification::centred);
}
