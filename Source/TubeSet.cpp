#include "TubeSet.h"
#include "TubeSheetsSong.h"
#include "AppSession.h"
#include "TubeSheetsSetup.h"
#include "TubeSheetsCommon.h"
#include "SetCollect.h"
#include "PluginProcessor.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    /** The number at the end of an id with this start ("song12" -> 12), -1 when it isn't one of those. */
    int idNumber (const std::string& rid, const char* start)
    {
        const std::string head (start);
        if (rid.size() <= head.size() || rid.compare (0, head.size(), head) != 0) return -1;
        for (size_t i = head.size(); i < rid.size(); ++i) if (rid[i] < '0' || rid[i] > '9') return -1;
        return std::stoi (rid.substr (head.size()));
    }

    // the volume of everything, in dB from -60 (silent) to +6
    float allToSlider (float gain) { return gain <= 0.001f ? 0.0f : juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (gain) + 60.0f) / 66.0f); }
    float sliderToAll (float v) { const float db = -60.0f + 66.0f * v; return db <= -59.95f ? 0.0f : juce::Decibels::decibelsToGain (db); }
    juce::String allText (float gain) { if (gain <= 0.001f) return "-inf"; const float db = juce::Decibels::gainToDecibels (gain); return (db > 0.04f ? "+" : "") + juce::String (db, 1) + " dB"; }

    /** The outputs the meters show. Developer aid: HEDRON_APP_FAKE_METERS=<n> draws them as if the interface had n
        outputs, for a picture; nothing else believes it. */
    int shownOutputs (AppSession& session)
    {
        static const int fake = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_FAKE_METERS", {}).getIntValue();
        return fake > 0 ? juce::jmin (64, fake) : juce::jmin (64, session.engine.numOutputs());
    }

    /** "Songs from another set": that set's songs and its shelf's, ticked here; Add copies them to the end of this
        set (with their tracks, lights and MIDI changes). */
    struct SongsOfSetSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        ShowSet other;
        juce::StringArray names;          // its songs, then its shelf's
        int songCount = 0;
        std::vector<bool> ticked;

        SongsOfSetSheet (Frontend& f, AppSession& s, const ShowSet& o, const juce::String& setName) : front (f), session (s), other (o)
        {
            for (const auto& sg : songsOf (other)) names.add (sg.name);
            songCount = names.size();
            for (const auto& sh : other.shelf) { const auto ss = songsOf (sh); names.add (ss.empty() ? juce::String ("(no name)") : ss[0].name); }
            ticked.assign ((size_t) names.size(), false);
            title = "Songs of \"" + setName + "\"";
            width = 420;
            height = 18 + 3 + 15 + 6 + juce::jlimit (2, 14, names.size() + (other.shelf.empty() ? 0 : 1)) * 12 + 6 + 18 + 6 + 3;
        }

        int count() const { return (int) std::count (ticked.begin(), ticked.end(), true); }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            int ry = y + 3;
            u.tx (x + 6, ry, Ui::fit ("Tick the songs to copy to the end of this set.", (w - 12) / 6), c.ink);
            ry += 15 + 6;
            const int listH = h - (ry - y) - 6 - 18 - 6;
            // the rows: its songs, then (under a heading) its shelf's
            std::vector<int> rows;
            for (int i = 0; i < songCount; ++i) rows.push_back (i);
            if (songCount < names.size()) { rows.push_back (-1); for (int i = songCount; i < names.size(); ++i) rows.push_back (i); }
            u.list ("fs_songs", x + 6, ry, w - 12, listH, (int) rows.size(), 12, [&] (int r, int a, int b, int cw)
            {
                const int k = rows[(size_t) r];
                if (k < 0) { u.tx (a + 3, b, "On its shelf", c.info); return; }
                const auto rid = k < songCount ? "fs_song" + std::to_string (k) : "fs_shelf" + std::to_string (k - songCount);
                const bool on = ticked[(size_t) k], over = u.hot (rid);
                if (over) s.block (a, b, cw, 12, c.faint, 1);
                s.frame (a + 3, b + 2, 8, 8, on ? c.on : c.dim);
                if (on) s.block (a + 5, b + 4, 4, 4, c.on);
                u.tx (a + 18, b, Ui::fit (names[k], (cw - 21) / 6), on ? c.hi : c.ink);
                auto& reg = u.region (rid, a, b, cw, 12);
                reg.on = on;
                reg.click = [this, k] { ticked[(size_t) k] = ! ticked[(size_t) k]; };
                reg.tip = (on ? "Leave out " : "Copy ") + names[k] + (k < songCount ? juce::String() : juce::String (" (from its shelf)"));
            });
            const int by = y + h - 18 - 3;
            int bx = x + 6;
            if (songCount > 1)
            {
                const bool all = std::all_of (ticked.begin(), ticked.begin() + songCount, [] (bool t) { return t; });
                BtnOpts o; o.on = all; o.tip = all ? "Untick all its songs" : "All " + juce::String (songCount) + " of its songs";
                o.act = [this, all] { for (int i = 0; i < songCount; ++i) ticked[(size_t) i] = ! all; };
                bx += u.btn ("fs_all", bx, by, "All songs", o) + 6;
            }
            const int n = count();
            const juce::String verb = n > 1 ? "Add " + juce::String (n) + " songs" : juce::String ("Add");
            int rx = x + w - 6 - Ui::btnW (verb);
            action (u, "fs_add", rx, by, verb, "plus", [this] { commit(); }, n == 0 ? juce::String ("Tick a song first") : "Copies them to the end of this set (Return)", n == 0);
            rx -= 6 + Ui::btnW ("Cancel");
            action (u, "fs_cancel", rx, by, "Cancel", "close", [this] { front.closeSheet(); }, "No songs from it (Esc)");
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.isKeyCode (juce::KeyPress::returnKey)) { commit(); return true; }
            return false;
        }

        void commit()
        {
            std::vector<int> songs, shelved;
            for (int i = 0; i < (int) ticked.size(); ++i)
                if (ticked[(size_t) i]) (i < songCount ? songs : shelved).push_back (i < songCount ? i : i - songCount);
            if (songs.empty() && shelved.empty()) return;
            auto& sess = session;
            const auto from = other;
            front.closeSheet();
            sess.addSongsFrom (from, songs, shelved);
        }
    };
}

/** The Set page: the top row (the set's file, Save, Undo, Redo, the place, the gig check, Set up), the songs, the
    selected song's tracks (what each is, where it goes, volume, mute), the sample pads, the metronome, the spoken
    cues and the outputs with their meters. With no songs yet: the ways to start. A song's settings and levels, a
    pad, a device track's changes, REC and Save as a REAPER project are the tube's own sheets (TubeSheetsSong.h), as are
    Setup, the place and the gig check (TubeSheetsSetup.h). */
class SetPage final : public Page
{
public:
    explicit SetPage (Frontend& f) : Page (f)
    {
        // "Songs from another set": its songs to tick in a sheet of the tube (not the computer's own menu)
        session.pickSongsOf = [this] (const ShowSet& other, const juce::String& name) { front.open (std::make_unique<SongsOfSetSheet> (front, session, other, name)); };
    }
    ~SetPage() override { session.pickSongsOf = nullptr; }
    sl::app::AppSession& session { *app };   // (the app's page: there is a session)

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        ui = &u;
        const auto& set = session.set();
        const auto songs = songsOf (set);
        follow ((int) songs.size());
        check();
        topRow (u, x, y, w);
        y += 24; h -= 24;
        if (session.offer.name.isNotEmpty() && ! session.isPlaying())
        {
            offerBar (u, x, y, w);
            y += 24; h -= 24;
        }
        if (songs.empty()) { startPanel (u, x, y, w, h); return; }

