#include "AppTests.h"
#include "../Source/VoiceTake.h"
#include "../Source/AppPlayer.h"
#include "../Source/AppLogic.h"

#include <cmath>

// The spoken cues' voice: cutting a "Record the voice" take at its pauses (made-up takes: tones for words, a noise
// floor, a click that isn't a word), cleaning a piece up, the system voices' lists and the best of them, and where
// the cues play a recording (it wins over the made file; a long name lets the count start later).

using namespace sl;

namespace
{
constexpr double kRate = 48000.0;

struct Take
{
    std::vector<float> x;
    std::vector<std::pair<juce::int64, juce::int64>> words;   // where each word really is
    juce::Random random { 3 };
    float noiseLevel = 0.002f;

    void room (double seconds)
    {
        for (int i = 0; i < (int) (seconds * kRate); ++i) x.push_back (noiseLevel * (random.nextFloat() * 2.0f - 1.0f));
    }
    /** A word: a voice-like tone, with a dip in the middle (dip seconds nearly silent) when asked. */
    void word (double seconds, float level = 0.3f, double dip = 0.0)
    {
        const auto start = (juce::int64) x.size();
        const int n = (int) (seconds * kRate);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / kRate;
            float env = (float) std::min (1.0, std::min (t, seconds - t) / 0.02);   // 20 ms ramps
            if (dip > 0.0 && std::abs (t - seconds / 2.0) < dip / 2.0) env *= 0.02f;
            x.push_back (noiseLevel * (random.nextFloat() * 2.0f - 1.0f)
                         + level * env * (float) (std::sin (juce::MathConstants<double>::twoPi * 190.0 * t) + 0.3 * std::sin (juce::MathConstants<double>::twoPi * 570.0 * t)));
        }
        words.push_back ({ start, (juce::int64) x.size() });
    }
    void click()
    {
        for (int i = 0; i < (int) (0.003 * kRate); ++i) x.push_back (0.95f);
    }
};

/** The usual take: half a second of room, five words with nearly a second between them (the third has a dip in its
    middle that mustn't cut it in two, and a click sits in the second pause), a second of room after them. */
Take usualTake (float noise = 0.002f, float level = 0.3f)
{
    Take t;
    t.noiseLevel = noise;
    t.room (0.5);
    t.word (0.6, level);
    t.room (0.9);
    t.word (0.45, level);
    t.room (0.4); t.click(); t.room (0.5);
    t.word (0.8, level, 0.15);
    t.room (1.0);
    t.word (0.3, level);
    t.room (0.8);
    t.word (1.1, level);
    t.room (1.0);
    return t;
}

bool covers (const std::vector<VoiceCut>& cuts, const Take& t)
{
    if (cuts.size() != t.words.size()) return false;
    for (size_t i = 0; i < cuts.size(); ++i)
    {
        // all of the word is in its piece, and nothing of the next word
        if (cuts[i].start > t.words[i].first + (juce::int64) (0.02 * kRate) || cuts[i].end < t.words[i].second - (juce::int64) (0.02 * kRate)) return false;
        if (i + 1 < cuts.size() && cuts[i].end > t.words[i + 1].first) return false;
    }
    return true;
}

void writeTone (const juce::File& f, double seconds, float level = 0.5f)
{
    std::vector<float> x ((size_t) (seconds * kRate));
    for (size_t i = 0; i < x.size(); ++i) x[i] = level * (float) std::sin (0.05 * (double) i);
    juce::String error;
    writeVoiceFile (f, x, kRate, error);
}
} // namespace

