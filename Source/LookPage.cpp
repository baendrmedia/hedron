#include "LookPage.h"
#include "HostText.h"

namespace sl::ui
{

namespace
{
    /** A colour picker that writes straight into the show while you drag. */
    class ColourPickerPopup : public juce::Component, private juce::ChangeListener
    {
    public:
        ColourPickerPopup (HedronProcessor& p, juce::Colour VisualSettings::* m) : processor (p), member (m)
        {
            selector.setCurrentColour (processor.readShow ([m] (const Show& s) { return s.visual.*m; }));
            selector.addChangeListener (this);
            addAndMakeVisible (selector);
            setSize (280, 300);
        }
        void resized() override { selector.setBounds (getLocalBounds()); }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            auto c = selector.getCurrentColour();
            processor.editShow ([&] (Show& s) { s.visual.*member = c; });
        }

        HedronProcessor& processor;
        juce::Colour VisualSettings::* member;
        juce::ColourSelector selector { juce::ColourSelector::showColourAtTop | juce::ColourSelector::showSliders | juce::ColourSelector::showColourspace };
    };
}

//==============================================================================
SelectedLightPanel::SelectedLightPanel (HedronProcessor& p, UiState& s) : processor (p), state (s)
{
    styleHeading (title, "Selected light");
    styleSectionLabel (angleLbl, "Beam angle");
    styleSectionLabel (widthLbl, "Beam width");
    styleSectionLabel (sizeLbl, "Size");
    styleSectionLabel (rotLbl, "Rotation");
    for (auto* l : { &title, &angleLbl, &widthLbl, &sizeLbl, &rotLbl }) addAndMakeVisible (*l);

    nameLabel.setFont (fonts::mono (13.0f));
    addAndMakeVisible (nameLabel);

    const auto degree = juce::String::fromUTF8 ("\xc2\xb0");
    for (auto* sl : { &angle, &width, &size, &rotation })
    {
        sl->setSliderStyle (juce::Slider::LinearBar);
        addAndMakeVisible (*sl);
    }
    angle.setRange (-180, 180, 1);
    angle.setTextValueSuffix (degree);
    width.setRange (0.2, 3.0, 0.05);
    width.setTextValueSuffix (juce::String::fromUTF8 (" \xc3\x97"));
    size.setRange (0.3, 3.0, 0.05);
    rotation.setRange (-90, 90, 1);
    rotation.setTextValueSuffix (degree);

    angle.onValueChange = [this]
    {
        const float v = (float) angle.getValue();
        const bool mir = mirror.getToggleState();
        applyToSelection ([v, mir] (Fixture& f) { f.aim = (mir && f.x > 0.5f) ? -v : v; f.aimedAt = false; });
    };
    width.onValueChange    = [this] { const float v = (float) width.getValue();    applyToSelection ([v] (Fixture& f) { f.beamWidth = v; }); };
    size.onValueChange     = [this] { const float v = (float) size.getValue();     applyToSelection ([v] (Fixture& f) { f.size = v; }); };
    rotation.onValueChange = [this] { const float v = (float) rotation.getValue(); applyToSelection ([v] (Fixture& f) { f.rotation = v; }); };
    face.onClick  = [this]
    {
        const bool v = face.getToggleState();
        applyToSelection ([v] (Fixture& f) { f.faceAudience = v; f.aimedAt = false; if (v) f.faceBand = false; });
        if (v) faceBand.setToggleState (false, juce::dontSendNotification);
    };
    faceBand.setTooltip ("In front of the stage, pointing back at the band (a front wash): drawn from behind, lighting the band. "
                         "The angle turns it left or right.");
    faceBand.onClick = [this]
    {
        const bool v = faceBand.getToggleState();
        applyToSelection ([v] (Fixture& f) { f.faceBand = v; f.aimedAt = false; if (v) f.faceAudience = false; });
        if (v) face.setToggleState (false, juce::dontSendNotification);
    };
    stand.onClick = [this] { const bool v = stand.getToggleState(); applyToSelection ([v] (Fixture& f) { f.onStand = v; }); };
    behind.onClick = [this]
    {
        const bool v = behind.getToggleState();
        applyToSelection ([v] (Fixture& f) { f.behindDrums = v; });
        processor.editShow ([] (Show&) {}, true);   // behind the drums makes an Auto light a back light: the factory looks follow
    };
    downButton.onClick = [this] { angle.setValue (0.0); };
    upButton.onClick   = [this] { angle.setValue (180.0); };

    mirror.setToggleState (true, juce::dontSendNotification);
    mirror.setTooltip ("With several lights selected, lights right of centre get the opposite angle, so pairs point inward (or outward) together.");
    for (juce::Component* c : { (juce::Component*) &mirror, (juce::Component*) &face, (juce::Component*) &faceBand, (juce::Component*) &stand, (juce::Component*) &behind,
                                (juce::Component*) &downButton, (juce::Component*) &upButton })
        addAndMakeVisible (c);

    hint.setText ("Click a light in the stage view, shift-click to add more. Changes show right away.", juce::dontSendNotification);
    hint.setFont (fonts::mono (11.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);

    state.addChangeListener (this);
    refresh();
}

SelectedLightPanel::~SelectedLightPanel() { state.removeChangeListener (this); }

template <typename Fn>
void SelectedLightPanel::applyToSelection (Fn&& fn)
{
    if (loading) return;
    const auto sel = state.selection;
    processor.editShow ([&] (Show& s)
    {
        for (int i : sel)
            if (juce::isPositiveAndBelow (i, (int) s.fixtures.size()))
                fn (s.fixtures[(size_t) i]);
    });
}

void SelectedLightPanel::refresh()
{
    const juce::ScopedValueSetter<bool> sv (loading, true);
    const auto sel = state.selection;
    const bool any = ! sel.empty();

    for (juce::Component* c : { (juce::Component*) &angle, (juce::Component*) &width, (juce::Component*) &size,
                                (juce::Component*) &rotation, (juce::Component*) &face, (juce::Component*) &faceBand, (juce::Component*) &stand, (juce::Component*) &behind,
                                (juce::Component*) &downButton, (juce::Component*) &upButton })
        c->setEnabled (any);
    mirror.setEnabled (sel.size() > 1);

    if (! any)
    {
        nameLabel.setText ("Nothing selected", juce::dontSendNotification);
        nameLabel.setColour (juce::Label::textColourId, colours::dim);
        return;
    }

    processor.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (sel.front(), (int) s.fixtures.size())) return 0;
        const auto& f = s.fixtures[(size_t) sel.front()];
        nameLabel.setText (sel.size() == 1 ? f.name : f.name + " + " + juce::String ((int) sel.size() - 1) + " more", juce::dontSendNotification);
        nameLabel.setColour (juce::Label::textColourId, colours::text);
        const bool mir = mirror.getToggleState() && sel.size() > 1 && f.x > 0.5f;
        if (! angle.isMouseButtonDown())    angle.setValue (mir ? -f.aim : f.aim, juce::dontSendNotification);
        if (! width.isMouseButtonDown())    width.setValue (f.beamWidth, juce::dontSendNotification);
        if (! size.isMouseButtonDown())     size.setValue (f.size, juce::dontSendNotification);
        if (! rotation.isMouseButtonDown()) rotation.setValue (f.rotation, juce::dontSendNotification);
        face.setToggleState (f.faceAudience, juce::dontSendNotification);
        faceBand.setToggleState (f.faceBand, juce::dontSendNotification);
        stand.setToggleState (f.onStand, juce::dontSendNotification);
        behind.setToggleState (f.behindDrums, juce::dontSendNotification);
        return 0;
    });
}

