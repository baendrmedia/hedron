#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <functional>
#include <memory>
#include <vector>

namespace sl
{

/** A sound file as a spectrogram, for the Timeline's audio lanes: how loud each pitch range is, over time. Low notes at
    row 0 (40 Hz), high ones at the top (16 kHz), as far apart as on a piano (each row a step of the same interval). */
struct AudioSpectrum
{
    static constexpr int bands = 72;
    static constexpr double lowest = 40.0, highest = 16000.0;
    /** What's drawn as nothing, in dB below the loudest a file can be. */
    static constexpr double floorDb = -84.0;

    double secondsPerColumn = 0.02;
    int columns = 0;
    std::vector<juce::uint8> levels;         // columns * bands, 0 (floorDb and under) to 255
    // the same with eight columns as one (the loudest of them): for a whole song on the screen
    int coarseColumns = 0;
    std::vector<juce::uint8> coarse;

    juce::uint8 at (int column, int band) const { return levels[(size_t) column * bands + (size_t) band]; }
    double lengthSeconds = 0.0;
    /** One band's loudest level between two file times (0 outside the file; looped: the file again and again). */
    juce::uint8 loudestBetween (double fromSeconds, double toSeconds, int band, bool looped = false) const;
    /** The band a frequency falls into (0 to bands - 1). */
    static int bandOf (double hz);
};

/** Reads a whole file into a spectrogram (both channels as one); stop() is asked now and then. False when it can't be
    read, or when it was stopped. */
bool makeAudioSpectrum (const juce::File&, AudioSpectrum&, const std::function<bool()>& stop = {});

/** The spectrograms the timeline draws, made one at a time in the background and kept while the app runs (as
    AudioOverviews). get() starts the job and answers nullptr until it's done; then the listeners hear about it. */
class AudioSpectra : public juce::ChangeBroadcaster
{
public:
    static AudioSpectra& instance();
    std::shared_ptr<const AudioSpectrum> get (const juce::File&);
    /** Still making some? */
    bool busy() const;
    ~AudioSpectra() override;

private:
    AudioSpectra();
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace sl
