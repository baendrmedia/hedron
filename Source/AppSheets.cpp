#include "FilePick.h"
#include "AppSheets.h"
#include "NetDmx.h"
#include "AudioOverview.h"
#include "RppExport.h"
#include "SongLevels.h"

#include <algorithm>
#include <cmath>

namespace sl::app
{

using namespace sl::ui;

//==============================================================================
Sheet::Sheet (const juce::String& t, int w, int h) : wantW (w), wantH (h)
{
    styleHeading (title, t);
    addAndMakeVisible (title);
    closeButton.onClick = [this] { close(); };
    addAndMakeVisible (closeButton);
    setWantsKeyboardFocus (true);
}

void Sheet::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg.withAlpha (0.86f));
    paintPanel (g, panel);
}

void Sheet::resized()
{
    panel = getLocalBounds().reduced (10).withSizeKeepingCentre (juce::jmin (wantW, getWidth() - 20), juce::jmin (wantH, getHeight() - 20));
    auto r = panel.reduced (18, 14);
    auto top = r.removeFromTop (30);
    closeButton.setBounds (top.removeFromRight (closeWidth).withSizeKeepingCentre (closeWidth, 26));
    title.setBounds (top);
    r.removeFromTop (8);
    layout (r);
}

bool Sheet::keyPressed (const juce::KeyPress& k)
{
    if (k.isKeyCode (juce::KeyPress::escapeKey)) { close(); return true; }
    return true;   // the keys stay here: Space mustn't start the set from under a sheet
}

void styleBody (juce::Label& l, const juce::String& text, bool dim)
{
    l.setText (text, juce::dontSendNotification);
    l.setFont (fonts::mono (15.0f));
    l.setColour (juce::Label::textColourId, dim ? colours::dim : colours::text);
    l.setJustificationType (juce::Justification::topLeft);
    l.setMinimumHorizontalScale (1.0f);
}

void fillOutputPicker (juce::ComboBox& box, const OutputNames& names, int numChannels, const std::vector<TrackOutput>& current)
{
    box.clear (juce::dontSendNotification);
    box.addItem ("Off (not played)", 1);
    const auto choices = outputChoices (names, numChannels);
    int selected = current.empty() ? 1 : 0;
    bool heading = false;
    for (size_t i = 0; i < choices.size(); ++i)
    {
        if (choices[i].single && ! heading) { box.addSectionHeading ("Single outputs"); heading = true; }
        box.addItem (choices[i].label, 100 + (int) i);
        if (current.size() == 1 && current[0].channel == choices[i].channel && current[0].mono == choices[i].mono) selected = 100 + (int) i;
    }
    if (selected == 0)
    {
        // several outputs, or one this interface doesn't have: shown as it is, and kept until something else is picked
        box.addSeparator();
        box.addItem (routeLabel (names, numChannels, current), 2);
        selected = 2;
    }
    box.setSelectedId (selected, juce::dontSendNotification);
}

std::optional<std::vector<TrackOutput>> pickedOutputs (const juce::ComboBox& box, const OutputNames& names, int numChannels)
{
    const int id = box.getSelectedId();
    if (id == 1) return std::vector<TrackOutput> {};
    const auto choices = outputChoices (names, numChannels);
    if (id >= 100 && id - 100 < (int) choices.size())
        return std::vector<TrackOutput> { TrackOutput { choices[(size_t) (id - 100)].channel, choices[(size_t) (id - 100)].mono, 1.0f } };
    return {};
}

namespace
{

const char* roleHint (Role r)
{
    switch (r)
    {
        case Role::Song:    return "the backing tracks";
        case Role::Samples: return "speeches, bells, effects, the sample pads";
        case Role::Click:   return "the metronome and click tracks";
        case Role::Cues:    return "spoken cues and the guide track";
        case Role::Other:   return "anything else";
        case Role::Original: return "the song as recorded: to program the lights to, not played at shows";
    }
    return "";
}

void styleField (juce::TextEditor& e, const juce::String& placeholder = {})
{
    e.setFont (fonts::mono (15.0f));
    e.setTextToShowWhenEmpty (placeholder, colours::dim.withAlpha (0.6f));
    e.setSelectAllWhenFocused (true);
}

void styleSmall (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setFont (fonts::mono (14.0f));
    l.setColour (juce::Label::textColourId, colours::dim);
}

//==============================================================================
// Picking a device right where it's asked for (a gig check line, a pad's sheet)

/** The MIDI inputs the sample pads listen to: tick the ones that fire pads. */
void pickPadInputs (AppSession& session, juce::Component& target)
{
    const auto connected = session.engine.midiInputs();
    const auto chosen = session.engine.padInputs();
    juce::StringArray rows = connected;
    for (const auto& c : chosen) if (matchMidiDevice (connected, c) < 0) rows.add (c);   // chosen, not plugged in now
    juce::PopupMenu menu;
    menu.addSectionHeader ("The sample pads listen to");
    for (int i = 0; i < rows.size(); ++i)
    {
        const bool there = i < connected.size();
        bool ticked = false;
        for (const auto& c : chosen) ticked = ticked || (there ? matchMidiDevice (connected, c) == i : c == rows[i]);
        menu.addItem (10 + i, rows[i] + (there ? "" : "  (not connected)"), true, ticked);
    }
    if (rows.isEmpty()) menu.addItem (2, "(no MIDI input is connected)", false);
    menu.addSeparator();
    menu.addItem (1, "None (pads by click and key only)", true, chosen.isEmpty());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&session, rows, connected, chosen] (int result)
    {
        if (result == 1) { session.engine.setPadInputs ({}); return; }
        if (result < 10 || result - 10 >= rows.size()) return;
        const auto name = rows[result - 10];
        juce::StringArray now;
        bool was = false;
        for (const auto& c : chosen)
        {
            const bool same = c == name || (matchMidiDevice (connected, c) >= 0 && matchMidiDevice (connected, c) == connected.indexOf (name));
            was = was || same;
            if (! same) now.add (c);
        }
        if (! was) now.add (name);
        session.engine.setPadInputs (now);
    });
}

/** The device a MIDI track sends to. */
void pickTrackDevice (AppSession& session, int track, juce::Component& target)
{
    const auto outs = session.engine.midiOutputs();
    juce::String current, trackName;
    if (juce::isPositiveAndBelow (track, (int) session.set().tracks.size()))
    {
        current = session.set().tracks[(size_t) track].midiDevice;
        trackName = session.set().tracks[(size_t) track].name;
    }
    juce::PopupMenu menu;
    menu.addSectionHeader ("\"" + trackName + "\" sends to");
    const int at = matchMidiDevice (outs, current);
    for (int i = 0; i < outs.size(); ++i) menu.addItem (10 + i, outs[i], true, i == at);
    if (outs.isEmpty()) menu.addItem (2, "(no MIDI device is connected: plug it in and switch it on)", false);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&session, outs, track] (int result)
    {
        if (result < 10 || result - 10 >= outs.size()) return;
        const auto name = outs[result - 10];
        session.edit ("MIDI device", [&] (ShowSet& set) { if (juce::isPositiveAndBelow (track, (int) set.tracks.size())) set.tracks[(size_t) track].midiDevice = name; });
    });
}

/** Where the lights' data goes: a MIDI device (the DoReMiDi box) or an Open DMX cable. The same setting as OUT in
    the header and Setup's last step. */
void pickLightsDevice (AppSession& session, juce::Component& target)
{
    const auto midi = OutputThread::listDevices (OutputMode::MidiDevice);
    const auto dmx = OutputThread::listDevices (OutputMode::OpenDmx);
    const auto out = session.processor.readShow ([] (const Show& s) { return s.output; });
    const bool pluginOut = out.mode == OutputMode::MidiPluginOut;
    const int midiNow = pluginOut ? matchMidiDevice (midi, session.engine.lightsDevice())
                                  : out.mode == OutputMode::MidiDevice ? matchMidiDevice (midi, out.deviceName) : -1;
    juce::PopupMenu menu;
    menu.addSectionHeader ("MIDI device (the DoReMiDi box)");
    for (int i = 0; i < midi.size(); ++i) menu.addItem (100 + i, midi[i], true, i == midiNow);
    if (midi.isEmpty()) menu.addItem (2, "(none connected)", false);
    menu.addSectionHeader ("Open DMX cable");
    for (int i = 0; i < dmx.size(); ++i) menu.addItem (500 + i, dmx[i], true, out.mode == OutputMode::OpenDmx && dmx[i] == out.deviceName);
    if (dmx.isEmpty()) menu.addItem (3, "(none connected)", false);
    menu.addSectionHeader ("Enttec DMX USB Pro");
    for (int i = 0; i < dmx.size(); ++i) menu.addItem (700 + i, dmx[i], true, out.mode == OutputMode::UsbPro && dmx[i] == out.deviceName);
    if (dmx.isEmpty()) menu.addItem (6, "(none connected)", false);
    menu.addSectionHeader ("The network (a venue's lights)");
    menu.addItem (4, "Art-Net to every node", true, out.mode == OutputMode::ArtNet && out.deviceName.isEmpty());
    menu.addItem (5, "sACN to every receiver", true, out.mode == OutputMode::Sacn && out.deviceName.isEmpty());
    menu.addSeparator();
    menu.addItem (1, "Off (no lights)", true, out.mode == OutputMode::Off);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&session, midi, dmx, pluginOut] (int result)
    {
        if (result >= 100 && result - 100 < midi.size() && pluginOut)
        {
            session.engine.setLightsDevice (midi[result - 100]);   // the show from REAPER stays as it is; the app sends its MIDI there
            return;
        }
        OutputMode mode = OutputMode::Off;
        juce::String name;
        if (result >= 100 && result - 100 < midi.size()) { mode = OutputMode::MidiDevice; name = midi[result - 100]; }
        else if (result >= 500 && result - 500 < dmx.size()) { mode = OutputMode::OpenDmx; name = dmx[result - 500]; }
        else if (result >= 700 && result - 700 < dmx.size()) { mode = OutputMode::UsbPro; name = dmx[result - 700]; }
        else if (result == 4) mode = OutputMode::ArtNet;
        else if (result == 5) mode = OutputMode::Sacn;
        else if (result != 1) return;
        session.processor.editShow ([&] (Show& s) { s.output.mode = mode; s.output.deviceName = name; });
        session.processor.applyOutputSettings();
    });
}

/** Where are we playing? The places as a menu (a gig check line, the bar for an interface that was plugged in). */
void pickPlace (AppSession& session, juce::Component& target, std::function<void (const juce::String&)> picked = {})
{
    const auto all = session.layouts();
    const int now = session.placeChosen() ? session.layoutIndex() : -1;
    const int outs = session.engine.numOutputs();
    juce::PopupMenu menu;
    menu.addSectionHeader ("Where are we playing?");
    for (size_t i = 0; i < all.size(); ++i)
    {
        const int needs = outputsNeeded (all[i]);
        menu.addItem (10 + (int) i, all[i].name + (picked == nullptr && outs > 0 && needs > outs ? "  (needs " + juce::String (needs) + " outputs)" : juce::String()), true, (int) i == now);
    }
    menu.addSeparator();
    menu.addItem (1, "+ New place...");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [&session, all, picked] (int result)
    {
        juce::String name;
        if (result == 1) name = session.newPlace();
        else if (result >= 10 && result - 10 < (int) all.size()) name = all[(size_t) (result - 10)].name;
        else return;
        if (picked) picked (name);
        else session.chooseLayout (name);
    });
}

//==============================================================================
/** What the outputs are called (from the place editor: Name the outputs...). */
class StepNames : public juce::Component
{
public:
    explicit StepNames (AppSession& s) : session (s)
    {
        styleBody (intro, "Give the outputs the names you use: PA, In-ears, Click, Monitor... Hedron shows these names everywhere instead of "
                          "numbers. Two outputs are a stereo pair unless you tick \"two single outputs\" (a click on 3 and cues on 4, for example). "
                          "The names are kept for this interface on this computer.");
        addAndMakeVisible (intro);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        load();
    }

    void sessionChanged()
    {
        if (session.engine.deviceName() + juce::String (session.engine.numOutputs()) != seen) load();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        intro.setBounds (r.removeFromTop (64));
        view.setBounds (r);
        const int w = r.getWidth() - 12;
        list.setSize (w, (int) rows.size() * 38);
        int y = 0;
        for (auto& row : rows)
        {
            auto line = juce::Rectangle<int> (0, y, w, 38).withTrimmedBottom (8);
            y += 38;
            row->number.setBounds (line.removeFromLeft (58));
            row->test2.setBounds (line.removeFromRight (62));
            line.removeFromRight (4);
            row->test1.setBounds (line.removeFromRight (62));
            line.removeFromRight (10);
            row->split.setBounds (line.removeFromRight (190));
            line.removeFromRight (10);
            const bool split = row->split.getToggleState();
            row->name.setVisible (! split);
            row->left.setVisible (split);
            row->right.setVisible (split);
            row->name.setBounds (line);
            row->left.setBounds (line.removeFromLeft (line.getWidth() / 2).withTrimmedRight (4));
            row->right.setBounds (line);
        }
    }

private:
    struct Row
    {
        juce::Label number;
        juce::TextEditor name, left, right;
        juce::ToggleButton split { "two single outputs" };
        juce::TextButton test1, test2;
    };

    void load()
    {
        seen = session.engine.deviceName() + juce::String (session.engine.numOutputs());
        const auto names = session.outputNames();
        const int outs = juce::jmin (64, session.engine.numOutputs());
        rows.clear();
        for (int ch = 0; ch < outs; ch += 2)
        {
            auto row = std::make_unique<Row>();
            const bool pair = ch + 1 < outs;
            const auto* p = names.pair (ch);
            row->number.setText (pair ? juce::String (ch + 1) + "/" + juce::String (ch + 2) : juce::String (ch + 1), juce::dontSendNotification);
            row->number.setFont (fonts::display (24.0f));
            const auto pairText = row->number.getText();
            row->name.setTitle ("Name of " + pairText);
            row->left.setTitle ("Name of output " + juce::String (ch + 1));
            row->right.setTitle ("Name of output " + juce::String (ch + 2));
            row->split.setTitle ("Two single outputs " + pairText);
            styleField (row->name, ch == 0 ? "e.g. PA" : ch == 2 ? "e.g. In-ears" : "a name");
            styleField (row->left, "output " + juce::String (ch + 1) + ", e.g. Click");
            styleField (row->right, "output " + juce::String (ch + 2) + ", e.g. Cues");
            if (p != nullptr)
            {
                row->name.setText (p->name, false);
                row->left.setText (p->left, false);
                row->right.setText (p->right, false);
                row->split.setToggleState (p->split, juce::dontSendNotification);
            }
            row->split.setVisible (pair);
            row->test1.setButtonText ("Test " + juce::String (ch + 1));
            row->test2.setButtonText ("Test " + juce::String (ch + 2));
            row->test2.setVisible (pair);
            row->test1.onClick = [this, ch] { session.engine.testTone ({ ch, true, 1.0f }); };
            row->test2.onClick = [this, ch] { session.engine.testTone ({ ch + 1, true, 1.0f }); };
            for (auto* e : { &row->name, &row->left, &row->right }) e->onTextChange = [this] { commit(); };
            row->split.onClick = [this] { commit(); resized(); };
            for (juce::Component* c : std::initializer_list<juce::Component*> { &row->number, &row->name, &row->left, &row->right, &row->split, &row->test1, &row->test2 })
                list.addAndMakeVisible (*c);
            rows.push_back (std::move (row));
        }
        resized();
    }

    void commit()
    {
        OutputNames names;
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto& p = names.pairFor ((int) i * 2);
            p.name = rows[i]->name.getText().trim();
            p.left = rows[i]->left.getText().trim();
            p.right = rows[i]->right.getText().trim();
            p.split = rows[i]->split.getToggleState();
        }
        session.setOutputNames (names);
    }

    AppSession& session;
    juce::String seen;
    juce::Label intro;
    juce::Viewport view;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
};

//==============================================================================
/** Where each role goes, for the venue picked at the top. Used as a sheet of its own and as a setup step. */
class LayoutEditor : public juce::Component, private juce::Timer
{
public:
    explicit LayoutEditor (AppSession& s) : session (s)
    {
        styleBody (intro, "Every sound in the set has a role. Here you say which output each role goes to in this place. "
                          "Make one place per room you play in (rehearsal room, concert) and just pick it when you get there. "
                          "Test says the role on its output with the computer's voice: \"click\", \"cues\", \"song\", \"samples\".");
        addAndMakeVisible (intro);
        styleSectionLabel (whereLabel, "Place");
        addAndMakeVisible (whereLabel);
        where.setTitle ("Place");
        name.setTitle ("Place name");
        where.onChange = [this]
        {
            // another place: that's saying where we are (its interface is opened if it's there)
            current = juce::jmax (0, where.getSelectedItemIndex());
            if (! juce::isPositiveAndBelow (current, (int) layouts.size())) return;
            session.chooseLayout (layouts[(size_t) current].name);
            layouts = session.layouts();
            load();
        };
        addAndMakeVisible (where);
        styleSectionLabel (nameLabel, "Its name");
        addAndMakeVisible (nameLabel);
        styleField (name);
        name.onTextChange = [this]
        {
            if (! juce::isPositiveAndBelow (current, (int) layouts.size()) || name.getText().trim().isEmpty()) return;
            layouts[(size_t) current].name = name.getText().trim();
            where.changeItemText (where.getItemId (current), layouts[(size_t) current].name);
            commit();
            if (onPlaceChanged) onPlaceChanged();
        };
        addAndMakeVisible (name);
        newButton.onClick = [this]
        {
            auto copy = juce::isPositiveAndBelow (current, (int) layouts.size()) ? layouts[(size_t) current] : OutputLayout {};
            juce::String base = "New place", n = base;
            for (int i = 2; std::any_of (layouts.begin(), layouts.end(), [&n] (const OutputLayout& l) { return l.name == n; }); ++i) n = base + " " + juce::String (i);
            copy.name = n;
            copy.deviceType.clear();   // (which interface it plays on is found out when it's played there)
            copy.deviceName.clear();
            layouts.push_back (copy);
            current = (int) layouts.size() - 1;
            commit();
            load();
            name.grabKeyboardFocus();
        };
        newButton.setTooltip ("A new place, starting as a copy of this one.");
        addAndMakeVisible (newButton);
        deleteButton.onClick = [this]
        {
            if (layouts.size() < 2 || ! juce::isPositiveAndBelow (current, (int) layouts.size())) return;
            layouts.erase (layouts.begin() + current);
            current = juce::jmin (current, (int) layouts.size() - 1);
            commit();
            load();
        };
        addAndMakeVisible (deleteButton);
        styleDestructive (deleteButton);

        for (int r = 0; r < kRoles; ++r)
        {
            auto& row = rows[(size_t) r];
            row.name.setText (roleName ((Role) r), juce::dontSendNotification);
            row.name.setFont (fonts::display (24.0f));
            row.name.setMinimumHorizontalScale (0.7f);
            styleSmall (row.hint, roleHint ((Role) r));
            row.picker.setTitle (juce::String (roleName ((Role) r)) + " goes to");
            row.test.setTitle (juce::String ("Test ") + roleName ((Role) r));
            row.picker.onChange = [this, r]
            {
                if (! juce::isPositiveAndBelow (current, (int) layouts.size())) return;
                if (auto outs = pickedOutputs (rows[(size_t) r].picker, session.outputNames(), session.engine.numOutputs()))
                {
                    layouts[(size_t) current].outputs[(size_t) r] = *outs;
                    commit();
                }
            };
            row.test.onClick = [this, r] { speak (r); };
            row.test.setTooltip (juce::String ("Says \"") + roleWord ((Role) r) + "\" on this role's output, so whoever is at the desk hears which line is which.");
            addAndMakeVisible (row.name);
            addAndMakeVisible (row.hint);
            addAndMakeVisible (row.picker);
            addAndMakeVisible (row.test);
        }
        styleSmall (status, {});
        addAndMakeVisible (status);
        testAll.setTooltip ("Says each role on its output, one after the other: \"click\" ... \"cues\" ... \"song\" ... \"samples\".");
        testAll.onClick = [this]
        {
            if (isTimerRunning()) { stopTimer(); testAll.setButtonText ("Test all in turn"); return; }
            turn = -1;
            testAll.setButtonText ("Stop the test");
            timerCallback();
            startTimer (1700);
        };
        addAndMakeVisible (testAll);
        useInterface.setTooltip ("This place plays on the interface that's open now: picking the place opens it from then on.");
        useInterface.onClick = [this]
        {
            commit();
            session.rememberInterfaceHere (true);
            layouts = session.layouts();
            load();
        };
        addChildComponent (useInterface);
        namesButton.setTooltip ("Give the outputs the names you use (PA, In-ears, Click...): Hedron shows them everywhere instead of numbers.");
        namesButton.onClick = [this] { showNames (names == nullptr); };
        addAndMakeVisible (namesButton);
        recordButton.setTooltip ("REC: which of this interface's inputs are recorded here, and their names (Kick, Snare...).");
        recordButton.onClick = [this] { commit(); if (session.onShowRecord) session.onShowRecord ("record"); };
        addAndMakeVisible (recordButton);
        layouts = session.layouts();
        current = session.layoutIndex();
        load();
    }

    std::function<void()> onPlaceChanged;
    juce::String placeName() const { return juce::isPositiveAndBelow (current, (int) layouts.size()) ? layouts[(size_t) current].name : juce::String(); }

