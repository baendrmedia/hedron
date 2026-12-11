#include "TubePages.h"
#include "TubeSheetsSetup.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "LookPreview.h"
#include "KeyText.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    const char* const tabNames[Frontend::numTabs] = { "Set", "Show", "Timeline", "Lights", "Mixer", "Help", "Settings" };
}

Page::Page (Frontend& f) : front (f), session (f.session), processor (f.processor), look (f.look) {}

Frontend::Frontend (AppSession& s, HedronProcessor& p, Look& l) : session (s), processor (p), look (l)
{
    pages[tabSet] = makeSetPage (*this);
    pages[tabShow] = makeShowPage (*this);
    pages[tabTimeline] = makeTimelinePage (*this);
    pages[tabLights] = makeLightsPage (*this);
    pages[tabMixer] = makeMixerPage (*this);
    pages[tabHelp] = makeHelpPage (*this);
    pages[tabSettings] = makeSettingsPage (*this);
    stagePage = makeStagePage (*this);
    sessionSheets = std::make_unique<SessionSheets> (*this);
    songSheets = takeOverSongSheets (*this);
}

Frontend::~Frontend() = default;

const char* Frontend::tabName (int t) { return juce::isPositiveAndBelow (t, (int) numTabs) ? tabNames[t] : ""; }
void Frontend::setTab (int t) { tab = juce::jlimit (0, (int) numTabs - 1, t); }

bool Frontend::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    if (sheet != nullptr)
    {
        // a sheet is up: the keys are its own, Esc closes it, and nothing under it hears any
        if (sheet->keyPressed (k)) return true;
        if (code == juce::KeyPress::escapeKey && sheet->closable) closeSheet();
        return true;
    }
    // F12 (and its second key) brings Stage mode up and takes it away, by the app's rules
    if (code == juce::KeyPress::F12Key || keys::isStageKey (k)) { toggleStage(); return true; }
    // Stage mode has every other key while it is up (the tabs' keys and Cmd+S too: no file dialog over a show)
    if (stageOn) return stagePage != nullptr && stagePage->keyPressed (k);
    int n = -1;
    if (code >= juce::KeyPress::F1Key && code < juce::KeyPress::F1Key + numTabs && ! k.getModifiers().isAnyModifierKeyDown()) n = code - juce::KeyPress::F1Key;
    else if (k.getModifiers().isCommandDown() && code >= '1' && code < '1' + numTabs) n = code - '1';
    if (n >= 0) { tab = n; return true; }
    return pages[tab] != nullptr && pages[tab]->keyPressed (k);
}

//==============================================================================
void Frontend::draw (Ui& u)
{
    // sheets come and go here, between two frames
    // (one that keeps itself under the next waits there, and is back when that one is closed)
    if (sheetClosing)
    {
        sheetClosing = false;
        if (sheet != nullptr)
        {
            sheet->closed(); sheet = nullptr;
            if (! below.empty()) { sheet = std::move (below.back()); below.pop_back(); }
        }
    }
    if (nextSheet != nullptr)
    {
        if (sheet != nullptr && (nextSheet->onTop || (sheet->keepUnder && ! nextSheet->keepUnder))) below.push_back (std::move (sheet));
        else if (sheet != nullptr) sheet->closed();
        sheet = std::move (nextSheet);
    }

    W = u.s.W; H = u.s.H;
    if (stageOn && stagePage != nullptr)
    {
        stagePage->draw (u, 0, 0, W, H);
        if (sheet != nullptr) drawSheet (u);
        return;
    }
    const int fy = H - 24, ty = fy - 36, y0 = 48, h = ty - 13 - y0, x0 = 6, w = W - 12;
    tab = juce::jlimit (0, (int) numTabs - 1, tab);
    if (tab != shownTab) { shownTab = tab; pages[tab]->shown(); }
    header (u);
    u.s.clip (0, y0 - 12, W, h + 12);
    pages[tab]->draw (u, x0, y0, w, h);
    u.s.unclip();
    footer (u, ty, fy);
    if (sheet != nullptr) drawSheet (u);
}

void Frontend::setStageMode (bool on)
{
    if (on == stageOn) return;
    stageOn = on;
    if (on && stagePage != nullptr) stagePage->shown();
    if (! on) shownTab = -1;   // (the page that was on is shown again)
}

//==============================================================================
// sheets

