#include "TubeTimeline.h"
#include "SongTools.h"
#include "HostText.h"
#include "AppHost.h"

namespace sl::tube
{

using namespace sl::app;

namespace
{
    TimelinePage* thePage = nullptr;   // the one on the screen, for the scripts

    /** A test run (HEDRON_APP_SETTINGS) starts in Lights whatever the last run left, as the old Timeline tab does. */
    bool keepsTimelineMode() { return juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SETTINGS", {}).isEmpty(); }
    double nowSeconds() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }
}

TimelinePage::TimelinePage (Frontend& f) : Page (f)
{
    // what the old Timeline tab keeps, under the same names: both interfaces open the way the other was left
    auto& st = sl::ui::uiSettings();
    gridQN = st.getDoubleValue ("timelineGrid", 0.0);
    padFilter = st.getValue ("timelinePadFilter", "*used");
    paintPattern = juce::jlimit (0, (int) hitPatterns().size() - 1, st.getIntValue ("timelinePattern", 0));
    linkRepeats = st.getBoolValue ("timelineLink", true);
    const auto mode = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_TIMELINE_MODE", {});
    showMode = mode.isNotEmpty() ? mode != "lights" : keepsTimelineMode() && st.getValue ("timelineMode") == "show";
    loopRec = st.getBoolValue ("timelineLoopRec", false);
    quantizeRec = st.getBoolValue ("timelineQuantizeRec", true);
    stageShown = st.getBoolValue ("tubeTimelineStage", false);
    // (the tube's own: its rows and its stage pane are measured in its own pixels)
    audioH = juce::jlimit (minAudioH, maxAudioH, st.getIntValue ("tubeTimelineAudioHeight", usualAudioH));
    spectrogram = st.getBoolValue ("timelineSpectrogram", false);
    padRowH = juce::jlimit (12, 36, st.getIntValue ("tubeTimelineRowHeight", 12) / 6 * 6);
    stageW = juce::jlimit (minStageW, maxStageW, st.getIntValue ("tubeTimelineStageWidth", 192));
    padColours.fill (juce::Colours::white);
    thePage = this;

    tools.say = [this] (const juce::String& m) { say (m); stale = true; };
    tools.onChanged = [this] { stale = true; };
    tools.onShowMe = [this] { front.setTab (Frontend::tabTimeline); };
    tools.askReplace = [this] (const juce::String& title, const juce::String& text, std::function<void()> yes)
    {
        front.ask (title, text, { Answer { "Replace", "check", [yes] { yes(); }, true }, Answer { "Keep", "close", {}, false } });
    };
    // the app's + Song asks for a starter light show here (and the old Timeline tab again once the tube is gone)
    oldStarterShow = sl::appStarterShow();
    oldStarterOwner = sl::appStarterShowOwner();
    sl::appStarterShow() = [this] (double t) { tools.makeStarterShow (t, sl::ui::SongTools::StarterFrom::NewSong); };
    sl::appStarterShowOwner() = this;
    // REAPER's Undo (Cmd+Z anywhere) took back one of the timeline's changes (the plugin)
    processor.getReaper().onHostUndo = [this] (const juce::String& name, bool redo)
    {
        say ((redo ? "Redone: " : "Undone: ") + name.fromFirstOccurrenceOf ("Hedron: ", false, false));
        stale = true;
    };
}

TimelinePage::~TimelinePage()
{
    if (recording)
    {
        // gone while recording: nothing is written, and the loop is as it was
        processor.setRecordingPresses (false);
        if (loopChanged) processor.getReaper().setLoop (oldLoopStart, oldLoopEnd, oldRepeat);
    }
    if (pressedPad >= 0) processor.flashReleased (pressedPad);
    if (sl::appStarterShowOwner() == this) { sl::appStarterShow() = oldStarterShow; sl::appStarterShowOwner() = oldStarterOwner; }
    processor.getReaper().onHostUndo = nullptr;
    if (thePage == this) thePage = nullptr;
}

//==============================================================================
void TimelinePage::say (const juce::String& message)
{
    const auto m = forHost (message);
    // it goes after a while (longer ones stay longer); a warning, or what to do next, stays until clicked away
    const bool warning = m.containsIgnoreCase ("couldn't") || m.containsIgnoreCase ("can't") || m.containsIgnoreCase ("no room")
                         || m.containsIgnoreCase ("too many") || m.containsIgnoreCase ("first") || m.containsIgnoreCase ("needs")
                         || m.startsWithIgnoreCase ("no ") || m.containsIgnoreCase ("is full");
    noteStays = warning || m.contains ("Parts from markers") || m.containsIgnoreCase ("press ");
    note = m;
    noteUntil = nowSeconds() + juce::jlimit (5.0, 15.0, 3.0 + 0.06 * m.length());
}

juce::String TimelinePage::editSet (const juce::String& undoName, const std::function<juce::String (ShowSet&)>& fn)
{
    if (app == nullptr) return "Only in the Hedron app (REAPER has these in the plugin).";
    auto next = app->set();
    if (const auto why = fn (next); why.isNotEmpty()) return why;
    app->edit (undoName, [&next] (ShowSet& s) { s = std::move (next); });
    stale = true;
    return {};
}

void TimelinePage::undo (bool redo)
{
    // the newest change, the light show's or the set's: the app's one history, as the old Timeline tab's Z
    const auto name = processor.getReaper().undoInOrder (redo);
    selection.clear();
    stale = true;
    say (name.isNotEmpty() ? juce::String (redo ? "Redone: " : "Undone: ") + name.fromFirstOccurrenceOf ("Hedron: ", false, false)
                           : juce::String (redo ? "Nothing to redo." : "Nothing to undo."));
}

void TimelinePage::clearPicks()
{
    selection.clear(); partSelection.clear(); midiSelection.clear(); countSelection.clear(); saySelection.clear(); clipSelection.clear();
}

void TimelinePage::pickOnly (const MidiKey* change, const double* count, const double* word)
{
    clearPicks();
    if (change != nullptr) midiSelection.push_back (*change);
    if (count != nullptr) countSelection.push_back (*count);
    if (word != nullptr) saySelection.push_back (*word);
}

void TimelinePage::setShowMode (bool on)
{
    if (on == showMode) return;
    if (on && app == nullptr) return;   // (the plugin: REAPER has the rest of the show)
    if (on && recording) stopRecording();   // (Record is the pads': Show has no rows for them)
    showMode = on;
    if (keepsTimelineMode()) sl::ui::uiSettings().setValue ("timelineMode", on ? "show" : "lights");
    clearPicks();
    if (on) markMode = false;
    if (on && tool == Tool::Paint) tool = Tool::Draw;
    rowScroll = 0;
}

void TimelinePage::setTool (Tool t) { tool = (showMode && t == Tool::Paint) ? Tool::Draw : t; }

//==============================================================================
// what the page shows, read from the host and the set

void TimelinePage::refresh()
{
    auto& reaper = processor.getReaper();
    const double now = nowSeconds();
    const int change = reaper.changeCount(), patch = processor.getPatchVersion(), doc = app != nullptr ? app->doc.changeCount() : 0;
    if (! stale && change == lastChange && patch == lastPatch && doc == lastDoc && now - lastRead < 2.0) return;
    stale = false; lastChange = change; lastPatch = patch; lastDoc = doc; lastRead = now;

    TimelineData d;
    connected = reaper.read (d);
    const auto was = problem;
    problem = connected ? juce::String() : reaper.problem();
    if (problem.isNotEmpty() && problem != was) say (problem);
    data = std::move (d);

    partColours.clear();
    processor.readShow ([&] (const Show& s)
    {
        flash0 = s.midiIn.flashFirstNote;
        channel = s.midiIn.channel > 0 ? s.midiIn.channel - 1 : 0;
        lanes = buildLanes (data, s);
        for (const auto& b : lanes.parts) partColours.push_back (lookColour (s, b.preset));
        for (int i = 0; i < kNumFlashes && i < (int) s.flashes.size(); ++i)
        {
            const auto& fl = s.flashes[(size_t) i];
            const auto k = (size_t) i;
            padNames[k] = fl.name;
            padDefined[k] = ! fl.isEmpty();
            padLatch[k] = fl.latch;
            padDownbeat[k] = fl.toDownbeat && ! fl.isEmpty();
            padColours[k] = fl.isEmpty() ? juce::Colours::transparentBlack
                          : (fl.part == FlashPart::Position || fl.part == FlashPart::Beam) ? juce::Colours::white : lookColour (s, fl.preset, fl.fixtures);
        }
        groups = padGroups (s);
    });
    if (connected) processor.timelineHits = (int) lanes.hits.size();
    if (! padFilter.isEmpty() && padFilter != "*used" && std::none_of (groups.begin(), groups.end(), [this] (const PadGroup& g) { return g.name == padFilter; }))
        padFilter = {};

    // the show's lanes: one per MIDI track, the count-ins, the words, the audio tracks with clips (the app's set: the
    // plugin has none, REAPER has them)
    static const ShowSet noSet;
    const auto& set = app != nullptr ? app->set() : noSet;
    midiLanes.clear(); countIns.clear(); audioLanes.clear();
    for (int i = 0; i < (int) set.tracks.size(); ++i)
    {
        const auto& t = set.tracks[(size_t) i];
        if (t.kind == SetTrack::Kind::Midi)
        {
            MidiLane lane;
            lane.track = i; lane.trackName = t.name; lane.name = midiLaneName (t.name); lane.device = t.midiDevice;
            lane.channel = t.midiChannel; lane.playOffset = t.playOffset; lane.muted = t.muted;
            lane.model = helixModel (t.name, t.midiDevice);
            lane.changes = allMidiChanges (t);
            for (const auto& c : lane.changes) { lane.longText.push_back (midiChangeLabel (c, lane.model, false)); lane.shortText.push_back (midiChangeLabel (c, lane.model, true)); }
            midiLanes.push_back (std::move (lane));
        }
        else if (t.kind == SetTrack::Kind::Audio && ! t.clips.empty())
        {
            AudioLane lane;
            lane.track = i; lane.name = t.name;
            lane.role = t.ownOutputs ? juce::String ("own outputs") : juce::String (roleName (t.role));
            for (const auto& c : t.clips)
                lane.clips.push_back ({ c, set.resolve (c.file), c.name.isNotEmpty() ? c.name : set.resolve (c.file).getFileNameWithoutExtension() });
            audioLanes.push_back (std::move (lane));
        }
    }
    for (const auto& c : set.countIns)
    {
        CountBlock b;
        b.count = c;
        b.beats = countInBeatTimes (set.tempo, c);
        int num = 4, den = 4;
        set.tempo.timeSigAt (c.time + 1.0e-6, num, den);
        b.end = set.tempo.qnToTime (set.tempo.timeToQN (c.time) + c.beats * 4.0 / juce::jmax (1, den));
        b.label = countInLabel (c);
        countIns.push_back (std::move (b));
    }
    words = set.spokenWords;

    projectEnd = 0.0;
    for (const auto& m : data.markers) projectEnd = juce::jmax (projectEnd, m.region ? m.end : m.time);
    for (const auto& it : data.items) projectEnd = juce::jmax (projectEnd, it.end);
    for (const auto& l : audioLanes) for (const auto& c : l.clips) projectEnd = juce::jmax (projectEnd, c.clip.position + c.clip.length);

    // picks whose things are gone let go
    std::erase_if (midiSelection, [this] (const MidiKey& k)
    {
        for (const auto& lane : midiLanes)
            if (lane.track == k.track)
                for (const auto& c : lane.changes) if (MidiKey { k.track, c } == k) return false;
        return true;
    });
    std::erase_if (countSelection, [this] (double t) { return std::none_of (countIns.begin(), countIns.end(), [t] (const CountBlock& b) { return std::abs (b.count.time - t) < 1.0e-6; }); });
    std::erase_if (saySelection, [this] (double t) { return std::none_of (words.begin(), words.end(), [t] (const SpokenWord& w) { return std::abs (w.time - t) < 1.0e-6; }); });
    std::erase_if (clipSelection, [this] (const ClipKey& k)
    {
        for (const auto& lane : audioLanes)
            if (lane.track == k.track)
                for (const auto& c : lane.clips) if (keyOf (lane.track, c.clip) == k) return false;
        return true;
    });
    std::erase_if (selection, [this] (const NoteKey& k) { return std::none_of (lanes.hits.begin(), lanes.hits.end(), [&] (const PadHit& h) { return NoteKey { h.start, flash0 + h.pad } == k; }); });
    std::erase_if (partSelection, [this] (const NoteKey& k) { return std::none_of (lanes.parts.begin(), lanes.parts.end(), [&] (const PartBlock& b) { return NoteKey { b.start, b.pitch } == k; }); });
}

bool TimelinePage::inSong (double t) const
{
    const auto songs = host.songs();
    return std::any_of (songs.begin(), songs.end(), [t] (const SongInfo& s) { return t >= s.start - 1.0e-6 && t < s.end - 1.0e-6; });
}

int TimelinePage::currentItem() const
{
    int best = -1;
    for (int i = 0; i < (int) data.items.size(); ++i)
        if (data.items[(size_t) i].start <= playhead + 1.0e-6) best = i;
    if (best < 0 && ! data.items.empty()) best = 0;
    return best;
}

double TimelinePage::timeOfBar (int bar, int beat) const
{
    for (const auto& l : data.grid)
        if (l.bar == bar && l.beat == beat - 1) return l.time;
    return -1.0;
}

//==============================================================================
// the view: zoom, scroll, the grid

double TimelinePage::pixelsPerQN() const
{
    const double t0 = xt (px0);
    auto it = std::upper_bound (data.grid.begin(), data.grid.end(), t0, [] (double t, const GridLine& l) { return t < l.time; });
    if (it != data.grid.begin()) --it;
    for (; it != data.grid.end() && std::next (it) != data.grid.end(); ++it)
    {
        const auto next = std::next (it);
        if (next->time > it->time) return (next->time - it->time) * pps / (it->beatQN > 0 ? it->beatQN : 1.0);
    }
    return 0.5 * pps;   // no grid: 120 bpm
}

double TimelinePage::effectiveGrid() const
{
    if (std::abs (gridQN) > 1.0e-9) return gridQN;
    const double perQN = pixelsPerQN();
    for (double qn : { 0.125, 0.25, 0.5, 1.0, 2.0 })
        if (qn * perQN >= 9.0) return qn;   // room between the lines, so the grid doesn't turn into a fence
    return -1.0;   // only bars
}

void TimelinePage::keepInView (double t)
{
    const double w = (double) pw / pps;
    if (t < viewStart + w * 0.05 || t > viewStart + w * 0.8) viewStart = t - w * 0.25;
    viewStart = juce::jmax (-w * 0.05, viewStart);
}

void TimelinePage::zoom (double factor, int aroundX)
{
    if (aroundX < px0) aroundX = tx (playhead) > px0 && tx (playhead) < px0 + pw ? tx (playhead) : px0 + pw / 2;
    const double anchor = xt (aroundX);
    pps = juce::jlimit (0.25, 1000.0, pps * factor);
    viewStart = anchor - (double) (aroundX - px0) / pps;
}

void TimelinePage::fitSong()
{
    double a = 0.0, b = 0.0;
    if (const int i = currentItem(); i >= 0) { a = data.items[(size_t) i].start; b = data.items[(size_t) i].end; }
    // the song's own stretch when the set says it (its audio can be longer than its light show's notes); before
    // the first song: the first one
    bool inside = false;
    for (const auto& m : data.markers) if (m.region && playhead >= m.time - 1.0e-6 && playhead < m.end) { a = m.time; b = m.end; inside = true; }
    if (! inside && b <= a)
        for (const auto& m : data.markers) if (m.region && m.end > playhead) { a = m.time; b = m.end; break; }
    if (b <= a) return;
    const double len = juce::jmax (1.0, b - a);
    pps = juce::jlimit (0.25, 1000.0, (double) (pw - 10) / (len * 1.02));
    viewStart = a - len * 0.01;
}

void TimelinePage::clampScroll() { rowScroll = juce::jlimit (0, juce::jmax (0, rowsTotal - bodyH), rowScroll); }

void TimelinePage::seekTo (double t, bool showPart)
{
    host.seek (t);
    // stopped: the lights show that part, so a click previews it (playing, the part notes do it anyway)
    if (showPart && ! playing)
        if (auto* b = partAt (t + 1.0e-6); b != nullptr && b->song >= 0 && b->part >= 0)
        {
            processor.goToPart (b->song, b->part);
            processor.getEngine().setLookSpeed (speedForVelocity (b->velocity));
        }
}

void TimelinePage::setTimeSelection (double a, double b)
{
    selStart = a; selEnd = b;
    processor.getReaper().setTimeSelection (a, b);
}

void TimelinePage::setInOut (bool in)
{
    // where you are: the playhead while playing, else the cursor, on the grid
    const double p = snapNearest (playing ? playhead : editCursor, false);
    double s = selStart, e = selEnd;
    if (in) { markIn = p; s = p; e = selEnd > p ? selEnd : p; }
    else
    {
        e = p;
        if (markIn >= 0.0 && markIn < p) s = markIn;
        else if (! (selEnd > selStart && selStart < p)) s = p;
    }
    setTimeSelection (s, e);
    say (e > s ? "Time selection: bar " + barOf (s) + " to " + barOf (e) + (in ? ". O sets where it ends." : ".")
               : "In at bar " + barOf (s) + ". Now O where it should end.");
}

//==============================================================================
// the rows under the parts

void TimelinePage::layoutRows()
{
    rows.clear();
    int y = 0;
    auto add = [&] (Row::Kind k, int index, int h, const juce::String& name) { rows.push_back ({ k, index, y, h, name }); y += h; };
    if (showMode)
    {
        for (int i = 0; i < (int) midiLanes.size(); ++i) add (Row::Midi, i, 30, midiLanes[(size_t) i].name);
        add (Row::Counts, 0, 18, "Count-ins");
        add (Row::Say, 0, 18, "Say");
        for (int i = 0; i < (int) audioLanes.size(); ++i) add (Row::Audio, i, audioH, audioLanes[(size_t) i].name);
    }
    else
    {
        // the pads under their groups (the lights they hit), as the pad filter has them
        const bool usedOnly = padFilter == "*used";
        bool anyUsed = false;
        for (int i = 0; i < kNumFlashes; ++i) anyUsed = anyUsed || lanes.hitsPerPad[(size_t) i] > 0;
        auto shownPad = [&] (int pad) { return usedOnly && anyUsed ? lanes.hitsPerPad[(size_t) pad] > 0 : true; };
        auto addGroup = [&] (const juce::String& name, const std::vector<int>& pads)
        {
            std::vector<int> keep;
            for (int p : pads) if (juce::isPositiveAndBelow (p, kNumFlashes) && shownPad (p)) keep.push_back (p);
            if (keep.empty()) return;
            add (Row::Header, (int) rows.size(), padRowH, name);
            for (int p : keep) add (Row::Pad, p, padRowH, padNames[(size_t) p]);
        };
        std::array<bool, kNumFlashes> listed {};
        for (const auto& g : groups)
        {
            for (int p : g.pads) if (juce::isPositiveAndBelow (p, kNumFlashes)) listed[(size_t) p] = true;
            if (padFilter.isEmpty() || usedOnly || padFilter == g.name) addGroup (g.name, g.pads);
        }
        std::vector<int> rest;   // notes on pads that have no look (or no group yet)
        for (int i = 0; i < kNumFlashes; ++i)
            if (! listed[(size_t) i] && lanes.hitsPerPad[(size_t) i] > 0) rest.push_back (i);
        if (padFilter.isEmpty() || usedOnly) addGroup ("Pads without a look", rest);
    }
    rowsTotal = y;
}

int TimelinePage::rowAt (int y) const
{
    if (y < bodyY || y >= bodyY + bodyH) return -1;
    const int rel = y - bodyY + rowScroll;
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rel >= rows[(size_t) i].y && rel < rows[(size_t) i].y + rows[(size_t) i].h) return i;
    return -1;
}

