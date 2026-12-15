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

//==============================================================================
Role guessRole (const juce::String& name, bool* sure)
{
    const auto n = name.toLowerCase();
    auto has = [&n] (std::initializer_list<const char*> words)
    {
        for (auto* w : words) if (n.contains (w)) return true;
        return false;
    };
    if (sure != nullptr) *sure = true;
    if (has ({ "click", "klick", "metronom" })) return Role::Click;
    if (has ({ "guide", "cue", "count", "ansage", "beep" })) return Role::Cues;
    if (has ({ "sample", "sfx", "fx", "speech", "bell", "atmo", "effect" })) return Role::Samples;
    if (has ({ "original", "reference", "referenz", "mixdown", "master", "album" })) return Role::Original;
    if (sure != nullptr) *sure = has ({ "backing", "playback", "stem" });
    return Role::Song;
}

void guessRoles (std::vector<NewFile>& files, std::vector<bool>& unsure)
{
    unsure.assign (files.size(), false);
    int fallbacks = 0;
    for (size_t i = 0; i < files.size(); ++i)
    {
        bool sure = true;
        const auto role = guessRole (files[i].file.getFileNameWithoutExtension(), &sure);
        if (! files[i].roleGiven) files[i].role = role;
        unsure[i] = ! sure && ! files[i].roleGiven;
        if (unsure[i]) ++fallbacks;
    }
    // one file without a telling name among clicks and guides: that's the backing track
    if (fallbacks == 1) unsure.assign (files.size(), false);
}

juce::String trackKindLabel (const SetTrack& t)
{
    if (t.kind == SetTrack::Kind::Midi) return "MIDI";
    if (t.kind == SetTrack::Kind::Hedron) return "Lights";
    return roleName (t.role);
}

std::vector<TrackOutput> trackOutputs (const ShowSet& set, const SetTrack& t, const OutputLayout& layout)
{
    if (t.kind != SetTrack::Kind::Audio) return {};
    if (! t.ownOutputs) return layout.outputs[(size_t) t.role];
    auto outs = t.outputs;
    if (t.toMaster) outs.insert (outs.begin(), set.masterOutputs.begin(), set.masterOutputs.end());
    return outs;
}

std::vector<SongInfo> songsOf (const ShowSet& set)
{
    std::vector<SongInfo> songs;
    for (size_t i = 0; i < set.markers.size(); ++i)
        if (const auto& m = set.markers[i]; m.region)
            songs.push_back ({ (int) i, m.name.isEmpty() ? "Song " + juce::String (m.number) : m.name, m.time, juce::jmax (m.time, m.end) });
    std::stable_sort (songs.begin(), songs.end(), [] (const SongInfo& a, const SongInfo& b) { return a.start < b.start; });
    return songs;
}

int songAt (const std::vector<SongInfo>& songs, double seconds)
{
    // (kSongStartSnap: after a jump the play head is on a sample, which can be a hair before the region's start)
    int at = -1;
    for (size_t i = 0; i < songs.size(); ++i)
        if (songs[i].start <= seconds + kSongStartSnap) at = (int) i;
    return at;
}

bool notTonight (const ShowSet& set, const SongInfo& song)
{
    if (! juce::isPositiveAndBelow (song.marker, (int) set.markers.size())) return false;
    const auto* o = set.findOptions (set.markers[(size_t) song.marker].number);
    return o != nullptr && o->notTonight;
}

std::vector<bool> songsLeftOut (const ShowSet& set)
{
    std::vector<bool> out;
    for (const auto& sg : songsOf (set)) out.push_back (notTonight (set, sg));
    return out;
}

int songTonight (const ShowSet& set, const std::vector<SongInfo>& songs, int from, int step)
{
    for (int i = from; juce::isPositiveAndBelow (i, (int) songs.size()); i += step < 0 ? -1 : 1)
        if (! notTonight (set, songs[(size_t) i])) return i;
    return -1;
}

juce::String setTotalText (const ShowSet& set, const std::vector<SongInfo>& songs)
{
    int played = 0;
    double total = 0.0;
    for (const auto& sg : songs)
        if (! notTonight (set, sg)) { ++played; total += sg.end - sg.start; }
    const int out = (int) songs.size() - played;
    auto text = juce::String (played) + (played == 1 ? " song" : " songs") + (out > 0 ? " tonight" : "") + ", " + timeText (total);
    if (out > 0) text << "  (" << out << " left out)";
    return text;
}

int songOwning (const std::vector<SongInfo>& songs, double seconds)
{
    int at = -1;
    for (size_t i = 0; i < songs.size(); ++i)
        if (songs[i].start <= seconds + kSongStartSnap) at = (int) i;
    return at;
}

namespace
{
/** The song a spoken cue goes with: the one it starts in, or the next one when it opens that (ShowSet::cueOpens) or
    most of it sounds there. */
/** How a song starts, as a tempo point for its new place (`delta` seconds later): its tempo, its first bar line with
    that bar's signature (barPhase), and whether its tempo glides on (as the old map's point in force there did). */
TempoPoint songHeadPoint (const TempoMap& old, double was, double delta)
{
    constexpr double eps = 1.0e-6;
    const auto& pts = old.points();
    // how the song starts: its tempo, and its first bar line with that bar's signature
    TempoPoint head;
    head.time = was + delta;
    head.bpm = old.bpmAt (was + eps);   // (a tempo marker a hair after the region's start is the song's own)
    old.timeSigAt (was + eps, head.num, head.den);
    head.barPhase = 0.0;
    const double qnAtStart = old.timeToQN (was);
    for (double span : { 30.0, 300.0 })
    {
        const auto grid = old.grid (was - eps, was + span);
        const auto bar = std::find_if (grid.begin(), grid.end(), [] (const GridLine& l) { return l.beat == 0; });
        if (bar == grid.end()) continue;
        int beats = 0;
        for (auto l = bar; l != grid.end() && l->bar == bar->bar; ++l) ++beats;
        const auto after = std::find_if (bar + 1, grid.end(), [] (const GridLine& l) { return l.beat == 0; });
        if (after == grid.end() && span < 100.0) continue;   // the bar isn't whole in this window: look further
        head.barPhase = std::max (0.0, bar->qn - qnAtStart);
        if (bar->beatQN > 0.0) { head.num = juce::jmax (1, beats); head.den = juce::jmax (1, juce::roundToInt (4.0 / bar->beatQN)); }
        break;
    }
    const TempoPoint* inForce = nullptr;   // the old point that says the tempo at the song's start
    for (const auto& p : pts) if (p.time <= was + eps) inForce = &p;
    const TempoPoint* following = inForce != nullptr && inForce + 1 < pts.data() + pts.size() ? inForce + 1 : nullptr;
    head.linear = inForce != nullptr && inForce->linear && following != nullptr;
    return head;
}

int cueSong (const std::vector<SongInfo>& songs, double start, double length)
{
    const int k = songOwning (songs, start);
    if (const int mid = songOwning (songs, start + 0.5 * length); mid != k) return mid;
    if (k + 1 < (int) songs.size() && ShowSet::cueOpens (start, length, songs[(size_t) k + 1].start)) return k + 1;
    return k;
}
}

juce::StringArray soundsLeftBehind (const ShowSet& before, const SongMove& move)
{
    juce::StringArray out;
    const auto songs = songsOf (before);
    const int n = (int) songs.size();
    if (! move.moved || (int) move.order.size() != n) return out;
    std::vector<int> placeNow ((size_t) n, 0);
    for (int p = 0; p < n; ++p) placeNow[(size_t) move.order[(size_t) p]] = p;
    auto check = [&] (const juce::String& track, const juce::String& name, double start, double end)
    {
        const int k = songOwning (songs, start);
        if (k < 0 || k + 1 >= n || end <= songs[(size_t) k + 1].start + 1.0) return;   // (a second of ringing out isn't worth a word)
        const int p = placeNow[(size_t) k];
        if (p + 1 < n && move.order[(size_t) p + 1] == k + 1) return;                  // still followed by the same song
        out.add ("\"" + (name.isNotEmpty() ? name : juce::String ("(no name)")) + "\" on " + track + ": starts in \"" + songs[(size_t) k].name
                 + "\" and runs " + juce::String (end - songs[(size_t) k + 1].start, 1) + " s into \"" + songs[(size_t) k + 1].name + "\"");
    };
    for (const auto& t : before.tracks)
    {
        for (const auto& c : t.clips)
            if (! c.muted && ! (t.role == Role::Cues && cueSong (songs, c.position, c.length) != songOwning (songs, c.position)))   // (a cue that opens the next song goes with it)
                check (t.name, c.name.isNotEmpty() ? c.name : juce::File (c.file).getFileName(), c.position, c.position + c.length);
        for (const auto& it : t.midiItems)
        {
            // an item is as long as its last event: an empty tail doesn't count
            double last = it.start;
            for (const auto& note : it.notes) last = std::max (last, note.start);
            for (const auto& cc : it.ccs) last = std::max (last, cc.time);
            check (t.name, it.name, it.start, std::min (it.end, last));
        }
    }
    return out;
}

SongMove SongMove::inverse() const
{
    SongMove back;
    back.moved = moved;
    back.order.resize (order.size());
    back.shift.resize (shift.size());
    for (size_t p = 0; p < order.size(); ++p)
    {
        back.order[(size_t) order[p]] = (int) p;     // the song now at p goes back to where it was
        back.shift[p] = -shift[(size_t) order[p]];   // (counted by its place before the way back: p)
    }
    return back;
}

SongMove moveSong (ShowSet& set, int from, int to)
{
    SongMove move;
    const auto songs = songsOf (set);
    const int n = (int) songs.size();
    if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to) return move;

    constexpr double eps = 1.0e-6;
    const double inf = std::numeric_limits<double>::infinity();
    auto ownerOf = [&songs] (double t) { return songOwning (songs, t); };

    // What moves is a song with everything up to the next song: its region and the pause after it. The last song has
    // no next one: it goes as far as its region or its last sound or event.
    std::vector<double> block ((size_t) n, 0.0);
    {
        double lastEnd = songs[(size_t) n - 1].end;
        for (const auto& t : set.tracks)
        {
            for (const auto& c : t.clips) if (ownerOf (c.position) == n - 1) lastEnd = std::max (lastEnd, c.position + c.length);
            for (const auto& it : t.midiItems) if (ownerOf (it.start) == n - 1) lastEnd = std::max (lastEnd, it.end);
        }
        for (int k = 0; k < n; ++k)
            block[(size_t) k] = std::max (0.001, (k + 1 < n ? songs[(size_t) k + 1].start : lastEnd) - songs[(size_t) k].start);
    }

    {
        std::vector<int> o;
        for (int i = 0; i < n; ++i) if (i != from) o.push_back (i);
        o.insert (o.begin() + to, from);
        move.order = o;
    }
    std::vector<double> starts ((size_t) n);
    starts[0] = songs[0].start;
    for (int p = 1; p < n; ++p) starts[(size_t) p] = starts[(size_t) p - 1] + block[(size_t) move.order[(size_t) p - 1]];
    move.shift.assign ((size_t) n, 0.0);
    for (int p = 0; p < n; ++p) move.shift[(size_t) move.order[(size_t) p]] = starts[(size_t) p] - songs[(size_t) move.order[(size_t) p]].start;

    // the tempo map: as it was up to the first place that changed; from there each song brings its own
    {
        const TempoMap old = set.tempo;
        const auto& pts = old.points();
        const int first = std::min (from, to);
        std::vector<TempoPoint> out;
        for (const auto& p : pts) if (p.time < songs[(size_t) first].start - eps) out.push_back (p);
        if (! out.empty() && out.back().linear)
        {
            // a gradual change running into the first song that moves: it stops there, at the tempo it had reached
            TempoPoint stop;
            stop.time = songs[(size_t) first].start - eps;
            stop.bpm = old.bpmAt (stop.time);
            if (stop.time > out.back().time + eps) out.push_back (stop);
            else out.back().linear = false;
        }

        for (int place = first; place < n; ++place)
        {
            const int k = move.order[(size_t) place];
            const double was = songs[(size_t) k].start, delta = move.shift[(size_t) k];
            const double oldEnd = k + 1 < n ? songs[(size_t) k + 1].start : inf;       // where its part of the map ended
            const double newEnd = place + 1 < n ? starts[(size_t) place + 1] : inf;   // where the next song starts now
            const double keepUntil = std::min (oldEnd, newEnd - delta);              // (in the old map's time)

            TempoPoint head = songHeadPoint (old, was, delta);
            out.push_back (head);

            // its own tempo and signature changes, as far as the song goes in its new place
            for (const auto& p : pts)
                if (p.time > was + eps && p.time < keepUntil - eps)
                {
                    auto moved = p;
                    moved.time += delta;
                    out.push_back (moved);
                }
            // a gradual change that ran on past the song ends where the song's part of the map ends, at the tempo
            // it had reached there (else it would glide on to the next song's tempo)
            if (out.back().linear && keepUntil < inf)
            {
                TempoPoint stop;
                stop.time = keepUntil + delta - eps;
                stop.bpm = old.bpmAt (keepUntil - eps);
                if (stop.time > out.back().time + eps) out.push_back (stop);
                else out.back().linear = false;
            }
        }
        set.tempo.set (std::move (out));
    }

    // everything that starts in a song goes with it
    auto shiftOf = [&] (double t) { const int k = ownerOf (t); return k >= 0 ? move.shift[(size_t) k] : 0.0; };
    for (auto& t : set.tracks)
    {
        for (auto& c : t.clips)
        {
            // a spoken cue that starts at the end of a song and runs into the next one announces the next one: it
            // goes with the song it opens (the same rule as where a song begins, ShowSet::songEntry)
            const int owner = t.role == Role::Cues ? cueSong (songs, c.position, c.length) : ownerOf (c.position);
            c.position += owner >= 0 ? move.shift[(size_t) owner] : 0.0;
            if (c.position < 0.0)
            {
                // it started a hair before its song, and the song is the set's first now: nothing lies before 0
                c.offset += -c.position * c.rate;
                c.length = std::max (0.0, c.length + c.position);
                c.position = 0.0;
            }
        }
        for (auto& it : t.midiItems)
        {
            const double d = shiftOf (it.start);
            if (d == 0.0) continue;
            it.start = std::max (0.0, it.start + d);
            it.end = std::max (it.start, it.end + d);
            for (auto& note : it.notes) { note.start = std::max (0.0, note.start + d); note.end = std::max (note.start, note.end + d); }
            for (auto& cc : it.ccs) cc.time = std::max (0.0, cc.time + d);
        }
        std::stable_sort (t.clips.begin(), t.clips.end(), [] (const AudioClip& a, const AudioClip& b) { return a.position < b.position; });
        std::stable_sort (t.midiItems.begin(), t.midiItems.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
    }
    std::vector<int> numbers;
    for (const auto& sg : songs) numbers.push_back (set.markers[(size_t) sg.marker].number);
    std::vector<bool> isSong (set.markers.size(), false);
    for (const auto& sg : songs) isSong[(size_t) sg.marker] = true;
    for (size_t i = 0; i < set.markers.size(); ++i)
    {
        if (isSong[i]) continue;
        auto& m = set.markers[i];
        const double d = shiftOf (m.time);
        m.time = std::max (0.0, m.time + d);
        m.end = std::max (0.0, m.end + d);
    }
    for (auto& c : set.countIns) c.time = std::max (0.0, c.time + shiftOf (c.time));
    std::stable_sort (set.countIns.begin(), set.countIns.end(), [] (const CountIn& a, const CountIn& b) { return a.time < b.time; });
    for (auto& w : set.spokenWords) w.time = std::max (0.0, w.time + shiftOf (w.time));
    std::stable_sort (set.spokenWords.begin(), set.spokenWords.end(), [] (const SpokenWord& a, const SpokenWord& b) { return a.time < b.time; });
    for (int p = 0; p < n; ++p)
    {
        const int k = move.order[(size_t) p];
        auto& m = set.markers[(size_t) songs[(size_t) k].marker];
        m.time += move.shift[(size_t) k];
        m.end += move.shift[(size_t) k];
        m.number = numbers[(size_t) p];   // the numbers stay with the places
    }
    // a song's own options (wait or go on, count-in) go with the song, not the place: renumber them the same way
    {
        std::vector<std::pair<int, int>> renumber;   // old number, new number
        for (int p = 0; p < n; ++p) renumber.push_back ({ numbers[(size_t) move.order[(size_t) p]], numbers[(size_t) p] });
        for (auto& o : set.songOptions)
            for (const auto& [from, to] : renumber)
                if (o.region == from) { o.region = to; break; }
    }
    move.moved = true;
    return move;
}

