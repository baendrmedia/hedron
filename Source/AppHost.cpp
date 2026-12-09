#include "AppHost.h"
#include "ReaperBridge.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace sl
{

void SetDocument::changed()
{
    ++changes;
    if (onChanged) onChanged (set);
    sendChangeMessage();
}

void SetDocument::edit (const juce::String& what, const std::function<void (ShowSet&)>& fn)
{
    Step s { what, set, {}, ++serial };
    fn (set);
    s.after = set;
    undoStack.push_back (std::move (s));
    if (undoStack.size() > 200) { floorSerial = undoStack.front().serial; undoStack.erase (undoStack.begin()); }
    redoStack.clear();
    ++epoch;
    changed();
}

bool SetDocument::undo()
{
    if (undoStack.empty()) return false;
    auto s = std::move (undoStack.back());
    undoStack.pop_back();
    set = s.before;
    redoStack.push_back (std::move (s));
    changed();
    return true;
}

bool SetDocument::redo()
{
    if (redoStack.empty()) return false;
    auto s = std::move (redoStack.back());
    redoStack.pop_back();
    set = s.after;
    undoStack.push_back (std::move (s));
    changed();
    return true;
}

juce::String SetDocument::undoName() const { return undoStack.empty() ? juce::String() : undoStack.back().name; }
juce::String SetDocument::redoName() const { return redoStack.empty() ? juce::String() : redoStack.back().name; }

void SetDocument::replace (ShowSet s)
{
    set = std::move (s);
    undoStack.clear();
    redoStack.clear();
    ++gen;
    savedSerial = floorSerial = 0;
    changed();
}

AppHost::AppHost (SetDocument& d, AppPlayer& p) : doc (d), play (p) {}

//==============================================================================
// ReaperBridge in the app: the same questions, answered from the set and the player.

namespace
{
    SetTrack& hedronTrackOf (ShowSet& s)
    {
        const int i = s.hedronTrack();
        if (i >= 0) return s.tracks[(size_t) i];
        SetTrack t;
        t.name = "Hedron";
        t.kind = SetTrack::Kind::Hedron;
        s.tracks.push_back (t);
        return s.tracks.back();
    }

    // where items overlap (a song's item running a little into the next song), the one that starts latest
    TimelineItem* itemFor (std::vector<TimelineItem>& items, double t)
    {
        TimelineItem* best = nullptr;
        for (auto& it : items)
            if (t >= it.start - 1.0e-6 && t < it.end - 1.0e-6 && (best == nullptr || it.start > best->start)) best = &it;
        return best;
    }

    std::vector<TimelineItem*> itemsAt (std::vector<TimelineItem>& items, double t)
    {
        std::vector<TimelineItem*> at;
        for (auto& it : items) if (t >= it.start - 1.0e-6 && t < it.end - 1.0e-6) at.push_back (&it);
        std::sort (at.begin(), at.end(), [] (const TimelineItem* a, const TimelineItem* b) { return a->start > b->start; });
        return at;
    }

    int nextMarkerNumber (const ShowSet& s, bool region)
    {
        int n = 0;
        for (const auto& m : s.markers) if (m.region == region) n = std::max (n, m.number);
        return n + 1;
    }
}

bool AppHost::Impl::isConnected (const AppHost&) { return true; }

juce::String AppHost::Impl::problem (const AppHost& h) { return h.lastProblem; }

void AppHost::settle() const
{
    const int n = play.waitStops();
    if (n == waitStopsSeen)
    {
        // A song jump made in the very block in which the wait stopped the set: the player carries it out with its
        // next block, and until then its position may still be the wait's. Looked at again for a moment, so the
        // cursor ends at the jump's target.
        if (resettleUntilMs > 0.0)
        {
            if (! play.isPlaying()) editCursor = play.position();
            if (play.isPlaying() || juce::Time::getMillisecondCounterHiRes() > resettleUntilMs) resettleUntilMs = 0.0;
        }
        return;
    }
    // (the player counts the wait a moment before it says "stopped": seen in between, it is looked at again next
    // time, not ticked off, or PLAY would start from where it was pressed before, a song back)
    if (play.isPlaying()) return;
    waitStopsSeen = n;
    editCursor = play.position();
    resettleUntilMs = juce::Time::getMillisecondCounterHiRes() + 200.0;
}

ReaperBridge::Transport AppHost::Impl::transport (const AppHost& h)
{
    h.settle();
    ReaperBridge::Transport t;
    t.playing = h.play.isPlaying();
    t.editCursor = h.editCursor;
    t.playPosition = t.playing ? std::max (0.0, h.play.position() - h.outputLatency.load()) : h.editCursor;
    return t;
}

int AppHost::Impl::changeCount (const AppHost& h) { return h.doc.changeCount(); }

bool AppHost::Impl::read (const AppHost& h, TimelineData& out)
{
    out = {};
    const auto& s = h.doc.get();
    if (const int i = s.hedronTrack(); i >= 0)
        out.items = s.tracks[(size_t) i].midiItems;
    std::sort (out.items.begin(), out.items.end(), [] (const TimelineItem& a, const TimelineItem& b) { return a.start < b.start; });
    out.markers = s.markers;
    out.grid = s.tempo.grid (0.0, s.length() + 60.0);
    return true;
}

bool AppHost::Impl::apply (AppHost& h, const EditPlan& plan, int* skipped)
{
    if (skipped != nullptr) *skipped = 0;
    if (plan.isEmpty()) return true;
    int left = 0;
    h.doc.edit (plan.name.isNotEmpty() ? plan.name : juce::String ("Hedron: edit"), [&] (ShowSet& s)
    {
        auto& items = hedronTrackOf (s).midiItems;
        for (const auto& key : plan.remove)
            for (auto* it : itemsAt (items, key.start))
            {
                auto& ns = it->notes;
                auto f = std::find_if (ns.begin(), ns.end(), [&] (const TimelineNote& n)
                                       { return n.pitch == key.pitch && std::abs (n.start - key.start) < 2.0e-3; });
                if (f != ns.end()) { ns.erase (f); break; }
            }
        for (const auto& ev : plan.removeEvents)
            for (auto* it : itemsAt (items, ev.time))
            {
                auto& cs = it->ccs;
                auto f = std::find_if (cs.begin(), cs.end(), [&] (const TimelineCC& c)
                                       { return c.status == ev.status && c.number == ev.number && std::abs (c.time - ev.time) < 2.0e-3; });
                if (f != cs.end()) { cs.erase (f); break; }
            }
        for (const auto& ev : plan.addEvents)
            if (auto* it = itemFor (items, ev.time))
                it->ccs.push_back ({ ev.time, ev.number, ev.status == 0xC0 ? 0 : ev.value, ev.status });
        for (const auto& add : plan.add)
        {
            auto* it = itemFor (items, add.start);
            if (it == nullptr) { ++left; continue; }
            TimelineNote n;
            n.start = add.start;
            n.end = std::min (std::max (add.end, add.start + 0.005), it->end);
            n.pitch = juce::jlimit (0, 127, add.pitch);
            n.velocity = juce::jlimit (1, 127, add.velocity);
            it->notes.push_back (n);
        }
        for (auto& it : items)
        {
            std::sort (it.notes.begin(), it.notes.end(), [] (const TimelineNote& a, const TimelineNote& b) { return a.start < b.start; });
            std::sort (it.ccs.begin(), it.ccs.end(), [] (const TimelineCC& a, const TimelineCC& b) { return a.time < b.time; });
        }
        // markers (not regions), found by number
        for (const auto& m : plan.markers)
            for (auto& mk : s.markers)
                if (! mk.region && mk.number == m.number)
                {
                    mk.time = mk.end = std::max (0.0, m.to);
                    mk.name = m.name;
                    mk.colour = m.colour;
                    break;
                }
        for (const auto& m : plan.removeMarkers)
            s.markers.erase (std::remove_if (s.markers.begin(), s.markers.end(),
                                             [&] (const TimelineMarker& x) { return ! x.region && x.number == m.number; }),
                             s.markers.end());
        for (auto m : plan.addMarkers)
        {
            m.region = false;
            m.time = m.end = std::max (0.0, m.time);
            const bool taken = std::any_of (s.markers.begin(), s.markers.end(),
                                            [&] (const TimelineMarker& x) { return ! x.region && x.number == m.number; });
            if (m.number <= 0 || taken) m.number = nextMarkerNumber (s, false);
            s.markers.push_back (m);
        }
        std::stable_sort (s.markers.begin(), s.markers.end(), [] (const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });
    });
    if (skipped != nullptr) *skipped = left;
    return true;
}

juce::String AppHost::Impl::trackName (const AppHost& h)
{
    const auto& s = h.doc.get();
    const int i = s.hedronTrack();
    return i >= 0 ? s.tracks[(size_t) i].name : juce::String ("Hedron");
}

bool AppHost::Impl::createMidiItem (AppHost& h, double start, double end, const juce::String& name)
{
    if (end <= start) return false;
    h.doc.edit ("Hedron: new item", [&] (ShowSet& s)
    {
        TimelineItem it;
        it.start = start;
        it.end = end;
        it.name = name;
        hedronTrackOf (s).midiItems.push_back (it);
    });
    return true;
}

double AppHost::Impl::projectLength (const AppHost& h) { return h.doc.get().length(); }

std::vector<ReaperBridge::AudioTrack> AppHost::Impl::audioTracks (const AppHost& h)
{
    std::vector<ReaperBridge::AudioTrack> out;
    const auto& s = h.doc.get();
    for (size_t i = 0; i < s.tracks.size(); ++i)
    {
        const auto& t = s.tracks[i];
        if (t.kind == SetTrack::Kind::Hedron) continue;
        const int audio = (int) t.clips.size(), midi = (int) t.midiItems.size();
        if (audio + midi == 0) continue;
        out.push_back ({ (int) i, t.name, audio, midi });
    }
    return out;
}

bool AppHost::Impl::readTrackMidi (const AppHost& h, int trackIndex, double start, double end, std::vector<DrumNote>& out)
{
    out.clear();
    const auto& s = h.doc.get();
    if (! juce::isPositiveAndBelow (trackIndex, (int) s.tracks.size())) return false;
    for (const auto& it : s.tracks[(size_t) trackIndex].midiItems)
        for (const auto& n : it.notes)
            if (! n.muted && n.start >= start - 1.0e-6 && n.start < end && n.start >= it.start - 1.0e-6 && n.start < it.end)
                out.push_back ({ n.start, n.pitch, n.velocity });
    std::sort (out.begin(), out.end(), [] (const DrumNote& x, const DrumNote& y) { return x.time < y.time; });
    return true;
}

bool AppHost::Impl::readTrackAudio (const AppHost& h, int trackIndex, double start, double end, int sampleRate,
                                    std::vector<float>& mono, const std::function<bool (float)>& progress)
{
    mono.clear();
    const auto& s = h.doc.get();
    if (! juce::isPositiveAndBelow (trackIndex, (int) s.tracks.size()) || end <= start || sampleRate <= 0) return false;
    const auto total = (size_t) ((end - start) * sampleRate);
    mono.assign (total, 0.0f);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto& clips = s.tracks[(size_t) trackIndex].clips;
    for (size_t ci = 0; ci < clips.size(); ++ci)
    {
        const auto& c = clips[ci];
        if (c.muted || c.position >= end || c.position + c.length <= start) continue;
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (s.resolve (c.file)));
        if (reader == nullptr || reader->lengthInSamples <= 0) continue;
        // the clip's part inside [start, end), read in one go at the file's rate, then resampled (linear: it's for analysis)
        const double from = std::max (start, c.position), to = std::min (end, c.position + c.length);
        const double fileRate = reader->sampleRate * c.rate;
        const double srcStart = (c.offset + (from - c.position) * c.rate) * reader->sampleRate;
        const auto srcLen = (int) std::ceil ((to - from) * fileRate) + 2;
        juce::AudioBuffer<float> buf ((int) std::min (2u, reader->numChannels), srcLen);
        buf.clear();
        const auto fileLen = reader->lengthInSamples;
        // looped clips: read piecewise
        int done = 0;
        auto pos = (juce::int64) srcStart;
        while (done < srcLen)
        {
            if (c.loop) pos %= fileLen;
            if (pos >= fileLen) break;
            const int n = (int) std::min ((juce::int64) (srcLen - done), fileLen - pos);
            reader->read (&buf, done, n, pos, true, buf.getNumChannels() > 1);
            done += n;
            pos += n;
            if (! c.loop) break;
        }
        const auto outFrom = (size_t) ((from - start) * sampleRate);
        const auto outN = (size_t) ((to - from) * sampleRate);
        const double step = fileRate / sampleRate;
        for (size_t i = 0; i < outN && outFrom + i < total; ++i)
        {
            const double x = (double) i * step;
            const int k = (int) x;
            if (k + 1 >= srcLen) break;
            const float f = (float) (x - k);
            float v = 0.0f;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                v += buf.getSample (ch, k) + (buf.getSample (ch, k + 1) - buf.getSample (ch, k)) * f;
            mono[outFrom + i] += v * c.gain / (float) buf.getNumChannels();
        }
        if (progress && ! progress ((float) (ci + 1) / (float) clips.size())) return false;
    }
    return true;
}

