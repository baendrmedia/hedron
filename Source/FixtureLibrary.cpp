#include "FixtureLibrary.h"
#include "BinaryData.h"

namespace sl::ui
{

namespace
{
    constexpr const char* treeUrl = "https://api.github.com/repos/OpenLightingProject/open-fixture-library/git/trees/master?recursive=1";
    constexpr const char* rawBase = "https://raw.githubusercontent.com/OpenLightingProject/open-fixture-library/master/";

    juce::String fetch (const juce::String& url)
    {
        int status = 0;
        auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                           .withConnectionTimeoutMs (10000)
                           .withStatusCode (&status)
                           .withExtraHeaders ("User-Agent: Hedron");
        std::unique_ptr<juce::InputStream> in (juce::URL (url).createInputStream (options));
        if (in == nullptr || status >= 400) return {};
        return in->readEntireStreamAsString();
    }

    /** The library built into Hedron (Open Fixture Library, MIT licence): works without internet. */
    juce::ZipFile& builtIn()
    {
        static juce::ZipFile zip (new juce::MemoryInputStream (BinaryData::fixturelibrary_zip, (size_t) BinaryData::fixturelibrary_zipSize, false), true);
        return zip;
    }

    juce::String builtInFile (const juce::String& name)
    {
        auto& zip = builtIn();
        if (auto* e = zip.getEntry (name))
            if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*e)); in != nullptr)
                return in->readEntireStreamAsString();
        return {};
    }

    juce::String readable (const juce::String& fileName)
    {
        // "mini-moving-head-lm70s" -> "Mini Moving Head Lm70s" (the real name comes with the fixture's file)
        auto words = juce::StringArray::fromTokens (fileName, "-", "");
        for (auto& w : words) w = w.substring (0, 1).toUpperCase() + w.substring (1);
        return words.joinIntoString (" ");
    }
}

juce::File FixtureLibrary::cacheDir()
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Application Support/Hedron/Fixture library" : "Hedron/Fixture library");
    d.createDirectory();
    return d;
}

std::vector<FixtureLibrary::Entry> FixtureLibrary::readIndex (juce::String& about)
{
    {
        // the built-in library first: no internet needed
        juce::StringArray keys;
        for (int i = 0; i < builtIn().getNumEntries(); ++i)
        {
            const auto name = builtIn().getEntry (i)->filename.replaceCharacter ('\\', '/');
            if (name.endsWith (".json") && name.containsChar ('/'))
                keys.add (name.dropLastCharacters (5));
        }
        const auto version = builtInFile ("VERSION.txt").trim();
        juce::String makers = builtInFile ("manufacturers.json");

        // lights added online since this Hedron was built (fetched before, or now, at most every two weeks)
        auto dir = cacheDir();
        auto indexFile = dir.getChildFile ("index.json"), makersFile = dir.getChildFile ("manufacturers.json");
        const bool fresh = indexFile.existsAsFile()
                        && indexFile.getLastModificationTime() > juce::Time::getCurrentTime() - juce::RelativeTime::days (14);
        if (! fresh)
        {
            const auto tree = juce::JSON::parse (fetch (treeUrl));
            juce::Array<juce::var> online;
            if (auto* arr = tree["tree"].getArray())
                for (auto& e : *arr)
                {
                    const auto path = e["path"].toString();
                    if (path.startsWith ("fixtures/") && path.endsWith (".json") && path.retainCharacters ("/").length() == 2)
                        online.add (path.fromFirstOccurrenceOf ("fixtures/", false, false).dropLastCharacters (5));
                }
            if (! online.isEmpty())
            {
                indexFile.replaceWithText (juce::JSON::toString (juce::var (online)));
                const auto m = fetch (juce::String (rawBase) + "fixtures/manufacturers.json");
                if (m.isNotEmpty()) makersFile.replaceWithText (m);
            }
        }
        int added = 0;
        const auto cached = juce::JSON::parse (indexFile.loadFileAsString());   // keep it alive while reading its array
        if (auto* arr = cached.getArray())
            for (auto& k : *arr)
                if (! keys.contains (k.toString())) { keys.add (k.toString()); ++added; }
        if (makersFile.existsAsFile()) makers = makersFile.loadFileAsString();

        std::vector<Entry> entries;
        const auto mv = juce::JSON::parse (makers);
        keys.sort (true);
        for (auto& key : keys)
        {
            const auto man = key.upToFirstOccurrenceOf ("/", false, false);
            const auto manName = mv[juce::Identifier (man)]["name"].toString();
            entries.push_back ({ key, manName.isNotEmpty() ? manName : readable (man), readable (key.fromFirstOccurrenceOf ("/", false, false)) });
        }

        about = juce::String ((int) entries.size()) + " lights (built in, library of " + version + ")"
                + (added > 0 ? ", " + juce::String (added) + " newer ones online" : juce::String());
        return entries;
    }
}

juce::var FixtureLibrary::readFixture (const Entry& e)
{
    auto file = cacheDir().getChildFile (e.key + ".json");
    juce::String text = file.loadFileAsString();
    if (text.isEmpty()) text = builtInFile (e.key + ".json");
    if (text.isEmpty())
    {
        text = fetch (juce::String (rawBase) + "fixtures/" + e.key + ".json");
        if (text.isNotEmpty()) { file.getParentDirectory().createDirectory(); file.replaceWithText (text); }
    }
    return juce::JSON::parse (text);
}

/** What a channel kind does, in a few words (the patch's channel list). */
juce::String kindDescription (ChannelKind k)
{
    static const std::map<juce::String, juce::String> d {
        { "Generic", "anything else (stays 0)" },
        { "Dimmer", "brightness" },
        { "Red", "red" },
        { "Green", "green" },
        { "Blue", "blue" },
        { "White", "white" },
        { "Amber", "amber" },
        { "UV", "ultraviolet" },
        { "Strobe", "strobe / shutter" },
        { "Pan", "turn left/right" },
        { "PanFine", "pan, fine (16 bit)" },
        { "Tilt", "tilt up/down" },
        { "TiltFine", "tilt, fine (16 bit)" },
        { "ColorWheel", "colour wheel" },
        { "Gobo", "gobo wheel" },
        { "Speed", "movement / effect speed" },
        { "Haze", "haze / fog output" },
        { "Fan", "fan" },
        { "Program", "program / mode / macro (0 = DMX)" },
        { "Prism", "prism" }
    };
    const auto n = kindName (k);
    auto it = d.find (n);
    return it != d.end() ? n + "  -  " + it->second : n;
}

} // namespace sl::ui
