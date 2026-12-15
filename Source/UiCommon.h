#pragma once

#include "PluginProcessor.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include "BinaryData.h"
#include "FineSlider.h"
#include "GlowCache.h"
#include <map>

namespace sl::ui
{

/** Two themes with the same layout and the same colour roles: Terminal (amber CRT phosphor, the original look,
    with scanlines, glow and a curved edge) and Plain (the amber on dark neutral grey, flat and crisp, no CRT effects:
    for daylight rehearsal rooms, outdoor gigs and anyone who doesn't want the effects). The choice is kept per
    computer, not in the show. */
enum class Theme { Terminal, Plain };
inline Theme& themeRef() { static Theme t = Theme::Terminal; return t; }
inline bool isPlain() { return themeRef() == Theme::Plain; }

/** Theme colours. Every UI file paints with these; applyTheme() swaps them. */
namespace colours
{
    inline juce::Colour bg       { 0xff0a0704 };   // window background
    inline juce::Colour panel    { 0xff0d0905 };
    inline juce::Colour panelHi  { 0xff1c1309 };   // idle pads, fields
    inline juce::Colour outline  { 0xff8a6526 };   // field borders, combo outlines, scrollbar thumbs, empty meter cells; also
                                                   // disabled controls (3.8:1 on bg: WCAG's 3:1 for controls)
    inline juce::Colour divider  { 0xff6e4f1c };   // passive lines only (between groups, under the tab row): nothing to operate
    // the roles: labels and headings dim, values text, the one current thing (song, playhead time) bright,
    // on / selected an inverted fill in accent; a control is told by its outline, not its colour
    inline juce::Colour text     { 0xffffb000 };   // values: names, numbers, what something is set to
    inline juce::Colour bright   { 0xffffcc4d };   // only the one current thing: the current song, the playhead's time
    inline juce::Colour dim      { 0xffb9832d };   // labels, headings, hints
    inline juce::Colour accent   { 0xffffb000 };   // selected / on (an inverted fill)
    inline juce::Colour hot      { 0xffff6a1a };   // the one thing that matters right now (Next, current part)
    inline juce::Colour running  { 0xff7dff8a };   // playing: the playhead, PLAY while it plays (the same green as "fine")
    inline juce::Colour ok       { 0xff7dff8a };   // fine (a device that's there, the gig check passed)
    inline juce::Colour bad      { 0xffff3b30 };   // faults (with a warning sign) and an active Mute (a red fill, as on a desk)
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
    /** Plain's text: Fira Sans, drawn for small screens (Share Tech Mono's thin, narrow letters were hard to read). */
    inline juce::Typeface::Ptr plainFace()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor (BinaryData::FiraSansRegular_ttf, BinaryData::FiraSansRegular_ttfSize);
        return tf;
    }
    inline juce::Typeface::Ptr plainBoldFace()
    {
        static auto tf = juce::Typeface::createSystemTypefaceFor (BinaryData::FiraSansBold_ttf, BinaryData::FiraSansBold_ttfSize);
        return tf;
    }
    /** The theme's text face. */
    inline juce::Typeface::Ptr bodyFace() { return isPlain() ? plainFace() : monoFace(); }
    /** Plain's text is this much bigger than the size asked for: its letters are then a seventh taller than Share Tech
        Mono's and still narrower, so everything fits where it did. */
    constexpr float plainScale = 1.15f;
    /** The smallest text anywhere (stage-relevant text asks for 13 and more itself). */
    constexpr float minSize = 11.0f;
    /** VT323 only from here up: below it the pixel font's strokes break up. */
    constexpr float pixelFrom = 24.0f;
    /** VT323 draws small for its height: body text of the same visual size is this much of it. */
    constexpr float pixelToBody = 0.8f;

    /** Body text, tables, labels, small text: the mono in Terminal; in Plain the sans, its digits all one width (the
        time and the bar don't wobble as they count). */
    inline juce::Font mono (float h)
    {
        h = juce::jmax (minSize, h);
        if (isPlain()) return juce::Font (juce::FontOptions (plainFace()).withHeight (juce::jmax (minSize + 1.0f, h) * plainScale).withFeatureEnabled ("tnum"));
        return juce::Font (juce::FontOptions (monoFace()).withHeight (h));
    }
    /** The pixel font itself (the logo). */
    inline juce::Font pixel (float h)   { return juce::Font (juce::FontOptions (displayFace()).withHeight (h)); }
    /** Headings, button words, big numbers: VT323 at display sizes in Terminal, the body font below that and
        everywhere in Plain (sized to look as big as the pixel font would). */
    inline juce::Font display (float h)
    {
        return h >= pixelFrom && ! isPlain() ? pixel (h) : mono (h * pixelToBody);
    }
}

