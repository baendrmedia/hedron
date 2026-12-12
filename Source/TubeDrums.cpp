#include "TubeSet.h"
#include "TubeSheetsSetup.h"
#include "AppSession.h"
#include "FilePick.h"
#include "DrumPlugin.h"
#include "DrumTriggers.h"

// The drums played live, as the tube has them: the sheet with every drum (its note, sound, output, how hard), the
// trigger module, the delay and the drum plugin. It calls LiveDrums, as the old interface's DrumSheet does; only the
// drawing is the tube's.

namespace sl::tube
{

using namespace sl::app;

namespace
{
    MenuItem item (const juce::String& label, std::function<void()> act, const juce::String& tip = {}, bool on = false, bool off = false)
    {
        MenuItem m; m.label = label; m.act = std::move (act); m.tip = tip; m.on = on; m.off = off;
        return m;
    }

    //==============================================================================
    struct DrumsSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        LiveDrums& drums;
        std::unique_ptr<juce::FileChooser> chooser;
        bool first = false;
        std::array<int, kMaxDrums> seen {};
        std::array<double, kMaxDrums> hitAt {};

        explicit DrumsSheet (Frontend& f) : front (f), session (f.session), drums (f.session.drums)
        {
            title = "Drum triggers"; width = 684; height = 440;
            seen.fill (-1);
            drums.forgetNotes();
        }

        void closed() override { drums.forgetNotes(); }

        //==========================================================================
        void moduleMenu (Ui& u, int x, int y, int w)
        {
            const auto inputs = session.engine.midiInputs();
            const auto chosen = drums.module();
            const int at = chosen.isEmpty() ? -1 : matchMidiDevice (inputs, chosen);
            std::vector<MenuItem> m;
            m.push_back (item ("Any MIDI input", [this] { drums.setModule ({}); }, "Every input plays the drums (a note of the sample pads or the foot switch stays theirs)", chosen.isEmpty()));
            if (! inputs.isEmpty()) m.push_back ({});
            for (int i = 0; i < inputs.size(); ++i)
                m.push_back (item (inputs[i], [this, name = inputs[i]] { drums.setModule (name); }, "Only this input plays the drums", at == i));
            if (chosen.isNotEmpty() && at < 0) m.push_back (item (chosen + " (not connected)", {}, "The place's module, not plugged in", true, true));
            u.menu (std::move (m), x, y + 18, w, 18);
        }

        void pluginMenu (Ui& u, int x, int y, int w)
        {
            const auto found = findDrumPlugins();
            std::vector<MenuItem> m;
            auto load = [this] (const juce::File& f) { drums.loadPlugin (f); };
            bool some = false;
            for (const auto& p : found)
                if (p.drums) { if (! some) m.push_back (item ("Drum plugins and samplers:", {}, {}, false, true)); some = true; m.push_back (item (p.name, [load, f = p.file] { load (f); }, "It plays the drums from now on")); }
            bool others = false;
            for (const auto& p : found)
                if (! p.drums) { if (! others) { if (some) m.push_back ({}); m.push_back (item (some ? "Other plugins:" : "Your plugins:", {}, {}, false, true)); } others = true; m.push_back (item (p.name, [load, f = p.file] { load (f); }, "It plays the drums from now on")); }
            if (found.empty()) m.push_back (item ("(no VST3 plugins on this computer)", {}, {}, false, true));
            m.push_back ({});
            m.push_back (item ("Pick a plugin file (.vst3)...", [this]
            {
                pickFiles (chooser, "A VST3 drum plugin", juce::File ("/Library/Audio/Plug-Ins/VST3"), "*.vst3",
                           juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [&d = drums] (const juce::Array<juce::File>& picked) { if (! picked.isEmpty() && picked.getFirst().exists()) d.loadPlugin (picked.getFirst()); });
            }, "A .vst3 that isn't in the usual folders"));
            if (drums.hasPlugin()) m.push_back (item ("No plugin: Hedron's own sounds", [this] { drums.noPlugin(); }, "Hedron's own sounds play the drums again"));
            u.menu (std::move (m), x, y + 18, w, 18);
        }

