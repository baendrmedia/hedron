// The Timeline page's Record button and what its Song menu makes: the pads played while the song plays become hits;
// Name the marks, Flashes from the drums (its settings in a sheet) and the starter light show's question. What they
// make is made the way the old Timeline tab makes it: Parts from markers, the drum hits and the starter light show by
// the old tab itself (it is alive under the tube), the rest as edit plans through ReaperBridge.

#include "TubeTimeline.h"
#include "TimelinePage.h"
#include "DrumHits.h"
#include "HostText.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{

    //==============================================================================
    /** Name the marks: each part marked in the song (its distinct marker words, A, B, ...) gets new words. */
    struct NameMarksSheet final : Sheet
    {
        std::vector<juce::String> words, values;
        std::vector<int> counts;
        std::function<void (int result, std::vector<juce::String>)> done;   // 1 rename and make the parts, 2 just rename
        Frontend& front;
        bool first = true;

        NameMarksSheet (Frontend& f, std::vector<juce::String> w, std::vector<int> n, std::function<void (int, std::vector<juce::String>)> d)
            : words (std::move (w)), values (words), counts (std::move (n)), done (std::move (d)), front (f)
        {
            title = "Name the marks";
            width = 504;
            height = 18 + 36 + 6 + (int) words.size() * 24 + 6 + 18 + 12;
        }

        void finish (int result)
        {
            auto fn = done;
            auto out = values;
            front.closeSheet();
            if (fn) fn (result, out);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            if (first) { first = false; u.editNow ("namemark0"); }
            const int used = u.wrap (x + 6, y, w - 12, "Give each part its words: a name, 1 to 5 for how loud, colors and movement if you like (\"Chorus 4 blue chase\"). "
                                                       "Every marker of that part gets the new words.", c.dim);
            const int ly = y + used + 6, lh = juce::jmax (24, h - used - 6 - 24);
            u.list ("namemarks", x + 6, ly, w - 12, lh, (int) words.size(), 24, [this, &u, &c] (int i, int rx, int ry, int rw)
            {
                const int n = i < (int) counts.size() ? counts[(size_t) i] : 1;
                u.tx (rx, ry + 3, juce::String::charToString ((juce::juce_wchar) ('A' + i)) + "  " + juce::String (n) + (n == 1 ? " time" : " times"), c.dim);
                FieldOpts o; o.maxChars = 60; o.tip = "The words of part " + juce::String::charToString ((juce::juce_wchar) ('A' + i)) + " (it is \"" + words[(size_t) i] + "\" now)";
                o.commit = [this, i] (const juce::String& t) { values[(size_t) i] = t; };
                u.field ("namemark" + std::to_string (i), rx + 72, ry, rw - 72, values[(size_t) i], o);
            });
            const int by = y + h - 18;
            int rx = x + w - 6;
            BtnOpts make; make.icon = "check"; make.tip = "Rename the markers, then make the song's parts from them (Return)"; make.act = [this] { finish (1); };
            rx -= Ui::btnW ("Rename and make the parts"); u.btn ("namemake", rx, by, "Rename and make the parts", make);
            BtnOpts just; just.icon = "pencil"; just.tip = "Only rename the markers (Song, Parts from markers makes the parts later)"; just.act = [this] { finish (2); };
            rx -= 6 + Ui::btnW ("Just rename"); u.btn ("namejust", rx, by, "Just rename", just);
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() != juce::KeyPress::returnKey) return false;
            finish (1);
            return true;
        }
    };

    //==============================================================================
    /** The drum a track's name says it is (a stem from the mixer, "Kick (drum stem)", "Snare", "OH L"), -1 when none
        (as the old Timeline tab finds it). */
    int drumKindOfTrack (const juce::String& name)
    {
        const auto n = " " + name.toLowerCase().replaceCharacters ("_-.()", "     ") + " ";
        auto has = [&n] (std::initializer_list<const char*> list) { for (auto* w : list) if (n.contains (w)) return true; return false; };
        if (has ({ "kick", " bd ", "bass drum" })) return (int) DrumKind::Kick;
        if (has ({ "snare", " sn " })) return (int) DrumKind::Snare;
        if (has ({ " tom", "toms" })) return (int) DrumKind::Toms;
        if (has ({ "hat", " hh ", "ride" })) return (int) DrumKind::HiHat;
        if (has ({ "overhead", " oh ", "cymbal", "crash" })) return (int) DrumKind::Crash;
        return -1;
    }

    /** Flashes from the drums: which track, which pads for which drum, and how the hits are found. */
    struct DrumSheet final : Sheet
    {
        using Settings = sl::ui::TimelinePage::DrumSettings;
        Frontend& front;
        std::vector<ReaperBridge::AudioTrack> tracks;
        std::vector<int> audioOf;                          // the tracks with audio (for "from"), as indices into tracks
        std::array<juce::String, kNumFlashes> padNameList;
        std::function<void (const Settings&)> run;

        int track = 0, source = 0;                         // source: 0 its audio, 1 its MIDI notes
        std::vector<int> picked[kDrumKinds];
        int modes[kDrumKinds] {}, from[kDrumKinds] {};     // from: 0 the track above, i + 1 audioOf[i]
        juce::String notes[kDrumKinds];
        int which = 0, gap = 1, length = 1, snap = 0, runs = 1, where = 0, shuffle = 0;
        float sensitivity = 0.5f, nudgeMs = 0.0f;
        bool replace = true;
        juce::String selectionText;                        // "(bar 5 to 9)" when there is a time selection

        static constexpr double gaps[5] = { 0.0, 0.25, 0.5, 1.0, 4.0 };
        static constexpr double lengths[5] = { 0.125, 0.25, 0.5, 1.0, -1.0 };
        static constexpr double snaps[5] = { kSnapAutomatic, kSnapOff, 0.25, 0.5, 1.0 };
        static int indexOf (const double* values, double v) { for (int i = 0; i < 5; ++i) if (std::abs (values[i] - v) < 1.0e-6) return i; return 1; }

        DrumSheet (Frontend& f, std::vector<ReaperBridge::AudioTrack> t, const std::array<juce::String, kNumFlashes>& names,
                   const std::array<bool, kNumFlashes>& used, const Settings& last, const juce::String& selection, std::function<void (const Settings&)> r)
            : front (f), tracks (std::move (t)), run (std::move (r)), selectionText (selection)
        {
            title = "Flashes from the drums";
            width = 576; height = 342;
            // the track: the last one, else one called drums, else the first
            int pick = -1;
            for (int i = 0; i < (int) tracks.size(); ++i)
            {
                if (last.used && tracks[(size_t) i].index == last.track) pick = i;
                if (tracks[(size_t) i].audioItems > 0) audioOf.push_back (i);
            }
            if (pick < 0)
                for (int i = 0; i < (int) tracks.size() && pick < 0; ++i)
                    if (tracks[(size_t) i].name.containsIgnoreCase ("drum") && ! tracks[(size_t) i].name.containsIgnoreCase ("drum stem")) pick = i;
            track = juce::jmax (0, pick);

            const juce::StringArray wants[kDrumKinds] = { { "kick" }, { "snare" }, { "big hit", "crash", "blinder" }, { "tom" }, { "hat", "ride", "strobe" } };
            for (int p = 0; p < kNumFlashes; ++p)
                padNameList[(size_t) p] = used[(size_t) p] ? juce::String (p + 1) + "  " + names[(size_t) p] : juce::String();
            for (int d = 0; d < kDrumKinds; ++d)
            {
                int chosen = -1;
                for (int p = 0; p < kNumFlashes && d < 3; ++p)   // toms and hats are left out unless you pick them
                    if (used[(size_t) p])
                        for (const auto& w : wants[d]) if (chosen < 0 && names[(size_t) p].containsIgnoreCase (w)) chosen = p;
                if (last.used)
                {
                    chosen = last.pads[(size_t) d];
                    if (chosen >= 0) for (int more : last.morePads[(size_t) d]) picked[d].push_back (more);
                }
                if (chosen >= 0) picked[d].insert (picked[d].begin(), chosen);
                modes[d] = last.used ? juce::jlimit (0, 2, last.modes[(size_t) d]) : 0;
                juce::String n;
                for (int v : defaultDrumNotes ((DrumKind) d)) n << v << " ";
                notes[d] = last.used && last.notes[(size_t) d].isNotEmpty() ? last.notes[(size_t) d] : n.trim();
                // (audio) the drum's own track: a stem recorded from the mixer, else the track above
                for (int i = 0; i < (int) audioOf.size(); ++i)
                {
                    const auto& tr = tracks[(size_t) audioOf[(size_t) i]];
                    if (last.used && last.kindTrackNames[(size_t) d].isNotEmpty() && tr.name == last.kindTrackNames[(size_t) d]) from[d] = i + 1;
                    else if (from[d] == 0 && last.kindTrackNames[(size_t) d].isEmpty() && drumKindOfTrack (tr.name) == d && tr.index != (last.used ? last.track : -1))
                        from[d] = i + 1;
                }
            }
            shuffle = last.used ? last.shuffle : 0;
            runs = last.used ? juce::jlimit (0, 2, last.runPreset) : 1;
            which = ! last.used ? 0 : last.share > 0.9f ? 0 : last.share > 0.4f ? 1 : 2;
            sensitivity = last.used ? last.sensitivity : 0.5f;
            gap = indexOf (gaps, last.used ? last.minGapQN : 0.25);
            length = indexOf (lengths, last.used ? last.lengthQN : 0.25);
            snap = indexOf (snaps, last.used ? last.snapQN : kSnapAutomatic);
            nudgeMs = last.used ? (float) last.nudgeMs : 0.0f;
            where = last.used ? juce::jlimit (0, 2, last.where) : 0;
            if (selectionText.isNotEmpty()) where = 2;
            replace = last.used ? last.replace : true;
            const auto& tr = tracks[(size_t) track];
            const bool both = tr.audioItems > 0 && tr.midiItems > 0;
            source = both ? (last.used ? (last.midi ? 1 : 0) : 1) : (tr.midiItems > 0 ? 1 : 0);
        }

        bool midi() const { return source == 1; }
        bool usable (int d) const { return midi() || d < 3 || from[d] > 0; }
        bool anyRandom() const
        {
            for (int d = 0; d < kDrumKinds; ++d) if (usable (d) && picked[d].size() >= 2 && modes[d] == 2) return true;
            return false;
        }

        void setTrack (int i)
        {
            track = i;
            const auto& tr = tracks[(size_t) i];
            const bool both = tr.audioItems > 0 && tr.midiItems > 0;
            source = both ? 1 : (tr.midiItems > 0 ? 1 : 0);   // a MIDI track reads its notes, an audio track its audio
        }

        void padMenu (Ui& u, int d, int x, int y, int w)
        {
            std::vector<MenuItem> m;
            MenuItem none; none.label = "(leave out)"; none.on = picked[d].empty();
            none.act = [this, &u, d, x, y, w] { picked[d].clear(); padMenu (u, d, x, y, w); };
            m.push_back (none);
            for (int p = 0; p < kNumFlashes; ++p)
            {
                if (padNameList[(size_t) p].isEmpty()) continue;
                MenuItem it; it.label = padNameList[(size_t) p];
                it.on = std::find (picked[d].begin(), picked[d].end(), p) != picked[d].end();
                // (it stays open for the next tick; the first pad ticked comes first)
                it.act = [this, &u, d, p, x, y, w]
                {
                    auto& v = picked[d];
                    if (const auto at = std::find (v.begin(), v.end(), p); at != v.end()) v.erase (at); else v.push_back (p);
                    padMenu (u, d, x, y, w);
                };
                m.push_back (it);
            }
            u.menu (std::move (m), x, y + 18, w, 18);
        }

        void find()
        {
            Settings st;
            st.track = tracks[(size_t) track].index;
            st.trackName = tracks[(size_t) track].name;
            st.midi = midi();
            for (int d = 0; d < kDrumKinds; ++d)
            {
                const auto k = (size_t) d;
                const bool on = usable (d) && ! picked[d].empty();
                st.pads[k] = on ? picked[d].front() : -1;
                if (on) st.morePads[k].assign (picked[d].begin() + 1, picked[d].end());
                st.modes[k] = modes[d];
                st.notes[k] = notes[d].trim();
                const int own = from[d] - 1;
                st.kindTracks[k] = ! st.midi && juce::isPositiveAndBelow (own, (int) audioOf.size()) ? tracks[(size_t) audioOf[(size_t) own]].index : -1;
                st.kindTrackNames[k] = st.kindTracks[k] >= 0 ? tracks[(size_t) audioOf[(size_t) own]].name : juce::String();
            }
            st.sensitivity = sensitivity;
            st.share = which == 0 ? 1.0f : which == 1 ? 0.5f : 0.25f;
            st.minGapQN = gaps[gap];
            st.lengthQN = lengths[length];
            st.snapQN = snaps[snap];
            st.runPreset = runs;
            st.shuffle = shuffle;
            st.nudgeMs = nudgeMs;
            st.where = where;
            st.replace = replace;
            st.used = true;
            auto fn = run;
            front.closeSheet();
            if (fn) fn (st);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            int yy = y;
            x += 6; w -= 12;
            if (h >= 300)
            {
                yy += u.wrap (x, yy, w, "Finds the drum hits in a track and writes them as flash hits: an audio drum stem (the whole song works roughly) "
                                        "or programmed MIDI drums. One step to undo.", c.dim) + 6;
            }
            // the track, and what of it is read
            {
                juce::StringArray names;
                for (const auto& tr : tracks)
                    names.add (juce::String (tr.index + 1) + "  " + (tr.name.isNotEmpty() ? tr.name : "(no name)") + "   ("
                               + (tr.midiItems > 0 && tr.audioItems == 0 ? "MIDI" : tr.midiItems > 0 ? "audio + MIDI" : "audio") + ")");
                u.tx (x, yy + 3, "Track", c.ink);
                const int sw = 126;
                u.choice ("drumtrack", x + 96, yy, w - 96 - 6 - sw, names, track, [this] (int i) { if (juce::isPositiveAndBelow (i, (int) tracks.size())) setTrack (i); },
                          "The track with the drums: an audio drum stem, the whole song, or programmed MIDI drums");
                const auto& tr = tracks[(size_t) track];
                const bool both = tr.audioItems > 0 && tr.midiItems > 0;
                u.choice ("drumsource", x + w - sw, yy, sw, { "its audio", "its MIDI notes" }, source, [this] (int i) { source = i; },
                          both ? juce::String ("The track has both: listen to its audio, or read its MIDI notes") : juce::String ("What of the track is read (it has only this)"), ! both);
                yy += 24;
            }
            // a row for each drum: its pads, how several take turns, its notes (MIDI) or its own track (audio)
            const int nameW = 96, lastW = 150, modeW = 90, padsX = x + nameW, padsW = w - nameW - lastW - modeW - 12;
            u.tx (x, yy, "Drum", c.dim); u.tx (padsX, yy, "Pads (tick several)", c.dim);
            u.tx (x + w - lastW, yy, midi() ? "MIDI notes" : "From", c.dim);
            yy += 12;
            juce::StringArray fromNames ("the track above");
            for (int i : audioOf) fromNames.add (tracks[(size_t) i].name.isNotEmpty() ? tracks[(size_t) i].name : "Track " + juce::String (tracks[(size_t) i].index + 1));
            for (int d = 0; d < kDrumKinds; ++d)
            {
                const bool can = usable (d);
                const auto kind = juce::String (drumKindName ((DrumKind) d));
                u.tx (x, yy + 3, Ui::fit (kind, nameW / 6 - 1), can ? c.ink : c.line);
                // the pads: like a choice, with ticks
                {
                    juce::StringArray names;
                    for (int p : picked[d]) names.add (padNameList[(size_t) p].isNotEmpty() ? padNameList[(size_t) p] : juce::String (p + 1));
                    const auto id = "drumpads" + std::to_string (d);
                    const bool over = can && u.hot (id);
                    u.s.block (padsX, yy, padsW, 18, c.well, 1);
                    u.s.frame (padsX, yy, padsW, 18, ! can ? c.faint : over ? c.ink : c.line, 1);
                    u.tx (padsX + 6, yy + 3, Ui::fit (names.isEmpty() ? juce::String ("(leave out)") : names.joinIntoString (" + "), (padsW - 21) / 6), ! can ? c.line : over ? c.hi : c.ink);
                    u.icon ("chevdown", padsX + padsW - 13, yy + 4, can ? c.dim : c.line);
                    auto& r = u.region (id, padsX, yy, padsW, 18);
                    r.tip = can ? "The flash pads " + kind.toLowerCase() + " go on: one, or several to flash together, take turns or switch at random"
                                : juce::String ("Only with MIDI drums, or from the drum's own track (on the right): in a mixed track Hedron finds kicks, snares and crashes");
                    if (can) r.click = [this, &u, d, padsX, yy, padsW] { padMenu (u, d, padsX, yy, padsW); };
                }
                if (can && picked[d].size() >= 2)
                    u.choice ("drummode" + std::to_string (d), padsX + padsW + 6, yy, modeW, { "Together", "Alternate", "Random" }, modes[d], [this, d] (int i) { modes[d] = i; },
                              "With two or more pads: Together flashes them all on every hit, Alternate takes them in turn, Random stays on one for a few hits, "
                              "then switches. Alternate and Random start over at each part");
                if (midi())
                {
                    FieldOpts o; o.maxChars = 40;
                    o.tip = "The MIDI notes that are " + kind.toLowerCase() + " (General MIDI; change them for drum plugins with another map)";
                    o.commit = [this, d] (const juce::String& t) { notes[d] = t.trim(); };
                    u.field ("drumnotes" + std::to_string (d), x + w - lastW, yy, lastW, notes[d], o);
                }
                else
                    u.choice ("drumfrom" + std::to_string (d), x + w - lastW, yy, lastW, fromNames, from[d], [this, d] (int i) { from[d] = i; },
                              "Where Hedron listens for " + kind.toLowerCase() + ": the track above, or the drum's own track (a stem: every hit on it is this drum)");
                yy += 24;
            }
            yy += 6;
            // how the hits are found, in two columns
            const int colW = (w - 12) / 2, labW = 102;
            auto label = [&] (int cx, int cy, const juce::String& t, bool off = false) { u.tx (cx, cy + 3, t, off ? c.line : c.ink); };
            {
                const int cx = x, cw = colW - labW;
                label (cx, yy, "Which hits");
                u.choice ("drumwhich", cx + labW, yy, cw, { "All of them", "The louder half", "The loudest quarter" }, which, [this] (int i) { which = i; }, "Every hit found, or only the louder ones");
                label (cx, yy + 24, "Softer too");
                SliderOpts so; so.def = 0.5f; so.tip = midi() ? "Right: lower velocities count too (0.5 = velocity 55 and up)" : "Right: quieter hits count too";
                u.slider ("drumsoft", cx + labW, yy + 24 + 3, cw, sensitivity, [this] (float v) { sensitivity = std::round (v * 20.0f) / 20.0f; }, so);
                label (cx, yy + 48, "At most one");
                u.choice ("drumgap", cx + labW, yy + 48, cw, { "Every hit", "Per 16th note", "Per 8th note", "Per beat", "Per bar" }, gap, [this] (int i) { gap = i; },
                          "At most one hit in this much time (a drum roll becomes fewer flashes)");
                label (cx, yy + 72, "Hit length");
                u.choice ("drumlength", cx + labW, yy + 72, cw, { "1/32 (a blink)", "1/16", "1/8", "A beat", "Until the next hit" }, length, [this] (int i) { length = i; },
                          "How long each flash is");
            }
            {
                const int cx = x + colW + 12, cw = colW - labW;
                label (cx, yy, "Snap to");
                u.choice ("drumsnap", cx + labW, yy, cw, { "Automatic", "Off (as played)", "16ths", "8ths", "Beats" }, snap, [this] (int i) { snap = i; },
                          "Automatic: fast runs (double kicks, fills) on 16ths, single hits on 8ths or the beat");
                label (cx, yy + 24, "Nudge");
                const auto ms = juce::String (juce::roundToInt (nudgeMs)) + " ms";
                const int sw = cw - 48;
                SliderOpts no; no.def = 0.5f; no.snap = 0.5f; no.tip = "Moves every hit earlier (left) or later: for lights that react a little late, try -20 to -40 ms";
                u.slider ("drumnudge", cx + labW, yy + 24 + 3, sw, (nudgeMs + 100.0f) / 200.0f,
                          [this] (float v) { nudgeMs = std::round ((v * 200.0f - 100.0f) / 5.0f) * 5.0f; }, no);
                u.txr (cx + labW + cw, yy + 24 + 3, ms, c.num);
                const bool rnd = anyRandom();
                label (cx, yy + 48, "Random runs", ! rnd);
                u.choice ("drumruns", cx + labW, yy + 48, cw, { "Short: 1 to 3", "Medium: 2 to 6", "Long: 4 to 12" }, runs, [this] (int i) { runs = i; },
                          "Random: how many hits in a row stay on one pad before it switches", ! rnd);
                label (cx, yy + 72, "Where");
                juce::StringArray places { "The whole song", "The part at the cursor", "The time selection" };
                if (selectionText.isNotEmpty()) places.set (2, places[2] + " " + selectionText);
                u.choice ("drumwhere", cx + labW, yy + 72, cw, places, where, [this] (int i) { where = i; }, "Where hits are found and written");
            }
            yy += 96;
            // and go
            const int by = y + h - 18;
            const int tw = u.onoff ("drumreplace", x, by, replace, [this] { replace = ! replace; }, "On: the pads' old hits there go, and the new ones take their place");
            u.tx (x + tw + 6, by + 3, Ui::fit ("Replace those pads' old hits there", (w - tw - 6 - Ui::btnW ("Find the hits") - Ui::btnW ("Shuffle again") - 18) / 6), c.ink);
            int rx = x + w;
            BtnOpts go; go.icon = "search"; go.tip = "Find the hits and write them as flashes (one step to undo)"; go.act = [this] { find(); };
            rx -= Ui::btnW ("Find the hits"); u.btn ("drumfind", rx, by, "Find the hits", go);
            BtnOpts again; again.icon = "redo"; again.act = [this] { ++shuffle; find(); };
            again.tip = "Random: another pattern (the same settings), and write it";
            if (! anyRandom()) { again.dash = true; again.text = c.line; again.act = nullptr; again.tip = "Only with Random on a drum with two or more pads"; }
            rx -= 6 + Ui::btnW ("Shuffle again"); u.btn ("drumshuffle", rx, by, "Shuffle again", again);
        }
    };
}

