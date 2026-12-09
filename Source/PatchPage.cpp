#include "PatchPage.h"
#include "FixtureLibrary.h"
#include "ChartReader.h"
#include "FilePick.h"

namespace sl::ui
{

static void setupSlider (juce::Slider& s, double lo, double hi, double step)
{
    s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (lo, hi, step);
}

PatchPage::PatchPage (HedronProcessor& p, UiState& s) : processor (p), state (s)
{
    styleHeading (listTitle, "Fixtures");
    testLightsButton.setClickingTogglesState (true);
    testLightsButton.setTooltip ("Lights one light after the other in white (over whatever plays), picks it in the list and says "
                                 "its name and DMX address: walk the rig and check each one. Press again to stop.");
    testLightsButton.onClick = [this]
    {
        if (testLightsButton.getToggleState()) { testIndex = -1; testNextAt = 0.0; stepLightTest(); }
        else stopLightTest();
    };
    addAndMakeVisible (testLightsButton);
    testInfo.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    testInfo.setColour (juce::Label::textColourId, colours::hot);
    testInfo.setJustificationType (juce::Justification::centredLeft);
    addChildComponent (testInfo);
    // the rig: the app plays the place's own rig of the set
    styleSectionLabel (rigLbl, "Light rig");
    rigCombo.setTitle ("Light rig");
    rigCombo.setTooltip ("A set can hold several rigs: the lights of a room or a stage, with their types, places and calibration. "
                         "Each place plays with its own. Looks, pads and songs are shared: the factory looks and your own looks "
                         "are built for whichever rig plays.");
    rigCombo.onChange = [this] { rigPicked(); };
    rigNote.setFont (fonts::mono (12.0f));
    rigNote.setColour (juce::Label::textColourId, colours::dim);
    rigNote.setJustificationType (juce::Justification::centredLeft);
    rigNote.setMinimumHorizontalScale (0.75f);
    rigNote.setTitle ("Where this rig plays");
    if (showsRigs())
        for (juce::Component* c : { (juce::Component*) &rigLbl, (juce::Component*) &rigCombo, (juce::Component*) &rigNote })
            addAndMakeVisible (c);
    styleHeading (editTitle, "Selected fixture");
    styleHeading (addTitle, "Add fixtures");
    styleHeading (typesTitle, "Fixture types");
    styleSectionLabel (nameLbl, "Name");
    styleSectionLabel (typeLbl, "Type");
    styleSectionLabel (roleLbl, "Role");
    for (int r = 0; r < (int) FixtureRole::NumRoles; ++r)
        roleCombo.addItem (roleLabel ((FixtureRole) r), r + 1);
    roleCombo.setTooltip ("What the light is for. The factory looks are written for roles (\"front left red\", \"heads sway\"), "
                          "so Hedron rebuilds them for your lights. Auto picks it from the type and the place on stage.");
    roleCombo.onChange = [this]
    {
        if (syncing) return;
        const auto role = (FixtureRole) juce::jmax (0, roleCombo.getSelectedId() - 1);
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].role = role; }, true);
        refreshAll();
    };
    addAndMakeVisible (roleLbl);
    addAndMakeVisible (roleCombo);
    styleSectionLabel (addrLbl, "DMX address");
    styleSectionLabel (aimLbl, "Beam angle");
    styleSectionLabel (sizeLbl, "Size on stage");
    styleSectionLabel (rotLbl, "Rotation");
    styleSectionLabel (addTypeLbl, "Type");
    styleSectionLabel (addCountLbl, "How many");
    styleSectionLabel (addAddrLbl, "Start address");
    styleSectionLabel (addNameLbl, "Name");
    styleSectionLabel (tNameLbl, "Type name");
    styleSectionLabel (tShapeLbl, "Looks like");
    styleSectionLabel (tChannelsLbl, "Channels, in DMX order");

    for (auto* l : { &listTitle, &editTitle, &addTitle, &typesTitle, &nameLbl, &typeLbl, &addrLbl, &aimLbl, &sizeLbl, &rotLbl,
                     &addTypeLbl, &addCountLbl, &addAddrLbl, &addNameLbl, &tNameLbl, &tShapeLbl, &tChannelsLbl })
        addAndMakeVisible (*l);

    list.setRowHeight (24);
    list.setMultipleSelectionEnabled (true);
    list.setColour (juce::ListBox::outlineColourId, colours::outline);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    problems.setColour (juce::Label::textColourId, colours::bad);
    problems.setFont (juce::FontOptions (12.0f));
    problems.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (problems);

    // --- selected fixture
    nameEdit.onTextChange = [this]
    {
        if (syncing || state.selection.size() != 1) return;
        const int i = state.selection.front();
        auto t = nameEdit.getText();
        processor.editShow ([&] (Show& sh) { if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].name = t; });
        list.repaint();
    };
    typeCombo.onChange = [this]
    {
        if (syncing) return;
        const int t = typeCombo.getSelectedItemIndex();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].typeIndex = t; }, true);
    };
    for (int u = 1; u <= kUniverses; ++u)
        universeCombo.addItem ("U" + juce::String (u), u);
    universeCombo.setTooltip ("DMX universe: which of the box's outputs (cable runs) the light is on. U2 = DMX 513+");
    universeCombo.onChange = [this]
    {
        if (syncing) return;
        const auto sel = state.selection;
        const int u = juce::jmax (1, universeCombo.getSelectedId());
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].universe = u; }, true);
        refreshAll();
    };
    setupSlider (addrSlider, 1, kUniverse, 1);
    addrSlider.onValueChange = [this]
    {
        if (syncing || state.selection.size() != 1) return;
        const int i = state.selection.front();
        const int a = (int) addrSlider.getValue();
        processor.editShow ([&] (Show& sh) { if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].address = a; }, true);
    };
    setupSlider (aimSlider, -180, 180, 1);
    aimSlider.setTextValueSuffix (juce::String::fromUTF8 ("\xc2\xb0"));
    aimSlider.onValueChange = [this]
    {
        if (syncing) return;
        const float a = (float) aimSlider.getValue();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].aim = a; });
    };
    setupSlider (sizeSlider, 0.3, 3.0, 0.05);
    sizeSlider.onValueChange = [this]
    {
        if (syncing) return;
        const float v = (float) sizeSlider.getValue();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].size = v; });
    };
    setupSlider (rotSlider, -90, 90, 1);
    rotSlider.setTextValueSuffix (juce::String::fromUTF8 ("\xc2\xb0"));
    rotSlider.onValueChange = [this]
    {
        if (syncing) return;
        const float v = (float) rotSlider.getValue();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].rotation = v; });
    };
    faceToggle.setTooltip ("For lights pointing at the audience (e.g. on stands behind the band): drawn as a glowing face instead of a beam.");
    faceToggle.onClick = [this]
    {
        if (syncing) return;
        const bool v = faceToggle.getToggleState();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh)
        {
            for (int i : sel)
                if (i < (int) sh.fixtures.size()) { sh.fixtures[(size_t) i].faceAudience = v; if (v) sh.fixtures[(size_t) i].faceBand = false; }
        });
        if (v) faceBandToggle.setToggleState (false, juce::dontSendNotification);
    };
    faceBandToggle.setTooltip ("For lights in front of the stage pointing back at the band (a front wash on the floor or on stands): "
                               "drawn from behind, lighting the band and the back wall. Aim turns it left or right.");
    faceBandToggle.onClick = [this]
    {
        if (syncing) return;
        const bool v = faceBandToggle.getToggleState();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh)
        {
            for (int i : sel)
                if (i < (int) sh.fixtures.size()) { sh.fixtures[(size_t) i].faceBand = v; if (v) sh.fixtures[(size_t) i].faceAudience = false; }
        });
        if (v) faceToggle.setToggleState (false, juce::dontSendNotification);
    };
    houseToggle.setTooltip ("For lights that light the band from the front like house lights: their colour stays a warm white "
                            "whatever the looks and flashes do, only how bright they are follows the show (the dimmer, or the "
                            "overall level for lights without one). No strobe, no colour.");
    houseToggle.onClick = [this]
    {
        if (syncing) return;
        const bool v = houseToggle.getToggleState();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].houseLight = v; });
    };
    addAndMakeVisible (houseToggle);
    standToggle.onClick = [this]
    {
        if (syncing) return;
        const bool v = standToggle.getToggleState();
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].onStand = v; });
    };
    for (juce::Component* c : { (juce::Component*) &rotSlider, (juce::Component*) &faceToggle, (juce::Component*) &faceBandToggle, (juce::Component*) &standToggle })
        addAndMakeVisible (c);

    deleteButton.onClick = [this] { deleteSelected(); };
    duplicateButton.onClick = [this] { duplicateSelected(); };
    for (juce::Component* c : { (juce::Component*) &nameEdit, (juce::Component*) &typeCombo, (juce::Component*) &universeCombo, (juce::Component*) &addrSlider,
                                (juce::Component*) &aimSlider, (juce::Component*) &sizeSlider, (juce::Component*) &deleteButton,
                                (juce::Component*) &duplicateButton })
        addAndMakeVisible (c);

    // --- add
    addType.setTitle ("Type to add");
    setupSlider (addCount, 1, 32, 1);
    addCount.setValue (1);
    setupSlider (addAddr, 1, kUniverse, 1);
    addName.setText ("Par");
    addType.onChange = [this]
    {
        auto n = processor.readShow ([i = addType.getSelectedItemIndex()] (const Show& sh)
        {
            return juce::isPositiveAndBelow (i, (int) sh.types.size()) ? sh.types[(size_t) i].name.upToFirstOccurrenceOf (" (", false, false) : juce::String();
        });
        if (n.isNotEmpty()) addName.setText (n);
    };
    addButton.onClick = [this] { addFixtures(); };
    demoButton.setTooltip ("Replaces the show with a small example rig and five presets, to try things out.");
    demoButton.onClick = [this]
    {
        auto load = [this]
        {
            processor.replaceShow (Show::demoRig());
            processor.selectPreset (0);
            state.setSelection ({});
            refreshAll();
        };
        if (processor.readShow ([] (const Show& sh) { return sh.fixtures.empty(); }))
            return load();
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                         .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                         .withTitle ("Load the demo rig?")
                                         .withMessage ("This replaces your fixtures and presets. Save your show first if you want to keep it.")
                                         .withButton ("Replace", 1)
                                         .withButton ("Cancel", 0),
                                      [load] (int result) { if (result == 1) load(); });
    };
    addAndMakeVisible (demoButton);
    for (juce::Component* c : { (juce::Component*) &addType, (juce::Component*) &addCount, (juce::Component*) &addAddr,
                                (juce::Component*) &addName, (juce::Component*) &addButton })
        addAndMakeVisible (c);

    // --- types
    typePicker.onChange = [this] { loadType (typePicker.getSelectedItemIndex()); };
    tShape.addItemList (allShapeNames(), 1);
    tShape.setTooltip ("How the light is drawn in the stage view.");
    channelView.setViewedComponent (&channelRows, false);
    channelView.setScrollBarsShown (true, false);
    channelRows.onChange = [this] { typeError.setText ({}, juce::dontSendNotification); resized(); };
    blankTypeButton.setTooltip ("Start a new fixture type from scratch.");
    blankTypeButton.onClick = [this]
    {
        typePicker.setSelectedItemIndex (-1, juce::dontSendNotification);
        tName.setText ("My new light", false);
        tShape.setSelectedItemIndex (0, juce::dontSendNotification);
        channelRows.setChannels ({ ChannelKind::Dimmer, ChannelKind::Red, ChannelKind::Green, ChannelKind::Blue });
        typeError.setColour (juce::Label::textColourId, colours::dim);
        typeError.setText ("Name it, set the channels from the light's manual (its DMX chart), then Save as new type.", juce::dontSendNotification);
        resized();
    };
    libraryButton.setTooltip ("Find your light in the Open Fixture Library (a free online collection) and fill in its channels.");
    libraryButton.onClick = [this]
    {
        juce::Component::SafePointer<PatchPage> safe (this);
        FixtureLibrary::open ([safe] (const FixtureType& t, const juce::StringArray& notes)
        {
            if (safe == nullptr) return;
            safe->typePicker.setSelectedItemIndex (-1, juce::dontSendNotification);
            safe->tName.setText (t.name, false);
            safe->tShape.setSelectedItemIndex ((int) t.shape, juce::dontSendNotification);
            safe->channelRows.setChannels (t.channels);
            safe->typeError.setColour (juce::Label::textColourId, colours::dim);
            safe->typeError.setText ("From the library: check the channels against the light's manual"
                                     + juce::String (notes.isEmpty() ? "" : " (" + notes[0] + (notes.size() > 1 ? " ..." : "") + ")")
                                     + ", then Save as new type.", juce::dontSendNotification);
            safe->resized();
        });
    };
    addAndMakeVisible (libraryButton);
    chartButton.setTooltip ("Take a photo of the DMX chart in the light's manual (or a screenshot of it) and pick it here: the "
                            "computer reads it (offline, nothing is sent anywhere), Hedron works out the channels and shows "
                            "them to check before the type is added. You can also drop the photo on this tab.");
    chartButton.onClick = [this]
    {
        juce::Component::SafePointer<PatchPage> safe (this);
        pickFiles (chartChooser, "Pick a photo of the DMX chart", juce::File::getSpecialLocation (juce::File::userPicturesDirectory),
                   chartFileWildcard(), juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                   [safe] (const juce::Array<juce::File>& files)
                   {
                       if (safe != nullptr && ! files.isEmpty()) safe->readChartPhoto (files.getFirst());
                   });
    };
    addAndMakeVisible (chartButton);
    typeHelpButton.setTooltip ("Open the manual at Making your own fixture type.");
    typeHelpButton.onClick = [this] { if (onHelp) onHelp ("making-your-own-fixture-type"); };
    addAndMakeVisible (typeHelpButton);
    typeAsTextButton.setTooltip ("Type or paste the channel list as text, separated by commas.");
    typeAsTextButton.onClick = [this]
    {
        FixtureType tmp; tmp.channels = channelRows.getChannels();
        auto* w = new juce::AlertWindow ("Channels as text", "In DMX order, separated by commas, e.g. Dimmer, Red, Green, Blue, Strobe.\nKnown: "
                                         + allKindNames().joinIntoString (", "), juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("list", tmp.channelListString());
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int result)
        {
            if (result != 1) return;
            std::vector<ChannelKind> ch; juce::String err;
            if (FixtureType::parseChannelList (w->getTextEditorContents ("list"), ch, err)) { channelRows.setChannels (ch); resized(); }
            else { typeError.setColour (juce::Label::textColourId, colours::bad); typeError.setText (err, juce::dontSendNotification); }
        }), true);
    };
    typeHelp.setText ("Look up the DMX chart in the light's manual (set the light to the same channel mode). One row per "
                      "channel, in order. Anything Hedron doesn't know (macros, gobo rotation, modes) is \"Generic\": "
                      "it stays at 0 unless a look sets it. Most lights need their Program/Mode channel at 0 for DMX control.",
                      juce::dontSendNotification);
    typeHelp.setFont (fonts::mono (12.0f));
    typeHelp.setColour (juce::Label::textColourId, colours::dim);
    typeHelp.setJustificationType (juce::Justification::topLeft);
    typeError.setColour (juce::Label::textColourId, colours::bad);
    typeError.setFont (fonts::mono (13.0f));
    saveTypeButton.onClick = [this] { saveType (false); };
    newTypeButton.onClick = [this] { saveType (true); };
    deleteTypeButton.onClick = [this] { deleteType(); };
    for (juce::Component* c : { (juce::Component*) &typePicker, (juce::Component*) &tShape, (juce::Component*) &tName,
                                (juce::Component*) &channelView, (juce::Component*) &typeHelp, (juce::Component*) &typeError,
                                (juce::Component*) &blankTypeButton, (juce::Component*) &typeAsTextButton,
                                (juce::Component*) &saveTypeButton, (juce::Component*) &newTypeButton, (juce::Component*) &deleteTypeButton })
        addAndMakeVisible (c);

    state.addChangeListener (this);
    refreshAll();
}

