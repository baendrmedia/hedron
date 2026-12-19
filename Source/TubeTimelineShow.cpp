// The Timeline page's Show lanes: one lane per MIDI track of the set (a Helix's presets, snapshots and footswitches
// as marks on the grid), the Count-ins lane, the Say lane and the songs' audio. Every edit is one undo step of the
// set; the sums are AppLogic's, the ones the old Timeline tab and the Changes sheet use.

#include "TubeTimeline.h"
#include "AudioOverview.h"
#include "AudioSpectrum.h"
#include "AppHost.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    /** An undo step's name: "Delete MIDI change", "Move count-ins", "Delete word"... or "<verb> show events". */
    juce::String showUndoName (const juce::String& verb, int changes, int counts, int said, int clips = 0)
    {
        const int kinds = (changes > 0) + (counts > 0) + (said > 0) + (clips > 0);
        if (kinds != 1) return verb + " show events";
        if (changes > 0) return verb + (changes == 1 ? " MIDI change" : " MIDI changes");
        if (counts > 0) return verb + (counts == 1 ? " count-in" : " count-ins");
        if (clips > 0) return verb + (clips == 1 ? " audio clip" : " audio clips");
        return verb + (said == 1 ? " word" : " words");
    }

    /** A button that has nothing to work with yet is drawn dashed and says why in its tip. It still takes the click:
        what is being typed is kept by that very click, and may be all it needed. */
    void verbButton (Ui& u, const std::string& id, int x, int y, const juce::String& label, const char* icon, bool can, std::function<void()> act, const juce::String& tip)
    {
        BtnOpts o; o.icon = icon; o.tip = tip; o.act = std::move (act);
        if (! can) { o.dash = true; o.text = u.c.line; }
        u.btn (id, x, y, label, o);
    }

    //==============================================================================
    /** The editor of one MIDI change: what it is, its number (a Helix preset as the device shows it, "02B"), its
        value; Send tries it on the device, Add or Apply keeps it, Delete takes it out. */
    struct MidiChangeSheet final : Sheet
    {
        TimelinePage& page; AppSession& session; Frontend& front;
        int track; HelixModel model; bool editing; MidiChange start;
        int what = kWhatProgram;
        juce::String number, value, status;
        bool statusBad = false, first = true;
        std::vector<int> whats;
        juce::StringArray whatNames;

        MidiChangeSheet (TimelinePage& p, AppSession& s, Frontend& f, const TimelinePage::MidiLane& lane, bool isEdit, const MidiChange& from)
            : page (p), session (s), front (f), track (lane.track), model (lane.model), editing (isEdit), start (from)
        {
            title = (editing ? "Change on " : "New change on ") + lane.name + ", bar " + page.barOf (start.time);
            width = 432; height = 162;
            if (model != HelixModel::None) { whats = { kWhatPreset, kWhatSnapshot, kWhatFootswitch }; whatNames = { "Preset", "Snapshot", "Footswitch" }; }
            for (int w : { kWhatProgram, kWhatControl, kWhatNote }) whats.push_back (w);
            whatNames.addArray ({ "Program change", "Control change", "Note" });
            midiChangeToFields (start, model, what, number, value);
            if (what == kWhatNote && value.getIntValue() < 1) value = "100";
        }

        MidiChange current() const
        {
            auto c = midiChangeFromFields (what, number, value, model);
            c.time = start.time;
            if (c.kind == MidiChange::Kind::Note && start.kind == MidiChange::Kind::Note && start.length > 0.0) c.length = start.length;
            return c;
        }
        juce::String wrong() const { return midiFieldsProblem (what, number, value, model); }

        void setWhat (int w)
        {
            // the number box means something else now: it starts where that kind starts
            if (w != what && (w >= kWhatPreset || what >= kWhatPreset))
                number = w == kWhatPreset && helixPresetName (0, model).isNotEmpty() ? "01A" : w >= kWhatSnapshot ? "1" : "0";
            if (w == kWhatNote && value.getIntValue() < 1) value = "100";
            what = w; status.clear();
        }

        void apply()
        {
            if (const auto why = wrong(); why.isNotEmpty()) { status = why; statusBad = true; return; }
            const auto c = current();
            const TimelinePage::MidiKey was { track, start }, now { track, c };
            if (editing && was == now && start.value == c.value) { front.closeSheet(); return; }   // as it was
            const auto why = page.editSet (editing ? "Change MIDI change" : "Add MIDI change", [&] (ShowSet& s)
            {
                return editing ? replaceMidiChange (s, track, start, c) : addMidiChangeAt (s, track, c);
            });
            if (why.isNotEmpty()) { status = why; statusBad = true; return; }
            page.pickOnly (&now, nullptr, nullptr);
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            if (first) { first = false; u.editNow ("chgnumber"); }
            const bool plain = what == kWhatControl || what == kWhatNote;
            const int nx = x + 6 + 132 + 6, nw = 162, vx = nx + nw + 6;
            u.tx (x + 6, y, "What", c.dim);
            u.tx (nx, y, Ui::fit (midiNumberCaption (what, model), nw / 6), c.dim);
            int cur = 0;
            for (int i = 0; i < (int) whats.size(); ++i) if (whats[(size_t) i] == what) cur = i;
            u.choice ("chgwhat", x + 6, y + 12, 132, whatNames, cur, [this] (int i) { if (juce::isPositiveAndBelow (i, (int) whats.size())) setWhat (whats[(size_t) i]); },
                      "What the change is: for a Helix its presets, snapshots and footswitches, or a plain program change, control change or note");
            FieldOpts n; n.maxChars = 6; n.tip = "Its number: a Helix preset as the device shows it (02B), else the program, controller or note";
            n.commit = [this] (const juce::String& t) { number = t.trim(); status.clear(); };
            bool typing = u.field ("chgnumber", nx, y + 12, nw, number, n);
            if (plain)
            {
                u.tx (vx, y, what == kWhatNote ? "Velocity" : "Value", c.dim);
                FieldOpts v; v.numeric = true; v.maxChars = 3; v.tip = what == kWhatNote ? "How hard the note is played, 1 to 127" : "The controller's value, 0 to 127";
                v.commit = [this] (const juce::String& t) { value = t.trim(); status.clear(); };
                typing = u.field ("chgvalue", vx, y + 12, juce::jmin (60, x + w - 6 - vx), value, v) || typing;
            }
            const auto problem = wrong();
            const int used = u.wrap (x + 6, y + 36, w - 12, problem.isNotEmpty() ? problem : midiChangeHint (what, current(), model), problem.isNotEmpty() ? c.bad : c.dim);
            if (status.isNotEmpty()) u.wrap (x + 6, y + 36 + used + 3, w - 12, status, statusBad ? c.bad : c.ink);
            const int by = y + h - 18;
            verbButton (u, "chgsend", x + 6, by, "Send", "play", typing || problem.isEmpty(), [this]
            {
                if (const auto why = wrong(); why.isNotEmpty()) { status = why; statusBad = true; return; }
                const auto& set = session.set();
                statusBad = false;
                status = ! juce::isPositiveAndBelow (track, (int) set.tracks.size()) ? juce::String ("That MIDI track isn't in the set any more.")
                                                                                     : sendMidiChangeNow (set.tracks[(size_t) track], current(), model, session.host.sendMidi);
            }, problem.isEmpty() ? juce::String ("Send it to the device right now, to see it react") : problem);
            int rx = x + w - 6;
            const juce::String ok = editing ? "Apply" : "Add";
            rx -= Ui::btnW (ok);
            verbButton (u, "chgok", rx, by, ok, "check", typing || problem.isEmpty(), [this] { apply(); },
                        problem.isNotEmpty() ? problem : editing ? juce::String ("Change the mark to what the boxes say (Return)") : juce::String ("Put the change here (Return)"));
            if (editing)
            {
                BtnOpts d; d.icon = "trash"; d.text = c.bad; d.tip = "Take the change out";
                d.act = [this]
                {
                    const auto why = page.editSet ("Delete MIDI change", [&] (ShowSet& s) { return removeMidiChanges (s, track, { start }); });
                    if (why.isNotEmpty()) { status = why; statusBad = true; return; }
                    page.pickOnly (nullptr, nullptr, nullptr);
                    front.closeSheet();
                };
                rx -= 6 + Ui::btnW ("Delete"); u.btn ("chgdelete", rx, by, "Delete", d);
            }
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() != juce::KeyPress::returnKey) return false;
            apply();
            return true;
        }
    };

    //==============================================================================
    /** The editor of one count-in: how many beats, and how it sounds. */
    struct CountInSheet final : Sheet
    {
        TimelinePage& page; Frontend& front;
        bool editing; CountIn start;
        juce::String beats, status;
        bool voice = false, first = true;

        CountInSheet (TimelinePage& p, Frontend& f, bool isEdit, const CountIn& from) : page (p), front (f), editing (isEdit), start (from)
        {
            title = (editing ? "Count-in at bar " : "New count-in at bar ") + page.barOf (start.time);
            width = 396; height = 150;
            beats = juce::String (start.beats); voice = start.voice;
        }
        CountIn current() const { auto c = start; c.beats = beats.getIntValue(); c.voice = voice; return c; }
        bool fine() const { const auto c = current(); return c.beats >= 1 && c.beats <= (c.voice ? 8 : 16); }

        void apply()
        {
            if (! fine()) { status = voice ? "The voice counts 1 to 8 beats." : "1 to 16 beats."; return; }
            const auto c = current();
            if (editing && c.beats == start.beats && c.voice == start.voice) { front.closeSheet(); return; }
            const auto why = page.editSet (editing ? "Change count-in" : "Add count-in", [&] (ShowSet& s) { return editing ? replaceCountIn (s, start, c) : addCountIn (s, c); });
            if (why.isNotEmpty()) { status = why; return; }
            page.pickOnly (nullptr, &c.time, nullptr);
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            if (first) { first = false; u.editNow ("cntbeats"); }
            u.tx (x + 6, y, "Beats", c.dim); u.tx (x + 78, y, "Sound", c.dim);
            FieldOpts b; b.numeric = true; b.maxChars = 2; b.tip = "How many beats it counts: 1 to 16, the voice 1 to 8";
            b.commit = [this] (const juce::String& t) { beats = t.trim(); status.clear(); };
            const bool typing = u.field ("cntbeats", x + 6, y + 12, 60, beats, b);
            BtnOpts o; o.on = ! voice; o.act = [this] { voice = false; status.clear(); }; o.tip = "Beeps: a short high beep on every beat, all the same, clear over the click";
            int bx = x + 78;
            bx += u.btn ("cntbeeps", bx, y + 12, "Beeps", o) + 3;
            BtnOpts v; v.on = voice; v.act = [this] { voice = true; status.clear(); }; v.tip = "The voice counts: one, two, three, four";
            u.btn ("cntvoice", bx, y + 12, "Voice", v);
            const auto now = current();
            const auto hint = ! fine() ? juce::String (voice ? "The voice counts 1 to 8 beats." : "1 to 16 beats.")
                                       : (voice ? "Says \"" + countInLabel (now).replace (" ", ", ") + "\" on the beats" : juce::String (now.beats) + " beeps,")
                                             + " on the Cues output (the spoken cues' volume). It plays with the metronome off too.";
            const int used = u.wrap (x + 6, y + 36, w - 12, hint, fine() ? c.dim : c.bad);
            if (status.isNotEmpty()) u.wrap (x + 6, y + 36 + used + 3, w - 12, status, c.bad);
            const int by = y + h - 18;
            int rx = x + w - 6;
            const juce::String ok = editing ? "Apply" : "Add";
            rx -= Ui::btnW (ok);
            verbButton (u, "cntok", rx, by, ok, "check", typing || fine(), [this] { apply(); }, fine() ? juce::String (editing ? "Keep these beats and this sound (Return)" : "Put the count-in here (Return)") : hint);
            if (editing)
            {
                BtnOpts d; d.icon = "trash"; d.text = c.bad; d.tip = "Take the count-in out";
                d.act = [this]
                {
                    const auto why = page.editSet ("Delete count-in", [&] (ShowSet& s) { return removeCountIns (s, { start }); });
                    if (why.isNotEmpty()) { status = why; return; }
                    page.pickOnly (nullptr, nullptr, nullptr);
                    front.closeSheet();
                };
                rx -= 6 + Ui::btnW ("Delete"); u.btn ("cntdelete", rx, by, "Delete", d);
            }
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() != juce::KeyPress::returnKey) return false;
            apply();
            return true;
        }
    };

    //==============================================================================
    /** The editor of a word on the Say lane. */
    struct SaySheet final : Sheet
    {
        TimelinePage& page; Frontend& front;
        bool editing; SpokenWord start;
        juce::String text, status;
        bool first = true;

        SaySheet (TimelinePage& p, Frontend& f, bool isEdit, const SpokenWord& from) : page (p), front (f), editing (isEdit), start (from), text (from.text)
        {
            title = (editing ? "Said at bar " : "Say something at bar ") + page.barOf (start.time);
            width = 396; height = 138;
        }

        void apply()
        {
            const SpokenWord w { start.time, text.trim() };
            if (w.text.isEmpty()) { status = "Type what is said first."; return; }
            if (editing && w.text == start.text) { front.closeSheet(); return; }
            const auto why = page.editSet (editing ? "Change word" : "Add word", [&] (ShowSet& s) { return editing ? replaceSpokenWord (s, start, w) : addSpokenWord (s, w); });
            if (why.isNotEmpty()) { status = why; return; }
            page.pickOnly (nullptr, nullptr, &w.time);
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            if (first) { first = false; u.editNow ("sayword"); }
            u.tx (x + 6, y, "Words", c.dim);
            FieldOpts o; o.maxChars = 40; o.hint = "Break"; o.tip = "What the voice says: a word or two";
            o.commit = [this] (const juce::String& t) { text = t.trim(); status.clear(); };
            const bool typing = u.field ("sayword", x + 6, y + 12, juce::jmin (246, w - 12), text, o);
            const int used = u.wrap (x + 6, y + 36, w - 12, "The computer's voice says it on the Cues output (made once, like the songs' names). A word or two: \"Break\", \"Chorus\", \"Stop\".", c.dim);
            if (status.isNotEmpty()) u.wrap (x + 6, y + 36 + used + 3, w - 12, status, c.bad);
            const int by = y + h - 18;
            int rx = x + w - 6;
            const juce::String ok = editing ? "Apply" : "Add";
            const bool can = typing || text.trim().isNotEmpty();
            rx -= Ui::btnW (ok);
            verbButton (u, "sayok", rx, by, ok, "check", can, [this] { apply(); }, can ? juce::String (editing ? "Keep these words (Return)" : "Have it said here (Return)") : juce::String ("Type what is said first"));
            if (editing)
            {
                BtnOpts d; d.icon = "trash"; d.text = c.bad; d.tip = "Take the word out";
                d.act = [this]
                {
                    const auto why = page.editSet ("Delete word", [&] (ShowSet& s) { return removeSpokenWords (s, { start }); });
                    if (why.isNotEmpty()) { status = why; return; }
                    page.pickOnly (nullptr, nullptr, nullptr);
                    front.closeSheet();
                };
                rx -= 6 + Ui::btnW ("Delete"); u.btn ("saydelete", rx, by, "Delete", d);
            }
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() != juce::KeyPress::returnKey) return false;
            apply();
            return true;
        }
    };
}

