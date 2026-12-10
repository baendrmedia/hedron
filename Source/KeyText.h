#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** The Hedron app's keys besides the F keys, and how they are written where the app shows them. Mac laptops send
    brightness and volume on the F keys unless fn is held, so every F key the app uses has a second key:
        the tabs        F1..F6    and  Cmd+1..6 (Mac) / Ctrl+1..6 (Windows)
        Stage mode      F12       and  Cmd+Return / Ctrl+Enter
        full screen     F11       and  Ctrl+Cmd+F (the Mac's own key for it)
        Setup           Cmd+, (the Mac's Settings key) / Ctrl+,
    The plugin keeps its F keys only: inside REAPER the Cmd and Ctrl keys are REAPER's. */
namespace sl::keys
{

#if JUCE_MAC
constexpr bool mac = true;
#else
constexpr bool mac = false;
#endif

/** "⌘" on the Mac, "Ctrl+" elsewhere: what goes in front of a key held with Cmd (Ctrl). */
inline juce::String cmd() { return mac ? juce::String (juce::CharPointer_UTF8 ("\xe2\x8c\x98")) : juce::String ("Ctrl+"); }
/** A tab's second key: "⌘1" / "Ctrl+1". */
inline juce::String tab (int n) { return cmd() + juce::String (n); }
/** Stage mode's second key: "⌘Return" / "Ctrl+Enter". */
inline juce::String stage() { return mac ? cmd() + "Return" : juce::String ("Ctrl+Enter"); }
/** Full screen: "⌃⌘F" on the Mac, "F11" elsewhere. */
inline juce::String fullScreen() { return mac ? juce::String (juce::CharPointer_UTF8 ("\xe2\x8c\x83\xe2\x8c\x98" "F")) : juce::String ("F11"); }

inline bool plainCmd (const juce::KeyPress& k)
{
    const auto m = k.getModifiers();
    return m.isCommandDown() && ! m.isAltDown() && ! m.isShiftDown() && (! mac || ! m.isCtrlDown());
}

/** Cmd+1..9 (Ctrl+1..9 on Windows), the number row or the number pad: the tab's number, else 0. */
inline int tabNumber (const juce::KeyPress& k)
{
    if (! plainCmd (k)) return 0;
    const int code = k.getKeyCode();
    if (code >= '1' && code <= '9') return code - '0';
    if (code >= juce::KeyPress::numberPad1 && code <= juce::KeyPress::numberPad9) return code - juce::KeyPress::numberPad0;
    return 0;
}

/** Cmd+Return (Ctrl+Enter): Stage mode, as F12. */
inline bool isStageKey (const juce::KeyPress& k) { return plainCmd (k) && k.getKeyCode() == juce::KeyPress::returnKey; }

/** Ctrl+Cmd+F on the Mac (F11 everywhere is checked on its own). */
inline bool isFullScreenKey (const juce::KeyPress& k)
{
    const auto m = k.getModifiers();
    return mac && m.isCommandDown() && m.isCtrlDown() && ! m.isAltDown() && ! m.isShiftDown()
        && juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode()) == 'f';
}

/** Cmd+, (Ctrl+,): Setup, the app's settings. */
inline bool isSettingsKey (const juce::KeyPress& k) { return plainCmd (k) && k.getKeyCode() == ','; }

/** A key as the menus write it: "⌘S", "⇧⌘S", "⌘1", "⌘Return", "⌃⌘F" on the Mac; "Ctrl+S", "Shift+Ctrl+S",
    "Ctrl+1", "Ctrl+Enter", "F11" on Windows; "Space", "Page Up", "Page Down" on both. */
inline juce::String describe (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    const auto m = k.getModifiers();
    if (code == juce::KeyPress::spaceKey) return "Space";
    if (code == juce::KeyPress::pageUpKey) return "Page Up";
    if (code == juce::KeyPress::pageDownKey) return "Page Down";
    if (code == juce::KeyPress::returnKey && m.isCommandDown()) return stage();
    if (code == juce::KeyPress::F11Key) return "F11";
    if (code >= juce::KeyPress::F1Key && code <= juce::KeyPress::F12Key) return "F" + juce::String (code - juce::KeyPress::F1Key + 1);
    if (mac && m.isCtrlDown() && m.isCommandDown()) return juce::String (juce::CharPointer_UTF8 ("\xe2\x8c\x83")) + cmd() + juce::String::charToString ((juce::juce_wchar) code).toUpperCase();
    const auto key = juce::String::charToString ((juce::juce_wchar) code).toUpperCase();
    if (mac) return (m.isShiftDown() ? juce::String (juce::CharPointer_UTF8 ("\xe2\x87\xa7")) : juce::String()) + cmd() + key;
    return juce::String (m.isShiftDown() ? "Shift+" : "") + cmd() + key;
}

} // namespace sl::keys