PatchPage::~PatchPage() { state.removeChangeListener (this); }

void PatchPage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (8);
    paintPanel (g, r.removeFromLeft (r.getWidth() / 2 - 4));
    r.removeFromLeft (8);
    paintPanel (g, r);
}

void PatchPage::paintOverChildren (juce::Graphics& g)
{
    if (! dropHover) return;
    // a photo dragged over the tab: where it goes
    outlinePad (g, typesArea.toFloat(), colours::accent, 2.0f);
    g.setColour (colours::accent);
    g.setFont (fonts::mono (14.0f));
    g.drawText ("Drop the photo of the DMX chart: Hedron reads it", typesArea.withHeight (22).translated (0, -22), juce::Justification::centredRight);
}

bool PatchPage::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files) if (ChartReader::takes (juce::File (f))) return true;
    return false;
}

void PatchPage::filesDropped (const juce::StringArray& files, int, int)
{
    dropHover = false;
    repaint();
    for (const auto& f : files)
        if (ChartReader::takes (juce::File (f))) { readChartPhoto (juce::File (f)); return; }
}

void PatchPage::readChartPhoto (const juce::File& file)
{
    // over Hedron's own window, not a window of its own: a separate window could open on another desktop or behind
    // the main window (a main window full screen on its own desktop), and the main window would wait for it
    juce::Component* host = this;
    while (host->getParentComponent() != nullptr && host->getParentComponent()->getParentComponent() != nullptr)
        host = host->getParentComponent();
    auto sheet = std::make_unique<ChartReader::Overlay> (file);
    juce::Component::SafePointer<PatchPage> safe (this);
    sheet->reader.onAdd = [safe] (const FixtureType& t) { if (safe != nullptr) safe->addTypeFromChart (t); };
    sheet->reader.onClose = [safe]
    {
        // later: this runs inside the sheet's own button
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->chartSheet = nullptr; });
    };
    sheet->setBounds (host->getLocalBounds());
    host->addAndMakeVisible (*sheet);
    sheet->toFront (false);
    sheet->reader.grabKeyboardFocus();
    chartSheet = std::move (sheet);
}

