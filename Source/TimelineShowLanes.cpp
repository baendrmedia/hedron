// The Timeline tab's Show mode (the app): the show's lanes under the parts instead of the flash pads: one lane per
// MIDI track of the set (a Helix's presets, snapshots and footswitches as marks on the grid) and the Count-ins lane
// (extra count-ins inside songs) and the Say lane (a word said at a moment). Every edit is one undo step of the set (SetDocument), like the Set tab's; the sums
// are in AppLogic (the Changes sheet uses the same ones).

#include "TimelinePage.h"
#include "AudioSpectrum.h"
#include "HostText.h"
#include "AppHost.h"
#include "AudioOverview.h"

#include <map>

namespace sl::ui
{

namespace
{
    using app::MidiChange;
    using app::HelixModel;

    juce::Colour laneLine (float strength)
    {
        return colours::outline.withAlpha (strength);
    }

    /** The show lanes' ink in the theme's own colours: level 0 the strongest, 2 the softest. */
    juce::Colour showInk (int level)
    {
        return level == 0 ? colours::bright : level == 1 ? colours::text : colours::dim;
    }

    /** A change's colour on its lane: presets strongest, snapshots softer, footswitches, other controls and notes
        softest (the words say which, the shade keeps them apart at a glance). */
    juce::Colour midiMarkColour (const MidiChange& c, HelixModel model)
    {
        if (c.kind == MidiChange::Kind::Program) return showInk (0);
        if (c.kind == MidiChange::Kind::Control && model != HelixModel::None && c.number == app::kHelixSnapshotCC) return showInk (1);
        return showInk (2);
    }
    juce::Colour countInColour() { return showInk (1); }

    juce::Font markFont() { return fonts::mono (12.5f); }
    constexpr float markPad = 9.0f;                   // the words' box: 4 px before the words, 5 after

    void dismissCallout (juce::Component& c)
    {
        if (auto* box = c.findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }

    void styleCaption (juce::Label& l, const juce::String& text)
    {
        l.setText (text.toUpperCase(), juce::dontSendNotification);
        l.setFont (fonts::mono (12.5f));
        l.setColour (juce::Label::textColourId, colours::dim);
    }

    void styleBox (juce::TextEditor& e, const juce::String& title)
    {
        e.setFont (fonts::mono (15.0f));
        e.setSelectAllWhenFocused (true);
        e.setTitle (title);
    }

    /** The editor of one MIDI change: What, the number (a Helix preset as the device shows it, "02B"), the value;
        Send now; Add or Apply, Delete, Cancel. Its sums are the Changes sheet's. */
    struct MidiChangePanel : juce::Component
    {
        MidiChangePanel (const TimelineView::MidiLane& lane, bool isEdit, const MidiChange& from, const juce::String& where)
            : model (lane.model), editing (isEdit), start (from)
        {
            title.setText ((editing ? "Change on " : "New change on ") + lane.name + ", bar " + where, juce::dontSendNotification);
            title.setFont (fonts::mono (16.0f));
            title.setColour (juce::Label::textColourId, colours::bright);
            styleCaption (whatLabel, "What");
            styleCaption (numberLabel, "Number");
            styleCaption (valueLabel, "Value");
            for (auto* l : { &hint, &status })
            {
                l->setFont (fonts::mono (13.0f));
                l->setJustificationType (juce::Justification::topLeft);
                l->setMinimumHorizontalScale (1.0f);
            }
            if (model != HelixModel::None)
            {
                whatBox.addItem ("Preset", app::kWhatPreset);
                whatBox.addItem ("Snapshot", app::kWhatSnapshot);
                whatBox.addItem ("Footswitch", app::kWhatFootswitch);
                whatBox.addSeparator();
            }
            whatBox.addItem ("Program change", app::kWhatProgram);
            whatBox.addItem ("Control change", app::kWhatControl);
            whatBox.addItem ("Note", app::kWhatNote);
            whatBox.setTitle ("What");
            int what = app::kWhatProgram;
            juce::String n, v;
            app::midiChangeToFields (start, model, what, n, v);
            whatBox.setSelectedId (what, juce::dontSendNotification);
            shownWhat = what;
            styleBox (number, "Number");
            styleBox (value, "Value");
            number.setInputRestrictions (6, "0123456789abcdABCD");
            value.setInputRestrictions (3, "0123456789");
            number.setText (n, false);
            value.setText (what == app::kWhatNote && v.getIntValue() < 1 ? juce::String ("100") : v, false);
            whatBox.onChange = [this]
            {
                // the number box means something else now: start it where that kind starts
                const int w = whatBox.getSelectedId();
                if (w != shownWhat && (w >= app::kWhatPreset || shownWhat >= app::kWhatPreset))
                    number.setText (w == app::kWhatPreset && app::helixPresetName (0, model).isNotEmpty() ? "01A" : w >= app::kWhatSnapshot ? "1" : "0", false);
                if (w == app::kWhatNote && value.getText().getIntValue() < 1) value.setText ("100", false);
                shownWhat = w;
                update();
            };
            number.onTextChange = [this] { update(); };
            value.onTextChange = [this] { update(); };
            number.onReturnKey = value.onReturnKey = [this] { if (ok.isEnabled()) ok.triggerClick(); };
            number.onEscapeKey = value.onEscapeKey = [this] { dismissCallout (*this); };

            ok.setButtonText (editing ? "Apply" : "Add");
            sendNow.setColour (juce::TextButton::buttonColourId, colours::hot);
            sendNow.setColour (juce::TextButton::textColourOffId, colours::ink);
            sendNow.setTooltip ("Sends it to the device right now, so you can see it react.");
            ok.setTooltip (editing ? "Changes the mark to what's in the boxes." : "Puts the change here.");
            remove.setTooltip ("Takes the change out.");
            sendNow.onClick = [this]
            {
                if (onSend == nullptr) return;
                status.setColour (juce::Label::textColourId, colours::dim);
                status.setText (onSend (current()), juce::dontSendNotification);
            };
            ok.onClick = [this] { finish (onCommit != nullptr ? onCommit (current()) : juce::String()); };
            remove.onClick = [this] { finish (onDelete != nullptr ? onDelete() : juce::String()); };
            cancel.onClick = [this] { dismissCallout (*this); };
            for (juce::Component* c : std::initializer_list<juce::Component*> { &title, &whatLabel, &numberLabel, &valueLabel, &whatBox, &number, &value,
                                                                                 &hint, &status, &sendNow, &ok, &cancel })
                addAndMakeVisible (c);
            if (editing) addAndMakeVisible (remove);
            setSize (470, 222);
            update();
        }

        MidiChange current() const
        {
            auto c = app::midiChangeFromFields (whatBox.getSelectedId(), number.getText(), value.getText(), model);
            c.time = start.time;
            if (c.kind == MidiChange::Kind::Note && start.kind == MidiChange::Kind::Note && start.length > 0.0) c.length = start.length;
            return c;
        }

        void update()
        {
            const int what = whatBox.getSelectedId();
            const bool plainValue = what == app::kWhatControl || what == app::kWhatNote;
            value.setVisible (plainValue);
            valueLabel.setVisible (plainValue);
            styleCaption (valueLabel, what == app::kWhatNote ? "Velocity" : "Value");
            styleCaption (numberLabel, app::midiNumberCaption (what, model));
            const auto problem = app::midiFieldsProblem (what, number.getText(), value.getText(), model);
            ok.setEnabled (problem.isEmpty());
            sendNow.setEnabled (problem.isEmpty());
            hint.setColour (juce::Label::textColourId, problem.isEmpty() ? colours::dim : colours::bad);
            hint.setText (problem.isEmpty() ? app::midiChangeHint (what, current(), model) : problem, juce::dontSendNotification);
        }

        void finish (const juce::String& problem)
        {
            if (problem.isEmpty()) { dismissCallout (*this); return; }
            status.setColour (juce::Label::textColourId, colours::bad);
            status.setText (problem, juce::dontSendNotification);
        }

        void visibilityChanged() override
        {
            if (! isShowing()) return;
            juce::Component::SafePointer<juce::TextEditor> safe (&number);
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus(); });
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (14, 12);
            title.setBounds (r.removeFromTop (22));
            r.removeFromTop (6);
            auto caps = r.removeFromTop (18), fields = r.removeFromTop (30);
            auto place = [&] (juce::Label& l, juce::Component& c, int w)
            {
                l.setBounds (caps.removeFromLeft (w));
                c.setBounds (fields.removeFromLeft (w).withTrimmedRight (10));
            };
            place (whatLabel, whatBox, 160);
            place (numberLabel, number, 200);
            valueLabel.setBounds (caps);
            value.setBounds (fields);
            r.removeFromTop (6);
            auto buttons = r.removeFromBottom (30);
            r.removeFromBottom (6);
            status.setBounds (r.removeFromBottom (20));
            hint.setBounds (r);
            sendNow.setBounds (buttons.removeFromLeft (110));
            ok.setBounds (buttons.removeFromRight (84));
            buttons.removeFromRight (6);
            cancel.setBounds (buttons.removeFromRight (84));
            buttons.removeFromRight (6);
            remove.setBounds (buttons.removeFromRight (84));
        }

        HelixModel model;
        bool editing;
        MidiChange start;
        int shownWhat = 0;
        juce::Label title, whatLabel, numberLabel, valueLabel, hint, status;
        juce::ComboBox whatBox;
        juce::TextEditor number, value;
        juce::TextButton sendNow { "Send now" }, ok { "Add" }, remove { "Delete" }, cancel { "Cancel" };
        std::function<juce::String (const MidiChange&)> onSend, onCommit;
        std::function<juce::String()> onDelete;
    };

    /** The editor of one count-in: how many beats, and how it sounds; Add or Apply, Delete, Cancel. */
    struct CountInPanel : juce::Component
    {
        CountInPanel (bool isEdit, const CountIn& from, const juce::String& where) : editing (isEdit), start (from)
        {
            title.setText ((editing ? "Count-in at bar " : "New count-in at bar ") + where, juce::dontSendNotification);
            title.setFont (fonts::mono (16.0f));
            title.setColour (juce::Label::textColourId, colours::bright);
            styleCaption (beatsLabel, "Beats");
            styleCaption (soundLabel, "Sound");
            styleBox (beats, "Beats");
            beats.setInputRestrictions (2, "0123456789");
            beats.setText (juce::String (start.beats), false);
            soundBox.addItem ("Beeps", 1);
            soundBox.addItem ("Voice: one, two...", 2);
            soundBox.setTitle ("Sound");
            soundBox.setSelectedId (start.voice ? 2 : 1, juce::dontSendNotification);
            soundBox.onChange = [this] { update(); };
            beats.onTextChange = [this] { update(); };
            beats.onReturnKey = [this] { if (ok.isEnabled()) ok.triggerClick(); };
            beats.onEscapeKey = [this] { dismissCallout (*this); };
            for (auto* l : { &hint, &status })
            {
                l->setFont (fonts::mono (13.0f));
                l->setJustificationType (juce::Justification::topLeft);
                l->setMinimumHorizontalScale (1.0f);
            }
            ok.setButtonText (editing ? "Apply" : "Add");
            ok.onClick = [this] { finish (onCommit != nullptr ? onCommit (current()) : juce::String()); };
            remove.onClick = [this] { finish (onDelete != nullptr ? onDelete() : juce::String()); };
            cancel.onClick = [this] { dismissCallout (*this); };
            for (juce::Component* c : std::initializer_list<juce::Component*> { &title, &beatsLabel, &soundLabel, &beats, &soundBox, &hint, &status, &ok, &cancel })
                addAndMakeVisible (c);
            if (editing) addAndMakeVisible (remove);
            setSize (440, 200);
            update();
        }

