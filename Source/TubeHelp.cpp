#include "TubePages.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "Updater.h"
#include "BinaryData.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    /** The section another page asked for (showHelp): the Help page goes there when it is drawn next. */
    juce::String& wantedSection() { static juce::String s; return s; }

    /** The same ids python-markdown's table of contents gives headings, so links match the HTML manual (and the
        old Help page's). */
    juce::String slug (const juce::String& heading)
    {
        juce::String out;
        bool dash = false;
        for (auto ch : heading.toLowerCase())
        {
            if (juce::CharacterFunctions::isLetterOrDigit (ch) || ch == '_' || ch == '-') { out << juce::String::charToString (ch); dash = false; }
            else if (juce::CharacterFunctions::isWhitespace (ch) && ! dash && out.isNotEmpty()) { out << "-"; dash = true; }
        }
        return out.trimCharactersAtEnd ("-");
    }

    /** The few characters of the manual the tube's font doesn't have, as it can write them. */
    juce::String plain (juce::String t)
    {
        return t.replace (juce::String::fromUTF8 ("\xe2\x80\x9c"), "\"").replace (juce::String::fromUTF8 ("\xe2\x80\x9d"), "\"")
                .replace (juce::String::fromUTF8 ("\xe2\x80\x98"), "'").replace (juce::String::fromUTF8 ("\xe2\x80\x99"), "'")
                .replace (juce::String::fromUTF8 ("\xe2\x86\x92"), "->").replace (juce::String::fromUTF8 ("\xe2\x8c\x98"), "Cmd+")
                .replace (juce::String::fromUTF8 ("\xe2\x80\x93"), "-").replace (juce::String::fromUTF8 ("\xe2\x80\x94"), "-");
    }

    enum Style { body, strong, em, code, link, marker, number };

    /** A piece of text in one style (a link's: where it goes). */
    struct Run { juce::String text; int style = body; juce::String target; };
    /** A piece on a laid-out line, `col` characters from the line's left. */
    struct Piece { int col = 0; juce::String text; int style = body; juce::String target; };

    /** One line of the manual as laid out for a width: text (12 high), or a gap (6 high, with a rule in it or not). */
    struct Line
    {
        int h = 12;
        int heading = 0;            // 1..3: a heading's line
        bool rule = false, tableHead = false;
        std::vector<Piece> pieces;
    };

    /** The manual's markdown as blocks (the same reading as the old Help page's ManualView::parse). */
    struct Block
    {
        enum Kind { heading, paragraph, bullet, numbered, table, rule } kind = paragraph;
        int level = 0, indent = 0, number = 0;
        juce::String id, text;
        std::vector<juce::StringArray> rows;
    };

    /** **bold**, *italic*, `code` and [links](#to) as runs. */
    std::vector<Run> inlineRuns (const juce::String& src, int base = body)
    {
        std::vector<Run> runs;
        bool bold = false, italic = false, isCode = false;
        juce::String run;
        auto flush = [&]
        {
            if (run.isEmpty()) return;
            runs.push_back ({ run, isCode ? code : bold ? strong : italic ? em : base, {} });
            run.clear();
        };
        for (int i = 0; i < src.length();)
        {
            const auto ch = src[i];
            if (ch == '`') { flush(); isCode = ! isCode; ++i; continue; }
            if (! isCode && src.substring (i, i + 2) == "**") { flush(); bold = ! bold; i += 2; continue; }
            if (! isCode && ch == '*' && i + 1 < src.length() && src[i + 1] != ' ') { flush(); italic = ! italic; ++i; continue; }
            if (! isCode && ch == '*' && italic) { flush(); italic = false; ++i; continue; }
            if (! isCode && ch == '[')
            {
                const int close = src.indexOf (i, "](");
                const int end = close > 0 ? src.indexOf (close, ")") : -1;
                if (close > 0 && end > 0)
                {
                    flush();
                    runs.push_back ({ src.substring (i + 1, close), link, src.substring (close + 2, end) });
                    i = end + 1;
                    continue;
                }
            }
            run << juce::String::charToString (ch);
            ++i;
        }
        flush();
        return runs;
    }

    /** Runs into lines of at most `width` characters, broken between words. */
    std::vector<std::vector<Piece>> wrapRuns (const std::vector<Run>& runs, int width)
    {
        // the words: pieces with no space between them stay together
        std::vector<std::vector<Run>> words;
        bool fresh = true;
        for (const auto& r : runs)
        {
            const auto parts = juce::StringArray::fromTokens (r.text, " ", "");
            for (int k = 0; k < parts.size(); ++k)
            {
                if (k > 0) fresh = true;
                if (parts[k].isEmpty()) continue;
                if (fresh) { words.push_back ({}); fresh = false; }
                words.back().push_back ({ parts[k], r.style, r.target });
            }
            if (r.text.endsWithChar (' ')) fresh = true;
        }
        std::vector<std::vector<Piece>> lines (1);
        int x = 0;
        for (const auto& w : words)
        {
            int len = 0; for (const auto& p : w) len += p.text.length();
            if (x > 0 && x + 1 + len > width) { lines.emplace_back(); x = 0; }
            if (x > 0) ++x;
            for (const auto& p : w)
            {
                // the same style straight on (a space between, or none) is one piece: one run of text, one link
                auto& line = lines.back();
                if (! line.empty() && line.back().style == p.style && line.back().target == p.target && line.back().col + line.back().text.length() >= x - 1)
                    line.back().text << (line.back().col + line.back().text.length() < x ? " " : "") << p.text;
                else line.push_back ({ x, p.text, p.style, p.target });
                x += p.text.length();
            }
        }
        return lines;
    }
}

