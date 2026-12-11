#include "AppStage.h"
#include "KeyText.h"

namespace sl::app
{

using namespace sl::ui;

namespace
{
/** The largest size up to `most` at which the text fits the width on one line (never under `least`). */
float fitSize (const juce::String& text, float most, float least, float width)
{
    float size = most;
    while (size > least && juce::GlyphArrangement::getStringWidth (fonts::display (size), text) > width) size -= 1.0f;
    return size;
}

// On a dark stage the big lit things are amber and orange in both themes: Glass's own near-white would be a lamp
// in the player's face.
const juce::Colour stageAmber { 0xffffb000 }, stageHot { 0xffff6a1a }, stageInk { 0xff0a0704 };

bool mentionsHelix (const juce::String& s) { return s.containsIgnoreCase ("helix") || s.containsIgnoreCase ("hx "); }

/** A place's brightness limit in words: "Rehearsal 35 %", "Club 70 %", "full" (another one: "60 %"). */
juce::String limitName (float l)
{
    if (l >= 0.999f) return "full";
    const int pc = juce::roundToInt (l * 100.0f);
    return pc == 35 ? "Rehearsal 35 %" : pc == 70 ? "Club 70 %" : juce::String (pc) + " %";
}
}

//==============================================================================
/** A button of the stage screen: its text sized to it, a line under it, and (needsHold) a press that only counts
    after it was held for a second, filling from left to right meanwhile. */
class AppStage::Button : public juce::Button, private juce::Timer
{
public:
    enum class Look { Plain, Primary, Hot, Danger, Pad };

    Button (const juce::String& text, Look l, const bool& lockedFlag, bool worksLocked = false)
        : juce::Button (text), look (l), locked (lockedFlag), evenLocked (worksLocked)
    {
        setButtonText (text);
        setWantsKeyboardFocus (false);   // the keys stay Stage mode's
        setTriggeredOnMouseDown (false);
    }

    std::function<void()> onPress;           // a click, or the end of the hold
    std::function<void()> onDown, onUp;      // a sample pad: pressed and let go
    float scale = 1.0f;
    float shownScale = 0.0f;                 // the scale it was last drawn for (set() repaints when it changes)

    void set (const juce::String& text, const juce::String& subText, Look l, bool on, bool hold, bool isLit = false)
    {
        // (a new scale counts too: Stage mode sets it after a resize, and the button must be drawn again at it)
        if (text == getButtonText() && subText == sub && l == look && on == isEnabled() && hold == needsHold && isLit == lit
            && juce::exactlyEqual (scale, shownScale)) return;
        shownScale = scale;
        setButtonText (text);
        sub = subText;
        look = l;
        setEnabled (on);
        if (! hold && needsHold) { heldSince = 0.0; stopTimer(); }
        needsHold = hold;
        lit = isLit;
        repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.5f);
        if (! isEnabled())
        {
            paintDisabled (g, r);
            return;
        }
        const bool blocked = locked && ! evenLocked;
        const float alpha = blocked ? 0.55f : 1.0f;
        juce::Colour fill = colours::panelHi, line = colours::outline, ink = colours::text;
        switch (look)
        {
            case Look::Plain:   break;
            case Look::Primary: fill = stageAmber; line = stageAmber; ink = stageInk; break;
            case Look::Hot:     fill = stageHot; line = stageHot; ink = stageInk; break;
            case Look::Danger:  fill = colours::panel; line = colours::bad; ink = colours::bad; break;
            case Look::Pad:     line = colours::accent; ink = colours::bright; break;
        }
        if (lit) { fill = look == Look::Danger ? colours::bad : stageAmber; ink = look == Look::Danger ? juce::Colours::white : stageInk; }
        if (isEnabled() && ! blocked && (over || down) && ! needsHold) fill = fill.brighter (down ? 0.25f : 0.1f);
        fillPad (g, r, fill.withMultipliedAlpha (alpha));
        outlinePad (g, r, line.withMultipliedAlpha (alpha), look == Look::Danger ? 2.0f : 1.0f);

        // the hold: filling from the left
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (heldSince > 0.0)
        {
            const float done = (float) juce::jlimit (0.0, 1.0, (now - heldSince) / AppStage::holdMs);
            g.setColour ((ink == stageInk ? juce::Colours::white : ink).withAlpha (0.38f));
            g.fillRoundedRectangle (r.withWidth (r.getWidth() * done), cornerRadius());
        }

        auto text = r.reduced (8.0f * scale, 5.0f * scale);
        const bool missed = missedAt > 0.0 && now - missedAt < 1500.0;
        const auto under = missed ? juce::String ("hold it for a second") : sub;
        if (under.isNotEmpty())
        {
            auto line2 = text.removeFromBottom (juce::jmax (17.0f, juce::jmin (22.0f * scale, text.getHeight() * 0.3f)));
            g.setFont (fonts::mono (juce::jmax (15.0f, 15.0f * scale)));
            g.setColour (ink.withMultipliedAlpha (alpha * (missed ? 1.0f : 0.8f)));
            g.drawFittedText (under, line2.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        }
        const float size = fitSize (getButtonText(), juce::jlimit (18.0f, 76.0f * scale, text.getHeight() * 0.62f), 15.0f, text.getWidth());
        g.setFont (fonts::display (size));
        drawGlowText (g, getButtonText(), text, juce::Justification::centred, ink.withMultipliedAlpha (alpha), 1,
                      isEnabled() && ! blocked && ink != stageInk && size >= 24.0f, 1.2f);
    }

