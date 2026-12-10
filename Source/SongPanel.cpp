#include "SongPanel.h"
#include "HostText.h"
#include "PartFades.h"

#include <optional>

namespace sl::ui
{

static juce::String lookName (const Show& s, int preset)
{
    if (! juce::isPositiveAndBelow (preset, (int) s.presets.size())) return "?";
    auto& p = s.presets[(size_t) preset];
    return p.name.isNotEmpty() ? p.name : "Look " + presetLabel (preset);
}

//==============================================================================
PartList::PartList (HedronProcessor& p) : processor (p) {}

int PartList::preferredHeight() const
{
    const int n = processor.readShow ([this] (const Show& s)
    {
        const int song = processor.getCurrentSong();
        return juce::isPositiveAndBelow (song, (int) s.songs.size()) ? (int) s.songs[(size_t) song].parts.size() : 0;
    });
    return (n + 1) * rowHeight + 8;   // one spare row as a drop zone
}

int PartList::rowAt (int y) const { return y / rowHeight; }

int PartList::insertIndexAt (int y) const
{
    const int n = processor.readShow ([this] (const Show& s)
    {
        const int song = processor.getCurrentSong();
        return juce::isPositiveAndBelow (song, (int) s.songs.size()) ? (int) s.songs[(size_t) song].parts.size() : 0;
    });
    return juce::jlimit (0, n, (y + rowHeight / 2) / rowHeight);
}

void PartList::paint (juce::Graphics& g)
{
    const int song = processor.getCurrentSong();
    const int current = processor.getCurrentPart();
    const int active = processor.getEngine().getActivePreset();

    processor.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (song, (int) s.songs.size()))
        {
            g.setColour (colours::dim);
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText ("Add a song with + Song.", getLocalBounds().reduced (10), juce::Justification::centredTop, 3);
            return 0;
        }

        auto& parts = s.songs[(size_t) song].parts;
        if (parts.empty())
        {
            g.setColour (colours::dim);
            g.setFont (juce::FontOptions (13.0f));
            g.drawFittedText ("No parts yet.\nOpen the Library and drag looks in here.", getLocalBounds().reduced (10).withHeight (60),
                              juce::Justification::centred, 3);
        }

        for (int i = 0; i < (int) parts.size(); ++i)
        {
            auto r = juce::Rectangle<int> (0, i * rowHeight, getWidth(), rowHeight).reduced (2, 2);
            const bool isCurrent = i == current && parts[(size_t) i].preset == active;

            if (isCurrent)
            {
                g.setColour (colours::hot.withAlpha (0.25f));
                g.fillRect (r.toFloat().expanded (3.0f));
            }
            g.setColour (isCurrent ? colours::hot : colours::panelHi);
            g.fillRoundedRectangle (r.toFloat(), 4.0f);

            const auto textCol = isCurrent ? juce::Colours::black : colours::text;
            const auto dimCol  = isCurrent ? juce::Colours::black.withAlpha (0.6f) : colours::dim;

            auto inner = r.reduced (8, 0);
            g.setColour (dimCol);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            // the part that's on: a marker in the margin too, not only the orange
            if (isCurrent) drawCurrentMarker (g, r.withWidth (8).toFloat().withSizeKeepingCentre (6.0f, 10.0f).translated (1.0f, 0.0f), textCol);
            g.setColour (dimCol);
            g.drawText (juce::String (i + 1), inner.removeFromLeft (22), juce::Justification::centredLeft);

            const auto& part = parts[(size_t) i];
            const auto look = lookName (s, part.preset);
            g.setColour (dimCol);
            g.setFont (juce::FontOptions (11.0f));
            const auto lookText = look + "  " + presetLabel (part.preset);
            const int lookW = juce::jmin (inner.getWidth() / 2, juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (11.0f)), lookText) + 6);
            g.drawText (lookText, inner.removeFromRight (lookW), juce::Justification::centredRight, true);

            g.setColour (textCol);
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            g.drawText (part.label.isNotEmpty() ? part.label : look, inner, juce::Justification::centredLeft, true);
        }

        if (insertIndex >= 0)
        {
            g.setColour (colours::accent);
            g.fillRect (4, juce::jmax (0, insertIndex * rowHeight - 2), getWidth() - 8, 3);
        }
        return 0;
    });
}

void PartList::mouseDown (const juce::MouseEvent& e)
{
    dragStarted = false;
    pressedRow = rowAt (e.y);
    const int song = processor.getCurrentSong();
    const bool exists = processor.readShow ([&] (const Show& s) { return s.presetForPart (song, pressedRow) >= 0; });
    if (! exists) { pressedRow = -1; return; }
    processor.goToPart (song, pressedRow);
    if (! processor.isHostPlaying()) processor.stageSeekToCurrentPart();   // REAPER's cursor follows (never a jump mid-song)
    repaint();
}

void PartList::mouseDrag (const juce::MouseEvent& e)
{
    if (pressedRow < 0 || dragStarted || e.getDistanceFromDragStart() < 6) return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
    {
        dragStarted = true;
        auto rowArea = juce::Rectangle<int> (0, pressedRow * rowHeight, getWidth(), rowHeight);
        juce::ScaledImage image (createComponentSnapshot (rowArea));
        const juce::Point<int> offset (-e.getMouseDownX(), -(e.getMouseDownY() - rowArea.getY()));
        container->startDragging ("part:" + juce::String (pressedRow), this, image, false, &offset);
    }
}

