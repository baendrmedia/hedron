#pragma once

#include "TubePages.h"
#include <optional>

/** The Lights page's Patch section (TubePatch.cpp) and its sheets (TubePatchSheets.cpp): what they share. */
namespace sl::tube::patch
{

/** What the Patch section keeps for itself and its sheets: the lights that are picked, and the add form as it was
    left (its type, how many, the address typed, the name). */
struct Shared
{
    std::vector<int> sel;               // the picked lights, by their place in the show's list
    int addType = -1;                   // the type to add (-1: the plain RGB par, when the show has it)
    int addCount = 1;
    int addAddress = 0;                 // 0: the next free one
    juce::String addName;               // empty: named after the type
    bool groupView = false;             // the list shows the groups (else the lights)
    juce::String group;                 // the picked group, by name (the band's own or one made from the kinds of lights)
};

/** Add lights: find the type (the show's, the library, a photo of its DMX chart, or by its channel count), how many,
    from which address, their name. */
void openAdd (Frontend&, Shared&);
/** The Open Fixture Library: search, pick a light and its mode; Use takes it to the type sheet as a new type. */
void openLibrary (Frontend&, Shared&);
/** The library to find the model of lights there are (Replace with another model): Use hands the light and mode over. */
void openLibrary (Frontend&, std::function<void (const FixtureType&)> use);
/** Replace with another model: the show's models (and the library) to pick from for these lights, what they keep (name,
    DMX address, groups, pads, aims, looks), where they go; Replace does it. fromLibrary: a model from the library, picked. */
void openReplace (Frontend&, std::vector<int> lights, std::optional<FixtureType> fromLibrary = {});
/** These lights are of this model from now on (Show::replaceModel; a model from the library is added to the show), as one
    undo step; a light that moved along to a free address, or found no room, is said. True when anything changed. */
bool replaceModel (Frontend&, const std::vector<int>& lights, const FixtureType& model);
/** A fixture type's channels in DMX order, its name and shape: changed, saved as a new one, or deleted. fresh: a
    type that isn't in the show yet (from the library, or a blank one); note: what to say first. */
void openType (Frontend&, Shared&, int typeIndex, const FixtureType* fresh = nullptr, const juce::String& note = {});
/** A new rig (empty, a copy of the one in use, or only the band's own gear), or the one in use renamed. */
void openRigName (Frontend&, Shared&, bool rename);
/** A new group of the picked lights, or the picked group (one of the band's, by index) renamed. */
void openGroupName (Frontend&, Shared&, int renameGroup = -1);
/** What the changes to the rig in use do to the songs, since the set was opened (or Got it): lights gone, new, of
    another type or address, heads to aim again, song parts gone dark. Got it makes the rig as it is the new start. */
void openChanges (Frontend&, Shared&);
/** A photo of the light's DMX chart: the file chooser, then the chart reader's sheet (the photo beside a row per
    channel, to check before the type is added). */
void openChart (Frontend&, Shared&);
/** The chart reader on this photo (dropped on the Patch section). */
void openChartFile (Frontend&, Shared&, const juce::File&);
/** The files the chart reader takes (pictures; PDFs on the Mac). */
bool takesChartFile (const juce::File&);
/** Replaces the show with the demo rig (asked first when there are lights). */
void loadDemo (Frontend&, Shared&);

/** The show's types in the order to offer them: the cheap LED pars' usual modes, the other built-in lights, the
    set's own; -1 between the groups. */
std::vector<int> typeOrder (const Show&);
/** "1 Dimmer, 2 Red, 3 Green, 4 Blue. Set the light to its 4-channel mode (4CH, the manual says how)." */
juce::String channelsText (const Show&, int typeIndex);
/** The light's name for a type: a par is a "Par", anything else is named after its type. */
juce::String nameFor (const FixtureType&);

}
