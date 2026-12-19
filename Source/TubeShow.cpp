#include "TubeShow.h"
#include "UiCommon.h"
#include "HostText.h"
#include "PartFades.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    juce::String lookName (const Show& s, int preset)
    {
        if (! juce::isPositiveAndBelow (preset, (int) s.presets.size())) return "?";
        const auto& p = s.presets[(size_t) preset];
        return p.name.isNotEmpty() ? p.name : "Look " + presetLabel (preset);
    }

    /** A row of a list as Ui::bar draws it, with its region handed back (for a double-click and a menu). */
    Region& rowBar (Ui& u, const std::string& rid, int x, int y, int w, bool current)
    {
        const bool over = u.hot (rid);
        if (current) u.s.block (x, y, w, 12, over ? u.c.selhi : u.c.sel, 1); else if (over) u.s.block (x, y, w, 12, u.c.faint, 1);
        auto& r = u.region (rid, x, y, w, 12);
        r.on = current;
        return r;
    }

    bool stepsHidden() { return sl::ui::uiSettings().getBoolValue ("hideGettingStarted", false); }
}

ShowPage::ShowPage (Frontend& f) : Page (f) {}

std::unique_ptr<Page> makeShowPage (Frontend& f) { return std::make_unique<ShowPage> (f); }

//==============================================================================
// the lights picked in the stage view

void ShowPage::select (std::vector<int> s)
{
    std::sort (s.begin(), s.end());
    s.erase (std::unique (s.begin(), s.end()), s.end());
    selection = std::move (s);
}

void ShowPage::toggle (int i)
{
    auto s = selection;
    if (isSelected (i)) s.erase (std::find (s.begin(), s.end(), i)); else s.push_back (i);
    select (s);
}

juce::String ShowPage::selectionText()
{
    if (selection.empty()) return {};
    return processor.readShow ([this] (const Show& sh)
    {
        juce::StringArray names;
        for (int i : selection) if (juce::isPositiveAndBelow (i, (int) sh.fixtures.size())) names.add (sh.fixtures[(size_t) i].name);
        if (names.size() == 1) return names[0];
        return juce::String (names.size()) + " lights: " + names.joinIntoString (", ");
    });
}

//==============================================================================
void ShowPage::draw (Ui& u, int x, int y, int w, int h)
{
    // which song and part: the light show's song of the song the set is in, unless one of the light show's songs
    // that isn't one of the set's (left over from another set) was picked in the setlist
    const auto songs = host.songs();
    const int nShow = processor.readShow ([] (const Show& sh) { return (int) sh.songs.size(); });
    std::vector<bool> mapped ((size_t) juce::jmax (0, nShow), false);
    for (int i = 0; i < (int) songs.size(); ++i) if (const int k = host.showSong (i); juce::isPositiveAndBelow (k, nShow)) mapped[(size_t) k] = true;
    const int pc = processor.getCurrentSong();
    song = juce::isPositiveAndBelow (pc, nShow) && ! mapped[(size_t) pc] && host.isLeftoverSong (pc) ? pc : host.showSong (host.currentSong());
    numParts = processor.readShow ([this] (const Show& sh) { return juce::isPositiveAndBelow (song, (int) sh.songs.size()) ? (int) sh.songs[(size_t) song].parts.size() : 0; });
    part = pc == song && juce::isPositiveAndBelow (processor.getCurrentPart(), numParts) ? processor.getCurrentPart() : -1;
    active = processor.getEngine().getActivePreset();
    if (part >= 0) { lastPart = part; lastPartSong = song; }

    // lights that went away (another rig, a light deleted) are no longer picked
    const int nFix = processor.readShow ([] (const Show& sh) { return (int) sh.fixtures.size(); });
    if (std::any_of (selection.begin(), selection.end(), [nFix] (int i) { return i >= nFix; }))
    {
        auto s = selection;
        s.erase (std::remove_if (s.begin(), s.end(), [nFix] (int i) { return i >= nFix; }), s.end());
        select (s);
    }

    // a new user (nothing in My looks but what Hedron made) starts the library on the Starter page
    if (! libraryPicked && shownActive == -2)
        starterLibrary = processor.readShow ([] (const Show& sh)
        {
            for (int i = kNumPresets; i < kAllPresets; ++i)
            {
                const auto& pr = sh.presets[(size_t) i];
                if (! pr.isEmpty() && ! pr.autoMade && ! pr.name.endsWith ("(hits)")) return false;
            }
            return true;
        });
    // the library follows the look that is on: its page comes up when another look comes on
    if (active != shownActive)
    {
        shownActive = active;
        const bool shown = starterLibrary ? starterSlot (active) >= 0 : (((active % kNumPresets) / kPadsPerBank) == bank && isUserPreset (active) == userLibrary);
        if (! shown) { bank = (active % kNumPresets) / kPadsPerBank; userLibrary = isUserPreset (active); starterLibrary = false; }
    }

    // the columns: setlist and parts, the stage and the pads, the side pane
    const int W = u.s.W;
    const int Lw = W >= 1200 ? 282 : W >= 680 ? 186 : 168, Rw = W >= 1200 ? 330 : W >= 680 ? 234 : 216;
    const int cx = x + Lw + 6, cw = w - Lw - Rw - 12;
    setlist (u, x, y, Lw, 96);
    partList (u, x, y + 108, Lw, h - 108);
    const int cols = cw >= 420 ? 4 : 2, prow = 8 / cols, ph = 18 + prow * 18 + (prow - 1) * 3;
    flashPads (u, cx, y + h - ph, cw, ph);
    stageView (u, cx, y, cw, h - ph - 12);
    sidePane (u, x + w - Rw, y, Rw, h);
}

