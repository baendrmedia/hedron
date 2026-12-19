// The Timeline page's light show: the parts lane (the looks the songs go through) and the flash pads' rows with
// their hits. Every change is an edit plan (Timeline.h) applied through ReaperBridge, as the old Timeline tab makes
// them, so they are steps of the one undo history; what a plan can't hold (a part's look, its fades, its name) goes
// along as the step's extra.

#include "TubeTimeline.h"
#include "SongTools.h"
#include "PartFades.h"
#include "AutoLook.h"
#include "HostText.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    /** A line of words to type, with what they are for: Return or the button keeps them. */
    struct WordsSheet final : Sheet
    {
        Frontend& front;
        juce::String text, value, verb, otherVerb;
        std::function<void (juce::String)> done;
        std::function<void()> other;
        bool first = true;

        WordsSheet (Frontend& f, const juce::String& t, const juce::String& what, const juce::String& start, const juce::String& v,
                    std::function<void (juce::String)> d, const juce::String& ov, std::function<void()> o)
            : front (f), text (what), value (start), verb (v), otherVerb (ov), done (std::move (d)), other (std::move (o))
        {
            title = t; width = 432; height = 126;
        }

        void apply()
        {
            const auto phrase = value.trim();
            if (phrase.isEmpty()) return;
            auto fn = done;
            front.closeSheet();
            if (fn) fn (phrase);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            if (first) { first = false; u.editNow ("words"); }
            const int used = u.wrap (x + 6, y, w - 12, text, c.dim);
            FieldOpts o; o.maxChars = 60; o.tip = "The words";
            o.commit = [this] (const juce::String& t) { value = t.trim(); };
            const bool typing = u.field ("words", x + 6, y + used + 6, w - 12, value, o);
            const int by = y + h - 18;
            int rx = x + w - 6 - Ui::btnW (verb);
            // (dashed while there is nothing to keep; it takes the click all the same: the click keeps what is being typed)
            BtnOpts ok; ok.icon = "check"; ok.tip = verb + " (Return)"; ok.act = [this] { apply(); };
            if (! typing && value.trim().isEmpty()) { ok.dash = true; ok.text = c.line; ok.tip = "Type the words first"; }
            u.btn ("wordsok", rx, by, verb, ok);
            if (otherVerb.isNotEmpty())
            {
                BtnOpts d; d.icon = "trash"; d.text = c.bad; d.tip = otherVerb;
                d.act = [this] { auto fn = other; front.closeSheet(); if (fn) fn(); };
                rx -= 6 + Ui::btnW (otherVerb); u.btn ("wordsother", rx, by, otherVerb, d);
            }
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() != juce::KeyPress::returnKey) return false;
            apply();
            return true;
        }
    };

    MenuItem item (const juce::String& label, std::function<void()> act, bool on = false, bool off = false, const juce::String& tip = {})
    {
        MenuItem it; it.label = label; it.act = std::move (act); it.on = on; it.off = off; it.tip = tip;
        return it;
    }
    bool normalSpeed (float speed) { return std::abs (speed - 1.0f) < 1.0e-4f; }
    /** What a menu is about, as its first line. */
    MenuItem caption (const juce::String& label) { return item (label, nullptr, false, true); }
}

void TimelinePage::askWords (const juce::String& title, const juce::String& text, const juce::String& start, const juce::String& verb,
                             std::function<void (juce::String)> done, const juce::String& otherVerb, std::function<void()> other)
{
    front.open (std::make_unique<WordsSheet> (front, title, text, start, verb, std::move (done), otherVerb, std::move (other)));
}

//==============================================================================
// where things are

int TimelinePage::rowOfPad (int pad) const
{
    int n = 0;
    for (const auto& r : rows)
        if (r.kind == Row::Pad) { if (r.index == pad) return n; ++n; }
    return -1;
}

int TimelinePage::padRowAt (int y) const
{
    const int ri = rowAt (y);
    return ri >= 0 && rows[(size_t) ri].kind == Row::Pad ? rows[(size_t) ri].index : -1;
}

int TimelinePage::hitAt (int x, int y) const
{
    const int pad = padRowAt (y);
    if (pad < 0 || x < px0) return -1;
    const double t = xt (x), tol = 2.0 / pps;
    int best = -1;
    for (int i = 0; i < (int) lanes.hits.size(); ++i)
    {
        const auto& h = lanes.hits[(size_t) i];
        if (h.start > t + tol) break;
        if (h.pad == pad && t >= h.start - tol && t <= juce::jmax (h.end, h.start + tol)) best = i;   // the latest one wins
    }
    return best;
}

std::vector<PadHit> TimelinePage::pickedHits() const
{
    std::vector<PadHit> out;
    if (selection.empty()) return out;
    for (const auto& h : lanes.hits) if (isHitPicked (h)) out.push_back (h);
    return out;
}

const PartBlock* TimelinePage::partAt (double t) const
{
    const int i = partBlockAt (t);
    return i >= 0 ? &lanes.parts[(size_t) i] : nullptr;
}

int TimelinePage::partBlockAt (double t) const
{
    for (int i = (int) lanes.parts.size() - 1; i >= 0; --i)
        if (t >= lanes.parts[(size_t) i].start && t < lanes.parts[(size_t) i].end) return i;
    return -1;
}

int TimelinePage::partBoundaryAt (int x) const
{
    if (x < px0) return -1;
    for (int i = 0; i < (int) lanes.parts.size(); ++i)
        if (std::abs (tx (lanes.parts[(size_t) i].start) - x) <= 3) return i;
    return -1;
}

double TimelinePage::fadeInEnd (const PartBlock& b, double beats, double ms) const
{
    const double end = beats > 0.0 ? qnToTime (data.grid, timeToQN (data.grid, b.start) + beats) : b.start + ms / 1000.0;
    return juce::jlimit (b.start, b.end, end);
}

int TimelinePage::fadeHandleX (const PartBlock& b) const
{
    const int a = tx (b.start), e = tx (b.end);
    const bool dragging = gesture == Gesture::PartFade && juce::isPositiveAndBelow (partFadeBlock, (int) lanes.parts.size()) && &lanes.parts[(size_t) partFadeBlock] == &b;
    return juce::jlimit (a + 7, juce::jmax (a + 7, e - 4), tx (dragging ? fadeInEnd (b, partFadeBeats, 0.0) : fadeInEnd (b, b.fadeBeats, b.fadeMs)));
}

int TimelinePage::fadeHandleAt (int x, int y) const
{
    if (x < px0 || y < partsY || y >= partsY + 9) return -1;
    for (int i = 0; i < (int) lanes.parts.size(); ++i)
    {
        const auto& b = lanes.parts[(size_t) i];
        if (b.song < 0 || b.part < 0 || tx (b.end) - tx (b.start) <= 24) continue;
        if (std::abs (x - fadeHandleX (b)) <= 3) return i;
    }
    return -1;
}

int TimelinePage::markerOfBlock (const PartBlock& b) const
{
    // the marker at the part change; a song's first part starts with the song, its marker may come later
    const bool firstOfItem = juce::isPositiveAndBelow (b.item, (int) data.items.size()) && b.start <= data.items[(size_t) b.item].start + 1.0e-3;
    int first = -1;
    for (int i = 0; i < (int) data.markers.size(); ++i)
    {
        const auto& m = data.markers[(size_t) i];
        if (m.region || m.name.startsWith ("!") || m.time < b.start - 0.1 || m.time >= b.end - 1.0e-3) continue;
        if (std::abs (m.time - b.start) < 0.1) return i;
        if (firstOfItem && (first < 0 || m.time < data.markers[(size_t) first].time)) first = i;
    }
    return first;
}

juce::String TimelinePage::wordsForPart (int song, int part) const
{
    for (const auto& b : lanes.parts)
        if (b.song == song && b.part == part)
            if (const int mk = markerOfBlock (b); mk >= 0 && data.markers[(size_t) mk].name.trim().isNotEmpty())
                return data.markers[(size_t) mk].name;
    juce::String label;
    processor.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
            label = s.songs[(size_t) song].parts[(size_t) part].label;
    });
    return label;
}

void TimelinePage::markPartChange (EditPlan& plan, double t, const juce::String& phrase) const
{
    int number = 0;
    for (const auto& m : data.markers)
    {
        if (m.region) continue;
        number = juce::jmax (number, m.number);
        if (! m.name.startsWith ("!") && std::abs (m.time - t) < 0.05)
        {
            if (m.name != phrase) plan.markers.push_back (sl::renameMarker (m, phrase));
            return;
        }
    }
    number = 0;
    for (const auto& m : data.markers) if (! m.region) number = juce::jmax (number, m.number);
    TimelineMarker mk;
    mk.time = t; mk.number = number + 1; mk.name = phrase;
    plan.addMarkers.push_back (mk);
}

double TimelinePage::fastestEffect (int preset, const std::vector<int>& fixtures) const
{
    return processor.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (preset, (int) s.presets.size())) return -1.0;
        const auto& p = s.presets[(size_t) preset];
        double fastest = -1.0;
        auto lookId = [&] (int c) { if (p.fx[(size_t) c].shape != FxShape::None && (fastest < 0.0 || p.fx[(size_t) c].rate < fastest)) fastest = p.fx[(size_t) c].rate; };
        if (fixtures.empty())
            for (int c = 0; c < kChannels; ++c) lookId (c);
        else
            for (int fi : fixtures)
                if (juce::isPositiveAndBelow (fi, (int) s.fixtures.size()))
                    if (const auto* t = s.typeOf (s.fixtures[(size_t) fi]))
                        for (int ci = 0; ci < t->numChannels(); ++ci)
                            if (const int c = s.fixtures[(size_t) fi].firstChannel() + ci; juce::isPositiveAndBelow (c, kChannels)) lookId (c);
        return fastest;
    });
}

//==============================================================================
// the changes

void TimelinePage::commit (EditPlan plan, bool selectAdded)
{
    if (plan.isEmpty()) return;
    const auto original = plan.add;
    if (linkRepeats)
    {
        const auto extra = mirrorToRepeats (plan, lanes, data.grid, flash0);
        if (! extra.remove.empty() || ! extra.add.empty())
        {
            plan.remove.insert (plan.remove.end(), extra.remove.begin(), extra.remove.end());
            plan.add.insert (plan.add.end(), extra.add.begin(), extra.add.end());
            plan.name << " (all repeats)";
        }
    }
    // no second hit where the pad already has one (that isn't being taken away)
    {
        std::vector<NoteAdd> keep;
        for (const auto& a : plan.add)
        {
            const bool isPad = a.pitch >= flash0 && a.pitch < flash0 + kNumFlashes;
            const bool removed = std::any_of (plan.remove.begin(), plan.remove.end(), [&] (const NoteAdd& r) { return r.pitch == a.pitch && std::abs (r.start - a.start) < 1.0e-3; });
            const bool there = isPad && ! removed && std::any_of (lanes.hits.begin(), lanes.hits.end(), [&] (const PadHit& h) { return flash0 + h.pad == a.pitch && std::abs (h.start - a.start) < 1.0e-3; });
            const bool twice = std::any_of (keep.begin(), keep.end(), [&] (const NoteAdd& k) { return k.pitch == a.pitch && std::abs (k.start - a.start) < 1.0e-3; });
            if (! there && ! twice) keep.push_back (a);
        }
        plan.add = keep;
    }
    if (plan.isEmpty()) return;
    int skipped = 0;
    if (! processor.getReaper().applyEdit (plan, channel, &skipped))
    {
        say ("Couldn't change the notes: " + processor.getReaper().problem());
        return;
    }
    if (skipped > 0) say (juce::String (skipped) + (skipped == 1 ? " hit was" : " hits were") + " outside every song's MIDI item, left out.");
    if (selectAdded)
    {
        selection.clear();
        for (const auto& a : original) selection.push_back ({ a.start, a.pitch });
    }
    // read again now, so what was picked is found among the new notes (and isn't let go as gone)
    const auto keep = selection;
    stale = true; refresh();
    if (selectAdded)
    {
        selection.clear();
        for (const auto& k : keep)
            if (std::any_of (lanes.hits.begin(), lanes.hits.end(), [&] (const PadHit& h) { return NoteKey { h.start, flash0 + h.pad } == k; })) selection.push_back (k);
    }
}

