#include "FilePick.h"
#include "SetCollect.h"
#include "SetPage.h"
#include "AppStage.h"

namespace sl::app
{

using namespace sl::ui;

namespace
{
void setupVolume (juce::Slider& s)
{
    s.setSliderStyle (juce::Slider::LinearBar);
    s.setRange (0.0, 1.5, 0.01);
    s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    s.setDoubleClickReturnValue (true, 1.0);
    makeFader (s, 1.0);   // a volume: a fader with its 0 dB mark, not an LED meter
}

}

//==============================================================================
static constexpr int kEditPlaceId = 9000;   // the place box's last entry, "Edit..."

class SetPage::SongList : public juce::Component, public juce::TooltipClient
{
public:
    explicit SongList (SetPage& p) : page (p) { setTitle ("Songs list"); }
    static constexpr int rowHeight = 46, moveWidth = 24, emptyHeight = 76;   // emptyHeight: room for the three lines of "No songs yet"

    /** leftOut: per song, it isn't played tonight (it stays in the set, drawn dim with "not tonight"). */
    void update (std::vector<SongInfo> s, std::vector<bool> leftOut, int nowSelected, int playingSong, bool isPlaying)
    {
        const bool changed = s.size() != songs.size() || nowSelected != selected || playingSong != current || isPlaying != playing || leftOut != out
                             || ! std::equal (s.begin(), s.end(), songs.begin(), [] (const SongInfo& a, const SongInfo& b)
                                              { return a.name == b.name && std::abs (a.start - b.start) < 1.0e-9 && std::abs (a.end - b.end) < 1.0e-9; });
        if (! changed) return;
        songs = std::move (s);
        out = std::move (leftOut);
        out.resize (songs.size(), false);
        selected = nowSelected;
        current = playingSong;
        playing = isPlaying;
        setSize (getWidth(), juce::jmax (emptyHeight, (int) songs.size() * rowHeight));
        repaint();
    }

    /** The largest size at which one name fits: on one line, or (from 21 down) on two with no word wider than the space. */
    static float nameSizeFor (const juce::String& name, float areaWidth)
    {
        auto width = [] (float size, const juce::String& s) { return juce::GlyphArrangement::getStringWidth (fonts::display (size), s); };
        for (float size : { 26.0f, 24.0f, 22.0f, 21.0f, 19.0f, 17.0f, 15.0f, 14.0f, 13.0f, 12.0f, 11.0f })
        {
            if (width (size, name) <= areaWidth) return size;
            if (size > 21.0f || width (size, name) > areaWidth * 1.7f) continue;
            bool wordsFit = true;
            for (const auto& word : juce::StringArray::fromTokens (name, " ", "")) wordsFit = wordsFit && width (size, word) <= areaWidth;
            if (wordsFit) return size;
        }
        return 11.0f;
    }

    /** One size for the list (so the names look alike): the smallest of the names' sizes, but not below 17; a name that
        needs less than that (one very long word) gets its own. Never cut off; the tooltip has it too. */
    static float listNameSize (const std::vector<SongInfo>& songs, float areaWidth)
    {
        float size = 26.0f;
        for (const auto& sg : songs) size = std::min (size, std::max (17.0f, nameSizeFor (sg.name, areaWidth)));
        return size;
    }

    static void drawName (juce::Graphics& g, const juce::String& name, juce::Rectangle<float> area, juce::Colour colour, bool glow, float size)
    {
        size = std::min (size, nameSizeFor (name, area.getWidth()));
        const auto font = fonts::display (size);
        g.setFont (font);
        const bool oneLine = juce::GlyphArrangement::getStringWidth (font, name) <= area.getWidth();
        drawGlowText (g, name, area, juce::Justification::centredLeft, colour, oneLine ? 1 : 2, glow);
    }

    void paint (juce::Graphics& g) override
    {
        if (songs.empty())
        {
            g.setFont (fonts::mono (15.0f));
            g.setColour (colours::dim);
            g.drawFittedText ("No songs yet.", getLocalBounds().reduced (8, 0).withHeight (70), juce::Justification::centredLeft, 3);
            return;
        }
        // the space a name has on a row with the move arrows (the narrowest), for one size for all
        const float nameSize = listNameSize (songs, (float) (getWidth() - (rowHeight - 4) - moveWidth - 6 - 44 - 24));
        for (int i = 0; i < (int) songs.size(); ++i)
        {
            auto r = juce::Rectangle<int> (0, i * rowHeight, getWidth(), rowHeight).reduced (0, 2);
            const bool isCurrent = i == current, isSelected = i == selected, dragged = dragging && i == dragFrom, leftOut = out[(size_t) i];
            if (isSelected) fillPad (g, r.toFloat(), colours::panelHi);
            if (isSelected) outlinePad (g, r.toFloat().reduced (0.5f), colours::accent);
            if (i == dropTarget) outlinePad (g, r.toFloat().reduced (0.5f), colours::hot, 2.0f);
            if (dragged) g.setOpacity (0.45f);

            // the play button: a triangle (a square while this song plays)
            auto button = r.removeFromLeft (rowHeight - 4).reduced (5).toFloat();
            const auto buttonColour = (isCurrent && playing ? colours::running : colours::accent).withMultipliedAlpha (dragged || leftOut ? 0.45f : 1.0f);
            g.setColour (buttonColour.withAlpha (hover == i ? 0.35f : 0.16f));
            g.fillRoundedRectangle (button, 3.0f);
            g.setColour (buttonColour);
            g.drawRoundedRectangle (button, 3.0f, 1.0f);
            juce::Path icon;
            auto in = button.reduced (button.getWidth() * 0.3f);
            if (isCurrent && playing) icon.addRectangle (in);
            else icon.addTriangle (in.getX(), in.getY(), in.getX(), in.getBottom(), in.getRight(), in.getCentreY());
            g.fillPath (icon);

            // the arrows that move the song in the set: on the selected row and the one under the mouse
            if (hasArrows (i))
            {
                auto arrows = r.removeFromRight (moveWidth).toFloat();
                for (int dir = -1; dir <= 1; dir += 2)
                {
                    auto half = (dir < 0 ? arrows.removeFromTop (arrows.getHeight() * 0.5f) : arrows).reduced (6.0f, 5.0f);
                    const bool can = canMove (i, dir);
                    g.setColour ((overArrow == dir && tipRow == i && can ? colours::hot : colours::accent).withAlpha (can ? 1.0f : 0.25f));
                    juce::Path tri;
                    if (dir < 0) tri.addTriangle (half.getX(), half.getBottom(), half.getRight(), half.getBottom(), half.getCentreX(), half.getY());
                    else tri.addTriangle (half.getX(), half.getY(), half.getRight(), half.getY(), half.getCentreX(), half.getBottom());
                    g.fillPath (tri);
                }
            }
            else
                r.removeFromRight (4);

            r.removeFromLeft (6);
            g.setFont (fonts::mono (14.0f));
            g.setColour (colours::dim.withMultipliedAlpha (dragged ? 0.45f : 1.0f));
            // a song that's left out tonight: dim, and where its length would be it says so
            if (leftOut)
            {
                // (on two short lines, so the name keeps its room)
                g.setFont (fonts::mono (12.0f));
                g.drawFittedText ("not\ntonight", r.removeFromRight (52), juce::Justification::centredRight, 2, 1.0f);
                g.setFont (fonts::mono (14.0f));
            }
            else g.drawText (timeText (songs[(size_t) i].end - songs[(size_t) i].start), r.removeFromRight (44), juce::Justification::centredRight);
            {
                auto number = r.removeFromLeft (24);
                g.drawText (juce::String (i + 1), number, juce::Justification::centredLeft);
                // the song the set is in: a marker, not only the orange name
                if (isCurrent && ! leftOut)
                    drawCurrentMarker (g, number.toFloat().removeFromRight (9.0f).withSizeKeepingCentre (9.0f, 12.0f),
                                       (playing ? colours::running : colours::bright).withMultipliedAlpha (dragged ? 0.45f : 1.0f));
            }
            drawName (g, songs[(size_t) i].name, r.toFloat().reduced (0.0f, 1.0f),
                      (leftOut ? colours::dim : isCurrent ? colours::bright : colours::text).withMultipliedAlpha (dragged ? 0.45f : 1.0f), isCurrent && ! dragged && ! leftOut, nameSize);
            g.setOpacity (1.0f);
        }
        if (dragging && dropAt >= 0)
        {
            // where the song lands
            const float y = (float) juce::jlimit (1, getHeight() - 2, dropAt * rowHeight);
            g.setColour (colours::hot);
            g.fillRect (0.0f, y - 1.5f, (float) getWidth(), 3.0f);
        }
    }

    int rowAt (juce::Point<int> p) const { const int i = p.y / rowHeight; return p.y >= 0 && juce::isPositiveAndBelow (i, (int) songs.size()) ? i : -1; }
    /** Audio files are over this song (-1: none): it lights up. */
    void setDropTarget (int row) { if (row != dropTarget) { dropTarget = row; repaint(); } }
    bool hasArrows (int row) const { return songs.size() > 1 && (row == selected || row == tipRow) && ! dragging; }
    bool canMove (int row, int dir) const { return ! playing && juce::isPositiveAndBelow (row + dir, (int) songs.size()); }
    /** -1 the up arrow, 1 the down arrow, 0 neither. */
    int arrowAt (juce::Point<int> p) const
    {
        const int row = rowAt (p);
        if (row < 0 || ! hasArrows (row) || p.x < getWidth() - moveWidth) return 0;
        return p.y - row * rowHeight < rowHeight / 2 ? -1 : 1;
    }

    juce::String getTooltip() override
    {
        if (! juce::isPositiveAndBelow (tipRow, (int) songs.size())) return {};
        if (overArrow != 0)
            return playing ? juce::String ("Stop the set to move songs.")
                           : overArrow < 0 ? "Moves the song one place up in the set (Alt + Up). Everything in it goes along; every song keeps its tempo."
                                           : "Moves the song one place down in the set (Alt + Down). Everything in it goes along; every song keeps its tempo.";
        const auto& sg = songs[(size_t) tipRow];
        return sg.name + "  (" + timeText (sg.end - sg.start) + ")"
                 + (out[(size_t) tipRow] ? "\nNot tonight: it stays in the set, but PLAY, the song jumps and Stage mode pass over it. Right-click > Play it tonight brings it back."
                                         : juce::String())
                 + "\nDrag it to another place in the set, or use its arrows. Right-click: its settings (name, tempo, count-in), not tonight, move, take out. "
                   "Audio files dropped on it are added to it.";
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int row = rowAt (e.getPosition());
        const int h = e.x < rowHeight ? row : -1;
        const int arrow = arrowAt (e.getPosition());
        if (h != hover || row != tipRow || arrow != overArrow) { hover = h; tipRow = row; overArrow = arrow; repaint(); }
    }
    void mouseExit (const juce::MouseEvent&) override { if (hover != -1 || tipRow != -1) { hover = tipRow = -1; overArrow = 0; repaint(); } }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.getPosition());
        dragFrom = -1;
        if (i < 0) return;
        if (e.mods.isPopupMenu()) { page.selectSong (i); page.songMenu (i); return; }
        if (const int arrow = arrowAt (e.getPosition()); arrow != 0)
        {
            if (canMove (i, arrow)) { tipRow = i + arrow; page.moveSong (i, i + arrow); }
            return;
        }
        if (e.x < rowHeight)
        {
            // the play button: this song from its start; the one that's playing stops
            if (i == current && playing) page.session.pause();
            else { page.selectSong (i); page.session.goToSong (i, true); }
            return;
        }
        page.selectSong (i);
        if (! page.session.isPlaying()) page.session.goToSong (i);
        dragFrom = i;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        // a song dragged to another place in the set (not while it plays)
        if (dragFrom < 0 || playing || songs.size() < 2) return;
        if (! dragging && std::abs (e.getDistanceFromDragStartY()) < 8) return;
        dragging = true;
        dropAt = juce::jlimit (0, (int) songs.size(), (e.y + rowHeight / 2) / rowHeight);
        if (auto* view = findParentComponentOfClass<juce::Viewport>())
        {
            const auto in = e.getEventRelativeTo (view);
            view->autoScroll (view->getWidth() / 2, in.y, 24, 10);
        }
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging) { dragFrom = -1; return; }
        const int from = dragFrom, to = dropAt > dragFrom ? dropAt - 1 : dropAt;
        dragging = false;
        dragFrom = dropAt = -1;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint();
        if (to != from && juce::isPositiveAndBelow (to, (int) songs.size())) page.moveSong (from, to);
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.getPosition());
        if (i >= 0 && e.x >= rowHeight && arrowAt (e.getPosition()) == 0) page.session.goToSong (i, true);
    }

private:
    SetPage& page;
    std::vector<SongInfo> songs;
    std::vector<bool> out;                   // per song: left out tonight
    int selected = -1, current = -1, hover = -1, tipRow = -1, overArrow = 0;
    int dragFrom = -1, dropAt = -1, dropTarget = -1;
    bool playing = false, dragging = false;
};

//==============================================================================
class SetPage::TrackRow : public juce::Component
{
public:
    static constexpr int rowHeight = 34, muteWidth = 54, volumeWidth = 138, whatWidth = 150;
    static int nameWidth (int rowWidth) { return juce::jlimit (120, 240, rowWidth * 24 / 100); }

    TrackRow (SetPage& p, int trackIndex) : page (p), track (trackIndex)
    {
        name.setFont (fonts::mono (16.0f));
        name.setEditable (false, true);
        name.setTooltip ("Double-click to rename the track. Right-click: rename, delete. An audio file dropped on the row is added to the track, in the selected song.");
        name.addMouseListener (this, false);
        name.onTextChange = [this]
        {
            const auto n = name.getText().upToFirstOccurrenceOf ("  (file missing)", false, false).trim();
            if (n.isNotEmpty()) change ("Rename track", [n] (SetTrack& t) { t.name = n; });
        };
        addAndMakeVisible (name);

        const auto* t = get();
        const auto kindOf = t != nullptr ? t->kind : SetTrack::Kind::Audio;
        if (kindOf == SetTrack::Kind::Audio)
        {
            for (auto r : kRolesListed) role.addItem (roleName (r), (int) r + 1);
            role.addSeparator();
            role.addItem ("Own outputs...", 10);
            role.setTooltip ("What is this track? Its role decides where it goes: see Where are we playing? at the top.\n"
                             "Own outputs: this track always goes to one output you pick, whatever the place.");
            role.onChange = [this] { roleChanged(); };
            addAndMakeVisible (role);
            goes.setFont (fonts::mono (15.0f));
            goes.setMinimumHorizontalScale (0.7f);
            addAndMakeVisible (goes);
            setupVolume (volume);
            volume.onDragStart = [this] { firstDrag = true; };
            volume.onValueChange = [this]
            {
                const float v = (float) volume.getValue();
                page.session.dragEdit (firstDrag || ! volume.isMouseButtonDown(), "Track volume", [this, v] (ShowSet& s) { if (juce::isPositiveAndBelow (track, (int) s.tracks.size())) s.tracks[(size_t) track].volume = v; });
                firstDrag = false;
                volumeText.setText (gainText (v), juce::dontSendNotification);
            };
            addAndMakeVisible (volume);
            styleSectionLabel (volumeText, {});
            volumeText.setMinimumHorizontalScale (0.6f);   // "-13.0 dB" on one line, never two
            volumeText.setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (volumeText);
        }
        else
        {
            kind.setFont (fonts::mono (16.0f));
            kind.setText (kindOf == SetTrack::Kind::Midi ? "MIDI" : "Lights", juce::dontSendNotification);
            addAndMakeVisible (kind);
            if (kindOf == SetTrack::Kind::Midi)
            {
                device.setTooltip ("Sends to: the MIDI device this track's changes go to (a Helix, an amp, an effect board).");
                device.setTextWhenNothingSelected ("Pick the device...");
                device.onChange = [this]
                {
                    const auto n = device.getSelectedId() == 1 ? juce::String() : device.getText().upToFirstOccurrenceOf ("  (not connected)", false, false);
                    change ("MIDI device", [n] (SetTrack& tr) { tr.midiDevice = n; });
                };
                addAndMakeVisible (device);
                changes.setTooltip ("What this track sends in the song: program changes, control changes, notes. Add, change, delete, and Send now to try one. "
                                    "The MIDI channel is there too.");
                changes.onClick = [this] { page.open (makeMidiSheet (page.session, track, page.selectedSong)); };
                addAndMakeVisible (changes);
            }
            else
            {
                goes.setFont (fonts::mono (15.0f));
                goes.setColour (juce::Label::textColourId, colours::dim);
                goes.setText ("the light show: see the Timeline tab", juce::dontSendNotification);
                goes.setTooltip ("The light show's parts and flashes are on the Timeline tab. Where the lights' data goes: Setup, step 4 (Your devices).");
                addAndMakeVisible (goes);
            }
        }
        // what the boxes say, as plain words, until Edit tracks
        for (auto* l : { &roleText, &deviceText })
        {
            l->setFont (fonts::mono (15.0f));
            l->setMinimumHorizontalScale (0.7f);
            l->setInterceptsMouseClicks (false, false);   // (a right-click goes to the row's menu)
            addChildComponent (*l);
        }
        // a muted track says so in words by its name, not only by its Mute button's colour
        mutedTag.setText ("MUTED", juce::dontSendNotification);
        mutedTag.setFont (fonts::mono (12.0f));
        mutedTag.setJustificationType (juce::Justification::centred);
        mutedTag.setColour (juce::Label::textColourId, colours::bad);
        mutedTag.setColour (juce::Label::outlineColourId, colours::bad);
        mutedTag.setInterceptsMouseClicks (false, false);
        addChildComponent (mutedTag);
        mute.setClickingTogglesState (true);
        mute.setColour (juce::TextButton::buttonOnColourId, colours::bad);
        mute.setTooltip ("Mute: the track stays silent (a MIDI track sends nothing, the lights' track plays no show).");
        mute.onClick = [this] { const bool m = mute.getToggleState(); change (m ? "Mute track" : "Unmute track", [m] (SetTrack& tr) { tr.muted = m; }); };
        addAndMakeVisible (mute);
        update();
    }