bool ShowPage::keyPressed (const juce::KeyPress& k)
{
    if (k.getKeyCode() == juce::KeyPress::escapeKey && ! selection.empty()) { select ({}); return true; }
    return false;
}

//==============================================================================
// the setlist: the set's songs, then the light show's songs that aren't the set's

void ShowPage::setlist (Ui& u, int x, int y, int w, int h)
{
    const auto& c = u.c;
    const auto songs = host.songs();
    const int nShow = processor.readShow ([] (const Show& sh) { return (int) sh.songs.size(); });
    std::vector<bool> mapped ((size_t) juce::jmax (0, nShow), false);
    for (int i = 0; i < (int) songs.size(); ++i) if (const int k = host.showSong (i); juce::isPositiveAndBelow (k, nShow)) mapped[(size_t) k] = true;
    std::vector<int> extra;   // leftovers
    for (int k = 0; k < nShow; ++k) if (! mapped[(size_t) k] && host.isLeftoverSong (k)) extra.push_back (k);
    const auto names = processor.readShow ([] (const Show& sh) { juce::StringArray n; for (const auto& s : sh.songs) n.add (s.name); return n; });

    int current = host.currentSong();
    for (size_t e = 0; e < extra.size(); ++e) if (extra[e] == song) current = (int) songs.size() + (int) e;
    PaneTab edit; edit.id = "editset"; edit.icon = "pencil"; edit.label = "Edit"; edit.act = [this] { front.setTab (Frontend::tabSet); };
    edit.tip = "The songs and their order are made on the Set page";
    if (! host.isApp())
    {
        // the plugin: a song is a REAPER region (REAPER keeps their order); Add makes one over the selected audio
        edit.id = "addsong"; edit.icon = "plus"; edit.label = "Add"; edit.act = [this] { host.addSong (front); };
        edit.tip = "A new song: select its audio item in REAPER, then Add (a region over it with a count-in). A region you make in REAPER is a song too. "
                   "The songs' order is REAPER's: move a region there to move its song. Right-click a song: rename, delete";
    }
    auto p = u.pane (x, y, w, h, "Setlist", {}, { edit });
    u.list ("songs", p.x, p.y, p.w, p.h, (int) (songs.size() + extra.size()), 12, [&] (int i, int a, int b, int rw)
    {
        if (i < (int) songs.size()) { front.songRow (u, i, a, b, rw, false); return; }
        const int k = extra[(size_t) (i - (int) songs.size())];
        const bool on = k == song;
        auto& r = rowBar (u, id ("leftover", k), a, b, rw, on);
        r.click = [this, k] { processor.goToSong (k); };
        r.tip = "Pick " + names[k] + ": it is in the light show but not one of the set's songs";
        u.tx (a + 15, b, "--", on ? c.on : c.line);
        u.tx (a + 33, b, Ui::fit (names[k], (rw - 33) / 6 - 8), on ? c.on : c.dim);
        u.txr (a + rw - 3, b, "not set", on ? c.on : c.line);
    }, current);
}

//==============================================================================
// the parts of the song