bool PartList::isInterestedInDragSource (const SourceDetails& d)
{
    const auto desc = d.description.toString();
    const int song = processor.getCurrentSong();
    const bool haveSong = processor.readShow ([song] (const Show& s) { return juce::isPositiveAndBelow (song, (int) s.songs.size()); });
    return haveSong && (desc.startsWith ("preset:") || desc.startsWith ("part:"));
}

void PartList::itemDragMove (const SourceDetails& d)
{
    const int idx = insertIndexAt (d.localPosition.y);
    if (idx != insertIndex) { insertIndex = idx; repaint(); }
}

void PartList::itemDragExit (const SourceDetails&)
{
    insertIndex = -1;
    repaint();
}

void PartList::itemDropped (const SourceDetails& d)
{
    const auto desc = d.description.toString();
    const int at = insertIndexAt (d.localPosition.y);
    const int song = processor.getCurrentSong();
    insertIndex = -1;

    int newCurrent = -1;
    processor.editShow ([&] (Show& s)
    {
        if (! juce::isPositiveAndBelow (song, (int) s.songs.size())) return;
        auto& parts = s.songs[(size_t) song].parts;

        if (desc.startsWith ("preset:"))
        {
            const int preset = juce::jlimit (0, kAllPresets - 1, desc.fromFirstOccurrenceOf (":", false, false).getIntValue());
            SongPart part;
            part.preset = preset;
            part.label = s.presets[(size_t) preset].name;   // starts as the look's name; rename it to Verse, Chorus...
            parts.insert (parts.begin() + juce::jmin (at, (int) parts.size()), part);
            newCurrent = juce::jmin (at, (int) parts.size() - 1);
        }
        else if (desc.startsWith ("part:"))
        {
            const int from = desc.fromFirstOccurrenceOf (":", false, false).getIntValue();
            if (! juce::isPositiveAndBelow (from, (int) parts.size())) return;
            auto moving = parts[(size_t) from];
            parts.erase (parts.begin() + from);
            const int to = juce::jlimit (0, (int) parts.size(), at > from ? at - 1 : at);
            parts.insert (parts.begin() + to, moving);
            newCurrent = to;
        }
    });

    if (newCurrent >= 0)
        processor.goToPart (song, newCurrent);
    repaint();
}

//==============================================================================
GettingStarted::GettingStarted (HedronProcessor& p) : processor (p)
{
    setTitle ("Getting started");   // (what a screen reader says, and what the click-through scripts find it by)
    update();
}

bool GettingStarted::hidden() { return uiSettings().getBoolValue ("hideGettingStarted", false); }

bool GettingStarted::update()
{
    const bool reaper = processor.getReaper().isConnected();
    const int hits = processor.timelineHits.load();
    std::vector<Step> now;
    processor.readShow ([&] (const Show& s)
    {
        const bool anyParts = std::any_of (s.songs.begin(), s.songs.end(), [] (const Song& so) { return ! so.parts.empty(); });
        // (the app: the Patch page is the Lights tab's first section; 2 = tabPatch, 7 = the app's Lights tab, see PluginEditor.h)
        now.push_back ({ "Your lights", juce::String (runningAsApp() ? "Lights tab, Patch" : "Patch tab")
                                            + ": add your lights and their DMX addresses. The example rig is fine for trying it out.",
                         ! s.fixtures.empty(), 2 });
        now.push_back ({ "A song",
                         runningAsApp() ? "On the Set tab, + Song: pick the song's audio files. Hedron asks what each one is, the song's name and its tempo. (Click here to do it now.)"
                         : reaper ? "Put the song's audio on a track in REAPER and select it, then press + Song: Hedron makes its region "
                                  "(a song is a REAPER region, with a 2-bar count-in) and names it after the file. Set REAPER's tempo to the song's."
                                : "Press + Song.",
                         ! s.songs.empty(), -1, true });
        now.push_back ({ "Its parts", "Timeline tab: double-click the parts lane and type the part's words (\"Intro 2\", \"Chorus 4 blue\"). "
                                      "Or press Mark and play the song, pressing 1-5 where parts start.",
                         anyParts, 1 });
        now.push_back ({ "Flashes", "Timeline tab: the D tool, click a pad's row where a hit goes. Or Song > Flashes from the drums, "
                                    "or Rec and play the pads.",
                         hits > 0, 1 });
        now.push_back ({ "Real lights (when you have them)",
                         juce::String (runningAsApp() ? "Lights tab, Out at the top" : "OUT at the top") + ": how Hedron reaches the lights. Until then the stage view shows the show.",
                         s.output.mode != OutputMode::Off, runningAsApp() ? 7 : -1 });
        return 0;
    });
    bool changed = now.size() != steps.size();
    for (size_t i = 0; ! changed && i < now.size(); ++i) changed = now[i].done != steps[i].done || now[i].how != steps[i].how;
    if (changed) { steps = std::move (now); layout(); repaint(); }
    return changed;
}

