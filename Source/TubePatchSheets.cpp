#include "TubePatch.h"
#include "RigChanges.h"
#include "TubeView.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "PatchPage.h"
#include "FixtureLibrary.h"
#include "ChartReader.h"
#include "ChartOcr.h"
#include "FilePick.h"

namespace sl::tube::patch
{

using namespace sl::app;

namespace
{
    /** A channel as a light's manual names it: "Mode" for the program channel. */
    juce::String channelWord (ChannelKind k)
    {
        if (k == ChannelKind::Program)    return "Mode";
        if (k == ChannelKind::ColorWheel) return "Color wheel";
        if (k == ChannelKind::PanFine)    return "Pan fine";
        if (k == ChannelKind::TiltFine)   return "Tilt fine";
        if (k == ChannelKind::Generic)    return "Other";
        return kindName (k);
    }

    int indexOfType (const Show& s, const juce::String& name)
    {
        for (int i = 0; i < (int) s.types.size(); ++i) if (s.types[(size_t) i].name == name) return i;
        return -1;
    }

    /** The type the add form adds: the one picked, else a plain RGB par (a newcomer's first light). */
    int addTypeIn (const Show& s, const Shared& sh)
    {
        if (juce::isPositiveAndBelow (sh.addType, (int) s.types.size())) return sh.addType;
        const int par = indexOfType (s, "RGB Par (3ch)");
        return par >= 0 ? par : (s.types.empty() ? -1 : 0);
    }

    std::unique_ptr<juce::FileChooser> chartChooser;
}

std::vector<int> typeOrder (const Show& s)
{
    // the cheap LED pars' usual modes first, then the other built-in lights, then the set's own types
    std::vector<int> out;
    std::vector<bool> listed (s.types.size(), false);
    juce::StringArray builtin;
    for (const auto& t : Show::builtinTypes()) builtin.add (t.name);
    for (const auto& n : Show::commonParTypes())
        if (const int i = indexOfType (s, n); i >= 0 && ! listed[(size_t) i]) { out.push_back (i); listed[(size_t) i] = true; }
    if (! out.empty()) out.push_back (-1);
    const auto before = out.size();
    for (int i = 0; i < (int) s.types.size(); ++i)
        if (! listed[(size_t) i] && builtin.contains (s.types[(size_t) i].name)) { out.push_back (i); listed[(size_t) i] = true; }
    if (out.size() > before && std::find (listed.begin(), listed.end(), false) != listed.end()) out.push_back (-1);
    for (int i = 0; i < (int) s.types.size(); ++i)
        if (! listed[(size_t) i]) out.push_back (i);
    while (! out.empty() && out.back() < 0) out.pop_back();
    return out;
}

juce::String channelsText (const Show& s, int ti)
{
    if (! juce::isPositiveAndBelow (ti, (int) s.types.size())) return {};
    const auto& t = s.types[(size_t) ti];
    const int count = t.numChannels();
    juce::String text;
    for (int c = 0; c < count; ++c) text << (c > 0 ? ", " : "") << (c + 1) << " " << channelWord (t.channels[(size_t) c]);
    if (count > 0)
    {
        text << ". Set the light to its " << count << "-channel mode (" << count << "CH, the manual says how).";
        int kinds = 0;
        for (const auto& b : Show::builtinTypes())
            if (Show::commonParTypes().contains (b.name) && b.numChannels() == count) ++kinds;
        if (Show::commonParTypes().contains (t.name) && kinds > 1) text << " Not this order? " << count << " again.";
    }
    return text;
}

juce::String nameFor (const FixtureType& t)
{
    return Show::commonParTypes().contains (t.name) ? juce::String ("Par") : t.name.upToFirstOccurrenceOf (" (", false, false);
}

void loadDemo (Frontend& front, Shared& sh)
{
    auto load = [&front, &sh]
    {
        front.processor.replaceShow (Show::demoRig());
        front.processor.selectPreset (0);
        sh.sel.clear();
        sh.addType = -1;
    };
    if (front.processor.readShow ([] (const Show& s) { return s.fixtures.empty(); }))
    {
        front.closeSheet();
        load();
        return;
    }
    Answer replace; replace.label = "Replace"; replace.icon = "open"; replace.danger = true; replace.act = load;
    Answer keep; keep.label = "Keep"; keep.icon = "close";
    front.ask ("Load the demo rig?", "This replaces your lights and looks. Save your show first if you want to keep it.", { replace, keep });
}

//==============================================================================
namespace
{
    /** Add lights: the type on the left (the show's, found by name; the library, a photo of the chart, a new one),
        on the right how to find it by its channel count, what its channels are, how many, where, their name. */
    struct AddSheet final : Sheet
    {
        Frontend& front;
        Shared& sh;
        juce::String search;

        AddSheet (Frontend& f, Shared& s) : front (f), sh (s) { title = "Add lights"; width = 612; height = 336; }

        void pickByChannels (int count)
        {
            // the cheap pars' modes with that many channels, in the show (a built-in one deleted from it comes back);
            // again: the next one
            auto& proc = front.processor;
            std::vector<std::pair<juce::String, int>> kinds;
            const int now = proc.readShow ([&] (const Show& s)
            {
                for (const auto& n : Show::commonParTypes())
                    for (const auto& b : Show::builtinTypes())
                        if (b.name == n && b.numChannels() == count) kinds.push_back ({ n, indexOfType (s, n) });
                return addTypeIn (s, sh);
            });
            if (kinds.empty()) return;
            size_t pick = 0;
            for (size_t k = 0; k < kinds.size(); ++k)
                if (kinds[k].second >= 0 && kinds[k].second == now) pick = (k + 1) % kinds.size();
            auto [name, index] = kinds[pick];
            if (index < 0)
                proc.editShow ([&, n = name] (Show& s)
                {
                    for (const auto& b : Show::builtinTypes()) if (b.name == n) { s.types.push_back (b); break; }
                    index = (int) s.types.size() - 1;
                }, true);
            sh.addType = index;
            sh.addName.clear();
        }