void TimelinePage::previewPad (int pad)
{
    if (playing || ! juce::isPositiveAndBelow (pad, kNumFlashes)) return;   // playing: the notes play anyway
    processor.flashPressed (pad);
    const bool latch = padLatch[(size_t) pad];
    juce::Timer::callAfterDelay (180, [proc = &processor, pad, latch]
    {
        if (latch) proc->flashPressed (pad);   // a latching pad: press again to turn it back off
        else proc->flashReleased (pad);
    });
}

void TimelinePage::moveHits (double dt, int dRows, const juce::String& name)
{
    const auto hits = pickedHits();
    if (hits.empty()) return;
    std::vector<int> pads;
    for (const auto& r : rows) if (r.kind == Row::Pad) pads.push_back (r.index);
    EditPlan p;
    p.name = "Hedron: " + name;
    for (const auto& h : hits)
    {
        p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
        int pad = h.pad;
        if (const int at = rowOfPad (h.pad); at >= 0) pad = pads[(size_t) juce::jlimit (0, (int) pads.size() - 1, at + dRows)];
        p.add.push_back ({ juce::jmax (0.0, h.start + dt), juce::jmax (0.0, h.end + dt), flash0 + pad, h.velocity });
    }
    commit (p, true);
}

void TimelinePage::deleteHits()
{
    EditPlan p;
    p.name = "Hedron: delete hits";
    for (const auto& h : pickedHits()) p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    selection.clear();
    commit (p, false);
}

void TimelinePage::copyHits()
{
    // nothing picked but a time selection (I / O): every hit starting inside it, picked too (so X cuts them)
    if (selection.empty() && selEnd > selStart)
    {
        std::vector<PadHit> inside;
        for (const auto& h : lanes.hits)
            if (h.start >= selStart - 1.0e-6 && h.start < selEnd - 1.0e-6) inside.push_back (h);
        if (inside.empty()) { say ("No hits in the time selection to copy."); return; }
        clipboard = inside;
        clipboardFrom = selStart;
        for (const auto& h : inside) selection.push_back ({ h.start, flash0 + h.pad });
        say (juce::String ((int) clipboard.size()) + (clipboard.size() == 1 ? " hit" : " hits")
             + " copied from the time selection: Paste puts them at REAPER's cursor, in the same place against it as against the In point.");
        return;
    }
    clipboard = pickedHits();
    clipboardFrom = -1.0;
    if (! clipboard.empty())
        say (juce::String ((int) clipboard.size()) + (clipboard.size() == 1 ? " hit" : " hits") + " copied: Paste puts them at REAPER's cursor.");
}

void TimelinePage::pasteHits()
{
    if (clipboard.empty()) return;
    double first = clipboard.front().start;
    for (const auto& h : clipboard) first = juce::jmin (first, h.start);
    if (clipboardFrom >= 0.0) first = clipboardFrom;   // from a time selection: its start goes to the cursor
    const double at = snapNearest (editCursor, false);
    auto plan = sl::copyHits (clipboard, at - first, flash0);
    plan.name = "Hedron: paste hits";
    commit (plan, true);
}

void TimelinePage::repeatHits()
{
    // the picked hits again right after themselves, whole bars at a time
    const auto hits = pickedHits();
    if (hits.empty()) return;
    double a = hits.front().start, b = hits.front().end;
    for (const auto& h : hits) { a = juce::jmin (a, h.start); b = juce::jmax (b, h.end); }
    const double from = barAtOrBefore (data.grid, a), to = barAfter (data.grid, b - 1.0e-4);
    auto plan = sl::copyHits (hits, juce::jmax (to - from, 0.01), flash0);
    plan.name = "Hedron: repeat hits";
    commit (plan, true);
}

void TimelinePage::alternateHits()
{
    auto hits = pickedHits();
    if (hits.size() < 2) { say ("Pick two hits or more: every other one moves a row down."); return; }
    std::sort (hits.begin(), hits.end(), [] (const PadHit& a, const PadHit& b) { return a.start < b.start || (! (b.start < a.start) && a.pad < b.pad); });
    std::vector<int> pads;
    for (const auto& r : rows) if (r.kind == Row::Pad) pads.push_back (r.index);
    EditPlan p;
    p.name = "Hedron: every other hit down";
    std::vector<NoteKey> keep;
    for (size_t i = 0; i < hits.size(); ++i)
    {
        const auto& h = hits[i];
        const int at = rowOfPad (h.pad);
        if (i % 2 == 0 || at < 0 || at + 1 >= (int) pads.size()) { keep.push_back ({ h.start, flash0 + h.pad }); continue; }   // (the last row: stays)
        p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
        p.add.push_back ({ h.start, h.end, flash0 + pads[(size_t) at + 1], h.velocity });
    }
    if (p.add.empty()) return;
    const int moved = (int) p.add.size();
    commit (p, true);
    // the whole run stays picked (the moved ones and the ones that stayed)
    for (const auto& k : keep) if (std::find (selection.begin(), selection.end(), k) == selection.end()) selection.push_back (k);
    say (juce::String (moved) + " hits moved a row down: the run alternates now. Z (undo) takes it back.");
}

void TimelinePage::hitsToRepeats()
{
    EditPlan p;
    for (const auto& h : pickedHits()) p.add.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
    auto extra = mirrorToRepeats (p, lanes, data.grid, flash0);
    if (extra.add.empty()) { say ("Those hits' part doesn't come again in the song (or they aren't in a part)."); return; }
    extra.name = "Hedron: hits to all repeats";
    const bool link = linkRepeats;
    linkRepeats = false;   // they're the repeats already
    const auto keep = selection;
    commit (extra, false);
    linkRepeats = link;
    selection = keep;
}

void TimelinePage::pickAllInSong()
{
    const int it = currentItem();
    if (it < 0) return;
    selection.clear();
    for (const auto& h : lanes.hits) if (h.item == it) selection.push_back ({ h.start, flash0 + h.pad });
}

//==============================================================================
// the parts: their look, fades and names (Hedron's own, undone with the step they are the extra of)

void TimelinePage::setPartFades (int song, int part, SongPart fades, const juce::String& what)
{
    SongPart before;
    bool found = false;
    processor.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
        {
            before = s.songs[(size_t) song].parts[(size_t) part];
            found = true;
        }
    });
    if (! found) return;
    auto set = [proc = &processor, song, part] (SongPart f)
    {
        proc->editShow ([=] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].copyFades (f);
        });
    };
    set (fades);
    EditPlan none;
    none.name = "Hedron: " + what;
    processor.getReaper().applyEdit (none, channel, nullptr, [set, before] { set (before); }, [set, fades] { set (fades); });
    stale = true;
}

void TimelinePage::setPartLook (int song, int part, int preset)
{
    int old = -1;
    juce::String label;
    processor.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
        {
            old = s.songs[(size_t) song].parts[(size_t) part].preset;
            label = s.songs[(size_t) song].parts[(size_t) part].label;
        }
    });
    if (old < 0 || old == preset) return;
    auto set = [proc = &processor, song, part] (int lookId)
    {
        proc->editShow ([=] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].preset = lookId;
        });
        // the lights show the new look right away (while it plays the part notes say what shows)
        if (! proc->getReaper().transport().playing && proc->getCurrentSong() == song && proc->getCurrentPart() == part) proc->goToPart (song, part);
    };
    set (preset);
    EditPlan none;
    none.name = "Hedron: look for " + label;
    processor.getReaper().applyEdit (none, channel, nullptr, [set, old] { set (old); }, [set, preset] { set (preset); });
    stale = true;
}

void TimelinePage::setPartFlag (int song, int part, bool keepFlag, bool value)
{
    auto set = [proc = &processor, song, part, keepFlag] (bool v)
    {
        proc->editShow ([=] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
            {
                auto& p = s.songs[(size_t) song].parts[(size_t) part];
                if (keepFlag) p.keep = v; else p.ownColours = v;
            }
        });
    };
    set (value);
    EditPlan none;
    none.name = keepFlag ? (value ? "Hedron: keep look" : "Hedron: don't keep look")
                         : (value ? "Hedron: part in its look's own colours" : "Hedron: part in the song's colours");
    processor.getReaper().applyEdit (none, channel, nullptr, [set, value] { set (! value); }, [set, value] { set (value); });
    stale = true;
}

void TimelinePage::renamePart (int song, int part, const juce::String& old, const juce::String& name)
{
    if (name.isEmpty() || name == old) return;
    auto set = [proc = &processor, song, part] (juce::String label)
    {
        proc->editShow ([=] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].label = label;
        });
    };
    set (name);
    EditPlan none;
    none.name = "Hedron: rename part";
    // its markers start with the new name too, so building from markers again keeps it
    for (const auto& b : lanes.parts)
    {
        if (b.song != song || b.part != part) continue;
        const int mk = markerOfBlock (b);
        if (mk < 0) continue;
        const auto& m = data.markers[(size_t) mk];
        if (! m.name.startsWithIgnoreCase (old)) continue;
        if (std::any_of (none.markers.begin(), none.markers.end(), [&] (const MarkerMove& o) { return o.number == m.number; })) continue;
        none.markers.push_back (sl::renameMarker (m, name + m.name.substring (old.length())));
    }
    processor.getReaper().applyEdit (none, channel, nullptr, [set, old] { set (old); }, [set, name] { set (name); });
    stale = true;
}