void ShowPage::partList (Ui& u, int x, int y, int w, int h)
{
    const auto& c = u.c;
    struct Part { juce::String label, look, fades; int preset = 0; };
    std::vector<Part> parts;
    juce::String songName;
    processor.readShow ([&] (const Show& sh)
    {
        if (! juce::isPositiveAndBelow (song, (int) sh.songs.size())) return;
        songName = sh.songs[(size_t) song].name;
        for (const auto& q : sh.songs[(size_t) song].parts)
        {
            const Preset* lk = juce::isPositiveAndBelow (q.preset, (int) sh.presets.size()) ? &sh.presets[(size_t) q.preset] : nullptr;
            juce::String fades = "In " + partFadeDescription (q, lk) + "  Out " + (q.fadeOutBeats > 0.0f ? fadeDescription (0.0f, q.fadeOutBeats) : juce::String ("none"))
                                 + "  Ramp " + (q.ramps() ? juce::String (juce::roundToInt (q.rampFrom * 100.0f)) + "-" + juce::String (juce::roundToInt (q.rampTo * 100.0f)) + "%" : juce::String ("none"));
            parts.push_back ({ q.label, lookName (sh, q.preset), fades, q.preset });
        }
    });

    std::vector<PaneTab> tabs;
    if (song >= 0)
    {
        PaneTab add; add.id = "partadd"; add.icon = "plus"; add.label = "Add"; add.act = [this] { addPart (active); };
        add.tip = "Add the look that is on as a new part, after the part you were on (pick looks in the Library)";
        tabs.push_back (add);
    }
    const int titleChars = (w - 24 - (tabs.empty() ? 0 : 51)) / 6 - 9;
    auto p = u.pane (x, y, w, h, "Parts of ", Ui::fit (songName.isNotEmpty() ? songName : juce::String ("-"), juce::jmax (3, titleChars)), tabs);
    if (song < 0) { u.wrap (p.x, p.y, p.w, "This song has nothing in the light show yet.", c.dim); return; }
    if (parts.empty())
    {
        if (! stepsHidden()) steps (u, p);
        else u.wrap (p.x, p.y, p.w, "No parts yet. Put a look on (Library) and Add it here.", c.dim);
        return;
    }

    const bool roomy = p.h >= 108, two = p.w < 228;
    const int lh = roomy ? p.h - (two ? 36 : 24) - 6 : p.h;
    const int pi = part;
    u.list ("parts", p.x, p.y, p.w, lh, (int) parts.size(), 12, [&] (int i, int a, int b, int rw)
    {
        const auto& q = parts[(size_t) i];
        const auto rid = id ("part", i);
        auto& r = rowBar (u, rid, a, b, rw, i == pi);
        const int s0 = song;
        r.click = [this, s0, i] { processor.goToPart (s0, i); if (! processor.isHostPlaying()) processor.stageSeekToCurrentPart(); };
        r.dbl = [this, s0, i, &u] { processor.goToPart (s0, i); side = sideSong; u.editNow ("partname"); };
        r.context = [this, s0, i, &u, a, b]
        {
            processor.goToPart (s0, i);
            std::vector<MenuItem> m;
            m.push_back ({ "Rename", [this, &u] { side = sideSong; u.editNow ("partname"); }, "pencil" });
            m.push_back ({ "Fades", [this] { side = sideSong; }, "clock" });
            MenuItem up { "Move up", [this] { movePart (-1); }, "up" }; up.off = i == 0; m.push_back (up);
            MenuItem dn { "Move down", [this] { movePart (1); }, "down" }; dn.off = i >= numParts - 1; m.push_back (dn);
            m.push_back ({});
            m.push_back ({ "Delete", [this] { removePart(); }, "trash" });
            u.menu (m, a, b + 12, 0, 12);
        };
        r.tip = "Go to " + (q.label.isNotEmpty() ? q.label : q.look) + " (" + q.look + "). Double-click: rename. Right-click: more";
        const bool on = i == pi;
        const Px col = on ? c.on : i < pi ? c.dim : c.ink, d = on ? c.on : c.dim;
        if (i == pi + 1 && pi >= 0 && (u.still || std::fmod (u.now, 1.1) < 0.55)) u.tx (a, b, ">", c.hot);
        u.txr (a + 21, b, juce::String (i + 1), d);
        const int n = (rw - 27 - 3) / 6, lookN = n - 13;
        u.tx (a + 27, b, Ui::fit (q.label.isNotEmpty() ? q.label : q.look, lookN >= 5 ? 12 : n), col);
        if (lookN >= 5) u.tx (a + 27 + 13 * 6, b, Ui::fit (q.look, lookN), d);
    }, pi);

    // the part's fades, in words; changed in the Song pane
    if (roomy && juce::isPositiveAndBelow (pi, (int) parts.size()))
    {
        const int fy = p.y + lh + 6;
        u.s.dots (p.x, fy - 3, p.w, 1, c.line);
        const auto& f = parts[(size_t) pi].fades;
        const auto inText = f.upToFirstOccurrenceOf ("  Out ", false, false), rest = f.fromFirstOccurrenceOf ("  ", false, false);
        if (two)
        {
            u.tx (p.x + 3, fy, Ui::fit (inText, p.w / 6 - 1), c.ink);
            u.tx (p.x + 3, fy + 12, Ui::fit (rest.upToFirstOccurrenceOf ("  Ramp", false, false), p.w / 6 - 1), c.ink);
            u.tx (p.x + 3, fy + 24, Ui::fit (rest.fromFirstOccurrenceOf ("  ", false, false), p.w / 6 - 1), c.ink);
        }
        else
        {
            u.tx (p.x + 3, fy, Ui::fit (inText + "  " + rest.upToFirstOccurrenceOf ("  Ramp", false, false), p.w / 6 - 1), c.ink);
            u.tx (p.x + 3, fy + 12, Ui::fit (rest.fromFirstOccurrenceOf ("  ", false, false), p.w / 6 - 1), c.ink);
        }
        auto& r = u.region ("partfades", p.x, fy, p.w, two ? 36 : 24);
        r.click = [this] { side = sideSong; };
        r.tip = "How this part comes in and goes out: click to change it on the Song tab";
    }
}

