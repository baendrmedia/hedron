// Developer aid: the app clicks through itself from a script (see AppScript.h). Only in the Standalone target.

#include "AppScript.h"
#include "MidiDmxEncoder.h"
#include "SongLevels.h"
#include "MidiGuard.h"
#include "FilePick.h"
#include "TimelinePage.h"
#include "PluginEditor.h"
#include "Stage3D.h"
#include "KeyText.h"
#include "TubeView.h"
#include "TubePages.h"

#include <set>
#if JUCE_MAC
 void hedronScriptOwnScreen();                    // AppScriptMac.mm
 void hedronScriptPointerAt (float x, float y);
#endif

namespace sl::app
{

namespace
{
using Comp = juce::Component;

//==============================================================================
// Finding a control by what it says

juce::StringArray saysOf (Comp& c)
{
    juce::StringArray a;
    if (auto* b = dynamic_cast<juce::Button*> (&c)) a.add (b->getButtonText());
    if (auto* l = dynamic_cast<juce::Label*> (&c)) a.add (l->getText());
    if (auto* box = dynamic_cast<juce::ComboBox*> (&c)) a.add (box->getText());
    a.add (c.getTitle());
    if (dynamic_cast<juce::Button*> (&c) == nullptr) a.add (c.getName());   // (a button's name is the text it was made with, not what it says now)
    a.removeEmptyStrings();
    return a;
}

juce::String tooltipOf (Comp& c)
{
    if (auto* t = dynamic_cast<juce::TooltipClient*> (&c)) return t->getTooltip();
    return {};
}

juce::String describe (Comp* c)
{
    if (c == nullptr) return "nothing";
    const auto says = saysOf (*c);
    juce::String type (typeid (*c).name());
    return (says.isEmpty() ? juce::String() : "\"" + says[0].substring (0, 40) + "\" ") + "(" + type.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ").getLastCharacters (24) + ")";
}

/** 0: the whole text, 1: its start, 2: somewhere in it, 3: in the tooltip, -1: not at all. */
int matchLevel (Comp& c, const juce::String& text)
{
    int best = -1;
    auto take = [&best] (int level) { if (best < 0 || level < best) best = level; };
    for (const auto& s : saysOf (c))
    {
        if (s.equalsIgnoreCase (text)) take (0);
        else if (s.startsWithIgnoreCase (text)) take (1);
        else if (s.containsIgnoreCase (text)) take (2);
    }
    if (best < 0 && tooltipOf (c).containsIgnoreCase (text)) take (3);
    return best;
}

/** Controls that are one thing to the user: what's inside them isn't looked at. */
bool isWhole (Comp& c)
{
    return dynamic_cast<juce::Button*> (&c) != nullptr || dynamic_cast<juce::ComboBox*> (&c) != nullptr || dynamic_cast<juce::Slider*> (&c) != nullptr
           || dynamic_cast<juce::TextEditor*> (&c) != nullptr || dynamic_cast<juce::Label*> (&c) != nullptr;
}

void collect (Comp& c, std::vector<Comp*>& out)
{
    if (! c.isVisible()) return;
    out.push_back (&c);
    if (isWhole (c)) return;
    for (auto* child : c.getChildren()) collect (*child, out);
}

std::vector<Comp*> everythingOnScreen()
{
    std::vector<Comp*> all;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = desktop.getNumComponents(); --i >= 0;)
        if (auto* top = desktop.getComponent (i)) collect (*top, all);
    return all;
}

/** A list in a viewport is scrolled so the control shows, as someone would. */
void scrollIntoView (Comp& c)
{
    for (auto* p = c.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (auto* view = dynamic_cast<juce::Viewport*> (p))
            if (auto* content = view->getViewedComponent(); content != nullptr && content->isParentOf (&c))
            {
                const auto r = content->getLocalArea (&c, c.getLocalBounds());
                const auto seen = view->getViewArea();
                if (! seen.contains (r)) view->setViewPosition (seen.getX(), juce::jmax (0, r.getCentreY() - seen.getHeight() / 2));
            }
}

/** Can someone with a mouse get at this point of the control? Empty when yes, else why not. */
juce::String inTheWay (Comp& c, juce::Point<int> at)
{
    if (! c.isShowing() || c.getWidth() <= 0 || c.getHeight() <= 0) return "it isn't on screen";
    if (c.isCurrentlyBlockedByAnotherModalComponent()) return "a question or menu is in the way: " + describe (Comp::getCurrentlyModalComponent());
    auto* top = c.getTopLevelComponent();
    auto* hit = top->getComponentAt (top->getLocalPoint (&c, at));
    if (hit == &c || c.isParentOf (hit)) return {};
    return "it is under " + describe (hit);
}
juce::String inTheWay (Comp& c) { return inTheWay (c, c.getLocalBounds().getCentre()); }

struct Found { Comp* comp = nullptr; juce::String problem; };

/** The nth (from 1) control that says `text` and passes `kind`; the ones that can be got at first. */
Found find (const juce::String& text, int nth, const std::function<bool (Comp&)>& kind, bool mustBeReachable = true)
{
    struct Match { Comp* c; int level; bool free; };
    auto isText = [] (Comp& c) { return dynamic_cast<juce::Label*> (&c) != nullptr; };
    std::vector<Match> matches;
    for (auto* c : everythingOnScreen())
    {
        if (kind && ! kind (*c)) continue;
        const int level = matchLevel (*c, text);
        if (level < 0 || ! c->isShowing()) continue;
        scrollIntoView (*c);
        // (a box with its label beside it: both say "Bar"; the box is the control)
        matches.push_back ({ c, level * 2 + (isText (*c) ? 1 : 0), inTheWay (*c).isEmpty() });
    }
    if (matches.empty()) return { nullptr, "nothing on screen says \"" + text + "\"" };
    const bool anyFree = std::any_of (matches.begin(), matches.end(), [] (const Match& m) { return m.free; });
    if (anyFree) matches.erase (std::remove_if (matches.begin(), matches.end(), [] (const Match& m) { return ! m.free; }), matches.end());
    int best = 99;
    for (const auto& m : matches) best = std::min (best, m.level);
    matches.erase (std::remove_if (matches.begin(), matches.end(), [best] (const Match& m) { return m.level != best; }), matches.end());
    if (nth > (int) matches.size()) return { nullptr, "only " + juce::String ((int) matches.size()) + " on screen say \"" + text + "\"" };
    auto* c = matches[(size_t) (nth - 1)].c;
    scrollIntoView (*c);
    return { c, mustBeReachable ? inTheWay (*c) : juce::String() };
}

//==============================================================================
// Popup menus: their items, through what a screen reader is told

struct MenuItem { Comp* comp; juce::String text; bool enabled, ticked, sub; };

std::vector<MenuItem> menuItems()
{
    std::vector<MenuItem> items;
    std::function<void (Comp&)> walk = [&] (Comp& c)
    {
        if (! c.isVisible()) return;
        if (auto* h = c.getAccessibilityHandler(); h != nullptr && h->getRole() == juce::AccessibilityRole::menuItem)
        {
            const auto state = h->getCurrentState();
            items.push_back ({ &c, h->getTitle(), h->getActions().contains (juce::AccessibilityActionType::press), state.isChecked(), state.isExpandable() });
            return;
        }
        for (auto* child : c.getChildren()) walk (*child);
    };
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* top = desktop.getComponent (i); top != nullptr && top->isCurrentlyModal (false)) walk (*top);
    return items;
}

//==============================================================================
/** A mouse event at a point of a component, handed to its window the way the system hands it over: JUCE finds what
    is under the point and does the rest (enter, move, down, drag, up, clicks, the keyboard focus, listeners).
    The real pointer isn't moved; where JUCE asks for it, it hears this point (AppScriptMac.mm). */
bool sendMouse (Comp& c, juce::Point<float> at, juce::ModifierKeys mods)
{
    auto* peer = c.getPeer();
    if (peer == nullptr) return false;
   #if JUCE_MAC
    const auto onScreen = c.localPointToGlobal (at);
    hedronScriptPointerAt (onScreen.x, onScreen.y);
   #endif
    using Src = juce::MouseInputSource;
    peer->handleMouseEvent (Src::InputSourceType::mouse, peer->getComponent().getLocalPoint (&c, at), mods, Src::defaultPressure, Src::defaultOrientation,
                            juce::Time::currentTimeMillis());
    return true;
}

/** MIDI devices made up for the run: one the app can send to (what arrives is kept), one that plays notes to it. */
struct FakeMidi final : juce::MidiInputCallback
{
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m) override
    {
        const juce::ScopedLock sl (lock);
        if (m.isProgramChange()) got.add ("PC " + juce::String (m.getProgramChangeNumber()) + " ch" + juce::String (m.getChannel()));
        else if (m.isController()) got.add ("CC " + juce::String (m.getControllerNumber()) + "=" + juce::String (m.getControllerValue()) + " ch" + juce::String (m.getChannel()));
        else if (m.isNoteOn()) got.add ("note " + juce::String (m.getNoteNumber()) + " ch" + juce::String (m.getChannel()));
        else if (! m.isNoteOff()) got.add ("other");
    }
    juce::String name;
    std::unique_ptr<juce::MidiInput> destination;   // the app sees it as an output
    std::unique_ptr<juce::MidiOutput> source;       // the app sees it as an input
    juce::CriticalSection lock;
    juce::StringArray got;
};

/** A line's words; "quoted words" are one. */
juce::StringArray wordsOf (const juce::String& line)
{
    auto w = juce::StringArray::fromTokens (line, " \t", "\"");
    w.removeEmptyStrings();
    for (auto& s : w) s = s.unquoted();
    return w;
}

juce::String yesNo (bool b) { return b ? "yes" : "no"; }

} // namespace

