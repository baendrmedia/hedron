#include "StageMode.h"
#include "HostText.h"

namespace sl::ui
{

using Cmd = HedronProcessor::StageCommand;

void BigButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground (g, *this, findColour (getToggleState() ? buttonOnColourId : buttonColourId), highlighted, down);

    auto r = getLocalBounds().toFloat().reduced (10.0f, 6.0f);
    auto col = findColour (getToggleState() ? textColourOnId : textColourOffId);
    if (! isEnabled()) col = col.withMultipliedAlpha (0.35f);

    auto sub = subText.isNotEmpty() ? r.removeFromBottom (juce::jmin (22.0f, r.getHeight() * 0.25f)) : juce::Rectangle<float>();
    float size = juce::jlimit (16.0f, 54.0f, r.getHeight() * 0.55f);
    while (size > 14.0f && juce::GlyphArrangement::getStringWidth (fonts::display (size), getButtonText()) > r.getWidth())
        size -= 1.0f;
    g.setFont (fonts::display (size));
    drawGlowText (g, getButtonText(), r, juce::Justification::centred, col, 1, isEnabled(), 1.2f);
    if (! sub.isEmpty())
    {
        g.setFont (fonts::mono (14.0f));
        g.setColour (col.withMultipliedAlpha (0.7f));
        g.drawFittedText (subText, sub.toNearestInt(), juce::Justification::centred, 1);
    }
}

//==============================================================================
StageMode::StageMode (HedronProcessor& p) : processor (p)
{
    setWantsKeyboardFocus (true);
    setTitle ("Stage mode");

    prevSong.onClick = [this] { if (! locked) processor.stage (Cmd::PrevSong); };
    nextSong.onClick = [this] { if (! locked) processor.stage (Cmd::NextSong); };
    playStop.onClick = [this] { if (! locked) processor.stage (Cmd::PlayStop); };
    // the same step as the Show tab's PREV/NEXT and the foot switch: stays on the first/last part at the ends
    prevPart.onClick = [this] { if (! locked) processor.stageStepPart (-1); };
    nextPart.onClick = [this] { if (! locked) processor.stageStepPart (+1); };
    panic.onClick = [this]
    {
        if (locked) return;
        // a second press lifts the blackout
        auto* bo = processor.params.getParameter (HedronProcessor::paramBlackout);
        if (bo != nullptr && bo->getValue() >= 0.5f) bo->setValueNotifyingHost (0.0f);
        else processor.stage (Cmd::Panic);
    };
    playStop.setColour (juce::TextButton::buttonColourId, colours::accent);
    playStop.setColour (juce::TextButton::textColourOffId, colours::ink);
    panic.setColour (juce::TextButton::textColourOffId, colours::bad);
    for (auto* b : { &prevSong, &playStop, &nextSong, &prevPart, &nextPart, &panic })
        addAndMakeVisible (b);

    lockButton.setTooltip ("Locked: the buttons ignore clicks (the foot switch still works). Hold for a second to unlock.");
    lockButton.addMouseListener (this, false);
    lockButton.onClick = [this]
    {
        // letting go after the hold that unlocked is a click too: it mustn't lock again
        if (unlockedByHold) { unlockedByHold = false; return; }
        if (! locked) setLocked (true);
    };
    exitButton.onClick = [this] { if (! locked && onExit) onExit(); };
    recordButton.setTooltip (forHost ("Record the gig: PLAY also records every armed track in REAPER (e.g. each channel of the mixer), "
                             "one new take per song. Arm the tracks in REAPER first."));
    recordButton.setColour (juce::TextButton::buttonOnColourId, colours::bad);
    recordButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    recordButton.onClick = [this]
    {
        if (locked || processor.isHostPlaying()) return;   // not in the middle of a song
        processor.setStageRecording (! processor.isStageRecording());
        refresh();
    };
    addAndMakeVisible (recordButton);
    recordButton.setVisible (! runningAsApp());   // (it records REAPER's armed tracks: nothing to record in the app)
    addAndMakeVisible (lockButton);
    addAndMakeVisible (exitButton);

    startTimerHz (15);
    refresh();
}

