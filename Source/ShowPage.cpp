#include "ShowPage.h"
#include "AutoLook.h"

#include <map>

namespace sl::ui
{

//==============================================================================
// helpers

/** DMX channels (0-based) of every selected fixture that correspond to channel `ci` of the reference type. */
static std::vector<int> targetsFor (const Show& show, const std::vector<int>& sel, int refFixture, int ci)
{
    std::vector<int> out;
    if (! juce::isPositiveAndBelow (refFixture, (int) show.fixtures.size())) return out;
    auto* refType = show.typeOf (show.fixtures[(size_t) refFixture]);
    if (refType == nullptr || ! juce::isPositiveAndBelow (ci, refType->numChannels())) return out;

    const auto kind = refType->channels[(size_t) ci];
    int occurrence = 0;
    for (int i = 0; i < ci; ++i)
        if (refType->channels[(size_t) i] == kind) ++occurrence;

    for (int fi : sel)
    {
        if (! juce::isPositiveAndBelow (fi, (int) show.fixtures.size())) continue;
        auto& f = show.fixtures[(size_t) fi];
        auto* t = show.typeOf (f);
        if (t == nullptr) continue;

        const int idx = (f.typeIndex == show.fixtures[(size_t) refFixture].typeIndex) ? ci : t->indexOfKind (kind, occurrence);
        const int ch = f.firstChannel() + idx;
        if (idx >= 0 && juce::isPositiveAndBelow (ch, kChannels))
            out.push_back (ch);
    }
    return out;
}

/** Calls fn (fixture, type) for each selected fixture. */
template <typename Fn>
static void forEachSelected (Show& show, const std::vector<int>& sel, Fn&& fn)
{
    for (int fi : sel)
        if (juce::isPositiveAndBelow (fi, (int) show.fixtures.size()))
            if (auto* t = show.typeOf (show.fixtures[(size_t) fi]))
                fn (show.fixtures[(size_t) fi], *t);
}

//==============================================================================
PresetPanel::PresetPanel (HedronProcessor& p, UiState& s) : processor (p), state (s)
{
    styleHeading (title, "Library");
    styleSectionLabel (bankLabel, "Bank");
    styleSectionLabel (nameLabel, "Name");
    styleSectionLabel (fadeLabel, "Fade in");
    for (auto* l : { &title, &bankLabel, &nameLabel, &fadeLabel }) addAndMakeVisible (*l);

    for (int b = 0; b < kBanks; ++b)
    {
        auto* btn = bankButtons.add (new juce::TextButton (juce::String::charToString ((juce::juce_wchar) ('A' + b))));
        btn->setClickingTogglesState (false);
        btn->onClick = [this, b] { state.bank = b; refresh(); };   // just show the bank; don't re-follow the active look
        addAndMakeVisible (btn);
    }

    for (int i = 0; i < kPadsPerBank; ++i)
    {
        auto* pad = pads.add (new juce::TextButton());
        pad->onClick = [this, i]
        {
            const int idx = padIndex (i);
            if (juce::ModifierKeys::currentModifiers.isPopupMenu()) return;
            processor.selectLibraryPreset (idx);
        };
        pad->setTriggeredOnMouseDown (true);
        pad->addMouseListener (this, false);
        addAndMakeVisible (pad);
    }

    nameEditor.setTextToShowWhenEmpty ("Preset name", colours::dim);
    nameEditor.setTitle ("Look name");
    nameEditor.onTextChange = [this]
    {
        const int a = processor.getEngine().getActivePreset();
        auto text = nameEditor.getText();
        processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a].name = text; });
        shownActive = -2;
    };
    addAndMakeVisible (nameEditor);

    fadeSlider.setSliderStyle (juce::Slider::LinearBar);
    fadeSlider.setRange (0.0, 10000.0, 10.0);
    fadeSlider.setSkewFactorFromMidPoint (1500.0);
    fadeSlider.setTextValueSuffix (" ms");
    fadeSlider.onValueChange = [this]
    {
        const int a = processor.getEngine().getActivePreset();
        const float v = (float) fadeSlider.getValue();
        processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a].fadeMs = v; });
    };
    addAndMakeVisible (fadeSlider);

    fadeMode.addItem ("Time (ms)", 1);
    {
        int id = 2;
        for (auto& n : fadeNotes()) fadeMode.addItem (n.name, id++);
    }
    fadeMode.setTooltip ("Fade in milliseconds, or a note value that follows the tempo.");
    fadeMode.onChange = [this]
    {
        const int a = processor.getEngine().getActivePreset();
        const int i = fadeMode.getSelectedItemIndex();
        const float beats = i <= 0 ? 0.0f : fadeNotes()[(size_t) (i - 1)].beats;
        processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a].fadeBeats = beats; });
        fadeSlider.setEnabled (i <= 0);
    };
    addAndMakeVisible (fadeMode);

    copyButton.onClick = [this]
    {
        const int a = processor.getEngine().getActivePreset();
        clipboard = std::make_unique<Preset> (processor.readShow ([a] (const Show& sh) { return sh.presets[(size_t) a]; }));
    };
    pasteButton.onClick = [this]
    {
        if (clipboard == nullptr) return;
        const int a = processor.getEngine().getActivePreset();
        processor.editShow ([&] (Show& sh) { sh.presets[(size_t) a] = *clipboard; });
        shownActive = -2;
    };
    clearButton.onClick = [this]
    {
        const int a = processor.getEngine().getActivePreset();
        processor.editShow ([&] (Show& sh) { sh.clearLook (a); });
        shownActive = -2;
    };
    for (auto* b : { &copyButton, &pasteButton, &clearButton }) addAndMakeVisible (*b);

    hint.setText ("Click a look to see and edit it. Drag looks into a song's parts. Right-click a pad for more.", juce::dontSendNotification);
    hint.setFont (juce::FontOptions (11.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);

    factorySet.setTooltip ("The looks that come with Hedron (regenerated with the shows). Locked unless you allow editing.");
    userSet.setTooltip ("Your own looks: 128 more slots that nothing overwrites. Songs and flash pads can use them like any look.");
    for (auto* b : { &factorySet, &userSet })
    {
        b->setClickingTogglesState (false);
        addAndMakeVisible (b);
    }
    factorySet.onClick = [this] { showSet (false); };
    userSet.onClick = [this] { showSet (true); };
    toMine.setTooltip ("Copies this look into the first empty slot of My looks and opens it there, ready to change.");
    toMine.onClick = [this] { copyToMyLooks (processor.getEngine().getActivePreset()); };
    addAndMakeVisible (toMine);
    unlockFactory.setTooltip ("Allows changing the factory looks. Careful: regenerating the shows replaces them.");
    unlockFactory.onClick = [this] { state.setFactoryUnlocked (unlockFactory.getToggleState()); shownActive = -2; refresh(); };
    addAndMakeVisible (unlockFactory);
    rigLine.setFont (fonts::mono (12.0f));
    rigLine.setJustificationType (juce::Justification::centredLeft);
    rigLine.setMinimumHorizontalScale (0.9f);
    rigLine.setTitle ("Does the look follow the rig?");   // (what a screen reader and the scripts find it by)
    addAndMakeVisible (rigLine);
    keepAsMade.setTooltip ("This look stays exactly as you made it on this rig: Hedron never builds it again here. On another rig "
                           "Hedron plays its own version of it (or it stays dark there).");
    keepAsMade.onClick = [this]
    {
        const int a = processor.getEngine().getActivePreset();
        const bool on = keepAsMade.getToggleState();
        processor.editShow ([a, on] (Show& sh) { sh.setKeepAsMade (a, on); });
        refresh();
    };
    addChildComponent (keepAsMade);
    lockNote.setText ("Factory look: locked. Copy it to My looks to change it.", juce::dontSendNotification);
    lockNote.setFont (fonts::mono (12.0f));
    lockNote.setColour (juce::Label::textColourId, colours::hot);
    lockNote.setJustificationType (juce::Justification::topLeft);
    addChildComponent (lockNote);

    refresh();
}