void Frontend::open (std::unique_ptr<Sheet> s) { nextSheet = std::move (s); }
void Frontend::closeSheet() { if (nextSheet != nullptr) nextSheet = nullptr; else sheetClosing = true; }
juce::String Frontend::sheetTitle() const { return nextSheet != nullptr ? nextSheet->title : sheet != nullptr && ! sheetClosing ? sheet->title : juce::String(); }

void Frontend::drawSheet (Ui& u)
{
    u.modal();
    const int w = juce::jmin (W - 12, sheet->width), h = juce::jmin (H - 24, sheet->height), x = (W - w) / 2, y = juce::jmax (12, (H - h) / 2);
    u.s.block (x, y, w, h, u.c.bg, 4);
    std::vector<PaneTab> tabs;
    if (sheet->closable)
    {
        PaneTab t; t.id = "sheetclose"; t.icon = "close"; t.label = "Close"; t.tip = "Close this (Esc)"; t.act = [this] { closeSheet(); };
        tabs.push_back (t);
    }
    u.s.frame (x, y, w, h, u.c.dim, 4);
    // (a tall sheet's title and Close tab stand over the header: clear the strip behind them)
    u.s.fill (x, y - 6, w, 6, u.c.bg);
    const auto p = u.pane (x, y, w, h, sheet->title, {}, tabs);
    u.s.clip (p.x, p.y, p.w, p.h);
    sheet->draw (u, p.x, p.y, p.w, p.h);
    u.s.unclip();
}

namespace
{
    /** A question, or something to read: text and a row of buttons. */
    struct AskSheet final : Sheet
    {
        Frontend& front;
        juce::String text;
        std::vector<Answer> answers;
        AskSheet (Frontend& f, const juce::String& t, const juce::String& words, std::vector<Answer> a) : front (f), text (words), answers (std::move (a))
        {
            title = t;
            int bw = 0; for (const auto& an : answers) bw += Ui::btnW (an.label) + 6;
            width = juce::jlimit (300, 540, juce::jmax (bw + 24, 12 + juce::jmin (text.length(), 70) * 6 + 12));
            height = 12 + 6 + juce::jmax (12, ((text.length() * 6) / juce::jmax (60, width - 24) + 1 + text.retainCharacters ("\n").length()) * 12) + 12 + 18 + 12;
            closable = false;
        }
        void pick (size_t i)
        {
            auto f = i < answers.size() ? answers[i].act : std::function<void()>();
            front.closeSheet();
            if (f) f();
        }
        void draw (Ui& u, int x, int y, int w, int h) override
        {
            int ty = y + 3;
            for (const auto& para : juce::StringArray::fromLines (text)) ty += juce::jmax (12, u.wrap (x + 6, ty, w - 12, para, u.c.ink));
            int bx = x + 6;
            for (size_t i = 0; i < answers.size(); ++i)
            {
                const auto& a = answers[i];
                BtnOpts o; o.icon = a.icon != nullptr ? a.icon : "check"; o.act = [this, i] { pick (i); };
                if (a.danger) o.text = u.c.bad;
                bx += u.btn ("answer" + std::to_string (i), bx, y + h - 18, a.label, o) + 6;
            }
        }
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k.getKeyCode() == juce::KeyPress::escapeKey)
            {
                size_t e = answers.size() - 1;
                for (size_t i = 0; i < answers.size(); ++i) if (answers[i].esc) e = i;
                pick (e); return true;
            }
            if (k.getKeyCode() == juce::KeyPress::returnKey && ! answers.empty() && ! answers[0].danger) { pick (0); return true; }
            return true;
        }
    };
}

void Frontend::ask (const juce::String& title, const juce::String& text, std::vector<Answer> answers)
{
    if (answers.empty()) { Answer a; a.label = "Close"; a.icon = "close"; answers.push_back (a); }
    open (std::make_unique<AskSheet> (*this, title, text, std::move (answers)));
}

void Frontend::askOver (const juce::String& title, const juce::String& text, std::vector<Answer> answers)
{
    // the same question again while it is up (the window's close button pressed twice): once is enough
    if ((nextSheet != nullptr && nextSheet->onTop && nextSheet->title == title)
        || (nextSheet == nullptr && sheet != nullptr && ! sheetClosing && sheet->onTop && sheet->title == title)) return;
    if (answers.empty()) { Answer a; a.label = "Close"; a.icon = "close"; answers.push_back (a); }
    auto s = std::make_unique<AskSheet> (*this, title, text, std::move (answers));
    s->onTop = true;
    open (std::move (s));
}

