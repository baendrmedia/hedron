#include "TubePages.h"
#include "TubeSheetsSetup.h"
#include "TubeStageWindow.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "KeyText.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    const char* const tabNames[Frontend::numTabs] = { "Set", "Show", "Timeline", "Lights", "Mixer", "Help", "Settings" };
}

Page::Page (Frontend& f) : front (f), host (f.host), app (f.app), processor (f.processor), look (f.look) {}

Frontend::Frontend (Host& h, HedronProcessor& p, Look& l) : host (h), app (h.session()), processor (p), look (l)
{
    // the Set and the Mixer are the app's own set's (REAPER has them in the plugin)
    if (app != nullptr) pages[tabSet] = makeSetPage (*this);
    pages[tabShow] = makeShowPage (*this);
    pages[tabTimeline] = makeTimelinePage (*this);
    pages[tabLights] = makeLightsPage (*this);
    if (app != nullptr) pages[tabMixer] = makeMixerPage (*this);
    pages[tabHelp] = makeHelpPage (*this);
    pages[tabSettings] = makeSettingsPage (*this);
    stagePage = makeStagePage (*this);
    if (app != nullptr)
    {
        sessionSheets = std::make_unique<SessionSheets> (*this);
        songSheets = takeOverSongSheets (*this);
    }
    else tab = tabShow;
    updater->check (true);   // quietly, once per session: a newer build shows as Update in the header
}

Frontend::~Frontend() = default;

void Frontend::setStageOut (bool out)
{
    if (out == stageOut()) return;
    if (! out) { stageWindow = nullptr; return; }
    std::weak_ptr<bool> here = alive;
    stageWindow = std::make_unique<StageWindow> (processor, look, [this, here] { if (! here.expired()) setStageOut (false); });
}

const char* Frontend::tabName (int t) { return juce::isPositiveAndBelow (t, (int) numTabs) ? tabNames[t] : ""; }
void Frontend::setTab (int t) { t = juce::jlimit (0, (int) numTabs - 1, t); if (hasTab (t)) tab = t; }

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
    if (n >= 0) { if (hasTab (n)) tab = n; return true; }   // (the plugin has no Set and no Mixer: F1 and F5 do nothing there)
    if (pages[tab] != nullptr && pages[tab]->keyPressed (k)) return true;
    // Esc leaves Full (the plugin's; the app's window does it itself)
    if (code == juce::KeyPress::escapeKey && app == nullptr && isFullScreen && isFullScreen() && onFullScreen) { onFullScreen(); return true; }
    return false;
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
    stageAsk = {};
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
    if (dropHover && sheet == nullptr)
    {
        u.s.frame (x0 - 3, y0 - 9, w + 6, h + 12, u.c.acc, 4, true);
        if (const auto t = pages[tab]->dropText(); t.isNotEmpty())
        {
            const int tw = t.length() * 6 + 12, tx = x0 + (w - tw) / 2, tyy = y0 + h / 2 - 9;
            u.s.block (tx, tyy, tw, 18, u.c.bg, 4);
            u.s.frame (tx, tyy, tw, 18, u.c.acc, 4);
            u.tx (tx + 6, tyy + 3, t, u.c.hi);
        }
    }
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
            width = juce::jlimit (300, 540, juce::jmax (bw + 24, 12 + juce::jmin (textWidth (text), 420) + 12));
            height = 12 + 6 + juce::jmax (12, (textWidth (text) / juce::jmax (60, width - 24) + 1 + text.retainCharacters ("\n").length()) * 12) + 12 + 18 + 12;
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
            height = 12 + 6 + (text.isEmpty() ? 0 : (textWidth (text) / (width - 24) + 1) * 12 + 6) + 18 + 12 + 18 + 12;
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
    const float a = u.still || u.calm ? 0.6f : (float) std::fmod (u.now * 0.9, juce::MathConstants<double>::twoPi), ca = std::cos (a), sa = std::sin (a), cb = std::cos (0.38f), sb = std::sin (0.38f), R = 9.4f;
    struct P { float x, y, z; } pt[6];
    for (int i = 0; i < 6; ++i)
    {
        const float rx = v[i].x * ca + v[i].z * sa, rz = v[i].z * ca - v[i].x * sa;
        pt[i] = { (float) x + 10.0f + rx * R, (float) y + 10.0f - (v[i].y * cb - rz * sb) * R, v[i].y * sb + rz * cb };
    }
    struct E { int a, b; float z; };
    std::vector<E> edges;
    for (int i = 0; i < 4; ++i) { edges.push_back ({ 0, 2 + i, 0 }); edges.push_back ({ 1, 2 + i, 0 }); edges.push_back ({ 2 + i, 2 + (i + 1) % 4, 0 }); }
    for (auto& e : edges) e.z = pt[e.a].z + pt[e.b].z;
    std::sort (edges.begin(), edges.end(), [] (const E& p, const E& q) { return p.z < q.z; });   // far ones first
    for (const auto& e : edges) u.s.lineFine (pt[e.a].x, pt[e.a].y, pt[e.b].x, pt[e.b].y, e.z < -0.25f ? u.c.line : e.z < 0.6f ? u.c.ink : u.c.hi);
}