//==============================================================================
struct AppScript::Run final : private juce::Timer
{
    Run (ScriptHost h, const juce::File& script) : host (std::move (h))
    {
        lines = juce::StringArray::fromLines (script.loadFileAsString());
        scripts = script.getParentDirectory().getFullPathName();
        logFile = juce::File (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_LOG", script.getFullPathName() + ".log"));
        tmp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_TMP", logFile.getParentDirectory().getFullPathName());
        scriptedFiles().on = true;
        host.session.keyIsDown = [this] (int code) { return held.count (code) > 0; };
        // everything quieter (HEDRON_APP_TESTGAIN, default 0.05): the run plays on the real interface
        host.session.engine.testGain.store ((float) juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TESTGAIN", "0.05").getDoubleValue());
        ownKeyboard();
        log << "script " << script.getFullPathName() << "\n";
        startTimer (600);
    }

    ~Run() override
    {
        stopTimer();
        restoreApp();
        scriptedFiles().on = false;
        host.session.keyIsDown = [] (int code) { return juce::KeyPress::isKeyCurrentlyDown (code); };
    }

    //==============================================================================
    void timerCallback() override
    {
        stopTimer();
        if (! started)
        {
            started = true;
            log << "interface: " << host.session.engine.deviceName() << ", " << host.session.engine.numOutputs() << " outputs\n";
        }
        windowIsKey();
        while (at < lines.size())
        {
            auto* fakeDesk = host.session.mixer.fake();
            const auto line = lines[at].trim().replace ("$TMP", tmp).replace ("$SCRIPTS", scripts)
                                               .replace ("$DESK", fakeDesk != nullptr ? fakeDesk->address() : juce::String ("127.0.0.1:1"))
                                               .replace ("$CMD", keys::cmd());
            if (line.isEmpty() || line.startsWithChar ('#')) { ++at; continue; }
            const auto w = wordsOf (line);
            if (w[0] == "wait") { ++at; startTimer (juce::jmax (1, w[1].getIntValue())); return; }
            if (w[0] == "timeout") { ++at; timeout = w[1].getDoubleValue(); continue; }
            if (w[0] == "expect")
            {
                const double now = juce::Time::getMillisecondCounterHiRes();
                juce::String was;
                const bool ok = holds (w, line, was);
                if (! ok && waitingSince == 0.0) waitingSince = now;
                if (! ok && now - waitingSince < timeout) { startTimer (50); return; }   // what a click starts may take a moment
                waitingSince = 0.0;
                note (ok, line, ok ? juce::String() : "it is: " + was);
            }
            else
            {
                const int unanswered = scriptedFiles().unanswered;
                auto problem = step (w, line);
                if (scriptedFiles().unanswered != unanswered) problem << " a file dialog came up with no answer waiting (" << scriptedFiles().lastTitle << ")";
                note (problem.isEmpty(), line, problem);
            }
            ++at;
            startTimer (gap);
            return;
        }
        finish();
    }

    void note (bool ok, const juce::String& line, const juce::String& why)
    {
        if (! ok) { ++failed; snapshot ("FAIL-line-" + juce::String (at + 1)); }
        log << (ok ? "PASS  " : "FAIL  ") << juce::String (at + 1).paddedLeft (' ', 3) << "  " << line << (why.isEmpty() ? juce::String() : "\n            " + why) << "\n";
        logFile.replaceWithText (log);
    }

    void finish()
    {
        if (scriptedFiles().unanswered > 0 && failed == 0) ++failed;
        log << (failed == 0 ? "ALL PASSED" : juce::String (failed) + " FAILED") << "\n";
        logFile.replaceWithText (log);
        const int n = failed;
        restoreApp();
        juce::MessageManager::callAsync ([done = host.done, n] { if (done) done (n); });
    }

    //==============================================================================
    /** A control named on the line: "<text>" and maybe #n after it. */
    Found control (const juce::StringArray& w, int& i, const std::function<bool (Comp&)>& kind = {}, bool reachable = true)
    {
        const auto text = w[i++];
        int nth = 1;
        if (i < w.size() && w[i].startsWithChar ('#')) nth = juce::jmax (1, w[i++].substring (1).getIntValue());
        return find (text, nth, kind, reachable);
    }

    static juce::String rest (const juce::StringArray& w, int from) { return w.joinIntoString (" ", from); }
    /** What follows " = " (or another word) on the line, as it's written there. */
    static juce::String after (const juce::String& line, const juce::String& word)
    {
        return line.contains (" " + word + " ") ? line.fromFirstOccurrenceOf (" " + word + " ", false, false).trim().unquoted() : juce::String();
    }

    /** The Timeline tab's view (its Show lanes), nullptr if it isn't there. */
    sl::ui::TimelineView* timelineView()
    {
        std::function<sl::ui::TimelinePage* (Comp&)> find = [&find] (Comp& comp) -> sl::ui::TimelinePage*
        {
            if (auto* p = dynamic_cast<sl::ui::TimelinePage*> (&comp)) return p;
            for (auto* child : comp.getChildren()) if (auto* p = find (*child)) return p;
            return nullptr;
        };
        auto* page = find (host.shell);
        return page != nullptr ? &page->getView() : nullptr;
    }

    /** A place on one of the Timeline's Show lanes: "<seconds>" or "bar <bar>[.<beat>]" (from w[i] on, i moves past it).
        problem says what's wrong. */
    static juce::Point<int> lanePoint (sl::ui::TimelineView& view, int lane, const juce::StringArray& w, int& i, juce::String& problem)
    {
        double t = 0.0;
        if (w[i] == "bar")
        {
            const auto bb = w[i + 1];
            const int bar = bb.upToFirstOccurrenceOf (".", false, false).getIntValue();
            const int beat = bb.contains (".") ? bb.fromFirstOccurrenceOf (".", false, false).getIntValue() : 1;
            t = view.timeOfBar (bar, beat);
            if (t < 0.0) problem = "the grid has no bar " + bb;
            i += 2;
        }
        else t = w[i++].getDoubleValue();
        return view.midiLanePoint (lane, t);
    }

    static juce::Point<int> pointIn (Comp& c, const juce::String& xy)
    {
        int x = xy.upToFirstOccurrenceOf (",", false, false).getIntValue(), y = xy.fromFirstOccurrenceOf (",", false, false).getIntValue();
        if (xy.startsWithChar ('-')) x += c.getWidth();
        if (xy.fromFirstOccurrenceOf (",", false, false).trim().startsWithChar ('-')) y += c.getHeight();
        return { x, y };
    }

    void restoreApp()
    {
        if (createInstanceWas != nullptr) juce::JUCEApplicationBase::createInstance = createInstanceWas;   // (quitting asks it)
        createInstanceWas = nullptr;
    }

    /** What the system does for an app in front: when no window of it has the keyboard (at the start, after a
        question or a menu closed), the main window gets it back, and with it what had the focus there last. */
    void windowIsKey()
    {
        if (Comp::getCurrentlyFocusedComponent() != nullptr || Comp::getCurrentlyModalComponent() != nullptr) return;
        if (auto* peer = host.shell.getPeer()) peer->handleFocusGain();
    }

    sl::tube::TubeView* tubeView()
    {
        for (auto* c : host.shell.getChildren()) if (auto* t = dynamic_cast<sl::tube::TubeView*> (c)) return t;
        return nullptr;
    }

    /** A key goes to the window of whatever has the keyboard, the way the system sends it. */
    juce::String sendKey (const juce::KeyPress& key)
    {
        windowIsKey();
        auto* focused = Comp::getCurrentlyFocusedComponent();
        auto* modal = Comp::getCurrentlyModalComponent();
        auto* peer = (focused != nullptr ? focused : modal != nullptr ? modal : &host.shell)->getPeer();
        if (peer == nullptr) return "there is no window for the key";
        return peer->handleKeyPress (key) ? juce::String() : "nothing took the key (the keyboard is with " + describe (focused) + ")";
    }

    void keysUp()
    {
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
            if (auto* peer = juce::Desktop::getInstance().getComponent (i)->getPeer()) peer->handleKeyUpOrDown (false);
        host.session.keysChanged();
    }

    /** One step; what went wrong, empty when it worked. */
    juce::String step (const juce::StringArray& w, const juce::String& line)
    {
        const auto& verb = w[0];
        int i = 1;
        if (verb == "demo" && rest (w, 1) == "newcomer") { host.session.openDemo(); return {}; }   // the demo a user opens (Try the demo)
        if (verb == "demo") { host.loadDemo (juce::File (tmp)); return {}; }
        if (verb == "theme" && rest (w, 1) == "picker")   // the first start's question (a script starts without it)
        {
            for (auto* child : host.shell.getChildren())
                if (auto* editor = dynamic_cast<HedronEditor*> (child)) { editor->showThemePicker(); return {}; }
            return "the editor isn't there";
        }
        if (verb == "places" && rest (w, 1) == "examples")   // three places instead of a new user's Home, none picked yet
        {
            host.session.settings.setLayouts (exampleLayouts());
            host.session.settings.setLayoutName ({});
            host.session.sendChangeMessage();
            return {};
        }
        if (verb == "rig" && rest (w, 1) == "demo")   // the demo set has no lights: the demo rig's (Par 1-4, Head L/R ...)
        {
            const auto rig = Show::demoRig();
            host.session.processor.editShow ([&rig] (Show& sh) { sh.types = rig.types; sh.fixtures = rig.fixtures; }, true);
            return {};
        }
        // "rig add "<type>" "<name>" <x>": a light of that type on the rig in use, at the next free address, at that
        // place across the stage (0 left .. 1 right), as Add fixtures adds one
        if (verb == "rig" && w[1] == "add" && w.size() == 5)
        {
            juce::String problem = "no such fixture type: " + w[2];
            host.session.processor.editShow ([&] (Show& sh)
            {
                for (int t = 0; t < (int) sh.types.size(); ++t)
                    if (sh.types[(size_t) t].name == w[2])
                    {
                        Fixture f;
                        f.name = w[3];
                        f.typeIndex = t;
                        f.curve = defaultCurveFor (sh.types[(size_t) t]);   // as Add fixtures adds one
                        f.address = sh.nextFreeAddress();
                        f.x = juce::jlimit (0.0f, 1.0f, (float) w[4].getDoubleValue());
                        sh.fixtures.push_back (f);
                        problem.clear();
                        return;
                    }
            }, true);
            return problem;
        }
        // "flash lights <n> "<light>, <light>"": flash pad n's lights, as "Use the selected lights" sets them (a pad
        // without a look gets the look that's on)
        if (verb == "flash" && w[1] == "lights" && w.size() == 4)
        {
            const int n = w[2].getIntValue() - 1;
            if (! juce::isPositiveAndBelow (n, kNumFlashes)) return "no such pad";
            const auto names = juce::StringArray::fromTokens (w[3], ",", "");
            const int look = host.session.processor.getEngine().getActivePreset();
            juce::String problem;
            host.session.processor.editShow ([&] (Show& sh)
            {
                std::vector<int> list;
                for (auto name : names)
                {
                    name = name.trim();
                    int found = -1;
                    for (int i = 0; i < (int) sh.fixtures.size() && found < 0; ++i) if (sh.fixtures[(size_t) i].name == name) found = i;
                    if (found < 0) { problem = "no such light: " + name; return; }
                    list.push_back (found);
                }
                auto& fl = sh.flashes[(size_t) n];
                if (fl.isEmpty()) { fl.preset = look; fl.name = "Pad " + juce::String (n + 1); }
                fl.fixtures = list;
            });
            return problem;
        }
        // "light set "<light>" <channel> <value>": a channel of the look that's on, for one light (as the Channels panel
        // sets it: My looks are read again)
        if (verb == "light" && w[1] == "set" && w.size() == 5)
        {
            const auto name = w[2];
            bool ok = false;
            const auto kind = kindFromName (w[3], &ok);
            if (! ok) return "no such channel: " + w[3];
            const int value = juce::jlimit (0, 255, w[4].getIntValue());
            const int look = host.session.processor.getEngine().getActivePreset();
            juce::String problem = "no such light";
            host.session.processor.editShow ([&] (Show& sh)
            {
                for (const auto& f : sh.fixtures)
                    if (f.name == name)
                    {
                        const auto* t = sh.typeOf (f);
                        const int i = t != nullptr ? t->indexOfKind (kind) : -1;
                        if (i < 0) { problem = name + " has no " + kindName (kind) + " channel"; return; }
                        sh.presets[(size_t) look].values[(size_t) (f.firstChannel() + i)] = (uint8_t) value;
                        problem.clear();
                        return;
                    }
            });
            return problem;
        }
        if (verb == "slider")
        {
            auto found = control (w, i, [] (Comp& c) { return dynamic_cast<juce::Slider*> (&c) != nullptr; });
            if (found.comp == nullptr || found.problem.isNotEmpty()) return found.problem;
            if (! found.comp->isEnabled()) return "it is greyed out";
            dynamic_cast<juce::Slider*> (found.comp)->setValue (after (line, "=").getDoubleValue(), juce::sendNotificationSync);
            return {};
        }
        if (verb == "import")
        {
            const juce::File f (rest (w, 1));
            if (! f.existsAsFile()) return "no such file";
            host.session.importReaperFile (f);
            return {};
        }
        if (verb == "files")
        {
            juce::Array<juce::File> files;
            for (const auto& path : juce::StringArray::fromTokens (rest (w, 1), ";", {}))
                if (path.trim().isNotEmpty()) files.add (juce::File (path.trim()));
            scriptedFiles().answers.push_back (files);
            return {};
        }
        if (verb == "snapshot") { snapshot (rest (w, 1)); return {}; }
        // "copy pace 300": Save as waits that long after each MB it copies (slow enough to stop it); 0: full speed
        if (verb == "copy" && w[1] == "pace") { scriptedFiles().copyPaceMs = juce::jmax (0, w[2].getIntValue()); return {}; }
        if (verb == "interface")
        {
            // "interface plug <name>" / "interface unplug <name>": a made-up audio interface shows up as if it were
            // plugged in (it can't be opened: the real interface and its settings aren't touched)
            // "interface plug <name> <n>": with n outputs (2 without it). "Opening" one only changes the name Hedron
            // shows: the sound stays on the real interface.
            if (w[1] != "plug" && w[1] != "unplug") return "interface plug <name> [outputs] or interface unplug <name>";
            host.session.engine.plugFakeInterface (w[2], w[1] == "plug", w.size() > 3 && w[3].getIntValue() > 0 ? w[3].getIntValue() : 2);
            return {};
        }
        if (verb == "inputs")
        {
            // "inputs <n>": the interface's inputs become n made-up ones (a quiet tone each, the second at full scale,
            // the last of three or more silent): REC without a mixer. "inputs 0": the real ones again.
            host.session.engine.setFakeInputs (w[1].getIntValue());
            return {};
        }
        if (verb == "mixer")
        {
            // "mixer fake x32|xr18": a made-up desk on 127.0.0.1 (found by Find mixers, its address is $DESK);
            // "mixer fake off": it goes away as if unplugged; "mixer fake back": it comes back on its port with what it held;
            // "mixer desk <path> <value>": a move on the desk itself (a whole number is sent as int, 0.8 as float, else text)
            auto& link = host.session.mixer;
            if (w[1] == "fake")
            {
                if (w[2] == "x32" || w[2] == "xr18")
                    return link.startFake (w[2] == "x32" ? DeskKind::X32 : DeskKind::XAir).isEmpty() ? juce::String ("the made-up desk couldn't start") : juce::String();
                if (w[2] == "off") { link.fakeAway(); return {}; }
                if (w[2] == "back") return link.fakeBack() ? juce::String() : juce::String ("it couldn't come back on its port");
                return "mixer fake x32 | xr18 | off | back";
            }
            if (w[1] == "desk" && w.size() >= 4)
            {
                auto* fake = link.fake();
                if (fake == nullptr) return "there is no made-up desk (mixer fake x32)";
                const auto text = rest (w, 3).unquoted();
                const juce::var v = text.isNotEmpty() && text.containsOnly ("-0123456789") ? juce::var (text.getIntValue())
                                  : text.isNotEmpty() && text.containsOnly ("-0123456789.") ? juce::var (text.getDoubleValue()) : juce::var (text);
                fake->move (w[2], v);
                return {};
            }
            return "mixer fake x32|xr18|off|back, or mixer desk <path> <value>";
        }
        if (verb == "drop")
        {
            // "drop <file> [; <file>...] on "<control>" [<x>,<y>]": files dropped onto the Set tab, at a point of a control
            const auto paths = line.fromFirstOccurrenceOf ("drop ", false, false).upToLastOccurrenceOf (" on ", false, false);
            juce::StringArray files;
            for (const auto& path : juce::StringArray::fromTokens (paths, ";", {})) if (path.trim().isNotEmpty()) files.add (path.trim());
            const auto target = wordsOf (line.fromLastOccurrenceOf (" on ", false, false));
            int j = 0;
            auto found = control (target, j, {}, false);
            if (found.comp == nullptr) return found.problem;
            const auto at = j < target.size() ? pointIn (*found.comp, target[j]) : found.comp->getLocalBounds().getCentre();
            // the drop goes to the nearest thing under the point that takes these files, as the system finds it
            for (Comp* c = found.comp->getComponentAt (at) != nullptr ? found.comp->getComponentAt (at) : found.comp; c != nullptr; c = c->getParentComponent())
                if (auto* taker = dynamic_cast<juce::FileDragAndDropTarget*> (c); taker != nullptr && taker->isInterestedInFileDrag (files))
                {
                    const auto p = c->getLocalPoint (found.comp, at);
                    taker->fileDragEnter (files, p.x, p.y);
                    taker->fileDragMove (files, p.x, p.y);
                    taker->filesDropped (files, p.x, p.y);
                    return {};
                }
            return "nothing there takes these files";
        }

        if (verb == "click")
        {
            // a button first, else whatever says it: a mouse click in its middle
            int j = i;
            auto found = control (w, j, [] (Comp& c) { return dynamic_cast<juce::Button*> (&c) != nullptr; });
            if (found.comp == nullptr) found = control (w, i);
            if (found.comp == nullptr || found.problem.isNotEmpty()) return found.problem;
            if (! found.comp->isEnabled()) return "it is greyed out";
            const auto at = found.comp->getLocalBounds().getCentre().toFloat();
            Comp::SafePointer<Comp> safe (found.comp);
            sendMouse (*safe, at, {});
            if (safe != nullptr) sendMouse (*safe, at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier));
            if (safe != nullptr) sendMouse (*safe, at, {});
            return {};
        }
        if (verb == "select")
        {
            auto found = control (w, i, [] (Comp& c) { return dynamic_cast<juce::ComboBox*> (&c) != nullptr; });
            if (found.comp == nullptr || found.problem.isNotEmpty()) return found.problem;
            if (! found.comp->isEnabled()) return "it is greyed out";
            auto& box = *dynamic_cast<juce::ComboBox*> (found.comp);
            const auto item = after (line, "=");
            int pick = -1;
            for (int n = 0; n < box.getNumItems() && pick < 0; ++n) if (box.getItemText (n).equalsIgnoreCase (item)) pick = n;
            for (int n = 0; n < box.getNumItems() && pick < 0; ++n) if (box.getItemText (n).startsWithIgnoreCase (item)) pick = n;
            if (pick < 0)
            {
                juce::StringArray has;
                for (int n = 0; n < box.getNumItems(); ++n) has.add (box.getItemText (n));
                return "it has no \"" + item + "\", only: " + has.joinIntoString (" | ");
            }
            if (! box.isItemEnabled (box.getItemId (pick))) return "that item is greyed out";
            box.setSelectedItemIndex (pick, juce::sendNotificationSync);
            return {};
        }
        if (verb == "type")
        {
            auto found = control (w, i, [] (Comp& c)
            {
                if (auto* box = dynamic_cast<juce::ComboBox*> (&c)) return box->isTextEditable();   // (a box you can also type into)
                return dynamic_cast<juce::TextEditor*> (&c) != nullptr || dynamic_cast<juce::Label*> (&c) != nullptr;
            });
            if (found.comp == nullptr || found.problem.isNotEmpty()) return found.problem;
            const auto text = after (line, "=");
            if (auto* box = dynamic_cast<juce::ComboBox*> (found.comp))
            {
                if (! box->isEnabled()) return "it is greyed out";
                box->setText (text, juce::sendNotificationSync);
                return {};
            }
            if (auto* editor = dynamic_cast<juce::TextEditor*> (found.comp))
            {
                if (editor->isReadOnly() || ! editor->isEnabled()) return "it can't be typed into";
                editor->grabKeyboardFocus();
                editor->setText (text, true);
                return {};
            }
            auto& label = *dynamic_cast<juce::Label*> (found.comp);
            if (! label.isEditable()) return "it can't be typed into";
            label.showEditor();
            if (auto* editor = label.getCurrentTextEditor()) editor->setText (text, false);
            label.hideEditor (false);
            return {};
        }
        if (verb == "mouse")
        {
            const auto what = w[i++];
            auto found = control (w, i, {}, false);
            if (found.comp == nullptr) return found.problem;
            auto& c = *found.comp;
            // a place on the Timeline's Show lanes: lane "<name>" <seconds> | lane "<name>" bar <bar>[.<beat>]
            auto* view = dynamic_cast<sl::ui::TimelineView*> (&c);
            int lane = -1;
            juce::String problem;
            juce::Point<int> at;
            if (w[i] == "lane")
            {
                if (view == nullptr) return "only the Timeline has lanes";
                lane = view->midiLaneIndex (w[i + 1]);
                if (lane < 0) return "the Timeline has no lane \"" + w[i + 1] + "\" (Show mode shows them)";
                i += 2;
                at = lanePoint (*view, lane, w, i, problem);
                if (problem.isNotEmpty()) return problem;
            }
            else at = pointIn (c, w[i++]);
            int button = what == "rclick" ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier, keys = 0;
            juce::Point<int> to = at;
            for (; i < w.size(); ++i)
            {
                if (w[i] == "to" && lane >= 0)
                {
                    ++i;
                    to = lanePoint (*view, lane, w, i, problem);
                    if (problem.isNotEmpty()) return problem;
                    --i;
                }
                else if (w[i] == "to") to = pointIn (c, w[++i]);
                else if (w[i] == "alt") keys |= juce::ModifierKeys::altModifier;
                else if (w[i] == "shift") keys |= juce::ModifierKeys::shiftModifier;
                else if (w[i] == "cmd") keys |= juce::ModifierKeys::commandModifier;
            }
            const juce::ModifierKeys up (keys), down (keys | button);
            if (what == "up") { sendMouse (c, at.toFloat(), up); return {}; }
            if (const auto way = inTheWay (c, at); way.isNotEmpty()) return way;
            if (auto* under = c.getComponentAt (at); under == nullptr || ! under->isEnabled()) return under == nullptr ? "the point isn't on it" : "it is greyed out";
            Comp::SafePointer<Comp> safe (&c);
            sendMouse (c, at.toFloat(), up);
            if (what == "move") return {};
            const int presses = what == "dblclick" ? 2 : 1;
            for (int press = 0; press < presses && safe != nullptr; ++press)
            {
                if (press > 0) sendMouse (c, at.toFloat(), up);
                sendMouse (c, at.toFloat(), down);
            }
            if (what == "down" || safe == nullptr) return {};
            if (what == "drag")
                for (int n = 1; n <= 8 && safe != nullptr; ++n) sendMouse (c, at.toFloat() + (to - at).toFloat() * ((float) n / 8.0f), down);
            if (safe != nullptr) sendMouse (c, (what == "drag" ? to : at).toFloat(), up);
            return {};
        }
        if (verb == "window")
        {
            // "window 1180x742": the main window that big inside its title bar (as dragging its corner; the screen and
            // the window's smallest size have the last word)
            const auto size = juce::StringArray::fromTokens (rest (w, 1), "x", {});
            auto* top = dynamic_cast<juce::ResizableWindow*> (host.shell.getTopLevelComponent());
            if (top == nullptr || size.size() != 2) return "window <width>x<height>";
            top->setBoundsConstrained (top->getBounds().withSize (size[0].trim().getIntValue(), size[1].trim().getIntValue()));
            return {};
        }
        if (verb == "buffer")
        {
            // "buffer 2048": the audio interface's buffer that many samples (as Setup's buffer menu does it)
            const int n = w.size() > 1 ? w[1].getIntValue() : 0;
            if (n <= 0) return "buffer <samples>";
            const auto err = host.session.engine.setBufferSize (n);
            return err.isNotEmpty() ? "the buffer didn't change: " + err : juce::String();
        }
        if (verb == "appmenu")
        {
            // the menu bar (the Mac's own, so it can't be clicked here): "appmenu File > Save as..."
            juce::MenuBarModel* model = nullptr;
           #if JUCE_MAC
            model = juce::MenuBarModel::getMacMainMenu();
           #endif
            if (model == nullptr) model = dynamic_cast<juce::MenuBarModel*> (host.shell.getTopLevelComponent());
            if (model == nullptr) return "there is no menu bar";
            const auto path = juce::StringArray::fromTokens (rest (w, 1), ">", {});
            int index = model->getMenuBarNames().indexOf (path[0].trim(), true);
            juce::PopupMenu menu;
           #if JUCE_MAC
            // the app's own menu (named Hedron, left of File): the items Hedron puts above Settings and Quit
            if (index < 0 && path[0].trim() == "Hedron" && juce::MenuBarModel::getMacExtraAppleItemsMenu() != nullptr)
            {
                index = -1;
                menu = *juce::MenuBarModel::getMacExtraAppleItemsMenu();
            }
            else
           #else
            // elsewhere the Hedron menu's items (About Hedron) are in File
            if (index < 0 && path[0].trim() == "Hedron") index = model->getMenuBarNames().indexOf ("File");
           #endif
            {
                if (index < 0) return "no such menu";
                menu = model->getMenuForIndex (index, path[0].trim());
            }
            std::function<int (const juce::PopupMenu&, int)> pick = [&] (const juce::PopupMenu& m, int depth) -> int
            {
                for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
                {
                    const auto& item = it.getItem();
                    if (! item.text.trim().startsWithIgnoreCase (path[depth].trim())) continue;
                    if (! item.isEnabled) return -1;
                    if (item.subMenu != nullptr && depth + 1 < path.size()) return pick (*item.subMenu, depth + 1);
                    return item.itemID;
                }
                return 0;
            };
            const int id = pick (menu, 1);
            if (id <= 0) return id < 0 ? "that item is greyed out" : "the menu has no such item";
            model->menuItemSelected (id, index);
            return {};
        }
        if (verb == "tone")
        {
            // a quiet tone as a .wav: "tone <file> <seconds> [after <seconds of silence before it>]"
            const juce::File f (w[1]);
            const int n = (int) (48000.0 * juce::jmax (0.1, w[2].getDoubleValue()));
            const int quiet = w[3] == "after" ? (int) (48000.0 * juce::jmax (0.0, w[4].getDoubleValue())) : 0;
            juce::AudioBuffer<float> buffer (2, n);
            buffer.clear();
            for (int k = quiet; k < n; ++k) { const float v = 0.05f * std::sin ((float) (k - quiet) * 0.03f); buffer.setSample (0, k, v); buffer.setSample (1, k, v); }
            f.getParentDirectory().createDirectory();
            f.deleteFile();
            juce::WavAudioFormat wav;
            if (auto out = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
                if (auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (16)))
                    if (writer->writeFromAudioSampleBuffer (buffer, 0, n)) return {};
            return "couldn't write it";
        }
        if (verb == "music")
        {
            // a made-up song for the starter light show: "music <file> <bpm> [drums <file>]": 2 bars of silence, then
            // intro (a quiet pad) 8 bars, verse (chords, kick and snare) 8, chorus (loud chords, kicks, snare, a crash
            // every 4 bars) 8, verse 8, chorus 8, outro (the pad) 8, 2 bars of silence. drums: its drums alone too
            const juce::File f (w[1]);
            const double bpm = juce::jlimit (40.0, 240.0, w[2].getDoubleValue());
            const juce::File drumFile (w[3] == "drums" ? w[4] : juce::String());
            constexpr double sr = 48000.0, twoPi = 6.283185307179586;
            const double bar = 4.0 * 60.0 / bpm, beat = 60.0 / bpm;
            const int n = (int) (sr * bar * 52);
            juce::AudioBuffer<float> mix (1, n), drums (1, n);
            mix.clear();
            drums.clear();
            juce::Random rng (7);
            auto chord = [&] (double t0, std::initializer_list<double> hz, float level, int harmonics)
            {
                for (int k = (int) (t0 * sr); k < (int) ((t0 + bar) * sr) && k < n; ++k)
                {
                    double v = 0.0;
                    for (double h : hz) for (int o = 1; o <= harmonics; ++o) v += std::sin (twoPi * h * o * k / sr) / o;
                    mix.addSample (0, k, (float) (v * level / (double) hz.size()));
                }
            };
            std::function<void (double, int, float)> hit = [&] (double t, int kind, float level)   // 0 kick, 1 snare, 2 crash
            {
                float prev = 0.0f;
                const double len = kind == 0 ? 0.12 : kind == 1 ? 0.15 : 0.6;
                for (int k = (int) (t * sr); k < (int) ((t + len) * sr) && k < n; ++k)
                {
                    const double x = k / sr - t;
                    float v = 0.0f;
                    if (kind == 0) v = (float) (std::sin (twoPi * (55.0 + 60.0 * std::exp (-x * 30.0)) * x) * std::exp (-x * 25.0));
                    if (kind == 1) v = (float) (((rng.nextFloat() * 2.0f - 1.0f) * 0.8 + std::sin (twoPi * 190.0 * x) * 0.5) * std::exp (-x * 30.0));
                    if (kind == 2) { const float r = rng.nextFloat() * 2.0f - 1.0f; v = (float) ((r - prev) * 0.7 * std::exp (-x * 5.0)); prev = r; }
                    drums.addSample (0, k, v * level);
                    mix.addSample (0, k, v * level);
                }
                if (kind == 2) hit (t, 0, level);
            };
            const int kinds[] = { 0, 1, 2, 1, 2, 0 };
            for (int sec = 0; sec < 6; ++sec)
                for (int b = 0; b < 8; ++b)
                {
                    const double t0 = (2 + sec * 8 + b) * bar;
                    if (kinds[sec] == 0) chord (t0, { 220.0, 330.0 }, 0.04f, 1);
                    if (kinds[sec] == 1)
                    {
                        chord (t0, { 220.0, 277.2, 329.6 }, 0.10f, 2);
                        for (int k = 0; k < 4; ++k) hit (t0 + k * beat, k % 2, 0.25f);
                    }
                    if (kinds[sec] == 2)
                    {
                        chord (t0, { 196.0, 246.9, 293.7, 392.0 }, 0.30f, 6);
                        for (int k = 0; k < 8; ++k) hit (t0 + k * beat * 0.5, k == 0 && b % 4 == 0 ? 2 : k % 4 == 2 ? 1 : 0, 0.6f);
                    }
                }
            auto write = [&] (const juce::File& file, const juce::AudioBuffer<float>& buffer)
            {
                file.getParentDirectory().createDirectory();
                file.deleteFile();
                juce::WavAudioFormat wav;
                if (auto out = std::unique_ptr<juce::OutputStream> (file.createOutputStream()))
                    if (auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (1).withBitsPerSample (16)))
                        return writer->writeFromAudioSampleBuffer (buffer, 0, n);
                return false;
            };
            if (! write (f, mix)) return "couldn't write it";
            if (drumFile != juce::File() && ! write (drumFile, drums)) return "couldn't write the drums";
            return {};
        }
        if (verb == "seek")
        {
            // the set to a place (seconds), as a click in the Timeline tab's ruler does
            host.session.seek (w[1].getDoubleValue());
            return {};
        }
        if (verb == "midi")
        {
            // "midi out <name>": a made-up device the app can send to;  "midi in <name>": one that plays to the app;
            // "midi play <name> note <n> [off]" / "... cc <n> <value>";  "midi unplug <name>" (the newest of that name)
            const auto what = w[1], name = w[2];
            if (what == "out" || what == "in")
            {
                auto fake = std::make_unique<FakeMidi>();
                fake->name = name;
                if (what == "out")
                {
                    fake->destination = juce::MidiInput::createNewDevice (name, fake.get());
                    if (fake->destination != nullptr) fake->destination->start();
                }
                else fake->source = juce::MidiOutput::createNewDevice (name);
                if (fake->destination == nullptr && fake->source == nullptr) return "this system can't make up MIDI devices";
                fakes.push_back (std::move (fake));
                return {};
            }
            for (size_t k = fakes.size(); k-- > 0;)
            {
                if (fakes[k]->name != name) continue;
                if (what == "unplug") { fakes.erase (fakes.begin() + (long) k); return {}; }
                if (what == "play" && fakes[k]->source != nullptr)
                {
                    const int number = w[4].getIntValue();
                    if (w[3] == "note") fakes[k]->source->sendMessageNow (w[5] == "off" ? juce::MidiMessage::noteOff (1, number) : juce::MidiMessage::noteOn (1, number, (juce::uint8) (w[5] == "vel" ? juce::jlimit (1, 127, w[6].getIntValue()) : 100)));
                    else if (w[3] == "program") fakes[k]->source->sendMessageNow (juce::MidiMessage::programChange (1, number));
                    else fakes[k]->source->sendMessageNow (juce::MidiMessage::controllerEvent (1, number, w[5].getIntValue()));
                    return {};
                }
            }
            return "no such made-up device";
        }
        if (verb == "menu")
        {
            const auto text = rest (w, 1);
            const auto items = menuItems();
            if (items.empty()) return "no menu is open";
            for (const auto& item : items)
                if (item.text.equalsIgnoreCase (text) || (item.text.startsWithIgnoreCase (text) && text.length() > 3))
                {
                    if (! item.enabled) return "that item is greyed out";
                    if (auto* h = item.comp->getAccessibilityHandler()) h->getActions().invoke (juce::AccessibilityActionType::press);
                    return {};
                }
            juce::StringArray has;
            for (const auto& item : items) has.add (item.text);
            return "the menu has no \"" + text + "\", only: " + has.joinIntoString (" | ");
        }
        if (verb == "tube")
        {
            const auto what = w[1];
            if (what == "on" || what == "off") { if (host.setTube) host.setTube (what == "on"); return {}; }
            auto* tube = tubeView();
            if (tube == nullptr) return "the tube is off";
            if (! tube->isShowing()) return "the tube is not what the window shows now (" + (host.sheetTitle ? host.sheetTitle() : juce::String()) + ")";
            if (what == "tab")
            {
                for (int t = 0; t < sl::tube::Frontend::numTabs; ++t)
                    if (juce::String (sl::tube::Frontend::tabName (t)).equalsIgnoreCase (w[2])) { tube->frontend().setTab (t); tube->refresh(); return {}; }
                return "no such page";
            }
            if (what == "click") return tube->scriptClick (w[2], 0);
            if (what == "dblclick") return tube->scriptClick (w[2], 1);
            if (what == "rclick") return tube->scriptClick (w[2], 2);
            if (what == "press") return tube->scriptClick (w[2], 3);
            if (what == "release") { tube->scriptRelease(); return {}; }
            if (what == "drag")
            {
                // tube drag "<control>" [from <x>] to <x>[,<y>] | by <dx>,<dy> [shift]
                int k = 3; float from = -1.0f;
                if (w[k] == "from") { from = w[k + 1].getFloatValue(); k += 2; }
                const auto xy = juce::StringArray::fromTokens (w[k + 1], ",", {});
                if ((w[k] != "to" && w[k] != "by") || xy.isEmpty()) return "tube drag \"<control>\" to <x>[,<y>] | by <dx>,<dy>";
                return tube->scriptDrag (w[2], w[k] == "by", xy[0].getFloatValue(), xy.size() > 1 ? xy[1].getFloatValue() : (w[k] == "by" ? 0.0f : -1.0f), w.contains ("shift"), from);
            }
            if (what == "lane")
            {
                // tube lane click|dblclick|rclick "<lane>" <place> [alt] [shift] / tube lane drag "<lane>" <place> to <place> [alt] [shift]
                // (the Timeline page; a place: seconds, or "bar <bar>[.<beat>]")
                int k = 4;
                auto place = [&] (int& x, int& y)
                {
                    double seconds = -1.0; int bar = 0, beat = 1;
                    if (w[k] == "bar") { bar = w[k + 1].upToFirstOccurrenceOf (".", false, false).getIntValue(); beat = juce::jmax (1, w[k + 1].fromFirstOccurrenceOf (".", false, false).getIntValue()); k += 2; }
                    else seconds = w[k++].getDoubleValue();
                    // a place out of sight: the page scrolls there, and the next frame has it
                    if (! sl::tube::timelineScriptPoint (w[3], seconds, bar, beat, x, y)) return false;
                    tube->refresh();
                    return sl::tube::timelineScriptPoint (w[3], seconds, bar, beat, x, y);
                };
                // (a drag with "right" or "middle" in it is made with that button)
                const bool other = w.contains ("right") || w.contains ("middle");
                int mod = w.contains ("right") ? juce::ModifierKeys::rightButtonModifier : w.contains ("middle") ? juce::ModifierKeys::middleButtonModifier : juce::ModifierKeys::leftButtonModifier;
                if (w.contains ("alt")) mod |= juce::ModifierKeys::altModifier;
                if (w.contains ("shift")) mod |= juce::ModifierKeys::shiftModifier;
                const juce::ModifierKeys mods (mod);
                auto& ui = tube->ui();
                int x0 = 0, y0 = 0;
                if (! place (x0, y0)) return "no such place on the timeline";
                ui.mouse.x = x0; ui.mouse.y = y0; ui.mouse.on = true;
                tube->refresh();
                if (w[2] == "hover") {}
                else if (w[2] == "click") { ui.pressed (mods); ui.released(); }
                else if (w[2] == "dblclick") { ui.pressed (mods); ui.released(); tube->refresh(); ui.doubleClicked(); }
                else if (w[2] == "rclick")
                {
                    // as the window does it: a region that takes every button first, else the context menu
                    if (ui.otherPressed (juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier | (mod & ~juce::ModifierKeys::allMouseButtonModifiers)))) ui.released();
                    else ui.contextPressed();
                }
                else if (w[2] == "drag")
                {
                    if (w[k] != "to") return "tube lane drag \"<lane>\" <place> to <place>";
                    ++k;
                    int x1 = 0, y1 = 0;
                    if (! place (x1, y1)) return "no such place on the timeline";
                    // (the view may have gone along to show the second place: the first is found again)
                    k = 4;
                    if (! place (x0, y0)) return "no such place on the timeline";
                    ui.mouse.x = x0; ui.mouse.y = y0;
                    tube->refresh();
                    if (! other) ui.pressed (mods);
                    else if (! ui.otherPressed (mods)) return "nothing there takes that button";
                    for (int i = 1; i <= 4; ++i)
                    {
                        ui.mouse.x = x0 + (x1 - x0) * i / 4; ui.mouse.y = y0 + (y1 - y0) * i / 4;
                        ui.moved (mods); tube->refresh();
                    }
                    ui.released();
                }
                else return "tube lane click|dblclick|rclick|drag|hover";
                tube->refresh();
                return {};
            }
            if (what == "wheel") return tube->scriptWheel (w[2], w[3].getIntValue(), w.contains ("shift"),
                                                           (w.contains ("ctrl") ? juce::ModifierKeys::commandModifier : 0) | (w.contains ("alt") ? juce::ModifierKeys::altModifier : 0));
            if (what == "drop")
            {
                // tube drop <file> [; <file>...] on "<control>": files dragged onto the window, let go there
                const auto paths = line.fromFirstOccurrenceOf (" drop ", false, false).upToLastOccurrenceOf (" on ", false, false);
                juce::StringArray files;
                for (const auto& path : juce::StringArray::fromTokens (paths, ";", {})) if (path.trim().isNotEmpty()) files.add (path.trim());
                return tube->scriptDrop (files, line.fromLastOccurrenceOf (" on ", false, false).trim().unquoted());
            }
            if (what == "type") { tube->scriptType (after (line, "type").unquoted()); return {}; }
            if (what == "key")
            {
                const auto key = juce::KeyPress::createFromDescription (rest (w, 2));
                if (! key.isValid()) return "not a key";
                return tube->scriptKey (key) ? juce::String() : "nothing on the tube took the key";
            }
            if (what == "shot")
            {
                const auto f = logFile.getSiblingFile (rest (w, 2) + ".png");
                f.deleteFile();
                tube->refresh();
                if (auto out = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (tube->picture(), *out);
                return {};
            }
            return "not a tube step";
        }
        if (verb == "key" || verb == "keydown" || verb == "keyup")
        {
            const auto key = juce::KeyPress::createFromDescription (rest (w, 1));
            if (! key.isValid()) return "not a key";
            if (verb == "keyup") { held.erase (key.getKeyCode()); keysUp(); return {}; }
            held.insert (key.getKeyCode());
            const auto problem = sendKey (key);
            if (verb == "key") { held.erase (key.getKeyCode()); keysUp(); }
            return problem;
        }
        return "not a step";
    }

