#include "AppRecord.h"
#include "RppExport.h"
#include "RppImport.h"

#include <cmath>
#include <thread>

namespace sl
{

namespace
{
using int64 = juce::int64;
constexpr int kEvents = 1024;
constexpr int kChunk = 4096;               // frames the writer takes at a time
constexpr double kFlushMs = 2000.0;        // the WAV headers are written this often

juce::String twoDigits (int n) { return juce::String (n).paddedLeft ('0', 2); }

juce::String mmss (double seconds)
{
    const int s = (int) std::floor (std::max (0.0, seconds) + 1.0e-6);
    if (s >= 3600) return juce::String (s / 3600) + ":" + twoDigits ((s / 60) % 60) + ":" + twoDigits (s % 60);
    return juce::String (s / 60) + ":" + twoDigits (s % 60);
}

juce::String mmssms (double seconds)
{
    const double a = std::abs (seconds);
    const int s = (int) std::floor (a + 1.0e-9);
    const int ms = juce::jlimit (0, 999, (int) std::llround ((a - s) * 1000.0));
    return (seconds < 0.0 ? "-" : "") + juce::String (s / 60) + ":" + twoDigits (s % 60) + "." + juce::String (ms).paddedLeft ('0', 3);
}
}

//==============================================================================
struct TakeRecorder::Writer final : juce::Thread
{
    Writer (TakeRecorder& o, int channels, int frames)
        : juce::Thread ("Hedron recorder"), owner (o), ring (frames + 1), buffer (juce::jmax (1, channels), frames + 1), events (kEvents)
    {
        slots.resize ((size_t) kEvents);
        chunk.setSize (juce::jmax (1, channels), kChunk);
        formats.registerBasicFormats();
    }

    ~Writer() override { stopThread (10000); }

    TakeRecorder& owner;
    juce::AbstractFifo ring;
    juce::AudioBuffer<float> buffer;
    juce::AbstractFifo events;
    std::vector<Event> slots;
    juce::AudioBuffer<float> chunk;
    std::vector<int> ints;
    juce::AudioFormatManager formats;

    // the take being written (the writer's)
    bool open = false;
    Take take;
    std::vector<std::unique_ptr<juce::AudioFormatWriter>> files;
    juce::Time started;
    int64 wpos = 0, frames = 0;
    double lastFlush = 0.0, lastDataMs = 0.0;
    std::atomic<bool> finished { false };
    std::mutex errorLock;
    juce::String error;

    void setError (const juce::String& e)
    {
        const std::lock_guard<std::mutex> l (errorLock);
        if (error.isEmpty()) error = e;
    }

    void run() override
    {
        lastDataMs = juce::Time::getMillisecondCounterHiRes();
        while (! threadShouldExit())
        {
            if (owner.writerHeld.load()) { wait (5); continue; }
            const bool audioInTake = owner.inTakeNow.load();
            // the next event, when the data before it is written
            if (events.getNumReady() > 0)
            {
                int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
                events.prepareToRead (1, s1, n1, s2, n2);
                const auto e = slots[(size_t) (n1 > 0 ? s1 : s2)];
                if (e.at <= wpos)
                {
                    handle (e);
                    events.finishedRead (1);
                    continue;
                }
                const int ready = ring.getNumReady();
                const int n = (int) juce::jmin ((int64) ready, e.at - wpos, (int64) kChunk);
                if (n > 0) { drain (n); continue; }
                wait (2);
                continue;
            }
            if (const int ready = ring.getNumReady(); ready > 0) { drain (juce::jmin (ready, kChunk)); continue; }
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (open && now - lastFlush > kFlushMs) flushAll();
            if (owner.stopAsked.load())
            {
                // REC off: the audio thread ends the take (or no audio callbacks come any more: the interface is gone)
                if (! audioInTake && events.getNumReady() == 0 && ring.getNumReady() == 0)
                {
                    if (open) close();
                    break;
                }
                if (now - lastDataMs > 1500.0 && events.getNumReady() == 0 && ring.getNumReady() == 0)
                {
                    if (open) close();
                    break;
                }
            }
            wait (5);
        }
        // (stopped from outside, Hedron quitting: what is in the buffer still goes into the files)
        for (int guard = 0; guard < 100000; ++guard)
        {
            if (events.getNumReady() > 0)
            {
                int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
                events.prepareToRead (1, s1, n1, s2, n2);
                const auto e = slots[(size_t) (n1 > 0 ? s1 : s2)];
                const int n = (int) juce::jmin ((int64) ring.getNumReady(), e.at - wpos, (int64) kChunk);
                if (e.at <= wpos) { handle (e); events.finishedRead (1); }
                else if (n > 0) drain (n);
                else break;
            }
            else if (const int ready = ring.getNumReady(); ready > 0) drain (juce::jmin (ready, kChunk));
            else break;
        }
        if (open) close();
        finished.store (true);
        owner.isArmed.store (false);
    }

