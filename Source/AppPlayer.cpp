#include "AppPlayer.h"
#include "AppLogic.h"

#include <bitset>
#include <cmath>
#include <condition_variable>
#include <limits>
#include <map>
#include <mutex>
#include <thread>

/*  How the player works

    Everything that sounds is a pure function of the timeline position, so a jump, a loop wrap or a new set never
    leaves state behind:

    - setSet / setLayout / prepare build a `Prepared` (the set compiled for the device: clips in samples, MIDI events
      sorted, click onsets, cue times, routes) on the calling thread and hand it to the audio thread through one
      atomic pointer. The audio thread takes it at the start of a block, crossfades from the old one for 3 ms and
      gives the old one back through a small queue; the loader thread deletes it.
    - Audio clips: a `Stream` per clip holds the clip's audio already converted to the device's rate (and the clip's
      playback rate), in chunks of kChunk frames, counted from the clip's start. The loader thread fills the chunks
      around the play head and at every song start (pins), and drops the rest. The audio thread only reads chunk
      pointers (atomics) and mixes. A chunk that isn't there yet is silence, and the clip fades in when it arrives.
    - A clip played faster or slower at its own pitch (AudioClip::keepPitch) is put together from overlapping pieces of
      the sound at its natural speed (Stretcher), each where the sound there goes on from the piece before; in silence
      the next piece is exactly in time, so a click, a beep or a counted number starts on its beat, untouched.
    - Streams are shared between one Prepared and the next when the clip's file, offset, rate and length are the
      same, so changing a volume or the layout while playing doesn't re-read anything.
    - A chunk is dropped by taking its pointer out of the slot and freeing it once the audio thread has left the
      block it might have read it in (the epoch counter: odd while inside process()).
*/

namespace sl
{

namespace
{

constexpr int kChunk = 8192;                 // frames per chunk of a stream
constexpr int kTaps = 32, kPhases = 512;     // the resampler's windowed sinc
constexpr int kHalf = kTaps / 2;
constexpr int kMaxOuts = 64;
constexpr int kMaxPads = 64;
constexpr int kMaxChaseCCs = 512;            // controllers resent after a jump, per MIDI track
constexpr int kMaxMidi = 32;                 // MIDI tracks whose sounding notes are followed
constexpr double kPreloadSeconds = 10.0;     // kept in memory at every song start
constexpr double kMinPreloadSeconds = 2.0;
constexpr juce::int64 kPinBudgetBytes = 512LL * 1024 * 1024;
constexpr double kReadAhead = 5.0, kReadBehind = 0.25;
constexpr double kGateLookahead = 0.5;       // after a jump the clips wait until this much is there ...
constexpr double kGateTimeout = 1.5;         // ... but not longer than this
constexpr double kDeclick = 0.003, kUnderrunFade = 0.010, kChaseNote = 0.010;

using int64 = juce::int64;

//==============================================================================
struct Sample   // a whole file in memory at the device's rate (cues, pads)
{
    int channels = 1;
    int64 length = 0;
    int64 attack = 0;   // frames until it gets loud (a spoken number: its vowel), so a count can land on the beat
    std::vector<float> data[2];
    const float* ch (int c) const { return data[c < channels ? c : 0].data(); }
};

/** Where a sound gets loud: the first frame where its level (5 ms smoothed) reaches half its loudest, at most
    a quarter of a second in. What a listener hears as "on the beat" in a spoken word is its vowel, not its start. */
int64 attackOf (const Sample& s, double sr)
{
    const int64 n = s.length, win = juce::jmax ((int64) 1, (int64) (0.005 * sr));
    if (n <= 0) return 0;
    std::vector<float> env ((size_t) n, 0.0f);
    double acc = 0.0;
    for (int64 i = 0; i < n; ++i)
    {
        float v = 0.0f;
        for (int c = 0; c < s.channels; ++c) v = juce::jmax (v, std::abs (s.ch (c)[i]));
        acc += v;
        if (i >= win) { float w = 0.0f; for (int c = 0; c < s.channels; ++c) w = juce::jmax (w, std::abs (s.ch (c)[i - win])); acc -= w; }
        env[(size_t) i] = (float) (acc / (double) win);
    }
    const float peak = *std::max_element (env.begin(), env.end());
    if (peak <= 0.0f) return 0;
    for (int64 i = 0; i < n; ++i)
        if (env[(size_t) i] >= peak * 0.5f) return juce::jlimit ((int64) 0, (int64) (0.25 * sr), i - win / 2);
    return 0;
}

struct Chunk
{
    int channels = 0;                        // 0 = silence (past the file's end)
    juce::HeapBlock<float> data;
    float* ch (int c) { return data.get() + (size_t) c * kChunk; }
};

Chunk silentChunk;

//==============================================================================
// (JUCE's mp3 reader already leaves out the encoder's delay: an mp3 plays in line with the wav it was made from,
// checked with lame and ffmpeg files, see the HEDRON_PLAYER_MP3_PAIR test.)
struct FileSource   // one open file; used by the loader only
{
    juce::File file;
    std::unique_ptr<juce::AudioFormatReader> reader;
    bool tried = false;
    int64 length = 0;
    double rate = 0.0;
    int channels = 0;

    bool open (juce::AudioFormatManager& fm)
    {
        if (tried) return reader != nullptr;
        tried = true;
        if (! file.existsAsFile()) return false;
        reader.reset (fm.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0) { reader.reset(); return false; }
        rate = reader->sampleRate;
        channels = juce::jmin (2, (int) reader->numChannels);
        length = juce::jmax ((int64) 0, (int64) reader->lengthInSamples);
        return true;
    }

    /** Frames start .. start+num of the file into dest (channels), silence outside the file. */
    void read (float* const* dest, int64 start, int num)
    {
        for (int c = 0; c < channels; ++c) juce::FloatVectorOperations::clear (dest[c], num);
        const int64 a = juce::jmax (start, (int64) 0), b = juce::jmin (start + num, length);
        if (b <= a || reader == nullptr) return;
        float* p[2] = { dest[0] + (a - start), channels > 1 ? dest[1] + (a - start) : nullptr };
        reader->read (p, channels, a, (int) (b - a));
    }

    /** The same for a looped file: frame indices wrap around its length. */
    void readLooped (float* const* dest, int64 start, int num, bool loop)
    {
        if (! loop || length <= 0) { read (dest, start, num); return; }
        int done = 0;
        while (done < num)
        {
            const int64 m = (((start + done) % length) + length) % length;
            const int take = (int) juce::jmin ((int64) (num - done), length - m);
            float* p[2] = { dest[0] + done, channels > 1 ? dest[1] + done : nullptr };
            read (p, m, take);
            done += take;
        }
    }
};

//==============================================================================
double besselI0 (double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k)
    {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < 1.0e-12 * sum) break;
    }
    return sum;
}

/** A windowed sinc (Kaiser, 32 taps, 512 phases with linear interpolation between them): ratio = source frames per
    output frame; above 1 the cutoff goes down with it. */
struct Kernel
{
    std::vector<float> k;

    void build (double ratio)
    {
        const double fc = 0.94 * juce::jmin (1.0, 1.0 / juce::jmax (1.0e-6, ratio));
        const double beta = 8.0, i0b = besselI0 (beta);
        k.assign ((size_t) (kPhases + 1) * kTaps, 0.0f);
        for (int p = 0; p <= kPhases; ++p)
        {
            const double frac = (double) p / kPhases;
            double h[kTaps], sum = 0.0;
            for (int t = 0; t < kTaps; ++t)
            {
                const double x = (double) (t - (kHalf - 1)) - frac;
                const double u = x / kHalf;
                const double w = std::abs (u) < 1.0 ? besselI0 (beta * std::sqrt (1.0 - u * u)) / i0b : 0.0;
                const double a = juce::MathConstants<double>::pi * fc * x;
                h[t] = (std::abs (a) < 1.0e-9 ? 1.0 : std::sin (a) / a) * fc * w;
                sum += h[t];
            }
            for (int t = 0; t < kTaps; ++t) k[(size_t) p * kTaps + (size_t) t] = (float) (h[t] / sum);
        }
    }

    /** Output frames o0 .. o0+n: output frame o reads the source at srcOff + o * ratio. in0/in1 start at source
        frame `first` and must cover floor(pos) - 15 .. floor(pos) + 16 for every output frame. */
    void run (const float* in0, const float* in1, int64 first, double srcOff, double ratio, int64 o0, int n,
              float* out0, float* out1) const
    {
        for (int i = 0; i < n; ++i)
        {
            const double p = srcOff + (double) (o0 + i) * ratio;
            const double fl = std::floor (p);
            const double ph = (p - fl) * kPhases;
            const int pi = juce::jlimit (0, kPhases - 1, (int) ph);
            const float pf = (float) (ph - pi);
            const float* k0 = k.data() + (size_t) pi * kTaps;
            const float* k1 = k0 + kTaps;
            const int64 at = (int64) fl - (kHalf - 1) - first;
            float c[kTaps];
            for (int t = 0; t < kTaps; ++t) c[t] = k0[t] + pf * (k1[t] - k0[t]);
            const float* a = in0 + at;
            float s = 0.0f;
            for (int t = 0; t < kTaps; ++t) s += c[t] * a[t];
            out0[i] = s;
            if (in1 != nullptr)
            {
                const float* b = in1 + at;
                float s2 = 0.0f;
                for (int t = 0; t < kTaps; ++t) s2 += c[t] * b[t];
                out1[i] = s2;
            }
        }
    }
};

//==============================================================================
/** Where the pieces of a clip that keeps its pitch come from. Piece j is centred on output frame j * hop and fades in
    and out over a hop either side; it plays the sound round frame `at` (of the clip's sound at its natural speed, at the
    device's rate, 0 = the clip's start). Every 4 s there's a piece (the quietest) that is exactly in time whatever came
    before it, so any chunk can be made without all the ones before, and comes out the same. */
struct Stretcher
{
    static constexpr int kBlock = 333;                  // pieces: about 4 s
    int hop = 0, search = 0;
    std::vector<std::pair<int64, int64>> done;          // piece, at: the last ones worked out, in order
    std::map<int64, int64> anchors;                     // block -> its piece that is exactly in time
    // a window of the sound
    std::vector<float> data[2], mid;
    int64 first = 0;
    int count = 0;
};

//==============================================================================
/** A clip's audio at the device's rate, in chunks counted from the clip's start. */
struct Stream
{
    std::shared_ptr<FileSource> src;
    double offset = 0.0, rate = 1.0, sr = 48000.0;
    bool loop = false, keepPitch = true;
    int64 lenSamples = 0;
    int numChunks = 0;

    std::unique_ptr<std::atomic<Chunk*>[]> slots;      // read by the audio thread
    std::atomic<int> state { 0 };                      // 0 not opened yet, 1 ok, 2 no file

    // the loader's
    std::vector<int> loaded;
    std::vector<std::pair<int, int>> want;
    double ratio = 1.0, srcOff = 0.0;
    bool direct = true;
    Kernel kernel;
    /** > 0: faster or slower by this at its own pitch (the rest of the stream then is the sound at its natural speed). */
    double speed = 0.0;
    Stretcher stretcher;

    explicit Stream (int64 len) : lenSamples (len), numChunks ((int) ((len + kChunk - 1) / kChunk))
    {
        slots.reset (new std::atomic<Chunk*>[(size_t) juce::jmax (1, numChunks)]);
        for (int i = 0; i < numChunks; ++i) slots[(size_t) i].store (nullptr);
    }

    ~Stream()
    {
        for (int i = 0; i < numChunks; ++i)
            if (auto* c = slots[(size_t) i].load(); c != nullptr && c != &silentChunk) delete c;
    }

    bool open (juce::AudioFormatManager& fm)
    {
        if (state.load() != 0) return state.load() == 1;
        if (! src->open (fm)) { state.store (2); return false; }
        // (a hair off, a song lined up to the millisecond: 5 cents at most, nobody hears it, and the plain way is cleaner)
        if (keepPitch && std::abs (rate - 1.0) > 0.003 && rate > 0.4 && rate < 2.6) speed = rate;
        ratio = (speed > 0.0 ? 1.0 : rate) * src->rate / sr;
        srcOff = offset * src->rate;
        direct = std::abs (ratio - 1.0) < 1.0e-9 && std::abs (srcOff - std::round (srcOff)) < 1.0e-6;
        if (! direct) kernel.build (ratio);
        state.store (1);
        return true;
    }
};

struct ChunkPool
{
    std::vector<Chunk*> free[2];
    ~ChunkPool() { for (auto& f : free) for (auto* c : f) delete c; }

    Chunk* get (int channels)
    {
        auto& f = free[channels - 1];
        if (! f.empty()) { auto* c = f.back(); f.pop_back(); return c; }
        auto* c = new Chunk();
        c->channels = channels;
        c->data.malloc ((size_t) channels * kChunk);
        return c;
    }

    void put (Chunk* c)
    {
        if (c == nullptr || c == &silentChunk) return;
        auto& f = free[c->channels - 1];
        if (f.size() < 64) f.push_back (c); else delete c;
    }
};

/** Frames from .. from+num of a stream's sound at its natural speed, into the stretcher's window (more of it, so the next
    ones are there too). */