void PatchPage::addTypeFromChart (const FixtureType& t)
{
    // as "Save as new type" does with a type made by hand (the colour wheel's slots read from the chart come along)
    int index = -1;
    processor.editShow ([&] (Show& sh) { sh.types.push_back (t); index = (int) sh.types.size() - 1; }, true);
    lastPatch = processor.getPatchVersion();   // (refreshed here: the next tick mustn't load the type again and clear the message)
    refreshAll();
    typePicker.setSelectedItemIndex (index, juce::dontSendNotification);
    addType.setSelectedItemIndex (index, juce::dontSendNotification);
    if (addType.onChange) addType.onChange();
    loadType (index);
    typeError.setColour (juce::Label::textColourId, colours::ok);
    typeError.setText ("Added \"" + t.name + "\" from the photo. Set the light to that mode, add it under Add fixtures, then Test each light.",
                       juce::dontSendNotification);
}

void PatchPage::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto left = r.removeFromLeft (r.getWidth() / 2 - 4).reduced (10);
    r.removeFromLeft (8);
    auto right = r.reduced (10);

    // left: the rig, the list, the selected fixture
    if (showsRigs())
    {
        auto line = left.removeFromTop (28);
        rigLbl.setBounds (line.removeFromLeft (80));
        rigCombo.setBounds (line.removeFromLeft (juce::jmin (260, line.getWidth())).reduced (0, 2));
        line.removeFromLeft (10);
        rigNote.setBounds (line);
        left.removeFromTop (6);
    }
    {
        auto head = left.removeFromTop (24);
        testLightsButton.setBounds (head.removeFromRight (130).reduced (0, 1));
        listTitle.setBounds (head);
    }
    // the list gets all the height the rest leaves (the light test's line and the problems only while there are any)
    testInfo.setBounds (testInfo.isVisible() ? left.removeFromTop (24) : left.withHeight (0));
    auto editArea = left.removeFromBottom (300);
    problems.setBounds (problems.getText().isNotEmpty() ? left.removeFromBottom (40) : left.withY (left.getBottom()).withHeight (0));
    list.setBounds (left.withTrimmedBottom (6));

    editTitle.setBounds (editArea.removeFromTop (18));
    auto row = [] (juce::Rectangle<int>& a, juce::Label& l, juce::Component& c)
    {
        auto line = a.removeFromTop (28);
        l.setBounds (line.removeFromLeft (110));
        c.setBounds (line.reduced (0, 2));
    };
    row (editArea, nameLbl, nameEdit);
    row (editArea, typeLbl, typeCombo);
    row (editArea, roleLbl, roleCombo);
    row (editArea, addrLbl, addrSlider);
    universeCombo.setBounds (addrSlider.getBounds().removeFromLeft (64));
    addrSlider.setBounds (addrSlider.getBounds().withTrimmedLeft (70));
    row (editArea, aimLbl, aimSlider);
    row (editArea, sizeLbl, sizeSlider);
    row (editArea, rotLbl, rotSlider);
    {
        auto line = editArea.removeFromTop (26);
        line.removeFromLeft (110);
        const int third = line.getWidth() / 3;
        faceToggle.setBounds (line.removeFromLeft (third));
        faceBandToggle.setBounds (line.removeFromLeft (third));
        standToggle.setBounds (line);
    }
    {
        auto line = editArea.removeFromTop (26);
        line.removeFromLeft (110);
        houseToggle.setBounds (line);
    }
    auto btns = editArea.removeFromTop (30).reduced (0, 2);
    deleteButton.setBounds (btns.removeFromRight (90));
    btns.removeFromRight (6);
    duplicateButton.setBounds (btns.removeFromRight (90));

    // right: add + types
    addTitle.setBounds (right.removeFromTop (18));
    row (right, addTypeLbl, addType);
    row (right, addCountLbl, addCount);
    row (right, addAddrLbl, addAddr);
    row (right, addNameLbl, addName);
    {
        auto addRow = right.removeFromTop (30).reduced (0, 2);
        addButton.setBounds (addRow.removeFromRight (140));
        demoButton.setBounds (addRow.removeFromLeft (140));
    }
    right.removeFromTop (16);

    {
        auto t = right.removeFromTop (22);
        typeHelpButton.setBounds (t.removeFromRight (60).reduced (0, 1));
        typesTitle.setBounds (t);
    }
    typesArea = right.withTop (right.getY() - 24).expanded (6, 4);
    typePicker.setBounds (right.removeFromTop (28).reduced (0, 2));
    {
        // ways to start a type: from scratch, from the library, from a photo of the light's DMX chart
        auto ways = right.removeFromTop (28).reduced (0, 2);
        blankTypeButton.setBounds (ways.removeFromLeft (60));
        ways.removeFromLeft (6);
        libraryButton.setBounds (ways.removeFromLeft (124));
        ways.removeFromLeft (6);
        chartButton.setBounds (ways.removeFromLeft (juce::jmin (250, ways.getWidth())));
    }
    row (right, tNameLbl, tName);
    row (right, tShapeLbl, tShape);
    {
        auto l = right.removeFromTop (22);
        typeAsTextButton.setBounds (l.removeFromRight (90).reduced (0, 1));
        tChannelsLbl.setBounds (l);
    }
    typeHelp.setBounds (right.removeFromBottom (48));
    auto tb = right.removeFromBottom (30).reduced (0, 2);
    deleteTypeButton.setBounds (tb.removeFromRight (100));
    tb.removeFromRight (6);
    newTypeButton.setBounds (tb.removeFromRight (140));
    tb.removeFromRight (6);
    saveTypeButton.setBounds (tb.removeFromRight (100));
    typeError.setBounds (right.removeFromBottom (36));
    channelView.setBounds (right.reduced (0, 2));
    channelRows.setSize (channelView.getWidth() - channelView.getScrollBarThickness() - 2, channelRows.preferredHeight());
}

