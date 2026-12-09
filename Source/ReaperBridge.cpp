#include "ReaperBridge.h"
#include "AppHost.h"

#include <juce_core/juce_core.h>

JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wshadow-field-in-constructor", "-Wnon-virtual-dtor", "-Wpragma-pack",
                                     "-Wzero-as-null-pointer-constant", "-Wunused-parameter", "-Wextra-semi")
JUCE_BEGIN_IGNORE_WARNINGS_MSVC (4100)
#include <pluginterfaces/base/ftypes.h>
#include <pluginterfaces/base/funknown.h>
JUCE_END_IGNORE_WARNINGS_MSVC
JUCE_END_IGNORE_WARNINGS_GCC_LIKE

#include <algorithm>

// REAPER's own types: only ever handled as pointers
struct MediaTrack;
struct MediaItem;
struct MediaItem_Take;
struct ReaProject;
struct PCM_source;
struct AudioAccessor;

namespace
{
    JUCE_BEGIN_IGNORE_WARNINGS_GCC_LIKE ("-Wnon-virtual-dtor")
    /** From REAPER's SDK (reaper_vst3_interfaces.h): what REAPER's IHostApplication also answers to. Only the
        interface ID is used, never Steinberg's FUID class, so this links into every plugin format. */
    class IReaperHostApplication : public Steinberg::FUnknown
    {
    public:
        virtual void* PLUGIN_API getReaperApi (Steinberg::CStringA funcname) = 0;
        virtual void* PLUGIN_API getReaperParent (Steinberg::uint32 w) = 0;   // track = 1, take = 2, project = 3
        virtual void* PLUGIN_API reaperExtended (Steinberg::uint32 call, void* parm1, void* parm2, void* parm3) = 0;
    };
    JUCE_END_IGNORE_WARNINGS_GCC_LIKE

    const Steinberg::TUID reaperHostIid = INLINE_UID (0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);

}

namespace sl
{

struct ReaperBridge::Impl
{
    IReaperHostApplication* host = nullptr;

    int (*GetPlayStateEx) (ReaProject*) = nullptr;
    double (*GetPlayPositionEx) (ReaProject*) = nullptr;
    double (*GetCursorPositionEx) (ReaProject*) = nullptr;
    int (*GetProjectStateChangeCount) (ReaProject*) = nullptr;
    int (*CountTrackMediaItems) (MediaTrack*) = nullptr;
    MediaItem* (*GetTrackMediaItem) (MediaTrack*, int) = nullptr;
    double (*GetMediaItemInfo_Value) (MediaItem*, const char*) = nullptr;
    MediaItem_Take* (*GetActiveTake) (MediaItem*) = nullptr;
    bool (*TakeIsMIDI) (MediaItem_Take*) = nullptr;
    const char* (*GetTakeName) (MediaItem_Take*) = nullptr;
    int (*MIDI_CountEvts) (MediaItem_Take*, int*, int*, int*) = nullptr;
    bool (*MIDI_GetNote) (MediaItem_Take*, int, bool*, bool*, double*, double*, int*, int*, int*) = nullptr;
    bool (*MIDI_GetCC) (MediaItem_Take*, int, bool*, bool*, double*, int*, int*, int*, int*) = nullptr;
    double (*MIDI_GetProjTimeFromPPQPos) (MediaItem_Take*, double) = nullptr;
    double (*TimeMap_GetMeasureInfo) (ReaProject*, int, double*, double*, int*, int*, double*) = nullptr;
    double (*TimeMap2_timeToBeats) (ReaProject*, double, int*, int*, double*, int*) = nullptr;
    double (*TimeMap2_QNToTime) (ReaProject*, double) = nullptr;
    int (*EnumProjectMarkers3) (ReaProject*, int, bool*, double*, double*, const char**, int*, int*) = nullptr;
    void (*SetEditCurPos2) (ReaProject*, double, bool, bool) = nullptr;
    bool (*GetTrackName) (MediaTrack*, char*, int) = nullptr;
    bool (*MIDI_InsertNote) (MediaItem_Take*, bool, bool, double, double, int, int, int, const bool*) = nullptr;
    bool (*MIDI_DeleteNote) (MediaItem_Take*, int) = nullptr;
    void (*MIDI_Sort) (MediaItem_Take*) = nullptr;
    double (*MIDI_GetPPQPosFromProjTime) (MediaItem_Take*, double) = nullptr;
    void (*MarkProjectDirty) (ReaProject*) = nullptr;
    bool (*MIDI_InsertCC) (MediaItem_Take*, bool, bool, double, int, int, int, int) = nullptr;
    bool (*MIDI_DeleteCC) (MediaItem_Take*, int) = nullptr;
    bool (*SetProjectMarker4) (ReaProject*, int, bool, double, double, const char*, int, int) = nullptr;
    void (*OnPlayButtonEx) (ReaProject*) = nullptr;
    MediaItem* (*CreateNewMIDIItemInProj) (MediaTrack*, double, double, const bool*) = nullptr;
    int (*AddProjectMarker2) (ReaProject*, bool, double, double, const char*, int, int) = nullptr;
    bool (*DeleteProjectMarker) (ReaProject*, int, bool) = nullptr;
    bool (*GetSetMediaItemTakeInfo_String) (MediaItem_Take*, const char*, char*, bool) = nullptr;
    void (*OnStopButtonEx) (ReaProject*) = nullptr;
    void (*GetSet_LoopTimeRange2) (ReaProject*, bool, bool, double*, double*, bool) = nullptr;
    int (*GetSetRepeatEx) (ReaProject*, int) = nullptr;
    void (*UpdateItemInProject) (MediaItem*) = nullptr;
    double (*GetProjectLength) (ReaProject*) = nullptr;   // optional
    // optional too: undo in step with REAPER's, songs from audio, flashes from the drums
    int (*plugin_register) (const char*, void*) = nullptr;
    const char* (*Undo_CanUndo2) (ReaProject*) = nullptr;
    const char* (*Undo_CanRedo2) (ReaProject*) = nullptr;
    void (*Main_OnCommandEx) (int, int, ReaProject*) = nullptr;
    ReaProject* (*EnumProjects) (int, char*, int) = nullptr;
    int (*CountTracks) (ReaProject*) = nullptr;
    MediaTrack* (*GetTrack) (ReaProject*, int) = nullptr;
    int (*CountSelectedMediaItems) (ReaProject*) = nullptr;
    MediaItem* (*GetSelectedMediaItem) (ReaProject*, int) = nullptr;
    MediaTrack* (*GetMediaItem_Track) (MediaItem*) = nullptr;
    PCM_source* (*GetMediaItemTake_Source) (MediaItem_Take*) = nullptr;
    void (*GetMediaSourceFileName) (PCM_source*, char*, int) = nullptr;
    AudioAccessor* (*CreateTrackAudioAccessor) (MediaTrack*) = nullptr;
    int (*GetAudioAccessorSamples) (AudioAccessor*, int, int, double, int, double*) = nullptr;
    void (*DestroyAudioAccessor) (AudioAccessor*) = nullptr;

