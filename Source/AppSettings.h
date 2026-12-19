#pragma once

#include "AppLogic.h"
#include "AppControl.h"

#include <juce_data_structures/juce_data_structures.h>

namespace sl::app
{

/** What the app remembers on this computer (not in the set): the audio interface, what its outputs are called,
    the venue layouts, the recent sets, the window. */
class AppSettings
{
public:
    AppSettings()
    {
        juce::PropertiesFile::Options o;
        // developer aid: HEDRON_APP_SETTINGS=<name> keeps test runs away from the real settings
        const auto other = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SETTINGS", {});
        o.applicationName = other.isNotEmpty() ? other : juce::String ("Hedron app");
        o.folderName = "Hedron";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        o.millisecondsBeforeSaving = 500;
        props.setStorageParameters (o);
    }

    juce::PropertiesFile& file() { return *props.getUserSettings(); }
    void flush() { file().saveIfNeeded(); }

    std::unique_ptr<juce::XmlElement> deviceState() { return file().getXmlValue ("audioDevice"); }
    void setDeviceState (const juce::XmlElement* xml) { if (xml != nullptr) file().setValue ("audioDevice", xml); }

    /** The interfaces Hedron has opened before ("driver|name"). One it opens for the first time starts with a buffer
        of 512 samples; after that its buffer is what the user (or the place) set. */
    bool interfacesSeenKept() { return file().containsKey ("interfacesSeen"); }
    juce::StringArray interfacesSeen()
    {
        juce::StringArray a;
        a.addLines (file().getValue ("interfacesSeen"));
        a.removeEmptyStrings();
        return a;
    }
    void addInterfaceSeen (const juce::String& id)
    {
        auto a = interfacesSeen();
        a.addIfNotAlreadyThere (id);
        while (a.size() > 40) a.remove (0);
        file().setValue ("interfacesSeen", a.joinIntoString ("\n"));
    }

    /** The buffer an interface was last used with (0: not known), so it comes back with it when it's picked again. */
    int bufferFor (const juce::String& id) { return file().getIntValue ("buffer." + id, 0); }
    void setBufferFor (const juce::String& id, int samples) { if (samples > 0 && bufferFor (id) != samples) file().setValue ("buffer." + id, samples); }
    /** The sample rate an interface was last used with (0: not known, the interface's own choice). */
    double rateFor (const juce::String& id) { return file().getDoubleValue ("rate." + id, 0.0); }
    void setRateFor (const juce::String& id, double rate) { if (rate > 0.0 && std::abs (rateFor (id) - rate) > 0.5) file().setValue ("rate." + id, rate); }

    /** Stage mode takes the whole screen by itself (on unless switched off in Stage mode). */
    bool stageFullScreen() { return file().getBoolValue ("stageFullScreen", true); }
    void setStageFullScreen (bool on) { file().setValue ("stageFullScreen", on); }

    OutputNames outputNames (const juce::String& device) { return OutputNames::fromVar (json ("outputNames." + device)); }
    void setOutputNames (const juce::String& device, const OutputNames& n) { file().setValue ("outputNames." + device, juce::JSON::toString (n.toVar(), true)); }

    /** The places; the one Hedron comes with until the user makes their own. (A computer that only ever picked one of
        the three Hedron came with before keeps those: what it plays mustn't move to other outputs with an update.) */
    std::vector<OutputLayout> layouts()
    {
        auto l = layoutsFromVar (json ("layouts"));
        if (! l.empty()) return l;
        const auto before = exampleLayouts();
        for (const auto& p : before) if (p.name == layoutName()) return before;
        return defaultLayouts();
    }
    void setLayouts (const std::vector<OutputLayout>& l) { file().setValue ("layouts", juce::JSON::toString (layoutsToVar (l), true)); }
    /** The layout in use (its name), empty until one was picked. */
    juce::String layoutName() { return file().getValue ("layout"); }
    void setLayoutName (const juce::String& n) { file().setValue ("layout", n); }

    juce::StringArray recentSets()
    {
        juce::StringArray a;
        a.addLines (file().getValue ("recentSets"));
        a.removeEmptyStrings();
        return a;
    }
    void addRecentSet (const juce::File& f)
    {
        auto a = recentSets();
        a.removeString (f.getFullPathName());
        a.insert (0, f.getFullPathName());
        while (a.size() > 10) a.remove (a.size() - 1);
        file().setValue ("recentSets", a.joinIntoString ("\n"));
    }