//==============================================================================
int PatchPage::getNumRows()
{
    return processor.readShow ([] (const Show& sh) { return (int) sh.fixtures.size(); });
}

void PatchPage::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (selected)
    {
        g.setColour (colours::accent.withAlpha (0.25f));
        g.fillRect (0, 0, w, h);
    }

    processor.readShow ([&] (const Show& sh)
    {
        if (! juce::isPositiveAndBelow (row, (int) sh.fixtures.size())) return 0;
        auto& f = sh.fixtures[(size_t) row];
        auto* t = sh.typeOf (f);
        const int n = t ? t->numChannels() : 0;

        g.setFont (juce::FontOptions (13.0f));
        g.setColour (colours::dim);
        g.drawText (juce::String (row + 1), 6, 0, 28, h, juce::Justification::centredLeft);
        g.setColour (colours::text);
        const int nameW = w / 4, typeX = 34 + nameW, typeW = (w * 2) / 5 - 10, roleX = typeX + typeW + 10;
        g.drawText (f.name, 34, 0, nameW - 6, h, juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.drawText (t ? t->name : "?", typeX, 0, typeW, h, juce::Justification::centredLeft, true);
        // what the factory looks use this light as, and its side of the stage
        static const char* shortRole[] = { "Auto", "Front", "Back", "Bar", "Head", "Centre" };
        const auto role = effectiveRole (f, t);
        const auto side = fixtureSide (f);
        g.drawText (juce::String (shortRole[(int) role]) + (role == FixtureRole::Centre || side == 'C' ? juce::String() : juce::String (" ") + side),
                    roleX, 0, 80, h, juce::Justification::centredLeft, true);
        g.setColour (colours::text);
        g.drawText ("DMX " + f.addressText() + (n > 1 ? "-" + juce::String (f.address + n - 1) : juce::String()),
                    w - 120, 0, 114, h, juce::Justification::centredRight);
        return 0;
    });
}

