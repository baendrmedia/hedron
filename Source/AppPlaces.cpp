// Part of the app's logic (AppLogic.h): output names, layouts and places, interfaces and ASIO.

#include "AppLogic.h"
#include "AudioOverview.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace sl::app
{

//==============================================================================
const OutputNames::Pair* OutputNames::pair (int channel) const
{
    const int i = channel / 2;
    return channel >= 0 && i < (int) pairs.size() ? &pairs[(size_t) i] : nullptr;
}

OutputNames::Pair& OutputNames::pairFor (int channel)
{
    const size_t i = (size_t) juce::jmax (0, channel) / 2;
    if (pairs.size() <= i) pairs.resize (i + 1);
    return pairs[i];
}

juce::var OutputNames::toVar() const
{
    juce::Array<juce::var> a;
    for (const auto& p : pairs)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", p.name);
        o->setProperty ("left", p.left);
        o->setProperty ("right", p.right);
        o->setProperty ("split", p.split);
        a.add (juce::var (o));
    }
    return a;
}

OutputNames OutputNames::fromVar (const juce::var& v)
{
    OutputNames n;
    if (auto* a = v.getArray())
        for (const auto& e : *a)
            n.pairs.push_back ({ e.getProperty ("name", {}).toString(), e.getProperty ("left", {}).toString(),
                                 e.getProperty ("right", {}).toString(), (bool) e.getProperty ("split", false) });
    return n;
}

juce::String plainOutputName (int channel, bool mono)
{
    return mono ? "Output " + juce::String (channel + 1)
                : "Outputs " + juce::String (channel + 1) + "/" + juce::String (channel + 2);
}

juce::String outputLabel (const OutputNames& names, int channel, bool mono)
{
    const auto* p = names.pair (channel);
    const bool leftSide = channel % 2 == 0;
    if (mono)
    {
        const auto number = " (" + juce::String (channel + 1) + ")";
        if (p != nullptr && p->split)
        {
            const auto n = (leftSide ? p->left : p->right).trim();
            return n.isEmpty() ? plainOutputName (channel, true) : n + number;
        }
        if (p != nullptr && p->name.trim().isNotEmpty())
            return p->name.trim() + (leftSide ? " left" : " right") + number;
        return plainOutputName (channel, true);
    }
    const auto numbers = " (" + juce::String (channel + 1) + "/" + juce::String (channel + 2) + ")";
    if (p != nullptr && leftSide)
    {
        if (! p->split && p->name.trim().isNotEmpty()) return p->name.trim() + numbers;
        if (p->split && p->left.trim().isNotEmpty() && p->right.trim().isNotEmpty())
            return p->left.trim() + " + " + p->right.trim() + numbers;
    }
    return plainOutputName (channel, false);
}

bool outputExists (const TrackOutput& o, int numChannels)
{
    return o.channel >= 0 && o.channel + (o.mono ? 1 : 2) <= numChannels;
}

juce::String outputLabel (const OutputNames& names, int numChannels, const TrackOutput& o)
{
    auto s = outputLabel (names, o.channel, o.mono);
    if (! outputExists (o, numChannels)) s << " (not on this interface)";
    return s;
}

juce::String routeLabel (const OutputNames& names, int numChannels, const std::vector<TrackOutput>& outs)
{
    if (outs.empty()) return "Off";
    juce::StringArray parts;
    for (const auto& o : outs) parts.addIfNotAlreadyThere (outputLabel (names, numChannels, o));
    return parts.joinIntoString (" + ");
}

std::vector<NamedOutput> outputChoices (const OutputNames& names, int numChannels)
{
    std::vector<NamedOutput> out, singles;
    for (int ch = 0; ch < numChannels; ch += 2)
    {
        const auto* p = names.pair (ch);
        const bool split = p != nullptr && p->split;
        if (ch + 1 >= numChannels)   // an odd output at the end
        {
            out.push_back ({ outputLabel (names, ch, true), ch, true, false });
            continue;
        }
        if (split)
        {
            out.push_back ({ outputLabel (names, ch, true), ch, true, false });
            out.push_back ({ outputLabel (names, ch + 1, true), ch + 1, true, false });
        }
        else
        {
            out.push_back ({ outputLabel (names, ch, false), ch, false, false });
            singles.push_back ({ outputLabel (names, ch, true), ch, true, true });
            singles.push_back ({ outputLabel (names, ch + 1, true), ch + 1, true, true });
        }
    }
    out.insert (out.end(), singles.begin(), singles.end());
    return out;
}

