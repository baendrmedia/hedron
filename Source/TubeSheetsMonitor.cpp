#include "TubeSheetsSetup.h"
#include "AppSession.h"
#include "AppReport.h"
#include "DrumPlugin.h"
#include "FilePick.h"
#include "PluginProcessor.h"
#include "SetCollect.h"
#include "UiCommon.h"
#include "Updater.h"

// When something goes wrong at rehearsal: the MIDI monitor (every message that comes in, newest at the top, and what
// Hedron did with it; Setup's devices step, the foot switch's sheet, Help menu) and Save a report... (one zip with the
// set, the settings without anything secret, the logs and what the devices are, to send; AppReport.h).

namespace sl::tube
{

using namespace sl::app;

namespace setup
{

juce::String echoHint (AppSession& session)
{
    // (looked at again when something new came in, or the pedals changed; not every frame)
    struct Kept { juce::uint64 count = ~(juce::uint64) 0; juce::String map, text; };
    static Kept kept;
    const auto map = session.engine.controlMap();
    const auto mapText = juce::JSON::toString (map.toVar(), true) + session.engine.controlInputNow();
    const auto count = session.engine.monitor.count();
    if (count == kept.count && mapText == kept.map) return kept.text;
    kept.count = count;
    kept.map = mapText;
    kept.text.clear();
    const auto input = session.engine.controlInputNow();
    if (input.isEmpty()) return {};
    const auto seen = session.engine.monitor.latest();
    for (int i = 0; i < kControls; ++i)
        if (const auto& t = map.triggers[(size_t) i]; t.kind == ControlTrigger::Kind::CC && echoesWithChanges (seen, t, input))
        {
            kept.text = controlName ((Control) i) + " (" + t.text() + "): your Helix also sends this when a snapshot changes. Hedron ignores those "
                        "echoes; if the set still stops or jumps by itself, have the pedal send a MIDI note instead (on the Helix: Command Center).";
            break;
        }
    return kept.text;
}

} // namespace setup

namespace
{

/** Everything in Report.txt: the build, the computer, the set, the devices, the set's media, the last MIDI messages. */
juce::String reportInfo (AppSession& session)
{
    auto& engine = session.engine;
    juce::StringArray l;
    auto heading = [&l] (const juce::String& t) { l.add ({}); l.add (t); l.add (juce::String::repeatedString ("-", t.length())); };
    auto yes = [] (bool b) { return juce::String (b ? "yes" : "no"); };
    auto list = [] (const juce::StringArray& a) { return a.isEmpty() ? juce::String ("(none)") : a.joinIntoString (", "); };

    l.add ("Hedron report, " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S"));
    l.add (Updater::versionText());
    l.add ("Computer: " + juce::SystemStats::getOperatingSystemName() + (juce::SystemStats::isOperatingSystem64Bit() ? " (64 bit)" : "") + ", "
           + juce::SystemStats::getDeviceManufacturer() + " " + juce::SystemStats::getDeviceDescription() + ", " + juce::SystemStats::getCpuModel() + ", "
           + juce::String (juce::SystemStats::getMemorySizeInMegabytes() / 1024.0, 1) + " GB memory");

    heading ("The set");
    const auto& set = session.set();
    l.add ("Name: " + session.setName());
    l.add ("File: " + (set.file != juce::File() ? set.file.getFullPathName() : juce::String ("(not saved yet)")));
    l.add ("Unsaved changes: " + yes (session.looksDirty()) + " (the set in this report is as it was on screen, changes and all)");
    l.add ("Playing: " + yes (session.isPlaying()));

    heading ("Audio interface");
    l.add ("In use: " + engine.deviceType() + " / " + (engine.deviceName().isEmpty() ? juce::String ("(none)") : engine.deviceName())
           + (engine.onWantedDevice() ? juce::String() : "  (the one picked, " + engine.wantedDevice() + ", isn't there)"));
    l.add ("Sound running: " + yes (engine.soundRunning()) + ", " + juce::String (engine.sampleRate(), 0) + " Hz, buffer " + juce::String (engine.bufferSize())
           + ", " + juce::String (engine.numOutputs()) + " outputs, " + juce::String (engine.numInputs()) + " inputs open, dropouts " + juce::String (engine.dropouts())
           + ", safety limiter " + (engine.limiterOn() ? "on" : "off"));
    if (engine.deviceError().isNotEmpty()) l.add ("Error: " + engine.deviceError());
    l.add ("Place: " + (session.settings.layoutName().isEmpty() ? juce::String ("(none picked yet)") : session.settings.layoutName()));

    heading ("MIDI");
    l.add ("Inputs: " + list (engine.midiInputs()));
    l.add ("Outputs: " + list (engine.midiOutputs()));
    for (const auto& t : set.tracks)
        if (t.kind == SetTrack::Kind::Midi)
            l.add ("Track \"" + t.name + "\" sends to: " + (t.midiDevice.isEmpty() ? juce::String ("(nothing picked)")
                   : t.midiDevice + (engine.connectedOutput (t.midiDevice).isEmpty() ? "  (not connected)" : "  (connected)"))
                   + (t.midiChannel > 0 ? ", channel " + juce::String (t.midiChannel) : juce::String()) + (t.sendClock ? ", MIDI clock" : ""));
    {
        const auto map = engine.controlMap();
        l.add ("Foot switch input: " + (map.input.isEmpty() ? juce::String ("(none)") : map.input + (engine.controlInputNow().isEmpty() ? "  (not connected)" : "  (connected)")));
        for (int i = 0; i < kControls; ++i)
            if (const auto& t = map.triggers[(size_t) i]; t.kind != ControlTrigger::Kind::None)
                l.add ("  " + controlName ((Control) i) + ": " + t.text() + (t.kind == ControlTrigger::Kind::CC ? (t.everyPress ? " (switches on every press)" : " (on while held)") : ""));
    }
    l.add ("Sample pads' inputs: " + list (engine.padInputs()));

    heading ("Lights");
    {
        const auto out = session.processor.readShow ([] (const Show& s) { return s.output; });
        const auto modes = allOutputModeNames();
        const auto device = out.mode == OutputMode::MidiPluginOut ? engine.lightsDevice() : out.deviceName;
        l.add ("Way out: " + modes[(int) out.mode] + (device.isEmpty() ? juce::String() : ", device: " + device));
        l.add ("Status: " + session.processor.getOutputStatus() + (session.processor.isOutputHealthy() ? "" : "  (not healthy)"));
    }

    heading ("Media (not in the zip: only their names)");
    {
        const auto plan = planCollect (set, set.file != juce::File() ? set.file : juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("set.hedronset"), false);
        l.add (juce::String ((int) plan.copies.size()) + " files, " + megabytes (plan.totalBytes));
        for (const auto& c : plan.copies) l.add ("  " + c.from.getFileName() + "  (" + megabytes (c.bytes) + ")  " + c.from.getFullPathName());
        if (! plan.missing.isEmpty())
        {
            l.add ("Missing (the set names them, they aren't there):");
            for (const auto& m : plan.missing) l.add ("  " + m);
        }
    }

    heading ("The last MIDI messages (newest first)");
    const auto seen = engine.monitor.latest (50);
    if (seen.empty()) l.add ("(none)");
    for (const auto& s : seen) l.add ("  " + s.line());
    return l.joinIntoString ("\n") + "\n";
}

/** Hedron's logs on this computer: the stage commands' (PluginProcessor::stageLog) and the drum plugin's. */
std::vector<juce::File> reportLogs()
{
    const auto stage = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                           .getChildFile ((juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX) != 0 ? "Application Support/Hedron/stage.log" : "Hedron/stage.log");
    return { stage, drumPluginLogFile() };
}

/** The MIDI monitor: every message that comes in, newest at the top, what it is, from where, and what Hedron did. */
struct MonitorSheet final : Sheet
{
    Frontend& front;
    AppSession& session;
    bool paused = false;
    std::vector<MidiSeen> shown;
    static constexpr int kShown = 50;

    explicit MonitorSheet (Frontend& f) : front (f), session (*f.app)
    {
        title = "MIDI monitor"; width = 780; height = 520;
        onTop = true;   // whatever sheet it was opened from (Setup, the foot switch) waits under it
    }

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        const auto& c = u.c;
        if (! paused) shown = session.engine.monitor.latest (kShown);
        int ry = y + 3;
        if (h >= 300)
            ry += u.wrap (x, ry, w, "Every MIDI message that comes in, on every input, newest at the top: what it is, its channel, which input it came "
                                    "from, and what Hedron did with it. Press the pedal and see what your device really sends. Pause holds the list "
                                    "still to read it.", c.dim) + 9;
        {
            BtnOpts o; o.icon = paused ? "play" : "stop"; o.on = paused; o.act = [this] { paused = ! paused; };
            o.tip = paused ? juce::String ("Go on: show what comes in again") : juce::String ("Hold the list still to read it (what comes in meanwhile is still kept)");
            const auto label = paused ? juce::String ("Go on") : juce::String ("Pause");
            o.w = Ui::btnW ("Go on");
            u.btn ("mon_pause", x, ry, label, o);
            int bx = x + o.w + 6;
            BtnOpts cl; cl.icon = "erase"; cl.tip = "Empty the list"; cl.act = [this] { session.engine.monitor.clear(); shown.clear(); };
            u.btn ("mon_clear", bx, ry, "Clear", cl);
            bx += Ui::btnW ("Clear") + 12;
            BtnOpts rp; rp.icon = "save"; rp.act = [this] { saveReport (front); };
            rp.tip = "One zip with the set, the settings, Hedron's logs and these messages (no audio, no passwords), to send when something goes wrong";
            const int rw = Ui::btnW ("Save a report...");
            u.btn ("mon_report", x + w - rw, ry, "Save a report...", rp);
            const auto ins = session.engine.midiInputs();
            const auto said = paused ? juce::String ("Paused: what comes in now isn't shown")
                                     : ins.isEmpty() ? juce::String ("No MIDI input is connected")
                                     : "Listening to " + ins.joinIntoString (", ");
            u.tx (bx, ry + 3, Ui::fit (said, (x + w - rw - 12 - bx) / 6), paused ? c.warn : ins.isEmpty() ? c.bad : c.dim);
            u.region ("mon_status", bx, ry, juce::jmax (6, x + w - rw - 12 - bx), 18).tip = said;
            ry += 27;
        }

        // the columns
        const int timeW = 72, chW = 36, whatW = juce::jmin (186, (w - timeW - chW) * 2 / 5), fromW = juce::jmin (132, (w - timeW - chW - whatW) / 2);
        const int xWhat = x + timeW, xCh = xWhat + whatW, xFrom = xCh + chW, xDone = xFrom + fromW;
        u.tx (x, ry, "Time", c.hi);
        u.tx (xWhat, ry, "Message", c.hi);
        u.tx (xCh, ry, "Ch", c.hi);
        u.tx (xFrom, ry, "Input", c.hi);
        u.tx (xDone, ry, "What Hedron did", c.hi);
        ry += 15;

        const auto hint = setup::echoHint (session);
        const int hintH = hint.isEmpty() ? 0 : u.wrap (x, 0, w, hint, c.warn, false) + 6;
        if (hint.isNotEmpty())
        {
            u.wrap (x, y + h - hintH + 6, w, hint, c.warn);
            u.region ("mon_echo", x, y + h - hintH + 6, w, hintH - 6).tip = hint;
        }
        const int listH = y + h - hintH - ry;
        if (shown.empty())
        {
            u.tx (x, ry + 3, "Nothing has come in yet. Press a pedal, or play a note.", c.dim);
            u.region ("mon_empty", x, ry, w, 18).tip = "Nothing has come in yet: is the device plugged in, and sending MIDI?";
            return;
        }
        u.list ("mon_list", x, ry, w, listH, (int) shown.size(), 12, [&] (int i, int rx, int rowY, int rw)
        {
            const auto& s = shown[(size_t) i];
            using Did = MidiSeen::Did;
            const bool ignored = s.did == Did::Echo || s.did == Did::Bounce || s.did == Did::OtherInput || s.did == Did::NoInput;
            u.tx (rx, rowY, s.time(), c.dim);
            u.tx (xWhat, rowY, Ui::fit (s.what(), whatW / 6 - 1), s.acted() ? c.hi : c.ink);
            u.tx (xCh, rowY, s.channel(), c.dim);
            u.tx (xFrom, rowY, Ui::fit (s.from, fromW / 6 - 1), c.ink);
            if (const auto d = s.done(); d.isNotEmpty())
            {
                int dx = xDone;
                if (s.acted()) { u.icon ("right", dx, rowY + 2, c.ok); dx += 12; }
                u.tx (dx, rowY, Ui::fit (d, (rx + rw - dx) / 6), s.acted() ? c.ok : ignored ? c.warn : c.dim);
            }
            u.region (id ("mon_row", i), rx, rowY, rw, 12).tip = s.line();
        });
    }
};

} // namespace

void openMidiMonitor (Frontend& f)
{
    if (f.app == nullptr) return;
    f.open (std::make_unique<MonitorSheet> (f));
}

void saveReport (Frontend& f)
{
    auto* app = f.app;
    if (app == nullptr || f.stageMode()) return;   // (no file dialog over a show)
    static std::unique_ptr<juce::FileChooser> chooser;
    pickFiles (chooser, "Save a report: pick where (a USB stick, Google Drive...)",
               juce::File::getSpecialLocation (juce::File::userDesktopDirectory), {},
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
               [&f, app] (const juce::Array<juce::File>& picked)
    {
        const auto folder = picked.getFirst();
        if (! folder.isDirectory()) return;
        auto zip = folder.getChildFile (reportFileName (juce::Time::getCurrentTime()));
        if (zip.exists()) zip = zip.getNonexistentSibling (true);
        ReportParts parts;
        parts.info = reportInfo (*app);
        const auto& set = app->set();
        parts.setName = (set.file != juce::File() ? set.file.getFileNameWithoutExtension() : app->setName()) + ".hedronset";
        parts.setText = app->setTextNow();
        parts.settings.push_back ({ app->settings.file().getFile().getFileName(), settingsForReport (app->settings.file().getAllProperties()) });
        auto& ui = sl::ui::uiSettings();
        parts.settings.push_back ({ ui.getFile().getFileName(), settingsForReport (ui.getAllProperties()) });
        parts.logs = reportLogs();
        juce::String error;
        if (writeReport (parts, zip, error))
        {
            Answer show; show.label = "Show it"; show.icon = "folder"; show.act = [zip] { zip.revealToUser(); };
            Answer ok; ok.label = "OK"; ok.icon = "check"; ok.esc = true;
            f.askOver ("Report saved", "Saved \"" + zip.getFileName() + "\" in " + folder.getFullPathName() + ".\n\nSend this file to whoever helps you "
                       "(by mail, a chat or Google Drive). It has the set, the settings, Hedron's logs and the last MIDI messages; no audio and no passwords.",
                       { show, ok });
        }
        else
            f.askOver ("The report wasn't saved", error, {});
    });
}

} // namespace sl::tube
