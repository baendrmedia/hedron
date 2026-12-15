#pragma once

#include "UiCommon.h"
#include "OflImport.h"

namespace sl::ui
{

/** The Open Fixture Library (open-fixture-library.org, a free community database of lights), as the tube's Library sheet
    reads it (TubePatchSheets.cpp): the lights there are, and one light's definition. Needs internet the first time
    for what isn't built in; the list and every fixture opened are kept, so it works offline afterwards. */
struct FixtureLibrary
{
    /** One light of the library: "<maker>/<file>", the maker's name, the model's. */
    struct Entry { juce::String key, manufacturer, model; };
    /** The library's lights, sorted (the built-in ones and the newer ones online, fetched at most every two weeks);
        about: "1234 lights (built in, ...)". It reads files and may go online: call it on a thread. */
    static std::vector<Entry> readIndex (juce::String& about);
    /** One light's definition (kept, built in, or fetched and kept); void when it can't be had. Call it on a thread. */
    static juce::var readFixture (const Entry&);

private:
    static juce::File cacheDir();
};

/** What a channel kind does, in a few words ("Strobe  -  strobe / shutter"). */
juce::String kindDescription (ChannelKind);

} // namespace sl::ui