//==============================================================================
juce::var layoutsToVar (const std::vector<OutputLayout>& layouts)
{
    juce::Array<juce::var> a;
    for (const auto& l : layouts)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", l.name);
        auto* roles = new juce::DynamicObject();
        for (int r = 0; r < kRoles; ++r)
        {
            juce::Array<juce::var> outs;
            for (const auto& t : l.outputs[(size_t) r])
            {
                auto* e = new juce::DynamicObject();
                e->setProperty ("channel", t.channel);
                e->setProperty ("mono", t.mono);
                e->setProperty ("gain", (double) t.gain);
                outs.add (juce::var (e));
            }
            roles->setProperty (roleKey ((Role) r), outs);
        }
        o->setProperty ("roles", juce::var (roles));
        if (l.deviceName.isNotEmpty())
        {
            o->setProperty ("interface", l.deviceName);
            o->setProperty ("driver", l.deviceType);
        }
        if (! l.record.empty())
        {
            juce::Array<juce::var> ins;
            for (const auto& in : l.record)
            {
                auto* e = new juce::DynamicObject();
                e->setProperty ("input", in.channel);
                e->setProperty ("name", in.name);
                e->setProperty ("on", in.on);
                ins.add (juce::var (e));
            }
            o->setProperty ("record", ins);
        }
        if (l.drumInput.isNotEmpty()) o->setProperty ("drumInput", l.drumInput);
        if (! l.drumOutputs.empty())
        {
            juce::Array<juce::var> drums;
            for (const auto& d : l.drumOutputs)
            {
                juce::Array<juce::var> outs;
                for (const auto& t : d.outputs)
                {
                    auto* e = new juce::DynamicObject();
                    e->setProperty ("channel", t.channel);
                    e->setProperty ("mono", t.mono);
                    e->setProperty ("gain", (double) t.gain);
                    outs.add (juce::var (e));
                }
                auto* e = new juce::DynamicObject();
                e->setProperty ("drum", d.drum);
                e->setProperty ("outputs", outs);
                drums.add (juce::var (e));
            }
            o->setProperty ("drumOutputs", drums);
        }
        if (l.rig.isNotEmpty()) o->setProperty ("rig", l.rig);
        if (l.hasTrims) o->setProperty ("trims", trimsToVar (l.trims));
        if (l.lightLimit < 0.999f) o->setProperty ("lightLimit", l.lightLimit);
        if (l.mixer.isSet())
        {
            auto* m = new juce::DynamicObject();
            m->setProperty ("name", l.mixer.name);
            m->setProperty ("ip", l.mixer.ip);
            m->setProperty ("model", l.mixer.model);
            if (l.mixer.port > 0) m->setProperty ("port", l.mixer.port);
            juce::Array<juce::var> off;
            for (int b : l.mixer.notInEars) off.add (b);
            m->setProperty ("notInEars", off);
            o->setProperty ("mixer", juce::var (m));
        }
        a.add (juce::var (o));
    }
    return a;
}

