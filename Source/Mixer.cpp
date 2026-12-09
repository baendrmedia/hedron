#include "Mixer.h"

#include <cmath>
#include <limits>

namespace sl::app
{

//==============================================================================
// The desks

DeskKind deskKindOf (const juce::String& model)
{
    const auto m = model.toUpperCase().removeCharacters (" -_");
    if (m.startsWith ("XR") || m.startsWith ("X18") || m.startsWith ("MR") || m.contains ("XAIR")) return DeskKind::XAir;
    return DeskKind::X32;
}

int deskPort (DeskKind k) { return k == DeskKind::X32 ? 10023 : 10024; }
juce::String deskKindName (DeskKind k) { return k == DeskKind::X32 ? "X32" : "XR18"; }
int deskInputs (DeskKind k) { return k == DeskKind::X32 ? 32 : 16; }
int deskAuxes (DeskKind k) { return k == DeskKind::X32 ? 8 : 1; }
int deskFxReturns (DeskKind k) { return k == DeskKind::X32 ? 8 : 4; }
int deskBuses (DeskKind k) { return k == DeskKind::X32 ? 16 : 6; }
int deskStrips (DeskKind k) { return deskInputs (k) + deskAuxes (k) + deskFxReturns (k); }

static juce::String two (int n) { return juce::String (n).paddedLeft ('0', 2); }

juce::String stripPath (DeskKind k, int strip)
{
    const int inputs = deskInputs (k), auxes = deskAuxes (k);
    if (strip < inputs) return "/ch/" + two (strip + 1);
    if (strip < inputs + auxes)
        return k == DeskKind::X32 ? "/auxin/" + two (strip - inputs + 1) : juce::String ("/rtn/aux");
    const int fx = strip - inputs - auxes + 1;
    return k == DeskKind::X32 ? "/fxrtn/" + two (fx) : "/rtn/" + juce::String (fx);
}

juce::String busPath (DeskKind k, int bus) { return k == DeskKind::X32 ? "/bus/" + two (bus) : "/bus/" + juce::String (bus); }
juce::String mainPath (DeskKind k) { return k == DeskKind::X32 ? "/main/st" : "/lr"; }
juce::String sendLevelPath (DeskKind k, int strip, int bus) { return stripPath (k, strip) + "/mix/" + two (bus) + "/level"; }
juce::String sendOnPath (DeskKind k, int strip, int bus) { return k == DeskKind::X32 ? stripPath (k, strip) + "/mix/" + two (bus) + "/on" : juce::String(); }

juce::String defaultStripName (DeskKind k, int strip)
{
    const int inputs = deskInputs (k), auxes = deskAuxes (k);
    if (strip < inputs) return "Ch " + juce::String (strip + 1);
    if (strip < inputs + auxes) return k == DeskKind::X32 ? "Aux " + juce::String (strip - inputs + 1) : juce::String ("Aux");
    return "FX " + juce::String (strip - inputs - auxes + 1);
}

juce::StringArray deskReadList (DeskKind k)
{
    juce::StringArray a;
    const int strips = deskStrips (k), buses = deskBuses (k);
    for (int s = 0; s < strips; ++s) { a.add (stripPath (k, s) + "/config/name"); a.add (stripPath (k, s) + "/config/color"); }
    for (int b = 1; b <= buses; ++b) a.add (busPath (k, b) + "/config/name");
    a.add (mainPath (k) + "/mix/fader");
    a.add (mainPath (k) + "/mix/on");
    for (int b = 1; b <= buses; ++b) { a.add (busPath (k, b) + "/mix/fader"); a.add (busPath (k, b) + "/mix/on"); }
    for (int s = 0; s < strips; ++s) { a.add (stripPath (k, s) + "/mix/fader"); a.add (stripPath (k, s) + "/mix/on"); }
    for (int b = 1; b <= buses; ++b)
        for (int s = 0; s < strips; ++s)
        {
            a.add (sendLevelPath (k, s, b));
            if (k == DeskKind::X32) a.add (sendOnPath (k, s, b));
        }
    return a;
}

juce::Colour deskColour (int index)
{
    static const juce::uint32 colours[] = { 0xff4a4036, 0xffe5392f, 0xff3fb34f, 0xfff2d43a, 0xff3f7bf5, 0xffb44dff, 0xff35d3df, 0xffeeeeee };
    return juce::Colour (colours[(size_t) (juce::jlimit (0, 15, index) % 8)]);
}

//==============================================================================
// The fader law

namespace deskLaw
{
    float toDb (float l)
    {
        if (l <= 0.0f) return -std::numeric_limits<float>::infinity();
        l = juce::jmin (1.0f, l);
        if (l >= 0.5f) return l * 40.0f - 30.0f;
        if (l >= 0.25f) return l * 80.0f - 50.0f;
        if (l >= 0.0625f) return l * 160.0f - 70.0f;
        return l * 480.0f - 90.0f;
    }