const TimelinePage::Row* TimelinePage::findRow (Row::Kind k, int index) const
{
    for (const auto& r : rows) if (r.kind == k && (k == Row::Counts || k == Row::Say || r.index == index)) return &r;
    return nullptr;
}

//==============================================================================
void TimelinePage::arm (Region& r)
{
    r.anyButton = true;   // the middle button pans, the right one erases (onDown sees which)
    r.down = [this] (const Pointer& m, const juce::ModifierKeys& k) { onDown (m, k); };
    r.drag = [this] (const Pointer& m, const juce::ModifierKeys& k) { onDrag (m, k); };
    r.up = [this] { onUp(); };
    r.dbl = [this] { onDbl(); };
    r.context = [this] { onContext(); };
    r.wheel = [this] (float dy, const juce::ModifierKeys& k) { onWheel (dy, k); };
}

void TimelinePage::toolbar (Ui& u, int x, int y, int w)
{
    const auto& c = u.c;
    struct B { const char* id; const char* label; const char* icon; bool on; int group; std::function<void()> act; juce::String tip; };
    std::vector<B> tools;
    auto addTool = [&] (const char* id, const char* label, const char* icon, Tool t, const juce::String& tip)
    {
        tools.push_back ({ id, label, icon, tool == t, 1, [this, t] { setTool (t); }, tip });
    };
    addTool ("toolselect", "Select", "pointer", Tool::Select, "Select (S): click one, or drag a box around several; drag them to move");
    addTool ("tooldraw", "Draw", "pencil", Tool::Draw, showMode ? "Draw (D): click a lane to add a change, a count-in or a word" : "Draw (D): click a row to add a hit, drag for a longer one; drag a hit's end for its length");
    if (! showMode)
    {
        addTool ("toolpaint", "Paint", "paint", Tool::Paint, "Paint (B): drag along a row for a run of hits, on every grid step or in the rhythm chosen");
        // (what Paint lays down: beside it while it is the tool; the grid step is the grid's, at the left)
        if (tool == Tool::Paint)
            tools.push_back ({ "toolpaintopts", "", "chevdown", false, 1, nullptr,
                               "What Paint lays down: every grid step, quarters, 8ths, 16ths, a rhythm" });
    }
    addTool ("toolerase", "Erase", "erase", Tool::Erase, "Erase (E): click or drag over what should go");
    if (! showMode)
    {
        tools.push_back ({ "link", "Link", "link", linkRepeats, 2, [this] { linkRepeats = ! linkRepeats; sl::ui::uiSettings().setValue ("timelineLink", linkRepeats); },
                           "Link repeats: hits added, moved or taken out in a part change the same way wherever else that part comes in the song" });
        // (Record, the pads played into the song, is on Mark's right-click; while a take runs it stands here, red)
        if (recording)
            tools.push_back ({ "tlrec", "Recording", "rec", true, 2, [this] { toggleRecording(); }, "Recording: press again (or stop) to write the take" });
        tools.push_back ({ "mark", "Mark", "flag", markMode, 2, [this] { markMode = ! markMode; if (markMode) say ("Mark mode: play the song. A new part: press 1 (calm) to 5 (loudest) where it starts. A part that comes again: press its letter, A, B..."); },
                           "Mark mode: while the song plays, 1 to 5 puts a part marker on the nearest bar; a letter marks a part that comes again. Right-click: record the pads" });
    }
    tools.push_back ({ "tlsong", "Song", "note", false, 3, nullptr, "Make the song's parts from its markers, a starter light show, flashes from the drums" });

    // what doesn't fit loses its word: first the tools, then the caption, then Link and Mark,
    // then Stage, then Song
    auto modesW = [] (int level) { return Ui::btnW ("Show") + 3 + Ui::btnW ("Lights") + 7 + 18; };
    auto bare = [] (const B& b, int level)
    {
        return juce::String (b.label).isEmpty() || (b.group == 1 && level >= 1) || (b.group == 4 && level >= 2) || (b.group == 2 && level >= 4)
               || (b.group == 3 && level >= 6);
    };
    auto need = [&] (int level)
    {
        int n = Ui::btnW ("Follow") + 3 + 84 + 7, g = 1;
        for (const auto& b : tools) { n += (b.group != g ? 7 : 0) + (bare (b, level) ? 18 : Ui::btnW (b.label)) + 3; g = b.group; }
        return n + 6 + (level >= 3 ? 0 : 36) + modesW (level);
    };
    int level = 0;
    while (level < 6 && need (level) > w) ++level;

    int bx = x;
    {
        BtnOpts o; o.on = follow; o.act = [this] { follow = ! follow; }; o.tip = "The view follows the playhead (scrolling away while it plays switches this off until the next play)";
        bx += u.btn ("follow", bx, y, "Follow", o) + 3;
        juce::StringArray names; int cur = 0;
        const auto& sizes = gridSizes();
        for (int i = 0; i < (int) sizes.size(); ++i) { names.add (sizes[(size_t) i].name); if (std::abs (sizes[(size_t) i].qn - gridQN) < 1.0e-6) cur = i; }
        bx += u.choice ("grid", bx, y, 84, names, cur, [this] (int i)
        {
            const auto& gs = gridSizes();
            if (! juce::isPositiveAndBelow (i, (int) gs.size())) return;
            gridQN = gs[(size_t) i].qn;
            sl::ui::uiSettings().setValue ("timelineGrid", gridQN);
        }, "Grid: the lines drawn and what clicks snap to (Alt: no snapping). Adaptive gets finer as you zoom in") + 3;
    }
    int group = 1;
    u.s.vline (bx, y, 18, c.line); bx += 4;
    for (const auto& b : tools)
    {
        if (b.group != group) { u.s.vline (bx, y, 18, c.line); bx += 4; group = b.group; }
        BtnOpts o; o.icon = b.icon; o.on = b.on; o.tip = b.tip; o.act = b.act;
        if (juce::String (b.id) == "tlsong") o.act = [this, bx, y] { songMenu (bx, y + 18); };
        if (juce::String (b.id) == "toolpaintopts") o.act = [this, bx, y] { patternMenu (bx, y + 18); };
        if (juce::String (b.id) == "tlrec" && recording)
        {
            // red while it records, blinking
            const bool blink = u.still || std::fmod (u.now, 1.0) < 0.6;
            o.fill = blink ? c.badsel : c.bad; o.fillHi = c.badhi; o.onText = c.white;
        }
        const int bw = u.btn (b.id, bx, y, bare (b, level) ? juce::String() : juce::String (b.label), o);
        if (juce::String (b.id) == "mark") if (auto* r = u.lastRegion()) r->context = [this, bx, y] { recordMenu (bx, y + 18); };
        bx += bw + 3;
    }
    int rx = x + w;
    {
        if (app != nullptr) {   // (Show: the app's set; the plugin's is REAPER's)
        BtnOpts o; o.on = ! showMode; o.act = [this] { setShowMode (false); }; o.tip = "Lights: the light show, its parts and the flash pads' hits";
        rx -= Ui::btnW ("Lights"); u.btn ("viewlights", rx, y, "Lights", o); rx -= 3;
        BtnOpts q; q.on = showMode; q.act = [this] { setShowMode (true); };
        q.tip = "Show: what else happens in the songs: the MIDI devices' changes, count-ins, words said, and the songs' audio";
        rx -= Ui::btnW ("Show"); u.btn ("viewshow", rx, y, "Show", q);
        if (level < 3) { u.txr (rx - 6, y + 3, "View", c.dim); rx -= 30; }
        rx -= 7;
        }
        BtnOpts st; st.on = stageShown || front.stageOut(); st.icon = "eye";
        st.act = [this]
        {
            // (with its own window open: back here)
            if (front.stageOut()) { front.setStageOut (false); stageShown = true; }
            else stageShown = ! stageShown;
            sl::ui::uiSettings().setValue ("tubeTimelineStage", stageShown);
        };
        st.tip = stageShown ? "The visualizer, next to the timeline: click to hide it (drag the gap between them to make it wider or narrower)"
                            : "Show the visualizer next to the timeline: the lights as they are now";
        rx -= 18; u.btn ("tlstage", rx, y, {}, st);   // (a sign: the word is too long up here)
    }
}