    void drain (int n)
    {
        int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
        ring.prepareToRead (n, s1, n1, s2, n2);
        const int channels = buffer.getNumChannels();
        int done = 0;
        for (auto [start, size] : { std::pair<int, int> { s1, n1 }, std::pair<int, int> { s2, n2 } })
        {
            if (size <= 0) continue;
            for (int c = 0; c < channels; ++c) chunk.copyFrom (c, done, buffer, c, start, size);
            done += size;
        }
        ring.finishedRead (done);
        write (chunk, done);
        wpos += done;
        lastDataMs = juce::Time::getMillisecondCounterHiRes();
    }

    void write (const juce::AudioBuffer<float>& data, int n)
    {
        if (! open || n <= 0) return;
        if ((int) ints.size() < n) ints.resize ((size_t) n);
        for (size_t i = 0; i < files.size(); ++i)
        {
            if (files[i] == nullptr) continue;
            // 24 bit as the interface delivers it: a sample of k / 2^23 is stored as k, exactly (JUCE's own float
            // conversion scales by 2^31 - 1 and can be one step off)
            const float* src = data.getReadPointer ((int) juce::jmin ((int) i, data.getNumChannels() - 1));
            for (int k = 0; k < n; ++k)
                ints[(size_t) k] = juce::jlimit (-8388608, 8388607, (int) std::lrint ((double) src[k] * 8388608.0)) * 256;
            const int* ch[] = { ints.data(), nullptr };
            if (! files[i]->write (ch, n))
            {
                setError ("Couldn't write \"" + take.files[i].getFileName() + "\" (is the disk full?)");
                files[i].reset();
            }
        }
        frames += n;
    }

    void flushAll()
    {
        for (auto& f : files) if (f != nullptr) f->flush();
        lastFlush = juce::Time::getMillisecondCounterHiRes();
    }

    void handle (const Event& e)
    {
        switch (e.kind)
        {
            case Ev::Start:  start (e); break;
            case Ev::Stretch:
                if (open)
                {
                    auto& prev = take.stretches.back();
                    const double at = (double) e.file / take.sampleRate;
                    if (at <= prev.fileStart + 1.0e-9) prev = { prev.fileStart, 0.0, e.setTime, e.playing };
                    else take.stretches.push_back ({ at, 0.0, e.setTime, e.playing });
                }
                break;
            case Ev::Gap:
            {
                int64 left = e.length;
                chunk.clear();
                while (left > 0)
                {
                    const int n = (int) juce::jmin (left, (int64) kChunk);
                    write (chunk, n);
                    left -= n;
                }
                wpos += e.length;
                if (open) { ++take.droppedBlocks; take.droppedSeconds += (double) e.length / take.sampleRate; }
                break;
            }
            case Ev::End:    if (open) close(); break;
        }
    }