//==============================================================================
// getting started: the steps from nothing to a show, where the parts go while the song has none

void ShowPage::steps (Ui& u, const Box& p)
{
    const auto& c = u.c;
    struct Step { juce::String title, how; bool done; int action; };
    const int hits = processor.timelineHits.load();
    std::vector<Step> st;
    processor.readShow ([&] (const Show& s)
    {
        const bool anyParts = std::any_of (s.songs.begin(), s.songs.end(), [] (const Song& so) { return ! so.parts.empty(); });
        st.push_back ({ "Your lights", "Lights page, Patch section: add your lights and their DMX addresses. The example rig is fine for trying it out.", ! s.fixtures.empty(), 0 });
        st.push_back ({ "A song", host.isApp() ? juce::String ("Add the song's audio files: Hedron asks what each one is, the song's name and its tempo. (Click here to do it now.)")
                                               : juce::String ("Select the song's audio item in REAPER, then click here: Hedron makes its region (a song is a region). Or make a region in REAPER yourself."),
                        ! s.songs.empty(), 1 });
        st.push_back ({ "Its parts", "On the Timeline: double-click the Parts lane, Add a part here, and type its words (\"Intro 2\", \"Chorus 4 blue\"). Or add looks here.", anyParts, 2 });
        st.push_back ({ "Flashes", "On the Timeline: draw hits on a pad's row, or record them while you play the pads (right-click Mark).", hits > 0, 2 });
        st.push_back ({ "Real lights", "Lights page, the Lights off box: pick how Hedron reaches the lights (DMX cable, MIDI box, Art-Net). Until then only the visualizer shows it.", s.output.mode != OutputMode::Off, 3 });
    });
    const int done = (int) std::count_if (st.begin(), st.end(), [] (const Step& s) { return s.done; });
    u.tx (p.x, p.y, "Getting started", c.hi);
    u.txr (p.x + p.w, p.y, juce::String (done) + "/" + juce::String ((int) st.size()), c.dim);
    int ry = p.y + 15;
    for (size_t i = 0; i < st.size() && ry + 12 <= p.y + p.h - 21; ++i, ry += 12)
    {
        const auto& s = st[i];
        auto& r = rowBar (u, id ("step", (int) i), p.x, ry, p.w, false);
        r.tip = s.how;
        const int action = s.action;
        r.click = [this, action]
        {
            if (action == 1) host.addSong (front);
            else
            {
                // (the lights' steps: the Lights page at Patch, or at MIDI, as they say)
                if (action == 0 || action == 3) front.lightsSectionAsked = action;
                front.setTab (action == 2 ? Frontend::tabTimeline : Frontend::tabLights);
            }
        };
        if (s.done) u.icon ("check", p.x + 1, ry + 1, c.ok); else u.s.frame (p.x + 2, ry + 2, 7, 7, c.dim);
        u.tx (p.x + 15, ry, Ui::fit (juce::String ((int) i + 1) + " " + s.title, (p.w - 15) / 6), s.done ? c.dim : c.ink);
    }
    BtnOpts o; o.icon = "close"; o.tip = "Hide these steps (for good)";
    o.act = [] { sl::ui::uiSettings().setValue ("hideGettingStarted", true); sl::ui::uiSettings().saveIfNeeded(); };
    u.btn ("stepshide", p.x, juce::jmin (ry + 3, p.y + p.h - 18), "Hide", o);
}

//==============================================================================
// the stage: the lights as they are now; a click picks a light, Shift adds, a drag around several picks them