void PresetPanel::showSet (bool user)
{
    state.userLibrary = user;
    refresh();
}

void PresetPanel::copyToMyLooks (int idx)
{
    int target = -1;
    processor.editShow ([&] (Show& sh)
    {
        for (int i = kNumPresets; i < kAllPresets; ++i)
            if (sh.presets[(size_t) i].isEmpty()) { target = i; break; }
        if (target < 0) return;
        sh.presets[(size_t) target] = sh.presets[(size_t) idx];
        if (sh.presets[(size_t) target].name.isEmpty()) sh.presets[(size_t) target].name = presetLabel (idx);
    });
    if (target < 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "My looks are full",
                                                "All 128 slots of My looks are used. Clear one first.");
        return;
    }
    processor.selectLibraryPreset (target);
    state.userLibrary = true;
    state.bank = (target % kNumPresets) / kPadsPerBank;
    shownActive = -2;
    refresh();
}

void PresetPanel::paint (juce::Graphics& g) { paintPanel (g, getLocalBounds()); }

void PresetPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    title.setBounds (r.removeFromTop (18));
    r.removeFromTop (4);
    {
        auto sets = r.removeFromTop (28);
        factorySet.setBounds (sets.removeFromLeft (sets.getWidth() / 2).reduced (1, 0));
        userSet.setBounds (sets.reduced (1, 0));
    }
    r.removeFromTop (6);
    bankLabel.setVisible (false);   // the A-H row explains itself
    auto bankRow = r.removeFromTop (26);
    const int bw = bankRow.getWidth() / kBanks;
    for (auto* b : bankButtons) b->setBounds (bankRow.removeFromLeft (bw).reduced (1));
    r.removeFromTop (8);

    // everything under the pads, from the bottom up; the pads get what's left (up to 72 px each)
    auto bottom = r;
    auto noteArea = bottom.removeFromBottom (34);
    hint.setBounds (noteArea);
    lockNote.setBounds (noteArea);
    {
        auto row = bottom.removeFromBottom (30);
        unlockFactory.setBounds (row.removeFromRight (juce::jmin (150, row.getWidth() / 2)));
        toMine.setBounds (row.reduced (2, 2));
    }
    {
        // whether the look follows the rig, and the lock
        auto rigRow = bottom.removeFromBottom (54);
        rigLine.setBounds (rigRow.removeFromTop (30));   // (two lines for a long reason)
        keepAsMade.setBounds (rigRow.removeFromTop (22));
        bottom.removeFromBottom (2);
    }
    auto buttons = bottom.removeFromBottom (28).reduced (0, 1);
    const int w = buttons.getWidth() / 3;
    copyButton.setBounds (buttons.removeFromLeft (w).reduced (2, 0));
    pasteButton.setBounds (buttons.removeFromLeft (w).reduced (2, 0));
    clearButton.setBounds (buttons.reduced (2, 0));
    bottom.removeFromBottom (4);
    {
        auto fadeRow = bottom.removeFromBottom (24);
        fadeMode.setBounds (fadeRow.removeFromLeft (fadeRow.getWidth() * 55 / 100));
        fadeRow.removeFromLeft (6);
        fadeSlider.setBounds (fadeRow);
    }
    fadeLabel.setBounds (bottom.removeFromBottom (16));
    bottom.removeFromBottom (4);
    nameEditor.setBounds (bottom.removeFromBottom (26));
    nameLabel.setBounds (bottom.removeFromBottom (16));
    bottom.removeFromBottom (8);

    const int padSize = juce::jmax (36, juce::jmin (r.getWidth() / 4, 72, bottom.getHeight() / 4));
    for (int i = 0; i < kPadsPerBank; ++i)
        pads[i]->setBounds (r.getX() + (i % 4) * padSize, r.getY() + (i / 4) * padSize, padSize, padSize);
}

