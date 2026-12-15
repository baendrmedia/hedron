#include "TubePages.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "Mixer.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    juce::String placeLine (AppSession& s) { return s.placeChosen() ? s.layout().name : juce::String ("no place picked yet"); }

    /** The place's mixer is this desk from now on (the same desk again keeps its in-ear choice). */
    void pick (AppSession& session, const PlaceMixer& d)
    {
        auto m = d;
        const auto was = session.placeMixer();
        if (was.ip == d.ip && was.port == d.port) m.notInEars = was.notInEars;
        session.setPlaceMixer (m);
    }

    /** Mixer settings for the place in use: its mixer, which of its buses are in-ear mixes, forgetting it. */
    struct MixerSettingsSheet final : Sheet
    {
        Frontend& front;
        AppSession& session;
        explicit MixerSettingsSheet (Frontend& f) : front (f), session ((*f.app))
        {
            title = "Mixer settings";
            width = 504;
            const int buses = session.placeMixer().isSet() ? deskBuses (deskKindOf (session.placeMixer().model)) : 0;
            height = 18 + 36 + 6 + 36 + 9 + ((buses + 1) / 2) * 21 + 12 + 18 + 12;
        }

        void draw (Ui& u, int x, int y, int w, int h) override
        {
            const auto& c = u.c;
            const auto m = session.placeMixer();
            const auto placeName = session.placeChosen() ? session.layout().name : juce::String ("this place");
            int ty = y + 3;
            ty += u.wrap (x + 6, ty, w - 12, m.isSet() ? "The mixer for " + placeName + ": " + m.name + " (" + m.model + ") at " + MixerLink::addressOf (m) + "."
                                                        : "No mixer for " + placeName + ". Find one on the Mixer page.", c.ink) + 6;
            if (! m.isSet()) return;
            ty += u.wrap (x + 6, ty, w - 12, "In-ear mixes: the buses that get a button on the Mixer page and in Stage mode's Mixes. Untick the ones that aren't in-ears (a wedge, an FX send).", c.dim) + 9;
            const int buses = deskBuses (deskKindOf (m.model)), rows = (buses + 1) / 2, cw = (w - 18) / 2;
            for (int b = 1; b <= buses; ++b)
            {
                const bool on = std::find (m.notInEars.begin(), m.notInEars.end(), b) == m.notInEars.end();
                const int col = (b - 1) / rows, row = (b - 1) % rows;
                BtnOpts o; o.on = on; o.w = cw;
                o.tip = "Bus " + juce::String (b) + (on ? ": an in-ear mix (click: it isn't)" : ": not an in-ear mix (click: it is)");
                o.act = [this, b]
                {
                    auto now = session.placeMixer();
                    auto& off = now.notInEars;
                    const bool wasOff = std::find (off.begin(), off.end(), b) != off.end();
                    off.erase (std::remove (off.begin(), off.end(), b), off.end());
                    if (! wasOff) off.push_back (b);
                    std::sort (off.begin(), off.end());
                    session.setPlaceMixer (now);
                };
                u.btn (id ("inear", b), x + 6 + col * (cw + 6), ty + row * 21, Ui::fit (session.mixer.busName (b), (cw - 27) / 6), o);
            }
            BtnOpts f; f.icon = "trash"; f.text = c.bad; f.tip = "This place has no mixer from now on (the mixer itself isn't changed)";
            f.act = [this] { session.setPlaceMixer ({}); front.closeSheet(); };
            u.btn ("forgetmixer", x + 6, y + h - 18, "Forget", f);
        }
    };
}

/** The Mixer page (the classic one is MixerPage): the place's mixer, an X32 or an X18 / XR18 on the network, as a desk.
    On top the mixer (a choice of the desks found, Find, its state and address, the place, Set up), the mixes (MAIN,
    then the in-ear buses by the desk's names) and the channels' pages; sixteen faders and the mix's own volume. In an
    in-ear mix the faders are the channels' sends to that bus, in MAIN the channels' faders. A fader is dragged (Shift:
    finer), turned with the wheel (1 dB a notch), double-clicked (0 dB) or moved with - / + (1 dB). Every change goes to
    the desk at once and the desk's own moves show at once. Without a mixer that answers the page says so and offers
    Find, the desks that answered and an address to type. Nothing of it is in the set. */