//==============================================================================
int Frontend::lightsControls (Ui& u, int r, int y, bool narrow, bool inert)
{
    auto& s = u.s; const auto& c = u.c;
    // right to left: the switch that kills them, their master level as a bar to drag, the output's dot
    const bool dark = host.blackout();
    {
        BtnOpts o; o.icon = "blackout"; o.on = dark; o.fill = c.badsel; o.fillHi = c.badhi; o.onText = c.white; o.text = c.bad;
        if (! inert) o.act = [this, dark] { host.setBlackout (! dark); };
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
        auto& out = u.region ("lightsout", r - 3, y, 12, 18);
        out.tip = juce::String (processor.isOutputHealthy() ? "The lights' output is there" : "The lights' output is not there") + (inert ? "" : ". Click: the Lights page, where it's picked");
        if (! inert) out.click = [this] { setTab (tabLights); };
    }
    return r;
}

void Frontend::header (Ui& u)
{
    auto& s = u.s; const auto& c = u.c;
    const int y = 6; const bool narrow = W < 800;
    int x = 6;
    logo (u, x, y + 1); x += 27;
    x += 12 + s.text (bigFont(), x, y, "HEDRON", c.hi);
    int r = lightsControls (u, W - 6, y + 3, narrow, false);
    const bool dark = host.blackout();

    // the gig check: looked at once a second (it reads the disk)
    if (const double now = juce::Time::getMillisecondCounterHiRes(); app != nullptr && now - gigAt > 1000.0)
    {
        auto& session = *app;
        gigAt = now;
        session.checkShowLater();   // (brings looksDirty up to date on its own thread: writing the whole show out took 50 ms)
        const auto items = session.gigCheck();
        gigCount = gigProblems (items);
        gigState = songsOf (session.set()).empty() && gigCount == 0 ? 0 : gigAllGood (items) ? 1 : gigCount > 0 ? 3 : 2;
    }
    // Stage mode and Check gig: words first, shorter words when the window is small, the signs alone last;
    // the set's name has what is left
    const juce::String count = gigState == 3 ? ": " + juce::String (gigCount) : juce::String();
    const juce::String labels[3][2] = { { "Stage mode", "Check gig" + count }, { "Stage", "Check" + count }, { {}, {} } };
    int level = narrow ? 1 : 0;
    auto widthOf = [&] (int l) { int all = 6 + Ui::btnW ({}); for (const auto& t : labels[l]) all += 6 + Ui::btnW (t); return all; };
    while (level < 2 && (r - widthOf (level) - 6 - x - 15) / 6 - 1 < 8) ++level;
    {
        // the other theme in one click (the Settings page has the rest)
        BtnOpts o; o.icon = "theme"; o.act = [this] { if (onLook) onLook (! plainLook()); };
        o.tip = plainLook() ? "Switch to Terminal: Hedron as an old computer's screen (the Settings page, F7, has more)" : "Switch to Plain: smooth letters and shapes, no effects (the Settings page, F7, has more)";
        r -= 6 + Ui::btnW ({}); u.btn ("theme", r, y + 3, {}, o);
    }
    {
        BtnOpts o; o.icon = "stage"; o.act = [this] { toggleStage(); };
        o.tip = "Stage mode: the set big, for the gig (F12 or " + keys::stage() + ")";
        r -= 6 + Ui::btnW (labels[level][0]); u.btn ("stagemode", r, y + 3, labels[level][0], o);
    }
    {
        if (app != nullptr) {   // (the app's: its own set, audio and devices)
        BtnOpts o; o.icon = gigState == 3 ? "warn" : "check";
        o.text = gigState == 3 ? c.bad : gigState == 2 ? c.hot : gigState == 1 ? c.ok : 0;
        o.act = [this] { openGigCheck (*this, false); };
        o.tip = gigState == 3 ? "Check that everything is ready for the gig: " + juce::String (gigCount) + (gigCount == 1 ? " thing won't work if you play now" : " things won't work if you play now")
              : gigState == 1 ? juce::String ("Check that everything is ready for the gig: all good") : juce::String ("Check that everything is ready for the gig");
        r -= 6 + Ui::btnW (labels[level][1]); u.btn ("gig", r, y + 3, labels[level][1], o);
        }
    }
    // what has to be seen on every page: no sound, a take that records, a new version
    auto flag = [&] (const char* fid, const char* icon, const juce::String& label, bool red, std::function<void()> act, const juce::String& tipText)
    {
        const bool words = r - 6 - Ui::btnW (label) > x + 15 + 48;
        BtnOpts o; o.icon = icon; o.on = red; o.fill = c.badsel; o.fillHi = c.badhi; o.onText = c.white; o.text = c.acc; o.act = std::move (act); o.tip = tipText;
        const auto shown = words ? label : juce::String();
        r -= 6 + Ui::btnW (shown); u.btn (fid, r, y + 3, shown, o);
    };
    if (app != nullptr)
    {
        auto& session = *app;
        auto& e = session.engine;
        const auto wanted = e.wantedDevice();
        juce::String word, trouble;
        if (! e.soundRunning()) { word = "No sound"; trouble = wanted.isNotEmpty() ? "No sound: \"" + wanted + "\" isn't there" : juce::String ("No sound: no audio interface is open"); }
        else if (! e.onWantedDevice()) { word = "Other output"; trouble = "\"" + wanted + "\" isn't there: the sound comes out of \"" + e.deviceName() + "\""; }
        else if (const auto away = session.placeAway(); away.isNotEmpty()) { word = "Place"; trouble = away; }
        if (trouble.isNotEmpty())
            flag ("sound", "warn", word, true, [this] { openSetup (*this, 0); }, trouble + ". Hedron goes back to it by itself when it's there; the lights keep running. Click: Setup");
    }
    if (const auto rec = app != nullptr ? app->recState() : sl::app::AppSession::Rec::Off; rec != sl::app::AppSession::Rec::Off)
    {
        auto& session = *app;
        const bool going = rec == sl::app::AppSession::Rec::Recording;
        flag ("reclamp", "rec", session.recText(), going, [this] { toggleStage(); },
              (going ? "A take is recording: it ends in Stage mode (R) or with the foot switch. " : "REC is ready: PLAY starts recording. ") + session.recDetail());
    }
    if (updater->updateAvailable())
        flag ("update", "down", "Update", false, [this] { setTab (tabHelp); }, "Build " + juce::String (updater->getLatestBuild()) + " of Hedron is out: the Help page has what's new and the Update button");
    const int room = (r - 6 - x - 15) / 6 - 1;   // characters left for the set's name
    if (room >= 3)
    {
        u.icon ("folder", x, y + 7, c.dim);
        const int used = u.tx (x + 15, y + 6, Ui::fit (host.setName(), room), c.hi);
        if (host.looksDirty()) u.tx (x + 15 + used, y + 6, "*", c.ink);   // (isDirty writes the whole show: once a second, below)
        if (app == nullptr)
        {
            // the plugin: the set is REAPER's project, the light show is saved in it; this moves the show to another project
            auto& rg = u.region ("lightshowfile", x - 2, y + 3, 15 + used + 4, 18);
            rg.tip = "The light show is saved in the REAPER project. Click: load a light show (.hedron), or save this one for another project";
            const int mx = x, my = y + 21;
            rg.click = [this, &u, mx, my]
            {
                std::vector<MenuItem> m;
                MenuItem a; a.label = "Load a light show..."; a.icon = "open"; a.act = [this] { host.loadLightShow (*this); };
                a.tip = "Looks, pads, parts and the rig from a .hedron file into this project";
                MenuItem b; b.label = "Save the light show..."; b.icon = "folder"; b.act = [this] { host.saveLightShow (*this); };
                b.tip = "This project's looks, pads, parts and rig as a .hedron file, for another project";
                m.push_back (a); m.push_back (b);
                u.menu (std::move (m), mx, my, 160);
            };
        }
    }
    s.hline (6, 35, W - 12, dark ? c.bad : c.line);
}

