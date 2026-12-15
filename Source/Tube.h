#pragma once

#include <map>
#include <memory>

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <string>
#include <vector>

/** The tube: Hedron's interface written for a low-resolution picture tube.

    It has two looks. In the CRT look there is one framebuffer, a plain array of pixels (the window's size divided by the scale, 2 on an ordinary
    display), and everything on the screen is put into it by the few routines of Screen: single pixels, runs, boxes
    with stepped corners, dither patterns, lines and characters from a bitmap font. There is no anti-aliasing, no
    scaling and no half pixel anywhere, because there is no way to ask for one. TubeView then shows the framebuffer
    through the picture tube's shader.

    In the Plain look the same routines write down what they were asked for (Cmd) instead, and TubePlain.cpp paints
    that at the screen's full sharpness: round corners, smooth lines and signs, a real typeface. A tube pixel is then
    only a unit of length, and nothing is ever drawn as pixels. The pages are the same for both looks; what they have
    to mind is that a text is as wide as textWidth() says (not six pixels a letter), and that a round or slanted shape
    is drawn with the routine for it (tri, disc, wave), not put together from rows.

    The rules of the screen (prototypes/crt-ui/README.md has them in full):
      - The unit is 6 pixels. Text is 6 x 12 a character (the big type, 12 x 24, is for the name and the clock);
        a text row is 12 high, a button 18.
      - Lines are 1 pixel. A control's corner misses one pixel; a pane's corner is a wider step.
      - Brightness is the palette's, a handful of levels; anything in between is a dither pattern.
      - A button is a sign and a word, the sign first; one that does something says so with a verb.
    Every frame the whole screen is drawn again from the app's state, and every control leaves a region behind
    that the pointer acts on (Ui). */
namespace sl::tube
{

using Px = juce::uint32;   // 0xAARRGGBB, as juce::Image::ARGB holds it on every platform we build for

inline Px rgb (int r, int g, int b) { return 0xff000000u | (Px (juce::jlimit (0, 255, r)) << 16) | (Px (juce::jlimit (0, 255, g)) << 8) | Px (juce::jlimit (0, 255, b)); }
inline Px rgb (juce::Colour c) { return rgb (c.getRed(), c.getGreen(), c.getBlue()); }

struct Font
{
    int w = 6, h = 12, count = 0;
    const juce::uint32* codes = nullptr;
    const juce::uint16* rows = nullptr;   // count * h
    bool bold = false;                    // (Plain only)
    const juce::uint16* glyph (juce::juce_wchar code) const;
};
const Font& smallFont();
const Font& bigFont();

/** Is the Plain look on? (the theme's choice, sl::ui::isPlain()) */
bool plainLook();
/** How wide a text is in tube pixels: six a letter in the CRT look (a letter of the type `h` high is h / 2 wide),
    measured in Plain. */
int textWidth (const juce::String&, int h = 12, bool bold = false);
/** Plain's typeface for a type that is h tube pixels high, at k points a tube pixel. */
juce::Font plainFont (int h, float k, bool bold = false);
/** Has Plain its own drawing of this sign? (the tests: every sign has one) */
bool hasPlainSign (const juce::String& name);
/** The names of all the signs there are. */
std::vector<juce::String> signNames();

//==============================================================================
class Screen
{
public:
    int W = 0, H = 0;
    std::vector<Px> buf;

    void size (int w, int h);
    void clear (Px c);
    void clip (int x, int y, int w, int h);
    void unclip();

    void fill (int x, int y, int w, int h, Px c);
    void hline (int x, int y, int w, Px c) { fill (x, y, w, 1, c); }
    void vline (int x, int y, int h, Px c) { fill (x, y, 1, h, c); }
    /** Every other pixel: the dotted line and the checker. */
    void dots (int x, int y, int w, int h, Px c);
    /** Ordered dither: level 0 (nothing) to 16 (solid). */
    void pat (int x, int y, int w, int h, Px c, int level);
    /** A filled box. Corner 0: square, 1: one pixel missing (a control), 4: a pane's step. */
    void block (int x, int y, int w, int h, Px c, int corner = 0);
    /** An outline, one pixel thick. */
    void frame (int x, int y, int w, int h, Px c, int corner = 0, bool dash = false);
    /** One that stands out: so many lines inside each other (Plain: one thick line). */
    void thickFrame (int x, int y, int w, int h, Px c, int corner, int lines);
    void line (int x0, int y0, int x1, int y1, Px c);
    /** The same from between the pixels (Plain; the CRT look rounds). */
    void lineFine (float x0, float y0, float x1, float y1, Px c);
    /** Returns the width used. */
    int text (const Font&, int x, int y, const juce::String&, Px c);
    /** A solid triangle in this box, pointing right (or left, up, down: 1, 2, 3). */
    void tri (int x, int y, int w, int h, Px c, int way = 0);
    /** A sign, k times its 9 x 9. */
    void icon (const char* name, int x, int y, Px c, int k = 1);
    /** A waveform w wide around the line y: level (a, b) is the loudest sample (0..1) between two places across it, in
        tube pixels from x; quiet is the colour of silence. CRT: one column a pixel; Plain: as fine as the screen. */
    void wave (int x, int y, int w, int half, Px c, Px quiet, const std::function<float (float a, float b)>& level);
    /** A picture stretched over this box. (CRT: its pixels as they fall; Plain: smooth.) */
    void image (int x, int y, int w, int h, const std::shared_ptr<const juce::Image>&);
    /** A filled round, centred at (cx, cy), r tube pixels across from the middle (CRT: the pixels whose middles are
        inside; Plain: smooth). */
    void disc (float cx, float cy, float r, Px c);
    /** Its outline, a line thick. */
    void ring (float cx, float cy, float r, Px c);