//==============================================================================
// recording

double TimelinePage::recordGrid() const
{
    return gridQN > 0.0 ? gridQN : (gridQN < 0.0 ? 0.25 : juce::jmin (0.25, juce::jmax (0.0625, effectiveGrid())));
}

void TimelinePage::toggleRecording()
{
    if (recording) stopRecording(); else startRecording();
}

void TimelinePage::startRecording()
{
    auto& reaper = processor.getReaper();
    if (! connected || ! reaper.isConnected()) { say (problem.isNotEmpty() ? problem : reaper.problem()); return; }
    const auto t = reaper.transport();
    take.clear(); takeGhost.clear();
    recordFrom = t.playing ? t.playPosition : t.editCursor;
    loopChanged = false;
    if (loopRec)
        if (const auto* b = partAt (recordFrom + 1.0e-6))
        {
            reaper.getLoop (oldLoopStart, oldLoopEnd, oldRepeat);
            reaper.setLoop (b->start, b->end, true);
            loopChanged = true;
            recordFrom = b->start;
        }
    processor.setRecordingPresses (true);
    recording = true;
    wasPlaying = t.playing;
    if (! t.playing)
    {
        // a bar to count in
        const double bar = barAtOrBefore (data.grid, recordFrom - 1.0e-3);
        reaper.seek (bar < recordFrom - 1.0e-3 ? bar : juce::jmax (0.0, recordFrom - 2.0));
        reaper.play();
    }
    say ("Recording from bar " + barOf (recordFrom) + ": play the pads. Record again, or stop REAPER, to write the take.");
}

