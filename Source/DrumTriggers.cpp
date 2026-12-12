#include "DrumTriggers.h"

#include <cmath>

namespace sl
{

std::vector<DrumTrigger> defaultDrums()
{
    DrumTrigger kick, snare;
    kick.id = "kick";    kick.name = "Kick";    kick.note = 36;   kick.sound = 0;
    snare.id = "snare";  snare.name = "Snare";  snare.note = 38;  snare.sound = 1;
    return { kick, snare };
}

std::vector<TrackOutput> drumOutputs (const OutputLayout& place, const DrumTrigger& drum)
{
    for (const auto& d : place.drumOutputs)
        if (d.drum == drum.id) return d.outputs;
    return place.outputs[(size_t) Role::Samples];
}

std::vector<TrackOutput> pluginOutputs (const OutputLayout& place, int pair)
{
    for (const auto& d : place.drumOutputs)
        if (d.drum == pluginPairId (pair)) return d.outputs;
    return pair == 0 ? place.outputs[(size_t) Role::Samples] : pluginOutputs (place, 0);
}

} // namespace sl

namespace sl::app
{

namespace
{
constexpr double kBuiltInRate = 48000.0;

std::shared_ptr<const DrumSample> finished (juce::AudioBuffer<float>&& mono)
{
    // the loudest moment at -1 dB, the end faded to nothing, the same on both channels
    const int n = mono.getNumSamples();
    auto s = std::make_shared<DrumSample>();
    s->rate = kBuiltInRate;
    s->audio.setSize (2, n);
    const float peak = juce::jmax (0.0001f, mono.getMagnitude (0, 0, n));
    const int fade = juce::jmin (n, 960);
    mono.applyGainRamp (0, n - fade, fade, 1.0f, 0.0f);
    for (int c = 0; c < 2; ++c) s->audio.copyFrom (c, 0, mono, 0, 0, n);
    s->audio.applyGain (0.89f / peak);
    return s;
}

std::shared_ptr<const DrumSample> makeDrum (int sound)
{
    const double seconds = sound == 0 ? 0.42 : sound == 1 ? 0.36 : 0.7;
    juce::AudioBuffer<float> b (1, (int) (seconds * kBuiltInRate));
    float* d = b.getWritePointer (0);
    juce::Random rnd (4711 + sound);
    const double pi2 = juce::MathConstants<double>::twoPi;
    double body = 0.0, ring = 0.0;
    float before = 0.0f;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double t = i / kBuiltInRate;
        const float noise = rnd.nextFloat() * 2.0f - 1.0f;
        const float bright = noise - before;       // the noise's top end
        before = noise;
        double v = 0.0;
        if (sound == 0)
        {
            body += pi2 * (50.0 + 190.0 * std::exp (-t * 42.0)) / kBuiltInRate;
            v = std::tanh (1.8 * std::sin (body) * std::exp (-t * 10.0));
            v += 0.55 * std::sin (pi2 * 3600.0 * t) * std::exp (-t * 420.0) + 0.35 * bright * std::exp (-t * 300.0);   // the beater
        }
        else if (sound == 1)
        {
            body += pi2 * (185.0 + 90.0 * std::exp (-t * 60.0)) / kBuiltInRate;
            ring += pi2 * 331.0 / kBuiltInRate;
            v = 0.8 * std::sin (body) * std::exp (-t * 20.0) + 0.3 * std::sin (ring) * std::exp (-t * 26.0);
            v += 0.55 * bright * std::exp (-t * 15.0) + 0.5 * bright * std::exp (-t * 180.0);                          // the wires
        }
        else
        {
            body += pi2 * (86.0 + 60.0 * std::exp (-t * 18.0)) / kBuiltInRate;
            v = std::sin (body) * std::exp (-t * 6.5) + 0.25 * bright * std::exp (-t * 220.0);
        }
        d[i] = (float) v;
    }
    return finished (std::move (b));
}
} // namespace

const char* builtInDrumName (int sound) { return sound == 1 ? "Snare" : sound == 2 ? "Tom" : "Kick"; }