void SelectedLightPanel::paint (juce::Graphics& g) { paintPanel (g, getLocalBounds()); }

void SelectedLightPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    title.setBounds (r.removeFromTop (18));
    nameLabel.setBounds (r.removeFromTop (22));
    r.removeFromTop (6);

    angleLbl.setBounds (r.removeFromTop (16));
    angle.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);
    auto quick = r.removeFromTop (24);
    downButton.setBounds (quick.removeFromLeft (quick.getWidth() / 2).reduced (2, 0));
    upButton.setBounds (quick.reduced (2, 0));
    mirror.setBounds (r.removeFromTop (24));
    r.removeFromTop (6);

    for (auto [l, s] : { std::pair (&widthLbl, &width), std::pair (&sizeLbl, &size), std::pair (&rotLbl, &rotation) })
    {
        l->setBounds (r.removeFromTop (16));
        s->setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
    }
    face.setBounds (r.removeFromTop (24));
    faceBand.setBounds (r.removeFromTop (24));
    stand.setBounds (r.removeFromTop (24));
    behind.setBounds (r.removeFromTop (24));
    r.removeFromTop (8);
    hint.setBounds (r.removeFromTop (48));
}

//==============================================================================
LookPage::LookPage (HedronProcessor& p, UiState& s) : processor (p), state (s), visualizer (p, s), lightPanel (p, s)
{
    addAndMakeVisible (visualizer);
    addAndMakeVisible (lightPanel);

    styleHeading (title, runningAsApp() ? "Layout" : "Visualizer look");   // (the app: the Lights tab's Layout section)
    styleHeading (layoutTitle, "Arrange");
    for (auto* l : { &title, &layoutTitle }) addAndMakeVisible (*l);

    bgButton.onClick    = [this] { pickColour (&VisualSettings::background, bgButton); };
    floorButton.onClick = [this] { pickColour (&VisualSettings::floor, floorButton); };
    trussButton.onClick = [this] { pickColour (&VisualSettings::truss, trussButton); };
    for (auto* b : { &bgButton, &floorButton, &trussButton }) addAndMakeVisible (*b);

    struct S { juce::Label* l; juce::Slider* s; const char* name; double lo, hi; float VisualSettings::* m; };
    const S sliders[] = {
        { &glowLbl, &glow, "Glow", 0.0, 1.5, &VisualSettings::glow },
        { &beamLenLbl, &beamLen, "Beam length", 0.1, 1.2, &VisualSettings::beamLength },
        { &beamWidthLbl, &beamWidth, "Beam width", 0.05, 1.2, &VisualSettings::beamWidth },
        { &sizeLbl, &size, "Fixture size", 0.4, 2.5, &VisualSettings::fixtureSize },
        { &hazeLbl, &haze, "Haze", 0.0, 1.0, &VisualSettings::hazeBoost },
        { &drumXLbl, &drumX, "Drum kit position", 0.0, 1.0, &VisualSettings::drumX },
        { &drumSizeLbl, &drumSize, "Drum kit size", 0.3, 2.5, &VisualSettings::drumSize },
        { &bannerXLbl, &bannerX, "Banner position", 0.0, 1.0, &VisualSettings::bannerX },
        { &bannerYLbl, &bannerY, "Banner height (m)", 0.0, 5.0, &VisualSettings::bannerHeight },
        { &bannerSizeLbl, &bannerSize, "Banner size", 0.3, 2.5, &VisualSettings::bannerSize },
    };
    for (auto& d : sliders)
    {
        styleSectionLabel (*d.l, d.name);
        addAndMakeVisible (*d.l);
        d.s->setSliderStyle (juce::Slider::LinearBar);
        d.s->setRange (d.lo, d.hi, 0.01);
        d.s->onValueChange = [this, sl = d.s, m = d.m] { processor.editShow ([&] (Show& sh) { sh.visual.*m = (float) sl->getValue(); }); };
        addAndMakeVisible (*d.s);
    }

    struct T { juce::ToggleButton* b; bool VisualSettings::* m; };
    const T toggles[] = {
        { &labels, &VisualSettings::showLabels }, { &address, &VisualSettings::showAddress },
        { &beams, &VisualSettings::showBeams }, { &truss, &VisualSettings::showTruss }, { &editLayout, &VisualSettings::editLayout },
        { &drums, &VisualSettings::showDrums }, { &crt, &VisualSettings::crtOverlay }, { &leftHanded, &VisualSettings::drumLeftHanded },
        { &bannerToggle, &VisualSettings::showBanner },
    };
    for (auto& t : toggles)
    {
        t.b->onClick = [this, b = t.b, m = t.m] { processor.editShow ([&] (Show& sh) { sh.visual.*m = b->getToggleState(); }); };
        addAndMakeVisible (*t.b);
    }

    bannerToggle.setTooltip ("The 3D stage: a black banner with the kick logo on the back wall; where it hangs and how big it is: the banner sliders below.");
    leftHanded.setTooltip ("A right-handed drummer's hi-hat and snare are on the right as the audience sees them; this turns the kit round.");
    logoButton.setTooltip ("Puts your band's logo on the kick drum's front head (a PNG or JPG; a transparent PNG looks best). "
                           "It's saved in the show.");
    logoButton.onClick = [this] { chooseLogo(); };
    addAndMakeVisible (logoButton);

    terminalTheme.setTooltip ("App theme: the amber CRT terminal look (scanlines and glow, off in Stage mode).");
    plainTheme.setTooltip ("App theme: the same amber on dark grey, crisp and flat, no CRT effects: for daylight, outdoor gigs "
                           "and anyone who'd rather not have scanlines.");
    for (auto [b, t] : { std::pair (&terminalTheme, Theme::Terminal), std::pair (&plainTheme, Theme::Plain) })
    {
        b->setToggleState (themeRef() == t, juce::dontSendNotification);
        b->onClick = [this, t = t] { if (! themeClicks.popup && themeRef() != t && onThemeChanged) onThemeChanged (t); };
        addAndMakeVisible (*b);
    }

    crt.setVisible (! isPlain());          // the CRT effect is a Terminal thing
    terminalTheme.addMouseListener (&themeClicks, false);
    themeClicks.onPopup = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, "Old CRT on everything", true, crtEverywhereRef());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&terminalTheme), [this] (int r)
        {
            if (r != 1) return;
            saveCrtEverywhere (! crtEverywhereRef());
            if (auto* top = getTopLevelComponent()) top->repaint();
        });
    };

    lineButton.onClick     = [this] { arrange (0); };
    arcButton.onClick      = [this] { arrange (1); };
    twoRowsButton.onClick  = [this] { arrange (2); };
    floorRowButton.onClick = [this] { arrange (3); };
    for (auto* b : { &lineButton, &arcButton, &twoRowsButton, &floorRowButton }) addAndMakeVisible (*b);

    hint.setText (juce::String ("Select fixtures in the stage view, then arrange them, or turn on Edit layout and drag them. ")
                  + (runningAsApp() ? "Beam angle per fixture is in the Patch section too." : "Beam angle per fixture is on the Patch tab."), juce::dontSendNotification);
    hint.setFont (fonts::mono (11.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);

    // the panel on the right scrolls when the page is lower than it (the app's Lights tab): Arrange stays reachable
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &title, &plainTheme, &terminalTheme, &bgButton, &floorButton, &trussButton, &glowLbl, &glow, &beamLenLbl, &beamLen,
             &beamWidthLbl, &beamWidth, &sizeLbl, &size, &hazeLbl, &haze, &labels, &address, &beams, &truss, &editLayout, &crt,
             &drums, &logoButton, &leftHanded, &bannerToggle, &drumXLbl, &drumX, &drumSizeLbl, &drumSize,
             &bannerXLbl, &bannerX, &bannerYLbl, &bannerY, &bannerSizeLbl, &bannerSize, &layoutTitle,
             &lineButton, &arcButton, &twoRowsButton, &floorRowButton, &hint })
        sideContent.addChildComponent (*c);   // (keeps whether it's shown: the CRT and glow switches are per theme)
    sideView.setViewedComponent (&sideContent, false);
    sideView.setScrollBarsShown (true, false);
    addAndMakeVisible (sideView);

    // the 3D stage: how big it is
    if (stage3d::Renderer::available())
    {
        styleHeading (stageTitle, "3D stage");
        styleSectionLabel (stageWidthLbl, "Stage width");
        stageWidth.setSliderStyle (juce::Slider::LinearBar);
        stageWidth.setRange (3.0, 20.0, 0.5);
        stageWidth.setTextValueSuffix (" m");
        stageWidth.setTitle ("Stage width");
        stageWidth.setTooltip ("How wide the stage in the 3D view is: the lights keep their places on it.");
        stageWidth.onValueChange = [this] { processor.editShow ([v = (float) stageWidth.getValue()] (Show& s) { s.visual.stageWidth = v; }); };
        for (auto [b, w] : { std::pair (&roomButton, 5.0), std::pair (&clubButton, 8.0), std::pair (&bigButton, 12.0) })
        {
            // (at once: told a moment later, the page's own refresh could have put the old value back by then)
            b->onClick = [this, w = w] { stageWidth.setValue (w, juce::sendNotificationSync); };
            sideContent.addAndMakeVisible (*b);
        }
        band.setTooltip ("Figures for the singer, two guitarists and the drummer, to see whom the lights hit.");
        band.onClick = [this] { processor.editShow ([on = band.getToggleState()] (Show& s) { s.visual.showBand = on; }); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &stageTitle, &stageWidthLbl, &stageWidth, &band }) sideContent.addAndMakeVisible (*c);
    }

    loadFromShow();
}