std::vector<int> moveShowSongs (std::vector<Song>& songs, const std::vector<int>& regionNumbers, const SongMove& move)
{
    const size_t n = move.order.size();
    if (! move.moved || regionNumbers.size() != n) return {};
    // each place's song in the setlist, by its region's number; -1: the setlist has none for that region (it was
    // taken out on the Show tab). Two songs for one region: which is meant isn't ours to say
    std::vector<int> slot (n, -1);
    std::vector<int> places;   // the setlist's entries these songs sit in, in the set's order
    for (size_t p = 0; p < n; ++p)
    {
        for (size_t i = 0; i < songs.size(); ++i)
            if (songs[i].region == regionNumbers[p])
            {
                if (slot[p] >= 0) return {};
                slot[p] = (int) i;
            }
        if (slot[p] >= 0) places.push_back (slot[p]);
    }
    if (places.empty()) return {};
    std::vector<int> map (songs.size());
    for (size_t i = 0; i < songs.size(); ++i) map[i] = (int) i;
    const auto before = songs;
    size_t next = 0;
    for (size_t p = 0; p < n; ++p)
    {
        const int was = move.order[p];
        if (slot[(size_t) was] < 0) continue;   // the region that comes here has no song in the setlist
        const int to = places[next++];          // the songs that are there take those entries in the new order
        auto song = before[(size_t) slot[(size_t) was]];
        song.region = regionNumbers[p];
        for (auto& part : song.parts)
            if (part.seconds >= 0.0 && move.shift[(size_t) was] != 0.0) part.seconds = std::max (0.0, part.seconds + move.shift[(size_t) was]);
        songs[(size_t) to] = std::move (song);
        map[(size_t) slot[(size_t) was]] = to;
    }
    return map;
}

void remapSongSelects (ShowSet& set, int songCC, const std::vector<int>& newIndexByOld, bool programs)
{
    if (newIndexByOld.empty()) return;
    for (auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Hedron) continue;
        for (auto& item : t.midiItems)
            for (auto& cc : item.ccs)
            {
                if (songCC >= 0 && cc.status == 0xB0 && cc.number == songCC && juce::isPositiveAndBelow (cc.value, (int) newIndexByOld.size()))
                    cc.value = newIndexByOld[(size_t) cc.value];
                else if (programs && cc.status == 0xC0 && juce::isPositiveAndBelow (cc.number, (int) newIndexByOld.size()))
                    cc.number = newIndexByOld[(size_t) cc.number];
            }
    }
}

namespace
{
constexpr double kPutGap = 4.0;   // seconds of quiet between the set's last sound and a song put at its end

/** The song at place `song` moved to the end of the set, with the show's setlist following (as the Set tab's move
    does). Returns the songs as they are then. */
std::vector<SongInfo> toTheEnd (ShowSet& set, Show& show, int song)
{
    auto songs = songsOf (set);
    const int n = (int) songs.size();
    if (! juce::isPositiveAndBelow (song, n) || song == n - 1) return songs;
    std::vector<int> numbers;
    for (const auto& sg : songs) numbers.push_back (set.markers[(size_t) sg.marker].number);
    const auto move = moveSong (set, song, n - 1);
    const auto map = moveShowSongs (show.songs, numbers, move);
    remapSongSelects (set, show.midiIn.songCC, map, show.midiIn.notesSelectParts);
    return songsOf (set);
}

/** What belongs to the last song of a set (everything from its start on, and a spoken cue that opens it). */
struct LastSong
{
    const std::vector<SongInfo>& songs;
    int last;
    bool clip (const SetTrack& t, const AudioClip& c) const
    {
        return (t.role == Role::Cues ? cueSong (songs, c.position, c.length) : songOwning (songs, c.position)) == last;
    }
    bool at (double t) const { return songOwning (songs, t) == last; }
};

/** The index in the show's setlist of the song for a region number, -1 if none. */
int showSongFor (const Show& show, int region)
{
    for (size_t i = 0; i < show.songs.size(); ++i) if (show.songs[i].region == region) return (int) i;
    return -1;
}

/** Hedron's track says which song its part changes belong to: all of an item's say this one (see remapSongSelects). */
void setSongSelects (TimelineItem& item, const MidiInSettings& midiIn, int value)
{
    for (auto& cc : item.ccs)
    {
        if (midiIn.songCC >= 0 && cc.status == 0xB0 && cc.number == midiIn.songCC) cc.value = value;
        else if (midiIn.notesSelectParts && cc.status == 0xC0) cc.number = value;
    }
}
}

ShowSet songAlone (const ShowSet& from, const Show& fromShow, int song)
{
    ShowSet out;
    out.file = from.file;
    out.tracks.clear();
    auto set = from;
    Show show = fromShow;
    followRegions (show.songs, set.markers);
    const auto songs = toTheEnd (set, show, song);
    const int n = (int) songs.size(), last = n - 1;
    if (! juce::isPositiveAndBelow (song, n)) return out;
    const LastSong owns { songs, last };
    const auto& region = set.markers[(size_t) songs[(size_t) last].marker];
    const double start = region.time;

    // where the song's things begin: at its region, or earlier (a spoken cue that opens it)
    double first = start;
    for (const auto& t : set.tracks)
    {
        for (const auto& c : t.clips) if (owns.clip (t, c)) first = std::min (first, c.position);
        for (const auto& it : t.midiItems) if (owns.at (it.start)) first = std::min (first, it.start);
    }
    first = std::max (0.0, first);
    const double d = -first;

    // the tracks with something in it, and Hedron's
    for (const auto& t : set.tracks)
    {
        auto copy = t;
        copy.clips.clear();
        copy.midiItems.clear();
        for (auto c : t.clips)
            if (owns.clip (t, c)) { c.position += d; copy.clips.push_back (c); }
        for (auto it : t.midiItems)
            if (owns.at (it.start))
            {
                it.start += d; it.end += d;
                for (auto& note : it.notes) { note.start += d; note.end += d; }
                for (auto& cc : it.ccs) cc.time += d;
                if (t.kind == SetTrack::Kind::Hedron) setSongSelects (it, show.midiIn, 0);
                copy.midiItems.push_back (it);
            }
        if (! copy.clips.empty() || ! copy.midiItems.empty() || t.kind == SetTrack::Kind::Hedron) out.tracks.push_back (std::move (copy));
    }
    if (out.hedronTrack() < 0) out.tracks.insert (out.tracks.begin(), emptySet().tracks.front());

    // its region (number 1) and the markers in it
    {
        auto r = region;
        r.time += d; r.end += d; r.number = 1;
        out.markers.push_back (r);
        int number = 1;
        for (const auto& m : set.markers)
            if (! m.region && owns.at (m.time))
            {
                auto copy = m;
                copy.time += d; copy.end += d; copy.number = number++;
                out.markers.push_back (copy);
            }
    }

    // its tempo: how it starts (its bars from its region on), and its own changes
    {
        const auto head = songHeadPoint (set.tempo, start, d);
        std::vector<TempoPoint> pts;
        if (head.time > 1.0e-9)
        {
            TempoPoint lead = head;   // (before the region: the song's tempo, counted from 0)
            lead.time = 0.0; lead.barPhase = -1.0; lead.linear = false;
            pts.push_back (lead);
        }
        pts.push_back (head);
        for (const auto& p : set.tempo.points())
            if (p.time > start + 1.0e-6) { auto q = p; q.time += d; pts.push_back (q); }
        out.tempo.set (std::move (pts));
    }

    for (auto c : set.countIns) if (owns.at (c.time)) { c.time += d; out.countIns.push_back (c); }
    for (auto w : set.spokenWords) if (owns.at (w.time)) { w.time += d; out.spokenWords.push_back (w); }
    if (const auto* o = set.findOptions (region.number)) { auto copy = *o; copy.region = 1; out.songOptions.push_back (copy); }

    // the light show: this song only, and only the My looks it uses (the rig, the factory looks, the pads and the
    // pictures are the set's: a show of its own holds just that)
    {
        Show light;
        light.midiIn.songCC = show.midiIn.songCC;
        light.midiIn.notesSelectParts = show.midiIn.notesSelectParts;
        for (int i = kNumPresets; i < kAllPresets && i < (int) show.presets.size() && i < (int) light.presets.size(); ++i)
            light.presets[(size_t) i] = show.presets[(size_t) i];
        light.handLooks = show.handLooks;
        const int k = showSongFor (show, region.number);
        light.songs.clear();
        if (k >= 0)
        {
            auto sg = show.songs[(size_t) k];
            sg.region = 1;
            for (auto& part : sg.parts) if (part.seconds >= 0.0) part.seconds = std::max (0.0, part.seconds + d);
            light.songs.push_back (sg);
        }
        std::vector<bool> used ((size_t) kAllPresets, false);
        for (const auto& sg : light.songs) for (const auto& part : sg.parts) if (juce::isPositiveAndBelow (part.preset, kAllPresets)) used[(size_t) part.preset] = true;
        for (int i = kNumPresets; i < kAllPresets && i < (int) light.presets.size(); ++i) if (! used[(size_t) i]) light.presets[(size_t) i].clear();
        light.handLooks.erase (std::remove_if (light.handLooks.begin(), light.handLooks.end(), [&used] (const HandLook& h)
                                               { return ! juce::isPositiveAndBelow (h.spec.index, kAllPresets) || ! used[(size_t) h.spec.index]; }),
                               light.handLooks.end());
        out.show = juce::JSON::toString (light.toVar(), true);
    }
    return out;
}

