#include "TubePages.h"
#include "TubeSheetsSetup.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "MidiDmxEncoder.h"
#include "FilePick.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    juce::String noteName (int n) { return juce::MidiMessage::getMidiNoteName (juce::jlimit (0, 127, n), true, true, 4); }

    PaneTab paneTab (const char* tid, const char* label, const char* icon, std::function<void()> act, const juce::String& tip)
    {
        PaneTab t; t.id = tid; t.label = label; t.icon = icon; t.act = std::move (act); t.tip = tip;
        return t;
    }

    /** One row of a form: a label and its control, drawn at (x, y) in w. */
    struct Row
    {
        juce::String label;
        std::function<void (int x, int y, int w)> control;
    };

    juce::File documents() { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory); }
}

/** The Lights page's MIDI section: what plays the lights over MIDI and how the lights go out as MIDI. As the old
    Lights tab's MIDI section, in three panes: MIDI in (the controller that plays the lights: its channel, the notes
    for the parts or the looks and for the flash pads, the CCs for Master, Blackout and Tap, the tempo the lights
    follow), MIDI out (how DMX goes to a MIDI-to-DMX box such as the DoReMiDi: notes, control changes or a table of
    its own, the numbering, the box's own setup file) and the mapping (the sheet that says which message each patched
    channel goes out as, or the own table to set each one by hand). When the page is small one pane shows at a time,
    chosen in its frame. Everything goes through processor.editShow and applyOutputSettings, as the old page does. */
class MidiSection final : public Page
{
public:
    explicit MidiSection (Frontend& f) : Page (f) {}
    ~MidiSection() override { *alive = false; }

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        lastUi = &u;
        const auto v = read();
        const int inner = h - 18;
        if (w >= 680 && inner >= inRows (v) * 21 - 3)
        {
            // side by side: MIDI in, MIDI out, the mapping with what is left
            const int cw = juce::jlimit (228, 300, juce::roundToInt ((float) w * 0.31f / 6.0f) * 6);
            inPane (u, v, x, y, cw, h, 1, {});
            outPane (u, v, x + cw + 6, y, cw, h, 1, {});
            mapPane (u, v, x + 2 * cw + 12, y, w - 2 * cw - 12, h, {});
            return;
        }
        // one at a time, chosen in the frame; the rows in two columns when there is room
        std::vector<PaneTab> choose;
        const char* const names[] = { "MIDI in", "MIDI out", v.own ? "Table" : "Sheet" };
        const char* const tips[] = { "What plays the lights over MIDI: a controller, a pedal", "How the lights go out as MIDI, to a MIDI-to-DMX box",
                                     "Which MIDI message each patched channel goes out as" };
        for (int i = 0; i < 3; ++i)
        {
            PaneTab t; t.id = id ("midiview", i); t.label = names[i]; t.on = view == i; t.tip = tips[i];
            t.act = [this, i] { view = i; };
            choose.push_back (t);
        }
        const int cols = w >= 470 ? 2 : 1;
        if (view == 0) inPane (u, v, x, y, w, h, cols, choose);
        else if (view == 1) outPane (u, v, x, y, w, h, cols, choose);
        else mapPane (u, v, x, y, w, h, choose);
    }

