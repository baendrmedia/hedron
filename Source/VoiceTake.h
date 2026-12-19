#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <vector>

namespace sl
{

/** "Record the voice": the band's own voice for the spoken cues, all the song names in one take. The singer says them
    in the set's order with a pause between them; the take is cut at the pauses, and each piece goes to its song.

    How a take is cut: its level in 10 ms frames (the mic's offset and rumble filtered out); the room's noise is the
    quietest tenth of them. A sound is a stretch over a lower line (8 dB above the noise; dips under it shorter than
    0.1 s bridged) that gets over an upper one (14 dB above the noise, and at least -50 dBFS): two lines, so a word
    that dips in its middle isn't cut in two. Sounds shorter than 0.15 s are clicks or breaths: they don't count, not
    even as what keeps two words together. Sounds less than half a second apart are one word. Each piece keeps a
    little of the quiet before and after it, so the soft start and end of a word aren't cut off. */
struct VoiceCutOptions
{
    double minPause = 0.5;                     // seconds under the lower line that end a word
    double minWord = 0.15;                     // shorter pieces don't count
    double preRoll = 0.04, postRoll = 0.12;    // kept before and after a piece, seconds
    float onAboveNoise = 14.0f, offAboveNoise = 8.0f;   // dB over the noise
    float minOn = -50.0f;                      // a word is never quieter than this, dBFS
};

struct VoiceCut
{
    juce::int64 start = 0, end = 0;            // samples of the take
    double seconds (double sampleRate) const { return (double) (end - start) / sampleRate; }
};

/** A take as it comes in (from the mic, a block at a time) and where it is cut. Message thread. */
class VoiceSplitter
{
public:
    explicit VoiceSplitter (double sampleRate = 48000.0, VoiceCutOptions = {});
    void add (const float* samples, int n);
    void clear();

    /** The pieces so far. finished: the take is over, so a word still going at the end is a piece too; while
        recording it isn't one until its pause has come. */
    std::vector<VoiceCut> cuts (bool finished) const;
    /** Something is being said right now (it has been quiet for less than 0.15 s since a sound). */
    bool speaking() const;
    /** How long it has been quiet at the end of the take, seconds (0 while something is said; the whole take when
        nothing was said yet). */
    double quietAtEnd() const;
    /** The loudest frame so far and the room's noise, dBFS. */
    float loudest() const;
    float noise() const;

    const std::vector<float>& audio() const { return take; }
    double sampleRate() const { return rate; }
    double seconds() const { return (double) take.size() / rate; }

private:
    double rate;
    VoiceCutOptions opts;
    int frameLen;
    std::vector<float> take;
    std::vector<float> frames;                 // dBFS per frame
    double frameSum = 0.0, hp = 0.0, hpIn = 0.0;
    int frameFill = 0;
    struct Lines { float on, off; bool any; };
    Lines lines() const;
    std::vector<std::pair<int, int>> sounds (int* tail) const;                                 // in frames: [first, last]
    std::vector<std::pair<int, int>> words (bool finished, int* openStart = nullptr) const;
};

/** A piece of a take as a voice file wants it: the offset taken away, the quiet at its ends trimmed (a little kept
    before and after the word), a short fade in and out, and as loud as -1 dBFS at its loudest. */
std::vector<float> cleanVoicePiece (const std::vector<float>& take, VoiceCut, double sampleRate);

/** Writes a mono 24-bit WAV (a temporary file first, then named). */
bool writeVoiceFile (const juce::File&, const std::vector<float>&, double sampleRate, juce::String& error);

} // namespace sl