        void add()
        {
            auto& proc = front.processor;
            const int count = juce::jlimit (1, 32, sh.addCount);
            std::vector<int> added;
            proc.editShow ([&] (Show& s)
            {
                const int ti = addTypeIn (s, sh);
                if (! juce::isPositiveAndBelow (ti, (int) s.types.size())) return;
                const auto& type = s.types[(size_t) ti];
                const auto base = sh.addName.trim().isNotEmpty() ? sh.addName.trim() : nameFor (type);
                const int n = type.numChannels();
                int addr = sh.addAddress > 0 ? sh.addAddress : juce::jmin (s.nextFreeAddress(), kUniverse);
                const int existing = (int) s.fixtures.size();
                // numbered on from the lights of that name there are: Par, then Par 2, Par 3 ...
                int highest = 0;
                for (const auto& f : s.fixtures)
                {
                    if (f.name == base) highest = juce::jmax (highest, 1);
                    else if (f.name.startsWith (base + " ") && f.name.substring (base.length() + 1).containsOnly ("0123456789"))
                        highest = juce::jmax (highest, f.name.substring (base.length() + 1).getIntValue());
                }
                const bool numbered = count > 1 || highest > 0;
                for (int i = 0; i < count; ++i)
                {
                    Fixture f;
                    f.name = numbered ? base + " " + juce::String (highest + i + 1) : base;
                    f.typeIndex = ti;
                    f.curve = defaultCurveFor (type);   // a new LED light: LED curve (lights from before stay linear)
                    f.address = addr;
                    f.y = type.shape == FixtureShape::Haze ? 0.85f : 0.15f;
                    if (count > 1) f.x = 0.1f + 0.8f * (float) i / (float) (count - 1);
                    else
                    {
                        // one at a time: left, right, then in between, so the looks have lights on both sides
                        f.x = 0.5f;
                        for (float px : { 0.1f, 0.9f, 0.37f, 0.63f, 0.23f, 0.77f, 0.5f })
                            if (std::none_of (s.fixtures.begin(), s.fixtures.end(), [&] (const Fixture& o) { return std::abs (o.x - px) < 0.05f && std::abs (o.y - f.y) < 0.1f; }))
                            { f.x = px; break; }
                    }
                    s.fixtures.push_back (f);
                    added.push_back (existing + i);
                    addr += n;
                }
            }, true);
            sh.sel = added;
            sh.addAddress = 0;
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            auto& proc = front.processor;
            struct T { int index; juce::String name; int channels; };
            std::vector<T> types;
            int now = -1, nowChannels = 0, nextFree = 1;
            bool common = false;
            juce::String nowName, text, nameNow;
            proc.readShow ([&] (const Show& sh2)
            {
                for (int i : typeOrder (sh2))
                    if (i >= 0 && (search.isEmpty() || sh2.types[(size_t) i].name.containsIgnoreCase (search)))
                        types.push_back ({ i, sh2.types[(size_t) i].name, sh2.types[(size_t) i].numChannels() });
                now = addTypeIn (sh2, sh);
                if (now >= 0)
                {
                    const auto& t = sh2.types[(size_t) now];
                    nowName = t.name; nowChannels = t.numChannels(); common = Show::commonParTypes().contains (t.name);
                    text = channelsText (sh2, now);
                    nameNow = sh.addName.isNotEmpty() ? sh.addName : nameFor (t);
                }
                nextFree = juce::jmin (sh2.nextFreeAddress(), kUniverse);
                return 0;
            });

            // the types
            const int lw = juce::jlimit (216, 276, (w * 2 / 5) / 6 * 6);
            std::vector<PaneTab> tabs;
            {
                PaneTab nw; nw.id = "addnew"; nw.icon = "plus"; nw.label = "New"; nw.tip = "A new fixture type from scratch: its channels from the light's manual";
                nw.act = [this] { openType (front, sh, -1); };
                PaneTab ed; ed.id = "addedit"; ed.icon = "pencil"; ed.label = "Edit"; ed.tip = "The channels of this type, in DMX order";
                ed.act = [this, now] { openType (front, sh, now); };
                tabs = { nw, ed };
            }
            auto p = u.pane (x, y + 6, lw, h - 6, "Types", {}, tabs);
            FieldOpts fo; fo.hint = "Find a type"; fo.tip = "Type a part of the type's name, then Return";
            fo.commit = [this] (const juce::String& t) { search = t.trim(); };
            u.field ("addsearch", p.x, p.y, p.w, search, fo);
            const int by = p.y + p.h - 18;
            {
                BtnOpts lib; lib.icon = "search"; lib.tip = "Find your light in the Open Fixture Library (a free collection, built in) and make its type";
                lib.act = [this] { openLibrary (front, sh); };
                const int used = u.btn ("addlib", p.x, by, "Library", lib);
                BtnOpts ph; ph.icon = "eye"; ph.tip = "Read the light's DMX chart from a photo (or a screenshot) of its manual: Hedron works out the channels";
                ph.act = [this] { openChart (front, sh); };
                u.btn ("addphoto", p.x + used + 6, by, "Photo", ph);
            }
            u.list ("addtypes", p.x, p.y + 24, p.w, by - 6 - p.y - 24, (int) types.size(), 12, [&] (int i, int rx, int ry, int rw)
            {
                const auto& t = types[(size_t) i];
                const auto rid = id ("addtype", t.index);
                const bool on = t.index == now, over = u.hot (rid);
                if (on) s.block (rx, ry, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (rx, ry, rw, 12, c.faint, 1);
                u.tx (rx + 3, ry, Ui::fit (t.name, (rw - 36) / 6), on ? c.on : c.ink);
                u.txr (rx + rw - 3, ry, juce::String (t.channels) + "ch", on ? c.on : c.num);
                auto& r = u.region (rid, rx, ry, rw, 12);
                r.on = on; r.tip = "Add " + t.name;
                r.click = [this, index = t.index] { sh.addType = index; sh.addName.clear(); };
            }, [&] { for (size_t k = 0; k < types.size(); ++k) if (types[k].index == now) return (int) k; return -1; }());

            // by channel count, the type's channels, how many, where, the name
            const int rx = x + lw + 12, rw = w - lw - 12;
            int cy = y + 3;
            u.tx (rx, cy, "A cheap LED par? Its channel count:", c.dim);
            cy += 15;
            {
                int bx = rx;
                for (int n : { 3, 4, 5, 6, 7, 8, 10 })
                {
                    BtnOpts o; o.on = common && nowChannels == n; o.w = 39;
                    o.tip = "A plain LED par in its " + juce::String (n) + "-channel mode (the light's menu shows it, e.g. " + juce::String (n) + "CH). Again: the next kind with " + juce::String (n) + " channels";
                    o.act = [this, n] { pickByChannels (n); };
                    bx += u.btn (id ("addch", n), bx, cy, juce::String (n), o) + 3;
                }
            }
            cy += 27;
            u.tx (rx, cy, Ui::fit (nowName, rw / 6), c.hi);
            cy += 15;
            {
                const int room = 48;
                s.clip (rx, cy, rw, room);
                const int used = u.wrap (rx, cy, rw, text, c.dim);
                s.unclip();
                u.region ("addchannels", rx, cy, rw, juce::jmin (room, used)).tip = text;
                cy += room + 6;
            }
            const int lx = rx + 66;
            {
                u.tx (rx, cy + 3, "How many", c.dim);
                FieldOpts o; o.numeric = true; o.maxChars = 2; o.tip = "How many lights of this type to add (1 to 32)";
                o.commit = [this] (const juce::String& t) { if (t.trim().isNotEmpty()) sh.addCount = juce::jlimit (1, 32, t.getIntValue()); };
                u.field ("addcount", lx, cy, 36, juce::String (sh.addCount), o);
                cy += 21;
            }
            {
                u.tx (rx, cy + 3, "Address", c.dim);
                FieldOpts o; o.numeric = true; o.maxChars = 3; o.tip = "The first light's DMX address (each light after it follows on). The next free one, unless you type one";
                o.commit = [this] (const juce::String& t) { sh.addAddress = t.trim().isEmpty() ? 0 : juce::jlimit (1, kUniverse, t.getIntValue()); };
                const int a = sh.addAddress > 0 ? sh.addAddress : nextFree;
                u.field ("addaddr", lx, cy, 42, juce::String (a), o);
                u.tx (lx + 48, cy + 3, Ui::fit (sh.addAddress > 0 ? juce::String ("typed") : juce::String ("the next free one"), (rx + rw - lx - 48) / 6), c.dim);
                cy += 21;
            }
            {
                u.tx (rx, cy + 3, "Name", c.dim);
                FieldOpts o; o.tip = "Their name: Par, then Par 2, Par 3 ..."; o.hint = "Name";
                o.commit = [this] (const juce::String& t) { sh.addName = t.trim(); };
                u.field ("addname", lx, cy, rw - 66, nameNow, o);
            }
            const int count = juce::jlimit (1, 32, sh.addCount);
            BtnOpts go; go.icon = "plus"; go.tip = "Add " + juce::String (count) + (count == 1 ? " light" : " lights") + " of this type";
            go.act = [this] { add(); };
            u.btn ("addgo", rx + rw - Ui::btnW ("Add"), y + h - 18, "Add", go);
            BtnOpts demo; demo.icon = "open"; demo.tip = "The demo rig instead: a small example rig (pars, moving heads, a strobe, a bar, a hazer) and five looks";
            demo.act = [this] { loadDemo (front, sh); };
            u.tx (rx, y + h - 15, "Or the demo rig", c.dim);
            u.btn ("adddemo", rx + 102, y + h - 18, "Load", demo);
        }
    };

