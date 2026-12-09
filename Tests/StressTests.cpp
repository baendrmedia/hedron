// Stress tests of the player and the set with a big, gig-sized set (Tests/StressSet.h): not part of the normal run.
//
//   HEDRON_STRESS_DIR=<folder>   where the set is made (several GB, kept between runs; delete it when done)
//   HEDRON_STRESS=<parts>        which parts, comma separated; default: gen,open,jumps,storm,save,render
//                                  gen       make the media and the .hedronset (once)
//                                  open      loading: time to read the set, to compile it, until everything is in memory
//                                  jumps     a jump to every song's start while playing: sound in the next block
//                                  storm     200 random jumps in 10 s on a real-time thread: stuck notes, clicks, block times
//                                  save      saving, autosave text, 50 edits and their undo memory while the set plays
//                                  render    the whole set offline at 44.1 kHz: every click, every MIDI event, the audio in place
//                                  render48  the same on a 48 kHz device (everything through the rate converter)
//                                  leak      two minutes of jumps through every song, three rounds: memory after each
//                                  wide      16 stereo tracks per song: the 512 MB limit on what's kept of the songs' starts
//
// Results are printed ("stress: ...") and appended to <folder>/results.txt.

#include "AppTests.h"
#include "StressSet.h"
#include "../Source/AppHost.h"

#include <atomic>
#include <chrono>
#include <random>
#include <thread>

#if JUCE_MAC
 #include <mach/mach.h>
#endif

using namespace sl;

namespace
{

using int64 = juce::int64;
using Clock = std::chrono::steady_clock;

juce::String whole (double v) { return juce::String (juce::roundToInt (v)); }

double secondsSince (Clock::time_point t) { return std::chrono::duration<double> (Clock::now() - t).count(); }

/** The memory the process really uses, in MB (macOS: its footprint; elsewhere 0). */
double memoryMB()
{
   #if JUCE_MAC
    task_vm_info_data_t info;
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info (mach_task_self(), TASK_VM_INFO, (task_info_t) &info, &count) == KERN_SUCCESS)
        return (double) info.phys_footprint / (1024.0 * 1024.0);
   #endif
    return 0.0;
}

juce::File resultsFile;

void say (const juce::String& line)
{
    std::printf ("stress: %s\n", line.toRawUTF8());
    std::fflush (stdout);
    if (resultsFile != juce::File()) resultsFile.appendText (line + "\n");
}

struct Ev
{
    int64 at; int track; juce::uint8 st, d1, d2;
    bool operator< (const Ev& o) const { return std::tie (at, track, st, d1, d2) < std::tie (o.at, o.track, o.st, o.d1, o.d2); }
    bool operator== (const Ev& o) const { return at == o.at && track == o.track && st == o.st && d1 == o.d1 && d2 == o.d2; }
};

void collect (std::vector<Ev>& into, int64 blockStart, int track, const juce::MidiBuffer& mb)
{
    for (const auto meta : mb)
    {
        const auto* d = meta.data;
        into.push_back ({ blockStart + meta.samplePosition, track, d[0], d[1], (juce::uint8) (meta.numBytes > 2 ? d[2] : 0) });
    }
}

/** Every note-on has its note-off: the notes still sounding at the end of a list of events (in the order sent). */
int soundingAtEnd (const std::vector<Ev>& events, int* doubled = nullptr)
{
    std::map<std::tuple<int, int, int>, int> on;
    int twice = 0;
    for (const auto& e : events)
    {
        const int kind = e.st & 0xf0;
        const auto key = std::make_tuple (e.track, e.st & 0x0f, (int) e.d1);
        if (kind == 0x90 && e.d2 > 0) { if (on[key]++ > 0) ++twice; }
        else if (kind == 0x80 || kind == 0x90) { if (on[key] > 0) --on[key]; }
    }
    int left = 0;
    for (const auto& [k, n] : on) left += n;
    if (doubled != nullptr) *doubled = twice;
    return left;
}

/** A thread that calls process() like an audio device would: a block every block's length, and how long each took. */
struct FakeDevice
{
    AppPlayer& p;
    const double sr;
    const int block, outs;
    std::atomic<bool> run { true };
    std::atomic<double> worstMs { 0.0 }, worstGapMs { 0.0 };
    std::atomic<int64> blocks { 0 };
    bool record = false;
    std::vector<std::vector<float>> out;
    std::vector<Ev> midi;                      // in the order sent
    std::vector<double> blockPos;              // the position of each recorded block
    std::thread thread;

    FakeDevice (AppPlayer& player, double rate, int blockSize, int numOuts, bool rec)
        : p (player), sr (rate), block (blockSize), outs (numOuts), record (rec), out ((size_t) numOuts)
    {
        thread = std::thread ([this] { loop(); });
    }

    ~FakeDevice() { stop(); }
    void stop() { run.store (false); if (thread.joinable()) thread.join(); }
    void resetWorst() { worstMs.store (0.0); worstGapMs.store (0.0); }

    void loop()
    {
        std::vector<std::vector<float>> buf ((size_t) outs, std::vector<float> ((size_t) block));
        std::vector<float*> ptr;
        for (auto& b : buf) ptr.push_back (b.data());
        juce::MidiBuffer hm;
        auto next = Clock::now();
        const auto period = std::chrono::duration_cast<Clock::duration> (std::chrono::duration<double> (block / sr));
        int64 done = 0;
        while (run.load())
        {
            const auto t0 = Clock::now();
            p.process (ptr.data(), outs, block, hm, [&] (int track, const juce::MidiBuffer& mb) { if (record) collect (midi, done, track, mb); });
            const double ms = secondsSince (t0) * 1000.0;
            if (ms > worstMs.load()) worstMs.store (ms);
            if (record)
            {
                collect (midi, done, -1, hm);
                blockPos.push_back (p.position());
                for (int c = 0; c < outs; ++c) out[(size_t) c].insert (out[(size_t) c].end(), buf[(size_t) c].begin(), buf[(size_t) c].end());
            }
            done += block;
            blocks.store (done / block);
            next += period;
            const auto now = Clock::now();
            if (now > next)
            {
                const double late = std::chrono::duration<double> (now - next).count() * 1000.0;
                if (late > worstGapMs.load()) worstGapMs.store (late);
                next = now;
            }
            std::this_thread::sleep_until (next);
        }
    }
};

