#pragma once

#include "Model.h"
#include <memory>
#include <vector>

namespace sl
{

/** The Enttec DMX USB Pro's messages (and its clones': DMXking ultraDMX, ...): 0x7E, label, length (low byte
    first), the data, 0xE7. The box makes the DMX itself. */
namespace usbpro
{
    constexpr uint8_t kStart = 0x7e, kEnd = 0xe7;
    constexpr uint8_t kGetParameters = 3, kSendDmx = 6;

    std::vector<uint8_t> message (uint8_t label, const uint8_t* data, int size);
    /** Label 6: the start code 0 and DMX 1-512. */
    std::vector<uint8_t> dmxMessage (const uint8_t* channels512);
    /** Finds a whole message with this label in what came back; its data in `data`. */
    bool findReply (const std::vector<uint8_t>& received, uint8_t label, std::vector<uint8_t>& data);
}

/** A raw ("dumb") FTDI USB-to-DMX interface such as the Enttec Open DMX or its clones.
    The computer produces the DMX timing: break, mark-after-break, start code, 512 slots
    at 250 kbaud 8N2.
    Opened as a DMX USB Pro instead (`pro`), the same FTDI port carries the Pro's messages: one per frame, the box
    makes the DMX timing (universe 1 only: the Pro Mk2's second output needs Enttec's key).

    Windows: FTDI's D2XX driver (ftd2xx.dll, installed with FTDI's standard driver).
    macOS:   the FTDI serial port (/dev/cu.usbserial-*) with a custom baud rate.

    One instance owns the port. sendFrame() blocks for roughly one DMX frame (~23 ms). */
class OpenDmxPort
{
public:
    OpenDmxPort();
    ~OpenDmxPort();

    static juce::StringArray listDevices();

    bool open (const juce::String& deviceName, juce::String& error, bool pro = false);
    void close();
    bool isOpen() const;
    bool isPro() const { return pro; }

    /** A DMX USB Pro opened: what it said when asked (its firmware), empty when it didn't answer (not a Pro?). */
    juce::String proFirmware() const { return firmware; }

    /** Sends one complete DMX frame. Returns false (and sets error) if the device went away. */
    bool sendFrame (const DmxFrame& frame, juce::String& error);

    struct Impl;

private:
    std::unique_ptr<Impl> impl;
    bool pro = false;
    juce::String firmware;
    bool writeAll (const uint8_t* data, int size);
    int readSome (uint8_t* data, int size, int timeoutMs);
    bool openPort (const juce::String& deviceName, juce::String& error);
};

} // namespace sl