    void sessionChanged()
    {
        if (names != nullptr) names->sessionChanged();
        if (signature() != seen)
        {
            // (what the session knows of the places' interfaces is newer than this editor's copy)
            const auto now = session.layouts();
            for (auto& l : layouts)
                for (const auto& n : now)
                    if (n.name == l.name) { l.deviceType = n.deviceType; l.deviceName = n.deviceName; }
            load();
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        intro.setBounds (r.removeFromTop (62));
        r.removeFromTop (4);
        auto top = r.removeFromTop (20);
        whereLabel.setBounds (top.removeFromLeft (r.getWidth() / 2));
        nameLabel.setBounds (top);
        top = r.removeFromTop (30);
        auto left = top.removeFromLeft (r.getWidth() / 2).withTrimmedRight (10);
        where.setBounds (left);
        // + New place at the end, Delete apart from it
        newButton.setBounds (top.removeFromRight (120));
        top.removeFromRight (16);
        deleteButton.setBounds (top.removeFromRight (74));
        top.removeFromRight (6);
        name.setBounds (top);
        r.removeFromTop (12);
        if (names != nullptr)
        {
            auto bottom = r.removeFromBottom (30);
            namesButton.setBounds (bottom.removeFromLeft (230));
            r.removeFromBottom (6);
            names->setBounds (r);
            return;
        }
        for (auto& row : rows)
        {
            auto line = r.removeFromTop (38).withTrimmedBottom (6);
            row.name.setBounds (line.removeFromLeft (190));
            row.test.setBounds (line.removeFromRight (64));
            line.removeFromRight (8);
            row.picker.setBounds (line.removeFromRight (juce::jmin (270, line.getWidth() / 2)));
            row.hint.setBounds (line.withTrimmedRight (8));
        }
        auto bottom = r.removeFromBottom (30);
        namesButton.setBounds (bottom.removeFromLeft (190));
        bottom.removeFromLeft (8);
        testAll.setBounds (bottom.removeFromLeft (170));
        bottom.removeFromLeft (8);
        if (useInterface.isVisible()) useInterface.setBounds (bottom.removeFromRight (250));
        bottom.removeFromRight (8);
        recordButton.setBounds (bottom.removeFromRight (juce::jmin (200, juce::jmax (0, bottom.getWidth()))));
        status.setBounds (r.removeFromTop (44));
    }

private:
    juce::String signature()
    {
        juce::String sig = session.engine.deviceName() + "|" + juce::String (session.engine.numOutputs()) + "|" + juce::JSON::toString (session.outputNames().toVar(), true);
        for (const auto& l : session.layouts()) sig << "|" << l.name << ":" << l.deviceName;
        return sig;
    }

    void speak (int role)
    {
        if (juce::isPositiveAndBelow (current, (int) layouts.size()))
            session.speakRole ((Role) role, layouts[(size_t) current].outputs[(size_t) role]);
    }

    void timerCallback() override
    {
        // the next role that goes somewhere
        while (++turn < kRoles && (! juce::isPositiveAndBelow (current, (int) layouts.size()) || layouts[(size_t) current].outputs[(size_t) order[turn]].empty())) {}
        if (turn >= kRoles) { stopTimer(); testAll.setButtonText ("Test all in turn"); return; }
        speak ((int) order[turn]);
    }

    void showNames (bool on)
    {
        if (on)
        {
            names = std::make_unique<StepNames> (session);
            addAndMakeVisible (*names);
        }
        else
            names.reset();
        for (auto& row : rows)
            for (juce::Component* c : std::initializer_list<juce::Component*> { &row.name, &row.hint, &row.picker, &row.test }) c->setVisible (! on);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &status, &testAll, &recordButton }) c->setVisible (! on);
        namesButton.setButtonText (on ? "< Back to what goes where" : "Name the outputs...");
        if (! on) load();
        resized();
    }

    void load()
    {
        const auto outNames = session.outputNames();
        const int outs = session.engine.numOutputs();
        seen = signature();
        where.clear (juce::dontSendNotification);
        for (size_t i = 0; i < layouts.size(); ++i) where.addItem (layouts[i].name, (int) i + 1);
        current = juce::jlimit (0, juce::jmax (0, (int) layouts.size() - 1), current);
        where.setSelectedItemIndex (current, juce::dontSendNotification);
        if (! juce::isPositiveAndBelow (current, (int) layouts.size())) return;
        if (! name.hasKeyboardFocus (true)) name.setText (layouts[(size_t) current].name, juce::dontSendNotification);
        for (int r = 0; r < kRoles; ++r)
            fillOutputPicker (rows[(size_t) r].picker, outNames, outs, layouts[(size_t) current].outputs[(size_t) r]);
        deleteButton.setEnabled (layouts.size() > 1);
        const auto& place = layouts[(size_t) current];
        const auto open = session.engine.deviceName();
        juce::String text = session.engine.isOpen() ? "The interface that's open: " + open + ", " + juce::String (outs) + (outs == 1 ? " output." : " outputs.")
                                                    : juce::String ("No audio interface is open: choose one in Setup, step 1.");
        text << "\n" << (place.deviceName.isEmpty() ? juce::String ("This place doesn't remember an interface yet: it takes the one that's open when you pick it.")
                                                    : place.deviceName == open ? juce::String ("This place plays on it: picking the place opens it.")
                                                                               : "This place plays on \"" + place.deviceName + "\": picking the place opens it when it's plugged in.");
        status.setText (text, juce::dontSendNotification);
        useInterface.setVisible (names == nullptr && session.engine.isOpen() && place.deviceName != open && session.placeChosen() && session.layout().name == place.name);
        if (onPlaceChanged) onPlaceChanged();
        resized();
    }

    void commit()
    {
        if (juce::isPositiveAndBelow (current, (int) layouts.size()))
            session.saveLayouts (layouts, layouts[(size_t) current].name);
    }

    struct Row { juce::Label name, hint; juce::ComboBox picker; juce::TextButton test { "Test" }; };
    static constexpr Role order[kRoles] = { Role::Click, Role::Cues, Role::Song, Role::Samples, Role::Other, Role::Original };   // Test all in turn
    AppSession& session;
    std::vector<OutputLayout> layouts;
    int current = 0, turn = -1;
    juce::String seen;
    juce::Label intro, whereLabel, nameLabel, status;
    juce::ComboBox where;
    juce::TextEditor name;
    juce::TextButton newButton { "+ New place" }, deleteButton { "Delete" }, testAll { "Test all in turn" }, useInterface { "Use the open interface here" },
                     namesButton { "Name the outputs..." }, recordButton { "What to record here..." };
    std::unique_ptr<StepNames> names;
    std::array<Row, kRoles> rows;
};

//==============================================================================
/** Setup step 3: where are you now? The places to pick from, each with what goes where; the one that fits the
    interface is suggested. "Change what goes where" opens the layout editor in the same step. */
class StepWhere : public juce::Component
{
public:
    explicit StepWhere (AppSession& s) : session (s)
    {
        styleBody (intro, "The place decides which output each sound goes to, and remembers the interface you play on there. Until you pick "
                          "one, everything plays on outputs 1/2: right for headphones or the computer's speakers. In the rehearsal room or at a "
                          "concert the click and the cues go to the in-ears and the rest to the PA: pick that place. You can pick another "
                          "any time on the Set tab (Place).");
        addAndMakeVisible (intro);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        edit.setTooltip ("Change which output each role goes to in a place, rename it, name the outputs, or make a new place (another room, another interface).");
        edit.onClick = [this] { showEditor (true); };
        back.onClick = [this] { showEditor (false); };
        addAndMakeVisible (edit);
        addChildComponent (back);
        styleSmall (status, {});
        addAndMakeVisible (status);
        load();
    }

    void sessionChanged()
    {
        if (editor != nullptr) { editor->sessionChanged(); return; }
        if (signature() != seen) load();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (editor != nullptr)
        {
            auto top = r.removeFromTop (30);
            back.setBounds (top.removeFromLeft (190));
            r.removeFromTop (6);
            editor->setBounds (r);
            return;
        }
        intro.setBounds (r.removeFromTop (84));
        auto bottom = r.removeFromBottom (30);
        edit.setBounds (bottom.removeFromRight (250));
        status.setBounds (bottom.withTrimmedRight (10));
        r.removeFromBottom (8);
        view.setBounds (r);
        const int w = r.getWidth() - (rows.size() * Row::height > (size_t) r.getHeight() ? 12 : 0);
        list.setSize (w, (int) rows.size() * Row::height);
        for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, (int) i * Row::height, w, Row::height - 6);
    }

private:
    /** One place to pick. */
    struct Row final : juce::Component, juce::TooltipClient
    {
        static constexpr int height = 62;
        juce::String getTooltip() override { return tip; }
        void setTooltip (const juce::String& t) { tip = t; }
        juce::String tip;
        juce::String name, words, note;
        bool chosen = false, suggested = false, fits = true;
        std::function<void()> onPick;

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (1.0f);
            fillPad (g, r, over && fits ? colours::panelHi.brighter (0.12f) : colours::panelHi);
            outlinePad (g, r, chosen ? colours::accent : suggested ? adviceColour() : colours::outline, chosen ? 2.0f : 1.0f);
            // the dot: filled for the place in use
            auto dot = r.removeFromLeft (44.0f).withSizeKeepingCentre (18.0f, 18.0f);
            g.setColour ((chosen ? colours::accent : colours::dim).withAlpha (fits ? 1.0f : 0.4f));
            g.drawEllipse (dot, 1.5f);
            if (chosen) g.fillEllipse (dot.reduced (4.5f));
            auto text = r.reduced (0.0f, 6.0f).withTrimmedRight (10.0f);
            auto top = text.removeFromTop (26.0f);
            if (note.isNotEmpty())
            {
                g.setFont (fonts::mono (13.0f));
                const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), note) + 16.0f;
                auto tag = top.removeFromRight (juce::jmin (w, top.getWidth() * 0.6f));
                g.setColour (! fits ? colours::bad : suggested ? adviceColour() : colours::dim);
                g.drawFittedText (note, tag.toNearestInt(), juce::Justification::centredRight, 1, 0.8f);
            }
            g.setFont (fonts::display (24.0f));
            drawGlowText (g, name, top, juce::Justification::centredLeft, (chosen ? colours::bright : colours::text).withAlpha (fits ? 1.0f : 0.5f), 1, chosen);
            g.setFont (fonts::mono (14.0f));
            g.setColour (colours::dim.withAlpha (fits ? 1.0f : 0.5f));
            g.drawFittedText (words, text.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
        }
        void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override { over = false; repaint(); }
        void mouseUp (const juce::MouseEvent& e) override { if (e.mouseWasClicked() && onPick) onPick(); }
        bool over = false;
    };

    juce::String signature()
    {
        juce::String sig = session.engine.deviceName() + "|" + juce::String (session.engine.numOutputs()) + "|" + session.settings.layoutName() + "|"
                           + juce::JSON::toString (session.outputNames().toVar(), true);
        for (const auto& l : session.layouts()) sig << "|" << l.name << ":" << layoutInWords (l, {}) << ":" << l.deviceName;
        return sig;
    }

    void load()
    {
        seen = signature();
        const auto layouts = session.layouts();
        const auto names = session.outputNames();
        const int outs = session.engine.numOutputs();
        const bool chosen = session.placeChosen();
        const int current = session.layoutIndex();
        const int suggested = suggestedLayout (layouts, session.engine.deviceName(), outs);
        rows.clear();
        for (size_t i = 0; i < layouts.size(); ++i)
        {
            auto row = std::make_unique<Row>();
            const int needs = outputsNeeded (layouts[i]);
            row->name = layouts[i].name;
            row->setTitle ("Play at " + layouts[i].name);
            row->words = layoutInWords (layouts[i], names) + (layouts[i].deviceName.isNotEmpty() ? "  On " + layouts[i].deviceName + "." : juce::String());
            row->chosen = chosen && (int) i == current;
            row->fits = outs <= 0 || needs <= outs;
            row->suggested = (int) i == suggested && ! row->chosen;
            if (! row->fits) row->note = "needs " + juce::String (needs) + " outputs, this interface has " + juce::String (outs);
            else if ((int) i == suggested) row->note = "suggested: your interface looks like the mixer";
            else if (! chosen && (int) i == current) row->note = "in use until you pick";
            row->setTooltip (row->fits ? "Click to play here: " + row->words
                                       : juce::String ("This place uses outputs your interface doesn't have. Pick it anyway and the Gig check says what's missing."));
            const auto name = layouts[i].name;
            row->onPick = [this, name] { session.chooseLayout (name); };
            list.addAndMakeVisible (*row);
            rows.push_back (std::move (row));
        }
        status.setText (session.engine.isOpen() ? "Your interface: " + session.engine.deviceName() + ", " + juce::String (outs) + (outs == 1 ? " output." : " outputs.")
                                                : juce::String ("No audio interface is open (step 1)."), juce::dontSendNotification);
        resized();
    }

    void showEditor (bool on)
    {
        if (on)
        {
            editor = std::make_unique<LayoutEditor> (session);
            addAndMakeVisible (*editor);
        }
        else
            editor.reset();
        for (juce::Component* c : std::initializer_list<juce::Component*> { &intro, &view, &edit, &status }) c->setVisible (! on);
        back.setVisible (on);
        if (! on) load();
        resized();
    }

    AppSession& session;
    juce::String seen;
    juce::Label intro, status;
    juce::Viewport view;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton edit { "Change what goes where..." }, back { "< Back to the places" };
    std::unique_ptr<LayoutEditor> editor;
};

struct LayoutSheet final : Sheet
{
    explicit LayoutSheet (AppSession& s) : Sheet ("Place", 880, 520), editor (s)
    {
        editor.onPlaceChanged = [this] { styleHeading (title, "Place: " + editor.placeName()); };
        editor.onPlaceChanged();
        addAndMakeVisible (editor);
    }
    void layout (juce::Rectangle<int> r) override { editor.setBounds (r); }
    void sessionChanged() override { editor.sessionChanged(); }
    LayoutEditor editor;
};

//==============================================================================
/** Setup step 1: the audio interface, with a test tone per output. */
class StepAudio : public juce::Component
{
public:
    explicit StepAudio (AppSession& s) : session (s)
    {
        styleBody (intro,
                  #if JUCE_WINDOWS
                   "Which box does the sound come out of? On Windows pick the driver ASIO when your interface has one (X32, X18/XR18: "
                   "install Behringer's USB driver first): it's the one made for playing live. Then pick the interface. "
                   "Test plays a short quiet tone, so you hear which output is which. The place you're in remembers this interface."
                  #else
                   "Which box does the sound come out of? Pick your interface. "
                   "Test plays a short quiet tone on one output, so you hear which output is which. "
                   "The place you're in remembers this interface (next step)."
                  #endif
                   );
        addAndMakeVisible (intro);
        styleSectionLabel (typeLabel, "Driver");
        styleSectionLabel (deviceLabel, "Interface");
        styleSectionLabel (rateLabel, "Sample rate");
        styleSectionLabel (bufferLabel, "Buffer");
        styleSectionLabel (testLabel, "Test an output");
        for (auto* l : { &typeLabel, &deviceLabel, &rateLabel, &bufferLabel, &testLabel, &status, &detail }) addAndMakeVisible (*l);
        for (auto* c : { &type, &device, &rateBox, &bufferBox }) addAndMakeVisible (*c);
        status.setFont (fonts::mono (15.0f));
        styleSmall (detail, {});
        detail.setJustificationType (juce::Justification::topLeft);
        more.setTooltip ("Two settings that are right as they are for most interfaces. The Gig check says when they aren't.");
        more.onClick = [this] { showMore = ! showMore; load(); };
        addAndMakeVisible (more);
        moreOutputs.onClick = [this] { allOutputs = true; load(); };
        addChildComponent (moreOutputs);
        type.setTitle ("Driver");
        device.setTitle ("Interface");
        rateBox.setTitle ("Sample rate");
        bufferBox.setTitle ("Buffer");
        device.setTextWhenNoChoicesAvailable ("(no interface found)");
        type.onChange = [this] { refillDevices (type.getItemText (type.getSelectedItemIndex()).upToFirstOccurrenceOf (" (", false, false)); };
        device.onChange = [this]
        {
            if (device.getSelectedId() > 0)
                session.useInterface (type.getItemText (type.getSelectedItemIndex()).upToFirstOccurrenceOf (" (", false, false), device.getText());
            load();
        };
        rateBox.onChange = [this] { if (rateBox.getSelectedId() > 0) session.engine.setSampleRate ((double) rateBox.getSelectedId()); load(); };
        bufferBox.onChange = [this] { if (bufferBox.getSelectedId() > 0) session.engine.setBufferSize (bufferBox.getSelectedId()); load(); };
        bufferBox.setTooltip ("256 or 512 is safe for a show. Smaller answers faster but can crackle.");
        load();
    }

    void sessionChanged()
    {
        const auto sig = session.engine.deviceName() + juce::String (session.engine.numOutputs()) + juce::String (session.engine.sampleRate()) + juce::String (session.engine.bufferSize()) + session.engine.deviceError();
        if (sig != seen) load();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        intro.setBounds (r.removeFromTop (64));
        auto labels = r.removeFromTop (20);
        auto boxes = r.removeFromTop (30);
        const int w = r.getWidth();
        auto place = [&] (juce::Label& l, juce::ComboBox& b, int width)
        {
            l.setBounds (labels.removeFromLeft (width));
            b.setBounds (boxes.removeFromLeft (width).withTrimmedRight (10));
        };
        // the driver only where there is a choice (Windows); the rate and the buffer behind More settings
        if (type.isVisible()) place (typeLabel, type, w * 24 / 100);
        place (deviceLabel, device, w * 40 / 100);
        if (showMore)
        {
            place (rateLabel, rateBox, w * 18 / 100);
            place (bufferLabel, bufferBox, w * 18 / 100);
        }
        r.removeFromTop (10);
        auto line = r.removeFromTop (26);
        more.setBounds (line.removeFromRight (250));
        status.setBounds (line.withTrimmedRight (10));
        detail.setBounds (r.removeFromTop (40));
        r.removeFromTop (4);
        testLabel.setBounds (r.removeFromTop (20));
        const int perRow = 8, bw = juce::jmin (96, r.getWidth() / perRow), bh = 32;
        for (size_t i = 0; i < tests.size(); ++i)
            tests[i]->setBounds (r.getX() + (int) (i % perRow) * bw, r.getY() + (int) (i / perRow) * (bh + 6), bw - 6, bh);
        if (moreOutputs.isVisible())
            moreOutputs.setBounds (r.getX(), r.getY() + (int) ((tests.size() + perRow - 1) / perRow) * (bh + 6), 170, bh);
    }

private:
    void refillDevices (const juce::String& typeName)
    {
        device.clear (juce::dontSendNotification);
        device.addItemList (session.engine.devicesOfType (typeName), 1);
        const auto now = session.engine.deviceName();
        for (int i = 0; i < device.getNumItems(); ++i)
            if (device.getItemText (i) == now) device.setSelectedItemIndex (i, juce::dontSendNotification);
    }

    void load()
    {
        auto& e = session.engine;
        seen = e.deviceName() + juce::String (e.numOutputs()) + juce::String (e.sampleRate()) + juce::String (e.bufferSize()) + e.deviceError();
        type.clear (juce::dontSendNotification);
        const auto types = e.deviceTypes();
        for (int i = 0; i < types.size(); ++i)
        {
            type.addItem (types[i] + (types[i] == "ASIO" ? " (recommended)" : ""), i + 1);
            if (types[i] == e.deviceType()) type.setSelectedItemIndex (i, juce::dontSendNotification);
        }
        type.setVisible (types.size() > 1);
        typeLabel.setVisible (types.size() > 1);
        refillDevices (e.deviceType());
        for (juce::Component* c : std::initializer_list<juce::Component*> { &rateLabel, &rateBox, &bufferLabel, &bufferBox }) c->setVisible (showMore);
        more.setButtonText (showMore ? "Fewer settings" : "Sound problems? More settings");

        rateBox.clear (juce::dontSendNotification);
        for (double r : e.sampleRates()) rateBox.addItem (juce::String ((int) r) + " Hz", (int) r);
        rateBox.setSelectedId ((int) e.sampleRate(), juce::dontSendNotification);
        bufferBox.clear (juce::dontSendNotification);
        for (int b : e.bufferSizes()) bufferBox.addItem (juce::String (b) + " samples", b);
        bufferBox.setSelectedId (e.bufferSize(), juce::dontSendNotification);

        const bool open = e.isOpen();
        status.setColour (juce::Label::textColourId, open ? colours::ok : colours::bad);
        const auto wanted = e.wantedDevice();
        status.setText (open ? "Open: " + e.deviceName() + ", " + juce::String (e.numOutputs()) + (e.numOutputs() == 1 ? " output" : " outputs")
                             : e.deviceError().isNotEmpty() ? "\"" + (wanted.isNotEmpty() ? wanted : juce::String ("The interface")) + "\" doesn't start."
                                                            : juce::String ("No interface is open. Is it plugged in and switched on?"),
                        juce::dontSendNotification);
        juce::String more2;
        if (! open && e.deviceError().isNotEmpty())
            more2 = "Is another program using it (REAPER)? Close it and pick the interface again. What the driver says: " + e.deviceError();
        else if (! open)
            more2 =
                   #if JUCE_WINDOWS
                    "For an X32 or X18: is Behringer's USB driver installed? Driver must say ASIO.";
                   #else
                    "Plug it in and switch it on: it shows up under Interface by itself.";
                   #endif
        else if (suggestedLayout (session.layouts(), e.deviceName(), e.numOutputs()) >= 0)
            more2 = "On an X32 or X18 the outputs arrive as \"Card\" or \"USB\" inputs: route them to channels on the desk.";
        else if (e.bufferSize() > 0 && ! showMore)
            more2 = "Buffer " + juce::String (e.bufferSize()) + " samples, " + juce::String ((int) e.sampleRate()) + " Hz" + (e.bufferSize() >= 256 && e.bufferSize() <= 1024 ? ": safe for a show." : ".");
        detail.setText (more2, juce::dontSendNotification);

        tests.clear();
        // the first eight (what the places Hedron comes with use), the rest behind More outputs
        const int n = juce::jmin (allOutputs ? 32 : 8, e.numOutputs());
        moreOutputs.setVisible (! allOutputs && e.numOutputs() > 8);
        for (int i = 0; i < n; ++i)
        {
            auto b = std::make_unique<juce::TextButton> ("Test " + juce::String (i + 1));
            b->onClick = [this, i] { session.engine.testTone ({ i, true, 1.0f }); };
            addAndMakeVisible (*b);
            tests.push_back (std::move (b));
        }
        resized();
    }

    AppSession& session;
    juce::String seen;
    juce::Label intro, typeLabel, deviceLabel, rateLabel, bufferLabel, testLabel, status, detail;
    juce::ComboBox type, device, rateBox, bufferBox;
    juce::TextButton more, moreOutputs { "More outputs..." };
    bool showMore = false, allOutputs = false;
    std::vector<std::unique_ptr<juce::TextButton>> tests;
};

//==============================================================================
/** What each audio track is, to look over after a set came from REAPER (the roles were guessed from the tracks'
    names), with what came over underneath. */
class ImportReport : public juce::Component
{
public:
    explicit ImportReport (AppSession& s) : session (s)
    {
        styleSectionLabel (heading, "What is each track? It decides where it goes");
        addAndMakeVisible (heading);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        report.setMultiLine (true);
        report.setReadOnly (true);
        report.setFont (fonts::mono (14.0f));
        report.setScrollbarsShown (true);
        addAndMakeVisible (report);
        // a set that just came from REAPER and isn't saved as a Hedron set yet: where to?
        saveHere.setColour (juce::TextButton::buttonColourId, colours::accent);
        saveHere.setColour (juce::TextButton::textColourOffId, colours::ink);
        saveHere.setTitle ("Save next to the REAPER project");
        saveHere.setTooltip ("Saves the set as a small .hedronset file in the REAPER project's folder. The audio files stay where they are; the REAPER project isn't changed.");
        saveHere.onClick = [this] { session.saveNextToProject(); };
        saveElsewhere.setTooltip ("Save as: a folder somewhere else with the set and a copy of every audio file it plays, to take to another computer.");
        saveElsewhere.onClick = [this] { session.saveAs(); };
        styleSmall (saveNote, "Next to the project: the set file is small and points at the audio files where they are. Somewhere else: a folder with copies of them.");
        for (juce::Component* c : std::initializer_list<juce::Component*> { &saveHere, &saveElsewhere, &saveNote }) addChildComponent (*c);
        sessionChanged();
    }