int putSong (ShowSet& set, Show& show, const ShowSet& alone, int place, juce::StringArray* notes)
{
    const auto theirs = songsOf (alone);
    if (theirs.empty()) return -1;
    const auto& region = alone.markers[(size_t) theirs[0].marker];
    followRegions (show.songs, set.markers);
    const auto songs = songsOf (set);
    const int n = (int) songs.size();

    // at the end of the set, after a pause (a set with nothing in it: from its start)
    const double end = set.length();
    const double d = end > 0.0 ? end + kPutGap : 0.0;

    int number = 0, markerNumber = 0;
    for (const auto& m : set.markers) (m.region ? number : markerNumber) = std::max (m.region ? number : markerNumber, m.number);
    ++number;

    // the light show's song and the My looks it uses (read first: its index goes onto Hedron's track)
    Show light;
    juce::String error;
    const bool hasLight = alone.show.isNotEmpty() && Show::fromVar (juce::JSON::parse (alone.show), light, error);
    int showIndex = -1;
    if (hasLight && ! light.songs.empty())
    {
        auto sg = light.songs.front();
        std::map<int, int> slotOf;   // their My looks slot -> ours
        for (auto& part : sg.parts)
        {
            if (! isUserPreset (part.preset) || part.preset >= (int) light.presets.size() || part.preset >= (int) show.presets.size()) continue;
            if (auto it = slotOf.find (part.preset); it != slotOf.end()) { part.preset = it->second; continue; }
            const auto& look = light.presets[(size_t) part.preset];
            int to = -1;
            if (samePreset (show.presets[(size_t) part.preset], look)) to = part.preset;
            for (int i = kNumPresets; to < 0 && i < (int) show.presets.size(); ++i) if (samePreset (show.presets[(size_t) i], look)) to = i;
            for (int i = kNumPresets; to < 0 && i < (int) show.presets.size(); ++i) if (show.presets[(size_t) i].isEmpty()) to = i;
            if (to < 0)
            {
                if (notes != nullptr) notes->add ("My looks are full: \"" + look.name + "\" (part \"" + part.label + "\") uses the look that's in its slot here.");
                to = part.preset;
            }
            else if (! samePreset (show.presets[(size_t) to], look))
            {
                show.presets[(size_t) to] = look;
                for (const auto& h : light.handLooks)
                    if (h.spec.index == part.preset)
                    {
                        auto copy = h;
                        copy.spec.index = to;
                        show.handLooks.erase (std::remove_if (show.handLooks.begin(), show.handLooks.end(), [to] (const HandLook& x) { return x.spec.index == to; }), show.handLooks.end());
                        show.handLooks.push_back (copy);
                    }
            }
            slotOf[part.preset] = to;
            part.preset = to;
        }
        sg.region = number;
        sg.regionName = region.name;
        for (auto& part : sg.parts) if (part.seconds >= 0.0) part.seconds += d;
        show.songs.push_back (sg);
        showIndex = (int) show.songs.size() - 1;
    }

    // the tracks: onto this set's of the same name and kind, made when missing
    for (const auto& t : alone.tracks)
    {
        int to = -1;
        if (t.kind == SetTrack::Kind::Hedron) to = set.hedronTrack();
        for (size_t i = 0; to < 0 && i < set.tracks.size(); ++i)
            if (set.tracks[i].kind == t.kind && set.tracks[i].name.trim().equalsIgnoreCase (t.name.trim())) to = (int) i;
        if (to < 0)
        {
            if (t.clips.empty() && t.midiItems.empty()) continue;
            auto copy = t;
            copy.clips.clear();
            copy.midiItems.clear();
            set.tracks.push_back (copy);
            to = (int) set.tracks.size() - 1;
        }
        auto& into = set.tracks[(size_t) to];
        for (auto c : t.clips)
        {
            c.position += d;
            // (from this set's own shelf, or neither set saved yet: the path stays as it is)
            if (alone.file != set.file && ! (alone.file == juce::File() && ! juce::File::isAbsolutePath (c.file)))
                c.file = storedPath (set, alone.resolve (c.file));
            into.clips.push_back (c);
        }
        for (auto it : t.midiItems)
        {
            it.start += d; it.end += d;
            for (auto& note : it.notes) { note.start += d; note.end += d; }
            for (auto& cc : it.ccs) cc.time += d;
            if (t.kind == SetTrack::Kind::Hedron) setSongSelects (it, show.midiIn, juce::jmax (0, showIndex));
            into.midiItems.push_back (it);
        }
        std::stable_sort (into.clips.begin(), into.clips.end(), [] (const AudioClip& a, const AudioClip& b) { return a.position < b.position; });
        std::stable_sort (into.midiItems.begin(), into.midiItems.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
    }

    for (const auto& m : alone.markers)
    {
        auto copy = m;
        copy.time += d; copy.end += d;
        copy.number = m.region ? (&m == &region ? number : ++number) : ++markerNumber;
        set.markers.push_back (copy);
    }
    std::stable_sort (set.markers.begin(), set.markers.end(), [] (const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });

    // its tempo after what's there (a set with nothing in it: the song's alone)
    {
        std::vector<TempoPoint> pts;
        if (d > 0.0) for (const auto& p : set.tempo.points()) if (p.time < d - 1.0e-6) pts.push_back (p);
        if (! pts.empty() && pts.back().linear) pts.back().linear = false;   // (a glide stops before the song)
        for (auto p : alone.tempo.points()) { p.time += d; pts.push_back (p); }
        set.tempo.set (std::move (pts));
    }
    for (auto c : alone.countIns) { c.time += d; set.countIns.push_back (c); }
    std::stable_sort (set.countIns.begin(), set.countIns.end(), [] (const CountIn& a, const CountIn& b) { return a.time < b.time; });
    for (auto w : alone.spokenWords) { w.time += d; set.spokenWords.push_back (w); }
    std::stable_sort (set.spokenWords.begin(), set.spokenWords.end(), [] (const SpokenWord& a, const SpokenWord& b) { return a.time < b.time; });
    if (const auto* o = alone.findOptions (region.number)) { auto copy = *o; copy.region = number; set.songOptions.push_back (copy); }

    // then to its place
    const int at = juce::jlimit (0, n, place);
    if (at < n)
    {
        std::vector<int> numbers;
        for (const auto& sg : songsOf (set)) numbers.push_back (set.markers[(size_t) sg.marker].number);
        const auto move = moveSong (set, n, at);
        const auto map = moveShowSongs (show.songs, numbers, move);
        remapSongSelects (set, show.midiIn.songCC, map, show.midiIn.notesSelectParts);
    }
    return at;
}

void takeOutSong (ShowSet& set, Show& show, int song)
{
    followRegions (show.songs, set.markers);
    const auto songs = toTheEnd (set, show, song);
    const int n = (int) songs.size(), last = n - 1;
    if (! juce::isPositiveAndBelow (song, n)) return;
    const LastSong owns { songs, last };
    const auto region = set.markers[(size_t) songs[(size_t) last].marker];
    const double start = region.time;

    for (auto& t : set.tracks)
    {
        t.clips.erase (std::remove_if (t.clips.begin(), t.clips.end(), [&] (const AudioClip& c) { return owns.clip (t, c); }), t.clips.end());
        t.midiItems.erase (std::remove_if (t.midiItems.begin(), t.midiItems.end(), [&] (const TimelineItem& it) { return owns.at (it.start); }), t.midiItems.end());
    }
    set.markers.erase (std::remove_if (set.markers.begin(), set.markers.end(), [&] (const TimelineMarker& m)
                                       { return m.region ? m.number == region.number : owns.at (m.time); }), set.markers.end());
    set.countIns.erase (std::remove_if (set.countIns.begin(), set.countIns.end(), [&] (const CountIn& c) { return owns.at (c.time); }), set.countIns.end());
    set.spokenWords.erase (std::remove_if (set.spokenWords.begin(), set.spokenWords.end(), [&] (const SpokenWord& w) { return owns.at (w.time); }), set.spokenWords.end());
    set.songOptions.erase (std::remove_if (set.songOptions.begin(), set.songOptions.end(), [&] (const SongOptions& o) { return o.region == region.number; }), set.songOptions.end());
    {
        std::vector<TempoPoint> pts;
        for (const auto& p : set.tempo.points()) if (p.time < start - 1.0e-6) pts.push_back (p);
        if (! pts.empty() && pts.back().linear) pts.back().linear = false;
        if (pts.empty()) pts.push_back (set.tempo.points().front());
        set.tempo.set (std::move (pts));
    }

    // its song in the setlist goes; the part changes of the songs after it name them one lower
    if (const int k = showSongFor (show, region.number); k >= 0)
    {
        show.songs.erase (show.songs.begin() + k);
        std::vector<int> map;
        for (int i = 0; i <= (int) show.songs.size(); ++i) map.push_back (i < k ? i : juce::jmax (0, i - 1));
        remapSongSelects (set, show.midiIn.songCC, map, show.midiIn.notesSelectParts);
    }
}

std::vector<int> tracksInSong (const ShowSet& set, const SongInfo& song)
{
    std::vector<int> out;
    for (size_t i = 0; i < set.tracks.size(); ++i)
    {
        const auto& t = set.tracks[i];
        bool in = false;
        for (const auto& c : t.clips) in = in || (c.position < song.end && c.position + c.length > song.start);
        for (const auto& m : t.midiItems) in = in || (m.start < song.end && m.end > song.start);
        if (in) out.push_back ((int) i);
    }
    return out;
}

juce::String timeText (double seconds)
{
    const int s = (int) std::floor (juce::jmax (0.0, seconds));
    const int h = s / 3600, m = (s / 60) % 60, sec = s % 60;
    if (h > 0) return juce::String (h) + ":" + juce::String (m).paddedLeft ('0', 2) + ":" + juce::String (sec).paddedLeft ('0', 2);
    return juce::String (m) + ":" + juce::String (sec).paddedLeft ('0', 2);
}

juce::String barText (const TempoMap& tempo, double from, double seconds)
{
    if (seconds < from - 1.0e-6) return "-";
    int bar0 = 1;
    for (const auto& l : tempo.grid (from - 1.0e-6, from + 30.0))
        if (l.beat == 0) { bar0 = l.bar; break; }
    for (double back : { 8.0, 60.0 })
    {
        const auto g = tempo.grid (juce::jmax (0.0, seconds - back), seconds + 1.0e-6);
        if (g.empty()) continue;
        const auto& l = g.back();
        if (l.bar < bar0) return "-";
        return juce::String (l.bar - bar0 + 1) + "." + juce::String (l.beat + 1);
    }
    return "-";
}

juce::String gainText (float gain)
{
    if (gain <= 0.0005f) return "off";
    const double db = 20.0 * std::log10 ((double) gain);
    if (std::abs (db) < 0.05) return "0 dB";
    return (db > 0 ? "+" : "") + juce::String (db, 1) + " dB";
}

juce::String storedPath (const ShowSet& set, const juce::File& f)
{
    if (set.file != juce::File())
    {
        const auto folder = set.file.getParentDirectory();
        if (f.isAChildOf (folder)) return f.getRelativePathFrom (folder).replaceCharacter ('\\', '/');
    }
    return f.getFullPathName();
}

void moveSetTo (ShowSet& set, const juce::File& newFile)
{
    ShowSet moved;
    moved.file = newFile;
    auto path = [&] (const juce::String& p) { return p.isEmpty() ? p : storedPath (moved, set.resolve (p)); };
    const bool hadFile = set.file != juce::File();
    {
        for (auto& t : set.tracks)
            for (auto& c : t.clips)
                if (hadFile || juce::File::isAbsolutePath (c.file)) c.file = path (c.file);
        for (auto& p : set.samplePads)
            if (hadFile || juce::File::isAbsolutePath (p.file)) p.file = path (p.file);
        for (auto& d : set.drums)
            if (hadFile || juce::File::isAbsolutePath (d.file)) d.file = path (d.file);
        if (set.cues.folder.isNotEmpty() && (hadFile || juce::File::isAbsolutePath (set.cues.folder))) set.cues.folder = path (set.cues.folder);
        for (auto& song : set.shelf)
        {
            for (auto& t : song.tracks)
                for (auto& c : t.clips)
                    if (hadFile || juce::File::isAbsolutePath (c.file)) c.file = path (c.file);
            song.file = newFile;
        }
    }
    set.file = newFile;
}

ShowSet emptySet()
{
    ShowSet s;
    SetTrack hedron;
    hedron.name = "Hedron";
    hedron.kind = SetTrack::Kind::Hedron;
    s.tracks.push_back (hedron);
    return s;
}

namespace
{
/** Quarter notes from a time to the first bar line at or after it. */
double barPhaseAt (const TempoMap& tempo, double t)
{
    const double qn = tempo.timeToQN (t);
    for (double span : { 30.0, 300.0 })
        for (const auto& l : tempo.grid (t - 1.0e-6, t + span))
            if (l.beat == 0) return std::max (0.0, l.qn - qn);
    return 0.0;
}

/** A file as a clip on the audio track of its role that is free from `from` to `to` (a new track if none is). */
void placeFile (ShowSet& set, const NewFile& f, Role role, double at, double from, double to)
{
    SetTrack* track = nullptr;
    for (auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.role != role || t.ownOutputs) continue;
        bool free = true;
        for (const auto& c : t.clips) free = free && ! (c.position < to && c.position + c.length > from);
        if (free) { track = &t; break; }
    }
    if (track == nullptr)
    {
        int same = 0;
        for (const auto& t : set.tracks) if (t.kind == SetTrack::Kind::Audio && t.role == role) ++same;
        SetTrack t;
        t.name = juce::String (roleName (role)) + (same > 0 ? " " + juce::String (same + 1) : juce::String());
        t.role = role;
        set.tracks.push_back (t);
        track = &set.tracks.back();
    }
    AudioClip c;
    c.file = storedPath (set, f.file);
    c.name = f.file.getFileNameWithoutExtension();
    c.position = at;
    c.offset = juce::jlimit (0.0, juce::jmax (0.0, f.length - 0.01), f.skip);
    c.length = juce::jmax (0.0, f.length - c.offset);
    track->clips.push_back (c);
    std::stable_sort (track->clips.begin(), track->clips.end(), [] (const AudioClip& x, const AudioClip& y) { return x.position < y.position; });
}

Role roleOf (const NewFile& f) { return f.roleGiven ? f.role : guessRole (f.file.getFileNameWithoutExtension()); }
}

double addSong (ShowSet& set, const juce::String& name, const std::vector<NewFile>& files, double gap, const NewSong* how)
{
    const double after = set.length() > 0.0 ? set.length() + gap : 0.0;
    double start = after, songStart = -1.0;
    if (how != nullptr)
    {
        // the song brings its own tempo: its bars start with it, the count-in is so many of them
        const int num = juce::jlimit (1, 32, how->num), den = juce::jlimit (1, 32, how->den);
        const double bpm = juce::jlimit (20.0, 400.0, how->bpm);
        auto pts = set.tempo.points();
        if (after > 0.0 && ! pts.empty() && pts.back().linear) pts.back().linear = false;
        pts.erase (std::remove_if (pts.begin(), pts.end(), [start] (const TempoPoint& p) { return p.time >= start - 1.0e-6; }), pts.end());
        TempoPoint p;
        p.time = start;
        p.bpm = bpm;
        p.num = num;
        p.den = den;
        p.barPhase = 0.0;
        pts.push_back (p);
        set.tempo.set (std::move (pts));
        songStart = start + juce::jlimit (0, 16, how->countInBars) * (num * 4.0 / den) * 60.0 / bpm;
    }
    else
    {
        // on a bar line after the last song, the files two bars later: room for the count-in
        const auto grid = set.tempo.grid (after - 1.0e-6, after + 60.0);
        int bars = 0;
        bool haveStart = false;
        for (const auto& l : grid)
        {
            if (l.beat != 0) continue;
            if (! haveStart) { start = l.time; haveStart = true; continue; }
            if (++bars == 2) { songStart = l.time; break; }
        }
        if (songStart < 0.0) songStart = start + 4.0;
    }

    double longest = 0.0;
    for (const auto& f : files) longest = juce::jmax (longest, f.length - juce::jmax (0.0, f.skip));
    const double end = songStart + juce::jmax (1.0, longest);

    for (const auto& f : files) placeFile (set, f, roleOf (f), songStart, start, end);

    TimelineMarker m;
    m.region = true;
    m.time = start;
    m.end = end;
    m.name = name;
    for (const auto& other : set.markers) if (other.region) m.number = juce::jmax (m.number, other.number);
    ++m.number;
    set.markers.push_back (m);
    if (how != nullptr) set.optionsFor (m.number).countInBars = juce::jlimit (0, 16, how->countInBars);
    return start;
}

double commonSkip (const std::vector<double>& silence)
{
    if (silence.empty()) return 0.0;
    double least = 1.0e12;
    for (double s : silence) { if (s < 0.0) return 0.0; least = std::min (least, s); }
    return least >= kAutoSkipMin ? least : 0.0;
}

double songSoundStart (const ShowSet& set, const SongInfo& song)
{
    double first = -1.0, any = -1.0;
    for (const auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio) continue;
        const bool sound = t.role != Role::Click && t.role != Role::Cues;
        for (const auto& c : t.clips)
        {
            if (c.position < song.start - 1.0e-6 || c.position >= song.end) continue;
            if (any < 0.0 || c.position < any) any = c.position;
            if (sound && (first < 0.0 || c.position < first)) first = c.position;
        }
    }
    return first >= 0.0 ? first : any;
}

void addFilesToSong (ShowSet& set, int song, const std::vector<NewFile>& files)
{
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return;
    const auto sg = songs[(size_t) song];
    const double sound = songSoundStart (set, sg);
    const double at = sound >= 0.0 ? sound : sg.start;
    for (const auto& f : files)
    {
        placeFile (set, f, roleOf (f), at, sg.start, juce::jmax (sg.end, at + f.length));
        // a longer file makes the song longer, as far as the next song lets it
        auto& m = set.markers[(size_t) sg.marker];
        const double room = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : std::numeric_limits<double>::infinity();
        m.end = juce::jmax (m.end, juce::jmin (room, at + f.length));
    }
}

bool addFileToTrack (ShowSet& set, int track, int song, const NewFile& f)
{
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (track, (int) set.tracks.size()) || ! juce::isPositiveAndBelow (song, (int) songs.size())) return false;
    auto& t = set.tracks[(size_t) track];
    if (t.kind != SetTrack::Kind::Audio) return false;
    const auto sg = songs[(size_t) song];
    const double sound = songSoundStart (set, sg);
    AudioClip c;
    c.file = storedPath (set, f.file);
    c.name = f.file.getFileNameWithoutExtension();
    c.position = sound >= 0.0 ? sound : sg.start;
    c.length = juce::jmax (0.0, f.length);
    t.clips.push_back (c);
    std::stable_sort (t.clips.begin(), t.clips.end(), [] (const AudioClip& x, const AudioClip& y) { return x.position < y.position; });
    auto& m = set.markers[(size_t) sg.marker];
    const double room = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : std::numeric_limits<double>::infinity();
    m.end = juce::jmax (m.end, juce::jmin (room, c.position + c.length));
    return true;
}

std::vector<int> midiTimingSteps (int current)
{
    std::vector<int> steps { 200, 150, 100, 80, 67, 60, 50, 40, 30, 20, 10, 5, 0, -5, -10, -20, -30, -50, -100 };
    if (std::find (steps.begin(), steps.end(), current) == steps.end())
    {
        steps.push_back (current);
        std::sort (steps.begin(), steps.end(), std::greater<int>());
    }
    return steps;
}

juce::String aboutText (int build)
{
    juce::String t;
    t << (build > 0 ? "Build " + juce::String (build) : juce::String ("A build made on this computer")) << "\n\n"
      << "The songs, the click, the cues and the light show of a band's set, in one app.\n\n"
      << "Copyright (C) 2026 Jan B" << juce::String (juce::CharPointer_UTF8 ("\xc3\xa4")) << "nder. Hedron is free software under the GNU Affero General "
         "Public License, version 3, and comes with no warranty. Source code and licences: " << kSourceUrl << "\n\n"
      << juce::String (kAsioNotice).replace ("GmbH. ASIO", "GmbH.\nASIO");
    return t;
}

juce::String midiTimingText (int earlyMs)
{
    if (earlyMs == 0) return "On time";
    return juce::String (std::abs (earlyMs)) + " ms " + (earlyMs > 0 ? "early" : "late");
}

int addMidiTrack (ShowSet& set, const juce::String& name)
{
    SetTrack t;
    t.kind = SetTrack::Kind::Midi;
    juce::String base = name.trim().isEmpty() ? juce::String ("Helix") : name.trim(), n = base;
    for (int i = 2; std::any_of (set.tracks.begin(), set.tracks.end(), [&n] (const SetTrack& o) { return o.name == n; }); ++i) n = base + " " + juce::String (i);
    t.name = n;
    // a Helix takes a moment to switch: its changes go out early, as the band's REAPER tracks had them
    if (helixModel (n, {}) != HelixModel::None) t.playOffset = kHelixPlayOffset;
    // before Hedron's own track if that is the last one, so the lights stay at the bottom of the list
    set.tracks.push_back (t);
    return (int) set.tracks.size() - 1;
}