void GettingStarted::layout()
{
    rows.clear();
    int y = 34;
    const int w = std::max (120, getWidth() - 12);
    for (const auto& st : steps)
    {
        const int lines = std::max (1, juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (11.5f)), st.how)
                                                                 / (float) std::max (60, w - 34))));
        const int h = 22 + lines * 14 + 8;
        rows.push_back ({ 6, y, w, h });
        y += h + 4;
    }
    hideArea = { 6, y + 2, w, 20 };
}

int GettingStarted::preferredHeight (int width) const
{
    auto* self = const_cast<GettingStarted*> (this);
    const int old = getWidth();
    self->setSize (width, getHeight());
    self->layout();
    const int h = hideArea.getBottom() + 8;
    if (old != width) self->setSize (old, getHeight());
    return h;
}

void GettingStarted::paint (juce::Graphics& g)
{
    if ((int) rows.size() != (int) steps.size()) layout();
    g.setColour (colours::bright);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("Getting started", 8, 6, getWidth() - 16, 20, juce::Justification::centredLeft);
    const int done = (int) std::count_if (steps.begin(), steps.end(), [] (const Step& s) { return s.done; });
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (11.5f));
    g.drawText (juce::String (done) + " of " + juce::String ((int) steps.size()) + " done", 8, 6, getWidth() - 16, 20, juce::Justification::centredRight);

    for (size_t i = 0; i < steps.size() && i < rows.size(); ++i)
    {
        const auto& st = steps[i];
        auto r = rows[i];
        const bool clickable = st.tab >= 0 || st.addSong;
        g.setColour ((hover == (int) i && clickable ? colours::panelHi.brighter (0.15f) : colours::panelHi).withAlpha (st.done ? 0.5f : 1.0f));
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        auto box = juce::Rectangle<float> ((float) r.getX() + 8, (float) r.getY() + 6, 14, 14);
        g.setColour (st.done ? colours::ok : colours::outline);
        if (st.done)
        {
            g.fillRoundedRectangle (box, 3.0f);
            juce::Path tick;
            tick.startNewSubPath (box.getX() + 3, box.getCentreY());
            tick.lineTo (box.getX() + 6, box.getBottom() - 3);
            tick.lineTo (box.getRight() - 3, box.getY() + 3);
            g.setColour (colours::ink);
            g.strokePath (tick, juce::PathStrokeType (2.0f));
        }
        else g.drawRoundedRectangle (box, 3.0f, 1.5f);

        g.setColour (st.done ? colours::dim : colours::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (juce::String ((int) i + 1) + ". " + st.title, r.getX() + 30, r.getY() + 4, r.getWidth() - 36, 18, juce::Justification::centredLeft, true);
        g.setColour (colours::dim);
        g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText (st.how, r.getX() + 30, r.getY() + 22, r.getWidth() - 36, r.getHeight() - 26, juce::Justification::topLeft, 6, 1.0f);
    }
    g.setColour (hover == -1 ? colours::text : colours::dim);
    g.setFont (juce::FontOptions (11.5f));
    g.drawText ("Hide these steps", hideArea, juce::Justification::centredRight);
}

void GettingStarted::mouseMove (const juce::MouseEvent& e)
{
    int h = -2;
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].contains (e.getPosition())) h = (int) i;
    if (hideArea.contains (e.getPosition())) h = -1;
    if (h != hover) { hover = h; repaint(); }
}

void GettingStarted::mouseUp (const juce::MouseEvent& e)
{
    if (hideArea.contains (e.getPosition()))
    {
        uiSettings().setValue ("hideGettingStarted", true);
        uiSettings().saveIfNeeded();
        if (onHide) onHide();
        return;
    }
    for (size_t i = 0; i < rows.size() && i < steps.size(); ++i)
        if (rows[i].contains (e.getPosition()))
        {
            if (steps[i].addSong && onAddSong) onAddSong();
            else if (steps[i].tab >= 0 && onGoToTab) onGoToTab (steps[i].tab);
        }
}

