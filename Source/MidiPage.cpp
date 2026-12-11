#include "MidiPage.h"
#include "HostText.h"
#include "MidiDmxEncoder.h"
#include "FilePick.h"

namespace sl::ui
{

static void bar (juce::Slider& s, double lo, double hi, double step = 1.0)
{
    s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (lo, hi, step);
}

//==============================================================================
/** Own table: a row per patched DMX channel (the light, what the channel does) and the MIDI message it goes out as,
    picked in three boxes: Note / CC / Aftertouch / Off, the MIDI channel, the number. */
struct MidiPage::MappingTable final : juce::Component, private juce::ListBoxModel
{
    struct Line { int dmx = 0; juce::String address, light, kind; };

    struct Row final : juce::Component
    {
        explicit Row (MappingTable& t) : owner (t)
        {
            info.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), isPlain() ? 14.0f : 12.0f, juce::Font::plain));
            info.setColour (juce::Label::textColourId, colours::text);
            info.setInterceptsMouseClicks (false, false);
            what.addItem ("Note", 1);
            what.addItem ("CC", 2);
            what.addItem ("Aftertouch", 3);
            what.addItem ("Off", 4);
            for (int c = 1; c <= 16; ++c) channel.addItem ("Ch " + juce::String (c), c);
            what.onChange = [this] { changed(); };
            channel.onChange = [this] { changed(); };
            number.onChange = [this] { changed(); };
            for (juce::Component* c : { (juce::Component*) &info, (juce::Component*) &what, (juce::Component*) &channel, (juce::Component*) &number })
                addAndMakeVisible (c);
        }

        void show (int r)
        {
            row = r;
            if (! juce::isPositiveAndBelow (r, (int) owner.lines.size())) { setVisible (false); return; }
            setVisible (true);
            const auto& l = owner.lines[(size_t) r];
            const int m = owner.cfg.boxMessageFor (l.dmx);
            const int status = m >> 8, type = status & 0xf0;
            info.setText ("DMX " + l.address.paddedLeft (' ', 5) + "  " + l.light + "  " + l.kind, juce::dontSendNotification);
            info.setColour (juce::Label::textColourId, m == 0 ? colours::hot : colours::text);
            const int kind = m == 0 ? 4 : type == 0xb0 ? 2 : type == 0xa0 ? 3 : 1;
            what.setSelectedId (kind, juce::dontSendNotification);
            // numbers: note names for notes
            number.clear (juce::dontSendNotification);
            for (int n = 0; n < 128; ++n)
                number.addItem (kind == 1 ? juce::String (n) + "  " + juce::MidiMessage::getMidiNoteName (n, true, true, 4) : juce::String (n), n + 1);
            channel.setSelectedId (m == 0 ? owner.cfg.baseChannel : (status & 0x0f) + 1, juce::dontSendNotification);
            number.setSelectedId ((m == 0 ? 0 : (m & 0x7f)) + 1, juce::dontSendNotification);
            channel.setEnabled (m != 0);
            number.setEnabled (m != 0);
            // (no title is part of another's: "DMX 1 kind" isn't in "DMX 10 kind")
            what.setTitle ("DMX " + l.address + " kind");
            channel.setTitle ("DMX " + l.address + " MIDI channel");
            number.setTitle ("DMX " + l.address + " number");
        }

        void changed()
        {
            if (! juce::isPositiveAndBelow (row, (int) owner.lines.size())) return;
            const int kind = what.getSelectedId();
            const int type = kind == 2 ? 0xb0 : kind == 3 ? 0xa0 : kind == 1 ? 0x90 : 0;
            const int ch = juce::jlimit (1, 16, channel.getSelectedId());
            const int num = juce::jlimit (0, 127, number.getSelectedId() - 1);
            owner.onEdit (owner.lines[(size_t) row].dmx, type == 0 ? 0 : (type | (ch - 1)), num);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (2, 2);
            number.setBounds (r.removeFromRight (110));
            r.removeFromRight (6);
            channel.setBounds (r.removeFromRight (80));
            r.removeFromRight (6);
            what.setBounds (r.removeFromRight (110));
            r.removeFromRight (6);
            info.setBounds (r);
        }

        MappingTable& owner;
        int row = -1;
        juce::Label info;
        juce::ComboBox what, channel, number;
    };

    MappingTable()
    {
        list.setModel (this);
        list.setRowHeight (28);
        list.setTitle ("Mapping table");
        list.setColour (juce::ListBox::backgroundColourId, colours::bg);
        list.setOutlineThickness (1);
        addAndMakeVisible (list);
    }

    void load (const Show& s)
    {
        cfg = s.output;
        lines.clear();
        for (auto& f : s.fixtures)
            if (auto* type = s.typeOf (f))
                for (int c = 0; c < type->numChannels(); ++c)
                {
                    const int ch = f.firstChannel() + c;
                    if (juce::isPositiveAndBelow (ch, kChannels))
                        lines.push_back ({ ch, MidiDmxEncoder::dmxAddress (ch), f.name, kindName (type->channels[(size_t) c]) });
                }
        list.updateContent();
        for (int r = 0; r < getNumRows(); ++r)
            if (auto* row = dynamic_cast<Row*> (list.getComponentForRowNumber (r))) row->show (r);
        list.repaint();
    }

    int getNumRows() override { return (int) lines.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int r, bool, juce::Component* existing) override
    {
        auto* row = dynamic_cast<Row*> (existing);
        if (row == nullptr) { delete existing; row = new Row (*this); }
        row->show (r);
        return row;
    }

    void resized() override { list.setBounds (getLocalBounds()); }

    juce::ListBox list;
    OutputSettings cfg;
    std::vector<Line> lines;
    std::function<void (int dmx, int status, int number)> onEdit;
};

