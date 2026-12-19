#include "TubePatch.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "RigChanges.h"
#include "FilePick.h"
#include <set>

namespace sl::tube
{

using namespace sl::app;
using namespace patch;

namespace
{
    /** "1-4", "2/9-12": the channels a light takes. */
    juce::String rangeText (const Fixture& f, int channels)
    {
        return f.addressText() + (channels > 1 ? "-" + juce::String (f.address + channels - 1) : juce::String());
    }
    /** What a light's display shows for its address: "d005". */
    juce::String displayAddress (int address) { return "d" + juce::String (address).paddedLeft ('0', 3); }
    double nowSeconds() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

    PaneTab paneTab (const char* tid, const char* label, const char* icon, std::function<void()> act, const juce::String& tip)
    {
        PaneTab t; t.id = tid; t.label = label; t.icon = icon; t.act = std::move (act); t.tip = tip;
        return t;
    }
}

/** The Lights page's Patch section: which lights there are, their types and DMX addresses, and where they stand.
    Along the top the rig (a set can hold several; the place in use plays with its own). Below, left to right: the
    lights in a list (Add, Duplicate, Delete in its frame; Test each walks them), the stage with the lights to pick and
    drag, and the picked light's settings. Adding, the fixture types and the library are sheets (TubePatchSheets.cpp).
    Every change goes through processor.editShow. */
class PatchSection final : public Page, private juce::Timer
{
public:
    explicit PatchSection (Frontend& f) : Page (f) {}
    ~PatchSection() override { stopTest(); }

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        lastDrawn = nowSeconds();
        ui = &u;
        const auto v = read();
        // the picked lights that are still there (another rig, a light deleted elsewhere)
        sh.sel.erase (std::remove_if (sh.sel.begin(), sh.sel.end(), [n = (int) v.fx.size()] (int i) { return ! juce::isPositiveAndBelow (i, n); }), sh.sel.end());

        int top = y;
        if (showsRigs()) { rigPane (u, v, x, y, w); top += 36 + 12; }
        const int ph = y + h - top, inner = ph - 18;
        const bool twoColumns = inner < 231;   // the light's settings side by side when the page is low
        const int Lw = juce::jlimit (216, 360, juce::roundToInt ((float) w * 0.355f / 6.0f) * 6);
        int Pw = twoColumns ? 378 : juce::jlimit (234, 330, juce::roundToInt ((float) w * 0.24f / 6.0f) * 6);
        int Sw = w - Lw - Pw - 12;
        if (Sw < 150) { Sw = 0; Pw = w - Lw - 6; }   // no room for the stage: the list and the settings
        listPane (u, v, x, top, Lw, ph);
        if (Sw > 0) stagePane (u, v, x + Lw + 6, top, Sw, ph);
        lightPane (u, v, x + w - Pw, top, Pw, ph, twoColumns);
    }

    // a photo (or screenshot, or PDF on the Mac) of a light's DMX chart dropped here: the chart reader reads it
    bool wantsFiles (const juce::StringArray& files) override
    {
        for (const auto& f : files) if (takesChartFile (juce::File (f))) return true;
        return false;
    }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        for (const auto& f : files)
            if (takesChartFile (juce::File (f))) { openChartFile (front, sh, juce::File (f)); return; }
    }
    juce::String dropText() const override { return "Drop the photo of the DMX chart: Hedron reads it"; }

