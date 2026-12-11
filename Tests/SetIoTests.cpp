#include "AppTests.h"
#include "../Source/AppSet.h"

using namespace sl;

namespace
{
bool same (const TrackOutput& a, const TrackOutput& b) { return a.channel == b.channel && a.mono == b.mono && a.gain == b.gain; }
bool same (const std::vector<TrackOutput>& a, const std::vector<TrackOutput>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (! same (a[i], b[i])) return false;
    return true;
}

bool sameItem (const TimelineItem& a, const TimelineItem& b)
{
    if (a.start != b.start || a.end != b.end || a.name != b.name || a.notes.size() != b.notes.size() || a.ccs.size() != b.ccs.size())
        return false;
    for (size_t i = 0; i < a.notes.size(); ++i)
    {
        auto &x = a.notes[i], &y = b.notes[i];
        if (x.start != y.start || x.end != y.end || x.pitch != y.pitch || x.muted != y.muted || x.velocity != y.velocity) return false;
    }
    for (size_t i = 0; i < a.ccs.size(); ++i)
    {
        auto &x = a.ccs[i], &y = b.ccs[i];
        if (x.time != y.time || x.number != y.number || x.value != y.value || x.status != y.status) return false;
    }
    return true;
}

bool sameClip (const AudioClip& a, const AudioClip& b)
{
    return a.file == b.file && a.name == b.name && a.position == b.position && a.length == b.length && a.offset == b.offset
        && a.rate == b.rate && a.keepPitch == b.keepPitch && a.gain == b.gain && a.fadeIn == b.fadeIn && a.fadeOut == b.fadeOut && a.loop == b.loop
        && a.muted == b.muted;
}

bool sameTrack (const SetTrack& a, const SetTrack& b)
{
    if (a.name != b.name || a.kind != b.kind || a.volume != b.volume || a.pan != b.pan || a.muted != b.muted
        || a.role != b.role || a.ownOutputs != b.ownOutputs || a.toMaster != b.toMaster || ! same (a.outputs, b.outputs) || a.midiDevice != b.midiDevice
        || a.reaperMidiOut != b.reaperMidiOut || a.midiChannel != b.midiChannel
        || a.clips.size() != b.clips.size() || a.midiItems.size() != b.midiItems.size())
        return false;
    for (size_t i = 0; i < a.clips.size(); ++i) if (! sameClip (a.clips[i], b.clips[i])) return false;
    for (size_t i = 0; i < a.midiItems.size(); ++i) if (! sameItem (a.midiItems[i], b.midiItems[i])) return false;
    return true;
}

bool samePads (const ShowSet& a, const ShowSet& b)
{
    if (a.samplePads.size() != b.samplePads.size()) return false;
    for (size_t i = 0; i < a.samplePads.size(); ++i)
    {
        auto &x = a.samplePads[i], &y = b.samplePads[i];
        if (x.name != y.name || x.file != y.file || x.gain != y.gain || x.hold != y.hold || x.key != y.key || x.midiNote != y.midiNote)
            return false;
    }
    return true;
}

bool sameCountIns (const ShowSet& a, const ShowSet& b)
{
    if (a.countIns.size() != b.countIns.size()) return false;
    for (size_t i = 0; i < a.countIns.size(); ++i)
        if (a.countIns[i].time != b.countIns[i].time || a.countIns[i].beats != b.countIns[i].beats || a.countIns[i].voice != b.countIns[i].voice) return false;
    if (a.spokenWords.size() != b.spokenWords.size()) return false;
    for (size_t i = 0; i < a.spokenWords.size(); ++i)
        if (a.spokenWords[i].time != b.spokenWords[i].time || a.spokenWords[i].text != b.spokenWords[i].text) return false;
    return true;
}

bool sameSet (const ShowSet& a, const ShowSet& b)
{
    if (a.tracks.size() != b.tracks.size() || a.markers.size() != b.markers.size()) return false;
    for (size_t i = 0; i < a.tracks.size(); ++i) if (! sameTrack (a.tracks[i], b.tracks[i])) return false;
    for (size_t i = 0; i < a.markers.size(); ++i)
    {
        auto &x = a.markers[i], &y = b.markers[i];
        if (x.time != y.time || x.end != y.end || x.region != y.region || x.number != y.number || x.name != y.name || x.colour != y.colour)
            return false;
    }
    auto &pa = a.tempo.points(), &pb = b.tempo.points();
    if (pa.size() != pb.size()) return false;
    for (size_t i = 0; i < pa.size(); ++i)
        if (pa[i].time != pb[i].time || pa[i].bpm != pb[i].bpm || pa[i].num != pb[i].num || pa[i].den != pb[i].den || pa[i].linear != pb[i].linear)
            return false;
    return a.masterVolume == b.masterVolume && a.outputVolume == b.outputVolume && same (a.masterOutputs, b.masterOutputs) && a.show == b.show
        && a.metronome.on == b.metronome.on && a.metronome.countInOnly == b.metronome.countInOnly
        && a.metronome.volume == b.metronome.volume && a.metronome.sound == b.metronome.sound
        && a.metronome.accent == b.metronome.accent && a.metronome.subdivision == b.metronome.subdivision
        && a.cues.on == b.cues.on && a.cues.songNames == b.cues.songNames
        && a.cues.countIn == b.cues.countIn && a.cues.partNames == b.cues.partNames && a.cues.folder == b.cues.folder && a.cues.leadBeats == b.cues.leadBeats
        && a.cues.volume == b.cues.volume && samePads (a, b) && sameCountIns (a, b);
}

ShowSet fullSet()
{
    ShowSet s;
    SetTrack au; au.name = "Backing \xc3\xa4"; au.kind = SetTrack::Kind::Audio;
    AudioClip c;
    c.file = "Media/Song 1.wav"; c.name = "Song 1"; c.position = 12.3456789012345; c.length = 200.125; c.offset = 0.333;
    c.rate = 0.9876; c.keepPitch = false; c.gain = 0.75f; c.fadeIn = 0.25; c.fadeOut = 1.5; c.loop = true; c.muted = true;
    au.clips.push_back (c);
    c.file = "C:\\Gig\\abs.wav"; c.loop = false; c.muted = false; c.gain = 1.0f;
    au.clips.push_back (c);
    au.volume = 0.8f; au.pan = -0.5f; au.muted = true; au.toMaster = false; au.role = Role::Cues; au.ownOutputs = true;
    au.outputs = { TrackOutput { 4, true, 0.5f }, TrackOutput { 6, false, 1.25f } };

    SetTrack mi; mi.name = "Helix"; mi.kind = SetTrack::Kind::Midi;
    mi.midiDevice = "Helix MIDI"; mi.reaperMidiOut = 3; mi.midiChannel = 5; mi.volume = 1.0f;
    TimelineItem it; it.start = 1.5; it.end = 90.25; it.name = "Helix PC";
    it.ccs.push_back ({ 2.0, 10, 99, 0xC0 });
    it.ccs.push_back ({ 3.25, 7, 64, 0xB0 });
    mi.midiItems.push_back (it);

    SetTrack he; he.name = "Hedron"; he.kind = SetTrack::Kind::Hedron;
    TimelineItem h; h.start = 0.0; h.end = 300.0; h.name = "Hedron parts - Blutmond";
    h.notes.push_back ({ 0.0, 4.5, 36, false, 3 });
    h.notes.push_back ({ 4.5, 9.0, 40, true, 6 });
    h.ccs.push_back ({ 0.0, 1, 2, 0xB0 });
    he.midiItems.push_back (h);
    he.midiItems.push_back (TimelineItem {});
    s.tracks = { au, mi, he };

    s.markers.push_back ({ 0.0, 120.5, true, 1, "Blutmond", 0x1234567 });
    s.markers.push_back ({ 60.0, 0.0, false, 2, "Chorus 2 blue", 0 });

    s.tempo.set ({ TempoPoint { 0.0, 133.5, 4, 4, false }, TempoPoint { 30.0, 90.0, 7, 8, true }, TempoPoint { 70.25, 150.0, 0, 0, false } });
    s.masterVolume = 0.65f;
    s.outputVolume = 0.5f;
    s.masterOutputs = { TrackOutput { 0, false, 1.0f }, TrackOutput { 8, true, 0.5f } };
    s.show = "{\"name\":\"Band\",\"songs\":[1,2,3],\"x\":{\"y\":true}}";
    s.samplePads.push_back ({ "Bell", "Samples/bell.wav", 0.5f, true, 66, 60 });
    s.samplePads.push_back ({ "Speech", "C:\\x\\speech.wav", 1.0f, false, 0, -1 });
    s.metronome.on = false; s.metronome.countInOnly = true; s.metronome.volume = 0.25f; s.metronome.sound = 3;
    s.metronome.accent = false; s.metronome.subdivision = 3;
    s.cues.on = false; s.cues.songNames = false; s.cues.countIn = false; s.cues.partNames = true;
    s.cues.folder = "Cues"; s.cues.leadBeats = 4.5; s.cues.volume = 0.3f;
    s.countIns.push_back ({ 33.123456789, 4, false });
    s.countIns.push_back ({ 61.5, 6, true });
    s.spokenWords.push_back ({ 40.25, "Break \xc3\xa4" });
    return s;
}

juce::File writeText (const juce::File& f, const juce::String& text) { f.replaceWithText (text); return f; }
}