    bool loaded = false;
    mutable juce::String lastProblem;

    template <typename Fn> bool load (Fn& fn, const char* name)
    {
        fn = reinterpret_cast<Fn> (host->getReaperApi (name));
        return fn != nullptr;
    }

    void loadAll()
    {
        bool ok = true;
        ok &= load (GetPlayStateEx, "GetPlayStateEx");
        ok &= load (GetPlayPositionEx, "GetPlayPositionEx");
        ok &= load (GetCursorPositionEx, "GetCursorPositionEx");
        ok &= load (GetProjectStateChangeCount, "GetProjectStateChangeCount");
        ok &= load (CountTrackMediaItems, "CountTrackMediaItems");
        ok &= load (GetTrackMediaItem, "GetTrackMediaItem");
        ok &= load (GetMediaItemInfo_Value, "GetMediaItemInfo_Value");
        ok &= load (GetActiveTake, "GetActiveTake");
        ok &= load (TakeIsMIDI, "TakeIsMIDI");
        ok &= load (GetTakeName, "GetTakeName");
        ok &= load (MIDI_CountEvts, "MIDI_CountEvts");
        ok &= load (MIDI_GetNote, "MIDI_GetNote");
        ok &= load (MIDI_GetCC, "MIDI_GetCC");
        ok &= load (MIDI_GetProjTimeFromPPQPos, "MIDI_GetProjTimeFromPPQPos");
        ok &= load (TimeMap_GetMeasureInfo, "TimeMap_GetMeasureInfo");
        ok &= load (TimeMap2_timeToBeats, "TimeMap2_timeToBeats");
        ok &= load (TimeMap2_QNToTime, "TimeMap2_QNToTime");
        ok &= load (EnumProjectMarkers3, "EnumProjectMarkers3");
        ok &= load (SetEditCurPos2, "SetEditCurPos2");
        ok &= load (GetTrackName, "GetTrackName");
        ok &= load (MIDI_InsertNote, "MIDI_InsertNote");
        ok &= load (MIDI_DeleteNote, "MIDI_DeleteNote");
        ok &= load (MIDI_Sort, "MIDI_Sort");
        ok &= load (MIDI_GetPPQPosFromProjTime, "MIDI_GetPPQPosFromProjTime");
        ok &= load (MarkProjectDirty, "MarkProjectDirty");
        ok &= load (MIDI_InsertCC, "MIDI_InsertCC");
        ok &= load (MIDI_DeleteCC, "MIDI_DeleteCC");
        ok &= load (SetProjectMarker4, "SetProjectMarker4");
        ok &= load (OnPlayButtonEx, "OnPlayButtonEx");
        ok &= load (CreateNewMIDIItemInProj, "CreateNewMIDIItemInProj");
        ok &= load (AddProjectMarker2, "AddProjectMarker2");
        ok &= load (DeleteProjectMarker, "DeleteProjectMarker");
        ok &= load (GetSetMediaItemTakeInfo_String, "GetSetMediaItemTakeInfo_String");
        ok &= load (OnStopButtonEx, "OnStopButtonEx");
        ok &= load (GetSet_LoopTimeRange2, "GetSet_LoopTimeRange2");
        ok &= load (GetSetRepeatEx, "GetSetRepeatEx");
        ok &= load (UpdateItemInProject, "UpdateItemInProject");
        load (GetProjectLength, "GetProjectLength");
        load (plugin_register, "plugin_register");
        load (Undo_CanUndo2, "Undo_CanUndo2");
        load (Undo_CanRedo2, "Undo_CanRedo2");
        load (Main_OnCommandEx, "Main_OnCommandEx");
        load (EnumProjects, "EnumProjects");
        load (CountTracks, "CountTracks");
        load (GetTrack, "GetTrack");
        load (CountSelectedMediaItems, "CountSelectedMediaItems");
        load (GetSelectedMediaItem, "GetSelectedMediaItem");
        load (GetMediaItem_Track, "GetMediaItem_Track");
        load (GetMediaItemTake_Source, "GetMediaItemTake_Source");
        load (GetMediaSourceFileName, "GetMediaSourceFileName");
        load (CreateTrackAudioAccessor, "CreateTrackAudioAccessor");
        load (GetAudioAccessorSamples, "GetAudioAccessorSamples");
        load (DestroyAudioAccessor, "DestroyAudioAccessor");
        loaded = ok;
        if (! ok) lastProblem = "This REAPER is too old for Hedron's timeline (some of its API is missing).";
    }