bool waitLoaded (AppPlayer& p, double seconds)
{
    const auto t0 = Clock::now();
    while (! p.loaded() && secondsSince (t0) < seconds) std::this_thread::sleep_for (std::chrono::milliseconds (2));
    return p.loaded();
}

//==============================================================================
void stressOpen (int& failures, const stress::BigSet& big)
{
    const double before = memoryMB();
    auto t0 = Clock::now();
    ShowSet loaded;
    juce::String error;
    APP_CHECK (loadSet (big.set.file, loaded, error));
    const double tRead = secondsSince (t0);
    say ("open: the .hedronset (" + juce::String (big.set.file.getSize() / 1024) + " KB) read in " + juce::String (tRead * 1000.0, 1) + " ms");
    APP_CHECK (loaded.tracks.size() == big.set.tracks.size() && loaded.markers.size() == big.set.markers.size());

    for (const double rate : { 44100.0, 48000.0 })
    {
        const double m0 = memoryMB();
        {
            AppPlayer p;
            p.setLayout (stress::layout6());
            p.prepare (rate, 512, 6);
            t0 = Clock::now();
            p.setSet (loaded);
            const double tSet = secondsSince (t0);
            APP_CHECK (waitLoaded (p, 120.0));
            const double tLoaded = secondsSince (t0);
            const double m1 = memoryMB();
            t0 = Clock::now();
            for (int i = 0; i < 10; ++i) p.setSet (loaded);
            const double tAgain = secondsSince (t0) / 10.0;
            const auto pre = p.preload();
            say ("open at " + whole (rate) + " Hz: the first " + juce::String (pre.seconds, 1) + " s from every song's region start are kept in memory, about " + whole (pre.megabytes)
                 + " MB counted as stereo");
            say ("open at " + whole (rate) + " Hz: the set compiled for the player in " + juce::String (tSet * 1000.0, 1) + " ms (again, nothing new to read: "
                 + juce::String (tAgain * 1000.0, 1) + " ms), everything in memory after " + juce::String (tLoaded, 2) + " s, memory +"
                 + whole (m1 - m0) + " MB (" + whole (m1) + " MB in all)");
            APP_CHECK (p.songStarts().size() == (size_t) stress::kSongs);
        }
        say ("open at " + whole (rate) + " Hz: after closing the player " + whole (memoryMB()) + " MB (before the first " + whole (before) + " MB)");
    }
}

//==============================================================================
/** One block rendered by hand. */
struct Hand
{
    AppPlayer& p;
    int outs, block;
    std::vector<std::vector<float>> buf;
    std::vector<float*> ptr;
    juce::MidiBuffer hm;
    Hand (AppPlayer& player, int numOuts, int blockSize) : p (player), outs (numOuts), block (blockSize), buf ((size_t) numOuts, std::vector<float> ((size_t) blockSize))
    {
        for (auto& b : buf) ptr.push_back (b.data());
    }
    void run (int blocks = 1) { for (int i = 0; i < blocks; ++i) p.process (ptr.data(), outs, block, hm, {}); }
    float peak (int ch, int from = 0, int to = -1) const
    {
        float m = 0.0f;
        for (int i = from; i < (to < 0 ? block : to); ++i) m = std::max (m, std::abs (buf[(size_t) ch][(size_t) i]));
        return m;
    }
};