//==============================================================================
SongTempo songTempo (const ShowSet& set, int song)
{
    SongTempo t;
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return t;
    constexpr double eps = 1.0e-6;
    const auto& sg = songs[(size_t) song];
    const double next = song + 1 < (int) songs.size() ? songs[(size_t) song + 1].start : std::numeric_limits<double>::infinity();
    const auto& tempo = set.tempo;
    t.bpm = tempo.bpmAt (sg.start + eps);
    tempo.timeSigAt (sg.start + eps, t.num, t.den);
    const double qn0 = tempo.timeToQN (sg.start);
    const TempoPoint* head = nullptr;
    for (const auto& p : tempo.points())
    {
        if (p.time <= sg.start + eps) { head = &p; continue; }
        if (p.time >= next - eps) break;
        SongTempo::Change c;
        c.qn = tempo.timeToQN (p.time) - qn0;
        c.bpm = p.bpm;
        c.num = p.num;
        c.den = p.den;
        c.linear = p.linear;
        timeToBarBeat (tempo, sg.start, p.time, c.bar, c.beat);
        t.changes.push_back (c);
    }
    t.linear = head != nullptr && head->linear && ! t.changes.empty();
    if (const double sound = songSoundStart (set, sg); sound >= 0.0)
    {
        const double barQN = t.num * 4.0 / juce::jmax (1, t.den);
        double phase = barPhaseAt (tempo, sg.start);
        if (phase > barQN - 1.0e-4) phase = 0.0;
        t.countIn = juce::jmax (0.0, (tempo.timeToQN (sound) - qn0 - phase) / barQN);
    }
    return t;
}

double songQnAt (const ShowSet& set, int song, int bar, double beat)
{
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return 0.0;
    const double start = songs[(size_t) song].start;
    return juce::jmax (0.0, set.tempo.timeToQN (barBeatToTime (set.tempo, start, bar, beat)) - set.tempo.timeToQN (start));
}

double setSongTempo (ShowSet& set, int song, const SongTempo& wanted, int countInBars)
{
    const auto songs = songsOf (set);
    const int n = (int) songs.size();
    if (! juce::isPositiveAndBelow (song, n)) return 0.0;
    constexpr double eps = 1.0e-6;
    const double inf = std::numeric_limits<double>::infinity();
    const auto sg = songs[(size_t) song];
    const double next = song + 1 < n ? songs[(size_t) song + 1].start : inf;
    const TempoMap old = set.tempo;
    const auto& pts = old.points();

    const int num = juce::jlimit (1, 32, wanted.num), den = juce::jlimit (1, 32, wanted.den);
    const double bpm = juce::jlimit (20.0, 400.0, wanted.bpm);
    const double barQN = num * 4.0 / den;
    // the first bar line stays as many beats after the song's start as it was (0 for a song made in Hedron)
    int oldNum = 4, oldDen = 4;
    old.timeSigAt (sg.start + eps, oldNum, oldDen);
    double phase = barPhaseAt (old, sg.start);
    if (phase > oldNum * 4.0 / juce::jmax (1, oldDen) - 1.0e-4 || phase < 1.0e-4) phase = 0.0;
    while (phase > barQN - 1.0e-4 && phase > 0.0) phase -= barQN;
    phase = juce::jmax (0.0, phase);

    // the count-in: as long in beats as it was, or the bars asked for
    const double sound = songSoundStart (set, sg);
    const double qn0 = old.timeToQN (sg.start);
    const double countQnWas = sound >= 0.0 ? old.timeToQN (sound) - qn0 : 0.0;
    const double countQn = sound >= 0.0 && countInBars >= 0 ? phase + juce::jlimit (0, 16, countInBars) * barQN : countQnWas;

    // the song's own part of the map, counted from its start
    std::vector<TempoPoint> local;
    {
        TempoPoint head;
        head.bpm = bpm;
        head.num = num;
        head.den = den;
        head.linear = wanted.linear && ! wanted.changes.empty();
        head.barPhase = phase;
        local.push_back (head);
        auto changes = wanted.changes;
        for (auto& c : changes) if (c.qn >= countQnWas - 1.0e-6) c.qn += countQn - countQnWas;   // they go with the song's sound
        std::stable_sort (changes.begin(), changes.end(), [] (const SongTempo::Change& a, const SongTempo::Change& b) { return a.qn < b.qn; });
        for (size_t i = 0; i < changes.size(); ++i)
        {
            const auto& c = changes[i];
            if (c.qn < 1.0e-6) continue;
            TempoPoint p;
            p.time = TempoMap (local).qnToTime (c.qn);
            if (p.time <= local.back().time + 1.0e-6) continue;
            p.bpm = juce::jlimit (20.0, 400.0, c.bpm);
            p.num = c.num > 0 && c.den > 0 ? juce::jlimit (1, 32, c.num) : 0;
            p.den = p.num > 0 ? juce::jlimit (1, 32, c.den) : 0;
            p.linear = c.linear && i + 1 < changes.size();
            local.push_back (p);
        }
    }
    const double soundNow = sound >= 0.0 ? sg.start + TempoMap (local).qnToTime (countQn) : -1.0;
    const double delta = sound >= 0.0 ? soundNow - sound : 0.0;

    // the set's map: as it was before the song, the song's own part, then the songs after with their own tempo and bars
    {
        std::vector<TempoPoint> out;
        for (const auto& p : pts) if (p.time < sg.start - eps) out.push_back (p);
        if (! out.empty() && out.back().linear)
        {
            TempoPoint stop;
            stop.time = sg.start - eps;
            stop.bpm = old.bpmAt (stop.time);
            if (stop.time > out.back().time + eps) out.push_back (stop);
            else out.back().linear = false;
        }
        for (auto p : local)
        {
            p.time += sg.start;
            if (p.time < next + delta - eps) out.push_back (p);
        }
        if (! out.empty() && out.back().linear && next < inf)
        {
            // a glide that ran on past the song ends where the song does, at the tempo it had reached there
            TempoPoint stop;
            stop.time = next + delta - eps;
            stop.bpm = old.bpmAt (next - eps);
            if (stop.time > out.back().time + eps) out.push_back (stop);
            else out.back().linear = false;
        }
        if (next < inf)
        {
            TempoPoint head;
            head.time = next + delta;
            head.bpm = old.bpmAt (next + eps);
            old.timeSigAt (next + eps, head.num, head.den);
            head.barPhase = barPhaseAt (old, next);
            const TempoPoint* inForce = nullptr;
            for (const auto& p : pts) if (p.time <= next + eps) inForce = &p;
            head.linear = inForce != nullptr && inForce->linear && inForce + 1 < pts.data() + pts.size();
            out.push_back (head);
            for (const auto& p : pts)
                if (p.time > next + eps) { auto moved = p; moved.time += delta; out.push_back (moved); }
        }
        set.tempo.set (std::move (out));
    }

    if (std::abs (delta) > 1.0e-9)
    {
        // The song's sound and everything from there on goes along. Of what is in the count-in the MIDI changes, the
        // markers and the lights stay; a recorded click or count there leads up to the song's first beat, so it goes
        // with the sound (left behind, the count would end bars before the song starts), and so does a spoken cue
        // that opens the song from before its region.
        const double from = sound - 1.0e-3;
        const double before = song > 0 ? songs[(size_t) song - 1].start : -inf;
        auto moved = [from, delta] (double t) { return t >= from ? std::max (0.0, t + delta) : t; };
        for (auto& t : set.tracks)
        {
            for (auto& c : t.clips)
            {
                const bool leadsIn = c.position < from
                                     && (c.position >= sg.start - kSongStartSnap
                                         || (t.role == Role::Cues && c.position > before && ShowSet::cueOpens (c.position, c.length, sg.start)));
                c.position = leadsIn ? std::max (0.0, c.position + delta) : moved (c.position);
            }
            for (auto& it : t.midiItems)
            {
                it.start = moved (it.start);
                it.end = std::max (it.start, moved (it.end));
                for (auto& note : it.notes) { note.start = moved (note.start); note.end = std::max (note.start, moved (note.end)); }
                for (auto& cc : it.ccs) cc.time = moved (cc.time);
            }
        }
        for (size_t i = 0; i < set.markers.size(); ++i)
        {
            auto& m = set.markers[i];
            if ((int) i == sg.marker) { m.end = std::max (m.time, m.end + delta); continue; }
            m.time = moved (m.time);
            m.end = moved (m.end);
        }
        for (auto& c : set.countIns) c.time = moved (c.time);
        for (auto& w : set.spokenWords) w.time = moved (w.time);
    }
    if (countInBars >= 0 && sound >= 0.0 && juce::isPositiveAndBelow (sg.marker, (int) set.markers.size()))
        set.optionsFor (set.markers[(size_t) sg.marker].number).countInBars = juce::jlimit (0, 16, countInBars);
    return delta;
}

double tempoFromTaps (const std::vector<double>& taps)
{
    // the taps of the last run (a pause of 2.5 s starts a new one)
    size_t first = taps.empty() ? 0 : taps.size() - 1;
    while (first > 0 && taps[first] - taps[first - 1] < 2.5 && taps[first] > taps[first - 1]) --first;
    const size_t count = taps.size() - first;
    if (taps.empty() || count < 2) return 0.0;
    const double span = taps.back() - taps[first];
    return span > 0.0 ? juce::jlimit (20.0, 400.0, 60.0 * (double) (count - 1) / span) : 0.0;
}

double tempoFromClicks (const std::vector<float>& mono, double sampleRate)
{
    if (sampleRate <= 0.0 || mono.size() < (size_t) sampleRate) return 0.0;
    float peak = 0.0f;
    for (float v : mono) peak = std::max (peak, std::abs (v));
    if (peak < 1.0e-4f) return 0.0;
    // a click: the level jumps over a third of the loudest one, after 80 ms of quiet
    const float threshold = peak * 0.33f;
    const auto quiet = (size_t) (0.08 * sampleRate);
    std::vector<double> clicks;
    size_t lastLoud = 0;
    bool any = false;
    for (size_t i = 0; i < mono.size(); ++i)
    {
        if (std::abs (mono[i]) < threshold) continue;
        if (! any || i - lastLoud > quiet) clicks.push_back ((double) i / sampleRate);
        lastLoud = i;
        any = true;
    }
    if (clicks.size() < 8) return 0.0;
    std::vector<double> gaps;
    for (size_t i = 1; i < clicks.size(); ++i) gaps.push_back (clicks[i] - clicks[i - 1]);
    auto sorted = gaps;
    std::sort (sorted.begin(), sorted.end());
    const double median = sorted[sorted.size() / 2];
    if (median <= 0.0) return 0.0;
    // steady: most gaps are the median (or a whole number of them, where a click was left out)
    double sum = 0.0;
    int steady = 0, beats = 0;
    for (double g : gaps)
    {
        const double k = std::round (g / median);
        if (k < 1.0 || k > 8.0 || std::abs (g - k * median) > 0.04 * median * k) continue;
        ++steady;
        sum += g;
        beats += (int) k;
    }
    if (steady < (int) gaps.size() * 6 / 10 || beats == 0) return 0.0;
    double bpm = 60.0 * beats / sum;
    while (bpm > 240.0) bpm *= 0.5;    // clicks on the 8ths
    while (bpm < 50.0) bpm *= 2.0;
    const double whole = std::round (bpm);
    return std::abs (bpm - whole) < 0.12 ? whole : std::round (bpm * 10.0) / 10.0;
}

//==============================================================================
std::vector<MidiChange> midiChanges (const SetTrack& track, const SongInfo& song)
{
    std::vector<MidiChange> out;
    auto inSong = [&song] (double t) { return t >= song.start - 1.0e-6 && t < song.end - 1.0e-6; };
    for (size_t i = 0; i < track.midiItems.size(); ++i)
    {
        const auto& item = track.midiItems[i];
        for (size_t k = 0; k < item.ccs.size(); ++k)
            if (const auto& cc = item.ccs[k]; inSong (cc.time))
            {
                const bool program = (cc.status & 0xF0) == 0xC0;
                out.push_back ({ program ? MidiChange::Kind::Program : MidiChange::Kind::Control, cc.time, cc.number, program ? 0 : cc.value, 0.0, (int) i, (int) k });
            }
        for (size_t k = 0; k < item.notes.size(); ++k)
            if (const auto& n = item.notes[k]; inSong (n.start))
                out.push_back ({ MidiChange::Kind::Note, n.start, n.pitch, n.velocity, juce::jmax (0.0, n.end - n.start), (int) i, (int) k });
    }
    std::stable_sort (out.begin(), out.end(), [] (const MidiChange& a, const MidiChange& b) { return a.time < b.time; });
    return out;
}

juce::String midiChangeText (const MidiChange& c)
{
    switch (c.kind)
    {
        case MidiChange::Kind::Program: return "Program " + juce::String (c.number);
        case MidiChange::Kind::Control: return "Control " + juce::String (c.number) + " = " + juce::String (c.value);
        case MidiChange::Kind::Note:    break;
    }
    return "Note " + juce::MidiMessage::getMidiNoteName (c.number, true, true, 3) + " (" + juce::String (c.number) + "), velocity " + juce::String (c.value);
}

HelixModel helixModel (const juce::String& trackName, const juce::String& deviceName)
{
    auto of = [] (const juce::String& name)
    {
        const auto n = name.toLowerCase();
        if (n.contains ("stomp")) return n.contains ("xl") ? HelixModel::Four : HelixModel::Three;
        if (n.contains ("helix") || n.contains ("hx effects") || n.contains ("hx fx")) return HelixModel::Four;
        return HelixModel::None;
    };
    if (const auto byDevice = of (deviceName); byDevice != HelixModel::None) return byDevice;
    // the device is something else (a MIDI interface the Helix hangs on) or isn't picked yet: the track's name says
    // it's a Helix, and which kind only if it says "Stomp"
    const auto n = trackName.toLowerCase();
    if (n.contains ("stomp")) return of (trackName);
    if (n.contains ("helix") || n.contains ("hx ") || n.endsWith ("hx") || n.contains ("line 6") || n.contains ("line6")) return HelixModel::Unknown;
    return HelixModel::None;
}

juce::String helixPresetName (int program, HelixModel model)
{
    const int perBank = model == HelixModel::Four ? 4 : model == HelixModel::Three ? 3 : 0;
    const int presets = model == HelixModel::Four ? 128 : 126;
    if (perBank == 0 || ! juce::isPositiveAndBelow (program, presets)) return {};
    return juce::String (program / perBank + 1).paddedLeft ('0', 2) + juce::String::charToString ((juce::juce_wchar) ('A' + program % perBank));
}

int helixPresetProgram (const juce::String& name, HelixModel model)
{
    const int perBank = model == HelixModel::Four ? 4 : model == HelixModel::Three ? 3 : 0;
    const auto t = name.trim().toUpperCase();
    if (perBank == 0 || t.length() < 2 || t.length() > 3) return -1;
    const auto digits = t.dropLastCharacters (1);
    const int letter = (int) t.getLastCharacter() - 'A';
    if (! digits.containsOnly ("0123456789") || ! juce::isPositiveAndBelow (letter, perBank)) return -1;
    const int program = (digits.getIntValue() - 1) * perBank + letter;
    return helixPresetName (program, model).isNotEmpty() && digits.getIntValue() >= 1 ? program : -1;
}

int helixFootswitch (int controller) { return controller >= 49 && controller <= 53 ? controller - 48 : 0; }
int helixFootswitchCC (int footswitch) { return footswitch >= 1 && footswitch <= 5 ? footswitch + 48 : -1; }
bool helixPressCC (int controller) { return controller >= 49 && controller <= 68; }