void TimelinePage::padPlayed (int pad, bool on)
{
    take.push_back ({ processor.getReaper().transport().playPosition, pad, on });
}

void TimelinePage::recordTick()
{
    if (! recording) return;
    // the take so far; the transport stopping ends it
    const auto t = processor.getReaper().transport();
    processor.popLivePresses (take);
    auto sorted = take;
    std::stable_sort (sorted.begin(), sorted.end(), [] (const LivePress& a, const LivePress& b) { return a.time < b.time; });
    takeGhost = takeToHits (sorted, data.grid, recordGrid(), quantizeRec, lanes.hits, recordFrom);
    holdToDownbeats (takeGhost, data.grid, padDownbeat);
    if (t.playing) wasPlaying = true;
    else if (wasPlaying) stopRecording();
}

void TimelinePage::stopRecording()
{
    if (! recording) return;
    auto& reaper = processor.getReaper();
    processor.setRecordingPresses (false);
    processor.popLivePresses (take);
    std::stable_sort (take.begin(), take.end(), [] (const LivePress& a, const LivePress& b) { return a.time < b.time; });
    recording = false;
    if (reaper.transport().playing) reaper.stop();
    if (loopChanged) reaper.setLoop (oldLoopStart, oldLoopEnd, oldRepeat);
    loopChanged = false;
    auto hits = takeToHits (take, data.grid, recordGrid(), quantizeRec, lanes.hits, recordFrom);
    holdToDownbeats (hits, data.grid, padDownbeat);
    takeGhost.clear(); take.clear();
    if (hits.empty()) { say ("Nothing recorded."); return; }
    EditPlan plan;
    plan.name = "Hedron: record " + juce::String ((int) hits.size()) + (hits.size() == 1 ? " hit" : " hits");
    for (const auto& h : hits) plan.add.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    commit (plan, true);
    say ("Recorded " + juce::String ((int) hits.size()) + (hits.size() == 1 ? " hit." : " hits.") + " Undo takes the whole take back.");
}

