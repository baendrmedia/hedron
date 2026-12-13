#include "RigChanges.h"
#include <set>

namespace sl
{

namespace
{
    const FixtureType* typeIn (const std::vector<FixtureType>& types, const Fixture& f)
    {
        return juce::isPositiveAndBelow (f.typeIndex, (int) types.size()) ? &types[(size_t) f.typeIndex] : nullptr;
    }

    juce::String kindAndSide (const Fixture& f, const FixtureType* t)
    {
        const auto role = effectiveRole (f, t);
        const char side = fixtureSide (f);
        return roleWord (role) + (role == FixtureRole::Centre || side == 'C' ? juce::String() : " " + juce::String::charToString (side));
    }

    bool isHead (const FixtureType* t) { return t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0; }

    /** "Par 1", "Par 1 and Par 2", "Par 1, Par 2 and Par 3". */
    juce::String andList (const juce::StringArray& names)
    {
        if (names.size() <= 1) return names.joinIntoString ("");
        juce::StringArray first (names);
        const auto last = first[first.size() - 1];
        first.remove (first.size() - 1);
        return first.joinIntoString (", ") + " and " + last;
    }

    juce::String parts (int n) { return juce::String (n) + (n == 1 ? " song part" : " song parts"); }

    juce::String partName (const SongPart& p, int index) { return p.label.isNotEmpty() ? p.label : "part " + juce::String (index + 1); }