//==============================================================================
void TimelinePage::draw (Ui& u, int x, int y, int w, int h)
{
    ui = &u;
    auto& s = u.s; const auto& c = u.c;
    refresh();

    // the transport: the view goes along while it plays (Follow), and with a jump even without
    {
        auto& reaper = processor.getReaper();
        const auto t = reaper.transport();
        const bool cursorMoved = std::abs (t.editCursor - lastEditCursor) > 1.0e-6;
        const bool jumped = std::abs (t.playPosition - playhead) > 1.0 && (! t.playing || t.playPosition < playhead || t.playPosition - playhead > 2.0);
        if (t.playing && ! playing) follow = true;   // (each play follows again: scrolling away while it played only turned it off for that time)
        playhead = t.playPosition; editCursor = t.editCursor; playing = t.playing;
        if (gesture == Gesture::None && ((follow && (playing || cursorMoved)) || jumped) && lastEditCursor >= 0.0) keepInView (playhead);
        lastEditCursor = editCursor;
        if (gesture != Gesture::TimeSelect) reaper.getTimeSelection (selStart, selEnd);
    }

    if (pendingAddRow >= 0 && u.now >= pendingAddWhen)
    {
        // a Draw click on a show lane a moment ago, and no second click: its editor
        const int row = std::exchange (pendingAddRow, -1);
        if (showMode && juce::isPositiveAndBelow (row, (int) rows.size()) && ! front.sheetOpen())
        {
            const auto& r = rows[(size_t) row];
            if (r.kind == Row::Counts) openCountInEditor (-1, pendingAddAt);
            else if (r.kind == Row::Say) openSayEditor (-1, pendingAddAt);
            else if (r.kind == Row::Midi) openMidiEditor (r.index, -1, pendingAddAt);
        }
    }

    toolbar (u, x, y - 6, w);
    y += 24; h -= 24;
    if (markMode && ! showMode) { markRow (u, x, y - 6, w); y += 24; h -= 24; }
    h -= 6;   // what the page says sits on the pane's bottom line, as its title sits on the top one
    recordTick();

    // the stage, on the right, when there is room for it next to the timeline (not while it has a window of its own)
    if (stageShown && ! front.stageOut())
    {
        const int sw = juce::jmin (stageW, w - 6 - 400);
        if (sw >= 120)
        {
            // its left edge (the gap between it and the timeline) is dragged to make it wider or narrower
            const int right = x + w;
            auto& edge = u.region ("stageedge", right - sw - 7, y, 8, h);
            edge.cursor = Region::ew;
            edge.tip = "Drag to make the visualizer wider or narrower (the timeline gets the rest)";
            auto to = [this, right] (const Pointer& m, const juce::ModifierKeys&) { stageW = juce::jlimit (minStageW, maxStageW, right - m.x - 3); };
            edge.down = [] (const Pointer&, const juce::ModifierKeys&) {};
            edge.drag = to;
            edge.up = [this] { sl::ui::uiSettings().setValue ("tubeTimelineStageWidth", stageW); };
            stagePane (u, right - sw, y, sw, h);
            w -= sw + 6;
        }
    }

    // the pane: the song the playhead is in, the view's own controls in its frame
    juce::String songName;
    {
        int item = currentItem();
        if (item < 0 || playhead >= data.items[(size_t) item].end - 1.0e-6)
            for (const auto& m : data.markers)
                if (m.region && playhead >= m.time && playhead < m.end && m.name.trim().isNotEmpty()) { songName = m.name.trim(); item = -1; break; }
        if (item >= 0)
        {
            const int song = item < (int) lanes.itemSong.size() ? lanes.itemSong[(size_t) item] : -1;
            processor.readShow ([&] (const Show& sh) { if (juce::isPositiveAndBelow (song, (int) sh.songs.size())) songName = sh.songs[(size_t) song].name; });
            if (songName.isEmpty()) songName = data.items[(size_t) item].name;
        }
    }
    std::vector<PaneTab> tabs;
    const int px = x + w - 12, py = y;
    if (! showMode)
    {
        if (tool == Tool::Paint)
        {
            PaneTab t; t.id = "pattern"; t.label = Ui::fit (hitPatterns()[(size_t) paintPattern].name, w >= 640 ? 24 : 10); t.act = [this, px, py] { patternMenu (px, py + 6); };
            t.tip = "What Paint lays down: a hit on every grid step, or a rhythm, bar by bar";
            tabs.push_back (t);
        }
        PaneTab t; t.id = "padfilter"; t.label = padFilter.isEmpty() ? juce::String ("All pads") : padFilter == "*used" ? juce::String ("Used pads") : Ui::fit (padFilter, 12);
        t.act = [this, px, py] { padFilterMenu (px, py + 6); }; t.tip = "Which pads have rows: every pad, the ones the set uses, or one group of lights";
        tabs.push_back (t);
    }
    else if (! audioLanes.empty())
    {
        PaneTab t; t.id = "spectrogram"; t.label = w >= 640 ? "Spectrogram" : "Pitches"; t.on = spectrogram;
        t.act = [this] { spectrogram = ! spectrogram; sl::ui::uiSettings().setValue ("timelineSpectrogram", spectrogram); };
        t.tip = spectrogram ? "The sound as a waveform again: how loud it is" : "The sound as a spectrogram: which pitches when, low at the bottom, brighter is louder (a kick: a streak at the bottom). Alt + wheel: taller";
        tabs.push_back (t);
    }
    {
        PaneTab f; f.id = "zoomfit"; f.icon = "search"; f.label = "Fit"; f.act = [this] { fitSong(); }; f.tip = "The whole song in view (F)"; tabs.push_back (f);
        PaneTab o; o.id = "zoomout"; o.icon = "minus"; o.label = "Out"; o.act = [this] { zoom (1.0 / 1.5); }; o.tip = "Zoom out (Ctrl + wheel)"; tabs.push_back (o);
        PaneTab i; i.id = "zoomin"; i.icon = "plus"; i.label = "In"; i.act = [this] { zoom (1.5); }; i.tip = "Zoom in (Ctrl + wheel)"; tabs.push_back (i);
    }
    int tabsW = 0; for (const auto& t : tabs) tabsW += textWidth (t.label) + 12 + (t.icon != nullptr ? 15 : 0);
    // hits are picked: what can be done with them, where the pane's title is
    std::vector<PaneTab> picks;
    if (! showMode && ! selection.empty())
    {
        const bool signs = w >= 640;
        auto add = [&] (const char* tabId, const char* label, const char* sign, std::function<void()> act, const juce::String& tip)
        {
            PaneTab t; t.id = tabId; t.label = label; t.icon = signs ? sign : nullptr; t.act = std::move (act); t.tip = tip;
            picks.push_back (t);
        };
        add ("selcut", "Cut", "close", [this] { copyHits(); deleteHits(); }, "Take the picked hits out and keep them for Paste (X)");
        add ("selcopy", "Copy", "copy", [this] { copyHits(); }, "Keep the picked hits for Paste (C); V puts them at the cursor");
        add ("selrepeat", "Repeat", "right", [this] { repeatHits(); }, "The picked hits again right after themselves, whole bars at a time (R)");
        add ("seltorepeats", "To repeats", "link", [this] { hitsToRepeats(); }, "Copies the picked hits to wherever else their part comes in the song (the same place in the part)");
        add ("selalternate", "Alternate", "down", [this] { alternateHits(); }, "Every second picked hit (the 2nd, 4th...) moves a row down, so the run alternates between two pads (A)");
    }
    const auto p = u.pane (x, y, w, h, "Timeline ", Ui::fit (songName, juce::jmax (0, (w - 24 - tabsW - 60) / 6)), tabs, {}, picks);

    labelX = p.x; labelW = w >= 640 ? 114 : 90;
    px0 = p.x + labelW; pw = juce::jmax (12, p.x + p.w - px0 - 6);
    rulerY = p.y; partsY = rulerY + rulerH; bodyY = partsY + partsH + 1; bodyH = juce::jmax (0, p.y + p.h - 6 - bodyY);
    if (fitWanted && ! data.grid.empty()) { fitWanted = false; fitSong(); }
    layoutRows();
    clampScroll();
    if (rowsTotal > bodyH)
    {
        // more rows than room: the rows end with a whole one, not cut by the bar along the bottom
        int fit = 0;
        for (const auto& r : rows) if (r.y + r.h - rowScroll <= bodyH) fit = juce::jmax (fit, r.y + r.h - rowScroll);
        if (fit >= bodyH / 2) { bodyH = fit; clampScroll(); }
    }
    const int right = px0 + pw, bottom = bodyY + bodyH;

    if (! connected)
    {
        u.wrap (p.x + 6, p.y + 6, p.w - 12, problem.isNotEmpty() ? forHost (problem) : juce::String ("The timeline can't be read."), c.dim);
        drawNote (u, x, y + h, w);
        return;
    }

    // --- the grid, under everything on the right
    s.clip (px0, rulerY, pw, bottom - rulerY);
    {
        const double t0 = xt (px0), t1 = xt (right), beatPx = pixelsPerQN();
        int barEvery = 1;
        while (beatPx * 4.0 * barEvery < 30.0 && barEvery < 512) barEvery *= 2;
        auto first = std::lower_bound (data.grid.begin(), data.grid.end(), t0 - 1.0, [] (const GridLine& l, double t) { return l.time < t; });
        // room for the beats too (as REAPER's ruler): 28, then 2, 3, 4 between the bar lines
        const auto beatsShown = [] (double px) { return px >= 24.0; };   // (clear of "128" before the 2)
        for (auto it = first; it != data.grid.end() && it->time <= t1; ++it)
        {
            const double itBeatPx = beatPx * (it->beatQN > 0.0 ? it->beatQN : 1.0);
            if (it->beat != 0)
            {
                if (! beatsShown (itBeatPx)) continue;
                const int gx = tx (it->time);
                s.vline (gx, rulerY + 26, rulerH - 26, c.line);
                u.tx (gx + 3, rulerY + 24, juce::String (it->beat + 1), c.line);
                continue;
            }
            const bool labelled = (it->bar - 1) % barEvery == 0;
            if (! labelled && beatPx * 4.0 < 8.0) continue;   // bars too close together: only the numbered ones
            const int gx = tx (it->time);
            if (labelled)
            {
                s.vline (gx, rulerY + 24, bottom - rulerY - 24, c.line);
                u.tx (gx + 3, rulerY + 24, juce::String (it->bar), c.dim);
            }
            else s.vline (gx, partsY, bottom - partsY, c.faint);
        }
        if (const double step = effectiveGrid(); step > 0.0)
            for (double t : gridLinesBetween (data.grid, step, t0, t1))
            {
                auto at = std::lower_bound (data.grid.begin(), data.grid.end(), t - 1.0e-6, [] (const GridLine& l, double v) { return l.time < v; });
                if (at != data.grid.end() && std::abs (at->time - t) < 1.0e-6 && at->beat == 0) continue;   // a bar line, drawn above
                s.dots (tx (t), bodyY, 1, bodyH, c.faint);
            }
    }
    s.unclip();

    drawRuler (u);
    drawParts (u);
    s.hline (p.x, partsY, p.w - 6, c.line);
    s.hline (p.x, bodyY - 1, p.w - 6, c.line);
    u.tx (labelX + 3, partsY + 7, "Parts", c.dim);
    u.region ("partsname", labelX, partsY, labelW - 1, partsH).tip = showMode ? "The light show's parts, to find your way: a click on the lane goes there"
                                                                              : "The light show's parts: click one to go there, drag its edge to move the change, right-click for its look, fades and name";
    if (showMode) drawShowLanes (u); else drawPads (u);
    drawHover (u);
    s.vline (px0 - 1, rulerY, bottom - rulerY, c.line);

    // --- over everything on the right: the time selection, the cursor, the playhead
    s.clip (px0, rulerY, pw, bottom - rulerY);
    if (selEnd > selStart + 1.0e-6)
    {
        const int a = tx (selStart), b = tx (selEnd);
        s.dots (a, rulerY + 24, juce::jmax (1, b - a), 12, c.acc);
        s.dots (a, partsY, 1, bottom - partsY, c.acc); s.dots (b, partsY, 1, bottom - partsY, c.acc);
        s.vline (a, rulerY, rulerH, c.acc); s.vline (b, rulerY, rulerH, c.acc);
    }
    else if (markIn >= 0.0) { const int a = tx (markIn); s.vline (a, rulerY, rulerH, c.acc); s.fill (a, rulerY, 4, 1, c.acc); s.fill (a, rulerY + rulerH - 1, 4, 1, c.acc); }
    if (std::abs (editCursor - playhead) > 1.0e-3) s.dots (tx (editCursor), rulerY, 1, bottom - rulerY, c.dim);
    if (gesture == Gesture::PartMove)
    {
        const int mx = tx (partMoveTo);
        s.vline (mx, partsY, bottom - partsY, c.hot);
        s.fill (mx + 3, partsY + 12, 9 * 6, 12, c.bg); u.tx (mx + 3, partsY + 12, "bar " + barOf (partMoveTo), c.hot);
    }
    {
        const int hx = tx (playhead); const Px hc = playing ? c.run : c.hi;
        s.vline (hx, rulerY, bottom - rulerY, hc);
        s.tri (hx - 3, rulerY, 7, 4, hc, 3);
    }
    s.unclip();

    // --- the bars to scroll with: along the bottom, and down the right when the rows don't fit
    {
        const int by = p.y + p.h - 4;
        const double vis = (double) pw / pps, lo = juce::jmin (0.0, viewStart), hi = juce::jmax (projectEnd + vis * 0.2, viewStart + vis), span = juce::jmax (1.0e-3, hi - lo);
        const int tw = juce::jmax (6, juce::roundToInt ((double) pw * vis / span)), txp = px0 + juce::roundToInt ((double) (pw - tw) * (viewStart - lo) / juce::jmax (1.0e-3, span - vis));
        s.dots (px0, by + 1, pw, 1, c.line);
        s.fill (juce::jlimit (px0, juce::jmax (px0, right - tw), txp), by, tw, 3, u.hot ("tlhscroll") ? c.hi : c.dim);
        auto& r = u.region ("tlhscroll", px0, by - 1, pw, 6);
        r.cursor = Region::ew; r.tip = "Drag to move along the set";
        const int left = px0, wide = pw;
        r.down = [this, left, wide, tw, lo, span, vis] (const Pointer& m, const juce::ModifierKeys&)
        {
            viewStart = lo + juce::jlimit (0.0, 1.0, (double) (m.x - left - tw / 2) / (double) juce::jmax (1, wide - tw)) * juce::jmax (0.0, span - vis);
            if (playing) follow = false;
        };
        r.drag = r.down;
        r.wheel = [this] (float dy, const juce::ModifierKeys& k) { onWheel (dy, k.withFlags (juce::ModifierKeys::shiftModifier)); };
        if (rowsTotal > bodyH && bodyH > 12)
        {
            const int vx = right + 2, max = rowsTotal - bodyH;
            const int th = juce::jmax (6, bodyH * bodyH / rowsTotal), ty = bodyY + (bodyH - th) * rowScroll / juce::jmax (1, max);
            s.dots (vx + 1, bodyY, 1, bodyH, c.line);
            s.fill (vx, ty, 3, th, u.hot ("tlvscroll") ? c.hi : c.dim);
            auto& v = u.region ("tlvscroll", vx - 1, bodyY, 6, bodyH);
            v.cursor = Region::ns; v.tip = "Drag to see the other rows";
            const int top = bodyY, tall = bodyH;
            v.down = [this, top, tall, th, max] (const Pointer& m, const juce::ModifierKeys&)
            {
                rowScroll = juce::jlimit (0, max, juce::roundToInt ((float) (m.y - top - th / 2) / (float) juce::jmax (1, tall - th) * (float) max));
            };
            v.drag = v.down;
        }
    }
    drawNote (u, x, y + h, w);
}