PartRequest TimelinePage::requestForPart (const PartBlock& b, juce::StringArray& colours, int& energy) const
{
    // its marker: at the part's start (the first part starts with the song, its marker may come a little later)
    juce::String text;
    for (const auto& m : data.markers)
        if (! m.region && ! m.name.startsWith ("!") && std::abs (m.time - b.start) < 0.1) { text = m.name; break; }
    if (text.isEmpty())
        for (const auto& m : data.markers)
            if (! m.region && ! m.name.startsWith ("!") && m.time >= b.start && m.time < b.end) { text = m.name; break; }
    if (text.isEmpty()) text = b.label;
    auto req = parsePartMarker (text);

    // what the marker doesn't say comes from the look it has now (its colours: the song's palette, when it has one)
    colours = req.colours;
    energy = req.energy;
    processor.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (b.preset, (int) s.presets.size())) return;
        const auto tags = tagLook (s, s.presets[(size_t) b.preset]);
        if (energy <= 0) energy = tags.energy;
        if (colours.isEmpty() && juce::isPositiveAndBelow (b.song, (int) s.songs.size()) && s.songs[(size_t) b.song].palette.isSet())
            colours = paletteColours (s.songs[(size_t) b.song].palette, energy);
        if (colours.isEmpty()) for (int i = 0; i < tags.colours.size() && i < 2; ++i) colours.add (tags.colours[i]);
    });
    if (colours.isEmpty()) colours = songPalette ("");
    if (energy <= 0) energy = 3;
    return req;
}

void TimelinePage::anotherLook (int blockIndex)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (b.song < 0 || b.part < 0) return;
    juce::StringArray colours;
    int energy = 3;
    const auto req = requestForPart (b, colours, energy);

    std::vector<AutoPart> ranked;
    juce::String current;
    processor.readShow ([&] (const Show& s)
    {
        ranked = rankLooks (s, req, colours, energy);
        if (juce::isPositiveAndBelow (b.preset, (int) s.presets.size())) current = s.presets[(size_t) b.preset].name;
    });
    // down the list, past the look it has now
    std::vector<AutoPart> others;
    for (const auto& c : ranked)
    {
        if (c.preset >= 0 && c.preset == b.preset) continue;
        if (c.preset < 0 && c.spec.name == current) continue;
        others.push_back (c);
        if (others.size() >= 12) break;
    }
    if (others.empty()) return;
    auto& step = rerolls[{ b.song, b.part }];
    const auto pick = others[(size_t) (step++ % (int) others.size())];

    int lookId = pick.preset;
    std::map<int, Preset> before, after;
    if (lookId < 0)
    {
        // a made look: into My looks
        processor.editShow ([&] (Show& s)
        {
            auto inUse = looksInUse (s);
            inUse.insert (b.preset);
            lookId = slotForMadeLook (s, pick.spec.name, inUse);
            if (lookId < 0) return;
            before[lookId] = s.presets[(size_t) lookId];
            s.presets[(size_t) lookId] = s.renderSpec (pick.spec);
            s.presets[(size_t) lookId].autoMade = true;
            after[lookId] = s.presets[(size_t) lookId];
        });
        if (lookId < 0) { say ("My looks is full: free a few to make new looks."); return; }
    }
    // the part's look (and the made look's slot) in one undo step
    const int song = b.song, part = b.part, old = b.preset;
    auto set = [proc = &processor, song, part] (int preset, std::map<int, Preset> presets)
    {
        proc->editShow ([=] (Show& s)
        {
            for (const auto& [k, p] : presets) s.presets[(size_t) k] = p;
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].preset = preset;
        });
        if (! proc->getReaper().transport().playing && proc->getCurrentSong() == song && proc->getCurrentPart() == part) proc->goToPart (song, part);
    };
    set (lookId, after);
    EditPlan none;
    none.name = "Hedron: another look for " + b.label;
    processor.getReaper().applyEdit (none, channel, nullptr, [set, old, before] { set (old, before); }, [set, lookId, after] { set (lookId, after); });
    juce::String name;
    processor.readShow ([&] (const Show& s) { name = s.presets[(size_t) lookId].name; });
    say (b.label + ": " + name + (pick.preset < 0 ? " (made to order)" : "") + ". Again for the next one.");
    stale = true;
}

void TimelinePage::removePickedParts()
{
    EditPlan plan;
    int count = 0, markers = 0;
    for (const auto& key : partSelection)
    {
        const auto it = std::find_if (lanes.parts.begin(), lanes.parts.end(), [&] (const PartBlock& b) { return NoteKey { b.start, b.pitch } == key; });
        if (it == lanes.parts.end() || ! juce::isPositiveAndBelow (it->item, (int) data.items.size())) continue;
        const auto& b = *it;
        const auto& theItem = data.items[(size_t) b.item];
        const auto one = removePartChange (theItem, b.start, b.pitch);
        plan.remove.insert (plan.remove.end(), one.remove.begin(), one.remove.end());
        plan.removeEvents.insert (plan.removeEvents.end(), one.removeEvents.begin(), one.removeEvents.end());
        ++count;
        // the marker it came from goes too, else building from markers would bring it back: the one at the part
        // change, or for a song's first part (which starts with the song) the first marker in it
        const bool firstOfItem = b.start <= theItem.start + 1.0e-3;
        for (const auto& m : data.markers)
        {
            if (m.region || m.name.startsWith ("!") || m.time < b.start - 1.0e-3 || m.time >= b.end - 1.0e-3) continue;
            if (std::abs (m.time - b.start) < 1.0e-3 || firstOfItem)
            {
                const bool twice = std::any_of (plan.removeMarkers.begin(), plan.removeMarkers.end(), [&] (const TimelineMarker& o) { return o.number == m.number; });
                if (! twice) { plan.removeMarkers.push_back (m); ++markers; }
            }
            break;   // only the first marker in the part
        }
    }
    partSelection.clear();
    if (count == 0) return;
    plan.name = "Hedron: remove " + juce::String (count) + (count == 1 ? " part change" : " part changes");
    commit (plan, false);
    say ("Removed " + juce::String (count) + (count == 1 ? " part change" : " part changes")
         + (markers > 0 ? " and " + juce::String (markers) + (markers == 1 ? " marker" : " markers") : juce::String())
         + ". Z brings them back.");
}

void TimelinePage::addPartChangeTo (int blockIndex, double t, int part)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (b.song < 0) return;
    int firstNote = 0, flashFirst = 96, songCC = 23;
    juce::String label;
    processor.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flashFirst = s.midiIn.flashFirstNote;
        songCC = s.midiIn.songCC;
        if (juce::isPositiveAndBelow (b.song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) b.song].parts.size()))
            label = s.songs[(size_t) b.song].parts[(size_t) part].label;
    });
    if (label.isEmpty() || firstNote + part >= flashFirst) return;
    auto plan = addPartChange (t, firstNote + part, b.song, songCC);
    markPartChange (plan, t, wordsForPart (b.song, part));   // so building from markers again keeps it
    plan.name = "Hedron: part change to " + label;
    const auto bar = barOf (t);
    commit (plan, false);
    say (label + " from bar " + bar + ". Z (undo) takes it back.");
}

void TimelinePage::addNewPart (int blockIndex, double t, const juce::String& phrase)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (b.song < 0 || b.part < 0) return;
    const auto req = parsePartMarker (phrase);

    // the same words as a part the song has: that part again
    std::vector<SongPart> oldParts;
    int firstNote = 0, flashFirst = 96, songCC = 23;
    processor.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flashFirst = s.midiIn.flashFirstNote;
        songCC = s.midiIn.songCC;
        if (juce::isPositiveAndBelow (b.song, (int) s.songs.size())) oldParts = s.songs[(size_t) b.song].parts;
    });
    for (int i = 0; i < (int) oldParts.size(); ++i)
        if (parsePartMarker (wordsForPart (b.song, i)).key() == req.key()) { addPartChangeTo (blockIndex, t, i); return; }

    const int newIndex = (int) oldParts.size();
    if (firstNote + newIndex >= flashFirst) { say ("No room for another part: part notes would run into the flash pads."); return; }
    // its name: the words that aren't light words, made unique in the song
    auto label = req.name.isNotEmpty() ? req.name : "Part " + juce::String (newIndex + 1);
    {
        const auto base = label;
        auto taken = [&] (const juce::String& l) { return std::any_of (oldParts.begin(), oldParts.end(), [&] (const SongPart& p) { return p.label.equalsIgnoreCase (l); }); };
        for (int n = 2; taken (label); ++n) label = base + " " + juce::String (n);
    }

    // its look: the best one for the words; what they don't say comes from the part it starts in
    juce::StringArray colours;
    int energy = 3;
    requestForPart (b, colours, energy);
    if (! req.colours.isEmpty()) colours = req.colours;
    if (req.energy > 0) energy = req.energy;
    std::vector<AutoPart> ranked;
    processor.readShow ([&] (const Show& s) { ranked = rankLooks (s, req, colours, energy); });
    int lookId = b.preset;
    std::map<int, Preset> before, after;
    if (! ranked.empty())
    {
        const auto pick = ranked.front();
        lookId = pick.preset;
        if (lookId < 0)
        {
            // a made look: into My looks
            processor.editShow ([&] (Show& s)
            {
                lookId = slotForMadeLook (s, pick.spec.name, looksInUse (s));
                if (lookId < 0) return;
                before[lookId] = s.presets[(size_t) lookId];
                s.presets[(size_t) lookId] = s.renderSpec (pick.spec);
                s.presets[(size_t) lookId].autoMade = true;
                after[lookId] = s.presets[(size_t) lookId];
            });
            if (lookId < 0) lookId = b.preset;   // My looks is full: the look it starts in
        }
    }

    // the song's new part, and its part change and marker here, as one undo step
    const int song = b.song;
    SongPart added;
    added.label = label;
    added.preset = lookId;
    added.seconds = t;
    auto newParts = oldParts;
    newParts.push_back (added);
    auto set = [proc = &processor, song] (std::vector<SongPart> parts, std::map<int, Preset> presets)
    {
        proc->editShow ([=] (Show& s)
        {
            for (const auto& [k, p] : presets) if (juce::isPositiveAndBelow (k, (int) s.presets.size())) s.presets[(size_t) k] = p;
            if (juce::isPositiveAndBelow (song, (int) s.songs.size())) s.songs[(size_t) song].parts = parts;
        });
    };
    set (newParts, after);
    auto plan = addPartChange (t, firstNote + newIndex, song, songCC);
    markPartChange (plan, t, phrase);
    plan.name = "Hedron: new part \"" + label + "\"";
    if (! processor.getReaper().applyEdit (plan, channel, nullptr, [set, oldParts, before] { set (oldParts, before); }, [set, newParts, after] { set (newParts, after); }))
    {
        set (oldParts, before);
        say ("Couldn't add the part: " + processor.getReaper().problem());
        return;
    }
    juce::String lookName;
    processor.readShow ([&] (const Show& s) { if (juce::isPositiveAndBelow (lookId, (int) s.presets.size())) lookName = s.presets[(size_t) lookId].name; });
    if (! playing) processor.goToPart (song, newIndex);
    say ("New part \"" + label + "\" from bar " + barOf (t) + " (look: " + lookName + "). Double-click it for another look or name; Z (undo) takes it back.");
    stale = true;
}

//==============================================================================
// the markers

