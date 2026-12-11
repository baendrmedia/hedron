#include "TubeSheetsSetup.h"
#include "TubeSet.h"
#include "AppSession.h"

// The place's editor (what goes where, its name, new places, the outputs' names), the REAPER report and a text to
// read: as sheets of their own and inside Setup's steps. What they do is the old Set tab's (AppSheets.cpp:
// LayoutEditor, StepNames, ImportReport, TextSheet); the drawing is the tube's.

namespace sl::tube
{

using namespace sl::app;

namespace setup
{

//==============================================================================
int Scroll::begin (Ui& u, const std::string& sid, int x, int y, int w, int h)
{
    x0 = x; y0 = y; w0 = w; h0 = h;
    const int max = juce::jmax (0, contentH - h);
    top = juce::jlimit (0, max, top);
    auto& r = u.region (sid, x, y, w, h);
    r.wheel = [this, max] (float dy, const juce::ModifierKeys&) { top = juce::jlimit (0, max, top + (dy < 0 ? 24 : -24)); };
    u.s.clip (x, y, w, h);
    return y - top;
}

void Scroll::end (Ui& u, int bottom)
{
    u.s.unclip();
    contentH = bottom - (y0 - top);
    const int max = contentH - h0;
    if (max <= 0) return;
    // where it is: the bar along the right edge
    const int th = juce::jmax (6, h0 * h0 / juce::jmax (1, contentH)), ty = y0 + (h0 - th) * top / max;
    u.s.dots (x0 + w0 - 2, y0, 1, h0, u.c.line);
    u.s.fill (x0 + w0 - 3, ty, 3, th, u.c.dim);
}

juce::StringArray wrapLines (const juce::String& text, int chars)
{
    juce::StringArray out;
    const int n = juce::jmax (8, chars);
    for (const auto& para : juce::StringArray::fromLines (text))
    {
        // (leading spaces are kept: the report indents its lists)
        const auto indent = para.substring (0, para.length() - para.trimStart().length());
        juce::String ln = indent;
        for (const auto& word : juce::StringArray::fromTokens (para.trimStart(), " ", ""))
        {
            if (ln.trim().isNotEmpty() && ln.length() + 1 + word.length() > n) { out.add (ln); ln = indent + word; }
            else ln = ln.trim().isEmpty() ? indent + word : ln + " " + word;
            while (ln.length() > n) { out.add (ln.substring (0, n)); ln = ln.substring (n); }
        }
        out.add (ln);
    }
    return out;
}

static MenuItem item (const juce::String& label, std::function<void()> act, const juce::String& tip = {}, bool on = false, bool off = false)
{
    MenuItem m; m.label = label; m.act = std::move (act); m.tip = tip; m.on = on; m.off = off;
    return m;
}

void placeMenu (Ui& u, AppSession& session, int x, int y, int w)
{
    // where are we playing? (a gig check line)
    const auto all = session.layouts();
    const int now = session.placeChosen() ? session.layoutIndex() : -1;
    const int outs = session.engine.numOutputs();
    std::vector<MenuItem> m;
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const int needs = outputsNeeded (all[(size_t) i]);
        const auto name = all[(size_t) i].name;
        m.push_back (item (name + (outs > 0 && needs > outs ? "  (needs " + juce::String (needs) + " outputs)" : juce::String()),
                           [&session, name] { session.chooseLayout (name); }, "Play at " + name, i == now));
    }
    m.push_back ({});
    m.push_back (item ("New place", [&session] { session.chooseLayout (session.newPlace()); }, "A new place, a copy of the one in use"));
    u.menu (std::move (m), x, y, w, 18);
}

void outputMenu (Ui& u, const OutputNames& names, int numChannels, const std::vector<TrackOutput>& current, int x, int y, int w,
                 std::function<void (std::vector<TrackOutput>)> picked)
{
    std::vector<MenuItem> m;
    m.push_back (item ("Off (not played)", [picked] { picked ({}); }, "Not played in this place", current.empty()));
    bool matched = current.empty(), heading = false;
    for (const auto& ch : outputChoices (names, numChannels))
    {
        if (ch.single && ! heading) { m.push_back ({}); m.push_back (item ("Single outputs:", {}, {}, false, true)); heading = true; }
        const bool on = current.size() == 1 && current[0].channel == ch.channel && current[0].mono == ch.mono;
        matched = matched || on;
        const TrackOutput to { ch.channel, ch.mono, 1.0f };
        m.push_back (item (ch.label, [picked, to] { picked ({ to }); }, "Goes to " + ch.label, on));
    }
    if (! matched)
    {
        // several outputs, or one this interface doesn't have: shown as it is, kept until something else is picked
        m.push_back ({});
        m.push_back (item (routeLabel (names, numChannels, current), {}, "Where it goes now", true, true));
    }
    u.menu (std::move (m), x, y, w, 18);
}

//==============================================================================
namespace
{
    const char* roleHint (Role r)
    {
        switch (r)
        {
            case Role::Song:     return "the backing tracks";
            case Role::Samples:  return "speeches, bells, effects, the sample pads";
            case Role::Click:    return "the metronome and click tracks";
            case Role::Cues:     return "spoken cues and the guide track";
            case Role::Other:    return "anything else";
            case Role::Original: return "the song as recorded: to program the lights to, not played at shows";
        }
        return "";
    }

