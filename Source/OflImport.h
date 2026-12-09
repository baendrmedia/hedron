#pragma once

#include "Model.h"

namespace sl
{

/** Fixture definitions from the Open Fixture Library (open-fixture-library.org, a free community database):
    one fixture's JSON and one of its DMX modes become a Hedron fixture type. Pure translation, no network. */
namespace ofl
{
    struct ModeInfo { juce::String name, shortName; int channels = 0; };

    /** The fixture's modes, as the manual names them ("9-channel", "14-channel"...). */
    std::vector<ModeInfo> modes (const juce::var& fixture);

    /** The type for one mode. notes collects channels worth checking against the manual (shared dimmer/strobe,
        channels Hedron doesn't know). */
    FixtureType toFixtureType (const juce::var& fixture, int modeIndex, const juce::String& manufacturerName,
                               juce::StringArray* notes = nullptr);
}

} // namespace sl