    /** Can't be pressed now (STOP while the set stands still, < PART without parts): no fill, a dashed frame, the
        name still readable (3.8:1), so a player looking for STOP finds STOP and sees it isn't needed. */
    void paintDisabled (juce::Graphics& g, juce::Rectangle<float> r)
    {
        drawDashedRect (g, r, colours::outline, 1.5f, 0.0f);
        auto text = r.reduced (8.0f * scale, 5.0f * scale);
        const auto ink = disabledInk();
        if (sub.isNotEmpty())
        {
            auto line2 = text.removeFromBottom (juce::jmax (17.0f, juce::jmin (22.0f * scale, text.getHeight() * 0.3f)));
            g.setFont (fonts::mono (juce::jmax (15.0f, 15.0f * scale)));
            g.setColour (ink);
            g.drawFittedText (sub, line2.toNearestInt(), juce::Justification::centred, 1, 0.7f);
        }
        const float size = fitSize (getButtonText(), juce::jlimit (18.0f, 76.0f * scale, text.getHeight() * 0.62f), 15.0f, text.getWidth());
        g.setFont (fonts::display (size));
        g.setColour (ink);
        g.drawFittedText (getButtonText(), text.toNearestInt(), juce::Justification::centred, 1, 0.85f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (locked && ! evenLocked) return;
        if (! isEnabled()) return;
        if (onDown) { pressed = true; onDown(); }
        if (needsHold)
        {
            heldSince = juce::Time::getMillisecondCounterHiRes();
            fired = false;
            missedAt = 0.0;
            startTimerHz (40);
        }
        juce::Button::mouseDown (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (pressed) { pressed = false; if (onUp) onUp(); }
        if (heldSince > 0.0)
        {
            heldSince = 0.0;
            if (! fired) { missedAt = juce::Time::getMillisecondCounterHiRes(); startTimer (1600); }   // (the hint goes away again)
            else stopTimer();
        }
        swallowClick = fired;
        fired = false;
        juce::Button::mouseUp (e);
        swallowClick = false;
        repaint();
    }

    void clicked() override
    {
        // a click: not on a button that wants a hold (the hold itself presses), not while the mouse is locked
        if ((locked && ! evenLocked) || needsHold || swallowClick || onDown) return;
        if (onPress) onPress();
    }

private:
    void timerCallback() override
    {
        if (heldSince > 0.0 && juce::Time::getMillisecondCounterHiRes() - heldSince >= AppStage::holdMs)
        {
            heldSince = 0.0;
            fired = true;
            stopTimer();
            if (onPress) onPress();
        }
        else if (heldSince <= 0.0)
        {
            stopTimer();
            missedAt = 0.0;
        }
        repaint();
    }

    juce::String sub;
    Look look;
    const bool& locked;
    bool evenLocked;
    bool needsHold = false, lit = false, fired = false, pressed = false, swallowClick = false;
    double heldSince = 0.0, missedAt = 0.0;
};

//==============================================================================
/** The songs of the set, to read and to tap. */
class AppStage::Songs : public juce::Component
{
public:
    explicit Songs (const bool& lockedFlag) : locked (lockedFlag) { setTitle ("Stage songs"); }

    struct Row { juce::String name; double length = 0.0; bool leftOut = false; };
    std::function<void (int)> onPick;
    float scale = 1.0f;
    float shownScale = 0.0f;   // the scale the rows were last drawn for

    void update (std::vector<Row> r, int nowCurrent, bool isPlaying, bool isLocked)
    {
        // (a new scale counts too: Stage mode sets it after a resize, so the rows' size and fonts change with no new
        // songs. Without this the list kept parts of the picture drawn at the old scale until a click redrew it.)
        const bool same = r.size() == rows.size() && nowCurrent == current && isPlaying == playing && isLocked == shownLocked
                          && juce::exactlyEqual (scale, shownScale)
                          && std::equal (r.begin(), r.end(), rows.begin(), [] (const Row& a, const Row& b) { return a.name == b.name && std::abs (a.length - b.length) < 0.5 && a.leftOut == b.leftOut; });
        if (same) return;
        shownScale = scale;
        rows = std::move (r);
        current = nowCurrent;
        playing = isPlaying;
        shownLocked = isLocked;
        repaint();
    }

    int headHeight() const { return juce::roundToInt (30.0f * scale); }
    int rowHeight() const
    {
        const int n = juce::jmax (1, (int) rows.size());
        return juce::jlimit (juce::roundToInt (40.0f * scale), juce::roundToInt (76.0f * scale), (getHeight() - headHeight() - 8) / n);
    }
    /** The first row drawn: the list moves so the song the set is in stays in sight. */
    int firstRow() const
    {
        const int fits = juce::jmax (1, (getHeight() - headHeight() - 8) / rowHeight());
        return juce::jlimit (0, juce::jmax (0, (int) rows.size() - fits), current - fits / 2);
    }
    int rowAt (juce::Point<int> p) const
    {
        if (p.y < headHeight()) return -1;
        const int row = firstRow() + (p.y - headHeight()) / rowHeight();
        return juce::isPositiveAndBelow (row, (int) rows.size()) ? row : -1;
    }

    void paint (juce::Graphics& g) override
    {
        paintPanel (g, getLocalBounds());
        auto area = getLocalBounds().reduced (juce::roundToInt (12.0f * scale), 4);
        g.setFont (fonts::mono (juce::jmax (15.0f, 15.0f * scale)));
        g.setColour (colours::dim);
        g.drawText (shownLocked ? "SONGS (the mouse is locked)" : playing ? "SONGS: tap a song to jump there (it plays on)" : "SONGS: tap a song to go there",
                    area.removeFromTop (headHeight()), juce::Justification::centredLeft);
        const int h = rowHeight(), first = firstRow();
        for (int i = first; i < (int) rows.size(); ++i)
        {
            auto row = juce::Rectangle<int> (area.getX(), headHeight() + (i - first) * h, area.getWidth(), h).reduced (0, 3);
            if (row.getBottom() > getHeight() - 4) break;
            // (a song that's left out tonight: greyed, never "the next one")
            const bool leftOut = rows[(size_t) i].leftOut;
            const bool cur = i == current, played = i < current && ! leftOut;
            int nextUp = -1;
            for (int k = current + 1; k < (int) rows.size() && nextUp < 0; ++k) if (! rows[(size_t) k].leftOut) nextUp = k;
            fillPad (g, row.toFloat(), cur ? stageAmber : colours::panelHi.withAlpha (leftOut ? 0.25f : 0.6f));
            const auto ink = cur ? stageInk : leftOut ? colours::dim.withAlpha (0.5f) : played ? colours::dim.withAlpha (0.7f) : colours::text;
            auto in = row.reduced (juce::roundToInt (14.0f * scale), 0);
            g.setFont (fonts::mono (juce::jmax (15.0f, 16.0f * scale)));
            g.setColour (cur ? stageInk : leftOut ? colours::dim.withAlpha (0.6f) : i == nextUp ? stageHot : colours::dim);
            g.drawText (leftOut ? juce::String ("not tonight") : played ? juce::String ("played") : clockText (rows[(size_t) i].length),
                        in.removeFromRight (juce::roundToInt ((leftOut ? 120.0f : 70.0f) * scale)), juce::Justification::centredRight);
            const float size = juce::jmin (36.0f * scale, (float) h * 0.6f);
            g.setFont (fonts::display (size));
            g.setColour (ink);
            g.drawText (juce::String (i + 1), in.removeFromLeft (juce::roundToInt (size * 1.5f)), juce::Justification::centredLeft);
            g.drawFittedText (rows[(size_t) i].name, in, juce::Justification::centredLeft, 1, 0.7f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (locked) return;
        if (const int row = rowAt (e.getPosition()); row >= 0 && onPick) onPick (row);
    }

private:
    const bool& locked;
    std::vector<Row> rows;
    int current = -1;
    bool playing = false, shownLocked = false;
};

//==============================================================================
/** MIXES: the in-ear mixes big, over the stage screen (the set keeps playing). One mix at a time (the in-ear buses,
    MAIN last), its volume on top, then a row per channel: the player's own first (named like the mix's owner), the
    click and the cues, the rest in the desk's order, as many as fit. A row: its colour, name, a level bar, the dB,
    - / + (1 dB) and M. Keys (Stage mode hands them on): Up / Down a row, Left / Right 1 dB, Tab the next mix. The
    mouse lock covers it like the rest. */
class AppStage::Mixes : public juce::Component, private juce::ChangeListener
{
public:
    Mixes (AppSession& s, const bool& lockedFlag) : session (s), link (s.mixer), locked (lockedFlag)
    {
        setTitle ("Stage mixes");
        setWantsKeyboardFocus (false);
        setInterceptsMouseClicks (true, true);
        const auto list = mixList();
        mix = std::find (list.begin(), list.end(), lastMix) != list.end() ? lastMix : list.front();
        auto make = [this] (std::unique_ptr<Button>& b, const juce::String& text, const juce::String& title)
        {
            b = std::make_unique<Button> (text, Button::Look::Plain, locked);
            b->setTitle (title);
            addAndMakeVisible (*b);
        };
        make (volMinus, "-", "Mix volume -");
        make (volPlus, "+", "Mix volume +");
        make (volMute, "MUTE", "Mix volume mute");
        volMinus->onPress = [this] { row = 0; nudge (-1); };
        volPlus->onPress = [this] { row = 0; nudge (+1); };
        volMute->onPress = [this] { row = 0; link.setMixMuted (mix, ! link.mixMuted (mix)); };
        link.addChangeListener (this);
        session.addChangeListener (this);
        update();
    }

    ~Mixes() override
    {
        link.removeChangeListener (this);
        session.removeChangeListener (this);
    }

    float scale = 1.0f;

    /** The in-ear mixes, then MAIN. */
    std::vector<int> mixList() const
    {
        std::vector<int> list;
        for (int b : session.inEarMixes()) if (b <= link.numBuses()) list.push_back (b);
        list.push_back (0);
        return list;
    }

    int shownMix() const { return mix; }
    /** "Gtr Rene +3.0" (the volume: "volume -4.0"), for the scripts. */
    juce::String rowText() const
    {
        if (row == 0) return "volume " + deskLaw::dbText (link.mixVolume (mix));
        if (row - 1 >= (int) order.size()) return {};
        const int strip = order[(size_t) (row - 1)];
        return link.stripName (strip) + " " + deskLaw::dbText (link.level (mix, strip));
    }

    /** Up / Down / Left / Right / Tab: true when taken. */
    bool key (const juce::KeyPress& k)
    {
        const int code = k.getKeyCode();
        const int rows = 1 + shownRows;
        if (code == juce::KeyPress::upKey)        row = (row + rows - 1) % rows;
        else if (code == juce::KeyPress::downKey) row = (row + 1) % rows;
        else if (code == juce::KeyPress::leftKey) nudge (-1);
        else if (code == juce::KeyPress::rightKey) nudge (+1);
        else if (code == juce::KeyPress::tabKey)  nextMix (k.getModifiers().isShiftDown() ? -1 : +1);
        else return false;
        repaint();
        return true;
    }

    void nextMix (int delta)
    {
        const auto list = mixList();
        auto at = std::find (list.begin(), list.end(), mix);
        const int i = at == list.end() ? 0 : (int) (at - list.begin());
        mix = lastMix = list[(size_t) ((i + delta + (int) list.size()) % (int) list.size())];
        row = juce::jmin (row, (int) order.size());
        update();
    }

    void showMix (int m) { mix = lastMix = m; update(); }

    /** The row picked: 1 dB up or down (the volume: the mix's own). */
    void nudge (int delta)
    {
        if (row == 0) { link.setMixVolume (mix, deskLaw::step (link.mixVolume (mix), delta, deskLaw::faderSteps)); return; }
        if (row - 1 >= (int) order.size()) return;
        const int strip = order[(size_t) (row - 1)];
        link.setLevel (mix, strip, deskLaw::step (link.level (mix, strip), delta, MixerLink::stepsOf (mix)));
    }

    void paint (juce::Graphics& g) override
    {
        const float s = scale;
        auto frame = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (colours::bg);
        g.fillRect (getLocalBounds());
        g.setColour (stageAmber);
        g.drawRect (frame, 2.0f);
        g.setFont (fonts::display (34.0f * s));
        g.setColour (colours::bright);
        g.drawText ("IN-EAR MIXES", titleArea, juce::Justification::centredLeft);
        g.setFont (fonts::mono (juce::jmax (14.0f, 15.0f * s)));
        g.setColour (colours::dim);
        g.drawText ("Esc or M closes it    the set keeps playing", titleArea, juce::Justification::centredRight);

        if (link.state() != MixerLink::State::Connected)
        {
            const auto m = session.placeMixer();
            g.setFont (fonts::display (40.0f * s));
            g.setColour (link.state() == MixerLink::State::Lost ? colours::bad : colours::text);
            g.drawFittedText (link.state() == MixerLink::State::Lost ? m.name + " isn't answering" : "Looking for " + m.name + "...",
                              rowsArea, juce::Justification::centred, 2);
            return;
        }
        // the mix's own volume
        {
            auto v = volArea.toFloat();
            fillPad (g, v, colours::panelHi.withAlpha (0.6f));
            outlinePad (g, v, row == 0 ? stageAmber : colours::outline, row == 0 ? 2.0f : 1.0f);
            auto in = volArea.reduced (juce::roundToInt (14.0f * s), juce::roundToInt (8.0f * s));
            in.removeFromRight (volMute->getWidth() + volPlus->getWidth() + volMinus->getWidth() + juce::roundToInt (24.0f * s));
            g.setFont (fonts::display (28.0f * s));
            g.setColour (colours::bright);
            g.drawFittedText (volumeName(), in.removeFromLeft (juce::roundToInt (260.0f * s)), juce::Justification::centredLeft, 1, 0.7f);
            g.setFont (fonts::mono (juce::jmax (15.0f, 18.0f * s)));
            g.setColour (link.mixMuted (mix) ? colours::bad : colours::text);
            g.drawText (link.mixMuted (mix) ? juce::String ("muted") : deskLaw::dbText (link.mixVolume (mix)), in.removeFromRight (juce::roundToInt (80.0f * s)),
                        juce::Justification::centredRight);
            in.removeFromRight (juce::roundToInt (10.0f * s));
            drawBar (g, in.reduced (0, juce::roundToInt (6.0f * s)).toFloat(), link.mixVolume (mix), link.mixMuted (mix), 34);
        }
        // the rows
        for (int i = 0; i < shownRows; ++i)
        {
            const int strip = order[(size_t) i];
            const auto r = rowAreas[(size_t) i];
            const bool picked = row == i + 1, muted = link.muted (mix, strip);
            fillPad (g, r.toFloat(), picked ? colours::panelHi : colours::panel);
            outlinePad (g, r.toFloat(), picked ? stageAmber : colours::outline, picked ? 2.0f : 1.0f);
            auto in = r.reduced (juce::roundToInt (8.0f * s), juce::roundToInt (6.0f * s));
            in.removeFromRight (rowButtonsWidth);
            const int colour = link.stripColour (strip);
            g.setColour (colour > 0 ? deskColour (colour) : colours::outline);
            g.fillRect (in.removeFromLeft (juce::roundToInt (7.0f * s)));
            in.removeFromLeft (juce::roundToInt (10.0f * s));
            g.setFont (fonts::display (juce::jmin (30.0f * s, (float) in.getHeight() * 0.9f)));
            g.setColour (muted ? colours::dim : colours::bright);
            g.drawFittedText (link.stripName (strip), in.removeFromLeft (in.getWidth() * 36 / 100), juce::Justification::centredLeft, 1, 0.7f);
            g.setFont (fonts::mono (juce::jmax (14.0f, 16.0f * s)));
            g.setColour (muted ? colours::bad : colours::text);
            g.drawText (muted ? juce::String ("off") : deskLaw::dbText (link.level (mix, strip)), in.removeFromRight (juce::roundToInt (62.0f * s)),
                        juce::Justification::centredRight);
            in.removeFromRight (juce::roundToInt (6.0f * s));
            drawBar (g, in.reduced (0, juce::roundToInt (8.0f * s)).toFloat(), link.level (mix, strip), muted, 24);
        }
        // what it shows, the keys
        const auto owner = mix == 0 ? juce::String() : busOwner (link.busName (mix));
        auto foot = footArea;
        g.setFont (fonts::mono (juce::jmax (14.0f, 15.0f * s)));
        g.setColour (colours::dim);
        g.drawFittedText ((owner.isNotEmpty() ? owner + "'s own channels, the click" : juce::String ("The click"))
                              + " and the cues first, then the rest in the desk's order. All channels: Mixer tab (F5 or " + keys::tab (5) + ").",
                          foot.removeFromTop (foot.getHeight() / 2), juce::Justification::centredLeft, 1, 0.7f);
        g.drawFittedText ("Keys: Up/Down pick a row, Left/Right 1 dB, Tab the next mix. Changes go to the desk at once.", foot,
                          juce::Justification::centredLeft, 1, 0.7f);
    }

    void resized() override
    {
        const float s = scale;
        auto px = [s] (float v) { return juce::roundToInt (v * s); };
        auto r = getLocalBounds().reduced (px (22.0f), px (14.0f));
        titleArea = r.removeFromTop (px (40.0f));
        r.removeFromTop (px (8.0f));
        mixRow = r.removeFromTop (px (50.0f));
        r.removeFromTop (px (12.0f));
        volArea = r.removeFromTop (px (60.0f));
        r.removeFromTop (px (12.0f));
        footArea = r.removeFromBottom (px (50.0f));
        r.removeFromBottom (px (6.0f));
        rowsArea = r;
        {
            auto v = volArea.reduced (px (8.0f), px (6.0f));
            volMute->setBounds (v.removeFromRight (px (96.0f)));
            v.removeFromRight (px (6.0f));
            volPlus->setBounds (v.removeFromRight (px (56.0f)));
            v.removeFromRight (px (6.0f));
            volMinus->setBounds (v.removeFromRight (px (56.0f)));
            for (auto* b : { volMute.get(), volPlus.get(), volMinus.get() }) b->scale = s * 0.6f;
        }
        layoutMixButtons();
        layoutRows();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (locked) return;
        if (volArea.contains (e.getPosition())) { row = 0; repaint(); return; }
        for (int i = 0; i < shownRows; ++i)
            if (rowAreas[(size_t) i].contains (e.getPosition())) { row = i + 1; repaint(); return; }
    }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { update(); }

    juce::String volumeName() const
    {
        if (mix == 0) return "MAIN VOLUME";
        const auto owner = busOwner (link.busName (mix));
        return (owner.isNotEmpty() ? owner + "'S" : link.busName (mix)).toUpperCase() + " VOLUME";
    }

    /** The mixes, the order of the channels, the buttons: again when the desk or the place says something new. */
    void update()
    {
        const auto list = mixList();
        if (std::find (list.begin(), list.end(), mix) == list.end()) mix = list.front();
        juce::StringArray names;
        for (int m : list) names.add (link.mixName (m));
        if (names != mixNames)
        {
            mixNames = names;
            mixesListed = list;
            mixButtons.clear();
            for (size_t i = 0; i < list.size(); ++i)
            {
                auto* b = mixButtons.add (new Button (names[(int) i], Button::Look::Plain, locked));
                b->setTitle ("Stage mix " + names[(int) i]);
                const int m = list[i];
                b->onPress = [this, m] { showMix (m); };
                addAndMakeVisible (b);
            }
            layoutMixButtons();
        }
        for (size_t i = 0; i < mixesListed.size(); ++i)
            mixButtons[(int) i]->set (mixNames[(int) i], {}, mixesListed[i] == mix ? Button::Look::Primary : Button::Look::Plain, true, false);
        const bool up = link.state() == MixerLink::State::Connected;
        juce::StringArray stripNames;
        for (int st = 0; st < link.numStrips(); ++st) stripNames.add (link.stripNamed (st) ? link.stripName (st) : juce::String());
        const auto owner = mix == 0 ? juce::String() : busOwner (link.busName (mix));
        const auto now = up ? stageOrder (owner, stripNames) : std::vector<int>();
        if (now != order) { order = now; layoutRows(); }
        for (auto* b : { volMinus.get(), volPlus.get(), volMute.get() }) b->setVisible (up);
        volMute->set (link.mixMuted (mix) ? "MUTED" : "MUTE", {}, link.mixMuted (mix) ? Button::Look::Danger : Button::Look::Plain, true, false, link.mixMuted (mix));
        for (int i = 0; i < shownRows; ++i)
        {
            const bool m = link.muted (mix, order[(size_t) i]);
            rowMute[(size_t) i]->set ("M", {}, m ? Button::Look::Danger : Button::Look::Plain, true, false, m);
        }
        row = juce::jmin (row, shownRows);
        repaint();
    }

    void layoutMixButtons()
    {
        // each as wide as its name wants, all narrower together when they don't fit
        auto r = mixRow;
        std::vector<float> wants;
        float total = 0.0f;
        for (auto* b : mixButtons)
        {
            wants.push_back (juce::jlimit (90.0f, 200.0f, juce::GlyphArrangement::getStringWidth (fonts::display (30.0f), b->getButtonText()) + 40.0f) * scale);
            total += wants.back();
        }
        const float fit = total > (float) r.getWidth() ? (float) r.getWidth() / total : 1.0f;
        for (int i = 0; i < mixButtons.size(); ++i)
        {
            mixButtons[i]->scale = scale * 0.6f;
            mixButtons[i]->setBounds (r.removeFromLeft (juce::roundToInt (wants[(size_t) i] * fit)).reduced (juce::roundToInt (4.0f * scale), 0));
        }
    }

    void layoutRows()
    {
        const float s = scale;
        auto px = [s] (float v) { return juce::roundToInt (v * s); };
        const int rowH = px (58.0f);
        const int perColumn = juce::jmax (1, rowsArea.getHeight() / rowH);
        const int count = juce::jmin ((int) order.size(), perColumn * 2);
        rowButtonsWidth = px (3 * 48.0f + 8.0f);
        if (count != shownRows)
        {
            shownRows = count;
            rowMinus.clear();
            rowPlus.clear();
            rowMute.clear();
            for (int i = 0; i < count; ++i)
            {
                for (auto* list : { &rowMinus, &rowPlus, &rowMute })
                {
                    list->push_back (std::make_unique<Button> (list == &rowMinus ? "-" : list == &rowPlus ? "+" : "M", Button::Look::Plain, locked));
                    addAndMakeVisible (*list->back());
                }
                rowMinus.back()->onPress = [this, i] { row = i + 1; nudge (-1); };
                rowPlus.back()->onPress = [this, i] { row = i + 1; nudge (+1); };
                rowMute.back()->onPress = [this, i]
                {
                    row = i + 1;
                    if (i < (int) order.size()) link.setMuted (mix, order[(size_t) i], ! link.muted (mix, order[(size_t) i]));
                };
            }
        }
        rowAreas.clear();
        const int colW = (rowsArea.getWidth() - px (12.0f)) / 2;
        for (int i = 0; i < shownRows; ++i)
        {
            const int col = i / perColumn, k = i % perColumn;
            auto r = juce::Rectangle<int> (rowsArea.getX() + col * (colW + px (12.0f)), rowsArea.getY() + k * rowH, colW, rowH).reduced (0, px (3.0f));
            rowAreas.push_back (r);
            auto b = r.reduced (px (4.0f), px (5.0f)).removeFromRight (rowButtonsWidth);
            rowMute[(size_t) i]->setBounds (b.removeFromRight (px (48.0f)));
            b.removeFromRight (px (4.0f));
            rowPlus[(size_t) i]->setBounds (b.removeFromRight (px (48.0f)));
            b.removeFromRight (px (4.0f));
            rowMinus[(size_t) i]->setBounds (b.removeFromRight (px (48.0f)));
            const auto name = i < (int) order.size() ? link.stripName (order[(size_t) i]) : juce::String();
            rowMinus[(size_t) i]->setTitle ("Stage " + name + " -");
            rowPlus[(size_t) i]->setTitle ("Stage " + name + " +");
            rowMute[(size_t) i]->setTitle ("Stage " + name + " mute");
            for (auto* bt : { rowMinus[(size_t) i].get(), rowPlus[(size_t) i].get(), rowMute[(size_t) i].get() }) bt->scale = s * 0.55f;
        }
        repaint();
    }

    /** A level as lit segments up to the fader's place (0 dB marked). */
    static void drawBar (juce::Graphics& g, juce::Rectangle<float> r, float level, bool muted, int segments)
    {
        const float w = r.getWidth() / (float) segments;
        const int lit = juce::roundToInt (level * (float) segments);
        for (int i = 0; i < segments; ++i)
        {
            auto seg = juce::Rectangle<float> (r.getX() + (float) i * w, r.getY(), juce::jmax (1.0f, w - 2.0f), r.getHeight());
            g.setColour (i < lit ? (muted ? colours::dim.withAlpha (0.5f) : stageAmber) : colours::panelHi);
            g.fillRect (seg);
        }
        g.setColour (colours::bright);
        g.fillRect (juce::Rectangle<float> (r.getX() + r.getWidth() * deskLaw::zeroDb - 1.0f, r.getY() - 3.0f, 2.0f, r.getHeight() + 6.0f));
    }

    AppSession& session;
    MixerLink& link;
    const bool& locked;
    static inline int lastMix = -1;                // the mix it opened on last time (while Hedron runs)
    int mix = 0, row = 0, shownRows = 0, rowButtonsWidth = 0;
    std::vector<int> order, mixesListed;
    juce::StringArray mixNames;
    juce::OwnedArray<Button> mixButtons;
    std::unique_ptr<Button> volMinus, volPlus, volMute;
    std::vector<std::unique_ptr<Button>> rowMinus, rowPlus, rowMute;
    std::vector<juce::Rectangle<int>> rowAreas;
    juce::Rectangle<int> titleArea, mixRow, volArea, rowsArea, footArea;
};

//==============================================================================
AppStage::AppStage (AppSession& s, HedronProcessor& p) : session (s), processor (p)
{
    setWantsKeyboardFocus (true);
    setTitle ("Stage mode");
    using Look = Button::Look;
    auto make = [this] (std::unique_ptr<Button>& b, const juce::String& text, Look look, bool worksLocked = false)
    {
        b = std::make_unique<Button> (text, look, locked, worksLocked);
        addAndMakeVisible (*b);
    };
    make (prevSong, "<< SONG", Look::Plain);
    make (play, "PLAY", Look::Primary);
    make (stop, "STOP", Look::Plain);
    make (nextSong, "SONG >>", Look::Plain);
    make (prevPart, "< PART", Look::Plain);
    make (nextPart, "PART >", Look::Plain);
    make (helix, "HELIX AGAIN", Look::Plain);
    make (rec, "REC", Look::Plain);
    make (panic, "STOP + BLACKOUT", Look::Danger);
    make (rehearsal, "Rehearsal lights", Look::Plain);
    make (workLight, "WORK LIGHT", Look::Plain);
    make (limit, "Brightness: full", Look::Plain);
    make (mixesButton, "MIXES", Look::Plain);
    make (lock, "Lock the mouse", Look::Plain, true);
    make (exit, "Exit stage mode", Look::Plain);

    prevSong->onPress = [this] { session.stepSong (-1); };
    nextSong->onPress = [this] { session.stepSong (+1); };
    play->onPress = [this] { session.play(); };
    stop->onPress = [this] { session.stop(); };
    prevPart->onPress = [this] { session.stepPart (-1); };
    nextPart->onPress = [this] { session.stepPart (+1); };
    helix->onPress = [this] { session.helixAgain(); };
    rec->onPress = [this] { session.toggleRecord(); };
    panic->onPress = [this] { if (session.blackout()) session.setBlackout (false); else session.panic(); };
    rehearsal->onPress = [this] { session.setRehearsalLights (! session.rehearsalLights()); refresh(); };
    workLight->onPress = [this] { session.setWorkLight (! session.workLight()); refresh(); };
    limit->onPress = [this] { pickLimit(); };
    mixesButton->onPress = [this] { showMixes (! mixesUp()); };
    mixesButton->setTooltip ("The in-ear mixes, big: each player's own channels, the click and the cues, - / + and M. The set keeps playing. M does the same.");
    lock->onPress = [this] { setLocked (! locked); };
    exit->onPress = [this] { leave(); };
    for (auto* b : { prevSong.get(), play.get(), stop.get(), nextSong.get(), prevPart.get(), nextPart.get(), helix.get(), rec.get(), panic.get(), rehearsal.get(), lock.get(), exit.get() })
        b->setTitle (b->getButtonText());
    rec->setTitle ("Stage REC");
    workLight->setTitle ("Work light");
    workLight->setTooltip ("Work light: every light a clean white, for a broken string or a tuning break, playing or not. Press it again "
                           "and the lights are back to what they were (the show, or the lights between songs). Shift + W does the same.");
    limit->setTitle ("Brightness limit");
    limit->setTooltip ("How bright the lights get here, at most: Rehearsal 35 %, Club 70 %, Full 100 %. Every light is scaled by it, "
                       "so the show keeps its contrast. Kept in the place (each place has its own).");
    rec->setTooltip ("REC: press it to switch it on (PLAY records; while the set plays it records at once). While it records: hold it for a second "
                     "to end the take (the set plays on). R does the same at once.");
    rehearsal->setTooltip ("Rehearsal lights: while the set is stopped every light shows a warm white and the Ignition a pure white, "
                           "so you can see between songs. PLAY brings the show back. W does the same.");
    lock->setTooltip ("Locked: clicks and touches do nothing. Keys and the foot switch still work. Hold it for a second (or press L) to unlock.");
    stop->setTooltip ("Stops the set. With the mouse: hold it for a second. Space and the foot switch stop at once.");

    songs = std::make_unique<Songs> (locked);
    songs->onPick = [this] (int song)
    {
        // a song that's left out tonight isn't jumped to from here (the Set tab brings it back)
        if (session.leftOutTonight (song)) { session.notice ("That song is left out tonight (Set tab: right-click it > Play it tonight)."); return; }
        session.goToSong (song);
    };
    addAndMakeVisible (*songs);

    session.stageUp = true;
    // (opened while the set plays: the offer to lock the mouse comes at once)
    if (session.isPlaying()) playingSince = juce::Time::getMillisecondCounterHiRes() - lockOfferAfterMs;
    startTimerHz (20);
    refresh();
}

AppStage::~AppStage()
{
    stopTimer();
    mixes = nullptr;
    session.stageUp = false;
    session.stageSays = {};
}

float AppStage::scale() const { return juce::jlimit (0.85f, 1.9f, (float) getHeight() / 690.0f); }

void AppStage::pickLimit()
{
    juce::PopupMenu m;
    const float now = session.brightnessLimit();
    for (const float l : { 0.35f, 0.7f, 1.0f })
        m.addItem (limitName (l), true, std::abs (now - l) < 0.01f, [this, l] { session.setBrightnessLimit (l); refresh(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (limit.get()));
}

void AppStage::leave()
{
    if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->leaveStage) hooks->leaveStage();
}

bool AppStage::mixesUp() const { return mixes != nullptr; }

void AppStage::showMixes (bool on)
{
    if (on == mixesUp()) return;
    if (on && ! session.placeMixer().isSet()) return;
    if (on)
    {
        mixes = std::make_unique<Mixes> (session, locked);
        addAndMakeVisible (*mixes);
    }
    else
        mixes = nullptr;
    resized();
    refresh();
    repaint();
}

void AppStage::setLocked (bool l)
{
    if (locked == l) return;
    locked = l;
    if (auto* hooks = processor.appHooks; hooks != nullptr && hooks->lockMouse) hooks->lockMouse (locked);
    shown.clear();
    refresh();
    repaint();
}

bool AppStage::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    if (code == juce::KeyPress::F11Key || code == juce::KeyPress::F12Key) return false;   // the window's
    if (keys::isStageKey (k) || keys::isFullScreenKey (k)) return false;                // (their second keys, KeyText.h)
    // the keys work whether the mouse is locked or not: a keyboard isn't brushed like a trackpad
    if (mixes != nullptr && ! k.getModifiers().isCommandDown() && ! k.getModifiers().isAltDown() && ! k.getModifiers().isCtrlDown())
    {
        // MIXES is up: the arrows and Tab are its own, Esc and M close it (the rest is Stage mode's as always)
        const auto lower = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code);
        if (code == juce::KeyPress::escapeKey || lower == 'm') { showMixes (false); return true; }
        if (mixes->key (k)) { refresh(); return true; }
    }
    if (session.padKeyPressed (k)) return true;
    const auto mods = k.getModifiers();
    if (mods.isCommandDown() || mods.isAltDown() || mods.isCtrlDown()) return true;   // no file dialogs over a show
    if (session.keyRepeated (code)) return true;   // a key held a moment too long isn't pressed twice (Space: play, then stop)
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) code);
    if (code == juce::KeyPress::spaceKey)                                              session.togglePlay();
    else if (code == juce::KeyPress::rightKey || code == juce::KeyPress::pageDownKey)  session.stepSong (+1);
    else if (code == juce::KeyPress::leftKey || code == juce::KeyPress::pageUpKey)     session.stepSong (-1);
    else if (code == juce::KeyPress::downKey)                                          session.stepPart (+1);
    else if (code == juce::KeyPress::upKey)                                            session.stepPart (-1);
    else if (c == 'h')                                                                 session.helixAgain();
    else if (c == 'b')                                                                 session.setBlackout (! session.blackout());
    else if (c == 'l')                                                                 setLocked (! locked);
    else if (c == 'w' && mods.isShiftDown())                                           session.setWorkLight (! session.workLight());
    else if (c == 'w')                                                                 session.setRehearsalLights (! session.rehearsalLights());
    else if (c == 'r')                                                                 session.toggleRecord();
    else if (c == 'm')                                                                 showMixes (true);
    else if (code == juce::KeyPress::escapeKey)
    {
        if (! session.isPlaying()) leave();
        else session.notice ("Esc leaves Stage mode only while the set is stopped.");
    }
    refresh();
    return true;
}

void AppStage::timerCallback()
{
    session.keysChanged();   // a hold pad's key let go
    refresh();
}

//==============================================================================
AppStage::Banner AppStage::bannerNow()
{
    auto& e = session.engine;
    const auto wanted = e.wantedDevice();
    const bool sound = e.soundRunning(), right = e.onWantedDevice();
    const double now = juce::Time::getMillisecondCounterHiRes();
    const auto name = wanted.isNotEmpty() ? wanted : e.deviceName();
    if (sound && right && ! hadSound) backSince = now;
    hadSound = sound && right;
    if (name.isNotEmpty()) soundWas = name;

    if (! sound)
        return wanted.isNotEmpty() ? Banner { "No sound: \"" + wanted + "\" isn't there", "Plug it back in: Hedron goes on by itself. The lights keep running.", 1 }
                                   : Banner { "No sound: no audio interface is open", "Stop, leave Stage mode and open Setup on the Set tab. The lights keep running.", 1 };
    if (! right)
        return { "Sound is on \"" + e.deviceName() + "\": \"" + wanted + "\" isn't there", "Plug it back in: Hedron goes back by itself.", 1 };
    if (backSince > 0.0 && now - backSince < 3000.0)
        return { "\"" + soundWas + "\" is back.", {}, 3 };

    // a device a MIDI track sends to that isn't there
    juce::StringArray gone, tracks;
    for (const auto& t : session.set().tracks)
        if (t.kind == SetTrack::Kind::Midi && ! t.muted && t.midiDevice.isNotEmpty() && e.connectedOutput (t.midiDevice).isEmpty())
        {
            gone.addIfNotAlreadyThere ("\"" + t.midiDevice + "\"");
            tracks.add (t.name);
        }
    if (! gone.isEmpty())
        return { gone.joinIntoString (", ") + (gone.size() == 1 ? " isn't connected" : " aren't connected"),
                 tracks.joinIntoString (", ") + (tracks.size() == 1 ? " gets nothing. " : " get nothing. ") + "The set plays on.", 1 };
    if (const auto notice = session.stageNotice(); notice.isNotEmpty()) return { notice, {}, 2 };
    if (const auto warning = processor.getStageWarning(); warning.isNotEmpty()) return { warning, {}, 2 };
    // the place's own interface isn't the one that plays (it wasn't there when the place was picked): said last,
    // it can stay for a whole evening and mustn't hide what is said for a moment
    if (session.placeAway().isNotEmpty())
        return { "\"" + session.layout().deviceName + "\" isn't connected: playing on \"" + e.deviceName() + "\" for now",
                 "Hedron switches when it's plugged in and the set stands still.", 2 };
    return {};
}

std::vector<AppStage::Dot> AppStage::dotsNow()
{
    std::vector<Dot> d;
    auto& e = session.engine;
    {
        const auto wanted = e.wantedDevice();
        const auto name = wanted.isNotEmpty() ? wanted : e.deviceName();
        d.push_back ({ name.isNotEmpty() ? name : juce::String ("No audio interface"), e.soundRunning() && e.onWantedDevice() ? 0 : 1 });
    }
    for (const auto& t : session.set().tracks)
        if (t.kind == SetTrack::Kind::Midi && ! t.muted)
        {
            // "Midi In Helix Jan" is "Helix Jan" on a small dot
            auto name = t.name.trim();
            for (const auto* lead : { "Midi In ", "MIDI In ", "Midi in ", "MIDI " })
                if (name.startsWith (lead) && name.length() > (int) std::strlen (lead)) { name = name.substring ((int) std::strlen (lead)); break; }
            const bool there = t.midiDevice.isNotEmpty() && e.connectedOutput (t.midiDevice).isNotEmpty();
            d.push_back ({ name + (t.midiDevice.isEmpty() ? " (no device)" : ""), there ? 0 : 1 });
        }
    {
        const auto out = processor.readShow ([] (const Show& s) { return s.output; });
        if (out.mode == OutputMode::Off) d.push_back ({ "Lights off", 2 });
        else if (out.mode == OutputMode::MidiPluginOut)
            d.push_back ({ "Lights", e.lightsDevice().isNotEmpty() && e.connectedOutput (e.lightsDevice()).isNotEmpty() ? 0 : 1 });
        else
            d.push_back ({ "Lights", processor.isOutputHealthy() ? 0 : 1 });
    }
    if (const auto map = e.controlMap(); map.input.isNotEmpty())
    {
        const bool there = e.controlInputNow().isNotEmpty();
        const double seen = e.controlSeenMs();
        d.push_back ({ "Foot switch", there ? 0 : 1, there && seen > 0.0 && juce::Time::getMillisecondCounterHiRes() - seen < 300.0 });
    }
    return d;
}

void AppStage::rebuildPads()
{
    const auto& all = session.set().samplePads;
    juce::String sig;
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].file.isNotEmpty()) sig << (int) i << all[i].name << all[i].key << "/" << all[i].midiNote << (all[i].hold ? "h" : "") << "|";
    if (sig == padsShown) return;
    padsShown = sig;
    pads.clear();
    padIndex.clear();
    for (size_t i = 0; i < all.size() && pads.size() < 8; ++i)
    {
        if (all[i].file.isEmpty()) continue;
        const int index = (int) i;
        auto b = std::make_unique<Button> (all[i].name.isNotEmpty() ? all[i].name : "Pad " + juce::String (index + 1), Button::Look::Pad, locked);
        b->setTitle ("Stage pad " + juce::String (index + 1));
        b->onDown = [this, index] { session.player.triggerSample (index); };
        b->onUp = [this, index]
        {
            const auto& now = session.set().samplePads;
            if (juce::isPositiveAndBelow (index, (int) now.size()) && now[(size_t) index].hold) session.player.stopSample (index);
        };
        addAndMakeVisible (*b);
        pads.push_back (std::move (b));
        padIndex.push_back (index);
    }
    resized();
}

