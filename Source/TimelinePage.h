#pragma once

#include <map>
#include <set>

#include "UiCommon.h"
#include "Timeline.h"
#include "Visualizer.h"
#include "AutoLook.h"
#include "AppLogic.h"

namespace sl::ui
{

/** The song drawn the way the lights see it: a lane of parts (coloured by their look) and a row per flash pad,
    over REAPER's bars and beats, following REAPER's playhead. Read from the MIDI items on Hedron's track through
    REAPER's API. Step 1: it only shows; a click moves REAPER's cursor. */
class TimelineView : public juce::Component, public juce::TooltipClient, private juce::ChangeListener
{
public:
    explicit TimelineView (HedronProcessor&);
    ~TimelineView() override;

    /** New data from REAPER (or the show changed). */
    void setData (TimelineData, TimelineLanes, std::vector<juce::Colour> partColours);
    void setPadInfo (std::array<juce::String, kNumFlashes> names, std::array<juce::Colour, kNumFlashes> colours,
                     std::array<bool, kNumFlashes> defined, std::array<bool, kNumFlashes> bump);
    void setTransport (double playhead, double editCursor, bool playing);
    /** REAPER's time selection (end <= start: none), drawn over the timeline. */
    void setTimeSelection (double start, double end);
    /** The view sets REAPER's time selection: I / O keys, dragging along the ruler. */
    std::function<void (double start, double end)> onSetTimeSelection;
    /** H: Flashes from the drums again, with the last settings (the page does it). */
    std::function<void()> onDrumFlashesAgain;

    bool follow = true;
    /** Which pads have rows: "" every pad with a look, "*used" the ones the set uses, else one group's name. */
    juce::String padFilter;
    void setPadGroups (std::vector<PadGroup> g) { groups = std::move (g); clampScroll(); repaint(); }
    const std::vector<PadGroup>& getPadGroups() const { return groups; }

    enum class Tool { Select, Draw, Paint, Erase };
    void setTool (Tool);
    Tool getTool() const { return tool; }
    static juce::String toolHint (Tool);
    std::function<void()> onToolChanged, onEdited;
    std::function<void (const juce::String&)> onMessage;
    /** How notes are written: the first pad's note, the MIDI channel (0-15) and which pads latch (for the preview). */
    void setNoteInfo (int flashFirstNote, int midiChannel, std::array<bool, kNumFlashes> latch);
    /** Pads whose hits last until the next downbeat (Flash::toDownbeat). */
    void setPadDownbeats (std::array<bool, kNumFlashes> d) { padDownbeat = d; }
    const std::array<bool, kNumFlashes>& getPadDownbeats() const { return padDownbeat; }
    /** Hedron's own undo of timeline edits (REAPER keeps none for them). */
    void undo();
    void redo();
    /** Linked repeats: edits in a part happen in every other time the part comes in the song too. */
    bool linkRepeats = false;
    /** The Paint tool's pattern (index into hitPatterns(), 0 = every grid step). */
    int paintPattern = 0;
    /** Mark mode: 1-5 drop a part marker with that energy (the page does it). */
    bool markMode = false;
    std::function<void (int energy)> onMark;
    /** Mark mode, a letter: the song's part with that letter (A = the first one marked) again. False if none. */
    std::function<bool (int index)> onMarkAgain;
    /** A part added where the song has none yet (empty parts lane): the page makes the song's parts from its
        markers plus this one. */
    std::function<void (double t, const juce::String& words)> onAddPart;
    /** Copies the selected hits into every other time their part comes in the song. */
    void copySelectionToRepeats();
    /** Recording: a pad name pressed or let go (the page keeps the take). */
    std::function<void (int pad, bool on)> onPadPlayed;
    bool recording = false;
    /** The take so far, drawn see-through. */
    void setTakeGhost (std::vector<PadHit> hits) { takeGhost = std::move (hits); repaint(); }
    double recordGrid() const { return gridQN > 0.0 ? gridQN : (gridQN < 0.0 ? 0.25 : std::min (0.25, std::max (0.0625, effectiveGrid()))); }
    void commitTake (const std::vector<PadHit>& hits);
    /** The part block at a time (for loop part). */
    const PartBlock* partBlockAtTime (double t) const { return partAt (t); }
    double getPlayhead() const { return playhead; }
    double getEditCursor() const { return editCursor; }
    bool isPlaying() const { return playing; }