        CountIn current() const
        {
            auto c = start;
            c.beats = beats.getText().getIntValue();
            c.voice = soundBox.getSelectedId() == 2;
            return c;
        }

        void update()
        {
            const auto c = current();
            const int most = c.voice ? 8 : 16;
            const bool fine = c.beats >= 1 && c.beats <= most;
            ok.setEnabled (fine);
            hint.setColour (juce::Label::textColourId, fine ? colours::dim : colours::bad);
            hint.setText (! fine ? (c.voice ? "The voice counts 1 to 8 beats." : "1 to 16 beats.")
                                 : (c.voice ? "Says \"" + app::countInLabel (c).replace (" ", ", ") + "\" on the beats" : juce::String (c.beats) + " beeps,")
                                       + " on the Cues output (the spoken cues' volume). It plays with the metronome off too.",
                          juce::dontSendNotification);
        }

        void finish (const juce::String& problem)
        {
            if (problem.isEmpty()) { dismissCallout (*this); return; }
            status.setColour (juce::Label::textColourId, colours::bad);
            status.setText (problem, juce::dontSendNotification);
        }

        void visibilityChanged() override
        {
            if (! isShowing()) return;
            juce::Component::SafePointer<juce::TextEditor> safe (&beats);
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus(); });
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (14, 12);
            title.setBounds (r.removeFromTop (22));
            r.removeFromTop (6);
            auto caps = r.removeFromTop (18), fields = r.removeFromTop (30);
            beatsLabel.setBounds (caps.removeFromLeft (100));
            beats.setBounds (fields.removeFromLeft (100).withTrimmedRight (10));
            soundLabel.setBounds (caps);
            soundBox.setBounds (fields.withWidth (220));
            r.removeFromTop (6);
            auto buttons = r.removeFromBottom (30);
            r.removeFromBottom (6);
            status.setBounds (r.removeFromBottom (20));
            hint.setBounds (r);
            ok.setBounds (buttons.removeFromRight (84));
            buttons.removeFromRight (6);
            cancel.setBounds (buttons.removeFromRight (84));
            buttons.removeFromRight (6);
            remove.setBounds (buttons.removeFromRight (84));
        }

        bool editing;
        CountIn start;
        juce::Label title, beatsLabel, soundLabel, hint, status;
        juce::TextEditor beats;
        juce::ComboBox soundBox;
        juce::TextButton ok { "Add" }, remove { "Delete" }, cancel { "Cancel" };
        std::function<juce::String (const CountIn&)> onCommit;
        std::function<juce::String()> onDelete;
    };

    /** The editor of a word on the Say lane: what's said; Add or Apply, Delete, Cancel. */
    struct SayPanel : juce::Component
    {
        SayPanel (bool isEdit, const SpokenWord& from, const juce::String& where) : editing (isEdit), start (from)
        {
            title.setText ((editing ? "Said at bar " : "Say something at bar ") + where, juce::dontSendNotification);
            title.setFont (fonts::mono (16.0f));
            title.setColour (juce::Label::textColourId, colours::bright);
            styleCaption (wordsLabel, "Words");
            styleBox (text, "Words");
            text.setInputRestrictions (40);
            text.setText (start.text, false);
            text.setTextToShowWhenEmpty ("Break", colours::dim.withAlpha (0.6f));
            text.onTextChange = [this] { ok.setEnabled (text.getText().trim().isNotEmpty()); };
            text.onReturnKey = [this] { if (ok.isEnabled()) ok.triggerClick(); };
            text.onEscapeKey = [this] { dismissCallout (*this); };
            for (auto* l : { &hint, &status })
            {
                l->setFont (fonts::mono (13.0f));
                l->setJustificationType (juce::Justification::topLeft);
                l->setMinimumHorizontalScale (1.0f);
            }
            hint.setColour (juce::Label::textColourId, colours::dim);
            hint.setText ("The computer's voice says it on the Cues output (made once, like the songs' names). "
                          "A word or two: \"Break\", \"Chorus\", \"Stop\".", juce::dontSendNotification);
            ok.setButtonText (editing ? "Apply" : "Add");
            ok.setEnabled (start.text.trim().isNotEmpty());
            ok.onClick = [this] { finish (onCommit != nullptr ? onCommit ({ start.time, text.getText().trim() }) : juce::String()); };
            remove.onClick = [this] { finish (onDelete != nullptr ? onDelete() : juce::String()); };
            cancel.onClick = [this] { dismissCallout (*this); };
            for (juce::Component* c : std::initializer_list<juce::Component*> { &title, &wordsLabel, &text, &hint, &status, &ok, &cancel })
                addAndMakeVisible (c);
            if (editing) addAndMakeVisible (remove);
            setSize (440, 196);
        }

        void finish (const juce::String& problem)
        {
            if (problem.isEmpty()) { dismissCallout (*this); return; }
            status.setColour (juce::Label::textColourId, colours::bad);
            status.setText (problem, juce::dontSendNotification);
        }

        void visibilityChanged() override
        {
            if (! isShowing()) return;
            juce::Component::SafePointer<juce::TextEditor> safe (&text);
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus(); });
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (14, 12);
            title.setBounds (r.removeFromTop (22));
            r.removeFromTop (6);
            wordsLabel.setBounds (r.removeFromTop (18));
            text.setBounds (r.removeFromTop (30).withWidth (260));
            r.removeFromTop (6);
            auto buttons = r.removeFromBottom (30);
            r.removeFromBottom (6);
            status.setBounds (r.removeFromBottom (20));
            hint.setBounds (r);
            ok.setBounds (buttons.removeFromRight (84));
            buttons.removeFromRight (6);
            cancel.setBounds (buttons.removeFromRight (84));
            buttons.removeFromRight (6);
            remove.setBounds (buttons.removeFromRight (84));
        }

        bool editing;
        SpokenWord start;
        juce::Label title, wordsLabel, hint, status;
        juce::TextEditor text;
        juce::TextButton ok { "Add" }, remove { "Delete" }, cancel { "Cancel" };
        std::function<juce::String (const SpokenWord&)> onCommit;
        std::function<juce::String()> onDelete;
    };
    juce::Colour sayColour() { return showInk (2); }

    /** An undo step's name for changes on the Show lanes: "Delete MIDI change", "Move count-ins", "Delete word"...
        or "<verb> show events" for several kinds at once. */
    juce::String showUndoName (const juce::String& verb, int changes, int counts, int words, int clips = 0)
    {
        const int kinds = (changes > 0) + (counts > 0) + (words > 0) + (clips > 0);
        if (kinds != 1) return verb + " show events";
        if (changes > 0) return verb + (changes == 1 ? " MIDI change" : " MIDI changes");
        if (counts > 0) return verb + (counts == 1 ? " count-in" : " count-ins");
        if (clips > 0) return verb + (clips == 1 ? " audio clip" : " audio clips");
        return verb + (words == 1 ? " word" : " words");
    }
}

//==============================================================================
void TimelineView::setShowMode (bool on)
{
    if (on == showMode) return;
    showMode = on;
    midiSelection.clear();
    countSelection.clear();
    saySelection.clear(); clipSelection.clear();
    selection.clear();
    partSelection.clear();
    if (showMode && tool == Tool::Paint) setTool (Tool::Draw);
    clampScroll();
    repaint();
}

void TimelineView::setMidiLanes (std::vector<MidiLane> l)
{
    const auto font = markFont();
    for (auto& lane : l)
    {
        lane.longText.clear(); lane.shortText.clear(); lane.longWidth.clear(); lane.shortWidth.clear();
        for (const auto& c : lane.changes)
        {
            lane.longText.push_back (app::midiChangeLabel (c, lane.model, false));
            lane.shortText.push_back (app::midiChangeLabel (c, lane.model, true));
            lane.longWidth.push_back (juce::GlyphArrangement::getStringWidth (font, lane.longText.back()) + markPad);
            lane.shortWidth.push_back (juce::GlyphArrangement::getStringWidth (font, lane.shortText.back()) + markPad);
        }
    }
    midiLanes = std::move (l);
    // picks that are gone let go
    std::erase_if (midiSelection, [this] (const MidiKey& k)
    {
        for (const auto& lane : midiLanes)
            if (lane.track == k.track)
                for (const auto& c : lane.changes) if (MidiKey { k.track, c } == k) return false;
        return true;
    });
    clampScroll();
    repaint();
}

void TimelineView::setCountIns (std::vector<CountInBlock> c)
{
    countIns = std::move (c);
    std::erase_if (countSelection, [this] (double t)
    {
        return std::none_of (countIns.begin(), countIns.end(), [t] (const CountInBlock& b) { return std::abs (b.count.time - t) < 1.0e-6; });
    });
    repaint();
}

void TimelineView::setSpokenWords (std::vector<SpokenWord> w)
{
    words.clear();
    for (auto& word : w)
        words.push_back ({ word, juce::GlyphArrangement::getStringWidth (markFont(), "\"" + word.text + "\"") + markPad + 2.0f });
    std::erase_if (saySelection, [this] (double t)
    {
        return std::none_of (words.begin(), words.end(), [t] (const SayBlock& b) { return std::abs (b.word.time - t) < 1.0e-6; });
    });
    repaint();
}

int TimelineView::wordAt (juce::Point<float> p) const
{
    if (! showMode || p.x < labelWidth || p.y < sayLaneTop() || p.y >= sayLaneTop() + midiLaneHeight) return -1;
    int best = -1;
    for (int i = 0; i < (int) words.size(); ++i)
    {
        const float x0 = timeToX (words[(size_t) i].word.time);
        if (p.x >= x0 - 3.0f && p.x <= x0 + words[(size_t) i].width) best = i;
    }
    return best;
}

int TimelineView::midiLaneAt (float y) const
{
    if (! onShowLanes (y) || y < (float) midiTop()) return -1;
    const int i = (int) std::floor ((y - midiTop()) / midiLaneHeight);
    return juce::isPositiveAndBelow (i, (int) midiLanes.size()) ? i : -1;
}

int TimelineView::midiRowAt (float y) const
{
    const float rel = y - (float) midiTop();
    const float inLane = rel - std::floor (rel / midiLaneHeight) * midiLaneHeight - 3.0f;
    return inLane < midiRowHeight ? 0 : 1;
}

std::vector<MidiMarkBox> TimelineView::midiBoxes (int lane) const
{
    if (! juce::isPositiveAndBelow (lane, (int) midiLanes.size())) return {};
    const auto& l = midiLanes[(size_t) lane];
    std::vector<float> xs;
    xs.reserve (l.changes.size());
    for (const auto& c : l.changes) xs.push_back (timeToX (c.time));
    return layoutMidiMarks (xs, l.longWidth, l.shortWidth, 2);
}

