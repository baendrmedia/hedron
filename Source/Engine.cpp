#include "Engine.h"
#include "StandStill.h"

namespace sl
{

static inline float hash01 (int64_t cycle, int channel)
{
    auto h = (uint32_t) (cycle * 0x9E3779B1ll) ^ ((uint32_t) channel * 0x85EBCA77u);
    h ^= h >> 15; h *= 0x2C1B3C6Du;
    h ^= h >> 12; h *= 0x297A2D39u;
    h ^= h >> 15;
    return (float) (h & 0xFFFFFF) / (float) 0xFFFFFF;
}

float Engine::wave (FxShape shape, double position, int channel)
{
    const double cyc = std::floor (position);
    const float ph = (float) (position - cyc);

    switch (shape)
    {
        case FxShape::Sine:         return 0.5f - 0.5f * std::cos (ph * juce::MathConstants<float>::twoPi);
        case FxShape::Triangle:     return ph < 0.5f ? ph * 2.0f : 2.0f - ph * 2.0f;
        case FxShape::SawUp:        return ph;
        case FxShape::SawDown:      return 1.0f - ph;
        case FxShape::Square:       return ph < 0.5f ? 1.0f : 0.0f;
        case FxShape::FadeHalf:     return ph < 0.5f ? 1.0f - ph * 2.0f : 0.0f;
        case FxShape::Pulse:        return ph < 0.12f ? 1.0f : 0.0f;
        case FxShape::Random:       return hash01 ((int64_t) cyc, channel);
        case FxShape::SmoothRandom:
        {
            auto a = hash01 ((int64_t) cyc, channel);
            auto b = hash01 ((int64_t) cyc + 1, channel);
            auto t = ph * ph * (3.0f - 2.0f * ph);
            return a + (b - a) * t;
        }
        case FxShape::None:
        case FxShape::NumShapes:
        default:                    return 0.0f;
    }
}

bool Engine::flashes (FxShape s)
{
    return s == FxShape::Square || s == FxShape::Pulse || s == FxShape::Random || s == FxShape::FadeHalf;
}

float Engine::channelValue (const Preset& p, int c, float speed, double strobeSeconds) const
{
    float v = (float) p.values[(size_t) c];
    const auto& fx = p.fx[(size_t) c];
    if (fx.shape != FxShape::None)
    {
        double cycle = juce::jmax (1.0 / 64.0, (double) fx.rate / juce::jmax (0.1, (double) speed));   // beats
        if (strobeLimitOn && flashes (fx.shape))
        {
            // the strobe limits: never more than 8 flashes a second; a strobe holds steady after a while
            const double beatsPerSecond = juce::jmax (1.0e-3, bpm.load() / 60.0);
            cycle = juce::jmax (cycle, beatsPerSecond / kMaxStrobeHz);
            if (cycle < beatsPerSecond / kStrobeHz && strobeSeconds > kMaxStrobeSeconds)
            {
                const float mean = fx.shape == FxShape::Pulse ? 0.12f : fx.shape == FxShape::FadeHalf ? 0.25f : 0.5f;
                return v + ((float) fx.high - v) * mean;
            }
        }
        const double pos = beat / cycle + (double) fx.phase;
        v += ((float) fx.high - v) * wave (fx.shape, pos, c);
    }
    return v;
}

void applyHouseLight (const FixtureType& type, float* ch)
{
    const int n = type.numChannels();
    bool hasDimmer = false, hasWhite = false;
    float level = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const auto k = type.channels[(size_t) i];
        hasDimmer |= k == ChannelKind::Dimmer;
        hasWhite |= k == ChannelKind::White;
        if (k == ChannelKind::Red || k == ChannelKind::Green || k == ChannelKind::Blue || k == ChannelKind::White || k == ChannelKind::Amber)
            level = std::max (level, ch[i] / 255.0f);
    }
    if (hasDimmer) level = 1.0f;   // the dimmer does the brightness
    // a warm white: with a white channel the colours only warm it up, without one they make it
    for (int i = 0; i < n; ++i)
    {
        float full = -1.0f;
        switch (type.channels[(size_t) i])
        {
            case ChannelKind::Red:    full = hasWhite ? 120.0f : 255.0f; break;
            case ChannelKind::Green:  full = hasWhite ? 50.0f : 160.0f; break;
            case ChannelKind::Blue:   full = hasWhite ? 0.0f : 70.0f; break;
            case ChannelKind::White:  full = 255.0f; break;
            case ChannelKind::Amber:  full = hasWhite ? 120.0f : 180.0f; break;
            case ChannelKind::UV:
            case ChannelKind::Strobe:
            case ChannelKind::ColorWheel:
            case ChannelKind::Program:
                ch[i] = 0.0f;
                break;
            default: break;
        }
        if (full >= 0.0f) ch[i] = full * level;
    }
}