void LookPage::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (8);
    paintPanel (g, r.removeFromRight (300));
}

void LookPage::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto panel = r.removeFromRight (300).reduced (10);
    r.removeFromRight (8);
    lightPanel.setBounds (r.removeFromLeft (240));
    r.removeFromLeft (8);
    visualizer.setBounds (r);

    sideView.setBounds (panel);
    // the whole width when it all fits, else room for the scroll bar
    const int fits = layoutSide (panel.getWidth());
    if (fits > panel.getHeight()) layoutSide (panel.getWidth() - sideView.getScrollBarThickness() - 6);
}

int LookPage::layoutSide (int width)
{
    auto side = juce::Rectangle<int> (0, 0, width, 2000);
    {
        auto t = side.removeFromTop (26);
        plainTheme.setBounds (t.removeFromRight (64).reduced (1, 0));
        terminalTheme.setBounds (t.removeFromRight (80).reduced (1, 0));
        title.setBounds (t);
    }
    side.removeFromTop (2);
    auto colours = side.removeFromTop (28).reduced (0, 2);
    const int cw = colours.getWidth() / 3;
    bgButton.setBounds (colours.removeFromLeft (cw).reduced (2, 0));
    floorButton.setBounds (colours.removeFromLeft (cw).reduced (2, 0));
    trussButton.setBounds (colours.reduced (2, 0));
    side.removeFromTop (6);

    for (auto [l, s] : { std::pair (&glowLbl, &glow), std::pair (&beamLenLbl, &beamLen), std::pair (&beamWidthLbl, &beamWidth),
                         std::pair (&sizeLbl, &size), std::pair (&hazeLbl, &haze) })
    {
        l->setBounds (side.removeFromTop (16));
        s->setBounds (side.removeFromTop (24));
        side.removeFromTop (4);
    }

    {
        auto a = side.removeFromTop (24), b = side.removeFromTop (24);
        labels.setBounds (a.removeFromLeft (a.getWidth() / 2)); address.setBounds (a);
        beams.setBounds (b.removeFromLeft (b.getWidth() / 2)); truss.setBounds (b);
        editLayout.setBounds (side.removeFromTop (24));
        auto themeRow = side.removeFromTop (24);
        crt.setBounds (themeRow);
    }
    side.removeFromTop (8);
    {
        auto row = side.removeFromTop (24);
        drums.setBounds (row.removeFromLeft (row.getWidth() / 2));
        logoButton.setBounds (row.reduced (2, 1));
        auto second = side.removeFromTop (24);
        leftHanded.setBounds (second.removeFromLeft (second.getWidth() / 2));
        bannerToggle.setBounds (second);
    }
    for (auto [l, s] : { std::pair (&drumXLbl, &drumX), std::pair (&drumSizeLbl, &drumSize), std::pair (&bannerXLbl, &bannerX),
                         std::pair (&bannerYLbl, &bannerY), std::pair (&bannerSizeLbl, &bannerSize) })
    {
        l->setBounds (side.removeFromTop (16));
        s->setBounds (side.removeFromTop (24));
        side.removeFromTop (4);
    }

    side.removeFromTop (12);
    layoutTitle.setBounds (side.removeFromTop (18));
    auto b1 = side.removeFromTop (28).reduced (0, 2);
    lineButton.setBounds (b1.removeFromLeft (b1.getWidth() / 2).reduced (2, 0));
    arcButton.setBounds (b1.reduced (2, 0));
    auto b2 = side.removeFromTop (28).reduced (0, 2);
    twoRowsButton.setBounds (b2.removeFromLeft (b2.getWidth() / 2).reduced (2, 0));
    floorRowButton.setBounds (b2.reduced (2, 0));
    side.removeFromTop (8);
    hint.setBounds (side.removeFromTop (isPlain() ? 76 : 60));
    if (stage3d::Renderer::available())
    {
        side.removeFromTop (8);
        stageTitle.setBounds (side.removeFromTop (18));
        auto sizes = side.removeFromTop (28).reduced (0, 2);
        const int w = sizes.getWidth() / 3;
        roomButton.setBounds (sizes.removeFromLeft (w).reduced (2, 0));
        clubButton.setBounds (sizes.removeFromLeft (w).reduced (2, 0));
        bigButton.setBounds (sizes.reduced (2, 0));
        side.removeFromTop (4);
        stageWidthLbl.setBounds (side.removeFromTop (16));
        stageWidth.setBounds (side.removeFromTop (24));
        band.setBounds (side.removeFromTop (24));
    }
    sideContent.setSize (width, side.getY());
    return side.getY();
}

