#pragma once

#include "TubePages.h"
#include "AppSession.h"
#include "PluginProcessor.h"
#include "Timeline.h"
#include "AppLogic.h"
#include "AutoLook.h"
#include "SongTools.h"


namespace sl::tube
{

/** The Timeline page: the set over time. A ruler (the songs, the markers, the bars), the parts of the light show, and
    under them either the flash pads' rows with their hits (Lights) or the show's lanes (Show): one per MIDI track,
    the count-ins, the words said, and the songs' audio. It reads what the old Timeline tab reads (the host's items,
    markers and grid through ReaperBridge, the set) and makes its changes the same way: the light show's notes and
    markers as edit plans (ReaperBridge::applyEdit), the show lanes as steps of the set, so there is one undo history.

    TubeTimeline.cpp has the page's frame, the ruler and the pointer; TubeTimelineLights.cpp the parts and the pads;
    TubeTimelineShow.cpp the show lanes and their editors; TubeTimelineSong.cpp Record and what the Song menu makes. */
class TimelinePage final : public Page
{
public:
    explicit TimelinePage (Frontend&);
    ~TimelinePage() override;

    void draw (Ui&, int x, int y, int w, int h) override;
    bool keyPressed (const juce::KeyPress&) override;
    void shown() override { stale = true; }

    enum class Tool { Select, Draw, Paint, Erase };

    // the scripts (AppScript: "expect tube timeline ...", "tube lane ...")
    juce::String scriptQuery (const juce::StringArray& words);
    /** Where a time is on a lane ("Ruler", "Parts", "Count-ins", "Say", a MIDI lane, an audio track, a pad's name),
        in tube pixels. False when the lane isn't on the screen. */
    bool scriptPoint (const juce::String& lane, double t, int& x, int& y);
    double timeOfBar (int bar, int beat) const;

    //==============================================================================
    // what the lanes show (read again when something changed)
    struct MidiLane
    {
        int track = -1;
        juce::String name, trackName, device;
        app::HelixModel model = app::HelixModel::None;
        int channel = 0;
        double playOffset = 0.0;
        bool muted = false;
        std::vector<app::MidiChange> changes;
        std::vector<juce::String> longText, shortText;
    };
    struct CountBlock { CountIn count; double end = 0.0; std::vector<double> beats; juce::String label; };
    struct AudioLane
    {
        int track = -1;
        juce::String name, role;
        struct Clip { AudioClip clip; juce::File file; juce::String label; };
        std::vector<Clip> clips;
    };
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

    /** A change to the set as one undo step: fn changes a copy and says why it can't (then nothing changes). */
    juce::String editSet (const juce::String& undoName, const std::function<juce::String (ShowSet&)>& fn);
    void say (const juce::String& message);
    juce::String barOf (double t) const { return barBeatText (data.grid, t); }
    void pickOnly (const MidiKey* change, const double* count, const double* word);

private:
    //==============================================================================
    // TubeTimeline.cpp
    void refresh();
    void toolbar (Ui&, int x, int y, int w);
    void layoutRows();
    void drawRuler (Ui&);
    void drawNote (Ui&, int x, int y, int w);
    void arm (Region&);
    void onDown (const Pointer&, const juce::ModifierKeys&);
    void onDrag (const Pointer&, const juce::ModifierKeys&);
    void onUp();
    void onDbl();
    void onContext();
    void onWheel (float, const juce::ModifierKeys&);
    void rulerMenu();
    void songMenu (int x, int y);
    void otherButtonDown (const Pointer&, const juce::ModifierKeys&);   // the middle button pans, the right one erases or opens a menu
    void setRowHeight (int h);
    void drawHover (Ui&);
    void stagePane (Ui&, int x, int y, int w, int h);