int TimelineView::midiMarkUnder (juce::Point<float> p, int& lane) const
{
    lane = midiLaneAt (p.y);
    if (lane < 0 || p.x < labelWidth) return -1;
    return midiMarkAt (midiBoxes (lane), p.x, midiRowAt (p.y));
}

int TimelineView::countInAt (juce::Point<float> p, bool* atEnd) const
{
    if (! showMode || p.x < labelWidth || p.y < countLaneTop() || p.y >= countLaneTop() + midiLaneHeight) return -1;
    int best = -1;
    for (int i = 0; i < (int) countIns.size(); ++i)
    {
        const auto& b = countIns[(size_t) i];
        const float x0 = timeToX (b.count.time), x1 = std::max (x0 + 8.0f, timeToX (b.end));
        if (p.x >= x0 - 3.0f && p.x <= x1 + 3.0f)
        {
            best = i;
            if (atEnd != nullptr) *atEnd = std::abs (p.x - x1) <= 5.0f && x1 - x0 > 14.0f;
        }
    }
    return best;
}

int TimelineView::midiLaneIndex (const juce::String& name) const
{
    for (int i = 0; i < (int) midiLanes.size(); ++i)
        if (midiLanes[(size_t) i].name.equalsIgnoreCase (name) || midiLanes[(size_t) i].trackName.equalsIgnoreCase (name)) return i;
    if (name.equalsIgnoreCase ("Parts")) return kPartsLane;   // the light show's parts (Lights mode)
    if (name.equalsIgnoreCase ("Count-ins")) return (int) midiLanes.size();
    if (name.equalsIgnoreCase ("Say")) return (int) midiLanes.size() + 1;
    for (int k = 0; k < (int) audioLanes.size(); ++k)
        if (audioLanes[(size_t) k].name.equalsIgnoreCase (name)) return (int) midiLanes.size() + 2 + k;
    return -1;
}

juce::Point<int> TimelineView::midiLanePoint (int lane, double t) const
{
    if (lane == kPartsLane) return { juce::roundToInt (timeToX (t)) + 2, (rulerHeight + partsBottom()) / 2 };
    if (const int k = lane - (int) midiLanes.size() - 2; k >= 0)
        return { juce::roundToInt (timeToX (t)) + 2, audioTop() + k * audioHeight + audioHeight / 2 };
    return { juce::roundToInt (timeToX (t)) + 2, midiTop() + lane * midiLaneHeight + 3 + midiRowHeight / 2 };
}

double TimelineView::timeOfBar (int bar, int beat) const
{
    for (const auto& l : data.grid)
        if (l.bar == bar && l.beat == beat - 1) return l.time;
    return -1.0;
}

juce::String TimelineView::midiLaneText (int lane, int what) const
{
    juce::StringArray out;
    auto when = [&] (double t, const juce::String& words) { return what == 1 ? juce::String (t, 2) : what == 2 ? barBeatText (data.grid, t) : words; };
    if (lane == (int) midiLanes.size())
    {
        for (const auto& b : countIns) out.add (when (b.count.time, b.label));
        return out.joinIntoString (", ");
    }
    if (const int k = lane - (int) midiLanes.size() - 2; k >= 0 && k < (int) audioLanes.size())
    {
        for (const auto& c : audioLanes[(size_t) k].clips) out.add (when (c.clip.position, c.label));
        return out.joinIntoString (", ");
    }
    if (lane == (int) midiLanes.size() + 1)
    {
        for (const auto& b : words) out.add (when (b.word.time, b.word.text));
        return out.joinIntoString (", ");
    }
    if (! juce::isPositiveAndBelow (lane, (int) midiLanes.size())) return "(no such lane)";
    const auto& l = midiLanes[(size_t) lane];
    for (size_t i = 0; i < l.changes.size(); ++i) out.add (when (l.changes[i].time, l.longText[i]));
    return out.joinIntoString (", ");
}

//==============================================================================
void TimelineView::paintMidiLanes (juce::Graphics& g, double t0, double t1)
{
    juce::ignoreUnused (t0, t1);
    // (scrolled up, they go under the ruler and the parts)
    juce::Graphics::ScopedSaveState lanesOnly (g);
    g.reduceClipRegion (0, partsBottom(), getWidth(), std::max (0, getHeight() - partsBottom()));
    const int w = getWidth(), top = midiTop(), n = (int) midiLanes.size();
    const auto font = markFont();
    const bool moving = gesture == Gesture::MidiMove && dragged && std::abs (midiMoveDt) > 1.0e-9;
    const float shift = (float) (midiMoveDt * pxPerSec);

    g.setColour (colours::outline);
    g.drawHorizontalLine (top, 0.0f, (float) w);

    auto laneLabel = [&] (int y0, const juce::String& name, const juce::String& under, bool bright)
    {
        g.setFont (fonts::mono (13.5f));
        g.setColour (bright ? colours::bright : colours::dim);
        g.drawText (name, 10, y0 + 3, labelWidth - 16, 17, juce::Justification::centredLeft, true);
        g.setFont (fonts::mono (11.5f));
        g.setColour (colours::dim);
        g.drawText (under, 10, y0 + 19, labelWidth - 16, 14, juce::Justification::centredLeft, true);
    };
    auto laneBack = [&] (int i, int y0)
    {
        if (i % 2 == 1)
        {
            g.setColour (colours::panelHi.withAlpha (0.35f));
            g.fillRect (labelWidth, y0, w - labelWidth, midiLaneHeight);
        }
        if (i > 0)
        {
            g.setColour (laneLine (0.5f));
            g.drawHorizontalLine (y0, 0.0f, (float) w);
        }
    };
    // where a click with the Draw tool would put something
    auto hoverGhost = [&] (int y0, double at)
    {
        const float gx = timeToX (at);
        g.setColour (colours::text.withAlpha (0.5f));
        for (float y = (float) y0 + 3; y < (float) (y0 + midiLaneHeight - 3); y += 4.0f) g.fillRect (gx - 0.5f, y, 1.0f, 2.0f);
        g.setFont (fonts::mono (12.0f));
        g.drawText ("+", juce::roundToInt (gx) + 3, y0 + 2, 14, 14, juce::Justification::centredLeft);
    };
    const bool drawing = hovering && gesture == Gesture::None && (tool == Tool::Draw || tool == Tool::Paint) && mousePos.x >= labelWidth;

    // --- one lane per MIDI track
    for (int i = 0; i < n; ++i)
    {
        const auto& lane = midiLanes[(size_t) i];
        const int y0 = top + i * midiLaneHeight;
        laneBack (i, y0);
        juce::String under = lane.device.isNotEmpty() ? lane.device : juce::String ("no device yet");
        if (lane.channel > 0) under << ", ch " << lane.channel;
        laneLabel (y0, lane.name + (lane.muted ? "  (muted)" : ""), under, ! lane.muted);

        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (labelWidth, y0 + 1, w - labelWidth, midiLaneHeight - 1);
        const auto boxes = midiBoxes (i);
        g.setFont (font);
        auto drawMark = [&] (const MidiMarkBox& b, size_t m, float dx, float alpha, bool picked, bool ghost)
        {
            const auto& c = lane.changes[m];
            const auto col = midiMarkColour (c, lane.model);
            const float x = b.x + dx;
            g.setColour (col.withAlpha (0.95f * alpha));
            g.fillRect (x - 0.75f, (float) y0 + 2.0f, 1.5f, (float) midiLaneHeight - 4.0f);
            if (b.labelled)
            {
                const auto box = juce::Rectangle<float> (x, (float) (y0 + 3 + b.row * midiRowHeight), b.right - b.x, (float) midiRowHeight - 1.0f);
                g.setColour (col.withAlpha ((ghost ? 0.18f : 0.32f) * alpha));
                g.fillRect (box);
                g.setColour (colours::cream.withAlpha (alpha));
                g.drawText (b.shortForm ? lane.shortText[m] : lane.longText[m], box.withTrimmedLeft (4.0f).toNearestInt(), juce::Justification::centredLeft, false);
                if (ghost) { g.setColour (col); g.drawRect (box, 1.0f); }
                if (picked) { g.setColour (colours::hot); g.drawRect (box.expanded (1.5f), 1.5f); }
            }
            else
            {
                // no room for its words: a dot under the tick says there's more (the tooltip has it)
                g.setColour (col.withAlpha (alpha));
                g.fillEllipse (x - 2.5f, (float) (y0 + midiLaneHeight) - 8.0f, 5.0f, 5.0f);
                if (picked) { g.setColour (colours::hot); g.drawRect (juce::Rectangle<float> (x - 3.5f, (float) y0 + 2.0f, 7.0f, (float) midiLaneHeight - 4.0f), 1.5f); }
            }
        };
        for (size_t m = 0; m < lane.changes.size(); ++m)
        {
            const auto& b = boxes[m];
            if (b.right < (float) labelWidth - 4.0f || b.x > (float) w + 4.0f) continue;
            const bool picked = ! midiSelection.empty() && isMidiSelected ({ lane.track, lane.changes[m] });
            const bool erasing = std::find (midiErase.begin(), midiErase.end(), std::make_pair (i, (int) m)) != midiErase.end();
            drawMark (b, m, 0.0f, erasing || (moving && picked) ? 0.3f : 1.0f, picked && ! moving, false);
        }
        if (moving)
            for (size_t m = 0; m < lane.changes.size(); ++m)
                if (isMidiSelected ({ lane.track, lane.changes[m] })) drawMark (boxes[m], m, shift, 1.0f, false, true);
        if (drawing && midiLaneAt (mousePos.y) == i && midiMarkAt (boxes, mousePos.x, -1) < 0)
            hoverGhost (y0, snapNearest (xToTime (mousePos.x), false));
    }

    // --- the Count-ins lane
    {
        const int y0 = countLaneTop();
        laneBack (n, y0);
        laneLabel (y0, "Count-ins", "beeps or voice, on Cues", true);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (labelWidth, y0 + 1, w - labelWidth, midiLaneHeight - 1);
        auto drawBlock = [&] (const CountInBlock& b, float dx, double end, float alpha, bool picked, bool ghost)
        {
            const float x0 = timeToX (b.count.time) + dx, x1 = std::max (x0 + 8.0f, timeToX (end) + dx);
            const auto r = juce::Rectangle<float> (x0, (float) y0 + 3.0f, x1 - x0, (float) midiLaneHeight - 6.0f);
            g.setColour (countInColour().withAlpha ((ghost ? 0.16f : 0.30f) * alpha));
            g.fillRect (r);
            g.setColour (countInColour().withAlpha (0.95f * alpha));
            g.fillRect (r.withWidth (2.0f));
            if (ghost) g.drawRect (r, 1.0f);
            // its beats: a tick each, the spoken numbers on them when there's room
            const double beatPx = b.beats.size() > 1 ? (b.beats[1] - b.beats[0]) * pxPerSec : 999.0;
            g.setFont (markFont());
            const auto shown = end > b.end + 1.0e-6 || end < b.end - 1.0e-6 ? juce::String() : b.label;   // (resizing: only the ticks)
            for (size_t k = 0; k < b.beats.size() && b.beats[k] < end - 1.0e-6; ++k)
            {
                const float bx = timeToX (b.beats[k]) + dx;
                g.setColour (countInColour().withAlpha (0.8f * alpha));
                if (k > 0) g.fillRect (bx - 0.5f, r.getBottom() - 7.0f, 1.0f, 5.0f);
                if (b.count.voice && beatPx >= 14.0)
                {
                    g.setColour (colours::cream.withAlpha (alpha));
                    g.drawText (juce::String ((int) k + 1), juce::Rectangle<float> (bx + 3.0f, r.getY(), 14.0f, 16.0f).toNearestInt(), juce::Justification::centredLeft, false);
                }
            }
            if (! b.count.voice || beatPx < 14.0)
            {
                g.setColour (colours::cream.withAlpha (alpha));
                g.drawText (shown, r.withTrimmedLeft (5.0f).withHeight (16.0f).toNearestInt(), juce::Justification::centredLeft, false);
            }
            if (picked) { g.setColour (colours::hot); g.drawRect (r.expanded (1.5f), 1.5f); }
        };
        for (int i = 0; i < (int) countIns.size(); ++i)
        {
            const auto& b = countIns[(size_t) i];
            if (b.end < xToTime ((float) labelWidth) - 1.0 || b.count.time > xToTime ((float) w)) continue;
            const bool picked = isCountSelected (b.count.time);
            const bool erasing = std::find (midiErase.begin(), midiErase.end(), std::make_pair (n, i)) != midiErase.end();
            if (gesture == Gesture::CountResize && i == midiDownMark)
            {
                // its new length while you drag its end
                const double step = b.beats.size() > 1 ? b.beats[1] - b.beats[0] : (b.end - b.count.time);
                std::vector<double> beats;
                for (int k = 0; k < countResizeBeats; ++k) beats.push_back (b.count.time + step * k);
                auto ghost = b;
                ghost.beats = beats;
                ghost.label = app::countInLabel ({ b.count.time, countResizeBeats, b.count.voice });
                drawBlock (ghost, 0.0f, beats.back() + step, 1.0f, true, true);
                continue;
            }
            drawBlock (b, 0.0f, b.end, erasing || (moving && picked) ? 0.3f : 1.0f, picked && ! moving, false);
            if (moving && picked) drawBlock (b, shift, b.end, 1.0f, false, true);
        }
        if (drawing && mousePos.y >= y0 && mousePos.y < y0 + midiLaneHeight && countInAt (mousePos) < 0)
            hoverGhost (y0, mousePos.x >= labelWidth ? snapToGrid (data.grid, -1.0, xToTime (mousePos.x)) : 0.0);
    }

    // --- the Say lane
    {
        const int y0 = sayLaneTop();
        laneBack (n + 1, y0);
        laneLabel (y0, "Say", "a word, on Cues", true);
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (labelWidth, y0 + 1, w - labelWidth, midiLaneHeight - 1);
        g.setFont (font);
        auto drawWord = [&] (const SayBlock& b, float dx, float alpha, bool picked, bool ghost)
        {
            const float x0 = timeToX (b.word.time) + dx;
            g.setColour (sayColour().withAlpha (0.95f * alpha));
            g.fillRect (x0 - 0.75f, (float) y0 + 2.0f, 1.5f, (float) midiLaneHeight - 4.0f);
            const auto box = juce::Rectangle<float> (x0, (float) y0 + 3.0f, b.width, (float) midiRowHeight - 1.0f);
            g.setColour (sayColour().withAlpha ((ghost ? 0.18f : 0.32f) * alpha));
            g.fillRect (box);
            if (ghost) { g.setColour (sayColour()); g.drawRect (box, 1.0f); }
            g.setColour (colours::cream.withAlpha (alpha));
            g.drawText ("\"" + b.word.text + "\"", box.withTrimmedLeft (4.0f).toNearestInt(), juce::Justification::centredLeft, false);
            if (picked) { g.setColour (colours::hot); g.drawRect (box.expanded (1.5f), 1.5f); }
        };
        for (int i = 0; i < (int) words.size(); ++i)
        {
            const auto& b = words[(size_t) i];
            const float x0 = timeToX (b.word.time);
            if (x0 + b.width < (float) labelWidth || x0 > (float) w) continue;
            const bool picked = isSaySelected (b.word.time);
            const bool erasing = std::find (midiErase.begin(), midiErase.end(), std::make_pair (n + 1, i)) != midiErase.end();
            drawWord (b, 0.0f, erasing || (moving && picked) ? 0.3f : 1.0f, picked && ! moving, false);
            if (moving && picked) drawWord (b, shift, 1.0f, false, true);
        }
        if (drawing && mousePos.y >= y0 && mousePos.y < y0 + midiLaneHeight && wordAt (mousePos) < 0)
            hoverGhost (y0, snapNearest (xToTime (mousePos.x), false));
    }

    paintAudioLanes (g);

    if (gesture == Gesture::MidiMarquee && dragged && ! marquee.isEmpty())
    {
        g.setColour (colours::accent.withAlpha (0.12f));
        g.fillRect (marquee);
        g.setColour (colours::accent);
        g.drawRect (marquee, 1.0f);
    }
}