inline void applyTheme (Theme t)
{
    themeRef() = t;
    using namespace colours;
    if (t == Theme::Plain)
    {
        // three neutral surfaces (canvas, panel, a recessed well for fields, grooves and idle pads); the amber stays
        // for values and controls, warm grey for labels. On the canvas: text 10.0:1, labels 7.5:1, outlines 4.6:1.
        bg = juce::Colour (0xff131518);   panel = juce::Colour (0xff1b1e22);  panelHi = juce::Colour (0xff0c0d0f);
        outline = juce::Colour (0xff7a8088); divider = juce::Colour (0xff2b2f35); text = juce::Colour (0xffffb000); bright = juce::Colour (0xffffd27a);
        dim = juce::Colour (0xffb3a48c);  accent = juce::Colour (0xffffb000); hot = juce::Colour (0xffff6a1a);
        ok = juce::Colour (0xff7dff8a);   bad = juce::Colour (0xffff453a);    cream = juce::Colour (0xfffff1d6);
        ink = juce::Colour (0xff131518);  meter = juce::Colour (0xffb06c00);
    }
    else
    {
        bg = juce::Colour (0xff0a0704);   panel = juce::Colour (0xff0d0905);  panelHi = juce::Colour (0xff1c1309);
        outline = juce::Colour (0xff8a6526); divider = juce::Colour (0xff6e4f1c); text = juce::Colour (0xffffb000); bright = juce::Colour (0xffffcc4d);
        dim = juce::Colour (0xffb9832d);  accent = juce::Colour (0xffffb000); hot = juce::Colour (0xffff6a1a);
        ok = juce::Colour (0xff7dff8a);   bad = juce::Colour (0xffff3b30);    cream = juce::Colour (0xfffff1d6);
        ink = juce::Colour (0xff0a0704);  meter = juce::Colour (0xffb06c00);
    }
    running = ok;   // playing is the same green as "fine" (no near-copies of one colour)
}

/** "Worth knowing" (advice, a guess to check): orange. */
inline juce::Colour adviceColour() { return colours::hot; }

/** The text of a control that can't be used now: no colour of its own, still readable (Terminal: the outline
    colour, 3.8:1 on the background, so a player hunting for STOP sees STOP, not an empty slot). */
inline juce::Colour disabledInk() { return colours::outline; }

/** A dashed rectangle: the frame of a control that can't be used now. */
inline void drawDashedRect (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness = 1.0f, float corner = 0.0f)
{
    juce::Path p;
    if (corner > 0.0f) p.addRoundedRectangle (r, corner);
    else p.addRectangle (r);
    juce::Path dashed;
    const float dash[] = { 5.0f, 4.0f };
    juce::PathStrokeType (thickness).createDashedStroke (dashed, p, dash, 2);
    g.setColour (c);
    g.fillPath (dashed);
}

/** How a device or connection is: said by the shape as well as the colour (the green, amber and red of the theme
    look alike to about one man in twelve): a filled circle fine, a hollow circle not in use, a triangle with a "!"
    in trouble. */