    /** The selection commands, also on buttons (REAPER keeps Delete and Cmd shortcuts for itself). */
    void deleteSelection();
    void repeatSelection();
    /** Every other selected hit (2nd, 4th, ... in time) one row down, so a run alternates between two pads. */
    void alternateSelection();
    void copySelection();
    void pasteAtCursor();
    bool hasSelection() const { return ! selection.empty(); }
    bool hasClipboard() const { return ! clipboard.empty(); }
    std::function<void()> onFollowChanged, onRowHeightChanged;

    void zoom (double factor, float aroundX = -1.0f);
    /** Taller or shorter pad rows (the other direction of zoom). */
    void setRowHeight (int h);
    int getRowHeight() const { return rowHeight; }
    /** Grid size in quarter notes (see gridSizes()), 0 = adaptive. */
    void setGrid (double qn) { gridQN = qn; repaint(); }
    double getGrid() const { return gridQN; }
    /** Fits the view to the item (song) under the playhead. */
    void fitSong();
    /** Index of the item under the playhead (or the nearest before it), -1 if none. */
    int currentItem() const;
    const TimelineData& getData() const { return data; }
    const TimelineLanes& getLanes() const { return lanes; }

    //==============================================================================
    // Show mode (the app): instead of the flash pads' rows, the show's lanes under the parts: one per MIDI track of
    // the set (a Helix's presets, snapshots, footswitches as marks on the grid), the Count-ins lane (extra
    // count-ins inside songs) and the Say lane (a word said at a moment). Edits go into the set as undo steps, like the Set tab's.
    void setShowMode (bool on);
    bool isShowMode() const { return showMode; }
    struct MidiLane
    {
        int track = -1;                            // index into the set's tracks
        juce::String name, trackName, device;      // name: the lane's ("Helix Jan" for "Midi In Helix Jan")
        app::HelixModel model = app::HelixModel::None;
        int channel = 0;                           // 0 = as recorded
        double playOffset = 0.0;                   // the track sends this much later (shown on the grid all the same)
        bool muted = false;
        std::vector<app::MidiChange> changes;      // in time order
        std::vector<juce::String> longText, shortText;
        std::vector<float> longWidth, shortWidth;  // the words' widths on a mark (padding included)
    };
    /** The lanes (none: the view is as in REAPER). Picked changes that are gone let go. */
    void setMidiLanes (std::vector<MidiLane>);
    const std::vector<MidiLane>& getMidiLanes() const { return midiLanes; }
    /** An extra count-in on the Count-ins lane, with where its beats fall. */
    struct CountInBlock
    {
        CountIn count;
        double end = 0.0;                          // where its last beat ends
        std::vector<double> beats;
        juce::String label;                        // "4 beeps", "1 2 3 4"
    };
    void setCountIns (std::vector<CountInBlock>);
    /** The words on the Say lane. */
    void setSpokenWords (std::vector<SpokenWord>);
    static constexpr int midiRowHeight = 16, midiLaneHeight = 2 * midiRowHeight + 6;
    /** The show lanes: the MIDI lanes, then the Count-ins lane (index midiLanes.size()) and the Say lane (the one after). */
    int showLaneCount() const { return showMode ? (int) midiLanes.size() + 2 : 0; }
    int midiBandHeight() const { return showLaneCount() * midiLaneHeight + (showMode ? (int) audioLanes.size() * audioHeight : 0); }