void fillWindow (Stream& s, int64 from, int num, std::vector<float>& tmp)
{
    auto& w = s.stretcher;
    if (from >= w.first && from + num <= w.first + w.count) return;
    auto& f = *s.src;
    const int ch = f.channels, n = juce::jmax (num + 2 * kChunk, 4 * kChunk);
    w.first = from - kChunk / 2;
    w.count = n;
    for (int c = 0; c < ch; ++c) w.data[c].resize ((size_t) n);
    float* d[2] = { w.data[0].data(), ch > 1 ? w.data[1].data() : nullptr };
    if (s.direct) f.readLooped (d, (int64) std::llround (s.srcOff) + w.first, n, s.loop);
    else
    {
        const int64 a = (int64) std::floor (s.srcOff + (double) w.first * s.ratio) - (kHalf - 1);
        const int64 b = (int64) std::floor (s.srcOff + (double) (w.first + n - 1) * s.ratio) + kHalf;
        const int cnt = (int) (b - a + 1);
        if (tmp.size() < (size_t) cnt * 2) tmp.resize ((size_t) cnt * 2);
        float* in[2] = { tmp.data(), ch > 1 ? tmp.data() + cnt : nullptr };
        f.readLooped (in, a, cnt, s.loop);
        s.kernel.run (in[0], in[1], a, s.srcOff, s.ratio, w.first, n, d[0], d[1]);
    }
    w.mid.resize ((size_t) n);
    for (int i = 0; i < n; ++i) w.mid[(size_t) i] = ch > 1 ? 0.5f * (w.data[0][(size_t) i] + w.data[1][(size_t) i]) : w.data[0][(size_t) i];
}

/** How loud the sound is round a frame (four hops either side), 0..1. */
float loudness (Stream& s, int64 at, std::vector<float>& tmp)
{
    auto& w = s.stretcher;
    const int wide = 4 * w.hop;
    fillWindow (s, at - wide, 2 * wide, tmp);
    const float* p = w.mid.data() + (at - wide - w.first);
    float sum = 0.0f;
    for (int i = 0; i < 2 * wide; i += 2) sum += std::abs (p[i]);
    return sum / (float) wide;
}

/** The first frame in from .. to that isn't silence, -1: all of it is. */
int64 firstSound (Stream& s, int64 from, int64 to, std::vector<float>& tmp)
{
    constexpr float kQuiet = 0.003f;                        // -50 dB
    auto& w = s.stretcher;
    while (from < to)
    {
        const int n = (int) juce::jmin ((int64) kChunk, to - from);
        fillWindow (s, from, n, tmp);
        const float* p = w.mid.data() + (from - w.first);
        for (int i = 0; i < n; ++i) if (std::abs (p[i]) > kQuiet) return from + i;
        from += n;
    }
    return -1;
}

/** The frame where piece `at` would best be taken from within `search` of `ideal`: where the sound looks most like what
    comes after the piece before (round `goesOn`). */
int64 bestPlace (Stream& s, int64 ideal, int64 goesOn, std::vector<float>& tmp)
{
    auto& w = s.stretcher;
    const int H = w.hop, S = w.search;
    const int64 lo = juce::jmin (ideal - S, goesOn) - H, hi = juce::jmax (ideal + S, goesOn) + H;
    fillWindow (s, lo, (int) (hi - lo), tmp);
    const float* base = w.mid.data() - w.first;
    auto alike = [&] (int64 at, int step)
    {
        const float* a = base + goesOn;
        const float* b = base + at;
        double ab = 0.0, bb = 1.0e-9;
        for (int i = -H; i < H; i += step) { ab += (double) a[i] * b[i]; bb += (double) b[i] * b[i]; }
        return ab / std::sqrt (bb);
    };
    int64 best = ideal;
    double most = -1.0e30;
    for (int64 at = ideal - S; at <= ideal + S; at += 4) if (const double v = alike (at, 4); v > most) { most = v; best = at; }
    const int64 near0 = best;
    most = -1.0e30;
    for (int64 at = juce::jmax (ideal - S, near0 - 4); at <= juce::jmin (ideal + S, near0 + 4); ++at) if (const double v = alike (at, 1); v > most) { most = v; best = at; }
    return best;
}

/** The pieces from .. to, worked out (see Stretcher). */
void workOutPieces (Stream& s, int64 from, int64 to, std::vector<float>& tmp)
{
    auto& w = s.stretcher;
    if (w.hop == 0)
    {
        w.hop = juce::jmax (64, juce::roundToInt (s.sr * 0.012));
        w.search = w.hop * 3 / 2;
    }
    auto ideal = [&] (int64 j) { return (int64) std::llround ((double) (j * w.hop) * s.speed); };
    auto anchorOf = [&] (int64 block) -> int64
    {
        if (block <= 0) return 0;
        if (auto it = w.anchors.find (block); it != w.anchors.end()) return it->second;
        int64 best = block * Stretcher::kBlock;
        float least = 1.0e9f;
        for (int64 j = best; j < (block + 1) * Stretcher::kBlock; ++j)
        {
            const float v = loudness (s, ideal (j), tmp);
            if (v < least) { least = v; best = j; }
            if (v < 0.0002f) break;                         // (silence: no need to look for more of it)
        }
        w.anchors[block] = best;
        return best;
    };
    auto blockOf = [] (int64 j) { return juce::jmax ((int64) 0, j / Stretcher::kBlock); };
    const int H = w.hop;

    from = juce::jmax ((int64) 0, from);
    if (w.done.empty() || from < w.done.front().first || from > w.done.back().first + 1)
    {
        // from somewhere else: from the last piece before it that is exactly in time
        int64 a = anchorOf (blockOf (from));
        if (a > from) a = anchorOf (blockOf (from) - 1);
        w.done.clear();
        w.done.push_back ({ a, ideal (a) });
    }
    while (w.done.back().first < to)
    {
        const int64 j = w.done.back().first + 1, at = ideal (j), goesOn = w.done.back().second + w.hop;
        int64 q = goesOn;                                    // as long as it's nearly in time it just goes on
        if (j == anchorOf (blockOf (j))) q = at;
        else if (firstSound (s, goesOn - H, goesOn, tmp) < 0)
        {
            // silence just now: whatever starts next (a click, a beep, a word) starts exactly when it should
            const int64 sound = firstSound (s, goesOn, juce::jmax (at, goesOn) + (int64) (H * (1.0 + juce::jmax (1.0, s.speed))), tmp);
            const int64 when = (int64) std::llround ((double) sound / s.speed);   // the output frame it belongs on
            if (sound >= 0 && when < (j + 1) * H) q = j * H + sound - juce::jmax (j * H, when);
            else if (firstSound (s, juce::jmin (at, goesOn) - H, juce::jmax (at, goesOn) + H, tmp) < 0) q = at;
            else if (sound >= 0) q = juce::jmin (goesOn, sound - H);               // not yet: it waits in the silence before it
        }
        else if (std::abs (goesOn - at) > w.search) q = bestPlace (s, at, goesOn, tmp);
        w.done.push_back ({ j, q });
    }
    if (w.done.size() > 600) w.done.erase (w.done.begin(), w.done.end() - 200);
}

/** Chunk k of a stream that keeps its pitch. */
Chunk* makeStretchedChunk (Stream& s, int k, ChunkPool& pool, std::vector<float>& tmp)
{
    auto& w = s.stretcher;
    auto& f = *s.src;
    const int ch = f.channels;
    const int64 o0 = (int64) k * kChunk;
    const int n = (int) juce::jmin ((int64) kChunk, s.lenSamples - o0);
    if (w.hop == 0) workOutPieces (s, 0, 0, tmp);
    const int H = w.hop;
    const int64 j0 = o0 / H, j1 = (o0 + n - 1) / H + 1;
    if (! s.loop)
    {
        // past the file's end (or before its start): silence
        const double a = s.srcOff + ((double) o0 * s.speed - 4.0 * H) * s.ratio, b = s.srcOff + ((double) (o0 + n) * s.speed + 4.0 * H) * s.ratio;
        if (a >= (double) f.length || b < 0.0) return &silentChunk;
    }
    workOutPieces (s, j0, j1, tmp);
    auto* c = pool.get (ch);
    for (int i = 0; i < ch; ++i) juce::FloatVectorOperations::clear (c->ch (i), kChunk);
    for (const auto& [j, at] : w.done)
    {
        if (j < j0 || j > j1) continue;
        fillWindow (s, at - H, 2 * H, tmp);
        for (int i = -H; i < H; ++i)
        {
            const int64 o = j * H + i - o0;
            if (o < 0 || o >= n) continue;
            const float g = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) H);
            for (int x = 0; x < ch; ++x) c->ch (x)[o] += g * w.data[x][(size_t) (at + i - w.first)];
        }
    }
    return c;
}

/** Makes chunk k of a stream (the loader, or process() itself when rendering offline). */
Chunk* makeChunk (Stream& s, int k, ChunkPool& pool, std::vector<float>& tmp)
{
    auto& f = *s.src;
    if (s.speed > 0.0) return makeStretchedChunk (s, k, pool, tmp);
    const int64 o0 = (int64) k * kChunk;
    const int n = (int) juce::jmin ((int64) kChunk, s.lenSamples - o0);
    const int ch = f.channels;

    if (s.direct)
    {
        const int64 s0 = (int64) std::llround (s.srcOff) + o0;
        if (! s.loop && (s0 >= f.length || s0 + n <= 0)) return &silentChunk;
        auto* c = pool.get (ch);
        float* d[2] = { c->ch (0), ch > 1 ? c->ch (1) : nullptr };
        f.readLooped (d, s0, n, s.loop);
        for (int i = 0; i < ch; ++i) juce::FloatVectorOperations::clear (d[i] + n, kChunk - n);
        return c;
    }

    const int64 first = (int64) std::floor (s.srcOff + (double) o0 * s.ratio) - (kHalf - 1);
    const int64 last = (int64) std::floor (s.srcOff + (double) (o0 + n - 1) * s.ratio) + kHalf;
    if (! s.loop && (first >= f.length || last < 0)) return &silentChunk;
    const int cnt = (int) (last - first + 1);
    if (tmp.size() < (size_t) cnt * 2) tmp.resize ((size_t) cnt * 2);
    float* in[2] = { tmp.data(), ch > 1 ? tmp.data() + cnt : nullptr };
    f.readLooped (in, first, cnt, s.loop);
    auto* c = pool.get (ch);
    s.kernel.run (in[0], in[1], first, s.srcOff, s.ratio, o0, n, c->ch (0), ch > 1 ? c->ch (1) : nullptr);
    for (int i = 0; i < ch; ++i) juce::FloatVectorOperations::clear (c->ch (i) + n, kChunk - n);
    return c;
}

/** A whole (short) file at the device's rate. */
std::shared_ptr<Sample> loadSample (juce::AudioFormatManager& fm, const juce::File& file, double sr)
{
    FileSource f;
    f.file = file;
    if (! f.open (fm) || f.length <= 0) return {};
    const int64 len = juce::jmin (f.length, (int64) (f.rate * 1800.0));   // half an hour at most
    auto out = std::make_shared<Sample>();
    out->channels = f.channels;
    const double ratio = f.rate / sr;
    if (std::abs (ratio - 1.0) < 1.0e-9)
    {
        out->length = len;
        for (int c = 0; c < f.channels; ++c) out->data[c].resize ((size_t) len);
        float* d[2] = { out->data[0].data(), f.channels > 1 ? out->data[1].data() : nullptr };
        f.read (d, 0, (int) len);
        out->attack = attackOf (*out, sr);
        return out;
    }
    std::vector<float> in[2];
    for (int c = 0; c < f.channels; ++c) in[c].resize ((size_t) len + 2 * kTaps + 2);
    float* d[2] = { in[0].data(), f.channels > 1 ? in[1].data() : nullptr };
    f.read (d, -(int64) kTaps, (int) len + 2 * kTaps + 2);
    Kernel k;
    k.build (ratio);
    out->length = (int64) std::floor ((double) len / ratio);
    for (int c = 0; c < f.channels; ++c) out->data[c].resize ((size_t) out->length);
    k.run (d[0], d[1], -(int64) kTaps, 0.0, ratio, 0, (int) out->length,
           out->data[0].data(), f.channels > 1 ? out->data[1].data() : nullptr);
    out->attack = attackOf (*out, sr);
    return out;
}

//==============================================================================
/** The count-ins' beep: the one the band's REAPER sets use (REAPER's click source: a 1760 Hz sine, 40 ms, at half
    level), every beat the same, so it cuts through the click. A 2 ms fade in so it lands on the beat. */
std::vector<float> makeBeep (double sr)
{
    const int n = juce::jmax (8, (int) (0.040 * sr)), attack = juce::jmax (1, (int) (0.002 * sr)), release = juce::jmax (1, (int) (0.015 * sr));
    const double pi = juce::MathConstants<double>::pi;
    std::vector<float> out ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        double env = 1.0;
        if (i < attack) env = 0.5 - 0.5 * std::cos (pi * (i + 1) / attack);
        else if (i >= n - release) env = 0.5 - 0.5 * std::cos (pi * (n - 1 - i) / release);
        out[(size_t) i] = (float) (0.6 * env * std::sin (2.0 * pi * 1760.0 * (i + 0.25) / sr));
    }
    return out;
}

