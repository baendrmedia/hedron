// Part of the app's logic (AppLogic.h): the Count-ins lane, the audio lanes, the Say lane.

#include "AppLogic.h"
#include "AudioOverview.h"
#include "AppLogicInternal.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace sl::app
{

//==============================================================================
// The Count-ins lane

bool spokenCountIns (const ShowSet& set)
{
    return std::any_of (set.countIns.begin(), set.countIns.end(), [] (const CountIn& c) { return c.voice; });
}

bool showNeedsVoices (const ShowSet& set) { return spokenCountIns (set) || ! set.spokenWords.empty(); }

int beatsInBarAt (const TempoMap& tempo, double t)
{
    int num = 4, den = 4;
    tempo.timeSigAt (t + 1.0e-6, num, den);
    return juce::jlimit (1, 16, num);
}

juce::String countInLabel (const CountIn& c)
{
    if (! c.voice) return juce::String (c.beats) + (c.beats == 1 ? " beep" : " beeps");
    juce::StringArray n;
    for (int i = 1; i <= juce::jlimit (1, 8, c.beats); ++i) n.add (juce::String (i));
    return n.joinIntoString (" ");
}

namespace
{
    CountIn tidy (CountIn c)
    {
        c.beats = juce::jlimit (1, c.voice ? 8 : 16, c.beats);
        c.time = std::max (0.0, c.time);
        return c;
    }
    int countInAt (const ShowSet& set, double t)
    {
        for (size_t i = 0; i < set.countIns.size(); ++i)
            if (std::abs (set.countIns[i].time - t) < 1.0e-6) return (int) i;
        return -1;
    }
    void sortCountIns (ShowSet& set)
    {
        std::stable_sort (set.countIns.begin(), set.countIns.end(), [] (const CountIn& a, const CountIn& b) { return a.time < b.time; });
    }
    const char* const countInNotInASong = "Count-ins go inside a song: here is between songs.";
    const char* const countInThere = "There's a count-in starting there already.";
    const char* const countInGone = "That count-in isn't there any more.";
}

juce::String addCountIn (ShowSet& set, const CountIn& c)
{
    if (songContaining (songsOf (set), c.time) < 0) return countInNotInASong;
    if (countInAt (set, c.time) >= 0) return countInThere;
    set.countIns.push_back (tidy (c));
    sortCountIns (set);
    return {};
}

juce::String replaceCountIn (ShowSet& set, const CountIn& old, const CountIn& now)
{
    const int i = countInAt (set, old.time);
    if (i < 0) return countInGone;
    if (songContaining (songsOf (set), now.time) < 0) return countInNotInASong;
    if (const int there = countInAt (set, now.time); there >= 0 && there != i) return countInThere;
    set.countIns[(size_t) i] = tidy (now);
    sortCountIns (set);
    return {};
}

juce::String removeCountIns (ShowSet& set, const std::vector<CountIn>& which)
{
    for (const auto& c : which)
    {
        const int i = countInAt (set, c.time);
        if (i < 0) return countInGone;
        set.countIns.erase (set.countIns.begin() + i);
    }
    return {};
}

juce::String moveCountIns (ShowSet& set, const std::vector<CountIn>& which, double dt, std::vector<CountIn>* moved)
{
    const auto songs = songsOf (set);
    std::vector<CountIn> taken;
    for (const auto& c : which)
    {
        const int i = countInAt (set, c.time);
        if (i < 0) return countInGone;
        taken.push_back (set.countIns[(size_t) i]);
        set.countIns.erase (set.countIns.begin() + i);
    }
    if (moved != nullptr) moved->clear();
    for (auto c : taken)
    {
        // it stays in its song
        const int s = songContaining (songs, c.time);
        double to = c.time + dt;
        if (s >= 0) to = juce::jlimit (songs[(size_t) s].start, std::max (songs[(size_t) s].start, songs[(size_t) s].end - 0.001), to);
        c.time = std::max (0.0, to);
        if (countInAt (set, c.time) >= 0) return countInThere;
        set.countIns.push_back (c);
        if (moved != nullptr) moved->push_back (c);
    }
    sortCountIns (set);
    return {};
}

//==============================================================================
// The audio lanes

ClipKey keyOf (int track, const AudioClip& c) { return { track, c.position, c.file }; }

const AudioClip* findClip (const ShowSet& set, const ClipKey& k)
{
    if (! juce::isPositiveAndBelow (k.track, (int) set.tracks.size())) return nullptr;
    for (const auto& c : set.tracks[(size_t) k.track].clips)
        if (c.file == k.file && std::abs (c.position - k.position) < 1.0e-6) return &c;
    return nullptr;
}

AudioClip* findClip (ShowSet& set, const ClipKey& k) { return const_cast<AudioClip*> (findClip (static_cast<const ShowSet&> (set), k)); }

namespace
{
    const char* const clipGone = "That clip isn't there any more.";
    void sortClips (ShowSet& set)
    {
        for (auto& t : set.tracks)
            std::stable_sort (t.clips.begin(), t.clips.end(), [] (const AudioClip& a, const AudioClip& b) { return a.position < b.position; });
    }
}

juce::String moveClips (ShowSet& set, const std::vector<ClipKey>& which, double dt, std::vector<ClipKey>* moved)
{
    std::vector<AudioClip*> clips;
    for (const auto& k : which)
    {
        auto* c = findClip (set, k);
        if (c == nullptr) return clipGone;
        clips.push_back (c);
    }
    // none before 0: the move stops there for all of them
    for (auto* c : clips) dt = std::max (dt, -c->position);
    if (moved != nullptr) moved->clear();
    for (size_t i = 0; i < clips.size(); ++i)
    {
        clips[i]->position = std::max (0.0, clips[i]->position + dt);
        if (moved != nullptr) moved->push_back ({ which[i].track, clips[i]->position, which[i].file });
    }
    sortClips (set);
    return {};
}

void cutClipStart (AudioClip& c, double seconds)
{
    seconds = juce::jlimit (0.0, juce::jmax (0.0, c.length - 0.01), seconds);
    c.offset += seconds * c.rate;
    c.length -= seconds;
}

double clipSilence (const AudioClip& c, double firstSound)
{
    if (firstSound < 0.0 || c.rate <= 0.0) return 0.0;
    return juce::jmax (0.0, (firstSound - kFirstSoundRoom - c.offset) / c.rate);
}

juce::String startAtFirstSound (ShowSet& set, const std::vector<ClipKey>& which, const std::vector<double>& firstSound, bool together, double* cut)
{
    if (cut != nullptr) *cut = 0.0;
    std::vector<AudioClip*> clips;
    std::vector<double> silence;
    for (size_t i = 0; i < which.size(); ++i)
    {
        auto* c = findClip (set, which[i]);
        if (c == nullptr) return clipGone;
        clips.push_back (c);
        silence.push_back (clipSilence (*c, i < firstSound.size() ? firstSound[i] : -1.0));
    }
    if (clips.empty()) return "Pick a clip first.";
    double least = 1.0e12, most = 0.0;
    for (double s : silence) { least = std::min (least, s); most = std::max (most, s); }
    if ((together ? least : most) < 0.005)
        return clips.size() == 1 ? "It starts with its sound already." : together ? "One of them starts with its sound already: cutting them together leaves them as they are."
                                                                              : "They start with their sound already.";
    double done = 0.0;
    for (size_t i = 0; i < clips.size(); ++i)
    {
        const double s = together ? least : silence[i];
        cutClipStart (*clips[i], s);
        done = std::max (done, s);
    }
    if (cut != nullptr) *cut = done;
    return {};
}

std::vector<ClipKey> songClips (const ShowSet& set, int song)
{
    std::vector<ClipKey> out;
    const auto songs = songsOf (set);
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return out;
    for (size_t t = 0; t < set.tracks.size(); ++t)
    {
        if (set.tracks[t].kind != SetTrack::Kind::Audio) continue;
        for (const auto& c : set.tracks[t].clips)
            if (songOwning (songs, c.position) == song) out.push_back (keyOf ((int) t, c));
    }
    return out;
}

OffSpeed offSpeed (const ShowSet& set, int song)
{
    OffSpeed o;
    o.song = song;
    for (const auto& k : songClips (set, song))
    {
        const auto* c = findClip (set, k);
        if (c == nullptr || c->muted) continue;
        const double off = std::abs (c->rate - 1.0);
        if (off < 1.0e-7 || off >= 0.01) continue;   // (100 %, or meant: a sound played faster on purpose)
        o.clips.push_back (k);
        if (o.clips.size() == 1) o.slowest = o.fastest = c->rate;
        o.slowest = std::min (o.slowest, c->rate);
        o.fastest = std::max (o.fastest, c->rate);
        o.drift = std::max (o.drift, c->length * off);   // (a second of the file takes 1 / rate on the timeline)
    }
    return o;
}

std::vector<OffSpeed> offSpeedSongs (const ShowSet& set)
{
    std::vector<OffSpeed> out;
    const int n = (int) songsOf (set).size();
    for (int i = 0; i < n; ++i)
        if (auto o = offSpeed (set, i); o.drift >= 0.02) out.push_back (std::move (o));
    return out;
}

juce::String offSpeedText (const OffSpeed& o)
{
    auto pct = [] (double r)
    {
        const auto two = juce::String (r * 100.0, 2);
        return two == "100.00" ? juce::String (r * 100.0, 3) : two;   // (99.999: not quite)
    };
    return pct (o.slowest) == pct (o.fastest) ? pct (o.slowest) + " %" : pct (o.slowest) + " to " + pct (o.fastest) + " %";
}

int normalSpeed (ShowSet& set, const std::vector<ClipKey>& which)
{
    int n = 0;
    for (const auto& k : which)
        if (auto* c = findClip (set, k); c != nullptr && c->rate > 0.0 && c->rate != 1.0)
        {
            c->length *= c->rate;   // the same stretch of the file, at its own speed
            c->rate = 1.0;
            ++n;
        }
    return n;
}

int songOfClips (const ShowSet& set, const std::vector<ClipKey>& which)
{
    const auto songs = songsOf (set);
    int song = -2;
    for (const auto& k : which)
    {
        const int s = songOwning (songs, k.position);
        if (song == -2) song = s;
        else if (s != song) return -1;
    }
    return song < 0 ? -1 : song;
}

//==============================================================================
// The Say lane

namespace
{
    int wordAt (const ShowSet& set, double t)
    {
        for (size_t i = 0; i < set.spokenWords.size(); ++i)
            if (std::abs (set.spokenWords[i].time - t) < 1.0e-6) return (int) i;
        return -1;
    }
    void sortWords (ShowSet& set)
    {
        std::stable_sort (set.spokenWords.begin(), set.spokenWords.end(), [] (const SpokenWord& a, const SpokenWord& b) { return a.time < b.time; });
    }
    const char* const wordNotInASong = "Words go inside a song: here is between songs.";
    const char* const wordThere = "There's a word there already.";
    const char* const wordGone = "That word isn't there any more.";
    const char* const wordEmpty = "Type the word to say.";
}

juce::String addSpokenWord (ShowSet& set, const SpokenWord& w)
{
    if (w.text.trim().isEmpty()) return wordEmpty;
    if (songContaining (songsOf (set), w.time) < 0) return wordNotInASong;
    if (wordAt (set, w.time) >= 0) return wordThere;
    set.spokenWords.push_back ({ std::max (0.0, w.time), w.text.trim() });
    sortWords (set);
    return {};
}

juce::String replaceSpokenWord (ShowSet& set, const SpokenWord& old, const SpokenWord& now)
{
    const int i = wordAt (set, old.time);
    if (i < 0) return wordGone;
    if (now.text.trim().isEmpty()) return wordEmpty;
    if (songContaining (songsOf (set), now.time) < 0) return wordNotInASong;
    if (const int there = wordAt (set, now.time); there >= 0 && there != i) return wordThere;
    set.spokenWords[(size_t) i] = { std::max (0.0, now.time), now.text.trim() };
    sortWords (set);
    return {};
}

juce::String removeSpokenWords (ShowSet& set, const std::vector<SpokenWord>& which)
{
    for (const auto& w : which)
    {
        const int i = wordAt (set, w.time);
        if (i < 0) return wordGone;
        set.spokenWords.erase (set.spokenWords.begin() + i);
    }
    return {};
}

juce::String moveSpokenWords (ShowSet& set, const std::vector<SpokenWord>& which, double dt, std::vector<SpokenWord>* moved)
{
    const auto songs = songsOf (set);
    std::vector<SpokenWord> taken;
    for (const auto& w : which)
    {
        const int i = wordAt (set, w.time);
        if (i < 0) return wordGone;
        taken.push_back (set.spokenWords[(size_t) i]);
        set.spokenWords.erase (set.spokenWords.begin() + i);
    }
    if (moved != nullptr) moved->clear();
    for (auto w : taken)
    {
        const int s = songContaining (songs, w.time);
        double to = w.time + dt;
        if (s >= 0) to = juce::jlimit (songs[(size_t) s].start, std::max (songs[(size_t) s].start, songs[(size_t) s].end - 0.001), to);
        w.time = std::max (0.0, to);
        if (wordAt (set, w.time) >= 0) return wordThere;
        set.spokenWords.push_back (w);
        if (moved != nullptr) moved->push_back (w);
    }
    sortWords (set);
    return {};
}

} // namespace sl::app