void Frontend::say (const juce::String& title, const juce::String& text) { ask (title, text, {}); }

namespace
{
    /** A line of text to give: a name, a number. */
    struct PromptSheet final : Sheet
    {
        Frontend& front;
        juce::String text, value, verb;
        std::function<void (const juce::String&)> done;
        bool started = false;
        PromptSheet (Frontend& f, const juce::String& t, const juce::String& words, const juce::String& v, std::function<void (const juce::String&)> d, const juce::String& verbText)
            : front (f), text (words), value (v), verb (verbText), done (std::move (d))
        {
            title = t;
            width = 360;
            height = 12 + 6 + (text.isEmpty() ? 0 : ((text.length() * 6) / (width - 24) + 1) * 12 + 6) + 18 + 12 + 18 + 12;
        }
        void finish (bool keep)
        {
            auto f = done; const auto v = value;
            front.closeSheet();
            if (keep && f) f (v);
        }
        void draw (Ui& u, int x, int y, int w, int h) override
        {
            int ty = y + 3;
            if (text.isNotEmpty()) ty += u.wrap (x + 6, ty, w - 12, text, u.c.ink) + 6;
            FieldOpts fo; fo.commit = [this] (const juce::String& t) { value = t; };
            fo.tip = "Type it, then Return";
            if (! started) { started = true; u.editNow ("promptfield"); }
            u.field ("promptfield", x + 6, ty, w - 12, value, fo);
            int bx = x + 6;
            BtnOpts ok; ok.icon = "check"; ok.act = [this] { finish (true); }; ok.tip = verb + " (Return)";
            bx += u.btn ("promptok", bx, y + h - 18, verb, ok) + 6;
            BtnOpts no; no.icon = "close"; no.act = [this] { finish (false); }; no.tip = "Leave it as it was (Esc)";
            u.btn ("promptcancel", bx, y + h - 18, "Cancel", no);
        }
        bool keyPressed (const juce::KeyPress& k) override
        {
            // (while the field is typed into, Return first ends the typing: it comes here once the field has let go)
            if (k.getKeyCode() == juce::KeyPress::returnKey) { finish (true); return true; }
            if (k.getKeyCode() == juce::KeyPress::escapeKey) { finish (false); return true; }
            return true;
        }
    };
}

void Frontend::prompt (const juce::String& title, const juce::String& text, const juce::String& value, std::function<void (const juce::String&)> done, const juce::String& verb)
{
    open (std::make_unique<PromptSheet> (*this, title, text, value, std::move (done), verb));
}

//==============================================================================
void Frontend::logo (Ui& u, int x, int y)   // a gem turning: an apex above and below a square girdle, 21 x 23 pixels
{
    struct V { float x, y, z; };
    V v[6] = { { 0, 1, 0 }, { 0, -1.25f, 0 }, {}, {}, {}, {} };
    for (int i = 0; i < 4; ++i) v[2 + i] = { std::cos ((float) i * juce::MathConstants<float>::halfPi), 0.2f, std::sin ((float) i * juce::MathConstants<float>::halfPi) };
    const float a = u.still ? 0.6f : (float) std::fmod (u.now * 0.9, juce::MathConstants<double>::twoPi), ca = std::cos (a), sa = std::sin (a), cb = std::cos (0.38f), sb = std::sin (0.38f), R = 9.4f;
    struct P { int x, y; float z; } pt[6];
    for (int i = 0; i < 6; ++i)
    {
        const float rx = v[i].x * ca + v[i].z * sa, rz = v[i].z * ca - v[i].x * sa;
        pt[i] = { x + 10 + juce::roundToInt (rx * R), y + 10 - juce::roundToInt ((v[i].y * cb - rz * sb) * R), v[i].y * sb + rz * cb };
    }
    struct E { int a, b; float z; };
    std::vector<E> edges;
    for (int i = 0; i < 4; ++i) { edges.push_back ({ 0, 2 + i, 0 }); edges.push_back ({ 1, 2 + i, 0 }); edges.push_back ({ 2 + i, 2 + (i + 1) % 4, 0 }); }
    for (auto& e : edges) e.z = pt[e.a].z + pt[e.b].z;
    std::sort (edges.begin(), edges.end(), [] (const E& p, const E& q) { return p.z < q.z; });   // far ones first
    for (const auto& e : edges) u.s.line (pt[e.a].x, pt[e.a].y, pt[e.b].x, pt[e.b].y, e.z < -0.25f ? u.c.line : e.z < 0.6f ? u.c.ink : u.c.hi);
}

