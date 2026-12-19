#include "TubeSheetsSetup.h"
#include "TubeSet.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "OutputThread.h"

// The gig check (every line with its fix right on it, Play when PLAY asked for it) and the foot switch's sheet (the
// input, Learn per command), and the device pickers a gig check line and Setup's devices step show.

namespace sl::tube
{

using namespace sl::app;

namespace setup
{

static MenuItem entry (const juce::String& label, std::function<void()> act, const juce::String& tip = {}, bool on = false, bool off = false)
{
    MenuItem m; m.label = label; m.act = std::move (act); m.tip = tip; m.on = on; m.off = off;
    return m;
}

void trackDeviceMenu (Ui& u, AppSession& session, int track, int x, int y, int w)
{
    // the device a MIDI track sends to
    const auto outs = session.engine.midiOutputs();
    juce::String current, trackName;
    if (juce::isPositiveAndBelow (track, (int) session.set().tracks.size()))
    {
        current = session.set().tracks[(size_t) track].midiDevice;
        trackName = session.set().tracks[(size_t) track].name;
    }
    std::vector<MenuItem> m;
    m.push_back (entry ("\"" + trackName + "\" sends to:", {}, {}, false, true));
    const int at = matchMidiDevice (outs, current);
    for (int i = 0; i < outs.size(); ++i)
    {
        const auto name = outs[i];
        m.push_back (entry (name, [&session, track, name]
        {
            session.edit ("MIDI device", [&] (ShowSet& set) { if (juce::isPositiveAndBelow (track, (int) set.tracks.size())) set.tracks[(size_t) track].midiDevice = name; });
        }, "\"" + trackName + "\" sends to " + name, i == at));
    }
    if (outs.isEmpty()) m.push_back (entry ("(no MIDI device is connected: plug it in and switch it on)", {}, {}, false, true));
    u.menu (std::move (m), x, y, w, 18);
}

void lightsDeviceMenu (Ui& u, AppSession& session, int x, int y, int w)
{
    // where the lights' data goes: a MIDI device (the DoReMiDi box), an Open DMX cable, an Enttec, the network. The
    // same setting as Setup's devices step and the Lights page's output
    const auto midi = OutputThread::listDevices (OutputMode::MidiDevice);
    const auto dmx = OutputThread::listDevices (OutputMode::OpenDmx);
    const auto out = session.processor.readShow ([] (const Show& s) { return s.output; });
    const bool pluginOut = out.mode == OutputMode::MidiPluginOut;
    const int midiNow = pluginOut ? matchMidiDevice (midi, session.engine.lightsDevice())
                                  : out.mode == OutputMode::MidiDevice ? matchMidiDevice (midi, out.deviceName) : -1;
    auto apply = [&session] (OutputMode mode, const juce::String& name)
    {
        session.processor.editShow ([&] (Show& s) { s.output.mode = mode; s.output.deviceName = name; });
        session.processor.applyOutputSettings();
    };
    std::vector<MenuItem> m;
    m.push_back (entry ("MIDI device (the DoReMiDi box):", {}, {}, false, true));
    for (int i = 0; i < midi.size(); ++i)
    {
        const auto name = midi[i];
        m.push_back (entry (name, [&session, apply, name, pluginOut]
        {
            if (pluginOut) session.engine.setLightsDevice (name);   // the show from REAPER stays as it is; the app sends its MIDI there
            else apply (OutputMode::MidiDevice, name);
        }, "The lights' data goes to " + name, i == midiNow));
    }
    if (midi.isEmpty()) m.push_back (entry ("(no MIDI device connected)", {}, {}, false, true));
    m.push_back ({});
    m.push_back (entry ("Open DMX cable:", {}, {}, false, true));
    for (const auto& d : dmx) m.push_back (entry ("Open DMX: " + d, [apply, d] { apply (OutputMode::OpenDmx, d); }, "An Open DMX cable", out.mode == OutputMode::OpenDmx && d == out.deviceName));
    if (dmx.isEmpty()) m.push_back (entry ("(no Open DMX cable connected)", {}, {}, false, true));
    m.push_back (entry ("Enttec DMX USB Pro:", {}, {}, false, true));
    for (const auto& d : dmx) m.push_back (entry ("USB Pro: " + d, [apply, d] { apply (OutputMode::UsbPro, d); }, "An Enttec DMX USB Pro", out.mode == OutputMode::UsbPro && d == out.deviceName));
    if (dmx.isEmpty()) m.push_back (entry ("(no USB Pro connected)", {}, {}, false, true));
    m.push_back ({});
    m.push_back (entry ("Art-Net to every node", [apply] { apply (OutputMode::ArtNet, {}); }, "The network: a venue's lights", out.mode == OutputMode::ArtNet && out.deviceName.isEmpty()));
    m.push_back (entry ("sACN to every receiver", [apply] { apply (OutputMode::Sacn, {}); }, "The network: a venue's lights", out.mode == OutputMode::Sacn && out.deviceName.isEmpty()));
    m.push_back ({});
    m.push_back (entry ("Off (no lights)", [apply] { apply (OutputMode::Off, {}); }, "No lights", out.mode == OutputMode::Off));
    u.menu (std::move (m), x, y, w, 18);
}

void padInputsMenu (Ui& u, AppSession& session, int x, int y, int w)
{
    // the MIDI inputs the sample pads listen to: a click ticks one or takes its tick away
    const auto connected = session.engine.midiInputs();
    const auto chosen = session.engine.padInputs();
    juce::StringArray rows = connected;
    for (const auto& c : chosen) if (matchMidiDevice (connected, c) < 0) rows.add (c);   // chosen, not plugged in now
    std::vector<MenuItem> m;
    m.push_back (entry ("The sample pads listen to:", {}, {}, false, true));
    for (int i = 0; i < rows.size(); ++i)
    {
        const bool there = i < connected.size();
        bool ticked = false;
        for (const auto& c : chosen) ticked = ticked || (there ? matchMidiDevice (connected, c) == i : c == rows[i]);
        const auto name = rows[i];
        m.push_back (entry (name + (there ? "" : "  (not connected)"), [&session, name, connected, chosen]
        {
            juce::StringArray now;
            bool was = false;
            for (const auto& c : chosen)
            {
                const bool same = c == name || (matchMidiDevice (connected, c) >= 0 && matchMidiDevice (connected, c) == connected.indexOf (name));
                was = was || same;
                if (! same) now.add (c);
            }
            if (! was) now.add (name);
            session.engine.setPadInputs (now);
        }, ticked ? "The pads stop listening to " + name : "The pads listen to " + name + " too", ticked));
    }
    if (rows.isEmpty()) m.push_back (entry ("(no MIDI input is connected)", {}, {}, false, true));
    m.push_back ({});
    m.push_back (entry ("None (pads by click and key only)", [&session] { session.engine.setPadInputs ({}); }, "No MIDI input fires the pads", chosen.isEmpty()));
    u.menu (std::move (m), x, y, w, 18);
}

} // namespace setup

//==============================================================================
namespace
{
    juce::String fixLabel (GigItem::Pick p)
    {
        switch (p)
        {
            case GigItem::Pick::TrackDevice:
            case GigItem::Pick::LightsDevice:
            case GigItem::Pick::PadInput:
            case GigItem::Pick::Place:     return "Pick";
            case GigItem::Pick::EditPlace: return "Edit";
            case GigItem::Pick::Setup:     return "Set up";
            case GigItem::Pick::FindFiles: return "Find";
            case GigItem::Pick::None:      break;
        }
        return {};
    }
    const char* fixIcon (GigItem::Pick p)
    {
        return p == GigItem::Pick::EditPlace ? "pencil" : p == GigItem::Pick::Setup ? "gear" : p == GigItem::Pick::FindFiles ? "search" : "chevdown";
    }