void TimelinePage::renameMarker (int marker)
{
    if (! juce::isPositiveAndBelow (marker, (int) data.markers.size())) return;
    const auto m = data.markers[(size_t) marker];
    // the marker may have moved in the list meanwhile: it is found again by its number
    auto find = [this, number = m.number]
    {
        int index = -1;
        for (int i = 0; i < (int) data.markers.size(); ++i)
            if (! data.markers[(size_t) i].region && data.markers[(size_t) i].number == number) index = i;
        return index;
    };
    askWords ("Marker at bar " + barOf (m.time),
              "Its words, for Song > Parts from markers: the part's name, 1 to 5 for how loud, and colour or movement words if you like (\"Chorus 4 blue chase\"). The same words are the same part.",
              m.name, "Rename",
              [this, find, old = m.name] (juce::String name)
              {
                  const int index = find();
                  if (index < 0 || name == old) return;
                  EditPlan plan;
                  plan.markers.push_back (sl::renameMarker (data.markers[(size_t) index], name));
                  plan.name = "Hedron: rename marker";
                  commit (plan, false);
                  say ("Marker renamed to \"" + name + "\". Song > Parts from markers makes the parts from the new words.");
              },
              "Remove", [this, find] { if (const int index = find(); index >= 0) removeMarker (index); });
}

void TimelinePage::removeMarker (int marker)
{
    if (! juce::isPositiveAndBelow (marker, (int) data.markers.size())) return;
    EditPlan plan;
    plan.removeMarkers.push_back (data.markers[(size_t) marker]);
    plan.name = "Hedron: remove marker";
    const auto name = data.markers[(size_t) marker].name;
    commit (plan, false);
    say ("Marker \"" + name + "\" removed. Z brings it back.");
}

void TimelinePage::markerMenu (int marker)
{
    if (! juce::isPositiveAndBelow (marker, (int) data.markers.size())) return;
    std::vector<MenuItem> m;
    m.push_back (caption ("Marker \"" + data.markers[(size_t) marker].name + "\""));
    m.push_back (item ("Rename", [this, marker] { renameMarker (marker); }));
    m.push_back (item ("Remove", [this, marker] { removeMarker (marker); }));
    ui->menu (std::move (m), ui->mouse.x, ui->mouse.y);
}

//==============================================================================
// Mark mode: markers dropped while the song plays

std::vector<juce::String> TimelinePage::songMarkWords() const
{
    const double at = playing ? playhead : editCursor;
    double start = -1.0, end = -1.0;
    for (const auto& m : data.markers) if (m.region && at >= m.time && at < m.end) { start = m.time; end = m.end; }
    if (start < 0.0) for (const auto& it : data.items) if (at >= it.start && at < it.end) { start = it.start; end = it.end; }
    if (start < 0.0) return {};
    std::vector<const TimelineMarker*> marks;
    for (const auto& m : data.markers)
        if (! m.region && ! m.name.startsWith ("!") && m.name.trim().isNotEmpty() && m.time >= start - 1.0e-3 && m.time < end) marks.push_back (&m);
    std::sort (marks.begin(), marks.end(), [] (auto* a, auto* b) { return a->time < b->time; });
    std::vector<juce::String> out, keys;
    for (auto* m : marks)
    {
        const auto key = parsePartMarker (m->name).key();
        if (std::find (keys.begin(), keys.end(), key) != keys.end()) continue;
        keys.push_back (key);
        out.push_back (m->name);
    }
    return out;
}

void TimelinePage::dropMarker (int energy)
{
    if (! connected) return;
    const double at = playing ? playhead : editCursor;
    // the nearest bar: part changes are on bars, and you press a little late (or early)
    double where = at;
    if (! data.grid.empty())
    {
        const double a = barAtOrBefore (data.grid, at), b = barAfter (data.grid, at);
        where = (b > at && b - at < at - a) ? b : a;
    }
    // a new part gets the next letter after the parts marked so far in the song
    int number = 0;
    EditPlan plan;
    for (const auto& m : data.markers)
    {
        if (m.region) continue;
        number = juce::jmax (number, m.number);
        if (std::abs (m.time - where) < 0.05) plan.removeMarkers.push_back (m);   // pressed again on the same bar: the new energy
    }
    auto marked = songMarkWords();
    if (! plan.removeMarkers.empty())
        marked.erase (std::remove (marked.begin(), marked.end(), plan.removeMarkers.front().name), marked.end());
    auto letter = (juce::juce_wchar) ('A' + juce::jmin (25, (int) marked.size()));
    auto taken = [&] (juce::juce_wchar l)
    {
        const auto prefix = "Part " + juce::String::charToString (l) + " ";
        return std::any_of (marked.begin(), marked.end(), [&] (const juce::String& w) { return w.startsWith (prefix); });
    };
    while (letter < 'Z' && taken (letter)) ++letter;
    TimelineMarker mark;
    mark.time = where;
    mark.number = number + 1;
    mark.name = "Part " + juce::String::charToString (letter) + " " + juce::String (energy);
    if (! plan.removeMarkers.empty())
    {
        // same bar again: keep its name, change the energy
        auto old = parsePartMarker (plan.removeMarkers.front().name);
        mark.name = (old.name.isNotEmpty() ? old.name + " " : juce::String()) + juce::String (energy);
        mark.number = plan.removeMarkers.front().number;
    }
    plan.addMarkers.push_back (mark);
    plan.name = "Hedron: marker " + mark.name;
    const auto bar = barOf (where);
    processor.getReaper().applyEdit (plan, channel);
    stale = true;
    say ("Marker \"" + mark.name + "\" at bar " + bar + ".");
}

void TimelinePage::dropMarkerWords (const juce::String& markWords)
{
    if (! connected) return;
    const double at = playing ? playhead : editCursor;
    double where = at;
    if (! data.grid.empty())
    {
        const double a = barAtOrBefore (data.grid, at), b = barAfter (data.grid, at);
        where = (b > at && b - at < at - a) ? b : a;
    }
    int number = 0;
    EditPlan plan;
    for (const auto& m : data.markers)
    {
        if (m.region) continue;
        number = juce::jmax (number, m.number);
        if (std::abs (m.time - where) < 0.05 && ! m.name.startsWith ("!")) plan.markers.push_back (sl::renameMarker (m, markWords));
    }
    if (plan.markers.empty())
    {
        TimelineMarker mark;
        mark.time = where; mark.number = number + 1; mark.name = markWords;
        plan.addMarkers.push_back (mark);
    }
    plan.name = "Hedron: marker " + markWords;
    const auto bar = barOf (where);
    processor.getReaper().applyEdit (plan, channel);
    stale = true;
    say ("Marker \"" + markWords + "\" (again) at bar " + bar + ".");
}

void TimelinePage::markRow (Ui& u, int x, int y, int w)
{
    const auto& c = u.c;
    int bx = x + u.tx (x, y + 3, w >= 640 ? "New part: keys 1 (calm) to 5 (loudest)" : "New part: keys 1 to 5", c.dim) + 12;
    const auto again = songMarkWords();
    if (again.empty()) return;
    bx += u.tx (bx, y + 3, "Again", c.dim) + 6;
    for (int i = 0; i < (int) again.size() && i < 26; ++i)
    {
        const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + i));
        const auto label = letter + " " + Ui::fit (again[(size_t) i], 14);
        if (bx + Ui::btnW (label) > x + w) break;   // the rest have their keys
        BtnOpts o; o.icon = "flag";
        o.tip = "This part again, on the nearest bar (key " + letter + "): a marker \"" + again[(size_t) i] + "\"";
        o.act = [this, phrase = again[(size_t) i]] { dropMarkerWords (phrase); };
        bx += u.btn (id ("again", i), bx, y, label, o) + 3;
    }
}

//==============================================================================
// the menus

void TimelinePage::speedMenu (double beats, float current, std::function<void (float)> set)
{
    std::vector<MenuItem> m;
    for (const float sp : noteSpeeds())
    {
        const auto name = normalSpeed (sp) ? juce::String ("Normal") : speedLabel (sp) + (sp > 1.0f ? " faster" : " slower");
        m.push_back (item (name + "   (" + noteValueName (beats / sp) + ")", [set, sp] { set (sp); }, std::abs (sp - current) < 1.0e-3f));
    }
    ui->menu (std::move (m), ui->mouse.x, ui->mouse.y);
}

void TimelinePage::hitMenu (int hitIndex)
{
    if (! juce::isPositiveAndBelow (hitIndex, (int) lanes.hits.size())) return;
    const auto hit = lanes.hits[(size_t) hitIndex];
    // the picked hits with it, when it's one of them
    std::vector<PadHit> targets;
    if (isHitPicked (hit) && selection.size() > 1) targets = pickedHits(); else targets = { hit };
    int preset = -1;
    std::vector<int> fixtures;
    juce::String name;
    processor.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (hit.pad, (int) s.flashes.size()))
        {
            preset = s.flashes[(size_t) hit.pad].preset;
            fixtures = s.flashes[(size_t) hit.pad].fixtures;
            name = s.flashes[(size_t) hit.pad].name;
        }
    });
    auto remove = [this, targets]
    {
        EditPlan plan;
        for (const auto& h : targets) plan.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
        plan.name = targets.size() == 1 ? "Hedron: erase hits" : "Hedron: delete hits";
        selection.clear();
        commit (plan, false);
    };
    const double fx = fastestEffect (preset, fixtures);
    // a pad whose look doesn't move has nothing to set: the right button takes the hit out, as the eraser does
    if (fx <= 0.0 || tool == Tool::Erase) { remove(); return; }
    const float current = speedForVelocity (hit.velocity);
    std::vector<MenuItem> m;
    m.push_back (caption ("Pad " + juce::String (hit.pad + 1) + " " + name + (targets.size() > 1 ? "  (" + juce::String ((int) targets.size()) + " hits)" : juce::String())));
    m.push_back (item ("Speed" + (speedLabel (current).isEmpty() ? juce::String() : "  " + speedLabel (current)), [this, targets, fx, current]
    {
        speedMenu (fx, current, [this, targets] (float speed)
        {
            EditPlan plan;
            for (const auto& h : targets)
            {
                plan.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity });
                plan.add.push_back ({ h.start, h.end, flash0 + h.pad, velocityForSpeed (speed) });
            }
            plan.name = "Hedron: hit speed";
            commit (plan, true);
            say (juce::String ((int) targets.size()) + (targets.size() == 1 ? " hit" : " hits") + " at " + (normalSpeed (speed) ? juce::String ("normal speed.") : speedLabel (speed) + " speed."));
        });
    }, false, false, "The pad's effects faster or slower for this hit"));
    m.push_back ({});
    m.push_back (item (targets.size() > 1 ? "Delete the " + juce::String ((int) targets.size()) + " hits" : juce::String ("Delete"), remove));
    ui->menu (std::move (m), ui->mouse.x, ui->mouse.y);
}

void TimelinePage::padFilterMenu (int x, int y)
{
    std::vector<MenuItem> m;
    auto set = [this] (juce::String f) { padFilter = f; sl::ui::uiSettings().setValue ("timelinePadFilter", padFilter); rowScroll = 0; };
    m.push_back (item ("All pads", [set] { set ({}); }, padFilter.isEmpty()));
    m.push_back (item ("Used pads", [set] { set ("*used"); }, padFilter == "*used"));
    if (! groups.empty()) m.push_back ({});
    for (const auto& g : groups) m.push_back (item (g.name, [set, n = g.name] { set (n); }, padFilter == g.name));
    ui->menu (std::move (m), x, y);
}