void AppStage::refresh()
{
    ++ticks;
    rebuildPads();
    const bool playing = session.isPlaying();
    const auto view = session.stageView();
    const auto all = songsOf (session.set());
    const bool blackout = session.blackout();
    const float s = scale();
    using Look = Button::Look;

    // the banner and the dots: a few times a second
    if (ticks % 4 == 1 || shown.isEmpty())
    {
        const auto b = bannerNow();
        if (! (b == banner)) { const int had = banner.kind; banner = b; if ((had == 1) != (banner.kind == 1) || (had != 0) != (banner.kind != 0)) resized(); repaint(); }
        auto d = dotsNow();
        const bool same = d.size() == dots.size() && std::equal (d.begin(), d.end(), dots.begin(), [] (const Dot& a, const Dot& c) { return a.name == c.name && a.state == c.state && a.lit == c.lit; });
        if (! same) { dots = std::move (d); repaint (statusArea); }
    }

    // the buttons
    const bool hasSong = view.song >= 0;
    const double into = hasSong ? session.position() - all[(size_t) view.song].start : 0.0;
    const int before = hasSong ? songTonight (session.set(), all, view.song - 1, -1) : -1;   // (songs left out tonight are passed over)
    const bool canBack = hasSong && (before >= 0 || into > 1.0);
    prevSong->set ("<< SONG", ! hasSong ? juce::String() : ! canBack ? juce::String ("at the first song") : into > 1.0 || before < 0 ? juce::String ("start of this song") : all[(size_t) before].name,
                   Look::Plain, canBack, false);
    nextSong->set ("SONG >>", view.next >= 0 ? view.nextName : juce::String ("the last song"), Look::Plain, view.next >= 0, false);
    if (! playing && view.notTonight)
        // the set stands in a song that's left out tonight: PLAY is the next one that is played
        play->set ("PLAY", view.next >= 0 ? view.nextName + ", from its start" : juce::String ("no song left tonight"), Look::Primary, view.next >= 0, false);
    else if (! playing)
        play->set ("PLAY", ! hasSong ? juce::String ("plays the set") : view.songName + (into < 0.02 ? ", from its start" : ", from " + clockText (view.songTime)),
                   Look::Primary, true, false);
    else if (view.soundOver && view.next >= 0)
        play->set ("PLAY", "now: " + view.nextName, Look::Primary, true, false);
    else
        play->set ("PLAYING", {}, Look::Plain, false, false);
    const bool foot = session.engine.controlInputNow().isNotEmpty();
    stop->set ("STOP", playing ? juce::String ("hold 1 s  /  space") + (foot ? "  /  foot switch" : "") : juce::String ("the set is stopped"), playing ? Look::Hot : Look::Plain, playing, true);
    const int parts = processor.readShow ([&] (const Show& sh)
    {
        const int at = session.showSong (view.song);
        return juce::isPositiveAndBelow (at, (int) sh.songs.size()) ? (int) sh.songs[(size_t) at].parts.size() : 0;
    });
    prevPart->set ("< PART", parts > 0 ? juce::String() : juce::String ("no light parts"), Look::Plain, parts > 0, false);
    nextPart->set ("PART >", parts > 0 ? juce::String() : juce::String ("no light parts"), Look::Plain, parts > 0, false);
    bool anyMidi = false, anyHelix = false;
    for (const auto& t : session.set().tracks)
        if (t.kind == SetTrack::Kind::Midi) { anyMidi = true; anyHelix = anyHelix || mentionsHelix (t.name + " ") || mentionsHelix (t.midiDevice + " "); }
    helix->set (anyHelix || ! anyMidi ? "HELIX AGAIN" : "SOUNDS AGAIN", anyMidi ? juce::String ("sends this part's sounds") : juce::String ("no device in this set"), Look::Plain, anyMidi, false);
    {
        const auto state = session.recState();
        const bool recording = state == AppSession::Rec::Recording;
        rec->set (state == AppSession::Rec::Off ? juce::String ("REC") : state == AppSession::Rec::Ready ? juce::String ("REC READY") : session.recText(),
                  recording ? juce::String ("hold 1 s: end the take") : state == AppSession::Rec::Ready ? juce::String ("PLAY records  /  press: off") : juce::String ("press: ready to record"),
                  state == AppSession::Rec::Off ? Look::Plain : Look::Danger, true, recording, state != AppSession::Rec::Off);
    }
    panic->set (blackout ? "LIGHTS BACK ON" : "STOP + BLACKOUT", blackout ? juce::String ("the blackout is on") : juce::String ("hold 1 s"), Look::Danger, true, ! blackout, blackout);
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (! playing) playingSince = 0.0;
        else if (playingSince <= 0.0) playingSince = now;
        const double since = playing ? now - playingSince : 0.0;
        lockOffer = playing && ! locked && since >= lockOfferAfterMs && since < lockOfferAfterMs + lockOfferForMs;
    }
    lock->set (locked ? "Locked: hold to unlock" : lockOffer ? "Lock the mouse?  (L)" : "Lock the mouse", {}, lockOffer ? Look::Hot : Look::Plain, true, locked, locked);
    exit->set ("Exit stage mode", {}, Look::Plain, true, false);
    {
        // MIXES only where the place has a mixer
        const bool mixer = session.placeMixer().isSet();
        if (! mixer && mixes != nullptr) { mixes = nullptr; resized(); }
        if (mixesButton->isVisible() != mixer) { mixesButton->setVisible (mixer); resized(); }
        mixesButton->set ("MIXES", {}, mixes != nullptr ? Look::Primary : Look::Plain, true, false);
    }
    {
        const bool on = session.rehearsalLights();
        rehearsal->set (on ? "Rehearsal lights: on" : "Rehearsal lights: off", {}, on ? Look::Hot : Look::Plain, true, false, on);
    }
    {
        const bool on = session.workLight();
        workLight->set (on ? "WORK LIGHT: ON" : "WORK LIGHT", on ? (blackout ? juce::String ("the blackout is on") : juce::String ("again: off")) : juce::String ("Shift + W"),
                        on ? Look::Hot : Look::Plain, true, false, on);
        const float l = session.brightnessLimit();
        limit->set ("Brightness: " + limitName (l), {}, l < 0.999f ? Look::Hot : Look::Plain, true, false);
    }
    for (auto* b : { prevSong.get(), play.get(), stop.get(), nextSong.get(), prevPart.get(), nextPart.get(), helix.get(), rec.get(), panic.get(), rehearsal.get(), lock.get(), exit.get(), workLight.get() }) b->scale = s;
    lock->scale = exit->scale = rehearsal->scale = mixesButton->scale = s * 0.6f;
    limit->scale = s * 0.45f;
    if (mixes != nullptr && ! juce::exactlyEqual (mixes->scale, s)) { mixes->scale = s; mixes->resized(); }
    for (size_t i = 0; i < pads.size(); ++i)
    {
        const auto& p = session.set().samplePads[(size_t) padIndex[i]];
        juce::String sub = p.key != 0 ? "key " + juce::KeyPress (p.key).getTextDescription().toUpperCase()
                         : p.midiNote >= 0 ? "note " + juce::MidiMessage::getMidiNoteName (p.midiNote, true, true, 3) : "pad " + juce::String (padIndex[i] + 1);
        if (p.hold) sub << "  hold";
        pads[i]->scale = s * 0.8f;
        pads[i]->set (p.name.isNotEmpty() ? p.name : "Pad " + juce::String (padIndex[i] + 1), sub, Look::Pad, true, false, session.player.sampleSounding (padIndex[i]));
    }

    // the songs
    std::vector<Songs::Row> rows;
    for (const auto& sg : all) rows.push_back ({ sg.name, sg.end - sg.start, notTonight (session.set(), sg) });   // (the lengths the Set tab shows)
    songs->scale = s;
    songs->update (std::move (rows), view.song, playing, locked);

    // what the paint draws, repainted when it changes
    const int showAt = session.showSong (view.song);
    const auto now = juce::Time::getCurrentTime();
    const auto state = juce::String ((int) playing) + "|" + juce::String (view.song) + "|" + juce::String (showAt) + "|" + juce::String (processor.getShownSong()) + "/"
                     + juce::String (processor.getShownPart()) + "|" + clockText (view.songTime) + clockText (view.songLeft) + clockText (view.setLeft) + clockText (view.nextIn)
                     + "|" + juce::String ((int) (view.progress * 500.0)) + "|" + juce::String ((int) blackout) + juce::String ((int) locked) + "|" + now.formatted ("%H:%M")
                     + "|" + juce::String ((int) view.soundOver) + juce::String ((int) view.nextWaits) + juce::String ((int) view.notTonight) + juce::String (view.next)
                     + "|" + session.recText() + session.recDetail();
    if (state != shown) { shown = state; repaint(); }

    // for the scripted click-through: what the screen says
    auto& says = session.stageSays;
    says.banner = banner.text;
    says.then = view.next < 0 ? juce::String ("the end of the set")
              : juce::String (view.next + 1) + " " + view.nextName + ": " + (view.nextWaits ? juce::String ("waits for PLAY") : "starts by itself in " + clockText (view.nextIn));
    says.locked = locked;
    says.rec = session.recState() == AppSession::Rec::Off ? juce::String ("off") : session.recText();
    says.lockOffered = lockOffer;
    juce::StringArray dotText;
    for (const auto& d : dots) dotText.add (d.name + (d.state == 0 ? " ok" : d.state == 1 ? " BAD" : " off"));
    says.dots = dotText.joinIntoString (", ");
    says.mixes = mixes != nullptr ? session.mixer.mixName (mixes->shownMix()) : juce::String ("closed");
    says.mixRow = mixes != nullptr ? mixes->rowText() : juce::String();
}