//==============================================================================
/** The metronome's sounds. kind: 0 the bar's first beat (accent), 1 a beat, 2 a subdivision. */
std::vector<float> makeClick (int sound, int kind, double sr)
{
    const bool acc = kind == 0;
    const double amp = kind == 0 ? 1.0 : kind == 1 ? 0.85 : 0.4;
    const double twoPi = juce::MathConstants<double>::twoPi;
    double dur = 0.012;
    if (sound == 1) dur = 0.06;
    if (sound == 2) dur = 0.08;
    if (sound == 3) dur = 0.15;
    const int n = juce::jmax (8, (int) (dur * sr));
    const int tail = juce::jmax (1, (int) (0.002 * sr));
    std::vector<float> out ((size_t) n);
    double lp = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        double v = 0.0;
        switch (sound)
        {
            case 1:   // beep
            {
                const double f = acc ? 1760.0 : 880.0;
                v = std::cos (twoPi * f * t) * juce::jmin (1.0, (i + 1) / 8.0) * 0.8;
                break;
            }
            case 2:   // woodblock
            {
                const double f = acc ? 1150.0 : 820.0;
                v = (std::cos (twoPi * f * t) + 0.4 * std::cos (twoPi * f * 2.41 * t)) * std::exp (-t / 0.016) * 0.7;
                break;
            }
            case 3:   // cowbell
            {
                const double m = acc ? 1.26 : 1.0;
                const double a = std::fmod (540.0 * m * t, 1.0) < 0.5 ? 1.0 : -1.0;
                const double b = std::fmod (800.0 * m * t, 1.0) < 0.5 ? 1.0 : -1.0;
                lp += 0.45 * ((a + b) * 0.5 - lp);
                v = lp * std::exp (-t / 0.045) * 0.8;
                break;
            }
            default:  // click
            {
                const double f = acc ? 2600.0 : 1700.0;
                v = std::cos (twoPi * f * t) * std::exp (-t / 0.002);
                break;
            }
        }
        if (i >= n - tail) v *= (double) (n - 1 - i) / tail;
        out[(size_t) i] = (float) (v * amp);
    }
    return out;
}

//==============================================================================
struct Route { int ch = 0; bool mono = false; float gain = 1.0f; };

std::vector<Route> routesFor (const std::vector<TrackOutput>& outs)
{
    std::vector<Route> r;
    for (const auto& o : outs)
        if (o.channel >= 0 && o.gain != 0.0f) r.push_back ({ o.channel, o.mono, o.gain });
    return r;
}

struct PClip
{
    int64 start = 0, len = 0;
    std::shared_ptr<Stream> stream;
    float gain = 1.0f;
    int64 fadeIn = 0, fadeOut = 0;
    std::vector<std::pair<int, int>> pins;   // chunk ranges kept in memory (song starts)
    float fade = 1.0f;                       // the audio thread's: 0 after missing audio, back up to 1
};

struct PTrack
{
    float gL = 1.0f, gR = 1.0f;
    bool toMaster = false;
    std::vector<Route> routes;
    std::vector<PClip> clips;                // by start
};

struct MidiEv { int64 t; juce::uint8 st, d1, d2, order; };
struct PNote { int64 on, off; juce::uint8 ch, pitch, vel; };

struct PMidi
{
    int track = 0;
    bool hedron = false;
    std::vector<MidiEv> ev;                  // by time; at one time: note-offs, then CC / PC, then note-ons
    std::vector<MidiEv> ccs, pcs;            // by time (chase)
    int distinctCCs = 0;                     // how many different controllers (per channel, below 120) the chase resends
    std::bitset<128> pressCC[16];            // controllers that press something (not resent after a jump, see chase)
    std::vector<PNote> notes;                // by start (chase, what sounds at a position)
    int64 shift = 0;                         // its events are this much later than their place on the timeline
    juce::MidiBuffer buf;                    // the audio thread's: this block's events
};

struct Onset { int64 t; int kind; };
struct CueEv { int64 t; std::shared_ptr<Sample> s; };
struct PPad { std::shared_ptr<Sample> s; float gain = 1.0f; bool hold = false; };

/** The set compiled for one device setup. Read-only after it's built except the audio thread's scratch. */
struct Prepared
{
    double sr = 48000.0;
    int maxBlock = 512, numOut = 2;
    TempoMap tempo;
    std::vector<PTrack> tracks;
    std::vector<PMidi> midi;
    std::vector<Route> master;
    float masterVolume = 1.0f;
    float outputVolume = 1.0f;               // the whole set's sound on every output (ShowSet::outputVolume)
    std::array<std::vector<Route>, kRoles> role;

    std::vector<Onset> clicks;
    std::vector<float> clickBuf[3];
    int clickLen = 0;
    float clickVolume = 0.5f;

    std::vector<CueEv> cues;
    int64 cueLen = 0;
    float cueVolume = 0.7f;

    std::vector<PPad> pads;
    std::vector<double> songStarts;
    int64 end = 0;                           // the set's end: playing stops here (0: an empty set, plays on)
    std::vector<int64> waits;                // song starts where playing stops and waits for PLAY (the song before
                                             // doesn't go on into them), sorted
    std::vector<SongEnd> waitEnds;           // for each of those, what the lights do after the song before (atEnd)
    // songs left out tonight (SongOptions::notTonight): playing that arrives at `from` (where such a song would be
    // announced) goes on at `to`, the next song that is played (-1: there is none, the set ends here); `stop`: the
    // song before waits for PLAY, so it stops there. Sorted by `from`.
    struct Skip { int64 from = 0, to = -1; bool stop = false; SongEnd end = SongEnd::Between; };
    std::vector<Skip> skips;
    std::vector<int64> regionStarts;         // every song's (region's) start, sorted
    int64 songSnap = 0;                      // what starts this close before a song's start is that song's
    double lead = 0.0;                       // the light engine's play head is this far ahead (seconds)
    double preloadSeconds = 0.0, preloadMB = 0.0;   // what's kept in memory at every song's start

    int declick = 144, underrun = 480;
    int64 lookahead = 24000, gateTimeout = 72000, chaseNote = 480;

    // the audio thread's scratch
    std::vector<float> trackL, trackR, masterL, masterR, mono, env, padL, padR, padT;
    std::vector<float> tail;                 // numOut x declick

    template <typename Fn> void forClips (int64 p, int64 n, Fn&& fn)
    {
        for (auto& t : tracks)
            for (auto& c : t.clips)
            {
                if (c.start >= p + n) break;
                if (c.start + c.len > p) fn (c);
            }
    }
};

juce::String normalised (const juce::String& s, bool digits)
{
    juce::String out;
    for (auto ch : s.toLowerCase())
        if (juce::CharacterFunctions::isLetter (ch) || (digits && juce::CharacterFunctions::isDigit (ch))) out << ch;
    return out;
}

} // namespace

//==============================================================================
std::vector<double> findSongStarts (const ShowSet& s)
{
    std::vector<double> out;
    for (const auto& m : s.markers)
    {
        if (! m.region) continue;
        double first = -1.0;
        for (const auto& t : s.tracks)
        {
            if (t.kind != SetTrack::Kind::Audio || t.role == Role::Click || t.role == Role::Cues) continue;
            for (const auto& c : t.clips)
                if (c.position >= m.time - 1.0e-6 && c.position < m.end && (first < 0.0 || c.position < first))
                    first = c.position;
        }
        if (first < 0.0) { out.push_back (m.time); continue; }
        double best = first, bestD = 1.0e9;
        for (const auto& g : s.tempo.grid (std::max (0.0, first - 30.0), first + 30.0))
            if (g.beat == 0 && std::abs (g.time - first) < bestD) { bestD = std::abs (g.time - first); best = g.time; }
        out.push_back (best);
    }
    return out;
}

std::vector<PlannedCue> planCues (const ShowSet& s, const juce::File& fallbackVoiceFolder, std::vector<juce::String>* missing)
{
    std::vector<PlannedCue> out;
    const bool cuesOn = s.cues.on && s.cues.volume > 0.0f;
    if (! (cuesOn || ((! s.countIns.empty() || ! s.spokenWords.empty()) && s.cues.volume > 0.0f))) return out;
    const auto folder = s.cues.folder.isNotEmpty() ? s.resolve (s.cues.folder) : fallbackVoiceFolder;
    std::map<juce::String, juce::File> voice;
    // the recordings first: a word recorded and made too is the recording
    for (const auto& dir : { folder != juce::File() ? folder.getChildFile (kRecordedVoiceFolder) : juce::File(), folder })
        if (dir != juce::File() && dir.isDirectory())
            for (const auto& f : dir.findChildFiles (juce::File::findFiles, false))
                if (f.hasFileExtension ("wav;aiff;aif;mp3;flac"))
                    voice.insert ({ normalised (f.getFileNameWithoutExtension(), true), f });
    auto add = [&] (double t, const juce::String& key, bool onBeat = false)
    {
        if (key.isEmpty()) return false;
        const auto it = voice.find (key);
        if (it == voice.end())
        {
            if (missing != nullptr && std::find (missing->begin(), missing->end(), key) == missing->end()) missing->push_back (key);
            return false;
        }
        PlannedCue c;
        c.time = t;
        c.file = it->second;
        c.onBeat = onBeat;
        c.key = key;
        out.push_back (c);
        return true;
    };
    auto addBeep = [&out] (double t)
    {
        PlannedCue c;
        c.time = t;
        c.beep = true;
        c.key = "beep";
        out.push_back (c);
    };
    static const char* numbers[] = { "one", "two", "three", "four", "five", "six", "seven", "eight" };
    std::vector<const TimelineMarker*> regions;
    for (const auto& m : s.markers) if (m.region) regions.push_back (&m);
    const auto starts = findSongStarts (s);
    for (size_t r = 0; r < regions.size() && cuesOn; ++r)
    {
        const auto& m = *regions[r];
        const double start = starts[r];
        double nameEnd = -1.0;   // where the song's name stops sounding
        if (s.cues.songNames && add (m.time, normalised (m.name, true))) nameEnd = m.time + soundEnd (out.back().file);
        if (! s.cues.countIn || start <= m.time + 1.0e-6) continue;
        // the beats of the last bar before the song starts
        const auto grid = s.tempo.grid (std::max (0.0, start - 30.0), start - 1.0e-6);
        int bar = -1;
        for (int i = (int) grid.size() - 1; i >= 0; --i)
            if (grid[(size_t) i].beat == 0) { bar = i; break; }
        if (bar < 0) continue;
        std::vector<int> beats;   // the grid's beats of that bar that are in the song's region
        for (int i = bar; i < (int) grid.size() && i - bar < 8; ++i)
            if (grid[(size_t) i].time >= m.time - 1.0e-6) beats.push_back (i);
        // a name too long for the room before the count (a recorded one, a fast song, a one-bar count-in): the count
        // starts after it, "Blutmond... three, four" (the last two beats are always counted). It can't start earlier:
        // PLAY starts the song at its region, and a word cut off at its start is worse than a shorter count.
        size_t first = 0;
        constexpr double kGap = 0.08;
        while (nameEnd > 0.0 && first + 2 < beats.size() && grid[(size_t) beats[first]].time < nameEnd + kGap) ++first;
        for (size_t b = first; b < beats.size(); ++b)
        {
            const int i = beats[b];
            if (s.cues.countBeeps) addBeep (grid[(size_t) i].time);
            else add (grid[(size_t) i].time, numbers[i - bar], true);
        }
    }
    if (cuesOn && s.cues.partNames)
        for (const auto& m : s.markers)
        {
            if (m.region) continue;
            int num = 4, den = 4;
            s.tempo.timeSigAt (m.time, num, den);
            const double qn = s.tempo.timeToQN (m.time) - s.cues.leadBeats * 4.0 / juce::jmax (1, den);
            add (s.tempo.qnToTime (std::max (0.0, qn)), normalised (m.name.trim().upToFirstOccurrenceOf (" ", false, false), false));
        }
    // the words said inside songs (the Say lane)
    for (const auto& w : s.spokenWords) add (w.time, normalised (w.text, true));
    // the count-ins: the beep (every beat the same) or the spoken numbers, on the beats
    for (const auto& ci : s.countIns)
    {
        const auto beats = countInBeatTimes (s.tempo, ci);
        for (size_t b = 0; b < beats.size(); ++b)
        {
            if (ci.voice) { if (b < 8) add (beats[b], numbers[b], true); continue; }
            addBeep (beats[b]);
        }
    }
    return out;
}

juce::File voiceFileFor (const juce::File& voiceFolder, const juce::String& stem)
{
    if (voiceFolder == juce::File() || stem.isEmpty()) return {};
    for (const auto& dir : { voiceFolder.getChildFile (kRecordedVoiceFolder), voiceFolder })
        for (auto* ext : { ".wav", ".aiff", ".aif", ".mp3", ".flac", ".ogg" })
            if (const auto f = dir.getChildFile (stem + ext); f.existsAsFile()) return f;
    return {};
}

double soundEnd (const juce::File& file)
{
    struct Known { juce::Time modified; juce::int64 size = 0; double end = 0.0; };
    static std::mutex lock;
    static std::map<juce::String, Known> known;
    const auto modified = file.getLastModificationTime();
    const auto size = file.getSize();
    {
        const std::lock_guard<std::mutex> l (lock);
        if (const auto it = known.find (file.getFullPathName()); it != known.end() && it->second.modified == modified && it->second.size == size)
            return it->second.end;
    }
    double end = 0.0;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file)); r != nullptr && r->sampleRate > 0.0)
    {
        const int n = (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (r->sampleRate * 30.0));
        juce::AudioBuffer<float> b ((int) juce::jmax (1u, r->numChannels), juce::jmax (1, n));
        b.clear();
        r->read (&b, 0, n, 0, true, true);
        float peak = 0.0f;
        for (int c = 0; c < b.getNumChannels(); ++c) peak = juce::jmax (peak, b.getMagnitude (c, 0, n));
        int last = 0;
        for (int c = 0; c < b.getNumChannels() && peak > 0.0f; ++c)
        {
            const float* d = b.getReadPointer (c);
            for (int i = n - 1; i > last; --i)
                if (std::abs (d[i]) > peak * 0.01f) { last = i; break; }
        }
        end = (double) last / r->sampleRate;
    }
    const std::lock_guard<std::mutex> l (lock);
    known[file.getFullPathName()] = { modified, size, end };
    return end;
}

