#pragma once

#include "UiCommon.h"

namespace sl::ui
{

/** How MIDI comes in (preset switching) and how DMX goes out as MIDI (DoReMiDi mapping). */
class MidiPage : public juce::Component
{
public:
    explicit MidiPage (HedronProcessor&);
    ~MidiPage() override;

    void tick();
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void loadFromShow();
    void updateSheet();
    void loadTempo();
    void loadBoxSetup();
    void saveBoxSetup();
    void updateBoxStatus();
    void fillTableFromNumbering (MidiEncodeMode scheme);
    void loadTableFile();
    void saveTableFile();
    void setTableEntry (int dmxChannel, int status, int number);
    void showTableOrSheet();

    HedronProcessor& processor;
    int lastPatch = -1;
    OutputMode shownOut = OutputMode::Off;   // Art-Net / sACN: the universe row shows

    juce::Label inTitle, outTitle, sheetTitle;
    juce::Label tempoLbl, tapLbl, flashLbl;
    FineSlider flashNote;
    juce::ComboBox tempoSource;
    FineSlider tapCC;
    juce::Label chLbl, notesLbl, firstLbl, masterLbl, blackoutLbl, nextLbl, prevLbl, songLbl, bpmLbl, encLbl, baseLbl, u2Lbl, offsetLbl, rateLbl, outHint;
    juce::ComboBox inChannel, notesSelect, encode, universe2;
    FineSlider firstNote, masterCC, blackoutCC, nextCC, prevCC, songCC, bpm, baseChannel, offset, rate;
    juce::ToggleButton programChange { "Program change selects songs (or looks)" };
    juce::TextEditor sheet;
    juce::TextButton copySheet { "Copy mapping sheet" }, exportNames { "Export note names" };
    juce::Label stageTitle, oscLbl, stagePlayLbl, stageNextLbl, stagePrevLbl, stagePanicLbl;
    juce::Label appHint;   // the app: where the foot switch's commands are set
    FineSlider oscPort, stagePlay, stageNext, stagePrev, stagePanic;
    juce::TextButton loadBox { "Load box setup" }, saveBox { "Save box setup" };
    juce::Label boxStatus;
    juce::Label netLbl;
    FineSlider netUniverse;
    std::unique_ptr<juce::FileChooser> chooser;

    // Own table: one row per patched channel, its message picked by hand (shown instead of the sheet)
    struct MappingTable;
    std::unique_ptr<MappingTable> table;
    juce::TextButton fillNotes { "Fill with notes" }, fillCCs { "Fill with CCs" }, loadTable { "Load table..." }, saveTable { "Save table..." };
};

} // namespace sl::ui