void TimelinePage::drawHover (Ui& u)
{
    // under the pointer: its row, and what a click would add there
    if (gesture != Gesture::None || ! u.mouse.on || front.sheetOpen() || u.menuOpen()) return;
    const int mx = u.mouse.x, my = u.mouse.y;
    if (mx < px0 || mx >= px0 + pw || my < bodyY || my >= bodyY + bodyH) return;
    const auto* under = u.under();
    if (under == nullptr) return;
    const juce::String rid (under->id);
    const int ri = rowAt (my);
    if (ri < 0) return;
    const auto& r = rows[(size_t) ri];
    auto& s = u.s; const auto& c = u.c;
    const int top = rowTop (r);
    const double t = xt (mx);
    s.clip (px0, bodyY, pw, bodyH);
    if (! showMode && r.kind == Row::Pad && (rid.startsWith ("padrow") || rid.startsWith ("hit")))
    {
        s.dots (px0, top, pw, 1, c.line); s.dots (px0, top + r.h - 1, pw, 1, c.line);
        if ((tool == Tool::Draw || tool == Tool::Paint) && rid.startsWith ("padrow"))
        {
            std::vector<PadHit> ghost;
            const int pad = r.index;
            if (tool == Tool::Draw)
            {
                const double a = snapDown (t, false);
                ghost.push_back ({ a, nextGridLine (data.grid, effectiveGrid(), a), pad });
            }
            else
            {
                const auto& patterns = hitPatterns();
                const auto stroke = paintPattern > 0 && paintPattern < (int) patterns.size()
                                      ? patternStroke (data.grid, patterns[(size_t) paintPattern], t, t, flash0 + pad, lanes.hits, pad)
                                      : paintStroke (data.grid, effectiveGrid(), t, t, flash0 + pad, lanes.hits, pad);
                for (const auto& a : stroke) ghost.push_back ({ a.start, a.end, pad });
            }
            holdToDownbeats (ghost, data.grid, padDownbeat);
            for (const auto& g : ghost)
            {
                const int a = tx (g.start), b = juce::jmax (a + 2, tx (g.end));
                s.frame (a, top + 2, b - a, r.h - 4, c.dim, 0, true);
            }
        }
    }
    else if (showMode && tool == Tool::Draw && rid.startsWith ("lane:") && r.kind != Row::Audio)
    {
        const double at = r.kind == Row::Counts ? snapToGrid (data.grid, -1.0, t) : snapNearest (t, false);
        const int a = tx (at);
        s.dots (a, top + 2, 1, r.h - 4, c.dim);
        u.icon ("plus", a + 2, top + 2, c.dim);
    }
    s.unclip();
}

