// The mixer (Source/Mixer.h): the X32 / X-Air fader law both ways, the OSC paths of each desk, Stage mode's rows for an
// in-ear mix, echo suppression and throttling, the place's mixer in the settings, and the made-up desk over UDP.

#include "AppTests.h"
#include "../Source/Mixer.h"
#include "../Source/AppLogic.h"

#include <cmath>

using namespace sl;
using namespace sl::app;

static bool near (double a, double b, double tol = 1.0e-4) { return std::abs (a - b) < tol; }

void runMixerTests (int& failures)
{
    using namespace deskLaw;

    {   // the four pieces of the law, both ways (the same on both desks)
        APP_CHECK (std::isinf (toDb (0.0f)) && toDb (0.0f) < 0.0f);
        APP_CHECK (near (toDb (1.0f), 10.0) && near (toDb (0.75f), 0.0) && near (toDb (0.5f), -10.0));
        APP_CHECK (near (toDb (0.25f), -30.0) && near (toDb (0.0625f), -60.0) && near (toDb (0.03125f), -75.0));
        APP_CHECK (near (toDb (0.375f), -20.0) && near (toDb (0.125f), -50.0));
        APP_CHECK (near (fromDb (10.0f), 1.0) && near (fromDb (0.0f), 0.75) && near (fromDb (-10.0f), 0.5) && near (fromDb (-30.0f), 0.25));
        APP_CHECK (near (fromDb (-60.0f), 0.0625) && near (fromDb (-90.0f), 0.0) && near (fromDb (-200.0f), 0.0) && near (fromDb (20.0f), 1.0));
        APP_CHECK (near (fromDb (-std::numeric_limits<float>::infinity()), 0.0));
        bool roundTrip = true;
        for (float db = -89.0f; db <= 10.0f; db += 0.5f) roundTrip = roundTrip && near (toDb (fromDb (db)), db, 1.0e-3);
        APP_CHECK (roundTrip);
        // on the desk's steps: a fader has 1024, a send 161 (1 dB steps hold down to -60 on both)
        APP_CHECK (near (quantize (0.75f, faderSteps), 767.0 / 1023.0) && near (quantize (0.75f, sendSteps), 0.75));
        APP_CHECK (dbText (quantize (fromDb (0.0f), faderSteps)) == "0.0" && dbText (quantize (fromDb (-6.0f), faderSteps)) == "-6.0");
        APP_CHECK (dbText (quantize (fromDb (2.0f), sendSteps)) == "+2.0" && dbText (0.0f) == "-inf" && dbText (1.0f) == "+10.0");
        APP_CHECK (dbText (quantize (fromDb (-12.5f), sendSteps)) == "-12.5");
        // -/+ 1 dB: whole dB, -inf under -60, + from -inf comes back at -30
        for (int steps : { faderSteps, sendSteps })
        {
            APP_CHECK (dbText (step (quantize (fromDb (-6.0f), steps), +1, steps)) == "-5.0");
            APP_CHECK (dbText (step (quantize (fromDb (-6.0f), steps), -1, steps)) == "-7.0");
            APP_CHECK (dbText (step (quantize (fromDb (0.0f), steps), +1, steps)) == "+1.0");
            APP_CHECK (dbText (step (1.0f, +1, steps)) == "+10.0");
            APP_CHECK (step (quantize (fromDb (-60.0f), steps), -1, steps) == 0.0f);
            APP_CHECK (dbText (step (0.0f, +1, steps)) == "-30.0" && step (0.0f, -1, steps) == 0.0f);
            bool walk = true;
            float l = quantize (fromDb (-40.0f), steps);
            for (int i = 0; i < 50; ++i)
            {
                const float before = toDb (l);
                l = step (l, +1, steps);
                walk = walk && near (toDb (l), juce::jmin (10.0f, std::round (before) + 1.0f), 0.2);   // (a fader's steps are finer than 1 dB, not on it)
            }
            APP_CHECK (walk);
        }
    }

    {   // what can be typed as a mixer's address: an IPv4 address in numbers, maybe with a port
        APP_CHECK (MixerLink::isAddress ("192.168.1.20") && MixerLink::isAddress (" 10.0.0.2 ") && MixerLink::isAddress ("127.0.0.1:50123"));
        APP_CHECK (! MixerLink::isAddress ("x32.local") && ! MixerLink::isAddress ("192.168.1") && ! MixerLink::isAddress ("192.168.1.256")
                   && ! MixerLink::isAddress ("127.0.0.1:") && ! MixerLink::isAddress ("") && ! MixerLink::isAddress ("1.2.3.4:99999"));
    }

    {   // the desks: which, ports, sizes
        APP_CHECK (deskKindOf ("X32") == DeskKind::X32 && deskKindOf ("X32C") == DeskKind::X32 && deskKindOf ("X32RACK") == DeskKind::X32 && deskKindOf ("M32") == DeskKind::X32);
        APP_CHECK (deskKindOf ("XR18") == DeskKind::XAir && deskKindOf ("X18") == DeskKind::XAir && deskKindOf ("XR12") == DeskKind::XAir && deskKindOf ("MR18") == DeskKind::XAir);
        APP_CHECK (deskPort (DeskKind::X32) == 10023 && deskPort (DeskKind::XAir) == 10024);
        APP_CHECK (deskStrips (DeskKind::X32) == 48 && deskStrips (DeskKind::XAir) == 21 && deskBuses (DeskKind::X32) == 16 && deskBuses (DeskKind::XAir) == 6);
    }

    {   // the OSC paths of each desk
        const auto x = DeskKind::X32, a = DeskKind::XAir;
        APP_CHECK (stripPath (x, 0) == "/ch/01" && stripPath (x, 31) == "/ch/32" && stripPath (x, 32) == "/auxin/01" && stripPath (x, 39) == "/auxin/08");
        APP_CHECK (stripPath (x, 40) == "/fxrtn/01" && stripPath (x, 47) == "/fxrtn/08");
        APP_CHECK (stripPath (a, 0) == "/ch/01" && stripPath (a, 15) == "/ch/16" && stripPath (a, 16) == "/rtn/aux" && stripPath (a, 17) == "/rtn/1" && stripPath (a, 20) == "/rtn/4");
        APP_CHECK (sendLevelPath (x, 7, 1) == "/ch/08/mix/01/level" && sendLevelPath (x, 7, 16) == "/ch/08/mix/16/level");
        APP_CHECK (sendLevelPath (a, 7, 1) == "/ch/08/mix/01/level" && sendLevelPath (a, 16, 6) == "/rtn/aux/mix/06/level" && sendLevelPath (a, 17, 2) == "/rtn/1/mix/02/level");
        APP_CHECK (sendOnPath (x, 7, 3) == "/ch/08/mix/03/on" && sendOnPath (a, 7, 3).isEmpty());
        APP_CHECK (busPath (x, 3) == "/bus/03" && busPath (a, 3) == "/bus/3");
        APP_CHECK (mainPath (x) == "/main/st" && mainPath (a) == "/lr");
        APP_CHECK (defaultStripName (x, 7) == "Ch 8" && defaultStripName (x, 33) == "Aux 2" && defaultStripName (x, 42) == "FX 3");
        APP_CHECK (defaultStripName (a, 16) == "Aux" && defaultStripName (a, 18) == "FX 2");
        const auto xl = deskReadList (x), al = deskReadList (a);
        APP_CHECK (xl[0] == "/ch/01/config/name" && xl[1] == "/ch/01/config/color");
        APP_CHECK (xl.contains ("/bus/16/config/name") && xl.contains ("/main/st/mix/fader") && xl.contains ("/fxrtn/08/mix/16/on") && xl.contains ("/auxin/03/mix/05/level"));
        APP_CHECK (xl.size() == 48 * 4 + 16 * 3 + 2 + 48 * 16 * 2);
        APP_CHECK (al.contains ("/bus/6/config/name") && al.contains ("/lr/mix/on") && al.contains ("/rtn/4/mix/06/level") && ! al.contains ("/ch/01/mix/01/on"));
        APP_CHECK (! al.contains ("/bus/06/config/name") && al.size() == 21 * 4 + 6 * 3 + 2 + 21 * 6);
        APP_CHECK (deskColour (1) == deskColour (9) && deskColour (4) != deskColour (5));
    }

    {   // Stage mode's rows: the owner's own channels, the click and the cues, the rest in the desk's order, unnamed last
        APP_CHECK (busOwner ("IEM Rene") == "Rene" && busOwner ("Mon Drums") == "Drums" && busOwner ("Jan IEM") == "Jan" && busOwner ("In-ear Bass") == "Bass");
        APP_CHECK (busOwner ("Bus 5") == "" && busOwner ("") == "" && busOwner ("MixBus") == "MixBus" && busOwner ("Rene") == "Rene");
        const juce::StringArray names { "Kick", "Snare", "Bass", "Gtr Jan", "Gtr Rene", "Vox", "Vox Rene", "Click", "Cues", "", "Guide", "Irene" };
        const auto order = stageOrder ("Rene", names);
        APP_CHECK ((order == std::vector<int> { 4, 6, 7, 8, 10, 0, 1, 2, 3, 5, 11, 9 }));
        const auto main = stageOrder ("", names);   // MAIN, or a bus without an owner: click and cues first
        APP_CHECK ((main == std::vector<int> { 7, 8, 10, 0, 1, 2, 3, 4, 5, 6, 11, 9 }));
        APP_CHECK (stageOrder ("Drums", { "Kick", "Drums L", "Click" }) == (std::vector<int> { 1, 2, 0 }));
    }

    {   // echo: what comes from the desk is only taken in; while Hedron moves a control the desk's values don't pull it back
        MixerCore core;
        APP_CHECK (core.fromDesk ("/ch/01/mix/fader", 0.5, 0.0) && near (core.level ("/ch/01/mix/fader"), 0.5));
        APP_CHECK (! core.fromDesk ("/ch/01/mix/fader", 0.5, 10.0));   // the same again: nothing changed
        APP_CHECK (core.takeDue (20.0).empty() && ! core.waiting());   // never sent back
        core.set ("/ch/01/mix/fader", 0.7, 100.0);
        const auto out = core.takeDue (100.0);
        APP_CHECK (out.size() == 1 && out[0].first == "/ch/01/mix/fader" && near ((double) out[0].second, 0.7));
        APP_CHECK (! core.fromDesk ("/ch/01/mix/fader", 0.7, 120.0));   // its echo
        APP_CHECK (! core.fromDesk ("/ch/01/mix/fader", 0.5, 150.0) && near (core.level ("/ch/01/mix/fader"), 0.7));   // an older value mid-move
        APP_CHECK (core.takeDue (160.0).empty());
        APP_CHECK (core.fromDesk ("/ch/01/mix/fader", 0.6, 100.0 + MixerCore::holdMs + 50.0) && near (core.level ("/ch/01/mix/fader"), 0.6));   // later: the desk's move
        APP_CHECK (core.takeDue (2000.0).empty());
        APP_CHECK (core.fromDesk ("/ch/01/config/name", juce::String ("Kick"), 0.0) && core.text ("/ch/01/config/name") == "Kick");
        APP_CHECK (core.isOn ("/ch/02/mix/on") && core.fromDesk ("/ch/02/mix/on", 0, 0.0) && ! core.isOn ("/ch/02/mix/on"));
        APP_CHECK (! core.fromDesk ("/ch/03/mix/fader", juce::var(), 0.0));
    }

    {   // throttling: a drag of 60 moves a second goes out at most 30 times a second, the last value always arrives
        MixerCore core;
        int sentCount = 0;
        double lastValue = -1.0;
        for (int i = 0; i <= 60; ++i)
        {
            const double t = i * (1000.0 / 60.0);
            core.set ("/ch/05/mix/01/level", i / 100.0, t);
            for (const auto& [path, v] : core.takeDue (t)) { ++sentCount; lastValue = (double) v; }
        }
        APP_CHECK (sentCount <= 31 && sentCount >= 25);
        APP_CHECK (core.waiting() || near (lastValue, 0.6));
        for (const auto& [path, v] : core.takeDue (1100.0)) { ++sentCount; lastValue = (double) v; }
        APP_CHECK (near (lastValue, 0.6) && ! core.waiting());
        // two controls don't hold each other up
        core.set ("/ch/01/mix/on", 0, 2000.0);
        core.set ("/ch/02/mix/on", 0, 2000.0);
        APP_CHECK (core.takeDue (2000.0).size() == 2);
    }

    {   // the place's mixer is kept with the place in the settings
        OutputLayout l;
        l.name = "Rehearsal X32";
        l.mixer = { "X32 Compact", "192.168.1.20", "X32C", 0, { 5, 16 } };
        OutputLayout other;
        other.name = "Laptop";
        const auto back = layoutsFromVar (juce::JSON::parse (juce::JSON::toString (layoutsToVar ({ l, other }))));
        APP_CHECK (back.size() == 2 && back[0].mixer == l.mixer && ! back[1].mixer.isSet());
    }

    {   // OSC out and in: what the desk sends is read back as it was meant
        juce::OSCMessage m ("/ch/08/mix/01/level");
        m.addFloat32 (0.8f);
        APP_CHECK (near ((double) valueOf (m), 0.8) && valueOf (oscFor ("/ch/01/mix/on", 1)).isInt() && valueOf (oscFor ("/x", juce::String ("Kick"))) == juce::var ("Kick"));
        const char raw[] = { '/', 'c', 'h', '/', '0', '1', '/', 'm', 'i', 'x', '/', 'o', 'n', 0, 0, 0, ',', 'i', 0, 0, 0, 0, 0, 1 };
        const auto decoded = decodeOscMessage (raw, (int) sizeof (raw));
        APP_CHECK (decoded.has_value() && decoded->getAddressPattern().toString() == "/ch/01/mix/on" && decoded->size() == 1 && (*decoded)[0].getInt32() == 1);
        const char query[] = { '/', 'x', 'i', 'n', 'f', 'o', 0, 0 };
        const auto q = decodeOscMessage (query, (int) sizeof (query));
        APP_CHECK (q.has_value() && q->isEmpty());
        APP_CHECK (! decodeOscMessage ("#bundle\0", 8).has_value());
    }

    {   // the made-up desk over UDP on 127.0.0.1: /xinfo, a question, a change sent to who subscribed (also back)
        FakeDesk desk (DeskKind::XAir);
        APP_CHECK (desk.start (0) && desk.port() > 0);
        juce::DatagramSocket client (false);
        APP_CHECK (client.bindToPort (0, "127.0.0.1"));
        juce::OSCSender out;
        out.connectToSocket (client, "127.0.0.1", desk.port());
        auto receive = [&client] () -> std::optional<juce::OSCMessage>
        {
            char buffer[2048];
            if (client.waitUntilReady (true, 1000) != 1) return std::nullopt;
            juce::String ip;
            int port = 0;
            const int n = client.read (buffer, (int) sizeof (buffer), false, ip, port);
            return n > 0 ? decodeOscMessage (buffer, n) : std::nullopt;
        };
        out.send (juce::OSCMessage ("/xinfo"));
        auto info = receive();
        APP_CHECK (info.has_value() && info->getAddressPattern().toString() == "/xinfo" && info->size() == 4 && (*info)[2].getString() == "XR18"
                   && (*info)[0].getString() == desk.address());
        out.send (juce::OSCMessage ("/bus/2/config/name"));
        auto name = receive();
        APP_CHECK (name.has_value() && name->getAddressPattern().toString() == "/bus/2/config/name" && (*name)[0].getString() == "IEM Rene");
        out.send (juce::OSCMessage ("/xremote"));
        juce::Thread::sleep (100);
        APP_CHECK (desk.subscribers() == 1);
        out.send (oscFor ("/ch/08/mix/01/level", 0.8));
        auto echo = receive();
        APP_CHECK (echo.has_value() && echo->getAddressPattern().toString() == "/ch/08/mix/01/level" && near ((double) valueOf (*echo), 0.8, 1.0e-6));
        APP_CHECK (near ((double) desk.value ("/ch/08/mix/01/level"), 0.8, 1.0e-6));
        desk.move ("/lr/mix/on", 0);
        auto moved = receive();
        APP_CHECK (moved.has_value() && moved->getAddressPattern().toString() == "/lr/mix/on" && (*moved)[0].getInt32() == 0);
        out.send (juce::OSCMessage ("/nothing/here"));
        APP_CHECK (! receive().has_value());   // the desk doesn't answer what it doesn't have
        desk.goAway();
        out.send (juce::OSCMessage ("/xinfo"));
        APP_CHECK (! receive().has_value());
        APP_CHECK (desk.comeBack());
        out.send (juce::OSCMessage ("/xinfo"));
        APP_CHECK (receive().has_value() && (int) desk.value ("/lr/mix/on") == 0);   // back on its port, with what it held
    }
}