    MediaTrack* track() const { return host != nullptr ? static_cast<MediaTrack*> (host->getReaperParent (1)) : nullptr; }
    ReaProject* project() const { return host != nullptr ? static_cast<ReaProject*> (host->getReaperParent (3)) : nullptr; }
};

//==============================================================================
// REAPER's Undo and Redo actions, caught for Hedron's timeline edits (REAPER keeps no undo points for them)
namespace
{
    std::vector<ReaperBridge*>& hookedBridges() { static std::vector<ReaperBridge*> b; return b; }
    int (*hookRegister) (const char*, void*) = nullptr;
    bool inHook = false;

    bool undoRedoHook (int command, int /*flag*/)
    {
        if (command != 40029 && command != 40030) return false;   // Edit: Undo, Edit: Redo
        if (inHook) return false;
        const juce::ScopedValueSetter<bool> guard (inHook, true);
        for (auto* b : hookedBridges())
            if (b->handleHostUndo (command == 40030)) return true;
        return false;
    }
}

ReaperBridge::ReaperBridge() : impl (std::make_unique<Impl>()) {}

ReaperBridge::~ReaperBridge()
{
    unhook();
    if (impl->host != nullptr) impl->host->release();
}

void ReaperBridge::hook()
{
    if (impl->plugin_register == nullptr || impl->Undo_CanUndo2 == nullptr || impl->EnumProjects == nullptr) return;
    auto& all = hookedBridges();
    if (std::find (all.begin(), all.end(), this) != all.end()) return;
    if (all.empty())
    {
        hookRegister = impl->plugin_register;
        hookRegister ("hookcommand", reinterpret_cast<void*> (&undoRedoHook));
    }
    all.push_back (this);
}

void ReaperBridge::unhook()
{
    auto& all = hookedBridges();
    all.erase (std::remove (all.begin(), all.end(), this), all.end());
    if (all.empty() && hookRegister != nullptr)
    {
        hookRegister ("-hookcommand", reinterpret_cast<void*> (&undoRedoHook));
        hookRegister = nullptr;
    }
}

juce::String ReaperBridge::reaperUndoTop (bool redo) const
{
    if (app) return {};   // the app has no history of its own beside Hedron's
    if (! isConnected()) return {};
    auto* fn = redo ? impl->Undo_CanRedo2 : impl->Undo_CanUndo2;
    if (fn == nullptr) return {};
    const char* d = fn (impl->project());
    return d != nullptr ? juce::String::fromUTF8 (d) : juce::String ("<none>");
}

bool ReaperBridge::hedronIsNewest (bool redo) const
{
    if (! isConnected()) return false;
    // nothing else changed in the project since Hedron's last change, or REAPER's own history stands where it
    // stood when Hedron made (or took back) its newest change
    if (redo)
        return ! redoStack.empty() && (changeCount() == lastCount || reaperUndoTop (false) == redoStack.back().reaperTop);
    return ! undoStack.empty() && (changeCount() == lastCount ? lastWasHedronTop : reaperUndoTop (false) == undoStack.back().reaperTop);
}

bool ReaperBridge::handleHostUndo (bool redo)
{
    if (app) return false;
    if (! isConnected() || impl->EnumProjects == nullptr) return false;
    if (impl->EnumProjects (-1, nullptr, 0) != impl->project()) return false;   // another project tab
    if (! hedronIsNewest (redo)) return false;
    const auto name = redo ? redoEdit() : undoEdit();
    if (name.isEmpty()) return false;
    if (onHostUndo) onHostUndo (name, redo);
    return true;
}

juce::String ReaperBridge::undoInOrder (bool redo)
{
    if (app) return appUndo (redo);
    if (! isConnected()) return {};
    if (impl->Main_OnCommandEx == nullptr || impl->Undo_CanUndo2 == nullptr || hedronIsNewest (redo))
        return redo ? redoEdit() : undoEdit();
    // REAPER's own change is newer: its Undo (the hook leaves it to REAPER)
    const auto what = reaperUndoTop (redo);
    impl->Main_OnCommandEx (redo ? 40030 : 40029, 0, impl->project());
    return what == "<none>" ? juce::String() : "REAPER: " + what;
}

void ReaperBridge::noteChange()
{
    lastCount = changeCount();
}

void ReaperBridge::setHostApplication (void* funknown)
{
    if (impl->host != nullptr) { unhook(); impl->host->release(); impl->host = nullptr; impl->loaded = false; }
    if (funknown == nullptr) return;

    void* obj = nullptr;
    auto* unknown = static_cast<Steinberg::FUnknown*> (funknown);
    if (unknown->queryInterface (reaperHostIid, &obj) == Steinberg::kResultOk && obj != nullptr)
    {
        impl->host = static_cast<IReaperHostApplication*> (obj);   // queryInterface added a reference: released above
        impl->loadAll();
        if (impl->loaded) hook();
    }
}

bool ReaperBridge::isConnected() const { return app != nullptr || (impl->host != nullptr && impl->loaded); }

juce::String ReaperBridge::problem() const
{
    if (app) return AppHost::Impl::problem (*app);
    if (impl->host == nullptr)
        return "The timeline reads the song from REAPER: it needs Hedron as a VST3 plugin in REAPER.";
    return impl->lastProblem;
}

ReaperBridge::Transport ReaperBridge::transport() const
{
    if (app) return AppHost::Impl::transport (*app);
    Transport t;
    if (! isConnected()) return t;
    auto* proj = impl->project();
    const int state = impl->GetPlayStateEx (proj);
    t.playing = (state & 1) != 0;
    t.paused = (state & 2) != 0;
    t.recording = (state & 4) != 0;
    t.editCursor = impl->GetCursorPositionEx (proj);
    // what you hear (latency compensated); GetPlayPosition2 would be the block being processed, a little ahead
    t.playPosition = (t.playing || t.paused) ? impl->GetPlayPositionEx (proj) : t.editCursor;
    return t;
}

int ReaperBridge::changeCount() const
{
    if (app) return AppHost::Impl::changeCount (*app);
    return isConnected() ? impl->GetProjectStateChangeCount (impl->project()) : 0;
}

juce::String ReaperBridge::trackName() const
{
    if (app) return AppHost::Impl::trackName (*app);
    if (! isConnected()) return {};
    auto* tr = impl->track();
    if (tr == nullptr) return {};
    char buf[512] = {};
    impl->GetTrackName (tr, buf, (int) sizeof (buf));
    return juce::String::fromUTF8 (buf);
}

bool ReaperBridge::apply (const EditPlan& plan, int channel, int* skipped) const
{
    if (app) return AppHost::Impl::apply (*app, plan, skipped);
    if (skipped != nullptr) *skipped = 0;
    if (! isConnected()) return false;
    if (plan.isEmpty()) return true;
    auto& r = *impl;
    auto* proj = r.project();
    auto* tr = r.track();
    if (tr == nullptr) { r.lastProblem = "Hedron isn't on a track."; return false; }

    // the MIDI items on the track, to find which one a time falls in
    struct Slot { MediaItem* item; MediaItem_Take* take; double start, end; std::vector<int> deletes; std::vector<int> eventDeletes; bool touched = false; };
    std::vector<Slot> slots;
    for (int i = 0, n = r.CountTrackMediaItems (tr); i < n; ++i)
    {
        auto* item = r.GetTrackMediaItem (tr, i);
        auto* take = item != nullptr ? r.GetActiveTake (item) : nullptr;
        if (take == nullptr || ! r.TakeIsMIDI (take)) continue;
        const double start = r.GetMediaItemInfo_Value (item, "D_POSITION");
        slots.push_back ({ item, take, start, start + r.GetMediaItemInfo_Value (item, "D_LENGTH"), {}, {} });
    }
    auto slotFor = [&] (double t) -> Slot*
    {
        // where items overlap (a song's item running a little into the next song), the one that starts latest
        Slot* best = nullptr;
        for (auto& s : slots)
            if (t >= s.start - 1.0e-6 && t < s.end - 1.0e-6 && (best == nullptr || s.start > best->start)) best = &s;
        return best;
    };
    // every item at a time, the latest starting first (a note to remove may sit in the item that runs over)
    auto slotsAt = [&] (double t)
    {
        std::vector<Slot*> at;
        for (auto& s : slots) if (t >= s.start - 1.0e-6 && t < s.end - 1.0e-6) at.push_back (&s);
        std::sort (at.begin(), at.end(), [] (const Slot* a, const Slot* b) { return a->start > b->start; });
        return at;
    };

    // find the notes to remove (by start and pitch) and delete them from the back, so the indices stay right
    for (const auto& key : plan.remove)
      for (auto* s : slotsAt (key.start))
      {
        bool found = false;
        int numNotes = 0;
        r.MIDI_CountEvts (s->take, &numNotes, nullptr, nullptr);
        for (int n = 0; n < numNotes; ++n)
        {
            bool sel = false, muted = false;
            double a = 0, b = 0;
            int chan = 0, pitch = 0, vel = 0;
            if (! r.MIDI_GetNote (s->take, n, &sel, &muted, &a, &b, &chan, &pitch, &vel) || pitch != key.pitch) continue;
            if (std::abs (r.MIDI_GetProjTimeFromPPQPos (s->take, a) - key.start) < 2.0e-3
                && std::find (s->deletes.begin(), s->deletes.end(), n) == s->deletes.end())
            {
                s->deletes.push_back (n);
                found = true;
                break;
            }
        }
        if (found) break;
      }
    // control and program changes, found by time, status and number
    for (const auto& ev : plan.removeEvents)
      for (auto* s : slotsAt (ev.time))
      {
        bool found = false;
        int numCCs = 0;
        r.MIDI_CountEvts (s->take, nullptr, &numCCs, nullptr);
        for (int c = 0; c < numCCs; ++c)
        {
            bool sel = false, muted = false;
            double ppq = 0;
            int chanmsg = 0, chan = 0, msg2 = 0, msg3 = 0;
            if (! r.MIDI_GetCC (s->take, c, &sel, &muted, &ppq, &chanmsg, &chan, &msg2, &msg3)) continue;
            if (chanmsg == ev.status && msg2 == ev.number && std::abs (r.MIDI_GetProjTimeFromPPQPos (s->take, ppq) - ev.time) < 2.0e-3
                && std::find (s->eventDeletes.begin(), s->eventDeletes.end(), c) == s->eventDeletes.end())
            {
                s->eventDeletes.push_back (c);
                found = true;
                break;
            }
        }
        if (found) break;
      }
    for (auto& s : slots)
    {
        std::sort (s.deletes.rbegin(), s.deletes.rend());
        for (int n : s.deletes) r.MIDI_DeleteNote (s.take, n);
        std::sort (s.eventDeletes.rbegin(), s.eventDeletes.rend());
        for (int c : s.eventDeletes) r.MIDI_DeleteCC (s.take, c);
        s.touched = ! s.deletes.empty() || ! s.eventDeletes.empty();
    }
    for (const auto& ev : plan.addEvents)
    {
        auto* s = slotFor (ev.time);
        if (s == nullptr) continue;
        const double ppq = r.MIDI_GetPPQPosFromProjTime (s->take, ev.time);
        r.MIDI_InsertCC (s->take, false, false, ppq, ev.status, juce::jlimit (0, 15, channel), ev.number, ev.status == 0xC0 ? 0 : ev.value);
        s->touched = true;
    }
    for (const auto& m : plan.markers)
        r.SetProjectMarker4 (proj, m.number, false, std::max (0.0, m.to), 0.0, m.name.toRawUTF8(), m.colour, m.name.isEmpty() ? 1 : 0);
    for (const auto& m : plan.removeMarkers) r.DeleteProjectMarker (proj, m.number, false);
    for (const auto& m : plan.addMarkers) r.AddProjectMarker2 (proj, false, std::max (0.0, m.time), 0.0, m.name.toRawUTF8(), m.number, 0);

    int left = 0;
    const bool noSort = true;
    for (const auto& add : plan.add)
    {
        auto* s = slotFor (add.start);
        if (s == nullptr) { ++left; continue; }
        const double end = std::min (std::max (add.end, add.start + 0.005), s->end);
        const double a = r.MIDI_GetPPQPosFromProjTime (s->take, add.start);
        const double b = std::max (a + 1.0, r.MIDI_GetPPQPosFromProjTime (s->take, end));
        r.MIDI_InsertNote (s->take, false, false, a, b, juce::jlimit (0, 15, channel), juce::jlimit (0, 127, add.pitch), juce::jlimit (1, 127, add.velocity), &noSort);
        s->touched = true;
    }
    for (auto& s : slots)
        if (s.touched) { r.MIDI_Sort (s.take); r.UpdateItemInProject (s.item); }

    // REAPER ignores undo points from plugins (tested: direct, deferred, from a REAPER timer, through a script), so
    // Hedron keeps its own undo (see undoEdit); the project is marked as needing a save
    r.MarkProjectDirty (proj);
    if (skipped != nullptr) *skipped = left;
    return true;
}

bool ReaperBridge::applyEdit (const EditPlan& plan, int channel, int* skipped, std::function<void()> undoExtra, std::function<void()> redoExtra)
{
    const auto top = reaperUndoTop (false);
    if (app) appSync();   // before the step goes on: a new set's history starts empty (it clears the list)
    if (! apply (plan, channel, skipped)) return false;
    undoStack.push_back ({ plan, channel, std::move (undoExtra), std::move (redoExtra), top });
    if (app)
    {
        // the app keeps one history, the set's: this step is the edit the set just took, or (a change to the show
        // only) gets its own number in the same order
        auto& step = undoStack.back();
        if (plan.isEmpty()) step.order = app->document().tick();
        else step.order = step.docSerial = app->document().topUndoSerial();
    }
    if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
    redoStack.clear();
    lastWasHedronTop = true;
    noteChange();
    return true;
}

void ReaperBridge::appNoteStep (const juce::String& name, std::function<void()> undoExtra, std::function<void()> redoExtra)
{
    if (! app) return;
    appSync();
    Step step;
    step.plan.name = name;
    step.undoExtra = std::move (undoExtra);
    step.redoExtra = std::move (redoExtra);
    step.order = step.docSerial = app->document().topUndoSerial();
    undoStack.push_back (std::move (step));
    if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
    redoStack.clear();
    lastWasHedronTop = true;
    noteChange();
}

void ReaperBridge::appSync()
{
    if (appGeneration == app->document().generation()) return;
    appGeneration = app->document().generation();   // another set: its history starts empty
    undoStack.clear();
    redoStack.clear();
}

/** Undo and redo in the app: the Timeline tab's steps and the Set tab's are one history, newest first. A Timeline
    step that changed the set is undone as the set's step (not by writing the opposite edit, which would be a new
    step); what it changed in the show beside that goes back with it. */
juce::String ReaperBridge::appUndo (bool redo)
{
    appSync();
    auto& doc = app->document();
    if (! redo)
    {
        // steps whose edit is no longer the set's newest were taken back another way: forget them
        while (! undoStack.empty() && undoStack.back().docSerial != 0 && undoStack.back().docSerial > doc.topUndoSerial()) undoStack.pop_back();
        const int mine = undoStack.empty() ? 0 : undoStack.back().order, sets = doc.topUndoSerial();
        if (mine == 0 && sets == 0) return {};
        if (mine < sets)
        {
            const auto name = doc.undoName();
            doc.undo();
            noteChange();
            return name;
        }
        auto step = undoStack.back();
        undoStack.pop_back();
        if (step.docSerial != 0) doc.undo();
        if (step.undoExtra) step.undoExtra();
        if (appRedoEpoch != doc.redoEpoch())   // (doc.undo() doesn't change it: only a new edit does)
        {
            redoStack.clear();
            appRedoEpoch = doc.redoEpoch();
        }
        redoStack.push_back (step);
        noteChange();
        return step.plan.name;
    }

    if (appRedoEpoch != doc.redoEpoch()) redoStack.clear();   // a new edit since: nothing of ours to redo
    while (! redoStack.empty() && redoStack.back().docSerial != 0
           && (doc.topRedoSerial() == 0 || redoStack.back().docSerial < doc.topRedoSerial())) redoStack.pop_back();
    const int mine = redoStack.empty() ? 0 : redoStack.back().order, sets = doc.topRedoSerial();
    if (mine == 0 && sets == 0) return {};
    if (mine == 0 || (sets != 0 && sets < mine))
    {
        const auto name = doc.redoName();
        doc.redo();
        noteChange();
        return name;
    }
    auto step = redoStack.back();
    redoStack.pop_back();
    if (step.docSerial != 0 && step.docSerial == doc.topRedoSerial()) doc.redo();
    if (step.redoExtra) step.redoExtra();
    undoStack.push_back (step);
    noteChange();
    return step.plan.name;
}

juce::String ReaperBridge::undoEdit()
{
    if (undoStack.empty()) return {};
    auto step = undoStack.back();
    undoStack.pop_back();
    apply (step.plan.inverse(), step.channel);
    if (step.undoExtra) step.undoExtra();
    // for redo: where REAPER's history stood when this was taken back
    step.reaperTop = reaperUndoTop (false);
    redoStack.push_back (step);
    // the next older Hedron change is the newest one only if nothing of REAPER's came after it
    lastWasHedronTop = ! undoStack.empty() && undoStack.back().reaperTop == reaperUndoTop (false);
    noteChange();
    return step.plan.name;
}

juce::String ReaperBridge::redoEdit()
{
    if (redoStack.empty()) return {};
    auto step = redoStack.back();
    redoStack.pop_back();
    step.reaperTop = reaperUndoTop (false);
    apply (step.plan, step.channel);
    if (step.redoExtra) step.redoExtra();
    undoStack.push_back (step);
    lastWasHedronTop = true;
    noteChange();
    return step.plan.name;
}

bool ReaperBridge::createMidiItem (double start, double end, const juce::String& name) const
{
    if (app) return AppHost::Impl::createMidiItem (*app, start, end, name);
    if (! isConnected() || end <= start) return false;
    auto* tr = impl->track();
    if (tr == nullptr) return false;
    auto* item = impl->CreateNewMIDIItemInProj (tr, start, end, nullptr);
    if (item == nullptr) return false;
    if (auto* take = impl->GetActiveTake (item))
    {
        juce::HeapBlock<char> buf (name.getNumBytesAsUTF8() + 1, true);
        name.copyToUTF8 (buf, name.getNumBytesAsUTF8() + 1);
        impl->GetSetMediaItemTakeInfo_String (take, "P_NAME", buf, true);
    }
    impl->UpdateItemInProject (item);
    impl->MarkProjectDirty (impl->project());
    return true;
}

std::vector<ReaperBridge::AudioTrack> ReaperBridge::audioTracks() const
{
    if (app) return AppHost::Impl::audioTracks (*app);
    std::vector<AudioTrack> out;
    if (! isConnected() || impl->CountTracks == nullptr || impl->GetTrack == nullptr) return out;
    auto* proj = impl->project();
    auto* own = impl->track();
    for (int i = 0, n = impl->CountTracks (proj); i < n; ++i)
    {
        auto* tr = impl->GetTrack (proj, i);
        if (tr == nullptr || tr == own) continue;
        int audio = 0, midi = 0;
        for (int k = 0, m = impl->CountTrackMediaItems (tr); k < m; ++k)
            if (auto* take = impl->GetActiveTake (impl->GetTrackMediaItem (tr, k)); take != nullptr)
                ++(impl->TakeIsMIDI (take) ? midi : audio);
        if (audio + midi == 0) continue;
        char buf[512] = {};
        impl->GetTrackName (tr, buf, (int) sizeof (buf));
        out.push_back ({ i, juce::String::fromUTF8 (buf), audio, midi });
    }
    return out;
}

ReaperBridge::AudioItem ReaperBridge::songAudio (double at) const
{
    if (app) return AppHost::Impl::songAudio (*app, at);
    AudioItem out;
    if (! isConnected() || impl->GetMediaItemTake_Source == nullptr || impl->GetMediaSourceFileName == nullptr) return out;
    auto* proj = impl->project();
    auto* own = impl->track();
    auto describe = [&] (MediaItem* item) -> bool
    {
        if (item == nullptr) return false;
        auto* take = impl->GetActiveTake (item);
        if (take == nullptr || impl->TakeIsMIDI (take)) return false;
        if (impl->GetMediaItem_Track != nullptr && impl->GetMediaItem_Track (item) == own) return false;
        out.start = impl->GetMediaItemInfo_Value (item, "D_POSITION");
        out.end = out.start + impl->GetMediaItemInfo_Value (item, "D_LENGTH");
        char buf[2048] = {};
        if (auto* src = impl->GetMediaItemTake_Source (take)) impl->GetMediaSourceFileName (src, buf, (int) sizeof (buf));
        out.file = juce::String::fromUTF8 (buf);
        if (const char* n = impl->GetTakeName (take)) out.takeName = juce::String::fromUTF8 (n);
        out.found = true;
        return true;
    };
    // the selected audio item, else the one under the cursor (the longest there)
    if (impl->CountSelectedMediaItems != nullptr && impl->GetSelectedMediaItem != nullptr)
        for (int i = 0, n = impl->CountSelectedMediaItems (proj); i < n; ++i)
            if (describe (impl->GetSelectedMediaItem (proj, i))) { out.selected = true; return out; }
    if (impl->CountTracks == nullptr || impl->GetTrack == nullptr) return out;
    AudioItem best;
    for (int i = 0, n = impl->CountTracks (proj); i < n; ++i)
    {
        auto* tr = impl->GetTrack (proj, i);
        if (tr == nullptr || tr == own) continue;
        for (int k = 0, m = impl->CountTrackMediaItems (tr); k < m; ++k)
        {
            AudioItem keep = out;
            out = {};
            if (describe (impl->GetTrackMediaItem (tr, k)) && at >= out.start - 1.0e-6 && at < out.end
                && (! best.found || out.end - out.start > best.end - best.start))
                best = out;
            out = keep;
        }
    }
    return best;
}

bool ReaperBridge::addRegion (double start, double end, const juce::String& name) const
{
    if (app) return AppHost::Impl::addRegion (*app, start, end, name);
    if (! isConnected() || end <= start) return false;
    const int n = impl->AddProjectMarker2 (impl->project(), true, std::max (0.0, start), end, name.toRawUTF8(), -1, 0);
    impl->MarkProjectDirty (impl->project());
    return n >= 0;
}

bool ReaperBridge::renameRegion (int number, double start, double end, const juce::String& name) const
{
    if (app) return AppHost::Impl::renameRegion (*app, number, start, end, name);
    if (! isConnected()) return false;
    const bool ok = impl->SetProjectMarker4 (impl->project(), number, true, start, end, name.toRawUTF8(), 0, name.isEmpty() ? 1 : 0);
    impl->MarkProjectDirty (impl->project());
    return ok;
}

bool ReaperBridge::removeRegion (int number) const
{
    if (app) return AppHost::Impl::removeRegion (*app, number);
    if (! isConnected()) return false;
    const bool ok = impl->DeleteProjectMarker (impl->project(), number, true);
    impl->MarkProjectDirty (impl->project());
    return ok;
}

bool ReaperBridge::readMarkers (std::vector<TimelineMarker>& out) const
{
    if (app) return AppHost::Impl::readMarkers (*app, out);
    out.clear();
    if (! isConnected()) return false;
    for (int i = 0;; ++i)
    {
        bool region = false;
        double pos = 0, end = 0;
        const char* name = nullptr;
        int number = 0, colour = 0;
        if (impl->EnumProjectMarkers3 (impl->project(), i, &region, &pos, &end, &name, &number, &colour) == 0) break;
        TimelineMarker m;
        m.time = pos;
        m.end = region ? end : pos;
        m.region = region;
        m.number = number;
        m.name = name != nullptr ? juce::String::fromUTF8 (name) : juce::String();
        m.colour = colour;
        out.push_back (m);
    }
    return true;
}

bool ReaperBridge::readTrackAudio (int trackIndex, double start, double end, int sampleRate, std::vector<float>& mono,
                                   std::function<bool (float)> progress) const
{
    if (app) return AppHost::Impl::readTrackAudio (*app, trackIndex, start, end, sampleRate, mono, progress);
    mono.clear();
    if (! isConnected() || impl->CreateTrackAudioAccessor == nullptr || impl->GetAudioAccessorSamples == nullptr
        || impl->DestroyAudioAccessor == nullptr || impl->GetTrack == nullptr || end <= start)
        return false;
    auto* tr = impl->GetTrack (impl->project(), trackIndex);
    if (tr == nullptr) return false;
    auto* acc = impl->CreateTrackAudioAccessor (tr);
    if (acc == nullptr) return false;
    const int block = 8192;
    std::vector<double> buf ((size_t) block * 2);
    const auto total = (size_t) ((end - start) * sampleRate);
    mono.reserve (total);
    bool ok = true;
    for (size_t done = 0; done < total; done += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, total - done);
        const int got = impl->GetAudioAccessorSamples (acc, sampleRate, 2, start + (double) done / sampleRate, n, buf.data());
        if (got < 0) { ok = false; break; }
        for (int i = 0; i < n; ++i) mono.push_back (got == 0 ? 0.0f : (float) (0.5 * (buf[(size_t) (2 * i)] + buf[(size_t) (2 * i + 1)])));
        if (progress && ! progress ((float) (done + (size_t) n) / (float) total)) { ok = false; break; }
    }
    impl->DestroyAudioAccessor (acc);
    return ok;
}