void PresetPanel::loadActiveIntoFields()
{
    const int a = processor.getEngine().getActivePreset();
    auto [name, fade, beats] = processor.readShow ([a] (const Show& sh)
    {
        auto& p = sh.presets[(size_t) a];
        return std::tuple (p.name, p.fadeMs, p.fadeBeats);
    });
    if (! nameEditor.hasKeyboardFocus (true))
        nameEditor.setText (name, juce::dontSendNotification);
    fadeSlider.setValue (fade, juce::dontSendNotification);

    int mode = 0;
    for (size_t i = 0; i < fadeNotes().size(); ++i)
        if (beats > 0.0f && std::abs (fadeNotes()[i].beats - beats) < 1e-3f) mode = (int) i + 1;
    fadeMode.setSelectedItemIndex (mode, juce::dontSendNotification);
    fadeSlider.setEnabled (mode == 0);
}

void PresetPanel::refresh()
{
    const int active = processor.getEngine().getActivePreset();
    const int firstNote = processor.readShow ([] (const Show& sh) { return sh.midiIn.firstNote; });

    for (int b = 0; b < kBanks; ++b)
        bankButtons[b]->setToggleState (b == state.bank, juce::dontSendNotification);
    factorySet.setToggleState (! state.userLibrary, juce::dontSendNotification);
    userSet.setToggleState (state.userLibrary, juce::dontSendNotification);
    unlockFactory.setToggleState (state.factoryUnlocked, juce::dontSendNotification);

    // the active look's fields: read-only while it's a locked factory look
    const bool locked = state.isLocked (active);
    for (juce::Component* c : { (juce::Component*) &nameEditor, (juce::Component*) &fadeMode, (juce::Component*) &pasteButton, (juce::Component*) &clearButton })
        c->setEnabled (! locked);
    fadeSlider.setEnabled (! locked && fadeMode.getSelectedItemIndex() <= 0);
    toMine.setVisible (! isUserPreset (active));
    lockNote.setVisible (locked);
    hint.setVisible (! locked);
    refreshRigLine (active);

    for (int i = 0; i < kPadsPerBank; ++i)
    {
        const int idx = padIndex (i);
        auto [name, empty] = processor.readShow ([idx] (const Show& sh) { return std::pair (sh.presets[(size_t) idx].name, sh.presets[(size_t) idx].isEmpty()); });

        const int note = firstNote + idx;
        juce::String text = name.isNotEmpty() ? name : presetLabel (idx);
        if (isUserPreset (idx) && name.isNotEmpty()) text << "\n" << presetLabel (idx);
        else if (note <= 127) text << "\n" << juce::MidiMessage::getMidiNoteName (note, true, true, 4);

        auto* pad = pads[i];
        if (pad->getButtonText() != text) pad->setButtonText (text);
        pad->setToggleState (idx == active, juce::dontSendNotification);
        pad->setColour (juce::TextButton::buttonColourId, empty ? colours::panel : colours::panelHi.brighter (0.15f));
        pad->setColour (juce::TextButton::textColourOffId, empty ? colours::dim : colours::text);
    }

    if (active != shownActive)
    {
        shownActive = active;
        loadActiveIntoFields();
        const bool activeUser = isUserPreset (active);
        const int activeBank = (active % kNumPresets) / kPadsPerBank;
        if ((activeBank != state.bank || activeUser != state.userLibrary) && ! isMouseOverOrDragging (true))
        {
            state.bank = activeBank;
            state.userLibrary = activeUser;
            refresh();
        }
    }
}