        // the songs on the left; the outputs, the metronome and the cues on the right when there is room (else
        // under the tracks); the tracks with the sample pads under them in the middle
        const bool side = w >= 680;
        const int Sw = juce::jlimit (174, 330, juce::roundToInt ((float) w * 0.25f / 6.0f) * 6);
        const int Ow = side ? juce::jlimit (162, 240, juce::roundToInt ((float) w * 0.18f / 6.0f) * 6) : 0;
        const int tx0 = x + Sw + 6, tw = w - Sw - 6 - (side ? Ow + 6 : 0);
        if (side)
        {
            songsPane (u, x, y, Sw, h, songs);
            const int ox = x + w - Ow;
            metroPane (u, ox, y, Ow, 57, false);
            cuesPane (u, ox, y + 69, Ow, 57, false);
            drumsPane (u, ox, y + 138, Ow, 39);
            outputsPane (u, ox, y + 189, Ow, h - 189, false);
            const int ph = padsShown() ? 57 : 6;
            padsPane (u, tx0, y + h - ph, tw, ph);
            tracksPane (u, tx0, y, tw, h - ph - 12, songs);
        }
        else
        {
            // the pads under the songs, two by four; a row of three small panes under the tracks
            const int ph = padsShown() ? 99 : 6, rh = 39;
            songsPane (u, x, y, Sw, h - ph - 12, songs);
            padsPane (u, x, y + h - ph, Sw, ph);
            const int ow = juce::jmax (120, (tw - 18) / 4 - 6), mw = (tw - 18 - ow) / 3;
            metroPane (u, tx0, y + h - rh, mw, rh, true);
            cuesPane (u, tx0 + mw + 6, y + h - rh, mw, rh, true);
            drumsPane (u, tx0 + 2 * mw + 12, y + h - rh, mw, rh);
            outputsPane (u, tx0 + 3 * mw + 18, y + h - rh, tw - 3 * mw - 18, rh, true);
            tracksPane (u, tx0, y, tw, h - rh - 12, songs);
        }
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto mods = k.getModifiers();
        const bool up = k.isKeyCode (juce::KeyPress::upKey), down = k.isKeyCode (juce::KeyPress::downKey);
        // Alt + Up / Down: the selected song one place up or down in the set
        if (mods.isAltDown() && ! mods.isCommandDown() && ! mods.isCtrlDown() && (up || down)) { moveSong (sel, sel + (up ? -1 : 1)); return true; }
        // (the plain arrows are the app's, as in Stage mode: Left / Right the song, Up / Down the part)
        return false;
    }

    bool wantsFiles (const juce::StringArray& files) override
    {
        for (const auto& f : files)
            if (juce::File (f).hasFileExtension ("hedronset;rpp;wav;aif;aiff;flac;mp3;ogg")) return true;
        return files.size() == 1 && setInFolder (juce::File (files[0])) != juce::File();   // a set folder (Save as makes them)
    }

    void filesDropped (const juce::StringArray& files, int px, int py) override
    {
        for (const auto& path : files)
        {
            const juce::File f (path);
            if (f.hasFileExtension ("hedronset") || (f.isDirectory() && setInFolder (f) != juce::File()))
            {
                session.askToSave ([this, f] { session.openSetFile (f); });
                return;
            }
            if (f.hasFileExtension ("rpp")) { session.askToSave ([this, f] { session.importReaperFile (f); }); return; }
        }
        // audio files: on a pad they are its sound (one file), on an audio track's row they go on that track (in the
        // selected song), on a song they are more files for it, anywhere else a new song. What each file is gets
        // asked, never guessed silently.
        const auto audio = AppSession::audioFilesIn (files);
        if (audio.isEmpty() || ui == nullptr) return;
        int pad = -1, track = -1, song = -1;
        const auto& regs = ui->regions();
        for (auto it = regs.rbegin(); it != regs.rend(); ++it)
        {
            if (px < it->x || px >= it->x + it->w || py < it->y || py >= it->y + it->h) continue;
            if ((pad = idNumber (it->id, "smp")) >= 0) break;
            if ((track = idNumber (it->id, "trow")) >= 0 || (track = idNumber (it->id, "tname")) >= 0) break;
            if ((song = idNumber (it->id, "songgo")) >= 0 || (song = idNumber (it->id, "song")) >= 0) break;
        }
        const auto& set = session.set();
        if (pad >= 0)
        {
            if (audio.size() == 1) padSound (pad, audio[0]);
            return;
        }
        if (! songsOf (set).empty() && juce::isPositiveAndBelow (track, (int) set.tracks.size()))
        {
            if (set.tracks[(size_t) track].kind == SetTrack::Kind::Audio)
                for (const auto& f : audio) session.addFileToTrack (f, track, sel);
            else
                session.offerFiles (audio, sel);
            return;
        }
        session.offerFiles (audio, song);
    }