void TimelinePage::recordMenu (int x, int y)
{
    std::vector<MenuItem> m;
    MenuItem loop; loop.label = "Loop the part while recording"; loop.on = loopRec;
    loop.tip = "Record goes round the part at the cursor, so it can be played again and again";
    loop.act = [this] { loopRec = ! loopRec; sl::ui::uiSettings().setValue ("timelineLoopRec", loopRec); };
    m.push_back (loop);
    MenuItem q; q.label = "Quantize the take (Adaptive grid: 16ths)"; q.on = quantizeRec;
    q.tip = "The hits played go on the grid (else where they were played)";
    q.act = [this] { quantizeRec = ! quantizeRec; sl::ui::uiSettings().setValue ("timelineQuantizeRec", quantizeRec); };
    m.push_back (q);
    ui->menu (std::move (m), x, y, 0, 18);
}

//==============================================================================
// the Song menu

bool TimelinePage::songSpan (double at, double& start, double& end) const
{
    start = end = -1.0;
    for (const auto& m : data.markers) if (m.region && at >= m.time && at < m.end) { start = m.time; end = m.end; }
    if (start >= 0.0) return true;
    for (const auto& it : data.items) if (at >= it.start && at < it.end) { start = it.start; end = it.end; }
    return start >= 0.0;
}