enum class StatusMark { ok, off, trouble };
inline void drawStatusMark (juce::Graphics& g, juce::Rectangle<float> r, StatusMark m)
{
    const auto d = juce::jmin (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (d, d);
    if (m == StatusMark::ok)
    {
        g.setColour (colours::ok);
        g.fillEllipse (r);
    }
    else if (m == StatusMark::off)
    {
        g.setColour (colours::dim);
        g.drawEllipse (r.reduced (0.75f), 1.5f);
    }
    else
    {
        // a warning triangle, a bit bigger than the dots so it reads as the odd one out
        auto t = r.expanded (d * 0.2f);
        juce::Path tri;
        tri.addTriangle (t.getCentreX(), t.getY(), t.getRight(), t.getBottom(), t.getX(), t.getBottom());
        g.setColour (colours::bad);
        g.fillPath (tri);
        if (d >= 9.0f)
        {
            const float w = juce::jmax (1.5f, t.getWidth() * 0.13f);
            g.setColour (colours::ink);
            g.fillRect (juce::Rectangle<float> (t.getCentreX() - w * 0.5f, t.getY() + t.getHeight() * 0.36f, w, t.getHeight() * 0.32f));
            g.fillRect (juce::Rectangle<float> (t.getCentreX() - w * 0.5f, t.getBottom() - t.getHeight() * 0.2f, w, w));
        }
    }
}

/** "This one, now": a small filled triangle pointing right, in front of the current item, so it isn't said by the
    orange alone. */
inline void drawCurrentMarker (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    const float h = juce::jmin (r.getHeight(), r.getWidth() * 1.4f);
    auto t = r.withSizeKeepingCentre (h * 0.7f, h);
    juce::Path tri;
    tri.addTriangle (t.getX(), t.getY(), t.getRight(), t.getCentreY(), t.getX(), t.getBottom());
    g.setColour (c);
    g.fillPath (tri);
}

/** A warning that has to be read, not a coloured line among others: a filled block in the warning colour, dark
    text on it, an "!" at the start. */
inline void drawWarningBlock (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, const juce::Font& font, int maxLines = 2)
{
    g.setColour (colours::bad);
    g.fillRoundedRectangle (r, 2.0f);
    auto in = r.reduced (6.0f, 3.0f);
    auto mark = in.removeFromLeft (juce::jmin (font.getHeight() * 1.2f, in.getHeight()));
    g.setColour (colours::ink);
    g.setFont (fonts::display (juce::jmax (18.0f, font.getHeight() * 1.5f)));
    g.drawText ("!", mark, juce::Justification::centred);
    g.setFont (font);
    g.drawFittedText (text, in.toNearestInt(), juce::Justification::centredLeft, maxLines, 0.85f);
}

/** Components with this property set (true) show colours as they are: the CRT overlay leaves them out (the stage
    view, the colour swatches), so the scanlines and the tint don't change the colours being programmed. */
inline const juce::Identifier& trueColourProperty() { static const juce::Identifier id ("hedronTrueColour"); return id; }
inline void markTrueColour (juce::Component& c) { c.getProperties().set (trueColourProperty(), true); }

/** A fault (GIG CHECK with problems, NO SOUND, a missing file): its button or line gets a warning sign in front
    of the text, so it isn't the same red block as an active Mute. */
inline const juce::Identifier& faultProperty() { static const juce::Identifier id ("hedronFault"); return id; }
inline void markFault (juce::Component& c, bool fault)
{
    if ((bool) c.getProperties()[faultProperty()] == fault) return;
    c.getProperties().set (faultProperty(), fault);
    c.repaint();
}
inline bool isFault (const juce::Component& c) { return c.getProperties()[faultProperty()]; }

/** A warning triangle with a "!" (in `sign`), the "!" cut out in `mark`. */
inline void drawWarningSign (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour sign, juce::Colour mark)
{
    const float d = juce::jmin (r.getWidth(), r.getHeight());
    auto t = r.withSizeKeepingCentre (d * 1.1f, d);
    juce::Path tri;
    tri.addTriangle (t.getCentreX(), t.getY(), t.getRight(), t.getBottom(), t.getX(), t.getBottom());
    g.setColour (sign);
    g.fillPath (tri);
    const float w = juce::jmax (1.5f, t.getWidth() * 0.12f);
    g.setColour (mark);
    g.fillRect (juce::Rectangle<float> (t.getCentreX() - w * 0.5f, t.getY() + t.getHeight() * 0.36f, w, t.getHeight() * 0.32f));
    g.fillRect (juce::Rectangle<float> (t.getCentreX() - w * 0.5f, t.getBottom() - t.getHeight() * 0.2f, w, w));
}

/** A volume (a gain, not a level): drawn as a fader with its 0 dB mark, not as an LED meter. `unity` is the
    slider's value at 0 dB (1.0 for a gain, 0.0 for a slider in dB). LED segments stay for real meters. */
inline const juce::Identifier& faderUnityProperty() { static const juce::Identifier id ("hedronFaderUnity"); return id; }
inline void makeFader (juce::Slider& s, double unity) { s.getProperties().set (faderUnityProperty(), unity); }

/** Per-computer UI settings (the theme), in the user's application data folder. */
#ifndef HEDRON_TEST_IDENTITY
 #define HEDRON_TEST_IDENTITY 0
#endif
inline juce::PropertiesFile& uiSettings()
{
    static juce::PropertiesFile file ([]
    {
        juce::PropertiesFile::Options o;
        // a test run of the app (HEDRON_APP_SETTINGS=<name>) has its own copy: the theme, the Timeline's grid and
        // the window sizes of the app the user has open neither leak into it nor get changed by it
        const auto other = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SETTINGS", {});
        // (the "Hedron Test" build to try out next to the real one: its own too)
        o.applicationName = other.isNotEmpty() ? other + " ui" : juce::String (HEDRON_TEST_IDENTITY ? "Hedron Test" : "Hedron");
        o.folderName = "Hedron";
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    return file;
}

/** The theme kept: "plain", or "glass" from before Plain replaced the Glass theme (it opens as Plain), else Terminal. */
inline Theme savedTheme()
{
    const auto t = uiSettings().getValue ("theme");
    return t == "plain" || t == "glass" ? Theme::Plain : Theme::Terminal;
}
/** Was a theme ever picked on this computer? (Not yet: the app asks at its first start, see ThemePicker.) */
inline bool themePicked() { return uiSettings().containsKey ("theme"); }
/** "Terminal", "Plain": what the themes are called. */
inline juce::String themeName (Theme t) { return t == Theme::Plain ? "Plain" : "Terminal"; }
inline Theme otherTheme() { return isPlain() ? Theme::Terminal : Theme::Plain; }
inline void saveTheme (Theme t) { uiSettings().setValue ("theme", t == Theme::Plain ? "plain" : "terminal"); uiSettings().saveIfNeeded(); }

/** Stage mode is up (in any window): the CRT effects are off, glow included, so the text is as sharp as it gets on
    a dark stage. A count, as two plugin windows can each have their Stage mode up. */
inline int& stageModesUp() { static int n = 0; return n; }

/** Hidden (right-click Terminal on Lights > Layout): the old CRT on everything, the glow on all text and the screen over
    the stage views and swatches too, Stage mode included. Kept in the app's settings. */
inline bool& crtEverywhereRef() { static bool on = uiSettings().getBoolValue ("crtEverywhere", false); return on; }
inline void saveCrtEverywhere (bool on) { crtEverywhereRef() = on; uiSettings().setValue ("crtEverywhere", on); uiSettings().saveIfNeeded(); }
inline bool crtEffectsAllowed() { return ! isPlain() && (stageModesUp() == 0 || crtEverywhereRef()); }


/** Text big enough to glow: the halo smears small letters (body text, table rows, captions) and is kept for the
    logo, headings and big numbers. VT323 runs small, so it needs a bigger size than Share Tech Mono. */
inline bool bigEnoughToGlow (const juce::Font& f)
{
    if (crtEverywhereRef()) return true;
    const bool pixelFont = f.getTypefacePtr() == fonts::displayFace();
    return f.getHeight() >= (pixelFont ? 20.0f : 16.0f);
}

/** Phosphor text: a soft blurred halo, then the text itself a little hotter (brighter, towards white). Only on text
    big enough (bigEnoughToGlow) and never in Stage mode. */
inline void drawGlowText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area,
                          juce::Justification just, juce::Colour c, int maxLines = 1, bool glow = true,
                          float strength = 1.0f)
{
    const bool lit = glow && crtEffectsAllowed() && bigEnoughToGlow (g.getCurrentFont()) && c.getPerceivedBrightness() > 0.35f
                     && area.getWidth() > 2.0f && area.getHeight() > 2.0f;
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

/** A rectangle outline with a soft glow around a bright core line (in Stage mode: the line alone). */
inline void drawGlowRect (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness = 1.0f)
{
    if (! crtEffectsAllowed())
    {
        g.setColour (c);
        g.drawRect (r, thickness);
        return;
    }
    g.setColour (c.withAlpha (0.05f));
    g.drawRect (r.expanded (2.5f), 6.0f);
    g.setColour (c.withAlpha (0.10f));
    g.drawRect (r.expanded (1.0f), 3.0f);
    g.setColour (c.interpolatedWith (juce::Colour (0xfffff4dc), 0.18f));
    g.drawRect (r, thickness);
}

/** Pads and tiles: nearly square. */
inline float cornerRadius() { return 4.0f; }
inline void fillPad (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
{
    g.setColour (c);
    g.fillRoundedRectangle (r, cornerRadius());
}
inline void outlinePad (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness = 1.0f)
{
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
        setDefaultSansSerifTypeface (fonts::bodyFace());
        setColourScheme ({ bg, panel, panelHi, outline, text, accent, ink, accent, text });

        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, ink);
        setColour (juce::ComboBox::backgroundColourId, isPlain() ? panelHi : bg);   // Plain: fields are recessed wells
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
        setColour (juce::TextEditor::backgroundColourId, isPlain() ? panelHi : bg);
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
        setColour (juce::TabbedComponent::backgroundColourId, bg);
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
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        if (! b.isEnabled())
        {
            // can't be pressed now: a dashed outline and nothing else (no fill, no glow), whatever colour it has
            // when it works (a disabled NEXT >> mustn't be the loudest thing on the page). A colour swatch keeps its
            // colour, dimmed: the colour is what it is about, not a sign that it can be pressed
            if (b.getProperties()[trueColourProperty()] && backgroundColour.getAlpha() > 0)
            {
                g.setColour (backgroundColour.withMultipliedAlpha (0.35f));
                g.fillRect (r.reduced (2.0f));
            }
            drawDashedRect (g, r, colours::outline);
            return;
        }
        const bool on = b.getToggleState();
        auto fill = backgroundColour;

        if (on || fill.getAlpha() > 0)
        {
            if (on && fill.getPerceivedBrightness() > 0.4f && crtEffectsAllowed())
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
        if (! highlighted && ! lightFill) border = border.withMultipliedAlpha (0.7f);
        if (border.getPerceivedBrightness() > 0.35f)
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
        if (! b.isEnabled()) col = disabledInk();
        const int lines = juce::jmax (1, (int) ((float) b.getHeight() / font.getHeight()));
        auto area = b.getLocalBounds().toFloat().reduced (4.0f, 2.0f);
        if (isFault (b))
        {
            // a fault: a warning sign in front of the words, in the text's colour
            const float h = juce::jmin (area.getHeight() * 0.62f, 18.0f);
            const float textW = juce::GlyphArrangement::getStringWidth (font, b.getButtonText());
            const float lead = juce::jmax (0.0f, (area.getWidth() - textW - h * 1.5f) * 0.5f);
            auto sign = area.withTrimmedLeft (lead).withWidth (h * 1.1f).withSizeKeepingCentre (h * 1.1f, h);
            drawWarningSign (g, sign, col, b.findColour (juce::TextButton::buttonColourId));
            area = area.withTrimmedLeft (lead + h * 1.5f).withWidth (textW + 4.0f);
        }
        drawGlowText (g, b.getButtonText(), area, juce::Justification::centred, col, lines, b.isEnabled(), font.getHeight() >= 20.0f ? 1.4f : 1.0f);
    }

    // [X] checkboxes
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override
    {
        auto r = b.getLocalBounds().toFloat();
        const float box = juce::jmin (15.0f, r.getHeight() - 6.0f);
        auto boxR = juce::Rectangle<float> (box, box).withCentre ({ r.getX() + box * 0.5f + 2.0f, r.getCentreY() });
        auto col = b.findColour (juce::ToggleButton::textColourId);
        if (! b.isEnabled()) col = disabledInk();
        g.setColour (highlighted || ! b.isEnabled() ? col : col.withMultipliedAlpha (0.8f));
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
        auto area = getLabelBorderSize (l).subtractedFrom (l.getLocalBounds()).toFloat();
        if (isFault (l))
        {
            // a fault line (NO SOUND): a warning sign at its start, cut out of its fill
            const float h = juce::jmin (area.getHeight() * 0.7f, 20.0f);
            drawWarningSign (g, area.removeFromLeft (h * 1.3f).withSizeKeepingCentre (h * 1.1f, h), col, l.findColour (juce::Label::backgroundColourId));
            area.removeFromLeft (4.0f);
        }
        const int lines = juce::jmax (1, (int) (area.getHeight() / getLabelFont (l).getHeight()));
        const bool big = getLabelFont (l).getHeight() >= 20.0f;   // headings and big digits glow harder
        drawGlowText (g, l.getText(), area, l.getJustificationType(), col, lines, l.getAlpha() > 0.5f, big ? 1.5f : 1.0f);
    }

    //==============================================================================
    // sliders: every level (LinearBar) is a fader, as on a desk: a groove, its fill and a cap, the value beside it on the
    // right; LED segments are left to what really is a meter (they're drawn by the meters themselves)
    juce::Slider::SliderLayout getSliderLayout (juce::Slider& s) override
    {
        if (s.getSliderStyle() != juce::Slider::LinearBar || s.getTextBoxPosition() == juce::Slider::NoTextBox)
            return LookAndFeel_V4::getSliderLayout (s);
        juce::Slider::SliderLayout layout;
        auto r = s.getLocalBounds();
        const auto font = fonts::mono (14.0f);
        float widest = 0.0f;
        for (double v : { s.getMinimum(), s.getMaximum(), s.getValue() })
            widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidth (font, s.getTextFromValue (v)));
        const int w = juce::jlimit (36, juce::jmax (36, r.getWidth() / 2), (int) std::ceil (widest) + 8);
        layout.textBoxBounds = r.removeFromRight (w);
        r.removeFromRight (6);
        layout.sliderBounds = r;
        return layout;
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos, float minPos, float maxPos,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearBar && style != juce::Slider::LinearBarVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, sliderPos, minPos, maxPos, style, s);
            return;
        }

        auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (1.0f, 2.0f);
        if (style == juce::Slider::LinearBar)
        {
            drawFader (g, r, sliderPos, s);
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
            if (lit)
            {
                g.setColour (colours::meter.withMultipliedAlpha (enabled ? 1.0f : 0.4f));
                g.fillRect (c);
            }
            else
            {
                // an empty cell: hollow, in the outline colour, so the slider's whole range shows (filled vs
                // hollow says lit or not without the colour)
                g.setColour (colours::panelHi);
                g.fillRect (c);
                g.setColour (colours::outline.withMultipliedAlpha (enabled ? 1.0f : 0.6f));
                g.drawRect (c, 1.0f);
            }
        }
    }

    /** A volume: a groove, a 0 dB mark across it and a cap where it is, as on a desk (no LED segments: those say
        "level meter"). */
    void drawFader (juce::Graphics& g, juce::Rectangle<float> r, float pos, juce::Slider& s)
    {
        const bool enabled = s.isEnabled();
        const float cy = r.getCentreY();
        auto groove = juce::Rectangle<float> (r.getX(), cy - 2.5f, r.getWidth(), 5.0f);
        g.setColour (colours::panelHi);
        g.fillRect (groove);
        // up to the cap: the amount, in the meter colour (a quiet fill, not segments)
        g.setColour (colours::meter.withMultipliedAlpha (enabled ? 0.85f : 0.35f));
        g.fillRect (groove.withRight (juce::jlimit (groove.getX(), groove.getRight(), pos)).reduced (0.0f, 1.0f));
        g.setColour (colours::outline);
        g.drawRect (groove, 1.0f);
        // 0 dB: a mark through the groove, a little taller than it
        const double unity = s.getProperties()[faderUnityProperty()];
        if (s.getProperties().contains (faderUnityProperty()) && unity >= s.getMinimum() && unity <= s.getMaximum())
        {
            const float ux = r.getX() + (float) s.valueToProportionOfLength (unity) * r.getWidth();
            g.setColour (colours::dim);
            g.fillRect (juce::Rectangle<float> (ux - 0.75f, r.getY() + 1.0f, 1.5f, r.getHeight() - 2.0f));
        }
        // the cap
        const float capW = juce::jlimit (8.0f, 12.0f, r.getHeight() * 0.6f);
        auto cap = juce::Rectangle<float> (pos - capW * 0.5f, r.getY(), capW, r.getHeight());
        cap = cap.withX (juce::jlimit (r.getX() - 1.0f, r.getRight() - capW + 1.0f, cap.getX()));
        g.setColour (enabled ? (s.isMouseOverOrDragging() ? colours::bright : colours::text) : colours::outline);
        g.fillRect (cap);
        g.setColour (colours::ink.withAlpha (0.85f));
        g.fillRect (cap.withSizeKeepingCentre (1.5f, cap.getHeight() - 6.0f));
    }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (fonts::mono (14.0f));
        if (s.getSliderStyle() == juce::Slider::LinearBar)   // (beside its fader, not over it)
        {
            l->setJustificationType (juce::Justification::centredRight);
        }
        return l;
    }

    //==============================================================================
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRect (r);
        if (box.isEnabled())
        {
            g.setColour (colours::text.withAlpha (box.hasKeyboardFocus (true) ? 1.0f : 0.7f));
            g.drawRect (r, 1.0f);
        }
        else drawDashedRect (g, r, colours::outline);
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
        g.setColour (colours::accent);
        g.drawRect (0, 0, w, h, 1);
    }

    //==============================================================================
    // tabs: a function-key row; the front tab is inverted amber
    int getTabButtonBestWidth (juce::TabBarButton& b, int depth) override
    {
        return (int) juce::GlyphArrangement::getStringWidth (fonts::display ((float) depth * 0.75f), b.getButtonText()) + 30;
    }
    void drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool) override
    {
        auto r = b.getActiveArea().toFloat().reduced (3.0f, 5.0f);
        const bool front = b.isFrontTab();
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
        g.setColour (colours::divider);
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
        g.fillRect (thumb);
    }
    int getDefaultScrollbarWidth() override { return 10; }

    void fillTextEditorBackground (juce::Graphics& g, int, int, juce::TextEditor& e) override
    {
        g.fillAll (e.findColour (juce::TextEditor::backgroundColourId));
    }
    void drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e) override
    {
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
    bool starterLibrary = false;   // the library shows the Starter page (16 factory looks for a whole show)
    bool libraryPicked = false;    // a page was picked (until then a new user's library opens on Starter)
    int libraryMood = 0;           // the library's mood chip (LookMood): looks that aren't like that are dimmed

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
    l.setText (text.toUpperCase(), juce::dontSendNotification);
    l.setFont (fonts::mono (13.0f));
    l.setColour (juce::Label::textColourId, colours::dim);
}