void PatchPage::selectedRowsChanged (int)
{
    if (syncing) return;
    std::vector<int> sel;
    auto rows = list.getSelectedRows();
    for (int i = 0; i < rows.size(); ++i) sel.push_back (rows[i]);
    state.setSelection (sel);
}

void PatchPage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    const juce::ScopedValueSetter<bool> sv (syncing, true);
    juce::SparseSet<int> rows;
    for (int i : state.selection) rows.addRange ({ i, i + 1 });
    list.setSelectedRows (rows, juce::dontSendNotification);
    loadSelectedFixture();
}

void PatchPage::stopLightTest()
{
    if (testIndex < 0 && ! testLightsButton.getToggleState()) return;
    testLightsButton.setToggleState (false, juce::dontSendNotification);
    testIndex = -1;
    testInfo.setVisible (false);
    resized();
    processor.stopTest();
}

void PatchPage::stepLightTest()
{
    const int n = processor.readShow ([] (const Show& s) { return (int) s.fixtures.size(); });
    if (n == 0) { stopLightTest(); return; }
    testIndex = (testIndex + 1) % n;
    juce::String info;
    processor.readShow ([&] (const Show& s)
    {
        const auto& f = s.fixtures[(size_t) testIndex];
        const int count = juce::isPositiveAndBelow (f.typeIndex, (int) s.types.size()) ? (int) s.types[(size_t) f.typeIndex].channels.size() : 1;
        info = juce::String (testIndex + 1) + " of " + juce::String (n) + ":  " + f.name + "  (DMX " + f.addressText()
               + (count > 1 ? "-" + juce::String (f.address + count - 1) : juce::String()) + ")";
        return 0;
    });
    processor.setTest ({ testIndex }, HedronProcessor::TestMode::White);
    list.selectRow (testIndex);
    testInfo.setText ("Lit now: " + info, juce::dontSendNotification);
    if (! testInfo.isVisible()) { testInfo.setVisible (true); resized(); }
    testNextAt = juce::Time::getMillisecondCounterHiRes() * 0.001 + 1.8;
}

bool PatchPage::showsRigs() const
{
    return processor.appHooks != nullptr && processor.appHooks->useRigHere != nullptr;
}

void PatchPage::refreshRigs()
{
    if (! showsRigs()) return;
    auto [names, active] = processor.readShow ([] (const Show& sh)
    {
        juce::StringArray n;
        for (const auto& r : sh.rigs) n.add (r.name);
        return std::pair (n, sh.activeRig);
    });
    rigCombo.clear (juce::dontSendNotification);
    for (int i = 0; i < names.size(); ++i) rigCombo.addItem (names[i], i + 1);
    rigCombo.addSeparator();
    rigCombo.addItem ("New rig...", 1001);
    rigCombo.addItem ("Rename this rig...", 1002);
    rigCombo.addItem ("Delete this rig...", 1003);
    rigCombo.setItemEnabled (1003, names.size() > 1);
    rigCombo.setSelectedId (active + 1, juce::dontSendNotification);

    // where it plays: the place in use
    auto* hooks = processor.appHooks;
    const auto place = hooks->placeName ? hooks->placeName() : juce::String();
    const auto missing = hooks->placeRigMissing ? hooks->placeRigMissing() : juce::String();
    juce::String note;
    if (missing.isNotEmpty())
        note = (place.isNotEmpty() ? place : juce::String ("This place")) + " names the rig \"" + missing + "\", which this set doesn't have: this one plays.";
    else if (place.isNotEmpty())
        note = place + " plays with this rig.";
    else
        note = "No place picked yet: this rig plays.";
    if (names.size() > 1) note << " Pick another rig here for this place.";
    if (rigNote.getText() != note) rigNote.setText (note, juce::dontSendNotification);
    rigNote.setColour (juce::Label::textColourId, missing.isNotEmpty() ? adviceColour() : colours::dim);
    rigNote.setTooltip (note);
}