        void soundMenu (Ui& u, int drum, int x, int y, int w)
        {
            const auto* d = drums.get (drum);
            if (d == nullptr) return;
            const bool plugged = drums.playedByPlugin (drum);
            std::vector<MenuItem> m;
            for (int i = 0; i < kBuiltInDrums; ++i)
                m.push_back (item (juce::String (builtInDrumName (i)) + " (Hedron's)", [this, drum, i] { drums.setBuiltIn (drum, i); }, "One of Hedron's own sounds",
                                   ! plugged && d->file.isEmpty() && d->sound == i));
            m.push_back ({});
            if (d->file.isNotEmpty())
            {
                const auto f = session.set().resolve (d->file);
                m.push_back (item (f.getFileName() + (f.existsAsFile() ? "" : " (missing: Hedron's plays)"), [this, drum] { drums.useFileAgain (drum); }, "Your sound file", ! plugged));
            }
            m.push_back (item ("Choose a file...", [this, drum]
            {
                pickFiles (chooser, "The drum's sound", session.set().file != juce::File() ? session.set().file.getParentDirectory()
                                                                                         : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                           AppSession::audioWildcard(), juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [&dr = drums, drum] (const juce::Array<juce::File>& picked)
                {
                    const auto f = picked.getFirst();
                    if (f.existsAsFile()) dr.setFile (drum, f);
                });
            }, "Your own sound file (WAV, AIFF, FLAC, MP3)"));
            if (drums.hasPlugin())
            {
                m.push_back ({});
                m.push_back (item (drums.pluginName() + " (plugin)", [this, drum] { drums.usePluginFor (drum); }, "The drum plugin plays it", plugged));
            }
            u.menu (std::move (m), x, y + 18, w, 18);
        }

        juce::String soundName (int drum)
        {
            const auto* d = drums.get (drum);
            if (d == nullptr) return {};
            if (drums.playedByPlugin (drum)) return drums.pluginName() + " (plugin)";
            if (d->file.isNotEmpty()) return juce::File (session.set().resolve (d->file)).getFileName();
            return builtInDrumName (d->sound);
        }

        /** A number to type (Return keeps it); empty shows the hint. */
        void number (Ui& u, const std::string& fid, int x, int y, int w, int value, int low, int high, const juce::String& hint, const juce::String& tip,
                     std::function<void (int)> set)
        {
            FieldOpts o; o.numeric = true; o.maxChars = 3; o.hint = hint; o.tip = tip;
            o.commit = [set, low, high] (const juce::String& t)
            {
                if (t.trim().isEmpty()) { if (low < 0) set (-1); return; }
                set (juce::jlimit (low, high, t.getIntValue()));
            };
            u.field (fid, x, y, w, value < 0 ? juce::String() : juce::String (value), o);
        }

        void volume (Ui& u, const std::string& sid, int x, int y, int w, float gain, const juce::String& tip, std::function<void (bool, float)> set)
        {
            SliderOpts o; o.def = 0.5f; o.snap = 0.5f; o.tip = tip;
            o.began = [this] (bool f) { if (f) first = true; };
            u.slider (sid, x, y + 3, w, gain / 2.0f, [this, set] (float v) { set (first, v * 2.0f); first = false; }, o);
        }