MidiPage::~MidiPage() = default;

MidiPage::MidiPage (HedronProcessor& p) : processor (p)
{
    styleHeading (inTitle, "MIDI in");
    styleSectionLabel (notesLbl, "Notes select");
    styleSectionLabel (nextLbl, "Next part CC (-1 = off)");
    styleSectionLabel (prevLbl, "Previous part CC (-1 = off)");
    styleSectionLabel (songLbl, "Song CC (value = song number - 1)");
    styleHeading (outTitle, "MIDI out (to the DMX box)");
    styleHeading (sheetTitle, "Mapping sheet");
    styleSectionLabel (chLbl, "Listen on channel");
    styleSectionLabel (firstLbl, "Note for part 1 / look A1");
    styleSectionLabel (masterLbl, "Master CC (-1 = off)");
    styleSectionLabel (blackoutLbl, "Blackout CC (-1 = off)");
    styleSectionLabel (bpmLbl, "Tapped / fixed tempo");
    styleSectionLabel (tempoLbl, "Tempo");
    styleSectionLabel (tapLbl, "Tap tempo CC (-1 = off)");
    for (auto* l : { &tempoLbl, &tapLbl }) addAndMakeVisible (*l);
    styleSectionLabel (flashLbl, "Note for flash F1 (-1 = off)");
    addAndMakeVisible (flashLbl);
    bar (flashNote, -1, 128 - kNumFlashes);
    flashNote.textFromValueFunction = [] (double v)
    {
        return v < 0 ? juce::String ("off") : juce::String ((int) v) + "  (" + juce::MidiMessage::getMidiNoteName ((int) v, true, true, 4) + ", " + juce::String (kNumFlashes) + " notes)";
    };
    flashNote.onValueChange = [this] { processor.editShow ([v = (int) flashNote.getValue()] (Show& s) { s.midiIn.flashFirstNote = v; }); };
    addAndMakeVisible (flashNote);
    tempoSource.addItem (runningAsApp() ? "Follow the set" : "Follow the host (DAW)", 1);
    tempoSource.addItem ("Tapped / fixed tempo", 2);
    tempoSource.onChange = [this] { processor.editShow ([v = tempoSource.getSelectedItemIndex() == 0] (Show& s) { s.midiIn.followHost = v; }); };
    addAndMakeVisible (tempoSource);
    bar (tapCC, -1, 127);
    tapCC.onValueChange = [this] { processor.editShow ([v = (int) tapCC.getValue()] (Show& s) { s.midiIn.tapCC = v; }); };
    addAndMakeVisible (tapCC);
    styleSectionLabel (encLbl, "Send DMX as");
    styleSectionLabel (baseLbl, "First MIDI channel");
    styleSectionLabel (u2Lbl, "Universe 2 (DMX 2/1) on");
    styleSectionLabel (offsetLbl, "Note / CC for DMX 1");
    styleSectionLabel (rateLbl, "Frames per second");
    for (auto* l : { &notesLbl, &nextLbl, &prevLbl, &songLbl }) addAndMakeVisible (*l);
    for (auto* l : { &inTitle, &outTitle, &sheetTitle, &chLbl, &firstLbl, &masterLbl, &blackoutLbl, &bpmLbl, &encLbl, &baseLbl, &u2Lbl, &offsetLbl, &rateLbl })
        addAndMakeVisible (*l);

    inChannel.addItem ("All channels", 1);
    for (int i = 1; i <= 16; ++i) inChannel.addItem ("Channel " + juce::String (i), i + 1);
    inChannel.onChange = [this] { processor.editShow ([c = inChannel.getSelectedItemIndex()] (Show& s) { s.midiIn.channel = juce::jmax (0, c); }); };

    notesSelect.addItem ("Parts of the current song", 1);
    notesSelect.addItem ("Looks from the library", 2);
    notesSelect.onChange = [this] { processor.editShow ([v = notesSelect.getSelectedItemIndex() == 0] (Show& s) { s.midiIn.notesSelectParts = v; }); };
    bar (nextCC, -1, 127);
    nextCC.onValueChange = [this] { processor.editShow ([v = (int) nextCC.getValue()] (Show& s) { s.midiIn.nextCC = v; }); };
    bar (prevCC, -1, 127);
    prevCC.onValueChange = [this] { processor.editShow ([v = (int) prevCC.getValue()] (Show& s) { s.midiIn.prevCC = v; }); };
    bar (songCC, -1, 127);
    songCC.onValueChange = [this] { processor.editShow ([v = (int) songCC.getValue()] (Show& s) { s.midiIn.songCC = v; }); };
    for (juce::Component* c : { (juce::Component*) &notesSelect, (juce::Component*) &nextCC, (juce::Component*) &prevCC, (juce::Component*) &songCC })
        addAndMakeVisible (c);

    bar (firstNote, 0, 127);
    firstNote.textFromValueFunction = [] (double v) { return juce::String ((int) v) + "  (" + juce::MidiMessage::getMidiNoteName ((int) v, true, true, 4) + ")"; };
    firstNote.onValueChange = [this] { processor.editShow ([v = (int) firstNote.getValue()] (Show& s) { s.midiIn.firstNote = v; }); };
    bar (masterCC, -1, 127);
    masterCC.onValueChange = [this] { processor.editShow ([v = (int) masterCC.getValue()] (Show& s) { s.midiIn.masterCC = v; }); };
    bar (blackoutCC, -1, 127);
    blackoutCC.onValueChange = [this] { processor.editShow ([v = (int) blackoutCC.getValue()] (Show& s) { s.midiIn.blackoutCC = v; }); };
    bar (bpm, 20, 300, 0.5);
    bpm.setTextValueSuffix (" BPM");
    bpm.onValueChange = [this] { processor.editShow ([v = (float) bpm.getValue()] (Show& s) { s.midiIn.freeBpm = v; }); };
    programChange.onClick = [this] { processor.editShow ([v = programChange.getToggleState()] (Show& s) { s.midiIn.programChange = v; }); };

    encode.addItem ("Note + velocity", 1);
    encode.addItem ("Control change", 2);
    encode.addItem ("Own table (per channel)", 3);
    encode.setTitle ("Send DMX as");
    encode.onChange = [this]
    {
        const int v = encode.getSelectedItemIndex();
        const bool haveTable = processor.readShow ([] (const Show& s) { for (auto m : s.output.boxMap) if (m != 0) return true; return false; });
        if (v == 2 && ! haveTable)
        {
            // no table yet: it starts as the numbering that was on (notes, or CCs), every channel then changeable
            const auto was = processor.readShow ([] (const Show& s) { return s.output.encode; });
            fillTableFromNumbering (was);
            return;
        }
        processor.editShow ([v] (Show& s) { s.output.encode = (MidiEncodeMode) juce::jmax (0, v); });
        processor.applyOutputSettings();
        updateSheet();
        updateBoxStatus();
        showTableOrSheet();
    };
    bar (baseChannel, 1, 16);
    baseChannel.onValueChange = [this] { processor.editShow ([v = (int) baseChannel.getValue()] (Show& s) { s.output.baseChannel = v; }); processor.applyOutputSettings(); updateSheet(); };
    universe2.addItem ("Next MIDI channel on", 1);
    for (int ch = 1; ch <= 16; ++ch)
        universe2.addItem ("MIDI channel " + juce::String (ch), ch + 1);
    universe2.setTooltip ("Where the box's second DMX output starts: straight after universe 1, or on a MIDI channel of its own "
                          "(numbered from note / CC above again)");
    universe2.onChange = [this]
    {
        processor.editShow ([v = universe2.getSelectedId() - 1] (Show& s) { s.output.universe2Channel = juce::jmax (0, v); });
        processor.applyOutputSettings();
        updateSheet();
    };
    bar (offset, 0, 127);
    offset.onValueChange = [this] { processor.editShow ([v = (int) offset.getValue()] (Show& s) { s.output.noteOffset = v; }); processor.applyOutputSettings(); updateSheet(); };
    styleSectionLabel (netLbl, "Universe of DMX 1");
    bar (netUniverse, 0, 63998);
    netUniverse.setTitle ("Network universe");
    netUniverse.setTooltip ("The universe DMX 1-512 goes out as over the network (513-1024 as the next one). "
                            "Ask the venue's light tech which one is free for you. Art-Net counts from 0, sACN from 1.");
    netUniverse.onValueChange = [this]
    {
        const int v = (int) netUniverse.getValue();
        processor.editShow ([v] (Show& s)
        {
            if (s.output.mode == OutputMode::Sacn) s.output.sacnUniverse = juce::jlimit (1, 63998, v);
            else s.output.artNetUniverse = juce::jlimit (0, 32766, v);
        });
        processor.applyOutputSettings();
    };
    addChildComponent (netLbl);
    addChildComponent (netUniverse);
    bar (rate, 5, 44);
    rate.onValueChange = [this] { processor.editShow ([v = (float) rate.getValue()] (Show& s) { s.output.rateHz = v; }); processor.applyOutputSettings(); };

    for (juce::Component* c : { (juce::Component*) &inChannel, (juce::Component*) &firstNote, (juce::Component*) &masterCC,
                                (juce::Component*) &blackoutCC, (juce::Component*) &bpm, (juce::Component*) &programChange,
                                (juce::Component*) &encode, (juce::Component*) &baseChannel, (juce::Component*) &universe2, (juce::Component*) &offset, (juce::Component*) &rate })
        addAndMakeVisible (c);

    outHint.setText ("OWN TABLE: each channel's message by hand (on the right), for a box with its own layout. "
                     "LOAD / SAVE BOX SETUP: the DoReMiDi's own setup file. MIDI values are 0-127: each step is 2 DMX steps.",
                     juce::dontSendNotification);
    outHint.setFont (fonts::mono (11.0f));
    outHint.setColour (juce::Label::textColourId, colours::dim);
    outHint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (outHint);

    sheet.setMultiLine (true);
    sheet.setReadOnly (true);
    sheet.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), isPlain() ? 14.0f : 12.0f, juce::Font::plain));
    addAndMakeVisible (sheet);
    styleHeading (stageTitle, runningAsApp() ? "Stage mode: foot switch" : "Stage mode (REAPER remote)");
    styleSectionLabel (oscLbl, "REAPER OSC port (-1 = off)");
    styleSectionLabel (stagePlayLbl, "Play/stop CC");
    styleSectionLabel (stagePanicLbl, "Stop + blackout CC");
    styleSectionLabel (stageNextLbl, "Next song CC");
    styleSectionLabel (stagePrevLbl, "Previous song CC");
    oscPort.setTooltip (forHost ("The port REAPER listens on for OSC (REAPER: Preferences > Control/OSC/web > Add > OSC, Local listen port)."));
    bar (oscPort, -1, 65535);
    oscPort.onValueChange = [this] { processor.editShow ([v = (int) oscPort.getValue()] (Show& s) { s.midiIn.oscPort = v; }); };
    struct CcRow { FineSlider* s; int MidiInSettings::* m; };
    for (auto cr : { CcRow { &stagePlay, &MidiInSettings::stagePlayCC }, CcRow { &stageNext, &MidiInSettings::stageNextSongCC },
                     CcRow { &stagePrev, &MidiInSettings::stagePrevSongCC }, CcRow { &stagePanic, &MidiInSettings::stagePanicCC } })
    {
        bar (*cr.s, -1, 127);
        cr.s->onValueChange = [this, cr] { processor.editShow ([v = (int) cr.s->getValue(), m = cr.m] (Show& s) { s.midiIn.*m = v; }); };
    }
    for (juce::Component* c : { (juce::Component*) &stageTitle, (juce::Component*) &oscLbl, (juce::Component*) &stagePlayLbl,
                                (juce::Component*) &stagePanicLbl, (juce::Component*) &stageNextLbl, (juce::Component*) &stagePrevLbl,
                                (juce::Component*) &oscPort, (juce::Component*) &stagePlay, (juce::Component*) &stageNext,
                                (juce::Component*) &stagePrev, (juce::Component*) &stagePanic })
        addAndMakeVisible (c);
    // (the app plays the set itself: no OSC port to REAPER)
    oscLbl.setVisible (! runningAsApp());
    oscPort.setVisible (! runningAsApp());
    if (runningAsApp())
    {
        // Play / stop, the song and part steps are the foot switch's commands in the app (learned per pedal, kept
        // with the app's settings): these numbers would be a second, dead set of them
        for (juce::Component* c : { (juce::Component*) &stagePlayLbl, (juce::Component*) &stagePanicLbl, (juce::Component*) &stageNextLbl, (juce::Component*) &stagePrevLbl,
                                    (juce::Component*) &stagePlay, (juce::Component*) &stageNext, (juce::Component*) &stagePrev, (juce::Component*) &stagePanic,
                                    (juce::Component*) &nextLbl, (juce::Component*) &prevLbl, (juce::Component*) &songLbl,
                                    (juce::Component*) &nextCC, (juce::Component*) &prevCC, (juce::Component*) &songCC })
            c->setVisible (false);
        inTitle.setText ("MIDI in: the controller that plays the lights", juce::dontSendNotification);
        appHint.setText ("Play / stop, next song, next part and the sample pads from a pedal: Set tab, Set menu > Foot switch... "
                         "(press Learn, then the pedal). The input chosen there also plays the lights with the numbers on the left: "
                         "flash pads, Master, Blackout and Tap.", juce::dontSendNotification);
        appHint.setFont (fonts::mono (14.0f));
        appHint.setColour (juce::Label::textColourId, colours::text);
        appHint.setJustificationType (juce::Justification::topLeft);
        appHint.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (appHint);
    }

    copySheet.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (sheet.getText()); };
    addAndMakeVisible (copySheet);
    exportNames.setTooltip (forHost ("Saves a note name file for your DAW, so its MIDI editor shows Part 1, Flash 5 Kick, Next part... "
                            "instead of note numbers. REAPER: MIDI editor, File > Note/CC names > Load."));
    exportNames.onClick = [this]
    {
        // REAPER keeps note name files in its MIDINoteNames folder; start there when it exists
        auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                          .getChildFile (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Application Support/REAPER/MIDINoteNames" : "REAPER/MIDINoteNames");
        if (! folder.isDirectory()) folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Save note names", folder.getChildFile ("Hedron.txt"), "*.txt");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            const auto text = processor.readShow ([] (const Show& sh) { return noteNameMap (sh); });
            if (! f.replaceWithText (text))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't save", f.getFullPathName());
        });
    };
    addAndMakeVisible (exportNames);

    table = std::make_unique<MappingTable>();
    table->onEdit = [this] (int dmx, int status, int number) { setTableEntry (dmx, status, number); };
    addChildComponent (*table);
    fillNotes.setTooltip ("Puts every patched channel in the table as a note, numbered with the boxes on the left (first MIDI channel, note for DMX 1)");
    fillCCs.setTooltip ("Puts every patched channel in the table as a control change, numbered with the boxes on the left");
    loadTable.setTooltip ("Reads a table from a text file: one line per channel, e.g. \"2/9, 14, cc, 20\"");
    saveTable.setTooltip ("Writes the table as a text file you can read, change and load again");
    fillNotes.onClick = [this] { fillTableFromNumbering (MidiEncodeMode::NoteVelocity); };
    fillCCs.onClick = [this] { fillTableFromNumbering (MidiEncodeMode::ControlChange); };
    loadTable.onClick = [this] { loadTableFile(); };
    saveTable.onClick = [this] { saveTableFile(); };
    for (auto* b : { &fillNotes, &fillCCs, &loadTable, &saveTable }) addChildComponent (*b);

    loadBox.onClick = [this] { loadBoxSetup(); };
    saveBox.onClick = [this] { saveBoxSetup(); };
    loadBox.setTooltip ("Read the .txt the DoReMiDi software exports, and send DMX the way the box is set up");
    saveBox.setTooltip ("Write a DoReMiDi setup covering every patched channel, to load into the box");
    addAndMakeVisible (loadBox);
    addAndMakeVisible (saveBox);
    boxStatus.setFont (fonts::mono (11.0f));
    boxStatus.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (boxStatus);

    loadFromShow();
}