std::vector<OutputLayout> layoutsFromVar (const juce::var& v)
{
    std::vector<OutputLayout> out;
    if (auto* a = v.getArray())
        for (const auto& e : *a)
        {
            OutputLayout l;
            l.name = e.getProperty ("name", {}).toString();
            l.deviceName = e.getProperty ("interface", {}).toString();
            l.deviceType = e.getProperty ("driver", {}).toString();
            if (auto* ins = e.getProperty ("record", {}).getArray())
                for (const auto& in : *ins)
                    l.record.push_back ({ juce::jlimit (0, 255, (int) in.getProperty ("input", 0)), in.getProperty ("name", {}).toString(), (bool) in.getProperty ("on", false) });
            l.drumInput = e.getProperty ("drumInput", {}).toString();
            if (auto* drums = e.getProperty ("drumOutputs", {}).getArray())
                for (const auto& d : *drums)
                {
                    DrumOutput where;
                    where.drum = d.getProperty ("drum", {}).toString();
                    if (auto* outs = d.getProperty ("outputs", {}).getArray())
                        for (const auto& t : *outs)
                            where.outputs.push_back ({ juce::jmax (0, (int) t.getProperty ("channel", 0)), (bool) t.getProperty ("mono", false),
                                                       (float) (double) t.getProperty ("gain", 1.0) });
                    if (where.drum.isNotEmpty()) l.drumOutputs.push_back (std::move (where));
                }
            l.rig = e.getProperty ("rig", {}).toString();
            if (e.hasProperty ("trims")) { l.trims = trimsFromVar (e.getProperty ("trims", {})); l.hasTrims = true; }
            l.lightLimit = juce::jlimit (0.1f, 1.0f, (float) (double) e.getProperty ("lightLimit", 1.0));
            if (const auto m = e.getProperty ("mixer", {}); m.isObject())
            {
                l.mixer.name = m.getProperty ("name", {}).toString();
                l.mixer.ip = m.getProperty ("ip", {}).toString();
                l.mixer.model = m.getProperty ("model", {}).toString();
                l.mixer.port = juce::jlimit (0, 65535, (int) m.getProperty ("port", 0));
                if (auto* off = m.getProperty ("notInEars", {}).getArray())
                    for (const auto& b : *off) l.mixer.notInEars.push_back ((int) b);
            }
            const auto roles = e.getProperty ("roles", {});
            for (int r = 0; r < kRoles; ++r)
                if (auto* outs = roles.getProperty (roleKey ((Role) r), {}).getArray())
                    for (const auto& t : *outs)
                        l.outputs[(size_t) r].push_back ({ juce::jmax (0, (int) t.getProperty ("channel", 0)), (bool) t.getProperty ("mono", false),
                                                           (float) (double) t.getProperty ("gain", 1.0) });
            // a place saved before there was an original song: it plays it only where everything goes to the same
            // outputs (the laptop); a rehearsal room or a concert sends it nowhere
            if (roles.getDynamicObject() != nullptr && ! roles.getDynamicObject()->hasProperty (roleKey (Role::Original)))
            {
                const auto& first = l.outputs[(size_t) Role::Song];
                bool same = ! first.empty();
                for (int r = 0; r < kRoles && same; ++r)
                {
                    if (r == (int) Role::Original) continue;
                    const auto& o = l.outputs[(size_t) r];
                    same = o.size() == first.size();
                    for (size_t i = 0; same && i < o.size(); ++i)
                        same = o[i].channel == first[i].channel && o[i].mono == first[i].mono;
                }
                if (same) l.outputs[(size_t) Role::Original] = first;
            }
            out.push_back (std::move (l));
        }
    return out;
}

int rigForPlace (const Show& show, const juce::String& placeRig, juce::String* missing)
{
    if (missing != nullptr) missing->clear();
    if (placeRig.isEmpty()) return 0;
    const int at = show.rigIndex (placeRig);
    if (at >= 0) return at;
    if (missing != nullptr) *missing = placeRig;
    return 0;
}

int bestLayoutFor (const std::vector<OutputLayout>& layouts, int numChannels)
{
    for (size_t i = 0; i < layouts.size(); ++i)
    {
        bool fits = true;
        for (const auto& role : layouts[i].outputs)
            for (const auto& o : role)
                fits = fits && outputExists (o, numChannels);
        if (fits) return (int) i;
    }
    return layouts.empty() ? -1 : (int) layouts.size() - 1;
}

int startLayout (const std::vector<OutputLayout>& layouts, int numChannels)
{
    for (size_t i = 0; i < layouts.size(); ++i)
        if (layouts[i].name.startsWithIgnoreCase ("Laptop")) return (int) i;
    for (size_t i = 0; i < layouts.size(); ++i)
    {
        bool all = true;
        for (const auto& role : layouts[i].outputs)
            all = all && role.size() == 1 && role[0].channel == 0 && ! role[0].mono;
        if (all) return (int) i;
    }
    return bestLayoutFor (layouts, numChannels);
}