void TimelinePage::nameTheMarks()
{
    if (! connected) { say (problem); return; }
    stale = true; refresh();
    const double at = playing ? playhead : editCursor;
    double start = 0.0, end = 0.0;
    if (! songSpan (at, start, end)) { say ("Put REAPER's cursor in a song (its region, or its item on the Hedron track) first."); return; }
    const auto marked = songMarkWords();
    if (marked.empty()) { say ("No markers in this song yet: press Mark and play it, pressing 1 to 5 where parts start."); return; }
    const int n = juce::jmin (26, (int) marked.size());
    std::vector<int> counts ((size_t) n, 0);
    for (const auto& m : data.markers)
        if (! m.region && m.time >= start - 1.0e-3 && m.time < end)
            for (int i = 0; i < n; ++i)
                if (parsePartMarker (m.name).key() == parsePartMarker (marked[(size_t) i]).key()) ++counts[(size_t) i];
    front.open (std::make_unique<NameMarksSheet> (front, std::vector<juce::String> (marked.begin(), marked.begin() + n), counts,
                                                 [this, marked, n, start, end, at] (int result, std::vector<juce::String> named)
    {
        EditPlan plan;
        plan.name = "Hedron: name the marks";
        for (int i = 0; i < n && i < (int) named.size(); ++i)
        {
            const auto now = named[(size_t) i].trim();
            if (now.isEmpty() || now == marked[(size_t) i]) continue;
            const auto key = parsePartMarker (marked[(size_t) i]).key();
            for (const auto& m : data.markers)
                if (! m.region && m.time >= start - 1.0e-3 && m.time < end && parsePartMarker (m.name).key() == key)
                    plan.markers.push_back (sl::renameMarker (m, now));
        }
        if (! plan.isEmpty()) processor.getReaper().applyEdit (plan, channel);
        stale = true;
        if (result == 1) { if (auto* old = classic()) old->buildPartsFromMarkers (at); }
        else say (plan.isEmpty() ? juce::String ("Nothing renamed.")
                                 : juce::String ((int) plan.markers.size()) + " markers renamed. Song > Parts from markers makes the parts from them.");
    }));
}