    //==============================================================================
    /** The Open Fixture Library: search, pick a light and its mode, Use. */
    struct LibrarySheet final : Sheet
    {
        struct State
        {
            std::vector<sl::ui::FixtureLibrary::Entry> all, shown;
            juce::String about { "Loading the list..." }, search, title, status;
            bool loaded = false;
            int picked = -1, mode = 0, loading = 0;
            juce::var fixture;
            juce::String maker;
            void filter()
            {
                auto words = juce::StringArray::fromTokens (search.toLowerCase(), " ", "");
                words.removeEmptyStrings();
                shown.clear();
                for (const auto& e : all)
                {
                    const auto hay = (e.manufacturer + " " + e.model + " " + e.key).toLowerCase();
                    bool ok = true;
                    for (const auto& wd : words) ok = ok && hay.contains (wd);
                    if (ok) shown.push_back (e);
                }
            }
        };
        Frontend& front;
        Shared& sh;
        std::shared_ptr<State> st = std::make_shared<State>();

        LibrarySheet (Frontend& f, Shared& s) : front (f), sh (s)
        {
            title = "Fixture library"; width = 660; height = 360;
            juce::Thread::launch ([st = st]
            {
                juce::String about;
                auto entries = sl::ui::FixtureLibrary::readIndex (about);
                juce::MessageManager::callAsync ([st, entries, about] { st->all = entries; st->about = about; st->loaded = true; st->filter(); });
            });
        }