/** The Help page: the manual (docs/Hedron manual.md, built in), as the old Help tab has it, written in whole characters
    of the small type. On the left the manual's sections in a list to scroll (the one being read is lit; a click goes
    there) and under it the updates (the version, what the check found, Check and Install). On the right the text,
    at most 80 characters a line, in two columns side by side when the window is wide enough. Headings are the
    brightest, bold words and code bright, links in the accent color and underlined; a click on a link goes to its
    section. Other pages open it at a section with showHelp. */
class HelpPage final : public Page
{
public:
    explicit HelpPage (Frontend& f) : Page (f)
    {
        parse (plain (juce::String::fromUTF8 (BinaryData::Hedron_manual_md, BinaryData::Hedron_manual_mdSize)));
    }

    void draw (Ui& u, int x, int y, int w, int h) override
    {
        const int Lw = juce::jlimit (162, 252, juce::roundToInt ((float) w * 0.28f / 6.0f) * 6);
        const int tx = x + Lw + 6, tw = w - Lw - 6;

        // the text's columns: as many of about 80 characters as fit
        const int chars = (tw - 12 - 9) / 6, cols = juce::jmax (1, (chars + 4) / 84), colChars = juce::jmin (80, (chars - 4 * (cols - 1)) / cols);
        layout (colChars);
        if (wantedSection().isNotEmpty()) { const auto at = wantedSection(); wantedSection().clear(); go (at); }

        textPane (u, tx, y, tw, h, cols, colChars);
        const int uh = updatesHeight (u, Lw);
        contents (u, x, y, Lw, h - uh - 12);
        updates (u, x, y + h - uh, Lw, uh);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getModifiers().isAnyModifierKeyDown()) return false;
        if (k.getKeyCode() == juce::KeyPress::downKey) { top = juce::jlimit (0, maxTop, top + 1); return true; }
        if (k.getKeyCode() == juce::KeyPress::upKey) { top = juce::jlimit (0, maxTop, top - 1); return true; }
        return false;
    }

    /** To the heading with this id. */
    void go (const juce::String& sectionId)
    {
        const auto it = headLine.find (sectionId);
        if (it == headLine.end()) return;
        // (a rule above a heading comes along)
        int at = it->second;
        if (at > 0 && lines[(size_t) at - 1].rule) --at;
        top = at;   // (the text pane keeps it in its range)
    }