    constexpr Role testOrder[kRoles] = { Role::Click, Role::Cues, Role::Song, Role::Samples, Role::Other, Role::Original };   // Test all in turn
    double nowSeconds() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }
}

PlaceEditor::PlaceEditor (Frontend& f) : front (f), session (f.session) {}

int PlaceEditor::current (const std::vector<OutputLayout>& all)
{
    for (int i = 0; i < (int) all.size(); ++i) if (all[(size_t) i].name == shown) return i;
    return juce::jlimit (0, juce::jmax (0, (int) all.size() - 1), session.layoutIndex());
}

juce::String PlaceEditor::placeName()
{
    const auto all = session.layouts();
    const int cur = current (all);
    return juce::isPositiveAndBelow (cur, (int) all.size()) ? all[(size_t) cur].name : juce::String();
}

void PlaceEditor::save (std::vector<OutputLayout> all, int at)
{
    // (as the old editor: what's edited is the place in use from then on)
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    shown = all[(size_t) at].name;
    session.saveLayouts (all, shown);
}

void PlaceEditor::speak (int role)
{
    const auto all = session.layouts();
    const int cur = current (all);
    if (juce::isPositiveAndBelow (cur, (int) all.size())) session.speakRole ((Role) role, all[(size_t) cur].outputs[(size_t) role]);
}