juce::String midiChangeText (const MidiChange& c, HelixModel model)
{
    const auto plain = midiChangeText (c);
    if (model == HelixModel::None) return plain;
    const auto lower = plain.substring (0, 1).toLowerCase() + plain.substring (1);
    if (c.kind == MidiChange::Kind::Program)
    {
        if (const auto name = helixPresetName (c.number, model); name.isNotEmpty()) return "Preset " + name + "  (" + lower + ")";
        if (model == HelixModel::Unknown && c.number < 126)
            return "Preset: program " + juce::String (c.number) + "  (" + helixPresetName (c.number, HelixModel::Four) + " on a Helix, "
                   + helixPresetName (c.number, HelixModel::Three) + " on an HX Stomp)";
        return plain;
    }
    if (c.kind == MidiChange::Kind::Control)
    {
        if (c.number == kHelixSnapshotCC && c.value <= 7) return "Snapshot " + juce::String (c.value + 1) + "  (" + lower + ")";
        if (c.number == kHelixSnapshotCC && (c.value == 8 || c.value == 9)) return juce::String (c.value == 8 ? "Next snapshot" : "Previous snapshot") + "  (" + lower + ")";
        if (const int fs = helixFootswitch (c.number); fs > 0) return "Footswitch " + juce::String (fs) + "  (" + lower + ")";
    }
    return plain;
}

double barBeatToTime (const TempoMap& tempo, double songStart, int bar, double beat)
{
    bar = juce::jmax (1, bar);
    beat = juce::jmax (1.0, beat);
    // far enough for the bar asked for, at any tempo: grow the window until the bar is in it
    for (double span = 120.0; span <= 7680.0; span *= 4.0)
    {
        const auto grid = tempo.grid (songStart - 1.0e-6, songStart + span);
        int bar0 = -1;
        const GridLine* barLine = nullptr;
        int beatsInBar = 0;
        for (const auto& l : grid)
        {
            if (bar0 < 0) { if (l.beat != 0) continue; bar0 = l.bar; }
            if (l.bar == bar0 + bar - 1) { if (l.beat == 0) barLine = &l; ++beatsInBar; }
            else if (l.bar > bar0 + bar - 1) break;
        }
        if (barLine == nullptr || grid.back().bar <= bar0 + bar - 1) continue;
        const double b = juce::jmin (beat, (double) beatsInBar + 0.999);
        return tempo.qnToTime (barLine->qn + (b - 1.0) * barLine->beatQN);
    }
    return songStart;
}

void timeToBarBeat (const TempoMap& tempo, double songStart, double seconds, int& bar, double& beat)
{
    bar = 1; beat = 1.0;
    int bar0 = -1;
    for (const auto& l : tempo.grid (songStart - 1.0e-6, songStart + 60.0))
        if (l.beat == 0) { bar0 = l.bar; break; }
    if (bar0 < 0 || seconds < songStart) return;
    for (double back : { 8.0, 60.0, 600.0 })
    {
        const auto g = tempo.grid (juce::jmax (0.0, seconds - back), seconds + 1.0e-6);
        if (g.empty()) continue;
        const auto& l = g.back();
        if (l.bar < bar0) return;
        bar = l.bar - bar0 + 1;
        const double frac = (tempo.timeToQN (seconds) - l.qn) / (l.beatQN > 0.0 ? l.beatQN : 1.0);
        beat = (double) (l.beat + 1) + juce::jlimit (0.0, 0.999, frac);
        beat = std::round (beat * 100.0) / 100.0;
        return;
    }
}

juce::String barBeatText (const TempoMap& tempo, double songStart, double seconds)
{
    int bar = 1; double beat = 1.0;
    timeToBarBeat (tempo, songStart, seconds, bar, beat);
    const bool whole = std::abs (beat - std::round (beat)) < 0.005;
    return "Bar " + juce::String (bar) + ", beat " + (whole ? juce::String (juce::roundToInt (beat)) : juce::String (beat, 2));
}

void addMidiChange (SetTrack& track, const SongInfo& song, const MidiChange& c)
{
    TimelineItem* item = nullptr;
    for (auto& it : track.midiItems)
        if (c.time >= it.start - 1.0e-6 && c.time < it.end) { item = &it; break; }
    if (item == nullptr)
    {
        TimelineItem it;
        it.start = juce::jmin (song.start, c.time);
        it.end = juce::jmax (song.end, c.time + 1.0);
        // not over its neighbours
        for (const auto& other : track.midiItems)
        {
            if (other.end <= c.time) it.start = juce::jmax (it.start, other.end);
            if (other.start > c.time) it.end = juce::jmin (it.end, other.start);
        }
        it.name = track.name + " - " + song.name;
        track.midiItems.push_back (it);
        std::stable_sort (track.midiItems.begin(), track.midiItems.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
        for (auto& candidate : track.midiItems)
            if (c.time >= candidate.start - 1.0e-6 && c.time < candidate.end) { item = &candidate; break; }
        if (item == nullptr) return;
    }
    if (c.kind == MidiChange::Kind::Note)
    {
        TimelineNote n;
        n.start = c.time;
        n.end = c.time + juce::jmax (0.02, c.length);
        n.pitch = juce::jlimit (0, 127, c.number);
        n.velocity = juce::jlimit (1, 127, c.value);
        item->notes.push_back (n);
        std::stable_sort (item->notes.begin(), item->notes.end(), [] (const TimelineNote& a, const TimelineNote& b) { return a.start < b.start; });
    }
    else
    {
        TimelineCC cc;
        cc.time = c.time;
        cc.number = juce::jlimit (0, 127, c.number);
        cc.value = c.kind == MidiChange::Kind::Program ? 0 : juce::jlimit (0, 127, c.value);
        cc.status = c.kind == MidiChange::Kind::Program ? 0xC0 : 0xB0;
        item->ccs.push_back (cc);
        std::stable_sort (item->ccs.begin(), item->ccs.end(), [] (const TimelineCC& a, const TimelineCC& b) { return a.time < b.time; });
    }
}

void removeMidiChange (SetTrack& track, const MidiChange& c)
{
    if (! juce::isPositiveAndBelow (c.item, (int) track.midiItems.size())) return;
    auto& item = track.midiItems[(size_t) c.item];
    if (c.kind == MidiChange::Kind::Note)
    {
        if (juce::isPositiveAndBelow (c.index, (int) item.notes.size())) item.notes.erase (item.notes.begin() + c.index);
    }
    else if (juce::isPositiveAndBelow (c.index, (int) item.ccs.size()))
        item.ccs.erase (item.ccs.begin() + c.index);
}

std::vector<juce::MidiMessage> midiChangeMessages (const MidiChange& c, int channel)
{
    channel = juce::jlimit (1, 16, channel);
    switch (c.kind)
    {
        case MidiChange::Kind::Program: return { juce::MidiMessage::programChange (channel, juce::jlimit (0, 127, c.number)) };
        case MidiChange::Kind::Control: return { juce::MidiMessage::controllerEvent (channel, juce::jlimit (0, 127, c.number), juce::jlimit (0, 127, c.value)) };
        case MidiChange::Kind::Note:    break;
    }
    return { juce::MidiMessage::noteOn (channel, juce::jlimit (0, 127, c.number), (juce::uint8) juce::jlimit (1, 127, c.value)),
             juce::MidiMessage::noteOff (channel, juce::jlimit (0, 127, c.number)) };
}

juce::String sendMidiChangeNow (const SetTrack& track, const MidiChange& c, HelixModel model,
                                const std::function<bool (const juce::String&, const std::vector<juce::MidiMessage>&)>& send)
{
    if (track.midiDevice.isEmpty()) return "The track has no device yet: pick it on the Set tab, in the track's row.";
    const bool ok = send != nullptr && send (track.midiDevice, midiChangeMessages (c, track.midiChannel > 0 ? track.midiChannel : 1));
    return ok ? "Sent " + midiChangeText (c, model) + " to " + track.midiDevice + "." : "\"" + track.midiDevice + "\" isn't connected.";
}

//==============================================================================
// The editor of one change

MidiChange midiChangeFromFields (int what, const juce::String& numberText, const juce::String& valueText, HelixModel model)
{
    MidiChange c;
    const auto typed = numberText.trim();
    const int n = typed.getIntValue();
    if (what == kWhatPreset)
    {
        // "02B" as the device shows it, or the program's number
        const int byName = helixPresetProgram (typed, model);
        c.kind = MidiChange::Kind::Program;
        c.number = byName >= 0 ? byName : juce::jlimit (0, 127, n);
    }
    else if (what == kWhatSnapshot)
    {
        c.kind = MidiChange::Kind::Control;
        c.number = kHelixSnapshotCC;
        c.value = juce::jlimit (1, 8, n) - 1;
    }
    else if (what == kWhatFootswitch)
    {
        c.kind = MidiChange::Kind::Control;
        c.number = helixFootswitchCC (juce::jlimit (1, 5, n));
        c.value = 127;
    }
    else
    {
        c.kind = what == kWhatControl ? MidiChange::Kind::Control : what == kWhatNote ? MidiChange::Kind::Note : MidiChange::Kind::Program;
        c.number = juce::jlimit (0, 127, n);
        c.value = c.kind == MidiChange::Kind::Program ? 0 : juce::jlimit (c.kind == MidiChange::Kind::Note ? 1 : 0, 127, valueText.trim().getIntValue());
    }
    return c;
}

juce::String midiFieldsProblem (int what, const juce::String& numberText, const juce::String& valueText, HelixModel model)
{
    const auto typed = numberText.trim(), val = valueText.trim();
    auto inRange = [] (const juce::String& s, int lo, int hi) { return s.isNotEmpty() && s.containsOnly ("0123456789") && s.length() <= 3 && s.getIntValue() >= lo && s.getIntValue() <= hi; };
    switch (what)
    {
        case kWhatPreset:
        {
            if (helixPresetProgram (typed, model) >= 0 || inRange (typed, 0, 127)) return {};
            if (model == HelixModel::Four || model == HelixModel::Three)
                return "No preset " + (typed.isEmpty() ? juce::String ("there") : typed.toUpperCase()) + " on " + (model == HelixModel::Three ? "an HX Stomp: 01A to 42C." : "a Helix: 01A to 32D.");
            return "Type the program's number, 0 to 127 (0 is 01A). Which preset that is depends on the model: pick the device to see it.";
        }
        case kWhatSnapshot:   return inRange (typed, 1, 8) ? juce::String() : juce::String ("Snapshots go from 1 to 8.");
        case kWhatFootswitch: return inRange (typed, 1, 5) ? juce::String() : juce::String ("Footswitches go from 1 to 5.");
        case kWhatControl:
            if (! inRange (typed, 0, 127)) return "Controllers go from 0 to 127.";
            return inRange (val, 0, 127) ? juce::String() : juce::String ("Values go from 0 to 127.");
        case kWhatNote:
            if (! inRange (typed, 0, 127)) return "Notes go from 0 to 127 (60 is C3).";
            return inRange (val, 1, 127) ? juce::String() : juce::String ("Velocity goes from 1 to 127.");
        default:
            return inRange (typed, 0, 127) ? juce::String() : juce::String ("Programs go from 0 to 127.");
    }
}

void midiChangeToFields (const MidiChange& c, HelixModel model, int& what, juce::String& number, juce::String& value)
{
    // in the Helix's words when it has some for this change, else as plain numbers
    const bool helix = model != HelixModel::None;
    value = juce::String (c.value);
    if (helix && c.kind == MidiChange::Kind::Program)
    {
        what = kWhatPreset;
        const auto name = helixPresetName (c.number, model);
        number = name.isNotEmpty() ? name : juce::String (c.number);
    }
    else if (helix && c.kind == MidiChange::Kind::Control && c.number == kHelixSnapshotCC && c.value <= 7)
    {
        what = kWhatSnapshot;
        number = juce::String (c.value + 1);
    }
    else if (helix && c.kind == MidiChange::Kind::Control && helixFootswitch (c.number) > 0)
    {
        what = kWhatFootswitch;
        number = juce::String (helixFootswitch (c.number));
    }
    else
    {
        what = c.kind == MidiChange::Kind::Program ? kWhatProgram : c.kind == MidiChange::Kind::Control ? kWhatControl : kWhatNote;
        number = juce::String (c.number);
    }
}

juce::String midiNumberCaption (int what, HelixModel model)
{
    switch (what)
    {
        case kWhatPreset:     return helixPresetName (0, model).isNotEmpty() ? "Preset (01A) or program" : "Program (0 = 01A)";
        case kWhatSnapshot:   return "Snapshot (1 to 8)";
        case kWhatFootswitch: return "Footswitch (1 to 5)";
        case kWhatControl:    return "Controller";
        case kWhatNote:       return "Note (60 = C3)";
        default:              return "Program";
    }
}

juce::String midiChangeHint (int what, const MidiChange& c, HelixModel model)
{
    if (what == kWhatPreset)
    {
        const auto name = helixPresetName (c.number, model);
        if (name.isNotEmpty()) return "Sends program " + juce::String (c.number) + ": preset " + name + ". (A device set to show 000, 001... shows " + juce::String (c.number).paddedLeft ('0', 3) + ".)";
        if (model == HelixModel::Unknown && c.number < 126)
            return "Sends program " + juce::String (c.number) + ": preset " + helixPresetName (c.number, HelixModel::Four) + " on a Helix (four to a bank), "
                   + helixPresetName (c.number, HelixModel::Three) + " on an HX Stomp (three). Pick the device under Sends to: then Hedron knows which.";
        return "Sends program " + juce::String (c.number) + ".";
    }
    if (what == kWhatSnapshot) return "Sends control 69 = " + juce::String (c.value) + ": snapshot " + juce::String (c.value + 1) + " of the preset that's on.";
    if (what == kWhatFootswitch) return "Sends control " + juce::String (c.number) + ": a press on footswitch " + juce::String (helixFootswitch (c.number))
                                        + ". (A Helix's switches 7 to 11: Control change 54 to 58.)";
    if (model != HelixModel::None && midiChangeText (c, model) != midiChangeText (c)) return "On the Helix: " + midiChangeText (c, model).upToFirstOccurrenceOf ("  (", false, false) + ".";
    return {};
}

//==============================================================================
// The timeline's MIDI lanes

juce::String midiChangeLabel (const MidiChange& c, HelixModel model, bool shortForm)
{
    const bool helix = model != HelixModel::None;
    const auto n = juce::String (c.number);
    switch (c.kind)
    {
        case MidiChange::Kind::Program:
            if (const auto name = helixPresetName (c.number, model); helix && name.isNotEmpty()) return shortForm ? name : "Preset " + name;
            return (shortForm ? "PC " : "Program ") + n;
        case MidiChange::Kind::Control:
            if (helix && c.number == kHelixSnapshotCC && c.value <= 7) return (shortForm ? "Snap " : "Snapshot ") + juce::String (c.value + 1);
            if (helix && c.number == kHelixSnapshotCC && (c.value == 8 || c.value == 9))
                return shortForm ? (c.value == 8 ? "Snap +" : "Snap -") : (c.value == 8 ? "Next snapshot" : "Previous snapshot");
            if (const int fs = helixFootswitch (c.number); helix && fs > 0) return (shortForm ? "FS " : "Footswitch ") + juce::String (fs);
            return shortForm ? "CC " + n + "=" + juce::String (c.value) : "Control " + n + " = " + juce::String (c.value);
        case MidiChange::Kind::Note:
            break;
    }
    const auto name = juce::MidiMessage::getMidiNoteName (c.number, true, true, 3);
    return shortForm ? name : "Note " + name;
}

juce::String midiLaneName (const juce::String& trackName)
{
    auto name = trackName.trim();
    for (const char* front : { "midi in ", "midi out ", "midi - ", "midi: ", "midi-", "midi " })
        if (name.startsWithIgnoreCase (front) && name.length() > (int) std::strlen (front)) { name = name.substring ((int) std::strlen (front)).trim(); break; }
    for (const char* back : { " (midi)", " - midi", " midi" })
        if (name.endsWithIgnoreCase (back) && name.length() > (int) std::strlen (back)) { name = name.dropLastCharacters ((int) std::strlen (back)).trim(); break; }
    const bool onlyMidiWords = name.equalsIgnoreCase ("in") || name.equalsIgnoreCase ("out") || name.equalsIgnoreCase ("midi");
    return name.isNotEmpty() && ! onlyMidiWords ? name : trackName.trim();
}

std::vector<MidiChange> allMidiChanges (const SetTrack& track)
{
    SongInfo everything;
    everything.start = -1.0e12;
    everything.end = 1.0e12;
    return midiChanges (track, everything);
}

bool findMidiChange (const SetTrack& track, MidiChange& c)
{
    for (const auto& have : allMidiChanges (track))
        if (have.kind == c.kind && have.number == c.number && (c.kind == MidiChange::Kind::Program || have.value == c.value)
            && std::abs (have.time - c.time) < 1.0e-6)
        {
            c.item = have.item;
            c.index = have.index;
            if (c.kind == MidiChange::Kind::Note) c.length = have.length;
            return true;
        }
    return false;
}

namespace
{
    /** The song the time is in (from its start to its end), -1 between songs. */
    int songContaining (const std::vector<SongInfo>& songs, double t)
    {
        for (size_t i = 0; i < songs.size(); ++i)
            if (t >= songs[i].start - 1.0e-6 && t < songs[i].end - 1.0e-6) return (int) i;
        return -1;
    }

    SetTrack* midiTrack (ShowSet& set, int track)
    {
        if (! juce::isPositiveAndBelow (track, (int) set.tracks.size())) return nullptr;
        auto& t = set.tracks[(size_t) track];
        return t.kind == SetTrack::Kind::Midi ? &t : nullptr;
    }

    /** Takes the changes out (each found again first), the later ones in an item first so the indices hold. */
    bool takeOut (SetTrack& t, std::vector<MidiChange> found)
    {
        for (auto& c : found) if (! findMidiChange (t, c)) return false;
        std::sort (found.begin(), found.end(), [] (const MidiChange& a, const MidiChange& b) { return a.item != b.item ? a.item > b.item : a.index > b.index; });
        for (const auto& c : found) removeMidiChange (t, c);
        return true;
    }

    const char* const notInASong = "Changes go inside a song: here is between songs.";
    const char* const gone = "That change isn't there any more.";
    const char* const noTrack = "That MIDI track isn't in the set any more.";
}

juce::String addMidiChangeAt (ShowSet& set, int track, const MidiChange& c)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    const auto songs = songsOf (set);
    const int s = songContaining (songs, c.time);
    if (s < 0) return notInASong;
    if (auto same = c; findMidiChange (*t, same)) return "That change is there already.";
    addMidiChange (*t, songs[(size_t) s], c);
    return {};
}