//==============================================================================
int Frontend::lightsControls (Ui& u, int r, int y, bool narrow, bool inert)
{
    auto& s = u.s; const auto& c = u.c;
    // right to left: the switch that kills them, their master level as a bar to drag, the output's dot
    const bool dark = session.blackout();
    {
        BtnOpts o; o.icon = "blackout"; o.on = dark; o.fill = c.badsel; o.fillHi = c.badhi; o.onText = c.white; o.text = c.bad;
        if (! inert) o.act = [this, dark] { session.setBlackout (! dark); };
        o.tip = inert ? juce::String ("The mouse is locked (L unlocks it; B switches the blackout)") : dark ? juce::String ("Switch the lights back on") : juce::String ("Switch every light off, right now");
        r -= Ui::btnW ("Blackout"); u.btn ("blackout", r, y, "Blackout", o);
    }
    if (auto* master = processor.params.getParameter ("master"))
    {
        const int barW = narrow ? 96 : 132;
        r -= 3 + barW;
        const float level = master->getValue();
        const bool over = ! inert && u.hot ("master");
        const int in0 = r + 2, inW = barW - 4, fw = juce::roundToInt ((float) inW * juce::jlimit (0.0f, 1.0f, level));
        s.frame (r, y, barW, 18, over ? c.ink : c.line, 1);
        if (dark) s.dots (in0, y + 2, fw, 14, c.line); else s.fill (in0, y + 2, fw, 14, over ? c.selhi : c.sel);
        u.tx (r + 6, y + 3, "Lights", dark ? c.dim : c.on);
        u.txr (r + barW - 6, y + 3, dark ? juce::String ("dark") : juce::String (juce::roundToInt (level * 100.0f)) + "%", dark ? c.bad : c.on);
        auto& reg = u.region ("master", r, y, barW, 18);
        reg.value = level;
        if (inert) reg.tip = "How bright the lights are, all together (the mouse is locked)";
        else
        {
            auto set = [master] (float v) { master->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v)); };
            auto at = [in0, inW] (const Pointer& m) { return (float) (m.x - in0) / (float) (inW - 1); };
            reg.cursor = Region::ew; reg.tip = "How bright the lights are, all together: drag, wheel, double-click for 100%";
            reg.down = [set, at] (const Pointer& m, const juce::ModifierKeys&) { set (at (m)); };
            reg.drag = reg.down;
            reg.dbl = [set] { set (1.0f); };
            reg.wheel = [set, level] (float dy, const juce::ModifierKeys& mods) { set (level + (dy > 0 ? 1.0f : -1.0f) * (mods.isShiftDown() ? 0.004f : 0.02f)); };
        }
        r -= 12; s.fill (r, y + 6, 6, 6, dark || ! processor.isOutputHealthy() ? c.bad : c.ok);
        u.region ("lightsout", r - 3, y, 12, 18).tip = processor.isOutputHealthy() ? "The lights' output is there" : "The lights' output is not there";
    }
    return r;
}