        //==========================================================================
        void row (Ui& u, int i, int x, int y, int w)
        {
            auto& s = u.s; const auto& c = u.c;
            const auto* d = drums.get (i);
            if (d == nullptr) return;
            const auto called = drums.nameOf (i);

            // the lamp lights up with every hit; under it how hard the last one was
            const int hits = drums.hits (i);
            if (seen[(size_t) i] < 0) seen[(size_t) i] = hits;
            if (hits != seen[(size_t) i]) { seen[(size_t) i] = hits; hitAt[(size_t) i] = u.now; }
            const bool lit = u.now - hitAt[(size_t) i] < 0.25 && hitAt[(size_t) i] > 0.0;
            s.block (x + 1, y + 5, 8, 8, d->muted ? c.faint : lit ? c.hi : c.well, 1);
            s.frame (x + 1, y + 5, 8, 8, lit ? c.hi : c.line, 1);
            if (const int v = drums.lastVelocity (i); v > 0 && hitAt[(size_t) i] > 0.0) u.tx (x, y + 25, juce::String (v), c.num);   // (three digits: 18 wide)
            u.region (id ("dlamp", i), x, y, 22, 40).tip = "Lights up when it's hit; under it how hard the last hit was (1 to 127)";

            // line 1: name, note, Learn; the sound; Test, Mute, Remove
            int lx = x + 26;
            FieldOpts n; n.hint = "Drum " + juce::String (i + 1); n.maxChars = 24; n.tip = "The drum's name: click and type";
            n.commit = [this, i] (const juce::String& t) { drums.change (i, "Name the drum", [t] (DrumTrigger& dr) { dr.name = t.trim(); }); };
            u.field (id ("dname", i), lx, y, 96, d->name, n);
            lx += 102;
            u.tx (lx, y + 3, "Note", c.dim);
            lx += textWidth ("Note") + 4;
            number (u, id ("dnote", i), lx, y, 36, d->note, -1, 127, "none", "The MIDI note that plays " + called + ", 0 to 127: click and type it, or press Learn and hit the drum",
                    [this, i] (int v) { drums.change (i, "Drum note", [v] (DrumTrigger& dr) { dr.note = v; }); });
            lx += 42;
            const bool waits = drums.learning() == i;
            lx += lamp (u, id ("dlearn", i), lx, y, "Learn", waits, [this, i, waits] { drums.learn (waits ? -1 : i); },
                        waits ? "Waiting for the drum: hit it now (click again to stop waiting)" : "Press it, then hit the drum: its note is " + called + "'s from then on") + 6;
            int rx = x + w;
            {
                BtnOpts o; o.icon = "trash"; o.act = [this, i] { drums.remove (i); }; o.tip = "Takes " + called + " out (Undo brings it back)";
                rx -= Ui::btnW ("Remove");
                u.btn (id ("dremove", i), rx, y, "Remove", o);
            }
            {
                rx -= Ui::btnW ("Mute") + 6;
                lamp (u, id ("dmute", i), rx, y, "Mute", d->muted, [this, i, m = d->muted] { drums.change (i, "Mute the drum", [m] (DrumTrigger& dr) { dr.muted = ! m; }); },
                      d->muted ? "Muted: click to hear it again" : "Silences " + called);
            }
            {
                BtnOpts o; o.icon = "play"; o.act = [this, i] { drums.test (i); }; o.tip = "Plays it once, as a hard hit";
                rx -= Ui::btnW ("Test") + 6;
                u.btn (id ("dtest", i), rx, y, "Test", o);
            }
            rx -= 6;
            u.tx (lx, y + 3, "Sound", c.dim);
            lx += textWidth ("Sound") + 4;
            pickBox (u, id ("dsound", i), lx, y, rx - lx, soundName (i), c.ink, [this, &u, i, lx, y, sw = rx - lx] { soundMenu (u, i, lx, y, sw); },
                     "What " + called + " sounds like: one of Hedron's, your own file or the drum plugin");

            // line 2: where it goes (or the plugin's note), its channel, volume, dynamics, the softest hit, double hits
            const int y2 = y + 22;
            lx = x + 26;
            const bool plugged = drums.playedByPlugin (i);
            if (plugged)
            {
                u.tx (lx, y2 + 3, "Plugin's note", c.dim);
                const int nx = lx + textWidth ("Plugin's note") + 4;
                number (u, id ("dpnote", i), nx, y2, 36, d->pluginNote, -1, 127, "same",
                        "The note the plugin gets for " + called + ": most drum plugins have the kick on 36 and the snare on 38. Empty: the one the module sent",
                        [this, i] (int v) { drums.change (i, "Plugin note", [v] (DrumTrigger& dr) { dr.pluginNote = v; }); });
                lx += 30 + 120 + 6;
            }
            else
            {
                u.tx (lx, y2 + 3, "Goes", c.dim);
                const int gx = lx + 30;
                const auto outs = drums.goesTo (i);
                pickBox (u, id ("dgoes", i), gx, y2, 120, routeLabel (session.outputNames(), session.engine.numOutputs(), outs), outs.empty() ? c.bad : c.ink,
                         [this, &u, i, gx, y2, outs]
                         {
                             setup::outputMenu (u, session.outputNames(), session.engine.numOutputs(), outs, gx, y2, 160,
                                                [this, i] (std::vector<TrackOutput> to) { drums.sendTo (i, to); });
                         }, "The interface's output " + called + " goes to, at the place you're in");
                lx = gx + 126;
            }
            {
                juce::StringArray ch { "Any channel" };
                for (int k = 1; k <= 16; ++k) ch.add ("Channel " + juce::String (k));
                u.choice (id ("dchannel", i), lx, y2, 96, ch, juce::jlimit (0, 16, d->channel), [this, i] (int v) { drums.change (i, "Drum channel", [v] (DrumTrigger& dr) { dr.channel = v; }); },
                          "The MIDI channel the module plays it on. Any is right, unless two modules send the same note");
                lx += 102;
            }
            // from the right: the double hits, the softest hit
            rx = x + w;
            rx -= 30;
            number (u, id ("dapart", i), rx, y2, 30, d->apartMs, 0, 200, "0",
                    "Two hits closer together than this (milliseconds) are one: for a drum that triggers twice. 0: off. Fast double kick needs it under 50",
                    [this, i] (int v) { drums.change (i, "Double hits", [v] (DrumTrigger& dr) { dr.apartMs = v; }); });
            rx -= textWidth ("Double ms") + 4;
            u.tx (rx, y2 + 3, "Double ms", c.dim);
            rx -= 10 + 30;
            number (u, id ("dsoftest", i), rx, y2, 30, d->softest, 1, 127, "1",
                    "Hits softer than this velocity don't play: for a drum that answers when another one is hit. 1: all of them play",
                    [this, i] (int v) { drums.change (i, "Softest hit", [v] (DrumTrigger& dr) { dr.softest = v; }); });
            rx -= textWidth ("Softest") + 4;
            u.tx (rx, y2 + 3, "Softest", c.dim);
            rx -= 10;
            // volume (not while the plugin plays it: that's the plugin's) and dynamics share what's left
            const int room = rx - lx, half = (room - 6) / 2;
            if (! plugged)
            {
                u.tx (lx, y2 + 3, "Vol", c.dim);
                volume (u, id ("dvol", i), lx + 22, y2 + 1, half - 26, d->gain, "Volume of " + called + ": drag, Shift for fine, double-click for 0 dB",
                        [this, i] (bool f, float g) { drums.drag (f, i, "Drum volume", [g] (DrumTrigger& dr) { dr.gain = g; }); });
            }
            const int dx = lx + half + 6;
            u.tx (dx, y2 + 3, "Dyn", c.dim);
            {
                SliderOpts o; o.def = 1.0f; o.tip = "Dynamics. All the way right: as loud as the drummer hits (the velocity). All the way left: every hit the same, the usual metal kick";
                o.began = [this] (bool f) { if (f) first = true; };
                u.slider (id ("ddyn", i), dx + 22, y2 + 4, rx - dx - 26, d->dynamics, [this, i] (float v)
                {
                    drums.drag (first, i, "Drum dynamics", [v] (DrumTrigger& dr) { dr.dynamics = v; });
                    first = false;
                }, o);
            }
            s.dots (x, y + 43, w, 1, c.faint);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            drums.poll();
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, "The drummer's trigger module plays these, at any time: STOP, BLACKOUT and the set's volume don't touch them.", c.ink) + 6;