double soundAttack (const juce::File& file)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
    if (r == nullptr || r->sampleRate <= 0.0) return 0.0;
    const double rate = r->sampleRate;
    r.reset();
    const auto s = loadSample (fm, file, rate);
    return s != nullptr ? (double) s->attack / rate : 0.0;
}

std::vector<float> countInBeep (double sampleRate) { return makeBeep (sampleRate); }

//==============================================================================
struct AppPlayer::Impl
{
    using Box = std::shared_ptr<Prepared>;

    AppPlayer& owner;
    juce::AudioFormatManager fm;

    // --- the message thread's
    std::mutex buildLock;                    // one build at a time
    ShowSet set;
    OutputLayout layout;
    juce::File voiceFolder;
    double sr = 48000.0;
    int maxBlock = 512, numOut = 2;
    double playStartSec = 0.0;
    double lightsLead = 0.0;
    bool paused = false;                     // pause, then play: stop still goes back to where play first started
    std::map<std::tuple<juce::String, double, double, bool, int64, bool, double>, std::weak_ptr<Stream>> streams;
    std::map<juce::String, std::weak_ptr<FileSource>> files;
    struct CachedSample { juce::Time modified; int64 size = 0; std::shared_ptr<Sample> s; };
    std::map<std::pair<juce::String, double>, CachedSample> samples;

    std::mutex latestLock;
    std::shared_ptr<Prepared> latest;        // what the loader works for

    // --- message -> audio
    std::atomic<Box*> next { nullptr };
    struct Pending { bool hasSeek = false; double seekTo = 0.0; int transport = -1; bool hasLoop = false; double ls = 0.0, le = 0.0; bool lon = false; };
    juce::SpinLock cmdLock;
    Pending pending;
    std::atomic<int> firstPad { 80 };
    std::atomic<bool> nonRealtime { false };
    std::atomic<int> padCmd[kMaxPads];
    std::atomic<bool> resendAsked { false };  // HELIX AGAIN: the MIDI devices' state at the position, once more
    std::atomic<int> waitStops { 0 };         // how often playing stopped by itself at a song that waits for PLAY
    std::atomic<int> waitEnd { (int) SongEnd::Between };   // the last of those: what the lights do (the song's atEnd)
    std::atomic<bool> chased { false };       // the last process() sent the lights their part again (not a played note)
    std::atomic<double> loopStartPub { 0.0 }, playStartPub { 0.0 };
    std::atomic<bool> loopOnPub { false };

    // --- the audio thread's
    Box* curBox = nullptr;
    Prepared* cur = nullptr;
    int64 posS = 0;
    bool isPlaying = false;
    double loopStart = 0.0, loopEnd = 0.0;
    bool loopOn = false;
    bool gateOpen = true, gateMissed = false;
    int64 gateWaited = 0;
    int64 carryTail = -1;                    // a loop wrapped on a block's last sample: fade from here in the next
    int64 waitTail = -1;                     // the same for a stop at a song that waits for PLAY
    std::bitset<128> held[kMaxMidi][16];
    bool anyHeld = false;
    struct ChaseOff { bool on = false; int ch = 1, pitch = 0; int64 left = 0; } chaseOff;
    struct Voice { bool active = false, releasing = false; int64 pos = 0; int rel = 0; const Sample* s = nullptr; };
    Voice voices[kMaxPads * 2];              // per pad: its voice, and (kMaxPads + pad) the one it replaced, fading out
    int64 onsetLimit = std::numeric_limits<int64>::max();   // a tail before a wait: nothing that starts from here on
    std::atomic<juce::uint64> padsSounding { 0 };   // a bit per pad, for sampleSounding()
    Head headNow;
    Span spans[kMaxSpans];                   // where the set was in the last process() (lastSpans)
    int numSpans = 0;
    float volumeNow = -1.0f;                 // the output volume the last block ended on (-1: none yet)
    std::atomic<float> peaks[kMaxOuts];
    std::atomic<int> peakOuts { 2 };
    std::atomic<juce::uint32> epoch { 0 };
    std::atomic<double> heard { 0.0 };       // seconds: where the next block goes on from, or fades out from after a
                                             // jump or a stop. pos is already at the new place then (the message thread
                                             // put it there), so the loader keeps the audio here until that block is done

    // --- audio -> loader: sets to delete
    Box* garbage[32] = {};
    std::atomic<int> garbageW { 0 }, garbageR { 0 };

    // --- the loader's
    std::mutex loadLock;
    ChunkPool pool;
    std::vector<float> tmp;
    std::vector<std::pair<Chunk*, juce::uint32>> retired;
    std::thread thread;
    std::mutex wakeLock;
    std::condition_variable wake;
    std::atomic<bool> quit { false };
    std::atomic<juce::uint32> gen { 1 }, loadedGen { 0 };

    explicit Impl (AppPlayer& o) : owner (o)
    {
        fm.registerBasicFormats();
        layout = defaultLayouts().back();
        for (auto& p : peaks) p.store (0.0f);
        for (auto& p : padCmd) p.store (0);
        rebuild();
    }

    // the loader reads the owner's position: it runs from the end of the owner's constructor to the start of its destructor
    void startLoader() { thread = std::thread ([this] { loaderRun(); }); }

    void stopLoader()
    {
        quit.store (true);
        wake.notify_all();
        if (thread.joinable()) thread.join();
    }

    ~Impl()
    {
        stopLoader();
        delete next.exchange (nullptr);
        delete curBox;
        drainGarbage();
        for (auto& r : retired) pool.put (r.first);
    }

    void changed()
    {
        gen.fetch_add (1);
        wake.notify_all();
    }

    //==========================================================================
    // building (message thread)
    std::shared_ptr<Sample> sample (const juce::File& f, double rate)
    {
        if (! f.existsAsFile()) return {};
        auto& c = samples[{ f.getFullPathName(), rate }];
        const auto mod = f.getLastModificationTime();
        const auto size = f.getSize();
        if (c.s == nullptr || c.modified != mod || c.size != size)
        {
            c.s = loadSample (fm, f, rate);
            c.modified = mod;
            c.size = size;
        }
        return c.s;
    }

    std::shared_ptr<Stream> streamFor (const ShowSet& s, const AudioClip& c, int64 len)
    {
        const auto file = s.resolve (c.file);
        const auto path = file.getFullPathName();
        const auto key = std::make_tuple (path, c.offset, c.rate, c.keepPitch, len, c.loop, sr);
        if (auto it = streams.find (key); it != streams.end())
            if (auto st = it->second.lock()) return st;
        std::shared_ptr<FileSource> src;
        if (auto it = files.find (path); it != files.end()) src = it->second.lock();
        if (src == nullptr)
        {
            src = std::make_shared<FileSource>();
            src->file = file;
            files[path] = src;
        }
        auto st = std::make_shared<Stream> (len);
        st->src = src;
        st->offset = c.offset;
        st->rate = juce::jlimit (0.01, 16.0, c.rate);
        st->keepPitch = c.keepPitch;
        st->sr = sr;
        st->loop = c.loop;
        streams[key] = st;
        return st;
    }