//==============================================================================
// where the marks are

std::vector<MidiMarkBox> TimelinePage::midiBoxes (int lane) const
{
    if (! juce::isPositiveAndBelow (lane, (int) midiLanes.size())) return {};
    const auto& l = midiLanes[(size_t) lane];
    std::vector<float> xs, longW, shortW;
    for (size_t i = 0; i < l.changes.size(); ++i)
    {
        xs.push_back ((float) tx (l.changes[i].time));
        longW.push_back ((float) (textWidth (l.longText[i]) + 6));
        shortW.push_back ((float) (textWidth (l.shortText[i]) + 6));
    }
    return layoutMidiMarks (xs, longW, shortW, 2, 3.0f);
}

int TimelinePage::midiMarkUnder (int lane, int x, int y) const
{
    const auto* r = findRow (Row::Midi, lane);
    if (r == nullptr || x < px0) return -1;
    return midiMarkAt (midiBoxes (lane), (float) x, y < rowTop (*r) + 15 ? 0 : 1, 2.0f);
}

int TimelinePage::countInAt (int x, bool* atEnd) const
{
    int best = -1;
    for (int i = 0; i < (int) countIns.size(); ++i)
    {
        const auto& b = countIns[(size_t) i];
        const int a = tx (b.count.time), e = juce::jmax (a + 6, tx (b.end));
        if (x >= a - 2 && x <= e + 2)
        {
            best = i;
            if (atEnd != nullptr) *atEnd = std::abs (x - e) <= 3 && e - a > 10;
        }
    }
    return best;
}

