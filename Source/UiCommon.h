#pragma once

#include "PluginProcessor.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include "BinaryData.h"
#include "FineSlider.h"
#include "GlowCache.h"
#include <map>

namespace sl::ui
{

/** Two themes: Terminal (amber CRT phosphor, the original look) and Glass (calm, high-contrast, rounded,
    frosted panels; for people who'd rather read than squint). The choice is kept per computer, not in the show. */
enum class Theme { Terminal, Glass };
inline Theme& themeRef() { static Theme t = Theme::Terminal; return t; }
inline bool isGlass() { return themeRef() == Theme::Glass; }

/** Theme colours. Every UI file paints with these; applyTheme() swaps them. */
namespace colours
{
    inline juce::Colour bg       { 0xff0a0704 };   // window background
    inline juce::Colour panel    { 0xff0d0905 };
    inline juce::Colour panelHi  { 0xff1c1309 };   // idle pads, fields
    inline juce::Colour outline  { 0xff6e4f1c };   // lines
    inline juce::Colour text     { 0xffffb000 };
    inline juce::Colour bright   { 0xffffcc4d };
    inline juce::Colour dim      { 0xffb9832d };
    inline juce::Colour accent   { 0xffffb000 };   // selected / on
    inline juce::Colour hot      { 0xffff6a1a };   // the one thing that matters right now (Next, current part)
    inline juce::Colour ok       { 0xff7dff8a };
    inline juce::Colour bad      { 0xffff3b30 };
    inline juce::Colour cream    { 0xfffff1d6 };
    inline juce::Colour ink      { 0xff0a0704 };   // text on the accent colour
    inline juce::Colour meter    { 0xffb06c00 };   // filled part of bar sliders
}

namespace fonts
{
    inline juce::Typeface::Ptr monoFace()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor (BinaryData::ShareTechMonoRegular_ttf, BinaryData::ShareTechMonoRegular_ttfSize);
        return tf;
    }
    inline juce::Typeface::Ptr displayFace()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor (BinaryData::VT323Regular_ttf, BinaryData::VT323Regular_ttfSize);
        return tf;
    }
    /** The system's own UI font, for the Glass theme. */
    inline juce::Font sans (float h, bool bold = false)
    {
        return juce::Font (juce::FontOptions (juce::Font::getDefaultSansSerifFontName(), h, bold ? juce::Font::bold : juce::Font::plain));
    }
    /** Body text: Share Tech Mono (Terminal) or the system font, a little smaller (Glass). */
    inline juce::Font mono (float h)    { return isGlass() ? sans (h * 0.92f) : juce::Font (juce::FontOptions (monoFace()).withHeight (h)); }
    /** Headings, big buttons, the logo: VT323 (Terminal) or the system font in bold (Glass); VT323 runs small,
        so the same size asks for less height in Glass. */
    inline juce::Font display (float h) { return isGlass() ? sans (h * 0.68f, true) : juce::Font (juce::FontOptions (displayFace()).withHeight (h)); }
}

inline void applyTheme (Theme t)
{
    themeRef() = t;
    using namespace colours;
    if (t == Theme::Glass)
    {
        // neutral: white glass for what's selected or important, dark text on it; colour only for warnings
        bg = juce::Colour (0xff07080c);   panel = juce::Colour (0xff15171e);  panelHi = juce::Colour (0xff23262f);
        outline = juce::Colour (0x40ffffff); text = juce::Colour (0xffeceef2); bright = juce::Colours::white;
        dim = juce::Colour (0xff9a9ea9);  accent = juce::Colour (0xffeef0f4); hot = juce::Colour (0xffffffff);
        ok = juce::Colour (0xff4cd964);   bad = juce::Colour (0xffff5a52);    cream = juce::Colours::white;
        ink = juce::Colour (0xff101218);  meter = juce::Colour (0xffd5d8df);
    }
    else
    {
        bg = juce::Colour (0xff0a0704);   panel = juce::Colour (0xff0d0905);  panelHi = juce::Colour (0xff1c1309);
        outline = juce::Colour (0xff6e4f1c); text = juce::Colour (0xffffb000); bright = juce::Colour (0xffffcc4d);
        dim = juce::Colour (0xffb9832d);  accent = juce::Colour (0xffffb000); hot = juce::Colour (0xffff6a1a);
        ok = juce::Colour (0xff7dff8a);   bad = juce::Colour (0xffff3b30);    cream = juce::Colour (0xfffff1d6);
        ink = juce::Colour (0xff0a0704);  meter = juce::Colour (0xffb06c00);
    }
}

