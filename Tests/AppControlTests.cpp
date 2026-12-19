// The foot switch's mapping and what Stage mode shows about where the set is (Source/AppControl.h).

#include "AppTests.h"
#include "../Source/AppControl.h"

#include <cmath>

using namespace sl;
using namespace sl::app;

static bool about (double a, double b, double tol = 1.0e-6) { return std::abs (a - b) < tol; }

void runAppControlTests (int& failures)
{
    {   // the usual numbers, saved and read back, Learn takes a pedal away from the command that had it
        auto map = ControlMap::defaults();
        APP_CHECK (map.triggers[(size_t) Control::PlayStop].text() == "CC 24" && map.triggers[(size_t) Control::NextSong].text() == "CC 25");
        APP_CHECK (map.triggers[(size_t) Control::PrevSong].text() == "CC 26" && map.triggers[(size_t) Control::Panic].text() == "CC 27");
        APP_CHECK (map.triggers[(size_t) Control::NextPart].text() == "CC 20" && map.triggers[(size_t) Control::PrevPart].text() == "CC 21");
        APP_CHECK (map.triggers[(size_t) Control::HelixAgain].kind == ControlTrigger::Kind::None && map.triggers[(size_t) Control::HelixAgain].text() == "-");
        map.input = "FCB1010";
        map.learn (Control::HelixAgain, ControlTrigger::from (juce::MidiMessage::noteOn (3, 60, (juce::uint8) 100)));
        map.learn (Control::Stop, ControlTrigger::from (juce::MidiMessage::programChange (1, 4)));
        map.learn (Control::Play, ControlTrigger::from (juce::MidiMessage::controllerEvent (1, 24, 127)));   // was play / stop's
        APP_CHECK (map.triggers[(size_t) Control::PlayStop].kind == ControlTrigger::Kind::None);
        APP_CHECK (map.triggers[(size_t) Control::Stop].text() == "Program 5");
        APP_CHECK (map.triggers[(size_t) Control::HelixAgain].text().startsWith ("Note 60"));
        const auto back = ControlMap::fromVar (juce::JSON::parse (juce::JSON::toString (map.toVar())));
        APP_CHECK (back.input == "FCB1010");
        for (int i = 0; i < kControls; ++i) APP_CHECK (back.triggers[(size_t) i] == map.triggers[(size_t) i]);
        APP_CHECK (ControlMap::fromVar ({}).triggers[(size_t) Control::PlayStop].text() == "CC 24");   // nothing saved yet
        {
            // REC: learned like the others; settings saved before there was Record keep their pads on the pads
            auto rec = ControlMap::defaults();
            rec.learn (Control::Record, ControlTrigger::from (juce::MidiMessage::controllerEvent (1, 30, 127)));
            rec.learn (Control::Pad1, ControlTrigger::from (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100)));
            const auto again = ControlMap::fromVar (juce::JSON::parse (juce::JSON::toString (rec.toVar())));
            APP_CHECK (again.triggers[(size_t) Control::Record].text() == "CC 30" && again.triggers[(size_t) Control::Pad1].text().startsWith ("Note 36"));
            auto old = rec.toVar();
            old.getDynamicObject()->removeProperty ("version");
            auto* list = old["triggers"].getArray();
            list->remove ((int) Control::Record);   // (as an older Hedron saved it: 17 commands, the pads after Stop + blackout)
            const auto before = ControlMap::fromVar (old);
            APP_CHECK (before.triggers[(size_t) Control::Pad1].text().startsWith ("Note 36"));
            APP_CHECK (before.triggers[(size_t) Control::Record].kind == ControlTrigger::Kind::None);
            APP_CHECK (before.triggers[(size_t) Control::Panic].text() == "CC 27");
            APP_CHECK (controlName (Control::Record) == "Record");
        }
        // what isn't a press
        APP_CHECK (ControlTrigger::from (juce::MidiMessage::controllerEvent (1, 24, 10)).kind == ControlTrigger::Kind::None);
        APP_CHECK (ControlTrigger::from (juce::MidiMessage::noteOff (1, 60)).kind == ControlTrigger::Kind::None);
        APP_CHECK (ControlTrigger::from (juce::MidiMessage::pitchWheel (1, 100)).kind == ControlTrigger::Kind::None);
        APP_CHECK (ControlTrigger::from (juce::MidiMessage::controllerEvent (1, 123, 127)).kind == ControlTrigger::Kind::None);   // all notes off
    }

    {   // reading the pedal: a control change going over 64 is a press, going back a release; notes; program changes
        auto map = ControlMap::defaults();
        map.learn (Control::Pad2, { ControlTrigger::Kind::Note, 40, 0 });
        map.learn (Control::HelixAgain, { ControlTrigger::Kind::Program, 3, 0 });
        map.learn (Control::Stop, { ControlTrigger::Kind::CC, 30, 5 });   // on channel 5 only
        ControlReader reader;
        ControlReader::Hit hit;
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 24, 127), hit) && hit.control == Control::PlayStop && hit.down);
        APP_CHECK (! reader.read (map, juce::MidiMessage::controllerEvent (1, 24, 100), hit));          // still down
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 24, 0), hit) && ! hit.down);
        APP_CHECK (! reader.read (map, juce::MidiMessage::controllerEvent (1, 24, 20), hit));           // still up
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (2, 24, 64), hit) && hit.down); // each channel has its own state
        APP_CHECK (! reader.read (map, juce::MidiMessage::controllerEvent (1, 99, 127), hit));          // nobody's
        APP_CHECK (reader.read (map, juce::MidiMessage::noteOn (9, 40, (juce::uint8) 80), hit) && hit.control == Control::Pad2 && hit.down);
        APP_CHECK (reader.read (map, juce::MidiMessage::noteOff (9, 40), hit) && hit.control == Control::Pad2 && ! hit.down);
        APP_CHECK (reader.read (map, juce::MidiMessage::programChange (1, 3), hit) && hit.control == Control::HelixAgain && hit.down);
        APP_CHECK (! reader.read (map, juce::MidiMessage::controllerEvent (1, 30, 127), hit));
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (5, 30, 127), hit) && hit.control == Control::Stop);
        // a switch that bounces: the same command again within a moment isn't a second press; the pads aren't held back
        APP_CHECK (! reader.bounced (Control::PlayStop, 1000.0) && reader.bounced (Control::PlayStop, 1030.0) && reader.bounced (Control::PlayStop, 1119.0));
        APP_CHECK (! reader.bounced (Control::NextSong, 1040.0));                                       // another command
        APP_CHECK (! reader.bounced (Control::PlayStop, 1000.0 + ControlReader::bounceMs));            // a real second press
        APP_CHECK (! reader.bounced (Control::Panic, 5000.0) && ! reader.bounced (Control::Panic, 5400.0));   // "twice within a second"
        APP_CHECK (! reader.bounced (Control::Pad1, 6000.0) && ! reader.bounced (Control::Pad1, 6010.0));
        for (int i = 0; i < kControls; ++i) APP_CHECK (controlName ((Control) i).isNotEmpty() && controlHint ((Control) i).isNotEmpty());
        APP_CHECK (controlName (Control::Pad3) == "Sample pad 3");
    }

    {   // a latching pedal (127 on one press, 0 on the next): every change is a press, never a release
        auto map = ControlMap::defaults();
        ControlTrigger latch { ControlTrigger::Kind::CC, 40, 0 };
        latch.everyPress = true;
        map.learn (Control::PlayStop, latch);
        ControlReader reader;
        ControlReader::Hit hit;
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 40, 127), hit) && hit.control == Control::PlayStop && hit.down);
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 40, 0), hit) && hit.control == Control::PlayStop && hit.down);
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 40, 0), hit) && hit.down);   // the same value again: a press too
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 40, 127), hit) && hit.down);
        APP_CHECK (! reader.read (map, juce::MidiMessage::controllerEvent (1, 41, 0), hit));             // a CC no command has
        // a Helix command with a set value (CC 23, value 0 on every press): learned from one press, then each press plays / stops
        {
            const auto l = learnPedal ({ { { ControlTrigger::Kind::CC, 23, 0 }, false, 0.0 } }, 10.0);
            APP_CHECK (l.done && l.trigger.number == 23 && l.trigger.everyPress);
            auto helix = ControlMap::defaults();
            helix.learn (Control::PlayStop, l.trigger);
            ControlReader r2;
            for (int i = 0; i < 3; ++i)
                APP_CHECK (r2.read (helix, juce::MidiMessage::controllerEvent (1, 23, 0), hit) && hit.control == Control::PlayStop && hit.down);
        }
        // what makes a Helix send its footswitch commands again, and the moments after it
        APP_CHECK (changesDevice (juce::MidiMessage::programChange (1, 5)) && changesDevice (juce::MidiMessage::controllerEvent (1, 69, 2))
                   && changesDevice (juce::MidiMessage::controllerEvent (1, 50, 127)) && ! changesDevice (juce::MidiMessage::controllerEvent (1, 23, 0))
                   && ! changesDevice (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)));
        APP_CHECK (echoTime (1000.0, 1000.0) && echoTime (1400.0, 1000.0) && echoTime (980.0, 1000.0) && ! echoTime (1600.0, 1000.0) && ! echoTime (900.0, 1000.0));
        // the others stay as they are: CC 25 is on while held
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 25, 127), hit) && hit.down);
        APP_CHECK (reader.read (map, juce::MidiMessage::controllerEvent (1, 25, 0), hit) && ! hit.down);
        // kept in the settings; the same pedal either way
        const auto back = ControlMap::fromVar (map.toVar());
        APP_CHECK (back.triggers[(size_t) Control::PlayStop].everyPress && ! back.triggers[(size_t) Control::NextSong].everyPress);
        APP_CHECK (back.triggers[(size_t) Control::PlayStop] == ControlTrigger ({ ControlTrigger::Kind::CC, 40, 0 }));
        APP_CHECK (back.triggers[(size_t) Control::PlayStop].text() == "CC 40");

        // which messages are the foot switch's own (and so never the light engine's): its pedals at any value
        APP_CHECK (map.uses (juce::MidiMessage::controllerEvent (1, 40, 0)) && map.uses (juce::MidiMessage::controllerEvent (3, 25, 10)));
        APP_CHECK (! map.uses (juce::MidiMessage::controllerEvent (1, 7, 100)) && ! map.uses (juce::MidiMessage::noteOn (1, 96, (juce::uint8) 100)));
        APP_CHECK (! map.uses (juce::MidiMessage::controllerEvent (1, 24, 127)));                       // Play / stop left CC 24 for CC 40
        map.learn (Control::Pad1, { ControlTrigger::Kind::Note, 96, 0 });
        map.learn (Control::Stop, { ControlTrigger::Kind::CC, 30, 5 });
        APP_CHECK (map.uses (juce::MidiMessage::noteOn (1, 96, (juce::uint8) 100)) && map.uses (juce::MidiMessage::noteOff (1, 96)));
        APP_CHECK (map.uses (juce::MidiMessage::controllerEvent (5, 30, 1)) && ! map.uses (juce::MidiMessage::controllerEvent (4, 30, 1)));
        APP_CHECK (! map.uses (juce::MidiMessage::pitchWheel (1, 100)));
    }

    {   // the MIDI monitor: each message in plain words, newest first, the last 64 kept
        auto seen = [] (const juce::MidiMessage& m, double ms, const char* from, MidiSeen::Did did = MidiSeen::Did::Nothing, Control c = Control::count)
        {
            auto s = MidiSeen::of (m, ms, juce::Time (2026, 11, 19, 18, 30, 5, 120).toMilliseconds());
            s.from = from; s.did = did; s.control = c;
            return s;
        };
        const auto cc = seen (juce::MidiMessage::controllerEvent (1, 23, 64), 0.0, "HX Stomp", MidiSeen::Did::Command, Control::PlayStop);
        APP_CHECK (cc.what() == "CC 23 = 64" && cc.channel() == "ch 1" && cc.done() == "Play / stop" && cc.acted());
        APP_CHECK (cc.time() == "18:30:05.12");
        APP_CHECK (cc.line() == juce::String::fromUTF8 ("18:30:05.12  CC 23 = 64 \xc2\xb7 ch 1 \xc2\xb7 HX Stomp  \xe2\x86\x92 Play / stop"));
        APP_CHECK (seen (juce::MidiMessage::controllerEvent (1, 69, 2), 0.0, "HX").what() == "CC 69 = 2 (Helix snapshot 3)");
        APP_CHECK (seen (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), 0.0, "Pads").what() == "Note 36 (C1) on, velocity 100");
        APP_CHECK (seen (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 100), 0.0, "Pads").channel() == "ch 10");
        APP_CHECK (seen (juce::MidiMessage::noteOff (1, 36), 0.0, "Pads").what() == "Note 36 (C1) off");
        APP_CHECK (seen (juce::MidiMessage::programChange (1, 4), 0.0, "HX").what() == "Program 5");   // as the foot switch's sheet counts
        APP_CHECK (seen (juce::MidiMessage::pitchWheel (1, 8192), 0.0, "Keys").what() == "Pitch bend 8192");
        const auto echo = seen (juce::MidiMessage::controllerEvent (1, 23, 0), 0.0, "HX Stomp", MidiSeen::Did::Echo);
        APP_CHECK (echo.done() == "ignored: Helix echo" && ! echo.acted() && echo.line().endsWith ("  ignored: Helix echo"));
        APP_CHECK (seen (juce::MidiMessage::controllerEvent (1, 7, 30), 0.0, "HX").done().isEmpty());
        {
            const juce::uint8 sysex[] = { 0xf0, 0x00, 0x01, 0x0c, 0x22, 0xf7 };
            APP_CHECK (seen (juce::MidiMessage (sysex, 6), 0.0, "HX").what() == "SysEx (6 bytes)" && seen (juce::MidiMessage (sysex, 6), 0.0, "HX").channel().isEmpty());
        }

        MidiMonitor monitor;
        APP_CHECK (monitor.latest().empty());
        for (int i = 0; i < 70; ++i) monitor.add (seen (juce::MidiMessage::controllerEvent (1, 1, i), i, "Keys"));
        auto got = monitor.latest (50);
        APP_CHECK (got.size() == 50 && got.front().what() == "CC 1 = 69" && got.back().what() == "CC 1 = 20");
        APP_CHECK (monitor.latest().size() == (size_t) MidiMonitor::kKept && monitor.latest().back().what() == "CC 1 = 6");
        const auto before = monitor.count();
        monitor.clear();
        APP_CHECK (monitor.latest().empty() && monitor.count() != before);
        monitor.add (seen (juce::MidiMessage::programChange (1, 0), 0.0, "HX"));
        APP_CHECK (monitor.latest().size() == 1 && monitor.latest()[0].what() == "Program 1");

        // after Learn: a Helix that sends the pedal's CC with its snapshot changes (newest first, as the monitor gives them)
        const ControlTrigger pedal { ControlTrigger::Kind::CC, 23, 0 };
        const std::vector<MidiSeen> snapshot { seen (juce::MidiMessage::controllerEvent (1, 23, 0), 1030.0, "HX Stomp"),
                                               seen (juce::MidiMessage::controllerEvent (1, 69, 1), 1000.0, "HX Stomp") };
        APP_CHECK (echoesWithChanges (snapshot, pedal, "HX Stomp") && echoesWithChanges (snapshot, pedal, {}));
        APP_CHECK (! echoesWithChanges (snapshot, pedal, "Other"));                                        // not the foot switch's input
        APP_CHECK (! echoesWithChanges (snapshot, { ControlTrigger::Kind::CC, 24, 0 }, "HX Stomp"));       // another pedal
        APP_CHECK (! echoesWithChanges (snapshot, { ControlTrigger::Kind::Note, 23, 0 }, "HX Stomp"));     // a note is never echoed
        const std::vector<MidiSeen> preset { seen (juce::MidiMessage::controllerEvent (1, 23, 0), 2200.0, "HX Stomp"),
                                             seen (juce::MidiMessage::programChange (1, 3), 2000.0, "HX Stomp") };
        APP_CHECK (echoesWithChanges (preset, pedal, "HX Stomp"));
        // pressed on its own, well apart from the snapshot change: no hint
        const std::vector<MidiSeen> apart { seen (juce::MidiMessage::controllerEvent (1, 23, 0), 5000.0, "HX Stomp"),
                                            seen (juce::MidiMessage::controllerEvent (1, 69, 1), 1000.0, "HX Stomp") };
        APP_CHECK (! echoesWithChanges (apart, pedal, "HX Stomp"));
        // Hedron left it alone as the echo (after a change Hedron sent itself)
        APP_CHECK (echoesWithChanges ({ seen (juce::MidiMessage::controllerEvent (1, 23, 0), 100.0, "HX Stomp", MidiSeen::Did::Echo) }, pedal, "HX Stomp"));
    }

    {   // Learn sees which kind of pedal it is
        using K = ControlTrigger::Kind;
        auto cc = [] (int n, bool down, double ms) { return LearnStep { { K::CC, n, 0 }, down, ms }; };
        APP_CHECK (! learnPedal ({}, 5000.0).done);
        // on, and off again a moment later: on while held
        auto l = learnPedal ({ cc (40, true, 1000.0), cc (40, false, 1150.0) }, 1200.0);
        APP_CHECK (l.done && l.trigger == ControlTrigger ({ K::CC, 40, 0 }) && ! l.trigger.everyPress);
        // on, nothing yet: wait for the foot to come up
        APP_CHECK (! learnPedal ({ cc (40, true, 1000.0) }, 1300.0).done);
        // on and it stays on: a latching pedal
        l = learnPedal ({ cc (40, true, 1000.0) }, 1900.0);
        APP_CHECK (l.done && l.trigger.number == 40 && l.trigger.everyPress);
        // its first message switches it off (it was on): a latching pedal, at once
        l = learnPedal ({ cc (41, false, 1000.0) }, 1001.0);
        APP_CHECK (l.done && l.trigger.number == 41 && l.trigger.everyPress);
        // another pedal moving in between doesn't count as letting go
        APP_CHECK (! learnPedal ({ cc (40, true, 1000.0), cc (41, false, 1100.0) }, 1200.0).done);
        // on, and off only on the next press seconds later (read in one go): latching
        l = learnPedal ({ cc (40, true, 1000.0), cc (40, false, 4000.0) }, 4001.0);
        APP_CHECK (l.done && l.trigger.everyPress);
        // notes and program changes at once; the end of a note played before Learn is nobody's press
        l = learnPedal ({ LearnStep { { K::Note, 50, 0 }, false, 990.0 }, LearnStep { { K::Note, 52, 0 }, true, 1000.0 } }, 1001.0);
        APP_CHECK (l.done && l.trigger == ControlTrigger ({ K::Note, 52, 0 }) && ! l.trigger.everyPress);
        l = learnPedal ({ LearnStep { { K::Program, 3, 0 }, true, 1000.0 } }, 1001.0);
        APP_CHECK (l.done && l.trigger.text() == "Program 4");
        bool down = false;
        APP_CHECK (ControlTrigger::of (juce::MidiMessage::controllerEvent (1, 24, 10), down).kind == K::CC && ! down);
        APP_CHECK (ControlTrigger::of (juce::MidiMessage::noteOff (1, 60), down).kind == K::Note && ! down);
        APP_CHECK (ControlTrigger::of (juce::MidiMessage::controllerEvent (1, 123, 0), down).kind == K::None);
    }

    {   // where the set is: the song, its time, what comes then; where STOP leaves it
        ShowSet set;
        auto region = [] (double a, double b, const char* name, int number) { TimelineMarker m; m.region = true; m.time = a; m.end = b; m.name = name; m.number = number; return m; };
        set.markers.push_back (region (0.0, 100.0, "One", 1));
        set.markers.push_back (region (100.0, 220.0, "Two", 2));
        set.markers.push_back (region (220.0, 300.0, "Three", 3));
        auto track = [] (Role role, std::initializer_list<std::pair<double, double>> clips)
        {
            SetTrack t;
            t.role = role;
            for (const auto& c : clips) { AudioClip clip; clip.file = "x.wav"; clip.position = c.first; clip.length = c.second; t.clips.push_back (clip); }
            return t;
        };
        set.tracks.push_back (track (Role::Song, { { 4.0, 80.0 }, { 104.0, 100.0 }, { 224.0, 60.0 } }));     // the songs: to 84, 204, 284
        set.tracks.push_back (track (Role::Click, { { 0.0, 100.0 }, { 100.0, 120.0 }, { 220.0, 80.0 } }));   // a click right through
        SetTrack h;
        h.kind = SetTrack::Kind::Hedron;
        TimelineItem item;
        item.start = 0.0; item.end = 300.0;
        item.notes.push_back ({ 4.0, 5.0, 0, false, 100 });       // song 1: parts at 4 and 44
        item.notes.push_back ({ 44.0, 45.0, 1, false, 100 });
        item.notes.push_back ({ 50.0, 50.5, 96, false, 100 });    // a flash
        item.notes.push_back ({ 104.0, 105.0, 0, false, 100 });   // song 2
        h.midiItems.push_back (item);
        set.tracks.push_back (h);
        const std::vector<double> starts { 4.0, 104.0, 224.0 };
        const auto songs = songsOf (set);

        APP_CHECK (about (songSoundEnd (set, songs, 0), 84.0) && about (songSoundEnd (set, songs, 1), 204.0) && about (songSoundEnd (set, songs, 2), 284.0));

        auto v = stageView (set, starts, 44.0, 0, 96);
        APP_CHECK (v.song == 0 && v.songs == 3 && v.songName == "One" && about (v.songTime, 40.0) && about (v.songLeft, 40.0) && about (v.songLength, 80.0));
        APP_CHECK (! v.soundOver && about (v.progress, 44.0 / 84.0) && about (v.setLeft, 240.0));
        APP_CHECK (v.next == 1 && v.nextName == "Two" && v.nextWaits && about (v.nextIn, 56.0));
        APP_CHECK (v.partStarts.size() == 2 && about (v.partStarts[0], 4.0 / 84.0) && about (v.partStarts[1], 44.0 / 84.0));   // not the flash, not song 2's
        v = stageView (set, starts, 1.0, 0, 96);                  // the count-in
        APP_CHECK (v.song == 0 && about (v.songTime, -3.0) && ! v.soundOver);
        v = stageView (set, starts, 90.0, 0, 96);                 // the pause after the song
        APP_CHECK (v.song == 0 && v.soundOver && about (v.songLeft, 0.0) && about (v.nextIn, 10.0) && about (v.progress, 1.0));
        set.optionsFor (1).goOn = true;
        v = stageView (set, starts, 90.0, 0, 96);
        APP_CHECK (! v.nextWaits);
        v = stageView (set, starts, 250.0, 0, 96);                // the last song
        APP_CHECK (v.song == 2 && v.next == -1 && about (v.setLeft, 34.0) && v.partStarts.empty());
        v = stageView (set, {}, 104.0, 0, 96);                    // no song starts known yet: counted from the region
        APP_CHECK (v.song == 1 && about (v.songTime, 4.0));
        v = stageView (ShowSet {}, {}, 0.0, 0, 96);
        APP_CHECK (v.song == -1 && v.songs == 0 && v.next == -1);

        // STOP: the start of the song; in the pause after its sound, the next song's start
        APP_CHECK (about (stopTarget (set, 44.0), 0.0) && about (stopTarget (set, 0.5), 0.0));
        APP_CHECK (about (stopTarget (set, 83.9), 0.0) && about (stopTarget (set, 90.0), 100.0));
        APP_CHECK (about (stopTarget (set, 150.0), 100.0) && about (stopTarget (set, 210.0), 220.0));
        APP_CHECK (about (stopTarget (set, 290.0), 220.0));       // the last song: nothing comes after it
        // A spoken cue that opens a song (Post Void's guides start 2 s before the region): the song begins there. Waiting
        // there for PLAY the set is at that song, so SONG >> goes to the one after it (it stood still before: the "next"
        // song was the one it already stood at), STOP stays with it, and Stage mode names it.
        {
            auto cued = set;
            cued.optionsFor (1).goOn = false;
            cued.tracks.push_back (track (Role::Cues, { { 98.0, 4.0 } }));                               // "Two" is announced from 98 to 102
            const auto cs = songsOf (cued);
            APP_CHECK (about (cued.songEntry (cs[1].start, cs[0].start), 98.0));
            APP_CHECK (songAtPlace (cued, cs, 97.9) == 0 && songAtPlace (cued, cs, 98.0) == 1 && songAtPlace (cued, cs, 99.0) == 1 && songAtPlace (cued, cs, 100.0) == 1);
            APP_CHECK (songAtPlace (cued, cs, 150.0) == 1 && songAtPlace (cued, cs, 219.9) == 1 && songAtPlace (cued, cs, 220.0) == 2 && songAtPlace (cued, cs, 500.0) == 2);
            APP_CHECK (songAtPlace (set, songs, 98.0) == 0 && songAtPlace (set, songs, 100.0) == 1 && songAtPlace (set, songs, -1.0) == -1);   // no cue: as songAt
            // the next song from the wait point is the one after: its entry isn't where the set already is
            const int next = songAtPlace (cued, cs, 98.0) + 1;
            APP_CHECK (next == 2 && cued.songEntry (cs[(size_t) next].start, cs[(size_t) next - 1].start) > 98.0 + 1.0);
            v = stageView (cued, starts, 98.0, 0, 96);
            APP_CHECK (v.song == 1 && v.songName == "Two" && ! v.soundOver && v.songTime < 0.0 && v.next == 2 && about (v.progress, 0.0));
            v = stageView (cued, starts, 97.0, 0, 96);
            APP_CHECK (v.song == 0 && v.soundOver && v.next == 1);
            APP_CHECK (about (stopTarget (cued, 98.5), 98.0) && about (stopTarget (cued, 99.9), 98.0));   // stopped in the announcement: back to its start
            APP_CHECK (about (stopTarget (cued, 90.0), 98.0) && about (stopTarget (cued, 150.0), 98.0) && about (stopTarget (cued, 44.0), 0.0));
        }
        // songs left out tonight: what comes then, the time left and STOP pass over them
        {
            auto tonight = set;                                   // One 0-100 (sound to 84), Two 100-220, Three 220-300 (to 284)
            tonight.optionsFor (2).notTonight = true;
            const auto songs = songsOf (tonight);
            APP_CHECK (! notTonight (tonight, songs[0]) && notTonight (tonight, songs[1]) && songsLeftOut (tonight) == std::vector<bool> ({ false, true, false }));
            APP_CHECK (songTonight (tonight, songs, 1, +1) == 2 && songTonight (tonight, songs, 1, -1) == 0 && songTonight (tonight, songs, 0, +1) == 0
                       && songTonight (tonight, songs, 3, +1) == -1 && songTonight (tonight, songs, -1, -1) == -1);
            auto t = stageView (tonight, starts, 44.0, 0, 96);
            APP_CHECK (t.song == 0 && ! t.notTonight && t.next == 2 && t.nextName == "Three" && about (t.nextIn, 56.0));   // it comes when One is over
            APP_CHECK (about (t.setLeft, 284.0 - 44.0 - 120.0));  // without Two
            t = stageView (tonight, starts, 150.0, 0, 96);        // standing in the song that's left out
            APP_CHECK (t.song == 1 && t.notTonight && t.next == 2 && about (t.setLeft, 134.0));
            APP_CHECK (about (stopTarget (tonight, 90.0), 220.0) && about (stopTarget (tonight, 44.0), 0.0) && about (stopTarget (tonight, 150.0), 100.0));
            APP_CHECK (setTotalText (tonight, songs) == "2 songs tonight, 3:00  (1 left out)" && setTotalText (set, songsOf (set)) == "3 songs, 5:00");
            // the last song left out too: One is the last one played
            tonight.optionsFor (3).notTonight = true;
            t = stageView (tonight, starts, 44.0, 0, 96);
            APP_CHECK (t.next == -1 && about (t.setLeft, 40.0));
            APP_CHECK (about (stopTarget (tonight, 90.0), 0.0));  // nothing comes after it tonight: its own start
            t = stageView (tonight, starts, -5.0, 0, 96);
            tonight.optionsFor (1).notTonight = true;
            APP_CHECK (stageView (tonight, starts, 44.0, 0, 96).next == -1 && setTotalText (tonight, songs) == "0 songs tonight, 0:00  (3 left out)");
        }

        // a song with nothing but a click: it never "ends" before its region does
        ShowSet clickOnly;
        clickOnly.markers.push_back (region (0.0, 100.0, "One", 1));
        clickOnly.markers.push_back (region (100.0, 200.0, "Two", 2));
        APP_CHECK (about (stopTarget (clickOnly, 99.0), 0.0));
        clickOnly.tracks.push_back (track (Role::Click, { { 0.0, 60.0 } }));
        APP_CHECK (about (songSoundEnd (clickOnly, songsOf (clickOnly), 0), 60.0));
    }

    APP_CHECK (clockText (0.0) == "0:00" && clockText (72.4) == "1:12" && clockText (3725.0) == "1:02:05");
    APP_CHECK (clockText (-2.5) == "-0:03" && clockText (-0.2) == "-0:01" && clockText (599.9) == "9:59");
}
