#pragma once

#include <juce_core/juce_core.h>

namespace sl
{

/** Reading a published build's release notes (the body of its release on the releases page).

    A release either carries the built zips (the updater installs them itself) or, for the builds that are sold, only
    the notes and a line "Get it: <address>" with the page where the build is downloaded (the shop). */
namespace releasenotes
{
    /** The "Get it:" address, empty when the notes have none. */
    inline juce::String getItUrl (const juce::String& body)
    {
        juce::StringArray lines;
        lines.addLines (body);
        for (const auto& l : lines)
            if (l.trimStart().startsWithIgnoreCase ("Get it:"))
            {
                const auto url = l.fromFirstOccurrenceOf (":", false, false).trim();
                if (url.startsWith ("https://")) return url;
            }
        return {};
    }

    /** What's new, as plain text: without the page's own HTML (the ASIO logo's <img> line), the "Get it:" line and the
        "Commit:" line (which the publish script reads back). */
    inline juce::String whatsNew (const juce::String& body)
    {
        juce::StringArray lines;
        lines.addLines (body);
        for (int i = lines.size(); --i >= 0;)
        {
            const auto l = lines[i].trimStart();
            if (l.startsWith ("<") || l.startsWithIgnoreCase ("Get it:") || l.startsWith ("Commit:")) lines.remove (i);
        }
        return lines.joinIntoString ("\n").trim();
    }
}

} // namespace sl
