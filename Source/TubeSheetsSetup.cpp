#include "TubeSheetsSetup.h"
#include "TubeSet.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "OutputThread.h"
#include "NetDmx.h"

// Setup: five steps, each on the sheet in turn: the audio interface with a test tone per output; where we
// are playing (the places, and the place's editor in the step); the set; the devices (each MIDI track's, the lights',
// the foot switch, the pads' input); a try. Back, the steps, Next along the bottom; Done shows the gig check. And
// what makes the session's calls for these sheets open the tube's while the tube is on.

namespace sl::tube
{

using namespace sl::app;

/** Which of Setup's five steps are done: sound, place, songs, devices, the last one's Done. */
static std::array<bool, 5> setupStepsDone (AppSession& session)
{
    std::array<bool, 5> done {};
    done[0] = session.engine.isOpen() && session.engine.onWantedDevice();
    done[1] = session.placeChosen();
    done[2] = ! songsOf (session.set()).empty();
    done[3] = true;
    for (const auto& item : session.gigCheck())
        if (item.level == GigItem::Level::Problem && (item.pick == GigItem::Pick::TrackDevice || item.pick == GigItem::Pick::LightsDevice || item.pick == GigItem::Pick::PadInput))
            done[3] = false;
    done[4] = session.settings.setupDone();
    return done;
}


namespace
{
    constexpr int numSteps = 5;
    const char* const stepNames[numSteps] = { "Your audio interface", "Where are we playing?", "Your set", "Your devices", "Try it" };
    const char* const stepShort[numSteps] = { "1 Interface", "2 Place", "3 Set", "4 Devices", "5 Try it" };
    const char* const stepOpen[numSteps] = { "No interface is open, or not the one you chose.", "No place picked yet.", "The set has no songs yet.",
                                             "A device is missing or not picked.", "Not tried yet." };

    // the lights' ways out
    const OutputMode lightModes[] = { OutputMode::Off, OutputMode::MidiDevice, OutputMode::OpenDmx, OutputMode::ArtNet, OutputMode::Sacn, OutputMode::UsbPro };
    const juce::StringArray lightModeNames { "Off (no lights)", "DoReMiDi box (a MIDI device)", "Open DMX cable", "Art-Net (the venue's network)",
                                             "sACN / E1.31 (the venue's network)", "Enttec DMX USB Pro" };
    int lightModeIndex (OutputMode m)
    {
        for (int i = 0; i < 6; ++i) if (lightModes[i] == m) return i;
        return 1;   // (the plugin's MIDI out: the DoReMiDi box)
    }
    bool network (OutputMode m) { return m == OutputMode::ArtNet || m == OutputMode::Sacn; }

    struct SetupSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        int step = 0;
        setup::Scroll scroll;
        std::array<bool, numSteps> done {};
        double doneAt = -1.0e9;
        // step 1
        bool showMore = false, allOutputs = false;
        juce::String typeShown;
        // step 2
        setup::PlaceEditor editor;
        bool editing = false;
        // step 3
        setup::Report report;
        // step 4
        std::map<int, juce::String> testSaid;
        juce::String everHeard;
        // step 5
        double playingUntil = 0.0;

        SetupSheet (Frontend& f, int startStep) : front (f), session ((*f.app)), editor (f), report (f)
        {
            width = 840; height = 500;
            keepUnder = true;   // a question or a sheet it asks for (a new song, a device track) comes over it, and it's back after
            if (startStep < 0)
            {
                // opened again later: the first step that still has something open
                const auto d = setupStepsDone (session);
                startStep = 0;
                while (startStep < numSteps - 1 && d[(size_t) startStep]) ++startStep;
            }
            show (startStep);
        }

        void show (int s)
        {
            stopTry();
            step = juce::jlimit (0, numSteps - 1, s);
            scroll = {};
            editing = false;
            doneAt = -1.0e9;
            title = "Setup " + juce::String (step + 1) + ": " + stepNames[step];
        }

        void stopTry()
        {
            if (playingUntil > 0.0 && session.isPlaying()) session.stop();
            playingUntil = 0.0;
        }

        void closed() override { stopTry(); }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            // which steps have nothing open (the gig check reads the disk: once a second)
            if (const double now = juce::Time::getMillisecondCounterHiRes(); now - doneAt > 1000.0) { doneAt = now; done = setupStepsDone (session); }
            const int ch = h - 3 - 27;
            switch (step)
            {
                case 0: drawAudio (u, x, y + 3, w, ch); break;
                case 1: drawWhere (u, x, y + 3, w, ch); break;
                case 2: drawSet (u, x, y + 3, w, ch); break;
                case 3: drawDevices (u, x, y + 3, w, ch); break;
                default: drawTry (u, x, y + 3, w, ch); break;
            }
            steps (u, x, y + h - 18, w);
        }