void TimelinePage::drumFlashes()
{
    auto* old = classic();
    if (old == nullptr) return;
    auto& reaper = processor.getReaper();
    if (! reaper.isConnected()) { say (reaper.problem()); return; }
    const auto tracks = reaper.audioTracks();
    if (tracks.empty()) { say ("No drums in the project yet: put the drum track (audio or MIDI) or the song on a track first."); return; }
    std::array<juce::String, kNumFlashes> names;
    std::array<bool, kNumFlashes> used {};
    processor.readShow ([&] (const Show& s)
    {
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
        {
            names[(size_t) i] = s.flashes[(size_t) i].name;
            used[(size_t) i] = ! s.flashes[(size_t) i].isEmpty();
        }
    });
    double a = 0.0, b = 0.0;
    reaper.getTimeSelection (a, b);
    const auto selected = b > a + 0.05 ? "(bar " + barOf (a) + " to " + barOf (b) + ")" : juce::String();
    front.open (std::make_unique<DrumSheet> (front, tracks, names, used, old->lastDrums, selected, [this] (const sl::ui::TimelinePage::DrumSettings& st)
    {
        if (auto* p = classic())
        {
            p->lastDrums = st;
            p->saveDrumSettings();
            p->flashesFromDrums (st);
            stale = true;
        }
    }));
}