//==============================================================================
void Frontend::footer (Ui& u, int ty, int fy)
{
    auto& s = u.s; const auto& c = u.c;
    const auto songs = host.songs();
    const bool playing = host.isPlaying();
    const double pos = host.position();
    const auto view = host.stageView();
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
        else if (plainLook()) s.tri (x + 10, ty + 7, 12, 16, col);
        else s.tri (x + 10, ty + 7, 9, 17, col);
        auto& reg = u.region ("play", x, ty, 30, 30);
        reg.click = [this] { host.togglePause(); };
        reg.tip = juce::String (playing ? "Stop" : "Play") + " (Space)";
        x += 36;
    }
    auto key = [&] (const char* kid, const char* ic, std::function<void()> act, const juce::String& t, int gap)
    {
        BtnOpts o; o.icon = ic; o.act = std::move (act); o.tip = t;
        x += u.btn (kid, x, by, {}, o) + gap;
    };
    key ("songprev", "prevsong", [this] { host.stepSong (-1); }, "Go to the song before (Left, Page Up)", 3);
    key ("songnext", "nextsong", [this] { host.stepSong (1); }, "Go to the next song (Right, Page Down)", 6);
    key ("partprev", "left", [this] { host.stepPart (-1); }, "Go to the part before (Up)", 3);
    key ("partnext", "right", [this] { host.stepPart (1); }, "Go to the next part (Down)", 12);

    s.text (bigFont(), x, ty + 3, clockText (pos), playing ? c.run : c.hi); x += 84 + 12;
    juce::String barNow = "-", bpm = "-";
    int beat = -1;
    if (juce::isPositiveAndBelow (cur, (int) songs.size()))
    {
        barNow = host.barAt (songs[(size_t) cur].start, pos);
        if (barNow.isEmpty()) barNow = "-";
        if (const double b = host.bpmAt (pos); b > 0.0) bpm = juce::String (juce::roundToInt (b));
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
        const int showSong = host.showSong (cur), shownPart = processor.getShownSong() == showSong ? processor.getShownPart() : -1;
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
        // a click or a drag along it goes there (playing, it plays on from there)
        if (view.barTo > view.barFrom)
        {
            auto& bar = u.region ("songbar", x, ty + 16, w, 14);
            auto go = [this, x, w, from = view.barFrom, to = view.barTo] (const Pointer& m, const juce::ModifierKeys&)
            {
                host.seek (from + juce::jlimit (0.0, 1.0, (double) (m.x - x) / (double) juce::jmax (1, w - 2)) * (to - from));
            };
            bar.down = go; bar.drag = go; bar.cursor = Region::ew;
            bar.tip = "Click or drag along the song to go there";
        }
    }

    x = 6;
    for (int i = 0; i < numTabs; ++i)
    {
        if (! hasTab (i)) continue;   // (the plugin: no Set, no Mixer)
        const juce::String name (tabNames[i]);
        const bool on = tab == i;
        const auto kid = id ("tab", i);
        const bool over = u.hot (kid);
        const int tw = 6 + 12 + 6 + juce::jmax (textWidth (name), 36) + 6;
        s.block (x, fy, tw, 18, on ? (over ? c.selhi : c.sel) : over ? c.line : c.faint, 1);
        u.tx (x + 6, fy + 3, "F" + juce::String (i + 1), on ? c.on : c.dim);
        u.tx (x + 24, fy + 3, name, on ? c.on : over ? c.hi : c.ink);
        auto& reg = u.region (kid, x, fy, tw, 18);
        reg.click = [this, i] { tab = i; }; reg.on = on;
        reg.tip = "The " + name + " page";
        x += tw + 6;
    }
    // full screen at the right end of the tabs: the window over the whole screen,
    // the page as it is (Stage mode is the gig's), and back
    int right = W - 6;
    if (onFullScreen)
    {
        const bool full = isFullScreen && isFullScreen();
        BtnOpts o; o.icon = full ? "fullin" : "fullout"; o.on = full; o.act = [this] { onFullScreen(); };
        o.tip = full ? "Back to the window as it was (Esc, F11)" : "Full screen: the window over the whole screen, this page as it is (F11; Stage mode is the gig's: F12)";
        right -= Ui::btnW ({});
        u.btn ("fullscreen", right, fy, {}, o);
        right -= 6;
    }
    const juce::String hint = u.tip.isNotEmpty() ? u.tip : app != nullptr && app->collecting() ? app->collectLine() : juce::String ("Space: play / stop   Left / Right: song   Up / Down: part");
    if (right - x > 60)
    {
        const auto shown = Ui::fit (hint, (right - 6 - x) / 6);
        u.txr (right, fy + 3, shown, u.tip.isNotEmpty() ? c.ink : c.dim);
        if (u.tip.isNotEmpty() && shown != hint) u.tipCut = u.tip;   // the whole of it by the pointer (Ui::tipBox)
    }
    else if (u.tip.isNotEmpty()) u.tipCut = u.tip;
}

