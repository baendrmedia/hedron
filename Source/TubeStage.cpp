#include "TubePages.h"
#include "AppSession.h"
#include "AppRecord.h"
#include "PluginProcessor.h"
#include "Mixer.h"
#include "KeyText.h"

#include <map>

namespace sl::tube
{

using namespace sl::app;

namespace
{
    double msNow() { return juce::Time::getMillisecondCounterHiRes(); }

    bool mentionsHelix (const juce::String& s) { return s.containsIgnoreCase ("helix") || s.containsIgnoreCase ("hx "); }

    /** A place's brightness limit in words: "Rehearsal 35 %", "Club 70 %", "full" (another one: "60 %"). */
    juce::String limitName (float l)
    {
        if (l >= 0.999f) return "full";
        const int pc = juce::roundToInt (l * 100.0f);
        return pc == 35 ? "Rehearsal 35 %" : pc == 70 ? "Club 70 %" : juce::String (pc) + " %";
    }
}

/** Stage mode: the screen the set is played from, read from a step away in the dark.
    The song, its part, the time in it and what comes then, big; PLAY and STOP apart (STOP by the mouse needs a hold
    of a second, Space and the foot switch stop at once); the song and part jumps; HELIX AGAIN; REC; the work light
    and STOP + BLACKOUT; the songs to tap; the sample pads; a banner when there is no sound, and a dot per thing the
    show needs. The lock (L) makes the mouse do nothing (the keys and the foot switch still work). MIXES (when the
    place has a mixer, M) opens the in-ear mixes over it. The app's rules decide when it comes and goes (F12, Esc
    only while the set stands still): Frontend::setStageMode. */
class StagePage final : public Page
{
public:
    explicit StagePage (Frontend& f) : Page (f) {}

    /** How long STOP, STOP + BLACKOUT, the end of a take and the unlock have to be held (milliseconds). */
    static constexpr double holdMs = 1000.0;
    /** "Lock the mouse?" on the lock key: this long after PLAY, for this long. */
    static constexpr double lockOfferAfterMs = 10000.0, lockOfferForMs = 20000.0;

    void shown() override
    {
        // a Stage mode that comes up is a new one: unlocked, MIXES closed (and, opened on a set that plays, the
        // offer to lock the mouse at once)
        locked = false; mixesOn = false; lockOffer = false; row = 0;
        holds.clear();
        playingSince = host.isPlaying() ? msNow() - lockOfferAfterMs : 0.0;
        bannerAt = 0.0;
    }

    void draw (Ui& u, int, int, int W, int H) override
    {
        auto& s = u.s; const auto& c = u.c;
        host.keysChanged();   // a hold pad's key let go
        const double now = msNow();
        const bool playing = host.isPlaying();
        const auto view = host.stageView();
        if (now - bannerAt > 200.0 || bannerAt <= 0.0) { bannerAt = now; banner = bannerNow(); dots = dotsNow(); }
        {
            if (! playing) playingSince = 0.0;
            else if (playingSince <= 0.0) playingSince = now;
            const double since = playing ? now - playingSince : 0.0;
            lockOffer = playing && ! locked && since >= lockOfferAfterMs && since < lockOfferAfterMs + lockOfferForMs;
        }
        if (mixesOn && (app == nullptr || ! app->placeMixer().isSet())) mixesOn = false;

        // trouble (no sound, a device gone): a red frame round the whole screen, seen from the drum riser
        if (banner.kind == 1) s.thickFrame (0, 0, W, H, c.bad, 0, 3);

        topRow (u, W, view);
        s.hline (6, 35, W - 12, host.blackout() || banner.kind == 1 ? c.bad : c.line);
        int top = 42;
        const int statusY = H - 21, bottom = statusY - 6;
        if (banner.kind != 0)
        {
            const int bh = banner.kind == 1 ? 36 : 24;
            drawBanner (u, 6, top, W - 12, bh);
            top += bh + 6;
        }
        const int rw = juce::jlimit (180, 420, W * 34 / 100), lw = W - 12 - 6 - rw, lx = 6, rx = lx + lw + 6;
        songsColumn (u, rx, top, rw, bottom - top, view);
        mainColumn (u, lx, top, lw, bottom - top, view);
        statusRow (u, statusY, W);
        if (mixesOn) drawMixes (u, 6, 42, W - 12, bottom - 42);
        tell (view);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const int code = k.getKeyCode();
        const auto mods = k.getModifiers();
        if (code == juce::KeyPress::F11Key || keys::isFullScreenKey (k)) return false;   // the window's
        // the keys work whether the mouse is locked or not: a keyboard isn't brushed like a trackpad
        const auto lower = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code);
        if (mixesOn && ! mods.isCommandDown() && ! mods.isAltDown() && ! mods.isCtrlDown())
        {
            // MIXES is up: the arrows and Tab are its own, Esc and M close it (the rest is Stage mode's as always)
            if (code == juce::KeyPress::escapeKey || lower == 'm') { mixesOn = false; return true; }
            if (mixKey (k)) return true;
        }
        if (app != nullptr && app->padKeyPressed (k)) return true;
        if (mods.isCommandDown() || mods.isAltDown() || mods.isCtrlDown()) return true;   // no file dialogs over a show
        if (app != nullptr && app->keyRepeated (code)) return true;   // a key held a moment too long isn't pressed twice (Space: play, then stop)
        if (code == juce::KeyPress::spaceKey)                                              host.togglePlay();
        else if (code == juce::KeyPress::rightKey || code == juce::KeyPress::pageDownKey)  host.stepSong (+1);
        else if (code == juce::KeyPress::leftKey || code == juce::KeyPress::pageUpKey)     host.stepSong (-1);
        else if (code == juce::KeyPress::downKey)                                          host.stepPart (+1);
        else if (code == juce::KeyPress::upKey)                                            host.stepPart (-1);
        else if (lower == 'h')                                                             { if (app != nullptr) app->helixAgain(); }
        else if (lower == 'b')                                                             host.setBlackout (! host.blackout());
        else if (lower == 'l')                                                             setLocked (! locked);
        else if (lower == 'w' && mods.isShiftDown())                                       host.setWorkLight (! host.workLight());
        else if (lower == 'w')                                                             { if (app != nullptr) app->setRehearsalLights (! app->rehearsalLights()); }
        else if (lower == 'r')                                                             { if (app != nullptr) app->toggleRecord(); }
        else if (lower == 'm')                                                             showMixes (true);
        else if (code == juce::KeyPress::escapeKey)
        {
            if (! host.isPlaying()) leave();
            else if (app != nullptr) app->notice ("Esc leaves Stage mode only while the set is stopped.");
        }
        return true;
    }

private:
    struct Banner { juce::String text, more; int kind = 0; };   // kind: 0 none, 1 trouble (no sound, a device gone), 2 warning, 3 good news
    struct Dot { juce::String name; int state = 0; bool lit = false; };   // state: 0 fine, 1 trouble, 2 not in use
    struct Hold { double since = 0.0, missed = 0.0; bool fired = false; };

    /** A key of the stage screen: its sign and word, a line under them, and (hold) a press that only counts after
        a second's hold, filling from the left meanwhile. */
    struct Key
    {
        std::string id;
        juce::String label, sub;
        const char* icon = nullptr;     // none: a lamp that shows `lit`
        enum Look { plain, go, stop, danger, pad } look = plain;
        bool on = true;                 // can be pressed now (else dashed and dim, the word still readable)
        bool lit = false;               // switched on
        bool hold = false;
        bool evenLocked = false;        // works while the mouse is locked (the lock itself)
        Px ink = 0;                     // its words' color (0: the usual)
        juce::String tip;
        std::function<void()> act, down, up;
        std::function<void()> context;  // the right button (a menu of its own)
    };