    const SetTrack* get() const
    {
        const auto& t = page.session.set().tracks;
        return juce::isPositiveAndBelow (track, (int) t.size()) ? &t[(size_t) track] : nullptr;
    }

    void change (const juce::String& what, const std::function<void (SetTrack&)>& fn)
    {
        page.session.edit (what, [&] (ShowSet& s) { if (juce::isPositiveAndBelow (track, (int) s.tracks.size())) fn (s.tracks[(size_t) track]); });
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) page.trackMenu (track);
    }

    void rename() { name.showEditor(); }

    void roleChanged()
    {
        const int id = role.getSelectedId();
        if (id >= 1 && id <= kRoles)
        {
            change ("Track role", [id] (SetTrack& t) { t.role = (Role) (id - 1); t.ownOutputs = false; });
            return;
        }
        // own outputs: pick one
        const auto names = page.session.outputNames();
        const int outs = page.session.engine.numOutputs();
        const auto choices = outputChoices (names, outs);
        juce::PopupMenu menu;
        menu.addSectionHeader ("This track always goes to");
        bool singles = false;
        for (size_t i = 0; i < choices.size(); ++i)
        {
            if (choices[i].single && ! singles) { menu.addSectionHeader ("Single outputs"); singles = true; }
            menu.addItem (100 + (int) i, choices[i].label);
        }
        menu.addSeparator();
        menu.addItem (1, "Off (not played)");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (role), [safe = juce::Component::SafePointer<TrackRow> (this), choices] (int result)
        {
            if (safe == nullptr) return;
            if (result == 0) { safe->update(); return; }
            std::vector<TrackOutput> outsPicked;
            if (result >= 100 && result - 100 < (int) choices.size()) outsPicked.push_back ({ choices[(size_t) (result - 100)].channel, choices[(size_t) (result - 100)].mono, 1.0f });
            safe->change ("Track's own outputs", [&] (SetTrack& t) { t.ownOutputs = true; t.toMaster = false; t.outputs = outsPicked; });
        });
    }

    void update (bool lookAtFiles = true)
    {
        const auto* t = get();
        if (t == nullptr) return;
        auto& sess = page.session;
        if (lookAtFiles)
        {
            missing = false;
            for (const auto& c : t->clips) missing = missing || (c.file.isNotEmpty() && ! sess.set().resolve (c.file).existsAsFile());
        }
        if (! name.isBeingEdited()) name.setText (t->name + (missing ? "  (file missing)" : ""), juce::dontSendNotification);
        // what a screen reader says for the row's controls
        name.setTitle ("Track " + t->name);
        role.setTitle ("What is " + t->name);
        volume.setTitle ("Volume of " + t->name);
        device.setTitle ("Device of " + t->name);
        changes.setTitle ("Changes of " + t->name);
        mute.setTitle ("Mute " + t->name);
        name.setColour (juce::Label::textColourId, missing ? colours::bad : t->muted ? colours::dim : colours::text);
        mute.setToggleState (t->muted, juce::dontSendNotification);
        // muted is said in words (MUTED beside the name) and a line through the name, not only by a dimmer name and a
        // red button
        if (shownMuted != t->muted) { shownMuted = t->muted; repaint(); }
        if (mutedTag.isVisible() != t->muted) { mutedTag.setTitle (t->name + " is muted"); mutedTag.setVisible (t->muted); resized(); }

        if (t->kind == SetTrack::Kind::Audio)
        {
            role.setSelectedId (t->ownOutputs ? 10 : (int) t->role + 1, juce::dontSendNotification);
            if (t->ownOutputs) role.setText ("Own outputs", juce::dontSendNotification);
            const auto outs = trackOutputs (sess.set(), *t, sess.layout());
            const int n = sess.engine.numOutputs();
            bool there = true;
            for (const auto& o : outs) there = there && outputExists (o, n);
            const auto route = routeLabel (sess.outputNames(), n, outs);
            const bool noPlace = ! t->ownOutputs && ! sess.placeChosen();
            // (no place picked yet: just "-> 1/2", dim; one note over the table says why, the tooltip the rest)
            const auto shownRoute = noPlace ? (route.startsWith ("Outputs ") ? route.fromFirstOccurrenceOf ("Outputs ", false, false) : route) : route;
            goes.setText (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + shownRoute, juce::dontSendNotification);
            goes.setTooltip ((t->ownOutputs ? "This track's own output: " : juce::String (roleName (t->role)) + " goes to ") + route
                             + (t->ownOutputs ? "." : noPlace ? juce::String (" until you pick the place you're in (Place, at the top).") : " in \"" + sess.layout().name + "\" (the place, at the top)."));
            goes.setColour (juce::Label::textColourId, outs.empty() || noPlace ? colours::dim : there ? colours::text : colours::bad);
            if (! volume.isMouseButtonDown()) volume.setValue (t->volume, juce::dontSendNotification);
            volumeText.setText (gainText (t->volume), juce::dontSendNotification);
        }
        else if (t->kind == SetTrack::Kind::Midi)
        {
            const auto outs = sess.engine.midiOutputs();
            device.clear (juce::dontSendNotification);
            device.addItem ("(none)", 1);
            for (int i = 0; i < outs.size(); ++i) device.addItem (outs[i], i + 2);
            const int at = matchMidiDevice (outs, t->midiDevice);   // also "2- HELIX" for a saved "HELIX"
            if (t->midiDevice.isEmpty()) device.setSelectedId (0, juce::dontSendNotification);
            else if (at >= 0) device.setSelectedId (at + 2, juce::dontSendNotification);
            else { device.addItem (t->midiDevice + "  (not connected)", 1000); device.setSelectedId (1000, juce::dontSendNotification); }
            device.setColour (juce::ComboBox::textColourId, t->midiDevice.isEmpty() || at < 0 ? colours::bad : colours::text);
            // (a box with nothing picked draws its text in the dim colour: a missing device has to look like one)
            device.setColour (juce::ComboBox::outlineColourId, t->midiDevice.isEmpty() || at < 0 ? colours::bad : colours::outline);
            int count = 0;
            const auto songs = songsOf (sess.set());
            if (juce::isPositiveAndBelow (page.selectedSong, (int) songs.size())) count = (int) midiChanges (*t, songs[(size_t) page.selectedSong]).size();
            changes.setButtonText ("Changes (" + juce::String (count) + ")");
            deviceText.setText (juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 ")) + device.getText(), juce::dontSendNotification);
            deviceText.setTitle ("Device of " + t->name + ", in words");
        }
        // plain words until Edit tracks; a device that's missing keeps its box, so it's one click to pick it
        const bool plain = ! page.editingTracks();
        const bool isAudio = t->kind == SetTrack::Kind::Audio, isMidi = t->kind == SetTrack::Kind::Midi;
        const bool deviceMissing = isMidi && (t->midiDevice.isEmpty() || device.getSelectedId() == 1000);
        roleText.setText (role.getText(), juce::dontSendNotification);
        roleText.setTitle ("What is " + t->name + ", in words");
        roleText.setColour (juce::Label::textColourId, t->muted ? colours::dim : colours::text);
        role.setVisible (isAudio && ! plain);
        roleText.setVisible (isAudio && plain);
        device.setVisible (isMidi && (! plain || deviceMissing));
        deviceText.setVisible (isMidi && plain && ! deviceMissing);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (! shownMuted || name.isBeingEdited()) return;
        // a line through the muted track's name
        const auto border = name.getBorderSize();
        const float w = juce::jmin ((float) (name.getWidth() - border.getLeftAndRight()),
                                    juce::GlyphArrangement::getStringWidth (name.getFont(), name.getText()));
        const float x = (float) (name.getX() + border.getLeft()), y = (float) name.getBounds().getCentreY() + 1.0f;
        g.setColour (colours::dim);
        g.fillRect (x - 2.0f, y - 0.75f, w + 4.0f, 1.5f);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedBottom (4);
        mute.setBounds (r.removeFromRight (muteWidth));
        r.removeFromRight (8);
        auto vol = r.removeFromRight (volumeWidth);
        r.removeFromRight (8);
        auto nameArea = r.removeFromLeft (nameWidth (getWidth()));
        if (mutedTag.isVisible())
        {
            mutedTag.setBounds (nameArea.removeFromRight (54).withSizeKeepingCentre (54, 18));
            nameArea.removeFromRight (4);
        }
        name.setBounds (nameArea);
        auto what = r.removeFromLeft (whatWidth);
        r.removeFromLeft (8);
        const auto* t = get();
        if (t == nullptr) return;
        if (t->kind == SetTrack::Kind::Audio)
        {
            role.setBounds (what);
            roleText.setBounds (what);
            goes.setBounds (r);
            volumeText.setBounds (vol.removeFromRight (64).withSizeKeepingCentre (64, 20));
            volume.setBounds (vol.reduced (0, 5));
        }
        else if (t->kind == SetTrack::Kind::Midi)
        {
            kind.setBounds (what);
            changes.setBounds (vol);
            device.setBounds (r);
            deviceText.setBounds (r);
        }
        else
        {
            kind.setBounds (what);
            goes.setBounds (r.getUnion (vol));
        }
    }

    SetPage& page;
    int track;
    bool firstDrag = true, missing = false, shownMuted = false;
    juce::Label name, kind, goes, volumeText, roleText, deviceText, mutedTag;
    juce::ComboBox role, device;
    juce::Slider volume;
    juce::TextButton mute { "Mute" }, changes { "Changes" };
};

//==============================================================================
class SetPage::PadButton : public juce::Component, public juce::FileDragAndDropTarget, public juce::SettableTooltipClient
{
public:
    PadButton (SetPage& p, int padIndex) : page (p), pad (padIndex)
    {
        setTitle ("Pad " + juce::String (padIndex + 1));
        setTooltip ("A sample pad. Click plays it (again: stops). Right-click: its name, sound, key and MIDI note. Or drop an audio file on it. It plays where the samples go.");
    }

    const SamplePad* get() const
    {
        const auto& all = page.session.set().samplePads;
        return juce::isPositiveAndBelow (pad, (int) all.size()) && all[(size_t) pad].file.isNotEmpty() ? &all[(size_t) pad] : nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        const auto* p = get();
        const bool missing = p != nullptr && ! page.session.set().resolve (p->file).existsAsFile();
        fillPad (g, r, down ? colours::accent : over ? colours::panelHi.brighter (0.15f) : colours::panelHi);
        outlinePad (g, r, dragOver ? colours::hot : missing ? colours::bad : p != nullptr ? colours::accent : colours::outline, dragOver ? 2.0f : 1.0f);
        if (p == nullptr)
        {
            g.setFont (fonts::mono (13.0f));
            g.setColour (colours::dim);
            g.drawFittedText ("+ drop a sound\nor click", r.toNearestInt(), juce::Justification::centred, 2);
            return;
        }
        auto text = r.reduced (6.0f, 3.0f);
        juce::String sub;
        if (p->key != 0) sub << juce::KeyPress (p->key).getTextDescription().toUpperCase();
        if (p->midiNote >= 0) sub << (sub.isEmpty() ? "" : "  ") << juce::MidiMessage::getMidiNoteName (p->midiNote, true, true, 3);
        if (p->hold) sub << (sub.isEmpty() ? "" : "  ") << "hold";
        if (missing) sub = "file missing";
        if (sub.isNotEmpty())
        {
            g.setFont (fonts::mono (12.0f));
            g.setColour (missing ? colours::bad : down ? colours::ink : colours::dim);
            g.drawText (sub, text.removeFromBottom (14.0f), juce::Justification::centred);
        }
        g.setFont (fonts::display (22.0f));
        drawGlowText (g, p->name.isEmpty() ? "Pad " + juce::String (pad + 1) : p->name, text, juce::Justification::centred, down ? colours::ink : colours::text, 2, ! down);
    }

    void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { over = false; repaint(); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto* p = get();
        if (e.mods.isPopupMenu() || p == nullptr) { page.open (makePadSheet (page.session, pad)); return; }
        down = true;
        page.session.player.triggerSample (pad);
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (! down) return;
        down = false;
        if (const auto* p = get(); p != nullptr && p->hold) page.session.player.stopSample (pad);
        repaint();
    }

    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return files.size() == 1 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg");
    }
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        dragOver = false;
        const juce::File f (files[0]);
        page.session.edit ("Pad sound", [&] (ShowSet& s)
        {
            if ((int) s.samplePads.size() <= pad) s.samplePads.resize ((size_t) pad + 1);
            auto& p = s.samplePads[(size_t) pad];
            const bool fresh = p.file.isEmpty();
            p.file = storedPath (s, f);
            p.name = f.getFileNameWithoutExtension();
            // a new pad gets the key with its number (1 to 8) if no pad has it, so the pad shows how to fire it
            const int key = '1' + pad;
            bool taken = false;
            for (const auto& other : s.samplePads) taken = taken || other.key == key;
            if (fresh && p.key == 0 && p.midiNote < 0 && pad < 9 && ! taken) p.key = key;
        });
        repaint();
    }

private:
    SetPage& page;
    int pad;
    bool over = false, down = false, dragOver = false;
};

//==============================================================================
/** The outputs the Outputs panel shows. Developer aid: HEDRON_APP_FAKE_METERS=<n> draws the panel as if the interface
    had n outputs (a mixer's 32), for a picture of it; nothing else believes it. */
static int shownOutputCount (AppSession& session)
{
    static const int fake = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_FAKE_METERS", {}).getIntValue();
    return fake > 0 ? juce::jmin (64, fake) : session.engine.numOutputs();
}

class SetPage::Meters : public juce::Component
{
public:
    explicit Meters (AppSession& s) : session (s) {}

