#pragma once

#include "Model.h"
#include "DoremidiSetup.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace sl
{

/** Turns DMX frames into MIDI for a MIDI-to-DMX box such as the DoReMiDi MTD-1024.

    Channels are numbered across both universes: universe 2 starts at n = 513, or on its own MIDI
    channel (universe2Channel) counting from n = 1 again.

    Note mode:  DMX channel n (1-based) -> MIDI channel base + (n-1)/128, note (n-1)%128 + offset,
                velocity = value scaled 0..255 -> 0..127 (0 is sent as note off).
    CC mode:    DMX channel n -> MIDI channel base + (n-1)/120, CC (n-1)%120 + offset, value scaled.
    Box setup:  whatever message the box's own setup file maps to DMX channel n (see DoremidiSetup.h).

    A value of 0 goes out as note-on with velocity 0 rather than note-off, so a box that only
    matches the note-on status still sets the channel to 0.

    Only channels that belong to a patched fixture are sent, only when they change, plus a slow
    round-robin refresh so the box recovers if a message gets lost. */
class MidiDmxEncoder
{
public:
    MidiDmxEncoder() { reset(); }

    void reset() { lastSent.fill (-1); cursor = 0; }

    template <typename Emit>
    void encode (const OutputSettings& cfg, const DmxFrame& frame, const ChannelMask& patched, Emit&& emit)
    {
        for (int c = 0; c < kChannels; ++c)
        {
            if (! patched[(size_t) c]) continue;
            const int v7 = to7 (frame[(size_t) c]);
            if (v7 != lastSent[(size_t) c])
            {
                juce::MidiMessage m;
                if (messageFor (cfg, c, v7, m))
                    emit (m);
                lastSent[(size_t) c] = (int16_t) v7;
            }
        }

        // refresh a few channels per frame
        for (int n = 0, tries = 0; n < 6 && tries < kChannels; ++tries)
        {
            cursor = (cursor + 1) % kChannels;
            if (! patched[(size_t) cursor]) continue;
            juce::MidiMessage m;
            if (messageFor (cfg, cursor, to7 (frame[(size_t) cursor]), m))
                emit (m);
            ++n;
        }
    }

    static int to7 (uint8_t v) { return (v * 127 + 127) / 255; }

    /** A light jumped (a strobe or flash switching on or off): some patched channel moved by a quarter or more.
        Such a frame goes out at once instead of waiting for the next one at the frame rate, so a fast strobe keeps
        an even beat (at 40 frames a second its flashes would come out 53 or 80 ms long). */
    static bool jumped (const DmxFrame& sent, const DmxFrame& now, const ChannelMask& patched)
    {
        for (int c = 0; c < kChannels; ++c)
            if (patched[(size_t) c] && std::abs ((int) now[(size_t) c] - (int) sent[(size_t) c]) >= 64) return true;
        return false;
    }

    /** Fills m with the message for one DMX channel (0-based). Returns false if the channel
        can't be reached with the current settings (past MIDI channel 16 or note 127). */
    static bool messageFor (const OutputSettings& cfg, int dmxChannel, int value7, juce::MidiMessage& m);

    /** Human-readable address, e.g. "ch 1, note 0 (C-1)". */
    static juce::String describe (const OutputSettings& cfg, int dmxChannel);

    //==============================================================================
    // Own table (BoxSetup mode): a message per DMX channel, set by hand, from a box setup or from a text file.

    /** Fills cfg.boxMap anew: every patched channel with what `scheme` (Note + velocity or Control change, with cfg's
        first MIDI channel, universe 2 and note / CC fields) sends it as. Returns how many channels it mapped. */
    static int fillTable (const Show&, OutputSettings& cfg, MidiEncodeMode scheme);

    /** Sets one channel (0-based) of the table: status 0x9n note, 0xBn control change, 0xAn aftertouch; 0 clears it. */
    static void setTableEntry (OutputSettings&, int dmxChannel, int status, int number);

    /** "1" for DMX 1, "2/9" for universe 2's channel 9 (as the patch and the mapping sheet write them). */
    static juce::String dmxAddress (int dmxChannel);

    /** The table as a text file to read and edit: one line per mapped channel, "2/9, 14, cc, 20", the lights' names
        as comments. */
    static juce::String tableText (const Show&, const OutputSettings&);

    /** Reads such a file into cfg.boxMap (the whole table is replaced). Lines it can't read are listed, by number. */
    struct TableRead { int mapped = 0; juce::StringArray problems; };
    static TableRead readTableText (const juce::String& text, OutputSettings& cfg);

    //==============================================================================
    struct BoxImport { int mapped = 0, beyondUniverse = 0, sameChannelTwice = 0; };

    /** Reads the box's table into cfg.boxMap (first row wins when a DMX channel is mapped twice). */
    static BoxImport importBoxSetup (const doremidi::Setup&, OutputSettings& cfg);

    /** A setup for the box that covers every patched channel, numbered with cfg's note or CC scheme,
        with fixture names as aliases so the DoReMiDi software shows what each row is. */
    static doremidi::Setup makeBoxSetup (const Show&, const OutputSettings& cfg);

    /** Patched DMX channels (0-based) that cfg can't send, e.g. ones the box setup doesn't map. */
    static std::vector<int> unreachable (const Show&, const OutputSettings& cfg);

private:
    std::array<int16_t, kChannels> lastSent {};
    int cursor = 0;
};

} // namespace sl