private:
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::unique_ptr<juce::FileChooser> chooser;
    int view = 0;   // the pane shown when only one fits: 0 MIDI in, 1 MIDI out, 2 the mapping

    /** A line of the mapping: a light (head) or one of its channels. */
    struct Line { bool head = false; int dmx = 0; juce::String address, text, message; };

    struct View
    {
        MidiInSettings mi;
        OutputSettings out;
        std::vector<Line> lines;
        bool own = false, haveTable = false;
        int mapped = 0, missing = 0;
    };

    View read() const
    {
        return processor.readShow ([] (const Show& s)
        {
            View v;
            v.mi = s.midiIn;
            v.out = s.output;
            v.own = s.output.encode == MidiEncodeMode::BoxSetup;
            for (auto m : s.output.boxMap) if (m != 0) { v.haveTable = true; ++v.mapped; }
            OutputSettings box = s.output;
            box.encode = MidiEncodeMode::BoxSetup;
            v.missing = s.output.boxMap.empty() ? 0 : (int) MidiDmxEncoder::unreachable (s, box).size();
            for (const auto& f : s.fixtures)
            {
                const auto* type = s.typeOf (f);
                if (type == nullptr) continue;
                v.lines.push_back ({ true, -1, {}, f.name + "  " + type->name, {} });
                for (int c = 0; c < type->numChannels(); ++c)
                {
                    const int ch = f.firstChannel() + c;
                    const auto addr = (f.universe > 1 ? juce::String (f.universe) + "/" : juce::String()) + juce::String (f.address + c);
                    v.lines.push_back ({ false, ch, addr, kindName (type->channels[(size_t) c]), MidiDmxEncoder::describe (s.output, ch) });
                }
            }
            return v;
        });
    }

    //==============================================================================
    // the controls the panes are made of

    /** A number: - and + on either side of it, typed into in between. Below zero is "off" when offBelow. after: what
        to write after it (a note's name). Returns the width used. */
    int number (Ui& u, const std::string& nid, int x, int y, double value, double lo, double hi, double step, int decimals, std::function<void (double)> set,
                const juce::String& tip, bool offBelow = false, const juce::String& after = {})
    {
        auto put = [set, lo, hi] (double to) { set (juce::jlimit (lo, hi, to)); };
        const bool off = offBelow && value < 0.0;
        BtnOpts m; m.icon = "minus"; m.tip = tip + " (one less)"; m.act = [put, value, step] { put (value - step); };
        int used = u.btn (nid + "-", x, y, {}, m) + 3;
        FieldOpts o; o.numeric = true; o.maxChars = 6; o.tip = tip + (offBelow ? ". Empty or -1: off" : juce::String());
        o.commit = [put, offBelow, lo] (const juce::String& t)
        {
            const auto txt = t.trim();
            if (txt.isEmpty()) { if (offBelow) put (lo); return; }
            put (txt.getDoubleValue());
        };
        u.field (nid, x + used, y, 42, off ? juce::String ("off") : juce::String (value, decimals), o);
        used += 42 + 3;
        BtnOpts p; p.icon = "plus"; p.tip = tip + " (one more)"; p.act = [put, value, step, off, lo] { put (off ? lo + step : value + step); };
        used += u.btn (nid + "+", x + used, y, {}, p);
        if (after.isNotEmpty() && ! off) used += 6 + u.tx (x + used + 6, y + 3, after, u.c.dim);
        return used;
    }

    /** Rows of label and control in `cols` columns; returns the height used. */
    static int rows (Ui& u, const std::vector<Row>& list, int x, int y, int w, int cols, int labelW)
    {
        const int per = ((int) list.size() + cols - 1) / cols, cw = (w - (cols - 1) * 12) / cols;
        for (int i = 0; i < (int) list.size(); ++i)
        {
            const int cx = x + (i / per) * (cw + 12), cy = y + (i % per) * 21;
            u.tx (cx, cy + 3, Ui::fit (list[(size_t) i].label, labelW / 6 - 1), u.c.dim);
            list[(size_t) i].control (cx + labelW, cy, juce::jmin (cw - labelW, 168));
        }
        return per * 21 - 3;
    }

    void editIn (std::function<void (MidiInSettings&)> fn) { processor.editShow ([&] (Show& s) { fn (s.midiIn); }); }
    void editOut (std::function<void (OutputSettings&)> fn) { processor.editShow ([&] (Show& s) { fn (s.output); }); processor.applyOutputSettings(); }

    //==============================================================================
    // MIDI in: what plays the lights
    int inRows (const View&) const { return host.isApp() ? 10 : 18; }   // (the plugin: the OSC port, the stage CCs and the part and song CCs too)

    void inPane (Ui& u, const View& v, int x, int y, int w, int h, int cols, const std::vector<PaneTab>& choose)
    {
        const auto& c = u.c;
        const auto p = u.pane (x, y, w, h, choose.empty() ? "MIDI in" : "", {}, {}, choose.empty() && w >= 270 ? "plays the lights" : "", choose);
        const auto mi = v.mi;
        std::vector<Row> list;
        list.push_back ({ "Channel", [&] (int cx, int cy, int cw)
        {
            juce::StringArray items { "All channels" };
            for (int i = 1; i <= 16; ++i) items.add ("Channel " + juce::String (i));
            u.choice ("midichannel", cx, cy, cw, items, mi.channel, [this] (int i) { editIn ([i] (MidiInSettings& m) { m.channel = juce::jmax (0, i); }); },
                      "The MIDI channel Hedron listens on for the lights (all, or one)");
        } });
        list.push_back ({ "Notes pick", [&] (int cx, int cy, int cw)
        {
            u.choice ("midinotes", cx, cy, cw, { "Parts of the song", "Library looks" }, mi.notesSelectParts ? 0 : 1,
                      [this] (int i) { editIn ([i] (MidiInSettings& m) { m.notesSelectParts = i == 0; }); },
                      "What the notes from the part 1 note up pick: the parts of the current song, or the looks of the library (A1, A2 ...)");
        } });
        list.push_back ({ "Part 1 note", [&] (int cx, int cy, int)
        {
            number (u, "midifirst", cx, cy, mi.firstNote, 0, 127, 1, 0, [this] (double n) { editIn ([n] (MidiInSettings& m) { m.firstNote = (int) n; }); },
                    "The note for part 1 (or look A1); the notes above it pick the next ones", false, noteName (mi.firstNote));
        } });
        list.push_back ({ "Flash F1 note", [&] (int cx, int cy, int)
        {
            number (u, "midiflash", cx, cy, mi.flashFirstNote, -1, 128 - kNumFlashes, 1, 0, [this] (double n) { editIn ([n] (MidiInSettings& m) { m.flashFirstNote = (int) n; }); },
                    "The note for flash pad F1; the " + juce::String (kNumFlashes - 1) + " notes above it are the other pads", true, noteName (mi.flashFirstNote));
        } });
        auto cc = [&] (const char* label, const char* nid, int value, int MidiInSettings::* field, const char* tip)
        {
            list.push_back ({ label, [&, nid, value, field, tip] (int cx, int cy, int)
            {
                number (u, nid, cx, cy, value, -1, 127, 1, 0, [this, field] (double n) { editIn ([field, n] (MidiInSettings& m) { m.*field = (int) n; }); }, tip, true);
            } });
        };
        cc ("Master CC", "midimaster", mi.masterCC, &MidiInSettings::masterCC, "The control change that sets the lights' brightness");
        cc ("Blackout CC", "midiblackout", mi.blackoutCC, &MidiInSettings::blackoutCC, "The control change that blacks the lights out (value 64 and up)");
        list.push_back ({ "Tempo", [&] (int cx, int cy, int cw)
        {
            u.choice ("miditempo", cx, cy, cw, { host.isApp() ? "Follow the set" : "Follow the host (DAW)", "Tapped / fixed" }, mi.followHost ? 0 : 1,
                      [this] (int i) { editIn ([i] (MidiInSettings& m) { m.followHost = i == 0; }); },
                      "The tempo the lights' effects follow: the set's, or the one tapped (Tap, the Tap CC) or typed below");
        } });
        list.push_back ({ "Fixed BPM", [&] (int cx, int cy, int)
        {
            number (u, "midibpm", cx, cy, mi.freeBpm, 20, 300, 0.5, 1, [this] (double n) { editIn ([n] (MidiInSettings& m) { m.freeBpm = (float) n; }); },
                    "The tapped or fixed tempo, in beats a minute");
        } });
        cc ("Tap CC", "miditap", mi.tapCC, &MidiInSettings::tapCC, "The control change that taps the tempo (value 64 and up)");
        list.push_back ({ "Songs", [&] (int cx, int cy, int)
        {
            BtnOpts o; o.on = mi.programChange; o.act = [this, on = mi.programChange] { editIn ([on] (MidiInSettings& m) { m.programChange = ! on; }); };
            o.tip = "A program change picks the song (program 1: the first song), or the look when the notes pick looks";
            u.btn ("midipc", cx, cy, "Program change", o);
        } });
        if (! host.isApp())
        {
            // the plugin: Stage mode drives REAPER (OSC), and a pedal's CCs drive Stage mode
            list.push_back ({ "REAPER OSC", [&] (int cx, int cy, int)
            {
                number (u, "midiosc", cx, cy, mi.oscPort, -1, 65535, 1, 0, [this] (double n) { editIn ([n] (MidiInSettings& m) { m.oscPort = (int) n; }); },
                        "The port REAPER listens on for OSC (REAPER: Preferences > Control/OSC/web > Add > OSC, Local listen port): Stage mode plays and stops REAPER through it", true);
            } });
            cc ("Play/stop CC", "midistageplay", mi.stagePlayCC, &MidiInSettings::stagePlayCC, "The control change that plays and stops REAPER, as Stage mode's Play does (value 64 and up)");
            cc ("Next song CC", "midistagenext", mi.stageNextSongCC, &MidiInSettings::stageNextSongCC, "The control change that goes to the next song");
            cc ("Song back CC", "midistageprev", mi.stagePrevSongCC, &MidiInSettings::stagePrevSongCC, "The control change that goes to the song before");
            cc ("Panic CC", "midistagepanic", mi.stagePanicCC, &MidiInSettings::stagePanicCC, "The control change that stops REAPER and blacks the lights out");
            // (the app's foot switch does these; in REAPER a pedal or the track's MIDI does)
            cc ("Next part CC", "midinextpart", mi.nextCC, &MidiInSettings::nextCC, "The control change that goes to the next part of the song (value 64 and up): a foot switch");
            cc ("Part back CC", "midiprevpart", mi.prevCC, &MidiInSettings::prevCC, "The control change that goes to the part before (value 64 and up)");
            cc ("Song CC", "midisongcc", mi.songCC, &MidiInSettings::songCC, "The control change that picks the song: value 0 the first song, 1 the second... (REAPER doesn't pass program changes to plugins)");
        }
        const int labelW = 84;
        int cy = p.y + rows (u, list, p.x, p.y, p.w, cols, labelW) + 9;
        // the pedal's commands are the foot switch's (the menu bar): said where there is room for it
        if (host.isApp() && cy + 18 <= p.y + p.h)
        {
            // the foot switch sheet: what each pedal does (it was in the menu bar only)
            BtnOpts fo; fo.icon = "gear"; fo.act = [this] { openFootSwitch (front); };
            fo.tip = "What each pedal does: play / stop, next song, next part, the sample pads (Learn, then press the pedal)";
            cy += u.btn ("midifootswitch", p.x, cy, "Foot switch", fo) > 0 ? 24 : 0;
        }
        const juce::String hint = host.isApp() ? juce::String ("Play / stop, next song, next part and the sample pads from a pedal: Foot switch (above) or Set menu > Foot switch... (Learn, then the pedal). "
                                                               "The input chosen there also plays the lights with these numbers.")
                                               : juce::String ("The lights listen to the MIDI of their track in REAPER. A pedal's CCs above drive Stage mode; "
                                                               "REAPER plays and stops through its OSC port.");
        const int hh = u.wrap (p.x, 0, p.w, hint, 0, false);
        if (cy + hh <= p.y + p.h) { u.wrap (p.x, cy, p.w, hint, c.dim); u.region ("midiinhint", p.x, cy, p.w, hh).tip = hint; }
    }

    //==============================================================================
    // MIDI out: how the lights go to a MIDI-to-DMX box
    void pickEncode (const View& v, int i)
    {
        if (i == 2 && ! v.haveTable)
        {
            // no table yet: it starts as the numbering that was on (notes, or CCs), every channel then changeable
            fill (v.out.encode);
            return;
        }
        editOut ([i] (OutputSettings& o) { o.encode = (MidiEncodeMode) juce::jmax (0, i); });
    }

    void outPane (Ui& u, const View& v, int x, int y, int w, int h, int cols, const std::vector<PaneTab>& choose)
    {
        const auto& c = u.c;
        std::vector<PaneTab> tabs;
        tabs.push_back (paneTab ("boxload", "Load", "open", [this] { loadBox(); }, "Load the DoReMiDi's own setup (the .txt its software exports) and send DMX the way the box is set up"));
        tabs.push_back (paneTab ("boxsave", "Save", "save", [this] { saveBox(); }, "Save a DoReMiDi setup covering every patched channel, to load into the box"));
        const bool titled = choose.empty() && w >= 216;
        const auto p = u.pane (x, y, w, h, titled ? "MIDI out" : "", {}, tabs, {}, choose);
        const auto out = v.out;
        std::vector<Row> list;
        list.push_back ({ "Send DMX as", [&] (int cx, int cy, int cw)
        {
            u.choice ("midiencode", cx, cy, cw, { "Note + velocity", "Control change", "Own table" }, (int) out.encode, [this, v] (int i) { pickEncode (v, i); },
                      "How each DMX channel goes out: as a note (its velocity the value), as a control change, or as a table of its own (each channel by hand)");
        } });
        list.push_back ({ "First channel", [&] (int cx, int cy, int)
        {
            number (u, "midibase", cx, cy, out.baseChannel, 1, 16, 1, 0, [this] (double n) { editOut ([n] (OutputSettings& o) { o.baseChannel = (int) n; }); },
                    "The MIDI channel for DMX 1 to 128 (the next channel for 129 to 256, and so on)");
        } });
        list.push_back ({ "Universe 2 on", [&] (int cx, int cy, int cw)
        {
            juce::StringArray items { "Next channel" };
            for (int ch = 1; ch <= 16; ++ch) items.add ("Channel " + juce::String (ch));
            u.choice ("midiu2", cx, cy, cw, items, out.universe2Channel, [this] (int i) { editOut ([i] (OutputSettings& o) { o.universe2Channel = juce::jmax (0, i); }); },
                      "Where the box's second DMX output (DMX 2/1) starts: straight after universe 1, or on a MIDI channel of its own (numbered from the DMX 1 note again)");
        } });
        list.push_back ({ "DMX 1 is", [&] (int cx, int cy, int)
        {
            number (u, "midioffset", cx, cy, out.noteOffset, 0, 127, 1, 0, [this] (double n) { editOut ([n] (OutputSettings& o) { o.noteOffset = (int) n; }); },
                    "The note (or CC) number DMX 1 goes out as", false, out.encode == MidiEncodeMode::NoteVelocity ? noteName (out.noteOffset) : juce::String());
        } });
        list.push_back ({ "Frames / s", [&] (int cx, int cy, int)
        {
            number (u, "midirate", cx, cy, out.rateHz, 5, 44, 1, 0, [this] (double n) { editOut ([n] (OutputSettings& o) { o.rateHz = (float) n; }); },
                    "How many times a second the lights' data goes out");
        } });
        if (out.mode == OutputMode::ArtNet || out.mode == OutputMode::Sacn)
        {
            const bool sacn = out.mode == OutputMode::Sacn;
            list.push_back ({ sacn ? "sACN universe" : "Art-Net univ.", [&, sacn] (int cx, int cy, int)
            {
                number (u, "midinet", cx, cy, sacn ? out.sacnUniverse : out.artNetUniverse, sacn ? 1 : 0, sacn ? 63998 : 32766, 1, 0, [this, sacn] (double n)
                {
                    editOut ([sacn, n] (OutputSettings& o) { if (sacn) o.sacnUniverse = (int) n; else o.artNetUniverse = (int) n; });
                }, "The universe DMX 1-512 goes out as over the network (513-1024 as the next one). Ask the venue's light tech which one is free. Art-Net counts from 0, sACN from 1");
            } });
            if (sacn)
                list.push_back ({ "sACN priority", [&] (int cx, int cy, int)
                {
                    number (u, "midiprio", cx, cy, out.sacnPriority, 0, 200, 1, 0, [this] (double n) { editOut ([n] (OutputSettings& o) { o.sacnPriority = (int) n; }); },
                            "How much Hedron's lights count when the venue's desk sends the same universe: 100 is the usual, above the desk's Hedron wins, "
                            "below it the desk wins (ask the light tech)");
                } });
        }
        int cy = p.y + rows (u, list, p.x, p.y, p.w, cols, 84) + 9;

        // the table: where it came from, and whether it covers the rig
        juce::String status;
        Px col = c.dim;
        if (v.mapped == 0) status = "No table yet (Own table, or Load the box's setup).";
        else
        {
            status << "Table" << (out.boxSetupName.isNotEmpty() ? " from \"" + out.boxSetupName + "\"" : juce::String()) << ": " << v.mapped << " channels mapped";
            if (v.missing > 0)
            {
                status << ". " << v.missing << " patched channel" << (v.missing == 1 ? " isn't" : "s aren't") << " in it (marked off in the table).";
                if (v.own) col = c.hot;
            }
            else status << ", covers the whole rig.";
        }
        const int sh = u.wrap (p.x, 0, p.w, status, 0, false);
        if (cy + sh <= p.y + p.h) { u.wrap (p.x, cy, p.w, status, col); u.region ("boxstatus", p.x, cy, p.w, sh).tip = status; cy += sh + 6; }
        const juce::String hint = "Own table: each channel's message by hand. Load and Save: the DoReMiDi's own setup file. MIDI values are 0-127: each step is 2 DMX steps.";
        const int hh = u.wrap (p.x, 0, p.w, hint, 0, false);
        if (cy + hh <= p.y + p.h) u.wrap (p.x, cy, p.w, hint, c.dim);
    }

    //==============================================================================
    // the mapping: the sheet (what each channel goes out as) or the own table (each channel's message by hand)
    void mapPane (Ui& u, const View& v, int x, int y, int w, int h, const std::vector<PaneTab>& choose)
    {
        const auto& c = u.c;
        std::vector<PaneTab> tabs;
        if (v.own)
        {
            tabs.push_back (paneTab ("tablefill", "Fill", "paint", [this, x, y, w]
            {
                std::vector<MenuItem> items;
                MenuItem n; n.label = "Notes"; n.act = [this] { fill (MidiEncodeMode::NoteVelocity); };
                n.tip = "Every patched channel in the table as a note, numbered with First channel and DMX 1 is";
                MenuItem cc; cc.label = "Control changes"; cc.act = [this] { fill (MidiEncodeMode::ControlChange); };
                cc.tip = "Every patched channel in the table as a control change, numbered with First channel and DMX 1 is";
                items.push_back (n); items.push_back (cc);
                menuAt (items, x + w - 180, y + 6);
            }, "Number every patched channel anew, as notes or as control changes"));
            tabs.push_back (paneTab ("tableload", "Load", "open", [this] { loadTable(); }, "Read a table from a text file: one line per channel, like \"2/9, 14, cc, 20\""));
            tabs.push_back (paneTab ("tablesave", "Save", "save", [this] { saveTable(); }, "Write the table as a text file to read, change and load again"));
        }
        else
        {
            tabs.push_back (paneTab ("sheetcopy", "Copy", "copy", [this] { juce::SystemClipboard::copyTextToClipboard (sheetText()); }, "Copy the mapping sheet, to paste it where you need it"));
            tabs.push_back (paneTab ("sheetexport", "Export", "save", [this] { exportNames(); },
                                     "Save a note name file for a DAW, so its MIDI editor shows Part 1, Flash 5 ... instead of note numbers (REAPER: MIDI editor, File > Note/CC names > Load)"));
        }
        int tabsW = 0;
        for (const auto& t : tabs) tabsW += textWidth (t.label) + 6 + 15 + 6;
        for (const auto& t : choose) tabsW += textWidth (t.label) + 6 + 6;
        const juce::String title = v.own ? "Mapping table" : "Mapping sheet";
        const auto p = u.pane (x, y, w, h, choose.empty() && w - 24 - tabsW >= textWidth (title) ? title : juce::String(), {}, tabs, {}, choose);

        if (v.lines.empty()) { u.wrap (p.x, p.y + 3, p.w, "No lights patched yet: add them in Patch. Each of their channels is listed here then, with the MIDI message it goes out as.", c.dim); return; }

        // what the sheet means, along the bottom when there is room
        int bottom = p.y + p.h;
        const juce::String note = v.own ? "Each channel goes out as the message set here (Off: not at all). 2/9 is universe 2, channel 9."
                                        : "Each channel goes out as the message beside it, value = DMX value / 2. 2/9 is universe 2, channel 9.";
        const int nh = u.wrap (p.x, 0, p.w, note, 0, false);
        if (p.h - nh - 6 >= 96) { bottom -= nh; u.wrap (p.x, bottom, p.w, note, c.dim); bottom -= 6; }

        const auto lines = v.lines;
        const auto out = v.out;
        u.list ("midimap", p.x, p.y, p.w, bottom - p.y, (int) lines.size(), 12, [&] (int i, int rx, int ry, int rw)
        {
            const auto& l = lines[(size_t) i];
            if (l.head) { u.tx (rx, ry, Ui::fit (l.text, rw / 6), c.hi); return; }
            u.txr (rx + 30, ry, l.address, c.num);
            if (! v.own)
            {
                const auto msg = l.message.startsWith ("MIDI ") ? l.message.substring (5) : l.message;
                const int mw = juce::jmin (msg.length(), juce::jmax (0, (rw - 36 - 36) / 6));
                u.txr (rx + rw, ry, Ui::fit (msg, mw), msg.startsWith ("!!") ? c.bad : c.ink);
                u.tx (rx + 36, ry, Ui::fit (l.text, (rw - 36) / 6 - mw - 1), c.dim);
                u.region (id ("mapline", i), rx, ry, rw, 12).tip = "DMX " + l.address + ", " + l.text + ": " + l.message;
                return;
            }
            tableRow (u, l, out, rx, ry, rw);
        });
    }

    /** One channel of the own table: what it is (Note, CC, Aftertouch, Off), its MIDI channel, its number. */
    void tableRow (Ui& u, const Line& l, const OutputSettings& out, int rx, int ry, int rw)
    {
        const auto& c = u.c;
        const int m = out.boxMessageFor (l.dmx), status = m >> 8, type = status & 0xf0;
        const int kind = m == 0 ? 3 : type == 0xb0 ? 1 : type == 0xa0 ? 2 : 0;
        const int ch = m == 0 ? out.baseChannel : (status & 0x0f) + 1, num = m == 0 ? 0 : (m & 0x7f);
        static const char* const kinds[] = { "Note", "CC", "Touch", "Off" };
        const int dmx = l.dmx;
        auto setEntry = [this, dmx] (int k, int chan, int n)
        {
            const int t = k == 1 ? 0xb0 : k == 2 ? 0xa0 : k == 0 ? 0x90 : 0;
            setTableEntry (dmx, t == 0 ? 0 : (t | (juce::jlimit (1, 16, chan) - 1)), juce::jlimit (0, 127, n));
        };
        // right to left: the number (and the note's name), the channel, the kind
        const int numW = 24, nameW = 30, chW = 42, kindW = 36;
        int r = rx + rw;
        if (m != 0)
        {
            if (kind == 0) { r -= nameW; u.tx (r + 3, ry, noteName (num), c.dim); }
            else r -= nameW;
            r -= numW;
            FieldOpts o; o.h = 12; o.numeric = true; o.maxChars = 3; o.tip = "DMX " + l.address + ": the " + juce::String (kind == 0 ? "note" : kind == 1 ? "control change" : "aftertouch note") + " number (0 to 127)";
            o.commit = [setEntry, kind, ch] (const juce::String& t) { if (t.trim().isNotEmpty()) setEntry (kind, ch, t.getIntValue()); };
            u.field (id ("tnum", dmx + 1), r, ry, numW, juce::String (num), o);
            r -= 6 + chW;
            cell (u, id ("tch", dmx + 1), r, ry, chW, "ch " + juce::String (ch), c.ink, "DMX " + l.address + ": its MIDI channel", [this, setEntry, kind, num, ch, r, ry]
            {
                std::vector<MenuItem> items;
                for (int k = 1; k <= 16; ++k) { MenuItem it; it.label = "Channel " + juce::String (k); it.on = k == ch; it.act = [setEntry, kind, num, k] { setEntry (kind, k, num); }; items.push_back (it); }
                menuAt (items, r, ry + 12);
            });
        }
        else
            r -= nameW + numW + 6 + chW;
        r -= 6 + kindW;
        cell (u, id ("tkind", dmx + 1), r, ry, kindW, kinds[kind], m == 0 ? c.hot : c.ink, "DMX " + l.address + ": what it goes out as (a note, a control change, aftertouch, or not at all)",
              [this, setEntry, ch, num, kind, r, ry]
        {
            std::vector<MenuItem> items;
            const char* const full[] = { "Note", "CC", "Aftertouch", "Off" };
            for (int k = 0; k < 4; ++k) { MenuItem it; it.label = full[k]; it.on = k == kind; it.act = [setEntry, ch, num, k] { setEntry (k, ch, num); }; items.push_back (it); }
            menuAt (items, r, ry + 12);
        });
        const int textW = r - 6 - (rx + 36);
        u.tx (rx + 36, ry, Ui::fit (l.text, textW / 6), m == 0 ? c.hot : c.dim);
    }

    /** A word in a row that opens a menu (the table's kind and channel). */
    void cell (Ui& u, const std::string& cid, int x, int y, int w, const juce::String& text, Px col, const juce::String& tip, std::function<void()> open)
    {
        const bool over = u.hot (cid);
        if (over) u.s.fill (x, y + 11, w, 1, u.c.line);
        u.tx (x, y, Ui::fit (text, (w - 9) / 6), over ? u.c.hi : col);
        u.icon ("chevdown", x + w - 9, y + 2, u.c.dim);
        auto& r = u.region (cid, x, y, w, 12);
        r.tip = tip; r.click = std::move (open);
    }

    // a menu from a click (the click runs between two frames: the Ui is the one the page was drawn with)
    Ui* lastUi = nullptr;
    void menuAt (std::vector<MenuItem> items, int x, int y) { if (lastUi != nullptr) lastUi->menu (std::move (items), x, y, 0, 12); }

    //==============================================================================
    // the table and the box: as the old page's

    void setTableEntry (int dmxChannel, int status, int number)
    {
        processor.editShow ([&] (Show& s)
        {
            MidiDmxEncoder::setTableEntry (s.output, dmxChannel, status, number);
            s.output.boxSetupName = {};   // (changed by hand: no longer that box setup)
            s.output.encode = MidiEncodeMode::BoxSetup;
        });
        processor.applyOutputSettings();
    }

    void fill (MidiEncodeMode scheme)
    {
        auto doFill = [this, scheme]
        {
            processor.editShow ([scheme] (Show& s)
            {
                MidiDmxEncoder::fillTable (s, s.output, scheme);
                s.output.boxSetupName = {};
                s.output.encode = MidiEncodeMode::BoxSetup;
            });
            processor.applyOutputSettings();
        };
        const auto [haveTable, own] = processor.readShow ([] (const Show& s)
        {
            bool have = false; for (auto m : s.output.boxMap) if (m != 0) { have = true; break; }
            return std::pair (have, s.output.encode == MidiEncodeMode::BoxSetup);
        });
        if (! haveTable || ! own) { doFill(); return; }
        // the table is in use: it is replaced as a whole, so ask
        Answer yes; yes.label = "Fill"; yes.icon = "paint"; yes.act = doFill;
        Answer no; no.label = "Keep"; no.icon = "close";
        front.ask ("Fill the table again?", juce::String ("Every patched channel becomes a ") + (scheme == MidiEncodeMode::ControlChange ? "control change" : "note")
                       + ", numbered with First channel and DMX 1 is. What you set by hand in the table goes.", { yes, no });
    }

    juce::String sheetText() const
    {
        return processor.readShow ([] (const Show& s)
        {
            juce::String t;
            t << "Hedron -> MIDI-to-DMX mapping\n"
              << "Each DMX channel below is sent as the MIDI message next to it, value = DMX value / 2.\n"
              << "2/9 means universe 2 (the box's second output, DMX 513+), channel 9.\n\n";
            if (s.fixtures.empty()) t << "(no fixtures patched yet)\n";
            for (auto& f : s.fixtures)
            {
                auto* type = s.typeOf (f);
                if (type == nullptr) continue;
                t << f.name << "  [" << type->name << "]\n";
                for (int c = 0; c < type->numChannels(); ++c)
                {
                    const int ch = f.firstChannel() + c;
                    const auto addr = (f.universe > 1 ? juce::String (f.universe) + "/" : juce::String()) + juce::String (f.address + c);
                    t << "  DMX " << addr.paddedLeft (' ', 5) << "  " << kindName (type->channels[(size_t) c]).paddedRight (' ', 13) << MidiDmxEncoder::describe (s.output, ch) << "\n";
                }
                t << "\n";
            }
            return t;
        });
    }

    void exportNames()
    {
        // REAPER keeps note name files in its MIDINoteNames folder; start there when it exists
        auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                          .getChildFile (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Application Support/REAPER/MIDINoteNames" : "REAPER/MIDINoteNames");
        if (! folder.isDirectory()) folder = documents();
        pickFiles (chooser, "Save note names", folder.getChildFile ("Hedron.txt"), "*.txt",
                   juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                   [this, live = std::weak_ptr<bool> (alive)] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || picked.getFirst() == juce::File()) return;
            const auto f = picked.getFirst();
            if (! f.replaceWithText (processor.readShow ([] (const Show& sh) { return noteNameMap (sh); }))) front.say ("Couldn't save", f.getFullPathName());
        });
    }

    void saveTable()
    {
        pickFiles (chooser, "Save the MIDI table", documents().getChildFile ("Hedron MIDI table.txt"), "*.txt",
                   juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                   [this, live = std::weak_ptr<bool> (alive)] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || picked.getFirst() == juce::File()) return;
            auto f = picked.getFirst();
            if (! f.hasFileExtension ("txt")) f = f.withFileExtension ("txt");
            if (! f.replaceWithText (processor.readShow ([] (const Show& s) { return MidiDmxEncoder::tableText (s, s.output); })))
                front.say ("Couldn't save", "Couldn't write " + f.getFullPathName());
        });
    }

    void loadTable()
    {
        pickFiles (chooser, "Load a MIDI table", documents(), "*.txt;*.csv", juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                   [this, live = std::weak_ptr<bool> (alive)] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || ! picked.getFirst().existsAsFile()) return;
            const auto f = picked.getFirst();
            OutputSettings trial;
            const auto got = MidiDmxEncoder::readTableText (f.loadFileAsString(), trial);
            if (got.mapped == 0)
            {
                front.say ("Nothing in this table", "Hedron found no line it could read in " + f.getFileName() + "."
                               + (got.problems.isEmpty() ? juce::String() : "\n" + got.problems.joinIntoString ("\n").substring (0, 600)));
                return;
            }
            processor.editShow ([&] (Show& s)
            {
                s.output.boxMap = trial.boxMap;
                s.output.boxSetupName = f.getFileNameWithoutExtension();
                s.output.encode = MidiEncodeMode::BoxSetup;
            });
            processor.applyOutputSettings();
            if (! got.problems.isEmpty())
                front.say ("Table loaded", juce::String (got.mapped) + " channels read. These lines were left out:\n" + got.problems.joinIntoString ("\n").substring (0, 600));
        });
    }

    void loadBox()
    {
        pickFiles (chooser, "Load DoReMiDi setup", documents(), "*.txt", juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                   [this, live = std::weak_ptr<bool> (alive)] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || ! picked.getFirst().existsAsFile()) return;
            const auto f = picked.getFirst();
            juce::MemoryBlock data;
            doremidi::Setup setup;
            juce::String err;
            if (! f.loadFileAsData (data) || ! doremidi::parse (data, setup, err))
            {
                front.say ("Couldn't read the box setup", err.isEmpty() ? juce::String ("The file couldn't be opened.") : err);
                return;
            }
            MidiDmxEncoder::BoxImport imp;
            processor.editShow ([&] (Show& s)
            {
                imp = MidiDmxEncoder::importBoxSetup (setup, s.output);
                s.output.boxSetupName = f.getFileNameWithoutExtension();
                s.output.encode = MidiEncodeMode::BoxSetup;
            });
            processor.applyOutputSettings();
            juce::String note;
            if (imp.beyondUniverse > 0) note << imp.beyondUniverse << " rows map past DMX channel 1024, so they're left out.\n";
            if (imp.sameChannelTwice > 0) note << imp.sameChannelTwice << " rows map a DMX channel that's already mapped; the first one is used.\n";
            if (note.isNotEmpty()) front.say ("Box setup loaded", note.trim());
        });
    }

    void saveBox()
    {
        pickFiles (chooser, "Save DoReMiDi setup", documents().getChildFile ("Hedron box setup.txt"), "*.txt",
                   juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                   [this, live = std::weak_ptr<bool> (alive)] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || picked.getFirst() == juce::File()) return;
            auto f = picked.getFirst();
            if (! f.hasFileExtension ("txt")) f = f.withFileExtension ("txt");
            // the rig numbered with the note / CC scheme of the pane (notes while the own table is on)
            auto setup = processor.readShow ([] (const Show& s)
            {
                OutputSettings scheme = s.output;
                if (scheme.encode == MidiEncodeMode::BoxSetup) scheme.encode = MidiEncodeMode::NoteVelocity;
                return MidiDmxEncoder::makeBoxSetup (s, scheme);
            });
            const auto bytes = doremidi::write (setup);
            if (! f.replaceWithData (bytes.getData(), bytes.getSize())) { front.say ("Couldn't save", "Couldn't write " + f.getFullPathName()); return; }
            // from now on send exactly what that file tells the box
            processor.editShow ([&] (Show& s)
            {
                MidiDmxEncoder::importBoxSetup (setup, s.output);
                s.output.boxSetupName = f.getFileNameWithoutExtension();
                s.output.encode = MidiEncodeMode::BoxSetup;
            });
            processor.applyOutputSettings();
        });
    }
};

std::unique_ptr<Page> makeMidiSection (Frontend& f) { return std::make_unique<MidiSection> (f); }

}