void TimelinePage::stagePane (Ui& u, int x, int y, int w, int h)
{
    std::vector<PaneTab> tabs;
    {
        // (a narrow pane has room for their signs only)
        const bool wordy = w >= 264;
        PaneTab hide; hide.id = "stagehide"; hide.icon = "close"; hide.label = wordy ? "Hide" : "";
        hide.act = [this] { stageShown = false; sl::ui::uiSettings().setValue ("tubeTimelineStage", false); };
        hide.tip = "Hide the visualizer (the eye, at the top, brings it back)";
        PaneTab win; win.id = "stagewindow"; win.icon = "window"; win.label = wordy ? "Window" : "";
        win.act = [this] { front.setStageOut (true); };
        win.tip = "The visualizer in a window of its own, for a second screen (closing the window brings it back here)";
        tabs.push_back (win);
        tabs.push_back (hide);
    }
    // all the way down the column
    const auto p = u.pane (x, y, w, h, w >= 264 ? "Visualizer" : "", {}, tabs);
    front.stage (u, p.x - 3, p.y - 3, p.w + 6, p.h + 6);
}

void TimelinePage::drawNote (Ui& u, int x, int y, int w)
{
    if (note.isEmpty()) return;
    if (! noteStays && nowSeconds() > noteUntil) { note.clear(); return; }
    const auto full = noteStays ? note + "  [x]" : note;
    const int room = (w - 36) / 6;
    const Px col = noteStays ? u.c.warn : u.c.hi;
    if (full.length() <= room)
    {
        u.s.fill (x + 9, y - 7, textWidth (full) + 6, 13, u.c.bg);
        u.tx (x + 12, y - 7, full, col);
        auto& r = u.region ("tlnote", x + 9, y - 7, textWidth (full) + 6, 13);
        r.click = [this] { note.clear(); noteStays = false; };
        r.tip = "Click to put this away";
        return;
    }
    // too long for the line: it goes up over the rows, in lines of whole words (three at most), on its own ground
    juce::StringArray lines;
    juce::String line;
    for (const auto& word : juce::StringArray::fromTokens (full, " ", {}))
    {
        if (word.isEmpty()) continue;
        if (line.isNotEmpty() && line.length() + 1 + word.length() > room) { lines.add (line); line.clear(); }
        line = line.isEmpty() ? word : line + " " + word;
    }
    if (line.isNotEmpty()) lines.add (line);
    if (lines.size() > 3) { lines.removeRange (3, lines.size() - 3); lines.set (2, Ui::fit (lines[2] + " ...", room)); }
    int widest = 0;
    for (auto& l : lines) { l = Ui::fit (l, room); widest = juce::jmax (widest, l.length()); }
    const int top = y - 7 - (lines.size() - 1) * 12, bw = widest * 6 + 6, bh = lines.size() * 12 + 1;
    u.s.fill (x + 9, top, bw, bh, u.c.bg);
    u.s.frame (x + 8, top - 1, bw + 2, bh + 1, u.c.line, 1);
    for (int i = 0; i < lines.size(); ++i) u.tx (x + 12, top + i * 12, lines[i], col);
    auto& r = u.region ("tlnote", x + 8, top - 1, bw + 2, bh + 1);
    r.click = [this] { note.clear(); noteStays = false; };
    r.tip = "Click to put this away";
}

