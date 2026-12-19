#include "TubeShow.h"
#include "AutoLook.h"

namespace sl::tube
{

using namespace sl::app;

//==============================================================================
// the library: the looks, a page of 16 at a time (a bank of the factory looks or of My looks, or the Starter page)

int ShowPage::padIndex (int i) const
{
    if (starterLibrary) return starterLooks()[(size_t) i].index;
    return (userLibrary ? kNumPresets : 0) + bank * kPadsPerBank + i;
}

int ShowPage::copyToMyLooks (int idx)
{
    int target = -1;
    processor.editShow ([&] (Show& sh)
    {
        for (int i = kNumPresets; i < kAllPresets; ++i)
            if (sh.presets[(size_t) i].isEmpty()) { target = i; break; }
        if (target < 0) return;
        sh.presets[(size_t) target] = sh.presets[(size_t) idx];
        if (sh.presets[(size_t) target].name.isEmpty()) sh.presets[(size_t) target].name = presetLabel (idx);
    });
    if (target < 0) { front.say ("My looks are full", "All 128 slots of My looks are used. Clear one first (right-click a look > Clear)."); return -1; }
    processor.selectLibraryPreset (target);
    userLibrary = true; starterLibrary = false; libraryPicked = true;
    bank = (target % kNumPresets) / kPadsPerBank;
    return target;
}

const ShowPage::Preview& ShowPage::previewOf (int idx)
{
    // its key: the look's channels on this rig and the rig's lights (where they stand)
    const int patch = processor.getPatchVersion();
    const auto key = processor.readShow ([idx, patch] (const Show& sh)
    {
        const auto& pr = sh.presets[(size_t) idx];
        uint64_t h = 1469598103934665603ull;
        auto mix = [&h] (const void* data, size_t n) { for (size_t k = 0; k < n; ++k) { h ^= ((const uint8_t*) data)[k]; h *= 1099511628211ull; } };
        mix (&idx, sizeof (idx));
        mix (&patch, sizeof (patch));
        for (const auto& f : sh.fixtures)
        {
            const float place[] = { f.x, f.y, f.aim, f.rotation, (float) f.typeIndex, (float) f.firstChannel(), f.faceAudience ? 1.0f : 0.0f, f.faceBand ? 1.0f : 0.0f };
            mix (place, sizeof (place));
            if (const auto* t = sh.typeOf (f))
                for (int c = 0; c < t->numChannels(); ++c)
                    if (const int ch = f.firstChannel() + c; juce::isPositiveAndBelow (ch, kChannels))
                    {
                        const auto& fx = pr.fx[(size_t) ch];
                        const float fxv[] = { (float) fx.shape, (float) fx.high, fx.rate, fx.phase };
                        mix (&pr.values[(size_t) ch], 1);
                        mix (fxv, sizeof (fxv));
                    }
        }
        const bool empty = pr.isEmpty();
        mix (&empty, sizeof (empty));
        return h;
    });
    auto& p = previews[idx];
    if (p.valid && p.key == key) return p;
    processor.readShow ([&] (const Show& sh)
    {
        const auto& pr = sh.presets[(size_t) idx];
        const bool empty = pr.isEmpty();
        p.preview = empty ? LookPreview {} : previewLook (sh, pr);
        const auto reach = empty ? LookReach {} : lookReach (sh, idx, p.preview);
        p.nothing = reach.nothing;
        p.note = reach.note();
        p.moods = 0;
        for (int m = 1; m < 5; ++m) if (! empty && lookHasMood (sh, pr, (LookMood) m)) p.moods |= 1 << m;
    });
    p.key = key; p.valid = true;
    return p;
}

void ShowPage::librarySide (Ui& u, const Box& b)
{
    auto& s = u.s; const auto& c = u.c;
    int y = b.y;
    {
        const bool wide = b.w >= 216;
        int bx = b.x;
        BtnOpts st; st.on = starterLibrary; st.act = [this] { showStarter(); }; st.tip = "Sixteen factory looks that make a whole show on any rig, from the dark intro to the blackout. Start here";
        bx += u.btn ("libstarter", bx, y, "Starter", st) + 3;
        BtnOpts fa; fa.on = ! starterLibrary && ! userLibrary; fa.act = [this] { showSet (false); }; fa.tip = "The 128 looks that come with Hedron, built for your lights. Locked: copy one to My looks to change it";
        bx += u.btn ("libfactory", bx, y, "Factory", fa) + 3;
        BtnOpts my; my.on = ! starterLibrary && userLibrary; my.act = [this] { showSet (true); }; my.tip = "Your own looks: 128 slots that Hedron never overwrites. Songs and flash pads use them like any look";
        u.btn ("libmine", bx, y, wide ? "My looks" : "Mine", my);
    }
    y += 21;
    if (starterLibrary) u.tx (b.x, y + 3, Ui::fit ("16 looks for a whole show, on any rig", b.w / 6), c.dim);
    else
        for (int k = 0; k < kBanks; ++k)
        {
            const auto bid = id ("bank", k);
            const int bx = b.x + k * 21;
            const bool on = k == bank, over = u.hot (bid);
            if (on) s.block (bx, y, 18, 18, over ? c.selhi : c.sel, 1); else { if (over) s.block (bx, y, 18, 18, c.faint, 1); s.frame (bx, y, 18, 18, over ? c.ink : c.line, 1); }
            const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + k));
            u.txc (bx, 18, y + 3, letter, on ? c.on : over ? c.hi : c.ink);
            auto& r = u.region (bid, bx, y, 18, 18);
            r.on = on; r.click = [this, k] { bank = k; }; r.tip = "Bank " + letter + ": looks " + letter + "1 to " + letter + "16";
        }
    y += 21;
    {
        u.tx (b.x, y + 3, "Mood", c.dim);
        juce::StringArray moods;
        for (int m = 0; m < 5; ++m) moods.add (moodName ((LookMood) m));
        u.choice ("libmood", b.x + 36, y, juce::jmin (114, b.w - 36), moods, mood, [this] (int m) { mood = m; },
                  "Dims the looks that aren't like this (they stay in their slots: each slot is a MIDI note)");
    }
    y += 24;

    const int hintH = b.h >= 160 ? 15 : 0;
    int nothingHere = 0;
    const int firstNote = processor.readShow ([] (const Show& sh) { return sh.midiIn.firstNote; });
    u.list ("looks", b.x, y, b.w, b.y + b.h - y - hintH, kPadsPerBank, 12, [&] (int i, int a, int ry, int rw)
    {
        const int idx = padIndex (i);
        const auto& pv = previewOf (idx);
        const auto info = processor.readShow ([idx] (const Show& sh) { const auto& pr = sh.presets[(size_t) idx]; return std::pair (pr.name, pr.isEmpty()); });
        const bool empty = info.second, cur = idx == active;
        const bool offMood = mood > 0 && (empty || (pv.moods & (1 << mood)) == 0);
        if (pv.nothing) ++nothingHere;
        const juce::String name = starterLibrary ? juce::String (starterLooks()[(size_t) i].name) : info.first.isNotEmpty() ? info.first : juce::String ("Empty");
        auto& r = u.region (id ("look", i), a, ry, rw, 12);
        const bool over = u.hot (id ("look", i));
        if (cur) s.block (a, ry, rw, 12, over ? c.selhi : c.sel, 1); else if (over) s.block (a, ry, rw, 12, c.faint, 1);
        r.on = cur;
        juce::String tip;
        if (starterLibrary) tip << starterLooks()[(size_t) i].use << " (" << presetLabel (idx) << " " << info.first << ")";
        else if (! empty) tip << presetLabel (idx) << " " << name << (firstNote + idx <= 127 ? ", note " + juce::MidiMessage::getMidiNoteName (firstNote + idx, true, true, 4) : juce::String());
        else tip << presetLabel (idx) << ": empty";
        if (pv.nothing) tip << ". " << pv.note;
        r.tip = tip + ". Click: put it on. Right-click: more";
        r.click = [this, idx] { processor.selectLibraryPreset (idx); };
        r.dbl = [this, idx] { processor.selectLibraryPreset (idx); front.open (makeLookSheet (*this, front, idx)); };
        r.context = [this, idx, &u, a, ry] { lookMenu (u, idx, a, ry + 12); };
        // the look as a little stage: each light where it stands, in its color and brightness
        s.block (a + 2, ry + 1, 26, 10, c.black, 1);
        if (! offMood)
            for (const auto& l : pv.preview.lights)
            {
                if (l.shape == FixtureShape::Haze) continue;
                const int lx = a + 3 + juce::roundToInt (juce::jlimit (0.0f, 1.0f, l.x) * 22.0f), ly = ry + 2 + juce::roundToInt (juce::jlimit (0.0f, 1.0f, l.y) * 6.0f);
                const float k = juce::jlimit (0.0f, 1.0f, std::sqrt (l.level));
                if (l.level > 0.02f) s.fill (lx, ly, 2, 2, c.real (juce::roundToInt (l.colour.getRed() * k), juce::roundToInt (l.colour.getGreen() * k), juce::roundToInt (l.colour.getBlue() * k)));
                else s.fill (lx, ly, 1, 1, c.faint);
            }
        const Px col = cur ? c.on : offMood || empty ? c.line : pv.nothing ? c.dim : c.ink;
        u.tx (a + 33, ry, presetLabel (idx), cur ? c.on : c.dim);
        u.tx (a + 33 + 42, ry, Ui::fit (name, (rw - 33 - 42) / 6), col);
    });
    if (hintH > 0)
        u.tx (b.x, b.y + b.h - 12, Ui::fit (nothingHere > 0 ? "Dim: " + juce::String (nothingHere) + (nothingHere == 1 ? " look lights" : " looks light") + " nothing on this rig"
                                                          : juce::String ("Right-click a look: add it as a part, more"), b.w / 6), c.dim);
}

