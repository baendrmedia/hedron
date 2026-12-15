#include "TubeSheetsSong.h"
#include "TubeSheetsCommon.h"
#include "TubeSet.h"
#include "TubeShow.h"
#include "AudioOverview.h"
#include "SongLevels.h"
#include "FilePick.h"

// The sheets of a song (its settings, its levels, a new song from audio files), of a sample pad and of a device
// track's MIDI changes, as the old Set tab's sheets have them (AppSheets.cpp); and the session's calls that open
// them, taken over while the tube is up.

namespace sl::tube
{

using namespace sl::app;

namespace
{
    /** The song whose region has this number, as it is in the set now (-1: gone). Sheets keep a song by its
        region's number, so they stay with it when songs move. */
    int songOfRegion (const ShowSet& set, int region)
    {
        const auto songs = songsOf (set);
        for (size_t i = 0; i < songs.size(); ++i)
            if (set.markers[(size_t) songs[i].marker].number == region) return (int) i;
        return -1;
    }
    int regionOfSong (const ShowSet& set, int song)
    {
        const auto songs = songsOf (set);
        return juce::isPositiveAndBelow (song, (int) songs.size()) ? set.markers[(size_t) songs[(size_t) song].marker].number : -1;
    }

    /** "120", "92.5" */
    juce::String bpmText (double bpm)
    {
        return std::abs (bpm - std::round (bpm)) < 0.005 ? juce::String (juce::roundToInt (bpm)) : juce::String (bpm, 2).trimCharactersAtEnd ("0");
    }

    /** The count-in's choices: 0 to 4 and 8 bars. */
    constexpr int countInChoices[] = { 0, 1, 2, 3, 4, 8 };
    juce::StringArray countInItems()
    {
        juce::StringArray s;
        for (int b : countInChoices) s.add (b == 0 ? juce::String ("None") : juce::String (b) + (b == 1 ? " bar" : " bars"));
        return s;
    }
    int countInIndex (double bars)
    {
        for (int i = 0; i < 6; ++i) if (std::abs (bars - countInChoices[i]) < 0.02) return i;
        return -1;
    }

    /** Tap: the tempo of the last run of taps (as the old sheets have it). */
    struct Taps
    {
        double tap()
        {
            times.push_back (juce::Time::getMillisecondCounterHiRes() * 0.001);
            if (times.size() > 16) times.erase (times.begin());
            const double bpm = tempoFromTaps (times);
            return bpm > 0.0 && times.size() >= 4 && std::abs (bpm - std::round (bpm)) < 0.4 ? std::round (bpm) : std::round (bpm * 10.0) / 10.0;
        }
        std::vector<double> times;
    };

    /** A time signature from two boxes, or why not. */
    bool signatureOk (int n, int d) { return n >= 1 && n <= 32 && (d == 1 || d == 2 || d == 4 || d == 8 || d == 16); }
}

//==============================================================================
// common to the sheets (TubeSheetsCommon.h)

int action (Ui& u, const std::string& bid, int x, int y, const juce::String& label, const char* icon, std::function<void()> act, const juce::String& tip, bool off, bool danger)
{
    BtnOpts o; o.icon = icon; o.tip = tip;
    if (off) o.text = u.c.line;
    else { o.act = std::move (act); if (danger) o.text = u.c.bad; }
    return u.btn (bid, x, y, label, o);
}

juce::StringArray wrapped (const juce::String& text, int chars)
{
    juce::StringArray out;
    chars = juce::jmax (8, chars);
    for (const auto& para : juce::StringArray::fromLines (text))
    {
        juce::String ln;
        for (const auto& word : juce::StringArray::fromTokens (para, " ", ""))
        {
            if (ln.isNotEmpty() && ln.length() + 1 + word.length() > chars) { out.add (ln); ln = "  " + word; }
            else ln = ln.isEmpty() ? word : ln + " " + word;
        }
        out.add (ln);
    }
    while (! out.isEmpty() && out[out.size() - 1].isEmpty()) out.remove (out.size() - 1);
    return out;
}

void sayLine (Ui& u, int x, int y, int w, const juce::String& text, Px col, const std::string& rid)
{
    if (text.isEmpty()) return;
    u.tx (x, y, Ui::fit (text, w / 6), col);
    u.region (rid, x, y, w, 12).tip = text;
}

//==============================================================================
namespace
{
    /** Another sheet in front of one that comes back when it is closed. */
    struct ThenBack final : Sheet
    {
        Frontend& front;
        std::unique_ptr<Sheet> inner;
        std::function<std::unique_ptr<Sheet>()> back;
        ThenBack (Frontend& f, std::unique_ptr<Sheet> s, std::function<std::unique_ptr<Sheet>()> b) : front (f), inner (std::move (s)), back (std::move (b))
        {
            title = inner->title; width = inner->width; height = inner->height; closable = inner->closable;
        }
        void draw (Ui& u, int x, int y, int w, int h) override { inner->draw (u, x, y, w, h); title = inner->title; }
        bool keyPressed (const juce::KeyPress& k) override { return inner->keyPressed (k); }
        void closed() override
        {
            inner->closed();
            // closed by its own Close (not because another sheet came up in its place): the one before is back
            if (back && front.sheetTitle() == title) front.open (back());
        }
    };
}

std::unique_ptr<Sheet> thenBack (Frontend& f, std::unique_ptr<Sheet> inner, std::function<std::unique_ptr<Sheet>()> back)
{
    return std::make_unique<ThenBack> (f, std::move (inner), std::move (back));
}

//==============================================================================
namespace
{
    /** A sample pad: a sound to fire by hand. */
    struct SamplePadSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        const int pad;
        bool learningKey = false, learningNote = false, first = false;
        std::unique_ptr<juce::FileChooser> chooser;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);

        SamplePadSheet (Frontend& f, int p) : front (f), session ((*f.app)), pad (p)
        {
            title = "Sample pad " + juce::String (p + 1);
            width = 504; height = 12 + 3 + 24 + 6 + 6 * 21 + 12 + 6 + 18 + 6;
        }

        const SamplePad* get() const
        {
            const auto& pads = session.set().samplePads;
            return juce::isPositiveAndBelow (pad, (int) pads.size()) ? &pads[(size_t) pad] : nullptr;
        }

        void change (const juce::String& what, const std::function<void (SamplePad&)>& fn)
        {
            session.edit (what, [&] (ShowSet& set)
            {
                if ((int) set.samplePads.size() <= pad) set.samplePads.resize ((size_t) pad + 1);
                fn (set.samplePads[(size_t) pad]);
            });
        }

        void choose()
        {
            const auto start = session.set().file != juce::File() ? session.set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
            std::weak_ptr<bool> was = alive;
            pickFiles (chooser, "The pad's sound", start, AppSession::audioWildcard(), juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                       [this, was] (const juce::Array<juce::File>& picked)
            {
                if (was.expired()) return;
                const auto f = picked.getFirst();
                if (! f.existsAsFile()) return;
                // (into the set's Media folder first)
                session.copyIntoSet ({ f }, [this, was] (const juce::Array<juce::File>& placed)
                {
                    if (was.expired() || placed.isEmpty()) return;
                    const auto f = placed[0];
                    // (a new pad gets the key with its number, if no pad has it: the pad then shows how to fire it)
                    const int numberKey = '1' + pad;
                    bool taken = pad > 8;
                    for (const auto& other : session.set().samplePads) taken = taken || other.key == numberKey;
                    change ("Pad sound", [&] (SamplePad& p)
                    {
                        if (p.file.isEmpty() && p.key == 0 && p.midiNote < 0 && ! taken) p.key = numberKey;
                        p.file = storedPath (session.set(), f);
                        if (p.name.isEmpty()) p.name = f.getFileNameWithoutExtension();
                    });
                });
            });
        }

