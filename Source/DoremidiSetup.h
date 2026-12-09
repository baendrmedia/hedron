#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace sl::doremidi
{

/** The setup file the DoReMiDi MTD-1024 software exports and loads (a ".txt" that is mostly binary).

    Layout, as the software writes it:
      "[Aliases]\r\n" then "alias<i>=<name>\r\n" for every row (3072 rows)
      "download request\0", a 16-bit little-endian sum of the table bytes, zero padding to 256 bytes
      the table: 3072 rows of 8 bytes
          0  MIDI status (0x9n note, 0xBn CC, 0xAn poly aftertouch; n = channel - 1), 0 = empty row
          1  note or CC number
          2  DMX channel - 1, low 8 bits
          3  bits 0-1: DMX channel - 1, high bits (the box has 1024 channels); other bits are flags
             the software sets (0x14 on every row seen so far)
          4-7 unused (zero)
      "end of data\0" then 1025 newlines.

    The box sets the DMX channel to the message's value x 2.01 (127 -> 255). */

constexpr int kRows = 3072;
constexpr int kBoxChannels = 1024;
constexpr uint8_t kDefaultFlags = 0x14;

struct Row
{
    uint8_t status = 0;     // 0 = empty
    uint8_t number = 0;
    int dmx = 0;            // 0-based, 0..1023
    uint8_t flags = kDefaultFlags;
    std::array<uint8_t, 4> extra {};

    bool isEmpty() const        { return status == 0; }
    int midiChannel() const     { return (status & 0x0f) + 1; }
    int type() const            { return status & 0xf0; }   // 0x90, 0xB0, 0xA0
};

struct Setup
{
    std::vector<Row> rows = std::vector<Row> ((size_t) kRows);
    std::vector<std::string> aliases = std::vector<std::string> ((size_t) kRows);   // raw bytes, shown by the software
};

/** Reads a setup file. Returns false with a reason if it doesn't look like one. */
bool parse (const juce::MemoryBlock& data, Setup& out, juce::String& error);

/** Writes a setup file the DoReMiDi software can load. */
juce::MemoryBlock write (const Setup&);

/** Short text for a row's message, e.g. "ch 16 note 1" or "ch 16 CC 4". */
juce::String describeMessage (uint8_t status, uint8_t number);

} // namespace sl::doremidi