/** A button that throws something away (Delete, Delete type, Remove part): outlined and lettered in the warning colour,
    never filled, so it doesn't look like the safe buttons beside it. Put it apart from them, not at the end of their row. */
inline void styleDestructive (juce::TextButton& b)
{
    b.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    b.setColour (juce::TextButton::textColourOffId, colours::bad);
}

/** A panel title, terminal style: "> SETLIST". */
inline void styleHeading (juce::Label& l, const juce::String& text)
{
    l.setText ("> " + text.toUpperCase(), juce::dontSendNotification);
    l.setFont (fonts::display (22.0f));
    l.setColour (juce::Label::textColourId, colours::dim);   // a heading names, it isn't a value
}

/** A panel with a double-line frame. */
inline void paintPanel (juce::Graphics& g, juce::Rectangle<int> r)
{
    g.setColour (colours::panel);
    g.fillRect (r);
    // a panel's frame is a passive line (outline, then divider inside): the amber lines are the controls'.
    // Plain: one crisp 1 px line
    g.setColour (isPlain() ? colours::divider.brighter (0.25f) : colours::outline);
    g.drawRect (r.toFloat().reduced (0.5f), 1.0f);
    if (! isPlain())
    {
        g.setColour (colours::divider);
        g.drawRect (r.reduced (3), 1);
    }
}

