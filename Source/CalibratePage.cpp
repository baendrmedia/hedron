#include "CalibratePage.h"

namespace sl::ui
{

using TestMode = HedronProcessor::TestMode;

static void barSlider (juce::Slider& s, double lo, double hi, double step)
{
    s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (lo, hi, step);
}

namespace
{
    struct ColourDef { const char* name; float Calibration::* member; ChannelKind kind; };
    const ColourDef colourDefs[] = {
        { "Red",         &Calibration::gainR,     ChannelKind::Red },
        { "Green",       &Calibration::gainG,     ChannelKind::Green },
        { "Blue",        &Calibration::gainB,     ChannelKind::Blue },
        { "White",       &Calibration::gainW,     ChannelKind::White },
        { "Amber",       &Calibration::gainA,     ChannelKind::Amber },
        { "UV",          &Calibration::gainUV,    ChannelKind::UV },
        { "Max dimmer",  &Calibration::dimmerMax, ChannelKind::Dimmer },
    };
}

CalibratePage::CalibratePage (HedronProcessor& p, UiState& s) : processor (p), state (s), visualizer (p, s)
{
    addAndMakeVisible (visualizer);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    styleHeading (title, "Calibrate");
    styleHeading (testTitle, "Test");
    styleHeading (colourTitle, "Colour out");
    styleHeading (moveTitle, "Moving head");
    for (auto* l : { &title, &testTitle, &colourTitle, &moveTitle }) content.addAndMakeVisible (*l);

    selectionLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    content.addAndMakeVisible (selectionLabel);

    testToggle.setTooltip ("While on, the selected lights show the test colour or position, over whatever is playing.");
    testToggle.onClick = [this] { applyTest(); };
    content.addAndMakeVisible (testToggle);

    const std::pair<const char*, TestMode> modes[] = {
        { "White", TestMode::White }, { "Red", TestMode::Red }, { "Green", TestMode::Green },
        { "Blue", TestMode::Blue }, { "Position", TestMode::Position } };
    for (auto [name, m] : modes)
    {
        auto* b = modeButtons.add (new juce::TextButton (name));
        b->setRadioGroupId (4711);
        b->setClickingTogglesState (true);
        b->setToggleState (m == mode, juce::dontSendNotification);
        b->onClick = [this, m = m] { mode = m; testToggle.setToggleState (true, juce::dontSendNotification); applyTest(); };
        content.addAndMakeVisible (b);
    }

    for (auto& d : colourDefs)
    {
        auto* row = colourRows.add (new Row());
        styleSectionLabel (row->label, d.name);
        barSlider (row->slider, 0.0, 100.0, 1.0);
        row->slider.setTextValueSuffix (" %");
        row->slider.onValueChange = [this, row, m = d.member]
        {
            const float v = (float) row->slider.getValue() / 100.0f;
            edit ([v, m] (Calibration& c) { c.*m = v; });
        };
        content.addAndMakeVisible (row->label);
        content.addAndMakeVisible (row->slider);
    }

    styleSectionLabel (testPanLbl, "Test pan");
    styleSectionLabel (testTiltLbl, "Test tilt");
    styleSectionLabel (panRangeLbl, "Pan range");
    styleSectionLabel (tiltRangeLbl, "Tilt range");
    styleSectionLabel (panCentreLbl, "Pan facing audience");
    styleSectionLabel (tiltCentreLbl, "Tilt straight up/down");
    styleSectionLabel (panLimLbl, "Pan limits");
    styleSectionLabel (tiltLimLbl, "Tilt limits");
    for (auto* l : { &testPanLbl, &testTiltLbl, &panRangeLbl, &tiltRangeLbl, &panCentreLbl, &tiltCentreLbl, &panLimLbl, &tiltLimLbl })
        content.addAndMakeVisible (*l);

    const auto degree = juce::String::fromUTF8 ("\xc2\xb0");
    barSlider (testPan, 0, 255, 1);
    barSlider (testTilt, 0, 255, 1);
    testPan.setValue (128, juce::dontSendNotification);
    testTilt.setValue (128, juce::dontSendNotification);
    auto moveTest = [this]
    {
        processor.setTestPosition ((int) testPan.getValue(), (int) testTilt.getValue());
        if (mode != TestMode::Position)
        {
            mode = TestMode::Position;
            for (auto* b : modeButtons) b->setToggleState (b->getButtonText() == "Position", juce::dontSendNotification);
        }
        testToggle.setToggleState (true, juce::dontSendNotification);
        applyTest();
    };
    testPan.onValueChange = moveTest;
    testTilt.onValueChange = moveTest;

    barSlider (panRange, 90, 720, 5);
    panRange.setTextValueSuffix (degree);
    panRange.onValueChange = [this] { const float v = (float) panRange.getValue(); edit ([v] (Calibration& c) { c.panRange = v; }); };
    barSlider (tiltRange, 90, 360, 5);
    tiltRange.setTextValueSuffix (degree);
    tiltRange.onValueChange = [this] { const float v = (float) tiltRange.getValue(); edit ([v] (Calibration& c) { c.tiltRange = v; }); };
    barSlider (panCentre, 0, 255, 1);
    panCentre.onValueChange = [this] { const int v = (int) panCentre.getValue(); edit ([v] (Calibration& c) { c.panCentre = v; }); };
    barSlider (tiltCentre, 0, 255, 1);
    tiltCentre.onValueChange = [this] { const int v = (int) tiltCentre.getValue(); edit ([v] (Calibration& c) { c.tiltCentre = v; }); };
    usePan.setTooltip ("Move the real head with Test pan until it faces the audience, then click.");
    usePan.onClick = [this] { panCentre.setValue (testPan.getValue()); };
    useTilt.setTooltip ("Move the real head with Test tilt until it points straight up (or down when hung), then click.");
    useTilt.onClick = [this] { tiltCentre.setValue (testTilt.getValue()); };

    panInvert.onClick = [this] { const bool v = panInvert.getToggleState(); edit ([v] (Calibration& c) { c.panInvert = v; }); };
    tiltInvert.onClick = [this] { const bool v = tiltInvert.getToggleState(); edit ([v] (Calibration& c) { c.tiltInvert = v; }); };

    for (auto* sl : { &panLimits, &tiltLimits })
    {
        sl->setSliderStyle (juce::Slider::TwoValueHorizontal);
        sl->setRange (0, 255, 1);
        sl->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        sl->setPopupDisplayEnabled (true, true, nullptr);
    }
    panLimits.setMinAndMaxValues (0, 255, juce::dontSendNotification);
    tiltLimits.setMinAndMaxValues (0, 255, juce::dontSendNotification);
    panLimits.onValueChange = [this]
    {
        const int lo = (int) panLimits.getMinValue(), hi = (int) panLimits.getMaxValue();
        edit ([lo, hi] (Calibration& c) { c.panMin = lo; c.panMax = hi; });
    };
    tiltLimits.onValueChange = [this]
    {
        const int lo = (int) tiltLimits.getMinValue(), hi = (int) tiltLimits.getMaxValue();
        edit ([lo, hi] (Calibration& c) { c.tiltMin = lo; c.tiltMax = hi; });
    };

    for (juce::Component* c : { (juce::Component*) &testPan, (juce::Component*) &testTilt, (juce::Component*) &panRange,
                                (juce::Component*) &tiltRange, (juce::Component*) &panCentre, (juce::Component*) &tiltCentre,
                                (juce::Component*) &usePan, (juce::Component*) &useTilt, (juce::Component*) &panInvert,
                                (juce::Component*) &tiltInvert, (juce::Component*) &panLimits, (juce::Component*) &tiltLimits })
        content.addAndMakeVisible (c);

    copyToType.onClick = [this]
    {
        const auto sel = state.selection;
        processor.editShow ([&] (Show& sh)
        {
            if (sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) sh.fixtures.size())) return;
            const auto& src = sh.fixtures[(size_t) sel.front()];
            for (auto& f : sh.fixtures)
                if (f.typeIndex == src.typeIndex) f.cal = src.cal;
        }, true);
    };
    resetButton.onClick = [this] { edit ([] (Calibration& c) { c = Calibration {}; }); load(); };
    content.addAndMakeVisible (copyToType);
    content.addAndMakeVisible (resetButton);

    // ---- light timing ----
    styleHeading (timingTitle, "Light timing");
    styleSectionLabel (timingLbl, "Lights");
    barSlider (timing, -250.0, 250.0, 5.0);
    timing.setTextValueSuffix (" ms");
    timing.setDoubleClickReturnValue (true, 0.0);
    timing.setTooltip ("Left: the lights earlier, right: later, than the sound. Double-click: back to 0.");
    timing.onValueChange = [this] { processor.setLightDelay ((float) timing.getValue()); updateTimingHint(); };
    styleSectionLabel (stageTimingLbl, "Stage view");
    barSlider (stageTiming, -250.0, 250.0, 5.0);
    stageTiming.setTextValueSuffix (" ms");
    stageTiming.setDoubleClickReturnValue (true, 0.0);
    stageTiming.setTooltip ("Left: the stage view earlier, right: later, than the sound (while REAPER plays). Double-click: back to 0.");
    stageTiming.onValueChange = [this] { processor.setStageDelay ((float) stageTiming.getValue()); updateTimingHint(); };
    timingHint.setFont (fonts::mono (12.5f));
    timingHint.setColour (juce::Label::textColourId, colours::dim);
    timingHint.setJustificationType (juce::Justification::topLeft);
    timingHint.setMinimumHorizontalScale (1.0f);
    for (auto* c : { (juce::Component*) &timingTitle, (juce::Component*) &timingLbl, (juce::Component*) &timing, (juce::Component*) &timingHint,
                     (juce::Component*) &stageTimingLbl, (juce::Component*) &stageTiming })
        content.addAndMakeVisible (c);
    timing.setValue (processor.getLightDelay(), juce::dontSendNotification);
    stageTiming.setValue (processor.getStageDelay(), juce::dontSendNotification);
    updateTimingHint();

    // ---- the strobe limit (the show's) ----
    styleHeading (strobeTitle, "Strobe");
    strobeLimit.setTooltip ("On: no strobe or flashing effect faster than 8 flashes a second, and a strobe holds steady after 8 seconds "
                            "(the next look or pad press strobes again). Off: they flash as the looks and pads say. Saved with the show.");
    strobeLimit.onClick = [this]
    {
        const bool on = strobeLimit.getToggleState();
        auto set = [this] (bool v)
        {
            processor.editShow ([v] (Show& s) { s.strobeLimit = v; });
            strobeLimit.setToggleState (v, juce::dontSendNotification);
            updateStrobeHint();
        };
        set (on);
        EditPlan step;
        step.name = on ? "Hedron: strobe limit on" : "Hedron: strobe limit off";
        processor.getReaper().applyEdit (step, 0, nullptr, [set, on] { set (! on); }, [set, on] { set (on); });
    };
    strobeHint.setFont (fonts::mono (12.5f));
    strobeHint.setJustificationType (juce::Justification::topLeft);
    strobeHint.setMinimumHorizontalScale (1.0f);
    for (auto* c : { (juce::Component*) &strobeTitle, (juce::Component*) &strobeLimit, (juce::Component*) &strobeHint })
        content.addAndMakeVisible (c);
    strobeLimit.setToggleState (processor.readShow ([] (const Show& s) { return s.strobeLimit; }), juce::dontSendNotification);
    updateStrobeHint();

    // ---- guided alignment for moving heads ----
    styleHeading (alignTitle, "Align moving heads");
    styleHeading (fineTitle, "Fine tuning");
    alignHint.setText ("Makes each real head point where the stage view shows it. Do it once per head, at the rehearsal "
                       "space, with the lights on. Pick a head:", juce::dontSendNotification);
    stepTitle.setFont (fonts::display (24.0f));
    stepTitle.setColour (juce::Label::textColourId, colours::bright);
    for (auto* l : { &alignHint, &stepText, &alignReadout })
    {
        l->setFont (fonts::mono (13.0f));
        l->setColour (juce::Label::textColourId, l == &alignReadout ? colours::dim : colours::text);
        l->setJustificationType (juce::Justification::topLeft);
        l->setMinimumHorizontalScale (1.0f);
    }
    styleSectionLabel (tiltNudgeLbl, "Tilt");
    styleSectionLabel (panNudgeLbl, "Pan");
    for (auto* l : { &alignTitle, &fineTitle, &alignHint, &stepTitle, &stepText, &alignReadout, &tiltNudgeLbl, &panNudgeLbl })
        content.addAndMakeVisible (*l);

    for (int k = 0; k < 2; ++k)
    {
        const bool pan = k == 1;
        for (int amount : { -10, -1, 1, 10 })
        {
            auto* b = (pan ? panNudges : tiltNudges).add (new juce::TextButton ((amount > 0 ? "+" : juce::String()) + juce::String (amount)));
            b->setTooltip (juce::String (pan ? "Pan" : "Tilt") + (std::abs (amount) == 1 ? ": a small step" : ": a big step"));
            b->onClick = [this, pan, amount] { nudge (pan, amount); };
            content.addAndMakeVisible (b);
        }
    }
    turnRound.setTooltip ("The beam leans backwards instead of forwards: turn the head half way round.");
    turnRound.onClick = [this]
    {
        const auto range = processor.readShow ([this] (const Show& sh) { return juce::isPositiveAndBelow (alignFixture, (int) sh.fixtures.size()) ? sh.fixtures[(size_t) alignFixture].cal.panRange : 540.0f; });
        nudge (true, juce::roundToInt (180.0f / range * 255.0f));
    };
    sameSide.onClick = [this] { setStep (4); };
    otherSide.setTooltip ("Flips the pan direction for this head (for a head that's mirrored in its own menu, or hung the other way).");
    otherSide.onClick = [this]
    {
        const int fi = alignFixture;
        processor.editShow ([fi] (Show& sh)
        {
            if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
            auto& c = sh.fixtures[(size_t) fi].cal;
            c.panInvert = ! c.panInvert;
            c.panOffset += c.panInvert ? 1 : -1;     // keeps "facing the audience" where step 2 put it
        }, true);
        setStep (3);   // look again
    };
    alignHelp.setTooltip ("Open the manual at Aligning the moving heads.");
    alignHelp.onClick = [this] { if (onHelp) onHelp ("aligning-the-moving-heads"); };
    content.addAndMakeVisible (alignHelp);
    // step 4: the movement range
    styleSectionLabel (rangeTiltLbl, "Tilt");
    styleSectionLabel (rangePanLbl, "Pan");
    for (auto* l : { &rangeTiltText, &rangePanText })
    {
        l->setFont (fonts::mono (13.0f));
        l->setColour (juce::Label::textColourId, colours::text);
    }
    for (auto* sl : { &rangeTilt, &rangePan })
    {
        sl->setSliderStyle (juce::Slider::TwoValueHorizontal);
        sl->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    }
    rangeTilt.setTitle ("Tilt range of movement");
    rangePan.setTitle ("Pan range of movement");
    rangeTilt.setTooltip ("How far the head may lean: from (left handle) to (right handle), in degrees from straight up; "
                          "more is further forwards, towards the audience. The looks' movement is spread over it.");
    rangePan.setTooltip ("How far the head may turn: in degrees from facing the audience. One side only (0 to 90) or "
                         "both (45 one way to 45 the other). The looks' movement is spread over it.");
    rangeTilt.onValueChange = [this]
    {
        const float lo = (float) rangeTilt.getMinValue(), hi = (float) rangeTilt.getMaxValue();
        setRange ([lo, hi] (Calibration& c) { c.tiltFrom = lo; c.tiltTo = hi; });
    };
    rangePan.onValueChange = [this]
    {
        const float lo = (float) rangePan.getMinValue(), hi = (float) rangePan.getMaxValue();
        setRange ([lo, hi] (Calibration& c) { c.panFrom = lo; c.panTo = hi; });
    };
    fitLooks.setTooltip ("Reads how far this head's looks move it (every look, its effects, its aimed positions) and spreads that "
                         "over the range: small sways then use all of it. Again after you've made new looks.");
    fitLooks.onClick = [this]
    {
        const auto span = processor.readShow ([fi = alignFixture] (const Show& sh) { return sh.lookSpanOf (fi); });
        setRange ([span] (Calibration& c) { c.lookTiltLo = span[0]; c.lookTiltHi = span[1]; c.lookPanLo = span[2]; c.lookPanHi = span[3]; });
    };
    rangeOff.setTooltip ("No movement range for this head: the looks move it exactly as they're written.");
    rangeOff.onClick = [this]
    {
        const int fi = alignFixture;
        processor.editShow ([fi] (Show& sh) { if (juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) sh.fixtures[(size_t) fi].cal.rangeOn = false; });
        showRange();
    };
    rangeToAll.setTooltip ("Gives the other moving heads this range too (each fitted to its own looks; the pan turned round for a "
                           "head on the other side, so both turn outwards).");
    rangeToAll.onClick = [this]
    {
        const int fi = alignFixture;
        const auto heads = movingHeads();
        processor.editShow ([fi, heads] (Show& sh)
        {
            if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
            const auto& from = sh.fixtures[(size_t) fi];
            for (int h : heads)
            {
                if (h == fi || ! juce::isPositiveAndBelow (h, (int) sh.fixtures.size())) continue;
                const auto span = sh.lookSpanOf (h);
                auto& c = sh.fixtures[(size_t) h].cal;
                c.rangeOn = from.cal.rangeOn;
                c.tiltFrom = from.cal.tiltFrom; c.tiltTo = from.cal.tiltTo;
                // a head on the other side of the stage turns the other way (mirrored), so both turn outwards
                const bool mirrored = (from.x < 0.5f) != (sh.fixtures[(size_t) h].x < 0.5f);
                c.panFrom = mirrored ? -from.cal.panTo : from.cal.panFrom;
                c.panTo   = mirrored ? -from.cal.panFrom : from.cal.panTo;
                c.lookTiltLo = span[0]; c.lookTiltHi = span[1]; c.lookPanLo = span[2]; c.lookPanHi = span[3];
            }
        });
    };
    for (juce::Component* c : { (juce::Component*) &rangeTiltLbl, (juce::Component*) &rangePanLbl, (juce::Component*) &rangeTiltText,
                                (juce::Component*) &rangePanText, (juce::Component*) &rangeTilt, (juce::Component*) &rangePan,
                                (juce::Component*) &fitLooks, (juce::Component*) &rangeOff, (juce::Component*) &rangeToAll })
        content.addChildComponent (c);

    backStep.onClick = [this] { setStep (alignStep - 1); };
    nextStep.onClick = [this] { setStep (alignStep >= 5 ? 0 : alignStep + 1); };
    for (auto* b : { &turnRound, &sameSide, &otherSide, &backStep, &nextStep })
        content.addAndMakeVisible (b);
    nextStep.setColour (juce::TextButton::buttonColourId, colours::accent);
    nextStep.setColour (juce::TextButton::textColourOffId, colours::ink);

    // ---- brightness per kind of light ----
    styleHeading (trimTitle, "Brightness");
    trimHint.setText ("Each kind of light brighter or darker than the looks make it, here: in a small club the front "
                      "down, the back up. After the looks and pads, before the master. Double-click: 100 %.", juce::dontSendNotification);
    // ---- head positions ----
    styleHeading (posTitle, "Head positions");
    posHint.setText ("Where the moving heads point, by name. Aim each head at each spot once per room: looks and pads "
                     "that use a position (and made looks, once a position is aimed) land there.", juce::dontSendNotification);
    for (auto* l : { &trimHint, &posHint, &aimText, &aimReadout })
    {
        l->setFont (fonts::mono (12.5f));
        l->setColour (juce::Label::textColourId, l == &aimText ? colours::text : colours::dim);
        l->setJustificationType (juce::Justification::topLeft);
        l->setMinimumHorizontalScale (1.0f);
    }
    aimTitle.setFont (fonts::display (22.0f));
    aimTitle.setColour (juce::Label::textColourId, colours::bright);
    styleSectionLabel (aimTiltLbl, "Tilt");
    styleSectionLabel (aimPanLbl, "Pan");
    for (auto* c : { (juce::Component*) &trimTitle, (juce::Component*) &trimHint, (juce::Component*) &posTitle, (juce::Component*) &posHint,
                     (juce::Component*) &aimTitle, (juce::Component*) &aimText, (juce::Component*) &aimReadout, (juce::Component*) &aimTiltLbl,
                     (juce::Component*) &aimPanLbl, (juce::Component*) &addPosition, (juce::Component*) &aimDone, (juce::Component*) &posHelp })
        content.addAndMakeVisible (c);
    for (int k = 0; k < 2; ++k)
    {
        const bool pan = k == 1;
        for (int amount : { -10, -1, 1, 10 })
        {
            auto* b = (pan ? aimPanNudges : aimTiltNudges).add (new juce::TextButton ((amount > 0 ? "+" : juce::String()) + juce::String (amount)));
            b->setTitle (juce::String (pan ? "Aim pan " : "Aim tilt ") + (amount > 0 ? "+" : "") + juce::String (amount));
            b->setTooltip (juce::String (pan ? "Pan" : "Tilt") + (std::abs (amount) == 1 ? ": a small step" : ": a big step") + " for the head picked above");
            b->onClick = [this, pan, amount] { nudgeAim (pan, amount); };
            content.addAndMakeVisible (b);
        }
    }
    addPosition.setTooltip ("A new head position (up to 8).");
    addPosition.onClick = [this]
    {
        juce::String made;
        processor.editShow ([&made] (Show& sh)
        {
            if (sh.headPositions.size() >= kMaxHeadPositions) return;
            juce::String name = "Position";
            for (int n = 2; sh.headPosition (name).isNotEmpty(); ++n) name = "Position " + juce::String (n);
            sh.headPositions.add (name);
            made = name;
        });
        rebuildPositionRows();
        if (made.isNotEmpty()) if (auto* r = posRows.getLast()) r->label.showEditor();
    };
    aimDone.setColour (juce::TextButton::buttonColourId, colours::accent);
    aimDone.setColour (juce::TextButton::textColourOffId, colours::ink);
    aimDone.onClick = [this] { startAiming ({}); };
    posHelp.setTooltip ("Open the manual at Head positions.");
    posHelp.onClick = [this] { if (onHelp) onHelp ("head-positions"); };

    hint.setText ("Select lights in the stage view. Turn on Test and look at the real lights while you adjust. "
                  "Colour: lower the channel that's too strong until White looks white. Moving heads: set the range "
                  "from the manual (only for the stage view). Use the alignment steps above for where the heads point. Limits keep a head from pointing "
                  "somewhere it shouldn't. Invert and limits change what's sent to the head; range and centres only "
                  "change the stage view. Fine steps: hold Shift while dragging a slider, or click it and use the arrow keys.", juce::dontSendNotification);
    hint.setFont (juce::FontOptions (11.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    content.addAndMakeVisible (hint);

    state.addChangeListener (this);
    rebuildHeadButtons();
    rebuildTrimRows();
    rebuildPositionRows();
    setStep (0);
    load();
}

CalibratePage::~CalibratePage()
{
    state.removeChangeListener (this);
    processor.stopTest();
}

void CalibratePage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (8);
    paintPanel (g, r.removeFromRight (400));
}