void TimelinePage::patternMenu (int x, int y)
{
    std::vector<MenuItem> m;
    const auto& patterns = hitPatterns();
    // (the grid step it goes by now, in the caption: "Every grid step" means that one)
    juce::String step = "?";
    for (const auto& g : gridSizes()) if (std::abs (g.qn - gridQN) < 1.0e-6) step = g.qn == 0.0 ? juce::String ("Adaptive, as zoomed") : g.name;
    m.push_back (caption ("What Paint lays down (the grid: " + step + ")"));
    for (int i = 0; i < (int) patterns.size(); ++i)
        m.push_back (item (patterns[(size_t) i].name, [this, i] { paintPattern = i; sl::ui::uiSettings().setValue ("timelinePattern", i); if (! showMode) setTool (Tool::Paint); }, i == paintPattern));
    ui->menu (std::move (m), x, y, 0, 18);
}

void TimelinePage::emptyPartsMenu (double t)
{
    std::vector<MenuItem> m;
    m.push_back (caption ("No part here yet"));
    m.push_back (item ("Add a part here (bar " + barOf (t) + ")", [this, t]
    {
        askWords ("Add a part at bar " + barOf (t),
                  "Name it like a marker: the part's name, 1 to 5 for how loud, and colour or movement words if you like (\"Bridge 3 purple sweep\", \"Chorus 4 blue chase\").",
                  "Intro 2", "Add", [this, t] (juce::String phrase)
                  {
                      // the song's parts are made from its markers, with this one more (as Song, Parts from markers)
                      TimelineMarker mark;
                      mark.time = t; mark.name = phrase;
                      tools.buildPartsFromMarkers (t, { mark });
                  });
    }, false, false, "Makes the song's parts from its markers, with a new one here"));
    ui->menu (std::move (m), ui->mouse.x, ui->mouse.y);
}

void TimelinePage::partMenu (int blockIndex, double t)
{
    if (! juce::isPositiveAndBelow (blockIndex, (int) lanes.parts.size())) return;
    const auto b = lanes.parts[(size_t) blockIndex];
    if (! juce::isPositiveAndBelow (b.item, (int) data.items.size())) return;
    const auto theItem = data.items[(size_t) b.item];
    const int mx = ui->mouse.x, my = ui->mouse.y;

    // what the song and the library hold
    using Named = std::vector<std::pair<juce::String, int>>;
    Named parts, myLooks, factoryLooks;
    SongPart cur;
    Preset curLook;
    int firstNote = 0, flashFirst = 96;
    bool palette = false;
    processor.readShow ([&] (const Show& s)
    {
        firstNote = s.midiIn.firstNote;
        flashFirst = s.midiIn.flashFirstNote;
        if (juce::isPositiveAndBelow (b.song, (int) s.songs.size()))
        {
            palette = s.songs[(size_t) b.song].palette.isSet();
            for (const auto& p : s.songs[(size_t) b.song].parts) parts.push_back ({ p.label, p.preset });
            if (juce::isPositiveAndBelow (b.part, (int) s.songs[(size_t) b.song].parts.size())) cur = s.songs[(size_t) b.song].parts[(size_t) b.part];
        }
        if (juce::isPositiveAndBelow (b.preset, (int) s.presets.size())) curLook = s.presets[(size_t) b.preset];
        for (int i = 0; i < (int) s.presets.size(); ++i)
            if (! s.presets[(size_t) i].isEmpty()) (isUserPreset (i) ? myLooks : factoryLooks).push_back ({ s.presets[(size_t) i].name, i });
    });
    const int song = b.song, part = b.part;
    const bool known = song >= 0 && part >= 0;
    auto lookItems = [this, song, part, preset = b.preset] (const Named& looks)
    {
        std::vector<MenuItem> m;
        for (const auto& l : looks) m.push_back (item (l.first, [this, song, part, lookId = l.second] { setPartLook (song, part, lookId); }, l.second == preset));
        return m;
    };
    auto fadesSaid = [this, label = b.label] (const SongPart& f)
    {
        say (label + ": fade in " + partFadeDescription (f) + ", fade out " + (f.fadeOutBeats > 0.0f ? fadeDescription (0.0f, f.fadeOutBeats) : juce::String ("none"))
             + ", ramp " + partRampDescription (f) + " (every time it comes in the song).");
    };

    std::vector<MenuItem> m;
    m.push_back (caption (known ? "Part " + juce::String (part + 1) + ": " + b.label : b.label));
    if (known)
    {
        // the look: for every time this part comes in the song
        m.push_back (item ("Look (every \"" + b.label + "\" in the song)", [this, mx, my, parts, myLooks, factoryLooks, lookItems]
        {
            Named used;
            for (const auto& list : { myLooks, factoryLooks })
                for (const auto& l : list)
                    if (std::any_of (parts.begin(), parts.end(), [&] (const auto& p) { return p.second == l.second; })) used.push_back (l);
            auto items = lookItems (used);
            items.push_back ({});
            items.push_back (item ("My looks", [this, mx, my, myLooks, lookItems] { ui->menu (lookItems (myLooks), mx, my); }, false, myLooks.empty()));
            items.push_back (item ("Factory looks", [this, mx, my, factoryLooks, lookItems] { ui->menu (lookItems (factoryLooks), mx, my); }, false, factoryLooks.empty()));
            ui->menu (std::move (items), mx, my);
        }, false, false, "Another look for this part, every time it comes: the looks the song uses first"));
        m.push_back (item ("Another look", [this, blockIndex] { anotherLook (blockIndex); }, false, false, "The next best look for the part's words; again for the one after"));
        m.push_back (item ("Keep this look when building from markers", [this, song, part, keep = b.keep] { setPartFlag (song, part, true, ! keep); }, b.keep));
        m.push_back (item (palette ? "Keep the look's own colours (not the song's)" : "Keep the look's own colours (the song has no palette)",
                           [this, song, part, own = b.ownColours] { setPartFlag (song, part, false, ! own); }, b.ownColours));

        // its musical fades (every time it comes in the song)
        m.push_back (item ("Fade in: " + partFadeDescription (cur, juce::isPositiveAndBelow (b.preset, kAllPresets) ? &curLook : nullptr), [this, mx, my, cur, song, part, fadesSaid]
        {
            std::vector<MenuItem> items;
            for (int i = 0; i < (int) partFadeInChoices().size(); ++i)
                items.push_back (item (partFadeInChoices()[(size_t) i].name, [this, cur, song, part, i, fadesSaid]
                {
                    auto f = cur; f.fadeByHand = true;
                    setPartFadeIn (f, partFadeInChoices()[(size_t) i]);
                    setPartFades (song, part, f, "part fade in");
                    fadesSaid (f);
                }, i == partFadeInChoice (cur)));
            ui->menu (std::move (items), mx, my);
        }));
        m.push_back (item ("Fade out before the next part: " + (cur.fadeOutBeats > 0.0f ? fadeDescription (0.0f, cur.fadeOutBeats) : juce::String ("none")), [this, mx, my, cur, song, part, fadesSaid]
        {
            std::vector<MenuItem> items;
            for (int i = 0; i < (int) partFadeOutChoices().size(); ++i)
                items.push_back (item (partFadeOutChoices()[(size_t) i].second, [this, cur, song, part, i, fadesSaid]
                {
                    auto f = cur; f.fadeByHand = true;
                    f.fadeOutBeats = partFadeOutChoices()[(size_t) i].first;
                    setPartFades (song, part, f, "part fade out");
                    fadesSaid (f);
                }, i == partFadeOutChoice (cur)));
            ui->menu (std::move (items), mx, my);
        }));
        m.push_back (item ("Ramp over the part: " + partRampDescription (cur), [this, mx, my, cur, song, part, fadesSaid]
        {
            std::vector<MenuItem> items;
            for (int i = 0; i < (int) partRampChoices().size(); ++i)
                items.push_back (item (partRampChoices()[(size_t) i].name, [this, cur, song, part, i, fadesSaid]
                {
                    auto f = cur; f.fadeByHand = true;
                    f.rampFrom = partRampChoices()[(size_t) i].from; f.rampTo = partRampChoices()[(size_t) i].to;
                    setPartFades (song, part, f, "part ramp");
                    fadesSaid (f);
                }, i == partRampChoice (cur)));
            ui->menu (std::move (items), mx, my);
        }));

        m.push_back (item ("Play another part here", [this, mx, my, parts, part, firstNote, flashFirst, theItem, b]
        {
            std::vector<MenuItem> items;
            for (int i = 0; i < (int) parts.size(); ++i)
                items.push_back (item (juce::String (i + 1) + " " + parts[(size_t) i].first, [this, theItem, b, firstNote, i]
                {
                    auto plan = swapPartNote (theItem, b.start, b.pitch, firstNote + i);
                    // its marker says the other part's words now, so building from markers again keeps the change
                    if (const int mk = markerOfBlock (b); mk >= 0)
                    {
                        const auto phrase = wordsForPart (b.song, i);
                        if (phrase.isNotEmpty() && phrase != data.markers[(size_t) mk].name) plan.markers.push_back (sl::renameMarker (data.markers[(size_t) mk], phrase));
                    }
                    commit (plan, false);
                }, i == part, firstNote + i >= flashFirst));
            ui->menu (std::move (items), mx, my);
        }));
        m.push_back (item ("Rename this part", [this, song, part, old = cur.label]
        {
            askWords ("Rename part", "The part's name, for every time it comes in the song:", old, "Rename",
                      [this, song, part, old] (juce::String name) { renamePart (song, part, old, name); });
        }));
        // the look's effects faster or slower, for this part change only
        if (const double fx = fastestEffect (b.preset, {}); fx > 0.0)
        {
            const float now = speedForVelocity (b.velocity);
            m.push_back (item ("Speed (this time only)" + (speedLabel (now).isEmpty() ? juce::String() : "  " + speedLabel (now)), [this, fx, now, theItem, b]
            {
                speedMenu (fx, now, [this, theItem, b] (float speed)
                {
                    auto plan = setNoteVelocity (theItem, b.start, b.pitch, velocityForSpeed (speed));
                    plan.name = "Hedron: part speed";
                    commit (plan, false);
                    if (! playing && b.song >= 0 && b.part >= 0 && processor.getCurrentPart() == b.part) processor.getEngine().setLookSpeed (speed);
                    say (b.label + (normalSpeed (speed) ? juce::String (": normal speed.") : ": " + speedLabel (speed) + " speed, this time only."));
                });
            }));
        }
    }
    if (const int marker = markerOfBlock (b); marker >= 0)
        m.push_back (item ("Marker words (\"" + data.markers[(size_t) marker].name + "\")", [this, marker] { renameMarker (marker); }));
    m.push_back ({});
    {
        // a part change inside this part: a new part, or one the song has (a chorus again)
        const bool can = known && t > b.start + 0.05 && t < b.end - 0.05;
        m.push_back (item ("Part change at bar " + barOf (t), [this, mx, my, parts, part, firstNote, flashFirst, blockIndex, t]
        {
            std::vector<MenuItem> items;
            items.push_back (item ("New part", [this, blockIndex, t]
            {
                askWords ("New part at bar " + barOf (t),
                          "Name it like a marker: the part's name, 1 to 5 for how loud, and colour or movement words if you like (\"Bridge 3 purple sweep\", \"Chorus 4 blue chase\").",
                          "Bridge 3", "Add", [this, blockIndex, t] (juce::String phrase) { addNewPart (blockIndex, t, phrase); });
            }));
            items.push_back ({});
            for (int i = 0; i < (int) parts.size(); ++i)
                items.push_back (item (juce::String (i + 1) + " " + parts[(size_t) i].first, [this, blockIndex, t, i] { addPartChangeTo (blockIndex, t, i); },
                                       false, firstNote + i >= flashFirst || i == part));
            ui->menu (std::move (items), mx, my);
        }, false, ! can, can ? juce::String ("From there on another part plays: a new one, or one the song has") : juce::String ("Click inside the part, where the change should be")));
    }
    if (isPartPicked (b) && partSelection.size() > 1)
        m.push_back (item ("Remove the " + juce::String ((int) partSelection.size()) + " picked part changes", [this] { removePickedParts(); }));
    else
        m.push_back (item ("Remove this part change", [this, key = NoteKey { b.start, b.pitch }] { partSelection = { key }; removePickedParts(); },
                           false, false, "The part before carries on"));
    ui->menu (std::move (m), mx, my);
}