void ShowPage::lookMenu (Ui& u, int idx, int x, int y)
{
    const bool locked = isLocked (idx), lastInSet = (idx + 1) % kNumPresets == 0;
    std::vector<MenuItem> m;
    MenuItem add { "Add as a part", [this, idx] { addPart (idx); }, "plus" };
    add.off = song < 0; add.tip = "The look as a new part of the song, after the part that is on"; m.push_back (add);
    m.push_back ({ "Edit...", [this, idx] { processor.selectLibraryPreset (idx); front.open (makeLookSheet (*this, front, idx)); }, "pencil" });
    if (! isUserPreset (idx)) { MenuItem mine { "Copy to My looks", [this, idx] { copyToMyLooks (idx); }, "copy" }; mine.tip = "A copy in My looks, to change it there"; m.push_back (mine); }
    m.push_back ({});
    m.push_back ({ "Copy", [this, idx] { clipboard = std::make_unique<Preset> (processor.readShow ([idx] (const Show& sh) { return sh.presets[(size_t) idx]; })); } });
    MenuItem paste { "Paste", [this, idx] { if (clipboard != nullptr) { const auto p = *clipboard; processor.editShow ([&] (Show& sh) { sh.presets[(size_t) idx] = p; }); } } };
    paste.off = clipboard == nullptr || locked; m.push_back (paste);
    MenuItem dup { "Duplicate to the next place", [this, idx] { processor.editShow ([&] (Show& sh) { sh.presets[(size_t) idx + 1] = sh.presets[(size_t) idx]; }); } };
    dup.off = lastInSet || isLocked (idx + 1); m.push_back (dup);
    m.push_back ({});
    {
        // what Stage mode's rehearsal lights show while the set is stopped (again: Hedron's own warm white)
        const auto [isIt, empty] = processor.readShow ([idx] (const Show& sh) { return std::make_pair (sh.rehearsalLook == idx, sh.presets[(size_t) idx].isEmpty()); });
        MenuItem reh { "Use for the rehearsal lights", [this, idx, isIt = isIt] { processor.editShow ([&] (Show& sh) { sh.rehearsalLook = isIt ? -1 : idx; }); } };
        reh.on = isIt; reh.off = empty && ! isIt;
        reh.tip = isIt ? juce::String ("The rehearsal lights show this look: click for Hedron's own warm white again")
                       : juce::String ("Stage mode's rehearsal lights (W) show this look while the set is stopped, instead of a warm white everywhere");
        m.push_back (reh);
    }
    m.push_back ({});
    MenuItem clear { "Clear", [this, idx] { processor.editShow ([&] (Show& sh) { sh.clearLook (idx); }); }, "trash" };
    clear.off = locked; m.push_back (clear);
    u.menu (m, x, y, 0, 12);
}