void LookPage::chooseLogo()
{
    const bool has = processor.readShow ([] (const Show& s) { return s.visual.kickLogo.isNotEmpty(); });
    auto pick = [this]
    {
        logoChooser = std::make_unique<juce::FileChooser> ("Your band's logo for the kick drum",
                                                           juce::File::getSpecialLocation (juce::File::userPicturesDirectory), "*.png;*.jpg;*.jpeg;*.gif");
        logoChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
        {
            const auto file = fc.getResult();
            if (! file.existsAsFile()) return;
            auto image = juce::ImageFileFormat::loadFrom (file);
            if (! image.isValid())
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Couldn't read that image", "Try a PNG or JPG.");
                return;
            }
            // small enough for the show file: at most 400 pixels across
            const int longest = juce::jmax (image.getWidth(), image.getHeight());
            if (longest > 400)
                image = image.rescaled (juce::jmax (1, image.getWidth() * 400 / longest), juce::jmax (1, image.getHeight() * 400 / longest),
                                        juce::Graphics::highResamplingQuality);
            juce::MemoryOutputStream png;
            juce::PNGImageFormat().writeImageToStream (image, png);
            const auto encoded = juce::Base64::toBase64 (png.getData(), png.getDataSize());
            processor.editShow ([&] (Show& s) { s.visual.kickLogo = encoded; });
            loadFromShow();
            visualizer.repaint();
        });
    };
    if (! has) { pick(); return; }
    juce::PopupMenu m;
    m.addItem (1, "Another logo...");
    m.addItem (2, "Take the logo off");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&logoButton), [this, pick] (int r)
    {
        if (r == 1) pick();
        if (r == 2) { processor.editShow ([] (Show& s) { s.visual.kickLogo = {}; }); loadFromShow(); visualizer.repaint(); }
    });
}