//==============================================================================
// the pointer

void TimelinePage::partsDown (const Pointer& m, const juce::ModifierKeys& k)
{
    const int block = partBlockAt (downTime);
    if (const int fb = fadeHandleAt (m.x, m.y); fb >= 0 && ! k.isShiftDown())
    {
        // the fade handle: drag it to set the part's fade in
        gesture = Gesture::PartFade;
        partFadeBlock = fb;
        const auto& b = lanes.parts[(size_t) fb];
        partFadeBeats = juce::jmax (0.0, timeToQN (data.grid, fadeInEnd (b, b.fadeBeats, b.fadeMs)) - timeToQN (data.grid, b.start));
        return;
    }
    if (const int edge = partBoundaryAt (m.x); edge >= 0 && ! k.isShiftDown())
    {
        gesture = Gesture::PartMove;
        partMoveBlock = edge;
        partMoveTo = lanes.parts[(size_t) edge].start;
        return;
    }
    // a click picks the part (and goes there), Shift-click adds or takes away, a drag picks every part it touches
    gesture = Gesture::PartSelect;
    partDownBlock = block;
    partSelectionAtDown = k.isShiftDown() ? partSelection : std::vector<NoteKey>();
}

void TimelinePage::padsDown (const Pointer& m, const juce::ModifierKeys& k)
{
    const int pad = padRowAt (m.y);
    downRow = pad;
    if (pad < 0 || m.x < px0) return;
    const bool free = k.isAltDown();
    downHit = hitAt (m.x, m.y);

    if (tool == Tool::Erase)
    {
        gesture = Gesture::Erase;
        if (downHit >= 0) ghostRemove.push_back (downHit);
        return;
    }
    if (tool == Tool::Paint)
    {
        gesture = Gesture::Paint;
        const auto& patterns = hitPatterns();
        const auto stroke = paintPattern > 0 && paintPattern < (int) patterns.size()
                              ? patternStroke (data.grid, patterns[(size_t) paintPattern], downTime, downTime, flash0 + pad, lanes.hits, pad)
                              : paintStroke (data.grid, free ? 0.0625 : effectiveGrid(), downTime, downTime, flash0 + pad, lanes.hits, pad);
        for (const auto& a : stroke) ghostAdd.push_back ({ a.start, a.end, pad });
        holdToDownbeats (ghostAdd, data.grid, padDownbeat);
        previewPad (pad);
        return;
    }
    if (downHit >= 0)
    {
        const auto& h = lanes.hits[(size_t) downHit];
        const NoteKey key { h.start, flash0 + h.pad };
        if (tool == Tool::Draw && std::abs (m.x - tx (h.end)) < 4 && tx (h.end) - tx (h.start) > 6)
        {
            gesture = Gesture::Resize;
            selection = { key };
        }
        else
        {
            gesture = Gesture::Move;
            copyDrag = k.isCommandDown();
            if (k.isShiftDown() && tool == Tool::Select)
            {
                // shift-click adds or takes away one hit
                auto it = std::find (selection.begin(), selection.end(), key);
                if (it != selection.end()) selection.erase (it); else selection.push_back (key);
                gesture = Gesture::None;
            }
            else if (! isHitPicked (h))
                selection = { key };
        }
        previewPad (pad);
        return;
    }
    if (tool == Tool::Select)
    {
        gesture = Gesture::Marquee;
        selectionAtDown = k.isShiftDown() ? selection : std::vector<NoteKey>();
        selection = selectionAtDown;
        return;
    }
    // Draw on empty space: a new hit in the grid cell under the pointer
    gesture = Gesture::DrawNew;
    const double start = snapDown (downTime, free);
    const double end = free ? start + 0.1 : nextGridLine (data.grid, effectiveGrid(), start);
    ghostAdd = { { start, end, pad } };
    holdToDownbeats (ghostAdd, data.grid, padDownbeat);   // a pad that holds to the next downbeat
    previewPad (pad);
}

void TimelinePage::lightsDrag (const Pointer& m, const juce::ModifierKeys& k)
{
    const bool free = k.isAltDown();
    const double t = xt (m.x);
    std::vector<int> pads;
    for (const auto& r : rows) if (r.kind == Row::Pad) pads.push_back (r.index);
    switch (gesture)
    {
        case Gesture::PartSelect:
            if (dragged)
            {
                marquee = juce::Rectangle<int>::leftTopRightBottom (juce::jmax (px0, juce::jmin (downX, m.x)), partsY + 1, juce::jmin (px0 + pw, juce::jmax (downX, m.x)), partsY + partsH - 1);
                const double a = juce::jmin (downTime, t), b = juce::jmax (downTime, t);
                partSelection = partSelectionAtDown;
                for (const auto& p : lanes.parts)
                    if (p.end > a && p.start < b && ! isPartPicked (p)) partSelection.push_back ({ p.start, p.pitch });
                if (! partSelection.empty()) selection.clear();
            }
            break;

        case Gesture::PartFade:
            if (juce::isPositiveAndBelow (partFadeBlock, (int) lanes.parts.size()))
            {
                // in beats from the part's start, on the grid (Alt: free, to a 1/16), at most 4 bars and the part
                const auto& b = lanes.parts[(size_t) partFadeBlock];
                const double q0 = timeToQN (data.grid, b.start);
                double beats = timeToQN (data.grid, free ? t : snapNearest (t, false)) - q0;
                beats = free ? std::round (beats * 4.0) / 4.0 : beats;
                partFadeBeats = juce::jlimit (0.0, juce::jmin (16.0, timeToQN (data.grid, b.end) - q0), beats < 0.125 ? 0.0 : beats);
            }
            break;

        case Gesture::PartMove:
            if (juce::isPositiveAndBelow (partMoveBlock, (int) lanes.parts.size()))
            {
                // between the part change before and the one after, inside the song's item
                const auto& b = lanes.parts[(size_t) partMoveBlock];
                double lo = juce::isPositiveAndBelow (b.item, (int) data.items.size()) ? data.items[(size_t) b.item].start : 0.0;
                if (partMoveBlock > 0 && lanes.parts[(size_t) partMoveBlock - 1].item == b.item) lo = lanes.parts[(size_t) partMoveBlock - 1].start + 0.05;
                const double hi = b.end - 0.05;
                partMoveTo = juce::jlimit (lo, juce::jmax (lo, hi), snapNearest (t, free));
            }
            break;

        case Gesture::Paint:
            if (juce::isPositiveAndBelow (downRow, kNumFlashes))
            {
                const int pad = downRow;
                ghostAdd.clear();
                const auto& patterns = hitPatterns();
                const auto stroke = paintPattern > 0 && paintPattern < (int) patterns.size()
                                      ? patternStroke (data.grid, patterns[(size_t) paintPattern], downTime, t, flash0 + pad, lanes.hits, pad)
                                      : paintStroke (data.grid, free ? 0.0625 : effectiveGrid(), downTime, t, flash0 + pad, lanes.hits, pad);
                for (const auto& a : stroke) ghostAdd.push_back ({ a.start, a.end, pad });
                holdToDownbeats (ghostAdd, data.grid, padDownbeat);
            }
            break;

        case Gesture::Erase:
            if (const int hit = hitAt (m.x, m.y); hit >= 0 && std::find (ghostRemove.begin(), ghostRemove.end(), hit) == ghostRemove.end()) ghostRemove.push_back (hit);
            break;

        case Gesture::DrawNew:
            if (! ghostAdd.empty())
            {
                auto& a = ghostAdd.front();
                const double end = free ? t : nextGridLine (data.grid, effectiveGrid(), snapDown (t, false));
                a.end = juce::jmax (end, free ? a.start + 0.02 : nextGridLine (data.grid, effectiveGrid(), a.start));
                holdToDownbeats (ghostAdd, data.grid, padDownbeat);
            }
            break;

        case Gesture::Resize:
            if (juce::isPositiveAndBelow (downHit, (int) lanes.hits.size()))
            {
                auto h = lanes.hits[(size_t) downHit];
                h.end = juce::jmax (h.start + 0.02, snapNearest (t, free));
                ghostRemove = { downHit };
                ghostAdd = { h };
            }
            break;

        case Gesture::Move:
            if (dragged && juce::isPositiveAndBelow (downHit, (int) lanes.hits.size()))
            {
                const auto& anchor = lanes.hits[(size_t) downHit];
                const double dt = snapNearest (anchor.start + (t - downTime), free) - anchor.start;
                // the row under the pointer (between two groups: the one above)
                int under = -1;
                for (int y = juce::jlimit (bodyY, bodyY + juce::jmax (0, bodyH - 1), m.y); under < 0 && y >= bodyY; y -= 6) under = padRowAt (y);
                const int dRows = under >= 0 && rowOfPad (downRow) >= 0 ? rowOfPad (under) - rowOfPad (downRow) : 0;
                ghostAdd.clear();
                ghostRemove.clear();
                for (int i = 0; i < (int) lanes.hits.size(); ++i)
                {
                    const auto& h = lanes.hits[(size_t) i];
                    if (! isHitPicked (h)) continue;
                    if (! copyDrag) ghostRemove.push_back (i);
                    auto moved = h;
                    moved.start = juce::jmax (0.0, h.start + dt);
                    moved.end = juce::jmax (moved.start + 0.005, h.end + dt);
                    if (const int at = rowOfPad (h.pad); at >= 0) moved.pad = pads[(size_t) juce::jlimit (0, (int) pads.size() - 1, at + dRows)];
                    ghostAdd.push_back (moved);
                }
            }
            break;

        case Gesture::Marquee:
        {
            marquee = juce::Rectangle<int>::leftTopRightBottom (juce::jmin (downX, m.x), juce::jmin (downY, m.y), juce::jmax (downX, m.x), juce::jmax (downY, m.y))
                          .getIntersection ({ px0, bodyY, pw, bodyH });
            selection = selectionAtDown;
            const double a = xt (marquee.getX()), b = xt (marquee.getRight());
            for (const auto& h : lanes.hits)
            {
                if (h.start > b) break;
                const auto* r = findRow (Row::Pad, h.pad);
                if (r == nullptr || juce::jmax (h.end, h.start + 0.01) < a) continue;
                const int top = rowTop (*r);
                if (top + r->h <= marquee.getY() || top > marquee.getBottom()) continue;
                if (! isHitPicked (h)) selection.push_back ({ h.start, flash0 + h.pad });
            }
            break;
        }
        case Gesture::None: case Gesture::Seek: case Gesture::TimeSelect: case Gesture::PadPress: case Gesture::Pan: case Gesture::HitMenu: case Gesture::ClipMenu:
        case Gesture::MidiMove: case Gesture::MidiErase: case Gesture::MidiMarquee: case Gesture::MidiAdd: case Gesture::CountResize:
            break;
    }
}