    bool setupDone() { return file().getBoolValue ("setupDone", false); }
    void setSetupDone (bool done) { file().setValue ("setupDone", done); }

    /** View > UI size: 0.9, 1 (as made), 1.15 or 1.3. */
    double uiScale() { return juce::jlimit (0.5, 2.0, file().getDoubleValue ("uiScale", 1.0)); }
    bool uiScaleKept() { return file().containsKey ("uiScale"); }
    void setUiScale (double s) { file().setValue ("uiScale", s); }

    juce::String windowState() { return file().getValue ("window"); }
    void setWindowState (const juce::String& s) { file().setValue ("window", s); }

    /** The MIDI device the lights' data goes to when the show says "MIDI out of plugin" (REAPER's routing there). */
    juce::String lightsDevice() { return file().getValue ("lightsDevice"); }
    void setLightsDevice (const juce::String& d) { file().setValue ("lightsDevice", d); }

    /** The MIDI inputs the sample pads listen to. Until the user picks (padInputsChosen false) Hedron takes the
        first input that is named like a pad controller, else none: a Helix that sends notes can't fire a pad. */
    bool padInputsChosen() { return file().containsKey ("padInputs"); }
    juce::StringArray padInputs()
    {
        juce::StringArray a;
        a.addLines (file().getValue ("padInputs"));
        a.removeEmptyStrings();
        return a;
    }
    void setPadInputs (const juce::StringArray& a) { file().setValue ("padInputs", a.joinIntoString ("\n")); }

    /** The foot switch (or controller) that runs the show: its input and what each command listens for. */
    ControlMap controlMap() { return ControlMap::fromVar (json ("footSwitch")); }
    void setControlMap (const ControlMap& m) { file().setValue ("footSwitch", juce::JSON::toString (m.toVar(), true)); }

    /** The safety limiter on every output (on unless switched off). */
    bool limiter() { return file().getBoolValue ("limiter", true); }
    void setLimiter (bool on) { file().setValue ("limiter", on); }

    /** Where REC puts its takes (a folder per take). Default: ~/Music/Hedron recordings, not next to the set: a
        rehearsal is gigabytes, and a set folder is copied around (Save as, a zip, the SD card). A test run
        (HEDRON_APP_SCRIPT_TMP) records into its own folder. */
    juce::File recordingsFolder()
    {
        const auto chosen = file().getValue ("recordings");
        if (chosen.isNotEmpty()) return juce::File (chosen);
        const auto tmp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_TMP", {});
        if (tmp.isNotEmpty()) return juce::File (tmp).getChildFile ("Recordings");
        return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Hedron recordings");
    }
    void setRecordingsFolder (const juce::File& f) { file().setValue ("recordings", f.getFullPathName()); }
    /** "Record the whole rehearsal": one take from the first PLAY until REC is switched off, through the stops. */
    bool recordWhole() { return file().getBoolValue ("recordWhole", false); }
    void setRecordWhole (bool on) { file().setValue ("recordWhole", on); }

    /** The computer's voice for the spoken cues (empty: the best one it has, app::bestVoice). */
    juce::String voice() { return file().getValue ("voice"); }
    void setVoice (const juce::String& v) { file().setValue ("voice", v); }
    /** The input the mic is on for "Record the voice" (0-based). */
    int voiceInput() { return file().getIntValue ("voiceInput", 0); }
    void setVoiceInput (int channel) { file().setValue ("voiceInput", channel); }

    /** Where the app keeps the spoken cues it makes. */
    static juce::File voiceFolder()
    {
        const auto home = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                         #if JUCE_MAC
                          .getChildFile ("Application Support")
                         #endif
                          .getChildFile ("Hedron");
        // (a test run with HEDRON_APP_SETTINGS keeps its voice files, and a never-saved set's copy, to itself)
        const auto other = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SETTINGS", {});
        return (other.isNotEmpty() ? home.getChildFile (other + " files") : home).getChildFile ("Voices");
    }

private:
    juce::var json (const juce::String& key)
    {
        juce::var v;
        const auto text = file().getValue (key);
        if (text.isNotEmpty()) juce::JSON::parse (text, v);
        return v;
    }
    juce::ApplicationProperties props;
};

} // namespace sl::app