    // TubeTimelineSong.cpp: recording, and what the Song menu makes
    void toggleRecording();
    void startRecording();
    void stopRecording();
    void recordTick();
    void recordMenu (int x, int y);
    double recordGrid() const;
    void padPlayed (int pad, bool on);
    bool songSpan (double at, double& start, double& end) const;
    void nameTheMarks();
    void drumFlashes();
    void drumFlashesAgain();
    void makeStarterShow();
    void setShowMode (bool);
    void setTool (Tool);
    void zoom (double factor, int aroundX = -1);
    void fitSong();
    void keepInView (double t);
    void clampScroll();
    void seekTo (double t, bool showPart);
    void setTimeSelection (double a, double b);
    void setInOut (bool in);
    void clearPicks();
    void undo (bool redo);
    int currentItem() const;
    double pixelsPerQN() const;
    double effectiveGrid() const;
    double snapNearest (double t, bool free) const { return free ? t : snapToGrid (data.grid, effectiveGrid(), t); }
    double snapDown (double t, bool free) const { return free ? t : gridLineAtOrBefore (data.grid, effectiveGrid(), t); }
    int tx (double t) const { return px0 + (int) std::floor ((t - viewStart) * pps + 0.5); }
    double xt (int x) const { return viewStart + (double) (x - px0) / pps; }
    bool inSong (double t) const;

    // TubeTimelineLights.cpp: the parts lane and the flash pads' rows
    void drawParts (Ui&);
    void drawPads (Ui&);
    void partsDown (const Pointer&, const juce::ModifierKeys&);
    void padsDown (const Pointer&, const juce::ModifierKeys&);
    void lightsDrag (const Pointer&, const juce::ModifierKeys&);
    void lightsUp();
    void partMenu (int block, double t);
    void emptyPartsMenu (double t);
    void markerMenu (int marker);
    void renameMarker (int marker);
    void removeMarker (int marker);
    void hitMenu (int hit);
    void padFilterMenu (int x, int y);
    void patternMenu (int x, int y);
    void markRow (Ui&, int x, int y, int w);
    void dropMarker (int energy);
    void dropMarkerWords (const juce::String& words);
    std::vector<juce::String> songMarkWords() const;
    bool lightsKey (const juce::KeyPress&, juce::juce_wchar c, bool cmd);
    void commit (EditPlan, bool selectAdded);
    void previewPad (int pad);
    int rowOfPad (int pad) const;
    int padRowAt (int y) const;                 // index into rows of the pad row under y, -1 if none
    int hitAt (int x, int y) const;
    int partBlockAt (double t) const;
    int partBoundaryAt (int x) const;
    int fadeHandleAt (int x, int y) const;
    int fadeHandleX (const PartBlock&) const;
    double fadeInEnd (const PartBlock&, double beats, double ms) const;
    int markerAt (int x) const;
    int markerOfBlock (const PartBlock&) const;
    juce::String wordsForPart (int song, int part) const;
    void markPartChange (EditPlan&, double t, const juce::String& words) const;
    const PartBlock* partAt (double t) const;
    bool isHitPicked (const PadHit& h) const { return std::find (selection.begin(), selection.end(), NoteKey { h.start, flash0 + h.pad }) != selection.end(); }
    std::vector<PadHit> pickedHits() const;
    bool isPartPicked (const PartBlock& b) const { return std::find (partSelection.begin(), partSelection.end(), NoteKey { b.start, b.pitch }) != partSelection.end(); }
    void removePickedParts();
    void setPartFades (int song, int part, SongPart fades, const juce::String& what);
    void setPartLook (int song, int part, int preset);
    void setPartFlag (int song, int part, bool keepFlag, bool value);
    void renamePart (int song, int part, const juce::String& old, const juce::String& name);
    void anotherLook (int block);
    void addPartChangeTo (int block, double t, int part);
    void addNewPart (int block, double t, const juce::String& words);
    PartRequest requestForPart (const PartBlock&, juce::StringArray& colours, int& energy) const;
    double fastestEffect (int preset, const std::vector<int>& fixtures) const;
    void speedMenu (double beats, float current, std::function<void (float)> set);
    void moveHits (double dt, int dRows, const juce::String& name);
    void deleteHits();
    void copyHits();
    void pasteHits();
    void repeatHits();
    void alternateHits();
    void hitsToRepeats();
    void pickAllInSong();
    void askWords (const juce::String& title, const juce::String& text, const juce::String& start, const juce::String& verb,
                   std::function<void (juce::String)> done, const juce::String& otherVerb = {}, std::function<void()> other = {});