        //==============================================================================
        // Back, the steps, Next (Done on the last)
        void steps (Ui& u, int x, int y, int w)
        {
            const auto& c = u.c;
            u.s.dots (x, y - 6, w, 1, c.line);
            {
                BtnOpts o; o.icon = "left"; o.tip = "Back to the step before";
                if (step > 0) o.act = [this] { show (step - 1); }; else o.text = c.line;
                u.btn ("s_back", x, y, "Back", o);
            }
            const bool last = step + 1 >= numSteps;
            const juce::String nextLabel = last ? "Done" : "Next";
            {
                BtnOpts o; o.icon = last ? "check" : "right"; o.on = true;
                o.tip = last ? juce::String ("Setup is done: the Gig check shows everything a show needs, in one list")
                             : juce::String ("On to the next step. What you picked here is kept; a step you leave as it is can be done any time later");
                o.act = [this, last]
                {
                    if (! last) { show (step + 1); return; }
                    session.settings.setSetupDone (true);
                    keepUnder = false;   // (the gig check takes its place)
                    openGigCheck (front, false);
                };
                u.btn ("s_next", x + w - Ui::btnW (nextLabel), y, nextLabel, o);
            }
            // the steps between, each with a tick once it has nothing open
            int all = 0;
            for (const auto* n : stepShort) all += Ui::btnW (n) + 6;
            const bool shortLabels = all - 6 > w - 2 * (Ui::btnW ("Back") + 12);
            if (shortLabels) { all = 0; for (int i = 0; i < numSteps; ++i) all += Ui::btnW (juce::String (i + 1)) + 6; }
            int bx = x + (w - (all - 6)) / 2;
            for (int i = 0; i < numSteps; ++i)
            {
                const juce::String label = shortLabels ? juce::String (i + 1) : juce::String (stepShort[i]);
                BtnOpts o; o.on = i == step; o.act = [this, i] { show (i); };
                if (done[(size_t) i]) { o.icon = "check"; o.text = c.ok; }
                o.tip = "Step " + juce::String (i + 1) + ", " + stepNames[i] + ": " + (done[(size_t) i] ? juce::String ("done. Click to look at it again") : "still open. " + juce::String (stepOpen[i]));
                bx += u.btn (id ("s_step", i), bx, y, label, o) + 6;
            }
        }