void CalibratePage::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto side = r.removeFromRight (400).reduced (6);
    r.removeFromRight (8);
    visualizer.setBounds (r);
    viewport.setBounds (side);

    const int w = side.getWidth() - viewport.getScrollBarThickness() - 8;
    juce::Rectangle<int> a (4, 4, w, 2000);
    auto line = [&a] (int h) { auto l = a.removeFromTop (h); a.removeFromTop (4); return l; };
    auto row = [&] (juce::Label& l, juce::Component& c)
    {
        auto ln = line (24);
        l.setBounds (ln.removeFromLeft (150));
        c.setBounds (ln);
    };

    // guided alignment first: it's what you need at the rehearsal space
    {
        auto ln = line (24);
        alignHelp.setBounds (ln.removeFromRight (64));
        alignTitle.setBounds (ln);
    }
    alignHint.setBounds (line (48));
    if (! headButtons.isEmpty())
    {
        auto ln = line (30);
        const int bw = ln.getWidth() / headButtons.size();
        for (auto* b : headButtons) b->setBounds (ln.removeFromLeft (bw).reduced (2, 0));
    }
    if (alignStep > 0)
    {
        stepTitle.setBounds (line (26));
        stepText.setBounds (line (alignStep == 4 ? 100 : 70));
        auto nudgeRow = [&] (juce::Label& lbl, juce::OwnedArray<juce::TextButton>& bs, juce::TextButton* extra)
        {
            auto ln = line (30);
            lbl.setBounds (ln.removeFromLeft (44));
            if (extra != nullptr) { extra->setBounds (ln.removeFromRight (120).reduced (2, 0)); ln.removeFromRight (4); }
            const int bw = ln.getWidth() / bs.size();
            for (auto* b : bs) b->setBounds (ln.removeFromLeft (bw).reduced (2, 0));
        };
        if (tiltNudges[0]->isVisible()) nudgeRow (tiltNudgeLbl, tiltNudges, nullptr);
        if (panNudges[0]->isVisible())  nudgeRow (panNudgeLbl, panNudges, &turnRound);
        if (sameSide.isVisible())
        {
            auto ln = line (34);
            sameSide.setBounds (ln.removeFromLeft (ln.getWidth() / 2).reduced (2, 0));
            otherSide.setBounds (ln.reduced (2, 0));
        }
        if (rangeTilt.isVisible())
        {
            auto tl = line (20);
            rangeTiltLbl.setBounds (tl.removeFromLeft (44));
            rangeTiltText.setBounds (tl);
            rangeTilt.setBounds (line (24).withTrimmedLeft (44));
            auto pl = line (20);
            rangePanLbl.setBounds (pl.removeFromLeft (44));
            rangePanText.setBounds (pl);
            rangePan.setBounds (line (24).withTrimmedLeft (44));
            auto bl = line (30);
            fitLooks.setBounds (bl.removeFromLeft (bl.getWidth() / 2).reduced (2, 0));
            rangeOff.setBounds (bl.reduced (2, 0));
            rangeToAll.setBounds (line (30).reduced (2, 0));
        }
        {
            auto ln = line (32);
            nextStep.setBounds (ln.removeFromRight (120).reduced (2, 0));
            backStep.setBounds (ln.removeFromLeft (90).reduced (2, 0));
        }
        alignReadout.setBounds (line (34));
    }
    a.removeFromTop (12);

    // brightness per kind of light
    trimTitle.setBounds (line (22));
    trimHint.setBounds (line (46));
    for (auto* tr : trimRows)
    {
        auto ln = line (24);
        tr->label.setBounds (ln.removeFromLeft (110));
        tr->slider.setBounds (ln);
        auto names = line (16);
        names.removeFromLeft (110);
        tr->lights.setBounds (names);
    }
    a.removeFromTop (12);

    // head positions
    {
        auto ln = line (24);
        posHelp.setBounds (ln.removeFromRight (64));
        posTitle.setBounds (ln);
    }
    posHint.setBounds (line (46));
    for (auto* pr : posRows)
    {
        auto ln = line (26);
        pr->remove.setBounds (ln.removeFromRight (26).reduced (1, 0));
        pr->pad.setBounds (ln.removeFromRight (48).reduced (2, 0));
        pr->aim.setBounds (ln.removeFromRight (52).reduced (2, 0));
        pr->label.setBounds (ln.removeFromLeft (110));
        pr->status.setBounds (ln);
    }
    if (addPosition.isVisible()) addPosition.setBounds (line (26).removeFromLeft (130));
    if (aimingAt.isNotEmpty())
    {
        a.removeFromTop (4);
        aimTitle.setBounds (line (26));
        aimText.setBounds (line (64));
        if (! aimHeadButtons.isEmpty())
        {
            auto ln = line (30);
            const int bw = ln.getWidth() / aimHeadButtons.size();
            for (auto* b : aimHeadButtons) b->setBounds (ln.removeFromLeft (bw).reduced (2, 0));
        }
        auto nudgeRow = [&] (juce::Label& lbl, juce::OwnedArray<juce::TextButton>& bs)
        {
            auto ln = line (30);
            lbl.setBounds (ln.removeFromLeft (44));
            const int bw = ln.getWidth() / bs.size();
            for (auto* b : bs) b->setBounds (ln.removeFromLeft (bw).reduced (2, 0));
        };
        nudgeRow (aimTiltLbl, aimTiltNudges);
        nudgeRow (aimPanLbl, aimPanNudges);
        {
            auto ln = line (32);
            aimDone.setBounds (ln.removeFromRight (120).reduced (2, 0));
            aimReadout.setBounds (ln);
        }
    }
    a.removeFromTop (12);

    timingTitle.setBounds (line (22));
    row (timingLbl, timing);
    row (stageTimingLbl, stageTiming);
    timingHint.setBounds (line (78));
    a.removeFromTop (12);

    strobeTitle.setBounds (line (22));
    strobeLimit.setBounds (line (24));
    strobeHint.setBounds (line (62));
    a.removeFromTop (12);

    fineTitle.setBounds (line (22));
    title.setVisible (false);
    selectionLabel.setBounds (line (20));
    a.removeFromTop (4);

    testTitle.setBounds (line (16));
    testToggle.setBounds (line (24));
    {
        auto ln = line (26);
        const int bw = ln.getWidth() / modeButtons.size();
        for (auto* b : modeButtons) b->setBounds (ln.removeFromLeft (bw).reduced (2, 0));
    }
    a.removeFromTop (8);

    colourTitle.setBounds (line (16));
    for (auto* cr : colourRows) row (cr->label, cr->slider);
    a.removeFromTop (8);

    moveTitle.setBounds (line (16));
    row (testPanLbl, testPan);
    row (testTiltLbl, testTilt);
    row (panRangeLbl, panRange);
    row (tiltRangeLbl, tiltRange);
    {
        auto ln = line (24);
        panCentreLbl.setBounds (ln.removeFromLeft (150));
        usePan.setBounds (ln.removeFromRight (96));
        ln.removeFromRight (4);
        panCentre.setBounds (ln);
    }
    {
        auto ln = line (24);
        tiltCentreLbl.setBounds (ln.removeFromLeft (150));
        useTilt.setBounds (ln.removeFromRight (96));
        ln.removeFromRight (4);
        tiltCentre.setBounds (ln);
    }
    {
        auto ln = line (24);
        ln.removeFromLeft (150);
        panInvert.setBounds (ln.removeFromLeft (ln.getWidth() / 2));
        tiltInvert.setBounds (ln);
    }
    row (panLimLbl, panLimits);
    row (tiltLimLbl, tiltLimits);
    a.removeFromTop (8);
    {
        auto ln = line (28);
        resetButton.setBounds (ln.removeFromRight (80));
        ln.removeFromRight (6);
        copyToType.setBounds (ln);
    }
    hint.setBounds (line (110));

    content.setSize (w + 8, a.getY() + 4);
}

