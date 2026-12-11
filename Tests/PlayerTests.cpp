#include "AppTests.h"
#include "../Source/AppPlayer.h"
#include "../Source/RppImport.h"
#include "../Source/AppLogic.h"
#include "../Source/AppHost.h"
#include "../Source/AudioOverview.h"

#include <chrono>
#include <cmath>
#include <thread>

// The player, rendered offline (no audio device): tiny wav files made here, blocks rendered and looked at.

using namespace sl;

namespace
{

using int64 = juce::int64;

void writeWav (const juce::File& f, double sr, const std::vector<std::vector<float>>& ch)   // 32-bit float
{
    const auto nch = (juce::uint32) ch.size();
    const auto frames = (juce::uint32) ch[0].size();
    juce::MemoryOutputStream o;
    const juce::uint32 dataBytes = frames * nch * 4;
    o.write ("RIFF", 4); o.writeInt ((int) (36 + dataBytes)); o.write ("WAVE", 4);
    o.write ("fmt ", 4); o.writeInt (16); o.writeShort (3); o.writeShort ((short) nch);
    o.writeInt ((int) sr); o.writeInt ((int) (sr * nch * 4)); o.writeShort ((short) (nch * 4)); o.writeShort (32);
    o.write ("data", 4); o.writeInt ((int) dataBytes);
    for (juce::uint32 i = 0; i < frames; ++i)
        for (juce::uint32 c = 0; c < nch; ++c) o.writeFloat (ch[c][i]);
    f.deleteFile();
    f.replaceWithData (o.getData(), o.getDataSize());
}

std::vector<float> constant (int n, float v) { return std::vector<float> ((size_t) n, v); }
std::vector<float> ramp (int n) { std::vector<float> r ((size_t) n); for (int i = 0; i < n; ++i) r[(size_t) i] = (float) (i + 1) / (float) n; return r; }

struct TestRig
{
    AppPlayer p;
    double sr;
    int outs, block;
    std::vector<std::vector<float>> out;
    struct Ev { int64 at; juce::MidiMessage m; int track; };   // track -1: Hedron's
    std::vector<Ev> midi;
    int64 rendered = 0;
    int midiCalls = 0;

    TestRig (double rate = 48000.0, int numOuts = 2, int blockSize = 512, bool offline = true)
        : sr (rate), outs (numOuts), block (blockSize), out ((size_t) numOuts)
    {
        p.setNonRealtime (offline);
        p.prepare (sr, block, outs);
    }

    void render (int64 samples)
    {
        std::vector<std::vector<float>> buf ((size_t) outs, std::vector<float> ((size_t) block));
        std::vector<float*> ptr;
        for (auto& b : buf) ptr.push_back (b.data());
        juce::MidiBuffer hm;
        while (samples > 0)
        {
            const int n = (int) std::min<int64> (samples, block);
            p.process (ptr.data(), outs, n, hm, [&] (int track, const juce::MidiBuffer& mb)
            {
                ++midiCalls;
                for (const auto meta : mb) midi.push_back ({ rendered + meta.samplePosition, meta.getMessage(), track });
            });
            for (const auto meta : hm) midi.push_back ({ rendered + meta.samplePosition, meta.getMessage(), -1 });
            for (int c = 0; c < outs; ++c) out[(size_t) c].insert (out[(size_t) c].end(), buf[(size_t) c].begin(), buf[(size_t) c].begin() + n);
            rendered += n;
            samples -= n;
        }
    }

    void seconds (double s) { render ((int64) std::llround (s * sr)); }
    float at (int ch, int64 i) const { return out[(size_t) ch][(size_t) i]; }
    void clear() { for (auto& o : out) o.clear(); midi.clear(); rendered = 0; }

    bool waitLoaded (int ms = 5000)
    {
        for (int i = 0; i < ms && ! p.loaded(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        return p.loaded();
    }

    /** Sample indices where sound starts after at least `gap` samples of silence. */
    std::vector<int64> onsets (int ch, int gap = 2000, float thr = 1.0e-4f) const
    {
        std::vector<int64> r;
        int64 quiet = gap;
        const auto& x = out[(size_t) ch];
        for (size_t i = 0; i < x.size(); ++i)
        {
            if (std::abs (x[i]) > thr) { if (quiet >= gap) r.push_back ((int64) i); quiet = 0; }
            else ++quiet;
        }
        return r;
    }

    float maxStep (int ch, int64 from, int64 to) const
    {
        float m = 0.0f;
        for (int64 i = std::max<int64> (1, from); i < to; ++i) m = std::max (m, std::abs (at (ch, i) - at (ch, i - 1)));
        return m;
    }

    bool has (int track, int64 at, const std::function<bool (const juce::MidiMessage&)>& is) const
    {
        for (const auto& e : midi) if (e.track == track && e.at == at && is (e.m)) return true;
        return false;
    }
};

bool nearF (double a, double b, double tol = 1.0e-4) { return std::abs (a - b) < tol; }

SetTrack audioTrack (const juce::String& file, double position, double length)
{
    SetTrack t;
    t.name = file;
    AudioClip c;
    c.file = file;
    c.position = position;
    c.length = length;
    t.clips.push_back (c);
    return t;
}

ShowSet baseSet (const juce::File& folder)
{
    ShowSet s;
    s.file = folder.getChildFile ("test.hedronset");
    s.metronome.on = false;
    s.cues.on = false;
    return s;
}

TimelineMarker region (double a, double b, const juce::String& name)
{
    TimelineMarker m;
    m.region = true; m.time = a; m.end = b; m.name = name;
    return m;
}

OutputLayout layoutNamed (const juce::String& start)
{
    for (const auto& l : exampleLayouts()) if (l.name.startsWith (start)) return l;
    return {};
}

using Msg = const juce::MidiMessage&;

} // namespace

void runPlayerTests (int& failures)
{
    const auto dir = juce::File::createTempFile ("hedron-player");
    dir.createDirectory();
    const double sr = 48000.0;

    writeWav (dir.getChildFile ("ramp.wav"), 48000.0, { ramp (4800) });                          // 0.1 s, value = (index + 1) / 4800
    writeWav (dir.getChildFile ("one1s.wav"), 48000.0, { constant (48000, 1.0f) });
    writeWav (dir.getChildFile ("stereo.wav"), 48000.0, { constant (48000, 1.0f), constant (48000, 0.5f) });
    {
        std::vector<float> s ((size_t) 44100);
        for (size_t i = 0; i < s.size(); ++i) s[i] = (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (double) i / 44100.0);
        writeWav (dir.getChildFile ("sine441.wav"), 44100.0, { s });
        std::vector<float> imp ((size_t) 44100, 0.0f);
        imp[22050] = 1.0f;
        writeWav (dir.getChildFile ("imp441.wav"), 44100.0, { imp });
    }

    {   // a clip starts on its exact sample; a mono file goes to both sides; offset; nothing before or after
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("ramp.wav", 0.25, 0.1));
        s.tracks.push_back (audioTrack ("ramp.wav", 0.5, 0.05));
        s.tracks.back().clips[0].offset = 0.01;
        r.p.setSet (s);
        r.p.play();
        r.seconds (1.0);
        APP_CHECK (r.at (0, 11999) == 0.0f && nearF (r.at (0, 12000), 1.0 / 4800.0, 1.0e-6) && nearF (r.at (1, 12000), 1.0 / 4800.0, 1.0e-6));
        APP_CHECK (nearF (r.at (0, 12000 + 4799), 1.0, 1.0e-6) && r.at (0, 12000 + 4800) == 0.0f);
        APP_CHECK (r.at (0, 23999) == 0.0f && nearF (r.at (0, 24000), 481.0 / 4800.0, 1.0e-6));
        APP_CHECK (nearF (r.at (0, 24000 + 2399), 2880.0 / 4800.0, 1.0e-6) && r.at (0, 24000 + 2400) == 0.0f);
    }

    {   // a negative offset (REAPER: the clip starts before its file): silence first, then the file from its start
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("ramp.wav", 0.25, 0.2));
        s.tracks.back().clips[0].offset = -0.05;                // the file starts 0.05 s into the clip
        r.p.setSet (s);
        r.p.play();
        r.seconds (1.0);
        APP_CHECK (r.at (0, 12000) == 0.0f && r.at (0, 12000 + 2399) == 0.0f);
        APP_CHECK (nearF (r.at (0, 12000 + 2400), 1.0 / 4800.0, 1.0e-6) && nearF (r.at (0, 12000 + 2400 + 4799), 1.0, 1.0e-6));
        APP_CHECK (r.at (0, 12000 + 2400 + 4800) == 0.0f);
    }

