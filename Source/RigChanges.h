#pragma once

#include "Model.h"

namespace sl
{

/** What changed in a rig since it was last looked at (the set opened, or "Got it" on the Patch page), and what it does
    to the songs: lights gone, new, of another type, at another address, counted as another kind of light, a moving
    head to aim again; the song parts that went dark or lost light; the new lights no part lights yet. */
struct RigChanges
{
    juce::StringArray lights;   // one line each: "Gone: Head L, Head R (lit in 14 song parts)."
    juce::StringArray songs;    // one line per song with parts that changed: "Redshift: Chorus and Bridge are dark now."
    bool empty() const { return lights.isEmpty() && songs.isEmpty(); }
    int count() const { return lights.size() + songs.size(); }
};

/** A rig's lights in a few words, to tell quickly whether it changed in a way RigChanges would mention (names, types,
    addresses, kinds and sides of the lights). */
juce::String rigSignature (const std::vector<FixtureType>&, const std::vector<Fixture>&);
inline juce::String rigSignature (const Rig& r) { return rigSignature (r.types, r.fixtures); }

/** The rig in use now against `before` (the same rig as it was): the lines to show. Builds the looks for `before` once,
    so it's for a sheet, not for every picture. */
RigChanges rigChanges (const Show& now, const Rig& before);

/** The lights a look lights on the show's rig in use, by index (a dimmer up with a colour, a colour on a light without
    a dimmer, or anything moving). */
std::vector<int> litLights (const Show&, const Preset&);

/** The song parts whose look lights any of these lights, as "song index, part index". */
std::vector<std::pair<int, int>> partsLighting (const Show&, const std::vector<int>& lights);

/** The rig in use as a page for the venue's light tech, to print or send: each light's name, type, channel mode, DMX
    universe and addresses, groups, and whether it's the band's own gear. HTML, plain. */
juce::String patchSheetHtml (const Show&, const juce::String& title);

} // namespace sl