juce::String replaceMidiChange (ShowSet& set, int track, const MidiChange& old, const MidiChange& now)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    const auto songs = songsOf (set);
    const int s = songContaining (songs, now.time);
    if (s < 0) return notInASong;
    if (! takeOut (*t, { old })) return gone;
    addMidiChange (*t, songs[(size_t) s], now);
    return {};
}

juce::String removeMidiChanges (ShowSet& set, int track, const std::vector<MidiChange>& which)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    if (which.empty()) return {};
    return takeOut (*t, which) ? juce::String() : juce::String (gone);
}

juce::String moveMidiChanges (ShowSet& set, int track, const std::vector<MidiChange>& which, double dt, std::vector<MidiChange>* moved)
{
    auto* t = midiTrack (set, track);
    if (t == nullptr) return noTrack;
    if (which.empty()) return {};
    if (! takeOut (*t, which)) return gone;
    const auto songs = songsOf (set);
    if (moved != nullptr) moved->clear();
    for (auto c : which)
    {
        // it stays in its song (a change between songs goes where it's put)
        const int s = songContaining (songs, c.time);
        double to = c.time + dt;
        if (s >= 0) to = juce::jlimit (songs[(size_t) s].start, std::max (songs[(size_t) s].start, songs[(size_t) s].end - 0.001), to);
        to = std::max (0.0, to);
        c.time = to;
        SongInfo home;
        if (s >= 0) home = songs[(size_t) s];
        else { home.start = to; home.end = to + 1.0; }
        addMidiChange (*t, home, c);
        if (moved != nullptr) moved->push_back (c);
    }
    return {};
}

//==============================================================================
// The Count-ins lane

bool spokenCountIns (const ShowSet& set)
{
    return std::any_of (set.countIns.begin(), set.countIns.end(), [] (const CountIn& c) { return c.voice; });
}

bool showNeedsVoices (const ShowSet& set) { return spokenCountIns (set) || ! set.spokenWords.empty(); }

int beatsInBarAt (const TempoMap& tempo, double t)
{
    int num = 4, den = 4;
    tempo.timeSigAt (t + 1.0e-6, num, den);
    return juce::jlimit (1, 16, num);
}

juce::String countInLabel (const CountIn& c)
{
    if (! c.voice) return juce::String (c.beats) + (c.beats == 1 ? " beep" : " beeps");
    juce::StringArray n;
    for (int i = 1; i <= juce::jlimit (1, 8, c.beats); ++i) n.add (juce::String (i));
    return n.joinIntoString (" ");
}

namespace
{
    CountIn tidy (CountIn c)
    {
        c.beats = juce::jlimit (1, c.voice ? 8 : 16, c.beats);
        c.time = std::max (0.0, c.time);
        return c;
    }
    int countInAt (const ShowSet& set, double t)
    {
        for (size_t i = 0; i < set.countIns.size(); ++i)
            if (std::abs (set.countIns[i].time - t) < 1.0e-6) return (int) i;
        return -1;
    }
    void sortCountIns (ShowSet& set)
    {
        std::stable_sort (set.countIns.begin(), set.countIns.end(), [] (const CountIn& a, const CountIn& b) { return a.time < b.time; });
    }
    const char* const countInNotInASong = "Count-ins go inside a song: here is between songs.";
    const char* const countInThere = "There's a count-in starting there already.";
    const char* const countInGone = "That count-in isn't there any more.";
}

juce::String addCountIn (ShowSet& set, const CountIn& c)
{
    if (songContaining (songsOf (set), c.time) < 0) return countInNotInASong;
    if (countInAt (set, c.time) >= 0) return countInThere;
    set.countIns.push_back (tidy (c));
    sortCountIns (set);
    return {};
}

juce::String replaceCountIn (ShowSet& set, const CountIn& old, const CountIn& now)
{
    const int i = countInAt (set, old.time);
    if (i < 0) return countInGone;
    if (songContaining (songsOf (set), now.time) < 0) return countInNotInASong;
    if (const int there = countInAt (set, now.time); there >= 0 && there != i) return countInThere;
    set.countIns[(size_t) i] = tidy (now);
    sortCountIns (set);
    return {};
}

juce::String removeCountIns (ShowSet& set, const std::vector<CountIn>& which)
{
    for (const auto& c : which)
    {
        const int i = countInAt (set, c.time);
        if (i < 0) return countInGone;
        set.countIns.erase (set.countIns.begin() + i);
    }
    return {};
}

juce::String moveCountIns (ShowSet& set, const std::vector<CountIn>& which, double dt, std::vector<CountIn>* moved)
{
    const auto songs = songsOf (set);
    std::vector<CountIn> taken;
    for (const auto& c : which)
    {
        const int i = countInAt (set, c.time);
        if (i < 0) return countInGone;
        taken.push_back (set.countIns[(size_t) i]);
        set.countIns.erase (set.countIns.begin() + i);
    }
    if (moved != nullptr) moved->clear();
    for (auto c : taken)
    {
        // it stays in its song
        const int s = songContaining (songs, c.time);
        double to = c.time + dt;
        if (s >= 0) to = juce::jlimit (songs[(size_t) s].start, std::max (songs[(size_t) s].start, songs[(size_t) s].end - 0.001), to);
        c.time = std::max (0.0, to);
        if (countInAt (set, c.time) >= 0) return countInThere;
        set.countIns.push_back (c);
        if (moved != nullptr) moved->push_back (c);
    }
    sortCountIns (set);
    return {};
}

//==============================================================================
// The audio lanes

ClipKey keyOf (int track, const AudioClip& c) { return { track, c.position, c.file }; }

const AudioClip* findClip (const ShowSet& set, const ClipKey& k)
{
    if (! juce::isPositiveAndBelow (k.track, (int) set.tracks.size())) return nullptr;
    for (const auto& c : set.tracks[(size_t) k.track].clips)
        if (c.file == k.file && std::abs (c.position - k.position) < 1.0e-6) return &c;
    return nullptr;
}

AudioClip* findClip (ShowSet& set, const ClipKey& k) { return const_cast<AudioClip*> (findClip (static_cast<const ShowSet&> (set), k)); }

namespace
{
    const char* const clipGone = "That clip isn't there any more.";
    void sortClips (ShowSet& set)
    {
        for (auto& t : set.tracks)
            std::stable_sort (t.clips.begin(), t.clips.end(), [] (const AudioClip& a, const AudioClip& b) { return a.position < b.position; });
    }
}

juce::String moveClips (ShowSet& set, const std::vector<ClipKey>& which, double dt, std::vector<ClipKey>* moved)
{
    std::vector<AudioClip*> clips;
    for (const auto& k : which)
    {
        auto* c = findClip (set, k);
        if (c == nullptr) return clipGone;
        clips.push_back (c);
    }
    // none before 0: the move stops there for all of them
    for (auto* c : clips) dt = std::max (dt, -c->position);
    if (moved != nullptr) moved->clear();
    for (size_t i = 0; i < clips.size(); ++i)
    {
        clips[i]->position = std::max (0.0, clips[i]->position + dt);
        if (moved != nullptr) moved->push_back ({ which[i].track, clips[i]->position, which[i].file });
    }
    sortClips (set);
    return {};
}

void cutClipStart (AudioClip& c, double seconds)
{
    seconds = juce::jlimit (0.0, juce::jmax (0.0, c.length - 0.01), seconds);
    c.offset += seconds * c.rate;
    c.length -= seconds;
}

double clipSilence (const AudioClip& c, double firstSound)
{
    if (firstSound < 0.0 || c.rate <= 0.0) return 0.0;
    return juce::jmax (0.0, (firstSound - kFirstSoundRoom - c.offset) / c.rate);
}

juce::String startAtFirstSound (ShowSet& set, const std::vector<ClipKey>& which, const std::vector<double>& firstSound, bool together, double* cut)
{
    if (cut != nullptr) *cut = 0.0;
    std::vector<AudioClip*> clips;
    std::vector<double> silence;
    for (size_t i = 0; i < which.size(); ++i)
    {
        auto* c = findClip (set, which[i]);
        if (c == nullptr) return clipGone;
        clips.push_back (c);
        silence.push_back (clipSilence (*c, i < firstSound.size() ? firstSound[i] : -1.0));
    }
    if (clips.empty()) return "Pick a clip first.";
    double least = 1.0e12, most = 0.0;
    for (double s : silence) { least = std::min (least, s); most = std::max (most, s); }
    if ((together ? least : most) < 0.005)
        return clips.size() == 1 ? "It starts with its sound already." : together ? "One of them starts with its sound already: cutting them together leaves them as they are."
                                                                              : "They start with their sound already.";
    double done = 0.0;
    for (size_t i = 0; i < clips.size(); ++i)
    {
        const double s = together ? least : silence[i];
        cutClipStart (*clips[i], s);
        done = std::max (done, s);
    }
    if (cut != nullptr) *cut = done;
    return {};
}

std::vector<ClipKey> songClips (const ShowSet& set, int song)
{
    std::vector<ClipKey> out;
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return out;
    for (size_t t = 0; t < set.tracks.size(); ++t)
    {
        if (set.tracks[t].kind != SetTrack::Kind::Audio) continue;
        for (const auto& c : set.tracks[t].clips)
            if (songOwning (songs, c.position) == song) out.push_back (keyOf ((int) t, c));
    }
    return out;
}

OffSpeed offSpeed (const ShowSet& set, int song)
{
    OffSpeed o;
    o.song = song;
    for (const auto& k : songClips (set, song))
    {
        const auto* c = findClip (set, k);
        if (c == nullptr || c->muted) continue;
        const double off = std::abs (c->rate - 1.0);
        if (off < 1.0e-7 || off >= 0.01) continue;   // (100 %, or meant: a sound played faster on purpose)
        o.clips.push_back (k);
        if (o.clips.size() == 1) o.slowest = o.fastest = c->rate;
        o.slowest = std::min (o.slowest, c->rate);
        o.fastest = std::max (o.fastest, c->rate);
        o.drift = std::max (o.drift, c->length * off);   // (a second of the file takes 1 / rate on the timeline)
    }
    return o;
}

std::vector<OffSpeed> offSpeedSongs (const ShowSet& set)
{
    std::vector<OffSpeed> out;
    const int n = (int) songsOf (set).size();
    for (int i = 0; i < n; ++i)
        if (auto o = offSpeed (set, i); o.drift >= 0.02) out.push_back (std::move (o));
    return out;
}

juce::String offSpeedText (const OffSpeed& o)
{
    auto pct = [] (double r)
    {
        const auto two = juce::String (r * 100.0, 2);
        return two == "100.00" ? juce::String (r * 100.0, 3) : two;   // (99.999: not quite)
    };
    return pct (o.slowest) == pct (o.fastest) ? pct (o.slowest) + " %" : pct (o.slowest) + " to " + pct (o.fastest) + " %";
}

int normalSpeed (ShowSet& set, const std::vector<ClipKey>& which)
{
    int n = 0;
    for (const auto& k : which)
        if (auto* c = findClip (set, k); c != nullptr && c->rate > 0.0 && c->rate != 1.0)
        {
            c->length *= c->rate;   // the same stretch of the file, at its own speed
            c->rate = 1.0;
            ++n;
        }
    return n;
}

int songOfClips (const ShowSet& set, const std::vector<ClipKey>& which)
{
    const auto songs = songsOf (set);
    int song = -2;
    for (const auto& k : which)
    {
        const int s = songOwning (songs, k.position);
        if (song == -2) song = s;
        else if (s != song) return -1;
    }
    return song < 0 ? -1 : song;
}

//==============================================================================
// The Say lane

namespace
{
    int wordAt (const ShowSet& set, double t)
    {
        for (size_t i = 0; i < set.spokenWords.size(); ++i)
            if (std::abs (set.spokenWords[i].time - t) < 1.0e-6) return (int) i;
        return -1;
    }
    void sortWords (ShowSet& set)
    {
        std::stable_sort (set.spokenWords.begin(), set.spokenWords.end(), [] (const SpokenWord& a, const SpokenWord& b) { return a.time < b.time; });
    }
    const char* const wordNotInASong = "Words go inside a song: here is between songs.";
    const char* const wordThere = "There's a word there already.";
    const char* const wordGone = "That word isn't there any more.";
    const char* const wordEmpty = "Type the word to say.";
}

juce::String addSpokenWord (ShowSet& set, const SpokenWord& w)
{
    if (w.text.trim().isEmpty()) return wordEmpty;
    if (songContaining (songsOf (set), w.time) < 0) return wordNotInASong;
    if (wordAt (set, w.time) >= 0) return wordThere;
    set.spokenWords.push_back ({ std::max (0.0, w.time), w.text.trim() });
    sortWords (set);
    return {};
}

juce::String replaceSpokenWord (ShowSet& set, const SpokenWord& old, const SpokenWord& now)
{
    const int i = wordAt (set, old.time);
    if (i < 0) return wordGone;
    if (now.text.trim().isEmpty()) return wordEmpty;
    if (songContaining (songsOf (set), now.time) < 0) return wordNotInASong;
    if (const int there = wordAt (set, now.time); there >= 0 && there != i) return wordThere;
    set.spokenWords[(size_t) i] = { std::max (0.0, now.time), now.text.trim() };
    sortWords (set);
    return {};
}

juce::String removeSpokenWords (ShowSet& set, const std::vector<SpokenWord>& which)
{
    for (const auto& w : which)
    {
        const int i = wordAt (set, w.time);
        if (i < 0) return wordGone;
        set.spokenWords.erase (set.spokenWords.begin() + i);
    }
    return {};
}

