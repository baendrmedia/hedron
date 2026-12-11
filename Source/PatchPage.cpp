#include "PatchPage.h"
#include "FixtureLibrary.h"
#include "ChartReader.h"
#include "FilePick.h"

namespace sl::ui
{

static void setupSlider (juce::Slider& s, double lo, double hi, double step)
{
    // (a NumberField keeps its own style: a number you type or drag, not an LED bar)
    if (dynamic_cast<NumberField*> (&s) == nullptr) s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (lo, hi, step);
}

/** A channel as a light's manual names it: "Mode" for the program channel, "Colour wheel". */
static juce::String channelWord (ChannelKind k)
{
    switch (k)
    {
        case ChannelKind::Program:    return "Mode";
        case ChannelKind::ColorWheel: return "Colour wheel";
        case ChannelKind::PanFine:    return "Pan fine";
        case ChannelKind::TiltFine:   return "Tilt fine";
        case ChannelKind::Generic:    return "Other";
        default:                      return kindName (k);
    }
}

/** What a light's display shows for its address: "d005". */
static juce::String displayAddress (int address)
{
    return "d" + juce::String (address).paddedLeft ('0', 3);
}

PatchPage::PatchPage (HedronProcessor& p, UiState& s) : processor (p), state (s)
{
    styleHeading (listTitle, "Your lights");
    testLightsButton.setClickingTogglesState (true);
    testLightsButton.setTooltip ("Lights one light after the other in white (over whatever plays), picks it in the list and says "
                                 "its name and DMX address: walk the rig and check each one. Press again to stop.");
    testLightsButton.onClick = [this]
    {
        if (testLightsButton.getToggleState()) { testIndex = -1; testNextAt = 0.0; stepLightTest(); }
        else stopLightTest();
    };
    addAndMakeVisible (testLightsButton);
    testInfo.setFont (fonts::mono (13.0f));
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
    styleHeading (editTitle, "Selected light");
    styleHeading (addTitle, "Add lights");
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
    styleSectionLabel (curveLbl, "Dimmer curve");
    for (int c = 0; c < (int) DimmerCurve::NumCurves; ++c)
        curveCombo.addItem (curveLabel ((DimmerCurve) c), c + 1);
    curveCombo.setTitle ("Dimmer curve");
    curveCombo.setTooltip ("How its brightness goes out to it. LED lights jump up at the bottom of a fade and hardly change "
                           "at the top: LED (square law) evens that out, so a fade looks smooth, the way a lamp's does. "
                           "S-curve eases in and out. Linear sends the show's values as they are. The stage view shows "
                           "the light as the show means it either way.");
    curveCombo.onChange = [this]
    {
        if (syncing) return;
        const auto curve = (DimmerCurve) juce::jlimit (0, (int) DimmerCurve::NumCurves - 1, curveCombo.getSelectedId() - 1);
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) sh.fixtures[(size_t) i].curve = curve; }, true);
    };
    addAndMakeVisible (curveLbl);
    addAndMakeVisible (curveCombo);
    styleSectionLabel (addrLbl, "DMX address");
    styleSectionLabel (aimLbl, "Beam angle");
    styleSectionLabel (sizeLbl, "Size on stage");
    styleSectionLabel (rotLbl, "Rotation");
    styleSectionLabel (findLbl, "Find your light");
    styleSectionLabel (channelsLbl, "Or by channels");
    styleSectionLabel (addTypeLbl, "Type");
    styleSectionLabel (addCountLbl, "How many");
    styleSectionLabel (addAddrLbl, "Start address");
    styleSectionLabel (addNameLbl, "Name");
    styleSectionLabel (tNameLbl, "Type name");
    tName.setTitle ("Name of the type");
    styleSectionLabel (tShapeLbl, "Looks like");
    styleSectionLabel (tChannelsLbl, "Channels, in DMX order");

    for (auto* l : { &listTitle, &editTitle, &addTitle, &typesTitle, &nameLbl, &typeLbl, &addrLbl, &aimLbl, &sizeLbl, &rotLbl,
                     &findLbl, &channelsLbl, &addTypeLbl, &addCountLbl, &addAddrLbl, &addNameLbl, &tNameLbl, &tShapeLbl, &tChannelsLbl })
        addAndMakeVisible (*l);

    list.setRowHeight (28);   // (a row you click: at least 28 px)
    list.setMultipleSelectionEnabled (true);
    list.setColour (juce::ListBox::outlineColourId, colours::outline);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    problems.setColour (juce::Label::textColourId, colours::bad);
    problems.setFont (fonts::mono (12.0f));
    problems.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (problems);
    addressHint.setFont (fonts::mono (12.0f));
    addressHint.setJustificationType (juce::Justification::topLeft);
    addressHint.setTitle ("Where to set the addresses");
    addressHint.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (addressHint);

    // --- no lights yet
    emptyTitle.setText ("No lights yet.", juce::dontSendNotification);
    emptyTitle.setFont (fonts::mono (28.0f));
    emptyTitle.setColour (juce::Label::textColourId, colours::text);
    emptyTitle.setJustificationType (juce::Justification::centred);
    emptyHelp.setText ("Each light has a DMX address (set on its display, e.g. d001) and a channel mode (how many channels it "
                       "uses: in its manual).", juce::dontSendNotification);
    emptyHelp.setFont (fonts::mono (15.0f));
    emptyHelp.setColour (juce::Label::textColourId, colours::dim);
    emptyHelp.setJustificationType (juce::Justification::centred);
    emptyAddButton.setTooltip ("To the form on the right: find your light (in the library, from a photo of its DMX chart or by "
                               "its number of channels), say how many, and Add.");
    emptyAddButton.onClick = [this]
    {
        addType.grabKeyboardFocus();
        addLitUntil = juce::Time::getMillisecondCounterHiRes() * 0.001 + 1.6;
        repaint();
    };
    emptyDemoButton.setTooltip ("A small example rig (pars, moving heads, a strobe, a bar, a hazer) and five looks, to try things out.");
    emptyDemoButton.onClick = [this] { if (demoButton.onClick) demoButton.onClick(); };
    for (juce::Component* c : { (juce::Component*) &emptyTitle, (juce::Component*) &emptyHelp, (juce::Component*) &emptyAddButton,
                                (juce::Component*) &emptyDemoButton })
        addChildComponent (c);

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
        const int t = typeIndexIn (typeCombo);
        if (t < 0) return;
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
        processor.editShow ([&] (Show& sh) { for (int i : sel) if (i < (int) sh.fixtures.size()) { sh.fixtures[(size_t) i].aim = a; sh.fixtures[(size_t) i].aimedAt = false; } });
    };
    setupSlider (sizeSlider, 0.3, 3.0, 0.05);
    sizeSlider.setTextValueSuffix (juce::String::fromUTF8 (" \xc3\x97"));   // times as big as the type's own drawing
    sizeSlider.setDragStep (0.01);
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
                if (i < (int) sh.fixtures.size()) { sh.fixtures[(size_t) i].faceAudience = v; sh.fixtures[(size_t) i].aimedAt = false; if (v) sh.fixtures[(size_t) i].faceBand = false; }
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
                if (i < (int) sh.fixtures.size()) { sh.fixtures[(size_t) i].faceBand = v; sh.fixtures[(size_t) i].aimedAt = false; if (v) sh.fixtures[(size_t) i].faceAudience = false; }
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
    styleDestructive (deleteButton);
    duplicateButton.onClick = [this] { duplicateSelected(); };
    for (juce::Component* c : { (juce::Component*) &nameEdit, (juce::Component*) &typeCombo, (juce::Component*) &universeCombo, (juce::Component*) &addrSlider,
                                (juce::Component*) &aimSlider, (juce::Component*) &sizeSlider, (juce::Component*) &deleteButton,
                                (juce::Component*) &duplicateButton })
        addAndMakeVisible (c);

    // --- add
    addType.setTitle ("Type to add");
    setupSlider (addCount, 1, 32, 1);
    addCount.setDragStep (0.2);   // five pixels a light
    addCount.setValue (1);
    setupSlider (addAddr, 1, kUniverse, 1);
    addName.setText ("Par");
    addName.setTitle ("Name of the new lights");
    addCount.setTitle ("How many to add");
    addAddr.setTitle ("Start address");
    addType.setTooltip ("What kind of light: its type says which channel does what. The cheap LED pars' usual modes are first.");
    addType.onChange = [this] { addTypePicked(); };
    addCount.onValueChange = [this] { refreshAddInfo(); };
    addAddr.setTooltip ("The first light's DMX address. The next free one is filled in; each light after it follows on.");
    // by channel count: the cheap pars' modes with that many channels (again: the next one)
    for (int n : { 3, 4, 5, 6, 7, 8, 10 })
    {
        counts.push_back (n);
        auto* b = countButtons.add (new juce::TextButton (juce::String (n)));
        b->setTitle (juce::String (n) + " channels");
        b->setTooltip ("A plain LED par in its " + juce::String (n) + "-channel mode (the manual lists the modes; the light's "
                       "menu shows it, e.g. " + juce::String (n) + "CH). Again: the next kind with " + juce::String (n) + " channels.");
        b->setClickingTogglesState (false);
        b->onClick = [this, n] { pickByChannels (n); };
        addAndMakeVisible (b);
    }
    addChannels.setFont (fonts::mono (12.0f));
    addChannels.setColour (juce::Label::textColourId, colours::dim);
    addChannels.setJustificationType (juce::Justification::topLeft);
    addChannels.setTitle ("Its channels");
    addAndMakeVisible (addChannels);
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

    // --- types (folded away: a newcomer adds lights of a type there is, or one from the library or a photo)
    editTypesButton.setTooltip ("The channels of the picked light's type (or of the type to add), in DMX order: change them to "
                                "match the light's manual, or make a new type.");
    editTypesButton.onClick = [this]
    {
        const auto sel = state.selection;
        int t = processor.readShow ([&sel] (const Show& sh)
        {
            return sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) sh.fixtures.size()) ? -1 : sh.fixtures[(size_t) sel.front()].typeIndex;
        });
        if (t < 0) t = typeIndexIn (addType);
        showType (typePicker, t);
        loadType (t);
        openTypes (true);
    };
    addAndMakeVisible (editTypesButton);
    closeTypesButton.setTooltip ("Fold the fixture types away.");
    closeTypesButton.onClick = [this] { openTypes (false); };
    typePicker.setTitle ("Fixture type");
    typePicker.onChange = [this] { loadType (typeIndexIn (typePicker)); };
    tShape.addItemList (allShapeNames(), 1);
    tShape.setTooltip ("How the light is drawn in the stage view.");
    channelView.setViewedComponent (&channelRows, false);
    channelView.setScrollBarsShown (true, false);
    channelRows.onChange = [this] { typeError.setText ({}, juce::dontSendNotification); resized(); };
    blankTypeButton.setTooltip ("Start a new fixture type from scratch.");
    blankTypeButton.onClick = [this]
    {
        openTypes (true);
        typePicker.setSelectedId (0, juce::dontSendNotification);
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
            safe->openTypes (true);
            safe->typePicker.setSelectedId (0, juce::dontSendNotification);
            safe->tName.setText (t.name, false);
            safe->tShape.setSelectedItemIndex ((int) t.shape, juce::dontSendNotification);
            safe->channelRows.setChannels (t.channels);
            safe->typeError.setColour (juce::Label::textColourId, colours::dim);
            safe->typeError.setText ("From the library: check the channels against the light's manual"
                                     + juce::String (notes.isEmpty() ? "" : " (" + notes[0] + (notes.size() > 1 ? " ..." : "") + ")")
                                     + ", then Save as new type and add it above.", juce::dontSendNotification);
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
            else { typeError.setColour (juce::Label::textColourId, colours::bad); typeError.setText (err, juce::dontSendNotification); resized(); }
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
    styleDestructive (deleteTypeButton);
    for (juce::Component* c : { (juce::Component*) &typePicker, (juce::Component*) &tShape, (juce::Component*) &tName,
                                (juce::Component*) &channelView, (juce::Component*) &typeHelp, (juce::Component*) &typeError,
                                (juce::Component*) &blankTypeButton, (juce::Component*) &typeAsTextButton, (juce::Component*) &closeTypesButton,
                                (juce::Component*) &saveTypeButton, (juce::Component*) &newTypeButton, (juce::Component*) &deleteTypeButton })
        addAndMakeVisible (c);
    openTypes (false);

    state.addChangeListener (this);
    refreshAll();
}