    /** Is everything ready? What's wrong first, each line with its fix on it; what's fine folded into one line (all of
        it when nothing is wrong). */
    struct GigSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        bool beforePlay, showFine = false;
        std::vector<GigItem> all;
        double checkedAt = -1.0e9;
        setup::Scroll scroll;

        GigSheet (Frontend& f, bool before) : front (f), session ((*f.app)), beforePlay (before) { title = "Gig check"; width = 720; height = 470; }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            // (it reads the disk: once a second)
            if (const double now = juce::Time::getMillisecondCounterHiRes(); now - checkedAt > 1000.0) { checkedAt = now; all = gigSorted (session.gigCheck()); }
            const int problems = gigProblems (all);
            const bool good = gigAllGood (all);
            int advice = 0, fine = 0;
            for (const auto& i : all) { if (i.level == GigItem::Level::Advice) ++advice; if (i.level == GigItem::Level::Ok) ++fine; }

            // the verdict
            const auto verdict = good ? juce::String ("ALL GOOD. READY TO PLAY.")
                               : problems > 0 ? juce::String (problems) + (problems == 1 ? " THING WON'T WORK IF YOU PLAY NOW" : " THINGS WON'T WORK IF YOU PLAY NOW")
                                              : "READY TO PLAY. " + juce::String (advice) + (advice == 1 ? " THING TO KNOW" : " THINGS TO KNOW");
            const Px vc = good ? c.ok : problems > 0 ? c.bad : c.warn;
            u.icon (good ? "check" : problems > 0 ? "warn" : "bulb", x, y + 4, vc);
            u.tx (x + 15, y + 3, Ui::fit (verdict, (w - 15) / 6), vc);
            u.region ("gigverdict", x, y + 3, w, 12).tip = verdict;

