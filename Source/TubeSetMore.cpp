#include "TubeSet.h"
#include "AppSession.h"
#include "FilePick.h"
#include "TubeSheetsCommon.h"

// The Set page's own sheets: the metronome's and the spoken cues' settings, and the name of a new device track. Small helpers the page shares with them.

namespace sl::tube
{

using namespace sl::app;

void pickBox (Ui& u, const std::string& bid, int x, int y, int w, const juce::String& text, Px colour, std::function<void()> open, const juce::String& tip, bool off)
{
    auto& s = u.s; const auto& c = u.c;
    const bool over = ! off && u.hot (bid), down = ! off && u.held (bid);
    if (down) s.block (x, y, w, 18, c.hi, 1);
    else { s.block (x, y, w, 18, c.well, 1); s.frame (x, y, w, 18, off ? c.faint : over ? c.ink : c.line, 1); }
    u.tx (x + 6, y + 3, Ui::fit (text, (w - 6 - 15) / 6), off ? c.line : down ? c.black : over ? c.hi : colour);
    u.icon ("chevdown", x + w - 13, y + 4, off ? c.line : down ? c.black : c.dim);
    auto& r = u.region (bid, x, y, w, 18);
    r.tip = tip;
    if (! off) r.click = std::move (open);
}

int lamp (Ui& u, const std::string& bid, int x, int y, const juce::String& label, bool on, std::function<void()> act, const juce::String& tip, bool off)
{
    BtnOpts o; o.on = on; o.tip = tip;
    if (off) o.text = u.c.line; else o.act = std::move (act);
    return u.btn (bid, x, y, label, o);
}

namespace
{
    /** A slider for a volume of the set (0 to +3.5 dB as 0..1.5 linear), with its dB. */
    void volume (Ui& u, AppSession& session, bool& first, const std::string& sid, int x, int y, int w, float gain, bool off, const juce::String& undoName, const juce::String& tip,
                 std::function<void (ShowSet&, float)> apply)
    {
        SliderOpts o; o.def = 1.0f / 1.5f; o.snap = 1.0f / 1.5f; o.off = off; o.tip = tip;
        o.began = [&first] (bool f) { if (f) first = true; };
        u.slider (sid, x, y, w - 54, gain / 1.5f, [&session, &first, undoName, apply] (float v)
        {
            const float g = v * 1.5f;
            session.dragEdit (first, undoName, [&apply, g] (ShowSet& st) { apply (st, g); });
            first = false;
        }, o);
        u.txr (x + w, y, gainText (gain), off ? u.c.line : u.c.num);
    }

    //==============================================================================
    struct MetronomeSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        bool first = false;

        explicit MetronomeSheet (Frontend& f) : front (f), session ((*f.app)) { title = "Metronome"; width = 384; height = 186; }

