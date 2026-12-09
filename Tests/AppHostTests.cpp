#include "AppTests.h"
#include "../Source/AppHost.h"
#include "../Source/ReaperBridge.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>

using namespace sl;

static ShowSet makeSet (const juce::File& folder)
{
    ShowSet s;
    s.file = folder.getChildFile ("test.hedronset");
    s.tempo.set ({ { 0.0, 120.0, 4, 4, false } });
    SetTrack h;
    h.name = "Hedron";
    h.kind = SetTrack::Kind::Hedron;
    TimelineItem a;
    a.start = 0.0; a.end = 20.0; a.name = "Hedron cues - One";
    a.notes.push_back ({ 1.0, 1.5, 0 });
    a.notes.push_back ({ 2.0, 2.1, 80 });
    h.midiItems.push_back (a);
    TimelineItem b;
    b.start = 20.0; b.end = 40.0; b.name = "Hedron cues - Two";
    h.midiItems.push_back (b);
    s.tracks.push_back (h);

    SetTrack drums;
    drums.name = "Drums";
    drums.role = Role::Song;
    AudioClip c;
    c.file = "drums.wav";
    c.position = 4.0;
    c.length = 2.0;
    drums.clips.push_back (c);
    s.tracks.push_back (drums);

    SetTrack helix;
    helix.name = "Helix";
    helix.kind = SetTrack::Kind::Midi;
    TimelineItem m;
    m.start = 0.0; m.end = 10.0;
    m.notes.push_back ({ 3.0, 3.1, 36, false, 100 });
    helix.midiItems.push_back (m);
    s.tracks.push_back (helix);

    TimelineMarker r1; r1.region = true; r1.number = 1; r1.time = 0.0; r1.end = 20.0; r1.name = "One";
    TimelineMarker mk; mk.number = 1; mk.time = 4.0; mk.end = 4.0; mk.name = "Verse 1";
    s.markers = { r1, mk };
    return s;
}