void stressJumps (int& failures, const stress::BigSet& big)
{
    const double sr = 44100.0;
    const int block = 512;
    AppPlayer p;                       // as on a device: the loader thread reads, process() never waits
    p.setLayout (stress::layout6());
    p.prepare (sr, block, 6);
    p.setSet (big.set);
    APP_CHECK (waitLoaded (p, 120.0));
    Hand h (p, 6, block);
    p.play();
    h.run (4);

    // every song, in an order that jumps far: its region's start (count-in: the click and the spoken name), the
    // audio's start, and three seconds into the audio. The very next block has the sound.
    const auto& songs = big.truth.songs;
    int clickOk = 0, nameOk = 0, startOk = 0, insideOk = 0;
    double worstStart = 0.0, worstInside = 0.0;
    for (int n = 0; n < stress::kSongs; ++n)
    {
        const int i = (n * 17) % stress::kSongs;
        const auto& st = songs[(size_t) i];
        const int64 frames = (int64) std::llround (st.end * sr) - (int64) std::llround (st.start * sr);
        const double tol = st.mp3 ? 0.02 : 2.0e-5;

        p.seek (st.region);
        h.run();
        if (std::abs (h.buf[4][0]) > 0.3f) ++clickOk;          // the click's first sample on the region's first
        if (h.peak (5) > 0.01f) ++nameOk;                      // the spoken name
        h.run (3);

        p.seek (st.start);
        h.run();
        double worst = 0.0;
        for (int k = 0; k < block; ++k)
            for (int c = 0; c < 2; ++c)
                worst = std::max (worst, (double) std::abs (h.buf[(size_t) c][(size_t) k] - stress::backingValue (st.freq, c, k, frames)));
        if (worst < tol && h.peak (0, 300) > 0.05f) ++startOk;
        else std::printf ("  song %d (%s): start differs by %.5f, peak %.3f\n", i + 1, st.mp3 ? "mp3" : "wav", worst, h.peak (0, 300));
        if (! st.mp3) worstStart = std::max (worstStart, worst);
        h.run (3);

        p.seek (st.start + 3.0);                                // inside the song: fades in over 10 ms, then it's there
        h.run();
        const int64 at = (int64) std::llround ((st.start + 3.0) * sr) - (int64) std::llround (st.start * sr);
        worst = 0.0;
        for (int k = 460; k < block; ++k)
            for (int c = 0; c < 2; ++c)
                worst = std::max (worst, (double) std::abs (h.buf[(size_t) c][(size_t) k] - stress::backingValue (st.freq, c, at + k, frames)));
        if (worst < tol && h.peak (0) > 0.05f) ++insideOk;
        else std::printf ("  song %d (%s): 3 s in differs by %.5f, peak %.3f\n", i + 1, st.mp3 ? "mp3" : "wav", worst, h.peak (0));
        if (! st.mp3) worstInside = std::max (worstInside, worst);
        h.run (3);
    }
    say ("jumps: 40 song starts while playing, sound in the very next block: click " + juce::String (clickOk) + "/40, spoken name " + juce::String (nameOk)
         + "/40, the song's first block right " + juce::String (startOk) + "/40, 3 s into the song " + juce::String (insideOk) + "/40 (wav: worst difference "
         + juce::String (std::max (worstStart, worstInside), 6) + ")");
    APP_CHECK (clickOk == 40 && nameOk == 40 && startOk == 40 && insideOk == 40);
    APP_CHECK (p.isPlaying());

    // a jump to the middle of a song isn't in memory: how long until the sound is there (a block every 11.6 ms)
    FakeDevice dev (p, sr, block, 6, false);
    std::mt19937 rng (7);
    double worstWav = 0.0, worstMp3 = 0.0;
    for (int n = 0; n < 24; ++n)
    {
        const auto& st = songs[(size_t) ((n * 7 + 3) % stress::kSongs)];
        const double to = st.start + 30.0 + std::uniform_real_distribution<double> (0.0, st.end - st.start - 60.0) (rng);
        const auto t0 = Clock::now();
        p.seek (to);
        while (! p.loaded() && secondsSince (t0) < 5.0) std::this_thread::sleep_for (std::chrono::milliseconds (1));
        (st.mp3 ? worstMp3 : worstWav) = std::max (st.mp3 ? worstMp3 : worstWav, secondsSince (t0) * 1000.0);
        std::this_thread::sleep_for (std::chrono::milliseconds (60));
    }
    dev.stop();
    say ("jumps: to the middle of a song (not in memory): its next 5 s read after at most " + whole (worstWav) + " ms (wav), "
         + whole (worstMp3) + " ms (mp3); the longest block took " + juce::String (dev.worstMs.load(), 3) + " ms");
    APP_CHECK (worstWav < 1500.0 && worstMp3 < 1500.0);
}

