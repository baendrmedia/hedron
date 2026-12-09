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
        juce::String id;
        juce::AttributedString text;
        std::vector<Link> links;
        juce::TextLayout layout;
        std::vector<std::vector<Cell>> rows;   // tables
        std::vector<int> colWidths, rowHeights;
        juce::Rectangle<int> area;
    };

    void parse (const juce::String& markdown);
    juce::AttributedString inlineText (const juce::String&, juce::Font, juce::Colour, std::vector<Link>&) const;
    juce::String linkAt (juce::Point<int>) const;

    std::vector<Block> blocks;
    std::vector<Heading> heads;
    int laidOutWidth = -1;
};

/** F7 Help: the manual with its contents on the left, and updates under them. */
class HelpPage : public juce::Component,
                 private juce::ChangeListener
{
public:
    HelpPage();
    ~HelpPage() override;

    /** Shows a section, e.g. "aligning-the-moving-heads" (the heading's id, as in the HTML manual). */
    void show (const juce::String& id);
    /** Where the manual opens the first time the tab is shown (the app: its own section, not REAPER's first steps). */
    juce::String startAt;
    void visibilityChanged() override;
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshUpdate();

    juce::SharedResourcePointer<Updater> updater;
    juce::Label updTitle, updVersion, updStatus;
    juce::TextButton checkButton { "Check for updates" }, installButton { "Install update" };

    juce::Label title;
    juce::Viewport tocView, docView;
    std::unique_ptr<juce::Component> toc;
    ManualView manual;
};

} // namespace sl::ui