            // the module, and the delay
            const int lw = 54, bw = 210;
            u.tx (x + 6, ry + 3, "Module", c.hi);
            {
                const auto chosen = drums.module();
                const bool there = chosen.isEmpty() || drums.moduleThere();
                pickBox (u, "dmodule", x + 6 + lw, ry, bw, chosen.isEmpty() ? juce::String ("Any MIDI input") : chosen + (there ? "" : " (not connected)"), there ? c.ink : c.bad,
                         [this, &u, mx = x + 6 + lw, my = ry] { moduleMenu (u, mx, my, bw); },
                         "The MIDI input the module is plugged into, at the place you're in");
            }
            int rx = x + w - 6;
            if (drums.canBeFaster())
            {
                BtnOpts o; o.icon = "clock"; o.tip = "The audio interface's buffer at 128 samples: less delay. Listen for crackles after it; Setup, step 1, sets it back. Not while the set plays";
                if (drums.mayGoFasterNow())
                    o.act = [this]
                    {
                        const auto error = drums.goFaster();
                        if (error.isNotEmpty()) front.ask ("The interface didn't take it", error, { Answer { "OK", "check", {}, false, true } });
                    };
                else o.text = c.line;
                rx -= Ui::btnW ("Use 128 samples");
                u.btn ("dfaster", rx, ry, "Use 128 samples", o);
                rx -= 6;
            }
            {
                const auto t = drums.delayText();
                const int dx = x + 6 + lw + bw + 12;
                u.tx (dx, ry + 3, Ui::fit (t, (rx - dx) / 6), drums.delayIsHigh() ? c.warn : c.dim);
                u.region ("ddelay", dx, ry, rx - dx, 18).tip = "From the module's note to the interface's output, about. The module's own delay comes on top. Live drums want it at 10 ms or less";
            }
            ry += 24;