    /** The audio lanes (Show mode, under the others): one per audio track with clips, each clip a block with its
        waveform. Clips move on the grid (one undo step), and start at their first sound. */
    struct AudioLane
    {
        int track = -1;
        juce::String name, role;
        struct Clip { AudioClip clip; juce::File file; juce::String label; };
        std::vector<Clip> clips;
    };
    void setAudioLanes (std::vector<AudioLane>);
    const std::vector<AudioLane>& getAudioLanes() const { return audioLanes; }
    /** How tall an audio lane is: all of them alike, as the pad rows are (Alt + scroll, the ruler's menu, or drag a
        lane's bottom edge in the column of names). */
    static constexpr int minAudioHeight = 22, defaultAudioHeight = 30, maxAudioHeight = 240;
    int getAudioHeight() const { return audioHeight; }
    void setAudioHeight (int h);
    std::function<void()> onAudioHeightChanged;
    /** The sound as a spectrogram (the pitches over time) instead of its waveform. */
    bool isSpectrogram() const { return spectrogram; }
    void setSpectrogram (bool on);
    std::function<void()> onSpectrogramChanged;
    /** For the click-through scripts: how many of the clips on screen are drawn as spectrograms right now. */
    int spectrogramsShown() const { return (int) spectrumImages.size(); }
    /** Picks every audio clip of the song the clip under (or the first picked) is in. */
    void pickSongAudio (int song);
    /** Start at the first sound for the picked clips (together: by the same amount). */
    void startClipsAtFirstSound (bool together);
    /** The lane by its name or its track's name ("Count-ins", "Say": those lanes), -1 if none. */
    int midiLaneIndex (const juce::String& name) const;
    static constexpr int kPartsLane = 100000;   // midiLaneIndex ("Parts"): the parts lane
    /** Where a time is on a lane, in the middle of its first row of words (for the click-through scripts). */
    juce::Point<int> midiLanePoint (int lane, double t) const;
    /** A bar's (and beat's, from 1) time on the grid; -1 if the grid hasn't got it. */
    double timeOfBar (int bar, int beat = 1) const;
    /** A lane's marks as their words ("Preset 02B, Snapshot 3"), times (what 1: "0.00, 32.00") or bars (2: "1.1, 17.1"). */
    juce::String midiLaneText (int lane, int what = 0) const;
    int midiSelectionCount() const { return (int) (midiSelection.size() + countSelection.size() + saySelection.size() + clipSelection.size()); }
    /** The editor for a word on the Say lane (index < 0: a new one at t). */
    void openSayEditor (int index, double t);
    /** The editor for a count-in (index < 0: a new one at t). */
    void openCountInEditor (int index, double t);
    /** The change editor for a mark (mark < 0: a new change at t). */
    void openMidiEditor (int lane, int mark, double t);