void ShowPage::stageView (Ui& u, int x, int y, int w, int h)
{
    const auto lookNow = processor.readShow ([this] (const Show& sh) { return lookName (sh, active); });
    const auto sel = selectionText();
    const int noteChars = juce::jmax (0, w / 6 - 14 - juce::jmin (lookNow.length(), 24) - 4);
    auto p = u.pane (x, y, w, h, "Visualizer  ", Ui::fit (lookNow, 24), {}, noteChars >= 6 ? Ui::fit (sel, noteChars) : juce::String());
    const int x0 = p.x - 3, y0 = p.y - 3, sw = p.w + 6, sh = p.h + 6;
    if (sw < 8 || sh < 8) return;

    // the empty stage: a drag draws a frame, the lights in it are picked
    auto& bg = u.region ("stage", x0, y0, sw, sh);
    bg.scriptOnly = true;   // (the stage view has the mouse: these are the scripts' way, AppScript.h)
    bg.tip = "Click a light to pick it (Shift: add or take away), drag around several to pick them all";
    bg.cursor = Region::cross;
    struct Spot { int x, y, hw, hh; };
    std::vector<Spot> spots;
    bool editLayout = false;
    std::vector<juce::String> names;
    // where Frontend::stage puts each light (the same sums)
    auto X = [sw] (float v) { return juce::roundToInt ((float) sw * (0.04f + v * 0.92f)); };
    auto Y = [sh] (float v) { return juce::roundToInt ((float) sh * (0.05f + v * 0.9f)); };
    const float unit = juce::jmin ((float) sw, (float) sh * 1.7f) / 100.0f;
    const int rr = juce::jmax (2, juce::roundToInt (unit * 1.4f)), bh = juce::roundToInt (unit * 12.0f);
    processor.readShow ([&] (const Show& show)
    {
        editLayout = show.visual.editLayout;
        for (const auto& f : show.fixtures)
        {
            const auto* t = show.typeOf (f);
            const bool bar = t != nullptr && t->shape == FixtureShape::Bar;
            spots.push_back ({ x0 + X (f.x), y0 + Y (f.y), bar ? 3 : juce::jmax (4, rr + 1), bar ? bh / 2 + 2 : juce::jmax (4, rr + 1) });
            names.push_back (f.name);
        }
    });
    auto inBand = [spots] (int ax, int ay, int bx, int by)
    {
        std::vector<int> in;
        for (int i = 0; i < (int) spots.size(); ++i)
            if (spots[(size_t) i].x >= juce::jmin (ax, bx) && spots[(size_t) i].x <= juce::jmax (ax, bx) && spots[(size_t) i].y >= juce::jmin (ay, by) && spots[(size_t) i].y <= juce::jmax (ay, by)) in.push_back (i);
        return in;
    };
    bg.down = [this] (const Pointer& m, const juce::ModifierKeys& mods)
    {
        banding = true; bandX0 = bandX1 = m.x; bandY0 = bandY1 = m.y;
        bandBase = mods.isShiftDown() || mods.isCommandDown() ? selection : std::vector<int> {};
        if (bandBase.empty()) select ({});
    };
    bg.drag = [this, inBand] (const Pointer& m, const juce::ModifierKeys&)
    {
        bandX1 = m.x; bandY1 = m.y;
        auto s2 = bandBase;
        for (int i : inBand (bandX0, bandY0, bandX1, bandY1)) s2.push_back (i);
        select (s2);
    };
    bg.up = [this] { banding = false; };

    front.stage (u, x0, y0, sw, sh, selection, [this] (const std::vector<int>& now) { select (now); });

    // (the stage view itself takes the mouse; these places are the scripts' way to a light: AppScript.h)
    for (int i = 0; i < (int) spots.size(); ++i)
    {
        const auto& sp = spots[(size_t) i];
        const bool picked = isSelected (i);
        auto& r = u.region (id ("light", i), sp.x - sp.hw - 1, sp.y - sp.hh - 1, sp.hw * 2 + 3, sp.hh * 2 + 3);
        r.scriptOnly = true;
        r.on = picked;
        r.tip = names[(size_t) i] + (picked ? " (picked)" : "") + ": click to pick it, Shift-click to add it" + (editLayout ? ", drag to move" : "");
        r.down = [this, i] (const Pointer& m, const juce::ModifierKeys& mods)
        {
            narrowOnUp = false; dragged = false; heldLight = i; lastX = m.x; lastY = m.y;
            if (mods.isShiftDown() || mods.isCommandDown()) toggle (i);
            else if (! isSelected (i)) select ({ i });
            else narrowOnUp = selection.size() > 1;
        };
        r.drag = [this, editLayout, sw, sh] (const Pointer& m, const juce::ModifierKeys&)
        {
            if (! editLayout || (m.x == lastX && m.y == lastY)) return;
            const float dx = (float) (m.x - lastX) / ((float) sw * 0.92f), dy = (float) (m.y - lastY) / ((float) sh * 0.9f);
            lastX = m.x; lastY = m.y; dragged = true;
            const auto moved = selection;
            processor.editShow ([&] (Show& show)
            {
                for (int k : moved)
                    if (juce::isPositiveAndBelow (k, (int) show.fixtures.size()))
                    {
                        auto& f = show.fixtures[(size_t) k];
                        f.x = juce::jlimit (0.0f, 1.0f, f.x + dx);
                        f.y = juce::jlimit (0.0f, 1.0f, f.y + dy);
                    }
            });
        };
        r.up = [this, i]
        {
            if (narrowOnUp && ! dragged) select ({ i });
            // a light moved on stage can change side (and role): the looks that follow the rig are built again
            if (dragged) processor.editShow ([] (Show&) {}, true);
            narrowOnUp = dragged = false; heldLight = -1;
        };
    }
}

//==============================================================================
// the flash pads: hold (or latch) to flash; the right button sets one up