void CalibratePage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // aiming: a head picked in the stage view is the one the buttons move
    if (aimingAt.isNotEmpty() && state.selection.size() == 1)
    {
        const auto heads = movingHeads();
        if (std::find (heads.begin(), heads.end(), state.selection.front()) != heads.end() && state.selection.front() != aimHead)
            pickAimHead (state.selection.front());
    }
    load();
    applyTest();   // test follows the selection
}

template <typename Fn>
void CalibratePage::edit (Fn&& fn)
{
    if (loading) return;
    const auto sel = state.selection;
    processor.editShow ([&] (Show& s)
    {
        for (int i : sel)
            if (juce::isPositiveAndBelow (i, (int) s.fixtures.size()))
                fn (s.fixtures[(size_t) i].cal);
    }, true);   // rebuilds the output corrections
}

void CalibratePage::applyTest()
{
    if (aimingAt.isNotEmpty()) { aimTest(); return; }   // aiming: the heads stay at the position
    if (testToggle.getToggleState() && ! state.selection.empty())
    {
        processor.setTestPosition ((int) testPan.getValue(), (int) testTilt.getValue());
        processor.setTest (state.selection, mode);
    }
    else
        processor.stopTest();
}

void CalibratePage::stopTesting()
{
    if (testToggle.getToggleState())
    {
        testToggle.setToggleState (false, juce::dontSendNotification);
        processor.stopTest();
    }
}