void PatchPage::rigPicked()
{
    const int id = rigCombo.getSelectedId();
    if (id == 1001) { refreshRigs(); newRig(); return; }
    if (id == 1002) { refreshRigs(); renameRig(); return; }
    if (id == 1003) { refreshRigs(); deleteRig(); return; }
    const int index = id - 1;
    const auto name = processor.readShow ([index] (const Show& sh) { return juce::isPositiveAndBelow (index, (int) sh.rigs.size()) ? sh.rigs[(size_t) index].name : juce::String(); });
    if (name.isEmpty()) return;
    stopLightTest();
    state.setSelection ({});
    if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->useRigHere) hooks->useRigHere (name);
    refreshAll();
}

void PatchPage::newRig()
{
    const auto [suggested, current] = processor.readShow ([] (const Show& sh) { return std::pair (sh.freeRigName ("New rig"), sh.rigName()); });
    auto* w = new juce::AlertWindow ("A new rig",
                                     "A rig is the lights of one room or stage: their types, DMX addresses, where they stand and their calibration. "
                                     "Looks, pads and songs are shared by all rigs. The place you're in plays with the new rig.",
                                     juce::MessageBoxIconType::QuestionIcon);
    w->addTextEditor ("Rig name", suggested, "Name");
    w->addButton ("Empty rig", 1);
    w->addButton ("Copy of " + current, 2);
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, safe = juce::Component::SafePointer<PatchPage> (this)] (int result)
    {
        const auto wanted = w->getTextEditorContents ("Rig name").trim();
        delete w;
        if (safe == nullptr || result == 0) return;
        juce::String name;
        processor.editShow ([&] (Show& sh) { const int at = sh.addRig (wanted, result == 2); name = sh.rigs[(size_t) at].name; });
        if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->useRigHere) hooks->useRigHere (name);
        state.setSelection ({});
        refreshAll();
    }));
}

void PatchPage::renameRig()
{
    const auto current = processor.readShow ([] (const Show& sh) { return sh.rigName(); });
    auto* w = new juce::AlertWindow ("Rename the rig", "The places that play with \"" + current + "\" keep it under its new name.",
                                     juce::MessageBoxIconType::QuestionIcon);
    w->addTextEditor ("Rig name", current, "Name");
    w->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, current, safe = juce::Component::SafePointer<PatchPage> (this)] (int result)
    {
        const auto wanted = w->getTextEditorContents ("Rig name").trim();
        delete w;
        if (safe == nullptr || result == 0 || wanted.isEmpty() || wanted == current) return;
        bool done = false;
        processor.editShow ([&] (Show& sh) { done = sh.renameRig (sh.activeRig, wanted); });
        if (! done)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "That name is taken", "This set has a rig called \"" + wanted + "\" already.");
            return;
        }
        if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->rigRenamed) hooks->rigRenamed (current, wanted);
        refreshAll();
    }));
}

void PatchPage::deleteRig()
{
    const auto [current, count] = processor.readShow ([] (const Show& sh) { return std::pair (sh.rigName(), (int) sh.rigs.size()); });
    if (count <= 1) return;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Delete the rig \"" + current + "\"?")
                                      .withMessage ("Its lights, their types and their calibration go. Looks, pads and songs stay. "
                                                    "The places that played with it play with the set's first rig. This can't be undone.")
                                      .withButton ("Delete", 1).withButton ("Cancel", 0),
                                  [this, current, safe = juce::Component::SafePointer<PatchPage> (this)] (int result)
    {
        if (safe == nullptr || result != 1) return;
        stopLightTest();
        state.setSelection ({});
        processor.editShow ([&] (Show& sh) { sh.removeRig (sh.rigIndex (current)); }, true);
        if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->rigRenamed) hooks->rigRenamed (current, {});
        refreshAll();
    });
}

void PatchPage::tick()
{
    if (testLightsButton.getToggleState() && juce::Time::getMillisecondCounterHiRes() * 0.001 >= testNextAt) stepLightTest();
    const int pv = processor.getPatchVersion();
    if (pv != lastPatch)
    {
        lastPatch = pv;
        refreshAll();
    }
    // (the place can change on the Set tab: the line under the rig says where it plays)
    if (showsRigs() && ++rigTicks % 10 == 0 && ! rigCombo.isPopupActive()) refreshRigs();
}

void PatchPage::refreshAll()
{
    refreshRigs();
    list.updateContent();
    list.repaint();
    refreshTypeCombos();
    loadSelectedFixture();

    auto [next, prob] = processor.readShow ([] (const Show& sh) { return std::pair (sh.nextFreeAddress(), sh.patchProblems()); });
    if (! addAddr.isMouseButtonDown()) addAddr.setValue (juce::jmin (next, kUniverse), juce::dontSendNotification);
    if (prob != problems.getText())
    {
        const bool roomChanges = prob.isEmpty() != problems.getText().isEmpty();
        problems.setText (prob, juce::dontSendNotification);
        if (roomChanges) resized();
    }
}

void PatchPage::refreshTypeCombos()
{
    auto names = processor.readShow ([] (const Show& sh)
    {
        juce::StringArray n;
        for (auto& t : sh.types) n.add (t.name);
        return n;
    });

    for (auto* c : { &typeCombo, &addType, &typePicker })
    {
        const int keep = c->getSelectedItemIndex();
        c->clear (juce::dontSendNotification);
        c->addItemList (names, 1);
        c->setSelectedItemIndex (juce::jlimit (0, juce::jmax (0, names.size() - 1), keep < 0 ? 0 : keep), juce::dontSendNotification);
    }
    loadType (typePicker.getSelectedItemIndex());
}

