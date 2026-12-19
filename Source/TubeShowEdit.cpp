#include "TubeShow.h"
#include "PartFades.h"

#include <optional>

namespace sl::tube
{

using namespace sl::app;

Px lookColourPx (const Palette& c, const juce::String& colour)
{
    std::array<int, 4> v {};
    if (! lookColourRgbw (colour, v)) return c.dim;
    // white adds to the three (as the light would look)
    return c.real (juce::jmin (255, v[0] + v[3]), juce::jmin (255, v[1] + v[3]), juce::jmin (255, v[2] + v[3]));
}

//==============================================================================
// the Song pane: the song's name and colors, the part's name, fades and place

void ShowPage::songSide (Ui& u, const Box& b)
{
    const auto& c = u.c;
    if (song < 0) { u.wrap (b.x, b.y, b.w, "This song has nothing in the light show yet.", c.dim); return; }
    struct Info { juce::String name; SongPalette palette; std::optional<SongPart> part; Preset look; };
    const auto in = processor.readShow ([this] (const Show& sh)
    {
        Info i;
        if (! juce::isPositiveAndBelow (song, (int) sh.songs.size())) return i;
        const auto& so = sh.songs[(size_t) song];
        i.name = so.name; i.palette = so.palette;
        if (juce::isPositiveAndBelow (part, (int) so.parts.size()))
        {
            i.part = so.parts[(size_t) part];
            if (juce::isPositiveAndBelow (i.part->preset, (int) sh.presets.size())) i.look = sh.presets[(size_t) i.part->preset];
        }
        return i;
    });
    const bool leftover = host.isLeftoverSong (song);
    const int L = 42, fx = b.x + L, fw = b.w - L;
    int y = b.y;
    auto label = [&] (const juce::String& t) { u.tx (b.x, y + 3, t, c.dim); };

    label ("Name");
    {
        FieldOpts o; o.hint = "Song name"; o.tip = "The song's name (Return keeps it)";
        o.commit = [this] (const juce::String& t) { renameSong (t); };
        u.field ("songname", fx, y, fw, in.name, o);
    }
    y += 21;
    label ("Colours");
    {
        const auto& presets = palettePresets();
        juce::StringArray items { "Own colours (no palette)" };
        int current = 0;
        bool known = ! in.palette.isSet();
        for (int i = 0; i < (int) presets.size(); ++i)
        {
            items.add (presets[(size_t) i].name);
            if (in.palette.isSet() && presets[(size_t) i].sameColours (in.palette)) { current = i + 1; known = true; }
        }
        int own = -1;
        if (! known) { items.add (in.palette.name.isNotEmpty() ? in.palette.name : juce::String ("Its own colours")); own = current = items.size() - 1; }
        items.add (known ? "Make your own..." : "Change your own...");
        const int makeOwn = items.size() - 1, s0 = song, n = (int) presets.size();
        const int sw = in.palette.isSet() ? 36 : 0;
        u.choice ("songcolors", fx, y, fw - sw, items, current, [this, s0, n, own, makeOwn] (int i)
        {
            if (i == makeOwn) { front.open (makePaletteSheet (front, s0)); return; }
            if (i == own) return;
            host.setShowSongColours (s0, i == 0 ? SongPalette {} : palettePresets()[(size_t) (i - 1)]);
        }, "The song's colours: a main, an accent for the loud parts and hits, and a neutral white. Every look plays in them. Own colours: looks as made");
        if (sw > 0)
        {
            const juce::String cols[] = { in.palette.main, in.palette.accent, in.palette.neutral };
            for (int i = 0; i < 3; ++i) u.s.block (b.x + b.w - 34 + i * 12, y + 3, 10, 12, lookColourPx (c, cols[i]), 1);
        }
    }
    y += 21;
    if (leftover)
    {
        BtnOpts o; o.icon = "trash"; o.text = c.bad; o.tip = "This song isn't one of the set's songs (it came along from another set): take it and its parts out of the light show";
        const int s0 = song; const auto name = in.name;
        o.act = [this, s0, name]
        {
            Answer rm; rm.label = "Remove"; rm.icon = "trash"; rm.danger = true; rm.act = [this, s0] { host.removeLeftoverSong (s0); };
            Answer keep; keep.label = "Keep"; keep.icon = "close";
            front.ask ("Remove \"" + name + "\"?", "It isn't one of this set's songs (it came along from another set). This removes it and its parts from the light show. The looks stay in the library. Undo brings it back.", { rm, keep });
        };
        const int bw = u.btn ("songremove", b.x, y, "Remove", o);
        u.tx (b.x + bw + 6, y + 3, Ui::fit ("Not in the set", (b.w - bw - 6) / 6), c.dim);
        y += 21;
    }
    y += 3;
    u.s.dots (b.x, y, b.w, 1, c.line);
    y += 6;

    // the part
    if (! in.part.has_value())
    {
        u.wrap (b.x, y, b.w, numParts > 0 ? "Click a part on the left to change its name, fades and order." : "No parts yet: put a look on (Library) and press Add above the parts.", c.dim);
        return;
    }
    const auto& pt = *in.part;
    u.tx (b.x, y, "Part ", c.info);
    u.tx (b.x + 30, y, juce::String (part + 1) + " of " + juce::String (numParts), c.hi);
    y += 15;
    label ("Name");
    {
        FieldOpts o; o.hint = "Intro, Verse, Chorus..."; o.tip = "The part's name (Return keeps it)";
        o.commit = [this] (const juce::String& t) { renamePart (t); };
        u.field ("partname", fx, y, fw, pt.label, o);
    }
    y += 21;
    label ("In");
    {
        juce::StringArray items;
        for (const auto& ch : partFadeInChoices()) items.add (ch.name);
        items.set (0, "Look's own (" + (in.look.fadeBeats <= 0.0f && in.look.fadeMs <= 0.0f ? juce::String ("cut") : fadeDescription (in.look.fadeMs, in.look.fadeBeats)) + ")");
        int current = partFadeInChoice (pt);
        if (current < 0) { items.add (partFadeDescription (pt)); current = items.size() - 1; }   // dragged to another length on the Timeline
        const int n = (int) partFadeInChoices().size();
        u.choice ("fadein", fx, y, fw, items, current, [this, n] (int i)
        {
            if (i < n) editPart ([i] (SongPart& p) { setPartFadeIn (p, partFadeInChoices()[(size_t) i]); });
        }, "How this part comes in: the look's own fade, a cut, or a fade of its own (beats and bars follow the tempo)");
    }
    y += 21;
    label ("Out");
    {
        juce::StringArray items;
        for (const auto& ch : partFadeOutChoices()) items.add (ch.second);
        int current = partFadeOutChoice (pt);
        if (current < 0) { items.add (fadeDescription (0.0f, pt.fadeOutBeats)); current = items.size() - 1; }
        const int n = (int) partFadeOutChoices().size();
        u.choice ("fadeout", fx, y, fw, items, current, [this, n] (int i)
        {
            if (i < n) editPart ([i] (SongPart& p) { p.fadeOutBeats = partFadeOutChoices()[(size_t) i].first; p.fadeByHand = true; });
        }, "The lights fade to black over this long before the next part starts (while the song plays, not when you step through by hand)");
    }
    y += 21;
    label ("Ramp");
    {
        juce::StringArray items;
        for (const auto& ch : partRampChoices()) items.add (ch.name);
        int current = partRampChoice (pt);
        if (current < 0) { items.add (partRampDescription (pt)); current = items.size() - 1; }
        const int n = (int) partRampChoices().size();
        u.choice ("ramp", fx, y, fw, items, current, [this, n] (int i)
        {
            if (i < n) editPart ([i] (SongPart& p) { p.rampFrom = partRampChoices()[(size_t) i].from; p.rampTo = partRampChoices()[(size_t) i].to; p.fadeByHand = true; });
        }, "The part's brightness, from the first number to the second over the part: 30-100% builds up, 100-30% dies away, 50% stays at half");
    }
    y += 24;
    int bx = b.x;
    if (part > 0) { BtnOpts o; o.icon = "up"; o.act = [this] { movePart (-1); }; o.tip = "Move this part up, before the one above"; bx += u.btn ("partup", bx, y, "Up", o) + 3; }
    if (part < numParts - 1) { BtnOpts o; o.icon = "down"; o.act = [this] { movePart (1); }; o.tip = "Move this part down, after the one below"; bx += u.btn ("partdown", bx, y, "Down", o) + 3; }
    BtnOpts del; del.icon = "trash"; del.text = c.bad; del.act = [this] { removePart(); }; del.tip = "Take this part out of the song (its look stays in the library)";
    u.btn ("partdelete", b.x + b.w - Ui::btnW ("Delete"), y, "Delete", del);
}

//==============================================================================
// the Channels pane: the picked lights' channels in the look that is on (as the classic Show tab's Channels panel)

namespace
{
    /** DMX channels (0-based) of every picked light that correspond to channel `ci` of the first one's type. */
    std::vector<int> targetsFor (const Show& show, const std::vector<int>& sel, int ci)
    {
        std::vector<int> out;
        if (sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) show.fixtures.size())) return out;
        const auto& ref = show.fixtures[(size_t) sel.front()];
        const auto* refType = show.typeOf (ref);
        if (refType == nullptr || ! juce::isPositiveAndBelow (ci, refType->numChannels())) return out;
        const auto kind = refType->channels[(size_t) ci];
        int occurrence = 0;
        for (int i = 0; i < ci; ++i) if (refType->channels[(size_t) i] == kind) ++occurrence;
        for (int fi : sel)
        {
            if (! juce::isPositiveAndBelow (fi, (int) show.fixtures.size())) continue;
            const auto& f = show.fixtures[(size_t) fi];
            const auto* t = show.typeOf (f);
            if (t == nullptr) continue;
            const int idx = f.typeIndex == ref.typeIndex ? ci : t->indexOfKind (kind, occurrence);
            const int ch = f.firstChannel() + idx;
            if (idx >= 0 && juce::isPositiveAndBelow (ch, kChannels)) out.push_back (ch);
        }
        return out;
    }

    template <typename Fn>
    void forEachPicked (Show& show, const std::vector<int>& sel, Fn&& fn)
    {
        for (int fi : sel)
            if (juce::isPositiveAndBelow (fi, (int) show.fixtures.size()))
                if (auto* t = show.typeOf (show.fixtures[(size_t) fi]))
                    fn (show.fixtures[(size_t) fi], *t);
    }

    const char* fxIcon (FxShape s)
    {
        switch (s)
        {
            case FxShape::Sine: return "fxsine";
            case FxShape::Triangle: return "fxtri";
            case FxShape::SawUp: case FxShape::SawDown: case FxShape::FadeHalf: return "fxsaw";
            case FxShape::Square: return "fxsquare";
            case FxShape::Pulse: return "fxpulse";
            case FxShape::Random: case FxShape::SmoothRandom: return "fxrandom";
            case FxShape::None: case FxShape::NumShapes: default: return nullptr;
        }
    }

    struct Swatch { juce::uint32 argb; bool white; const char* name; };
    const Swatch swatches[] = { { 0xffff0000, false, "Red" }, { 0xffff6000, false, "Orange" }, { 0xffffd000, false, "Yellow" },
                                { 0xff00ff00, false, "Green" }, { 0xff00ffff, false, "Cyan" }, { 0xff0000ff, false, "Blue" },
                                { 0xff8000ff, false, "Purple" }, { 0xffff00a0, false, "Pink" }, { 0xffffffff, true, "White" } };

    void applyColour (Show& s, const std::vector<int>& sel, int a, juce::Colour col, bool white)
    {
        auto& p = s.presets[(size_t) a];
        forEachPicked (s, sel, [&] (Fixture& f, const FixtureType& t)
        {
            auto set = [&] (ChannelKind k, int v)
            {
                for (int occ = 0;; ++occ)
                {
                    const int i = t.indexOfKind (k, occ);
                    if (i < 0) break;
                    const int ch = f.firstChannel() + i;
                    if (juce::isPositiveAndBelow (ch, kChannels)) p.values[(size_t) ch] = (uint8_t) v;
                }
            };
            const bool hasW = t.indexOfKind (ChannelKind::White) >= 0;
            if (white && hasW) { set (ChannelKind::Red, 0); set (ChannelKind::Green, 0); set (ChannelKind::Blue, 0); set (ChannelKind::White, 255); }
            else { set (ChannelKind::Red, col.getRed()); set (ChannelKind::Green, col.getGreen()); set (ChannelKind::Blue, col.getBlue()); set (ChannelKind::White, 0); }
            set (ChannelKind::Amber, 0);
            set (ChannelKind::UV, 0);
            // a colour wheel: the nearest slot (the band's heads: 0 white, 10 red, 20 orange, 30 yellow, 40 green, 50 blue, 60 pink, 70 cyan)
            if (t.indexOfKind (ChannelKind::ColorWheel) >= 0)
            {
                static const juce::uint32 slots[] = { 0xffffffff, 0xffff0000, 0xffff6000, 0xffffd000, 0xff00ff00, 0xff0000ff, 0xffff00ff, 0xff00ffff };
                int best = 0; float bestD = 1e9f;
                for (int i = 0; i < 8; ++i)
                {
                    const juce::Colour sc (slots[i]);
                    const float d = std::abs (sc.getFloatRed() - col.getFloatRed()) + std::abs (sc.getFloatGreen() - col.getFloatGreen()) + std::abs (sc.getFloatBlue() - col.getFloatBlue());
                    if (d < bestD) { bestD = d; best = i; }
                }
                set (ChannelKind::ColorWheel, best * 10 + 4);
            }
            // the colour shows: a dimmer at 0 goes up
            const int di = t.indexOfKind (ChannelKind::Dimmer);
            if (di >= 0)
            {
                const int ch = f.firstChannel() + di;
                if (juce::isPositiveAndBelow (ch, kChannels) && p.values[(size_t) ch] == 0 && p.fx[(size_t) ch].shape == FxShape::None) p.values[(size_t) ch] = 255;
            }
        });
    }

    void applyIntensity (Show& s, const std::vector<int>& sel, int a, bool full)
    {
        auto& p = s.presets[(size_t) a];
        forEachPicked (s, sel, [&] (Fixture& f, const FixtureType& t)
        {
            const bool hasDimmer = t.indexOfKind (ChannelKind::Dimmer) >= 0;
            for (int i = 0; i < t.numChannels(); ++i)
            {
                const auto k = t.channels[(size_t) i];
                const int ch = f.firstChannel() + i;
                if (! juce::isPositiveAndBelow (ch, kChannels)) continue;
                if (k == ChannelKind::Dimmer) p.values[(size_t) ch] = full ? 255 : 0;
                else if (! hasDimmer && isColourKind (k) && ! full) p.values[(size_t) ch] = 0;
                else if (! hasDimmer && full && (k == ChannelKind::Red || k == ChannelKind::Green || k == ChannelKind::Blue || k == ChannelKind::White)) p.values[(size_t) ch] = 255;
            }
        });
    }
}