        void pick (int i)
        {
            if (! juce::isPositiveAndBelow (i, (int) st->shown.size())) return;
            st->picked = i; st->fixture = juce::var(); st->mode = 0;
            const auto e = st->shown[(size_t) i];
            st->title = e.manufacturer + "  " + e.model; st->status = "Loading..."; st->maker = e.manufacturer;
            const int round = ++st->loading;
            juce::Thread::launch ([st = st, e, round]
            {
                const auto json = sl::ui::FixtureLibrary::readFixture (e);
                juce::MessageManager::callAsync ([st, e, json, round]
                {
                    if (round != st->loading) return;   // another light was picked since
                    if (! json.isObject()) { st->status = "Couldn't load this light (no internet?)."; return; }
                    st->fixture = json; st->status.clear();
                    st->title = e.manufacturer + "  " + json["name"].toString();
                });
            });
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            const int lw = (w - 12) / 2;
            FieldOpts fo; fo.hint = "Search: maker or model, e.g. stairville par"; fo.tip = "Words of the maker or the model, then Return";
            fo.commit = [st = st] (const juce::String& t) { st->search = t.trim(); st->filter(); };
            u.field ("libsearch", x, y + 3, lw, st->search, fo);
            const int ly = y + 27, lh = h - 27 - 18;
            u.list ("libs", x, ly, lw, lh, (int) st->shown.size(), 12, [&] (int i, int rx, int ry, int rw)
            {
                const auto& e = st->shown[(size_t) i];
                const auto rid = id ("lib", i);
                const bool on = i == st->picked, over = u.hot (rid);
                if (on) s.block (rx, ry, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (rx, ry, rw, 12, c.faint, 1);
                const int mw = rw / 3;
                u.tx (rx + 3, ry, Ui::fit (e.manufacturer, mw / 6 - 1), on ? c.on : c.dim);
                u.tx (rx + 3 + mw, ry, Ui::fit (e.model, (rw - mw - 6) / 6), on ? c.on : c.ink);
                auto& r = u.region (rid, rx, ry, rw, 12);
                r.on = on; r.tip = e.manufacturer + " " + e.model;
                r.click = [this, i] { pick (i); };
            }, st->picked);
            const juce::String count = st->loaded ? juce::String ((int) st->shown.size()) + " of " + st->about : st->about;
            u.tx (x, y + h - 12, Ui::fit (count, lw / 6), c.dim);

            // the light picked: its modes, its channels, Use
            const int rx = x + lw + 12, rw = w - lw - 12;
            int cy = y + 3;
            if (st->picked < 0)
            {
                u.wrap (rx, cy, rw, "Search for the maker or the model, then pick a light. The library is open-fixture-library.org, a free collection "
                        "made by lighting people (MIT licence), built into Hedron. Cheap lights are often sold under many names: if yours isn't "
                        "there, make the type by hand from the manual's DMX chart.", c.dim);
                return;
            }
            u.tx (rx, cy, Ui::fit (st->title, rw / 6), c.hi);
            cy += 18;
            if (! st->fixture.isObject()) { u.tx (rx, cy, st->status, c.dim); return; }
            const auto modes = ofl::modes (st->fixture);
            juce::StringArray items;
            for (const auto& m : modes) items.add (m.name + " (" + juce::String (m.channels) + " channels)");
            st->mode = juce::jlimit (0, juce::jmax (0, (int) modes.size() - 1), st->mode);
            u.choice ("libmode", rx, cy, rw, items, st->mode, [st = st] (int i) { st->mode = i; }, "The light's DMX mode: set the light to the same one in its menu");
            cy += 24;
            juce::StringArray notes;
            const auto t = ofl::toFixtureType (st->fixture, st->mode, st->maker, &notes);
            juce::StringArray lines;
            for (size_t i = 0; i < t.channels.size(); ++i) lines.add ("Ch " + juce::String ((int) i + 1) + "  " + kindName (t.channels[i]));
            for (const auto& n : notes) lines.add ("Check: " + n);
            u.list ("libchannels", rx, cy, rw, y + h - 24 - cy, lines.size(), 12, [&] (int i, int ax, int ay, int aw)
            {
                u.tx (ax, ay, Ui::fit (lines[i], aw / 6), lines[i].startsWith ("Check") ? c.warn : c.ink);
            });
            BtnOpts use; use.icon = "check"; use.tip = "Make a type of this light and mode: check the channels against its manual, then Add it";
            use.act = [this, t, notes]
            {
                openType (front, sh, -1, &t, "From the library: check the channels against the light's manual"
                          + juce::String (notes.isEmpty() ? "" : " (" + notes[0] + (notes.size() > 1 ? " ..." : "") + ")") + ", then Add.");
            };
            u.btn ("libuse", rx + rw - Ui::btnW ("Use"), y + h - 18, "Use", use);
        }
    };

    //==============================================================================
    /** A fixture type: its name, how it looks on the stage, its channels in DMX order. */
    struct TypeSheet final : Sheet
    {
        Frontend& front;
        Shared& sh;
        int index = -1;
        juce::String name;
        FixtureShape shape = FixtureShape::Par;
        std::vector<ChannelKind> ch;
        juce::String note;
        int noteKind = 0;     // 0 dim, 1 ok, 2 bad

        TypeSheet (Frontend& f, Shared& s, int typeIndex, const FixtureType* fresh, const juce::String& firstNote) : front (f), sh (s)
        {
            title = "Fixture type"; width = 600; height = 396;
            if (fresh != nullptr) { index = -1; name = fresh->name; shape = fresh->shape; ch = fresh->channels; }
            else if (typeIndex >= 0) load (typeIndex);
            else blank();
            if (firstNote.isNotEmpty()) say (firstNote, 0);
        }