    /** The same type k times as large, every pixel of a glyph a k x k block (Stage mode, read from a distance).
        Returns the width used. */
    int textScaled (const Font&, int x, int y, const juce::String&, Px c, int k);

    static int bayer (int x, int y);

    /** What Plain is asked to paint, in order. */
    struct Cmd
    {
        enum Type : juce::uint8 { Fill, Dots, Pat, Block, Frame, Line, Text, Icon, Tri, Wave, Picture, Disc, Ring } type = Fill;
        juce::uint8 a = 0;        // Block, Frame: the corner; Frame: + 128 dashed, + 64 thick; Pat: the level; Icon: how many times; Tri: which way; Line: 1 in sixteenths; Text: 1 bold
                                  // (Disc, Ring: x, y the middle and w the radius, in sixteenths)
        Px c = 0, c2 = 0;
        int x = 0, y = 0, w = 0, h = 0;                 // Line: w, h are the other end
        juce::Rectangle<int> clip;
        juce::String t;                                  // Text, Icon
        std::shared_ptr<const std::vector<float>> levels; // Wave: kWaveFine of them a tube pixel
        std::shared_ptr<const juce::Image> image;        // Picture
        juce::uint64 hash = 0;
    };
    static constexpr int kWaveFine = 2;
    std::vector<Cmd> cmds;

    /** What was written this frame and where (for the scripts and the tests: the screen as text). */
    struct Run { int x, y; juce::String t; };
    std::vector<Run> runs;

private:
    Cmd* rec (Cmd::Type, int x, int y, int w, int h, Px c);
    void px (int x, int y, Px c) { if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) buf[(size_t) (y * W + x)] = c; }
    int cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0;
    struct Clip { int x0, y0, x1, y1; };
    std::vector<Clip> clips;
};

//==============================================================================
/** How the monitor is set (the Settings page). Kept per computer. */
struct Look
{
    bool colour = true;                 // a color monitor (white text, color shows meaning) or a monochrome one
    juce::String phosphor { "amber" };  // the phosphor of the monochrome monitor, the theme of the color one
    bool plain = false;                 // the Plain look (kept as the app's theme, so the plugin and the app agree)
    bool crt = true;                    // the tube simulation
    int pixels = 0;                     // the screen's pixels across a tube pixel (2 to 6); 0: Auto (2, or 3 on a Retina screen)
    float contrast = 1.0f, bright = 1.0f;
    float scan = 0.5f, soft = 0.5f, grille = 0.5f, glow = 0.5f, glowSize = 0.5f, flicker = 0.5f;
    float hue = 0.08f, sat = 0.8f;      // the color of "custom"

    void load();
    void save() const;
};

struct Phosphor { const char* id; const char* name; juce::uint32 colour; const char* code; const char* theme; };
const std::vector<Phosphor>& phosphors();
juce::Colour phosphorColour (const Look&, const juce::String& id);

/** The roles a color can have on the screen. */
struct Palette
{
    Px bg, well, faint, line, dim, ink, hi, acc, num, sel, selhi, on, info, run, runhi, hot, ok;
    Px bad, badsel, badhi, go, gohi, warn, white, black;
    bool colour = true;
    juce::Colour base;

    void set (const Look&);
    /** A color from the real world (a light, a look): the color monitor shows it, the monochrome one shows how
        bright it is. */
    Px real (int r, int g, int b) const;
    Px real (juce::Colour c) const { return real (c.getRed(), c.getGreen(), c.getBlue()); }
};

//==============================================================================
struct Pointer { int x = -99, y = -99; bool on = false; };