//==============================================================================
SongPanel::SongPanel (HedronProcessor& p) : processor (p), parts (p), gettingStarted (p)
{
    gettingStarted.onGoToTab = [this] (int tab) { if (onGoToTab) onGoToTab (tab); };
    gettingStarted.onAddSong = [this] { addSong(); };
    gettingStarted.onHide = [this] { updateSteps(); };
    styleHeading (setlistTitle, runningAsApp() ? "Songs" : "Setlist");   // (the app: one name for the list, as on the Set tab)
    styleSectionLabel (partsTitle, "Parts");
    styleSectionLabel (songNameLbl, "Song name");
    styleSectionLabel (partNameLbl, "Part name");
    styleSectionLabel (coloursLbl, "Colours");
    for (auto* l : { &setlistTitle, &partsTitle, &songNameLbl, &partNameLbl, &coloursLbl }) addAndMakeVisible (*l);
    palette.onChange = [this] (const SongPalette& p)
    {
        const int song = processor.getCurrentSong();
        if (processor.appHooks != nullptr && processor.appHooks->setSongColours) { processor.appHooks->setSongColours (song, p); return; }   // the app: Undo
        processor.editShow ([&] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size())) s.songs[(size_t) song].palette = p;
        });
    };
    addAndMakeVisible (palette);

    libraryButton.setClickingTogglesState (true);
    libraryButton.setTooltip ("Opens the look library next to the setlist. Drag looks from it into the parts list.");
    libraryButton.onClick = [this] { if (onLibraryToggled) onLibraryToggled (libraryButton.getToggleState()); };
    addAndMakeVisible (libraryButton);

    addSongButton.onClick = [this] { addSong(); };
    deleteSongButton.onClick = [this]
    {
        // the app: only a song that isn't one of the set's (left over from another set) is removed here
        if (! runningAsApp()) { deleteSong(); return; }
        const int song = processor.getCurrentSong();
        const auto name = processor.readShow ([song] (const Show& s)
        {
            return juce::isPositiveAndBelow (song, (int) s.songs.size()) ? s.songs[(size_t) song].name : juce::String();
        });
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Remove \"" + name + "\"?")
                                          .withMessage ("It isn't one of this set's songs (it came along from another set). This removes it and its parts "
                                                        "from the light show. The looks stay in the library. Undo brings it back.")
                                          .withButton ("Remove", 1).withButton ("Cancel", 0),
                                      [this, song] (int r)
        {
            if (r == 1 && processor.appHooks != nullptr && processor.appHooks->removeLeftoverSong) processor.appHooks->removeLeftoverSong (song);
            shownSongs = -1;
            refresh();
        });
    };
    upButton.onClick = [this] { moveSong (-1); };
    downButton.onClick = [this] { moveSong (+1); };
    for (auto* b : { &addSongButton, &deleteSongButton, &upButton, &downButton }) addAndMakeVisible (*b);
    styleDestructive (deleteSongButton);
    if (runningAsApp())
    {
        // the app: the songs and their order are the set's (Set tab). A second list to add, delete and move songs in
        // could only disagree with it.
        for (auto* b : { &addSongButton, &deleteSongButton, &upButton, &downButton }) b->setVisible (false);
        toSetTab.setButtonText ("The songs and their order: Set tab");
        toSetTab.setTitle ("To the Set tab");
        toSetTab.setTooltip ("Songs are added, moved, left out for tonight and taken out on the Set tab. Here: each song's parts and looks.");
        toSetTab.onClick = [this] { if (onGoToTab) onGoToTab (-1); };
        addAndMakeVisible (toSetTab);
    }

    songList.setRowHeight (28);
    songList.setTitle ("Show songs list");
    songList.setColour (juce::ListBox::outlineColourId, colours::outline);
    songList.setOutlineThickness (1);
    addAndMakeVisible (songList);

    songName.setTextToShowWhenEmpty ("Song name", colours::dim);
    songName.onTextChange = [this]
    {
        const int song = processor.getCurrentSong();
        auto t = songName.getText();
        int region = -1;
        processor.editShow ([&] (Show& s)
        {
            if (! juce::isPositiveAndBelow (song, (int) s.songs.size())) return;
            s.songs[(size_t) song].name = t;
            region = s.songs[(size_t) song].region;
            if (region >= 0 && t.trim().isNotEmpty()) s.songs[(size_t) song].regionName = t;
        });
        // the song is a REAPER region: it gets the name too
        auto& reaper = processor.getReaper();
        std::vector<TimelineMarker> markers;
        if (region >= 0 && t.trim().isNotEmpty() && reaper.readMarkers (markers))
            for (const auto& m : markers)
                if (m.region && m.number == region && m.name != t) reaper.renameRegion (region, m.time, m.end, t);
        songList.repaint();
    };
    addAndMakeVisible (songName);

    partViewport.setViewedComponent (&parts, false);
    addChildComponent (gettingStarted);
    partViewport.setScrollBarsShown (true, false);
    addAndMakeVisible (partViewport);

    partName.setTextToShowWhenEmpty ("Intro, Verse, Chorus...", colours::dim);
    partName.onTextChange = [this]
    {
        const int song = processor.getCurrentSong(), part = processor.getCurrentPart();
        auto t = partName.getText();
        processor.editShow ([&] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
                s.songs[(size_t) song].parts[(size_t) part].label = t;
        });
        parts.repaint();
    };
    addAndMakeVisible (partName);

    removePartButton.onClick = [this] { removePart(); };
    styleDestructive (removePartButton);
    addAndMakeVisible (removePartButton);

    styleSectionLabel (fadeInLbl, "Fade in");
    styleSectionLabel (fadeOutLbl, "Fade out");
    styleSectionLabel (rampLbl, "Ramp");
    for (int i = 0; i < (int) partFadeInChoices().size(); ++i) fadeInBox.addItem (partFadeInChoices()[(size_t) i].name, i + 1);
    for (int i = 0; i < (int) partFadeOutChoices().size(); ++i) fadeOutBox.addItem (partFadeOutChoices()[(size_t) i].second, i + 1);
    for (int i = 0; i < (int) partRampChoices().size(); ++i) rampBox.addItem (partRampChoices()[(size_t) i].name, i + 1);
    fadeInBox.setTitle ("Part fade in");
    fadeOutBox.setTitle ("Part fade out");
    rampBox.setTitle ("Part ramp");
    fadeInBox.setTooltip ("How this part comes in: the look's own fade, a cut, or a fade of its own (in beats and bars, "
                          "following the tempo). The same look can fade in softly in the intro and cut in the chorus.");
    fadeOutBox.setTooltip ("The lights fade to black over this long before the next part starts (when the song plays "
                           "with its parts in the timeline).");
    rampBox.setTooltip ("A build-up: the part's brightness goes from the first number to the second over the part.");
    fadeInBox.onChange = [this]
    {
        const int i = fadeInBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (i, (int) partFadeInChoices().size()))
            editPartFades ([i] (SongPart& p) { setPartFadeIn (p, partFadeInChoices()[(size_t) i]); });
    };
    fadeOutBox.onChange = [this]
    {
        const int i = fadeOutBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (i, (int) partFadeOutChoices().size()))
            editPartFades ([i] (SongPart& p) { p.fadeOutBeats = partFadeOutChoices()[(size_t) i].first; p.fadeByHand = true; });
    };
    rampBox.onChange = [this]
    {
        const int i = rampBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (i, (int) partRampChoices().size()))
            editPartFades ([i] (SongPart& p)
            {
                p.rampFrom = partRampChoices()[(size_t) i].from;
                p.rampTo = partRampChoices()[(size_t) i].to;
                p.fadeByHand = true;
            });
    };
    for (auto* c : { &fadeInLbl, &fadeOutLbl, &rampLbl }) addAndMakeVisible (*c);
    for (auto* c : { &fadeInBox, &fadeOutBox, &rampBox }) addAndMakeVisible (*c);

    prevButton.setButtonText ("<< PREV");
    nextButton.setButtonText ("NEXT >>");
    prevButton.onClick = [this] { processor.stepPart (-1); if (! processor.isHostPlaying()) processor.stageSeekToCurrentPart(); };
    nextButton.onClick = [this] { processor.stepPart (+1); if (! processor.isHostPlaying()) processor.stageSeekToCurrentPart(); };
    nextButton.setColour (juce::TextButton::buttonColourId, colours::hot);
    nextButton.setColour (juce::TextButton::textColourOffId, colours::ink);
    for (auto* b : { &prevButton, &nextButton }) addAndMakeVisible (*b);

    hint.setText (runningAsApp() ? "Click a part to go there. Drag parts to reorder. From a controller: note C-1 = part 1; next / previous part are foot switch commands (Set > Foot switch...)."
                                 : "Click a part to go there. Drag parts to reorder. MIDI: note C-1 = part 1, program change = song, CC 20/21 = next/prev.",
                  juce::dontSendNotification);
    hint.setFont (juce::FontOptions (11.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);

    refresh();
}

