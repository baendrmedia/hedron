#include "AppTests.h"
#include "../Source/AppRecord.h"
#include "../Source/RppImport.h"

#include <cmath>

// Recording (REC): the recorder fed by a made-up audio callback, no device.

using namespace sl;

namespace
{
using int64 = juce::int64;

/** A made-up interface: numIn inputs whose samples are exact 24-bit values (k / 2^23), different per input. */
struct Feed
{
    int numIn, block;
    double sr;
    int64 sent = 0;
    std::vector<std::vector<float>> in;
    std::vector<std::vector<float>> all;     // everything fed, per input
    juce::Random random { 42 };

    Feed (int inputs, int blockSize = 512, double rate = 48000.0) : numIn (inputs), block (blockSize), sr (rate), in ((size_t) inputs), all ((size_t) inputs)
    {
        for (auto& c : in) c.resize ((size_t) block);
    }

    /** One block; spans as the player would report them (one span: the whole block at `pos`). */
    void run (TakeRecorder& r, double pos, bool playing, const std::vector<AppPlayer::Span>& more = {})
    {
        for (int c = 0; c < numIn; ++c)
            for (int i = 0; i < block; ++i)
            {
                const int k = random.nextInt (16000000) - 8000000;
                in[(size_t) c][(size_t) i] = (float) k / 8388608.0f;
                all[(size_t) c].push_back (in[(size_t) c][(size_t) i]);
            }
        std::vector<const float*> ptrs;
        for (auto& c : in) ptrs.push_back (c.data());
        std::vector<AppPlayer::Span> spans { { 0, pos, playing } };
        for (const auto& s : more) spans.push_back (s);
        r.process (ptrs.data(), numIn, block, spans.data(), (int) spans.size());
        sent += block;
    }
};

std::vector<float> readWav (const juce::File& f, double* rate = nullptr, int* bits = nullptr)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) return {};
    if (rate != nullptr) *rate = r->sampleRate;
    if (bits != nullptr) *bits = (int) r->bitsPerSample;
    juce::AudioBuffer<float> b (1, (int) r->lengthInSamples);
    r->read (&b, 0, (int) r->lengthInSamples, 0, true, false);
    return std::vector<float> (b.getReadPointer (0), b.getReadPointer (0) + b.getNumSamples());
}

ShowSet twoSongs()
{
    ShowSet s;
    s.tempo.set ({ { 0.0, 120.0, 4, 4 } });
    TimelineMarker a; a.region = true; a.number = 1; a.name = "Blutmond"; a.time = 0.0; a.end = 60.0;
    TimelineMarker b; b.region = true; b.number = 2; b.name = "Nachtfalter"; b.time = 60.0; b.end = 120.0;
    s.markers = { a, b };
    SetTrack t; t.name = "Backing"; t.kind = SetTrack::Kind::Audio;
    AudioClip c; c.file = "/nowhere/backing.wav"; c.position = 0.0; c.length = 120.0;
    t.clips.push_back (c);
    s.tracks.push_back (t);
    return s;
}

TakeRecorder::Options optionsIn (const juce::File& root, std::vector<TakeRecorder::Input> inputs)
{
    TakeRecorder::Options o;
    o.root = root;
    o.setName = "Post Void";
    o.place = "Rehearsal X32";
    o.interfaceName = "X-USB";
    o.inputs = std::move (inputs);
    o.sampleRate = 48000.0;
    return o;
}
}