/** "Worth knowing" (advice, a guess to check): orange in both themes (Glass has no colour of its own for it). */
inline juce::Colour adviceColour() { return isGlass() ? juce::Colour (0xffffb340) : colours::hot; }

/** Per-computer UI settings (the theme), in the user's application data folder. */
inline juce::PropertiesFile& uiSettings()
{
    static juce::PropertiesFile file ([]
    {
        juce::PropertiesFile::Options o;
        // a test run of the app (HEDRON_APP_SETTINGS=<name>) has its own copy: the theme, the Timeline's grid and
        // the window sizes of the app the user has open neither leak into it nor get changed by it
        const auto other = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SETTINGS", {});
        o.applicationName = other.isNotEmpty() ? other + " ui" : juce::String ("Hedron");
        o.folderName = "Hedron";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    return file;
}

/** Glass theme: the stage lights' colours glow softly behind the window. On by default. */
inline bool lightsGlowEnabled() { return uiSettings().getBoolValue ("lightsGlow", true); }
inline void setLightsGlowEnabled (bool on) { uiSettings().setValue ("lightsGlow", on); uiSettings().saveIfNeeded(); }

inline Theme savedTheme() { return uiSettings().getValue ("theme") == "glass" ? Theme::Glass : Theme::Terminal; }
inline void saveTheme (Theme t) { uiSettings().setValue ("theme", t == Theme::Glass ? "glass" : "terminal"); uiSettings().saveIfNeeded(); }

/** Phosphor text: a soft blurred halo, then the text itself a little hotter (brighter, towards white). */
inline void drawGlowText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                          juce::Justification just, juce::Colour c, int maxLines = 1, bool glow = true,
                          float strength = 1.0f)
{
    const bool lit = glow && ! isGlass() && c.getPerceivedBrightness() > 0.35f && area.getWidth() > 2.0f && area.getHeight() > 2.0f;
    if (lit)
    {
        const int radius = juce::roundToInt (3.0f + 2.0f * strength);
        const auto box = area.toNearestInt();
        auto img = GlowCache::get().halo (text, g.getCurrentFont(), box.withZeroOrigin(), just, c, maxLines, radius);
        const int pad = radius * 2;
        g.setOpacity (juce::jmin (1.0f, 0.75f * strength));
        g.drawImageAt (img, box.getX() - pad, box.getY() - pad);
        g.setOpacity (1.0f);
        c = c.interpolatedWith (juce::Colour (0xfffff4dc), juce::jmin (0.5f, 0.22f * strength));   // hot core
    }
    g.setColour (c);
    g.drawFittedText (text, area.toNearestInt(), just, maxLines, 0.85f);
}

/** A rectangle outline with a soft glow around a bright core line. */
inline void drawGlowRect (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness = 1.0f)
{
    if (isGlass())
    {
        g.setColour (c.withMultipliedAlpha (0.55f));
        g.drawRoundedRectangle (r, 8.0f, thickness);
        return;
    }
    g.setColour (c.withAlpha (0.05f));
    g.drawRect (r.expanded (2.5f), 6.0f);
    g.setColour (c.withAlpha (0.10f));
    g.drawRect (r.expanded (1.0f), 3.0f);
    g.setColour (c.interpolatedWith (juce::Colour (0xfffff4dc), 0.18f));
    g.drawRect (r, thickness);
}

/** Liquid glass: a translucent body (optionally tinted), light caught along the top, a specular rim that's
    brightest top-left and bottom-right (light bending through the edge), and a soft shadow under it. */
struct GlassStyle
{
    juce::Colour tint = juce::Colours::white;
    float body = 0.07f;        // how much of the tint fills the body
    float shadow = 0.0f;       // 0 = no shadow; 1 = a floating panel
    bool pressed = false;
};

inline void drawGlass (juce::Graphics& g, juce::Rectangle<float> r, float radius, GlassStyle st = {})
{
    radius = juce::jmin (radius, r.getHeight() * 0.5f, r.getWidth() * 0.5f);
    juce::Path shape;
    shape.addRoundedRectangle (r, radius);

    if (st.shadow > 0.0f)
    {
        // a soft shadow from stacked, growing rounded shapes (cheap enough to repaint every frame, unlike a blur)
        for (int i = 6; i >= 1; --i)
        {
            const float grow = (float) i * 2.5f * st.shadow;
            g.setColour (juce::Colours::black.withAlpha (0.045f * st.shadow));
            g.fillRoundedRectangle (r.expanded (grow).translated (0.0f, 6.0f * st.shadow), radius + grow);
        }
    }

    // body
    g.setColour (st.tint.withAlpha (juce::jlimit (0.0f, 1.0f, st.body * (st.pressed ? 1.35f : 1.0f))));
    g.fillPath (shape);

    // light from above: a bright band fading out before the middle, a faint darkening at the bottom
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (shape);
        juce::ColourGradient top (juce::Colours::white.withAlpha (st.pressed ? 0.06f : 0.16f), r.getX(), r.getY(),
                                  juce::Colours::white.withAlpha (0.0f), r.getX(), r.getY() + juce::jmin (r.getHeight() * 0.55f, 70.0f), false);
        g.setGradientFill (top);
        g.fillRect (r);
        juce::ColourGradient low (juce::Colours::black.withAlpha (0.0f), r.getX(), r.getBottom() - juce::jmin (r.getHeight() * 0.4f, 40.0f),
                                  juce::Colours::black.withAlpha (0.12f), r.getX(), r.getBottom(), false);
        g.setGradientFill (low);
        g.fillRect (r);
    }

    // specular rim
    juce::ColourGradient rim (juce::Colours::white.withAlpha (0.60f), r.getX(), r.getY(),
                              juce::Colours::white.withAlpha (0.30f), r.getRight(), r.getBottom(), false);
    rim.addColour (0.35, juce::Colours::white.withAlpha (0.10f));
    rim.addColour (0.65, juce::Colours::white.withAlpha (0.06f));
    g.setGradientFill (rim);
    g.strokePath (shape, juce::PathStrokeType (1.2f));
    // a faint inner line for thickness
    juce::Path inner;
    inner.addRoundedRectangle (r.reduced (1.5f), juce::jmax (0.0f, radius - 1.5f));
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.strokePath (inner, juce::PathStrokeType (1.0f));
}