void SongPanel::paint (juce::Graphics& g) { paintPanel (g, getLocalBounds()); }

void SongPanel::resized()
{
    auto r = getLocalBounds().reduced (10);

    auto top = r.removeFromTop (24);
    libraryButton.setBounds (top.removeFromRight (78));
    setlistTitle.setBounds (top);
    r.removeFromTop (4);

    auto songButtons = r.removeFromTop (26);
    if (runningAsApp())
    {
        // a song left over from another set can be removed here: Remove beside the way to the Set tab
        auto row = songButtons;
        if (deleteSongButton.isVisible()) deleteSongButton.setBounds (row.removeFromRight (90).reduced (2, 0));
        toSetTab.setBounds (row.reduced (2, 0));
    }
    else
    {
        // Delete on its own at the left, apart from + Song and the arrows
        const int bw = (songButtons.getWidth() - 12) / 4;
        deleteSongButton.setBounds (songButtons.removeFromLeft (bw).reduced (2, 0));
        songButtons.removeFromLeft (12);
        addSongButton.setBounds (songButtons.removeFromLeft (bw).reduced (2, 0));
        upButton.setBounds (songButtons.removeFromLeft (bw).reduced (2, 0));
        downButton.setBounds (songButtons.reduced (2, 0));
    }
    r.removeFromTop (6);

    songList.setBounds (r.removeFromTop (juce::jlimit (110, 220, r.getHeight() / 4)));
    r.removeFromTop (6);
    songNameLbl.setBounds (r.removeFromTop (16));
    songName.setBounds (r.removeFromTop (26));
    r.removeFromTop (6);
    coloursLbl.setBounds (r.removeFromTop (16));
    palette.setBounds (r.removeFromTop (28));
    r.removeFromTop (12);

    auto bottom = r.removeFromBottom (44 + 8 + 40);
    hint.setBounds (bottom.removeFromBottom (40));
    bottom.removeFromBottom (8);
    auto nav = bottom;
    prevButton.setBounds (nav.removeFromLeft (nav.getWidth() / 3).reduced (2, 0));
    nextButton.setBounds (nav.reduced (2, 0));

    r.removeFromBottom (8);
    {
        // the part's fades: three choices side by side
        auto fades = r.removeFromBottom (16 + 26);
        auto labels = fades.removeFromTop (16);
        const int w3 = fades.getWidth() / 3;
        fadeInLbl.setBounds (labels.removeFromLeft (w3));
        fadeOutLbl.setBounds (labels.removeFromLeft (w3));
        rampLbl.setBounds (labels);
        fadeInBox.setBounds (fades.removeFromLeft (w3).reduced (0, 0).withTrimmedRight (4));
        fadeOutBox.setBounds (fades.removeFromLeft (w3).withTrimmedRight (4));
        rampBox.setBounds (fades);
        r.removeFromBottom (6);
    }
    auto partEdit = r.removeFromBottom (16 + 26 + 4);
    partNameLbl.setBounds (partEdit.removeFromTop (16));
    auto pe = partEdit.removeFromTop (26);
    removePartButton.setBounds (pe.removeFromRight (100));
    pe.removeFromRight (6);
    partName.setBounds (pe);
    r.removeFromBottom (6);

    partsTitle.setBounds (r.removeFromTop (18));
    partViewport.setBounds (r);
    const int innerW = r.getWidth() - partViewport.getScrollBarThickness() - 2;
    if (showingSteps) gettingStarted.setSize (innerW, juce::jmax (r.getHeight(), gettingStarted.preferredHeight (innerW)));
    else parts.setSize (innerW, juce::jmax (r.getHeight(), parts.preferredHeight()));
}