void Frontend::header (Ui& u)
{
    auto& s = u.s; const auto& c = u.c;
    const int y = 6; const bool narrow = W < 800;
    int x = 6;
    logo (u, x, y + 1); x += 27;
    s.text (bigFont(), x, y, "HEDRON", c.hi); x += 84;
    int r = lightsControls (u, W - 6, y + 3, narrow, false);
    const bool dark = session.blackout();

    // the gig check, as the old header's GIG CHECK has it: looked at once a second (it reads the disk)
    if (const double now = juce::Time::getMillisecondCounterHiRes(); now - gigAt > 1000.0)
    {
        gigAt = now;
        const auto items = session.gigCheck();
        gigCount = gigProblems (items);
        gigState = songsOf (session.set()).empty() && gigCount == 0 ? 0 : gigAllGood (items) ? 1 : gigCount > 0 ? 3 : 2;
    }
    // Stage mode, Check gig and Leave: words first, shorter words when the window is small, the signs alone last;
    // the set's name has what is left
    const juce::String count = gigState == 3 ? ": " + juce::String (gigCount) : juce::String();
    const juce::String labels[3][3] = { { "Stage mode", "Check gig" + count, "Leave tube" }, { "Stage", "Check" + count, "Leave" }, { {}, {}, {} } };
    int level = narrow ? 1 : 0;
    auto widthOf = [&] (int l) { int all = 0; for (const auto& t : labels[l]) all += 6 + Ui::btnW (t); return all; };
    while (level < 2 && (r - widthOf (level) - 6 - x - 15) / 6 - 1 < 8) ++level;
    {
        BtnOpts o; o.icon = "stage"; o.act = [this] { toggleStage(); };
        o.tip = "Stage mode: the set big, for the gig (F12 or " + keys::stage() + ")";
        r -= 6 + Ui::btnW (labels[level][0]); u.btn ("stagemode", r, y + 3, labels[level][0], o);
    }
    {
        BtnOpts o; o.icon = gigState == 3 ? "warn" : "check";
        o.text = gigState == 3 ? c.bad : gigState == 2 ? c.hot : gigState == 1 ? c.ok : 0;
        o.act = [this] { openGigCheck (*this, false); };
        o.tip = gigState == 3 ? "Check that everything is ready for the gig: " + juce::String (gigCount) + (gigCount == 1 ? " thing won't work if you play now" : " things won't work if you play now")
              : gigState == 1 ? juce::String ("Check that everything is ready for the gig: all good") : juce::String ("Check that everything is ready for the gig");
        r -= 6 + Ui::btnW (labels[level][1]); u.btn ("gig", r, y + 3, labels[level][1], o);
    }
    {
        // the pages and dialogs that aren't in the tube yet are a click away
        BtnOpts o; o.icon = "screen"; o.act = [this] { leave(); };
        o.tip = "Go back to the interface before this one (it has the pages and dialogs that aren't here yet)";
        r -= 6 + Ui::btnW (labels[level][2]); u.btn ("leave", r, y + 3, labels[level][2], o);
    }
    const int room = (r - 6 - x - 15) / 6 - 1;   // characters left for the set's name
    if (room >= 3)
    {
        u.icon ("folder", x, y + 7, c.dim);
        const int used = u.tx (x + 15, y + 6, Ui::fit (session.setName(), room), c.hi);
        if (session.isDirty()) u.tx (x + 15 + used, y + 6, "*", c.ink);
    }
    s.hline (6, 35, W - 12, dark ? c.bad : c.line);
}