    //==============================================================================
    void key (Ui& u, const Key& k, int x, int y, int w, int h)
    {
        auto& s = u.s; const auto& c = u.c;
        const bool inert = locked && ! k.evenLocked, live = k.on && ! inert;
        const bool over = live && u.hot (k.id), held = live && u.held (k.id);
        const double now = msNow();
        auto& hd = holds[k.id];
        if (k.hold && held && hd.since > 0.0 && ! hd.fired && now - hd.since >= holdMs) { hd.fired = true; if (k.act) k.act(); }
        const bool down = held && ! k.hold && ! k.down;
        Px text = c.ink, sub = c.dim;
        if (! k.on) { s.frame (x, y, w, h, c.line, 1, true); text = c.dim; sub = c.line; }
        else if (down) { s.block (x, y, w, h, c.hi, 1); text = sub = c.black; }
        else if (k.lit && ! inert) { s.block (x, y, w, h, k.look == Key::danger ? (over ? c.badhi : c.badsel) : over ? c.selhi : c.sel, 1); text = sub = k.look == Key::danger ? c.white : c.on; }
        else if (k.look == Key::go && ! inert) { s.block (x, y, w, h, over ? c.gohi : c.go, 1); text = sub = c.white; }
        else if (k.look == Key::stop && ! inert) { s.block (x, y, w, h, over ? c.badhi : c.badsel, 1); text = sub = c.white; }
        else if (k.look == Key::danger && ! inert)
        {
            if (over) s.block (x, y, w, h, c.faint, 1);
            s.thickFrame (x, y, w, h, c.bad, 1, 2);
            text = sub = c.bad;
        }
        else
        {
            if (over) s.block (x, y, w, h, c.faint, 1);
            s.frame (x, y, w, h, inert ? (k.lit ? c.dim : c.line) : k.look == Key::pad ? c.acc : over ? c.ink : c.line, 1);
            text = inert ? c.dim : over ? c.hi : c.ink;
            sub = inert ? c.line : c.dim;
        }
        if (k.ink != 0 && live && ! down) text = k.ink;
        // the hold: filling from the left
        if (k.hold && held && hd.since > 0.0 && ! hd.fired)
            s.pat (x + 1, y + 1, juce::roundToInt ((float) (w - 2) * (float) juce::jlimit (0.0, 1.0, (now - hd.since) / holdMs)), h - 2, c.hi, 6);
        const bool missed = hd.missed > 0.0 && now - hd.missed < 1500.0;
        const auto under = missed ? juce::String ("hold it a second") : k.sub;
        const char* ic = k.icon != nullptr ? k.icon : k.lit ? "lampon" : "lamp";
        const bool withSub = under.isNotEmpty() && h >= 30;
        const int wide = textWidth (k.label, 24);
        const bool big = h >= 42 + (withSub ? 0 : -12) && wide + 24 <= w - 12;
        if (big)
        {
            const int bh = 24 + (withSub ? 15 : 0), top = y + (h - bh) / 2, x0 = x + (w - 24 - wide) / 2;
            u.iconScaled (ic, x0, top + 3, text, 2);
            s.textScaled (smallFont(), x0 + 24, top, k.label, text, 2);
            if (withSub) u.txc (x, w, top + 27, Ui::fit (under, (w - 6) / 6), missed ? text : sub);
        }
        else
        {
            const auto label = Ui::fit (k.label, (w - 12 - 15) / 6);
            const int bh = 12 + (withSub ? 12 : 0), top = y + (h - bh) / 2, lw = label.isEmpty() ? 9 : 15 + textWidth (label), x0 = x + (w - lw) / 2;
            u.icon (ic, x0, top + (plainLook() ? 1 : 2), text);   // (Plain: in the middle of the line)
            u.tx (x0 + 15, top, label, text);
            if (withSub) u.txc (x, w, top + 12, Ui::fit (under, (w - 6) / 6), missed ? text : sub);
        }
        auto& r = u.region (k.id, x, y, w, h);
        r.on = k.lit;
        r.tip = inert ? juce::String ("The mouse is locked: L unlocks it (the keys still work)") : k.tip;
        if (! live) return;
        if (k.context) r.context = k.context;
        if (k.hold)
        {
            const auto kid = k.id;
            r.down = [this, kid] (const Pointer&, const juce::ModifierKeys&) { auto& q = holds[kid]; q.since = msNow(); q.fired = false; q.missed = 0.0; };
            r.up = [this, kid] { auto& q = holds[kid]; if (! q.fired && q.since > 0.0) q.missed = msNow(); q.since = 0.0; q.fired = false; };
        }
        else if (k.down) { r.down = [f = k.down] (const Pointer&, const juce::ModifierKeys&) { f(); }; r.up = k.up; }
        else
        {
            // (a hold that has just done its work: letting go of it is no click on what the key is now)
            if (! hd.fired) r.click = k.act;
            const auto kid = k.id;
            r.up = [this, kid] { holds[kid] = {}; };
        }
    }

    static int keyW (const juce::String& label) { return Ui::btnW (label); }

    //==============================================================================
    void topRow (Ui& u, int W, const StageView& view)
    {
        auto& s = u.s; const auto& c = u.c;
        const bool narrow = W < 800;
        // the clock, and how long the set still is
        s.text (bigFont(), 6, 6, juce::Time::getCurrentTime().formatted ("%H:%M"), c.dim);
        int x = 6 + 60 + 12;
        // right to left: the lights (as the header has them), Leave, the lock, MIXES
        int r = front.lightsControls (u, W - 6, 9, narrow, locked);
        {
            Key k; k.id = "stageleave"; k.label = narrow ? "Leave" : "Leave stage"; k.icon = "close";
            k.act = [this] { leave(); }; k.tip = "Leave Stage mode, playing or not (the keys Esc and F12 only while the set is stopped)";
            r -= 6 + keyW (k.label); key (u, k, r, 9, keyW (k.label), 18);
        }
        {
            Key k; k.id = "stagelock"; k.evenLocked = true; k.lit = locked;
            k.label = locked ? "Locked" : lockOffer ? "Lock? (L)" : "Lock";
            k.hold = locked;
            if (lockOffer) k.ink = c.hot;
            k.act = [this] { setLocked (! locked); };
            k.tip = locked ? "Locked: clicks do nothing, the keys and the foot switch still work. Hold it for a second (or press L) to unlock"
                           : "Lock the mouse: clicks and touches do nothing, the keys and the foot switch still work (L)";
            r -= 6 + keyW (k.label); key (u, k, r, 9, keyW (k.label), 18);
        }
        if (app != nullptr && app->placeMixer().isSet())
        {
            // MIXES only where the place has a mixer
            Key k; k.id = "stagemixes"; k.label = "Mixes"; k.lit = mixesOn;
            k.act = [this] { showMixes (! mixesOn); };
            k.tip = "The in-ear mixes, big: each player's own channels, the click and the cues, - / + and mute. The set keeps playing (M)";
            r -= 6 + keyW (k.label); key (u, k, r, 9, keyW (k.label), 18);
        }
        if (view.songs > 0 && x + 84 <= r - 12)
        {
            x += u.tx (x, 12, "set ", c.dim);
            x += u.tx (x, 12, clockText (view.setLeft), c.num);
            x += u.tx (x, 12, " left", c.dim) + 12;
        }
        // recording: said in red next to the clock, with the time left on the disk
        if (const auto st = app != nullptr ? app->recState() : AppSession::Rec::Off; st != AppSession::Rec::Off)
        {
            auto& session = *app;
            const auto text = session.recText().toUpperCase() + (session.recSecondsLeft() >= 0.0 ? "  " + TakeRecorder::timeLeftText (session.recSecondsLeft()) + " left on the disk" : juce::String())
                            + (session.engine.recorder.dropped() > 0 ? "  " + juce::String (session.engine.recorder.dropped()) + " dropouts" : juce::String());
            const int room = (r - 12 - x - 12) / 6;
            if (room >= 6)
            {
                const auto t = Ui::fit (text, room);
                const int bw = textWidth (t) + 12;
                if (st == AppSession::Rec::Recording) { s.block (x, 9, bw, 18, c.badsel, 1); u.tx (x + 6, 12, t, c.white); }
                else { s.frame (x, 9, bw, 18, c.bad, 1); u.tx (x + 6, 12, t, c.bad); }
            }
        }
    }