void ShowPage::flashPads (Ui& u, int x, int y, int w, int h)
{
    auto& s = u.s; const auto& c = u.c;
    struct Pad { juce::String title, tags; bool empty = true, latch = false; int lights = 0; };
    std::array<Pad, kNumFlashes> pads;
    int firstNote = -1, all = 0;
    processor.readShow ([&] (const Show& sh)
    {
        firstNote = sh.midiIn.flashFirstNote; all = (int) sh.fixtures.size();
        for (int i = 0; i < juce::jmin (kNumFlashes, (int) sh.flashes.size()); ++i)
        {
            const auto& f = sh.flashes[(size_t) i];
            auto& p = pads[(size_t) i];
            p.empty = f.isEmpty(); p.latch = f.latch; p.lights = (int) f.fixtures.size();
            if (p.empty) continue;
            p.title = f.name.isNotEmpty() ? f.name : lookName (sh, f.preset);
            juce::String t;
            if (f.latch) t << "L";
            if (f.bump) t << "B";
            if (f.part == FlashPart::Position) t << "P";
            if (f.part == FlashPart::Look) t << "C";
            if (f.part == FlashPart::Beam) t << "G";
            if (f.releaseBeats > 0.0f || f.attackBeats > 0.0f) t << "F";
            if (f.toDownbeat) t << "D";
            p.tags = t;
        }
    });
    const int pages = kNumFlashes / 8;
    padPage = juce::jlimit (0, pages - 1, padPage);
    auto pageLit = [this] (int pg) { for (int k = 0; k < 8; ++k) if (processor.isFlashShown (pg * 8 + k)) return true; return false; };
    auto pageName = [] (int pg) { return juce::String (pg * 8 + 1) + "-" + juce::String (pg * 8 + 8); };
    std::vector<PaneTab> tabs;
    if (w >= 340)
        for (int i = 0; i < pages; ++i)
        {
            PaneTab t; t.id = id ("padpage", i); t.label = pageName (i); t.on = i == padPage; t.lit = pageLit (i);
            t.act = [this, i] { padPage = i; }; t.tip = "Show flash pads " + pageName (i) + " (lit: one of them is on)";
            tabs.push_back (t);
        }
    else
    {
        // narrow: the page and a step either way
        bool before = false, after = false;
        for (int i = 0; i < pages; ++i) { if (i < padPage) before = before || pageLit (i); if (i > padPage) after = after || pageLit (i); }
        PaneTab prev; prev.id = "padprev"; prev.icon = "left"; prev.lit = before; prev.act = [this] { padPage = juce::jmax (0, padPage - 1); }; prev.tip = "The flash pads before (lit: one of them is on)";
        PaneTab now; now.id = id ("padpage", padPage); now.label = pageName (padPage); now.on = true; now.act = [] {}; now.tip = "The flash pads shown";
        PaneTab next; next.id = "padnext"; next.icon = "right"; next.lit = after; next.act = [this, pages] { padPage = juce::jmin (pages - 1, padPage + 1); }; next.tip = "The next flash pads (lit: one of them is on)";
        tabs = { prev, now, next };
    }
    auto p = u.pane (x, y, w, h, "Flash pads", {}, tabs);
    const int cols = w >= 420 ? 4 : 2, pw = (p.w - (cols - 1) * 6) / cols;
    for (int k = 0; k < 8; ++k)
    {
        const int i = padPage * 8 + k, px = p.x + (k % cols) * (pw + 6), py = p.y + (k / cols) * 21;
        const auto pid = id ("pad", i);
        const auto& pd = pads[(size_t) i];
        const bool have = ! pd.empty, on = have && processor.isFlashShown (i);
        if (on) s.block (px, py, pw, 18, c.hi, 1);
        else { if (have) s.block (px, py, pw, 18, c.well, 1); s.frame (px, py, pw, 18, ! have ? c.faint : u.hot (pid) ? c.ink : c.line, 1, pd.latch || ! have); }
        u.tx (px + 6, py + 3, juce::String (k + 1), on ? c.black : c.dim);
        const int tagW = pd.tags.isEmpty() ? 0 : pd.tags.length() + 1;
        u.tx (px + 18, py + 3, Ui::fit (have ? pd.title : juce::String ("Empty"), (pw - 24) / 6 - tagW), on ? c.black : have ? c.ink : c.line);
        if (tagW > 0) u.txr (px + pw - 6, py + 3, pd.tags, on ? c.black : c.dim);
        auto& reg = u.region (pid, px, py, pw, 18);
        juce::String tip = "Flash pad " + juce::String (i + 1);
        if (firstNote >= 0 && firstNote + i <= 127) tip << " (note " << juce::MidiMessage::getMidiNoteName (firstNote + i, true, true, 4) << ")";
        if (have)
        {
            reg.down = [this, i] (const Pointer&, const juce::ModifierKeys&) { processor.flashPressed (i); };
            reg.up = [this, i] { processor.flashReleased (i); };
            tip << ": " << pd.title << ", " << (pd.lights == all ? juce::String ("all lights") : juce::String (pd.lights) + (pd.lights == 1 ? " light" : " lights"))
                << (pd.latch ? ". Press: on, again: off" : ". Hold to flash") << ". Right-click: set it up";
        }
        else tip << ": empty. Right-click: give it the look that is on";
        reg.tip = tip;
        reg.context = [this, i, &u, px, py] { padMenu (u, i, px, py + 18); };
    }
}