//==============================================================================
// the ruler: the songs, the markers, the bars

void TimelinePage::drawRuler (Ui& u)
{
    auto& s = u.s; const auto& c = u.c;
    {
        auto& r = u.region ("tlruler", px0, rulerY, pw, rulerH);
        arm (r); r.cursor = Region::cross;
        r.tip = "Click to go there, drag to select a stretch of time; right-click for the view's menu. Wheel: scroll, Ctrl + wheel: zoom";
        u.region ("rulername", labelX, rulerY, labelW - 1, rulerH).tip = "The songs, their markers (the parts' words) and the bars";
    }
    u.tx (labelX + 3, rulerY, "Songs", c.dim); u.tx (labelX + 3, rulerY + 12, "Markers", c.dim); u.tx (labelX + 3, rulerY + 24, "Bars", c.dim);
    s.clip (px0, rulerY, pw, rulerH);
    const double t0 = xt (px0), t1 = xt (px0 + pw);
    std::vector<double> markerTimes;
    for (const auto& m : data.markers) if (! m.region) markerTimes.push_back (m.time);
    std::sort (markerTimes.begin(), markerTimes.end());
    for (int i = 0; i < (int) data.markers.size(); ++i)
    {
        const auto& m = data.markers[(size_t) i];
        if (m.region)
        {
            if (m.end < t0 || m.time > t1) continue;
            const int a = tx (m.time), b = tx (m.end);
            const bool on = playhead >= m.time - 1.0e-6 && playhead < m.end;
            s.vline (a, rulerY, 12, c.dim);
            s.hline (a, rulerY + 11, juce::jmax (1, b - a - 2), on ? c.dim : c.line);
            const int lx = juce::jmax (a, px0) + 3;
            u.tx (lx, rulerY - 1, Ui::fit (m.name, (b - lx - 3) / 6), on ? c.hi : c.ink);
        }
        else
        {
            if (m.time < t0 - 30.0 || m.time > t1) continue;
            const int a = tx (m.time);
            auto next = std::upper_bound (markerTimes.begin(), markerTimes.end(), m.time + 1.0e-6);
            const int room = next != markerTimes.end() ? tx (*next) - a - 3 : 220;
            s.vline (a, rulerY + 12, 12, c.dim);
            const auto text = Ui::fit (m.name, juce::jmin (room - 3, 216) / 6);
            if (room >= 24) u.tx (a + 3, rulerY + 12, text, c.ink);
            const int rw = juce::jmax (5, room >= 24 ? textWidth (text) + 5 : 5), rx = juce::jmax (a - 2, px0);
            if (rx < px0 + pw && a + rw > px0)
            {
                auto& r = u.region (id ("marker", i), rx, rulerY + 12, juce::jmin (a - 2 + rw, px0 + pw) - rx, 12);
                arm (r);
                r.tip = "Marker \"" + m.name + "\" at bar " + barOf (m.time) + ": double-click to change its words or remove it (right-click: the same)";
            }
        }
    }
    s.unclip();
}

int TimelinePage::markerAt (int x) const
{
    int best = -1, bestDist = 1 << 30;
    for (int i = 0; i < (int) data.markers.size(); ++i)
    {
        const auto& m = data.markers[(size_t) i];
        if (m.region) continue;
        const int a = tx (m.time), right = a + 3 + juce::jmin (216, textWidth (m.name));
        if (x < a - 3 || x > juce::jmax (right, a + 3)) continue;
        if (const int d = std::abs (x - a); d < bestDist) { bestDist = d; best = i; }
    }
    return best;
}

void TimelinePage::rulerMenu()
{
    std::vector<MenuItem> m;
    auto add = [&] (const juce::String& label, std::function<void()> act, bool on = false, bool off = false)
    {
        MenuItem it; it.label = label; it.act = std::move (act); it.on = on; it.off = off; m.push_back (it);
    };
    add ("Whole song (F)", [this] { fitSong(); });
    add ("Zoom in", [this] { zoom (1.5); });
    add ("Zoom out", [this] { zoom (1.0 / 1.5); });
    if (! showMode)
    {
        add ("Taller rows (Alt + wheel)", [this] { setRowHeight (padRowH + 6); }, false, padRowH >= 36);
        add ("Shorter rows", [this] { setRowHeight (padRowH - 6); }, false, padRowH <= 12);
    }
    else
    {
        add ("Taller audio tracks (Alt + wheel)", [this] { setAudioHeight (audioH + 6); }, false, audioH >= maxAudioH);
        add ("Shorter audio tracks", [this] { setAudioHeight (audioH - 6); }, false, audioH <= minAudioH);
    }
    m.push_back ({});
    add ("Follow the playhead", [this] { follow = ! follow; }, follow);
    m.push_back ({});
    if (! showMode) add ("Paste the copied hits here (V)", [this] { pasteHits(); }, false, clipboard.empty());
    add ("Clear the time selection", [this] { markIn = -1.0; setTimeSelection (0.0, 0.0); }, false, ! (selEnd > selStart));
    ui->menu (std::move (m), ui->mouse.x, ui->mouse.y);
}