void runVoiceTests (int& failures)
{
    // --- cutting a take at its pauses
    {
        const auto t = usualTake();
        VoiceSplitter sp (kRate);
        sp.add (t.x.data(), (int) t.x.size());
        const auto cuts = sp.cuts (true);
        APP_CHECK (cuts.size() == 5);                 // the click is no word, the dip doesn't cut a word in two
        APP_CHECK (covers (cuts, t));
        if (cuts.size() != 5) for (const auto& c : cuts) std::printf ("  piece %.3f .. %.3f s\n", c.start / kRate, c.end / kRate);
        APP_CHECK (sp.noise() < -50.0f && sp.loudest() > -20.0f);
        APP_CHECK (sp.quietAtEnd() > 0.9 && ! sp.speaking());
    }
    {   // the same in a noisy room (the noise 25 dB under the words), and fed in small blocks
        const auto t = usualTake (0.03f, 0.5f);
        VoiceSplitter sp (kRate);
        for (size_t i = 0; i < t.x.size(); i += 441) sp.add (t.x.data() + i, (int) std::min<size_t> (441, t.x.size() - i));
        APP_CHECK (covers (sp.cuts (true), t));
    }
    {   // while it's being recorded: a word counts once its pause has come
        Take t;
        t.room (0.5);
        t.word (0.6);
        VoiceSplitter sp (kRate);
        sp.add (t.x.data(), (int) t.x.size());
        APP_CHECK (sp.cuts (false).empty() && sp.speaking() && sp.cuts (true).size() == 1);
        const auto before = t.x.size();
        t.room (0.3);
        sp.add (t.x.data() + before, (int) (t.x.size() - before));
        APP_CHECK (sp.cuts (false).empty() && ! sp.speaking());   // a short breath: the word may go on
        const auto later = t.x.size();
        t.room (0.4);
        sp.add (t.x.data() + later, (int) (t.x.size() - later));
        APP_CHECK (sp.cuts (false).size() == 1 && sp.quietAtEnd() > 0.6);
    }
    {   // only the room (and a click): no words at all
        Take t;
        t.room (1.0); t.click(); t.room (1.0);
        VoiceSplitter sp (kRate);
        sp.add (t.x.data(), (int) t.x.size());
        APP_CHECK (sp.cuts (true).empty() && sp.quietAtEnd() > 1.9);
    }
    {   // a quiet singer far from the mic still counts (-40 dBFS words over a -70 dBFS room)
        const auto t = usualTake (0.0003f, 0.012f);
        VoiceSplitter sp (kRate);
        sp.add (t.x.data(), (int) t.x.size());
        APP_CHECK (covers (sp.cuts (true), t));
    }

    // --- a piece cleaned up: trimmed, faded, -1 dBFS at its loudest, the mic's offset gone
    {
        auto t = usualTake();
        for (auto& v : t.x) v += 0.05f;   // an offset
        VoiceSplitter sp (kRate);
        sp.add (t.x.data(), (int) t.x.size());
        const auto cuts = sp.cuts (true);
        APP_CHECK (! cuts.empty());
        if (! cuts.empty())
        {
            const auto piece = cleanVoicePiece (t.x, cuts[0], kRate);
            float peak = 0.0f;
            for (float v : piece) peak = std::max (peak, std::abs (v));
            APP_CHECK (std::abs (peak - 0.891f) < 0.01f);
            APP_CHECK (! piece.empty() && std::abs (piece.front()) < 0.01f && std::abs (piece.back()) < 0.01f);
            const double secs = (double) piece.size() / kRate;
            APP_CHECK (secs > 0.6 && secs < 0.6 + 0.02 + 0.06 + 0.05);   // the word, and a little before and after it
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-voice-test").getChildFile ("piece.wav");
            juce::String error;
            APP_CHECK (writeVoiceFile (file, piece, kRate, error));
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file));
            APP_CHECK (r != nullptr && r->lengthInSamples == (juce::int64) piece.size() && r->numChannels == 1 && r->bitsPerSample == 24);
            r.reset();
            file.getParentDirectory().deleteRecursively();
        }
    }

    // --- the system's voices: which one is best
    {
        const juce::String mac = "Albert              en_US    # Hello! My name is Albert.\n"
                                 "Anna                de_DE    # Hallo! Ich heiße Anna.\n"
                                 "Rocko (English (US)) en_US    # Hello! My name is Rocko.\n"
                                 "Samantha            en_US    # Hello! My name is Samantha.\n"
                                 "Daniel              en_GB    # Hello! My name is Daniel.\n"
                                 "Zoe (Enhanced)      en_US    # Hello! My name is Zoe.\n"
                                 "Ava (Premium)       en_US    # Hello! My name is Ava.\n";
        const auto voices = app::parseSayVoices (mac);
        APP_CHECK (voices.size() == 7);
        APP_CHECK (voices.size() == 7 && voices[2].name == "Rocko (English (US))" && voices[2].language == "en_US" && voices[2].novelty);
        APP_CHECK (voices.size() == 7 && voices[6].quality == 2 && voices[5].quality == 1 && voices[3].quality == 0 && ! voices[3].novelty);
        APP_CHECK (app::bestVoice (voices) == "Ava (Premium)");
        const auto menu = app::voicesForMenu (voices);
        APP_CHECK (menu.size() == 7 && menu[0].name == "Ava (Premium)" && menu[1].name == "Zoe (Enhanced)" && menu[2].name == "Samantha"
                   && menu[4].name == "Anna" && menu[6].novelty);
        std::vector<app::SystemVoice> plain;
        for (const auto& v : voices) if (v.quality == 0) plain.push_back (v);
        APP_CHECK (app::bestVoice (plain) == "Samantha");
        std::vector<app::SystemVoice> poor;
        for (const auto& v : voices) if (v.novelty || ! v.english()) poor.push_back (v);
        APP_CHECK (app::bestVoice (poor).isEmpty());   // the system's default speaks, not Rocko
        const auto win = app::parseWindowsVoices ("SAPI|Microsoft David Desktop|en-US\r\nSAPI|Microsoft Hedda Desktop|de-DE\r\nOneCore|Microsoft Mark|en-US\r\n\r\n");
        APP_CHECK (win.size() == 3 && win[0].engine == "SAPI" && win[2].engine == "OneCore" && win[2].english() && ! win[1].english());
        APP_CHECK (app::bestVoice (win) == "Microsoft Mark");
    }

    // --- where the cues play a recording, and a long name before the count
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-voice-cues");
        dir.deleteRecursively();
        const auto voice = dir.getChildFile ("Voice");
        writeTone (voice.getChildFile ("my song.wav"), 0.4);
        for (auto* w : { "one", "two", "three", "four" }) writeTone (voice.getChildFile (juce::String (w) + ".wav"), 0.2);
        ShowSet s;
        s.file = dir.getChildFile ("test.hedronset");
        s.tempo.set ({ { 0.0, 120.0, 4, 4, true } });
        TimelineMarker m;
        m.region = true; m.time = 8.0; m.end = 30.0; m.name = "My Song";
        s.markers.push_back (m);   // no audio: the song starts at its region, so the count-in is one bar (8 .. 10 s)
        s.cues.on = true;
        s.cues.folder = voice.getFullPathName();
        // the song's start: one bar after the region
        SetTrack t;
        t.kind = SetTrack::Kind::Audio;
        AudioClip c; c.file = dir.getChildFile ("x.wav").getFullPathName(); c.position = 10.0; c.length = 5.0;
        t.clips.push_back (c);
        s.tracks.push_back (t);
        auto keys = [] (const std::vector<PlannedCue>& p) { juce::StringArray k; for (const auto& c : p) k.add (c.key); return k.joinIntoString (" "); };

        auto planned = planCues (s, {});
        APP_CHECK (keys (planned) == "mysong two three four");   // (a one-bar count-in: the name is said over "one")
        if (keys (planned) != "mysong two three four")
            for (const auto& p : planned) std::printf ("  planned %s at %.3f (%s)\n", p.key.toRawUTF8(), p.time, p.file.getFullPathName().toRawUTF8());
        APP_CHECK (! planned.empty() && planned[0].file.getFileName() == "my song.wav");
        APP_CHECK (voiceFileFor (voice, "my song").getFileName() == "my song.wav");
        APP_CHECK (std::abs (soundEnd (voice.getChildFile ("my song.wav")) - 0.4) < 0.01);

        // a recording of it: it wins; 1.3 s long, so it is still going on "one" and "two": the count starts at "three"
        writeTone (voice.getChildFile (kRecordedVoiceFolder).getChildFile ("my song.wav"), 1.3);
        planned = planCues (s, {});
        APP_CHECK (keys (planned) == "mysong three four");
        APP_CHECK (! planned.empty() && planned[0].file.getParentDirectory().getFileName() == kRecordedVoiceFolder && std::abs (planned[0].time - 8.0) < 1.0e-9);
        APP_CHECK (planned.size() == 3 && std::abs (planned[1].time - 9.0) < 1.0e-9);
        APP_CHECK (voiceFileFor (voice, "my song").getParentDirectory().getFileName() == kRecordedVoiceFolder);
        // beeps too
        s.cues.countBeeps = true;
        APP_CHECK (planCues (s, {}).size() == 3);
        s.cues.countBeeps = false;
        // so long that it runs over the whole bar: the last two beats are counted all the same
        writeTone (voice.getChildFile (kRecordedVoiceFolder).getChildFile ("my song.wav"), 2.5);
        APP_CHECK (keys (planCues (s, {})) == "mysong three four");
        // a two-bar count-in leaves more room: only "one" is still under it; a shorter recording leaves it all
        s.markers[0].time = 6.0;
        writeTone (voice.getChildFile (kRecordedVoiceFolder).getChildFile ("my song.wav"), 2.3);
        APP_CHECK (keys (planCues (s, {})) == "mysong two three four");
        writeTone (voice.getChildFile (kRecordedVoiceFolder).getChildFile ("my song.wav"), 1.3);
        APP_CHECK (keys (planCues (s, {})) == "mysong one two three four");
        dir.deleteRecursively();
    }
}