        void say (const juce::String& t, int kind) { note = t; noteKind = kind; }
        void load (int ti)
        {
            front.processor.readShow ([&] (const Show& s)
            {
                if (! juce::isPositiveAndBelow (ti, (int) s.types.size())) return 0;
                const auto& t = s.types[(size_t) ti];
                index = ti; name = t.name; shape = t.shape; ch = t.channels;
                return 0;
            });
            note.clear();
        }
        void blank()
        {
            index = -1; name = "My new light"; shape = FixtureShape::Par;
            ch = { ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue };
            say ("Name it, set the channels from the light's manual (its DMX chart), then Add.", 0);
        }

        void save (bool asNew)
        {
            if (ch.empty()) { say ("Add at least one channel.", 2); return; }
            FixtureType t;
            t.name = name.trim().isEmpty() ? juce::String ("Custom fixture") : name.trim();
            t.shape = shape;
            t.channels = ch;
            int at = index;
            front.processor.editShow ([&] (Show& s)
            {
                if (asNew || ! juce::isPositiveAndBelow (at, (int) s.types.size())) { s.types.push_back (t); at = (int) s.types.size() - 1; }
                else s.types[(size_t) at] = t;
            }, true);
            index = at; name = t.name;
            sh.addType = at; sh.addName.clear();
            say (asNew ? "Added \"" + t.name + "\": it's the type to add now." : juce::String ("Saved. Lights of this type use the new channel layout."), 1);
        }

        void remove()
        {
            juce::String err;
            const int at = index;
            front.processor.editShow ([&] (Show& s)
            {
                if (! juce::isPositiveAndBelow (at, (int) s.types.size())) return;
                if (s.types.size() <= 1) { err = "Keep at least one type."; return; }
                for (auto& f : s.fixtures)
                    if (f.typeIndex == at) { err = "\"" + s.types[(size_t) at].name + "\" is still used by " + f.name + "."; return; }
                s.types.erase (s.types.begin() + at);
                for (auto& f : s.fixtures) if (f.typeIndex > at) --f.typeIndex;
            }, true);
            if (err.isNotEmpty()) { say (err, 2); return; }
            if (sh.addType == at) sh.addType = -1; else if (sh.addType > at) --sh.addType;
            load (juce::jmax (0, at - 1));
            say ("Type deleted.", 1);
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            auto& s = u.s; const auto& c = u.c;
            juce::StringArray names; std::vector<int> at;
            front.processor.readShow ([&] (const Show& sh2) { for (int i : typeOrder (sh2)) { names.add (i < 0 ? juce::String() : sh2.types[(size_t) i].name); at.push_back (i); } return 0; });
            title = index < 0 ? "New fixture type" : "Fixture type";
            const int lw = 66;
            int cy = y + 3;
            // which type: one of the show's, or a new one
            u.tx (x, cy + 3, "Type", c.dim);
            {
                int cur = -1;
                for (size_t k = 0; k < at.size(); ++k) if (at[k] == index && index >= 0) cur = (int) k;
                const int nw = Ui::btnW ("New");
                u.choice ("typepick", x + lw, cy, w - lw - nw - 6, names, cur, [this, at] (int k) { if (at[(size_t) k] >= 0) load (at[(size_t) k]); },
                          index < 0 ? juce::String ("A new type: Add puts it in the show") : juce::String ("The type to change"));
                BtnOpts nb; nb.icon = "plus"; nb.tip = "Start a new fixture type from scratch"; nb.act = [this] { blank(); };
                u.btn ("typenew", x + w - nw, cy, "New", nb);
            }
            cy += 21;
            u.tx (x, cy + 3, "Name", c.dim);
            {
                const int sw = juce::jmin (180, (w - lw) / 2);
                FieldOpts o; o.tip = "The type's name: the light's maker and model, and its mode"; o.hint = "Name";
                o.commit = [this] (const juce::String& t) { name = t; };
                u.field ("typename", x + lw, cy, w - lw - sw - 6 - 42, name, o);
                u.tx (x + w - sw - 42, cy + 3, "Looks", c.dim);
                u.choice ("typeshape", x + w - sw, cy, sw, allShapeNames(), (int) shape, [this] (int k) { shape = (FixtureShape) k; }, "How the light is drawn on the stage");
            }
            cy += 27;

            // the channels, in DMX order
            PaneTab add; add.id = "tchadd"; add.icon = "plus"; add.label = "Add"; add.tip = "One more channel at the end";
            add.act = [this] { ch.push_back (ChannelKind::Generic); };
            const int bottom = y + h - 18 - 6 - (note.isNotEmpty() ? 15 : 0);
            const auto p = u.pane (x, cy + 3, w, bottom - cy - 3, "Channels, in DMX order", {}, { add });
            // all of them as text, to type or paste
            {
                FieldOpts o; o.tip = "The channels as text, separated by commas (Dimmer, Red, Green, Blue, Strobe ...): type or paste, then Return";
                o.commit = [this] (const juce::String& t)
                {
                    std::vector<ChannelKind> parsed; juce::String err;
                    if (FixtureType::parseChannelList (t, parsed, err)) { ch = parsed; note.clear(); }
                    else say (err, 2);
                };
                FixtureType tmp; tmp.channels = ch;
                u.tx (p.x, p.y + 3, "As text", c.dim);
                u.field ("typetext", p.x + lw - 6, p.y, p.w - lw + 6, tmp.channelListString(), o);
            }
            const juce::String help = "Look up the DMX chart in the light's manual (set the light to the same channel mode). One row per channel, in order. "
                                      "Anything Hedron doesn't know (macros, gobo rotation, modes) is Generic: it stays at 0 unless a look sets it. "
                                      "Most lights need their Program/Mode channel at 0 for DMX control.";
            static juce::StringArray kinds;
            if (kinds.isEmpty()) for (int k = 0; k < (int) ChannelKind::NumKinds; ++k) kinds.add (sl::ui::kindDescription ((ChannelKind) k));
            u.list ("tchannels", p.x, p.y + 24, p.w, p.h - 24, (int) ch.size(), 21, [&] (int i, int rx, int ry, int rw)
            {
                u.tx (rx, ry + 3, "Ch " + juce::String (i + 1), c.dim);
                const int bw = 18, kx = rx + 42, kw = rw - 42 - 3 * (bw + 3) - 3;
                u.choice (id ("tch", i), kx, ry, kw, kinds, (int) ch[(size_t) i], [this, i] (int k) { if (juce::isPositiveAndBelow (i, (int) ch.size())) ch[(size_t) i] = (ChannelKind) k; },
                          "What channel " + juce::String (i + 1) + " does. " + help);
                int bx = kx + kw + 3;
                if (i > 0) { BtnOpts o; o.icon = "up"; o.tip = "Move it up"; o.act = [this, i] { if (i < (int) ch.size()) std::swap (ch[(size_t) i], ch[(size_t) i - 1]); }; u.btn (id ("tchup", i), bx, ry, {}, o); }
                bx += bw + 3;
                if (i + 1 < (int) ch.size()) { BtnOpts o; o.icon = "down"; o.tip = "Move it down"; o.act = [this, i] { if (i + 1 < (int) ch.size()) std::swap (ch[(size_t) i], ch[(size_t) i + 1]); }; u.btn (id ("tchdown", i), bx, ry, {}, o); }
                bx += bw + 6;
                BtnOpts del; del.icon = "trash"; del.text = c.bad; del.tip = "Remove this channel";
                del.act = [this, i] { if (i < (int) ch.size()) ch.erase (ch.begin() + i); };
                u.btn (id ("tchdel", i), bx, ry, {}, del);
            });
            (void) s;
            if (note.isNotEmpty())
            {
                u.tx (x, y + h - 18 - 15, Ui::fit (note, w / 6), noteKind == 2 ? c.bad : noteKind == 1 ? c.ok : c.dim);
                u.region ("typenote", x, y + h - 33, w, 12).tip = note;
            }
            // Delete on its own at the left, the two saves at the right
            if (index >= 0)
            {
                BtnOpts d; d.icon = "trash"; d.text = c.bad; d.tip = "Delete this type (not while a light uses it)"; d.act = [this] { remove(); };
                u.btn ("typedelete", x, y + h - 18, "Delete", d);
            }
            {
                BtnOpts hb; hb.icon = "help"; hb.tip = "Open the manual at Making your own fixture type";
                hb.act = [this] { front.closeSheet(); showHelp (front, "making-your-own-fixture-type"); };
                u.btn ("typehelp", index >= 0 ? x + Ui::btnW ("Delete") + 6 : x, y + h - 18, "Explain", hb);
            }
            int bx = x + w;
            BtnOpts nw; nw.icon = "plus"; nw.tip = "Add it to the show as a new type (it becomes the type to add)"; nw.act = [this] { save (true); };
            bx -= Ui::btnW ("Add"); u.btn ("typeadd", bx, y + h - 18, "Add", nw);
            if (index >= 0)
            {
                BtnOpts sv; sv.icon = "save"; sv.tip = "Save the changes to this type: its lights use the new channel layout"; sv.act = [this] { save (false); };
                bx -= Ui::btnW ("Save") + 6; u.btn ("typesave", bx, y + h - 18, "Save", sv);
            }
        }
    };