    std::set<juce::String> litNames (const Show& s, const Preset& p)
    {
        std::set<juce::String> names;
        for (int i : litLights (s, p)) names.insert (s.fixtures[(size_t) i].name);
        return names;
    }
}

juce::String rigSignature (const std::vector<FixtureType>& types, const std::vector<Fixture>& fixtures)
{
    juce::String text;
    for (const auto& f : fixtures)
    {
        const auto* t = typeIn (types, f);
        text << f.name << "|" << (t != nullptr ? t->name + ":" + t->channelListString() : juce::String ("-")) << "|" << f.addressText()
             << "|" << kindAndSide (f, t) << ";";
    }
    return juce::String::toHexString (text.hashCode64());
}

std::vector<int> litLights (const Show& s, const Preset& p)
{
    std::vector<int> lit;
    for (size_t i = 0; i < s.fixtures.size(); ++i)
    {
        const auto& f = s.fixtures[i];
        const auto* t = s.typeOf (f);
        const int first = f.firstChannel();
        if (t == nullptr || first < 0 || first + t->numChannels() > kChannels) continue;
        bool moves = false, hasDim = false, dimOn = false, hasColour = false, colour = false;
        for (int c = 0; c < t->numChannels(); ++c)
        {
            const auto k = t->channels[(size_t) c];
            const auto v = p.values[(size_t) (first + c)];
            const auto& fx = p.fx[(size_t) (first + c)];
            const bool on = v > 0 || (fx.shape != FxShape::None && fx.high > 0);
            if (k == ChannelKind::Dimmer || isColourKind (k)) moves = moves || fx.shape != FxShape::None;
            if (k == ChannelKind::Dimmer) { hasDim = true; dimOn = dimOn || on; }
            if (isColourKind (k) || k == ChannelKind::ColorWheel) { hasColour = true; colour = colour || on || k == ChannelKind::ColorWheel; }
        }
        if ((moves && (dimOn || ! hasDim)) || (hasDim && dimOn && (colour || ! hasColour)) || (! hasDim && hasColour && colour))
            lit.push_back ((int) i);
    }
    return lit;
}

std::vector<std::pair<int, int>> partsLighting (const Show& s, const std::vector<int>& lights)
{
    std::vector<std::pair<int, int>> found;
    std::map<int, bool> byLook;   // (a look many parts use is looked at once)
    for (int si = 0; si < (int) s.songs.size(); ++si)
        for (int pi = 0; pi < (int) s.songs[(size_t) si].parts.size(); ++pi)
        {
            const int look = s.presetForPart (si, pi);
            if (look < 0 || look >= (int) s.presets.size()) continue;
            auto it = byLook.find (look);
            if (it == byLook.end())
            {
                const auto lit = litLights (s, s.presets[(size_t) look]);
                const bool any = std::any_of (lights.begin(), lights.end(), [&lit] (int l) { return std::find (lit.begin(), lit.end(), l) != lit.end(); });
                it = byLook.emplace (look, any).first;
            }
            if (it->second) found.push_back ({ si, pi });
        }
    return found;
}

RigChanges rigChanges (const Show& now, const Rig& before)
{
    RigChanges out;
    if (rigSignature (before) == rigSignature (now.types, now.fixtures)) return out;

    // the same show on the rig as it was: its looks built for those lights
    Show then = now;
    then.types = before.types;
    then.fixtures = before.fixtures;
    if (then.types.empty()) then.types = Show::builtinTypes();
    then.rebuildFactoryLooks();

    auto indexIn = [] (const std::vector<Fixture>& list, const juce::String& name)
    {
        for (size_t i = 0; i < list.size(); ++i) if (list[i].name == name) return (int) i;
        return -1;
    };

    // the lights
    juce::StringArray gone, added;
    std::vector<int> goneThen, addedNow;
    for (int i = 0; i < (int) then.fixtures.size(); ++i)
        if (indexIn (now.fixtures, then.fixtures[(size_t) i].name) < 0) { gone.add (then.fixtures[(size_t) i].name); goneThen.push_back (i); }
    for (int i = 0; i < (int) now.fixtures.size(); ++i)
        if (indexIn (then.fixtures, now.fixtures[(size_t) i].name) < 0) { added.add (now.fixtures[(size_t) i].name); addedNow.push_back (i); }
    if (! gone.isEmpty())
    {
        const int n = (int) partsLighting (then, goneThen).size();
        out.lights.add ("Gone: " + andList (gone) + (n > 0 ? " (lit in " + parts (n) + ")." : juce::String (".")));
    }
    if (! added.isEmpty())
    {
        juce::StringArray none, some;
        for (int i : addedNow)
            (partsLighting (now, { i }).empty() ? none : some).add (now.fixtures[(size_t) i].name);
        juce::String line = "New: " + andList (added) + ".";
        if (! some.isEmpty()) line << " " << andList (some) << (some.size() == 1 ? " lights" : " light") << " up in the songs' looks.";
        if (! none.isEmpty()) line << " No song part lights " << andList (none) << " yet.";
        out.lights.add (line);
    }
    for (const auto& f : now.fixtures)
    {
        const int b = indexIn (then.fixtures, f.name);
        if (b < 0) continue;
        const auto& was = then.fixtures[(size_t) b];
        const auto* tNow = now.typeOf (f);
        const auto* tWas = then.typeOf (was);
        const auto typeNow = tNow != nullptr ? tNow->name : juce::String ("-"), typeWas = tWas != nullptr ? tWas->name : juce::String ("-");
        const bool otherType = typeNow != typeWas || (tNow != nullptr && tWas != nullptr && tNow->channelListString() != tWas->channelListString());
        if (otherType)
        {
            juce::String line = f.name + "'s type is " + typeNow + " now (was " + typeWas + ").";
            if (isHead (tNow) && isHead (tWas) && ! f.aims.empty())
            {
                juce::StringArray positions;
                for (const auto& [name, aim] : f.aims) positions.add (name);
                line << " Another kind of head points differently: aim it again for " << andList (positions) << " (Lights > Calibrate).";
            }
            out.lights.add (line);
        }
        if (f.addressText() != was.addressText())
            out.lights.add (f.name + ": DMX " + f.addressText() + " now (was " + was.addressText() + "). Set its display to d"
                            + juce::String (f.address).paddedLeft ('0', 3) + (f.universe > 1 ? " on universe " + juce::String (f.universe) : juce::String()) + ".");
        const auto kindNow = kindAndSide (f, tNow), kindWas = kindAndSide (was, tWas);
        if (kindNow != kindWas)
            out.lights.add (f.name + " counts as " + kindNow + " now (was " + kindWas + "): the looks light it as one.");
    }

    // the songs: parts that went dark, and parts that lost light
    for (int si = 0; si < (int) now.songs.size(); ++si)
    {
        const auto& song = now.songs[(size_t) si];
        juce::StringArray dark, less;
        std::map<int, std::pair<int, int>> byLook;   // look -> lit then, lit now
        for (int pi = 0; pi < (int) song.parts.size(); ++pi)
        {
            const int look = now.presetForPart (si, pi);
            if (look < 0 || look >= (int) now.presets.size() || look >= (int) then.presets.size()) continue;
            auto it = byLook.find (look);
            if (it == byLook.end())
                it = byLook.emplace (look, std::pair ((int) litNames (then, then.presets[(size_t) look]).size(),
                                                      (int) litNames (now, now.presets[(size_t) look]).size())).first;
            const auto [was, is] = it->second;
            const auto name = partName (song.parts[(size_t) pi], pi);
            if (was > 0 && is == 0) dark.addIfNotAlreadyThere (name);
            else if (is < was) less.addIfNotAlreadyThere (name + " (" + juce::String (is) + " of " + juce::String (was) + " lights)");
        }
        if (dark.isEmpty() && less.isEmpty()) continue;
        juce::String line = (song.name.isNotEmpty() ? song.name : "Song " + juce::String (si + 1)) + ": ";
        if (! dark.isEmpty()) line << andList (dark) << (dark.size() == 1 ? " is" : " are") << " dark now" << (less.isEmpty() ? "." : "; ");
        if (! less.isEmpty()) line << "fewer lights in " << andList (less) << ".";
        out.songs.add (line);
    }
    return out;
}

juce::String patchSheetHtml (const Show& s, const juce::String& title)
{
    auto esc = [] (const juce::String& t) { return t.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;"); };
    juce::String h;
    h << "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>" << esc (title) << "</title>\n"
      << "<style>body{font-family:Helvetica,Arial,sans-serif;margin:24px;color:#111}h1{font-size:20px;margin:0 0 4px}"
      << "p{margin:0 0 16px;color:#555}table{border-collapse:collapse;width:100%;font-size:13px}"
      << "th,td{border:1px solid #bbb;padding:5px 8px;text-align:left;vertical-align:top}th{background:#eee}"
      << "td.n{text-align:right;white-space:nowrap}</style></head><body>\n";
    h << "<h1>" << esc (title) << "</h1>\n<p>Rig \"" << esc (s.rigName()) << "\", " << (int) s.fixtures.size()
      << (s.fixtures.size() == 1 ? " light" : " lights") << ". Made by Hedron on " << juce::Time::getCurrentTime().toString (true, false) << ".</p>\n";
    h << "<table><tr><th>#</th><th>Light</th><th>Type</th><th>Mode</th><th>Universe</th><th>DMX</th><th>Groups</th><th>Ours</th></tr>\n";
    for (int i = 0; i < (int) s.fixtures.size(); ++i)
    {
        const auto& f = s.fixtures[(size_t) i];
        const auto* t = s.typeOf (f);
        const int n = t != nullptr ? t->numChannels() : 0;
        juce::StringArray groups;
        for (int g = 0; g < (int) s.groups.size(); ++g)
        {
            const auto in = s.groupLights (g);
            if (std::find (in.begin(), in.end(), i) != in.end()) groups.add (s.groups[(size_t) g].name);
        }
        h << "<tr><td class=\"n\">" << (i + 1) << "</td><td>" << esc (f.name) << "</td><td>" << esc (t != nullptr ? t->name : juce::String ("-"))
          << "</td><td>" << n << "-channel" << (t != nullptr ? ": " + esc (t->channelListString()) : juce::String())
          << "</td><td class=\"n\">" << f.universe << "</td><td class=\"n\">" << f.address << (n > 1 ? "-" + juce::String (f.address + n - 1) : juce::String())
          << "</td><td>" << esc (groups.joinIntoString (", ")) << "</td><td>" << (f.travels ? "ours" : "") << "</td></tr>\n";
    }
    h << "</table>\n</body></html>\n";
    return h;
}

} // namespace sl