void SongPanel::refresh()
{
    const int song = processor.getCurrentSong(), part = processor.getCurrentPart();
    SongPalette songColours;
    auto [numSongs, numParts, songTitle, partLabel] = processor.readShow ([song, part, &songColours] (const Show& s)
    {
        juce::String name, label;
        int n = 0;
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()))
        {
            auto& so = s.songs[(size_t) song];
            name = so.name;
            n = (int) so.parts.size();
            if (juce::isPositiveAndBelow (part, n)) label = so.parts[(size_t) part].label;
            songColours = so.palette;
        }
        return std::tuple ((int) s.songs.size(), n, name, label);
    });
    if (! palette.box.isPopupActive()) palette.setPalette (songColours);

    const bool songsChanged = numSongs != shownSongs;
    if (songsChanged)
    {
        shownSongs = numSongs;
        songList.updateContent();
    }
    if (song != shownSong || songsChanged)
        songList.selectRow (juce::isPositiveAndBelow (song, numSongs) ? song : -1, true, true);
    if (numParts != shownParts)
        songList.repaint();   // part counts in the setlist

    if (song != shownSong || part != shownPart || numParts != shownParts)
    {
        if (! songName.hasKeyboardFocus (true)) songName.setText (songTitle, false);
        if (! partName.hasKeyboardFocus (true)) partName.setText (partLabel, false);
        partsTitle.setText ((songTitle.isNotEmpty() ? "PARTS OF " + songTitle.toUpperCase() : juce::String ("PARTS")), juce::dontSendNotification);
        shownSong = song; shownPart = part; shownParts = numParts;
        resized();
    }

    const bool haveSong = juce::isPositiveAndBelow (song, numSongs);
    songName.setEnabled (haveSong);
    palette.setEnabled (haveSong);
    deleteSongButton.setEnabled (haveSong);
    if (runningAsApp())
    {
        // the app: Remove only for a song that isn't one of the set's (left over from another set)
        bool leftover = false;
        if (haveSong)
        {
            const int region = processor.readShow ([song] (const Show& s) { return s.songs[(size_t) song].region; });
            std::vector<TimelineMarker> markers;
            processor.getReaper().readMarkers (markers);
            leftover = std::none_of (markers.begin(), markers.end(), [region] (const TimelineMarker& m) { return m.region && m.number == region; });
        }
        if (leftover != deleteSongButton.isVisible())
        {
            deleteSongButton.setButtonText ("Remove");
            deleteSongButton.setTitle ("Remove leftover song");
            deleteSongButton.setTooltip ("This song isn't one of the set's songs (it came along from another set): remove it and its parts from the light show.");
            deleteSongButton.setVisible (leftover);
            resized();
        }
    }
    upButton.setEnabled (haveSong && song > 0);
    downButton.setEnabled (haveSong && song < numSongs - 1);
    partName.setEnabled (juce::isPositiveAndBelow (part, numParts));
    removePartButton.setEnabled (juce::isPositiveAndBelow (part, numParts));
    showPartFades();
    prevButton.setEnabled (numParts > 0);
    nextButton.setEnabled (numParts > 0);

    updateSteps();
    parts.repaint();
}

void SongPanel::updateSteps()
{
    // the steps go where the parts are while the song has none (and you haven't hidden them)
    const int song = processor.getCurrentSong();
    const bool noParts = processor.readShow ([song] (const Show& s)
    {
        return ! juce::isPositiveAndBelow (song, (int) s.songs.size()) || s.songs[(size_t) song].parts.empty();
    });
    const bool show = noParts && ! GettingStarted::hidden();
    const bool changed = gettingStarted.update();
    if (show != showingSteps)
    {
        showingSteps = show;
        partViewport.setViewedComponent (show ? static_cast<juce::Component*> (&gettingStarted) : &parts, false);
        resized();
    }
    else if (changed && show) resized();
}

//==============================================================================
int SongPanel::getNumRows()
{
    return processor.readShow ([] (const Show& s) { return (int) s.songs.size(); });
}

void SongPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (selected)
    {
        g.setColour (colours::accent.withAlpha (0.25f));
        g.fillRect (0, 0, w, h);
    }
    processor.readShow ([&] (const Show& s)
    {
        if (! juce::isPositiveAndBelow (row, (int) s.songs.size())) return 0;
        auto& song = s.songs[(size_t) row];
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (colours::dim);
        g.drawText (juce::String (row + 1), 6, 0, 22, h, juce::Justification::centredLeft);
        const int n = (int) song.parts.size();
        g.drawText (juce::String (n) + (n == 1 ? " part" : " parts"), w - 70, 0, 64, h, juce::Justification::centredRight);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (song.name, 28, 0, w - 100, h, juce::Justification::centredLeft, true);
        return 0;
    });
}