        //==============================================================================
        // step 1: the audio interface, with a test tone per output
        void drawAudio (Ui& u, int x, int y, int w, int h)
        {
            const auto& c = u.c;
            auto& e = session.engine;
            int cy = scroll.begin (u, "s1_scroll", x, y, w, h);
            const int cw = scroll.width();
            cy += u.wrap (x, cy, cw,
                         #if JUCE_WINDOWS
                          "Which box does the sound come out of? On Windows pick the driver ASIO when your interface has one (X32, X18/XR18: install "
                          "Behringer's USB driver first): it's the one made for playing live. Then pick the interface. Test plays a short quiet tone, "
                          "so you hear which output is which. The place you're in remembers this interface."
                         #else
                          "Which box does the sound come out of? Pick your interface. Test plays a short quiet tone on one output, so you hear which "
                          "output is which. The place you're in remembers this interface (next step)."
                         #endif
                          , c.dim) + 9;
            const int cx = x + 90, boxW = juce::jmin (cw - 90, 342);
            // the driver only where there is a choice (Windows)
            const auto types = e.deviceTypes();
            if (typeShown.isEmpty() || ! types.contains (typeShown)) typeShown = e.deviceType();
            if (types.size() > 1)
            {
                juce::StringArray items;
                for (const auto& t : types) items.add (t + (t == "ASIO" ? " (recommended)" : ""));
                u.tx (x, cy + 3, "Driver", c.hi);
                if (scroll.shows (cy, 18))
                    u.choice ("s1_driver", cx, cy, boxW, items, types.indexOf (typeShown), [this, types] (int i) { typeShown = types[i]; },
                              "The kind of driver: ASIO is the one made for playing live");
                cy += 24;
            }
            {
                u.tx (x, cy + 3, "Interface", c.hi);
                const bool here = typeShown == e.deviceType() && e.deviceName().isNotEmpty();
                if (scroll.shows (cy, 18))
                    pickBox (u, "s1_device", cx, cy, boxW, here ? e.deviceName() : juce::String ("Pick the interface"), here ? c.ink : c.dim, [this, &u, cx, by = cy, boxW]
                    {
                        // (asked when the list opens: an interface plugged in a moment ago is in it)
                        const auto names = session.engine.devicesOfType (typeShown);
                        const auto now = session.engine.deviceName();
                        std::vector<MenuItem> m;
                        for (const auto& n : names)
                        {
                            MenuItem it; it.label = n; it.on = n == now; it.tip = "The sound comes out of " + n;
                            it.act = [this, n] { session.useInterface (typeShown, n); };
                            m.push_back (it);
                        }
                        if (names.isEmpty()) { MenuItem it; it.label = "(no interface found)"; it.off = true; m.push_back (it); }
                        u.menu (std::move (m), cx, by + 18, boxW, 18);
                    }, "The interface the sound comes out of");
                cy += 24;
            }
            // what's open, and what to do when nothing is
            const bool open = e.isOpen();
            const auto wanted = e.wantedDevice();
            const auto status = open ? "Open: " + e.deviceName() + ", " + juce::String (e.numOutputs()) + (e.numOutputs() == 1 ? " output" : " outputs")
                                     : e.deviceError().isNotEmpty() ? "\"" + (wanted.isNotEmpty() ? wanted : juce::String ("The interface")) + "\" doesn't start."
                                                                    : juce::String ("No interface is open. Is it plugged in and switched on?");
            u.tx (x, cy, Ui::fit (status, cw / 6), open ? c.ok : c.bad);
            u.region ("s1_status", x, cy, cw, 12).tip = status;
            cy += 15;
            juce::String more;
            if (! open && e.deviceError().isNotEmpty()) more = "Is another program using it (REAPER)? Close it and pick the interface again. What the driver says: " + e.deviceError();
            else if (! open)
                more =
                      #if JUCE_WINDOWS
                       "For an X32 or X18: is Behringer's USB driver installed? Driver should say ASIO.";
                      #else
                       "Plug it in and switch it on: it shows up under Interface by itself.";
                      #endif
            else if (suggestedLayout (session.layouts(), e.deviceName(), e.numOutputs()) >= 0) more = "On an X32 or X18 the outputs arrive as \"Card\" or \"USB\" inputs: route them to channels on the desk.";
            else if (e.bufferSize() > 0 && ! showMore)
                more = "Buffer " + juce::String (e.bufferSize()) + " samples, " + juce::String ((int) e.sampleRate()) + " Hz" + (e.bufferSize() >= 256 && e.bufferSize() <= 1024 ? ": safe for a show." : ".");
            if (more.isNotEmpty()) cy += u.wrap (x, cy, cw, more, c.dim);
            cy += 9;
            // the sample rate and the buffer, behind More settings
            if (scroll.shows (cy, 18))
                lamp (u, "s1_more", x, cy, "More settings", showMore, [this] { showMore = ! showMore; },
                      "Sound problems? The sample rate and the buffer: right as they are for most interfaces. The Gig check says when they aren't");
            cy += 24;
            if (showMore)
            {
                juce::StringArray rates, buffers;
                const auto rateList = e.sampleRates();
                const auto bufferList = e.bufferSizes();
                for (double r : rateList) rates.add (juce::String ((int) r) + " Hz");
                for (int b : bufferList) buffers.add (juce::String (b) + " samples");
                int rateAt = -1, bufferAt = -1;
                for (int i = 0; i < rateList.size(); ++i) if ((int) rateList[i] == (int) e.sampleRate()) rateAt = i;
                for (int i = 0; i < bufferList.size(); ++i) if (bufferList[i] == e.bufferSize()) bufferAt = i;
                u.tx (x, cy + 3, "Sample rate", c.hi);
                if (scroll.shows (cy, 18))
                    u.choice ("s1_rate", cx, cy, 120, rates, rateAt, [this, rateList] (int i) { session.engine.setSampleRate (rateList[i]); }, "The sample rate the interface runs at", rates.isEmpty());
                u.tx (cx + 132, cy + 3, "Buffer", c.hi);
                if (scroll.shows (cy, 18))
                    u.choice ("s1_buffer", cx + 132 + 42, cy, 138, buffers, bufferAt, [this, bufferList] (int i) { session.engine.setBufferSize (bufferList[i]); },
                              "256 or 512 is safe for a show. Smaller answers faster but can crackle", buffers.isEmpty());
                cy += 24;
            }
            // a test tone per output: the first eight (what the places Hedron comes with use), the rest behind All outputs
            u.tx (x, cy, "Test an output", c.hi);
            cy += 15;
            const int outs = e.numOutputs(), n = juce::jmin (allOutputs ? 32 : 8, outs);
            if (outs <= 0) { u.tx (x, cy, "(no outputs: no interface is open)", c.dim); cy += 12; }
            int bx = x;
            for (int i = 0; i < n; ++i)
            {
                const auto label = juce::String (i + 1);
                if (bx + Ui::btnW (label) > x + cw) { bx = x; cy += 24; }
                BtnOpts o; o.icon = "play"; o.tip = "Plays a short quiet tone on output " + label;
                o.act = [this, i] { session.engine.testTone ({ i, true, 1.0f }); };
                if (scroll.shows (cy, 18)) u.btn (id ("s1_test", i), bx, cy, label, o);
                bx += Ui::btnW (label) + 6;
            }
            if (! allOutputs && outs > 8)
            {
                if (scroll.shows (cy, 18)) bx += lamp (u, "s1_all", bx + 6, cy, "All outputs", false, [this] { allOutputs = true; }, "A test for every output, not only the first eight");
            }
            if (n > 0) cy += 24;
            scroll.end (u, cy);
        }