    void sessionChanged()
    {
        const auto& set = session.set();
        juce::String text;
        text << "The set now: \"" << session.setName() << "\", " << (int) songsOf (set).size() << " songs, " << (int) set.tracks.size() << " tracks.\n";
        if (songsOf (set).empty()) text << "No songs yet: open your REAPER set, or make a new song from its audio files (backing track, click, guide).\n";
        if (session.lastReport.isNotEmpty()) text << "\n" << session.lastReport;
        if (text != shown) { shown = text; report.setText (text, false); }
        const bool offerSave = session.importedFrom != juce::File();
        saveHere.setButtonText ("Save as \"" + session.importedFrom.getFileNameWithoutExtension() + ".hedronset\" next to the REAPER project");
        if (offerSave != saveHere.isVisible())
        {
            for (juce::Component* c : std::initializer_list<juce::Component*> { &saveHere, &saveElsewhere, &saveNote }) c->setVisible (offerSave);
            resized();
        }

        // the audio tracks with something on them, each with its role to confirm
        juce::String sig;
        std::vector<int> wanted;
        for (size_t i = 0; i < set.tracks.size(); ++i)
            if (set.tracks[i].kind == SetTrack::Kind::Audio && ! set.tracks[i].clips.empty()) { wanted.push_back ((int) i); sig << (int) i << ":" << set.tracks[i].name << ","; }
        if (sig != rowsSeen)
        {
            rowsSeen = sig;
            rows.clear();
            for (int i : wanted)
            {
                auto row = std::make_unique<Row>();
                const auto& t = set.tracks[(size_t) i];
                row->track = i;
                row->name.setText (t.name, juce::dontSendNotification);
                row->name.setFont (fonts::mono (15.0f));
                for (auto r : kRolesListed) row->role.addItem (roleName (r), (int) r + 1);
                row->role.setTitle ("What is " + t.name);
                row->role.onChange = [this, i, box = &row->role]
                {
                    const int id = box->getSelectedId();
                    if (id >= 1 && id <= kRoles)
                        session.edit ("Track role", [&] (ShowSet& sset) { if (juce::isPositiveAndBelow (i, (int) sset.tracks.size())) { sset.tracks[(size_t) i].role = (Role) (id - 1); sset.tracks[(size_t) i].ownOutputs = false; } });
                };
                bool sure = true;
                guessRole (t.name, &sure);
                row->unsure = (! sure || isUnnamedTrack (t.name)) && ! t.ownOutputs;
                styleSmall (row->note, {});
                for (juce::Component* c : std::initializer_list<juce::Component*> { &row->name, &row->role, &row->note }) list.addAndMakeVisible (*c);
                rows.push_back (std::move (row));
            }
            heading.setVisible (! rows.empty());
            view.setVisible (! rows.empty());
            resized();
        }
        for (auto& row : rows)
        {
            if (! juce::isPositiveAndBelow (row->track, (int) set.tracks.size())) continue;
            const auto& t = set.tracks[(size_t) row->track];
            row->role.setSelectedId (t.ownOutputs ? 0 : (int) t.role + 1, juce::dontSendNotification);
            if (t.ownOutputs) row->role.setText ("Own outputs", juce::dontSendNotification);
            const auto route = routeLabel (session.outputNames(), session.engine.numOutputs(), trackOutputs (set, t, session.layout()));
            const bool asGuessed = row->unsure && ! t.ownOutputs && (t.role == Role::Song || t.role == Role::Original);
            const bool notHere = ! t.ownOutputs && t.role == Role::Original && trackOutputs (set, t, session.layout()).empty();
            row->note.setText (t.ownOutputs ? "goes to " + route + ", as in REAPER"
                                            : asGuessed ? juce::String (t.role == Role::Original ? "Is this the original song? It's never played at shows."
                                                                                                  : "Hedron wasn't sure about this one: is it the backing track?")
                                            : notHere ? juce::String ("not played in this place: it's for programming the lights")
                                                      : "goes to " + route, juce::dontSendNotification);
            row->note.setColour (juce::Label::textColourId, asGuessed ? adviceColour() : colours::dim);
            row->note.setTooltip (t.role == Role::Original ? "The original song: the song as recorded, to program the lights to and play along at home. "
                                                             "At a place where the band plays it itself, switch it off: Edit... under the place, Original song goes to: Off." : juce::String());
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (! rows.empty())
        {
            heading.setBounds (r.removeFromTop (20));
            const int h = juce::jmin ((int) rows.size() * 32, juce::jmax (64, r.getHeight() * 55 / 100));
            view.setBounds (r.removeFromTop (h));
            const int w = view.getWidth() - 12;
            list.setSize (w, (int) rows.size() * 32);
            int y = 0;
            for (auto& row : rows)
            {
                auto line = juce::Rectangle<int> (0, y, w, 32).withTrimmedBottom (4);
                y += 32;
                row->name.setBounds (line.removeFromLeft (juce::jmin (260, w * 30 / 100)));
                row->role.setBounds (line.removeFromLeft (170));
                line.removeFromLeft (10);
                row->note.setBounds (line);
            }
            r.removeFromTop (8);
        }
        if (saveHere.isVisible())
        {
            saveNote.setBounds (r.removeFromBottom (20));
            auto row = r.removeFromBottom (32);
            r.removeFromBottom (8);
            saveElsewhere.setBounds (row.removeFromRight (200));
            row.removeFromRight (8);
            saveHere.setBounds (row.removeFromLeft (juce::jmin (row.getWidth(), juce::jmax (360, 150 + 9 * saveHere.getButtonText().length()))));
        }
        report.setBounds (r);
    }

private:
    struct Row { int track = -1; bool unsure = false; juce::Label name, note; juce::ComboBox role; };
    AppSession& session;
    juce::String shown, rowsSeen;
    juce::Label heading;
    juce::Viewport view;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextEditor report;
    juce::TextButton saveHere, saveElsewhere { "Save somewhere else..." };
    juce::Label saveNote;
};

struct ReportSheet final : Sheet
{
    explicit ReportSheet (AppSession& s) : Sheet ("What came over from REAPER", 860, 560), report (s)
    {
        addAndMakeVisible (report);
    }
    void layout (juce::Rectangle<int> r) override { report.setBounds (r); }
    void sessionChanged() override { report.sessionChanged(); }
    ImportReport report;
};

//==============================================================================
/** Setup step 3: the set (from REAPER, a saved one, or a new one). */
class StepSet : public juce::Component
{
public:
    explicit StepSet (AppSession& s) : session (s), report (s)
    {
        styleBody (intro, "The set is what you play: the songs in order, each with its audio files, MIDI changes and light show. "
                          "New to Hedron? Try the demo: two songs with their light show, nothing of your own needed. Your own songs: "
                          "from their audio files, a Hedron set, or a REAPER project (read as it is, never changed).");
        addAndMakeVisible (intro);
        demo.onClick = [this] { session.openDemo(); };
        demo.setTooltip ("Opens the demo set: two songs with their light show on their band's rig. Press PLAY and watch the Show tab.");
        reaper.onClick = [this] { session.openReaperProject(); };
        open.onClick = [this] { session.openSet(); };
        fresh.onClick = [this] { session.newSet(); };
        addSong.onClick = [this] { session.addSongFromFiles(); };
        addSong.setTooltip ("Pick the song's audio files (backing track, click, guide...). Hedron asks what each one is, the song's name and its tempo.");
        demo.setColour (juce::TextButton::buttonColourId, colours::accent);
        demo.setColour (juce::TextButton::textColourOffId, colours::ink);
        for (auto* b : { &demo, &reaper, &open, &fresh, &addSong }) addAndMakeVisible (*b);
        addAndMakeVisible (report);
    }

    void sessionChanged() { report.sessionChanged(); }

    void resized() override
    {
        auto r = getLocalBounds();
        intro.setBounds (r.removeFromTop (64));
        auto buttons = r.removeFromTop (40);
        const int w = buttons.getWidth();
        demo.setBounds (buttons.removeFromLeft (w * 16 / 100).withTrimmedRight (8));
        addSong.setBounds (buttons.removeFromLeft (w * 26 / 100).withTrimmedRight (8));
        open.setBounds (buttons.removeFromLeft (w * 20 / 100).withTrimmedRight (8));
        reaper.setBounds (buttons.removeFromLeft (w * 22 / 100).withTrimmedRight (8));
        fresh.setBounds (buttons);
        r.removeFromTop (10);
        report.setBounds (r);
    }

private:
    AppSession& session;
    juce::Label intro;
    juce::TextButton demo { "Try the demo" }, reaper { "Open a REAPER project..." }, open { "Open a Hedron set..." }, fresh { "Start an empty set" },
                     addSong { "New song from audio files..." };
    ImportReport report;
};

//==============================================================================
/** Where the lights' data goes: one line of boxes and what the device says. */
class LightsRow : public juce::Component, private juce::Timer
{
public:
    explicit LightsRow (AppSession& s) : session (s)
    {
        mode.addItem ("Off (no lights)", 1);
        mode.addItem ("DoReMiDi box (a MIDI device)", 2);
        mode.addItem ("Open DMX cable", 3);
        mode.addItem ("Art-Net (the venue's network)", 4);
        mode.addItem ("sACN / E1.31 (the venue's network)", 5);
        mode.addItem ("Enttec DMX USB Pro", 6);
        mode.setTitle ("The lights go out through");
        device.setTitle ("Lights device");
        mode.onChange = [this] { fillDevices(); apply(); };
        device.onChange = [this] { apply(); };
        device.setTextWhenNoChoicesAvailable ("(nothing found: is it plugged in?)");
        device.setTextWhenNothingSelected ("(pick the device)");
        scan.setTooltip ("Looks again for the box or the cable (after plugging it in).");
        scan.onClick = [this] { fillDevices(); apply(); };
        styleSmall (status, {});
        for (juce::Component* c : std::initializer_list<juce::Component*> { &mode, &device, &scan, &status }) addAndMakeVisible (*c);
        load();
        timerCallback();
        startTimer (500);
    }

    static constexpr int height = 56;

    void resized() override
    {
        auto r = getLocalBounds();
        auto boxes = r.removeFromTop (30);
        mode.setBounds (boxes.removeFromLeft (juce::jmin (300, boxes.getWidth() * 40 / 100)).withTrimmedRight (10));
        scan.setBounds (boxes.removeFromRight (70));
        boxes.removeFromRight (8);
        device.setBounds (boxes);
        status.setBounds (r.removeFromTop (22));
    }

private:
    bool pluginOut() const { return session.processor.readShow ([] (const Show& s) { return s.output.mode; }) == OutputMode::MidiPluginOut; }

    void load()
    {
        const auto out = session.processor.readShow ([] (const Show& s) { return s.output; });
        mode.setSelectedId (idOf (out.mode), juce::dontSendNotification);
        wanted = out.mode == OutputMode::MidiPluginOut ? session.engine.lightsDevice() : out.deviceName;
        shownMode = (int) out.mode;
        fillDevices();
    }

    static int idOf (OutputMode m)
    {
        return m == OutputMode::Off ? 1 : m == OutputMode::OpenDmx ? 3 : m == OutputMode::ArtNet ? 4 : m == OutputMode::Sacn ? 5 : m == OutputMode::UsbPro ? 6 : 2;
    }
    OutputMode chosen() const
    {
        const int id = mode.getSelectedId();
        return id == 1 ? OutputMode::Off : id == 3 ? OutputMode::OpenDmx : id == 4 ? OutputMode::ArtNet : id == 5 ? OutputMode::Sacn : id == 6 ? OutputMode::UsbPro : OutputMode::MidiDevice;
    }
    bool network() const { return chosen() == OutputMode::ArtNet || chosen() == OutputMode::Sacn; }

    void fillDevices()
    {
        if (network())
        {
            // every node (receiver) on the network, or the address typed in
            device.clear (juce::dontSendNotification);
            device.setEditableText (true);
            device.addItem (netdmx::everyoneLabel (chosen()), 1);
            device.setEnabled (true);
            if (const auto a = netdmx::addressFromText (wanted); a.isEmpty()) device.setSelectedId (1, juce::dontSendNotification);
            else device.setText (a, juce::dontSendNotification);
            scan.setEnabled (false);
            return;
        }
        device.setEditableText (false);
        scan.setEnabled (true);
        const auto m = chosen() == OutputMode::Off ? OutputMode::MidiDevice : chosen();
        const auto names = mode.getSelectedId() == 1 ? juce::StringArray() : OutputThread::listDevices (m);
        device.clear (juce::dontSendNotification);
        device.addItemList (names, 1);
        device.setEnabled (mode.getSelectedId() != 1);
        int pick = m == OutputMode::MidiDevice ? matchMidiDevice (names, wanted) : names.indexOf (wanted);
        if (pick < 0 && m == OutputMode::MidiDevice)
            for (int i = 0; i < names.size(); ++i)
                if (names[i].containsIgnoreCase ("doremidi") || names[i].containsIgnoreCase ("mtd")) { pick = i; break; }
        if (pick < 0 && names.size() == 1 && (m == OutputMode::OpenDmx || m == OutputMode::UsbPro)) pick = 0;
        device.setSelectedItemIndex (pick, juce::dontSendNotification);
    }

    void apply()
    {
        const auto dev = network() ? netdmx::addressFromText (device.getText()) : device.getSelectedId() > 0 ? device.getText() : juce::String();
        wanted = dev;
        if (mode.getSelectedId() == 2 && pluginOut())
        {
            session.engine.setLightsDevice (dev);   // the show from REAPER stays as it is; the app sends its MIDI here
            return;
        }
        const auto m = chosen();
        session.processor.editShow ([&] (Show& s) { s.output.mode = m; s.output.deviceName = m == OutputMode::Off ? juce::String() : dev; });
        session.processor.applyOutputSettings();
        shownMode = (int) m;
    }

    void timerCallback() override
    {
        // picked somewhere else meanwhile (a Gig check line, the Lights tab's strip): show that
        const auto out = session.processor.readShow ([] (const Show& s) { return s.output; });
        const auto dev = out.mode == OutputMode::MidiPluginOut ? session.engine.lightsDevice() : out.deviceName;
        if (((int) out.mode != shownMode || dev != wanted) && ! mode.isPopupActive() && ! device.isPopupActive()) load();

        const bool off = mode.getSelectedId() == 1;
        const bool none = ! off && ! network() && device.getSelectedId() <= 0;
        const bool good = pluginOut() ? session.engine.connectedOutput (session.engine.lightsDevice()).isNotEmpty() : session.processor.isOutputHealthy();
        status.setColour (juce::Label::textColourId, off || none ? colours::dim : good ? colours::ok : colours::bad);
        status.setText (off ? juce::String ("No lights. That's fine: go on.")
                            : none ? juce::String ("No box picked yet. No lights today? Pick Off.")
                                   : pluginOut() ? (good ? "The lights get their data: " + session.engine.lightsDevice() + "." : "\"" + session.engine.lightsDevice() + "\" isn't connected.")
                                                 : session.processor.getOutputStatus(),
                        juce::dontSendNotification);
    }

    AppSession& session;
    juce::String wanted;
    int shownMode = -1;
    juce::Label status;
    juce::ComboBox mode, device;
    juce::TextButton scan { "Scan" };
};

//==============================================================================
/** Setup step 4: the devices. Each MIDI track's device (the Helix units) with a test, the lights' box, the foot
    switch and the pads' controller: choosing them and seeing that they answer. */
class StepDevices : public juce::Component, private juce::Timer
{
public:
    explicit StepDevices (AppSession& s) : session (s), lights (s)
    {
        styleBody (intro, "What Hedron talks to besides the audio interface. Pick each device and try it. Every row can stay empty: "
                          "nothing here keeps the set from playing, and the Gig check tells you what's still open.");
        addAndMakeVisible (intro);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        styleSectionLabel (tracksLabel, "Helix units and other devices the set sends MIDI to");
        styleSectionLabel (lightsLabel, "Lights");
        styleSectionLabel (footLabel, "Foot switch or controller");
        styleSectionLabel (padsLabel, "Sample pads");
        for (juce::Component* c : std::initializer_list<juce::Component*> { &tracksLabel, &lightsLabel, &footLabel, &padsLabel, &lights, &noTracks, &addTrack, &foot, &footStatus, &padsButton, &padsHint })
            list.addAndMakeVisible (*c);
        styleSmall (noTracks, "This set has no track for a device yet.");
        addTrack.setTooltip ("A track that sends program and control changes to a device while the songs play. Its changes are added per song on the Set tab (Changes).");
        addTrack.onClick = [this] { askForDeviceTrack (session, {}); };
        foot.setTitle ("Foot switch input");
        foot.setTooltip ("The MIDI input your foot switch or controller is on. Press a pedal: the line beside it says if anything arrives.");
        foot.onChange = [this]
        {
            auto map = session.engine.controlMap();
            map.input = foot.getSelectedId() <= 1 ? juce::String() : foot.getText().upToFirstOccurrenceOf ("  (not connected)", false, false);
            session.engine.setControlMap (map);
            session.sendChangeMessage();
        };
        styleSmall (footStatus, {});
        padsButton.setTitle ("Pads listen to");
        padsButton.setTooltip ("Which MIDI inputs fire the sample pads. Only the ones ticked here do: a Helix or a keyboard that happens to send the same note can't set a pad off.");
        padsButton.onClick = [this] { pickPadInputs (session, padsButton); };
        styleSmall (padsHint, "A pad controller or keyboard that fires the sample pads by MIDI note. None: pads by click and key.");
        sessionChanged();
        startTimer (250);
    }

    /** Asks for the new track's name, then makes it. */
    static void askForDeviceTrack (AppSession& session, std::function<void (int)> then)
    {
        auto* box = new juce::AlertWindow ("A track for a device", "It sends program and control changes to a device while the songs play: a Helix, an amp, an effect board. "
                                                                  "What's it called?", juce::MessageBoxIconType::NoIcon);
        box->addTextEditor ("name", "Helix");
        box->addButton ("Add the track", 1, juce::KeyPress (juce::KeyPress::returnKey));
        box->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        box->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::WeakReference<AppSession> (&session), box, then] (int result)
        {
            if (safe == nullptr || result != 1) return;
            const int at = safe->addDeviceTrack (box->getTextEditorContents ("name"));
            if (then) then (at);
        }), true);
    }

    void sessionChanged()
    {
        const auto& set = session.set();
        const auto outs = session.engine.midiOutputs();
        juce::String sig = outs.joinIntoString ("|");
        std::vector<int> wanted;
        for (size_t i = 0; i < set.tracks.size(); ++i)
            if (set.tracks[i].kind == SetTrack::Kind::Midi) { wanted.push_back ((int) i); sig << "#" << (int) i << set.tracks[i].name << ">" << set.tracks[i].midiDevice; }
        if (sig != seen)
        {
            seen = sig;
            rows.clear();
            for (int i : wanted)
            {
                auto row = std::make_unique<Row>();
                const auto& t = set.tracks[(size_t) i];
                row->track = i;
                row->name.setText (t.name, juce::dontSendNotification);
                row->name.setFont (fonts::mono (16.0f));
                row->device.setTitle ("Device of " + t.name);
                row->device.setTextWhenNothingSelected ("Pick the device...");
                row->device.addItem ("(none)", 1);
                for (int k = 0; k < outs.size(); ++k) row->device.addItem (outs[k], k + 2);
                const int at = matchMidiDevice (outs, t.midiDevice);
                if (t.midiDevice.isEmpty()) row->device.setSelectedId (0, juce::dontSendNotification);
                else if (at >= 0) row->device.setSelectedId (at + 2, juce::dontSendNotification);
                else { row->device.addItem (t.midiDevice + "  (not connected)", 1000); row->device.setSelectedId (1000, juce::dontSendNotification); }
                row->device.setColour (juce::ComboBox::textColourId, t.midiDevice.isEmpty() || at < 0 ? colours::bad : colours::text);
                row->device.onChange = [this, i, box = &row->device]
                {
                    const auto n = box->getSelectedId() <= 1 ? juce::String() : box->getText().upToFirstOccurrenceOf ("  (not connected)", false, false);
                    session.edit ("MIDI device", [&] (ShowSet& sset) { if (juce::isPositiveAndBelow (i, (int) sset.tracks.size())) sset.tracks[(size_t) i].midiDevice = n; });
                };
                row->test.setTitle ("Send a test to " + t.name);
                row->test.setTooltip ("Sends the first change this track has in the set to the device, right now: does it switch?");
                row->test.onClick = [this, i, status = &row->status] { status->setText (sendTest (i), juce::dontSendNotification); };
                styleSmall (row->status, {});
                for (juce::Component* c : std::initializer_list<juce::Component*> { &row->name, &row->device, &row->test, &row->status }) list.addAndMakeVisible (*c);
                rows.push_back (std::move (row));
            }
            noTracks.setVisible (rows.empty());
            resized();
        }

        // the foot switch's input
        const auto ins = session.engine.midiInputs();
        const auto chosen = session.engine.controlMap().input;
        const auto footSig = ins.joinIntoString ("|") + ">" + chosen;
        if (footSig != footSeen && ! foot.isPopupActive())
        {
            footSeen = footSig;
            foot.clear (juce::dontSendNotification);
            foot.addItem ("(none)", 1);
            for (int k = 0; k < ins.size(); ++k) foot.addItem (ins[k], k + 2);
            const int at = matchMidiDevice (ins, chosen);
            if (chosen.isEmpty()) foot.setSelectedId (1, juce::dontSendNotification);
            else if (at >= 0) foot.setSelectedId (at + 2, juce::dontSendNotification);
            else { foot.addItem (chosen + "  (not connected)", 1000); foot.setSelectedId (1000, juce::dontSendNotification); }
        }
        const auto pads = session.engine.padInputs();
        padsButton.setButtonText (pads.isEmpty() ? juce::String ("No MIDI input: pick one...") : pads.joinIntoString (", "));
    }

    void resized() override
    {
        auto r = getLocalBounds();
        intro.setBounds (r.removeFromTop (46));
        view.setBounds (r);
        const int w = r.getWidth() - 14;
        int y = 0;
        auto line = [&] (int h) { const juce::Rectangle<int> b (0, y, w, h); y += h; return b; };
        tracksLabel.setBounds (line (22));
        for (auto& row : rows)
        {
            auto b = line (36).withTrimmedBottom (6);
            row->name.setBounds (b.removeFromLeft (juce::jmin (220, w * 26 / 100)));
            row->device.setBounds (b.removeFromLeft (juce::jmin (300, w * 36 / 100)));
            b.removeFromLeft (8);
            row->test.setBounds (b.removeFromLeft (120));
            b.removeFromLeft (10);
            row->status.setBounds (b);
        }
        {
            auto b = line (36).withTrimmedBottom (6);
            if (rows.empty()) noTracks.setBounds (b.removeFromLeft (juce::jmin (360, w / 2)));
            addTrack.setBounds (b.removeFromLeft (300));
        }
        y += 6;
        lightsLabel.setBounds (line (22));
        lights.setBounds (line (LightsRow::height));
        y += 6;
        footLabel.setBounds (line (22));
        {
            auto b = line (36).withTrimmedBottom (6);
            foot.setBounds (b.removeFromLeft (juce::jmin (300, w * 36 / 100)));
            b.removeFromLeft (10);
            footStatus.setBounds (b);
        }
        y += 6;
        padsLabel.setBounds (line (22));
        {
            auto b = line (36).withTrimmedBottom (6);
            padsButton.setBounds (b.removeFromLeft (juce::jmin (300, w * 36 / 100)));
            b.removeFromLeft (10);
            padsHint.setBounds (b);
        }
        list.setSize (w, y);
    }

private:
    struct Row { int track = -1; juce::Label name, status; juce::ComboBox device; juce::TextButton test { "Send a test" }; };

    /** The track's first change in the set goes to its device; what happened, in words. */
    juce::String sendTest (int track)
    {
        const auto& set = session.set();
        if (! juce::isPositiveAndBelow (track, (int) set.tracks.size())) return {};
        const auto& t = set.tracks[(size_t) track];
        if (t.midiDevice.isEmpty()) return "Pick the device first.";
        for (const auto& sg : songsOf (set))
        {
            const auto changes = midiChanges (t, sg);
            if (changes.empty()) continue;
            const bool ok = session.engine.sendNow (t.midiDevice, midiChangeMessages (changes.front(), t.midiChannel > 0 ? t.midiChannel : 1));
            return ok ? "Sent " + midiChangeText (changes.front(), helixModel (t.name, t.midiDevice)) + " (" + sg.name + "): did it switch?" : "\"" + t.midiDevice + "\" isn't connected.";
        }
        // no change in the set yet: the first program, so there's something to see
        MidiChange c;
        const bool ok = session.engine.sendNow (t.midiDevice, midiChangeMessages (c, t.midiChannel > 0 ? t.midiChannel : 1));
        return ok ? juce::String ("Sent Program 0 (the track has no changes yet): did it switch?") : "\"" + t.midiDevice + "\" isn't connected.";
    }

    void timerCallback() override
    {
        const auto chosen = session.engine.controlMap().input;
        const auto ins = session.engine.midiInputs();
        const int at = matchMidiDevice (ins, chosen);
        const bool heard = at >= 0 && session.engine.heardFrom (ins[at], 700.0);
        if (heard) everHeard = chosen;
        footStatus.setColour (juce::Label::textColourId, chosen.isEmpty() ? colours::dim : at < 0 ? colours::bad : heard ? colours::ok : colours::dim);
        footStatus.setText (chosen.isEmpty() ? juce::String ("No foot switch: Space and the buttons play and stop.")
                                             : at < 0 ? juce::String ("It isn't connected.")
                                                      : heard ? juce::String ("It's sending: connected.")
                                                              : everHeard == chosen ? juce::String ("Connected. What each pedal does: Set > Foot switch... in the menu.")
                                                                                    : juce::String ("Press a pedal now: this line says if it arrives."),
                            juce::dontSendNotification);
    }

    AppSession& session;
    juce::String seen, footSeen, everHeard;
    juce::Label intro, tracksLabel, lightsLabel, footLabel, padsLabel, noTracks, footStatus, padsHint;
    juce::Viewport view;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    LightsRow lights;
    juce::ComboBox foot;
    juce::TextButton addTrack { "+ Track for a device (Helix, amp...)" }, padsButton;
};

//==============================================================================
/** Setup step 5: try it. The first song's first ten seconds, and what should be heard where. */
class StepTry : public juce::Component, private juce::Timer
{
public:
    explicit StepTry (AppSession& s) : session (s)
    {
        styleBody (intro, "Play the start of the first song and listen: is every sound where it should be? "
                          "If something is missing, Back takes you to the step for it. Done shows the Gig check: everything a show needs, in one list.");
        addAndMakeVisible (intro);
        play.setColour (juce::TextButton::buttonColourId, colours::accent);
        play.setColour (juce::TextButton::textColourOffId, colours::ink);
        play.setTitle ("Try the start");
        play.onClick = [this]
        {
            if (session.isPlaying()) { session.stop(); playingUntil = 0.0; return; }
            session.goToSong (0);
            session.playAnyway();
            playingUntil = juce::Time::getMillisecondCounterHiRes() + 10000.0;
        };
        addAndMakeVisible (play);
        styleBody (hear, {});
        addAndMakeVisible (hear);
        styleSmall (status, {});
        addAndMakeVisible (status);
        sessionChanged();
        startTimer (200);
    }