void applyRehearsalLights (const Show& show, DmxFrame& out)
{
    for (const auto& fix : show.fixtures)
    {
        const auto* type = show.typeOf (fix);
        const int first = fix.firstChannel();
        if (type == nullptr || first < 0 || first + type->numChannels() > kChannels) continue;
        const int n = type->numChannels();
        bool head = false;
        for (int i = 0; i < n; ++i)
        {
            const auto k = type->channels[(size_t) i];
            head |= k == ChannelKind::Pan || k == ChannelKind::Tilt;
        }
        if (head)
        {
            // where it points stays; only its light goes
            for (int i = 0; i < n; ++i)
                if (type->channels[(size_t) i] == ChannelKind::Dimmer || type->channels[(size_t) i] == ChannelKind::Strobe)
                    out[(size_t) (first + i)] = 0;
            continue;
        }
        const bool pure = fix.name.containsIgnoreCase ("ignition") || type->name.containsIgnoreCase ("ignition");
        float ch[64] = {};
        const int m = juce::jmin (n, 64);
        for (int i = 0; i < m; ++i)
        {
            switch (type->channels[(size_t) i])
            {
                case ChannelKind::Dimmer: case ChannelKind::Red: case ChannelKind::Green: case ChannelKind::Blue:
                case ChannelKind::White:
                    ch[i] = 255.0f; break;
                default: ch[i] = 0.0f; break;   // strobe, program, speed, amber, UV, haze ... off
            }
        }
        if (! pure) applyHouseLight (*type, ch);
        for (int i = 0; i < m; ++i) out[(size_t) (first + i)] = (uint8_t) juce::jlimit (0, 255, juce::roundToInt (ch[i]));
    }
}

void applyRehearsalLights (const Show& show, DmxFrame& out, double beat)
{
    const int look = show.rehearsalLook;
    if (! juce::isPositiveAndBelow (look, (int) show.presets.size()) || show.presets[(size_t) look].isEmpty())
    {
        applyRehearsalLights (show, out);
        return;
    }
    // the look as it is, with its effects running (as lookFrame, LookPreview.h): every channel, the heads where it aims them
    const auto& p = show.presets[(size_t) look];
    for (int c = 0; c < kChannels; ++c)
    {
        float v = (float) p.values[(size_t) c];
        const auto& fx = p.fx[(size_t) c];
        if (fx.shape != FxShape::None)
        {
            const double cycle = juce::jmax (1.0 / 64.0, (double) fx.rate);
            v += ((float) fx.high - v) * Engine::wave (fx.shape, beat / cycle + (double) fx.phase, c);
        }
        out[(size_t) c] = (uint8_t) juce::jlimit (0, 255, juce::roundToInt (v));
    }
}

void applyTrims (const Show& show, float* frame)
{
    if (isNeutral (show.trims)) return;
    for (const auto& fix : show.fixtures)
    {
        const auto* type = show.typeOf (fix);
        const int first = fix.firstChannel();
        if (type == nullptr || first < 0 || first + type->numChannels() > kChannels) continue;
        const auto role = effectiveRole (fix, type);
        applyTrim (*type, show.trims[(size_t) role], frame + first);
    }
}

const SongPart* Engine::partOf (const Show& show, int song, int part)
{
    if (! juce::isPositiveAndBelow (song, (int) show.songs.size())) return nullptr;
    const auto& parts = show.songs[(size_t) song].parts;
    return juce::isPositiveAndBelow (part, (int) parts.size()) ? &parts[(size_t) part] : nullptr;
}