/** Pads and tiles: square in Terminal, glass in Glass. */
inline float cornerRadius() { return isGlass() ? 14.0f : 4.0f; }
inline void fillPad (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    if (isGlass())
    {
        // the pad's colour tints the glass: idle pads stay clear, lit ones glow in their colour
        const bool lit = c.getPerceivedBrightness() > 0.6f;
        drawGlass (g, r, cornerRadius(), { lit ? c : juce::Colours::white, lit ? 0.85f : 0.07f, 0.0f, false });
        return;
    }
    g.setColour (c);
    g.fillRoundedRectangle (r, cornerRadius());
}
inline void outlinePad (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness = 1.0f)
{
    if (isGlass())
    {
        if (thickness > 1.5f)   // emphasised outline (e.g. latching pads): a coloured inner ring
        {
            g.setColour (c.withMultipliedAlpha (0.8f));
            g.drawRoundedRectangle (r.reduced (1.5f), cornerRadius() - 1.5f, thickness);
        }
        return;   // the glass already has its rim
    }
    g.setColour (c);
    g.drawRoundedRectangle (r, cornerRadius(), thickness);
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel() { applyColours(); }

    /** Sets every widget colour from the current theme. */
    void applyColours()
    {
        using namespace colours;
        setDefaultSansSerifTypeface (isGlass() ? nullptr : fonts::monoFace());
        setColourScheme ({ bg, panel, panelHi, outline, text, accent, ink, accent, text });

        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::TextButton::buttonColourId, isGlass() ? juce::Colours::white.withAlpha (0.06f) : juce::Colours::transparentBlack);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, ink);
        setColour (juce::ComboBox::backgroundColourId, bg);
        setColour (juce::ComboBox::outlineColourId, outline);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, text);
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, dim);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
        setColour (juce::PopupMenu::highlightedTextColourId, ink);
        setColour (juce::Slider::thumbColourId, accent);
        setColour (juce::Slider::trackColourId, juce::Colour (0xffd48a00));
        setColour (juce::Slider::backgroundColourId, panelHi);
        setColour (juce::Slider::textBoxTextColourId, bright);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::TextEditor::backgroundColourId, bg);
        setColour (juce::TextEditor::textColourId, bright);
        setColour (juce::TextEditor::outlineColourId, outline);
        setColour (juce::TextEditor::focusedOutlineColourId, accent);
        setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.35f));
        setColour (juce::CaretComponent::caretColourId, accent);
        setColour (juce::ListBox::backgroundColourId, bg);
        setColour (juce::ListBox::outlineColourId, outline);
        setColour (juce::ScrollBar::thumbColourId, outline);
        setColour (juce::TabbedButtonBar::tabOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TabbedButtonBar::frontOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TabbedComponent::backgroundColourId, isGlass() ? juce::Colours::transparentBlack : bg);   // Glass: the backdrop shows through
        setColour (juce::ToggleButton::tickColourId, accent);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TooltipWindow::backgroundColourId, panel);
        setColour (juce::TooltipWindow::textColourId, bright);
        setColour (juce::TooltipWindow::outlineColourId, accent);
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, accent);
        setColour (juce::ColourSelector::backgroundColourId, panel);
    }

    //==============================================================================
    // buttons: flat, square, bordered in their text colour; "on" is inverted amber with a glow
    juce::Font getTextButtonFont (juce::TextButton& b, int h) override
    {
        if (isGlass())
        {
            // as big as fits: every word on one line across the button, all lines within its height
            const auto lines = juce::StringArray::fromLines (b.getButtonText());
            juce::StringArray words;
            words.addTokens (b.getButtonText(), " \n", "");
            const float room = (float) b.getWidth() - 10.0f;
            float size = juce::jlimit (10.0f, 17.0f, (float) h * 0.46f);
            auto fits = [&] (float sz)
            {
                for (auto& w : words)
                    if (juce::GlyphArrangement::getStringWidth (fonts::sans (sz, true), w) > room) return false;
                int n = 0;
                for (auto& l : lines)
                    n += juce::jmax (1, (int) std::ceil (juce::GlyphArrangement::getStringWidth (fonts::sans (sz, true), l) / juce::jmax (1.0f, room)));
                return (float) n * sz * 1.15f <= (float) h - 4.0f;
            };
            while (size > 9.0f && ! fits (size)) size -= 0.5f;
            return fonts::sans (size, true);
        }
        // as big as the height allows, then smaller until the longest word fits on one line
        float size = juce::jlimit (14.0f, 26.0f, (float) h * 0.68f);
        juce::StringArray words;
        words.addTokens (b.getButtonText(), " \n", "");
        const float room = (float) b.getWidth() - 8.0f;
        auto widest = [&words] (float sz)
        {
            float wmax = 0.0f;
            for (auto& w : words)
                wmax = juce::jmax (wmax, juce::GlyphArrangement::getStringWidth (fonts::display (sz), w));
            return wmax;
        };
        while (size > 13.0f && room > 0.0f && widest (size) > room)
            size -= 1.0f;

        // and small enough that the wrapped lines fit the height (pads with long names)
        auto linesAt = [&b, room] (float sz)
        {
            int lines = 0;
            for (auto& para : juce::StringArray::fromLines (b.getButtonText()))
                lines += juce::jmax (1, (int) std::ceil (juce::GlyphArrangement::getStringWidth (fonts::display (sz), para) / juce::jmax (1.0f, room)));
            return lines;
        };
        while (size > 13.0f && (float) linesAt (size) * size * 0.95f > (float) h - 4.0f)
            size -= 1.0f;
        return fonts::display (size);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override
    {
        if (isGlass())
        {
            // capsules of glass; "on" (and coloured buttons like Next) are glass tinted in their colour
            auto r = b.getLocalBounds().toFloat().reduced (1.5f);
            const bool on = b.getToggleState();
            auto colour = on ? b.findColour (juce::TextButton::buttonOnColourId) : backgroundColour;
            const bool tinted = on || (colour.getAlpha() > 0x80 && (colour.getSaturation() > 0.3f || colour.getPerceivedBrightness() > 0.6f));
            GlassStyle st;
            st.tint = tinted ? colour : juce::Colours::white;
            st.body = tinted ? 0.82f : (highlighted ? 0.13f : 0.08f);
            st.pressed = down;
            if (! b.isEnabled()) st.body *= 0.45f;
            // wide buttons are capsules; squarish ones (library pads) get rounded corners
            const float radius = r.getHeight() > 60.0f ? 26.0f                                     // big stage buttons
                               : r.getWidth() > r.getHeight() * 1.6f ? r.getHeight() * 0.5f         // capsules
                               : juce::jmin (14.0f, r.getHeight() * 0.3f);                         // squarish pads
            drawGlass (g, r, radius, st);
            return;
        }
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        auto fill = backgroundColour;
        if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.4f);

        if (on || fill.getAlpha() > 0)
        {
            if (on && fill.getPerceivedBrightness() > 0.4f)
            {
                for (int i = 4; i >= 1; --i)   // phosphor bloom around lit buttons
                {
                    g.setColour (fill.withAlpha (0.06f * (float) (5 - i)));
                    g.fillRect (r.expanded ((float) i * 2.5f));
                }
            }
            g.setColour (down ? fill.brighter (0.2f) : highlighted ? fill.brighter (0.08f) : fill);
            g.fillRect (r);
        }

        const auto textCol = b.findColour (on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
        const bool lightFill = fill.getAlpha() > 0 && fill.getPerceivedBrightness() > 0.4f;
        auto border = lightFill ? fill : textCol;
        if (! b.isEnabled()) border = border.withMultipliedAlpha (0.35f);
        else if (! highlighted && ! lightFill) border = border.withMultipliedAlpha (0.7f);
        if (b.isEnabled() && border.getPerceivedBrightness() > 0.35f)
            drawGlowRect (g, r, down ? border.brighter (0.3f) : border);
        else
        {
            g.setColour (border);
            g.drawRect (r, 1.0f);
        }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        const auto font = getTextButtonFont (b, b.getHeight());
        g.setFont (font);
        auto col = b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
        if (! b.isEnabled()) col = col.withMultipliedAlpha (0.4f);
        const int lines = juce::jmax (1, (int) ((float) b.getHeight() / font.getHeight()));
        drawGlowText (g, b.getButtonText(), b.getLocalBounds().toFloat().reduced (4.0f, 2.0f),
                      juce::Justification::centred, col, lines, b.isEnabled(), font.getHeight() >= 20.0f ? 1.4f : 1.0f);
    }

    // [X] checkboxes
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override
    {
        if (isGlass())
        {
            // a switch: a rounded track with a knob, accent when on
            auto r = b.getLocalBounds().toFloat();
            const float th = juce::jmin (18.0f, r.getHeight() - 6.0f), tw = th * 1.8f;
            auto track = juce::Rectangle<float> (tw, th).withPosition (r.getX() + 2.0f, r.getCentreY() - th * 0.5f);
            const bool on = b.getToggleState();
            drawGlass (g, track, th * 0.5f, { juce::Colours::white, (on ? 0.85f : (highlighted ? 0.16f : 0.10f)) * (b.isEnabled() ? 1.0f : 0.45f), 0.0f, false });
            auto knob = juce::Rectangle<float> (th - 4.0f, th - 4.0f).withCentre ({ on ? track.getRight() - th * 0.5f : track.getX() + th * 0.5f, track.getCentreY() });
            juce::Path kp; kp.addEllipse (knob);
            juce::DropShadow (juce::Colours::black.withAlpha (0.35f), 4, { 0, 1 }).drawForPath (g, kp);
            g.setColour ((on ? colours::ink : juce::Colours::white).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
            g.fillEllipse (knob);
            auto col = b.findColour (juce::ToggleButton::textColourId);
            if (! b.isEnabled()) col = col.withMultipliedAlpha (0.4f);
            g.setColour (col);
            g.setFont (fonts::sans (juce::jmin (14.0f, r.getHeight() * 0.6f)));
            g.drawFittedText (b.getButtonText(), r.withTrimmedLeft (tw + 10.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.9f);
            return;
        }
        auto r = b.getLocalBounds().toFloat();
        const float box = juce::jmin (15.0f, r.getHeight() - 6.0f);
        auto boxR = juce::Rectangle<float> (box, box).withCentre ({ r.getX() + box * 0.5f + 2.0f, r.getCentreY() });
        auto col = b.findColour (juce::ToggleButton::textColourId);
        if (! b.isEnabled()) col = col.withMultipliedAlpha (0.4f);
        g.setColour (highlighted ? col : col.withMultipliedAlpha (0.8f));
        g.drawRect (boxR, 1.0f);
        if (b.getToggleState())
            g.fillRect (boxR.reduced (3.0f));
        g.setFont (fonts::mono (juce::jmin (15.0f, r.getHeight() * 0.62f)));
        drawGlowText (g, b.getButtonText(), r.withTrimmedLeft (box + 10.0f), juce::Justification::centredLeft, col, 1, b.isEnabled());
    }

    // labels glow
    void drawLabel (juce::Graphics& g, juce::Label& l) override
    {
        g.fillAll (l.findColour (juce::Label::backgroundColourId));
        if (l.isBeingEdited()) return;
        auto col = l.findColour (juce::Label::textColourId);
        if (! l.isEnabled()) col = col.withMultipliedAlpha (0.5f);
        g.setFont (getLabelFont (l));
        const auto area = getLabelBorderSize (l).subtractedFrom (l.getLocalBounds()).toFloat();
        const int lines = juce::jmax (1, (int) (area.getHeight() / getLabelFont (l).getHeight()));
        const bool big = getLabelFont (l).getHeight() >= 20.0f;   // headings and big digits glow harder
        drawGlowText (g, l.getText(), area, l.getJustificationType(), col, lines, l.getAlpha() > 0.5f, big ? 1.5f : 1.0f);
    }

    //==============================================================================
    // sliders: LinearBar becomes a segmented block meter
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float minPos, float maxPos,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearBar && style != juce::Slider::LinearBarVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, sliderPos, minPos, maxPos, style, s);
            return;
        }

        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (1.0f, 2.0f);
        if (isGlass())
        {
            // a glass groove filled with tinted liquid up to the value, and a small white knob on its edge
            const float rad = r.getHeight() * 0.5f;
            drawGlass (g, r, rad, { juce::Colours::white, 0.06f, 0.0f, false });
            auto filled = r.withRight (juce::jlimit (r.getX(), r.getRight(), sliderPos)).reduced (1.5f);
            if (filled.getWidth() > 1.0f)
            {
                juce::ColourGradient fill (colours::meter.brighter (0.25f), filled.getX(), filled.getY(), colours::meter.darker (0.15f), filled.getX(), filled.getBottom(), false);
                g.setGradientFill (fill);
                g.setOpacity (s.isEnabled() ? 0.9f : 0.35f);
                g.fillRoundedRectangle (filled, juce::jmin (filled.getHeight() * 0.5f, filled.getWidth() * 0.5f));
                g.setOpacity (1.0f);
            }
            return;
        }
        g.setColour (colours::bg);
        g.fillRect (r);
        const float cell = 6.0f, gap = 2.0f;
        const int n = juce::jmax (1, (int) ((r.getWidth() + gap) / (cell + gap)));
        const float cw = (r.getWidth() - gap * (float) (n - 1)) / (float) n;
        const float filledTo = sliderPos - r.getX();
        const bool enabled = s.isEnabled();
        for (int i = 0; i < n; ++i)
        {
            auto c = juce::Rectangle<float> (r.getX() + (float) i * (cw + gap), r.getY(), cw, r.getHeight());
            const bool lit = c.getCentreX() - r.getX() <= filledTo;
            g.setColour (lit ? colours::meter.withMultipliedAlpha (enabled ? 1.0f : 0.4f)
                             : colours::panelHi);
            g.fillRect (c);
        }
    }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (fonts::mono (14.0f));
        return l;
    }

    //==============================================================================
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        if (isGlass())
        {
            drawGlass (g, r.reduced (0.5f), r.getHeight() * 0.5f, { juce::Colours::white, box.isEnabled() ? 0.08f : 0.04f, 0.0f, false });
            if (box.hasKeyboardFocus (true))
            {
                g.setColour (colours::accent.withAlpha (0.8f));
                g.drawRoundedRectangle (r.reduced (1.0f), r.getHeight() * 0.5f, 1.5f);
            }
        }
        else
        {
            g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
            g.fillRect (r);
            g.setColour (box.isEnabled() ? colours::text.withAlpha (box.hasKeyboardFocus (true) ? 1.0f : 0.7f) : colours::outline);
            g.drawRect (r, 1.0f);
        }
        juce::Path arrow;
        const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
        arrow.addTriangle (ax - 5.0f, ay - 3.0f, ax + 5.0f, ay - 3.0f, ax, ay + 4.0f);
        g.setColour (box.isEnabled() ? colours::text : colours::outline);
        g.fillPath (arrow);
    }
    juce::Font getComboBoxFont (juce::ComboBox&) override              { return fonts::mono (15.0f); }
    juce::Font getPopupMenuFont() override                            { return fonts::mono (16.0f); }
    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (colours::panel);
        if (isGlass()) { g.setColour (juce::Colours::white.withAlpha (0.15f)); g.drawRect (0, 0, w, h, 1); return; }
        g.setColour (colours::accent);
        g.drawRect (0, 0, w, h, 1);
    }

    //==============================================================================
    // tabs: a function-key row; the front tab is inverted amber
    int getTabButtonBestWidth (juce::TabBarButton& b, int depth) override
    {
        if (isGlass())
            return (int) juce::GlyphArrangement::getStringWidth (fonts::sans (16.0f, true), b.getButtonText()) + 34;
        return (int) juce::GlyphArrangement::getStringWidth (fonts::display ((float) depth * 0.75f), b.getButtonText()) + 30;
    }
    void drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool) override
    {
        auto r = b.getActiveArea().toFloat().reduced (3.0f, 5.0f);
        const bool front = b.isFrontTab();
        if (isGlass())
        {
            if (front)
                drawGlass (g, r.reduced (1.0f, 0.0f), r.getHeight() * 0.5f, { juce::Colours::white, 0.20f, 0.0f, false });
            else if (over)
            {
                g.setColour (juce::Colours::white.withAlpha (0.07f));
                g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
            }
            g.setColour (front ? colours::bright : (over ? colours::bright : colours::dim));
            g.setFont (fonts::sans (juce::jmin (16.0f, r.getHeight() * 0.55f), true));
            g.drawText (b.getButtonText().fromFirstOccurrenceOf (" ", false, false).toLowerCase().replaceSection (0, 1, b.getButtonText().fromFirstOccurrenceOf (" ", false, false).substring (0, 1)),
                        r, juce::Justification::centred);
            return;
        }
        if (front)
        {
            g.setColour (colours::accent.withAlpha (0.18f));
            g.fillRect (r.expanded (3.0f));
            g.setColour (colours::accent);
            g.fillRect (r);
        }
        g.setFont (fonts::display (r.getHeight() * 0.95f));
        drawGlowText (g, b.getButtonText(), r, juce::Justification::centred,
                      front ? colours::ink : (over ? colours::bright : colours::text), 1, ! front);
    }
    void drawTabbedButtonBarBackground (juce::TabbedButtonBar& bar, juce::Graphics& g) override
    {
        if (isGlass())
        {
            // one floating capsule around all tabs
            juce::Rectangle<int> all;
            for (int i = 0; i < bar.getNumTabs(); ++i)
                if (auto* t = bar.getTabButton (i)) all = all.isEmpty() ? t->getBounds() : all.getUnion (t->getBounds());
            if (! all.isEmpty())
            {
                auto capsule = all.toFloat().reduced (0.0f, 2.0f);
                capsule = capsule.withLeft (0.0f).withRight (capsule.getRight() + 6.0f);   // the bar itself starts at the header's edge
                drawGlass (g, capsule, 100.0f, { juce::Colours::white, 0.06f, 0.0f, false });
            }
            return;
        }
        g.setColour (colours::outline);
        g.fillRect (0, bar.getHeight() - 1, bar.getWidth(), 1);
    }
    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int, int) override {}

    //==============================================================================
    void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool) override
    {
        auto thumb = vertical ? juce::Rectangle<int> (x + w / 2 - 2, thumbStart, 4, thumbSize)
                              : juce::Rectangle<int> (thumbStart, y + h / 2 - 2, thumbSize, 4);
        g.setColour (over ? colours::text : colours::outline);
        if (isGlass()) g.fillRoundedRectangle (thumb.toFloat(), 2.0f);
        else g.fillRect (thumb);
    }
    int getDefaultScrollbarWidth() override { return 10; }

    void fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e) override
    {
        if (isGlass())
        {
            drawGlass (g, juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f), juce::jmin (12.0f, (float) h * 0.5f),
                       { juce::Colours::black, 0.18f, 0.0f, false });
            return;
        }
        g.fillAll (e.findColour (juce::TextEditor::backgroundColourId));
    }
    void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e) override
    {
        if (isGlass())
        {
            if (e.hasKeyboardFocus (true))
            {
                g.setColour (colours::accent.withAlpha (0.8f));
                g.drawRoundedRectangle (1.0f, 1.0f, (float) w - 2.0f, (float) h - 2.0f, juce::jmin (12.0f, (float) h * 0.5f), 1.5f);
            }
            return;
        }
        g.setColour (e.hasKeyboardFocus (true) ? colours::accent : colours::outline);
        g.drawRect (0, 0, w, h, 1);
    }
};

