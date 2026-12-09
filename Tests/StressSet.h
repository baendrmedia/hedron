#pragma once

// A big, realistic set for the stress tests (Tests/StressTests.cpp) and for trying the app by hand: 40 songs of 3 to 6
// minutes (about 2.7 hours), every song with a stereo backing track (wav 44.1 kHz / 24 bit, every fourth an mp3), a
// guide track, three short samples, two Helix MIDI tracks (a program change per song, CC 69 per part), Hedron's part
// notes and flash hits, tempo changes and a few 7/8 bars; 8 sample pads and a voice folder for the spoken cues.
//
// Everything is worked out from the song's number, so the set (and what has to come out of the player, `Truth`) is
// the same every time; the media is written once (several GB) and found again afterwards.

#include "../Source/AppLogic.h"
#include "../Source/AppPlayer.h"
#include "../Source/Model.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

namespace stress
{

using int64 = juce::int64;
constexpr double kFileRate = 44100.0;
constexpr float kAmp = 0.25f;
constexpr int kSongs = 40;
constexpr double kFadeInSec = 0.005, kFadeOutSec = 0.020;   // every generated file starts and ends softly

struct SongTruth
{
    juce::String name;
    double region = 0.0, start = 0.0, end = 0.0;   // the region's start (count-in), the audio's start, the end of both
    double freq = 220.0;                           // the backing track: left a sine at freq, right at 1.5 x freq
    bool mp3 = false;
    std::vector<double> bars;                      // every bar's start from the region's start, then the end
    std::vector<double> parts;                     // where the parts start
};

struct MidiTruth { double time; int track; juce::uint8 st, d1, d2; };   // track -1: Hedron's; time with the track's offset

struct Truth
{
    std::vector<SongTruth> songs;
    std::vector<double> beats;                     // every beat the metronome has to click on, in order
    std::vector<MidiTruth> midi;                   // every event the player has to send
    int flashHits = 0, partNotes = 0;
};

struct BigSet { sl::ShowSet set; Truth truth; };

inline sl::OutputLayout layout6()   // song 1/2, samples 3/4, click 5, cues 6: every role on its own outputs
{
    sl::OutputLayout l { "Stress (6 outputs)", {} };
    l.outputs[(size_t) sl::Role::Song]    = { sl::TrackOutput { 0, false, 1.0f } };
    l.outputs[(size_t) sl::Role::Samples] = { sl::TrackOutput { 2, false, 1.0f } };
    l.outputs[(size_t) sl::Role::Click]   = { sl::TrackOutput { 4, true, 1.0f } };
    l.outputs[(size_t) sl::Role::Cues]    = { sl::TrackOutput { 5, true, 1.0f } };
    return l;
}

inline const char* songName (int i)
{
    static const char* names[kSongs] = {
        "Blutmond", "Banshee", "Jekyll and Hyde", "Post Void", "Nachtfalter", "Kaltes Feuer", "Glass Cathedral", "Der letzte Zug nach Nirgendwo",
        "Ashes", "Wolfsstunde", "Paper Crowns", "Leviathan", "Salt and Iron", "Morgenrot", "Hollow Sun", "Tausend Meilen unter dem Eis",
        "Static", "Feuerland", "Gravity Well", "Rabenherz", "Low Tide", "Sturmhoehe", "Neon Saints", "Zwischen den Jahren",
        "Black Lung", "Irrlicht", "Vultures", "Eisblume", "Dead Reckoning", "Schattenriss", "Wires", "Nordwind",
        "Undertow", "Staub und Sterne", "Faultline", "Mitternacht in Babylon", "Embers", "Kreidezeit", "Afterimage", "Letzter Vorhang" };
    return names[i];
}

struct BarSpec { int num = 4, den = 4; double bpm = 120.0; };

inline double songBpm (int i) { return 92.0 + (double) ((i * 37) % 84); }

inline BarSpec barSpec (int i, int bar)   // bar counted from 1 at the region's start (two bars of count-in first)
{
    BarSpec b { 4, 4, songBpm (i) };
    if (i % 4 == 1 && bar >= 35 && bar < 51) b.bpm += 12.0;                          // a faster middle
    if (i % 5 == 2 && bar >= 19 && bar < 23) { b.num = 7; b.den = 8; }              // four bars of 7/8
    if (i % 10 == 6 && (bar == 60 || bar == 61)) { b.num = 7; b.den = 8; b.bpm -= 8.0; }   // two slower 7/8 bars
    return b;
}

inline double barLength (const BarSpec& b) { return b.num * (4.0 / b.den) * 60.0 / b.bpm; }

/** The set and what has to come out of it. dir: where the set's file and its Media folder are (or will be). */
inline BigSet buildBigSet (const juce::File& dir)
{
    using namespace sl;
    BigSet out;
    auto& s = out.set;
    auto& T = out.truth;
    s.file = dir.getChildFile ("Stress set.hedronset");

    SetTrack song, samples, guide, helixA, helixB, hedron;
    song.name = "Song";        song.role = Role::Song;
    samples.name = "Samples";  samples.role = Role::Samples;
    guide.name = "Guide";      guide.role = Role::Cues;   guide.volume = 0.8f;
    helixA.name = "Helix Jan"; helixA.kind = SetTrack::Kind::Midi; helixA.midiDevice = "HX Stomp (stress)"; helixA.playOffset = -0.067;
    // (both devices are made up: a real unit plugged into the computer never gets the stress set's changes)
    helixB.name = "Helix Tom"; helixB.kind = SetTrack::Kind::Midi; helixB.midiDevice = "Helix Floor (stress)"; helixB.playOffset = -0.067; helixB.midiChannel = 2;
    hedron.name = "Hedron";    hedron.kind = SetTrack::Kind::Hedron;
    const int trackHelixA = 3, trackHelixB = 4;

    std::vector<TempoPoint> tempo;
    static const char* partNames[] = { "Intro", "Verse 1", "Chorus 1", "Verse 2", "Chorus 2", "Bridge", "Solo", "Chorus 3", "Outro" };
    double at = 0.0;
    int markerNumber = 1;
    for (int i = 0; i < kSongs; ++i)
    {
        SongTruth st;
        st.name = songName (i);
        st.region = at;
        st.freq = 110.0 + 4.0 * i;
        st.mp3 = i % 4 == 3;
        const double target = i % 8 == 0 ? 350.0 : 180.0 + (double) ((i * 29) % 91);

        // the bars: two of count-in, then the song until it's long enough
        BarSpec prev;
        double t = at;
        for (int bar = 1;; ++bar)
        {
            const auto b = barSpec (i, bar);
            if (bar == 3) st.start = t;
            if (bar > 3 && t - st.start >= target && bar > 64) break;
            if (bar == 1) tempo.push_back ({ t, b.bpm, b.num, b.den, false, 0.0 });   // the song's own bars from here
            else if (b.num != prev.num || b.den != prev.den || b.bpm != prev.bpm) tempo.push_back ({ t, b.bpm, b.num, b.den, false, -1.0 });
            st.bars.push_back (t);
            for (int k = 0; k < b.num; ++k) T.beats.push_back (t + barLength (b) * k / b.num);
            if (bar >= 3 && (bar - 3) % 8 == 0 && st.parts.size() < 9) st.parts.push_back (t);
            t += barLength (b);
            prev = b;
        }
        st.end = t;
        st.bars.push_back (t);

        // the pause before the next song: about four seconds, the click goes on in the last tempo
        const double beat = 60.0 / prev.bpm;
        const double pause = i % 6 == 5 ? 4.0 : std::ceil (4.0 / beat) * beat;   // some songs start off the old grid
        const double next = st.end + pause;
        if (i + 1 < kSongs)
            for (int k = 0;; ++k)
            {
                const double bt = st.end + k * beat;
                if (bt >= next - 1.0e-7) break;
                T.beats.push_back (bt);
            }

        const juce::String nn = juce::String (i + 1).paddedLeft ('0', 2);
        TimelineMarker region;
        region.region = true; region.time = st.region; region.end = st.end; region.number = i + 1; region.name = st.name;
        s.markers.push_back (region);
        for (size_t p = 0; p < st.parts.size(); ++p)
        {
            TimelineMarker m;
            m.time = st.parts[p]; m.number = markerNumber++; m.name = partNames[p];
            s.markers.push_back (m);
        }

        AudioClip backing;
        backing.file = "Media/" + nn + " backing." + (st.mp3 ? "mp3" : "wav");
        backing.name = st.name;
        backing.position = st.start;
        backing.length = st.end - st.start;
        song.clips.push_back (backing);

        AudioClip g;
        g.file = "Media/" + nn + " guide." + (i % 8 == 7 ? "mp3" : "wav");
        g.name = st.name + " guide";
        g.position = st.start;
        g.length = st.end - st.start;
        guide.clips.push_back (g);

        for (int k = 0; k < 3; ++k)
        {
            AudioClip c;
            c.file = "Media/" + nn + " sample " + juce::String (k + 1) + ".wav";
            c.name = st.name + " sample " + juce::String (k + 1);
            c.position = st.parts[(size_t) juce::jmin ((int) st.parts.size() - 1, 2 * k + 1)];
            c.length = 2.0 + (double) ((i + k) % 5);
            c.gain = 0.8f;
            samples.clips.push_back (c);
        }

        // the Helix units: the song's program, then a snapshot (CC 69) per part; the second one a note per part too
        TimelineItem ha, hb;
        ha.start = hb.start = st.region; ha.end = hb.end = st.end;
        ha.name = hb.name = st.name;
        ha.ccs.push_back ({ st.region, (i * 3) % 125, 0, 0xC0 });
        hb.ccs.push_back ({ st.region, (i * 5 + 1) % 125, 0, 0xC0 });
        for (size_t p = 0; p < st.parts.size(); ++p)
        {
            ha.ccs.push_back ({ st.parts[p], 69, (int) (p % 8), 0xB0 });
            hb.ccs.push_back ({ st.parts[p], 69, (int) ((p + 3) % 8), 0xB0 });
            TimelineNote n;
            n.start = st.parts[p]; n.end = st.parts[p] + 0.5; n.pitch = 60 + (int) p; n.velocity = 100;
            hb.notes.push_back (n);
        }
        helixA.midiItems.push_back (ha);
        helixB.midiItems.push_back (hb);

        // Hedron: which song (CC 23), the parts as notes from 0, a flash hit in every bar of the song
        TimelineItem hi;
        hi.start = st.region; hi.end = st.end; hi.name = "Hedron parts - " + st.name;
        hi.ccs.push_back ({ st.region, 23, i, 0xB0 });
        for (size_t p = 0; p < st.parts.size(); ++p)
        {
            TimelineNote n;
            n.start = st.parts[p]; n.end = p + 1 < st.parts.size() ? st.parts[p + 1] : st.end; n.pitch = (int) (p % 8);
            hi.notes.push_back (n);
            ++T.partNotes;
        }
        for (size_t bar = 2; bar + 1 < st.bars.size(); ++bar)
        {
            const auto b = barSpec (i, (int) bar + 1);
            const int onBeat = (int) (bar % (size_t) b.num);
            TimelineNote n;
            n.start = st.bars[bar] + barLength (b) * onBeat / b.num;
            n.end = n.start + 0.08;
            n.pitch = 96 + (int) ((bar * 7 + (size_t) i) % 16);
            hi.notes.push_back (n);
            ++T.flashHits;
        }
        hedron.midiItems.push_back (hi);

        T.songs.push_back (st);
        at = next;
    }

    s.tracks = { song, samples, guide, helixA, helixB, hedron };
    s.tempo.set (tempo);
    s.metronome.on = true;
    s.metronome.volume = 0.5f;
    s.cues.on = true;
    s.cues.folder = "Voice";
    for (int k = 0; k < 8; ++k)
        s.samplePads.push_back ({ "Pad " + juce::String (k + 1), "Media/pad " + juce::String (k + 1) + ".wav", 0.9f, k >= 6, '1' + k, 36 + k });

    // what the player has to send (as it works it out: the item's events, the track's offset, never before 0)
    for (size_t ti = 0; ti < s.tracks.size(); ++ti)
    {
        const auto& t = s.tracks[ti];
        if (t.kind == SetTrack::Kind::Audio) continue;
        const bool isHedron = t.kind == SetTrack::Kind::Hedron;
        const int ch = isHedron || t.midiChannel == 0 ? 0 : t.midiChannel - 1;
        for (const auto& it : t.midiItems)
        {
            for (const auto& n : it.notes)
            {
                T.midi.push_back ({ n.start + t.playOffset, isHedron ? -1 : (int) ti, (juce::uint8) (0x90 | ch), (juce::uint8) n.pitch, (juce::uint8) n.velocity });
                T.midi.push_back ({ juce::jmin (n.end, it.end) + t.playOffset, isHedron ? -1 : (int) ti, (juce::uint8) (0x80 | ch), (juce::uint8) n.pitch, 0 });
            }
            for (const auto& c : it.ccs)
                T.midi.push_back ({ c.time + t.playOffset, isHedron ? -1 : (int) ti, (juce::uint8) ((c.status & 0xf0) | ch), (juce::uint8) c.number, (juce::uint8) c.value });
        }
    }
    juce::ignoreUnused (trackHelixA, trackHelixB);

    // a light show that does something with those notes: the demo rig, every song with its parts on a look, a look
    // on each of the 16 flash pads the hits use
    {
        auto show = Show::demoRig();
        show.songs.clear();
        for (int i = 0; i < kSongs; ++i)
        {
            const auto& st = T.songs[(size_t) i];
            Song sg;
            sg.name = st.name;
            sg.region = i + 1;
            sg.regionName = st.name;
            for (size_t p = 0; p < st.parts.size(); ++p) sg.parts.push_back ({ partNames[p], (int) ((size_t) i + p) % 5, st.parts[p], false });
            show.songs.push_back (sg);
        }
        for (int k = 0; k < 16; ++k)
            if (show.flashes[(size_t) k].isEmpty())
            {
                show.flashes[(size_t) k].name = "Hit " + juce::String (k + 1);
                show.flashes[(size_t) k].preset = k % 5;
                show.flashes[(size_t) k].fixtures = { k % juce::jmax (1, (int) show.fixtures.size()) };
            }
        s.show = juce::JSON::toString (show.toVar(), true);
    }
    return out;
}

//==============================================================================
// the media

/** What the backing track's file holds at frame n of `frames` (channel 0 or 1). */
inline float backingValue (double freq, int channel, int64 n, int64 frames)
{
    const double f = channel == 0 ? freq : freq * 1.5;
    double v = kAmp * std::sin (juce::MathConstants<double>::twoPi * f * (double) n / kFileRate);
    const double in = kFadeInSec * kFileRate, outLen = kFadeOutSec * kFileRate;
    if ((double) n < in) v *= (double) n / in;
    if ((double) (frames - n) < outLen) v *= (double) (frames - n) / outLen;
    return (float) v;
}

inline bool writeFile (const juce::File& f, double rate, int channels, int bits, int64 frames, const std::function<float (int, int64)>& value)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
    if (os == nullptr) return false;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, (unsigned int) channels, bits, {}, 0));
    if (w == nullptr) return false;
    os.release();
    const int chunk = 1 << 16;
    juce::AudioBuffer<float> buf (channels, chunk);
    for (int64 done = 0; done < frames;)
    {
        const int n = (int) juce::jmin ((int64) chunk, frames - done);
        for (int c = 0; c < channels; ++c)
        {
            float* d = buf.getWritePointer (c);
            for (int i = 0; i < n; ++i) d[i] = value (c, done + i);
        }
        if (! w->writeFromAudioSampleBuffer (buf, 0, n)) return false;
        done += n;
    }
    return true;
}

