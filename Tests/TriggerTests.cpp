#include "AppTests.h"
#include "../Source/AppLogic.h"
#include "../Source/DrumTriggers.h"

using namespace sl;
using namespace sl::app;

namespace
{
/** Two to four outputs, block by block, with a drum player on them. */
struct Desk
{
    explicit Desk (int outs = 4, int size = 128) : audio (outs, size) {}
    void block (DrumPlayer& p)
    {
        audio.clear();
        now += 1000.0 * audio.getNumSamples() / rate;
        p.process (audio.getArrayOfWritePointers(), audio.getNumChannels(), audio.getNumSamples(), now, rate);
    }
    /** The loudest of an output over the next blocks. */
    float peak (DrumPlayer& p, int out, int blocks = 40)
    {
        float most = 0.0f;
        for (int i = 0; i < blocks; ++i) { block (p); most = juce::jmax (most, audio.getMagnitude (out, 0, audio.getNumSamples())); }
        return most;
    }
    juce::AudioBuffer<float> audio;
    double rate = 48000.0, now = 1000.0;
};

DrumPlayer::Kit kitOf (std::vector<TrackOutput> kick, std::vector<TrackOutput> snare)
{
    DrumPlayer::Kit k;
    k.count = 2;
    for (int i = 0; i < 2; ++i)
    {
        auto& d = k.drums[(size_t) i];
        d.sample = builtInDrum (i);
        for (const auto& o : i == 0 ? kick : snare) d.outs[(size_t) d.numOuts++] = o;
    }
    return k;
}
} // namespace

