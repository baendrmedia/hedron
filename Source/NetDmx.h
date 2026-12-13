#pragma once

#include "Model.h"
#include <juce_core/juce_core.h>
#include <array>
#include <memory>
#include <vector>

namespace sl
{

/** DMX over the network, as a venue's lighting desk or a network-to-DMX node takes it.

    Art-Net (Art-Net 4, ArtDmx, UDP port 6454): to every node on the network (each network's broadcast address) or to
    one node's address. Universe numbers count from 0 (Net, Sub-Net and Universe in one 15-bit number).
    sACN (ANSI E1.31, UDP port 5568): to the universe's multicast group (239.255.hi.lo), which every receiver of it
    listens to, or to one receiver's address. Universe numbers count from 1.

    Hedron's DMX 1-512 goes out as the first universe set (OutputSettings::artNetUniverse / sacnUniverse), DMX 513-1024
    as the next one, only when a light is patched there. */
namespace netdmx
{
    constexpr int kArtNetPort = 6454;
    constexpr int kSacnPort = 5568;

    /** One ArtDmx packet: 18 bytes of header and the 512 channels. */
    std::vector<uint8_t> artDmx (int universe, uint8_t sequence, const uint8_t* channels512);

    /** One E1.31 data packet (638 bytes): root, framing and DMP layer, start code 0, the 512 channels. */
    std::vector<uint8_t> e131 (int universe, uint8_t sequence, const uint8_t* channels512, const std::array<uint8_t, 16>& cid,
                               const juce::String& sourceName, int priority = 100);

    /** sACN's multicast group for a universe: 239.255.<universe high byte>.<low byte>. */
    juce::String multicastGroup (int universe);

    /** Where the data goes as the device box shows it, and back: an empty address is every node (Art-Net's broadcast)
        or every receiver (sACN's multicast). */
    juce::String everyoneLabel (OutputMode);
    juce::String addressFromText (const juce::String& shownText);

    /** An IPv4 address typed as four numbers; empty is fine (everyone). */
    bool validAddress (const juce::String& address);

    /** The test runs (scripted click-throughs, the snapshots) send to 127.0.0.1 only: no broadcast, no multicast. */
    bool testRun();
}

/** Sends frames as Art-Net or sACN on one UDP socket. Used by the output thread (one at a time). */
class NetDmxSender
{
public:
    NetDmxSender();
    ~NetDmxSender();

    /** Opens the socket for the settings' mode and address. false with a reason when it can't. */
    bool open (const OutputSettings&, juce::String& error);
    void close();
    bool isOpen() const { return socket != nullptr; }

    /** Sends the first `universes` universes (DMX 1-512, 513-1024 ...) to where open() was told, each as the next universe from the first one. */
    bool send (const DmxFrame&, int universes, juce::String& error);

    /** A developer aid for the tests: the port to send to instead of 6454 / 5568. */
    int portOverride = 0;

    /** What the status line says while it sends ("Art-Net to every node, universe 0"). */
    juce::String describe() const;

private:
    std::unique_ptr<juce::DatagramSocket> socket;
    OutputMode mode = OutputMode::Off;
    juce::StringArray targets;     // Art-Net: one address, or each network's broadcast address
    juce::String address;          // as set (empty: everyone)
    int firstUniverse = 0;
    int priority = 100;     // sACN's priority (OutputSettings::sacnPriority)
    std::array<uint8_t, kUniverses> sequence {};
    std::array<uint8_t, 16> cid {};
};

} // namespace sl