void MidiPage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (8);
    paintPanel (g, r.removeFromLeft (420));
    r.removeFromLeft (8);
    paintPanel (g, r);
}

void MidiPage::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto left = r.removeFromLeft (420).reduced (10);
    r.removeFromLeft (8);
    auto right = r.reduced (10);

    auto row = [] (juce::Rectangle<int>& a, juce::Label& l, juce::Component& c)
    {
        auto line = a.removeFromTop (28);
        l.setBounds (line.removeFromLeft (juce::jmin (190, line.getWidth() * 55 / 100)));
        c.setBounds (line.reduced (0, 2));
    };

    inTitle.setBounds (left.removeFromTop (18));
    row (left, chLbl, inChannel);
    row (left, notesLbl, notesSelect);
    row (left, firstLbl, firstNote);
    row (left, flashLbl, flashNote);
    if (! runningAsApp())
    {
        row (left, nextLbl, nextCC);
        row (left, prevLbl, prevCC);
        row (left, songLbl, songCC);
    }
    row (left, masterLbl, masterCC);
    row (left, blackoutLbl, blackoutCC);
    row (left, tempoLbl, tempoSource);
    row (left, bpmLbl, bpm);
    row (left, tapLbl, tapCC);
    programChange.setBounds (left.removeFromTop (26));
    left.removeFromTop (8);

    outTitle.setBounds (left.removeFromTop (18));
    row (left, encLbl, encode);
    row (left, baseLbl, baseChannel);
    row (left, u2Lbl, universe2);
    row (left, offsetLbl, offset);
    row (left, rateLbl, rate);
    if (netUniverse.isVisible()) row (left, netLbl, netUniverse);
    {
        auto line = left.removeFromTop (30).reduced (0, 2);
        loadBox.setBounds (line.removeFromLeft (line.getWidth() / 2 - 3));
        saveBox.setBounds (line.removeFromRight (line.getWidth() - 6));
    }
    boxStatus.setBounds (left.removeFromTop (18));
    outHint.setBounds (left.withHeight (juce::jmax (58, left.getHeight())));   // (the app's Lights tab: what's left, four lines)

    stageTitle.setBounds (right.removeFromTop (18));
    {
        auto half = [&row] (juce::Rectangle<int>& a, juce::Label& l1, juce::Component& c1, juce::Label& l2, juce::Component& c2)
        {
            auto line = a.removeFromTop (28);
            auto left = line.removeFromLeft (line.getWidth() / 2 - 6);
            line.removeFromLeft (12);
            row (left, l1, c1);
            row (line, l2, c2);
        };
        if (runningAsApp()) appHint.setBounds (right.removeFromTop (62));
        else
        {
            row (right, oscLbl, oscPort);
            half (right, stagePlayLbl, stagePlay, stagePanicLbl, stagePanic);
            half (right, stageNextLbl, stageNext, stagePrevLbl, stagePrev);
        }
    }
    right.removeFromTop (14);
    sheetTitle.setBounds (right.removeFromTop (18));
    {
        auto row = right.removeFromBottom (30).reduced (0, 2);
        copySheet.setBounds (row.removeFromRight (160));
        row.removeFromRight (6);
        exportNames.setBounds (row.removeFromRight (160));
        // the own table's buttons on the left of the same row (Export note names makes room for them)
        const int w = juce::jmin (150, (row.getWidth() - 24) / 4);
        for (auto* b : { &fillNotes, &fillCCs, &loadTable, &saveTable })
        {
            b->setBounds (row.removeFromLeft (w));
            row.removeFromLeft (6);
        }
    }
    sheet.setBounds (right.withTrimmedBottom (6));
    table->setBounds (sheet.getBounds());
}

