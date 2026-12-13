#include "NetDmx.h"

namespace sl
{
namespace netdmx
{

static void put16 (std::vector<uint8_t>& p, size_t at, int v)
{
    p[at] = (uint8_t) ((v >> 8) & 0xff);
    p[at + 1] = (uint8_t) (v & 0xff);
}

std::vector<uint8_t> artDmx (int universe, uint8_t sequence, const uint8_t* channels512)
{
    std::vector<uint8_t> p (18 + kUniverse, 0);
    const char id[] = "Art-Net";
    std::memcpy (p.data(), id, 8);                      // (with its 0 at the end)
    p[8] = 0x00; p[9] = 0x50;                           // OpCode ArtDmx 0x5000, low byte first
    p[10] = 0; p[11] = 14;                              // protocol version 14
    p[12] = sequence;
    p[13] = 0;                                          // physical port
    p[14] = (uint8_t) (universe & 0xff);                // SubUni: sub-net and universe
    p[15] = (uint8_t) ((universe >> 8) & 0x7f);         // Net
    put16 (p, 16, kUniverse);                           // length, high byte first
    std::memcpy (p.data() + 18, channels512, (size_t) kUniverse);
    return p;
}

std::vector<uint8_t> e131 (int universe, uint8_t sequence, const uint8_t* channels512, const std::array<uint8_t, 16>& cid,
                           const juce::String& sourceName, int priority)
{
    constexpr int size = 126 + kUniverse;              // 638
    std::vector<uint8_t> p ((size_t) size, 0);
    // root layer
    put16 (p, 0, 0x0010);                               // preamble size
    put16 (p, 2, 0x0000);                               // postamble size
    const uint8_t acn[12] = { 0x41, 0x53, 0x43, 0x2d, 0x45, 0x31, 0x2e, 0x31, 0x37, 0x00, 0x00, 0x00 };   // "ASC-E1.17"
    std::memcpy (p.data() + 4, acn, 12);
    put16 (p, 16, 0x7000 | (size - 16));
    p[21] = 0x04;                                       // VECTOR_ROOT_E131_DATA
    std::memcpy (p.data() + 22, cid.data(), 16);
    // framing layer
    put16 (p, 38, 0x7000 | (size - 38));
    p[43] = 0x02;                                       // VECTOR_E131_DATA_PACKET
    const auto name = sourceName.toStdString();
    std::memcpy (p.data() + 44, name.data(), std::min<size_t> (name.size(), 63));
    p[108] = (uint8_t) juce::jlimit (0, 200, priority);
    // 109-110 synchronisation address 0, 112 options 0
    p[111] = sequence;
    put16 (p, 113, universe);
    // DMP layer
    put16 (p, 115, 0x7000 | (size - 115));
    p[117] = 0x02;                                      // VECTOR_DMP_SET_PROPERTY
    p[118] = 0xa1;                                      // address and data type
    put16 (p, 119, 0x0000);                             // first property address
    put16 (p, 121, 0x0001);                             // address increment
    put16 (p, 123, kUniverse + 1);                      // the start code and 512 channels
    p[125] = 0x00;                                      // start code: dimmer data
    std::memcpy (p.data() + 126, channels512, (size_t) kUniverse);
    return p;
}

juce::String multicastGroup (int universe)
{
    return "239.255." + juce::String ((universe >> 8) & 0xff) + "." + juce::String (universe & 0xff);
}

juce::String everyoneLabel (OutputMode mode)
{
    return mode == OutputMode::Sacn ? "Every receiver (multicast)" : "Every node (broadcast)";
}

juce::String addressFromText (const juce::String& shownText)
{
    const auto t = shownText.trim();
    if (t.isEmpty() || t == everyoneLabel (OutputMode::ArtNet) || t == everyoneLabel (OutputMode::Sacn)) return {};
    return t;
}

bool validAddress (const juce::String& address)
{
    if (address.isEmpty()) return true;
    juce::StringArray parts;
    parts.addTokens (address, ".", "");
    if (parts.size() != 4) return false;
    for (const auto& n : parts)
        if (n.isEmpty() || n.length() > 3 || ! n.containsOnly ("0123456789") || n.getIntValue() > 255) return false;
    return true;
}

bool testRun()
{
    for (const auto* name : { "HEDRON_APP_SCRIPT", "HEDRON_APP_SNAPSHOTS" })
        if (juce::SystemStats::getEnvironmentVariable (name, {}).isNotEmpty()) return true;
    return false;
}

} // namespace netdmx

//==============================================================================
NetDmxSender::NetDmxSender()
{
    // sACN wants a fixed id per sender: made once per run (a new run is a new source, receivers take it as such)
    const juce::Uuid id;
    std::memcpy (cid.data(), id.getRawData(), 16);
}

NetDmxSender::~NetDmxSender() { close(); }

void NetDmxSender::close()
{
    socket.reset();
    targets.clear();
}

bool NetDmxSender::open (const OutputSettings& s, juce::String& error)
{
    close();
    mode = s.mode;
    address = s.deviceName.trim();
    firstUniverse = mode == OutputMode::Sacn ? juce::jlimit (1, 63998, s.sacnUniverse) : juce::jlimit (0, 32766, s.artNetUniverse);
    priority = juce::jlimit (0, 200, s.sacnPriority);
    if (mode != OutputMode::ArtNet && mode != OutputMode::Sacn) { error = "Not a network output"; return false; }
    if (! netdmx::validAddress (address)) { error = "\"" + address + "\" isn't an address (four numbers, like 2.0.0.10)"; return false; }
    if (netdmx::testRun() && address != "127.0.0.1") { error = "A test run sends to 127.0.0.1 only"; return false; }

    if (mode == OutputMode::ArtNet)
    {
        if (address.isNotEmpty()) targets.add (address);
        else
        {
            // each network's own broadcast address (2.255.255.255 on an Art-Net network, 192.168.1.255 at home)
            for (const auto& a : juce::IPAddress::getAllAddresses (false))
                if (a != juce::IPAddress::local (false))
                    targets.addIfNotAlreadyThere (juce::IPAddress::getInterfaceBroadcastAddress (a).toString());
            targets.removeString ("0.0.0.0");
            if (targets.isEmpty()) targets.add ("255.255.255.255");
        }
    }

    socket = std::make_unique<juce::DatagramSocket> (true);   // (broadcast allowed)
    if (socket->getRawSocketHandle() < 0) { socket.reset(); error = "The computer gave Hedron no network socket"; return false; }
    sequence.fill (1);
    return true;
}

bool NetDmxSender::send (const DmxFrame& frame, int universes, juce::String& error)
{
    if (socket == nullptr) { error = "Not open"; return false; }
    bool sentAny = false;
    for (int u = 0; u < juce::jlimit (1, kUniverses, universes); ++u)
    {
        const int universe = firstUniverse + u;
        const auto* data = frame.data() + (size_t) (u * kUniverse);
        auto& seq = sequence[(size_t) u];
        seq = (uint8_t) (seq == 255 ? 1 : seq + 1);   // (0 means "no sequence" to Art-Net: skipped)
        if (mode == OutputMode::ArtNet)
        {
            const auto p = netdmx::artDmx (universe, seq, data);
            for (const auto& to : targets)
                if (socket->write (to, portOverride > 0 ? portOverride : netdmx::kArtNetPort, p.data(), (int) p.size()) == (int) p.size()) sentAny = true;
        }
        else
        {
            const auto p = netdmx::e131 (universe, seq, data, cid, "Hedron", priority);
            const auto to = address.isNotEmpty() ? address : netdmx::multicastGroup (universe);
            if (socket->write (to, portOverride > 0 ? portOverride : netdmx::kSacnPort, p.data(), (int) p.size()) == (int) p.size()) sentAny = true;
        }
    }
    if (! sentAny) error = "The network didn't take the data (is the computer on the lights' network?)";
    return sentAny;
}

juce::String NetDmxSender::describe() const
{
    juce::String t = mode == OutputMode::Sacn ? "sACN to " : "Art-Net to ";
    t << (address.isEmpty() ? (mode == OutputMode::Sacn ? juce::String ("every receiver") : juce::String ("every node")) : address)
      << ", universe " << firstUniverse << (mode == OutputMode::Sacn && priority != 100 ? ", priority " + juce::String (priority) : juce::String());
    return t;
}

} // namespace sl