/** A tone with soft ends (a sample, a pad, a spoken word's stand-in). */
inline bool writeTone (const juce::File& f, double rate, int channels, int bits, double seconds, double freq, float amp = 0.2f)
{
    const int64 frames = (int64) std::llround (seconds * rate);
    const double edge = juce::jmin (0.05, seconds * 0.25) * rate;
    return writeFile (f, rate, channels, bits, frames, [=] (int c, int64 n)
    {
        double v = amp * std::sin (juce::MathConstants<double>::twoPi * freq * (c == 0 ? 1.0 : 1.25) * (double) n / rate);
        if ((double) n < edge) v *= (double) n / edge;
        if ((double) (frames - n) < edge) v *= (double) (frames - n) / edge;
        return (float) v;
    });
}

inline juce::File findTool (const char* name)
{
    for (auto* dir : { "/opt/homebrew/bin/", "/usr/local/bin/", "/usr/bin/" })
        if (juce::File f (juce::String (dir) + name); f.existsAsFile()) return f;
    return {};
}

/** wav -> mp3 next to it (lame, else ffmpeg); the wav is deleted. False when neither is there. */
inline bool toMp3 (const juce::File& wav, const juce::File& mp3)
{
    juce::StringArray args;
    if (const auto lame = findTool ("lame"); lame != juce::File()) args = { lame.getFullPathName(), "--quiet", "-b", "192", wav.getFullPathName(), mp3.getFullPathName() };
    else if (const auto ff = findTool ("ffmpeg"); ff != juce::File()) args = { ff.getFullPathName(), "-y", "-loglevel", "error", "-i", wav.getFullPathName(), "-b:a", "192k", mp3.getFullPathName() };
    else return false;
    juce::ChildProcess p;
    const bool ok = p.start (args) && p.waitForProcessToFinish (300000) && mp3.existsAsFile() && mp3.getSize() > 1000;
    if (ok) wav.deleteFile();
    return ok;
}