int TimelinePage::wordAt (int x) const
{
    int best = -1;
    for (int i = 0; i < (int) words.size(); ++i)
    {
        const int a = tx (words[(size_t) i].time);
        if (x >= a - 2 && x <= a + textWidth (words[(size_t) i].text) + 18) best = i;
    }
    return best;
}

int TimelinePage::clipAt (int lane, int x) const
{
    if (! juce::isPositiveAndBelow (lane, (int) audioLanes.size()) || x < px0) return -1;
    int best = -1;
    const auto& clips = audioLanes[(size_t) lane].clips;
    for (int i = 0; i < (int) clips.size(); ++i)
        if (x >= tx (clips[(size_t) i].clip.position) - 1 && x <= juce::jmax (tx (clips[(size_t) i].clip.position) + 2, tx (clips[(size_t) i].clip.position + clips[(size_t) i].clip.length)) + 1) best = i;
    return best;
}

//==============================================================================
void TimelinePage::drawShowLanes (Ui& u)
{
    auto& s = u.s; const auto& c = u.c;
    const int right = px0 + pw, bottom = bodyY + bodyH;
    const bool moving = gesture == Gesture::MidiMove && dragged && std::abs (moveDt) > 1.0e-9;
    const int shift = juce::roundToInt (moveDt * pps);
    auto& overviews = AudioOverviews::instance();
    const juce::String how = tool == Tool::Draw ? " (or click)" : "";

    // under the lanes, all the way down: the room below the last one, and the names (the middle button drags the view
    // along wherever it is pressed; the left one on the empty room is a click on nothing)
    {
        auto& under = u.region ("showbody", labelX, bodyY, right - labelX, bodyH);
        arm (under);
        under.down = [this, px0 = px0] (const Pointer& m, const juce::ModifierKeys& k) { if (m.x >= px0 || k.isMiddleButtonDown()) onDown (m, k); };
    }
    std::vector<std::function<void()>> edges;   // the lanes' lower edges, over everything (the next lane's name covered half of them)

    for (int ri = 0; ri < (int) rows.size(); ++ri)
    {
        const auto& r = rows[(size_t) ri];
        const int top = rowTop (r);
        if (top + r.h <= bodyY || top >= bottom) continue;
        const int vy = juce::jmax (top, bodyY), vh = juce::jmin (top + r.h, bottom) - vy;
        const auto laneId = "lane:" + r.name.toStdString();
        auto erasing = [&] (int mark) { return std::find (midiErase.begin(), midiErase.end(), std::make_pair (ri, mark)) != midiErase.end(); };
        /** A mark's own region, so the bottom line says what it is; the pointer does the same on it as on its lane. */
        auto markRegion = [&] (const std::string& rid, int x0, int y0, int w0, int h0, const juce::String& tip, Region::Cursor cursor = Region::arrow)
        {
            const int a = juce::jmax (x0, px0), b = juce::jmin (x0 + w0, right), ya = juce::jmax (y0, bodyY), yb = juce::jmin (y0 + h0, bottom);
            if (b - a < 1 || yb - ya < 1) return;
            auto& reg = u.region (rid, a, ya, b - a, yb - ya);
            arm (reg); reg.tip = tip; reg.cursor = cursor;
        };

        // the lane's name and what it is, on the left
        s.clip (labelX, bodyY, right - labelX, bodyH);
        if (ri > 0) s.dots (labelX, top, right - labelX, 1, c.line);
        s.unclip();
        s.clip (labelX, vy, labelW - 2, vh);
        const int chars = (labelW - 6) / 6;
        juce::String labelTip;
        if (r.kind == Row::Midi)
        {
            const auto& lane = midiLanes[(size_t) r.index];
            juce::String under = lane.device.isNotEmpty() ? lane.device : juce::String ("no device yet");
            if (lane.channel > 0) under << ", ch " << lane.channel;
            u.tx (labelX + 3, top + 3, Ui::fit (lane.name + (lane.muted ? " (muted)" : ""), chars), lane.muted ? c.dim : c.hi);
            u.tx (labelX + 3, top + 15, Ui::fit (under, chars), c.dim);
            labelTip = lane.trackName + ": sends to " + (lane.device.isNotEmpty() ? lane.device : juce::String ("no device yet (pick it on the Set page)"))
                       + (lane.channel > 0 ? ", channel " + juce::String (lane.channel) : juce::String()) + ".";
            if (std::abs (lane.playOffset) > 0.0005)
                labelTip << " Its changes go out " << juce::roundToInt (std::abs (lane.playOffset) * 1000.0) << " ms " << (lane.playOffset < 0.0 ? "early" : "late") << "; here they show on the grid, where they're written.";
            labelTip << " Double-click the lane to add a change" << how << ".";
        }
        else if (r.kind == Row::Counts)
        {
            u.tx (labelX + 3, top + 3, "Count-ins", c.hi);
            labelTip = "Extra count-ins inside songs (before a break, after a stop): beeps or the voice counting, on the Cues output, in time with the tempo. Double-click the lane to add one" + how + ".";
        }
        else if (r.kind == Row::Say)
        {
            u.tx (labelX + 3, top + 3, "Say", c.hi);
            labelTip = "Words said at a moment of a song (\"Break\", \"Chorus\", \"Stop\"): the computer's voice, on the Cues output. Double-click the lane to add one" + how + ".";
        }
        else
        {
            const auto& lane = audioLanes[(size_t) r.index];
            u.tx (labelX + 3, top + 3, Ui::fit (lane.name, chars), c.hi);
            if (! lane.role.equalsIgnoreCase (lane.name)) u.tx (labelX + 3, top + 15, Ui::fit (lane.role, chars), c.dim);
            labelTip = lane.name + " (" + lane.role + "). Drag a clip to move it on the grid (Alt: freely), right-click it for its menu. Alt + wheel: taller or shorter.";
        }
        s.unclip();
        u.region ("lanename:" + r.name.toStdString(), labelX, vy, labelW - 1, vh).tip = labelTip;
        if (r.kind == Row::Audio && top + r.h - 3 >= bodyY && top + r.h + 3 <= bottom + 3)
            edges.push_back ([this, &u, i = r.index, ey = top + r.h - 3, labelX = labelX, labelW = labelW]
            {
                // its lower edge, under the name: all the audio lanes taller or shorter (the edge
                // stays under the pointer: every lane above it grows too)
                auto& edge = u.region ("laneedge" + std::to_string (i), labelX, ey, labelW - 1, 6);
                edge.cursor = Region::ns;
                edge.tip = "Drag for taller or shorter audio tracks (or Alt + wheel); double-click: the usual height";
                edge.down = [this, i] (const Pointer& m, const juce::ModifierKeys&) { audioHFrom = audioH; audioHLane = i; audioHDownY = m.y; };
                edge.drag = [this] (const Pointer& m, const juce::ModifierKeys&) { setAudioHeight (audioHFrom + (m.y - audioHDownY) / (audioHLane + 1)); };
                edge.dbl = [this] { setAudioHeight (usualAudioH); };
            });

        // the lane itself, then its marks over it
        {
            auto& reg = u.region (laneId, px0, vy, pw, vh);
            arm (reg);
            if (tool == Tool::Draw && r.kind != Row::Audio) reg.cursor = Region::cross;
            reg.tip = r.kind == Row::Midi ? r.name + ": double-click to add a change" + how + "; drag a mark to move it, Delete takes it out"
                    : r.kind == Row::Counts ? "Count-ins: double-click to add one" + how + ", on a bar (Alt: on the grid); drag its end for more or fewer beats"
                    : r.kind == Row::Say ? "Say: double-click to have a word said here" + how
                    : r.name + ": drag a clip to move it (Alt: freely), Shift-click to pick more, right-click for its menu";
        }
        s.clip (px0, vy, pw, vh);
        if (r.kind == Row::Midi)
        {
            const auto& lane = midiLanes[(size_t) r.index];
            const auto boxes = midiBoxes (r.index);
            auto drawMark = [&] (const MidiMarkBox& b, size_t m, int dx, bool faint, bool picked, bool ghost)
            {
                const auto& ch = lane.changes[m];
                const Px col = faint ? c.line : ch.kind == MidiChange::Kind::Program ? c.hi
                               : (ch.kind == MidiChange::Kind::Control && lane.model != HelixModel::None && ch.number == kHelixSnapshotCC) ? c.ink : c.dim;
                const int bx = (int) b.x + dx;
                s.vline (bx, top + 2, 26, col);
                if (b.labelled)
                {
                    const int by = top + 3 + b.row * 12, bw = (int) (b.right - b.x);
                    if (ghost) s.frame (bx, by, bw, 12, c.ink, 0, true);
                    else s.fill (bx + 1, by, bw - 1, 12, picked ? c.sel : c.well);
                    u.tx (bx + 3, by, b.shortForm ? lane.shortText[m] : lane.longText[m], picked && ! ghost ? c.on : col);
                }
                else
                {
                    // no room for its words: a block under the tick says there's more (the bottom line has it)
                    s.fill (bx - 1, top + 25, 3, 3, col);
                    if (picked) s.frame (bx - 2, top + 1, 5, 28, c.hi);
                }
            };
            for (size_t m = 0; m < lane.changes.size(); ++m)
            {
                const auto& b = boxes[m];
                if (b.right < (float) (px0 - 3) || b.x > (float) (right + 3)) continue;
                const bool picked = ! midiSelection.empty() && isMidiPicked ({ lane.track, lane.changes[m] });
                drawMark (b, m, 0, erasing ((int) m) || (moving && picked), picked && ! moving, false);
                const auto& ch = lane.changes[m];
                markRegion ("mark" + std::to_string (r.index) + "_" + std::to_string (m), b.labelled ? (int) b.x : (int) b.x - 2, b.labelled ? top + 3 + b.row * 12 : top + 2,
                            b.labelled ? (int) (b.right - b.x) : 5, b.labelled ? 12 : 26,
                            midiChangeText (ch, lane.model) + ", bar " + barOf (ch.time) + ": double-click to change it or send it, drag to move it; Delete takes it out");
            }
            if (moving)
                for (size_t m = 0; m < lane.changes.size(); ++m)
                    if (isMidiPicked ({ lane.track, lane.changes[m] })) drawMark (boxes[m], m, shift, false, false, true);
        }
        else if (r.kind == Row::Counts)
        {
            auto drawBlock = [&] (const CountBlock& b, const std::vector<double>& beats, double end, const juce::String& label, int dx, bool faint, bool picked, bool ghost)
            {
                const int a = tx (b.count.time) + dx, e = juce::jmax (a + 6, tx (end) + dx);
                const Px col = faint ? c.line : picked && ! ghost ? c.on : c.ink;
                if (ghost) s.frame (a, top + 3, e - a, 12, c.ink, 0, true);
                else s.fill (a, top + 3, e - a, 12, picked ? c.sel : c.well);
                s.fill (a, top + 3, 2, 12, faint ? c.line : c.hi);
                const double beatPx = beats.size() > 1 ? (beats[1] - beats[0]) * pps : 999.0;
                for (size_t k = 0; k < beats.size() && beats[k] < end - 1.0e-6; ++k)
                {
                    const int bx = tx (beats[k]) + dx;
                    if (k > 0) s.vline (bx, top + 11, 4, faint ? c.line : c.dim);
                    if (b.count.voice && beatPx >= 12.0) u.tx (bx + 3, top + 3, juce::String ((int) k + 1), col);
                }
                if (! b.count.voice || beatPx < 12.0)
                    if (const int room = (e - a - 5) / 6; room >= 1) u.tx (a + 4, top + 3, Ui::fit (label, room), col);
            };
            for (int i = 0; i < (int) countIns.size(); ++i)
            {
                const auto& b = countIns[(size_t) i];
                const int a = tx (b.count.time), e = juce::jmax (a + 6, tx (b.end));
                if (e < px0 - 60 || a > right + 60) continue;
                const bool picked = isCountPicked (b.count.time);
                if (gesture == Gesture::CountResize && i == downMark)
                {
                    // its new length while its end is dragged
                    const double step = b.beats.size() > 1 ? b.beats[1] - b.beats[0] : (b.end - b.count.time);
                    std::vector<double> beats;
                    for (int k = 0; k < countResizeBeats; ++k) beats.push_back (b.count.time + step * k);
                    drawBlock (b, beats, beats.back() + step, countInLabel ({ b.count.time, countResizeBeats, b.count.voice }), 0, false, true, true);
                }
                else
                {
                    drawBlock (b, b.beats, b.end, b.label, 0, erasing (i) || (moving && picked), picked && ! moving, false);
                    if (moving && picked) drawBlock (b, b.beats, b.end, b.label, shift, false, false, true);
                }
                markRegion (id ("count", i), a, top + 3, e - a - 3, 12,
                            "Count-in: " + (b.count.voice ? "the voice says " + countInLabel (b.count).replace (" ", ", ") : countInLabel (b.count)) + ", from bar " + barOf (b.count.time)
                                + ": double-click to change it, drag to move it, drag its end for more or fewer beats");
                if (e - a > 10) markRegion (id ("countend", i), e - 3, top + 3, 6, 12, "Drag for more or fewer beats", Region::ew);
            }
        }
        else if (r.kind == Row::Say)
        {
            auto drawWord = [&] (const SpokenWord& wd, int dx, bool faint, bool picked, bool ghost)
            {
                const int a = tx (wd.time) + dx, bw = textWidth (wd.text) + 18;
                s.vline (a, top + 2, 14, faint ? c.line : c.ink);
                if (ghost) s.frame (a, top + 3, bw, 12, c.ink, 0, true);
                else s.fill (a + 1, top + 3, bw - 1, 12, picked ? c.sel : c.well);
                u.tx (a + 3, top + 3, "\"" + wd.text + "\"", faint ? c.line : picked && ! ghost ? c.on : c.ink);
            };
            for (int i = 0; i < (int) words.size(); ++i)
            {
                const auto& wd = words[(size_t) i];
                const int a = tx (wd.time), bw = textWidth (wd.text) + 18;
                if (a + bw < px0 || a > right) continue;
                const bool picked = isSayPicked (wd.time);
                drawWord (wd, 0, erasing (i) || (moving && picked), picked && ! moving, false);
                if (moving && picked) drawWord (wd, shift, false, false, true);
                markRegion (id ("word", i), a, top + 3, bw, 12, "Says \"" + wd.text + "\" at bar " + barOf (wd.time) + ": double-click to change it, drag to move it; Delete takes it out");
            }
        }
        else
        {
            const auto& lane = audioLanes[(size_t) r.index];
            auto drawClip = [&] (const AudioLane::Clip& cl, int dx, bool faint, bool picked, bool ghost)
            {
                const int a = tx (cl.clip.position) + dx, e = juce::jmax (a + 3, tx (cl.clip.position + cl.clip.length) + dx);
                if (e < px0 || a > right) return;
                if (ghost) { s.frame (a, top + 1, e - a, r.h - 2, c.ink, 0, true); return; }
                const int from = juce::jmax (a + 1, px0), wide = juce::jmin (e - 1, right) - from, mid = top + 13 + (r.h - 15) / 2, half = juce::jmax (4, (r.h - 16) / 2);
                const double fileFrom = cl.clip.offset + (xt (from - dx) - cl.clip.position) * cl.clip.rate, perPixel = cl.clip.rate / pps;
                // its sound: as a spectrogram, or as the loudest sample under every column of pixels, from the middle up and down
                const int fine = plainLook() ? 2 : 1;
                if (auto img = spectrogram && wide > 0 ? spectrumOf (cl.file, fileFrom, perPixel / fine, wide * fine, cl.clip.loop) : nullptr; img != nullptr)
                    s.image (from, top + 13, wide, r.h - 15, img);
                else if (auto ov = overviews.get (cl.file); ov != nullptr)
                    s.wave (from, mid, wide, half, faint ? c.faint : picked ? c.ink : c.dim, faint ? c.faint : c.line, [&] (float f0, float f1)
                    {
                        return ov->peakBetween (fileFrom + (double) f0 * perPixel, fileFrom + (double) f1 * perPixel, cl.clip.loop);
                    });
                s.frame (a, top + 1, e - a, r.h - 2, faint ? c.faint : picked ? c.hi : c.line);
                // its name in the strip along the top (it stays in sight while the clip's start is off to the left)
                const int lx = juce::jmax (a + 1, px0 + 1), n = juce::jmin (cl.label.length(), (e - lx - 4) / 6);
                if (picked) s.fill (a + 1, top + 2, e - a - 2, 12, c.sel);
                if (n >= 2) u.tx (lx + 2, top + 2, Ui::fit (cl.label, n), faint ? c.line : picked ? c.on : c.ink);
            };
            for (int i = 0; i < (int) lane.clips.size(); ++i)
            {
                const auto& cl = lane.clips[(size_t) i];
                const bool picked = ! clipSelection.empty() && isClipPicked (keyOf (lane.track, cl.clip));
                drawClip (cl, 0, moving && picked, picked && ! moving, false);
                if (moving && picked) drawClip (cl, shift, false, false, true);
                juce::String tip = cl.label + " (" + cl.file.getFileName() + "), from bar " + barOf (cl.clip.position) + ", " + timeText (cl.clip.length) + " long";
                if (cl.clip.offset > 0.0005) tip << ", " << juce::String (cl.clip.offset, 2) << " s into the file";
                if (auto ov = overviews.get (cl.file); ov != nullptr && ov->firstSound >= 0.0)
                    if (const double quiet = clipSilence (cl.clip, ov->firstSound); quiet > 0.05)
                        tip << ". Its sound starts " << juce::String (quiet, 1) << " s after the clip does: right-click, Start at its first sound";
                const int a = tx (cl.clip.position), e = juce::jmax (a + 3, tx (cl.clip.position + cl.clip.length));
                markRegion ("clip" + std::to_string (lane.track) + "_" + std::to_string (i), a, top + 1, e - a, r.h - 2, tip + ". Drag to move it (Alt: freely), right-click for its menu");
            }
        }
        s.unclip();
    }
    if (gesture == Gesture::MidiMarquee && dragged && ! marquee.isEmpty())
        s.frame (marquee.getX(), marquee.getY(), marquee.getWidth(), marquee.getHeight(), c.acc, 0, true);
    for (const auto& e : edges) e();
}

