#include "TubePages.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "OutputThread.h"
#include "NetDmx.h"
#include "FilePick.h"
#include "UiCommon.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    // the outputs the app offers ("MIDI out of plugin" is a MIDI device here)
    const OutputMode outModes[] = { OutputMode::Off, OutputMode::MidiDevice, OutputMode::OpenDmx, OutputMode::ArtNet, OutputMode::Sacn, OutputMode::UsbPro };
    const char* const outNames[] = { "Lights off", "DoReMiDi (MIDI)", "Open DMX (USB)", "Art-Net", "sACN", "DMX USB Pro" };
    constexpr int numOutModes = 6;

    int outIndex (OutputMode m)
    {
        if (m == OutputMode::MidiPluginOut) return 1;
        for (int i = 0; i < numOutModes; ++i) if (outModes[i] == m) return i;
        return 0;
    }
    bool network (OutputMode m) { return m == OutputMode::ArtNet || m == OutputMode::Sacn; }
    bool hasDevice (OutputMode m) { return m == OutputMode::MidiDevice || m == OutputMode::MidiPluginOut || m == OutputMode::OpenDmx || m == OutputMode::UsbPro; }
}

/** The Lights page: setting the lights up. Four sections, each a page of its own in its own file: Patch (which
    lights there are, their types and addresses), Look (where each light sits in the visualizer and how it is drawn),
    Calibrate (how these lights behave) and
    MIDI (what sends and what plays them). The row along the top chooses the section; to its right is what the old
    Lights tab has on every section: the lights' output (how Hedron reaches them, which device, Scan), the lights'
    tempo with Tap, and the light show alone as a file (Save, Load). When the window is too narrow for both, the
    output, tempo and file go on a row of their own under the sections. The section stays for the next start. */
class LightsPage final : public Page
{
public:
    explicit LightsPage (Frontend& f) : Page (f)
    {
        sections[0] = makePatchSection (f);
        sections[1] = makeLookSection (f);
        sections[2] = makeCalibrateSection (f);
        sections[3] = makeMidiSection (f);
        section = juce::jlimit (0, numSections - 1, sl::ui::uiSettings().getIntValue ("tube.lightsSection", 0));
    }

    ~LightsPage() override { *alive = false; }

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        if (juce::isPositiveAndBelow (front.lightsSectionAsked, numSections)) choose (front.lightsSectionAsked);
        front.lightsSectionAsked = -1;
        static const char* const names[numSections] = { "Patch", "Look", "Calibrate", "MIDI" };
        static const char* const tips[numSections] = { "Which lights there are: their types and DMX addresses",
                                                       "Where each light sits in the visualizer and how it is drawn: beams, haze, the drum kit",
                                                       "How these lights behave: making the real ones match (where the heads point, timing, colour, brightness)",
                                                       "What sends to the lights, and what plays them: MIDI out to a MIDI-to-DMX box, MIDI in, the tempo" };
        int bx = x;
        for (int i = 0; i < numSections; ++i)
        {
            BtnOpts o; o.on = section == i; o.tip = tips[i];
            o.act = [this, i] { choose (i); };
            bx += u.btn (id ("lightsec", i), bx, y - 6, names[i], o) + 3;
        }
        // the strip: on the sections' row when it fits there, else on a row of its own
        int top = y + 24;
        const int beside = x + w - (bx + 9);
        if (stripWidth (3) <= beside)
            strip (u, bx + 9, y - 6, beside);
        else
        {
            strip (u, x, y + 18, w);
            top += 24;
        }
        sections[section]->draw (u, x, top, w, y + h - top);
    }

    bool keyPressed (const juce::KeyPress& k) override { return sections[section]->keyPressed (k); }
    void shown() override { devicesFor = -1; sections[section]->shown(); }
    bool wantsFiles (const juce::StringArray& files) override { return sections[section]->wantsFiles (files); }
    void filesDropped (const juce::StringArray& files, int fx, int fy) override { sections[section]->filesDropped (files, fx, fy); }
    juce::String dropText() const override { return sections[section]->dropText(); }