void PlaceEditor::draw (Ui& u, int x, int y, int w, int h)
{
    const auto& c = u.c;
    const auto all = session.layouts();
    const int cur = current (all);
    if (! juce::isPositiveAndBelow (cur, (int) all.size())) return;
    const auto& place = all[(size_t) cur];
    int ry = y;
    if (intro && ! names && h >= 300)
        ry += u.wrap (x, ry, w, "Every sound in the set has a role. Here you say which output each role goes to in this place. Make one place per room "
                                "you play in (rehearsal room, concert) and just pick it when you get there. Test says the role on its output with the "
                                "computer's voice: \"click\", \"cues\", \"song\", \"samples\".", c.dim) + 9;

    // the place: pick another (that is saying where we are), its name, a new one, away with it
    {
        juce::StringArray items;
        for (const auto& l : all) items.add (l.name);
        int rx = x + w;
        BtnOpts del; del.icon = "trash"; del.tip = all.size() > 1 ? juce::String ("Delete this place") : juce::String ("The last place can't go");
        if (all.size() > 1) del.act = [this, cur]
        {
            auto now = session.layouts();
            if (now.size() < 2 || ! juce::isPositiveAndBelow (cur, (int) now.size())) return;
            now.erase (now.begin() + cur);
            save (now, juce::jmin (cur, (int) now.size() - 1));
        };
        else del.text = c.line;
        rx -= Ui::btnW ("Delete"); u.btn ("pe_delete", rx, ry, "Delete", del);
        BtnOpts add; add.icon = "plus"; add.tip = "A new place, starting as a copy of the one in use";
        add.act = [this, &u]
        {
            const auto name = session.newPlace();
            const auto now = session.layouts();
            for (int i = 0; i < (int) now.size(); ++i) if (now[(size_t) i].name == name) save (now, i);
            u.editNow ("pe_name");
        };
        rx -= 6 + Ui::btnW ("New"); u.btn ("pe_new", rx, ry, "New", add);
        const int half = (rx - 12 - x - 42 - 36) / 2;
        u.tx (x, ry + 3, "Place", c.hi);
        u.choice ("pe_place", x + 42, ry, half, items, cur, [this, all] (int i)
        {
            if (! juce::isPositiveAndBelow (i, (int) all.size())) return;
            shown = all[(size_t) i].name;
            session.chooseLayout (shown);
        }, "Another place: that's saying where we are (its interface is opened if it's there)");
        u.tx (x + 42 + half + 12, ry + 3, "Name", c.hi);
        FieldOpts fo; fo.tip = "The place's name: type, then Return";
        fo.commit = [this, cur] (const juce::String& t)
        {
            auto now = session.layouts();
            if (t.trim().isEmpty() || ! juce::isPositiveAndBelow (cur, (int) now.size())) return;
            now[(size_t) cur].name = t.trim();
            save (now, cur);
        };
        u.field ("pe_name", x + 42 + half + 12 + 30, ry, rx - 6 - (x + 42 + half + 42), place.name, fo);
        ry += 30;
    }

    // what goes where (or the outputs' names), in a pane: Test all in turn and REC's inputs in its frame
    const int statusH = 30;
    const int ph = juce::jmax (60, y + h - statusH - ry);
    std::vector<PaneTab> left, right;
    {
        PaneTab a; a.id = "pe_roles"; a.label = "Roles"; a.on = ! names; a.act = [this] { names = false; }; a.tip = "Which output each role goes to here";
        PaneTab b; b.id = "pe_names"; b.label = "Output names"; b.on = names; b.act = [this] { names = true; turn = -1; };
        b.tip = "Give the outputs the names you use (PA, In-ears, Click...): Hedron shows them everywhere instead of numbers";
        left = { a, b };
    }
    if (! names)
    {
        const bool testing = turn != -1;
        PaneTab t; t.id = "pe_testall"; t.icon = testing ? "stop" : "play"; t.label = testing ? "Stop" : "Test"; t.on = testing;
        t.tip = testing ? juce::String ("Stop the test") : juce::String ("Says each role on its output, one after the other: \"click\" ... \"cues\" ... \"song\" ... \"samples\"");
        t.act = [this]
        {
            if (turn != -1) { turn = -1; return; }
            nextAt = 0.0;
            turn = -2;   // (the first one comes next frame)
        };
        PaneTab r; r.id = "pe_record"; r.icon = "rec"; r.label = "Record"; r.tip = "REC: which of this interface's inputs are recorded here, and their names (Kick, Snare...)";
        r.act = [this] { if (session.onShowRecord) session.onShowRecord ("record"); };
        right = { r, t };
    }
    const auto p = u.pane (x, ry + 6, w, ph - 6, {}, {}, right, {}, left);
    if (names) drawNames (u, p.x, p.y, p.w, p.h);
    else drawRoles (u, p.x, p.y, p.w, p.h);

    // Test all in turn: the next role that goes somewhere, a moment after the one before
    if (turn != -1 && nowSeconds() >= nextAt)
    {
        int t = turn < 0 ? -1 : turn;
        while (++t < kRoles && place.outputs[(size_t) testOrder[t]].empty()) {}
        if (t >= kRoles) turn = -1;
        else { turn = t; speak ((int) testOrder[t]); nextAt = nowSeconds() + 1.7; }
    }

    // the interface: the one that's open, the one the place plays on
    const int outs = session.engine.numOutputs();
    const auto open = session.engine.deviceName();
    const int sy = y + h - statusH + 3;
    const bool useHere = ! names && session.engine.isOpen() && place.deviceName != open && session.placeChosen() && session.layout().name == place.name;
    const int tw = w - (useHere ? Ui::btnW ("Use") + 6 : 0);
    u.tx (x, sy, Ui::fit (session.engine.isOpen() ? "The interface that's open: " + open + ", " + juce::String (outs) + (outs == 1 ? " output." : " outputs.")
                                                  : juce::String ("No audio interface is open: choose one in Setup, step 1."), tw / 6), c.dim);
    u.tx (x, sy + 12, Ui::fit (place.deviceName.isEmpty() ? juce::String ("This place doesn't remember an interface yet: it takes the one that's open when you pick it.")
                               : place.deviceName == open ? juce::String ("This place plays on it: picking the place opens it.")
                                                          : "This place plays on \"" + place.deviceName + "\": picking the place opens it when it's plugged in.", tw / 6), c.dim);
    if (useHere)
    {
        BtnOpts o; o.icon = "check"; o.tip = "This place plays on the interface that's open now: picking the place opens it from then on";
        o.act = [this] { session.rememberInterfaceHere (true); };
        u.btn ("pe_use", x + w - Ui::btnW ("Use"), sy + 3, "Use", o);
    }
}

