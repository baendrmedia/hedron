#pragma once

#include "Model.h"
#include <atomic>
#include <optional>

namespace sl
{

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
void applyWorkLight (const Show&, DmxFrame&);

class Engine
{
public:
    Engine() { for (auto& s : flashSpeed) s.store (1.0f); }

    struct Clock
    {
        double dtSeconds = 0.0;
        std::optional<double> hostPpq;   // set while the host transport is playing
        std::optional<double> hostBpm;
    };

    void requestPreset (int index)            { if (juce::isPositiveAndBelow (index, kAllPresets)) requested.store (index); }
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
        for (int i = 0; i < kNumFlashes; ++i) releaseLeft[(size_t) i] = s.release[(size_t) i];
    }

    /** Snaps the effect clock to the nearest beat on the next frame (called on a tap). */
    void syncToBeat()                         { syncRequested.store (true); }
    int getActivePreset() const               { return active.load(); }
    double getBpm() const                     { return bpm.load(); }
    double getBeat() const                    { return beatPos.load(); }

    void compute (const Show& show, const ChannelMask& intensityMask,
                  float master, bool blackout, const Clock& clock, DmxFrame& out);

    /** Value of one channel effect wave, 0..1. */
    static float wave (FxShape shape, double position, int channel);

private:
    std::atomic<int> requested { 0 };
    std::atomic<int> active { 0 };
    std::atomic<double> bpm { 120.0 };
    std::atomic<double> beatPos { 0.0 };
    std::atomic<bool> syncRequested { false };
    static constexpr uint64_t bit (int i)     { return (uint64_t) 1 << i; }
    std::atomic<uint64_t> flashMask { 0 };
    static_assert (kNumFlashes <= 64, "flash pads live in a 64-bit mask");

    float channelValue (const Preset&, int channel, float speed = 1.0f) const;   // value + per-channel effect (speed: x faster)
    std::atomic<float> lookSpeed { 1.0f };
    std::array<std::atomic<float>, kNumFlashes> flashSpeed {};
    double fadeElapsedBeats = 0.0, fadeLengthBeats = 0.0;

    double beat = 0.0;
    double fadeElapsedMs = 0.0, fadeLengthMs = 0.0;
    bool started = false;

    uint64_t prevFlashMask = 0;
    std::array<double, kNumFlashes> releaseLeft {};   // beats left of a fading flash

    std::array<float, kChannels> fadeFrom {};
    std::array<float, kChannels> work {};
    std::array<float, kChannels> lastPreMaster {};
};

} // namespace sl