float Engine::partLevel (const SongPart& part, const Clock& clock, double tempo) const
{
    if (! part.ramps() && part.fadeOutBeats <= 0.0f) return 1.0f;
    const bool placed = clock.songSeconds >= 0.0 && clock.partStart >= 0.0 && clock.partEnd > clock.partStart
                        && clock.songSeconds >= clock.partStart - 0.05 && clock.songSeconds <= clock.partEnd + 0.05;
    float level = 1.0f;
    if (part.ramps())
    {
        // over the part as it lies in the song; not known (played live): over 8 bars from when it came on
        const double t = placed ? (clock.songSeconds - clock.partStart) / (clock.partEnd - clock.partStart)
                                : partBeats / (double) SongPart::kRampBeatsUnknown;
        level = part.rampFrom + (part.rampTo - part.rampFrom) * (float) juce::jlimit (0.0, 1.0, t);
    }
    if (part.fadeOutBeats > 0.0f && placed)
    {
        const double beatsLeft = (clock.partEnd - clock.songSeconds) * juce::jmax (1.0, tempo) / 60.0;
        if (beatsLeft < (double) part.fadeOutBeats)
            level *= (float) juce::jlimit (0.0, 1.0, beatsLeft / (double) part.fadeOutBeats);
    }
    return juce::jlimit (0.0f, 1.0f, level);
}