    void start (const Event& e)
    {
        if (open) close();
        const auto& o = owner.opts;
        take = {};
        take.sampleRate = o.sampleRate;
        take.inputs = o.inputs;
        started = owner.clock ? owner.clock() : juce::Time (e.wallMs);
        const auto base = folderName (started, o.setName, o.place);
        auto folder = o.root.getChildFile (base);
        for (int n = 2; folder.exists(); ++n) folder = o.root.getChildFile (base + " " + juce::String (n));
        take.folder = folder;
        {
            const std::lock_guard<std::mutex> l (owner.setLock);
            owner.folderNow = folder;
        }
        frames = 0;
        files.clear();
        const auto made = folder.createDirectory();
        if (made.failed()) setError ("Couldn't make the take's folder \"" + folder.getFullPathName() + "\": " + made.getErrorMessage());
        juce::WavAudioFormat wav;
        for (const auto& in : o.inputs)
        {
            const auto f = folder.getChildFile (fileName (in));
            take.files.push_back (f);
            std::unique_ptr<juce::AudioFormatWriter> w;
            if (! made.failed())
                if (auto stream = f.createOutputStream())
                {
                    std::unique_ptr<juce::OutputStream> os (stream.release());
                    w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (o.sampleRate).withNumChannels (1).withBitsPerSample (24));
                }
            if (w == nullptr && ! made.failed()) setError ("Couldn't make \"" + f.getFullPathName() + "\"");
            files.push_back (std::move (w));
        }
        take.stretches.push_back ({ 0.0, 0.0, e.setTime, e.playing });
        open = true;
        flushAll();   // (the files are there, readable, from the first moment)
    }

    void close()
    {
        open = false;
        for (auto& f : files) f.reset();   // (the header is written as each one closes)
        files.clear();
        take.seconds = (double) frames / take.sampleRate;
        // each stretch runs to the next one (the last to the end of the files)
        auto& st = take.stretches;
        st.erase (std::remove_if (st.begin(), st.end(), [this] (const Stretch& s) { return s.fileStart >= take.seconds - 1.0e-9 && take.seconds > 0.0; }), st.end());
        for (size_t i = 0; i < st.size(); ++i)
            st[i].length = (i + 1 < st.size() ? st[i + 1].fileStart : take.seconds) - st[i].fileStart;
        {
            const std::lock_guard<std::mutex> l (errorLock);
            take.error = error;
        }
        ShowSet s;
        {
            const std::lock_guard<std::mutex> l (owner.setLock);
            s = owner.set;
        }
        if (take.folder.isDirectory())
        {
            take.project = take.folder.getChildFile (take.folder.getFileName() + ".RPP");
            if (! take.project.replaceWithText (projectText (s, take, take.project))) setError ("Couldn't write the REAPER project of the take");
            take.info = take.folder.getChildFile ("take.txt");
            take.info.replaceWithText (infoText (s, owner.opts, take, started));
        }
        const std::lock_guard<std::mutex> l (owner.setLock);
        owner.done.push_back (take);
    }
};

//==============================================================================
TakeRecorder::TakeRecorder() = default;

TakeRecorder::~TakeRecorder()
{
    stopAsked.store (true);
    isArmed.store (false);
    while (audioBusy.load()) std::this_thread::yield();
    writer.reset();
}

juce::String TakeRecorder::arm (const Options& o)
{
    if (armed()) return {};
    if (o.inputs.empty()) return "No input is ticked to be recorded.";
    if (o.sampleRate <= 0.0) return "No audio interface is open.";
    if (! o.root.isDirectory() && o.root.createDirectory().failed()) return "Couldn't make the recordings folder \"" + o.root.getFullPathName() + "\".";
    // the audio thread isn't in the middle of a block with the buffers of the take before
    while (audioBusy.load()) std::this_thread::yield();
    writer.reset();
    opts = o;
    const int frames = juce::jmax (8192, (int) (o.bufferSeconds * o.sampleRate));
    writer = std::make_unique<Writer> (*this, (int) o.inputs.size(), frames);
    ring = &writer->ring;
    ringBuffer = &writer->buffer;
    events = &writer->events;
    eventSlots = writer->slots.data();
    inTake = started = inTail = false;
    stream = inFile = tailLeft = 0;
    droppedNow.store (0);
    takeFrames.store (0);
    stopAsked.store (false);
    inTakeNow.store (false);
    {
        const std::lock_guard<std::mutex> l (setLock);
        folderNow = juce::File();
    }
    writer->startThread (juce::Thread::Priority::high);
    isArmed.store (true, std::memory_order_release);
    return {};
}

