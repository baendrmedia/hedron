#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <functional>

namespace sl
{

/** A test run (the app's script mode, HEDRON_APP_SCRIPT) may only send to the MIDI devices it made up itself: a real
    Helix or lights box plugged into the computer must never get a test's messages. The script sets the guard; when
    it's empty, every device is there as usual (the plugin, the app in use). */
inline std::function<bool (const juce::MidiDeviceInfo&)>& midiOutputGuard()
{
    static std::function<bool (const juce::MidiDeviceInfo&)> guard;
    return guard;
}

/** The MIDI outputs Hedron may use: all of them, or in a test run only the made-up ones. Use this instead of
    juce::MidiOutput::getAvailableDevices() everywhere Hedron opens an output. */
inline juce::Array<juce::MidiDeviceInfo> usableMidiOutputs()
{
    auto all = juce::MidiOutput::getAvailableDevices();
    if (const auto& guard = midiOutputGuard())
        all.removeIf ([&guard] (const juce::MidiDeviceInfo& d) { return ! guard (d); });
    return all;
}

} // namespace sl