            // the lines
            auto shown = all;
            const bool fold = ! good && fine > 0;
            if (fold && ! showFine) shown.erase (std::remove_if (shown.begin(), shown.end(), [] (const GigItem& i) { return i.level == GigItem::Level::Ok; }), shown.end());
            const int ly = y + 24, lh = h - 24 - 27;
            int cy = scroll.begin (u, "gigscroll", x, ly, w, lh);
            const int cw = scroll.width();
            bool first = true;
            for (size_t index = 0; index < shown.size(); ++index)
            {
                const auto& item = shown[index];
                if (index > 0 && item.group.isEmpty() && shown[index - 1].group.isNotEmpty()) cy += 6;   // after a song's lines: a little room
                if (item.group.isNotEmpty() && (index == 0 || shown[index - 1].group != item.group))
                {
                    // a song's light show lines under its name
                    u.tx (x + 15, cy, Ui::fit ("\"" + item.group + "\"", (cw - 15) / 6), c.hi);
                    cy += 15;
                }
                const auto fix = fixLabel (item.pick);
                const int fw = fix.isEmpty() ? 0 : Ui::btnW (fix), tw = cw - 15 - (fw > 0 ? fw + 12 : 0);
                const Px mark = item.level == GigItem::Level::Ok ? c.ok : item.level == GigItem::Level::Advice ? c.warn : c.bad;
                // the sign says it without the color too: a warning a problem, a bulb worth knowing, a tick fine
                u.icon (item.level == GigItem::Level::Ok ? "check" : item.level == GigItem::Level::Advice ? "bulb" : "warn", x, cy + 1, mark);
                const int th = u.wrap (x + 15, cy, tw, item.text, item.level == GigItem::Level::Ok ? c.ink : c.hi);
                const int fh = item.fix.isNotEmpty() ? u.wrap (x + 15, cy + th, tw, item.fix, c.dim) : 0;
                if (fw > 0)
                {
                    const int bx = x + cw - fw;
                    if (scroll.shows (cy, 18))
                    {
                        BtnOpts o; o.icon = fixIcon (item.pick);
                        o.on = first && item.level == GigItem::Level::Problem;   // the first problem's fix is the one to press
                        o.tip = gigPickText (item.pick) + ": " + item.text;
                        const auto pick = item.pick;
                        const int track = item.track, by = cy;
                        o.act = [this, &u, pick, track, bx, by, fw]
                        {
                            const int mw = juce::jmax (fw, 240), mx = bx + fw - mw;
                            switch (pick)
                            {
                                case GigItem::Pick::TrackDevice:  setup::trackDeviceMenu (u, session, track, mx, by + 18, mw); break;
                                case GigItem::Pick::LightsDevice: setup::lightsDeviceMenu (u, session, mx, by + 18, mw); break;
                                case GigItem::Pick::PadInput:     setup::padInputsMenu (u, session, mx, by + 18, mw); break;
                                case GigItem::Pick::Place:        setup::placeMenu (u, session, mx, by + 18, mw); break;
                                case GigItem::Pick::EditPlace:    openPlace (front); break;
                                case GigItem::Pick::Setup:        openSetup (front, -1); break;
                                case GigItem::Pick::FindFiles:    session.findMissingFiles(); break;
                                case GigItem::Pick::None:         break;
                            }
                            checkedAt = -1.0e9;   // (what the fix changed shows at once)
                        };
                        u.btn (id ("gigfix", (int) index), bx, cy, fix, o);
                    }
                    first = false;
                }
                cy += juce::jmax (th + fh, fw > 0 ? 18 : 0) + 6;
            }
            if (fold)
            {
                cy += 3;
                if (scroll.shows (cy, 18))
                {
                    const int bw = lamp (u, "gigfine", x, cy, "What's fine", showFine, [this] { showFine = ! showFine; },
                                         showFine ? juce::String ("Hide the lines that are fine") : juce::String ("Show the lines that are fine too"));
                    u.tx (x + bw + 12, cy + 3, juce::String (fine) + (fine == 1 ? " thing is fine" : " things are fine"), c.dim);
                }
                cy += 24;
            }
            scroll.end (u, cy);