double ReaperBridge::projectLength() const
{
    if (app) return AppHost::Impl::projectLength (*app);
    if (! isConnected() || impl->GetProjectLength == nullptr) return 0.0;
    return impl->GetProjectLength (impl->project());
}

void ReaperBridge::play() const { if (app) { AppHost::Impl::play (*app); return; } if (isConnected()) impl->OnPlayButtonEx (impl->project()); }
void ReaperBridge::stop() const { if (app) { AppHost::Impl::stop (*app); return; } if (isConnected()) impl->OnStopButtonEx (impl->project()); }

bool ReaperBridge::readTrackMidi (int trackIndex, double start, double end, std::vector<DrumNote>& out) const
{
    if (app) return AppHost::Impl::readTrackMidi (*app, trackIndex, start, end, out);
    out.clear();
    if (! isConnected() || impl->GetTrack == nullptr) return false;
    auto* tr = impl->GetTrack (impl->project(), trackIndex);
    if (tr == nullptr) return false;
    for (int k = 0, m = impl->CountTrackMediaItems (tr); k < m; ++k)
    {
        auto* item = impl->GetTrackMediaItem (tr, k);
        auto* take = item != nullptr ? impl->GetActiveTake (item) : nullptr;
        if (take == nullptr || ! impl->TakeIsMIDI (take)) continue;
        if (impl->GetMediaItemInfo_Value (item, "B_MUTE") > 0.5) continue;
        const double itemStart = impl->GetMediaItemInfo_Value (item, "D_POSITION");
        const double itemEnd = itemStart + impl->GetMediaItemInfo_Value (item, "D_LENGTH");
        if (itemEnd <= start || itemStart >= end) continue;
        int numNotes = 0, numCCs = 0;
        impl->MIDI_CountEvts (take, &numNotes, &numCCs, nullptr);
        for (int n = 0; n < numNotes; ++n)
        {
            bool sel = false, muted = false;
            double a = 0, b = 0;
            int chan = 0, pitch = 0, vel = 0;
            if (! impl->MIDI_GetNote (take, n, &sel, &muted, &a, &b, &chan, &pitch, &vel) || muted) continue;
            const double t = impl->MIDI_GetProjTimeFromPPQPos (take, a);
            if (t < start - 1.0e-6 || t >= end || t < itemStart - 1.0e-6 || t >= itemEnd) continue;
            out.push_back ({ t, pitch, vel });
        }
    }
    std::sort (out.begin(), out.end(), [] (const DrumNote& x, const DrumNote& y) { return x.time < y.time; });
    return true;
}