void MidiPage::loadFromShow()
{
    auto [mi, os] = processor.readShow ([] (const Show& s) { return std::pair (s.midiIn, s.output); });
    oscPort.setValue (mi.oscPort, juce::dontSendNotification);
    stagePlay.setValue (mi.stagePlayCC, juce::dontSendNotification);
    stageNext.setValue (mi.stageNextSongCC, juce::dontSendNotification);
    stagePrev.setValue (mi.stagePrevSongCC, juce::dontSendNotification);
    stagePanic.setValue (mi.stagePanicCC, juce::dontSendNotification);
    inChannel.setSelectedItemIndex (mi.channel, juce::dontSendNotification);
    notesSelect.setSelectedItemIndex (mi.notesSelectParts ? 0 : 1, juce::dontSendNotification);
    nextCC.setValue (mi.nextCC, juce::dontSendNotification);
    prevCC.setValue (mi.prevCC, juce::dontSendNotification);
    songCC.setValue (mi.songCC, juce::dontSendNotification);
    firstNote.setValue (mi.firstNote, juce::dontSendNotification);
    masterCC.setValue (mi.masterCC, juce::dontSendNotification);
    blackoutCC.setValue (mi.blackoutCC, juce::dontSendNotification);
    bpm.setValue (mi.freeBpm, juce::dontSendNotification);
    tempoSource.setSelectedItemIndex (mi.followHost ? 0 : 1, juce::dontSendNotification);
    tapCC.setValue (mi.tapCC, juce::dontSendNotification);
    flashNote.setValue (mi.flashFirstNote, juce::dontSendNotification);
    programChange.setToggleState (mi.programChange, juce::dontSendNotification);
    encode.setSelectedItemIndex ((int) os.encode, juce::dontSendNotification);
    baseChannel.setValue (os.baseChannel, juce::dontSendNotification);
    universe2.setSelectedId (os.universe2Channel + 1, juce::dontSendNotification);
    offset.setValue (os.noteOffset, juce::dontSendNotification);
    rate.setValue (os.rateHz, juce::dontSendNotification);
    shownOut = os.mode;
    const bool network = os.mode == OutputMode::ArtNet || os.mode == OutputMode::Sacn;
    if (network)
    {
        styleSectionLabel (netLbl, os.mode == OutputMode::Sacn ? "sACN universe of DMX 1" : "Art-Net universe of DMX 1");
        netUniverse.setRange (os.mode == OutputMode::Sacn ? 1 : 0, os.mode == OutputMode::Sacn ? 63998 : 32766, 1);
        netUniverse.setValue (os.mode == OutputMode::Sacn ? os.sacnUniverse : os.artNetUniverse, juce::dontSendNotification);
    }
    if (netUniverse.isVisible() != network)
    {
        netLbl.setVisible (network);
        netUniverse.setVisible (network);
        resized();
    }
    updateSheet();
    updateBoxStatus();
    showTableOrSheet();
}