    //==============================================================================
    /** A new rig, or the one in use renamed. */
    struct RigSheet final : Sheet
    {
        Frontend& front;
        Shared& sh;
        bool rename;
        juce::String name, current, problem;

        RigSheet (Frontend& f, Shared& s, bool r) : front (f), sh (s), rename (r)
        {
            title = rename ? "Rename the rig" : "A new rig";
            width = 432; height = rename ? 120 : 156;
            const auto [suggested, now] = front.processor.readShow ([] (const Show& sh2) { return std::pair (sh2.freeRigName ("New rig"), sh2.rigName()); });
            current = now;
            name = rename ? now : suggested;
        }

        void make (bool copy, bool ourGear = false)
        {
            const auto wanted = name.trim();
            juce::String made;
            front.processor.editShow ([&] (Show& s)
            {
                const int at = ourGear ? s.addRigWithOurGear (wanted) : s.addRig (wanted, copy);
                made = s.rigs[(size_t) at].name;
            });
            if (auto* hooks = front.processor.appHooks; hooks != nullptr && hooks->useRigHere) hooks->useRigHere (made);
            sh.sel.clear();
            front.closeSheet();
        }

        void renameNow()
        {
            const auto wanted = name.trim();
            if (wanted.isEmpty() || wanted == current) { front.closeSheet(); return; }
            bool done = false;
            front.processor.editShow ([&] (Show& s) { done = s.renameRig (s.activeRig, wanted); });
            if (! done) { problem = "This set has a rig called \"" + wanted + "\" already."; return; }
            if (auto* hooks = front.processor.appHooks; hooks != nullptr && hooks->rigRenamed) hooks->rigRenamed (current, wanted);
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            int cy = y + 3;
            cy += u.wrap (x, cy, w, rename ? "The places that play with \"" + current + "\" keep it under its new name."
                                           : juce::String ("A rig is the lights of one room or stage: their types, DMX addresses, where they stand and their calibration. "
                                                           "Looks, pads and songs are shared by all rigs. The place you're in plays with the new rig."), c.dim) + 6;
            u.tx (x, cy + 3, "Name", c.dim);
            FieldOpts o; o.tip = "The rig's name"; o.commit = [this] (const juce::String& t) { name = t; problem.clear(); };
            u.field ("rigname", x + 42, cy, w - 42, name, o);
            if (problem.isNotEmpty()) u.tx (x, y + h - 33, Ui::fit (problem, w / 6), c.bad);
            int bx = x + w;
            if (rename)
            {
                BtnOpts r; r.icon = "check"; r.tip = "Rename it"; r.act = [this] { renameNow(); };
                bx -= Ui::btnW ("Rename"); u.btn ("rigok", bx, y + h - 18, "Rename", r);
                return;
            }
            BtnOpts cp; cp.icon = "copy"; cp.tip = "A new rig with a copy of " + current + "'s lights"; cp.act = [this] { make (true); };
            bx -= Ui::btnW ("Copy"); u.btn ("rigcopy", bx, y + h - 18, "Copy", cp);
            const int ours = front.processor.readShow ([] (const Show& s2)
            {
                return (int) std::count_if (s2.fixtures.begin(), s2.fixtures.end(), [] (const Fixture& f) { return f.travels; });
            });
            if (ours > 0)
            {
                BtnOpts og; og.icon = "plus"; og.tip = "A new rig with only your own gear (" + juce::String (ours) + (ours == 1 ? " light" : " lights")
                                                       + "): a venue's rig, to add the house lights to";
                og.act = [this] { make (false, true); };
                bx -= Ui::btnW ("Our gear") + 6; u.btn ("rigours", bx, y + h - 18, "Our gear", og);
            }
            BtnOpts em; em.icon = "plus"; em.tip = "A new rig without lights"; em.act = [this] { make (false); };
            bx -= Ui::btnW ("Add") + 6; u.btn ("rigempty", bx, y + h - 18, "Add", em);
        }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() == juce::KeyPress::returnKey) { if (rename) renameNow(); return true; }
            return false;
        }
    };
}

void openAdd (Frontend& f, Shared& sh) { f.open (std::make_unique<AddSheet> (f, sh)); }
void openLibrary (Frontend& f, Shared& sh) { f.open (std::make_unique<LibrarySheet> (f, sh)); }
void openType (Frontend& f, Shared& sh, int typeIndex, const FixtureType* fresh, const juce::String& note) { f.open (std::make_unique<TypeSheet> (f, sh, typeIndex, fresh, note)); }
void openRigName (Frontend& f, Shared& sh, bool rename) { f.open (std::make_unique<RigSheet> (f, sh, rename)); }

namespace
{
    /** Text broken into lines of at most `chars` letters, at spaces. */
    juce::StringArray wrapped (const juce::String& text, int chars)
    {
        juce::StringArray lines;
        juce::String line;
        for (const auto& word : juce::StringArray::fromTokens (text, " ", ""))
        {
            if (line.isNotEmpty() && line.length() + 1 + word.length() > chars) { lines.add (line); line.clear(); }
            line << (line.isEmpty() ? "" : " ") << word;
        }
        if (line.isNotEmpty()) lines.add (line);
        return lines;
    }