            // the drum plugin
            u.tx (x + 6, ry + 3, "Plugin", c.hi);
            const bool plugin = drums.hasPlugin();
            pickBox (u, "dplugin", x + 6 + lw, ry, bw, plugin ? drums.pluginName() : juce::String ("Load a drum plugin..."), plugin ? c.ink : c.dim,
                     [this, &u, px = x + 6 + lw, py = ry] { pluginMenu (u, px, py, bw); },
                     "A VST3 drum plugin or sampler that plays the drums instead of Hedron's own sounds. It runs apart from Hedron: if it crashes, the set plays on, Hedron's sounds take over and it's started again");
            rx = x + w - 6;
            if (plugin)
            {
                BtnOpts o; o.icon = "open"; o.tip = "The plugin's own window: pick its kit and sounds there. What you set is kept with the set";
                if (drums.canOpenPlugin()) o.act = [this] { drums.openPlugin(); }; else o.text = c.line;
                rx -= Ui::btnW ("Open the plugin");
                u.btn ("dopen", rx, ry, "Open the plugin", o);
                rx -= 6;
            }
            if (drums.canRetryPlugin())
            {
                BtnOpts o; o.icon = "redo"; o.act = [this] { drums.retryPlugin(); }; o.tip = "Starts the plugin again";
                rx -= Ui::btnW ("Try again");
                u.btn ("dretry", rx, ry, "Try again", o);
                rx -= 6;
            }
            {
                using T = LiveDrums::Tone;
                const auto tone = drums.pluginTone();
                const auto t = drums.pluginText();
                const int sx = x + 6 + lw + bw + 12;
                u.tx (sx, ry + 3, Ui::fit (t, (rx - sx) / 6), tone == T::Quiet ? c.dim : tone == T::Good ? c.ok : tone == T::Bad ? c.bad : c.warn);
                u.region ("dpluginsays", sx, ry, rx - sx, 18).tip = t;
            }
            ry += 24;
            if (plugin)
            {
                // where its outputs go, and its volume
                int gx = x + 6 + lw;
                const int pairs = drums.pluginPairs();
                for (int pair = 0; pair < juce::jmin (pairs, kPluginPairs); ++pair)
                {
                    const auto label = pair == 0 ? juce::String ("Goes") : "Out " + juce::String (2 * pair + 1) + "/" + juce::String (2 * pair + 2);
                    if (pair == 0) u.tx (x + 6, ry + 3, label, c.hi);
                    else { u.tx (gx, ry + 3, label, c.dim); gx += textWidth (label) + 4; }
                    const auto outs = drums.pluginGoesTo (pair);
                    const int boxW = pair == 0 ? 120 : 84;
                    pickBox (u, pair == 0 ? std::string ("dplugoes") : "dplugoes" + std::to_string (pair + 1), gx, ry, boxW,
                             routeLabel (session.outputNames(), session.engine.numOutputs(), outs), outs.empty() ? c.bad : c.ink,
                             [this, &u, pair, gx, ry, outs]
                             {
                                 setup::outputMenu (u, session.outputNames(), session.engine.numOutputs(), outs, gx, ry, 160,
                                                    [this, pair] (std::vector<TrackOutput> to) { drums.sendPluginTo (pair, to); });
                             }, "Where the plugin's outputs go at the place you're in. A plugin with more than one pair (kick on one, snare on the other) can go to several");
                    gx += boxW + 10;
                }
                const int vx = juce::jmax (gx, x + w - 6 - 150);
                u.tx (vx, ry + 3, "Vol", c.dim);
                volume (u, "dplugvol", vx + 22, ry + 1, x + w - 6 - vx - 22, drums.pluginVolume(), "Volume of the drum plugin: drag, Shift for fine, double-click for 0 dB",
                        [this] (bool f, float g) { drums.setPluginVolume (f, g); });
                ry += 24;
            }
            s.dots (x + 6, ry, w - 12, 1, c.line);
            ry += 6;