void TimelinePage::songMenu (int x, int y)
{
    std::vector<MenuItem> m;
    tools.loadDrumSettings();   // (the old interface may have changed them)
    {
        MenuItem it; it.label = "Parts from markers";
        it.tip = "Makes the song's parts from its markers' words (\"Verse 2 red\", \"Chorus 4 blue chase\": the number is how loud, 1 to 5)";
        it.act = [this] { tools.buildPartsFromMarkers(); };
        m.push_back (it);
    }
    {
        MenuItem it; it.label = "Name the marks...";
        it.tip = "Gives each part marked in the song its words (\"Chorus 4 blue chase\"): every marker of that part gets them";
        it.act = [this] { nameTheMarks(); };
        m.push_back (it);
    }
    m.push_back ({});
    {
        MenuItem it; it.label = "Flashes from the drums...";
        it.tip = "Finds the drum hits in a track (its audio or its MIDI notes) and writes them as flash hits";
        it.act = [this] { drumFlashes(); };
        m.push_back (it);
    }
    {
        MenuItem it; it.label = "Flashes from the drums again (H)"; it.off = ! tools.lastDrums.used;
        it.tip = "Finds the drum hits again with the last settings and writes them as flashes";
        it.act = [this] { drumFlashesAgain(); };
        m.push_back (it);
    }
    m.push_back ({});
    {
        MenuItem it; it.label = "Make a starter light show";
        it.tip = "Listens to the song and makes its parts and, with a drum track, flashes on the snares and the big hits";
        it.act = [this] { makeStarterShow(); };
        m.push_back (it);
    }
    ui->menu (std::move (m), x, y, 0, 18);
}

//==============================================================================
// the pointer

void TimelinePage::onDown (const Pointer& m, const juce::ModifierKeys& k)
{
    mods = k; downX = lastX = m.x; downY = lastY = m.y; dragged = false;
    ghostAdd.clear(); ghostRemove.clear(); midiErase.clear(); marquee = {};
    moveDt = 0.0; downTime = xt (m.x); gesture = Gesture::None;
    downRow = -1; downHit = -1; pendingAddRow = -1;
    if (k.isMiddleButtonDown() || k.isRightButtonDown() || k.isPopupMenu()) { otherButtonDown (m, k); return; }
    const bool free = k.isAltDown();
    if (m.y < partsY)
    {
        // the ruler: a click goes there, a drag selects time
        if (showPickCount() > 0) { midiSelection.clear(); countSelection.clear(); saySelection.clear(); clipSelection.clear(); }
        gesture = Gesture::TimeSelect;
        seekTo (snapNearest (downTime, free), true);
        return;
    }
    if (m.y < bodyY)
    {
        if (showPickCount() > 0) { midiSelection.clear(); countSelection.clear(); saySelection.clear(); clipSelection.clear(); }
        if (showMode) { gesture = Gesture::Seek; host.seek (snapNearest (downTime, free)); }   // Show: the parts are there to find your way
        else partsDown (m, k);
        return;
    }
    if (showMode) showDown (m, k); else { partSelection.clear(); padsDown (m, k); }
}

void TimelinePage::otherButtonDown (const Pointer& m, const juce::ModifierKeys& k)
{
    if (k.isMiddleButtonDown())
    {
        // the middle button drags the view along, sideways and up and down
        gesture = Gesture::Pan;
        panViewStart = viewStart; panRowScroll = rowScroll;
        return;
    }
    // the right button: on the rows it erases (a drag erases more); a hit whose look moves has its menu on a click;
    // anywhere else: the menu of what is there
    if (m.x < px0 || m.y < bodyY) { onContext(); return; }
    const int ri = rowAt (m.y);
    if (ri < 0) return;
    const auto& r = rows[(size_t) ri];
    if (showMode)
    {
        if (r.kind == Row::Audio) { gesture = Gesture::ClipMenu; return; }
        downLaneRow = ri;
        downMark = r.kind == Row::Counts ? countInAt (m.x) : r.kind == Row::Say ? wordAt (m.x) : r.kind == Row::Midi ? midiMarkUnder (r.index, m.x, m.y) : -1;
        gesture = Gesture::MidiErase;
        if (downMark >= 0) midiErase.push_back ({ ri, downMark });
        return;
    }
    if (r.kind != Row::Pad) return;
    downRow = r.index;
    downHit = hitAt (m.x, m.y);
    gesture = downHit >= 0 ? Gesture::HitMenu : Gesture::Erase;
    if (downHit >= 0 && tool == Tool::Erase) { gesture = Gesture::Erase; ghostRemove.push_back (downHit); }
}

void TimelinePage::onDrag (const Pointer& m, const juce::ModifierKeys& k)
{
    mods = k; lastX = m.x; lastY = m.y;
    if (std::abs (m.x - downX) + std::abs (m.y - downY) > 2) dragged = true;
    const bool free = k.isAltDown();
    const double t = xt (m.x);
    if (gesture == Gesture::HitMenu && dragged)
    {
        // a right-button drag from a hit: the eraser after all
        gesture = Gesture::Erase;
        if (downHit >= 0) ghostRemove.push_back (downHit);
    }
    switch (gesture)
    {
        case Gesture::Pan:
            viewStart = panViewStart - (double) (m.x - downX) / pps;
            rowScroll = panRowScroll - (m.y - downY);
            clampScroll();
            if (playing) follow = false;
            break;
        case Gesture::HitMenu: case Gesture::ClipMenu: break;
        case Gesture::Seek: host.seek (snapNearest (t, free)); break;
        case Gesture::TimeSelect:
            if (dragged)
            {
                const double a = snapNearest (juce::jmin (downTime, t), free), b = snapNearest (juce::jmax (downTime, t), free);
                markIn = a;
                setTimeSelection (a, b);
            }
            break;
        case Gesture::MidiMove: case Gesture::MidiErase: case Gesture::MidiMarquee: case Gesture::MidiAdd: case Gesture::CountResize:
            showDrag (m, k); break;
        case Gesture::None: case Gesture::PadPress: break;
        case Gesture::PartSelect: case Gesture::PartMove: case Gesture::PartFade: case Gesture::Marquee: case Gesture::Move:
        case Gesture::Resize: case Gesture::DrawNew: case Gesture::Paint: case Gesture::Erase:
            lightsDrag (m, k); break;
    }
}

void TimelinePage::onUp()
{
    switch (gesture)
    {
        case Gesture::TimeSelect:
            if (dragged && selEnd > selStart) say ("Time selection: bar " + barOf (selStart) + " to " + barOf (selEnd) + ".");
            break;
        case Gesture::MidiMove: case Gesture::MidiErase: case Gesture::MidiMarquee: case Gesture::MidiAdd: case Gesture::CountResize:
            showUp(); break;
        case Gesture::None: case Gesture::Seek: case Gesture::Pan: break;
        case Gesture::HitMenu:
        {
            // (the menu after the frame: this gesture ends first)
            const int hit = downHit;
            gesture = Gesture::None;
            hitMenu (hit);
            break;
        }
        case Gesture::ClipMenu: if (! dragged) showContext (downX, downY); break;
        case Gesture::PadPress: case Gesture::PartSelect: case Gesture::PartMove: case Gesture::PartFade: case Gesture::Marquee: case Gesture::Move:
        case Gesture::Resize: case Gesture::DrawNew: case Gesture::Paint: case Gesture::Erase:
            lightsUp(); break;
    }
    gesture = Gesture::None;
    ghostAdd.clear(); ghostRemove.clear(); midiErase.clear(); marquee = {};
    moveDt = 0.0;
}

void TimelinePage::onDbl()
{
    const int x = ui->mouse.x, y = ui->mouse.y;
    const double t = xt (x);
    gesture = Gesture::None;   // the press before this was the double-click's own
    ghostAdd.clear(); ghostRemove.clear(); marquee = {}; pendingAddRow = -1;
    if (x < px0 || front.sheetOpen()) return;   // (a sheet: the click before this one opened it already)
    if (y < partsY)
    {
        if (y >= rulerY + 12 && y < rulerY + 24) if (const int mk = markerAt (x); mk >= 0) renameMarker (mk);
        return;
    }
    if (y < bodyY)
    {
        if (showMode) return;
        if (const int block = partBlockAt (t); block >= 0) partMenu (block, snapNearest (t, false)); else emptyPartsMenu (snapNearest (t, false));
        return;
    }
    if (showMode) showDbl (x, y);
}

void TimelinePage::onContext()
{
    const int x = ui->mouse.x, y = ui->mouse.y;
    const double t = xt (x);
    if (x < px0) return;
    if (y < partsY)
    {
        if (y >= rulerY + 12 && y < rulerY + 24) if (const int mk = markerAt (x); mk >= 0) { markerMenu (mk); return; }
        rulerMenu();
        return;
    }
    if (y < bodyY)
    {
        if (showMode) { rulerMenu(); return; }
        if (const int block = partBlockAt (t); block >= 0) partMenu (block, snapNearest (t, false)); else emptyPartsMenu (snapNearest (t, false));
        return;
    }
    if (showMode) { showContext (x, y); return; }
    if (const int hit = hitAt (x, y); hit >= 0) hitMenu (hit);
}

void TimelinePage::setRowHeight (int h)
{
    const int was = padRowH;
    padRowH = juce::jlimit (12, 36, h);
    if (padRowH == was) return;
    // the row at the top stays at the top
    rowScroll = rowScroll * padRowH / was;
    sl::ui::uiSettings().setValue ("tubeTimelineRowHeight", padRowH);
}