void TakeRecorder::disarm()
{
    if (! armed()) return;
    stopAsked.store (true);
    if (writer != nullptr) writer->notify();
}

double TakeRecorder::takeSeconds() const { return opts.sampleRate > 0.0 ? (double) takeFrames.load() / opts.sampleRate : 0.0; }

juce::String TakeRecorder::writerError() const
{
    if (writer == nullptr) return {};
    const std::lock_guard<std::mutex> l (writer->errorLock);
    return writer->error;
}

juce::File TakeRecorder::currentFolder() const
{
    const std::lock_guard<std::mutex> l (setLock);
    return folderNow;
}

std::vector<TakeRecorder::Take> TakeRecorder::takesDone()
{
    const std::lock_guard<std::mutex> l (setLock);
    return std::exchange (done, {});
}

void TakeRecorder::setSet (const ShowSet& s)
{
    const std::lock_guard<std::mutex> l (setLock);
    set = s;
}

bool TakeRecorder::waitUntilWritten (int timeoutMs)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (juce::Time::getMillisecondCounter() < until)
    {
        if (writer == nullptr || writer->finished.load()) return true;
        if (! stopAsked.load() && ring != nullptr && ring->getNumReady() == 0 && events->getNumReady() == 0) return true;
        juce::Thread::sleep (2);
    }
    return false;
}

//==============================================================================
bool TakeRecorder::push (const Event& e)
{
    const auto scope = events->write (1);
    if (scope.blockSize1 + scope.blockSize2 < 1) return false;
    eventSlots[scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2] = e;
    return true;
}

void TakeRecorder::writeFrames (const float* const* inputs, int numInputs, int from, int n)
{
    if (n <= 0) return;
    const int channels = (int) opts.inputs.size();
    if (ring->getFreeSpace() < n)
    {
        // the writer is behind (a disk that stalls): this block is dropped, the writer puts silence in its place
        Event e;
        e.kind = Ev::Gap;
        e.at = stream;
        e.length = n;
        push (e);
        droppedNow.fetch_add (1, std::memory_order_relaxed);
    }
    else
    {
        const auto scope = ring->write (n);
        int done = 0;
        for (auto [start, size] : { std::pair<int, int> { scope.startIndex1, scope.blockSize1 }, std::pair<int, int> { scope.startIndex2, scope.blockSize2 } })
        {
            if (size <= 0) continue;
            for (int c = 0; c < channels; ++c)
            {
                const int ch = opts.inputs[(size_t) c].channel;
                const float* src = ch >= 0 && ch < numInputs && inputs != nullptr ? inputs[ch] : nullptr;
                if (src != nullptr) ringBuffer->copyFrom (c, start, src + from + done, size);
                else ringBuffer->clear (c, start, size);
            }
            done += size;
        }
    }
    stream += n;
    inFile += n;
    takeFrames.store (inFile, std::memory_order_relaxed);
}