//==============================================================================
// sheets

namespace
{
    // the look's fade in milliseconds as a slider: 0 to 10 s, 1.5 s in the middle (as the classic one)
    const float fadeSkew = std::log (0.5f) / std::log (1500.0f / 10000.0f);
    float fadeToPos (float ms) { return std::pow (juce::jlimit (0.0f, 1.0f, ms / 10000.0f), fadeSkew); }
    float posToFade (float p) { return p <= 0.0f ? 0.0f : (float) juce::roundToInt (10000.0f * std::exp (std::log (p) / fadeSkew) / 10.0f) * 10.0f; }

    /** A look: its name, its fade, the clipboard, whether it follows the rig. */
    struct LookSheet final : Sheet
    {
        ShowPage& page; Frontend& front; int idx;
        LookSheet (ShowPage& p, Frontend& f, int i) : page (p), front (f), idx (i) { width = 420; height = 258; }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            auto& processor = front.processor;
            struct Info { juce::String name, rigText, rigTip; float ms = 0.0f, beats = 0.0f; bool empty = true, keep = false, mine = false; int tone = 0; };
            const int a = idx;
            const auto in = processor.readShow ([a] (const Show& sh)
            {
                Info i;
                const auto& p = sh.presets[(size_t) a];
                i.name = p.name; i.ms = p.fadeMs; i.beats = p.fadeBeats; i.empty = p.isEmpty();
                if (i.empty) return i;
                if (! isUserPreset (a))
                {
                    const bool follows = std::any_of (sh.lookSpecs.begin(), sh.lookSpecs.end(), [a] (const LookSpec& l) { return l.index == a; });
                    i.rigText = follows ? "Factory look: follows the rig" : "Factory look: stays as it is";
                    i.rigTip = follows ? "Hedron builds this look for the lights you have, and again when they change" : "This factory look was changed by hand: it stays exactly as it is and no longer follows the rig";
                    return i;
                }
                const auto* h = sh.handLook (a);
                if (h == nullptr) return i;
                i.mine = true; i.keep = h->keep;
                const bool here = h->rig == sh.rigName();
                if (! here && (h->keep || ! h->follows))
                {
                    const bool dark = h->spec.ops.empty() || ! lightsSomething (sh, p);
                    i.rigText = "Made for " + h->rig + (dark ? ": dark on this rig" : ": Hedron's own version here");
                    i.rigTip = "Made on the rig \"" + h->rig + "\" and stays as made there. " + (dark ? "Hedron found nothing in it for these lights, so it stays dark here" : "Here Hedron plays its own version of it");
                    i.tone = 2;
                }
                else if (h->keep) { i.rigText = "Made for this rig: kept exactly as made"; i.rigTip = "Hedron never builds this look again on this rig"; }
                else if (h->follows) { i.rigText = "Follows the rig"; i.rigTip = "Hedron read what this look does and builds it for any rig; on this rig it stays exactly as you made it"; i.tone = 1; }
                else { i.rigText = "Made for this rig: " + h->reason; i.rigTip = "Hedron couldn't read this look so that it comes out the same, so it stays as you made it for these lights"; i.tone = 2; }
                return i;
            });
            title = "Look " + presetLabel (idx) + (in.name.isNotEmpty() ? ": " + in.name : juce::String());
            const bool locked = page.isLocked (idx);
            const int L = 60, fx = x + 6 + L, fw = w - 12 - L;
            int ry = y + 3;
            u.tx (x + 6, ry + 3, "Name", c.dim);
            {
                FieldOpts o; o.hint = "Look name"; o.off = locked; o.tip = locked ? "A locked factory look: copy it to My looks to change it" : "The look's name (Return keeps it)";
                o.commit = [&processor, a] (const juce::String& t) { processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a].name = t; }); };
                u.field ("lookname", fx, ry, fw, in.name, o);
            }
            ry += 24;
            u.tx (x + 6, ry + 3, "Fade in", c.dim);
            {
                juce::StringArray modes { "Time (ms)" };
                int mode = 0;
                for (size_t i = 0; i < fadeNotes().size(); ++i)
                {
                    modes.add (fadeNotes()[i].name);
                    if (in.beats > 0.0f && std::abs (fadeNotes()[i].beats - in.beats) < 1e-3f) mode = (int) i + 1;
                }
                const int cw = juce::jmin (150, fw / 2);
                u.choice ("lookfademode", fx, ry, cw, modes, mode, [&processor, a] (int i)
                {
                    const float beats = i <= 0 ? 0.0f : fadeNotes()[(size_t) (i - 1)].beats;
                    processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a].fadeBeats = beats; });
                }, "Fade in milliseconds, or a note value that follows the tempo", locked);
                SliderOpts so; so.def = 0.0f; so.off = locked || mode > 0; so.tip = "How long the look fades in: drag, Shift for fine, double-click for none";
                const int sx = fx + cw + 12, slw = fw - cw - 12 - 48;
                u.slider ("lookfade", sx, ry + 3, slw, fadeToPos (in.ms), [&processor, a] (float v)
                {
                    const float ms = posToFade (v);
                    processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a].fadeMs = ms; });
                }, so);
                u.txr (x + w - 6, ry + 3, mode > 0 ? juce::String() : juce::String (juce::roundToInt (in.ms)) + " ms", mode > 0 ? c.line : c.num);
            }
            ry += 27;
            u.s.dots (x + 6, ry - 3, w - 12, 1, c.line);
            ry += 3;
            u.tx (x + 6, ry + 3, "Clipboard", c.dim);
            {
                int bx = fx;
                BtnOpts cp; cp.icon = "copy"; cp.tip = "Copy this look, to paste it onto another";
                cp.act = [this, &processor, a] { page.clipboard = std::make_unique<Preset> (processor.readShow ([a] (const Show& sh) { return sh.presets[(size_t) a]; })); };
                bx += u.btn ("lookcopy", bx, ry, "Copy", cp) + 3;
                if (page.clipboard != nullptr && ! locked)
                {
                    BtnOpts ps; ps.icon = "paste"; ps.tip = "Put the copied look here, over this one";
                    ps.act = [this, &processor, a] { if (page.clipboard != nullptr) { const auto p = *page.clipboard; processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a] = p; }); } };
                    u.btn ("lookpaste", bx, ry, "Paste", ps);
                }
                if (! locked && ! in.empty)
                {
                    BtnOpts cl; cl.icon = "trash"; cl.text = c.bad; cl.tip = "Empty this look's slot";
                    cl.act = [&processor, a] { processor.editShow ([&] (Show& sh) { sh.clearLook (a); }); };
                    u.btn ("lookclear", x + w - 6 - Ui::btnW ("Clear"), ry, "Clear", cl);
                }
            }
            ry += 27;
            if (in.rigText.isNotEmpty())
            {
                u.tx (x + 6, ry, Ui::fit (in.rigText, (w - 12) / 6), in.tone == 1 ? c.ok : in.tone == 2 ? c.hot : c.dim);
                u.region ("lookrig", x + 6, ry, w - 12, 12).tip = in.rigTip;
                ry += 18;
            }
            if (in.mine)
            {
                BtnOpts k; k.on = in.keep; k.tip = "This look stays exactly as you made it on this rig: Hedron never builds it again here";
                k.act = [&processor, a, on = ! in.keep] { processor.editShow ([a, on] (Show& sh) { sh.setKeepAsMade (a, on); }); };
                u.btn ("keepasmade", x + 6, ry, "Keep exactly as made", k);
                ry += 24;
            }
            if (! isUserPreset (idx))
            {
                ry += u.wrap (x + 6, ry, w - 12 - Ui::btnW ("Copy") - 6, locked ? "A factory look (locked): copy it to My looks to change it there." : "A factory look: a copy in My looks is yours to change.", locked ? c.hot : c.dim);
                BtnOpts m; m.icon = "copy"; m.tip = "Copy this look into the first empty slot of My looks and put it on, ready to change";
                m.act = [this] { const int t = page.copyToMyLooks (idx); if (t >= 0) idx = t; };
                u.btn ("lookmine", x + w - 6 - Ui::btnW ("Copy"), ry - 15, "Copy", m);
                ry += 9;
                BtnOpts un; un.on = page.factoryUnlocked; un.tip = "Lets you change the factory looks. One you change stays exactly as you made it and no longer follows your rig";
                un.act = [this] { page.factoryUnlocked = ! page.factoryUnlocked; };
                u.btn ("unlockfactory", x + 6, ry, "Edit factory looks", un);
            }
        }
    };

    /** A flash pad: its name, its fades, which channels it takes, latch, bump. */
    struct PadSheet final : Sheet
    {
        ShowPage& page; Frontend& front; int pad;
        PadSheet (ShowPage& p, Frontend& f, int i) : page (p), front (f), pad (i) { width = 420; height = 216; title = "Flash pad " + juce::String (i + 1); }

        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            auto& processor = front.processor;
            const int i = pad;
            struct Info { juce::String name, look; Flash f; };
            const auto in = processor.readShow ([i] (const Show& sh)
            {
                Info r; r.f = sh.flashes[(size_t) i];
                r.name = r.f.name;
                if (juce::isPositiveAndBelow (r.f.preset, (int) sh.presets.size())) r.look = sh.presets[(size_t) r.f.preset].name.isNotEmpty() ? sh.presets[(size_t) r.f.preset].name : "Look " + presetLabel (r.f.preset);
                return r;
            });
            auto edit = [&processor, i] (std::function<void (Flash&)> fn) { processor.editShow ([&] (Show& sh) { fn (sh.flashes[(size_t) i]); }); };
            const int L = 60, fx = x + 6 + L, fw = w - 12 - L;
            int ry = y + 3;
            u.tx (x + 6, ry + 3, "Name", c.dim);
            {
                FieldOpts o; o.hint = in.look; o.tip = "The pad's name; empty: the look's name";
                o.commit = [edit] (const juce::String& t) { const auto n = t.trim(); edit ([n] (Flash& f) { f.name = n; }); };
                u.field ("padname", fx, ry, fw, in.name, o);
            }
            ry += 21;
            u.tx (x + 6, ry + 3, "Look", c.dim);
            u.tx (fx + 3, ry + 3, Ui::fit (in.look + (in.f.preset >= 0 ? " (" + presetLabel (in.f.preset) + ")" : juce::String()), fw / 6), c.ink);
            ry += 21;
            static const float fades[] = { 0.0f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f };
            auto fadeItems = [] (const char* off)
            {
                juce::StringArray s;
                for (float f : fades) s.add (f <= 0.0f ? juce::String (off) : juce::String (f) + (juce::approximatelyEqual (f, 1.0f) ? " beat" : " beats"));
                return s;
            };
            auto fadeIndex = [] (float v) { for (int k = 0; k < 7; ++k) if (std::abs (fades[k] - v) < 0.001f) return k; return -1; };
            const int half = (fw - 6) / 2;
            u.tx (x + 6, ry + 3, "Fade in", c.dim);
            u.choice ("padfadein", fx, ry, half, fadeItems ("Off (cut in)"), fadeIndex (in.f.attackBeats), [edit] (int k) { const float f = fades[k]; edit ([f] (Flash& fl) { fl.attackBeats = f; }); },
                      "Pressed, it fades in over this long instead of cutting in");
            ry += 21;
            u.tx (x + 6, ry + 3, "Fade out", c.dim);
            u.choice ("padfadeout", fx, ry, half, fadeItems ("Off (cut)"), fadeIndex (in.f.releaseBeats), [edit] (int k) { const float f = fades[k]; edit ([f] (Flash& fl) { fl.releaseBeats = f; }); },
                      "After you let go it fades out over this long instead of cutting off");
            ry += 21;
            u.tx (x + 6, ry + 3, "Takes", c.dim);
            {
                const juce::StringArray takes { "Everything", "Only where moving heads point (pan/tilt)", "Colour, brightness and gobo, not where they point", "Only gobo and prism" };
                static const FlashPart kinds[] = { FlashPart::All, FlashPart::Position, FlashPart::Look, FlashPart::Beam };
                int cur = 0; for (int k = 0; k < 4; ++k) if (kinds[k] == in.f.part) cur = k;
                u.choice ("padtakes", fx, ry, fw, takes, cur, [edit] (int k) { const auto p = kinds[k]; edit ([p] (Flash& f) { f.part = p; }); },
                          "Which channels of its lights the pad takes, so pads can be layered: a position pad under a colour pad under a gobo pad");
            }
            ry += 27;
            int bx = x + 6;
            BtnOpts la; la.on = in.f.latch; la.tip = "Press: on, press again: off (instead of only while held)";
            la.act = [&processor, edit, i] { processor.getEngine().setFlash (i, false); edit ([] (Flash& f) { f.latch = ! f.latch; }); };
            bx += u.btn ("padlatch", bx, ry, "Latch", la) + 6;
            BtnOpts bu; bu.on = in.f.bump; bu.tip = "Only the brightness goes up: the lights keep the colours of the look that is on";
            bu.act = [edit] { edit ([] (Flash& f) { f.bump = ! f.bump; }); };
            bx += u.btn ("padbump", bx, ry, "Bump", bu) + 6;
            BtnOpts dn; dn.on = in.f.toDownbeat; dn.tip = "On the Timeline a hit lasts until the 1 of the next bar";
            dn.act = [edit] { edit ([] (Flash& f) { f.toDownbeat = ! f.toDownbeat; }); };
            u.btn ("paddownbeat", bx, ry, "To the downbeat", dn);
        }
    };

    /** A song's own colors: three colors, typed or picked with hue, saturation and brightness. Closing keeps them. */
    struct PaletteSheet final : Sheet
    {
        Frontend& front; int song;
        SongPalette pal;
        int editing = 0;
        float hue = 0.0f, sat = 1.0f, val = 1.0f;
        bool changed = false;

        PaletteSheet (Frontend& f, int s) : front (f), song (s)
        {
            title = "Song colours: your own";
            width = 380; height = 222;
            const auto now = f.processor.readShow ([s] (const Show& sh) { return juce::isPositiveAndBelow (s, (int) sh.songs.size()) ? sh.songs[(size_t) s].palette : SongPalette {}; });
            pal = now.isSet() ? now : palettePresets().front();
            pal.name = "Own palette";
            pick (0);
        }
        juce::String& ref (int i) { return i == 0 ? pal.main : i == 1 ? pal.accent : pal.neutral; }
        static juce::Colour asColour (const juce::String& s)
        {
            std::array<int, 4> v {};
            if (! lookColourRgbw (s, v)) return juce::Colours::white;
            return juce::Colour ((juce::uint8) v[0], (juce::uint8) v[1], (juce::uint8) v[2]);
        }
        void pick (int i)
        {
            editing = i;
            const auto col = asColour (ref (i));
            hue = col.getHue(); sat = col.getSaturation(); val = col.getBrightness();
        }
        void setFromSliders()
        {
            const auto col = juce::Colour::fromHSV (hue, sat, val, 1.0f);
            const auto hex = hexLookColour (col.getRed(), col.getGreen(), col.getBlue());
            if (ref (editing) != hex) { ref (editing) = hex; changed = true; }
        }
        void draw (Ui& u, int x, int y, int w, int) override
        {
            const auto& c = u.c;
            static const char* const names[] = { "Main", "Accent", "Neutral" };
            int ry = y + 3;
            for (int i = 0; i < 3; ++i)
            {
                BtnOpts o; o.on = i == editing; o.w = 84; o.act = [this, i] { pick (i); }; o.tip = juce::String ("Change the ") + names[i] + " colour with the sliders below";
                u.btn (id ("palpick", i), x + 6, ry, names[i], o);
                u.s.block (x + 96, ry, 42, 18, lookColourPx (c, ref (i)), 1);
                FieldOpts f; f.hint = "#RRGGBB"; f.maxChars = 9; f.tip = juce::String ("The ") + names[i] + " colour as #RRGGBB (Return keeps it)";
                f.commit = [this, i] (const juce::String& typed)
                {
                    auto t = typed.trim();
                    if (! t.startsWithChar ('#')) t = "#" + t;
                    std::array<int, 4> v {};
                    if (t.length() != 7 || ! lookColourRgbw (t, v)) return;
                    const auto hex = hexLookColour (v[0], v[1], v[2]);
                    if (ref (i) != hex) { ref (i) = hex; changed = true; }
                    if (i == editing) pick (i);
                };
                u.field (id ("palhex", i), x + 144, ry, 72, ref (i).toUpperCase(), f);
                ry += 21;
            }
            ry += 6;
            auto slider = [&] (const char* sid, const char* label, float v, std::function<void (float)> set, const char* tip)
            {
                u.tx (x + 6, ry, label, c.dim);
                SliderOpts o; o.def = v; o.tip = tip;
                u.slider (sid, x + 84, ry, w - 84 - 12, v, [this, set] (float nv) { set (nv); setFromSliders(); }, o);
                ry += 18;
            };
            slider ("palhue", "Hue", hue, [this] (float v) { hue = v; }, "Which colour: drag around the colours");
            slider ("palsat", "Saturation", sat, [this] (float v) { sat = v; }, "How deep the colour is: left white, right the pure colour");
            slider ("palbright", "Brightness", val, [this] (float v) { val = v; }, "How bright the colour is");
            BtnOpts d; d.icon = "check"; d.tip = "Keep these colours for the song"; d.act = [this] { front.closeSheet(); };
            u.btn ("paldone", x + w - 6 - Ui::btnW ("Done"), ry + 3, "Done", d);
        }
        void closed() override
        {
            if (changed) front.host.setShowSongColours (song, pal);
        }
    };
}

std::unique_ptr<Sheet> makeLookSheet (ShowPage& p, Frontend& f, int preset) { return std::make_unique<LookSheet> (p, f, preset); }
std::unique_ptr<Sheet> makePadSheet (ShowPage& p, Frontend& f, int pad) { return std::make_unique<PadSheet> (p, f, pad); }
std::unique_ptr<Sheet> makePaletteSheet (Frontend& f, int song) { return std::make_unique<PaletteSheet> (f, song); }

}