void MidiPage::showTableOrSheet()
{
    const bool own = processor.readShow ([this] (const Show& s) { table->load (s); return s.output.encode == MidiEncodeMode::BoxSetup; });
    table->setVisible (own);
    sheet.setVisible (! own);
    for (auto* b : { &fillNotes, &fillCCs, &loadTable, &saveTable }) b->setVisible (own);
    exportNames.setVisible (! own);
    sheetTitle.setText (own ? "Mapping table" : "Mapping sheet", juce::dontSendNotification);
}

void MidiPage::setTableEntry (int dmxChannel, int status, int number)
{
    processor.editShow ([&] (Show& s)
    {
        MidiDmxEncoder::setTableEntry (s.output, dmxChannel, status, number);
        s.output.boxSetupName = {};   // (changed by hand: no longer that box setup)
        s.output.encode = MidiEncodeMode::BoxSetup;
    });
    processor.applyOutputSettings();
    updateSheet();
    updateBoxStatus();
    showTableOrSheet();
}

void MidiPage::fillTableFromNumbering (MidiEncodeMode scheme)
{
    const bool haveTable = processor.readShow ([] (const Show& s) { for (auto m : s.output.boxMap) if (m != 0) return true; return false; });
    auto fill = [this, scheme]
    {
        processor.editShow ([scheme] (Show& s)
        {
            MidiDmxEncoder::fillTable (s, s.output, scheme);
            s.output.boxSetupName = {};
            s.output.encode = MidiEncodeMode::BoxSetup;
        });
        processor.applyOutputSettings();
        loadFromShow();
    };
    const bool own = processor.readShow ([] (const Show& s) { return s.output.encode == MidiEncodeMode::BoxSetup; });
    if (! haveTable || ! own) { fill(); return; }
    // the table is in use: it's replaced as a whole, so ask
    auto* box = new juce::AlertWindow ("Fill the table again?",
                                       juce::String ("Every patched channel becomes a ") + (scheme == MidiEncodeMode::ControlChange ? "control change" : "note")
                                           + ", numbered with the boxes on the left. What you set by hand in the table goes.",
                                       juce::MessageBoxIconType::QuestionIcon);
    box->addButton ("Fill it", 1, juce::KeyPress (juce::KeyPress::returnKey));
    box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    box->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<MidiPage> (this), fill] (int r)
    {
        if (safe != nullptr && r == 1) fill();
    }), true);
}