void LookPage::loadFromShow()
{
    auto vs = processor.readShow ([] (const Show& s) { return s.visual; });
    glow.setValue (vs.glow, juce::dontSendNotification);
    beamLen.setValue (vs.beamLength, juce::dontSendNotification);
    beamWidth.setValue (vs.beamWidth, juce::dontSendNotification);
    size.setValue (vs.fixtureSize, juce::dontSendNotification);
    haze.setValue (vs.hazeBoost, juce::dontSendNotification);
    labels.setToggleState (vs.showLabels, juce::dontSendNotification);
    address.setToggleState (vs.showAddress, juce::dontSendNotification);
    beams.setToggleState (vs.showBeams, juce::dontSendNotification);
    truss.setToggleState (vs.showTruss, juce::dontSendNotification);
    editLayout.setToggleState (vs.editLayout, juce::dontSendNotification);
    drums.setToggleState (vs.showDrums, juce::dontSendNotification);
    leftHanded.setToggleState (vs.drumLeftHanded, juce::dontSendNotification);
    logoButton.setButtonText (vs.kickLogo.isNotEmpty() ? "Kick logo: on" : "Kick logo...");
    crt.setToggleState (vs.crtOverlay, juce::dontSendNotification);
    drumX.setValue (vs.drumX, juce::dontSendNotification);
    drumSize.setValue (vs.drumSize, juce::dontSendNotification);
    bannerToggle.setToggleState (vs.showBanner, juce::dontSendNotification);
    bannerX.setValue (vs.bannerX, juce::dontSendNotification);
    bannerY.setValue (vs.bannerHeight, juce::dontSendNotification);
    bannerSize.setValue (vs.bannerSize, juce::dontSendNotification);
    stageWidth.setValue (vs.stageWidth, juce::dontSendNotification);
    band.setToggleState (vs.showBand, juce::dontSendNotification);
}

