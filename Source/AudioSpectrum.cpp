#include "AudioSpectrum.h"
#include "AudioOverview.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <map>
#include <set>

namespace sl
{

namespace
{
    constexpr int fftSize = 2048;

    /** In-place radix-2 FFT (n a power of two), its turns looked up. */
    struct Fft
    {
        Fft()
        {
            for (int i = 0; i < fftSize / 2; ++i)
                turns[(size_t) i] = std::polar (1.0f, (float) (-2.0 * juce::MathConstants<double>::pi * i / fftSize));
        }

        void run (std::vector<std::complex<float>>& a) const
        {
            const int n = fftSize;
            for (int i = 1, j = 0; i < n; ++i)
            {
                int bit = n >> 1;
                for (; j & bit; bit >>= 1) j ^= bit;
                j ^= bit;
                if (i < j) std::swap (a[(size_t) i], a[(size_t) j]);
            }
            for (int len = 2; len <= n; len <<= 1)
            {
                const int half = len / 2, step = n / len;
                for (int i = 0; i < n; i += len)
                    for (int k = 0; k < half; ++k)
                    {
                        const auto u = a[(size_t) (i + k)], v = a[(size_t) (i + k + half)] * turns[(size_t) (k * step)];
                        a[(size_t) (i + k)] = u + v;
                        a[(size_t) (i + k + half)] = u - v;
                    }
            }
        }

        std::array<std::complex<float>, fftSize / 2> turns;
    };
}

int AudioSpectrum::bandOf (double hz)
{
    const double p = std::log (std::max (1.0, hz) / lowest) / std::log (highest / lowest);
    return juce::jlimit (0, bands - 1, (int) std::floor (p * bands));
}

juce::uint8 AudioSpectrum::loudestBetween (double from, double to, int band, bool looped) const
{
    if (looped)
    {
        juce::uint8 m = 0;
        loopedParts (from, to, lengthSeconds, [&] (double a, double b) { m = std::max (m, loudestBetween (a, b, band)); });
        return m;
    }
    if (columns <= 0 || band < 0 || band >= bands || to < from || secondsPerColumn <= 0.0) return 0;
    auto a = (long long) std::floor (from / secondsPerColumn), b = (long long) std::floor (to / secondsPerColumn);
    const bool coarsely = b - a >= 8 && coarseColumns > 0;
    if (coarsely) { a = (long long) std::floor ((double) a / 8.0); b = (long long) std::floor ((double) b / 8.0); }
    const auto& from8 = coarsely ? coarse : levels;
    const long long count = coarsely ? coarseColumns : columns;
    juce::uint8 m = 0;
    for (auto i = std::max (0LL, a); i <= b && i < count; ++i) m = std::max (m, from8[(size_t) i * bands + (size_t) band]);
    return m;
}

bool makeAudioSpectrum (const juce::File& file, AudioSpectrum& out, const std::function<bool()>& stop)
{
    out = {};
    if (! file.existsAsFile()) return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0) return false;

    const double sr = reader->sampleRate;
    const int hop = juce::jmax (1, (int) std::lround (sr * 0.02));
    out.secondsPerColumn = hop / sr;
    out.lengthSeconds = (double) reader->lengthInSamples / sr;
    out.columns = (int) ((reader->lengthInSamples + hop - 1) / hop);
    out.levels.assign ((size_t) out.columns * AudioSpectrum::bands, 0);