void MidiPage::saveTableFile()
{
    pickFiles (chooser, "Save the MIDI table", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Hedron MIDI table.txt"), "*.txt",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [safe = juce::Component::SafePointer<MidiPage> (this)] (const juce::Array<juce::File>& picked)
    {
        if (safe == nullptr || picked.isEmpty()) return;
        auto& self = *safe;
        auto f = picked[0];
        if (! f.hasFileExtension ("txt")) f = f.withFileExtension ("txt");
        const auto text = self.processor.readShow ([] (const Show& s) { return MidiDmxEncoder::tableText (s, s.output); });
        if (! f.replaceWithText (text))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't save", "Couldn't write " + f.getFullPathName());
    });
}

void MidiPage::loadTableFile()
{
    pickFiles (chooser, "Load a MIDI table", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.txt;*.csv",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [safe = juce::Component::SafePointer<MidiPage> (this)] (const juce::Array<juce::File>& picked)
    {
        if (safe == nullptr || picked.isEmpty() || ! picked[0].existsAsFile()) return;
        auto& self = *safe;
        auto f = picked[0];
        OutputSettings trial;
        const auto read = MidiDmxEncoder::readTableText (f.loadFileAsString(), trial);
        if (read.mapped == 0)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Nothing in this table",
                                                    "Hedron found no line it could read in " + f.getFileName() + "."
                                                        + (read.problems.isEmpty() ? juce::String() : "\n\n" + read.problems.joinIntoString ("\n").substring (0, 600)));
            return;
        }
        self.processor.editShow ([&] (Show& s)
        {
            s.output.boxMap = trial.boxMap;
            s.output.boxSetupName = f.getFileNameWithoutExtension();
            s.output.encode = MidiEncodeMode::BoxSetup;
        });
        self.processor.applyOutputSettings();
        self.loadFromShow();
        if (! read.problems.isEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Table loaded",
                                                    juce::String (read.mapped) + " channels read. These lines were left out:\n\n"
                                                        + read.problems.joinIntoString ("\n").substring (0, 600));
    });
}

