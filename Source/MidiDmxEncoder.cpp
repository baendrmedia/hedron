#include "MidiDmxEncoder.h"

namespace sl
{

/** The status byte (0x9n / 0xBn / 0xAn) and number for a DMX channel, or false if there is none. */
static bool addressFor (const OutputSettings& cfg, int dmxChannel, int& status, int& number)
{
    if (dmxChannel >= 2 * kUniverse) return false;   // (the box has two DMX outputs: universes 3 and up go out over the network only)
    if (cfg.encode == MidiEncodeMode::BoxSetup)
    {
        const auto m = cfg.boxMessageFor (dmxChannel);
        if (m == 0) return false;
        status = m >> 8;
        number = m & 0x7f;
        const int type = status & 0xf0;
        return type == 0x90 || type == 0xb0 || type == 0xa0;
    }

    const bool notes = cfg.encode == MidiEncodeMode::NoteVelocity;
    const int perChannel = notes ? 128 : 120;
    // universe 2 can start on its own MIDI channel; otherwise the numbering just carries on
    int local = dmxChannel, base = cfg.baseChannel;
    if (dmxChannel >= kUniverse && cfg.universe2Channel > 0)
    {
        local = dmxChannel - kUniverse;
        base = cfg.universe2Channel;
    }
    const int midiChannel = base + local / perChannel;
    number = local % perChannel + cfg.noteOffset;
    status = (notes ? 0x90 : 0xb0) | ((midiChannel - 1) & 0x0f);
    return dmxChannel >= 0 && midiChannel >= 1 && midiChannel <= 16 && number >= 0 && number <= (notes ? 127 : 119);
}

bool MidiDmxEncoder::messageFor (const OutputSettings& cfg, int dmxChannel, int value7, juce::MidiMessage& m)
{
    int status = 0, num = 0;
    if (! addressFor (cfg, dmxChannel, status, num))
        return false;

    value7 = juce::jlimit (0, 127, value7);
    const int ch = (status & 0x0f) + 1;

    switch (status & 0xf0)
    {
        case 0xb0: m = juce::MidiMessage::controllerEvent (ch, num, value7); break;
        case 0xa0: m = juce::MidiMessage::aftertouchChange (ch, num, value7); break;
        default:   m = juce::MidiMessage::noteOn (ch, num, (juce::uint8) value7); break;
    }
    return true;
}

juce::String MidiDmxEncoder::describe (const OutputSettings& cfg, int dmxChannel)
{
    int status = 0, num = 0;
    if (! addressFor (cfg, dmxChannel, status, num))
        return cfg.encode == MidiEncodeMode::BoxSetup ? "!! not in the table" : "out of MIDI range";

    const juce::String ch = "MIDI ch " + juce::String ((status & 0x0f) + 1);
    switch (status & 0xf0)
    {
        case 0xb0: return ch + ", CC " + juce::String (num);
        case 0xa0: return ch + ", aftertouch " + juce::String (num);
        default:   return ch + ", note " + juce::String (num)
                        + " (" + juce::MidiMessage::getMidiNoteName (num, true, true, 4) + ")";
    }
}

//==============================================================================
MidiDmxEncoder::BoxImport MidiDmxEncoder::importBoxSetup (const doremidi::Setup& setup, OutputSettings& cfg)
{
    BoxImport r;
    cfg.boxMap.assign ((size_t) kChannels, 0);

    for (auto& row : setup.rows)
    {
        if (row.isEmpty()) continue;
        const int type = row.type();
        if (type != 0x90 && type != 0xb0 && type != 0xa0) continue;
        if (! juce::isPositiveAndBelow (row.dmx, kChannels)) { ++r.beyondUniverse; continue; }

        auto& slot = cfg.boxMap[(size_t) row.dmx];
        if (slot != 0) { ++r.sameChannelTwice; continue; }
        slot = (uint16_t) ((row.status << 8) | (row.number & 0x7f));
        ++r.mapped;
    }
    return r;
}

static std::string asciiAlias (const juce::String& s)
{
    std::string out;
    for (auto c : s)
        if (c >= 32 && c < 127 && c != '=')
            out += (char) c;
    if (out.size() > 16) out.resize (16);
    return out;
}

doremidi::Setup MidiDmxEncoder::makeBoxSetup (const Show& show, const OutputSettings& cfg)
{
    doremidi::Setup setup;
    // Each DMX channel goes in the row of the same number, like the DoReMiDi software's own files:
    // rows 0-511 universe 1, rows 512-1023 universe 2.

    for (auto& f : show.fixtures)
    {
        auto* type = show.typeOf (f);
        if (type == nullptr) continue;

        for (int c = 0; c < type->numChannels(); ++c)
        {
            const int ch = f.firstChannel() + c;
            if (! juce::isPositiveAndBelow (ch, juce::jmin (kChannels, (int) setup.rows.size())) || ! setup.rows[(size_t) ch].isEmpty()) continue;

            int status = 0, num = 0;
            if (! addressFor (cfg, ch, status, num)) continue;

            const auto row = (size_t) ch;
            auto& r = setup.rows[row];
            r.status = (uint8_t) status;
            r.number = (uint8_t) num;
            r.dmx = ch;
            r.flags = doremidi::kDefaultFlags;
            setup.aliases[row] = asciiAlias (f.name + " " + kindName (type->channels[(size_t) c]));
        }
    }
    return setup;
}

//==============================================================================
int MidiDmxEncoder::fillTable (const Show& show, OutputSettings& cfg, MidiEncodeMode scheme)
{
    OutputSettings numbering = cfg;
    numbering.encode = scheme == MidiEncodeMode::ControlChange ? MidiEncodeMode::ControlChange : MidiEncodeMode::NoteVelocity;
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    cfg.boxMap.assign ((size_t) kChannels, 0);
    int mapped = 0;
    for (int c = 0; c < kChannels; ++c)
    {
        int status = 0, num = 0;
        if (patched[(size_t) c] && addressFor (numbering, c, status, num))
        {
            cfg.boxMap[(size_t) c] = (uint16_t) ((status << 8) | (num & 0x7f));
            ++mapped;
        }
    }
    return mapped;
}

void MidiDmxEncoder::setTableEntry (OutputSettings& cfg, int dmxChannel, int status, int number)
{
    if (! juce::isPositiveAndBelow (dmxChannel, kChannels)) return;
    if (cfg.boxMap.size() != (size_t) kChannels) cfg.boxMap.resize ((size_t) kChannels, 0);
    const int type = status & 0xf0;
    const bool ok = (type == 0x90 || type == 0xb0 || type == 0xa0) && juce::isPositiveAndBelow (number, 128);
    cfg.boxMap[(size_t) dmxChannel] = ok ? (uint16_t) ((status << 8) | number) : (uint16_t) 0;
}

juce::String MidiDmxEncoder::dmxAddress (int dmxChannel)
{
    return dmxChannel >= kUniverse ? "2/" + juce::String (dmxChannel - kUniverse + 1) : juce::String (dmxChannel + 1);
}

juce::String MidiDmxEncoder::tableText (const Show& show, const OutputSettings& cfg)
{
    // which light each channel belongs to, for the comments
    std::vector<juce::String> what ((size_t) kChannels);
    for (auto& f : show.fixtures)
        if (auto* type = show.typeOf (f))
            for (int c = 0; c < type->numChannels(); ++c)
                if (juce::isPositiveAndBelow (f.firstChannel() + c, kChannels))
                    what[(size_t) (f.firstChannel() + c)] = f.name + " " + kindName (type->channels[(size_t) c]);

    juce::String t;
    t << "# Hedron: which MIDI message each DMX channel is sent as (Lights tab > MIDI > Own table).\n"
      << "# DMX channel, MIDI channel (1-16), note / cc / aftertouch, number (0-127). 2/9 is universe 2's channel 9.\n"
      << "# The value is the DMX value / 2. A channel that isn't listed isn't sent. Text after # is a note.\n\n";
    for (int c = 0; c < (int) cfg.boxMap.size() && c < kChannels; ++c)
    {
        const int m = cfg.boxMap[(size_t) c];
        if (m == 0) continue;
        const int status = m >> 8, type = status & 0xf0;
        juce::String line;
        line << dmxAddress (c) << ", " << ((status & 0x0f) + 1) << ", "
             << (type == 0xb0 ? "cc" : type == 0xa0 ? "aftertouch" : "note") << ", " << (m & 0x7f);
        if (what[(size_t) c].isNotEmpty()) line = line.paddedRight (' ', 24) + "# " + what[(size_t) c];
        t << line << "\n";
    }
    return t;
}

MidiDmxEncoder::TableRead MidiDmxEncoder::readTableText (const juce::String& text, OutputSettings& cfg)
{
    TableRead r;
    std::vector<uint16_t> map ((size_t) kChannels, 0);
    juce::StringArray lines;
    lines.addLines (text);
    for (int i = 0; i < lines.size(); ++i)
    {
        const auto line = lines[i].upToFirstOccurrenceOf ("#", false, false).trim();
        if (line.isEmpty()) continue;
        juce::StringArray f;
        f.addTokens (line, ",;\t ", "");
        f.removeEmptyStrings();
        auto problem = [&] (const juce::String& why) { r.problems.add ("Line " + juce::String (i + 1) + ": " + why); };
        if (f.size() != 4) { problem ("needs four things: DMX channel, MIDI channel, note / cc / aftertouch, number"); continue; }

        // the DMX channel: "9", "513" or "2/9"
        int dmx = -1;
        const auto a = f[0];
        if (a.containsChar ('/'))
        {
            const int u = a.upToFirstOccurrenceOf ("/", false, false).getIntValue(), n = a.fromFirstOccurrenceOf ("/", false, false).getIntValue();
            if ((u == 1 || u == 2) && n >= 1 && n <= kUniverse && a.fromFirstOccurrenceOf ("/", false, false).containsOnly ("0123456789"))
                dmx = (u - 1) * kUniverse + n - 1;
        }
        else if (a.containsOnly ("0123456789") && a.getIntValue() >= 1 && a.getIntValue() <= kChannels)
            dmx = a.getIntValue() - 1;
        if (dmx < 0) { problem ("\"" + a + "\" isn't a DMX channel (1 to 1024, or 2/1 to 2/512)"); continue; }

        const int ch = f[1].getIntValue();
        if (! f[1].containsOnly ("0123456789") || ch < 1 || ch > 16) { problem ("\"" + f[1] + "\" isn't a MIDI channel (1 to 16)"); continue; }

        const auto k = f[2].toLowerCase();
        const int type = k == "note" || k == "n" ? 0x90
                       : k == "cc" || k == "control" || k == "controller" ? 0xb0
                       : k == "aftertouch" || k == "at" || k == "pressure" ? 0xa0 : 0;
        if (type == 0) { problem ("\"" + f[2] + "\" isn't note, cc or aftertouch"); continue; }

        const int num = f[3].getIntValue();
        if (! f[3].containsOnly ("0123456789") || num < 0 || num > 127) { problem ("\"" + f[3] + "\" isn't a number from 0 to 127"); continue; }

        if (map[(size_t) dmx] != 0) { problem ("DMX " + dmxAddress (dmx) + " is in the file twice; the first line is used"); continue; }
        map[(size_t) dmx] = (uint16_t) (((type | (ch - 1)) << 8) | num);
        ++r.mapped;
    }
    cfg.boxMap = std::move (map);
    return r;
}

std::vector<int> MidiDmxEncoder::unreachable (const Show& show, const OutputSettings& cfg)
{
    ChannelMask intensity, patched;
    show.buildMasks (intensity, patched);
    std::vector<int> out;
    for (int c = 0; c < kChannels; ++c)
    {
        int status = 0, num = 0;
        if (patched[(size_t) c] && ! addressFor (cfg, c, status, num))
            out.push_back (c);
    }
    return out;
}

} // namespace sl
