#include "MixerPage.h"

namespace sl::app
{

using namespace sl::ui;

namespace
{
// what the tab was on, across a theme change (the window is made again) and while Hedron runs
int keptMix = 0, keptPage = 0;

juce::String placeLine (AppSession& s) { return s.placeChosen() ? s.layout().name : juce::String ("no place picked yet"); }
}

//==============================================================================
/** A desk's fader: the float the desk has (0..1), drawn and moved linearly like the desk's own. Dragged (Shift: ten
    times finer), the wheel 1 dB a notch, a double-click 0 dB. */
class MixerPage::Fader : public juce::Component, public juce::SettableTooltipClient
{
public:
    Fader() { setWantsKeyboardFocus (false); setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }

    std::function<void (float)> onChange;
    int steps = deskLaw::sendSteps;

    void setValue (float v)
    {
        if (dragging || juce::exactlyEqual (v, value)) return;
        value = v;
        repaint();
    }
    float getValue() const { return value; }
    void setMuted (bool m) { if (m != muted) { muted = m; repaint(); } }

    juce::Rectangle<float> track() const { return getLocalBounds().toFloat().reduced (0.0f, 10.0f); }
    float yOf (float v) const { const auto t = track(); return t.getBottom() - v * t.getHeight(); }

    void paint (juce::Graphics& g) override
    {
        const auto t = track();
        const float cx = t.getCentreX();
        // the scale: +10, 0 (brighter), -10 ... -60 dB
        for (float db : { 10.0f, 0.0f, -10.0f, -20.0f, -30.0f, -40.0f, -60.0f })
        {
            const float y = yOf (deskLaw::fromDb (db));
            g.setColour ((db == 0.0f ? colours::text : colours::outline).withAlpha (db == 0.0f ? 0.8f : 0.7f));
            g.fillRect (juce::Rectangle<float> (t.getX() + 2.0f, y - 0.5f, db == 0.0f ? 9.0f : 6.0f, 1.0f));
        }
        const auto slot = juce::Rectangle<float> (cx - 3.0f, t.getY(), 6.0f, t.getHeight());
        g.setColour (isGlass() ? juce::Colours::white.withAlpha (0.10f) : colours::panelHi);
        g.fillRoundedRectangle (slot, 2.0f);
        const float y = yOf (value);
        g.setColour (muted ? colours::dim.withAlpha (0.45f) : colours::accent);
        g.fillRoundedRectangle (slot.withTop (y), 2.0f);
        // the cap
        auto cap = juce::Rectangle<float> (cx - juce::jmin (22.0f, t.getWidth() * 0.36f), y - 7.0f, juce::jmin (44.0f, t.getWidth() * 0.72f), 14.0f);
        g.setColour (muted ? colours::dim : colours::bright);
        g.fillRoundedRectangle (cap, isGlass() ? 4.0f : 1.0f);
        g.setColour (colours::ink.withAlpha (0.85f));
        g.fillRect (cap.withSizeKeepingCentre (cap.getWidth() - 6.0f, 2.0f));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = true;
        startValue = value;
        startY = e.position.y;
        fine = e.mods.isShiftDown();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mods.isShiftDown() != fine)   // Shift pressed or let go mid-drag: on from here, no jump
        {
            fine = e.mods.isShiftDown();
            startValue = value;
            startY = e.position.y;
        }
        const float travel = juce::jmax (40.0f, track().getHeight());
        const float v = deskLaw::quantize (startValue + (startY - e.position.y) / travel * (fine ? 0.1f : 1.0f), steps);
        if (! juce::exactlyEqual (v, value)) { value = v; repaint(); if (onChange) onChange (value); }
    }

    void mouseUp (const juce::MouseEvent&) override { dragging = false; }

    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        dragging = false;
        value = deskLaw::quantize (deskLaw::zeroDb, steps);
        repaint();
        if (onChange) onChange (value);
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY;
        if (w.isReversed) d = -d;
        wheel += d;
        const int notches = (int) (wheel / 0.1f);   // a wheel notch is about 0.1; a trackpad adds up smaller ones
        if (notches == 0) return;
        wheel -= (float) notches * 0.1f;
        float v = value;
        for (int i = 0; i < std::abs (notches); ++i) v = deskLaw::step (v, notches > 0 ? 1 : -1, steps);
        if (! juce::exactlyEqual (v, value)) { value = v; repaint(); if (onChange) onChange (value); }
    }