            // the drums
            const int n = (int) drums.all().size();
            const int bottom = y + h - 24;
            if (n == 0) u.wrap (x + 6, ry + 3, w - 12, "No drums yet. Kick on 36, snare on 38 is what most modules send: one click below.", c.dim);
            else u.list ("drumlist", x + 6, ry, w - 12, bottom - ry - 6, n, 46, [this, &u] (int i, int rx0, int ry0, int rw) { row (u, i, rx0, ry0 + 2, rw); },
                         drums.learning());

            // + Drum, what came in, the usual two
            {
                BtnOpts o; o.icon = "plus"; o.tip = "Another drum: press it, then hit the drum";
                if (drums.canAdd()) o.act = [this] { drums.add(); }; else o.text = c.line;
                const int used = u.btn ("dadd", x + 6, bottom, "Add drum", o);
                int ex = x + w - 6;
                if (n == 0)
                {
                    BtnOpts k; k.icon = "check"; k.act = [this] { drums.setUp(); }; k.tip = "Kick on MIDI note 36, snare on 38";
                    ex -= Ui::btnW ("Kick on 36, snare on 38");
                    u.btn ("dusual", ex, bottom, "Kick on 36, snare on 38", k);
                    ex -= 6;
                }
                const int hx = x + 6 + used + 12;
                const int learning = drums.learning();
                const auto heard = learning >= 0 ? "Hit the " + drums.nameOf (learning).toLowerCase() + " now..." : drums.cameIn();
                u.tx (hx, bottom + 3, Ui::fit (heard, (ex - hx) / 6), learning >= 0 ? c.hi : c.dim);
                u.region ("dheard", hx, bottom, ex - hx, 18).tip = heard;
            }
        }
    };
}

std::unique_ptr<Sheet> makeDrumsSheet (Frontend& f) { return std::make_unique<DrumsSheet> (f); }

}