//==============================================================================
void stressStorm (int& failures, const stress::BigSet& big)
{
    const double sr = 44100.0;
    const int block = 512;
    AppPlayer p;
    p.setLayout (stress::layout6());
    p.prepare (sr, block, 6);
    p.setFirstPadNote (96);
    p.setSet (big.set);
    APP_CHECK (waitLoaded (p, 120.0));
    const double m0 = memoryMB();

    FakeDevice dev (p, sr, block, 6, true);
    p.play();
    std::this_thread::sleep_for (std::chrono::milliseconds (300));
    std::mt19937 rng (11);
    const double length = big.set.length();
    const auto t0 = Clock::now();
    for (int n = 0; n < 200; ++n)
    {
        // a third to song starts, a third near part changes (notes sounding), a third anywhere
        const auto& st = big.truth.songs[(size_t) (rng() % stress::kSongs)];
        double to = std::uniform_real_distribution<double> (0.0, length - 5.0) (rng);
        if (n % 3 == 0) to = n % 2 == 0 ? st.region : st.start;
        if (n % 3 == 1) to = st.parts[rng() % st.parts.size()] + std::uniform_real_distribution<double> (-0.02, 0.3) (rng);
        p.seek (std::max (0.0, to));
        const int pad = n % 10 == 9 ? (int) (rng() % 8) : -1;   // now and then a sample pad on top (pads 7 and 8 play while held)
        if (pad >= 0) p.triggerSample (pad);
        std::this_thread::sleep_until (t0 + std::chrono::milliseconds (50 * (n + 1)));
        if (pad >= 6) p.stopSample (pad);
    }
    const double took = secondsSince (t0);
    std::this_thread::sleep_for (std::chrono::milliseconds (400));
    APP_CHECK (p.isPlaying());
    p.stop();
    std::this_thread::sleep_for (std::chrono::milliseconds (200));
    dev.stop();

    int doubled = 0;
    const int left = soundingAtEnd (dev.midi, &doubled);
    int ons = 0;
    for (const auto& e : dev.midi) if ((e.st & 0xf0) == 0x90) ++ons;

    // clicks in the sound: everything but the metronome is smooth by construction (sines, soft ends), so the biggest
    // step from one sample to the next is small; a jump crossfades over 3 ms, a clip joins over 10 ms
    const double twoPi = juce::MathConstants<double>::twoPi;
    const double fade = 1.0 / (0.003 * sr);                                            // the 3 ms crossfade's slope
    const double songSine = stress::kAmp * twoPi * (110.0 + 4.0 * (stress::kSongs - 1)) * 1.5 / sr;
    const double sampleSine = 0.2 * 0.8 * twoPi * 990.0 * 1.25 / sr, padSine = 0.2 * 0.9 * twoPi * 550.0 * 1.25 / sr;
    const double allowedSong = 2.0 * songSine + 2.0 * stress::kAmp * fade + 0.005;
    const double allowedSamples = 2.0 * sampleSine + 2.0 * padSine + 2.0 * 0.34 * fade + 0.005;
    double worstStep[6] = {};
    for (int c = 0; c < 6; ++c)
        for (size_t i = 1; i < dev.out[(size_t) c].size(); ++i)
            worstStep[c] = std::max (worstStep[c], (double) std::abs (dev.out[(size_t) c][i] - dev.out[(size_t) c][i - 1]));
    float songPeak = 0.0f;
    for (float v : dev.out[0]) songPeak = std::max (songPeak, std::abs (v));
    if (juce::SystemStats::getEnvironmentVariable ("HEDRON_STRESS_VERBOSE", {}).isNotEmpty())
    {
        for (int c = 0; c < 6; ++c)
        {
            if (c == 4) continue;
            std::vector<std::pair<float, size_t>> top;
            for (size_t i = 1; i < dev.out[(size_t) c].size(); ++i)
                if (const float d = std::abs (dev.out[(size_t) c][i] - dev.out[(size_t) c][i - 1]); d > 0.02f) top.push_back ({ d, i });
            std::sort (top.begin(), top.end(), [] (const auto& x, const auto& y) { return x.first > y.first; });
            size_t last = 0;
            int shown = 0;
            for (const auto& [d, i] : top)
            {
                if (shown > 0 && (i > last ? i - last : last - i) < 2000) continue;
                last = i;
                std::printf ("    step %.3f on output %d at sample %d of block %d (%.3f -> %.3f), the block's position %.3f s, the one before %.3f s\n", d, c + 1,
                             (int) (i % (size_t) block), (int) (i / (size_t) block), dev.out[(size_t) c][i - 1], dev.out[(size_t) c][i],
                             dev.blockPos[i / (size_t) block], dev.blockPos[std::max<size_t> (1, i / (size_t) block) - 1]);
                if (++shown >= 4) break;
            }
        }
        std::map<std::tuple<int, int, int>, int> on;
        for (const auto& e : dev.midi)
        {
            const auto key = std::make_tuple (e.track, e.st & 0x0f, (int) e.d1);
            if ((e.st & 0xf0) == 0x90 && on[key]++ > 0) std::printf ("    started twice: track %d note %d at sample %lld\n", e.track, e.d1, (long long) e.at);
            if ((e.st & 0xf0) == 0x80 && on[key] > 0) --on[key];
        }
    }
    // how much of the time the song's outputs were silent (waiting for audio that wasn't in memory)
    int64 silent = 0;
    for (size_t b = 0; b + (size_t) block <= dev.out[0].size(); b += (size_t) block)
    {
        float m = 0.0f;
        for (size_t i = b; i < b + (size_t) block; ++i) m = std::max (m, std::abs (dev.out[0][i]));
        if (m < 1.0e-4f) silent += block;
    }

    say ("storm: 200 jumps in " + juce::String (took, 1) + " s while playing: " + juce::String (ons) + " note-ons sent, " + juce::String (left)
         + " left sounding (" + juce::String (doubled)
         + " times the lights' part note was sent again while it sounded: the chase after a jump); longest block " + juce::String (dev.worstMs.load(), 3) + " ms, latest block "
         + juce::String (dev.worstGapMs.load(), 1) + " ms late");
    say ("storm: biggest step between two samples: song " + juce::String (std::max (worstStep[0], worstStep[1]), 4) + ", samples and pads "
         + juce::String (std::max (worstStep[2], worstStep[3]), 4) + ", cues and guide " + juce::String (worstStep[5], 4) + " (the sines themselves and the fades allow "
         + juce::String (allowedSong, 4) + " on the song's outputs, " + juce::String (allowedSamples, 4) + " on the samples'); song outputs silent " + juce::String ((double) silent / sr, 2) + " s of "
         + juce::String ((double) dev.out[0].size() / sr, 1) + " s; memory " + whole (memoryMB() - m0) + " MB more than before");
    APP_CHECK (left == 0);
    APP_CHECK (songPeak > 0.1f);
    APP_CHECK (std::max (worstStep[0], worstStep[1]) < allowedSong && std::max (worstStep[2], worstStep[3]) < allowedSamples);
    APP_CHECK (worstStep[5] < 0.25);
    APP_CHECK (dev.worstMs.load() < 5.0);
}