    // TubeTimelineShow.cpp: the show's lanes
    void drawShowLanes (Ui&);
    void showDown (const Pointer&, const juce::ModifierKeys&);
    void showDrag (const Pointer&, const juce::ModifierKeys&);
    void showUp();
    void showDbl (int x, int y);
    void showContext (int x, int y);
    bool showKey (const juce::KeyPress&, juce::juce_wchar c);
    std::vector<MidiMarkBox> midiBoxes (int lane) const;
    int midiMarkUnder (int lane, int x, int y) const;
    void eraseMarks (const std::vector<std::pair<int, int>>&);
    int countInAt (int x, bool* atEnd = nullptr) const;
    int wordAt (int x) const;
    int clipAt (int lane, int x) const;
    void openMidiEditor (int lane, int mark, double t);
    void openCountInEditor (int index, double t);
    void openSayEditor (int index, double t);
    void clipMenu (int lane, int clip);
    void pickSongAudio (int song);
    void startClipsAtFirstSound (bool together);
    void moveShowPicks (double dt);
    void nudgeShowPicks (bool later, bool small);
    void deleteShowPicks();
    int showPickCount() const { return (int) (midiSelection.size() + countSelection.size() + saySelection.size() + clipSelection.size()); }
    bool isMidiPicked (const MidiKey& k) const { return std::find (midiSelection.begin(), midiSelection.end(), k) != midiSelection.end(); }
    bool isCountPicked (double t) const { return std::any_of (countSelection.begin(), countSelection.end(), [t] (double s) { return std::abs (s - t) < 1.0e-6; }); }
    bool isSayPicked (double t) const { return std::any_of (saySelection.begin(), saySelection.end(), [t] (double s) { return std::abs (s - t) < 1.0e-6; }); }
    bool isClipPicked (const app::ClipKey& k) const { return std::find (clipSelection.begin(), clipSelection.end(), k) != clipSelection.end(); }
    juce::String laneText (const juce::String& lane, int what) const;

    //==============================================================================
    // the model
    bool stale = true, connected = false;
    int lastChange = -1, lastPatch = -1, lastDoc = -1;
    double lastRead = 0.0;
    juce::String problem;
    TimelineData data;
    TimelineLanes lanes;
    std::vector<juce::Colour> partColours;
    std::array<juce::String, kNumFlashes> padNames;
    std::array<juce::Colour, kNumFlashes> padColours;
    std::array<bool, kNumFlashes> padDefined {}, padBump {}, padLatch {}, padDownbeat {};
    std::vector<PadGroup> groups;
    int flash0 = 96, channel = 0;
    std::vector<MidiLane> midiLanes;
    std::vector<CountBlock> countIns;
    std::vector<SpokenWord> words;
    std::vector<AudioLane> audioLanes;
    // the audio lanes: how high they are (all alike: Alt + wheel, or the lower edge of a lane's name dragged), their sound
    // as a waveform or as a spectrogram
    static constexpr int minAudioH = 24, usualAudioH = 30, maxAudioH = 150;
    int audioH = usualAudioH, audioHFrom = 0, audioHLane = 0, audioHDownY = 0;
    bool spectrogram = false;
    void setAudioHeight (int h);
    std::map<juce::String, std::shared_ptr<const juce::Image>> spectra;
    std::shared_ptr<const juce::Image> spectrumOf (const juce::File&, double fileFrom, double filePerColumn, int columns, bool looped);
    double projectEnd = 0.0;

    // the view
    Ui* ui = nullptr;
    double viewStart = 0.0, pps = 12.0;         // seconds at the left edge; tube pixels a second
    bool follow = true, showMode = false, linkRepeats = true, markMode = false, fitWanted = true;
    double gridQN = 0.0;
    Tool tool = Tool::Draw;
    juce::String padFilter;
    int paintPattern = 0, rowScroll = 0;
    double playhead = 0.0, editCursor = 0.0, lastEditCursor = -1.0;
    bool playing = false;
    double selStart = 0.0, selEnd = 0.0, markIn = -1.0;