void LookPage::tick (const DmxFrame& f)
{
    visualizer.setFrame (f);
    if (! isMouseButtonDown (true))
    {
        loadFromShow();        // picks up a loaded show file
        lightPanel.refresh();  // and edits made on the Patch tab
    }
}

void LookPage::pickColour (juce::Colour VisualSettings::* member, juce::Component& anchor)
{
    juce::CallOutBox::launchAsynchronously (std::make_unique<ColourPickerPopup> (processor, member),
                                            anchor.getScreenBounds(), nullptr);
}

void LookPage::arrange (int how)
{
    auto sel = state.selection;
    if (sel.empty())
        sel = processor.readShow ([] (const Show& s) { std::vector<int> all; for (int i = 0; i < (int) s.fixtures.size(); ++i) all.push_back (i); return all; });
    if (sel.empty()) return;

    processor.editShow ([&] (Show& s)
    {
        const int n = (int) sel.size();
        for (int k = 0; k < n; ++k)
        {
            if (! juce::isPositiveAndBelow (sel[(size_t) k], (int) s.fixtures.size())) continue;
            auto& f = s.fixtures[(size_t) sel[(size_t) k]];
            const float t = n > 1 ? (float) k / (float) (n - 1) : 0.5f;

            switch (how)
            {
                case 0: f.x = 0.08f + 0.84f * t; f.y = 0.15f; break;
                case 1:
                {
                    const float a = juce::jmap (t, -1.0f, 1.0f);
                    f.x = 0.5f + 0.42f * a;
                    f.y = 0.12f + 0.12f * a * a;
                    f.aim = -a * 25.0f;
                    f.aimedAt = false;
                    break;
                }
                case 2:
                {
                    const int half = (n + 1) / 2;
                    const bool second = k >= half;
                    const int idx = second ? k - half : k;
                    const int cnt = second ? n - half : half;
                    f.x = 0.1f + 0.8f * (cnt > 1 ? (float) idx / (float) (cnt - 1) : 0.5f);
                    f.y = second ? 0.38f : 0.12f;
                    break;
                }
                case 3: f.x = 0.08f + 0.84f * t; f.y = 0.86f; f.aim = 180.0f; f.aimedAt = false; break;
                default: break;
            }
        }
    }, true);   // lights moved: sides change, the factory looks follow
}

} // namespace sl::ui