juce::String TimelineView::midiTooltip (juce::Point<float> p) const
{
    const int n = (int) midiLanes.size();
    if (p.y >= audioTop()) return audioTooltip (p);
    const bool onCounts = p.y >= countLaneTop() && p.y < countLaneTop() + midiLaneHeight;
    if (onCounts) return countTooltip (p);
    if (p.y >= sayLaneTop() && p.y < sayLaneTop() + midiLaneHeight) return sayTooltip (p);
    const int laneIndex = midiLaneAt (p.y);
    if (laneIndex < 0 || laneIndex >= n) return {};
    const auto& lane = midiLanes[(size_t) laneIndex];
    if (p.x < labelWidth)
    {
        juce::String t = lane.trackName + ": sends to " + (lane.device.isNotEmpty() ? lane.device : juce::String ("no device yet (pick it on the Set tab)"))
                         + (lane.channel > 0 ? ", channel " + juce::String (lane.channel) : juce::String()) + ".";
        if (std::abs (lane.playOffset) > 0.0005)
            t << "\nIts changes go out " << juce::roundToInt (std::abs (lane.playOffset) * 1000.0) << " ms " << (lane.playOffset < 0.0 ? "early" : "late")
              << "; here they show on the grid, where they're written.";
        t << "\nDouble-click the lane to add a change (or click with the Draw tool).";
        return t;
    }
    int l = -1;
    if (const int mark = midiMarkUnder (p, l); mark >= 0)
    {
        const auto& c = lane.changes[(size_t) mark];
        return app::midiChangeText (c, lane.model) + "\nBar " + barBeatText (data.grid, c.time)
               + "\nDouble-click to change it or send it, drag to move it; Delete takes it out.";
    }
    return lane.name + ", bar " + barBeatText (data.grid, snapNearest (xToTime (p.x), false)) + ": double-click to add a change here"
           + (tool == Tool::Draw ? juce::String (" (or click)") : juce::String()) + ".";
}

juce::String TimelineView::sayTooltip (juce::Point<float> p) const
{
    if (p.x < labelWidth)
        return "Words said at a moment of a song (\"Break\", \"Chorus\", \"Stop\"): the computer's voice, on the Cues output.\n"
               "Double-click the lane to add one (or click with the Draw tool).";
    if (const int i = wordAt (p); i >= 0)
        return "Says \"" + words[(size_t) i].word.text + "\" at bar " + barBeatText (data.grid, words[(size_t) i].word.time)
               + ".\nDouble-click to change it, drag to move it; Delete takes it out.";
    return "Say, bar " + barBeatText (data.grid, snapNearest (xToTime (p.x), false)) + ": double-click to have a word said here"
           + (tool == Tool::Draw ? juce::String (" (or click)") : juce::String()) + ".";
}

juce::String TimelineView::countTooltip (juce::Point<float> p) const
{
    if (p.x < labelWidth)
        return "Extra count-ins inside songs (before a break, after a stop): beeps or the voice counting, on the Cues output, "
               "in time with the tempo. They play with the metronome off too.\nDouble-click the lane to add one (or click with the Draw tool).";
    if (const int i = countInAt (p); i >= 0)
    {
        const auto& b = countIns[(size_t) i];
        return "Count-in: " + (b.count.voice ? "the voice says " + app::countInLabel (b.count).replace (" ", ", ") : app::countInLabel (b.count))
               + ", from bar " + barBeatText (data.grid, b.count.time) + ".\nDouble-click to change it, drag to move it, drag its end for more or fewer beats.";
    }
    return "Count-ins, bar " + barBeatText (data.grid, snapToGrid (data.grid, -1.0, xToTime (p.x))) + ": double-click to add a count-in here"
           + (tool == Tool::Draw ? juce::String (" (or click)") : juce::String()) + ".";
}