private:
    float value = 0.0f, startValue = 0.0f, startY = 0.0f, wheel = 0.0f;
    bool dragging = false, fine = false, muted = false;
};

//==============================================================================
/** One channel (or the mix's own volume): its colour, its name, the fader, the dB, mute, - and +. */
class MixerPage::Strip : public juce::Component
{
public:
    explicit Strip (bool mixVolume) : own (mixVolume)
    {
        addAndMakeVisible (fader);
        for (auto* b : { &mute, &minus, &plus })
        {
            b->setWantsKeyboardFocus (false);
            b->setMouseClickGrabsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }
        mute.setColour (juce::TextButton::buttonOnColourId, colours::bad);
        mute.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        minus.setTooltip ("1 dB down");
        plus.setTooltip ("1 dB up");
        fader.setTooltip ("Drag (Shift: finer), scroll for 1 dB steps, double-click for 0 dB.");
        fader.onChange = [this] (float v) { if (onLevel) onLevel (v); };
        minus.onClick = [this] { if (onStep) onStep (-1); };
        plus.onClick = [this] { if (onStep) onStep (+1); };
        mute.onClick = [this] { if (onMute) onMute(); };
    }

    std::function<void (float)> onLevel;
    std::function<void (int)> onStep;
    std::function<void()> onMute;

    void set (const juce::String& n, juce::Colour c, float level, bool muted, int steps, const juce::String& titlePrefix)
    {
        if (n != name || c != band) { name = n; band = c; repaint(); }
        fader.steps = steps;
        fader.setValue (level);
        fader.setMuted (muted);
        const auto text = deskLaw::dbText (fader.getValue());
        if (text != db) { db = text; repaint(); }
        if (mute.getToggleState() != muted || mute.getButtonText() != (muted ? "MUTED" : "mute"))
        {
            mute.setToggleState (muted, juce::dontSendNotification);
            mute.setButtonText (muted ? "MUTED" : "mute");
        }
        if (titlePrefix != titled)
        {
            titled = titlePrefix;
            fader.setTitle (titlePrefix + " fader");
            mute.setTitle (titlePrefix + " mute");
            minus.setTitle (titlePrefix + " -");
            plus.setTitle (titlePrefix + " +");
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        if (isGlass())
            drawGlass (g, r, 10.0f, { juce::Colours::white, own ? 0.09f : 0.05f, 0.0f, false });
        else
        {
            g.setColour (colours::panel);
            g.fillRect (r);
            if (own) drawGlowRect (g, r, colours::text);
            else { g.setColour (colours::outline); g.drawRect (r, 1.0f); }
        }
        auto inner = r.reduced (4.0f, 4.0f);
        g.setColour (band);
        g.fillRect (inner.removeFromTop (5.0f));
        g.setFont (fonts::mono (juce::jlimit (12.0f, 17.0f, inner.getWidth() / 4.2f)));
        g.setColour (colours::bright);
        g.drawFittedText (name, nameArea, juce::Justification::centred, 1, 0.6f);
        g.setColour (mute.getToggleState() ? colours::dim : colours::text);
        g.setFont (fonts::mono (15.0f));
        g.drawText (db, dbArea, juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (5, 5);
        r.removeFromTop (6);
        nameArea = r.removeFromTop (24);
        auto row = r.removeFromBottom (24);
        const int half = (row.getWidth() - 4) / 2;
        minus.setBounds (row.removeFromLeft (half));
        plus.setBounds (row.removeFromRight (half));
        r.removeFromBottom (5);
        mute.setBounds (r.removeFromBottom (24).reduced (2, 0));
        r.removeFromBottom (4);
        dbArea = r.removeFromBottom (22);
        fader.setBounds (r);
    }

    Fader fader;
    juce::TextButton mute { "mute" }, minus { "-" }, plus { "+" };

private:
    bool own;
    juce::String name, db, titled;
    juce::Colour band;
    juce::Rectangle<int> nameArea, dbArea;
};

//==============================================================================
MixerPage::MixerPage (AppSession& s) : session (s), link (s.mixer), mix (keptMix), page (keptPage)
{
    setTitle ("Mixer tab");
    styleSectionLabel (caption, "Mixer");
    caption.setMinimumHorizontalScale (0.8f);
    addAndMakeVisible (caption);
    picker.setTitle ("Mixer");
    picker.setTooltip ("The mixer of the place in use (each place remembers its own). Find mixers looks on the network.");
    picker.setTextWhenNothingSelected ("(no mixer)");
    picker.onChange = [this]
    {
        const int id = picker.getSelectedId();
        if (id == 2) link.find();
        else if (id == 3) session.setPlaceMixer ({});
        else if (id > 100 && id - 100 < (int) pickerDesks.size()) pick (pickerDesks[(size_t) (id - 100)]);
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MixerPage> (this)] { if (safe != nullptr) safe->rebuildPicker(); });
    };
    addAndMakeVisible (picker);
    status.setFont (fonts::mono (14.0f));
    status.setTitle ("Mixer state");
    status.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (status);
    place.setFont (fonts::mono (13.0f));
    place.setColour (juce::Label::textColourId, colours::dim);
    place.setTitle ("Mixer place");
    place.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (place);
    hint.setText ("moves here move the desk, and the other way round", juce::dontSendNotification);
    hint.setFont (fonts::mono (13.0f));
    hint.setColour (juce::Label::textColourId, colours::dim);
    hint.setJustificationType (juce::Justification::centredRight);
    hint.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (hint);
    settingsButton.setTooltip ("This place's mixer, and which of its buses are in-ear mixes.");
    settingsButton.onClick = [this] { openSettings(); };
    addAndMakeVisible (settingsButton);
    styleSectionLabel (mixCaption, "Mix");
    addAndMakeVisible (mixCaption);