void PlaceEditor::drawRoles (Ui& u, int x, int y, int w, int h)
{
    const auto& c = u.c;
    const auto all = session.layouts();
    const int cur = current (all);
    if (! juce::isPositiveAndBelow (cur, (int) all.size())) return;
    const auto& place = all[(size_t) cur];
    const auto outNames = session.outputNames();
    const int outs = session.engine.numOutputs();
    const int step = juce::jlimit (19, 24, (h + 3) / kRoles);
    const int testW = Ui::btnW ("Test"), boxW = juce::jmin (210, w * 2 / 5), boxX = x + w - testW - 6 - boxW, hintX = x + 90;
    for (int r = 0; r < kRoles; ++r)
    {
        const int ry = y + r * step;
        if (ry + 18 > y + h + 3) break;
        const bool testing = turn >= 0 && testOrder[turn] == (Role) r;
        u.tx (x, ry + 3, roleName ((Role) r), testing ? c.hot : c.hi);
        if (boxX - 6 - hintX >= 60) u.tx (hintX, ry + 3, Ui::fit (roleHint ((Role) r), (boxX - 6 - hintX) / 6), c.dim);
        const auto route = place.outputs[(size_t) r];
        pickBox (u, id ("pe_role", r), boxX, ry, boxW, routeLabel (outNames, outs, route), route.empty() ? c.dim : c.ink, [this, &u, r, route, boxX, ry, boxW, outNames, outs]
        {
            outputMenu (u, outNames, outs, route, boxX, ry + 18, boxW, [this, r] (std::vector<TrackOutput> to)
            {
                auto now = session.layouts();
                const int at = current (now);
                if (! juce::isPositiveAndBelow (at, (int) now.size())) return;
                now[(size_t) at].outputs[(size_t) r] = std::move (to);
                save (now, at);
            });
        }, juce::String (roleName ((Role) r)) + " goes to: pick the output");
        BtnOpts t; t.icon = "play"; t.act = [this, r] { speak (r); };
        t.tip = juce::String ("Says \"") + roleWord ((Role) r) + "\" on this role's output, so whoever is at the desk hears which line is which";
        u.btn (id ("pe_test", r), x + w - testW, ry, "Test", t);
    }
}

void PlaceEditor::drawNames (Ui& u, int x, int y, int w, int h)
{
    const auto& c = u.c;
    const int outs = juce::jmin (64, session.engine.numOutputs());
    int ry = y;
    if (h >= 150)
        ry += u.wrap (x, ry, w, "Give the outputs the names you use: PA, In-ears, Click, Monitor... Hedron shows these names everywhere instead of numbers. "
                                "Two outputs are a stereo pair unless you split them (a click on 3 and cues on 4, for example). The names are kept for "
                                "this interface on this computer.", c.dim) + 6;
    if (outs <= 0) { u.tx (x, ry, "No audio interface is open: its outputs are named here once it is.", c.dim); return; }
    const auto named = session.outputNames();
    const int pairs = (outs + 1) / 2;
    u.list ("pe_namelist", x, ry, w, y + h - ry, pairs, 24, [&] (int i, int rx, int rowY, int rw)
    {
        const int ch = i * 2;
        const bool pair = ch + 1 < outs;
        const auto* p = named.pair (ch);
        const bool split = pair && p != nullptr && p->split;
        u.tx (rx, rowY + 3, pair ? juce::String (ch + 1) + "/" + juce::String (ch + 2) : juce::String (ch + 1), c.num);
        int right = rx + rw;
        auto test = [&] (int out)
        {
            BtnOpts t; t.icon = "play"; t.tip = "Plays a short quiet tone on output " + juce::String (out + 1);
            t.act = [this, out] { session.engine.testTone ({ out, true, 1.0f }); };
            right -= Ui::btnW (juce::String (out + 1));
            u.btn (id ("pe_tone", out), right, rowY, juce::String (out + 1), t);
            right -= 6;
        };
        if (pair) test (ch + 1);
        test (ch);
        if (pair)
        {
            right -= Ui::btnW ("Split");
            lamp (u, id ("pe_split", ch), right, rowY, "Split", split, [this, ch, split]
            {
                auto n = session.outputNames();
                n.pairFor (ch).split = ! split;
                session.setOutputNames (n);
            }, split ? juce::String ("Make it one stereo pair again") : juce::String ("Use them as two single outputs (a click on one, cues on the other)"));
            right -= 6;
        }
        auto field = [&] (const std::string& fid, int fx, int fw, const juce::String& value, const juce::String& hint, int which)
        {
            FieldOpts fo; fo.hint = hint; fo.tip = "Its name: type, then Return";
            fo.commit = [this, ch, which] (const juce::String& t)
            {
                auto n = session.outputNames();
                auto& pr = n.pairFor (ch);
                (which == 0 ? pr.name : which == 1 ? pr.left : pr.right) = t.trim();
                session.setOutputNames (n);
            };
            u.field (fid, fx, rowY, fw, value, fo);
        };
        const int fx = rx + 42, fw = right - fx;
        if (split)
        {
            const int half = (fw - 6) / 2;
            field (id ("pe_left", ch), fx, half, p != nullptr ? p->left : juce::String(), "output " + juce::String (ch + 1) + ", e.g. Click", 1);
            field (id ("pe_right", ch), fx + half + 6, fw - half - 6, p != nullptr ? p->right : juce::String(), "output " + juce::String (ch + 2) + ", e.g. Cues", 2);
        }
        else field (id ("pe_name", ch), fx, fw, p != nullptr ? p->name : juce::String(), ch == 0 ? "e.g. PA" : ch == 2 ? "e.g. In-ears" : "a name", 0);
    });
}