    void paint (juce::Graphics&) override;
    void resized() override { clampScroll(); spectrumImages.clear(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float scale) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    juce::String getTooltip() override;

    static constexpr int labelWidth = 190, rulerHeight = 40, partsHeight = 40, padsBarHeight = 26, minRowHeight = 10, maxRowHeight = 60;

    /** Where the selected hits are on screen (empty when none are visible), for the selection bar. */
    juce::Rectangle<int> selectionBounds() const;
    bool isBusy() const { return gesture != Gesture::None; }
    int selectionCount() const { return (int) selection.size(); }
    int partSelectionCount() const { return (int) partSelection.size(); }

private:
    float timeToX (double t) const { return (float) (labelWidth + (t - viewStart) * pxPerSec); }
    double xToTime (float x) const { return viewStart + (x - labelWidth) / pxPerSec; }
    double visibleSeconds() const { return std::max (1, getWidth() - labelWidth) / pxPerSec; }
    std::vector<int> visibleRows() const { return layoutRows().pads; }
    /** The pad rows under their group headers: each pad's top (from the first row) and where the headers go. */
    struct RowLayout
    {
        std::vector<int> pads, y;
        std::vector<std::pair<int, juce::String>> headers;   // top, group name
        int total = 0;
    };
    RowLayout layoutRows() const;
    static constexpr int headerHeight = 16;
    /** The grid in use right now: the chosen size, or for adaptive the finest that leaves room between lines. */
    double effectiveGrid() const;
    double pixelsPerQN() const;
    int rowsTop() const { return rulerHeight + partsHeight + padsBarHeight; }
    /** Where the pad rows end and the MIDI lanes start (the bottom without lanes). */
    int midiTop() const { return showMode ? partsBottom() - showScroll : getHeight(); }
    /** Show mode: on the lanes (they're scrolled up under the ruler and the parts when they don't all fit)? */
    bool onShowLanes (float y) const { return showMode && y >= (float) partsBottom(); }
    int countLaneTop() const { return midiTop() + (int) midiLanes.size() * midiLaneHeight; }
    int sayLaneTop() const { return countLaneTop() + midiLaneHeight; }
    int audioTop() const { return sayLaneTop() + midiLaneHeight; }
    int partsBottom() const { return rulerHeight + partsHeight; }
    void showRulerMenu();
    void clampScroll();
    void keepInView (double t);
    juce::Colour partColourAt (double t) const;
    const PartBlock* partAt (double t) const;

    // editing
    enum class Gesture { None, Pan, Seek, Marquee, Move, Resize, DrawNew, Paint, Erase, PartMove, PartFade, PartSelect, TimeSelect, HitMenu,
                         MidiMove, MidiErase, MidiMarquee, MidiAdd, CountResize, AudioHeight };
    /** The fastest effect a look has on these lights (all lights when empty), in beats per cycle; < 0 when none. */
    double fastestEffect (int preset, const std::vector<int>& fixtures) const;
    /** Right-click on a hit whose look moves: its speed (the picked hits' with it), delete. */
    void showHitMenu (int hit);
    /** The speed choices for a look whose fastest effect is `beats` long, with the one the notes have now. */
    juce::PopupMenu speedMenu (int firstId, double beats, float current) const;
    double selStart = 0.0, selEnd = 0.0, markIn = -1.0;
    void setInOut (bool in, bool free);
    int rowAtY (float y) const;                 // index into visibleRows(), -1 outside the pad rows
    int hitAt (juce::Point<float>) const;       // index into lanes.hits, -1 if none
    bool isSelected (const PadHit&) const;
    std::vector<PadHit> selectedHits() const;
    NoteKey keyOf (const PadHit& h) const { return { h.start, flash0 + h.pad }; }
    double snapNearest (double t, bool free) const;
    double snapDown (double t, bool free) const;
    void commit (EditPlan, bool selectAdded);
    void previewPad (int pad);
    void updateCursor (juce::Point<float>, juce::ModifierKeys);
    void moveSelection (double dt, int dRows, const juce::String& name);
    void selectAllInSong();

    // parts
    int partBoundaryAt (juce::Point<float>) const;   // index into lanes.parts whose start is under the mouse, -1 if none
    /** A part's fade in on its block: where the fade ends (the handle at the block's top, dragged like a DAW clip's
        fade), and where its fade out before the next part starts. */
    double fadeInEnd (const PartBlock&, double beats, double ms) const;
    double fadeOutStart (const PartBlock&) const;
    juce::Rectangle<float> fadeHandle (const PartBlock&) const;
    int fadeHandleAt (juce::Point<float>) const;     // index into lanes.parts whose fade handle is under the mouse, -1 if none
    /** A part's fades (every time it comes in the song), as one undo step. */
    void setPartFades (int song, int part, SongPart fades, const juce::String& what);
    int partBlockAt (double t) const;                 // index into lanes.parts at a time, -1 if none
    void showPartMenu (int block, double t);
    /** The menu where the parts lane is empty: add a part there. */
    void showEmptyPartsMenu (double t);
    /** A part change at t in the part block: to a new part named by marker words, or to one the song has (part >= 0). */
    void addNewPart (int block, double t, const juce::String& words);
    void addPartChangeTo (int block, double t, int part);
    /** Asks for a part's words ("Bridge 3 purple sweep"); calls back with them (not called on Cancel). */
    void askPartWords (const juce::String& title, const juce::String& start, std::function<void (juce::String)> done);
    /** The REAPER marker a part block came from (at its start; a song's first part: the first marker in it), -1 if none. */
    int markerOfBlock (const PartBlock&) const;
    /** The words for a part of a song: one of its markers, else its name. */
    juce::String wordsForPart (int song, int part) const;
    /** Markers on the ruler: the one under the mouse (index into data.markers, -1 if none), rename, remove. */
    int markerAt (juce::Point<float>) const;
    void showMarkerMenu (int marker);
    void renameMarkerAt (int marker);
    void removeMarkerAt (int marker);
    int nextMarkerNumber() const;
    /** Puts the part change's marker in the plan: renames one already at t, else adds one. */
    void markPartChange (EditPlan&, double t, const juce::String& words) const;
    /** The marker words a part came from (its marker, else its name), with colours and energy filled in from its look. */
    PartRequest requestForPart (const PartBlock&, juce::StringArray& colours, int& energy) const;
    void anotherLook (int block);
    void setPartKeep (int song, int part, bool keep);
    /** Every time this part comes in the song: its look in its own colours (true) or the song's palette. */
    void setPartOwnColours (int song, int part, bool own);
    std::map<std::pair<int, int>, int> rerolls;   // how far "Another look" went down the list, per part
    void renamePart (int song, int part);
    void setPartLook (int song, int part, int preset);
    int partMoveBlock = -1;
    int partFadeBlock = -1;          // the block whose fade handle is being dragged
    double partFadeBeats = 0.0;      // its fade in as dragged so far
    double partMoveTo = 0.0;
    // selected part changes (by start and note), for removing several at once
    std::vector<NoteKey> partSelection, partSelectionAtDown;
    int partDownBlock = -1;
    static NoteKey partKey (const PartBlock& b) { return { b.start, b.pitch }; }
    bool isPartSelected (const PartBlock& b) const { return std::find (partSelection.begin(), partSelection.end(), partKey (b)) != partSelection.end(); }
    /** Removes the selected part changes (their notes, song changes and the markers they came from) as one step. */
    void removeSelectedParts();

    // MIDI lanes
    std::vector<MidiLane> midiLanes;
    /** A picked change: its track and what it is (found again by kind, number, value and time). */
    struct MidiKey
    {
        int track = -1;
        app::MidiChange change;
        bool operator== (const MidiKey& o) const
        {
            return track == o.track && change.kind == o.change.kind && change.number == o.change.number
                   && (change.kind == app::MidiChange::Kind::Program || change.value == o.change.value) && std::abs (change.time - o.change.time) < 1.0e-6;
        }
    };
    std::vector<MidiKey> midiSelection, midiSelectionAtDown;
    std::vector<std::pair<int, int>> midiErase;   // lane, mark (the count-in lane: lane = midiLanes.size(), mark = its index)
    bool showMode = false;
    std::vector<CountInBlock> countIns;
    std::vector<double> countSelection, countSelectionAtDown;   // picked count-ins, by their time
    bool isCountSelected (double t) const
    {
        return std::any_of (countSelection.begin(), countSelection.end(), [t] (double s) { return std::abs (s - t) < 1.0e-6; });
    }
    int countInAt (juce::Point<float>, bool* atEnd = nullptr) const;   // index into countIns, -1 if none
    struct SayBlock { SpokenWord word; float width = 0.0f; };
    std::vector<SayBlock> words;
    std::vector<double> saySelection, saySelectionAtDown;   // picked words, by their time
    bool isSaySelected (double t) const
    {
        return std::any_of (saySelection.begin(), saySelection.end(), [t] (double s) { return std::abs (s - t) < 1.0e-6; });
    }
    int wordAt (juce::Point<float>) const;        // index into words, -1 if none
    juce::String sayTooltip (juce::Point<float>) const;
    // audio lanes
    std::vector<AudioLane> audioLanes;
    std::vector<app::ClipKey> clipSelection, clipSelectionAtDown;
    bool isClipSelected (const app::ClipKey& k) const { return std::find (clipSelection.begin(), clipSelection.end(), k) != clipSelection.end(); }
    int audioLaneAt (float y) const;                         // index into audioLanes, -1 if none
    int clipAt (juce::Point<float>, int& lane) const;       // index into the lane's clips, -1 if none
    void paintAudioLanes (juce::Graphics&);
    int audioHeight = defaultAudioHeight;
    int showScroll = 0;                                      // pixels the show lanes are scrolled up
    int audioEdgeAt (juce::Point<float>) const;              // the audio lane whose bottom edge is there (in the names' column), -1 if none
    int heightDragLane = -1, heightDragFrom = 0;
    bool spectrogram = false, spectraHeard = false;
    /** The clips' spectrograms as they were last drawn (by what's in view of them): made again when that changes. */
    std::map<juce::String, juce::Image> spectrumImages;
    std::set<juce::String> spectrumUsed;
    const juce::Image* spectrumImage (const juce::File&, double fileFrom, double filePerPixel, int width, bool looped);
    juce::String audioTooltip (juce::Point<float>) const;
    void showClipMenu (int lane, int clip);
    bool overviewsHeard = false;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { spectrumImages.clear(); repaint(); }
    int countResizeBeats = 0;
    double moveAnchor = 0.0;                      // the time of the mark or count-in a move started on
    juce::String countTooltip (juce::Point<float>) const;
    int midiDownLane = -1, midiDownMark = -1, midiPending = 0;
    double midiMoveDt = 0.0, midiAddAt = 0.0;
    int midiLaneAt (float y) const;               // -1 outside the lanes
    int midiRowAt (float y) const;                // the row of words in its lane (0, 1)
    std::vector<MidiMarkBox> midiBoxes (int lane) const;
    int midiMarkUnder (juce::Point<float>, int& lane) const;
    bool isMidiSelected (const MidiKey& k) const { return std::find (midiSelection.begin(), midiSelection.end(), k) != midiSelection.end(); }
    void midiMouseDown (const juce::MouseEvent&);
    void midiMouseDrag (const juce::MouseEvent&);
    void midiMouseUp (const juce::MouseEvent&, Gesture);
    void paintMidiLanes (juce::Graphics&, double t0, double t1);
    juce::String midiTooltip (juce::Point<float>) const;
    /** A change to the set (one undo step): fn changes a copy and says why it can't (then nothing changes and that's
        returned; empty: done). */
    juce::String editMidi (const juce::String& undoName, const std::function<juce::String (ShowSet&)>& fn);
    double lastMidiEraseMs = 0.0;
    /** Takes the picked changes and count-ins out (one step). */
    void deleteMidiSelection();
    void nudgeMidiSelection (bool later, bool small = false);
    /** Moves the picked changes and count-ins dt seconds (one step), and keeps them picked. */
    void moveMidiSelection (double dt);

    HedronProcessor& lights;
    TimelineData data;
    TimelineLanes lanes;
    std::vector<juce::Colour> partColours;   // parallel to lanes.parts
    std::array<juce::String, kNumFlashes> padNames;
    std::array<juce::Colour, kNumFlashes> padColours;
    std::array<bool, kNumFlashes> padDefined {}, padBump {};
    std::vector<PadGroup> groups;

    double viewStart = 0.0, pxPerSec = 40.0;
    int rowScroll = 0;            // pixels the pad rows are scrolled up
    int rowHeight = 17;
    double gridQN = 0.0;
    Tool tool = Tool::Draw;
    Gesture gesture = Gesture::None;
    int flash0 = 96, channel = 0;
    std::array<bool, kNumFlashes> padLatch {}, padDownbeat {};
    std::vector<NoteKey> selection;
    std::vector<PadHit> clipboard;
    double clipboardFrom = -1.0;   // copied from a time selection: its start (pasting keeps the hits' place to it), else -1
    juce::Point<float> downPos;
    double downTime = 0.0;
    int downRow = -1, downHit = -1;
    bool dragged = false, copyDrag = false;
    std::vector<PadHit> ghostAdd;               // what the gesture would add (drawn see-through until you let go)
    std::vector<int> ghostRemove;               // what it would take away (indices into lanes.hits)
    std::vector<NoteKey> selectionAtDown;
    juce::Rectangle<float> marquee;
    bool hovering = false;
    std::vector<PadHit> takeGhost;
    int labelPressPad = -1;
    bool labelPreview = false;   // the held pad name is a preview (not a recording press)
    // middle-mouse drag: the timeline moves with the hand
    juce::Point<int> panFrom;
    double panViewStart = 0.0;
    int panRowScroll = 0;
    double playhead = 0.0, editCursor = 0.0, lastEditCursor = -1.0;
    bool playing = false;
    juce::Point<float> mousePos;
};

/** A toolbar button that shows a drawn icon (they follow the theme's colours). */
class IconButton : public juce::TextButton
{
public:
    enum class Icon { Select, Draw, Paint, Erase, Undo, Redo, Link, Rec, Menu };
    IconButton (Icon i, const juce::String& tip) : icon (i) { setTooltip (tip); setMouseClickGrabsKeyboardFocus (false); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    static void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>);
    Icon icon;
};

/** A button that opens a menu: its name and a small triangle. */
class MenuButton : public juce::TextButton
{
public:
    explicit MenuButton (const juce::String& name) : juce::TextButton (name) { setMouseClickGrabsKeyboardFocus (false); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

/** Cut, Copy, Repeat and To repeats, floating above the selected hits while there are some. */
class SelectionBar : public juce::Component
{
public:
    SelectionBar();
    void setCount (int n);
    void resized() override;
    void paint (juce::Graphics&) override;
    juce::TextButton cut { "Cut  X" }, copy { "Copy  C" }, repeat { "Repeat  R" }, toRepeats { "To repeats" }, alternate { "Every other down  A" };
private:
    juce::Label count;
};

class TimelinePage : public juce::Component
{
public:
    TimelinePage (HedronProcessor&, UiState&);
    ~TimelinePage() override;

    /** Song > Make a starter light show: Hedron listens to the song (its original or backing track, and a drum track
        if there is one), finds its sections on the song's bars (SongSections), writes a marker for each ("Verse 2",
        "Chorus 4"), makes the parts from them (Parts from markers) and, with a drum track, flashes on the snares and the
        big hits. One undo step. A song that has parts or part markers is asked about first (they're replaced); right
        after + Song (fromNewSong) such a song is left alone, and the Timeline tab comes up when the show is made. */
    enum class StarterFrom { Menu, NewSong, Confirmed };
    void makeStarterShow (double at = -1.0, StarterFrom from = StarterFrom::Menu);
    /** Brings the Timeline tab up (the editor sets it): a starter show made right after + Song is shown. */
    std::function<void()> onShowMe;

    /** Flashes from the drums: the track (REAPER's index), the pad for kicks, snares and crashes (-1: none). */
    struct DrumSettings
    {
        int track = -1;                                  // REAPER's track index
        juce::String trackName;                          // and its name (found again by it in another project)
        std::array<int, kDrumKinds> kindTracks { { -1, -1, -1, -1, -1 } };   // audio: a drum from its own track (a drum
        std::array<juce::String, kDrumKinds> kindTrackNames;                  // stem), -1 = from the track above
        bool midi = false;                               // read its MIDI notes (else its audio)
        std::array<int, kDrumKinds> pads { { -1, -1, -1, -1, -1 } };   // each kind's first pad
        std::array<std::vector<int>, kDrumKinds> morePads;             // and its other pads
        std::array<int, kDrumKinds> modes { { 0, 0, 0, 0, 0 } };       // with 2+ pads: 0 together, 1 alternate, 2 random
        int runPreset = 1;                                             // random runs: 0 short 1-3, 1 medium 2-6, 2 long 4-12
        int shuffle = 0;                                               // Shuffle again counts this up
        std::array<juce::String, kDrumKinds> notes;      // MIDI: the notes of each kind ("35 36")
        float sensitivity = 0.5f, share = 1.0f;          // softer hits too; the loudest share kept
        double snapQN = kSnapAutomatic, minGapQN = 0.25, lengthQN = 0.25, nudgeMs = 0.0;
        int where = 0;                                   // 0 the song, 1 the part at the cursor, 2 REAPER's time selection
        bool replace = true;
        bool used = false;                               // set once: the panel starts from these
    };
    DrumSettings lastDrums;
    void saveDrumSettings();
    void loadDrumSettings();

    /** Called on the editor's timer while the tab shows, or while the stage view is in its own window. */
    void tick (const DmxFrame&);
    bool needsTicks() const { return isShowing() || stageWindow != nullptr; }
    void resized() override;
    void paint (juce::Graphics&) override;
    /** The app: Show mode (the show's lanes) or Lights (the light show), remembered for next time. */
    void setShowMode (bool show);
    TimelineView& getView() { return view; }
    /** Tool keys and the edit keys work wherever the focus is on this page. */
    bool keyPressed (const juce::KeyPress& k) override { return view.keyPressed (k); }

private:
    void reload();
    void updateTitle();
    void showStage (bool shown);
    void popOut (bool out);
    void showStageMenu();
    void showRecMenu();
    void showSongMenu();
    /** Song > Flashes from the drums: hits found in a drum track become flash notes. */
    void showDrumFlashes();
    /** Flashes from the drums with the last settings, on the time selection when there is one. */
    void drumFlashesAgain();
    void placeOverlays();

    /** The stage view in a window of its own (e.g. on a second screen). Closing it docks the view back. */
    struct StageWindow : juce::DocumentWindow
    {
        StageWindow (juce::Component& content, std::function<void()> closed);
        void closeButtonPressed() override { if (onClose) onClose(); }
        std::function<void()> onClose;
    };

    /** The bar between the timeline and the docked stage view: drag it to share the room. */
    struct Divider : juce::Component
    {
        Divider() { setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); }
        void paint (juce::Graphics& g) override { g.setColour (colours::outline); g.fillRect (getLocalBounds().withSizeKeepingCentre (2, getHeight())); }
        void mouseDown (const juce::MouseEvent& e) override { if (onDrag) onDrag (e.getEventRelativeTo (getParentComponent()).x, true); }
        void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (e.getEventRelativeTo (getParentComponent()).x, false); }
        std::function<void (int, bool)> onDrag;
    };

