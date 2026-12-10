#pragma once

#include "UiCommon.h"
#include "NumberField.h"

namespace sl::ui
{

/** A channel kind for a drop-down: "Strobe  -  strobe / shutter". */
juce::String kindDescription (ChannelKind);

/** The channels of a fixture type, one row each in DMX order: what the channel does (a drop-down with a short
    explanation), move up/down and remove; "+ Add channel" at the end. */
class ChannelRowsEditor : public juce::Component
{
public:
    ChannelRowsEditor();

    void setChannels (std::vector<ChannelKind>);
    const std::vector<ChannelKind>& getChannels() const { return kinds; }
    std::function<void()> onChange;

    void resized() override;
    void paint (juce::Graphics&) override;
    int preferredHeight() const { return (int) kinds.size() * rowH + rowH + 6; }

private:
    struct Row { juce::Label number; juce::ComboBox kind; juce::TextButton up { "Up" }, down { "Down" }, remove { "X" }; };
    void rebuild();
    void changed() { if (onChange) onChange(); }

    static constexpr int rowH = 30;
    std::vector<ChannelKind> kinds;
    juce::OwnedArray<Row> rows;
    juce::TextButton addButton { "+ Add channel" };
};

/** Fixtures (what's plugged in where) and fixture types (what channels a light has). */
class PatchPage : public juce::Component,
                  public juce::FileDragAndDropTarget,
                  private juce::ListBoxModel,
                  private juce::ChangeListener
{
public:
    PatchPage (HedronProcessor&, UiState&);
    ~PatchPage() override;

    void tick();
    void resized() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void newBlankType() { openTypes (true); if (blankTypeButton.onClick) blankTypeButton.onClick(); }
    /** A fixture type from a photo of the light's DMX chart: the chart reader opens on this picture. */
    void readChartPhoto (const juce::File&);

    // a photo of a DMX chart dropped on the tab opens the chart reader
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dropHover = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void selectFixtureForTest (int row) { list.selectRow (row); loadSelectedFixture(); }
    /** Test each light: one light at a time goes white, named here, so you can check the addresses. */
    void stopLightTest();
    std::function<void (const juce::String& section)> onHelp;   // opens the manual at a section

private:
    // ListBoxModel
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void refreshAll();
    void refreshTypeCombos();
    void fillTypeCombo (juce::ComboBox&, const juce::StringArray& names);
    static int typeIndexIn (const juce::ComboBox& c) { return c.getSelectedId() - 1; }
    static void showType (juce::ComboBox& c, int typeIndex) { c.setSelectedId (typeIndex + 1, juce::dontSendNotification); }
    void addTypePicked();                // the add form's type: its name, its channels, the channel count lit
    void refreshAddInfo();
    void pickByChannels (int count);     // the next of the cheap pars' modes with that many channels
    void refreshAddressHint();
    void showEmptyState (bool empty);
    void openTypes (bool open);          // the fixture-type editor, folded away until it's wanted
    void loadSelectedFixture();
    void loadType (int typeIndex);
    void addFixtures();
    void saveType (bool asNew);
    void addTypeFromChart (const FixtureType&);
    void deleteType();
    void deleteSelected();
    void duplicateSelected();

    HedronProcessor& processor;
    UiState& state;
    bool syncing = false;
    int lastPatch = -1;
    juce::TextButton testLightsButton { "Test each light" };
    juce::Label testInfo;
    int testIndex = -1;
    double testNextAt = 0.0;
    void stepLightTest();

    // the set's light rigs (the app): which one this place plays with, new / rename / delete
    juce::Label rigLbl, rigNote;
    juce::ComboBox rigCombo;
    bool showsRigs() const;            // the app only (the plugin plays the set's rig in use)
    void refreshRigs();
    void rigPicked();
    void newRig();
    void renameRig();
    void deleteRig();
    int rigTicks = 0;

    // fixture list
    juce::Label listTitle;
    juce::ListBox list { "fixtures", this };
    juce::Label problems;
    juce::Label addressHint;   // where to set the picked lights' addresses on their displays

    // no lights yet: what to do, big and plain
    juce::Label emptyTitle, emptyHelp;
    juce::TextButton emptyAddButton { "Add a light" }, emptyDemoButton { "Load the demo rig" };
    bool shownEmpty = false;
    juce::Rectangle<int> addArea;   // the add form (lit for a moment by Add a light)
    double addLitUntil = 0.0;

    // selected fixture
    juce::Label editTitle, nameLbl, typeLbl, roleLbl, addrLbl, aimLbl, sizeLbl, rotLbl, curveLbl;
    juce::ComboBox roleCombo, curveCombo;
    juce::TextEditor nameEdit;
    juce::ComboBox typeCombo, universeCombo;
    NumberField addrSlider, aimSlider, sizeSlider, rotSlider;   // numbers you type or drag (not levels: no LED bars)
    juce::ToggleButton faceToggle { "Faces the audience" }, faceBandToggle { "Faces the band" }, standToggle { "On a stand" };
    juce::ToggleButton houseToggle { "House light (warm white, only its brightness follows the show)" };
    juce::TextButton deleteButton { "Delete" }, duplicateButton { "Duplicate" };

    // add: find the light (library, photo of its chart, or by channel count), how many, where, its name
    juce::Label addTitle, findLbl, channelsLbl, addTypeLbl, addChannels, addCountLbl, addAddrLbl, addNameLbl;
    juce::OwnedArray<juce::TextButton> countButtons;   // 3, 4, 5 ... channels
    std::vector<int> counts;
    juce::ComboBox addType;
    NumberField addCount, addAddr;
    juce::TextEditor addName;
    juce::TextButton addButton { "Add 1 light" }, demoButton { "Load demo rig" };

    // types
    juce::Label typesTitle, tNameLbl, tShapeLbl, tChannelsLbl, typeHelp, typeError;
    juce::ComboBox typePicker, tShape;
    juce::TextEditor tName;
    ChannelRowsEditor channelRows;
    juce::Viewport channelView;
    juce::TextButton saveTypeButton { "Save type" }, newTypeButton { "Save as new type" }, deleteTypeButton { "Delete type" };
    juce::TextButton blankTypeButton { "New" }, typeAsTextButton { "As text..." }, typeHelpButton { "Help" }, libraryButton { "From library..." };
    juce::TextButton chartButton { "From a photo of its DMX chart..." };
    juce::TextButton editTypesButton { "Edit this light's channels..." }, closeTypesButton { "Close" };
    bool typesOpen = false;
    std::vector<juce::Component*> typeEditor() ;
    std::unique_ptr<juce::FileChooser> chartChooser;
    std::unique_ptr<juce::Component> chartSheet;   // the chart reader, over the whole window while it's up
    bool dropHover = false;
    juce::Rectangle<int> typesArea;   // the fixture types' part of the tab (lit while a photo is dragged over)
};

} // namespace sl::ui