//==============================================================================
void Frontend::footer (Ui& u, int ty, int fy)
{
    auto& s = u.s; const auto& c = u.c;
    const auto& set = session.set();
    const auto songs = songsOf (set);
    const bool playing = session.isPlaying();
    const double pos = session.position();
    const auto view = session.stageView();
    const int cur = view.song;
    s.hline (6, ty - 7, W - 12, c.line);
    int x = 6; const int by = ty + 6;

    // the controls are keys with a sign only: play, twice the size of the rest (green: it will play, red: it will
    // stop), then the song before and after, then the part before and after
    {
        const bool over = u.hot ("play"), down = u.held ("play");
        const Px col = down ? c.black : c.white;
        s.block (x, ty, 30, 30, down ? c.hi : playing ? (over ? c.badhi : c.badsel) : over ? c.gohi : c.go, 4);
        if (playing) s.fill (x + 8, ty + 8, 14, 14, col);
        else for (int j = 0; j < 17; ++j) s.fill (x + 10, ty + 7 + j, juce::jmin (j, 16 - j) + 1, 1, col);
        auto& reg = u.region ("play", x, ty, 30, 30);
        reg.click = [this] { session.togglePause(); };
        reg.tip = juce::String (playing ? "Stop" : "Play") + " (Space)";
        x += 36;
    }
    auto key = [&] (const char* kid, const char* ic, std::function<void()> act, const juce::String& t, int gap)
    {
        BtnOpts o; o.icon = ic; o.act = std::move (act); o.tip = t;
        x += u.btn (kid, x, by, {}, o) + gap;
    };
    key ("songprev", "prevsong", [this] { session.stepSong (-1); }, "Go to the song before (Page Up)", 3);
    key ("songnext", "nextsong", [this] { session.stepSong (1); }, "Go to the next song (Page Down)", 6);
    key ("partprev", "left", [this] { session.stepPart (-1); }, "Go to the part before", 3);
    key ("partnext", "right", [this] { session.stepPart (1); }, "Go to the next part", 12);

    s.text (bigFont(), x, ty + 3, clockText (pos), playing ? c.run : c.hi); x += 84 + 12;
    juce::String barNow = "-", bpm = "-";
    int beat = -1;
    if (juce::isPositiveAndBelow (cur, (int) songs.size()))
    {
        barNow = barText (set.tempo, songs[(size_t) cur].start, pos);
        bpm = juce::String (juce::roundToInt (set.tempo.bpmAt (pos)));
        beat = barNow.fromLastOccurrenceOf (".", false, false).getIntValue() - 1;
    }
    u.tx (x, ty + 3, "bar", c.dim); u.tx (x, ty + 15, barNow, c.num); x += 42;
    for (int i = 0; i < 4; ++i)
    {
        if (playing && i == beat) s.fill (x + i * 9, ty + 12, 6, 6, i ? c.acc : c.hi);
        else s.frame (x + i * 9, ty + 12, 6, 6, c.line);
    }
    x += 42;
    u.tx (x, ty + 3, "BPM", c.dim); u.tx (x, ty + 15, bpm, c.num); x += 30;

    const int w = W - 6 - x;
    if (w > 60 && cur >= 0)   // what plays now, what comes next, and the song as a strip of its parts
    {
        juce::String part;
        const int showSong = session.showSong (cur), shownPart = processor.getShownSong() == showSong ? processor.getShownPart() : -1;
        processor.readShow ([&] (const sl::Show& sh)
        {
            if (juce::isPositiveAndBelow (showSong, (int) sh.songs.size()) && juce::isPositiveAndBelow (shownPart, (int) sh.songs[(size_t) showSong].parts.size()))
                part = sh.songs[(size_t) showSong].parts[(size_t) shownPart].label;
        });
        s.clip (x, ty, w, 30);
        int tx = x;
        tx += u.tx (tx, ty + 3, two (cur + 1) + " ", c.dim);
        tx += u.tx (tx, ty + 3, view.songName + "  ", c.hi);
        if (part.isNotEmpty()) { tx += u.tx (tx, ty + 3, "now ", c.dim); tx += u.tx (tx, ty + 3, part + "  ", c.hot); }
        if (view.next >= 0) { tx += u.tx (tx, ty + 3, "then ", c.dim); tx += u.tx (tx, ty + 3, view.nextName + "  ", c.ink); u.tx (tx, ty + 3, "in " + timeText (juce::jmax (0.0, view.nextIn)), c.dim); }
        s.unclip();
        // the parts: from one part change to the next
        std::vector<double> edges { 0.0 };
        for (double p : view.partStarts) if (p > edges.back() + 0.002 && p < 1.0) edges.push_back (p);
        edges.push_back (1.0);
        const double prog = juce::jlimit (0.0, 1.0, view.progress);
        for (size_t i = 0; i + 1 < edges.size(); ++i)
        {
            const int a = x + juce::roundToInt (edges[i] * (double) w), b = x + juce::roundToInt (edges[i + 1] * (double) w) - 2;
            if (b - a < 1) continue;
            if (prog >= edges[i + 1]) s.fill (a, ty + 20, b - a, 6, c.line);
            else if (prog >= edges[i]) s.fill (a, ty + 20, b - a, 6, c.acc);
            else s.frame (a, ty + 20, b - a, 6, c.line);
        }
        const int hx = x + juce::roundToInt (prog * (double) (w - 2));
        s.fill (hx - 1, ty + 17, 4, 12, c.bg); s.fill (hx, ty + 18, 2, 10, playing ? c.run : c.hi);
    }

    x = 6;
    for (int i = 0; i < numTabs; ++i)
    {
        const juce::String name (tabNames[i]);
        const bool on = tab == i;
        const auto kid = id ("tab", i);
        const bool over = u.hot (kid);
        const int tw = 6 + 12 + 6 + juce::jmax (name.length(), 6) * 6 + 6;
        s.block (x, fy, tw, 18, on ? (over ? c.selhi : c.sel) : over ? c.line : c.faint, 1);
        u.tx (x + 6, fy + 3, "F" + juce::String (i + 1), on ? c.on : c.dim);
        u.tx (x + 24, fy + 3, name, on ? c.on : over ? c.hi : c.ink);
        auto& reg = u.region (kid, x, fy, tw, 18);
        reg.click = [this, i] { tab = i; }; reg.on = on;
        reg.tip = "The " + name + " page";
        x += tw + 6;
    }
    const juce::String hint = u.tip.isNotEmpty() ? u.tip : juce::String ("Space: play / stop   PgUp / PgDn: song");
    if (W - 6 - x > 60) u.txr (W - 6, fy + 3, Ui::fit (hint, (W - 12 - x) / 6), u.tip.isNotEmpty() ? c.ink : c.dim);
}