    void rebuild()
    {
        auto p = std::make_shared<Prepared>();
        auto& P = *p;
        const auto& s = set;
        P.sr = sr;
        P.maxBlock = maxBlock;
        P.numOut = juce::jlimit (0, kMaxOuts, numOut);
        P.tempo = s.tempo;
        P.masterVolume = s.masterVolume;
        P.outputVolume = juce::jlimit (0.0f, 2.0f, s.outputVolume);
        P.master = routesFor (s.masterOutputs);
        for (int r = 0; r < kRoles; ++r) P.role[(size_t) r] = routesFor (layout.outputs[(size_t) r]);
        P.declick = juce::jlimit (1, juce::jmax (1, maxBlock), (int) (kDeclick * sr));
        P.underrun = juce::jmax (1, (int) (kUnderrunFade * sr));
        P.lookahead = (int64) (kGateLookahead * sr);
        P.gateTimeout = (int64) (kGateTimeout * sr);
        P.chaseNote = juce::jmax ((int64) 1, (int64) (kChaseNote * sr));
        auto toS = [this] (double t) { return (int64) std::llround (t * sr); };
        const double setLen = s.length();
        P.end = setLen > 0.0 ? toS (setLen) + 1 : 0;
        P.lead = juce::jlimit (0.0, 1.0, lightsLead);

        // audio tracks
        for (const auto& t : s.tracks)
        {
            if (t.kind != SetTrack::Kind::Audio || t.muted) continue;
            PTrack pt;
            const double a = (juce::jlimit (-1.0f, 1.0f, t.pan) + 1.0) * juce::MathConstants<double>::pi / 4.0;
            pt.gL = (float) (t.volume * std::sqrt (2.0) * std::cos (a));    // equal power, the middle at the track's volume
            pt.gR = (float) (t.volume * std::sqrt (2.0) * std::sin (a));
            if (t.ownOutputs) { pt.toMaster = t.toMaster; pt.routes = routesFor (t.outputs); }
            else pt.routes = P.role[(size_t) juce::jlimit (0, kRoles - 1, (int) t.role)];
            // a track this place sends nowhere (the original song at a gig) isn't read from the disk at all;
            // picking another place rebuilds this
            if (pt.routes.empty() && ! (t.ownOutputs && t.toMaster && ! P.master.empty())) continue;
            for (const auto& c : t.clips)
            {
                if (c.muted || c.length <= 0.0 || c.file.isEmpty() || c.gain == 0.0f) continue;
                PClip pc;
                pc.start = toS (c.position);
                pc.len = juce::jmax ((int64) 1, toS (c.position + c.length) - pc.start);
                pc.gain = c.gain;
                pc.fadeIn = juce::jlimit ((int64) 0, pc.len, toS (c.fadeIn));
                pc.fadeOut = juce::jlimit ((int64) 0, pc.len, toS (c.fadeOut));
                pc.stream = streamFor (s, c, pc.len);
                pt.clips.push_back (std::move (pc));
            }
            std::stable_sort (pt.clips.begin(), pt.clips.end(), [] (const PClip& x, const PClip& y) { return x.start < y.start; });
            if (! pt.clips.empty()) P.tracks.push_back (std::move (pt));
        }

        // what stays in memory: the start of the set and of every song
        {
            std::vector<int64> anchors { 0 };
            for (const auto& m : s.markers) if (m.region) anchors.push_back (juce::jmax ((int64) 0, toS (m.time)));
            std::sort (anchors.begin(), anchors.end());
            anchors.erase (std::unique (anchors.begin(), anchors.end()), anchors.end());
            auto pinAll = [&] (int64 pre, bool write) -> int64
            {
                int64 frames = 0;
                for (auto& t : P.tracks)
                    for (auto& c : t.clips)
                    {
                        if (write) c.pins.clear();
                        for (auto a : anchors)
                        {
                            const int64 x = juce::jmax (a, c.start), y = juce::jmin (a + pre, c.start + c.len);
                            if (y <= x) continue;
                            frames += y - x;
                            if (write) c.pins.push_back ({ (int) ((x - c.start) / kChunk), (int) ((y - 1 - c.start) / kChunk) + 1 });
                        }
                    }
                return frames;
            };
            // ten seconds, or as much as fits the budget. What a shorter stretch takes isn't in proportion (the audio
            // starts after the count-in: cutting 10 s to 3 by rule of three can leave nothing of it), so look for it.
            double pre = kPreloadSeconds;
            if (pinAll (toS (pre), false) * 8 > kPinBudgetBytes)
            {
                double fits = kMinPreloadSeconds, tooMuch = pre;
                for (int i = 0; i < 16; ++i)
                {
                    const double mid = 0.5 * (fits + tooMuch);
                    (pinAll (toS (mid), false) * 8 > kPinBudgetBytes ? tooMuch : fits) = mid;
                }
                pre = fits;
            }
            P.preloadSeconds = pre;
            P.preloadMB = (double) pinAll (toS (pre), true) * 8.0 / (1024.0 * 1024.0);   // (counted as stereo, as the budget is)
        }

        // MIDI: events at their time plus the track's playback offset
        for (size_t ti = 0; ti < s.tracks.size(); ++ti)
        {
            const auto& t = s.tracks[ti];
            if (t.kind == SetTrack::Kind::Audio || t.muted) continue;
            if (t.kind == SetTrack::Kind::Hedron && (int) ti != s.hedronTrack()) continue;
            PMidi pm;
            pm.track = (int) ti;
            pm.hedron = t.kind == SetTrack::Kind::Hedron;
            const int forced = pm.hedron ? 0 : juce::jlimit (0, 16, t.midiChannel);
            const double po = t.playOffset - (pm.hedron ? P.lead : 0.0);   // the lights' lead: their events that much earlier
            pm.shift = toS (po);
            for (const auto& it : t.midiItems)
            {
                const bool bounded = it.end > it.start;
                for (const auto& n : it.notes)
                {
                    if (n.muted || (bounded && (n.start < it.start - 1.0e-6 || n.start >= it.end))) continue;
                    const int64 on = juce::jmax ((int64) 0, toS (n.start + po));
                    const int64 off = juce::jmax (on + 1, toS ((bounded ? juce::jmin (n.end, it.end) : n.end) + po));
                    const auto ch = (juce::uint8) (forced > 0 ? forced - 1 : 0);
                    const auto pitch = (juce::uint8) juce::jlimit (0, 127, n.pitch);
                    const auto vel = (juce::uint8) juce::jlimit (1, 127, n.velocity);
                    pm.ev.push_back ({ on, (juce::uint8) (0x90 | ch), pitch, vel, 2 });
                    pm.ev.push_back ({ off, (juce::uint8) (0x80 | ch), pitch, 0, 0 });
                    pm.notes.push_back ({ on, off, ch, pitch, vel });
                }
                for (const auto& c : it.ccs)
                {
                    if (bounded && (c.time < it.start - 1.0e-6 || c.time > it.end + 1.0e-6)) continue;
                    const int kind = c.status & 0xf0;
                    if (kind != 0xb0 && kind != 0xc0) continue;
                    const auto ch = (juce::uint8) (forced > 0 ? forced - 1 : (c.status & 0x0f));
                    const MidiEv e { juce::jmax ((int64) 0, toS (c.time + po)), (juce::uint8) (kind | ch),
                                     (juce::uint8) juce::jlimit (0, 127, c.number), (juce::uint8) juce::jlimit (0, 127, c.value), 1 };
                    pm.ev.push_back (e);
                    (kind == 0xb0 ? pm.ccs : pm.pcs).push_back (e);
                }
            }
            auto byTime = [] (const MidiEv& x, const MidiEv& y) { return x.t != y.t ? x.t < y.t : x.order < y.order; };
            std::stable_sort (pm.ev.begin(), pm.ev.end(), byTime);
            std::stable_sort (pm.ccs.begin(), pm.ccs.end(), byTime);
            std::stable_sort (pm.pcs.begin(), pm.pcs.end(), byTime);
            std::stable_sort (pm.notes.begin(), pm.notes.end(), [] (const PNote& x, const PNote& y) { return x.on < y.on; });
            {
                // a press isn't resent: a Helix's footswitches, looper, tap and tuner (each message toggles or
                // does something), and any controller the track only ever sends with one value, more than once
                // (an on/off pair of the same 127 is a toggle pressed twice; resent, it would toggle again)
                const bool helix = ! pm.hedron && app::helixModel (t.name, t.midiDevice) != app::HelixModel::None;
                int count[16][128] = {};
                int value[16][128];
                std::bitset<128> mixed[16];
                for (const auto& e : pm.ccs)
                {
                    const int ch = e.st & 0x0f;
                    if (e.d1 >= 120) continue;
                    if (count[ch][e.d1]++ == 0) value[ch][e.d1] = e.d2;
                    else if (value[ch][e.d1] != e.d2) mixed[ch].set (e.d1);
                }
                for (int ch = 0; ch < 16; ++ch)
                    for (int c = 0; c < 120; ++c)
                    {
                        if (count[ch][c] == 0) continue;
                        if ((helix && app::helixPressCC (c)) || (count[ch][c] > 1 && ! mixed[ch][c])) pm.pressCC[ch].set (c);
                        else ++pm.distinctCCs;
                    }
            }
            pm.buf.ensureSize (16384);
            P.midi.push_back (std::move (pm));
        }

        // where the songs start
        P.songStarts = findSongStarts (s);
        std::vector<const TimelineMarker*> regions;
        for (const auto& m : s.markers) if (m.region) regions.push_back (&m);
        {
            // after a song the set waits for PLAY at the next song's start, unless that song goes on
            auto byTime = regions;
            std::stable_sort (byTime.begin(), byTime.end(), [] (const TimelineMarker* a, const TimelineMarker* b) { return a->time < b->time; });
            P.songSnap = toS (0.010);
            for (size_t r = 0; r < byTime.size(); ++r)
            {
                P.regionStarts.push_back (toS (byTime[r]->time));
                if (r == 0) continue;
                const auto* o = s.findOptions (byTime[r - 1]->number);
                const auto* own = s.findOptions (byTime[r]->number);
                const bool goesOn = o != nullptr && o->goOn;
                // it waits where the song is announced (a spoken cue that opens it plays whole after PLAY)
                const double at = s.songEntry (byTime[r]->time, byTime[r - 1]->time);
                if (own != nullptr && own->notTonight)
                {
                    // left out tonight: on to the next song that is played, there to wait or to play on
                    Prepared::Skip skip;
                    skip.from = toS (at);
                    skip.stop = ! goesOn;
                    skip.end = o != nullptr ? o->atEnd : SongEnd::Between;
                    for (size_t n = r + 1; n < byTime.size(); ++n)
                    {
                        const auto* next = s.findOptions (byTime[n]->number);
                        if (next != nullptr && next->notTonight) continue;
                        skip.to = toS (s.songEntry (byTime[n]->time, byTime[n - 1]->time));
                        break;
                    }
                    if (skip.to < 0 || skip.to > skip.from) P.skips.push_back (skip);
                    continue;
                }
                if (goesOn) continue;
                P.waits.push_back (toS (at));
                P.waitEnds.push_back (o != nullptr ? o->atEnd : SongEnd::Between);
            }
            std::stable_sort (P.skips.begin(), P.skips.end(), [] (const Prepared::Skip& a, const Prepared::Skip& b) { return a.from < b.from; });
        }

        // the metronome
        if (s.metronome.on && s.metronome.volume > 0.0f)
        {
            const auto& me = s.metronome;
            const int sub = juce::jlimit (1, 4, me.subdivision);
            for (int k = 0; k < 3; ++k)
            {
                P.clickBuf[k] = makeClick (juce::jlimit (0, 3, me.sound), k, sr);
                P.clickLen = juce::jmax (P.clickLen, (int) P.clickBuf[k].size());
            }
            P.clickVolume = me.volume;
            const auto grid = s.tempo.grid (0.0, setLen + 120.0);
            auto wanted = [&] (double t)
            {
                if (! me.countInOnly) return true;
                for (size_t r = 0; r < regions.size(); ++r)
                    if (t >= regions[r]->time - 1.0e-7 && t < P.songStarts[r] - 1.0e-7) return true;
                return false;
            };
            for (size_t i = 0; i < grid.size(); ++i)
            {
                const auto& g = grid[i];
                if (wanted (g.time)) P.clicks.push_back ({ toS (g.time), g.beat == 0 && me.accent ? 0 : 1 });
                const double nextT = i + 1 < grid.size() ? grid[i + 1].time : 1.0e18;
                for (int j = 1; j < sub; ++j)
                {
                    const double t = s.tempo.qnToTime (g.qn + g.beatQN * j / sub);
                    if (t < nextT - 1.0e-7 && wanted (t)) P.clicks.push_back ({ toS (t), 2 });
                }
            }
            std::stable_sort (P.clicks.begin(), P.clicks.end(), [] (const Onset& x, const Onset& y) { return x.t < y.t; });
        }

        // the spoken cues, and the extra count-ins inside songs (those play with the cues and the metronome off too)
        const bool cuesOn = s.cues.on && s.cues.volume > 0.0f;
        if (cuesOn || ((! s.countIns.empty() || ! s.spokenWords.empty()) && s.cues.volume > 0.0f))
        {
            // where the player plays them is planCues' (the REAPER export writes the same times)
            std::shared_ptr<Sample> beep;
            for (const auto& c : planCues (s, voiceFolder))
            {
                std::shared_ptr<Sample> smp;
                if (c.beep)
                {
                    if (beep == nullptr)
                    {
                        beep = std::make_shared<Sample>();
                        beep->data[0] = makeBeep (sr);
                        beep->length = (int64) beep->data[0].size();
                    }
                    smp = beep;
                }
                else smp = sample (c.file, sr);
                if (smp == nullptr) continue;
                // onBeat: a counted number, its vowel on the beat (it starts that much before)
                P.cues.push_back ({ juce::jmax ((int64) 0, toS (c.time) - (c.onBeat ? smp->attack : 0)), smp });
                P.cueLen = juce::jmax (P.cueLen, smp->length);
            }
            std::stable_sort (P.cues.begin(), P.cues.end(), [] (const CueEv& x, const CueEv& y) { return x.t < y.t; });
            P.cueVolume = s.cues.volume;
        }

        // the sample pads
        for (size_t i = 0; i < s.samplePads.size() && i < (size_t) kMaxPads; ++i)
        {
            const auto& sp = s.samplePads[i];
            P.pads.push_back ({ sp.file.isNotEmpty() ? sample (s.resolve (sp.file), sr) : nullptr, sp.gain, sp.hold });
        }

        // scratch
        const auto mb = (size_t) juce::jmax (1, maxBlock);
        for (auto* v : { &P.trackL, &P.trackR, &P.masterL, &P.masterR, &P.mono, &P.env, &P.padL, &P.padR, &P.padT }) v->assign (mb, 0.0f);
        P.tail.assign ((size_t) juce::jmax (1, P.numOut) * (size_t) P.declick, 0.0f);

        // forget streams and samples nobody uses any more
        for (auto it = streams.begin(); it != streams.end();) it = it->second.expired() ? streams.erase (it) : std::next (it);
        for (auto it = files.begin(); it != files.end();) it = it->second.expired() ? files.erase (it) : std::next (it);
        for (auto it = samples.begin(); it != samples.end();) it = it->second.s == nullptr || it->second.s.use_count() <= 1 ? samples.erase (it) : std::next (it);

        { std::lock_guard<std::mutex> l (latestLock); latest = p; }
        delete next.exchange (new Box (p));   // one the audio thread never took is simply dropped
        changed();
    }

    //==========================================================================
    // the loader
    void drainGarbage()
    {
        int r = garbageR.load();
        while (r != garbageW.load())
        {
            delete garbage[r];
            r = (r + 1) % 32;
            garbageR.store (r);
        }
    }

    bool loadChunk (Stream& s, int k)   // true if it read something
    {
        if (k < 0 || k >= s.numChunks || s.slots[(size_t) k].load() != nullptr) return false;
        if (! s.open (fm)) return false;
        s.slots[(size_t) k].store (makeChunk (s, k, pool, tmp));
        s.loaded.push_back (k);
        return true;
    }

    /** Reads what's missing of the clips' audio from sample `from` to `to`, earliest first; stops after `budget`
        chunks. Returns how many it read. */
    int loadWindow (Prepared& P, int64 from, int64 to, int budget)
    {
        int n = 0;
        for (int64 t = from; t < to && n < budget; t += kChunk)
            P.forClips (t, kChunk, [&] (PClip& c)
            {
                const int64 a = juce::jmax (t, c.start) - c.start, b = juce::jmin (t + kChunk, c.start + c.len) - 1 - c.start;
                for (int k = (int) (a / kChunk); k <= (int) (b / kChunk); ++k)
                    if (loadChunk (*c.stream, k)) ++n;
            });
        return n;
    }

    static void wantWindow (Prepared& P, int64 from, int64 to)
    {
        P.forClips (from, to - from, [&] (PClip& c)
        {
            const int64 a = juce::jmax (from, c.start) - c.start, b = juce::jmin (to, c.start + c.len) - 1 - c.start;
            c.stream->want.push_back ({ (int) (a / kChunk), (int) (b / kChunk) + 1 });
        });
    }

    bool loaderPass()   // true: there's more to do right away
    {
        std::shared_ptr<Prepared> p;
        { std::lock_guard<std::mutex> l (latestLock); p = latest; }
        if (p == nullptr) return false;
        auto& P = *p;
        const auto g = gen.load();
        std::lock_guard<std::mutex> l (loadLock);

        // chunks taken out earlier: free them once the audio thread has left the block it could have seen them in
        const auto e = epoch.load();
        for (size_t i = 0; i < retired.size();)
            if (retired[i].second != e || (e & 1) == 0) { pool.put (retired[i].first); retired[i] = retired.back(); retired.pop_back(); }
            else ++i;

        const int64 ph = (int64) std::llround (owner.pos.load() * P.sr);
        const int64 ahead = (int64) (kReadAhead * P.sr), behind = (int64) (kReadBehind * P.sr);
        const int64 ps = (int64) std::llround (playStartPub.load() * P.sr);
        const int64 ls = (int64) std::llround (loopStartPub.load() * P.sr);
        const bool lon = loopOnPub.load();

        // drop what's outside every window
        for (auto& t : P.tracks) for (auto& c : t.clips) c.stream->want.clear();
        for (auto& t : P.tracks) for (auto& c : t.clips) for (auto& r : c.pins) c.stream->want.push_back (r);
        wantWindow (P, ph - behind, ph + ahead);
        wantWindow (P, ps, ps + ahead);
        {
            // what's playing right now: a jump or a stop still fades it out (in the audio thread's next block)
            const int64 hd = (int64) std::llround (heard.load() * P.sr);
            wantWindow (P, hd - behind, hd + behind);
        }
        if (lon) wantWindow (P, ls, ls + ahead);
        for (auto& t : P.tracks)
            for (auto& c : t.clips)
            {
                auto& s = *c.stream;
                for (size_t i = 0; i < s.loaded.size();)
                {
                    const int k = s.loaded[i];
                    bool keep = false;
                    for (const auto& w : s.want) if (k >= w.first && k < w.second) { keep = true; break; }
                    if (keep) { ++i; continue; }
                    auto* ch = s.slots[(size_t) k].exchange (nullptr);
                    if (ch != &silentChunk) retired.push_back ({ ch, epoch.load() });
                    s.loaded[i] = s.loaded.back();
                    s.loaded.pop_back();
                }
            }

        // read: around the play head first (unless process() does that itself), then the song starts, then where
        // stop and the loop go back to
        const int budget = 4;
        int n = 0;
        if (! nonRealtime.load()) n += loadWindow (P, ph - behind, ph + ahead, budget);
        if (n < budget)
            for (auto& t : P.tracks)
                for (auto& c : t.clips)
                    for (auto& r : c.pins)
                        for (int k = r.first; k < r.second && n < budget; ++k)
                            if (loadChunk (*c.stream, k)) ++n;
        if (n < budget) n += loadWindow (P, ps, ps + ahead, budget - n);
        if (n < budget && lon) n += loadWindow (P, ls, ls + ahead, budget - n);
        if (n < budget) { loadedGen.store (g); return false; }
        return true;
    }