    void tick()
    {
        const int n = juce::jmin ((int) levels.size(), session.engine.numOutputs());
        bool moved = n != shownOutputs;
        shownOutputs = n;
        for (int i = 0; i < n; ++i)
        {
            const float peak = session.engine.takePeak (i);
            // the limiter worked on this output: say so for a second
            const int was = limitShown[(size_t) i];
            if (session.engine.takeLimiting (i) < 0.985f) limitShown[(size_t) i] = 30;
            else if (limitShown[(size_t) i] > 0) --limitShown[(size_t) i];
            moved = moved || (was > 0) != (limitShown[(size_t) i] > 0);
            const float before = levels[(size_t) i];
            levels[(size_t) i] = juce::jmax (peak, before * 0.82f);
            if (levels[(size_t) i] < 0.0005f) levels[(size_t) i] = 0.0f;
            moved = moved || std::abs (levels[(size_t) i] - before) > 0.001f;
        }
        if (moved) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto names = session.outputNames();
        const int n = shownOutputCount (session);
        if (n == 0)
        {
            // a warning block (not red text among amber text: the two look alike to some players)
            drawWarningBlock (g, getLocalBounds().toFloat().withHeight (juce::jmin ((float) getHeight(), 46.0f)),
                              "No audio interface is open.\nOpen Setup to choose one.", fonts::mono (15.0f));
            return;
        }
        // one line per output as it's named: a pair has two bars. Many outputs (a mixer's 32): thinner lines, and
        // when even those don't fit, the last line says how many more there are
        std::vector<NamedOutput> lines;
        for (const auto& c : outputChoices (names, n)) if (! c.single) lines.push_back (c);
        const int rowH = juce::jlimit (13, 26, getHeight() / juce::jmax (1, (int) lines.size()));
        const bool thin = rowH < 16;
        const int labelW = juce::jmin (170, getWidth() / 2);
        const int fit = juce::jmax (1, getHeight() / rowH);
        int y = 0, drawn = 0;
        for (const auto& line : lines)
        {
            if (drawn + 1 == fit && (int) lines.size() > fit)
            {
                g.setFont (fonts::mono (12.0f));
                g.setColour (colours::dim);
                g.drawText ("+ " + juce::String ((int) lines.size() - drawn) + " more (make the window taller)", 0, y, getWidth(), rowH, juce::Justification::centredLeft);
                break;
            }
            ++drawn;
            auto r = juce::Rectangle<int> (0, y, getWidth(), rowH).reduced (0, thin ? 1 : 2);
            y += rowH;
            g.setFont (fonts::mono (thin ? 12.0f : 13.0f));
            g.setColour (colours::text);
            g.drawText (line.label, r.removeFromLeft (labelW), juce::Justification::centredLeft);
            const int bars = line.mono ? 1 : 2;
            for (int b = 0; b < bars; ++b)
            {
                auto bar = r.removeFromTop (r.getHeight() / (bars - b)).toFloat().reduced (0.0f, thin ? 0.5f : 1.0f);
                g.setColour (colours::panelHi);
                g.fillRect (bar);
                const float level = levels[(size_t) juce::jmin ((int) levels.size() - 1, line.channel + b)];
                // -60 dB .. 0 dB across the bar
                const float db = level > 0.0f ? 20.0f * std::log10 (level) : -100.0f;
                const float amount = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
                g.setColour (db > -1.0f ? colours::bad : db > -9.0f ? colours::hot : colours::meter);
                g.fillRect (bar.withWidth (bar.getWidth() * amount));
                if (limitShown[(size_t) juce::jmin ((int) limitShown.size() - 1, line.channel + b)] > 0)
                {
                    // too loud for this output: the safety limiter is holding it down
                    const auto tag = bar.withLeft (bar.getRight() - 62.0f);
                    g.setColour (colours::bad);
                    g.fillRect (tag);
                    g.setColour (colours::ink);
                    g.setFont (fonts::mono (juce::jmin (11.0f, bar.getHeight() + 1.0f)));
                    g.drawText ("LIMITING", tag, juce::Justification::centred);
                }
            }
        }
    }

private:
    AppSession& session;
    std::array<float, 64> levels {};
    std::array<int, 64> limitShown {};
    int shownOutputs = -1;
};

//==============================================================================
/** The drums played live (a trigger module), over the outputs: a dot per drum that lights up with every hit, Mute and
    Edit. Without drums only the button that sets them up. */
class SetPage::DrumLine : public juce::Component
{
public:
    explicit DrumLine (SetPage& p) : page (p)
    {
        styleSectionLabel (heading, "Drum triggers");
        addChildComponent (heading);
        setUp.setTooltip ("The drummer's trigger module plays sounds through Hedron: a kick on MIDI note 36 and a snare on 38 to start with, every note can be changed.");
        setUp.onClick = [this]
        {
            page.session.drums.setUp();
            page.open (makeDrumSheet (page.session));
        };
        addAndMakeVisible (setUp);
        edit.setTitle ("Edit the drum triggers");
        edit.setTooltip ("Which MIDI note plays which drum, its sound, where it goes and how hard.");
        edit.onClick = [this] { page.open (makeDrumSheet (page.session)); };
        addChildComponent (edit);
        mute.setTitle ("Mute the drum triggers");
        mute.setTooltip ("All the drums played live, silent. STOP and the set's volume don't touch them: this does.");
        mute.onClick = [this] { page.session.drums.muteAll (! page.session.drums.allMuted()); };
        addChildComponent (mute);
    }

    bool any() const { return page.session.drums.any(); }
    int wantedHeight() const { return any() ? 52 : 28; }
    void refresh()
    {
        const bool some = any();
        setUp.setVisible (! some);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &heading, &edit, &mute }) c->setVisible (some);
        const bool silent = page.session.drums.allMuted();
        mute.setButtonText (silent ? "Unmute" : "Mute");
        // the plugin isn't playing: said here (Hedron's own sounds play meanwhile)
        const auto tone = page.session.drums.pluginTone();
        const bool waits = tone == LiveDrums::Tone::Waiting, gone = tone == LiveDrums::Tone::Bad;
        styleSectionLabel (heading, waits ? "Plugin loads..." : gone ? "Plugin fails" : "Drum triggers");
        heading.setColour (juce::Label::textColourId, gone ? colours::bad : waits ? colours::hot : colours::dim);
        mute.setColour (juce::TextButton::textColourOffId, silent ? colours::bad : colours::text);
        repaint();
    }

    void tick()
    {
        bool moved = false;
        for (int i = 0; i < kMaxDrums; ++i)
        {
            auto& g = glow[(size_t) i];
            const int hits = page.session.drums.hits (i);
            const float before = g;
            if (hits != seen[(size_t) i]) { seen[(size_t) i] = hits; g = 1.0f; }
            else g = g < 0.04f ? 0.0f : g * 0.8f;
            moved = moved || g != before;
        }
        if (moved) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        if (! any()) return;
        auto r = getLocalBounds().withTrimmedTop (30);
        const auto& drums = page.session.set().drums;
        const int w = juce::jmin (90, r.getWidth() / juce::jmax (1, (int) drums.size()));
        g.setFont (fonts::mono (13.0f));
        for (size_t i = 0; i < drums.size() && i < glow.size(); ++i)
        {
            auto cell = r.removeFromLeft (w);
            const auto dot = cell.removeFromLeft (14).toFloat().withSizeKeepingCentre (10.0f, 10.0f);
            g.setColour (drums[i].muted ? colours::outline : colours::panelHi.interpolatedWith (colours::bright, glow[i]));
            g.fillEllipse (dot);
            g.setColour (colours::outline);
            g.drawEllipse (dot, 1.0f);
            g.setColour (drums[i].muted ? colours::dim : colours::text);
            g.drawText (drums[i].name + (drums[i].muted ? " (muted)" : ""), cell.withTrimmedRight (2), juce::Justification::centredLeft);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        setUp.setBounds (r.withHeight (28));
        auto head = r.removeFromTop (28);
        edit.setBounds (head.removeFromRight (58).reduced (0, 1));
        head.removeFromRight (6);
        mute.setBounds (head.removeFromRight (72).reduced (0, 1));
        heading.setBounds (head);
    }

private:
    SetPage& page;
    juce::Label heading;
    juce::TextButton setUp { "Set up drum triggers..." }, edit { "Edit" }, mute { "Mute" };
    std::array<float, kMaxDrums> glow {};
    std::array<int, kMaxDrums> seen {};
};

//==============================================================================
/** The Set tab while the set has no songs: the three ways to start, instead of thirty controls for a set that
    isn't there. */
class SetPage::StartPanel : public juce::Component
{
public:
    explicit StartPanel (SetPage& p) : page (p)
    {
        auto add = [this] (Choice& c, const juce::String& title, const juce::String& body, bool main, std::function<void()> fn)
        {
            c.title = title;
            c.body = body;
            c.main = main;
            c.setTitle (title);
            c.onClick = std::move (fn);
            addAndMakeVisible (c);
        };
        // a newcomer first: the demo shows what Hedron does before anything of their own is needed
        add (demo, "Try the demo", "Two songs with their light show, by the bands Hedron was made for. Press PLAY and watch the "
                                   "Show tab: no lights or files needed.", true,
             [this] { page.session.openDemo(); });
        add (song, "New song from audio files", "Pick the backing track, click, guide... Hedron asks what each file is, the song's name and its tempo.", false,
             [this] { page.session.addSongFromFiles(); });
        add (open, "Open a Hedron set", "A .hedronset file or a set's folder, e.g. from another computer or a USB stick.", false,
             [this] { page.session.openSet(); });
        add (reaper, "Open a REAPER project", "Your .RPP: its songs (regions), tracks, click, MIDI and the light show come over. The project isn't changed.", false,
             [this] { page.session.openReaperProject(); });
    }

    void paint (juce::Graphics& g) override
    {
        paintPanel (g, getLocalBounds());
        auto r = getLocalBounds().reduced (24, 18);
        g.setFont (fonts::display (34.0f));
        drawGlowText (g, "No songs yet. How do you want to start?", r.removeFromTop (48).toFloat(), juce::Justification::centred, colours::bright, 1, true);
        r.removeFromTop (choiceHeight + 30);
        g.setFont (fonts::mono (15.0f));
        g.setColour (colours::text);
        g.drawText ("Or drop a .RPP, a set (or its folder) or audio files anywhere on this window.", r.removeFromTop (26), juce::Justification::centred);
        r.removeFromTop (8);
        g.setColour (colours::dim);
        g.drawText (page.session.settings.setupDone() ? "The tracks, the sample pads, the metronome and the spoken cues show up with the first song."
                                                      : "First time here? Setup (top right) takes you through the interface, the place and the devices in 5 steps.",
                    r.removeFromTop (24), juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (24, 18);
        r.removeFromTop (48 + 12);
        auto row = r.removeFromTop (choiceHeight);
        const int gap = 18, w = (row.getWidth() - 3 * gap) / 4;
        for (auto* c : { &demo, &song, &open })
        {
            c->setBounds (row.removeFromLeft (w));
            row.removeFromLeft (gap);
        }
        reaper.setBounds (row);
    }

private:
    static constexpr int choiceHeight = 170;
    struct Choice final : juce::Button
    {
        Choice() : juce::Button ({}) {}
        juce::String title, body;
        bool main = false;
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.5f);
            const auto fill = main ? colours::accent : colours::panelHi;
            fillPad (g, r, down ? fill.darker (0.2f) : over ? fill.brighter (0.12f) : fill);
            outlinePad (g, r, colours::accent, 2.0f);
            auto text = getLocalBounds().reduced (18, 16);
            g.setFont (fonts::display (28.0f));
            g.setColour (main ? colours::ink : colours::text);
            g.drawFittedText (title, text.removeFromTop (38), juce::Justification::centred, 1, 0.7f);
            text.removeFromTop (6);
            g.setFont (fonts::mono (15.0f));
            g.setColour (main ? colours::ink : colours::text);
            g.drawFittedText (body, text, juce::Justification::centredTop, 5, 0.9f);
        }
    };
    SetPage& page;
    Choice demo, song, open, reaper;
};

//==============================================================================
/** Across the top of the Set tab when an interface was plugged in: play at the place that knows it, or say which
    place this is. */
class SetPage::OfferBar : public juce::Component
{
public:
    explicit OfferBar (AppSession& s) : session (s)
    {
        text.setFont (fonts::mono (16.0f));
        text.setColour (juce::Label::textColourId, colours::text);
        text.setMinimumHorizontalScale (0.75f);
        addAndMakeVisible (text);
        place.setColour (juce::TextButton::buttonColourId, colours::accent);
        place.setColour (juce::TextButton::textColourOffId, colours::ink);
        place.setTitle ("Play here");
        place.onClick = [this] { if (shown.place >= 0 && placeName.isNotEmpty()) session.acceptOffer (placeName); };
        other.setTitle ("Another place");
        other.onClick = [this] { showPlaceMenu (session, other, [this] (const juce::String& name) { session.acceptOffer (name); }); };
        notNow.setTooltip ("Leaves everything as it is. The place's box picks a place whenever you want.");
        notNow.onClick = [this] { session.dismissOffer(); };
        for (auto* b : { &place, &other, &notNow }) addAndMakeVisible (*b);
    }

    static constexpr int height = 44;

    /** True when there is something to offer (the bar wants to be seen). */
    bool update()
    {
        const auto& offer = session.offer;
        const bool show = offer.name.isNotEmpty() && ! session.isPlaying();
        if (! show) return false;
        const auto all = session.layouts();
        const auto name = juce::isPositiveAndBelow (offer.place, (int) all.size()) ? all[(size_t) offer.place].name : juce::String();
        if (offer == shown && name == placeName) return true;
        shown = offer;
        placeName = name;
        const bool known = placeName.isNotEmpty();
        text.setText (known ? "\"" + offer.name + "\" was plugged in. Play here as" : "\"" + offer.name + "\" is new. Which place is this?", juce::dontSendNotification);
        place.setVisible (known);
        place.setButtonText (placeName);
        other.setButtonText (known ? "Another place..." : "Pick the place...");
        other.setColour (juce::TextButton::buttonColourId, known ? colours::panelHi : colours::accent);
        other.setColour (juce::TextButton::textColourOffId, known ? colours::text : colours::ink);
        resized();
        return true;
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f, 2.0f);
        fillPad (g, r, colours::panelHi);
        outlinePad (g, r, colours::accent, 2.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 8);
        notNow.setBounds (r.removeFromRight (90));
        r.removeFromRight (8);
        other.setBounds (r.removeFromRight (170));
        r.removeFromRight (8);
        const int w = juce::jmin (r.getWidth() - 60, (int) juce::GlyphArrangement::getStringWidth (text.getFont(), text.getText()) + 24);
        text.setBounds (r.removeFromLeft (juce::jmax (60, w)));
        if (place.isVisible()) place.setBounds (r.removeFromLeft (juce::jmin (270, r.getWidth())));
    }

private:
    AppSession& session;
    InterfaceOffer shown;
    juce::String placeName;
    juce::Label text;
    juce::TextButton place, other, notNow { "Not now" };
};