std::vector<juce::Component*> PatchPage::typeEditor()
{
    return { &typesTitle, &typeHelpButton, &closeTypesButton, &typePicker, &blankTypeButton, &tNameLbl, &tName, &tShapeLbl, &tShape,
             &tChannelsLbl, &typeAsTextButton, &channelView, &typeError, &saveTypeButton, &newTypeButton, &deleteTypeButton, &typeHelp };
}

void PatchPage::openTypes (bool open)
{
    typesOpen = open;
    for (auto* c : typeEditor()) c->setVisible (open);
    editTypesButton.setVisible (! open);
    resized();
    repaint();
}

void PatchPage::showEmptyState (bool empty)
{
    shownEmpty = empty;
    for (juce::Component* c : { (juce::Component*) &emptyTitle, (juce::Component*) &emptyHelp, (juce::Component*) &emptyAddButton,
                                (juce::Component*) &emptyDemoButton })
        c->setVisible (empty);
    // no lights: no list, nothing to pick, nothing to test (the big Load the demo rig stands in for the small one)
    for (juce::Component* c : { (juce::Component*) &list, (juce::Component*) &addressHint, (juce::Component*) &editTitle,
                                (juce::Component*) &nameLbl, (juce::Component*) &nameEdit, (juce::Component*) &typeLbl, (juce::Component*) &typeCombo,
                                (juce::Component*) &roleLbl, (juce::Component*) &roleCombo, (juce::Component*) &addrLbl, (juce::Component*) &universeCombo,
                                (juce::Component*) &addrSlider, (juce::Component*) &aimLbl, (juce::Component*) &aimSlider, (juce::Component*) &sizeLbl,
                                (juce::Component*) &sizeSlider, (juce::Component*) &rotLbl, (juce::Component*) &rotSlider, (juce::Component*) &faceToggle,
                                (juce::Component*) &faceBandToggle, (juce::Component*) &standToggle, (juce::Component*) &houseToggle,
                                (juce::Component*) &curveLbl, (juce::Component*) &curveCombo,
                                (juce::Component*) &deleteButton, (juce::Component*) &duplicateButton, (juce::Component*) &demoButton })
        c->setVisible (! empty);
    testLightsButton.setEnabled (! empty);
    resized();
    repaint();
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
    if (addLitUntil > 0.0)   // Add a light: here
        outlinePad (g, addArea.toFloat(), colours::accent, 2.0f);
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
    showType (typePicker, index);
    showType (addType, index);
    addTypePicked();
    loadType (index);
    openTypes (true);
    typeError.setColour (juce::Label::textColourId, colours::ok);
    typeError.setText ("Added \"" + t.name + "\" from the photo: it's the type to add above. Set the light to that mode, Add it, then Test each light.",
                       juce::dontSendNotification);
    resized();
}

