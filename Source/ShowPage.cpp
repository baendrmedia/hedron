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
// LookPad: a look as a little picture of the rig

/** Draws a look's preview: a dark stage, every light where it stands (the stage view's places), lit ones in their
    colour with a short beam and a glow, the others as dim outlines so the rig still shows. */
static juce::Image drawLookPicture (const LookPreview& pv, int w, int h, float scale, bool glass)
{
    const int pw = juce::jmax (1, juce::roundToInt ((float) w * scale)), ph = juce::jmax (1, juce::roundToInt ((float) h * scale));
    juce::Image img (juce::Image::ARGB, pw, ph, true);
    juce::Graphics g (img);
    g.addTransform (juce::AffineTransform::scale (scale));
    const auto area = juce::Rectangle<float> ((float) w, (float) h);

    // the stage: a dark room with a floor, as the stage view
    {
        juce::Path room;
        room.addRoundedRectangle (area, glass ? 6.0f : 1.0f);
        g.reduceClipRegion (room);
        g.setColour (juce::Colour (0xff060505));
        g.fillRect (area);
        const float floorY = area.getHeight() * 0.80f;
        g.setColour (juce::Colour (glass ? 0xff14161c : 0xff160e06));
        g.fillRect (area.withTop (floorY));
    }

    const auto stage = area.reduced (area.getWidth() * 0.07f, area.getHeight() * 0.08f);
    const float dot = juce::jlimit (1.6f, 4.5f, area.getWidth() * 0.042f);
    auto place = [&] (const LookPreview::Light& l) { return juce::Point<float> (stage.getX() + l.x * stage.getWidth(), stage.getY() + l.y * stage.getHeight()); };

    // a hazer lit: a little haze over everything
    float haze = 0.0f;
    for (const auto& l : pv.lights) if (l.shape == FixtureShape::Haze) haze = juce::jmax (haze, l.level);

    // beams first (a head that sweeps: the fan it sweeps)
    for (const auto& l : pv.lights)
    {
        if (! l.beam || l.level <= 0.02f) continue;
        const auto o = place (l);
        const float len = area.getHeight() * (l.shape == FixtureShape::Wash ? 0.5f : 0.62f) * l.reach;
        const float alpha = juce::jlimit (0.0f, 1.0f, 0.06f + 0.6f * l.level) * (0.8f + 0.4f * haze);
        auto beamTo = [&] (float deg, float halfWidth)
        {
            const float rad = juce::degreesToRadians (deg);
            const juce::Point<float> dir (std::sin (rad), std::cos (rad)), n (-dir.y, dir.x);
            const auto end = o + dir * len;
            const float r0 = l.shape == FixtureShape::Bar ? dot * 2.4f : dot * 0.5f;
            juce::Path beam;
            beam.startNewSubPath (o + n * r0);
            beam.lineTo (end + n * (r0 + halfWidth));
            beam.lineTo (end - n * (r0 + halfWidth));
            beam.lineTo (o - n * r0);
            beam.closeSubPath();
            return std::pair (beam, end);
        };
        const float spread = l.angleMax - l.angleMin;
        if (spread > 12.0f)
        {
            // the range it sweeps, faint, and where it points on average
            juce::Path fan;
            const float r = len;
            fan.startNewSubPath (o);
            for (int k = 0; k <= 8; ++k)
            {
                const float rad = juce::degreesToRadians (juce::jmap ((float) k, 0.0f, 8.0f, l.angleMin, l.angleMax));
                fan.lineTo (o + juce::Point<float> (std::sin (rad), std::cos (rad)) * r);
            }
            fan.closeSubPath();
            g.setGradientFill (juce::ColourGradient (l.colour.withAlpha (alpha * 0.45f), o, l.colour.withAlpha (0.0f), o.translated (0, r), true));
            g.fillPath (fan);
        }
        auto [beam, end] = beamTo (l.angle, len * 0.16f);
        g.setGradientFill (juce::ColourGradient (l.colour.withAlpha (alpha), o, l.colour.withAlpha (0.0f), end, false));
        g.fillPath (beam);
    }

    // the lights: lit ones glow in their colour, the others are dim outlines
    for (const auto& l : pv.lights)
    {
        if (l.shape == FixtureShape::Haze) continue;
        const auto c = place (l);
        const bool lit = l.level > 0.02f;
        // how bright it is shows: a dim glow is a dim dot, a light at full glows
        const float shine = std::sqrt (juce::jlimit (0.0f, 1.0f, l.level));
        const auto body = lit ? l.colour.withMultipliedBrightness (0.15f + 0.85f * shine) : juce::Colour (0xff2c2a28);
        if (lit)
        {
            const float gr = dot * (1.8f + 2.0f * l.level);
            g.setGradientFill (juce::ColourGradient (l.colour.withAlpha (0.6f * l.level), c, l.colour.withAlpha (0.0f), c.translated (gr, 0), true));
            g.fillEllipse (juce::Rectangle<float> (gr * 2, gr * 2).withCentre (c));
        }
        juce::Path shape;
        if (l.shape == FixtureShape::Bar)
        {
            shape.addRoundedRectangle (juce::Rectangle<float> (dot * 5.0f, dot * 1.2f).withCentre ({}), dot * 0.4f);
            shape.applyTransform (juce::AffineTransform::rotation (juce::degreesToRadians (l.rotation)).translated (c));
        }
        else if (l.shape == FixtureShape::MovingHead)
            shape.addRoundedRectangle (juce::Rectangle<float> (dot * 2.0f, dot * 2.4f).withCentre (c), dot * 0.7f);
        else if (l.shape == FixtureShape::Strobe)
            shape.addRectangle (juce::Rectangle<float> (dot * 2.6f, dot * 1.4f).withCentre (c));
        else
            shape.addEllipse (juce::Rectangle<float> (dot * 2.0f, dot * 2.0f).withCentre (c));
        g.setColour (body);
        g.fillPath (shape);
        g.setColour (lit ? l.colour.withMultipliedBrightness (0.4f + 0.6f * shine).withAlpha (0.5f + 0.5f * shine) : juce::Colour (0xff6a6560));
        g.strokePath (shape, juce::PathStrokeType (lit ? 0.8f : 0.7f));
    }

    if (haze > 0.05f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.06f * haze));
        g.fillRect (area);
    }

    // a look that moves: a little wave in the corner
    if (pv.moves)
    {
        const float s = juce::jlimit (5.0f, 9.0f, area.getWidth() * 0.12f);
        const auto o = juce::Point<float> (area.getRight() - s - 2.0f, area.getY() + 3.0f + s * 0.25f);
        juce::Path wave;
        wave.startNewSubPath (o);
        for (int k = 1; k <= 12; ++k)
            wave.lineTo (o.x + s * (float) k / 12.0f, o.y + s * 0.25f * std::sin ((float) k / 12.0f * juce::MathConstants<float>::twoPi));
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.strokePath (wave, juce::PathStrokeType (1.0f));
    }
    return img;
}