    //==============================================================================
    void drawBanner (Ui& u, int x, int y, int w, int h)
    {
        auto& s = u.s; const auto& c = u.c;
        Px ink = c.white;
        if (banner.kind == 1) s.block (x, y, w, h, c.badsel, 4);
        else
        {
            ink = banner.kind == 3 ? c.ok : c.warn;
            s.thickFrame (x, y, w, h, ink, 4, 2);
        }
        int tx = x + 9;
        if (banner.kind == 1) { u.iconScaled ("warn", tx, y + (h - 18) / 2, ink, 2); tx += 27; }
        const int room = x + w - 9 - tx;
        const bool big = banner.kind == 1 && textWidth (banner.text, 24) <= room * (banner.more.isNotEmpty() ? 60 : 100) / 100;
        const int used = big ? s.textScaled (smallFont(), tx, y + (h - 24) / 2, banner.text, ink, 2)
                             : u.tx (tx, y + (h - 12) / 2, Ui::fit (banner.text, room / 6), ink);
        if (banner.more.isNotEmpty())
        {
            const int left = (x + w - 9 - (tx + used + 18)) / 6;
            if (left >= 12) u.txr (x + w - 9, y + (h - 12) / 2, Ui::fit (banner.more, left), ink);
        }
    }

    //==============================================================================
    void mainColumn (Ui& u, int x, int y, int w, int h, const StageView& view)
    {
        auto& s = u.s; const auto& c = u.c;
        const bool playing = host.isPlaying();
        const auto all = host.songs();
        const bool hasSong = view.song >= 0;

        // the keys of the second row: one row of six where they fit, else two of three
        const int row2Cols = w / 6 - 6 >= keyW ("Stop + blackout") ? 6 : 3;
        const int row2H = 30, row2All = row2Cols == 6 ? row2H : row2H * 2 + 6;
        int row1H = 48, thenH = 24;
        int songH = h - row2All - row1H - thenH - 18;
        if (songH < 132) { row1H = 36; thenH = 18; songH = h - row2All - row1H - thenH - 18; }

        // the song and where the set is in it
        songPane (u, x, y, w, songH, view);
        int yy = y + songH + 6;

        // what comes then
        {
            juce::String what, how;
            Px howCol = c.hot;
            bool byItself = false;
            if (view.next < 0) what = view.songs > 0 ? "the end of the set" : "";
            else
            {
                what = juce::String (view.next + 1) + "  " + view.nextName;
                if (! hasSong) how = "starts in " + clockText (view.nextIn);
                else if (view.nextWaits) how = "waits for PLAY";
                else { how = "starts by itself in " + clockText (view.nextIn); byItself = true; if (! view.soundOver) howCol = c.ink; }
            }
            const int k = thenH >= 24 ? 2 : 1, ty = yy + (thenH - 12 * k) / 2;
            u.tx (x + 3, yy + (thenH - 12) / 2, "THEN", c.dim);
            const int hw = textWidth (how) + 18, hx = x + w - hw;
            if (how.isNotEmpty())
            {
                // the next song starting by itself is a thing to know from a distance (a player still tuning): in a
                // frame of its own
                if (byItself) s.frame (hx, yy + (thenH - 18) / 2, hw, 18, howCol, 1);
                u.tx (hx + 9, yy + (thenH - 12) / 2, how, howCol);
            }
            const int room = (hx - 12 - (x + 36)) / (6 * k);
            s.textScaled (smallFont(), x + 36, ty, Ui::fit (what, room), view.next >= 0 ? c.hi : c.dim, k);
            yy += thenH + 6;
        }

        // the first row: the songs, PLAY and STOP apart (never the same key in the same place)
        {
            const int w1 = w * 21 / 100, mid = w - 2 * w1 - 12, stopW = mid * 42 / 100, playW = mid - stopW - 6;
            const double into = hasSong ? host.position() - all[(size_t) view.song].start : 0.0;
            const int before = ! hasSong ? -1 : app != nullptr ? songTonight (app->set(), all, view.song - 1, -1) : view.song - 1;   // (songs left out tonight are passed over)
            const bool canBack = hasSong && (before >= 0 || into > 1.0);
            Key prev; prev.id = "stageprevsong"; prev.icon = "prevsong"; prev.label = "Song"; prev.on = canBack;
            prev.sub = ! hasSong ? juce::String() : ! canBack ? juce::String ("at the first song") : into > 1.0 || before < 0 ? juce::String ("start of this song") : all[(size_t) before].name;
            prev.act = [this] { host.stepSong (-1); }; prev.tip = "Back to this song's start, then the song before (Left, Page Up)";
            key (u, prev, x, yy, w1, row1H);

            Key play; play.id = "stageplay"; play.icon = "play"; play.look = Key::go; play.label = "Play";
            if (! playing && view.notTonight)
            {
                // the set stands in a song that's left out tonight: PLAY is the next one that is played
                play.sub = view.next >= 0 ? view.nextName + ", from its start" : juce::String ("no song left tonight");
                play.on = view.next >= 0;
            }
            else if (! playing) play.sub = ! hasSong ? juce::String ("plays the set") : view.songName + (into < 0.02 ? ", from its start" : ", from " + clockText (view.songTime));
            else if (view.soundOver && view.next >= 0) play.sub = "now: " + view.nextName;
            else { play.label = "Playing"; play.on = false; play.look = Key::plain; }
            play.act = [this] { host.play(); }; play.tip = "Play (Space)";
            key (u, play, x + w1 + 6, yy, playW, row1H);

            const bool foot = app != nullptr && app->engine.controlInputNow().isNotEmpty();
            Key stop; stop.id = "stagestop"; stop.icon = "stop"; stop.label = "Stop"; stop.on = playing; stop.hold = true; stop.look = playing ? Key::stop : Key::plain;
            stop.sub = playing ? juce::String ("hold 1 s, or Space") + (foot ? " / foot" : "") : juce::String ("stopped");
            stop.act = [this] { host.stop(); };
            stop.tip = "Stops the set: hold it for a second. Space and the foot switch stop at once";
            key (u, stop, x + w1 + 6 + playW + 6, yy, stopW, row1H);

            Key next; next.id = "stagenextsong"; next.icon = "nextsong"; next.label = "Song"; next.on = view.next >= 0;
            next.sub = view.next >= 0 ? view.nextName : juce::String ("the last song");
            next.act = [this] { host.stepSong (+1); }; next.tip = "To the next song (Right, Page Down); while the set plays it plays on";
            key (u, next, x + w - w1, yy, w1, row1H);
            yy += row1H + 6;
        }

        // the second row: the parts, HELIX AGAIN, REC, the work light, STOP + BLACKOUT
        {
            std::vector<Key> keys2;
            const int parts = processor.readShow ([&] (const sl::Show& sh)
            {
                const int at = host.showSong (view.song);
                return juce::isPositiveAndBelow (at, (int) sh.songs.size()) ? (int) sh.songs[(size_t) at].parts.size() : 0;
            });
            {
                Key k; k.id = "stageprevpart"; k.icon = "left"; k.label = "Part"; k.on = parts > 0; k.sub = parts > 0 ? juce::String() : juce::String ("no light parts");
                k.act = [this] { host.stepPart (-1); }; k.tip = "The part before: the lights and the set go there (Up)";
                keys2.push_back (k);
                k.id = "stagenextpart"; k.icon = "right"; k.act = [this] { host.stepPart (+1); }; k.tip = "The next part: the lights and the set go there (Down)";
                keys2.push_back (k);
            }
            if (app != nullptr)   // (the app's MIDI tracks; the plugin's are REAPER's)
            {
                auto& session = *app;
                bool anyMidi = false, anyHelix = false;
                for (const auto& t : session.set().tracks)
                    if (t.kind == SetTrack::Kind::Midi) { anyMidi = true; anyHelix = anyHelix || mentionsHelix (t.name + " ") || mentionsHelix (t.midiDevice + " "); }
                Key k; k.id = "stagehelix"; k.icon = "note"; k.label = anyHelix || ! anyMidi ? "Helix again" : "Sounds again"; k.on = anyMidi;
                k.sub = anyMidi ? juce::String ("this part's sounds") : juce::String ("no device in this set");
                k.act = [this] { app->helixAgain(); }; k.tip = "Sends every MIDI device what it should have here once more (preset, snapshot, controls): for a Helix that didn't switch (H)";
                keys2.push_back (k);
            }
            if (app == nullptr)   // (the plugin: REAPER records its armed tracks, PLAY + REC)
            {
                const bool on = processor.isStageRecording();
                Key k; k.id = "stagerec"; k.icon = "rec"; k.look = on ? Key::danger : Key::plain; k.lit = on; k.on = ! host.isPlaying();
                k.label = on ? juce::String ("Record: on") : juce::String ("Record");
                k.sub = host.isPlaying() ? juce::String ("only while stopped") : on ? juce::String ("PLAY records / again: off") : juce::String ("REAPER's armed tracks");
                k.act = [this] { if (! host.isPlaying()) processor.setStageRecording (! processor.isStageRecording()); };
                k.tip = "Record: PLAY then records REAPER's armed tracks, every song a take of its own; STOP ends it. Only while REAPER is stopped";
                keys2.push_back (k);
            }
            if (app != nullptr)   // (REC: the app records the set)
            {
                auto& session = *app;
                const auto st = session.recState();
                const bool recording = st == AppSession::Rec::Recording;
                Key k; k.id = "stagerec"; k.icon = "rec"; k.look = st == AppSession::Rec::Off ? Key::plain : Key::danger; k.lit = st != AppSession::Rec::Off;
                k.label = st == AppSession::Rec::Off ? juce::String ("Rec") : st == AppSession::Rec::Ready ? juce::String ("Rec ready") : session.recText();
                k.sub = recording ? juce::String ("hold 1 s: end the take") : st == AppSession::Rec::Ready ? juce::String ("PLAY records / again: off") : juce::String ("ready to record");
                k.hold = recording;
                k.act = [this] { app->toggleRecord(); };
                k.tip = "REC: a press switches it on (PLAY records; while the set plays, at once). Hold it a second to end the take; the set plays on. R: at once";
                keys2.push_back (k);
            }
            const bool blackout = host.blackout();
            {
                const bool on = host.workLight();
                Key k; k.id = "stagework"; k.label = "Work light"; k.lit = on;
                k.sub = on ? (blackout ? juce::String ("the blackout is on") : juce::String ("again: off")) : juce::String ("Shift + W");
                k.act = [this] { host.setWorkLight (! host.workLight()); };
                k.tip = "Work light: every light a clean white, for a broken string or a tuning break; again and the lights are back to what they were (Shift + W)";
                keys2.push_back (k);
            }
            {
                Key k; k.id = "stagepanic"; k.icon = "blackout"; k.look = Key::danger; k.lit = blackout;
                k.label = blackout ? "Lights on" : "Stop + blackout"; k.sub = blackout ? juce::String ("the blackout is on") : juce::String ("hold 1 s");
                k.hold = ! blackout;
                k.act = [this] { if (host.blackout()) host.setBlackout (false); else host.panic(); };
                k.tip = blackout ? juce::String ("Switch the lights back on (B)") : juce::String ("Stops the set and switches every light off: hold it for a second");
                keys2.push_back (k);
            }
            const int kw = (w - (row2Cols - 1) * 6) / row2Cols;
            for (size_t i = 0; i < keys2.size(); ++i)
            {
                const int col = (int) i % row2Cols, line = (int) i / row2Cols;
                const int kx = x + col * (kw + 6), kwNow = col == row2Cols - 1 ? x + w - kx : kw;
                key (u, keys2[i], kx, yy + line * (row2H + 6), kwNow, row2H);
            }
        }
    }