        //==============================================================================
        // step 2: where are we? The places to pick from; the place's editor in the step
        void drawWhere (Ui& u, int x, int y, int w, int h)
        {
            const auto& c = u.c;
            if (editing)
            {
                BtnOpts o; o.icon = "left"; o.act = [this] { editing = false; }; o.tip = "Back to the places";
                u.btn ("s2_places", x, y, "Places", o);
                u.tx (x + Ui::btnW ("Places") + 12, y + 3, Ui::fit ("What goes where in " + editor.placeName(), (w - Ui::btnW ("Places") - 12) / 6), c.info);
                editor.intro = h >= 330;
                editor.draw (u, x, y + 27, w, h - 27);
                return;
            }
            int cy = y;
            cy += u.wrap (x, cy, w, "The place decides which output each sound goes to, and remembers the interface you play on there. Until you pick one, "
                                    "everything plays on outputs 1/2: right for headphones or the computer's speakers. In the rehearsal room or at a concert "
                                    "the click and the cues go to the in-ears and the rest to the PA: pick that place. You can pick another any time on the "
                                    "Set page (Playing at).", c.dim) + 9;
            const auto layouts = session.layouts();
            const auto names = session.outputNames();
            const int outs = session.engine.numOutputs();
            const bool chosen = session.placeChosen();
            const int now = session.layoutIndex();
            const int suggested = suggestedLayout (layouts, session.engine.deviceName(), outs);
            const int bottom = y + h - 24;
            u.list ("s2_list", x, cy, w, bottom - 6 - cy, (int) layouts.size(), 30, [&] (int i, int rx, int rowY, int rw)
            {
                const auto& l = layouts[(size_t) i];
                const int needs = outputsNeeded (l);
                const bool isChosen = chosen && i == now, fits = outs <= 0 || needs <= outs;
                const auto words = layoutInWords (l, names) + (l.deviceName.isNotEmpty() ? "  On " + l.deviceName + "." : juce::String());
                juce::String note;
                if (! fits) note = "needs " + juce::String (needs) + " outputs, this interface has " + juce::String (outs);
                else if (i == suggested) note = "suggested: your interface looks like the mixer";
                else if (! chosen && i == now) note = "in use until you pick";
                const auto rid = id ("s2_place", i);
                const bool over = u.hot (rid);
                if (isChosen) u.s.block (rx, rowY, rw, 27, over ? c.selhi : c.sel, 1);
                else if (over) u.s.block (rx, rowY, rw, 27, c.faint, 1);
                const Px main = isChosen ? c.on : fits ? c.hi : c.dim, sub = isChosen ? c.on : c.dim;
                u.icon (isChosen ? "lampon" : "lamp", rx + 3, rowY + 2, main);
                const int noteW = juce::jmin (textWidth (note), rw * 3 / 5);
                u.tx (rx + 15, rowY + 1, Ui::fit (l.name, (rw - 15 - noteW - 12) / 6), main);
                if (note.isNotEmpty()) u.txr (rx + rw - 3, rowY + 1, Ui::fit (note, noteW / 6), isChosen ? c.on : ! fits ? c.bad : i == suggested ? c.warn : c.dim);
                u.tx (rx + 15, rowY + 14, Ui::fit (words, (rw - 18) / 6), sub);
                auto& r = u.region (rid, rx, rowY, rw, 27);
                r.on = isChosen;
                r.click = [this, name = l.name] { session.chooseLayout (name); };
                r.tip = fits ? "Play here: " + words : juce::String ("This place uses outputs your interface doesn't have. Pick it anyway and the Gig check says what's missing");
            });
            const auto status = session.engine.isOpen() ? "Your interface: " + session.engine.deviceName() + ", " + juce::String (outs) + (outs == 1 ? " output." : " outputs.")
                                                        : juce::String ("No audio interface is open (step 1).");
            u.tx (x, bottom + 3, Ui::fit (status, (w - Ui::btnW ("Edit") - 12) / 6), c.dim);
            BtnOpts o; o.icon = "pencil"; o.act = [this] { editing = true; editor.shown.clear(); };
            o.tip = "Change which output each role goes to in a place, rename it, name the outputs, or make a new place (another room, another interface)";
            u.btn ("s2_edit", x + w - Ui::btnW ("Edit"), bottom, "Edit", o);
        }

        //==============================================================================
        // step 3: the set (the demo, songs from audio files, a Hedron set, a REAPER project, an empty one)
        void drawSet (Ui& u, int x, int y, int w, int h)
        {
            const auto& c = u.c;
            int cy = y;
            cy += u.wrap (x, cy, w, "The set is what you play: the songs in order, each with its audio files, MIDI changes and light show. New to Hedron? Try "
                                    "the demo: two songs with their light show, nothing of your own needed. Your own songs: from their audio files, a Hedron "
                                    "set, or a REAPER project (read as it is, never changed).", c.dim) + 9;
            struct Way { const char* bid; const char* icon; const char* verb; const char* what; std::function<void()> act; const char* tip; };
            const Way ways[] = {
                { "s3_demo", "play", "Try", "the demo: two songs with a light show", [this] { session.openDemo(); },
                  "Opens the demo set: two songs with their light show on their band's rig. Press Play and watch the Show page" },
                { "s3_open", "open", "Open", "a Hedron set", [this] { session.openSet(); }, "Open a Hedron set (asks to save this one first)" },
                { "s3_song", "plus", "Add", "a song from its audio files", [this] { session.addSongFromFiles(); },
                  "Pick the song's audio files (backing track, click, guide...). Hedron asks what each one is, the song's name and its tempo" },
                { "s3_reaper", "open", "Open", "a REAPER project (never changed)", [this] { session.openReaperProject(); },
                  "Your .RPP: its songs, tracks, click, MIDI and light show come over; the project itself isn't changed" },
                { "s3_new", "plus", "New", "an empty set", [this] { session.newSet(); }, "Start an empty set (asks to save this one first)" } };
            const bool two = w >= 520;
            const int colW = two ? (w - 12) / 2 : w;
            for (int i = 0; i < 5; ++i)
            {
                const int col = two ? i % 2 : 0, row = two ? i / 2 : i;
                const int bx = x + col * (colW + 12), by = cy + row * 24;
                BtnOpts o; o.icon = ways[i].icon; o.act = ways[i].act; o.tip = ways[i].tip; o.w = 57;
                if (i == 0) o.on = true;   // (the newcomer's way in)
                u.btn (ways[i].bid, bx, by, ways[i].verb, o);
                u.tx (bx + 63, by + 3, Ui::fit (ways[i].what, (colW - 63) / 6), c.ink);
            }
            cy += (two ? 3 : 5) * 24 + 3;
            u.s.dots (x, cy - 6, w, 1, c.line);
            report.draw (u, x, cy + 3, w, y + h - cy - 3);
        }