void ShowPage::padMenu (Ui& u, int i, int x, int y)
{
    struct Info { bool empty, latch, bump, downbeat; juce::String group; juce::StringArray groups; };
    const auto in = processor.readShow ([i] (const Show& sh)
    {
        const auto& f = sh.flashes[(size_t) i];
        Info info { f.isEmpty(), f.latch, f.bump, f.toDownbeat, f.group, {} };
        for (const auto& g : sh.groups) info.groups.add (g.name);
        for (const auto& a : sh.autoGroups()) info.groups.add (a.name);
        return info;
    });
    const auto picked = selection;
    const int lookNow = active;
    std::vector<MenuItem> m;
    {
        MenuItem it { "Use the look that is on", [this, i, lookNow, picked]
        {
            processor.editShow ([&] (Show& s)
            {
                auto& fl = s.flashes[(size_t) i];
                fl.preset = lookNow;
                // a new pad takes the picked lights, or all of them
                if (fl.fixtures.empty())
                {
                    fl.fixtures = picked;
                    if (fl.fixtures.empty()) for (int k = 0; k < (int) s.fixtures.size(); ++k) fl.fixtures.push_back (k);
                }
            });
        }, "bulb" };
        it.tip = "The pad flashes the look that is on now (pick it in the Library). An empty pad also takes the picked lights, or all lights";
        m.push_back (it);
    }
    MenuItem useSel { "Use the picked lights (" + juce::String ((int) picked.size()) + ")", [this, i, picked] { processor.editShow ([&] (Show& s) { s.flashes[(size_t) i].group.clear(); s.flashes[(size_t) i].fixtures = picked; }); }, "sel" };
    useSel.off = in.empty || picked.empty(); useSel.tip = "The pad takes the lights picked in the visualizer"; m.push_back (useSel);
    MenuItem useAll { "Use all lights", [this, i]
    {
        processor.editShow ([&] (Show& s) { s.flashes[(size_t) i].group.clear(); auto& fx = s.flashes[(size_t) i].fixtures; fx.clear(); for (int k = 0; k < (int) s.fixtures.size(); ++k) fx.push_back (k); });
    }, "sel" };
    useAll.off = in.empty; m.push_back (useAll);
    // a group's lights: the pad follows the group (on every rig, and when it changes)
    for (const auto& name : in.groups)
    {
        MenuItem g { "Use the group " + name, [this, i, name]
        {
            processor.editShow ([&] (Show& s)
            {
                auto& fl = s.flashes[(size_t) i];
                fl.group = name;
                fl.selectors.clear();
                s.placeGroupPads();
            });
        }, nullptr };
        g.on = in.group == name; g.off = in.empty;
        g.tip = "The pad lights the group's lights, on any rig: when the group changes (Lights page, Patch, Groups), the pad does too";
        m.push_back (g);
    }
    MenuItem pick { "Pick its lights", [this, i] { select (processor.readShow ([i] (const Show& s) { return s.flashes[(size_t) i].fixtures; })); }, "eye" };
    pick.off = in.empty; pick.tip = "Picks the pad's lights in the visualizer, so you see which they are"; m.push_back (pick);
    m.push_back ({});
    MenuItem latch { "Latch: press on, press off", [this, i] { processor.getEngine().setFlash (i, false); processor.editShow ([&] (Show& s) { auto& f = s.flashes[(size_t) i]; f.latch = ! f.latch; }); } };
    latch.on = in.latch; latch.off = in.empty; m.push_back (latch);
    MenuItem bump { "Bump: brightness only", [this, i] { processor.editShow ([&] (Show& s) { auto& f = s.flashes[(size_t) i]; f.bump = ! f.bump; }); } };
    bump.on = in.bump; bump.off = in.empty; bump.tip = "Only the brightness goes up: the lights keep the colours of the look that is on"; m.push_back (bump);
    MenuItem down { "Until the next downbeat", [this, i] { processor.editShow ([&] (Show& s) { auto& f = s.flashes[(size_t) i]; f.toDownbeat = ! f.toDownbeat; }); } };
    down.on = in.downbeat; down.off = in.empty; down.tip = "On the Timeline a hit lasts until the 1 of the next bar"; m.push_back (down);
    MenuItem setUp { "Set up...", [this, i] { front.open (makePadSheet (*this, front, i)); }, "gear" };
    setUp.off = in.empty; setUp.tip = "Its name, fades and which channels it takes"; m.push_back (setUp);
    m.push_back ({});
    MenuItem clear { "Clear", [this, i] { processor.getEngine().setFlash (i, false); processor.editShow ([&] (Show& s) { s.flashes[(size_t) i] = Flash {}; }); }, "trash" };
    clear.off = in.empty; m.push_back (clear);
    u.menu (m, x, y, 0, 18);
}

//==============================================================================
// the side pane: Song, Channels, Library