void CalibratePage::updateTimingHint()
{
    const auto ms = processor.getLightDelay();
    const auto stage = processor.getStageDelay();
    juce::String s = ms == 0.0f ? juce::String ("Lights: they go out as the show plays. If they come late (the box, the fixtures), move "
                                                "left; if they come early, right.")
                   : ms > 0.0f ? "Lights: " + juce::String (juce::roundToInt (ms)) + " ms later than the sound."
                               : "Lights: " + juce::String (juce::roundToInt (-ms)) + " ms earlier. Hedron tells REAPER it has that "
                                 "much delay, so REAPER plays it the song ahead and the other tracks that much later.";
    s << "\nStage view: "
      << (stage == 0.0f ? juce::String ("with what you hear while REAPER plays. If it looks late or early on this computer, move it.")
                        : juce::String (juce::roundToInt (std::abs (stage))) + (stage > 0.0f ? " ms later" : " ms earlier")
                              + " than what you hear (the lights don't change).");
    timingHint.setText (s, juce::dontSendNotification);
}

void CalibratePage::updateStrobeHint()
{
    const bool on = strobeLimit.getToggleState();
    strobeHint.setColour (juce::Label::textColourId, on ? colours::dim : adviceColour());
    strobeHint.setText (on ? "Keeps strobes kind to the audience's eyes. Switch it off for a show that wants long, fast strobe."
                           : "Off: strobes flash as fast and as long as the looks say. Fast, long strobe can set off seizures in "
                             "photosensitive people: tell the venue, which may put a strobe warning at the door.",
                        juce::dontSendNotification);
}