void ShowPage::channelSide (Ui& u, const Box& b)
{
    auto& s = u.s; const auto& c = u.c;
    if (selection.empty())
    {
        u.wrap (b.x, b.y, b.w, "Click a light in the visualizer to change its channels in the look that is on. Shift-click adds one, a drag around several picks them all.", c.dim);
        return;
    }
    struct Ch { juce::String name; ChannelKind kind; int value = 0; ChannelFx fx {}; };
    std::vector<Ch> chans;
    int type = -1, used = 0;
    const int a = active;
    processor.readShow ([&] (const Show& sh)
    {
        const auto& ref = sh.fixtures[(size_t) selection.front()];
        const auto* t = sh.typeOf (ref);
        type = ref.typeIndex;
        used = sh.timesUsed (a);
        if (t == nullptr) return;
        std::map<ChannelKind, int> seen;
        for (int ci = 0; ci < t->numChannels(); ++ci)
        {
            const auto k = t->channels[(size_t) ci];
            const int n = ++seen[k];
            Ch ch { kindName (k), k };
            if (std::count (t->channels.begin(), t->channels.end(), k) > 1) ch.name << " " << n;
            const int dmx = ref.firstChannel() + ci;
            if (juce::isPositiveAndBelow (dmx, kChannels)) { ch.value = sh.presets[(size_t) a].values[(size_t) dmx]; ch.fx = sh.presets[(size_t) a].fx[(size_t) dmx]; }
            chans.push_back (ch);
        }
    });
    if (type != rowsType) { rows.clear(); anchorRow = -1; rowsType = type; }   // channels are picked within one type of light
    const bool locked = isLocked (a);
    const auto picked = selection;
    // a change to a picked channel goes to every picked channel
    auto rowsFor = [this] (int ci) { return std::find (rows.begin(), rows.end(), ci) != rows.end() ? rows : std::vector<int> { ci }; };
    auto write = [this, a, picked, rowsFor] (int ci, std::function<void (Preset&, int)> fn)
    {
        const auto these = rowsFor (ci);
        processor.editShow ([&] (Show& sh) { for (int r : these) for (int ch : targetsFor (sh, picked, r)) fn (sh.presets[(size_t) a], ch); });
    };

    int y = b.y;
    u.tx (b.x, y, Ui::fit (selectionText(), b.w / 6), c.hi);
    y += 15;
    if (locked)
        y += u.wrap (b.x, y, b.w, "Factory look (locked): to change it, copy it to My looks (Library > Edit > Copy to My looks).", c.hot) + 6;
    else
    {
        if (used > 1) { u.tx (b.x, y, Ui::fit ("The look is in " + juce::String (used) + " parts", b.w / 6), c.dim); y += 15; }
        for (int i = 0; i < 9; ++i)
        {
            const auto& sw = swatches[i];
            const juce::Colour col (sw.argb);
            const auto sid = id ("swatch", i);
            const int sx = b.x + i * 15;
            s.block (sx, y, 12, 12, c.real (col.getRed(), col.getGreen(), col.getBlue()), 1);
            if (u.hot (sid)) s.frame (sx - 2, y - 2, 16, 16, c.hi, 1);
            auto& r = u.region (sid, sx, y, 12, 12);
            r.tip = juce::String ("Make the picked lights ") + sw.name + " in this look";
            r.click = [this, a, picked, col, white = sw.white] { processor.editShow ([&] (Show& sh) { applyColour (sh, picked, a, col, white); }); };
        }
        y += 18;
        int bx = b.x;
        { BtnOpts o; o.icon = "bulb"; o.tip = "The picked lights at full brightness in this look (lights without a dimmer go full white)"; o.act = [this, a, picked] { processor.editShow ([&] (Show& sh) { applyIntensity (sh, picked, a, true); }); }; bx += u.btn ("chfull", bx, y, "Full", o) + 3; }
        { BtnOpts o; o.icon = "minus"; o.tip = "The picked lights dark in this look"; o.act = [this, a, picked] { processor.editShow ([&] (Show& sh) { applyIntensity (sh, picked, a, false); }); }; bx += u.btn ("choff", bx, y, "Off", o) + 3; }
        {
            BtnOpts o; o.icon = "follow"; o.tip = "Staggers the picked lights' effects one after another (in patch order), so one effect runs from light to light: a chase";
            o.act = [this, a, picked]
            {
                if (picked.size() < 2) return;
                processor.editShow ([&] (Show& sh)
                {
                    auto& p = sh.presets[(size_t) a];
                    const float n = (float) picked.size();
                    float i = 0.0f;
                    forEachPicked (sh, picked, [&] (Fixture& f, const FixtureType& t)
                    {
                        for (int k = 0; k < t.numChannels(); ++k)
                            if (const int ch = f.firstChannel() + k; juce::isPositiveAndBelow (ch, kChannels) && p.fx[(size_t) ch].shape != FxShape::None) p.fx[(size_t) ch].phase = i / n;
                        i += 1.0f;
                    });
                });
            };
            u.btn ("chspread", bx, y, "Spread", o);
        }
        y += 21;
        // which channels a change goes to
        bx = b.x;
        auto pickRows = [this, chans] (std::function<bool (ChannelKind)> want)
        {
            rows.clear(); anchorRow = -1;
            for (int i = 0; i < (int) chans.size(); ++i) if (want (chans[(size_t) i].kind)) rows.push_back (i);
        };
        { BtnOpts o; o.icon = "sel"; o.tip = "Pick the colour channels (red, green, blue, white, amber, UV): one change sets them all"; o.act = [pickRows] { pickRows ([] (ChannelKind k) { return isColourKind (k); }); }; bx += u.btn ("rowscolor", bx, y, "Colours", o) + 3; }
        { BtnOpts o; o.icon = "sel"; o.tip = "Pick every channel"; o.act = [pickRows] { pickRows ([] (ChannelKind) { return true; }); }; bx += u.btn ("rowsall", bx, y, "All", o) + 3; }
        { BtnOpts o; o.icon = "sel"; o.tip = "Pick no channel"; o.act = [pickRows] { pickRows ([] (ChannelKind) { return false; }); }; u.btn ("rowsnone", bx, y, "None", o); }
        y += 24;
    }

    // the channels, one row each; the effect of the one picked last under them
    const int footH = locked ? 0 : 63;
    const int listH = juce::jmax (15, b.y + b.h - y - footH - (footH > 0 ? 6 : 0));
    u.list ("chrows", b.x, y, b.w, listH, (int) chans.size(), 15, [&] (int i, int rx, int ry, int rw)
    {
        const auto& ch = chans[(size_t) i];
        const bool on = std::find (rows.begin(), rows.end(), i) != rows.end();
        const auto nid = id ("chname", i);
        if (on) s.block (rx, ry + 1, 45, 13, u.hot (nid) ? c.selhi : c.sel, 1); else if (u.hot (nid)) s.block (rx, ry + 1, 45, 13, c.faint, 1);
        u.tx (rx + 3, ry + 2, Ui::fit (ch.name, 7), on ? c.on : c.ink);
        auto& nr = u.region (nid, rx, ry + 1, 45, 13);
        nr.on = on;
        nr.tip = "Pick " + ch.name + " (Shift: a range, Ctrl: add or take away): a change goes to every picked channel";
        nr.down = [this, i] (const Pointer&, const juce::ModifierKeys& mods)
        {
            if (mods.isShiftDown() && anchorRow >= 0)
            {
                if (! mods.isCommandDown()) rows.clear();
                for (int k = juce::jmin (anchorRow, i); k <= juce::jmax (anchorRow, i); ++k) if (std::find (rows.begin(), rows.end(), k) == rows.end()) rows.push_back (k);
            }
            else if (mods.isCommandDown())
            {
                if (const auto it = std::find (rows.begin(), rows.end(), i); it != rows.end()) rows.erase (it); else rows.push_back (i);
                anchorRow = i;
            }
            else { rows = { i }; anchorRow = i; }
        };
        const int slw = rw - 48 - 6 - 18 - 6 - 9;
        SliderOpts o; o.def = 0.0f; o.off = locked; o.tip = ch.name + ": " + juce::String (ch.value) + ". Drag, Shift for fine, double-click for 0";
        u.slider (id ("ch", i), rx + 48, ry + 2, slw, (float) ch.value / 255.0f, [write, i] (float v)
        {
            const auto val = (uint8_t) juce::roundToInt (v * 255.0f);
            write (i, [val] (Preset& p, int dmx) { p.values[(size_t) dmx] = val; });
        }, o);
        u.txr (rx + rw - 9 - 3, ry + 2, juce::String (ch.value), on ? c.hi : c.num);
        if (const char* ic = fxIcon (ch.fx.shape)) u.icon (ic, rx + rw - 9, ry + 3, c.acc);
    });
    if (locked || chans.empty()) return;

    // the effect
    const int fr = juce::isPositiveAndBelow (anchorRow, (int) chans.size()) ? anchorRow : ! rows.empty() && juce::isPositiveAndBelow (rows.front(), (int) chans.size()) ? rows.front() : 0;
    const auto& ch = chans[(size_t) fr];
    int fy = b.y + b.h - footH;
    s.dots (b.x, fy - 3, b.w, 1, c.line);
    u.tx (b.x, fy, "Effect ", c.info);
    u.tx (b.x + 42, fy, Ui::fit (ch.name + (rowsFor (fr).size() > 1 ? " +" + juce::String ((int) rowsFor (fr).size() - 1) : juce::String()), (b.w - 42) / 6), c.hi);
    fy += 15;
    const bool fxOn = ch.fx.shape != FxShape::None;
    const int clearW = Ui::btnW ("Clear"), shapeW = (b.w - clearW - 6) * 55 / 100, rateW = b.w - clearW - 6 - shapeW - 3;
    u.choice ("fxshape", b.x, fy, shapeW, allFxShapeNames(), (int) ch.fx.shape, [write, fr] (int i)
    {
        write (fr, [i] (Preset& p, int dmx) { p.fx[(size_t) dmx].shape = (FxShape) i; });
    }, "The channel's effect: it moves between the channel's value and High, in time with the tempo");
    {
        juce::StringArray rates;
        int best = 0;
        for (int i = 0; i < (int) fxRates().size(); ++i)
        {
            rates.add (fxRateName (fxRates()[(size_t) i]));
            if (std::abs (fxRates()[(size_t) i] - ch.fx.rate) < std::abs (fxRates()[(size_t) best] - ch.fx.rate)) best = i;
        }
        u.choice ("fxrate", b.x + shapeW + 3, fy, rateW, rates, best, [write, fr] (int i)
        {
            const float r = fxRates()[(size_t) i];
            write (fr, [r] (Preset& p, int dmx) { p.fx[(size_t) dmx].rate = r; });
        }, "How long one cycle of the effect is, in beats", ! fxOn);
    }
    {
        BtnOpts o; o.icon = "erase"; o.tip = "Take every effect off the picked lights in this look";
        o.act = [this, a, picked]
        {
            processor.editShow ([&] (Show& sh)
            {
                forEachPicked (sh, picked, [&] (Fixture& f, const FixtureType& t)
                {
                    for (int k = 0; k < t.numChannels(); ++k) if (const int dmx = f.firstChannel() + k; juce::isPositiveAndBelow (dmx, kChannels)) sh.presets[(size_t) a].fx[(size_t) dmx] = ChannelFx {};
                });
            });
        };
        u.btn ("fxclear", b.x + b.w - clearW, fy, "Clear", o);
    }
    fy += 21;
    {
        u.tx (b.x, fy, "High", fxOn ? c.dim : c.line);
        SliderOpts o; o.def = 1.0f; o.off = ! fxOn; o.tip = "The value the effect moves to: " + juce::String ((int) ch.fx.high);
        u.slider ("fxhigh", b.x + 42, fy, b.w - 42 - 24, (float) ch.fx.high / 255.0f, [write, fr] (float v)
        {
            const auto val = (uint8_t) juce::roundToInt (v * 255.0f);
            write (fr, [val] (Preset& p, int dmx) { p.fx[(size_t) dmx].high = val; });
        }, o);
        u.txr (b.x + b.w, fy, juce::String ((int) ch.fx.high), fxOn ? c.num : c.line);
    }
    fy += 15;
    {
        u.tx (b.x, fy, "Phase", fxOn ? c.dim : c.line);
        SliderOpts o; o.def = 0.0f; o.off = ! fxOn; o.tip = "Where in its cycle the effect starts (different phases on several lights: a chase)";
        u.slider ("fxphase", b.x + 42, fy, b.w - 42 - 24, ch.fx.phase, [write, fr] (float v)
        {
            const float ph = (float) juce::roundToInt (v * 100.0f) / 100.0f;
            write (fr, [ph] (Preset& p, int dmx) { p.fx[(size_t) dmx].phase = ph; });
        }, o);
        u.txr (b.x + b.w, fy, juce::String (ch.fx.phase, 2), fxOn ? c.num : c.line);
    }
}

}