class MixerPage final : public Page
{
public:
    explicit MixerPage (Frontend& f) : Page (f) {}
    sl::app::AppSession& session { *app };   // (the app's page: there is a session)

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        auto& s = u.s; const auto& c = u.c;
        auto& m = session.mixer;
        const auto st = m.state();
        const bool up = st == MixerLink::State::Connected;
        const auto pm = session.placeMixer();
        watchAddress();

        // the strip on top: the mixer, Find, its state, the place, Set up
        const int ay = y - 9;
        int bx = x;
        {
            juce::StringArray items;
            desks.clear();
            int current = 0;
            items.add (pm.isSet() ? pm.name + "  (" + MixerLink::addressOf (pm) + ")" : juce::String ("No mixer"));
            desks.push_back (pm);
            for (const auto& d : m.found())
            {
                if (d.ip == pm.ip && d.port == pm.port) continue;
                items.add (d.name + "  (" + MixerLink::addressOf (d) + ")");
                desks.push_back (d);
            }
            if (pm.isSet()) { items.add ("No mixer here"); desks.push_back ({}); }
            const int cw = juce::jlimit (150, 264, w / 4);
            bx += u.choice ("mixer", bx, ay, cw, items, current, [this] (int i)
            {
                if (! juce::isPositiveAndBelow (i, (int) desks.size()) || i == 0) return;
                if (! desks[(size_t) i].isSet()) session.setPlaceMixer ({});
                else pick (session, desks[(size_t) i]);
            }, "The mixer of the place in use (each place remembers its own)") + 6;
            BtnOpts o; o.icon = "search"; o.act = [this] { session.mixer.find(); }; o.tip = "Ask the network which X32 and X-Air mixers are there";
            bx += u.btn ("mixfind", bx, ay, "Find", o) + 12;
        }
        int r = x + w;
        {
            BtnOpts o; o.icon = "gear"; o.tip = pm.isSet() ? juce::String ("This place's mixer, and which of its buses are in-ear mixes") : juce::String ("No mixer for this place yet: Find one first");
            if (pm.isSet()) o.act = [this] { front.open (std::make_unique<MixerSettingsSheet> (front)); };
            else o.text = c.line;
            r -= Ui::btnW ("Set up"); u.btn ("mixsetup", r, ay, "Set up", o); r -= 12;
        }
        {
            const auto addr = pm.isSet() ? MixerLink::addressOf (pm) : juce::String();
            const auto state = up ? "connected  " + addr : st == MixerLink::State::Looking ? "looking for it  " + addr
                             : st == MixerLink::State::Lost ? "not answering  " + addr : juce::String ("no mixer here");
            // the dot: a filled square connected, a warning sign not answering, a hollow one looking or none
            if (up) s.fill (bx, ay + 6, 6, 6, c.ok);
            else if (st == MixerLink::State::Lost) u.icon ("warn", bx - 1, ay + 4, c.bad);
            else s.frame (bx, ay + 6, 6, 6, c.dim);
            const int room = (r - bx - 12) / 6;
            const auto place = "place: " + placeLine (session);
            const bool both = room >= state.length() + 3 + place.length();
            u.tx (bx + 12, ay + 3, Ui::fit (state, room), st == MixerLink::State::Lost ? c.bad : up ? c.ink : c.dim);
            if (both) u.txr (r, ay + 3, place, c.dim);
            auto& reg = u.region ("mixstate", bx - 3, ay, juce::jmin (r - bx + 3, 12 + textWidth (state) + 3), 18);
            reg.tip = "The mixer's state and its address; " + place;
        }

        if (! up) { notice (u, x, y + 15, w, h - 15); return; }

