#pragma once

#include "Model.h"
#include <atomic>

namespace sl
{

/** The lights while the set stands still between songs (the Hedron app): after a song that waits for PLAY, after
    STOP, before the first song. A layer over the show's look: it fades from what is on stage to the between-songs
    look (or to dark) and, on PLAY, back to the show. Where the moving heads point, a hazer's haze and fan stay as the
    show has them (nothing swings or sputters in the dark). In a plugin nothing ever switches it on: it lets the show
    through. */
class StandStill
{
public:
    enum class Mode : int { Show, Between, Dark };

    /** How long the lights take (seconds): to the between-songs look, to dark, back to the show on PLAY. */
    static constexpr float kBetweenFade = 2.5f;
    static constexpr float kDarkFade = 1.0f;
    static constexpr float kReleaseFade = 1.0f;
    /** The between-songs look: a warm front wash at this level (0..1), the back light low. */
    static constexpr float kFrontLevel = 0.45f;
    static constexpr float kBackLevel = 0.18f;

    /** What the lights go to now (any thread), with its own fade unless one is given. Setting the mode it is in
        already changes nothing (a fade under way goes on). */
    void set (Mode m, float fadeSeconds = -1.0f)
    {
        if (fadeSeconds < 0.0f) fadeSeconds = m == Mode::Between ? kBetweenFade : m == Mode::Dark ? kDarkFade : kReleaseFade;
        fade.store (fadeSeconds);
        mode.store ((int) m);
    }
    Mode wanted() const { return (Mode) mode.load(); }
    /** 0: the show alone, 1: the stand-still look alone (or dark), between: on its way. */
    float shownWeight() const { return weight.load(); }

    /** The between-songs look for the lights of this show, and which channels the layer leaves alone. Call it with the
        show locked, after the lights changed (not on the audio thread: it allocates). */
    void rebuild (const Show&);

    /** Over a look's channel values (before the pads, the house lights and the master): the stand-still look as far
        as its fade has come. Realtime safe; called where the engine computes, with the show locked. */
    void blend (std::array<float, kChannels>& work, double dtSeconds);

    /** The between-songs look as built for a show (values 0-255, effects none) and the channels it leaves alone
        (where heads point, haze). Pure. */
    static void buildBetweenLook (const Show&, std::array<uint8_t, kChannels>& values, ChannelMask& keep);

private:
    std::atomic<int> mode { (int) Mode::Show };
    std::atomic<float> fade { kReleaseFade };
    std::atomic<float> weight { 0.0f };
    int applied = (int) Mode::Show;          // the mode the fade below goes to
    double done = 1.0, length = 0.0;          // seconds into the fade, and its length
    std::array<uint8_t, kChannels> between {};
    ChannelMask keep {};
    std::array<float, kChannels> from {}, shown {};
    bool idle = true;                         // the show alone: nothing to blend
};

/** The Work light (the app's Stage mode): every light a clean white at `level` (0..1) so the band can see to change a
    string or tune; moving heads go dark where they point, strobes and hazers are left as the show has them. Writes
    over what the show computed. */
void applyWorkLight (const Show&, DmxFrame&, float level);

/** The venue's brightness limit (a place's: Rehearsal 35 %, Club 70 %, Full): every light's brightness (its dimmer,
    or the colours of one without a dimmer: the master's channels) scaled by `limit`, so the show's contrast stays. */
void applyBrightnessLimit (const ChannelMask& intensity, float limit, DmxFrame&);

} // namespace sl