void runRecordTests (int& failures)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-record-tests");
    root.deleteRecursively();
    root.createDirectory();

    // the take's folder and files
    {
        const juce::Time t (2026, 11, 7, 20, 31, 5, 0, true);   // (months from 0: 7 December)
        APP_CHECK (TakeRecorder::folderName (t, "Post Void", "Rehearsal X32") == "2026-12-07 20.31 Post Void (Rehearsal X32)");
        APP_CHECK (TakeRecorder::folderName (t, "AC/DC: Live?", "Club \"Tor\"") == "2026-12-07 20.31 AC-DC- Live- (Club -Tor-)");
        APP_CHECK (TakeRecorder::folderName (t, "", "") == "2026-12-07 20.31 New set");
        APP_CHECK (TakeRecorder::fileName ({ 0, "Kick" }) == "01 Kick.wav");
        APP_CHECK (TakeRecorder::fileName ({ 11, "OH L/R" }) == "12 OH L-R.wav");
        APP_CHECK (TakeRecorder::fileName ({ 2, "" }) == "03 Input 3.wav");
    }

    // disk time left: channels x rate x 3 bytes a second
    {
        APP_CHECK (std::abs (TakeRecorder::secondsLeft ((int64) 16 * 48000 * 3 * 3600, 16, 48000.0) - 3600.0) < 1.0e-6);
        APP_CHECK (std::abs (TakeRecorder::secondsLeft ((int64) 2 * 44100 * 3 * 90, 2, 44100.0) - 90.0) < 1.0e-6);
        APP_CHECK (TakeRecorder::secondsLeft (1000000, 0, 48000.0) == 0.0);
        APP_CHECK (TakeRecorder::timeLeftText (7800.0) == "2 h 10 min");
        APP_CHECK (TakeRecorder::timeLeftText (45.0 * 60.0 + 20.0) == "45 min");
        APP_CHECK (TakeRecorder::timeLeftText (30.0) == "under a minute");
    }

    juce::File firstTake;
    {   // a take while the set plays: three of six inputs, bit-exact at 24 bit; nothing while stopped
        TakeRecorder r;
        r.clock = [] { return juce::Time (2026, 11, 7, 20, 31, 0, 0, true); };
        r.setSet (twoSongs());
        auto o = optionsIn (root, { { 0, "Kick" }, { 2, "Snare" }, { 5, "OH L" } });
        APP_CHECK (r.arm (o).isEmpty() && r.armed());
        Feed f (6);
        f.run (r, 0.0, false);                       // stopped: nothing yet
        APP_CHECK (! r.recording());
        const int64 skip = f.sent;
        double pos = 10.0;
        for (int b = 0; b < 40; ++b) { f.run (r, pos, true); pos += 512.0 / 48000.0; }
        APP_CHECK (r.recording());
        APP_CHECK (std::abs (r.takeSeconds() - 40 * 512 / 48000.0) < 1.0e-9);
        f.run (r, pos, false);                       // STOP: the take ends (no latency: at once)
        APP_CHECK (! r.recording());
        APP_CHECK (r.waitUntilWritten());
        const auto takes = r.takesDone();
        APP_CHECK (takes.size() == 1);
        if (takes.size() == 1)
        {
            const auto& t = takes[0];
            firstTake = t.folder;
            APP_CHECK (t.folder == root.getChildFile ("2026-12-07 20.31 Post Void (Rehearsal X32)"));
            APP_CHECK (t.files.size() == 3 && t.files[1].getFileName() == "03 Snare.wav" && t.files[2].getFileName() == "06 OH L.wav");
            APP_CHECK (t.error.isEmpty() && t.droppedBlocks == 0);
            const int chans[] = { 0, 2, 5 };
            for (int i = 0; i < 3; ++i)
            {
                double rate = 0.0;
                int bits = 0;
                const auto got = readWav (t.files[(size_t) i], &rate, &bits);
                APP_CHECK (rate == 48000.0 && bits == 24);
                APP_CHECK (got.size() == 40 * 512);
                bool same = got.size() == 40 * 512;
                for (size_t k = 0; same && k < got.size(); ++k)
                    if (got[k] != f.all[(size_t) chans[i]][(size_t) skip + k])
                    {
                        std::printf ("  input %d sample %d: %.9f in the file, %.9f fed\n", chans[i], (int) k, got[k], f.all[(size_t) chans[i]][(size_t) skip + k]);
                        same = false;
                    }
                APP_CHECK (same);
            }
            APP_CHECK (t.stretches.size() == 1 && std::abs (t.stretches[0].setTime - 10.0) < 1.0e-9 && t.stretches[0].playing);
            APP_CHECK (t.project.existsAsFile() && t.project.getFileName() == t.folder.getFileName() + ".RPP");
            const auto info = t.info.loadFileAsString();
            APP_CHECK (info.contains ("Set:        Post Void") && info.contains ("Place:      Rehearsal X32") && info.contains ("X-USB, 48000 Hz"));
            APP_CHECK (info.contains ("01 Kick (input 1), 03 Snare (input 3), 06 OH L (input 6)"));
            APP_CHECK (info.contains ("Songs:      1 Blutmond") && info.contains ("Starts at:  0:10.000 in the set"));
        }
        // still armed: the next PLAY is the next take, in a folder of its own
        APP_CHECK (r.armed());
        for (int b = 0; b < 4; ++b) f.run (r, 70.0 + b * 512.0 / 48000.0, true);
        r.disarm();
        f.run (r, 70.0 + 4 * 512.0 / 48000.0, true);   // (REC off while it plays: the take ends, playing goes on)
        APP_CHECK (r.waitUntilWritten());
        const auto second = r.takesDone();
        APP_CHECK (second.size() == 1 && second[0].folder.getFileName() == "2026-12-07 20.31 Post Void (Rehearsal X32) 2");
        APP_CHECK (second.size() == 1 && std::abs (second[0].seconds - 4 * 512 / 48000.0) < 1.0e-9);
        APP_CHECK (! r.armed());
    }

    {   // the start in the set with the interface's latency: placed earlier by input + output latency, the tail
        // after STOP recorded too
        TakeRecorder r;
        r.setSet (twoSongs());
        auto o = optionsIn (root.getChildFile ("latency"), { { 0, "Kick" } });
        o.latencyIn = 96;
        o.latencyOut = 192;
        APP_CHECK (r.arm (o).isEmpty());
        Feed f (1);
        double pos = 20.0;
        for (int b = 0; b < 10; ++b) { f.run (r, pos, true); pos += 512.0 / 48000.0; }
        f.run (r, pos, false);                       // STOP: 288 samples more come in
        f.run (r, pos, false);
        APP_CHECK (r.waitUntilWritten());
        const auto takes = r.takesDone();
        APP_CHECK (takes.size() == 1);
        if (takes.size() == 1)
        {
            APP_CHECK (std::abs (takes[0].stretches[0].setTime - (20.0 - 288.0 / 48000.0)) < 1.0e-9);
            APP_CHECK (readWav (takes[0].files[0]).size() == 10 * 512 + 288);
            APP_CHECK (takes[0].info.loadFileAsString().contains ("6.0 ms (input 96 + output 192 samples)"));
        }
        r.disarm();
    }

    juce::File wholeTake;
    {   // "Record the whole rehearsal": through a stop and a jump, until REC is switched off; one file
        TakeRecorder r;
        r.setSet (twoSongs());
        auto o = optionsIn (root.getChildFile ("whole"), { { 0, "Kick" }, { 1, "Snare" } });
        o.whole = true;
        APP_CHECK (r.arm (o).isEmpty());
        Feed f (2);
        f.run (r, 0.0, false);                       // before the first PLAY: nothing
        APP_CHECK (! r.recording());
        double pos = 5.0;
        for (int b = 0; b < 10; ++b) { f.run (r, pos, true); pos += 512.0 / 48000.0; }
        for (int b = 0; b < 6; ++b) f.run (r, pos, false);           // stopped: the talk, recorded
        APP_CHECK (r.recording());
        pos = 61.0;                                                  // the next song
        for (int b = 0; b < 8; ++b) { f.run (r, pos, true); pos += 512.0 / 48000.0; }
        pos = 5.0;                                                   // the first song again
        for (int b = 0; b < 4; ++b) { f.run (r, pos, true); pos += 512.0 / 48000.0; }
        // a loop inside a block: a second span
        f.run (r, pos, true, { { 256, 5.0, true } });
        r.disarm();
        f.run (r, pos, false);
        APP_CHECK (r.waitUntilWritten() && ! r.armed());
        const auto takes = r.takesDone();
        APP_CHECK (takes.size() == 1);
        if (takes.size() == 1)
        {
            const auto& t = takes[0];
            wholeTake = t.folder;
            APP_CHECK (readWav (t.files[1]).size() == 29 * 512);
            const auto& st = t.stretches;
            APP_CHECK (st.size() == 5);
            if (st.size() == 5)
            {
                const double b = 512.0 / 48000.0;
                APP_CHECK (st[0].playing && std::abs (st[0].setTime - 5.0) < 1.0e-9 && std::abs (st[0].length - 10 * b) < 1.0e-9);
                APP_CHECK (! st[1].playing && std::abs (st[1].fileStart - 10 * b) < 1.0e-9 && std::abs (st[1].length - 6 * b) < 1.0e-9);
                APP_CHECK (st[2].playing && std::abs (st[2].setTime - 61.0) < 1.0e-9 && std::abs (st[2].fileStart - 16 * b) < 1.0e-9);
                APP_CHECK (st[3].playing && std::abs (st[3].setTime - 5.0) < 1.0e-9);
                APP_CHECK (st[4].playing && std::abs (st[4].setTime - 5.0) < 1.0e-9 && std::abs (st[4].fileStart - (28 * b + 256.0 / 48000.0)) < 1.0e-9);
                // placed: the first time a place is played where it was played; the talk and the repeats after the set
                const auto placed = TakeRecorder::place (st, 120.0);
                APP_CHECK (placed.size() == 5);
                if (placed.size() == 5)
                {
                    APP_CHECK (placed[0].aligned && std::abs (placed[0].at - 5.0) < 1.0e-9);
                    APP_CHECK (! placed[1].aligned && placed[1].label == "Between songs 1" && std::abs (placed[1].at - 124.0) < 1.0e-9);
                    APP_CHECK (placed[2].aligned && std::abs (placed[2].at - 61.0) < 1.0e-9);
                    APP_CHECK (! placed[3].aligned && placed[3].label == "Played again 1" && placed[3].at > placed[1].at + placed[1].length);
                    APP_CHECK (! placed[4].aligned && placed[4].label == "Played again 2");
                }
            }
            APP_CHECK (t.info.loadFileAsString().contains ("Songs:      1 Blutmond, 2 Nachtfalter"));
        }
    }

    {   // the take's REAPER project, opened as REAPER would (importRpp): a track per file, each stretch where it
        // was played, the set's tempo and songs, no stop markers
        ShowSet back;
        RppImportReport report;
        juce::String error;
        const auto project = wholeTake.getChildFile (wholeTake.getFileName() + ".RPP");
        APP_CHECK (importRpp (project, back, report, error));
        int audio = 0;
        for (const auto& t : back.tracks) if (t.kind == SetTrack::Kind::Audio) ++audio;
        APP_CHECK (audio == 2);
        const SetTrack* kick = nullptr;
        for (const auto& t : back.tracks) if (t.name == "01 Kick") kick = &t;
        APP_CHECK (kick != nullptr && kick->clips.size() == 5);
        if (kick != nullptr && kick->clips.size() == 5)
        {
            APP_CHECK (std::abs (kick->clips[0].position - 5.0) < 1.0e-6 && std::abs (kick->clips[0].offset) < 1.0e-6);
            APP_CHECK (std::abs (kick->clips[2].position - 61.0) < 1.0e-6 && std::abs (kick->clips[2].offset - 16 * 512.0 / 48000.0) < 1.0e-6);
            APP_CHECK (std::abs (kick->clips[1].position - 124.0) < 1.0e-6);   // the talk, after the set
            APP_CHECK (back.resolve (kick->clips[0].file) == wholeTake.getChildFile ("01 Kick.wav"));
        }
        int regions = 0, stops = 0;
        for (const auto& m : back.markers) { if (m.region) ++regions; if (m.name.startsWith ("!")) ++stops; }
        APP_CHECK (regions == 2 && stops == 0);
        APP_CHECK (std::abs (back.tempo.bpmAt (10.0) - 120.0) < 1.0e-6);

        // read back as a take folder (after a restart: the Recordings list)
        TakeRecorder::TakeFolder tf;
        APP_CHECK (TakeRecorder::readTakeFolder (wholeTake, tf, error));
        APP_CHECK (tf.files.size() == 2 && tf.files[0].getFileName() == "01 Kick.wav" && tf.placed.size() == 5);
        if (tf.placed.size() == 5) APP_CHECK (tf.placed[0].aligned && tf.placed[2].aligned && ! tf.placed[1].aligned && ! tf.placed[3].aligned);
        APP_CHECK (TakeRecorder::takesIn (root.getChildFile ("whole")).size() == 1);

        // "Use these as drum tracks": a muted track per kind, the files where they were played
        auto set = twoSongs();
        TakeRecorder::TakeFolder ft;
        APP_CHECK (TakeRecorder::readTakeFolder (firstTake, ft, error));
        APP_CHECK (TakeRecorder::addDrumStems (set, ft, { (int) DrumKind::Kick, (int) DrumKind::Snare, -1 }) == 2);
        APP_CHECK (TakeRecorder::addDrumStems (set, tf, { (int) DrumKind::Kick, -1 }) == 2);
        const SetTrack* stem = nullptr;
        for (const auto& t : set.tracks) if (t.name == "Kick (drum stem)") stem = &t;
        APP_CHECK (stem != nullptr && stem->muted && stem->role == Role::Other && stem->kind == SetTrack::Kind::Audio);
        if (stem != nullptr)
        {
            // the first take at 10 s gave way to nothing (the second take was played at 5 s for 0.1 s and at 61 s)
            APP_CHECK (stem->clips.size() == 3);
            if (stem->clips.size() == 3)
            {
                APP_CHECK (std::abs (stem->clips[0].position - 5.0) < 1.0e-6 && juce::File (stem->clips[0].file) == wholeTake.getChildFile ("01 Kick.wav"));
                APP_CHECK (std::abs (stem->clips[1].position - 10.0) < 1.0e-6 && juce::File (stem->clips[1].file) == firstTake.getChildFile ("01 Kick.wav"));
                APP_CHECK (std::abs (stem->clips[1].length - 40 * 512 / 48000.0) < 1.0e-6);
                APP_CHECK (std::abs (stem->clips[2].position - 61.0) < 1.0e-6 && std::abs (stem->clips[2].offset - 16 * 512.0 / 48000.0) < 1.0e-6);
            }
        }
        // the same take again replaces its own clips (no doubles)
        APP_CHECK (TakeRecorder::addDrumStems (set, ft, { (int) DrumKind::Kick, -1, -1 }) == 1);
        for (const auto& t : set.tracks) if (t.name == "Kick (drum stem)") APP_CHECK (t.clips.size() == 3);
        APP_CHECK (TakeRecorder::guessDrumKind ("01 Kick") == (int) DrumKind::Kick && TakeRecorder::guessDrumKind ("05 Tom 2") == (int) DrumKind::Toms
                   && TakeRecorder::guessDrumKind ("07 OH L") == (int) DrumKind::Crash && TakeRecorder::guessDrumKind ("08 Hi-Hat") == (int) DrumKind::HiHat
                   && TakeRecorder::guessDrumKind ("02 Snare top") == (int) DrumKind::Snare && TakeRecorder::guessDrumKind ("09 Bass DI") == -1
                   && TakeRecorder::guessDrumKind ("12 Vocals") == -1);
    }

    {   // a writer that can't keep up: the blocks that don't fit are dropped, counted, and written as silence, so the
        // files keep their length (and stay in time with the set)
        TakeRecorder r;
        r.setSet (twoSongs());
        auto o = optionsIn (root.getChildFile ("starved"), { { 0, "Kick" } });
        o.bufferSeconds = 0.0;   // (the smallest buffer: 8192 frames)
        APP_CHECK (r.arm (o).isEmpty());
        Feed f (1);
        r.holdWriter (true);
        double pos = 0.0;
        for (int b = 0; b < 40; ++b) { f.run (r, pos, true); pos += 512.0 / 48000.0; }
        APP_CHECK (r.dropped() == 40 - 16);
        r.holdWriter (false);
        APP_CHECK (r.waitUntilWritten());
        for (int b = 0; b < 4; ++b) { f.run (r, pos, true); pos += 512.0 / 48000.0; }
        f.run (r, pos, false);
        APP_CHECK (r.waitUntilWritten());
        const auto takes = r.takesDone();
        APP_CHECK (takes.size() == 1);
        if (takes.size() == 1)
        {
            APP_CHECK (takes[0].droppedBlocks == 24 && std::abs (takes[0].droppedSeconds - 24 * 512 / 48000.0) < 1.0e-9);
            const auto got = readWav (takes[0].files[0]);
            APP_CHECK (got.size() == 44 * 512);
            if (got.size() == 44 * 512)
            {
                APP_CHECK (got[100] == f.all[0][100] && got[16 * 512 - 1] == f.all[0][16 * 512 - 1]);
                APP_CHECK (got[16 * 512] == 0.0f && got[40 * 512 - 1] == 0.0f);
                APP_CHECK (got[40 * 512] == f.all[0][40 * 512]);
            }
            APP_CHECK (takes[0].info.loadFileAsString().contains ("Dropped:    24 blocks"));
        }
        r.disarm();
    }

    {   // a take on the disk is readable while it is recorded (the header is brought up to date every 2 s)
        TakeRecorder r;
        r.setSet (twoSongs());
        APP_CHECK (r.arm (optionsIn (root.getChildFile ("crash"), { { 0, "Kick" } })).isEmpty());
        Feed f (1, 4800);
        for (int b = 0; b < 10; ++b) f.run (r, b * 0.1, true);
        juce::Thread::sleep (2600);
        f.run (r, 1.0, true);
        juce::Thread::sleep (100);
        const auto file = r.currentFolder().getChildFile ("01 Kick.wav");
        const auto got = readWav (file);
        APP_CHECK (got.size() >= 48000);
        r.disarm();
        f.run (r, 1.1, true);
        APP_CHECK (r.waitUntilWritten());
    }

    {   // a drum from its own track (a stem): every hit is that drum, bleed under the threshold
        const int sr = 22050;
        std::vector<float> kick ((size_t) sr * 4, 0.0f);
        std::vector<double> times { 0.5, 1.0, 1.5, 2.25, 3.0 };
        for (double t : times)
            for (int i = 0; i < 9000; ++i)
                kick[(size_t) (t * sr) + (size_t) i] += 0.9f * std::exp (-i / 800.0f) * (float) std::sin (juce::MathConstants<double>::twoPi * 60.0 * i / sr);
        // quiet bleed of a snare between them
        for (int i = 0; i < 3000; ++i) kick[(size_t) (1.25 * sr) + (size_t) i] += 0.05f * std::exp (-i / 600.0f) * (juce::Random::getSystemRandom().nextFloat() * 2.0f - 1.0f);
        const auto picks = hitsOfOneDrum (findDrumHits (kick, sr), DrumKind::Kick, 0.5f);
        APP_CHECK (picks.size() == times.size());
        for (size_t i = 0; i < picks.size() && i < times.size(); ++i) APP_CHECK (picks[i].kind == DrumKind::Kick && std::abs (picks[i].time - times[i]) < 0.03);
    }

    {   // Hedron quits while it records: what was played is in the files, the take is closed with its project
        juce::File folder;
        {
            TakeRecorder r;
            r.setSet (twoSongs());
            APP_CHECK (r.arm (optionsIn (root.getChildFile ("quit"), { { 0, "Kick" } })).isEmpty());
            Feed f (1);
            for (int b = 0; b < 4; ++b) f.run (r, b * 0.01, true);
            APP_CHECK (r.waitUntilWritten());
            folder = r.currentFolder();
            r.holdWriter (true);
            for (int b = 4; b < 12; ++b) f.run (r, b * 0.01, true);
            r.holdWriter (false);
        }
        APP_CHECK (readWav (folder.getChildFile ("01 Kick.wav")).size() == 12 * 512);
        APP_CHECK (folder.getChildFile ("take.txt").existsAsFile() && folder.getChildFile (folder.getFileName() + ".RPP").existsAsFile());
    }

    {   // nothing ticked, no folder: REC doesn't arm, and says why
        TakeRecorder r;
        APP_CHECK (r.arm (optionsIn (root, {})).isNotEmpty() && ! r.armed());
    }
    root.deleteRecursively();
}