void MidiPage::updateBoxStatus()
{
    auto [encodeMode, name, mapped, missing] = processor.readShow ([] (const Show& s)
    {
        int n = 0;
        for (auto v : s.output.boxMap) if (v != 0) ++n;
        OutputSettings box = s.output;
        box.encode = MidiEncodeMode::BoxSetup;
        const int miss = s.output.boxMap.empty() ? 0 : (int) MidiDmxEncoder::unreachable (s, box).size();
        return std::tuple (s.output.encode, s.output.boxSetupName, n, miss);
    });

    juce::String t;
    juce::Colour c = colours::dim;
    if (mapped == 0)
        t = "No table yet (Own table, or Load box setup).";
    else
    {
        t << "Table" << (name.isNotEmpty() ? " from \"" + name + "\"" : juce::String()) << ": " << mapped << " channels mapped";
        if (missing > 0)
        {
            t << "\n" << missing << " patched channel" << (missing == 1 ? " isn't" : "s aren't") << " in it (marked !! and red)";
            if (encodeMode == MidiEncodeMode::BoxSetup) c = colours::hot;
        }
        else
            t << ", covers the whole rig";
    }
    boxStatus.setText (t, juce::dontSendNotification);
    boxStatus.setColour (juce::Label::textColourId, c);
}