std::shared_ptr<const DrumSample> builtInDrum (int sound)
{
    static const std::array<std::shared_ptr<const DrumSample>, kBuiltInDrums> made { makeDrum (0), makeDrum (1), makeDrum (2) };
    return made[(size_t) juce::jlimit (0, kBuiltInDrums - 1, sound)];
}

std::shared_ptr<const DrumSample> readDrum (juce::AudioFormatManager& formats, const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (file) };
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples < 2) return {};
    const int n = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 10.0));
    auto s = std::make_shared<DrumSample>();
    s->rate = reader->sampleRate;
    s->audio.setSize (2, n);
    if (! reader->read (&s->audio, 0, n, 0, true, true)) return {};
    if (reader->numChannels < 2) s->audio.copyFrom (1, 0, s->audio, 0, 0, n);
    return s;
}

float drumLoudness (int velocity, float dynamics)
{
    const float played = std::pow ((float) juce::jlimit (0, 127, velocity) / 127.0f, 1.6f);
    return 1.0f + (played - 1.0f) * juce::jlimit (0.0f, 1.0f, dynamics);
}

//==============================================================================
void DrumMap::set (const std::vector<DrumTrigger>& d)
{
    drums = d;
    if (drums.size() > (size_t) kMaxDrums) drums.resize ((size_t) kMaxDrums);
}

juce::uint32 DrumMap::drumsOf (int channel, int note) const
{
    juce::uint32 mask = 0;
    for (size_t i = 0; i < drums.size(); ++i)
        if (drums[i].note == note && (drums[i].channel == 0 || drums[i].channel == channel)) mask |= 1u << i;
    return mask;
}

juce::uint32 DrumMap::hit (int channel, int note, int velocity, double nowMs)
{
    auto mask = drumsOf (channel, note);
    for (size_t i = 0; i < drums.size(); ++i)
    {
        if ((mask & (1u << i)) == 0) continue;
        const bool again = lastNote[i] == note + 1 && nowMs - lastMs[i] < (double) drums[i].apartMs;
        if (drums[i].muted || velocity < drums[i].softest || again) { mask &= ~(1u << i); continue; }
        lastMs[i] = nowMs;
        lastNote[i] = note + 1;
    }
    return mask;
}

//==============================================================================
DrumPlayer::DrumPlayer()
{
    for (auto& p : played) p.store (0);
    for (auto& v : velocities) v.store (0);
}

DrumPlayer::~DrumPlayer() = default;

void DrumPlayer::setKit (const Kit& k)
{
    auto h = std::make_unique<Held>();
    h->kit = k;
    h->kit.count = juce::jlimit (0, kMaxDrums, k.count);
    live.store (h.get());
    kits.push_back (std::move (h));
    collect();
}

void DrumPlayer::collect()
{
    auto* now = live.load();
    for (size_t i = kits.size(); i-- > 0;)
        if (kits[i].get() != now && inUse.load() != kits[i].get() && kits[i]->voices.load() == 0)
            kits.erase (kits.begin() + (long) i);
}

void DrumPlayer::hit (int drum, int velocity, double timeMs)
{
    const auto scope = fifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 < 1) return;
    hits[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = { timeMs, drum, velocity };
}

void DrumPlayer::end (Voice& v)
{
    if (v.held != nullptr) v.held->voices.fetch_sub (1);
    v.held = nullptr;
}

void DrumPlayer::reset()
{
    for (auto& v : voices) end (v);
    fifo.read (fifo.getNumReady());   // (the scope's end lets them go)
    for (auto& o : offs) o.note = -1;
}

void DrumPlayer::start (Held& h, int drum, int velocity, int offset)
{
    const auto& d = h.kit.drums[(size_t) drum];
    // a drum that already sounds many times over: its oldest hit makes room (a short fade)
    int sounding = 0;
    Voice *oldest = nullptr, *free = nullptr, *spare = nullptr;
    for (auto& v : voices)
    {
        if (v.held == nullptr) { if (free == nullptr) free = &v; continue; }
        if (v.releasing) { if (spare == nullptr || v.age < spare->age) spare = &v; continue; }
        if (v.drum != drum) continue;
        ++sounding;
        if (oldest == nullptr || v.age < oldest->age) oldest = &v;
    }
    if (sounding >= kPerDrum && oldest != nullptr) oldest->releasing = true;
    if (free == nullptr) free = spare != nullptr ? spare : oldest;
    if (free == nullptr) return;
    end (*free);
    auto& v = *free;
    v = Voice {};
    v.held = &h;
    h.voices.fetch_add (1);
    v.sample = d.sample.get();
    v.drum = drum;
    v.wait = offset;
    v.gain = d.gain * drumLoudness (velocity, d.dynamics);
    v.outs = d.outs;
    v.numOuts = d.numOuts;
    v.age = ++ages;
}