    float fromDb (float db)
    {
        if (! std::isfinite (db)) return db > 0.0f ? 1.0f : 0.0f;
        if (db <= -90.0f) return 0.0f;
        float l;
        if (db < -60.0f) l = (db + 90.0f) / 480.0f;
        else if (db < -30.0f) l = (db + 70.0f) / 160.0f;
        else if (db < -10.0f) l = (db + 50.0f) / 80.0f;
        else l = (db + 30.0f) / 40.0f;
        return juce::jlimit (0.0f, 1.0f, l);
    }

    float quantize (float l, int steps)
    {
        return (float) juce::roundToInt (juce::jlimit (0.0f, 1.0f, l) * (float) steps) / (float) steps;
    }

    juce::String dbText (float l)
    {
        const float db = toDb (l);
        if (! std::isfinite (db) || db < -89.95f) return "-inf";
        const float r = std::round (db * 10.0f) / 10.0f;
        if (std::abs (r) < 0.05f) return "0.0";
        return (r > 0.0f ? "+" : "") + juce::String (r, 1);
    }

    float step (float l, int delta, int steps)
    {
        const float db = toDb (l);
        if (! std::isfinite (db) || l <= 0.0f)
            return delta > 0 ? quantize (fromDb (-30.0f), steps) : 0.0f;
        float next = std::round (db) + (float) delta;
        if (next < -60.0f) return 0.0f;
        next = juce::jmin (10.0f, next);
        return quantize (fromDb (next), steps);
    }
}

//==============================================================================
// The mixes

static juce::StringArray wordsOf (const juce::String& s)
{
    auto w = juce::StringArray::fromTokens (s.replaceCharacters ("-_/.:()", "       "), " ", {});
    w.removeEmptyStrings();
    return w;
}

juce::String busOwner (const juce::String& busName)
{
    static const juce::StringArray mixWords { "iem", "iems", "ie", "inear", "inears", "in", "ear", "ears", "mon", "mons", "monitor", "monitors",
                                              "mix", "bus", "aux", "send" };
    juce::StringArray kept;
    for (const auto& w : wordsOf (busName))
        if (! mixWords.contains (w, true) && ! w.containsOnly ("0123456789")) kept.add (w);
    return kept.joinIntoString (" ");
}

std::vector<int> stageOrder (const juce::String& owner, const juce::StringArray& names)
{
    const auto ownerWords = wordsOf (owner);
    auto isOwn = [&] (const juce::String& name)
    {
        if (ownerWords.isEmpty() || name.isEmpty()) return false;
        const auto w = wordsOf (name);
        for (const auto& o : ownerWords) if (o.length() >= 2 && w.contains (o, true)) return true;
        return false;
    };
    auto isCue = [] (const juce::String& name)
    {
        return name.containsIgnoreCase ("click") || name.containsIgnoreCase ("cue") || name.containsIgnoreCase ("guide");
    };
    std::vector<int> own, cues, rest, unnamed;
    for (int i = 0; i < names.size(); ++i)
    {
        const auto& n = names[i];
        if (n.isEmpty()) unnamed.push_back (i);
        else if (isOwn (n)) own.push_back (i);
        else if (isCue (n)) cues.push_back (i);
        else rest.push_back (i);
    }
    for (auto* part : { &cues, &rest, &unnamed }) own.insert (own.end(), part->begin(), part->end());
    return own;
}

//==============================================================================
// MixerCore

bool MixerCore::same (const juce::var& a, const juce::var& b)
{
    const bool na = a.isDouble() || a.isInt() || a.isInt64() || a.isBool(), nb = b.isDouble() || b.isInt() || b.isInt64() || b.isBool();
    if (na && nb) return std::abs ((double) a - (double) b) < 1.0e-4;
    if (na != nb) return false;
    return a.toString() == b.toString() && a.isVoid() == b.isVoid();
}

bool MixerCore::fromDesk (const juce::String& path, const juce::var& value, double nowMs)
{
    if (value.isVoid()) return false;
    // Hedron is moving this control (or just did): what the desk says about it now is its own echo or older
    if (const auto o = outs.find (path); o != outs.end() && (o->second.waiting || nowMs - o->second.setAt < holdMs)) return false;
    if (const auto v = values.find (path); v != values.end() && same (v->second, value)) return false;
    values[path] = value;
    return true;
}

void MixerCore::set (const juce::String& path, const juce::var& value, double nowMs)
{
    values[path] = value;
    auto& o = outs[path];
    o.value = value;
    o.waiting = true;
    o.setAt = nowMs;
}

std::vector<std::pair<juce::String, juce::var>> MixerCore::takeDue (double nowMs)
{
    std::vector<std::pair<juce::String, juce::var>> due;
    for (auto& [path, o] : outs)
        if (o.waiting && nowMs - o.lastSent >= sendGapMs - 0.01)
        {
            due.emplace_back (path, o.value);
            o.lastSent = nowMs;
            o.waiting = false;
        }
    return due;
}

bool MixerCore::waiting() const
{
    for (const auto& [path, o] : outs) if (o.waiting) return true;
    return false;
}

juce::var MixerCore::get (const juce::String& path) const
{
    const auto v = values.find (path);
    return v != values.end() ? v->second : juce::var();
}

float MixerCore::level (const juce::String& path, float otherwise) const
{
    const auto v = get (path);
    return v.isVoid() || v.isString() ? otherwise : (float) (double) v;
}

bool MixerCore::isOn (const juce::String& path) const
{
    const auto v = get (path);
    return v.isVoid() || (int) v != 0;
}

juce::String MixerCore::text (const juce::String& path) const
{
    const auto v = get (path);
    return v.isString() ? v.toString() : juce::String();
}

//==============================================================================
// OSC

std::optional<juce::OSCMessage> decodeOscMessage (const void* data, int size)
{
    const auto* p = static_cast<const char*> (data);
    int pos = 0;
    auto readString = [&] (juce::String& out)
    {
        const int start = pos;
        while (pos < size && p[pos] != 0) ++pos;
        if (pos >= size) return false;
        out = juce::String::fromUTF8 (p + start, pos - start);
        pos = (pos + 4) & ~3;
        return pos <= size;
    };
    auto readInt = [&] (juce::uint32& out)
    {
        if (pos + 4 > size) return false;
        out = ((juce::uint32) (juce::uint8) p[pos] << 24) | ((juce::uint32) (juce::uint8) p[pos + 1] << 16)
            | ((juce::uint32) (juce::uint8) p[pos + 2] << 8) | (juce::uint32) (juce::uint8) p[pos + 3];
        pos += 4;
        return true;
    };
    juce::String address;
    if (size < 4 || p[0] != '/' || ! readString (address)) return std::nullopt;
    try
    {
        juce::OSCMessage m { juce::OSCAddressPattern (address) };
        if (pos >= size) return m;   // (no type tags: no values)
        juce::String tags;
        if (! readString (tags) || ! tags.startsWithChar (',')) return std::nullopt;
        for (int t = 1; t < tags.length(); ++t)
        {
            const auto tag = tags[t];
            if (tag == 'i')
            {
                juce::uint32 v = 0;
                if (! readInt (v)) return std::nullopt;
                m.addInt32 ((juce::int32) v);
            }
            else if (tag == 'f')
            {
                juce::uint32 v = 0;
                if (! readInt (v)) return std::nullopt;
                float f = 0.0f;
                std::memcpy (&f, &v, 4);
                m.addFloat32 (f);
            }
            else if (tag == 's')
            {
                juce::String s;
                if (! readString (s)) return std::nullopt;
                m.addString (s);
            }
            else if (tag == 'b')
            {
                juce::uint32 n = 0;
                if (! readInt (n) || pos + (int) n > size) return std::nullopt;
                pos = (pos + (int) n + 3) & ~3;
            }
            else if (tag != 'T' && tag != 'F' && tag != 'N' && tag != 'I')
                return std::nullopt;
        }
        return m;
    }
    catch (...) { return std::nullopt; }
}

juce::OSCMessage oscFor (const juce::String& path, const juce::var& value)
{
    juce::OSCMessage m { juce::OSCAddressPattern (path) };
    if (value.isDouble()) m.addFloat32 ((float) (double) value);
    else if (value.isInt() || value.isInt64() || value.isBool()) m.addInt32 ((int) value);
    else if (value.isString()) m.addString (value.toString());
    return m;
}

juce::var valueOf (const juce::OSCMessage& m)
{
    if (m.isEmpty()) return {};
    const auto& a = m[0];
    if (a.isFloat32()) return (double) a.getFloat32();
    if (a.isInt32()) return a.getInt32();
    if (a.isString()) return a.getString();
    return {};
}

//==============================================================================
// MixerLink

MixerLink::MixerLink() = default;

MixerLink::~MixerLink()
{
    stopTimer();
    receiver.removeListener (this);
    receiver.disconnect();
    sender.disconnect();
    if (socket != nullptr) socket->shutdown();
    socket.reset();
    fakeDesk.reset();
}

bool MixerLink::testRun()
{
    for (const auto* name : { "HEDRON_APP_SCRIPT", "HEDRON_APP_SNAPSHOTS" })
        if (juce::SystemStats::getEnvironmentVariable (name, {}).isNotEmpty()) return true;
    return false;
}

bool MixerLink::open()
{
    if (socket != nullptr) return true;
    auto s = std::make_unique<juce::DatagramSocket> (true);
    if (! s->bindToPort (0)) return false;
    socket = std::move (s);
    sender.connectToSocket (*socket, "127.0.0.1", 9);   // (every message says where it goes)
    receiver.connectToSocket (*socket);
    receiver.addListener (this);
    return true;
}

void MixerLink::sendTo (const juce::String& ip, int port, const juce::OSCMessage& m)
{
    // a run that clicks through the app by itself talks to nothing but the made-up desk
    if (ip.isEmpty() || port <= 0 || (testRun() && ip != "127.0.0.1")) return;
    if (! open()) return;
    sender.sendToIPAddress (ip, port, m);
}

void MixerLink::sendToDesk (const juce::OSCMessage& m)
{
    if (! target.isSet()) return;
    sendTo (target.ip, target.port > 0 ? target.port : deskPort (deskKind), m);
}

juce::String MixerLink::addressOf (const PlaceMixer& d)
{
    return d.port > 0 ? d.ip + ":" + juce::String (d.port) : d.ip;
}

void MixerLink::find()
{
    if (! open()) return;
    findUntil = nowMs() + 3000.0;
    if (! testRun())
    {
        juce::StringArray to { "255.255.255.255" };
        for (const auto& a : juce::IPAddress::getAllAddresses (false))
            if (a != juce::IPAddress::local (false))
                to.addIfNotAlreadyThere (juce::IPAddress::getInterfaceBroadcastAddress (a).toString());
        to.removeString ("0.0.0.0");
        for (const auto& ip : to)
            for (int port : { 10023, 10024 }) sendTo (ip, port, juce::OSCMessage ("/xinfo"));
    }
    if (fakeDesk != nullptr && fakeDesk->running()) ask (fakeDesk->address());
    startTimerHz (100);
    update();
}

bool MixerLink::isAddress (const juce::String& text)
{
    const auto ip = text.trim().upToFirstOccurrenceOf (":", false, false);
    const auto parts = juce::StringArray::fromTokens (ip, ".", {});
    if (parts.size() != 4) return false;
    for (const auto& p : parts)
        if (p.isEmpty() || p.length() > 3 || ! p.containsOnly ("0123456789") || p.getIntValue() > 255) return false;
    const auto port = text.trim().fromFirstOccurrenceOf (":", false, false);
    return ! text.contains (":") || (port.containsOnly ("0123456789") && port.getIntValue() > 0 && port.getIntValue() < 65536);
}

void MixerLink::ask (const juce::String& address)
{
    // (numbers only: a name would be looked up on the message thread at every message)
    if (! isAddress (address)) return;
    auto text = address.trim();
    const auto ip = text.upToFirstOccurrenceOf (":", false, false).trim();
    const int port = text.contains (":") ? text.fromFirstOccurrenceOf (":", false, false).getIntValue() : 0;
    findUntil = nowMs() + 3000.0;
    if (port > 0)
    {
        askedPorts[ip] = port;
        sendTo (ip, port, juce::OSCMessage ("/xinfo"));
    }
    else
        for (int p : { 10023, 10024 }) sendTo (ip, p, juce::OSCMessage ("/xinfo"));
    startTimerHz (100);
    update();
}

bool MixerLink::finding() const { return nowMs() < findUntil; }

juce::String MixerLink::stateText() const
{
    switch (linkState)
    {
        case State::Connected: return "connected";
        case State::Looking:   return "looking";
        case State::Lost:      return "lost";
        case State::None:      break;
    }
    return "none";
}

void MixerLink::use (const PlaceMixer& desk)
{
    const bool same = desk.ip == target.ip && desk.port == target.port && desk.model == target.model;
    target.notInEars = desk.notInEars;
    target.name = desk.name;
    if (same && (linkState != State::None || ! desk.isSet())) { update(); return; }
    target = desk;
    deskKind = deskKindOf (desk.model);
    core.clear();
    xairMuted.clear();
    toRead.clear();
    readTotal = 0;
    secondPass = false;
    readAgainAt = 0.0;
    heardSinceUse = false;
    lastHeard = lastPing = lastRemote = 0.0;
    linkState = desk.isSet() ? State::Looking : State::None;
    if (desk.isSet()) { open(); startTimerHz (100); }
    update();
}

float MixerLink::readDone() const
{
    if (readTotal <= 0) return linkState == State::Connected ? 1.0f : 0.0f;
    return juce::jlimit (0.0f, 1.0f, (float) core.size() / (float) readTotal);
}

void MixerLink::connected()
{
    linkState = State::Connected;
    toRead = deskReadList (deskKind);
    readTotal = toRead.size();
    secondPass = false;
    readAgainAt = 0.0;
    sendToDesk (juce::OSCMessage ("/xremote"));
    lastRemote = nowMs();
    update();
}

void MixerLink::update() { sendChangeMessage(); }

void MixerLink::oscMessageReceived (const juce::OSCMessage& m)
{
    const auto address = m.getAddressPattern().toString();
    const double now = nowMs();
    if (address == "/xinfo")
    {
        if (m.size() < 3 || ! m[0].isString() || ! m[1].isString() || ! m[2].isString()) return;
        const auto field = m[0].getString();
        PlaceMixer d;
        d.ip = field.upToFirstOccurrenceOf (":", false, false).trim();
        d.name = m[1].getString().trim();
        d.model = m[2].getString().trim();
        if (field.contains (":")) d.port = field.fromFirstOccurrenceOf (":", false, false).getIntValue();
        else if (const auto a = askedPorts.find (d.ip); a != askedPorts.end()) d.port = a->second;
        if (d.port == deskPort (deskKindOf (d.model))) d.port = 0;
        if (d.ip.isEmpty()) return;
        if (d.name.isEmpty()) d.name = d.model.isNotEmpty() ? d.model : deskKindName (deskKindOf (d.model));
        foundDesks.erase (std::remove_if (foundDesks.begin(), foundDesks.end(), [&d] (const PlaceMixer& f) { return f.ip == d.ip && f.port == d.port; }),
                          foundDesks.end());
        foundDesks.push_back (d);
        if (target.isSet() && target.ip == d.ip && target.port == d.port)
        {
            lastHeard = now;
            heardSinceUse = true;
            if (linkState != State::Connected) connected();
        }
        update();
        return;
    }
    if (! target.isSet() || linkState == State::None || ! heardSinceUse) return;
    lastHeard = now;
    if (linkState != State::Connected) connected();
    if (m.size() > 0) change (address, valueOf (m));
}

void MixerLink::change (const juce::String& path, const juce::var& value)
{
    // a send muted here (an X-Air has no send on/off) that the desk turned up again isn't muted any more
    if (const auto x = xairMuted.find (path); x != xairMuted.end() && ! value.isString() && (double) value > 0.0) xairMuted.erase (x);
    if (core.fromDesk (path, value, nowMs())) update();
}

void MixerLink::timerCallback()
{
    const double now = nowMs();
    if (! target.isSet())
    {
        if (now > findUntil) { stopTimer(); update(); }
        return;
    }
    if (now - lastPing >= 1000.0)
    {
        sendToDesk (juce::OSCMessage ("/xinfo"));   // (the desk's answer says it's there)
        lastPing = now;
    }
    if (linkState == State::Connected && now - lastHeard > 3500.0)
    {
        linkState = State::Lost;
        toRead.clear();
        update();
    }
    if (linkState != State::Connected) return;
    if (now - lastRemote >= 8000.0)
    {
        sendToDesk (juce::OSCMessage ("/xremote"));   // the desk sends its changes for 10 s after each
        lastRemote = now;
    }
    // the questions, a few at a time (a burst of hundreds would be dropped on the way)
    for (int n = 0; n < 24 && ! toRead.isEmpty(); ++n)
    {
        sendToDesk (juce::OSCMessage (juce::OSCAddressPattern (toRead[0])));
        toRead.remove (0);
    }
    if (toRead.isEmpty() && ! secondPass && readTotal > 0) { secondPass = true; readAgainAt = now + 1000.0; }
    if (secondPass && readAgainAt > 0.0 && now >= readAgainAt)
    {
        // what didn't come the first time is asked once more
        readAgainAt = 0.0;
        for (const auto& p : deskReadList (deskKind)) if (! core.has (p)) toRead.add (p);
    }
    for (const auto& [path, value] : core.takeDue (now))
    {
        sendToDesk (oscFor (path, value));
        ++sent;
    }
}

//==============================================================================
// The mixes

juce::String MixerLink::stripName (int strip) const
{
    const auto n = core.text (stripPath (deskKind, strip) + "/config/name").trim();
    return n.isNotEmpty() ? n : defaultStripName (deskKind, strip);
}

bool MixerLink::stripNamed (int strip) const { return core.text (stripPath (deskKind, strip) + "/config/name").trim().isNotEmpty(); }

int MixerLink::stripColour (int strip) const
{
    const auto v = core.get (stripPath (deskKind, strip) + "/config/color");
    return v.isVoid() || v.isString() ? 0 : juce::jlimit (0, 15, (int) v);
}

juce::String MixerLink::busName (int bus) const
{
    const auto n = core.text (busPath (deskKind, bus) + "/config/name").trim();
    return n.isNotEmpty() ? n : "Bus " + juce::String (bus);
}

juce::String MixerLink::mixName (int mix) const { return mix == 0 ? juce::String ("MAIN") : busName (mix); }

juce::String MixerLink::levelPath (int mix, int strip) const
{
    return mix == 0 ? stripPath (deskKind, strip) + "/mix/fader" : sendLevelPath (deskKind, strip, mix);
}

float MixerLink::level (int mix, int strip) const { return core.level (levelPath (mix, strip)); }

bool MixerLink::muted (int mix, int strip) const
{
    if (mix == 0) return ! core.isOn (stripPath (deskKind, strip) + "/mix/on");
    if (deskKind == DeskKind::X32) return ! core.isOn (sendOnPath (deskKind, strip, mix));
    return xairMuted.count (levelPath (mix, strip)) > 0;
}

float MixerLink::mixVolume (int mix) const
{
    return core.level ((mix == 0 ? mainPath (deskKind) : busPath (deskKind, mix)) + "/mix/fader");
}

bool MixerLink::mixMuted (int mix) const
{
    return ! core.isOn ((mix == 0 ? mainPath (deskKind) : busPath (deskKind, mix)) + "/mix/on");
}

void MixerLink::setLevel (int mix, int strip, float l)
{
    if (linkState != State::Connected) return;
    const auto path = levelPath (mix, strip);
    xairMuted.erase (path);   // (moving a muted X-Air send brings it back)
    core.set (path, (double) deskLaw::quantize (l, stepsOf (mix)), nowMs());
    timerCallback();          // (the first move goes out at once; a drag's next ones as their turn comes)
    update();
}

void MixerLink::setMuted (int mix, int strip, bool m)
{
    if (linkState != State::Connected) return;
    if (mix == 0) core.set (stripPath (deskKind, strip) + "/mix/on", m ? 0 : 1, nowMs());
    else if (deskKind == DeskKind::X32) core.set (sendOnPath (deskKind, strip, mix), m ? 0 : 1, nowMs());
    else
    {
        // an X-Air has no on/off per send: muted is -inf, and the level comes back from here
        const auto path = levelPath (mix, strip);
        if (m && xairMuted.count (path) == 0)
        {
            xairMuted[path] = level (mix, strip);
            core.set (path, 0.0, nowMs());
        }
        else if (! m && xairMuted.count (path) > 0)
        {
            const float was = xairMuted[path];
            xairMuted.erase (path);
            core.set (path, (double) deskLaw::quantize (was, deskLaw::sendSteps), nowMs());
        }
    }
    timerCallback();
    update();
}

void MixerLink::setMixVolume (int mix, float l)
{
    if (linkState != State::Connected) return;
    core.set ((mix == 0 ? mainPath (deskKind) : busPath (deskKind, mix)) + "/mix/fader", (double) deskLaw::quantize (l, deskLaw::faderSteps), nowMs());
    timerCallback();
    update();
}

void MixerLink::setMixMuted (int mix, bool m)
{
    if (linkState != State::Connected) return;
    core.set ((mix == 0 ? mainPath (deskKind) : busPath (deskKind, mix)) + "/mix/on", m ? 0 : 1, nowMs());
    timerCallback();
    update();
}

//==============================================================================
// The made-up desk

juce::String MixerLink::startFake (DeskKind k)
{
    fakeDesk.reset();
    fakeDesk = std::make_unique<FakeDesk> (k);
    if (! fakeDesk->start (0)) { fakeDesk.reset(); return {}; }
    fakePort = fakeDesk->port();
    return fakeDesk->address();
}

void MixerLink::fakeAway() { if (fakeDesk != nullptr) fakeDesk->goAway(); }
bool MixerLink::fakeBack() { return fakeDesk != nullptr && fakeDesk->comeBack(); }

FakeDesk::FakeDesk (DeskKind k) : juce::Thread ("Hedron made-up desk"), deskKind (k)
{
    // what a desk holds after a reset: no names, everything at -inf but the masters at 0 dB, all on
    for (const auto& p : deskReadList (k))
    {
        if (p.endsWith ("/name")) values[p] = juce::String();
        else if (p.endsWith ("/color")) values[p] = 0;
        else if (p.endsWith ("/on")) values[p] = 1;
        else values[p] = 0.0;
    }
    auto db = [] (float d) { return (double) deskLaw::quantize (deskLaw::fromDb (d), deskLaw::faderSteps); };
    auto sendDb = [] (float d) { return (double) deskLaw::quantize (deskLaw::fromDb (d), deskLaw::sendSteps); };
    // the band
    const char* names[] = { "Kick", "Snare", "Tom 1", "Tom 2", "OH L", "OH R", "Bass", "Gtr Jan", "Gtr Rene", "Vox", "Vox Jan", "Vox Rene", "Click", "Cues", "Samples L", "Samples R" };
    const int colours[] = { 1, 1, 1, 1, 1, 1, 4, 3, 3, 5, 5, 5, 6, 6, 7, 7 };
    const float mainDb[] = { -2, -3, -6, -6, -8, -8, -4, -5, -5, 0, -3, -3, -100, -100, -7, -7 };
    const float janDb[] = { -6, -4, -12, -12, -10, -10, -3, 2, -5, -2, 0, -8, -4, -6, -9, -9 };
    const float reneDb[] = { -6, -5, -14, -14, -12, -12, -2, -8, 3, -4, -6, 0, -3, -6, -10, -10 };
    const float drumsDb[] = { 0, 0, -3, -3, -6, -6, -2, -10, -10, -8, -12, -12, 0, -6, -6, -6 };
    const float bassDb[] = { -2, -4, -12, -12, -12, -12, 0, -8, -8, -6, -10, -10, -3, -6, -9, -9 };
    for (int c = 0; c < 16; ++c)
    {
        const auto ch = stripPath (k, c);
        values[ch + "/config/name"] = juce::String (names[c]);
        values[ch + "/config/color"] = colours[c];
        values[ch + "/mix/fader"] = mainDb[c] < -90.0f ? 0.0 : db (mainDb[c]);
        if (c == 12 || c == 13) values[ch + "/mix/on"] = 0;   // the click and the cues aren't on the PA
        const float* sends[] = { janDb, reneDb, drumsDb, bassDb };
        for (int b = 1; b <= 4; ++b) values[sendLevelPath (k, c, b)] = sendDb (sends[b - 1][c]);
    }
    const char* buses[] = { "IEM Jan", "IEM Rene", "IEM Drums", "IEM Bass" };
    const float busDb[] = { -2, -4, 0, -1 };
    for (int b = 1; b <= 4; ++b)
    {
        values[busPath (k, b) + "/config/name"] = juce::String (buses[b - 1]);
        values[busPath (k, b) + "/mix/fader"] = db (busDb[b - 1]);
    }
    for (int b = 5; b <= deskBuses (k); ++b) values[busPath (k, b) + "/mix/fader"] = db (0.0f);
    values[mainPath (k) + "/mix/fader"] = db (0.0f);
    // FX returns: the first two named, a bit of them on the PA
    const int fx = deskInputs (k) + deskAuxes (k);
    values[stripPath (k, fx) + "/config/name"] = juce::String (k == DeskKind::X32 ? "Rev L" : "Reverb");
    values[stripPath (k, fx + 1) + "/config/name"] = juce::String (k == DeskKind::X32 ? "Rev R" : "Delay");
    values[stripPath (k, fx) + "/config/color"] = 6;
    values[stripPath (k, fx + 1) + "/config/color"] = 6;
    values[stripPath (k, fx) + "/mix/fader"] = db (-10.0f);
    values[stripPath (k, fx + 1) + "/mix/fader"] = db (-10.0f);
}

FakeDesk::~FakeDesk() { goAway(); }

bool FakeDesk::start (int port)
{
    goAway();
    auto s = std::make_unique<juce::DatagramSocket> (false);
    if (! s->bindToPort (port, "127.0.0.1")) return false;
    socket = std::move (s);
    boundPort = socket->getBoundPort();
    sender.connectToSocket (*socket, "127.0.0.1", boundPort);
    startThread();
    return true;
}

void FakeDesk::goAway()
{
    signalThreadShouldExit();
    if (socket != nullptr) socket->shutdown();
    stopThread (2000);
    {
        const juce::ScopedLock sl (sendLock);
        sender.disconnect();
    }
    socket.reset();
    const juce::ScopedLock sl (lock);
    subs.clear();
}

bool FakeDesk::comeBack() { return boundPort > 0 && start (boundPort); }

juce::var FakeDesk::value (const juce::String& path) const
{
    const juce::ScopedLock sl (lock);
    const auto v = values.find (path);
    return v != values.end() ? v->second : juce::var();
}

int FakeDesk::subscribers() const
{
    const juce::ScopedLock sl (lock);
    const double now = juce::Time::getMillisecondCounterHiRes();
    return (int) std::count_if (subs.begin(), subs.end(), [now] (const Sub& s) { return s.until > now; });
}

/** A value as the desk keeps it at that address: a float stays a float (0..1), a number an int, text text. */
static juce::var keptAs (const juce::var& was, const juce::var& in)
{
    if (was.isDouble()) return in.isString() ? 0.0 : (double) juce::jlimit (0.0f, 1.0f, (float) (double) in);
    if (was.isInt()) return in.isString() ? 0 : (int) in;
    if (was.isString()) return in.toString();
    return in;
}

void FakeDesk::move (const juce::String& path, const juce::var& value)
{
    juce::var held;
    {
        const juce::ScopedLock sl (lock);
        auto& v = values[path];
        v = keptAs (v, value);
        held = v;
    }
    tellSubscribers (oscFor (path, held));
}

void FakeDesk::run()
{
    juce::HeapBlock<char> buffer (8192);
    while (! threadShouldExit())
    {
        auto* s = socket.get();
        if (s == nullptr) return;
        const int ready = s->waitUntilReady (true, 50);
        if (ready < 0) return;
        if (ready == 0) continue;
        juce::String ip;
        int port = 0;
        const int n = s->read (buffer.getData(), 8192, false, ip, port);
        if (n <= 0) continue;
        if (auto m = decodeOscMessage (buffer.getData(), n)) handle (*m, ip, port);
    }
}

void FakeDesk::sendTo (const juce::String& ip, int port, const juce::OSCMessage& m)
{
    const juce::ScopedLock sl (sendLock);
    if (socket != nullptr) sender.sendToIPAddress (ip, port, m);
}

void FakeDesk::tellSubscribers (const juce::OSCMessage& m)
{
    std::vector<Sub> to;
    {
        const juce::ScopedLock sl (lock);
        const double now = juce::Time::getMillisecondCounterHiRes();
        for (const auto& s : subs) if (s.until > now) to.push_back (s);
    }
    for (const auto& s : to) sendTo (s.ip, s.port, m);
}

void FakeDesk::handle (const juce::OSCMessage& m, const juce::String& ip, int port)
{
    const auto path = m.getAddressPattern().toString();
    if (path == "/xinfo")
    {
        juce::OSCMessage reply ("/xinfo");
        reply.addString (address());
        reply.addString (name());
        reply.addString (model());
        reply.addString (deskKind == DeskKind::X32 ? "4.06" : "1.22");
        sendTo (ip, port, reply);
        return;
    }
    if (path == "/xremote")
    {
        const juce::ScopedLock sl (lock);
        const double until = juce::Time::getMillisecondCounterHiRes() + 10000.0;
        for (auto& s : subs) if (s.ip == ip && s.port == port) { s.until = until; return; }
        subs.push_back ({ ip, port, until });
        return;
    }
    if (path == "/unsubscribe")
    {
        const juce::ScopedLock sl (lock);
        subs.erase (std::remove_if (subs.begin(), subs.end(), [&] (const Sub& s) { return s.ip == ip && s.port == port; }), subs.end());
        return;
    }
    juce::var held;
    {
        const juce::ScopedLock sl (lock);
        const auto v = values.find (path);
        if (v == values.end()) return;   // (the desk doesn't answer what it doesn't have)
        if (! m.isEmpty()) v->second = keptAs (v->second, valueOf (m));   // a value: kept as the desk keeps it
        held = v->second;
    }
    if (m.isEmpty()) sendTo (ip, port, oscFor (path, held));
    else tellSubscribers (oscFor (path, held));
}

} // namespace sl::app