void TakeRecorder::process (const float* const* inputs, int numInputs, int numSamples, const AppPlayer::Span* spans, int numSpans)
{
    audioBusy.store (true, std::memory_order_seq_cst);
    struct Done { std::atomic<bool>& f; ~Done() { f.store (false, std::memory_order_release); } } busy { audioBusy };
    if (! isArmed.load (std::memory_order_acquire) || ring == nullptr || numSamples <= 0) return;
    const double sr = opts.sampleRate;
    const int64 latency = juce::jmax (0, opts.latencyIn + opts.latencyOut);
    const bool stop = stopAsked.load (std::memory_order_relaxed);
    if (stop && ! inTake) return;
    const AppPlayer::Span still { 0, lastSet, false };
    if (numSpans <= 0) { spans = &still; numSpans = 1; }

    for (int k = 0; k < numSpans; ++k)
    {
        const auto& sp = spans[k];
        const int from = juce::jlimit (0, numSamples, k == 0 ? 0 : sp.offset);
        const int to = k + 1 < numSpans ? juce::jlimit (from, numSamples, spans[k + 1].offset) : numSamples;
        const int n = to - from;
        if (n <= 0) continue;
        const bool want = ! stop && (sp.playing || (opts.whole && started));
        if (want && ! inTake)
        {
            // a take starts: what the inputs deliver now was played to what was heard `latency` ago
            Event e;
            e.kind = Ev::Start;
            e.at = stream;
            e.file = 0;
            e.setTime = sp.seconds - (double) latency / sr;
            e.playing = sp.playing;
            e.wallMs = juce::Time::currentTimeMillis();
            push (e);
            inTake = started = true;
            inTail = false;
            inFile = 0;
            lastSet = sp.seconds;
            lastPlaying = sp.playing;
        }
        else if (want && inTake)
        {
            if (inTail) inTail = false;   // (PLAY again before the last of the take was in)
            if (sp.playing != lastPlaying || std::abs (sp.seconds - lastSet) > 0.5 / sr)
            {
                // a jump, a stop, PLAY again: a new stretch, `latency` later in the files
                Event e;
                e.kind = Ev::Stretch;
                e.at = stream;
                e.file = inFile + latency;
                e.setTime = sp.seconds;
                e.playing = sp.playing;
                push (e);
            }
            lastSet = sp.seconds;
            lastPlaying = sp.playing;
        }
        if (! inTake) continue;
        if (! want)
        {
            // the take ends: the last of what was played reaches the inputs `latency` later, so that much more
            if (! inTail) { inTail = true; tailLeft = latency; }
            const int m = (int) juce::jmin ((int64) n, tailLeft);
            writeFrames (inputs, numInputs, from, m);
            tailLeft -= m;
            if (tailLeft <= 0)
            {
                Event e;
                e.kind = Ev::End;
                e.at = stream;
                push (e);
                inTake = inTail = false;
                lastPlaying = false;
            }
            continue;
        }
        writeFrames (inputs, numInputs, from, n);
        if (sp.playing) lastSet += (double) n / sr;
    }
    inTakeNow.store (inTake, std::memory_order_release);
}

//==============================================================================
std::vector<TakeRecorder::Placed> TakeRecorder::place (const std::vector<Stretch>& stretches, double setEnd)
{
    std::vector<Placed> out;
    std::vector<std::pair<double, double>> taken;   // the set's time already covered by an earlier stretch
    double after = setEnd;
    for (const auto& s : stretches)
        if (s.playing) after = std::max (after, s.setTime + s.length);
    after += 4.0;
    int talk = 0, again = 0;
    for (const auto& s : stretches)
    {
        if (s.length <= 1.0e-4) continue;
        bool free = s.playing;
        if (free)
            for (const auto& [a, b] : taken)
                if (std::min (b, s.setTime + s.length) - std::max (a, s.setTime) > std::min (0.05, 0.5 * std::min (b - a, s.length))) { free = false; break; }
        Placed p;
        p.fileStart = s.fileStart;
        p.length = s.length;
        p.playing = s.playing;
        if (free && s.setTime < 0.0)
        {
            // (it started before the set's start: what lies before 0 is left out)
            p.fileStart -= s.setTime;
            p.length += s.setTime;
            if (p.length <= 1.0e-4) continue;
        }
        if (free)
        {
            p.at = std::max (0.0, s.setTime);
            p.aligned = true;
            taken.push_back ({ p.at, p.at + p.length });
        }
        else
        {
            p.at = after;
            p.aligned = false;
            p.label = s.playing ? "Played again " + juce::String (++again) : "Between songs " + juce::String (++talk);
            after += s.length + 1.0;
        }
        out.push_back (p);
    }
    return out;
}