void PatchPage::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto left = r.removeFromLeft (r.getWidth() / 2 - 4).reduced (10);
    r.removeFromLeft (8);
    auto right = r.reduced (10);
    const int fieldW = 120;   // a number field: room for "512", "-180 deg", "1.00 x"
    auto row = [] (juce::Rectangle<int>& a, juce::Label& l, juce::Component& c)
    {
        auto line = a.removeFromTop (28);
        l.setBounds (line.removeFromLeft (110));
        c.setBounds (line.reduced (0, 2));
    };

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
    if (shownEmpty)
    {
        // no lights yet: what to do, big and plain where the list goes
        auto block = left.withSizeKeepingCentre (juce::jmin (left.getWidth(), 560), 200).translated (0, -left.getHeight() / 8);
        emptyTitle.setBounds (block.removeFromTop (48));
        emptyHelp.setBounds (block.removeFromTop (70).reduced (10, 0));
        block.removeFromTop (14);
        const int w = juce::jmin (210, (block.getWidth() - 14) / 2);
        auto btns = block.removeFromTop (40).withSizeKeepingCentre (w * 2 + 14, 40);
        emptyAddButton.setBounds (btns.removeFromLeft (w));
        emptyDemoButton.setBounds (btns.removeFromRight (w));
        problems.setBounds (left.withY (left.getBottom()).withHeight (0));
    }
    else
    {
        auto editArea = left.removeFromBottom (330);
        problems.setBounds (problems.getText().isNotEmpty() ? left.removeFromBottom (40) : left.withY (left.getBottom()).withHeight (0));
        addressHint.setBounds (left.removeFromBottom (36).withTrimmedTop (4));
        list.setBounds (left.withTrimmedBottom (4));

        editTitle.setBounds (editArea.removeFromTop (18));
        row (editArea, nameLbl, nameEdit);
        row (editArea, typeLbl, typeCombo);
        row (editArea, roleLbl, roleCombo);
        // numbers as fields you type or drag, as wide as their numbers need
        row (editArea, addrLbl, addrSlider);
        universeCombo.setBounds (addrSlider.getBounds().removeFromLeft (64));
        addrSlider.setBounds (addrSlider.getBounds().withTrimmedLeft (70).withWidth (fieldW));
        row (editArea, aimLbl, aimSlider);
        aimSlider.setBounds (aimSlider.getBounds().withWidth (fieldW));
        row (editArea, sizeLbl, sizeSlider);
        sizeSlider.setBounds (sizeSlider.getBounds().withWidth (fieldW));
        row (editArea, rotLbl, rotSlider);
        rotSlider.setBounds (rotSlider.getBounds().withWidth (fieldW));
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
        row (editArea, curveLbl, curveCombo);
        // Delete on its own at the left, the safe Duplicate at the right
        auto btns = editArea.removeFromTop (30).reduced (0, 2);
        btns.removeFromLeft (110);
        deleteButton.setBounds (btns.removeFromLeft (90));
        duplicateButton.setBounds (btns.removeFromRight (100));
    }

    // right: add lights (find the light first), then the fixture types, folded away until wanted
    const int addTop = right.getY();
    addTitle.setBounds (right.removeFromTop (20));
    {
        auto line = right.removeFromTop (28);
        findLbl.setBounds (line.removeFromLeft (110));
        line = line.reduced (0, 2);
        libraryButton.setBounds (line.removeFromLeft (124));
        line.removeFromLeft (6);
        chartButton.setBounds (line.removeFromLeft (juce::jmin (250, line.getWidth())));
    }
    {
        auto line = right.removeFromTop (28);
        channelsLbl.setBounds (line.removeFromLeft (110));
        line = line.reduced (0, 2);
        for (auto* b : countButtons)
        {
            b->setBounds (line.removeFromLeft (36));
            line.removeFromLeft (4);
        }
    }
    row (right, addTypeLbl, addType);
    {
        auto line = right.removeFromTop (38);
        line.removeFromLeft (110);
        addChannels.setBounds (line.withTrimmedTop (2));
    }
    row (right, addCountLbl, addCount);
    addCount.setBounds (addCount.getBounds().withWidth (fieldW));
    row (right, addAddrLbl, addAddr);
    addAddr.setBounds (addAddr.getBounds().withWidth (fieldW));
    row (right, addNameLbl, addName);
    {
        auto addRow = right.removeFromTop (32).reduced (0, 2);
        addButton.setBounds (addRow.removeFromRight (140));
        demoButton.setBounds (addRow.removeFromLeft (140));
    }
    addArea = juce::Rectangle<int> (right.getX(), addTop, right.getWidth(), right.getY() - addTop).expanded (6, 4);
    typesArea = addArea;   // (a photo dropped on the tab: lit here, where it's read)
    right.removeFromTop (14);

    if (! typesOpen)
    {
        editTypesButton.setBounds (right.removeFromTop (28).removeFromLeft (juce::jmin (260, right.getWidth())).reduced (0, 2));
        return;
    }
    {
        auto t = right.removeFromTop (22);
        closeTypesButton.setBounds (t.removeFromRight (70).reduced (0, 1));
        t.removeFromRight (6);
        typeHelpButton.setBounds (t.removeFromRight (60).reduced (0, 1));
        typesTitle.setBounds (t);
    }
    {
        // the type to change, or a new one from scratch
        auto line = right.removeFromTop (28).reduced (0, 2);
        blankTypeButton.setBounds (line.removeFromRight (60));
        line.removeFromRight (6);
        typePicker.setBounds (line);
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
    // Delete type on its own at the left, the two saves at the right
    deleteTypeButton.setBounds (tb.removeFromLeft (110));
    newTypeButton.setBounds (tb.removeFromRight (140));
    tb.removeFromRight (6);
    saveTypeButton.setBounds (tb.removeFromRight (100));
    // (the message line only while it says something: the channels get the room)
    typeError.setBounds (typeError.getText().isNotEmpty() ? right.removeFromBottom (36) : right.withY (right.getBottom()).withHeight (0));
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

        g.setFont (fonts::mono (13.0f));
        g.setColour (colours::dim);
        g.drawText (juce::String (row + 1), 0, 0, 26, h, juce::Justification::centredRight);   // numbers right-aligned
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
    refreshAddressHint();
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
    if (addLitUntil > 0.0 && juce::Time::getMillisecondCounterHiRes() * 0.001 >= addLitUntil) { addLitUntil = 0.0; repaint(); }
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

    auto [next, prob, empty] = processor.readShow ([] (const Show& sh) { return std::tuple (sh.nextFreeAddress(), sh.patchProblems(), sh.fixtures.empty()); });
    if (empty != shownEmpty) showEmptyState (empty);
    if (! addAddr.isMouseButtonDown()) addAddr.setValue (juce::jmin (next, kUniverse), juce::dontSendNotification);
    refreshAddInfo();
    refreshAddressHint();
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

    const bool firstFill = addType.getNumItems() == 0;
    for (auto* c : { &typeCombo, &addType, &typePicker })
        fillTypeCombo (*c, names);
    // a newcomer's first light: most likely a cheap LED par, not a 1-channel dimmer
    if (firstFill && names.contains ("RGB Par (3ch)"))
    {
        showType (addType, names.indexOf ("RGB Par (3ch)"));
        refreshAddInfo();
    }
    loadType (typeIndexIn (typePicker));
}