    /** Changes: what the rig's changes do to the songs (RigChanges), worked out once when it opens. */
    struct ChangesSheet final : Sheet
    {
        Frontend& front;
        RigChanges changes;
        juce::String rig;
        bool known = true;

        explicit ChangesSheet (Frontend& f) : front (f)
        {
            title = "What changed";
            width = 600; height = 360;
            rig = front.processor.readShow ([] (const Show& s) { return s.rigName(); });
            const auto before = front.processor.rigAsOpened (rig);
            known = before.has_value();
            if (known)
            {
                const auto now = front.processor.readShow ([] (const Show& s) { return s; });
                changes = rigChanges (now, *before);
            }
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            int cy = y + 3;
            const juce::String intro = ! known ? "\"" + rig + "\" was made since the set was opened: there's nothing to compare it with yet."
                                     : changes.empty() ? "The lights of \"" + rig + "\" are as they were when the set was opened (or when you last said Got it)."
                                     : "What your changes to the lights of \"" + rig + "\" do, since the set was opened (or you last said Got it). "
                                       "The looks follow the lights by themselves; this says where it shows.";
            cy += u.wrap (x, cy, w, intro, c.dim) + 6;
            // the lines, a heading over each kind, broken to the sheet's width
            struct Row { juce::String text; bool head = false; bool first = false; };
            std::vector<Row> rows;
            const int chars = juce::jmax (20, (w - 18) / 6);
            auto add = [&] (const juce::String& heading, const juce::StringArray& lines)
            {
                if (lines.isEmpty()) return;
                rows.push_back ({ heading, true });
                for (const auto& line : lines)
                {
                    bool first = true;
                    for (const auto& part : wrapped (line, chars)) { rows.push_back ({ part, false, first }); first = false; }
                }
            };
            add ("The lights", changes.lights);
            add ("The songs", changes.songs);
            const int listH = y + h - 24 - cy;
            u.list ("changeslist", x, cy, w, listH, (int) rows.size(), 12, [&] (int i, int rx, int ry, int rw)
            {
                const auto& r = rows[(size_t) i];
                if (r.head) { u.tx (rx, ry, r.text, c.info); return; }
                if (r.first) u.tx (rx + 3, ry, "-", c.dim);
                u.tx (rx + 12, ry, Ui::fit (r.text, (rw - 12) / 6), c.ink);
            });
            // a check for the scripts: every line as one text
            u.region ("changestext", x, cy, w, juce::jmax (12, listH)).tip = (changes.lights.joinIntoString (" ") + " " + changes.songs.joinIntoString (" ")).trim();
            int bx = x + w;
            BtnOpts cl; cl.icon = "close"; cl.tip = "Close (the list stays until you say Got it)"; cl.act = [this] { front.closeSheet(); };
            bx -= Ui::btnW ("Close"); u.btn ("changesclose", bx, y + h - 18, "Close", cl);
            if (known && ! changes.empty())
            {
                BtnOpts ok; ok.icon = "check"; ok.tip = "The lights as they are now are the new start: the list is empty until you change them again";
                ok.act = [this] { front.processor.rigChangesSeen(); front.closeSheet(); };
                bx -= Ui::btnW ("Got it") + 6; u.btn ("changesok", bx, y + h - 18, "Got it", ok);
            }
        }
    };
}

void openChanges (Frontend& f, Shared&) { f.open (std::make_unique<ChangesSheet> (f)); }

namespace
{
    /** A new group of the picked lights, or one of the band's groups renamed. */
    struct GroupSheet final : Sheet
    {
        Frontend& front;
        Shared& sh;
        int group;   // renamed, -1: a new one
        juce::String name, current, problem;
        int count = 0;