void TimelinePage::drumFlashesAgain()
{
    auto* old = classic();
    if (old == nullptr) return;
    // as the old Timeline tab's H: nothing set yet, or the tracks it used are gone: the settings first
    if (! old->lastDrums.used) { drumFlashes(); return; }
    auto st = old->lastDrums;
    const auto tracks = processor.getReaper().audioTracks();
    const auto byName = std::find_if (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.name == st.trackName; });
    if (byName != tracks.end()) st.track = byName->index;
    else if (st.trackName.isNotEmpty() || std::none_of (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.index == st.track; }))
    {
        drumFlashes();
        return;
    }
    for (int d = 0; d < kDrumKinds; ++d)
    {
        if (st.kindTrackNames[(size_t) d].isEmpty()) continue;
        const auto own = std::find_if (tracks.begin(), tracks.end(), [&] (const ReaperBridge::AudioTrack& t) { return t.name == st.kindTrackNames[(size_t) d]; });
        if (own == tracks.end()) { drumFlashes(); return; }
        st.kindTracks[(size_t) d] = own->index;
    }
    double a = 0.0, b = 0.0;
    processor.getReaper().getTimeSelection (a, b);
    if (b > a + 0.05) st.where = 2;          // a time selection: that
    else if (st.where == 2) st.where = 0;    // none (any more): the song
    old->flashesFromDrums (st);
    stale = true;
}