    // where things are on the screen (from the last frame)
    int px0 = 0, pw = 1, labelX = 0, labelW = 0, rulerY = 0, partsY = 0, bodyY = 0, bodyH = 0;
    static constexpr int rulerH = 36, partsH = 24;
    int padRowH = 12;                            // a pad's row: 12 to 36 (Alt + wheel, the ruler's menu)
    bool stageShown = false;                     // the stage, in a pane on the right
    int stageW = 192;                            // its width (its left edge dragged)
    static constexpr int minStageW = 120, maxStageW = 900;
    struct Row { enum Kind { Header, Pad, Midi, Counts, Say, Audio } kind = Header; int index = 0, y = 0, h = 12; juce::String name; };
    std::vector<Row> rows;
    int rowsTotal = 0;
    int rowAt (int y) const;                     // index into rows, -1 if none
    int rowTop (const Row& r) const { return bodyY + r.y - rowScroll; }
    const Row* findRow (Row::Kind, int index) const;

    // the pointer's gesture
    enum class Gesture { None, Seek, TimeSelect, PartSelect, PartMove, PartFade, Marquee, Move, Resize, DrawNew, Paint, Erase,
                         MidiMove, MidiErase, MidiMarquee, MidiAdd, CountResize, PadPress, Pan, HitMenu, ClipMenu };
    double panViewStart = 0.0;
    int panRowScroll = 0;

    // recording: the pads played while the song plays become hits
    bool recording = false, wasPlaying = false, loopChanged = false, oldRepeat = false, loopRec = false, quantizeRec = true;
    double recordFrom = 0.0, oldLoopStart = 0.0, oldLoopEnd = 0.0;
    std::vector<LivePress> take;
    std::vector<PadHit> takeGhost;
    Gesture gesture = Gesture::None;
    juce::ModifierKeys mods;
    int downX = 0, downY = 0, lastX = 0, lastY = 0;
    double downTime = 0.0;
    bool dragged = false, copyDrag = false;
    int downRow = -1, downHit = -1, pressedPad = -1;
    std::vector<PadHit> ghostAdd;
    std::vector<int> ghostRemove;
    juce::Rectangle<int> marquee;
    // the light show's picks
    std::vector<NoteKey> selection, selectionAtDown, partSelection, partSelectionAtDown;
    std::vector<PadHit> clipboard;
    double clipboardFrom = -1.0;
    int partDownBlock = -1, partMoveBlock = -1, partFadeBlock = -1;
    double partMoveTo = 0.0, partFadeBeats = 0.0;
    std::map<std::pair<int, int>, int> rerolls;
    // the show lanes' picks
    std::vector<MidiKey> midiSelection, midiSelectionAtDown;
    std::vector<double> countSelection, countSelectionAtDown, saySelection, saySelectionAtDown;
    std::vector<app::ClipKey> clipSelection, clipSelectionAtDown;
    std::vector<std::pair<int, int>> midiErase;   // row kind, mark
    int downLaneRow = -1, downMark = -1, countResizeBeats = 0;
    double moveAnchor = 0.0, moveDt = 0.0, addAt = 0.0;
    int pendingAddRow = -1;                       // a Draw click on a lane: its editor opens once it's clear it isn't a double-click
    double pendingAddAt = 0.0, pendingAddWhen = 0.0;

    // what the page says along the bottom of its pane
    juce::String note;
    double noteUntil = 0.0;
    bool noteStays = false;
    /** The Song menu's tools (Parts from markers, Flashes from the drums, the starter light show): shared with the old
        interface. What they say comes up along the bottom. */
    sl::ui::SongTools tools { processor };
    std::function<void (double)> oldStarterShow;   // who + Song asked before (the old Timeline tab): it asks again once this page is gone
    const void* oldStarterOwner = nullptr;
};

}