//==============================================================================
void AppStage::paint (juce::Graphics& g)
{
    // its own background: nothing of the editing tabs underneath may show through
    g.fillAll (colours::bg);

    const float s = scale();
    const bool playing = session.isPlaying();
    const auto view = session.stageView();
    const int showAt = session.showSong (view.song);
    const int lightsSong = processor.getShownSong(), lightsPart = processor.getShownPart();
    struct Parts { juce::StringArray labels; };
    const auto parts = processor.readShow ([&] (const Show& sh)
    {
        Parts p;
        if (juce::isPositiveAndBelow (showAt, (int) sh.songs.size()))
            for (const auto& part : sh.songs[(size_t) showAt].parts) p.labels.add (part.label);
        return p;
    });

    // the clock and how long the set still is
    {
        auto top = topArea.toFloat();
        g.setFont (fonts::display (40.0f * s));
        const auto clock = juce::Time::getCurrentTime().formatted ("%H:%M");
        const float w = juce::GlyphArrangement::getStringWidth (fonts::display (40.0f * s), clock) + 14.0f * s;
        drawGlowText (g, clock, top.removeFromLeft (w), juce::Justification::centredLeft, colours::dim, 1, false);
        g.setFont (fonts::mono (juce::jmax (15.0f, 17.0f * s)));
        g.setColour (colours::dim);
        // recording: said in red next to the clock, with the time on the disk
        if (session.recState() != AppSession::Rec::Off)
        {
            const auto text = session.recText().toUpperCase() + (session.recSecondsLeft() >= 0.0 ? "   " + TakeRecorder::timeLeftText (session.recSecondsLeft()) + " left on the disk" : juce::String())
                            + (session.engine.recorder.dropped() > 0 ? "   " + juce::String (session.engine.recorder.dropped()) + " dropouts" : juce::String());
            g.setFont (fonts::display (juce::jmax (18.0f, 24.0f * s)));
            const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text) + 24.0f * s;
            auto pill = top.removeFromRight (juce::jmin (w, top.getWidth() * 0.6f)).reduced (0.0f, 4.0f * s);
            g.setColour (session.recState() == AppSession::Rec::Recording ? colours::bad : colours::bad.withAlpha (0.45f));
            g.fillRoundedRectangle (pill, 6.0f * s);
            g.setColour (stageInk);
            g.drawFittedText (text, pill.toNearestInt(), juce::Justification::centred, 1, 0.7f);
            g.setFont (fonts::mono (juce::jmax (15.0f, 17.0f * s)));
            g.setColour (colours::dim);
        }
        if (view.songs > 0) g.drawText ("set: " + clockText (view.setLeft) + " left", top, juce::Justification::centredLeft);
    }

    // the banner: no sound, a device that isn't there, anything else the players must know
    if (banner.kind != 0)
    {
        const auto fill = banner.kind == 1 ? colours::bad : banner.kind == 3 ? colours::ok : stageHot;
        auto b = bannerArea.toFloat();
        g.setColour (fill);
        g.fillRoundedRectangle (b, cornerRadius());
        b = b.reduced (14.0f * s, 2.0f);
        if (banner.kind == 1)
        {
            // trouble (no sound, a device gone): a red frame round the whole screen too, and a warning sign, so it
            // is seen from the drum riser and not only by its colour
            g.setColour (colours::bad);
            g.drawRect (getLocalBounds().toFloat(), 6.0f * s);
            auto sign = b.removeFromLeft (b.getHeight() * 0.9f).reduced (0.0f, b.getHeight() * 0.12f);
            juce::Path tri;
            tri.addTriangle (sign.getCentreX(), sign.getY(), sign.getRight(), sign.getBottom(), sign.getX(), sign.getBottom());
            g.setColour (stageInk);
            g.fillPath (tri);
            const float w = juce::jmax (3.0f, sign.getWidth() * 0.12f);
            g.setColour (fill);
            g.fillRect (juce::Rectangle<float> (sign.getCentreX() - w * 0.5f, sign.getY() + sign.getHeight() * 0.34f, w, sign.getHeight() * 0.34f));
            g.fillRect (juce::Rectangle<float> (sign.getCentreX() - w * 0.5f, sign.getBottom() - sign.getHeight() * 0.2f, w, w));
            b.removeFromLeft (14.0f * s);
        }
        g.setColour (stageInk);
        const float big = banner.kind == 1 ? 46.0f * s : 30.0f * s;
        const float size = fitSize (banner.text, big, 18.0f, b.getWidth() * (banner.more.isNotEmpty() ? 0.6f : 1.0f));
        g.setFont (fonts::display (size));
        const float w = juce::jmin (b.getWidth(), juce::GlyphArrangement::getStringWidth (fonts::display (size), banner.text) + 20.0f * s);
        g.drawFittedText (banner.text, b.removeFromLeft (w).toNearestInt(), juce::Justification::centredLeft, 2, 0.8f);
        if (banner.more.isNotEmpty() && b.getWidth() > 80.0f)
        {
            g.setFont (fonts::mono (juce::jmax (15.0f, 16.0f * s)));
            g.drawFittedText (banner.more, b.toNearestInt(), juce::Justification::centredRight, 2, 0.8f);
        }
    }

    // the song and where the set is in it
    paintPanel (g, songArea);
    if (playing)
    {
        // playing is said by more than a colour: a thick frame, in the playing colour
        g.setColour (colours::running);
        g.drawRect (songArea.toFloat(), 3.0f);
    }
    {
        auto a = songArea.reduced (juce::roundToInt (22.0f * s), juce::roundToInt (12.0f * s)).toFloat();
        auto bar = a.removeFromBottom (12.0f * s);
        a.removeFromBottom (6.0f * s);
        auto right = a.removeFromRight (juce::jmin (a.getWidth() * 0.34f, 250.0f * s));

        // right: playing or stopped, the time in the song, the time left
        {
            auto pill = right.removeFromTop (34.0f * s);
            fillPad (g, pill, playing ? colours::running.withAlpha (0.9f) : colours::panelHi);
            g.setColour (playing ? stageInk : colours::text);
            g.setFont (fonts::mono (juce::jmax (16.0f, 18.0f * s)));
            g.drawText ((playing ? "PLAYING  " : "STOPPED  ") + juce::String (session.set().tempo.bpmAt (session.position() + 0.001), 0) + " BPM", pill, juce::Justification::centred);
            if (view.song >= 0)
            {
                right.removeFromTop (4.0f * s);
                auto left = right.removeFromBottom (26.0f * s);
                const bool countIn = view.songTime < -0.05;
                g.setFont (fonts::display (juce::jmin (84.0f * s, right.getHeight() * 1.1f)));
                drawGlowText (g, clockText (view.songTime), right, juce::Justification::centredRight, countIn ? stageHot : colours::bright, 1, true, 1.4f);
                g.setFont (fonts::mono (juce::jmax (16.0f, 20.0f * s)));
                g.setColour (colours::text);
                g.drawText (countIn ? juce::String ("count-in") : view.soundOver ? juce::String ("the song is over") : clockText (view.songLeft) + " left",
                            left, juce::Justification::centredRight);
            }
        }

        // left: the song, its part, the next part
        g.setFont (fonts::mono (juce::jmax (15.0f, 16.0f * s)));
        g.setColour (colours::dim);
        g.drawText (view.song >= 0 ? "SONG " + juce::String (view.song + 1) + " OF " + juce::String (view.songs) + (view.notTonight ? "   (LEFT OUT TONIGHT)" : "") : juce::String ("NO SONG"), a.removeFromTop (22.0f * s), juce::Justification::centredLeft);
        const auto name = view.song >= 0 ? view.songName : juce::String (view.songs > 0 ? "(before the first song)" : "(no songs in this set)");
        const float nameH = juce::jmin (76.0f * s, a.getHeight() * 0.5f);
        g.setFont (fonts::display (fitSize (name, nameH * 1.05f, 22.0f, a.getWidth())));
        drawGlowText (g, name, a.removeFromTop (nameH), juce::Justification::centredLeft, colours::bright, 1, true, 1.5f);
        a.removeFromTop (4.0f * s);
        const int n = parts.labels.size();
        const bool lightsHere = showAt >= 0 && lightsSong == showAt;
        juce::String partText, nextText;
        if (n == 0) partText = view.song >= 0 ? "No light parts in this song" : "";
        else if (lightsHere && juce::isPositiveAndBelow (lightsPart, n))
        {
            partText = "Part " + juce::String (lightsPart + 1) + " / " + juce::String (n) + ":  " + parts.labels[lightsPart];
            nextText = lightsPart + 1 < n ? "next part: " + parts.labels[lightsPart + 1] : juce::String ("the last part");
        }
        else if (lightsHere) partText = "A look from the library (no part of the song)";
        else
        {
            partText = "Starts with:  " + parts.labels[0];
            nextText = juce::String (n) + (n == 1 ? " part" : " parts");
        }
        const float partH = juce::jmin (44.0f * s, a.getHeight() * 0.6f);
        g.setFont (fonts::display (fitSize (partText, partH, 18.0f, a.getWidth())));
        drawGlowText (g, partText, a.removeFromTop (partH), juce::Justification::centredLeft, colours::text, 1, true);
        g.setFont (fonts::mono (juce::jmax (16.0f, 18.0f * s)));
        g.setColour (colours::dim);
        g.drawText (nextText, a, juce::Justification::centredLeft);

        // how far through the song, with a mark where each part starts
        g.setColour (colours::outline);
        g.drawRect (bar, 1.0f);
        if (view.song >= 0)
        {
            g.setColour (stageAmber);
            g.fillRect (bar.withWidth (bar.getWidth() * (float) view.progress));
            for (double at : view.partStarts)
            {
                const float x = bar.getX() + bar.getWidth() * (float) at;
                g.setColour (at <= view.progress ? stageInk : colours::dim);
                g.fillRect (x, bar.getY() + 1.0f, juce::jmax (1.5f, 1.5f * s), bar.getHeight() - 2.0f);
            }
        }
    }

    // what comes then
    {
        auto t = thenArea.toFloat();
        g.setFont (fonts::mono (juce::jmax (16.0f, 20.0f * s)));
        g.setColour (colours::dim);
        const float lead = 76.0f * s;
        g.drawText ("THEN:", t.removeFromLeft (lead), juce::Justification::centredLeft);
        juce::String what, how;
        juce::Colour howColour = stageHot;
        bool byItself = false;
        if (view.next < 0) { what = view.songs > 0 ? "the end of the set" : ""; }
        else
        {
            what = juce::String (view.next + 1) + "   " + view.nextName;
            if (view.song < 0) how = "starts in " + clockText (view.nextIn);
            else if (view.nextWaits) how = "waits for PLAY";
            else { how = "starts by itself in " + clockText (view.nextIn); byItself = true; if (! view.soundOver) howColour = colours::text; }
        }
        // the next song starting by itself is a thing to know from a distance (a player still tuning): big, and
        // in a frame of its own
        auto howArea = t.removeFromRight (t.getWidth() * 0.55f);
        const float howSize = fitSize (how, 34.0f * s, 18.0f, howArea.getWidth() - 24.0f * s);
        g.setFont (fonts::display (howSize));
        const float howW = juce::jmin (howArea.getWidth(), juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), how) + 24.0f * s);
        auto box = howArea.removeFromRight (howW);
        if (byItself)
        {
            g.setColour (howColour);
            g.drawRect (box, 2.0f);
        }
        g.setColour (howColour);
        g.drawText (how, box, juce::Justification::centred);
        g.setFont (fonts::display (fitSize (what, 32.0f * s, 16.0f, t.getWidth())));
        drawGlowText (g, what, t, juce::Justification::centredLeft, view.next >= 0 ? colours::bright : colours::dim, 1, view.next >= 0);
    }

    if (! pads.empty())
    {
        g.setFont (fonts::mono (juce::jmax (15.0f, 15.0f * s)));
        g.setColour (colours::dim);
        g.drawText ("SAMPLES", padsLabelArea, juce::Justification::centredLeft);
    }

    // one dot per thing the show needs, and the keys
    {
        auto st = statusArea.toFloat();
        g.setFont (fonts::mono (juce::jmax (15.0f, 16.0f * s)));
        const auto keys = mixes != nullptr ? juce::String ("Space play/stop   Up/Down row   Left/Right 1 dB   Tab next mix   M or Esc close the mixes")
                        : juce::String ("Space play/stop   Left/Right song   Up/Down part   H Helix   R rec   B blackout   L lock   W rehearsal lights   Shift+W work light")
                              + (session.placeMixer().isSet() ? "   M mixes" : "") + "   Esc leave";
        float x = st.getX();
        const float dotSize = 12.0f * s;
        for (const auto& d : dots)
        {
            auto dot = juce::Rectangle<float> (x, st.getCentreY() - dotSize * 0.5f, dotSize, dotSize);
            if (d.lit) { g.setColour (juce::Colours::white); g.fillEllipse (dot.expanded (3.0f * s)); }
            // fine a filled dot, not in use a hollow one, trouble a warning triangle: not only another colour
            drawStatusMark (g, dot, d.state == 0 ? StatusMark::ok : d.state == 1 ? StatusMark::trouble : StatusMark::off);
            const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), d.name);
            g.setColour (d.state == 1 ? colours::bad : d.state == 2 ? colours::dim : colours::text);
            g.drawText (d.name, juce::Rectangle<float> (x + dotSize + 6.0f * s, st.getY(), w + 4.0f, st.getHeight()), juce::Justification::centredLeft);
            x += dotSize + 6.0f * s + w + 22.0f * s;
        }
        g.setColour (colours::dim);
        if (const float room = st.getRight() - x; room > 200.0f)
            g.drawFittedText (keys, juce::Rectangle<float> (x, st.getY(), room, st.getHeight()).toNearestInt(), juce::Justification::centredRight, 1, 0.6f);
    }
}

