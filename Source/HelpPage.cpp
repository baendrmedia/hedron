#include "HelpPage.h"

namespace sl::ui
{

namespace
{
    constexpr int pad = 28;          // page margin
    constexpr int listIndent = 24;   // per list level

    juce::Font bodyFont()   { return isGlass() ? fonts::sans (15.0f) : fonts::mono (16.0f); }
    juce::Font codeFont()   { return juce::Font (juce::FontOptions (fonts::monoFace()).withHeight (isGlass() ? 14.0f : 16.0f)); }
    juce::Font headFont (int level)
    {
        const float h = level == 1 ? 44.0f : level == 2 ? 32.0f : 25.0f;
        return fonts::display (h);
    }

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
ManualView::ManualView()
{
    parse (juce::String::fromUTF8 (BinaryData::Hedron_manual_md, BinaryData::Hedron_manual_mdSize));
}

juce::AttributedString ManualView::inlineText (const juce::String& src, juce::Font base, juce::Colour col, std::vector<Link>& links) const
{
    juce::AttributedString as;
    as.setWordWrap (juce::AttributedString::byWord);
    as.setLineSpacing (isGlass() ? 3.0f : 2.0f);
    bool bold = false, italic = false, code = false;
    juce::String run;
    int length = 0;

    auto flush = [&]
    {
        if (run.isEmpty()) return;
        auto f = code ? codeFont() : base;
        // the terminal fonts have no bold or italic (the system would swap in another font): colour carries it there
        if (isGlass() && bold && ! code) f = f.boldened();
        if (isGlass() && italic && ! code) f = f.italicised();
        const auto c = code || bold ? colours::bright : italic && ! isGlass() ? colours::cream : col;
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
                f.setUnderline (true);   // links are underlined (the Glass theme has no link colour)
                as.append (label, f, isGlass() ? colours::bright : colours::accent);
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
    const auto text = colours::text;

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
            b.text = inlineText (h, headFont (level), level == 1 ? colours::bright : colours::text, b.links);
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
                    c.text = inlineText (cell.trim(), header && isGlass() ? f.boldened() : f, header ? colours::bright : text, c.links);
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
            b.text = inlineText (body, bodyFont(), text, b.links);
        }
        blocks.push_back (std::move (b));
    }
}

void ManualView::layoutFor (int width)
{
    if (width == laidOutWidth) return;
    laidOutWidth = width;
    const int w = juce::jmax (200, width - pad * 2);
    int y = pad;

    for (auto& b : blocks)
    {
        switch (b.kind)
        {
            case Kind::Heading:
            {
                y += b.level == 1 ? 0 : b.level == 2 ? 30 : 18;
                b.layout.createLayout (b.text, (float) w);
                const int h = (int) std::ceil (b.layout.getHeight());
                b.area = { pad, y, w, h + (b.level == 2 ? 10 : 4) };
                y = b.area.getBottom() + 8;
                break;
            }
            case Kind::Rule:
                b.area = { pad, y + 10, w, 1 };
                y += 22;
                break;
            case Kind::Paragraph:
            case Kind::Bullet:
            case Kind::Numbered:
            {
                const int left = b.kind == Kind::Paragraph ? 0 : listIndent * (b.indent + 1);
                b.layout.createLayout (b.text, (float) (w - left));
                const int h = (int) std::ceil (b.layout.getHeight());
                b.area = { pad + left, y, w - left, h };
                y += h + (b.kind == Kind::Paragraph ? 12 : 6);
                break;
            }
            case Kind::Table:
            {
                const int cols = b.rows.empty() ? 0 : (int) b.rows.front().size();
                std::vector<float> natural ((size_t) cols, 60.0f);
                for (auto& r : b.rows)
                    for (int c = 0; c < cols && c < (int) r.size(); ++c)
                        natural[(size_t) c] = juce::jmax (natural[(size_t) c],
                                                          juce::jmin (420.0f, juce::GlyphArrangement::getStringWidth (bodyFont(), r[(size_t) c].text.getText()) + 20.0f));
                float total = 0; for (auto n : natural) total += n;
                b.colWidths.clear();
                for (auto n : natural) b.colWidths.push_back (juce::jmax (70, (int) ((float) w * n / juce::jmax (1.0f, total))));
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
                b.area = { pad, y + 4, w, th };
                y = b.area.getBottom() + 16;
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
    for (auto& b : blocks)
    {
        if (! b.area.expanded (0, 40).intersects (clip)) continue;
        switch (b.kind)
        {
            case Kind::Heading:
                if (b.level == 2)
                {
                    g.setColour (colours::outline);
                    g.fillRect (b.area.getX(), b.area.getY() - 14, b.area.getWidth(), 1);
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
                auto marker = b.kind == Kind::Bullet ? juce::String (isGlass() ? juce::CharPointer_UTF8 ("\xe2\x80\xa2") : juce::CharPointer_UTF8 ("-"))
                                                     : juce::String (b.number) + ".";
                g.setColour (b.kind == Kind::Bullet ? colours::accent : colours::dim);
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
                        g.setColour (colours::panelHi);
                        g.fillRect (b.area.getX(), y, b.area.getWidth(), rh);
                    }
                    int x = b.area.getX();
                    for (size_t c = 0; c < b.rows[r].size() && c < b.colWidths.size(); ++c)
                    {
                        b.rows[r][c].layout.draw (g, juce::Rectangle<int> (x + 8, y + 6, b.colWidths[c] - 16, rh - 12).toFloat());
                        x += b.colWidths[c];
                    }
                    g.setColour (colours::outline);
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
    /** The manual's sections, clickable; the one you're reading is lit. */
    class Contents : public juce::Component
    {
    public:
        Contents (const std::vector<ManualView::Heading>& h, std::function<void (const juce::String&)> go) : onGo (std::move (go))
        {
            for (auto& x : h)
                if (x.level >= 2) items.push_back (x);
            setSize (220, (int) items.size() * rowH + 8);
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
                    fillPad (g, r.toFloat().reduced (2.0f, 1.0f), colours::accent.withAlpha (isGlass() ? 1.0f : 0.9f));
                }
                else if ((int) i == hover)
                {
                    g.setColour (colours::panelHi);
                    g.fillRoundedRectangle (r.toFloat().reduced (2.0f, 1.0f), cornerRadius());
                }
                g.setColour (on ? colours::ink : (sub ? colours::dim : colours::text));
                g.setFont (sub ? fonts::mono (13.0f) : fonts::mono (15.0f));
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

        static constexpr int rowH = 26;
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
    updStatus.setTooltip (notes.isNotEmpty() ? "What's new:\n" + notes : juce::String());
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

    tocView.setBounds (left);
    toc->setSize (left.getWidth() - tocView.getScrollBarThickness(), toc->getHeight());

    docView.setBounds (r.reduced (6));
    manual.layoutFor (docView.getWidth() - docView.getScrollBarThickness() - 2);
}

} // namespace sl::ui