private:
    Shared sh;
    Ui* ui = nullptr;                                         // (for a light's menu)
    std::unique_ptr<juce::FileChooser> chooser;               // the patch sheet's dialog
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    bool testing = false;
    int testIndex = -1;
    double testNextAt = 0.0, lastDrawn = 0.0;
    juce::String testLine;
    // the stage: a light dragged, or a box drawn around lights to pick them
    bool moved = false, narrowOnUp = false, banding = false;
    int lastX = 0, lastY = 0, bandX0 = 0, bandY0 = 0, bandX1 = 0, bandY1 = 0;
    std::vector<int> bandFrom;

    /** What the section shows of the show, read once a frame. */
    struct View
    {
        std::vector<Fixture> fx;
        std::vector<FixtureType> types;
        std::vector<int> order;
        juce::StringArray rigs;
        int activeRig = 0;
        juce::String problems;
        bool move = false;
        bool changed = false;   // the rig in use isn't as it was when the set was opened (Changes)
        struct Group { juce::String name; std::vector<int> lights; bool own = false; };
        std::vector<Group> groups;   // the band's own first, then the ones made from the kinds of lights
        int groupIndex (const juce::String& name) const
        {
            for (size_t i = 0; i < groups.size(); ++i) if (groups[i].name == name) return (int) i;
            return -1;
        }
        int channels (int i) const { const int t = fx[(size_t) i].typeIndex; return juce::isPositiveAndBelow (t, (int) types.size()) ? types[(size_t) t].numChannels() : 0; }
        const FixtureType* type (int i) const { const int t = fx[(size_t) i].typeIndex; return juce::isPositiveAndBelow (t, (int) types.size()) ? &types[(size_t) t] : nullptr; }
    };

    View read() const
    {
        // (the rig as it was opened, read before the show's lock: rigAsOpened takes it itself)
        const auto rigName = processor.readShow ([] (const Show& s) { return s.rigName(); });
        const auto opened = processor.rigAsOpened (rigName);
        if (! opened.has_value()) return processor.readShow ([] (const Show& s) { return readView (s, rigSignature (s.types, s.fixtures)); });
        const auto openedSignature = rigSignature (*opened);
        return processor.readShow ([&openedSignature] (const Show& s) { return readView (s, openedSignature); });
    }

    static View readView (const Show& s, const juce::String& openedSignature)
    {
        {
            View v;
            v.fx = s.fixtures; v.types = s.types; v.order = typeOrder (s);
            for (const auto& r : s.rigs) v.rigs.add (r.name);
            v.activeRig = s.activeRig;
            v.problems = s.patchProblems();
            v.move = s.visual.editLayout;
            v.changed = rigSignature (s.types, s.fixtures) != openedSignature;
            for (int g = 0; g < (int) s.groups.size(); ++g) v.groups.push_back ({ s.groups[(size_t) g].name, s.groupLights (g), true });
            for (const auto& a : s.autoGroups()) v.groups.push_back ({ a.name, a.lights, false });
            return v;
        }
    }

    bool picked (int i) const { return std::find (sh.sel.begin(), sh.sel.end(), i) != sh.sel.end(); }
    void pick (int i, const juce::ModifierKeys& mods)
    {
        if (mods.isShiftDown() || mods.isCommandDown())
        {
            if (picked (i)) sh.sel.erase (std::find (sh.sel.begin(), sh.sel.end(), i)); else sh.sel.push_back (i);
        }
        else sh.sel = { i };
    }
    /** A change to every picked light. patchChanged: the factory looks follow (types, addresses, roles...). */
    void editPicked (std::function<void (Fixture&)> fn, bool patchChanged = false)
    {
        const auto sel = sh.sel;
        processor.editShow ([&] (Show& s) { for (int i : sel) if (juce::isPositiveAndBelow (i, (int) s.fixtures.size())) fn (s.fixtures[(size_t) i]); }, patchChanged);
    }

    /** A light's menu in the list (right-click): it is picked first (with the others, when it was picked already). */
    void lightMenu (int i)
    {
        if (! picked (i)) sh.sel = { i };
        if (ui == nullptr) return;
        auto item = [] (const juce::String& label, std::function<void()> act, const juce::String& tip, const char* icon = nullptr)
        {
            MenuItem it; it.label = label; it.act = std::move (act); it.tip = tip; it.icon = icon;
            return it;
        };
        const bool many = sh.sel.size() > 1;
        std::vector<MenuItem> m;
        m.push_back (item ("Replace with another model...", [this] { openReplace (front, sh.sel); },
                           juce::String (many ? "The picked lights are" : "The light is") + " another model: name, DMX address, groups, pads, aims and looks stay"));
        m.push_back ({});
        m.push_back (item ("Duplicate", [this] { duplicate(); }, "A copy of the picked lights, at the next free addresses", "copy"));
        m.push_back (item ("Delete...", [this] { remove(); }, "Delete the picked lights", "trash"));
        ui->menu (std::move (m), ui->mouse.x - 6, ui->mouse.y + 6, 0, 12);
    }

    //==============================================================================
    // the rig
    bool showsRigs() const { return processor.appHooks != nullptr && processor.appHooks->useRigHere != nullptr; }

    void useRig (const juce::String& name)
    {
        stopTest();
        sh.sel.clear();
        if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->useRigHere) hooks->useRigHere (name);
    }

    /** The rig as a page for the venue's light tech (patchSheetHtml), saved where the band says. */
    void savePatchSheet()
    {
        const auto rig = processor.readShow ([] (const Show& s) { return s.rigName(); });
        pickFiles (chooser, "Save the patch sheet", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (rig + " patch sheet.html"),
                   "*.html", juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                   [this, live = std::weak_ptr<bool> (alive), rig] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || picked.getFirst() == juce::File()) return;
            auto f = picked.getFirst();
            if (! f.hasFileExtension ("html;htm")) f = f.withFileExtension ("html");
            const auto html = processor.readShow ([&rig] (const Show& s) { return patchSheetHtml (s, rig + ": patch sheet"); });
            if (! f.replaceWithText (html)) { front.say ("Couldn't save the patch sheet", f.getFullPathName()); return; }
            front.say ("Patch sheet saved", f.getFullPathName() + "\n\nOpen it in a browser to print it or save it as a PDF.");
        });
    }

    /** The rig in use as a file of its own (Show::rigToVar), to bring into another set (New > From file). */
    void exportRig()
    {
        const auto rig = processor.readShow ([] (const Show& s) { return s.rigName(); });
        pickFiles (chooser, "Export the rig", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (juce::File::createLegalFileName (rig) + ".hedronrig"),
                   "*.hedronrig", juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                   [this, live = std::weak_ptr<bool> (alive), rig] (const juce::Array<juce::File>& picked)
        {
            if (live.expired() || picked.isEmpty() || picked.getFirst() == juce::File()) return;
            auto f = picked.getFirst();
            if (! f.hasFileExtension ("hedronrig")) f = f.withFileExtension ("hedronrig");
            const auto text = juce::JSON::toString (processor.readShow ([] (const Show& s) { return s.rigToVar(); }));
            if (! f.replaceWithText (text)) { front.say ("Couldn't export the rig", f.getFullPathName()); return; }
            front.say ("Rig exported", "\"" + rig + "\" is in " + f.getFullPathName()
                       + "\n\nIn another set: Patch section, Rig, New, From file. Its lights come with their types, addresses, places, calibration and aims, and its groups.");
        });
    }

    void deleteRig()
    {
        const auto current = processor.readShow ([] (const Show& s) { return s.rigName(); });
        Answer del; del.label = "Delete"; del.icon = "trash"; del.danger = true;
        del.act = [this, current]
        {
            stopTest();
            sh.sel.clear();
            processor.editShow ([&] (Show& s) { s.removeRig (s.rigIndex (current)); }, true);
            if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->rigRenamed) hooks->rigRenamed (current, {});
        };
        Answer keep; keep.label = "Keep"; keep.icon = "close";
        front.ask ("Delete the rig \"" + current + "\"?", "Its lights, their types and their calibration go. Looks, pads and songs stay. "
                   "The places that played with it play with the set's first rig. This can't be undone.", { del, keep });
    }

    void rigPane (Ui& u, const View& v, int x, int y, int w)
    {
        const auto& c = u.c;
        std::vector<PaneTab> tabs;
        if (v.changed)
        {
            auto ch = paneTab ("rigchanges", "Changes", "eye", [this] { openChanges (front, sh); },
                               "What your changes to these lights do to the songs since the set was opened: lights gone or new, heads to aim again, parts gone dark");
            ch.lit = true;
            tabs.push_back (ch);
        }
        tabs.push_back (paneTab ("rigsheet", "Sheet", "save", [this] { savePatchSheet(); },
                                 "A patch sheet for the venue's light tech: each light's type, mode, universe and DMX addresses, as a page to print or send"));
        tabs.push_back (paneTab ("rigexport", "Export", "save", [this] { exportRig(); },
                                 "The rig as a file of its own, to bring into another set (there: New, From file) or to a friend's venue"));
        tabs.push_back (paneTab ("rignew", "New", "plus", [this] { openRigName (front, sh, false); }, "A new rig: the lights of another room or stage, empty, a copy, or from a rig file (the place you're in plays with it)"));
        tabs.push_back (paneTab ("rigrename", "Rename", "pencil", [this] { openRigName (front, sh, true); }, "Rename this rig (the places that play with it keep it)"));
        if (v.rigs.size() > 1) tabs.push_back (paneTab ("rigdelete", "Delete", "trash", [this] { deleteRig(); }, "Delete this rig, its lights and their calibration"));
        const auto p = u.pane (x, y, w, 36, "Rig", {}, tabs);
        const int cw = juce::jlimit (120, 222, p.w / 3);
        u.choice ("rigpick", p.x, p.y, cw, v.rigs, v.activeRig, [this, names = v.rigs] (int i) { useRig (names[i]); },
                  "The rig this place plays with. A set can hold several rigs: the lights of a room or a stage, with their types, places "
                  "and calibration. Looks, pads and songs are shared by all of them.");
        // where it plays: the place in use
        auto* hooks = processor.appHooks;
        const auto place = hooks->placeName ? hooks->placeName() : juce::String();
        const auto missing = hooks->placeRigMissing ? hooks->placeRigMissing() : juce::String();
        juce::String note;
        if (missing.isNotEmpty())
            note = (place.isNotEmpty() ? place : juce::String ("This place")) + " names the rig \"" + missing + "\", which this set doesn't have: this one plays.";
        else if (place.isNotEmpty())
            note = place + " plays with this rig.";
        else
            note = "No place picked yet: this rig plays.";
        if (v.rigs.size() > 1) note << " Pick another rig here for this place.";
        u.tx (p.x + cw + 12, p.y + 3, Ui::fit (note, (p.w - cw - 12) / 6), missing.isNotEmpty() ? c.warn : c.dim);
        u.region ("rignote", p.x + cw + 12, p.y, p.w - cw - 12, 18).tip = note;
    }

    //==============================================================================
    // the list
    void duplicate()
    {
        const auto sel = sh.sel;
        std::vector<int> added;
        processor.editShow ([&] (Show& s)
        {
            std::array<int, kUniverses + 1> next {};
            for (int un = 1; un <= kUniverses; ++un) next[(size_t) un] = s.nextFreeAddress (un);
            for (int i : sel)
            {
                if (! juce::isPositiveAndBelow (i, (int) s.fixtures.size())) continue;
                auto f = s.fixtures[(size_t) i];
                f.name << " copy";
                f.address = next[(size_t) f.universe];
                f.x = juce::jmin (1.0f, f.x + 0.05f);
                if (auto* t = s.typeOf (f)) next[(size_t) f.universe] += t->numChannels();
                s.fixtures.push_back (f);
                added.push_back ((int) s.fixtures.size() - 1);
            }
        }, true);
        sh.sel = added;
    }

    void remove()
    {
        const auto sel = sh.sel;
        if (sel.empty()) return;
        // asked first: what the songs lose (the Patch section has no Undo)
        const auto [names, used, songs] = processor.readShow ([&sel] (const Show& s)
        {
            juce::StringArray n;
            for (int i : sel) if (juce::isPositiveAndBelow (i, (int) s.fixtures.size())) n.add (s.fixtures[(size_t) i].name);
            const auto parts = partsLighting (s, sel);
            std::set<int> inSongs;
            for (const auto& p : parts) inSongs.insert (p.first);
            return std::tuple (n, (int) parts.size(), (int) inSongs.size());
        });
        const juce::String what = names.size() == 1 ? names[0] : juce::String (names.size()) + " lights";
        juce::String text = used == 0 ? juce::String ("No song part lights ") + (names.size() == 1 ? "it." : "them.")
                                      : (names.size() == 1 ? "It's" : "They're") + juce::String (" lit in ") + juce::String (used)
                                        + (used == 1 ? " song part" : " song parts") + " of " + juce::String (songs) + (songs == 1 ? " song." : " songs.");
        text << " The looks go on without " << (names.size() == 1 ? "it" : "them") << ", and Changes (over the rig) says what it does to each song. "
             << "The Patch section has no Undo.";
        Answer del; del.label = "Delete"; del.icon = "trash"; del.danger = true;
        del.act = [this, sel]
        {
            stopTest();
            processor.editShow ([&] (Show& s) { s.removeFixtures (sel); }, true);
            sh.sel.clear();
        };
        Answer keep; keep.label = "Keep"; keep.icon = "close";
        front.ask ("Delete " + what + "?", text, { del, keep });
    }

    /** The picked lights (the ones just added): what to set on their displays. */
    juce::String addressHint (const View& v, bool& tip) const
    {
        tip = sh.sel.empty();
        if (tip) return "Each light shows its DMX address on its display (d001 ...): pick a light to see what to set it to.";
        auto where = [] (const Fixture& f) { return displayAddress (f.address) + (f.universe > 1 ? " on U" + juce::String (f.universe) : juce::String()); };
        const int n = v.channels (sh.sel.front());
        if (sh.sel.size() == 1)
        {
            const auto& f = v.fx[(size_t) sh.sel.front()];
            juce::String text = "Set " + f.name + "'s display to " + where (f);
            if (n > 0) text << " and the light to its " << n << "-channel mode (it uses DMX " << f.address << (n > 1 ? "-" + juce::String (f.address + n - 1) : juce::String()) << ").";
            return text;
        }
        const bool sameMode = std::all_of (sh.sel.begin(), sh.sel.end(), [&] (int i) { return v.channels (i) == n; });
        juce::String text = "Set the displays: ";
        const size_t shown = juce::jmin ((size_t) 6, sh.sel.size());
        for (size_t k = 0; k < shown; ++k) text << (k > 0 ? ", " : "") << v.fx[(size_t) sh.sel[k]].name << " to " << where (v.fx[(size_t) sh.sel[k]]);
        if (sh.sel.size() > shown) text << " ...";
        if (sameMode && n > 0) text << ". Each in its " << n << "-channel mode.";
        return text;
    }

    /** Lights | Groups: what the list shows. */
    std::vector<PaneTab> viewTabs()
    {
        auto lights = paneTab ("viewlights", "Lights", nullptr, [this] { sh.groupView = false; }, "The lights: their types and DMX addresses");
        lights.on = ! sh.groupView;
        auto groups = paneTab ("viewgroups", "Groups", nullptr, [this] { sh.groupView = true; },
                               "Groups of lights, as a lighting desk has them: the ones made from the kinds of lights, and your own (\"Singer special\"). "
                               "Click one to pick its lights");
        groups.on = sh.groupView;
        return { lights, groups };
    }

    /** The tabs on the right as icons only when the pane is too narrow for their words. */
    static void fitTabs (std::vector<PaneTab>& tabs, int room)
    {
        int need = 0;
        for (const auto& t : tabs) need += textWidth (t.label) + 6 + (t.icon != nullptr ? 15 : 0) + 6;
        if (need <= room) return;
        for (auto& t : tabs) if (t.icon != nullptr) t.label.clear();
    }

    void listPane (Ui& u, const View& v, int x, int y, int w, int h)
    {
        if (sh.groupView) { groupPane (u, v, x, y, w, h); return; }
        auto& s = u.s; const auto& c = u.c;
        std::vector<PaneTab> tabs;
        tabs.push_back (paneTab ("lightadd", "Add", "plus", [this] { openAdd (front, sh); }, "Add lights: find their type (the library, a photo of the DMX chart, the channel count), say how many. A photo of a DMX chart dropped on this page is read right away"));
        if (! sh.sel.empty())
        {
            tabs.push_back (paneTab ("lightdup", "Duplicate", "copy", [this] { duplicate(); }, "A copy of the picked lights, at the next free addresses"));
            tabs.push_back (paneTab ("lightdel", "Delete", "trash", [this] { remove(); }, "Delete the picked lights"));
        }
        const auto left = viewTabs();
        fitTabs (tabs, w - 24 - (textWidth ("Lights") + textWidth ("Groups") + 24) - 6);
        const auto p = u.pane (x, y, w, h, {}, {}, tabs, {}, left);
        if (v.fx.empty()) { emptyState (u, p); return; }

        // along the bottom: Test each light; above it what to set on the lights' displays, and what's wrong
        int bottom = p.y + p.h - 18;
        {
            BtnOpts o; o.on = testing; o.act = [this] { if (testing) stopTest(); else startTest(); };
            o.tip = testing ? "Stop the test" : "Light one light after the other in white (over whatever plays) and pick it here: walk the rig and check each one";
            const int bw = u.btn ("lighttest", p.x, bottom, "Test each", o);
            if (testing) u.tx (p.x + bw + 6, bottom + 3, Ui::fit (testLine, (p.w - bw - 6) / 6), c.hot);
            else u.tx (p.x + bw + 6, bottom + 3, Ui::fit (juce::String ((int) v.fx.size()) + (v.fx.size() == 1 ? " light" : " lights"), (p.w - bw - 6) / 6), c.dim);
        }
        bottom -= 6;
        bool tip = false;
        const auto hint = addressHint (v, tip);
        const int hh = u.wrap (p.x, 0, p.w, hint, 0, false);
        if (bottom - hh - p.y >= 60)
        {
            bottom -= hh;
            u.wrap (p.x, bottom, p.w, hint, tip ? c.dim : c.ink);
            u.region ("lighthint", p.x, bottom, p.w, hh).tip = hint;
            bottom -= 6;
        }
        if (v.problems.isNotEmpty())
        {
            const int ph = juce::jmin (36, u.wrap (p.x, 0, p.w, v.problems, 0, false));
            if (bottom - ph - p.y >= 48)
            {
                bottom -= ph;
                s.clip (p.x, bottom, p.w, ph);
                u.wrap (p.x, bottom, p.w, v.problems, c.bad);
                s.unclip();
                u.region ("lightproblems", p.x, bottom, p.w, ph).tip = v.problems;
                bottom -= 6;
            }
        }
        u.list ("lights", p.x, p.y, p.w, bottom - p.y, (int) v.fx.size(), 12, [&] (int i, int rx, int ry, int rw)
        {
            const auto& f = v.fx[(size_t) i];
            const bool on = picked (i);
            const auto rid = id ("light", i);
            const bool over = u.hot (rid);
            if (on) s.block (rx, ry, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (rx, ry, rw, 12, c.faint, 1);
            const auto* t = v.type (i);
            const auto addr = rangeText (f, v.channels (i));
            u.tx (rx + 3, ry, two (i + 1), on ? c.on : c.dim);
            u.txr (rx + rw - 3, ry, addr, on ? c.on : c.num);
            const int room = (rw - 3 - 18 - 6 - textWidth (addr)) / 6;
            const int nameChars = room >= 26 ? juce::jmin (f.name.length(), juce::jmax (10, room * 2 / 5)) : room;
            u.tx (rx + 21, ry, Ui::fit (f.name, nameChars), on ? c.on : c.ink);
            if (room >= 26 && t != nullptr) u.tx (rx + 21 + (nameChars + 1) * 6, ry, Ui::fit (t->name, room - nameChars - 1), on ? c.on : c.dim);
            auto& r = u.region (rid, rx, ry, rw, 12);
            r.on = on;
            r.tip = f.name + (t != nullptr ? ", " + t->name : juce::String()) + ", DMX " + addr + ": click to pick it, Shift-click to pick more, right-click for more";
            r.down = [this, i] (const Pointer&, const juce::ModifierKeys& mods) { pick (i, mods); };
            r.context = [this, i] { lightMenu (i); };
        }, sh.sel.empty() ? -1 : sh.sel.back());
    }

    //==============================================================================
    // the groups
    int ownGroup (const juce::String& name) const
    {
        return processor.readShow ([&name] (const Show& s2) { return s2.groupIndex (name); });
    }

    void deleteGroup (const juce::String& name)
    {
        processor.editShow ([&] (Show& s2) { s2.removeGroup (s2.groupIndex (name)); });
        sh.group.clear();
    }

    void groupPane (Ui& u, const View& v, int x, int y, int w, int h)
    {
        auto& s = u.s; const auto& c = u.c;
        const int picked = v.groupIndex (sh.group);
        const bool own = picked >= 0 && v.groups[(size_t) picked].own;
        std::vector<PaneTab> tabs;
        tabs.push_back (paneTab ("groupnew", "New", "plus", [this] { openGroupName (front, sh); },
                                 "A new group of the picked lights (pick them in the list, in the visualizer, or click a group first)"));
        if (own)
        {
            tabs.push_back (paneTab ("grouprename", "Rename", "pencil", [this] { openGroupName (front, sh, ownGroup (sh.group)); }, "Rename this group"));
            tabs.push_back (paneTab ("groupdel", "Delete", "trash", [this, name = sh.group] { deleteGroup (name); }, "Delete this group (its lights stay)"));
        }
        fitTabs (tabs, w - 24 - (textWidth ("Lights") + textWidth ("Groups") + 24) - 6);
        const auto p = u.pane (x, y, w, h, {}, {}, tabs, {}, viewTabs());
        if (v.fx.empty()) { u.wrap (p.x, p.y + 3, p.w, "Add the lights first: the groups are made of them.", c.dim); return; }

        // along the bottom: what the picked group holds, and what to do with it
        int bottom = p.y + p.h;
        if (picked >= 0)
        {
            const auto& g = v.groups[(size_t) picked];
            if (own)
            {
                // Take picked, Left to right and the arrows; on two rows when the pane is too narrow for one
                const int wTake = Ui::btnW ("Take picked"), wOrder = Ui::btnW ("Left to right"), wArrows = 18 + 3 + 18;
                const bool oneRow = wTake + 6 + wOrder + 6 + wArrows <= p.w;
                bottom -= 18;
                BtnOpts t; t.icon = "check"; t.tip = "The group holds the picked lights from now on (Shift-click lights in the visualizer to add or take some away)";
                t.act = [this, name = g.name] { const auto sel = sh.sel; processor.editShow ([&] (Show& s2) { s2.setGroupLights (s2.groupIndex (name), sel); }); };
                u.btn ("grouptake", p.x, bottom, "Take picked", t);
                BtnOpts up; up.icon = "up"; up.tip = "Move the group up in the list";
                up.act = [this, name = g.name] { processor.editShow ([&] (Show& s2) { const int gi = s2.groupIndex (name); s2.moveGroup (gi, gi - 1); }); };
                u.btn ("groupup", p.x + p.w - wArrows, bottom, {}, up);
                BtnOpts dn; dn.icon = "down"; dn.tip = "Move the group down in the list";
                dn.act = [this, name = g.name] { processor.editShow ([&] (Show& s2) { const int gi = s2.groupIndex (name); s2.moveGroup (gi, gi + 1); }); };
                u.btn ("groupdown", p.x + p.w - 18, bottom, {}, dn);
                if (! oneRow) bottom -= 21;
                BtnOpts o; o.tip = "Put the group's lights in their order on stage, left to right (chases run in the group's order)";
                o.act = [this, name = g.name] { processor.editShow ([&] (Show& s2) { const int gi = s2.groupIndex (name); s2.setGroupLights (gi, s2.stageOrder (s2.groupLights (gi))); }); sh.sel = processor.readShow ([&name] (const Show& s2) { return s2.groupLights (name); }); };
                u.btn ("grouporder", oneRow ? p.x + wTake + 6 : p.x, bottom, "Left to right", o);
                bottom -= 6;
            }
            juce::StringArray names;
            for (int i : g.lights) names.add (v.fx[(size_t) i].name);
            const auto text = g.name + (g.lights.empty() ? juce::String (": no lights on this rig.") : ": " + names.joinIntoString (", ") + ".")
                            + (own ? juce::String() : juce::String (" Made from the kinds of lights: it keeps itself up to date. New makes a group of your own from it."));
            const int th = juce::jmin (48, u.wrap (p.x, 0, p.w, text, 0, false));
            if (bottom - th - p.y >= 60)
            {
                bottom -= th;
                s.clip (p.x, bottom, p.w, th);
                u.wrap (p.x, bottom, p.w, text, c.ink);
                s.unclip();
                u.region ("grouphint", p.x, bottom, p.w, th).tip = text;
                bottom -= 6;
            }
        }
        else
        {
            const juce::String text = "Click a group to pick its lights. New makes a group of your own of the picked lights. "
                                      "Your groups go with the set, and each rig has its own lights in them.";
            const int th = u.wrap (p.x, 0, p.w, text, 0, false);
            if (bottom - th - p.y >= 60)
            {
                bottom -= th;
                u.wrap (p.x, bottom, p.w, text, c.dim);
                bottom -= 6;
            }
        }

        u.list ("groups", p.x, p.y, p.w, bottom - p.y, (int) v.groups.size(), 12, [&] (int i, int rx, int ry, int rw)
        {
            const auto& g = v.groups[(size_t) i];
            const bool on = i == picked;
            const auto rid = id ("group", i);
            const bool over = u.hot (rid);
            if (on) s.block (rx, ry, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (rx, ry, rw, 12, c.faint, 1);
            const auto count = juce::String ((int) g.lights.size());
            u.txr (rx + rw - 3, ry, count, on ? c.on : c.num);
            u.tx (rx + 3, ry, Ui::fit (g.name, (rw - 12 - textWidth (count)) / 6), on ? c.on : g.own ? c.ink : c.dim);
            auto& r = u.region (rid, rx, ry, rw, 12);
            r.on = on;
            r.tip = g.name + ", " + count + (g.lights.size() == 1 ? " light" : " lights")
                  + (g.own ? juce::String (": click to pick its lights") : juce::String (", made from the kinds of lights: click to pick its lights"));
            r.down = [this, name = g.name, lights = g.lights] (const Pointer&, const juce::ModifierKeys&) { sh.group = name; sh.sel = lights; };
        }, picked);
    }

    void emptyState (Ui& u, const Box& p)
    {
        const auto& c = u.c;
        int cy = p.y + 6;
        u.tx (p.x, cy, "No lights yet.", c.hi);
        cy += 18;
        cy += u.wrap (p.x, cy, p.w, "Each light has a DMX address (set on its display, e.g. d001 or A001) and a channel mode (how many channels it uses: in its manual).", c.dim) + 6;
        BtnOpts a; a.icon = "plus"; a.act = [this] { openAdd (front, sh); }; a.tip = "Add lights: find their type (the library, a photo of the DMX chart, the channel count), say how many. A photo of a DMX chart dropped on this page is read right away";
        u.btn ("emptyadd", p.x, cy, "Add", a);
        cy += 27;
        cy += u.wrap (p.x, cy, p.w, "Or the demo rig, to try things out: pars, moving heads, a strobe, a bar, a hazer, and five looks.", c.dim) + 6;
        BtnOpts d; d.icon = "open"; d.act = [this] { loadDemo (front, sh); }; d.tip = "Load the demo rig: a small example rig and five looks";
        u.btn ("emptydemo", p.x, cy, "Load", d);
    }

    //==============================================================================
    // the light test: one light after the other in white
    void startTest()
    {
        testing = true;
        testIndex = -1;
        stepTest();
        startTimerHz (10);
    }

    void stepTest()
    {
        const auto [n, info, index] = processor.readShow ([i = testIndex] (const Show& s)
        {
            const int count = (int) s.fixtures.size();
            if (count == 0) return std::tuple (0, juce::String(), -1);
            const int at = (i + 1) % count;
            const auto& f = s.fixtures[(size_t) at];
            const auto* t = s.typeOf (f);
            return std::tuple (count, "Lit now: " + juce::String (at + 1) + " of " + juce::String (count) + ", " + f.name + " (DMX " + rangeText (f, t != nullptr ? t->numChannels() : 1) + ")", at);
        });
        if (n == 0) { stopTest(); return; }
        testIndex = index;
        testLine = info;
        processor.setTest ({ testIndex }, HedronProcessor::TestMode::White);
        sh.sel = { testIndex };
        testNextAt = nowSeconds() + 1.8;
    }

    void stopTest()
    {
        if (! testing) return;
        testing = false;
        testIndex = -1;
        stopTimer();
        processor.stopTest();
    }

    void timerCallback() override
    {
        // only while the section is on the screen
        if (nowSeconds() - lastDrawn > 0.5) { stopTest(); return; }
        if (nowSeconds() >= testNextAt) stepTest();
    }

    //==============================================================================
    // the stage: the lights where they stand, to pick and to drag
    void stagePane (Ui& u, const View& v, int x, int y, int w, int h)
    {
        PaneTab mv; mv.id = "stagemove"; mv.label = "Move"; mv.on = v.move;
        mv.act = [this, on = v.move] { processor.editShow ([on] (Show& sh2) { sh2.visual.editLayout = ! on; }); };
        mv.tip = v.move ? "The lights can be dragged in the visualizer: click to lock them in place" : "Let the lights be dragged in the visualizer (as Move on the Look section)";
        const auto p = u.pane (x, y, w, h, w >= 160 ? "Visualizer" : "", {}, { mv });
        const int sx = p.x - 3, sy = p.y - 3, sw = p.w + 6, sh2 = p.h + 6;
        auto X = [sx, sw] (float f) { return sx + juce::roundToInt ((float) sw * (0.04f + f * 0.92f)); };
        auto Y = [sy, sh2] (float f) { return sy + juce::roundToInt ((float) sh2 * (0.05f + f * 0.9f)); };

        // the floor: a click picks nothing, a box drawn picks what is in it
        auto& bg = u.region ("stagemap", sx, sy, sw, sh2);
        bg.scriptOnly = true;   // (the stage view has the mouse: these are the scripts' way, AppScript.h)
        bg.tip = "The visualizer: click a light to pick it, Shift-click for more, or draw a box around lights";
        bg.down = [this] (const Pointer& m, const juce::ModifierKeys& mods)
        {
            banding = true; bandX0 = bandX1 = m.x; bandY0 = bandY1 = m.y;
            bandFrom = (mods.isShiftDown() || mods.isCommandDown()) ? sh.sel : std::vector<int>();
            sh.sel = bandFrom;
        };
        bg.drag = [this, X, Y] (const Pointer& m, const juce::ModifierKeys&)
        {
            bandX1 = m.x; bandY1 = m.y;
            auto sel = bandFrom;
            const int x0 = juce::jmin (bandX0, bandX1), x1 = juce::jmax (bandX0, bandX1), y0 = juce::jmin (bandY0, bandY1), y1 = juce::jmax (bandY0, bandY1);
            processor.readShow ([&] (const Show& s2)
            {
                for (int i = 0; i < (int) s2.fixtures.size(); ++i)
                {
                    const int lx = X (s2.fixtures[(size_t) i].x), ly = Y (s2.fixtures[(size_t) i].y);
                    if (lx >= x0 && lx <= x1 && ly >= y0 && ly <= y1 && std::find (sel.begin(), sel.end(), i) == sel.end()) sel.push_back (i);
                }
                return 0;
            });
            sh.sel = sel;
        };
        bg.up = [this] { banding = false; };

        front.stage (u, sx, sy, sw, sh2, sh.sel, [this] (const std::vector<int>& now) { sh.sel = now; });

        // (the stage view itself takes the mouse; these places are the scripts' way to a light: AppScript.h)
        for (int i = 0; i < (int) v.fx.size(); ++i)
        {
            const auto& f = v.fx[(size_t) i];
            const int lx = X (f.x), ly = Y (f.y);
            const auto rid = id ("stagelight", i);
            const bool on = picked (i);
            auto& r = u.region (rid, lx - 6, ly - 6, 13, 13);
            r.scriptOnly = true;
            r.on = on;
            r.cursor = v.move ? Region::cross : Region::arrow;
            r.tip = f.name + (v.move ? ": drag it to where it stands" : ": click to pick it (switch Move on to drag the lights)");
            r.down = [this, i] (const Pointer& m, const juce::ModifierKeys& mods)
            {
                narrowOnUp = false;
                if (mods.isShiftDown() || mods.isCommandDown()) pick (i, mods);
                else if (! picked (i)) sh.sel = { i };
                else narrowOnUp = sh.sel.size() > 1;
                moved = false; lastX = m.x; lastY = m.y;
            };
            r.drag = [this, sw, sh2] (const Pointer& m, const juce::ModifierKeys&)
            {
                if (! processor.readShow ([] (const Show& s2) { return s2.visual.editLayout; })) return;
                const float dx = (float) (m.x - lastX) / ((float) sw * 0.92f), dy = (float) (m.y - lastY) / ((float) sh2 * 0.9f);
                if (m.x == lastX && m.y == lastY) return;
                lastX = m.x; lastY = m.y;
                editPicked ([dx, dy] (Fixture& fx) { fx.x = juce::jlimit (0.0f, 1.0f, fx.x + dx); fx.y = juce::jlimit (0.0f, 1.0f, fx.y + dy); });
                moved = true;
            };
            r.up = [this, i]
            {
                if (narrowOnUp && ! moved) sh.sel = { i };
                // a light moved on stage can change side (and role): the factory looks follow the rig, so build them again
                if (moved) processor.editShow ([] (Show&) {}, true);
                narrowOnUp = moved = false;
            };
        }
    }

    //==============================================================================
    // the picked light
    void lightPane (Ui& u, const View& v, int x, int y, int w, int h, bool twoColumns)
    {
        const auto& c = u.c;
        const int n = (int) sh.sel.size();
        const juce::String title = n > 1 ? "Lights " : "Light ";
        const juce::String hiTitle = n == 1 ? v.fx[(size_t) sh.sel.front()].name : n > 1 ? juce::String (n) + " picked" : juce::String();
        // over it: another model for the picked lights (they keep their name, address, groups, pads, aims and looks)
        std::vector<PaneTab> tabs;
        const char* replaceLabel = "Another model...";
        if (n > 0)
            tabs.push_back (paneTab ("lreplace", replaceLabel, nullptr, [this] { openReplace (front, sh.sel); },
                                     juce::String (n > 1 ? "Replace the picked lights with another model" : "Replace the light with another model")
                                         + ": pick it from your types or the library. Name, DMX address, groups, pads, aims and looks stay"));
        const int tabsW = n > 0 ? textWidth (replaceLabel) + 12 : 0;
        const auto p = u.pane (x, y, w, h, title, Ui::fit (hiTitle, (w - 24 - tabsW) / 6 - title.length()), tabs);
        if (n == 0)
        {
            u.wrap (p.x, p.y + 3, p.w, v.fx.empty() ? juce::String ("Add the lights first: their settings are here then.")
                                                    : juce::String ("Pick a light in the list or in the visualizer: its name, type, DMX address and how it stands are here."), c.dim);
            return;
        }
        const int first = sh.sel.front();
        const auto& f = v.fx[(size_t) first];
        auto same = [&] (auto get) { return std::all_of (sh.sel.begin(), sh.sel.end(), [&] (int i) { return get (v.fx[(size_t) i]) == get (f); }); };
        const int lw = 42;
        int cx = p.x, cw = twoColumns ? (p.w - 12) / 2 : p.w, cy = p.y;
        auto label = [&] (const char* t, int dy) { u.tx (cx, cy + dy, t, c.dim); };

        // name, and whether it's the band's own gear (it goes to every rig)
        label ("Name", 3);
        const int oursW = Ui::btnW ("Ours");
        {
            const bool ours = same ([] (const Fixture& q) { return q.travels; }) && f.travels;
            BtnOpts og; og.on = ours;
            og.tip = "Your own gear: it goes with you, so it's the same light on every rig of the set (a change here changes it there), "
                     "and a venue's new rig can start with only your gear";
            og.act = [this, ours]
            {
                const auto sel = sh.sel;
                processor.editShow ([&] (Show& s2) { for (int i : sel) s2.setTravels (i, ! ours); }, true);
            };
            u.btn ("lours", cx + cw - oursW, cy, "Ours", og);
        }
        if (n == 1)
        {
            FieldOpts o; o.tip = "The light's name (the flash pads and the visualizer call it this)"; o.hint = "Name";
            o.commit = [this, first] (const juce::String& t)
            {
                const auto name = t.trim();
                if (name.isNotEmpty()) processor.editShow ([&] (Show& s2) { s2.renameFixture (first, name); });
            };
            u.field ("lname", cx + lw, cy, cw - lw - oursW - 3, f.name, o);
        }
        else u.tx (cx + lw, cy + 3, juce::String (n) + " lights", c.ink);
        cy += 21;

        // type: the show's types, the cheap pars first; the pencil opens its channels
        {
            label ("Type", 3);
            juce::StringArray items; std::vector<int> at;
            for (int t : v.order) { items.add (t < 0 ? juce::String() : v.types[(size_t) t].name); at.push_back (t); }
            const bool sameType = same ([] (const Fixture& q) { return q.typeIndex; });
            int cur = -1;
            for (size_t k = 0; k < at.size(); ++k) if (sameType && at[k] == f.typeIndex) cur = (int) k;
            u.choice ("ltype", cx + lw, cy, cw - lw - 21, items, cur, [this, at] (int k)
            {
                const int t = at[(size_t) k];
                if (t < 0) return;
                const auto model = processor.readShow ([t] (const Show& s2) { return juce::isPositiveAndBelow (t, (int) s2.types.size()) ? s2.types[(size_t) t] : FixtureType(); });
                if (model.numChannels() > 0) replaceModel (front, sh.sel, model);
            }, "What kind of light it is (its model): its type says which channel does what. Replace with another model has the library too");
            BtnOpts e; e.icon = "pencil"; e.tip = "The channels of this type, in DMX order, for every light of it: change them to match the light's manual";
            e.act = [this, t = f.typeIndex] { openType (front, sh, t); };
            u.btn ("ltypeedit", cx + cw - 18, cy, {}, e);
            cy += 21;
        }

        // role: what the factory looks use it as
        {
            label ("Role", 3);
            juce::StringArray items;
            items.add ("Auto (" + roleLabel (effectiveRole (f, v.type (first))) + ")");
            for (int r = 1; r < (int) FixtureRole::NumRoles; ++r) items.add (roleLabel ((FixtureRole) r));
            u.choice ("lrole", cx + lw, cy, cw - lw, items, same ([] (const Fixture& q) { return q.role; }) ? (int) f.role : -1,
                      [this] (int r) { editPicked ([r] (Fixture& q) { q.role = (FixtureRole) r; }, true); },
                      "What the light is for. The factory looks are written for roles (\"front left red\", \"heads sway\"), so Hedron builds them "
                      "for your lights. Auto picks it from the type and the place on stage.");
            cy += 21;
        }

        // the groups it's in (Groups in the list shows them all)
        {
            label ("Groups", 3);
            const auto in = processor.readShow ([&] (const Show& s2)
            {
                juce::StringArray common;
                for (size_t k = 0; k < sh.sel.size(); ++k)
                {
                    const auto here = s2.groupsOf (sh.sel[k]);
                    if (k == 0) common = here;
                    else for (int j = common.size(); --j >= 0;) if (! here.contains (common[j])) common.remove (j);
                }
                return common;
            });
            const auto text = in.isEmpty() ? juce::String ("none") : in.joinIntoString (", ");
            u.tx (cx + lw, cy + 3, Ui::fit (text, (cw - lw) / 6), in.isEmpty() ? c.dim : c.ink);
            auto& r = u.region ("lgroups", cx + lw, cy, cw - lw, 18);
            r.tip = (n > 1 ? "The groups all the picked lights are in: " : "The groups this light is in: ") + text + ". The list's Groups shows them all and makes your own.";
            r.click = [this] { sh.groupView = true; };
            cy += 21;
        }

        // DMX: the universe (which output, which cable run) and the address
        {
            label ("DMX", 3);
            juce::StringArray uni; for (int un = 1; un <= kUniverses; ++un) uni.add ("U" + juce::String (un));
            u.choice ("luni", cx + lw, cy, 48, uni, same ([] (const Fixture& q) { return q.universe; }) ? f.universe - 1 : -1,
                      [this] (int k) { editPicked ([k] (Fixture& q) { q.universe = k + 1; }, true); },
                      "DMX universe: which of the box's outputs (cable runs) the light is on. U2 = DMX 513+");
            const int ax = cx + lw + 51;
            if (n == 1)
            {
                FieldOpts o; o.numeric = true; o.maxChars = 3; o.tip = "The DMX address: set the light's display to it (1 to 512)";
                o.commit = [this, first] (const juce::String& t)
                {
                    if (t.trim().isEmpty()) return;
                    const int a = juce::jlimit (1, kUniverse, t.getIntValue());
                    processor.editShow ([&] (Show& s2) { if (juce::isPositiveAndBelow (first, (int) s2.fixtures.size())) s2.fixtures[(size_t) first].address = a; }, true);
                };
                u.field ("laddr", ax, cy, 42, juce::String (f.address), o);
                const int ch = v.channels (first);
                u.tx (ax + 48, cy + 3, Ui::fit (displayAddress (f.address) + ", " + juce::String (ch) + " ch", (cx + cw - ax - 48) / 6), c.dim);
            }
            cy += 21;
        }

        // the dimmer curve
        {
            label ("Curve", 3);
            juce::StringArray items; for (int k = 0; k < (int) DimmerCurve::NumCurves; ++k) items.add (curveLabel ((DimmerCurve) k));
            u.choice ("lcurve", cx + lw, cy, cw - lw, items, same ([] (const Fixture& q) { return q.curve; }) ? (int) f.curve : -1,
                      [this] (int k) { editPicked ([k] (Fixture& q) { q.curve = (DimmerCurve) k; }, true); },
                      "How its brightness goes out to it. LED (square law) evens out an LED's fade, S-curve eases in and out, Linear sends the show's values as they are");
            cy += 21;
        }

        if (twoColumns) { cx = p.x + cw + 12; cy = p.y; }
        cy += 3;
        // how it stands: the beam's angle and width, its size and turn
        struct Num { const char* sid; const char* name; float lo, hi, step, def; float Fixture::* m; const char* unit; int decimals; const char* tip; };
        const Num nums[] = {
            { "laim", "Aim", -180.0f, 180.0f, 1.0f, 0.0f, &Fixture::aim, "\xc2\xb0", 0, "Where the beam points: 0 straight down, positive to the right" },
            { "lbeam", "Beam", 0.2f, 3.0f, 0.05f, 1.0f, &Fixture::beamWidth, "\xc3\x97", 2, "How wide its beam is, times Beam width (Look section, Drawing)" },
            { "lsize", "Size", 0.3f, 3.0f, 0.05f, 1.0f, &Fixture::size, "\xc3\x97", 2, "How big it is drawn in the visualizer, times its type's own size" },
            { "lrot", "Turn", -90.0f, 90.0f, 1.0f, 0.0f, &Fixture::rotation, "\xc2\xb0", 0, "Its body turned (90: a bar standing upright)" } };
        for (const auto& k : nums)
        {
            label (k.name, 0);
            const float now = f.*(k.m), range = k.hi - k.lo;
            SliderOpts o; o.def = (k.def - k.lo) / range; o.snap = o.def; o.tip = juce::String (k.tip) + ": drag, Shift for fine, double-click for " + juce::String (k.def, k.decimals);
            const auto m = k.m; const float lo = k.lo, step = k.step;
            u.slider (k.sid, cx + lw, cy, cw - lw - 42, (now - lo) / range, [this, m, lo, range, step] (float val)
            {
                const float to = lo + std::round (val * range / step) * step;
                editPicked ([m, to] (Fixture& q) { q.*m = to; });
            }, o);
            u.txr (cx + cw, cy, juce::String (now, k.decimals) + juce::String::fromUTF8 (k.unit), c.num);
            cy += 15;
        }
        cy += 3;

        // which way it faces, a stand, a house light
        {
            label ("Faces", 3);
            BtnOpts a; a.on = f.faceAudience; a.tip = "It points at the audience (on stands behind the band): drawn as a glowing face, no beam";
            a.act = [this, on = f.faceAudience] { editPicked ([on] (Fixture& q) { q.faceAudience = ! on; q.aimedAt = false; if (! on) q.faceBand = false; }); };
            const int used = u.btn ("lfaceaud", cx + lw, cy, "Audience", a);
            BtnOpts b; b.on = f.faceBand; b.tip = "It stands in front of the stage pointing back at the band (a front wash): drawn from behind, lighting the band";
            b.act = [this, on = f.faceBand] { editPicked ([on] (Fixture& q) { q.faceBand = ! on; q.aimedAt = false; if (! on) q.faceAudience = false; }); };
            u.btn ("lfaceband", cx + lw + used + 3, cy, "Band", b);
            cy += 21;
            BtnOpts st; st.on = f.onStand; st.tip = "It stands on a stand: drawn with the stand down to the floor";
            st.act = [this, on = f.onStand] { editPicked ([on] (Fixture& q) { q.onStand = ! on; }); };
            const int used2 = u.btn ("lstand", cx + lw, cy, "On stand", st);
            BtnOpts hs; hs.on = f.houseLight; hs.tip = "A house light: its colour stays a warm white whatever the looks do, only its brightness follows the show";
            hs.act = [this, on = f.houseLight] { editPicked ([on] (Fixture& q) { q.houseLight = ! on; }); };
            u.btn ("lhouse", cx + lw + used2 + 3, cy, "House", hs);

        }
    }
};

std::unique_ptr<Page> makePatchSection (Frontend& f) { return std::make_unique<PatchSection> (f); }

}