juce::String TakeRecorder::folderName (juce::Time t, const juce::String& setName, const juce::String& place)
{
    auto clean = [] (const juce::String& s)
    {
        juce::String out;
        for (auto c : s)
            out << (juce::String ("/\\:*?\"<>|").containsChar (c) || c < 32 ? juce::juce_wchar ('-') : c);
        return out.trim().trimCharactersAtStart (".").trim();
    };
    auto name = t.formatted ("%Y-%m-%d %H.%M") + " " + (clean (setName).isNotEmpty() ? clean (setName) : juce::String ("New set"));
    if (clean (place).isNotEmpty()) name << " (" << clean (place) << ")";
    return name;
}

juce::String TakeRecorder::fileName (const Input& in)
{
    juce::String name;
    for (auto c : in.name.trim())
        name << (juce::String ("/\\:*?\"<>|").containsChar (c) || c < 32 ? juce::juce_wchar ('-') : c);
    name = name.trim().trimCharactersAtStart (".");
    if (name.isEmpty()) name = "Input " + juce::String (in.channel + 1);
    return twoDigits (in.channel + 1) + " " + name + ".wav";
}

double TakeRecorder::secondsLeft (juce::int64 bytesFree, int channels, double sampleRate)
{
    if (channels <= 0 || sampleRate <= 0.0) return 0.0;
    return (double) juce::jmax ((juce::int64) 0, bytesFree) / ((double) channels * sampleRate * 3.0);
}

juce::String TakeRecorder::timeLeftText (double seconds)
{
    const int minutes = (int) std::floor (seconds / 60.0);
    if (minutes < 1) return "under a minute";
    if (minutes < 60) return juce::String (minutes) + " min";
    return juce::String (minutes / 60) + " h " + juce::String (minutes % 60) + " min";
}

juce::String TakeRecorder::projectText (const ShowSet& set, const Take& take, const juce::File& project)
{
    ShowSet s;
    s.file = set.file;
    s.tempo = set.tempo;
    s.markers = set.markers;
    s.metronome.on = false;
    s.cues.on = false;
    s.masterOutputs = { TrackOutput {} };
    const auto placed = place (take.stretches, set.length());
    int number = 0;
    for (const auto& m : s.markers) number = std::max (number, m.number);
    for (const auto& p : placed)
        if (! p.aligned)
        {
            TimelineMarker m;
            m.time = p.at;
            m.name = p.label;
            m.number = ++number;
            s.markers.push_back (m);
        }
    for (size_t i = 0; i < take.files.size(); ++i)
    {
        SetTrack t;
        t.kind = SetTrack::Kind::Audio;
        t.name = i < take.inputs.size() ? take.files[i].getFileNameWithoutExtension() : take.files[i].getFileNameWithoutExtension();
        t.role = Role::Other;
        t.ownOutputs = true;
        t.toMaster = true;
        for (const auto& p : placed)
        {
            AudioClip c;
            c.file = take.files[i].getFullPathName();
            c.name = take.files[i].getFileName();
            c.position = p.at;
            c.length = p.length;
            c.offset = p.fileStart;
            t.clips.push_back (c);
        }
        s.tracks.push_back (std::move (t));
    }
    RppExportOptions opt;
    opt.place.name = "the recording";
    opt.writeCueFiles = false;
    opt.stopMarkers = false;
    RppExportReport report;
    return rppExportText (s, project, opt, report);
}