            // Done; Play when PLAY asked for it
            const int by = y + h - 18;
            {
                // the light show's advice, for a band that knows what it wants (lots of strobe, one color)
                const bool on = session.processor.readShow ([] (const Show& sh) { return sh.lightAdvice; });
                const int bw = lamp (u, "gigadvice", x, by, "Light show advice", on, [this, on]
                {
                    auto set = [&p = session.processor] (bool v) { p.editShow ([v] (Show& sh) { sh.lightAdvice = v; }); };
                    set (! on);
                    EditPlan step;
                    step.name = ! on ? "Light show advice on" : "Light show advice off";
                    session.processor.getReaper().applyEdit (step, 0, nullptr, [set, on] { set (on); }, [set, on] { set (! on); });
                    checkedAt = -1.0e9;
                }, "On: the check also says what a lighting designer would point at (a lot of strobe, too many colours, gaps). Off: those lines go. Saved with the show");
                if (problems > 0) u.tx (x + bw + 12, by + 3, Ui::fit ("Each line has its fix on the right.", (w - 132 - bw) / 6), c.dim);
            }
            int rx = x + w;
            {
                BtnOpts o; o.icon = "check"; o.act = [this] { front.closeSheet(); }; o.tip = "Close the gig check (Esc)";
                rx -= Ui::btnW ("Done"); u.btn ("gigdone", rx, by, "Done", o);
            }
            if (beforePlay)
            {
                BtnOpts o; o.icon = "play"; o.tip = "Play anyway: starts the set as it is. Hedron doesn't ask again for the same problems";
                o.act = [this] { front.closeSheet(); session.playAnyway(); };
                rx -= 6 + Ui::btnW ("Play"); u.btn ("gigplay", rx, by, "Play", o);
            }
        }
    };

    //==============================================================================
    /** The foot switch: its input, and what each command listens for. */
    struct FootSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        int learning = -1;
        std::vector<LearnStep> steps;     // what arrived since Learn was pressed
        juce::StringArray stepsFrom;

        explicit FootSheet (Frontend& f) : front (f), session ((*f.app)) { title = "Foot switch"; width = 760; height = 500; }
        ~FootSheet() override { session.engine.setControlLearning (false); }
        void closed() override { session.engine.setControlLearning (false); }

        void learn (int i)
        {
            learning = learning == i ? -1 : i;
            steps.clear();
            stepsFrom.clear();
            session.engine.setControlLearning (learning >= 0);
        }

        void listen()
        {
            // what the pedals sent since Learn was pressed: the first one that went on (or off: a latching pedal that
            // was on) is the command's; whether it lets go again within a moment says which kind of pedal it is
            if (learning < 0) return;
            juce::StringArray from;
            const auto more = session.engine.takeControlsIn (&from);
            steps.insert (steps.end(), more.begin(), more.end());
            stepsFrom.addArray (from);
            const auto learned = learnPedal (steps, juce::Time::getMillisecondCounterHiRes());
            if (! learned.done) return;
            auto map = session.engine.controlMap();
            map.learn ((Control) learning, learned.trigger);
            // the pedal that was pressed is the foot switch from now on
            for (size_t k = 0; k < steps.size(); ++k)
                if (steps[k].what == learned.trigger && (int) k < stepsFrom.size() && stepsFrom[(int) k].isNotEmpty()) { map.input = stepsFrom[(int) k]; break; }
            steps.clear();
            stepsFrom.clear();
            learning = -1;
            session.engine.setControlLearning (false);
            session.engine.setControlMap (map);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            listen();
            const auto map = session.engine.controlMap();
            const auto ins = session.engine.midiInputs();
            int ry = y + 3;
            if (h >= 380)
                ry += u.wrap (x, ry, w, "A foot switch or MIDI controller runs the show while your hands are on the guitar: it works on every page and in Stage mode, also "
                                        "while the mouse is locked. Press Learn next to a command, then press the pedal: Hedron takes whatever it sends (a control "
                                        "change, a note or a program change), remembers which input it came from and sees which kind of pedal it is: one that's on "
                                        "while held, or one that switches on every press (a latching pedal). With two pedals, learn Play / stop and Next song first. "
                                        "The same input also plays the lights: flash pads, Master, Blackout and Tap, with the numbers in the Lights page's MIDI section.", c.dim) + 9;

            // the input, and whether it's there and sending
            {
                const int at = map.input.isNotEmpty() ? matchMidiDevice (ins, map.input) : -1;
                const auto text = map.input.isEmpty() ? juce::String ("No foot switch") : map.input + (at < 0 ? " (not connected)" : "");
                const int bw = juce::jmin (264, w / 2);
                u.tx (x, ry + 3, "Input", c.hi);
                pickBox (u, "ft_input", x + 42, ry, bw, text, map.input.isEmpty() ? c.dim : c.ink, [this, &u, bx = x + 42, by = ry, bw]
                {
                    const auto now = session.engine.controlMap();
                    const auto connected = session.engine.midiInputs();
                    juce::StringArray names = connected;
                    const int was = now.input.isNotEmpty() ? matchMidiDevice (connected, now.input) : -1;
                    if (now.input.isNotEmpty() && was < 0) names.add (now.input);
                    auto use = [this] (const juce::String& name)
                    {
                        auto m = session.engine.controlMap();
                        m.input = name;
                        session.engine.setControlMap (m);
                    };
                    std::vector<MenuItem> m;
                    MenuItem none; none.label = "No foot switch"; none.on = now.input.isEmpty(); none.act = [use] { use ({}); }; none.tip = "Space and the buttons play and stop";
                    m.push_back (none);
                    for (int i = 0; i < names.size(); ++i)
                    {
                        MenuItem it; it.label = names[i] + (i >= connected.size() ? " (not connected)" : ""); it.on = now.input.isNotEmpty() && (was >= 0 ? i == was : i == names.size() - 1);
                        it.act = [use, n = names[i]] { use (n); }; it.tip = "The foot switch is on " + names[i];
                        m.push_back (it);
                    }
                    u.menu (std::move (m), bx, by + 18, bw, 18);
                }, "The MIDI input the foot switch (or controller) is plugged into. Only this input's messages are commands");
                const double seen = session.engine.controlSeenMs();
                const bool there = session.engine.controlInputNow().isNotEmpty();
                const bool active = there && seen > 0.0 && juce::Time::getMillisecondCounterHiRes() - seen < 400.0;
                const auto status = map.input.isEmpty() ? juce::String ("pick the input first (or press Learn, then the pedal)")
                                  : ! there ? juce::String ("not connected") : active ? juce::String ("connected: receiving") : juce::String ("connected");
                const int sx = x + 42 + bw + 12;
                if (map.input.isEmpty()) u.s.frame (sx, ry + 6, 6, 6, c.dim);
                else u.s.fill (sx, ry + 6, 6, 6, ! there ? c.bad : active ? c.hi : c.ok);
                u.tx (sx + 12, ry + 3, Ui::fit (status, (x + w - sx - 12) / 6), map.input.isEmpty() ? c.dim : ! there ? c.bad : c.ok);
                u.region ("ft_status", sx, ry, x + w - sx, 18).tip = "The foot switch: " + status;
                ry += 30;
            }

            // a pedal whose control change the Helix also sends with its snapshot changes: said under the list
            const auto echo = learning < 0 ? setup::echoHint (session) : juce::String();
            const int echoH = echo.isEmpty() ? 0 : u.wrap (x, 0, w, echo, c.warn, false) + 6;
            if (echo.isNotEmpty())
            {
                u.wrap (x, y + h - 24 - echoH + 3, w, echo, c.warn);
                u.region ("ft_echo", x, y + h - 24 - echoH + 3, w, echoH - 6).tip = echo;
            }

            // a command per row: what it listens for, the kind of pedal, Learn, Clear
            const int listH = y + h - 24 - ry - echoH;
            const auto& pads = session.set().samplePads;
            u.list ("ft_list", x, ry, w, listH, kControls, 24, [&] (int i, int rx, int rowY, int rw)
            {
                const auto control = (Control) i;
                const auto& t = map.triggers[(size_t) i];
                const int pad = i - (int) Control::Pad1;
                const bool padThere = pad >= 0 && juce::isPositiveAndBelow (pad, (int) pads.size()) && pads[(size_t) pad].file.isNotEmpty();
                const auto name = controlName (control) + (padThere && pads[(size_t) pad].name.isNotEmpty() ? ": " + pads[(size_t) pad].name : juce::String());
                const int nameW = juce::jmin (198, rw / 3);
                u.tx (rx, rowY + 3, Ui::fit (name, nameW / 6 - 1), c.hi);
                u.region (id ("ft_name", i), rx, rowY, nameW, 18).tip = controlName (control) + ": " + controlHint (control);
                int right = rx + rw;
                {
                    BtnOpts o; o.icon = "erase"; o.tip = "No pedal for " + controlName (control);
                    if (t.kind != ControlTrigger::Kind::None)
                        o.act = [this, i]
                        {
                            auto m = session.engine.controlMap();
                            m.triggers[(size_t) i] = {};
                            session.engine.setControlMap (m);
                            if (learning == i) learn (i);
                        };
                    else o.text = c.line;
                    right -= Ui::btnW ("Clear"); u.btn (id ("ft_clear", i), right, rowY, "Clear", o); right -= 6;
                }
                {
                    BtnOpts o; o.icon = learning == i ? "close" : "note"; o.on = learning == i; o.act = [this, i] { learn (i); };
                    o.tip = learning == i ? juce::String ("Stop listening: the command keeps what it had") : "Learn " + controlName (control) + ": then press the pedal (or the pad, or the key of the controller) that should do this";
                    const auto label = learning == i ? juce::String ("Cancel") : juce::String ("Learn");
                    o.w = Ui::btnW ("Cancel");
                    right -= o.w; u.btn (id ("ft_learn", i), right, rowY, label, o); right -= 12;
                }
                const int pedalW = 174;
                if (t.kind == ControlTrigger::Kind::CC && learning != i)
                {
                    right -= pedalW;
                    u.choice (id ("ft_pedal", i), right, rowY, pedalW, { "on while held", "switches on every press" }, t.everyPress ? 1 : 0, [this, i] (int v)
                    {
                        auto m = session.engine.controlMap();
                        m.triggers[(size_t) i].everyPress = v == 1;
                        session.engine.setControlMap (m);
                    }, "\"On while held\": 127 when you step on it, 0 when you let go (stepping on is the press). \"Switches on every press\" (latching): every message is a press");
                    right -= 6;
                }
                else right -= pedalW + 6;
                const int tx0 = rx + nameW;
                const auto trig = learning == i ? juce::String (steps.empty() ? "press the pedal now..." : "and let go...") : t.kind == ControlTrigger::Kind::None ? juce::String ("no pedal") : t.text();
                // (no input chosen: the numbers do nothing yet, so they don't look set up)
                const Px col = learning == i ? c.hot : t.kind == ControlTrigger::Kind::None || map.input.isEmpty() ? c.dim : c.hi;
                u.tx (tx0, rowY + 3, Ui::fit (trig, (right - tx0) / 6), col);
                u.region (id ("ft_trig", i), tx0, rowY, juce::jmax (6, right - tx0), 18).tip
                    = learning != i && map.input.isEmpty() && t.kind != ControlTrigger::Kind::None ? juce::String ("Nothing listens for this yet: pick the input first (or press Learn and the pedal: Hedron takes its input)")
                                                                                                    : controlName (control) + " listens for " + trig;
            });

            // back to the usual numbers
            BtnOpts o; o.icon = "undo"; o.tip = "Back to the plugin's numbers in REAPER (control changes): 24 play / stop, 25 / 26 next / previous song, 27 stop + blackout, 20 / 21 next / previous part";
            o.act = [this]
            {
                auto m = ControlMap::defaults();
                m.input = session.engine.controlMap().input;
                session.engine.setControlMap (m);
                learning = -1;
                session.engine.setControlLearning (false);
            };
            u.btn ("ft_reset", x, y + h - 18, "Reset", o);

            // what the pedals really send: the MIDI monitor (this sheet is back after it)
            BtnOpts mo; mo.icon = "eye"; mo.tip = "The MIDI monitor: every message that comes in, and what Hedron does with it (what does the pedal really send?)";
            mo.act = [this] { if (learning >= 0) learn (learning); openMidiMonitor (front); };
            u.btn ("ft_monitor", x + w - Ui::btnW ("MIDI monitor"), y + h - 18, "MIDI monitor", mo);
        }
    };
}

void openGigCheck (Frontend& f, bool beforePlay) { f.open (std::make_unique<GigSheet> (f, beforePlay)); }
void openFootSwitch (Frontend& f) { f.open (std::make_unique<FootSheet> (f)); }

}
