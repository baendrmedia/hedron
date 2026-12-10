#pragma once

#include "UiCommon.h"

namespace sl::ui
{

/** The parts of the current song, in order. Click a part to go to it, drag parts to reorder,
    drop looks from the library to add them. */
class PartList : public juce::Component,
                 public juce::DragAndDropTarget
{
public:
    explicit PartList (HedronProcessor&);

    static constexpr int rowHeight = 36;
    int preferredHeight() const;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    int rowAt (int y) const;
    int insertIndexAt (int y) const;

    HedronProcessor& processor;
    int insertIndex = -1;    // where a drop would land, while dragging over
    int pressedRow = -1;
    bool dragStarted = false;
};

/** Getting started: the steps from nothing to a show, ticked off as they're done (shown where the parts go while
    the song has none). Click a step to go to its tab. */
class GettingStarted : public juce::Component
{
public:
    explicit GettingStarted (HedronProcessor&);
    /** Re-reads what's done; true when that changed. */
    bool update();
    int preferredHeight (int width) const;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -2; repaint(); }

    std::function<void (int tab)> onGoToTab;
    std::function<void()> onAddSong, onHide;
    static bool hidden();

private:
    struct Step { juce::String title, how; bool done = false; int tab = -1; bool addSong = false; };
    std::vector<Step> steps;
    std::vector<juce::Rectangle<int>> rows;
    juce::Rectangle<int> hideArea;
    int hover = -2;
    void layout();
    HedronProcessor& processor;
};

/** Setlist (songs) on top, the current song's parts below, Prev/Next to step through the show. */
class SongPanel : public juce::Component,
                  private juce::ListBoxModel
{
public:
    explicit SongPanel (HedronProcessor&);

    void refresh();
    void resized() override;
    void paint (juce::Graphics&) override;

    std::function<void (bool)> onLibraryToggled;
    /** A getting-started step asks for another tab (index as in the editor's tabs). */
    std::function<void (int)> onGoToTab;
    void setLibraryOpen (bool open) { libraryButton.setToggleState (open, juce::dontSendNotification); }

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;

    void addSong();
    void deleteSong();
    void moveSong (int delta);
    void removePart();

    HedronProcessor& processor;

    juce::Label setlistTitle, partsTitle, songNameLbl, partNameLbl, coloursLbl, hint;
    PalettePicker palette;             // the song's colours
    juce::TextButton libraryButton { "Library" };
    juce::TextButton addSongButton { "+ Song" }, deleteSongButton { "Delete" }, upButton { "Up" }, downButton { "Down" };
    juce::TextButton toSetTab;                   // the app: in the place of those four
    juce::ListBox songList { "songs", this };
    juce::TextEditor songName, partName;
    juce::Viewport partViewport;
    PartList parts;
    GettingStarted gettingStarted;
    bool showingSteps = false;
    void updateSteps();
    juce::TextButton removePartButton { "Remove part" };
    // the part's musical fades: fade in (over its look's), fade out before the next part, ramp over the part
    juce::Label fadeInLbl, fadeOutLbl, rampLbl;
    juce::ComboBox fadeInBox, fadeOutBox, rampBox;
    void showPartFades();
    void editPartFades (std::function<void (SongPart&)>);
    juce::TextButton prevButton { "Prev" }, nextButton { "Next" };

    int shownSongs = -1, shownSong = -2, shownPart = -2, shownParts = -1;
};

} // namespace sl::ui