//==============================================================================
void TimelineView::midiMouseDown (const juce::MouseEvent& e)
{
    gesture = Gesture::None;
    if (const int edge = audioEdgeAt (e.position); edge >= 0 && e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu())
    {
        // an audio lane's bottom edge, in the column of names: all of them taller or shorter (a double-click: as made)
        if (e.getNumberOfClicks() > 1)
        {
            setAudioHeight (defaultAudioHeight);
            if (onAudioHeightChanged) onAudioHeightChanged();
            return;
        }
        heightDragLane = edge;
        heightDragFrom = audioHeight;
        gesture = Gesture::AudioHeight;
        return;
    }
    if (e.position.x < labelWidth) return;
    selection.clear();
    partSelection.clear();
    const bool free = e.mods.isAltDown();
    const bool popup = e.mods.isRightButtonDown() || e.mods.isPopupMenu();
    downTime = xToTime (e.position.x);
    midiErase.clear();
    midiMoveDt = 0.0;
    const int n = (int) midiLanes.size();
    if (e.position.y >= audioTop())
    {
        // the audio lanes: pick and move clips; their menu on a right-click
        int al = -1;
        const int ci = clipAt (e.position, al);
        if (al < 0) return;
        midiDownLane = n + 2 + al;
        midiDownMark = ci;
        if (popup) { if (ci >= 0) showClipMenu (al, ci); return; }
        if (tool == Tool::Erase) { if (ci >= 0 && onMessage) onMessage ("The eraser leaves audio alone: drag a clip to move it, right-click it for its menu."); return; }
        if (ci >= 0)
        {
            const auto key = app::keyOf (audioLanes[(size_t) al].track, audioLanes[(size_t) al].clips[(size_t) ci].clip);
            if (e.mods.isShiftDown())
            {
                if (isClipSelected (key)) clipSelection.erase (std::find (clipSelection.begin(), clipSelection.end(), key));
                else clipSelection.push_back (key);
                repaint();
                return;
            }
            if (! isClipSelected (key)) { clipSelection = { key }; midiSelection.clear(); countSelection.clear(); saySelection.clear(); }
            moveAnchor = key.position;
            gesture = Gesture::MidiMove;
            repaint();
            return;
        }
        if (tool == Tool::Select)
        {
            gesture = Gesture::MidiMarquee;
            midiSelectionAtDown = e.mods.isShiftDown() ? midiSelection : std::vector<MidiKey>();
            countSelectionAtDown = e.mods.isShiftDown() ? countSelection : std::vector<double>();
            saySelectionAtDown = e.mods.isShiftDown() ? saySelection : std::vector<double>();
            clipSelectionAtDown = e.mods.isShiftDown() ? clipSelection : std::vector<app::ClipKey>();
            midiSelection = midiSelectionAtDown;
            countSelection = countSelectionAtDown;
            saySelection = saySelectionAtDown;
            clipSelection = clipSelectionAtDown;
            marquee = {};
        }
        repaint();
        return;
    }
    const bool onCounts = e.position.y >= countLaneTop() && e.position.y < countLaneTop() + midiLaneHeight;
    const bool onSay = e.position.y >= sayLaneTop() && e.position.y < sayLaneTop() + midiLaneHeight;
    int lane = -1, mark = -1;
    bool atEnd = false;
    if (onCounts) { lane = n; mark = countInAt (e.position, &atEnd); }
    else if (onSay) { lane = n + 1; mark = wordAt (e.position); }
    else mark = midiMarkUnder (e.position, lane);
    if (lane < 0) return;
    midiDownLane = lane;
    midiDownMark = mark;

    // a double-click: the editor (a new one in an empty place), with any tool; not right after erasing there
    if (e.getNumberOfClicks() >= 2 && ! popup && juce::Time::getMillisecondCounterHiRes() - lastMidiEraseMs > 700.0)
    {
        if (onCounts) openCountInEditor (mark, free ? snapNearest (downTime, false) : snapToGrid (data.grid, -1.0, downTime));
        else if (onSay) openSayEditor (mark, mark >= 0 ? words[(size_t) mark].word.time : snapNearest (downTime, free));
        else openMidiEditor (lane, mark, mark >= 0 ? midiLanes[(size_t) lane].changes[(size_t) mark].time : snapNearest (downTime, free));
        return;
    }
    if (popup || tool == Tool::Erase)
    {
        // right-click erases in every tool, as on the pads
        gesture = Gesture::MidiErase;
        if (mark >= 0) midiErase.push_back ({ lane, mark });
        repaint();
        return;
    }
    if (mark >= 0)
    {
        if (onCounts)
        {
            const double t = countIns[(size_t) mark].count.time;
            if (atEnd && ! e.mods.isShiftDown())
            {
                gesture = Gesture::CountResize;
                countSelection = { t };
                midiSelection.clear();
                saySelection.clear(); clipSelection.clear();
                countResizeBeats = countIns[(size_t) mark].count.beats;
                repaint();
                return;
            }
            if (e.mods.isShiftDown())
            {
                if (isCountSelected (t)) std::erase_if (countSelection, [t] (double s) { return std::abs (s - t) < 1.0e-6; });
                else countSelection.push_back (t);
                repaint();
                return;
            }
            if (! isCountSelected (t)) { countSelection = { t }; midiSelection.clear(); saySelection.clear(); clipSelection.clear(); }
            moveAnchor = t;
        }
        else if (onSay)
        {
            const double t = words[(size_t) mark].word.time;
            if (e.mods.isShiftDown())
            {
                if (isSaySelected (t)) std::erase_if (saySelection, [t] (double x) { return std::abs (x - t) < 1.0e-6; });
                else saySelection.push_back (t);
                repaint();
                return;
            }
            if (! isSaySelected (t)) { saySelection = { t }; midiSelection.clear(); countSelection.clear(); clipSelection.clear(); }
            moveAnchor = t;
        }
        else
        {
            const MidiKey k { midiLanes[(size_t) lane].track, midiLanes[(size_t) lane].changes[(size_t) mark] };
            if (e.mods.isShiftDown())
            {
                if (isMidiSelected (k)) midiSelection.erase (std::find (midiSelection.begin(), midiSelection.end(), k));
                else midiSelection.push_back (k);
                repaint();
                return;
            }
            if (! isMidiSelected (k)) { midiSelection = { k }; countSelection.clear(); saySelection.clear(); clipSelection.clear(); }
            moveAnchor = k.change.time;
        }
        gesture = Gesture::MidiMove;
        repaint();
        return;
    }
    if (tool == Tool::Select)
    {
        gesture = Gesture::MidiMarquee;
        midiSelectionAtDown = e.mods.isShiftDown() ? midiSelection : std::vector<MidiKey>();
        countSelectionAtDown = e.mods.isShiftDown() ? countSelection : std::vector<double>();
        saySelectionAtDown = e.mods.isShiftDown() ? saySelection : std::vector<double>();
        clipSelectionAtDown = e.mods.isShiftDown() ? clipSelection : std::vector<app::ClipKey>();
        midiSelection = midiSelectionAtDown;
        countSelection = countSelectionAtDown;
        saySelection = saySelectionAtDown;
        clipSelection = clipSelectionAtDown;
        marquee = {};
        repaint();
        return;
    }
    // Draw (and Paint): something new here, once it's clear it isn't a double-click; count-ins on the bars
    midiSelection.clear();
    countSelection.clear();
    saySelection.clear(); clipSelection.clear();
    gesture = Gesture::MidiAdd;
    midiAddAt = onCounts ? (free ? snapNearest (downTime, false) : snapToGrid (data.grid, -1.0, downTime)) : snapNearest (downTime, free);
    repaint();
}

void TimelineView::midiMouseDrag (const juce::MouseEvent& e)
{
    const bool free = e.mods.isAltDown();
    const double t = xToTime (e.position.x);
    const int n = (int) midiLanes.size();
    switch (gesture)
    {
        case Gesture::MidiMove:
            if (dragged) midiMoveDt = snapNearest (moveAnchor + (t - downTime), free) - moveAnchor;
            break;
        case Gesture::CountResize:
            if (juce::isPositiveAndBelow (midiDownMark, (int) countIns.size()))
            {
                const auto& b = countIns[(size_t) midiDownMark];
                const double step = b.beats.size() > 1 ? b.beats[1] - b.beats[0] : 0.5;
                const int most = b.count.voice ? 8 : 16;
                countResizeBeats = juce::jlimit (1, most, (int) std::lround ((t - b.count.time) / std::max (0.01, step)));
            }
            break;
        case Gesture::MidiErase:
        {
            if (e.position.y >= countLaneTop() && e.position.y < countLaneTop() + midiLaneHeight)
            {
                if (const int i = countInAt (e.position); i >= 0 && std::find (midiErase.begin(), midiErase.end(), std::make_pair (n, i)) == midiErase.end())
                    midiErase.push_back ({ n, i });
            }
            else if (e.position.y >= sayLaneTop() && e.position.y < sayLaneTop() + midiLaneHeight)
            {
                if (const int i = wordAt (e.position); i >= 0 && std::find (midiErase.begin(), midiErase.end(), std::make_pair (n + 1, i)) == midiErase.end())
                    midiErase.push_back ({ n + 1, i });
            }
            else
            {
                int lane = -1;
                const int mark = midiMarkUnder (e.position, lane);
                if (mark >= 0 && std::find (midiErase.begin(), midiErase.end(), std::make_pair (lane, mark)) == midiErase.end()) midiErase.push_back ({ lane, mark });
            }
            break;
        }
        case Gesture::MidiMarquee:
        {
            if (! dragged) break;
            marquee = juce::Rectangle<float> (downPos, e.position)
                          .getIntersection ({ (float) labelWidth, (float) partsBottom(), (float) (getWidth() - labelWidth), (float) (midiBandHeight() - showScroll) });
            midiSelection = midiSelectionAtDown;
            countSelection = countSelectionAtDown;
            saySelection = saySelectionAtDown;
            clipSelection = clipSelectionAtDown;
            const double a = xToTime (marquee.getX()), b = xToTime (marquee.getRight());
            for (int k = 0; k < (int) audioLanes.size(); ++k)
            {
                const float y0 = (float) (audioTop() + k * audioHeight);
                if (marquee.getBottom() < y0 || marquee.getY() > y0 + audioHeight) continue;
                const auto& lane = audioLanes[(size_t) k];
                for (const auto& c : lane.clips)
                    if (c.clip.position + c.clip.length > a && c.clip.position < b)
                        if (const auto key = app::keyOf (lane.track, c.clip); ! isClipSelected (key)) clipSelection.push_back (key);
            }
            for (int i = 0; i <= n + 1; ++i)
            {
                const float y0 = (float) (midiTop() + i * midiLaneHeight);
                if (marquee.getBottom() < y0 || marquee.getY() > y0 + midiLaneHeight) continue;
                if (i == n + 1)
                {
                    for (const auto& wd : words)
                        if (wd.word.time >= a && wd.word.time <= b && ! isSaySelected (wd.word.time)) saySelection.push_back (wd.word.time);
                    continue;
                }
                if (i == n)
                {
                    for (const auto& c : countIns)
                        if (c.end > a && c.count.time < b && ! isCountSelected (c.count.time)) countSelection.push_back (c.count.time);
                    continue;
                }
                const auto& lane = midiLanes[(size_t) i];
                for (const auto& c : lane.changes)
                    if (c.time >= a && c.time <= b && ! isMidiSelected ({ lane.track, c })) midiSelection.push_back ({ lane.track, c });
            }
            break;
        }
        default:
            break;
    }
}