    for (int i = 0; i < 16; ++i)
    {
        auto* st = strips.add (new Strip (false));
        st->onLevel = [this, i] (float v) { if (const int sIdx = stripAt (i); sIdx >= 0) link.setLevel (mix, sIdx, v); };
        st->onStep = [this, i] (int d)
        {
            if (const int sIdx = stripAt (i); sIdx >= 0)
                link.setLevel (mix, sIdx, deskLaw::step (link.level (mix, sIdx), d, MixerLink::stepsOf (mix)));
        };
        st->onMute = [this, i] { if (const int sIdx = stripAt (i); sIdx >= 0) link.setMuted (mix, sIdx, ! link.muted (mix, sIdx)); };
        addChildComponent (st);
    }
    volume = std::make_unique<Strip> (true);
    volume->onLevel = [this] (float v) { link.setMixVolume (mix, v); };
    volume->onStep = [this] (int d) { link.setMixVolume (mix, deskLaw::step (link.mixVolume (mix), d, deskLaw::faderSteps)); };
    volume->onMute = [this] { link.setMixMuted (mix, ! link.mixMuted (mix)); };
    addChildComponent (*volume);

    // without a mixer that answers
    noticeTitle.setFont (fonts::display (30.0f));
    noticeTitle.setColour (juce::Label::textColourId, colours::text);
    noticeTitle.setTitle ("Mixer notice");
    noticeTitle.setMinimumHorizontalScale (0.7f);
    styleBody (noticeText, "Hedron talks to a Behringer X32 or an X18 / XR18 over the network, like Mixing Station: the in-ear mixes and "
                           "the main mix. Put this computer on the mixer's network (a cable to the X32's Ethernet port, or the XR18's "
                           "Wi-Fi), then Find mixers. Each place remembers its mixer. Changes go to the desk at once; nothing of it is "
                           "saved in the set.");
    styleSectionLabel (typeCaption, "Or type its address");
    findState.setFont (fonts::mono (14.0f));
    findState.setColour (juce::Label::textColourId, colours::dim);
    findState.setTitle ("Find state");
    findButton.onClick = [this] { link.find(); refresh(); };
    findButton.setTooltip ("Asks the network which X32 and X-Air mixers are there.");
    addressBox.setTitle ("Mixer address");
    addressBox.setTextToShowWhenEmpty ("192.168.1.20", colours::dim);
    addressBox.setFont (fonts::mono (16.0f));
    addressBox.onReturnKey = [this] { connectButton.triggerClick(); };
    connectButton.setTooltip ("Asks that address (an X32 on 10023, an X-Air on 10024) and takes the mixer that answers.");
    connectButton.onClick = [this]
    {
        const auto text = addressBox.getText().trim();
        if (text.isEmpty()) return;
        if (! MixerLink::isAddress (text))
        {
            findState.setText ("That isn't an address: four numbers, like 192.168.1.20.", juce::dontSendNotification);
            badAddressAt = juce::Time::getMillisecondCounterHiRes();
            return;
        }
        link.ask (text);
        pendingAddress = text;   // (the answer picks it: timerCallback)
        refresh();
    };
    for (juce::Component* c : { (juce::Component*) &noticeTitle, (juce::Component*) &noticeText, (juce::Component*) &typeCaption, (juce::Component*) &findState,
                                (juce::Component*) &findButton, (juce::Component*) &addressBox, (juce::Component*) &connectButton })
        addChildComponent (c);