void Engine::compute (const Show& show, const ChannelMask& intensityMask,
                      float master, bool blackout, const Clock& clock, DmxFrame& out)
{
    strobeLimitOn = show.strobeLimit;

    // --- tempo and beat position
    const bool useHost = show.midiIn.followHost;
    const double tempo = useHost && clock.hostBpm.has_value() && *clock.hostBpm > 1.0 ? *clock.hostBpm
                                                                                     : (double) show.midiIn.freeBpm;
    if (useHost && clock.hostPpq.has_value())
        beat = *clock.hostPpq;
    else
    {
        beat += clock.dtSeconds * tempo / 60.0;
        if (syncRequested.exchange (false))
            beat = std::round (beat);   // a tap lands on a beat
    }

    bpm.store (tempo);
    beatPos.store (beat);

    // --- look (and part) changes start a crossfade from whatever is on stage right now
    const int req = requested.load();
    const int songNow = song.load();
    // a part set to its look's own colours plays it without the song's palette
    const SongPart* wantPart = partOf (show, reqSong.load(), reqPart.load());
    const int colourSong = wantPart != nullptr && wantPart->ownColours ? -1 : songNow;
    const int colours = show.paletteLooksFor (colourSong);
    const auto& next = show.lookToPlay (req, colourSong);
    const bool nextInColours = &next != &show.presets[(size_t) req];   // the look in the song's palette
    const uint32_t gen = reqGen.load();
    // a new look, or the same look in other colours (a song with another palette: Show::lookToPlay)
    const bool lookChanged = req != active.load() || ! started || (colours != activeColours && (nextInColours || activeInColours));
    const bool partChanged = gen != seenGen;
    seenGen = gen;
    const SongPart* oldPart = partOf (show, partSong, partIndex);
    bool restart = lookChanged;
    if (partChanged)
    {
        const int newSong = reqSong.load(), newPartIndex = reqPart.load();
        const SongPart* newPart = partOf (show, newSong, newPartIndex);
        // the same look in another part: a new fade only when the brightness changes with the part (a fade out or a
        // ramp before or after), so a show without those runs as it always did
        if (! restart && started)
            restart = (oldPart != nullptr && (oldPart->fadeOutBeats > 0.0f || oldPart->ramps()))
                      || (newPart != nullptr && newPart->ramps());
        partSong = newSong;
        partIndex = newPartIndex;
        partBeats = 0.0;
    }
    else
    {
        partSong = reqSong.load();   // repointed (the setlist changed under it)
        partIndex = reqPart.load();
    }
    const SongPart* curPart = partOf (show, partSong, partIndex);

    if (restart)
    {
        fadeFrom = lastPreMaster;
        fadeElapsedMs = 0.0;
        fadeElapsedBeats = 0.0;
        // the part's own fade in when it has one, else the look's
        const float beats = curPart != nullptr && curPart->ownFade ? curPart->fadeBeats : next.fadeBeats;
        const float ms = curPart != nullptr && curPart->ownFade ? curPart->fadeMs : next.fadeMs;
        fadeLengthBeats = started ? (double) beats : 0.0;
        fadeLengthMs = started && beats <= 0.0f ? (double) ms : 0.0;

        // move in black: a light that's dark as the fade starts takes the new look's colour, position, gobo ... at
        // once, only its brightness fades (no colour smear coming up from black, no heads swinging into place lit)
        moveInBlack.fill (false);
        if (started)
            for (const auto& fix : show.fixtures)
            {
                const auto* type = show.typeOf (fix);
                const int first = fix.firstChannel();
                if (type == nullptr || first < 0 || first + type->numChannels() > kChannels) continue;
                bool hasIntensity = false, dark = true;
                for (int i = 0; i < type->numChannels(); ++i)
                    if (intensityMask[(size_t) (first + i)])
                    {
                        hasIntensity = true;
                        dark = dark && fadeFrom[(size_t) (first + i)] < 0.5f;
                    }
                if (! hasIntensity || ! dark) continue;
                for (int i = 0; i < type->numChannels(); ++i)
                    if (! intensityMask[(size_t) (first + i)]) moveInBlack[(size_t) (first + i)] = true;
            }

        if (lookChanged)
        {
            active.store (req);
            lookSeconds = 0.0;
        }
        started = true;
    }
    activeColours = colours;
    activeInColours = nextInColours;
    lookSeconds += clock.dtSeconds;

    fadeElapsedMs += clock.dtSeconds * 1000.0;
    fadeElapsedBeats += clock.dtSeconds * tempo / 60.0;   // follows tempo changes during the fade
    float fadeT = 1.0f;
    if (fadeLengthBeats > 0.0)
        fadeT = (float) juce::jlimit (0.0, 1.0, fadeElapsedBeats / fadeLengthBeats);
    else if (fadeLengthMs > 0.0)
        fadeT = (float) juce::jlimit (0.0, 1.0, fadeElapsedMs / fadeLengthMs);

    // the part's ramp and fade out: its brightness (the look's, under the flash pads)
    const float level = curPart != nullptr ? partLevel (*curPart, clock, tempo) : 1.0f;
    partBeats += clock.dtSeconds * tempo / 60.0;
    partLevelNow.store (level);

    const auto& p = show.lookToPlay (active.load(), colourSong);
    const float gm = blackout ? 0.0f : juce::jlimit (0.0f, 1.0f, master);

    for (int c = 0; c < kChannels; ++c)
    {
        float v = channelValue (p, c, lookSpeed.load(), lookSeconds);
        if (level < 1.0f && intensityMask[(size_t) c])
            v *= level;

        if (fadeT < 1.0f && ! moveInBlack[(size_t) c])
            v = fadeFrom[(size_t) c] + (v - fadeFrom[(size_t) c]) * fadeT;

        lastPreMaster[(size_t) c] = v;
        work[(size_t) c] = v;
    }
    if (standStill != nullptr) standStill->blend (work, clock.dtSeconds);   // between songs: its look over the show's

    // flashes override their lights' channels while on; a flash with a fade in comes up over that many beats, one with a
    // release time fades back out over that many after it's let go. Each fade starts from where the other left it (let
    // go halfway up, it fades out from halfway; pressed while fading out, it comes back up from there)
    const uint64_t mask = flashMask.load();
    const double dtBeats = clock.dtSeconds * tempo / 60.0;
    for (int i = 0; i < (int) show.flashes.size() && i < kNumFlashes; ++i)
    {
        const auto& fl = show.flashes[(size_t) i];
        const bool on = (mask & bit (i)) != 0;
        const bool wasOn = (prevFlashMask & bit (i)) != 0;
        auto& left = releaseLeft[(size_t) i];
        auto& held = flashSeconds[(size_t) i];
        held = on && ! wasOn ? 0.0 : held + clock.dtSeconds;   // a new press starts the strobe limit again
        auto& lastWeight = flashWeight[(size_t) i];
        auto& rise = attackDone[(size_t) i];
        if (on)
        {
            rise = wasOn ? rise + dtBeats : fl.attackBeats * lastWeight;
            left = 0.0;
        }
        else if (wasOn && fl.releaseBeats > 0.0f)
            left = fl.releaseBeats * lastWeight;
        else
            left = juce::jmax (0.0, left - dtBeats);

        const float weight = on ? (fl.attackBeats > 0.0f ? (float) juce::jmin (1.0, rise / fl.attackBeats) : 1.0f)
                                : (fl.releaseBeats > 0.0f ? (float) (left / fl.releaseBeats) : 0.0f);
        lastWeight = weight;
        if (weight <= 0.0f) continue;
        if (! juce::isPositiveAndBelow (fl.preset, (int) show.presets.size())) continue;
        const auto& look = show.padLookToPlay (i, songNow);
        const float padSpeed = flashSpeed[(size_t) i].load();
        auto blend = [&] (int c, float target) { work[(size_t) c] += (target - work[(size_t) c]) * weight; };

        for (int fi : fl.fixtures)
        {
            if (! juce::isPositiveAndBelow (fi, (int) show.fixtures.size())) continue;
            const auto& fix = show.fixtures[(size_t) fi];
            const auto* type = show.typeOf (fix);
            if (type == nullptr) continue;
            if (fl.bump)
            {
                // a bump: the light goes to full in the colour of the look underneath (a light with a dimmer: only the
                // dimmer, so a dark light stays dark). A light without a dimmer gets its colour pushed up instead, and
                // where that would show nothing it gets a hit anyway: dark, it flashes in the pad's own look; already
                // at full, halfway toward the pad's colour (whiter).
                float peak = 0.0f;
                int dimmer = -1;
                for (int ci = 0; ci < type->numChannels(); ++ci)
                {
                    const int c = fix.firstChannel() + ci;
                    if (! juce::isPositiveAndBelow (c, kChannels)) continue;
                    if (type->channels[(size_t) ci] == ChannelKind::Dimmer) dimmer = c;
                    else if (isColourKind (type->channels[(size_t) ci])) peak = juce::jmax (peak, work[(size_t) c]);
                }
                const bool hasColour = std::any_of (type->channels.begin(), type->channels.end(), [] (ChannelKind k) { return isColourKind (k); });
                auto toLook = [&] (float share)
                {
                    for (int ci = 0; ci < type->numChannels(); ++ci)
                    {
                        const int c = fix.firstChannel() + ci;
                        if (! juce::isPositiveAndBelow (c, kChannels) || ! isColourKind (type->channels[(size_t) ci])) continue;
                        work[(size_t) c] += (channelValue (look, c, padSpeed, held) - work[(size_t) c]) * weight * share;
                    }
                };
                if (dimmer >= 0)
                {
                    blend (dimmer, channelValue (look, dimmer, padSpeed, held));     // brighter, in whatever colour is there
                }
                else if (hasColour)
                {
                    if (peak <= 0.5f) toLook (1.0f);                 // dark: the pad's own colour
                    else if (peak >= 250.0f) toLook (0.5f);          // already at full: whiter
                    else
                        for (int ci = 0; ci < type->numChannels(); ++ci)   // no dimmer: the colour mix up to full
                            if (isColourKind (type->channels[(size_t) ci]))
                            {
                                const int c = fix.firstChannel() + ci;
                                blend (c, work[(size_t) c] * 255.0f / peak);
                            }
                }
                continue;
            }
            for (int ci = 0; ci < type->numChannels(); ++ci)
            {
                const int c = fix.firstChannel() + ci;
                if (juce::isPositiveAndBelow (c, kChannels) && flashPartTakes (fl.part, type->channels[(size_t) ci]))
                    blend (c, channelValue (look, c, padSpeed, held));
            }
        }
    }
    prevFlashMask = mask;

    // house lights: warm white, only their brightness follows the show
    for (const auto& fix : show.fixtures)
    {
        if (! fix.houseLight) continue;
        const auto* type = show.typeOf (fix);
        const int first = fix.firstChannel();
        if (type == nullptr || first < 0 || first + type->numChannels() > kChannels) continue;
        applyHouseLight (*type, work.data() + first);
    }

    // brightness trims per kind of light (the place's: the front down in a small club, the back up), after the looks
    // and pads, before the master
    applyTrims (show, work.data());

    for (int c = 0; c < kChannels; ++c)
    {
        float v = work[(size_t) c];

        if (intensityMask[(size_t) c])
            v *= gm;

        out[(size_t) c] = (uint8_t) juce::jlimit (0, 255, juce::roundToInt (v));
    }
}

} // namespace sl
