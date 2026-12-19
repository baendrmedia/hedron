// Save a report... (Source/AppReport.h): what goes into the zip, and that the settings' secrets stay out.

#include "AppTests.h"
#include "../Source/AppReport.h"

using namespace sl::app;

void runReportTests (int& failures)
{
    {   // which settings are secret
        for (const char* name : { "licenceKey", "licenseKey", "gumroadLicense", "updateToken", "update_token", "mixerPassword", "apiKey", "API-Key",
                                  "clientSecret", "authHeader", "cookies" })
            APP_CHECK (isSecretSetting (name));
        for (const char* name : { "layouts", "footSwitch", "audioDevice", "recentSets", "outputNames.Babyface", "timelineGrid", "keys", "theme", "uiScale" })
            APP_CHECK (! isSecretSetting (name));
        APP_CHECK (looksLikeLicenceKey ("A1B2C3D4-E5F6A7B8-C9D0E1F2-A3B4C5D6"));
        APP_CHECK (! looksLikeLicenceKey ("Rehearsal-Room-Left") && ! looksLikeLicenceKey ("2026-12-19") && ! looksLikeLicenceKey ("Home")
                   && ! looksLikeLicenceKey ("C:\\Sets\\Post Void.hedronset") && ! looksLikeLicenceKey ("CoreAudio|MOTU 828-mk3-Hybrid 1"));
        APP_CHECK (reportFileName (juce::Time (2026, 11, 19, 18, 30, 0, 0)) == "Hedron report 2026-12-19 18-30.zip");
    }

    {   // the settings as a .settings file, without the secret ones; JSON values lose their secret members
        juce::StringPairArray s;
        s.set ("theme", "plain");
        s.set ("footSwitch", "{\"input\": \"HX Stomp\", \"triggers\": []}");
        s.set ("licenceKey", "A1B2C3D4-E5F6A7B8-C9D0E1F2-A3B4C5D6");
        s.set ("updateToken", "ghp_verysecretthing");
        s.set ("purchase", "{\"email\": \"band@example.com\", \"gumroad\": {\"license_key\": \"QWERTY12-ASDFGH34-ZXCVBN56-POIUYT78\"}, \"product\": \"Hedron\"}");
        s.set ("oddName", "11112222-AAAABBBB-3333CCCC-DDDD4444");
        s.set ("audioDevice", "<DEVICESETUP deviceType=\"CoreAudio\" audioOutputDeviceName=\"Babyface\"/>");
        const auto text = settingsForReport (s);
        APP_CHECK (text.contains ("plain") && text.contains ("HX Stomp") && text.contains ("Babyface") && text.contains ("product"));
        APP_CHECK (! text.contains ("licenceKey") && ! text.contains ("A1B2C3D4") && ! text.contains ("updateToken") && ! text.contains ("verysecret"));
        APP_CHECK (! text.contains ("QWERTY12") && ! text.contains ("license_key") && ! text.contains ("11112222"));
        // it reads back as settings (the audio interface's XML too)
        const auto xml = juce::parseXML (text);
        APP_CHECK (xml != nullptr && xml->hasTagName ("PROPERTIES"));
        if (xml != nullptr)
        {
            juce::StringPairArray back;
            for (auto* e : xml->getChildWithTagNameIterator ("VALUE")) back.set (e->getStringAttribute ("name"), e->getStringAttribute ("val"));
            APP_CHECK (back["theme"] == "plain" && back.getAllKeys().contains ("purchase") && ! back.getAllKeys().contains ("licenceKey"));
            APP_CHECK (juce::parseXML (back["audioDevice"]) != nullptr);
            APP_CHECK (juce::JSON::parse (back["footSwitch"])["input"].toString() == "HX Stomp");
            APP_CHECK (juce::JSON::parse (back["purchase"])["product"].toString() == "Hedron");
        }
    }

    {   // the zip: Report.txt, the set, the settings, the logs (their end); nothing else, no secrets
        const auto dir = juce::File::createTempFile ("hedron-report-test");
        dir.createDirectory();
        const auto log = dir.getChildFile ("stage.log");
        juce::String big;
        for (int i = 0; i < 70000; ++i) big << "line " << i << " stage: play/stop\n";   // over a MB
        log.replaceWithText (big, false, false, "\n");
        const auto drumLog = dir.getChildFile ("Drum plugin.log");   // not there: left out

        juce::StringPairArray settings;
        settings.set ("layout", "Rehearsal");
        settings.set ("gumroadLicenceKey", "A1B2C3D4-E5F6A7B8-C9D0E1F2-A3B4C5D6");
        ReportParts parts;
        parts.info = juce::String::fromUTF8 ("Hedron 1.1.0, build 44\nCC 23 = 0 \xc2\xb7 ch 1 \xc2\xb7 HX Stomp  ignored: Helix echo\n");
        parts.setName = "Post Void.hedronset";
        parts.setText = "{\"version\": 3, \"tracks\": []}";
        parts.settings.push_back ({ "Hedron app.settings", settingsForReport (settings) });
        parts.logs = { log, drumLog };
        const auto zip = dir.getChildFile (reportFileName (juce::Time (2026, 11, 19, 18, 30, 0, 0)));
        juce::String error;
        APP_CHECK (writeReport (parts, zip, error) && error.isEmpty());
        APP_CHECK (zip.existsAsFile() && ! zip.getSiblingFile (zip.getFileName() + ".part").exists());

        juce::ZipFile z (zip);
        juce::StringArray names;
        for (int i = 0; i < z.getNumEntries(); ++i) names.add (z.getEntry (i)->filename);
        names.sort (true);
        const juce::String top = "Hedron report 2026-12-19 18-30/";
        APP_CHECK (names == juce::StringArray (top + "Logs/stage.log", top + "Post Void.hedronset", top + "Report.txt", top + "Settings/Hedron app.settings"));
        auto read = [&z] (const juce::String& name)
        {
            const int at = z.getIndexOfFileName (name);
            std::unique_ptr<juce::InputStream> in (at >= 0 ? z.createStreamForEntry (at) : nullptr);
            return in != nullptr ? in->readEntireStreamAsString() : juce::String();
        };
        APP_CHECK (read (top + "Report.txt").contains ("build 44") && read (top + "Report.txt").contains (juce::String::fromUTF8 ("\xc2\xb7 HX Stomp")));
        APP_CHECK (read (top + "Post Void.hedronset") == parts.setText);
        const auto st = read (top + "Settings/Hedron app.settings");
        APP_CHECK (st.contains ("Rehearsal") && ! st.contains ("A1B2C3D4") && ! st.contains ("gumroad"));
        const auto logText = read (top + "Logs/stage.log");
        APP_CHECK (logText.length() == (int) kReportLogBytes && logText.endsWith ("line 69999 stage: play/stop\n") && ! logText.contains ("line 0 "));

        // no media in it, whatever the set names: only what's listed above went in
        for (const auto& n : names) APP_CHECK (! n.endsWithIgnoreCase (".wav") && ! n.endsWithIgnoreCase (".mp3"));

        // a folder that can't be written: says so, leaves nothing
        juce::String why;
        APP_CHECK (! writeReport (parts, dir.getChildFile ("not there/report.zip"), why) && why.isNotEmpty());
        dir.deleteRecursively();
    }
}