ReaperBridge::AudioItem AppHost::Impl::songAudio (const AppHost& h, double at)
{
    ReaperBridge::AudioItem out;
    const auto& s = h.doc.get();
    double bestLen = -1.0;
    for (const auto& t : s.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.role == Role::Click || t.role == Role::Cues) continue;
        for (const auto& c : t.clips)
            if (at >= c.position && at < c.position + c.length && c.length > bestLen)
            {
                bestLen = c.length;
                out.found = true;
                out.start = c.position;
                out.end = c.position + c.length;
                out.file = s.resolve (c.file).getFullPathName();
                out.takeName = c.name.isNotEmpty() ? c.name : s.resolve (c.file).getFileName();
            }
    }
    return out;
}

bool AppHost::Impl::addRegion (AppHost& h, double start, double end, const juce::String& name)
{
    if (end <= start) return false;
    h.doc.edit ("Add song " + name, [&] (ShowSet& s)
    {
        TimelineMarker m;
        m.region = true;
        m.time = std::max (0.0, start);
        m.end = end;
        m.name = name;
        m.number = nextMarkerNumber (s, true);
        s.markers.push_back (m);
        std::stable_sort (s.markers.begin(), s.markers.end(), [] (const TimelineMarker& a, const TimelineMarker& b) { return a.time < b.time; });
    });
    return true;
}