//==============================================================================
// the audio lanes

void TimelinePage::setAudioHeight (int h)
{
    audioH = juce::jlimit (minAudioH, maxAudioH, h);
    sl::ui::uiSettings().setValue ("tubeTimelineAudioHeight", audioH);
}

std::shared_ptr<const juce::Image> TimelinePage::spectrumOf (const juce::File& file, double fileFrom, double filePerColumn, int columns, bool looped)
{
    const auto key = file.getFullPathName() + "|" + juce::String (fileFrom, 3) + "|" + juce::String (filePerColumn, 7) + "|" + juce::String (columns) + (looped ? "|loop" : "");
    if (const auto it = spectra.find (key); it != spectra.end()) return it->second;
    const auto spectrum = AudioSpectra::instance().get (file);   // (made in the background: the waveform until then)
    if (spectrum == nullptr) return nullptr;
    // from nothing over a dim red-brown and amber to nearly white, every step lighter than the one before (so it reads
    // without the colors too), or in the theme's one color
    static const auto ramp = []
    {
        juce::ColourGradient g;
        g.addColour (0.0, juce::Colour (0x00000000)); g.addColour (0.18, juce::Colour (0x803a1605)); g.addColour (0.45, juce::Colour (0xff8a3a08));
        g.addColour (0.70, juce::Colour (0xffff9a10)); g.addColour (0.88, juce::Colour (0xffffd777)); g.addColour (1.0, juce::Colour (0xfffffaf0));
        std::array<juce::Colour, 256> t;
        for (int i = 0; i < 256; ++i) t[(size_t) i] = g.getColourAtPosition (i / 255.0);
        return t;
    }();
    const int rows = AudioSpectrum::bands;
    juce::Image img (juce::Image::ARGB, columns, rows, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData px (img, juce::Image::BitmapData::writeOnly);
        for (int x = 0; x < columns; ++x)
        {
            const double a = fileFrom + x * filePerColumn;
            for (int band = 0; band < rows; ++band)
                px.setPixelColour (x, rows - 1 - band, ramp[spectrum->loudestBetween (a, a + filePerColumn, band, looped)]);
        }
    }
    if (spectra.size() > 60) spectra.clear();   // (what was on screen a while ago)
    return spectra[key] = std::make_shared<const juce::Image> (img);
}