void AppStage::resized()
{
    const float s = scale();
    auto px = [s] (float v) { return juce::roundToInt (v * s); };
    auto r = getLocalBounds().reduced (px (16.0f), px (10.0f));

    auto top = r.removeFromTop (px (46.0f));
    exit->setBounds (top.removeFromRight (px (190.0f)).reduced (0, 2));
    top.removeFromRight (px (10.0f));
    lock->setBounds (top.removeFromRight (px (270.0f)).reduced (0, 2));
    top.removeFromRight (px (10.0f));
    rehearsal->setBounds (top.removeFromRight (px (250.0f)).reduced (0, 2));
    if (mixesButton->isVisible())
    {
        top.removeFromRight (px (10.0f));
        mixesButton->setBounds (top.removeFromRight (px (180.0f)).reduced (0, 2));
    }
    top.removeFromRight (px (16.0f));
    topArea = top;
    r.removeFromTop (px (6.0f));
    if (banner.kind != 0)
    {
        // trouble is bigger than a notice: it has to be seen from across the stage
        bannerArea = r.removeFromTop (px (banner.kind == 1 ? 78.0f : 58.0f));
        r.removeFromTop (px (8.0f));
    }
    else
        bannerArea = {};

    statusArea = r.removeFromBottom (px (30.0f));
    limit->setBounds (statusArea.removeFromRight (px (220.0f)).reduced (0, 1));
    statusArea.removeFromRight (px (10.0f));
    r.removeFromBottom (px (6.0f));
    songs->setBounds (r.removeFromRight (juce::jmax (px (300.0f), r.getWidth() * 34 / 100)));
    r.removeFromRight (px (14.0f));

    songArea = r.removeFromTop (juce::jlimit (px (170.0f), px (250.0f), r.getHeight() * 34 / 100));
    r.removeFromTop (px (4.0f));
    thenArea = r.removeFromTop (px (48.0f));
    r.removeFromTop (px (4.0f));
    if (! pads.empty())
    {
        auto row = r.removeFromBottom (juce::jmin (px (74.0f), r.getHeight() / 4));
        padsLabelArea = r.removeFromBottom (px (20.0f));
        const int w = row.getWidth() / juce::jmax (4, (int) pads.size());
        for (auto& p : pads) p->setBounds (row.removeFromLeft (w).reduced (px (3.0f), 0));
        r.removeFromBottom (px (4.0f));
    }
    auto row1 = r.removeFromTop (r.getHeight() * 60 / 100);
    r.removeFromTop (px (8.0f));
    auto row2 = r;
    const int gap = px (4.0f);
    const int w1 = row1.getWidth();
    prevSong->setBounds (row1.removeFromLeft (w1 * 21 / 100).reduced (gap));
    nextSong->setBounds (row1.removeFromRight (w1 * 21 / 100).reduced (gap));
    // PLAY and STOP apart: never the same button in the same place
    stop->setBounds (row1.removeFromRight (row1.getWidth() * 42 / 100).reduced (gap));
    play->setBounds (row1.reduced (gap));
    const int w2 = row2.getWidth() / 6;
    if (mixes != nullptr)
    {
        // over everything but the top row and the dots
        mixes->scale = s;
        mixes->setBounds (getLocalBounds().reduced (px (16.0f), 0).withTop (px (10.0f) + px (46.0f) + px (12.0f)).withBottom (statusArea.getY() - px (6.0f)));
    }
    prevPart->setBounds (row2.removeFromLeft (w2).reduced (gap));
    nextPart->setBounds (row2.removeFromLeft (w2).reduced (gap));
    helix->setBounds (row2.removeFromLeft (w2).reduced (gap));
    rec->setBounds (row2.removeFromLeft (w2).reduced (gap));
    workLight->setBounds (row2.removeFromLeft (w2).reduced (gap));
    panic->setBounds (row2.reduced (gap));
}