void CalibratePage::load()
{
    if (const bool limit = processor.readShow ([] (const Show& s) { return s.strobeLimit; }); limit != strobeLimit.getToggleState())
    {
        strobeLimit.setToggleState (limit, juce::dontSendNotification);
        updateStrobeHint();
    }
    const juce::ScopedValueSetter<bool> sv (loading, true);
    const auto sel = state.selection;

    struct Info { bool ok = false; juce::String name, typeName; Calibration cal; std::vector<ChannelKind> kinds; };
    auto info = processor.readShow ([&] (const Show& s)
    {
        Info in;
        if (sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) s.fixtures.size())) return in;
        auto& f = s.fixtures[(size_t) sel.front()];
        in.ok = true;
        in.name = sel.size() == 1 ? f.name : f.name + " + " + juce::String ((int) sel.size() - 1) + " more";
        in.cal = f.cal;
        if (auto* t = s.typeOf (f)) { in.typeName = t->name; in.kinds = t->channels; }
        return in;
    });

    auto has = [&info] (ChannelKind k) { return std::find (info.kinds.begin(), info.kinds.end(), k) != info.kinds.end(); };

    selectionLabel.setText (info.ok ? info.name : juce::String ("Select lights in the stage view"), juce::dontSendNotification);
    selectionLabel.setColour (juce::Label::textColourId, info.ok ? colours::text : colours::dim);
    copyToType.setButtonText (info.typeName.isNotEmpty() ? "Copy to all \"" + info.typeName.upToFirstOccurrenceOf (" (", false, false) + "\"" : "Copy to all of this type");

    for (int i = 0; i < colourRows.size(); ++i)
    {
        auto& d = colourDefs[i];
        auto* r = colourRows[i];
        const bool present = info.ok && has (d.kind);
        r->slider.setEnabled (present);
        r->label.setAlpha (present ? 1.0f : 0.4f);
        if (! r->slider.isMouseButtonDown())
            r->slider.setValue (info.cal.*(d.member) * 100.0f, juce::dontSendNotification);
    }

    const bool moving = info.ok && (has (ChannelKind::Pan) || has (ChannelKind::Tilt));
    for (juce::Component* c : { (juce::Component*) &testPan, (juce::Component*) &testTilt, (juce::Component*) &panRange,
                                (juce::Component*) &tiltRange, (juce::Component*) &panCentre, (juce::Component*) &tiltCentre,
                                (juce::Component*) &usePan, (juce::Component*) &useTilt, (juce::Component*) &panInvert,
                                (juce::Component*) &tiltInvert, (juce::Component*) &panLimits, (juce::Component*) &tiltLimits })
        c->setEnabled (moving);
    for (auto* l : { &testPanLbl, &testTiltLbl, &panRangeLbl, &tiltRangeLbl, &panCentreLbl, &tiltCentreLbl, &panLimLbl, &tiltLimLbl })
        l->setAlpha (moving ? 1.0f : 0.4f);
    modeButtons.getLast()->setEnabled (moving);

    if (! panRange.isMouseButtonDown())   panRange.setValue (info.cal.panRange, juce::dontSendNotification);
    if (! tiltRange.isMouseButtonDown())  tiltRange.setValue (info.cal.tiltRange, juce::dontSendNotification);
    if (! panCentre.isMouseButtonDown())  panCentre.setValue (info.cal.panCentre, juce::dontSendNotification);
    if (! tiltCentre.isMouseButtonDown()) tiltCentre.setValue (info.cal.tiltCentre, juce::dontSendNotification);
    panInvert.setToggleState (info.cal.panInvert, juce::dontSendNotification);
    tiltInvert.setToggleState (info.cal.tiltInvert, juce::dontSendNotification);
    if (! panLimits.isMouseButtonDown())  panLimits.setMinAndMaxValues (info.cal.panMin, info.cal.panMax, juce::dontSendNotification);
    if (! tiltLimits.isMouseButtonDown()) tiltLimits.setMinAndMaxValues (info.cal.tiltMin, info.cal.tiltMax, juce::dontSendNotification);

    for (auto* b : { &copyToType, &resetButton }) b->setEnabled (info.ok);
    testToggle.setEnabled (info.ok);
}

void CalibratePage::tick (const DmxFrame& f)
{
    // a loaded show can bring its own light timing
    if (! timing.isMouseButtonDown() && std::abs (timing.getValue() - processor.getLightDelay()) > 0.01)
    {
        timing.setValue (processor.getLightDelay(), juce::dontSendNotification);
        updateTimingHint();
    }
    if (! stageTiming.isMouseButtonDown() && std::abs (stageTiming.getValue() - processor.getStageDelay()) > 0.01)
    {
        stageTiming.setValue (processor.getStageDelay(), juce::dontSendNotification);
        updateTimingHint();
    }
    visualizer.setFrame (f);

    if (processor.getPatchVersion() != shownHeadsVersion)
    {
        rebuildHeadButtons();
        rebuildTrimRows();
    }
    showTrims();
    if (currentPositionsKey() != positionsKey) rebuildPositionRows();

    if (alignStep == 4 || alignStep == 5)   // the range shown, then the check: the stage view and the real head move together
    {
        sweepPhase += 1.0 / 30.0;
        sendAlignPosition();
    }
}

//==============================================================================
std::vector<int> CalibratePage::movingHeads() const
{
    return processor.readShow ([] (const Show& s)
    {
        std::vector<int> out;
        for (int i = 0; i < (int) s.fixtures.size(); ++i)
            if (auto* t = s.typeOf (s.fixtures[(size_t) i]))
                if (t->indexOfKind (ChannelKind::Pan) >= 0)
                    out.push_back (i);
        return out;
    });
}