/** Full screen as a picture: four corner brackets pointing out, or in while it's full screen. Its words (Full / Back)
    stay its text, for the screen reader, the tooltip's sake and the scripts; they just aren't drawn. */
class FullScreenButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (14.0f, 14.0f);
        const float a = 5.0f;
        juce::Path p;
        for (auto [cx, cy, dx, dy] : { std::tuple (r.getX(), r.getY(), 1.0f, 1.0f), std::tuple (r.getRight(), r.getY(), -1.0f, 1.0f),
                                       std::tuple (r.getX(), r.getBottom(), 1.0f, -1.0f), std::tuple (r.getRight(), r.getBottom(), -1.0f, -1.0f) })
        {
            // out: the corner itself, its arms along the edges; in: the corner a step inside, its arms out to the edges
            const float x = on ? cx + dx * a : cx, y = on ? cy + dy * a : cy;
            p.startNewSubPath (on ? cx : x + dx * a, y);
            p.lineTo (x, y);
            p.lineTo (x, on ? cy : y + dy * a);
        }
        g.setColour (findColour (on ? textColourOnId : textColourOffId).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
        g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::square));
    }
};

/** Stage mode as a picture: someone on a stage in two spotlights. Its word (Stage) stays its text, for the
    screen reader and the scripts; it isn't drawn. */
class StageButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const bool on = getToggleState();
        getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (24.0f, 19.0f);
        const auto ink = findColour (on ? textColourOnId : textColourOffId).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f);
        const float cx = r.getCentreX(), top = r.getY(), floor = r.getBottom() - 2.0f;
        // a beam from each top corner, see-through, onto the middle of the stage
        for (float side : { -1.0f, 1.0f })
        {
            juce::Path beam;
            beam.startNewSubPath (cx + side * 11.5f, top);
            beam.lineTo (cx + side * 8.5f, top);
            beam.lineTo (cx - side * 4.5f, floor);
            beam.lineTo (cx + side * 4.5f, floor);
            beam.closeSubPath();
            g.setColour (ink.withMultipliedAlpha (0.38f));
            g.fillPath (beam);
        }
        // who stands there, and the stage
        g.setColour (ink);
        g.fillEllipse (cx - 2.4f, top + 3.6f, 4.8f, 4.8f);
        juce::Path body;
        body.addRoundedRectangle (cx - 3.8f, top + 9.4f, 7.6f, floor - top - 9.4f + 1.0f, 3.4f, 3.4f, true, true, false, false);
        g.fillPath (body);
        g.fillRect (juce::Rectangle<float> (r.getX(), floor, r.getWidth(), 2.0f));
    }
};

/** The theme switch in the header: a disc, half of it filled (light and dark), as on other programs. Its words are its
    text, for the screen reader and the scripts; they aren't drawn. */
class ThemeButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        getLookAndFeel().drawButtonBackground (g, *this, findColour (buttonColourId), over, down);
        const auto r = getLocalBounds().toFloat().withSizeKeepingCentre (14.0f, 14.0f);
        g.setColour (findColour (textColourOffId).withMultipliedAlpha (isEnabled() ? 1.0f : 0.5f));
        g.drawEllipse (r.reduced (0.9f), 1.8f);
        juce::Path half;
        half.addPieSegment (r.reduced (0.9f), isPlain() ? 0.0f : juce::MathConstants<float>::pi,
                            isPlain() ? juce::MathConstants<float>::pi : juce::MathConstants<float>::twoPi, 0.0f);
        g.fillPath (half);
    }
};

/** Old monitor over everything: scanlines, a faint RGB shimmer, a vignette and a curved tube edge.
    Pre-rendered once per size, so it costs one or two image draws per repaint. The screen part (scanlines, shimmer,
    vignette) leaves out the components marked with markTrueColour (the stage view, the colour swatches): over them
    it would tint the colours being programmed. The owner hides it in Stage mode. */
class CrtOverlay : public juce::Component
{
public:
    CrtOverlay() { setInterceptsMouseClicks (false, false); }

    void resized() override { screen = {}; bezel = {}; }