void SongPanel::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    if (row != processor.getCurrentSong())
        processor.goToSong (row);
}

void SongPanel::addSong()
{
    if (runningAsApp() && appAddSong()) { appAddSong()(); return; }
    // in REAPER: the song from its audio (the selected audio item, or the one under the cursor) as a region
    auto& reaper = processor.getReaper();
    if (reaper.isConnected())
    {
        const auto audio = reaper.songAudio (reaper.transport().editCursor);
        if (audio.found)
        {
            auto name = songNameFromFile (audio.takeName.isNotEmpty() ? audio.takeName : audio.file);
            if (name.isEmpty()) name = "Song";
            std::vector<TimelineMarker> before;
            reaper.readMarkers (before);
            // a region that already runs over this audio (with or without a count-in): pick its song
            const auto there = std::find_if (before.begin(), before.end(), [&] (const TimelineMarker& m)
                                             { return m.region && std::abs (m.end - audio.end) < 0.05 && m.time <= audio.start + 0.05; });
            if (there != before.end())
            {
                const int number = there->number;
                int index = -1;
                processor.editShow ([&] (Show& s)
                {
                    followRegions (s.songs, before);
                    for (int i = 0; i < (int) s.songs.size(); ++i) if (s.songs[(size_t) i].region == number) index = i;
                });
                if (index >= 0) processor.goToSong (index);
                shownSongs = -1;
                refresh();
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "The song is there already",
                                                        "That audio has its song (region) already: it's picked in the setlist.");
                return;
            }

            // its name and the count-in (bars before the audio, 2 unless you changed it), then the region
            auto* w = new juce::AlertWindow ("New song", "A REAPER region over the song's audio (a song is a region), and the song in the setlist.",
                                             juce::MessageBoxIconType::NoIcon, this);
            w->addTextEditor ("name", name, "Name");
            const juce::StringArray counts { "No count-in", "1 bar", "2 bars", "4 bars" };
            const int barsFor[] = { 0, 1, 2, 4 };
            w->addComboBox ("countIn", counts, "Count-in before the audio");
            const int saved = uiSettings().getIntValue ("countInBars", 2);
            int pick = 2;
            for (int i = 0; i < 4; ++i) if (barsFor[i] == saved) pick = i;
            if (auto* box = w->getComboBoxComponent ("countIn")) box->setSelectedItemIndex (pick, juce::dontSendNotification);
            w->addButton ("Make the song", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            juce::Component::SafePointer<SongPanel> safe (this);
            w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, audio, name] (int result)
            {
                if (safe == nullptr || result != 1) return;
                const int barsFor2[] = { 0, 1, 2, 4 };
                const int choice = w->getComboBoxComponent ("countIn") != nullptr ? w->getComboBoxComponent ("countIn")->getSelectedItemIndex() : 2;
                const int bars = barsFor2[juce::jlimit (0, 3, choice)];
                uiSettings().setValue ("countInBars", bars);
                uiSettings().saveIfNeeded();
                auto songName = w->getTextEditorContents ("name").trim();
                if (songName.isEmpty()) songName = name;

                auto& rb = safe->processor.getReaper();
                TimelineData data;
                rb.read (data);
                int counted = 0;
                const double start = bars > 0 ? barsBefore (data.grid, audio.start, bars, &counted) : audio.start;
                rb.addRegion (start, audio.end, songName);
                std::vector<TimelineMarker> after;
                rb.readMarkers (after);
                int index = -1;
                safe->processor.editShow ([&] (Show& s)
                {
                    followRegions (s.songs, after);
                    for (int i = 0; i < (int) s.songs.size(); ++i)
                        for (const auto& m : after)
                            if (m.region && m.number == s.songs[(size_t) i].region && std::abs (m.time - start) < 0.05) index = i;
                });
                if (index >= 0) safe->processor.goToSong (index);
                safe->shownSongs = -1;
                safe->refresh();
                if (counted < bars)
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Not enough room for the count-in",
                        "The audio starts too close to the beginning of the project for " + juce::String (bars) + " bars before it"
                        + (counted > 0 ? " (the region starts " + juce::String (counted) + (counted == 1 ? " bar" : " bars") + " before it)." : ".")
                        + "\n\nFor the full count-in: move the audio later in REAPER (on a bar line) and drag the region's start back, "
                          "or delete the song and press + Song again.");
            }), true);
            return;
        }
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                         .withIconType (juce::MessageBoxIconType::InfoIcon)
                                         .withTitle ("No audio found")
                                         .withMessage ("Put the song's audio on a track in REAPER and select it (or put REAPER's cursor in it), "
                                                       "then press + Song again: Hedron makes the song's region from it.\n\n"
                                                       "Or make a region in REAPER yourself: it shows up here as a song.")
                                         .withButton ("Add an empty song anyway", 1)
                                         .withButton ("Cancel", 0),
                                      [safe = juce::Component::SafePointer<SongPanel> (this)] (int r)
        {
            if (safe == nullptr || r != 1) return;
            int index = 0;
            safe->processor.editShow ([&] (Show& s)
            {
                Song song;
                song.name = "Song " + juce::String ((int) s.songs.size() + 1);
                s.songs.push_back (song);
                index = (int) s.songs.size() - 1;
            });
            safe->processor.goToSong (index);
            safe->refresh();
        });
        return;
    }

    int index = 0;
    processor.editShow ([&] (Show& s)
    {
        Song song;
        song.name = "Song " + juce::String ((int) s.songs.size() + 1);
        s.songs.push_back (song);
        index = (int) s.songs.size() - 1;
    });
    processor.goToSong (index);
    refresh();
    songName.grabKeyboardFocus();
    songName.selectAll();
}

