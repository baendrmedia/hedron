#pragma once

#include "AppSession.h"
#include "UiCommon.h"

namespace sl::app
{

/** A panel over the Set tab for one job (the setup steps, the gig check, a pad's settings): the tab dims behind it,
    Close or Esc puts it away. */
class Sheet : public juce::Component
{
public:
    Sheet (const juce::String& title, int width, int height);

    std::function<void()> onClose;
    /** The sheet asks the Set tab for something else: "setup", "gig", "layout", "find", "play". */
    std::function<void (const juce::String&)> onAction;
    /** The session changed (another interface, a MIDI device plugged in, the set). */
    virtual void sessionChanged() {}
    juce::String titleText() const { return title.getText(); }
    /** Setup: the step it is on (to come back to it after another sheet was shown over it); -1 for other sheets. */
    virtual int resumeStep() const { return -1; }

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override {}

protected:
    virtual void layout (juce::Rectangle<int> content) = 0;
    void close() { if (onClose) onClose(); }
    void act (const juce::String& what) { if (onAction) onAction (what); }
    juce::Rectangle<int> panel;
    juce::Label title;
    juce::TextButton closeButton { "Close" };
    int wantW, wantH, closeWidth = 80;
};

/** Text for a sheet or the page: body text that wraps. */
void styleBody (juce::Label&, const juce::String& text, bool dim = false);

/** An output picker: Off, the interface's outputs under the user's names, and what's chosen now if it isn't one of
    them. */
void fillOutputPicker (juce::ComboBox&, const OutputNames&, int numChannels, const std::vector<TrackOutput>& current);
/** What the picker says after the user changed it; nothing when they left it as it was. */
std::optional<std::vector<TrackOutput>> pickedOutputs (const juce::ComboBox&, const OutputNames&, int numChannels);

/** Which of Setup's five steps have nothing open any more (the tube's Setup marks them too). */
std::array<bool, 5> setupStepsDone (AppSession&);
/** step < 0: the first step that still has something open. */
std::unique_ptr<Sheet> makeSetupSheet (AppSession&, int step);
/** A new song from audio files (request.toSong < 0) or more files for a song: what each file is, and for a new song
    its name, tempo, time signature and count-in. */
std::unique_ptr<Sheet> makeNewSongSheet (AppSession&, const AppSession::SongRequest&);
/** A song's settings: name, tempo and time signature at its start, tempo changes inside it, count-in, its tracks. */
std::unique_ptr<Sheet> makeSongSheet (AppSession&, int song);
/** A song's own level per track, and Match loudness (SongLevels.h). */
std::unique_ptr<Sheet> makeSongLevelsSheet (AppSession&, int song);
/** What came over from REAPER, with each track's role to confirm. */
std::unique_ptr<Sheet> makeReportSheet (AppSession&);
/** Set > Save as a REAPER project...: the place whose outputs, what doesn't go over, where; then the report. */
std::unique_ptr<Sheet> makeRppExportSheet (AppSession&);
/** Asks for a name and adds a MIDI track for a device (a Helix, an amp); then (track index). */
void askForDeviceTrack (AppSession&, std::function<void (int)> then);
/** The places as a menu at a button; picked: called with the place's name instead of choosing it. */
void showPlaceMenu (AppSession&, juce::Component& target, std::function<void (const juce::String&)> picked = {});
std::unique_ptr<Sheet> makeGigSheet (AppSession&, bool beforePlay);
std::unique_ptr<Sheet> makeLayoutSheet (AppSession&);
std::unique_ptr<Sheet> makePadSheet (AppSession&, int pad);
/** The drums played live from a trigger module: which note plays which, its sound, where it goes (DrumSheet.cpp). */
std::unique_ptr<Sheet> makeDrumSheet (AppSession&);
std::unique_ptr<Sheet> makeMidiSheet (AppSession&, int track, int song);
std::unique_ptr<Sheet> makeTextSheet (const juce::String& title, const juce::String& text);
/** REC's setup for the place in use (page "record": the inputs with meters, tick and name, Check levels, the folder,
    the whole rehearsal), the recordings ("takes") and a take's files as drum stems ("drums": the last take). */
std::unique_ptr<Sheet> makeRecordSheet (AppSession&, const juce::String& page);

} // namespace sl::app
