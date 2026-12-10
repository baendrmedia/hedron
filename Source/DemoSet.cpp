#include "DemoSet.h"
#include "AppLogic.h"
#include "BinaryData.h"

namespace sl::app
{

namespace
{
std::function<bool (const juce::String&, juce::MemoryBlock&)>& demoMedia()
{
    static std::function<bool (const juce::String&, juce::MemoryBlock&)> source;
    return source;
}
}

juce::String demoSetText()
{
    int size = 0;
    if (const auto* data = BinaryData::getNamedResource ("Hedron_demo_hedronset", size))
        return juce::String::fromUTF8 (data, size);
    return {};
}

void setDemoMedia (std::function<bool (const juce::String&, juce::MemoryBlock&)> source)
{
    demoMedia() = std::move (source);
}

bool writeDemoMedia (const ShowSet& demo, const juce::File& media, juce::String& error)
{
    juce::StringArray names;
    for (const auto& t : demo.tracks)
        for (const auto& c : t.clips)
            if (c.file.startsWith ("Media/")) names.addIfNotAlreadyThere (c.file.fromFirstOccurrenceOf ("Media/", false, false));
    for (const auto& name : names)
    {
        const auto f = media.getChildFile (name);
        if (f.existsAsFile()) continue;
        juce::MemoryBlock data;
        if (! demoMedia() || ! demoMedia() (name, data) || data.isEmpty())
        {
            error = "The demo's audio \"" + name + "\" isn't in this build of Hedron.";
            return false;
        }
        media.createDirectory();
        const auto part = f.getSiblingFile (f.getFileName() + ".part");
        if (! part.replaceWithData (data.getData(), data.getSize()) || ! part.moveFileTo (f))
        {
            part.deleteFile();
            error = "Hedron couldn't write " + f.getFullPathName() + ".";
            return false;
        }
    }
    return true;
}

juce::File prepareDemo (const juce::File& folder, juce::String& error)
{
    const auto text = demoSetText();
    if (text.isEmpty()) { error = "This build of Hedron has no demo in it."; return {}; }
    const auto file = folder.getChildFile ("Hedron demo.hedronset");
    ShowSet demo;
    if (! setFromText (text, file, demo, error)) return {};
    if (! folder.createDirectory()) { error = "Hedron couldn't make the folder " + folder.getFullPathName() + "."; return {}; }
    if (! writeDemoMedia (demo, folder.getChildFile ("Media"), error)) return {};
    if (file.existsAsFile()) return file;   // (a demo the user changed and saved stays as it is)
    if (! writeSetText (text, file, error, false)) return {};
    return file;
}

} // namespace sl::app