void CalibratePage::rebuildHeadButtons()
{
    shownHeadsVersion = processor.getPatchVersion();
    headButtons.clear();
    const auto heads = movingHeads();
    for (int fi : heads)
    {
        const auto name = processor.readShow ([fi] (const Show& s) { return s.fixtures[(size_t) fi].name; });
        auto* b = headButtons.add (new juce::TextButton (name));
        b->setClickingTogglesState (false);
        b->setToggleState (fi == alignFixture, juce::dontSendNotification);
        b->onClick = [this, fi] { startAlign (fi); };
        content.addAndMakeVisible (b);
    }
    alignHint.setText (heads.empty() ? juce::String ("No moving heads in the patch.")
                                     : juce::String ("Makes each real head point where the stage view shows it. Do it once per head, at the rehearsal "
                                                     "space, with the lights on. Pick a head:"),
                       juce::dontSendNotification);
    if (std::find (heads.begin(), heads.end(), alignFixture) == heads.end() && alignStep > 0)
        setStep (0);
    resized();
}

void CalibratePage::startAlign (int fixture)
{
    if (aimingAt.isNotEmpty()) startAiming ({});
    alignFixture = fixture;
    for (int i = 0; i < headButtons.size(); ++i)
        headButtons[i]->setToggleState (movingHeads()[(size_t) i] == fixture, juce::dontSendNotification);
    // the stage view reads pan/tilt the way the looks are written: 128 = facing the audience / straight up
    processor.editShow ([fixture] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fixture, (int) sh.fixtures.size())) return;
        auto& c = sh.fixtures[(size_t) fixture].cal;
        c.panCentre = 128;
        c.tiltCentre = 128;
    }, true);
    state.setSelection ({ fixture });
    setStep (1);
}

void CalibratePage::showRange()
{
    struct R { Calibration cal; bool left = true; };
    const auto r = processor.readShow ([fi = alignFixture] (const Show& sh)
    {
        R out;
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return out;
        const auto& f = sh.fixtures[(size_t) fi];
        out.cal = f.cal;
        out.left = std::cos (juce::degreesToRadians (f.aim)) < 0.0f;   // + pan is the audience's left (a head standing up)
        return out;
    });
    const auto& c = r.cal;
    const double tiltHalf = juce::jmax (10.0, (double) c.tiltRange * 0.5), panHalf = juce::jmax (10.0, (double) c.panRange * 0.5);
    rangeTilt.setRange (-tiltHalf, tiltHalf, 5.0);
    rangePan.setRange (-panHalf, panHalf, 5.0);
    if (! rangeTilt.isMouseButtonDown()) rangeTilt.setMinAndMaxValues (c.tiltFrom, c.tiltTo, juce::dontSendNotification);
    if (! rangePan.isMouseButtonDown())  rangePan.setMinAndMaxValues (c.panFrom, c.panTo, juce::dontSendNotification);
    auto tiltWords = [] (float d)
    {
        const int a = juce::roundToInt (std::abs (d));
        return a == 0 ? juce::String ("straight up") : juce::String (a) + (d > 0 ? "° forwards" : "° backwards");
    };
    auto panWords = [left = r.left] (float d)
    {
        const int a = juce::roundToInt (std::abs (d));
        return a == 0 ? juce::String ("at the audience") : juce::String (a) + "° " + ((d > 0) == left ? "left" : "right");
    };
    rangeTiltText.setText (c.rangeOn ? tiltWords (c.tiltFrom) + " to " + tiltWords (c.tiltTo) : juce::String ("as the looks say"), juce::dontSendNotification);
    rangePanText.setText (c.rangeOn ? panWords (c.panFrom) + " to " + panWords (c.panTo) + " (as the audience sees it)"
                                    : juce::String ("as the looks say"), juce::dontSendNotification);
    rangeOff.setEnabled (c.rangeOn);
}

void CalibratePage::setRange (std::function<void (Calibration&)> change)
{
    const int fi = alignFixture;
    processor.editShow ([fi, change] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
        auto& c = sh.fixtures[(size_t) fi].cal;
        if (! c.rangeOn && c.lookTiltLo == 0 && c.lookTiltHi == 255 && c.lookPanLo == 0 && c.lookPanHi == 255)
        {
            // the first time: fitted to the head's looks
            const auto span = sh.lookSpanOf (fi);
            c.lookTiltLo = span[0]; c.lookTiltHi = span[1]; c.lookPanLo = span[2]; c.lookPanHi = span[3];
        }
        c.rangeOn = true;
        change (c);
    });
    showRange();
}

void CalibratePage::setStep (int step)
{
    alignStep = juce::jlimit (0, 5, step);
    const bool on = alignStep > 0;
    struct S { const char* title; const char* text; bool tilt, pan, question; };
    static const S steps[] = {
        { "", "", false, false, false },
        { "Step 1 of 4: straight up",
          "The head should now point straight up (like the stage view). Use the Tilt buttons until the real beam points "
          "straight up, or straight down if the head hangs from a truss.", true, false, false },
        { "Step 2 of 4: towards the audience",
          "The head now leans forward. Use the Pan buttons until the real beam leans straight towards the audience "
          "(the middle of the room). If it leans backwards, press Turn round.", false, true, false },
        { "Step 3 of 4: left or right",
          "Now it leans to one side. Compare the real beam with the stage view: does it lean to the same side of the "
          "stage (as seen from the audience)?", false, false, true },
        { "Step 4 of 4: where it may move",
          "How far may the head lean forwards and turn to the sides? Set its tilt and pan range (your head's own angles, "
          "Tilt range and Pan range, come from its manual). Hedron spreads the movement your looks use over this range, "
          "for the real head and the stage view alike. The head moves through the range now.", false, false, false },
        { "Done",
          "The head sweeps from side to side: the real beam and the stage view should move together. Next to finish, "
          "or pick the other head.", false, false, false },
    };
    auto& st = steps[alignStep];
    stepTitle.setText (st.title, juce::dontSendNotification);
    stepText.setText (st.text, juce::dontSendNotification);
    for (auto* l : { &stepTitle, &stepText, &alignReadout }) l->setVisible (on);
    for (auto* b : tiltNudges) b->setVisible (on && st.tilt);
    for (auto* b : panNudges) b->setVisible (on && st.pan);
    tiltNudgeLbl.setVisible (on && st.tilt);
    panNudgeLbl.setVisible (on && st.pan);
    turnRound.setVisible (on && st.pan);
    sameSide.setVisible (on && st.question);
    otherSide.setVisible (on && st.question);
    backStep.setVisible (on);
    backStep.setEnabled (alignStep > 1);
    nextStep.setVisible (on && ! st.question);
    nextStep.setButtonText (alignStep == 5 ? "Finish" : "Next");
    for (juce::Component* c : { (juce::Component*) &rangeTiltLbl, (juce::Component*) &rangePanLbl, (juce::Component*) &rangeTiltText,
                                (juce::Component*) &rangePanText, (juce::Component*) &rangeTilt, (juce::Component*) &rangePan,
                                (juce::Component*) &fitLooks, (juce::Component*) &rangeOff, (juce::Component*) &rangeToAll })
        c->setVisible (alignStep == 4);
    if (alignStep == 4) showRange();

    if (on)
    {
        mode = TestMode::Position;
        for (auto* b : modeButtons) b->setToggleState (b->getButtonText() == "Position", juce::dontSendNotification);
        testToggle.setToggleState (true, juce::dontSendNotification);
        sweepPhase = 0.0;
        sendAlignPosition();
    }
    else
    {
        for (auto* b : headButtons) b->setToggleState (false, juce::dontSendNotification);
        stopTesting();
    }
    resized();
}