//==============================================================================
/** The foot switch: its input, and what each command listens for. */
struct FootSheet final : Sheet, private juce::Timer
{
    struct Row
    {
        juce::Label name, trigger;
        juce::ComboBox pedal;                    // a control change's pedal: on while held, or switching on every press
        juce::TextButton learn { "Learn" }, clear { "None" };
        Control control = Control::PlayStop;
    };

    explicit FootSheet (AppSession& s) : Sheet ("Foot switch", 860, 660), session (s)
    {
        setName ("foot");
        styleBody (intro, "A foot switch or MIDI controller runs the show while your hands are on the guitar: it works on every tab and in Stage mode, "
                          "also while the mouse is locked. Press Learn next to a command, then press the pedal: Hedron takes whatever it sends "
                          "(a control change, a note or a program change), remembers which input it came from and "
                          "sees which kind of pedal it is: one that's on while held, or one that switches on every press (a latching pedal). "
                          "With two pedals, learn Play / stop and Next song first. The same input also plays the lights: flash pads, Master, "
                          "Blackout and Tap, with the numbers on the Lights tab, MIDI.");
        addAndMakeVisible (intro);
        styleSectionLabel (inputLabel, "Input");
        addAndMakeVisible (inputLabel);
        input.setTitle ("Foot switch input");
        input.setTooltip ("The MIDI input the foot switch (or controller) is plugged into. Only this input's messages are commands.");
        input.onChange = [this]
        {
            auto map = session.engine.controlMap();
            const int id = input.getSelectedId();
            map.input = id <= 1 ? juce::String() : inputNames[id - 2];
            session.engine.setControlMap (map);
            load();
        };
        addAndMakeVisible (input);
        status.setFont (fonts::mono (15.0f));
        status.setTitle ("Foot switch status");
        addAndMakeVisible (status);
        usual.setTooltip ("Back to the numbers Hedron's plugin uses in REAPER: CC 24 play / stop, 25 / 26 next / previous song, 27 stop + blackout, 20 / 21 next / previous part.");
        usual.onClick = [this]
        {
            auto map = ControlMap::defaults();
            map.input = session.engine.controlMap().input;
            session.engine.setControlMap (map);
            learning = -1;
            load();
        };
        addAndMakeVisible (usual);

        for (int i = 0; i < kControls; ++i)
        {
            auto row = std::make_unique<Row>();
            row->control = (Control) i;
            styleSectionLabel (row->name, controlName (row->control));
            row->name.setTooltip (controlName (row->control) + ": " + controlHint (row->control) + ".");
            row->trigger.setFont (fonts::mono (15.0f));
            row->trigger.setColour (juce::Label::textColourId, colours::bright);
            row->trigger.setTitle (controlName (row->control) + " listens for");
            row->learn.setTitle ("Learn " + controlName (row->control));
            row->learn.setTooltip ("Then press the pedal (or the pad, or the key of the controller) that should do this.");
            row->clear.setTitle ("No pedal for " + controlName (row->control));
            row->learn.setClickingTogglesState (false);
            row->learn.onClick = [this, i]
            {
                learning = learning == i ? -1 : i;
                steps.clear();
                stepsFrom.clear();
                session.engine.setControlLearning (learning >= 0);
                load();
            };
            row->pedal.addItem ("on while held", 1);
            row->pedal.addItem ("switches on every press", 2);
            row->pedal.setTitle (controlName (row->control) + " pedal");
            row->pedal.setTooltip ("What kind of pedal this is. \"On while held\" sends 127 when you step on it and 0 when you let go: stepping on it is the press. "
                                   "\"Switches on every press\" (a latching pedal) sends 127 on one press and 0 on the next: Hedron takes every change as a press. "
                                   "Learn sees which it is; change it here if the command only comes every second press, or twice.");
            row->pedal.onChange = [this, i, box = &row->pedal]
            {
                auto map = session.engine.controlMap();
                map.triggers[(size_t) i].everyPress = box->getSelectedId() == 2;
                session.engine.setControlMap (map);
            };
            row->clear.onClick = [this, i]
            {
                auto map = session.engine.controlMap();
                map.triggers[(size_t) i] = {};
                session.engine.setControlMap (map);
                load();
            };
            for (juce::Component* c : std::initializer_list<juce::Component*> { &row->name, &row->trigger, &row->pedal, &row->learn, &row->clear }) holder.addAndMakeVisible (*c);
            rows.push_back (std::move (row));
        }
        view.setViewedComponent (&holder, false);
        view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        load();
        startTimer (80);
    }