    HedronProcessor& lights;
    TimelineView view;
    juce::Label title;

    // the one toolbar row
    /** The app: Lights (the light show's lanes) or Show (the MIDI devices' changes and the count-ins), remembered. */
    juce::TextButton lightsModeButton { "Lights" }, showModeButton { "Show" };
    IconButton selectTool { IconButton::Icon::Select, "Select (S): click a hit, or drag a box around hits; drag them to move (Cmd/Ctrl: copy)." };
    IconButton drawTool { IconButton::Icon::Draw, "Draw (D): click adds a hit one grid step long, drag right for longer; drag a hit to move it, its end to resize." };
    IconButton paintTool { IconButton::Icon::Paint, "Paint (B): drag along a row for a hit on every grid step, or the rhythm picked next to it." };
    IconButton eraseTool { IconButton::Icon::Erase, "Erase (E): click or drag over hits. Right-click erases in every tool; Alt turns snapping off." };
    juce::ComboBox patternBox;
    IconButton linkButton { IconButton::Icon::Link, "Link repeats: hits you add, move or take out in a part change the same way every other time "
                                                    "the part comes in the song." };
    IconButton recButton { IconButton::Icon::Rec, "Record (Rec): play the pads (their names here, or a MIDI pad controller on Hedron's track) "
                                                  "while REAPER plays. From a stop it counts in one bar. Press again (or stop REAPER) to write the take." };
    IconButton recMenu { IconButton::Icon::Menu, "Recording options: loop the part, quantize the take." };
    juce::TextButton markButton { "Mark" };
    juce::OwnedArray<juce::TextButton> energyButtons, againButtons;
    juce::Label markNewLabel, markAgainLabel;   // the Mark row: "New part:" 1-5, "Again:" the song's marks
    std::vector<juce::String> markWords;        // the song's distinct marker words, in the order they first come
    void updateMarkRow();
    /** The song at a time: its region, else its item on Hedron's track. False if there's none. */
    bool songSpan (double at, double& start, double& end) const;
    /** The song's distinct part marker words, in order. */
    std::vector<juce::String> songMarkWords (double start, double end) const;
    void dropMarkerWords (const juce::String& words);
    void nameTheMarks();
    struct NameMarksPanel;
    std::unique_ptr<NameMarksPanel> namePanel;
    MenuButton songButton { "Song" }, stageButton { "Stage" };
    IconButton undoButton { IconButton::Icon::Undo, "Undo (Z): the last timeline change. REAPER's own undo doesn't see changes made here." };
    IconButton redoButton { IconButton::Icon::Redo, "Redo (Y or Shift+Z)." };