int outputsNeeded (const OutputLayout& l)
{
    int n = 0;
    for (const auto& role : l.outputs)
        for (const auto& o : role) n = juce::jmax (n, o.channel + (o.mono ? 1 : 2));
    return n;
}

int suggestedLayout (const std::vector<OutputLayout>& layouts, const juce::String& deviceName, int numChannels)
{
    const auto name = deviceName.toUpperCase();
    const bool mixer = name.contains ("X32") || name.contains ("X-USB") || name.contains ("XR18") || name.contains ("X18");
    if (! mixer || numChannels < 6) return -1;
    const bool small = name.contains ("X18") || name.contains ("XR18");
    int found = -1;
    for (size_t i = 0; i < layouts.size(); ++i)
    {
        const auto n = layouts[i].name.toUpperCase();
        if (outputsNeeded (layouts[i]) > numChannels) continue;
        if (small && n.contains ("X18")) return (int) i;               // a layout made for that mixer
        if (found < 0 && (n.contains ("X32") || n.contains ("REHEARSAL"))) found = (int) i;
    }
    return found;
}

juce::String layoutInWords (const OutputLayout& l, const OutputNames& names)
{
    juce::StringArray routes, roles;
    for (int r = 0; r < kRoles; ++r)
    {
        if (l.outputs[(size_t) r].empty()) continue;
        const auto route = routeLabel (names, 1000, l.outputs[(size_t) r]);
        const int at = routes.indexOf (route);
        if (at < 0) { routes.add (route); roles.add (roleName ((Role) r)); }
        else roles.set (at, roles[at] + ", " + roleName ((Role) r));
    }
    juce::StringArray parts;
    for (int i = 0; i < routes.size(); ++i) parts.add (roles[i] + ": " + routes[i] + ".");
    // everything in one place reads better as that
    if (routes.size() == 1 && roles[0].containsChar (',')) return "Everything: " + routes[0] + ".";
    return parts.joinIntoString ("  ");
}

juce::String layoutSummary (const OutputLayout& l, const OutputNames& names, int numChannels)
{
    juce::StringArray lines;
    for (int r = 0; r < kRoles; ++r)
        lines.add (juce::String (roleName ((Role) r)) + ": " + routeLabel (names, numChannels, l.outputs[(size_t) r]));
    return lines.joinIntoString ("\n");
}

juce::String layoutLine (const OutputLayout& l, const OutputNames& names, int numChannels, bool withOther)
{
    juce::StringArray routes, roles;
    for (Role r : { Role::Click, Role::Cues, Role::Song, Role::Samples, Role::Original, Role::Other })
    {
        const auto& outs = l.outputs[(size_t) r];
        if (outs.empty() || (r == Role::Other && ! withOther)) continue;
        const auto route = routeLabel (names, numChannels, outs);
        const int at = routes.indexOf (route);
        if (at < 0) { routes.add (route); roles.add (roleWord (r)); }
        else roles.set (at, roles[at] + " + " + roleWord (r));
    }
    juce::StringArray parts;
    for (int i = 0; i < routes.size(); ++i) parts.add (roles[i] + " > " + routes[i]);
    if (routes.size() == 1 && roles[0].contains ("+")) return "everything > " + routes[0];
    return parts.joinIntoString ("    ");
}

int placeForInterface (const std::vector<OutputLayout>& layouts, const juce::String& deviceName)
{
    if (deviceName.isEmpty()) return -1;
    for (size_t i = 0; i < layouts.size(); ++i)
        if (layouts[i].deviceName == deviceName) return (int) i;
    return -1;
}

juce::StringArray newInterfaces (const juce::StringArray& before, const juce::StringArray& now, const juce::String& inUse, const juce::String& chosen)
{
    juce::StringArray fresh;
    for (const auto& d : now)
    {
        const auto name = d.fromFirstOccurrenceOf ("|", false, false);
        if (before.contains (d) || name.isEmpty() || name == inUse || name == chosen) continue;
        // (the same box under two drivers, Windows' ASIO and WASAPI lists: once is enough)
        bool listed = false;
        for (const auto& f : fresh) listed = listed || f.fromFirstOccurrenceOf ("|", false, false) == name;
        if (! listed) fresh.add (d);
    }
    return fresh;
}