void CalibratePage::sendAlignPosition()
{
    // where the look-side values ask the head to point in each step (the stage view draws exactly this)
    int pan = 128, tilt = 128;
    if (alignStep == 2) tilt = 170;
    if (alignStep == 3) { pan = 168; tilt = 170; }
    if (alignStep == 4)
    {
        // through the range: the looks' span, as the looks would move it (the range spreads it)
        const auto cal = processor.readShow ([this] (const Show& s) { return juce::isPositiveAndBelow (alignFixture, (int) s.fixtures.size()) ? s.fixtures[(size_t) alignFixture].cal : Calibration {}; });
        const double a = 0.5 + 0.5 * std::sin (sweepPhase * 0.9), b = 0.5 + 0.5 * std::sin (sweepPhase * 0.55);
        pan  = cal.rangeOn ? juce::roundToInt (cal.lookPanLo + a * (cal.lookPanHi - cal.lookPanLo)) : 128;
        tilt = cal.rangeOn ? juce::roundToInt (cal.lookTiltLo + b * (cal.lookTiltHi - cal.lookTiltLo)) : 170;
    }
    if (alignStep == 5) { pan = 128 + juce::roundToInt (40.0 * std::sin (sweepPhase * 1.3)); tilt = 170; }
    testPan.setValue (pan, juce::dontSendNotification);
    testTilt.setValue (tilt, juce::dontSendNotification);
    processor.setTestPosition (pan, tilt);
    processor.setTest ({ alignFixture }, TestMode::Position);

    const auto cal = processor.readShow ([this] (const Show& s)
    {
        return juce::isPositiveAndBelow (alignFixture, (int) s.fixtures.size()) ? s.fixtures[(size_t) alignFixture].cal : Calibration {};
    });
    auto sign = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v); };
    alignReadout.setText ("Pan offset " + sign (cal.panOffset) + ", tilt offset " + sign (cal.tiltOffset)
                          + (cal.panInvert ? ", pan flipped" : "") + (cal.tiltInvert ? ", tilt flipped" : ""),
                          juce::dontSendNotification);
}

void CalibratePage::nudge (bool pan, int amount)
{
    const int fi = alignFixture;
    processor.editShow ([fi, pan, amount] (Show& sh)
    {
        if (! juce::isPositiveAndBelow (fi, (int) sh.fixtures.size())) return;
        auto& c = sh.fixtures[(size_t) fi].cal;
        auto& v = pan ? c.panOffset : c.tiltOffset;
        v = juce::jlimit (-255, 255, v + amount);
    }, true);   // rebuilds the output corrections
    sendAlignPosition();
}

//==============================================================================
// brightness per kind of light

namespace
{
    juce::String trimRoleLabel (FixtureRole r)
    {
        switch (r)
        {
            case FixtureRole::Back:   return "Back (drums)";
            case FixtureRole::Bar:    return "Bars";
            case FixtureRole::Head:   return "Moving heads";
            case FixtureRole::Centre: return "Centre";
            case FixtureRole::Front:
            case FixtureRole::Auto:
            case FixtureRole::NumRoles: break;
        }
        return "Front";
    }
}

void CalibratePage::rebuildTrimRows()
{
    // one row per kind of light the rig has, with its lights
    struct Kind { FixtureRole role; juce::StringArray lights; };
    const auto kinds = processor.readShow ([] (const Show& sh)
    {
        std::vector<Kind> out;
        for (auto role : kTrimRoles)
        {
            Kind k { role, {} };
            for (const auto& f : sh.fixtures)
            {
                // (a light with no brightness of its own, a hazer, isn't one the trim changes)
                const auto* t = sh.typeOf (f);
                const bool bright = t != nullptr && std::any_of (t->channels.begin(), t->channels.end(),
                                                                 [] (ChannelKind c) { return c == ChannelKind::Dimmer || isColourKind (c); });
                if (bright && effectiveRole (f, t) == role) k.lights.add (f.name);
            }
            if (! k.lights.isEmpty()) out.push_back (k);
        }
        return out;
    });
    juce::String key;
    for (const auto& k : kinds) key << roleName (k.role) << ":" << k.lights.joinIntoString (",") << ";";
    if (key == trimRowsKey && trimRows.size() == (int) kinds.size()) return;
    trimRowsKey = key;
    trimRows.clear();
    for (const auto& k : kinds)
    {
        auto* row = trimRows.add (new TrimRow());
        row->role = k.role;
        styleSectionLabel (row->label, trimRoleLabel (k.role));
        row->lights.setText (k.lights.joinIntoString (", "), juce::dontSendNotification);
        row->lights.setFont (juce::FontOptions (11.0f));
        row->lights.setColour (juce::Label::textColourId, colours::dim);
        row->lights.setMinimumHorizontalScale (0.7f);
        barSlider (row->slider, 0.0, kMaxTrim * 100.0, 1.0);
        row->slider.setTextValueSuffix (" %");
        row->slider.setDoubleClickReturnValue (true, 100.0);
        row->slider.setTitle (trimRoleLabel (k.role) + " brightness");
        row->slider.setTooltip ("How bright the " + trimRoleLabel (k.role).toLowerCase() + " lights are here, against what the looks "
                                "say: below 100 % darker, above brighter (up to full). Double-click: 100 %.");
        row->slider.onValueChange = [this, row] { setTrim (row->role, (float) row->slider.getValue() / 100.0f); };
        content.addAndMakeVisible (row->label);
        content.addAndMakeVisible (row->lights);
        content.addAndMakeVisible (row->slider);
    }
    trimHint.setText (kinds.empty() ? juce::String ("No lights in the patch yet.")
                                    : juce::String ("Each kind of light brighter or darker than the looks make it, here: in a small club the front "
                                                    "down, the back up. After the looks and pads, before the master. Double-click: 100 %."),
                      juce::dontSendNotification);
    showTrims();
    resized();
}

void CalibratePage::showTrims()
{
    const auto trims = processor.readShow ([] (const Show& sh) { return sh.trims; });
    const juce::ScopedValueSetter<bool> sv (loading, true);
    for (auto* row : trimRows)
        if (! row->slider.isMouseButtonDown())
            if (const double v = juce::roundToInt (trims[(size_t) row->role] * 100.0f); std::abs (row->slider.getValue() - v) > 0.01)
                row->slider.setValue (v, juce::dontSendNotification);
    juce::String place;
    if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->placeName) place = hooks->placeName();
    const auto title = place.isNotEmpty() ? "Brightness at " + place : juce::String ("Brightness");
    if (trimTitle.getText() != title) trimTitle.setText (title, juce::dontSendNotification);
}

void CalibratePage::setTrim (FixtureRole role, float value)
{
    if (loading) return;
    Trims now;
    processor.editShow ([&] (Show& sh)
    {
        sh.trims[(size_t) role] = juce::jlimit (0.0f, kMaxTrim, value);
        now = sh.trims;
    });
    // the app: the place in use keeps them (each place its own)
    if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->trimsHere) hooks->trimsHere (now);
}

//==============================================================================
// head positions

juce::String CalibratePage::currentPositionsKey() const
{
    return processor.readShow ([] (const Show& sh)
    {
        juce::String key = sh.headPositions.joinIntoString ("|");
        for (const auto& f : sh.fixtures)
            if (const auto* t = sh.typeOf (f); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0)
            {
                key << ";" << f.name;
                for (const auto& [name, aim] : f.aims) key << "," << name;
            }
        return key;
    });
}