void TimelineView::midiMouseUp (const juce::MouseEvent& e, Gesture g)
{
    const int n = (int) midiLanes.size();
    switch (g)
    {
        case Gesture::MidiMove:
            if (dragged && std::abs (midiMoveDt) > 1.0e-9) moveMidiSelection (midiMoveDt);
            else if (! dragged && tool == Tool::Select && ! e.mods.isShiftDown())
            {
                // a click on one of several picked: only it
                if (midiDownLane >= n + 2 && juce::isPositiveAndBelow (midiDownLane - n - 2, (int) audioLanes.size())
                    && juce::isPositiveAndBelow (midiDownMark, (int) audioLanes[(size_t) (midiDownLane - n - 2)].clips.size()))
                {
                    const auto& lane = audioLanes[(size_t) (midiDownLane - n - 2)];
                    clipSelection = { app::keyOf (lane.track, lane.clips[(size_t) midiDownMark].clip) };
                    midiSelection.clear(); countSelection.clear(); saySelection.clear();
                }
                else if (midiDownLane == n && juce::isPositiveAndBelow (midiDownMark, (int) countIns.size()))
                { countSelection = { countIns[(size_t) midiDownMark].count.time }; midiSelection.clear(); saySelection.clear(); clipSelection.clear(); }
                else if (midiDownLane == n + 1 && juce::isPositiveAndBelow (midiDownMark, (int) words.size()))
                { saySelection = { words[(size_t) midiDownMark].word.time }; midiSelection.clear(); countSelection.clear(); clipSelection.clear(); }
                else if (juce::isPositiveAndBelow (midiDownLane, n) && juce::isPositiveAndBelow (midiDownMark, (int) midiLanes[(size_t) midiDownLane].changes.size()))
                {
                    const auto& lane = midiLanes[(size_t) midiDownLane];
                    midiSelection = { { lane.track, lane.changes[(size_t) midiDownMark] } };
                    countSelection.clear();
                    saySelection.clear(); clipSelection.clear();
                }
            }
            break;

        case Gesture::CountResize:
            if (juce::isPositiveAndBelow (midiDownMark, (int) countIns.size()) && countResizeBeats != countIns[(size_t) midiDownMark].count.beats)
            {
                const auto old = countIns[(size_t) midiDownMark].count;
                auto now = old;
                now.beats = countResizeBeats;
                const auto problem = editMidi ("Count-in length", [&] (ShowSet& s) { return app::replaceCountIn (s, old, now); });
                if (problem.isNotEmpty() && onMessage) onMessage (problem);
                else if (onMessage) onMessage ("Count-in: " + app::countInLabel (now) + ".");
            }
            break;

        case Gesture::MidiErase:
            if (! midiErase.empty())
            {
                std::map<int, std::vector<MidiChange>> byTrack;
                std::vector<CountIn> counts;
                std::vector<SpokenWord> said;
                int changes = 0;
                for (const auto& [lane, mark] : midiErase)
                {
                    if (lane == n) { if (juce::isPositiveAndBelow (mark, (int) countIns.size())) counts.push_back (countIns[(size_t) mark].count); continue; }
                    if (lane == n + 1) { if (juce::isPositiveAndBelow (mark, (int) words.size())) said.push_back (words[(size_t) mark].word); continue; }
                    if (! juce::isPositiveAndBelow (lane, n)) continue;
                    const auto& l = midiLanes[(size_t) lane];
                    if (juce::isPositiveAndBelow (mark, (int) l.changes.size())) { byTrack[l.track].push_back (l.changes[(size_t) mark]); ++changes; }
                }
                const auto problem = editMidi (showUndoName ("Delete", changes, (int) counts.size(), (int) said.size()), [&] (ShowSet& s)
                {
                    for (const auto& [track, list] : byTrack)
                        if (auto p = app::removeMidiChanges (s, track, list); p.isNotEmpty()) return p;
                    if (auto p = app::removeCountIns (s, counts); p.isNotEmpty()) return p;
                    return app::removeSpokenWords (s, said);
                });
                if (problem.isNotEmpty() && onMessage) onMessage (problem);
                midiSelection.clear();
                countSelection.clear();
                saySelection.clear(); clipSelection.clear();
                lastMidiEraseMs = juce::Time::getMillisecondCounterHiRes();
            }
            break;

        case Gesture::MidiAdd:
            if (! dragged)
            {
                // the editor opens once it's clear this click isn't the first of a double-click (that opens it at once)
                const int lane = midiDownLane, token = midiPending;
                const double at = midiAddAt;
                juce::Component::SafePointer<TimelineView> safe (this);
                juce::Timer::callAfterDelay (juce::MouseEvent::getDoubleClickTimeout() + 40, [safe, lane, at, token]
                {
                    if (safe == nullptr || safe->midiPending != token || ! safe->isShowing() || ! safe->showMode) return;
                    if (lane == (int) safe->midiLanes.size()) safe->openCountInEditor (-1, at);
                    else if (lane == (int) safe->midiLanes.size() + 1) safe->openSayEditor (-1, at);
                    else safe->openMidiEditor (lane, -1, at);
                });
            }
            break;

        case Gesture::MidiMarquee:
            if (midiSelectionCount() > 1 && onMessage)
                onMessage (juce::String (midiSelectionCount()) + " picked: drag one to move them all, Delete takes them out (Esc lets go).");
            break;

        default:
            break;
    }
    midiErase.clear();
    midiMoveDt = 0.0;
}

//==============================================================================
juce::String TimelineView::editMidi (const juce::String& undoName, const std::function<juce::String (ShowSet&)>& fn)
{
    auto* host = lights.getReaper().appHost();
    if (host == nullptr) return "The set isn't there.";
    auto& doc = host->document();
    auto next = doc.get();
    if (const auto problem = fn (next); problem.isNotEmpty()) return problem;
    doc.edit (undoName, [&next] (ShowSet& s) { s = std::move (next); });
    if (onEdited) onEdited();
    return {};
}

void TimelineView::moveMidiSelection (double dt)
{
    if (midiSelectionCount() == 0) return;
    std::map<int, std::vector<MidiChange>> byTrack;
    for (const auto& k : midiSelection) byTrack[k.track].push_back (k.change);
    std::vector<CountIn> counts;
    for (double t : countSelection)
        for (const auto& b : countIns) if (std::abs (b.count.time - t) < 1.0e-6) counts.push_back (b.count);
    std::vector<SpokenWord> said;
    for (double t : saySelection)
        for (const auto& b : words) if (std::abs (b.word.time - t) < 1.0e-6) said.push_back (b.word);
    const auto clips = clipSelection;
    std::vector<MidiKey> afterMidi;
    std::vector<CountIn> afterCounts;
    std::vector<SpokenWord> afterWords;
    std::vector<app::ClipKey> afterClips;
    const int total = (int) (midiSelection.size() + counts.size() + said.size() + clips.size());
    const auto problem = editMidi (showUndoName ("Move", (int) midiSelection.size(), (int) counts.size(), (int) said.size(), (int) clips.size()), [&] (ShowSet& s)
    {
        afterMidi.clear();
        for (const auto& [track, list] : byTrack)
        {
            std::vector<MidiChange> moved;
            if (auto p = app::moveMidiChanges (s, track, list, dt, &moved); p.isNotEmpty()) return p;
            for (const auto& m : moved) afterMidi.push_back ({ track, m });
        }
        if (auto p = app::moveCountIns (s, counts, dt, &afterCounts); p.isNotEmpty()) return p;
        if (auto p = app::moveSpokenWords (s, said, dt, &afterWords); p.isNotEmpty()) return p;
        return clips.empty() ? juce::String() : app::moveClips (s, clips, dt, &afterClips);
    });
    if (problem.isNotEmpty()) { if (onMessage) onMessage (problem); return; }
    midiSelection = afterMidi;
    countSelection.clear();
    for (const auto& c : afterCounts) countSelection.push_back (c.time);
    saySelection.clear(); clipSelection.clear();
    for (const auto& w : afterWords) saySelection.push_back (w.time);
    clipSelection = afterClips;
    repaint();
    const double first = ! afterMidi.empty() ? afterMidi.front().change.time : ! afterCounts.empty() ? afterCounts.front().time
                                             : ! afterWords.empty() ? afterWords.front().time : ! afterClips.empty() ? afterClips.front().position : 0.0;
    if (onMessage && total == 1) onMessage ("Moved to bar " + barBeatText (data.grid, first) + ".");
}

void TimelineView::nudgeMidiSelection (bool later, bool small)
{
    double first = 1.0e12;
    for (const auto& k : midiSelection) first = std::min (first, k.change.time);
    for (double t : countSelection) first = std::min (first, t);
    for (double t : saySelection) first = std::min (first, t);
    for (const auto& k : clipSelection) first = std::min (first, k.position);
    if (first > 1.0e11) return;
    if (small) { moveMidiSelection (later ? 0.010 : -0.010); return; }   // Alt: 10 ms
    const double q = effectiveGrid();
    const double target = later ? nextGridLine (data.grid, q, first) : gridLineAtOrBefore (data.grid, q, first - 1.0e-4);
    moveMidiSelection (target - first);
}

void TimelineView::deleteMidiSelection()
{
    if (midiSelectionCount() == 0) return;
    std::map<int, std::vector<MidiChange>> byTrack;
    for (const auto& k : midiSelection) byTrack[k.track].push_back (k.change);
    std::vector<CountIn> counts;
    for (double t : countSelection)
        for (const auto& b : countIns) if (std::abs (b.count.time - t) < 1.0e-6) counts.push_back (b.count);
    std::vector<SpokenWord> said;
    for (double t : saySelection)
        for (const auto& b : words) if (std::abs (b.word.time - t) < 1.0e-6) said.push_back (b.word);
    const int total = (int) (midiSelection.size() + counts.size() + said.size());
    if (total == 0)
    {
        // (the audio clips stay: Delete is for the changes, count-ins and words)
        if (onMessage) onMessage ("Audio clips stay: drag them, or right-click one for its menu.");
        return;
    }
    const auto problem = editMidi (showUndoName ("Delete", (int) midiSelection.size(), (int) counts.size(), (int) said.size(), 0), [&] (ShowSet& s)
    {
        for (const auto& [track, list] : byTrack)
            if (auto p = app::removeMidiChanges (s, track, list); p.isNotEmpty()) return p;
        if (auto p = app::removeCountIns (s, counts); p.isNotEmpty()) return p;
        return app::removeSpokenWords (s, said);
    });
    if (problem.isNotEmpty()) { if (onMessage) onMessage (problem); return; }
    midiSelection.clear();
    countSelection.clear();
    saySelection.clear(); clipSelection.clear();
    if (onMessage) onMessage (total == 1 ? juce::String ("Taken out. Z puts it back.") : juce::String (total) + " taken out. Z puts them back.");
    repaint();
}

//==============================================================================
void TimelineView::openMidiEditor (int laneIndex, int mark, double t)
{
    if (! juce::isPositiveAndBelow (laneIndex, (int) midiLanes.size())) return;
    auto* host = lights.getReaper().appHost();
    if (host == nullptr) return;
    const auto lane = midiLanes[(size_t) laneIndex];
    const bool editing = juce::isPositiveAndBelow (mark, (int) lane.changes.size());
    MidiChange start;
    if (editing) start = lane.changes[(size_t) mark];
    else
    {
        const auto songs = app::songsOf (host->document().get());
        if (std::none_of (songs.begin(), songs.end(), [t] (const app::SongInfo& s) { return t >= s.start - 1.0e-6 && t < s.end - 1.0e-6; }))
        {
            if (onMessage) onMessage ("Changes go inside a song: here is between songs.");
            return;
        }
        // a new one starts as the change before it on the lane (the next snapshot after a preset is a number away)
        for (const auto& c : lane.changes) if (c.time < t - 1.0e-6) start = c;
        if (lane.changes.empty() && lane.model != HelixModel::None) start.kind = MidiChange::Kind::Program;
        start.item = start.index = -1;
        start.time = t;
    }
    if (editing) { midiSelection = { { lane.track, start } }; countSelection.clear(); saySelection.clear(); clipSelection.clear(); repaint(); }

    const int track = lane.track;
    const auto model = lane.model;
    auto panel = std::make_unique<MidiChangePanel> (lane, editing, start, barBeatText (data.grid, start.time));
    juce::Component::SafePointer<TimelineView> safe (this);
    panel->onSend = [safe, track, model] (const MidiChange& c) -> juce::String
    {
        auto* h = safe != nullptr ? safe->lights.getReaper().appHost() : nullptr;
        if (h == nullptr) return {};
        const auto& set = h->document().get();
        if (! juce::isPositiveAndBelow (track, (int) set.tracks.size())) return "That MIDI track isn't in the set any more.";
        return app::sendMidiChangeNow (set.tracks[(size_t) track], c, model, h->sendMidi);
    };
    panel->onCommit = [safe, track, editing, start] (const MidiChange& c) -> juce::String
    {
        if (safe == nullptr) return {};
        if (editing && MidiKey { track, start } == MidiKey { track, c } && start.value == c.value) return {};   // as it was
        const auto problem = safe->editMidi (editing ? "Change MIDI change" : "Add MIDI change", [&] (ShowSet& s)
        {
            return editing ? app::replaceMidiChange (s, track, start, c) : app::addMidiChangeAt (s, track, c);
        });
        if (problem.isEmpty()) { safe->midiSelection = { { track, c } }; safe->countSelection.clear(); safe->saySelection.clear(); safe->clipSelection.clear(); safe->repaint(); }
        return problem;
    };
    panel->onDelete = [safe, track, start]() -> juce::String
    {
        if (safe == nullptr) return {};
        const auto problem = safe->editMidi ("Delete MIDI change", [&] (ShowSet& s) { return app::removeMidiChanges (s, track, { start }); });
        if (problem.isEmpty()) { safe->midiSelection.clear(); safe->repaint(); }
        return problem;
    };
    const auto at = midiLanePoint (laneIndex, start.time);
    const juce::Rectangle<int> area (juce::jlimit (labelWidth, getWidth() - 4, at.x - 4), midiTop() + laneIndex * midiLaneHeight, 8, midiLaneHeight);
    juce::CallOutBox::launchAsynchronously (std::move (panel), localAreaToGlobal (area), nullptr);
}