void LookPad::setLook (uint64_t k, const LookPreview& pv, bool nothingHere, bool moodDimmed)
{
    if (hasLook && k == key && nothingHere == nothing && moodDimmed == offMood) return;
    preview = pv;
    key = k;
    hasLook = true;
    nothing = nothingHere;
    offMood = moodDimmed;
    repaint();
}

void LookPad::paintButton (juce::Graphics& g, bool over, bool down)
{
    const bool on = getToggleState();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (on ? buttonOnColourId : buttonColourId), over, down);

    const bool glass = isPlain();   // (the Plain theme draws the pictures as Glass did: rounded, its own dark)
    auto r = getLocalBounds().reduced (glass ? 4 : 3);
    const auto lines = juce::StringArray::fromLines (getButtonText());
    const auto name = lines[0];
    const auto note = lines[1];
    const bool empty = ! hasLook || preview.lights.empty();
    const float fade = offMood ? 0.3f : 1.0f;

    // the name under the picture: up to two lines, as big as fits
    const int textH = juce::jlimit (13, 26, r.getHeight() * 30 / 100);
    auto textArea = r.removeFromBottom (textH).toFloat();
    auto col = findColour (on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId).withMultipliedAlpha (fade);
    if (nothing && ! on) col = colours::dim.withMultipliedAlpha (fade);
    {
        float size = 14.0f;
        auto fontAt = [] (float sz) { return fonts::display (sz); };   // (the body font at these sizes, in both themes)
        auto linesAt = [&] (float sz)
        {
            int n = 0;
            juce::StringArray words;
            words.addTokens (name, " ", "");
            for (auto& w : words) if (juce::GlyphArrangement::getStringWidth (fontAt (sz), w) > textArea.getWidth()) return 99;
            n = juce::jmax (1, (int) std::ceil (juce::GlyphArrangement::getStringWidth (fontAt (sz), name) / juce::jmax (1.0f, textArea.getWidth() - 2.0f)));
            return n;
        };
        while (size > 8.5f && (float) linesAt (size) * fontAt (size).getHeight() * 1.05f > textArea.getHeight()) size -= 0.5f;
        g.setFont (fontAt (size));
        drawGlowText (g, name, textArea, juce::Justification::centred, col, 2, ! offMood, 0.8f);
    }

    // the picture
    auto pic = r.withTrimmedBottom (1);
    if (empty || pic.getWidth() < 8 || pic.getHeight() < 8)
    {
        if (note.isNotEmpty())
        {
            g.setFont (fonts::mono (10.0f));
            g.setColour (colours::dim.withMultipliedAlpha (0.8f * fade));
            g.drawText (note, pic, juce::Justification::centred, false);
        }
        return;
    }
    const float scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    if (picture.isNull() || pictureKey != key || pictureGlass != glass
        || picture.getWidth() != juce::roundToInt ((float) pic.getWidth() * scale) || picture.getHeight() != juce::roundToInt ((float) pic.getHeight() * scale))
    {
        picture = drawLookPicture (preview, pic.getWidth(), pic.getHeight(), scale, glass);
        pictureKey = key;
        pictureGlass = glass;
    }
    g.setOpacity ((nothing ? 0.35f : 1.0f) * fade);
    g.drawImage (picture, pic.toFloat());
    g.setOpacity (1.0f);

    // the note (or the factory place) in the corner, small
    if (note.isNotEmpty() && pic.getHeight() >= 48)
    {
        g.setFont (fonts::mono (9.5f));
        g.setColour (juce::Colours::white.withAlpha (0.55f * fade));
        g.drawText (note, pic.reduced (3, 1), juce::Justification::topLeft, false);
    }
    if (nothing)
    {
        g.setFont (fonts::mono (10.0f));
        g.setColour ((on ? findColour (juce::TextButton::textColourOnId) : adviceColour()).withMultipliedAlpha (fade));
        g.drawFittedText ("lights\nnothing", pic, juce::Justification::centred, 2);
    }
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
    starterLine.setText ("16 looks for a whole show, on any rig", juce::dontSendNotification);
    starterLine.setFont (fonts::mono (12.0f));
    starterLine.setColour (juce::Label::textColourId, colours::dim);
    starterLine.setJustificationType (juce::Justification::centred);
    addChildComponent (starterLine);

    // mood chips: the looks of the page that aren't like that are dimmed (they keep their places: a pad is a MIDI note)
    static const char* moodTips[] = { "All looks.", "Calm looks: dim and still, for quiet parts.", "Colour looks: one colour, calm to mid, or two colours.",
                                      "Hits: bright, or moving with the beat (pulses, chases), for a chorus.", "Looks that strobe: use them once." };
    for (int m = 0; m < 5; ++m)
    {
        auto* chip = moodButtons.add (new juce::TextButton (moodName ((LookMood) m)));
        chip->setClickingTogglesState (false);
        chip->setTooltip (moodTips[m]);
        chip->setTitle ("Mood: " + moodName ((LookMood) m));
        chip->onClick = [this, m] { state.libraryMood = m; refresh(); };
        addAndMakeVisible (chip);
    }

    for (int i = 0; i < kPadsPerBank; ++i)
    {
        auto* pad = pads.add (new LookPad());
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

    starterSet.setTooltip ("Sixteen factory looks that make a whole show on any rig, from the dark intro to the blackout. Start here.");
    factorySet.setTooltip ("The looks that come with Hedron (regenerated with the shows). Locked unless you allow editing.");
    userSet.setTooltip ("Your own looks: 128 more slots that nothing overwrites. Songs and flash pads can use them like any look.");
    for (auto* b : { &starterSet, &factorySet, &userSet })
    {
        b->setClickingTogglesState (false);
        addAndMakeVisible (b);
    }
    starterSet.onClick = [this] { showStarter(); };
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

    // a new user (nothing in My looks yet but what Hedron made itself) starts on the Starter page
    if (! state.libraryPicked)
        state.starterLibrary = processor.readShow ([] (const Show& sh)
        {
            for (int i = kNumPresets; i < kAllPresets; ++i)
            {
                const auto& pr = sh.presets[(size_t) i];
                if (! pr.isEmpty() && ! pr.autoMade && ! pr.name.endsWith ("(hits)")) return false;
            }
            return true;
        });

    refresh();
}

