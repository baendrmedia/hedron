#pragma once

#include <juce_core/juce_core.h>

#include <utility>
#include <vector>

namespace sl::app
{

/** Save a report... (Help menu, the MIDI monitor): when something goes wrong at rehearsal, one zip to send, so the numbers
    can be read at home:

        Hedron report 2026-12-19 18-30/Report.txt               the build, the computer, the devices, the set's media
                                                                (their names only), the last MIDI messages
        Hedron report 2026-12-19 18-30/<set>.hedronset          the set as it is now (unsaved changes too)
        Hedron report 2026-12-19 18-30/Settings/<name>.settings  the app's settings, without anything secret
        Hedron report 2026-12-19 18-30/Logs/<name>.log          Hedron's logs (the last MB of each)

    No audio (too big). Nothing secret: settingsForReport leaves out licence keys, tokens and passwords. */

/** Is this setting something secret (a licence key, a token, a password)? Such settings never go into a report. */
bool isSecretSetting (const juce::String& name);
/** Does this value look like a licence key ("A1B2C3D4-E5F6A7B8-...": groups of letters and digits between dashes)? */
bool looksLikeLicenceKey (const juce::String& value);
/** The settings as a .settings file has them (juce::PropertiesFile's XML), without the secret ones (by name, or by a
    value that looks like a licence key); a value that is JSON loses its secret members too. */
juce::String settingsForReport (const juce::StringPairArray&);
/** "Hedron report 2026-12-19 18-30.zip" */
juce::String reportFileName (juce::Time);

struct ReportParts
{
    juce::String info;                                             // Report.txt
    juce::String setName;                                          // "Post Void.hedronset"; empty: no set
    juce::String setText;                                          // the set as it is now
    std::vector<std::pair<juce::String, juce::String>> settings;   // file name, text (settingsForReport)
    std::vector<juce::File> logs;                                  // the ones that exist go in
};

/** The most of a log that goes in: its end. */
constexpr juce::int64 kReportLogBytes = 1024 * 1024;

/** Writes the zip (as <zip>.part first, then named: a failed one leaves nothing). false: error says why, plainly. */
bool writeReport (const ReportParts&, const juce::File& zip, juce::String& error);

} // namespace sl::app