juce::String TakeRecorder::infoText (const ShowSet& set, const Options& o, const Take& take, juce::Time started)
{
    juce::String t;
    t << "Hedron recording\n\n";
    t << "Date:       " << started.formatted ("%Y-%m-%d %H:%M:%S") << "\n";
    t << "Set:        " << (o.setName.isNotEmpty() ? o.setName : juce::String ("New set"))
      << (o.setFile != juce::File() ? " (" + o.setFile.getFullPathName() + ")" : juce::String()) << "\n";
    t << "Place:      " << o.place << "\n";
    t << "Interface:  " << o.interfaceName << ", " << juce::String (o.sampleRate, 0) << " Hz, 24-bit WAV, one mono file per input\n";
    t << "Inputs:     ";
    juce::StringArray ins;
    for (const auto& in : o.inputs) ins.add (fileName (in).upToLastOccurrenceOf (".wav", false, true) + " (input " + juce::String (in.channel + 1) + ")");
    t << ins.joinIntoString (", ") << "\n";
    t << "Length:     " << mmss (take.seconds) << "\n";
    t << "Mode:       " << (o.whole ? "the whole rehearsal (through stops)" : "while the set plays") << "\n";
    const double latencyMs = 1000.0 * (o.latencyIn + o.latencyOut) / juce::jmax (1.0, o.sampleRate);
    t << "Latency:    " << juce::String (latencyMs, 1) << " ms (input " << o.latencyIn << " + output " << o.latencyOut
      << " samples): the files are placed that much earlier in the set\n";
    if (! take.stretches.empty())
        t << "Starts at:  " << mmssms (take.stretches.front().setTime) << " in the set\n";
    // the songs that were played (a region a playing stretch covers for a second or more, or for most of the stretch)
    juce::StringArray songs;
    std::vector<const TimelineMarker*> regions;
    for (const auto& m : set.markers) if (m.region) regions.push_back (&m);
    std::stable_sort (regions.begin(), regions.end(), [] (const TimelineMarker* a, const TimelineMarker* b) { return a->time < b->time; });
    for (size_t r = 0; r < regions.size(); ++r)
        for (const auto& s : take.stretches)
            if (s.playing && std::min (regions[r]->end, s.setTime + s.length) - std::max (regions[r]->time, s.setTime) > std::min (1.0, 0.5 * s.length))
            {
                songs.add (juce::String ((int) r + 1) + " " + regions[r]->name);
                break;
            }
    t << "Songs:      " << (songs.isEmpty() ? juce::String ("none") : songs.joinIntoString (", ")) << "\n";
    t << "Dropped:    " << (take.droppedBlocks == 0 ? juce::String ("nothing")
                                                    : juce::String (take.droppedBlocks) + " blocks (" + juce::String (take.droppedSeconds, 2)
                                                      + " s, silence put in their place: the disk didn't keep up)") << "\n";
    if (take.error.isNotEmpty()) t << "Problem:    " << take.error << "\n";
    t << "\nWhat was played where (the files from - to, at in the set):\n";
    for (const auto& p : place (take.stretches, set.length()))
        t << "  " << mmssms (p.fileStart) << " - " << mmssms (p.fileStart + p.length) << "  "
          << (p.aligned ? "at " + mmssms (p.at) + " in the set" : p.label + " (in the REAPER project at " + mmssms (p.at) + ", after the set)") << "\n";
    t << "\nREAPER: open \"" << take.folder.getFileName() << ".RPP\": one track per file, lined up with the songs.\n";
    return t;
}

//==============================================================================
bool TakeRecorder::readTakeFolder (const juce::File& folder, TakeFolder& out, juce::String& error)
{
    out = {};
    out.folder = folder;
    out.project = folder.getChildFile (folder.getFileName() + ".RPP");
    if (! out.project.existsAsFile())
        for (const auto& f : folder.findChildFiles (juce::File::findFiles, false, "*.RPP;*.rpp")) { out.project = f; break; }
    ShowSet s;
    RppImportReport report;
    if (! importRpp (out.project, s, report, error)) return false;
    for (const auto& t : s.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.clips.empty()) continue;
        out.files.push_back (s.resolve (t.clips.front().file));
        if (! out.placed.empty()) continue;
        for (const auto& c : t.clips)
        {
            Placed p;
            p.fileStart = c.offset;
            p.length = c.length;
            p.at = c.position;
            // the stretches after the set have a marker of their own ("Between songs 1", "Played again 2")
            for (const auto& m : s.markers)
                if (! m.region && std::abs (m.time - c.position) < 1.0e-3 && (m.name.startsWith ("Between songs") || m.name.startsWith ("Played again")))
                {
                    p.aligned = false;
                    p.playing = m.name.startsWith ("Played again");
                    p.label = m.name;
                }
            out.placed.push_back (p);
        }
    }
    if (out.files.empty()) { error = "The take's REAPER project has no files."; return false; }
    return true;
}

