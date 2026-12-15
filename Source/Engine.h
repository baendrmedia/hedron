#pragma once

#include "Model.h"
#include <atomic>
#include <optional>

namespace sl
{

class StandStill;

/** Turns the active preset (values + effects), fades and the grand master into a DMX frame.
    Realtime safe: no allocation, no locks. The caller guarantees the Show isn't being changed
    while compute() runs. */
/** A house light: whatever the show does with its colour, it shows a warm white; only how bright follows the show.
    With a dimmer channel the dimmer stays as the show set it and the colours go to warm white; without one the
    brightness comes from its brightest colour channel and scales the warm white. Strobe, UV, colour wheel and
    program channels go to 0. channels: the fixture's values (0-255), in the type's order. */
void applyHouseLight (const FixtureType&, float* channels);

/** The rehearsal lights (the app's Stage mode, while the set is stopped): every light a full warm white so the band
    can see, an Ignition (by the light's or its type's name) a pure white; moving heads go dark where they point.
    Strobe, program, effect and other channels go to 0. Writes over what the show computed. */
void applyRehearsalLights (const Show&, DmxFrame&);
/** The same with the show's own choice (Show::rehearsalLook): that look, its effects `beat` beats in, or Hedron's own
    when there is none (or it is empty). */
void applyRehearsalLights (const Show&, DmxFrame&, double beat);

/** The show's brightness trims (Show::trims) on a frame of channel values (0-255 and up, kChannels long): each light's
    dimmer, or its colour without one, times the trim of its kind. Engine::compute does it after the looks, pads and
    house lights, before the master. */
void applyTrims (const Show&, float* frame);

class Engine
{
public:
    Engine() { for (auto& s : flashSpeed) s.store (1.0f); }

    struct Clock
    {
        double dtSeconds = 0.0;
        std::optional<double> hostPpq;   // set while the host transport is playing
        std::optional<double> hostBpm;
        /** Where the song is playing (the DAW's timeline, seconds), -1 when it isn't. */
        double songSeconds = -1.0;
        /** Where the part playing now starts and ends (the next part change, or the song's end) in that timeline, -1
            when not known. With them a part's fade out and ramp follow the song; without, a ramp goes by beats. */
        double partStart = -1.0, partEnd = -1.0;
    };

    /** A library look, not a song part (no part fades). */
    void requestPreset (int index)
    {
        if (! juce::isPositiveAndBelow (index, kAllPresets)) return;
        reqSong.store (-1); reqPart.store (-1);
        requested.store (index);
        reqGen.fetch_add (1);
    }
    /** A song's part: its look, with the part's own fade in, fade out and ramp (Show::songs[song].parts[part]). */
    void requestPart (int song, int part, int preset)
    {
        if (! juce::isPositiveAndBelow (preset, kAllPresets)) return;
        reqSong.store (song); reqPart.store (part);
        requested.store (preset);
        reqGen.fetch_add (1);
    }
    /** The setlist changed under the part that's on (songs moved, parts removed): the same part, at its new place (no
        new fade). -1: no part. */
    void repointPart (int song, int part)     { reqSong.store (song); reqPart.store (part); }
    /** The part's brightness right now (its ramp and fade out, 1 = none), for the display. */
    float getPartLevel() const                { return partLevelNow.load(); }
    /** The song that's on: looks and pads that take a song's colours play in its palette (Show::lookToPlay). A song
        with other colours than the one before fades in like a new look. */
    void setSong (int s)                      { song.store (s); }
    /** Flash pads: which ones are on right now (bit i = flash i). */
    void setFlash (int i, bool on)
    {
        if (! juce::isPositiveAndBelow (i, kNumFlashes)) return;
        if (on) flashMask.fetch_or (bit (i)); else flashMask.fetch_and (~bit (i));
    }
    void toggleFlash (int i)                  { if (juce::isPositiveAndBelow (i, kNumFlashes)) flashMask.fetch_xor (bit (i)); }
    /** Effect speed (1 = the look's own) of the part's look, and of each flash pad's look while it's on. */
    void setLookSpeed (float s)               { lookSpeed.store (juce::jlimit (0.1f, 8.0f, s)); }
    void setFlashSpeed (int i, float s)       { if (juce::isPositiveAndBelow (i, kNumFlashes)) flashSpeed[(size_t) i].store (juce::jlimit (0.1f, 8.0f, s)); }
    float getLookSpeed() const                { return lookSpeed.load(); }
    bool isFlashOn (int i) const              { return juce::isPositiveAndBelow (i, kNumFlashes) && (flashMask.load() & bit (i)) != 0; }
    uint64_t getFlashMask() const             { return flashMask.load(); }
    void releaseAllFlashes()                  { flashMask.store (0); }