private:
    Ui* ui = nullptr;
    int sel = 0, lastCurrent = -2;     // the selected song; it follows the song the set is in when that changes
    bool dragFirst = false;            // a drag has just begun: its first change starts a new step to undo
    bool showAll = false;              // every track of the set, not only the selected song's
    int dragFrom = -1, dropAt = -1, dragY0 = 0;
    bool dragging = false;
    double dragScrollAt = 0.0;         // a song dragged to the list's edge scrolls it, a row at a time
    int renamingSong = -1, renamingTrack = -1;
    bool renameSeen = false;

    // what reads the disk, at most once a second: the gig check, the missing files
    double checkedAt = -1.0e9;
    int problems = 0;
    bool allGood = false;
    juce::StringArray missingNames;
    std::vector<bool> trackMissing, padMissing;

    // the meters
    std::array<float, 64> levels {};
    std::array<double, 64> limitUntil {};
    double meterAt = 0.0;

    void popup (std::vector<MenuItem> items) { if (ui != nullptr) ui->menu (std::move (items), ui->mouse.x - 6, ui->mouse.y + 6, 0, 12); }
    static MenuItem item (const juce::String& label, std::function<void()> act, const juce::String& tip = {}, bool off = false, bool on = false)
    {
        MenuItem m; m.label = label; m.act = std::move (act); m.tip = tip; m.off = off; m.on = on;
        return m;
    }
    static MenuItem line() { return {}; }

    void follow (int n)
    {
        const int cur = session.currentSong();
        if (cur != lastCurrent) { lastCurrent = cur; if (cur >= 0) sel = cur; }
        sel = juce::jlimit (0, juce::jmax (0, n - 1), sel);
    }

    void check()
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - checkedAt < 1000.0) return;
        checkedAt = now;
        const auto items = session.gigCheck();
        problems = gigProblems (items);
        allGood = gigAllGood (items);
        const auto& set = session.set();
        missingNames.clear();
        for (const auto& m : missingFiles (set, [] (const juce::File& f) { return f.existsAsFile(); }))
            missingNames.addIfNotAlreadyThere (m.path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
        trackMissing.assign (set.tracks.size(), false);
        for (size_t i = 0; i < set.tracks.size(); ++i)
            for (const auto& clip : set.tracks[i].clips)
                if (clip.file.isNotEmpty() && ! set.resolve (clip.file).existsAsFile()) { trackMissing[i] = true; break; }
        padMissing.assign (set.samplePads.size(), false);
        for (size_t i = 0; i < set.samplePads.size(); ++i)
            padMissing[i] = set.samplePads[i].file.isNotEmpty() && ! set.resolve (set.samplePads[i].file).existsAsFile();
    }
    void checkSoon() { checkedAt = -1.0e9; }

    //==============================================================================
    // the top row
    void topRow (Ui& u, int x, int y, int w)
    {
        const auto& c = u.c;
        const int by = y - 6;
        int bx = x;
        {
            BtnOpts o; o.icon = "folder"; o.tip = "New set, open, save as, REAPER, record: the set's file";
            o.act = [this, bx, by] { fileMenu (bx, by); };
            bx += u.btn ("file", bx, by, "File", o) + 6;
        }
        {
            BtnOpts o; o.icon = "save"; o.act = [this] { session.save(); }; o.tip = "Save the set (Ctrl+S)";
            bx += u.btn ("saveset", bx, by, "Save", o) + 6;
            const auto undoName = session.doc.undoName(), redoName = session.doc.redoName();
            BtnOpts un; un.icon = "undo"; un.act = [this] { session.undo(); }; un.tip = undoName.isEmpty() ? juce::String ("Undo the last change (Ctrl+Z)") : "Undo: " + undoName + " (Ctrl+Z)";
            bx += u.btn ("undo", bx, by, "Undo", un) + 6;
            BtnOpts re; re.icon = "redo"; re.act = [this] { session.redo(); }; re.tip = redoName.isEmpty() ? juce::String ("Redo what was undone (Ctrl+Shift+Z)") : "Redo: " + redoName;
            bx += u.btn ("redo", bx, by, "Redo", re) + 6;
        }
        int rx = x + w;
        {
            BtnOpts o; o.icon = "gear"; o.tip = "The five setup steps: your audio interface, the place, the set, your devices, Try it";
            o.act = [this] { openSetup (front, -1); };
            rx -= Ui::btnW ("Set up"); u.btn ("setup", rx, by, "Set up", o);
        }
        // where we are playing: the place decides which output each sound goes to
        const int room = rx - 12 - bx;
        const bool label = room >= 96 + 66;
        const int pw = juce::jlimit (60, 180, room - (label ? 66 : 0));
        if (room >= 60)
        {
            rx -= 12 + pw;
            placeBox (u, rx, by, pw);
            if (label) u.txr (rx - 6, by + 3, "Playing at", c.dim);
        }
    }

    void placeBox (Ui& u, int x, int y, int w)
    {
        const auto all = session.layouts();
        const bool chosen = session.placeChosen();
        const int now = chosen ? session.layoutIndex() : -1;
        const auto text = juce::isPositiveAndBelow (now, (int) all.size()) ? all[(size_t) now].name : juce::String ("Pick the place");
        bool other = false;
        for (const auto& t : session.set().tracks) other = other || (t.kind == SetTrack::Kind::Audio && t.role == Role::Other && ! t.ownOutputs && ! t.clips.empty());
        const auto goes = layoutLine (session.layout(), session.outputNames(), session.engine.numOutputs(), other);
        pickBox (u, "place", x, y, w, text, chosen ? u.c.ink : u.c.dim, [this, all, now, x, y, w]
        {
            std::vector<MenuItem> m;
            for (int i = 0; i < (int) all.size(); ++i)
                m.push_back (item (all[(size_t) i].name, [this, name = all[(size_t) i].name] { session.chooseLayout (name); }, "Play at " + all[(size_t) i].name, false, i == now));
            m.push_back (line());
            m.push_back (item ("New place", [this] { session.chooseLayout (session.newPlace()); }, "A new place, a copy of the one in use"));
            m.push_back (item ("Edit...", [this] { openPlace (front); }, "What goes where in this place, its name, the outputs' names"));
            if (ui != nullptr) ui->menu (std::move (m), x, y + 18, w, 18);
        }, "Where are we playing? The place decides which output each sound goes to. Now: " + goes);
    }

    void fileMenu (int x, int y)
    {
        std::vector<MenuItem> m;
        m.push_back (item ("New set", [this] { session.newSet(); }, "An empty set (asks to save this one first)"));
        m.push_back (item ("Open...", [this] { session.openSet(); }, "A .hedronset file or a set's folder"));
        const auto recents = session.settings.recentSets();
        for (int i = 0; i < juce::jmin (5, recents.size()); ++i)
        {
            const juce::File f (recents[i]);
            m.push_back (item ("Open again: " + f.getFileNameWithoutExtension(), [this, f] { session.askToSave ([this, f] { session.openSetFile (f); }); },
                               f.getFullPathName(), ! f.existsAsFile()));
        }
        m.push_back (line());
        const bool busy = session.collecting();
        m.push_back (item ("Save as...", [this] { session.saveAs(); }, "A folder with the set and a copy of every file it plays", busy));
        m.push_back (item ("Save set file only...", [this] { session.saveSetFileOnly(); }, "The .hedronset alone; it points at the audio files where they are"));
        m.push_back (item ("Save as zip...", [this] { session.saveAsZip(); }, "The set's folder as one .zip, to share", busy));
        if (busy) m.push_back (item ("Stop saving", [this] { session.stopCollect(); }, session.collectLine()));
        m.push_back (line());
        m.push_back (item ("Open REAPER project...", [this] { session.openReaperProject(); }, "Your .RPP: its songs, tracks, click, MIDI and light show come over"));
        m.push_back (item ("REAPER report", [this] { openReport (front); },
                           "What came over from REAPER", session.lastReport.isEmpty()));
        m.push_back (item ("Save as REAPER project...", [this] { front.open (makeRppExportSheet (front)); },
                           "Writes the set as a REAPER project"));
        m.push_back (line());
        m.push_back (item ("Line up with click", [this] { session.lineUpWithClick(); }, "Lines the original songs and drums up with the click",
                           ! session.hasOriginalSongs() || session.lineUpRunning()));
        m.push_back (line());
        const bool still = ! session.isPlaying();
        m.push_back (item ("Import a song file...", [this] { session.importSongFile(); }, "A .hedronsong (a song exported from a set), at the end of the set", ! still));
        m.push_back (item ("Songs from another set...", [this] { session.songsFromAnotherSet(); }, "Songs of another set (its shelf's too), copied to the end of this one", ! still));
        m.push_back (line());
        m.push_back (item ("Export the light show...", [this] { host.saveLightShow (front); }, "The light show alone (looks, pads, parts, rig) as a .hedron file, for another set or the plugin in REAPER"));
        m.push_back (item ("Import a light show...", [this] { host.loadLightShow (front); }, "A light show from a .hedron file into this set (looks, pads, parts, rig). The songs' sound isn't in it"));
        {
            // the lights while the doors are open, before the first song (after a song: each song's settings)
            const bool dark = session.darkBeforeFirstSong();
            m.push_back (item ("Before the first song: warm front light", [this] { session.setDarkBeforeFirstSong (false); },
                               "Until the first song starts the lights show the between-songs look, a warm front light", false, ! dark));
            m.push_back (item ("Before the first song: dark", [this] { session.setDarkBeforeFirstSong (true); },
                               "Until the first song starts the lights stay dark", false, dark));
        }
        m.push_back (line());
        m.push_back (item ("Record...", [this] { front.open (makeRecordSheet (front, "record")); }, "Which inputs to record at this place, their names, where the takes go"));
        m.push_back (item ("Recordings...", [this] { front.open (makeRecordSheet (front, "takes")); }, "The takes recorded so far"));
        if (ui != nullptr) ui->menu (std::move (m), x, y + 18, 0, 18);
    }

    //==============================================================================
    // an interface was plugged in: play at the place that knows it, or say which place this is
    void offerBar (Ui& u, int x, int y, int w)
    {
        auto& s = u.s; const auto& c = u.c;
        const auto& offer = session.offer;
        const auto all = session.layouts();
        const auto placeName = juce::isPositiveAndBelow (offer.place, (int) all.size()) ? all[(size_t) offer.place].name : juce::String();
        const bool known = placeName.isNotEmpty();
        s.frame (x, y - 3, w, 24, c.acc, 4);
        int rx = x + w - 3;
        auto button = [&] (const char* bid, const char* ic, const juce::String& label, std::function<void()> act, const juce::String& tip)
        {
            BtnOpts o; o.icon = ic; o.act = std::move (act); o.tip = tip;
            rx -= Ui::btnW (label); u.btn (bid, rx, y, label, o); rx -= 6;
        };
        button ("offerlater", "close", "Dismiss", [this] { session.dismissOffer(); }, "Leave everything as it is; Playing at (top right) picks a place any time");
        button ("offerpick", "chevdown", "Pick", [this]
        {
            const auto places = session.layouts();
            std::vector<MenuItem> m;
            for (const auto& l : places) m.push_back (item (l.name, [this, name = l.name] { session.acceptOffer (name); }, "Play at " + l.name + " with this interface"));
            m.push_back (line());
            m.push_back (item ("New place", [this] { session.acceptOffer (session.newPlace()); }, "A new place for this interface"));
            popup (std::move (m));
        }, known ? juce::String ("Another place for this interface") : juce::String ("Say which place this is, or make a new one"));
        if (known) button ("offeruse", "check", "Switch", [this, placeName] { session.acceptOffer (placeName); }, "Play at " + placeName + " with this interface");
        const juce::String text = known ? "\"" + offer.name + "\" was plugged in. Play here as " + placeName + "?" : "\"" + offer.name + "\" is new. Which place is this?";
        u.tx (x + 9, y + 3, Ui::fit (text, (rx - x - 12) / 6), c.hi);
    }

    //==============================================================================
    // no songs yet: the ways to start
    void startPanel (Ui& u, int x, int y, int w, int h)
    {
        const auto& c = u.c;
        auto p = u.pane (x, y, w, h, "Start");
        int ty = p.y + 6;
        u.txc (p.x, p.w, ty, "No songs yet. How do you want to start?", c.hi);
        ty += 24;
        struct Way { const char* bid; const char* ic; const char* verb; juce::String title; juce::String body; std::function<void()> act; };
        std::vector<Way> ways {
            { "startdemo", "play", "Try", "The demo", "Two songs with their light show. Press play and watch the Show page: no lights or files needed.", [this] { session.openDemo(); } },
            { "startsong", "plus", "Add", "A song", "From its audio files: the backing track, click, guide... Hedron asks what each file is, the name and the tempo.", [this] { session.addSongFromFiles(); } },
            { "startopen", "open", "Open", "A Hedron set", "A .hedronset file or a set's folder, from another computer or a USB stick.", [this] { session.openSet(); } },
            { "startrpp", "open", "Import", "A REAPER project", "Your .RPP: its songs, tracks, click, MIDI and light show come over. The project isn't changed.", [this] { session.openReaperProject(); } },
            { "startset", "copy", "Copy", "Another set's songs", "Songs of another Hedron set (its shelf's too), with their tracks, lights and MIDI changes.", [this] { session.songsFromAnotherSet(); } },
            { "startfile", "open", "Import", "A song file", "A .hedronsong: a song exported from a set, with its light show and audio files.", [this] { session.importSongFile(); } } };
        if (const int shelved = (int) session.set().shelf.size(); shelved > 0)
            ways.push_back ({ "startshelf", "up", "Shelf", "The shelf (" + juce::String (shelved) + ")", "Songs put aside in this set: put one back into it.", [this] { shelfMenu(); } });
        const int cols = p.w >= 4 * 132 + 18 ? 4 : 2, bw = (p.w - (cols - 1) * 6) / cols;
        int bh = 0;
        for (const auto& wy : ways) bh = juce::jmax (bh, 12 + 6 + u.wrap (0, 0, bw - 12, wy.body, 0, false) + 6 + 18 + 6);
        const int rows = (int) (ways.size() + (size_t) cols - 1) / cols;
        bh = juce::jmin (bh, (p.y + p.h - ty - 30 - (rows - 1) * 12) / rows);
        for (size_t i = 0; i < ways.size(); ++i)
        {
            const auto& wy = ways[i];
            const int bx = p.x + (int) (i % (size_t) cols) * (bw + 6), by = ty + 6 + (int) (i / (size_t) cols) * (bh + 12);
            auto q = u.pane (bx, by, bw, bh, wy.title);
            u.s.clip (q.x, q.y, q.w, q.h);
            u.wrap (q.x, q.y, q.w, wy.body, c.ink);
            u.s.unclip();
            BtnOpts o; o.icon = wy.ic; o.act = wy.act; o.tip = wy.title + ": " + wy.body;
            u.btn (wy.bid, q.x + q.w - Ui::btnW (wy.verb), q.y + q.h - 18, wy.verb, o);
        }
        ty += 6 + rows * (bh + 12);
        if (ty + 12 <= p.y + p.h) u.txc (p.x, p.w, ty, Ui::fit ("Or drop a .RPP, a set or audio files on this page.", p.w / 6), c.ink);
        ty += 15;
        if (ty + 12 <= p.y + p.h)
            u.txc (p.x, p.w, ty, Ui::fit (session.settings.setupDone() ? "The tracks, pads, metronome and cues show up with the first song."
                                                                       : "First time here? Set up (top right) goes through the interface, place and devices.", p.w / 6), c.dim);
    }

    //==============================================================================
    // the songs
    void songsPane (Ui& u, int x, int y, int w, int h, const std::vector<SongInfo>& songs)
    {
        const auto& set = session.set();
        const bool still = ! session.isPlaying();
        PaneTab add; add.id = "addsong"; add.icon = "plus"; add.label = "Add"; add.tip = "A new song: from audio files, a song file or another set";
        add.act = [this, still]
        {
            popup ({ item ("From audio files...", [this] { session.addSongFromFiles(); }, "The backing track, click, guide...: Hedron asks what each file is and the tempo"),
                     item ("From a song file...", [this] { session.importSongFile(); }, "A .hedronsong (a song exported from a set), at the end", ! still),
                     item ("From another set...", [this] { session.songsFromAnotherSet(); }, "Songs of another set (its shelf's too), at the end", ! still) });
        };
        PaneTab shelf; shelf.id = "shelf"; shelf.label = set.shelf.empty() ? juce::String ("Shelf") : "Shelf " + juce::String ((int) set.shelf.size());
        shelf.lit = ! set.shelf.empty(); shelf.tip = "Songs not played for now: they stay in the set with everything that's theirs";
        shelf.act = [this] { shelfMenu(); };
        auto p = u.pane (x, y, w, h, "Songs", {}, { shelf, add });
        const int n = (int) songs.size(), listH = p.h - 15;
        const auto out = songsLeftOut (set);
        const int top = u.scrollOf ("setsongs");
        u.list ("setsongs", p.x, p.y, p.w, listH, n, 12, [&] (int i, int a, int ry, int cw) { songRow (u, i, a, ry, cw, songs, out, p.y, top); }, sel);
        // a song dragged to the list's top or bottom edge: the list scrolls under it, a row at a time
        if (dragging && u.now - dragScrollAt > 0.08)
        {
            const int rows = juce::jmax (1, listH / 12), edge = 6;
            int t = top;
            if (u.mouse.y < p.y + edge && t > 0) --t;
            else if (u.mouse.y > p.y + rows * 12 - edge && t < n - rows) ++t;
            if (t != top)
            {
                u.scrollTo ("setsongs", t);
                dropAt = juce::jlimit (0, n, t + (u.mouse.y - p.y + 6) / 12);
                dragScrollAt = u.now;
            }
        }
        u.tx (p.x, p.y + p.h - 12, Ui::fit (setTotalText (set, songs), p.w / 6), u.c.dim);
    }

    void songRow (Ui& u, int i, int a, int ry, int cw, const std::vector<SongInfo>& songs, const std::vector<bool>& out, int listY, int top)
    {
        auto& s = u.s; const auto& c = u.c;
        const auto& sg = songs[(size_t) i];
        const int n = (int) songs.size();
        const bool isSel = i == sel, cur = i == session.currentSong(), playing = session.isPlaying();
        const bool leftOut = juce::isPositiveAndBelow (i, (int) out.size()) && out[(size_t) i];
        const auto rid = id ("song", i);
        const bool over = u.hot (rid);
        if (isSel) s.block (a, ry, cw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (a, ry, cw, 12, c.faint, 1);
        // audio files dragged over the page: the song they would go to (more files for it)
        if (front.dropHover && u.mouse.x >= a && u.mouse.x < a + cw && u.mouse.y >= ry && u.mouse.y < ry + 12) s.frame (a, ry, cw, 12, c.acc, 1);
        auto& reg = u.region (rid, a, ry, cw, 12);
        reg.on = isSel;
        reg.tip = sg.name + (leftOut ? juce::String (" (not tonight)") : juce::String()) + ": click to go there, double-click to play, drag to move, right-click for more";
        reg.click = [this, i] { sel = i; if (! session.isPlaying()) session.goToSong (i); };
        reg.dbl = [this, i] { sel = i; session.goToSong (i, true); };
        reg.context = [this, i] { sel = i; songMenu (i); };
        // a song dragged to another place in the set (not while it plays)
        reg.down = [this, i] (const Pointer& m, const juce::ModifierKeys&) { dragFrom = i; dragY0 = m.y; dragging = false; dropAt = -1; };
        reg.drag = [this, n, listY, top] (const Pointer& m, const juce::ModifierKeys&)
        {
            if (dragFrom < 0 || session.isPlaying() || n < 2) return;
            if (! dragging && std::abs (m.y - dragY0) < 4) return;
            dragging = true;
            dropAt = juce::jlimit (0, n, top + (m.y - listY + 6) / 12);
        };
        reg.up = [this, n]
        {
            const int from = dragFrom, to = dropAt > dragFrom ? dropAt - 1 : dropAt;
            const bool moved = dragging;
            dragging = false; dragFrom = dropAt = -1;
            if (moved && to != from && juce::isPositiveAndBelow (to, n)) moveSong (from, to);
        };

        // the play sign: this song from its start; the one that's playing stops
        const Px col = isSel ? c.on : leftOut ? c.dim : cur ? c.hi : c.ink, d = isSel ? c.on : c.dim;
        const auto go = id ("songgo", i);
        u.playSign (a, ry, u.hot (go) ? c.hi : col, cur && playing);
        auto& g = u.region (go, a, ry, 12, 12);
        g.click = [this, i, cur, playing] { if (cur && playing) session.pause(); else { sel = i; session.goToSong (i, true); } };
        g.tip = juce::String (cur && playing ? "Stop " : "Play ") + sg.name + (cur && playing ? juce::String() : juce::String (" from its start"));
        u.tx (a + 15, ry, two (i + 1), d);
        const bool wide = cw >= 250;
        const int chars = (cw - 33) / 6 - (wide ? 12 : 6);
        if (renamingSong == i)
        {
            FieldOpts o; o.h = 12; o.tip = "The song's name (the spoken cue says it): Return keeps it, Esc leaves it";
            o.commit = [this, marker = sg.marker] (const juce::String& t)
            {
                renamingSong = -1;
                const auto name = t.trim();
                if (name.isNotEmpty()) session.edit ("Rename song", [&] (ShowSet& st) { if (juce::isPositiveAndBelow (marker, (int) st.markers.size())) st.markers[(size_t) marker].name = name; });
            };
            if (u.field ("songname", a + 33, ry, cw - 33 - 3, sg.name, o)) renameSeen = true;
            else if (renameSeen) renamingSong = -1;
        }
        else u.tx (a + 33, ry, Ui::fit (sg.name, chars), col);
        const double len = sg.end - sg.start;
        const Px nc = isSel ? c.on : c.num;
        const int right = a + cw - 3;
        if (leftOut) u.txr (right, ry, "out", d);
        else
        {
            if (wide) u.txr (right - 7 * 6, ry, juce::String (juce::roundToInt (session.set().tempo.bpmAt (sg.start + 0.01))), nc);
            u.txr (right, ry, timeText (len), nc);
        }
        // where the dragged song lands
        if (dragging && dropAt == i) s.fill (a, ry, cw, 1, c.hot);
        if (dragging && dropAt == n && i == n - 1) s.fill (a, ry + 11, cw, 1, c.hot);
    }

    void moveSong (int from, int to)
    {
        if (! session.moveSong (from, to)) return;
        sel = to;
        lastCurrent = session.currentSong();
        if (session.moveCheck.isEmpty()) return;
        // a count-in or guide that starts at the end of one song and belongs to the next stayed with the first
        auto lines = session.moveCheck;
        const int more = lines.size() - 6;
        if (more > 0) { lines.removeRange (6, more); lines.add ("and " + juce::String (more) + " more"); }
        front.say ("Moved. One thing to check", "These start in one song and run on into the next. They went with the song they start in, so they now play before another song:\n"
                                                    + lines.joinIntoString ("\n") + "\nListen there. If it's wrong: Undo, or move the sound on the Timeline.");
    }

    void songMenu (int song)
    {
        const auto songs = songsOf (session.set());
        if (! juce::isPositiveAndBelow (song, (int) songs.size())) return;
        const auto info = songs[(size_t) song];
        const int last = (int) songs.size() - 1;
        const bool still = ! session.isPlaying();
        const int number = session.set().markers[(size_t) info.marker].number;
        const auto* options = session.set().findOptions (number);
        const bool goesOn = options != nullptr && options->goOn, leftOut = options != nullptr && options->notTonight;
        std::vector<MenuItem> m;
        m.push_back (item ("Play", [this, song] { session.goToSong (song, true); }, "Play the song from its start"));
        m.push_back (item ("Settings...", [this, song] { front.open (makeSongSheet (front, song)); }, "Its name, tempo, time signature, count-in, tempo changes, and what the lights do after it"));
        m.push_back (item ("Levels...", [this, song] { front.open (makeSongLevelsSheet (front, song)); }, "Each track's level in this song only, and Match (loudness)"));
        m.push_back (item ("Add files...", [this, song] { session.addFilesToSong (song); }, "More audio files for this song"));
        m.push_back (item ("Rename", [this, song] { renamingSong = song; renameSeen = false; if (ui != nullptr) ui->editNow ("songname"); }, "Type a new name"));
        m.push_back (line());
        m.push_back (item (leftOut ? "Play tonight" : "Not tonight", [this, number, leftOut]
        {
            session.edit (leftOut ? "Play it tonight" : "Not tonight", [number, leftOut] (ShowSet& st) { st.optionsFor (number).notTonight = ! leftOut; });
        }, leftOut ? "Back in tonight's set" : "It stays in the set, but PLAY and the song jumps pass over it tonight"));
        m.push_back (item ("Shelve", [this, song] { session.shelveSong (song); }, "Out of the set for now, kept with everything that's its (the Shelf)", ! still));
        m.push_back (item ("Export...", [this, song] { session.exportSong (song); }, "The song as a .hedronsong file, with its light show and audio files", session.collecting()));
        if (session.hasOriginalSongs ({ song }))
            m.push_back (item ("Line up with click", [this, song] { session.lineUpWithClick ({ song }); }, "Lines the original song and drums up with the click", session.lineUpRunning()));
        if (song < last)
        {
            m.push_back (line());
            const auto next = songs[(size_t) song + 1].name;
            m.push_back (item ("Wait for PLAY", [this, number, goesOn] { if (goesOn) session.edit ("Wait for PLAY", [number] (ShowSet& st) { st.optionsFor (number).goOn = false; }); },
                               "After the song the set stops at \"" + next + "\" and waits", false, ! goesOn));
            m.push_back (item ("Go on into next", [this, number, goesOn] { if (! goesOn) session.edit ("Go on into the next song", [number] (ShowSet& st) { st.optionsFor (number).goOn = true; }); },
                               "After the song the set plays on into \"" + next + "\"", false, goesOn));
        }
        m.push_back (line());
        const juce::String stopFirst = still ? juce::String() : juce::String (" (stop the set first)");
        m.push_back (item ("Move up", [this, song] { moveSong (song, song - 1); }, "One place up in the set (Alt+Up)" + stopFirst, ! still || song == 0));
        m.push_back (item ("Move down", [this, song] { moveSong (song, song + 1); }, "One place down in the set (Alt+Down)" + stopFirst, ! still || song == last));
        m.push_back (item ("Move to start", [this, song] { moveSong (song, 0); }, "To the start of the set" + stopFirst, ! still || song == 0));
        m.push_back (item ("Move to end", [this, song, last] { moveSong (song, last); }, "To the end of the set" + stopFirst, ! still || song == last));
        m.push_back (line());
        m.push_back (item ("Take out", [this, info]
        {
            // found again by where it starts and its name (the list may have changed while the menu was open);
            // its lights go with it
            const auto now = songsOf (session.set());
            for (int k = 0; k < (int) now.size(); ++k)
                if (std::abs (now[(size_t) k].start - info.start) < 1.0e-6 && now[(size_t) k].name == info.name) { session.takeSongOut (k); break; }
        }, "Take \"" + info.name + "\" out of the set (Undo brings it back)"));
        popup (std::move (m));
    }

    void shelfMenu()
    {
        const auto& set = session.set();
        const bool still = ! session.isPlaying();
        std::vector<MenuItem> m;
        if (set.shelf.empty()) m.push_back (item ("No songs on the shelf", {}, "Right-click a song > Shelve", true));
        for (int i = 0; i < (int) set.shelf.size() && i < 100; ++i)
        {
            const auto sh = songsOf (set.shelf[(size_t) i]);
            const auto name = sh.empty() ? juce::String ("(no name)") : sh[0].name;
            m.push_back (item (name, [this, i, name] { shelfSongMenu (i, name); }, "What to do with \"" + name + "\""));
        }
        m.push_back (line());
        m.push_back (item ("Import a song file...", [this] { session.importSongFile(); }, "A .hedronsong, at the end of the set", ! still));
        m.push_back (item ("Songs from another set...", [this] { session.songsFromAnotherSet(); }, "Copies songs of another set to the end of this one", ! still));
        popup (std::move (m));
    }

    void shelfSongMenu (int shelfIndex, const juce::String& name)
    {
        const auto songs = songsOf (session.set());
        const bool still = ! session.isPlaying();
        const int n = (int) songs.size(), after = juce::jlimit (-1, n - 1, sel);
        std::vector<MenuItem> m;
        m.push_back (item ("Back at the end", [this, shelfIndex, n] { session.putBackFromShelf (shelfIndex, n); }, "\"" + name + "\" back into the set, at its end", ! still));
        if (after >= 0 && after < n - 1)
            m.push_back (item ("Back after " + songs[(size_t) after].name, [this, shelfIndex, after]
            {
                if (session.putBackFromShelf (shelfIndex, after + 1)) { sel = after + 1; lastCurrent = session.currentSong(); }
            }, "\"" + name + "\" back into the set, after the selected song", ! still));
        m.push_back (item ("Back at the start", [this, shelfIndex] { session.putBackFromShelf (shelfIndex, 0); }, "\"" + name + "\" back into the set, at its start", ! still || n == 0));
        m.push_back (line());
        m.push_back (item ("Export...", [this, shelfIndex] { session.exportSong (-1, shelfIndex); }, "The song as a .hedronsong file, with its light show and audio files", session.collecting()));
        m.push_back (item ("Take off the shelf...", [this, shelfIndex] { session.dropFromShelf (shelfIndex); }, "Out of the set for good (asks first)"));
        popup (std::move (m));
    }

    //==============================================================================
    // the tracks
    std::vector<int> tracksShown (const std::vector<SongInfo>& songs) const
    {
        const auto& set = session.set();
        std::vector<int> wanted;
        if (showAll || songs.empty())
        {
            for (size_t i = 0; i < set.tracks.size(); ++i) wanted.push_back ((int) i);
            return wanted;
        }
        // the tracks with something in the song, and every track for a device (its row is where the song's changes are made)
        const auto inSong = tracksInSong (set, songs[(size_t) sel]);
        for (size_t i = 0; i < set.tracks.size(); ++i)
            if (set.tracks[i].kind == SetTrack::Kind::Midi || std::find (inSong.begin(), inSong.end(), (int) i) != inSong.end()) wanted.push_back ((int) i);
        return wanted;
    }

    void tracksPane (Ui& u, int x, int y, int w, int h, const std::vector<SongInfo>& songs)
    {
        auto& s = u.s; const auto& c = u.c;
        const auto shown = tracksShown (songs);
        PaneTab all; all.id = "alltracks"; all.label = "All"; all.on = showAll; all.act = [this] { showAll = ! showAll; };
        all.tip = showAll ? "Only the tracks with something in the selected song" : "Every track of the set";
        PaneTab add; add.id = "addtrack"; add.icon = "plus"; add.label = "Add"; add.tip = "A new track: audio files for the selected song, or a track for a device";
        add.act = [this, name = songs[(size_t) sel].name]
        {
            popup ({ item ("Audio files...", [this] { session.addFilesToSong (sel); }, "Audio files for \"" + name + "\": a backing track, samples, a click..."),
                     item ("Device track...", [this] { front.open (makeDeviceTrackSheet (front)); }, "A track that sends program and control changes to a Helix, an amp, an effect board") });
        };
        const juce::String songName = songs[(size_t) sel].name;
        auto p = showAll ? u.pane (x, y, w, h, "Tracks", {}, { all, add })
                         : u.pane (x, y, w, h, "Tracks of ", Ui::fit (songName, juce::jmax (4, (w - 24 - 120) / 6 - 10)), { all, add });
        int ty = p.y;

        // one line over the table when something needs saying: files missing, the place's interface away, no place yet
        const auto away = session.placeAway();
        if (! missingNames.isEmpty())
        {
            BtnOpts o; o.icon = "search"; o.text = c.bad; o.act = [this] { session.findMissingFiles(); checkSoon(); };
            o.tip = "Show Hedron the folder the missing files are in; it finds them by name, in the folders inside it too";
            const int bw = u.btn ("findmissing", p.x + p.w - Ui::btnW ("Find"), ty, "Find", o);
            u.icon ("warn", p.x, ty + 4, c.bad);
            const auto text = juce::String (missingNames.size()) + (missingNames.size() == 1 ? " file missing: " : " files missing: ") + missingNames.joinIntoString (", ");
            u.tx (p.x + 15, ty + 3, Ui::fit (text, (p.w - 15 - bw - 6) / 6), c.bad);
            u.region ("missing", p.x, ty, p.w - bw - 6, 18).tip = text;
            ty += 21;
        }
        else if (session.pendingPlace.isNotEmpty() || away.isNotEmpty())
        {
            const auto text = session.pendingPlace.isNotEmpty() ? "After this song: " + session.pendingPlace : away;
            u.tx (p.x, ty, Ui::fit (text, p.w / 6), c.warn);
            u.region ("placenote", p.x, ty, p.w, 12).tip = text;
            ty += 15;
        }
        else if (! session.placeChosen() && p.h >= 150)
        {
            u.tx (p.x, ty, Ui::fit ("No place picked yet: every track plays on 1/2.", p.w / 6), c.dim);
            u.region ("placenote", p.x, ty, p.w, 12).tip = "Pick the place at the top (Playing at): it decides each output";
            ty += 15;
        }

        const bool full = p.w >= 520, low = p.y + p.h - ty < 80;
        const int c1 = full ? (p.w / 5 / 6) * 6 : juce::jlimit (72, 120, (p.w / 4 / 6) * 6);
        const int c2 = full ? (p.w * 17 / 100 / 6) * 6 : 0, c3 = full ? (p.w / 4 / 6) * 6 : p.w >= 330 ? 60 : 0;
        const int sx = p.x + 3 + c1 + c2 + c3, slw = p.x + p.w - sx - 54 - 6 - 48 - 6;
        if (! low)
        {
            u.tx (p.x + 3, ty, "Track", c.dim);
            if (full) u.tx (p.x + 3 + c1, ty, "What is it?", c.dim);
            if (c3 > 0) u.tx (p.x + 3 + c1 + c2, ty, full ? "Where it goes" : "Goes", c.dim);
            u.tx (sx, ty, "Volume", c.dim);
            s.hline (p.x, ty + 14, p.w, c.line);
            ty += 18;
        }
        if (shown.empty()) { u.tx (p.x + 3, ty + 3, "No tracks yet: Add brings some.", c.dim); return; }
        u.list ("tracks", p.x, ty, p.w, p.y + p.h - ty + 3, (int) shown.size(), 21, [&] (int row, int a, int ry, int cw)
        {
            trackRow (u, shown[(size_t) row], a, ry, cw, p.w - cw, p.x, c1, c2, c3, sx, slw, full);
        });
    }

    void trackRow (Ui& u, int i, int a, int ry, int cw, int cut, int px, int c1, int c2, int c3, int sx, int slw, bool full)
    {
        auto& s = u.s; const auto& c = u.c;
        const auto& set = session.set();
        const auto& t = set.tracks[(size_t) i];
        const bool missing = juce::isPositiveAndBelow (i, (int) trackMissing.size()) && trackMissing[(size_t) i];
        // the row: its menu (right-click) anywhere
        auto& row = u.region (id ("trow", i), a, ry, cw, 21);
        row.context = [this, i] { trackMenu (i); };
        row.tip = t.name + ": right-click to rename or delete";
        // the name: double-click renames
        if (renamingTrack == i)
        {
            FieldOpts o; o.h = 12; o.tip = "The track's name: Return keeps it, Esc leaves it";
            o.commit = [this, i] (const juce::String& text)
            {
                renamingTrack = -1;
                const auto n = text.trim();
                if (n.isNotEmpty()) changeTrack (i, "Rename track", [n] (SetTrack& tr) { tr.name = n; });
            };
            if (u.field ("trkname", px + 3, ry + 3, c1 - 6, t.name, o)) renameSeen = true;
            else if (renameSeen) renamingTrack = -1;
        }
        else
        {
            u.tx (px + 3, ry + 3, Ui::fit (t.name, c1 / 6 - 1), missing ? c.bad : t.muted ? c.dim : c.ink);
            auto& nm = u.region (id ("tname", i), px, ry, c1, 21);
            nm.dbl = [this, i] { startRenameTrack (i); };
            nm.context = [this, i] { trackMenu (i); };
            nm.tip = t.name + (missing ? juce::String (" (a file is missing)") : juce::String()) + (t.muted ? juce::String (", muted") : juce::String())
                     + ": double-click to rename, right-click for more";
        }
        const int kx = px + 3 + c1, gx = kx + c2;
        if (t.kind == SetTrack::Kind::Audio)
        {
            // what it is: its role decides where it goes in the place we're at; or outputs of its own
            if (full)
                pickBox (u, id ("trole", i), kx, ry, c2 - 6, t.ownOutputs ? juce::String ("Own outputs") : juce::String (roleName (t.role)), c.ink,
                         [this, i] { roleMenu (i); }, "What is " + t.name + "? Its role decides where it goes in the place you're at");
            if (c3 > 0)
            {
                const auto outs = trackOutputs (set, t, session.layout());
                const int n = session.engine.numOutputs();
                bool there = true;
                for (const auto& o : outs) there = there && outputExists (o, n);
                const auto route = routeLabel (session.outputNames(), n, outs);
                const bool noPlace = ! t.ownOutputs && ! session.placeChosen();
                auto shownRoute = noPlace && route.startsWith ("Outputs ") ? route.fromFirstOccurrenceOf ("Outputs ", false, false) : route;
                if (! full) shownRoute = shownRoute.upToFirstOccurrenceOf (" (", false, false);   // (the tip has it all)
                u.tx (gx, ry + 3, Ui::fit (shownRoute, (c3 - 6) / 6), outs.empty() || noPlace ? c.dim : there ? c.ink : c.bad);
                auto& g = u.region (id ("tgoes", i), gx, ry, c3 - 6, 21);
                g.tip = (t.ownOutputs ? "Its own outputs: " : juce::String (roleName (t.role)) + " goes to ") + route
                        + (t.ownOutputs ? juce::String() : noPlace ? juce::String (" until you pick the place") : " at " + session.layout().name);
                g.context = [this, i] { trackMenu (i); };
            }
            SliderOpts o; o.def = 1.0f / 1.5f; o.snap = 1.0f / 1.5f; o.tip = "Volume of " + t.name + ": drag, Shift for fine, double-click for 0 dB";
            o.began = [this] (bool first) { if (first) dragFirst = true; };
            u.slider (id ("trk", i), sx, ry + 3, slw - cut, t.volume / 1.5f, [this, i] (float v)
            {
                const float g = v * 1.5f;
                session.dragEdit (dragFirst, "Track volume", [i, g] (ShowSet& st) { if (juce::isPositiveAndBelow (i, (int) st.tracks.size())) st.tracks[(size_t) i].volume = g; });
                dragFirst = false;
            }, o);
            u.txr (sx + slw + 6 + 48 - cut, ry + 3, gainText (t.volume), c.num);
        }
        else if (t.kind == SetTrack::Kind::Midi)
        {
            if (full) u.tx (kx, ry + 3, "MIDI", c.dim);
            // the device it sends to, and the song's changes
            const auto outs = session.engine.midiOutputs();
            const int at = matchMidiDevice (outs, t.midiDevice);   // also "2- HELIX" for a saved "HELIX"
            const bool bad = t.midiDevice.isEmpty() || at < 0;
            const auto text = t.midiDevice.isEmpty() ? juce::String ("Pick the device") : at >= 0 ? outs[at] : t.midiDevice + " (not here)";
            int count = 0;
            const auto songs = songsOf (set);
            if (juce::isPositiveAndBelow (sel, (int) songs.size())) count = (int) midiChanges (t, songs[(size_t) sel]).size();
            const int ew = Ui::btnW ("Edit"), dx = full ? gx : px + 3 + c1, dw = juce::jmax (48, sx + slw + 6 + 48 - cut - ew - 6 - 30 - dx);
            pickBox (u, id ("tdev", i), dx, ry, dw, text, bad ? c.bad : c.ink, [this, i, dx, ry, dw] { deviceMenu (i, dx, ry, dw); },
                     "Sends to: the MIDI device this track's changes go to (a Helix, an amp, an effect board)");
            u.txr (dx + dw + 6 + 30, ry + 3, juce::String (count), c.num);
            BtnOpts e; e.icon = "pencil"; e.act = [this, i] { front.open (makeMidiSheet (front, i, sel)); };
            e.tip = juce::String (count) + (count == 1 ? " change" : " changes") + " in this song: program changes, control changes, notes. Edit them, and the channel";
            u.btn (id ("tchg", i), dx + dw + 6 + 36, ry, "Edit", e);
        }
        else
        {
            if (full) u.tx (kx, ry + 3, "Lights", c.dim);
            const int lx = full ? gx : px + 3 + c1;
            u.tx (lx, ry + 3, Ui::fit ("The light show (on the Timeline)", (a + cw - 54 - 6 - lx) / 6), c.dim);
        }
        BtnOpts m; m.icon = "mute"; m.w = 54; m.on = t.muted; m.fill = c.badsel; m.fillHi = c.badhi; m.onText = c.white;
        m.tip = (t.muted ? "Unmute " : "Mute ") + t.name + (t.kind == SetTrack::Kind::Midi ? juce::String (" (a muted device track sends nothing)") : t.kind == SetTrack::Kind::Hedron ? juce::String (" (muted: no light show)") : juce::String());
        m.act = [this, i, muted = t.muted] { changeTrack (i, muted ? "Unmute track" : "Mute track", [muted] (SetTrack& tr) { tr.muted = ! muted; }); };
        u.btn (id ("tmute", i), a + cw - 54, ry, "Mute", m);
        s.dots (a, ry + 19, cw, 1, c.faint);
    }

    void changeTrack (int track, const juce::String& what, const std::function<void (SetTrack&)>& fn)
    {
        session.edit (what, [&] (ShowSet& st) { if (juce::isPositiveAndBelow (track, (int) st.tracks.size())) fn (st.tracks[(size_t) track]); });
    }

    void startRenameTrack (int track) { renamingTrack = track; renameSeen = false; if (ui != nullptr) ui->editNow ("trkname"); }

    void trackMenu (int track)
    {
        const auto& tracks = session.set().tracks;
        if (! juce::isPositiveAndBelow (track, (int) tracks.size())) return;
        const auto t = tracks[(size_t) track];
        std::vector<MenuItem> m;
        m.push_back (item ("Rename", [this, track] { startRenameTrack (track); }, "Type a new name for " + t.name));
        if (t.kind == SetTrack::Kind::Audio) m.push_back (item ("What is it...", [this, track] { roleMenu (track); }, "Its role (where it goes), or outputs of its own"));
        if (t.kind == SetTrack::Kind::Midi)
        {
            m.push_back (item ("Device...", [this, track] { if (ui != nullptr) deviceMenu (track, ui->mouse.x, ui->mouse.y - 12, 0); }, "The MIDI device it sends to"));
            m.push_back (item ("Changes...", [this, track] { front.open (makeMidiSheet (front, track, sel)); }, "What it sends in the selected song"));
        }
        m.push_back (line());
        m.push_back (item ("Delete...", [this, track] { deleteTrack (track); }, "Delete the track, in every song", t.kind == SetTrack::Kind::Hedron || session.isPlaying()));
        popup (std::move (m));
    }

    void deleteTrack (int track)
    {
        const auto& tracks = session.set().tracks;
        if (! juce::isPositiveAndBelow (track, (int) tracks.size())) return;
        const auto t = tracks[(size_t) track];
        auto remove = [this, track, name = t.name]
        {
            session.edit ("Delete track", [&] (ShowSet& st)
            {
                if (juce::isPositiveAndBelow (track, (int) st.tracks.size()) && st.tracks[(size_t) track].name == name) st.tracks.erase (st.tracks.begin() + track);
            });
            checkSoon();
        };
        if (t.clips.size() + t.midiItems.size() == 0) { remove(); return; }
        front.ask ("Delete the track \"" + t.name + "\"?",
                   juce::String (t.kind == SetTrack::Kind::Midi ? "Its changes go with it, in every song." : "Its sounds go with it, in every song (the audio files stay on the disk).") + " Undo brings it back.",
                   { Answer { "Delete", "trash", remove, true }, Answer { "Keep", "close", {}, false } });
    }

    void roleMenu (int track)
    {
        const auto& tracks = session.set().tracks;
        if (! juce::isPositiveAndBelow (track, (int) tracks.size())) return;
        const auto& t = tracks[(size_t) track];
        std::vector<MenuItem> m;
        for (auto r : kRolesListed)
            m.push_back (item (roleName (r), [this, track, r] { changeTrack (track, "Track role", [r] (SetTrack& tr) { tr.role = r; tr.ownOutputs = false; }); },
                               juce::String (roleName (r)) + ": it plays where the place you're at sends this role", false, ! t.ownOutputs && t.role == r));
        m.push_back (line());
        m.push_back (item ("Own outputs...", [this, track] { ownOutputsMenu (track); }, "This track always goes to the output (or pair) you pick, whatever the place", false, t.ownOutputs));
        popup (std::move (m));
    }

    void ownOutputsMenu (int track)
    {
        const auto choices = outputChoices (session.outputNames(), session.engine.numOutputs());
        auto pickOne = [this, track] (std::vector<TrackOutput> outs)
        {
            changeTrack (track, "Track's own outputs", [outs] (SetTrack& t) { t.ownOutputs = true; t.toMaster = false; t.outputs = outs; });
        };
        std::vector<MenuItem> m;
        m.push_back (item ("Always goes to:", {}, {}, true));
        for (const auto& ch : choices)
            m.push_back (item ((ch.single ? "Single: " : "") + ch.label, [pickOne, ch] { pickOne ({ TrackOutput { ch.channel, ch.mono, 1.0f } }); }, "This track always goes to " + ch.label));
        if (choices.empty()) m.push_back (item ("(no audio interface is open)", {}, {}, true));
        m.push_back (line());
        m.push_back (item ("Off (not played)", [pickOne] { pickOne ({}); }, "This track goes nowhere"));
        popup (std::move (m));
    }

    void deviceMenu (int track, int x, int y, int w)
    {
        const auto outs = session.engine.midiOutputs();
        const auto& t = session.set().tracks[(size_t) track];
        const int at = matchMidiDevice (outs, t.midiDevice);
        auto setTo = [this, track] (const juce::String& n) { changeTrack (track, "MIDI device", [n] (SetTrack& tr) { tr.midiDevice = n; }); };
        std::vector<MenuItem> m;
        m.push_back (item ("(none)", [setTo] { setTo ({}); }, "Sends to nothing", false, t.midiDevice.isEmpty()));
        for (int i = 0; i < outs.size(); ++i) m.push_back (item (outs[i], [setTo, n = outs[i]] { setTo (n); }, "Send to " + outs[i], false, i == at));
        if (t.midiDevice.isNotEmpty() && at < 0) m.push_back (item (t.midiDevice + " (not here)", {}, "The device the set names isn't connected", true, true));
        if (ui != nullptr) ui->menu (std::move (m), x, y + 18, w, 18);
    }

    //==============================================================================
    // the sample pads
    void padsPane (Ui& u, int x, int y, int w, int h)
    {
        auto& s = u.s; const auto& c = u.c;
        const auto& set = session.set();
        const bool shown = padsShown();
        PaneTab fold; fold.id = "padsfold"; fold.icon = shown ? "chevdown" : "chevup"; fold.label = shown ? "Hide" : "Show";
        fold.tip = shown ? "Fold the sample pads away (the tracks get the room)" : "The sample pads: sounds fired by hand, by a key or a note";
        fold.act = [this, shown] { setPadsShown (! shown); };
        int used = 0;
        for (const auto& pd : set.samplePads) if (pd.file.isNotEmpty()) ++used;
        auto p = u.pane (x, y, w, h, "Sample pads", shown || used == 0 ? juce::String() : "  " + juce::String (used), { fold });
        if (! shown) return;
        const int cols = w < 300 ? 2 : h < 57 ? 8 : 4, pw = (p.w - (cols - 1) * 6) / cols;
        for (int i = 0; i < 8; ++i)
        {
            const bool have = i < (int) set.samplePads.size() && set.samplePads[(size_t) i].file.isNotEmpty();
            const auto* pad = have ? &set.samplePads[(size_t) i] : nullptr;
            const bool missing = have && juce::isPositiveAndBelow (i, (int) padMissing.size()) && padMissing[(size_t) i];
            const auto pid = id ("smp", i);
            const int bx = p.x + (i % cols) * (pw + 6), by = p.y + (i / cols) * 21;
            const bool on = have && (u.held (pid) || session.player.sampleSounding (i));
            const bool dropHere = front.dropHover && u.mouse.x >= bx && u.mouse.x < bx + pw && u.mouse.y >= by && u.mouse.y < by + 18;
            if (on) s.block (bx, by, pw, 18, c.hi, 1);
            else { if (have) s.block (bx, by, pw, 18, c.well, 1); s.frame (bx, by, pw, 18, dropHere ? c.acc : missing ? c.bad : have ? (u.hot (pid) ? c.ink : c.line) : c.faint, 1, ! have && ! dropHere); }
            u.tx (bx + 6, by + 3, juce::String (i + 1), on ? c.black : c.dim);
            const auto name = have ? (pad->name.isNotEmpty() ? pad->name : "Pad " + juce::String (i + 1)) : juce::String ("Empty");
            u.tx (bx + 18, by + 3, Ui::fit (name, (pw - 24) / 6), on ? c.black : missing ? c.bad : have ? c.ink : c.line);
            auto& reg = u.region (pid, bx, by, pw, 18);
            reg.context = [this, i] { front.open (makeSamplePadSheet (front, i)); };
            if (have)
            {
                const bool hold = pad->hold;
                reg.down = [this, i] (const Pointer&, const juce::ModifierKeys&) { session.player.triggerSample (i); };
                if (hold) reg.up = [this, i] { session.player.stopSample (i); };
                juce::String how;
                if (pad->key != 0) how << ", key " << juce::KeyPress (pad->key).getTextDescription().toUpperCase();
                if (pad->midiNote >= 0) how << ", note " << juce::MidiMessage::getMidiNoteName (pad->midiNote, true, true, 3);
                reg.tip = "Play " + name + (hold ? juce::String (" while held") : juce::String (" (again: stop)")) + how + (missing ? juce::String (". Its file is missing") : juce::String())
                          + ". Right-click: its sound, name, key, note";
            }
            else
            {
                reg.click = [this, i] { front.open (makeSamplePadSheet (front, i)); };
                reg.tip = "An empty pad: click to give it a sound, a name, a key (or drop an audio file on it)";
            }
        }
    }

    bool padsShown() const { return session.settings.file().getBoolValue ("padsShown", true); }
    void setPadsShown (bool on) { session.settings.file().setValue ("padsShown", on); }

    void padSound (int pad, const juce::File& file)
    {
        // (into the set's Media folder first)
        session.copyIntoSet ({ file }, [this, pad] (const juce::Array<juce::File>& placed) { if (! placed.isEmpty()) padSoundNow (pad, placed[0]); });
    }

    void padSoundNow (int pad, const juce::File& f)
    {
        session.edit ("Pad sound", [&] (ShowSet& st)
        {
            if ((int) st.samplePads.size() <= pad) st.samplePads.resize ((size_t) pad + 1);
            auto& p = st.samplePads[(size_t) pad];
            const bool fresh = p.file.isEmpty();
            p.file = storedPath (st, f);
            p.name = f.getFileNameWithoutExtension();
            // a new pad gets the key with its number (1 to 8) if no pad has it, so the pad shows how to fire it
            const int key = '1' + pad;
            bool taken = false;
            for (const auto& other : st.samplePads) taken = taken || other.key == key;
            if (fresh && p.key == 0 && p.midiNote < 0 && pad < 9 && ! taken) p.key = key;
        });
        checkSoon();
    }

    //==============================================================================
    // the metronome and the spoken cues
    bool clickTrack() const
    {
        for (const auto& t : session.set().tracks)
            if (t.kind == SetTrack::Kind::Audio && t.role == Role::Click && ! t.muted && ! t.clips.empty()) return true;
        return false;
    }

    void volumeRow (Ui& u, const std::string& sid, int x, int y, int w, float gain, bool off, bool withText, const juce::String& what, const juce::String& undoName,
                    std::function<void (ShowSet&, float)> apply)
    {
        SliderOpts o; o.def = 1.0f / 1.5f; o.snap = 1.0f / 1.5f; o.off = off; o.tip = "Volume of the " + what + ": drag, Shift for fine, double-click for 0 dB";
        o.began = [this] (bool first) { if (first) dragFirst = true; };
        const int tw = withText ? 48 : 0;
        u.slider (sid, x, y, w - tw, gain / 1.5f, [this, undoName, apply] (float v)
        {
            const float g = v * 1.5f;
            session.dragEdit (dragFirst, undoName, [&apply, g] (ShowSet& st) { apply (st, g); });
            dragFirst = false;
        }, o);
        if (withText) u.txr (x + w, y, gainText (gain), off ? u.c.line : u.c.num);
    }

    void metroPane (Ui& u, int x, int y, int w, int h, bool small)
    {
        const auto& c = u.c;
        const auto& m = session.set().metronome;
        PaneTab edit; edit.id = "metroedit"; edit.icon = "pencil"; edit.label = "Edit"; edit.tip = "The click's sound, the beats, count-in only, the accent";
        edit.act = [this] { front.open (makeMetronomeSheet (front)); };
        auto p = u.pane (x, y, w, h, w >= 129 ? "Metronome" : "Click", {}, { edit });
        u.onoff ("metroon", p.x, p.y, m.on, [this, on = m.on] { session.edit ("Metronome", [on] (ShowSet& st) { st.metronome.on = ! on; }); },
                 m.on ? "Switch Hedron's click off" : "Switch Hedron's click on: it follows each song's tempo and plays where the place sends the click");
        volumeRow (u, "metrovol", p.x + 51, p.y + 3, p.w - 51, m.volume, ! m.on, ! small, "metronome", "Metronome volume", [] (ShowSet& st, float g) { st.metronome.volume = g; });
        if (small) return;
        const bool ct = clickTrack();
        static const char* sounds[] = { "Click", "Beep", "Woodblock", "Cowbell" };
        static const char* beats[] = { "every beat", "8ths", "triplets", "16ths" };
        juce::String text; Px col = c.dim;
        if (m.on && ct) { text = "A click track plays too: both sound."; col = c.warn; }
        else if (! m.on) text = ct ? "Off: the click track plays." : "Off, no click track: no click.";
        else text = juce::String (sounds[juce::jlimit (0, 3, m.sound)]) + ", " + beats[juce::jlimit (1, 4, m.subdivision) - 1] + (m.countInOnly ? ", count-in only" : "") + (m.accent ? ", accent" : "");
        u.tx (p.x, p.y + 24, Ui::fit (text, p.w / 6), col);
        u.region ("metrosays", p.x, p.y + 24, p.w, 12).tip = text;
    }

    void cuesPane (Ui& u, int x, int y, int w, int h, bool small)
    {
        const auto& c = u.c;
        const auto& q = session.set().cues;
        PaneTab edit; edit.id = "cuesedit"; edit.icon = "pencil"; edit.label = "Edit"; edit.tip = "What the voice says, which voice, your own recordings, Listen";
        edit.act = [this] { front.open (makeCuesSheet (front, [this] { return sel; })); };
        auto p = u.pane (x, y, w, h, w >= 135 ? "Spoken cues" : "Cues", {}, { edit });
        u.onoff ("cueson", p.x, p.y, q.on, [this, on = q.on] { session.edit ("Spoken cues", [on] (ShowSet& st) { st.cues.on = ! on; }); },
                 q.on ? "Switch the spoken cues off" : "Switch the spoken cues on: a voice in the in-ears before each song");
        volumeRow (u, "cuesvol", p.x + 51, p.y + 3, p.w - 51, q.volume, ! q.on, ! small, "spoken cues", "Cues volume", [] (ShowSet& st, float g) { st.cues.volume = g; });
        if (small) return;
        juce::String text; Px col = c.dim;
        if (! q.on) text = "Off.";
        else if (session.makingVoices()) text = "Making the voice files...";
        else if (session.voiceProblem.isNotEmpty()) { text = session.voiceProblem; col = c.bad; }
        else if (const int n = session.voicesMissing(); n > 0) { text = juce::String (n) + " voice files still to make."; col = c.warn; }
        else
        {
            juce::StringArray said;
            if (q.songNames) said.add ("song names");
            if (q.countIn) said.add ("count-in");
            if (q.partNames) said.add ("part names");
            text = said.isEmpty() ? juce::String ("Nothing to say.") : said.joinIntoString (", ");
            text = text.substring (0, 1).toUpperCase() + text.substring (1) + ".";
        }
        u.tx (p.x, p.y + 24, Ui::fit (text, p.w / 6), col);
        u.region ("cuessays", p.x, p.y + 24, p.w, 12).tip = text;
    }

    //==============================================================================
    // the drums played live: a lamp per drum that lights up with every hit, Mute and Edit; without drums the button
    // that sets them up
    std::array<int, kMaxDrums> drumSeen { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    std::array<double, kMaxDrums> drumHitAt {};

    void drumsPane (Ui& u, int x, int y, int w, int h)
    {
        auto& s = u.s; const auto& c = u.c;
        auto& drums = session.drums;
        if (! drums.any())
        {
            auto p = u.pane (x, y, w, h, "Drums");
            BtnOpts o; o.icon = "plus"; o.tip = "The drummer's trigger module plays sounds through Hedron: a kick on MIDI note 36 and a snare on 38 to start with, every note can be changed";
            o.act = [this] { session.drums.setUp(); front.open (makeDrumsSheet (front)); };
            u.btn ("drumssetup", p.x, p.y, Ui::btnW ("Set up drum triggers...") <= p.w ? "Set up drum triggers..." : "Set up...", o);
            return;
        }
        const bool silent = drums.allMuted();
        PaneTab mute; mute.id = "drumsmute"; mute.icon = "mute"; mute.on = silent;
        mute.tip = silent ? "The drum triggers are muted: click to hear them again" : "Mute all the drums played live. STOP and the set's volume don't touch them: this does";
        mute.act = [this, silent] { session.drums.muteAll (! silent); };
        PaneTab edit; edit.id = "drumsedit"; edit.icon = "pencil"; edit.label = w >= 150 ? "Edit" : ""; edit.tip = "Which MIDI note plays which drum, its sound, where it goes and how hard";
        edit.act = [this] { front.open (makeDrumsSheet (front)); };
        // the plugin isn't playing: said in the title (Hedron's own sounds play meanwhile)
        const auto tone = drums.pluginTone();
        const juce::String titleText = tone == LiveDrums::Tone::Bad ? "Plugin fails" : tone == LiveDrums::Tone::Waiting ? "Plugin loads" : "Drums";
        auto p = u.pane (x, y, w, h, tone == LiveDrums::Tone::Bad || tone == LiveDrums::Tone::Waiting ? juce::String() : titleText,
                         tone == LiveDrums::Tone::Bad || tone == LiveDrums::Tone::Waiting ? titleText : juce::String(), { mute, edit });
        if (tone == LiveDrums::Tone::Bad) u.region ("drumsplugin", x, y - 6, w / 2, 12).tip = drums.pluginText();
        const auto& all = drums.all();
        int dx = p.x;
        for (int i = 0; i < (int) all.size() && i < kMaxDrums; ++i)
        {
            const int hits = drums.hits (i);
            if (drumSeen[(size_t) i] < 0) drumSeen[(size_t) i] = hits;
            if (hits != drumSeen[(size_t) i]) { drumSeen[(size_t) i] = hits; drumHitAt[(size_t) i] = u.now; }
            const bool lit = drumHitAt[(size_t) i] > 0.0 && u.now - drumHitAt[(size_t) i] < 0.25;
            const auto name = drums.nameOf (i);
            const int nw = textWidth (name);
            if (dx + 10 + nw > p.x + p.w) { u.tx (dx, p.y + 3, "+" + juce::String ((int) all.size() - i), c.dim); break; }
            const bool muted = all[(size_t) i].muted;
            s.block (dx, p.y + 5, 6, 6, muted ? c.faint : lit ? c.hi : c.well, 1);
            s.frame (dx, p.y + 5, 6, 6, lit ? c.hi : c.line, 1);
            u.tx (dx + 10, p.y + 3, name, muted ? c.line : lit ? c.hi : c.ink);
            u.region (id ("drumlamp", i), dx, p.y, 10 + nw, 18).tip = name + (muted ? juce::String (" (muted)") : ": lights up when it's hit");
            dx += 10 + nw + 10;
        }
    }

    //==============================================================================
    // the outputs: the volume of everything, the safety limiter, a meter per output
    void outputsPane (Ui& u, int x, int y, int w, int h, bool small)
    {
        auto& s = u.s; const auto& c = u.c;
        const auto& set = session.set();
        const bool lim = session.engine.limiterOn();
        PaneTab limiter; limiter.id = "limiter"; limiter.label = "Limiter"; limiter.on = lim;
        limiter.tip = lim ? "The safety limiter is on: no output goes over -1 dB. Click to switch it off" : "Switch the safety limiter on: no output goes over -1 dB";
        limiter.act = [this, lim]
        {
            if (! lim || ! session.isPlaying()) { session.engine.setLimiterOn (! lim); return; }
            // the safety net isn't taken away mid-song by a stray click
            front.ask ("Switch the limiter off while the set plays?", "Without it a loud sum can clip the interface: a crack on the PA and in the in-ears.",
                       { Answer { "Keep on", "check", {}, false }, Answer { "Switch off", "close", [this] { session.engine.setLimiterOn (false); }, true } });
        };
        auto p = u.pane (x, y, w, h, "Outputs", {}, { limiter });
        u.tx (p.x, p.y + 3 - (small ? 0 : 3), "All", c.ink);
        {
            SliderOpts o; o.def = 60.0f / 66.0f; o.snap = 60.0f / 66.0f; o.tip = "The whole set's sound on every output (before the limiter): drag, Shift for fine, double-click for 0 dB";
            o.began = [this] (bool first) { if (first) dragFirst = true; };
            const int vy = p.y + (small ? 3 : 0);
            u.slider ("allvol", p.x + 24, vy, p.w - 24 - (small ? 0 : 54), allToSlider (set.outputVolume), [this] (float v)
            {
                const float g = sliderToAll (v);
                session.dragEdit (dragFirst, "Volume (all outputs)", [g] (ShowSet& st) { st.outputVolume = g; });
                dragFirst = false;
            }, o);
            if (! small) u.txr (p.x + p.w, vy, allText (set.outputVolume), c.num);
        }
        if (small) { updateMeters (u); return; }
        s.dots (p.x, p.y + 16, p.w, 1, c.line);
        const int n = shownOutputs (session);
        updateMeters (u);
        int ry = p.y + 21;
        if (n == 0)
        {
            ry += u.wrap (p.x, ry, p.w, "No audio interface is open.", c.bad) + 6;
            if (ry + 18 <= p.y + p.h)
            {
                BtnOpts o; o.icon = "gear"; o.act = [this] { openSetup (front, 0); }; o.tip = "Setup, step 1: pick the audio interface";
                u.btn ("metersetup", p.x, ry, "Set up", o);
            }
            return;
        }
        // one line per output as the outputs are named: a pair has two bars. When they don't all fit, the last line
        // says how many more there are
        std::vector<NamedOutput> lines;
        for (const auto& ch : outputChoices (session.outputNames(), n)) if (! ch.single) lines.push_back (ch);
        const int fit = juce::jmax (1, (p.y + p.h - ry) / 12), lw = juce::jlimit (30, 60, p.w / 3 / 6 * 6), bw = p.w - lw - 36;
        const double now = u.now;
        for (int k = 0; k < (int) lines.size(); ++k)
        {
            if (k + 1 == fit && (int) lines.size() > fit) { u.tx (p.x, ry, "+ " + juce::String ((int) lines.size() - k) + " more", c.dim); break; }
            const auto& ln = lines[(size_t) k];
            const auto label = ln.label.startsWith ("Outputs ") ? ln.label.fromFirstOccurrenceOf ("Outputs ", false, false) : ln.label;
            u.tx (p.x, ry, Ui::fit (label, lw / 6), c.ink);
            const int bars = ln.mono ? 1 : 2;
            float top = 0.0f; bool limiting = false;
            for (int b = 0; b < bars; ++b)
            {
                const int ch = juce::jmin (63, ln.channel + b);
                const float level = levels[(size_t) ch];
                top = juce::jmax (top, level);
                limiting = limiting || limitUntil[(size_t) ch] > now;
                const float db = level > 0.0f ? 20.0f * std::log10 (level) : -100.0f;
                u.meter (p.x + lw, bars == 1 ? ry + 3 : ry + 2 + b * 5, bw, bars == 1 ? 6 : 4, juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f));
            }
            const float topDb = top > 0.0f ? 20.0f * std::log10 (top) : -100.0f;
            if (limiting) u.txr (p.x + p.w, ry, "LIM", c.bad);
            else u.txr (p.x + p.w, ry, topDb < -59.0f ? juce::String ("-inf") : juce::String (juce::roundToInt (topDb)), topDb > -1.0f ? c.bad : c.dim);
            auto& reg = u.region (id ("meter", k), p.x, ry, p.w, 12);
            reg.tip = ln.label + (limiting ? juce::String (": too loud, the limiter is holding it down. Turn the tracks down") : juce::String (": its level"));
            ry += 12;
        }
    }

    void updateMeters (Ui& u)
    {
        // engine.takePeak reads and clears: the old Set tab's meters only read while it is on the screen, and the tube
        // is never on the screen at the same time, so the two never take each other's levels
        const int n = juce::jmin (64, session.engine.numOutputs());
        const double now = u.now, dt = juce::jlimit (0.0, 0.5, now - meterAt);
        meterAt = now;
        const float fall = (float) std::pow (0.82, dt * 30.0);
        for (int i = 0; i < n; ++i)
        {
            const float peak = session.engine.takePeak (i);
            if (session.engine.takeLimiting (i) < 0.985f) limitUntil[(size_t) i] = now + 1.0;
            auto& l = levels[(size_t) i];
            l = juce::jmax (peak, l * fall);
            if (l < 0.0005f) l = 0.0f;
        }
    }
};

std::unique_ptr<Page> makeSetPage (Frontend& f) { return std::make_unique<SetPage> (f); }

}