void PresetPanel::refreshRigLine (int active)
{
    struct Info { juce::String text, tip; int tone = 0; bool user = false, keep = false; };   // tone: 0 dim, 1 good, 2 advice
    const auto info = processor.readShow ([active] (const Show& sh)
    {
        Info in;
        if (! juce::isPositiveAndBelow (active, (int) sh.presets.size()) || sh.presets[(size_t) active].isEmpty()) return in;
        if (! isUserPreset (active))
        {
            const bool follows = std::any_of (sh.lookSpecs.begin(), sh.lookSpecs.end(), [active] (const LookSpec& l) { return l.index == active; });
            in.text = follows ? "Factory look: follows the rig" : "Factory look: stays as it is";
            in.tip = follows ? "Hedron builds this look for the lights you have, and again when they change."
                             : "This factory look was changed by hand (Edit factory): it stays exactly as it is and no longer follows the rig.";
            return in;
        }
        in.user = true;
        const auto* h = sh.handLook (active);
        if (h == nullptr) return in;
        in.keep = h->keep;
        const bool here = h->rig == sh.rigName();
        if (! here && (h->keep || ! h->follows))
        {
            const bool dark = h->spec.ops.empty() || ! lightsSomething (sh, sh.presets[(size_t) active]);
            in.text = "Made for " + h->rig + (dark ? ": dark on this rig" : ": Hedron's own version here");
            in.tip = "This look was made on the rig \"" + h->rig + "\" and stays as made there"
                   + (h->keep ? juce::String (" (kept exactly as made).") : ": " + h->reason + ".")
                   + (dark ? juce::String (" Hedron found nothing in it for these lights, so it stays dark here.")
                           : juce::String (" Here Hedron plays its own version of it. Change it here and it's made for this rig."));
            in.tone = 2;
        }
        else if (h->keep)
        {
            in.text = "Made for this rig: kept exactly as made";
            in.tip = "Hedron never builds this look again on this rig. On another rig it plays its own version of it (or it stays dark there).";
        }
        else if (h->follows)
        {
            in.text = "Follows the rig";
            in.tip = "Hedron read what this look does (colours, levels, effects, where the heads point) and builds it for any rig: "
                     "another room's lights, a light moved or added. On this rig it stays exactly as you made it.";
            in.tone = 1;
        }
        else
        {
            in.text = "Made for this rig: " + h->reason;
            in.tip = "Hedron couldn't read this look so that it comes out the same (" + h->reason + "), so it stays exactly as you made it "
                     "for these lights. On another rig Hedron plays the closest version it could read.";
            in.tone = 2;
        }
        return in;
    });
    if (rigLine.getText() != info.text) rigLine.setText (info.text, juce::dontSendNotification);
    rigLine.setTooltip (info.tip);
    rigLine.setColour (juce::Label::textColourId, info.tone == 1 ? colours::ok : info.tone == 2 ? adviceColour() : colours::dim);
    keepAsMade.setVisible (info.user && info.text.isNotEmpty());
    keepAsMade.setToggleState (info.keep, juce::dontSendNotification);
}

void PresetPanel::mouseDrag (const juce::MouseEvent& e)
{
    // dragging a pad: carry the look over to a song's parts list
    if (e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 6) return;
    for (int i = 0; i < pads.size(); ++i)
        if (e.eventComponent == pads[i])
            if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
                if (! container->isDragAndDropActive())
                    container->startDragging ("preset:" + juce::String (padIndex (i)), pads[i]);
}

void PresetPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return;
    for (int i = 0; i < pads.size(); ++i)
        if (e.eventComponent == pads[i])
            showPadMenu (padIndex (i));
}

void PresetPanel::showPadMenu (int idx)
{
    juce::PopupMenu m;
    const bool locked = state.isLocked (idx);
    const bool lastInSet = (idx + 1) % kNumPresets == 0;
    m.addSectionHeader ("Look " + presetLabel (idx) + (locked ? " (factory, locked)" : ""));
    if (! isUserPreset (idx)) m.addItem (5, "Copy to My looks (to change it there)");
    m.addItem (1, "Copy");
    m.addItem (2, "Paste", clipboard != nullptr && ! locked);
    m.addItem (3, "Duplicate to next pad", ! lastInSet && ! state.isLocked (idx + 1));
    m.addSeparator();
    m.addItem (4, "Clear", ! locked);

    m.showMenuAsync (juce::PopupMenu::Options(), [this, idx] (int r)
    {
        if (r == 1)
            clipboard = std::make_unique<Preset> (processor.readShow ([idx] (const Show& sh) { return sh.presets[(size_t) idx]; }));
        else if (r == 2 && clipboard)
            processor.editShow ([&] (Show& sh) { sh.presets[(size_t) idx] = *clipboard; });
        else if (r == 3)
            processor.editShow ([&] (Show& sh) { sh.presets[(size_t) idx + 1] = sh.presets[(size_t) idx]; });
        else if (r == 4)
            processor.editShow ([&] (Show& sh) { sh.clearLook (idx); });
        else if (r == 5)
            copyToMyLooks (idx);
        shownActive = -2;
        refresh();
    });
}