void PatchPage::loadSelectedFixture()
{
    const juce::ScopedValueSetter<bool> sv (syncing, true);
    const auto sel = state.selection;
    const bool any = ! sel.empty();

    for (juce::Component* c : { (juce::Component*) &typeCombo, (juce::Component*) &roleCombo, (juce::Component*) &universeCombo, (juce::Component*) &aimSlider, (juce::Component*) &sizeSlider,
                                (juce::Component*) &rotSlider, (juce::Component*) &faceToggle, (juce::Component*) &faceBandToggle, (juce::Component*) &standToggle,
                                (juce::Component*) &houseToggle, (juce::Component*) &deleteButton, (juce::Component*) &duplicateButton })
        c->setEnabled (any);
    nameEdit.setEnabled (sel.size() == 1);
    addrSlider.setEnabled (sel.size() == 1);

    if (! any)
    {
        nameEdit.setText ({}, false);
        return;
    }

    processor.readShow ([&] (const Show& sh)
    {
        if (! juce::isPositiveAndBelow (sel.front(), (int) sh.fixtures.size())) return 0;
        auto& f = sh.fixtures[(size_t) sel.front()];
        if (! nameEdit.hasKeyboardFocus (true))
            nameEdit.setText (sel.size() == 1 ? f.name : juce::String ((int) sel.size()) + " fixtures selected", false);
        typeCombo.setSelectedItemIndex (f.typeIndex, juce::dontSendNotification);
        roleCombo.changeItemText (1, "Auto (" + roleLabel (effectiveRole (f, sh.typeOf (f))) + ")");
        roleCombo.setSelectedId ((int) f.role + 1, juce::dontSendNotification);
        addrSlider.setValue (f.address, juce::dontSendNotification);
        universeCombo.setSelectedId (f.universe, juce::dontSendNotification);
        aimSlider.setValue (f.aim, juce::dontSendNotification);
        sizeSlider.setValue (f.size, juce::dontSendNotification);
        rotSlider.setValue (f.rotation, juce::dontSendNotification);
        faceToggle.setToggleState (f.faceAudience, juce::dontSendNotification);
        faceBandToggle.setToggleState (f.faceBand, juce::dontSendNotification);
        houseToggle.setToggleState (f.houseLight, juce::dontSendNotification);
        standToggle.setToggleState (f.onStand, juce::dontSendNotification);
        return 0;
    });
}

void PatchPage::loadType (int ti)
{
    processor.readShow ([&] (const Show& sh)
    {
        if (! juce::isPositiveAndBelow (ti, (int) sh.types.size())) return 0;
        auto& t = sh.types[(size_t) ti];
        tName.setText (t.name, false);
        tShape.setSelectedItemIndex ((int) t.shape, juce::dontSendNotification);
        channelRows.setChannels (t.channels);
        return 0;
    });
    typeError.setText ({}, juce::dontSendNotification);
    resized();
}

void PatchPage::addFixtures()
{
    const int ti = addType.getSelectedItemIndex();
    const int count = (int) addCount.getValue();
    int addr = (int) addAddr.getValue();
    const auto base = addName.getText().trim().isEmpty() ? juce::String ("Fixture") : addName.getText().trim();

    std::vector<int> added;
    processor.editShow ([&] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (ti, (int) sh.types.size())) return;
        const int n = sh.types[(size_t) ti].numChannels();
        const int existing = (int) sh.fixtures.size();

        for (int i = 0; i < count; ++i)
        {
            Fixture f;
            f.name = count > 1 ? base + " " + juce::String (i + 1) : base;
            f.typeIndex = ti;
            f.address = addr;
            f.x = count > 1 ? 0.1f + 0.8f * (float) i / (float) (count - 1) : 0.5f;
            f.y = sh.types[(size_t) ti].shape == FixtureShape::Haze ? 0.85f : 0.15f;
            sh.fixtures.push_back (f);
            added.push_back (existing + i);
            addr += n;
        }
    }, true);

    state.setSelection (added);
    refreshAll();
}

void PatchPage::deleteSelected()
{
    const auto sel = state.selection;
    processor.editShow ([&] (Show& sh) { sh.removeFixtures (sel); }, true);
    state.setSelection ({});
    refreshAll();
}

void PatchPage::duplicateSelected()
{
    const auto sel = state.selection;
    std::vector<int> added;
    processor.editShow ([&] (Show& sh)
    {
        std::array<int, kUniverses + 1> next {};
        for (int u = 1; u <= kUniverses; ++u) next[(size_t) u] = sh.nextFreeAddress (u);
        for (int i : sel)
        {
            if (! juce::isPositiveAndBelow (i, (int) sh.fixtures.size())) continue;
            auto f = sh.fixtures[(size_t) i];
            f.name << " copy";
            f.address = next[(size_t) f.universe];
            f.x = juce::jmin (1.0f, f.x + 0.05f);
            if (auto* t = sh.typeOf (f)) next[(size_t) f.universe] += t->numChannels();
            sh.fixtures.push_back (f);
            added.push_back ((int) sh.fixtures.size() - 1);
        }
    }, true);
    state.setSelection (added);
    refreshAll();
}

void PatchPage::saveType (bool asNew)
{
    const auto ch = channelRows.getChannels();
    if (ch.empty())
    {
        typeError.setColour (juce::Label::textColourId, colours::bad);
        typeError.setText ("Add at least one channel.", juce::dontSendNotification);
        return;
    }

    FixtureType t;
    t.name = tName.getText().trim().isEmpty() ? juce::String ("Custom fixture") : tName.getText().trim();
    t.shape = (FixtureShape) juce::jmax (0, tShape.getSelectedItemIndex());
    t.channels = ch;

    int index = typePicker.getSelectedItemIndex();
    processor.editShow ([&] (Show& sh)
    {
        if (asNew || ! juce::isPositiveAndBelow (index, (int) sh.types.size()))
        {
            sh.types.push_back (t);
            index = (int) sh.types.size() - 1;
        }
        else
            sh.types[(size_t) index] = t;
    }, true);

    lastPatch = processor.getPatchVersion();   // (refreshed here: the next tick mustn't load the type again and clear the message)
    refreshAll();
    typePicker.setSelectedItemIndex (index, juce::dontSendNotification);
    addType.setSelectedItemIndex (index, juce::dontSendNotification);
    loadType (index);
    typeError.setText (asNew ? "Added \"" + t.name + "\"." : "Saved. Fixtures of this type use the new channel layout.", juce::dontSendNotification);
    typeError.setColour (juce::Label::textColourId, colours::ok);
}

