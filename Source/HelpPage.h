#pragma once

#include "UiCommon.h"
#include "Updater.h"

namespace sl::ui
{

/** The user manual (docs/Hedron manual.md, built into the plugin), drawn in the current theme: headings,
    paragraphs, lists, tables, bold / italic / code and links between sections. */
class ManualView : public juce::Component
{
public:
    ManualView();

    struct Heading { int level; juce::String text, id; };
    const std::vector<Heading>& headings() const { return heads; }
    /** Where a section starts (after layout), or -1. */
    int yOf (const juce::String& id) const;
    std::function<void (const juce::String& id)> onLink;

    void layoutFor (int width);
    /** A light page with dark text instead of the theme's dark one. */
    void setLightPage (bool);
    juce::Colour pageColour() const { return ink.page; }
    /** The text this much bigger (1: as made). */
    void setTextScale (float);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    enum class Kind { Heading, Paragraph, Bullet, Numbered, Table, Rule };
    struct Link { juce::Range<int> chars; juce::String target; };
    struct Cell { juce::AttributedString text; std::vector<Link> links; juce::TextLayout layout; };
    struct Block
    {
        Kind kind = Kind::Paragraph;
        int level = 0, indent = 0, number = 0;
        bool label = false;   // a paragraph that is all bold: a small heading over what follows
        juce::String id;
        juce::AttributedString text;
        std::vector<Link> links;
        juce::TextLayout layout;
        std::vector<std::vector<Cell>> rows;   // tables
        std::vector<int> colWidths, rowHeights;
        juce::Rectangle<int> area;
    };

    void parse (const juce::String& markdown);
    /** 18 here is 16 to 17 px as a web page counts them (JUCE's font heights are the whole line's): the smallest size
        recommended for reading on a screen. */
    juce::Font bodyFont() const { return fonts::mono (18.0f * scale); }
    /** The page's colours: the theme's, or dark on light. */
    struct Ink { juce::Colour page, text, strong, emphasis, title, heading, link, marker, rule, tableHead; };
    Ink ink;
    void updateInk();
    void reparse();
    bool lightPage = false;
    juce::Font headFont (int level) const;
    float scale = 1.0f;
    juce::AttributedString inlineText (const juce::String&, juce::Font, juce::Colour, std::vector<Link>&) const;
    juce::String linkAt (juce::Point<int>) const;

    std::vector<Block> blocks;
    std::vector<Heading> heads;
    int laidOutWidth = -1;
};

/** F7 Help: the manual with its contents on the left, and under them how big things are (the manual's text, the app), the
    theme, and updates. */
class HelpPage : public juce::Component,
                 private juce::ChangeListener
{
public:
    HelpPage();
    ~HelpPage() override;

    /** Shows a section, e.g. "aligning-the-moving-heads" (the heading's id, as in the HTML manual). */
    void show (const juce::String& id);
    /** Where the manual opens the first time the tab is shown (the plugin: its REAPER chapter; the app: the top). */
    juce::String startAt;
    /** The theme switch here was clicked. */
    std::function<void (Theme)> onThemeChanged;
    /** The app's size (View > UI size): the percentage now, and one size smaller or bigger. Without them (the plugin)
        there's no such row. */
    void setUiSizes (std::function<int()> now, std::function<void (int)> step);
    void visibilityChanged() override;
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshUpdate();
    void setManualSize (int percent);
    void setLightPage (bool);
    void refreshSizes();

    juce::SharedResourcePointer<Updater> updater;
    juce::Label updTitle, updVersion, updStatus;
    juce::TextButton checkButton { "Check for updates" }, installButton { "Install update" };

    // Easier to read: how big the manual's text and the whole app are, and the theme
    juce::Label readTitle, manualLabel, manualSize, appLabel, appSize;
    juce::TextButton manualSmaller { "A-" }, manualBigger { "A+" }, appSmaller { "-" }, appBigger { "+" };
    juce::Label themeLabel, pageLabel;
    juce::TextButton terminalButton { "Terminal" }, plainButton { "Plain" }, darkPageButton { "Dark" }, lightPageButton { "Light" };
    std::function<int()> uiSizeNow;
    std::function<void (int)> uiSizeStep;
    int manualPercent = 100;

    juce::Label title;
    juce::Viewport tocView, docView;
    std::unique_ptr<juce::Component> toc;
    ManualView manual;
};

} // namespace sl::ui
