#include "AppReport.h"

namespace sl::app
{

bool isSecretSetting (const juce::String& name)
{
    const auto n = name.toLowerCase().removeCharacters (" _-.");
    for (const char* word : { "licen", "token", "password", "passwd", "passphrase", "secret", "apikey", "accesskey", "privatekey",
                              "credential", "gumroad", "auth", "cookie" })
        if (n.contains (word)) return true;
    return false;
}

bool looksLikeLicenceKey (const juce::String& value)
{
    // Gumroad's: four groups of eight letters and digits; others alike (at least three groups of four or more)
    const auto v = value.trim();
    if (v.length() < 14 || v.length() > 80 || v.containsAnyOf (" \t\r\n")) return false;
    auto groups = juce::StringArray::fromTokens (v, "-", {});
    if (groups.size() < 3) return false;
    bool digit = false;
    for (const auto& g : groups)
    {
        if (g.length() < 4 || ! g.containsOnly ("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz")) return false;
        digit = digit || g.containsAnyOf ("0123456789");
    }
    return digit;   // ("Rehearsal-Room-Left" is a name, not a key)
}

namespace
{
    /** A JSON value without its secret members (and values), at any depth. changed: something was taken out. */
    juce::var withoutSecrets (const juce::var& v, bool& changed)
    {
        if (auto* o = v.getDynamicObject())
        {
            auto* out = new juce::DynamicObject();
            for (const auto& p : o->getProperties())
            {
                if (isSecretSetting (p.name.toString()) || (p.value.isString() && looksLikeLicenceKey (p.value.toString()))) { changed = true; continue; }
                out->setProperty (p.name, withoutSecrets (p.value, changed));
            }
            return juce::var (out);
        }
        if (const auto* a = v.getArray())
        {
            juce::Array<juce::var> out;
            for (const auto& e : *a)
            {
                if (e.isString() && looksLikeLicenceKey (e.toString())) { changed = true; continue; }
                out.add (withoutSecrets (e, changed));
            }
            return out;
        }
        return v;
    }
}

juce::String settingsForReport (const juce::StringPairArray& values)
{
    juce::XmlElement root ("PROPERTIES");
    for (int i = 0; i < values.size(); ++i)
    {
        const auto name = values.getAllKeys()[i];
        auto value = values.getAllValues()[i];
        if (isSecretSetting (name) || looksLikeLicenceKey (value)) continue;
        if (const auto t = value.trimStart(); t.startsWithChar ('{') || t.startsWithChar ('['))
        {
            const auto parsed = juce::JSON::parse (value);
            bool changed = false;
            const auto clean = parsed.isObject() || parsed.isArray() ? withoutSecrets (parsed, changed) : parsed;
            if (changed) value = juce::JSON::toString (clean, true);
        }
        auto* e = root.createNewChildElement ("VALUE");
        e->setAttribute ("name", name);
        e->setAttribute ("val", value);
    }
    return root.toString();
}

juce::String reportFileName (juce::Time t)
{
    return "Hedron report " + t.formatted ("%Y-%m-%d %H-%M") + ".zip";
}

bool writeReport (const ReportParts& parts, const juce::File& zip, juce::String& error)
{
    const auto folder = zip.getFileNameWithoutExtension() + "/";
    const auto now = juce::Time::getCurrentTime();
    juce::ZipFile::Builder builder;
    auto text = [&] (const juce::String& path, const juce::String& t)
    {
        builder.addEntry (new juce::MemoryInputStream (t.toRawUTF8(), t.getNumBytesAsUTF8(), true), 9, folder + path, now);
    };
    text ("Report.txt", parts.info);
    if (parts.setName.isNotEmpty() && parts.setText.isNotEmpty()) text (juce::File::createLegalFileName (parts.setName), parts.setText);
    for (const auto& [name, t] : parts.settings) text ("Settings/" + juce::File::createLegalFileName (name), t);
    for (const auto& log : parts.logs)
    {
        if (! log.existsAsFile()) continue;
        juce::FileInputStream in (log);
        if (! in.openedOk()) continue;
        const auto size = in.getTotalLength();
        if (size > kReportLogBytes) in.setPosition (size - kReportLogBytes);
        juce::MemoryBlock block;
        in.readIntoMemoryBlock (block);
        builder.addEntry (new juce::MemoryInputStream (block, true), 9, folder + "Logs/" + log.getFileName(), log.getLastModificationTime());
    }

    const auto part = zip.getSiblingFile (zip.getFileName() + ".part");
    part.deleteFile();
    bool ok = false;
    {
        juce::FileOutputStream out (part);
        if (! out.openedOk()) { error = "Hedron can't write in " + zip.getParentDirectory().getFullPathName() + " (is it read-only, or full?)"; return false; }
        ok = builder.writeToStream (out, nullptr);
        out.flush();
        ok = ok && ! out.getStatus().failed();
    }
    if (! ok) { part.deleteFile(); error = "The report couldn't be written to " + zip.getParentDirectory().getFullPathName() + " (is the disk full?)"; return false; }
    zip.deleteFile();
    if (! part.moveFileTo (zip)) { part.deleteFile(); error = "The report couldn't be named " + zip.getFileName(); return false; }
    return true;
}

} // namespace sl::app