//==============================================================================
void Frontend::songRow (Ui& u, int i, int x, int y, int w, bool wide)
{
    const auto& c = u.c;
    const auto songs = songsOf (session.set());
    if (! juce::isPositiveAndBelow (i, (int) songs.size())) return;
    const auto& sg = songs[(size_t) i];
    const bool cur = i == session.currentSong(), playing = session.isPlaying();
    const bool on = u.bar (id ("song", i), x, y, w, cur, [this, i] { session.goToSong (i); }, "Go to " + sg.name);
    const auto go = id ("songgo", i);
    const Px col = on ? c.on : c.ink, d = on ? c.on : c.dim;
    if (cur && playing) u.s.fill (x + 4, y + 4, 5, 5, col);
    else for (int k = 0; k < 7; ++k) u.s.fill (x + 5, y + 3 + k, k < 4 ? k + 1 : 7 - k, 1, u.hot (go) ? c.hi : col);
    auto& reg = u.region (go, x, y, 12, 12);
    reg.click = [this, i, cur, playing] { if (cur && playing) session.togglePause(); else session.goToSong (i, true); };
    reg.tip = juce::String (cur && playing ? "Stop " : "Play ") + sg.name;
    u.tx (x + 15, y, two (i + 1), d);
    const int n = (w - 33) / 6 - (wide ? 12 : 6);
    u.tx (x + 33, y, Ui::fit (sg.name, n), col);
    const double len = sg.end - sg.start;
    if (wide) { u.txr (x + w - 3 - 7 * 6, y, juce::String (juce::roundToInt (session.set().tempo.bpmAt (sg.start + 0.01))), on ? c.on : c.num); u.txr (x + w - 3, y, timeText (len), on ? c.on : c.num); }
    else u.txr (x + w - 3, y, timeText (len), on ? c.on : c.num);
}