void DrumPlayer::process (float* const* out, int numOut, int numSamples, double blockStartMs, double sampleRate)
{
    begin (numSamples, blockStartMs, sampleRate);
    render (out, numOut, numSamples, sampleRate, 0.0);
}

void DrumPlayer::note (int number, int velocity, int offset, double sampleRate)
{
    // the note before ends first; this one ends a tenth of a second later (drum plugins play to the end anyway)
    for (auto& o : offs)
        if (o.note == number)
        {
            if (numNotes < kNotes) notes[(size_t) numNotes++] = { offset, 0x80, (juce::uint8) number, 0 };
            o.note = -1;
        }
    if (numNotes < kNotes) notes[(size_t) numNotes++] = { offset, 0x90, (juce::uint8) number, (juce::uint8) velocity };
    for (auto& o : offs)
        if (o.note < 0) { o = { number, offset + (int) (0.1 * sampleRate) }; break; }
}

void DrumPlayer::begin (int numSamples, double blockStartMs, double sampleRate)
{
    // the kit this block works with, marked so that the message thread doesn't let it go meanwhile
    Held* k = live.load();
    for (;;)
    {
        inUse.store (k);
        auto* again = live.load();
        if (again == k) break;
        k = again;
    }
    working = k;
    askedEngine = false;
    numNotes = numWaiting = 0;

    const bool plugin = k != nullptr && k->kit.usesPlugin && engine != nullptr;
    for (auto& o : offs)
    {
        if (o.note < 0) continue;
        if (! plugin) { o.note = -1; continue; }
        if (o.left >= numSamples) { o.left -= numSamples; continue; }
        if (numNotes < kNotes) notes[(size_t) numNotes++] = { juce::jmax (0, o.left), 0x80, (juce::uint8) o.note, 0 };
        o.note = -1;
    }

    if (const int ready = fifo.getNumReady(); ready > 0)
    {
        const auto scope = fifo.read (ready);
        auto take = [&] (int first, int count)
        {
            for (int i = first; i < first + count; ++i)
            {
                const auto& h = hits[(size_t) i];
                if (k == nullptr || ! juce::isPositiveAndBelow (h.drum, k->kit.count)) continue;
                const double late = blockStartMs - h.timeMs;
                if (late > 250.0) continue;   // the interface stood still: no pile of old hits when it comes back
                const auto& d = k->kit.drums[(size_t) h.drum];
                if (d.muted) continue;
                const double blockMs = 1000.0 * numSamples / sampleRate;
                const int offset = juce::jlimit (0, numSamples - 1, juce::roundToInt ((blockMs - late) * 0.001 * sampleRate));
                if (plugin && d.plugin)
                {
                    const int v = juce::jlimit (1, 127, juce::roundToInt (127.0f + (float) (h.velocity - 127) * d.dynamics));
                    note (d.pluginNote, v, offset, sampleRate);
                    if (numWaiting < kNotes) waiting[(size_t) numWaiting++] = { h.drum, h.velocity, offset };
                }
                else if (d.sample != nullptr && d.numOuts > 0) start (*k, h.drum, h.velocity, offset);
                velocities[(size_t) h.drum].store (h.velocity, std::memory_order_relaxed);
                played[(size_t) h.drum].fetch_add (1, std::memory_order_relaxed);
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);
    }
    if (plugin) askedEngine = engine->begin (numSamples, notes.data(), numNotes);
}

void DrumPlayer::render (float* const* out, int numOut, int numSamples, double sampleRate, double untilMs)
{
    Held* k = working;
    float most = 0.0f;
    const bool got = askedEngine && k != nullptr && engine->finish (untilMs);
    if (got)
    {
        const float step = (k->kit.pluginGain - gainNow) / (float) juce::jmax (1, numSamples);
        for (int pair = 0; pair < kPluginPairs && 2 * pair + 1 < engine->channels(); ++pair)
        {
            const float* l = engine->channel (2 * pair);
            const float* r = engine->channel (2 * pair + 1);
            const auto& to = k->kit.pluginOuts[(size_t) pair];
            for (int o = 0; o < to.numOuts; ++o)
            {
                const auto& t = to.outs[(size_t) o];
                auto add = [&] (int c, auto&& value)
                {
                    if (! juce::isPositiveAndBelow (c, numOut) || out[c] == nullptr) return;
                    float g = gainNow;
                    for (int i = 0; i < numSamples; ++i) { g += step; const float v = value (i) * g * t.gain; out[c][i] += v; most = juce::jmax (most, std::abs (v)); }
                };
                if (t.mono) add (t.channel, [l, r] (int i) { return 0.5f * (l[i] + r[i]); });
                else
                {
                    add (t.channel, [l] (int i) { return l[i]; });
                    add (t.channel + 1, [r] (int i) { return r[i]; });
                }
            }
        }
        gainNow = k->kit.pluginGain;
    }
    else if (k != nullptr)
        // the plugin isn't there (loading, crashed, too slow): Hedron's own sounds
        for (int i = 0; i < numWaiting; ++i)
        {
            const auto& w = waiting[(size_t) i];
            const auto& d = k->kit.drums[(size_t) w.drum];
            if (d.sample != nullptr && d.numOuts > 0) start (*k, w.drum, w.velocity, w.offset);
            backups.fetch_add (1, std::memory_order_relaxed);
        }

    const float fadeStep = (float) (1.0 / (0.008 * sampleRate));
    for (auto& v : voices)
    {
        if (v.held == nullptr) continue;
        if (k != nullptr && (v.drum >= k->kit.count || k->kit.drums[(size_t) v.drum].muted)) v.releasing = true;
        const auto& audio = v.sample->audio;
        const float* l = audio.getReadPointer (0);
        const float* r = audio.getReadPointer (1);
        const int length = audio.getNumSamples();
        const double step = v.sample->rate / sampleRate;
        bool over = false;
        for (int i = v.wait; i < numSamples; ++i)
        {
            const int at = (int) v.pos;
            if (at + 1 >= length) { over = true; break; }
            if (v.releasing && (v.release -= fadeStep) <= 0.0f) { over = true; break; }
            const float frac = (float) (v.pos - at);
            auto read = [at, frac, length] (const float* s)   // four points, so another sample rate stays clean
            {
                const float b = s[at], c = s[at + 1], a = at > 0 ? s[at - 1] : b, e = at + 2 < length ? s[at + 2] : c;
                const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
                return ((c3 * frac + c2) * frac + c1) * frac + b;
            };
            const float g = v.gain * v.release;
            const float vl = read (l) * g, vr = read (r) * g;
            for (int o = 0; o < v.numOuts; ++o)
            {
                const auto& to = v.outs[(size_t) o];
                if (to.channel < numOut) most = juce::jmax (most, std::abs (vl * to.gain), std::abs (vr * to.gain));
                if (to.mono)
                {
                    if (juce::isPositiveAndBelow (to.channel, numOut) && out[to.channel] != nullptr) out[to.channel][i] += 0.5f * (vl + vr) * to.gain;
                }
                else
                {
                    if (juce::isPositiveAndBelow (to.channel, numOut) && out[to.channel] != nullptr) out[to.channel][i] += vl * to.gain;
                    if (juce::isPositiveAndBelow (to.channel + 1, numOut) && out[to.channel + 1] != nullptr) out[to.channel + 1][i] += vr * to.gain;
                }
            }
            v.pos += step;
        }
        v.wait = 0;
        if (over) end (v);
    }
    if (most > loudest.load (std::memory_order_relaxed)) loudest.store (most, std::memory_order_relaxed);
    working = nullptr;
    inUse.store (nullptr);
}

} // namespace sl::app