bool AppHost::Impl::renameRegion (AppHost& h, int number, double start, double end, const juce::String& name)
{
    bool found = false;
    for (const auto& m : h.doc.get().markers) found = found || (m.region && m.number == number);
    if (! found) return false;
    h.doc.edit ("Rename song " + name, [&] (ShowSet& s)
    {
        for (auto& m : s.markers)
            if (m.region && m.number == number) { m.time = start; m.end = end; m.name = name; }
    });
    return true;
}

bool AppHost::Impl::removeRegion (AppHost& h, int number)
{
    h.doc.edit ("Remove song", [&] (ShowSet& s)
    {
        s.markers.erase (std::remove_if (s.markers.begin(), s.markers.end(),
                                         [&] (const TimelineMarker& m) { return m.region && m.number == number; }), s.markers.end());
    });
    return true;
}

bool AppHost::Impl::readMarkers (const AppHost& h, std::vector<TimelineMarker>& out)
{
    out = h.doc.get().markers;
    return true;
}

void AppHost::Impl::getTimeSelection (const AppHost& h, double& start, double& end) { start = h.selStart; end = h.selEnd; }
void AppHost::Impl::setTimeSelection (AppHost& h, double start, double end) { h.selStart = start; h.selEnd = end; }

void AppHost::Impl::runAction (AppHost& h, int command)
{
    switch (command)
    {
        case 40044: if (h.play.isPlaying()) stop (h); else play (h); break;   // play/stop
        case 1007:  play (h); break;
        case 1016:  stop (h); break;
        case 1008:  h.play.pause(); break;
        case 40026: if (h.onSave) h.onSave(); break;                           // save
        case 40029: if (h.onUndo) h.onUndo (false); else h.doc.undo(); break;
        case 40030: if (h.onUndo) h.onUndo (true); else h.doc.redo(); break;
        default: break;
    }
}

void AppHost::Impl::play (AppHost& h)
{
    if (h.play.isPlaying()) return;
    h.settle();   // (after it was seen stopped: a wait that stopped it this very moment is counted by now)
    h.play.seek (h.editCursor);
    h.play.play();
}

void AppHost::Impl::stop (AppHost& h)
{
    // (it stopped by itself for a song that waits: it stays there, it doesn't go back to where PLAY was pressed)
    h.settle();
    if (h.play.isPlaying()) h.play.stop();
}

void AppHost::Impl::getLoop (const AppHost& h, double& start, double& end, bool& repeat)
{
    start = h.loopStart;
    end = h.loopEnd;
    repeat = h.loopOn;
}

void AppHost::Impl::setLoop (AppHost& h, double start, double end, bool repeat)
{
    h.loopStart = start;
    h.loopEnd = end;
    h.loopOn = repeat;
    h.play.setLoop (start, end, repeat && end > start);
}

void AppHost::Impl::seek (AppHost& h, double seconds)
{
    h.waitStopsSeen = h.play.waitStops();
    h.resettleUntilMs = 0.0;
    h.editCursor = std::max (0.0, seconds);
    h.play.seek (h.editCursor);
}

} // namespace sl