        GroupSheet (Frontend& f, Shared& s, int g) : front (f), sh (s), group (g)
        {
            title = group >= 0 ? "Rename the group" : "A new group";
            width = 432; height = 132;
            count = (int) sh.sel.size();
            const auto [suggested, now] = front.processor.readShow ([g, &s] (const Show& s2)
            {
                // a group made from the kinds of lights that's picked: its name for a start ("Front 2")
                const auto base = s.group.isNotEmpty() && Show::isAutoGroupName (s.group) ? s.group : juce::String ("Group");
                return std::pair (s2.freeGroupName (base), juce::isPositiveAndBelow (g, (int) s2.groups.size()) ? s2.groups[(size_t) g].name : juce::String());
            });
            current = now;
            name = group >= 0 ? now : suggested;
        }

        void ok()
        {
            const auto wanted = name.trim();
            if (wanted.isEmpty()) { problem = "The group needs a name."; return; }
            if (Show::isAutoGroupName (wanted)) { problem = "\"" + wanted + "\" is one of the groups made from the kinds of lights: pick another name."; return; }
            bool done = false;
            const auto sel = sh.sel;
            if (group >= 0) front.processor.editShow ([&] (Show& s) { done = s.renameGroup (group, wanted); });
            else front.processor.editShow ([&] (Show& s) { done = s.addGroup (wanted, sel) >= 0; });
            if (! done) { problem = "This set has a group called \"" + wanted + "\" already."; return; }
            sh.group = wanted;
            sh.groupView = true;
            front.closeSheet();
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            int cy = y + 3;
            const juce::String text = group >= 0
                ? "Looks and pads will find the group by its new name."
                : count == 0 ? juce::String ("No lights are picked: the group starts empty. Pick lights and use Take picked to fill it.")
                             : "A group of the " + juce::String (count) + (count == 1 ? " picked light" : " picked lights")
                               + ", in the order they were picked. It goes with the set; each rig has its own lights in it.";
            cy += u.wrap (x, cy, w, text, c.dim) + 6;
            u.tx (x, cy + 3, "Name", c.dim);
            FieldOpts o; o.tip = "The group's name (\"Singer special\", \"Outer bars\")"; o.commit = [this] (const juce::String& t) { name = t; problem.clear(); };
            u.field ("groupname", x + 42, cy, w - 42, name, o);
            if (problem.isNotEmpty()) u.tx (x, y + h - 33, Ui::fit (problem, w / 6), c.bad);
            BtnOpts b; b.icon = "check"; b.tip = group >= 0 ? "Rename it" : "Make the group"; b.act = [this] { ok(); };
            const juce::String label = group >= 0 ? "Rename" : "Make";
            u.btn ("groupok", x + w - Ui::btnW (label), y + h - 18, label, b);
        }
    };
}

void openGroupName (Frontend& f, Shared& sh, int renameGroup) { f.open (std::make_unique<GroupSheet> (f, sh, renameGroup)); }

void openChart (Frontend& front, Shared& sh)
{
    // the old interface's chart reader, over the whole window (the tube under it), as the old Patch tab opens it
    pickFiles (chartChooser, "Pick a photo of the DMX chart", juce::File::getSpecialLocation (juce::File::userPicturesDirectory), sl::chartFileWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [&front, &sh] (const juce::Array<juce::File>& files)
    {
        if (files.isEmpty()) return;
        juce::Component* host = nullptr;
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents() && host == nullptr; ++i)
            if (auto* win = dynamic_cast<juce::ResizableWindow*> (juce::Desktop::getInstance().getComponent (i)))
                if (auto* content = win->getContentComponent())
                    for (auto* child : content->getChildren())
                        if (dynamic_cast<TubeView*> (child) != nullptr) { host = content; break; }
        if (host == nullptr) return;
        front.closeSheet();
        auto sheet = std::make_unique<sl::ui::ChartReader::Overlay> (files.getFirst());
        sheet->reader.onAdd = [&front, &sh] (const FixtureType& t)
        {
            // as Add does with a type made by hand (the colour wheel's slots read from the chart come along)
            int index = -1;
            front.processor.editShow ([&] (Show& s) { s.types.push_back (t); index = (int) s.types.size() - 1; }, true);
            sh.addType = index; sh.addName.clear();
            openType (front, sh, index, nullptr, "Added \"" + t.name + "\" from the photo: it's the type to add. Set the light to that mode, Add it, then Test each light.");
        };
        sheet->reader.onClose = [&sh]
        {
            // later: this runs inside the reader's own button
            juce::MessageManager::callAsync ([&sh] { sh.chart = nullptr; });
        };
        sheet->setBounds (host->getLocalBounds());
        host->addAndMakeVisible (*sheet);
        sheet->toFront (false);
        sheet->reader.grabKeyboardFocus();
        sh.chart = std::move (sheet);
    });
}

}