void ReaperBridge::getTimeSelection (double& start, double& end) const
{
    if (app) { AppHost::Impl::getTimeSelection (*app, start, end); return; }
    start = end = 0.0;
    if (! isConnected()) return;
    impl->GetSet_LoopTimeRange2 (impl->project(), false, false, &start, &end, false);
}

void ReaperBridge::setTimeSelection (double start, double end) const
{
    if (app) { AppHost::Impl::setTimeSelection (*app, start, end); return; }
    if (! isConnected()) return;
    impl->GetSet_LoopTimeRange2 (impl->project(), true, false, &start, &end, false);
}

void ReaperBridge::runAction (int command) const
{
    if (app) { AppHost::Impl::runAction (*app, command); return; }
    if (isConnected() && impl->Main_OnCommandEx != nullptr) impl->Main_OnCommandEx (command, 0, impl->project());
}

void ReaperBridge::getLoop (double& start, double& end, bool& repeat) const
{
    if (app) { AppHost::Impl::getLoop (*app, start, end, repeat); return; }
    start = end = 0.0;
    repeat = false;
    if (! isConnected()) return;
    impl->GetSet_LoopTimeRange2 (impl->project(), false, true, &start, &end, false);
    repeat = impl->GetSetRepeatEx (impl->project(), -1) != 0;
}