void PatchPage::fillTypeCombo (juce::ComboBox& c, const juce::StringArray& names)
{
    // the cheap LED pars' usual modes first, then the other built-in lights, then the set's own types; an item's ID
    // is its type's place in the show + 1
    const int keep = c.getSelectedId();
    c.clear (juce::dontSendNotification);
    std::vector<bool> listed ((size_t) names.size(), false);
    juce::StringArray builtin;
    for (const auto& t : Show::builtinTypes()) builtin.add (t.name);
    auto add = [&] (int i) { c.addItem (names[i], i + 1); listed[(size_t) i] = true; };

    c.addSectionHeading ("Cheap LED pars, by channel count");
    for (const auto& n : Show::commonParTypes())
        if (const int i = names.indexOf (n); i >= 0) add (i);
    c.addSectionHeading ("More lights");
    for (int i = 0; i < names.size(); ++i)
        if (! listed[(size_t) i] && builtin.contains (names[i])) add (i);
    if (std::find (listed.begin(), listed.end(), false) != listed.end())
    {
        c.addSectionHeading ("Your own types");
        for (int i = 0; i < names.size(); ++i)
            if (! listed[(size_t) i]) add (i);
    }
    showType (c, juce::isPositiveAndBelow (keep - 1, names.size()) ? keep - 1 : 0);
}