    void songPane (Ui& u, int x, int y, int w, int h, const StageView& view)
    {
        auto& s = u.s; const auto& c = u.c;
        const bool playing = host.isPlaying();
        // playing is said by more than a color: a thick frame
        s.frame (x, y, w, h, playing ? c.run : c.line, 4);
        if (playing) s.thickFrame (x, y, w, h, c.run, 4, 3);
        const int ix = x + 12, iy = y + 9, iw = w - 24, ih = h - 18;
        const int showAt = host.showSong (view.song);
        const int lightsSong = processor.getShownSong(), lightsPart = processor.getShownPart();
        juce::StringArray labels;
        processor.readShow ([&] (const sl::Show& sh)
        {
            if (juce::isPositiveAndBelow (showAt, (int) sh.songs.size()))
                for (const auto& part : sh.songs[(size_t) showAt].parts) labels.add (part.label);
        });

        // how far through the song, with a mark where each part starts
        const int barY = iy + ih - 6;
        s.frame (ix, barY, iw, 6, c.line);
        if (view.song >= 0)
        {
            s.fill (ix + 1, barY + 1, juce::roundToInt ((float) (iw - 2) * (float) juce::jlimit (0.0, 1.0, view.progress)), 4, c.acc);
            for (double at : view.partStarts) s.vline (ix + juce::roundToInt ((double) (iw - 1) * at), barY - 2, 10, at <= view.progress ? c.hi : c.dim);
            // a click or a drag along it goes there (not while the mouse is locked)
            if (view.barTo > view.barFrom)
            {
                auto& bar = u.region ("stagebar", ix, barY - 5, iw, 16);
                if (locked) bar.tip = "The mouse is locked: L unlocks it";
                else
                {
                    auto go = [this, ix, iw, from = view.barFrom, to = view.barTo] (const Pointer& m, const juce::ModifierKeys&)
                    {
                        host.seek (from + juce::jlimit (0.0, 1.0, (double) (m.x - ix) / (double) juce::jmax (1, iw - 1)) * (to - from));
                    };
                    bar.down = go; bar.drag = go; bar.cursor = Region::ew;
                    bar.tip = playing ? "Click or drag along the song to go there: it plays on from there" : "Click or drag along the song to go there";
                }
            }
        }

        // right: playing or stopped, the time in the song, the time left
        const int rw = juce::jmin (iw * 38 / 100, 180), rx = ix + iw - rw;
        {
            const double bpmNow = host.bpmAt (host.position() + 0.001);
            const auto bpm = bpmNow > 0.0 ? juce::String (juce::roundToInt (bpmNow)) + " BPM" : juce::String();
            const auto state = (playing ? "PLAYING  " : "STOPPED  ") + bpm;
            if (playing) s.block (rx, iy, rw, 18, c.go, 1); else s.frame (rx, iy, rw, 18, c.line, 1);
            u.txc (rx, rw, iy + 3, Ui::fit (state, (rw - 6) / 6), playing ? c.white : c.ink);
            if (view.song >= 0)
            {
                const bool countIn = view.songTime < -0.05;
                const auto t = clockText (view.songTime);
                const int k = rw >= 168 && barY - (iy + 24) >= 48 + 15 ? 2 : 1;
                s.textScaled (bigFont(), rx + rw - 84 * k, iy + 24, t, countIn ? c.hot : c.hi, k);
                u.txr (rx + rw, iy + 24 + 24 * k + 3, countIn ? juce::String ("count-in") : view.soundOver ? juce::String ("the song is over") : clockText (view.songLeft) + " left", c.ink);
            }
        }

        // left: the song, its part, the next part
        const int lw = iw - rw - 12;
        u.tx (ix, iy, view.song >= 0 ? "SONG " + juce::String (view.song + 1) + " OF " + juce::String (view.songs) + (view.notTonight ? "  (LEFT OUT TONIGHT)" : "") : juce::String ("NO SONG"), c.dim);
        const auto name = view.song >= 0 ? view.songName : juce::String (view.songs > 0 ? "(before the first song)" : "(no songs in this set)");
        const int room = barY - 6 - (iy + 15);   // for the name, the part and the next part
        const int nk = textWidth (name, 48) <= lw && room >= 48 + 6 + 24 + 12 ? 2 : 1;
        if (nk == 2) s.textScaled (bigFont(), ix, iy + 15, name, c.hi, 2);
        else s.text (bigFont(), ix, iy + 15, Ui::fit (name, lw / 12), c.hi);
        int py = iy + 15 + 24 * nk + 6;
        const int n = labels.size();
        const bool lightsHere = showAt >= 0 && lightsSong == showAt;
        juce::String partText, nextText;
        if (n == 0) partText = view.song >= 0 ? "No light parts in this song" : "";
        else if (lightsHere && juce::isPositiveAndBelow (lightsPart, n))
        {
            partText = "Part " + juce::String (lightsPart + 1) + "/" + juce::String (n) + ": " + labels[lightsPart];
            nextText = lightsPart + 1 < n ? "next part: " + labels[lightsPart + 1] : juce::String ("the last part");
        }
        else if (lightsHere) partText = "A look from the library (no part of the song)";
        else { partText = "Starts with: " + labels[0]; nextText = juce::String (n) + (n == 1 ? " part" : " parts"); }
        const int pk = textWidth (partText, 24) <= lw && barY - 6 - py >= 24 + 12 ? 2 : 1;
        s.textScaled (smallFont(), ix, py, Ui::fit (partText, lw / (6 * pk)), c.ink, pk);
        py += 12 * pk + 3;
        if (py + 12 <= barY - 3) u.tx (ix, py, Ui::fit (nextText, lw / 6), c.dim);
    }