    void loaderRun()
    {
        while (! quit.load())
        {
            const bool more = loaderPass();
            drainGarbage();
            if (more) continue;
            std::unique_lock<std::mutex> l (wakeLock);
            wake.wait_for (l, std::chrono::milliseconds (10));
        }
    }

    /** Offline: read what this stretch needs now, on the calling thread. */
    void ensureInline (Prepared& P, int64 p, int64 n)
    {
        bool missing = false;
        P.forClips (p, n, [&] (PClip& c)
        {
            if (c.stream->state.load() == 2) return;
            const int64 a = juce::jmax (p, c.start) - c.start, b = juce::jmin (p + n, c.start + c.len) - 1 - c.start;
            for (int k = (int) (a / kChunk); k <= (int) (b / kChunk); ++k)
                if (c.stream->slots[(size_t) k].load() == nullptr) missing = true;
        });
        if (! missing) return;
        std::lock_guard<std::mutex> l (loadLock);
        loadWindow (P, p, p + n, 1 << 30);
    }

    //==========================================================================
    // the audio thread
    static void addTo (float* const* dest, int nOut, int ch, int off, const float* src, float g, int n)
    {
        if (ch >= 0 && ch < nOut && g != 0.0f) juce::FloatVectorOperations::addWithMultiply (dest[ch] + off, src, g, n);
    }

    /** A stereo bus to one route: a pair, or one channel with the mean of both sides (as REAPER's mono outputs). */
    static void route (float* const* dest, int nOut, int off, const float* L, const float* R, float gL, float gR, const Route& r, int n)
    {
        if (r.mono)
        {
            addTo (dest, nOut, r.ch, off, L, gL * r.gain * 0.5f, n);
            addTo (dest, nOut, r.ch, off, R, gR * r.gain * 0.5f, n);
        }
        else
        {
            addTo (dest, nOut, r.ch, off, L, gL * r.gain, n);
            addTo (dest, nOut, r.ch + 1, off, R, gR * r.gain, n);
        }
    }

    void addClip (Prepared& P, PClip& c, int dst, int64 rel, int cnt, bool tailMode)
    {
        auto& s = *c.stream;
        float fade = c.fade;
        const float fadeStep = 1.0f / (float) P.underrun;
        while (cnt > 0)
        {
            const int k = (int) (rel / kChunk), o = (int) (rel % kChunk);
            const int m = juce::jmin (cnt, kChunk - o);
            auto* ch = s.slots[(size_t) k].load();
            if (ch == nullptr)
            {
                if (s.state.load() != 2) fade = 0.0f;   // not read yet: silence now, fade in when it's there
            }
            else if (ch->channels > 0)
            {
                const float* a = ch->ch (0) + o;
                const float* b = ch->channels > 1 ? ch->ch (1) + o : a;
                float* L = P.trackL.data() + dst;
                float* R = P.trackR.data() + dst;
                const bool shaped = fade < 1.0f || rel < c.fadeIn || rel + m > c.len - c.fadeOut;
                if (! shaped)
                {
                    juce::FloatVectorOperations::addWithMultiply (L, a, c.gain, m);
                    juce::FloatVectorOperations::addWithMultiply (R, b, c.gain, m);
                }
                else
                {
                    float* env = P.env.data();
                    for (int i = 0; i < m; ++i)
                    {
                        const int64 x = rel + i;
                        float g = c.gain * fade;
                        if (x < c.fadeIn) g *= (float) x / (float) c.fadeIn;
                        if (x >= c.len - c.fadeOut) g *= (float) (c.len - x) / (float) c.fadeOut;
                        env[i] = g;
                        if (fade < 1.0f) fade = juce::jmin (1.0f, fade + fadeStep);
                    }
                    for (int i = 0; i < m; ++i) { L[i] += a[i] * env[i]; R[i] += b[i] * env[i]; }
                }
            }
            rel += m; dst += m; cnt -= m;
        }
        if (! tailMode) c.fade = fade;
    }

    /** The set's sound from sample p for n samples, added to dest. tailMode: the few samples faded out after a jump
        (leaves the player's state alone). */
    void renderMix (Prepared& P, int64 p, int n, float* const* dest, int nOut, int off, bool tailMode)
    {
        bool clipsOn = true;
        if (! tailMode && ! gateOpen)
        {
            // after a jump: all clips together, once their next half second is read (or it takes too long)
            bool ready = true;
            P.forClips (p, P.lookahead, [&] (PClip& c)
            {
                auto& s = *c.stream;
                if (! ready || s.state.load() == 2) return;
                const int64 a = juce::jmax (p, c.start) - c.start, b = juce::jmin (p + P.lookahead, c.start + c.len) - 1 - c.start;
                for (int k = (int) (a / kChunk); k <= (int) (b / kChunk); ++k)
                    if (s.slots[(size_t) k].load() == nullptr) { ready = false; return; }
            });
            if (! ready) { gateWaited += n; gateMissed = true; }
            if (ready || gateWaited > P.gateTimeout)
            {
                gateOpen = true;
                if (gateMissed) P.forClips (p, n, [] (PClip& c) { c.fade = 0.0f; });
            }
            else clipsOn = false;
        }

        if (clipsOn)
        {
            bool masterUsed = false;
            for (auto& t : P.tracks)
            {
                bool any = false;
                for (auto& c : t.clips)
                {
                    if (c.start >= p + n || c.start >= onsetLimit) break;
                    if (c.start + c.len <= p) continue;
                    if (! any)
                    {
                        juce::FloatVectorOperations::clear (P.trackL.data(), n);
                        juce::FloatVectorOperations::clear (P.trackR.data(), n);
                        any = true;
                    }
                    const int64 a = juce::jmax (p, c.start), b = juce::jmin (p + n, c.start + c.len);
                    addClip (P, c, (int) (a - p), a - c.start, (int) (b - a), tailMode);
                }
                if (! any) continue;
                for (const auto& r : t.routes) route (dest, nOut, off, P.trackL.data(), P.trackR.data(), t.gL, t.gR, r, n);
                if (t.toMaster)
                {
                    if (! masterUsed)
                    {
                        juce::FloatVectorOperations::clear (P.masterL.data(), n);
                        juce::FloatVectorOperations::clear (P.masterR.data(), n);
                        masterUsed = true;
                    }
                    juce::FloatVectorOperations::addWithMultiply (P.masterL.data(), P.trackL.data(), t.gL, n);
                    juce::FloatVectorOperations::addWithMultiply (P.masterR.data(), P.trackR.data(), t.gR, n);
                }
            }
            if (masterUsed)
                for (const auto& r : P.master) route (dest, nOut, off, P.masterL.data(), P.masterR.data(), P.masterVolume, P.masterVolume, r, n);
        }

        // the metronome
        if (! P.clicks.empty() && ! P.role[(size_t) Role::Click].empty())
        {
            auto it = std::lower_bound (P.clicks.begin(), P.clicks.end(), p - P.clickLen + 1, [] (const Onset& o, int64 t) { return o.t < t; });
            bool any = false;
            for (; it != P.clicks.end() && it->t < p + n && it->t < onsetLimit; ++it)
            {
                const auto& buf = P.clickBuf[it->kind];
                const int64 a = juce::jmax (p, it->t), b = juce::jmin (p + n, it->t + (int64) buf.size());
                if (b <= a) continue;
                if (! any) { juce::FloatVectorOperations::clear (P.mono.data(), n); any = true; }
                juce::FloatVectorOperations::add (P.mono.data() + (a - p), buf.data() + (a - it->t), (int) (b - a));
            }
            if (any)
                for (const auto& r : P.role[(size_t) Role::Click])
                    route (dest, nOut, off, P.mono.data(), P.mono.data(), P.clickVolume, P.clickVolume, r, n);
        }

        // the spoken cues
        if (! P.cues.empty() && ! P.role[(size_t) Role::Cues].empty())
        {
            auto it = std::lower_bound (P.cues.begin(), P.cues.end(), p - P.cueLen + 1, [] (const CueEv& o, int64 t) { return o.t < t; });
            bool any = false;
            for (; it != P.cues.end() && it->t < p + n && it->t < onsetLimit; ++it)
            {
                const auto& s = *it->s;
                const int64 a = juce::jmax (p, it->t), b = juce::jmin (p + n, it->t + s.length);
                if (b <= a) continue;
                if (! any)
                {
                    juce::FloatVectorOperations::clear (P.trackL.data(), n);
                    juce::FloatVectorOperations::clear (P.trackR.data(), n);
                    any = true;
                }
                juce::FloatVectorOperations::add (P.trackL.data() + (a - p), s.ch (0) + (a - it->t), (int) (b - a));
                juce::FloatVectorOperations::add (P.trackR.data() + (a - p), s.ch (1) + (a - it->t), (int) (b - a));
            }
            if (any)
                for (const auto& r : P.role[(size_t) Role::Cues])
                    route (dest, nOut, off, P.trackL.data(), P.trackR.data(), P.cueVolume, P.cueVolume, r, n);
        }
    }

    void renderTail (Prepared& T, int64 from, int len, int nOut)
    {
        float* tp[kMaxOuts];
        for (int ch = 0; ch < nOut; ++ch)
        {
            tp[ch] = cur->tail.data() + (size_t) ch * (size_t) cur->declick;
            juce::FloatVectorOperations::clear (tp[ch], len);
        }
        renderMix (T, from, len, tp, juce::jmin (nOut, T.numOut), 0, true);
    }

    /** `len` samples at `at`: the first `have` (the new sound) fade in, the tail (the sound before the jump) fades
        out on top. */
    void applyFade (float* const* outs, int nOut, int at, int len, int have, bool hasTail)
    {
        if (len <= 0) return;
        const float step = 1.0f / (float) len;
        for (int ch = 0; ch < nOut; ++ch)
        {
            float* d = outs[ch] + at;
            const float* t = cur->tail.data() + (size_t) ch * (size_t) cur->declick;
            for (int i = 0; i < juce::jmin (len, have); ++i) d[i] *= ((float) i + 0.5f) * step;
            if (hasTail)
                for (int i = 0; i < len; ++i) d[i] += t[i] * (1.0f - ((float) i + 0.5f) * step);
        }
    }

    //--- MIDI
    static void addMidi (juce::MidiBuffer& b, const MidiEv& e, int at)
    {
        const juce::uint8 d[3] = { e.st, e.d1, e.d2 };
        b.addEvent (d, (e.st & 0xf0) == 0xc0 ? 2 : 3, at);
    }

    void clearHeld()
    {
        for (auto& t : held) for (auto& h : t) h.reset();
        anyHeld = false;
    }

    void flushHeld (Prepared& P, juce::MidiBuffer& hedron, int at)
    {
        if (chaseOff.on)
        {
            hedron.addEvent (juce::MidiMessage::noteOff (chaseOff.ch, chaseOff.pitch), at);
            chaseOff.on = false;
        }
        if (! anyHeld) return;
        for (size_t i = 0; i < P.midi.size() && i < (size_t) kMaxMidi; ++i)
            for (int ch = 0; ch < 16; ++ch)
            {
                auto& h = held[i][ch];
                if (h.none()) continue;
                for (int n = 0; n < 128; ++n)
                    if (h[(size_t) n]) (P.midi[i].hedron ? hedron : P.midi[i].buf).addEvent (juce::MidiMessage::noteOff (ch + 1, n), at);
            }
        clearHeld();
    }

    /** A new set while playing: notes that sound on in the new one stay, the others end. */
    void carryHeld (Prepared& old, Prepared& P, int64 p, juce::MidiBuffer& hedron)
    {
        if (! anyHeld) return;
        std::bitset<128> now[kMaxMidi][16];
        bool any = false;
        for (size_t i = 0; i < old.midi.size() && i < (size_t) kMaxMidi; ++i)
        {
            int j = -1;
            for (size_t x = 0; x < P.midi.size() && x < (size_t) kMaxMidi; ++x)
                if (P.midi[x].track == old.midi[i].track && P.midi[x].hedron == old.midi[i].hedron) { j = (int) x; break; }
            for (int ch = 0; ch < 16; ++ch)
            {
                if (held[i][ch].none()) continue;
                for (int n = 0; n < 128; ++n)
                {
                    if (! held[i][ch][(size_t) n]) continue;
                    bool sounding = false;
                    if (j >= 0)
                        for (const auto& note : P.midi[(size_t) j].notes)
                        {
                            if (note.on >= p) break;
                            if (note.off > p && note.ch == ch && note.pitch == n) { sounding = true; break; }
                        }
                    if (sounding) { now[j][ch].set ((size_t) n); any = true; }
                    else if (old.midi[i].hedron) hedron.addEvent (juce::MidiMessage::noteOff (ch + 1, n), 0);
                    else if (j >= 0) P.midi[(size_t) j].buf.addEvent (juce::MidiMessage::noteOff (ch + 1, n), 0);
                }
            }
        }
        for (int i = 0; i < kMaxMidi; ++i) for (int ch = 0; ch < 16; ++ch) held[i][ch] = now[i][ch];
        anyHeld = any;
    }