    ~StepTry() override { if (playingUntil > 0.0 && session.isPlaying()) session.stop(); }

    void sessionChanged()
    {
        const auto& set = session.set();
        const auto songs = songsOf (set);
        const auto place = session.layout();
        const auto names = session.outputNames();
        const int outs = session.engine.numOutputs();
        std::array<bool, kRoles> used {};
        for (const auto& t : set.tracks)
            if (t.kind == SetTrack::Kind::Audio && ! t.muted && ! t.ownOutputs && ! t.clips.empty()) used[(size_t) t.role] = true;
        if (set.metronome.on) used[(size_t) Role::Click] = true;
        if (set.cues.on) used[(size_t) Role::Cues] = true;
        static const char* const what[kRoles] = { "the backing track", "the samples", "the click", "the spoken cues", "the other tracks", "the original song" };
        juce::String text;
        if (songs.empty()) text << "There is no song to play yet: step 3 opens your set or makes a song.";
        else
        {
            text << "You should hear (" << (session.placeChosen() ? place.name : juce::String ("no place picked: everything on outputs 1/2")) << "):\n";
            for (Role r : { Role::Click, Role::Cues, Role::Song, Role::Samples, Role::Other, Role::Original })
            {
                if (! used[(size_t) r]) continue;
                const auto& o = place.outputs[(size_t) r];
                text << "    " << what[(int) r] << (o.empty() ? juce::String (r == Role::Original ? ": not in this place (it's only for programming)" : ": nowhere in this place")
                                                             : " on " + routeLabel (names, outs, o)) << "\n";
            }
            int midi = 0;
            for (const auto& t : set.tracks) if (t.kind == SetTrack::Kind::Midi && ! t.midiItems.empty()) ++midi;
            text << "You should see:\n";
            if (midi > 0) text << "    " << (midi == 1 ? "the device switch" : "the devices switch") << " to the song's first sound\n";
            text << "    the lights, if the song has a light show";
        }
        hear.setText (text, juce::dontSendNotification);
        play.setEnabled (! songs.empty());
        if (! session.isPlaying()) play.setButtonText ("Play the first 10 seconds");   // (before the first tick: never a blank button)
        const int problems = gigProblems (session.gigCheck());
        status.setText (problems == 0 ? juce::String ("Nothing in the way.") : juce::String (problems) + (problems == 1 ? " thing won't work yet: Done shows it, with its fix." : " things won't work yet: Done shows them, each with its fix."),
                        juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, problems == 0 ? colours::ok : adviceColour());
    }

    void resized() override
    {
        auto r = getLocalBounds();
        intro.setBounds (r.removeFromTop (64));
        auto line = r.removeFromTop (44);
        play.setBounds (line.removeFromLeft (300));
        line.removeFromLeft (14);
        status.setBounds (line);
        r.removeFromTop (12);
        hear.setBounds (r);
    }

private:
    void timerCallback() override
    {
        if (playingUntil > 0.0 && (juce::Time::getMillisecondCounterHiRes() > playingUntil || ! session.isPlaying()))
        {
            if (session.isPlaying()) session.stop();
            playingUntil = 0.0;
        }
        const auto text = session.isPlaying() ? juce::String ("Stop") : juce::String ("Play the first 10 seconds");
        if (play.getButtonText() != text) play.setButtonText (text);
    }

    AppSession& session;
    double playingUntil = 0.0;
    juce::Label intro, hear, status;
    juce::TextButton play;
};

//==============================================================================
} // namespace

/** Which setup steps have nothing open any more: the interface is the chosen one and open, a place is picked, the
    set has a song, no device is missing, and Setup was finished once. */
std::array<bool, 5> setupStepsDone (AppSession& session)
{
    std::array<bool, 5> done {};
    done[0] = session.engine.isOpen() && session.engine.onWantedDevice();
    done[1] = session.placeChosen();
    done[2] = ! songsOf (session.set()).empty();
    done[3] = true;
    for (const auto& item : session.gigCheck())
        if (item.level == GigItem::Level::Problem && (item.pick == GigItem::Pick::TrackDevice || item.pick == GigItem::Pick::LightsDevice || item.pick == GigItem::Pick::PadInput))
            done[3] = false;
    done[4] = session.settings.setupDone();
    return done;
}

namespace
{

struct SetupSheet final : Sheet
{
    static constexpr int numSteps = 5;

    SetupSheet (AppSession& s, int startStep) : Sheet ("Setup", 920, 560), session (s)
    {
        back.onClick = [this] { show (step - 1); };
        next.onClick = [this]
        {
            if (step + 1 < numSteps) { show (step + 1); return; }
            session.settings.setSetupDone (true);
            act ("gig");
        };
        next.setColour (juce::TextButton::buttonColourId, colours::accent);
        next.setColour (juce::TextButton::textColourOffId, colours::ink);
        next.setTooltip ("On to the next step. What you picked here is kept; a step you leave as it is can be done any time later.");
        closeButton.setButtonText ("Close setup");
        closeWidth = 120;
        closeButton.setTooltip ("Closes the setup: finish it later. Everything you picked is kept. It's on the Set tab (Setup) whenever you want it.");
        for (auto* b : { &back, &next }) addAndMakeVisible (*b);
        static const char* const shortNames[] = { "1 Interface", "2 Place", "3 Set", "4 Devices", "5 Try it" };
        for (int i = 0; i < numSteps; ++i)
        {
            dots[(size_t) i].setButtonText (shortNames[i]);
            dots[(size_t) i].setTitle ("Step " + juce::String (i + 1));
            dots[(size_t) i].onClick = [this, i] { show (i); };
            addAndMakeVisible (dots[(size_t) i]);
        }
        if (startStep < 0)
        {
            // opened again later: the first step that still has something open
            const auto done = setupStepsDone (session);
            startStep = 0;
            while (startStep < numSteps - 1 && done[(size_t) startStep]) ++startStep;
        }
        show (startStep);
    }

    int resumeStep() const override { return step; }

    void show (int s)
    {
        step = juce::jlimit (0, numSteps - 1, s);
        static const char* names[] = { "Your audio interface", "Where are we playing?", "Your set", "Your devices", "Try it" };
        styleHeading (title, "Setup " + juce::String (step + 1) + ": " + names[step]);
        content.reset();
        switch (step)
        {
            case 0: content = std::make_unique<StepAudio> (session); break;
            case 1: content = std::make_unique<StepWhere> (session); break;
            case 2: content = std::make_unique<StepSet> (session); break;
            case 3: content = std::make_unique<StepDevices> (session); break;
            default: content = std::make_unique<StepTry> (session); break;
        }
        addAndMakeVisible (*content);
        back.setEnabled (step > 0);
        next.setButtonText (step + 1 < numSteps ? "Next" : "Done: gig check");
        markDots();
        resized();
    }

    void markDots()
    {
        const auto done = setupStepsDone (session);
        static const char* const open[] = { "No interface is open, or not the one you chose.", "No place picked yet.", "The set has no songs yet.",
                                            "A device is missing or not picked.", "Not tried yet." };
        for (int i = 0; i < numSteps; ++i)
        {
            auto& b = dots[(size_t) i];
            const bool here = i == step;
            b.setColour (juce::TextButton::buttonColourId, here ? colours::panelHi.brighter (0.25f) : colours::panelHi);
            b.setColour (juce::TextButton::textColourOffId, done[(size_t) i] ? colours::ok : here ? colours::bright : colours::text);
            b.setTooltip (done[(size_t) i] ? juce::String ("Done. Click to look at it again.") : juce::String ("Still open: ") + open[i]);
        }
    }

    void layout (juce::Rectangle<int> r) override
    {
        auto bottom = r.removeFromBottom (36);
        r.removeFromBottom (10);
        back.setBounds (bottom.removeFromLeft (90));
        next.setBounds (bottom.removeFromRight (170));
        bottom.reduce (16, 2);
        const int w = bottom.getWidth() / numSteps;
        for (auto& b : dots) b.setBounds (bottom.removeFromLeft (w).reduced (3, 0));
        if (content != nullptr) content->setBounds (r);
    }

    void sessionChanged() override
    {
        if (auto* a = dynamic_cast<StepAudio*> (content.get())) a->sessionChanged();
        if (auto* l = dynamic_cast<StepWhere*> (content.get())) l->sessionChanged();
        if (auto* st = dynamic_cast<StepSet*> (content.get())) st->sessionChanged();
        if (auto* d = dynamic_cast<StepDevices*> (content.get())) d->sessionChanged();
        if (auto* t = dynamic_cast<StepTry*> (content.get())) t->sessionChanged();
        markDots();
    }

    AppSession& session;
    int step = 0;
    std::unique_ptr<juce::Component> content;
    juce::TextButton back { "Back" }, next { "Next" };
    std::array<juce::TextButton, numSteps> dots;
};

//==============================================================================
struct GigSheet final : Sheet, private juce::Timer
{
    struct List : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            int y = 0;
            for (size_t index = 0; index < items.size(); ++index)
            {
                const auto& item = items[index];
                const int top = y;
                y += afterGroup (index) ? 12 : 0;
                if (headed (index))
                {
                    // a song's light show lines under its name
                    g.setFont (fonts::mono (14.0f).boldened());
                    g.setColour (colours::text);
                    g.drawText ("\"" + item.group + "\"", 30, y + 4, getWidth() - 36, headingHeight - 6, juce::Justification::bottomLeft, true);
                    y += headingHeight;
                }
                const auto colour = item.level == GigItem::Level::Ok ? colours::ok : item.level == GigItem::Level::Advice ? adviceColour() : colours::bad;
                // the mark says it without the colour too: ! a problem, i worth knowing, a tick fine
                const juce::Rectangle<float> dot (3.0f, (float) y + 3.0f, 18.0f, 18.0f);
                g.setColour (colour.withAlpha (0.25f));
                g.fillEllipse (dot);
                g.setColour (colour);
                g.drawEllipse (dot.reduced (0.5f), 1.2f);
                if (item.level == GigItem::Level::Ok)
                {
                    juce::Path tick;
                    tick.startNewSubPath (dot.getX() + 4.5f, dot.getCentreY() + 0.5f);
                    tick.lineTo (dot.getCentreX() - 1.0f, dot.getBottom() - 5.0f);
                    tick.lineTo (dot.getRight() - 4.5f, dot.getY() + 5.0f);
                    g.strokePath (tick, juce::PathStrokeType (1.8f));
                }
                else
                {
                    g.setFont (fonts::mono (14.0f).boldened());
                    g.drawText (item.level == GigItem::Level::Problem ? "!" : "i", dot.toNearestInt(), juce::Justification::centred);
                }
                g.setFont (fonts::mono (15.0f));
                g.setColour (item.level == GigItem::Level::Ok ? colours::text : colours::bright);
                const int room = item.pick != GigItem::Pick::None ? pickWidth + 10 : 0;   // its button is on the right
                const int h = heightOf (item.text, 15.0f, room);
                g.drawFittedText (item.text, 30, y + 2, getWidth() - 36 - room, h, juce::Justification::topLeft, 4, 1.0f);
                y += h + 2;
                if (item.fix.isNotEmpty())
                {
                    g.setFont (fonts::mono (14.0f));
                    g.setColour (colours::dim);
                    const int fh = heightOf (item.fix, 14.0f, room);
                    g.drawFittedText (item.fix, 30, y, getWidth() - 36 - room, fh, juce::Justification::topLeft, 4, 1.0f);
                    y += fh;
                }
                y = top + heightOf (index);
            }
        }
        /** A line that starts a song's group gets the song's name over it. */
        bool headed (size_t index) const
        {
            return items[index].group.isNotEmpty() && (index == 0 || items[index - 1].group != items[index].group);
        }
        /** A line without a song right after a song's lines: a little room, so it doesn't read as the song's. */
        bool afterGroup (size_t index) const
        {
            return index > 0 && items[index].group.isEmpty() && items[index - 1].group.isNotEmpty();
        }
        int topRoom (size_t index) const { return headed (index) ? headingHeight : afterGroup (index) ? 12 : 0; }
        static constexpr int headingHeight = 24;
        int heightOf (const juce::String& text, float size, int room) const
        {
            const float w = juce::GlyphArrangement::getStringWidth (fonts::mono (size), text);
            const int lines = juce::jmax (1, (int) std::ceil (w / (float) juce::jmax (50, getWidth() - 44 - room)));
            return lines * juce::roundToInt (size * 1.25f);
        }
        int heightOf (size_t index) const
        {
            const auto& item = items[index];
            const int room = item.pick != GigItem::Pick::None ? pickWidth + 10 : 0;
            const int h = heightOf (item.text, 15.0f, room) + 2 + (item.fix.isNotEmpty() ? heightOf (item.fix, 14.0f, room) : 0);
            return juce::jmax (h, room > 0 ? 30 : 0) + 8 + topRoom (index);
        }
        int totalHeight() const
        {
            int y = 0;
            for (size_t i = 0; i < items.size(); ++i) y += heightOf (i);
            return y + (fine.isVisible() ? 34 : 0);
        }

        /** The lines' own buttons ("Pick the device...", "Open Setup"), made again only when the lines changed. */
        void setItems (std::vector<GigItem> now, AppSession& sess, std::function<void (const juce::String&)> doAct)
        {
            juce::String sig;
            for (const auto& i : now) sig << (int) i.pick << ":" << i.track << ":" << i.text << "\n";
            items = std::move (now);
            if (sig != seen)
            {
                seen = sig;
                picks.clear();
                bool first = true;
                for (size_t i = 0; i < items.size(); ++i)
                {
                    const auto& item = items[i];
                    if (item.pick == GigItem::Pick::None) continue;
                    auto b = std::make_unique<juce::TextButton> (gigPickText (item.pick));
                    b->getProperties().set ("line", (int) i);
                    if (first && item.level == GigItem::Level::Problem)
                    {
                        // the first problem's fix is the button to press
                        b->setColour (juce::TextButton::buttonColourId, colours::accent);
                        b->setColour (juce::TextButton::textColourOffId, colours::ink);
                    }
                    first = false;
                    auto* button = b.get();
                    const auto pick = item.pick;
                    const int track = item.track;
                    b->onClick = [&session = sess, button, pick, track, act = doAct]
                    {
                        switch (pick)
                        {
                            case GigItem::Pick::TrackDevice:  pickTrackDevice (session, track, *button); break;
                            case GigItem::Pick::LightsDevice: pickLightsDevice (session, *button); break;
                            case GigItem::Pick::PadInput:     pickPadInputs (session, *button); break;
                            case GigItem::Pick::Place:        pickPlace (session, *button); break;
                            case GigItem::Pick::EditPlace:    act ("layout"); break;
                            case GigItem::Pick::Setup:        act ("setup"); break;
                            case GigItem::Pick::FindFiles:    session.findMissingFiles(); break;
                            case GigItem::Pick::None:         break;
                        }
                    };
                    addAndMakeVisible (*b);
                    picks.push_back (std::move (b));
                }
            }
            place();
            repaint();
        }
        void resized() override { place(); }
        void place()
        {
            std::vector<int> tops;
            int y = 0;
            for (size_t i = 0; i < items.size(); ++i) { tops.push_back (y + topRoom (i)); y += heightOf (i); }
            for (auto& b : picks)
            {
                const int line = b->getProperties()["line"];
                if (juce::isPositiveAndBelow (line, (int) tops.size())) b->setBounds (getWidth() - pickWidth - 4, tops[(size_t) line] + 1, pickWidth, 28);
            }
            fine.setBounds (0, y + 2, juce::jmin (330, getWidth()), 28);
        }
        static constexpr int pickWidth = 190;
        std::vector<GigItem> items;
        std::vector<std::unique_ptr<juce::TextButton>> picks;
        juce::TextButton fine;
        juce::String seen;
    };

    GigSheet (AppSession& s, bool beforePlaying) : Sheet ("Gig check", 840, 540), session (s), beforePlay (beforePlaying)
    {
        verdict.setFont (fonts::display (34.0f));
        verdict.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (verdict);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        list.fine.setTitle ("Things that are fine");
        list.fine.onClick = [this] { showFine = ! showFine; refresh(); };
        list.addChildComponent (list.fine);
        play.onClick = [this] { act ("play"); };
        play.setTooltip ("Starts the set as it is. Hedron doesn't ask again for the same problems.");
        addAndMakeVisible (play);
        play.setVisible (beforePlay);
        styleSmall (hint, {});
        addAndMakeVisible (hint);
        // the light show's advice (Show health), for a band that knows what it wants (lots of strobe, one colour)
        advice.setTooltip ("On: Gig check also says what a lighting designer would point at in the light show (full on all the way, "
                           "too many colours, faces in hard colours, the same few looks, gaps, a lot of strobe). Off: those lines "
                           "aren't shown; what won't work and the sound's and devices' lines still are. Saved with the show.");
        advice.setToggleState (session.processor.readShow ([] (const Show& sh) { return sh.lightAdvice; }), juce::dontSendNotification);
        advice.onClick = [this]
        {
            const bool on = advice.getToggleState();
            auto set = [safe = juce::Component::SafePointer<GigSheet> (this), &p = session.processor] (bool v)
            {
                p.editShow ([v] (Show& sh) { sh.lightAdvice = v; });
                if (safe != nullptr) { safe->advice.setToggleState (v, juce::dontSendNotification); safe->refresh(); }
            };
            set (on);
            EditPlan step;
            step.name = on ? "Light show advice on" : "Light show advice off";
            session.processor.getReaper().applyEdit (step, 0, nullptr, [set, on] { set (! on); }, [set, on] { set (on); });
        };
        addAndMakeVisible (advice);
        refresh();
        startTimer (1000);
    }

    void refresh()
    {
        list.setSize (juce::jmax (100, view.getWidth() - 12), list.getHeight());   // (the lines wrap to this width)
        const auto all = gigSorted (session.gigCheck());
        const int problems = gigProblems (all);
        const bool good = gigAllGood (all);
        int advice = 0, fine = 0;
        for (const auto& i : all) { if (i.level == GigItem::Level::Advice) ++advice; if (i.level == GigItem::Level::Ok) ++fine; }
        // what's wrong first, each with its fix; what's fine in one folded line (all of it when nothing is wrong)
        auto shown = all;
        const bool fold = ! good && fine > 0;
        if (fold && ! showFine) shown.erase (std::remove_if (shown.begin(), shown.end(), [] (const GigItem& i) { return i.level == GigItem::Level::Ok; }), shown.end());
        list.fine.setVisible (fold);
        list.fine.setButtonText (showFine ? juce::String ("Hide what's fine")
                                          : juce::String (fine) + (fine == 1 ? " thing is fine: show it" : " things are fine: show them"));
        list.setItems (std::move (shown), session, [this] (const juce::String& what) { act (what); });
        verdict.setColour (juce::Label::textColourId, good ? colours::ok : problems > 0 ? colours::bad : adviceColour());
        verdict.setText (good ? juce::String ("ALL GOOD. READY TO PLAY.")
                              : problems > 0 ? juce::String (problems) + (problems == 1 ? " THING WON'T WORK IF YOU PLAY NOW" : " THINGS WON'T WORK IF YOU PLAY NOW")
                                             : "READY TO PLAY. " + juce::String (advice) + (advice == 1 ? " THING TO KNOW" : " THINGS TO KNOW"),
                         juce::dontSendNotification);
        hint.setText (problems > 0 ? "Each line has its fix on the right." : juce::String(), juce::dontSendNotification);
        list.setSize (juce::jmax (100, view.getWidth() - 12), juce::jmax (10, list.totalHeight()));
        list.place();
        list.repaint();
    }

    void layout (juce::Rectangle<int> r) override
    {
        verdict.setBounds (r.removeFromTop (44));
        auto bottom = r.removeFromBottom (36);
        r.removeFromBottom (10);
        if (beforePlay) play.setBounds (bottom.removeFromRight (160));
        advice.setBounds (bottom.removeFromLeft (220));
        hint.setBounds (bottom);
        view.setBounds (r);
        list.setSize (juce::jmax (100, view.getWidth() - 12), juce::jmax (10, list.totalHeight()));
    }

    void timerCallback() override { refresh(); }

    AppSession& session;
    bool beforePlay, showFine = false;
    juce::Label verdict, hint;
    juce::Viewport view;
    List list;
    juce::TextButton play { "Play anyway" };
    juce::ToggleButton advice { "Light show advice" };
};

