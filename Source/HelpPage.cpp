#include "HelpPage.h"

namespace sl::ui
{

namespace
{
    constexpr int pad = 28;          // page margin
    constexpr int lettersPerLine = 72;   // the longest line that's easy to read
    /** How far in a list goes per level (with the text's size: a "10." has to fit). */
    int indentFor (float scale) { return juce::roundToInt (28.0f * juce::jmax (1.0f, scale)); }

    constexpr int manualSizes[] = { 85, 100, 115, 130, 150, 175, 200 };   // the manual's text, in percent

    /** The same ids python-markdown's table of contents gives headings, so links match the HTML manual. */
    juce::String slug (const juce::String& heading)
    {
        juce::String out;
        bool dash = false;
        for (auto c : heading.toLowerCase())
        {
            if (juce::CharacterFunctions::isLetterOrDigit (c) || c == '_' || c == '-') { out << juce::String::charToString (c); dash = false; }
            else if (juce::CharacterFunctions::isWhitespace (c) && ! dash && out.isNotEmpty()) { out << "-"; dash = true; }
        }
        return out.trimCharactersAtEnd ("-");
    }

    /** Character index in a laid-out text at a point, or -1. */
    int charAt (const juce::TextLayout& layout, juce::Point<float> p)
    {
        for (int li = 0; li < layout.getNumLines(); ++li)
        {
            auto& line = layout.getLine (li);
            const float top = line.lineOrigin.y - line.ascent, bottom = line.lineOrigin.y + line.descent;
            if (p.y < top || p.y > bottom) continue;
            for (auto* run : line.runs)
                for (int gi = 0; gi < run->glyphs.size(); ++gi)
                {
                    auto& gl = run->glyphs.getReference (gi);
                    const float x = line.lineOrigin.x + gl.anchor.x;
                    if (p.x >= x && p.x < x + gl.width)
                        return run->stringRange.getStart() + gi;
                }
        }
        return -1;
    }
}

//==============================================================================
juce::Font ManualView::headFont (int level) const
{
    return fonts::display ((level == 1 ? 44.0f : level == 2 ? 32.0f : 25.0f) * scale);
}

void ManualView::setTextScale (float s)
{
    if (juce::approximatelyEqual (s, scale)) return;
    scale = s;
    reparse();
}

void ManualView::setLightPage (bool on)
{
    if (on == lightPage) return;
    lightPage = on;
    updateInk();
    reparse();
}

void ManualView::updateInk()
{
    using C = juce::Colour;
    if (lightPage)
        ink = { C (0xfffaf7f0), C (0xff26221b), C (0xff000000), C (0xff5a3a00), C (0xff14110c), C (0xff7a4300), C (0xff8a4600), C (0xff6b6255), C (0xffd8d0c0), C (0xffede6d8) };
    else if (isPlain())
        // long text in a quiet off-white; the amber is left for what stands out: headings and links
        ink = { colours::panel, C (0xffe2dccf), C (0xffffffff), colours::bright, colours::bright, colours::text, colours::accent, colours::dim, colours::divider, colours::panelHi };
    else
        ink = { colours::panel, colours::text, colours::bright, colours::cream, colours::bright, colours::text, colours::accent, colours::dim, colours::divider, colours::panelHi };
}

void ManualView::reparse()
{
    blocks.clear();
    heads.clear();
    laidOutWidth = -1;
    parse (juce::String::fromUTF8 (BinaryData::Hedron_manual_md, BinaryData::Hedron_manual_mdSize));
    repaint();
}

ManualView::ManualView()
{
    updateInk();
    parse (juce::String::fromUTF8 (BinaryData::Hedron_manual_md, BinaryData::Hedron_manual_mdSize));
}

juce::AttributedString ManualView::inlineText (const juce::String& src, juce::Font base, juce::Colour col, std::vector<Link>& links) const
{
    juce::AttributedString as;
    as.setWordWrap (juce::AttributedString::byWord);
    // lines one and a half times the letters' size apart (headings, which are bigger: a little over once)
    const float em = base.getHeightInPoints();
    as.setLineSpacing (juce::jmax (0.0f, em * (base.getHeight() > bodyFont().getHeight() * 1.05f ? 1.2f : 1.5f) - base.getHeight()));
    bool bold = false, italic = false, code = false;
    juce::String run;
    int length = 0;

    auto flush = [&]
    {
        if (run.isEmpty()) return;
        // bold is bold in Plain; the terminal's font has no bold (nor either an italic: the system would swap in another
        // font), so there, and for italics, the colour carries it
        auto f = bold && isPlain() ? juce::Font (juce::FontOptions (fonts::plainBoldFace()).withHeight (base.getHeight())) : base;
        const auto c = code || bold ? ink.strong : italic ? ink.emphasis : col;
        as.append (run, f, c);
        length += run.length();
        run.clear();
    };

    for (int i = 0; i < src.length();)
    {
        const auto c = src[i];
        if (c == '`') { flush(); code = ! code; ++i; continue; }
        if (! code && src.substring (i, i + 2) == "**") { flush(); bold = ! bold; i += 2; continue; }
        if (! code && c == '*' && i + 1 < src.length() && src[i + 1] != ' ') { flush(); italic = ! italic; ++i; continue; }
        if (! code && c == '*' && italic) { flush(); italic = false; ++i; continue; }
        if (! code && c == '[')
        {
            const int close = src.indexOf (i, "](");
            const int end = close > 0 ? src.indexOf (close, ")") : -1;
            if (close > 0 && end > 0)
            {
                flush();
                const auto label = src.substring (i + 1, close);
                const auto target = src.substring (close + 2, end);
                const int start = length;
                auto f = base;
                f.setUnderline (true);   // links are underlined, not only another colour
                as.append (label, f, ink.link);
                length += label.length();
                links.push_back ({ { start, length }, target });
                i = end + 1;
                continue;
            }
        }
        run << juce::String::charToString (c);
        ++i;
    }
    flush();
    return as;
}

void ManualView::parse (const juce::String& md)
{
    auto lines = juce::StringArray::fromLines (md);
    const auto text = ink.text;

    for (int i = 0; i < lines.size(); ++i)
    {
        auto line = lines[i];
        auto trimmed = line.trim();
        if (trimmed.isEmpty()) continue;

        Block b;
        if (trimmed.startsWith ("#"))
        {
            const int level = trimmed.initialSectionContainingOnly ("#").length();
            const auto h = trimmed.substring (level).trim();
            b.kind = Kind::Heading;
            b.level = level;
            b.id = slug (h);
            b.text = inlineText (h, headFont (level), level == 1 ? ink.title : ink.heading, b.links);
            heads.push_back ({ level, h, b.id });
        }
        else if (trimmed == "---")
            b.kind = Kind::Rule;
        else if (trimmed.startsWith ("|"))
        {
            b.kind = Kind::Table;
            for (; i < lines.size() && lines[i].trim().startsWith ("|"); ++i)
            {
                auto row = lines[i].trim();
                if (row.removeCharacters ("|-: ").isEmpty()) continue;   // the |---|---| line
                auto cells = juce::StringArray::fromTokens (row.substring (1, row.length() - 1), "|", "`");
                std::vector<Cell> r;
                const bool header = b.rows.empty();
                for (auto& cell : cells)
                {
                    Cell c;
                    auto f = bodyFont().withHeight (bodyFont().getHeight() * 0.94f);
                    c.text = inlineText (cell.trim(), f, header ? ink.strong : text, c.links);
                    r.push_back (std::move (c));
                }
                b.rows.push_back (std::move (r));
            }
            --i;
        }
        else if (trimmed.startsWith ("- ") || (trimmed.containsOnly ("0123456789.") == false
                                               && trimmed.initialSectionContainingOnly ("0123456789").isNotEmpty()
                                               && trimmed.substring (trimmed.initialSectionContainingOnly ("0123456789").length()).startsWith (". ")))
        {
            const bool numbered = ! trimmed.startsWith ("- ");
            b.kind = numbered ? Kind::Numbered : Kind::Bullet;
            b.indent = (line.length() - line.trimStart().length()) / 2;
            juce::String body;
            if (numbered)
            {
                const auto num = trimmed.initialSectionContainingOnly ("0123456789");
                b.number = num.getIntValue();
                body = trimmed.substring (num.length() + 2);
            }
            else
                body = trimmed.substring (2);
            // continuation lines: indented, not a new item
            while (i + 1 < lines.size())
            {
                auto next = lines[i + 1];
                auto nt = next.trim();
                const int ind = next.length() - next.trimStart().length();
                if (nt.isEmpty() || ind == 0 || nt.startsWith ("- ") || nt.startsWith ("|")
                    || (nt.initialSectionContainingOnly ("0123456789").isNotEmpty() && nt.substring (nt.initialSectionContainingOnly ("0123456789").length()).startsWith (". ")))
                    break;
                body << " " << nt;
                ++i;
            }
            b.text = inlineText (body, bodyFont(), text, b.links);
        }
        else
        {
            juce::String body = trimmed;
            while (i + 1 < lines.size())
            {
                auto nt = lines[i + 1].trim();
                if (nt.isEmpty() || nt.startsWith ("#") || nt.startsWith ("|") || nt.startsWith ("- ") || nt == "---") break;
                body << " " << nt;
                ++i;
            }
            b.kind = Kind::Paragraph;
            b.label = body.startsWith ("**") && body.indexOf (2, "**") == body.length() - 2;
            b.text = inlineText (body, bodyFont(), text, b.links);
        }
        blocks.push_back (std::move (b));
    }
}

void ManualView::layoutFor (int width)
{
    if (width == laidOutWidth) return;
    laidOutWidth = width;
    const int room = juce::jmax (200, width - pad * 2), listIndent = indentFor (scale);
    // no line longer than is easy to read (about 70 letters), in the middle of the page; tables may be half as wide again
    const juce::String sample ("The set plays from one clock, and the lights follow it by themselves.");
    const float letter = juce::GlyphArrangement::getStringWidth (bodyFont(), sample) / (float) sample.length();
    const int w = juce::jmin (room, juce::roundToInt (letter * (float) lettersPerLine)), tableW = juce::jmin (room, w * 3 / 2);
    const int left0 = juce::jmax (pad, (width - w) / 2), tableLeft = juce::jmax (pad, (width - tableW) / 2);
    int y = pad;
    // the room between things, by the letters' size: paragraphs well apart (more than their lines), list items less, and a
    // heading nearer to what it's about than to what comes before it
    const float em = bodyFont().getHeightInPoints();
    auto ems = [em] (float n) { return juce::roundToInt (em * n); };
    auto isItem = [] (const Block& b) { return b.kind == Kind::Bullet || b.kind == Kind::Numbered; };

    for (size_t i = 0; i < blocks.size(); ++i)
    {
        auto& b = blocks[i];
        switch (b.kind)
        {
            case Kind::Heading:
            {
                y += b.level == 1 ? 0 : ems (b.level == 2 ? 2.4f : 1.4f);
                b.layout.createLayout (b.text, (float) w);
                const int h = (int) std::ceil (b.layout.getHeight());
                b.area = { left0, y, w, h };
                y = b.area.getBottom() + ems (b.level == 3 ? 0.4f : 0.7f);
                break;
            }
            case Kind::Rule:
                b.area = { left0, y + 10, w, 1 };
                y += 22;
                break;
            case Kind::Paragraph:
            case Kind::Bullet:
            case Kind::Numbered:
            {
                const int left = b.kind == Kind::Paragraph ? 0 : listIndent * (b.indent + 1);
                if (b.label) y += ems (0.6f);
                b.layout.createLayout (b.text, (float) (w - left));
                const int h = (int) std::ceil (b.layout.getHeight());
                b.area = { left0 + left, y, w - left, h };
                const bool listGoesOn = isItem (b) && i + 1 < blocks.size() && isItem (blocks[i + 1]);
                y += h + ems (b.label ? 0.4f : listGoesOn ? 0.6f : 1.05f);
                break;
            }
            case Kind::Table:
            {
                const int cols = b.rows.empty() ? 0 : (int) b.rows.front().size();
                std::vector<float> natural ((size_t) cols, 60.0f);
                for (auto& r : b.rows)
                    for (int c = 0; c < cols && c < (int) r.size(); ++c)
                        natural[(size_t) c] = juce::jmax (natural[(size_t) c],
                                                          juce::jmin (420.0f * scale, juce::GlyphArrangement::getStringWidth (bodyFont(), r[(size_t) c].text.getText()) + 20.0f));
                float total = 0; for (auto n : natural) total += n;
                b.colWidths.clear();
                for (auto n : natural) b.colWidths.push_back (juce::jmax (70, (int) ((float) tableW * n / juce::jmax (1.0f, total))));
                b.rowHeights.clear();
                int th = 0;
                for (auto& r : b.rows)
                {
                    int rh = 0;
                    for (int c = 0; c < cols && c < (int) r.size(); ++c)
                    {
                        r[(size_t) c].layout.createLayout (r[(size_t) c].text, (float) (b.colWidths[(size_t) c] - 16));
                        rh = juce::jmax (rh, (int) std::ceil (r[(size_t) c].layout.getHeight()) + 12);
                    }
                    b.rowHeights.push_back (rh);
                    th += rh;
                }
                b.area = { tableLeft, y + ems (0.2f), tableW, th };
                y = b.area.getBottom() + ems (1.2f);
                break;
            }
        }
    }
    setSize (width, y + pad);
}

int ManualView::yOf (const juce::String& id) const
{
    for (auto& b : blocks)
        if (b.kind == Kind::Heading && b.id == id) return b.area.getY();
    return -1;
}

void ManualView::paint (juce::Graphics& g)
{
    const auto clip = g.getClipBounds();
    const int listIndent = indentFor (scale);
    for (auto& b : blocks)
    {
        if (! b.area.expanded (0, 40).intersects (clip)) continue;
        switch (b.kind)
        {
            case Kind::Heading:
                if (b.level == 2)
                {
                    g.setColour (ink.rule);
                    g.fillRect (b.area.getX(), b.area.getY() - juce::roundToInt (bodyFont().getHeightInPoints()), b.area.getWidth(), 1);
                }
                b.layout.draw (g, b.area.toFloat());
                break;
            case Kind::Rule:
                break;   // section headings already draw a line
            case Kind::Paragraph:
                b.layout.draw (g, b.area.toFloat());
                break;
            case Kind::Bullet:
            case Kind::Numbered:
            {
                auto marker = b.kind == Kind::Bullet ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\xa2"))
                                                     : juce::String (b.number) + ".";
                g.setColour (b.kind == Kind::Bullet ? ink.link : ink.marker);
                g.setFont (bodyFont());
                g.drawText (marker, b.area.getX() - listIndent, b.area.getY(), listIndent - 6, (int) bodyFont().getHeight() + 4,
                            juce::Justification::topRight);
                b.layout.draw (g, b.area.toFloat());
                break;
            }
            case Kind::Table:
            {
                int y = b.area.getY();
                for (size_t r = 0; r < b.rows.size(); ++r)
                {
                    const int rh = b.rowHeights[r];
                    if (r == 0)
                    {
                        g.setColour (ink.tableHead);
                        g.fillRect (b.area.getX(), y, b.area.getWidth(), rh);
                    }
                    int x = b.area.getX();
                    for (size_t c = 0; c < b.rows[r].size() && c < b.colWidths.size(); ++c)
                    {
                        b.rows[r][c].layout.draw (g, juce::Rectangle<int> (x + 8, y + 6, b.colWidths[c] - 16, rh - 12).toFloat());
                        x += b.colWidths[c];
                    }
                    g.setColour (ink.rule);
                    g.fillRect (b.area.getX(), y + rh - 1, b.area.getWidth(), 1);
                    y += rh;
                }
                break;
            }
        }
    }
}

juce::String ManualView::linkAt (juce::Point<int> p) const
{
    auto hit = [&p] (const juce::TextLayout& layout, juce::Rectangle<int> area, const std::vector<Link>& links) -> juce::String
    {
        if (! area.contains (p) || links.empty()) return {};
        const int ci = charAt (layout, (p - area.getPosition()).toFloat());
        for (auto& l : links)
            if (l.chars.contains (ci)) return l.target;
        return {};
    };
    for (auto& b : blocks)
    {
        if (b.kind == Kind::Table)
        {
            int y = b.area.getY();
            for (size_t r = 0; r < b.rows.size(); ++r)
            {
                int x = b.area.getX();
                for (size_t c = 0; c < b.rows[r].size() && c < b.colWidths.size(); ++c)
                {
                    auto t = hit (b.rows[r][c].layout, { x + 8, y + 6, b.colWidths[c] - 16, b.rowHeights[r] - 12 }, b.rows[r][c].links);
                    if (t.isNotEmpty()) return t;
                    x += b.colWidths[c];
                }
                y += b.rowHeights[r];
            }
        }
        else if (auto t = hit (b.layout, b.area, b.links); t.isNotEmpty())
            return t;
    }
    return {};
}

void ManualView::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (linkAt (e.getPosition()).isNotEmpty() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void ManualView::mouseUp (const juce::MouseEvent& e)
{
    const auto target = linkAt (e.getPosition());
    if (target.startsWith ("#") && onLink) onLink (target.substring (1));
}

//==============================================================================
namespace
{
    /** The manual's sections, clickable; the one you're reading is lit. They grow with the manual's text (up to half
        as big again: the column stays as wide). */
    class Contents : public juce::Component
    {
    public:
        Contents (const std::vector<ManualView::Heading>& h, std::function<void (const juce::String&)> go) : onGo (std::move (go))
        {
            for (auto& x : h)
                if (x.level >= 2) items.push_back (x);
            setSize (220, (int) items.size() * rowH + 8);
        }

        void setTextScale (float s)
        {
            scale = juce::jlimit (0.85f, 1.5f, s);
            rowH = juce::roundToInt (28.0f * juce::jmax (1.0f, scale));
            setSize (getWidth(), (int) items.size() * rowH + 8);
            repaint();
        }

        void setCurrent (const juce::String& id) { if (id != current) { current = id; repaint(); } }

        void paint (juce::Graphics& g) override
        {
            for (size_t i = 0; i < items.size(); ++i)
            {
                auto r = juce::Rectangle<int> (0, (int) i * rowH + 4, getWidth(), rowH);
                const bool sub = items[i].level > 2;
                const bool on = items[i].id == current;
                if (on)
                {
                    fillPad (g, r.toFloat().reduced (2.0f, 1.0f), colours::accent.withAlpha (0.9f));
                }
                else if ((int) i == hover)
                {
                    g.setColour (colours::panelHi);
                    g.fillRoundedRectangle (r.toFloat().reduced (2.0f, 1.0f), cornerRadius());
                }
                g.setColour (on ? colours::ink : (sub ? colours::dim : colours::text));
                g.setFont (fonts::mono ((sub ? 13.0f : 15.0f) * scale));
                g.drawFittedText (items[i].text, r.withTrimmedLeft (sub ? 24 : 10).withTrimmedRight (6), juce::Justification::centredLeft, 1, 0.85f);
            }
        }

        void mouseMove (const juce::MouseEvent& e) override { const int h = rowAt (e.y); if (h != hover) { hover = h; repaint(); } }
        void mouseExit (const juce::MouseEvent&) override { hover = -1; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            const int r = rowAt (e.y);
            if (r >= 0 && onGo) onGo (items[(size_t) r].id);
        }

    private:
        int rowAt (int y) const { const int r = (y - 4) / rowH; return juce::isPositiveAndBelow (r, (int) items.size()) ? r : -1; }

        int rowH = 28;   // (a row you click: at least 28 px)
        float scale = 1.0f;
        std::vector<ManualView::Heading> items;
        std::function<void (const juce::String&)> onGo;
        juce::String current;
        int hover = -1;
    };
}

HelpPage::HelpPage()
{
    styleHeading (title, "Manual");
    addAndMakeVisible (title);

    toc = std::make_unique<Contents> (manual.headings(), [this] (const juce::String& id) { show (id); });
    tocView.setViewedComponent (toc.get(), false);
    tocView.setScrollBarsShown (true, false);
    addAndMakeVisible (tocView);

    manual.onLink = [this] (const juce::String& id) { show (id); };

    // easier to read
    styleHeading (readTitle, "Easier to read");
    for (auto [l, words] : { std::pair (&manualLabel, "Manual's text"), std::pair (&pageLabel, "Manual's page"), std::pair (&appLabel, "Whole app"), std::pair (&themeLabel, "Theme") })
    {
        l->setText (words, juce::dontSendNotification);
        l->setFont (fonts::mono (14.0f));
        l->setColour (juce::Label::textColourId, colours::dim);
        l->setMinimumHorizontalScale (0.8f);
    }
    for (auto* l : { &manualSize, &appSize })
    {
        l->setFont (fonts::mono (14.0f));
        l->setJustificationType (juce::Justification::centred);
        l->setMinimumHorizontalScale (0.7f);
    }
    manualSize.setTitle ("Manual's text size");
    appSize.setTitle ("Whole app's size");
    manualSmaller.setTitle ("Smaller manual text");
    manualBigger.setTitle ("Bigger manual text");
    appSmaller.setTitle ("Smaller app");
    appBigger.setTitle ("Bigger app");
    manualSmaller.setTooltip ("The manual's text smaller.");
    manualBigger.setTooltip ("The manual's text bigger (up to twice as big).");
    appSmaller.setTooltip ("Everything in Hedron smaller (also: View > UI size).");
    appBigger.setTooltip ("Everything in Hedron bigger: text, buttons, all of it (also: View > UI size).");
    auto stepManual = [this] (int by)
    {
        const auto at = std::find (std::begin (manualSizes), std::end (manualSizes), manualPercent);
        const int i = at != std::end (manualSizes) ? (int) (at - std::begin (manualSizes)) + by : 1;
        if (i >= 0 && i < (int) std::size (manualSizes)) setManualSize (manualSizes[i]);
    };
    manualSmaller.onClick = [stepManual] { stepManual (-1); };
    manualBigger.onClick = [stepManual] { stepManual (1); };
    appSmaller.onClick = [this] { if (uiSizeStep) uiSizeStep (-1); refreshSizes(); };
    appBigger.onClick = [this] { if (uiSizeStep) uiSizeStep (1); refreshSizes(); };
    for (auto [b, t] : { std::pair (&terminalButton, Theme::Terminal), std::pair (&plainButton, Theme::Plain) })
    {
        b->setToggleState (themeRef() == t, juce::dontSendNotification);
        b->setTitle (themeName (t) + " theme");
        b->onClick = [this, t = t] { if (themeRef() != t && onThemeChanged) onThemeChanged (t); };
    }
    plainButton.setTooltip ("The theme that's easier to read: clear letters on dark grey, no effects.");
    terminalButton.setTooltip ("The amber CRT look.");
    darkPageButton.setTitle ("Dark manual page");
    lightPageButton.setTitle ("Light manual page");
    lightPageButton.setTooltip ("The manual as dark letters on a light page: easier on most eyes for a longer read, above all in a bright room.");
    darkPageButton.onClick = [this] { setLightPage (false); };
    lightPageButton.onClick = [this] { setLightPage (true); };
    for (auto* c : std::initializer_list<juce::Component*> { &readTitle, &manualLabel, &manualSmaller, &manualSize, &manualBigger, &pageLabel, &darkPageButton, &lightPageButton,
                                                             &themeLabel, &terminalButton, &plainButton })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<juce::Component*> { &appLabel, &appSmaller, &appSize, &appBigger }) addChildComponent (c);

    styleHeading (updTitle, "Updates");
    updVersion.setText (Updater::versionText(), juce::dontSendNotification);
    updVersion.setFont (fonts::mono (13.0f));
    updVersion.setColour (juce::Label::textColourId, colours::dim);
    updStatus.setFont (fonts::mono (13.0f));
    updStatus.setJustificationType (juce::Justification::topLeft);
    checkButton.onClick = [this] { updater->check (false); };
    installButton.setTooltip ("Downloads the new version and puts it in place of this one. Restart REAPER afterwards.");
    installButton.onClick = [this] { updater->install(); };
    for (auto* c : { (juce::Component*) &updTitle, (juce::Component*) &updVersion, (juce::Component*) &updStatus,
                     (juce::Component*) &checkButton, (juce::Component*) &installButton })
        addAndMakeVisible (c);
    updater->addChangeListener (this);
    refreshUpdate();
    docView.setViewedComponent (&manual, false);
    docView.setScrollBarsShown (true, false);
    docView.setSingleStepSizes (20, 40);
    addAndMakeVisible (docView);
    setLightPage (uiSettings().getBoolValue ("manualLightPage", false));
    setManualSize (uiSettings().getIntValue ("manualTextSize", 100));
}

void HelpPage::setLightPage (bool light)
{
    const double at = manual.getHeight() > 0 ? (double) docView.getViewPositionY() / manual.getHeight() : 0.0;
    if (uiSettings().getBoolValue ("manualLightPage", false) != light)
    {
        uiSettings().setValue ("manualLightPage", light);
        uiSettings().saveIfNeeded();
    }
    darkPageButton.setToggleState (! light, juce::dontSendNotification);
    lightPageButton.setToggleState (light, juce::dontSendNotification);
    manual.setLightPage (light);
    docView.getProperties().set (trueColourProperty(), light);   // (a light page stays one: no scanlines over it)
    resized();
    docView.setViewPosition (0, juce::roundToInt (at * manual.getHeight()));
    repaint();
    if (auto* top = getTopLevelComponent()) top->repaint();
}

void HelpPage::setManualSize (int percent)
{
    if (std::find (std::begin (manualSizes), std::end (manualSizes), percent) == std::end (manualSizes)) percent = 100;
    // what's being read stays in view: as far down the manual as before
    const double at = manual.getHeight() > 0 ? (double) docView.getViewPositionY() / manual.getHeight() : 0.0;
    if (percent != manualPercent)
    {
        manualPercent = percent;
        uiSettings().setValue ("manualTextSize", percent);
        uiSettings().saveIfNeeded();
    }
    manual.setTextScale ((float) percent / 100.0f);
    static_cast<Contents*> (toc.get())->setTextScale ((float) percent / 100.0f);
    refreshSizes();
    resized();
    docView.setViewPosition (0, juce::roundToInt (at * manual.getHeight()));
}

void HelpPage::setUiSizes (std::function<int()> now, std::function<void (int)> step)
{
    uiSizeNow = std::move (now);
    uiSizeStep = std::move (step);
    for (auto* c : std::initializer_list<juce::Component*> { &appLabel, &appSmaller, &appSize, &appBigger }) c->setVisible (uiSizeNow != nullptr && uiSizeStep != nullptr);
    refreshSizes();
    resized();
}

void HelpPage::refreshSizes()
{
    manualSize.setText (juce::String (manualPercent) + " %", juce::dontSendNotification);
    manualSmaller.setEnabled (manualPercent > manualSizes[0]);
    manualBigger.setEnabled (manualPercent < manualSizes[std::size (manualSizes) - 1]);
    if (uiSizeNow) appSize.setText (juce::String (uiSizeNow()) + " %", juce::dontSendNotification);
}

HelpPage::~HelpPage() { updater->removeChangeListener (this); }

void HelpPage::changeListenerCallback (juce::ChangeBroadcaster*) { refreshUpdate(); }

void HelpPage::refreshUpdate()
{
    using S = Updater::State;
    const auto st = updater->getState();
    updStatus.setText (st == S::Idle ? juce::String ("Hedron checks when it opens (if there's internet).") : updater->getMessage(),
                       juce::dontSendNotification);
    updStatus.setColour (juce::Label::textColourId, st == S::Failed ? colours::bad : st == S::Available || st == S::Installed ? colours::bright : colours::dim);
    const auto notes = updater->getNotes();
    // (the first of them: the whole list of a big build covers the window)
    auto lines = juce::StringArray::fromLines (notes);
    const bool more = lines.size() > 10;
    if (more) lines.removeRange (10, lines.size());
    updStatus.setTooltip (notes.isNotEmpty() ? "What's new:\n" + lines.joinIntoString ("\n") + (more ? "\n(and more)" : "") : juce::String());
    installButton.setVisible (st == S::Available);
    // a sold build is downloaded from its page (the shop), not installed from here
    installButton.setButtonText (updater->installsItself() ? "Install update" : "Get build " + juce::String (updater->getLatestBuild()) + "...");
    installButton.setTooltip (updater->installsItself() ? "Downloads the new version and puts it in place of this one. Restart REAPER afterwards."
                                                        : "Opens the download page in the browser. Install the new build from there.");
    checkButton.setEnabled (st != S::Checking && st != S::Downloading);
    resized();
}

void HelpPage::visibilityChanged()
{
    if (isShowing()) refreshSizes();   // (the View menu may have changed the app's)
    if (! isShowing() || startAt.isEmpty()) return;
    const auto id = startAt;
    startAt.clear();
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HelpPage> (this), id] { if (safe != nullptr) safe->show (id); });
}

