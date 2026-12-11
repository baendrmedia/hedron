#include "AudioOverview.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace sl
{

namespace
{
    juce::AudioFormatManager& formats()
    {
        // (message thread and the one background job: each gets its own manager)
        thread_local juce::AudioFormatManager m;
        thread_local bool ready = false;
        if (! ready) { m.registerBasicFormats(); ready = true; }
        return m;
    }

    std::unique_ptr<juce::AudioFormatReader> readerFor (const juce::File& f)
    {
        if (! f.existsAsFile()) return {};
        return std::unique_ptr<juce::AudioFormatReader> (formats().createReaderFor (f));
    }
}

void readLooped (juce::AudioFormatReader& reader, juce::AudioBuffer<float>& buf, int num, juce::int64 start, bool looped)
{
    buf.clear (0, 0, num);
    for (int ch = 1; ch < buf.getNumChannels(); ++ch) buf.clear (ch, 0, num);
    const auto length = reader.lengthInSamples;
    if (length <= 0) return;
    if (! looped)
    {
        // (JUCE fills what's outside the file with silence)
        reader.read (&buf, 0, num, start, true, buf.getNumChannels() > 1);
        return;
    }
    for (int done = 0; done < num;)
    {
        const auto at = (((start + done) % length) + length) % length;
        const int n = (int) std::min<juce::int64> (num - done, length - at);
        reader.read (&buf, done, n, at, true, buf.getNumChannels() > 1);
        done += n;
    }
}

float AudioOverview::peakBetween (double fromSeconds, double toSeconds, bool looped) const
{
    if (looped)
    {
        float m = 0.0f;
        loopedParts (fromSeconds, toSeconds, lengthSeconds, [&] (double a, double b) { m = std::max (m, peakBetween (a, b)); });
        return m;
    }
    if (sampleRate <= 0.0 || peaks.empty() || toSeconds < fromSeconds) return 0.0f;
    const double perBlock = blockSize / sampleRate;
    const auto a = (long long) std::floor (fromSeconds / perBlock), b = (long long) std::floor (toSeconds / perBlock);
    float m = 0.0f;
    for (auto i = std::max (0LL, a); i <= b && i < (long long) peaks.size(); ++i) m = std::max (m, peaks[(size_t) i]);
    return m;
}

bool makeAudioOverview (const juce::File& file, AudioOverview& out, const std::function<bool()>& stop)
{
    out = {};
    auto reader = readerFor (file);
    if (reader == nullptr || reader->sampleRate <= 0.0) return false;
    out.sampleRate = reader->sampleRate;
    out.lengthSeconds = (double) reader->lengthInSamples / reader->sampleRate;
    out.blockSize = juce::jmax (1, (int) std::lround (reader->sampleRate * 0.01));
    const int channels = juce::jlimit (1, 2, (int) reader->numChannels);
    const int chunk = out.blockSize * 256;
    juce::AudioBuffer<float> buf (channels, chunk);
    out.peaks.reserve ((size_t) (reader->lengthInSamples / out.blockSize + 1));
    for (juce::int64 at = 0; at < reader->lengthInSamples; at += chunk)
    {
        if (stop && stop()) return false;
        const int n = (int) std::min<juce::int64> (chunk, reader->lengthInSamples - at);
        buf.clear();
        reader->read (&buf, 0, n, at, true, channels > 1);
        for (int b = 0; b < n; b += out.blockSize)
        {
            const int len = std::min (out.blockSize, n - b);
            float m = 0.0f;
            int firstHere = -1;
            for (int c = 0; c < channels; ++c)
            {
                const auto r = juce::FloatVectorOperations::findMinAndMax (buf.getReadPointer (c, b), len);
                const float cm = std::max (std::abs (r.getStart()), std::abs (r.getEnd()));
                m = std::max (m, cm);
                if (out.firstSound < 0.0 && cm > kFirstSoundLevel)
                {
                    const float* x = buf.getReadPointer (c, b);
                    for (int i = 0; i < len; ++i)
                        if (std::abs (x[i]) > kFirstSoundLevel) { if (firstHere < 0 || i < firstHere) firstHere = i; break; }
                }
            }
            if (firstHere >= 0) out.firstSound = (double) (at + b + firstHere) / out.sampleRate;
            out.peaks.push_back (std::min (1.0f, m));
        }
    }
    return true;
}

double firstSoundAt (const juce::File& file, double fromSeconds, double lookSeconds)
{
    auto reader = readerFor (file);
    if (reader == nullptr || reader->sampleRate <= 0.0) return -1.0;
    const int channels = juce::jlimit (1, 2, (int) reader->numChannels);
    const int chunk = 65536;
    juce::AudioBuffer<float> buf (channels, chunk);
    const auto from = (juce::int64) std::llround (std::max (0.0, fromSeconds) * reader->sampleRate);
    const auto until = std::min (reader->lengthInSamples, from + (juce::int64) (lookSeconds * reader->sampleRate));
    for (juce::int64 at = from; at < until; at += chunk)
    {
        const int n = (int) std::min<juce::int64> (chunk, until - at);
        buf.clear();
        reader->read (&buf, 0, n, at, true, channels > 1);
        juce::int64 first = -1;
        for (int c = 0; c < channels; ++c)
        {
            const float* x = buf.getReadPointer (c);
            for (int i = 0; i < n; ++i)
                if (std::abs (x[i]) > kFirstSoundLevel) { if (first < 0 || at + i < first) first = at + i; break; }
        }
        if (first >= 0) return (double) first / reader->sampleRate;
    }
    return -1.0;
}

double leadingSilence (const juce::File& file, double fromSeconds)
{
    const double first = firstSoundAt (file, fromSeconds);
    if (first < 0.0) return 0.0;
    return std::max (0.0, first - kFirstSoundRoom - std::max (0.0, fromSeconds));
}

//==============================================================================
struct AudioOverviews::Impl
{
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Hedron overviews").withNumberOfThreads (1).withDesiredThreadPriority (juce::Thread::Priority::low) };
    juce::CriticalSection lock;
    std::map<juce::String, std::shared_ptr<const AudioOverview>> done;
    std::set<juce::String> pending, failed;

    static juce::String keyOf (const juce::File& f)
    {
        return f.getFullPathName() + "|" + juce::String (f.getLastModificationTime().toMilliseconds()) + "|" + juce::String (f.getSize());
    }
};

AudioOverviews::AudioOverviews() : impl (std::make_unique<Impl>()) {}

AudioOverviews::~AudioOverviews()
{
    impl->pool.removeAllJobs (true, 4000);
}

AudioOverviews& AudioOverviews::instance()
{
    static AudioOverviews overviews;
    return overviews;
}

std::shared_ptr<const AudioOverview> AudioOverviews::get (const juce::File& file)
{
    const auto key = Impl::keyOf (file);
    {
        const juce::ScopedLock sl (impl->lock);
        if (auto it = impl->done.find (key); it != impl->done.end()) return it->second;
        if (impl->pending.count (key) > 0 || impl->failed.count (key) > 0) return nullptr;
        impl->pending.insert (key);
    }
    auto* i = impl.get();
    impl->pool.addJob ([this, i, file, key]
    {
        auto o = std::make_shared<AudioOverview>();
        auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
        const bool ok = makeAudioOverview (file, *o, [job] { return job != nullptr && job->shouldExit(); });
        {
            const juce::ScopedLock sl (i->lock);
            i->pending.erase (key);
            if (ok) i->done[key] = o;
            else i->failed.insert (key);
        }
        if (ok) sendChangeMessage();   // (async: the listeners hear it on the message thread)
    });
    return nullptr;
}

} // namespace sl