void StageMode::setLocked (bool l)
{
    locked = l;
    lockButton.setButtonText (locked ? "Locked (hold to unlock)" : "Lock");
    lockButton.setToggleState (locked, juce::dontSendNotification);
    for (auto* b : { &prevSong, &playStop, &nextSong, &prevPart, &nextPart, &panic })
        b->setAlpha (locked ? 0.55f : 1.0f);
    exitButton.setEnabled (! locked);
    recordButton.setEnabled (! locked);
    repaint();
}

void StageMode::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent == &lockButton) unlockedByHold = false;
    if (e.eventComponent == &lockButton && locked)
        unlockHeldSince = juce::Time::getMillisecondCounterHiRes();
    else if (e.eventComponent == this && ! locked)
    {
        const int row = songRowAt (e.getPosition());
        if (row >= 0) processor.stageGoToSong (row);
    }
}

void StageMode::mouseUp (const juce::MouseEvent& e)
{
    if (e.eventComponent == &lockButton) unlockHeldSince = 0.0;
}

bool StageMode::keyPressed (const juce::KeyPress& k)
{
    if (locked) return true;   // swallow keys while locked
    if (k == juce::KeyPress::spaceKey)      { processor.stage (Cmd::PlayStop); return true; }
    if (k == juce::KeyPress::rightKey)      { processor.stage (Cmd::NextSong); return true; }
    if (k == juce::KeyPress::leftKey)       { processor.stage (Cmd::PrevSong); return true; }
    if (k == juce::KeyPress::downKey)       { nextPart.onClick(); return true; }
    if (k == juce::KeyPress::upKey)         { prevPart.onClick(); return true; }
    if (k == juce::KeyPress::escapeKey && onExit) { onExit(); return true; }
    return false;
}

void StageMode::timerCallback()
{
    if (unlockHeldSince > 0.0 && juce::Time::getMillisecondCounterHiRes() - unlockHeldSince > 1000.0)
    {
        unlockHeldSince = 0.0;
        unlockedByHold = true;
        setLocked (false);
    }
    refresh();
}

void StageMode::refresh()
{
    const int song = processor.getShownSong(), part = processor.getShownPart();   // with what you hear
    const bool playing = processor.isHostPlaying();
    auto* bo = processor.params.getParameter (HedronProcessor::paramBlackout);
    const bool blackout = bo != nullptr && bo->getValue() >= 0.5f;
    const auto warning = processor.getStageWarning();
    const bool recordOn = processor.isStageRecording(), recording = processor.isHostRecording();

    if (playing != shownPlaying || recordOn != shownRecordOn || shownSong == -2)
    {
        playStop.setButtonText (playing ? "STOP" : recordOn ? "PLAY + REC" : "PLAY");
        playStop.setSubText (playing ? (recording ? "recording: stop ends the take" : "space / foot switch")
                                     : recordOn ? "plays and records the armed tracks" : "plays from the song's start");
        playStop.setColour (juce::TextButton::buttonColourId, recordOn && ! playing ? colours::bad : colours::accent);
        playStop.setColour (juce::TextButton::textColourOffId, recordOn && ! playing ? juce::Colours::white : colours::ink);
        recordButton.setButtonText (recordOn ? "Record: ON" : "Record: off");
        recordButton.setToggleState (recordOn, juce::dontSendNotification);
        recordButton.setEnabled (! locked && ! playing);
    }
    if (blackout != shownBlackout || shownSong == -2)
    {
        panic.setButtonText (blackout ? "LIGHTS BACK ON" : "STOP + BLACKOUT");
        panic.setToggleState (blackout, juce::dontSendNotification);
    }
    if (song != shownSong || part != shownPart || playing != shownPlaying || blackout != shownBlackout || warning != shownWarning
        || recordOn != shownRecordOn || recording != shownRecording)
    {
        shownSong = song; shownPart = part; shownPlaying = playing; shownBlackout = blackout; shownWarning = warning;
        shownRecordOn = recordOn; shownRecording = recording;
        const int songs = processor.readShow ([] (const Show& s) { return (int) s.songs.size(); });
        prevSong.setEnabled (song > 0);
        nextSong.setEnabled (song + 1 < songs);
        repaint();
    }
}