juce::Array<juce::File> TakeRecorder::takesIn (const juce::File& root)
{
    juce::Array<juce::File> out;
    for (const auto& d : root.findChildFiles (juce::File::findDirectories, false))
        if (d.getChildFile ("take.txt").existsAsFile()) out.add (d);
    std::sort (out.begin(), out.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName() > b.getFileName(); });
    return out;
}

juce::String TakeRecorder::stemTrackName (DrumKind k)
{
    switch (k)
    {
        case DrumKind::Kick:  return "Kick (drum stem)";
        case DrumKind::Snare: return "Snare (drum stem)";
        case DrumKind::Toms:  return "Toms (drum stem)";
        case DrumKind::Crash: return "Overheads (drum stem)";
        case DrumKind::HiHat: return "Hi-hat (drum stem)";
    }
    return "Drums (drum stem)";
}

int TakeRecorder::guessDrumKind (const juce::String& name)
{
    const auto n = " " + name.toLowerCase().replaceCharacters ("_-.()", "     ") + " ";
    auto has = [&n] (std::initializer_list<const char*> words) { for (auto* w : words) if (n.contains (w)) return true; return false; };
    if (has ({ "kick", " bd ", "bass drum", "kik" })) return (int) DrumKind::Kick;
    if (has ({ "snare", " sn ", " sd " })) return (int) DrumKind::Snare;
    if (has ({ "tom", "floor" })) return (int) DrumKind::Toms;
    if (has ({ "hat", " hh ", "ride" })) return (int) DrumKind::HiHat;
    if (has ({ "overhead", " oh", "cymbal", "crash" })) return (int) DrumKind::Crash;
    return -1;
}

int TakeRecorder::addDrumStems (ShowSet& set, const TakeFolder& take, const std::vector<int>& kinds)
{
    int added = 0;
    for (int k = 0; k < kDrumKinds; ++k)
    {
        std::vector<juce::File> files;
        for (size_t i = 0; i < take.files.size() && i < kinds.size(); ++i)
            if (kinds[i] == k) files.push_back (take.files[i]);
        if (files.empty()) continue;
        const auto name = stemTrackName ((DrumKind) k);
        auto it = std::find_if (set.tracks.begin(), set.tracks.end(), [&] (const SetTrack& t) { return t.kind == SetTrack::Kind::Audio && t.name == name; });
        if (it == set.tracks.end())
        {
            SetTrack t;
            t.kind = SetTrack::Kind::Audio;
            t.name = name;
            t.role = Role::Other;
            t.muted = true;   // never sounds: it's there for the lights
            set.tracks.push_back (t);
            it = set.tracks.end() - 1;
        }
        auto& track = *it;
        track.muted = true;
        for (const auto& p : take.placed)
        {
            if (! p.aligned) continue;
            // the newer take takes this place on the track
            track.clips.erase (std::remove_if (track.clips.begin(), track.clips.end(), [&] (const AudioClip& c)
                                               { return c.position < p.at + p.length - 0.01 && c.position + c.length > p.at + 0.01; }),
                               track.clips.end());
        }
        for (const auto& p : take.placed)
        {
            if (! p.aligned) continue;
            for (const auto& f : files)
            {
                AudioClip c;
                c.file = f.getFullPathName();
                c.name = f.getFileName();
                c.position = p.at;
                c.length = p.length;
                c.offset = p.fileStart;
                track.clips.push_back (c);
                ++added;
            }
        }
        std::stable_sort (track.clips.begin(), track.clips.end(), [] (const AudioClip& a, const AudioClip& b) { return a.position < b.position; });
    }
    return added;
}

} // namespace sl