//==============================================================================
struct ChannelPanel::Row : public juce::Component
{
    Row (ChannelPanel& o, int ci, ChannelKind k, const juce::String& labelText) : owner (o), channelIndex (ci), kind (k)
    {
        label.setText (labelText, juce::dontSendNotification);
        label.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        label.setInterceptsMouseClicks (false, false);
        label.setTooltip ("Click to select this channel, shift-click for a range, cmd/ctrl-click to add or remove one. "
                          "Changes to a selected channel go to all selected channels.");
        addAndMakeVisible (label);

        value.setSliderStyle (juce::Slider::LinearBar);
        value.setRange (0, 255, 1);
        addAndMakeVisible (value);

        fxShape.addItemList (allFxShapeNames(), 1);
        addAndMakeVisible (fxShape);

        int id = 1;
        for (auto r : fxRates()) rate.addItem (fxRateName (r), id++);
        addAndMakeVisible (rate);

        high.setSliderStyle (juce::Slider::LinearBar);
        high.setRange (0, 255, 1);
        high.setTextValueSuffix (" hi");
        addAndMakeVisible (high);

        phase.setSliderStyle (juce::Slider::LinearBar);
        phase.setRange (0.0, 1.0, 0.01);
        phase.setTextValueSuffix (" ph");
        addAndMakeVisible (phase);

        value.onValueChange  = [this] { write ([v = (uint8_t) value.getValue()] (Preset& p, int ch) { p.values[(size_t) ch] = v; }); owner.mirrorFrom (*this, Control::Value); };
        fxShape.onChange     = [this]
        {
            auto s = (FxShape) juce::jmax (0, fxShape.getSelectedItemIndex());
            write ([s] (Preset& p, int ch) { p.fx[(size_t) ch].shape = s; });
            updateEnablement();
            owner.mirrorFrom (*this, Control::Shape);
        };
        rate.onChange        = [this]
        {
            auto idx = rate.getSelectedItemIndex();
            if (! juce::isPositiveAndBelow (idx, (int) fxRates().size())) return;
            write ([r = fxRates()[(size_t) idx]] (Preset& p, int ch) { p.fx[(size_t) ch].rate = r; });
            owner.mirrorFrom (*this, Control::Rate);
        };
        high.onValueChange   = [this] { write ([v = (uint8_t) high.getValue()] (Preset& p, int ch) { p.fx[(size_t) ch].high = v; }); owner.mirrorFrom (*this, Control::High); };
        phase.onValueChange  = [this] { write ([v = (float) phase.getValue()] (Preset& p, int ch) { p.fx[(size_t) ch].phase = v; }); owner.mirrorFrom (*this, Control::Phase); };
    }

    template <typename Fn> void write (Fn&& fn)
    {
        const auto sel = owner.state.selection;
        const int a = owner.processor.getEngine().getActivePreset();
        const auto rowsHere = owner.rowsToEdit (channelIndex);
        owner.processor.editShow ([&] (Show& s)
        {
            for (int ci : rowsHere)
                for (int ch : targetsFor (s, sel, sel.empty() ? -1 : sel.front(), ci))
                    fn (s.presets[(size_t) a], ch);
        });
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // sliders and menus take their own clicks; anywhere else on the row selects the channel
        owner.clickRow (channelIndex, e.mods);
    }

    void load (const Preset& p, int ch)
    {
        const auto& fx = p.fx[(size_t) ch];
        value.setValue (p.values[(size_t) ch], juce::dontSendNotification);
        fxShape.setSelectedItemIndex ((int) fx.shape, juce::dontSendNotification);

        int best = 0;
        for (int i = 0; i < (int) fxRates().size(); ++i)
            if (std::abs (fxRates()[(size_t) i] - fx.rate) < std::abs (fxRates()[(size_t) best] - fx.rate)) best = i;
        rate.setSelectedItemIndex (best, juce::dontSendNotification);

        high.setValue (fx.high, juce::dontSendNotification);
        phase.setValue (fx.phase, juce::dontSendNotification);
        updateEnablement();
    }

    void updateEnablement()
    {
        const bool on = fxShape.getSelectedItemIndex() > 0;
        rate.setEnabled (on);
        high.setEnabled (on);
        phase.setEnabled (on);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (2);
        auto top = r.removeFromTop (22);
        label.setBounds (top.removeFromLeft (90));
        value.setBounds (top);
        r.removeFromTop (3);
        auto bottom = r.removeFromTop (22);
        const int w = bottom.getWidth() / 4;
        fxShape.setBounds (bottom.removeFromLeft (w + 10).reduced (1, 0));
        rate.setBounds (bottom.removeFromLeft (w).reduced (1, 0));
        high.setBounds (bottom.removeFromLeft (w - 5).reduced (1, 0));
        phase.setBounds (bottom.reduced (1, 0));
    }

    void paint (juce::Graphics& g) override
    {
        if (owner.isRowSelected (channelIndex))
        {
            g.setColour (colours::accent.withAlpha (0.16f));
            g.fillRect (getLocalBounds());
            g.setColour (colours::accent);
            g.fillRect (0, 0, 3, getHeight());
        }
        g.setColour (colours::outline);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }

    ChannelPanel& owner;
    int channelIndex;
    ChannelKind kind;
    juce::Label label;
    FineSlider value, high, phase;
    juce::ComboBox fxShape, rate;
};