int StageMode::songRowAt (juce::Point<int> p) const
{
    if (! setlistArea.contains (p)) return -1;
    const int n = processor.readShow ([] (const Show& s) { return (int) s.songs.size(); });
    const int rowH = juce::jlimit (36, 64, (setlistArea.getHeight() - 30) / juce::jmax (1, n));
    const int row = (p.y - setlistArea.getY() - 30) / rowH;
    return juce::isPositiveAndBelow (row, n) ? row : -1;
}

void StageMode::paint (juce::Graphics& g)
{
    // its own background: nothing of the editing tabs underneath may show through
    if (isGlass())
    {
        juce::ColourGradient grad (juce::Colour (0xff0a0b10), 0.0f, 0.0f, juce::Colour (0xff06070a), 0.0f, (float) getHeight(), false);
        g.setGradientFill (grad);
        g.fillAll();
    }
    else
        g.fillAll (colours::bg);

    struct Info { juce::String song, part, nextPartText; int songNo = 0, parts = 0; std::vector<juce::String> setlist; };
    const int song = processor.getShownSong(), part = processor.getShownPart();   // with what you hear
    const auto info = processor.readShow ([&] (const Show& s)
    {
        Info in;
        for (auto& sg : s.songs) in.setlist.push_back (sg.name);
        if (juce::isPositiveAndBelow (song, (int) s.songs.size()))
        {
            auto& sg = s.songs[(size_t) song];
            in.song = sg.name;
            in.songNo = song + 1;
            in.parts = (int) sg.parts.size();
            if (juce::isPositiveAndBelow (part, in.parts)) in.part = sg.parts[(size_t) part].label;
            if (juce::isPositiveAndBelow (part + 1, in.parts)) in.nextPartText = sg.parts[(size_t) part + 1].label;
        }
        return in;
    });

    // the song and where we are in it
    paintPanel (g, songArea);
    auto a = songArea.reduced (24, 16).toFloat();
    g.setFont (fonts::mono (16.0f));
    g.setColour (colours::dim);
    g.drawText ("SONG " + juce::String (info.songNo) + " OF " + juce::String ((int) info.setlist.size()), a.removeFromTop (22.0f), juce::Justification::centredLeft);
    g.setFont (fonts::display (isGlass() ? 84.0f : 64.0f));
    drawGlowText (g, info.song.isNotEmpty() ? info.song : juce::String ("(no song)"), a.removeFromTop (isGlass() ? 64.0f : 60.0f),
                  juce::Justification::centredLeft, colours::bright, 1, true, 1.5f);
    a.removeFromTop (6.0f);
    g.setFont (fonts::display (isGlass() ? 46.0f : 38.0f));
    const auto partText = part >= 0 ? "Part " + juce::String (part + 1) + " / " + juce::String (info.parts) + ":  " + info.part
                                    : juce::String ("Library look (not a song part)");
    drawGlowText (g, partText, a.removeFromTop (40.0f), juce::Justification::centredLeft, colours::text, 1, true);
    g.setFont (fonts::mono (18.0f));
    g.setColour (colours::dim);
    g.drawText (info.nextPartText.isNotEmpty() ? "next: " + info.nextPartText : juce::String ("last part"),
                a.removeFromTop (26.0f), juce::Justification::centredLeft);

    // playing / stopped and the tempo, top right of the song panel
    {
        auto st = songArea.reduced (24, 18).removeFromTop (34).removeFromRight (220).toFloat();
        const bool playing = processor.isHostPlaying(), recording = processor.isHostRecording();
        fillPad (g, st, recording ? colours::bad : playing ? colours::ok.withAlpha (0.9f) : colours::panelHi);
        g.setColour (recording ? juce::Colours::white : playing ? colours::ink : colours::text);
        g.setFont (fonts::mono (18.0f));
        g.drawText ((recording ? "RECORDING  " : playing ? "PLAYING  " : "STOPPED  ") + juce::String (processor.getEngine().getBpm(), 1) + " BPM",
                    st, juce::Justification::centred);
    }

    // the setlist, tap a song to go there
    paintPanel (g, setlistArea);
    auto sl = setlistArea.reduced (14, 10);
    g.setFont (fonts::mono (14.0f));
    g.setColour (colours::dim);
    g.drawText (runningAsApp() ? (locked ? "SONGS (locked)" : "SONGS: tap a song to go there") : (locked ? "SETLIST (locked)" : "SETLIST: tap a song to go there"), sl.removeFromTop (20), juce::Justification::centredLeft);
    sl.removeFromTop (6);
    const int n = (int) info.setlist.size();
    const int rowH = juce::jlimit (36, 64, (setlistArea.getHeight() - 30) / juce::jmax (1, n));
    for (int i = 0; i < n; ++i)
    {
        auto row = juce::Rectangle<int> (sl.getX(), setlistArea.getY() + 30 + i * rowH, sl.getWidth(), rowH).reduced (0, 3).toFloat();
        const bool cur = i == song;
        fillPad (g, row, cur ? colours::accent : colours::panelHi.withAlpha (0.6f));
        g.setColour (cur ? colours::ink : colours::text);
        g.setFont (fonts::display (juce::jmin (34.0f, (float) rowH * 0.62f)));
        g.drawFittedText (juce::String (i + 1) + "  " + info.setlist[(size_t) i], row.reduced (14.0f, 0.0f).toNearestInt(),
                          juce::Justification::centredLeft, 1, 0.8f);
    }

    // status line: how it's wired, and any problem
    const auto mi = processor.readShow ([] (const Show& s) { return s.midiIn; });
    auto warning = processor.getStageWarning();
    g.setFont (fonts::mono (14.0f));
    g.setColour (warning.isNotEmpty() ? colours::bad : colours::dim);
    const auto foot = "Foot switch: CC " + juce::String (mi.stagePlayCC) + " play/stop, " + juce::String (mi.stageNextSongCC) + "/"
                    + juce::String (mi.stagePrevSongCC) + " next/previous song, " + juce::String (mi.nextCC) + "/" + juce::String (mi.prevCC)
                    + " next/previous part, " + juce::String (mi.stagePanicCC) + " stop + blackout.   Keys: space, arrows.";
    g.drawFittedText (warning.isNotEmpty() ? warning
                                           : (runningAsApp() ? juce::String() : mi.oscPort > 0 ? "REAPER remote: OSC port " + juce::String (mi.oscPort) + ".   " : juce::String ("REAPER remote: off (MIDI tab).   ")) + foot,
                      statusArea, juce::Justification::centredLeft, 2);
}

