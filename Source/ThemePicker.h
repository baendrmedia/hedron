#pragma once

#include "UiCommon.h"

namespace sl::ui
{

/** The app's very first start: which look? Two pictures, one per theme, each drawn in its own colours and letters; a
    click puts the whole window in that theme straight away (it's what is behind this), Start keeps it. */
class ThemePicker : public juce::Component
{
public:
    ThemePicker()
    {
        setTitle ("How should Hedron look?");
        for (auto* c : { &terminal, &plain })
        {
            c->onClick = [this, c] { if (themeRef() != c->theme && onPick) onPick (c->theme); };
            addAndMakeVisible (*c);
        }
        start.onClick = [this] { if (onDone) onDone(); };
        addAndMakeVisible (start);
        setWantsKeyboardFocus (true);
        themeChanged();
    }

    std::function<void (Theme)> onPick;
    std::function<void()> onDone;

    /** The theme is another one now: in its colours. */
    void themeChanged()
    {
        start.setColour (juce::TextButton::buttonColourId, colours::accent);
        start.setColour (juce::TextButton::textColourOffId, colours::ink);
        for (auto* c : { &terminal, &plain }) c->setToggleState (c->theme == themeRef(), juce::dontSendNotification);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::bg);
        paintPanel (g, box());
        auto r = box().reduced (28, 22);
        g.setColour (colours::bright);
        g.setFont (fonts::display (34.0f));
        g.drawText ("How should Hedron look?", r.removeFromTop (40), juce::Justification::centredLeft);
        g.setColour (colours::text);
        g.setFont (fonts::mono (16.0f));
        g.drawText ("Click one to try it. Both work the same.", r.removeFromTop (26), juce::Justification::centredLeft);
        auto foot = r.removeFromBottom (44);
        foot.removeFromRight (170);
        g.setColour (colours::dim);
        g.setFont (fonts::mono (14.0f));
        g.drawFittedText ("You can change it any time: the round button at the top right. Bigger text: the Help tab.", foot, juce::Justification::centredLeft, 2);
    }

    void resized() override
    {
        auto r = box().reduced (28, 22);
        r.removeFromTop (40 + 26 + 14);
        auto foot = r.removeFromBottom (44);
        start.setBounds (foot.removeFromRight (150).reduced (0, 2));
        r.removeFromBottom (16);
        const int w = (r.getWidth() - 20) / 2;
        terminal.setBounds (r.removeFromLeft (w));
        plain.setBounds (r.removeFromRight (w));
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::returnKey) { if (onDone) onDone(); }
        else if (k == juce::KeyPress::leftKey && isPlain()) { if (onPick) onPick (Theme::Terminal); }
        else if (k == juce::KeyPress::rightKey && ! isPlain()) { if (onPick) onPick (Theme::Plain); }
        return true;   // (nothing behind it has keys yet)
    }

private:
    juce::Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (juce::jmin (860, getWidth() - 40), juce::jmin (500, getHeight() - 40)); }

    /** A theme as a picture: a bit of Hedron, drawn with that theme's colours and letters. */
    struct Card : juce::Button
    {
        Card (Theme t, const juce::String& says) : juce::Button (themeName (t)), theme (t), about (says)
        {
            setTitle (themeName (t) + " theme");
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool over, bool) override
        {
            auto r = getLocalBounds();
            const bool on = getToggleState();
            g.setColour (on ? colours::accent : over ? colours::text : colours::outline);
            g.drawRect (r, on ? 3 : 1);
            auto words = r.reduced (14, 8).removeFromBottom (66);
            const auto picture = r.reduced (10).withTrimmedBottom (72);

            // (both themes' names in the theme in use, so they're equally easy to read; on: said by a tick too)
            g.setColour (on ? colours::bright : colours::text);
            g.setFont (fonts::mono (20.0f));
            g.drawText (themeName (theme) + (on ? "  (this one)" : ""), words.removeFromTop (28), juce::Justification::centredLeft);
            g.setColour (colours::dim);
            g.setFont (fonts::mono (15.0f));
            g.drawFittedText (about, words, juce::Justification::topLeft, 2);

            const auto now = themeRef();
            applyTheme (theme);
            paintPicture (g, picture);
            applyTheme (now);
        }

        static void paintPicture (juce::Graphics& g, juce::Rectangle<int> area)
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (area);
            g.setColour (colours::bg);
            g.fillRect (area);
            auto r = area.reduced (14, 10);
            g.setFont (fonts::display (30.0f));
            drawGlowText (g, "SETLIST", r.removeFromTop (34).toFloat(), juce::Justification::centredLeft, colours::dim);
            const char* songs[][2] = { { "1  Opener", "3:12" }, { "2  Second song", "4:05" }, { "3  Last song", "5:40" } };
            for (int i = 0; i < 3; ++i)
            {
                auto row = r.removeFromTop (26);
                if (i == 1) { g.setColour (colours::panelHi); g.fillRect (row); }
                g.setFont (fonts::mono (16.0f));
                g.setColour (i == 1 ? colours::bright : colours::text);
                g.drawText (songs[i][0], row.reduced (6, 0), juce::Justification::centredLeft);
                g.setColour (colours::dim);
                g.drawText (songs[i][1], row.reduced (6, 0), juce::Justification::centredRight);
            }
            r.removeFromTop (10);
            auto line = r.removeFromTop (34);
            auto play = line.removeFromLeft (92).toFloat();
            g.setColour (colours::running);
            g.fillRect (play);
            g.setColour (colours::ink);
            g.setFont (fonts::display (24.0f));
            g.drawText ("PLAY", play, juce::Justification::centred);
            line.removeFromLeft (10);
            auto stop = line.removeFromLeft (92).toFloat();
            drawGlowRect (g, stop, colours::text);
            g.setColour (colours::text);
            g.drawText ("STOP", stop, juce::Justification::centred);
            if (! isPlain())
            {
                g.setColour (juce::Colours::black.withAlpha (0.28f));   // the scanlines
                for (int y = area.getY(); y < area.getBottom(); y += 3) g.fillRect (area.getX(), y, area.getWidth(), 1);
            }
        }

        Theme theme;
        juce::String about;
    };

    Card terminal { Theme::Terminal, "Amber on black, like an old computer." };
    Card plain { Theme::Plain, "Clear letters, no effects. Easier to read." };
    juce::TextButton start { "Start" };
};

} // namespace sl::ui