        // the mixes, and the channels' pages on the right
        std::vector<int> mixes { 0 };
        for (int b : session.inEarMixes()) if (b > 0 && b <= m.numBuses()) mixes.push_back (b);
        if (std::find (mixes.begin(), mixes.end(), mix) == mixes.end()) mix = 0;
        const bool x32 = m.kind() == DeskKind::X32;
        const juce::StringArray pageNames = x32 ? juce::StringArray { "Ch 1-16", "17-32", "Aux / FX" } : juce::StringArray { "Ch 1-16", "Aux / FX" };
        page = juce::jlimit (0, pageNames.size() - 1, page);
        const int by = y + 15;
        r = x + w;
        for (int i = pageNames.size() - 1; i >= 0; --i)
        {
            BtnOpts o; o.on = page == i; o.act = [this, i] { page = i; };
            o.tip = i == pageNames.size() - 1 ? juce::String (x32 ? "The aux inputs 1-8 and the FX returns 1-8" : "The aux return (USB / line) and the FX returns 1-4")
                                              : "Channels " + pageNames[i].fromLastOccurrenceOf (" ", false, false);
            r -= Ui::btnW (pageNames[i]); u.btn (id ("mixpage", i), r, by, pageNames[i], o); r -= 3;
        }
        r -= 9;
        int total = 0; for (int mi : mixes) total += Ui::btnW (m.mixName (mi)) + 3;
        const bool more = total - 3 > r - x;
        if (more) r -= 18 + 3 + 18 + 6;
        const int count = (int) mixes.size();
        mixOff = more ? juce::jlimit (0, count - 1, mixOff) : 0;
        bx = x;
        int shown = 0;
        for (int k = mixOff; k < count; ++k)
        {
            const int mi = mixes[(size_t) k], bw = Ui::btnW (m.mixName (mi));
            if (bx + bw > r && shown > 0) break;
            BtnOpts o; o.on = mix == mi; o.act = [this, mi] { mix = mi; };
            o.tip = mi == 0 ? juce::String ("The main mix: the channels' faders and the main volume") : "The in-ear mix on bus " + juce::String (mi) + ": the channels' sends to it, and its own volume";
            bx += u.btn (id ("mix", mi), bx, by, m.mixName (mi), o) + 3; ++shown;
        }
        if (more)
        {
            BtnOpts a; a.icon = "left"; a.act = [this] { mixOff = juce::jmax (0, mixOff - 1); }; a.tip = "Show the mixes before these";
            BtnOpts b; b.icon = "right"; b.act = [this, count, shown] { if (mixOff + shown < count) ++mixOff; }; b.tip = "Show the mixes after these";
            u.btn ("mixesprev", r + 6, by, {}, a); u.btn ("mixesnext", r + 6 + 21, by, {}, b);
        }

        // what the faders are
        const int py = y + 45, ph = h - 45;
        const auto busName = m.busName (juce::jmax (1, mix));
        const auto owner = busOwner (busName);
        const juce::String head = mix == 0 ? juce::String ("Main mix: ") : "Sends to " + busName + ": ";
        const juce::String said = mix == 0 ? juce::String ("the PA") : owner.isNotEmpty() ? "what " + owner + " hears in the in-ears" : juce::String ("what goes into this mix");
        const juce::String hint = "These faders and the desk's move together.";
        auto p = u.pane (x, py, w, ph, head, said, {}, w >= textWidth (head) + textWidth (said) + textWidth (hint) + 60 ? hint : juce::String());