void StageMode::resized()
{
    auto r = getLocalBounds().reduced (16, 12);
    auto top = r.removeFromTop (40);
    exitButton.setBounds (top.removeFromRight (180).reduced (0, 4));
    top.removeFromRight (10);
    lockButton.setBounds (top.removeFromRight (230).reduced (0, 4));
    top.removeFromRight (10);
    recordButton.setBounds (top.removeFromRight (160).reduced (0, 4));
    r.removeFromTop (8);

    statusArea = r.removeFromBottom (40);
    r.removeFromBottom (8);
    setlistArea = r.removeFromRight (juce::jmax (300, r.getWidth() / 3));
    r.removeFromRight (16);

    songArea = r.removeFromTop (juce::jmin (230, r.getHeight() / 3));
    r.removeFromTop (16);
    auto row1 = r.removeFromTop (r.getHeight() * 55 / 100);
    r.removeFromTop (12);
    auto row2 = r;
    const int w1 = row1.getWidth();
    prevSong.setBounds (row1.removeFromLeft (w1 / 4).reduced (6));
    nextSong.setBounds (row1.removeFromRight (w1 / 4).reduced (6));
    playStop.setBounds (row1.reduced (6));
    const int w2 = row2.getWidth();
    prevPart.setBounds (row2.removeFromLeft (w2 / 4).reduced (6));
    nextPart.setBounds (row2.removeFromLeft (w2 / 3).reduced (6));
    panic.setBounds (row2.reduced (6));
}

} // namespace sl::ui