    /** On play and after a jump: put the lights in the part and song they'd be in, and the MIDI devices on their
        last program. */
    void chase (Prepared& P, int64 p, juce::MidiBuffer& hedron, int at, bool devicesOnly = false)
    {
        const int firstPadNote = firstPad.load();
        auto before = [] (const MidiEv& e, int64 t) { return e.t < t; };
        for (size_t i = 0; i < P.midi.size(); ++i)
        {
            auto& m = P.midi[i];
            if (m.hedron)
            {
                if (devicesOnly) continue;
                auto cc = std::lower_bound (m.ccs.begin(), m.ccs.end(), p, before);
                if (cc != m.ccs.begin()) addMidi (hedron, *(cc - 1), at);
                // the last part note of the song the place is in: in a song's count-in the last note before the
                // place is the song before's last part, and after the new song's song select it would put the
                // lights into the new song's part of that number. There the song select alone is right (part 1).
                int64 songFrom = std::numeric_limits<int64>::min();
                {
                    auto r = std::upper_bound (P.regionStarts.begin(), P.regionStarts.end(), p - m.shift);
                    if (r != P.regionStarts.begin()) songFrom = *(r - 1) - P.songSnap;
                }
                auto n = std::lower_bound (m.notes.begin(), m.notes.end(), p, [] (const PNote& x, int64 t) { return x.on < t; });
                while (n != m.notes.begin())
                {
                    --n;
                    if (n->pitch >= firstPadNote) continue;
                    if (n->on - m.shift < songFrom) break;
                    chased.store (true, std::memory_order_relaxed);
                    hedron.addEvent (juce::MidiMessage::noteOn (n->ch + 1, n->pitch, (juce::uint8) n->vel), at);
                    if (n->off > p && i < (size_t) kMaxMidi) { held[i][n->ch].set (n->pitch); anyHeld = true; }   // its own end comes
                    else chaseOff = { true, n->ch + 1, n->pitch, P.chaseNote };
                    break;
                }
            }
            else
            {
                auto pc = std::lower_bound (m.pcs.begin(), m.pcs.end(), p, before);
                const MidiEv* last[16] = {};
                int found = 0;
                while (pc != m.pcs.begin() && found < 16)
                {
                    --pc;
                    auto& slot = last[pc->st & 0x0f];
                    if (slot == nullptr) { slot = &*pc; ++found; }
                }
                for (int k = 0; k < found; ++k)   // oldest first
                {
                    int bestCh = -1;
                    for (int ch = 0; ch < 16; ++ch)
                        if (last[ch] != nullptr && (bestCh < 0 || last[ch] < last[bestCh])) bestCh = ch;
                    addMidi (m.buf, *last[bestCh], at);
                    last[bestCh] = nullptr;
                }
                // then every controller's last value (the Helix's snapshot, expression pedals), oldest first;
                // not the channel mode messages (120-127), and not a press (a footswitch: resent, it toggles again)
                auto cc = std::lower_bound (m.ccs.begin(), m.ccs.end(), p, before);
                const MidiEv* lastCC[kMaxChaseCCs];
                std::bitset<128> seen[16];
                int n = 0;
                while (cc != m.ccs.begin() && n < m.distinctCCs && n < kMaxChaseCCs)
                {
                    --cc;
                    if (cc->d1 >= 120 || seen[cc->st & 0x0f][cc->d1] || m.pressCC[cc->st & 0x0f][cc->d1]) continue;
                    seen[cc->st & 0x0f].set (cc->d1);
                    lastCC[n++] = &*cc;
                }
                while (n > 0) addMidi (m.buf, *lastCC[--n], at);
            }
        }
    }

    /** lightsUntil: the lights' events from this place of the timeline on aren't sent (a song that waits for PLAY
        starts there; with the lights' lead its song select and first part would go out before the stop). */
    void midiEvents (Prepared& P, int64 p, int n, juce::MidiBuffer& hedron, int at, int64 lightsUntil)
    {
        for (size_t i = 0; i < P.midi.size(); ++i)
        {
            auto& m = P.midi[i];
            auto it = std::lower_bound (m.ev.begin(), m.ev.end(), p, [] (const MidiEv& e, int64 t) { return e.t < t; });
            for (; it != m.ev.end() && it->t < p + n; ++it)
            {
                if (m.hedron && m.shift < 0 && it->t - m.shift >= lightsUntil) continue;
                addMidi (m.hedron ? hedron : m.buf, *it, at + (int) (it->t - p));
                if (i >= (size_t) kMaxMidi) continue;
                const int kind = it->st & 0xf0;
                if (kind == 0x90) { held[i][it->st & 0x0f].set (it->d1); anyHeld = true; }
                else if (kind == 0x80) held[i][it->st & 0x0f].reset (it->d1);
            }
        }
        if (chaseOff.on)
        {
            if (chaseOff.left < n)
            {
                hedron.addEvent (juce::MidiMessage::noteOff (chaseOff.ch, chaseOff.pitch), at + (int) chaseOff.left);
                chaseOff.on = false;
            }
            else chaseOff.left -= n;
        }
    }

    /** Playing starts at p (play, a jump, a loop wrap): clips that are already running there fade in over 10 ms;
        ones that start at p or later, the click and the cues keep their first sample as it is. */
    void enter (Prepared& P, int64 p)
    {
        gateOpen = false; gateMissed = false; gateWaited = 0;
        P.forClips (p, 1, [p] (PClip& c) { if (c.start < p) c.fade = 0.0f; });
    }

    int64 lB0 (const Prepared& P) const { return (int64) std::llround (loopEnd * P.sr); }

    /** From `offset` in the block on, the set is at posS, playing or not (a span for the recorder). */
    void note (int offset, const Prepared& P)
    {
        const Span sp { offset, (double) posS / P.sr, isPlaying };
        if (numSpans > 0)
        {
            auto& last = spans[numSpans - 1];
            if (last.offset >= offset) { last = sp; last.offset = juce::jmin (last.offset, offset); return; }
            // the same place running on: no new span
            const double ran = last.playing ? (double) (offset - last.offset) / P.sr : 0.0;
            if (last.playing == sp.playing && std::abs (last.seconds + ran - sp.seconds) < 0.5 / P.sr) return;
        }
        if (numSpans < kMaxSpans) spans[numSpans++] = sp;
    }

    //--- one block (at most the prepared block size)
    void block (float* const* outs, int nOut, int base, int n, Prepared* old, juce::MidiBuffer& hedron)
    {
        auto& P = *cur;
        const int64 oldPos = posS;
        const bool wasPlaying = isPlaying;
        if (old != nullptr && std::abs (old->sr - P.sr) > 1.0e-9) posS = (int64) std::llround ((double) posS / old->sr * P.sr);

        Pending c;
        if (cmdLock.tryEnter()) { c = pending; pending = {}; cmdLock.exit(); }
        if (c.hasLoop) { loopStart = c.ls; loopEnd = c.le; loopOn = c.lon; }
        bool jumped = false, started = false, stopped = false;
        if (c.hasSeek) { posS = juce::jmax ((int64) 0, (int64) std::llround (c.seekTo * P.sr)); jumped = true; }
        if (c.transport == 1 && ! isPlaying) { isPlaying = true; started = true; }
        if (c.transport == 0 && isPlaying) { isPlaying = false; stopped = true; }
        // the end of the set: stop there (a loop or a jump back goes on playing)
        if (isPlaying && ! started && ! jumped && P.end > 0 && posS >= P.end && ! (loopOn && lB0 (P) > posS))
        {
            isPlaying = false;
            stopped = true;
            owner.playing.store (false);
        }

        // MIDI: end what sounds, then the chase
        if (wasPlaying && (jumped || stopped)) flushHeld (P, hedron, base);
        else if (wasPlaying && old != nullptr) carryHeld (*old, P, posS, hedron);
        else if (old != nullptr) clearHeld();
        if (isPlaying && (started || jumped)) { chase (P, posS, hedron, base); resendAsked.store (false, std::memory_order_relaxed); }
        // HELIX AGAIN: what the MIDI devices would have at this place (standing still: with what starts right here)
        else if (resendAsked.load (std::memory_order_relaxed) && resendAsked.exchange (false)) chase (P, posS + (isPlaying ? 0 : 1), hedron, base, true);

        // the sound before a jump, a stop or a new set, faded out over the first samples
        int xfade = 0;
        bool hasTail = false;
        if (wasPlaying && (old != nullptr || jumped || stopped))
        {
            auto& T = old != nullptr ? *old : P;
            xfade = juce::jmin (n, P.declick, T.declick);
            renderTail (T, oldPos, xfade, nOut);
            hasTail = true;
        }
        else if (wasPlaying && carryTail >= 0)
        {
            xfade = juce::jmin (n, P.declick);
            renderTail (P, carryTail, xfade, nOut);
            hasTail = true;
        }
        else if (waitTail >= 0 && ! isPlaying)
        {
            // it stopped for a song that waits on the last sample of the block before: its sound fades out here
            xfade = juce::jmin (n, P.declick);
            onsetLimit = waitTail;
            renderTail (P, waitTail, xfade, nOut);
            onsetLimit = std::numeric_limits<int64>::max();
            hasTail = true;
        }
        carryTail = -1;
        waitTail = -1;
        const bool swapOnly = hasTail && old != nullptr && ! jumped && ! stopped;   // the same place in a new set: a true crossfade
        if (started || jumped) enter (P, posS);
        note (base, P);

        if (isPlaying || jumped || stopped) owner.pos.store ((double) posS / P.sr);
        headNow.playing = isPlaying;
        headNow.seconds = (double) posS / P.sr + (isPlaying ? P.lead : 0.0);
        headNow.qn = P.tempo.timeToQN (headNow.seconds);
        headNow.bpm = P.tempo.bpmAt (headNow.seconds);
        P.tempo.timeSigAt (headNow.seconds, headNow.num, headNow.den);

        const bool offline = nonRealtime.load();
        const int64 lA = (int64) std::llround (loopStart * P.sr), lB = (int64) std::llround (loopEnd * P.sr);
        int done = 0;
        bool fadePending = xfade > 0;
        while (isPlaying && done < n)
        {
            int seg = n - done;
            const bool wrap = loopOn && lB - lA >= 64 && posS < lB && posS + seg >= lB;
            if (wrap) seg = (int) (lB - posS);
            // the next song waits for PLAY: up to its start, then stop there (not inside a loop that is running)
            int64 waitAt = std::numeric_limits<int64>::max();
            if (! (loopOn && lB - lA >= 64 && posS < lB))
                if (auto w = std::upper_bound (P.waits.begin(), P.waits.end(), posS); w != P.waits.end()) waitAt = *w;
            // a song that's left out tonight starts here: on to the next one that is played (to wait there or to play on)
            const Prepared::Skip* skip = nullptr;
            if (! (loopOn && lB - lA >= 64 && posS < lB))
                if (auto k = std::upper_bound (P.skips.begin(), P.skips.end(), posS, [] (int64 p, const Prepared::Skip& x) { return p < x.from; });
                    k != P.skips.end() && k->from <= waitAt && k->from - posS <= (int64) seg)
                    skip = &*k;
            if (skip != nullptr) waitAt = skip->from;
            const bool waitHere = waitAt - posS <= (int64) seg;
            if (waitHere) seg = (int) (waitAt - posS);
            if (offline) ensureInline (P, posS, seg + P.lookahead);
            renderMix (P, posS, seg, outs, nOut, base + done, false);
            midiEvents (P, posS, seg, hedron, base + done, waitAt);
            if (fadePending) { applyFade (outs, nOut, base + done, xfade, swapOnly && done == 0 ? seg : 0, hasTail); fadePending = false; }
            posS += seg;
            done += seg;
            if (skip != nullptr && ! skip->stop && skip->to >= 0)
            {
                // the song before goes on: playing jumps to the next song of tonight, as a jump by hand would
                const int64 from = posS;
                xfade = juce::jmin (n - done, P.declick);
                if (xfade > 0) { onsetLimit = from; renderTail (P, from, xfade, nOut); onsetLimit = std::numeric_limits<int64>::max(); hasTail = true; fadePending = true; }
                else carryTail = from;
                posS = skip->to;
                const int at = base + juce::jmin (done, n - 1);
                flushHeld (P, hedron, at);
                chase (P, posS, hedron, at);
                enter (P, posS);
                note (base + done, P);
                continue;
            }
            if (waitHere)
            {
                isPlaying = false;
                // (a song left out: the set stands at the next one that is played, ready for PLAY)
                const int64 standAt = skip != nullptr && skip->to >= 0 ? skip->to : posS;
                // (in this order: whoever sees that it stopped also sees where, and that it was a wait; AppHost::settle)
                // A song jump made while this block ran (it is carried out with the next block): the set stands at
                // the jump's target, not at the wait. The jump stored the position itself; it isn't overwritten.
                {
                    // what the lights do now: what the song that is over says
                    SongEnd end = SongEnd::Between;
                    if (skip != nullptr) end = skip->end;
                    else if (auto w = std::lower_bound (P.waits.begin(), P.waits.end(), waitAt); w != P.waits.end() && *w == waitAt)
                        end = P.waitEnds[(size_t) (w - P.waits.begin())];
                    waitEnd.store ((int) end);
                }
                if (owner.onWaitStopForTest) owner.onWaitStopForTest();
                double jumpTo = -1.0;
                if (cmdLock.tryEnter()) { if (pending.hasSeek) jumpTo = pending.seekTo; cmdLock.exit(); }
                owner.pos.store (jumpTo >= 0.0 ? jumpTo : (double) standAt / P.sr);
                waitStops.fetch_add (1);
                owner.playing.store (false);
                flushHeld (P, hedron, base + juce::jmin (done, n - 1));
                // what was sounding fades out; the next song's first click and cue don't start
                xfade = juce::jmin (n - done, P.declick);
                if (xfade > 0)
                {
                    onsetLimit = posS;
                    renderTail (P, posS, xfade, nOut);
                    onsetLimit = std::numeric_limits<int64>::max();
                    hasTail = true;
                    fadePending = true;
                }
                else waitTail = posS;
                headNow.playing = false;
                posS = standAt;
                note (base + done, P);
                break;
            }
            if (wrap)
            {
                xfade = juce::jmin (n - done, P.declick);
                if (xfade > 0) { renderTail (P, lB, xfade, nOut); hasTail = true; fadePending = true; }
                else carryTail = lB;
                posS = lA;
                const int at = base + juce::jmin (done, n - 1);
                flushHeld (P, hedron, at);
                chase (P, posS, hedron, at);
                enter (P, posS);
                note (base + done, P);
            }
        }
        if (fadePending && hasTail) applyFade (outs, nOut, base + done, xfade, 0, true);   // stopped: only the tail
        heard.store ((double) posS / P.sr, std::memory_order_relaxed);

        pads (P, old, outs, nOut, base, n);
    }