        // sixteen strips, then the mix's own volume
        const int sw = juce::jmax (30, (int) ((float) p.w / 17.5f / 6.0f) * 6), mw = p.w - 16 * sw;
        const int steps = MixerLink::stepsOf (mix);
        for (int k = 0; k < 16; ++k)
        {
            const int strip = page * 16 + k;
            if (strip >= m.numStrips()) break;
            const int colour = m.stripColour (strip);
            const auto name = m.stripName (strip);
            stripAt (u, p, p.x + k * sw, sw, id ("", strip), name, juce::String (strip + 1), colour > 0 ? c.real (deskColour (colour)) : c.line,
                     m.level (mix, strip), m.muted (mix, strip), steps, false,
                     [this, strip] (float v) { session.mixer.setLevel (mix, strip, v); },
                     [this, strip] { session.mixer.setMuted (mix, strip, ! session.mixer.muted (mix, strip)); });
            s.dots (p.x + k * sw + sw - 1, p.y, 1, p.h, c.faint);
        }
        s.vline (p.x + 16 * sw, p.y, p.h, c.line);
        const auto volName = mix == 0 ? juce::String ("MAIN") : owner.isNotEmpty() ? owner : busName;
        stripAt (u, p, p.x + 16 * sw + 3, mw - 3, "vol", volName, Ui::fit ("Its volume", (mw - 9) / 6), c.hi, m.mixVolume (mix), m.mixMuted (mix), deskLaw::faderSteps, true,
                 [this] (float v) { session.mixer.setMixVolume (mix, v); },
                 [this] { session.mixer.setMixMuted (mix, ! session.mixer.mixMuted (mix)); });
    }