static juce::File boxFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
}

void MidiPage::loadBoxSetup()
{
    chooser = std::make_unique<juce::FileChooser> ("Load DoReMiDi setup", boxFolder(), "*.txt");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;

        juce::MemoryBlock data;
        doremidi::Setup setup;
        juce::String err;
        if (! f.loadFileAsData (data) || ! doremidi::parse (data, setup, err))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't read the box setup",
                                                    err.isEmpty() ? "The file couldn't be opened." : err);
            return;
        }

        MidiDmxEncoder::BoxImport imp;
        processor.editShow ([&] (Show& s)
        {
            imp = MidiDmxEncoder::importBoxSetup (setup, s.output);
            s.output.boxSetupName = f.getFileNameWithoutExtension();
            s.output.encode = MidiEncodeMode::BoxSetup;
        });
        processor.applyOutputSettings();
        loadFromShow();

        juce::String note;
        if (imp.beyondUniverse > 0)
            note << imp.beyondUniverse << " rows map past DMX channel 1024, so they're left out.\n";
        if (imp.sameChannelTwice > 0)
            note << imp.sameChannelTwice << " rows map a DMX channel that's already mapped; the first one is used.\n";
        if (note.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Box setup loaded", note.trim());
    });
}

void MidiPage::saveBoxSetup()
{
    chooser = std::make_unique<juce::FileChooser> ("Save DoReMiDi setup", boxFolder().getChildFile ("Hedron box setup.txt"), "*.txt");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (! f.hasFileExtension ("txt")) f = f.withFileExtension ("txt");

        // number the rig with the note / CC scheme from the page (notes if the box file is selected)
        auto setup = processor.readShow ([] (const Show& s)
        {
            OutputSettings scheme = s.output;
            if (scheme.encode == MidiEncodeMode::BoxSetup) scheme.encode = MidiEncodeMode::NoteVelocity;
            return MidiDmxEncoder::makeBoxSetup (s, scheme);
        });

        const auto bytes = doremidi::write (setup);
        if (! f.replaceWithData (bytes.getData(), bytes.getSize()))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't save", "Couldn't write " + f.getFullPathName());
            return;
        }

        // from now on send exactly what that file tells the box
        processor.editShow ([&] (Show& s)
        {
            MidiDmxEncoder::importBoxSetup (setup, s.output);
            s.output.boxSetupName = f.getFileNameWithoutExtension();
            s.output.encode = MidiEncodeMode::BoxSetup;
        });
        processor.applyOutputSettings();
        loadFromShow();
    });
}

void MidiPage::updateSheet()
{
    auto text = processor.readShow ([] (const Show& s)
    {
        juce::String t;
        t << "Hedron -> MIDI-to-DMX mapping\n"
          << "Each DMX channel below is sent as the MIDI message next to it, value = DMX value / 2.\n"
          << "2/9 means universe 2 (the box's second output, DMX 513+), channel 9.\n\n";

        if (s.fixtures.empty())
            t << "(no fixtures patched yet)\n";

        for (auto& f : s.fixtures)
        {
            auto* type = s.typeOf (f);
            if (type == nullptr) continue;
            t << f.name << "  [" << type->name << "]\n";
            for (int c = 0; c < type->numChannels(); ++c)
            {
                const int ch = f.firstChannel() + c;
                const auto addr = (f.universe > 1 ? juce::String (f.universe) + "/" : juce::String()) + juce::String (f.address + c);
                t << "  DMX " << addr.paddedLeft (' ', 5) << "  "
                  << kindName (type->channels[(size_t) c]).paddedRight (' ', 13)
                  << MidiDmxEncoder::describe (s.output, ch) << "\n";
            }
            t << "\n";
        }
        return t;
    });
    sheet.setText (text, false);
}

void MidiPage::loadTempo()
{
    // a tap (button or MIDI) changes these behind the page's back
    if (isMouseButtonDown (true)) return;
    auto mi = processor.readShow ([] (const Show& s) { return s.midiIn; });
    if (! bpm.isMouseButtonDown()) bpm.setValue (mi.freeBpm, juce::dontSendNotification);
    tempoSource.setSelectedItemIndex (mi.followHost ? 0 : 1, juce::dontSendNotification);
}

void MidiPage::tick()
{
    loadTempo();
    const int pv = processor.getPatchVersion();
    const auto out = processor.readShow ([] (const Show& s) { return s.output.mode; });
    if (pv != lastPatch || out != shownOut)
    {
        lastPatch = pv;
        loadFromShow();
    }
}

} // namespace sl::ui