    {   // rate: twice as fast reads every second frame, half as fast every half; looping starts the file again
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("ramp.wav", 0.25, 0.05));
        s.tracks.back().clips[0].rate = 2.0;
        s.tracks.back().clips[0].keepPitch = false;
        s.tracks.push_back (audioTrack ("ramp.wav", 0.5, 0.2));
        s.tracks.back().clips[0].rate = 0.5;
        s.tracks.back().clips[0].keepPitch = false;
        s.tracks.push_back (audioTrack ("ramp.wav", 1.0, 0.25));
        s.tracks.back().clips[0].loop = true;
        s.tracks.push_back (audioTrack ("ramp.wav", 1.5, 0.25));
        r.p.setSet (s);
        r.p.play();
        r.seconds (2.0);
        APP_CHECK (nearF (r.at (0, 12000 + 500), 1001.0 / 4800.0, 2.0e-3));
        APP_CHECK (nearF (r.at (0, 12000 + 2000), 4001.0 / 4800.0, 2.0e-3));
        APP_CHECK (r.at (0, 12000 + 2400) == 0.0f);
        APP_CHECK (nearF (r.at (0, 24000 + 1000), 501.0 / 4800.0, 2.0e-3));
        APP_CHECK (nearF (r.at (0, 24000 + 9001), 4501.5 / 4800.0, 2.0e-3));
        APP_CHECK (nearF (r.at (0, 48000 + 4800 + 10), 11.0 / 4800.0, 1.0e-6) && nearF (r.at (0, 48000 + 9600 + 2399), 2400.0 / 4800.0, 1.0e-6));
        APP_CHECK (r.at (0, 72000 + 4800 + 10) == 0.0f);   // not looped: silence after the file
    }

    for (const double rate : { 0.77, 0.846, 1.015, 1.032, 1.342 })
    {   // faster and slower at its own pitch: a click every half second lands where the beat is, as loud and as short as it
        // was; a tone stays the tone it was; and after a jump it's the very same sound
        std::vector<float> clicks ((size_t) (48000 * 14)), tone ((size_t) (48000 * 14));
        for (int c = 0; c < 28; ++c)
            for (int i = 0; i < 1920; ++i)                                  // a 40 ms beep at 1760 Hz, hard on
                clicks[(size_t) (c * 24000 + i)] = 0.8f * (float) (std::cos (juce::MathConstants<double>::twoPi * 1760.0 * i / 48000.0) * std::exp (-i / 500.0));
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * (double) i / 48000.0);
        writeWav (dir.getChildFile ("clicks.wav"), 48000.0, { clicks });
        writeWav (dir.getChildFile ("tone.wav"), 48000.0, { tone });
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("clicks.wav", 0.0, 9.0));
        s.tracks.back().clips[0].rate = rate;
        s.tracks.push_back (audioTrack ("tone.wav", 0.0, 9.0));
        s.tracks.back().clips[0].rate = rate;
        s.tracks.back().pan = 1.0f;
        s.tracks[s.tracks.size() - 2].pan = -1.0f;                          // the clicks on the left, the tone on the right
        TestRig r;
        r.p.setSet (s);
        r.p.play();
        r.seconds (9.0);
        const float full = 0.8f * std::sqrt (2.0f), half = 0.5f * std::sqrt (2.0f);

        const auto at = r.onsets (0, 2000, full * 0.5f);
        APP_CHECK ((int) at.size() == (int) std::floor (9.0 * rate / 0.5 - 1.0e-6) + 1);
        double off = 0.0;
        for (size_t c = 0; c < at.size(); ++c)
        {
            off = std::max (off, std::abs ((double) at[c] - (double) c * 24000.0 / rate) / 48.0);
            float loud = 0.0f;
            int64 last = at[c];
            for (int64 i = at[c]; i < at[c] + 3000 && i < (int64) r.out[0].size(); ++i) { loud = std::max (loud, std::abs (r.at (0, i))); if (std::abs (r.at (0, i)) > full * 0.05f) last = i; }
            if (at[c] + 3000 < (int64) r.out[0].size()) APP_CHECK (loud > full * 0.9f && loud < full * 1.1f && last - at[c] > 1300 && last - at[c] < 1650);
        }
        APP_CHECK (off < 1.5);                                              // ms

        int crossings = 0;
        float quietest = 9.0f, loudest = 0.0f;
        for (int64 i = 24001; i < 24000 + 48000 * 8; ++i) if (r.at (1, i - 1) < 0.0f && r.at (1, i) >= 0.0f) ++crossings;
        for (int64 i = 24000; i + 480 < 24000 + 48000 * 8; i += 480)
        {
            float m = 0.0f;
            for (int64 k = i; k < i + 480; ++k) m = std::max (m, std::abs (r.at (1, k)));
            quietest = std::min (quietest, m);
            loudest = std::max (loudest, m);
        }
        APP_CHECK (std::abs (crossings / 8.0 - 440.0) < 2.0);
        APP_CHECK (quietest > half * 0.9f && loudest < half * 1.05f && r.maxStep (1, 24000, 24000 + 48000 * 8) < half * 0.075f);   // (no holes, no clicks in it)
        std::printf ("player: at %.3f of its speed: clicks off by at most %.2f ms, 440 Hz stays %.1f Hz\n", rate, off, crossings / 8.0);

        TestRig r2;
        r2.p.setSet (s);
        r2.p.seek (5.3);
        r2.p.play();
        r2.seconds (2.0);
        float differs = 0.0f;
        for (int64 i = 4800; i < 96000; ++i) differs = juce::jmax (differs, std::abs (r2.at (0, i) - r.at (0, (int64) (5.3 * 48000) + i)), std::abs (r2.at (1, i) - r.at (1, (int64) (5.3 * 48000) + i)));
        APP_CHECK (differs < 1.0e-5f);

        // as REAPER with its pitch switched loose: it follows
        for (auto& t : s.tracks) t.clips[0].keepPitch = false;
        TestRig r3;
        r3.p.setSet (s);
        r3.p.play();
        r3.seconds (5.0);
        int loose = 0;
        for (int64 i = 24001; i < 24000 + 48000 * 4; ++i) if (r3.at (1, i - 1) < 0.0f && r3.at (1, i) >= 0.0f) ++loose;
        APP_CHECK (std::abs (loose / 4.0 - 440.0 * rate) < 2.0);
    }

    {   // a 44.1 kHz file on a 48 kHz device: the same 1 kHz sine, an impulse at its time
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("sine441.wav", 0.5, 1.0));
        s.tracks.push_back (audioTrack ("imp441.wav", 2.0, 1.0));
        r.p.setSet (s);
        r.p.play();
        r.seconds (3.2);
        double worst = 0.0;
        for (int i = 2000; i < 46000; ++i)
            worst = std::max (worst, std::abs ((double) r.at (0, 24000 + i) - std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0)));
        APP_CHECK (worst < 2.0e-3);
        int64 peak = 0;
        for (int64 i = 96000; i < 144000; ++i) if (std::abs (r.at (0, i)) > std::abs (r.at (0, peak))) peak = i;
        APP_CHECK (peak == 96000 + 24000 && r.at (0, peak) > 0.8f);
        std::printf ("player: 44.1k on 48k, 1 kHz sine: worst error %.6f\n", worst);
    }

    {   // the other way (a 48 kHz file on a 44.1 kHz device), and the device changing its rate while it plays
        TestRig r (44100.0);
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("ramp.wav", 0.25, 0.1));
        s.tracks.push_back (audioTrack ("ramp3s.wav", 1.0, 3.0));
        writeWav (dir.getChildFile ("ramp3s.wav"), 48000.0, { ramp (144000) });
        r.p.setSet (s);
        r.p.play();
        r.seconds (0.5);
        APP_CHECK (nearF (r.at (0, 11025 + 2000), (2000.0 * 48000.0 / 44100.0 + 1.0) / 4800.0, 2.0e-3) && r.at (0, 11025 - 100) == 0.0f);
        r.seconds (1.0);                                             // at 1.5 s now
        r.p.prepare (48000.0, 512, 2);
        r.render (4800);
        APP_CHECK (nearF (r.p.position(), 1.5 + (4800 - 192) / 48000.0, 1.0e-4));
        APP_CHECK (nearF (r.at (0, 66150 + 4000), (0.5 * 48000.0 + 4000.0 + 1.0) / 144000.0, 1.0e-4));
    }

    {   // fades, clip gain, track volume and pan, mute
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("one1s.wav", 0.25, 0.5));
        s.tracks.back().clips[0].fadeIn = 0.1;
        s.tracks.back().clips[0].fadeOut = 0.1;
        s.tracks.back().clips[0].gain = 0.8f;
        s.tracks.push_back (audioTrack ("one1s.wav", 1.0, 0.25));
        s.tracks.back().volume = 0.5f;
        s.tracks.back().pan = -1.0f;
        s.tracks.push_back (audioTrack ("one1s.wav", 1.5, 0.25));
        s.tracks.back().pan = 0.5f;
        s.tracks.push_back (audioTrack ("one1s.wav", 2.0, 0.25));
        s.tracks.back().muted = true;
        s.tracks.push_back (audioTrack ("one1s.wav", 2.0, 0.25));
        s.tracks.back().clips[0].muted = true;
        r.p.setSet (s);
        r.p.play();
        r.seconds (2.5);
        APP_CHECK (nearF (r.at (0, 12000), 0.0) && nearF (r.at (0, 12000 + 2400), 0.4) && nearF (r.at (0, 12000 + 12000), 0.8));
        APP_CHECK (nearF (r.at (0, 12000 + 24000 - 2400), 0.4) && nearF (r.at (0, 12000 + 24000 - 1), 0.8 / 4800.0) && r.at (0, 36000) == 0.0f);
        APP_CHECK (nearF (r.at (0, 50000), 0.5 * std::sqrt (2.0)) && nearF (r.at (1, 50000), 0.0));
        const double a = 1.5 * juce::MathConstants<double>::pi / 4.0;
        APP_CHECK (nearF (r.at (0, 74000), std::sqrt (2.0) * std::cos (a)) && nearF (r.at (1, 74000), std::sqrt (2.0) * std::sin (a)));
        APP_CHECK (r.at (0, 98000) == 0.0f && r.at (1, 98000) == 0.0f);
        const auto peaks = r.p.takePeaks();
        APP_CHECK (peaks.size() == 2 && peaks[1] > 1.0f && r.p.takePeaks()[1] == 0.0f);
    }

    {   // a track's own outputs: a pair, one channel (the mean of both sides), one that isn't there, and the master
        TestRig r (48000.0, 4);
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("stereo.wav", 0.25, 0.5));
        auto& t = s.tracks.back();
        t.ownOutputs = true;
        t.toMaster = true;
        t.outputs = { { 2, false, 0.5f }, { 3, true, 1.0f }, { 7, false, 1.0f }, { -1, false, 1.0f } };
        s.masterVolume = 0.25f;
        s.masterOutputs = { TrackOutput { 0, false, 1.0f } };
        r.p.setSet (s);
        r.p.play();
        r.seconds (0.5);
        APP_CHECK (nearF (r.at (0, 20000), 0.25) && nearF (r.at (1, 20000), 0.125));
        APP_CHECK (nearF (r.at (2, 20000), 0.5) && nearF (r.at (3, 20000), 0.25 + 0.75));
    }

    {   // Volume (all outputs): every output of the whole set's sound, before the limiter; a change glides
        TestRig r (48000.0, 6);
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("stereo.wav", 0.0, 1.0));                       // Song: 5/6 at the X32
        s.tracks.push_back (audioTrack ("one1s.wav", 0.0, 1.0));
        s.tracks.back().role = Role::Click;                                             // 3
        s.outputVolume = 0.5f;
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));
        r.p.play();
        r.seconds (0.25);
        APP_CHECK (nearF (r.at (4, 6000), 0.5) && nearF (r.at (5, 6000), 0.25) && nearF (r.at (2, 6000), 0.5));
        s.outputVolume = 2.0f;                                                          // +6 dB
        r.p.setSet (s);
        const int64 sw = r.rendered;
        r.seconds (0.25);
        APP_CHECK (nearF (r.at (4, sw + 4000), 2.0) && nearF (r.at (2, sw + 4000), 2.0));
        APP_CHECK (r.maxStep (4, sw - 10, sw + 600) < 0.02f);                           // no click at the change
        // the engine's limiter comes after it: what goes out stays under its ceiling
        app::SafetyLimiter lim;
        lim.prepare (48000.0);
        std::vector<float> out (r.out[4].begin() + sw, r.out[4].begin() + sw + 8000);
        lim.process (out.data(), (int) out.size(), true);
        float most = 0.0f;
        for (float v : out) most = std::max (most, std::abs (v));
        APP_CHECK (most <= app::SafetyLimiter::ceiling + 1.0e-6f && most > 0.8f);
        s.outputVolume = 0.0f;                                                          // -inf: silence
        r.p.setSet (s);
        const int64 off = r.rendered;
        r.seconds (0.1);
        APP_CHECK (r.at (4, off + 2000) == 0.0f && r.at (2, off + 2000) == 0.0f);
    }

    {   // by role: the X32 layout, then the concert layout while it plays (no click at the switch)
        TestRig r (48000.0, 6);
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("stereo.wav", 0.25, 1.0));                      // Song
        s.tracks.push_back (audioTrack ("one1s.wav", 0.25, 1.0));
        s.tracks.back().role = Role::Other;
        s.tracks.back().volume = 0.25f;
        s.metronome.on = true;
        s.metronome.volume = 1.0f;
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));
        r.p.play();
        r.seconds (0.75);
        APP_CHECK (nearF (r.at (4, 20000), 1.0) && nearF (r.at (5, 20000), 0.5));       // song on 5/6
        APP_CHECK (nearF (r.at (0, 20000), 0.25) && nearF (r.at (1, 20000), 0.25));     // other on 1/2
        APP_CHECK (nearF (r.at (2, 24000), 0.85, 1.0e-3) && r.at (3, 24000) == 0.0f);   // the click on 3 only (beat 2 at 0.5 s)
        APP_CHECK (r.at (2, 20000) == 0.0f && r.at (3, 20000) == 0.0f);
        r.p.setLayout (layoutNamed ("Concert"));
        const int64 sw = r.rendered;
        r.seconds (0.2);
        APP_CHECK (nearF (r.at (1, sw + 2000), 0.75) && r.at (4, sw + 2000) == 0.0f && r.at (0, sw + 2000) == 0.0f);   // song on 2 (mono)
        APP_CHECK (r.maxStep (1, sw - 10, sw + 400) < 0.02f && r.maxStep (4, sw - 10, sw + 400) < 0.02f && r.maxStep (0, sw - 10, sw + 400) < 0.02f);
        APP_CHECK (nearF (r.at (1, sw + 72), 0.25 + 0.5 * 0.5, 0.02));                  // half way through the crossfade
        r.seconds (0.1);
        APP_CHECK (nearF (r.at (0, 48000), 0.85, 1.0e-3));                              // the click on 1 now (beat 3 at 1 s)
    }

    {   // the metronome: beats on their samples through a tempo and time signature change (120 in 4/4, then 90 in 7/8)
        TestRig r;
        auto s = baseSet (dir);
        s.tempo.set ({ { 0.0, 120.0, 4, 4, false }, { 4.0, 90.0, 7, 8, false } });
        s.metronome.on = true;
        s.metronome.accent = true;
        s.metronome.volume = 1.0f;
        s.markers.push_back (region (0.0, 9.0, "A"));
        r.p.setSet (s);
        r.p.play();
        r.seconds (8.0);
        std::vector<int64> want;
        for (int i = 0; i < 8; ++i) want.push_back (i * 24000);
        for (int i = 0; 192000 + i * 16000 < 384000; ++i) want.push_back (192000 + i * 16000);
        APP_CHECK (r.onsets (0) == want);
        APP_CHECK (nearF (r.at (0, 0), 1.0) && nearF (r.at (0, 96000), 1.0) && nearF (r.at (0, 24000), 0.85));   // a bar's first beat is accented
        APP_CHECK (nearF (r.at (0, 192000), 1.0) && nearF (r.at (0, 192000 + 7 * 16000), 1.0) && nearF (r.at (0, 192000 + 6 * 16000), 0.85));
        auto h = r.p.head();
        APP_CHECK (h.playing && h.num == 7 && h.den == 8 && nearF (h.bpm, 90.0) && nearF (h.seconds, (384000 - 512) / sr));
        APP_CHECK (nearF (h.qn, 8.0 + (h.seconds - 4.0) * 1.5, 1.0e-6));

        // no accent (the default): every beat the same; 8ths in between, quieter
        s.metronome.accent = false;
        s.metronome.subdivision = 2;
        r.p.setSet (s);
        r.p.seek (0.0);
        r.clear();
        r.seconds (2.0);
        APP_CHECK (r.onsets (0) == (std::vector<int64> { 0, 12000, 24000, 36000, 48000, 60000, 72000, 84000 }));
        APP_CHECK (nearF (r.at (0, 48000), 0.85) && nearF (r.at (0, 12000), 0.4));

        // a ramp 60 -> 120 bpm over 10 s: beat n at t with 60 t + 3 t^2 = 60 n
        ShowSet s2 = baseSet (dir);
        s2.tempo.set ({ { 0.0, 60.0, 4, 4, true }, { 10.0, 120.0, 0, 0, false } });
        s2.metronome.on = true;
        r.p.setSet (s2);
        r.p.seek (0.0);
        r.clear();
        r.seconds (9.0);
        const auto on = r.onsets (0);
        APP_CHECK (on.size() >= 12);
        for (size_t n = 0; n < on.size(); ++n)
            APP_CHECK (std::abs (on[n] - (int64) std::llround (sr * (-10.0 + std::sqrt (100.0 + 20.0 * (double) n)))) <= 1);
    }

    // the voice files: a level each, so the render says which one played
    const auto voice = dir.getChildFile ("Voice");
    voice.createDirectory();
    writeWav (voice.getChildFile ("My Song.wav"), 48000.0, { constant (2400, 0.9f) });
    const char* numbers[] = { "one", "two", "three", "four" };
    for (int i = 0; i < 4; ++i) writeWav (voice.getChildFile (juce::String (numbers[i]) + ".wav"), 44100.0, { constant (2205, 0.1f * (float) (i + 1)) });
    writeWav (voice.getChildFile ("chorus.wav"), 48000.0, { constant (2400, 0.6f) });

    {   // count-in only, and the spoken count: the song's name at the region, "one .. four" over the bar before the song
        TestRig r (48000.0, 6);
        auto s = baseSet (dir);
        s.markers.push_back (region (8.0, 30.0, "My Song"));
        s.markers.push_back (region (40.0, 50.0, "No Voice Yet"));
        TimelineMarker part; part.time = 20.0; part.end = 20.0; part.name = "Chorus 2 blue";
        s.markers.push_back (part);
        s.tracks.push_back (audioTrack ("one1s.wav", 12.01, 1.0));    // a little off the bar: the song starts on bar 7 (12 s)
        s.tracks.push_back (audioTrack ("one1s.wav", 9.0, 1.0));      // a click track doesn't count
        s.tracks.back().role = Role::Click;
        s.tracks.back().muted = true;
        s.metronome.on = true;
        s.metronome.countInOnly = true;
        s.metronome.volume = 1.0f;
        s.cues.on = true;
        s.cues.folder = "Voice";
        s.cues.partNames = true;
        s.cues.volume = 0.5f;
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));
        const auto starts = r.p.songStarts();
        APP_CHECK (starts.size() == 2 && nearF (starts[0], 12.0, 1.0e-9) && nearF (starts[1], 40.0, 1.0e-9));
        r.p.seek (7.0);
        r.p.play();
        r.seconds (15.0);
        const int64 z = 7 * 48000;   // the render starts at 7 s
        std::vector<int64> clicks;
        for (int i = 0; i < 8; ++i) clicks.push_back (8 * 48000 + i * 24000 - z);
        APP_CHECK (r.onsets (2) == clicks);                                                  // 8 .. 11.5 s, none from 12 s on
        const std::vector<int64> cues { 8 * 48000 - z, 10 * 48000 - z, 10 * 48000 + 24000 - z, 11 * 48000 - z, 11 * 48000 + 24000 - z, 19 * 48000 - z };
        APP_CHECK (r.onsets (3) == cues);
        if (r.onsets (3) == cues)
        {
            APP_CHECK (nearF (r.at (3, cues[0]), 0.45) && nearF (r.at (3, cues[0] + 2399), 0.45) && r.at (3, cues[0] + 2400) == 0.0f);
            for (int i = 0; i < 4; ++i) APP_CHECK (nearF (r.at (3, cues[(size_t) i + 1] + 1200), 0.05 * (i + 1), 2.0e-3));
            APP_CHECK (nearF (r.at (3, cues[5]), 0.3));                                      // "chorus", 2 beats before its marker
        }
        APP_CHECK (r.at (2, cues[0] + 3000) == 0.0f && r.at (4, cues[0]) == 0.0f);

        // without the options: nothing spoken
        s.cues.songNames = false; s.cues.countIn = false; s.cues.partNames = false;
        r.p.setSet (s);
        r.p.seek (7.0);
        r.clear();
        r.seconds (5.0);
        APP_CHECK (r.onsets (3).empty());
    }

    {   // extra count-ins inside a song (the Timeline's Show lanes): on the Cues output, on the beats (also in 6/8 after a
        // tempo change), every beep the same (the band's REAPER beep); with the metronome and the spoken cues off
        TestRig r (48000.0, 6);
        auto s = baseSet (dir);
        s.tempo.set ({ { 0.0, 120.0, 4, 4, false }, { 20.0, 90.0, 6, 8, false } });
        s.markers.push_back (region (0.0, 40.0, "My Song"));
        s.cues.folder = "Voice";
        s.cues.volume = 1.0f;
        s.countIns.push_back ({ 4.0, 4, false });    // beeps at 4, 4.5, 5, 5.5 s
        s.countIns.push_back ({ 10.0, 3, true });    // "one, two, three" at 10, 10.5, 11 s
        s.countIns.push_back ({ 22.0, 3, false });   // in 6/8 at 90: an eighth is 1/3 s
        s.spokenWords.push_back ({ 15.0, "Chorus!" });  // the Say lane: its voice file (chorus.wav) at 15 s
        APP_CHECK (countInBeatTimes (s.tempo, s.countIns[2]).size() == 3 && nearF (countInBeatTimes (s.tempo, s.countIns[2])[2], 22.0 + 2.0 / 3.0, 1.0e-9));
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));
        r.p.play();
        r.seconds (24.0);
        const std::vector<int64> want { 192000, 216000, 240000, 264000, 480000, 504000, 528000, 720000, 1056000, 1072000, 1088000 };
        const auto got = r.onsets (3);
        // the beeps fade in over 2 ms (their first samples are below what onsets() hears): within half a millisecond
        bool same = got.size() == want.size();
        for (size_t i = 0; same && i < got.size(); ++i) same = got[i] >= want[i] && got[i] - want[i] <= 24;
        APP_CHECK (same);
        if (same)
        {
            auto peakFrom = [&] (int64 at) { float m = 0.0f; for (int64 i = at; i < at + 1920; ++i) m = std::max (m, std::abs (r.at (3, i))); return m; };
            for (int i : { 0, 1, 2, 3, 8, 9, 10 }) APP_CHECK (nearF (peakFrom (want[(size_t) i]), 0.6, 0.01));   // every beep the same: REAPER's level
            for (int i = 0; i < 3; ++i) APP_CHECK (nearF (r.at (3, want[(size_t) i + 4] + 1200), 0.1 * (i + 1), 2.0e-3));   // the voice: one, two, three
            APP_CHECK (nearF (r.at (3, 720000 + 1200), 0.6, 2.0e-3));                                                      // "Chorus!"
        }
        APP_CHECK (r.onsets (2).empty() && r.onsets (0).empty());   // not on the click or the song's outputs
    }

    {   // a spoken count lands with its vowel on the beat: a number that's quiet for its first 60 ms starts 60 ms early
        const auto late = dir.getChildFile ("VoiceLate");
        late.createDirectory();
        std::vector<float> one (48000 * 3 / 10, 0.0f);
        for (size_t i = 0; i < one.size(); ++i) one[i] = i < 2880 ? 0.02f : 0.8f;   // 60 ms soft ("w"), then loud ("un")
        writeWav (late.getChildFile ("one.wav"), 48000.0, { one });
        TestRig r (48000.0, 6);
        auto s = baseSet (dir);
        s.markers.push_back (region (0.0, 40.0, "My Song"));
        s.cues.folder = "VoiceLate";
        s.cues.volume = 1.0f;
        s.countIns.push_back ({ 4.0, 1, true });     // "one" on the beat at 4 s
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));
        r.p.play();
        r.seconds (5.0);
        const auto got = r.onsets (3);
        APP_CHECK (got.size() == 1 && ! got.empty() && std::abs (got[0] - (192000 - 2880)) <= 240);   // starts 60 ms early (within 5 ms)
        if (! got.empty()) APP_CHECK (nearF (r.at (3, 192000 + 240), 0.8, 1.0e-3));                   // loud on the beat
    }

    {   // MIDI: Hedron's notes and CCs on their samples (across block edges), a MIDI track with its offset and channel
        TestRig r;
        auto s = baseSet (dir);
        SetTrack h;
        h.kind = SetTrack::Kind::Hedron;
        TimelineItem it;
        it.start = 0.0; it.end = 60.0;
        it.notes.push_back ({ 0.5, 0.6, 60, false, 100 });          // a part
        it.notes.push_back ({ 1.0001, 1.2, 90, false, 3 });         // a flash pad, its speed in the velocity
        it.notes.push_back ({ 1.3, 1.4, 61, true, 100 });           // muted
        it.notes.push_back ({ 3.0, 20.0, 62, false, 100 });         // a long part note
        it.ccs.push_back ({ 0.2, 20, 5, 0xB0 });
        it.ccs.push_back ({ 2.5, 20, 6, 0xB0 });
        h.midiItems.push_back (it);
        s.tracks.push_back (audioTrack ("one1s.wav", 0.0, 1.0));
        s.tracks.push_back (h);
        SetTrack helix;
        helix.kind = SetTrack::Kind::Midi;
        helix.playOffset = -0.067;
        helix.midiChannel = 3;
        TimelineItem hi;
        hi.start = 0.0; hi.end = 60.0;
        hi.ccs.push_back ({ 1.0, 7, 0, 0xC0 });
        hi.ccs.push_back ({ 2.0, 9, 0, 0xC0 });
        hi.ccs.push_back ({ 2.25, 69, 2, 0xB0 });
        hi.notes.push_back ({ 2.5, 2.75, 40, false, 90 });
        helix.midiItems.push_back (hi);
        s.tracks.push_back (helix);
        r.p.setSet (s);
        r.p.play();
        r.seconds (3.0);
        auto S = [sr] (double t) { return (int64) std::llround (t * sr); };
        APP_CHECK (r.has (-1, S (0.2), [] (Msg m) { return m.isController() && m.getControllerNumber() == 20 && m.getControllerValue() == 5; }));
        APP_CHECK (r.has (-1, S (0.5), [] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == 60 && m.getVelocity() == 100; }));
        APP_CHECK (r.has (-1, S (0.6), [] (Msg m) { return m.isNoteOff() && m.getNoteNumber() == 60; }));
        APP_CHECK (r.has (-1, S (1.0001), [] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == 90 && m.getVelocity() == 3; }));
        APP_CHECK (r.has (-1, S (1.2), [] (Msg m) { return m.isNoteOff() && m.getNoteNumber() == 90; }));
        int hedronEvents = 0;
        for (const auto& e : r.midi) if (e.track == -1) ++hedronEvents;
        APP_CHECK (hedronEvents == 6);                               // 2 CCs, 2 notes on and off; the muted one and the one at 3 s not
        APP_CHECK (r.has (2, S (1.0 - 0.067), [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 7 && m.getChannel() == 3; }));
        APP_CHECK (r.has (2, S (2.0 - 0.067), [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 9; }));
        APP_CHECK (r.has (2, S (2.25 - 0.067), [] (Msg m) { return m.isController() && m.getControllerNumber() == 69 && m.getChannel() == 3; }));
        APP_CHECK (r.has (2, S (2.5 - 0.067), [] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == 40 && m.getVelocity() == 90; }));
        APP_CHECK (r.has (2, S (2.75 - 0.067), [] (Msg m) { return m.isNoteOff() && m.getNoteNumber() == 40; }));
        APP_CHECK (S (1.0 - 0.067) % 512 != 0 && r.midiCalls == 5);  // one call per block that has events

        // chase: after a jump the last song CC and the last part note go out first, and the MIDI track's program;
        // a note that sounded is ended
        r.p.seek (2.42);
        r.seconds (0.05);
        r.p.seek (2.6);
        r.clear();
        r.seconds (0.1);
        APP_CHECK (r.has (-1, 0, [] (Msg m) { return m.isController() && m.getControllerValue() == 6; }));
        APP_CHECK (r.has (-1, 0, [] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == 60 && m.getVelocity() == 100; }));
        APP_CHECK (r.has (-1, 480, [] (Msg m) { return m.isNoteOff() && m.getNoteNumber() == 60; }));
        APP_CHECK (! r.has (-1, 0, [] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == 90; }));
        APP_CHECK (r.has (2, 0, [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 9 && m.getChannel() == 3; }));
        APP_CHECK (r.has (2, 0, [] (Msg m) { return m.isNoteOff() && m.getNoteNumber() == 40; }));
        {   // a MIDI track's controllers too: each one's last value per channel after the program, oldest first;
            // no channel mode messages
            auto s3 = s;
            auto& hx = s3.tracks[2];
            hx.midiChannel = 0;
            hx.playOffset = 0.0;
            auto& cc = hx.midiItems[0].ccs;
            cc.clear();
            cc.push_back ({ 1.0, 7, 0, 0xC0 });
            cc.push_back ({ 1.1, 69, 1, 0xB0 });
            cc.push_back ({ 1.2, 52, 127, 0xB0 });
            cc.push_back ({ 1.3, 69, 3, 0xB0 });
            cc.push_back ({ 1.4, 69, 5, 0xB1 });     // channel 2
            cc.push_back ({ 1.5, 123, 0, 0xB0 });    // all notes off: not resent
            cc.push_back ({ 4.0, 69, 6, 0xB0 });     // later
            TestRig c;
            c.p.setSet (s3);
            c.p.seek (2.0);
            c.p.play();
            c.render (512);
            std::vector<juce::String> got;
            for (const auto& e : c.midi)
                if (e.track == 2 && e.at == 0)
                    got.push_back (e.m.isProgramChange() ? "pc" + juce::String (e.m.getProgramChangeNumber())
                                                         : "cc" + juce::String (e.m.getControllerNumber()) + "=" + juce::String (e.m.getControllerValue()) + "/" + juce::String (e.m.getChannel()));
            APP_CHECK (got == (std::vector<juce::String> { "pc7", "cc52=127/1", "cc69=3/1", "cc69=5/2" }));

            // a press isn't resent (each one toggles the switch again): on a Helix footswitch 4 (control 52) never;
            // on any device a controller that only ever sends one value, more than once (pressed on, then off)
            auto chased = [&] (const ShowSet& set, double at)
            {
                TestRig d;
                d.p.setSet (set);
                d.p.seek (at);
                d.p.play();
                d.render (512);
                std::vector<juce::String> out;
                for (const auto& e : d.midi)
                    if (e.track == 2 && e.at == 0 && e.m.isController())
                        out.push_back ("cc" + juce::String (e.m.getControllerNumber()) + "=" + juce::String (e.m.getControllerValue()));
                return out;
            };
            auto s4 = s3;
            s4.tracks[2].name = "Midi In Helix Jan";
            APP_CHECK (chased (s4, 2.0) == (std::vector<juce::String> { "cc69=3", "cc69=5" }));
            auto s5 = s3;
            auto& cc5 = s5.tracks[2].midiItems[0].ccs;
            cc5.push_back ({ 1.25, 52, 127, 0xB0 });     // the delay toggled off again
            cc5.push_back ({ 1.26, 20, 10, 0xB0 });      // a setting: resent with its last value
            cc5.push_back ({ 1.27, 20, 90, 0xB0 });
            std::stable_sort (cc5.begin(), cc5.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });
            APP_CHECK (chased (s5, 2.0) == (std::vector<juce::String> { "cc20=90", "cc69=3", "cc69=5" }));
        }
        // the offset counts for the chase: at 1.95 s the program change of 2.0 s has gone out already (1.933 s)
        r.p.seek (1.95);
        r.clear();
        r.seconds (0.01);
        APP_CHECK (r.has (2, 0, [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 9; }));
        r.p.seek (1.92);
        r.clear();
        r.seconds (0.005);
        APP_CHECK (r.has (2, 0, [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 7; }));
        // inside a long part note: it's sent and left on until its own end
        r.p.seek (5.0);
        r.clear();
        r.seconds (0.1);
        APP_CHECK (r.has (-1, 0, [] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == 62; }));
        int offs = 0;
        for (const auto& e : r.midi) if (e.m.isNoteOff() && e.m.getNoteNumber() == 62) ++offs;
        APP_CHECK (offs == 0);
        r.p.setFirstPadNote (61);                                    // 62 is a flash pad now: the part is 60 again
        r.p.seek (5.0);
        r.clear();
        r.seconds (0.1);
        APP_CHECK (r.has (-1, 0, [] (Msg m) { return m.isNoteOff() && m.getNoteNumber() == 62; }));
        APP_CHECK (r.has (-1, 0, [] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == 60; }));
    }

    writeWav (dir.getChildFile ("ramp3s.wav"), 48000.0, { ramp (144000) });   // value = (index + 1) / 144000

    {   // transport: stop goes back to where play started, pause stays; a loop wraps on the sample and chases
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("ramp3s.wav", 0.0, 3.0));
        SetTrack h;
        h.kind = SetTrack::Kind::Hedron;
        TimelineItem it;
        it.start = 0.0; it.end = 60.0;
        it.ccs.push_back ({ 0.1, 20, 3, 0xB0 });
        it.ccs.push_back ({ 1.5, 20, 4, 0xB0 });
        h.midiItems.push_back (it);
        s.tracks.push_back (h);
        r.p.setSet (s);
        r.p.seek (1.0);
        APP_CHECK (r.p.position() == 1.0 && ! r.p.isPlaying());
        r.render (512);
        APP_CHECK (r.at (0, 100) == 0.0f && r.p.position() == 1.0);
        r.p.play();
        APP_CHECK (r.p.isPlaying());
        r.render (5120);
        APP_CHECK (nearF (r.p.position(), 1.0 + 4608.0 / sr, 1.0e-9));
        APP_CHECK (nearF (r.at (0, 512 + 2000), (48000 + 2000 + 1) / 144000.0, 1.0e-6));
        APP_CHECK (r.maxStep (0, 500, 1200) < 0.01f);                // starting inside a clip: faded in
        r.p.pause();
        r.render (1024);
        APP_CHECK (! r.p.isPlaying() && nearF (r.p.position(), 1.0 + 5120.0 / sr, 1.0e-9));
        APP_CHECK (r.at (0, 512 + 5120 + 300) == 0.0f && r.maxStep (0, 512 + 5120 - 5, 512 + 5120 + 300) < 0.01f);   // faded out, no click
        r.p.play();
        r.render (1024);
        APP_CHECK (nearF (r.at (0, 512 + 5120 + 1024 + 1000), (48000 + 5120 + 1000 + 1) / 144000.0, 1.0e-6));
        r.p.stop();
        APP_CHECK (r.p.position() == 1.0);
        r.render (512);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 1.0 && ! r.p.head().playing);

        r.p.setLoop (1.0, 2.0, true);
        r.p.seek (1.75);
        r.p.play();
        r.clear();
        r.seconds (1.0);
        // 12000 samples to the loop's end, then from 1.0 s again
        APP_CHECK (nearF (r.at (0, 11999), (84000 + 11999 + 1) / 144000.0, 1.0e-6));
        APP_CHECK (nearF (r.at (0, 12000 + 600), (48000 + 600 + 1) / 144000.0, 1.0e-6));
        APP_CHECK (r.maxStep (0, 11990, 12600) < 0.01f);             // crossfaded, not cut
        bool chased = false, played = false;
        for (const auto& e : r.midi)
        {
            if (e.at == 12000 && e.m.isController() && e.m.getControllerValue() == 3) chased = true;
            if (e.at == 12000 + 24000 && e.m.isController() && e.m.getControllerValue() == 4) played = true;
        }
        APP_CHECK (chased && played);
        APP_CHECK (r.p.position() < 2.0 && r.p.position() >= 1.0);
        r.p.setLoop (0.0, 0.0, false);
    }

    {   // a new set while playing: the change comes without a gap or a click, the position stays
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("ramp3s.wav", 0.0, 3.0));
        s.tracks.push_back (audioTrack ("one1s.wav", 0.0, 1.0));
        r.p.setSet (s);
        r.p.play();
        r.render (10240);
        s.tracks[1].volume = 0.5f;
        r.p.setSet (s);
        r.render (10240);
        float lo = 10.0f;
        for (int64 i = 10240 - 20; i < 10240 + 400; ++i) lo = std::min (lo, r.at (0, i) - (float) (i + 1) / 144000.0f);
        APP_CHECK (lo > 0.499f && r.maxStep (0, 10240 - 20, 10240 + 400) < 0.01f);
        APP_CHECK (nearF (r.at (0, 15000), 0.5 + 15001.0 / 144000.0, 1.0e-5));
        s.tracks.erase (s.tracks.begin() + 1);
        r.p.setSet (s);
        r.render (4096);
        APP_CHECK (nearF (r.at (0, 22000), 22001.0 / 144000.0, 1.0e-5) && r.maxStep (0, 20470, 20900) < 0.01f);
    }

    writeWav (dir.getChildFile ("pad.wav"), 48000.0, { constant (4800, 0.5f) });
    writeWav (dir.getChildFile ("padlong.wav"), 44100.0, { constant (44100, 0.25f), constant (44100, 0.125f) });

    {   // sample pads: from the next block, to the Samples outputs; again = stop; hold pads until they're let go
        TestRig r (48000.0, 6);
        auto s = baseSet (dir);
        s.samplePads.push_back ({ "Bell", "pad.wav", 0.5f, false });
        s.samplePads.push_back ({ "Speech", "padlong.wav", 1.0f, true });
        s.samplePads.push_back ({ "Long", "padlong.wav", 1.0f, false });
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));                   // samples on 5/6
        r.render (512);
        r.p.triggerSample (0);
        r.p.triggerSample (7);                                       // no such pad
        r.render (8192);
        APP_CHECK (r.at (4, 511) == 0.0f && nearF (r.at (4, 512), 0.25) && nearF (r.at (5, 512 + 4799), 0.25) && r.at (4, 512 + 4800) == 0.0f);
        APP_CHECK (r.at (0, 600) == 0.0f);
        r.clear();
        r.p.triggerSample (2);
        r.render (2048);
        r.p.triggerSample (2);                                       // again: stops (a short fade)
        r.render (2048);
        APP_CHECK (nearF (r.at (4, 1000), 0.25, 1.0e-3) && nearF (r.at (5, 1000), 0.125, 1.0e-3) && r.at (4, 2048 + 200) == 0.0f && r.maxStep (4, 2040, 2300) < 0.01f);
        r.clear();
        r.p.triggerSample (1);
        r.render (2048);
        r.p.setLayout (layoutNamed ("Concert"));                     // samples on 2 (mono) now, while it sounds
        r.render (2048);
        APP_CHECK (nearF (r.at (4, 1000), 0.25, 1.0e-3) && r.at (4, 2048 + 1000) == 0.0f && nearF (r.at (1, 2048 + 1000), 0.1875, 1.0e-3));
        APP_CHECK (r.maxStep (4, 2040, 2400) < 0.01f && r.maxStep (1, 2040, 2400) < 0.01f);
        r.p.stopSample (1);
        r.render (2048);
        APP_CHECK (r.at (1, 4096 + 300) == 0.0f && r.maxStep (1, 4090, 4096 + 300) < 0.01f);
    }

    {   // a real device's way (reading in the background): a jump to a song start plays in the very next block
        writeWav (dir.getChildFile ("long.wav"), 48000.0, { constant (48000 * 60, 0.5f) });
        TestRig r (48000.0, 2, 512, false);
        auto s = baseSet (dir);
        s.markers.push_back (region (0.0, 30.0, "One"));
        s.markers.push_back (region (30.0, 100.0, "Two"));
        s.tracks.push_back (audioTrack ("long.wav", 0.0, 20.0));
        s.tracks.push_back (audioTrack ("long.wav", 30.0, 60.0));
        s.tracks.push_back (audioTrack ("nothere.wav", 30.0, 60.0));  // a missing file holds nothing up
        r.p.setSet (s);
        APP_CHECK (r.waitLoaded());
        r.p.play();
        r.render (512);
        APP_CHECK (nearF (r.at (0, 0), 0.5) && nearF (r.at (0, 511), 0.5));
        r.p.seek (30.0);
        r.render (512);
        APP_CHECK (r.at (0, 512) >= 0.5f && nearF (r.at (0, 512 + 200), 0.5) && nearF (r.at (0, 1023), 0.5));   // from its first sample
        APP_CHECK (r.p.position() == 30.0);

        // somewhere else: it may take a moment, then it fades in (no click), and plays on without a gap
        r.clear();
        r.p.seek (75.0);
        int blocks = 0;
        for (; blocks < 4000; ++blocks)
        {
            r.render (512);
            if (std::abs (r.out[0].back()) > 0.49f) break;
            std::this_thread::sleep_for (std::chrono::microseconds (500));
        }
        APP_CHECK (blocks < 4000);
        const int64 got = r.rendered;
        APP_CHECK (r.maxStep (0, 1, got) < 0.01f);
        for (int i = 0; i < 300; ++i) { r.render (512); std::this_thread::sleep_for (std::chrono::milliseconds (1)); }
        float lo = 1.0f;
        for (int64 i = got; i < r.rendered; ++i) lo = std::min (lo, r.at (0, i));
        APP_CHECK (lo > 0.49f);
        std::printf ("player: jump to a place not in memory: sound after %d blocks of 512\n", blocks);

        // and away from there to another place that isn't in memory, the reader being quicker than the next block
        // (it is: a jump wakes it at once): what was playing still fades out, it isn't cut off (a click)
        r.clear();
        r.p.seek (50.0);
        APP_CHECK (r.waitLoaded());                    // the reader has moved on to 50 s
        r.render (512);
        APP_CHECK (r.at (0, 0) > 0.49f);               // the sound from before the jump, at the start of its fade
        APP_CHECK (r.maxStep (0, 1, 512) < 0.01f);
        // the same for stop, well away from where play started (stop goes back there)
        for (int i = 0; i < 4000 && r.p.position() < 57.0; ++i)
        {
            r.render (512);
            if (i % 8 == 0) std::this_thread::sleep_for (std::chrono::microseconds (300));
        }
        APP_CHECK (r.p.position() >= 57.0 && r.out[0].back() > 0.49f);
        r.clear();
        r.p.stop();
        APP_CHECK (r.waitLoaded());
        std::this_thread::sleep_for (std::chrono::milliseconds (30));
        r.render (512);
        APP_CHECK (r.at (0, 0) > 0.49f && r.maxStep (0, 1, 512) < 0.01f && r.at (0, 511) == 0.0f);
        r.p.stop();
        r.render (512);
    }

    {   // a wide set (40 tracks in each of 30 songs, every song with 6 s of count-in): ten seconds of every song's
        // start would be far more than the 512 MB kept in memory. What is kept is cut down to what fits, not
        // further: every song's audio start is still there, and a jump to it plays in the very next block
        TestRig r (48000.0, 2, 512, false);
        auto s = baseSet (dir);
        for (int i = 0; i < 30; ++i) s.markers.push_back (region (100.0 * i, 100.0 * i + 80.0, "Song " + juce::String (i + 1)));
        for (int t = 0; t < 40; ++t)
        {
            SetTrack tr;
            tr.name = "Stem " + juce::String (t + 1);
            tr.volume = 0.02f;
            for (int i = 0; i < 30; ++i)
            {
                AudioClip c;
                c.file = "long.wav";
                c.position = 100.0 * i + 6.0;
                c.length = 50.0;
                tr.clips.push_back (c);
            }
            s.tracks.push_back (tr);
        }
        r.p.setSet (s);
        APP_CHECK (r.waitLoaded());
        const auto pre = r.p.preload();
        std::printf ("player: a wide set keeps the first %.2f s of every song, about %.0f MB\n", pre.seconds, pre.megabytes);
        APP_CHECK (pre.seconds > 6.6 && pre.seconds < 10.0);          // (10 s x 512 MB / what 10 s would take is 2.8 s: nothing of the audio)
        APP_CHECK (pre.megabytes > 420.0 && pre.megabytes <= 513.0);
        r.p.play();
        r.render (512);
        r.clear();
        r.p.seek (1706.0);
        r.render (512);
        APP_CHECK (nearF (r.at (0, 0), 40 * 0.02 * 0.5, 1.0e-3) && nearF (r.at (0, 511), 40 * 0.02 * 0.5, 1.0e-3));
        r.p.stop();
        r.render (512);
    }

    {   // speed: 3 minutes of a 10-track set
        const int n = 44100 * 30;
        std::vector<float> a ((size_t) n), b ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            a[(size_t) i] = 0.05f * (float) std::sin (i * 0.031);
            b[(size_t) i] = 0.05f * (float) std::sin (i * 0.047);
        }
        writeWav (dir.getChildFile ("song441.wav"), 44100.0, { a, b });
        writeWav (dir.getChildFile ("song48.wav"), 48000.0, { a, b });
        for (const char* file : { "song441.wav", "song48.wav" })
        {
            TestRig r (48000.0, 6, 512, true);
            auto s = baseSet (dir);
            s.metronome.on = true;
            s.markers.push_back (region (0.0, 180.0, "Long"));
            for (int t = 0; t < 10; ++t)
            {
                SetTrack tr;
                tr.role = t < 8 ? Role::Song : Role::Other;
                tr.pan = (float) (t - 5) / 10.0f;
                for (int c = 0; c < 6; ++c)
                {
                    AudioClip clip;
                    clip.file = file;
                    clip.position = c * 30.0;
                    clip.length = 30.0;
                    clip.offset = t * 0.1;
                    clip.loop = true;
                    tr.clips.push_back (clip);
                }
                s.tracks.push_back (tr);
            }
            r.p.setSet (s);
            r.p.setLayout (layoutNamed ("Rehearsal"));
            r.p.play();
            std::vector<std::vector<float>> buf (6, std::vector<float> (512));
            float* ptr[6];
            for (int c = 0; c < 6; ++c) ptr[c] = buf[(size_t) c].data();
            juce::MidiBuffer hm;
            const auto t0 = std::chrono::steady_clock::now();
            float peak = 0.0f;
            const int blocks = (int) (180.0 * 48000.0 / 512.0);
            for (int i = 0; i < blocks; ++i)
            {
                r.p.process (ptr, 6, 512, hm, nullptr);
                if (i % 64 == 0) peak = std::max (peak, std::abs (buf[4][100]));
            }
            const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            const double factor = 180.0 / secs;
            std::printf ("player: 3 min, 10 stereo tracks (%s on a 48k device), reading%s included: %.2f s = %.0fx realtime\n",
                         file, juce::String (file).contains ("441") ? " and rate conversion" : "", secs, factor);
            APP_CHECK (factor > 20.0 && peak > 0.0f);
        }

        // the audio thread's own share (the mix, from what's in memory): the first 9 s of such a set
        TestRig r (48000.0, 6, 512, false);
        auto s = baseSet (dir);
        s.metronome.on = true;
        s.markers.push_back (region (0.0, 180.0, "Long"));
        for (int t = 0; t < 10; ++t) { s.tracks.push_back (audioTrack ("song441.wav", 0.0, 30.0)); s.tracks.back().pan = (float) (t - 5) / 10.0f; }
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));
        APP_CHECK (r.waitLoaded (20000));
        r.p.play();
        std::vector<std::vector<float>> buf (6, std::vector<float> (512));
        float* ptr[6];
        for (int c = 0; c < 6; ++c) ptr[c] = buf[(size_t) c].data();
        juce::MidiBuffer hm;
        const auto t0 = std::chrono::steady_clock::now();
        const int blocks = (int) (9.0 * 48000.0 / 512.0);
        float last = 0.0f;
        for (int i = 0; i < blocks; ++i) { r.p.process (ptr, 6, 512, hm, nullptr); last = std::max (last, std::abs (buf[4][7])); }
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("player: the audio thread alone (mixing 10 stereo tracks from memory): %.0fx realtime\n", 9.0 / secs);
        APP_CHECK (last > 0.0f && 9.0 / secs > 100.0);
    }

    // real files (set HEDRON_PLAYER_MEDIA to a folder of wav / mp3 files; read only): 30 s of a few of them
    if (const auto media = juce::SystemStats::getEnvironmentVariable ("HEDRON_PLAYER_MEDIA", {}); media.isNotEmpty())
    {
        const juce::File folder (media);
        juce::Array<juce::File> files;
        for (const char* pattern : { "*.wav", "*.mp3" })
        {
            auto found = folder.findChildFiles (juce::File::findFiles, false, pattern);
            found.sort();
            for (int i = 0; i < found.size() && i < 3; ++i) files.add (found[i]);
        }
        std::printf ("player: real files from %s: %d\n", media.toRawUTF8(), files.size());
        APP_CHECK (! files.isEmpty());
        TestRig r (48000.0, 2, 512, true);
        auto s = baseSet (dir);
        s.markers.push_back (region (0.0, 60.0, "Real"));
        for (const auto& f : files)
        {
            s.tracks.push_back (audioTrack (f.getFullPathName(), 0.0, 40.0));
            s.tracks.back().clips[0].offset = 5.0;
            s.tracks.back().volume = 0.3f;
        }
        r.p.setSet (s);
        r.p.play();
        const auto t0 = std::chrono::steady_clock::now();
        r.seconds (30.0);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        float peak = 0.0f;
        bool finite = true;
        for (float v : r.out[0]) { peak = std::max (peak, std::abs (v)); finite = finite && std::isfinite (v); }
        std::printf ("player: 30 s of %d real files rendered in %.2f s (%.0fx realtime), peak %.3f\n", files.size(), secs, 30.0 / secs, peak);
        APP_CHECK (finite && peak > 0.001f && peak < 8.0f);

        // and the way a device plays them: the start in memory, then read ahead while it plays (in real time, 15 s)
        TestRig d (48000.0, 2, 512, false);
        d.p.setSet (s);
        const auto l0 = std::chrono::steady_clock::now();
        APP_CHECK (d.waitLoaded (60000));
        std::printf ("player: the songs' starts in memory after %.2f s\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - l0).count());
        d.p.play();
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 1400; ++i)
        {
            d.render (512);
            std::this_thread::sleep_until (start + std::chrono::microseconds ((int64) (i + 1) * 10667));
        }
        double worst = 0.0;
        for (size_t i = 0; i < d.out[0].size(); ++i) worst = std::max (worst, (double) std::abs (d.out[0][i] - r.out[0][i]));
        std::printf ("player: 15 s in real time against the offline render: largest difference %.6f\n", worst);
        APP_CHECK (worst < 1.0e-4);   // no gap anywhere
    }

    // an mp3 against the wav it was made from (HEDRON_PLAYER_MP3_PAIR="x.wav|x.mp3"): how far apart they play
    if (const auto pair = juce::SystemStats::getEnvironmentVariable ("HEDRON_PLAYER_MP3_PAIR", {}); pair.isNotEmpty())
    {
        TestRig r (48000.0, 4, 512, true);
        auto s = baseSet (dir);
        for (int i = 0; i < 2; ++i)
        {
            s.tracks.push_back (audioTrack (juce::StringArray::fromTokens (pair, "|", "")[i], 0.0, 4.0));
            s.tracks.back().ownOutputs = true;
            s.tracks.back().toMaster = false;
            s.tracks.back().outputs = { TrackOutput { i * 2, true, 1.0f } };
        }
        r.p.setSet (s);
        r.p.play();
        r.seconds (4.0);
        int bestLag = 0;
        double best = -1.0;
        for (int lag = -3000; lag <= 3000; ++lag)
        {
            double sum = 0.0;
            for (int i = 24000; i < 120000; i += 3) sum += (double) r.at (0, i) * r.at (2, i + lag);
            if (sum > best) { best = sum; bestLag = lag; }
        }
        std::printf ("player: the mp3 plays %d samples after its wav\n", bestLag);
        APP_CHECK (std::abs (bestLag) <= 2);
    }

    // the end of the set: playing stops there by itself (no click running on in the in-ears after the last song)
    {
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("one1s.wav", 0.0, 1.0));
        s.markers.push_back (region (0.0, 1.0, "Only song"));
        s.metronome.on = true;
        r.p.setLayout (layoutNamed ("Laptop"));
        r.p.setSet (s);
        r.p.play();
        r.seconds (0.5);
        APP_CHECK (r.p.isPlaying() && r.p.head().playing);
        r.seconds (1.5);
        APP_CHECK (! r.p.isPlaying() && ! r.p.head().playing);
        APP_CHECK (r.p.position() >= 1.0 && r.p.position() < 1.0 + 1024.0 / sr);
        float after = 0.0f;
        for (int64 i = 48000 + 2048; i < r.rendered; ++i) after = std::max (after, std::abs (r.at (0, i)));
        APP_CHECK (after == 0.0f);                                   // and the metronome with it
        // a loop inside the set keeps going past where the end would be in time
        r.p.setLoop (0.25, 0.75, true);
        r.p.seek (0.25);
        r.p.play();
        r.seconds (3.0);
        APP_CHECK (r.p.isPlaying() && r.p.position() < 0.75);
        // an empty set (nothing to end) plays on: the lights' own effects can be tried
        TestRig e;
        e.p.setSet (baseSet (dir));
        e.p.play();
        e.seconds (1.0);
        APP_CHECK (e.p.isPlaying());
    }

    // Light timing earlier: the Hedron track's events lead, the light engine's play head with them; the sound,
    // the other MIDI tracks and position() stay where they are
    {
        TestRig r;
        auto s = baseSet (dir);
        s.tracks.push_back (audioTrack ("one1s.wav", 1.0, 1.0));
        s.markers.push_back (region (0.0, 5.0, "Song"));
        SetTrack h;
        h.kind = SetTrack::Kind::Hedron;
        TimelineItem it;
        it.start = 0.0; it.end = 5.0;
        TimelineNote n;
        n.start = 1.0; n.end = 3.0; n.pitch = 40; n.velocity = 100;
        it.notes.push_back (n);
        h.midiItems.push_back (it);
        s.tracks.push_back (h);
        SetTrack m;
        m.kind = SetTrack::Kind::Midi;
        TimelineItem mi;
        mi.start = 0.0; mi.end = 5.0;
        mi.ccs.push_back ({ 1.0, 69, 2, 0xB0 });
        m.midiItems.push_back (mi);
        s.tracks.push_back (m);
        r.p.setLayout (layoutNamed ("Laptop"));
        r.p.setSet (s);
        r.p.setLightsLead (0.1);
        r.p.play();
        r.render (512);
        APP_CHECK (nearF (r.p.head().seconds, 0.1, 1.0e-9) && r.p.position() == 0.0);
        r.seconds (1.5);
        auto noteOn40 = [] (Msg x) { return x.isNoteOn() && x.getNoteNumber() == 40; };
        APP_CHECK (r.has (-1, 48000 - 4800, noteOn40));               // the lights' note 100 ms early
        APP_CHECK (r.has (2, 48000, [] (Msg x) { return x.isController() && x.getControllerNumber() == 69; }));   // the Helix on time
        APP_CHECK (r.onsets (0).size() == 1 && r.onsets (0)[0] == 48000);                                         // and the sound
        // a jump to just before the note's place: the lights are already in that part
        r.p.stop();
        r.render (512);
        r.clear();
        r.p.seek (0.95);
        r.p.play();
        r.render (512);
        APP_CHECK (r.has (-1, 0, noteOn40));
        // back to no lead: on its place again
        r.p.stop();
        r.render (512);
        r.p.setLightsLead (0.0);
        r.clear();
        r.p.seek (0.0);
        r.p.play();
        r.seconds (1.5);
        APP_CHECK (r.has (-1, 48000, noteOn40));
    }

    {   // songs left out tonight: playing passes over them, to wait at the next song that is played or to play on there
        TestRig r;
        auto s = baseSet (dir);
        auto numbered = [] (double a, double b, const char* name, int number) { auto m = region (a, b, name); m.number = number; return m; };
        s.markers.push_back (numbered (0.0, 2.0, "One", 1));
        s.markers.push_back (numbered (2.0, 4.0, "Two", 2));
        s.markers.push_back (numbered (4.0, 6.0, "Three", 3));
        s.markers.push_back (numbered (6.0, 8.0, "Four", 4));
        s.tracks.push_back (audioTrack ("long.wav", 0.0, 8.0));       // 0.5 all the way
        SetTrack h;
        h.kind = SetTrack::Kind::Hedron;
        TimelineItem it;
        it.start = 0.0; it.end = 8.0;
        for (int k = 0; k < 4; ++k) it.ccs.push_back ({ 2.0 * k, 21, k, 0xB0 });   // song selects
        h.midiItems.push_back (it);
        s.tracks.push_back (h);
        auto S = [sr = r.sr] (double t) { return (int64) std::llround (t * sr); };
        auto isSelect = [] (int v) { return [v] (Msg m) { return m.isController() && m.getControllerNumber() == 21 && m.getControllerValue() == v; }; };
        auto anySelect = [&] (int v) { for (const auto& e : r.midi) if (e.track == -1 && isSelect (v) (e.m)) return true; return false; };

        // Two is left out and One waits: playing stops when One is over, and the set stands at Three
        s.optionsFor (2).notTonight = true;
        r.p.setSet (s);
        APP_CHECK (r.waitLoaded());
        r.p.play();
        r.seconds (3.0);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 4.0 && r.p.waitStops() == 1);
        APP_CHECK (nearF (r.at (0, S (2.0) - 1), 0.5, 0.01) && r.at (0, S (2.0) + 600) == 0.0f && r.at (0, S (2.9)) == 0.0f);
        APP_CHECK (! anySelect (1) && ! anySelect (2));
        // PLAY: Three, from its start
        r.clear();
        r.p.play();
        r.seconds (1.0);
        APP_CHECK (r.p.isPlaying() && nearF (r.p.position(), 5.0, 0.02) && r.has (-1, 0, isSelect (2)) && ! anySelect (3));
        r.seconds (1.5);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 6.0);      // Three waits for Four as ever

        // One goes on: it plays on into Three without a stop, on the sample where Two would start
        s.optionsFor (1).goOn = true;
        r.p.setSet (s);
        APP_CHECK (r.waitLoaded());
        r.p.seek (0.0);
        r.render (512);
        r.clear();
        r.p.play();
        r.seconds (3.0);
        APP_CHECK (r.p.isPlaying() && nearF (r.p.position(), 5.0, 0.02));
        APP_CHECK (r.has (-1, S (2.0), isSelect (2)) && ! anySelect (3));   // (Three's song select, on the sample of the jump)
        APP_CHECK (nearF (r.at (0, S (2.0) - 1), 0.5, 0.01) && nearF (r.at (0, S (2.5)), 0.5, 0.01));
        r.seconds (1.5);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 6.0);

        // Two and Three left out, One goes on: on into Four; the last songs left out: the set ends when the one before is over
        s.optionsFor (3).notTonight = true;
        r.p.setSet (s);
        APP_CHECK (r.waitLoaded());
        r.p.seek (0.0);
        r.render (512);
        r.clear();
        r.p.play();
        r.seconds (3.0);
        APP_CHECK (r.p.isPlaying() && nearF (r.p.position(), 7.0, 0.02) && r.has (-1, S (2.0), isSelect (3)));
        s.optionsFor (4).notTonight = true;
        r.p.stop();
        r.render (512);
        r.p.setSet (s);
        APP_CHECK (r.waitLoaded());
        r.p.seek (0.0);
        r.render (512);
        r.clear();
        r.p.play();
        r.seconds (3.0);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 2.0);
        APP_CHECK (r.at (0, S (2.0) + 600) == 0.0f);

        // a song that's left out still plays when it is started itself (its own play button), and what comes then
        // follows the usual rules: Three is left out too, so on to... nothing: it stops where Three would start
        r.p.seek (2.0);
        r.render (512);
        r.clear();
        r.p.play();
        r.seconds (1.0);
        APP_CHECK (r.p.isPlaying() && nearF (r.p.position(), 3.0, 0.02));
        r.seconds (1.5);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 4.0);
    }

    {   // after a song the set waits for PLAY at the next song's start (decision 12), unless the song goes on
        TestRig r;
        auto s = baseSet (dir);
        auto numbered = [] (double a, double b, const char* name, int number) { auto m = region (a, b, name); m.number = number; return m; };
        s.markers.push_back (numbered (0.0, 2.0, "One", 1));
        s.markers.push_back (numbered (2.0, 4.0, "Two", 2));
        s.markers.push_back (numbered (4.0, 6.0, "Three", 3));
        s.tracks.push_back (audioTrack ("long.wav", 0.0, 6.0));       // rings on across the songs: 0.5 all the way
        s.metronome.on = true;                                        // a click on every beat, also right on a song's start
        s.metronome.volume = 0.5f;
        SetTrack h;
        h.kind = SetTrack::Kind::Hedron;
        TimelineItem it;
        it.start = 0.0; it.end = 6.0;
        it.ccs.push_back ({ 0.0, 21, 0, 0xB0 });                      // song selects
        it.ccs.push_back ({ 2.0, 21, 1, 0xB0 });
        it.ccs.push_back ({ 4.0, 21, 2, 0xB0 });
        it.notes.push_back ({ 0.5, 0.6, 60, false, 100 });           // song 1: part 1, part 3
        it.notes.push_back ({ 1.5, 1.6, 62, false, 100 });
        it.notes.push_back ({ 2.5, 2.6, 60, false, 100 });           // song 2: part 1 after its count-in
        it.notes.push_back ({ 4.0, 4.1, 61, false, 100 });           // song 3: a part right on its start
        h.midiItems.push_back (it);
        s.tracks.push_back (h);
        SetTrack helix;
        helix.kind = SetTrack::Kind::Midi;
        TimelineItem hi;
        hi.start = 0.0; hi.end = 6.0;
        hi.ccs.push_back ({ 0.25, 5, 0, 0xC0 });
        hi.ccs.push_back ({ 0.5, 69, 2, 0xB0 });
        hi.ccs.push_back ({ 2.0, 6, 0, 0xC0 });                       // song 2 starts with its own program
        helix.midiItems.push_back (hi);
        s.tracks.push_back (helix);
        const int helixTrack = (int) s.tracks.size() - 1;
        r.p.setSet (s);
        APP_CHECK (r.waitLoaded());
        auto S = [sr] (double t) { return (int64) std::llround (t * sr); };
        auto isSelect = [] (int v) { return [v] (Msg m) { return m.isController() && m.getControllerNumber() == 21 && m.getControllerValue() == v; }; };
        auto isPart = [] (int pitch) { return [pitch] (Msg m) { return m.isNoteOn() && m.getNoteNumber() == pitch; }; };

        r.p.play();
        r.seconds (3.0);
        // stopped on the sample where song 2 starts, and stays there
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 2.0 && r.p.waitStops() == 1);
        APP_CHECK (r.p.lastWaitEnd() == SongEnd::Between);   // the lights: what song 1 says (the default)
        APP_CHECK (nearF (r.at (0, S (2.0) - 1), 0.5, 0.26));         // (the click may be on top)
        APP_CHECK (r.at (0, S (2.0) + 200) == 0.0f && r.at (0, S (2.5)) == 0.0f);
        APP_CHECK (r.maxStep (0, S (2.0) - 2, S (2.0) + 200) < 0.02f);   // faded out, and song 2's first click didn't start
        APP_CHECK (! r.has (-1, S (2.0), isSelect (1)));              // song 2's song select waits with it
        APP_CHECK (! r.has (helixTrack, S (2.0), [] (Msg m) { return m.isProgramChange(); }));
        // PLAY goes on from there: the song select, no part note of the song before, the Helix's program for this song
        r.clear();
        r.p.play();
        r.seconds (1.0);
        APP_CHECK (r.p.isPlaying());
        APP_CHECK (r.has (-1, 0, isSelect (1)) || r.has (-1, 0, isSelect (0)));
        APP_CHECK (! r.has (-1, 0, isPart (62)) && ! r.has (-1, 0, isPart (60)));   // not song 1's last part (the chase)
        APP_CHECK (r.has (-1, S (0.5), isPart (60)));
        APP_CHECK (r.has (helixTrack, 0, [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 6; }));
        r.seconds (1.5);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 4.0 && r.p.waitStops() == 2);
        {
            // what the lights do after a song is the song's own (its region's options), told with the stop
            auto ends = s;
            ends.optionsFor (1).atEnd = SongEnd::Blackout;
            ends.optionsFor (2).atEnd = SongEnd::Hold;
            r.p.setSet (ends);
            APP_CHECK (r.waitLoaded());
            r.p.seek (0.0);
            r.render (512);
            r.p.play();
            r.seconds (3.0);
            APP_CHECK (! r.p.isPlaying() && r.p.position() == 2.0 && r.p.lastWaitEnd() == SongEnd::Blackout);
            r.p.play();
            r.seconds (2.5);
            APP_CHECK (! r.p.isPlaying() && r.p.position() == 4.0 && r.p.lastWaitEnd() == SongEnd::Hold);
            r.p.setSet (s);
            APP_CHECK (r.waitLoaded());
            r.p.seek (4.0);
            r.render (512);
        }

        // a song jump made in the very block in which the wait stops the set: the set stands at the jump's target
        {
            const int before = r.p.waitStops();
            r.p.seek (2.0);
            r.p.play();
            r.p.onWaitStopForTest = [&r] { r.p.seek (0.5); };
            r.seconds (2.5);
            r.p.onWaitStopForTest = nullptr;
            APP_CHECK (! r.p.isPlaying() && r.p.position() == 0.5 && r.p.waitStops() == before + 1);
            r.seconds (0.2);
            APP_CHECK (! r.p.isPlaying() && r.p.position() == 0.5);
            r.clear();
        }

        // a jump into a count-in while playing: the song select, and no part note until the song's own
        r.p.seek (0.0);
        r.p.play();
        r.render (4096);
        r.clear();
        r.p.seek (2.2);
        r.render (512);
        APP_CHECK (r.has (-1, 0, isSelect (1)) && ! r.has (-1, 0, isPart (62)) && ! r.p.chasedInLastBlock());
        r.clear();
        r.p.seek (1.7);                                               // inside song 1's last part: that part again
        r.render (512);
        APP_CHECK (r.has (-1, 0, isSelect (0)) && r.has (-1, 0, isPart (62)) && r.p.chasedInLastBlock());
        r.render (512);
        APP_CHECK (! r.p.chasedInLastBlock());
        r.p.stop();
        r.render (512);

        // "go on" for song 1: plays through into song 2, and waits at song 3
        s.optionsFor (1).goOn = true;
        r.p.setSet (s);
        r.clear();
        r.p.seek (0.0);
        r.p.play();
        r.seconds (3.0);
        APP_CHECK (r.p.isPlaying() && r.has (-1, S (2.0), isSelect (1)) && nearF (r.p.position(), 3.0, 0.02));
        r.seconds (1.5);
        APP_CHECK (! r.p.isPlaying() && r.p.position() == 4.0);
        // a loop that is running isn't stopped by a song that waits
        r.p.setLoop (3.5, 4.5, true);
        r.p.seek (3.6);
        r.p.play();
        r.seconds (1.5);
        APP_CHECK (r.p.isPlaying());
        r.p.setLoop (0.0, 0.0, false);
        r.p.stop();
        r.render (512);

        // HELIX AGAIN: the devices' state at the place once more, standing still or playing; nothing for the lights
        r.p.seek (1.0);
        r.render (512);
        r.clear();
        r.p.resendMidi();
        r.render (512);
        APP_CHECK (r.has (helixTrack, 0, [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 5; }));
        APP_CHECK (r.has (helixTrack, 0, [] (Msg m) { return m.isController() && m.getControllerNumber() == 69 && m.getControllerValue() == 2; }));
        int lights = 0;
        for (const auto& e : r.midi) if (e.track == -1) ++lights;
        APP_CHECK (lights == 0 && r.p.position() == 1.0 && ! r.p.isPlaying());
        r.clear();
        r.render (512);
        APP_CHECK (r.midi.empty());                                   // once
        r.p.seek (2.0);                                               // standing on a song's start: what the song starts with
        r.render (512);
        r.clear();
        r.p.resendMidi();
        r.render (512);
        APP_CHECK (r.has (helixTrack, 0, [] (Msg m) { return m.isProgramChange() && m.getProgramChangeNumber() == 6; }));
    }

    {   // a hold pad started again while it sounds (a second note-on, no note-off between): no click
        TestRig r (48000.0, 6);
        auto s = baseSet (dir);
        writeWav (dir.getChildFile ("padramp.wav"), 48000.0, { ramp (48000) });
        s.samplePads.push_back ({ "Speech", "padramp.wav", 1.0f, true });
        r.p.setSet (s);
        r.p.setLayout (layoutNamed ("Rehearsal"));                    // samples on 5/6
        r.render (512);
        r.p.triggerSample (0);
        r.render (4096);
        r.p.triggerSample (0);
        r.render (4096);
        APP_CHECK (nearF (r.at (4, 512 + 2000), 2001.0 / 48000.0, 1.0e-3) && r.p.sampleSounding (0));
        APP_CHECK (nearF (r.at (4, 512 + 4096 + 2000), 2001.0 / 48000.0, 1.0e-3));   // from its start again
        APP_CHECK (r.maxStep (4, 512 + 4096 - 10, 512 + 4096 + 400) < 0.01f);   // (it was 0.25 to 0: a click)
        r.p.stopSample (0);
        r.render (2048);
        APP_CHECK (! r.p.sampleSounding (0) && r.at (4, r.rendered - 1) == 0.0f);
    }

    // a real set (HEDRON_RPP_FILES): what one change on the Set tab costs the message thread (the player compiles
    // the whole set again), and what an undo step holds
    for (const auto& path : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_FILES", {}), ";", {}))
    {
        ShowSet s;
        RppImportReport rep;
        juce::String err;
        if (path.trim().isEmpty() || ! importRpp (juce::File (path.trim()), s, rep, err)) continue;
        s.cues.on = false;
        TestRig r (48000.0, 6, 512, false);
        r.p.setLayout (layoutNamed ("Rehearsal"));
        r.p.setSet (s);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 20; ++i) { s.tracks[0].volume = 0.5f + 0.01f * (float) i; r.p.setSet (s); }
        const double each = (juce::Time::getMillisecondCounterHiRes() - t0) / 20.0;
        size_t notes = 0, ccs = 0, clips = 0;
        for (const auto& t : s.tracks) { clips += t.clips.size(); for (const auto& it : t.midiItems) { notes += it.notes.size(); ccs += it.ccs.size(); } }
        const double stepMb = (double) (notes * sizeof (TimelineNote) + ccs * sizeof (TimelineCC) + clips * sizeof (AudioClip) + s.markers.size() * sizeof (TimelineMarker)) * 2.0 / 1.0e6;
        std::printf ("player: %s: a change takes %.1f ms on the message thread; %d notes, an undo step holds about %.2f MB\n",
                     juce::File (path.trim()).getFileNameWithoutExtension().toRawUTF8(), each, (int) notes, stepMb);
        APP_CHECK (each < 250.0);
    }

    {   // the audio lanes: silence at a file's start, Start at its first sound, moving clips; the count-in then leads
        // straight into the music
        using namespace sl::app;
        auto silent = constant (48000 * 3, 0.0f);
        for (size_t i = 0; i < silent.size(); i += 7) silent[i] = 0.001f;            // a noise floor at -60 dB: silence all the same
        auto quiet = silent;
        for (int i = 0; i < 48000 * 2; ++i) quiet.push_back (0.5f * std::sin ((float) i * 0.05f) + (i == 0 ? 0.5f : 0.0f));
        const auto quietFile = dir.getChildFile ("quiet start.wav"), loudFile = dir.getChildFile ("loud start.wav"), laterFile = dir.getChildFile ("later start.wav");
        writeWav (quietFile, 48000.0, { quiet });
        writeWav (loudFile, 48000.0, { constant (48000, 0.5f) });
        auto later = constant (48000 * 4, 0.0f);
        for (int i = 0; i < 48000; ++i) later.push_back (0.3f);
        writeWav (laterFile, 48000.0, { later });
        APP_CHECK (nearF (firstSoundAt (quietFile), 3.0, 1.0e-4) && nearF (leadingSilence (quietFile), 3.0 - kFirstSoundRoom, 1.0e-4));
        APP_CHECK (nearF (leadingSilence (loudFile), 0.0) && nearF (firstSoundAt (loudFile), 0.0) && nearF (leadingSilence (laterFile), 4.0 - kFirstSoundRoom, 1.0e-4));
        APP_CHECK (nearF (leadingSilence (quietFile, 3.5), 0.0) && nearF (leadingSilence (quietFile, 1.0), 2.0 - kFirstSoundRoom, 1.0e-4));   // from a point in it
        APP_CHECK (firstSoundAt (dir.getChildFile ("missing.wav")) < 0.0 && nearF (leadingSilence (dir.getChildFile ("missing.wav")), 0.0));
        AudioOverview ov;
        APP_CHECK (makeAudioOverview (quietFile, ov) && nearF (ov.firstSound, 3.0, 1.0e-4) && nearF (ov.lengthSeconds, 5.0, 1.0e-4));
        APP_CHECK (ov.peakBetween (0.0, 2.9) < 0.002f && ov.peakBetween (3.1, 4.0) > 0.45f && ov.peakBetween (6.0, 7.0) == 0.0f);

        // the sums: a rate of 2 plays two file seconds per second
        AudioClip c;
        c.position = 10.0; c.length = 10.0; c.offset = 1.0; c.rate = 2.0;
        APP_CHECK (nearF (clipSilence (c, 9.0), (9.0 - kFirstSoundRoom - 1.0) / 2.0) && nearF (clipSilence (c, 0.5), 0.0) && nearF (clipSilence (c, -1.0), 0.0));
        cutClipStart (c, 2.0);
        APP_CHECK (nearF (c.position, 10.0) && nearF (c.offset, 5.0) && nearF (c.length, 8.0));
        cutClipStart (c, 100.0);   // never all of it
        APP_CHECK (c.length > 0.0 && nearF (c.length, 0.01));
        APP_CHECK (nearF (commonSkip ({ 4.8, 4.79, 5.0 }), 4.79) && nearF (commonSkip ({ 4.8, 0.1 }), 0.0) && nearF (commonSkip ({ 4.8, -1.0 }), 0.0) && nearF (commonSkip ({}), 0.0));

        // a new song from a file with 3 s of silence: 120 BPM, two bars of count-in (4 s), the sound on bar 3
        auto set = baseSet (dir);
        set.metronome.on = true;
        set.metronome.countInOnly = true;
        set.metronome.volume = 1.0f;
        NewSong how { 120.0, 4, 4, 2 };
        NewFile song { quietFile, 5.0, Role::Song, true };
        NewFile stem { laterFile, 5.0, Role::Samples, true };
        addSong (set, "Quiet", { song, stem }, 4.0, &how);
        const auto keys = songClips (set, 0);
        APP_CHECK (keys.size() == 2 && nearF (keys[0].position, 4.0) && nearF (keys[1].position, 4.0) && songOfClips (set, keys) == 0);
        SetDocument doc;
        doc.replace (set);
        auto edit = [&doc] (const juce::String& name, const std::function<juce::String (ShowSet&)>& fn)
        {
            auto next = doc.get();
            const auto problem = fn (next);
            if (problem.isEmpty()) doc.edit (name, [&] (ShowSet& x) { x = next; });
            return problem;
        };
        auto clipOf = [&doc] (const ClipKey& k) { const auto* cl = findClip (doc.get(), k); return cl != nullptr ? *cl : AudioClip {}; };
        const std::vector<double> firsts { firstSoundAt (quietFile), firstSoundAt (laterFile) };
        // together: both by the least silence (they stay in sync); each: by its own
        double cut = 0.0;
        APP_CHECK (edit ("Start at the first sound", [&] (ShowSet& x) { return startAtFirstSound (x, keys, firsts, true, &cut); }).isEmpty());
        APP_CHECK (nearF (cut, 3.0 - kFirstSoundRoom, 1.0e-4) && nearF (clipOf (keys[0]).offset, 3.0 - kFirstSoundRoom, 1.0e-4) && nearF (clipOf (keys[1]).offset, 3.0 - kFirstSoundRoom, 1.0e-4));
        APP_CHECK (nearF (clipOf (keys[0]).position, 4.0) && nearF (clipOf (keys[0]).length, 5.0 - (3.0 - kFirstSoundRoom), 1.0e-4));
        APP_CHECK (doc.undo() && nearF (clipOf (keys[0]).offset, 0.0) && doc.redo() && nearF (clipOf (keys[1]).offset, 3.0 - kFirstSoundRoom, 1.0e-4));
        APP_CHECK (doc.undo());
        APP_CHECK (edit ("Start at the first sound", [&] (ShowSet& x) { return startAtFirstSound (x, keys, firsts, false, &cut); }).isEmpty());
        APP_CHECK (nearF (clipOf (keys[0]).offset, 3.0 - kFirstSoundRoom, 1.0e-4) && nearF (clipOf (keys[1]).offset, 4.0 - kFirstSoundRoom, 1.0e-4) && nearF (cut, 4.0 - kFirstSoundRoom, 1.0e-4));
        APP_CHECK (edit ("Start at the first sound", [&] (ShowSet& x) { return startAtFirstSound (x, keys, { firstSoundAt (quietFile, clipOf (keys[0]).offset),
                                                                                                             firstSoundAt (laterFile, clipOf (keys[1]).offset) }, true); }).isNotEmpty());   // nothing left to cut
        APP_CHECK (doc.undo());

        // moving: offsets kept, never before 0, one step each
        std::vector<ClipKey> moved;
        APP_CHECK (edit ("Move audio clips", [&] (ShowSet& x) { return moveClips (x, keys, 0.5, &moved); }).isEmpty());
        APP_CHECK (moved.size() == 2 && nearF (moved[0].position, 4.5) && nearF (clipOf (moved[0]).offset, 0.0) && clipOf (moved[1]).file == keys[1].file);
        const auto firstMove = moved;
        APP_CHECK (edit ("Move audio clips", [&] (ShowSet& x) { return moveClips (x, firstMove, -100.0, &moved); }).isEmpty() && nearF (moved[0].position, 0.0) && nearF (moved[1].position, 0.0));
        APP_CHECK (doc.undo());
        APP_CHECK (nearF (clipOf (firstMove[0]).position, 4.5));
        APP_CHECK (doc.undo());
        APP_CHECK (nearF (clipOf (keys[0]).position, 4.0) && nearF (clipOf (keys[1]).position, 4.0));
        APP_CHECK (edit ("Move audio clips", [&] (ShowSet& x) { return moveClips (x, { { 0, 99.0, "nothing.wav" } }, 1.0); }).isNotEmpty());

        // played: the count-in clicks (two bars from the region), then the music on bar 3, before and after the cut
        auto render = [&] (const ShowSet& x, std::vector<int64>& clicks, int64& music)
        {
            TestRig r (48000.0, 6);
            r.p.setLayout (layoutNamed ("Rehearsal"));
            r.p.setSet (x);
            r.p.play();
            r.seconds (9.0);
            clicks = r.onsets (2);
            const auto sound = r.onsets (4, 2000, 0.05f);
            music = sound.empty() ? -1 : sound.front();
        };
        std::vector<int64> clicks;
        int64 music = -1;
        render (doc.get(), clicks, music);
        APP_CHECK (clicks.size() == 8 && clicks.front() == 0 && music == 7 * 48000);      // before: 3 s of nothing after the count-in
        APP_CHECK (edit ("Start at the first sound", [&] (ShowSet& x) { return startAtFirstSound (x, { keys[0] }, { firsts[0] }, true); }).isEmpty());
        render (doc.get(), clicks, music);
        const int64 room = (int64) std::llround (kFirstSoundRoom * 48000.0);
        APP_CHECK (clicks.size() == 8 && clicks.front() == 0 && clicks.back() == 3 * 48000 + 24000);
        APP_CHECK (music == 4 * 48000 + room);                                         // after: the count-in leads into the music
        std::printf ("  audio lanes: music %.3f s after the count-in's first click (2 bars at 120 = 4 s, plus %.0f ms of room)\n",
                     (double) music / 48000.0, kFirstSoundRoom * 1000.0);

        // a new song made with the silence left out: the same, from the start
        auto fresh = baseSet (dir);
        NewFile skipped = song;
        skipped.skip = commonSkip ({ leadingSilence (quietFile) });
        addSong (fresh, "Quiet", { skipped }, 4.0, &how);
        const auto k2 = songClips (fresh, 0);
        APP_CHECK (k2.size() == 1 && nearF (findClip (fresh, k2[0])->offset, 3.0 - kFirstSoundRoom, 1.0e-4) && nearF (findClip (fresh, k2[0])->length, 2.0 + kFirstSoundRoom, 1.0e-4));
    }

    dir.deleteRecursively();
}