//==============================================================================
void Frontend::songRow (Ui& u, int i, int x, int y, int w, bool wide)
{
    const auto& c = u.c;
    const auto songs = host.songs();
    if (! juce::isPositiveAndBelow (i, (int) songs.size())) return;
    const auto& sg = songs[(size_t) i];
    const bool cur = i == host.currentSong(), playing = host.isPlaying();
    const bool on = u.bar (id ("song", i), x, y, w, cur, [this, i] { host.goToSong (i); }, "Go to " + sg.name + (app == nullptr ? juce::String (" (right-click: rename, delete)") : juce::String()));
    if (app == nullptr)
        if (auto* r = u.lastRegion())
            r->context = [this, &u, i]
            {
                // the plugin's songs are REAPER's regions: renamed and deleted with them
                std::vector<MenuItem> m;
                MenuItem a; a.label = "Rename..."; a.icon = "pencil"; a.act = [this, i] { host.renameSong (*this, i); }; a.tip = "The song's name, and its region's in REAPER";
                MenuItem b; b.label = "Delete song..."; b.icon = "trash"; b.act = [this, i] { host.deleteSong (*this, i); }; b.tip = "Takes the song out, and its region in REAPER (asked first)";
                m.push_back (a); m.push_back (b);
                u.menu (std::move (m), u.mouse.x - 6, u.mouse.y + 6, 0, 12);
            };
    const auto go = id ("songgo", i);
    const Px col = on ? c.on : c.ink, d = on ? c.on : c.dim;
    u.playSign (x, y, u.hot (go) ? c.hi : col, cur && playing);
    auto& reg = u.region (go, x, y, 12, 12);
    reg.click = [this, i, cur, playing] { if (cur && playing) host.togglePause(); else host.goToSong (i, true); };
    reg.tip = juce::String (cur && playing ? "Stop " : "Play ") + sg.name;
    u.tx (x + 15, y, two (i + 1), d);
    const int n = (w - 33) / 6 - (wide ? 12 : 6);
    u.tx (x + 33, y, Ui::fit (sg.name, n), col);
    const double len = sg.end - sg.start;
    const double bpmThere = host.bpmAt (sg.start + 0.01);
    if (wide) { if (bpmThere > 0.0) u.txr (x + w - 3 - 7 * 6, y, juce::String (juce::roundToInt (bpmThere)), on ? c.on : c.num); u.txr (x + w - 3, y, timeText (len), on ? c.on : c.num); }
    else u.txr (x + w - 3, y, timeText (len), on ? c.on : c.num);
}

//==============================================================================
void Frontend::stage (Ui& u, int x, int y, int w, int h)
{
    stage (u, x, y, w, h, {}, nullptr, false);
}

void Frontend::stage (Ui& u, int x, int y, int w, int h, const std::vector<int>& picked, std::function<void (const std::vector<int>&)> pick)
{
    stage (u, x, y, w, h, picked, std::move (pick), true);
}

void Frontend::stage (Ui& u, int x, int y, int w, int h, const std::vector<int>& picked, std::function<void (const std::vector<int>&)> pick, bool picks)
{
    if (w < 8 || h < 8) return;
    stageAsk = {};
    stageAsk.on = true; stageAsk.x = x; stageAsk.y = y; stageAsk.w = w; stageAsk.h = h;
    stageAsk.closeUp = std::exchange (stageCloseUp, false);
    stageAsk.picks = picks; stageAsk.picked = picked; stageAsk.pick = std::move (pick);
    if (drawStage) drawStage (u, stageAsk);
}

}