//==============================================================================
void Report::draw (Ui& u, int x, int y, int w, int h)
{
    const auto& c = u.c;
    const auto& set = session.set();
    std::vector<int> tracks;
    for (size_t i = 0; i < set.tracks.size(); ++i)
        if (set.tracks[i].kind == SetTrack::Kind::Audio && ! set.tracks[i].clips.empty()) tracks.push_back ((int) i);
    int ry = y;
    int bottom = y + h;

    // a set that just came from REAPER and isn't saved as a Hedron set yet: where to?
    if (session.importedFrom != juce::File())
    {
        bottom -= 36;
        const auto file = session.importedFrom.getFileNameWithoutExtension() + ".hedronset";
        BtnOpts here; here.icon = "save"; here.on = true; here.act = [this] { session.saveNextToProject(); };
        here.tip = "Saves the set as \"" + file + "\" in the REAPER project's folder. The audio files stay where they are; the REAPER project isn't changed";
        int bx = x + u.btn ("rp_savehere", x, bottom + 3, "Save", here) + 6;
        BtnOpts other; other.icon = "folder"; other.act = [this] { session.saveAs(); };
        other.tip = "Save as: a folder somewhere else with the set and a copy of every audio file it plays, to take to another computer";
        bx += u.btn ("rp_saveas", bx, bottom + 3, "Save as", other) + 12;
        u.tx (bx, bottom + 6, Ui::fit ("\"" + file + "\" next to the REAPER project, or a folder with copies", (x + w - bx) / 6), c.dim);
        u.tx (x, bottom + 24, Ui::fit ("Next to the project: the set file is small and points at the audio files where they are. Somewhere else: a folder with copies of them.", w / 6), c.dim);
        bottom -= 6;
    }

    // the audio tracks with something on them, each with its role to confirm
    if (! tracks.empty())
    {
        u.tx (x, ry, "What is each track? It decides where it goes", c.info);
        ry += 15;
        const int n = (int) tracks.size();
        const int listH = juce::jmin (n * 24, juce::jmax (48, (bottom - ry) * 55 / 100 / 24 * 24));
        const auto names = session.outputNames();
        const int outs = session.engine.numOutputs();
        const auto place = session.layout();
        u.list ("rp_tracks", x, ry, w, listH, n, 24, [&] (int k, int rx, int rowY, int rw)
        {
            const int ti = tracks[(size_t) k];
            const auto& t = set.tracks[(size_t) ti];
            const int nameW = juce::jmin (180, rw * 30 / 100), boxW = 144;
            u.tx (rx, rowY + 3, Ui::fit (t.name, nameW / 6 - 1), c.hi);
            pickBox (u, id ("rp_role", ti), rx + nameW, rowY, boxW, t.ownOutputs ? juce::String ("Own outputs") : juce::String (roleName (t.role)), c.ink,
                     [this, &u, ti, bx = rx + nameW, rowY, boxW, role = t.role, own = t.ownOutputs]
                     {
                         std::vector<MenuItem> m;
                         for (auto r : kRolesListed)
                         {
                             MenuItem it; it.label = roleName (r); it.on = ! own && r == role; it.tip = "This track is: " + juce::String (roleName (r));
                             it.act = [this, ti, r]
                             {
                                 session.edit ("Track role", [&] (ShowSet& s)
                                 {
                                     if (! juce::isPositiveAndBelow (ti, (int) s.tracks.size())) return;
                                     s.tracks[(size_t) ti].role = r;
                                     s.tracks[(size_t) ti].ownOutputs = false;
                                 });
                             };
                             m.push_back (it);
                         }
                         u.menu (std::move (m), bx, rowY + 18, boxW, 18);
                     }, "What is " + t.name + "? Its role decides where it goes");
            bool sure = true;
            guessRole (t.name, &sure);
            const bool unsure = (! sure || isUnnamedTrack (t.name)) && ! t.ownOutputs;
            const auto outsNow = trackOutputs (set, t, place);
            const auto route = routeLabel (names, outs, outsNow);
            const bool asGuessed = unsure && (t.role == Role::Song || t.role == Role::Original);
            const bool notHere = ! t.ownOutputs && t.role == Role::Original && outsNow.empty();
            const auto note = t.ownOutputs ? "goes to " + route + ", as in REAPER"
                            : asGuessed ? juce::String (t.role == Role::Original ? "Is this the original song? It's never played at shows." : "Hedron wasn't sure about this one: is it the backing track?")
                            : notHere ? juce::String ("not played in this place: it's for programming the lights")
                                      : "goes to " + route;
            const int nx = rx + nameW + boxW + 12;
            if (rx + rw - nx >= 30)
            {
                u.tx (nx, rowY + 3, Ui::fit (note, (rx + rw - nx) / 6), asGuessed ? c.warn : c.dim);
                u.region (id ("rp_note", ti), nx, rowY, rx + rw - nx, 18).tip = t.role == Role::Original
                    ? note + ". The original song: the song as recorded, to program the lights to and play along at home. The places for rehearsals and concerts don't play it; the Laptop place does."
                    : note;
            }
        });
        ry += listH + 9;
    }

    // the set now, and what came over
    juce::String text;
    text << "The set now: \"" << session.setName() << "\", " << (int) songsOf (set).size() << " songs, " << (int) set.tracks.size() << " tracks.\n";
    if (songsOf (set).empty()) text << "No songs yet: open your REAPER set, or make a new song from its audio files (backing track, click, guide).\n";
    if (session.lastReport.isNotEmpty()) text << "\n" << session.lastReport;
    const auto lines = wrapLines (text.trimEnd(), (w - 6) / 6);
    if (bottom - ry >= 12)
        u.list ("rp_text", x, ry, w, bottom - ry, lines.size(), 12, [&] (int i, int rx, int rowY, int) { u.tx (rx, rowY, lines[i], i == 0 ? c.ink : c.dim); });
}

} // namespace setup