ChannelPanel::ChannelPanel (HedronProcessor& p, UiState& s) : processor (p), state (s)
{
    lockNote.setText ("Factory look: locked. In the Library, Copy to My looks to change it (or allow editing factory looks).",
                      juce::dontSendNotification);
    lockNote.setFont (fonts::mono (12.0f));
    lockNote.setColour (juce::Label::textColourId, colours::hot);
    addChildComponent (lockNote);

    styleHeading (title, "Channels");
    addAndMakeVisible (title);
    selectionLabel.setFont (juce::FontOptions (12.0f));
    selectionLabel.setColour (juce::Label::textColourId, colours::text);
    addAndMakeVisible (selectionLabel);

    struct Sw { juce::uint32 argb; bool white; const char* tip; };
    static const Sw sw[] = {
        { 0xffff0000, false, "Red" }, { 0xffff6000, false, "Orange" }, { 0xffffd000, false, "Yellow" },
        { 0xff00ff00, false, "Green" }, { 0xff00ffff, false, "Cyan" }, { 0xff0000ff, false, "Blue" },
        { 0xff8000ff, false, "Purple" }, { 0xffff00a0, false, "Pink" }, { 0xffffffff, true, "White" },
    };
    for (auto& w : sw)
    {
        auto* b = swatches.add (new juce::TextButton());
        b->setColour (juce::TextButton::buttonColourId, juce::Colour (w.argb));
        b->setTooltip (w.tip);
        b->onClick = [this, c = juce::Colour (w.argb), white = w.white] { applyColour (c, white); };
        addAndMakeVisible (b);
    }

    fullButton.onClick    = [this] { applyIntensity (true); };
    offButton.onClick     = [this] { applyIntensity (false); };
    spreadButton.onClick  = [this] { spreadPhase(); };
    clearFxButton.onClick = [this] { clearFx(); };
    spreadButton.setTooltip ("Offsets the effect phase across the selected fixtures, in selection order: turns one effect into a chase.");
    for (auto* b : { &fullButton, &offButton, &spreadButton, &clearFxButton }) addAndMakeVisible (*b);

    channelsLabel.setText ("Select channels:", juce::dontSendNotification);
    channelsLabel.setFont (juce::FontOptions (12.0f));
    channelsLabel.setColour (juce::Label::textColourId, colours::dim);
    addAndMakeVisible (channelsLabel);
    selColours.setTooltip ("Selects the colour channels (R, G, B, W, A, UV), so one change sets them all, e.g. a white fade.");
    selColours.onClick = [this] { selectRows ([] (ChannelKind k) { return isColourKind (k); }); };
    selAll.onClick     = [this] { selectRows ([] (ChannelKind) { return true; }); };
    selNone.onClick    = [this] { selectRows ([] (ChannelKind) { return false; }); };
    for (auto* b : { &selColours, &selAll, &selNone }) addAndMakeVisible (*b);

    viewport.setViewedComponent (&rowHolder, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);
}

void ChannelPanel::paint (juce::Graphics& g) { paintPanel (g, getLocalBounds()); }

void ChannelPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    title.setBounds (r.removeFromTop (18));
    selectionLabel.setBounds (r.removeFromTop (20));
    if (lockNote.isVisible()) lockNote.setBounds (r.removeFromTop (18));
    r.removeFromTop (4);

    auto swRow = r.removeFromTop (24);
    const int sw = swRow.getWidth() / swatches.size();
    for (auto* b : swatches) b->setBounds (swRow.removeFromLeft (sw).reduced (2, 0));
    r.removeFromTop (6);

    auto btnRow = r.removeFromTop (24);
    fullButton.setBounds (btnRow.removeFromLeft (52).reduced (2, 0));
    offButton.setBounds (btnRow.removeFromLeft (52).reduced (2, 0));
    clearFxButton.setBounds (btnRow.removeFromRight (80).reduced (2, 0));
    spreadButton.setBounds (btnRow.reduced (2, 0));
    r.removeFromTop (6);

    auto selRow = r.removeFromTop (24);
    channelsLabel.setBounds (selRow.removeFromLeft (104));
    const int bw = selRow.getWidth() / 3;
    selColours.setBounds (selRow.removeFromLeft (bw).reduced (2, 0));
    selAll.setBounds (selRow.removeFromLeft (bw).reduced (2, 0));
    selNone.setBounds (selRow.reduced (2, 0));
    r.removeFromTop (8);

    viewport.setBounds (r);
    const int rowH = 54;
    const int w = r.getWidth() - viewport.getScrollBarThickness() - 2;
    rowHolder.setSize (w, rows.size() * rowH);
    for (int i = 0; i < rows.size(); ++i)
        rows[i]->setBounds (0, i * rowH, w, rowH);
}

void ChannelPanel::rebuild()
{
    rows.clear();
    const auto sel = state.selection;
    const int active = processor.getEngine().getActivePreset();

    // a locked factory look can be looked at but not changed
    const bool locked = state.isLocked (active);
    rowHolder.setEnabled (! locked);
    for (auto* b : swatches) b->setEnabled (! locked);
    for (auto* b : { &fullButton, &offButton, &spreadButton, &clearFxButton }) b->setEnabled (! locked);
    lockNote.setVisible (locked);

    processor.readShow ([&] (const Show& show)
    {
        if (sel.empty() || ! juce::isPositiveAndBelow (sel.front(), (int) show.fixtures.size()))
        {
            selectionLabel.setText ("Click fixtures in the stage view (shift-click or drag to select several).", juce::dontSendNotification);
            return 0;
        }

        auto& ref = show.fixtures[(size_t) sel.front()];
        auto* t = show.typeOf (ref);
        if (ref.typeIndex != selectedRowsType)
        {
            selectedRows.clear();   // channel selection only makes sense within one fixture type
            anchorRow = -1;
            selectedRowsType = ref.typeIndex;
        }
        juce::String text = sel.size() == 1 ? ref.name : juce::String ((int) sel.size()) + " fixtures (" + ref.name + ", ...)";
        const auto& look = show.presets[(size_t) active];
        text << "   look " << (look.name.isNotEmpty() ? look.name + " (" + presetLabel (active) + ")" : presetLabel (active));
        if (const int used = show.timesUsed (active); used > 1)
            text << ", used in " << used << " parts";
        selectionLabel.setText (text, juce::dontSendNotification);
        if (t == nullptr) return 0;

        std::map<ChannelKind, int> seen;
        for (int ci = 0; ci < t->numChannels(); ++ci)
        {
            auto k = t->channels[(size_t) ci];
            int n = ++seen[k];
            juce::String name = kindName (k);
            if (std::count (t->channels.begin(), t->channels.end(), k) > 1) name << " " << n;

            auto* row = rows.add (new Row (*this, ci, k, name));
            const int ch = ref.firstChannel() + ci;
            if (juce::isPositiveAndBelow (ch, kChannels))
                row->load (show.presets[(size_t) active], ch);
            rowHolder.addAndMakeVisible (row);
        }
        return 0;
    });

    resized();
}

