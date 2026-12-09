#pragma once

#include "Visualizer.h"
#include "SongPanel.h"
#include "FlashBar.h"

namespace sl::ui
{

//==============================================================================
class PresetPanel : public juce::Component
{
public:
    PresetPanel (HedronProcessor&, UiState&);

    void refresh();                         // active highlight, names; cheap, called by a timer
    void mouseDrag (const juce::MouseEvent&) override;
    void invalidate() { shownActive = -2; } // reload name/fade fields on the next refresh
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void paint (juce::Graphics&) override;

private:
    void showPadMenu (int presetIndex);
    void loadActiveIntoFields();
    void showSet (bool user);
    void copyToMyLooks (int presetIndex);
    int padIndex (int i) const { return state.libraryBase() + state.bank * kPadsPerBank + i; }

    HedronProcessor& processor;
    UiState& state;

    juce::Label title, bankLabel, nameLabel, fadeLabel, hint;
    juce::OwnedArray<juce::TextButton> bankButtons, pads;
    juce::TextEditor nameEditor;
    FineSlider fadeSlider;
    juce::ComboBox fadeMode;   // "Time (ms)" or a note value
    juce::TextButton copyButton { "Copy" }, pasteButton { "Paste" }, clearButton { "Clear" };
    juce::TextButton factorySet { "Factory" }, userSet { "My looks" }, toMine { "Copy to My looks" };
    juce::ToggleButton unlockFactory { "Edit factory" };
    juce::Label lockNote;
    // My looks follow the rig: whether this one does (or why not), and the lock that keeps it exactly as made
    juce::Label rigLine;
    juce::ToggleButton keepAsMade { "Keep exactly as made" };
    void refreshRigLine (int active);

    int shownActive = -1;
    std::unique_ptr<Preset> clipboard;
};

//==============================================================================
class ChannelPanel : public juce::Component
{
public:
    ChannelPanel (HedronProcessor&, UiState&);

    void rebuild();
    void resized() override;
    void paint (juce::Graphics&) override;

    struct Row;

    // channel-row selection: edits on a selected row go to every selected row
    bool isRowSelected (int ci) const { return std::find (selectedRows.begin(), selectedRows.end(), ci) != selectedRows.end(); }
    /** File-explorer style: click = only this, shift = range from the last click, cmd/ctrl = add or remove one. */
    void clickRow (int ci, juce::ModifierKeys mods);
    void selectRows (std::function<bool (ChannelKind)> pick);
    std::vector<int> rowsToEdit (int ci) const;
    enum class Control { Value, Shape, Rate, High, Phase };
    void mirrorFrom (const Row& source, Control which);

private:
    void applyColour (juce::Colour c, bool white);
    void applyIntensity (bool full);
    void spreadPhase();
    void clearFx();

    HedronProcessor& processor;
    UiState& state;

    juce::Label title, selectionLabel, lockNote;
    juce::OwnedArray<juce::TextButton> swatches;
    juce::TextButton fullButton { "Full" }, offButton { "Off" }, spreadButton { "Spread phase" }, clearFxButton { "Clear FX" };
    juce::Label channelsLabel;
    juce::TextButton selColours { "Colours" }, selAll { "All" }, selNone { "None" };
    std::vector<int> selectedRows;
    int selectedRowsType = -1;   // fixture type the row selection belongs to
    int anchorRow = -1;          // last plainly clicked or cmd-clicked row, for shift-click ranges
    juce::Viewport viewport;
    juce::Component rowHolder;
    juce::OwnedArray<Row> rows;
};

//==============================================================================
class ShowPage : public juce::Component,
                 private juce::ChangeListener
{
public:
    ShowPage (HedronProcessor&, UiState&);
    ~ShowPage() override;

    void tick (const DmxFrame&);
    void resized() override;
    /** A getting-started step asks for another tab. */
    std::function<void (int)> onGoToTab;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    HedronProcessor& processor;
    UiState& state;
    SongPanel songs;
    PresetPanel presets;          // the look library, shown as an extra column when opened
    bool libraryOpen = false;
    Visualizer visualizer;
    FlashBar flashBar;
    ChannelPanel channels;
    int lastActive = -1;
    int lastPatch = -1;
};

} // namespace sl::ui