int PresetPanel::padIndex (int i) const
{
    if (state.starterLibrary) return starterLooks()[(size_t) i].index;
    return state.libraryBase() + state.bank * kPadsPerBank + i;
}

void PresetPanel::showSet (bool user)
{
    state.userLibrary = user;
    state.starterLibrary = false;
    state.libraryPicked = true;
    refresh();
}

void PresetPanel::showStarter()
{
    state.starterLibrary = true;
    state.libraryPicked = true;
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
    state.starterLibrary = false;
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
        const int third = sets.getWidth() / 3;
        starterSet.setBounds (sets.removeFromLeft (third).reduced (1, 0));
        factorySet.setBounds (sets.removeFromLeft (third).reduced (1, 0));
        userSet.setBounds (sets.reduced (1, 0));
    }
    r.removeFromTop (6);
    bankLabel.setVisible (false);   // the A-H row explains itself
    auto bankRow = r.removeFromTop (26);
    starterLine.setBounds (bankRow);
    const int bw = bankRow.getWidth() / kBanks;
    for (auto* b : bankButtons) b->setBounds (bankRow.removeFromLeft (bw).reduced (1));
    r.removeFromTop (4);
    {
        auto moodRow = r.removeFromTop (22);
        const int mw = moodRow.getWidth() / moodButtons.size();
        for (auto* b : moodButtons) b->setBounds (moodRow.removeFromLeft (mw).reduced (1, 0));
    }
    r.removeFromTop (6);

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
        auto rigRow = bottom.removeFromBottom (fieldsShown ? 54 : 32);   // the lock: only for looks of mine
        rigLine.setBounds (rigRow.removeFromTop (30));   // (two lines for a long reason)
        keepAsMade.setBounds (rigRow.removeFromTop (22));
        bottom.removeFromBottom (2);
    }
    // the look's name, fade and Copy/Paste/Clear: only for a look that can be changed (a locked factory look can't:
    // its pads get the room, so the pictures are big enough to read)
    for (juce::Component* c : { (juce::Component*) &copyButton, (juce::Component*) &pasteButton, (juce::Component*) &clearButton,
                                (juce::Component*) &fadeMode, (juce::Component*) &fadeSlider, (juce::Component*) &fadeLabel,
                                (juce::Component*) &nameEditor, (juce::Component*) &nameLabel })
        c->setVisible (fieldsShown);
    if (fieldsShown)
    {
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
    }
    bottom.removeFromBottom (8);

    // four across the width; as tall as the room allows (a little taller than wide at most), 36 px at the least
    const int padW = r.getWidth() / 4;
    const int padH = juce::jlimit (36, juce::jmax (36, padW * 11 / 10), bottom.getHeight() / 4);
    for (int i = 0; i < kPadsPerBank; ++i)
        pads[i]->setBounds (r.getX() + (i % 4) * padW, r.getY() + (i / 4) * padH, padW, padH);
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

    for (int b = 0; b < kBanks; ++b)
    {
        bankButtons[b]->setToggleState (b == state.bank, juce::dontSendNotification);
        bankButtons[b]->setVisible (! state.starterLibrary);
    }
    starterLine.setVisible (state.starterLibrary);
    for (int m = 0; m < moodButtons.size(); ++m) moodButtons[m]->setToggleState (m == state.libraryMood, juce::dontSendNotification);
    starterSet.setToggleState (state.starterLibrary, juce::dontSendNotification);
    factorySet.setToggleState (! state.starterLibrary && ! state.userLibrary, juce::dontSendNotification);
    userSet.setToggleState (! state.starterLibrary && state.userLibrary, juce::dontSendNotification);
    unlockFactory.setToggleState (state.factoryUnlocked, juce::dontSendNotification);

    // the active look's fields: read-only while it's a locked factory look
    const bool locked = state.isLocked (active);
    if (fieldsShown == locked) { fieldsShown = ! locked; resized(); }
    for (juce::Component* c : { (juce::Component*) &nameEditor, (juce::Component*) &fadeMode, (juce::Component*) &pasteButton, (juce::Component*) &clearButton })
        c->setEnabled (! locked);
    fadeSlider.setEnabled (! locked && fadeMode.getSelectedItemIndex() <= 0);
    toMine.setVisible (! isUserPreset (active));


    refreshPads (active);
    refreshRigLine (active);
    // the note under the library: looks that light nothing here come first (the lock shows in the hidden fields and
    // the Copy to My looks button), then the lock, then how to use the library
    lockNote.setVisible (locked && nothingOnPage == 0);
    hint.setVisible (! locked || nothingOnPage > 0);
    if (nothingOnPage > 0)
        hint.setText ("Dimmed: " + juce::String (nothingOnPage) + (nothingOnPage == 1 ? " look lights" : " looks light")
                      + " nothing on this rig. Point at one to see why.", juce::dontSendNotification);
    else
        hint.setText ("Click a look to see and edit it. Drag looks into a song's parts. Right-click a pad for more.", juce::dontSendNotification);

    if (active != shownActive)
    {
        shownActive = active;
        loadActiveIntoFields();
        const bool activeUser = isUserPreset (active);
        const int activeBank = (active % kNumPresets) / kPadsPerBank;
        const bool shown = state.starterLibrary ? starterSlot (active) >= 0 : (activeBank == state.bank && activeUser == state.userLibrary);
        if (! shown && ! isMouseOverOrDragging (true))
        {
            state.bank = activeBank;
            state.userLibrary = activeUser;
            state.starterLibrary = false;
            refresh();
        }
    }
}