//==============================================================================
SetPage::SetPage (AppSession& s) : session (s)
{
    setWantsKeyboardFocus (true);

    // the top row
    fileButton.onClick = [this] { showFileMenu(); };
    fileButton.setTooltip ("New set, open, save, open your REAPER set, the sets you had open last.");
    saveButton.onClick = [this] { session.save(); };
    saveButton.setTooltip ("Saves the set (Cmd/Ctrl+S). Hedron also keeps a copy every few minutes, in case the computer goes down.");
    addSongButton.onClick = [this] { session.addSongFromFiles(); };
    shelfButton.setTitle ("Shelf");
    shelfButton.setTooltip ("Songs you don't play for now: right-click a song > Put on the shelf. They stay in the set with everything "
                            "that's theirs, and go back in from here. Also: songs from a song file or from another set.");
    shelfButton.onClick = [this]
    {
        juce::PopupMenu menu;
        addShelfItems (menu);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (shelfButton), [this] (int r) { shelfPicked (r); });
    };
    addAndMakeVisible (shelfButton);
    addSongButton.setTooltip ("A new song at the end of the set, from its audio files: the backing track, a click, a guide... Hedron asks what each file is and the song's tempo.");
    undoButton.onClick = [this] { session.undo(); };
    styleSectionLabel (whereLabel, "Playing at");
    whereLabel.setJustificationType (juce::Justification::centredRight);
    where.setTooltip ("Where are we playing? The place decides which output each sound goes to (the click to the in-ears, the samples to the PA...) "
                      "and remembers its interface. Pick it when you set up; Edit changes it or makes a new one.");
    where.onChange = [this]
    {
        // the last entry, Edit...: what goes where in this place, its name, the outputs' names, Test
        if (where.getSelectedId() == kEditPlaceId) { refresh(); open (makeLayoutSheet (session)); return; }
        if (where.getSelectedId() > 0) session.chooseLayout (where.getText());
    };
    where.setTextWhenNothingSelected ("Pick the place (now: all on 1/2)");
    whereLine.setFont (fonts::mono (13.0f));
    whereLine.setColour (juce::Label::textColourId, colours::dim);
    whereLine.setJustificationType (juce::Justification::centredRight);
    whereLine.setMinimumHorizontalScale (0.7f);
    whereLine.setTitle ("Note about the place");
    addChildComponent (whereLine);
    offerBar = std::make_unique<OfferBar> (session);
    addChildComponent (*offerBar);
    setupButton.onClick = [this] { open (makeSetupSheet (session, -1)); };
    setupButton.setTooltip ("The setup steps again, from the first one that still has something open: the audio interface, the place, the set, the devices, a try.");
    // (GIG CHECK lives in the window's top bar, on every tab: the editor finds it by this ID and takes it there. A click
    // shows the Set tab with the check.)
    gigButton.setComponentID ("gigCheck");
    gigButton.onClick = [this] { if (session.onShowGigCheck) session.onShowGigCheck (false); else open (makeGigSheet (session, false)); };
    gigButton.setTooltip ("Checks everything a gig needs: files, outputs, MIDI devices, the lights, the computer. Green: all good.");
    for (juce::Component* c : std::initializer_list<juce::Component*> { &fileButton, &saveButton, &addSongButton, &undoButton, &whereLabel, &where, &setupButton, &gigButton })
        addAndMakeVisible (*c);

    // songs
    styleHeading (songsHeading, "Songs");
    addAndMakeVisible (songsHeading);
    songList = std::make_unique<SongList> (*this);
    songView.setViewedComponent (songList.get(), false);
    songView.setScrollBarsShown (true, false);
    addAndMakeVisible (songView);
    styleSectionLabel (songsHint, {});
    songsHint.setTooltip ("How many songs, and how long they are together. Drag a song to move it in the set.");
    songsHint.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (songsHint);

    // tracks
    styleHeading (tracksHeading, "Tracks");
    addAndMakeVisible (tracksHeading);
    styleSectionLabel (colName, "Track");
    styleSectionLabel (colKind, "What is it?");
    styleSectionLabel (colGoes, "Where it goes");
    styleSectionLabel (colVolume, "Volume");
    for (auto* l : { &colName, &colKind, &colGoes, &colVolume }) addAndMakeVisible (*l);
    allTracks.onClick = [this] { showAll = allTracks.getToggleState(); tracksSeen.clear(); refresh(); };
    allTracks.setTooltip ("Off: only the tracks with something in the selected song. On: every track of the set.");
    addAndMakeVisible (allTracks);
    // (the tooltips here don't name the controls they bring: the click-through scripts find controls by their words)
    tracksEdit.setTooltip ("What each track is and which device it sends to become boxes to pick from, and the switch for every track of the set "
                           "and the button for a new track show. Done: plain words again. The volumes and the mutes are always there.");
    tracksEdit.onClick = [this] { setFold ("tracksEdit", ! editingTracks()); };
    addAndMakeVisible (tracksEdit);
    missingLabel.setFont (fonts::mono (15.0f));
    // a fault: a red line with a warning sign, not red words among amber ones
    missingLabel.setColour (juce::Label::textColourId, colours::ink);
    missingLabel.setColour (juce::Label::backgroundColourId, colours::bad);
    markFault (missingLabel, true);
    addChildComponent (missingLabel);
    findButton.setColour (juce::TextButton::buttonColourId, colours::bad);
    findButton.setColour (juce::TextButton::textColourOffId, colours::ink);
    markFault (findButton, true);
    findButton.setTooltip ("Show Hedron the folder the missing files are in. It finds them by name, in the folders inside it too.");
    findButton.onClick = [this] { session.findMissingFiles(); };
    addChildComponent (findButton);
    addTrackButton.setTooltip ("A new track: audio files for the selected song (a backing track, samples, a click...), or a track that "
                               "sends program and control changes to a device (a Helix, an amp, an effect board).");
    addTrackButton.onClick = [this]
    {
        const auto songs = songsOf (session.set());
        const bool haveSong = juce::isPositiveAndBelow (selectedSong, (int) songs.size());
        juce::PopupMenu m;
        m.addItem (1, haveSong ? juce::String (juce::CharPointer_UTF8 ("Audio files for \xe2\x80\x9c")) + songs[(size_t) selectedSong].name + juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x9d...")) : juce::String ("Audio files (pick a song first)"), haveSong);
        m.addItem (2, "A track for a device (Helix, amp, effect board)...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addTrackButton),
                         [safe = juce::Component::SafePointer<SetPage> (this)] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1) safe->session.addFilesToSong (safe->selectedSong);
            if (r == 2) safe->addDeviceTrack();
        });
    };
    addAndMakeVisible (addTrackButton);
    addDeviceTrack = [this] { askForDeviceTrack (session, [safe = juce::Component::SafePointer<SetPage> (this)] (int) { if (safe != nullptr) { safe->tracksSeen.clear(); safe->refresh(); } }); };
    trackView.setViewedComponent (&trackHolder, false);
    trackView.setScrollBarsShown (true, false);
    addAndMakeVisible (trackView);
    styleSectionLabel (tracksHint, {});
    tracksHint.setText ("A track is the same in every song: its role, volume and mute go for the whole set.", juce::dontSendNotification);
    tracksHint.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (tracksHint);

    // sample pads
    styleHeading (padsHeading, "Sample pads");
    addAndMakeVisible (padsHeading);
    padsSummary.setFont (fonts::mono (13.0f));
    padsSummary.setColour (juce::Label::textColourId, colours::dim);
    padsSummary.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (padsSummary);
    padsToggle.setTooltip ("Shows or hides the eight sample pads. Hidden, they still play from their keys and MIDI notes.");
    padsToggle.onClick = [this] { setPadsShown (! padsShown()); };
    addAndMakeVisible (padsToggle);
    padsAdd.setTitle ("Add sample pads");
    padsAdd.setTooltip ("Eight sample pads: a sound each (a bell, a speech, a sweep) that plays on a click, a key or a MIDI note. "
                        "Their panel comes back here once there's one; Hide folds it away again.");
    padsAdd.onClick = [this] { setPadsShown (true); };
    addChildComponent (padsAdd);
    routeNote.setFont (fonts::mono (13.0f));
    routeNote.setColour (juce::Label::textColourId, colours::dim);
    routeNote.setMinimumHorizontalScale (0.7f);
    routeNote.setText (juce::String (juce::CharPointer_UTF8 ("No place picked yet: every track plays on 1/2 for now. Pick it at the top (Playing at).")), juce::dontSendNotification);
    routeNote.setTitle ("Note about where the tracks go");
    routeNote.setTooltip ("Where we're playing decides each output: the click to the in-ears, the samples to the PA... Until a place is picked, everything plays on outputs 1/2.");
    addChildComponent (routeNote);
    for (int i = 0; i < 8; ++i)
    {
        pads.push_back (std::make_unique<PadButton> (*this, i));
        addAndMakeVisible (*pads.back());
    }

    // metronome
    styleHeading (metroHeading, "Metronome");
    addAndMakeVisible (metroHeading);
    auto metro = [this] (const juce::String& what, std::function<void (Metronome&)> fn) { session.edit (what, [&fn] (ShowSet& set) { fn (set.metronome); }); };
    metroOn.onClick = [this, metro] { const bool on = metroOn.getToggleState(); metro ("Metronome", [on] (Metronome& m) { m.on = on; }); };
    metroOn.setTooltip ("Hedron's own click, from each song's tempo. It plays where the click goes in the place you're in. Off if your songs have a click track.");
    metroCountIn.onClick = [this, metro] { const bool on = metroCountIn.getToggleState(); metro ("Metronome count-in", [on] (Metronome& m) { m.countInOnly = on; }); };
    metroCountIn.setTooltip ("The click only counts the song in, then stops when the song starts.");
    metroAccent.onClick = [this, metro] { const bool on = metroAccent.getToggleState(); metro ("Metronome accent", [on] (Metronome& m) { m.accent = on; }); };
    metroAccent.setTooltip ("Off: the same click on every beat. On: the first beat of each bar sounds higher (only right when the time signatures are marked).");
    metroSound.setTitle ("Metronome sound");
    metroSub.setTitle ("Metronome beats");
    metroOn.setTitle ("Metronome on");
    cuesOn.setTitle ("Spoken cues on");
    where.setTitle ("Where are we playing?");
    metroSound.addItemList ({ "Click", "Beep", "Woodblock", "Cowbell" }, 1);
    metroSound.onChange = [this, metro] { const int v = metroSound.getSelectedItemIndex(); metro ("Metronome sound", [v] (Metronome& m) { m.sound = v; }); };
    metroSub.addItem ("Every beat", 1);
    metroSub.addItem ("8ths", 2);
    metroSub.addItem ("Triplets", 3);
    metroSub.addItem ("16ths", 4);
    metroSub.onChange = [this, metro] { const int v = metroSub.getSelectedId(); metro ("Metronome subdivision", [v] (Metronome& m) { m.subdivision = v; }); };
    setupVolume (metroVolume);
    metroVolume.onDragStart = [this] { firstDrag = true; };
    metroVolume.onValueChange = [this]
    {
        const float v = (float) metroVolume.getValue();
        session.dragEdit (firstDrag || ! metroVolume.isMouseButtonDown(), "Metronome volume", [v] (ShowSet& set) { set.metronome.volume = v; });
        firstDrag = false;
    };
    styleSectionLabel (metroVolumeLabel, "Volume");
    metroStatus.setFont (fonts::mono (13.0f));
    metroStatus.setColour (juce::Label::textColourId, colours::dim);
    metroStatus.setMinimumHorizontalScale (0.7f);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &metroOn, &metroCountIn, &metroAccent, &metroSound, &metroSub, &metroVolume, &metroVolumeLabel, &metroStatus })
        addAndMakeVisible (*c);
    for (auto* l : { &metroSummary, &cuesSummary })
    {
        l->setFont (fonts::mono (13.0f));
        l->setColour (juce::Label::textColourId, colours::dim);
        l->setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (*l);
    }
    metroSummary.setTitle ("Metronome, in words");
    cuesSummary.setTitle ("Spoken cues, in words");
    metroEdit.setTooltip ("How the click sounds, how many clicks to a beat, and a higher click on the one. Done folds the panel again.");
    metroEdit.onClick = [this] { const bool open = ! metroShown(); if (open) session.settings.file().setValue ("cuesShown", false); setFold ("metroShown", open); };
    cuesEdit.setTooltip ("What the voice says, which voice speaks, your own recordings, and a button to hear it. Done folds the panel again.");
    cuesEdit.onClick = [this] { const bool open = ! cuesShown(); if (open) session.settings.file().setValue ("metroShown", false); setFold ("cuesShown", open); };
    addAndMakeVisible (metroEdit);
    addAndMakeVisible (cuesEdit);

    // spoken cues
    styleHeading (cuesHeading, "Spoken cues");
    addAndMakeVisible (cuesHeading);
    auto cue = [this] (const juce::String& what, std::function<void (SpokenCues&)> fn) { session.edit (what, [&fn] (ShowSet& set) { fn (set.cues); }); };
    cuesOn.onClick = [this, cue] { const bool on = cuesOn.getToggleState(); cue ("Spoken cues", [on] (SpokenCues& c) { c.on = on; }); };
    cuesOn.setTooltip ("A voice in the in-ears before each song: its name, then \"one, two, three, four\". It plays where the cues go in the place you're in. "
                       "Off if your set has a Guide track with recorded cues.");
    cuesNames.onClick = [this, cue] { const bool on = cuesNames.getToggleState(); cue ("Cues: song names", [on] (SpokenCues& c) { c.songNames = on; }); };
    cuesCount.onClick = [this, cue] { const bool on = cuesCount.getToggleState(); cue ("Cues: count-in", [on] (SpokenCues& c) { c.countIn = on; }); };
    cuesParts.onClick = [this, cue] { const bool on = cuesParts.getToggleState(); cue ("Cues: part names", [on] (SpokenCues& c) { c.partNames = on; }); };
    cuesNames.setTooltip ("Says the song's name when its count-in starts.");
    cuesCount.setTooltip ("Counts \"one, two, three, four\" over the last bar before the song starts.");
    cuesParts.setTooltip ("Says a part's name (the first word of its marker: \"Chorus\") a little before the part.");
    setupVolume (cuesVolume);
    cuesVolume.onDragStart = [this] { firstDrag = true; };
    cuesVolume.onValueChange = [this]
    {
        const float v = (float) cuesVolume.getValue();
        session.dragEdit (firstDrag || ! cuesVolume.isMouseButtonDown(), "Cues volume", [v] (ShowSet& set) { set.cues.volume = v; });
        firstDrag = false;
    };
    styleSectionLabel (cuesVolumeLabel, "Volume");
    cuesVoice.onClick = [this] { showVoiceMenu(); };
    cuesVoice.setTooltip ("Which of the computer's voices speaks. Hedron makes the voice files itself; they're made again when you pick another voice.");
    cuesFolder.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (1, "Hedron's own voice files", true, session.set().cues.folder.isEmpty());
        menu.addItem (2, "A folder with your own recordings...", true, session.set().cues.folder.isNotEmpty());
        menu.addSeparator();
        menu.addItem (3, "Show the folder");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (cuesFolder), [this] (int result)
        {
            if (result == 1) session.edit ("Cue folder", [] (ShowSet& set) { set.cues.folder.clear(); });
            if (result == 3) { session.voiceFolder().createDirectory(); session.voiceFolder().revealToUser(); }
            if (result != 2) return;
            pickFiles (chooser, "The folder with your cue recordings (blutmond.wav, one.wav, two.wav...)", session.voiceFolder(), {},
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
               [this] (const juce::Array<juce::File>& picked)
            {
                const auto folder = picked.getFirst();
                if (folder.isDirectory()) session.edit ("Cue folder", [&] (ShowSet& set) { set.cues.folder = storedPath (set, folder); });
            });
        });
    };
    cuesFolder.setTooltip ("Where the voice files are. Your own recordings work too: a file per song name (blutmond.wav) and one.wav, two.wav... "
                           "Hedron only makes the ones that are missing.");
    cuesListen.onClick = [this]
    {
        const auto songs = songsOf (session.set());
        session.previewCue (session.set().cues.songNames && juce::isPositiveAndBelow (selectedSong, (int) songs.size()) ? songs[(size_t) selectedSong].name : juce::String ("one"));
    };
    cuesListen.setTooltip ("Plays the selected song's name where the cues go, to hear the voice and where it comes out.");
    cuesStatus.setFont (fonts::mono (13.0f));
    cuesStatus.setColour (juce::Label::textColourId, colours::dim);
    cuesStatus.setJustificationType (juce::Justification::topLeft);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &cuesOn, &cuesNames, &cuesCount, &cuesParts, &cuesVolume, &cuesVolumeLabel, &cuesVoice, &cuesFolder, &cuesListen, &cuesStatus })
        addAndMakeVisible (*c);

    // outputs
    styleHeading (metersHeading, "Outputs");
    addAndMakeVisible (metersHeading);
    limiterOn.setTooltip ("The safety limiter: no output goes over -1 dB, however much is summed onto it (backing track and samples on one output to the PA). "
                          "LIMITING on a meter means that output is too loud: turn the tracks down. Leave it on for a show.");
    limiterOn.onClick = [this]
    {
        const bool on = limiterOn.getToggleState();
        if (on || ! session.isPlaying()) { session.engine.setLimiterOn (on); return; }
        // the safety net isn't taken away mid-song by a stray click
        limiterOn.setToggleState (true, juce::dontSendNotification);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Switch the limiter off while the set plays?")
                                          .withMessage ("Without it a loud sum can clip the interface: a crack on the PA and in the in-ears.")
                                          .withButton ("Leave it on", 0).withButton ("Switch it off", 1),
                                      [safe = juce::Component::SafePointer<SetPage> (this)] (int result) { if (safe != nullptr && result == 1) safe->session.engine.setLimiterOn (false); });
    };
    addAndMakeVisible (limiterOn);
    // one volume for the set's whole sound, every output (before the limiter); the lights' brightness above it
    styleSectionLabel (volumeLabel, "Volume (all outputs)");
    volumeLabel.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (volumeLabel);
    volume.setTitle ("Volume (all outputs), dB");
    volume.setSliderStyle (juce::Slider::LinearBar);
    volume.setRange (-60.0, 6.0, 0.1);
    volume.setDoubleClickReturnValue (true, 0.0);
    volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    makeFader (volume, 0.0);
    styleSectionLabel (volumeText, "0.0 dB");
    volumeText.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (volumeText);
    volume.textFromValueFunction = [] (double db) { return db <= -59.95 ? juce::String ("-inf dB") : (db > 0.04 ? "+" : "") + juce::String (db, 1) + " dB"; };
    volume.valueFromTextFunction = [] (const juce::String& t) { return t.trim().startsWithIgnoreCase ("-inf") ? -60.0 : t.retainCharacters ("+-.0123456789").getDoubleValue(); };
    volume.setTooltip ("The whole set's sound on every output at once (tracks, metronome, spoken cues, sample pads), before the limiter: "
                       "-inf (silent) to +6 dB, 0 dB as the set is. Double-click: 0 dB. Saved with the set. "
                       "(The lights' brightness is above it.)");
    volume.onDragStart = [this] { firstDrag = true; };
    volume.onValueChange = [this]
    {
        const double db = volume.getValue();
        const float v = db <= -59.95 ? 0.0f : juce::Decibels::decibelsToGain ((float) db);
        session.dragEdit (firstDrag || ! volume.isMouseButtonDown(), "Volume (all outputs)", [v] (ShowSet& set) { set.outputVolume = v; });
        firstDrag = false;
        volumeText.setText (volume.getTextFromValue (db), juce::dontSendNotification);
    };
    addAndMakeVisible (volume);
    // the lights' brightness, all of them together, as the set's volume is the sound's (in Stage mode it's in its bar)
    styleSectionLabel (lightsLabel, "Lights brightness");
    lightsLabel.setMinimumHorizontalScale (0.7f);
    lightsLabel.setTooltip ("How bright the lights are, all of them together. It doesn't change the sound: that's Volume (all outputs) above.");
    addAndMakeVisible (lightsLabel);
    styleSectionLabel (lightsText, "100 %");
    lightsText.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (lightsText);
    lights.setTitle ("Lights brightness");
    lights.setTooltip (lightsLabel.getTooltip());
    lights.setSliderStyle (juce::Slider::LinearBar);
    lights.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    lights.setDoubleClickReturnValue (true, 1.0);
    lights.onValueChange = [this] { lightsText.setText (juce::String (juce::roundToInt (lights.getValue() * 100.0)) + " %", juce::dontSendNotification); };
    lightsAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (session.processor.params, HedronProcessor::paramMaster, lights);
    lights.onValueChange();
    addAndMakeVisible (lights);
    meters = std::make_unique<Meters> (session);
    addAndMakeVisible (*meters);
    drumLine = std::make_unique<DrumLine> (*this);
    addAndMakeVisible (*drumLine);
    metersSetup.setTooltip ("No audio interface is open: Setup, step 1, picks one.");
    metersSetup.onClick = [this] { open (makeSetupSheet (session, 0)); };
    addChildComponent (metersSetup);

    session.addChangeListener (this);
    session.onShowGigCheck = [this] (bool beforePlay)
    {
        if (auto* tabs = findParentComponentOfClass<juce::TabbedComponent>()) tabs->setCurrentTabIndex (0);
        open (makeGigSheet (session, beforePlay));
    };
    session.onShowSetup = [this]
    {
        if (auto* tabs = findParentComponentOfClass<juce::TabbedComponent>()) tabs->setCurrentTabIndex (0);
        open (makeSetupSheet (session, -1));
    };
    session.onShowReport = [this]
    {
        if (auto* tabs = findParentComponentOfClass<juce::TabbedComponent>()) tabs->setCurrentTabIndex (0);
        if (sheet != nullptr && sheet->getName() == "setup") { sheet->sessionChanged(); return; }   // the setup's own step shows it
        open (makeReportSheet (session));
    };
    session.onShowRecord = [this] (const juce::String& page)
    {
        if (auto* tabs = findParentComponentOfClass<juce::TabbedComponent>()) tabs->setCurrentTabIndex (0);
        open (makeRecordSheet (session, page));
    };
    session.onShowRppExport = [this]
    {
        if (auto* tabs = findParentComponentOfClass<juce::TabbedComponent>()) tabs->setCurrentTabIndex (0);
        open (makeRppExportSheet (session));
    };
    session.onShowSong = [this] (const AppSession::SongRequest& request)
    {
        // (a moment later: the sheet that asked for it, Setup's step, may be in the middle of its button's click)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SetPage> (this), request]
        {
            if (safe == nullptr) return;
            if (auto* tabs = safe->findParentComponentOfClass<juce::TabbedComponent>()) tabs->setCurrentTabIndex (0);
            // asked for from Setup's step: back there afterwards
            const int resume = safe->sheet != nullptr ? safe->sheet->resumeStep() : -1;
            safe->open (makeNewSongSheet (safe->session, request));
            safe->setupToResume = resume;
        });
    };

    // everything under the top row: there once the set has a song
    startPanel = std::make_unique<StartPanel> (*this);
    addChildComponent (*startPanel);
    setParts = { &addSongButton, &shelfButton, &tracksEdit, &metroSummary, &metroEdit, &cuesSummary, &cuesEdit,
                 &songsHeading, &songView, &songsHint, &tracksHeading, &colName, &colKind, &colGoes, &colVolume, &allTracks, &trackView, &tracksHint, &addTrackButton, &padsHeading, &padsSummary, &padsToggle,
                 &metroHeading, &metroVolumeLabel, &metroStatus, &metroOn, &metroCountIn, &metroAccent, &metroSound, &metroSub, &metroVolume,
                 &cuesHeading, &cuesVolumeLabel, &cuesStatus, &cuesOn, &cuesNames, &cuesCount, &cuesParts, &cuesVolume, &cuesVoice, &cuesFolder, &cuesListen,
                 &metersHeading, &limiterOn, &volumeLabel, &volumeText, &volume, &lightsLabel, &lightsText, &lights, meters.get(), drumLine.get() };
    for (auto& p : pads) setParts.push_back (p.get());

    selectedSong = juce::jmax (0, session.currentSong());
    refresh();
    startTimerHz (30);

    // the first time: straight into the setup steps
    // (once a run: not again when the theme changes, which makes this page again, after it was closed)
    if (! session.settings.setupDone() && ! session.setupSeen)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SetPage> (this)] { if (safe != nullptr && safe->sheet == nullptr) safe->open (makeSetupSheet (safe->session, 0)); });
}