        //==============================================================================
        // step 4: the devices: each MIDI track's (with a test), the lights' way out, the foot switch, the pads' input
        juce::String sendTest (int track)
        {
            // the track's first change in the set goes to its device; what happened, in words
            const auto& set = session.set();
            if (! juce::isPositiveAndBelow (track, (int) set.tracks.size())) return {};
            const auto& t = set.tracks[(size_t) track];
            if (t.midiDevice.isEmpty()) return "Pick the device first.";
            for (const auto& sg : songsOf (set))
            {
                const auto changes = midiChanges (t, sg);
                if (changes.empty()) continue;
                const bool ok = session.engine.sendNow (t.midiDevice, midiChangeMessages (changes.front(), t.midiChannel > 0 ? t.midiChannel : 1));
                return ok ? "Sent " + midiChangeText (changes.front(), helixModel (t.name, t.midiDevice)) + " (" + sg.name + "): did it switch?" : "\"" + t.midiDevice + "\" isn't connected.";
            }
            // no change in the set yet: the first program, so there's something to see
            MidiChange first;
            const bool ok = session.engine.sendNow (t.midiDevice, midiChangeMessages (first, t.midiChannel > 0 ? t.midiChannel : 1));
            return ok ? juce::String ("Sent Program 0 (the track has no changes yet): did it switch?") : "\"" + t.midiDevice + "\" isn't connected.";
        }

        bool pluginOut() const { return session.processor.readShow ([] (const Show& s) { return s.output.mode; }) == OutputMode::MidiPluginOut; }

        /** The lights go out this way: the device that fits (the one chosen before, a DoReMiDi box,
            the one cable), then applied. */
        void useLights (OutputMode m)
        {
            const auto out = session.processor.readShow ([] (const Show& s) { return s.output; });
            const auto wanted = out.mode == OutputMode::MidiPluginOut ? session.engine.lightsDevice() : out.deviceName;
            juce::String dev;
            if (network (m)) dev = netdmx::addressFromText (wanted);
            else if (m != OutputMode::Off)
            {
                const auto names = OutputThread::listDevices (m);
                int pick = m == OutputMode::MidiDevice ? matchMidiDevice (names, wanted) : names.indexOf (wanted);
                if (pick < 0 && m == OutputMode::MidiDevice)
                    for (int i = 0; i < names.size(); ++i)
                        if (names[i].containsIgnoreCase ("doremidi") || names[i].containsIgnoreCase ("mtd")) { pick = i; break; }
                if (pick < 0 && names.size() == 1 && (m == OutputMode::OpenDmx || m == OutputMode::UsbPro)) pick = 0;
                if (pick >= 0) dev = names[pick];
            }
            applyLights (m, dev);
        }

        void applyLights (OutputMode m, const juce::String& dev)
        {
            if (m == OutputMode::MidiDevice && pluginOut())
            {
                session.engine.setLightsDevice (dev);   // the show from REAPER stays as it is; the app sends its MIDI here
                return;
            }
            session.processor.editShow ([&] (Show& s) { s.output.mode = m; s.output.deviceName = m == OutputMode::Off ? juce::String() : dev; });
            session.processor.applyOutputSettings();
        }