    //==============================================================================
    void songsColumn (Ui& u, int x, int y, int w, int h, const StageView& view)
    {
        const auto& c = u.c;
        static const ShowSet noSet;   // (the plugin: REAPER's set; no sample pads, nothing left out tonight)
        const auto& set = app != nullptr ? app->set() : noSet;
        const auto all = host.songs();
        const bool playing = host.isPlaying();

        // the sample pads (eight at most), under the songs
        std::vector<int> pads;
        for (size_t i = 0; i < set.samplePads.size() && pads.size() < 8; ++i) if (set.samplePads[i].file.isNotEmpty()) pads.push_back ((int) i);
        const int padRows = ((int) pads.size() + 1) / 2, padsH = pads.empty() ? 0 : 18 + padRows * 24 - 3;
        const int songsH = h - (pads.empty() ? 0 : padsH + 12);

        auto p = u.pane (x, y, w, songsH, "Songs", {}, {}, locked ? "the mouse is locked" : playing ? "a tap jumps, it plays on" : "a tap goes there");
        const int rowH = p.w >= 300 ? 24 : 18, k = rowH >= 24 ? 2 : 1;
        int nextUp = -1;
        for (int i = view.song + 1; i < (int) all.size() && nextUp < 0; ++i) if (! notTonight (set, all[(size_t) i])) nextUp = i;
        u.list ("stagesongs", p.x, p.y, p.w, p.h, (int) all.size(), rowH, [&] (int i, int a, int b, int rw)
        {
            auto& s = u.s;
            const auto& sg = all[(size_t) i];
            // (a song that's left out tonight: dim, never "the next one")
            const bool leftOut = notTonight (set, sg), cur = i == view.song, played = i < view.song && ! leftOut;
            const auto rid = id ("stagesong", i);
            const bool over = ! locked && u.hot (rid);
            if (cur) s.block (a, b + 1, rw, rowH - 2, over ? c.selhi : c.sel, 1); else if (over) s.block (a, b + 1, rw, rowH - 2, c.faint, 1);
            const Px ink = cur ? c.on : leftOut || played ? c.dim : c.ink;
            const auto right = leftOut ? juce::String ("not tonight") : played ? juce::String ("played") : timeText (sg.end - sg.start);
            u.txr (a + rw - 3, b + (rowH - 12) / 2, right, cur ? c.on : leftOut ? c.line : i == nextUp ? c.hot : c.dim);
            const int room = (rw - 6 - textWidth (right) - 9) / (6 * k);
            s.textScaled (smallFont(), a + 3, b + (rowH - 12 * k) / 2, Ui::fit (two (i + 1) + " " + sg.name, room), ink, k);
            auto& r = u.region (rid, a, b, rw, rowH);
            r.on = cur;
            if (locked) { r.tip = "The mouse is locked: L unlocks it"; return; }
            r.tip = leftOut ? sg.name + " is left out tonight" : "Go to " + sg.name;
            r.click = [this, i]
            {
                // a song that's left out tonight isn't jumped to from here (the Set page brings it back)
                if (app != nullptr && app->leftOutTonight (i)) { app->notice ("That song is left out tonight (Set page: right-click it > Play tonight)."); return; }
                host.goToSong (i);
            };
        }, view.song);

        if (pads.empty()) return;
        p = u.pane (x, y + songsH + 12, w, padsH, "Samples");
        const int pw = (p.w - 6) / 2;
        for (size_t i = 0; i < pads.size(); ++i)
        {
            const int index = pads[i];
            const auto& pad = set.samplePads[(size_t) index];
            Key pk; pk.id = id ("stagepad", index); pk.look = Key::pad; pk.icon = "note";
            pk.label = pad.name.isNotEmpty() ? pad.name : "Pad " + juce::String (index + 1);
            pk.lit = app->player.sampleSounding (index);
            pk.down = [this, index] { app->player.triggerSample (index); };
            pk.up = [this, index]
            {
                const auto& now = app->set().samplePads;
                if (juce::isPositiveAndBelow (index, (int) now.size()) && now[(size_t) index].hold) app->player.stopSample (index);
            };
            pk.tip = pk.label + (pad.key != 0 ? " (key " + juce::KeyPress (pad.key).getTextDescription().toUpperCase() + ")" : pad.midiNote >= 0 ? " (note " + juce::MidiMessage::getMidiNoteName (pad.midiNote, true, true, 3) + ")" : juce::String())
                  + (pad.hold ? ": plays while held" : ": plays it");
            key (u, pk, p.x + ((int) i % 2) * (pw + 6), p.y + ((int) i / 2) * 24, (int) i % 2 == 1 ? p.w - pw - 6 : pw, 21);
        }
    }