//==============================================================================
bool isAsioType (const juce::String& driver) { return driver.containsIgnoreCase ("ASIO"); }

namespace
{
/** A name's words, lower case: letters and digits; "X-USB", "X-LIVE", "X-AIR" stay one word ("xusb"...). */
juce::StringArray boxWords (const juce::String& name)
{
    auto text = name.toLowerCase();
    for (const char* joined : { "x-usb", "x-live", "x-air", "x-touch" })
        text = text.replace (joined, juce::String (joined).removeCharacters ("-"));
    juce::String clean;
    for (auto c : text) clean << (juce::CharacterFunctions::isLetterOrDigit (c) ? c : (juce::juce_wchar) ' ');
    juce::StringArray words;
    words.addTokens (clean, " ", {});
    words.removeEmptyStrings();
    return words;
}

/** 1: a Behringer X32 (its X-USB or X-LIVE card), 2: an X-Air mixer, 0: neither. */
int behringerFamily (const juce::StringArray& words)
{
    for (const auto& w : words)
    {
        if (w == "x32" || w == "xusb" || w == "xlive" || w.startsWith ("x32")) return 1;
        if (w == "x18" || w == "xr18" || w == "xr16" || w == "xr12" || w == "xair") return 2;
    }
    return 0;
}

/** Words that say which box it is: not the ones every driver or endpoint has, not numbers, not very short ones. */
juce::StringArray tellingWords (const juce::StringArray& words)
{
    static const juce::StringArray common { "usb", "audio", "asio", "driver", "device", "speakers", "speaker", "lautsprecher", "headphones",
                                            "kopfhorer", "kopfhoerer", "output", "outputs", "out", "input", "in", "line", "analog", "analogue",
                                            "digital", "playback", "wdm", "interface", "high", "definition", "sound", "card", "the", "and",
                                            "multichannel", "stereo", "main", "left", "right", "spdif", "optical", "primary", "default",
                                            "microphone", "mic", "monitor", "system", "windows", "wasapi", "directsound", "class", "generic",
                                            "low", "latency", "series", "pro", "gen", "2nd", "3rd", "4th", "mk2", "mkii" };
    juce::StringArray telling;
    for (const auto& w : words)
        if (w.length() >= 3 && ! common.contains (w) && ! w.containsOnly ("0123456789"))
            telling.addIfNotAlreadyThere (w);
    return telling;
}

/** Drivers that stand for whatever sound card is there: their name says nothing about a box. */
bool anyCardDriver (const juce::StringArray& words)
{
    for (const auto& w : words)
        if (w.startsWith ("asio4all") || w == "flexasio" || w == "realtek" || w == "rearoute" || w == "voicemeeter" || w == "asio2wasapi"
            || w == "jackrouter" || w == "wasapi")
            return true;
    return words.contains ("generic") && words.contains ("low") && words.contains ("latency");
}
}

bool asioBoxHasName (const juce::String& asioDriver)
{
    const auto words = boxWords (asioDriver);
    if (anyCardDriver (words)) return false;
    return behringerFamily (words) != 0 || ! tellingWords (words).isEmpty();
}

bool sameBox (const juce::String& asioDriver, const juce::String& endpoint)
{
    const auto a = boxWords (asioDriver), e = boxWords (endpoint);
    if (anyCardDriver (a)) return false;
    const int fa = behringerFamily (a), fe = behringerFamily (e);
    if (fa != 0 || fe != 0)
    {
        if (fa != 0 && fe != 0) return fa == fe;
        // Behringer's one driver for all its boxes ("BEHRINGER USB AUDIO") and an X32's or X-Air's endpoint
        if (fa == 0 && a.contains ("behringer")) return true;
        if (fe == 0 && e.contains ("behringer") && fa != 0) return true;
    }
    const auto ta = tellingWords (a), te = tellingWords (e);
    for (const auto& w : ta)
        if (te.contains (w)) return true;
    return false;
}

