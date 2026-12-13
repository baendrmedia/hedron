#include "OutputThread.h"
#include "MidiGuard.h"
#include "AppLogic.h"

namespace sl
{

OutputThread::OutputThread (FrameSource s)
    : juce::Thread ("Hedron output"), source (std::move (s))
{
    startThread (juce::Thread::Priority::high);
}

OutputThread::~OutputThread()
{
    stopThread (2000);
    const juce::ScopedLock sl (configLock);
    dmx.close();
    midiOut.reset();
    net.close();
}

juce::StringArray OutputThread::listDevices (OutputMode mode)
{
    juce::StringArray names;
    if (mode == OutputMode::OpenDmx || mode == OutputMode::UsbPro)
    {
        if (! netdmx::testRun()) names = OpenDmxPort::listDevices();   // (both FTDI; a test run opens no real interface)
    }
    else if (mode == OutputMode::MidiDevice)
    {
        for (auto& d : usableMidiOutputs())
            names.add (d.name);
        names = app::uniqueDeviceNames (names);   // two boxes of the same name: the second is "... #2"
    }
    return names;
}

juce::String OutputThread::proStatus() const
{
    if (dmx.proFirmware().isEmpty())
        return "It doesn't answer like a DMX USB Pro. An Open DMX cable? Pick Open DMX instead.";
    return "DMX out (DMX USB Pro, firmware " + dmx.proFirmware() + ")"
           + (proSecondPatched ? juce::String (". It sends DMX 1-512 only: the lights on 2/... stay dark") : juce::String());
}

void OutputThread::setStatus (const juce::String& s, bool ok)
{
    const juce::ScopedLock sl (statusLock);
    status = s;
    healthy.store (ok);
}

juce::String OutputThread::getStatus() const
{
    const juce::ScopedLock sl (statusLock);
    return status;
}

void OutputThread::configure (const OutputSettings& newSettings)
{
    const juce::ScopedLock sl (configLock);
    settings = newSettings;
    dmx.close();
    midiOut.reset();
    net.close();
    netFailing = false;
    encoder.reset();
    reconnectCountdown.store (0);

    switch (settings.mode)
    {
        case OutputMode::Off:
            setStatus ("Output off", false);
            break;

        case OutputMode::MidiPluginOut:
            setStatus ("Sending MIDI out of the plugin. Route this track's MIDI to the DoReMiDi box.", true);
            break;

        case OutputMode::MidiDevice:
        {
            auto devices = usableMidiOutputs();
            // by its name; or the one device that's the same apart from what the system adds (Windows calls a box
            // "2- MTD" on another USB port)
            juce::StringArray names;
            for (auto& d : devices) names.add (d.name);
            names = app::uniqueDeviceNames (names);
            int at = app::matchMidiDevice (names, settings.deviceName);
            if (at < 0 && settings.deviceName.isEmpty())
                for (int i = 0; i < names.size() && at < 0; ++i)
                    if (names[i].containsIgnoreCase ("doremidi")) at = i;
            if (at >= 0) midiOut = juce::MidiOutput::openDevice (devices[at].identifier);

            if (midiOut != nullptr)
                setStatus ("MIDI to " + names[at], true);
            else
                setStatus (settings.deviceName.isEmpty() ? "Pick a MIDI output" : "MIDI output \"" + settings.deviceName + "\" not found", false);
            break;
        }

        case OutputMode::OpenDmx:
        {
            juce::String err;
            if (netdmx::testRun())
                setStatus ("A test run opens no DMX interface", false);
            else if (dmx.open (settings.deviceName, err))
                setStatus ("DMX out (Open DMX)", true);
            else
                setStatus (err, false);
            break;
        }

        case OutputMode::UsbPro:
        {
            juce::String err;
            if (netdmx::testRun())
                setStatus ("A test run opens no DMX interface", false);
            else if (dmx.open (settings.deviceName, err, true))
                setStatus (proStatus(), dmx.proFirmware().isNotEmpty());
            else
                setStatus (err, false);
            break;
        }

        case OutputMode::ArtNet:
        case OutputMode::Sacn:
        {
            juce::String err;
            if (net.open (settings, err))
                setStatus (net.describe(), true);
            else
                setStatus (err, false);
            break;
        }
    }
}

void OutputThread::run()
{
    DmxFrame frame {};
    ChannelMask patched {};

    while (! threadShouldExit())
    {
        OutputMode mode;
        float rate;
        {
            const juce::ScopedLock sl (configLock);
            mode = settings.mode;
            rate = settings.rateHz;
        }

        if (mode == OutputMode::OpenDmx || mode == OutputMode::UsbPro)
        {
            const bool pro = mode == OutputMode::UsbPro;
            source (frame, patched);
            juce::String err;
            bool ok = false;
            {
                const juce::ScopedLock sl (configLock);
                ok = dmx.isOpen() && dmx.sendFrame (frame, err);
                if (! ok && dmx.isOpen())
                {
                    dmx.close();
                    setStatus (err + " Reconnecting...", false);
                }
            }

            if (! ok)
            {
                // try to reopen about once a second
                if (! netdmx::testRun() && reconnectCountdown.fetch_sub (1) <= 0)
                {
                    reconnectCountdown.store (20);
                    const juce::ScopedLock sl (configLock);
                    juce::String e;
                    if (dmx.open (settings.deviceName, e, pro))
                        setStatus (pro ? proStatus() : juce::String ("DMX out (Open DMX)"), ! pro || dmx.proFirmware().isNotEmpty());
                }
                wait (50);
            }
            else if (pro)
            {
                // the Pro makes the DMX itself: a message per frame, at the frame rate (the box keeps sending the
                // last one in between)
                const bool second = std::any_of (patched.begin() + kUniverse, patched.end(), [] (bool b) { return b; });
                if (second != proSecondPatched)
                {
                    proSecondPatched = second;
                    const juce::ScopedLock sl (configLock);
                    setStatus (proStatus(), dmx.proFirmware().isNotEmpty());
                }
                wait (juce::jmax (4, juce::roundToInt (1000.0f / juce::jmax (5.0f, rate))));
            }
            else
            {
                // sendFrame already paces at the DMX wire rate; slow down further if asked
                const int extra = juce::jmax (0, juce::roundToInt (1000.0f / juce::jmax (5.0f, rate)) - 24);
                if (extra > 0) wait (extra);
            }
        }
        else if (mode == OutputMode::MidiDevice)
        {
            // at the frame rate, and at once when a light jumps (looked at every 4 ms, at most one frame per 8 ms)
            source (frame, patched);
            const double now = juce::Time::getMillisecondCounterHiRes();
            const double since = now - lastMidiSentMs;
            if (since >= 1000.0 / juce::jmax (5.0f, rate) || (since >= 8.0 && MidiDmxEncoder::jumped (lastMidiFrame, frame, patched)))
            {
                lastMidiSentMs = now;
                lastMidiFrame = frame;
                const juce::ScopedLock sl (configLock);
                if (midiOut != nullptr)
                    encoder.encode (settings, frame, patched, [this] (const juce::MidiMessage& m) { midiOut->sendMessageNow (m); });
            }
            wait (4);
        }
        else if (mode == OutputMode::ArtNet || mode == OutputMode::Sacn)
        {
            // as the MIDI: at the frame rate, and at once when a light jumps (a strobe keeps its beat)
            source (frame, patched);
            const double now = juce::Time::getMillisecondCounterHiRes();
            const double since = now - lastNetSentMs;
            if (since >= 1000.0 / juce::jmax (5.0f, rate) || (since >= 8.0 && MidiDmxEncoder::jumped (lastNetFrame, frame, patched)))
            {
                lastNetSentMs = now;
                lastNetFrame = frame;
                // as many universes as the lights are patched on (universe 1 always)
                int universes = 1;
                for (int c = kChannels; --c >= kUniverse;) if (patched[(size_t) c]) { universes = c / kUniverse + 1; break; }
                const juce::ScopedLock sl (configLock);
                if (net.isOpen())
                {
                    juce::String err;
                    const bool ok = net.send (frame, universes, err);
                    if (ok == netFailing)
                    {
                        netFailing = ! ok;
                        setStatus (ok ? net.describe() : err, ok);
                    }
                }
            }
            wait (4);
        }
        else
        {
            wait (100);
        }
    }
}

} // namespace sl