void TimelinePage::lightsUp()
{
    auto plan = [&] (const juce::String& name)
    {
        EditPlan p;
        p.name = "Hedron: " + name;
        for (int i : ghostRemove)
            if (juce::isPositiveAndBelow (i, (int) lanes.hits.size())) { const auto& h = lanes.hits[(size_t) i]; p.remove.push_back ({ h.start, h.end, flash0 + h.pad, h.velocity }); }
        for (const auto& a : ghostAdd) p.add.push_back ({ a.start, a.end, flash0 + a.pad, a.velocity });
        return p;
    };
    const juce::String padName = juce::isPositiveAndBelow (downRow, kNumFlashes) ? padNames[(size_t) downRow] : juce::String();
    switch (gesture)
    {
        case Gesture::Paint:   commit (plan ("paint " + padName), false); break;
        case Gesture::Erase:   if (! ghostRemove.empty()) { selection.clear(); commit (plan ("erase hits"), false); } break;
        case Gesture::DrawNew: commit (plan ("draw " + padName), true); break;
        case Gesture::Resize:  commit (plan ("hit length"), true); break;
        case Gesture::Move:
            if (dragged && ! ghostAdd.empty()) commit (plan (copyDrag ? "copy hits" : "move hits"), true);
            else if (tool == Tool::Select && juce::isPositiveAndBelow (downHit, (int) lanes.hits.size()) && ! mods.isShiftDown())
                selection = { { lanes.hits[(size_t) downHit].start, flash0 + lanes.hits[(size_t) downHit].pad } };   // a click on one of several picked: only it
            break;

        case Gesture::PartSelect:
            if (! dragged)
            {
                if (juce::isPositiveAndBelow (partDownBlock, (int) lanes.parts.size()))
                {
                    const auto& b = lanes.parts[(size_t) partDownBlock];
                    const NoteKey key { b.start, b.pitch };
                    if (mods.isShiftDown())
                    {
                        partSelection = partSelectionAtDown;
                        auto it = std::find (partSelection.begin(), partSelection.end(), key);
                        if (it != partSelection.end()) partSelection.erase (it); else partSelection.push_back (key);
                    }
                    else partSelection = { key };
                    if (! partSelection.empty()) selection.clear();
                }
                else if (! mods.isShiftDown()) partSelection.clear();
                if (! mods.isShiftDown()) seekTo (snapNearest (downTime, mods.isAltDown()), true);   // a plain click still goes there
            }
            partDownBlock = -1;
            if (partSelection.size() > 1) say (juce::String ((int) partSelection.size()) + " part changes picked: X removes them (Esc lets go).");
            break;

        case Gesture::PartFade:
            if (juce::isPositiveAndBelow (partFadeBlock, (int) lanes.parts.size()) && dragged)
            {
                const auto b = lanes.parts[(size_t) partFadeBlock];
                SongPart fades;
                processor.readShow ([&] (const Show& s)
                {
                    if (juce::isPositiveAndBelow (b.song, (int) s.songs.size()) && juce::isPositiveAndBelow (b.part, (int) s.songs[(size_t) b.song].parts.size()))
                        fades = s.songs[(size_t) b.song].parts[(size_t) b.part];
                });
                fades.ownFade = true;
                fades.fadeBeats = (float) (std::round (partFadeBeats * 16.0) / 16.0);
                fades.fadeMs = 0.0f;
                fades.fadeByHand = true;
                setPartFades (b.song, b.part, fades, "part fade in");
                say (b.label + ": fade in " + (fades.fadeBeats <= 0.0f ? juce::String ("cut") : fadeDescription (0.0f, fades.fadeBeats)) + " (every time it comes in the song).");
            }
            partFadeBlock = -1;
            break;

        case Gesture::PartMove:
            if (juce::isPositiveAndBelow (partMoveBlock, (int) lanes.parts.size()))
            {
                const auto b = lanes.parts[(size_t) partMoveBlock];
                if (std::abs (partMoveTo - b.start) > 1.0e-4 && juce::isPositiveAndBelow (b.item, (int) data.items.size()))
                {
                    auto move = movePartChange (data.items[(size_t) b.item], data.markers, b.start, partMoveTo, b.pitch);
                    // the start time Hedron keeps for the part (stage mode's PART buttons) moves with it
                    const int song = b.song, part = b.part;
                    const double from = b.start, to = partMoveTo;
                    auto setSeconds = [proc = &processor, song, part] (double was, double now)
                    {
                        proc->editShow ([=] (Show& s)
                        {
                            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                                if (auto& p = s.songs[(size_t) song].parts[(size_t) part]; std::abs (p.seconds - was) < 0.1) p.seconds = now;
                        });
                    };
                    int skipped = 0;
                    if (processor.getReaper().applyEdit (move, channel, &skipped, [setSeconds, from, to] { setSeconds (to, from); }, [setSeconds, from, to] { setSeconds (from, to); }))
                    {
                        setSeconds (from, to);
                        say ("Part change moved to bar " + barOf (to) + (move.markers.empty() ? juce::String (".") : juce::String (" (with its marker).")));
                        partSelection.clear();
                        stale = true;
                    }
                }
            }
            partMoveBlock = -1;
            break;

        case Gesture::None: case Gesture::Seek: case Gesture::TimeSelect: case Gesture::PadPress: case Gesture::Pan: case Gesture::HitMenu: case Gesture::ClipMenu:
        case Gesture::MidiMove: case Gesture::MidiErase: case Gesture::MidiMarquee: case Gesture::MidiAdd: case Gesture::CountResize: case Gesture::Marquee:
            break;
    }
}

//==============================================================================
bool TimelinePage::lightsKey (const juce::KeyPress& k, juce::juce_wchar c, bool cmd)
{
    const auto km = k.getModifiers();
    const bool del = k.isKeyCode (juce::KeyPress::deleteKey) || k.isKeyCode (juce::KeyPress::backspaceKey);
    if (! cmd && ! km.isAltDown())
    {
        // edit keys as plain letters too (the old Timeline tab's, kept)
        if (c == 'h') { drumFlashesAgain(); return true; }
        if (c == 'c') { copyHits(); return true; }
        if (c == 'v') { pasteHits(); return true; }
        if (c == 'x' && ! partSelection.empty()) { removePickedParts(); return true; }
        if (c == 'x') { copyHits(); deleteHits(); return true; }
        if (c == 'r') { repeatHits(); return true; }
        if (c == 'a' && ! selection.empty()) { alternateHits(); return true; }
    }
    if ((del || (cmd && c == 'x')) && ! partSelection.empty()) { removePickedParts(); return true; }
    if (del) { deleteHits(); return true; }
    if (cmd && c == 'a') { pickAllInSong(); return true; }
    if (cmd && c == 'c') { copyHits(); return true; }
    if (cmd && c == 'x') { copyHits(); deleteHits(); return true; }
    if (cmd && c == 'v') { pasteHits(); return true; }
    if (cmd && c == 'd') { repeatHits(); return true; }
    const bool left = k.isKeyCode (juce::KeyPress::leftKey), right = k.isKeyCode (juce::KeyPress::rightKey);
    if ((left || right) && ! selection.empty())
    {
        const auto hits = pickedHits();
        if (hits.empty()) return true;
        double first = hits.front().start;
        for (const auto& h : hits) first = juce::jmin (first, h.start);
        const double q = effectiveGrid();
        const double target = right ? nextGridLine (data.grid, q, first) : gridLineAtOrBefore (data.grid, q, first - 1.0e-4);
        moveHits (target - first, 0, "nudge hits");
        return true;
    }
    if ((k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::downKey)) && ! selection.empty())
    {
        moveHits (0.0, k.isKeyCode (juce::KeyPress::upKey) ? -1 : 1, "move hits to another pad");
        return true;
    }
    return false;
}

//==============================================================================
// drawing

void TimelinePage::drawParts (Ui& u)
{
    auto& s = u.s; const auto& c = u.c;
    const int right = px0 + pw, y = partsY;
    {
        auto& r = u.region ("tlparts", px0, y, pw, partsH);
        arm (r);
        r.tip = showMode ? "The light show's parts: a click goes there" : "No part here: double-click to add one";
    }
    const int current = partBlockAt (playhead);
    for (int i = 0; i < (int) lanes.parts.size(); ++i)
    {
        const auto& b = lanes.parts[(size_t) i];
        const int a = tx (b.start), e = tx (b.end);
        if (e < px0 || a > right) continue;
        const bool picked = ! showMode && isPartPicked (b), known = b.song >= 0 && b.part >= 0;
        const auto real = i < (int) partColours.size() ? partColours[(size_t) i] : juce::Colour();
        const Px col = real.isTransparent() ? c.line : c.real (real);
        s.clip (px0, y, pw, partsH);
        s.vline (a, y + 1, partsH - 1, c.dim);
        // its look's color along the top; where it fades in and out the strip is thinned
        const int x0 = a + 1, x1 = juce::jmax (x0 + 1, e - 1);
        const bool dragging = gesture == Gesture::PartFade && i == partFadeBlock;
        const int fin = juce::jlimit (x0, x1, tx (dragging ? fadeInEnd (b, partFadeBeats, 0.0) : fadeInEnd (b, b.fadeBeats, b.fadeMs)));
        const int fout = b.fadeOutBeats > 0.0f ? juce::jlimit (fin, x1, tx (juce::jlimit (b.start, b.end, qnToTime (data.grid, timeToQN (data.grid, b.end) - (double) b.fadeOutBeats)))) : x1;
        if (fin > x0) s.dots (x0, y + 2, fin - x0, 5, col);
        if (fout > fin) s.fill (fin, y + 2, fout - fin, 5, col);
        if (x1 > fout) s.dots (fout, y + 2, x1 - fout, 5, col);
        const bool handle = ! showMode && known && e - a > 24;
        if (handle) s.fill (fadeHandleX (b) - 1, y + 1, 3, 7, dragging || u.hot (id ("fade", i)) ? c.hot : c.hi);
        if (picked) s.fill (x0, y + 9, x1 - x0, 13, c.sel);
        // its number and name; it stays in sight while the part's start is off to the left
        const auto number = juce::String (b.part + 1);
        const bool numbered = b.part < 0 || b.label.startsWith (number + " ") || b.label == number;
        const auto speed = speedLabel (speedForVelocity (b.velocity));
        const auto text = (numbered ? b.label : number + " " + b.label) + (b.keep ? " (kept)" : "") + (b.ownColours ? " (own colours)" : "") + (speed.isEmpty() ? juce::String() : "  " + speed);
        const int lx = juce::jmax (a, px0) + 3, chars = (e - lx - 3) / 6;
        if (chars >= 1) u.tx (lx, y + 9, Ui::fit (text, chars), picked ? c.on : i == current ? c.hot : known ? c.ink : c.dim);
        s.unclip();

        // what the pointer finds: the part, the edge that moves its change, the handle of its fade in
        const int ra = juce::jmax (a, px0), rb = juce::jmin (e, right);
        if (rb - ra < 1) continue;
        {
            auto& r = u.region (id ("part", i), ra, y, rb - ra, partsH);
            arm (r);
            juce::String tip = (known ? "Part " + number + ": " : juce::String()) + b.label + ", from bar " + barOf (b.start);
            if (b.fadeBeats > 0.0f || b.fadeMs > 0.0f) tip << ", fades in " << fadeDescription (b.fadeMs, b.fadeBeats);
            if (b.fadeOutBeats > 0.0f) tip << ", fades out " << fadeDescription (0.0f, b.fadeOutBeats);
            r.tip = showMode ? tip + ": a click goes there" : tip + ": click to go there, double-click or right-click for its look, fades and name";
        }
        if (showMode) continue;
        if (a - 2 >= px0 && a + 3 <= right)
        {
            auto& r = u.region (id ("partedge", i), a - 2, y + 9, 5, partsH - 9);
            arm (r); r.cursor = Region::ew;
            r.tip = "Drag to move the part change (on the grid; Alt: freely). Its marker moves with it";
        }
        if (handle)
            if (const int fx = fadeHandleX (b); fx - 2 >= px0 && fx + 3 <= right)
            {
                auto& r = u.region (id ("fade", i), fx - 2, y + 1, 5, 8);
                arm (r); r.cursor = Region::ew;
                r.tip = "Drag for the part's fade in, in beats (Alt: quarters of a beat); all the way left: a cut";
            }
    }
    if (gesture == Gesture::PartSelect && dragged && ! marquee.isEmpty())
        s.frame (marquee.getX(), marquee.getY(), marquee.getWidth(), marquee.getHeight(), c.acc, 0, true);
}