    //==============================================================================
    void statusRow (Ui& u, int y, int W)
    {
        auto& s = u.s; const auto& c = u.c;
        int r = W - 6;
        // the place's brightness limit and the rehearsal lights: the lights between songs (the app's places)
        if (app != nullptr)
        {
            auto& session = *app;
            const float l = session.brightnessLimit();
            const juce::String label = "Brightness: " + limitName (l);
            Key k; k.id = "stagelimit"; k.icon = "bulb"; k.label = label; k.lit = l < 0.999f;
            const int bw = keyW (label);
            r -= bw;
            const int bx = r;
            k.act = [this, ui = &u, bx, y]
            {
                std::vector<MenuItem> items;
                const float now = app->brightnessLimit();
                for (const float v : { 0.35f, 0.7f, 1.0f })
                {
                    MenuItem m; m.label = limitName (v); m.on = std::abs (now - v) < 0.01f; m.act = [this, v] { app->setBrightnessLimit (v); };
                    items.push_back (m);
                }
                ui->menu (items, bx, y + 18, 0, 18);
            };
            k.tip = "How bright the lights get at this place, at most: Rehearsal 35 %, Club 70 % or full. Click to pick; each place keeps its own";
            key (u, k, r, y, bw, 18);
        }
        if (app != nullptr)
        {
            auto& session = *app;
            const bool on = session.rehearsalLights();
            Key k; k.id = "stagerehearsal"; k.label = W < 800 ? "Rehearsal" : "Rehearsal lights"; k.lit = on;
            k.act = [this] { app->setRehearsalLights (! app->rehearsalLights()); };
            const auto look = processor.readShow ([] (const sl::Show& sh)
            {
                return juce::isPositiveAndBelow (sh.rehearsalLook, (int) sh.presets.size()) && ! sh.presets[(size_t) sh.rehearsalLook].isEmpty()
                         ? sh.presets[(size_t) sh.rehearsalLook].name : juce::String();
            });
            k.tip = "Rehearsal lights: while the set is stopped " + (look.isNotEmpty() ? "the look \"" + look + "\"" : juce::String ("every light a warm white"))
                    + ", to see between songs; PLAY brings the show back (W). Right-click: what they show";
            const int bw = keyW (k.label);
            r -= 6 + bw;
            k.context = [this, ui = &u, bx = r, y, look]
            {
                std::vector<MenuItem> items;
                MenuItem own; own.label = "A warm white (Hedron's)"; own.on = look.isEmpty();
                own.act = [this] { processor.editShow ([] (sl::Show& sh) { sh.rehearsalLook = -1; }); };
                items.push_back (own);
                if (look.isNotEmpty()) { MenuItem it; it.label = "The look: " + look; it.on = true; items.push_back (it); }
                MenuItem how; how.label = "Another look: Show page, Library, its menu > Use for the rehearsal lights"; how.off = true;
                items.push_back (how);
                ui->menu (items, bx, y + 18, 0, 18);
            };
            key (u, k, r, y, bw, 18);
        }
        // one dot per thing the show needs: fine a filled square, not in use a hollow one, trouble a warning sign
        int x = 6;
        for (const auto& d : dots)
        {
            const int need = 12 + textWidth (d.name) + 12;
            if (x + need > r - 12) break;
            if (d.lit) s.block (x - 2, y + 4, 10, 10, c.hi, 1);
            if (d.state == 1) u.icon ("warn", x - 1, y + 4, c.bad);
            else if (d.state == 2) s.frame (x, y + 6, 6, 6, c.dim);
            else s.fill (x, y + 6, 6, 6, c.ok);
            x += 12 + u.tx (x + 12, y + 3, d.name, d.state == 1 ? c.bad : d.state == 2 ? c.dim : c.ink) + 12;
        }
        // what the pointer is over, else the keys
        const juce::String keysText = mixesOn ? juce::String ("Space play/stop  Up/Down row  Left/Right 1 dB  Tab next mix  M or Esc close")
                                              : juce::String ("Space play/stop  Left/Right song  Up/Down part  H Helix  R rec  B blackout  L lock  W rehearsal  Shift+W work light")
                                                    + (app != nullptr && app->placeMixer().isSet() ? "  M mixes" : "") + "  Esc leave";
        const juce::String hint = u.tip.isNotEmpty() ? u.tip : keysText;
        if (const int room = (r - 12 - x) / 6; room >= 10)
        {
            const auto shown = Ui::fit (hint, room);
            u.txr (r - 12, y + 3, shown, u.tip.isNotEmpty() ? c.ink : c.dim);
            if (u.tip.isNotEmpty() && shown != hint) u.tipCut = u.tip;   // the whole of it by the pointer (Ui::tipBox)
        }
        else if (u.tip.isNotEmpty()) u.tipCut = u.tip;
    }

    //==============================================================================
    // MIXES: the in-ear mixes big, over the stage screen (the set keeps playing). One mix at a time (the in-ear buses,
    // MAIN last), its volume on top, then a row per channel: the player's own first (named like the mix's owner),
    // the click and the cues, the rest in the desk's order, as many as fit. A row: its color, name, a level bar, the
    // dB, - / + (1 dB) and mute. Keys: Up / Down a row, Left / Right 1 dB, Tab the next mix.

    std::vector<int> mixList() const
    {
        std::vector<int> list;
        for (int b : app->inEarMixes()) if (b <= app->mixer.numBuses()) list.push_back (b);
        list.push_back (0);
        return list;
    }

    void showMixes (bool on)
    {
        if (on == mixesOn) return;
        if (on && (app == nullptr || ! app->placeMixer().isSet())) return;
        mixesOn = on;
        if (on)
        {
            const auto list = mixList();
            mix = std::find (list.begin(), list.end(), lastMix) != list.end() ? lastMix : list.front();
            row = 0;
        }
    }

    void showMix (int m) { mix = lastMix = m; }

    void nextMix (int delta)
    {
        const auto list = mixList();
        const auto at = std::find (list.begin(), list.end(), mix);
        const int i = at == list.end() ? 0 : (int) (at - list.begin());
        mix = lastMix = list[(size_t) ((i + delta + (int) list.size()) % (int) list.size())];
        row = juce::jmin (row, shownRows);
    }

    /** The row picked: 1 dB up or down (the volume: the mix's own). */
    void nudge (int delta)
    {
        auto& m = app->mixer;
        if (row == 0) { m.setMixVolume (mix, deskLaw::step (m.mixVolume (mix), delta, deskLaw::faderSteps)); return; }
        if (row - 1 >= (int) order.size()) return;
        const int strip = order[(size_t) (row - 1)];
        m.setLevel (mix, strip, deskLaw::step (m.level (mix, strip), delta, MixerLink::stepsOf (mix)));
    }

    bool mixKey (const juce::KeyPress& k)
    {
        const int code = k.getKeyCode(), rows = 1 + shownRows;
        if (code == juce::KeyPress::upKey)         row = (row + rows - 1) % rows;
        else if (code == juce::KeyPress::downKey)  row = (row + 1) % rows;
        else if (code == juce::KeyPress::leftKey)  nudge (-1);
        else if (code == juce::KeyPress::rightKey) nudge (+1);
        else if (code == juce::KeyPress::tabKey)   nextMix (k.getModifiers().isShiftDown() ? -1 : +1);
        else return false;
        return true;
    }

    /** "Gtr Rene +3.0" (the volume: "volume -4.0"), for the scripts. */
    juce::String rowText() const
    {
        auto& m = app->mixer;
        if (row == 0) return "volume " + deskLaw::dbText (m.mixVolume (mix));
        if (row - 1 >= (int) order.size()) return {};
        const int strip = order[(size_t) (row - 1)];
        return m.stripName (strip) + " " + deskLaw::dbText (m.level (mix, strip));
    }

    juce::String volumeName() const
    {
        auto& m = app->mixer;
        if (mix == 0) return "Main volume";
        const auto owner = busOwner (m.busName (mix));
        return (owner.isNotEmpty() ? owner + "'s" : m.busName (mix)) + " volume";
    }