        void drawDevices (Ui& u, int x, int y, int w, int h)
        {
            const auto& c = u.c;
            const auto& set = session.set();
            int cy = scroll.begin (u, "s4_scroll", x, y, w, h);
            const int cw = scroll.width();
            cy += u.wrap (x, cy, cw, "What Hedron talks to besides the audio interface. Pick each device and try it. Every row can stay empty: nothing here keeps "
                                     "the set from playing, and the Gig check tells you what's still open.", c.dim) + 9;
            const int boxW = juce::jmin (246, cw * 36 / 100);
            auto heading = [&] (const juce::String& t) { u.tx (x, cy, t, c.info); cy += 15; };

            // each MIDI track's device, with a test
            heading ("Helix units and other devices the set sends MIDI to");
            const auto outs = session.engine.midiOutputs();
            bool any = false;
            for (int i = 0; i < (int) set.tracks.size(); ++i)
            {
                const auto& t = set.tracks[(size_t) i];
                if (t.kind != SetTrack::Kind::Midi) continue;
                any = true;
                const int nameW = juce::jmin (150, cw * 22 / 100);
                u.tx (x, cy + 3, Ui::fit (t.name, nameW / 6 - 1), c.hi);
                const int at = matchMidiDevice (outs, t.midiDevice);
                const auto text = t.midiDevice.isEmpty() ? juce::String ("Pick the device") : t.midiDevice + (at < 0 ? "  (not connected)" : "");
                const int bx = x + nameW;
                if (scroll.shows (cy, 18))
                {
                    pickBox (u, id ("s4_dev", i), bx, cy, boxW, text, t.midiDevice.isEmpty() || at < 0 ? c.bad : c.ink, [this, &u, i, bx, by = cy, boxW]
                    {
                        const auto now = session.engine.midiOutputs();
                        const auto& tr = session.set().tracks;
                        const auto was = juce::isPositiveAndBelow (i, (int) tr.size()) ? tr[(size_t) i].midiDevice : juce::String();
                        auto use = [this, i] (const juce::String& n)
                        {
                            session.edit ("MIDI device", [&] (ShowSet& s) { if (juce::isPositiveAndBelow (i, (int) s.tracks.size())) s.tracks[(size_t) i].midiDevice = n; });
                        };
                        std::vector<MenuItem> m;
                        MenuItem none; none.label = "(none)"; none.on = was.isEmpty(); none.act = [use] { use ({}); }; none.tip = "No device";
                        m.push_back (none);
                        const int k = matchMidiDevice (now, was);
                        for (int j = 0; j < now.size(); ++j)
                        {
                            MenuItem it; it.label = now[j]; it.on = j == k; it.act = [use, n = now[j]] { use (n); }; it.tip = "Sends to " + now[j];
                            m.push_back (it);
                        }
                        if (was.isNotEmpty() && k < 0) { MenuItem it; it.label = was + "  (not connected)"; it.on = true; it.off = true; m.push_back (it); }
                        u.menu (std::move (m), bx, by + 18, boxW, 18);
                    }, "The device \"" + t.name + "\" sends program and control changes to");
                    BtnOpts o; o.icon = "play"; o.tip = "Sends the first change this track has in the set to the device, right now: does it switch?";
                    o.act = [this, i] { testSaid[i] = sendTest (i); };
                    u.btn (id ("s4_test", i), bx + boxW + 6, cy, "Test", o);
                }
                const int sx = bx + boxW + 6 + Ui::btnW ("Test") + 12;
                if (const auto it = testSaid.find (i); it != testSaid.end() && x + cw - sx > 30)
                {
                    u.tx (sx, cy + 3, Ui::fit (it->second, (x + cw - sx) / 6), c.dim);
                    u.region (id ("s4_said", i), sx, cy, x + cw - sx, 18).tip = it->second;
                }
                cy += 24;
            }
            {
                int bx = x;
                if (! any) bx += u.tx (x, cy + 3, "This set has no track for a device yet.", c.dim) + 12;
                BtnOpts o; o.icon = "plus"; o.act = [this] { front.open (makeDeviceTrackSheet (front)); };
                o.tip = "A track for a device (Helix, amp...): it sends program and control changes while the songs play. Its changes are added per song on the Set page";
                if (scroll.shows (cy, 18)) u.btn ("s4_add", bx, cy, "Add", o);
                cy += 30;
            }

            // the lights: which way out, the device (or the network's address), what it says
            heading ("Lights");
            {
                const auto out = session.processor.readShow ([] (const Show& s) { return s.output; });
                const bool plugin = out.mode == OutputMode::MidiPluginOut;
                const auto mode = plugin ? OutputMode::MidiDevice : out.mode;
                const auto dev = plugin ? session.engine.lightsDevice() : out.deviceName;
                const int modeW = juce::jmin (222, cw * 34 / 100), scanW = Ui::btnW ("Scan"), dx = x + modeW + 6, dw = cw - modeW - 6 - scanW - 6;
                if (scroll.shows (cy, 18))
                {
                    u.choice ("s4_mode", x, cy, modeW, lightModeNames, lightModeIndex (out.mode), [this] (int i) { useLights (lightModes[i]); }, "The lights go out through");
                    if (network (mode))
                    {
                        // every node (receiver) on the network, or the address typed in
                        FieldOpts fo; fo.hint = netdmx::everyoneLabel (mode); fo.tip = "Where the lights' data goes: empty for every node, or an address (type, then Return)";
                        fo.commit = [this, mode] (const juce::String& t) { applyLights (mode, netdmx::addressFromText (t)); };
                        u.field ("s4_addr", dx, cy, dw, netdmx::addressFromText (dev), fo);
                    }
                    else
                        pickBox (u, "s4_ldev", dx, cy, dw, mode == OutputMode::Off ? juce::String ("-") : dev.isEmpty() ? juce::String ("Pick the device") : dev, dev.isEmpty() ? c.dim : c.ink,
                                 [this, &u, mode, dx, by = cy, dw]
                                 {
                                     const auto names = OutputThread::listDevices (mode);
                                     std::vector<MenuItem> m;
                                     for (const auto& n : names) { MenuItem it; it.label = n; it.act = [this, mode, n] { applyLights (mode, n); }; it.tip = "The lights' data goes to " + n; m.push_back (it); }
                                     if (names.isEmpty()) { MenuItem it; it.label = "(nothing found: is it plugged in?)"; it.off = true; m.push_back (it); }
                                     u.menu (std::move (m), dx, by + 18, dw, 18);
                                 }, "The device the lights' data goes to", mode == OutputMode::Off);
                    BtnOpts o; o.icon = "search"; o.tip = "Looks again for the box or the cable (after plugging it in)";
                    if (mode != OutputMode::Off && ! network (mode)) o.act = [this, mode] { useLights (mode); }; else o.text = c.line;
                    u.btn ("s4_scan", x + cw - scanW, cy, "Scan", o);
                }
                cy += 24;
                const bool off = mode == OutputMode::Off, none = ! off && ! network (mode) && dev.isEmpty();
                const bool good = plugin ? session.engine.connectedOutput (session.engine.lightsDevice()).isNotEmpty() : session.processor.isOutputHealthy();
                const auto said = off ? juce::String ("No lights. That's fine: go on.")
                                : none ? juce::String ("No box picked yet. No lights today? Pick Off.")
                                : plugin ? (good ? "The lights get their data: " + session.engine.lightsDevice() + "." : "\"" + session.engine.lightsDevice() + "\" isn't connected.")
                                         : session.processor.getOutputStatus();
                u.tx (x, cy, Ui::fit (said, cw / 6), off || none ? c.dim : good ? c.ok : c.bad);
                u.region ("s4_lstatus", x, cy, cw, 12).tip = said;
                cy += 21;
            }

            // the foot switch's input, and whether it sends
            heading ("Foot switch or controller");
            {
                const auto ins = session.engine.midiInputs();
                const auto chosen = session.engine.controlMap().input;
                const int at = matchMidiDevice (ins, chosen);
                if (scroll.shows (cy, 18))
                    pickBox (u, "s4_foot", x, cy, boxW, chosen.isEmpty() ? juce::String ("(none)") : chosen + (at < 0 ? "  (not connected)" : ""), chosen.isEmpty() ? c.dim : at < 0 ? c.bad : c.ink,
                             [this, &u, by = cy, x, boxW]
                             {
                                 const auto now = session.engine.midiInputs();
                                 const auto was = session.engine.controlMap().input;
                                 auto use = [this] (const juce::String& n)
                                 {
                                     auto map = session.engine.controlMap();
                                     map.input = n;
                                     session.engine.setControlMap (map);
                                     session.sendChangeMessage();
                                 };
                                 std::vector<MenuItem> m;
                                 MenuItem none; none.label = "(none)"; none.on = was.isEmpty(); none.act = [use] { use ({}); }; none.tip = "No foot switch: Space and the buttons play and stop";
                                 m.push_back (none);
                                 const int k = matchMidiDevice (now, was);
                                 for (int j = 0; j < now.size(); ++j)
                                 {
                                     MenuItem it; it.label = now[j]; it.on = j == k; it.act = [use, n = now[j]] { use (n); }; it.tip = "The foot switch is on " + now[j];
                                     m.push_back (it);
                                 }
                                 if (was.isNotEmpty() && k < 0) { MenuItem it; it.label = was + "  (not connected)"; it.on = true; it.off = true; m.push_back (it); }
                                 u.menu (std::move (m), x, by + 18, boxW, 18);
                             }, "The MIDI input your foot switch or controller is on. Press a pedal: the line beside it says if anything arrives");
                const bool heard = at >= 0 && session.engine.heardFrom (ins[at], 700.0);
                if (heard) everHeard = chosen;
                const auto said = chosen.isEmpty() ? juce::String ("No foot switch: Space and the buttons play and stop.")
                                : at < 0 ? juce::String ("It isn't connected.")
                                : heard ? juce::String ("It's sending: connected.")
                                : everHeard == chosen ? juce::String ("Connected. What each pedal does: Pedals (right).")
                                                      : juce::String ("Press a pedal now: this line says if it arrives.");
                const int sx = x + boxW + 12;
                // what each pedal does: the foot switch sheet (it comes over Setup, and Setup is back after it)
                const int fw = Ui::btnW ("Pedals"), fx = x + cw - fw;
                // what comes in on every input: the MIDI monitor (Setup is back after it)
                const int mw = Ui::btnW ("Monitor"), mx = fx - 6 - mw;
                if (scroll.shows (cy, 18))
                {
                    BtnOpts fo; fo.icon = "gear"; fo.act = [this] { openFootSwitch (front); };
                    fo.tip = "What each pedal does: play / stop, next song, next part, the sample pads (Learn, then press the pedal)";
                    u.btn ("s4_pedals", fx, cy, "Pedals", fo);
                    BtnOpts mo; mo.icon = "eye"; mo.act = [this] { openMidiMonitor (front); };
                    mo.tip = "The MIDI monitor: every message that comes in on any input, and what Hedron does with it";
                    u.btn ("s4_monitor", mx, cy, "Monitor", mo);
                }
                u.tx (sx, cy + 3, Ui::fit (said, (mx - 6 - sx) / 6), chosen.isEmpty() ? c.dim : at < 0 ? c.bad : heard ? c.ok : c.dim);
                u.region ("s4_fstatus", sx, cy, mx - 6 - sx, 18).tip = said;
                cy += 30;
            }

            // the inputs that fire the sample pads
            heading ("Sample pads");
            {
                const auto pads = session.engine.padInputs();
                if (scroll.shows (cy, 18))
                    pickBox (u, "s4_pads", x, cy, boxW, pads.isEmpty() ? juce::String ("No MIDI input: pick one") : pads.joinIntoString (", "), pads.isEmpty() ? c.dim : c.ink,
                             [this, &u, by = cy, x, boxW] { setup::padInputsMenu (u, session, x, by + 18, juce::jmax (boxW, 240)); },
                             "Which MIDI inputs fire the sample pads. Only the ticked ones do, so a Helix or keyboard sending the same note can't set a pad off");
                const int sx = x + boxW + 12;
                cy += u.wrap (sx, cy + 3, x + cw - sx, "A pad controller or keyboard that fires the sample pads by MIDI note. None: pads by click and key.", c.dim);
                cy += 9;
            }
            scroll.end (u, cy);
        }