private:
    std::vector<Block> blocks;
    struct Head { int level; juce::String text, id; };
    std::vector<Head> heads;
    // the layout for one width
    int laidFor = -1;
    std::vector<Line> lines;
    std::map<juce::String, int> headLine;
    int top = 0, maxTop = 0;
    juce::SharedResourcePointer<Updater> updater;

    //==============================================================================
    void parse (const juce::String& md)
    {
        auto src = juce::StringArray::fromLines (md);
        auto isNumbered = [] (const juce::String& t)
        {
            const auto num = t.initialSectionContainingOnly ("0123456789");
            return num.isNotEmpty() && t.substring (num.length()).startsWith (". ");
        };
        for (int i = 0; i < src.size(); ++i)
        {
            const auto line = src[i];
            const auto trimmed = line.trim();
            if (trimmed.isEmpty()) continue;
            Block b;
            if (trimmed.startsWith ("#"))
            {
                b.kind = Block::heading;
                b.level = trimmed.initialSectionContainingOnly ("#").length();
                b.text = trimmed.substring (b.level).trim();
                b.id = slug (b.text);
                heads.push_back ({ b.level, b.text, b.id });
            }
            else if (trimmed == "---") b.kind = Block::rule;
            else if (trimmed.startsWith ("|"))
            {
                b.kind = Block::table;
                for (; i < src.size() && src[i].trim().startsWith ("|"); ++i)
                {
                    const auto row = src[i].trim();
                    if (row.removeCharacters ("|-: ").isEmpty()) continue;   // the |---|---| line
                    auto cells = juce::StringArray::fromTokens (row.substring (1, row.length() - 1), "|", "`");
                    for (auto& cell : cells) cell = cell.trim();
                    b.rows.push_back (cells);
                }
                --i;
            }
            else if (trimmed.startsWith ("- ") || isNumbered (trimmed))
            {
                const bool numbered = ! trimmed.startsWith ("- ");
                b.kind = numbered ? Block::numbered : Block::bullet;
                b.indent = (line.length() - line.trimStart().length()) / 2;
                if (numbered)
                {
                    const auto num = trimmed.initialSectionContainingOnly ("0123456789");
                    b.number = num.getIntValue();
                    b.text = trimmed.substring (num.length() + 2);
                }
                else b.text = trimmed.substring (2);
                // continuation lines: indented, not a new item
                while (i + 1 < src.size())
                {
                    const auto next = src[i + 1];
                    const auto nt = next.trim();
                    const int ind = next.length() - next.trimStart().length();
                    if (nt.isEmpty() || ind == 0 || nt.startsWith ("- ") || nt.startsWith ("|") || isNumbered (nt)) break;
                    b.text << " " << nt;
                    ++i;
                }
            }
            else
            {
                b.text = trimmed;
                while (i + 1 < src.size())
                {
                    const auto nt = src[i + 1].trim();
                    if (nt.isEmpty() || nt.startsWith ("#") || nt.startsWith ("|") || nt.startsWith ("- ") || nt == "---") break;
                    b.text << " " << nt;
                    ++i;
                }
            }
            blocks.push_back (std::move (b));
        }
    }

    void layout (int width)
    {
        if (width == laidFor) return;
        laidFor = width;
        lines.clear();
        headLine.clear();
        auto gap = [this] (bool rule) { Line l; l.h = 6; l.rule = rule; lines.push_back (l); };
        auto text = [this] (const std::vector<std::vector<Piece>>& wrapped, int indent, int heading = 0)
        {
            for (const auto& pieces : wrapped)
            {
                Line l; l.heading = heading;
                for (auto p : pieces) { p.col += indent; l.pieces.push_back (p); }
                lines.push_back (l);
            }
        };
        for (size_t bi = 0; bi < blocks.size(); ++bi)
        {
            const auto& b = blocks[bi];
            const bool afterList = bi > 0 && (blocks[bi - 1].kind == Block::bullet || blocks[bi - 1].kind == Block::numbered);
            switch (b.kind)
            {
                case Block::heading:
                {
                    if (! lines.empty()) { gap (false); if (b.level <= 2) { gap (true); } else gap (false); }
                    headLine[b.id] = (int) lines.size();
                    text (wrapRuns (inlineRuns (b.text, strong), width), 0, b.level);
                    gap (false);
                    break;
                }
                case Block::rule:
                    break;   // the sections' headings have a rule above them already
                case Block::paragraph:
                    if (afterList) gap (false);
                    text (wrapRuns (inlineRuns (b.text), width), 0);
                    gap (false);
                    break;
                case Block::bullet:
                case Block::numbered:
                {
                    const int indent = 3 * b.indent + (b.kind == Block::numbered ? 4 : 3);
                    auto wrapped = wrapRuns (inlineRuns (b.text), juce::jmax (20, width - indent));
                    text (wrapped, indent);
                    // the marker in front of its first line
                    auto& first = lines[lines.size() - wrapped.size()];
                    const juce::String mark = b.kind == Block::bullet ? juce::String ("-") : juce::String (b.number) + ".";
                    first.pieces.insert (first.pieces.begin(), { indent - 1 - mark.length(), mark, b.kind == Block::bullet ? marker : number, {} });
                    break;
                }
                case Block::table:
                    table (b, width);
                    gap (false);
                    break;
            }
        }
    }

    /** A table in whole characters: its columns as wide as their text wants, narrowed to fit, the cells wrapped. */
    void table (const Block& b, int width)
    {
        const int cols = b.rows.empty() ? 0 : b.rows.front().size();
        if (cols == 0) return;
        // per column: its longest cell (all it could want), its longest word (the least it needs), all its text (its
        // share of the room)
        std::vector<int> want ((size_t) cols, 4), least ((size_t) cols, 4), mass ((size_t) cols, 1);
        for (const auto& r : b.rows)
            for (int k = 0; k < cols && k < r.size(); ++k)
            {
                juce::String plainText;
                for (const auto& run : inlineRuns (r[k])) plainText << run.text;
                want[(size_t) k] = juce::jmax (want[(size_t) k], plainText.length());
                mass[(size_t) k] += plainText.length();
                for (const auto& word : juce::StringArray::fromTokens (plainText, " ", "")) least[(size_t) k] = juce::jmax (least[(size_t) k], juce::jmin (16, word.length()));
            }
        const int room = width - 2 * (cols - 1);
        int all = 0; for (int wv : want) all += wv;
        std::vector<int> cw = want;
        if (all > room)
        {
            // each the least it needs, then the rest shared by how much text a column holds, none past what it wants
            cw = least;
            int left = room; for (int v : cw) left -= v;
            for (int round = 0; round < 4 && left > 0; ++round)
            {
                int share = 0;
                for (int k = 0; k < cols; ++k) if (cw[(size_t) k] < want[(size_t) k]) share += mass[(size_t) k];
                if (share == 0) break;
                const int pool = left;
                for (int k = 0; k < cols; ++k)
                {
                    if (cw[(size_t) k] >= want[(size_t) k]) continue;
                    const int add = juce::jmin (want[(size_t) k] - cw[(size_t) k], juce::jmax (1, pool * mass[(size_t) k] / share), left);
                    cw[(size_t) k] += add; left -= add;
                }
            }
        }
        for (size_t ri = 0; ri < b.rows.size(); ++ri)
        {
            const auto& r = b.rows[ri];
            std::vector<std::vector<std::vector<Piece>>> cells;
            size_t n = 1;
            for (int k = 0; k < cols; ++k)
            {
                cells.push_back (wrapRuns (inlineRuns (k < r.size() ? r[k] : juce::String()), cw[(size_t) k]));
                n = juce::jmax (n, cells.back().size());
            }
            for (size_t li = 0; li < n; ++li)
            {
                Line l; l.tableHead = ri == 0;
                int x0 = 0;
                for (int k = 0; k < cols; ++k)
                {
                    if (li < cells[(size_t) k].size()) for (auto p : cells[(size_t) k][li]) { p.col += x0; l.pieces.push_back (p); }
                    x0 += cw[(size_t) k] + 2;
                }
                lines.push_back (l);
            }
            Line g; g.h = 6; g.rule = true; g.tableHead = ri == 0; lines.push_back (g);
        }
    }

    //==============================================================================
    /** The section being read: the last heading at or above the top line. */
    juce::String currentId() const
    {
        juce::String cur;
        int best = -1;
        for (const auto& [hid, at] : headLine) if (at <= top + 1 && at > best) { best = at; cur = hid; }
        return cur;
    }

    void textPane (Ui& u, int x, int y, int w, int h, int cols, int colChars)
    {
        auto& s = u.s; const auto& c = u.c;
        const auto cur = currentId();
        juce::String title;
        for (const auto& hd : heads) if (hd.id == cur && hd.level >= 2) title = hd.text;
        const auto p = u.pane (x, y, w, h, "Manual", title.isNotEmpty() ? "  " + Ui::fit (title, (w - 24) / 6 - 8) : juce::String());
        const int textW = cols * colChars * 6 + (cols - 1) * 24, colH = p.h;
        const int x0 = p.x + juce::jmax (0, (p.w - 9 - textW) / 2);

        // how far down it can go: the last lines fill the last column
        {
            int room = colH * cols, i = (int) lines.size();
            while (i > 0 && room - lines[(size_t) i - 1].h >= 0) { room -= lines[(size_t) i - 1].h; --i; }
            maxTop = i;
            top = juce::jlimit (0, maxTop, top);
        }
        const std::function<void (float, const juce::ModifierKeys&)> wheel = [this] (float dy, const juce::ModifierKeys& mods)
        {
            top = juce::jlimit (0, maxTop, top + (dy < 0 ? 1 : -1) * (mods.isShiftDown() ? 1 : 3));
        };
        {
            auto& area = u.region ("helptext", p.x, p.y, p.w - 9, p.h);
            area.wheel = wheel;
            area.tip = "The manual: the wheel scrolls it (the arrow keys too)";
        }

        s.clip (p.x, p.y, p.w - 9, p.h);
        int li = top, links = 0;
        for (int col = 0; col < cols; ++col)
        {
            const int cx = x0 + col * (colChars * 6 + 24);
            int ly = p.y;
            while (li < (int) lines.size() && ly + lines[(size_t) li].h <= p.y + colH)
            {
                const auto& l = lines[(size_t) li];
                if (l.rule) s.hline (cx, ly + 2, colChars * 6, l.tableHead ? c.dim : c.line);
                for (const auto& pc : l.pieces)
                {
                    Px col2 = c.ink;
                    if (l.heading > 0) col2 = c.hi;
                    else if (pc.style == strong || pc.style == code) col2 = c.hi;
                    else if (pc.style == em) col2 = c.info;
                    else if (pc.style == link) col2 = c.acc;
                    else if (pc.style == marker) col2 = c.acc;
                    else if (pc.style == number) col2 = c.dim;
                    else if (l.tableHead) col2 = c.hi;
                    const int px = cx + pc.col * 6;
                    u.tx (px, ly, pc.text, col2);
                    if (pc.style == link && pc.target.startsWith ("#"))
                    {
                        const auto rid = id ("helplink", links++);
                        const bool over = u.hot (rid);
                        s.hline (px, ly + 11, pc.text.length() * 6, over ? c.hi : c.acc);
                        auto& r = u.region (rid, px, ly, pc.text.length() * 6, 12);
                        r.click = [this, to = pc.target.substring (1)] { go (to); };
                        r.tip = "Go to " + headingText (pc.target.substring (1));
                    }
                }
                ly += l.h;
                ++li;
            }
            if (col + 1 < cols) s.vline (cx + colChars * 6 + 12, p.y, colH, c.faint);
        }
        s.unclip();

        // the scroll bar
        if (maxTop > 0)
        {
            const int bx = p.x + p.w - 3, th = juce::jmax (12, p.h * p.h * cols / juce::jmax (1, totalHeight())), ty = p.y + juce::roundToInt ((float) (p.h - th) * (float) top / (float) maxTop);
            s.dots (bx + 1, p.y, 1, p.h, c.line);
            s.fill (bx, ty, 3, th, u.hot ("helpbar") ? c.hi : c.dim);
            auto& b = u.region ("helpbar", bx - 3, p.y, 9, p.h);
            b.cursor = Region::ns;
            b.tip = "Drag to scroll the manual";
            b.down = [this, py = p.y, ph = p.h, th] (const Pointer& m, const juce::ModifierKeys&)
            {
                top = juce::jlimit (0, maxTop, juce::roundToInt ((float) (m.y - py - th / 2) / (float) juce::jmax (1, ph - th) * (float) maxTop));
            };
            b.drag = b.down;
            b.wheel = wheel;
        }
    }

    int totalHeight() const { int all = 0; for (const auto& l : lines) all += l.h; return all; }

    juce::String headingText (const juce::String& sectionId) const
    {
        for (const auto& hd : heads) if (hd.id == sectionId) return hd.text;
        return sectionId;
    }

    /** The sections, to scroll and click. */
    void contents (Ui& u, int x, int y, int w, int h)
    {
        const auto& c = u.c;
        const auto p = u.pane (x, y, w, h, "Contents");
        std::vector<int> items;
        for (int i = 0; i < (int) heads.size(); ++i) if (heads[(size_t) i].level >= 2) items.push_back (i);
        const auto cur = currentId();
        int current = -1;
        for (int k = 0; k < (int) items.size(); ++k) if (heads[(size_t) items[(size_t) k]].id == cur) current = k;
        u.list ("helpsections", p.x, p.y, p.w, p.h, (int) items.size(), 12, [&] (int k, int rx, int ry, int rw)
        {
            const auto& hd = heads[(size_t) items[(size_t) k]];
            const bool sub = hd.level > 2;
            const bool on = u.bar (id ("helpsec", k), rx, ry, rw, k == current, [this, sid = hd.id] { go (sid); }, "Read " + hd.text);
            const int in = sub ? 15 : 3;
            u.tx (rx + in, ry, Ui::fit (hd.text, (rw - in - 3) / 6), on ? c.on : sub ? c.dim : c.ink);
        }, current);
    }

    //==============================================================================
    // updates: the version, what the check found, and the way to the new one
    juce::String updateText() const
    {
        using S = Updater::State;
        return updater->getState() == S::Idle ? juce::String ("Hedron checks when it opens (if there's internet).") : updater->getMessage();
    }

    int updatesHeight (Ui& u, int w) const { return 18 + 12 + 3 + juce::jmin (36, u.wrap (0, 0, w - 12, updateText(), 0, false)); }

    void updates (Ui& u, int x, int y, int w, int h)
    {
        using S = Updater::State;
        auto& s = u.s; const auto& c = u.c;
        const auto st = updater->getState();
        std::vector<PaneTab> tabs;
        if (st == S::Available)
        {
            PaneTab in; in.id = "updinstall"; in.icon = updater->installsItself() ? "down" : "open"; in.label = updater->installsItself() ? "Install" : "Get"; in.lit = true;
            in.tip = updater->installsItself() ? "Download the new version and put it in place of this one (start Hedron again afterwards)"
                                               : "Open the download page of build " + juce::String (updater->getLatestBuild()) + " in the browser";
            in.act = [this] { updater->install(); };
            tabs.push_back (in);
        }
        if (st != S::Checking && st != S::Downloading)
        {
            PaneTab ch; ch.id = "updcheck"; ch.icon = "search"; ch.label = "Check"; ch.tip = "Look for a newer version of Hedron now";
            ch.act = [this] { updater->check (false); };
            tabs.push_back (ch);
        }
        const auto p = u.pane (x, y, w, h, w >= 222 || tabs.size() < 2 ? "Updates" : "", {}, tabs);
        u.tx (p.x, p.y, Ui::fit (Updater::versionText(), p.w / 6), c.dim);
        const auto text = updateText();
        s.clip (p.x, p.y + 15, p.w, p.h - 15);
        u.wrap (p.x, p.y + 15, p.w, text, st == S::Failed ? c.bad : st == S::Available || st == S::Installed ? c.hi : c.dim);
        s.unclip();
        const auto notes = updater->getNotes();
        u.region ("updstatus", p.x, p.y + 15, p.w, p.h - 15).tip = notes.isNotEmpty() ? "What's new: " + notes.replace ("\n", " ") : text;
    }
};

std::unique_ptr<Page> makeHelpPage (Frontend& f) { return std::make_unique<HelpPage> (f); }

void showHelp (Frontend& f, const juce::String& section)
{
    wantedSection() = section;
    f.setTab (Frontend::tabHelp);
}

}