void TimelinePage::drawPads (Ui& u)
{
    auto& s = u.s; const auto& c = u.c;
    const int right = px0 + pw, bottom = bodyY + bodyH;
    if (rows.empty())
    {
        u.wrap (px0 + 6, bodyY + 6, pw - 12, padFilter.isEmpty() || padFilter == "*used" ? juce::String ("No flash pads with a look yet: a pad gets its row here once it has one.")
                                                                                         : juce::String ("No pads in this group."), c.dim);
        return;
    }
    const juce::String laneTip = tool == Tool::Select ? "Select: click a hit, or drag a box around several; drag them to move (Ctrl: a copy). Right-click erases (a moving look: its speed)"
                               : tool == Tool::Draw ? "Draw: click for a hit, drag for a longer one; drag a hit's end for its length (Alt: off the grid)"
                               : tool == Tool::Paint ? "Paint: drag along the row for a run of hits"
                                                     : "Erase: click or drag over the hits that should go";
    std::array<int, kNumFlashes> topOf;
    topOf.fill (-100000);
    for (const auto& r : rows)
    {
        const int top = rowTop (r);
        if (r.kind == Row::Pad) topOf[(size_t) r.index] = top;
        if (top + r.h <= bodyY || top >= bottom) continue;
        const int vy = juce::jmax (top, bodyY), vh = juce::jmin (top + r.h, bottom) - vy;
        s.clip (labelX, vy, right - labelX, vh);
        const int chars = (labelW - 6) / 6;
        if (r.kind == Row::Header)
        {
            // a group of lights: its pads follow
            s.dots (labelX, top + 6, right - labelX, 1, c.line);
            s.fill (labelX, top, juce::jmin (chars * 6, textWidth (r.name)) + 6, 12, c.bg);
            u.tx (labelX + 3, top, Ui::fit (r.name, chars), c.info);
            s.unclip();
            auto& reg = u.region (id ("padgroup", r.index), labelX, vy, right - labelX, vh);
            reg.wheel = [this] (float dy, const juce::ModifierKeys& k) { onWheel (dy, k); };
            // the middle button drags the view along here too (the left one does nothing on a group's line)
            reg.anyButton = true;
            reg.down = [this] (const Pointer& m, const juce::ModifierKeys& k) { if (k.isMiddleButtonDown()) onDown (m, k); };
            reg.drag = [this] (const Pointer& m, const juce::ModifierKeys& k) { if (gesture == Gesture::Pan) onDrag (m, k); };
            reg.up = [this] { if (gesture == Gesture::Pan) onUp(); };
            reg.tip = r.name + ": the pads that flash these lights";
            continue;
        }
        const int pad = r.index;
        const auto k = (size_t) pad;
        const bool held = pressedPad == pad;
        const int ty = top + (r.h - 12) / 2;   // (taller rows: the name in the middle)
        if (padDefined[k] && ! padColours[k].isTransparent()) s.fill (labelX + 3, ty + 3, 3, 6, c.real (padColours[k]));
        u.tx (labelX + 9, ty, Ui::fit (juce::String (pad + 1) + " " + padNames[k], chars - 1), held ? c.hot : padDefined[k] ? c.ink : c.dim);
        s.unclip();
        {
            // the pad's name plays it: on for as long as it is held
            auto& reg = u.region (id ("padname", pad), labelX, vy, labelW - 1, vh);
            reg.down = [this, pad] (const Pointer&, const juce::ModifierKeys&) { pressedPad = pad; processor.flashPressed (pad); if (recording) padPlayed (pad, true); };
            reg.up = [this, pad]
            {
                if (pressedPad != pad) return;
                if (recording) { processor.flashReleased (pad); padPlayed (pad, false); }   // (recording: as long as it is held, latching or not)
                else if (! padLatch[(size_t) pad]) processor.flashReleased (pad); else processor.flashPressed (pad);   // a latching pad: press again to turn it back off
                pressedPad = -1;
            };
            reg.wheel = [this] (float dy, const juce::ModifierKeys& km) { onWheel (dy, km); };
            reg.on = held;
            reg.tip = "Pad " + juce::String (pad + 1) + " " + padNames[k] + (padDefined[k] ? juce::String() : juce::String (" (no look yet)")) + ": hold to flash it"
                      + (lanes.hitsPerPad[k] > 0 ? ", " + juce::String (lanes.hitsPerPad[k]) + (lanes.hitsPerPad[k] == 1 ? " hit" : " hits") + " in the set" : juce::String());
        }
        auto& reg = u.region (id ("padrow", pad), px0, vy, pw, vh);
        arm (reg);
        if (tool == Tool::Draw || tool == Tool::Paint) reg.cursor = Region::cross;
        reg.tip = laneTip;
    }

    // the hits, over their rows
    s.clip (px0, bodyY, pw, bodyH);
    const double t0 = xt (px0), t1 = xt (right);
    int regions = 0;
    const int hh = padRowH - 4;   // a hit's height
    auto hitBox = [&] (const PadHit& h, int& x0, int& w0, int& y0)
    {
        x0 = tx (h.start); w0 = juce::jmax (2, tx (h.end) - x0); y0 = topOf[(size_t) juce::jlimit (0, kNumFlashes - 1, h.pad)] + 2;
        return y0 > -1000 && y0 + hh > bodyY && y0 < bottom;
    };
    for (int i = 0; i < (int) lanes.hits.size(); ++i)
    {
        const auto& h = lanes.hits[(size_t) i];
        if (h.start > t1) break;
        if (juce::jmax (h.end, h.start + 0.01) < t0 || ! juce::isPositiveAndBelow (h.pad, kNumFlashes)) continue;
        int x0, w0, y0;
        if (! hitBox (h, x0, w0, y0)) continue;
        const auto k = (size_t) h.pad;
        const Px col = padColours[k].isTransparent() ? c.dim : c.real (padColours[k]);
        const bool going = std::find (ghostRemove.begin(), ghostRemove.end(), i) != ghostRemove.end();
        const bool picked = ! selection.empty() && isHitPicked (h);
        if (going) s.frame (x0, y0, juce::jmax (2, w0), hh, c.line, 0, true);
        else if (h.muted) s.dots (x0, y0, w0, hh, col);
        else s.fill (x0, y0, w0, hh, picked && w0 < 4 ? c.white : col);
        if (picked && ! going) { if (w0 >= 4) s.frame (x0, y0, w0, hh, c.white); s.hline (x0, y0 - 1, w0, c.white); s.hline (x0, y0 + hh, w0, c.white); }
        // a hit at another speed says it, at its start
        if (const auto sp = speedLabel (speedForVelocity (h.velocity)); sp.isNotEmpty() && ! going)
        {
            // (a hit too short for it: just after it, so the hit stays in sight)
            const int ly = y0 + (hh - 12) / 2, lw = textWidth (sp) + 2, lx = w0 >= lw + 4 ? x0 + 1 : x0 + w0 + 1;
            s.fill (lx, ly, lw, 12, c.bg);
            u.tx (lx + 1, ly, sp, c.hi);
        }
        if (regions < 400 && x0 + w0 > px0 && x0 < right)
        {
            ++regions;
            const int ra = juce::jmax (x0, px0), rb = juce::jmin (x0 + w0, right), ya = juce::jmax (y0, bodyY), yb = juce::jmin (y0 + hh, bottom);
            if (rb > ra && yb > ya)
            {
                auto& reg = u.region (id ("hit", i), ra, ya, rb - ra, yb - ya);
                arm (reg);
                const auto speed = speedLabel (speedForVelocity (h.velocity));
                reg.tip = "Pad " + juce::String (h.pad + 1) + " " + padNames[k] + " at bar " + barOf (h.start) + (speed.isEmpty() ? juce::String() : ", " + speed + " speed") + (h.muted ? ", muted" : "")
                          + (tool == Tool::Erase ? ": click to take it out" : tool == Tool::Draw ? ": drag to move it, its end for its length; right-click erases (a moving look: its speed)" : ": drag to move it (Ctrl: a copy); right-click erases (a moving look: its speed)");
            }
        }
    }
    for (const auto& h : ghostAdd)
    {
        int x0, w0, y0;
        if (! juce::isPositiveAndBelow (h.pad, kNumFlashes) || ! hitBox (h, x0, w0, y0)) continue;
        if (w0 >= 3) s.frame (x0, y0, w0, hh, c.hi); else s.fill (x0, y0, w0, hh, c.hi);
    }
    // the take so far, while recording
    for (const auto& h : takeGhost)
    {
        int x0, w0, y0;
        if (! juce::isPositiveAndBelow (h.pad, kNumFlashes) || ! hitBox (h, x0, w0, y0)) continue;
        s.fill (x0, y0, w0, hh, c.bad);
    }
    if (gesture == Gesture::Marquee && dragged && ! marquee.isEmpty())
        s.frame (marquee.getX(), marquee.getY(), marquee.getWidth(), marquee.getHeight(), c.acc, 0, true);
    s.unclip();
}

}