        //==============================================================================
        // step 5: try it: the first song's first ten seconds, and what should be heard where
        void drawTry (Ui& u, int x, int y, int w, int h)
        {
            const auto& c = u.c;
            const double nowMs = juce::Time::getMillisecondCounterHiRes();
            if (playingUntil > 0.0 && (nowMs > playingUntil || ! session.isPlaying()))
            {
                if (session.isPlaying()) session.stop();
                playingUntil = 0.0;
            }
            int cy = scroll.begin (u, "s5_scroll", x, y, w, h);
            const int cw = scroll.width();
            cy += u.wrap (x, cy, cw, "Play the start of the first song and listen: is every sound where it should be? If something is missing, Back takes you to "
                                     "the step for it. Done shows the Gig check: everything a show needs, in one list.", c.dim) + 9;
            const auto& set = session.set();
            const auto songs = songsOf (set);
            const bool playing = session.isPlaying();
            {
                BtnOpts o; o.icon = playing ? "stop" : "play"; o.on = ! playing && ! songs.empty();
                o.tip = playing ? juce::String ("Stop") : juce::String ("Plays the first ten seconds of the first song");
                if (! songs.empty() || playing)
                    o.act = [this]
                    {
                        if (session.isPlaying()) { session.stop(); playingUntil = 0.0; return; }
                        session.goToSong (0);
                        session.playAnyway();
                        playingUntil = juce::Time::getMillisecondCounterHiRes() + 10000.0;
                    };
                else o.text = c.line;
                o.w = Ui::btnW ("Play");
                if (scroll.shows (cy, 18)) u.btn ("s5_play", x, cy, playing ? "Stop" : "Play", o);
                const int problems = gigProblems (session.gigCheck());
                const auto said = problems == 0 ? juce::String ("Nothing in the way.")
                                                : juce::String (problems) + (problems == 1 ? " thing won't work yet: Done shows it, with its fix." : " things won't work yet: Done shows them, each with its fix.");
                const int sx = x + o.w + 12;
                u.tx (sx, cy + 3, Ui::fit (said, (x + cw - sx) / 6), problems == 0 ? c.ok : c.warn);
                u.region ("s5_status", sx, cy, x + cw - sx, 18).tip = said;
                cy += 30;
            }
            if (songs.empty()) { cy += u.wrap (x, cy, cw, "There is no song to play yet: step 3 opens your set or makes a song.", c.ink); scroll.end (u, cy); return; }
            const auto place = session.layout();
            const auto names = session.outputNames();
            const int outs = session.engine.numOutputs();
            std::array<bool, kRoles> used {};
            for (const auto& t : set.tracks)
                if (t.kind == SetTrack::Kind::Audio && ! t.muted && ! t.ownOutputs && ! t.clips.empty()) used[(size_t) t.role] = true;
            if (set.metronome.on) used[(size_t) Role::Click] = true;
            if (set.cues.on) used[(size_t) Role::Cues] = true;
            static const char* const what[kRoles] = { "the backing track", "the samples", "the click", "the spoken cues", "the other tracks", "the original song" };
            u.tx (x, cy, Ui::fit ("You should hear (" + (session.placeChosen() ? place.name : juce::String ("no place picked: everything on outputs 1/2")) + "):", cw / 6), c.hi);
            cy += 15;
            for (Role r : { Role::Click, Role::Cues, Role::Song, Role::Samples, Role::Other, Role::Original })
            {
                if (! used[(size_t) r]) continue;
                const auto& o = place.outputs[(size_t) r];
                cy += u.wrap (x + 18, cy, cw - 18, juce::String (what[(int) r]) + (o.empty() ? juce::String (r == Role::Original ? ": not in this place (it's for programming the lights at home)" : ": nowhere in this place")
                                                                                             : " on " + routeLabel (names, outs, o)), o.empty() && r != Role::Original ? c.warn : c.ink);
            }
            cy += 6;
            int midi = 0;
            for (const auto& t : set.tracks) if (t.kind == SetTrack::Kind::Midi && ! t.midiItems.empty()) ++midi;
            u.tx (x, cy, "You should see:", c.hi);
            cy += 15;
            if (midi > 0) { u.tx (x + 18, cy, midi == 1 ? "the device switch to the song's first sound" : "the devices switch to the song's first sound", c.ink); cy += 12; }
            u.tx (x + 18, cy, "the lights, if the song has a light show", c.ink);
            cy += 12;
            scroll.end (u, cy);
        }
    };
}

void openSetup (Frontend& f, int step) { f.open (std::make_unique<SetupSheet> (f, step)); }

//==============================================================================
SessionSheets::SessionSheets (Frontend& f) : session ((*f.app))
{
    // (the handlers there were, given back when the tube goes)
    setupWas = session.onShowSetup;
    gigWas = session.onShowGigCheck;
    reportWas = session.onShowReport;
    session.onShowSetup = [&f] { openSetup (f, -1); };
    session.onShowGigCheck = [&f] (bool beforePlay) { openGigCheck (f, beforePlay); };
    // (Setup's step 3 shows the report itself)
    session.onShowReport = [&f] { if (! f.sheetTitle().startsWith ("Setup")) openReport (f); };
}

SessionSheets::~SessionSheets()
{
    session.onShowSetup = setupWas;
    session.onShowGigCheck = gigWas;
    session.onShowReport = reportWas;
}

}