void runTriggerTests (int& failures)
{
    // what a set starts with: the kick on note 36, the snare on 38
    const auto drums = defaultDrums();
    APP_CHECK (drums.size() == 2 && drums[0].name == "Kick" && drums[0].note == 36 && drums[1].name == "Snare" && drums[1].note == 38);
    {
        DrumMap m;
        m.set (drums);
        APP_CHECK (m.hit (10, 36, 100, 0.0) == 1u);
        APP_CHECK (m.hit (1, 38, 1, 0.0) == 2u);        // any channel, the softest hit too
        APP_CHECK (m.hit (10, 40, 100, 0.0) == 0u);
        // the same hit once more (25 ms), and a real second one
        APP_CHECK (m.hit (10, 36, 100, 20.0) == 0u);
        APP_CHECK (m.hit (10, 36, 100, 30.0) == 1u);
    }
    {
        // mapped anew: other notes, a channel, two drums on one note, the soft hits left out, muted
        auto d = drums;
        d[0].note = 24; d[0].channel = 3;
        d[1].note = 24; d[1].softest = 40;
        DrumMap m;
        m.set (d);
        APP_CHECK (m.hit (10, 36, 100, 0.0) == 0u && m.hit (10, 38, 100, 0.0) == 0u);
        APP_CHECK (m.hit (3, 24, 100, 100.0) == 3u);
        APP_CHECK (m.hit (4, 24, 100, 200.0) == 2u);
        APP_CHECK (m.hit (3, 24, 39, 300.0) == 1u);
        APP_CHECK (m.drumsOf (4, 24) == 2u);
        d[0].muted = true;
        m.set (d);
        APP_CHECK (m.hit (3, 24, 100, 400.0) == 2u);
        d[0].muted = false;
        d[0].apartMs = 0;                               // off: every hit plays
        m.set (d);
        APP_CHECK (m.hit (3, 24, 100, 500.0) == 3u && (m.hit (3, 24, 100, 501.0) & 1u) == 1u);
    }

    // how loud
    APP_CHECK (std::abs (drumLoudness (127, 1.0f) - 1.0f) < 0.0001f && drumLoudness (64, 1.0f) < 0.5f && drumLoudness (1, 1.0f) < 0.01f);
    APP_CHECK (drumLoudness (1, 0.0f) == 1.0f && drumLoudness (64, 0.5f) > drumLoudness (64, 1.0f));
    for (int v = 2; v <= 127; ++v) APP_CHECK (drumLoudness (v, 1.0f) > drumLoudness (v - 1, 1.0f));
    for (int s = 0; s < kBuiltInDrums; ++s)
    {
        const auto b = builtInDrum (s);
        APP_CHECK (b != nullptr && b->audio.getNumSamples() > 10000 && std::abs (b->audio.getMagnitude (0, 0, b->audio.getNumSamples()) - 0.89f) < 0.01f);
    }

    {
        // where it goes: the kick on output 3 alone, the snare on 1/2
        DrumPlayer p;
        p.setKit (kitOf ({ TrackOutput { 2, true, 1.0f } }, { TrackOutput { 0, false, 1.0f } }));
        Desk desk;
        desk.block (p);
        p.hit (0, 127, desk.now);
        float out3 = 0.0f, others = 0.0f;
        for (int i = 0; i < 40; ++i)
        {
            desk.block (p);
            out3 = juce::jmax (out3, desk.audio.getMagnitude (2, 0, 128));
            for (int c : { 0, 1, 3 }) others = juce::jmax (others, desk.audio.getMagnitude (c, 0, 128));
        }
        APP_CHECK (out3 > 0.5f && others == 0.0f);
        p.hit (1, 127, desk.now);
        APP_CHECK (desk.peak (p, 1) > 0.3f);
        APP_CHECK (p.hitsPlayed (0) == 1 && p.hitsPlayed (1) == 1 && p.lastVelocity (0) == 127);
        // a softer hit is quieter
        for (int i = 0; i < 400; ++i) desk.block (p);
        p.hit (0, 50, desk.now);
        const float soft = desk.peak (p, 2);
        APP_CHECK (soft > 0.01f && soft < out3 * 0.4f);
        // an output the interface doesn't have: nothing breaks
        for (int i = 0; i < 400; ++i) desk.block (p);   // (what still sounds plays on where it was going)
        p.setKit (kitOf ({ TrackOutput { 40, false, 1.0f } }, {}));
        p.hit (0, 127, desk.now);
        p.hit (1, 127, desk.now);
        APP_CHECK (desk.peak (p, 2, 4) < 0.0001f);
    }
    {
        // exactly a block later, at the place where the hit fell
        auto k = kitOf ({ TrackOutput { 0, true, 1.0f } }, {});
        auto tick = std::make_shared<DrumSample>();
        tick->audio.setSize (2, 64);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 64; ++i) tick->audio.setSample (c, i, 1.0f);
        k.drums[0].sample = tick;
        for (const int at : { 0, 1, 64, 127 })
        {
            DrumPlayer p;
            p.setKit (k);
            Desk desk (2);
            desk.block (p);                       // this block starts at desk.now and lasts until the next one's
            p.hit (0, 127, desk.now + 1000.0 * at / desk.rate);
            desk.block (p);
            int first = -1;
            for (int i = 0; i < 128 && first < 0; ++i) if (desk.audio.getSample (0, i) != 0.0f) first = i;
            APP_CHECK (first == at);
        }
        // hits from a moment when the interface stood still don't come all at once later
        DrumPlayer p;
        p.setKit (k);
        Desk desk (2);
        for (int i = 0; i < 20; ++i) p.hit (0, 127, desk.now - 1000.0);
        desk.block (p);
        APP_CHECK (p.hitsPlayed (0) == 0 && desk.audio.getMagnitude (0, 0, 128) == 0.0f);
    }
    {
        // fast double kick for a minute, with the mapping changed all the while: every hit plays, nothing piles up
        DrumPlayer p;
        const auto k = kitOf ({ TrackOutput { 0, false, 1.0f } }, { TrackOutput { 0, false, 1.0f } });
        p.setKit (k);
        Desk desk (2);
        int sent = 0;
        float loudest = 0.0f;
        double next = desk.now;
        for (int i = 0; i < 22500; ++i)
        {
            if (desk.now >= next) { p.hit (sent % 2, 100, desk.now); ++sent; next += 60.0; }
            if (i % 100 == 0) p.setKit (k);
            desk.block (p);
            loudest = juce::jmax (loudest, desk.audio.getMagnitude (0, 0, 128));
        }
        APP_CHECK (p.hitsPlayed (0) + p.hitsPlayed (1) == sent && sent > 900);
        APP_CHECK (loudest > 0.3f && loudest < 4.0f);
        for (int i = 0; i < 400; ++i) desk.block (p);
        APP_CHECK (desk.audio.getMagnitude (0, 0, 128) == 0.0f);
        p.collect();
        APP_CHECK (p.kitsHeld() == 1);
    }
    {
        // muted while it sounds: gone in a moment
        DrumPlayer p;
        auto k = kitOf ({ TrackOutput { 0, true, 1.0f } }, {});
        p.setKit (k);
        Desk desk (2);
        p.hit (0, 127, desk.now);
        desk.block (p);
        desk.block (p);
        k.drums[0].muted = true;
        p.setKit (k);
        for (int i = 0; i < 5; ++i) desk.block (p);
        desk.block (p);
        APP_CHECK (desk.audio.getMagnitude (0, 0, 128) == 0.0f);
        p.hit (0, 127, desk.now);
        APP_CHECK (desk.peak (p, 0, 4) == 0.0f && p.hitsPlayed (0) == 1);
    }

    {
        // a plugin plays the drums: it gets the notes where they fell, its sound goes where it should; when it isn't
        // there (or too late) Hedron's own sounds play
        struct Fake final : DrumEngine
        {
            bool there = true, inTime = true;
            std::vector<PluginNote> got;
            std::vector<float> sound = std::vector<float> (128, 0.5f), other = std::vector<float> (128, 0.25f);
            bool begin (int, const PluginNote* n, int count) override { if (! there) return false; got.insert (got.end(), n, n + count); return true; }
            bool finish (double) override { return inTime; }
            int channels() const override { return 4; }
            const float* channel (int c) const override { return c < 2 ? sound.data() : other.data(); }
        } fake;
        DrumPlayer p;
        p.setEngine (&fake);
        auto k = kitOf ({ TrackOutput { 0, true, 1.0f } }, { TrackOutput { 0, true, 1.0f } });
        k.usesPlugin = true;
        for (int i = 0; i < 2; ++i) { k.drums[(size_t) i].plugin = true; k.drums[(size_t) i].pluginNote = i == 0 ? 36 : 38; }
        k.pluginOuts[0].outs[0] = TrackOutput { 2, false, 1.0f };
        k.pluginOuts[0].numOuts = 1;
        k.pluginOuts[1].outs[0] = TrackOutput { 1, true, 1.0f };
        k.pluginOuts[1].numOuts = 1;
        p.setKit (k);
        Desk desk (4);
        desk.block (p);
        p.hit (0, 90, desk.now + 1000.0 * 40 / desk.rate);
        desk.block (p);
        APP_CHECK (fake.got.size() == 1 && fake.got[0].status == 0x90 && fake.got[0].note == 36 && fake.got[0].velocity == 90 && fake.got[0].offset == 40);
        APP_CHECK (desk.audio.getSample (2, 5) == 0.5f && desk.audio.getSample (3, 5) == 0.5f && desk.audio.getSample (1, 5) == 0.25f && desk.audio.getSample (0, 5) == 0.0f);
        APP_CHECK (p.hitsPlayed (0) == 1 && p.backupHits() == 0);
        // the note ends by itself, once
        for (int i = 0; i < 60; ++i) desk.block (p);
        APP_CHECK (fake.got.size() == 2 && fake.got[1].status == 0x80 && fake.got[1].note == 36);
        // hit again before that: it ends first
        fake.got.clear();
        p.hit (1, 127, desk.now); desk.block (p);
        p.hit (1, 127, desk.now); desk.block (p);
        APP_CHECK (fake.got.size() == 3 && fake.got[0].status == 0x90 && fake.got[1].status == 0x80 && fake.got[2].status == 0x90);
        // dynamics 0: as hard as it goes
        k.drums[0].dynamics = 0.0f;
        p.setKit (k);
        fake.got.clear();
        p.hit (0, 10, desk.now); desk.block (p);
        APP_CHECK (! fake.got.empty() && fake.got.back().velocity == 127);
        // gone, or too late: the backup, at once
        for (int i = 0; i < 100; ++i) desk.block (p);
        fake.there = false;
        p.hit (0, 127, desk.now);
        APP_CHECK (desk.peak (p, 0, 20) > 0.3f && p.backupHits() == 1);
        for (int i = 0; i < 400; ++i) desk.block (p);
        fake.there = true;
        fake.inTime = false;
        p.hit (0, 127, desk.now);
        APP_CHECK (desk.peak (p, 0, 20) > 0.3f && p.backupHits() == 2);
        APP_CHECK (desk.audio.getMagnitude (2, 0, 128) == 0.0f);
        // the plugin's volume
        for (int i = 0; i < 400; ++i) desk.block (p);
        fake.inTime = true;
        k.pluginGain = 0.5f;
        p.setKit (k);
        desk.block (p);
        desk.block (p);
        APP_CHECK (std::abs (desk.audio.getSample (2, 5) - 0.25f) < 0.001f);
    }

    {
        // the set keeps the mapping, the place where they go and the module
        ShowSet set;
        set.drums = defaultDrums();
        set.drums[0].note = 51; set.drums[0].channel = 10; set.drums[0].file = "Media/kick.wav"; set.drums[0].gain = 0.5f;
        set.drums[0].dynamics = 0.25f; set.drums[0].softest = 20; set.drums[0].apartMs = 40; set.drums[0].muted = true;
        ShowSet back;
        juce::String error;
        APP_CHECK (setFromText (setToText (set), {}, back, error));
        APP_CHECK (back.drums.size() == 2);
        if (back.drums.size() == 2)
        {
            const auto& d = back.drums[0];
            APP_CHECK (d.id == "kick" && d.name == "Kick" && d.note == 51 && d.channel == 10 && d.file == "Media/kick.wav" && d.gain == 0.5f && d.dynamics == 0.25f
                       && d.softest == 20 && d.apartMs == 40 && d.muted);
            APP_CHECK (back.drums[1].note == 38 && back.drums[1].sound == 1 && ! back.drums[1].muted);
        }
        APP_CHECK (! back.drumPlugin.isSet() && ! back.drums[0].usePlugin);
        set.drumPlugin = { "/Library/Audio/Plug-Ins/VST3/Kontakt 8.vst3", "Kontakt 8", "c3RhdGU=", 0.5f };
        set.drums[1].usePlugin = true;
        set.drums[1].pluginNote = 40;
        APP_CHECK (setFromText (setToText (set), {}, back, error) && back.drumPlugin.file == set.drumPlugin.file && back.drumPlugin.name == "Kontakt 8"
                   && back.drumPlugin.state == set.drumPlugin.state && back.drumPlugin.gain == 0.5f);
        APP_CHECK (back.drums[1].usePlugin && back.drums[1].pluginNote == 40 && ! back.drums[0].usePlugin && back.drums[0].pluginNote == -1);
        // a set without drums doesn't mention them
        APP_CHECK (! setToText (ShowSet {}).contains ("drumTriggers"));

        auto places = exampleLayouts();
        places[0].drumInput = "TD-17";
        places[0].drumOutputs = { { "kick", { TrackOutput { 7, true, 1.0f } } }, { "snare", {} } };
        const auto read = layoutsFromVar (juce::JSON::parse (juce::JSON::toString (layoutsToVar (places))));
        APP_CHECK (read.size() == places.size() && read[0].drumInput == "TD-17" && read[0].drumOutputs == places[0].drumOutputs && read[1].drumOutputs.empty());
        const auto kick = drumOutputs (read[0], set.drums[0]);
        APP_CHECK (kick.size() == 1 && kick[0].channel == 7 && kick[0].mono);
        APP_CHECK (drumOutputs (read[0], set.drums[1]).empty());      // off at this place
        // the plugin's outputs: its second pair goes with the main one until it's sent elsewhere
        auto l = read[0];
        l.drumOutputs.push_back ({ pluginPairId (0), { TrackOutput { 4, false, 1.0f } } });
        APP_CHECK (pluginOutputs (l, 0).size() == 1 && pluginOutputs (l, 0)[0].channel == 4 && pluginOutputs (l, 1)[0].channel == 4);
        l.drumOutputs.push_back ({ pluginPairId (1), { TrackOutput { 6, true, 1.0f } } });
        APP_CHECK (pluginOutputs (l, 1)[0].channel == 6 && pluginOutputs (l, 0)[0].channel == 4);
        const auto other = drumOutputs (read[1], set.drums[0]);       // a place that says nothing: with the samples
        const auto& samples = read[1].outputs[(size_t) Role::Samples];
        APP_CHECK (other.size() == samples.size() && (other.empty() || other[0].channel == samples[0].channel));
    }
}
