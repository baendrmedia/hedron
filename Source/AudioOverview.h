#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <functional>
#include <memory>

namespace sl
{

/** A sound file at a glance, for the Timeline's audio lanes: its loudest sample in every short block (both channels),
    and where its sound first gets clearly audible. */
struct AudioOverview
{
    double sampleRate = 0.0;
    double lengthSeconds = 0.0;
    int blockSize = 480;                       // samples per peak (10 ms at 48 kHz)
    std::vector<float> peaks;                  // 0..1 per block
    double firstSound = -1.0;                  // file seconds (-1: nothing audible in it)
    /** The loudest sample between two file times (0 outside the file). */
    float peakBetween (double fromSeconds, double toSeconds) const;
};

/** What counts as sound: a sample above -40 dBFS (a noise floor at -60 dB is silence). */
constexpr float kFirstSoundLevel = 0.01f;
/** A little room kept before the first sound, so its attack isn't cut (seconds). */
constexpr double kFirstSoundRoom = 0.010;

/** Reads a whole file into an overview; stop() is asked now and then (a background job that's no longer wanted).
    False when the file can't be read. */
bool makeAudioOverview (const juce::File&, AudioOverview&, const std::function<bool()>& stop = {});

/** Where the sound first gets clearly audible, from `fromSeconds` into the file on (file seconds), reading only as far
    as that (at most `lookSeconds`). -1 when there's none in that stretch or the file can't be read. */
double firstSoundAt (const juce::File&, double fromSeconds = 0.0, double lookSeconds = 600.0);

/** How much silence a file (from `fromSeconds`) starts with, less the room before the sound: 0 when it starts with its
    sound (or has none, or can't be read). File seconds. */
double leadingSilence (const juce::File&, double fromSeconds = 0.0);

/** The overviews the timeline draws, made one at a time in the background and kept while the app runs. get() starts
    the job and answers nullptr until it's done; then the listeners hear about it (message thread). */
class AudioOverviews : public juce::ChangeBroadcaster
{
public:
    static AudioOverviews& instance();
    std::shared_ptr<const AudioOverview> get (const juce::File&);
    ~AudioOverviews() override;

private:
    AudioOverviews();
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace sl