void PatchPage::addTypePicked()
{
    // its name: a par is a "Par" (Par 1, Par 2 ...), anything else is named after its type
    const auto name = processor.readShow ([i = typeIndexIn (addType)] (const Show& sh)
    {
        return juce::isPositiveAndBelow (i, (int) sh.types.size()) ? sh.types[(size_t) i].name : juce::String();
    });
    if (name.isNotEmpty())
        addName.setText (Show::commonParTypes().contains (name) ? juce::String ("Par") : name.upToFirstOccurrenceOf (" (", false, false));
    refreshAddInfo();
}

void PatchPage::refreshAddInfo()
{
    const int n = (int) addCount.getValue();
    addButton.setButtonText ("Add " + juce::String (n) + (n == 1 ? " light" : " lights"));

    // the type's channels, to check against the manual; the channel count it has lit
    auto [channels, name] = processor.readShow ([i = typeIndexIn (addType)] (const Show& sh)
    {
        return juce::isPositiveAndBelow (i, (int) sh.types.size()) ? std::pair (sh.types[(size_t) i].channels, sh.types[(size_t) i].name)
                                                                    : std::pair (std::vector<ChannelKind>(), juce::String());
    });
    const int count = (int) channels.size();
    const bool common = Show::commonParTypes().contains (name);
    for (size_t b = 0; b < counts.size(); ++b)
        countButtons[(int) b]->setToggleState (common && counts[b] == count, juce::dontSendNotification);

    juce::String text;
    for (int c = 0; c < count; ++c)
        text << (c > 0 ? ", " : "") << (c + 1) << " " << channelWord (channels[(size_t) c]);
    if (count > 0)
    {
        text << ". Set the light to its " << count << "-channel mode (" << count << "CH, the manual says how).";
        int kinds = 0;
        for (const auto& t : Show::builtinTypes())
            if (Show::commonParTypes().contains (t.name) && t.numChannels() == count) ++kinds;
        if (common && kinds > 1) text << " Not this order? " << count << " again.";
    }
    if (addChannels.getText() != text) addChannels.setText (text, juce::dontSendNotification);
}