//==============================================================================
void TimelinePage::showDown (const Pointer& m, const juce::ModifierKeys& k)
{
    selection.clear(); partSelection.clear();
    const int ri = rowAt (m.y);
    if (ri < 0 || m.x < px0) return;
    const auto& r = rows[(size_t) ri];
    const bool free = k.isAltDown(), shift = k.isShiftDown();
    downLaneRow = ri; downMark = -1;
    auto startMarquee = [&]
    {
        gesture = Gesture::MidiMarquee;
        midiSelectionAtDown = shift ? midiSelection : std::vector<MidiKey>();
        countSelectionAtDown = shift ? countSelection : std::vector<double>();
        saySelectionAtDown = shift ? saySelection : std::vector<double>();
        clipSelectionAtDown = shift ? clipSelection : std::vector<ClipKey>();
        midiSelection = midiSelectionAtDown; countSelection = countSelectionAtDown; saySelection = saySelectionAtDown; clipSelection = clipSelectionAtDown;
    };
    if (r.kind == Row::Audio)
    {
        // the audio lanes: pick and move clips
        const auto& lane = audioLanes[(size_t) r.index];
        const int ci = clipAt (r.index, m.x);
        downMark = ci;
        if (tool == Tool::Erase) { if (ci >= 0) say ("The eraser leaves audio alone: drag a clip to move it, right-click it for its menu."); return; }
        if (ci >= 0)
        {
            const auto key = keyOf (lane.track, lane.clips[(size_t) ci].clip);
            if (shift)
            {
                if (isClipPicked (key)) clipSelection.erase (std::find (clipSelection.begin(), clipSelection.end(), key)); else clipSelection.push_back (key);
                return;
            }
            if (! isClipPicked (key)) { clearPicks(); clipSelection = { key }; }
            moveAnchor = key.position;
            gesture = Gesture::MidiMove;
            return;
        }
        if (tool == Tool::Select) startMarquee();
        return;
    }
    int mark = -1;
    bool atEnd = false;
    if (r.kind == Row::Counts) mark = countInAt (m.x, &atEnd);
    else if (r.kind == Row::Say) mark = wordAt (m.x);
    else mark = midiMarkUnder (r.index, m.x, m.y);
    downMark = mark;
    if (tool == Tool::Erase)
    {
        gesture = Gesture::MidiErase;
        if (mark >= 0) midiErase.push_back ({ ri, mark });
        return;
    }
    if (mark >= 0)
    {
        if (r.kind == Row::Counts)
        {
            const double t = countIns[(size_t) mark].count.time;
            if (atEnd && ! shift)
            {
                gesture = Gesture::CountResize;
                clearPicks(); countSelection = { t };
                countResizeBeats = countIns[(size_t) mark].count.beats;
                return;
            }
            if (shift)
            {
                if (isCountPicked (t)) std::erase_if (countSelection, [t] (double q) { return std::abs (q - t) < 1.0e-6; }); else countSelection.push_back (t);
                return;
            }
            if (! isCountPicked (t)) { clearPicks(); countSelection = { t }; }
            moveAnchor = t;
        }
        else if (r.kind == Row::Say)
        {
            const double t = words[(size_t) mark].time;
            if (shift)
            {
                if (isSayPicked (t)) std::erase_if (saySelection, [t] (double q) { return std::abs (q - t) < 1.0e-6; }); else saySelection.push_back (t);
                return;
            }
            if (! isSayPicked (t)) { clearPicks(); saySelection = { t }; }
            moveAnchor = t;
        }
        else
        {
            const MidiKey key { midiLanes[(size_t) r.index].track, midiLanes[(size_t) r.index].changes[(size_t) mark] };
            if (shift)
            {
                if (isMidiPicked (key)) midiSelection.erase (std::find (midiSelection.begin(), midiSelection.end(), key)); else midiSelection.push_back (key);
                return;
            }
            if (! isMidiPicked (key)) { clearPicks(); midiSelection = { key }; }
            moveAnchor = key.change.time;
        }
        gesture = Gesture::MidiMove;
        return;
    }
    if (tool == Tool::Select) { startMarquee(); return; }
    // Draw: something new here; count-ins go on the bars
    clearPicks();
    gesture = Gesture::MidiAdd;
    addAt = r.kind == Row::Counts ? (free ? snapNearest (downTime, false) : snapToGrid (data.grid, -1.0, downTime)) : snapNearest (downTime, free);
}