    link.addChangeListener (this);
    session.addChangeListener (this);
    startTimerHz (4);
    refresh();
}

MixerPage::~MixerPage()
{
    link.removeChangeListener (this);
    session.removeChangeListener (this);
}

void MixerPage::changeListenerCallback (juce::ChangeBroadcaster*) { refresh(); }

void MixerPage::timerCallback()
{
    // an address typed and Connect pressed: the desk that answers from there is this place's mixer
    if (pendingAddress.isNotEmpty())
    {
        const auto ip = pendingAddress.upToFirstOccurrenceOf (":", false, false).trim();
        const int port = pendingAddress.contains (":") ? pendingAddress.fromFirstOccurrenceOf (":", false, false).getIntValue() : 0;
        for (const auto& d : link.found())
            if (d.ip == ip && (port == 0 || d.port == port || (d.port == 0 && port == deskPort (deskKindOf (d.model)))))
            {
                pendingAddress.clear();
                pick (d);
                break;
            }
        if (pendingAddress.isNotEmpty() && ! link.finding()) pendingAddress.clear();
    }
    refresh();
}

void MixerPage::pick (const PlaceMixer& d)
{
    auto m = d;
    const auto was = session.placeMixer();
    if (was.ip == d.ip && was.port == d.port) m.notInEars = was.notInEars;   // (the same desk: its in-ear choice stays)
    session.setPlaceMixer (m);
}

int MixerPage::pagesNow() const { return link.kind() == DeskKind::X32 ? 3 : 2; }

int MixerPage::stripAt (int slot) const
{
    const int s = page * 16 + slot;
    return s < link.numStrips() ? s : -1;
}

void MixerPage::showMix (int m)
{
    mix = keptMix = m;
    for (size_t i = 0; i < mixesShown.size(); ++i) mixButtons[(int) i]->setToggleState (mixesShown[i] == mix, juce::dontSendNotification);
    refresh();
}

void MixerPage::showPage (int p)
{
    page = keptPage = juce::jlimit (0, pagesNow() - 1, p);
    for (int i = 0; i < pageButtons.size(); ++i) pageButtons[i]->setToggleState (i == page, juce::dontSendNotification);
    refresh();
}

void MixerPage::openSettings()
{
    settingsSheet = makeMixerSettingsSheet (session);
    settingsSheet->onClose = [this]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MixerPage> (this)] { if (safe != nullptr) { safe->settingsSheet = nullptr; safe->refresh(); } });
    };
    addAndMakeVisible (*settingsSheet);
    settingsSheet->setBounds (getLocalBounds());
    settingsSheet->grabKeyboardFocus();
}

void MixerPage::rebuildPicker()
{
    picker.clear (juce::dontSendNotification);
    pickerDesks.clear();
    const auto m = session.placeMixer();
    int selected = 0;
    pickerDesks.push_back (m);   // (100: the place's own)
    if (m.isSet())
    {
        picker.addItem (m.name + "  (" + MixerLink::addressOf (m) + ")", 100);
        selected = 100;
    }
    for (const auto& d : link.found())
    {
        if (d.ip == m.ip && d.port == m.port) continue;
        picker.addItem (d.name + "  (" + MixerLink::addressOf (d) + ")", 100 + (int) pickerDesks.size());
        pickerDesks.push_back (d);
    }
    picker.addSeparator();
    picker.addItem ("Find mixers", 2);
    if (m.isSet()) picker.addItem ("No mixer here", 3);
    picker.setSelectedId (selected, juce::dontSendNotification);
}