//==============================================================================
struct PadSheet final : Sheet, private juce::Timer
{
    PadSheet (AppSession& s, int padIndex) : Sheet ("Sample pad " + juce::String (padIndex + 1), 640, 440), session (s), pad (padIndex)
    {
        styleBody (intro, "A sound to fire by hand: a speech, a bell, an intro. It plays where the samples go in the place you're in. "
                          "Give it a key on the computer's keyboard, or a note from a MIDI pad or keyboard.");
        addAndMakeVisible (intro);
        for (auto* l : { &nameLabel, &fileLabel, &gainLabel, &keyLabel, &noteLabel, &fromLabel }) addAndMakeVisible (*l);
        styleSectionLabel (fromLabel, "Notes from");
        fromButton.onClick = [this] { pickPadInputs (session, fromButton); };
        fromButton.setTooltip ("Which MIDI inputs fire the sample pads (all pads, on this computer). Only the ones ticked here do: "
                               "a Helix or a keyboard that happens to send the same note can't set a pad off.");
        addAndMakeVisible (fromButton);
        styleSectionLabel (nameLabel, "Name");
        styleSectionLabel (fileLabel, "Sound file");
        styleSectionLabel (gainLabel, "Volume");
        styleSectionLabel (keyLabel, "Key");
        styleSectionLabel (noteLabel, "MIDI note");
        name.setTitle ("Pad name");
        fromButton.setTitle ("Notes from");
        keyButton.setTitle ("Pad key");
        noteButton.setTitle ("Pad note");
        clearKey.setTitle ("No key");
        clearNote.setTitle ("No note");
        gain.setTitle ("Pad volume");
        styleField (name, "e.g. Church bell");
        name.onTextChange = [this] { change ("Name the pad", [this] (SamplePad& p) { p.name = name.getText().trim(); }); };
        fileName.setFont (fonts::mono (15.0f));
        choose.onClick = [this]
        {
            pickFiles (chooser, "The pad's sound", session.set().file != juce::File() ? session.set().file.getParentDirectory()
                                                                                    : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                           AppSession::audioWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this] (const juce::Array<juce::File>& picked)
            {
                const auto f = picked.getFirst();
                if (! f.existsAsFile()) return;
                // (a new pad gets the key with its number, if no pad has it: the pad then shows how to fire it)
                const int numberKey = '1' + pad;
                bool taken = pad > 8;
                for (const auto& other : session.set().samplePads) taken = taken || other.key == numberKey;
                change ("Pad sound", [&] (SamplePad& p)
                {
                    if (p.file.isEmpty() && p.key == 0 && p.midiNote < 0 && ! taken) p.key = numberKey;
                    p.file = storedPath (session.set(), f);
                    if (p.name.isEmpty()) p.name = f.getFileNameWithoutExtension();
                });
                load();
            });
        };
        gain.setSliderStyle (juce::Slider::LinearBar);
        gain.setRange (0.0, 2.0, 0.01);
        makeFader (gain, 1.0);
        gain.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        gain.onDragStart = [this] { firstDrag = true; };
        gain.onValueChange = [this]
        {
            session.dragEdit (firstDrag, "Pad volume", [this] (ShowSet& set) { if (juce::isPositiveAndBelow (pad, (int) set.samplePads.size())) set.samplePads[(size_t) pad].gain = (float) gain.getValue(); });
            firstDrag = false;
            gainText.setText (app::gainText ((float) gain.getValue()), juce::dontSendNotification);
        };
        styleSmall (gainText, {});
        hold.onClick = [this] { change ("Pad hold", [this] (SamplePad& p) { p.hold = hold.getToggleState(); }); };
        hold.setTooltip ("On: the sound plays only while you hold the pad, key or note. Off: it plays to its end; pressing again stops it.");
        keyButton.onClick = [this] { learningKey = ! learningKey; learningNote = false; load(); grabKeyboardFocus(); };
        noteButton.onClick = [this] { learningNote = ! learningNote; learningKey = false; session.engine.takeLastNoteIn(); load(); };
        clearKey.onClick = [this] { change ("Pad key", [] (SamplePad& p) { p.key = 0; }); load(); };
        clearNote.onClick = [this] { change ("Pad note", [] (SamplePad& p) { p.midiNote = -1; }); load(); };
        listen.onClick = [this]
        {
            if (const auto* p = get(); p != nullptr && p->file.isNotEmpty()) session.previewFile (session.set().resolve (p->file), Role::Samples);
        };
        styleDestructive (remove);
        remove.onClick = [this]
        {
            change ("Clear the pad", [] (SamplePad& p) { p = SamplePad {}; });
            close();
        };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &name, &fileName, &choose, &gain, &gainText, &hold, &keyButton, &noteButton, &clearKey, &clearNote, &listen, &remove })
            addAndMakeVisible (*c);
        load();
        startTimer (100);
    }

    const SamplePad* get() const
    {
        const auto& pads = session.set().samplePads;
        return juce::isPositiveAndBelow (pad, (int) pads.size()) ? &pads[(size_t) pad] : nullptr;
    }

    void change (const juce::String& what, const std::function<void (SamplePad&)>& fn)
    {
        session.edit (what, [&] (ShowSet& set)
        {
            if ((int) set.samplePads.size() <= pad) set.samplePads.resize ((size_t) pad + 1);
            fn (set.samplePads[(size_t) pad]);
        });
    }

    void load()
    {
        SamplePad p;
        if (const auto* existing = get()) p = *existing;
        if (! name.hasKeyboardFocus (true)) name.setText (p.name, false);
        const bool missing = p.file.isNotEmpty() && ! session.set().resolve (p.file).existsAsFile();
        fileName.setText (p.file.isEmpty() ? juce::String ("(none yet: Choose, or drop a file on the pad)") : p.file + (missing ? "  (missing)" : ""), juce::dontSendNotification);
        fileName.setColour (juce::Label::textColourId, missing ? colours::bad : colours::bright);
        if (! gain.isMouseButtonDown()) gain.setValue (p.gain, juce::dontSendNotification);
        gainText.setText (app::gainText (p.gain), juce::dontSendNotification);
        hold.setToggleState (p.hold, juce::dontSendNotification);
        keyButton.setButtonText (learningKey ? juce::String ("Press the key now...") : p.key != 0 ? "Key: " + juce::KeyPress (p.key).getTextDescription() : juce::String ("Set a key"));
        noteButton.setButtonText (learningNote ? juce::String ("Play the note now...") : p.midiNote >= 0 ? "Note: " + juce::MidiMessage::getMidiNoteName (p.midiNote, true, true, 3) : juce::String ("Learn a note"));
        keyButton.setToggleState (learningKey, juce::dontSendNotification);
        noteButton.setToggleState (learningNote, juce::dontSendNotification);
        const auto inputs = session.engine.padInputs();
        juce::StringArray shown;
        bool allThere = true;
        for (const auto& name : inputs)
        {
            const int at = matchMidiDevice (session.engine.midiInputs(), name);
            allThere = allThere && at >= 0;
            shown.add (at >= 0 ? session.engine.midiInputs()[at] : name + " (not connected)");
        }
        fromButton.setButtonText (shown.isEmpty() ? juce::String ("No MIDI input: pick one...") : shown.joinIntoString (", "));
        fromButton.setColour (juce::TextButton::textColourOffId, ! allThere || (shown.isEmpty() && p.midiNote >= 0) ? colours::bad : colours::text);
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (learningKey && ! k.isKeyCode (juce::KeyPress::escapeKey))
        {
            const int code = k.getKeyCode();
            // not the keys Hedron uses itself
            if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey
                || code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey || (code >= juce::KeyPress::F1Key && code <= juce::KeyPress::F12Key))
                return true;
            change ("Pad key", [code] (SamplePad& p) { p.key = code; });
            learningKey = false;
            load();
            return true;
        }
        if (learningKey) { learningKey = false; load(); return true; }
        return Sheet::keyPressed (k);
    }

    void timerCallback() override
    {
        if (! learningNote) return;
        juce::String from;
        if (const int note = session.engine.takeLastNoteIn (&from); note >= 0)
        {
            change ("Pad note", [note] (SamplePad& p) { p.midiNote = note; });
            // the device the note was played on is the one the pads should listen to
            auto inputs = session.engine.padInputs();
            bool listening = false;
            for (const auto& name : inputs)
                if (const int at = matchMidiDevice (session.engine.midiInputs(), name); at >= 0) listening = listening || session.engine.midiInputs()[at] == from;
            if (! listening && from.isNotEmpty())
            {
                inputs.add (from);
                session.engine.setPadInputs (inputs);
            }
            learningNote = false;
            load();
        }
    }

    void sessionChanged() override { load(); }

    void layout (juce::Rectangle<int> r) override
    {
        intro.setBounds (r.removeFromTop (48));
        auto row = [&r] (juce::Label& label) { auto line = r.removeFromTop (38).withTrimmedBottom (8); label.setBounds (line.removeFromLeft (110)); return line; };
        name.setBounds (row (nameLabel));
        auto f = row (fileLabel);
        choose.setBounds (f.removeFromRight (100));
        f.removeFromRight (8);
        fileName.setBounds (f);
        auto g = row (gainLabel);
        hold.setBounds (g.removeFromRight (150));
        gainText.setBounds (g.removeFromRight (80));
        gain.setBounds (g.withTrimmedRight (8));
        auto k = row (keyLabel);
        keyButton.setBounds (k.removeFromLeft (220));
        k.removeFromLeft (8);
        clearKey.setBounds (k.removeFromLeft (70));
        auto n = row (noteLabel);
        noteButton.setBounds (n.removeFromLeft (220));
        n.removeFromLeft (8);
        clearNote.setBounds (n.removeFromLeft (70));
        fromButton.setBounds (row (fromLabel));
        auto bottom = r.removeFromBottom (34);
        listen.setBounds (bottom.removeFromLeft (120));
        remove.setBounds (bottom.removeFromRight (130));
    }

    AppSession& session;
    int pad;
    bool learningKey = false, learningNote = false, firstDrag = true;
    juce::Label intro, nameLabel, fileLabel, gainLabel, keyLabel, noteLabel, fromLabel, fileName, gainText;
    juce::TextButton fromButton;
    juce::TextEditor name;
    juce::Slider gain;
    juce::ToggleButton hold { "Hold to play" };
    juce::TextButton choose { "Choose..." }, keyButton, noteButton, clearKey { "None" }, clearNote { "None" }, listen { "Listen" }, remove { "Clear the pad" };
    std::unique_ptr<juce::FileChooser> chooser;
};

//==============================================================================
/** What a MIDI track sends in a song: program changes, control changes and notes at bar and beat. */
struct MidiSheet final : Sheet, private juce::ListBoxModel
{
    MidiSheet (AppSession& s, int trackIndex, int songIndex) : Sheet ("MIDI changes", 900, 590), session (s), track (trackIndex), song (songIndex)
    {
        addAndMakeVisible (intro);
        styleSmall (hint, {});
        hint.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (hint);
        for (auto* l : { &songLabel, &deviceLabel, &channelLabel, &timingLabel, &barLabel, &beatLabel, &kindLabel, &numberLabel, &valueLabel }) addAndMakeVisible (*l);
        styleSectionLabel (songLabel, "Song");
        styleSectionLabel (deviceLabel, "Sends to");
        styleSectionLabel (channelLabel, "Channel");
        styleSectionLabel (timingLabel, "Timing");
        styleSectionLabel (barLabel, "Bar");
        styleSectionLabel (beatLabel, "Beat");
        styleSectionLabel (kindLabel, "What");
        styleSectionLabel (numberLabel, "Number");
        styleSectionLabel (valueLabel, "Value");
        songBox.onChange = [this] { song = juce::jmax (0, songBox.getSelectedItemIndex()); selected = -1; load(); };
        deviceBox.onChange = [this]
        {
            const auto name = deviceBox.getSelectedId() == 1 ? juce::String() : deviceBox.getText().upToFirstOccurrenceOf ("  (not connected)", false, false);
            session.edit ("MIDI device", [&] (ShowSet& set) { if (auto* t = get (set)) t->midiDevice = name; });
        };
        channelBox.addItem ("As recorded", 1);
        for (int c = 1; c <= 16; ++c) channelBox.addItem (juce::String (c), c + 1);
        channelBox.onChange = [this] { session.edit ("MIDI channel", [this] (ShowSet& set) { if (auto* t = get (set)) t->midiChannel = channelBox.getSelectedId() - 1; }); };
        channelBox.setTooltip ("As recorded: channel 1, or what the REAPER item had. Pick a number to send everything on that channel.");
        timingBox.onChange = [this]
        {
            const int ms = timingBox.getSelectedId() - kTimingId;
            session.edit ("MIDI timing", [ms, this] (ShowSet& set) { if (auto* t = get (set)) t->playOffset = -0.001 * ms; });
        };
        timingBox.setTooltip ("Sends this track's changes earlier (or later) than they're written, so the device has switched when the "
                              "bar comes. A Helix needs about 67 ms early. The changes still show on the bar they're written on.");
        kindBox.onChange = [this]
        {
            // the number box means something else now: start it where that kind starts
            const int kind = kindBox.getSelectedId();
            if (kind != shownKind && (kind >= kPreset || shownKind >= kPreset)) number.setText (kind == kPreset && helixPresetName (0, model).isNotEmpty() ? helixPresetName (0, model) : kind >= kSnapshot ? "1" : "0", false);
            fieldsChanged();
        };
        number.onTextChange = [this] { updateHint(); };
        for (auto* e : { &bar, &beat, &number, &value })
        {
            styleField (*e);
            e->setInputRestrictions (6, e == &number ? "0123456789abcdABCD" : "0123456789.");
            addAndMakeVisible (*e);
        }
        // (titles: what a screen reader says for a box that has its label beside it)
        bar.setTitle ("Bar");
        beat.setTitle ("Beat");
        number.setTitle ("Number");
        value.setTitle ("Value");
        songBox.setTitle ("Song");
        deviceBox.setTitle ("Sends to");
        channelBox.setTitle ("Channel");
        timingBox.setTitle ("Timing");
        kindBox.setTitle ("What");
        list.setTitle ("Changes list");
        bar.setText ("1", false);
        beat.setText ("1", false);
        number.setText ("0", false);
        value.setText ("0", false);
        list.setModel (this);
        list.setRowHeight (28);
        list.setColour (juce::ListBox::backgroundColourId, colours::bg);
        list.setOutlineThickness (1);
        add.onClick = [this] { addFromFields (false); };
        replace.onClick = [this] { addFromFields (true); };
        styleDestructive (remove);
        remove.onClick = [this]
        {
            if (! juce::isPositiveAndBelow (selected, (int) changes.size())) return;
            const auto c = changes[(size_t) selected];
            session.edit ("Delete MIDI change", [&] (ShowSet& set) { if (auto* t = get (set)) removeMidiChange (*t, c); });
            selected = -1;
            load();
        };
        sendNow.onClick = [this] { send (fromFields()); };
        sendNow.setColour (juce::TextButton::buttonColourId, colours::hot);
        sendNow.setColour (juce::TextButton::textColourOffId, colours::ink);
        sendNow.setTooltip ("Sends what's in the boxes to the device right now.");
        add.setTooltip ("Adds what's in the boxes as a new change.");
        replace.setTooltip ("Changes the selected line to what's in the boxes.");
        styleSmall (status, {});
        for (juce::Component* c : std::initializer_list<juce::Component*> { &songBox, &deviceBox, &channelBox, &timingBox, &kindBox, &list, &add, &replace, &remove, &sendNow, &status })
            addAndMakeVisible (*c);
        load();
    }

    SetTrack* get (ShowSet& set) const { return juce::isPositiveAndBelow (track, (int) set.tracks.size()) ? &set.tracks[(size_t) track] : nullptr; }
    const SetTrack* get() const { const auto& t = session.set().tracks; return juce::isPositiveAndBelow (track, (int) t.size()) ? &t[(size_t) track] : nullptr; }

    void load()
    {
        const auto* t = get();
        if (t == nullptr) { close(); return; }
        styleHeading (title, "MIDI changes: " + t->name);
        songs = songsOf (session.set());
        song = juce::jlimit (0, juce::jmax (0, (int) songs.size() - 1), song);
        songBox.clear (juce::dontSendNotification);
        for (size_t i = 0; i < songs.size(); ++i) songBox.addItem (juce::String ((int) i + 1) + "  " + songs[i].name, (int) i + 1);
        songBox.setSelectedItemIndex (song, juce::dontSendNotification);

        // a Helix or HX gets its own words (Preset, Snapshot, Footswitch) in front of the plain ones
        const auto modelWas = model;
        model = helixModel (t->name, t->midiDevice);
        if (kindBox.getNumItems() == 0 || (model == HelixModel::None) != (modelWas == HelixModel::None))
        {
            const int was = kindBox.getSelectedId();
            kindBox.clear (juce::dontSendNotification);
            if (model != HelixModel::None)
            {
                kindBox.addItem ("Preset", kPreset);
                kindBox.addItem ("Snapshot", kSnapshot);
                kindBox.addItem ("Footswitch", kFootswitch);
                kindBox.addSeparator();
            }
            kindBox.addItem ("Program change", 1);
            kindBox.addItem ("Control change", 2);
            kindBox.addItem ("Note", 3);
            kindBox.setSelectedId (was >= 1 && was <= 3 ? was : model != HelixModel::None ? kPreset : 1, juce::dontSendNotification);
            shownKind = kindBox.getSelectedId();
        }
        styleBody (intro, model != HelixModel::None
                              ? "What this track sends to its device while the song plays. Preset picks one of the Helix's presets, Snapshot a snapshot of the "
                                "preset that's on, Footswitch presses one of its switches. Program change, Control change and Note are the same things as "
                                "plain numbers, for any device. Send now sends it straight away, so you can see the device react."
                              : "What this track sends to its device while the song plays: a program change picks a preset or a sound (program 0 is the first), "
                                "a control change switches something, a note plays. What each number does is in the device's manual. "
                                "Send now sends it straight away, so you can see the device react.", false);

        const auto outs = session.engine.midiOutputs();
        deviceBox.clear (juce::dontSendNotification);
        deviceBox.addItem ("(none)", 1);
        for (int i = 0; i < outs.size(); ++i) deviceBox.addItem (outs[i], i + 2);
        if (t->midiDevice.isEmpty()) deviceBox.setSelectedId (1, juce::dontSendNotification);
        else if (const int at = matchMidiDevice (outs, t->midiDevice); at >= 0) deviceBox.setSelectedId (at + 2, juce::dontSendNotification);
        else { deviceBox.addItem (t->midiDevice + "  (not connected)", 1000); deviceBox.setSelectedId (1000, juce::dontSendNotification); }
        channelBox.setSelectedId (juce::jlimit (0, 16, t->midiChannel) + 1, juce::dontSendNotification);
        timingBox.clear (juce::dontSendNotification);
        const int earlyMs = juce::roundToInt (-1000.0 * t->playOffset);
        for (int ms : midiTimingSteps (earlyMs)) timingBox.addItem (midiTimingText (ms), kTimingId + ms);
        timingBox.setSelectedId (kTimingId + earlyMs, juce::dontSendNotification);

        changes = songs.empty() ? std::vector<MidiChange> {} : midiChanges (*t, songs[(size_t) song]);
        list.updateContent();
        list.repaint();
        if (juce::isPositiveAndBelow (selected, (int) changes.size())) list.selectRow (selected, true, true);
        else list.deselectAllRows();
        replace.setEnabled (juce::isPositiveAndBelow (selected, (int) changes.size()));
        remove.setEnabled (replace.isEnabled());
        add.setEnabled (! songs.empty());
        fieldsChanged();
    }

    void fieldsChanged()
    {
        const int kind = kindBox.getSelectedId();
        shownKind = kind;
        valueLabel.setText (kind == 3 ? "Velocity" : "Value", juce::dontSendNotification);
        value.setEnabled (kind == 2 || kind == 3);
        valueLabel.setEnabled (value.isEnabled());
        value.setVisible (kind < kPreset);          // (the Helix's words need one box only)
        valueLabel.setVisible (kind < kPreset);
        numberLabel.setText (midiNumberCaption (kind, model), juce::dontSendNotification);
        for (auto* l : { &numberLabel, &valueLabel }) l->setText (l->getText().toUpperCase(), juce::dontSendNotification);
        updateHint();
    }

    /** One line under the boxes: what the Helix words send, and what the device will show. */
    void updateHint()
    {
        hint.setText (midiChangeHint (kindBox.getSelectedId(), fromFields(), model), juce::dontSendNotification);
    }

    MidiChange fromFields() const
    {
        auto c = midiChangeFromFields (kindBox.getSelectedId(), number.getText(), value.getText(), model);
        if (! songs.empty())
            c.time = barBeatToTime (session.set().tempo, songs[(size_t) song].start, juce::jmax (1, bar.getText().getIntValue()), juce::jmax (1.0, beat.getText().getDoubleValue()));
        return c;
    }

    void addFromFields (bool replacing)
    {
        if (songs.empty()) return;
        const auto c = fromFields();
        const auto s = songs[(size_t) song];
        if (c.time >= s.end)
        {
            int endBar = 1; double endBeat = 1.0;
            timeToBarBeat (session.set().tempo, s.start, s.end, endBar, endBeat);
            status.setText ("The song ends at bar " + juce::String (endBar) + ".", juce::dontSendNotification);
            return;
        }
        const bool had = replacing && juce::isPositiveAndBelow (selected, (int) changes.size());
        const auto old = had ? changes[(size_t) selected] : MidiChange {};
        session.edit (had ? "Change MIDI change" : "Add MIDI change", [&] (ShowSet& set)
        {
            auto* t = get (set);
            if (t == nullptr) return;
            if (had) removeMidiChange (*t, old);
            addMidiChange (*t, s, c);
        });
        // the new line is the selected one
        if (const auto* t = get())
        {
            changes = midiChanges (*t, s);
            selected = -1;
            for (size_t i = 0; i < changes.size(); ++i)
                if (changes[i].kind == c.kind && changes[i].number == c.number && std::abs (changes[i].time - c.time) < 1.0e-6) selected = (int) i;
        }
        status.setText ({}, juce::dontSendNotification);
        load();
    }

    void send (const MidiChange& c)
    {
        const auto* t = get();
        if (t == nullptr) return;
        if (t->midiDevice.isEmpty()) { status.setText ("Pick the device under Sends to first.", juce::dontSendNotification); return; }
        status.setText (sendMidiChangeNow (*t, c, model, [this] (const juce::String& device, const std::vector<juce::MidiMessage>& m) { return session.engine.sendNow (device, m); }),
                        juce::dontSendNotification);
    }

    // the list
    int getNumRows() override { return (int) changes.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool isSelected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) changes.size()) || songs.empty()) return;
        if (isSelected) { g.setColour (colours::accent.withAlpha (0.22f)); g.fillRect (0, 0, w, h); }
        const auto& c = changes[(size_t) row];
        g.setFont (fonts::mono (15.0f));
        g.setColour (colours::dim);
        g.drawText (barBeatText (session.set().tempo, songs[(size_t) song].start, c.time), 10, 0, 120, h, juce::Justification::centredRight);   // numbers right-aligned
        g.setColour (colours::bright);
        g.drawText (midiChangeText (c, model), 230, 0, w - 240, h, juce::Justification::centredLeft);
    }
    void selectedRowsChanged (int row) override
    {
        selected = row;
        replace.setEnabled (juce::isPositiveAndBelow (selected, (int) changes.size()));
        remove.setEnabled (replace.isEnabled());
        if (! replace.isEnabled() || songs.empty()) return;
        const auto& c = changes[(size_t) row];
        int b = 1; double bt = 1.0;
        timeToBarBeat (session.set().tempo, songs[(size_t) song].start, c.time, b, bt);
        bar.setText (juce::String (b), false);
        beat.setText (std::abs (bt - std::round (bt)) < 0.005 ? juce::String (juce::roundToInt (bt)) : juce::String (bt, 2), false);
        // in the Helix's words when it has some for this change, else as plain numbers
        int what = kWhatProgram;
        juce::String numberText, valueText;
        midiChangeToFields (c, model, what, numberText, valueText);
        kindBox.setSelectedId (what, juce::dontSendNotification);
        number.setText (numberText, false);
        value.setText (juce::String (c.value), false);
        fieldsChanged();
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        if (juce::isPositiveAndBelow (row, (int) changes.size())) send (changes[(size_t) row]);
    }

    void sessionChanged() override
    {
        const auto sig = session.engine.midiOutputs().joinIntoString ("|") + juce::String (session.doc.changeCount());
        if (sig != seen) { seen = sig; load(); }
    }

    void layout (juce::Rectangle<int> r) override
    {
        intro.setBounds (r.removeFromTop (64));
        auto labels = r.removeFromTop (20), boxes = r.removeFromTop (30);
        const int w = r.getWidth();
        songLabel.setBounds (labels.removeFromLeft (w * 34 / 100));
        songBox.setBounds (boxes.removeFromLeft (w * 34 / 100).withTrimmedRight (10));
        deviceLabel.setBounds (labels.removeFromLeft (w * 32 / 100));
        deviceBox.setBounds (boxes.removeFromLeft (w * 32 / 100).withTrimmedRight (10));
        channelLabel.setBounds (labels.removeFromLeft (w * 15 / 100));
        channelBox.setBounds (boxes.removeFromLeft (w * 15 / 100).withTrimmedRight (10));
        timingLabel.setBounds (labels);
        timingBox.setBounds (boxes);
        r.removeFromTop (10);

        auto bottom = r.removeFromBottom (24);
        status.setBounds (bottom);
        r.removeFromBottom (6);
        auto buttons = r.removeFromBottom (34);
        r.removeFromBottom (6);
        hint.setBounds (r.removeFromBottom (22));
        r.removeFromBottom (2);
        auto fields = r.removeFromBottom (30);
        auto fieldLabels = r.removeFromBottom (20);
        r.removeFromBottom (8);
        list.setBounds (r);

        auto place = [&] (juce::Label& l, juce::Component& c, int width)
        {
            l.setBounds (fieldLabels.removeFromLeft (width));
            c.setBounds (fields.removeFromLeft (width).withTrimmedRight (10));
        };
        place (barLabel, bar, 90);
        place (beatLabel, beat, 90);
        place (kindLabel, kindBox, 200);
        place (numberLabel, number, 250);
        place (valueLabel, value, 120);
        // Delete the selected on its own at the left; Add and Change, then Send now at the right
        remove.setBounds (buttons.removeFromLeft (170));
        buttons.removeFromLeft (24);
        add.setBounds (buttons.removeFromLeft (100));
        buttons.removeFromLeft (8);
        replace.setBounds (buttons.removeFromLeft (190));
        sendNow.setBounds (buttons.removeFromRight (130));
    }

    AppSession& session;
    static constexpr int kPreset = kWhatPreset, kSnapshot = kWhatSnapshot, kFootswitch = kWhatFootswitch;   // the What box: after 1 program, 2 control, 3 note
    static constexpr int kTimingId = 10000;   // the Timing box: this + ms early (late is below it)
    int track, song, selected = -1, shownKind = 0;
    HelixModel model = HelixModel::None;
    std::vector<SongInfo> songs;
    std::vector<MidiChange> changes;
    juce::String seen;
    juce::Label intro, songLabel, deviceLabel, channelLabel, timingLabel, barLabel, beatLabel, kindLabel, numberLabel, valueLabel, status, hint;
    juce::ComboBox songBox, deviceBox, channelBox, timingBox, kindBox;
    juce::TextEditor bar, beat, number, value;
    juce::ListBox list;
    juce::TextButton add { "Add" }, replace { "Change the selected" }, remove { "Delete the selected" }, sendNow { "Send now" };
};