/** One look-and-feel shared by every open Hedron window, also set as the default so plain
    Graphics text (stage labels and the like) uses the terminal font. */
struct SharedLookAndFeel
{
    SharedLookAndFeel()  { applyTheme (savedTheme()); lnf.applyColours(); juce::LookAndFeel::setDefaultLookAndFeel (&lnf); }
    ~SharedLookAndFeel() { juce::LookAndFeel::setDefaultLookAndFeel (nullptr); }
    LookAndFeel lnf;
};

/** Shared editor state: which fixtures are selected and which bank is showing. */
struct UiState : public juce::ChangeBroadcaster
{
    std::vector<int> selection;
    int bank = 0;
    bool userLibrary = false;      // the library shows My looks instead of the factory looks
    bool factoryUnlocked = false;  // factory looks can be edited (off: they're read-only, so a regenerated library can't wipe your work)

    /** First look shown in the library: 0 for factory, kNumPresets for My looks. */
    int libraryBase() const { return userLibrary ? kNumPresets : 0; }
    bool isLocked (int preset) const { return ! isUserPreset (preset) && ! factoryUnlocked; }
    void setFactoryUnlocked (bool u) { if (u != factoryUnlocked) { factoryUnlocked = u; sendChangeMessage(); } }

    bool isSelected (int i) const { return std::find (selection.begin(), selection.end(), i) != selection.end(); }