juce::String moveSpokenWords (ShowSet& set, const std::vector<SpokenWord>& which, double dt, std::vector<SpokenWord>* moved)
{
    const auto songs = songsOf (set);
    std::vector<SpokenWord> taken;
    for (const auto& w : which)
    {
        const int i = wordAt (set, w.time);
        if (i < 0) return wordGone;
        taken.push_back (set.spokenWords[(size_t) i]);
        set.spokenWords.erase (set.spokenWords.begin() + i);
    }
    if (moved != nullptr) moved->clear();
    for (auto w : taken)
    {
        const int s = songContaining (songs, w.time);
        double to = w.time + dt;
        if (s >= 0) to = juce::jlimit (songs[(size_t) s].start, std::max (songs[(size_t) s].start, songs[(size_t) s].end - 0.001), to);
        w.time = std::max (0.0, to);
        if (wordAt (set, w.time) >= 0) return wordThere;
        set.spokenWords.push_back (w);
        if (moved != nullptr) moved->push_back (w);
    }
    sortWords (set);
    return {};
}

//==============================================================================
std::vector<MissingFile> missingFiles (const ShowSet& set, const std::function<bool (const juce::File&)>& exists)
{
    std::vector<MissingFile> out;
    for (size_t t = 0; t < set.tracks.size(); ++t)
        for (size_t c = 0; c < set.tracks[t].clips.size(); ++c)
            if (const auto& clip = set.tracks[t].clips[c]; clip.file.isNotEmpty() && ! exists (set.resolve (clip.file)))
                out.push_back ({ clip.file, (int) t, (int) c, -1 });
    for (size_t p = 0; p < set.samplePads.size(); ++p)
        if (const auto& pad = set.samplePads[p]; pad.file.isNotEmpty() && ! exists (set.resolve (pad.file)))
            out.push_back ({ pad.file, -1, -1, (int) p });
    return out;
}

int relink (ShowSet& set, const std::map<juce::String, juce::File>& found, const std::function<bool (const juce::File&)>& exists)
{
    int n = 0;
    for (const auto& m : missingFiles (set, exists))
    {
        const auto fileName = m.path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false).toLowerCase();
        const auto it = found.find (fileName);
        if (it == found.end()) continue;
        const auto path = storedPath (set, it->second);
        if (m.pad >= 0) set.samplePads[(size_t) m.pad].file = path;
        else set.tracks[(size_t) m.track].clips[(size_t) m.clip].file = path;
        ++n;
    }
    return n;
}

//==============================================================================
juce::String cueStem (const juce::String& text)
{
    return juce::File::createLegalFileName (text.trim().toLowerCase()).trim();
}

std::vector<CueWord> cueWords (const ShowSet& set)
{
    std::vector<CueWord> out;
    std::set<juce::String> seen;
    auto add = [&] (const juce::String& text)
    {
        const auto stem = cueStem (text);
        if (stem.isNotEmpty() && seen.insert (stem).second) out.push_back ({ text.trim(), stem });
    };
    if (set.cues.songNames)
        for (const auto& s : songsOf (set)) add (s.name);
    const bool spokenCountIns = std::any_of (set.countIns.begin(), set.countIns.end(), [] (const CountIn& c) { return c.voice; });
    if ((set.cues.countIn && ! set.cues.countBeeps) || spokenCountIns)
        for (auto* w : { "one", "two", "three", "four", "five", "six", "seven", "eight" }) add (w);
    if (set.cues.partNames)
        for (const auto& m : set.markers)
            if (! m.region) add (m.name.trim().upToFirstOccurrenceOf (" ", false, false));
    for (const auto& w : set.spokenWords) add (w.text);
    return out;
}

//==============================================================================
juce::String midiNameCore (const juce::String& name)
{
    auto n = name.trim();
    // "2- HELIX": digits, a dash, a space
    {
        int i = 0;
        while (i < n.length() && juce::CharacterFunctions::isDigit (n[i])) ++i;
        if (i > 0 && i + 1 < n.length() && n[i] == '-' && n[i + 1] == ' ') n = n.substring (i + 2).trim();
    }
    // "HELIX (2)", "HELIX [2]", "HELIX #2"
    for (;;)
    {
        int end = n.length();
        const bool round = n.endsWithChar (')'), square = n.endsWithChar (']');
        if (round || square) --end;
        int i = end;
        while (i > 0 && juce::CharacterFunctions::isDigit (n[i - 1])) --i;
        if (i == end || i < 2) break;
        const auto before = n[i - 1];
        const bool opened = (round && before == '(') || (square && before == '[') || (! round && ! square && before == '#');
        if (! opened || n[i - 2] != ' ') break;
        n = n.substring (0, i - 2).trim();
    }
    return n;
}

int matchMidiDevice (const juce::StringArray& connected, const juce::String& saved)
{
    if (saved.isEmpty()) return -1;
    if (const int exact = connected.indexOf (saved); exact >= 0) return exact;
    const auto core = midiNameCore (saved);
    if (core.isEmpty()) return -1;
    int found = -1;
    for (int i = 0; i < connected.size(); ++i)
        if (midiNameCore (connected[i]).equalsIgnoreCase (core))
        {
            if (found >= 0) return -1;   // two of them: which one is for the user to say
            found = i;
        }
    return found;
}

juce::StringArray uniqueDeviceNames (const juce::StringArray& names)
{
    juce::StringArray out;
    for (int i = 0; i < names.size(); ++i)
    {
        int before = 0;
        for (int j = 0; j < i; ++j) if (names[j] == names[i]) ++before;
        out.add (before == 0 ? names[i] : names[i] + " #" + juce::String (before + 1));
    }
    return out;
}

bool hasNameTwin (const juce::StringArray& names, int index)
{
    if (! juce::isPositiveAndBelow (index, names.size())) return false;
    const auto name = names[index];
    if (names.contains (name + " #2")) return true;
    // "HX Stomp #2": a twin when the plain "HX Stomp" is there too
    const auto number = name.fromLastOccurrenceOf (" #", false, false);
    return name.contains (" #") && number.isNotEmpty() && number.containsOnly ("0123456789") && names.contains (name.upToLastOccurrenceOf (" #", false, false));
}

juce::String guessPadInput (const juce::StringArray& inputs)
{
    for (const auto& name : inputs)
    {
        const auto n = name.toLowerCase();
        for (auto* word : { "pad", "spd", "mpd", "mpc", "mpx", "lpd", "sampler", "sample", "drum", "trigger", "beatstep", "maschine", "octapad" })
            if (n.contains (word)) return name;
    }
    return {};
}