//==============================================================================
namespace
{
juce::String bpmText (double bpm)
{
    return std::abs (bpm - std::round (bpm)) < 0.005 ? juce::String (juce::roundToInt (bpm)) : juce::String (bpm, 2).trimCharactersAtEnd ("0");
}

/** The count-in's choices: 0 to 4 and 8 bars (ids 1..6). */
constexpr int countInChoices[] = { 0, 1, 2, 3, 4, 8 };
void fillCountIn (juce::ComboBox& box)
{
    box.clear (juce::dontSendNotification);
    for (int i = 0; i < 6; ++i)
        box.addItem (countInChoices[i] == 0 ? juce::String ("None") : juce::String (countInChoices[i]) + (countInChoices[i] == 1 ? " bar" : " bars"), i + 1);
}
int countInId (double bars)
{
    for (int i = 0; i < 6; ++i) if (std::abs (bars - countInChoices[i]) < 0.02) return i + 1;
    return 0;
}

/** Tap: the tempo of the last run of taps. */
struct Taps
{
    double tap()
    {
        times.push_back (juce::Time::getMillisecondCounterHiRes() * 0.001);
        if (times.size() > 16) times.erase (times.begin());
        const double bpm = tempoFromTaps (times);
        // four taps and more: steady enough to round to a whole number when it's close to one
        return bpm > 0.0 && times.size() >= 4 && std::abs (bpm - std::round (bpm)) < 0.4 ? std::round (bpm) : std::round (bpm * 10.0) / 10.0;
    }
    std::vector<double> times;
};
}

/** A new song from audio files, or more files for a song that's there: what each file is (Hedron's guess to
    confirm), and for a new song its name, tempo, time signature and count-in. */
struct NewSongSheet final : Sheet
{
    NewSongSheet (AppSession& s, const AppSession::SongRequest& r)
        : Sheet (r.toSong < 0 ? "New song" : "More files for the song", 860, r.toSong < 0 ? 640 : 420), session (s), request (r), adding (r.toSong >= 0)
    {
        const auto songs = songsOf (session.set());
        if (adding && juce::isPositiveAndBelow (request.toSong, (int) songs.size())) styleHeading (title, "More files for " + songs[(size_t) request.toSong].name);
        styleBody (intro, adding ? "What is each file? Its role decides which track it goes on and where it plays. They start where the song's sound starts."
                                 : "What is each file? Its role decides where it plays: the click and the cues in the in-ears, the rest on the PA. "
                                   "Then the song's name and its tempo: the metronome, the spoken count-in and the bars follow it.");
        addAndMakeVisible (intro);
        styleSectionLabel (filesLabel, "Its files");
        styleSectionLabel (whatLabel, "What is it?");
        addAndMakeVisible (filesLabel);
        addAndMakeVisible (whatLabel);
        view.setViewedComponent (&list, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        for (size_t i = 0; i < request.files.size(); ++i)
        {
            auto row = std::make_unique<Row>();
            const auto& f = request.files[i];
            row->name.setText (f.file.getFileName(), juce::dontSendNotification);
            row->name.setFont (fonts::mono (15.0f));
            row->name.setTooltip (f.file.getFullPathName());
            styleSmall (row->length, timeText (f.length));
            for (auto k : kRolesListed) row->role.addItem (roleName (k), (int) k + 1);
            row->role.setSelectedId ((int) f.role + 1, juce::dontSendNotification);
            row->role.setTitle ("What is " + f.file.getFileName());
            row->role.onChange = [this, i]
            {
                request.files[i].role = (Role) juce::jlimit (0, kRoles - 1, rows[i]->role.getSelectedId() - 1);
                request.files[i].roleGiven = true;
                rows[i]->note.setText ({}, juce::dontSendNotification);
            };
            styleSmall (row->note, i < request.unsure.size() && request.unsure[i] ? "Hedron wasn't sure about this one" : "");
            row->note.setColour (juce::Label::textColourId, adviceColour());
            for (juce::Component* c : std::initializer_list<juce::Component*> { &row->name, &row->length, &row->role, &row->note }) list.addAndMakeVisible (*c);
            rows.push_back (std::move (row));
        }

        styleSectionLabel (nameLabel, "Name");
        styleSectionLabel (tempoLabel, "Tempo");
        styleSectionLabel (sigLabel, "Time signature");
        styleSectionLabel (countLabel, "Count-in");
        styleSmall (nameHint, "the spoken cue says this name");
        styleSmall (bpmUnit, "BPM");
        styleSmall (slash, "/");
        styleSmall (countHint, "before the song's sound: the click, and \"one, two, three, four\" in the last bar");
        styleSmall (status, {});
        name.setTitle ("name");
        tempo.setTitle ("Tempo");
        num.setTitle ("Beats in a bar");
        den.setTitle ("Beat length");
        countIn.setTitle ("Count-in");
        styleField (name);
        name.setText (request.name, false);
        for (auto* e : { &tempo, &num, &den }) { styleField (*e); e->setInputRestrictions (6, "0123456789."); }
        num.setInputRestrictions (2, "0123456789");
        den.setInputRestrictions (2, "0123456789");
        fillCountIn (countIn);
        countIn.setSelectedId (countInId (2.0), juce::dontSendNotification);
        tapButton.setTriggeredOnMouseDown (true);
        tapButton.setTooltip ("Tap along with the song, four times or more: Hedron writes the tempo into the box.");
        tapButton.onClick = [this]
        {
            if (const double bpm = taps.tap(); bpm > 0.0) { tempo.setText (bpmText (bpm), false); say ("Tapped: " + bpmText (bpm) + " BPM. Keep tapping to make it steadier."); }
            else say ("Tap again, on the beat...");
        };
        // the tempo to start from: the last song's (most sets stay near one tempo), 120 for the first song
        double startBpm = 120.0;
        int startNum = 4, startDen = 4;
        if (! songs.empty())
        {
            const auto last = songTempo (session.set(), (int) songs.size() - 1);
            startBpm = last.bpm; startNum = last.num; startDen = last.den;
            lastBpm = last.bpm;
        }
        sameButton.setTooltip ("The tempo and time signature the last song of the set starts with.");
        sameButton.setEnabled (lastBpm > 0.0);
        sameButton.onClick = [this, startNum, startDen]
        {
            tempo.setText (bpmText (lastBpm), false);
            num.setText (juce::String (startNum), false);
            den.setText (juce::String (startDen), false);
            say ("The last song's tempo: " + bpmText (lastBpm) + " BPM.");
        };
        clickButton.setTooltip ("Measures how far apart the clicks are in the file you called Click.");
        clickButton.onClick = [this] { measureClick (true); };
        tempo.setText (bpmText (startBpm), false);
        num.setText (juce::String (startNum), false);
        den.setText (juce::String (startDen), false);
        say (songs.empty() ? juce::String ("Is 120 right? Type the song's tempo, or tap it.")
                           : "The last song's tempo, " + bpmText (startBpm) + " BPM: is it this song's too? Type it, or tap it.");
        closeButton.setButtonText ("Cancel");
        add.setButtonText (adding ? "Add to the song" : "Add the song");
        add.setColour (juce::TextButton::buttonColourId, colours::accent);
        add.setColour (juce::TextButton::textColourOffId, colours::ink);
        add.onClick = [this] { commit(); };
        addAndMakeVisible (add);
        if (! adding)
        {
            for (juce::Component* c : std::initializer_list<juce::Component*> { &nameLabel, &tempoLabel, &sigLabel, &countLabel, &nameHint, &bpmUnit, &slash, &countHint, &status, &name, &tempo,
                                                                                  &num, &den, &countIn, &tapButton, &sameButton, &clickButton })
                addAndMakeVisible (*c);
            // a click track among the files says the tempo by itself, and silence at the files' start is left out (a
            // moment after the sheet is up: it reads the files)
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<NewSongSheet> (this)]
            {
                if (safe == nullptr) return;
                safe->measureClick (false);
                safe->measureSilence();
            });
            starterShow.setToggleState (true, juce::dontSendNotification);
            starterShow.setTooltip ("Hedron listens to the song and makes its first light show by itself: a part where the music changes "
                                    "(Intro, Verse, Chorus...) with a look for each, and flashes on the snare and the big hits when one of "
                                    "the files is the drums. Change anything afterwards on the Timeline tab; Z takes it back.");
            addAndMakeVisible (starterShow);
            styleSmall (silenceNote, {});
            keepSilence.setTooltip ("Keep the files as they are: the count-in then leads up to the silence, and the music comes later.");
            keepSilence.onClick = [this] { updateSilenceNote(); };
            addChildComponent (silenceNote);
            addChildComponent (keepSilence);
        }
    }

    void say (const juce::String& text, bool bad = false)
    {
        status.setText (text, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, bad ? colours::bad : colours::dim);
    }

    /** Silence at the start of every file: the song starts at its first sound (the same cut from all of them). */
    void measureSilence()
    {
        std::vector<double> silence;
        for (const auto& f : request.files) silence.push_back (leadingSilence (f.file));
        skip = commonSkip (silence);
        silenceNote.setVisible (skip > 0.0);
        keepSilence.setVisible (skip > 0.0);
        updateSilenceNote();
    }

    void updateSilenceNote()
    {
        if (skip <= 0.0) return;
        const auto secs = juce::String (skip, 1) + " s";
        const auto what = request.files.size() == 1 ? request.files[0].file.getFileName() + " starts with " + secs + " of silence"
                                                    : "The files start with " + secs + " of silence (all of them)";
        silenceNote.setText (keepSilence.getToggleState() ? what + ": kept, so the music comes " + secs + " after the count-in."
                                                          : what + ": the song starts at its first sound" + (request.files.size() > 1 ? ", and they stay together." : "."),
                             juce::dontSendNotification);
        silenceNote.setColour (juce::Label::textColourId, keepSilence.getToggleState() ? adviceColour() : colours::dim);
    }

    void measureClick (bool asked)
    {
        for (const auto& f : request.files)
        {
            if (f.role != Role::Click) continue;
            if (const double bpm = session.clickTempo (f.file); bpm > 0.0)
            {
                tempo.setText (bpmText (bpm), false);
                say (bpmText (bpm) + " BPM (from \"" + f.file.getFileName() + "\")");
                return;
            }
            if (asked) say ("Hedron found no steady click in \"" + f.file.getFileName() + "\": type the tempo, or tap it.");
            return;
        }
        if (asked) say ("None of the files is called Click (under What is it?).");
    }

    void commit()
    {
        if (adding)
        {
            const int song = request.toSong;
            const auto files = request.files;
            session.edit ("Add files to the song", [&] (ShowSet& set) { addFilesToSong (set, song, files); });
            act ("done");
            return;
        }
        NewSong how;
        how.bpm = tempo.getText().getDoubleValue();
        how.num = num.getText().getIntValue();
        how.den = den.getText().getIntValue();
        if (how.bpm < 20.0 || how.bpm > 400.0) { say ("The tempo is between 20 and 400 BPM.", true); return; }
        if (how.num < 1 || how.num > 32 || (how.den != 1 && how.den != 2 && how.den != 4 && how.den != 8 && how.den != 16)) { say ("A time signature like 4 / 4, 3 / 4 or 6 / 8.", true); return; }
        how.countInBars = countInChoices[juce::jlimit (0, 5, countIn.getSelectedId() - 1)];
        for (auto& f : request.files)
        {
            f.roleGiven = true;   // what the boxes say is what the user saw
            f.skip = keepSilence.getToggleState() ? 0.0 : skip;
        }
        session.addNewSong (name.getText().trim(), request.files, how, starterShow.getToggleState());
        act ("done");
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.isKeyCode (juce::KeyPress::returnKey)) { commit(); return true; }
        return Sheet::keyPressed (k);
    }

    void layout (juce::Rectangle<int> r) override
    {
        intro.setBounds (r.removeFromTop (48));
        auto bottom = r.removeFromBottom (36);
        add.setBounds (bottom.removeFromRight (190));
        if (! adding) starterShow.setBounds (bottom.removeFromRight (250).withTrimmedRight (12));
        status.setBounds (bottom.withTrimmedRight (12));
        r.removeFromBottom (8);
        if (! adding)
        {
            auto form = r.removeFromBottom (4 * 38);
            auto row = [&form] (juce::Label& label) { auto line = form.removeFromTop (38).withTrimmedBottom (8); label.setBounds (line.removeFromLeft (150)); return line; };
            auto n = row (nameLabel);
            name.setBounds (n.removeFromLeft (330));
            n.removeFromLeft (10);
            nameHint.setBounds (n);
            auto t = row (tempoLabel);
            tempo.setBounds (t.removeFromLeft (80));
            bpmUnit.setBounds (t.removeFromLeft (46));
            tapButton.setBounds (t.removeFromLeft (70));
            t.removeFromLeft (8);
            sameButton.setBounds (t.removeFromLeft (200));
            t.removeFromLeft (8);
            clickButton.setBounds (t.removeFromLeft (200));
            auto g = row (sigLabel);
            num.setBounds (g.removeFromLeft (46));
            slash.setBounds (g.removeFromLeft (18));
            den.setBounds (g.removeFromLeft (46));
            auto c = row (countLabel);
            countIn.setBounds (c.removeFromLeft (110));
            c.removeFromLeft (10);
            countHint.setBounds (c);
            r.removeFromBottom (8);
            auto quiet = r.removeFromBottom (30);
            keepSilence.setBounds (quiet.removeFromRight (250));
            silenceNote.setBounds (quiet);
            r.removeFromBottom (6);
        }
        auto head = r.removeFromTop (20);
        whatLabel.setBounds (head.withLeft (head.getX() + roleX (head.getWidth())));
        filesLabel.setBounds (head);
        view.setBounds (r);
        const int w = r.getWidth() - 12;
        list.setSize (w, (int) rows.size() * 34);
        int y = 0;
        for (auto& row : rows)
        {
            auto line = juce::Rectangle<int> (0, y, w, 34).withTrimmedBottom (6);
            y += 34;
            auto left = line.removeFromLeft (roleX (w));
            row->length.setBounds (left.removeFromRight (60));
            row->name.setBounds (left);
            row->role.setBounds (line.removeFromLeft (170));
            line.removeFromLeft (10);
            row->note.setBounds (line);
        }
    }
    static int roleX (int width) { return juce::jmin (430, width * 48 / 100); }

    struct Row { juce::Label name, length, note; juce::ComboBox role; };
    AppSession& session;
    AppSession::SongRequest request;
    const bool adding;
    double lastBpm = 0.0;
    Taps taps;
    juce::Label intro, filesLabel, whatLabel, nameLabel, tempoLabel, sigLabel, countLabel, nameHint, bpmUnit, slash, countHint, status;
    juce::Viewport view;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextEditor name, tempo, num, den;
    juce::ComboBox countIn;
    juce::TextButton tapButton { "Tap" }, sameButton { "Same as the last song" }, clickButton { "From the click track" }, add;
    juce::Label silenceNote;
    juce::ToggleButton keepSilence { "Keep the silence at the start" };
    juce::ToggleButton starterShow { "Make a starter light show" };
    double skip = 0.0;                 // file seconds left out at the start of every file
};

//==============================================================================
/** A song's settings: its name, the tempo and time signature it starts with, the count-in, the tempo changes inside
    it, and which tracks it has. */