private:
    enum { numSections = 4 };
    std::unique_ptr<Page> sections[numSections];
    int section = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::unique_ptr<juce::FileChooser> chooser;
    // the devices the output can use, looked up when the output changes or Scan is pressed (not every frame)
    juce::StringArray devices;
    int devicesFor = -1;

    void choose (int i)
    {
        section = i;
        sections[i]->shown();
        // (the section is there again at the next start)
        auto& f = sl::ui::uiSettings();
        if (f.getIntValue ("tube.lightsSection", 0) != i) { f.setValue ("tube.lightsSection", i); f.saveIfNeeded(); }
    }

    //==============================================================================
    // the lights' output
    bool pluginOut (const OutputSettings& out) const
    {
        return processor.appHooks != nullptr && processor.appHooks->lightsDevice && out.mode == OutputMode::MidiPluginOut;
    }

    juce::String shownDevice (const OutputSettings& out) const { return pluginOut (out) ? processor.appHooks->lightsDevice() : out.deviceName; }

    const juce::StringArray& devicesOf (OutputMode m)
    {
        const int key = (int) (m == OutputMode::MidiPluginOut ? OutputMode::MidiDevice : m);
        if (key != devicesFor) { devices = hasDevice (m) ? OutputThread::listDevices (m == OutputMode::MidiPluginOut ? OutputMode::MidiDevice : m) : juce::StringArray(); devicesFor = key; }
        return devices;
    }

    void setOutput (OutputMode mode, const juce::String& dev)
    {
        const auto out = processor.readShow ([] (const Show& s) { return s.output; });
        auto* hooks = processor.appHooks;
        if (mode == OutputMode::MidiDevice && pluginOut (out) && hooks->setLightsDevice)
        {
            // a show from REAPER ("MIDI out of plugin") stays as it is: the app sends that MIDI to the device picked here
            hooks->setLightsDevice (dev);
            return;
        }
        processor.editShow ([&] (Show& s) { s.output.mode = mode; s.output.deviceName = dev; });
        processor.applyOutputSettings();
    }

    /** Another output picked: its device (the one there was, else a DoReMiDi box, else the
        only one there is). */
    void pickMode (int i)
    {
        const auto mode = outModes[juce::jlimit (0, numOutModes - 1, i)];
        const auto out = processor.readShow ([] (const Show& s) { return s.output; });
        const auto was = shownDevice (out);
        if (network (mode)) { setOutput (mode, netdmx::validAddress (was) ? was : juce::String()); return; }
        devicesFor = -1;
        const auto& names = devicesOf (mode);
        int pick = names.indexOf (was);
        if (pick < 0 && mode == OutputMode::MidiDevice)
            for (int k = 0; k < names.size(); ++k)
                if (names[k].containsIgnoreCase ("doremidi") || names[k].containsIgnoreCase ("mtd")) { pick = k; break; }
        if (pick < 0 && names.size() == 1) pick = 0;
        setOutput (mode, hasDevice (mode) && pick >= 0 ? names[pick] : juce::String());
    }

    //==============================================================================
    // the light show alone as a file (as File > Light show alone)
    void saveShow()
    {
        pickFiles (chooser, "Export the light show", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedron",
                   juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                   [this, live = std::weak_ptr<bool> (alive)] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || picked.getFirst() == juce::File()) return;
            auto f = picked.getFirst();
            if (! f.hasFileExtension ("hedron")) f = f.withFileExtension ("hedron");
            juce::String err;
            if (! processor.saveShowFile (f, err)) front.say ("Couldn't save", err);
        });
    }

    void loadShow()
    {
        pickFiles (chooser, "Import a light show", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedron;*.slshow;*.json",
                   juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                   [this, live = std::weak_ptr<bool> (alive)] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || ! picked.getFirst().existsAsFile()) return;
            juce::String err;
            if (! processor.loadShowFile (picked.getFirst(), err)) front.say ("Couldn't load", err);
            devicesFor = -1;
        });
    }

    //==============================================================================
    // the strip: Out (the output, its device, Scan) | the tempo and Tap | the light show's file (Save, Load)
    // level 0: everything in words; 1: the tempo's state shorter; 2: Save and Load as signs; 3: Scan as a sign too
    static constexpr int modeW = 114, deviceMin = 108, deviceMax = 240, gap = 12;

    static int stripWidth (int level)
    {
        const int scan = level >= 3 ? 18 : Ui::btnW ("Scan"), tempo = (level >= 1 ? 9 : 12) * 6, file = level >= 2 ? 18 + 3 + 18 : Ui::btnW ("Save") + 3 + Ui::btnW ("Load");
        return modeW + 3 + deviceMin + 3 + scan + gap + tempo + 3 + Ui::btnW ("Tap") + gap + file;
    }

    void strip (Ui& u, int x, int y, int w)
    {
        auto& s = u.s; const auto& c = u.c;
        int level = 0;
        while (level < 3 && stripWidth (level) > w) ++level;
        const int deviceW = juce::jlimit (deviceMin, deviceMax, deviceMin + w - stripWidth (level));
        const auto out = processor.readShow ([] (const Show& s2) { return s2.output; });
        const auto status = processor.getOutputStatus();
        int sx = x;

        // the output: how Hedron reaches the lights
        juce::StringArray modes; for (auto* n : outNames) modes.add (n);
        sx += u.choice ("outmode", sx, y, modeW, modes, outIndex (out.mode), [this] (int i) { pickMode (i); },
                        "Lights out: how Hedron reaches the lights (a DoReMiDi box over MIDI, a USB DMX cable, Art-Net or sACN over the network). " + status) + 3;

        // its device: picked from what is plugged in, or the address on the network typed
        const auto dev = shownDevice (out);
        if (network (out.mode))
        {
            FieldOpts o; o.hint = out.mode == OutputMode::Sacn ? "Every receiver" : "Every node";
            o.tip = "Where the lights' data goes: empty for every node (or receiver) on the network, or the address of one (four numbers, like 2.0.0.10). " + status;
            o.commit = [this, mode = out.mode] (const juce::String& t) { setOutput (mode, netdmx::addressFromText (t)); };
            u.field ("outdevice", sx, y, deviceW, dev, o);
        }
        else if (hasDevice (out.mode))
        {
            const auto& names = devicesOf (out.mode);
            if (names.isEmpty())
                u.choice ("outdevice", sx, y, deviceW, { "None found" }, 0, nullptr, "No device for this output is plugged in. Plug it in, then Scan. " + status, true);
            else
            {
                auto items = names;
                int cur = items.indexOf (dev);
                if (cur < 0 && dev.isNotEmpty()) { items.add (dev + " (not here)"); cur = items.size() - 1; }
                u.choice ("outdevice", sx, y, deviceW, items, cur, [this, names, mode = out.mode] (int i) { if (i < names.size()) setOutput (mode, names[i]); },
                          "The device the lights' data goes out of. " + status);
            }
        }
        else
            u.choice ("outdevice", sx, y, deviceW, { "No device" }, 0, nullptr, "The lights are off: pick how Hedron reaches them on the left", true);
        sx += deviceW + 3;
        {
            BtnOpts o; o.icon = "search"; o.tip = "Look for the devices again (after plugging one in)";
            // as SCAN does: the list again, and the output set up again with what is picked from it
            if (hasDevice (out.mode)) o.act = [this, i = outIndex (out.mode)] { pickMode (i); };
            else o.text = c.line;
            sx += u.btn ("outscan", sx, y, level >= 3 ? juce::String() : juce::String ("Scan"), o);
        }
        s.vline (sx + gap / 2, y + 3, 12, c.line);
        sx += gap;

        // the lights' tempo and Tap
        {
            const bool host = processor.isUsingHostTempo();
            const auto bpm = juce::String (processor.getEngine().getBpm(), 1);
            int tx = sx;
            tx += u.tx (tx, y + 3, bpm, c.num);
            const bool inReaper = ! this->host.isApp();
            u.tx (tx + 6, y + 3, host ? (inReaper ? "host" : "set") : (level >= 1 ? "tap" : "tapped"), host ? c.dim : c.hot);
            u.region ("lightstempo", sx, y, (level >= 1 ? 9 : 12) * 6, 18).tip = host ? (inReaper ? juce::String ("The lights' tempo: they follow REAPER's tempo") : juce::String ("The lights' tempo: they follow the set's tempo"))
                                                                                    : juce::String ("The lights' tempo: your tapped or typed tempo (back to the set's: MIDI, Tempo: Follow the set)");
            sx += (level >= 1 ? 9 : 12) * 6 + 3;
            BtnOpts o; o.icon = "clock"; o.tip = "Tap along on the beat (at least twice): the lights switch to the tapped tempo and line their effects up with your taps";
            o.down = [this] { processor.tap(); };   // on the press, not the release, for the timing
            sx += u.btn ("lightstap", sx, y, "Tap", o);
        }
        s.vline (sx + gap / 2, y + 3, 12, c.line);
        sx += gap;

        // the light show alone as a .hedron file
        {
            BtnOpts sv; sv.icon = "save"; sv.act = [this] { saveShow(); };
            sv.tip = "Save the light show alone (looks, pads, parts, rig) as a .hedron file, for another set or project; it isn't the set's own Save";
            sx += u.btn ("showsave", sx, y, level >= 2 ? juce::String() : juce::String ("Save"), sv) + 3;
            BtnOpts ld; ld.icon = "open"; ld.act = [this] { loadShow(); };
            ld.tip = "Load a light show from a .hedron file into this set (looks, pads, parts, rig)";
            u.btn ("showload", sx, y, level >= 2 ? juce::String() : juce::String ("Load"), ld);
        }
    }
};

std::unique_ptr<Page> makeLightsPage (Frontend& f) { return std::make_unique<LightsPage> (f); }

}