void runSetIoTests (int& failures)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-setio-test");
    dir.deleteRecursively();
    dir.createDirectory();
    juce::String err;

    // Full round trip, field by field
    {
        auto s = fullSet();
        // canonical form of the show, as the loader gives it back
        juce::var v; juce::JSON::parse (s.show, v); s.show = juce::JSON::toString (v, true);
        auto f = dir.getChildFile ("full.hedronset");
        APP_CHECK (saveSet (s, f, err));
        APP_CHECK (err.isEmpty());
        ShowSet r;
        APP_CHECK (loadSet (f, r, err));
        APP_CHECK (r.file == f);
        APP_CHECK (sameSet (s, r));
        APP_CHECK (r.tracks.size() == 3 && r.tracks[2].kind == SetTrack::Kind::Hedron && r.tracks[1].kind == SetTrack::Kind::Midi);
        APP_CHECK (r.tracks[0].clips[0].file == "Media/Song 1.wav" && r.tracks[0].clips[1].file == "C:\\Gig\\abs.wav");
        APP_CHECK (r.tracks[2].midiItems[0].notes[1].muted && r.tracks[2].midiItems[0].notes[1].velocity == 6);
        APP_CHECK (r.tracks[1].midiItems[0].ccs[0].status == 0xC0);
        APP_CHECK (r.markers[0].region && r.markers[0].colour == 0x1234567 && r.markers[0].end == 120.5);
        APP_CHECK (r.tempo.points().size() == 3 && r.tempo.points()[1].linear);
        APP_CHECK (r.show.contains ("\"songs\""));
        auto text = f.loadFileAsString();
        APP_CHECK (r.countIns.size() == 2 && r.countIns[1].voice && r.countIns[1].beats == 6 && text.contains ("\"countIns\"") && text.contains ("\"voice\""));
        APP_CHECK (text.contains ("\"format\"") && text.contains ("hedronset") && text.contains ("\"hedron\"") && text.contains ("\"Cues\""));

        // saving the loaded set again gives the same file
        auto f2 = dir.getChildFile ("full2.hedronset");
        APP_CHECK (saveSet (r, f2, err));
        APP_CHECK (f2.loadFileAsString() == text);

        // the lights after a song (SongOptions::atEnd) and before the first one: kept; the defaults write nothing
        {
            auto o = r;
            APP_CHECK (! text.contains ("atEnd") && ! text.contains ("darkBeforeFirstSong") && ! o.darkBeforeFirstSong);
            o.optionsFor (1).atEnd = SongEnd::Hold;
            o.optionsFor (2).atEnd = SongEnd::Blackout;
            o.optionsFor (3).goOn = true;
            o.darkBeforeFirstSong = true;
            auto f3 = dir.getChildFile ("ends.hedronset");
            APP_CHECK (saveSet (o, f3, err));
            ShowSet back;
            APP_CHECK (loadSet (f3, back, err));
            APP_CHECK (back.darkBeforeFirstSong);
            APP_CHECK (back.findOptions (1) != nullptr && back.findOptions (1)->atEnd == SongEnd::Hold);
            APP_CHECK (back.findOptions (2) != nullptr && back.findOptions (2)->atEnd == SongEnd::Blackout);
            APP_CHECK (back.findOptions (3) != nullptr && back.findOptions (3)->atEnd == SongEnd::Between && back.findOptions (3)->goOn);
        }

        // a show that isn't JSON survives as a string
        s.show = "not { json";
        APP_CHECK (saveSet (s, f, err));
        ShowSet r2;
        APP_CHECK (loadSet (f, r2, err) && r2.show == "not { json");
        s.show = {};
        APP_CHECK (saveSet (s, f, err));
        APP_CHECK (loadSet (f, r2, err) && r2.show.isEmpty());

        // the autosave's copy: written the same way (never half a file), but without a .bak beside it
        const auto copy = dir.getChildFile ("roundtrip.hedronset.autosave");
        const auto bak = copy.getSiblingFile (copy.getFileName() + ".bak");
        APP_CHECK (writeSetText (setToText (s), copy, err, false) && writeSetText (setToText (s), copy, err, false));
        APP_CHECK (copy.existsAsFile() && ! bak.existsAsFile() && ! copy.getSiblingFile (copy.getFileName() + ".tmp").existsAsFile());
        APP_CHECK (loadSet (copy, r2, err) && r2.tracks.size() == s.tracks.size());
        APP_CHECK (writeSetText (setToText (s), copy, err) && bak.existsAsFile());   // (a set's own file keeps the version before)
    }

    // Defaults for a minimal file
    {
        auto f = writeText (dir.getChildFile ("min.hedronset"), "{\"format\":\"hedronset\",\"version\":1}");
        ShowSet r;
        r.masterVolume = 0.1f;   // must be reset by loading
        APP_CHECK (loadSet (f, r, err));
        ShowSet d;
        APP_CHECK (r.tracks.empty() && r.markers.empty());
        APP_CHECK (r.masterVolume == d.masterVolume && same (r.masterOutputs, d.masterOutputs));
        APP_CHECK (r.tempo.points().size() == 1 && r.tempo.points()[0].bpm == 120.0);
        APP_CHECK (r.show.isEmpty());
        APP_CHECK (r.countIns.empty() && r.spokenWords.empty());   // (a set from before the Show lanes)
        APP_CHECK (r.metronome.on == d.metronome.on && r.metronome.volume == d.metronome.volume
                   && r.metronome.subdivision == 1 && r.metronome.accent == d.metronome.accent);
        APP_CHECK (r.cues.on == d.cues.on && r.cues.songNames == d.cues.songNames && r.cues.countIn == d.cues.countIn
                   && r.cues.partNames == d.cues.partNames && r.cues.leadBeats == 2.0 && r.samplePads.empty());

        f = writeText (dir.getChildFile ("min2.hedronset"),
            "{\"format\":\"hedronset\",\"tracks\":[{\"name\":\"T\",\"clips\":[{\"file\":\"a.wav\"}]},{\"kind\":\"midi\",\"midiItems\":[{}]}],"
            "\"markers\":[{\"time\":2}],\"show\":\"[1,2]\"}");
        APP_CHECK (loadSet (f, r, err));
        APP_CHECK (r.tracks.size() == 2 && r.tracks[0].kind == SetTrack::Kind::Audio && r.tracks[0].toMaster
                   && r.tracks[0].volume == 1.0f && r.tracks[0].role == Role::Song && ! r.tracks[0].ownOutputs && r.tracks[0].reaperMidiOut == -1);
        APP_CHECK (r.tracks[0].clips.size() == 1 && r.tracks[0].clips[0].rate == 1.0 && r.tracks[0].clips[0].gain == 1.0f);
        APP_CHECK (r.tracks[1].kind == SetTrack::Kind::Midi && r.tracks[1].midiItems.size() == 1);
        APP_CHECK (r.markers.size() == 1 && r.markers[0].time == 2.0 && ! r.markers[0].region);
        APP_CHECK (r.show == "[1,2]");
    }

    // Errors
    {
        ShowSet r;
        r.masterVolume = 0.42f;
        APP_CHECK (! loadSet (dir.getChildFile ("nothere.hedronset"), r, err) && err.containsIgnoreCase ("doesn't exist"));
        APP_CHECK (! loadSet (writeText (dir.getChildFile ("junk.hedronset"), "this is { not json"), r, err)
                   && err.containsIgnoreCase ("not valid JSON"));
        APP_CHECK (! loadSet (writeText (dir.getChildFile ("other.hedronset"), "{\"name\":\"x\"}"), r, err)
                   && err.containsIgnoreCase ("isn't a Hedron set"));
        APP_CHECK (! loadSet (writeText (dir.getChildFile ("arr.hedronset"), "[1,2]"), r, err) && err.isNotEmpty());
        APP_CHECK (! loadSet (writeText (dir.getChildFile ("new.hedronset"), "{\"format\":\"hedronset\",\"version\":2}"), r, err)
                   && err.contains ("made by a newer Hedron"));
        APP_CHECK (r.masterVolume == 0.42f);   // a failed load leaves the set alone
        APP_CHECK (! saveSet (ShowSet(), dir.getChildFile ("full.hedronset/x/y.hedronset"), err) && err.isNotEmpty());
    }

    // Safe save and .bak
    {
        auto f = dir.getChildFile ("safe.hedronset");
        auto bak = dir.getChildFile ("safe.hedronset.bak");
        auto tmp = dir.getChildFile ("safe.hedronset.tmp");
        ShowSet a; a.masterVolume = 0.3f;
        APP_CHECK (saveSet (a, f, err));
        APP_CHECK (! bak.exists() && ! tmp.exists());
        auto first = f.loadFileAsString();
        ShowSet b; b.masterVolume = 0.9f;
        APP_CHECK (saveSet (b, f, err));
        APP_CHECK (bak.existsAsFile() && bak.loadFileAsString() == first);
        APP_CHECK (! tmp.exists());
        ShowSet r;
        APP_CHECK (loadSet (f, r, err) && r.masterVolume == 0.9f);
        APP_CHECK (loadSet (bak, r, err) && r.masterVolume == 0.3f);
        ShowSet c; c.masterVolume = 0.6f;
        APP_CHECK (saveSet (c, f, err));
        APP_CHECK (loadSet (bak, r, err) && r.masterVolume == 0.9f);   // .bak is the version before the last save
        // a new folder is made
        APP_CHECK (saveSet (a, dir.getChildFile ("sub/deeper/s.hedronset"), err));
    }

    // Speed: 20,000 notes
    {
        ShowSet s;
        SetTrack t; t.kind = SetTrack::Kind::Hedron; t.name = "Hedron";
        TimelineItem it; it.start = 0; it.end = 5000; it.name = "big";
        for (int i = 0; i < 20000; ++i)
            it.notes.push_back ({ i * 0.125, i * 0.125 + 0.1, 36 + (i % 20), (i % 7) == 0, 1 + (i % 6) });
        for (int i = 0; i < 2000; ++i) it.ccs.push_back ({ i * 1.0, i % 128, (i * 3) % 128, 0xB0 });
        t.midiItems.push_back (it);
        s.tracks.push_back (t);
        auto f = dir.getChildFile ("big.hedronset");
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        APP_CHECK (saveSet (s, f, err));
        auto t1 = juce::Time::getMillisecondCounterHiRes();
        ShowSet r;
        APP_CHECK (loadSet (f, r, err));
        auto t2 = juce::Time::getMillisecondCounterHiRes();
        std::printf ("  20000 notes: save %.0f ms, load %.0f ms, %lld KB\n", t1 - t0, t2 - t1, (long long) (f.getSize() / 1024));
        APP_CHECK (sameSet (s, r));
        APP_CHECK (t1 - t0 < 2000 && t2 - t1 < 2000);
    }

    dir.deleteRecursively();
}