    /** The pads at one moment: which are on, and how much of each fade-out is left (beats). Read and set where
        compute() runs (the engine lock held). */
    struct FlashState { uint64_t mask = 0; std::array<float, kNumFlashes> release {}; };
    FlashState getFlashState() const
    {
        FlashState s;
        s.mask = flashMask.load();
        for (int i = 0; i < kNumFlashes; ++i) s.release[(size_t) i] = (float) releaseLeft[(size_t) i];
        return s;
    }
    /** Back to an earlier moment when the host stops there: the pads that were on then are let go (their fade-outs
        start), fade-outs already going carry on from where they were. */
    void restoreStoppedAt (const FlashState& s)
    {
        flashMask.store (0);
        prevFlashMask = s.mask;
        for (int i = 0; i < kNumFlashes; ++i)
        {
            releaseLeft[(size_t) i] = s.release[(size_t) i];
            if ((s.mask & bit (i)) != 0) flashWeight[(size_t) i] = 1.0f;   // (let go from full, as it was on)
        }
    }

    /** Snaps the effect clock to the nearest beat on the next frame (called on a tap). */
    void syncToBeat()                         { syncRequested.store (true); }
    int getActivePreset() const               { return active.load(); }
    double getBpm() const                     { return bpm.load(); }
    double getBeat() const                    { return beatPos.load(); }

    void compute (const Show& show, const ChannelMask& intensityMask,
                  float master, bool blackout, const Clock& clock, DmxFrame& out);

    /** The lights between songs (the app): a layer over the look, under the pads and the master. Set once, before
        the first compute(); it lives as long as the engine. */
    void setStandStill (StandStill* s)       { standStill = s; }

    /** Value of one channel effect wave, 0..1. */
    static float wave (FxShape shape, double position, int channel);

    /** The strobe limits, for every look and pad (factory, My looks, made ones): an effect that flashes (square,
        pulse, random, fade-then-off) never runs faster than kMaxStrobeHz flashes a second (a faster one is slowed
        to that, at any tempo), and one that flashes faster than kStrobeHz (a strobe) holds steady at its average
        brightness once it has gone on for kMaxStrobeSeconds: after that many seconds in the same look, or of the
        same pad press. The next look or press strobes again. */
    static constexpr double kMaxStrobeHz = 8.0;
    static constexpr double kStrobeHz = 4.0;
    static constexpr double kMaxStrobeSeconds = 8.0;
    /** The show's choice (Show::strobeLimit), taken at each compute(). */
    bool strobeLimitOn = false;
    /** Does an effect flash (on and off, rather than fade)? */
    static bool flashes (FxShape);

private:
    std::atomic<int> requested { 0 };
    std::atomic<int> reqSong { -1 }, reqPart { -1 };
    std::atomic<uint32_t> reqGen { 0 };
    uint32_t seenGen = 0;
    int partSong = -1, partIndex = -1;                // the part on now (-1: a library look)
    double partBeats = 0.0;                           // beats since it came on
    std::atomic<float> partLevelNow { 1.0f };
    static const SongPart* partOf (const Show&, int song, int part);
    /** Its ramp and fade out at this moment (1 = full). */
    float partLevel (const SongPart&, const Clock&, double tempo) const;
    std::atomic<int> active { 0 };
    std::atomic<int> song { -1 };
    int activeColours = -1;                           // the palette looks the active look plays with (-1: none)
    bool activeInColours = false;                     // the active look is one of them (not the library's own)
    std::atomic<double> bpm { 120.0 };
    std::atomic<double> beatPos { 0.0 };
    std::atomic<bool> syncRequested { false };
    static constexpr uint64_t bit (int i)     { return (uint64_t) 1 << i; }
    std::atomic<uint64_t> flashMask { 0 };
    static_assert (kNumFlashes <= 64, "flash pads live in a 64-bit mask");

    // value + per-channel effect (speed: x faster); strobeSeconds: how long the look or pad has been on (the strobe limit)
    float channelValue (const Preset&, int channel, float speed = 1.0f, double strobeSeconds = 0.0) const;
    double lookSeconds = 0.0;                         // how long the look has been on
    std::array<double, kNumFlashes> flashSeconds {};  // how long each pad has been held (or fading out)
    std::atomic<float> lookSpeed { 1.0f };
    std::array<std::atomic<float>, kNumFlashes> flashSpeed {};
    double fadeElapsedBeats = 0.0, fadeLengthBeats = 0.0;

    double beat = 0.0;
    double fadeElapsedMs = 0.0, fadeLengthMs = 0.0;
    bool started = false;

    uint64_t prevFlashMask = 0;
    std::array<double, kNumFlashes> releaseLeft {};   // beats left of a fading flash
    std::array<double, kNumFlashes> attackDone {};    // beats of a pad's fade in done
    std::array<float, kNumFlashes> flashWeight {};    // how much of each pad was on last frame (0..1)

    std::array<float, kChannels> fadeFrom {};
    std::array<bool, kChannels> moveInBlack {};       // this fade: the channel goes to the new look at once (its light is dark)
    std::array<float, kChannels> work {};
    std::array<float, kChannels> lastPreMaster {};
    StandStill* standStill = nullptr;
};

} // namespace sl