void TimelinePage::showDrag (const Pointer& m, const juce::ModifierKeys& k)
{
    const bool free = k.isAltDown();
    const double t = xt (m.x);
    switch (gesture)
    {
        case Gesture::MidiMove:
            if (dragged) moveDt = snapNearest (moveAnchor + (t - downTime), free) - moveAnchor;
            break;
        case Gesture::CountResize:
            if (juce::isPositiveAndBelow (downMark, (int) countIns.size()))
            {
                const auto& b = countIns[(size_t) downMark];
                const double step = b.beats.size() > 1 ? b.beats[1] - b.beats[0] : 0.5;
                countResizeBeats = juce::jlimit (1, b.count.voice ? 8 : 16, (int) std::lround ((t - b.count.time) / juce::jmax (0.01, step)));
            }
            break;
        case Gesture::MidiErase:
            if (const int ri = rowAt (m.y); ri >= 0)
            {
                const auto& r = rows[(size_t) ri];
                const int mark = r.kind == Row::Counts ? countInAt (m.x) : r.kind == Row::Say ? wordAt (m.x) : r.kind == Row::Midi ? midiMarkUnder (r.index, m.x, m.y) : -1;
                if (mark >= 0 && std::find (midiErase.begin(), midiErase.end(), std::make_pair (ri, mark)) == midiErase.end()) midiErase.push_back ({ ri, mark });
            }
            break;
        case Gesture::MidiMarquee:
        {
            if (! dragged) break;
            marquee = juce::Rectangle<int>::leftTopRightBottom (juce::jmin (downX, m.x), juce::jmin (downY, m.y), juce::jmax (downX, m.x), juce::jmax (downY, m.y))
                          .getIntersection ({ px0, bodyY, pw, bodyH });
            midiSelection = midiSelectionAtDown; countSelection = countSelectionAtDown; saySelection = saySelectionAtDown; clipSelection = clipSelectionAtDown;
            const double a = xt (marquee.getX()), b = xt (marquee.getRight());
            for (const auto& r : rows)
            {
                const int top = rowTop (r);
                if (marquee.getBottom() < top || marquee.getY() > top + r.h) continue;
                if (r.kind == Row::Audio)
                {
                    const auto& lane = audioLanes[(size_t) r.index];
                    for (const auto& cl : lane.clips)
                        if (cl.clip.position + cl.clip.length > a && cl.clip.position < b)
                            if (const auto key = keyOf (lane.track, cl.clip); ! isClipPicked (key)) clipSelection.push_back (key);
                }
                else if (r.kind == Row::Say) { for (const auto& wd : words) if (wd.time >= a && wd.time <= b && ! isSayPicked (wd.time)) saySelection.push_back (wd.time); }
                else if (r.kind == Row::Counts) { for (const auto& cb : countIns) if (cb.end > a && cb.count.time < b && ! isCountPicked (cb.count.time)) countSelection.push_back (cb.count.time); }
                else if (r.kind == Row::Midi)
                {
                    const auto& lane = midiLanes[(size_t) r.index];
                    for (const auto& ch : lane.changes) if (ch.time >= a && ch.time <= b && ! isMidiPicked ({ lane.track, ch })) midiSelection.push_back ({ lane.track, ch });
                }
            }
            break;
        }
        case Gesture::None: case Gesture::Seek: case Gesture::TimeSelect: case Gesture::PadPress: case Gesture::Pan: case Gesture::HitMenu: case Gesture::ClipMenu: case Gesture::PartSelect: case Gesture::PartMove:
        case Gesture::PartFade: case Gesture::Marquee: case Gesture::Move: case Gesture::Resize: case Gesture::DrawNew: case Gesture::Paint: case Gesture::Erase: case Gesture::MidiAdd:
            break;
    }
}

void TimelinePage::eraseMarks (const std::vector<std::pair<int, int>>& marks)
{
    std::map<int, std::vector<MidiChange>> byTrack;
    std::vector<CountIn> counts;
    std::vector<SpokenWord> said;
    int changes = 0;
    for (const auto& [ri, mark] : marks)
    {
        if (! juce::isPositiveAndBelow (ri, (int) rows.size())) continue;
        const auto& r = rows[(size_t) ri];
        if (r.kind == Row::Counts) { if (juce::isPositiveAndBelow (mark, (int) countIns.size())) counts.push_back (countIns[(size_t) mark].count); }
        else if (r.kind == Row::Say) { if (juce::isPositiveAndBelow (mark, (int) words.size())) said.push_back (words[(size_t) mark]); }
        else if (r.kind == Row::Midi)
        {
            const auto& l = midiLanes[(size_t) r.index];
            if (juce::isPositiveAndBelow (mark, (int) l.changes.size())) { byTrack[l.track].push_back (l.changes[(size_t) mark]); ++changes; }
        }
    }
    if (changes + (int) counts.size() + (int) said.size() == 0) return;
    const auto why = editSet (showUndoName ("Delete", changes, (int) counts.size(), (int) said.size()), [&] (ShowSet& s)
    {
        for (const auto& [track, list] : byTrack)
            if (auto p = removeMidiChanges (s, track, list); p.isNotEmpty()) return p;
        if (auto p = removeCountIns (s, counts); p.isNotEmpty()) return p;
        return removeSpokenWords (s, said);
    });
    if (why.isNotEmpty()) say (why);
    midiSelection.clear(); countSelection.clear(); saySelection.clear(); clipSelection.clear();
}