//==============================================================================
void stressSave (int& failures, const stress::BigSet& big)
{
    const double sr = 44100.0;
    const int block = 512;
    SetDocument doc;
    AppPlayer p;
    p.setLayout (stress::layout6());
    p.prepare (sr, block, 6);
    doc.onChanged = [&p] (const ShowSet& s) { p.setSet (s); };   // as the app does on every change
    doc.replace (big.set);
    APP_CHECK (waitLoaded (p, 120.0));

    FakeDevice dev (p, sr, block, 6, true);
    p.seek (big.truth.songs[20].start + 20.0);
    p.play();
    std::this_thread::sleep_for (std::chrono::milliseconds (500));
    dev.resetWorst();

    // saving: the text, the file (with the .bak), reading it back
    const auto file = big.set.file.getSiblingFile ("Save test.hedronset");
    auto t0 = Clock::now();
    const auto text = setToText (doc.get());
    const double tText = secondsSince (t0);
    juce::String error;
    t0 = Clock::now();
    APP_CHECK (writeSetText (text, file, error));
    const double tWrite = secondsSince (t0);
    t0 = Clock::now();
    APP_CHECK (saveSet (doc.get(), file, error));
    const double tSave = secondsSince (t0);
    t0 = Clock::now();
    APP_CHECK (writeSetText (text, juce::File (file.getFullPathName() + ".autosave"), error, false));
    const double tAuto = secondsSince (t0);
    ShowSet back;
    t0 = Clock::now();
    APP_CHECK (loadSet (file, back, error));
    const double tLoad = secondsSince (t0);
    APP_CHECK (setToText (back) == text);
    say ("save: the set as text " + juce::String (tText * 1000.0, 1) + " ms (" + juce::String (text.getNumBytesAsUTF8() / 1024) + " KB), written in "
         + juce::String (tWrite * 1000.0, 1) + " ms; Save in all " + juce::String (tSave * 1000.0, 1) + " ms; the autosave's file " + juce::String (tAuto * 1000.0, 1)
         + " ms; read back " + juce::String (tLoad * 1000.0, 1) + " ms; while playing, longest block " + juce::String (dev.worstMs.load(), 3) + " ms");
    APP_CHECK (dev.worstMs.load() < 5.0);
    for (auto* ext : { "", ".bak", ".autosave" }) juce::File (file.getFullPathName() + ext).deleteFile();

    // 50 edits (a volume, a clip moved, a flash hit added), each one compiled for the player as the app does
    dev.resetWorst();
    const double m0 = memoryMB();
    double worstEdit = 0.0, sumEdit = 0.0;
    for (int n = 0; n < 50; ++n)
    {
        t0 = Clock::now();
        doc.edit ("Edit " + juce::String (n), [n] (ShowSet& s)
        {
            if (n % 3 == 0) s.tracks[0].volume = 0.5f + 0.01f * (float) n;
            if (n % 3 == 1) s.tracks[1].clips[(size_t) n].position += 0.25;
            if (n % 3 == 2)
            {
                auto& item = s.tracks[5].midiItems[(size_t) (n % 40)];
                TimelineNote note;
                note.start = item.start + 10.0 + n; note.end = note.start + 0.1; note.pitch = 100;
                item.notes.push_back (note);
            }
        });
        const double t = secondsSince (t0);
        worstEdit = std::max (worstEdit, t);
        sumEdit += t;
    }
    const double m1 = memoryMB();
    say ("undo: 50 edits while playing: " + juce::String (sumEdit / 50.0 * 1000.0, 1) + " ms each (longest " + juce::String (worstEdit * 1000.0, 1)
         + " ms), memory +" + juce::String (m1 - m0, 1) + " MB = " + juce::String ((m1 - m0) / 50.0, 2) + " MB a step; longest block "
         + juce::String (dev.worstMs.load(), 3) + " ms");
    APP_CHECK (dev.worstMs.load() < 5.0);
    APP_CHECK (m1 - m0 < 100.0);
    APP_CHECK (worstEdit < 0.1);
    t0 = Clock::now();
    int undone = 0;
    while (doc.undo()) ++undone;
    const double tUndo = secondsSince (t0);
    APP_CHECK (undone == 50);
    APP_CHECK (setToText (doc.get()) == text);
    {
        // the sound through all of it (a volume change crossfades over 3 ms): no step bigger than the sine's own and
        // the fade's, no block without the song
        dev.stop();
        const double songSine = stress::kAmp * juce::MathConstants<double>::twoPi * (110.0 + 4.0 * 20) * 1.5 / sr;
        const double allowed = 2.0 * songSine + 2.0 * stress::kAmp / (0.003 * sr) + 0.003;
        double worst = 0.0;
        for (int c = 0; c < 2; ++c)
            for (size_t i = (size_t) (0.4 * sr); i < dev.out[(size_t) c].size(); ++i)
                worst = std::max (worst, (double) std::abs (dev.out[(size_t) c][i] - dev.out[(size_t) c][i - 1]));
        int silentBlocks = 0;
        for (size_t b = (size_t) (0.4 * sr / block) + 1; (b + 1) * (size_t) block <= dev.out[0].size(); ++b)
        {
            float peak = 0.0f;
            for (size_t i = b * (size_t) block; i < (b + 1) * (size_t) block; ++i) peak = std::max (peak, std::abs (dev.out[0][i]));
            if (peak < 0.02f) ++silentBlocks;
        }
        say ("save and undo: the song's sound through the saves, 50 edits and 50 undos: biggest step " + juce::String (worst, 4) + " (allowed " + juce::String (allowed, 4)
             + "), blocks without the song " + juce::String (silentBlocks) + " of " + juce::String ((int) (dev.out[0].size() / (size_t) block)));
        APP_CHECK (worst < allowed && silentBlocks == 0);
    }
    say ("undo: all 50 taken back in " + whole (tUndo * 1000.0) + " ms, the set is the one it was; still playing: " + juce::String (p.isPlaying() ? "yes" : "no"));
    APP_CHECK (p.isPlaying());
    p.stop();
}

