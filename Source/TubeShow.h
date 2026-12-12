#pragma once

#include "TubePages.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "LookPreview.h"

#include <map>

namespace sl::tube
{

/** The Show page: where the light show is run and made, song by song.

    On the left the setlist and the parts of the song that is on (a click goes there); in the middle the stage as the
    lights have it (a click picks lights, a drag around several picks them all) and the flash pads; on the right one
    pane with three faces: Song (the song's name and colors, the part's name, fades and place), Channels (the picked
    lights' channels in the look that is on) and Library (the looks: a click puts one on, its menu adds it as a part).

    The page is in three files: TubeShow.cpp (the layout, the setlist, the parts, the stage, the pads),
    TubeShowEdit.cpp (the Song and Channels panes) and TubeShowLooks.cpp (the Library, and the sheets for a look, a
    flash pad and a song's own colors). */
class ShowPage final : public Page
{
public:
    explicit ShowPage (Frontend&);

    void draw (Ui&, int x, int y, int w, int h) override;
    bool keyPressed (const juce::KeyPress&) override;

    //==============================================================================
    // what the page shows and edits, worked out at the start of every frame
    int song = -1;          // the light show's song (Show::songs) of the song the set is in, or a leftover one picked
    int part = -1;          // the part of it the lights are on (the processor's current part), -1: none
    int numParts = 0;
    int lastPart = -1, lastPartSong = -1;   // the part it was on last (a look picked in the Library leaves the parts)
    int active = 0;         // the look that is on

    //==============================================================================
    // the lights picked in the stage view (indices into Show::fixtures, sorted)
    std::vector<int> selection;
    void select (std::vector<int>);
    bool isSelected (int i) const { return std::find (selection.begin(), selection.end(), i) != selection.end(); }
    void toggle (int i);
    juce::String selectionText();   // "Par 1", "3 lights: Par 1, Par 2...", "" for none

    // the channels picked in the Channels pane (channel indices of the first picked light's type)
    std::vector<int> rows;
    int anchorRow = -1, rowsType = -1;

    //==============================================================================
    // the library: which page of looks is shown
    int bank = 0, mood = 0;
    bool userLibrary = false, starterLibrary = false, libraryPicked = false, factoryUnlocked = false;
    int shownActive = -2;
    std::unique_ptr<Preset> clipboard;
    bool isLocked (int preset) const { return ! isUserPreset (preset) && ! factoryUnlocked; }
    int padIndex (int i) const;          // the look on the library's row i
    void showSet (bool user) { userLibrary = user; starterLibrary = false; libraryPicked = true; }
    void showStarter() { starterLibrary = true; libraryPicked = true; }
    /** Copies a look into the first empty slot of My looks and puts it on; returns the slot (-1: My looks are full). */
    int copyToMyLooks (int preset);
    void lookMenu (Ui&, int preset, int x, int y);

    //==============================================================================
    // edits (as the classic Show tab makes them)
    void addPart (int preset);
    void movePart (int delta);
    void removePart();
    void editPart (std::function<void (SongPart&)>);
    void renamePart (const juce::String&);
    void renameSong (const juce::String&);
    void padMenu (Ui&, int pad, int x, int y);

    enum Side { sideSong, sideChannels, sideLibrary };
    int side = sideChannels;

private:
    void setlist (Ui&, int x, int y, int w, int h);
    void partList (Ui&, int x, int y, int w, int h);
    void steps (Ui&, const Box&);
    void stageView (Ui&, int x, int y, int w, int h);
    void flashPads (Ui&, int x, int y, int w, int h);
    void sidePane (Ui&, int x, int y, int w, int h);
    void songSide (Ui&, const Box&);
    void channelSide (Ui&, const Box&);
    void librarySide (Ui&, const Box&);

    int padPage = 0;
    // the stage view's pointer: a light held (and maybe dragged), or a frame drawn around several
    int heldLight = -1;
    bool narrowOnUp = false, dragged = false, banding = false;
    int bandX0 = 0, bandY0 = 0, bandX1 = 0, bandY1 = 0, lastX = 0, lastY = 0;
    std::vector<int> bandBase;
    // the library's previews, worked out once per look and rig
    struct Preview { uint64_t key = 0; bool valid = false; LookPreview preview; bool nothing = false; juce::String note; int moods = 0; };
    std::map<int, Preview> previews;
    const Preview& previewOf (int preset);
};

std::unique_ptr<Sheet> makeLookSheet (ShowPage&, Frontend&, int preset);
std::unique_ptr<Sheet> makePadSheet (ShowPage&, Frontend&, int pad);
std::unique_ptr<Sheet> makePaletteSheet (Frontend&, int song);

/** A look's color as the screen shows it ("red", "#FF8C00", "#RRGGBBWW"). */
Px lookColourPx (const Palette&, const juce::String& colour);

}