    void paint (juce::Graphics& g) override
    {
        if (screen.isNull() || screen.getWidth() != getWidth() || screen.getHeight() != getHeight())
            render();
        {
            juce::Graphics::ScopedSaveState ss (g);
            if (auto* top = getParentComponent(); top != nullptr && ! crtEverywhereRef())
                excludeTrueColour (g, *top);
            g.drawImageAt (screen, 0, 0);
        }
        g.drawImageAt (bezel, 0, 0);
    }

private:
    /** Takes every showing component marked true-colour under `c` out of the clip. */
    void excludeTrueColour (juce::Graphics& g, juce::Component& c)
    {
        for (auto* child : c.getChildren())
        {
            if (child == this || ! child->isVisible()) continue;
            if (child->getProperties()[trueColourProperty()])
            {
                if (child->isShowing())
                    g.excludeClipRegion (getLocalArea (child, child->getLocalBounds()));
                continue;
            }
            excludeTrueColour (g, *child);
        }
    }

    void render()
    {
        const int w = juce::jmax (1, getWidth()), h = juce::jmax (1, getHeight());
        screen = juce::Image (juce::Image::ARGB, w, h, true);
        {
            juce::Graphics g (screen);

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
        }

        bezel = juce::Image (juce::Image::ARGB, w, h, true);
        {
            juce::Graphics g (bezel);
            juce::Path outside;                                       // the tube's rounded edge
            outside.addRectangle (0.0f, 0.0f, (float) w, (float) h);
            juce::Path tube;
            tube.addRoundedRectangle (4.0f, 4.0f, (float) w - 8.0f, (float) h - 8.0f, 22.0f);
            outside.setUsingNonZeroWinding (false);
            outside.addPath (tube);
            g.setColour (juce::Colour (0xff050302));
            g.fillPath (outside);
        }
    }

    juce::Image screen, bezel;
};

/** A look colour ("red", "#FF0018", "#6496FFC8") as the screen shows it: its white mixed in, half. */
inline juce::Colour lookColourOnScreen (const juce::String& colour)
{
    std::array<int, 4> c { 255, 255, 255, 0 };
    lookColourRgbw (colour, c);
    auto ch = [&c] (int i) { return (juce::uint8) juce::jmin (255, c[(size_t) i] + c[3] / 2); };
    return juce::Colour (ch (0), ch (1), ch (2));
}

/** Picks a song's colour palette (Song::palette): the palettes Hedron offers, or the looks' own colours, with the
    three colours (main, accent, neutral) beside the list. */
/** A song's own palette: its main, accent and neutral colour, each picked on the colour field or typed as #RRGGBB. Shown
    in a call-out from the Song colours list; Done (or clicking away) keeps the colours. */
class OwnPaletteEditor : public juce::Component, private juce::ChangeListener
{
public:
    OwnPaletteEditor (const SongPalette& start, std::function<void (const SongPalette&)> whenDone) : onDone (std::move (whenDone))
    {
        pal = start.isSet() ? start : palettePresets().front();
        pal.name = "Own palette";
        const char* names[] = { "Main", "Accent", "Neutral" };
        for (int i = 0; i < 3; ++i)
        {
            auto& r = rows[(size_t) i];
            r.button.setButtonText (names[i]);
            r.button.setTitle (juce::String (names[i]) + " colour");
            r.button.setClickingTogglesState (false);
            r.button.onClick = [this, i] { pick (i); };
            addAndMakeVisible (r.button);
            r.hex.setTitle (juce::String (names[i]) + " colour hex");
            r.hex.setFont (fonts::mono (14.0f));
            r.hex.onReturnKey = r.hex.onFocusLost = [this, i] { typed (i); };
            r.hex.onTextChange = [this, i] { if (rows[(size_t) i].hex.getText().length() == 7) typed (i); };
            addAndMakeVisible (r.hex);
        }
        selector.addChangeListener (this);
        addAndMakeVisible (selector);
        done.onClick = [this] { finish(); if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); };
        addAndMakeVisible (done);
        refreshRows();
        pick (0);
        setSize (300, 360);
    }
    ~OwnPaletteEditor() override { finish(); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        for (auto& row : rows)
        {
            auto line = r.removeFromTop (28);
            row.button.setBounds (line.removeFromLeft (90));
            line.removeFromLeft (8);
            row.hex.setBounds (line.removeFromLeft (100).reduced (0, 2));
            row.swatch = line.reduced (8, 4);
            r.removeFromTop (4);
        }
        done.setBounds (r.removeFromBottom (28).removeFromRight (90));
        r.removeFromBottom (6);
        selector.setBounds (r);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::panel);
        for (size_t i = 0; i < rows.size(); ++i)
        {
            g.setColour (lookColourOnScreen (colourOf ((int) i)));
            g.fillRoundedRectangle (rows[i].swatch.toFloat(), 3.0f);
            g.setColour ((int) i == editing ? colours::text : colours::outline);
            g.drawRoundedRectangle (rows[i].swatch.toFloat(), 3.0f, (int) i == editing ? 2.0f : 1.0f);
        }
    }