    //==============================================================================
    /** What `expect` can ask. */
    juce::String query (const juce::StringArray& q)
    {
        auto& s = host.session;
        const auto& set = s.set();
        const auto what = q[0].toLowerCase();
        const auto all = q.joinIntoString (" ").toLowerCase();
        const auto songs = songsOf (set);
        auto names = [] (const auto& list) { juce::StringArray n; for (const auto& x : list) n.add (x.name); return n.joinIntoString (", "); };

        // the tube (the new interface)
        if (what == "tube" && q.size() >= 2)
        {
            auto* tube = tubeView();
            if (q[1] == "shown") return yesNo (tube != nullptr && tube->isShowing());
            if (tube == nullptr) return "the tube is off";
            if (q[1] == "fps") return juce::String (tube->framesPerSecond());          // (before the refresh below adds one)
            if (q[1] == "stagefps") return juce::String (tube->stagePicturesPerSecond());
            if (q[1] == "lightfps") return juce::String (tube->lightChangesPerSecond());   // (how often the lights themselves changed)
            if (q[1] == "framems") return juce::String (tube->frameMs (false, q.size() > 2 && q[2] == "slowest"), 1);
            if (q[1] == "stagems") return juce::String (tube->frameMs (true, q.size() > 2 && q[2] == "slowest"), 1);
            tube->refresh();
            auto& ui = tube->ui();
            if (q[1] == "tab") return sl::tube::Frontend::tabName (tube->frontend().tab);
            if (q[1] == "text") return tube->scriptText (q.size() > 2 ? q[2] : juce::String());
            if (q[1] == "sheet") { const auto t = tube->frontend().sheetTitle(); return t.isEmpty() ? juce::String ("none") : t; }
            if (q[1] == "typing") return yesNo (ui.typing());
            if (q[1] == "timeline") { juce::StringArray rest (q); rest.removeRange (0, 2); return sl::tube::timelineScriptQuery (rest); }
            if (q[1] == "menu")
            {
                juce::StringArray items;
                for (const auto& r : ui.regions()) if (juce::String (r.id).startsWith ("menu:")) items.add (juce::String (r.id).substring (5));
                return items.isEmpty() ? juce::String ("none") : items.joinIntoString (" | ");
            }
            if (q.size() >= 3)
            {
                const auto* r = ui.regionAt (q[2]);
                if (q[1] == "has") return yesNo (r != nullptr);
                if (r == nullptr) return "(no \"" + q[2] + "\")";
                if (q[1] == "on") return yesNo (r->on);
                if (q[1] == "value") return r->value < 0.0f ? juce::String ("none") : juce::String (juce::roundToInt (r->value * 100.0f));
                if (q[1] == "tip") return r->tip;
            }
            return "?";
        }

        // the set
        if (all == "songs") return names (songs);
        if (all == "setlist") return s.processor.readShow ([&] (const Show& sh) { return sh.songs.empty() ? juce::String ("none") : names (sh.songs); });
        if (all == "set") return s.setName();
        if (all == "dirty") return yesNo (s.isDirty());
        if (all == "set file") return set.file.getFullPathName();
        // Save as into a folder: "Copying 2 of 5 files, ..." while it copies, else "no"; what came of the last one
        if (all == "copying") return s.collecting() ? s.collectLine() : juce::String ("no");
        if (all == "saved as") return s.lastCollect;
        if (what == "clip" && q[1] == "files")   // every clip's and pad's path as the set stores it, " | " between
        {
            juce::StringArray paths;
            for (const auto& t : set.tracks) for (const auto& c : t.clips) paths.add (c.file);
            for (const auto& p : set.samplePads) if (p.file.isNotEmpty()) paths.add (p.file);
            return paths.joinIntoString (" | ");
        }
        if (all == "show change") return s.showChange();
        if (all == "undo") return s.doc.undoName();
        if (all == "redo") return s.doc.redoName();
        if (all == "markers") return juce::String ((int) set.markers.size());
        // the Timeline's Show mode: lane "<name>" (its marks' words) | lane "<name>" times | lane "<name>" bars | picked | timeline mode
        if (all == "audio height" || all == "spectrograms")   // how tall the Timeline's audio tracks are; how many clips are drawn as spectrograms
        {
            auto* view = timelineView();
            return view == nullptr ? juce::String ("(no timeline)") : juce::String (all == "audio height" ? view->getAudioHeight() : view->spectrogramsShown());
        }
        if (what == "lane" || all == "picked" || all == "timeline mode")
        {
            auto* view = timelineView();
            if (view == nullptr) return "(no timeline)";
            if (all == "picked") return juce::String (view->midiSelectionCount());
            if (all == "timeline mode") return view->isShowMode() ? "show" : "lights";
            const int lane = view->midiLaneIndex (q[1]);
            return lane < 0 ? juce::String ("(no such lane)") : view->midiLaneText (lane, q[2] == "times" ? 1 : q[2] == "bars" ? 2 : 0);
        }
        if (all == "tracks") return names (set.tracks);
        if (all == "hits")
        {
            int n = 0;
            for (const auto& t : set.tracks) if (t.kind == SetTrack::Kind::Hedron) for (const auto& item : t.midiItems) n += (int) item.notes.size();
            return juce::String (n);
        }
        if (what == "song" && q.size() >= 3 && ! (q.size() == 4 && q[2] == "goes" && q[3] == "on"))
        {
            // song "<name>" tempo | signature | count-in | sound | start | length | tempo changes | go on
            for (size_t i = 0; i < songs.size(); ++i)
            {
                if (songs[i].name != q[1]) continue;
                const auto t = songTempo (set, (int) i);
                const auto ask = q.joinIntoString (" ", 2).toLowerCase();
                if (ask == "tonight") return yesNo (! notTonight (set, songs[i]));
                if (ask == "tempo") return juce::String (t.bpm, 1);
                if (ask == "signature") return juce::String (t.num) + "/" + juce::String (t.den);
                if (ask == "count-in") return t.countIn < 0.0 ? juce::String ("none") : juce::String (t.countIn, 2);
                if (ask == "sound") return juce::String (songSoundStart (set, songs[i]) - songs[i].start, 2);
                if (ask == "start") return juce::String (songs[i].start, 2);
                if (ask == "length") return juce::String (songs[i].end - songs[i].start, 2);
                // song "<name>" level "<track>": the song's own level on a track (Levels), "none" without a clip there
                if (q.size() == 4 && q[2] == "level")
                {
                    for (const auto& l : songTrackLevels (set, (int) i))
                        if (set.tracks[(size_t) l.track].name == q[3]) return gainText (l.gain);
                    return "none";
                }
                // the light show: its parts (in the show's order), the part markers' words in the song (in time order),
                // how many flash hits it has
                if (ask == "parts")
                    return s.processor.readShow ([&] (const Show& sh)
                    {
                        juce::StringArray labels;
                        for (const auto& sg : sh.songs) if (sg.name == q[1]) for (const auto& p : sg.parts) labels.add (p.label);
                        return labels.isEmpty() ? juce::String ("none") : labels.joinIntoString (", ");
                    });
                if (ask == "markers")
                {
                    juce::StringArray words;
                    for (const auto& m : set.markers)
                        if (! m.region && m.time >= songs[i].start - 1.0e-3 && m.time < songs[i].end && ! m.name.startsWith ("!") && m.name.isNotEmpty()) words.add (m.name);
                    return words.isEmpty() ? juce::String ("none") : words.joinIntoString (", ");
                }
                if (ask == "flashes")
                {
                    const int flash0 = s.processor.readShow ([] (const Show& sh) { return sh.midiIn.flashFirstNote; });
                    int count = 0;
                    for (const auto& t : set.tracks)
                        if (t.kind == SetTrack::Kind::Hedron)
                            for (const auto& item : t.midiItems)
                                for (const auto& note : item.notes)
                                    if (flash0 >= 0 && note.pitch >= flash0 && note.start >= songs[i].start && note.start < songs[i].end) ++count;
                    return juce::String (count);
                }
                if (ask == "tempo changes")
                {
                    juce::StringArray c;
                    for (const auto& ch : t.changes) c.add ("bar " + juce::String (ch.bar) + ": " + juce::String (ch.bpm, 1));
                    return c.isEmpty() ? juce::String ("none") : c.joinIntoString (", ");
                }
            }
            return "(no such song)";
        }
        // dmx <n> midi: the MIDI message DMX channel n (1-1024, or 2/9) goes out as
        if (what == "dmx" && q[2] == "midi")
        {
            int c = q[1].containsChar ('/') ? (q[1].getIntValue() - 1) * kUniverse + q[1].fromFirstOccurrenceOf ("/", false, false).getIntValue() - 1
                                            : q[1].getIntValue() - 1;
            return s.processor.readShow ([c] (const Show& sh) { return MidiDmxEncoder::describe (sh.output, c); });
        }
        if (what == "track" || what == "changes")
        {
            for (const auto& t : set.tracks)
            {
                if (t.name != q[1]) continue;
                if (what == "changes")
                {
                    int n = 0;
                    for (const auto& sg : songs) n += (int) midiChanges (t, sg).size();
                    return juce::String (n);
                }
                if (q[2] == "role") return t.ownOutputs ? "own outputs" : roleName (t.role);
                if (q[2] == "kind") return trackKindLabel (t);
                if (q[2] == "clips") return juce::String ((int) t.clips.size());
                // track "<name>" clip <n> position | length | offset (seconds, the n-th clip from 1)
                if (q[2] == "clip")
                {
                    const int n = q[3].getIntValue() - 1;
                    if (! juce::isPositiveAndBelow (n, (int) t.clips.size())) return "(no such clip)";
                    const auto& c = t.clips[(size_t) n];
                    return juce::String (q[4] == "offset" ? c.offset : q[4] == "length" ? c.length : c.position, 2);
                }
                if (q[2] == "muted") return yesNo (t.muted);
                if (q[2] == "device") return t.midiDevice;
                if (q[2] == "channel") return juce::String (t.midiChannel);
                if (q[2] == "timing") return midiTimingText (juce::roundToInt (-1000.0 * t.playOffset));
                if (q[2] == "volume") return juce::String (t.volume, 2);
                if (q[2] == "goes") return routeLabel (s.outputNames(), s.engine.numOutputs(), trackOutputs (set, t, s.layout()));
            }
            return "(no such track)";
        }
        if (what == "pad")
        {
            const int n = q[1].getIntValue() - 1;
            const auto p = juce::isPositiveAndBelow (n, (int) set.samplePads.size()) ? set.samplePads[(size_t) n] : SamplePad {};
            if (q[2] == "name") return p.name;
            if (q[2] == "file") return p.file;
            if (q[2] == "key") return p.key != 0 ? juce::KeyPress (p.key).getTextDescription() : juce::String ("none");
            if (q[2] == "note") return juce::String (p.midiNote);
            if (q[2] == "hold") return yesNo (p.hold);
            if (q[2] == "sounding") return yesNo (s.player.sampleSounding (n));
        }
        // (more of the metronome and the cues: metronome count-in | volume, cues names | count-in | volume)
        if (what == "metronome" && q[1] == "count-in") return yesNo (set.metronome.countInOnly);
        if ((what == "metronome" || what == "cues") && q[1] == "volume") return gainText (what == "cues" ? set.cues.volume : set.metronome.volume);
        if (what == "cues" && q[1] == "names") return yesNo (set.cues.songNames);
        if (what == "cues" && q[1] == "count-in" && q.size() > 2) return set.cues.countBeeps ? "beeps" : "voice";   // cues count-in sound
        if (what == "cues" && q[1] == "count-in") return yesNo (set.cues.countIn);
        // the drums played live: drums (their names), drum input (the place's module), drum <n> name | note | channel | file |
        // sound | dynamics | softest | muted | goes | hits (played so far) | velocity (the last one's)
        if (all == "drums") return names (set.drums);
        if (all == "drum input") return s.layout().drumInput;
        // drum plugin: its name | status (none, loading, playing, again, failed, gave up) | problem | starts | state (kept in the
        // set: yes / no); drum backups: the hits Hedron's own sounds played because it wasn't there
        if (all == "drum plugin") return set.drumPlugin.name;
        if (what == "drum" && q[1] == "plugin")
        {
            auto& p = s.engine.drumPlugin();
            if (q[2] == "status") { static const char* const words[] { "none", "loading", "playing", "busy", "again", "failed", "gave up" }; return words[(int) p.status()]; }
            if (q[2] == "problem") return p.problem();
            if (q[2] == "starts") return juce::String (p.starts());
            if (q[2] == "pairs") return juce::String (p.pairs());
            if (q[2] == "state") return yesNo (set.drumPlugin.state.isNotEmpty());
        }
        if (all == "drum backups") return juce::String (s.engine.drums().backupHits());
        // the loudest the drums were since "drum loudness reset" was asked (that says "ok")
        if (all == "drum loudness") return juce::String (s.engine.drums().loudestSoFar(), 3);
        if (all == "drum loudness reset") { s.engine.drums().startLoudest(); return "ok"; }
        if (what == "drum")
        {
            const int n = q[1].getIntValue() - 1;
            if (! juce::isPositiveAndBelow (n, (int) set.drums.size())) return "(no such drum)";
            const auto& d = set.drums[(size_t) n];
            if (q[2] == "name") return d.name;
            if (q[2] == "note") return juce::String (d.note);
            if (q[2] == "channel") return juce::String (d.channel);
            if (q[2] == "file") return d.file;
            if (q[2] == "sound") return builtInDrumName (d.sound);
            if (q[2] == "dynamics") return juce::String (d.dynamics, 2);
            if (q[2] == "softest") return juce::String (d.softest);
            if (q[2] == "muted") return yesNo (d.muted);
            if (q[2] == "goes") return routeLabel (s.outputNames(), s.engine.numOutputs(), drumOutputs (s.layout(), d));
            if (q[2] == "plugin") return q[3] == "note" ? juce::String (d.pluginNote) : yesNo (d.usePlugin);
            if (q[2] == "hits") return juce::String (s.engine.drums().hitsPlayed (n));
            if (q[2] == "velocity") return juce::String (s.engine.drums().lastVelocity (n));
        }
        if (what == "metronome")
        {
            const auto& m = set.metronome;
            return q[1] == "on" ? yesNo (m.on) : q[1] == "sound" ? juce::String (m.sound) : q[1] == "accent" ? yesNo (m.accent) : juce::String (m.subdivision);
        }
        if (what == "cues") return q[1] == "on" ? yesNo (set.cues.on) : q[1] == "folder" ? set.cues.folder : yesNo (set.cues.partNames);
        // the shelf: its songs' names ("none")
        if (all == "shelf")
        {
            juce::StringArray n;
            for (const auto& sh : set.shelf) { const auto ss = songsOf (sh); n.add (ss.empty() ? juce::String ("(no name)") : ss[0].name); }
            return n.isEmpty() ? juce::String ("none") : n.joinIntoString (", ");
        }

        // the transport and the light show
        if (all == "playing") return yesNo (s.isPlaying());
        if (all == "position") return juce::String (s.position(), 2);
        if (all == "song") return juce::String (s.currentSong() + 1);
        if (all == "song start") return juce::isPositiveAndBelow (s.currentSong(), (int) songs.size()) ? juce::String (songs[(size_t) s.currentSong()].start, 2) : juce::String ("-");
        if (all == "show song") return juce::String (s.processor.getCurrentSong() + 1);
        if (all == "show part") return juce::String (s.processor.getCurrentPart() + 1);
        if (all == "blackout") return yesNo (s.blackout());
        if (all == "rehearsal lights") return yesNo (s.rehearsalLights());
        // what they show: the look's name, or "warm white" (Hedron's own)
        if (all == "rehearsal look")
            return s.processor.readShow ([] (const Show& sh)
            {
                return juce::isPositiveAndBelow (sh.rehearsalLook, (int) sh.presets.size()) && ! sh.presets[(size_t) sh.rehearsalLook].isEmpty()
                         ? sh.presets[(size_t) sh.rehearsalLook].name : juce::String ("warm white");
            });
        // a head's aim for a head position: "116 165", or "guess 116 165" when it wasn't aimed there
        if (what == "aim" && q.size() == 3)
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (int i = 0; i < (int) sh.fixtures.size(); ++i)
                    if (sh.fixtures[(size_t) i].name == q[1])
                    {
                        const auto a = sh.aimFor (i, q[2]);
                        return juce::String (sh.fixtures[(size_t) i].aims.count (q[2]) > 0 ? "" : "guess ") + juce::String (a.pan) + " " + juce::String (a.tilt);
                    }
                return juce::String ("no such light");
            });
        if (all == "head positions") return s.processor.readShow ([] (const Show& sh) { return sh.headPositions.joinIntoString (", "); });
        // the lights between songs: what they go to (show, between, dark), how far ("1.00": there), the Work light, the
        // place's brightness limit (percent), a song's "At the end" (between, hold, blackout), the set's doors option
        if (all == "stand still")
        {
            const auto m = s.processor.standStill.wanted();
            return juce::String (m == StandStill::Mode::Between ? "between" : m == StandStill::Mode::Dark ? "dark" : "show");
        }
        if (all == "stand still shown") return juce::String (s.processor.standStill.shownWeight(), 2);
        if (all == "work light") return yesNo (s.workLight());
        if (all == "brightness limit") return juce::String (juce::roundToInt (s.brightnessLimit() * 100.0f));
        if (all.startsWith ("end of song ") && q.size() == 4)
        {
            const auto e = s.songEnd (q[3].getIntValue() - 1);
            return juce::String (e == SongEnd::Hold ? "hold" : e == SongEnd::Blackout ? "blackout" : "between");
        }
        if (all == "dark before the first song") return yesNo (s.darkBeforeFirstSong());
        if (all == "light names") return s.processor.readShow ([&] (const Show& sh) { return names (sh.fixtures); });   // (the show's lights; "lights" is their output)
        // groups of lights: "groups" = the band's own ("Singer special, Outer bars"), "auto groups" = the ones made from
        // the kinds of lights ("All, Front, Front L ..."), "group "Outer bars" lights" = its lights on the rig in use in
        // its order ("Bar L, Bar R"; "no such group"), "light "Par 1" groups" = the groups it's in ("Front, Front L, Singer special")
        if (all == "groups") return s.processor.readShow ([&] (const Show& sh) { return names (sh.groups); });
        // a pad's group: "flash 3 group" = Singer special | none (pads counted from 1, as "flash 3 lights")
        if (what == "flash" && q.size() == 3 && q[2] == "group")
            return s.processor.readShow ([&] (const Show& sh)
            {
                const int n = q[1].getIntValue() - 1;
                if (! juce::isPositiveAndBelow (n, (int) sh.flashes.size())) return juce::String ("no such pad");
                return sh.flashes[(size_t) n].group.isEmpty() ? juce::String ("none") : sh.flashes[(size_t) n].group;
            });
        if (all == "auto groups") return s.processor.readShow ([&] (const Show& sh) { return names (sh.autoGroups()); });
        if (what == "group" && q.size() == 3 && q[2] == "lights")
            return s.processor.readShow ([&] (const Show& sh)
            {
                if (sh.groupIndex (q[1]) < 0 && ! Show::isAutoGroupName (q[1])) return juce::String ("no such group");
                juce::StringArray n;
                for (int i : sh.groupLights (q[1])) n.add (sh.fixtures[(size_t) i].name);
                return n.joinIntoString (", ");
            });
        if (what == "light" && q.size() == 3 && q[2] == "groups")
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (int i = 0; i < (int) sh.fixtures.size(); ++i)
                    if (sh.fixtures[(size_t) i].name == q[1]) return sh.groupsOf (i).joinIntoString (", ");
                return juce::String ("no such light");
            });
        // Calibrate and the stage view's drawing (the Lights page's Look and Calibrate sections): a light's calibration
        // ("light "Head L" calibration" = "red 100, green 100, ... dimmer 100, pan range 540, tilt range 270, pan center 128,
        // tilt center 128, invert pan no, invert tilt no, pan limits 0-255, tilt limits 0-255, pan offset 0, tilt offset 0"),
        // whether it's drawn behind the drum kit ("light "Par 1" behind" = yes, no), the light and stage view timing (ms),
        // the calibration test (off, white, red, green, blue, position), and how the stage view draws ("stage view" =
        // "glow 0.80, beam length 0.65, ..., logo no, background #0A0704, floor #1A1007, truss #6E4F1C")
        if (what == "light" && q.size() == 3 && (q[2] == "calibration" || q[2] == "behind"))
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (const auto& f : sh.fixtures)
                {
                    if (f.name != q[1]) continue;
                    if (q[2] == "behind") return yesNo (f.behindDrums);
                    const auto& c = f.cal;
                    auto pc = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)); };
                    return "red " + pc (c.gainR) + ", green " + pc (c.gainG) + ", blue " + pc (c.gainB) + ", white " + pc (c.gainW) + ", amber " + pc (c.gainA)
                         + ", uv " + pc (c.gainUV) + ", dimmer " + pc (c.dimmerMax) + ", pan range " + juce::String (juce::roundToInt (c.panRange))
                         + ", tilt range " + juce::String (juce::roundToInt (c.tiltRange)) + ", pan center " + juce::String (c.panCentre)
                         + ", tilt center " + juce::String (c.tiltCentre) + ", invert pan " + yesNo (c.panInvert) + ", invert tilt " + yesNo (c.tiltInvert)
                         + ", pan limits " + juce::String (c.panMin) + "-" + juce::String (c.panMax) + ", tilt limits " + juce::String (c.tiltMin) + "-" + juce::String (c.tiltMax)
                         + ", pan offset " + juce::String (c.panOffset) + ", tilt offset " + juce::String (c.tiltOffset);
                }
                return juce::String ("no such light");
            });
        if (all == "light timing") return juce::String (juce::roundToInt (s.processor.getLightDelay()));
        if (all == "stage timing") return juce::String (juce::roundToInt (s.processor.getStageDelay()));
        if (all == "test mode")
        {
            using TM = HedronProcessor::TestMode;
            const auto m = s.processor.getTestMode();
            return juce::String (m == TM::White ? "white" : m == TM::Red ? "red" : m == TM::Green ? "green" : m == TM::Blue ? "blue" : m == TM::Position ? "position" : "off");
        }
        if (all == "stage view")
            return s.processor.readShow ([] (const Show& sh)
            {
                const auto& v = sh.visual;
                auto two = [] (float f) { return juce::String (f, 2); };
                auto hex = [] (juce::Colour c) { return "#" + c.toDisplayString (false).toUpperCase(); };
                return "glow " + two (v.glow) + ", beam length " + two (v.beamLength) + ", beam width " + two (v.beamWidth) + ", size " + two (v.fixtureSize)
                     + ", haze " + two (v.hazeBoost) + ", names " + yesNo (v.showLabels) + ", addresses " + yesNo (v.showAddress) + ", beams " + yesNo (v.showBeams)
                     + ", truss " + yesNo (v.showTruss) + ", move " + yesNo (v.editLayout) + ", drums " + yesNo (v.showDrums) + ", left-handed " + yesNo (v.drumLeftHanded)
                     + ", drum place " + two (v.drumX) + ", drum size " + two (v.drumSize) + ", logo " + yesNo (v.kickLogo.isNotEmpty())
                     + ", banner " + yesNo (v.showBanner) + ", banner place " + two (v.bannerX) + ", banner height " + two (v.bannerHeight) + ", banner size " + two (v.bannerSize)
                     + ", background " + hex (v.background) + ", floor " + hex (v.floor) + ", truss color " + hex (v.truss);
            });
        // a light's patch: "light "Par 1" type" (its type's name), address ("2/9" on universe 2), place ("0.10 0.15":
        // x and y), aim, rotation (degrees), size, beam (two decimals), role (its own setting: auto, front ...), faces
        // (audience, band, no), stand, house (yes, no)
        if (what == "light" && q.size() == 3 && juce::StringArray { "type", "address", "xy", "aim", "rotation", "size", "beam", "role", "faces", "stand", "house", "ours" }.contains (q[2]))
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (const auto& f : sh.fixtures)
                {
                    if (f.name != q[1]) continue;
                    if (q[2] == "type") { const auto* t = sh.typeOf (f); return t != nullptr ? t->name : juce::String ("-"); }
                    if (q[2] == "address") return f.addressText();
                    if (q[2] == "xy") return juce::String (f.x, 2) + " " + juce::String (f.y, 2);   // ("place" is the 3D view's words, below)
                    if (q[2] == "aim") return juce::String (juce::roundToInt (f.aim));
                    if (q[2] == "rotation") return juce::String (juce::roundToInt (f.rotation));
                    if (q[2] == "size") return juce::String (f.size, 2);
                    if (q[2] == "beam") return juce::String (f.beamWidth, 2);
                    if (q[2] == "role") return roleName (f.role);
                    if (q[2] == "faces") return juce::String (f.faceAudience ? "audience" : f.faceBand ? "band" : "no");
                    if (q[2] == "ours") return yesNo (f.travels);   // the band's own gear (on every rig)
                    return yesNo (q[2] == "stand" ? f.onStand : f.houseLight);
                }
                return juce::String ("no such light");
            });
        // a light's dimmer curve: "light "Par 1" curve" = linear | led | s-curve; what goes out to it (after the curve
        // and calibration): "light "Par 1" out" = 64 255 0 0
        // a moving head's movement range: "light "Head L" range" = off | tilt 0 to 90, pan -45 to 45, looks tilt 96-200 pan 40-216
        if (what == "light" && q.size() == 3 && q[2] == "range")
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (const auto& f : sh.fixtures)
                {
                    if (f.name != q[1]) continue;
                    const auto& c = f.cal;
                    if (! c.rangeOn) return juce::String ("off");
                    auto deg = [] (float d) { return juce::String (juce::roundToInt (d)); };
                    return "tilt " + deg (c.tiltFrom) + " to " + deg (c.tiltTo) + ", pan " + deg (c.panFrom) + " to " + deg (c.panTo)
                           + ", looks tilt " + juce::String (c.lookTiltLo) + "-" + juce::String (c.lookTiltHi)
                           + " pan " + juce::String (c.lookPanLo) + "-" + juce::String (c.lookPanHi);
                }
                return juce::String ("no such light");
            });
        // where a light stands on stage: "light "Head L" place" = x 0.31, 0.3 m up, behind the drums (guessed) [, standing][, aimed]
        if (what == "light" && q.size() == 3 && q[2] == "place")
            return s.processor.readShow ([&] (const Show& sh)
            {
                // (a fixed light's way, right, up and towards the audience: ", pointing 0.0 -0.1 1.0")
                auto pointing = [&sh] (const Fixture& f, const FixtureType& t) -> juce::String
                {
                    if (stage3d::isHead (t)) return {};
                    const auto d = stage3d::directionOf (f, t, stage3d::stageSize (sh.visual));
                    auto n = [] (float v) { return juce::String (std::abs (v) < 0.05f ? 0.0f : v, 1); };
                    return ", pointing " + n (d.x) + " " + n (d.y) + " " + n (d.z);
                };
                for (const auto& f : sh.fixtures)
                    if (const auto* t = sh.typeOf (f); t != nullptr && f.name == q[1])
                        return "x " + juce::String (f.x, 2) + ", " + juce::String (stage3d::heightOf (f.y), 1) + " m up, " + stage3d::depthName (stage3d::depthOf (f, *t))
                               + (f.depth < 0.0f ? " (guessed)" : "") + (f.aimedAt ? ", aimed" : "") + (f.faceAudience ? ", facing the audience" : "") + pointing (f, *t);
                return juce::String ("no such light");
            });
        if (what == "light" && q.size() == 3 && (q[2] == "curve" || q[2] == "out"))
        {
            DmxFrame frame {};
            s.processor.getLatestFrame (frame);
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (const auto& f : sh.fixtures)
                {
                    if (f.name != q[1]) continue;
                    if (q[2] == "curve") return curveName (f.curve);
                    const auto* type = sh.typeOf (f);
                    if (type == nullptr || f.firstChannel() < 0) return juce::String ("-");
                    juce::StringArray v;
                    for (int i = 0; i < type->numChannels() && f.firstChannel() + i < kChannels; ++i) v.add (juce::String (frame[(size_t) (f.firstChannel() + i)]));
                    return v.joinIntoString (" ");
                }
                return juce::String ("no such light");
            });
        }
        // the part's brightness now (its ramp and fade out): "part level" = 100 (%)
        if (all == "part level") return juce::String (juce::roundToInt (s.processor.getEngine().getPartLevel() * 100.0f));
        // "part fades 1 2": part 2 of song 1's musical fades: "in 1 bar, out none, ramp none"
        if (what == "part" && q[1] == "fades" && q.size() == 4)
            return s.processor.readShow ([&] (const Show& sh)
            {
                const int song = q[2].getIntValue() - 1, part = q[3].getIntValue() - 1;
                if (! juce::isPositiveAndBelow (song, (int) sh.songs.size()) || ! juce::isPositiveAndBelow (part, (int) sh.songs[(size_t) song].parts.size())) return juce::String ("(no such part)");
                const auto& p = sh.songs[(size_t) song].parts[(size_t) part];
                return "in " + partFadeDescription (p) + ", out " + (p.fadeOutBeats > 0.0f ? fadeDescription (0.0f, p.fadeOutBeats) : juce::String ("none"))
                       + ", ramp " + (p.ramps() ? juce::String (juce::roundToInt (p.rampFrom * 100.0f)) + "-" + juce::String (juce::roundToInt (p.rampTo * 100.0f)) : juce::String ("none"));
            });
        // the show's switches: "strobe limit" = on | off, "light advice" = on | off
        if (all == "strobe limit") return s.processor.readShow ([] (const Show& sh) { return juce::String (sh.strobeLimit ? "on" : "off"); });
        if (all == "light advice") return s.processor.readShow ([] (const Show& sh) { return juce::String (sh.lightAdvice ? "on" : "off"); });
        // "part colours 1 2": part 2 of song 1 plays its look in "own" colours or in the "song's"
        if (what == "part" && q[1] == "colours" && q.size() == 4)
            return s.processor.readShow ([&] (const Show& sh)
            {
                const int song = q[2].getIntValue() - 1, part = q[3].getIntValue() - 1;
                if (! juce::isPositiveAndBelow (song, (int) sh.songs.size()) || ! juce::isPositiveAndBelow (part, (int) sh.songs[(size_t) song].parts.size())) return juce::String ("(no such part)");
                return juce::String (sh.songs[(size_t) song].parts[(size_t) part].ownColours ? "own" : "song's");
            });
        // the song's palette colours: "palette 1" = #1000FF #00FFFF #...
        if (what == "palette" && q.size() == 2)
            return s.processor.readShow ([&] (const Show& sh)
            {
                const int song = q[1].getIntValue() - 1;
                if (! juce::isPositiveAndBelow (song, (int) sh.songs.size())) return juce::String ("(no such song)");
                const auto& p = sh.songs[(size_t) song].palette;
                return p.isSet() ? (p.main + " " + p.accent + " " + p.neutral).toUpperCase() : juce::String ("none");
            });
        // a light's channels as the lights get them now (before calibration): "light "Ignition"" = 255 255 255 255 0 0
        if (what == "light" && q.size() == 2)
        {
            DmxFrame frame {};
            s.processor.getPreviewFrame (frame);
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (const auto& f : sh.fixtures)
                {
                    if (f.name != q[1]) continue;
                    const auto* type = sh.typeOf (f);
                    if (type == nullptr || f.firstChannel() < 0) return juce::String ("-");
                    juce::StringArray v;
                    for (int i = 0; i < type->numChannels() && f.firstChannel() + i < kChannels; ++i) v.add (juce::String (frame[(size_t) (f.firstChannel() + i)]));
                    return v.joinIntoString (" ");
                }
                return juce::String ("no such light");
            });
        }
        // the light engine, as a MIDI controller plays it
        if (what == "flash" && q.size() == 2) return yesNo (s.processor.getEngine().isFlashOn (q[1].getIntValue() - 1));
        // "flash 3 lights": the lights a pad takes on the rig in use, by name ("none")
        if (what == "flash" && q.size() == 3 && q[2] == "lights")
            return s.processor.readShow ([&] (const Show& sh)
            {
                const int n = q[1].getIntValue() - 1;
                if (! juce::isPositiveAndBelow (n, (int) sh.flashes.size())) return juce::String ("no such pad");
                juce::StringArray out;
                for (int f : sh.flashes[(size_t) n].fixtures)
                    if (juce::isPositiveAndBelow (f, (int) sh.fixtures.size())) out.add (sh.fixtures[(size_t) f].name);
                return out.isEmpty() ? juce::String ("none") : out.joinIntoString (", ");
            });
        // "flash 3 setup": how a pad is set up: "look A5, latch, bump, in 0.5, out 1, takes position, to the downbeat, name Hit"
        // (only what it has: an empty pad is "empty")
        if (what == "flash" && q.size() == 3 && q[2] == "setup")
            return s.processor.readShow ([&] (const Show& sh)
            {
                const int n = q[1].getIntValue() - 1;
                if (! juce::isPositiveAndBelow (n, (int) sh.flashes.size())) return juce::String ("no such pad");
                const auto& f = sh.flashes[(size_t) n];
                if (f.isEmpty()) return juce::String ("empty");
                juce::StringArray out { "look " + presetLabel (f.preset) };
                if (f.latch) out.add ("latch");
                if (f.bump) out.add ("bump");
                if (f.attackBeats > 0.0f) out.add ("in " + juce::String (f.attackBeats));
                if (f.releaseBeats > 0.0f) out.add ("out " + juce::String (f.releaseBeats));
                if (f.part != FlashPart::All) out.add ("takes " + flashPartName (f.part));
                if (f.toDownbeat) out.add ("to the downbeat");
                if (f.name.isNotEmpty()) out.add ("name " + f.name);
                return out.joinIntoString (", ");
            });
        // the look that's on: "look" = A5 Red; a look of the library: look "A5" name | fade ("500 ms", "1 bar", "cut")
        // | empty; look "<light>" <channel>: that channel of the look that's on for one light ("255 sine 1 200 0.25":
        // value, effect, its rate in beats, high, phase)
        // "light "Par 1" place": where a light stands on the stage view, "0.25 0.15" (x, y: 0..1)
        if (what == "light" && q.size() == 3 && q[2] == "place")
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (const auto& f : sh.fixtures) if (f.name == q[1]) return juce::String (f.x, 2) + " " + juce::String (f.y, 2);
                return juce::String ("no such light");
            });
        if (all == "look")
        {
            const int a = s.processor.getEngine().getActivePreset();
            return presetLabel (a) + " " + s.processor.readShow ([a] (const Show& sh) { return sh.presets[(size_t) a].name; });
        }
        if (what == "look" && q.size() == 3)
            return s.processor.readShow ([&] (const Show& sh)
            {
                for (int i = 0; i < kAllPresets; ++i)
                    if (presetLabel (i) == q[1])
                    {
                        const auto& p = sh.presets[(size_t) i];
                        if (q[2] == "name") return p.name;
                        if (q[2] == "fade") return p.fadeBeats <= 0.0f && p.fadeMs <= 0.0f ? juce::String ("cut") : fadeDescription (p.fadeMs, p.fadeBeats);
                        if (q[2] == "empty") return yesNo (p.isEmpty());
                    }
                bool ok = false;
                const auto kind = kindFromName (q[2], &ok);
                const int a = s.processor.getEngine().getActivePreset();
                for (const auto& f : sh.fixtures)
                    if (f.name == q[1] && ok)
                        if (const auto* t = sh.typeOf (f); t != nullptr && t->indexOfKind (kind) >= 0)
                        {
                            const int ch = f.firstChannel() + t->indexOfKind (kind);
                            const auto& fx = sh.presets[(size_t) a].fx[(size_t) ch];
                            return juce::String (sh.presets[(size_t) a].values[(size_t) ch]) + " " + allFxShapeNames()[(int) fx.shape].toLowerCase()
                                   + " " + juce::String (fx.rate) + " " + juce::String ((int) fx.high) + " " + juce::String (fx.phase, 2);
                        }
                return juce::String ("(no such look or light)");
            });
        if (all == "master") { auto* p = s.processor.params.getParameter (HedronProcessor::paramMaster); return juce::String (p != nullptr ? juce::roundToInt (p->getValue() * 100.0f) : -1); }
        if (all == "lights tempo") return s.processor.isUsingHostTempo() ? "set" : "tapped";
        if (all == "live midi") return juce::String (s.engine.liveMidiSent());
        // Stage mode: what its screen says (the banner, the THEN line, the dots), whether the mouse is locked
        if (all == "stage banner") return s.stageSays.banner.isEmpty() ? juce::String ("none") : s.stageSays.banner;
        if (all == "stage then") return s.stageSays.then;
        if (all == "songs total") return setTotalText (set, songs);
        if (all == "set left") return clockText (s.stageView().setLeft);
        if (all == "stage dots") return s.stageSays.dots;
        if (all == "stage locked") return yesNo (s.stageSays.locked);
        if (all == "stage lock offer") return yesNo (s.stageSays.lockOffered);
        if (all == "full screen")
        {
            // is Hedron's content in a borderless window of its own over the screen (Stage mode's, Windows' Full), or
            // the window itself full screen (the Mac's Full, its green button)?
            if (auto* main = dynamic_cast<juce::ResizableWindow*> (host.shell.getTopLevelComponent()); main != nullptr && (main->isFullScreen() || (bool) main->getProperties()["scriptedFullScreen"])) return "yes";
            for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
                if (auto* w = dynamic_cast<juce::DocumentWindow*> (juce::Desktop::getInstance().getComponent (i));
                    w != nullptr && w != host.shell.getTopLevelComponent() && w->getTitleBarHeight() == 0 && w->getName() == "Hedron") return "yes";
            return "no";
        }
        if (all == "stage up") return yesNo (s.stageUp);
        // Stage mode's MIXES: the mix it shows ("closed"), the row picked ("Gtr Rene +3.0", "volume -4.0")
        if (all == "stage mixes") return s.stageSays.mixes.isEmpty() ? juce::String ("closed") : s.stageSays.mixes;
        if (all == "stage mix row") return s.stageSays.mixRow;
        // the mixer: mixer (connected | looking | lost | none), mixer name, mixer place, mixer buses (the in-ear mixes'
        // names), mixer sent (value changes sent), mixer channel <ch> (its name), mixer fader <ch>, mixer mute <ch>,
        // mixer send <ch> to <bus>, mixer send mute <ch> to <bus>, mixer bus <n>, mixer bus mute <n>, mixer main,
        // mixer main mute (levels in dB, one decimal, "-inf"); <ch>: 8, aux1, fx2
        if (what == "mixer")
        {
            auto& link = s.mixer;
            if (q.size() == 1) return link.stateText();
            const auto sub = q[1].toLowerCase();
            const auto k = link.kind();
            auto stripOf = [k] (const juce::String& t)
            {
                const auto lower = t.toLowerCase();
                const int n = lower.retainCharacters ("0123456789").getIntValue();
                if (lower.startsWith ("aux")) return deskInputs (k) + juce::jmax (1, n) - 1;
                if (lower.startsWith ("fx")) return deskInputs (k) + deskAuxes (k) + n - 1;
                return n - 1;
            };
            auto db = [] (float v) { return deskLaw::dbText (v); };
            if (sub == "name") return link.desk().name;
            if (sub == "place") { const auto m = s.placeMixer(); return m.isSet() ? m.name + " " + MixerLink::addressOf (m) : juce::String ("none"); }
            if (sub == "sent") return juce::String (link.sentCount());
            if (sub == "buses")
            {
                juce::StringArray names;
                for (int b : s.inEarMixes()) names.add (link.busName (b));
                return names.joinIntoString (", ");
            }
            if (sub == "channel" && q.size() == 3) return link.stripName (stripOf (q[2]));
            if (sub == "fader" && q.size() == 3) return db (link.level (0, stripOf (q[2])));
            if (sub == "mute" && q.size() == 3) return yesNo (link.muted (0, stripOf (q[2])));
            if (sub == "send" && q.size() == 5 && q[3] == "to") return db (link.level (q[4].getIntValue(), stripOf (q[2])));
            if (sub == "send" && q.size() == 6 && q[2] == "mute" && q[4] == "to") return yesNo (link.muted (q[5].getIntValue(), stripOf (q[3])));
            if (sub == "bus" && q.size() == 3) return db (link.mixVolume (q[2].getIntValue()));
            if (sub == "bus" && q.size() == 4 && q[2] == "mute") return yesNo (link.mixMuted (q[3].getIntValue()));
            if (sub == "main" && q.size() == 2) return db (link.mixVolume (0));
            if (sub == "main" && q.size() == 3 && q[2] == "mute") return yesNo (link.mixMuted (0));
        }
        // the made-up desk: what it holds (desk <path>: the value, a float with two decimals; desk db <path>: in dB)
        if (what == "desk" && q.size() >= 2)
        {
            auto* fake = s.mixer.fake();
            if (fake == nullptr) return "(no made-up desk)";
            const bool inDb = q[1] == "db" && q.size() == 3;
            const auto v = fake->value (inDb ? q[2] : q[1]);
            if (v.isVoid()) return "(the desk has no " + (inDb ? q[2] : q[1]) + ")";
            if (inDb) return deskLaw::dbText ((float) (double) v);
            if (v.isDouble()) return juce::String ((double) v, 2);
            return v.toString();
        }
        // "song 2 goes on": does the set go on into the next song after it (or wait for PLAY)?
        if (what == "song" && q.size() == 4 && q[2] == "goes" && q[3] == "on")
        {
            const int n = q[1].getIntValue() - 1;
            if (! juce::isPositiveAndBelow (n, (int) songs.size())) return "(no such song)";
            const auto* o = set.findOptions (set.markers[(size_t) songs[(size_t) n].marker].number);
            return yesNo (o != nullptr && o->goOn);
        }
        // "part start 2 3": where the light show thinks part 3 of song 2 starts (learned while playing)
        if (what == "part" && q[1] == "start")
            return s.processor.readShow ([&] (const Show& sh)
            {
                const int song = q[2].getIntValue() - 1, part = q[3].getIntValue() - 1;
                if (! juce::isPositiveAndBelow (song, (int) sh.songs.size()) || ! juce::isPositiveAndBelow (part, (int) sh.songs[(size_t) song].parts.size())) return juce::String ("(no such part)");
                return juce::String (sh.songs[(size_t) song].parts[(size_t) part].seconds, 2);
            });
        // the foot switch: "foot input", "foot Play / stop" (what the command listens for)
        if (what == "foot")
        {
            const auto map = s.engine.controlMap();
            const auto name = q.joinIntoString (" ", 1);
            if (name == "input") return map.input.isEmpty() ? juce::String ("none") : map.input;
            if (name == "connected") return yesNo (s.engine.controlInputNow().isNotEmpty());
            // "foot Play / stop pedal": which kind of pedal the command's control change is
            if (name.endsWithIgnoreCase (" pedal"))
                for (int c = 0; c < kControls; ++c)
                    if (controlName ((Control) c).equalsIgnoreCase (name.dropLastCharacters (6)))
                        return map.triggers[(size_t) c].kind != ControlTrigger::Kind::CC ? "-" : map.triggers[(size_t) c].everyPress ? "every press" : "held";
            for (int c = 0; c < kControls; ++c)
                if (controlName ((Control) c).equalsIgnoreCase (name)) return map.triggers[(size_t) c].text();
            return "(no such command)";
        }
        // the light rigs: rig (the one playing), rigs (the set's), place rig (what the place names: "none")
        if (all == "rig") return s.processor.readShow ([] (const Show& sh) { return sh.rigName(); });
        if (all == "rigs") return s.processor.readShow ([] (const Show& sh) { juce::StringArray n; for (const auto& r : sh.rigs) n.add (r.name); return n.joinIntoString (", "); });
        if (all == "place rig") return s.placeRig().isEmpty() ? juce::String ("none") : s.placeRig();
        // My looks read as intent: my look "<name>" (follows | kept as made | made for this rig: <reason> | made for <rig>),
        // my looks (how many follow: "3 of 4 follow")
        if (what == "my" && q[1] == "look" && q.size() == 3)
            return s.processor.readShow ([&q] (const Show& sh)
            {
                for (const auto& h : sh.handLooks)
                {
                    if (h.made.name != q[2] && sh.presets[(size_t) h.spec.index].name != q[2]) continue;
                    if (h.rig != sh.rigName() && (h.keep || ! h.follows)) return "made for " + h.rig;
                    if (h.keep) return juce::String ("kept as made");
                    return h.follows ? juce::String ("follows") : "made for this rig: " + h.reason;
                }
                return juce::String ("(no such look in My looks)");
            });
        if (all == "my looks")
            return s.processor.readShow ([] (const Show& sh)
            {
                const auto n = std::count_if (sh.handLooks.begin(), sh.handLooks.end(), [] (const HandLook& h) { return h.follows && ! h.keep; });
                return juce::String ((int) n) + " of " + juce::String ((int) sh.handLooks.size()) + " follow";
            });
        if (all == "show fixtures") return s.processor.readShow ([] (const Show& sh) { return juce::String ((int) sh.fixtures.size()); });
        // the light show's fixture types: "show types" (their names), show type "<name>" (its channels),
        // show type "<name>" shape | wheel (the colour wheel's slots)
        if (all == "show types") return s.processor.readShow ([&names] (const Show& sh) { return names (sh.types); });
        if (what == "show" && q[1] == "type")
            return s.processor.readShow ([&q] (const Show& sh)
            {
                for (const auto& t : sh.types)
                {
                    if (t.name != q[2]) continue;
                    if (q[3] == "shape") return shapeName (t.shape);
                    if (q[3] == "wheel")
                    {
                        juce::StringArray slots;
                        for (const auto& [colour, value] : t.wheel) slots.add (colour + " " + juce::String (value));
                        return slots.isEmpty() ? juce::String ("none") : slots.joinIntoString (", ");
                    }
                    return t.channelListString();
                }
                return juce::String ("(no such type)");
            });

        // the gig check, the place, the devices
        if (all == "problems") return juce::String (gigProblems (s.gigCheck()));
        if (all == "gig ms")
        {
            // how long one gig check takes (the sheet and the Set tab run it every second), the best of five
            double best = 1.0e9;
            for (int i = 0; i < 5; ++i)
            {
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                (void) s.gigCheck();
                best = std::min (best, juce::Time::getMillisecondCounterHiRes() - t0);
            }
            return juce::String (best, 1);
        }
        if (all == "gig")
        {
            juce::StringArray lines;
            for (const auto& item : s.gigCheck()) lines.add ((item.level == GigItem::Level::Problem ? "PROBLEM " : item.level == GigItem::Level::Advice ? "advice " : "ok ")
                                                             + (item.group.isNotEmpty() ? "[" + item.group + "] " : juce::String()) + item.text);
            return lines.joinIntoString (" | ");
        }
        if (all == "theme") return sl::ui::themeName (sl::ui::themeRef()) + (sl::ui::themePicked() ? "" : " (not picked)");
        if (all == "place") return s.placeChosen() ? s.layout().name : juce::String ("none");
        // brightness trims: the show's (what plays) and the place's ("front 70, back 120"; "none" when all are 100 %)
        if (all == "trims" || all == "place trims")
        {
            const auto place = s.layout();
            const auto t = all == "trims" ? s.processor.readShow ([] (const Show& sh) { return sh.trims; })
                                          : place.hasTrims ? place.trims : neutralTrims();
            juce::StringArray out;
            for (auto role : kTrimRoles)
                if (const int v = juce::roundToInt (t[(size_t) role] * 100.0f); v != 100) out.add (roleName (role) + " " + juce::String (v));
            return out.isEmpty() ? juce::String ("none") : out.joinIntoString (", ");
        }
        if (all == "places") return names (s.layouts());
        if (what == "place" && q[1] == "role")
        {
            const auto asked = q.joinIntoString (" ", 2);
            for (int r = 0; r < kRoles; ++r)
                if (asked.equalsIgnoreCase (roleName ((Role) r)) || asked.equalsIgnoreCase (roleKey ((Role) r))) return routeLabel (s.outputNames(), s.engine.numOutputs(), s.layout().outputs[(size_t) r]);
        }
        if (all == "interface") return s.engine.deviceName();
        if (all == "real interface") return s.engine.realDeviceName();
        if (all == "pending place") return s.pendingPlace.isEmpty() ? juce::String ("none") : s.pendingPlace;
        if (all == "place away") return s.placeAway().isEmpty() ? juce::String ("no") : s.placeAway();
        if (all == "place interface") return s.layout().deviceName.isEmpty() ? juce::String ("none") : s.layout().deviceName;
        if (all == "offer")
        {
            const auto places = s.layouts();
            return s.offer.name.isEmpty() ? juce::String ("none")
                                          : s.offer.name + " > " + (juce::isPositiveAndBelow (s.offer.place, (int) places.size()) ? places[(size_t) s.offer.place].name : juce::String ("new"));
        }
        if (all == "spoken") return s.lastSpoken.isEmpty() ? juce::String ("nothing") : s.lastSpoken;
        if (all == "role voices") return s.roleVoicesReady() ? "ready" : "not yet";
        if (all == "outputs") return juce::String (s.engine.numOutputs());
        if (all == "output names") return juce::JSON::toString (s.outputNames().toVar(), true);
        if (what == "received")
        {
            // what the app sent to a made-up device ("received Fake Helix"); the newest of that name
            // (of several with that name: "received Twin 1" is the first made, "received Twin" the newest)
            std::vector<FakeMidi*> named;
            for (auto& fake : fakes) if (fake->name == q[1]) named.push_back (fake.get());
            if (auto* fake = named.empty() ? nullptr : q.size() > 2 ? named[(size_t) juce::jlimit (1, (int) named.size(), q[2].getIntValue()) - 1] : named.back())
            {
                const juce::ScopedLock sl (fake->lock);
                return fake->got.isEmpty() ? juce::String ("nothing") : fake->got.joinIntoString (", ");
            }
            return "(no such made-up device)";
        }
        if (all == "midi outs") return s.engine.midiOutputs().joinIntoString (", ");
        if (all == "midi ins") return s.engine.midiInputs().joinIntoString (", ");
        if (all == "pad inputs") return s.engine.padInputs().joinIntoString (", ");
        if (all == "lights") return s.processor.readShow ([] (const Show& sh) { return juce::String ((int) sh.output.mode) + " " + sh.output.deviceName; });
        if (all == "lights status") return s.processor.getOutputStatus();
        // the lights' MIDI settings (Lights > MIDI): lights midi channel | notes | first note | flash note | master cc |
        // blackout cc | tempo | bpm | tap cc | program change | encode | first channel | universe 2 | dmx 1 | rate |
        // art-net universe | sacn universe | table (the table's file name, "none") | table size (channels mapped)
        if (all.startsWith ("lights midi "))
            return s.processor.readShow ([k = all.fromFirstOccurrenceOf ("lights midi ", false, false)] (const Show& sh) -> juce::String
            {
                const auto& m = sh.midiIn; const auto& o = sh.output;
                if (k == "channel") return juce::String (m.channel);
                if (k == "notes") return m.notesSelectParts ? "parts" : "looks";
                if (k == "first note") return juce::String (m.firstNote);
                if (k == "flash note") return juce::String (m.flashFirstNote);
                if (k == "master cc") return juce::String (m.masterCC);
                if (k == "blackout cc") return juce::String (m.blackoutCC);
                if (k == "tempo") return m.followHost ? "set" : "fixed";
                if (k == "bpm") return juce::String (m.freeBpm, 1);
                if (k == "tap cc") return juce::String (m.tapCC);
                if (k == "program change") return yesNo (m.programChange);
                if (k == "encode") return o.encode == MidiEncodeMode::NoteVelocity ? "notes" : o.encode == MidiEncodeMode::ControlChange ? "cc" : "table";
                if (k == "first channel") return juce::String (o.baseChannel);
                if (k == "universe 2") return juce::String (o.universe2Channel);
                if (k == "dmx 1") return juce::String (o.noteOffset);
                if (k == "rate") return juce::String (juce::roundToInt (o.rateHz));
                if (k == "art-net universe") return juce::String (o.artNetUniverse);
                if (k == "sacn universe") return juce::String (o.sacnUniverse);
                if (k == "sacn priority") return juce::String (o.sacnPriority);
                if (k == "table") return o.boxSetupName.isEmpty() ? juce::String ("none") : o.boxSetupName;
                if (k == "table size") { int n = 0; for (auto v : o.boxMap) if (v != 0) ++n; return juce::String (n); }
                return "(no such setting)";
            });
        if (all == "limiter") return yesNo (s.engine.limiterOn());
        // recording: rec (off | ready | recording), rec text ("REC 0:03"), stage rec, last take (its folder's name),
        // last take files (the files in it), last take info (take.txt on one line), inputs (open), volume (dB)
        if (all == "rec") return s.recState() == AppSession::Rec::Off ? "off" : s.recState() == AppSession::Rec::Ready ? "ready" : "recording";
        if (all == "rec text") return s.recText();
        if (all == "rec detail") return s.recDetail();
        if (all == "stage rec") return s.stageSays.rec;
        if (all == "rec whole") return yesNo (s.settings.recordWhole());
        if (all == "recordings folder") return s.settings.recordingsFolder().getFullPathName();
        if (all == "last take") return s.lastTake.isDirectory() ? s.lastTake.getFileName() : juce::String ("none");
        if (all == "last take files")
        {
            juce::StringArray names;
            for (const auto& f : s.lastTake.findChildFiles (juce::File::findFiles, false)) names.add (f.getFileName());
            names.sort (true);
            return names.joinIntoString (", ");
        }
        if (all == "last take info") return s.lastTake.getChildFile ("take.txt").loadFileAsString().replace ("\n", " | ");
        if (all == "last take seconds")
        {
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            for (const auto& f : s.lastTake.findChildFiles (juce::File::findFiles, false, "*.wav"))
                if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); r != nullptr)
                    return juce::String ((double) r->lengthInSamples / r->sampleRate, 2);
            return "0";
        }
        if (all == "inputs") return juce::String (s.engine.numInputs());
        if (all == "volume")
        {
            const float v = set.outputVolume;
            return v <= 0.001f ? juce::String ("-inf dB") : juce::String (juce::Decibels::gainToDecibels (v), 1) + " dB";
        }
        if (all == "voice") return s.settings.voice();
        if (all == "setup done") return yesNo (s.settings.setupDone());
        if (all == "recent")
        {
            juce::StringArray n;
            for (const auto& path : s.settings.recentSets()) n.add (juce::File (path).getFileNameWithoutExtension());
            return n.joinIntoString (", ");
        }

        // the window
        if (all == "sheet") return host.sheetTitle().isEmpty() ? juce::String ("none") : host.sheetTitle();
        if (all == "title") return host.shell.getTopLevelComponent()->getName();
        if (all == "dialog") return scriptedFiles().lastTitle;
        if (all == "focus") return describe (Comp::getCurrentlyFocusedComponent());
        if (all == "tab")
        {
            std::function<juce::TabbedComponent* (Comp&)> tabsIn = [&] (Comp& c) -> juce::TabbedComponent*
            {
                if (auto* t = dynamic_cast<juce::TabbedComponent*> (&c)) return t;
                for (auto* child : c.getChildren()) if (auto* t = tabsIn (*child)) return t;
                return nullptr;
            };
            // the tab by its F key ("F4 LIGHTS"), the same on the Mac (whose tab says "⌘4 LIGHTS") and on Windows
            if (auto* t = tabsIn (host.shell))
                if (auto* b = t->getTabbedButtonBar().getTabButton (t->getCurrentTabIndex())) return b->getTitle().isNotEmpty() ? b->getTitle() : t->getCurrentTabName();
            return {};
        }
        if (all == "tabs")
        {
            // every tab by its F key, in order ("F1 SET, F2 SHOW, ..."); "tab labels": what they say on screen
            std::function<juce::TabbedComponent* (Comp&)> tabsIn = [&] (Comp& c) -> juce::TabbedComponent*
            {
                if (auto* t = dynamic_cast<juce::TabbedComponent*> (&c)) return t;
                for (auto* child : c.getChildren()) if (auto* t = tabsIn (*child)) return t;
                return nullptr;
            };
            juce::StringArray names;
            if (auto* t = tabsIn (host.shell))
                for (int i = 0; i < t->getNumTabs(); ++i)
                    if (auto* b = t->getTabbedButtonBar().getTabButton (i)) names.add (b->getTitle().isNotEmpty() ? b->getTitle() : b->getButtonText());
            return names.joinIntoString (", ");
        }
        if (all == "tab labels")
        {
            std::function<juce::TabbedComponent* (Comp&)> tabsIn = [&] (Comp& c) -> juce::TabbedComponent*
            {
                if (auto* t = dynamic_cast<juce::TabbedComponent*> (&c)) return t;
                for (auto* child : c.getChildren()) if (auto* t = tabsIn (*child)) return t;
                return nullptr;
            };
            if (auto* t = tabsIn (host.shell)) return t->getTabNames().joinIntoString (", ");
            return {};
        }
        if (all == "alert")
        {
            auto* alert = dynamic_cast<juce::AlertWindow*> (Comp::getCurrentlyModalComponent());
            if (alert == nullptr) return "none";
            juce::StringArray buttons;
            for (auto* child : alert->getChildren()) if (auto* b = dynamic_cast<juce::Button*> (child)) buttons.add (b->getButtonText());
            return alert->getName() + " [" + buttons.joinIntoString (" | ") + "]";
        }
        if (what == "appmenu")
        {
            // a menu of the menu bar with the keys it shows: "Save (⌘S) | Save as... (⇧⌘S) | ..." (Windows: Ctrl+S)
            juce::MenuBarModel* model = nullptr;
           #if JUCE_MAC
            model = juce::MenuBarModel::getMacMainMenu();
           #endif
            if (model == nullptr) model = dynamic_cast<juce::MenuBarModel*> (host.shell.getTopLevelComponent());
            if (model == nullptr) return "there is no menu bar";
            const auto name = q.joinIntoString (" ", 1).trim();
            juce::PopupMenu menu;
            const int index = model->getMenuBarNames().indexOf (name, true);
           #if JUCE_MAC
            if (index < 0 && name == "Hedron" && juce::MenuBarModel::getMacExtraAppleItemsMenu() != nullptr) menu = *juce::MenuBarModel::getMacExtraAppleItemsMenu();
            else
           #else
            if (index < 0 && name == "Hedron") menu = model->getMenuForIndex (model->getMenuBarNames().indexOf ("File"), "File");
            else
           #endif
            if (index >= 0) menu = model->getMenuForIndex (index, name);
            else return "no such menu";
            juce::StringArray lines;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            {
                const auto& item = it.getItem();
                if (item.isSeparator || item.text.isEmpty()) continue;
                // the Mac's menu shows the key its command manager has for the item, Windows' the item's own text
                auto shown = item.shortcutKeyDescription;
               #if JUCE_MAC
                shown = {};
                if (item.commandManager != nullptr)
                    if (const auto k = item.commandManager->getKeyMappings()->getKeyPressesAssignedToCommand (item.itemID); ! k.isEmpty()) shown = keys::describe (k[0]);
               #endif
                lines.add (item.text + (shown.isNotEmpty() ? " (" + shown + ")" : juce::String()) + (item.isTicked ? " (ticked)" : "") + (item.isEnabled ? "" : " (off)"));
            }
            return lines.joinIntoString (" | ");
        }
        // the window: its size inside the title bar ("1320 x 852"), View > UI size ("100 %")
        if (all == "window size") { auto* top = host.shell.getTopLevelComponent(); return juce::String (top->getWidth()) + " x " + juce::String (top->getHeight()); }
        if (all == "ui size") return juce::String (juce::roundToInt (juce::Desktop::getInstance().getGlobalScaleFactor() * 100.0f)) + " %";
        if (all == "menu")
        {
            juce::StringArray lines;
            for (const auto& item : menuItems()) lines.add (item.text + (item.ticked ? " (ticked)" : "") + (item.enabled ? "" : " (off)"));
            return lines.isEmpty() ? juce::String ("none") : lines.joinIntoString (" | ");
        }
        if (what == "file") return yesNo (juce::File (q.joinIntoString (" ", 1)).exists());
        if (what == "filetext") return juce::File (q.joinIntoString (" ", 1)).loadFileAsString();   // a file's text ("expect filetext <path> contains ...")
        if (what == "button")
        {
            // a button on screen that says exactly this (not one that only mentions it, as "visible" finds)
            for (auto* c : everythingOnScreen())
                if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->isShowing() && b->getButtonText().equalsIgnoreCase (q[1])) return "yes";
            return "no";
        }
        if (what == "text" || what == "enabled" || what == "visible" || what == "on" || what == "tooltip")
        {
            int i = 1;
            const auto found = control (q, i, {}, false);
            if (what == "visible") return yesNo (found.comp != nullptr && inTheWay (*found.comp).isEmpty());
            if (found.comp == nullptr) return "(" + found.problem + ")";
            if (what == "enabled") return yesNo (found.comp->isEnabled());
            if (what == "tooltip") return tooltipOf (*found.comp);
            if (what == "on") { auto* b = dynamic_cast<juce::Button*> (found.comp); return yesNo (b != nullptr && b->getToggleState()); }
            if (auto* editor = dynamic_cast<juce::TextEditor*> (found.comp)) return editor->getText();
            return saysOf (*found.comp)[0];
        }
        if (what == "value")   // a slider's value
        {
            int i = 1;
            const auto found = control (q, i, [] (Comp& c) { return dynamic_cast<juce::Slider*> (&c) != nullptr; }, false);
            if (found.comp == nullptr) return "(" + found.problem + ")";
            return juce::String (dynamic_cast<juce::Slider*> (found.comp)->getValue(), 0);
        }
        return "(expect doesn't know \"" + all + "\")";
    }

    bool holds (const juce::StringArray& w, const juce::String& line, juce::String& was)
    {
        static const juce::StringArray ops { "=", "!=", "contains", "lacks", "<", ">", "~" };
        int op = -1, at_ = 1;
        for (; at_ < w.size(); ++at_) if ((op = ops.indexOf (w[at_])) >= 0) break;
        if (op < 0) { was = "(no =, !=, contains, lacks, <, > or ~ on the line)"; return false; }
        juce::StringArray q (w);
        q.removeRange (at_, q.size() - at_);
        q.remove (0);
        auto want = after (line, ops[op]);
        was = query (q).trim();
       #if JUCE_WINDOWS
        // the scripts write paths with "/" ($TMP/Shared/Gig): Windows answers with "\", compared alike
        want = want.replaceCharacter ('\\', '/');
        was = was.replaceCharacter ('\\', '/');
       #endif
        switch (op)
        {
            case 0: return was.equalsIgnoreCase (want);
            case 1: return ! was.equalsIgnoreCase (want);
            case 2: return was.containsIgnoreCase (want);
            case 3: return ! was.containsIgnoreCase (want);
            case 4: return was.getDoubleValue() < want.getDoubleValue();
            case 5: return was.getDoubleValue() > want.getDoubleValue();
            default: return std::abs (was.getDoubleValue() - want.getDoubleValue()) <= 0.3;
        }
    }

    //==============================================================================
    void snapshot (const juce::String& name)
    {
        auto write = [this] (Comp& c, const juce::String& file)
        {
            const auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
            const auto f = logFile.getSiblingFile (file + ".png");
            f.deleteFile();
            if (auto out = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (image, *out);
        };
        write (host.shell, name);
        // a question or a menu is a window of its own
        auto& desktop = juce::Desktop::getInstance();
        int n = 1;
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* top = desktop.getComponent (i); top != nullptr && top != host.shell.getTopLevelComponent() && top->isVisible() && top->getWidth() > 0)
                write (*top, name + "-window" + juce::String (++n));
    }

    ScriptHost host;
    juce::StringArray lines;
    juce::File logFile;
    juce::String tmp, scripts, log;
    int at = 0, failed = 0, gap = 150;
    double timeout = 2000.0, waitingSince = 0.0;
    bool started = false;
    std::set<int> held;
    std::vector<std::unique_ptr<FakeMidi>> fakes;
    static inline juce::JUCEApplicationBase::CreateInstanceFunction createInstanceWas = nullptr;
};

void AppScript::ownKeyboard()
{
   #if JUCE_MAC
    if (Run::createInstanceWas != nullptr) return;
    // JUCE asks the system which window has the keyboard only in a standalone app; told it isn't one, it keeps
    // track of the focus by itself, as in a plugin's window
    Run::createInstanceWas = juce::JUCEApplicationBase::createInstance;
    juce::JUCEApplicationBase::createInstance = nullptr;
    hedronScriptOwnScreen();
   #endif
}

AppScript::AppScript (ScriptHost host, const juce::File& script)
{
    // from the first step on, the app sends MIDI only to the devices this script makes up: never to a real Helix or
    // lights box that happens to be plugged in
    // (the real ones are the outputs there before the run: a made-up device's identifier isn't the one the list shows)
    juce::StringArray real;
    for (const auto& d : juce::MidiOutput::getAvailableDevices()) real.add (d.identifier);
    midiOutputGuard() = [real] (const juce::MidiDeviceInfo& d) { return ! real.contains (d.identifier); };
    run = std::make_unique<Run> (std::move (host), script);
}

AppScript::~AppScript() = default;   // (the guard stays to the end of the run: the app still closes its set after this)

} // namespace sl::app