void ShowPage::sidePane (Ui& u, int x, int y, int w, int h)
{
    std::vector<PaneTab> left;
    auto tab = [&] (const char* tid, const char* label, int which, const char* tip)
    {
        PaneTab t; t.id = tid; t.label = label; t.on = side == which; t.act = [this, which] { side = which; }; t.tip = tip;
        left.push_back (t);
    };
    tab ("sidesong", "Song", sideSong, "The song's name and colours; the part's name, fades and order");
    tab ("sidech", "Channels", sideChannels, "The channels of the picked lights in the look that is on");
    tab ("sidelib", "Library", sideLibrary, "The looks: a click puts one on");
    std::vector<PaneTab> right;
    if (side == sideLibrary)
    {
        PaneTab ed; ed.id = "lookedit"; ed.icon = "pencil"; ed.label = "Edit"; ed.tip = "The look that is on: its name, fade, and more";
        ed.act = [this] { front.open (makeLookSheet (*this, front, active)); };
        right.push_back (ed);
    }
    const auto p = u.pane (x, y, w, h, {}, {}, right, {}, left);
    u.s.clip (p.x, p.y - 3, p.w, p.h + 3);
    if (side == sideSong) songSide (u, p);
    else if (side == sideChannels) channelSide (u, p);
    else librarySide (u, p);
    u.s.unclip();
}

//==============================================================================
// edits

void ShowPage::addPart (int preset)
{
    if (song < 0 || ! juce::isPositiveAndBelow (preset, kAllPresets)) return;
    // after the part that is on, or the one it was on before a look was picked in the Library
    const int s0 = song, at = part >= 0 ? part + 1 : lastPartSong == song && lastPart >= 0 ? lastPart + 1 : numParts;
    int newCurrent = -1;
    processor.editShow ([&] (Show& s)
    {
        if (! juce::isPositiveAndBelow (s0, (int) s.songs.size())) return;
        auto& parts = s.songs[(size_t) s0].parts;
        SongPart p;
        p.preset = preset;
        p.label = s.presets[(size_t) preset].name;   // starts as the look's name; rename it to Verse, Chorus...
        const int to = juce::jlimit (0, (int) parts.size(), at);
        parts.insert (parts.begin() + to, p);
        newCurrent = to;
    });
    if (newCurrent >= 0) processor.goToPart (s0, newCurrent);
}

void ShowPage::movePart (int delta)
{
    const int s0 = song, from = part;
    int to = -1;
    processor.editShow ([&] (Show& s)
    {
        if (! juce::isPositiveAndBelow (s0, (int) s.songs.size())) return;
        auto& parts = s.songs[(size_t) s0].parts;
        if (! juce::isPositiveAndBelow (from, (int) parts.size()) || ! juce::isPositiveAndBelow (from + delta, (int) parts.size())) return;
        std::swap (parts[(size_t) from], parts[(size_t) (from + delta)]);
        to = from + delta;
    });
    if (to >= 0) processor.goToPart (s0, to);
}

void ShowPage::removePart()
{
    const int s0 = song, p0 = part;
    if (s0 < 0 || p0 < 0) return;
    int remaining = 0;
    processor.editShow ([&] (Show& s)
    {
        if (! juce::isPositiveAndBelow (s0, (int) s.songs.size())) return;
        auto& ps = s.songs[(size_t) s0].parts;
        if (juce::isPositiveAndBelow (p0, (int) ps.size())) ps.erase (ps.begin() + p0);
        remaining = (int) ps.size();
    });
    processor.setSongPointer (s0, remaining > 0 ? juce::jmin (p0, remaining - 1) : -1);
    if (remaining > 0) processor.goToPart (s0, juce::jmin (p0, remaining - 1));
}

void ShowPage::editPart (std::function<void (SongPart&)> change)
{
    const int s0 = song, p0 = part;
    processor.editShow ([&] (Show& s)
    {
        if (juce::isPositiveAndBelow (s0, (int) s.songs.size()) && juce::isPositiveAndBelow (p0, (int) s.songs[(size_t) s0].parts.size()))
            change (s.songs[(size_t) s0].parts[(size_t) p0]);
    });
}

void ShowPage::renamePart (const juce::String& t)
{
    editPart ([t] (SongPart& p) { p.label = t; });
}

void ShowPage::renameSong (const juce::String& t)
{
    const int s0 = song;
    int region = -1;
    processor.editShow ([&] (Show& s)
    {
        if (! juce::isPositiveAndBelow (s0, (int) s.songs.size())) return;
        s.songs[(size_t) s0].name = t;
        region = s.songs[(size_t) s0].region;
        if (region >= 0 && t.trim().isNotEmpty()) s.songs[(size_t) s0].regionName = t;
    });
    // the song is a region of the set: it gets the name too
    auto& reaper = processor.getReaper();
    std::vector<TimelineMarker> markers;
    if (region >= 0 && t.trim().isNotEmpty() && reaper.readMarkers (markers))
        for (const auto& m : markers)
            if (m.region && m.number == region && m.name != t) reaper.renameRegion (region, m.time, m.end, t);
}

}