        void edit (const juce::String& what, std::function<void (Metronome&)> fn) { session.edit (what, [&fn] (ShowSet& st) { fn (st.metronome); }); }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            const auto& m = session.set().metronome;
            const int cx = x + 72;
            int ry = y + 3;
            u.tx (x + 6, ry + 3, "Click", c.hi);
            u.onoff ("m_on", cx, ry, m.on, [this, on = m.on] { edit ("Metronome", [on] (Metronome& mt) { mt.on = ! on; }); },
                     m.on ? "Switch Hedron's click off" : "Hedron's own click: it follows each song's tempo and plays where the place you're in sends the click");
            ry += 24;
            static const juce::StringArray sounds { "Click", "Beep", "Woodblock", "Cowbell" }, beats { "Every beat", "8ths", "Triplets", "16ths" };
            const int half = (x + w - 6 - cx - 6) / 2;
            u.tx (x + 6, ry + 3, "Sound", c.hi);
            u.choice ("m_sound", cx, ry, half, sounds, juce::jlimit (0, 3, m.sound), [this] (int v) { edit ("Metronome sound", [v] (Metronome& mt) { mt.sound = v; }); },
                      "How the click sounds", ! m.on);
            u.choice ("m_sub", cx + half + 6, ry, half, beats, juce::jlimit (1, 4, m.subdivision) - 1, [this] (int v) { edit ("Metronome subdivision", [v] (Metronome& mt) { mt.subdivision = v + 1; }); },
                      "How many clicks to a beat", ! m.on);
            ry += 24;
            int bx = cx;
            bx += lamp (u, "m_count", bx, ry, "Count-in only", m.countInOnly, [this, on = m.countInOnly] { edit ("Metronome count-in", [on] (Metronome& mt) { mt.countInOnly = ! on; }); },
                        "The click only counts the song in, then stops when the song starts", ! m.on) + 6;
            lamp (u, "m_accent", bx, ry, "Accent", m.accent, [this, on = m.accent] { edit ("Metronome accent", [on] (Metronome& mt) { mt.accent = ! on; }); },
                  "The first beat of each bar sounds higher (right only when the songs' time signatures are set)", ! m.on);
            ry += 24;
            u.tx (x + 6, ry, "Volume", c.hi);
            volume (u, session, first, "m_vol", cx, ry, x + w - 6 - cx, m.volume, ! m.on, "Metronome volume",
                    "Volume of the click: drag, Shift for fine, double-click for 0 dB", [] (ShowSet& st, float g) { st.metronome.volume = g; });
            ry += 21;
            bool clickTrack = false;
            for (const auto& t : session.set().tracks) clickTrack = clickTrack || (t.kind == SetTrack::Kind::Audio && t.role == Role::Click && ! t.muted && ! t.clips.empty());
            const auto text = m.on ? (clickTrack ? juce::String ("The set has a click track too: you'll hear both.") : juce::String ("Hedron plays the click, from each song's tempo."))
                                   : (clickTrack ? juce::String ("Off: the set's click track plays.") : juce::String ("Off, and the set has no click track: no click."));
            u.wrap (x + 6, ry, w - 12, text, m.on && clickTrack ? c.warn : c.dim);
        }
    };

    //==============================================================================
    /** "Record the voice": the cues' words in the band's own voice. One take in the set's order, cut at the pauses;
        each word's piece to hear, to record again, or to take away (the computer's voice says it again). */
    struct VoiceSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        juce::String problem;
        float level = 0.0f;
        double lastFrame = 0.0;
        std::map<juce::String, std::pair<juce::Time, double>> lengths;   // a recording's length, by its file

        explicit VoiceSheet (Frontend& f) : front (f), session ((*f.app))
        {
            title = "Record the voice"; width = 600; height = 460;
            session.setRecordSetupOpen (true);   // (the interface's inputs open)
        }
        ~VoiceSheet() override
        {
            if (session.voiceTaking()) session.cancelVoiceTake();
            session.setRecordSetupOpen (false);
        }

        double seconds (const juce::File& f)
        {
            const auto when = f.getLastModificationTime();
            auto& known = lengths[f.getFullPathName()];
            if (known.first != when)
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
                known = { when, r != nullptr && r->sampleRate > 0.0 ? (double) r->lengthInSamples / r->sampleRate : 0.0 };
            }
            return known.second;
        }

        void start (int from, bool single)
        {
            juce::String why;
            problem = session.startVoiceTake (from, single, why) ? juce::String() : why;
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            session.pollVoiceTake();
            const auto items = session.voiceItems();
            const bool taking = session.voiceTaking();
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, "Say the words into the mic in this order, each one when it lights up, with a short pause (about a second) between them. "
                                             "Hedron cuts the take at the pauses and gives each piece to its word. Your recordings win over the computer's voice.", c.ink) + 6;

            // the mic: which input, and its level
            const auto ins = session.recordInputs();
            juce::StringArray names;
            for (const auto& in : ins) names.add (in.name.isNotEmpty() ? in.name : "Input " + juce::String (in.channel + 1));
            int mic = 0;
            for (int i = 0; i < (int) ins.size(); ++i) if (ins[(size_t) i].channel == session.settings.voiceInput()) mic = i;
            u.tx (x + 6, ry + 3, "Mic", c.hi);
            if (names.isEmpty()) u.tx (x + 72, ry + 3, session.engine.inputsOfInterface() == 0 ? "The audio interface has no inputs." : "Opening the inputs...", c.warn);
            else
            {
                u.choice ("vr_mic", x + 72, ry, 180, names, mic, [this, ins] (int i) { if (juce::isPositiveAndBelow (i, (int) ins.size())) session.settings.setVoiceInput (ins[(size_t) i].channel); },
                          "The input the mic is on", taking);
                const double now = juce::Time::getMillisecondCounterHiRes();
                const double dt = juce::jlimit (0.0, 0.5, (now - lastFrame) * 0.001);
                lastFrame = now;
                const float peak = session.engine.takeInputPeak (ins[(size_t) mic].channel);
                level = juce::jmax (peak, level * (float) std::pow (0.8, dt * 20.0));
                const float db = level > 0.0f ? 20.0f * std::log10 (level) : -100.0f;
                u.meter (x + 72 + 186, ry + 6, w - 72 - 186 - 12, 6, juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f));
                u.region ("vr_level", x + 72 + 186, ry, w - 72 - 186 - 12, 18).tip = "What the mic hears now: speak at your usual cue loudness";
            }
            ry += 24;

            // what to say now (or what came of the take)
            const int now = session.voiceTakeNow();
            juce::String line;
            Px col = c.dim;
            if (taking && juce::isPositiveAndBelow (now, (int) items.size()))
            {
                line = "Say: " + items[(size_t) now].text;
                if (! session.voiceTakeSingle() && now + 1 < session.voiceTakeFrom() + session.voiceTakeCount())
                    line << "      then: " << items[(size_t) now + 1].text;
                col = c.hi;
            }
            else if (taking) line = "That's all: a moment of quiet and it's saved...";
            else if (problem.isNotEmpty()) { line = problem; col = c.warn; }
            else if (session.voiceTakeSaid.isNotEmpty()) { line = session.voiceTakeSaid; col = session.voiceTakeSaid.startsWith ("Recorded") || session.voiceTakeSaid.endsWith ("is recorded.") ? c.ok : c.warn; }
            else line = items.empty() ? juce::String ("The cues say no words yet: switch on Song names, Count-in or Part names in Spoken cues.")
                                      : "Press Record all, then say \"" + items.front().text + "\" when it lights up.";
            const int lineH = u.wrap (x + 6, ry, w - 12, line, col, false);
            u.wrap (x + 6, ry, w - 12, line, col);
            u.region ("vr_says", x + 6, ry, w - 12, juce::jmax (12, lineH)).tip = line;
            ry += juce::jmax (24, lineH + 6);

            // the words
            const int buttonsY = y + h - 18, listH = buttonsY - 6 - ry;
            const int current = taking ? now : -1;
            u.list ("vr_words", x + 6, ry, w - 12, listH, (int) items.size(), 21, [&] (int i, int rx, int rowY, int rw)
            {
                const auto& it = items[(size_t) i];
                const auto rec = session.recordedVoiceFile (it.stem);
                const auto made = rec == juce::File() ? voiceFileFor (session.voiceFolder(), it.stem) : juce::File();
                if (i == current) s.block (rx, rowY, rw, 19, c.sel, 1);
                u.tx (rx + 4, rowY + 3, juce::String (i + 1), c.dim);
                u.tx (rx + 28, rowY + 3, Ui::fit (it.text, 28), i == current ? c.hi : c.ink);
                const auto state = rec != juce::File() ? "recorded, " + juce::String (seconds (rec), 1) + " s"
                                 : made != juce::File() ? juce::String ("the computer's voice") : juce::String ("no sound yet");
                u.tx (rx + 210, rowY + 3, state, rec != juce::File() ? c.ok : c.dim);
                int bx = rx + rw - 4;
                if (rec != juce::File())
                {
                    BtnOpts o; o.icon = "trash"; o.tip = "Take this recording away: the computer's voice says \"" + it.text + "\" again";
                    if (! taking) o.act = [this, stem = it.stem] { session.removeRecordedVoice (stem); }; else o.text = c.line;
                    bx -= Ui::btnW ({});
                    u.btn (id ("vr_remove", i), bx, rowY, {}, o);
                    bx -= 4;
                }
                {
                    BtnOpts o; o.icon = "rec"; o.tip = "Record \"" + it.text + "\" again, on its own (it stops by itself after the word)";
                    if (! taking) o.act = [this, i] { start (i, true); }; else o.text = c.line;
                    bx -= Ui::btnW ("Again");
                    u.btn (id ("vr_again", i), bx, rowY, "Again", o);
                    bx -= 4;
                }
                {
                    BtnOpts o; o.icon = "play"; o.tip = "Hear \"" + it.text + "\" as the band will";
                    if (! taking && (rec != juce::File() || made != juce::File())) o.act = [this, f = rec != juce::File() ? rec : made] { session.previewFile (f, Role::Cues); };
                    else o.text = c.line;
                    bx -= Ui::btnW ({});
                    u.btn (id ("vr_hear", i), bx, rowY, {}, o);
                }
                s.dots (rx, rowY + 20, rw, 1, c.faint);
            }, current);

            int ax = x + 6;
            ax += action (u, "vr_all", ax, buttonsY, "Record all", "rec", [this] { start (0, false); }, "One take of every word, in this order, with a pause between them", taking || items.empty()) + 6;
            ax += action (u, "vr_stop", ax, buttonsY, "Stop", "stop", [this] { session.stopVoiceTake(); }, "The take is over: it is cut at the pauses and saved", ! taking) + 6;
            action (u, "vr_cancel", ax, buttonsY, "Cancel", "close", [this] { session.cancelVoiceTake(); }, "Stop and keep nothing of this take", ! taking);
            action (u, "vr_folder", x + w - 6 - Ui::btnW ("Show the folder"), buttonsY, "Show the folder", "folder",
                    [this] { const auto d = session.voiceFolder().getChildFile (kRecordedVoiceFolder); d.createDirectory(); d.revealToUser(); },
                    "Opens the folder the recordings are in (Recorded, in the set's voice folder)", taking);
        }
    };

    //==============================================================================
    struct CuesSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        std::function<int()> song;
        bool first = false, menuWanted = false;
        std::unique_ptr<juce::FileChooser> chooser;
        int voiceX = 0, voiceY = 0, voiceW = 0;

        CuesSheet (Frontend& f, std::function<int()> s) : front (f), session ((*f.app)), song (std::move (s))
        {
            title = "Spoken cues"; width = 420; height = 280;
            keepUnder = true;   // (back after Record the voice)
        }

        void edit (const juce::String& what, std::function<void (SpokenCues&)> fn) { session.edit (what, [&fn] (ShowSet& st) { fn (st.cues); }); }

        static juce::String qualityText (const SystemVoice& v)
        {
            return v.quality >= 2 ? juce::String (" (natural sounding)") : v.quality == 1 ? juce::String (" (better than the basic voices)") : juce::String();
        }

        void voiceMenu (Ui& u)
        {
            menuWanted = false;
            const auto picked = session.settings.voice();
            auto use = [this] (const juce::String& v) { session.chooseVoice (v); };
            std::vector<MenuItem> m;
            const auto best = bestVoice (session.systemVoices());
            MenuItem d; d.label = "Best voice";
            d.on = picked.isEmpty(); d.act = [use] { use ({}); };
            d.tip = "The most natural English voice this computer has" + (best.isNotEmpty() ? " (now " + best + ")" : juce::String())
                    + "; a better one you add later is used by itself";
            m.push_back (d);
            const auto voices = voicesForMenu (session.systemVoices());
            if (! voices.empty()) m.push_back ({});
            for (const auto& v : voices)
            {
                MenuItem it; it.label = v.name; it.on = v.name == picked; it.act = [use, name = v.name] { use (name); };
                it.tip = (v.language.isNotEmpty() ? v.language + ": " : juce::String()) + "this voice speaks the cues" + qualityText (v);
                m.push_back (it);
            }
            if (voices.empty()) { MenuItem it; it.label = "(no other voices here)"; it.off = true; m.push_back (it); }
            u.menu (std::move (m), voiceX, voiceY + 18, voiceW, 18);
        }

        /** How to get a better voice than the ones this computer has (nothing when it has a good one). */
        juce::String betterVoiceHint()
        {
            if (! session.voicesReady()) return {};
            for (const auto& v : session.systemVoices())
                if (v.english() && v.quality > 0) return {};
           #if JUCE_MAC
            return "For a more natural voice (free): System Settings > Accessibility > Read & Speak, the i button next to System voice, "
                   "then Voice: search Premium and download an English one (Ava, Zoe...), then start Hedron again. (Older macOS: "
                   "Spoken Content > System voice > Manage Voices.) Or record the voice yourself.";
           #elif JUCE_WINDOWS
            return "More voices: Windows Settings > Time & language > Speech > Add voices. Or record the voice yourself.";
           #else
            return "The computer's voice (espeak) sounds robotic: record the voice yourself.";
           #endif
        }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            const auto& q = session.set().cues;
            const int cx = x + 72;
            int ry = y + 3;
            u.tx (x + 6, ry + 3, "Cues", c.hi);
            u.onoff ("c_on", cx, ry, q.on, [this, on = q.on] { edit ("Spoken cues", [on] (SpokenCues& cu) { cu.on = ! on; }); },
                     q.on ? "Switch the spoken cues off" : "A voice in the in-ears before each song: its name, then the count-in");
            ry += 24;
            u.tx (x + 6, ry + 3, "Say", c.hi);
            int bx = cx;
            bx += lamp (u, "c_names", bx, ry, "Song names", q.songNames, [this, on = q.songNames] { edit ("Cues: song names", [on] (SpokenCues& cu) { cu.songNames = ! on; }); },
                        "Says the song's name when its count-in starts", ! q.on) + 6;
            bx += lamp (u, "c_count", bx, ry, "Count-in", q.countIn, [this, on = q.countIn] { edit ("Cues: count-in", [on] (SpokenCues& cu) { cu.countIn = ! on; }); },
                        "Counts the song in over the last bar before it starts", ! q.on) + 6;
            lamp (u, "c_parts", bx, ry, "Part names", q.partNames, [this, on = q.partNames] { edit ("Cues: part names", [on] (SpokenCues& cu) { cu.partNames = ! on; }); },
                  "Says a part's name (the first word of its marker) a little before the part", ! q.on);
            ry += 24;
            {
                // what counts the song in: the voice, or beeps
                const bool off = ! q.on || ! q.countIn;
                u.tx (x + 6, ry + 3, "Count-in", c.hi);
                auto set = [this] (bool beeps) { edit ("Cues: count-in sound", [beeps] (SpokenCues& cu) { cu.countBeeps = beeps; }); };
                int kx = cx;
                kx += lamp (u, "c_countvoice", kx, ry, "1 2 3 4", ! q.countBeeps, [set] { set (false); }, "The voice counts: \"one, two, three, four\"", off) + 6;
                lamp (u, "c_countbeeps", kx, ry, "Beeps", q.countBeeps, [set] { set (true); }, "Beeps on the beats instead of the voice", off);
                ry += 24;
            }
            u.tx (x + 6, ry, "Volume", c.hi);
            volume (u, session, first, "c_vol", cx, ry, x + w - 6 - cx, q.volume, ! q.on, "Cues volume",
                    "Volume of the spoken cues: drag, Shift for fine, double-click for 0 dB", [] (ShowSet& st, float g) { st.cues.volume = g; });
            ry += 21;

            // the voice (the computer's), and Hear it
            const int hearW = Ui::btnW ("Hear it");
            const int voiceBoxW = x + w - 6 - cx - 6 - hearW;
            u.tx (x + 6, ry + 3, "Voice", c.hi);
            if (menuWanted && session.voicesReady()) voiceMenu (u);
            const auto picked = session.settings.voice(), used = session.cueVoice();
            const auto shown = ! session.voicesReady() && menuWanted ? juce::String ("Reading...")
                             : picked.isEmpty() && used == bestVoice (session.systemVoices()) ? (used.isNotEmpty() ? "Best voice: " + used : juce::String ("Best voice"))
                             : used.isNotEmpty() ? used : juce::String ("Default voice");
            voiceX = cx; voiceY = ry; voiceW = voiceBoxW;
            pickBox (u, "c_voice", cx, ry, voiceBoxW, shown, c.ink,
                     [this, &u]
                     {
                         // still asking the computer for its voices (on a thread): the menu opens by itself when they're there
                         if (! session.voicesReady()) { menuWanted = true; session.readVoices(); return; }
                         voiceMenu (u);
                     }, "Which of the computer's voices speaks; the voice files are made again for another voice (your recordings stay)", ! q.on || q.folder.isNotEmpty());
            {
                BtnOpts o; o.icon = "play"; o.tip = "Plays the picked song's name on the cues' output, as the band will hear it (your recording, or the computer's voice)";
                if (q.on)
                    o.act = [this]
                    {
                        const auto songs = songsOf (session.set());
                        const int sg = song ? song() : -1;
                        session.previewCue (session.set().cues.songNames && juce::isPositiveAndBelow (sg, (int) songs.size()) ? songs[(size_t) sg].name : juce::String ("one"));
                    };
                else o.text = c.line;
                u.btn ("c_listen", x + w - 6 - hearW, ry, "Hear it", o);
            }
            ry += 24;
            if (const auto hint = betterVoiceHint(); hint.isNotEmpty() && q.on && q.folder.isEmpty())
            {
                const int hh = u.wrap (cx, ry, x + w - 6 - cx, hint, c.dim);
                u.region ("c_better", cx, ry, x + w - 6 - cx, hh).tip = hint;
                ry += hh + 6;
            }

            // where the files are, and your own voice
            const bool own = q.folder.isNotEmpty();
            const int recW = Ui::btnW ("Record the voice...");
            const int folderW = x + w - 6 - cx - 6 - recW;
            u.tx (x + 6, ry + 3, "Files", c.hi);
            pickBox (u, "c_folder", cx, ry, folderW, own ? "Folder: " + juce::File (session.set().resolve (q.folder)).getFileName() : juce::String ("Hedron's files"), c.ink,
                     [this, &u, fx = cx, fy = ry, folderW, own]
                     {
                         std::vector<MenuItem> m;
                         MenuItem a; a.label = "Hedron's own files"; a.on = ! own; a.tip = "The voice files Hedron makes with the computer's voice, and your recordings (kept next to the set)";
                         a.act = [this] { edit ("Cue folder", [] (SpokenCues& cu) { cu.folder.clear(); }); };
                         MenuItem b; b.label = "Your recordings..."; b.on = own; b.tip = "A folder with your own recordings: a file per song name (blutmond.wav) and one.wav, two.wav...";
                         b.act = [this]
                         {
                             pickFiles (chooser, "The folder with your cue recordings (blutmond.wav, one.wav, two.wav...)", session.voiceFolder(), {},
                                        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                        [&sess = session] (const juce::Array<juce::File>& picked)
                             {
                                 const auto folder = picked.getFirst();
                                 if (folder.isDirectory()) sess.edit ("Cue folder", [&] (ShowSet& st) { st.cues.folder = storedPath (st, folder); });
                             });
                         };
                         MenuItem s; s.label = "Show the folder"; s.tip = "Opens the folder the voice files are in";
                         s.act = [this] { session.voiceFolder().createDirectory(); session.voiceFolder().revealToUser(); };
                         u.menu ({ a, b, {}, s }, fx, fy + 18, folderW, 18);
                     }, "Where the voice files are: Hedron's (next to the set), or a folder of your own recordings", ! q.on);
            {
                BtnOpts o; o.icon = "rec"; o.tip = "Say the cues' words (song names, the count...) into a mic yourself, all in one take: they replace the computer's voice";
                if (q.on) o.act = [this] { front.open (std::make_unique<VoiceSheet> (front)); };
                else o.text = c.line;
                u.btn ("c_record", x + w - 6 - recW, ry, "Record the voice...", o);
            }
            ry += 24;
            juce::String status;
            Px col = c.dim;
            int recorded = 0;
            for (const auto& wd : cueWords (session.set())) if (session.recordedVoiceFile (wd.stem) != juce::File()) ++recorded;
            const auto yours = recorded > 0 ? ", " + juce::String (recorded) + (recorded == 1 ? " word" : " words") + " in your own voice" : juce::String();
            if (! q.on) status = "Off. (A set from REAPER with a Guide track has its cues recorded.)";
            else if (session.makingVoices()) status = "Making the voice files... (you can go on working)";
            else if (session.voiceProblem.isNotEmpty()) { status = session.voiceProblem; col = c.bad; }
            else if (const int n = session.voicesMissing(); n > 0) status = juce::String (n) + " voice files still to make.";
            else if (own) status = "All voice files are there (your folder" + yours + ").";
            else status = "All voice files are there (" + (used.isNotEmpty() ? used : juce::String ("the computer's voice")) + yours + ")."
                          + (session.setVoiceFolder() == juce::File() ? juce::String (" Save the set to keep them with it.") : juce::String());
            u.wrap (x + 6, ry, w - 12, status, col);
        }
    };

    //==============================================================================
    struct DeviceTrackSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        juce::String name { "Helix" };
        bool started = false, done = false;

        explicit DeviceTrackSheet (Frontend& f) : front (f), session ((*f.app)) { title = "Device track"; width = 384; height = 120; }

        void add()
        {
            if (done || name.trim().isEmpty()) return;
            done = true;
            session.addDeviceTrack (name.trim());
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            if (! started) { started = true; u.editNow ("devname"); }
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, "It sends program and control changes to a device while the songs play: a Helix, an amp, an effect board. What's it called?", u.c.ink) + 6;
            FieldOpts o; o.hint = "The device's name"; o.tip = "The track's name: type, then Add (or Return twice)";
            o.commit = [this] (const juce::String& t) { name = t; };
            u.field ("devname", x + 6, ry, w - 12, name, o);
            BtnOpts b; b.icon = "plus"; b.act = [this] { add(); }; b.tip = "Add the track";
            u.btn ("devadd", x + w - 6 - Ui::btnW ("Add"), y + h - 18, "Add", b);
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() == juce::KeyPress::returnKey) { add(); return true; }
            return false;
        }
    };
}

std::unique_ptr<Sheet> makeMetronomeSheet (Frontend& f) { return std::make_unique<MetronomeSheet> (f); }
std::unique_ptr<Sheet> makeCuesSheet (Frontend& f, std::function<int()> song) { return std::make_unique<CuesSheet> (f, std::move (song)); }
std::unique_ptr<Sheet> makeDeviceTrackSheet (Frontend& f) { return std::make_unique<DeviceTrackSheet> (f); }

}