struct SongSheet final : Sheet, private juce::ListBoxModel
{
    SongSheet (AppSession& s, int songIndex) : Sheet ("Song", 880, 660), session (s)
    {
        const auto songs = songsOf (session.set());
        if (juce::isPositiveAndBelow (songIndex, (int) songs.size())) region = session.set().markers[(size_t) songs[(size_t) songIndex].marker].number;
        styleBody (intro, "How the song starts. The metronome, the spoken count-in and the bars follow the tempo; the song's sounds, MIDI changes and "
                          "lights stay where they are against each other. A longer or shorter count-in moves the song's sound, and the songs after it, along.");
        addAndMakeVisible (intro);
        styleSectionLabel (nameLabel, "Name");
        styleSectionLabel (tempoLabel, "Tempo at its start");
        styleSectionLabel (sigLabel, "Time signature");
        styleSectionLabel (countLabel, "Count-in");
        styleSectionLabel (changesLabel, "Tempo changes inside the song");
        styleSectionLabel (tracksLabel, "Its tracks");
        styleSectionLabel (barLabel, "From bar");
        styleSectionLabel (newTempoLabel, "Tempo");
        styleSectionLabel (newSigLabel, "Time signature (empty: stays)");
        styleSmall (nameHint, "the spoken cue says this name");
        styleSectionLabel (coloursLabel, "Light colours");
        styleSmall (coloursHint, "main, accent, neutral: the song's looks keep to them");
        colours.onChange = [this] (const SongPalette& p)
        {
            const int at = index();
            if (at < 0) return;
            if (! session.setSongColours (at, p)) { say ("This song has no light show yet.", true); return; }
            say (p.isSet() ? "The song's lights in " + p.name + ". Parts from markers picks looks in them; Undo (Cmd/Ctrl+Z) takes it back."
                           : "The song's looks in their own colours.");
        };
        for (auto* c : std::initializer_list<juce::Component*> { &coloursLabel, &coloursHint, &colours }) addAndMakeVisible (*c);
        styleSmall (bpmUnit, "BPM");
        styleSmall (slash, "/");
        styleSmall (slash2, "/");
        styleSmall (countHint, {});
        styleSmall (status, {});
        styleSmall (tracksText, {});
        tracksText.setJustificationType (juce::Justification::topLeft);
        name.setTitle ("Song name");
        tempo.setTitle ("Tempo");
        num.setTitle ("Beats in a bar");
        den.setTitle ("Beat length");
        countIn.setTitle ("Count-in");
        bar.setTitle ("From bar");
        newTempo.setTitle ("New tempo");
        newNum.setTitle ("New beats in a bar");
        newDen.setTitle ("New beat length");
        list.setTitle ("Tempo changes list");
        styleField (name);
        for (auto* e : { &tempo, &num, &den, &bar, &newTempo, &newNum, &newDen }) { styleField (*e); e->setInputRestrictions (6, "0123456789."); }
        for (auto* e : { &num, &den, &newNum, &newDen, &bar }) e->setInputRestrictions (4, "0123456789");
        for (auto* e : { &name, &tempo, &num, &den }) e->onTextChange = [this] { edited = true; markApply(); };
        countIn.onChange = [this] { edited = true; markApply(); };
        tapButton.setTriggeredOnMouseDown (true);
        tapButton.setTooltip ("Tap along with the song, four times or more: Hedron writes the tempo into the box. Apply sets it.");
        tapButton.onClick = [this]
        {
            if (const double bpm = taps.tap(); bpm > 0.0) { tempo.setText (bpmText (bpm), true); say ("Tapped: " + bpmText (bpm) + " BPM. Apply sets it."); }
            else say ("Tap again, on the beat...");
        };
        clickButton.setTooltip ("Measures how far apart the clicks are in the song's click track.");
        clickButton.onClick = [this]
        {
            const auto file = clickFile();
            if (file == juce::File()) { say ("This song has no click track (a track whose role is Click)."); return; }
            if (const double bpm = session.clickTempo (file); bpm > 0.0) { tempo.setText (bpmText (bpm), true); say (bpmText (bpm) + " BPM (from \"" + file.getFileName() + "\"). Apply sets it."); }
            else say ("Hedron found no steady click in \"" + file.getFileName() + "\".");
        };
        apply.onClick = [this] { applyHead(); };
        levelsButton.setTooltip ("This song's level on each of its tracks, and Match loudness.");
        levelsButton.onClick = [this] { if (index() >= 0) act ("levels:" + juce::String (index())); };
        addAndMakeVisible (levelsButton);
        apply.setTooltip ("Sets the name, the tempo, the time signature and the count-in. One step for Undo.");
        styleSectionLabel (endLabel, "At the end");
        styleSmall (endHint, {});
        atEnd.setTitle ("At the end");
        atEnd.addItem ("Fade to the between-songs look", 1);
        atEnd.addItem ("Hold the last look", 2);
        atEnd.addItem ("Blackout", 3);
        atEnd.setTooltip ("What the lights do when the song is over and the set waits for PLAY: a warm front light to talk to the crowd "
                          "(it fades in over 2 to 3 seconds), the song's last look as it is, or dark. PLAY brings the next song's lights.");
        atEnd.onChange = [this]
        {
            const int at = index();
            const int id = atEnd.getSelectedId();
            if (at < 0 || id < 1) return;
            session.setSongEnd (at, id == 2 ? SongEnd::Hold : id == 3 ? SongEnd::Blackout : SongEnd::Between);
        };
        addAndMakeVisible (endLabel);
        addAndMakeVisible (atEnd);
        addAndMakeVisible (endHint);
        list.setModel (this);
        list.setRowHeight (28);
        list.setColour (juce::ListBox::backgroundColourId, colours::bg);
        list.setOutlineThickness (1);
        addChange.setTooltip ("From this bar on (counted in the song, the count-in included) the song has this tempo. A change that's at that bar already is replaced.");
        addChange.onClick = [this] { addTempoChange(); };
        styleDestructive (removeChange);
        removeChange.onClick = [this] { removeTempoChange(); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &nameLabel, &tempoLabel, &sigLabel, &countLabel, &changesLabel, &tracksLabel, &barLabel, &newTempoLabel, &newSigLabel,
                                                                              &nameHint, &bpmUnit, &slash, &slash2, &countHint, &status, &tracksText, &name, &tempo, &num, &den, &countIn,
                                                                              &tapButton, &clickButton, &apply, &list, &bar, &newTempo, &newNum, &newDen, &addChange, &removeChange })
            addAndMakeVisible (*c);
        styleSmall (soundText, {});
        addChildComponent (soundText);
        addChildComponent (startSound);
        startSound.setTooltip ("Leaves out the silence at the start of the song's files (the same amount from each, so they stay together): "
                               "the music then starts right after the count-in.");
        startSound.onClick = [this]
        {
            const auto keys = soundKeys;
            const auto first = soundFirst;
            double cut = 0.0;
            juce::String problem;
            auto next = session.set();
            problem = startAtFirstSound (next, keys, first, true, &cut);
            if (problem.isEmpty()) session.edit ("Start at the first sound", [&] (ShowSet& set) { set = std::move (next); });
            say (problem.isNotEmpty() ? problem : juce::String (cut, 1) + " s of silence left out: the music starts right after the count-in.", problem.isNotEmpty());
            load (false);
        };
        load (true);
    }

    /** The song's place in the set now (it's found by its region's number), -1 when it's gone. */
    int index() const
    {
        const auto songs = songsOf (session.set());
        for (size_t i = 0; i < songs.size(); ++i)
            if (session.set().markers[(size_t) songs[i].marker].number == region) return (int) i;
        return -1;
    }

    juce::File clickFile() const
    {
        const int at = index();
        if (at < 0) return {};
        const auto sg = songsOf (session.set())[(size_t) at];
        for (const auto& t : session.set().tracks)
            if (t.kind == SetTrack::Kind::Audio && t.role == Role::Click)
                for (const auto& c : t.clips)
                    if (c.position >= sg.start - 1.0e-6 && c.position < sg.end) return session.set().resolve (c.file);
        return {};
    }

    void say (const juce::String& text, bool bad = false)
    {
        status.setText (text, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, bad ? colours::bad : colours::dim);
    }

    void markApply()
    {
        apply.setColour (juce::TextButton::buttonColourId, edited ? colours::accent : colours::panelHi);
        apply.setColour (juce::TextButton::textColourOffId, edited ? colours::ink : colours::text);
        apply.setEnabled (edited);
    }

    void load (bool fields)
    {
        const int at = index();
        if (at < 0) { close(); return; }
        const auto& set = session.set();
        const auto sg = songsOf (set)[(size_t) at];
        now = songTempo (set, at);
        styleHeading (title, "Song: " + sg.name);
        if (fields)
        {
            name.setText (sg.name, false);
            tempo.setText (bpmText (now.bpm), false);
            num.setText (juce::String (now.num), false);
            den.setText (juce::String (now.den), false);
            fillCountIn (countIn);
            const int id = countInId (now.countIn);
            if (now.countIn < 0.0) countIn.setTextWhenNothingSelected ("(no audio)");
            else if (id == 0) { countIn.addItem ("As it is (" + juce::String (now.countIn, 1) + " bars)", 100); countIn.setSelectedId (100, juce::dontSendNotification); }
            if (id > 0) countIn.setSelectedId (id, juce::dontSendNotification);
            countIn.setEnabled (now.countIn >= 0.0);
            countHint.setText (now.countIn < 0.0 ? "the song has no audio yet: nothing to count in to"
                                                 : "before the song's sound: the click, and \"one, two, three, four\" in the last bar", juce::dontSendNotification);
            edited = false;
            markApply();
        }
        {
            // the lights after the song; one that goes on into the next has no pause for them
            const auto* o = set.findOptions (region);
            const bool goesOn = o != nullptr && o->goOn;
            const auto end = o != nullptr ? o->atEnd : SongEnd::Between;
            atEnd.setSelectedId (end == SongEnd::Hold ? 2 : end == SongEnd::Blackout ? 3 : 1, juce::dontSendNotification);
            atEnd.setEnabled (! goesOn);
            endHint.setText (goesOn ? "it goes on into the next song: no pause, the lights go on with it"
                                    : "the lights while the set waits for PLAY", juce::dontSendNotification);
        }
        clickButton.setVisible (clickFile() != juce::File());
        if (! colours.box.isPopupActive()) colours.setPalette (session.songColours (at));
        list.updateContent();
        list.repaint();
        removeChange.setEnabled (juce::isPositiveAndBelow (list.getSelectedRow(), (int) now.changes.size()));
        juce::StringArray names;
        for (int t : tracksInSong (set, sg))
        {
            const auto& tr = set.tracks[(size_t) t];
            const auto kind = trackKindLabel (tr);
            names.add (tr.name.equalsIgnoreCase (kind) ? tr.name : tr.name + " (" + kind + ")");
        }
        tracksText.setText (names.isEmpty() ? juce::String ("None yet. Drop audio files on the song in the list, or on a track.")
                                            : names.joinIntoString (",  ") + ".   " + timeText (sg.end - sg.start) + " long.", juce::dontSendNotification);
        measureSilence (at);
        seen = session.doc.changeCount();
    }

    /** Silence before the song's first sound (in the clips that start where its sound starts, all of them): a line
        that says so, and Start at the first sound. */
    void measureSilence (int at)
    {
        const auto& set = session.set();
        const auto sg = songsOf (set)[(size_t) at];
        const double sound = songSoundStart (set, sg);
        soundKeys.clear();
        soundFirst.clear();
        double least = 1.0e12;
        for (const auto& k : songClips (set, at))
        {
            const auto* c = findClip (set, k);
            if (c == nullptr || std::abs (c->position - sound) > 0.001) continue;
            const double first = firstSoundAt (set.resolve (c->file), c->offset);
            soundKeys.push_back (k);
            soundFirst.push_back (first);
            least = std::min (least, clipSilence (*c, first));
        }
        const bool quiet = ! soundKeys.empty() && least > 0.05 && least < 1.0e11;
        soundText.setText (quiet ? "The sound starts " + juce::String (least, 1) + " s into the file" + (soundKeys.size() > 1 ? "s" : "")
                                       + ": the count-in leads up to silence."
                                 : juce::String(), juce::dontSendNotification);
        soundText.setColour (juce::Label::textColourId, adviceColour());
        soundText.setVisible (quiet);
        startSound.setVisible (quiet);
    }

    /** The fields as a tempo; false (and why, in the status line) when they make no sense. */
    bool headFromFields (SongTempo& t, int& bars)
    {
        t = now;
        t.bpm = tempo.getText().getDoubleValue();
        t.num = num.getText().getIntValue();
        t.den = den.getText().getIntValue();
        if (t.bpm < 20.0 || t.bpm > 400.0) { say ("The tempo is between 20 and 400 BPM.", true); return false; }
        if (t.num < 1 || t.num > 32 || (t.den != 1 && t.den != 2 && t.den != 4 && t.den != 8 && t.den != 16)) { say ("A time signature like 4 / 4, 3 / 4 or 6 / 8.", true); return false; }
        const int id = countIn.getSelectedId();
        bars = id >= 1 && id <= 6 && id != countInId (now.countIn) ? countInChoices[id - 1] : -1;
        return true;
    }

    void applyHead()
    {
        const int at = index();
        SongTempo t;
        int bars = -1;
        if (at < 0 || ! headFromFields (t, bars)) return;
        if (stopFirst()) return;
        session.applySongSettings (at, name.getText(), t, bars);
        say ("Set. Undo (Cmd/Ctrl+Z) takes it back.");
        load (true);
    }

    /** While the set plays a song's tempo and count-in stay as they are (its sound and the songs after it would move
        under the play head). */
    bool stopFirst()
    {
        if (! session.isPlaying()) return false;
        say ("Stop the set first: this moves the song's sound and the songs after it.", true);
        return true;
    }

    void addTempoChange()
    {
        const int at = index();
        SongTempo t;
        int bars = -1;
        if (at < 0 || ! headFromFields (t, bars)) return;
        const int atBar = bar.getText().getIntValue();
        const double bpm = newTempo.getText().getDoubleValue();
        const int n = newNum.getText().getIntValue(), d = newDen.getText().getIntValue();
        if (atBar < 2) { say ("From which bar? (Bar 1 is the song's start: that's the tempo at the top.)", true); return; }
        if (bpm < 20.0 || bpm > 400.0) { say ("The new tempo is between 20 and 400 BPM.", true); return; }
        if ((n > 0 || d > 0) && (n < 1 || n > 32 || (d != 1 && d != 2 && d != 4 && d != 8 && d != 16))) { say ("A time signature like 3 / 4 or 6 / 8, or leave both boxes empty.", true); return; }
        if (stopFirst()) return;
        if (edited) session.applySongSettings (at, name.getText(), t, bars);   // what's in the boxes at the top first: the bars count from it
        const auto& set = session.set();
        const auto sg = songsOf (set)[(size_t) at];
        int endBar = 1; double endBeat = 1.0;
        timeToBarBeat (set.tempo, sg.start, sg.end, endBar, endBeat);
        if (atBar > endBar) { say ("The song ends at bar " + juce::String (endBar) + ".", true); load (true); return; }
        t = songTempo (set, at);
        SongTempo::Change c;
        c.qn = songQnAt (set, at, atBar, 1.0);
        c.bpm = bpm;
        c.num = n > 0 ? n : 0;
        c.den = n > 0 ? d : 0;
        t.changes.erase (std::remove_if (t.changes.begin(), t.changes.end(), [&c] (const SongTempo::Change& o) { return std::abs (o.qn - c.qn) < 1.0e-3; }), t.changes.end());
        t.changes.push_back (c);
        session.applySongSettings (at, name.getText(), t, -1);
        say ("From bar " + juce::String (atBar) + ": " + bpmText (bpm) + " BPM.");
        load (true);
    }

    void removeTempoChange()
    {
        const int at = index(), row = list.getSelectedRow();
        if (at < 0 || ! juce::isPositiveAndBelow (row, (int) now.changes.size())) return;
        if (stopFirst()) return;
        auto t = now;
        t.changes.erase (t.changes.begin() + row);
        session.applySongSettings (at, {}, t, -1);
        list.deselectAllRows();
        load (! edited);
    }

    int getNumRows() override { return (int) now.changes.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool isSelected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) now.changes.size())) return;
        if (isSelected) { g.setColour (colours::accent.withAlpha (0.22f)); g.fillRect (0, 0, w, h); }
        const auto& c = now.changes[(size_t) row];
        const bool onBar = std::abs (c.beat - 1.0) < 0.005;
        g.setFont (fonts::mono (15.0f));
        g.setColour (colours::dim);
        // the numbers right-aligned in their columns: bar (and beat), then the tempo
        g.drawText ("Bar", 10, 0, 40, h, juce::Justification::centredLeft);
        g.drawText (juce::String (c.bar) + (onBar ? juce::String() : "." + (std::abs (c.beat - std::round (c.beat)) < 0.005 ? juce::String (juce::roundToInt (c.beat)) : juce::String (c.beat, 2))), 50, 0, 80, h, juce::Justification::centredRight);
        g.setColour (colours::bright);
        g.drawText (bpmText (c.bpm), 140, 0, 76, h, juce::Justification::centredRight);
        g.drawText (" BPM" + (c.num > 0 ? ",  " + juce::String (c.num) + " / " + juce::String (c.den) : juce::String())
                        + (c.linear ? "   (glides to the next tempo)" : ""), 220, 0, w - 230, h, juce::Justification::centredLeft);
    }
    void selectedRowsChanged (int row) override
    {
        removeChange.setEnabled (juce::isPositiveAndBelow (row, (int) now.changes.size()));
        if (! removeChange.isEnabled()) return;
        const auto& c = now.changes[(size_t) row];
        bar.setText (juce::String (c.bar), false);
        newTempo.setText (bpmText (c.bpm), false);
        newNum.setText (c.num > 0 ? juce::String (c.num) : juce::String(), false);
        newDen.setText (c.num > 0 ? juce::String (c.den) : juce::String(), false);
    }

    void sessionChanged() override
    {
        if (session.doc.changeCount() != seen) load (! edited);   // (an Undo while the sheet is up)
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.isKeyCode (juce::KeyPress::returnKey) && edited) { applyHead(); return true; }
        return Sheet::keyPressed (k);
    }

    void layout (juce::Rectangle<int> r) override
    {
        intro.setBounds (r.removeFromTop (64));
        auto row = [&r] (juce::Label& label) { auto line = r.removeFromTop (38).withTrimmedBottom (8); label.setBounds (line.removeFromLeft (190)); return line; };
        auto n = row (nameLabel);
        name.setBounds (n.removeFromLeft (330));
        n.removeFromLeft (10);
        nameHint.setBounds (n);
        auto t = row (tempoLabel);
        tempo.setBounds (t.removeFromLeft (80));
        bpmUnit.setBounds (t.removeFromLeft (46));
        tapButton.setBounds (t.removeFromLeft (70));
        t.removeFromLeft (8);
        clickButton.setBounds (t.removeFromLeft (200));
        auto g = row (sigLabel);
        num.setBounds (g.removeFromLeft (46));
        slash.setBounds (g.removeFromLeft (18));
        den.setBounds (g.removeFromLeft (46));
        auto c = row (countLabel);
        countIn.setBounds (c.removeFromLeft (190));
        c.removeFromLeft (10);
        apply.setBounds (c.removeFromRight (110));
        countHint.setBounds (c.withTrimmedRight (8));
        auto e = row (endLabel);
        atEnd.setBounds (e.removeFromLeft (290));
        e.removeFromLeft (10);
        endHint.setBounds (e);
        auto lc = row (coloursLabel);
        colours.setBounds (lc.removeFromLeft (330));
        lc.removeFromLeft (10);
        coloursHint.setBounds (lc);

        auto bottom = r.removeFromBottom (22);
        status.setBounds (bottom);
        r.removeFromBottom (4);
        {
            auto line = r.removeFromBottom (30);
            startSound.setBounds (line.removeFromRight (230).reduced (0, 2));
            soundText.setBounds (line);
        }
        {
            auto line = r.removeFromBottom (40);
            levelsButton.setBounds (line.removeFromRight (120).withHeight (30));
            line.removeFromRight (10);
            tracksText.setBounds (line);
        }
        tracksLabel.setBounds (r.removeFromBottom (20));
        r.removeFromBottom (6);
        auto fields = r.removeFromBottom (30);
        auto fieldLabels = r.removeFromBottom (20);
        r.removeFromBottom (6);
        changesLabel.setBounds (r.removeFromTop (20));
        list.setBounds (r);
        barLabel.setBounds (fieldLabels.removeFromLeft (100));
        bar.setBounds (fields.removeFromLeft (100).withTrimmedRight (10));
        newTempoLabel.setBounds (fieldLabels.removeFromLeft (100));
        newTempo.setBounds (fields.removeFromLeft (100).withTrimmedRight (10));
        newSigLabel.setBounds (fieldLabels.removeFromLeft (300));
        newNum.setBounds (fields.removeFromLeft (46));
        slash2.setBounds (fields.removeFromLeft (18));
        newDen.setBounds (fields.removeFromLeft (46));
        // Add the change at the end, Delete the selected apart from it
        addChange.setBounds (fields.removeFromRight (150));
        fields.removeFromRight (16);
        removeChange.setBounds (fields.removeFromRight (180));
    }

    AppSession& session;
    int region = -1, seen = -1;
    bool edited = false;
    SongTempo now;
    Taps taps;
    juce::Label intro, nameLabel, tempoLabel, sigLabel, countLabel, changesLabel, tracksLabel, barLabel, newTempoLabel, newSigLabel, nameHint, bpmUnit, slash, slash2, countHint, status,
                tracksText, endLabel, endHint;
    juce::TextEditor name, tempo, num, den, bar, newTempo, newNum, newDen;
    juce::TextButton levelsButton { "Levels..." };
    juce::ComboBox countIn, atEnd;
    juce::ListBox list;
    juce::TextButton tapButton { "Tap" }, clickButton { "From the click track" }, apply { "Apply" }, addChange { "Add the change" }, removeChange { "Delete the selected" };
    juce::Label soundText;
    juce::TextButton startSound { "Start at the first sound" };
    juce::Label coloursLabel, coloursHint;
    PalettePicker colours;          // the light show's colours for the song
    std::vector<ClipKey> soundKeys;
    std::vector<double> soundFirst;
};

//==============================================================================
//==============================================================================
/** Set > Save as a REAPER project...: which place's outputs, what doesn't go over, then where (the file dialog);
    afterwards what came over to REAPER, and Show in Finder. */
struct RppExportSheet final : Sheet, private juce::Timer
{
    explicit RppExportSheet (AppSession& s) : Sheet ("Save as a REAPER project", 820, 600), session (s)
    {
        styleBody (intro, "Hedron writes this set as a REAPER project (.RPP) that REAPER opens and plays like your own: the songs as "
                          "regions, the tempo, every track with its files and outputs, the Helix changes, the light show in the Hedron plugin, "
                          "the click and the spoken cues. Wait for PLAY: a stop marker before the next song. Your set isn't changed.");
        addAndMakeVisible (intro);
        styleSectionLabel (placeLabel, "Outputs as in");
        addAndMakeVisible (placeLabel);
        const auto places = session.layouts();
        const auto current = session.layout().name;
        for (size_t i = 0; i < places.size(); ++i)
        {
            place.addItem (places[i].name, (int) i + 1);
            if (places[i].name == current) place.setSelectedId ((int) i + 1, juce::dontSendNotification);
        }
        if (place.getSelectedId() == 0 && ! places.empty()) place.setSelectedId (1, juce::dontSendNotification);
        place.setTitle ("Outputs as in");
        place.setTooltip ("Each track goes to the outputs its role has in this place (the click to the in-ears, the backing track to the PA...), as hardware outputs in REAPER.");
        place.onChange = [this] { refreshLosses(); };
        addAndMakeVisible (place);
        styleSectionLabel (lossLabel, "Not in REAPER, or different");
        addAndMakeVisible (lossLabel);
        losses.setMultiLine (true);
        losses.setReadOnly (true);
        losses.setFont (fonts::mono (14.0f));
        losses.setTitle ("Not in REAPER");
        addAndMakeVisible (losses);
        styleSmall (voices, {});
        addAndMakeVisible (voices);
        save.setColour (juce::TextButton::buttonColourId, colours::accent);
        save.setColour (juce::TextButton::textColourOffId, colours::ink);
        save.setTooltip ("Asks where to write it (next to the set, as \"<set> (from Hedron).RPP\"), then writes it and says what came over.");
        save.onClick = [this] { pickTarget(); };
        addAndMakeVisible (save);

        report.setMultiLine (true);
        report.setReadOnly (true);
        report.setFont (fonts::mono (14.0f));
        report.setScrollbarsShown (true);
        report.setTitle ("What came over to REAPER");
        addChildComponent (report);
        reveal.setTooltip ("Shows the REAPER project in the Finder (Explorer on Windows).");
        reveal.onClick = [this] { if (session.lastExport.existsAsFile()) session.lastExport.revealToUser(); };
        addChildComponent (reveal);

        // the spoken cues' voice files that aren't made yet: made now, so they go into the project
        if (session.voicesMissing() > 0) session.makeVoices();
        refreshLosses();
        timerCallback();
        startTimer (500);
    }

    juce::String placeName() const { return place.getText(); }

    void refreshLosses()
    {
        OutputLayout chosen = session.layout();
        for (const auto& l : session.layouts()) if (l.name == placeName()) chosen = l;
        juce::String text;
        for (const auto& l : rppExportLosses (session.set(), chosen)) text << "- " << l << "\n";
        losses.setText (text.trimEnd(), false);
    }

    void timerCallback() override
    {
        const int missing = session.voicesMissing();
        const bool making = session.makingVoices();
        voices.setText (missing == 0 ? juce::String()
                        : making ? "Making the voice files for the spoken cues (" + juce::String (missing) + " to go): wait for them, or they're left out."
                                 : juce::String (missing) + " spoken cue(s) have no voice file (" + session.voiceProblem + "): they're left out of the project.",
                        juce::dontSendNotification);
        voices.setColour (juce::Label::textColourId, missing > 0 ? adviceColour() : colours::dim);
    }

    void pickTarget()
    {
        const auto start = session.reaperExportTarget();
        pickFiles (chooser, "Save as a REAPER project", start, "*.RPP;*.rpp",
                   juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                   [safe = juce::Component::SafePointer<RppExportSheet> (this)] (const juce::Array<juce::File>& picked)
        {
            if (safe == nullptr || picked.isEmpty() || picked.getFirst() == juce::File()) return;
            auto f = picked.getFirst();
            if (! f.hasFileExtension ("rpp")) f = f.withFileExtension ("RPP");
            juce::String text;
            const bool ok = safe->session.exportReaperProject (f, safe->placeName(), text);
            safe->showReport (text, ok);
        });
    }

    void showReport (const juce::String& text, bool ok)
    {
        stopTimer();
        styleHeading (title, ok ? "What came over to REAPER" : "Couldn't save as a REAPER project");
        for (juce::Component* c : std::initializer_list<juce::Component*> { &intro, &placeLabel, &place, &lossLabel, &losses, &voices, &save }) c->setVisible (false);
        report.setText (text, false);
        report.setVisible (true);
        reveal.setVisible (ok);
        resized();
    }

    void layout (juce::Rectangle<int> r) override
    {
        if (report.isVisible())
        {
            auto row = r.removeFromBottom (32);
            reveal.setBounds (row.removeFromLeft (180));
            r.removeFromBottom (8);
            report.setBounds (r);
            return;
        }
        intro.setBounds (r.removeFromTop (66));
        r.removeFromTop (6);
        auto row = r.removeFromTop (30);
        placeLabel.setBounds (row.removeFromLeft (140));
        place.setBounds (row.removeFromLeft (320));
        r.removeFromTop (10);
        auto bottom = r.removeFromBottom (32);
        save.setBounds (bottom.removeFromRight (280));
        r.removeFromBottom (6);
        voices.setBounds (r.removeFromBottom (36));
        lossLabel.setBounds (r.removeFromTop (20));
        losses.setBounds (r);
    }

    AppSession& session;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Label intro, placeLabel, lossLabel, voices;
    juce::ComboBox place;
    juce::TextEditor losses, report;
    juce::TextButton save { "Save as a REAPER project..." }, reveal { "Show in Finder" };
};

struct TextSheet final : Sheet
{
    TextSheet (const juce::String& t, const juce::String& text) : Sheet (t, 820, 500)
    {
        box.setMultiLine (true);
        box.setReadOnly (true);
        box.setFont (fonts::mono (15.0f));
        box.setText (text, false);
        addAndMakeVisible (box);
    }
    void layout (juce::Rectangle<int> r) override { box.setBounds (r); }
    juce::TextEditor box;
};

//==============================================================================
/** REC's setup for the place in use: the interface's inputs with a live meter each, tick and name what to keep,
    Check levels, where the takes go, the whole rehearsal. Then the recordings (and drum stems from a take). */