/** What a control leaves behind for the pointer. */
struct Region
{
    std::string id;
    int x = 0, y = 0, w = 0, h = 0;
    std::function<void()> click, up, dbl;
    std::function<void (const Pointer&, const juce::ModifierKeys&)> down, drag;
    std::function<void (float deltaY, const juce::ModifierKeys&)> wheel;
    std::function<void()> context;   // the right mouse button
    juce::String tip;
    enum Cursor { arrow, ew, ns, cross } cursor = arrow;
    bool on = false;                 // a button that is lit (for the scripts)
    float value = -1.0f;             // a slider's or fader's value, 0..1 (for the scripts)
    bool anyButton = false;          // the middle and right buttons press it too (down, drag, up: the mods say which button)
    bool scriptOnly = false;         // only the scripts reach it (a page's way to a light under the stage view, which has
                                     // the real mouse): the pointer goes through it, a script aiming at it gets it
};

struct BtnOpts
{
    const char* icon = nullptr;   // a sign; none: a lamp that shows `on`
    bool on = false;
    int w = 0;
    bool dash = false;
    Px fill = 0, fillHi = 0, onText = 0, text = 0;   // 0: the usual
    std::function<void()> act, down, up;
    juce::String tip;
};

struct SliderOpts
{
    float def = 0.75f;        // double-click
    float snap = -1.0f;       // a value the handle sticks to (Shift lets it pass); under 0: none
    bool off = false;         // dim and inert
    Px colour = 0;
    juce::String tip;
    std::function<void (bool first)> began;   // a drag started (first) / a value is about to change
};

struct FieldOpts
{
    juce::String hint;            // shown dim while it is empty
    juce::String tip;
    bool off = false;
    bool numeric = false;         // digits, '.', '-', ':' and ',' only
    int maxChars = 0;             // 0: any
    int h = 18;                   // 18: a boxed field; 12: bare, in a list's row
    std::function<void (const juce::String&)> commit;   // Return, Tab or a click elsewhere (Esc: nothing)
};

struct MenuItem
{
    juce::String label;           // empty: a dividing line
    std::function<void()> act;
    const char* icon = nullptr;
    bool on = false;              // ticked
    bool off = false;             // dim and inert
    juce::String tip {};
};

struct PaneTab
{
    std::string id;
    juce::String label;
    const char* icon = nullptr;
    bool on = false, lit = false;
    std::function<void()> act;
    juce::String tip;
};

struct Box { int x = 0, y = 0, w = 0, h = 0; };

/** The controls, immediate mode: each call draws the control as the state has it and leaves its region. */
class Ui
{
public:
    Screen s;
    Palette c;
    Pointer mouse;
    juce::String tip;           // of the control under the pointer
    /** The line that shows `tip` (the bottom line) sets this when it had to cut it: the pointer resting on the
        control then shows the whole of it in a box beside the pointer (tipBox). */
    juce::String tipCut;
    double now = 0.0;           // seconds
    bool still = false;         // no animation (pictures)
    std::string scriptAim;      // the region a script aims at (TubeView::aim): it is reached even when scriptOnly

    void begin();               // before a frame's drawing
    void end();                 // after it: what the pointer is over
    void pointer();             // draws the pointer
    /** After end(): the whole tip in a box by the pointer, when the bottom line cut it and the pointer has rested on
        the control a moment. */
    void tipBox();
    bool tipBoxShown() const { return boxShown; }

    // input (TubeView)
    void pressed (const juce::ModifierKeys&);
    void moved (const juce::ModifierKeys&);
    void released();
    void doubleClicked();
    bool wheeled (float deltaY, const juce::ModifierKeys&);
    void contextPressed();                                   // the right mouse button
    /** The middle or the right button pressed: true when the region under it takes them (Region::anyButton). */
    bool otherPressed (const juce::ModifierKeys&);
    /** A key, before anything else gets it: true when a text field or an open menu used it. */
    bool keyPressed (const juce::KeyPress&);
    bool typing() const { return ! focusId.empty(); }
    const Region* regionAt (const juce::String& id) const;   // the scripts and the tests
    const Region* under() const { return pick(); }           // what the pointer would act on
    const std::vector<Region>& regions() const { return regs; }
    /** The region made last (to give it more: a right-click, say). */
    Region* lastRegion() { return regs.empty() ? nullptr : &regs.back(); }

    Region& region (const std::string& id, int x, int y, int w, int h);
    bool hot (const std::string& id) const;
    bool held (const std::string& id) const { return activeOn && activeId == id; }

