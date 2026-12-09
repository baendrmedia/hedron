#pragma once

#include "MidiDmxEncoder.h"
#include "OpenDmx.h"
#include "NetDmx.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <functional>

namespace sl
{

/** Sends frames to devices the plugin talks to directly (Open DMX, a MIDI output port, Art-Net or sACN),
    on its own thread so the audio thread never waits for hardware.
    The "MIDI out of plugin" mode doesn't use this thread: that goes through the host. */
class OutputThread : private juce::Thread
{
public:
    /** Copies the latest frame and the patched-channel mask. Called from the output thread. */
    using FrameSource = std::function<void (DmxFrame&, ChannelMask&)>;

    explicit OutputThread (FrameSource source);
    ~OutputThread() override;

    /** Opens the device for the mode (closing any previous one). Message thread only. */
    void configure (const OutputSettings& settings);

    juce::String getStatus() const;
    bool isHealthy() const { return healthy.load(); }

    static juce::StringArray listDevices (OutputMode mode);

private:
    void run() override;
    void setStatus (const juce::String& s, bool ok);
    juce::String proStatus() const;   // the DMX USB Pro: what it said, or that it didn't answer

    FrameSource source;

    juce::CriticalSection configLock;
    OutputSettings settings;
    OpenDmxPort dmx;
    std::unique_ptr<juce::MidiOutput> midiOut;
    NetDmxSender net;
    DmxFrame lastNetFrame {};       // the last frame sent over the network (run() only)
    double lastNetSentMs = 0.0;
    bool netFailing = false;
    bool proSecondPatched = false;  // the Pro: lights patched past DMX 512 (it can't reach them)
    MidiDmxEncoder encoder;
    DmxFrame lastMidiFrame {};      // the last frame sent (run() only)
    double lastMidiSentMs = 0.0;

    mutable juce::CriticalSection statusLock;
    juce::String status { "Output off" };
    std::atomic<bool> healthy { false };
    std::atomic<int> reconnectCountdown { 0 };
};

} // namespace sl
