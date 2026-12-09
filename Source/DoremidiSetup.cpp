#include "DoremidiSetup.h"

namespace sl::doremidi
{

static const char* kHeader  = "download request";
static const char* kTrailer = "end of data";
constexpr size_t kHeaderBlock = 256;
constexpr size_t kTableBytes = (size_t) kRows * 8;
constexpr int kTrailingNewlines = 1025;

static size_t find (const juce::MemoryBlock& d, const char* text, size_t from)
{
    const auto* p = static_cast<const char*> (d.getData());
    const size_t n = d.getSize(), len = std::strlen (text);
    for (size_t i = from; i + len <= n; ++i)
        if (std::memcmp (p + i, text, len) == 0)
            return i;
    return std::string::npos;
}

bool parse (const juce::MemoryBlock& d, Setup& out, juce::String& error)
{
    const auto* p = static_cast<const uint8_t*> (d.getData());
    const size_t size = d.getSize();

    if (size < 9 || std::memcmp (p, "[Aliases]", 9) != 0)
    {
        error = "This isn't a DoReMiDi setup file (it should start with [Aliases]).";
        return false;
    }

    const size_t header = find (d, kHeader, 0);
    if (header == std::string::npos || header + kHeaderBlock + kTableBytes > size)
    {
        error = "The setup file is cut short: the mapping table is missing.";
        return false;
    }

    Setup s;

    // aliases: lines "alias<i>=<name>" before the header
    {
        // keep raw bytes: split on CRLF ourselves
        size_t i = 0;
        while (i < header)
        {
            size_t e = i;
            while (e < header && p[e] != '\n') ++e;
            std::string line (reinterpret_cast<const char*> (p + i), e - i);
            if (! line.empty() && line.back() == '\r') line.pop_back();
            if (line.rfind ("alias", 0) == 0)
            {
                const auto eq = line.find ('=');
                if (eq != std::string::npos)
                {
                    const int idx = std::atoi (line.substr (5, eq - 5).c_str());
                    if (juce::isPositiveAndBelow (idx, kRows))
                        s.aliases[(size_t) idx] = line.substr (eq + 1);
                }
            }
            i = e + 1;
        }
    }

    const size_t table = header + kHeaderBlock;
    const auto* sumBytes = p + header + std::strlen (kHeader) + 1;
    const int storedSum = sumBytes[0] | (sumBytes[1] << 8);

    int sum = 0;
    for (size_t i = 0; i < kTableBytes; ++i)
        sum += p[table + i];
    if ((sum & 0xffff) != storedSum)
    {
        error = "The setup file's checksum doesn't match, so it may be damaged.";
        return false;
    }

    for (int r = 0; r < kRows; ++r)
    {
        const auto* b = p + table + (size_t) r * 8;
        auto& row = s.rows[(size_t) r];
        row.status = b[0];
        row.number = b[1];
        row.dmx    = b[2] | ((b[3] & 0x03) << 8);
        row.flags  = (uint8_t) (b[3] & ~0x03);
        std::copy (b + 4, b + 8, row.extra.begin());
    }

    out = std::move (s);
    return true;
}

juce::MemoryBlock write (const Setup& s)
{
    juce::MemoryOutputStream o;

    o << "[Aliases]\r\n";
    for (int i = 0; i < kRows; ++i)
    {
        o << "alias" << juce::String (i) << "=";
        const auto& a = s.aliases[(size_t) i];
        o.write (a.data(), a.size());
        o << "\r\n";
    }

    std::vector<uint8_t> table (kTableBytes, 0);
    for (int r = 0; r < kRows && r < (int) s.rows.size(); ++r)
    {
        const auto& row = s.rows[(size_t) r];
        if (row.isEmpty()) continue;   // empty rows are all zeros
        auto* b = table.data() + (size_t) r * 8;
        const int dmx = juce::jlimit (0, kBoxChannels - 1, row.dmx);
        b[0] = row.status;
        b[1] = row.number;
        b[2] = (uint8_t) (dmx & 0xff);
        b[3] = (uint8_t) ((row.flags & ~0x03) | ((dmx >> 8) & 0x03));
        std::copy (row.extra.begin(), row.extra.end(), b + 4);
    }

    int sum = 0;
    for (auto v : table) sum += v;

    std::vector<uint8_t> header (kHeaderBlock, 0);
    std::memcpy (header.data(), kHeader, std::strlen (kHeader));
    header[std::strlen (kHeader) + 1] = (uint8_t) (sum & 0xff);
    header[std::strlen (kHeader) + 2] = (uint8_t) ((sum >> 8) & 0xff);
    o.write (header.data(), header.size());
    o.write (table.data(), table.size());

    o.write (kTrailer, std::strlen (kTrailer) + 1);
    for (int i = 0; i < kTrailingNewlines; ++i)
        o.writeByte ('\n');

    return o.getMemoryBlock();
}

juce::String describeMessage (uint8_t status, uint8_t number)
{
    const juce::String ch = "ch " + juce::String ((status & 0x0f) + 1);
    switch (status & 0xf0)
    {
        case 0x90: return ch + " note " + juce::String (number);
        case 0xb0: return ch + " CC " + juce::String (number);
        case 0xa0: return ch + " aftertouch " + juce::String (number);
        default:   return ch + " ? " + juce::String::toHexString ((int) status);
    }
}

} // namespace sl::doremidi