void MixerPage::rebuildFound()
{
    // the desks that answered Find, as buttons (at most six)
    std::vector<PlaceMixer> now (link.found().begin(), link.found().end());
    if (now.size() > 6) now.erase (now.begin(), now.end() - 6);
    bool same = now.size() == foundShown.size();
    for (size_t i = 0; same && i < now.size(); ++i) same = now[i] == foundShown[i];
    if (same) return;
    foundShown = now;
    foundButtons.clear();
    for (const auto& d : foundShown)
    {
        auto* b = foundButtons.add (new juce::TextButton ("Use " + d.name + "  (" + d.model + ", " + MixerLink::addressOf (d) + ")"));
        b->setTitle ("Use " + d.name);
        b->onClick = [this, d] { pick (d); };
        addChildComponent (b);
    }
    rebuildPicker();
    resized();
    repaint();   // (the notice's panel grows with them)
}

void MixerPage::rebuildMixes()
{
    std::vector<int> mixes { 0 };
    for (int b : session.inEarMixes()) if (b <= link.numBuses()) mixes.push_back (b);
    juce::StringArray names;
    for (int m : mixes) names.add (link.mixName (m));
    if (std::find (mixes.begin(), mixes.end(), mix) == mixes.end()) mix = keptMix = 0;
    if (mixes != mixesShown || names != mixNamesShown)
    {
        mixesShown = mixes;
        mixNamesShown = names;
        mixButtons.clear();
        for (size_t i = 0; i < mixes.size(); ++i)
        {
            auto* b = mixButtons.add (new juce::TextButton (names[(int) i]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (0x31c5);
            b->setWantsKeyboardFocus (false);
            b->setTooltip (mixes[i] == 0 ? juce::String ("The main mix: the channels' faders and the main volume.")
                                         : "The in-ear mix on bus " + juce::String (mixes[i]) + ": the channels' sends to it, and its own volume.");
            const int m = mixes[i];
            b->onClick = [this, m] { if (mix != m) showMix (m); };
            addChildComponent (b);
        }
        resized();
    }
    for (size_t i = 0; i < mixesShown.size(); ++i) mixButtons[(int) i]->setToggleState (mixesShown[i] == mix, juce::dontSendNotification);
    const int pages = pagesNow();
    if (pages != pagesShown)
    {
        pagesShown = pages;
        pageButtons.clear();
        const juce::StringArray names2 = pages == 3 ? juce::StringArray { "Ch 1-16", "17-32", "Aux / FX" } : juce::StringArray { "Ch 1-16", "Aux / FX" };
        for (int i = 0; i < names2.size(); ++i)
        {
            auto* b = pageButtons.add (new juce::TextButton (names2[i]));
            b->setClickingTogglesState (true);
            b->setRadioGroupId (0x31c6);
            b->setWantsKeyboardFocus (false);
            b->setTooltip (i == pages - 1 ? juce::String (link.kind() == DeskKind::X32 ? "The aux inputs 1-8 and the FX returns 1-8."
                                                                                       : "The aux return (USB / line) and the FX returns 1-4.")
                                          : "Channels " + names2[i].fromLastOccurrenceOf (" ", false, false) + ".");
            b->onClick = [this, i] { showPage (i); };
            addChildComponent (b);
        }
        page = keptPage = juce::jlimit (0, pages - 1, page);
        resized();
    }
    for (int i = 0; i < pageButtons.size(); ++i) pageButtons[i]->setToggleState (i == page, juce::dontSendNotification);
}

void MixerPage::refresh()
{
    const auto st = link.state();
    const auto m = session.placeMixer();
    const bool up = st == MixerLink::State::Connected;
    const auto address = m.isSet() ? MixerLink::addressOf (m) : juce::String();
    status.setText (st == MixerLink::State::Connected ? "connected  " + address
                    : st == MixerLink::State::Looking ? "looking for it  " + address
                    : st == MixerLink::State::Lost ? "not answering  " + address : juce::String ("no mixer here"), juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, st == MixerLink::State::Lost ? colours::bad : up ? colours::text : colours::dim);
    place.setText ("place: " + placeLine (session), juce::dontSendNotification);
    {
        juce::String want = m.isSet() ? m.name + "  (" + address + ")" : juce::String();
        if (picker.getNumItems() == 0 || picker.getText() != want) rebuildPicker();
    }
    rebuildFound();
    rebuildMixes();

    // the notice when no mixer answers
    const bool wasUp = noticeUp;
    noticeUp = ! up;
    if (noticeUp)
    {
        noticeTitle.setText (! m.isSet() ? juce::String ("No mixer for this place yet")
                             : st == MixerLink::State::Lost ? m.name + " isn't answering"
                                                             : "Looking for " + m.name + "...", juce::dontSendNotification);
        juce::String found;
        if (juce::Time::getMillisecondCounterHiRes() - badAddressAt < 4000.0) found = findState.getText();   // (what was wrong with the address, for a moment)
        else if (link.finding()) found = "Looking on the network...";
        else if (! link.found().empty()) found = "Found " + juce::String ((int) link.found().size()) + (link.found().size() == 1 ? " mixer:" : " mixers:");
        else if (m.isSet()) found = "Is this computer on its network? Hedron connects when it answers.";
        else found = "Nothing found yet.";
        findState.setText (found, juce::dontSendNotification);
    }
    for (juce::Component* c : { (juce::Component*) &noticeTitle, (juce::Component*) &noticeText, (juce::Component*) &typeCaption, (juce::Component*) &findState,
                                (juce::Component*) &findButton, (juce::Component*) &addressBox, (juce::Component*) &connectButton })
        c->setVisible (noticeUp);
    for (auto* b : foundButtons) b->setVisible (noticeUp);
    settingsButton.setEnabled (m.isSet());
    // (the mixes and the pages only mean something while the mixer answers)
    mixCaption.setVisible (up);
    for (auto* b : mixButtons) b->setVisible (up);
    for (auto* b : pageButtons) b->setVisible (up);

    // the faders
    const int steps = MixerLink::stepsOf (mix);
    for (int i = 0; i < strips.size(); ++i)
    {
        const int s = stripAt (i);
        strips[i]->setVisible (up && s >= 0);
        if (! up || s < 0) continue;
        const int colour = link.stripColour (s);
        const auto name = link.stripName (s);
        strips[i]->set (name, colour > 0 ? deskColour (colour) : colours::outline, link.level (mix, s), link.muted (mix, s), steps, name);
    }
    volume->setVisible (up);
    if (up)
    {
        const auto owner = mix == 0 ? juce::String() : busOwner (link.busName (mix));
        volume->set (mix == 0 ? juce::String ("MAIN") : owner.isNotEmpty() ? owner : link.busName (mix), colours::accent, link.mixVolume (mix), link.mixMuted (mix),
                     deskLaw::faderSteps, "Mix volume");
    }
    if (noticeUp != wasUp) resized();
    // (the page itself shows the dot, the notice's panel and the caption: repainted when they change, not at every change
    // of the session or the desk; the strips repaint themselves)
    const auto shown = juce::String ((int) st) + "|" + juce::String (mix) + "|" + link.busName (juce::jmax (1, mix)) + "|" + juce::String ((int) noticeUp);
    if (shown != pageShown) { pageShown = shown; repaint(); }
}

void MixerPage::paint (juce::Graphics& g)
{
    if (isGlass())
        drawGlass (g, topArea.toFloat(), 14.0f, { juce::Colours::white, 0.05f, 0.0f, false });
    else
    {
        g.setColour (colours::panel);
        g.fillRect (topArea);
        g.setColour (colours::outline);
        g.drawRect (topArea, 1);
    }
    // the dot: green connected, a red square not answering, dim looking or none
    const auto st = link.state();
    const auto dot = dotArea.toFloat().withSizeKeepingCentre (12.0f, 12.0f);
    g.setColour (st == MixerLink::State::Connected ? colours::ok : st == MixerLink::State::Lost ? colours::bad : colours::dim.withAlpha (0.6f));
    if (st == MixerLink::State::Lost) g.fillRect (dot);
    else g.fillEllipse (dot);

    if (noticeUp)
    {
        paintPanel (g, noticeArea);
        return;
    }
    // what the faders are
    const auto busName = link.busName (juce::jmax (1, mix));
    const auto owner = busOwner (busName);
    juce::String head = mix == 0 ? juce::String ("Main mix") : "Sends to " + busName;
    if (! isGlass()) head = head.toUpperCase();
    const auto said = mix == 0 ? juce::String ("the PA") : owner.isNotEmpty() ? "what " + owner + " hears in the in-ears" : juce::String ("what goes into this mix");
    g.setFont (fonts::mono (14.0f));
    g.setColour (colours::text);
    g.drawText (head + ": " + said, captionArea, juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (fonts::mono (12.0f));
    g.drawText (isGlass() ? "Its volume" : "ITS VOLUME", volumeCaptionArea, juce::Justification::centred);
}

void MixerPage::resized()
{
    auto r = getLocalBounds().reduced (16, 8);
    topArea = r.removeFromTop (46);
    {
        auto row = topArea.reduced (12, 8);
        caption.setBounds (row.removeFromLeft (58));
        picker.setBounds (row.removeFromLeft (300));
        row.removeFromLeft (12);
        dotArea = row.removeFromLeft (16);
        row.removeFromLeft (6);
        status.setBounds (row.removeFromLeft (230));
        settingsButton.setBounds (row.removeFromRight (140));
        row.removeFromRight (12);
        place.setBounds (row.removeFromLeft (juce::jmin (230, row.getWidth() / 2)));
        hint.setBounds (row);
    }
    r.removeFromTop (8);
    auto mixRow = r.removeFromTop (36);
    mixCaption.setBounds (mixRow.removeFromLeft (44));
    {
        // the pages on the right, the mixes take the rest (narrower when there are many)
        auto pages = mixRow.removeFromRight (pageButtons.size() * 96);
        for (auto* b : pageButtons) b->setBounds (pages.removeFromLeft (96).reduced (3, 3));
        mixRow.removeFromRight (16);
        // each as wide as its name wants, all narrower together when they don't fit
        std::vector<int> wants;
        int total = 0;
        for (auto* b : mixButtons)
        {
            wants.push_back (juce::jlimit (70, 150, juce::roundToInt (juce::GlyphArrangement::getStringWidth (fonts::mono (16.0f), b->getButtonText())) + 30));
            total += wants.back();
        }
        const float fit = total > mixRow.getWidth() ? (float) mixRow.getWidth() / (float) total : 1.0f;
        for (int i = 0; i < mixButtons.size(); ++i) mixButtons[i]->setBounds (mixRow.removeFromLeft (juce::roundToInt ((float) wants[(size_t) i] * fit)).reduced (3, 2));
    }
    r.removeFromTop (6);
    auto captions = r.removeFromTop (22);
    const int gap = 14;
    const int stripW = (r.getWidth() - gap) / 17;
    volumeCaptionArea = captions.removeFromRight (stripW);
    captionArea = captions;
    r.removeFromTop (2);
    volume->setBounds (r.removeFromRight (stripW));
    r.removeFromRight (gap);
    for (auto* st : strips) st->setBounds (r.removeFromLeft (stripW));

    // the notice: in the middle of where the faders are
    noticeArea = {};
    if (noticeUp)
    {
        auto area = getLocalBounds().reduced (16, 8).withTrimmedTop (46 + 8 + 36 + 6 + 10);
        const int wantH = 22 + 40 + 6 + 84 + 8 + 34 + 10 + foundButtons.size() * 36 + 16 + 34 + 22;
        noticeArea = area.withSizeKeepingCentre (juce::jmin (860, area.getWidth()), juce::jmin (wantH, area.getHeight()));
        auto in = noticeArea.reduced (28, 22);
        noticeTitle.setBounds (in.removeFromTop (40));
        in.removeFromTop (6);
        noticeText.setBounds (in.removeFromTop (84));
        in.removeFromTop (8);
        auto findRow = in.removeFromTop (34);
        findButton.setBounds (findRow.removeFromLeft (170));
        findRow.removeFromLeft (14);
        findState.setBounds (findRow);
        in.removeFromTop (10);
        for (auto* b : foundButtons) { b->setBounds (in.removeFromTop (32).removeFromLeft (560)); in.removeFromTop (4); }
        in.removeFromTop (12);
        auto typeRow = in.removeFromTop (34);
        typeCaption.setBounds (typeRow.removeFromLeft (180));
        addressBox.setBounds (typeRow.removeFromLeft (240).reduced (0, 2));
        typeRow.removeFromLeft (10);
        connectButton.setBounds (typeRow.removeFromLeft (110));
    }
    if (settingsSheet != nullptr) settingsSheet->setBounds (getLocalBounds());
}

//==============================================================================
/** Mixer settings: the place's mixer, its buses that are in-ear mixes (ticked), and forgetting it. */
struct MixerSettingsSheet final : Sheet, private juce::ChangeListener
{
    explicit MixerSettingsSheet (AppSession& s) : Sheet ("Mixer settings", 760, 560), session (s)
    {
        styleBody (about, {});
        addAndMakeVisible (about);
        styleBody (busesText, "In-ear mixes: the buses that get a button on the Mixer tab and in Stage mode's MIXES. Untick the ones that "
                              "aren't in-ears (a wedge, an FX send).", true);
        addAndMakeVisible (busesText);
        forget.setTooltip ("This place has no mixer from now on (the mixer itself isn't changed).");
        forget.onClick = [this] { session.setPlaceMixer ({}); close(); };
        addAndMakeVisible (forget);
        session.mixer.addChangeListener (this);
        build();
    }

    ~MixerSettingsSheet() override { session.mixer.removeChangeListener (this); }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        // the desk's bus names come in: the ticks say them
        for (int i = 0; i < ticks.size(); ++i)
            if (ticks[i]->getButtonText() != session.mixer.busName (i + 1)) ticks[i]->setButtonText (session.mixer.busName (i + 1));
    }

    void build()
    {
        const auto m = session.placeMixer();
        const auto placeName = session.placeChosen() ? session.layout().name : juce::String ("this place");
        about.setText (m.isSet() ? "The mixer for " + placeName + ": " + m.name + " (" + m.model + ") at " + MixerLink::addressOf (m) + "."
                                 : "No mixer for " + placeName + ". Find one on the Mixer tab.", juce::dontSendNotification);
        ticks.clear();
        forget.setEnabled (m.isSet());
        if (! m.isSet()) return;
        for (int b = 1; b <= deskBuses (deskKindOf (m.model)); ++b)
        {
            auto* t = ticks.add (new juce::ToggleButton (session.mixer.busName (b)));
            t->setTitle ("In-ear bus " + juce::String (b));
            t->setToggleState (std::find (m.notInEars.begin(), m.notInEars.end(), b) == m.notInEars.end(), juce::dontSendNotification);
            t->onClick = [this, b, t]
            {
                auto now = session.placeMixer();
                auto& off = now.notInEars;
                off.erase (std::remove (off.begin(), off.end(), b), off.end());
                if (! t->getToggleState()) off.push_back (b);
                std::sort (off.begin(), off.end());
                session.setPlaceMixer (now);
            };
            addAndMakeVisible (t);
        }
    }

    void layout (juce::Rectangle<int> r) override
    {
        about.setBounds (r.removeFromTop (48));
        r.removeFromTop (6);
        busesText.setBounds (r.removeFromTop (48));
        r.removeFromTop (8);
        forget.setBounds (r.removeFromBottom (32).removeFromLeft (200));
        r.removeFromBottom (10);
        const int rows = juce::jmax (1, (ticks.size() + 1) / 2);
        const int h = juce::jlimit (22, 30, r.getHeight() / rows);
        auto left = r.removeFromLeft (r.getWidth() / 2), right = r;
        for (int i = 0; i < ticks.size(); ++i)
            ticks[i]->setBounds ((i < rows ? left : right).removeFromTop (h));
    }

    AppSession& session;
    juce::Label about, busesText;
    juce::OwnedArray<juce::ToggleButton> ticks;
    juce::TextButton forget { "Forget this mixer" };
};

std::unique_ptr<Sheet> makeMixerSettingsSheet (AppSession& s) { return std::make_unique<MixerSettingsSheet> (s); }

} // namespace sl::app