SetPage::~SetPage()
{
    stopTimer();
    session.removeChangeListener (this);
    session.onShowGigCheck = nullptr;
    session.onShowSetup = nullptr;
    session.onShowReport = nullptr;
    session.onShowSong = nullptr;
}

void SetPage::open (std::unique_ptr<Sheet> s)
{
    sheet = std::move (s);
    setupToResume = -1;
    if (sheet == nullptr) return;
    sheet->onClose = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SetPage> (this)] { if (safe != nullptr) safe->closeSheet(); }); };
    sheet->onAction = [this] (const juce::String& what)
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SetPage> (this), what]
        {
            if (safe == nullptr) return;
            if (what == "setup") safe->open (makeSetupSheet (safe->session, -1));
            else if (what == "done") safe->closeSheet();
            else if (what == "gig") safe->open (makeGigSheet (safe->session, false));
            else if (what == "layout") safe->open (makeLayoutSheet (safe->session));
            else if (what == "play") { safe->closeSheet(); safe->session.playAnyway(); }
            else if (what.startsWith ("levels:")) safe->open (makeSongLevelsSheet (safe->session, what.fromFirstOccurrenceOf (":", false, false).getIntValue()));
        });
    };
    // another tab is up (this page is out of the window): over that one, so nobody has to change tabs for it
    if (auto* hooks = session.processor.appHooks; hooks != nullptr && hooks->showOver && findParentComponentOfClass<juce::TabbedComponent>() == nullptr)
        hooks->showOver (*sheet);
    else
    {
        addAndMakeVisible (*sheet);
        sheet->setBounds (getLocalBounds());
    }
    sheet->grabKeyboardFocus();
}

void SetPage::openSheet (const juce::String& which, int step)
{
    if (which == "setup") open (makeSetupSheet (session, step));
    else if (which == "gig") open (makeGigSheet (session, step != 0));
    else if (which == "layout") open (makeLayoutSheet (session));
    else if (which == "pad") open (makePadSheet (session, step));
    else if (which == "drums") open (makeDrumSheet (session));
    else if (which == "midi")
    {
        for (size_t i = 0; i < session.set().tracks.size(); ++i)
            if (session.set().tracks[i].kind == SetTrack::Kind::Midi) { open (makeMidiSheet (session, (int) i, step)); break; }
    }
    else if (which == "report") open (makeReportSheet (session));
    else if (which == "rppexport") open (makeRppExportSheet (session));
    else if (which == "record") open (makeRecordSheet (session, step == 1 ? "takes" : step == 2 ? "drums" : "record"));
    else if (which == "song") open (makeSongSheet (session, step));
    else if (which == "levels") open (makeSongLevelsSheet (session, step));
    else if (which == "newsong")
    {
        // (for the app's own pictures) the first song's files, as if they had just been picked
        AppSession::SongRequest request;
        const auto songs = songsOf (session.set());
        if (! songs.empty())
            for (const auto& t : session.set().tracks)
                for (const auto& c : t.clips)
                    if (c.position >= songs[0].start && c.position < songs[0].end) request.files.push_back ({ session.set().resolve (c.file), c.length });
        guessRoles (request.files, request.unsure);
        request.name = "Nachtfalter";
        if (! request.files.empty()) open (makeNewSongSheet (session, request));
    }
    else if (which == "foot") open (makeFootSheet (session));
}

void SetPage::closeSheet()
{
    const int resume = setupToResume;
    sheet.reset();
    session.setupSeen = true;
    if (resume >= 0) { open (makeSetupSheet (session, resume)); return; }
    refresh();
    grabKeyboardFocus();
}

//==============================================================================
void SetPage::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (voiceMenuWanted && session.voicesReady()) showVoiceMenu();
    refresh();
    if (sheet != nullptr) sheet->sessionChanged();
}

void SetPage::timerCallback()
{
    if (! isShowing()) return;
    meters->tick();
    drumLine->tick();
    // the list follows the song that's playing
    const int current = session.currentSong();
    const bool playing = session.isPlaying();
    if (playing && current >= 0 && current != followedSong)
    {
        followedSong = current;
        selectedSong = current;
        refresh();
    }
    if (! playing) followedSong = -1;
    songList->update (songsOf (session.set()), songsLeftOut (session.set()), selectedSong, current, playing);
}

void SetPage::moveSong (int from, int to)
{
    if (! session.moveSong (from, to)) return;
    selectedSong = to;
    tracksSeen.clear();
    refresh();
    if (! session.moveCheck.isEmpty())
    {
        // a count-in or guide that starts at the end of one song and belongs to the next stayed with the first
        auto lines = session.moveCheck;
        const int more = lines.size() - 6;
        if (more > 0) { lines.removeRange (6, more); lines.add ("and " + juce::String (more) + " more"); }
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Moved. One thing to check",
                                                "These start in one song and run on into the next. They went with the song they start in, "
                                                "so they now play before another song:\n\n" + lines.joinIntoString ("\n")
                                                    + "\n\nListen to those places. If it's wrong: Undo (Cmd/Ctrl+Z), or move the sound in the Timeline tab.");
    }
}

void SetPage::selectSong (int song)
{
    if (song == selectedSong) return;
    selectedSong = song;
    refresh();
}