        /** Notes from: the MIDI inputs the pads listen to (all pads), ticked. */
        void inputsMenu (Ui& u, int x, int y, int w)
        {
            const auto connected = session.engine.midiInputs();
            const auto chosen = session.engine.padInputs();
            juce::StringArray rows = connected;
            for (const auto& c : chosen) if (matchMidiDevice (connected, c) < 0) rows.add (c);   // chosen, not plugged in now
            std::vector<MenuItem> m;
            for (int i = 0; i < rows.size(); ++i)
            {
                const bool there = i < connected.size();
                bool ticked = false;
                for (const auto& c : chosen) ticked = ticked || (there ? matchMidiDevice (connected, c) == i : c == rows[i]);
                MenuItem it; it.label = rows[i] + (there ? "" : "  (not connected)"); it.on = ticked;
                it.tip = ticked ? "The pads stop listening to " + rows[i] : "The pads listen to " + rows[i] + " too";
                it.act = [this, name = rows[i], connected, chosen]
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
                };
                m.push_back (it);
            }
            if (rows.isEmpty()) { MenuItem it; it.label = "(no MIDI input is connected)"; it.off = true; m.push_back (it); }
            m.push_back ({});
            MenuItem none; none.label = "None (pads by click and key only)"; none.on = chosen.isEmpty(); none.tip = "No MIDI input fires the pads";
            none.act = [this] { session.engine.setPadInputs ({}); };
            m.push_back (none);
            u.menu (std::move (m), x, y + 18, w, 18);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            // Learn: the note played next, and the input it came from becomes one the pads listen to
            if (learningNote)
            {
                juce::String from;
                if (const int note = session.engine.takeLastNoteIn (&from); note >= 0)
                {
                    change ("Pad note", [note] (SamplePad& p) { p.midiNote = note; });
                    auto inputs = session.engine.padInputs();
                    bool listening = false;
                    for (const auto& n : inputs)
                        if (const int at = matchMidiDevice (session.engine.midiInputs(), n); at >= 0) listening = listening || session.engine.midiInputs()[at] == from;
                    if (! listening && from.isNotEmpty()) { inputs.add (from); session.engine.setPadInputs (inputs); }
                    learningNote = false;
                }
            }
            SamplePad p;
            if (const auto* existing = get()) p = *existing;
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, "A sound to fire by hand: a speech, a bell, an intro. It plays where the samples go in the place you're in.", c.ink) + 6;
            const int L = 72, fx = x + 6 + L, fw = w - 12 - L;
            auto label = [&] (const juce::String& t) { u.tx (x + 6, ry + 3, t, c.dim); };

            label ("Name");
            {
                FieldOpts o; o.hint = "e.g. Church bell"; o.tip = "The pad's name (Return keeps it)";
                o.commit = [this] (const juce::String& t) { const auto n = t.trim(); change ("Name the pad", [n] (SamplePad& sp) { sp.name = n; }); };
                u.field ("sp_name", fx, ry, fw, p.name, o);
            }
            ry += 21;
            label ("Sound");
            {
                int rx = x + w - 6;
                rx -= Ui::btnW ("Listen");
                action (u, "sp_listen", rx, ry, "Listen", "play", [this] { if (const auto* sp = get(); sp != nullptr && sp->file.isNotEmpty()) session.previewFile (session.set().resolve (sp->file), Role::Samples); },
                        "Plays the sound where the samples go", p.file.isEmpty());
                rx -= 6 + Ui::btnW ("Choose");
                action (u, "sp_choose", rx, ry, "Choose", "open", [this] { choose(); }, "Pick the sound file (or drop one on the pad)");
                const bool missing = p.file.isNotEmpty() && ! session.set().resolve (p.file).existsAsFile();
                // its file's name (the whole path in its tip)
                const auto text = p.file.isEmpty() ? juce::String ("None yet: Choose, or drop a file on the pad")
                                                   : session.set().resolve (p.file).getFileName() + (missing ? "  (missing)" : "");
                const int tw = rx - 6 - fx - 3;
                u.tx (fx + 3, ry + 3, Ui::fit (text, tw / 6), p.file.isEmpty() ? c.dim : missing ? c.bad : c.hi);
                u.region ("sp_file", fx + 3, ry + 3, tw, 12).tip = p.file.isEmpty() ? text : session.set().resolve (p.file).getFullPathName() + (missing ? " is missing" : "");
            }
            ry += 21;
            label ("Volume");
            {
                const int hw = Ui::btnW ("Hold to play");
                SliderOpts o; o.def = 0.5f; o.snap = 0.5f; o.tip = "The pad's volume: drag, Shift for fine, double-click for 0 dB";
                o.began = [this] (bool f) { if (f) first = true; };
                const int sw = fw - hw - 6 - 54;
                u.slider ("sp_vol", fx, ry + 3, sw, p.gain / 2.0f, [this] (float v)
                {
                    const float g = v * 2.0f;
                    session.dragEdit (first, "Pad volume", [this, g] (ShowSet& set)
                    {
                        if ((int) set.samplePads.size() <= pad) set.samplePads.resize ((size_t) pad + 1);
                        set.samplePads[(size_t) pad].gain = g;
                    });
                    first = false;
                }, o);
                u.txr (fx + sw + 48, ry + 3, gainText (p.gain), c.num);
                lamp (u, "sp_hold", x + w - 6 - hw, ry, "Hold to play", p.hold, [this, on = p.hold] { change ("Pad hold", [on] (SamplePad& sp) { sp.hold = ! on; }); },
                      "On: it plays only while you hold the pad, key or note. Off: it plays to its end; pressing again stops it");
            }
            ry += 21;
            auto learnRow = [&] (const char* what, const std::string& learnId, const std::string& clearId, bool learning, const juce::String& now, bool has,
                                 std::function<void()> learn, std::function<void()> clear, const juce::String& learnTip)
            {
                label (what);
                int rx = x + w - 6;
                rx -= Ui::btnW ("Remove");
                action (u, clearId, rx, ry, "Remove", "close", std::move (clear), juce::String ("No ") + juce::String (what).toLowerCase() + " for this pad", ! has);
                rx -= 6 + Ui::btnW ("Learn");
                lamp (u, learnId, rx, ry, "Learn", learning, std::move (learn), learnTip);
                u.tx (fx + 3, ry + 3, Ui::fit (now, (rx - 6 - fx - 3) / 6), learning ? c.hot : has ? c.hi : c.dim);
                ry += 21;
            };
            learnRow ("Key", "sp_key", "sp_keyoff", learningKey,
                      learningKey ? juce::String ("Press the key now... (Esc: leave it)") : p.key != 0 ? juce::KeyPress (p.key).getTextDescription().toUpperCase() : juce::String ("None"),
                      p.key != 0, [this] { learningKey = ! learningKey; learningNote = false; },
                      [this] { change ("Pad key", [] (SamplePad& sp) { sp.key = 0; }); }, "The computer's key that fires the pad: Learn, then press it");
            learnRow ("MIDI note", "sp_note", "sp_noteoff", learningNote,
                      learningNote ? juce::String ("Play the note now...") : p.midiNote >= 0 ? juce::MidiMessage::getMidiNoteName (p.midiNote, true, true, 3) + " (" + juce::String (p.midiNote) + ")" : juce::String ("None"),
                      p.midiNote >= 0, [this] { learningNote = ! learningNote; learningKey = false; session.engine.takeLastNoteIn(); },
                      [this] { change ("Pad note", [] (SamplePad& sp) { sp.midiNote = -1; }); }, "The note from a MIDI pad or keyboard that fires the pad: Learn, then play it");
            label ("Notes from");
            {
                const auto inputs = session.engine.padInputs();
                juce::StringArray shown;
                bool allThere = true;
                for (const auto& n : inputs)
                {
                    const int at = matchMidiDevice (session.engine.midiInputs(), n);
                    allThere = allThere && at >= 0;
                    shown.add (at >= 0 ? session.engine.midiInputs()[at] : n + " (not connected)");
                }
                const bool bad = ! allThere || (shown.isEmpty() && p.midiNote >= 0);
                pickBox (u, "sp_from", fx, ry, fw, shown.isEmpty() ? juce::String ("No MIDI input: pick one") : shown.joinIntoString (", "), bad ? c.bad : c.ink,
                         [this, &u, fx, ry, fw] { inputsMenu (u, fx, ry, fw); },
                         "Which MIDI inputs fire the sample pads (all pads, on this computer). Only the ones ticked here do: a Helix or a keyboard that happens to send the same note can't set a pad off");
            }
            action (u, "sp_clear", x + w - 6 - Ui::btnW ("Clear"), y + h - 18, "Clear", "trash", [this]
            {
                change ("Clear the pad", [] (SamplePad& sp) { sp = SamplePad {}; });
                front.closeSheet();
            }, "Clear the pad: its sound, name, key and note go (Undo brings them back)", p.file.isEmpty() && p.name.isEmpty() && p.key == 0 && p.midiNote < 0, true);
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (learningKey && ! k.isKeyCode (juce::KeyPress::escapeKey))
            {
                const int code = k.getKeyCode();
                // not the keys Hedron uses itself
                if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey
                    || code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey || (code >= juce::KeyPress::F1Key && code <= juce::KeyPress::F12Key))
                    return true;
                change ("Pad key", [code] (SamplePad& sp) { sp.key = code; });
                learningKey = false;
                return true;
            }
            if (k.isKeyCode (juce::KeyPress::escapeKey) && (learningKey || learningNote)) { learningKey = learningNote = false; return true; }
            return false;
        }
    };

    //==============================================================================
    /** What a device track sends in a song: program changes, control changes and notes at bar and beat. */
    struct MidiChangesSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        const int track;
        int song, selected = -1, kind = kWhatProgram, shownKind = 0;
        HelixModel model = HelixModel::None;
        bool modelSeen = false;
        juce::String bar { "1" }, beat { "1" }, number { "0" }, value { "0" }, status;

        MidiChangesSheet (Frontend& f, int t, int s) : front (f), session ((*f.app)), track (t), song (s)
        {
            title = "MIDI changes";
            width = 660; height = 440;
        }

        const SetTrack* get() const { const auto& t = session.set().tracks; return juce::isPositiveAndBelow (track, (int) t.size()) ? &t[(size_t) track] : nullptr; }
        void editTrack (const juce::String& what, std::function<void (SetTrack&)> fn)
        {
            session.edit (what, [&] (ShowSet& set) { if (juce::isPositiveAndBelow (track, (int) set.tracks.size())) fn (set.tracks[(size_t) track]); });
        }

        MidiChange fromFields (const std::vector<SongInfo>& songs) const
        {
            auto c = midiChangeFromFields (kind, number, value, model);
            if (juce::isPositiveAndBelow (song, (int) songs.size()))
                c.time = barBeatToTime (session.set().tempo, songs[(size_t) song].start, juce::jmax (1, bar.getIntValue()), juce::jmax (1.0, beat.getDoubleValue()));
            return c;
        }

        void pick (const MidiChange& c, const SongInfo& sg)
        {
            int b = 1; double bt = 1.0;
            timeToBarBeat (session.set().tempo, sg.start, c.time, b, bt);
            bar = juce::String (b);
            beat = std::abs (bt - std::round (bt)) < 0.005 ? juce::String (juce::roundToInt (bt)) : juce::String (bt, 2);
            // in the Helix's words when it has some for this change, else as plain numbers
            int what = kWhatProgram;
            juce::String numberText, valueText;
            midiChangeToFields (c, model, what, numberText, valueText);
            kind = shownKind = what;
            number = numberText;
            value = juce::String (c.value);
        }

        void addFromFields (bool replacing, const std::vector<SongInfo>& songs, const std::vector<MidiChange>& changes)
        {
            if (! juce::isPositiveAndBelow (song, (int) songs.size())) return;
            const auto c = fromFields (songs);
            const auto s = songs[(size_t) song];
            if (c.time >= s.end)
            {
                int endBar = 1; double endBeat = 1.0;
                timeToBarBeat (session.set().tempo, s.start, s.end, endBar, endBeat);
                status = "The song ends at bar " + juce::String (endBar) + ".";
                return;
            }
            const bool had = replacing && juce::isPositiveAndBelow (selected, (int) changes.size());
            const auto old = had ? changes[(size_t) selected] : MidiChange {};
            editTrack (had ? "Change MIDI change" : "Add MIDI change", [&] (SetTrack& t)
            {
                if (had) removeMidiChange (t, old);
                addMidiChange (t, s, c);
            });
            // the new line is the selected one
            selected = -1;
            if (const auto* t = get())
            {
                const auto now = midiChanges (*t, s);
                for (size_t i = 0; i < now.size(); ++i)
                    if (now[i].kind == c.kind && now[i].number == c.number && std::abs (now[i].time - c.time) < 1.0e-6) selected = (int) i;
            }
            status.clear();
        }

        void send (const MidiChange& c)
        {
            const auto* t = get();
            if (t == nullptr) return;
            if (t->midiDevice.isEmpty()) { status = "Pick the device under Sends to first."; return; }
            status = sendMidiChangeNow (*t, c, model, [this] (const juce::String& device, const std::vector<juce::MidiMessage>& m) { return session.engine.sendNow (device, m); });
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            const auto* t = get();
            if (t == nullptr) { front.closeSheet(); return; }
            title = "MIDI changes: " + t->name;
            const auto& set = session.set();
            const auto songs = songsOf (set);
            song = juce::jlimit (0, juce::jmax (0, (int) songs.size() - 1), song);
            // a Helix or HX gets its own words (Preset, Snapshot, Footswitch) in front of the plain ones
            const auto was = model;
            model = helixModel (t->name, t->midiDevice);
            if (! modelSeen || (model == HelixModel::None) != (was == HelixModel::None))
            {
                if (! (kind >= kWhatProgram && kind <= kWhatNote && modelSeen)) kind = model != HelixModel::None ? kWhatPreset : kWhatProgram;
                if (model == HelixModel::None && kind >= kWhatPreset) kind = kWhatProgram;
                if (! modelSeen && kind == kWhatPreset && helixPresetName (0, model).isNotEmpty()) number = helixPresetName (0, model);
                shownKind = kind;
                modelSeen = true;
            }
            const auto changes = songs.empty() ? std::vector<MidiChange> {} : midiChanges (*t, songs[(size_t) song]);
            if (selected >= (int) changes.size()) selected = -1;

            const int lw = 60;
            int ry = y + 3;
            // the song, the device, the channel, the timing
            {
                const int half = (w - 12 - 6) / 2, cw = half - lw;
                juce::StringArray items;
                for (size_t i = 0; i < songs.size(); ++i) items.add (two ((int) i + 1) + "  " + songs[i].name);
                u.tx (x + 6, ry + 3, "Song", c.dim);
                u.choice ("mc_song", x + 6 + lw, ry, cw, items, song, [this] (int i) { song = i; selected = -1; }, "Which song's changes are shown", songs.empty());
                const auto outs = session.engine.midiOutputs();
                juce::StringArray devs { "(none)" };
                devs.addArray (outs);
                int cur = 0;
                if (t->midiDevice.isNotEmpty())
                {
                    if (const int at = matchMidiDevice (outs, t->midiDevice); at >= 0) cur = at + 1;
                    else { devs.add (t->midiDevice + "  (not connected)"); cur = devs.size() - 1; }
                }
                const int dx = x + 6 + half + 6;
                u.tx (dx, ry + 3, "Sends to", c.dim);
                u.choice ("mc_device", dx + lw, ry, cw, devs, cur, [this, outs] (int i)
                {
                    if (i > outs.size()) return;   // the one that isn't connected: as it is
                    const auto n = i == 0 ? juce::String() : outs[i - 1];
                    editTrack ("MIDI device", [n] (SetTrack& tr) { tr.midiDevice = n; });
                }, "The MIDI device this track's changes go to (a Helix, an amp, an effect board)");
                ry += 21;
                juce::StringArray chans { "As recorded" };
                for (int ch = 1; ch <= 16; ++ch) chans.add ("Channel " + juce::String (ch));
                u.tx (x + 6, ry + 3, "Channel", c.dim);
                u.choice ("mc_channel", x + 6 + lw, ry, cw, chans, juce::jlimit (0, 16, t->midiChannel), [this] (int i) { editTrack ("MIDI channel", [i] (SetTrack& tr) { tr.midiChannel = i; }); },
                          "As recorded: channel 1, or what the REAPER item had. A number: everything goes out on that channel");
                const int earlyMs = juce::roundToInt (-1000.0 * t->playOffset);
                const auto steps = midiTimingSteps (earlyMs);
                juce::StringArray times;
                int at = 0;
                for (size_t i = 0; i < steps.size(); ++i) { times.add (midiTimingText (steps[i])); if (steps[i] == earlyMs) at = (int) i; }
                u.tx (dx, ry + 3, "Timing", c.dim);
                u.choice ("mc_timing", dx + lw, ry, cw, times, at, [this, steps] (int i)
                {
                    const int ms = steps[(size_t) i];
                    editTrack ("MIDI timing", [ms] (SetTrack& tr) { tr.playOffset = -0.001 * ms; });
                }, "Sends this track's changes earlier (or later) than they're written, so the device has switched when the bar comes. A Helix needs about 67 ms early");
                ry += 21;
                // MIDI clock to the device: the set's tempo, all the time
                BtnOpts ck; ck.on = t->sendClock; ck.icon = "clock";
                ck.act = [this, on = t->sendClock] { editTrack (on ? "MIDI clock off" : "MIDI clock on", [on] (SetTrack& tr) { tr.sendClock = ! on; }); };
                ck.tip = "Sends MIDI clock to the device: the set's tempo where it is, playing or stopped, so a Helix's delays and modulation follow the song. "
                         "On the Helix: Global Settings > MIDI/Tempo, receive MIDI clock on";
                u.tx (x + 6, ry + 3, "Clock", c.dim);
                u.btn ("mc_clock", x + 6 + lw, ry, t->sendClock ? "Sends MIDI clock" : "No MIDI clock", ck);
                ry += 24;
            }

            // the bottom, from below: the status, the buttons, the hint, the boxes and their captions
            const int statusY = y + h - 12, buttonsY = statusY - 6 - 18, hintY = buttonsY - 6 - 12, boxY = hintY - 3 - 18, capY = boxY - 12;
            // the list
            const int listY = ry + 12, listH = capY - 6 - listY;
            u.tx (x + 6, ry, "Bar", c.dim);
            u.tx (x + 6 + 84, ry, "What it sends", c.dim);
            s.hline (x + 6, ry + 13, w - 12, c.line);
            if (changes.empty()) u.tx (x + 6, listY + 3, songs.empty() ? juce::String ("The set has no songs yet.") : juce::String ("No changes in this song yet: Add makes one."), c.dim);
            const auto sg = songs.empty() ? SongInfo {} : songs[(size_t) song];
            u.list ("mc_list", x + 6, listY + 3, w - 12, listH - 3, (int) changes.size(), 12, [&] (int i, int rx, int rowY, int rw)
            {
                const auto& ch = changes[(size_t) i];
                const auto rid = id ("mc_row", i);
                const bool on = i == selected, over = u.hot (rid);
                if (on) s.block (rx, rowY, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (rx, rowY, rw, 12, c.faint, 1);
                int b = 1; double bt = 1.0;
                timeToBarBeat (set.tempo, sg.start, ch.time, b, bt);
                const auto where = juce::String (b) + "." + (std::abs (bt - std::round (bt)) < 0.005 ? juce::String (juce::roundToInt (bt)) : juce::String (bt, 2));
                u.txr (rx + 48, rowY, where, on ? c.on : c.num);
                u.tx (rx + 84, rowY, Ui::fit (midiChangeText (ch, model), (rw - 87) / 6), on ? c.on : c.ink);
                auto& r = u.region (rid, rx, rowY, rw, 12);
                r.on = on; r.tip = barBeatText (set.tempo, sg.start, ch.time) + ": " + midiChangeText (ch, model) + ". Click: into the boxes; double-click: send it now";
                r.click = [this, i, ch, sg] { selected = i; pick (ch, sg); };
                r.dbl = [this, ch] { send (ch); };
            }, selected);

            // the boxes: bar, beat, what, the number, the value
            if (kind != shownKind)
            {
                // the number box means something else now: start it where that kind starts
                if (kind >= kWhatPreset || shownKind >= kWhatPreset) number = kind == kWhatPreset && helixPresetName (0, model).isNotEmpty() ? helixPresetName (0, model) : kind >= kWhatSnapshot ? "1" : "0";
                shownKind = kind;
            }
            int bx = x + 6;
            auto box = [&] (const std::string& bid, const juce::String& caption, int bw, juce::String& text, bool numeric, const juce::String& tip, bool off = false)
            {
                u.tx (bx, capY, Ui::fit (caption, bw / 6), off ? c.line : c.dim);
                FieldOpts o; o.numeric = numeric; o.maxChars = 6; o.tip = tip; o.off = off;
                o.commit = [&text, numeric] (const juce::String& v) { text = numeric ? v.retainCharacters ("0123456789.") : v.retainCharacters ("0123456789abcdABCD"); };
                u.field (bid, bx, boxY, bw, text, o);
                bx += bw + 6;
            };
            box ("mc_bar", "Bar", 42, bar, true, "The bar (counted in the song, the count-in included)");
            box ("mc_beat", "Beat", 42, beat, true, "The beat in the bar (1.5: between 1 and 2)");
            {
                juce::StringArray kinds;
                std::vector<int> ids;
                if (model != HelixModel::None) { kinds.addArray ({ "Preset", "Snapshot", "Footswitch" }); ids.insert (ids.end(), { kWhatPreset, kWhatSnapshot, kWhatFootswitch }); }
                kinds.addArray ({ "Program change", "Control change", "Note" }); ids.insert (ids.end(), { kWhatProgram, kWhatControl, kWhatNote });
                int cur = 0;
                for (size_t i = 0; i < ids.size(); ++i) if (ids[i] == kind) cur = (int) i;
                u.tx (bx, capY, "What", c.dim);
                u.choice ("mc_kind", bx, boxY, 120, kinds, cur, [this, ids] (int i) { kind = ids[(size_t) i]; },
                          model != HelixModel::None ? "Preset picks one of the Helix's presets, Snapshot a snapshot of the one that's on, Footswitch presses a switch; or plain numbers"
                                                    : "A program change picks a preset or a sound (program 0 is the first), a control change switches something, a note plays");
                bx += 126;
            }
            const bool plain = kind < kWhatPreset;
            const int vw = plain ? 60 : 0, nw = x + w - 6 - bx - (plain ? vw + 6 : 0);
            box ("mc_number", midiNumberCaption (kind, model), nw, number, false, "What it sends: the preset, the program, the controller, the note (what each does is in the device's manual)");
            if (plain) box ("mc_value", kind == kWhatNote ? "Velocity" : "Value", vw, value, true, kind == kWhatNote ? "How hard the note is played" : "The control's value", kind == kWhatProgram);
            const auto now = fromFields (songs);
            sayLine (u, x + 6, hintY, w - 12, midiChangeHint (kind, now, model), c.ink, "mc_hint");

            // Delete apart at the left; Add and Change; Send at the right
            const bool sel = juce::isPositiveAndBelow (selected, (int) changes.size());
            int ax = x + 6;
            ax += action (u, "mc_delete", ax, buttonsY, "Delete", "trash", [this, changes]
            {
                if (! juce::isPositiveAndBelow (selected, (int) changes.size())) return;
                const auto ch = changes[(size_t) selected];
                editTrack ("Delete MIDI change", [ch] (SetTrack& tr) { removeMidiChange (tr, ch); });
                selected = -1;
            }, "Delete the selected change", ! sel, true) + 18;
            ax += action (u, "mc_add", ax, buttonsY, "Add", "plus", [this, songs, changes] { addFromFields (false, songs, changes); }, "Add what's in the boxes as a new change", songs.empty()) + 6;
            action (u, "mc_change", ax, buttonsY, "Change", "pencil", [this, songs, changes] { addFromFields (true, songs, changes); }, "Change the selected line to what's in the boxes", ! sel);
            action (u, "mc_send", x + w - 6 - Ui::btnW ("Send"), buttonsY, "Send", "right", [this, now] { send (now); }, "Send what's in the boxes to the device right now, to see it react");
            sayLine (u, x + 6, statusY, w - 12, status, status.startsWith ("Sent") ? c.ok : c.warn, "mc_status");
        }
    };

    //==============================================================================
    /** A new song from audio files, or more files for a song: what each file is (Hedron's guess to confirm), and for
        a new song its name, tempo, time signature and count-in. */
    struct NewSongSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        AppSession::SongRequest request;
        const bool adding;
        double lastBpm = 0.0, skip = 0.0;
        int lastNum = 4, lastDen = 4, countIn = 2;
        bool measured = false, keepSilence = false, starter = true, statusBad = false;
        juce::String name, tempo { "120" }, num { "4" }, den { "4" }, status;
        Taps taps;

        NewSongSheet (Frontend& f, const AppSession::SongRequest& r) : front (f), session ((*f.app)), request (r), adding (r.toSong >= 0)
        {
            const auto songs = songsOf (session.set());
            title = adding ? "More files for the song" : "New song";
            if (adding && juce::isPositiveAndBelow (request.toSong, (int) songs.size())) title = "More files for " + songs[(size_t) request.toSong].name;
            width = 660;
            height = 12 + 3 + 24 + 6 + 15 + juce::jlimit (2, 8, (int) request.files.size()) * 21 + (adding ? 6 + 18 : 6 + 21 + 3 * 21 + 6 + 12 + 6 + 18) + 6;
            name = request.name;
            // the tempo to start from: the last song's (most sets stay near one tempo), 120 for the first song
            if (! songs.empty())
            {
                const auto last = songTempo (session.set(), (int) songs.size() - 1);
                lastBpm = last.bpm; lastNum = last.num; lastDen = last.den;
                tempo = bpmText (last.bpm); num = juce::String (last.num); den = juce::String (last.den);
            }
            say (songs.empty() ? juce::String ("Is 120 right? Type the song's tempo, or tap it.")
                               : "The last song's tempo, " + bpmText (lastBpm) + " BPM: is it this song's too? Type it, or tap it.");
        }

        void say (const juce::String& t, bool bad = false) { status = t; statusBad = bad; }

        void measureClick (bool asked)
        {
            for (const auto& f : request.files)
            {
                if (f.role != Role::Click) continue;
                if (const double bpm = session.clickTempo (f.file); bpm > 0.0) { tempo = bpmText (bpm); say (bpmText (bpm) + " BPM (from \"" + f.file.getFileName() + "\")"); return; }
                if (asked) say ("Hedron found no steady click in \"" + f.file.getFileName() + "\": type the tempo, or tap it.");
                return;
            }
            if (asked) say ("None of the files is called Click (under What is it?).");
        }

        void commit()
        {
            if (adding)
            {
                const int sg = request.toSong;
                const auto files = request.files;
                session.addFilesToSongCopied (sg, files);   // (into the set's Media folder first)
                front.closeSheet();
                return;
            }
            NewSong how;
            how.bpm = tempo.getDoubleValue();
            how.num = num.getIntValue();
            how.den = den.getIntValue();
            if (how.bpm < 20.0 || how.bpm > 400.0) { say ("The tempo is between 20 and 400 BPM.", true); return; }
            if (! signatureOk (how.num, how.den)) { say ("A time signature like 4 / 4, 3 / 4 or 6 / 8.", true); return; }
            how.countInBars = countInChoices[juce::jlimit (0, 5, countIn)];
            for (auto& f : request.files)
            {
                f.roleGiven = true;   // what the boxes say is what the user saw
                f.skip = keepSilence ? 0.0 : skip;
            }
            session.addNewSong (name.trim(), request.files, how, starter);
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            if (! adding && ! measured)
            {
                // a click track among the files says the tempo by itself, and silence at the files' start is left out
                measured = true;
                measureClick (false);
                std::vector<double> silence;
                for (const auto& f : request.files) silence.push_back (leadingSilence (f.file));
                skip = commonSkip (silence);
            }
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, adding ? "What is each file? Its role decides which track it goes on and where it plays. They start where the song's sound starts."
                                                    : "What is each file? Its role decides where it plays: the click and the cues in the in-ears, the rest on the PA. "
                                                      "Then the song's name and its tempo: the metronome, the spoken count-in and the bars follow it.", c.ink) + 6;
            const int roleX = x + 6 + juce::jmin (348, (w - 12) * 55 / 100), roleW = 132;
            u.tx (x + 6, ry, "Its files", c.dim);
            u.tx (roleX, ry, "What is it?", c.dim);
            s.hline (x + 6, ry + 13, w - 12, c.line);
            ry += 15;
            // from below: Add, the status, the form
            const int addY = y + h - 18, statusY = addY - 6 - 12;
            const int formH = adding ? 0 : (skip > 0.0 ? 21 : 0) + 3 * 21 + 6;   // the silence line only when there is some
            const int listH = (adding ? addY - 6 : statusY - 6 - formH) - ry;
            u.list ("ns_files", x + 6, ry, w - 12, listH, (int) request.files.size(), 21, [&] (int i, int rx, int rowY, int rw)
            {
                auto& f = request.files[(size_t) i];
                const int nameW = roleX - rx - 60;
                u.tx (rx, rowY + 3, Ui::fit (f.file.getFileName(), nameW / 6), c.hi);
                u.region (id ("ns_file", i), rx, rowY, nameW, 18).tip = f.file.getFullPathName();
                u.txr (roleX - 12, rowY + 3, timeText (f.length), c.num);
                juce::StringArray roles;
                int cur = 0;
                for (int k = 0; k < kRoles; ++k) { roles.add (roleName (kRolesListed[k])); if (kRolesListed[k] == f.role) cur = k; }
                u.choice (id ("ns_role", i), roleX, rowY, roleW, roles, cur, [this, i] (int k)
                {
                    auto& file = request.files[(size_t) i];
                    file.role = kRolesListed[k];
                    file.roleGiven = true;
                    if ((size_t) i < request.unsure.size()) request.unsure[(size_t) i] = false;
                }, "What is " + f.file.getFileName() + "? Its role decides where it plays");
                if ((size_t) i < request.unsure.size() && request.unsure[(size_t) i])
                    sayLine (u, roleX + roleW + 6, rowY + 3, rx + rw - roleX - roleW - 6, "A guess: is it right?", c.warn, id ("ns_unsure", i));
                s.dots (rx, rowY + 19, rw, 1, c.faint);
            });

            if (! adding)
            {
                int fy = statusY - 6 - formH;
                const int L = 66, fx = x + 6 + L;
                auto label = [&] (const juce::String& t) { u.tx (x + 6, fy + 3, t, c.dim); };
                // the silence at the files' start: the song starts at its first sound, or keeps it
                {
                    if (skip > 0.0)
                    {
                        const auto secs = juce::String (skip, 1) + " s";
                        const auto what = request.files.size() == 1 ? request.files[0].file.getFileName() + " starts with " + secs + " of silence"
                                                                    : "The files start with " + secs + " of silence";
                        const int kw = Ui::btnW ("Keep the silence");
                        lamp (u, "ns_keep", x + w - 6 - kw, fy, "Keep the silence", keepSilence, [this] { keepSilence = ! keepSilence; },
                              "Keep the files as they are: the count-in then leads up to the silence, and the music comes later");
                        sayLine (u, x + 6, fy + 3, w - 12 - kw - 6, keepSilence ? what + ": kept, the music comes " + secs + " after the count-in." : what + ": the song starts at its first sound.",
                             keepSilence ? c.warn : c.dim, "ns_silence");
                        fy += 21;
                    }
                }
                label ("Name");
                {
                    FieldOpts o; o.hint = "The song's name"; o.tip = "The song's name: the spoken cue says it";
                    o.commit = [this] (const juce::String& t) { name = t; };
                    u.field ("ns_name", fx, fy, 216, name, o);
                    u.tx (fx + 222, fy + 3, Ui::fit ("the spoken cue says this name", (x + w - 6 - fx - 222) / 6), c.dim);
                }
                fy += 21;
                label ("Tempo");
                {
                    FieldOpts o; o.numeric = true; o.maxChars = 6; o.tip = "The song's tempo in BPM (20 to 400)";
                    o.commit = [this] (const juce::String& t) { tempo = t; };
                    u.field ("ns_tempo", fx, fy, 48, tempo, o);
                    int bx = fx + 54;
                    bx += u.tx (bx, fy + 3, "BPM", c.dim) + 6;
                    BtnOpts tap; tap.icon = "clock"; tap.tip = "Tap along with the song, four times or more: Hedron writes the tempo into the box";
                    tap.down = [this]
                    {
                        if (const double bpm = taps.tap(); bpm > 0.0) { tempo = bpmText (bpm); say ("Tapped: " + bpmText (bpm) + " BPM. Keep tapping to make it steadier."); }
                        else say ("Tap again, on the beat...");
                    };
                    bx += u.btn ("ns_tap", bx, fy, "Tap", tap) + 6;
                    bx += action (u, "ns_same", bx, fy, "Copy", "copy", [this]
                    {
                        tempo = bpmText (lastBpm); num = juce::String (lastNum); den = juce::String (lastDen);
                        say ("The last song's tempo: " + bpmText (lastBpm) + " BPM.");
                    }, "The tempo and time signature the last song of the set starts with", lastBpm <= 0.0) + 6;
                    action (u, "ns_click", bx, fy, "Measure", "search", [this] { measureClick (true); }, "Measures how far apart the clicks are in the file you called Click");
                }
                fy += 21;
                label ("Signature");
                {
                    FieldOpts o; o.numeric = true; o.maxChars = 2; o.tip = "Beats in a bar";
                    o.commit = [this] (const juce::String& t) { num = t; };
                    u.field ("ns_num", fx, fy, 30, num, o);
                    u.tx (fx + 36, fy + 3, "/", c.dim);
                    FieldOpts d; d.numeric = true; d.maxChars = 2; d.tip = "The beat's length (4: quarter notes, 8: eighths)";
                    d.commit = [this] (const juce::String& t) { den = t; };
                    u.field ("ns_den", fx + 48, fy, 30, den, d);
                    const int cx = fx + 96;
                    u.tx (cx, fy + 3, "Count-in", c.dim);
                    u.choice ("ns_countin", cx + 60, fy, 96, countInItems(), countIn, [this] (int i) { countIn = i; },
                              "Before the song's sound: the click, and \"one, two, three, four\" in the last bar");
                }
                fy += 21;
                sayLine (u, x + 6, statusY, w - 12, status, statusBad ? c.bad : c.dim, "ns_status");
                const int sw = Ui::btnW ("Starter light show");
                lamp (u, "ns_starter", x + w - 6 - Ui::btnW ("Add") - 6 - sw, addY, "Starter light show", starter, [this] { starter = ! starter; },
                      "Hedron listens to the song and makes its first light show by itself: a part where the music changes, a look for each, flashes on the hits. Z takes it back");
            }
            action (u, "ns_add", x + w - 6 - Ui::btnW ("Add"), addY, "Add", "plus", [this] { commit(); }, adding ? "Add the files to the song (Return)" : "Add the song to the set (Return)");
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.isKeyCode (juce::KeyPress::returnKey)) { commit(); return true; }
            return false;
        }
    };

    //==============================================================================
    /** A song's settings: its name, the tempo and time signature it starts with, the count-in, the lights at its end,
        its colors, the tempo changes inside it, its tracks. */
    struct SongSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        int region = -1, seen = -1, picked = -1;
        bool edited = false, statusBad = false;
        SongTempo now;
        Taps taps;
        juce::String name, tempo, num, den, status;
        int countIn = -1;
        juce::String bar, newTempo, newNum, newDen;
        juce::File click;
        std::vector<ClipKey> soundKeys;
        std::vector<double> soundFirst;
        double least = 0.0;

        SongSheet (Frontend& f, int song) : front (f), session ((*f.app))
        {
            region = regionOfSong (session.set(), song);
            title = "Song";
            width = 640; height = 460;
        }

        int index() const { return songOfRegion (session.set(), region); }
        void say (const juce::String& t, bool bad = false) { status = t; statusBad = bad; }

        void load (bool fields)
        {
            const int at = index();
            if (at < 0) return;
            const auto& set = session.set();
            const auto sg = songsOf (set)[(size_t) at];
            now = songTempo (set, at);
            if (fields)
            {
                name = sg.name; tempo = bpmText (now.bpm); num = juce::String (now.num); den = juce::String (now.den);
                countIn = countInIndex (now.countIn);
                edited = false;
            }
            if (picked >= (int) now.changes.size()) picked = -1;
            // the click track's file (Measure), the silence before the song's first sound (Trim)
            click = juce::File();
            for (const auto& t : set.tracks)
                if (t.kind == SetTrack::Kind::Audio && t.role == Role::Click)
                    for (const auto& cl : t.clips)
                        if (click == juce::File() && cl.position >= sg.start - 1.0e-6 && cl.position < sg.end) click = set.resolve (cl.file);
            const double sound = songSoundStart (set, sg);
            soundKeys.clear(); soundFirst.clear();
            least = 1.0e12;
            for (const auto& k : songClips (set, at))
            {
                const auto* cl = findClip (set, k);
                if (cl == nullptr || std::abs (cl->position - sound) > 0.001) continue;
                const double first = firstSoundAt (set.resolve (cl->file), cl->offset);
                soundKeys.push_back (k);
                soundFirst.push_back (first);
                least = std::min (least, clipSilence (*cl, first));
            }
            seen = session.doc.changeCount();
        }

        /** While the set plays a song's tempo and count-in stay as they are (its sound and the songs after it would
            move under the play head). */
        bool stopFirst()
        {
            if (! session.isPlaying()) return false;
            say ("Stop the set first: this moves the song's sound and the songs after it.", true);
            return true;
        }

        bool headFromFields (SongTempo& t, int& bars)
        {
            t = now;
            t.bpm = tempo.getDoubleValue(); t.num = num.getIntValue(); t.den = den.getIntValue();
            if (t.bpm < 20.0 || t.bpm > 400.0) { say ("The tempo is between 20 and 400 BPM.", true); return false; }
            if (! signatureOk (t.num, t.den)) { say ("A time signature like 4 / 4, 3 / 4 or 6 / 8.", true); return false; }
            bars = countIn >= 0 && countIn <= 5 && countIn != countInIndex (now.countIn) ? countInChoices[countIn] : -1;
            return true;
        }

        void applyHead()
        {
            const int at = index();
            SongTempo t; int bars = -1;
            if (at < 0 || ! headFromFields (t, bars) || stopFirst()) return;
            session.applySongSettings (at, name, t, bars);
            say ("Set. Undo (Ctrl+Z) takes it back.");
            load (true);
        }

        void addTempoChange()
        {
            const int at = index();
            SongTempo t; int bars = -1;
            if (at < 0 || ! headFromFields (t, bars)) return;
            const int atBar = bar.getIntValue();
            const double bpm = newTempo.getDoubleValue();
            const int n = newNum.getIntValue(), d = newDen.getIntValue();
            if (atBar < 2) { say ("From which bar? (Bar 1 is the song's start: that's the tempo at the top.)", true); return; }
            if (bpm < 20.0 || bpm > 400.0) { say ("The new tempo is between 20 and 400 BPM.", true); return; }
            if ((n > 0 || d > 0) && ! signatureOk (n, d)) { say ("A time signature like 3 / 4 or 6 / 8, or leave both boxes empty.", true); return; }
            if (stopFirst()) return;
            if (edited) session.applySongSettings (at, name, t, bars);   // what's in the boxes at the top first: the bars count from it
            const auto& set = session.set();
            const auto sg = songsOf (set)[(size_t) at];
            int endBar = 1; double endBeat = 1.0;
            timeToBarBeat (set.tempo, sg.start, sg.end, endBar, endBeat);
            if (atBar > endBar) { say ("The song ends at bar " + juce::String (endBar) + ".", true); load (true); return; }
            t = songTempo (set, at);
            SongTempo::Change ch;
            ch.qn = songQnAt (set, at, atBar, 1.0);
            ch.bpm = bpm;
            ch.num = n > 0 ? n : 0;
            ch.den = n > 0 ? d : 0;
            t.changes.erase (std::remove_if (t.changes.begin(), t.changes.end(), [&ch] (const SongTempo::Change& o) { return std::abs (o.qn - ch.qn) < 1.0e-3; }), t.changes.end());
            t.changes.push_back (ch);
            session.applySongSettings (at, name, t, -1);
            say ("From bar " + juce::String (atBar) + ": " + bpmText (bpm) + " BPM.");
            load (true);
        }

        void removeTempoChange()
        {
            const int at = index();
            if (at < 0 || ! juce::isPositiveAndBelow (picked, (int) now.changes.size()) || stopFirst()) return;
            auto t = now;
            t.changes.erase (t.changes.begin() + picked);
            session.applySongSettings (at, {}, t, -1);
            picked = -1;
            load (! edited);
        }

        void startAtSound()
        {
            double cut = 0.0;
            auto next = session.set();
            const auto problem = startAtFirstSound (next, soundKeys, soundFirst, true, &cut);
            if (problem.isEmpty()) session.edit ("Start at the first sound", [&] (ShowSet& set) { set = std::move (next); });
            say (problem.isNotEmpty() ? problem : juce::String (cut, 1) + " s of silence left out: the music starts right after the count-in.", problem.isNotEmpty());
            load (false);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            const int at = index();
            if (at < 0) { front.closeSheet(); return; }
            if (seen < 0) load (true);
            else if (session.doc.changeCount() != seen) load (! edited);   // (an Undo while the sheet is up)
            const auto& set = session.set();
            const auto sg = songsOf (set)[(size_t) at];
            title = "Song: " + sg.name;
            const int L = 72, fx = x + 6 + L;
            int ry = y + 3;
            const int rows = 5 * 21 + 6 + 15 + 12 * 2 + 12 + 18 + 6 + 21 + (least > 0.05 && least < 1.0e11 ? 21 : 0) + 18;
            if (h - rows >= 48) ry += u.wrap (x + 6, ry, w - 12, "How the song starts. The metronome, the spoken count-in and the bars follow the tempo; the song's sounds, "
                                                              "MIDI changes and lights stay where they are against each other.", c.ink) + 6;
            auto label = [&] (const juce::String& t) { u.tx (x + 6, ry + 3, t, c.dim); };
            auto typed = [this] (juce::String& into) { return [this, &into] (const juce::String& t) { if (t != into) { into = t; edited = true; } }; };

            label ("Name");
            {
                FieldOpts o; o.hint = "The song's name"; o.tip = "The song's name (the spoken cue says it). Apply sets it";
                o.commit = typed (name);
                u.field ("sg_name", fx, ry, 216, name, o);
                u.tx (fx + 222, ry + 3, Ui::fit ("the spoken cue says this name", (x + w - 6 - fx - 222) / 6), c.dim);
            }
            ry += 21;
            label ("Tempo");
            {
                FieldOpts o; o.numeric = true; o.maxChars = 6; o.tip = "The tempo at the song's start, in BPM (20 to 400). Apply sets it";
                o.commit = typed (tempo);
                u.field ("sg_tempo", fx, ry, 48, tempo, o);
                int bx = fx + 54;
                bx += u.tx (bx, ry + 3, "BPM", c.dim) + 6;
                BtnOpts tap; tap.icon = "clock"; tap.tip = "Tap along with the song, four times or more: Hedron writes the tempo into the box. Apply sets it";
                tap.down = [this]
                {
                    if (const double bpm = taps.tap(); bpm > 0.0) { tempo = bpmText (bpm); edited = true; say ("Tapped: " + bpmText (bpm) + " BPM. Apply sets it."); }
                    else say ("Tap again, on the beat...");
                };
                bx += u.btn ("sg_tap", bx, ry, "Tap", tap) + 6;
                if (click != juce::File())
                    action (u, "sg_click", bx, ry, "Measure", "search", [this]
                    {
                        if (const double bpm = session.clickTempo (click); bpm > 0.0) { tempo = bpmText (bpm); edited = true; say (bpmText (bpm) + " BPM (from \"" + click.getFileName() + "\"). Apply sets it."); }
                        else say ("Hedron found no steady click in \"" + click.getFileName() + "\".");
                    }, "Measures how far apart the clicks are in the song's click track");
            }
            ry += 21;
            label ("Signature");
            {
                FieldOpts o; o.numeric = true; o.maxChars = 2; o.tip = "Beats in a bar. Apply sets it";
                o.commit = typed (num);
                u.field ("sg_num", fx, ry, 30, num, o);
                u.tx (fx + 36, ry + 3, "/", c.dim);
                FieldOpts d; d.numeric = true; d.maxChars = 2; d.tip = "The beat's length (4: quarter notes, 8: eighths). Apply sets it";
                d.commit = typed (den);
                u.field ("sg_den", fx + 48, ry, 30, den, d);
                const int cx = fx + 96;
                u.tx (cx, ry + 3, "Count-in", c.dim);
                auto items = countInItems();
                int cur = countIn;
                if (cur < 0 && now.countIn >= 0.0) { items.add ("As it is (" + juce::String (now.countIn, 1) + " bars)"); cur = items.size() - 1; }
                const bool noAudio = now.countIn < 0.0;
                if (noAudio) { items = { "(no audio)" }; cur = 0; }
                u.choice ("sg_countin", cx + 60, ry, 138, items, cur, [this] (int i) { if (i <= 5) { countIn = i; edited = true; } },
                          noAudio ? juce::String ("The song has no audio yet: nothing to count in to")
                                  : juce::String ("Before the song's sound: the click, and \"one, two, three, four\" in the last bar. A longer or shorter one moves the song's sound, and the songs after it. Apply sets it"),
                          noAudio);
                BtnOpts ap; ap.icon = "check"; ap.on = edited; ap.tip = "Sets the name, the tempo, the time signature and the count-in (Return). One step for Undo";
                if (edited) ap.act = [this] { applyHead(); }; else ap.text = c.line;
                u.btn ("sg_apply", x + w - 6 - Ui::btnW ("Apply"), ry, "Apply", ap);
            }
            ry += 21;
            label ("At the end");
            {
                const auto* o = set.findOptions (region);
                const bool goesOn = o != nullptr && o->goOn;
                const auto end = session.songEnd (at);
                u.choice ("sg_end", fx, ry, 216, { "Fade to the between-songs look", "Hold the last look", "Blackout" }, end == SongEnd::Hold ? 1 : end == SongEnd::Blackout ? 2 : 0,
                          [this, at] (int i) { session.setSongEnd (at, i == 1 ? SongEnd::Hold : i == 2 ? SongEnd::Blackout : SongEnd::Between); },
                          "What the lights do when the song is over and the set waits for PLAY: a warm front light to talk to the crowd, the song's last look, or dark", goesOn);
                u.tx (fx + 222, ry + 3, Ui::fit (goesOn ? "it goes on into the next song: no pause" : "the lights while the set waits for PLAY", (x + w - 6 - fx - 222) / 6), c.dim);
            }
            ry += 21;
            label ("Colors");
            {
                const int show = session.showSong (at);
                const auto pal = session.songColours (at);
                const auto& presets = palettePresets();
                juce::StringArray items { "Own colors (no palette)" };
                int current = 0;
                bool known = ! pal.isSet();
                for (int i = 0; i < (int) presets.size(); ++i)
                {
                    items.add (presets[(size_t) i].name);
                    if (pal.isSet() && presets[(size_t) i].sameColours (pal)) { current = i + 1; known = true; }
                }
                int own = -1;
                if (! known) { items.add (pal.name.isNotEmpty() ? pal.name : juce::String ("Its own colors")); own = current = items.size() - 1; }
                items.add (known ? "Make your own..." : "Change your own...");
                const int makeOwn = items.size() - 1, song = at;
                u.choice ("sg_colors", fx, ry, 216, items, current, [this, own, makeOwn, show, song] (int i)
                {
                    if (i == own) return;
                    if (i == makeOwn)
                    {
                        const int rgn = region;
                        // (this sheet is gone by then: the one that comes back is made anew, for the same song)
                        front.open (thenBack (front, makePaletteSheet (front, show), [&fr = front, rgn] { return makeSongSheet (fr, songOfRegion ((*fr.app).set(), rgn)); }));
                        return;
                    }
                    const auto p = i == 0 ? SongPalette {} : palettePresets()[(size_t) (i - 1)];
                    if (! session.setSongColours (song, p)) { say ("This song has no light show yet.", true); return; }
                    say (p.isSet() ? "The song's lights in " + p.name + ". Undo (Ctrl+Z) takes it back." : juce::String ("The song's looks in their own colors."));
                }, "The song's light colors: a main color, an accent for the loud parts and the hits, a neutral white. The looks keep to them", show < 0);
                if (pal.isSet())
                {
                    const juce::String cols[] = { pal.main, pal.accent, pal.neutral };
                    for (int i = 0; i < 3; ++i) s.block (fx + 222 + i * 12, ry + 3, 10, 12, lookColourPx (c, cols[i]), 1);
                }
                else if (show < 0) u.tx (fx + 222, ry + 3, Ui::fit ("no light show yet", (x + w - 6 - fx - 222) / 6), c.dim);
            }
            ry += 27;

            // the tempo changes inside the song; under them the boxes for one
            const bool quiet = least > 0.05 && least < 1.0e11;
            const int statusY = y + h - 12, soundY = statusY - 3 - 18, tracksY = (quiet ? soundY - 3 : statusY - 6) - 18;
            const int boxY = tracksY - 9 - 18, capY = boxY - 12;
            u.tx (x + 6, ry, "Tempo changes inside the song", c.info);
            s.hline (x + 6, ry + 13, w - 12, c.line);
            ry += 15;
            if (now.changes.empty()) u.tx (x + 6, ry + 3, "None: the song keeps its tempo.", c.dim);
            u.list ("sg_changes", x + 6, ry + 3, w - 12, capY - 6 - ry - 3, (int) now.changes.size(), 12, [&] (int i, int rx, int rowY, int rw)
            {
                const auto& ch = now.changes[(size_t) i];
                const auto rid = id ("sg_change", i);
                const bool on = i == picked, over = u.hot (rid);
                if (on) s.block (rx, rowY, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (rx, rowY, rw, 12, c.faint, 1);
                const bool onBar = std::abs (ch.beat - 1.0) < 0.005;
                u.tx (rx + 3, rowY, "Bar", on ? c.on : c.dim);
                u.txr (rx + 66, rowY, juce::String (ch.bar) + (onBar ? juce::String() : "." + (std::abs (ch.beat - std::round (ch.beat)) < 0.005 ? juce::String (juce::roundToInt (ch.beat)) : juce::String (ch.beat, 2))), on ? c.on : c.num);
                u.txr (rx + 120, rowY, bpmText (ch.bpm), on ? c.on : c.num);
                u.tx (rx + 126, rowY, Ui::fit ("BPM" + (ch.num > 0 ? ",  " + juce::String (ch.num) + " / " + juce::String (ch.den) : juce::String()) + (ch.linear ? "   (glides to the next tempo)" : ""), (rw - 129) / 6), on ? c.on : c.ink);
                auto& r = u.region (rid, rx, rowY, rw, 12);
                r.on = on; r.tip = "From bar " + juce::String (ch.bar) + ": " + bpmText (ch.bpm) + " BPM. Click: into the boxes below";
                r.click = [this, i, ch]
                {
                    picked = i;
                    bar = juce::String (ch.bar); newTempo = bpmText (ch.bpm);
                    newNum = ch.num > 0 ? juce::String (ch.num) : juce::String(); newDen = ch.num > 0 ? juce::String (ch.den) : juce::String();
                };
            }, picked);
            {
                int bx = x + 6;
                auto box = [&] (const std::string& bid, const juce::String& caption, int bw, juce::String& text, const juce::String& tip)
                {
                    if (caption.isNotEmpty()) u.tx (bx, capY, caption, c.dim);
                    FieldOpts o; o.numeric = true; o.maxChars = 6; o.tip = tip;
                    o.commit = [&text] (const juce::String& v) { text = v; };
                    u.field (bid, bx, boxY, bw, text, o);
                    bx += bw + 6;
                };
                box ("sg_bar", "From bar", 48, bar, "From this bar on (counted in the song, the count-in included) the song has the new tempo");
                box ("sg_newtempo", "Tempo", 48, newTempo, "The new tempo in BPM");
                box ("sg_newnum", "Signature (empty: stays)", 30, newNum, "Beats in a bar from there on; empty: as it was");
                u.tx (bx, boxY + 3, "/", c.dim); bx += 12;
                box ("sg_newden", {}, 30, newDen, "The beat's length from there on; empty: as it was");
                int rx = x + w - 6 - Ui::btnW ("Add");
                action (u, "sg_addchange", rx, boxY, "Add", "plus", [this] { addTempoChange(); }, "From this bar on the song has this tempo. A change at that bar already is replaced");
                rx -= 6 + Ui::btnW ("Delete");
                action (u, "sg_delchange", rx, boxY, "Delete", "trash", [this] { removeTempoChange(); }, "Delete the selected tempo change", ! juce::isPositiveAndBelow (picked, (int) now.changes.size()), true);
            }
            // its tracks, and its own levels
            {
                juce::StringArray names;
                for (int t : tracksInSong (set, sg))
                {
                    const auto& tr = set.tracks[(size_t) t];
                    const auto kind = trackKindLabel (tr);
                    names.add (tr.name.equalsIgnoreCase (kind) ? tr.name : tr.name + " (" + kind + ")");
                }
                const auto text = names.isEmpty() ? juce::String ("None yet. Drop audio files on the song in the list, or on a track.")
                                                  : names.joinIntoString (", ") + ". " + timeText (sg.end - sg.start) + " long.";
                u.tx (x + 6, tracksY + 3, "Tracks", c.dim);
                const int mw = Ui::btnW ("Mix");
                sayLine (u, fx, tracksY + 3, x + w - 6 - mw - 6 - fx, text, c.ink, "sg_tracks");
                action (u, "sg_levels", x + w - 6 - mw, tracksY, "Mix", "mixer", [this, at] { front.open (makeSongLevelsSheet (front, at)); },
                        "This song's own level on each of its tracks, and Match loudness");
            }
            if (quiet)
            {
                const int tw = Ui::btnW ("Trim");
                sayLine (u, x + 6, soundY + 3, w - 12 - tw - 6, "The sound starts " + juce::String (least, 1) + " s into the file" + (soundKeys.size() > 1 ? "s" : "") + ": the count-in leads up to silence.",
                     c.warn, "sg_silence");
                action (u, "sg_trim", x + w - 6 - tw, soundY, "Trim", "left", [this] { startAtSound(); },
                        "Leaves out the silence at the start of the song's files (the same from each, so they stay together): the music then starts right after the count-in");
            }
            sayLine (u, x + 6, statusY, w - 12, status, statusBad ? c.bad : c.dim, "sg_status");
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.isKeyCode (juce::KeyPress::returnKey) && edited) { applyHead(); return true; }
            return false;
        }
    };

    //==============================================================================
    /** A song's own levels: a fader per track it has sound on (its clips' gain), and Match loudness. */
    struct SongLevelsSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        int region = -1;
        bool measuring = false, first = false, statusBad = false;
        juce::String status;
        std::shared_ptr<bool> alive = std::make_shared<bool> (true);

        SongLevelsSheet (Frontend& f, int song) : front (f), session ((*f.app))
        {
            region = regionOfSong (session.set(), song);
            title = "Levels";
            width = 540;
            height = 12 + 3 + 48 + 6 + juce::jlimit (2, 8, (int) songTrackLevels (session.set(), song).size()) * 21 + 6 + 24 + 6 + 18 + 6;
        }

        // the fader: 0 to +12 dB, 0 dB in the middle (as the old sheet's skew)
        static float skew() { return (float) (std::log (0.5) / std::log (1.0 / (double) kMaxSongGain)); }
        static float toSlider (float g) { return juce::jlimit (0.0f, 1.0f, std::pow (juce::jmax (0.0f, g) / kMaxSongGain, skew())); }
        static float toGain (float v) { return kMaxSongGain * std::pow (juce::jlimit (0.0f, 1.0f, v), 1.0f / skew()); }

        void measure()
        {
            const int at = songOfRegion (session.set(), region);
            if (at < 0 || measuring) return;
            measuring = true;
            status = "Measuring this song and the set's other songs..."; statusBad = false;
            std::weak_ptr<bool> was = alive;
            session.measureLoudness (at, [this, was, at] (double mine, double target)
            {
                if (was.expired()) return;
                measuring = false;
                if (! std::isfinite (mine)) { status = "Hedron couldn't measure this song (no sound it can read)."; statusBad = true; return; }
                const double made = session.matchLoudness (at, mine, target);
                const double wanted = loudnessChange (mine, target);
                juce::String line = "This song: " + juce::String (mine, 1) + " LUFS, the set's songs: " + juce::String (target, 1) + " LUFS. ";
                if (std::abs (made) < 0.05) line << "It's as loud as they are already.";
                else line << (made > 0.0 ? "Up " : "Down ") << juce::String (std::abs (made), 1) << " dB" << (std::abs (made - wanted) > 0.05 ? " (as far as it goes: +12 dB)." : ".") << " Undo takes it back.";
                status = line; statusBad = false;
            });
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            const int at = songOfRegion (session.set(), region);
            if (at < 0) { front.closeSheet(); return; }
            const auto& set = session.set();
            title = "Levels: " + songsOf (set)[(size_t) at].name;
            int ry = y + 3;
            ry += u.wrap (x + 6, ry, w - 12, "This song's level on each of its tracks, for this song only: a demo next to a mastered song, a backing track that's too hot. "
                                             "The track's own volume stays the same for every song.", c.ink) + 6;
            const auto levels = songTrackLevels (set, at);
            const int bottom = y + h - 18, statusY = bottom - 6 - 24;
            const int nameW = juce::jmin (180, (w - 12) / 3);
            if (levels.empty()) u.tx (x + 6, ry + 3, "This song has no audio yet.", c.dim);
            u.list ("lv_tracks", x + 6, ry, w - 12, statusY - 6 - ry, (int) levels.size(), 21, [&] (int i, int rx, int rowY, int rw)
            {
                const auto& l = levels[(size_t) i];
                const auto& tr = set.tracks[(size_t) l.track];
                const auto kind = trackKindLabel (tr);
                u.tx (rx, rowY + 3, Ui::fit (tr.name.equalsIgnoreCase (kind) ? tr.name : tr.name + " (" + kind + ")", nameW / 6 - 1), c.hi);
                SliderOpts o; o.def = 0.5f; o.snap = toSlider (1.0f); o.tip = "This song's level on " + tr.name + ": drag, Shift for fine, double-click for 0 dB (as the files are)";
                o.began = [this] (bool f) { if (f) first = true; };
                const int sw = rw - nameW - 60;
                u.slider (id ("lv_track", l.track), rx + nameW, rowY + 3, sw, toSlider (l.gain), [this, track = l.track, region0 = region] (float v)
                {
                    const int song = songOfRegion (session.set(), region0);
                    if (song < 0) return;
                    session.setSongLevel (song, track, toGain (v), first);   // (one drag: one step for Undo)
                    first = false;
                }, o);
                u.txr (rx + rw, rowY + 3, gainText (l.gain), c.num);
            });
            ry = statusY;
            if (status.isNotEmpty()) u.wrap (x + 6, ry, w - 12, status, statusBad ? c.bad : c.dim);
            action (u, "lv_match", x + 6, bottom, "Match", "mixer", [this] { measure(); },
                    "Match loudness: measures how loud this song and the set's other songs are (LUFS), then sets this song's tracks so it's as loud as the others (the click and the cues keep their level). One step for Undo",
                    levels.empty() || measuring);
        }
    };
}