private:
    struct Row { juce::TextButton button; juce::TextEditor hex; juce::Rectangle<int> swatch; };
    std::array<Row, 3> rows;
    juce::ColourSelector selector { juce::ColourSelector::showColourspace | juce::ColourSelector::showSliders };
    juce::TextButton done { "Done" };
    SongPalette pal;
    int editing = 0;
    bool finished = false, changed = false;
    std::function<void (const SongPalette&)> onDone;

    juce::String& colourRef (int i) { return i == 0 ? pal.main : i == 1 ? pal.accent : pal.neutral; }
    juce::String colourOf (int i) const { return i == 0 ? pal.main : i == 1 ? pal.accent : pal.neutral; }
    static juce::Colour asColour (const juce::String& c)
    {
        std::array<int, 4> rgbw {};
        if (! lookColourRgbw (c, rgbw)) return juce::Colours::white;
        return juce::Colour ((juce::uint8) rgbw[0], (juce::uint8) rgbw[1], (juce::uint8) rgbw[2]);
    }
    void pick (int i)
    {
        editing = i;
        for (int k = 0; k < 3; ++k) rows[(size_t) k].button.setToggleState (k == i, juce::dontSendNotification);
        selector.setCurrentColour (asColour (colourOf (i)), juce::dontSendNotification);
        repaint();
    }
    void set (int i, juce::Colour c)
    {
        const auto hex = hexLookColour (c.getRed(), c.getGreen(), c.getBlue());
        if (colourRef (i) == hex) return;
        colourRef (i) = hex;
        changed = true;
        refreshRows();
        repaint();
    }
    void typed (int i)
    {
        auto t = rows[(size_t) i].hex.getText().trim();
        if (! t.startsWithChar ('#')) t = "#" + t;
        std::array<int, 4> rgbw {};
        if (t.length() != 7 || ! lookColourRgbw (t, rgbw)) return;
        set (i, juce::Colour ((juce::uint8) rgbw[0], (juce::uint8) rgbw[1], (juce::uint8) rgbw[2]));
        if (i == editing) selector.setCurrentColour (asColour (colourOf (i)), juce::dontSendNotification);
    }
    void refreshRows()
    {
        for (int i = 0; i < 3; ++i)
            if (! rows[(size_t) i].hex.hasKeyboardFocus (true))
                rows[(size_t) i].hex.setText (colourOf (i).toUpperCase(), false);
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { set (editing, selector.getCurrentColour()); }
    void finish()
    {
        if (finished) return;
        finished = true;
        for (int i = 0; i < 3; ++i) typed (i);
        if (changed && onDone) onDone (pal);
    }
};

class PalettePicker : public juce::Component
{
public:
    PalettePicker()
    {
        box.setTitle ("Song colours");
        box.setTooltip ("The song's colours: a main colour, an accent for the loud parts and the hits, and a neutral white. "
                        "Parts from markers lights the song in them, and the factory looks and pads that take a song's colour "
                        "(Colour hit, Accent hit, Lightning, Heartbeat, Silhouette...) play in them, and every other look turns its colours "
                        "to the song's (a part you right-click on the Timeline can keep its look's own). Own colours (no palette): every look "
                        "as it is. Make your own...: three colours of your own.");
        fill ({});
        box.setSelectedId (1, juce::dontSendNotification);
        box.onChange = [this]
        {
            const int id = box.getSelectedId();
            const auto& presets = palettePresets();
            if (id == 1) current = {};
            else if (id >= 2 && id - 2 < (int) presets.size()) current = presets[(size_t) (id - 2)];
            else if (id == 200) { makeOwn(); return; }
            else return;   // the song's own (custom) one, as it is
            repaint();
            if (onChange) onChange (current);
        };
        addAndMakeVisible (box);
    }

    /** Shows a song's palette (no onChange). */
    void setPalette (const SongPalette& p, bool force = false)
    {
        if (! force && current.sameColours (p) && current.name == p.name && box.getSelectedId() != 0 && box.getSelectedId() != 200) return;
        current = p;
        fill (p);
        int id = 1;
        if (p.isSet())
        {
            const auto& list = palettePresets();
            id = 100;
            for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].sameColours (p)) id = 2 + i;
        }
        box.setSelectedId (id, juce::dontSendNotification);
        repaint();
    }
    const SongPalette& getPalette() const { return current; }
    std::function<void (const SongPalette&)> onChange;

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromRight (swatchWidth());
        box.setBounds (r.withTrimmedRight (6));
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().removeFromRight (swatchWidth()).toFloat().reduced (0.0f, 3.0f);
        const float w = r.getWidth() / 3.0f;
        const juce::String cols[] = { current.main, current.accent, current.neutral };
        for (int i = 0; i < 3; ++i)
        {
            auto cell = r.removeFromLeft (w).reduced (2.0f, 0.0f);
            if (current.isSet())
            {
                g.setColour (lookColourOnScreen (cols[i]));
                g.fillRoundedRectangle (cell, 3.0f);
            }
            g.setColour (colours::outline);
            g.drawRoundedRectangle (cell, 3.0f, 1.0f);
        }
    }

    juce::ComboBox box;

private:
    static int swatchWidth() { return 66; }
    /** The list: own colours, the palettes, and a song's own palette that isn't one of them (id 100). */
    void fill (const SongPalette& p)
    {
        box.clear (juce::dontSendNotification);
        box.addItem ("Own colours (no palette)", 1);
        const auto& list = palettePresets();
        bool known = ! p.isSet();
        for (int i = 0; i < (int) list.size(); ++i) { box.addItem (list[(size_t) i].name, 2 + i); known = known || list[(size_t) i].sameColours (p); }
        if (! known) box.addItem (p.name.isNotEmpty() ? p.name : juce::String ("Its own colours"), 100);
        box.addSeparator();
        box.addItem (known ? "Make your own..." : "Change your own...", 200);
    }
    /** The song's own palette: three colours of its own, from the one it has (or the first palette). */
    void makeOwn()
    {
        // back to what the song has while the call-out is open; Done sets the new one
        setPalette (current, true);
        auto ed = std::make_unique<OwnPaletteEditor> (current, [safe = juce::Component::SafePointer<PalettePicker> (this)] (const SongPalette& p)
        {
            if (safe == nullptr) return;
            safe->setPalette (p, true);
            if (safe->onChange) safe->onChange (p);
        });
        juce::CallOutBox::launchAsynchronously (std::move (ed), box.getScreenBounds(), nullptr);
    }
    SongPalette current;
};

} // namespace sl::ui