void TimelineView::openCountInEditor (int index, double t)
{
    auto* host = lights.getReaper().appHost();
    if (host == nullptr) return;
    const bool editing = juce::isPositiveAndBelow (index, (int) countIns.size());
    CountIn start;
    if (editing) start = countIns[(size_t) index].count;
    else
    {
        const auto& set = host->document().get();
        const auto songs = app::songsOf (set);
        if (std::none_of (songs.begin(), songs.end(), [t] (const app::SongInfo& s) { return t >= s.start - 1.0e-6 && t < s.end - 1.0e-6; }))
        {
            if (onMessage) onMessage ("Count-ins go inside a song: here is between songs.");
            return;
        }
        start.time = t;
        start.beats = app::beatsInBarAt (set.tempo, t);   // a bar of the signature there
        for (const auto& b : countIns) if (b.count.time < t) start.voice = b.count.voice;   // as the one before
    }
    if (editing) { countSelection = { start.time }; midiSelection.clear(); saySelection.clear(); clipSelection.clear(); repaint(); }

    auto panel = std::make_unique<CountInPanel> (editing, start, barBeatText (data.grid, start.time));
    juce::Component::SafePointer<TimelineView> safe (this);
    panel->onCommit = [safe, editing, start] (const CountIn& c) -> juce::String
    {
        if (safe == nullptr) return {};
        if (editing && c.beats == start.beats && c.voice == start.voice) return {};
        const auto problem = safe->editMidi (editing ? "Change count-in" : "Add count-in", [&] (ShowSet& s)
        {
            return editing ? app::replaceCountIn (s, start, c) : app::addCountIn (s, c);
        });
        if (problem.isEmpty()) { safe->countSelection = { c.time }; safe->midiSelection.clear(); safe->saySelection.clear(); safe->clipSelection.clear(); safe->repaint(); }
        return problem;
    };
    panel->onDelete = [safe, start]() -> juce::String
    {
        if (safe == nullptr) return {};
        const auto problem = safe->editMidi ("Delete count-in", [&] (ShowSet& s) { return app::removeCountIns (s, { start }); });
        if (problem.isEmpty()) { safe->countSelection.clear(); safe->repaint(); }
        return problem;
    };
    const juce::Rectangle<int> area (juce::jlimit (labelWidth, getWidth() - 4, juce::roundToInt (timeToX (start.time)) - 2), countLaneTop(), 8, midiLaneHeight);
    juce::CallOutBox::launchAsynchronously (std::move (panel), localAreaToGlobal (area), nullptr);
}

void TimelineView::openSayEditor (int index, double t)
{
    auto* host = lights.getReaper().appHost();
    if (host == nullptr) return;
    const bool editing = juce::isPositiveAndBelow (index, (int) words.size());
    SpokenWord start;
    if (editing) start = words[(size_t) index].word;
    else
    {
        const auto songs = app::songsOf (host->document().get());
        if (std::none_of (songs.begin(), songs.end(), [t] (const app::SongInfo& s) { return t >= s.start - 1.0e-6 && t < s.end - 1.0e-6; }))
        {
            if (onMessage) onMessage ("Words go inside a song: here is between songs.");
            return;
        }
        start.time = t;
    }
    if (editing) { saySelection = { start.time }; midiSelection.clear(); countSelection.clear(); clipSelection.clear(); repaint(); }

    auto panel = std::make_unique<SayPanel> (editing, start, barBeatText (data.grid, start.time));
    juce::Component::SafePointer<TimelineView> safe (this);
    panel->onCommit = [safe, editing, start] (const SpokenWord& w) -> juce::String
    {
        if (safe == nullptr) return {};
        if (editing && w.text == start.text) return {};
        const auto problem = safe->editMidi (editing ? "Change word" : "Add word", [&] (ShowSet& s)
        {
            return editing ? app::replaceSpokenWord (s, start, w) : app::addSpokenWord (s, w);
        });
        if (problem.isEmpty()) { safe->saySelection = { w.time }; safe->midiSelection.clear(); safe->countSelection.clear(); safe->clipSelection.clear(); safe->repaint(); }
        return problem;
    };
    panel->onDelete = [safe, start]() -> juce::String
    {
        if (safe == nullptr) return {};
        const auto problem = safe->editMidi ("Delete word", [&] (ShowSet& s) { return app::removeSpokenWords (s, { start }); });
        if (problem.isEmpty()) { safe->saySelection.clear(); safe->clipSelection.clear(); safe->repaint(); }
        return problem;
    };
    const juce::Rectangle<int> area (juce::jlimit (labelWidth, getWidth() - 4, juce::roundToInt (timeToX (start.time)) - 2), sayLaneTop(), 8, midiLaneHeight);
    juce::CallOutBox::launchAsynchronously (std::move (panel), localAreaToGlobal (area), nullptr);
}

//==============================================================================
// The audio lanes

TimelineView::~TimelineView()
{
    if (overviewsHeard) AudioOverviews::instance().removeChangeListener (this);
    if (spectraHeard) AudioSpectra::instance().removeChangeListener (this);
}

void TimelineView::setAudioLanes (std::vector<AudioLane> l)
{
    audioLanes = std::move (l);
    if (! overviewsHeard && ! audioLanes.empty())
    {
        AudioOverviews::instance().addChangeListener (this);   // (their waveforms come in the background)
        overviewsHeard = true;
    }
    std::erase_if (clipSelection, [this] (const app::ClipKey& k)
    {
        for (const auto& lane : audioLanes)
            if (lane.track == k.track)
                for (const auto& c : lane.clips) if (app::keyOf (lane.track, c.clip) == k) return false;
        return true;
    });
    clampScroll();
    repaint();
}

int TimelineView::audioLaneAt (float y) const
{
    if (! onShowLanes (y) || y < (float) audioTop()) return -1;
    const int k = (int) std::floor ((y - audioTop()) / audioHeight);
    return juce::isPositiveAndBelow (k, (int) audioLanes.size()) ? k : -1;
}

int TimelineView::clipAt (juce::Point<float> p, int& lane) const
{
    lane = audioLaneAt (p.y);
    if (lane < 0 || p.x < labelWidth) return -1;
    const double t = xToTime (p.x), tol = 2.0 / pxPerSec;
    int best = -1;
    const auto& clips = audioLanes[(size_t) lane].clips;
    for (int i = 0; i < (int) clips.size(); ++i)
        if (t >= clips[(size_t) i].clip.position - tol && t <= clips[(size_t) i].clip.position + clips[(size_t) i].clip.length + tol) best = i;
    return best;
}

void TimelineView::paintAudioLanes (juce::Graphics& g)
{
    const int w = getWidth(), n = (int) midiLanes.size();
    const bool moving = gesture == Gesture::MidiMove && dragged && std::abs (midiMoveDt) > 1.0e-9;
    const float shift = (float) (midiMoveDt * pxPerSec);
    auto& overviews = AudioOverviews::instance();
    spectrumUsed.clear();
    for (int k = 0; k < (int) audioLanes.size(); ++k)
    {
        const auto& lane = audioLanes[(size_t) k];
        const int y0 = audioTop() + k * audioHeight;
        if (y0 + audioHeight < partsBottom() || y0 > getHeight()) continue;
        if ((n + 2 + k) % 2 == 1)
        {
            g.setColour (colours::panelHi.withAlpha (0.35f));
            g.fillRect (labelWidth, y0, w - labelWidth, audioHeight);
        }
        g.setColour (laneLine (k == 0 ? 0.9f : 0.5f));
        g.drawHorizontalLine (y0, 0.0f, (float) w);
        g.setFont (fonts::mono (12.5f));
        g.setColour (colours::bright);
        g.drawText (lane.name, 10, y0 + 1, labelWidth - 16, 15, juce::Justification::centredLeft, true);
        g.setFont (fonts::mono (11.0f));
        g.setColour (colours::dim);
        if (! lane.role.equalsIgnoreCase (lane.name) && audioHeight >= 28) g.drawText (lane.role, 10, y0 + 15, labelWidth - 16, 13, juce::Justification::centredLeft, true);

        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (labelWidth, y0 + 1, w - labelWidth, audioHeight - 1);
        auto drawClip = [&] (const AudioLane::Clip& c, float dx, float alpha, bool picked, bool ghost)
        {
            const float x0 = timeToX (c.clip.position) + dx, x1 = std::max (x0 + 3.0f, timeToX (c.clip.position + c.clip.length) + dx);
            if (x1 < (float) labelWidth || x0 > (float) w) return;
            const auto r = juce::Rectangle<float> (x0, (float) y0 + 2.0f, x1 - x0, (float) audioHeight - 4.0f);
            g.setColour (showInk (2).withAlpha ((ghost ? 0.06f : 0.12f) * alpha));
            g.fillRect (r);
            // the waveform: the loudest sample under every pixel, from the middle up and down
            const auto sound = r.withTrimmedTop (12.0f);   // (under the name, which stays on top)
            if (spectrogram && ! ghost)
            {
                const int from = (int) std::floor (std::max (x0, (float) labelWidth)), to = (int) std::ceil (std::min (x1, (float) w));
                const double perPixel = c.clip.rate / pxPerSec;
                if (const auto* img = spectrumImage (c.file, c.clip.offset + (xToTime ((float) from - dx) - c.clip.position) * c.clip.rate, perPixel, to - from, c.clip.loop))
                {
                    juce::Graphics::ScopedSaveState clip (g);
                    g.reduceClipRegion (sound.toNearestInt());
                    g.setOpacity (alpha);
                    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
                    g.drawImage (*img, juce::Rectangle<float> ((float) from, sound.getY(), (float) (to - from), sound.getHeight()));
                    g.setOpacity (1.0f);
                }
                else if (AudioSpectra::instance().busy())   // (still being made)
                {
                    g.setColour (showInk (2).withAlpha (alpha));
                    g.setFont (fonts::mono (11.0f));
                    g.drawText ("...", juce::Rectangle<float> ((float) from + 4.0f, sound.getY(), 40.0f, sound.getHeight()), juce::Justification::centredLeft);
                }
            }
            else if (auto ov = overviews.get (c.file); ov != nullptr && ! ghost)
            {
                g.setColour (showInk (1).withAlpha (0.8f * alpha));
                const float mid = sound.getCentreY(), half = sound.getHeight() * 0.5f - 0.5f;
                const float from = std::max (x0, (float) labelWidth), to = std::min (x1, (float) w);
                for (float px = std::floor (from); px < to; px += 1.0f)
                {
                    const double ta = xToTime (px - dx), tb = xToTime (px + 1.0f - dx);
                    const double fa = c.clip.offset + (ta - c.clip.position) * c.clip.rate, fb = c.clip.offset + (tb - c.clip.position) * c.clip.rate;
                    const float pk = ov->peakBetween (fa, fb, c.clip.loop);
                    if (pk <= 0.002f) continue;
                    const float hgt = std::max (1.0f, std::sqrt (pk) * half);   // (square root: quiet passages still show)
                    g.fillRect (px, mid - hgt, 1.0f, hgt * 2.0f);
                }
            }
            g.setColour (showInk (1).withAlpha ((ghost ? 1.0f : 0.6f) * alpha));
            g.drawRect (r, 1.0f);
            // its name in the strip along the top (it scrolls along while the clip's start is off to the left)
            g.setFont (fonts::mono (11.0f));
            const float lx = std::max (r.getX() + 1.0f, (float) labelWidth + 1.0f);
            const float tw = std::min (r.getRight() - lx - 2.0f, juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), c.label) + 6.0f);
            if (tw > 12.0f)
            {
                g.setColour (colours::cream.withAlpha (alpha));
                g.drawText (c.label, juce::Rectangle<float> (lx + 2.0f, r.getY(), tw, 12.0f).toNearestInt(), juce::Justification::centredLeft, true);
            }
            if (picked) { g.setColour (colours::hot); g.drawRect (r.expanded (1.0f), 2.0f); }
        };
        for (const auto& c : lane.clips)
        {
            const bool picked = ! clipSelection.empty() && isClipSelected (app::keyOf (lane.track, c.clip));
            drawClip (c, 0.0f, moving && picked ? 0.35f : 1.0f, picked && ! moving, false);
            if (moving && picked) drawClip (c, shift, 1.0f, false, true);
        }
    }
    // the pictures of what went out of view go
    std::erase_if (spectrumImages, [this] (const auto& i) { return spectrumUsed.count (i.first) == 0; });
}