void PatchPage::pickByChannels (int count)
{
    // the cheap pars' modes with that many channels, in the show (a built-in one deleted from it comes back)
    std::vector<std::pair<juce::String, int>> kinds;
    processor.readShow ([&] (const Show& sh)
    {
        for (const auto& n : Show::commonParTypes())
            for (const auto& b : Show::builtinTypes())
                if (b.name == n && b.numChannels() == count)
                {
                    int at = -1;
                    for (int i = 0; i < (int) sh.types.size() && at < 0; ++i) if (sh.types[(size_t) i].name == n) at = i;
                    kinds.push_back ({ n, at });
                }
        return 0;
    });
    if (kinds.empty()) return;
    const int now = typeIndexIn (addType);
    size_t pick = 0;
    for (size_t k = 0; k < kinds.size(); ++k)
        if (kinds[k].second >= 0 && kinds[k].second == now) pick = (k + 1) % kinds.size();
    auto [name, index] = kinds[pick];
    if (index < 0)
    {
        processor.editShow ([&, n = name] (Show& sh)
        {
            for (const auto& b : Show::builtinTypes()) if (b.name == n) { sh.types.push_back (b); break; }
            index = (int) sh.types.size() - 1;
        }, true);
        lastPatch = processor.getPatchVersion();
        refreshAll();
    }
    showType (addType, index);
    addTypePicked();
}