void SetPage::refresh()
{
    const auto& set = session.set();
    const auto songs = songsOf (set);
    selectedSong = juce::jlimit (0, juce::jmax (0, (int) songs.size() - 1), selectedSong);

    // the top row
    const bool dirty = session.looksDirty();
    fileButton.setButtonText ("Set: " + session.setName() + (dirty ? " *" : ""));
    saveButton.setEnabled (dirty || set.file == juce::File());
    // one history with the Timeline tab's steps, some of which only change the light show
    const auto undoName = session.doc.undoName();
    const bool canUndo = undoName.isNotEmpty() || session.processor.getReaper().canUndoEdit();
    undoButton.setEnabled (canUndo);
    undoButton.setTooltip (! canUndo ? juce::String ("Nothing to undo.") : undoName.isEmpty() ? juce::String ("Undo (Cmd/Ctrl+Z)") : "Undo: " + undoName + " (Cmd/Ctrl+Z)");
    {
        const auto layouts = session.layouts();
        juce::StringArray names;
        for (const auto& l : layouts) names.add (l.name);
        juce::StringArray shown;
        for (int i = 0; i < where.getNumItems(); ++i) if (where.getItemId (i) != kEditPlaceId) shown.add (where.getItemText (i));
        if (shown != names)
        {
            where.clear (juce::dontSendNotification);
            where.addItemList (names, 1);
            where.addSeparator();
            where.addItem ("Edit...", kEditPlaceId);
        }
        // not said yet where: everything is on 1/2, and the box asks
        if (session.placeChosen()) where.setSelectedItemIndex (session.layoutIndex(), juce::dontSendNotification);
        else where.setSelectedId (0, juce::dontSendNotification);
        // what goes where, in words, under the box
        bool other = false;
        for (const auto& t : set.tracks) other = other || (t.kind == SetTrack::Kind::Audio && t.role == Role::Other && ! t.ownOutputs && ! t.clips.empty());
        // (or, more urgent: the place's interface isn't there, or another place waits for the song to end)
        const auto away = session.placeAway();
        const auto line = session.pendingPlace.isNotEmpty() ? "After this song: " + session.pendingPlace + " (its interface is opened when the set stands still)"
                        : away.isNotEmpty() ? away
                        : layoutLine (session.layout(), session.outputNames(), session.engine.numOutputs(), other);
        // the note shows under the top row only while there is one; what goes where is the box's tooltip (and the
        // Tracks panel's "Where it goes")
        const bool note = session.pendingPlace.isNotEmpty() || away.isNotEmpty();
        const auto goesWhere = layoutLine (session.layout(), session.outputNames(), session.engine.numOutputs(), other);
        whereLine.setColour (juce::Label::textColourId, colours::text);
        whereLine.setText (note ? line : juce::String(), juce::dontSendNotification);
        whereLine.setVisible (note);
        where.setTooltip ("Where are we playing? The place decides which output each sound goes to (the click to the in-ears, the samples to the PA...) "
                          "and remembers its interface. Edit..., the last entry, changes it or makes a new one.\nNow: " + goesWhere);
        if (note != placeNote) { placeNote = note; resized(); }
        if (offerBar->update() != offerBar->isVisible()) { offerBar->setVisible (! offerBar->isVisible()); resized(); }
    }
    showEmpty (songs.empty());
    if (anyPads() != padsThere || session.placeChosen() == routeNoteShown) resized();
    updatePadsSummary();
    songsHint.setText (setTotalText (set, songs), juce::dontSendNotification);
    shelfButton.setButtonText (set.shelf.empty() ? juce::String ("Shelf") : "Shelf: " + juce::String ((int) set.shelf.size()));
    const double now = juce::Time::getMillisecondCounterHiRes();
    const bool lookAtFiles = now - checkedAt > 900.0;   // the check reads the disk: not on every step of a slider
    if (lookAtFiles)
    {
        checkedAt = now;
        const auto items = session.gigCheck();
        const int problems = gigProblems (items);
        const bool good = gigAllGood (items);
        const auto colour = good ? colours::ok : problems > 0 ? colours::bad : colours::hot;
        // (nothing to check while the set has no songs: the button stays plain)
        const bool plain = songs.empty() && problems == 0;
        gigButton.setColour (juce::TextButton::buttonColourId, plain ? colours::panelHi : colour);
        gigButton.setColour (juce::TextButton::textColourOffId, plain ? colours::text : colours::ink);
        gigButton.setButtonText (plain ? juce::String ("GIG CHECK") : good ? juce::String ("GIG CHECK: OK") : problems > 0 ? "GIG CHECK: " + juce::String (problems) : juce::String ("GIG CHECK"));
        markFault (gigButton, problems > 0);   // faults wear a warning sign: an active Mute is red too
    }

    // songs
    songList->update (songs, songsLeftOut (set), selectedSong, session.currentSong(), session.isPlaying());

    // tracks: the rows are made again only when there are other tracks to show
    std::vector<int> wanted;
    if (showAll || songs.empty())
        for (size_t i = 0; i < set.tracks.size(); ++i) wanted.push_back ((int) i);
    else
    {
        // the tracks with something in the song, and every track for a device (its row is where the song's changes are made)
        const auto inSong = tracksInSong (set, songs[(size_t) selectedSong]);
        for (size_t i = 0; i < set.tracks.size(); ++i)
            if (set.tracks[i].kind == SetTrack::Kind::Midi || std::find (inSong.begin(), inSong.end(), (int) i) != inSong.end()) wanted.push_back ((int) i);
    }
    juce::String sig;
    for (int i : wanted) sig << i << ":" << (int) set.tracks[(size_t) i].kind << ",";
    styleHeading (tracksHeading, showAll || songs.empty() ? juce::String ("Tracks") : "Tracks in " + songs[(size_t) selectedSong].name);
    if (sig != tracksSeen)
    {
        tracksSeen = sig;
        rows.clear();
        for (int i : wanted)
        {
            rows.push_back (std::make_unique<TrackRow> (*this, i));
            trackHolder.addAndMakeVisible (*rows.back());
        }
        resized();
    }
    else
        for (auto& row : rows) row->update (lookAtFiles);

    if (lookAtFiles)
    {
        const auto missing = missingFiles (set, [] (const juce::File& f) { return f.existsAsFile(); });
        const bool anyMissing = ! missing.empty();
        if (anyMissing != missingLabel.isVisible())
        {
            missingLabel.setVisible (anyMissing);
            findButton.setVisible (anyMissing);
            resized();
        }
        if (anyMissing)
        {
            juce::StringArray names;
            for (const auto& m : missing) names.addIfNotAlreadyThere (m.path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
            missingLabel.setText (juce::String (names.size()) + (names.size() == 1 ? " audio file is missing: " : " audio files are missing: ") + names.joinIntoString (", "), juce::dontSendNotification);
        }
    }

    for (auto& p : pads) p->repaint();

    // metronome and cues
    const auto& m = set.metronome;
    metroOn.setToggleState (m.on, juce::dontSendNotification);
    limiterOn.setToggleState (session.engine.limiterOn(), juce::dontSendNotification);
    metroCountIn.setToggleState (m.countInOnly, juce::dontSendNotification);
    metroAccent.setToggleState (m.accent, juce::dontSendNotification);
    metroSound.setSelectedItemIndex (juce::jlimit (0, 3, m.sound), juce::dontSendNotification);
    metroSub.setSelectedId (juce::jlimit (1, 4, m.subdivision), juce::dontSendNotification);
    if (! metroVolume.isMouseButtonDown()) metroVolume.setValue (m.volume, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &metroCountIn, &metroAccent, &metroSound, &metroSub, &metroVolume }) c->setEnabled (m.on);
    {
        bool clickTrack = false;
        for (const auto& t : set.tracks) clickTrack = clickTrack || (t.kind == SetTrack::Kind::Audio && t.role == Role::Click && ! t.muted && ! t.clips.empty());
        metroStatus.setText (m.on ? (clickTrack ? juce::String ("The set has a click track too: you'll hear both.") : juce::String ("Hedron plays the click, from each song's tempo."))
                                  : (clickTrack ? juce::String ("Off: the set's click track plays.") : juce::String ("Off, and the set has no click track: no click.")),
                             juce::dontSendNotification);
        metroStatus.setColour (juce::Label::textColourId, m.on && clickTrack ? colours::hot : colours::dim);
    }

    const auto& c = set.cues;
    cuesOn.setToggleState (c.on, juce::dontSendNotification);
    cuesNames.setToggleState (c.songNames, juce::dontSendNotification);
    cuesCount.setToggleState (c.countIn, juce::dontSendNotification);
    cuesParts.setToggleState (c.partNames, juce::dontSendNotification);
    if (! cuesVolume.isMouseButtonDown()) cuesVolume.setValue (c.volume, juce::dontSendNotification);
    if (! volume.isMouseButtonDown())
    {
        const float v = session.set().outputVolume;
        volume.setValue (v <= 0.001f ? -60.0 : juce::jlimit (-60.0, 6.0, (double) juce::Decibels::gainToDecibels (v)), juce::dontSendNotification);
        volumeText.setText (volume.getTextFromValue (volume.getValue()), juce::dontSendNotification);
    }
    for (juce::Component* comp : std::initializer_list<juce::Component*> { &cuesNames, &cuesCount, &cuesParts, &cuesVolume, &cuesVoice, &cuesFolder, &cuesListen }) comp->setEnabled (c.on);
    cuesVoice.setEnabled (c.on && c.folder.isEmpty());
    juce::String status;
    if (! c.on) status = "Off. (A set from REAPER with a Guide track has its cues recorded.)";
    else if (session.makingVoices()) status = "Making the voice files... (you can go on working)";
    else if (session.voiceProblem.isNotEmpty()) status = session.voiceProblem;
    else if (const int n = session.voicesMissing(); n > 0) status = juce::String (n) + " voice files still to make.";
    else status = "All voice files are there" + (c.folder.isEmpty() ? juce::String (" (the computer's voice).") : juce::String (" (your folder)."));
    cuesStatus.setText (status, juce::dontSendNotification);
    cuesStatus.setColour (juce::Label::textColourId, c.on && session.voiceProblem.isNotEmpty() ? colours::bad : colours::dim);

    // folded, each panel says what's set in one line; a warning stays in sight
    {
        juce::StringArray ms { metroSound.getText(), metroSub.getText().toLowerCase() };
        if (m.accent) ms.add ("accent on the one");
        metroSummary.setText (ms.joinIntoString (", "), juce::dontSendNotification);
        juce::StringArray cs;
        if (c.songNames) cs.add ("song names");
        if (c.countIn) cs.add ("count-in");
        if (c.partNames) cs.add ("part names");
        const auto said = cs.isEmpty() ? juce::String ("nothing to say") : cs.joinIntoString (", ");
        cuesSummary.setText (said.substring (0, 1).toUpperCase() + said.substring (1), juce::dontSendNotification);
        bool clickTrack = false;
        for (const auto& t : set.tracks) clickTrack = clickTrack || (t.kind == SetTrack::Kind::Audio && t.role == Role::Click && ! t.muted && ! t.clips.empty());
        const bool mn = m.on && clickTrack;
        const bool cn = c.on && (session.makingVoices() || session.voiceProblem.isNotEmpty() || session.voicesMissing() > 0);
        const bool noOutputs = shownOutputCount (session) == 0 && ! emptyShown;
        drumLine->refresh();
        if (mn != metroNote || cn != cuesNote || noOutputs != metersSetup.isVisible() || drumLine->wantedHeight() != drumLine->getHeight())
        {
            metroNote = mn;
            cuesNote = cn;
            resized();
        }
    }
    meters->repaint();
}

//==============================================================================
void SetPage::paint (juce::Graphics& g)
{
    if (emptyShown) return;
    for (auto r : { songsPanel, tracksPanel, padsPanel, metroPanel, cuesPanel, metersPanel })
        if (! r.isEmpty()) paintPanel (g, r);   // (the pads' is empty while there are none)
}

void SetPage::updatePadsSummary()
{
    // folded: what's on the pads, in one line (they still play from their keys and notes)
    juce::StringArray named;
    for (const auto& sp : session.set().samplePads)
        if (sp.file.isNotEmpty()) named.add (sp.name.isNotEmpty() ? sp.name : juce::File (sp.file).getFileNameWithoutExtension());
    padsSummary.setText (named.isEmpty() ? juce::String ("none yet") : juce::String (named.size()) + (named.size() == 1 ? " pad: " : " pads: ") + named.joinIntoString (", "),
                         juce::dontSendNotification);
}

bool SetPage::padsShown() const { return session.settings.file().getBoolValue ("padsShown", false); }
bool SetPage::anyPads() const
{
    for (const auto& p : session.set().samplePads) if (p.file.isNotEmpty()) return true;
    return false;
}
bool SetPage::editingTracks() const { return session.settings.file().getBoolValue ("tracksEdit", false); }
bool SetPage::metroShown() const { return session.settings.file().getBoolValue ("metroShown", false); }
bool SetPage::cuesShown() const { return session.settings.file().getBoolValue ("cuesShown", false); }

void SetPage::setFold (const juce::String& key, bool open)
{
    session.settings.file().setValue (key, open);
    session.settings.flush();
    if (key == "tracksEdit") for (auto& row : rows) row->update (false);
    resized();
    repaint();
}

void SetPage::setPadsShown (bool on)
{
    session.settings.file().setValue ("padsShown", on);
    session.settings.flush();
    resized();
    repaint();
}

void SetPage::showEmpty (bool empty)
{
    if (empty == emptyShown && startPanel->isVisible() == empty) return;
    emptyShown = empty;
    for (auto* c : setParts) c->setVisible (! empty);
    startPanel->setVisible (empty);
    if (empty) { missingLabel.setVisible (false); findButton.setVisible (false); }
    resized();
    repaint();
}

void SetPage::resized()
{
    auto r = getLocalBounds().reduced (12, 10);
    const bool there = ! emptyShown;

    if (offerBar->isVisible())
    {
        offerBar->setBounds (r.removeFromTop (OfferBar::height));
        r.removeFromTop (6);
    }
    auto top = r.removeFromTop (34);
    if (gigButton.getParentComponent() == this) { gigButton.setBounds (top.removeFromRight (150)); top.removeFromRight (8); }   // (else: in the top bar)
    setupButton.setBounds (top.removeFromRight (74));
    top.removeFromRight (18);
    where.setBounds (top.removeFromRight (290).reduced (0, 2));
    whereLabel.setBounds (top.removeFromRight (96));
    fileButton.setBounds (top.removeFromLeft (juce::jmin (270, top.getWidth() - 160)));
    top.removeFromLeft (6);
    saveButton.setBounds (top.removeFromLeft (84));
    top.removeFromLeft (6);
    undoButton.setBounds (top.removeFromLeft (60));
    // a note about the place, under its box, only while there is one (its interface is away, another place waits)
    if (placeNote)
    {
        whereLine.setBounds (r.removeFromTop (20).withTrimmedRight ((gigButton.getParentComponent() == this ? 150 + 8 : 0) + 74 + 18).withTrimmedLeft (juce::jmin (300, r.getWidth() / 4)));
        r.removeFromTop (4);
    }
    else r.removeFromTop (10);
    startPanel->setBounds (r.withHeight (juce::jmin (r.getHeight(), 400)));

    const int pad = 12;
    const bool metroOpen = metroShown(), cuesOpen = cuesShown(), editing = editingTracks();
    padsThere = anyPads();
    routeNoteShown = ! session.placeChosen();
    // three columns: the songs; the tracks with the metronome and the spoken cues side by side under them (what the
    // set sends out) and the sample pads; the outputs on their own at the right, as tall as the window allows
    songsPanel = r.removeFromLeft (juce::jlimit (240, 320, getWidth() / 5));
    r.removeFromLeft (10);
    metersPanel = r.removeFromRight (juce::jlimit (260, 320, getWidth() * 22 / 100));
    r.removeFromRight (10);
    // the pads: folded away to nothing while there are none (+ Sample pads by the tracks brings them)
    const bool padsPanelShown = padsShown() || padsThere;
    padsPanel = padsPanelShown ? r.removeFromBottom (padsShown() ? 146 : 48) : r.withY (r.getBottom()).withHeight (0);
    if (padsPanelShown) r.removeFromBottom (10);
    auto sounds = r.removeFromBottom (juce::jmax (metroOpen ? 210 : metroNote ? 152 : 130, cuesOpen ? 242 : cuesNote ? 128 : 106));
    r.removeFromBottom (10);
    metroPanel = sounds.removeFromLeft ((sounds.getWidth() - 10) / 2);
    sounds.removeFromLeft (10);
    cuesPanel = sounds;
    tracksPanel = r;

    {
        auto p = songsPanel.reduced (pad, 10);
        songsHeading.setBounds (p.removeFromTop (28));
        auto foot = p.removeFromBottom (28);
        addSongButton.setBounds (foot.removeFromRight (80));
        foot.removeFromRight (6);
        shelfButton.setBounds (foot.removeFromRight (90));
        songsHint.setBounds (p.removeFromBottom (20));   // ("5 songs, 26:05" whole, above the buttons)
        p.removeFromBottom (6);
        songView.setBounds (p);
        songList->setSize (p.getWidth() - 10, juce::jmax (songList->getHeight(), SongList::emptyHeight));
    }
    {
        auto p = tracksPanel.reduced (pad, 10);
        auto head = p.removeFromTop (28);
        tracksEdit.setButtonText (editing ? "Done" : "Edit tracks");
        tracksEdit.setTitle (editing ? "Done editing tracks" : "Edit tracks");
        tracksEdit.setBounds (head.removeFromRight (110).reduced (0, 1));
        head.removeFromRight (10);
        padsAdd.setVisible (there && ! padsShown() && ! padsThere);
        if (padsAdd.isVisible()) { padsAdd.setBounds (head.removeFromRight (140).reduced (0, 1)); head.removeFromRight (10); }
        // All tracks, + Track and the hint: only while editing
        allTracks.setVisible (editing && there);
        addTrackButton.setVisible (editing && there);
        tracksHint.setVisible (editing && there);
        if (editing) allTracks.setBounds (head.removeFromRight (120));
        tracksHeading.setBounds (head);
        if (missingLabel.isVisible())
        {
            auto line = p.removeFromTop (30).withTrimmedBottom (4);
            findButton.setBounds (line.removeFromRight (190));
            line.removeFromRight (8);
            missingLabel.setBounds (line);
        }
        if (editing)
        {
            auto foot = p.removeFromBottom (26);
            addTrackButton.setBounds (foot.removeFromRight (200));
            tracksHint.setBounds (foot.withTrimmedRight (8));
            p.removeFromBottom (4);
        }
        // no place picked: one note over the table (the cells say just "-> 1/2")
        routeNote.setVisible (there && routeNoteShown);
        if (routeNote.isVisible()) routeNote.setBounds (p.removeFromTop (22));
        // the column titles, lined up with the rows
        auto cols = p.removeFromTop (20).withTrimmedRight (10);
        const int rowWidth = cols.getWidth();
        cols.removeFromRight (TrackRow::muteWidth + 8);
        colVolume.setBounds (cols.removeFromRight (TrackRow::volumeWidth));
        cols.removeFromRight (8);
        colName.setBounds (cols.removeFromLeft (TrackRow::nameWidth (rowWidth)));
        colKind.setBounds (cols.removeFromLeft (TrackRow::whatWidth));
        cols.removeFromLeft (8);
        colGoes.setBounds (cols);
        trackView.setBounds (p);
        trackHolder.setSize (p.getWidth() - 10, juce::jmax (1, (int) rows.size() * TrackRow::rowHeight));
        int y = 0;
        for (auto& row : rows)
        {
            row->setBounds (0, y, trackHolder.getWidth(), TrackRow::rowHeight);
            y += TrackRow::rowHeight;
        }
    }
    {
        auto p = padsPanel.reduced (pad, 10);
        auto head = p.removeFromTop (26);
        const bool shown = padsShown();
        padsToggle.setButtonText (shown ? "Hide" : "Show");
        padsToggle.setTitle (shown ? "Hide the sample pads" : "Show the sample pads");
        padsToggle.setBounds (head.removeFromRight (80).reduced (0, 1));
        head.removeFromRight (8);
        padsHeading.setBounds (head.removeFromLeft (juce::jmin (head.getWidth() / 2, 170)));
        updatePadsSummary();
        padsSummary.setBounds (head);
        padsSummary.setVisible (! shown && there && padsPanelShown);
        padsHeading.setVisible (there && padsPanelShown);
        padsToggle.setVisible (there && padsPanelShown);
        const int w = p.getWidth() / 4, h = p.getHeight() / 2;
        for (size_t i = 0; i < pads.size(); ++i)
        {
            pads[i]->setVisible (shown && there);
            pads[i]->setBounds (p.getX() + (int) (i % 4) * w, p.getY() + (int) (i / 4) * h, w, h);
        }
    }
    {
        // the metronome. Folded: On, the volume, Only to count the song in, what's set in one line and Edit (and a
        // warning, when there is one). Open: the sound, the beats and the accent too
        auto p = metroPanel.reduced (pad, 10);
        auto head = p.removeFromTop (28);
        metroOn.setBounds (head.removeFromRight (70));
        metroHeading.setBounds (head);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &metroSound, &metroSub, &metroAccent }) c->setVisible (metroOpen && there);
        metroSummary.setVisible (! metroOpen && there);
        metroStatus.setVisible ((metroOpen || metroNote) && there);
        metroEdit.setButtonText (metroOpen ? "Done" : "Edit");
        metroEdit.setTitle (metroOpen ? "Fold the metronome" : "Edit the metronome");
        if (metroOpen)
        {
            auto line = p.removeFromTop (28);
            metroSound.setBounds (line.removeFromLeft (line.getWidth() / 2).withTrimmedRight (6).reduced (0, 1));
            metroSub.setBounds (line.reduced (0, 1));
            p.removeFromTop (4);
            metroCountIn.setBounds (p.removeFromTop (24));
            metroAccent.setBounds (p.removeFromTop (24));
            p.removeFromTop (4);
            line = p.removeFromTop (22);
            metroVolumeLabel.setBounds (line.removeFromLeft (70));
            metroVolume.setBounds (line);
            p.removeFromTop (6);
            line = p.removeFromTop (28);
            metroEdit.setBounds (line.removeFromRight (64));
            metroStatus.setBounds (line.withTrimmedRight (6));
        }
        else
        {
            auto line = p.removeFromTop (22);
            metroVolumeLabel.setBounds (line.removeFromLeft (70));
            metroVolume.setBounds (line);
            p.removeFromTop (4);
            metroCountIn.setBounds (p.removeFromTop (24));
            p.removeFromTop (4);
            line = p.removeFromTop (28);
            metroEdit.setBounds (line.removeFromRight (64));
            metroSummary.setBounds (line.withTrimmedRight (6));
            if (metroNote) { p.removeFromTop (4); metroStatus.setBounds (p.removeFromTop (18)); }
        }
    }
    {
        // the spoken cues. Folded: On, the volume, what's said in one line and Edit (and a note about the voice
        // files, when there is one). Open: what is said, the voice, the folder, Listen
        auto p = cuesPanel.reduced (pad, 10);
        auto head = p.removeFromTop (28);
        cuesOn.setBounds (head.removeFromRight (70));
        cuesHeading.setBounds (head);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &cuesNames, &cuesCount, &cuesParts, &cuesVoice, &cuesFolder, &cuesListen }) c->setVisible (cuesOpen && there);
        cuesSummary.setVisible (! cuesOpen && there);
        cuesStatus.setVisible ((cuesOpen || cuesNote) && there);
        cuesEdit.setButtonText (cuesOpen ? "Done" : "Edit");
        cuesEdit.setTitle (cuesOpen ? "Fold the spoken cues" : "Edit the spoken cues");
        if (cuesOpen)
        {
            auto line = p.removeFromTop (24);
            cuesNames.setBounds (line.removeFromLeft (line.getWidth() / 2));
            cuesCount.setBounds (line);
            cuesParts.setBounds (p.removeFromTop (24));
            p.removeFromTop (4);
            line = p.removeFromTop (22);
            cuesVolumeLabel.setBounds (line.removeFromLeft (70));
            cuesVolume.setBounds (line);
            p.removeFromTop (8);
            line = p.removeFromTop (28);
            const int w = (line.getWidth() - 12) / 3;
            cuesVoice.setBounds (line.removeFromLeft (w));
            line.removeFromLeft (6);
            cuesFolder.setBounds (line.removeFromLeft (w));
            line.removeFromLeft (6);
            cuesListen.setBounds (line);
            p.removeFromTop (6);
            cuesEdit.setBounds (p.removeFromBottom (28).removeFromRight (64));
            p.removeFromBottom (4);
            cuesStatus.setBounds (p);
        }
        else
        {
            auto line = p.removeFromTop (22);
            cuesVolumeLabel.setBounds (line.removeFromLeft (70));
            cuesVolume.setBounds (line);
            p.removeFromTop (8);
            line = p.removeFromTop (28);
            cuesEdit.setBounds (line.removeFromRight (64));
            cuesSummary.setBounds (line.withTrimmedRight (6));
            if (cuesNote) { p.removeFromTop (4); cuesStatus.setBounds (p.removeFromTop (18)); }
        }
    }
    {
        // the outputs: what the two folded panels leave, so a mixer's many outputs fit
        auto p = metersPanel.reduced (pad, 10);
        auto head = p.removeFromTop (28);
        limiterOn.setBounds (head.removeFromRight (96));
        metersHeading.setBounds (head);
        // the lights' brightness first, then the sound: its volume right over the outputs it sets
        auto line = p.removeFromTop (20);
        lightsText.setBounds (line.removeFromRight (80));
        lightsLabel.setBounds (line);
        lights.setBounds (p.removeFromTop (22));
        p.removeFromTop (10);
        line = p.removeFromTop (20);
        volumeText.setBounds (line.removeFromRight (80));
        volumeLabel.setBounds (line);
        volume.setBounds (p.removeFromTop (22));
        p.removeFromTop (8);
        // the drums played live, then the outputs they go to
        drumLine->setBounds (p.removeFromTop (drumLine->wantedHeight()));
        p.removeFromTop (8);
        meters->setBounds (p);
        // no interface: the way to pick one, under the two lines that say so
        metersSetup.setVisible (shownOutputCount (session) == 0 && there);
        metersSetup.setBounds (p.getX(), p.getY() + 44, 130, 30);
    }
    if (sheet != nullptr && sheet->getParentComponent() == this) sheet->setBounds (getLocalBounds());
}

