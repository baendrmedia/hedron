#pragma once

#include "AppSet.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <memory>

namespace sl::app
{

/** A drum's sound in memory: two channels, at the rate it was made at. */
struct DrumSample
{
    juce::AudioBuffer<float> audio;
    double rate = 48000.0;
};

/** The sounds Hedron brings (made here, no files): 0 kick, 1 snare, 2 tom. */
std::shared_ptr<const DrumSample> builtInDrum (int sound);
const char* builtInDrumName (int sound);
constexpr int kBuiltInDrums = 3;
/** A sound file as a drum's sound (its first ten seconds); nullptr when it can't be read. */
std::shared_ptr<const DrumSample> readDrum (juce::AudioFormatManager&, const juce::File&);

/** How loud a hit is (linear): velocity 127 is 1. dynamics 1: as hard as it's hit, 0: every hit the same. */
float drumLoudness (int velocity, float dynamics);

/** Which drums a note from the trigger module plays. Not thread-safe: the caller's lock. */
class DrumMap
{
public:
    void set (const std::vector<DrumTrigger>&);
    /** The drums (bit n: drum n) this note belongs to. */
    juce::uint32 drumsOf (int channel, int note) const;
    /** The drums that sound for this hit: not the muted ones, not a hit that's too soft or the same hit once more. */
    juce::uint32 hit (int channel, int note, int velocity, double nowMs);
private:
    std::vector<DrumTrigger> drums;
    std::array<double, kMaxDrums> lastMs {};
    std::array<int, kMaxDrums> lastNote {};
};

/** A note for the drum plugin, somewhere in a block. */
struct PluginNote { int offset = 0; juce::uint8 status = 0, note = 0, velocity = 0; };

/** What plays the drums instead of Hedron's own sounds: the drum plugin. Audio thread; it must never wait longer than
    it's allowed to. */
class DrumEngine
{
public:
    virtual ~DrumEngine() = default;
    /** Starts a block; false: it isn't there (not loaded, crashed, still busy with the block before). */
    virtual bool begin (int samples, const PluginNote*, int count) = 0;
    /** The block's sound; waits for it until then (the hi-res millisecond counter); false: too late. */
    virtual bool finish (double untilMs) = 0;
    virtual int channels() const = 0;
    virtual const float* channel (int) const = 0;
};

/** Plays the drums: hits come in on a MIDI thread, the sound goes out in the audio callback. A hit plays exactly one
    block later, at the place in the block where it fell: an even feel, instead of up to a block early or late. */
class DrumPlayer
{
public:
    DrumPlayer();
    ~DrumPlayer();

    struct Drum
    {
        std::shared_ptr<const DrumSample> sample;
        float gain = 1.0f, dynamics = 1.0f;
        bool muted = false;
        std::array<TrackOutput, 4> outs {};
        int numOuts = 0;
        bool plugin = false;                   // the plugin plays it (the sample is the backup)
        int pluginNote = 36;
    };
    struct Outs { std::array<TrackOutput, 4> outs {}; int numOuts = 0; };
    struct Kit
    {
        std::array<Drum, kMaxDrums> drums;
        int count = 0;
        bool usesPlugin = false;
        float pluginGain = 1.0f;
        std::array<Outs, kPluginPairs> pluginOuts {};
    };

    /** The drum plugin, if there may be one (before any audio runs). */
    void setEngine (DrumEngine* e) { engine = e; }

    /** What the drums are from now on (message thread). Sounds that are playing play on. */
    void setKit (const Kit&);
    /** Lets go of kits nothing plays any more (message thread, now and then). */
    void collect();
    /** A hit (any thread, one at a time: the caller's lock). timeMs: when it came in, on the audio clock's scale. */
    void hit (int drum, int velocity, double timeMs);
    /** Audio thread: adds the drums to the outputs. blockStartMs: when this block starts. */
    void process (float* const* out, int numOut, int numSamples, double blockStartMs, double sampleRate);
    /** The same in two halves: begin() as soon as the block starts (the plugin then works while the set is played),
        render() adds the sound, waiting for the plugin until untilMs at most. */
    void begin (int numSamples, double blockStartMs, double sampleRate);
    void render (float* const* out, int numOut, int numSamples, double sampleRate, double untilMs);
    /** Everything stops (while no audio callback can run). */
    void reset();

    /** How many hits a drum has played so far, and how hard the last one was (for the dots). */
    int hitsPlayed (int drum) const { return juce::isPositiveAndBelow (drum, kMaxDrums) ? played[(size_t) drum].load() : 0; }
    /** Hits that Hedron's own sounds played because the plugin wasn't there. */
    int backupHits() const { return backups.load(); }
    /** The loudest the drums were on any output since startLoudest (tests). */
    float loudestSoFar() const { return loudest.load(); }
    void startLoudest() const { loudest.store (0.0f); }
    int lastVelocity (int drum) const { return juce::isPositiveAndBelow (drum, kMaxDrums) ? velocities[(size_t) drum].load() : 0; }
    /** Kits kept in memory (tests). */
    int kitsHeld() const { return (int) kits.size(); }

private:
    struct Held { Kit kit; std::atomic<int> voices { 0 }; };
    struct Voice
    {
        Held* held = nullptr;                  // nullptr: free
        const DrumSample* sample = nullptr;
        int drum = 0, wait = 0, numOuts = 0;   // wait: samples until it starts
        double pos = 0.0;
        float gain = 1.0f, release = 1.0f;     // release < 1: fading out
        bool releasing = false;
        juce::uint32 age = 0;
        std::array<TrackOutput, 4> outs {};
    };
    void start (Held&, int drum, int velocity, int offset);
    static void end (Voice&);

    static constexpr int kVoices = 48, kPerDrum = 8, kHits = 256;
    std::vector<std::unique_ptr<Held>> kits;   // message thread; the last one is the live one
    std::atomic<Held*> live { nullptr }, inUse { nullptr };   // inUse: the one the audio thread is working with
    std::array<Voice, kVoices> voices {};
    juce::uint32 ages = 0;
    struct Hit { double timeMs = 0.0; int drum = 0, velocity = 0; };
    DrumEngine* engine = nullptr;
    // the block being played (audio thread)
    Held* working = nullptr;
    bool askedEngine = false;
    static constexpr int kNotes = 48;
    std::array<PluginNote, kNotes> notes {};
    struct Waiting { int drum = 0, velocity = 0, offset = 0; };
    std::array<Waiting, kNotes> waiting {};
    int numNotes = 0, numWaiting = 0;
    struct Off { int note = -1, left = 0; };   // note-offs on their way to the plugin
    std::array<Off, 16> offs {};
    float gainNow = 1.0f;
    std::atomic<int> backups { 0 };
    mutable std::atomic<float> loudest { 0.0f };
    void note (int note, int velocity, int offset, double sampleRate);
    juce::AbstractFifo fifo { kHits };
    std::array<Hit, kHits> hits;
    std::array<std::atomic<int>, kMaxDrums> played {}, velocities {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumPlayer)
};

} // namespace sl::app