void TimelineView::setAudioHeight (int h)
{
    h = juce::jlimit (minAudioHeight, maxAudioHeight, h);
    if (h == audioHeight) return;
    // the lanes scrolled out at the top stay as far out
    const int before = audioHeight;
    if (const int into = showScroll - showLaneCount() * midiLaneHeight; into > 0 && gesture != Gesture::AudioHeight) showScroll += into * (h - before) / before;
    audioHeight = h;
    clampScroll();
    repaint();
}

int TimelineView::audioEdgeAt (juce::Point<float> p) const
{
    if (! onShowLanes (p.y) || p.x >= (float) labelWidth) return -1;
    for (int k = 0; k < (int) audioLanes.size(); ++k)
        if (std::abs (p.y - (float) (audioTop() + (k + 1) * audioHeight)) <= 4.0f) return k;
    return -1;
}

void TimelineView::setSpectrogram (bool on)
{
    if (on == spectrogram) return;
    spectrogram = on;
    if (on && ! spectraHeard)
    {
        AudioSpectra::instance().addChangeListener (this);   // (they're made in the background)
        spectraHeard = true;
    }
    spectrumImages.clear();
    repaint();
}

namespace
{
    /** A spectrogram's colours: from the lane's dark over a dim red-brown and the amber to nearly white, every step
        lighter than the one before (so it reads without the colours too). */
    juce::PixelARGB spectrumInk (int level)
    {
        static const auto table = []
        {
            juce::ColourGradient ramp;
            ramp.addColour (0.0, juce::Colour (0x00000000));
            ramp.addColour (0.18, juce::Colour (0x803a1605));
            ramp.addColour (0.45, juce::Colour (0xff8a3a08));
            ramp.addColour (0.70, juce::Colour (0xffff9a10));
            ramp.addColour (0.88, juce::Colour (0xffffd777));
            ramp.addColour (1.0, juce::Colour (0xfffffaf0));
            std::array<juce::PixelARGB, 256> t;
            for (int i = 0; i < 256; ++i) t[(size_t) i] = ramp.getColourAtPosition (i / 255.0).getPixelARGB();
            return t;
        }();
        return table[(size_t) juce::jlimit (0, 255, level)];
    }
}

const juce::Image* TimelineView::spectrumImage (const juce::File& file, double fileFrom, double filePerPixel, int width, bool looped)
{
    if (width <= 0) return nullptr;
    const auto key = file.getFullPathName() + "|" + juce::String (fileFrom, 4) + "|" + juce::String (filePerPixel, 7) + "|" + juce::String (width) + (looped ? "|loop" : "");
    spectrumUsed.insert (key);
    if (auto it = spectrumImages.find (key); it != spectrumImages.end()) return &it->second;
    const auto spectrum = AudioSpectra::instance().get (file);
    if (spectrum == nullptr) return nullptr;
    juce::Image img (juce::Image::ARGB, width, AudioSpectrum::bands, true, juce::SoftwareImageType());
    {
        juce::Image::BitmapData px (img, juce::Image::BitmapData::writeOnly);
        for (int x = 0; x < width; ++x)
        {
            const double a = fileFrom + x * filePerPixel, b = a + filePerPixel;
            for (int band = 0; band < AudioSpectrum::bands; ++band)
                *reinterpret_cast<juce::PixelARGB*> (px.getPixelPointer (x, AudioSpectrum::bands - 1 - band)) = spectrumInk (spectrum->loudestBetween (a, b, band, looped));
        }
    }
    return &(spectrumImages[key] = img);
}

juce::String TimelineView::audioTooltip (juce::Point<float> p) const
{
    int lane = -1;
    const int ci = clipAt (p, lane);
    if (lane < 0) return {};
    const auto& l = audioLanes[(size_t) lane];
    if (p.x < labelWidth) return l.name + " (" + l.role + "). Drag a clip to move it on the grid (Alt: freely), right-click it for its menu.\nTaller or shorter: Alt + scroll, or drag a lane's bottom edge here.";
    if (ci < 0) return l.name + ": no clip here.";
    const auto& c = l.clips[(size_t) ci];
    juce::String t = c.label + "  (" + c.file.getFileName() + ")\nFrom bar " + barBeatText (data.grid, c.clip.position) + ", " + app::timeText (c.clip.length) + " long";
    if (c.clip.offset > 0.0005) t << ", " << juce::String (c.clip.offset, 2) << " s into the file";
    if (auto ov = AudioOverviews::instance().get (c.file); ov != nullptr && ov->firstSound >= 0.0)
        if (const double quiet = app::clipSilence (c.clip, ov->firstSound); quiet > 0.05)
            t << "\nIts sound starts " << juce::String (quiet, 1) << " s after the clip does: right-click > Start at its first sound.";
    return t + "\nDrag to move it (Alt: freely), Shift-click to pick more, right-click for its menu.";
}

void TimelineView::showClipMenu (int laneIndex, int clipIndex)
{
    if (! juce::isPositiveAndBelow (laneIndex, (int) audioLanes.size()) || ! juce::isPositiveAndBelow (clipIndex, (int) audioLanes[(size_t) laneIndex].clips.size())) return;
    auto* host = lights.getReaper().appHost();
    if (host == nullptr) return;
    const auto& lane = audioLanes[(size_t) laneIndex];
    const auto key = app::keyOf (lane.track, lane.clips[(size_t) clipIndex].clip);
    if (! isClipSelected (key)) { clipSelection = { key }; midiSelection.clear(); countSelection.clear(); saySelection.clear(); }
    repaint();
    const auto& set = host->document().get();
    const int song = app::songOfClips (set, clipSelection);
    const int theSong = app::songOfClips (set, { key });
    const int picked = (int) clipSelection.size();
    juce::PopupMenu m;
    if (picked == 1) m.addItem (1, "Start at its first sound");
    else
    {
        if (song >= 0) m.addItem (1, "Start these " + juce::String (picked) + " at their first sound, by the same amount (they stay together)");
        m.addItem (2, "Start each of the " + juce::String (picked) + " at its own first sound");
    }
    m.addSeparator();
    const auto all = app::songClips (set, theSong);
    if (theSong >= 0) m.addItem (3, "Pick all of this song's audio (" + juce::String ((int) all.size()) + (all.size() == 1 ? " clip)" : " clips)"));
    juce::Component::SafePointer<TimelineView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, theSong] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1) safe->startClipsAtFirstSound (true);
        else if (r == 2) safe->startClipsAtFirstSound (false);
        else if (r == 3) safe->pickSongAudio (theSong);
    });
}

void TimelineView::pickSongAudio (int song)
{
    auto* host = lights.getReaper().appHost();
    if (host == nullptr) return;
    const auto& set = host->document().get();
    clipSelection = app::songClips (set, song);
    midiSelection.clear();
    countSelection.clear();
    saySelection.clear();
    repaint();
    const auto songs = app::songsOf (set);
    if (onMessage && juce::isPositiveAndBelow (song, (int) songs.size()))
        onMessage (juce::String ((int) clipSelection.size()) + " clips of " + songs[(size_t) song].name + " picked: drag one to move them all (the arrow keys: a grid step, "
                   "with Alt 10 ms).");
}

void TimelineView::startClipsAtFirstSound (bool together)
{
    if (clipSelection.empty()) return;
    // where each clip's sound starts, reading its file from the clip's start on (as far as the sound)
    std::vector<double> first;
    for (const auto& k : clipSelection)
    {
        double f = -1.0;
        for (const auto& lane : audioLanes)
            if (lane.track == k.track)
                for (const auto& c : lane.clips)
                    if (app::keyOf (lane.track, c.clip) == k) f = firstSoundAt (c.file, c.clip.offset);
        first.push_back (f);
    }
    const auto keys = clipSelection;
    double cut = 0.0;
    const auto problem = editMidi ("Start at the first sound", [&] (ShowSet& s) { return app::startAtFirstSound (s, keys, first, together, &cut); });
    if (onMessage)
        onMessage (problem.isNotEmpty() ? problem
                   : keys.size() == 1 ? juce::String (cut, 1) + " s of silence left out: the music starts where the clip starts, right after the count-in. Z puts it back."
                   : together ? juce::String (cut, 1) + " s of silence left out of all " + juce::String ((int) keys.size()) + " (the same for each: they stay together). Z puts it back."
                              : "Each starts at its own first sound (up to " + juce::String (cut, 1) + " s left out). Z puts it back.");
}

} // namespace sl::ui