//==============================================================================
void Frontend::stage (Ui& u, int x0, int y0, int w, int h)
{
    if (w < 8 || h < 8) return;
    auto& s = u.s; const auto& c = u.c;
    struct L { float x, y, r, g, b, v, angle, reach, spread; bool beam; bool bar; };
    std::vector<L> lights;
    sl::DmxFrame frame {};
    processor.getPreviewFrame (frame);
    float beamLength = 0.65f, beamWidth = 0.35f;
    processor.readShow ([&] (const sl::Show& sh)
    {
        beamLength = sh.visual.beamLength; beamWidth = sh.visual.beamWidth;
        for (const auto& f : sh.fixtures)
        {
            const auto* t = sh.typeOf (f);
            if (t == nullptr) continue;
            const auto lk = sl::lightLook (*t, f, frame, u.still ? 0.0 : u.now);
            L l { f.x, f.y, (float) lk.colour.getRed(), (float) lk.colour.getGreen(), (float) lk.colour.getBlue(), lk.intensity, lk.angle, lk.reach,
                  f.beamWidth * (t->shape == sl::FixtureShape::Wash ? 1.6f : 1.0f), lk.hasBeam && ! f.faceAudience && ! f.faceBand, t->shape == sl::FixtureShape::Bar };
            if (t->shape == sl::FixtureShape::Wash) l.reach *= 0.8f;
            lights.push_back (l);
        }
    });

    // light is ordered dither in the lights' own colors: add it up, then quantize
    const size_t need = (size_t) (w * h * 3);
    if (lum.size() < need) lum.resize (need);
    std::fill_n (lum.begin(), need, 0.0f);
    auto X = [w] (float v) { return juce::roundToInt ((float) w * (0.04f + v * 0.92f)); };
    auto Y = [h] (float v) { return juce::roundToInt ((float) h * (0.05f + v * 0.9f)); };
    const float unit = juce::jmin ((float) w, (float) h * 1.7f) / 100.0f;
    auto add = [&] (int px, int py, const L& l, float a) { const size_t i = (size_t) ((py * w + px) * 3); lum[i] += l.r * a; lum[i + 1] += l.g * a; lum[i + 2] += l.b * a; };
    for (const auto& l : lights)
    {
        if (l.v < 0.01f) continue;
        const int lx = X (l.x), ly = Y (l.y);
        if (! l.beam)
        {
            // a light that faces us: a glow around it
            const float rad = unit * 14.0f;
            for (int py = juce::jmax (0, (int) ((float) ly - rad)); py < juce::jmin (h, (int) ((float) ly + rad)); ++py)
                for (int px = juce::jmax (0, (int) ((float) lx - rad)); px < juce::jmin (w, (int) ((float) lx + rad)); ++px)
                {
                    const float d = std::hypot ((float) (px - lx), (float) (py - ly)) / rad;
                    if (d < 1.0f) add (px, py, l, (d < 0.25f ? 0.95f - d * 2.0f : 0.45f * (1.0f - (d - 0.25f) / 0.75f)) * l.v / 255.0f);
                }
            continue;
        }
        const float rad = juce::degreesToRadians (l.angle), dx = std::sin (rad), dy = std::cos (rad);
        const float len = beamLength * (float) h * l.reach, sp = len * beamWidth * l.spread * 0.5f;
        const float ex = (float) lx + dx * len, ey = (float) ly + dy * len;
        const int bx0 = juce::jmax (0, (int) std::floor (juce::jmin ((float) lx, ex - sp, ex + sp))), bx1 = juce::jmin (w, (int) std::ceil (juce::jmax ((float) lx, ex - sp, ex + sp)) + 1);
        const int by0 = juce::jmax (0, (int) std::floor (juce::jmin ((float) ly, ey - sp, ey + sp))), by1 = juce::jmin (h, (int) std::ceil (juce::jmax ((float) ly, ey - sp, ey + sp)) + 1);
        for (int py = by0; py < by1; ++py)
            for (int px = bx0; px < bx1; ++px)
            {
                const float t = ((float) (px - lx) * dx + (float) (py - ly) * dy) / juce::jmax (1.0f, len);
                if (t < 0.0f || t > 1.0f) continue;
                if (std::abs ((float) (px - lx) * -dy + (float) (py - ly) * dx) <= t * sp + 1.0f) add (px, py, l, 0.8f * l.v * (1.0f - t) / 255.0f);
            }
    }
    // the floor: the truss and the stage's edge
    s.clip (x0, y0, w, h);
    s.hline (x0 + X (0.03f), y0 + Y (0.13f), X (0.97f) - X (0.03f), c.line);
    s.line (x0 + X (0.0f), y0 + Y (0.99f), x0 + X (0.1f), y0 + Y (0.3f), c.line);
    s.hline (x0 + X (0.1f), y0 + Y (0.3f), X (0.9f) - X (0.1f), c.line);
    s.line (x0 + X (0.9f), y0 + Y (0.3f), x0 + X (1.0f), y0 + Y (0.99f), c.line);
    const int levels = 4;   // levels per color channel; the rest is pattern
    for (int py = 0; py < h; ++py)
        for (int px = 0; px < w; ++px)
        {
            const size_t i = (size_t) ((py * w + px) * 3);
            const float r = lum[i] - 0.04f, g = lum[i + 1] - 0.04f, b = lum[i + 2] - 0.04f;
            if (r <= 0.0f && g <= 0.0f && b <= 0.0f) continue;
            const float t = ((float) Screen::bayer (px, py) + 0.5f) / 16.0f;
            auto q = [&] (float v) { return v <= 0.0f ? 0 : juce::jmin (levels, (int) std::floor (juce::jmin (1.0f, v) * (float) levels + t)) * 255 / levels; };
            const int R = q (r), G = q (g), B = q (b);
            if (R + G + B > 0) s.px (x0 + px, y0 + py, c.real (R, G, B));
        }
    // the lights themselves
    const int rr = juce::jmax (2, juce::roundToInt (unit * 1.4f)), side = 2 * rr + 1;
    for (const auto& l : lights)
    {
        const int lx = x0 + X (l.x), ly = y0 + Y (l.y);
        const float k = 0.35f + 0.65f * l.v;
        const Px body = l.v > 0.02f ? c.real (juce::roundToInt (l.r * k), juce::roundToInt (l.g * k), juce::roundToInt (l.b * k)) : c.bg;
        if (l.bar) { const int bh = juce::roundToInt (unit * 12.0f); s.fill (lx - 1, ly - bh / 2, 3, bh, body); s.frame (lx - 2, ly - bh / 2 - 1, 5, bh + 2, c.line, 1); continue; }
        s.block (lx - rr, ly - rr, side, side, body, 1); s.frame (lx - rr, ly - rr, side, side, c.line, 1);
    }
    s.unclip();
}

}