void ChannelPanel::clickRow (int ci, juce::ModifierKeys mods)
{
    if (mods.isShiftDown() && anchorRow >= 0)
    {
        // range in list order; with cmd/ctrl held too, add the range to what's already selected
        if (! mods.isCommandDown()) selectedRows.clear();
        for (int i = juce::jmin (anchorRow, ci); i <= juce::jmax (anchorRow, ci); ++i)
            if (! isRowSelected (i)) selectedRows.push_back (i);
    }
    else if (mods.isCommandDown())
    {
        if (isRowSelected (ci)) selectedRows.erase (std::find (selectedRows.begin(), selectedRows.end(), ci));
        else selectedRows.push_back (ci);
        anchorRow = ci;
    }
    else
    {
        selectedRows = { ci };
        anchorRow = ci;
    }
    for (auto* r : rows) r->repaint();
}

void ChannelPanel::selectRows (std::function<bool (ChannelKind)> pick)
{
    selectedRows.clear();
    anchorRow = -1;
    for (auto* r : rows)
        if (pick (r->kind)) selectedRows.push_back (r->channelIndex);
    for (auto* r : rows) r->repaint();
}

std::vector<int> ChannelPanel::rowsToEdit (int ci) const
{
    return isRowSelected (ci) ? selectedRows : std::vector<int> { ci };
}

void ChannelPanel::mirrorFrom (const Row& src, Control which)
{
    if (! isRowSelected (src.channelIndex)) return;
    for (auto* r : rows)
    {
        if (r == &src || ! isRowSelected (r->channelIndex)) continue;
        switch (which)
        {
            case Control::Value: r->value.setValue (src.value.getValue(), juce::dontSendNotification); break;
            case Control::Shape: r->fxShape.setSelectedItemIndex (src.fxShape.getSelectedItemIndex(), juce::dontSendNotification); r->updateEnablement(); break;
            case Control::Rate:  r->rate.setSelectedItemIndex (src.rate.getSelectedItemIndex(), juce::dontSendNotification); break;
            case Control::High:  r->high.setValue (src.high.getValue(), juce::dontSendNotification); break;
            case Control::Phase: r->phase.setValue (src.phase.getValue(), juce::dontSendNotification); break;
        }
    }
}

void ChannelPanel::applyColour (juce::Colour c, bool white)
{
    const auto sel = state.selection;
    const int a = processor.getEngine().getActivePreset();
    processor.editShow ([&] (Show& s)
    {
        auto& p = s.presets[(size_t) a];
        forEachSelected (s, sel, [&] (Fixture& f, const FixtureType& t)
        {
            auto set = [&] (ChannelKind k, int v)
            {
                for (int occ = 0;; ++occ)
                {
                    const int i = t.indexOfKind (k, occ);
                    if (i < 0) break;
                    const int ch = f.firstChannel() + i;
                    if (juce::isPositiveAndBelow (ch, kChannels)) p.values[(size_t) ch] = (uint8_t) v;
                }
            };
            const bool hasW = t.indexOfKind (ChannelKind::White) >= 0;
            if (white && hasW) { set (ChannelKind::Red, 0); set (ChannelKind::Green, 0); set (ChannelKind::Blue, 0); set (ChannelKind::White, 255); }
            else
            {
                set (ChannelKind::Red, c.getRed()); set (ChannelKind::Green, c.getGreen()); set (ChannelKind::Blue, c.getBlue());
                set (ChannelKind::White, 0);
            }
            set (ChannelKind::Amber, 0);
            set (ChannelKind::UV, 0);

            // colour wheel: pick the nearest slot (wheels differ; fine-tune by hand)
            if (t.indexOfKind (ChannelKind::ColorWheel) >= 0)
            {
                // the band's heads: 0 white, 10 red, 20 orange, 30 yellow, 40 green, 50 blue, 60 pink, 70 cyan (10-wide slots)
                static const juce::uint32 slots[] = { 0xffffffff, 0xffff0000, 0xffff6000, 0xffffd000, 0xff00ff00, 0xff0000ff, 0xffff00ff, 0xff00ffff };
                int best = 0; float bestD = 1e9f;
                for (int i = 0; i < 8; ++i)
                {
                    juce::Colour sc (slots[i]);
                    float d = std::abs (sc.getFloatRed() - c.getFloatRed()) + std::abs (sc.getFloatGreen() - c.getFloatGreen()) + std::abs (sc.getFloatBlue() - c.getFloatBlue());
                    if (d < bestD) { bestD = d; best = i; }
                }
                set (ChannelKind::ColorWheel, best * 10 + 4);   // 4 into the slot, away from its edges
            }

            // make sure the colour is visible
            const int di = t.indexOfKind (ChannelKind::Dimmer);
            if (di >= 0)
            {
                const int ch = f.firstChannel() + di;
                if (juce::isPositiveAndBelow (ch, kChannels) && p.values[(size_t) ch] == 0
                     && p.fx[(size_t) ch].shape == FxShape::None)
                    p.values[(size_t) ch] = 255;
            }
        });
    });
    rebuild();
}