    // text
    int tx (int x, int y, const juce::String& t, Px col) { return s.text (smallFont(), x, y, t, col); }
    void txr (int x, int y, const juce::String& t, Px col) { tx (x - textWidth (t), y, t, col); }
    void txc (int x, int w, int y, const juce::String& t, Px col) { tx (x + (w - textWidth (t)) / 2, y, t, col); }
    /** The text, cut off with three dots where it is wider than so many of the CRT look's letters (6 pixels each). */
    static juce::String fit (const juce::String& t, int chars);
    /** Words into lines of whole characters; returns the height used. */
    int wrap (int x, int y, int w, const juce::String& t, Px col, bool draw = true);

    // controls
    void icon (const char* name, int x, int y, Px col) { s.icon (name, x, y, col); }
    /** A sign k times as large (k x k blocks): Stage mode's big keys. */
    void iconScaled (const char* name, int x, int y, Px col, int k) { s.icon (name, x, y, col, k); }
    /** The play sign at the start of a song's row (12 high); stop: the stop sign. */
    void playSign (int x, int y, Px col, bool stop);
    static int btnW (const juce::String& label) { return label.isEmpty() ? 18 : juce::jmax (36, 12 + 15 + textWidth (label)); }
    int btn (const std::string& id, int x, int y, const juce::String& label, const BtnOpts& o = {});
    int onoff (const std::string& id, int x, int y, bool on, std::function<void()> act, const juce::String& tip);
    void slider (const std::string& id, int x, int y, int w, float value, std::function<void (float)> set, const SliderOpts& o = {});
    void fader (const std::string& id, int x, int y, int w, int h, float value, std::function<void (float)> set, bool muted, float unity, const juce::String& tip);
    void meter (int x, int y, int w, int h, float v);
    void vmeter (int x, int y, int w, int h, float v);
    Box pane (int x, int y, int w, int h, const juce::String& title, const juce::String& titleHi = {}, const std::vector<PaneTab>& tabs = {}, const juce::String& note = {}, const std::vector<PaneTab>& leftTabs = {});
    /** Scrolls by whole rows and keeps the current row in sight. draw (row, x, y, w). */
    void list (const std::string& id, int x, int y, int w, int h, int n, int rowH, const std::function<void (int, int, int, int)>& draw, int current = -1);
    /** A line of text to type into. Click it, type, Return (or Tab, or a click elsewhere) keeps it, Esc leaves it
        as it was. Returns true while it is being typed into. */
    bool field (const std::string& id, int x, int y, int w, const juce::String& value, const FieldOpts& o = {});
    /** The field with this id is typed into from the next frame on (after Add: the new thing's name). */
    void editNow (const std::string& id) { wantFocus = id; }
    void stopTyping (bool keep);
    /** A menu, on top of everything, at (x, y); anchorH: the height of what it hangs under (it goes above when
        there is no room below). It closes with a choice, a click elsewhere or Esc. */
    void menu (std::vector<MenuItem> items, int x, int y, int minW = 0, int anchorH = 0);
    bool menuOpen() const { return popup.open; }
    void closeMenu() { popup.open = false; }
    /** One of several: shows the chosen one, a click opens the list. Returns the width. */
    int choice (const std::string& id, int x, int y, int w, const juce::StringArray& items, int current, std::function<void (int)> set, const juce::String& tip = {}, bool off = false);
    /** Everything drawn so far is dimmed and out of the pointer's reach: what follows is a sheet over it. */
    void modal();
    int scrollOf (const std::string& listId) const { const auto it = scroll.find (listId); return it != scroll.end() ? it->second : 0; }
    void scrollTo (const std::string& listId, int top) { scroll[listId] = top; }
    /** The lit bar: the row that is current. Returns true when it is. */
    bool bar (const std::string& id, int x, int y, int w, bool current, std::function<void()> act, const juce::String& tip = {});

private:
    std::vector<Region> regs;
    std::string hoverId, activeId;
    juce::String boxTip;              // the cut tip the pointer rests on, since boxSince
    double boxSince = 0.0;
    bool boxShown = false;
    bool activeOn = false;
    float activeV0 = 0.0f;
    int activeX0 = 0, activeY0 = 0;
    std::map<std::string, int> scroll, seen;
    size_t modalFrom = 0;             // regions before this one are under a sheet or a menu
    // the text field that is typed into
    std::string focusId, wantFocus;
    juce::String edit;
    int caret = 0;
    bool selAll = false, fieldSeen = false, fieldNumeric = false;
    int fieldMax = 0;
    std::function<void (const juce::String&)> fieldCommit;
    struct Popup { std::vector<MenuItem> items; int x = 0, y = 0, minW = 0, anchorH = 0, top = 0, hi = -1; bool open = false; } popup;
    void drawMenu();
    const Region* pick (bool needWheel = false, bool needDbl = false) const;
    const Region* live() const;
    void tabs (const std::vector<PaneTab>&, int x0, int y, int dir);
};

}