/** Writes the set's media and the .hedronset unless they're there already. Returns false (and why) when it can't. */
inline bool writeBigSet (const BigSet& big, juce::String& error, bool force = false)
{
    using namespace sl;
    const auto dir = big.set.file.getParentDirectory();
    const auto done = dir.getChildFile ("generated.ok");
    if (done.existsAsFile() && ! force) return saveSet (big.set, big.set.file, error);   // the media is there: the set's file anew (a run of the app may have saved over it)
    const auto media = dir.getChildFile ("Media"), voice = dir.getChildFile ("Voice");
    if (! media.createDirectory() || ! voice.createDirectory()) { error = "can't make " + media.getFullPathName(); return false; }

    for (int i = 0; i < kSongs; ++i)
    {
        const auto& st = big.truth.songs[(size_t) i];
        const juce::String nn = juce::String (i + 1).paddedLeft ('0', 2);
        const int64 frames = (int64) std::llround (st.end * kFileRate) - (int64) std::llround (st.start * kFileRate);

        const auto backingWav = media.getChildFile (nn + " backing.wav");
        if (! writeFile (backingWav, kFileRate, 2, 24, frames, [&] (int c, int64 n) { return backingValue (st.freq, c, n, frames); }))
        { error = "can't write " + backingWav.getFullPathName(); return false; }
        if (st.mp3 && ! toMp3 (backingWav, media.getChildFile (nn + " backing.mp3"))) { error = "no lame or ffmpeg to make the mp3 files"; return false; }

        // the guide: a short beep a beat before every part, silence otherwise (16 bit mono, as long as the song)
        std::vector<int64> beeps;
        for (double p : st.parts) beeps.push_back ((int64) std::llround ((p - st.start) * kFileRate) - 22050);
        const int64 beepLen = 11025, edge = 441;
        const auto guideWav = media.getChildFile (nn + " guide.wav");
        size_t bi = 0;
        if (! writeFile (guideWav, kFileRate, 1, 16, frames, [&] (int, int64 n)
            {
                while (bi < beeps.size() && n >= beeps[bi] + beepLen) ++bi;
                if (bi >= beeps.size() || n < beeps[bi]) return 0.0f;
                const int64 k = n - beeps[bi];
                double v = 0.2 * std::sin (juce::MathConstants<double>::twoPi * 660.0 * (double) k / kFileRate);
                if (k < edge) v *= (double) k / edge;
                if (beepLen - k < edge) v *= (double) (beepLen - k) / edge;
                return (float) v;
            }))
        { error = "can't write " + guideWav.getFullPathName(); return false; }
        if (i % 8 == 7 && ! toMp3 (guideWav, media.getChildFile (nn + " guide.mp3"))) { error = "no lame or ffmpeg to make the mp3 files"; return false; }

        for (int k = 0; k < 3; ++k)   // the samples: every third song's at 48 kHz (rate conversion while it plays)
            if (! writeTone (media.getChildFile (nn + " sample " + juce::String (k + 1) + ".wav"), i % 3 == 0 ? 48000.0 : 44100.0, 2, 16,
                             2.0 + (double) ((i + k) % 5), 330.0 * (k + 1)))
            { error = "can't write the samples"; return false; }

        writeTone (voice.getChildFile (app::cueStem (st.name) + ".wav"), 44100.0, 1, 16, 0.6, 500.0 + 10.0 * i);
    }
    for (int k = 0; k < 8; ++k) writeTone (media.getChildFile ("pad " + juce::String (k + 1) + ".wav"), k % 2 == 0 ? 44100.0 : 48000.0, 2, 16, 1.0 + 0.5 * k, 200.0 + 50.0 * k);
    static const char* numbers[] = { "one", "two", "three", "four", "five", "six", "seven", "eight" };
    for (int k = 0; k < 8; ++k) writeTone (voice.getChildFile (juce::String (numbers[k]) + ".wav"), 44100.0, 1, 16, 0.2, 800.0 + 40.0 * k);

    if (! saveSet (big.set, big.set.file, error)) return false;
    done.replaceWithText ("made by Tests/StressSet.h\n");
    return true;
}

} // namespace stress