void TimelinePage::showUp()
{
    switch (gesture)
    {
        case Gesture::MidiMove:
            if (dragged && std::abs (moveDt) > 1.0e-9) moveShowPicks (moveDt);
            else if (! dragged && tool == Tool::Select && ! mods.isShiftDown() && juce::isPositiveAndBelow (downLaneRow, (int) rows.size()) && downMark >= 0)
            {
                // a click on one of several picked: only it
                const auto& r = rows[(size_t) downLaneRow];
                if (r.kind == Row::Audio && juce::isPositiveAndBelow (downMark, (int) audioLanes[(size_t) r.index].clips.size()))
                { clearPicks(); clipSelection = { keyOf (audioLanes[(size_t) r.index].track, audioLanes[(size_t) r.index].clips[(size_t) downMark].clip) }; }
                else if (r.kind == Row::Counts && juce::isPositiveAndBelow (downMark, (int) countIns.size())) { clearPicks(); countSelection = { countIns[(size_t) downMark].count.time }; }
                else if (r.kind == Row::Say && juce::isPositiveAndBelow (downMark, (int) words.size())) { clearPicks(); saySelection = { words[(size_t) downMark].time }; }
                else if (r.kind == Row::Midi && juce::isPositiveAndBelow (downMark, (int) midiLanes[(size_t) r.index].changes.size()))
                { clearPicks(); midiSelection = { { midiLanes[(size_t) r.index].track, midiLanes[(size_t) r.index].changes[(size_t) downMark] } }; }
            }
            break;
        case Gesture::CountResize:
            if (juce::isPositiveAndBelow (downMark, (int) countIns.size()) && countResizeBeats != countIns[(size_t) downMark].count.beats)
            {
                const auto old = countIns[(size_t) downMark].count;
                auto now = old;
                now.beats = countResizeBeats;
                const auto why = editSet ("Count-in length", [&] (ShowSet& s) { return replaceCountIn (s, old, now); });
                say (why.isNotEmpty() ? why : "Count-in: " + countInLabel (now) + ".");
            }
            break;
        case Gesture::MidiErase:
            eraseMarks (midiErase);
            break;
        case Gesture::MidiAdd:
            // the editor opens in a moment: a second click makes it a double-click, which opens it itself
            if (! dragged && juce::isPositiveAndBelow (downLaneRow, (int) rows.size())) { pendingAddRow = downLaneRow; pendingAddAt = addAt; pendingAddWhen = ui->now + 0.4; }
            break;
        case Gesture::MidiMarquee:
            if (showPickCount() > 1) say (juce::String (showPickCount()) + " picked: drag one to move them all, Delete takes them out (Esc lets go).");
            break;
        case Gesture::None: case Gesture::Seek: case Gesture::TimeSelect: case Gesture::PadPress: case Gesture::Pan: case Gesture::HitMenu: case Gesture::ClipMenu: case Gesture::PartSelect: case Gesture::PartMove:
        case Gesture::PartFade: case Gesture::Marquee: case Gesture::Move: case Gesture::Resize: case Gesture::DrawNew: case Gesture::Paint: case Gesture::Erase:
            break;
    }
}

void TimelinePage::showDbl (int x, int y)
{
    const int ri = rowAt (y);
    if (ri < 0) return;
    const auto& r = rows[(size_t) ri];
    const double t = xt (x);
    const bool free = mods.isAltDown();
    if (r.kind == Row::Counts) { const int mark = countInAt (x); openCountInEditor (mark, free ? snapNearest (t, false) : snapToGrid (data.grid, -1.0, t)); }
    else if (r.kind == Row::Say) { const int mark = wordAt (x); openSayEditor (mark, mark >= 0 ? words[(size_t) mark].time : snapNearest (t, free)); }
    else if (r.kind == Row::Midi)
    {
        const int mark = midiMarkUnder (r.index, x, y);
        openMidiEditor (r.index, mark, mark >= 0 ? midiLanes[(size_t) r.index].changes[(size_t) mark].time : snapNearest (t, free));
    }
}

void TimelinePage::showContext (int x, int y)
{
    const int ri = rowAt (y);
    if (ri < 0) return;
    const auto& r = rows[(size_t) ri];
    if (r.kind == Row::Audio) { if (const int ci = clipAt (r.index, x); ci >= 0) clipMenu (r.index, ci); return; }
    // the right button takes a mark out, with every tool
    const int mark = r.kind == Row::Counts ? countInAt (x) : r.kind == Row::Say ? wordAt (x) : midiMarkUnder (r.index, x, y);
    if (mark >= 0) eraseMarks ({ { ri, mark } });
}

bool TimelinePage::showKey (const juce::KeyPress& k, juce::juce_wchar c)
{
    if (k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey) || (c == 'x' && ! k.getModifiers().isAltDown())) { deleteShowPicks(); return true; }
    if (k.isKeyCode (juce::KeyPress::leftKey) || k.isKeyCode (juce::KeyPress::rightKey)) { nudgeShowPicks (k.isKeyCode (juce::KeyPress::rightKey), k.getModifiers().isAltDown()); return true; }
    // (Up / Down with picks: theirs too, so editing them doesn't step the part; they have no rows to move to)
    if (k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::downKey)) return true;
    return false;
}

//==============================================================================
void TimelinePage::moveShowPicks (double dt)
{
    if (showPickCount() == 0) return;
    std::map<int, std::vector<MidiChange>> byTrack;
    for (const auto& k : midiSelection) byTrack[k.track].push_back (k.change);
    std::vector<CountIn> counts;
    for (double t : countSelection) for (const auto& b : countIns) if (std::abs (b.count.time - t) < 1.0e-6) counts.push_back (b.count);
    std::vector<SpokenWord> said;
    for (double t : saySelection) for (const auto& w : words) if (std::abs (w.time - t) < 1.0e-6) said.push_back (w);
    const auto clips = clipSelection;
    std::vector<MidiKey> afterMidi;
    std::vector<CountIn> afterCounts;
    std::vector<SpokenWord> afterWords;
    std::vector<ClipKey> afterClips;
    const int total = (int) (midiSelection.size() + counts.size() + said.size() + clips.size());
    const auto why = editSet (showUndoName ("Move", (int) midiSelection.size(), (int) counts.size(), (int) said.size(), (int) clips.size()), [&] (ShowSet& s)
    {
        afterMidi.clear();
        for (const auto& [track, list] : byTrack)
        {
            std::vector<MidiChange> moved;
            if (auto p = moveMidiChanges (s, track, list, dt, &moved); p.isNotEmpty()) return p;
            for (const auto& mv : moved) afterMidi.push_back ({ track, mv });
        }
        if (auto p = moveCountIns (s, counts, dt, &afterCounts); p.isNotEmpty()) return p;
        if (auto p = moveSpokenWords (s, said, dt, &afterWords); p.isNotEmpty()) return p;
        return clips.empty() ? juce::String() : moveClips (s, clips, dt, &afterClips);
    });
    if (why.isNotEmpty()) { say (why); return; }
    midiSelection = afterMidi;
    countSelection.clear(); saySelection.clear();
    for (const auto& cn : afterCounts) countSelection.push_back (cn.time);
    for (const auto& w : afterWords) saySelection.push_back (w.time);
    clipSelection = afterClips;
    const double first = ! afterMidi.empty() ? afterMidi.front().change.time : ! afterCounts.empty() ? afterCounts.front().time
                                             : ! afterWords.empty() ? afterWords.front().time : ! afterClips.empty() ? afterClips.front().position : 0.0;
    if (total == 1)
    {
        lastRead = 0.0; stale = true; refresh();   // (the bar is said on the grid as it is now)
        say ("Moved to bar " + barOf (first) + ".");
    }
}

void TimelinePage::nudgeShowPicks (bool later, bool small)
{
    double first = 1.0e12;
    for (const auto& k : midiSelection) first = juce::jmin (first, k.change.time);
    for (double t : countSelection) first = juce::jmin (first, t);
    for (double t : saySelection) first = juce::jmin (first, t);
    for (const auto& k : clipSelection) first = juce::jmin (first, k.position);
    if (first > 1.0e11) return;
    if (small) { moveShowPicks (later ? 0.010 : -0.010); return; }   // Alt: 10 ms
    const double q = effectiveGrid();
    moveShowPicks ((later ? nextGridLine (data.grid, q, first) : gridLineAtOrBefore (data.grid, q, first - 1.0e-4)) - first);
}

void TimelinePage::deleteShowPicks()
{
    if (showPickCount() == 0) return;
    std::map<int, std::vector<MidiChange>> byTrack;
    for (const auto& k : midiSelection) byTrack[k.track].push_back (k.change);
    std::vector<CountIn> counts;
    for (double t : countSelection) for (const auto& b : countIns) if (std::abs (b.count.time - t) < 1.0e-6) counts.push_back (b.count);
    std::vector<SpokenWord> said;
    for (double t : saySelection) for (const auto& w : words) if (std::abs (w.time - t) < 1.0e-6) said.push_back (w);
    const int total = (int) (midiSelection.size() + counts.size() + said.size());
    if (total == 0) { say ("Audio clips stay: drag them, or right-click one for its menu."); return; }   // Delete is for the changes, count-ins and words
    const auto why = editSet (showUndoName ("Delete", (int) midiSelection.size(), (int) counts.size(), (int) said.size(), 0), [&] (ShowSet& s)
    {
        for (const auto& [track, list] : byTrack)
            if (auto p = removeMidiChanges (s, track, list); p.isNotEmpty()) return p;
        if (auto p = removeCountIns (s, counts); p.isNotEmpty()) return p;
        return removeSpokenWords (s, said);
    });
    if (why.isNotEmpty()) { say (why); return; }
    clearPicks();
    say (total == 1 ? juce::String ("Taken out. Z puts it back.") : juce::String (total) + " taken out. Z puts them back.");
}