void ChannelPanel::applyIntensity (bool full)
{
    const auto sel = state.selection;
    const int a = processor.getEngine().getActivePreset();
    processor.editShow ([&] (Show& s)
    {
        auto& p = s.presets[(size_t) a];
        forEachSelected (s, sel, [&] (Fixture& f, const FixtureType& t)
        {
            const bool hasDimmer = t.indexOfKind (ChannelKind::Dimmer) >= 0;
            for (int i = 0; i < t.numChannels(); ++i)
            {
                const auto k = t.channels[(size_t) i];
                const int ch = f.firstChannel() + i;
                if (! juce::isPositiveAndBelow (ch, kChannels)) continue;
                if (k == ChannelKind::Dimmer)
                    p.values[(size_t) ch] = full ? 255 : 0;
                else if (! hasDimmer && isColourKind (k) && ! full)
                    p.values[(size_t) ch] = 0;
                else if (! hasDimmer && full && (k == ChannelKind::Red || k == ChannelKind::Green || k == ChannelKind::Blue || k == ChannelKind::White))
                    p.values[(size_t) ch] = 255;
            }
        });
    });
    rebuild();
}

void ChannelPanel::spreadPhase()
{
    const auto sel = state.selection;
    if (sel.size() < 2) return;
    const int a = processor.getEngine().getActivePreset();
    processor.editShow ([&] (Show& s)
    {
        auto& p = s.presets[(size_t) a];
        const float n = (float) sel.size();
        float i = 0;
        forEachSelected (s, sel, [&] (Fixture& f, const FixtureType& t)
        {
            for (int c = 0; c < t.numChannels(); ++c)
            {
                const int ch = f.firstChannel() + c;
                if (juce::isPositiveAndBelow (ch, kChannels) && p.fx[(size_t) ch].shape != FxShape::None)
                    p.fx[(size_t) ch].phase = i / n;
            }
            i += 1.0f;
        });
    });
    rebuild();
}

void ChannelPanel::clearFx()
{
    const auto sel = state.selection;
    const int a = processor.getEngine().getActivePreset();
    processor.editShow ([&] (Show& s)
    {
        auto& p = s.presets[(size_t) a];
        forEachSelected (s, sel, [&] (Fixture& f, const FixtureType& t)
        {
            for (int c = 0; c < t.numChannels(); ++c)
            {
                const int ch = f.firstChannel() + c;
                if (juce::isPositiveAndBelow (ch, kChannels)) p.fx[(size_t) ch] = ChannelFx {};
            }
        });
    });
    rebuild();
}

//==============================================================================
ShowPage::ShowPage (HedronProcessor& p, UiState& s)
    : processor (p), state (s), songs (p), presets (p, s), visualizer (p, s), flashBar (p, s), channels (p, s)
{
    addAndMakeVisible (songs);
    addAndMakeVisible (flashBar);
    addChildComponent (presets);
    songs.onGoToTab = [this] (int tab) { if (onGoToTab) onGoToTab (tab); };
    songs.onLibraryToggled = [this] (bool open)
    {
        libraryOpen = open;
        presets.setVisible (open);
        resized();
    };
    addAndMakeVisible (visualizer);
    addAndMakeVisible (channels);
    state.addChangeListener (this);
    channels.rebuild();
}

ShowPage::~ShowPage() { state.removeChangeListener (this); }

void ShowPage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    channels.rebuild();
    visualizer.repaint();
}

void ShowPage::tick (const DmxFrame& frame)
{
    visualizer.setFrame (frame);
    songs.refresh();
    flashBar.refresh();
    if (libraryOpen) presets.refresh();

    const int active = processor.getEngine().getActivePreset();
    const int patch = processor.getPatchVersion();
    if (active != lastActive || patch != lastPatch)
    {
        if (patch != lastPatch)
        {
            // drop selections that point past the end of the fixture list
            const int n = processor.readShow ([] (const Show& sh) { return (int) sh.fixtures.size(); });
            auto sel = state.selection;
            sel.erase (std::remove_if (sel.begin(), sel.end(), [n] (int i) { return i >= n; }), sel.end());
            state.setSelection (sel);
            presets.invalidate();
        }
        lastActive = active;
        lastPatch = patch;
        channels.rebuild();
    }
}

void ShowPage::resized()
{
    auto r = getLocalBounds().reduced (8);
    songs.setBounds (r.removeFromLeft (290));
    r.removeFromLeft (8);
    channels.setBounds (r.removeFromRight (libraryOpen ? 360 : 400));
    r.removeFromRight (8);

    // the flash bar runs under the library and the stage view together
    flashBar.setBounds (r.removeFromBottom (128));
    r.removeFromBottom (8);
    if (libraryOpen)
    {
        presets.setBounds (r.removeFromLeft (290));
        r.removeFromLeft (8);
    }
    visualizer.setBounds (r);
}

} // namespace sl::ui