//==============================================================================
void stressRender (int& failures, const stress::BigSet& big, double sr)
{
    const int block = 512, outs = 6;
    const bool exact = sr == stress::kFileRate;   // the files' own rate: the backing tracks come out sample for sample
    AppPlayer p;
    p.setNonRealtime (true);
    p.setLayout (stress::layout6());
    p.prepare (sr, block, outs);
    p.setFirstPadNote (96);
    p.setSet (big.set);
    auto toS = [sr] (double t) { return (int64) std::llround (t * sr); };
    const auto& T = big.truth;
    const double length = big.set.length();
    const int64 total = toS (length);

    // what has to come out
    std::vector<Ev> expected;
    for (const auto& m : T.midi) expected.push_back ({ std::max<int64> (0, toS (m.time)), m.track, m.st, m.d1, m.d2 });
    for (size_t i = 0; i + 1 < expected.size(); i += 1)   // a note's end is at least a sample after its start
        if ((expected[i].st & 0xf0) == 0x90 && (expected[i + 1].st & 0xf0) == 0x80 && expected[i + 1].at <= expected[i].at) expected[i + 1].at = expected[i].at + 1;
    std::sort (expected.begin(), expected.end());
    std::vector<int64> beats;
    for (double b : T.beats) if (toS (b) < total) beats.push_back (toS (b));

    Hand h (p, outs, block);
    std::vector<Ev> got;
    std::vector<int64> clickOnsets;
    int64 quiet = 100000;
    const int64 quietNeeded = (int64) (0.030 * sr);
    size_t nextBeat = 0;
    int beatsRight = 0, beatsWrong = 0;
    struct SongCheck { double worst = 0.0, late = 0.0, inPhase = 0.0, quadrature = 0.0; int64 checked = 0; float peak = 0.0f; };
    std::vector<SongCheck> checks ((size_t) stress::kSongs);
    size_t songAt = 0;
    double memMin = 1.0e9, memMax = 0.0, memFirst = 0.0;
    std::vector<double> memSeries;
    int64 nextMem = 0;
    const int64 fadeIn = toS (stress::kFadeInSec) + 2, fadeOut = toS (stress::kFadeOutSec) + 2;

    const auto t0 = Clock::now();
    p.play();
    int64 pos = 0;
    while (p.isPlaying() || pos == 0)
    {
        p.process (h.ptr.data(), outs, block, h.hm, [&] (int track, const juce::MidiBuffer& mb) { collect (got, pos, track, mb); });
        collect (got, pos, -1, h.hm);

        // the click (output 5): at every beat's sample the click's first sample, and a new click only on a beat
        const float* click = h.buf[4].data();
        while (nextBeat < beats.size() && beats[nextBeat] < pos + block)
        {
            const int64 k = beats[nextBeat] - pos;
            if (k >= 0) { if (std::abs (click[k]) > 0.3f) ++beatsRight; else ++beatsWrong; }
            ++nextBeat;
        }
        for (int k = 0; k < block; ++k)
        {
            if (std::abs (click[k]) > 1.0e-4f) { if (quiet >= quietNeeded && pos + k < total) clickOnsets.push_back (pos + k); quiet = 0; }
            else ++quiet;
        }

        // the song (outputs 1/2): the backing track's own samples at their place
        while (songAt < T.songs.size() && toS (T.songs[songAt].end) <= pos) ++songAt;
        if (songAt < T.songs.size())
        {
            const auto& st = T.songs[songAt];
            auto& ck = checks[songAt];
            const int64 s0 = toS (st.start), s1 = toS (st.end);
            const int64 frames = (int64) std::llround (st.end * stress::kFileRate) - (int64) std::llround (st.start * stress::kFileRate);
            for (int k = 0; k < block; ++k)
            {
                const int64 at = pos + k;
                if (at < s0 + fadeIn || at >= s1 - fadeOut) continue;
                ck.peak = std::max (ck.peak, std::abs (h.buf[0][(size_t) k]));
                if (! exact) continue;
                const double d0 = std::abs (h.buf[0][(size_t) k] - stress::backingValue (st.freq, 0, at - s0, frames));
                const double d1 = std::abs (h.buf[1][(size_t) k] - stress::backingValue (st.freq, 1, at - s0, frames));
                const double d = std::max (d0, d1);
                ck.worst = std::max (ck.worst, d);
                // where the tone sits in time, whatever a codec did to its level: its phase against the file's
                const double ph = juce::MathConstants<double>::twoPi * st.freq * (double) (at - s0) / stress::kFileRate;
                ck.inPhase += h.buf[0][(size_t) k] * std::sin (ph);
                ck.quadrature += h.buf[0][(size_t) k] * std::cos (ph);
                if (at >= s1 - toS (30.0)) ck.late = std::max (ck.late, d);
                ++ck.checked;
            }
        }

        pos += block;
        if (pos >= nextMem)
        {
            const double m = memoryMB();
            if (nextMem == 0) memFirst = m;
            else { memMin = std::min (memMin, m); memMax = std::max (memMax, m); memSeries.push_back (m); }
            nextMem += toS (60.0);
        }
        if (pos > total + toS (30.0)) break;   // (it should have stopped at the end by itself)
    }
    const double took = secondsSince (t0);
    const juce::String tag = "render " + juce::String (sr / 1000.0, 1) + " kHz: ";
    say (tag + juce::String (length / 60.0, 1) + " min of set in " + juce::String (took, 1) + " s = " + whole (length / took)
         + "x realtime; stopped by itself at " + juce::String (p.position(), 3) + " s (the set ends at " + juce::String (length, 3) + ")");
    APP_CHECK (! p.isPlaying() && std::abs (p.position() - length) < 0.05);
    auto memAt = [&] (double part) { return memSeries.empty() ? 0.0 : memSeries[std::min (memSeries.size() - 1, (size_t) (part * (double) memSeries.size()))]; };
    say (tag + "memory " + whole (memFirst) + " MB at the start, between " + whole (memMin) + " and " + whole (memMax) + " MB over the set (after 10 min " + whole (memAt (10.0 / (length / 60.0)))
         + ", a quarter in " + whole (memAt (0.25)) + ", halfway " + whole (memAt (0.5)) + ", three quarters " + whole (memAt (0.75)) + ", at the end " + whole (memAt (1.0)) + " MB)");
    APP_CHECK (memMax - memMin < 40.0);

    // the click
    int expectedOnsets = 0;
    for (size_t i = 0; i < beats.size(); ++i) if (i == 0 || beats[i] - beats[i - 1] > quietNeeded + toS (0.013)) ++expectedOnsets;
    int onBeat = 0;
    for (int64 o : clickOnsets) if (std::binary_search (beats.begin(), beats.end(), o)) ++onBeat;
    int lateBeats = 0, lateRight = 0;   // the last five songs on their own: any drift would show there
    const int64 lateFrom = toS (T.songs[(size_t) stress::kSongs - 5].region);
    for (int64 o : clickOnsets) if (o >= lateFrom) { ++lateBeats; if (std::binary_search (beats.begin(), beats.end(), o)) ++lateRight; }
    say (tag + juce::String ((int) beats.size()) + " beats: the click's first sample on " + juce::String (beatsRight) + " of them (" + juce::String (beatsWrong)
         + " missing); " + juce::String ((int) clickOnsets.size()) + " clicks heard after silence, " + juce::String (onBeat) + " exactly on a beat's sample (expected "
         + juce::String (expectedOnsets) + "); in the last five songs " + juce::String (lateRight) + " of " + juce::String (lateBeats));
    APP_CHECK (beatsWrong == 0 && beatsRight == (int) beats.size());
    APP_CHECK (onBeat == (int) clickOnsets.size() && (int) clickOnsets.size() == expectedOnsets);

    // the MIDI
    std::sort (got.begin(), got.end());
    size_t same = 0;
    for (size_t i = 0; i < std::min (got.size(), expected.size()); ++i) if (got[i] == expected[i]) ++same;
    int hedronEvents = 0;
    for (const auto& e : got) if (e.track < 0) ++hedronEvents;
    say (tag + juce::String ((int) expected.size()) + " MIDI events expected (" + juce::String (T.flashHits) + " flash hits, " + juce::String (T.partNotes)
         + " part notes, Helix programs, CC 69 and notes), " + juce::String ((int) got.size()) + " sent (" + juce::String (hedronEvents) + " to the lights), "
         + juce::String ((int) same) + " at exactly their sample; sounding at the end: " + juce::String (soundingAtEnd (got)));
    APP_CHECK (got.size() == expected.size() && same == expected.size());
    if (same != expected.size())
        for (size_t i = 0, shown = 0; i < std::min (got.size(), expected.size()) && shown < 8; ++i)
            if (! (got[i] == expected[i]))
            {
                std::printf ("    #%d expected %lld tr %d %02x %d %d, got %lld tr %d %02x %d %d\n", (int) i, (long long) expected[i].at, expected[i].track, expected[i].st,
                             expected[i].d1, expected[i].d2, (long long) got[i].at, got[i].track, got[i].st, got[i].d1, got[i].d2);
                ++shown;
            }
    APP_CHECK (soundingAtEnd (got) == 0);

    // the audio
    double worstWav = 0.0, worstMp3 = 0.0, worstLate = 0.0, offWav = 0.0, offMp3 = 0.0;   // off: samples early or late
    int silentSongs = 0;
    for (size_t i = 0; i < checks.size(); ++i)
    {
        (T.songs[i].mp3 ? worstMp3 : worstWav) = std::max (T.songs[i].mp3 ? worstMp3 : worstWav, checks[i].worst);
        if (i + 5 >= checks.size() && ! T.songs[i].mp3) worstLate = std::max (worstLate, checks[i].late);
        if (checks[i].peak < 0.2f) ++silentSongs;
        const double off = std::abs (std::atan2 (checks[i].quadrature, checks[i].inPhase)) / (juce::MathConstants<double>::twoPi * T.songs[i].freq / stress::kFileRate);
        (T.songs[i].mp3 ? offMp3 : offWav) = std::max (T.songs[i].mp3 ? offMp3 : offWav, off);
    }
    if (exact)
    {
        say (tag + "the backing tracks against their files, every sample of every song: worst difference " + juce::String (worstWav, 7) + " (wav, 24 bit; the last 30 s of the last wav songs "
             + juce::String (worstLate, 7) + "), " + juce::String (worstMp3, 4) + " (mp3, what the codec does); each song's tone against its file in time: wav off by at most "
             + juce::String (offWav, 4) + " samples, mp3 by " + juce::String (offMp3, 4));
        APP_CHECK (worstWav < 2.0e-5 && worstMp3 < 0.03);
        APP_CHECK (offWav < 0.01 && offMp3 < 0.1);
    }
    say (tag + "songs without sound: " + juce::String (silentSongs));
    APP_CHECK (silentSongs == 0);
}