    void pads (Prepared& P, Prepared* old, float* const* outs, int nOut, int base, int n)
    {
        bool any = false;
        for (int vi = 0; vi < kMaxPads * 2; ++vi)
        {
            const int i = vi % kMaxPads;
            auto& v = voices[vi];
            const auto* smp = i < (int) P.pads.size() ? P.pads[(size_t) i].s.get() : nullptr;
            if (v.active && v.s != smp) v.active = false;   // the set changed under it
            if (vi < kMaxPads && padCmd[i].load (std::memory_order_relaxed) != 0)
            {
                const int cmd = padCmd[i].exchange (0);
                if ((cmd & 1) != 0 && smp != nullptr)
                {
                    if (v.active && ! v.releasing && ! P.pads[(size_t) i].hold) { v.releasing = true; v.rel = 0; }
                    else
                    {
                        // started again while it sounds (a hold pad's second note-on without a note-off between,
                        // or a pad hit again while it fades): the old sound fades out under the new one
                        if (v.active)
                        {
                            auto& old = voices[kMaxPads + i];
                            if (! old.active) { old = v; if (! old.releasing) { old.releasing = true; old.rel = 0; } }
                        }
                        v = { true, false, 0, 0, smp };
                    }
                }
                if ((cmd & 2) != 0 && v.active && ! v.releasing) { v.releasing = true; v.rel = 0; }
            }
            if (! v.active) continue;
            if (! any)
            {
                juce::FloatVectorOperations::clear (P.padL.data(), n);
                juce::FloatVectorOperations::clear (P.padR.data(), n);
                any = true;
            }
            const float g = P.pads[(size_t) i].gain;
            const float* a = smp->ch (0);
            const float* b = smp->ch (1);
            for (int j = 0; j < n; ++j)
            {
                if (v.pos >= smp->length) { v.active = false; break; }
                float gg = g;
                if (v.releasing)
                {
                    if (v.rel >= P.declick) { v.active = false; break; }
                    gg *= 1.0f - (float) v.rel++ / (float) P.declick;
                }
                P.padL[(size_t) j] += a[v.pos] * gg;
                P.padR[(size_t) j] += b[v.pos] * gg;
                ++v.pos;
            }
        }
        juce::uint64 sounding = 0;
        for (int i = 0; i < kMaxPads; ++i) if (voices[i].active) sounding |= juce::uint64 (1) << i;
        padsSounding.store (sounding, std::memory_order_relaxed);
        if (! any) return;
        if (old != nullptr)   // maybe a new layout: from the old outputs to the new ones without a click
        {
            const int x = juce::jmin (n, P.declick);
            for (int side = 0; side < 2; ++side)
            {
                float* bus = (side == 0 ? P.padL : P.padR).data();
                for (int j = 0; j < x; ++j)
                {
                    const float up = ((float) j + 0.5f) / (float) x;
                    P.padT[(size_t) j] = bus[j] * (1.0f - up);
                    bus[j] *= up;
                }
                for (const auto& r : old->role[(size_t) Role::Samples])
                    if (r.mono) addTo (outs, nOut, r.ch, base, P.padT.data(), r.gain * 0.5f, x);
                    else addTo (outs, nOut, r.ch + side, base, P.padT.data(), r.gain, x);
            }
        }
        for (const auto& r : P.role[(size_t) Role::Samples]) route (outs, nOut, base, P.padL.data(), P.padR.data(), 1.0f, 1.0f, r, n);
    }

    void process (float* const* outputs, int numOutputs, int numSamples, juce::MidiBuffer& hedron,
                  const std::function<void (int, const juce::MidiBuffer&)>& trackMidi)
    {
        epoch.fetch_add (1);
        for (int c = 0; c < numOutputs; ++c) juce::FloatVectorOperations::clear (outputs[c], numSamples);
        hedron.clear();
        chased.store (false, std::memory_order_relaxed);
        numSpans = 0;

        Box* oldBox = nullptr;
        Prepared* old = nullptr;
        const int w = garbageW.load();
        const bool room = (w + 1) % 32 != garbageR.load();
        if (room)
            if (auto* b = next.exchange (nullptr))
            {
                oldBox = curBox;
                old = cur;
                curBox = b;
                cur = b->get();
            }

        if (cur != nullptr && numSamples > 0)
        {
            auto& P = *cur;
            for (auto& m : P.midi) m.buf.clear();
            const int nOut = juce::jmin (numOutputs, P.numOut, kMaxOuts);
            for (int done = 0; done < numSamples;)
            {
                const int n = juce::jmin (numSamples - done, P.maxBlock);
                block (outputs, nOut, done, n, done == 0 ? old : nullptr, hedron);
                done += n;
            }
            for (auto& m : P.midi)
                if (! m.hedron && ! m.buf.isEmpty() && trackMidi) trackMidi (m.track, m.buf);

            // Volume (all outputs): the whole set's sound, before the engine's limiter; a change glides over the block
            const float want = P.outputVolume, from = volumeNow < 0.0f ? want : volumeNow;
            if (std::abs (want - 1.0f) > 1.0e-6f || std::abs (from - 1.0f) > 1.0e-6f)
            {
                if (std::abs (want - from) < 1.0e-6f)
                    for (int c = 0; c < nOut; ++c) juce::FloatVectorOperations::multiply (outputs[c], want, numSamples);
                else
                    for (int c = 0; c < nOut; ++c)
                        for (int i = 0; i < numSamples; ++i)
                            outputs[c][i] *= from + (want - from) * (float) (i + 1) / (float) numSamples;
            }
            volumeNow = want;

            peakOuts.store (nOut, std::memory_order_relaxed);
            for (int c = 0; c < nOut; ++c)
            {
                const auto r = juce::FloatVectorOperations::findMinAndMax (outputs[c], numSamples);
                const float pk = juce::jmax (-r.getStart(), r.getEnd());
                if (pk > peaks[c].load (std::memory_order_relaxed)) peaks[c].store (pk, std::memory_order_relaxed);
            }
        }

        if (oldBox != nullptr)
        {
            garbage[w] = oldBox;
            garbageW.store ((w + 1) % 32);
        }
        epoch.fetch_add (1);
    }
};

//==============================================================================
AppPlayer::AppPlayer() : impl (std::make_unique<Impl> (*this)) { impl->startLoader(); }
AppPlayer::~AppPlayer() { impl->stopLoader(); }

void AppPlayer::setSet (const ShowSet& s)
{
    std::lock_guard<std::mutex> l (impl->buildLock);
    impl->set = s;
    impl->rebuild();
}

void AppPlayer::setLayout (const OutputLayout& o)
{
    std::lock_guard<std::mutex> l (impl->buildLock);
    impl->layout = o;
    impl->rebuild();
}

void AppPlayer::setVoiceFolder (const juce::File& f)
{
    std::lock_guard<std::mutex> l (impl->buildLock);
    if (impl->voiceFolder == f) return;
    impl->voiceFolder = f;
    impl->rebuild();
}

void AppPlayer::prepare (double sampleRate, int maxBlockSize, int numOutputChannels)
{
    std::lock_guard<std::mutex> l (impl->buildLock);
    impl->sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    impl->maxBlock = juce::jmax (1, maxBlockSize);
    impl->numOut = juce::jmax (0, numOutputChannels);
    impl->rebuild();
}

void AppPlayer::setFirstPadNote (int pitch) { impl->firstPad.store (pitch); }

void AppPlayer::setLightsLead (double seconds)
{
    std::lock_guard<std::mutex> l (impl->buildLock);
    seconds = juce::jlimit (0.0, 1.0, seconds);
    if (std::abs (impl->lightsLead - seconds) < 1.0e-6) return;
    impl->lightsLead = seconds;
    impl->rebuild();
}
void AppPlayer::setNonRealtime (bool b) { impl->nonRealtime.store (b); impl->changed(); }
bool AppPlayer::loaded() const { return impl->loadedGen.load() == impl->gen.load(); }

void AppPlayer::process (float* const* outputs, int numOutputs, int numSamples, juce::MidiBuffer& hedronMidi,
                         const std::function<void (int, const juce::MidiBuffer&)>& trackMidi)
{
    impl->process (outputs, numOutputs, numSamples, hedronMidi, trackMidi);
}

void AppPlayer::play()
{
    double start = 0.0;
    {
        const juce::SpinLock::ScopedLockType l (impl->cmdLock);
        impl->pending.transport = 1;
        if (! playing.load() && ! impl->paused) impl->playStartSec = pos.load();
        impl->paused = false;
        start = impl->playStartSec;
    }
    impl->playStartPub.store (start);
    playing.store (true);
}

void AppPlayer::stop()
{
    double start = 0.0;
    {
        const juce::SpinLock::ScopedLockType l (impl->cmdLock);
        impl->pending.transport = 0;
        impl->pending.hasSeek = true;
        impl->pending.seekTo = start = impl->playStartSec;
        impl->paused = false;
    }
    playing.store (false);
    pos.store (start);
    impl->changed();
}

void AppPlayer::pause()
{
    {
        const juce::SpinLock::ScopedLockType l (impl->cmdLock);
        impl->pending.transport = 0;
        if (playing.load()) impl->paused = true;
    }
    playing.store (false);
}

void AppPlayer::seek (double s)
{
    s = std::max (0.0, s);
    {
        const juce::SpinLock::ScopedLockType l (impl->cmdLock);
        impl->pending.hasSeek = true;
        impl->pending.seekTo = s;
        impl->playStartSec = s;
        impl->paused = false;
    }
    impl->playStartPub.store (s);
    pos.store (s);
    impl->changed();
}

void AppPlayer::setLoop (double start, double end, bool on)
{
    {
        const juce::SpinLock::ScopedLockType l (impl->cmdLock);
        impl->pending.hasLoop = true;
        impl->pending.ls = start;
        impl->pending.le = end;
        impl->pending.lon = on && end > start;
    }
    impl->loopStartPub.store (start);
    impl->loopOnPub.store (on && end > start);
    impl->changed();
}

void AppPlayer::resendMidi() { impl->resendAsked.store (true); }
int AppPlayer::waitStops() const { return impl->waitStops.load(); }
SongEnd AppPlayer::lastWaitEnd() const { return (SongEnd) impl->waitEnd.load(); }
bool AppPlayer::chasedInLastBlock() const { return impl->chased.load (std::memory_order_relaxed); }

void AppPlayer::triggerSample (int pad) { if (juce::isPositiveAndBelow (pad, kMaxPads)) impl->padCmd[pad].fetch_or (1); }
bool AppPlayer::sampleSounding (int pad) const { return juce::isPositiveAndBelow (pad, kMaxPads) && ((impl->padsSounding.load() >> pad) & 1) != 0; }
void AppPlayer::stopSample (int pad)    { if (juce::isPositiveAndBelow (pad, kMaxPads)) impl->padCmd[pad].fetch_or (2); }

std::vector<double> AppPlayer::songStarts() const
{
    std::lock_guard<std::mutex> l (impl->latestLock);
    return impl->latest != nullptr ? impl->latest->songStarts : std::vector<double>();
}

AppPlayer::Preload AppPlayer::preload() const
{
    std::lock_guard<std::mutex> l (impl->latestLock);
    return impl->latest != nullptr ? Preload { impl->latest->preloadSeconds, impl->latest->preloadMB } : Preload {};
}

AppPlayer::Head AppPlayer::head() const { return impl->headNow; }

int AppPlayer::lastSpans (Span* out, int max) const
{
    const int n = juce::jmin (max, impl->numSpans);
    for (int i = 0; i < n; ++i) out[i] = impl->spans[i];
    if (n == 0 && max > 0) { out[0] = { 0, pos.load(), false }; return 1; }
    return n;
}

std::vector<float> AppPlayer::takePeaks()
{
    std::vector<float> out ((size_t) juce::jlimit (0, kMaxOuts, impl->peakOuts.load()));
    for (size_t i = 0; i < out.size(); ++i) out[i] = impl->peaks[i].exchange (0.0f);
    return out;
}

} // namespace sl