void PatchPage::refreshAddressHint()
{
    // the picked lights (the ones just added): what to set on their displays
    const auto sel = state.selection;
    juce::String text;
    bool tip = false;
    processor.readShow ([&] (const Show& sh)
    {
        std::vector<const Fixture*> picked;
        for (int i : sel) if (juce::isPositiveAndBelow (i, (int) sh.fixtures.size())) picked.push_back (&sh.fixtures[(size_t) i]);
        if (picked.empty())
        {
            tip = true;
            text = "Each light shows its DMX address on its display (d001 ...): pick a light here to see what to set it to.";
            return 0;
        }
        auto where = [] (const Fixture& f) { return displayAddress (f.address) + (f.universe > 1 ? " on U" + juce::String (f.universe) : juce::String()); };
        auto channels = [&sh] (const Fixture& f) { const auto* t = sh.typeOf (f); return t != nullptr ? t->numChannels() : 0; };
        const int n = channels (*picked.front());
        const bool sameMode = std::all_of (picked.begin(), picked.end(), [&] (const Fixture* f) { return channels (*f) == n; });
        if (picked.size() == 1)
        {
            const auto& f = *picked.front();
            text = "Set " + f.name + "'s display to " + where (f);
            if (n > 0) text << " and the light to its " << n << "-channel mode (it uses DMX " << f.address
                            << (n > 1 ? "-" + juce::String (f.address + n - 1) : juce::String()) << ").";
            return 0;
        }
        text = "Set the displays: ";
        const size_t shown = juce::jmin ((size_t) 6, picked.size());
        for (size_t k = 0; k < shown; ++k)
            text << (k > 0 ? ", " : "") << picked[k]->name << " to " << where (*picked[k]);
        if (picked.size() > shown) text << " ...";
        if (sameMode && n > 0) text << ". Each in its " << n << "-channel mode.";
        return 0;
    });
    addressHint.setColour (juce::Label::textColourId, tip ? colours::dim : colours::text);
    if (addressHint.getText() != text) addressHint.setText (text, juce::dontSendNotification);
    addressHint.setTooltip (text);
}