    void setSelection (std::vector<int> s)
    {
        std::sort (s.begin(), s.end());
        s.erase (std::unique (s.begin(), s.end()), s.end());
        if (s != selection) { selection = std::move (s); sendChangeMessage(); }
    }

    void toggle (int i)
    {
        auto s = selection;
        if (isSelected (i)) s.erase (std::find (s.begin(), s.end(), i));
        else s.push_back (i);
        setSelection (s);
    }
};

/** Small dim uppercase caption ("PAN RANGE"). */
inline void styleSectionLabel (juce::Label& l, const juce::String& text)
{
    l.setText (isGlass() ? text : text.toUpperCase(), juce::dontSendNotification);
    l.setFont (fonts::mono (13.0f));
    l.setColour (juce::Label::textColourId, colours::dim);
}

/** A panel title, terminal style: "> SETLIST". */
inline void styleHeading (juce::Label& l, const juce::String& text)
{
    l.setText (isGlass() ? text : "> " + text.toUpperCase(), juce::dontSendNotification);
    l.setFont (fonts::display (22.0f));
    l.setColour (juce::Label::textColourId, colours::text);
}

/** A panel with a double-line frame. */
inline void paintPanel (juce::Graphics& g, juce::Rectangle<int> r)
{
    if (isGlass())
    {
        drawGlass (g, r.toFloat().reduced (1.0f), 22.0f, { juce::Colours::white, 0.055f, 0.0f, false });
        return;
    }
    g.setColour (colours::panel);
    g.fillRect (r);
    drawGlowRect (g, r.toFloat().reduced (0.5f), colours::text.withAlpha (0.9f));
    g.setColour (colours::text.withAlpha (0.5f));
    g.drawRect (r.reduced (3), 1);
}