void TimelinePage::makeStarterShow()
{
    auto* old = classic();
    if (old == nullptr) return;
    using From = sl::ui::TimelinePage::StarterFrom;
    const double at = playing ? playhead : editCursor;
    double start = 0.0, end = 0.0;
    // (no song there, not connected, still busy: the old tab says why)
    if (! connected || ! songSpan (at, start, end)) { old->makeStarterShow (at, From::Menu); stale = true; return; }
    juce::String songName = "the song";
    for (const auto& m : data.markers) if (m.region && std::abs (m.time - start) < 1.0e-3) songName = m.name;
    // what the song has already (parts, part markers) is replaced only when you say so
    int partMarks = 0, parts = 0;
    for (const auto& m : data.markers)
        if (! m.region && m.time >= start - 1.0e-3 && m.time < end && ! m.name.startsWith ("!") && m.name.trim().isNotEmpty()) ++partMarks;
    processor.readShow ([&] (const Show& s)
    {
        for (const auto& sg : s.songs) if (sg.name.equalsIgnoreCase (songName.trim())) parts = juce::jmax (parts, (int) sg.parts.size());
        for (const auto& it : data.items)
            if (it.start < end - 0.05 && it.end > start + 0.05)
                if (const int song = songOfItem (it, s); juce::isPositiveAndBelow (song, (int) s.songs.size())) parts = juce::jmax (parts, (int) s.songs[(size_t) song].parts.size());
    });
    if (parts == 0 && partMarks == 0) { old->makeStarterShow (at, From::Confirmed); stale = true; return; }
    juce::String what;
    if (parts > 0) what << parts << (parts == 1 ? " part" : " parts");
    if (partMarks > 0) what << (what.isEmpty() ? "" : " and ") << partMarks << (partMarks == 1 ? " marker" : " markers");
    front.ask ("Replace the light show?",
               songName + " has " + what + " already. A starter light show replaces its markers and parts with the ones Hedron finds in the audio "
               "(and its snare and big-hit flashes). Z takes it back.",
               { Answer { "Replace", "check", [this, at] { if (auto* p = classic()) { p->makeStarterShow (at, sl::ui::TimelinePage::StarterFrom::Confirmed); stale = true; } }, true },
                 Answer { "Keep", "close", {}, false } });
}

}