bool SetPage::keyPressed (const juce::KeyPress& k)
{
    if (sheet != nullptr) return false;
    const auto mods = k.getModifiers();
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) k.getKeyCode());
    if (mods.isCommandDown() && c == 'z') { if (mods.isShiftDown()) session.redo(); else session.undo(); return true; }
    // Alt + Up / Down: the selected song one place up or down in the set
    if (mods.isAltDown() && ! mods.isCommandDown() && ! mods.isCtrlDown() && (k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::downKey)))
    {
        moveSong (selectedSong, selectedSong + (k.isKeyCode (juce::KeyPress::upKey) ? -1 : 1));
        return true;
    }
    if (mods.isAnyModifierKeyDown()) return false;
    // on the Set tab the arrows walk the songs too. While the set plays they only say which song's tracks are
    // shown: a key brushed mid-show mustn't make the set jump
    const int step = k.isKeyCode (juce::KeyPress::upKey) || k.isKeyCode (juce::KeyPress::leftKey) ? -1
                   : k.isKeyCode (juce::KeyPress::downKey) || k.isKeyCode (juce::KeyPress::rightKey) ? 1 : 0;
    if (step == 0) return false;
    if (session.isPlaying())
    {
        followedSong = session.currentSong();   // (the list stays on the song looked at until the next song starts)
        selectSong (juce::jlimit (0, juce::jmax (0, (int) songsOf (session.set()).size() - 1), selectedSong + step));
        return true;
    }
    session.stepSong (step);
    selectedSong = juce::jmax (0, session.currentSong());
    refresh();
    return true;
}

bool SetPage::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (sheet != nullptr) return false;
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("hedronset;rpp;wav;aif;aiff;flac;mp3;ogg")) return true;
    return files.size() == 1 && setInFolder (juce::File (files[0])) != juce::File();   // a set folder (Save as makes them)
}

int SetPage::songUnder (int x, int y) const
{
    if (emptyShown || ! songView.getBounds().contains (x, y)) return -1;
    return songList->rowAt (songList->getLocalPoint (this, juce::Point<int> (x, y)));
}

int SetPage::trackUnder (int x, int y) const
{
    if (emptyShown || ! trackView.getBounds().contains (x, y)) return -1;
    const auto at = trackHolder.getLocalPoint (this, juce::Point<int> (x, y));
    for (const auto& row : rows)
        if (row->getBounds().contains (at)) return row->track;
    return -1;
}

void SetPage::fileDragMove (const juce::StringArray& files, int x, int y)
{
    songList->setDropTarget (AppSession::audioFilesIn (files).isEmpty() ? -1 : songUnder (x, y));
}

void SetPage::fileDragExit (const juce::StringArray&) { songList->setDropTarget (-1); }

void SetPage::filesDropped (const juce::StringArray& files, int x, int y)
{
    songList->setDropTarget (-1);
    for (const auto& path : files)
    {
        const juce::File f (path);
        if (f.hasFileExtension ("hedronset") || (f.isDirectory() && setInFolder (f) != juce::File()))   // (a set folder: the set in it)
        {
            session.askToSave ([this, f] { session.openSetFile (f); });
            return;
        }
        if (f.hasFileExtension ("rpp")) { session.askToSave ([this, f] { session.importReaperFile (f); }); return; }
    }
    // audio files: onto an audio track's row they go on that track (in the selected song), onto a song they are
    // more files for it, anywhere else they are a new song. What each file is gets asked, never guessed silently.
    const auto audio = AppSession::audioFilesIn (files);
    if (audio.isEmpty()) return;
    const auto songs = songsOf (session.set());
    const int track = trackUnder (x, y), song = songUnder (x, y);
    if (! songs.empty() && juce::isPositiveAndBelow (track, (int) session.set().tracks.size()))
    {
        if (session.set().tracks[(size_t) track].kind == SetTrack::Kind::Audio)
            for (const auto& f : audio) session.addFileToTrack (f, track, selectedSong);
        else
            session.offerFiles (audio, selectedSong);
        return;
    }
    session.offerFiles (audio, song);
}

//==============================================================================
void SetPage::showFileMenu()
{
    juce::PopupMenu menu;
    const auto recents = session.settings.recentSets();
    menu.addItem (1, "New set");
    menu.addItem (2, "Open set...");
    // the sets open last, right here (no menu inside the menu): the five newest
    if (! recents.isEmpty()) menu.addSectionHeader ("Open again");
    for (int i = 0; i < juce::jmin (5, recents.size()); ++i)
        menu.addItem (100 + i, juce::File (recents[i]).getFileNameWithoutExtension() + "   (" + juce::File (recents[i]).getParentDirectory().getFileName() + ")",
                      juce::File (recents[i]).existsAsFile());
    menu.addSeparator();
    menu.addItem (3, "Save");
    menu.addItem (4, "Save as...", ! session.collecting());                    // a folder with the set and its files
    menu.addItem (12, "Save the set file only...");                          // the .hedronset alone
    menu.addItem (13, "Save as a zip to share...", ! session.collecting());
    if (session.collecting()) menu.addItem (14, "Stop saving (" + session.collectLine() + ")");
    menu.addSeparator();
    menu.addItem (5, "Open your REAPER set...");
    menu.addItem (6, "What came over from REAPER", session.lastReport.isNotEmpty());
    menu.addItem (11, "Save as a REAPER project...");
    menu.addSeparator();
    // (+ Song, + Track and Find missing files are buttons on the page: not here a second time)
    menu.addItem (10, "Line up the original songs and drums with the click", session.hasOriginalSongs() && ! session.lineUpRunning());
    menu.addSeparator();
    addShelfItems (menu);
    menu.addSeparator();
    menu.addItem (18, "Drum triggers...");
    menu.addItem (15, "Record... (what to record here)");
    menu.addItem (16, "Recordings...");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fileButton), [this, recents] (int result)
    {
        switch (result)
        {
            case 1: session.newSet(); break;
            case 2: session.openSet(); break;
            case 3: session.save(); break;
            case 4: session.saveAs(); break;
            case 12: session.saveSetFileOnly(); break;
            case 13: session.saveAsZip(); break;
            case 14: session.stopCollect(); break;
            case 5: session.openReaperProject(); break;
            case 6: open (makeReportSheet (session)); break;
            case 11: open (makeRppExportSheet (session)); break;
            case 15: open (makeRecordSheet (session, "record")); break;
            case 18: open (makeDrumSheet (session)); break;
            case 16: open (makeRecordSheet (session, "takes")); break;
            case 10: session.lineUpWithClick(); break;
            default:
                if (shelfPicked (result)) break;
                if (result >= 100 && result - 100 < recents.size())
                {
                    const juce::File f (recents[result - 100]);
                    session.askToSave ([this, f] { session.openSetFile (f); });
                }
                break;
        }
    });
}

void SetPage::showVoiceMenu()
{
    if (! session.voicesReady())
    {
        // still asking the computer for its voices (on a thread): the menu opens by itself when they're there
        voiceMenuWanted = true;
        cuesVoice.setButtonText ("Reading...");
        session.readVoices();
        return;
    }
    voiceMenuWanted = false;
    cuesVoice.setButtonText ("Voice...");
    const auto voices = session.voices();
    const auto current = session.settings.voice();
    juce::PopupMenu menu;
    menu.addItem (1, "The computer's default voice", true, current.isEmpty());
    if (! voices.isEmpty()) menu.addSeparator();
    for (int i = 0; i < voices.size(); ++i) menu.addItem (10 + i, voices[i], true, voices[i] == current);
    if (voices.isEmpty())
    {
        menu.addSeparator();
        menu.addItem (2, "(this computer lists no other voices)", false);
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (cuesVoice).withMaximumNumColumns (3), [this, voices] (int result)
    {
        if (result == 0 || result == 2) return;
        session.settings.setVoice (result == 1 ? juce::String() : voices[result - 10]);
        session.voiceProblem.clear();
        session.edit ("Voice", [] (ShowSet&) {});   // the player looks in the new voice's folder, the missing files get made
        session.makeVoices();                       // (on their own thread; "Making the voice files..." shows meanwhile)
        refresh();
    });
}

void SetPage::addShelfItems (juce::PopupMenu& menu)
{
    const auto& set = session.set();
    const bool still = ! session.isPlaying();
    const auto songs = songsOf (set);
    const int after = juce::jlimit (-1, (int) songs.size() - 1, selectedSong);
    menu.addSectionHeader (set.shelf.empty() ? juce::String ("Shelf: no songs on it (right-click a song > Put on the shelf)")
                                             : "Shelf: songs not played for now");
    for (int i = 0; i < (int) set.shelf.size() && i < 100; ++i)
    {
        const auto sh = songsOf (set.shelf[(size_t) i]);
        const auto name = sh.empty() ? juce::String ("(no name)") : sh[0].name;
        juce::PopupMenu one;
        one.addItem (2000 + i * 10, "Put back at the end of the set", still);
        if (after >= 0 && after < (int) songs.size() - 1)
            one.addItem (2001 + i * 10, "Put back after \"" + songs[(size_t) after].name + "\"", still);
        one.addItem (2002 + i * 10, "Put back at the start of the set", still && ! songs.empty());
        one.addSeparator();
        one.addItem (2003 + i * 10, "Export as a song file...", ! session.collecting());
        one.addItem (2004 + i * 10, "Take it off the shelf...");
        menu.addSubMenu (name, one);
    }
    menu.addSeparator();
    menu.addItem (3000, "Import a song file...", still);
    menu.addItem (3001, "Songs from another set...", still);
}