void PatchPage::deleteType()
{
    const int index = typePicker.getSelectedItemIndex();
    juce::String err;
    processor.editShow ([&] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (index, (int) sh.types.size())) return;
        if (sh.types.size() <= 1) { err = "Keep at least one type."; return; }
        for (auto& f : sh.fixtures)
            if (f.typeIndex == index) { err = "\"" + sh.types[(size_t) index].name + "\" is still used by " + f.name + "."; return; }

        sh.types.erase (sh.types.begin() + index);
        for (auto& f : sh.fixtures)
            if (f.typeIndex > index) --f.typeIndex;
    }, true);

    typeError.setColour (juce::Label::textColourId, err.isEmpty() ? colours::ok : colours::bad);
    typeError.setText (err.isEmpty() ? "Type deleted." : err, juce::dontSendNotification);
    refreshAll();
}


//==============================================================================
juce::String kindDescription (ChannelKind k)
{
    static const std::map<juce::String, juce::String> d {
        { "Generic", "anything else (stays 0)" },
        { "Dimmer", "brightness" },
        { "Red", "red" },
        { "Green", "green" },
        { "Blue", "blue" },
        { "White", "white" },
        { "Amber", "amber" },
        { "UV", "ultraviolet" },
        { "Strobe", "strobe / shutter" },
        { "Pan", "turn left/right" },
        { "PanFine", "pan, fine (16 bit)" },
        { "Tilt", "tilt up/down" },
        { "TiltFine", "tilt, fine (16 bit)" },
        { "ColorWheel", "colour wheel" },
        { "Gobo", "gobo wheel" },
        { "Speed", "movement / effect speed" },
        { "Haze", "haze / fog output" },
        { "Fan", "fan" },
        { "Program", "program / mode / macro (0 = DMX)" },
        { "Prism", "prism" }
    };
    const auto n = kindName (k);
    auto it = d.find (n);
    return it != d.end() ? n + "  -  " + it->second : n;
}

ChannelRowsEditor::ChannelRowsEditor()
{
    addButton.onClick = [this] { kinds.push_back (ChannelKind::Generic); rebuild(); changed(); };
    addAndMakeVisible (addButton);
}

void ChannelRowsEditor::setChannels (std::vector<ChannelKind> k)
{
    kinds = std::move (k);
    rebuild();
}

void ChannelRowsEditor::rebuild()
{
    rows.clear();
    for (int i = 0; i < (int) kinds.size(); ++i)
    {
        auto* r = rows.add (new Row());
        r->number.setText ("Ch " + juce::String (i + 1), juce::dontSendNotification);
        r->number.setFont (fonts::mono (14.0f));
        r->number.setColour (juce::Label::textColourId, colours::dim);
        for (int k = 0; k < (int) ChannelKind::NumKinds; ++k)
            r->kind.addItem (kindDescription ((ChannelKind) k), k + 1);
        r->kind.setSelectedId ((int) kinds[(size_t) i] + 1, juce::dontSendNotification);
        r->kind.onChange = [this, i, r] { kinds[(size_t) i] = (ChannelKind) (r->kind.getSelectedId() - 1); changed(); };
        r->up.setEnabled (i > 0);
        r->down.setEnabled (i + 1 < (int) kinds.size());
        r->up.onClick = [this, i] { std::swap (kinds[(size_t) i], kinds[(size_t) i - 1]); juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ChannelRowsEditor> (this)] { if (sp != nullptr) { sp->rebuild(); sp->changed(); } }); };
        r->down.onClick = [this, i] { std::swap (kinds[(size_t) i], kinds[(size_t) i + 1]); juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ChannelRowsEditor> (this)] { if (sp != nullptr) { sp->rebuild(); sp->changed(); } }); };
        r->remove.setTooltip ("Remove this channel");
        r->remove.onClick = [this, i] { kinds.erase (kinds.begin() + i); juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ChannelRowsEditor> (this)] { if (sp != nullptr) { sp->rebuild(); sp->changed(); } }); };
        for (juce::Component* c : { (juce::Component*) &r->number, (juce::Component*) &r->kind, (juce::Component*) &r->up,
                                    (juce::Component*) &r->down, (juce::Component*) &r->remove })
            addAndMakeVisible (c);
    }
    setSize (getWidth(), preferredHeight());
    resized();
}

void ChannelRowsEditor::paint (juce::Graphics& g)
{
    for (int i = 0; i < rows.size(); i += 2)   // zebra rows for reading across
    {
        g.setColour (colours::panelHi.withAlpha (0.5f));
        g.fillRect (0, i * rowH, getWidth(), rowH);
    }
}

void ChannelRowsEditor::resized()
{
    for (int i = 0; i < rows.size(); ++i)
    {
        auto r = juce::Rectangle<int> (0, i * rowH, getWidth(), rowH).reduced (2, 2);
        auto* row = rows[i];
        row->number.setBounds (r.removeFromLeft (52));
        row->remove.setBounds (r.removeFromRight (30));
        r.removeFromRight (4);
        row->down.setBounds (r.removeFromRight (52));
        row->up.setBounds (r.removeFromRight (40));
        r.removeFromRight (4);
        row->kind.setBounds (r);
    }
    addButton.setBounds (juce::Rectangle<int> (0, rows.size() * rowH + 3, juce::jmin (180, getWidth()), rowH - 4));
}

} // namespace sl::ui