void TimelinePage::onWheel (float dy, const juce::ModifierKeys& k)
{
    if (k.isCommandDown() || k.isCtrlDown()) { zoom (std::pow (1.0025, (double) dy * 256.0), ui->mouse.x); return; }
    const bool inRows = ui->mouse.y >= bodyY;
    if (k.isAltDown() && showMode) { setAudioHeight (audioH + (dy > 0.0f ? 6 : -6)); return; }
    if (k.isAltDown() && ! showMode) { setRowHeight (padRowH + (dy > 0.0f ? 6 : -6)); return; }
    if (! k.isShiftDown() && inRows && rowsTotal > bodyH)
    {
        rowScroll -= juce::roundToInt (dy * 240.0f);
        clampScroll();
        return;
    }
    viewStart -= (double) dy * 400.0 / pps;
    viewStart = juce::jmax (-(double) pw / pps * 0.05, viewStart);
    if (follow && playing) follow = false;   // scrolled away while it plays: the view isn't pulled back
}

//==============================================================================
bool TimelinePage::keyPressed (const juce::KeyPress& k)
{
    const auto km = k.getModifiers();
    const int code = k.getKeyCode();
    // the letter from the key code: with Cmd held the typed character can be empty
    const auto c = juce::CharacterFunctions::toLowerCase ((juce::juce_wchar) ((code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z') || (code >= '0' && code <= '9')
                                                                                 ? code : (int) k.getTextCharacter()));
    const bool cmd = km.isCommandDown();
    if (! connected) return false;

    if (! showMode && markMode && ! cmd && ! km.isAltDown())
    {
        if (c >= '1' && c <= '5') { dropMarker ((int) (c - '0')); return true; }
        if (c >= 'a' && c <= 'z')
            if (const auto again = songMarkWords(); juce::isPositiveAndBelow ((int) (c - 'a'), (int) again.size())) { dropMarkerWords (again[(size_t) (c - 'a')]); return true; }
    }
    if (showPickCount() > 0 && showKey (k, c)) return true;
    if (! cmd && ! km.isAltDown())
    {
        if (c == 's' || c == '1') { setTool (Tool::Select); return true; }
        if (c == 'd' || c == '2') { setTool (Tool::Draw); return true; }
        if (c == 'b' || c == '3') { setTool (Tool::Paint); return true; }
        if (c == 'e' || c == '4') { setTool (Tool::Erase); return true; }
        if (c == 'f') { fitSong(); return true; }
        if (c == 'i' || c == 'o') { setInOut (c == 'i'); return true; }
        if (c == 'z' && ! km.isShiftDown()) { undo (false); return true; }
        if (c == 'y' || (c == 'z' && km.isShiftDown())) { undo (true); return true; }
    }
    if (k.isKeyCode (juce::KeyPress::escapeKey))
    {
        // first what's picked; with nothing picked, the time selection
        const bool nothing = selection.empty() && partSelection.empty() && showPickCount() == 0;
        if (nothing && ! (selEnd > selStart || markIn >= 0.0)) return false;
        if (nothing) { markIn = -1.0; setTimeSelection (0.0, 0.0); say ("Time selection cleared."); }
        clearPicks();
        return true;
    }
    if (cmd && c == 'z') { undo (km.isShiftDown()); return true; }
    if (! showMode && lightsKey (k, c, cmd)) return true;
    return false;
}

//==============================================================================
// the scripts

juce::String TimelinePage::scriptQuery (const juce::StringArray& q)
{
    const auto what = q[0].toLowerCase();
    if (what == "mode") return showMode ? "show" : "lights";
    if (what == "picked") return juce::String (showMode ? showPickCount() : (int) (selection.size() + partSelection.size()));
    if (what == "tool") return tool == Tool::Select ? "select" : tool == Tool::Draw ? "draw" : tool == Tool::Paint ? "paint" : "erase";
    if (what == "follow") return follow ? "yes" : "no";
    if (what == "zoom") return juce::String (pps, 2);
    if (what == "start") return juce::String (viewStart, 2);
    if (what == "grid") { for (const auto& g : gridSizes()) if (std::abs (g.qn - gridQN) < 1.0e-6) return g.name; return "?"; }
    if (what == "pads") return padFilter.isEmpty() ? juce::String ("all") : padFilter == "*used" ? juce::String ("used") : padFilter;
    if (what == "note") return note;
    if (what == "rowheight") return juce::String (padRowH);
    if (what == "audioheight") return juce::String (audioH);
    if (what == "spectra") return juce::String ((int) spectra.size());   // (spectrograms made for what was shown)
    if (what == "scroll") return juce::String (rowScroll);
    if (what == "stage") return front.stageOut() ? juce::String ("window") : stageShown ? juce::String (stageW) : juce::String ("hidden");
    if (what == "recording") return recording ? "yes" : "no";
    if (what == "take") return juce::String ((int) takeGhost.size());
    if (what == "selection") return selEnd > selStart ? barOf (selStart) + " to " + barOf (selEnd) : juce::String ("none");
    if (what == "rows")
    {
        juce::StringArray names;
        for (const auto& r : rows) names.add (r.kind == Row::Pad ? juce::String (r.index + 1) + " " + r.name : r.name);
        return names.joinIntoString (", ");
    }
    if (what == "lane" && q.size() >= 2) { stale = true; refresh(); return laneText (q[1], q[2] == "times" ? 1 : q[2] == "bars" ? 2 : 0); }
    return "(not a timeline question)";
}

juce::String TimelinePage::laneText (const juce::String& lane, int what) const
{
    juce::StringArray out;
    auto when = [&] (double t, const juce::String& text) { return what == 1 ? juce::String (t, 2) : what == 2 ? barOf (t) : text; };
    if (lane.equalsIgnoreCase ("Parts")) { for (const auto& b : lanes.parts) out.add (when (b.start, b.label)); return out.joinIntoString (", "); }
    if (lane.equalsIgnoreCase ("Markers")) { for (const auto& m : data.markers) if (! m.region) out.add (when (m.time, m.name)); return out.joinIntoString (", "); }
    if (lane.equalsIgnoreCase ("Count-ins")) { for (const auto& b : countIns) out.add (when (b.count.time, b.label)); return out.joinIntoString (", "); }
    if (lane.equalsIgnoreCase ("Say")) { for (const auto& w : words) out.add (when (w.time, w.text)); return out.joinIntoString (", "); }
    for (const auto& l : midiLanes)
        if (l.name.equalsIgnoreCase (lane) || l.trackName.equalsIgnoreCase (lane))
        {
            for (size_t i = 0; i < l.changes.size(); ++i) out.add (when (l.changes[i].time, l.longText[i]));
            return out.joinIntoString (", ");
        }
    for (const auto& l : audioLanes)
        if (l.name.equalsIgnoreCase (lane))
        {
            for (const auto& c : l.clips) out.add (when (c.clip.position, c.label));
            return out.joinIntoString (", ");
        }
    for (int p = 0; p < kNumFlashes; ++p)
        if ((padNames[(size_t) p].isNotEmpty() && padNames[(size_t) p].equalsIgnoreCase (lane)) || lane.equalsIgnoreCase ("pad " + juce::String (p + 1)))
        {
            for (const auto& h : lanes.hits) if (h.pad == p) out.add (when (h.start, juce::String (h.end - h.start, 2)));
            return out.joinIntoString (", ");
        }
    return "(no such lane)";
}

bool TimelinePage::scriptPoint (const juce::String& lane, double t, int& x, int& y)
{
    if (ui == nullptr || pw <= 12) return false;
    // a place out of sight: the view goes there first (the next frame has it)
    if (const double vis = (double) pw / pps; t < viewStart || t > viewStart + vis * 0.97) viewStart = juce::jmax (-vis * 0.05, t - vis * 0.25);
    x = tx (t) + 1;
    if (lane.equalsIgnoreCase ("Ruler") || lane.equalsIgnoreCase ("Bars")) { y = rulerY + 30; return true; }
    if (lane.equalsIgnoreCase ("Markers")) { y = rulerY + 18; return true; }
    if (lane.equalsIgnoreCase ("Parts")) { y = partsY + 14; return true; }
    for (const auto& r : rows)
    {
        bool is = false;
        if (r.kind == Row::Midi) is = midiLanes[(size_t) r.index].name.equalsIgnoreCase (lane) || midiLanes[(size_t) r.index].trackName.equalsIgnoreCase (lane);
        else if (r.kind == Row::Pad) is = r.name.equalsIgnoreCase (lane) || lane.equalsIgnoreCase ("pad " + juce::String (r.index + 1));
        else if (r.kind != Row::Header) is = r.name.equalsIgnoreCase (lane);
        if (! is) continue;
        if (r.y - rowScroll < 0 || r.y + r.h - rowScroll > bodyH) { rowScroll = r.y; clampScroll(); }
        y = rowTop (r) + (r.kind == Row::Midi ? 21 : r.kind == Row::Audio ? 20 : r.h / 2);   // (a MIDI lane's lower row: a mark's tick is there, few words are)
        return true;
    }
    return false;
}

/** The Timeline page for the scripts (AppScript): what "expect tube timeline ..." asks, and where a place on a lane is. */
juce::String timelineScriptQuery (const juce::StringArray& words) { return thePage != nullptr ? thePage->scriptQuery (words) : juce::String ("(no timeline page)"); }
bool timelineScriptPoint (const juce::String& lane, double seconds, int bar, int beat, int& x, int& y)
{
    if (thePage == nullptr) return false;
    if (bar > 0) seconds = thePage->timeOfBar (bar, beat);
    return seconds >= 0.0 && thePage->scriptPoint (lane, seconds, x, y);
}

std::unique_ptr<Page> makeTimelinePage (Frontend& f) { return std::make_unique<TimelinePage> (f); }

}