void PatchPage::loadSelectedFixture()
{
    const juce::ScopedValueSetter<bool> sv (syncing, true);
    const auto sel = state.selection;
    const bool any = ! sel.empty();

    for (juce::Component* c : { (juce::Component*) &typeCombo, (juce::Component*) &roleCombo, (juce::Component*) &universeCombo, (juce::Component*) &aimSlider, (juce::Component*) &sizeSlider,
                                (juce::Component*) &rotSlider, (juce::Component*) &faceToggle, (juce::Component*) &faceBandToggle, (juce::Component*) &standToggle,
                                (juce::Component*) &houseToggle, (juce::Component*) &curveCombo, (juce::Component*) &deleteButton, (juce::Component*) &duplicateButton })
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
        showType (typeCombo, f.typeIndex);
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
        // several lights with different curves: none picked (choosing one sets them all)
        const bool sameCurve = std::all_of (sel.begin(), sel.end(), [&] (int i) { return i >= (int) sh.fixtures.size() || sh.fixtures[(size_t) i].curve == f.curve; });
        curveCombo.setSelectedId (sameCurve ? (int) f.curve + 1 : 0, juce::dontSendNotification);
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
    const int ti = typeIndexIn (addType);
    const int count = (int) addCount.getValue();
    int addr = (int) addAddr.getValue();
    const auto base = addName.getText().trim().isEmpty() ? juce::String ("Light") : addName.getText().trim();

    std::vector<int> added;
    processor.editShow ([&] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (ti, (int) sh.types.size())) return;
        const int n = sh.types[(size_t) ti].numChannels();
        const int existing = (int) sh.fixtures.size();
        // numbered on from the lights of that name there are: Par, then Par 2, Par 3 ...
        int highest = 0;
        for (const auto& f : sh.fixtures)
        {
            if (f.name == base) highest = juce::jmax (highest, 1);
            else if (f.name.startsWith (base + " ") && f.name.substring (base.length() + 1).containsOnly ("0123456789"))
                highest = juce::jmax (highest, f.name.substring (base.length() + 1).getIntValue());
        }
        const bool numbered = count > 1 || highest > 0;

        for (int i = 0; i < count; ++i)
        {
            Fixture f;
            f.name = numbered ? base + " " + juce::String (highest + i + 1) : base;
            f.typeIndex = ti;
            f.curve = defaultCurveFor (sh.types[(size_t) ti]);   // a new LED light: LED curve (lights from before stay linear)
            f.address = addr;
            f.y = sh.types[(size_t) ti].shape == FixtureShape::Haze ? 0.85f : 0.15f;
            if (count > 1) f.x = 0.1f + 0.8f * (float) i / (float) (count - 1);
            else
            {
                // one at a time: left, right, then in between, so the looks have lights on both sides (not all on
                // one spot in the middle)
                f.x = 0.5f;
                for (float x : { 0.1f, 0.9f, 0.37f, 0.63f, 0.23f, 0.77f, 0.5f })
                    if (std::none_of (sh.fixtures.begin(), sh.fixtures.end(), [&] (const Fixture& o)
                                      { return std::abs (o.x - x) < 0.05f && std::abs (o.y - f.y) < 0.1f; }))
                    { f.x = x; break; }
            }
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
        resized();
        return;
    }

    FixtureType t;
    t.name = tName.getText().trim().isEmpty() ? juce::String ("Custom fixture") : tName.getText().trim();
    t.shape = (FixtureShape) juce::jmax (0, tShape.getSelectedItemIndex());
    t.channels = ch;

    int index = typeIndexIn (typePicker);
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
    showType (typePicker, index);
    showType (addType, index);
    refreshAddInfo();
    loadType (index);
    typeError.setText (asNew ? "Added \"" + t.name + "\"." : "Saved. Fixtures of this type use the new channel layout.", juce::dontSendNotification);
    typeError.setColour (juce::Label::textColourId, colours::ok);
    resized();
}

void PatchPage::deleteType()
{
    const int index = typeIndexIn (typePicker);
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
    refreshAll();
    typeError.setText (err.isEmpty() ? "Type deleted." : err, juce::dontSendNotification);
    resized();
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
        styleDestructive (r->remove);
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
        r.removeFromRight (12);   // (apart from Up and Down: it throws the channel away)
        row->down.setBounds (r.removeFromRight (52));
        row->up.setBounds (r.removeFromRight (40));
        r.removeFromRight (4);
        row->kind.setBounds (r);
    }
    addButton.setBounds (juce::Rectangle<int> (0, rows.size() * rowH + 3, juce::jmin (180, getWidth()), rowH - 4));
}

} // namespace sl::ui