//==============================================================================
/** Memory over time: playing on a 48 kHz device (every file through the rate converter), a jump four times a second,
    three times through every song (its region's start, its audio's start, the middle, 12 s before the end). After
    the first round every file has been opened: the second and third mustn't add anything. */
void stressLeak (int& failures, const stress::BigSet& big)
{
    const double sr = 48000.0;
    const int block = 512;
    AppPlayer p;
    p.setLayout (stress::layout6());
    p.prepare (sr, block, 6);
    p.setSet (big.set);
    APP_CHECK (waitLoaded (p, 120.0));
    const double m0 = memoryMB();
    FakeDevice dev (p, sr, block, 6, false);
    p.play();
    double after[3] = {};
    for (int round = 0; round < 3; ++round)
    {
        for (int i = 0; i < stress::kSongs; ++i)
        {
            const auto& st = big.truth.songs[(size_t) ((i * 17) % stress::kSongs)];
            for (const double to : { st.region, st.start, (st.start + st.end) * 0.5, st.end - 12.0 })
            {
                p.seek (to);
                if (i % 5 == 0) p.triggerSample (i % 8);
                std::this_thread::sleep_for (std::chrono::milliseconds (250));
            }
        }
        after[round] = memoryMB();
    }
    APP_CHECK (p.isPlaying());
    p.stop();
    std::this_thread::sleep_for (std::chrono::milliseconds (100));
    dev.stop();
    say ("leak: 480 jumps over 2 min on a 48 kHz device, three rounds through every song: memory " + whole (m0) + " MB with the set loaded, " + whole (after[0])
         + " after the first round (every file opened once), " + whole (after[1]) + " after the second, " + whole (after[2]) + " after the third; longest block "
         + juce::String (dev.worstMs.load(), 3) + " ms");
    APP_CHECK (after[2] - after[0] < 8.0);
}