juce::String asioDriverFor (const juce::String& endpoint, const juce::StringArray& all)
{
    for (const auto& id : all)
    {
        const auto driver = id.upToFirstOccurrenceOf ("|", false, false), name = id.fromFirstOccurrenceOf ("|", false, false);
        if (isAsioType (driver) && sameBox (name, endpoint)) return name;
    }
    return {};
}

bool interfaceConnected (const juce::StringArray& all, const juce::String& driver, const juce::String& name)
{
    if (name.isEmpty()) return false;
    bool listed = false;
    for (const auto& id : all)
    {
        const auto d = id.upToFirstOccurrenceOf ("|", false, false);
        if (id.fromFirstOccurrenceOf ("|", false, false) != name || (driver.isNotEmpty() && d != driver)) continue;
        if (! isAsioType (d)) return true;
        listed = true;
    }
    if (! listed) return false;
    if (! asioBoxHasName (name)) return true;   // nothing to go by: as before, it is tried
    for (const auto& id : all)
        if (! isAsioType (id.upToFirstOccurrenceOf ("|", false, false)) && sameBox (name, id.fromFirstOccurrenceOf ("|", false, false)))
            return true;
    return false;
}

juce::String offerIdFor (const juce::String& arrived, const juce::StringArray& all)
{
    const auto driver = arrived.upToFirstOccurrenceOf ("|", false, false), name = arrived.fromFirstOccurrenceOf ("|", false, false);
    if (isAsioType (driver)) return arrived;
    for (const auto& id : all)
    {
        const auto d = id.upToFirstOccurrenceOf ("|", false, false), n = id.fromFirstOccurrenceOf ("|", false, false);
        if (isAsioType (d) && sameBox (n, name)) return id;
    }
    return arrived;
}

bool worthOffering (const juce::String& name, int numOutputs, const juce::StringArray& midiDevicesInUse)
{
    if (name.isEmpty()) return false;
    if (numOutputs >= 0 && numOutputs < 2) return false;
    const auto words = boxWords (name);
    if (words.contains ("helix") || words.contains ("hx") || name.containsIgnoreCase ("helix")) return false;
    // (Windows numbers a second unit of the same kind: "2- HX Stomp")
    auto plain = [] (const juce::String& n)
    {
        auto t = n.trim().toLowerCase();
        const int dash = t.indexOf ("- ");
        if (dash > 0 && dash <= 2 && t.substring (0, dash).containsOnly ("0123456789")) t = t.substring (dash + 2).trim();
        return t;
    };
    const auto mine = plain (name);
    for (const auto& device : midiDevicesInUse)
    {
        const auto theirs = plain (device);
        if (theirs.isEmpty()) continue;
        if (theirs == mine || theirs.contains (mine) || mine.contains (theirs)) return false;
    }
    return true;
}

juce::StringArray midiDevicesOf (const ShowSet& set)
{
    juce::StringArray devices;
    for (const auto& t : set.tracks)
        if (t.kind == SetTrack::Kind::Midi && t.midiDevice.isNotEmpty()) devices.addIfNotAlreadyThere (t.midiDevice);
    return devices;
}

PlaceSwitch placeSwitch (const juce::String& placeInterface, const juce::String& openInterface, bool placeInterfaceConnected, bool playing)
{
    if (placeInterface.isEmpty() || placeInterface == openInterface) return PlaceSwitch::RoutingOnly;
    if (! placeInterfaceConnected) return PlaceSwitch::Away;
    return playing ? PlaceSwitch::Ask : PlaceSwitch::OpenNow;
}

juce::String placeAwayLine (const juce::String& placeInterface, const juce::String& openInterface)
{
    if (placeInterface.isEmpty() || placeInterface == openInterface) return {};
    return "\"" + placeInterface + "\" isn't connected: "
         + (openInterface.isNotEmpty() ? "playing on \"" + openInterface + "\" for now; " : juce::String ("no sound for now; "))
         + "Hedron switches when it's plugged in";
}

} // namespace sl::app