    ~FootSheet() override { session.engine.setControlLearning (false); }

    void sessionChanged() override { load(); }

    void load()
    {
        const auto map = session.engine.controlMap();
        const auto ins = session.engine.midiInputs();
        // the inputs that are there, and the chosen one also when it isn't
        juce::StringArray names = ins;
        const int at = map.input.isNotEmpty() ? matchMidiDevice (ins, map.input) : -1;
        if (map.input.isNotEmpty() && at < 0) names.add (map.input);
        if (names != inputNames || input.getNumItems() == 0)
        {
            inputNames = names;
            input.clear (juce::dontSendNotification);
            input.addItem ("No foot switch", 1);
            for (int i = 0; i < names.size(); ++i)
                input.addItem (names[i] + (i >= ins.size() ? " (not connected)" : ""), i + 2);
        }
        input.setSelectedId (map.input.isEmpty() ? 1 : (at >= 0 ? at : names.size() - 1) + 2, juce::dontSendNotification);
        for (auto& row : rows)
        {
            const int i = (int) row->control;
            const bool isPad = i >= (int) Control::Pad1;
            const int pad = i - (int) Control::Pad1;
            const auto& pads = session.set().samplePads;
            const bool padThere = isPad && juce::isPositiveAndBelow (pad, (int) pads.size()) && pads[(size_t) pad].file.isNotEmpty();
            if (isPad) styleSectionLabel (row->name, controlName (row->control) + (padThere && pads[(size_t) pad].name.isNotEmpty() ? ": " + pads[(size_t) pad].name : juce::String()));
            const auto& t = map.triggers[(size_t) i];
            row->pedal.setVisible (t.kind == ControlTrigger::Kind::CC && learning != i);
            row->pedal.setSelectedId (t.everyPress ? 2 : 1, juce::dontSendNotification);
            row->trigger.setText (learning == i ? juce::String (steps.empty() ? "press the pedal now..." : "and let go...") : t.kind == ControlTrigger::Kind::None ? juce::String ("no pedal") : t.text(), juce::dontSendNotification);
            // (no input chosen: the numbers do nothing yet, so they don't look set up)
            row->trigger.setColour (juce::Label::textColourId, learning == i ? colours::hot : t.kind == ControlTrigger::Kind::None || map.input.isEmpty() ? colours::dim : colours::bright);
            row->trigger.setTooltip (learning != i && map.input.isEmpty() && t.kind != ControlTrigger::Kind::None
                                         ? juce::String ("Nothing listens for this yet: pick the input first (or press Learn and the pedal: Hedron takes its input).") : juce::String());
            row->learn.setButtonText (learning == i ? "Cancel" : "Learn");
            row->learn.setToggleState (learning == i, juce::dontSendNotification);
            row->clear.setEnabled (t.kind != ControlTrigger::Kind::None);
        }
        updateStatus();
    }