//==============================================================================
/** The same set with 15 more stereo tracks in every song (stems): more than the 512 MB the songs' starts may take. */
void stressWide (int& failures, const stress::BigSet& big)
{
    const double sr = 44100.0;
    const int block = 512;
    auto set = big.set;
    for (int k = 1; k <= 15; ++k)
    {
        SetTrack stem;
        stem.name = "Stem " + juce::String (k);
        stem.role = Role::Song;
        stem.volume = 0.05f;
        for (const auto& c : big.set.tracks[0].clips)
        {
            auto copy = c;
            copy.offset = (double) k;          // its own place in the file: its own audio in memory
            copy.length = c.length - (double) k;
            stem.clips.push_back (copy);
        }
        set.tracks.push_back (stem);
    }

    const double m0 = memoryMB();
    AppPlayer p;
    p.setLayout (stress::layout6());
    p.prepare (sr, block, 6);
    auto t0 = Clock::now();
    p.setSet (set);
    APP_CHECK (waitLoaded (p, 300.0));
    const double tLoaded = secondsSince (t0);
    const auto pre = p.preload();
    const double m1 = memoryMB();
    say ("wide: 16 stereo tracks and a guide in each of 40 songs: the first " + juce::String (pre.seconds, 1) + " s of every song kept (about " + whole (pre.megabytes)
         + " MB counted as stereo), in memory after " + juce::String (tLoaded, 1) + " s, memory +" + whole (m1 - m0) + " MB");
    APP_CHECK (pre.megabytes <= 520.0 && m1 - m0 < 700.0);

    // a jump straight to every song's audio start: it's in memory, the very next block has it
    {
        Hand h (p, 6, block);
        p.play();
        h.run (2);
        int ok = 0;
        for (int n = 0; n < stress::kSongs; ++n)
        {
            const auto& st = big.truth.songs[(size_t) ((n * 17) % stress::kSongs)];
            p.seek (st.start);
            h.run();
            if (h.peak (0, 300) > 0.05f) ++ok;
            h.run (2);
        }
        say ("wide: a jump to each of the 40 songs' audio starts while playing: sound in the very next block for " + juce::String (ok));
        APP_CHECK (ok == stress::kSongs);
        p.pause();
        h.run (2);
    }

    // The three songs with the longest count-in, as on a device: PgDn to the song (click, name), and the audio comes
    // in on its first sample after the count-in; then on past what is kept, read ahead as it plays
    std::vector<int> slow;
    for (int i = 0; i < stress::kSongs; ++i) slow.push_back (i);
    std::sort (slow.begin(), slow.end(), [&] (int a, int b2)
    {
        const auto& x = big.truth.songs[(size_t) a]; const auto& y = big.truth.songs[(size_t) b2];
        return x.start - x.region > y.start - y.region;
    });
    slow.resize (3);
    FakeDevice dev (p, sr, block, 6, true);
    p.play();
    std::this_thread::sleep_for (std::chrono::milliseconds (200));
    for (int i : slow)
    {
        const auto& st = big.truth.songs[(size_t) i];
        p.seek (st.region);
        std::this_thread::sleep_for (std::chrono::milliseconds ((int) ((st.start - st.region + 4.0) * 1000.0)));
    }
    p.stop();
    std::this_thread::sleep_for (std::chrono::milliseconds (100));
    dev.stop();
    int clean = 0;
    for (int i : slow)
    {
        const auto& st = big.truth.songs[(size_t) i];
        bool ok = true, seen = false;
        for (size_t b2 = 0; b2 < dev.blockPos.size(); ++b2)
        {
            const double at = dev.blockPos[b2];
            if (at < st.start + 0.02 || at > st.start + 3.5) continue;
            seen = true;
            float peak = 0.0f;
            for (size_t k = b2 * (size_t) block; k < (b2 + 1) * (size_t) block; ++k) peak = std::max (peak, std::abs (dev.out[0][k]));
            if (peak < 0.05f) ok = false;
        }
        if (seen && ok) ++clean;
    }
    say ("wide: a jump to the song (its count-in, up to " + juce::String (big.truth.songs[(size_t) slow[0]].start - big.truth.songs[(size_t) slow[0]].region, 1)
         + " s) for 3 songs: the audio came in on time and played on without a gap for " + juce::String (clean) + "; 17 audio tracks, longest block "
         + juce::String (dev.worstMs.load(), 3) + " ms");
    APP_CHECK (clean == 3);
    APP_CHECK (dev.worstMs.load() < 5.0);
}

} // namespace

void runStressTests (int& failures)
{
    const auto dirName = juce::SystemStats::getEnvironmentVariable ("HEDRON_STRESS_DIR", {});
    if (dirName.isEmpty()) return;
    const juce::File dir (dirName);
    dir.createDirectory();
    resultsFile = dir.getChildFile ("results.txt");
    const auto parts = juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_STRESS", "gen,open,jumps,storm,save,render"), ",", {});
    say ("---- " + juce::Time::getCurrentTime().toString (true, true) + "  " + parts.joinIntoString (","));

    auto t0 = Clock::now();
    const auto big = stress::buildBigSet (dir);
    const double length = big.set.length();
    int clips = 0, events = 0;
    for (const auto& t : big.set.tracks) { clips += (int) t.clips.size(); for (const auto& it : t.midiItems) events += (int) (it.notes.size() + it.ccs.size()); }
    say ("set: " + juce::String (stress::kSongs) + " songs, " + juce::String (length / 60.0, 1) + " min, " + juce::String (clips) + " audio clips, "
         + juce::String (events) + " notes and control changes (" + juce::String (big.truth.flashHits) + " flash hits), " + juce::String ((int) big.set.tempo.points().size())
         + " tempo points, " + juce::String ((int) big.truth.beats.size()) + " beats, " + juce::String ((int) big.set.markers.size()) + " markers");

    juce::String error;
    t0 = Clock::now();
    const bool made = stress::writeBigSet (big, error);
    APP_CHECK (made);
    if (! made) { say ("couldn't make the set: " + error); return; }
    if (secondsSince (t0) > 1.0)
    {
        juce::int64 bytes = 0;
        for (const auto& f : dir.findChildFiles (juce::File::findFiles, true)) bytes += f.getSize();
        say ("gen: media written in " + whole (secondsSince (t0)) + " s, " + juce::String ((double) bytes / (1024.0 * 1024.0 * 1024.0), 2) + " GB");
    }

    if (parts.contains ("open")) stressOpen (failures, big);
    if (parts.contains ("jumps")) stressJumps (failures, big);
    if (parts.contains ("storm")) stressStorm (failures, big);
    if (parts.contains ("save")) stressSave (failures, big);
    if (parts.contains ("render")) stressRender (failures, big, 44100.0);
    if (parts.contains ("render48")) stressRender (failures, big, 48000.0);
    if (parts.contains ("leak")) stressLeak (failures, big);
    if (parts.contains ("wide")) stressWide (failures, big);
}