void PresetPanel::refreshPads (int active)
{
    const int firstNote = processor.readShow ([] (const Show& sh) { return sh.midiIn.firstNote; });
    const int patch = processor.getPatchVersion();
    const int mood = state.libraryMood;
    nothingOnPage = 0;

    for (int i = 0; i < kPadsPerBank; ++i)
    {
        const int idx = padIndex (i);
        struct PadInfo { juce::String name, tip; bool empty = true; uint64_t key = 0; };
        // what the pad shows, and its key: the look's channels on this rig and the rig's lights (where they stand)
        auto info = processor.readShow ([idx, patch] (const Show& sh)
        {
            PadInfo in;
            const auto& pr = sh.presets[(size_t) idx];
            in.name = pr.name;
            in.empty = pr.isEmpty();
            uint64_t h = 1469598103934665603ull;
            auto mix = [&h] (const void* data, size_t n)
            {
                for (size_t k = 0; k < n; ++k) { h ^= ((const uint8_t*) data)[k]; h *= 1099511628211ull; }
            };
            mix (&idx, sizeof (idx));
            mix (&patch, sizeof (patch));
            for (const auto& f : sh.fixtures)
            {
                const float place[] = { f.x, f.y, f.aim, f.rotation, (float) f.typeIndex, (float) f.firstChannel(),
                                        f.faceAudience ? 1.0f : 0.0f, f.faceBand ? 1.0f : 0.0f };
                mix (place, sizeof (place));
                if (const auto* t = sh.typeOf (f))
                    for (int c = 0; c < t->numChannels(); ++c)
                        if (const int ch = f.firstChannel() + c; juce::isPositiveAndBelow (ch, kChannels))
                        {
                            const auto& fx = pr.fx[(size_t) ch];
                            const float fxv[] = { (float) fx.shape, (float) fx.high, fx.rate, fx.phase };
                            mix (&pr.values[(size_t) ch], 1);
                            mix (fxv, sizeof (fxv));
                        }
            }
            mix (&in.empty, sizeof (in.empty));
            in.key = h;
            return in;
        });

        auto& c = padCache[idx];
        if (c.key != info.key || ! c.valid)
        {
            processor.readShow ([&] (const Show& sh)
            {
                const auto& pr = sh.presets[(size_t) idx];
                c.preview = info.empty ? LookPreview {} : previewLook (sh, pr);
                const auto reach = info.empty ? LookReach {} : lookReach (sh, idx, c.preview);
                c.nothing = reach.nothing;
                c.note = reach.note();
                c.moods = 0;
                for (int m = 1; m < 5; ++m)
                    if (! info.empty && lookHasMood (sh, pr, (LookMood) m)) c.moods |= 1 << m;
                return 0;
            });
            c.key = info.key;
            c.valid = true;
        }

        const int note = firstNote + idx;
        const int starter = state.starterLibrary ? i : -1;
        juce::String name = starter >= 0 ? juce::String (starterLooks()[(size_t) i].name)
                                         : info.name.isNotEmpty() ? info.name : presetLabel (idx);
        juce::String text = name;
        if (starter >= 0 || (isUserPreset (idx) && info.name.isNotEmpty())) text << "\n" << presetLabel (idx);
        else if (note <= 127) text << "\n" << juce::MidiMessage::getMidiNoteName (note, true, true, 4);

        juce::String tip;
        if (starter >= 0) tip << starterLooks()[(size_t) i].use << " (" << presetLabel (idx) << " " << info.name << ")";
        else if (! info.empty) tip << presetLabel (idx) << " " << name << (note <= 127 ? ", note " + juce::MidiMessage::getMidiNoteName (note, true, true, 4) : juce::String());
        if (c.nothing) tip << (tip.isNotEmpty() ? ". " : "") << c.note << ".";

        auto* pad = pads[i];
        if (pad->getButtonText() != text) pad->setButtonText (text);
        if (pad->getTooltip() != tip) pad->setTooltip (tip);
        pad->setToggleState (idx == active, juce::dontSendNotification);
        pad->setColour (juce::TextButton::buttonColourId, info.empty ? colours::panel : colours::panelHi.brighter (0.15f));
        pad->setColour (juce::TextButton::textColourOffId, info.empty ? colours::dim : colours::text);
        const bool offMood = mood > 0 && ! info.empty && (c.moods & (1 << mood)) == 0;
        pad->setLook (c.key, c.preview, c.nothing, offMood || (mood > 0 && info.empty));
        if (c.nothing) ++nothingOnPage;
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
    auto text = info.text;
    auto tip = info.tip;
    int tone = info.tone;
    if (const auto it = padCache.find (active); it != padCache.end() && it->second.valid && it->second.nothing && ! text.contains ("dark on this rig"))
    {
        text = it->second.note;
        tip = it->second.note + ". " + tip;
        tone = 2;
    }
    if (rigLine.getText() != text) rigLine.setText (text, juce::dontSendNotification);
    rigLine.setTooltip (tip);
    rigLine.setColour (juce::Label::textColourId, tone == 1 ? colours::ok : tone == 2 ? adviceColour() : colours::dim);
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
        g.setColour (colours::divider);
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
    lockNote.setText ("Factory look (locked): Library > Copy to My looks to change it.",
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
        markTrueColour (*b);   // the CRT overlay leaves the colours as they are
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
