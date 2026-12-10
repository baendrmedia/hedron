#pragma once

#include "Visualizer.h"
#include "SongPanel.h"
#include "FlashBar.h"

#include <map>

namespace sl::ui
{

//==============================================================================
/** A look in the library: a little picture of the look on the rig (every light where it stands, in the colour and
    brightness the look gives it), its name under it. Looks that light nothing on this rig are dimmed. The button's
    text stays "name\nnote" (what a script or a screen reader finds it by); only the drawing is its own. */
class LookPad : public juce::TextButton
{
public:
    /** Sets what the pad shows; the picture is drawn again only when `key` (the look and the rig) changes. */
    void setLook (uint64_t key, const LookPreview& preview, bool nothingHere, bool moodDimmed);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    bool lightsNothing() const { return nothing; }

private:
    LookPreview preview;
    uint64_t key = 0;
    bool hasLook = false, nothing = false, offMood = false;
    juce::Image picture;          // the cached picture, at the size and scale it was drawn for
    uint64_t pictureKey = 0;
    bool pictureGlass = false;
};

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
    void showStarter();
    int padIndex (int i) const;
    void refreshPads (int active);

    HedronProcessor& processor;
    UiState& state;

    juce::Label title, bankLabel, nameLabel, fadeLabel, hint;
    juce::OwnedArray<juce::TextButton> bankButtons, moodButtons;
    juce::OwnedArray<LookPad> pads;
    juce::Label starterLine;      // the Starter page's line, where the banks are
    juce::TextEditor nameEditor;
    FineSlider fadeSlider;
    juce::ComboBox fadeMode;   // "Time (ms)" or a note value
    juce::TextButton copyButton { "Copy" }, pasteButton { "Paste" }, clearButton { "Clear" };
    juce::TextButton starterSet { "Starter" }, factorySet { "Factory" }, userSet { "My looks" }, toMine { "Copy to My looks" };
    juce::ToggleButton unlockFactory { "Edit factory" };
    juce::Label lockNote;
    // My looks follow the rig: whether this one does (or why not), and the lock that keeps it exactly as made
    juce::Label rigLine;
    juce::ToggleButton keepAsMade { "Keep exactly as made" };
    void refreshRigLine (int active);

    int shownActive = -1;
    std::unique_ptr<Preset> clipboard;
    bool fieldsShown = true;      // name, fade, Copy/Paste/Clear: shown for a look that can be changed
    int nothingOnPage = 0;        // looks on the page that light nothing on this rig
    // each look's preview, worked out once per look and rig (a key of both)
    struct PadCache { uint64_t key = 0; bool valid = false; LookPreview preview; bool nothing = false; juce::String note; int moods = 0; };
    std::map<int, PadCache> padCache;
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
