#include "TubeSet.h"
#include "AppSession.h"
#include "FilePick.h"

// The Set page's own sheets: the metronome's and the spoken cues' settings (the old Set tab folds them open in
// place), and the name of a new device track. Small helpers the page shares with them.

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
    /** A slider for a volume of the set (0 to +3.5 dB as 0..1.5 linear, as the old Set tab has it), with its dB. */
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

        explicit MetronomeSheet (Frontend& f) : front (f), session (f.session) { title = "Metronome"; width = 384; height = 186; }

        void edit (const juce::String& what, std::function<void (Metronome&)> fn) { session.edit (what, [&fn] (ShowSet& st) { fn (st.metronome); }); }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            const auto& m = session.set().metronome;
            const int cx = x + 72;
            int ry = y + 3;
            u.tx (x + 6, ry + 3, "Click", c.hi);
            u.onoff ("m_on", cx, ry, m.on, [this, on = m.on] { edit ("Metronome", [on] (Metronome& mt) { mt.on = ! on; }); },
                     m.on ? "Switch Hedron's click off" : "Hedron's own click, from each song's tempo, where the click goes in the place you're in");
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
                  "The first beat of each bar sounds higher (only right when the time signatures are marked)", ! m.on);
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
    struct CuesSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        std::function<int()> song;
        bool first = false, menuWanted = false;
        std::unique_ptr<juce::FileChooser> chooser;
        int voiceX = 0, voiceY = 0, voiceW = 0;

        CuesSheet (Frontend& f, std::function<int()> s) : front (f), session (f.session), song (std::move (s)) { title = "Spoken cues"; width = 420; height = 246; }

        void edit (const juce::String& what, std::function<void (SpokenCues&)> fn) { session.edit (what, [&fn] (ShowSet& st) { fn (st.cues); }); }

        void voiceMenu (Ui& u)
        {
            menuWanted = false;
            const auto voices = session.voices();
            const auto current = session.settings.voice();
            auto use = [this] (const juce::String& v)
            {
                session.settings.setVoice (v);
                session.voiceProblem.clear();
                session.edit ("Voice", [] (ShowSet&) {});   // the player looks in the new voice's folder, the missing files get made
                session.makeVoices();                       // (on their own thread; "Making the voice files..." shows meanwhile)
            };
            std::vector<MenuItem> m;
            MenuItem d; d.label = "Default voice"; d.on = current.isEmpty(); d.act = [use] { use ({}); }; d.tip = "The computer's default voice";
            m.push_back (d);
            if (! voices.isEmpty()) m.push_back ({});
            for (const auto& v : voices) { MenuItem it; it.label = v; it.on = v == current; it.act = [use, v] { use (v); }; it.tip = "This voice speaks the cues"; m.push_back (it); }
            if (voices.isEmpty()) { MenuItem it; it.label = "(no other voices here)"; it.off = true; m.push_back (it); }
            u.menu (std::move (m), voiceX, voiceY + 18, voiceW, 18);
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

            // the voice (the computer's), or a folder of your own recordings
            const int half = (x + w - 6 - cx - 6) / 2;
            u.tx (x + 6, ry + 3, "Voice", c.hi);
            if (menuWanted && session.voicesReady()) voiceMenu (u);
            const auto voice = session.settings.voice();
            voiceX = cx; voiceY = ry; voiceW = half;
            pickBox (u, "c_voice", cx, ry, half, ! session.voicesReady() && menuWanted ? juce::String ("Reading...") : voice.isEmpty() ? juce::String ("Default voice") : voice, c.ink,
                     [this, &u]
                     {
                         // still asking the computer for its voices (on a thread): the menu opens by itself when they're there
                         if (! session.voicesReady()) { menuWanted = true; session.readVoices(); return; }
                         voiceMenu (u);
                     }, "Which of the computer's voices speaks; the voice files are made again for another voice", ! q.on || q.folder.isNotEmpty());
            const bool own = q.folder.isNotEmpty();
            pickBox (u, "c_folder", cx + half + 6, ry, half, own ? "Folder: " + juce::File (session.set().resolve (q.folder)).getFileName() : juce::String ("Hedron's files"), c.ink,
                     [this, &u, fx = cx + half + 6, fy = ry, half, own]
                     {
                         std::vector<MenuItem> m;
                         MenuItem a; a.label = "Hedron's own files"; a.on = ! own; a.tip = "The voice files Hedron makes with the computer's voice";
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
                         u.menu ({ a, b, {}, s }, fx, fy + 18, half, 18);
                     }, "Where the voice files are: Hedron's, or a folder of your own recordings", ! q.on);
            ry += 24;
            {
                BtnOpts o; o.icon = "play"; o.tip = "Plays the selected song's name where the cues go, to hear the voice and where it comes out";
                if (q.on)
                    o.act = [this]
                    {
                        const auto songs = songsOf (session.set());
                        const int sg = song ? song() : -1;
                        session.previewCue (session.set().cues.songNames && juce::isPositiveAndBelow (sg, (int) songs.size()) ? songs[(size_t) sg].name : juce::String ("one"));
                    };
                else o.text = c.line;
                u.btn ("c_listen", cx, ry, "Listen", o);
            }
            ry += 24;
            juce::String status;
            Px col = c.dim;
            if (! q.on) status = "Off. (A set from REAPER with a Guide track has its cues recorded.)";
            else if (session.makingVoices()) status = "Making the voice files... (you can go on working)";
            else if (session.voiceProblem.isNotEmpty()) { status = session.voiceProblem; col = c.bad; }
            else if (const int n = session.voicesMissing(); n > 0) status = juce::String (n) + " voice files still to make.";
            else status = "All voice files are there" + (q.folder.isEmpty() ? juce::String (" (the computer's voice).") : juce::String (" (your folder)."));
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

        explicit DeviceTrackSheet (Frontend& f) : front (f), session (f.session) { title = "Device track"; width = 384; height = 120; }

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