    static const Fft fft;
    std::vector<float> window ((size_t) fftSize);
    for (int i = 0; i < fftSize; ++i) window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / fftSize));
    // the bins each band covers: from one edge to the next; low bands narrower than a bin take the nearest one
    std::array<std::pair<int, int>, AudioSpectrum::bands> bins;
    for (int b = 0; b < AudioSpectrum::bands; ++b)
    {
        auto edge = [] (int k) { return AudioSpectrum::lowest * std::pow (AudioSpectrum::highest / AudioSpectrum::lowest, (double) k / AudioSpectrum::bands); };
        const int lo = (int) std::lround (edge (b) * fftSize / sr);
        const int hi = std::max (lo + 1, (int) std::lround (edge (b + 1) * fftSize / sr));
        bins[(size_t) b] = { lo, hi };
    }

    const int channels = juce::jlimit (1, 2, (int) reader->numChannels);
    juce::AudioBuffer<float> buf (channels, fftSize);
    std::vector<std::complex<float>> a ((size_t) fftSize);
    // a full-scale sine in a Hann window peaks at a quarter of the FFT's size
    const float full = (float) fftSize * 0.25f;
    // read in stretches of many columns: the reader isn't asked for every one
    constexpr int perRead = 256;
    juce::AudioBuffer<float> stretch (channels, perRead * hop + fftSize);
    for (int first = 0; first < out.columns; first += perRead)
    {
        if (stop && stop()) return false;
        // (each column's window is centred on it)
        const auto from = (juce::int64) first * hop - fftSize / 2 + hop / 2;
        stretch.clear();
        const auto readFrom = std::max<juce::int64> (0, from);
        const int skip = (int) (readFrom - from);
        const int n = (int) juce::jlimit<juce::int64> (0, stretch.getNumSamples() - skip, reader->lengthInSamples - readFrom);
        if (n > 0) reader->read (&stretch, skip, n, readFrom, true, channels > 1);
        const int count = std::min (perRead, out.columns - first);
        for (int c = 0; c < count; ++c)
        {
            const int at = c * hop;
            for (int i = 0; i < fftSize; ++i)
            {
                float x = stretch.getSample (0, at + i);
                if (channels > 1) x = 0.5f * (x + stretch.getSample (1, at + i));
                a[(size_t) i] = x * window[(size_t) i];
            }
            fft.run (a);
            for (int b = 0; b < AudioSpectrum::bands; ++b)
            {
                float m = 0.0f;
                for (int k = bins[(size_t) b].first; k < bins[(size_t) b].second && k <= fftSize / 2; ++k) m = std::max (m, std::norm (a[(size_t) k]));
                const double db = 10.0 * std::log10 ((double) m / ((double) full * full) + 1.0e-12);
                out.levels[(size_t) (first + c) * AudioSpectrum::bands + (size_t) b]
                    = (juce::uint8) juce::jlimit (0, 255, (int) std::lround (255.0 * (1.0 - db / AudioSpectrum::floorDb)));
            }
        }
    }

    out.coarseColumns = (out.columns + 7) / 8;
    out.coarse.assign ((size_t) out.coarseColumns * AudioSpectrum::bands, 0);
    for (int c = 0; c < out.columns; ++c)
        for (int b = 0; b < AudioSpectrum::bands; ++b)
        {
            auto& m = out.coarse[(size_t) (c / 8) * AudioSpectrum::bands + (size_t) b];
            m = std::max (m, out.at (c, b));
        }
    return true;
}

//==============================================================================
struct AudioSpectra::Impl
{
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Hedron spectrograms").withNumberOfThreads (1).withDesiredThreadPriority (juce::Thread::Priority::low) };
    juce::CriticalSection lock;
    std::map<juce::String, std::shared_ptr<const AudioSpectrum>> done;
    std::set<juce::String> pending, failed;
};

AudioSpectra::AudioSpectra() : impl (std::make_unique<Impl>()) {}
AudioSpectra::~AudioSpectra() { impl->pool.removeAllJobs (true, 4000); }

AudioSpectra& AudioSpectra::instance()
{
    static AudioSpectra spectra;
    return spectra;
}

bool AudioSpectra::busy() const
{
    const juce::ScopedLock sl (impl->lock);
    return ! impl->pending.empty();
}

std::shared_ptr<const AudioSpectrum> AudioSpectra::get (const juce::File& file)
{
    const auto key = file.getFullPathName() + "|" + juce::String (file.getLastModificationTime().toMilliseconds()) + "|" + juce::String (file.getSize());
    {
        const juce::ScopedLock sl (impl->lock);
        if (auto it = impl->done.find (key); it != impl->done.end()) return it->second;
        if (impl->pending.count (key) > 0 || impl->failed.count (key) > 0) return nullptr;
        impl->pending.insert (key);
    }
    auto* i = impl.get();
    impl->pool.addJob ([this, i, file, key]
    {
        auto s = std::make_shared<AudioSpectrum>();
        auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob();
        const bool ok = makeAudioSpectrum (file, *s, [job] { return job != nullptr && job->shouldExit(); });
        {
            const juce::ScopedLock sl (i->lock);
            i->pending.erase (key);
            if (ok) i->done[key] = s;
            else i->failed.insert (key);
        }
        if (ok) sendChangeMessage();   // (async: the listeners hear it on the message thread)
    });
    return nullptr;
}

} // namespace sl