//==============================================================================
namespace
{
    struct PlaceSheet final : Sheet
    {
        setup::PlaceEditor editor;
        explicit PlaceSheet (Frontend& f) : editor (f) { title = "Place"; width = 760; height = 456; }
        void draw (Ui& u, int x, int y, int w, int h) override
        {
            title = "Place: " + editor.placeName();
            editor.draw (u, x, y + 3, w, h - 3);
        }
    };

    struct ReportSheet final : Sheet
    {
        setup::Report report;
        explicit ReportSheet (Frontend& f) : report (f) { title = "What came over from REAPER"; width = 760; height = 480; }
        void draw (Ui& u, int x, int y, int w, int h) override { report.draw (u, x, y + 3, w, h - 3); }
    };

    struct TextSheet final : Sheet
    {
        juce::String text;
        TextSheet (const juce::String& t, const juce::String& words) : text (words) { title = t; width = 820; height = 500; }
        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto lines = setup::wrapLines (text, (w - 12) / 6);
            u.list ("tx_text", x, y + 3, w, h - 3 - 24, lines.size(), 12, [&] (int i, int rx, int rowY, int) { u.tx (rx, rowY, lines[i], u.c.ink); });
            BtnOpts o; o.icon = "copy"; o.tip = "Copy the whole text, to paste it somewhere else";
            o.act = [words = text] { juce::SystemClipboard::copyTextToClipboard (words); };
            u.btn ("tx_copy", x + w - Ui::btnW ("Copy"), y + h - 18, "Copy", o);
        }
    };
}

void openPlace (Frontend& f) { f.open (std::make_unique<PlaceSheet> (f)); }
void openReport (Frontend& f) { f.open (std::make_unique<ReportSheet> (f)); }
void openText (Frontend& f, const juce::String& title, const juce::String& text) { f.open (std::make_unique<TextSheet> (title, text)); }

}
