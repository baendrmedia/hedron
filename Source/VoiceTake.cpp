#include "VoiceTake.h"

#include <algorithm>
#include <cmath>

namespace sl
{

VoiceSplitter::VoiceSplitter (double sampleRate, VoiceCutOptions o)
    : rate (sampleRate > 0.0 ? sampleRate : 48000.0), opts (o), frameLen (juce::jmax (1, (int) std::lround (rate * 0.010)))
{
}

void VoiceSplitter::clear()
{
    take.clear();
    frames.clear();
    frameSum = 0.0;
    frameFill = 0;
    hp = hpIn = 0.0;
}

void VoiceSplitter::add (const float* samples, int n)
{
    if (samples == nullptr || n <= 0) return;
    take.insert (take.end(), samples, samples + n);
    for (int i = 0; i < n; ++i)
    {
        // the level without the mic's offset and rumble (a high-pass at about 40 Hz)
        const double x = samples[i];
        hp = x - hpIn + 0.995 * hp;
        hpIn = x;
        frameSum += hp * hp;
        if (++frameFill == frameLen)
        {
            frames.push_back ((float) (10.0 * std::log10 (frameSum / frameLen + 1.0e-12)));
            frameSum = 0.0;
            frameFill = 0;
        }
    }
}

float VoiceSplitter::loudest() const
{
    return frames.empty() ? -120.0f : *std::max_element (frames.begin(), frames.end());
}

float VoiceSplitter::noise() const
{
    if (frames.empty()) return -120.0f;
    auto sorted = frames;
    const auto at = sorted.begin() + (std::ptrdiff_t) (sorted.size() / 10);
    std::nth_element (sorted.begin(), at, sorted.end());
    return *at;
}

VoiceSplitter::Lines VoiceSplitter::lines() const
{
    const float room = noise();
    Lines l;
    l.on = juce::jmax (opts.minOn, room + opts.onAboveNoise);
    l.off = juce::jmax (room + opts.offAboveNoise, l.on - 10.0f);
    l.any = loudest() >= l.on;
    return l;
}

std::vector<std::pair<int, int>> VoiceSplitter::sounds (int* tail) const
{
    // stretches over the lower line (gaps under 0.1 s bridged: the stops inside a word) that get over the upper one
    std::vector<std::pair<int, int>> out;
    if (tail != nullptr) *tail = -1;
    const auto l = lines();
    if (! l.any) return out;
    const double frameSec = (double) frameLen / rate;
    const int bridge = juce::jmax (1, (int) std::lround (0.1 / frameSec));
    const int n = (int) frames.size();
    int i = 0;
    while (i < n)
    {
        if (frames[(size_t) i] < l.off) { ++i; continue; }
        const int first = i;
        int last = i;
        bool loud = false;
        for (int gap = 0; i < n; ++i)
        {
            if (frames[(size_t) i] >= l.off) { last = i; gap = 0; loud = loud || frames[(size_t) i] >= l.on; }
            else if (++gap > bridge) break;
        }
        if (i >= n && tail != nullptr) *tail = first;   // still going (or only just over) at the end
        if (loud) out.push_back ({ first, last });
    }
    return out;
}

std::vector<std::pair<int, int>> VoiceSplitter::words (bool finished, int* openStart) const
{
    std::vector<std::pair<int, int>> out;
    if (openStart != nullptr) *openStart = -1;
    const double frameSec = (double) frameLen / rate;
    const int pauseFrames = juce::jmax (1, (int) std::ceil (opts.minPause / frameSec));
    const int minFrames = juce::jmax (1, (int) std::ceil (opts.minWord / frameSec - 1.0e-9));
    int tail = -1;
    auto runs = sounds (&tail);
    const int n = (int) frames.size();
    // a sound still going at the end of a take that is being recorded may grow into a word: not judged yet
    std::pair<int, int> open { -1, -1 };
    if (! finished && tail >= 0 && ! runs.empty() && runs.back().first == tail) { open = runs.back(); runs.pop_back(); }
    // clicks and breaths (too short to be words) don't count, not even as what keeps two words together
    runs.erase (std::remove_if (runs.begin(), runs.end(), [minFrames] (const std::pair<int, int>& r) { return r.second - r.first + 1 < minFrames; }), runs.end());
    // sounds closer together than a pause are one word
    for (const auto& r : runs)
    {
        if (! out.empty() && r.first - out.back().second - 1 < pauseFrames) out.back().second = r.second;
        else out.push_back (r);
    }
    if (open.first >= 0 && ! out.empty() && open.first - out.back().second - 1 < pauseFrames) { open.first = out.back().first; out.pop_back(); }
    if (! finished && open.first < 0 && ! out.empty() && n - 1 - out.back().second < pauseFrames)
    {
        open = out.back();   // the last word hasn't had its pause yet
        out.pop_back();
    }
    if (open.first >= 0 && openStart != nullptr) *openStart = open.first;
    return out;
}

std::vector<VoiceCut> VoiceSplitter::cuts (bool finished) const
{
    const auto w = words (finished);
    std::vector<VoiceCut> out;
    const auto total = (juce::int64) take.size();
    const auto pre = (juce::int64) std::lround (opts.preRoll * rate), post = (juce::int64) std::lround (opts.postRoll * rate);
    for (size_t i = 0; i < w.size(); ++i)
    {
        VoiceCut c;
        c.start = (juce::int64) w[i].first * frameLen - pre;
        c.end = (juce::int64) (w[i].second + 1) * frameLen + post;
        // not into the word before or after
        const auto before = i > 0 ? (juce::int64) (w[i - 1].second + 1) * frameLen : (juce::int64) 0;
        const auto after = i + 1 < w.size() ? (juce::int64) w[i + 1].first * frameLen : total;
        c.start = juce::jlimit ((juce::int64) 0, total, juce::jmax (c.start, before));
        c.end = juce::jlimit (c.start, total, juce::jmin (c.end, after));
        if (c.end > c.start) out.push_back (c);
    }
    return out;
}

bool VoiceSplitter::speaking() const
{
    return quietAtEnd() < 0.15;
}

double VoiceSplitter::quietAtEnd() const
{
    // since the last sound that is (or may become) a word; a click doesn't break the quiet
    const double frameSec = (double) frameLen / rate;
    const int minFrames = juce::jmax (1, (int) std::ceil (opts.minWord / frameSec - 1.0e-9));
    int tail = -1;
    const auto runs = sounds (&tail);
    const auto l = lines();
    const int n = (int) frames.size();
    if (tail >= 0 && n > 0 && frames[(size_t) n - 1] >= l.off) return 0.0;
    for (auto it = runs.rbegin(); it != runs.rend(); ++it)
        if (it->second - it->first + 1 >= minFrames) return (n - 1 - it->second) * frameSec;
    return seconds();
}

//==============================================================================
std::vector<float> cleanVoicePiece (const std::vector<float>& take, VoiceCut cut, double sampleRate)
{
    const auto from = juce::jlimit ((juce::int64) 0, (juce::int64) take.size(), cut.start);
    const auto to = juce::jlimit (from, (juce::int64) take.size(), cut.end);
    std::vector<float> x (take.begin() + (std::ptrdiff_t) from, take.begin() + (std::ptrdiff_t) to);
    if (x.empty()) return x;
    // the mic's offset
    double mean = 0.0;
    for (float v : x) mean += v;
    mean /= (double) x.size();
    float peak = 0.0f;
    for (auto& v : x) { v -= (float) mean; peak = juce::jmax (peak, std::abs (v)); }
    if (peak <= 1.0e-6f) return {};
    // the quiet at both ends (a little kept: the soft start and end of the word)
    const float floor = peak * 0.02f;
    int first = 0, last = (int) x.size() - 1;
    while (first < last && std::abs (x[(size_t) first]) < floor) ++first;
    while (last > first && std::abs (x[(size_t) last]) < floor) --last;
    first = juce::jmax (0, first - (int) (0.02 * sampleRate));
    last = juce::jmin ((int) x.size() - 1, last + (int) (0.06 * sampleRate));
    std::vector<float> y (x.begin() + first, x.begin() + last + 1);
    // fades, and -1 dBFS at the loudest
    const int fadeIn = juce::jmin ((int) y.size() / 4, (int) (0.005 * sampleRate)), fadeOut = juce::jmin ((int) y.size() / 4, (int) (0.015 * sampleRate));
    const float gain = 0.891f / peak;
    for (int i = 0; i < (int) y.size(); ++i)
    {
        float g = gain;
        if (i < fadeIn) g *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) fadeIn);
        const int fromEnd = (int) y.size() - 1 - i;
        if (fromEnd < fadeOut) g *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) fromEnd / (float) fadeOut);
        y[(size_t) i] *= g;
    }
    return y;
}

bool writeVoiceFile (const juce::File& file, const std::vector<float>& samples, double sampleRate, juce::String& error)
{
    if (samples.empty()) { error = "nothing to write"; return false; }
    if (! file.getParentDirectory().createDirectory()) { error = "couldn't make the folder " + file.getParentDirectory().getFullPathName(); return false; }
    juce::TemporaryFile tmp (file);
    {
        std::unique_ptr<juce::OutputStream> out (tmp.getFile().createOutputStream().release());
        if (out == nullptr) { error = "couldn't write " + file.getFullPathName(); return false; }
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (sampleRate).withNumChannels (1).withBitsPerSample (24));
        if (w == nullptr) { error = "couldn't write a WAV at " + juce::String (sampleRate) + " Hz"; return false; }
        const float* ch[] = { samples.data() };
        if (! w->writeFromFloatArrays (ch, 1, (int) samples.size())) { error = "couldn't write " + file.getFullPathName(); return false; }
    }
    if (! tmp.overwriteTargetFileWithTemporary()) { error = "couldn't put " + file.getFileName() + " in place"; return false; }
    return true;
}

} // namespace sl