void SongPanel::deleteSong()
{
    const int song = processor.getCurrentSong();
    const auto name = processor.readShow ([song] (const Show& s)
    {
        return juce::isPositiveAndBelow (song, (int) s.songs.size()) ? s.songs[(size_t) song].name : juce::String();
    });
    const int region = processor.readShow ([song] (const Show& s)
    {
        return juce::isPositiveAndBelow (song, (int) s.songs.size()) ? s.songs[(size_t) song].region : -1;
    });
    const bool linked = region >= 0 && processor.getReaper().isConnected();
    if (name.isEmpty() && song < 0) return;

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                     .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle ("Delete \"" + name + "\"?")
                                     .withMessage (linked ? "This removes the song and its parts from the setlist, and its region in REAPER "
                                                            "(the audio and the MIDI stay). The looks stay in the library."
                                                          : "This removes the song and its parts from the setlist. The looks stay in the library.")
                                     .withButton ("Delete", 1)
                                     .withButton ("Cancel", 0),
                                  [this, song, linked, region] (int result)
    {
        if (result != 1) return;
        if (linked) processor.getReaper().removeRegion (region);   // else the setlist would bring it back
        int remaining = 0;
        processor.editShow ([&] (Show& s)
        {
            if (juce::isPositiveAndBelow (song, (int) s.songs.size()))
                s.songs.erase (s.songs.begin() + song);
            remaining = (int) s.songs.size();
        });
        processor.setSongPointer (juce::jlimit (0, juce::jmax (0, remaining - 1), song), -1);
        shownSongs = -1;
        refresh();
    });
}

void SongPanel::moveSong (int delta)
{
    const int song = processor.getCurrentSong();
    int to = song;
    processor.editShow ([&] (Show& s)
    {
        const int target = song + delta;
        if (! juce::isPositiveAndBelow (song, (int) s.songs.size()) || ! juce::isPositiveAndBelow (target, (int) s.songs.size())) return;
        std::swap (s.songs[(size_t) song], s.songs[(size_t) target]);
        to = target;
    });
    processor.setSongPointer (to, processor.getCurrentPart());
    songList.repaint();
    refresh();
}

void SongPanel::removePart()
{
    const int song = processor.getCurrentSong(), part = processor.getCurrentPart();
    int remaining = 0;
    processor.editShow ([&] (Show& s)
    {
        if (! juce::isPositiveAndBelow (song, (int) s.songs.size())) return;
        auto& ps = s.songs[(size_t) song].parts;
        if (juce::isPositiveAndBelow (part, (int) ps.size())) ps.erase (ps.begin() + part);
        remaining = (int) ps.size();
    });
    processor.setSongPointer (song, remaining > 0 ? juce::jmin (part, remaining - 1) : -1);
    if (remaining > 0) processor.goToPart (song, juce::jmin (part, remaining - 1));
    refresh();
}

//==============================================================================
void SongPanel::showPartFades()
{
    const int song = processor.getCurrentSong(), part = processor.getCurrentPart();
    std::optional<SongPart> cur;
    Preset look;
    processor.readShow ([&] (const Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
        {
            cur = s.songs[(size_t) song].parts[(size_t) part];
            if (juce::isPositiveAndBelow (cur->preset, (int) s.presets.size())) look = s.presets[(size_t) cur->preset];
        }
        return 0;
    });
    for (auto* c : { &fadeInBox, &fadeOutBox, &rampBox }) c->setEnabled (cur.has_value());
    if (! cur.has_value())
    {
        for (auto* c : { &fadeInBox, &fadeOutBox, &rampBox }) c->setSelectedId (0, juce::dontSendNotification);
        return;
    }
    // "Look's own" says what the look's fade is
    fadeInBox.changeItemText (1, "Look's own (" + (look.fadeBeats <= 0.0f && look.fadeMs <= 0.0f ? juce::String ("cut") : fadeDescription (look.fadeMs, look.fadeBeats)) + ")");
    auto show = [] (juce::ComboBox& box, int choice, const juce::String& text)
    {
        if (choice >= 0) box.setSelectedId (choice + 1, juce::dontSendNotification);
        else box.setText (text, juce::dontSendNotification);   // dragged to another length on the Timeline
    };
    show (fadeInBox, partFadeInChoice (*cur), partFadeDescription (*cur));
    show (fadeOutBox, partFadeOutChoice (*cur), fadeDescription (0.0f, cur->fadeOutBeats));
    show (rampBox, partRampChoice (*cur), partRampDescription (*cur));
}

void SongPanel::editPartFades (std::function<void (SongPart&)> change)
{
    const int song = processor.getCurrentSong(), part = processor.getCurrentPart();
    processor.editShow ([&] (Show& s)
    {
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()) && juce::isPositiveAndBelow (part, (int) s.songs[(size_t) song].parts.size()))
            change (s.songs[(size_t) song].parts[(size_t) part]);
    });
    showPartFades();
}

} // namespace sl::ui