struct RecordSheet final : Sheet, private juce::Timer, private juce::ListBoxModel
{
    RecordSheet (AppSession& s, const juce::String& page) : Sheet ("Record", 980, 760), session (s)
    {
        session.setRecordSetupOpen (true);
        styleBody (intro, {});
        addAndMakeVisible (intro);
        styleSmall (interfaceLine, {});
        addAndMakeVisible (interfaceLine);
        view.setViewedComponent (&holder, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        tickAll.onClick = [this] { for (auto& r : rows) r->tick.setToggleState (true, juce::dontSendNotification); commit(); };
        tickNone.onClick = [this] { for (auto& r : rows) r->tick.setToggleState (false, juce::dontSendNotification); commit(); };
        check.setTooltip ("Listens for 10 seconds (play or speak into every ticked input meanwhile) and says which inputs stay silent and which clip.");
        check.onClick = [this] { startCheck(); };
        styleSmall (checkLine, {});
        checkLine.setJustificationType (juce::Justification::topLeft);
        styleSmall (folderLine, {});
        folder.setTooltip ("Where the takes go: a folder per take, named by date, time, set and place.");
        folder.onClick = [this]
        {
            pickFiles (chooser, "The folder for the recordings", session.settings.recordingsFolder(), {},
                       juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                       [safe = juce::Component::SafePointer<RecordSheet> (this)] (const juce::Array<juce::File>& picked)
            {
                if (safe == nullptr || picked.isEmpty()) return;
                const auto f = picked.getFirst();
                if (! f.isDirectory() && f.createDirectory().failed()) return;
                safe->session.settings.setRecordingsFolder (f);
                safe->refresh();
            });
        };
        whole.setButtonText ("Record the whole rehearsal: one take from the first PLAY until REC is switched off, through the stops and the talk between songs");
        whole.onClick = [this] { session.settings.setRecordWhole (whole.getToggleState()); refresh(); };
        styleSmall (diskLine, {});
        takesButton.onClick = [this] { showPage ("takes"); };
        back.onClick = [this] { showPage ("record"); };
        reveal.onClick = [this] { if (const auto f = selectedTake(); f.isDirectory()) f.revealToUser(); };
        drums.setTooltip ("Puts this take's drum files on muted tracks of the set, where they were recorded, so Timeline > Song > "
                          "Flashes from the drums reads each drum from its own track.");
        drums.onClick = [this] { if (const auto f = selectedTake(); f.isDirectory()) { drumTake = f; showPage ("drums"); } };
        takeList.setModel (this);
        takeList.setRowHeight (28);
        takeList.setTitle ("Recordings");
        info.setMultiLine (true);
        info.setReadOnly (true);
        info.setFont (fonts::mono (13.0f));
        styleBody (drumIntro, "Which drum is each file? They go on muted tracks of the set (they never sound, at no place): Kick (drum stem), "
                              "Snare (drum stem), Toms, Overheads, Hi-hat, where they were recorded in the set. A newer take replaces an older one "
                              "where both were played. Then Timeline > Song > Flashes from the drums takes each drum from its own track.");
        addDrums.onClick = [this] { applyDrums(); };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &tickAll, &tickNone, &check, &checkLine, &folderLine, &folder, &whole, &diskLine,
                                                                            &takesButton, &back, &takeList, &info, &reveal, &drums, &drumIntro, &drumView, &addDrums })
            addChildComponent (c);
        drumView.setViewedComponent (&drumHolder, false);
        drumView.setScrollBarsShown (true, false);
        if (page == "drums" && session.lastTake.isDirectory()) drumTake = session.lastTake;
        showPage (page == "drums" && drumTake.isDirectory() ? "drums" : page == "takes" ? "takes" : "record");
        startTimerHz (20);
    }

    ~RecordSheet() override { session.setRecordSetupOpen (false); }

    void sessionChanged() override { if (pageNow == "record" && signature() != seen) refresh(); }

    //--------------------------------------------------------------------------
    struct Row final : juce::Component
    {
        juce::ToggleButton tick;
        juce::Label number;
        juce::TextEditor name;
        float level = 0.0f;
        int clipShown = 0;
        juce::String said;            // "silent", "clips" after Check levels
        void resized() override
        {
            auto r = getLocalBounds().reduced (0, 2);
            tick.setBounds (r.removeFromLeft (34));
            number.setBounds (r.removeFromLeft (80));
            name.setBounds (r.removeFromLeft (220));
            meter = r.withTrimmedLeft (12).reduced (0, 6);
        }
        void paint (juce::Graphics& g) override
        {
            auto bar = meter.toFloat();
            const float w = bar.getWidth() - 110.0f;
            auto track = bar.withWidth (juce::jmax (10.0f, w));
            g.setColour (colours::panelHi);
            g.fillRect (track);
            const float db = level > 0.0f ? 20.0f * std::log10 (level) : -100.0f;
            const float amount = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            g.setColour (clipShown > 0 ? colours::bad : db > -9.0f ? colours::hot : colours::meter);
            g.fillRect (track.withWidth (track.getWidth() * amount));
            g.setFont (fonts::mono (13.0f));
            const auto text = clipShown > 0 ? juce::String ("CLIPS") : said;
            g.setColour (clipShown > 0 || said == "clips" ? colours::bad : said == "silent" ? colours::hot : colours::dim);
            g.drawText (text, bar.withLeft (track.getRight() + 8.0f), juce::Justification::centredLeft);
        }
        juce::Rectangle<int> meter;
    };

    void showPage (const juce::String& p)
    {
        pageNow = p;
        const bool rec = p == "record", takes = p == "takes", dr = p == "drums";
        for (juce::Component* c : std::initializer_list<juce::Component*> { &interfaceLine, &view, &tickAll, &tickNone, &check, &checkLine, &folderLine, &folder, &whole, &diskLine, &takesButton })
            c->setVisible (rec);
        intro.setVisible (rec);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &takeList, &info, &reveal, &drums }) c->setVisible (takes);
        for (juce::Component* c : std::initializer_list<juce::Component*> { &drumIntro, &drumView, &addDrums }) c->setVisible (dr);
        back.setVisible (! rec);
        back.setButtonText (dr ? "< Recordings" : "< What to record");
        if (dr) back.onClick = [this] { showPage ("takes"); };
        else back.onClick = [this] { showPage ("record"); };
        title.setText (rec ? "Record: " + session.layout().name : takes ? juce::String ("Recordings") : "Drum tracks from \"" + drumTake.getFileName() + "\"",
                       juce::dontSendNotification);
        if (rec) refresh();
        if (takes) loadTakes();
        if (dr) loadDrums();
        resized();
    }

    juce::String signature()
    {
        return session.layout().name + "|" + session.engine.deviceName() + "|" + juce::String (session.engine.inputsOfInterface()) + "|"
             + juce::String (session.engine.numInputs()) + "|" + juce::String (session.recordInputs().size());
    }

    void refresh()
    {
        seen = signature();
        const auto ins = session.recordInputs();
        const auto place = session.layout().name;
        styleBody (intro, "Tick the inputs to keep and name them (Kick, Snare, Tom 1, OH L...). REC (in Stage mode, or the foot switch's "
                          "Record) records each ticked input as its own file, a folder per take. Remembered for \"" + place + "\" (with its interface).");
        const int open = session.engine.numInputs(), has = session.engine.inputsOfInterface();
        interfaceLine.setText (has == 0 ? "\"" + session.engine.deviceName() + "\" has no inputs: nothing to record from here."
                               : open > 0 ? "\"" + session.engine.deviceName() + "\": " + juce::String (open) + (open == 1 ? " input" : " inputs") + (session.engine.fakeInputs() > 0 ? " (made up, a test run)" : "")
                                          : "\"" + session.engine.deviceName() + "\": opening its inputs..." + (session.isPlaying() ? " (when the set stands still)" : ""),
                               juce::dontSendNotification);
        if ((int) rows.size() != (int) ins.size())
        {
            rows.clear();
            for (const auto& in : ins)
            {
                auto row = std::make_unique<Row>();
                row->tick.setTitle ("Record input " + juce::String (in.channel + 1));
                row->tick.onClick = [this] { commit(); };
                row->number.setText ("Input " + juce::String (in.channel + 1), juce::dontSendNotification);
                row->number.setFont (fonts::mono (14.0f));
                row->number.setColour (juce::Label::textColourId, colours::dim);
                styleField (row->name, "Input " + juce::String (in.channel + 1));
                row->name.setTitle ("Name of input " + juce::String (in.channel + 1));
                row->name.setSelectAllWhenFocused (true);
                row->name.onTextChange = [this] { commit(); };
                for (juce::Component* c : std::initializer_list<juce::Component*> { &row->tick, &row->number, &row->name }) row->addAndMakeVisible (c);
                holder.addAndMakeVisible (*row);
                rows.push_back (std::move (row));
            }
        }
        for (size_t i = 0; i < rows.size(); ++i)
        {
            rows[i]->tick.setToggleState (ins[i].on, juce::dontSendNotification);
            if (! rows[i]->name.hasKeyboardFocus (true)) rows[i]->name.setText (ins[i].name, false);
            channels.resize (rows.size());
            channels[i] = ins[i].channel;
        }
        whole.setToggleState (session.settings.recordWhole(), juce::dontSendNotification);
        whole.setEnabled (session.recState() == AppSession::Rec::Off);
        folderLine.setText ("The takes go to: " + session.settings.recordingsFolder().getFullPathName(), juce::dontSendNotification);
        int ticked = 0;
        for (const auto& in : ins) if (in.on) ++ticked;
        auto dir = session.settings.recordingsFolder();
        while (! dir.isDirectory() && dir.getParentDirectory() != dir) dir = dir.getParentDirectory();
        const double left = TakeRecorder::secondsLeft (dir.getBytesFreeOnVolume(), ticked, juce::jmax (1.0, session.engine.sampleRate()));
        diskLine.setText (ticked == 0 ? juce::String ("Nothing ticked yet: REC has nothing to record.")
                                      : juce::String (ticked) + (ticked == 1 ? " input" : " inputs") + " ticked, " + juce::String (session.engine.sampleRate(), 0)
                                        + " Hz, 24 bit: " + TakeRecorder::timeLeftText (left) + " fit on the disk.",
                          juce::dontSendNotification);
        resized();
    }

    void commit()
    {
        auto ins = session.recordInputs();
        for (size_t i = 0; i < rows.size() && i < ins.size(); ++i)
        {
            ins[i].on = rows[i]->tick.getToggleState();
            const auto n = rows[i]->name.getText().trim();
            ins[i].name = n.isNotEmpty() ? n : "Input " + juce::String (ins[i].channel + 1);
        }
        session.setRecordInputs (ins);
        seen = signature();
        refresh();
    }

    void startCheck()
    {
        checkPeaks.assign (rows.size(), 0.0f);
        checkClips.assign (rows.size(), false);
        checkUntil = juce::Time::getMillisecondCounterHiRes() + 10000.0;
        for (auto& r : rows) r->said.clear();
        check.setEnabled (false);
        checkLine.setText ("Listening for 10 seconds: play every ticked input (each drum, each instrument, each mic)...", juce::dontSendNotification);
    }

    void timerCallback() override
    {
        if (pageNow != "record") return;
        const double now = juce::Time::getMillisecondCounterHiRes();
        for (size_t i = 0; i < rows.size(); ++i)
        {
            bool clipped = false;
            const float peak = session.engine.takeInputPeak (channels[i], &clipped);
            auto& r = *rows[i];
            const float before = r.level;
            r.level = juce::jmax (peak, r.level * 0.8f);
            if (clipped) r.clipShown = 30; else if (r.clipShown > 0) --r.clipShown;
            if (checkUntil > 0.0 && i < checkPeaks.size()) { checkPeaks[i] = juce::jmax (checkPeaks[i], peak); checkClips[i] = checkClips[i] || clipped; }
            if (std::abs (before - r.level) > 0.001f || r.clipShown > 0) r.repaint();
        }
        if (checkUntil > 0.0 && now >= checkUntil)
        {
            checkUntil = 0.0;
            check.setEnabled (true);
            juce::StringArray silent, clips, fine;
            for (size_t i = 0; i < rows.size(); ++i)
            {
                if (! rows[i]->tick.getToggleState()) continue;
                const auto n = rows[i]->name.getText().trim().isNotEmpty() ? rows[i]->name.getText().trim() : rows[i]->number.getText();
                if (checkClips[i]) { clips.add (n); rows[i]->said = "clips"; }
                else if (checkPeaks[i] < 0.001f) { silent.add (n); rows[i]->said = "silent"; }
                else { fine.add (n); rows[i]->said = "ok"; }
                rows[i]->repaint();
            }
            juce::String text;
            if (silent.isEmpty() && clips.isEmpty() && fine.isEmpty()) text = "Nothing is ticked: tick the inputs to keep first.";
            else
            {
                if (! silent.isEmpty()) text << "Silent: " << silent.joinIntoString (", ") << " (nothing came in: is it on that input, and up on the mixer?).  ";
                if (! clips.isEmpty()) text << "Clips: " << clips.joinIntoString (", ") << " (too loud: turn its gain down on the mixer).  ";
                if (! fine.isEmpty()) text << "Fine: " << fine.joinIntoString (", ") << ".";
            }
            checkLine.setText (text.trim(), juce::dontSendNotification);
            lastCheck = text.trim();
        }
        if (++ticks % 40 == 0) refresh();
    }

    //--------------------------------------------------------------------------
    void loadTakes()
    {
        takes = TakeRecorder::takesIn (session.settings.recordingsFolder());
        takeList.updateContent();
        int pick = 0;
        for (int i = 0; i < takes.size(); ++i) if (takes[i] == session.lastTake) pick = i;
        if (! takes.isEmpty()) takeList.selectRow (pick);
        else info.setText ("No recordings in " + session.settings.recordingsFolder().getFullPathName() + " yet.", false);
        drums.setEnabled (! takes.isEmpty());
        reveal.setEnabled (! takes.isEmpty());
    }
    juce::File selectedTake() const { const int r = takeList.getSelectedRow(); return juce::isPositiveAndBelow (r, takes.size()) ? takes[r] : juce::File(); }
    int getNumRows() override { return takes.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, takes.size())) return;
        if (selected) g.fillAll (colours::accent.withAlpha (0.35f));
        g.setColour (colours::text);
        g.setFont (fonts::mono (14.0f));
        g.drawText (takes[row].getFileName(), 8, 0, w - 16, h, juce::Justification::centredLeft);
    }
    void selectedRowsChanged (int) override
    {
        const auto f = selectedTake();
        info.setText (f.isDirectory() ? f.getChildFile ("take.txt").loadFileAsString() : juce::String(), false);
    }

    //--------------------------------------------------------------------------
    struct DrumRow { juce::Label file; juce::ComboBox kind; };
    void loadDrums()
    {
        drumRows.clear();
        juce::String error;
        if (! TakeRecorder::readTakeFolder (drumTake, drumFolder, error)) { drumIntro.setText ("Couldn't read the take: " + error, juce::dontSendNotification); return; }
        for (const auto& f : drumFolder.files)
        {
            auto r = std::make_unique<DrumRow>();
            r->file.setText (f.getFileName(), juce::dontSendNotification);
            r->file.setFont (fonts::mono (14.0f));
            r->kind.setTitle ("Drum of " + f.getFileNameWithoutExtension());
            r->kind.addItem ("Not a drum", 1);
            r->kind.addItem ("Kick", 2 + (int) DrumKind::Kick);
            r->kind.addItem ("Snare", 2 + (int) DrumKind::Snare);
            r->kind.addItem ("Toms", 2 + (int) DrumKind::Toms);
            r->kind.addItem ("Overheads, cymbals (crashes)", 2 + (int) DrumKind::Crash);
            r->kind.addItem ("Hi-hat, ride", 2 + (int) DrumKind::HiHat);
            r->kind.setSelectedId (2 + TakeRecorder::guessDrumKind (f.getFileNameWithoutExtension()), juce::dontSendNotification);
            drumHolder.addAndMakeVisible (r->file);
            drumHolder.addAndMakeVisible (r->kind);
            drumRows.push_back (std::move (r));
        }
        int aligned = 0;
        for (const auto& p : drumFolder.placed) if (p.aligned) ++aligned;
        addDrums.setEnabled (aligned > 0);
        if (aligned == 0) drumIntro.setText ("Nothing of this take was played in the set (it was recorded while stopped): there is nowhere to put it.", juce::dontSendNotification);
        resized();
    }

    void applyDrums()
    {
        std::vector<int> kinds;
        for (auto& r : drumRows) kinds.push_back (r->kind.getSelectedId() - 2);
        if (std::all_of (kinds.begin(), kinds.end(), [] (int k) { return k < 0; })) { drumIntro.setText ("Pick which drum at least one file is.", juce::dontSendNotification); return; }
        const int n = session.useAsDrumStems (drumFolder, kinds);
        session.lastTakeSaid = juce::String (n) + " drum stem clips added (muted tracks \"... (drum stem)\"): Timeline > Song > Flashes from the drums.";
        styleBody (drumIntro, juce::String (n) + " clips went on the drum stem tracks (muted). On the Timeline tab: Song > Flashes from the drums, "
                              "and pick each drum's own track. Undo takes them out again.");
    }

    //--------------------------------------------------------------------------
    void layout (juce::Rectangle<int> r) override
    {
        if (pageNow == "record")
        {
            intro.setBounds (r.removeFromTop (44));
            interfaceLine.setBounds (r.removeFromTop (22));
            r.removeFromTop (4);
            auto bottom = r.removeFromBottom (30);
            takesButton.setBounds (bottom.removeFromRight (170));
            diskLine.setBounds (bottom);
            r.removeFromBottom (6);
            whole.setBounds (r.removeFromBottom (44));
            auto f = r.removeFromBottom (30);
            folder.setBounds (f.removeFromRight (110).reduced (0, 2));
            folderLine.setBounds (f);
            r.removeFromBottom (4);
            checkLine.setBounds (r.removeFromBottom (40));
            auto buttons = r.removeFromBottom (32);
            tickAll.setBounds (buttons.removeFromLeft (100).reduced (0, 2));
            buttons.removeFromLeft (6);
            tickNone.setBounds (buttons.removeFromLeft (110).reduced (0, 2));
            buttons.removeFromLeft (6);
            check.setBounds (buttons.removeFromLeft (150).reduced (0, 2));
            r.removeFromBottom (6);
            view.setBounds (r);
            holder.setSize (r.getWidth() - 10, juce::jmax (1, (int) rows.size() * 34));
            for (size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, (int) i * 34, holder.getWidth(), 34);
        }
        else if (pageNow == "takes")
        {
            auto bottom = r.removeFromBottom (30);
            back.setBounds (bottom.removeFromLeft (190));
            drums.setBounds (bottom.removeFromRight (380));
            bottom.removeFromRight (8);
            reveal.setBounds (bottom.removeFromRight (150));
            r.removeFromBottom (8);
            takeList.setBounds (r.removeFromLeft (juce::jmin (420, r.getWidth() / 2)));
            r.removeFromLeft (10);
            info.setBounds (r);
        }
        else
        {
            drumIntro.setBounds (r.removeFromTop (90));
            auto bottom = r.removeFromBottom (30);
            back.setBounds (bottom.removeFromLeft (190));
            addDrums.setBounds (bottom.removeFromRight (220));
            r.removeFromBottom (8);
            drumView.setBounds (r);
            drumHolder.setSize (r.getWidth() - 10, juce::jmax (1, (int) drumRows.size() * 34));
            for (size_t i = 0; i < drumRows.size(); ++i)
            {
                auto line = juce::Rectangle<int> (0, (int) i * 34, drumHolder.getWidth(), 34).reduced (0, 3);
                drumRows[i]->file.setBounds (line.removeFromLeft (340));
                drumRows[i]->kind.setBounds (line.removeFromLeft (300));
            }
        }
    }

    AppSession& session;
    juce::String pageNow, seen, lastCheck;
    juce::Label intro, interfaceLine, checkLine, folderLine, diskLine, drumIntro;
    juce::Viewport view, drumView;
    juce::Component holder, drumHolder;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<int> channels;
    juce::TextButton tickAll { "Tick all" }, tickNone { "Tick none" }, check { "Check levels" }, folder { "Folder..." }, takesButton { "Recordings..." },
                     back { "< What to record" }, reveal { "Show in Finder" }, drums { "Use these as drum tracks for the light show..." },
                     addDrums { "Add to the set" };
    juce::ToggleButton whole;
    juce::ListBox takeList;
    juce::TextEditor info;
    juce::Array<juce::File> takes;
    juce::File drumTake;
    TakeRecorder::TakeFolder drumFolder;
    std::vector<std::unique_ptr<DrumRow>> drumRows;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<float> checkPeaks;
    std::vector<bool> checkClips;
    double checkUntil = 0.0;
    int ticks = 0;
};

} // namespace

std::unique_ptr<Sheet> makeSetupSheet (AppSession& s, int step)
{
    auto sheet = std::make_unique<SetupSheet> (s, step);
    sheet->setName ("setup");
    return sheet;
}
std::unique_ptr<Sheet> makeGigSheet (AppSession& s, bool beforePlay) { return std::make_unique<GigSheet> (s, beforePlay); }
std::unique_ptr<Sheet> makeLayoutSheet (AppSession& s) { return std::make_unique<LayoutSheet> (s); }
std::unique_ptr<Sheet> makePadSheet (AppSession& s, int pad) { return std::make_unique<PadSheet> (s, pad); }
std::unique_ptr<Sheet> makeMidiSheet (AppSession& s, int track, int song) { return std::make_unique<MidiSheet> (s, track, song); }
std::unique_ptr<Sheet> makeTextSheet (const juce::String& title, const juce::String& text) { return std::make_unique<TextSheet> (title, text); }
std::unique_ptr<Sheet> makeRecordSheet (AppSession& s, const juce::String& page) { return std::make_unique<RecordSheet> (s, page); }
//==============================================================================
/** A song's own levels: a fader per track it has sound on (its clips' gain), and Match loudness. */
struct SongLevelsSheet final : Sheet
{
    SongLevelsSheet (AppSession& s, int songIndex) : Sheet ("Levels", 760, 520), session (s)
    {
        const auto songs = songsOf (session.set());
        if (juce::isPositiveAndBelow (songIndex, (int) songs.size())) region = session.set().markers[(size_t) songs[(size_t) songIndex].marker].number;
        styleBody (intro, "This song's level on each of its tracks, for this song only: a demo next to a mastered song, a backing track "
                          "that's too hot. The track's own volume on the Set tab stays the same for every song. Match loudness measures the song "
                          "and brings it to the loudness of the set's other songs (the click and the cues keep their level).");
        addAndMakeVisible (intro);
        match.setTitle ("Match loudness");
        match.setTooltip ("Measures how loud this song and the set's other songs are (LUFS), then sets this song's tracks so it's as loud as the others. One step for Undo.");
        match.onClick = [this] { measure(); };
        addAndMakeVisible (match);
        styleSmall (status, {});
        addAndMakeVisible (status);
        load();
    }

    struct Row
    {
        juce::Label name, value;
        juce::Slider fader;
        int track = -1;
        bool first = false, dragging = false;
    };

    int index() const
    {
        const auto songs = songsOf (session.set());
        for (size_t i = 0; i < songs.size(); ++i)
            if (session.set().markers[(size_t) songs[i].marker].number == region) return (int) i;
        return -1;
    }

    void say (const juce::String& text, bool bad = false)
    {
        status.setText (text, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, bad ? colours::bad : colours::dim);
    }

    void load()
    {
        const int at = index();
        if (at < 0) { close(); return; }
        const auto& set = session.set();
        styleHeading (title, "Levels: " + songsOf (set)[(size_t) at].name);
        const auto levels = songTrackLevels (set, at);
        bool same = levels.size() == rows.size();
        for (size_t i = 0; same && i < levels.size(); ++i) same = rows[i]->track == levels[i].track;
        if (! same)
        {
            rows.clear();
            for (const auto& l : levels)
            {
                auto row = std::make_unique<Row>();
                auto* r = row.get();
                r->track = l.track;
                const auto& tr = set.tracks[(size_t) l.track];
                const auto kind = trackKindLabel (tr);
                styleSectionLabel (r->name, tr.name.equalsIgnoreCase (kind) ? tr.name : tr.name + "  (" + kind + ")");
                styleSmall (r->value, {});
                r->value.setJustificationType (juce::Justification::centredRight);
                r->fader.setSliderStyle (juce::Slider::LinearBar);
                r->fader.setRange (0.0, (double) kMaxSongGain, 0.001);
                r->fader.setSkewFactorFromMidPoint (1.0);
                r->fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
                r->fader.setDoubleClickReturnValue (true, 1.0);
                makeFader (r->fader, 1.0);   // 0 dB marked: the song as its files are
                r->fader.setTitle ("Level of " + tr.name);
                r->fader.setTooltip ("This song's level on " + tr.name + ". Double-click: 0 dB (as the files are).");
                r->fader.onDragStart = [r] { r->first = true; r->dragging = true; };
                r->fader.onDragEnd = [r] { r->dragging = false; };
                r->fader.onValueChange = [this, r]
                {
                    const int song = index();
                    if (song < 0) return;
                    const auto v = (float) r->fader.getValue();
                    session.setSongLevel (song, r->track, v, r->first || ! r->dragging);   // (one drag: one step for Undo)
                    r->first = false;
                    r->value.setText (gainText (v), juce::dontSendNotification);
                };
                for (juce::Component* c : std::initializer_list<juce::Component*> { &r->name, &r->fader, &r->value }) addAndMakeVisible (*c);
                rows.push_back (std::move (row));
            }
            resized();
        }
        for (size_t i = 0; i < levels.size(); ++i)
        {
            auto& r = *rows[i];
            if (! r.dragging) r.fader.setValue (levels[i].gain, juce::dontSendNotification);
            r.value.setText (gainText (levels[i].gain), juce::dontSendNotification);
        }
        match.setEnabled (! levels.empty() && ! measuring);
        if (levels.empty()) say ("This song has no audio yet.");
        seen = session.doc.changeCount();
    }

    void measure()
    {
        const int at = index();
        if (at < 0 || measuring) return;
        measuring = true;
        match.setEnabled (false);
        say ("Measuring this song and the set's other songs...");
        session.measureLoudness (at, [safe = juce::Component::SafePointer<SongLevelsSheet> (this), at] (double mine, double target)
        {
            if (safe == nullptr) return;
            safe->measuring = false;
            if (! std::isfinite (mine)) { safe->say ("Hedron couldn't measure this song (no sound it can read).", true); safe->load(); return; }
            const double made = safe->session.matchLoudness (at, mine, target);
            const double wanted = loudnessChange (mine, target);
            juce::String line = "This song: " + juce::String (mine, 1) + " LUFS, the set's songs: " + juce::String (target, 1) + " LUFS. ";
            if (std::abs (made) < 0.05) line << "It's as loud as they are already.";
            else line << (made > 0.0 ? "Up " : "Down ") << juce::String (std::abs (made), 1) << " dB"
                      << (std::abs (made - wanted) > 0.05 ? " (as far as it goes: +12 dB)." : ".") << " Undo takes it back.";
            safe->say (line);
            safe->load();
        });
    }

    void sessionChanged() override
    {
        if (session.doc.changeCount() != seen) load();
    }

    void layout (juce::Rectangle<int> r) override
    {
        intro.setBounds (r.removeFromTop (78));
        auto bottom = r.removeFromBottom (34);
        match.setBounds (bottom.removeFromLeft (190).reduced (0, 2));
        bottom.removeFromLeft (12);
        status.setBounds (bottom);
        r.removeFromBottom (8);
        for (auto& row : rows)
        {
            auto line = r.removeFromTop (40).withTrimmedBottom (8);
            row->name.setBounds (line.removeFromLeft (230));
            row->value.setBounds (line.removeFromRight (80));
            line.removeFromRight (10);
            row->fader.setBounds (line);
        }
    }

    AppSession& session;
    int region = -1, seen = -1;
    bool measuring = false;
    juce::Label intro, status;
    juce::TextButton match { "Match loudness" };
    std::vector<std::unique_ptr<Row>> rows;
};

std::unique_ptr<Sheet> makeNewSongSheet (AppSession& s, const AppSession::SongRequest& r) { return std::make_unique<NewSongSheet> (s, r); }
std::unique_ptr<Sheet> makeSongSheet (AppSession& s, int song) { return std::make_unique<SongSheet> (s, song); }
std::unique_ptr<Sheet> makeSongLevelsSheet (AppSession& s, int song) { return std::make_unique<SongLevelsSheet> (s, song); }
std::unique_ptr<Sheet> makeReportSheet (AppSession& s) { return std::make_unique<ReportSheet> (s); }
std::unique_ptr<Sheet> makeRppExportSheet (AppSession& s) { return std::make_unique<RppExportSheet> (s); }
void askForDeviceTrack (AppSession& s, std::function<void (int)> then) { StepDevices::askForDeviceTrack (s, std::move (then)); }
void showPlaceMenu (AppSession& s, juce::Component& target, std::function<void (const juce::String&)> picked) { pickPlace (s, target, std::move (picked)); }

} // namespace sl::app