void runAppHostTests (int& failures)
{
    const auto folder = juce::File::createTempFile ("hedron-apphost");
    folder.createDirectory();
    {   // an impulse at 0.5 s into a 2 s file at 44.1 kHz: the drum analysis reads it at the clip's place
        juce::WavAudioFormat wav;
        juce::AudioBuffer<float> buf (1, 88200);
        buf.clear();
        buf.setSample (0, 22050, 1.0f);
        std::unique_ptr<juce::OutputStream> os (folder.getChildFile ("drums.wav").createOutputStream().release());
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), 44100.0, 1, 16, {}, 0));
        if (w != nullptr) { os.release(); w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()); }
    }

    {   // changed since it was saved? Undo back to the saved state and it isn't; a set that was never a file stays so
        SetDocument d;
        d.replace (makeSet (folder));
        APP_CHECK (! d.isDirty());
        d.edit ("one", [] (ShowSet& s) { s.masterVolume = 0.5f; });
        APP_CHECK (d.isDirty());
        d.undo();
        APP_CHECK (! d.isDirty());
        d.redo();
        APP_CHECK (d.isDirty());
        d.markSaved();
        APP_CHECK (! d.isDirty());
        d.undo();
        APP_CHECK (d.isDirty());            // the file has the change, the set doesn't
        d.edit ("two", [] (ShowSet& s) { s.masterVolume = 0.25f; });
        d.undo();
        APP_CHECK (d.isDirty());            // (the saved state is a redo away no more: it stays changed)
        d.markSaved();
        for (int i = 0; i < 250; ++i) d.edit ("many", [i] (ShowSet& s) { s.masterVolume = 0.001f * (float) i; });
        while (d.undo()) {}
        APP_CHECK (d.isDirty());            // the history is 200 steps long: this isn't the saved state
        d.replace (makeSet (folder));
        APP_CHECK (! d.isDirty());
        d.markUnsaved();
        APP_CHECK (d.isDirty());
        d.edit ("three", [] (ShowSet& s) { s.masterVolume = 0.5f; });
        d.undo();
        APP_CHECK (d.isDirty());
        d.markSaved();
        APP_CHECK (! d.isDirty());
    }

    SetDocument doc;
    AppPlayer player;
    AppHost host (doc, player);
    doc.replace (makeSet (folder));
    using A = AppHost::Impl;

    {   // reading: Hedron's items, the markers, a grid at 120 bpm
        TimelineData d;
        APP_CHECK (A::read (host, d));
        APP_CHECK (d.items.size() == 2 && d.items[0].notes.size() == 2);
        APP_CHECK (d.markers.size() == 2);
        APP_CHECK (d.grid.size() > 20 && std::abs (d.grid[4].time - 2.0) < 1.0e-9 && d.grid[4].beat == 0);
    }
    {   // an edit: one note moved to the second item, an event, a marker renamed; undo through the document
        const int before = A::changeCount (host);
        EditPlan p;
        p.name = "Hedron: test";
        p.remove.push_back ({ 2.0, 2.1, 80 });
        p.add.push_back ({ 25.0, 25.2, 81, 3 });
        p.add.push_back ({ 45.0, 45.2, 81 });   // outside every item: left out
        p.addEvents.push_back ({ 25.0, 0xB0, 23, 1 });
        MarkerMove mm; mm.number = 1; mm.from = 4.0; mm.to = 6.0; mm.name = "Chorus 1";
        p.markers.push_back (mm);
        int skipped = -1;
        APP_CHECK (A::apply (host, p, &skipped));
        APP_CHECK (skipped == 1);
        APP_CHECK (A::changeCount (host) > before);
        TimelineData d;
        A::read (host, d);
        APP_CHECK (d.items[0].notes.size() == 1);
        APP_CHECK (d.items[1].notes.size() == 1 && d.items[1].notes[0].pitch == 81 && d.items[1].notes[0].velocity == 3);
        APP_CHECK (d.items[1].ccs.size() == 1 && d.items[1].ccs[0].number == 23);
        bool moved = false;
        for (const auto& m : d.markers) moved = moved || (! m.region && m.name == "Chorus 1" && std::abs (m.time - 6.0) < 1.0e-9);
        APP_CHECK (moved);
        APP_CHECK (doc.undoName() == "Hedron: test");
        APP_CHECK (doc.undo());
        A::read (host, d);
        APP_CHECK (d.items[0].notes.size() == 2 && d.items[1].notes.empty());
        APP_CHECK (doc.redo());
    }
    {   // songs: add, rename, remove regions
        APP_CHECK (A::addRegion (host, 20.0, 40.0, "Two"));
        std::vector<TimelineMarker> ms;
        A::readMarkers (host, ms);
        int number = -1;
        for (const auto& m : ms) if (m.region && m.name == "Two") number = m.number;
        APP_CHECK (number == 2);
        APP_CHECK (A::renameRegion (host, number, 20.0, 40.0, "Second"));
        A::readMarkers (host, ms);
        bool renamed = false;
        for (const auto& m : ms) renamed = renamed || (m.region && m.name == "Second");
        APP_CHECK (renamed);
        APP_CHECK (A::removeRegion (host, number));
        A::readMarkers (host, ms);
        APP_CHECK (ms.size() == 2);
    }
    {   // transport, time selection, loop
        A::seek (host, 12.5);
        auto t = A::transport (host);
        APP_CHECK (! t.playing && std::abs (t.editCursor - 12.5) < 1.0e-9 && std::abs (t.playPosition - 12.5) < 1.0e-9);
        A::setTimeSelection (host, 3.0, 7.0);
        double a = 0, b = 0;
        A::getTimeSelection (host, a, b);
        APP_CHECK (a == 3.0 && b == 7.0);
        bool rep = false;
        A::setLoop (host, 1.0, 2.0, true);
        A::getLoop (host, a, b, rep);
        APP_CHECK (a == 1.0 && b == 2.0 && rep);
    }
    {   // the other tracks, their MIDI, their audio for the drum analysis
        const auto tracks = A::audioTracks (host);
        APP_CHECK (tracks.size() == 2 && tracks[0].name == "Drums" && tracks[0].audioItems == 1 && tracks[1].midiItems == 1);
        std::vector<DrumNote> notes;
        APP_CHECK (A::readTrackMidi (host, 2, 0.0, 10.0, notes));
        APP_CHECK (notes.size() == 1 && notes[0].pitch == 36 && std::abs (notes[0].time - 3.0) < 1.0e-9);
        std::vector<float> mono;
        APP_CHECK (A::readTrackAudio (host, 1, 4.0, 6.0, 22050, mono, {}));
        APP_CHECK (mono.size() == 44100);
        size_t peak = 0;
        for (size_t i = 0; i < mono.size(); ++i) if (std::abs (mono[i]) > std::abs (mono[peak])) peak = i;
        APP_CHECK (std::abs ((double) peak / 22050.0 - 0.5) < 0.002);
        const auto song = A::songAudio (host, 5.0);
        APP_CHECK (song.found && song.start == 4.0 && song.end == 6.0);
    }
    {   // a new item when a song has none yet
        APP_CHECK (A::createMidiItem (host, 40.0, 60.0, "Hedron parts - Three"));
        TimelineData d;
        A::read (host, d);
        APP_CHECK (d.items.size() == 3 && d.items[2].name == "Hedron parts - Three");
    }
    {   // one undo history in the app: the Timeline tab's steps (through the bridge) and the Set tab's (the document)
        SetDocument d2;
        AppPlayer p2;
        AppHost h2 (d2, p2);
        d2.replace (makeSet (folder));
        ReaperBridge bridge;
        bridge.attachApp (&h2);
        auto notes = [&] { return (int) d2.get().tracks[0].midiItems[0].notes.size(); };
        auto volume = [&] { return d2.get().tracks[1].volume; };
        int look = 0;                                                    // something in the show, changed beside the set

        EditPlan del;
        del.name = "Hedron: delete a hit";
        del.remove.push_back ({ 2.0, 2.1, 80 });
        APP_CHECK (bridge.applyEdit (del, 0) && notes() == 1);            // 1: a Timeline edit
        d2.edit ("Track volume", [] (ShowSet& s) { s.tracks[1].volume = 0.5f; });   // 2: a Set tab edit
        APP_CHECK (bridge.applyEdit (EditPlan {}, 0, nullptr, [&] { look = 0; }, [&] { look = 1; }));   // 3: the show only
        look = 1;
        EditPlan add;
        add.name = "Hedron: add a hit";
        add.add.push_back ({ 3.0, 3.2, 82 });
        APP_CHECK (bridge.applyEdit (add, 0) && notes() == 2);            // 4: a Timeline edit

        APP_CHECK (bridge.undoInOrder (false) == "Hedron: add a hit" && notes() == 1 && look == 1);
        bridge.undoInOrder (false);
        APP_CHECK (look == 0 && volume() == 0.5f);                        // 3 went back, not 2
        APP_CHECK (bridge.undoInOrder (false) == "Track volume" && volume() == 1.0f && notes() == 1);
        APP_CHECK (bridge.undoInOrder (false) == "Hedron: delete a hit" && notes() == 2);
        APP_CHECK (bridge.undoInOrder (false).isEmpty());
        APP_CHECK (d2.undoName().isEmpty());                              // undone as the set's own steps: none left behind

        APP_CHECK (bridge.undoInOrder (true) == "Hedron: delete a hit" && notes() == 1);
        APP_CHECK (bridge.undoInOrder (true) == "Track volume" && volume() == 0.5f && look == 0);
        bridge.undoInOrder (true);
        APP_CHECK (look == 1 && notes() == 1);
        APP_CHECK (bridge.undoInOrder (true) == "Hedron: add a hit" && notes() == 2);
        APP_CHECK (bridge.undoInOrder (true).isEmpty());

        // the bug this replaces: undo of a Timeline edit through the set's history, then the Timeline's own undo,
        // put a deleted hit back twice
        bridge.undoInOrder (false);                                       // the added hit goes
        d2.undo();                                                        // (as the Edit menu used to) the show-only step isn't the set's, so: the volume
        APP_CHECK (volume() == 1.0f);
        bridge.undoInOrder (false);                                       // the show's step
        bridge.undoInOrder (false);                                       // the deleted hit comes back, once
        APP_CHECK (notes() == 2 && bridge.undoInOrder (false).isEmpty());

        // a new edit after an undo: nothing stale to redo
        APP_CHECK (bridge.applyEdit (del, 0) && notes() == 1);
        bridge.undoInOrder (false);
        d2.edit ("Track volume", [] (ShowSet& s) { s.tracks[1].volume = 0.25f; });
        APP_CHECK (bridge.undoInOrder (true).isEmpty() && notes() == 2);

        // another set: the history starts empty
        d2.replace (makeSet (folder));
        APP_CHECK (bridge.undoInOrder (false).isEmpty() && bridge.undoInOrder (true).isEmpty());
        bridge.attachApp (nullptr);
    }
    folder.deleteRecursively();
}