//==============================================================================
std::unique_ptr<Sheet> makeSamplePadSheet (Frontend& f, int pad) { return std::make_unique<SamplePadSheet> (f, pad); }
std::unique_ptr<Sheet> makeMidiSheet (Frontend& f, int track, int song) { return std::make_unique<MidiChangesSheet> (f, track, song); }
std::unique_ptr<Sheet> makeNewSongSheet (Frontend& f, const AppSession::SongRequest& r) { return std::make_unique<NewSongSheet> (f, r); }
std::unique_ptr<Sheet> makeSongSheet (Frontend& f, int song) { return std::make_unique<SongSheet> (f, song); }
std::unique_ptr<Sheet> makeSongLevelsSheet (Frontend& f, int song) { return std::make_unique<SongLevelsSheet> (f, song); }

//==============================================================================
// the session's calls that open these sheets (the menu bar's, the session's own), the tube's while it is up

std::shared_ptr<void> takeOverSongSheets (Frontend& f)
{
    struct Saved
    {
        AppSession& session;
        std::function<void (const AppSession::SongRequest&)> song;
        std::function<void (const juce::String&)> record;
        std::function<void()> rppExport;
    };
    auto& s = (*f.app);
    auto saved = std::shared_ptr<Saved> (new Saved { s, s.onShowSong, s.onShowRecord, s.onShowRppExport }, [] (Saved* p)
    {
        // the old interface's own again
        p->session.onShowSong = p->song;
        p->session.onShowRecord = p->record;
        p->session.onShowRppExport = p->rppExport;
        delete p;
    });
    s.onShowSong = [&f] (const AppSession::SongRequest& r) { f.open (makeNewSongSheet (f, r)); };
    s.onShowRecord = [&f] (const juce::String& page) { f.open (makeRecordSheet (f, page)); };
    s.onShowRppExport = [&f] { f.open (makeRppExportSheet (f)); };
    return saved;
}

}