void ReaperBridge::setLoop (double start, double end, bool repeat) const
{
    if (app) { AppHost::Impl::setLoop (*app, start, end, repeat); return; }
    if (! isConnected()) return;
    impl->GetSet_LoopTimeRange2 (impl->project(), true, true, &start, &end, false);
    impl->GetSetRepeatEx (impl->project(), repeat ? 1 : 0);
}

void ReaperBridge::seek (double seconds) const
{
    if (app) { AppHost::Impl::seek (*app, seconds); return; }
    if (isConnected()) impl->SetEditCurPos2 (impl->project(), std::max (0.0, seconds), false, true);
}

bool ReaperBridge::read (TimelineData& out) const
{
    if (app) return AppHost::Impl::read (*app, out);
    out = {};
    if (! isConnected()) return false;
    auto& r = *impl;
    auto* proj = r.project();
    auto* tr = r.track();
    if (tr == nullptr) { r.lastProblem = "Hedron isn't on a track (it can only read its own track's MIDI items)."; return false; }
    r.lastProblem = {};

    // the MIDI items on Hedron's track
    const int numItems = r.CountTrackMediaItems (tr);
    for (int i = 0; i < numItems; ++i)
    {
        auto* item = r.GetTrackMediaItem (tr, i);
        auto* take = item != nullptr ? r.GetActiveTake (item) : nullptr;
        if (take == nullptr || ! r.TakeIsMIDI (take)) continue;

        TimelineItem ti;
        ti.start = r.GetMediaItemInfo_Value (item, "D_POSITION");
        ti.end = ti.start + r.GetMediaItemInfo_Value (item, "D_LENGTH");
        const bool itemMuted = r.GetMediaItemInfo_Value (item, "B_MUTE") > 0.5;
        if (auto* name = r.GetTakeName (take)) ti.name = juce::String::fromUTF8 (name);

        int numNotes = 0, numCCs = 0;
        r.MIDI_CountEvts (take, &numNotes, &numCCs, nullptr);
        ti.notes.reserve ((size_t) numNotes);
        for (int n = 0; n < numNotes; ++n)
        {
            bool sel = false, muted = false;
            double a = 0, b = 0;
            int chan = 0, pitch = 0, vel = 0;
            if (! r.MIDI_GetNote (take, n, &sel, &muted, &a, &b, &chan, &pitch, &vel)) continue;
            TimelineNote note;
            note.start = r.MIDI_GetProjTimeFromPPQPos (take, a);
            note.end = r.MIDI_GetProjTimeFromPPQPos (take, b);
            note.pitch = pitch;
            note.velocity = vel;
            note.muted = muted || itemMuted;
            if (note.end <= ti.start || note.start >= ti.end) continue;   // outside the item (trimmed away)
            note.end = std::min (note.end, ti.end);
            ti.notes.push_back (note);
        }
        for (int c = 0; c < numCCs; ++c)
        {
            bool sel = false, muted = false;
            double ppq = 0;
            int chanmsg = 0, chan = 0, msg2 = 0, msg3 = 0;
            if (! r.MIDI_GetCC (take, c, &sel, &muted, &ppq, &chanmsg, &chan, &msg2, &msg3) || muted) continue;
            if (chanmsg != 0xB0 && chanmsg != 0xC0) continue;
            ti.ccs.push_back ({ r.MIDI_GetProjTimeFromPPQPos (take, ppq), msg2, msg3, chanmsg });
        }
        out.items.push_back (std::move (ti));
    }
    std::stable_sort (out.items.begin(), out.items.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    // markers and regions
    for (int i = 0;; ++i)
    {
        bool region = false;
        double pos = 0, end = 0;
        const char* name = nullptr;
        int number = 0, colour = 0;
        if (r.EnumProjectMarkers3 (proj, i, &region, &pos, &end, &name, &number, &colour) == 0) break;
        TimelineMarker m;
        m.time = pos;
        m.end = region ? end : pos;
        m.region = region;
        m.number = number;
        m.name = name != nullptr ? juce::String::fromUTF8 (name) : juce::String();
        m.colour = colour;
        out.markers.push_back (m);
    }

    // bars and beats from the project's tempo map, over the items
    const double from = 0.0;
    double to = 60.0;
    for (const auto& it : out.items) to = std::max (to, it.end);
    for (const auto& m : out.markers) to = std::max (to, m.end);
    to += 30.0;

    int measure = 0;
    r.TimeMap2_timeToBeats (proj, from, &measure, nullptr, nullptr, nullptr);
    for (int guard = 0; guard < 20000; ++guard, ++measure)
    {
        double qnStart = 0, qnEnd = 0, tempo = 0;
        int num = 4, denom = 4;
        const double barTime = r.TimeMap_GetMeasureInfo (proj, measure, &qnStart, &qnEnd, &num, &denom, &tempo);
        if (barTime > to) break;
        num = juce::jlimit (1, 64, num);
        for (int beat = 0; beat < num; ++beat)
        {
            const double t = beat == 0 ? barTime : r.TimeMap2_QNToTime (proj, qnStart + (qnEnd - qnStart) * beat / num);
            out.grid.push_back ({ t, measure + 1, beat, (qnEnd - qnStart) / num, qnStart + (qnEnd - qnStart) * beat / num });
        }
    }
    return true;
}

} // namespace sl
