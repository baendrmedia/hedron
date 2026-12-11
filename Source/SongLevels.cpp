#include "SongLevels.h"
#include "AudioOverview.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace sl::app
{

std::vector<SongTrackLevel> songTrackLevels (const ShowSet& set, int song)
{
    std::vector<SongTrackLevel> out;
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return out;
    for (size_t t = 0; t < set.tracks.size(); ++t)
    {
        const auto& tr = set.tracks[t];
        if (tr.kind != SetTrack::Kind::Audio) continue;
        SongTrackLevel l;
        l.track = (int) t;
        for (const auto& c : tr.clips)
            if (songOwning (songs, c.position) == song)
            {
                if (l.clips == 0) l.gain = c.gain;
                ++l.clips;
            }
        if (l.clips > 0) out.push_back (l);
    }
    return out;
}

bool setSongTrackLevel (ShowSet& set, int song, int track, float gain)
{
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size()) || ! juce::isPositiveAndBelow (track, (int) set.tracks.size())) return false;
    gain = juce::jlimit (0.0f, kMaxSongGain, gain);
    auto& tr = set.tracks[(size_t) track];
    float first = -1.0f;
    for (const auto& c : tr.clips) if (songOwning (songs, c.position) == song) { first = c.gain; break; }
    if (first < 0.0f) return false;
    for (auto& c : tr.clips)
        if (songOwning (songs, c.position) == song)
            c.gain = first > 1.0e-6f ? juce::jlimit (0.0f, kMaxSongGain, c.gain * gain / first) : gain;
    return true;
}

bool countsForLoudness (Role r)
{
    return r == Role::Song || r == Role::Samples || r == Role::Other || r == Role::Original;
}

namespace
{
/** A biquad (direct form I), one per channel. */
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    double run (double x)
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return y;
    }
};

/** BS.1770's K-weighting at any sample rate: a high shelf (+4 dB around 1.5 kHz) and a high-pass (about 38 Hz). */
void kWeighting (double fs, Biquad& shelf, Biquad& hp)
{
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / fs);
        const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (juce::MathConstants<double>::pi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        hp.b0 = 1.0 / a0; hp.b1 = -2.0 / a0; hp.b2 = 1.0 / a0;
        hp.a1 = 2.0 * (K * K - 1.0) / a0;
        hp.a2 = (1.0 - K / Q + K * K) / a0;
    }
}

/** One clip's 400 ms blocks of K-weighted mean square (both channels summed, as BS.1770 does for stereo), its gain in. */
std::vector<double> clipBlocks (const ShowSet& set, const AudioClip& c, juce::AudioFormatManager& formats)
{
    std::vector<double> blocks;
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (set.resolve (c.file)));
    if (reader == nullptr || reader->sampleRate <= 0.0) return blocks;
    const double fs = reader->sampleRate;
    const int channels = juce::jlimit (1, 2, (int) reader->numChannels);
    const auto start = (juce::int64) std::max (0.0, c.offset * fs);
    // (a looped clip plays on from its file's start)
    const auto played = (juce::int64) (c.length * c.rate * fs);
    const auto length = c.loop ? played : std::min (played, reader->lengthInSamples - start);
    if (length <= 0) return blocks;
    std::array<Biquad, 2> shelf, hp;
    for (int ch = 0; ch < 2; ++ch) kWeighting (fs, shelf[(size_t) ch], hp[(size_t) ch]);
    const int block = juce::roundToInt (fs * 0.4);
    juce::AudioBuffer<float> buf (channels, block);
    const double g2 = (double) c.gain * (double) c.gain;
    for (juce::int64 pos = 0; pos + block <= length; pos += block)
    {
        readLooped (*reader, buf, block, start + pos, c.loop);
        double sum = 0.0;
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* x = buf.getReadPointer (ch);
            double s = 0.0;
            for (int i = 0; i < block; ++i)
            {
                const double y = hp[(size_t) ch].run (shelf[(size_t) ch].run ((double) x[i]));
                s += y * y;
            }
            sum += s / block;
        }
        if (channels == 1) sum *= 2.0;   // (a mono file plays on both sides)
        blocks.push_back (sum * g2);
    }
    return blocks;
}

double lufsOf (double meanSquare) { return -0.691 + 10.0 * std::log10 (meanSquare); }
}

double songLoudness (const ShowSet& set, int song)
{
    const double none = -std::numeric_limits<double>::infinity();
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return none;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    // the song's sound as the audience hears it: each clip's blocks, added up where they play together
    std::vector<double> mix;
    const double start = songs[(size_t) song].start;
    for (const auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Audio || t.muted || ! countsForLoudness (t.role)) continue;
        for (const auto& c : t.clips)
        {
            if (c.muted || songOwning (songs, c.position) != song) continue;
            const auto blocks = clipBlocks (set, c, formats);
            const auto first = (size_t) std::max (0.0, std::round ((c.position - start) / 0.4));
            if (mix.size() < first + blocks.size()) mix.resize (first + blocks.size(), 0.0);
            const double vol = (double) t.volume * (double) t.volume;
            for (size_t i = 0; i < blocks.size(); ++i) mix[first + i] += blocks[i] * vol;
        }
    }
    // the gates: blocks above -70 LUFS, then those within 10 LU of their mean
    std::vector<double> loud;
    for (double b : mix) if (b > 0.0 && lufsOf (b) > -70.0) loud.push_back (b);
    if (loud.empty()) return none;
    double mean = 0.0;
    for (double b : loud) mean += b;
    mean /= (double) loud.size();
    const double gate = lufsOf (mean) - 10.0;
    double sum = 0.0;
    int n = 0;
    for (double b : loud) if (lufsOf (b) > gate) { sum += b; ++n; }
    return n > 0 ? lufsOf (sum / n) : none;
}

double loudnessChange (double loudness, double target)
{
    if (! std::isfinite (loudness) || ! std::isfinite (target)) return 0.0;
    return target - loudness;
}

double changeSongLoudness (ShowSet& set, int song, double db)
{
    const float factor = (float) std::pow (10.0, db / 20.0);
    double made = db;
    for (const auto& l : songTrackLevels (set, song))
    {
        if (! countsForLoudness (set.tracks[(size_t) l.track].role)) continue;
        const float want = l.gain * factor;
        if (want > kMaxSongGain && l.gain > 1.0e-6f) made = std::min (made, 20.0 * std::log10 ((double) kMaxSongGain / (double) l.gain));
    }
    const float apply = (float) std::pow (10.0, made / 20.0);
    for (const auto& l : songTrackLevels (set, song))
        if (countsForLoudness (set.tracks[(size_t) l.track].role)) setSongTrackLevel (set, song, l.track, l.gain * apply);
    return made;
}

double targetLoudness (const std::vector<double>& otherSongs)
{
    std::vector<double> known;
    for (double v : otherSongs) if (std::isfinite (v)) known.push_back (v);
    if (known.empty()) return -14.0;
    std::sort (known.begin(), known.end());
    const size_t n = known.size();
    return n % 2 == 1 ? known[n / 2] : 0.5 * (known[n / 2 - 1] + known[n / 2]);
}

} // namespace sl::app