    /** A level as lit segments up to the fader's place, 0 dB marked. */
    static void levelBar (Ui& u, int x, int y, int w, int h, float level, bool muted)
    {
        auto& s = u.s; const auto& c = u.c;
        const int n = juce::jmax (1, (w + 1) / 4), lit = juce::roundToInt (juce::jlimit (0.0f, 1.0f, level) * (float) n);
        for (int i = 0; i < n; ++i) s.fill (x + i * 4, y, 3, h, i < lit ? (muted ? c.line : c.acc) : c.faint);
        s.fill (x + juce::roundToInt ((float) (n * 4 - 1) * deskLaw::zeroDb), y - 2, 1, h + 4, c.hi);
    }

    void drawMixes (Ui& u, int x, int y, int w, int h)
    {
        auto& s = u.s; const auto& c = u.c;
        auto& m = app->mixer;
        s.block (x, y, w, h, c.bg, 4);
        s.thickFrame (x, y, w, h, c.acc, 4, 2);
        u.region ("stagemixesback", x, y, w, h).wheel = [] (float, const juce::ModifierKeys&) {};   // nothing under it takes the pointer
        const int ix = x + 12, iw = w - 24;
        int yy = y + 9;
        s.textScaled (smallFont(), ix, yy, "In-ear mixes", c.hi, 2);
        if (const int room = (iw - 12 * 12 - 12) / 6; room >= 12) u.txr (ix + iw, yy + 6, Ui::fit ("Esc or M closes it, the set keeps playing", room), c.dim);
        yy += 33;

        // the mixes, MAIN last
        const auto list = mixList();
        if (std::find (list.begin(), list.end(), mix) == list.end()) mix = list.front();
        {
            // MAIN always at the right end; the in-ear mixes from the left, as many as fit, the shown one always in
            // (with more than fit, the row starts further on; Tab walks them all)
            auto mixBtn = [&] (int mi, int bx)
            {
                const auto name = m.mixName (mi);
                BtnOpts o; o.on = mi == mix; o.tip = mi == 0 ? juce::String ("The main mix: the channels' faders and the main volume") : "The in-ear mix " + name + ": the channels' sends to it, and its own volume";
                if (! locked) o.act = [this, mi] { showMix (mi); };
                return u.btn (id ("stagemix", mi), bx, yy, name, o);
            };
            const int mainW = Ui::btnW (m.mixName (0)), end = ix + iw - mainW - 12;
            mixBtn (0, ix + iw - mainW);
            std::vector<int> ears (list.begin(), list.end() - 1);
            auto fits = [&] (size_t from)
            {
                int bx = ix; size_t n = 0;
                for (size_t i = from; i < ears.size() && bx + Ui::btnW (m.mixName (ears[i])) <= end; ++i, ++n) bx += Ui::btnW (m.mixName (ears[i])) + 6;
                return n;
            };
            size_t from = 0;
            const auto cur = std::find (ears.begin(), ears.end(), mix);
            if (cur != ears.end())
                while (from < ears.size() && (size_t) (cur - ears.begin()) >= from + fits (from)) ++from;
            int bx = ix;
            if (from > 0) { u.tx (bx, yy + 6, "<", c.dim); bx += 12; }
            const size_t n = fits (from);
            for (size_t i = from; i < from + n; ++i)
                if (bx + Ui::btnW (m.mixName (ears[i])) <= end) bx += mixBtn (ears[i], bx) + 6;
            if (from + n < ears.size() && bx + 6 <= end + 6) u.tx (bx, yy + 6, ">", c.dim);
        }
        yy += 27;

        if (m.state() != MixerLink::State::Connected)
        {
            const auto pm = app->placeMixer();
            const bool lost = m.state() == MixerLink::State::Lost;
            const auto t = lost ? pm.name + " isn't answering" : "Looking for " + pm.name + "...";
            const int k = textWidth (t, 24) <= iw ? 2 : 1;
            s.textScaled (smallFont(), ix + (iw - textWidth (t, 12 * k)) / 2, yy + (y + h - yy) / 2 - 12, Ui::fit (t, iw / (6 * k)), lost ? c.bad : c.ink, k);
            order.clear(); shownRows = 0; row = 0;
            return;
        }
        juce::StringArray names;
        for (int st = 0; st < m.numStrips(); ++st) names.add (m.stripNamed (st) ? m.stripName (st) : juce::String());
        const auto owner = mix == 0 ? juce::String() : busOwner (m.busName (mix));
        order = stageOrder (owner, names);

        // a row: the frame (the picked one lit), the name, the bar and the dB, then - + and mute (or Mute)
        auto rowOf = [&] (const std::string& rid, int pick, int rx, int ry, int rwid, Px swatch, const juce::String& name, float level, bool muted, bool own,
                          std::function<void()> minus, std::function<void()> plus, std::function<void()> mute, const std::string& keyBase)
        {
            const bool picked = row == pick;
            auto& r = u.region (rid, rx, ry, rwid, 24);
            r.tip = "Pick this row: Left / Right move it 1 dB";
            if (! locked) r.click = [this, pick] { row = pick; };
            s.frame (rx, ry, rwid, 24, picked ? c.acc : c.line, 1);
            if (picked) s.frame (rx + 1, ry + 1, rwid - 2, 22, c.acc, 1);
            int bx = rx + rwid - 3;
            const int muteW = own ? Ui::btnW ("Mute") : 18;
            BtnOpts mo; mo.icon = "mute"; mo.w = muteW; mo.on = muted; mo.fill = c.badsel; mo.fillHi = c.badhi; mo.onText = c.white;
            mo.tip = (muted ? "Unmute " : "Mute ") + name;
            if (! locked) mo.act = mute;
            bx -= muteW; u.btn (keyBase + "mute", bx, ry + 3, own ? juce::String ("Mute") : juce::String(), mo);
            BtnOpts po; po.icon = "plus"; po.tip = name + ": 1 dB up"; if (! locked) po.act = plus;
            bx -= 21; u.btn (keyBase + "plus", bx, ry + 3, {}, po);
            BtnOpts no; no.icon = "minus"; no.tip = name + ": 1 dB down"; if (! locked) no.act = minus;
            bx -= 21; u.btn (keyBase + "minus", bx, ry + 3, {}, no);
            int tx = rx + 6;
            if (swatch != 0) { s.fill (tx, ry + 5, 3, 14, swatch); tx += 9; }
            const int nameW = juce::jmax (36, (bx - 6 - tx) * 38 / 100);
            u.tx (tx, ry + 6, Ui::fit (name, nameW / 6), muted ? c.dim : c.hi);
            const auto db = muted ? juce::String ("off") : deskLaw::dbText (level);
            u.txr (bx - 6, ry + 6, db, muted ? c.bad : c.num);
            const int barX = tx + nameW + 6, barW = bx - 6 - 36 - 6 - barX;
            if (barW >= 24) levelBar (u, barX, ry + 8, barW, 8, level, muted);
        };

        // the mix's own volume
        rowOf ("stagevol", 0, ix, yy, iw, 0, volumeName(), m.mixVolume (mix), m.mixMuted (mix), true,
               [this] { row = 0; nudge (-1); }, [this] { row = 0; nudge (+1); }, [this] { row = 0; app->mixer.setMixMuted (mix, ! app->mixer.mixMuted (mix)); }, "stagevol");
        yy += 30;

        // what it shows, the keys: at the bottom
        const int footY = y + h - 9 - 12;
        u.tx (ix, footY, Ui::fit ((owner.isNotEmpty() ? owner + "'s own channels, the click" : juce::String ("The click")) + " and the cues first, then the rest in the desk's order. All channels: the Mixer page (leave Stage mode, F5).", iw / 6), c.dim);

        // the channels, in two columns
        const int perCol = juce::jmax (1, (footY - 6 - yy) / 27), colW = (iw - 12) / 2;
        shownRows = juce::jmin ((int) order.size(), perCol * 2);
        row = juce::jmin (row, shownRows);
        for (int i = 0; i < shownRows; ++i)
        {
            const int strip = order[(size_t) i], col = i / perCol, k = i % perCol;
            const int colour = m.stripColour (strip);
            const auto col0 = colour > 0 ? deskColour (colour) : juce::Colour();
            rowOf (id ("stagerow", strip), i + 1, ix + col * (colW + 12), yy + k * 27, colW, colour > 0 ? c.real (col0) : c.line, m.stripName (strip), m.level (mix, strip), m.muted (mix, strip), false,
                   [this, i] { row = i + 1; nudge (-1); }, [this, i] { row = i + 1; nudge (+1); },
                   [this, i, strip] { row = i + 1; app->mixer.setMuted (mix, strip, ! app->mixer.muted (mix, strip)); }, id ("stagerow", strip));
        }
    }