//==============================================================================
void TimelinePage::openMidiEditor (int laneIndex, int mark, double t)
{
    if (! juce::isPositiveAndBelow (laneIndex, (int) midiLanes.size())) return;
    const auto& lane = midiLanes[(size_t) laneIndex];
    const bool editing = juce::isPositiveAndBelow (mark, (int) lane.changes.size());
    MidiChange start;
    if (editing) start = lane.changes[(size_t) mark];
    else
    {
        if (! inSong (t)) { say ("Changes go inside a song: here is between songs."); return; }
        // a new one starts as the change before it on the lane (the next snapshot after a preset is a number away)
        for (const auto& c : lane.changes) if (c.time < t - 1.0e-6) start = c;
        if (lane.changes.empty() && lane.model != HelixModel::None) start.kind = MidiChange::Kind::Program;
        start.item = start.index = -1;
        start.time = t;
    }
    if (editing) { const MidiKey k { lane.track, start }; pickOnly (&k, nullptr, nullptr); }
    front.open (std::make_unique<MidiChangeSheet> (*this, *app, front, lane, editing, start));
}

void TimelinePage::openCountInEditor (int index, double t)
{
    const bool editing = juce::isPositiveAndBelow (index, (int) countIns.size());
    CountIn start;
    if (editing) start = countIns[(size_t) index].count;
    else
    {
        if (! inSong (t)) { say ("Count-ins go inside a song: here is between songs."); return; }
        start.time = t;
        start.beats = beatsInBarAt (app->set().tempo, t);   // a bar of the signature there
        for (const auto& b : countIns) if (b.count.time < t) start.voice = b.count.voice;   // as the one before
    }
    if (editing) pickOnly (nullptr, &start.time, nullptr);
    front.open (std::make_unique<CountInSheet> (*this, front, editing, start));
}

void TimelinePage::openSayEditor (int index, double t)
{
    const bool editing = juce::isPositiveAndBelow (index, (int) words.size());
    SpokenWord start;
    if (editing) start = words[(size_t) index];
    else
    {
        if (! inSong (t)) { say ("Words go inside a song: here is between songs."); return; }
        start.time = t;
    }
    if (editing) pickOnly (nullptr, nullptr, &start.time);
    front.open (std::make_unique<SaySheet> (*this, front, editing, start));
}

//==============================================================================
// the audio clips

void TimelinePage::clipMenu (int laneIndex, int clipIndex)
{
    if (! juce::isPositiveAndBelow (laneIndex, (int) audioLanes.size()) || ! juce::isPositiveAndBelow (clipIndex, (int) audioLanes[(size_t) laneIndex].clips.size())) return;
    const auto& lane = audioLanes[(size_t) laneIndex];
    const auto key = keyOf (lane.track, lane.clips[(size_t) clipIndex].clip);
    if (! isClipPicked (key)) { clearPicks(); clipSelection = { key }; }
    const auto& set = app->set();
    const int song = songOfClips (set, clipSelection), theSong = songOfClips (set, { key }), picked = (int) clipSelection.size();
    std::vector<MenuItem> m;
    auto add = [&] (const juce::String& label, std::function<void()> act, const juce::String& tip)
    {
        MenuItem it; it.label = label; it.act = std::move (act); it.tip = tip; m.push_back (it);
    };
    const juce::String tip = "Leaves out the silence the file starts with: the music starts where the clip starts";
    if (picked == 1) add ("Start at its first sound", [this] { startClipsAtFirstSound (true); }, tip);
    else
    {
        if (song >= 0) add ("Start these " + juce::String (picked) + " at their first sound, by the same amount (they stay together)", [this] { startClipsAtFirstSound (true); }, tip);
        add ("Start each of the " + juce::String (picked) + " at its own first sound", [this] { startClipsAtFirstSound (false); }, tip);
    }
    m.push_back ({});
    {
        // a new recording in its place: the mix for the demo, a new bounce
        const auto file = lane.clips[(size_t) clipIndex].file.getFileName();
        MenuItem it; it.label = "Replace the audio..."; it.off = app->replaceRunning();
        it.tip = "Plays another recording in place of \"" + file + "\" (the mix for the demo): Hedron finds where it matches the old one and puts it there, "
                 "so the lights, the click and everything else stay where they are";
        it.act = [this, key] { app->replaceClipAudio (key.track, key.position, key.file, [this] (juce::String m) { say (m); stale = true; }); };
        m.push_back (it);
    }
    if (theSong >= 0)
        if (const auto o = offSpeed (set, theSong); ! o.clips.empty())
        {
            // played a hair slower or faster than recorded (REAPER does that by accident): at its own speed again
            MenuItem it;
            it.label = "Normal speed for the song's audio (" + juce::String ((int) o.clips.size()) + (o.clips.size() == 1 ? " clip at " : " clips at ") + offSpeedText (o) + ")";
            it.tip = "They drift from the click by " + juce::String (o.drift, 2) + " s at their end. Plays them at 100 %, as recorded: right when the song was recorded to its tempo";
            it.act = [this, keys = o.clips]
            {
                int n = 0;
                const auto why = editSet ("Normal speed", [&] (ShowSet& s) { n = normalSpeed (s, keys); return juce::String(); });
                say (why.isNotEmpty() ? why : juce::String (n) + (n == 1 ? " clip plays" : " clips play") + " at normal speed now, as recorded. Z puts it back.");
            };
            m.push_back (it);
        }
    if (theSong >= 0)
    {
        m.push_back ({});
        const auto all = songClips (set, theSong);
        add ("Pick all of this song's audio (" + juce::String ((int) all.size()) + (all.size() == 1 ? " clip)" : " clips)"), [this, theSong] { pickSongAudio (theSong); },
             "Every clip of the song, to move them together");
    }
    ui->menu (std::move (m), ui->mouse.x, ui->mouse.y);
}

void TimelinePage::pickSongAudio (int song)
{
    const auto& set = app->set();
    clearPicks();
    clipSelection = songClips (set, song);
    const auto songs = songsOf (set);
    if (juce::isPositiveAndBelow (song, (int) songs.size()))
        say (juce::String ((int) clipSelection.size()) + " clips of " + songs[(size_t) song].name + " picked: drag one to move them all (the arrow keys: a grid step, with Alt 10 ms).");
}

void TimelinePage::startClipsAtFirstSound (bool together)
{
    if (clipSelection.empty()) return;
    // where each clip's sound starts, reading its file from the clip's start on (as far as the sound)
    std::vector<double> first;
    for (const auto& k : clipSelection)
    {
        double f = -1.0;
        for (const auto& lane : audioLanes)
            if (lane.track == k.track)
                for (const auto& c : lane.clips)
                    if (keyOf (lane.track, c.clip) == k) f = firstSoundAt (c.file, c.clip.offset);
        first.push_back (f);
    }
    const auto keys = clipSelection;
    double cut = 0.0;
    const auto why = editSet ("Start at the first sound", [&] (ShowSet& s) { return startAtFirstSound (s, keys, first, together, &cut); });
    say (why.isNotEmpty() ? why
         : keys.size() == 1 ? juce::String (cut, 1) + " s of silence left out: the music starts where the clip starts, right after the count-in. Z puts it back."
         : together ? juce::String (cut, 1) + " s of silence left out of all " + juce::String ((int) keys.size()) + " (the same for each: they stay together). Z puts it back."
                    : "Each starts at its own first sound (up to " + juce::String (cut, 1) + " s left out). Z puts it back.");
}

}