void CalibratePage::rebuildPositionRows()
{
    positionsKey = currentPositionsKey();
    // (a message about a pad made just now is old once a position was renamed, added or removed)
    posHint.setText ("Where the moving heads point, by name. Aim each head at each spot once per room: looks and pads "
                     "that use a position (and made looks, once a position is aimed) land there.", juce::dontSendNotification);
    struct Info { juce::StringArray names; std::vector<int> aimed; int heads = 0; };
    const auto info = processor.readShow ([] (const Show& sh)
    {
        Info in;
        in.names = sh.headPositions;
        for (const auto& name : sh.headPositions)
        {
            int n = 0;
            for (const auto& f : sh.fixtures)
                if (const auto* t = sh.typeOf (f); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0 && f.aims.count (name) > 0) ++n;
            in.aimed.push_back (n);
        }
        for (const auto& f : sh.fixtures)
            if (const auto* t = sh.typeOf (f); t != nullptr && t->indexOfKind (ChannelKind::Pan) >= 0) ++in.heads;
        return in;
    });

    posRows.clear();
    for (int i = 0; i < info.names.size(); ++i)
    {
        auto* row = posRows.add (new PosRow());
        row->name = info.names[i];
        row->label.setText (row->name, juce::dontSendNotification);
        row->label.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        row->label.setColour (juce::Label::textColourId, row->name == aimingAt ? colours::accent : colours::text);
        row->label.setEditable (false, true);   // double-click: rename
        row->label.setTooltip ("Double-click to rename it (the looks and pads that use it follow).");
        row->label.onTextChange = [this, row]
        {
            const auto from = row->name, to = row->label.getText().trim();
            bool ok = false;
            processor.editShow ([&] (Show& sh) { ok = sh.renameHeadPosition (from, to); });
            if (ok && aimingAt == from) aimingAt = to;
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<CalibratePage> (this)] { if (safe != nullptr) safe->rebuildPositionRows(); });
        };
        const int aimed = info.aimed[(size_t) i];
        row->status.setText (info.heads == 0 ? juce::String ("no heads")
                             : aimed == 0 ? juce::String ("not aimed yet")
                             : "aimed " + juce::String (aimed) + "/" + juce::String (info.heads),
                             juce::dontSendNotification);
        row->status.setFont (fonts::mono (12.0f));
        row->status.setColour (juce::Label::textColourId, aimed > 0 && aimed == info.heads ? colours::text : colours::dim);
        row->aim.setTitle ("Aim " + row->name);
        row->aim.setTooltip ("Point the heads at " + row->name + " and aim each one there.");
        row->aim.setEnabled (info.heads > 0);
        row->aim.setClickingTogglesState (false);
        row->aim.setToggleState (row->name == aimingAt, juce::dontSendNotification);
        // (later: the rows are made again, this button with them)
        row->aim.onClick = [safe = juce::Component::SafePointer<CalibratePage> (this), n = row->name]
        {
            juce::MessageManager::callAsync ([safe, n] { if (safe != nullptr) safe->startAiming (safe->aimingAt == n ? juce::String() : n); });
        };
        row->pad.setTitle ("Pad " + row->name);
        row->pad.setTooltip ("A flash pad that points the heads at " + row->name + " (only where they point: it goes under the "
                             "looks and colour pads), with its look in My looks.");
        row->pad.onClick = [this, n = row->name] { makePositionPad (n); };
        row->remove.setTitle ("Remove " + row->name);
        row->remove.setTooltip ("Remove " + row->name + " (asks first).");
        row->remove.onClick = [this, n = row->name] { removePosition (n); };
        for (juce::Component* c : { (juce::Component*) &row->label, (juce::Component*) &row->status, (juce::Component*) &row->aim,
                                    (juce::Component*) &row->pad, (juce::Component*) &row->remove })
            content.addAndMakeVisible (c);
    }
    addPosition.setVisible (info.names.size() < kMaxHeadPositions);

    // the aiming panel: a button per head
    aimHeadButtons.clear();
    const auto heads = movingHeads();
    if (aimingAt.isNotEmpty() && (heads.empty() || ! info.names.contains (aimingAt)))
        aimingAt.clear();
    if (std::find (heads.begin(), heads.end(), aimHead) == heads.end()) aimHead = heads.empty() ? -1 : heads.front();
    for (int fi : heads)
    {
        const auto name = processor.readShow ([fi] (const Show& sh) { return sh.fixtures[(size_t) fi].name; });
        auto* b = aimHeadButtons.add (new juce::TextButton (name));
        b->setClickingTogglesState (false);
        b->setToggleState (fi == aimHead, juce::dontSendNotification);
        b->setTitle ("Move " + name);
        b->setTooltip ("The head the Tilt and Pan buttons move.");
        b->onClick = [safe = juce::Component::SafePointer<CalibratePage> (this), fi]
        {
            juce::MessageManager::callAsync ([safe, fi] { if (safe != nullptr) safe->pickAimHead (fi); });
        };
        content.addAndMakeVisible (b);
    }
    const bool on = aimingAt.isNotEmpty();
    for (juce::Component* c : { (juce::Component*) &aimTitle, (juce::Component*) &aimText, (juce::Component*) &aimReadout,
                                (juce::Component*) &aimTiltLbl, (juce::Component*) &aimPanLbl, (juce::Component*) &aimDone })
        c->setVisible (on);
    for (auto* b : aimHeadButtons) b->setVisible (on);
    for (auto* b : aimTiltNudges) b->setVisible (on);
    for (auto* b : aimPanNudges) b->setVisible (on);
    if (on)
    {
        aimTitle.setText ("Aiming: " + aimingAt, juce::dontSendNotification);
        aimText.setText ("Every head points at " + aimingAt + " (where it was aimed, or a first guess), lit white. Pick a head, "
                         "then Tilt and Pan until its beam lands on the spot. Each step is kept.", juce::dontSendNotification);
        const auto readout = processor.readShow ([this] (const Show& sh)
        {
            if (! juce::isPositiveAndBelow (aimHead, (int) sh.fixtures.size())) return juce::String();
            const auto& f = sh.fixtures[(size_t) aimHead];
            const auto aim = sh.aimFor (aimHead, aimingAt);
            return f.name + ": pan " + juce::String (aim.pan) + ", tilt " + juce::String (aim.tilt)
                 + (f.aims.count (aimingAt) > 0 ? juce::String() : juce::String (" (a first guess)"));
        });
        aimReadout.setText (readout, juce::dontSendNotification);
    }
    resized();
}

void CalibratePage::startAiming (const juce::String& position)
{
    if (position.isNotEmpty() && alignStep > 0) setStep (0);
    aimingAt = position;
    if (position.isEmpty())
    {
        processor.stopTest();
        testToggle.setToggleState (false, juce::dontSendNotification);
    }
    rebuildPositionRows();
    if (aimingAt.isNotEmpty()) aimTest();
}

void CalibratePage::pickAimHead (int fixture)
{
    aimHead = fixture;
    for (int i = 0; i < aimHeadButtons.size(); ++i)
        aimHeadButtons[i]->setToggleState (movingHeads()[(size_t) i] == fixture, juce::dontSendNotification);
    rebuildPositionRows();
    aimTest();
}

void CalibratePage::aimTest()
{
    if (aimingAt.isEmpty()) return;
    const auto heads = movingHeads();
    std::map<int, Fixture::Aim> aims;
    processor.readShow ([&] (const Show& sh) { for (int fi : heads) aims[fi] = sh.aimFor (fi, aimingAt); return 0; });
    processor.setTest (heads, TestMode::White);
    processor.setTestAims (std::move (aims));
}

void CalibratePage::nudgeAim (bool pan, int amount)
{
    if (aimingAt.isEmpty() || aimHead < 0) return;
    const auto position = aimingAt;
    const int fi = aimHead;
    processor.editShow ([&] (Show& sh)
    {
        auto aim = sh.aimFor (fi, position);
        (pan ? aim.pan : aim.tilt) += amount;
        sh.setAim (fi, position, aim);   // kept at once; the looks that aim there follow
    });
    rebuildPositionRows();
    aimTest();
}

void CalibratePage::makePositionPad (const juce::String& position)
{
    int pad = -1;
    processor.editShow ([&] (Show& sh) { pad = sh.addPositionPad (position); });
    posHint.setText (pad < 0 ? juce::String ("The pads (or My looks) are full: make room for a pad first.")
                             : "Pad " + juce::String (pad + 1) + " (\"Heads: " + position + "\") points the heads at " + position
                               + ". It's on the Show tab with the other pads.",
                     juce::dontSendNotification);
}

void CalibratePage::removePosition (const juce::String& position)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Remove the head position \"" + position + "\"?")
                                      .withMessage ("The heads' aims for it go. Looks and pads that use it point where a first guess "
                                                    "puts them.")
                                      .withButton ("Remove", 1).withButton ("Cancel", 0),
                                  [this, position, safe = juce::Component::SafePointer<CalibratePage> (this)] (int result)
    {
        if (safe == nullptr || result != 1) return;
        if (aimingAt == position) startAiming ({});
        processor.editShow ([&] (Show& sh) { sh.removeHeadPosition (position); });
        rebuildPositionRows();
    });
}

} // namespace sl::ui