void HelpPage::show (const juce::String& id)
{
    resized();   // lays the manual out if it hasn't been yet
    const int y = manual.yOf (id);
    if (y >= 0)
        docView.setViewPosition (0, juce::jmax (0, y - 18));
    static_cast<Contents*> (toc.get())->setCurrent (id);
}

void HelpPage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (8);
    paintPanel (g, r.removeFromLeft (250));
    r.removeFromLeft (8);
    paintPanel (g, r);
    g.setColour (manual.pageColour());
    g.fillRect (docView.getBounds());
}

void HelpPage::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto left = r.removeFromLeft (250).reduced (10);
    r.removeFromLeft (8);
    title.setBounds (left.removeFromTop (26));
    left.removeFromTop (6);

    // updates at the bottom of the contents column
    auto upd = left.removeFromBottom (installButton.isVisible() ? 158 : 124);
    left.removeFromBottom (8);
    updTitle.setBounds (upd.removeFromTop (24));
    updVersion.setBounds (upd.removeFromTop (18));
    updStatus.setBounds (upd.removeFromTop (44));
    checkButton.setBounds (upd.removeFromTop (30).reduced (0, 2));
    if (installButton.isVisible()) installButton.setBounds (upd.removeFromTop (32).reduced (0, 2));

    // easier to read, above them
    const bool app = appLabel.isVisible();
    auto read = left.removeFromBottom (24 + 4 + 32 + 32 + (app ? 32 : 0) + 32);
    left.removeFromBottom (8);
    readTitle.setBounds (read.removeFromTop (24));
    read.removeFromTop (4);
    auto sizeRow = [&read] (juce::Component& label, juce::Component& smaller, juce::Component& size, juce::Component& bigger)
    {
        auto row = read.removeFromTop (32).reduced (0, 2);
        bigger.setBounds (row.removeFromRight (36));
        size.setBounds (row.removeFromRight (52));
        smaller.setBounds (row.removeFromRight (36));
        label.setBounds (row);
    };
    auto choiceRow = [&read] (juce::Component& label, juce::Component& one, juce::Component& other)
    {
        auto row = read.removeFromTop (32).reduced (0, 2);
        auto both = row.removeFromRight (142);
        one.setBounds (both.removeFromLeft (77).withTrimmedRight (2));
        other.setBounds (both.withTrimmedLeft (2));
        label.setBounds (row);
    };
    sizeRow (manualLabel, manualSmaller, manualSize, manualBigger);
    choiceRow (pageLabel, darkPageButton, lightPageButton);
    if (app) sizeRow (appLabel, appSmaller, appSize, appBigger);
    choiceRow (themeLabel, terminalButton, plainButton);

    tocView.setBounds (left);
    toc->setSize (left.getWidth() - tocView.getScrollBarThickness(), toc->getHeight());

    docView.setBounds (r.reduced (6));
    manual.layoutFor (docView.getWidth() - docView.getScrollBarThickness() - 2);
}

} // namespace sl::ui