/** Old monitor over everything: scanlines, a faint RGB shimmer, a vignette and a curved tube edge.
    Pre-rendered once per size, so it costs one image draw per repaint. */
class CrtOverlay : public juce::Component
{
public:
    CrtOverlay() { setInterceptsMouseClicks (false, false); }

    void resized() override { cache = {}; }

    void paint (juce::Graphics& g) override
    {
        if (cache.isNull() || cache.getWidth() != getWidth() || cache.getHeight() != getHeight())
            render();
        g.drawImageAt (cache, 0, 0);
    }

private:
    void render()
    {
        const int w = juce::jmax (1, getWidth()), h = juce::jmax (1, getHeight());
        cache = juce::Image (juce::Image::ARGB, w, h, true);
        juce::Graphics g (cache);

        g.setColour (juce::Colours::black.withAlpha (0.24f));     // scanlines
        for (int y = 2; y < h; y += 3)
            g.fillRect (0, y, w, 1);

        for (int x = 0; x < w; x += 3)                            // phosphor triads, barely there
        {
            g.setColour (juce::Colour (0x09ff3c00)); g.fillRect (x, 0, 1, h);
            g.setColour (juce::Colour (0x0700ff50)); g.fillRect (x + 1, 0, 1, h);
            g.setColour (juce::Colour (0x080050ff)); g.fillRect (x + 2, 0, 1, h);
        }

        const auto c = juce::Point<float> ((float) w * 0.5f, (float) h * 0.5f);   // vignette
        juce::ColourGradient vig (juce::Colours::transparentBlack, c, juce::Colours::black.withAlpha (0.28f),
                                  { 0.0f, 0.0f }, true);
        vig.addColour (0.72, juce::Colours::transparentBlack);
        g.setGradientFill (vig);
        g.fillRect (0, 0, w, h);

        juce::Path outside;                                       // the tube's rounded edge
        outside.addRectangle (0.0f, 0.0f, (float) w, (float) h);
        juce::Path screen;
        screen.addRoundedRectangle (4.0f, 4.0f, (float) w - 8.0f, (float) h - 8.0f, 22.0f);
        outside.setUsingNonZeroWinding (false);
        outside.addPath (screen);
        g.setColour (juce::Colour (0xff050302));
        g.fillPath (outside);
    }

    juce::Image cache;
};

} // namespace sl::ui