    //==============================================================================
    void setLocked (bool l)
    {
        if (locked == l) return;
        locked = l;
    }

    void leave()
    {
        if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->leaveStage) hooks->leaveStage();
        else if (processor.appHooks == nullptr) front.toggleStage();   // (the plugin: its window goes back into REAPER's)
    }

    Banner bannerNow()
    {
        if (app == nullptr)   // (the plugin: REAPER plays; what Hedron noticed there)
        {
            if (const auto warning = processor.getStageWarning(); warning.isNotEmpty()) return { warning, {}, 2 };
            return {};
        }
        auto& session = *app;
        auto& e = session.engine;
        const auto wanted = e.wantedDevice();
        const bool sound = e.soundRunning(), right = e.onWantedDevice();
        const double now = msNow();
        const auto name = wanted.isNotEmpty() ? wanted : e.deviceName();
        if (sound && right && ! hadSound) backSince = now;
        hadSound = sound && right;
        if (name.isNotEmpty()) soundWas = name;

        if (! sound)
            return wanted.isNotEmpty() ? Banner { "No sound: \"" + wanted + "\" isn't there", "Plug it back in: Hedron goes on by itself. The lights keep running.", 1 }
                                       : Banner { "No sound: no audio interface is open", "Stop, leave Stage mode and open Setup. The lights keep running.", 1 };
        if (! right)
            return { "Sound is on \"" + e.deviceName() + "\": \"" + wanted + "\" isn't there", "Plug it back in: Hedron goes back by itself.", 1 };
        if (backSince > 0.0 && now - backSince < 3000.0)
            return { "\"" + soundWas + "\" is back.", {}, 3 };

        // a device a MIDI track sends to that isn't there
        juce::StringArray gone, tracks;
        for (const auto& t : session.set().tracks)
            if (t.kind == SetTrack::Kind::Midi && ! t.muted && t.midiDevice.isNotEmpty() && e.connectedOutput (t.midiDevice).isEmpty())
            {
                gone.addIfNotAlreadyThere ("\"" + t.midiDevice + "\"");
                tracks.add (t.name);
            }
        if (! gone.isEmpty())
            return { gone.joinIntoString (", ") + (gone.size() == 1 ? " isn't connected" : " aren't connected"),
                     tracks.joinIntoString (", ") + (tracks.size() == 1 ? " gets nothing. " : " get nothing. ") + "The set plays on.", 1 };
        if (const auto notice = session.stageNotice(); notice.isNotEmpty()) return { notice, {}, 2 };
        if (const auto warning = processor.getStageWarning(); warning.isNotEmpty()) return { warning, {}, 2 };
        // the place's own interface isn't the one that plays: said last, it can stay for a whole evening and mustn't
        // hide what is said for a moment
        if (session.placeAway().isNotEmpty())
            return { "\"" + session.layout().deviceName + "\" isn't connected: playing on \"" + e.deviceName() + "\" for now",
                     "Hedron switches when it's plugged in and the set stands still.", 2 };
        return {};
    }

    std::vector<Dot> dotsNow()
    {
        std::vector<Dot> d;
        if (app == nullptr)   // (the plugin: the lights' output only)
        {
            const auto out = processor.readShow ([] (const sl::Show& sh) { return sh.output; });
            d.push_back (out.mode == sl::OutputMode::Off ? Dot { "Lights off", 2 } : Dot { "Lights", processor.isOutputHealthy() ? 0 : 1 });
            return d;
        }
        auto& session = *app;
        auto& e = session.engine;
        {
            const auto wanted = e.wantedDevice();
            const auto name = wanted.isNotEmpty() ? wanted : e.deviceName();
            d.push_back ({ name.isNotEmpty() ? name : juce::String ("No audio interface"), e.soundRunning() && e.onWantedDevice() ? 0 : 1 });
        }
        for (const auto& t : session.set().tracks)
            if (t.kind == SetTrack::Kind::Midi && ! t.muted)
            {
                // "Midi In Helix Jan" is "Helix Jan" on a small dot
                auto name = t.name.trim();
                for (const auto* lead : { "Midi In ", "MIDI In ", "Midi in ", "MIDI " })
                    if (name.startsWith (lead) && name.length() > (int) std::strlen (lead)) { name = name.substring ((int) std::strlen (lead)); break; }
                const bool there = t.midiDevice.isNotEmpty() && e.connectedOutput (t.midiDevice).isNotEmpty();
                d.push_back ({ name + (t.midiDevice.isEmpty() ? " (no device)" : ""), there ? 0 : 1 });
            }
        {
            const auto out = processor.readShow ([] (const sl::Show& sh) { return sh.output; });
            if (out.mode == sl::OutputMode::Off) d.push_back ({ "Lights off", 2 });
            else if (out.mode == sl::OutputMode::MidiPluginOut)
                d.push_back ({ "Lights", e.lightsDevice().isNotEmpty() && e.connectedOutput (e.lightsDevice()).isNotEmpty() ? 0 : 1 });
            else
                d.push_back ({ "Lights", processor.isOutputHealthy() ? 0 : 1 });
        }
        if (const auto map = e.controlMap(); map.input.isNotEmpty())
        {
            const bool there = e.controlInputNow().isNotEmpty();
            const double seen = e.controlSeenMs();
            d.push_back ({ "Foot switch", there ? 0 : 1, there && seen > 0.0 && msNow() - seen < 300.0 });
        }
        return d;
    }

    /** For the scripted click-through: what the screen says. */
    void tell (const StageView& view)
    {
        if (app == nullptr) return;   // (the app's scripts read it)
        auto& session = *app;
        auto& says = session.stageSays;
        says.banner = banner.text;
        says.then = view.next < 0 ? juce::String ("the end of the set")
                  : juce::String (view.next + 1) + " " + view.nextName + ": " + (view.nextWaits ? juce::String ("waits for PLAY") : "starts by itself in " + clockText (view.nextIn));
        says.locked = locked;
        says.rec = session.recState() == AppSession::Rec::Off ? juce::String ("off") : session.recText();
        says.lockOffered = lockOffer;
        juce::StringArray dotText;
        for (const auto& d : dots) dotText.add (d.name + (d.state == 0 ? " ok" : d.state == 1 ? " BAD" : " off"));
        says.dots = dotText.joinIntoString (", ");
        says.mixes = mixesOn ? session.mixer.mixName (mix) : juce::String ("closed");
        says.mixRow = mixesOn ? rowText() : juce::String();
    }

    bool locked = false, mixesOn = false, lockOffer = false, hadSound = true;
    double playingSince = 0.0, bannerAt = 0.0, backSince = 0.0;
    juce::String soundWas;
    Banner banner;
    std::vector<Dot> dots;
    std::map<std::string, Hold> holds;
    // MIXES
    static inline int lastMix = -1;   // the mix it opened on last time (while Hedron runs)
    int mix = 0, row = 0, shownRows = 0;
    std::vector<int> order;
};

std::unique_ptr<Page> makeStagePage (Frontend& f) { return std::make_unique<StagePage> (f); }

}