private:
    /** One channel (or the mix's own volume): number, color, name, the fader, the dB, mute, - and +. */
    void stripAt (Ui& u, const Box& p, int sx, int cw, const std::string& key, const juce::String& name, const juce::String& num, Px band,
                  float level, bool muted, int steps, bool own, std::function<void (float)> set, std::function<void()> mute)
    {
        auto& s = u.s; const auto& c = u.c;
        const int mid = sx + cw / 2, n = (cw - 6) / 6;
        u.txc (sx, cw, p.y, num, c.dim);
        s.fill (sx + 3, p.y + 13, cw - 6, 2, band);
        u.txc (sx, cw, p.y + 18, Ui::fit (name, n), muted ? c.dim : own ? c.hi : c.ink);
        const bool sideBySide = cw - 6 >= 39;
        const int under = 15 + 21 + (sideBySide ? 21 : 42);
        const int fy = p.y + 36, fh = p.h - 36 - under;
        if (fh < 24) return;
        deskFader (u, "fd" + key, mid - 9, fy, 18, fh, level, muted, steps, set, name + ": drag (Shift: finer), wheel 1 dB a notch, double-click for 0 dB");
        auto db = deskLaw::dbText (level);
        if (cw < 42) db = db.upToFirstOccurrenceOf (".", false, false);
        u.txc (sx, cw, fy + fh + 3, db, muted ? c.dim : c.num);
        const int bw = juce::jmin (cw - 6, 54); const bool small = bw < 54;
        BtnOpts mo; mo.icon = "mute"; mo.w = small ? 18 : bw; mo.on = muted; mo.fill = c.badsel; mo.fillHi = c.badhi; mo.onText = c.white;
        mo.tip = (muted ? "Unmute " : "Mute ") + name; mo.act = mute;
        u.btn ("mute" + key, mid - (small ? 9 : bw / 2), fy + fh + 18, small ? juce::String() : juce::String ("Mute"), mo);
        BtnOpts dn; dn.icon = "minus"; dn.act = [set, level, steps] { set (deskLaw::step (level, -1, steps)); }; dn.tip = name + ": 1 dB down";
        BtnOpts upo; upo.icon = "plus"; upo.act = [set, level, steps] { set (deskLaw::step (level, +1, steps)); }; upo.tip = name + ": 1 dB up";
        if (sideBySide) { u.btn ("dn" + key, mid - 20, fy + fh + 39, {}, dn); u.btn ("up" + key, mid + 2, fy + fh + 39, {}, upo); }
        else { u.btn ("up" + key, mid - 9, fy + fh + 39, {}, upo); u.btn ("dn" + key, mid - 9, fy + fh + 60, {}, dn); }
    }

    /** A desk's fader: the float the desk has (0..1), moved linearly like the desk's own and kept to its steps. Dragged
        (Shift: ten times finer), the wheel 1 dB a notch, a double-click 0 dB. */
    void deskFader (Ui& u, const std::string& fid, int x, int y, int w, int h, float value, bool muted, int steps, std::function<void (float)> set, const juce::String& tip)
    {
        auto& s = u.s; const auto& c = u.c;
        const float v = juce::jlimit (0.0f, 1.0f, value);
        const bool over = u.hot (fid);
        const int cx = x + w / 2 - 1, travel = h - 8;
        auto yOf = [&] (float f) { return y + h - 4 - juce::roundToInt (f * (float) travel); };
        // the scale: +10, 0 (longer, brighter), -10 ... -60 dB
        for (float db : { 10.0f, 0.0f, -10.0f, -20.0f, -30.0f, -40.0f, -60.0f })
        {
            const bool zero = juce::exactlyEqual (db, 0.0f);
            s.fill (zero ? cx - 6 : cx - 5, yOf (deskLaw::fromDb (db)), zero ? 4 : 3, 1, zero ? c.dim : c.line);
        }
        const int hy = yOf (v);
        s.dots (cx, y, 2, h, c.line); s.fill (cx, hy, 2, y + h - hy, muted ? c.dim : c.acc);
        s.block (cx - 6, hy - 4, 14, 8, over ? c.hi : muted ? c.dim : c.acc, 1); s.fill (cx - 3, hy - 1, 8, 2, c.bg);
        auto& r = u.region (fid, x, y, w, h);
        r.tip = tip; r.cursor = Region::ns; r.value = v; r.on = muted;
        r.down = [this, v] (const Pointer& m, const juce::ModifierKeys& mods) { dragV0 = dragNow = v; dragY0 = m.y; dragFine = mods.isShiftDown(); };
        r.drag = [this, travel, steps, set] (const Pointer& m, const juce::ModifierKeys& mods)
        {
            // Shift pressed or let go mid-drag: on from here, no jump
            if (mods.isShiftDown() != dragFine) { dragFine = mods.isShiftDown(); dragV0 = dragNow; dragY0 = m.y; }
            dragNow = deskLaw::quantize (juce::jlimit (0.0f, 1.0f, dragV0 + (float) (dragY0 - m.y) / (float) juce::jmax (8, travel) * (dragFine ? 0.1f : 1.0f)), steps);
            set (dragNow);
        };
        r.dbl = [set, steps] { set (deskLaw::quantize (deskLaw::zeroDb, steps)); };
        r.wheel = [set, v, steps] (float dy, const juce::ModifierKeys&) { set (deskLaw::step (v, dy > 0 ? 1 : -1, steps)); };
    }

    /** Without a mixer that answers: what to do. */
    void notice (Ui& u, int x, int y, int w, int h)
    {
        const auto& c = u.c;
        auto& m = session.mixer;
        const auto pm = session.placeMixer();
        const auto st = m.state();
        const int pw = juce::jmin (w, 630);
        const int foundN = juce::jmin (6, (int) m.found().size());
        const int want = 18 + 6 + 60 + 9 + 18 + 9 + foundN * 21 + 12 + 18 + 12;
        const int ph = juce::jmin (h - 12, want), px = x + (w - pw) / 2, py = y + 21;
        const juce::String title = ! pm.isSet() ? juce::String ("No mixer for this place yet") : st == MixerLink::State::Lost ? pm.name + " isn't answering" : "Looking for " + pm.name + "...";
        auto p = u.pane (px, py, pw, ph, {}, title);
        int ty = p.y;
        ty += u.wrap (p.x, ty, p.w, "Hedron talks to a Behringer X32 or an X18 / XR18 over the network, like Mixing Station: the in-ear mixes and the main mix. "
                                    "Put this computer on the mixer's network (a cable to the X32's Ethernet port, or the XR18's Wi-Fi), then Find. Each place "
                                    "remembers its mixer. Changes go to the desk at once; nothing of it is saved in the set.", c.dim) + 9;
        {
            BtnOpts o; o.icon = "search"; o.act = [this] { session.mixer.find(); }; o.tip = "Ask the network which X32 and X-Air mixers are there";
            const int bw = u.btn ("findmixers", p.x, ty, "Find", o);
            juce::String found;
            if (msNow() - badAddressAt < 4000.0) found = "That isn't an address: four numbers, like 192.168.1.20.";
            else if (m.finding()) found = "Looking on the network...";
            else if (! m.found().empty()) found = "Found " + juce::String ((int) m.found().size()) + (m.found().size() == 1 ? " mixer:" : " mixers:");
            else if (pm.isSet()) found = "Is this computer on its network? Hedron connects when it answers.";
            else found = "Nothing found yet.";
            u.tx (p.x + bw + 12, ty + 3, Ui::fit (found, (p.w - bw - 12) / 6), msNow() - badAddressAt < 4000.0 ? c.bad : c.ink);
            u.region ("findstate", p.x + bw + 9, ty, textWidth (found) + 6, 18).tip = found;
            ty += 27;
        }
        // the desks that answered Find (the newest six)
        const auto& all = m.found();
        for (int i = juce::jmax (0, (int) all.size() - 6), k = 0; i < (int) all.size(); ++i, ++k)
        {
            const auto d = all[(size_t) i];
            BtnOpts o; o.icon = "check"; o.act = [this, d] { pick (session, d); }; o.tip = "This place's mixer is " + d.name + " from now on";
            const int bw = u.btn (id ("use", k), p.x, ty, "Use", o);
            u.tx (p.x + bw + 9, ty + 3, Ui::fit (d.name + "  (" + d.model + ", " + MixerLink::addressOf (d) + ")", (p.w - bw - 9) / 6), c.hi);
            ty += 21;
        }
        ty += 6;
        // or its address, typed
        if (ty + 18 <= p.y + p.h)
        {
            const int lw = u.tx (p.x, ty + 3, "Or its address", c.info) + 9;
            const int fw = juce::jmin (180, p.w - lw - 9 - Ui::btnW ("Connect"));
            FieldOpts fo; fo.hint = "192.168.1.20"; fo.tip = "The mixer's address: four numbers (an X32 answers on 10023, an X-Air on 10024)";
            fo.commit = [this] (const juce::String& t) { address = t.trim(); connect(); };   // (Return connects, as Connect does)
            u.field ("mixaddress", p.x + lw, ty, fw, address, fo);
            BtnOpts o; o.icon = "link"; o.tip = "Ask that address and take the mixer that answers";
            o.act = [this] { connect(); };
            u.btn ("connect", p.x + lw + fw + 9, ty, "Connect", o);
        }
    }

    static double msNow() { return juce::Time::getMillisecondCounterHiRes(); }

    void connect()
    {
        const auto text = address.trim();
        if (text.isEmpty()) return;
        if (! MixerLink::isAddress (text)) { badAddressAt = msNow(); return; }
        session.mixer.ask (text);
        pendingAddress = text;   // (the answer picks it: watchAddress)
    }

    /** An address typed and Connect pressed: the desk that answers from there is this place's mixer. */
    void watchAddress()
    {
        if (pendingAddress.isEmpty()) return;
        auto& m = session.mixer;
        const auto ip = pendingAddress.upToFirstOccurrenceOf (":", false, false).trim();
        const int port = pendingAddress.contains (":") ? pendingAddress.fromFirstOccurrenceOf (":", false, false).getIntValue() : 0;
        for (const auto& d : m.found())
            if (d.ip == ip && (port == 0 || d.port == port || (d.port == 0 && port == deskPort (deskKindOf (d.model)))))
            {
                pendingAddress.clear();
                pick (session, d);
                return;
            }
        if (! m.finding()) pendingAddress.clear();
    }

    int mix = 0, page = 0, mixOff = 0;
    std::vector<PlaceMixer> desks;     // the choice's desks, as listed this frame
    float dragV0 = 0.0f, dragNow = 0.0f;
    int dragY0 = 0;
    bool dragFine = false;
    juce::String address, pendingAddress;
    double badAddressAt = -1.0e9;
};

std::unique_ptr<Page> makeMixerPage (Frontend& f) { return std::make_unique<MixerPage> (f); }

}