    void updateStatus()
    {
        const auto map = session.engine.controlMap();
        const double seen = session.engine.controlSeenMs();
        const bool there = session.engine.controlInputNow().isNotEmpty();
        const bool active = there && seen > 0.0 && juce::Time::getMillisecondCounterHiRes() - seen < 400.0;
        const auto text = map.input.isEmpty() ? juce::String ("pick the input first (or press Learn, then the pedal)")
                        : ! there ? juce::String ("not connected")
                        : active ? juce::String ("connected: receiving") : juce::String ("connected");
        status.setText (text, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, map.input.isEmpty() ? colours::dim : ! there ? colours::bad : colours::ok);
        const int state = map.input.isEmpty() ? 2 : ! there ? 1 : active ? 3 : 0;
        if (state != dotState) { dotState = state; repaint(); }
    }

    void timerCallback() override
    {
        updateStatus();
        if (learning < 0) return;
        // what the pedals sent since Learn was pressed: the first one that went on (or off: a latching pedal that was
        // on) is the command's; whether it lets go again within a moment says which kind of pedal it is
        juce::StringArray from;
        const auto more = session.engine.takeControlsIn (&from);
        const bool first = steps.empty() && ! more.empty();
        steps.insert (steps.end(), more.begin(), more.end());
        stepsFrom.addArray (from);
        if (first) load();
        const auto learned = learnPedal (steps, juce::Time::getMillisecondCounterHiRes());
        if (! learned.done) return;
        auto map = session.engine.controlMap();
        map.learn ((Control) learning, learned.trigger);
        // the pedal that was pressed is the foot switch from now on
        for (size_t k = 0; k < steps.size(); ++k)
            if (steps[k].what == learned.trigger && (int) k < stepsFrom.size() && stepsFrom[(int) k].isNotEmpty()) { map.input = stepsFrom[(int) k]; break; }
        steps.clear();
        stepsFrom.clear();
        learning = -1;
        session.engine.setControlLearning (false);
        session.engine.setControlMap (map);
        load();
    }

    void paint (juce::Graphics& g) override
    {
        Sheet::paint (g);
        if (dotState == 3) { g.setColour (juce::Colours::white); g.fillEllipse (dot.toFloat().expanded (3.0f)); }
        drawStatusMark (g, dot.toFloat(), dotState == 2 ? StatusMark::off : dotState == 1 ? StatusMark::trouble : StatusMark::ok);
    }

    void layout (juce::Rectangle<int> r) override
    {
        intro.setBounds (r.removeFromTop (112));
        r.removeFromTop (4);
        auto top = r.removeFromTop (30);
        inputLabel.setBounds (top.removeFromLeft (70));
        input.setBounds (top.removeFromLeft (300));
        top.removeFromLeft (14);
        dot = top.removeFromLeft (12).withSizeKeepingCentre (12, 12);
        top.removeFromLeft (8);
        status.setBounds (top);
        r.removeFromTop (10);
        usual.setBounds (r.removeFromBottom (30).removeFromLeft (230));
        r.removeFromBottom (8);
        view.setBounds (r);
        const int rowH = 32, w = r.getWidth() - 12;
        holder.setSize (w, rowH * (int) rows.size());
        int y = 0;
        for (auto& row : rows)
        {
            auto line = juce::Rectangle<int> (0, y, w, rowH).reduced (0, 2);
            row->name.setBounds (line.removeFromLeft (250));
            row->clear.setBounds (line.removeFromRight (70));
            line.removeFromRight (6);
            row->learn.setBounds (line.removeFromRight (90));
            line.removeFromRight (10);
            row->pedal.setBounds (line.removeFromRight (190));
            line.removeFromRight (8);
            row->trigger.setBounds (line);
            y += rowH;
        }
    }

    AppSession& session;
    juce::Label intro, inputLabel, status;
    juce::ComboBox input;
    juce::StringArray inputNames;
    juce::TextButton usual { "Back to the usual numbers" };
    juce::Viewport view;
    juce::Component holder;
    std::vector<std::unique_ptr<Row>> rows;
    juce::Rectangle<int> dot;
    int learning = -1, dotState = -1;
    std::vector<LearnStep> steps;                // what arrived since Learn was pressed
    juce::StringArray stepsFrom;
};

std::unique_ptr<Sheet> makeFootSheet (AppSession& s) { return std::make_unique<FootSheet> (s); }

} // namespace sl::app