bool SetPage::shelfPicked (int id)
{
    if (id == 3000) { session.importSongFile(); return true; }
    if (id == 3001) { session.songsFromAnotherSet(); return true; }
    if (id < 2000 || id >= 3000) return false;
    const int i = (id - 2000) / 10, what = (id - 2000) % 10;
    const int n = (int) songsOf (session.set()).size();
    if (what == 0) session.putBackFromShelf (i, n);
    if (what == 1) { if (session.putBackFromShelf (i, selectedSong + 1)) selectSong (selectedSong + 1); }
    if (what == 2) session.putBackFromShelf (i, 0);
    if (what == 3) session.exportSong (-1, i);
    if (what == 4) session.dropFromShelf (i);
    return true;
}

void SetPage::songMenu (int song)
{
    const auto songs = songsOf (session.set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return;
    const auto info = songs[(size_t) song];
    juce::PopupMenu menu;
    const int last = (int) songs.size() - 1;
    const bool still = ! session.isPlaying();
    menu.addItem (1, "Play from the start");
    menu.addItem (4, "Song settings...  (name, tempo, count-in)");
    menu.addItem (27, "Levels...  (this song's tracks, match loudness)");
    menu.addItem (24, "Add audio files to this song...");
    menu.addItem (2, "Rename...");
    // after the song: the set waits for PLAY at the next song's start, or goes on into it (decision 12)
    const int number = session.set().markers[(size_t) info.marker].number;
    const auto* options = session.set().findOptions (number);
    const bool goesOn = options != nullptr && options->goOn;
    const bool leftOut = options != nullptr && options->notTonight;
    menu.addSeparator();
    // left out for tonight without taking it out of the set
    menu.addItem (22, leftOut ? "Play it tonight" : "Not tonight  (it stays in the set, PLAY passes over it)");
    menu.addItem (25, "Put on the shelf  (out of the set for now, kept with everything that's its)", still);
    menu.addItem (26, "Export as a song file...", ! session.collecting());
    if (session.hasOriginalSongs ({ song }))
        menu.addItem (23, "Line up the original song and drums with the click", ! session.lineUpRunning());
    if (song < (int) songs.size() - 1)
    {
        menu.addSeparator();
        menu.addSectionHeader ("Then: " + juce::String (goesOn ? "goes on into \"" : "waits for PLAY before \"") + songs[(size_t) song + 1].name + "\"");
        menu.addItem (20, "Wait for PLAY", true, ! goesOn);
        menu.addItem (21, "Go on into the next song", true, goesOn);
    }
    menu.addSeparator();
    menu.addSectionHeader (still ? "Its place in the set" : "Its place in the set (stop the set first)");
    menu.addItem (10, "Move up", still && song > 0);
    menu.addItem (11, "Move down", still && song < last);
    menu.addItem (12, "Move to the start of the set", still && song > 0);
    menu.addItem (13, "Move to the end of the set", still && song < last);
    menu.addSeparator();
    menu.addItem (3, "Take \"" + info.name + "\" out of the set");
    menu.showMenuAsync ({}, [this, song, info, last, number, goesOn, leftOut] (int result)
    {
        if (result == 1) session.goToSong (song, true);
        if (result == 22)
            session.edit (leftOut ? "Play it tonight" : "Not tonight", [number, leftOut] (ShowSet& set) { set.optionsFor (number).notTonight = ! leftOut; });
        if (result == 4) open (makeSongSheet (session, song));
        if (result == 27) open (makeSongLevelsSheet (session, song));
        if (result == 25) session.shelveSong (song);
        if (result == 26) session.exportSong (song);
        if (result == 24) session.addFilesToSong (song);
        if (result == 23) session.lineUpWithClick ({ song });
        if ((result == 20 && goesOn) || (result == 21 && ! goesOn))
            session.edit (result == 21 ? "Go on into the next song" : "Wait for PLAY", [number, result] (ShowSet& set) { set.optionsFor (number).goOn = result == 21; });
        if (result == 10) moveSong (song, song - 1);
        if (result == 11) moveSong (song, song + 1);
        if (result == 12) moveSong (song, 0);
        if (result == 13) moveSong (song, last);
        if (result == 3)
        {
            // found again by where it starts and its name (the list may have changed while the menu was open);
            // its lights go with it (else they'd stay in the light show's list as a song the set doesn't have)
            const auto now = songsOf (session.set());
            for (int k = 0; k < (int) now.size(); ++k)
                if (std::abs (now[(size_t) k].start - info.start) < 1.0e-6 && now[(size_t) k].name == info.name) { session.takeSongOut (k); break; }
        }
        if (result != 2) return;
        auto* box = new juce::AlertWindow ("Rename the song", "The spoken cue says this name.", juce::MessageBoxIconType::NoIcon);
        box->addTextEditor ("name", info.name);
        box->addButton ("Rename", 1, juce::KeyPress (juce::KeyPress::returnKey));
        box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        box->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<SetPage> (this), box, info] (int r)
        {
            const auto name = box->getTextEditorContents ("name").trim();
            if (safe == nullptr || r != 1 || name.isEmpty()) return;
            safe->session.edit ("Rename song", [&] (ShowSet& set) { if (juce::isPositiveAndBelow (info.marker, (int) set.markers.size())) set.markers[(size_t) info.marker].name = name; });
        }), true);
    });
}

void SetPage::trackMenu (int track)
{
    const auto& tracks = session.set().tracks;
    if (! juce::isPositiveAndBelow (track, (int) tracks.size())) return;
    const auto t = tracks[(size_t) track];
    juce::PopupMenu menu;
    menu.addSectionHeader (t.name);
    menu.addItem (1, "Rename");
    menu.addItem (2, "Delete this track...", t.kind != SetTrack::Kind::Hedron && ! session.isPlaying());
    menu.showMenuAsync ({}, [this, track, t] (int result)
    {
        if (result == 1)
            for (auto& row : rows) if (row->track == track) row->rename();
        if (result != 2) return;
        auto remove = [this, track, name = t.name]
        {
            session.edit ("Delete track", [&] (ShowSet& set)
            {
                if (juce::isPositiveAndBelow (track, (int) set.tracks.size()) && set.tracks[(size_t) track].name == name) set.tracks.erase (set.tracks.begin() + track);
            });
            tracksSeen.clear();
            refresh();
        };
        const auto inside = t.clips.size() + t.midiItems.size();
        if (inside == 0) { remove(); return; }
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("Delete the track \"" + t.name + "\"?")
                                          .withMessage (juce::String (t.kind == SetTrack::Kind::Midi ? "Its changes go with it, in every song." : "Its sounds go with it, in every song (the audio files stay on the disk).")
                                                        + " Undo (Cmd/Ctrl+Z) brings it back.")
                                          .withButton ("Delete the track", 1).withButton ("Cancel", 0),
                                      [remove] (int r) { if (r == 1) remove(); });
    });
}

//==============================================================================
TransportBar::TransportBar (AppSession& s) : session (s)
{
    playButton.setTooltip ("Plays the set from where it is, or pauses it (Space): PLAY goes on from there. << Song goes back to the song's start.");
    playButton.onClick = [this] { session.togglePause(); };
    prevButton.onClick = [this] { session.stepSong (-1); };
    nextButton.onClick = [this] { session.stepSong (+1); };
    prevButton.setTooltip ("To the start of this song, then the song before (Left, Page Up).");
    nextButton.setTooltip ("The next song (Right, Page Down).");
    time.setJustificationType (juce::Justification::centredRight);
    hint.setJustificationType (juce::Justification::centredRight);
    hint.setMinimumHorizontalScale (0.7f);
    hint.setText (idleHint, juce::dontSendNotification);
    // (REC is switched in Stage mode or with the foot switch; here only the lamp that says a take is going)
    recLamp.setTitle ("Recording lamp");
    recLamp.setBorderSize ({ 1, 24, 1, 4 });
    recLamp.setJustificationType (juce::Justification::centredLeft);
    recLamp.setMinimumHorizontalScale (0.8f);
    recLamp.setMouseClickGrabsKeyboardFocus (false);   // a click on it leaves the keys where they were (F12 to Stage mode)
    addChildComponent (recLamp);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &playButton, &prevButton, &nextButton, &time, &song, &bar, &hint }) addAndMakeVisible (*c);
    stopSaving.setTooltip ("Stops saving the set as a folder: what was copied is removed again, the set stays as it was.");
    stopSaving.onClick = [this] { session.stopCollect(); };
    stopSaving.setWantsKeyboardFocus (false);
    addChildComponent (stopSaving);
    // a click on them leaves the keyboard where it was: Space and Page Up / Down go on working after Song >>
    for (auto* b : { &playButton, &prevButton, &nextButton }) { b->setWantsKeyboardFocus (false); b->setMouseClickGrabsKeyboardFocus (false); }
    restyle();
    startTimerHz (20);
}

void TransportBar::restyle()
{
    themeShown = (int) themeRef();
    playButton.setColour (juce::TextButton::buttonColourId, session.isPlaying() ? colours::hot : colours::accent);   // STOP: orange, as in Stage mode
    playButton.setColour (juce::TextButton::textColourOffId, colours::ink);
    for (auto* b : { &prevButton, &nextButton })
        for (auto id : { juce::TextButton::buttonColourId, juce::TextButton::textColourOffId, juce::TextButton::textColourOnId })
            b->removeColour (id);   // the look's own, for this theme
    time.setFont (fonts::display (40.0f));
    time.setColour (juce::Label::textColourId, colours::bright);
    song.setFont (fonts::display (30.0f));
    song.setColour (juce::Label::textColourId, colours::text);
    bar.setFont (fonts::mono (15.0f));
    bar.setColour (juce::Label::textColourId, colours::dim);
    hint.setFont (fonts::mono (13.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    troubleShown = "\x01";   // the trouble line and everything else are set again on the next tick
    recShown = "\x01";
    shown.clear();
    for (auto* c : getChildren()) c->repaint();
    repaint();
}

void TransportBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);
    g.setColour (colours::text.withAlpha (0.7f));
    g.fillRect (0, 0, getWidth(), 1);
}

void TransportBar::resized()
{
    auto r = getLocalBounds().reduced (14, 7);
    playButton.setBounds (r.removeFromLeft (120));
    r.removeFromLeft (10);
    prevButton.setBounds (r.removeFromLeft (84).reduced (0, 3));
    r.removeFromLeft (6);
    nextButton.setBounds (r.removeFromLeft (84).reduced (0, 3));
    r.removeFromLeft (6);
    time.setBounds (r.removeFromLeft (120));
    r.removeFromLeft (16);
    auto right = r.removeFromRight (juce::jmin (430, r.getWidth() / 2));
    if (stopSaving.isVisible()) stopSaving.setBounds (right.removeFromRight (110).reduced (0, 6));
    if (recLamp.isVisible()) { recLamp.setBounds (right.removeFromLeft (140)); right.removeFromLeft (6); }
    hint.setBounds (right);
    bar.setBounds (r.removeFromRight (190));
    song.setBounds (r);
}

void TransportBar::timerCallback()
{
    if (themeShown != (int) themeRef()) restyle();
    session.keysChanged();   // a hold pad's key let go while another window had the keyboard
    const bool playing = session.isPlaying();
    const double pos = session.position();
    const auto songs = songsOf (session.set());
    const int current = songAt (songs, pos);
    juce::String songText = "-", barLine;
    if (current >= 0)
    {
        const auto& s = songs[(size_t) current];
        songText = juce::String (current + 1) + "  " + s.name;
        const auto& tempo = session.set().tempo;
        barLine = "bar " + barText (tempo, s.start, pos) + "    " + juce::String (tempo.bpmAt (pos), 1) + " bpm";
    }
    // no sound is the one thing PLAY can't show by itself: say it here, on every tab
    juce::String trouble;
    auto& e = session.engine;
    const auto wanted = e.wantedDevice();
    if (! e.soundRunning())
        trouble = wanted.isNotEmpty() ? "NO SOUND: \"" + wanted + "\" isn't there" : juce::String ("NO SOUND: no audio interface is open (Setup)");
    else if (! e.onWantedDevice())
        trouble = "\"" + wanted + "\" isn't there: the sound comes out of \"" + e.deviceName() + "\"";
    else if (const auto away = session.placeAway(); away.isNotEmpty())
        trouble = away;
    // Save as copying the set's files (and for a few seconds after, what came of it): here, on every tab
    auto saving = session.collectLine();
    if (session.collecting() != stopSaving.isVisible()) { stopSaving.setVisible (session.collecting()); resized(); }
    // recording: the lamp says how it stands (on every tab: nobody forgets a take is going), the line on the right the
    // disk and dropouts (unless trouble)
    const auto rec = session.recState();
    const auto recText = rec == AppSession::Rec::Off ? juce::String() : session.recText();
    const auto recDetail = rec != AppSession::Rec::Off ? session.recDetail() : juce::String();
    if (recText != recShown)
    {
        recShown = recText;
        const bool was = recLamp.isVisible();
        recLamp.setText (recText, juce::dontSendNotification);
        recLamp.lit = rec == AppSession::Rec::Recording;
        recLamp.setFont (fonts::mono (17.0f));
        recLamp.setColour (juce::Label::textColourId, recLamp.lit ? colours::bad : colours::bad.withAlpha (0.75f));
        recLamp.setTooltip (rec == AppSession::Rec::Recording ? "A take is recording. It ends in Stage mode (REC, or the R key) or with the foot switch's Record."
                                                               : "REC is ready: PLAY starts recording. Off in Stage mode (REC, or the R key) or with the foot switch's Record.");
        recLamp.setVisible (rec != AppSession::Rec::Off);
        if (was != recLamp.isVisible()) resized();
        recLamp.repaint();
    }
    if (saving.isEmpty() && recDetail.isNotEmpty()) saving = (rec == AppSession::Rec::Recording ? "Recording: " : "REC ready: ") + recDetail;
    // all well: the slot says what comes next (the song after this one, and when), instead of standing empty
    juce::String nextLine;
    if (trouble.isEmpty() && saving.isEmpty() && current >= 0)
    {
        const auto v = session.stageView();
        if (v.next >= 0)
            nextLine = "Next: " + juce::String (v.next + 1) + "  " + v.nextName
                       + (! playing ? juce::String() : v.nextWaits ? juce::String ("  (waits for PLAY)") : "  in " + timeText (v.nextIn));
        else
            nextLine = "Last song of the set";
    }
    const auto state = juce::String ((int) playing) + timeText (pos) + songText + barLine + trouble + saving + nextLine;
    if (state == shown) return;
    shown = state;
    if (trouble + saving + nextLine != troubleShown)
    {
        troubleShown = trouble + saving + nextLine;
        hint.setText (trouble.isNotEmpty() ? trouble : saving.isNotEmpty() ? saving : nextLine.isNotEmpty() ? nextLine : idleHint, juce::dontSendNotification);
        hint.setFont (fonts::mono (trouble.isNotEmpty() || nextLine.isNotEmpty() ? 16.0f : 13.0f));
        hint.setColour (juce::Label::textColourId, trouble.isNotEmpty() ? colours::ink : saving.startsWith ("Recording") || saving.startsWith ("REC") ? colours::bad
                                                   : saving.isNotEmpty() || nextLine.isNotEmpty() ? colours::text : colours::dim);
        hint.setColour (juce::Label::backgroundColourId, trouble.isNotEmpty() ? colours::bad : juce::Colours::transparentBlack);
        markFault (hint, trouble.isNotEmpty());
        hint.setJustificationType (trouble.isNotEmpty() ? juce::Justification::centred : juce::Justification::centredRight);
        hint.setTitle (trouble.isNotEmpty() ? "Sound trouble" : nextLine.isNotEmpty() ? "Next song" : "Transport hint");
        hint.setTooltip (trouble.isNotEmpty() ? "Is the interface plugged in and switched on? Hedron goes back to it by itself when it's there. "
                                                "The lights keep running meanwhile. GIG CHECK on the Set tab says more; Setup picks another interface."
                                              : nextLine.isNotEmpty() ? idleHint : juce::String());
    }
    playButton.setButtonText (playing ? "STOP" : "PLAY");
    playButton.setColour (juce::TextButton::buttonColourId, playing ? colours::hot : colours::accent);
    time.setText (timeText (pos), juce::dontSendNotification);
    song.setText (songText, juce::dontSendNotification);
    bar.setText (barLine, juce::dontSendNotification);
}

} // namespace sl::app