//==============================================================================
std::vector<GigItem> gigCheck (const ShowSet& set, const OutputLayout& layout, const OutputNames& names, const GigInput& in)
{
    using L = GigItem::Level;
    std::vector<GigItem> out;
    const auto exists = in.exists ? in.exists : [] (const juce::File& f) { return f.existsAsFile(); };

    // the interface
    if (! in.deviceOpen)
        out.push_back ({ L::Problem, in.deviceError.isNotEmpty() ? "The audio interface doesn't start: " + in.deviceError
                                                                 : juce::String ("No audio interface is open."),
                         in.wantedDevice.isNotEmpty() ? "Is \"" + in.wantedDevice + "\" plugged in and switched on? Hedron opens it by itself when it's there. Or choose another interface in Setup."
                                                      : juce::String ("Open Setup and choose your interface (is it plugged in and switched on?)."),
                         GigItem::Pick::Setup });
    else if (in.wantedDevice.isNotEmpty() && in.wantedDevice != in.deviceName)
        out.push_back ({ L::Problem, "Your interface \"" + in.wantedDevice + "\" isn't connected: the sound comes out of \"" + in.deviceName + "\" for now.",
                         "Plug it in and switch it on: Hedron goes back to it by itself. Playing somewhere else today? Pick the place.",
                         GigItem::Pick::Place });
    else
        out.push_back ({ L::Ok, "Audio interface: " + in.deviceName + ", " + juce::String (in.numOutputs) + (in.numOutputs == 1 ? " output." : " outputs."), {} });
    // the place's own interface isn't the one in use (it wasn't there when the place was picked, or it went away)
    if (in.deviceOpen && in.placeChosen && in.placeInterface.isNotEmpty() && in.placeInterface != in.deviceName && in.placeInterface != in.wantedDevice)
        out.push_back ({ L::Advice, "\"" + layout.name + "\": " + placeAwayLine (in.placeInterface, in.deviceName) + ".",
                         "Plug it in and switch it on (Hedron opens it while the set stands still), or pick the place you're in.", GigItem::Pick::Place });

    // songs and files
    const auto songs = songsOf (set);
    if (songs.empty())
        out.push_back ({ L::Advice, "The set has no songs yet.", "Open your REAPER set, or make a new song from audio files (Set tab)." });

    // (a song that's left out tonight isn't played: its missing files are no problem today)
    auto missing = missingFiles (set, exists);
    juce::StringArray leftOut;
    for (const auto& sg : songs) if (notTonight (set, sg)) leftOut.add (sg.name);
    if (! leftOut.isEmpty())
    {
        missing.erase (std::remove_if (missing.begin(), missing.end(), [&] (const MissingFile& m)
        {
            if (m.track < 0) return false;
            const int song = songOwning (songs, set.tracks[(size_t) m.track].clips[(size_t) m.clip].position);
            return song >= 0 && notTonight (set, songs[(size_t) song]);
        }), missing.end());
        out.push_back ({ L::Ok, "Left out tonight: " + leftOut.joinIntoString (", ") + ".", {} });
    }
    if (! missing.empty())
    {
        juce::StringArray filesMissing;
        for (const auto& m : missing)
            filesMissing.addIfNotAlreadyThere (m.path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
        juce::String list;
        for (int i = 0; i < juce::jmin (4, filesMissing.size()); ++i) list << (i > 0 ? ", " : "") << filesMissing[i];
        if (filesMissing.size() > 4) list << " and " << (filesMissing.size() - 4) << " more";
        out.push_back ({ L::Problem, juce::String (filesMissing.size()) + (filesMissing.size() == 1 ? " audio file is missing: " : " audio files are missing: ") + list + ".",
                         juce::String ("Press Find missing files... and show Hedron the folder ") + (filesMissing.size() == 1 ? "it's in." : "they're in."),
                         GigItem::Pick::FindFiles });
    }
    else if (! songs.empty())
        out.push_back ({ L::Ok, "All audio files are there.", {} });
    for (const auto& o : offSpeedSongs (set))
    {
        if (! juce::isPositiveAndBelow (o.song, (int) songs.size()) || notTonight (set, songs[(size_t) o.song])) continue;
        const bool slower = o.slowest < 1.0;
        out.push_back ({ L::Advice, "\"" + songs[(size_t) o.song].name + "\": its audio plays a hair " + (slower ? "slower" : "faster") + " than recorded ("
                                        + offSpeedText (o) + "), so it drifts from the click: " + juce::String (o.drift, 2) + " s by its end.",
                         "Usually by accident in REAPER (items that follow the beats get a new speed when a tempo marker changes). Recorded to this tempo? "
                         "Right-click its audio on the Timeline (Show) and pick Normal speed." });
    }
    if (in.loading)
        out.push_back ({ L::Advice, "Still loading the songs...",
                         "You can play already. Song jumps are instant once this line is gone." });

    // where the sound goes
    if (in.deviceOpen)
    {
        std::array<bool, kRoles> used {};
        for (const auto& t : set.tracks)
        {
            if (t.kind != SetTrack::Kind::Audio || t.muted || t.clips.empty()) continue;
            if (! t.ownOutputs) { used[(size_t) t.role] = true; continue; }
            for (const auto& o : trackOutputs (set, t, layout))
                if (! outputExists (o, in.numOutputs))
                    out.push_back ({ L::Problem, "The track \"" + t.name + "\" goes to " + outputLabel (names, o.channel, o.mono) + ", but this interface has only "
                                                     + juce::String (in.numOutputs) + " outputs.",
                                     "Give the track a role instead of its own outputs, or pick an output that's there." });
        }
        if (set.metronome.on) used[(size_t) Role::Click] = true;
        if (set.cues.on) used[(size_t) Role::Cues] = true;
        if (! set.samplePads.empty()) used[(size_t) Role::Samples] = true;

        bool routesFine = true;
        for (int r = 0; r < kRoles; ++r)
        {
            if (! used[(size_t) r]) continue;
            const auto& outs = layout.outputs[(size_t) r];
            static const char* const subjects[kRoles] = { "The backing track goes", "The samples go", "The click goes", "The cues go", "Other sounds go",
                                                          "The original song goes" };
            const juce::String goes = subjects[r];
            if (outs.empty() && r == (int) Role::Original) continue;   // what it's for: it isn't played at rehearsals and gigs
            if (outs.empty())
            {
                routesFine = false;
                out.push_back ({ L::Advice, goes + " nowhere in \"" + layout.name + "\": you won't hear " + (r == (int) Role::Song || r == (int) Role::Click ? "it." : "them."),
                                 "Fine if that's what you want. If not: say where in the place.", GigItem::Pick::EditPlace });
            }
            for (const auto& o : outs)
                if (! outputExists (o, in.numOutputs))
                {
                    routesFine = false;
                    out.push_back ({ L::Problem, goes + " to " + outputLabel (names, o.channel, o.mono) + " in \"" + layout.name + "\", but this interface has only "
                                                     + juce::String (in.numOutputs) + (in.numOutputs == 1 ? " output." : " outputs."),
                                     "Pick the place you're in (Edit, next to it on the Set tab, changes what goes where).", GigItem::Pick::Place });
                }
        }
        if (! in.placeChosen)
            out.push_back ({ L::Advice, "No place picked: everything plays on outputs 1/2.",
                             "Right for headphones. In the rehearsal room or at a concert: pick the place.", GigItem::Pick::Place });
        else if (routesFine) out.push_back ({ L::Ok, "Every sound has an output (" + layout.name + ").", {} });
    }

    // MIDI devices (the Helix units)
    juce::StringArray twins;
    for (const auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Midi || t.muted || t.midiItems.empty()) continue;
        const int trackIndex = (int) (&t - set.tracks.data());
        if (t.midiDevice.isEmpty())
            out.push_back ({ L::Problem, "\"" + t.name + "\" doesn't know which device to send to: " + (t.name.containsIgnoreCase ("helix") ? "the Helix" : "the device") + " won't switch.",
                             "Pick its device here, or in the track's row on the Set tab.", GigItem::Pick::TrackDevice, trackIndex });
        else if (const int at = matchMidiDevice (in.midiOutputs, t.midiDevice); at < 0)
            out.push_back ({ L::Problem, "\"" + t.midiDevice + "\" isn't connected (MIDI track \"" + t.name + "\").",
                             "Plug it in and switch it on, or pick another device.", GigItem::Pick::TrackDevice, trackIndex });
        else
        {
            out.push_back ({ L::Ok, "MIDI track \"" + t.name + "\": " + in.midiOutputs[at] + " is connected.", {} });
            if (hasNameTwin (in.midiOutputs, at)) twins.addIfNotAlreadyThere (in.midiOutputs[at]);
        }
    }
    // two devices of the same name: only their order tells them apart
    for (const auto& name : twins)
    {
        const auto plain = name.contains (" #") ? name.upToLastOccurrenceOf (" #", false, false) : name;
        out.push_back ({ L::Advice, "Several MIDI devices are called \"" + plain + "\". Hedron tells them apart by the order the computer lists them in "
                                        "(\"" + plain + "\", \"" + plain + " #2\"); the set uses \"" + name + "\".",
                         "Check that the right one answers (Changes > Send now), and again whenever they were plugged in differently. "
                         "Giving the units different names (on the unit, or in the computer's MIDI setup) ends the guessing." });
    }

    // the sample pads' MIDI notes
    {
        bool padNotes = false;
        for (const auto& p : set.samplePads) padNotes = padNotes || (p.midiNote >= 0 && p.file.isNotEmpty());
        if (padNotes)
        {
            if (in.padInputs.isEmpty())
                out.push_back ({ L::Advice, "Sample pads have MIDI notes, but no MIDI input is chosen for them: a note won't fire them.",
                                 "Pick the pad controller or keyboard they listen to. (Clicking a pad and its key work anyway.)", GigItem::Pick::PadInput });
            else
            {
                juce::StringArray there;
                for (const auto& name : in.padInputs)
                {
                    if (const int at = matchMidiDevice (in.midiInputs, name); at >= 0) there.add (in.midiInputs[at]);
                    else
                        out.push_back ({ L::Problem, "The sample pads' MIDI input \"" + name + "\" isn't connected.",
                                         "Plug it in, or pick another input. (Clicking a pad and its key work anyway.)", GigItem::Pick::PadInput });
                }
                if (there.size() == in.padInputs.size())
                    out.push_back ({ L::Ok, "Sample pads: MIDI notes from " + there.joinIntoString (", ") + ".", {} });
            }
        }
    }

    // the lights
    if (set.hedronTrack() < 0)
        out.push_back ({ L::Advice, "The set has no Hedron track, so no light show plays.", "Open a REAPER project with a Hedron track, or start a new set." });
    switch (in.lightsMode)
    {
        case 0:
            out.push_back ({ L::Advice, "The lights are off: no device is picked for them.", "No lights today? Leave it. Else pick the DoReMiDi box or the Open DMX cable here.",
                             GigItem::Pick::LightsDevice });
            break;
        case 1:
            if (in.lightsAppDevice.isEmpty())
                out.push_back ({ L::Problem, "No MIDI device is chosen for the lights.", "Pick the DoReMiDi box here.", GigItem::Pick::LightsDevice });
            else if (const int at = matchMidiDevice (in.midiOutputs, in.lightsAppDevice); at < 0)
                out.push_back ({ L::Problem, "The lights' box \"" + in.lightsAppDevice + "\" isn't connected.", "Plug it in: Hedron finds it by itself. Or pick another device.",
                                 GigItem::Pick::LightsDevice });
            else
            {
                out.push_back ({ L::Ok, "Lights: " + in.midiOutputs[at] + " is connected.", {} });
                if (hasNameTwin (in.midiOutputs, at))
                    out.push_back ({ L::Advice, "Several MIDI devices are called like the lights' box: \"" + in.midiOutputs[at] + "\" is the one in use, by the order the computer lists them in.",
                                     "Check that the lights answer, and again whenever the boxes were plugged in differently." });
            }
            break;
        case 2:
            if (in.lightsDevice.isEmpty())
                out.push_back ({ L::Problem, "No MIDI device is chosen for the lights.", "Pick the DoReMiDi box here.", GigItem::Pick::LightsDevice });
            else if (matchMidiDevice (in.midiOutputs, in.lightsDevice) < 0 || ! in.lightsHealthy)
                out.push_back ({ L::Problem, "The lights' box \"" + in.lightsDevice + "\" isn't connected.", "Plug it in, then pick it here again. Or pick another device.",
                                 GigItem::Pick::LightsDevice });
            else
                out.push_back ({ L::Ok, "Lights: " + in.lightsDevice + " is connected.", {} });
            break;
        case 4:
        case 5:
        {
            const juce::String what = in.lightsMode == 4 ? "Art-Net" : "sACN";
            if (! in.lightsHealthy)
                out.push_back ({ L::Problem, "The lights' " + what + " isn't going out" + (in.lightsStatus.isNotEmpty() ? ": " + in.lightsStatus : juce::String()) + ".",
                                 "Is the computer on the lights' network (cable or Wi-Fi)? Check the address, or pick another output.", GigItem::Pick::LightsDevice });
            else
            {
                out.push_back ({ L::Ok, "Lights: " + in.lightsStatus + ".", {} });
                out.push_back ({ L::Advice, what + " goes out, but Hedron can't tell whether a node or desk takes it.",
                                 "Check the universe with the venue's light tech, and that a light answers before the doors open." });
            }
            break;
        }
        case 6:
            if (! in.lightsHealthy && in.lightsStatus.contains ("doesn't answer like"))
                out.push_back ({ L::Problem, "The lights' interface doesn't answer like a DMX USB Pro.",
                                 "An Enttec Open DMX cable (or a clone) looks the same to the computer: pick Open DMX for it.", GigItem::Pick::LightsDevice });
            else if (! in.lightsHealthy)
                out.push_back ({ L::Problem, "The DMX USB Pro isn't answering.", "Plug it in, then pick it here again. Or pick another device.", GigItem::Pick::LightsDevice });
            else
            {
                out.push_back ({ L::Ok, "Lights: the DMX USB Pro is connected.", {} });
                if (in.lightsStatus.contains ("stay dark"))
                    out.push_back ({ L::Advice, "The DMX USB Pro sends DMX 1-512 only: the lights patched on universe 2 (2/...) stay dark.",
                                     "Patch them on universe 1, or use the DoReMiDi box, Art-Net or sACN for both." });
            }
            break;
        default:
            if (! in.lightsHealthy)
                out.push_back ({ L::Problem, "The DMX cable isn't answering.", "Plug it in, then pick it here again. Or pick another device.", GigItem::Pick::LightsDevice });
            else
                out.push_back ({ L::Ok, "Lights: the DMX cable is connected.", {} });
            break;
    }

    // the light rig (a set can have several: each place plays with its own)
    if (in.placeRigMissing.isNotEmpty())
        out.push_back ({ L::Advice, "\"" + layout.name + "\" plays with the light rig \"" + in.placeRigMissing + "\", which this set doesn't have: the lights play as \""
                                        + in.rigName + "\".",
                         "Pick the rig for this place on the Lights tab (Patch)." });
    else if (in.rigs > 1)
        out.push_back ({ L::Ok, "Light rig: \"" + in.rigName + "\".", {} });
    if (in.lightsMode != 0 && ! in.headsNotSetUp.isEmpty())
    {
        const int n = in.headsNotSetUp.size();
        out.push_back ({ L::Advice, (n == 1 ? "The moving head " + in.headsNotSetUp[0] + " isn't set up"
                                            : "The moving heads " + in.headsNotSetUp.joinIntoString (", ") + " aren't set up") + " yet: "
                                    + (n == 1 ? "it" : "they") + " may point somewhere else than the visualizer shows.",
                         "Lights > Calibrate > Heads: Set up, about two minutes a head, with the lights on." });
    }
    if (! in.looksForOtherRigs.isEmpty())
    {
        const int n = in.looksForOtherRigs.size(), dark = in.looksDarkHere.size();
        juce::String text = juce::String (n) + (n == 1 ? " of My looks is" : " of My looks are") + " made for another rig and kept as made there: "
                          + in.looksForOtherRigs.joinIntoString (", ") + ".";
        text << (dark == 0 ? juce::String (" Here Hedron plays its own version of " + juce::String (n == 1 ? "it." : "them."))
                           : dark == n ? juce::String (n == 1 ? " It stays dark here." : " They stay dark here.")
                                       : " Dark here: " + in.looksDarkHere.joinIntoString (", ") + "; the others are Hedron's own version.");
        out.push_back ({ L::Advice, text, "Look at them on this rig (Show tab, Library) before the gig." });
    }
    if (in.rigChanged)
        // (a line to read, not a warning: changing the lights is what a band does before a gig)
        out.push_back ({ L::Ok, "The lights of \"" + in.rigName + "\" changed since the set was opened.",
                         "Lights page, Patch: Changes says what it does to the songs (parts gone dark, lights no song uses)." });

    // the engine room
    if (in.deviceOpen)
    {
        // the rate most of the files have (the first one): a single odd file (a 24 kHz voice recording) isn't what
        // the interface should be set to, and Setup is only the answer for a rate interfaces have
        const double fileRate = in.fileRates.empty() ? 0.0 : in.fileRates.front();
        auto usual = [] (double rate)
        {
            for (double r : { 44100.0, 48000.0, 88200.0, 96000.0 }) if (std::abs (r - rate) < 1.0) return true;
            return false;
        };
        const juce::String converts = " Hedron converts while it plays: it sounds the same, the computer works a little more.";
        if (fileRate > 0.0 && std::abs (fileRate - in.sampleRate) > 1.0 && in.fileRates.size() == 1)
            out.push_back ({ usual (fileRate) ? L::Advice : L::Ok, "The interface runs at " + juce::String ((int) in.sampleRate) + " Hz, files in the set are " + juce::String ((int) fileRate) + " Hz." + converts,
                             usual (fileRate) ? "If you can, set the interface to " + juce::String ((int) fileRate) + " Hz (Setup, step 1, More settings)." : juce::String() });
        else if (fileRate > 0.0 && std::abs (fileRate - in.sampleRate) > 1.0)
        {
            // files of several rates: say so; the interface's own rate being one of them is as good as it gets
            auto sorted = in.fileRates;
            std::sort (sorted.begin(), sorted.end());
            juce::StringArray rates;
            bool deviceRateToo = false;
            double better = 0.0;
            for (double r : sorted) rates.add (juce::String ((int) r));
            for (double r : in.fileRates)
            {
                deviceRateToo = deviceRateToo || std::abs (r - in.sampleRate) < 1.0;
                if (better == 0.0 && usual (r)) better = r;
            }
            const bool nothingToDo = deviceRateToo || better == 0.0;
            out.push_back ({ nothingToDo ? L::Ok : L::Advice, "The set's files have different sample rates (" + rates.joinIntoString (", ") + " Hz), the interface runs at "
                                            + juce::String ((int) in.sampleRate) + " Hz." + converts,
                             nothingToDo ? juce::String() : "If you can, set the interface to " + juce::String ((int) better) + " Hz (Setup, step 1, More settings)." });
        }
        else
            out.push_back ({ L::Ok, "Sample rate: " + juce::String ((int) in.sampleRate) + " Hz.", {} });

        const double ms = in.sampleRate > 0.0 ? 1000.0 * in.bufferSize / in.sampleRate : 0.0;
        if (in.bufferSize < 128)
            out.push_back ({ L::Advice, "The buffer is small (" + juce::String (in.bufferSize) + " samples): the sound can crackle when the computer is busy.",
                             "For a show 256 or 512 is safe, and nobody feels the difference. Change it in Setup, step 1, More settings." });
        else if (in.bufferSize > 1024)
            out.push_back ({ L::Advice, "The buffer is large (" + juce::String (in.bufferSize) + " samples): PLAY and the sample pads answer late.",
                             "256 or 512 is a good size for a show. Change it in Setup, step 1, More settings." });
        else
            out.push_back ({ L::Ok, "Buffer: " + juce::String (in.bufferSize) + " samples (" + juce::String (ms, 1) + " ms).", {} });

        if (in.cpu > 0.5)
            out.push_back ({ L::Advice, "The computer is busy: " + juce::String (juce::roundToInt (in.cpu * 100.0)) + "% of the time it has for the sound.",
                             "Close other programs, plug in the power supply, or use a bigger buffer." });
        else if (in.dropouts > 0)
            out.push_back ({ L::Advice, juce::String (in.dropouts) + (in.dropouts == 1 ? " dropout" : " dropouts") + " since the interface started.",
                             "If it crackles: a bigger buffer (512), close other programs, power supply in." });
        else
            out.push_back ({ L::Ok, "Computer load: " + juce::String (juce::roundToInt (in.cpu * 100.0)) + "%.", {} });
    }

    if (set.cues.on && in.voicesMissing > 0)
        out.push_back ({ L::Advice, juce::String (in.voicesMissing) + (in.voicesMissing == 1 ? " spoken cue hasn't" : " spoken cues haven't") + " been made yet.",
                         "Hedron makes them by itself in a moment (Spoken cues on the Set tab says how far it is)." });

    // the light show's health, as a touring lighting designer would see it: worth knowing, never a reason not to
    // play. Last, so the songs' groups end the list: the set's line first, then each song's lines under its name
    // (one line per thing, the fix on it).
    for (const auto& line : in.health.set)
        out.push_back ({ L::Advice, line.text, line.fix });
    for (const auto& song : in.health.songs)
        for (const auto& line : song.lines)
        {
            GigItem item { L::Advice, line.text, line.fix };
            item.group = song.song;
            out.push_back (item);
        }
    return out;
}

juce::String gigPickText (GigItem::Pick p)
{
    switch (p)
    {
        case GigItem::Pick::TrackDevice:
        case GigItem::Pick::LightsDevice: return "Pick the device...";
        case GigItem::Pick::PadInput:     return "Pick the input...";
        case GigItem::Pick::Place:        return "Pick the place...";
        case GigItem::Pick::EditPlace:    return "Change the place...";
        case GigItem::Pick::Setup:        return "Open Setup";
        case GigItem::Pick::FindFiles:    return "Find missing files...";
        case GigItem::Pick::None:         break;
    }
    return {};
}

std::vector<GigItem> gigSorted (std::vector<GigItem> items)
{
    std::stable_sort (items.begin(), items.end(), [] (const GigItem& a, const GigItem& b) { return (int) a.level > (int) b.level; });
    return items;
}

bool gigAllGood (const std::vector<GigItem>& items)
{
    for (const auto& i : items) if (i.level != GigItem::Level::Ok) return false;
    return true;
}

int gigProblems (const std::vector<GigItem>& items)
{
    int n = 0;
    for (const auto& i : items) if (i.level == GigItem::Level::Problem) ++n;
    return n;
}

juce::String gigFingerprint (const std::vector<GigItem>& items)
{
    juce::String s;
    for (const auto& i : items) if (i.level == GigItem::Level::Problem) s << i.text << "\n";
    return s;
}

//==============================================================================
void SafetyLimiter::prepare (double sampleRate)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    length = juce::jlimit (8, (int) kMax, juce::roundToInt (0.0015 * sr));
    release = (float) (1.0 - std::exp (-1.0 / (0.1 * sr)));
    held.fill (0.0f);
    need.fill (1.0f);
    at = hold = 0;
    gain = target = lowest = 1.0f;
    slope = 0.0f;
}

void SafetyLimiter::process (float* data, int numSamples, bool on)
{
    const int L = length;
    for (int i = 0; i < numSamples; ++i)
    {
        // the sample that comes out now went in L samples ago; the new one takes its place
        const float in = data[i];
        const float out = held[(size_t) at];
        const float a = std::abs (in);
        const float r = on && a > ceiling ? ceiling / a : 1.0f;
        held[(size_t) at] = in;
        need[(size_t) at] = r;
        if (++at >= L) at = 0;

        // a peak came in: be down at its gain by the time it comes out (L samples from now), and stay there until then
        if (r < 1.0f && r <= target)
        {
            target = r;
            hold = L;
            slope = juce::jmax (slope, (gain - target) / (float) L);
        }
        if (gain > target) gain = juce::jmax (target, gain - slope);
        else
        {
            slope = 0.0f;
            if (gain < target) gain = juce::jmin (target, gain + (1.0f - gain) * release);
        }
        if (gain < lowest) lowest = gain;
        data[i] = juce::jlimit (-ceiling, ceiling, out * gain);

        // the peak is out: the deepest one still on its way decides from here
        if (hold > 0 && --hold == 0)
        {
            float lowestNeed = 1.0f;
            int age = 0;   // of the newest sample that needs it
            for (int k = 0; k < L; ++k)
            {
                int idx = at - 1 - k;
                if (idx < 0) idx += L;
                if (need[(size_t) idx] < lowestNeed) { lowestNeed = need[(size_t) idx]; age = k; }
            }
            target = lowestNeed;
            hold = lowestNeed < 1.0f ? L - age : 0;
            if (gain > target) slope = juce::jmax (slope, (gain - target) / (float) juce::jmax (1, hold));
        }
    }
}

double BlockClock::next (double measuredMs, double blockMs)
{
    const double predicted = time + blockMs;
    if (! started || std::abs (measuredMs - predicted) > 50.0)
    {
        started = true;
        time = measuredMs;
    }
    else
        time = predicted + 0.05 * (measuredMs - predicted);
    return time;
}

} // namespace sl::app