    // in the timeline's left column
    juce::TextButton followButton { "Follow" };
    juce::ComboBox grid, padFilterBox;
    juce::ComboBox soundBox;   // Show mode: the audio lanes' sound as a waveform or a spectrogram
    juce::Label toolHint;   // the app: the tool in use, in words, next to the tools
    juce::StringArray shownGroups;   // the group names in padFilterBox
    void updatePadFilterBox();

    SelectionBar selectionBar;
    /** Messages, at the bottom of the timeline: they fade (later the longer they are); warnings and next steps stay
        until clicked away. */
    struct Toast : juce::Label
    {
        std::function<void()> onClick;
        void mouseUp (const juce::MouseEvent&) override { if (onClick) onClick(); }
    };
    Toast toast;
    bool messageStays = false;
    double messageUntil = 0.0;
    juce::String problem;
    void showMessage (const juce::String&);
    void updateTools();

    // recording
    void dropMarker (int energy);
    /** The song's parts from its markers. at: the time that says which song (default: REAPER's cursor); extra:
        markers to put in first (in the same undo step), e.g. a part added on an empty parts lane. */
    /** A starter light show's own part of the edit: its flashes, and what the report says. With it, the song's old
        part markers go and only `extra` is used. */
    struct StarterParts
    {
        EditPlan flashes;
        int snares = 0, bigHits = 0;
        juce::StringArray sections;        // "Intro", "Verse", ...
        bool drumTrack = false, padsMissing = false;
    };
public:   // (the tube's Timeline page asks for these too)
    void buildPartsFromMarkers (double at = -1.0, std::vector<TimelineMarker> extra = {}, const StarterParts* starter = nullptr);
    /** What showMessage says, for the tube's Timeline page (it shows it in its own place). */
    std::function<void (const juce::String&)> onMessageShown;
    void flashesFromDrums (const DrumSettings&);
private:
    bool starterBusy = false;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);   // false once the page is gone
    void startRecording();
    void stopRecording();
    std::vector<LivePress> take;
    double recordFrom = 0.0;
    bool wasPlaying = false, loopChanged = false, oldRepeat = false, loopRec = false, quantizeRec = true;
    double oldLoopStart = 0.0, oldLoopEnd = 0.0;

    Visualizer stage;
    Divider divider;
    std::unique_ptr<StageWindow> stageWindow;
    bool stageShown = true;
    int stageWidth = 420;
    int lastChange = -1, lastPatch = -1;
    double lastRead = 0.0;
    bool connected = false;
};

} // namespace sl::ui
