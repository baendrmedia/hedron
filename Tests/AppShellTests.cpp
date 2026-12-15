#include "AppTests.h"
#include "../Source/AppLogic.h"
#include "../Source/AppPlayer.h"
#include "../Source/AppHost.h"
#include "../Source/ReaperBridge.h"
#include "../Source/RppImport.h"
#include "../Source/GlowCache.h"
#include "../Source/AppControl.h"
#include "../Source/SongLevels.h"
#include "../Source/AudioSpectrum.h"
#include "../Source/AudioOverview.h"
#include "../Source/ReleaseNotes.h"
#include "../Source/DemoSet.h"
#include "DemoData.h"

#include <cmath>

using namespace sl;
using namespace sl::app;

static bool nearly (double a, double b, double tol = 1.0e-6) { return std::abs (a - b) < tol; }

static void runSongLevelTests (int& failures);
static void runSpectrumTests (int& failures);

void runAppShellTests (int& failures)
{
    runSongLevelTests (failures);
    runSpectrumTests (failures);

    {   // output names: plain, named pairs, split pairs
        OutputNames n;
        APP_CHECK (plainOutputName (2, false) == "Outputs 3/4");
        APP_CHECK (plainOutputName (2, true) == "Output 3");
        APP_CHECK (outputLabel (n, 0, false) == "Outputs 1/2");
        n.pairFor (0).name = "PA";
        n.pairFor (2).split = true;
        n.pairFor (2).left = "Click";
        n.pairFor (2).right = "Cues";
        APP_CHECK (outputLabel (n, 0, false) == "PA (1/2)");
        APP_CHECK (outputLabel (n, 1, true) == "PA right (2)");
        APP_CHECK (outputLabel (n, 2, true) == "Click (3)");
        APP_CHECK (outputLabel (n, 3, true) == "Cues (4)");
        APP_CHECK (outputLabel (n, 2, false) == "Click + Cues (3/4)");
        APP_CHECK (outputLabel (n, 4, false) == "Outputs 5/6");
        APP_CHECK (outputLabel (n, 2, TrackOutput { 4, false, 1.0f }) == "Outputs 5/6 (not on this interface)");
        APP_CHECK (outputLabel (n, 6, TrackOutput { 4, false, 1.0f }) == "Outputs 5/6");
        APP_CHECK (routeLabel (n, 6, {}) == "Off");
        APP_CHECK (routeLabel (n, 6, { { 0, false, 1.0f }, { 2, true, 1.0f } }) == "PA (1/2) + Click (3)");

        // what a picker offers on 6 outputs: PA, Click, Cues, 5/6, then the single sides of the unsplit pairs
        const auto c = outputChoices (n, 6);
        APP_CHECK (c.size() == 8);
        APP_CHECK (c[0].label == "PA (1/2)" && ! c[0].mono && ! c[0].single);
        APP_CHECK (c[1].label == "Click (3)" && c[1].mono && c[1].channel == 2 && ! c[1].single);
        APP_CHECK (c[3].label == "Outputs 5/6" && c[3].channel == 4);
        APP_CHECK (c[4].label == "PA left (1)" && c[4].single);
        APP_CHECK (c[7].label == "Output 6" && c[7].channel == 5);
        // an odd number of outputs: the last one alone
        const auto odd = outputChoices ({}, 3);
        APP_CHECK (odd.size() == 4 && odd[1].label == "Output 3" && odd[1].mono);
        APP_CHECK (outputChoices ({}, 0).empty());

        // there and back through the settings
        const auto back = OutputNames::fromVar (juce::JSON::parse (juce::JSON::toString (n.toVar())));
        APP_CHECK (back.pairs.size() == 2 && back.pairs[0].name == "PA" && back.pairs[1].split && back.pairs[1].right == "Cues");

        APP_CHECK (outputExists ({ 0, false, 1.0f }, 2) && ! outputExists ({ 1, false, 1.0f }, 2) && outputExists ({ 1, true, 1.0f }, 2));
    }
    {   // a new user's one place: Home, every role (the original song too) on outputs 1/2
        const auto home = defaultLayouts();
        APP_CHECK (home.size() == 1 && home[0].name == "Home" && layoutLine (home[0], {}, 2, true) == "everything > Outputs 1/2");
        for (const auto& role : home[0].outputs) APP_CHECK (role.size() == 1 && role[0].channel == 0 && ! role[0].mono);
        APP_CHECK (outputsNeeded (home[0]) == 2 && startLayout (home, 2) == 0 && home[0].deviceName.isEmpty());
    }
    {   // layouts: through the settings, and the one that fits an interface
        const auto layouts = exampleLayouts();
        const auto back = layoutsFromVar (juce::JSON::parse (juce::JSON::toString (layoutsToVar (layouts))));
        APP_CHECK (back.size() == layouts.size());
        for (size_t i = 0; i < juce::jmin (back.size(), layouts.size()); ++i)
        {
            APP_CHECK (back[i].name == layouts[i].name);
            for (int r = 0; r < kRoles; ++r)
            {
                APP_CHECK (back[i].outputs[(size_t) r].size() == layouts[i].outputs[(size_t) r].size());
                if (! back[i].outputs[(size_t) r].empty() && ! layouts[i].outputs[(size_t) r].empty())
                    APP_CHECK (back[i].outputs[(size_t) r][0].channel == layouts[i].outputs[(size_t) r][0].channel
                               && back[i].outputs[(size_t) r][0].mono == layouts[i].outputs[(size_t) r][0].mono);
            }
        }
        APP_CHECK (bestLayoutFor (layouts, 32) == 0);   // the X32
        APP_CHECK (bestLayoutFor (layouts, 2) == 1);    // 2 outputs: the concert layout
        APP_CHECK (bestLayoutFor ({}, 2) == -1);
        APP_CHECK (layoutSummary (layouts[1], {}, 2).contains ("Click: Output 1"));
    }
    {   // what a track is
        APP_CHECK (guessRole ("Click") == Role::Click && guessRole ("KLICK 120") == Role::Click);
        APP_CHECK (guessRole ("Guide") == Role::Cues && guessRole ("Count-in") == Role::Cues);
        APP_CHECK (guessRole ("Samples L") == Role::Samples && guessRole ("Bells FX") == Role::Samples);
        APP_CHECK (guessRole ("Blutmond backing") == Role::Song);
        SetTrack t;
        t.role = Role::Click;
        APP_CHECK (trackKindLabel (t) == "Click");
        t.kind = SetTrack::Kind::Midi;
        APP_CHECK (trackKindLabel (t) == "MIDI");
        t.kind = SetTrack::Kind::Hedron;
        APP_CHECK (trackKindLabel (t) == "Lights");

        // a role's outputs from the layout, own outputs when asked for
        ShowSet set;
        SetTrack a;
        a.role = Role::Click;
        const auto layouts = exampleLayouts();
        auto outs = trackOutputs (set, a, layouts[0]);
        APP_CHECK (outs.size() == 1 && outs[0].channel == 2 && outs[0].mono);
        a.ownOutputs = true;
        a.toMaster = true;
        a.outputs = { { 6, false, 1.0f } };
        outs = trackOutputs (set, a, layouts[0]);
        APP_CHECK (outs.size() == 2 && outs[0].channel == 0 && outs[1].channel == 6);
    }
    {   // songs, time and bars
        ShowSet set = emptySet();
        APP_CHECK (set.hedronTrack() == 0);
        set.file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-test-set/My set.hedronset");
        const auto media = set.file.getParentDirectory().getChildFile ("Media");
        const double first = addSong (set, "Blutmond", { { media.getChildFile ("Blutmond.wav"), 200.0 }, { media.getChildFile ("Blutmond click.wav"), 190.0 } });
        APP_CHECK (nearly (first, 0.0));
        const double second = addSong (set, "Banshee", { { juce::File ("/somewhere/else/Banshee.wav"), 100.0 } });
        auto songs = songsOf (set);
        APP_CHECK (songs.size() == 2 && songs[0].name == "Blutmond" && songs[1].name == "Banshee");
        // 120 bpm 4/4: two bars of count-in (4 s), the file after it; the next song on a bar after a gap
        APP_CHECK (nearly (songs[0].end, 204.0));
        APP_CHECK (second >= 208.0 && nearly (std::fmod (second, 2.0), 0.0));
        APP_CHECK (set.tracks.size() == 3);   // Hedron, Backing track, Click
        APP_CHECK (set.tracks[1].role == Role::Song && set.tracks[1].clips.size() == 2);
        APP_CHECK (set.tracks[2].role == Role::Click && set.tracks[2].clips.size() == 1);
        APP_CHECK (set.tracks[1].clips[0].file == "Media/Blutmond.wav");            // inside the set's folder: relative
        APP_CHECK (juce::File::isAbsolutePath (set.tracks[1].clips[1].file));        // elsewhere: as it is
        APP_CHECK (nearly (set.tracks[1].clips[0].position, 4.0));
        APP_CHECK (set.markers[1].number == 2);

        APP_CHECK (songAt (songs, 0.0) == 0 && songAt (songs, 150.0) == 0 && songAt (songs, second + 1.0) == 1 && songAt (songs, -1.0) == -1);
        APP_CHECK (tracksInSong (set, songs[0]).size() == 2 && tracksInSong (set, songs[1]).size() == 1);

        APP_CHECK (timeText (187.4) == "3:07" && timeText (0.0) == "0:00" && timeText (3723.0) == "1:02:03");
        APP_CHECK (barText (set.tempo, 0.0, 0.0) == "1.1");
        APP_CHECK (barText (set.tempo, 0.0, 2.6) == "2.2");
        APP_CHECK (barText (set.tempo, 10.0, 12.1) == "2.1");     // counted from the song's start
        APP_CHECK (barText (set.tempo, 10.0, 5.0) == "-");
        APP_CHECK (gainText (1.0f) == "0 dB" && gainText (0.0f) == "off" && gainText (0.5f) == "-6.0 dB");

        // missing files, and finding them again in a folder
        auto none = [] (const juce::File&) { return false; };
        auto missing = missingFiles (set, none);
        APP_CHECK (missing.size() == 3);
        set.samplePads.push_back ({ "Bell", "Media/bell.wav", 1.0f, false, 0, -1 });
        APP_CHECK (missingFiles (set, none).size() == 4 && missingFiles (set, none).back().pad == 0);
        const auto found = set.file.getParentDirectory().getChildFile ("Found/banshee.wav");
        auto onlyFound = [&found] (const juce::File& f) { return f == found; };
        APP_CHECK (relink (set, { { "banshee.wav", found } }, none) == 1);
        APP_CHECK (set.tracks[1].clips[1].file == "Found/banshee.wav");
        APP_CHECK (missingFiles (set, onlyFound).size() == 3);

        // saved somewhere else: the paths still find their files
        {
            auto copy = set;
            const auto was = copy.resolve (copy.tracks[1].clips[0].file);
            moveSetTo (copy, set.file.getParentDirectory().getChildFile ("Media/Inside.hedronset"));
            APP_CHECK (copy.tracks[1].clips[0].file == "Blutmond.wav" && copy.resolve (copy.tracks[1].clips[0].file) == was);
            APP_CHECK (juce::File::isAbsolutePath (copy.tracks[1].clips[1].file) && copy.resolve (copy.tracks[1].clips[1].file) == found);
        }

        // the words the voice needs: the song names and the count
        set.cues.partNames = true;
        set.markers.push_back ({ 20.0, 0.0, false, 1, "Chorus 2 blue", 0 });
        const auto words = cueWords (set);
        APP_CHECK (words.size() == 11 && words[0].text == "Blutmond" && words[0].stem == "blutmond" && words[2].stem == "one" && words.back().stem == "chorus");
        APP_CHECK (cueStem (" Jekyll / Hyde? ") .containsChar ('/') == false);
    }
    {   // MIDI changes in a song, at bar and beat
        ShowSet set;   // 120 bpm, 4/4
        SongInfo song { 0, "Blutmond", 10.0, 110.0 };
        APP_CHECK (nearly (barBeatToTime (set.tempo, 10.0, 1, 1.0), 10.0));
        APP_CHECK (nearly (barBeatToTime (set.tempo, 10.0, 17, 1.0), 42.0));
        APP_CHECK (nearly (barBeatToTime (set.tempo, 10.0, 2, 3.5), 13.25));
        APP_CHECK (nearly (barBeatToTime (set.tempo, 10.0, 400, 1.0), 10.0 + 399 * 2.0));   // a long way in
        int bar = 0; double beat = 0.0;
        timeToBarBeat (set.tempo, 10.0, 42.0, bar, beat);
        APP_CHECK (bar == 17 && nearly (beat, 1.0));
        timeToBarBeat (set.tempo, 10.0, 13.25, bar, beat);
        APP_CHECK (bar == 2 && nearly (beat, 3.5));
        APP_CHECK (barBeatText (set.tempo, 10.0, 42.0) == "Bar 17, beat 1");
        APP_CHECK (barBeatText (set.tempo, 10.0, 13.25) == "Bar 2, beat 3.50");

        SetTrack helix;
        helix.name = "Helix";
        helix.kind = SetTrack::Kind::Midi;
        addMidiChange (helix, song, { MidiChange::Kind::Program, 42.0, 5, 0 });
        APP_CHECK (helix.midiItems.size() == 1 && nearly (helix.midiItems[0].start, 10.0) && nearly (helix.midiItems[0].end, 110.0));   // an item over the song
        addMidiChange (helix, song, { MidiChange::Kind::Control, 12.0, 69, 2 });
        addMidiChange (helix, song, { MidiChange::Kind::Note, 20.0, 60, 100, 0.5 });
        APP_CHECK (helix.midiItems.size() == 1 && helix.midiItems[0].ccs.size() == 2 && helix.midiItems[0].notes.size() == 1);
        auto changes = midiChanges (helix, song);
        APP_CHECK (changes.size() == 3);
        APP_CHECK (midiChangeText (changes[0]) == "Control 69 = 2" && midiChangeText (changes[2]) == "Program 5");
        APP_CHECK (midiChangeText (changes[1]).startsWith ("Note C3 (60), velocity 100"));

        // a Helix's own words, with the plain form after them
        using HM = HelixModel;
        APP_CHECK (helixModel ("Midi In Helix Jan", "HELIX") == HM::Four && helixModel ("Guitar", "2- Line 6 Helix") == HM::Four);
        APP_CHECK (helixModel ("Helix Jan", "HX Stomp") == HM::Three && helixModel ("Jan", "HX Stomp XL") == HM::Four && helixModel ("FX", "HX Effects") == HM::Four);
        APP_CHECK (helixModel ("Midi In Helix Jan", "") == HM::Unknown && helixModel ("Helix Rene", "UM-ONE") == HM::Unknown && helixModel ("Jan HX", "") == HM::Unknown);
        APP_CHECK (helixModel ("Jan's HX Stomp", "UM-ONE") == HM::Three);
        APP_CHECK (helixModel ("Amp", "UM-ONE") == HM::None && helixModel ("Amp", "") == HM::None && helixModel ("Phoenix", "") == HM::None);
        APP_CHECK (helixPresetName (0, HM::Four) == "01A" && helixPresetName (3, HM::Four) == "01D" && helixPresetName (4, HM::Four) == "02A" && helixPresetName (127, HM::Four) == "32D");
        APP_CHECK (helixPresetName (0, HM::Three) == "01A" && helixPresetName (2, HM::Three) == "01C" && helixPresetName (3, HM::Three) == "02A" && helixPresetName (125, HM::Three) == "42C");
        APP_CHECK (helixPresetName (126, HM::Three).isEmpty() && helixPresetName (128, HM::Four).isEmpty() && helixPresetName (5, HM::Unknown).isEmpty() && helixPresetName (-1, HM::Four).isEmpty());
        for (int p = 0; p < 128; ++p) APP_CHECK (helixPresetProgram (helixPresetName (p, HM::Four), HM::Four) == p);
        for (int p = 0; p < 126; ++p) APP_CHECK (helixPresetProgram (helixPresetName (p, HM::Three), HM::Three) == p);
        APP_CHECK (helixPresetProgram ("2b", HM::Four) == 5 && helixPresetProgram (" 02B ", HM::Three) == 4 && helixPresetProgram ("6A", HM::Four) == 20);
        APP_CHECK (helixPresetProgram ("01D", HM::Three) == -1 && helixPresetProgram ("33A", HM::Four) == -1 && helixPresetProgram ("00A", HM::Four) == -1
                   && helixPresetProgram ("5", HM::Four) == -1 && helixPresetProgram ("02B", HM::Unknown) == -1 && helixPresetProgram ("", HM::Four) == -1);
        MidiChange pc; pc.kind = MidiChange::Kind::Program; pc.number = 5;
        APP_CHECK (midiChangeText (pc, HM::Four) == "Preset 02B  (program 5)" && midiChangeText (pc, HM::Three) == "Preset 02C  (program 5)");
        APP_CHECK (midiChangeText (pc, HM::Unknown) == "Preset: program 5  (02B on a Helix, 02C on an HX Stomp)" && midiChangeText (pc, HM::None) == "Program 5");
        pc.number = 127;
        APP_CHECK (midiChangeText (pc, HM::Three) == "Program 127" && midiChangeText (pc, HM::Four) == "Preset 32D  (program 127)");
        MidiChange cc; cc.kind = MidiChange::Kind::Control; cc.number = 69; cc.value = 2;
        APP_CHECK (midiChangeText (cc, HM::Four) == "Snapshot 3  (control 69 = 2)" && midiChangeText (cc, HM::Unknown) == "Snapshot 3  (control 69 = 2)" && midiChangeText (cc, HM::None) == "Control 69 = 2");
        cc.value = 8;  APP_CHECK (midiChangeText (cc, HM::Four) == "Next snapshot  (control 69 = 8)");
        cc.value = 40; APP_CHECK (midiChangeText (cc, HM::Four) == "Control 69 = 40");
        cc.number = 50; cc.value = 127;
        APP_CHECK (midiChangeText (cc, HM::Three) == "Footswitch 2  (control 50 = 127)" && helixFootswitch (49) == 1 && helixFootswitch (53) == 5 && helixFootswitch (54) == 0 && helixFootswitch (48) == 0);
        APP_CHECK (helixFootswitchCC (1) == 49 && helixFootswitchCC (5) == 53 && helixFootswitchCC (6) == -1 && helixFootswitchCC (0) == -1);
        cc.number = 7;
        APP_CHECK (midiChangeText (cc, HM::Four) == "Control 7 = 127" && midiChangeText (changes[1], HM::Four) == midiChangeText (changes[1]));
        APP_CHECK (midiChanges (helix, { 1, "Other", 200.0, 300.0 }).empty());
        removeMidiChange (helix, changes[0]);
        changes = midiChanges (helix, song);
        APP_CHECK (changes.size() == 2 && changes[1].kind == MidiChange::Kind::Program && helix.midiItems[0].ccs[0].status == 0xC0);

        auto msgs = midiChangeMessages (changes[1], 3);
        APP_CHECK (msgs.size() == 1 && msgs[0].isProgramChange() && msgs[0].getProgramChangeNumber() == 5 && msgs[0].getChannel() == 3);
        msgs = midiChangeMessages (changes[0], 0);
        APP_CHECK (msgs.size() == 2 && msgs[0].isNoteOn() && msgs[1].isNoteOff() && msgs[0].getChannel() == 1);
    }
    {   // the Timeline's Show lanes: MIDI changes in the device's words, laid out readably, edited as undo steps of the
        // set (what the Changes sheet counts); count-ins
        using HM = HelixModel;
        using K = MidiChange::Kind;
        MidiChange pc; pc.kind = K::Program; pc.number = 5;
        APP_CHECK (midiChangeLabel (pc, HM::Four, false) == "Preset 02B" && midiChangeLabel (pc, HM::Four, true) == "02B" && midiChangeLabel (pc, HM::Three, true) == "02C");
        APP_CHECK (midiChangeLabel (pc, HM::None, false) == "Program 5" && midiChangeLabel (pc, HM::None, true) == "PC 5" && midiChangeLabel (pc, HM::Unknown, true) == "PC 5");
        MidiChange snap; snap.kind = K::Control; snap.number = 69; snap.value = 2;
        APP_CHECK (midiChangeLabel (snap, HM::Four, true) == "Snap 3" && midiChangeLabel (snap, HM::Three, false) == "Snapshot 3");
        APP_CHECK (midiChangeLabel (snap, HM::None, true) == "CC 69=2" && midiChangeLabel (snap, HM::None, false) == "Control 69 = 2");
        MidiChange fs = snap; fs.number = 50; fs.value = 127;
        APP_CHECK (midiChangeLabel (fs, HM::Four, true) == "FS 2" && midiChangeLabel (fs, HM::Unknown, false) == "Footswitch 2");
        MidiChange note; note.kind = K::Note; note.number = 60; note.value = 100;
        APP_CHECK (midiChangeLabel (note, HM::Four, true) == "C3" && midiChangeLabel (note, HM::None, false) == "Note C3");
        APP_CHECK (midiLaneName ("Midi In Helix Jan") == "Helix Jan" && midiLaneName ("MIDI Helix Rene") == "Helix Rene" && midiLaneName ("Helix Jan") == "Helix Jan");
        APP_CHECK (midiLaneName ("Amp MIDI") == "Amp" && midiLaneName ("MIDI") == "MIDI" && midiLaneName ("Midi In") == "Midi In" && midiLaneName (" Midi Out Board ") == "Board");

        // the editor's boxes, both ways (the Changes sheet and the timeline's popup share them)
        int what = 0;
        juce::String n, v;
        midiChangeToFields (pc, HM::Four, what, n, v);
        auto back = midiChangeFromFields (what, n, v, HM::Four);
        APP_CHECK (what == kWhatPreset && n == "02B" && back.kind == K::Program && back.number == 5);
        midiChangeToFields (snap, HM::Four, what, n, v);
        back = midiChangeFromFields (what, n, v, HM::Four);
        APP_CHECK (what == kWhatSnapshot && n == "3" && back.kind == K::Control && back.number == 69 && back.value == 2);
        midiChangeToFields (fs, HM::Three, what, n, v);
        back = midiChangeFromFields (what, n, v, HM::Three);
        APP_CHECK (what == kWhatFootswitch && n == "2" && back.number == 50 && back.value == 127);
        midiChangeToFields (snap, HM::None, what, n, v);
        back = midiChangeFromFields (what, n, v, HM::None);
        APP_CHECK (what == kWhatControl && n == "69" && v == "2" && back.number == 69 && back.value == 2);
        APP_CHECK (midiChangeFromFields (kWhatPreset, "5", "", HM::Four).number == 5 && midiChangeFromFields (kWhatPreset, "3a", "", HM::Three).number == 6);
        APP_CHECK (midiFieldsProblem (kWhatPreset, "02B", "", HM::Four).isEmpty() && midiFieldsProblem (kWhatPreset, "5", "", HM::Unknown).isEmpty());
        APP_CHECK (midiFieldsProblem (kWhatPreset, "45A", "", HM::Three) == "No preset 45A on an HX Stomp: 01A to 42C." && midiFieldsProblem (kWhatPreset, "01D", "", HM::Three).isNotEmpty());
        APP_CHECK (midiFieldsProblem (kWhatPreset, "33A", "", HM::Four) == "No preset 33A on a Helix: 01A to 32D." && midiFieldsProblem (kWhatPreset, "02B", "", HM::Unknown).isNotEmpty());
        APP_CHECK (midiFieldsProblem (kWhatPreset, "200", "", HM::Four).isNotEmpty() && midiFieldsProblem (kWhatPreset, "", "", HM::Four).isNotEmpty());
        APP_CHECK (midiFieldsProblem (kWhatSnapshot, "9", "", HM::Four) == "Snapshots go from 1 to 8." && midiFieldsProblem (kWhatSnapshot, "8", "", HM::Four).isEmpty());
        APP_CHECK (midiFieldsProblem (kWhatFootswitch, "0", "", HM::Four).isNotEmpty() && midiFieldsProblem (kWhatFootswitch, "5", "", HM::Four).isEmpty());
        APP_CHECK (midiFieldsProblem (kWhatControl, "7", "", HM::None) == "Values go from 0 to 127." && midiFieldsProblem (kWhatControl, "7", "127", HM::None).isEmpty());
        APP_CHECK (midiFieldsProblem (kWhatNote, "60", "0", HM::None).isNotEmpty() && midiFieldsProblem (kWhatProgram, "128", "", HM::None).isNotEmpty());
        APP_CHECK (midiNumberCaption (kWhatPreset, HM::Four) == "Preset (01A) or program" && midiNumberCaption (kWhatPreset, HM::Unknown) == "Program (0 = 01A)");
        APP_CHECK (midiChangeHint (kWhatSnapshot, snap, HM::Four).startsWith ("Sends control 69 = 2: snapshot 3"));

        // Send now: through the engine's path (the one that keeps to a test run's own devices), in words
        SetTrack t;
        t.name = "Helix"; t.kind = SetTrack::Kind::Midi;
        juce::String sentTo;
        std::vector<juce::MidiMessage> sent;
        auto send = [&] (const juce::String& d, const std::vector<juce::MidiMessage>& m) { sentTo = d; sent = m; return d == "HX Stomp"; };
        APP_CHECK (sendMidiChangeNow (t, pc, HM::Three, send).startsWith ("The track has no device yet") && sent.empty());
        t.midiDevice = "HX Stomp"; t.midiChannel = 2;
        APP_CHECK (sendMidiChangeNow (t, pc, HM::Three, send) == "Sent Preset 02C  (program 5) to HX Stomp." && sent.size() == 1 && sent[0].getChannel() == 2);
        t.midiDevice = "Gone";
        APP_CHECK (sendMidiChangeNow (t, pc, HM::Three, send) == "\"Gone\" isn't connected.");

        // readable marks: the long words when they fit before the next mark, else the short ones, a second row, then
        // only the tick; what's under the mouse
        auto boxes = layoutMidiMarks ({ 0.0f, 200.0f }, { 80.0f, 80.0f }, { 30.0f, 30.0f }, 2);
        APP_CHECK (! boxes[0].shortForm && boxes[0].labelled && boxes[0].row == 0 && boxes[1].row == 0 && nearly (boxes[0].right, 80.0));
        boxes = layoutMidiMarks ({ 0.0f, 50.0f, 60.0f, 61.0f }, { 80.0f, 80.0f, 80.0f, 80.0f }, { 30.0f, 30.0f, 30.0f, 30.0f }, 2);
        APP_CHECK (boxes[0].shortForm && boxes[0].row == 0 && boxes[1].shortForm && boxes[1].row == 0 && boxes[2].row == 1 && ! boxes[3].labelled);
        APP_CHECK (midiMarkAt (boxes, 10.0f, 0) == 0 && midiMarkAt (boxes, 70.0f, 1) == 2 && midiMarkAt (boxes, 61.0f, 0) == 3 && midiMarkAt (boxes, 150.0f, -1) == -1);
        APP_CHECK (midiMarkAt (boxes, 75.0f, 0) == 1 && midiMarkAt (boxes, 75.0f, 1) == 2);

        // edits through the set's document: each an undo step, the Changes count follows
        auto set = emptySet();
        addSong (set, "Blutmond", { { juce::File ("/media/Blutmond.wav"), 200.0 } });
        addSong (set, "Banshee", { { juce::File ("/media/Banshee.wav"), 100.0 } });
        const int helix = addMidiTrack (set, "Midi In Helix Jan");
        SetDocument doc;
        doc.replace (set);
        const auto songs = songsOf (doc.get());
        APP_CHECK (songs.size() == 2);
        const double t1 = songs[0].start + 10.0, after = songs.back().end + 10.0;
        auto edit = [&] (const juce::String& name, const std::function<juce::String (ShowSet&)>& fn)
        {
            auto next = doc.get();
            const auto problem = fn (next);
            if (problem.isEmpty()) doc.edit (name, [&] (ShowSet& s) { s = next; });
            return problem;
        };
        auto changesNow = [&] { return allMidiChanges (doc.get().tracks[(size_t) helix]); };
        APP_CHECK (edit ("Add MIDI change", [&] (ShowSet& s) { return addMidiChangeAt (s, helix, { K::Program, t1, 5, 0 }); }).isEmpty());
        APP_CHECK (edit ("Add MIDI change", [&] (ShowSet& s) { return addMidiChangeAt (s, helix, { K::Control, t1, 69, 2 }); }).isEmpty());
        APP_CHECK (edit ("Add MIDI change", [&] (ShowSet& s) { return addMidiChangeAt (s, helix, { K::Program, t1, 5, 0 }); }) == "That change is there already.");
        APP_CHECK (edit ("Add MIDI change", [&] (ShowSet& s) { return addMidiChangeAt (s, helix, { K::Program, after, 5, 0 }); }).startsWith ("Changes go inside a song"));
        APP_CHECK (edit ("Add MIDI change", [&] (ShowSet& s) { return addMidiChangeAt (s, helix + 1, { K::Program, t1, 5, 0 }); }).isNotEmpty());   // not a MIDI track
        APP_CHECK (midiChanges (doc.get().tracks[(size_t) helix], songs[0]).size() == 2 && doc.isDirty() && doc.undoName() == "Add MIDI change");
        auto all = changesNow();
        std::vector<MidiChange> moved;
        APP_CHECK (edit ("Move MIDI changes", [&] (ShowSet& s) { return moveMidiChanges (s, helix, all, 2.0, &moved); }).isEmpty());
        all = changesNow();
        APP_CHECK (all.size() == 2 && nearly (all[0].time, t1 + 2.0) && nearly (all[1].time, t1 + 2.0) && moved.size() == 2 && nearly (moved[0].time, t1 + 2.0));
        APP_CHECK (edit ("Move MIDI changes", [&] (ShowSet& s) { return moveMidiChanges (s, helix, all, 1000.0); }).isEmpty());
        all = changesNow();
        APP_CHECK (all.size() == 2 && all[0].time < songs[0].end && all[0].time > songs[0].end - 0.01);   // it stays in its song
        APP_CHECK (midiChanges (doc.get().tracks[(size_t) helix], songs[0]).size() == 2);
        const auto program = all[0].kind == K::Program ? all[0] : all[1];
        APP_CHECK (edit ("Change MIDI change", [&] (ShowSet& s) { return replaceMidiChange (s, helix, program, { K::Program, t1, 8, 0 }); }).isEmpty());
        all = changesNow();
        APP_CHECK (all.size() == 2 && all[0].kind == K::Program && all[0].number == 8 && nearly (all[0].time, t1) && midiChangeLabel (all[0], HM::Four, true) == "03A");
        APP_CHECK (edit ("Change MIDI change", [&] (ShowSet& s) { return replaceMidiChange (s, helix, program, { K::Program, t1, 9, 0 }); }) == "That change isn't there any more.");
        APP_CHECK (edit ("Delete MIDI changes", [&] (ShowSet& s) { return removeMidiChanges (s, helix, all); }).isEmpty() && changesNow().empty());
        APP_CHECK (midiChanges (doc.get().tracks[(size_t) helix], songs[0]).empty());
        APP_CHECK (doc.undo() && changesNow().size() == 2 && changesNow()[0].number == 8);
        APP_CHECK (doc.undo() && changesNow().size() == 2 && changesNow()[0].time > songs[0].end - 0.01);
        APP_CHECK (doc.undo() && nearly (changesNow()[0].time, t1 + 2.0));
        APP_CHECK (doc.undo() && nearly (changesNow()[0].time, t1));
        APP_CHECK (doc.undo() && changesNow().size() == 1 && doc.undo() && changesNow().empty());
        APP_CHECK (doc.redo() && doc.redo() && changesNow().size() == 2);

        // count-ins: a bar of the signature there, inside a song, found by their time
        const auto& tempo = doc.get().tempo;
        CountIn ci { songs[0].start + 20.0, beatsInBarAt (tempo, songs[0].start + 20.0), false };
        APP_CHECK (ci.beats == 4 && countInLabel (ci) == "4 beeps" && countInLabel ({ 0.0, 3, true }) == "1 2 3" && countInLabel ({ 0.0, 1, false }) == "1 beep");
        APP_CHECK (edit ("Add count-in", [&] (ShowSet& s) { return addCountIn (s, ci); }).isEmpty() && doc.get().countIns.size() == 1);
        APP_CHECK (edit ("Add count-in", [&] (ShowSet& s) { return addCountIn (s, ci); }) == "There's a count-in starting there already.");
        APP_CHECK (edit ("Add count-in", [&] (ShowSet& s) { return addCountIn (s, { after, 4, false }); }).startsWith ("Count-ins go inside a song"));
        APP_CHECK (edit ("Change count-in", [&] (ShowSet& s) { return replaceCountIn (s, ci, { ci.time, 12, true }); }).isEmpty());
        APP_CHECK (doc.get().countIns[0].beats == 8 && doc.get().countIns[0].voice);   // the voice counts to eight
        auto ciNow = doc.get().countIns[0];
        std::vector<CountIn> ciMoved;
        APP_CHECK (edit ("Move count-in", [&] (ShowSet& s) { return moveCountIns (s, { ciNow }, 1.5, &ciMoved); }).isEmpty());
        APP_CHECK (nearly (doc.get().countIns[0].time, ci.time + 1.5) && ciMoved.size() == 1 && nearly (ciMoved[0].time, ci.time + 1.5));
        APP_CHECK (edit ("Move count-in", [&] (ShowSet& s) { return moveCountIns (s, { ciNow }, 1.0); }) == "That count-in isn't there any more.");
        APP_CHECK (edit ("Delete count-in", [&] (ShowSet& s) { return removeCountIns (s, doc.get().countIns); }).isEmpty() && doc.get().countIns.empty());
        APP_CHECK (doc.undo() && doc.get().countIns.size() == 1 && doc.undo() && nearly (doc.get().countIns[0].time, ci.time));
        APP_CHECK (spokenCountIns (doc.get()) && ! spokenCountIns (set));
        bool numbers = false;
        auto cues = doc.get();
        cues.cues.countIn = false;
        for (const auto& w : cueWords (cues)) numbers = numbers || w.stem == "three";
        APP_CHECK (numbers);   // the voice files for a spoken count-in are made even with the songs' spoken count off
        // the songs counted in with beeps instead of the voice: on the same beats, no files for the numbers needed
        {
            auto spoken = set, beeps = set;
            spoken.countIns.clear(); spoken.cues = {}; spoken.cues.songNames = false;
            beeps = spoken;
            beeps.cues.countBeeps = true;
            std::vector<juce::String> missing, none;
            planCues (spoken, {}, &missing);
            const auto planned = planCues (beeps, {}, &none);
            APP_CHECK (std::find (missing.begin(), missing.end(), juce::String ("one")) != missing.end() && none.empty());
            APP_CHECK (planned.size() >= 4 && std::all_of (planned.begin(), planned.end(), [] (const PlannedCue& c) { return c.beep; }));
            bool counted = false;
            for (const auto& w : cueWords (beeps)) counted = counted || w.stem == "one";
            APP_CHECK (! counted);
            ShowSet back;
            juce::String why;
            APP_CHECK (setFromText (setToText (beeps), {}, back, why) && back.cues.countBeeps && setFromText (setToText (spoken), {}, back, why) && ! back.cues.countBeeps);
        }

        // the Say lane: a word at a moment of a song, its voice file made with the others
        APP_CHECK (edit ("Add word", [&] (ShowSet& s) { return addSpokenWord (s, { t1, " Break " }); }).isEmpty());
        APP_CHECK (doc.get().spokenWords.size() == 1 && doc.get().spokenWords[0].text == "Break" && showNeedsVoices (doc.get()));
        APP_CHECK (edit ("Add word", [&] (ShowSet& s) { return addSpokenWord (s, { t1, "Stop" }); }) == "There's a word there already.");
        APP_CHECK (edit ("Add word", [&] (ShowSet& s) { return addSpokenWord (s, { t1 + 1.0, "  " }); }) == "Type the word to say.");
        APP_CHECK (edit ("Add word", [&] (ShowSet& s) { return addSpokenWord (s, { after, "Stop" }); }).startsWith ("Words go inside a song"));
        APP_CHECK (edit ("Change word", [&] (ShowSet& s) { return replaceSpokenWord (s, { t1, "Break" }, { t1, "Stop" }); }).isEmpty());
        bool said = false;
        for (const auto& w : cueWords (cues)) said = said || w.stem == "break";
        APP_CHECK (! said);
        for (const auto& w : cueWords (doc.get())) said = said || w.stem == "stop";
        APP_CHECK (said);
        std::vector<SpokenWord> wordsMoved;
        APP_CHECK (edit ("Move word", [&] (ShowSet& s) { return moveSpokenWords (s, doc.get().spokenWords, -1.0e6, &wordsMoved); }).isEmpty());
        APP_CHECK (nearly (doc.get().spokenWords[0].time, songs[0].start) && wordsMoved.size() == 1);   // it stays in its song
        APP_CHECK (edit ("Delete word", [&] (ShowSet& s) { return removeSpokenWords (s, doc.get().spokenWords); }).isEmpty() && doc.get().spokenWords.empty());
        APP_CHECK (doc.undo() && doc.get().spokenWords.size() == 1 && doc.undo() && nearly (doc.get().spokenWords[0].time, t1));

        // a song moved to another place takes its count-ins along
        auto movedSet = doc.get();
        const double offset = movedSet.countIns[0].time - songs[0].start;
        APP_CHECK (moveSong (movedSet, 0, 1).moved);
        for (const auto& sg : songsOf (movedSet))
            if (sg.name == "Blutmond") APP_CHECK (nearly (movedSet.countIns[0].time - sg.start, offset, 1.0e-6));
    }
    {   // the gig check
        auto all = [] (const juce::File&) { return true; };
        ShowSet set = emptySet();
        addSong (set, "Blutmond", { { juce::File ("/media/Blutmond.wav"), 200.0 }, { juce::File ("/media/Blutmond click.wav"), 200.0 } });
        SetTrack helix;
        helix.name = "Helix L";
        helix.kind = SetTrack::Kind::Midi;
        helix.midiDevice = "HX Stomp";
        helix.midiItems.push_back ({ 0.0, 10.0, "x", {}, { { 1.0, 3, 0, 0xC0 } } });
        set.tracks.push_back (helix);
        const auto layouts = exampleLayouts();

        GigInput in;
        in.deviceOpen = true;
        in.deviceName = "X32";
        in.numOutputs = 32;
        in.sampleRate = 48000.0;
        in.bufferSize = 256;
        in.cpu = 0.04;
        in.midiOutputs = { "HX Stomp", "DoReMiDi MTD" };
        in.lightsMode = 2;
        in.lightsDevice = "DoReMiDi MTD";
        in.lightsHealthy = true;
        in.fileRates = { 48000.0 };
        in.exists = all;
        auto items = gigCheck (set, layouts[0], {}, in);
        APP_CHECK (gigAllGood (items) && gigProblems (items) == 0 && gigFingerprint (items).isEmpty());
        {   // the light show's health: worth knowing, each line with its fix, never a problem; the set's line first,
            // then each song's lines under its name
            auto health = in;
            health.health.set.push_back ({ HealthLine::Kind::FewLooks, "6 of 8 songs play only the same 3 looks", "Give each song its own colours" });
            health.health.songs.push_back ({ "Blutmond", { { HealthLine::Kind::NoContrast, "Full on all the way", "Try dimmer verses" },
                                                           { HealthLine::Kind::Strobe, "A lot of strobe: 24 s in 3 places.", "Keep it for one big moment" } } });
            health.health.songs.push_back ({ "MAGA Quark", { { HealthLine::Kind::Faces, "The front lights are red", "Warm white or amber" } } });
            const auto again = gigCheck (set, layouts[0], {}, health);
            APP_CHECK (gigProblems (again) == 0 && ! gigAllGood (again) && gigFingerprint (again).isEmpty());
            std::vector<GigItem> lines;
            for (const auto& g : gigSorted (again)) if (g.level == GigItem::Level::Advice) lines.push_back (g);
            APP_CHECK (lines.size() == 4);
            if (lines.size() == 4)
            {
                APP_CHECK (lines[0].group.isEmpty() && lines[0].text.contains ("same 3 looks") && lines[0].fix.contains ("own colours"));
                APP_CHECK (lines[1].group == "Blutmond" && lines[1].text == "Full on all the way" && lines[1].fix == "Try dimmer verses");
                APP_CHECK (lines[2].group == "Blutmond" && lines[2].text.contains ("24 s in 3 places") && lines[2].fix.contains ("one big moment"));
                APP_CHECK (lines[3].group == "MAGA Quark" && lines[3].fix.contains ("amber") && lines[3].pick == GigItem::Pick::None);
            }
        }
        {   // moving heads the set-up never went through: worth a line (with the lights on), never a problem
            auto heads = in;
            heads.headsNotSetUp = { "Head L", "Head R" };
            const auto again = gigCheck (set, layouts[0], {}, heads);
            APP_CHECK (gigProblems (again) == 0 && ! gigAllGood (again));
            bool said = false;
            for (const auto& g : again)
                said |= g.text.contains ("Head L, Head R aren't set up") && g.fix.contains ("Calibrate > Heads");
            APP_CHECK (said);
            heads.lightsMode = 0;   // no lights today: not worth a line
            for (const auto& g : gigCheck (set, layouts[0], {}, heads)) APP_CHECK (! g.text.contains ("set up"));
        }
        {   // the original song goes nowhere in the rehearsal room: that's what it's for, not worth a line
            auto withOriginal = set;
            SetTrack orig;
            orig.name = "Track";
            orig.role = Role::Original;
            AudioClip c;
            c.file = "Media/song.wav";
            c.length = 100.0;
            orig.clips.push_back (c);
            withOriginal.tracks.push_back (orig);
            const auto again = gigCheck (withOriginal, layouts[0], {}, in);
            APP_CHECK (gigAllGood (again) && gigFingerprint (again).isEmpty());
        }

        // the concert interface with the X32 layout: the click's output isn't there
        in.numOutputs = 2;
        items = gigCheck (set, layouts[0], {}, in);
        APP_CHECK (! gigAllGood (items) && gigProblems (items) >= 2);
        APP_CHECK (gigFingerprint (items).contains ("The click goes to Output 3"));
        items = gigCheck (set, layouts[1], {}, in);   // the concert layout fits
        APP_CHECK (gigAllGood (items));

        // the interface was unplugged and the computer's own output stands in: a problem, said by name
        in.wantedDevice = "X32";
        in.deviceName = "MacBook Speakers";
        items = gigCheck (set, layouts[1], {}, in);
        APP_CHECK (gigProblems (items) == 1 && gigFingerprint (items).contains ("\"X32\" isn't connected") && gigFingerprint (items).contains ("MacBook Speakers"));
        in.deviceName = "X32";
        items = gigCheck (set, layouts[1], {}, in);
        APP_CHECK (gigAllGood (items));
        in.wantedDevice.clear();

        // a file gone, the Helix unplugged, the lights' box gone
        in.exists = [] (const juce::File& f) { return ! f.getFileName().contains ("click"); };
        in.midiOutputs = {};
        items = gigCheck (set, layouts[1], {}, in);
        const auto text = gigFingerprint (items);
        APP_CHECK (gigProblems (items) == 3);
        APP_CHECK (text.contains ("1 audio file is missing: Blutmond click.wav"));
        APP_CHECK (text.contains ("\"HX Stomp\" isn't connected"));
        APP_CHECK (text.contains ("lights' box \"DoReMiDi MTD\" isn't connected"));
        {
            // the song with the missing file is left out tonight: its file is no problem today, and the check says who's out
            auto tonight = set;
            const auto songs = songsOf (tonight);
            for (const auto& m : missingFiles (tonight, in.exists))
                if (m.track >= 0)
                    if (const int song = songOwning (songs, tonight.tracks[(size_t) m.track].clips[(size_t) m.clip].position); song >= 0)
                        tonight.optionsFor (tonight.markers[(size_t) songs[(size_t) song].marker].number).notTonight = true;
            const auto left = gigCheck (tonight, layouts[1], {}, in);
            bool said = false;
            for (const auto& i : left) said = said || (i.level == GigItem::Level::Ok && i.text.startsWith ("Left out tonight: "));
            APP_CHECK (gigProblems (left) == 2 && ! gigFingerprint (left).contains ("audio file") && said);
        }

        // advice only: small buffer, another sample rate, lights off; no device at all is a problem
        in.exists = all;
        in.midiOutputs = { "HX Stomp" };
        in.lightsMode = 0;
        in.bufferSize = 64;
        in.fileRates = { 44100.0 };
        items = gigCheck (set, layouts[1], {}, in);
        int advice = 0;
        for (const auto& i : items) if (i.level == GigItem::Level::Advice) ++advice;
        APP_CHECK (gigProblems (items) == 0 && advice == 3);   // the lights off, the small buffer, the files' rate
        // the sample rate line names the rate most files have (the first), not a single odd file's; and it only
        // sends the user to Setup for a rate an interface has
        {
            auto rateLine = [&] (std::vector<double> rates)
            {
                auto withRates = in;
                withRates.fileRates = std::move (rates);
                for (const auto& i : gigCheck (set, layouts[1], {}, withRates))
                    if (i.text.containsIgnoreCase ("sample rate") || i.text.contains ("The interface runs at")) return i;
                return GigItem();
            };
            const int deviceRate = (int) in.sampleRate;
            const double other = deviceRate == 44100 ? 48000.0 : 44100.0;
            APP_CHECK (rateLine ({ (double) deviceRate, 24000.0 }).level == GigItem::Level::Ok);
            const auto one = rateLine ({ other });
            APP_CHECK (one.level == GigItem::Level::Advice && one.fix.contains (juce::String ((int) other)) && one.fix.contains ("Setup"));
            const auto mixed = rateLine ({ 24000.0, other });
            APP_CHECK (mixed.level == GigItem::Level::Advice && mixed.text.contains ("different sample rates") && mixed.fix.contains (juce::String ((int) other)) && ! mixed.fix.contains ("24000"));
            const auto withOurs = rateLine ({ 24000.0, other, (double) deviceRate });
            APP_CHECK (withOurs.level == GigItem::Level::Ok && withOurs.text.contains ("24000, ") && withOurs.fix.isEmpty());   // nothing to do: not worth knowing
            const auto odd = rateLine ({ 24000.0 });
            APP_CHECK (odd.level == GigItem::Level::Ok && odd.text.contains ("24000") && odd.fix.isEmpty());
        }
        in.deviceOpen = false;
        APP_CHECK (gigProblems (gigCheck (set, layouts[1], {}, in)) == 1);

        // a MIDI track without a device; a role the layout sends nowhere is advice
        in.deviceOpen = true;
        set.tracks.back().midiDevice = {};
        auto layout = layouts[1];
        layout.outputs[(size_t) Role::Click].clear();
        items = gigCheck (set, layout, {}, in);
        APP_CHECK (gigFingerprint (items).contains ("doesn't know which device to send to"));
        bool silent = false;
        for (const auto& i : items) silent = silent || (i.level == GigItem::Level::Advice && i.text.startsWith ("The click goes nowhere") && i.pick == GigItem::Pick::EditPlace);
        APP_CHECK (silent);
    }
    {   // MIDI timing: the block clock follows the callbacks without their jitter, and starts again after a gap
        BlockClock c;
        const double block = 1000.0 * 256.0 / 48000.0;
        double t = 1000.0;
        APP_CHECK (nearly (c.next (t, block), 1000.0));
        double worst = 0.0;
        for (int i = 1; i < 400; ++i)
        {
            const double jitter = (i % 3 == 0 ? 1.5 : (i % 3 == 1 ? -1.0 : 0.2));
            const double got = c.next (t + i * block + jitter, block);
            if (i > 50) worst = std::max (worst, std::abs (got - (t + i * block)));
        }
        APP_CHECK (worst < 0.6);
        APP_CHECK (nearly (c.next (9000.0, block), 9000.0));
        APP_CHECK (nearly (midiSendTime (1000.0, 480, 48000.0, 5.0), 1015.0));
    }

    // the safety limiter: a tone at 2.0 stays under the ceiling, quiet sound passes unchanged (only later)
    {
        for (const double sr : { 44100.0, 48000.0, 96000.0 })
        {
            SafetyLimiter lim;
            lim.prepare (sr);
            const int d = lim.delaySamples();
            APP_CHECK (std::abs (d / sr - 0.0015) < 0.0001);
            const int n = (int) sr;
            std::vector<float> in ((size_t) n), out;
            // quiet, then a sudden tone at 2.0, then quiet again, then single-sample spikes on top of a tone
            for (int i = 0; i < n; ++i)
            {
                const double t = i / sr;
                const double amp = t < 0.2 ? 0.5 : t < 0.5 ? 2.0 : 0.5;
                in[(size_t) i] = (float) (amp * std::sin (juce::MathConstants<double>::twoPi * 997.0 * t));
                if (t > 0.9 && i % 1000 == 0) in[(size_t) i] = 3.0f;
            }
            out = in;
            for (int at = 0; at < n; at += 480) lim.process (out.data() + at, juce::jmin (480, n - at), true);   // in blocks, as the device asks
            float over = 0.0f, quietDiff = 0.0f, loudPeak = 0.0f, back = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                over = std::max (over, std::abs (out[(size_t) i]));
                const double t = i / sr;
                if (i >= d && t < 0.19) quietDiff = std::max (quietDiff, std::abs (out[(size_t) i] - in[(size_t) (i - d)]));
                if (t > 0.3 && t < 0.45) loudPeak = std::max (loudPeak, std::abs (out[(size_t) i]));
                if (i >= d && t > 0.85 && t < 0.89) back = std::max (back, std::abs (out[(size_t) i] - in[(size_t) (i - d)]));
            }
            APP_CHECK (over <= SafetyLimiter::ceiling + 1.0e-6f);
            APP_CHECK (quietDiff == 0.0f);                              // untouched
            APP_CHECK (loudPeak > 0.85f);                               // turned down to the ceiling, not further
            APP_CHECK (back < 0.01f);                                   // 350 ms after the loud part: as it went in again
            APP_CHECK (lim.takeLowest() < 0.5f && lim.takeLowest() == 1.0f);
            // it turns the sound down, it doesn't cut its tops off: only the tone's own peaks touch the ceiling
            int flat = 0, loud = 0;
            for (int i = (int) (0.2 * sr) + d; i < (int) (0.5 * sr); ++i, ++loud)
                if (std::abs (out[(size_t) i]) >= SafetyLimiter::ceiling - 1.0e-4f) ++flat;
            APP_CHECK (flat * 20 < loud);

            // switched off: the same delay, nothing else
            SafetyLimiter off;
            off.prepare (sr);
            auto o2 = in;
            off.process (o2.data(), n, false);
            float diff = 0.0f;
            for (int i = d; i < n; ++i) diff = std::max (diff, std::abs (juce::jlimit (-SafetyLimiter::ceiling, SafetyLimiter::ceiling, in[(size_t) (i - d)]) - o2[(size_t) i]));
            APP_CHECK (diff == 0.0f && off.takeLowest() == 1.0f);
        }
    }
    // MIDI device names: found again on another USB port (Windows' "2- "), never guessed between two of a kind
    {
        APP_CHECK (midiNameCore ("2- HELIX") == "HELIX" && midiNameCore ("12- HX Stomp") == "HX Stomp");
        APP_CHECK (midiNameCore ("HELIX (2)") == "HELIX" && midiNameCore ("HELIX [3]") == "HELIX" && midiNameCore ("HELIX #2") == "HELIX");
        APP_CHECK (midiNameCore ("3- MTD (2)") == "MTD");
        APP_CHECK (midiNameCore ("X32") == "X32" && midiNameCore ("MTD 512") == "MTD 512" && midiNameCore ("MIDIOUT2 (DoReMiDi)") == "MIDIOUT2 (DoReMiDi)");
        APP_CHECK (midiNameCore ("2-in-1 box") == "2-in-1 box" && midiNameCore ("(2)") == "(2)" && midiNameCore ("") == "");
        const juce::StringArray there { "Scarlett MIDI", "2- HELIX", "HX Stomp" };
        APP_CHECK (matchMidiDevice (there, "HX Stomp") == 2);                  // the same name
        APP_CHECK (matchMidiDevice (there, "HELIX") == 1);                     // saved on the first port, now on another
        APP_CHECK (matchMidiDevice (there, "3- HELIX") == 1 && matchMidiDevice (there, "helix (2)") == 1);
        APP_CHECK (matchMidiDevice (there, "HELIX Floor") == -1 && matchMidiDevice (there, "") == -1 && matchMidiDevice ({}, "HELIX") == -1);
        const juce::StringArray two { "HELIX", "2- HELIX" };
        APP_CHECK (matchMidiDevice (two, "2- HELIX") == 1 && matchMidiDevice (two, "HELIX") == 0);   // the exact one first
        APP_CHECK (matchMidiDevice (two, "3- HELIX") == -1);                   // two could be meant: the user says which

        // two devices with exactly the same name: told apart by their order, the second is "#2"
        const auto twins = uniqueDeviceNames ({ "HX Stomp", "Scarlett MIDI", "HX Stomp", "HX Stomp" });
        APP_CHECK (twins == juce::StringArray ({ "HX Stomp", "Scarlett MIDI", "HX Stomp #2", "HX Stomp #3" }));
        APP_CHECK (uniqueDeviceNames ({ "A", "B" }) == juce::StringArray ({ "A", "B" }) && uniqueDeviceNames ({}).isEmpty());
        APP_CHECK (matchMidiDevice (twins, "HX Stomp") == 0 && matchMidiDevice (twins, "HX Stomp #2") == 2 && matchMidiDevice (twins, "HX Stomp #3") == 3);
        APP_CHECK (matchMidiDevice ({ "HX Stomp" }, "HX Stomp #2") == 0);      // only one is plugged in: that one
        APP_CHECK (hasNameTwin (twins, 0) && hasNameTwin (twins, 2) && hasNameTwin (twins, 3) && ! hasNameTwin (twins, 1) && ! hasNameTwin (twins, 9));
        APP_CHECK (! hasNameTwin ({ "HX Stomp #2", "MTD" }, 0));               // (its twin isn't plugged in)

        // an input that couldn't be opened isn't tried at every look: when the devices changed, or after a while
        OpenBackoff backoff (3);
        backoff.look (true);
        APP_CHECK (backoff.mayTry ("in"));
        backoff.couldNotOpen ("in");
        backoff.look (false);
        APP_CHECK (! backoff.mayTry ("in") && backoff.mayTry ("other"));
        backoff.look (false);
        APP_CHECK (! backoff.mayTry ("in"));
        backoff.look (false);                                                 // the third look since: once more
        APP_CHECK (backoff.mayTry ("in"));
        backoff.couldNotOpen ("in");
        backoff.look (true);                                                  // something was plugged in or out
        APP_CHECK (backoff.mayTry ("in"));

        APP_CHECK (guessPadInput ({ "HELIX", "SPD-SX", "nanoPAD2" }) == "SPD-SX");
        APP_CHECK (guessPadInput ({ "HELIX", "Scarlett MIDI" }).isEmpty());
    }
    // the gig check with devices on other ports, the pads' input, the lines' own buttons
    {
        auto set = emptySet();
        SetTrack helix;
        helix.name = "Helix Jan";
        helix.kind = SetTrack::Kind::Midi;
        helix.midiDevice = "HELIX";
        helix.midiItems.push_back ({ 0.0, 10.0, "x", {}, {} });
        set.tracks.push_back (helix);
        GigInput in;
        in.deviceOpen = true; in.deviceName = "X"; in.numOutputs = 2; in.sampleRate = 48000.0; in.bufferSize = 256;
        in.midiOutputs = { "2- HELIX", "MTD (2)" };
        in.lightsMode = 1; in.lightsAppDevice = "MTD";
        in.exists = [] (const juce::File&) { return true; };
        const auto layout = exampleLayouts()[2];
        auto find = [] (const std::vector<GigItem>& items, const juce::String& part) -> const GigItem*
        {
            for (const auto& i : items) if (i.text.contains (part)) return &i;
            return nullptr;
        };
        auto items = gigCheck (set, layout, {}, in);
        APP_CHECK (gigProblems (items) == 0);
        APP_CHECK (find (items, "2- HELIX is connected") != nullptr && find (items, "Lights: MTD (2) is connected") != nullptr);

        // two units with the same name: the gig check says they're told apart by their order only
        in.midiOutputs = uniqueDeviceNames ({ "HELIX", "HELIX", "MTD (2)" });
        items = gigCheck (set, layout, {}, in);
        APP_CHECK (gigProblems (items) == 0 && find (items, "MIDI track \"Helix Jan\": HELIX is connected") != nullptr);
        const auto* twin = find (items, "Several MIDI devices are called \"HELIX\"");
        APP_CHECK (twin != nullptr && twin->level == GigItem::Level::Advice && twin->text.contains ("the set uses \"HELIX\""));
        set.tracks.back().midiDevice = "HELIX #2";
        items = gigCheck (set, layout, {}, in);
        APP_CHECK (find (items, "HELIX #2 is connected") != nullptr && find (items, "the set uses \"HELIX #2\"") != nullptr);
        set.tracks.back().midiDevice = "HELIX";

        in.midiOutputs = { "MTD (2)" };
        items = gigCheck (set, layout, {}, in);
        const auto* gone = find (items, "\"HELIX\" isn't connected");
        APP_CHECK (gone != nullptr && gone->level == GigItem::Level::Problem && gone->pick == GigItem::Pick::TrackDevice && gone->track == 1);
        set.tracks[1].midiDevice.clear();
        items = gigCheck (set, layout, {}, in);
        const auto* none = find (items, "doesn't know which device to send to");
        APP_CHECK (none != nullptr && none->pick == GigItem::Pick::TrackDevice && none->track == 1);
        in.lightsAppDevice.clear();
        items = gigCheck (set, layout, {}, in);
        const auto* lights = find (items, "No MIDI device is chosen for the lights");
        APP_CHECK (lights != nullptr && lights->pick == GigItem::Pick::LightsDevice);

        // pads with notes: no input chosen is worth knowing, a chosen one that's unplugged is a problem
        APP_CHECK (find (items, "Sample pads") == nullptr);
        set.samplePads.push_back ({ "Bell", "bell.wav", 1.0f, false, 0, 60 });
        items = gigCheck (set, layout, {}, in);
        const auto* pads = find (items, "no MIDI input is chosen");
        APP_CHECK (pads != nullptr && pads->level == GigItem::Level::Advice && pads->pick == GigItem::Pick::PadInput);
        in.padInputs = { "SPD-SX" };
        items = gigCheck (set, layout, {}, in);
        pads = find (items, "\"SPD-SX\" isn't connected");
        APP_CHECK (pads != nullptr && pads->level == GigItem::Level::Problem && pads->pick == GigItem::Pick::PadInput);
        in.midiInputs = { "2- SPD-SX" };
        items = gigCheck (set, layout, {}, in);
        APP_CHECK (find (items, "MIDI notes from 2- SPD-SX") != nullptr && find (items, "SPD-SX\" isn't") == nullptr);

        // still reading the songs' starts: worth knowing, not a problem
        const int before = gigProblems (items);
        in.loading = true;
        items = gigCheck (set, layout, {}, in);
        const auto* reading = find (items, "Still loading the songs");
        APP_CHECK (reading != nullptr && reading->level == GigItem::Level::Advice && gigProblems (items) == before && ! gigAllGood (items));
    }
    // Bars counted anew at a point (what a moved song starts with)
    {
        TempoMap plain ({ { 0.0, 120.0, 4, 4, false }, { 5.0, 60.0, 3, 4, false } });
        TempoMap anew ({ { 0.0, 120.0, 4, 4, false }, { 5.0, 60.0, 3, 4, false, 0.0 } });
        auto bars = [] (const TempoMap& t, double from, double to)
        {
            std::vector<double> out;
            for (const auto& l : t.grid (from, to)) if (l.beat == 0) out.push_back (l.time);
            return out;
        };
        // without: the new signature waits for the old one's next bar line (two beats on, at 60 bpm: 7 s); with: its
        // bars start at the point
        const auto a = bars (plain, 0.0, 13.0), b = bars (anew, 0.0, 13.0);
        APP_CHECK (a.size() == 6 && nearly (a[2], 4.0) && nearly (a[3], 7.0) && nearly (a[4], 10.0));
        APP_CHECK (b.size() == 6 && nearly (b[2], 4.0) && nearly (b[3], 5.0) && nearly (b[4], 8.0) && nearly (b[5], 11.0));
        // a bar line one beat after the point: the bar that's running there is counted from before it
        TempoMap later ({ { 0.0, 120.0, 4, 4, false }, { 5.0, 60.0, 3, 4, false, 1.0 } });
        const auto c = bars (later, 4.5, 13.0);
        APP_CHECK (c.size() == 3 && nearly (c[0], 6.0) && nearly (c[1], 9.0) && nearly (c[2], 12.0));
        int beatsBefore = 0;
        for (const auto& l : later.grid (5.0, 5.99)) { if (l.beat != 0) ++beatsBefore; APP_CHECK (l.beat != 0); }
        APP_CHECK (beatsBefore == 1);   // 5.0: the beat before that bar line
        // the same signature again still starts a new bar
        TempoMap same ({ { 0.0, 120.0, 4, 4, false }, { 3.0, 120.0, 4, 4, false, 0.0 } });
        const auto d = bars (same, 0.0, 8.0);
        APP_CHECK (d.size() == 5 && nearly (d[1], 2.0) && nearly (d[2], 3.0) && nearly (d[3], 5.0));
        // bar numbers go on counting
        int lastBar = 0;
        bool rising = true;
        for (const auto& l : anew.grid (0.0, 13.0)) { rising = rising && l.bar >= lastBar; lastBar = l.bar; }
        APP_CHECK (rising && lastBar == 6);
    }

    // Moving a song to another place in the set
    {
        // three songs: A 120 bpm 4/4 from 0 to 20, a pause, B from 22 to 46 in 90 bpm 3/4 with a change to 180 bpm
        // 4/4 at 34 (inside it), a pause, C from 49 to 70: its region starts a second (three beats) before its own
        // tempo (100 bpm) and bar line at 50
        auto make = []
        {
            auto set = emptySet();
            set.tempo.set ({ { 0.0, 120.0, 4, 4, false }, { 22.0, 90.0, 3, 4, false }, { 34.0, 180.0, 4, 4, false }, { 50.0, 100.0, 4, 4, false } });
            const char* names[] = { "A", "B", "C" };
            const double starts[] = { 0.0, 22.0, 49.0 }, ends[] = { 20.0, 46.0, 70.0 };
            SetTrack audio;
            audio.name = "Song";
            SetTrack helix;
            helix.name = "Helix";
            helix.kind = SetTrack::Kind::Midi;
            for (int i = 0; i < 3; ++i)
            {
                TimelineMarker r;
                r.region = true; r.number = i + 1; r.time = starts[i]; r.end = ends[i]; r.name = names[i];
                set.markers.push_back (r);
                TimelineItem item;
                item.start = starts[i]; item.end = ends[i];
                item.name = juce::String ("Hedron parts - ") + names[i];
                item.notes.push_back ({ starts[i] + 4.0, starts[i] + 4.5, 0 });
                item.ccs.push_back ({ starts[i] + 4.0, 23, i, 0xB0 });        // song select: this song's place in the setlist
                item.ccs.push_back ({ starts[i] + 4.0, 7, 100, 0xB0 });       // another controller with a small value: left alone
                set.tracks[0].midiItems.push_back (item);
                AudioClip c;
                c.file = juce::String (names[i]) + ".wav";
                c.position = starts[i] + 4.0;
                c.length = ends[i] - c.position;
                audio.clips.push_back (c);
            }
            TimelineItem changes;
            changes.start = 22.0; changes.end = 46.0;
            changes.ccs.push_back ({ 34.0, 5, 0, 0xC0 });
            helix.midiItems.push_back (changes);
            set.tracks.push_back (audio);
            set.tracks.push_back (helix);
            TimelineMarker part;
            part.time = part.end = 30.0; part.number = 1; part.name = "Chorus";
            set.markers.push_back (part);
            return set;
        };
        const auto original = make();
        // a song's own musical time: tempo and signature along it, and its bar and beat lines counted from its start
        auto sameSong = [] (const ShowSet& a, int ia, const ShowSet& b, int ib)
        {
            const bool say = juce::SystemStats::getEnvironmentVariable ("HEDRON_TEST_VERBOSE", {}).isNotEmpty();
            const auto sa = songsOf (a)[(size_t) ia], sb = songsOf (b)[(size_t) ib];
            if (sa.name != sb.name || ! nearly (sa.end - sa.start, sb.end - sb.start)) { if (say) std::printf ("   %s: name or length\n", sa.name.toRawUTF8()); return false; }
            for (double t = 1.0e-4; t < sa.end - sa.start; t += 0.25)   // (a tempo marker a hair after the region's start is the song's)
            {
                if (! nearly (a.tempo.bpmAt (sa.start + t), b.tempo.bpmAt (sb.start + t), 1.0e-3))
                {
                    if (say) std::printf ("   %s: tempo at %.2f: %.3f, now %.3f\n", sa.name.toRawUTF8(), t, a.tempo.bpmAt (sa.start + t), b.tempo.bpmAt (sb.start + t));
                    return false;
                }
            }
            const auto ga = a.tempo.grid (sa.start, sa.end - 1.0e-4), gb = b.tempo.grid (sb.start, sb.end - 1.0e-4);
            if (ga.size() != gb.size() || ga.empty()) { if (say) std::printf ("   %s: %d lines, now %d\n", sa.name.toRawUTF8(), (int) ga.size(), (int) gb.size()); if (! say) return false; }
            for (size_t i = 0; i < std::min (ga.size(), gb.size()); ++i)
                if (! nearly (ga[i].time - sa.start, gb[i].time - sb.start, 1.0e-5) || ga[i].beat != gb[i].beat || ! nearly (ga[i].beatQN, gb[i].beatQN))
                {
                    if (say) std::printf ("   %s: line %d at %.4f beat %d (%.3f qn), now at %.4f beat %d (%.3f qn)\n", sa.name.toRawUTF8(), (int) i, ga[i].time - sa.start, ga[i].beat, ga[i].beatQN,
                                          gb[i].time - sb.start, gb[i].beat, gb[i].beatQN);
                    return false;
                }
            return ga.size() == gb.size() && ! ga.empty();
        };
        auto names = [] (const ShowSet& s) { juce::String n; for (const auto& sg : songsOf (s)) n << sg.name; return n; };

        APP_CHECK (! moveSong (*std::make_unique<ShowSet> (original), 1, 1).moved);
        APP_CHECK (! moveSong (*std::make_unique<ShowSet> (original), 0, 3).moved && ! moveSong (*std::make_unique<ShowSet> (original), -1, 0).moved);

        // B (with the tempo change inside it) to the front
        {
            auto set = original;
            const auto move = moveSong (set, 1, 0);
            const auto songs = songsOf (set);
            APP_CHECK (move.moved && names (set) == "BAC");
            APP_CHECK (move.order == std::vector<int> ({ 1, 0, 2 }));
            APP_CHECK (nearly (songs[0].start, 0.0) && nearly (songs[0].end, 24.0));        // the set still starts where it did
            APP_CHECK (nearly (songs[1].start, 27.0) && nearly (songs[1].end, 47.0));       // B's pause (3 s) went with it, A's (2 s) too
            APP_CHECK (nearly (songs[2].start, 49.0) && nearly (songs[2].end, 70.0));       // the last one didn't move
            APP_CHECK (nearly (move.shift[0], 27.0) && nearly (move.shift[1], -22.0) && nearly (move.shift[2], 0.0));
            APP_CHECK (nearly (set.length(), original.length()));
            APP_CHECK (sameSong (original, 1, set, 0) && sameSong (original, 0, set, 1) && sameSong (original, 2, set, 2));
            APP_CHECK (nearly (set.tempo.bpmAt (1.0), 90.0) && nearly (set.tempo.bpmAt (13.0), 180.0) && nearly (set.tempo.bpmAt (28.0), 120.0) && nearly (set.tempo.bpmAt (51.0), 100.0));
            // the regions' numbers stay with the places, the names went with the songs
            for (size_t i = 0; i < songs.size(); ++i) APP_CHECK (set.markers[(size_t) songs[i].marker].number == (int) i + 1);
            // everything in the songs went along: clips, Hedron items with their notes and events, the MIDI track, markers
            const auto& hedron = set.tracks[0].midiItems;
            APP_CHECK (hedron.size() == 3 && hedron[0].name.endsWith ("B") && nearly (hedron[0].start, 0.0) && nearly (hedron[0].end, 24.0));
            APP_CHECK (nearly (hedron[0].notes[0].start, 4.0) && nearly (hedron[0].notes[0].end, 4.5) && nearly (hedron[0].ccs[0].time, 4.0));
            APP_CHECK (hedron[1].name.endsWith ("A") && nearly (hedron[1].start, 27.0) && nearly (hedron[1].notes[0].start, 31.0));
            APP_CHECK (hedron[2].name.endsWith ("C") && nearly (hedron[2].start, 49.0));
            const auto& clips = set.tracks[1].clips;
            APP_CHECK (clips.size() == 3 && clips[0].file == "B.wav" && nearly (clips[0].position, 4.0) && nearly (clips[0].length, 20.0));
            APP_CHECK (clips[1].file == "A.wav" && nearly (clips[1].position, 31.0) && clips[2].file == "C.wav" && nearly (clips[2].position, 53.0));
            APP_CHECK (nearly (set.tracks[2].midiItems[0].start, 0.0) && nearly (set.tracks[2].midiItems[0].ccs[0].time, 12.0));
            bool chorus = false;
            for (const auto& m : set.markers) if (! m.region) chorus = m.name == "Chorus" && nearly (m.time, 8.0);
            APP_CHECK (chorus);

            // the setlist follows, and with it the song numbers on Hedron's track and where the parts start
            std::vector<Song> show (3);
            for (int i = 0; i < 3; ++i)
            {
                show[(size_t) i].name = juce::String::charToString ((juce::juce_wchar) ('A' + i));
                show[(size_t) i].region = i + 1;
                show[(size_t) i].regionName = show[(size_t) i].name;
                show[(size_t) i].parts.push_back ({ "Verse", i, i == 0 ? 4.0 : i == 1 ? 26.0 : -1.0 });
            }
            const auto before = show;
            const auto map = moveShowSongs (show, { 1, 2, 3 }, move);
            APP_CHECK (map == std::vector<int> ({ 1, 0, 2 }));
            APP_CHECK (show[0].name == "B" && show[0].region == 1 && nearly (show[0].parts[0].seconds, 4.0) && show[0].parts[0].preset == 1);
            APP_CHECK (show[1].name == "A" && show[1].region == 2 && nearly (show[1].parts[0].seconds, 31.0));
            APP_CHECK (show[2].name == "C" && show[2].region == 3 && show[2].parts[0].seconds < 0.0);
            auto follows = show;
            APP_CHECK (! followRegions (follows, set.markers));   // the setlist and the regions agree: nothing to follow
            {   // a part change names its song twice, as a program change too: both follow (not where programs pick looks)
                auto both = set, looks = set;
                for (auto* s : { &both, &looks })
                    for (size_t i = 0; i < 3; ++i) s->tracks[0].midiItems[i].ccs.push_back ({ 5.0, s->tracks[0].midiItems[i].ccs[0].value, 0, 0xC0 });
                const std::vector<int> was { both.tracks[0].midiItems[0].ccs.back().number, both.tracks[0].midiItems[1].ccs.back().number };
                remapSongSelects (both, 23, map);
                remapSongSelects (looks, 23, map, false);
                for (size_t i = 0; i < 3; ++i) APP_CHECK (both.tracks[0].midiItems[i].ccs.back().number == both.tracks[0].midiItems[i].ccs[0].value);
                APP_CHECK (looks.tracks[0].midiItems[0].ccs.back().number == was[0] && looks.tracks[0].midiItems[1].ccs.back().number == was[1] && was[0] != was[1]);
                // a set an older build left wrong: repaired when it's opened (an item that names two songs is left alone)
                APP_CHECK (repairSongSelects (looks, 23) && ! repairSongSelects (looks, 23) && ! repairSongSelects (both, 23));
                APP_CHECK (looks.tracks[0].midiItems[0].ccs.back().number == looks.tracks[0].midiItems[0].ccs[0].value);
                auto two = both;
                two.tracks[0].midiItems[0].ccs.push_back ({ 6.0, 23, 2, 0xB0 });
                two.tracks[0].midiItems[0].ccs[0].value = 1;
                two.tracks[0].midiItems[0].ccs.push_back ({ 6.5, 0, 0, 0xC0 });
                APP_CHECK (! repairSongSelects (two, 23));
            }
            remapSongSelects (set, 23, map);
            APP_CHECK (hedron[0].ccs[0].value == 0 && hedron[1].ccs[0].value == 1 && hedron[2].ccs[0].value == 2);
            APP_CHECK (hedron[0].ccs[1].value == 100 && set.tracks[2].midiItems[0].ccs[0].number == 5);
            // and back
            APP_CHECK (moveShowSongs (show, { 1, 2, 3 }, move.inverse()) == std::vector<int> ({ 1, 0, 2 }));
            for (size_t i = 0; i < 3; ++i)
                APP_CHECK (show[i].name == before[i].name && show[i].region == before[i].region && nearly (show[i].parts[0].seconds, before[i].parts[0].seconds));
            // a setlist that doesn't have every region's song (one was taken out on the Show tab): the ones that are
            // there still follow, so an Undo of the move puts them back too
            auto partly = before;
            partly.pop_back();
            APP_CHECK (moveShowSongs (partly, { 1, 2, 3 }, move) == std::vector<int> ({ 1, 0 }));
            APP_CHECK (partly.size() == 2 && partly[0].name == "B" && partly[0].region == 1 && partly[1].name == "A" && partly[1].region == 2
                       && nearly (partly[1].parts[0].seconds, 31.0));
            APP_CHECK (moveShowSongs (partly, { 1, 2, 3 }, move.inverse()) == std::vector<int> ({ 1, 0 }));
            APP_CHECK (partly[0].name == "A" && partly[0].region == 1 && partly[1].name == "B" && nearly (partly[0].parts[0].seconds, 4.0));
            // without the first region's song: the other two keep their order and take the regions that are theirs now
            auto tail = before;
            tail.erase (tail.begin());
            APP_CHECK (moveShowSongs (tail, { 1, 2, 3 }, move) == std::vector<int> ({ 0, 1 }));
            APP_CHECK (tail[0].name == "B" && tail[0].region == 1 && tail[1].name == "C" && tail[1].region == 3);
            // two songs for one region: left alone
            auto twice = before;
            twice[1].region = 1;
            APP_CHECK (moveShowSongs (twice, { 1, 2, 3 }, move).empty() && twice[0].name == "A");

            // moved back by hand: everything is where it was
            const auto back = moveSong (set, 0, 1);
            APP_CHECK (back.moved && names (set) == "ABC");
            for (int i = 0; i < 3; ++i)
            {
                APP_CHECK (nearly (songsOf (set)[(size_t) i].start, songsOf (original)[(size_t) i].start) && sameSong (original, i, set, i));
                APP_CHECK (nearly (set.tracks[1].clips[(size_t) i].position, original.tracks[1].clips[(size_t) i].position));
            }

            // the set saved and opened again keeps the songs' own bars
            auto moved = original;
            moveSong (moved, 1, 0);
            const auto file = juce::File::createTempFile (".hedronset");
            juce::String error;
            ShowSet read;
            APP_CHECK (saveSet (moved, file, error) && loadSet (file, read, error));
            APP_CHECK (sameSong (moved, 0, read, 0) && sameSong (moved, 1, read, 1) && sameSong (moved, 2, read, 2));
            file.deleteFile();
            file.getSiblingFile (file.getFileName() + ".bak").deleteFile();
        }
        // the first song to the end of the set
        {
            auto set = original;
            const auto move = moveSong (set, 0, 2);
            const auto songs = songsOf (set);
            APP_CHECK (move.moved && names (set) == "BCA");
            APP_CHECK (nearly (songs[0].start, 0.0) && nearly (songs[1].start, 27.0) && nearly (songs[2].start, 48.0) && nearly (songs[2].end, 68.0));
            APP_CHECK (nearly (set.length(), 68.0));                                         // the set ends with its last song (no pause after it)
            APP_CHECK (sameSong (original, 1, set, 0) && sameSong (original, 2, set, 1) && sameSong (original, 0, set, 2));
            APP_CHECK (nearly (set.tempo.bpmAt (67.0), 120.0) && nearly (set.tempo.bpmAt (500.0), 120.0));
            APP_CHECK (set.tracks[1].clips[2].file == "A.wav" && nearly (set.tracks[1].clips[2].position + set.tracks[1].clips[2].length, 68.0));
        }
        // the last song to the front: nothing of it is left behind at the end
        {
            auto set = original;
            const auto move = moveSong (set, 2, 0);
            const auto songs = songsOf (set);
            APP_CHECK (move.moved && names (set) == "CAB");
            APP_CHECK (nearly (songs[0].start, 0.0) && nearly (songs[0].end, 21.0) && nearly (songs[1].start, 21.0) && nearly (songs[2].start, 43.0) && nearly (songs[2].end, 67.0));
            APP_CHECK (nearly (set.length(), 67.0));
            APP_CHECK (sameSong (original, 2, set, 0) && sameSong (original, 0, set, 1) && sameSong (original, 1, set, 2));
            APP_CHECK (nearly (set.tempo.bpmAt (0.5), 180.0) && nearly (set.tempo.bpmAt (1.5), 100.0));   // C's first second, then its own tempo
            APP_CHECK (nearly (set.tempo.bpmAt (66.0), 180.0));
        }
        // a song whose last sound rings on past its region isn't squeezed against the next one
        {
            auto set = original;
            set.tracks[1].clips[2].length += 5.0;          // C rings 5 s past its region (it's the last: there was room)
            moveSong (set, 2, 0);
            const auto songs = songsOf (set);
            APP_CHECK (nearly (songs[0].end, 21.0) && nearly (songs[1].start, 26.0));
        }
        // a gradual tempo change inside a moved song keeps its shape
        {
            auto set = original;
            set.tempo.set ({ { 0.0, 120.0, 4, 4, false }, { 22.0, 90.0, 4, 4, true }, { 34.0, 180.0, 0, 0, false }, { 50.0, 100.0, 4, 4, false } });
            const auto ramp = set;
            moveSong (set, 1, 2);
            APP_CHECK (names (set) == "ACB" && sameSong (ramp, 1, set, 2) && sameSong (ramp, 2, set, 1));
            const double b = songsOf (set)[2].start;
            APP_CHECK (nearly (set.tempo.bpmAt (b + 6.0), 135.0, 1.0e-3) && nearly (set.tempo.bpmAt (b + 12.0), 180.0, 1.0e-3));
        }

        // A Helix change REAPER put a hair before its song's region (0.2 ms in the band's sets: the item is on the tick
        // grid, the region isn't) is that song's, and goes where the song goes
        {
            auto withPatch = original;
            TimelineItem patch;
            patch.name = "C patch";
            patch.start = 49.0 - 0.0002; patch.end = 51.0;
            patch.ccs.push_back ({ 49.0 - 0.0002, 69, 2, 0xB0 });
            withPatch.tracks[2].midiItems.push_back (patch);
            TimelineMarker early;
            early.time = early.end = 22.0 - 0.0002; early.number = 2; early.name = "B intro";
            withPatch.markers.push_back (early);
            APP_CHECK (songOwning (songsOf (withPatch), 49.0 - 0.0002) == 2 && songOwning (songsOf (withPatch), 49.0 - 0.02) == 1);
            APP_CHECK (songOwning (songsOf (withPatch), -1.0) == -1 && songOwning (songsOf (withPatch), 21.0) == 0);
            auto find = [] (const ShowSet& s, const juce::String& name) { for (const auto& it : s.tracks[2].midiItems) if (it.name == name) return it; return TimelineItem(); };
            auto markerAt = [] (const ShowSet& s, const juce::String& name) { for (const auto& m : s.markers) if (m.name == name) return m.time; return -1.0; };
            {
                auto set = withPatch;
                moveSong (set, 0, 2);   // B C A: C starts at 27 now
                APP_CHECK (names (set) == "BCA" && nearly (find (set, "C patch").start, 27.0 - 0.0002) && nearly (find (set, "C patch").ccs[0].time, 27.0 - 0.0002));
                APP_CHECK (nearly (markerAt (set, "B intro"), 0.0));   // B is the first song now: nothing lies before the set's start
            }
            {
                auto set = withPatch;
                moveSong (set, 2, 0);   // C A B: the set starts with C, and its patch with it (not left at the end of B)
                const auto item = find (set, "C patch");
                APP_CHECK (names (set) == "CAB" && item.start == 0.0 && item.ccs[0].time == 0.0 && nearly (item.end, 2.0, 1.0e-3));
                APP_CHECK (set.tracks[2].midiItems[0].name == "C patch");
                APP_CHECK (nearly (markerAt (set, "B intro"), 43.0 - 0.0002));
                for (const auto& t : set.tracks)
                {
                    for (const auto& c : t.clips) APP_CHECK (c.position >= 0.0);
                    for (const auto& it : t.midiItems) APP_CHECK (it.start >= 0.0);
                }
            }
            // a clip that starts a hair before the song that becomes the first: it starts at 0, its sound stays in time
            {
                auto set = original;
                set.tracks[1].clips[1].position = 22.0 - 0.0002;   // B's file, from just before B's region
                set.tracks[1].clips[1].length = 20.0;
                moveSong (set, 1, 0);
                const auto& c = set.tracks[1].clips[0];
                APP_CHECK (c.file == "B.wav" && c.position == 0.0 && nearly (c.offset, 0.0002) && nearly (c.length, 20.0 - 0.0002));
            }
        }
        // Where a song begins: its region, or the spoken cue that opens it (so PLAY after a wait, a jump and STOP play
        // the announcement whole); a cue that starts too early or mostly sounds before the song doesn't count
        {
            auto set = original;
            SetTrack cues;
            cues.name = "Guide";
            cues.role = Role::Cues;
            AudioClip cue;
            cue.file = "B.wav"; cue.position = 21.5; cue.length = 2.4;   // opens B (22)
            cues.clips.push_back (cue);
            cue.file = "early.wav"; cue.position = 40.0; cue.length = 10.0; // starts 9 s before C: not an opener
            cues.clips.push_back (cue);
            set.tracks.push_back (cues);
            APP_CHECK (nearly (set.songEntry (22.0, 0.0), 21.5));
            APP_CHECK (nearly (set.songEntry (49.0, 22.0), 49.0));
            APP_CHECK (nearly (set.songEntry (22.0, 21.6), 22.0));        // the cue lies before the song before: not this one's
            // The band's guides (Post Void) start 2 s before the region and run 1.88 and 1.85 s into it, a hair less than
            // half of them: they open their song all the same (the set waited in the middle of the announcement).
            APP_CHECK (ShowSet::cueOpens (510.894, 3.882, 512.894) && ShowSet::cueOpens (722.394, 3.850, 724.394));
            APP_CHECK (ShowSet::cueOpens (512.6, 0.6, 512.894));          // a short one: half of it
            APP_CHECK (! ShowSet::cueOpens (512.4, 0.6, 512.894));        // ... but not one that only just touches the song
            APP_CHECK (! ShowSet::cueOpens (508.0, 5.5, 512.894));        // the song before's last cue, ringing 0.6 s over
            APP_CHECK (! ShowSet::cueOpens (508.5, 9.0, 512.894));        // starts more than 4 s before
            APP_CHECK (! ShowSet::cueOpens (512.894, 3.0, 512.894));      // starts with the region: nothing to go back for
            // ... and such a guide goes with the song it opens when songs are moved, and no note asks about it
            {
                auto real = original;                                     // A 0..22, B 22..49, C from 49
                SetTrack guide;
                guide.name = "Guide";
                guide.role = Role::Cues;
                AudioClip g;
                g.file = "B guide.wav"; g.position = 20.0; g.length = 3.9;   // 2 s before B, 1.9 s into it
                guide.clips.push_back (g);
                real.tracks.push_back (guide);
                APP_CHECK (nearly (real.songEntry (22.0, 0.0), 20.0));
                auto moved = real;
                const auto move = moveSong (moved, 1, 2);                 // A C B
                APP_CHECK (move.moved && soundsLeftBehind (real, move).isEmpty());
                double bNow = -1.0;
                for (const auto& m : moved.markers) if (m.region && m.name == "B") bNow = m.time;
                APP_CHECK (bNow > 22.0 && nearly (moved.tracks.back().clips[0].position, bNow - 2.0));
                APP_CHECK (nearly (moved.songEntry (bNow, 0.0), bNow - 2.0));
            }
            APP_CHECK (nearly (app::stopTarget (set, 21.0), 21.5));       // after A's sound: STOP goes to where B begins
            APP_CHECK (nearly (app::stopTarget (set, 30.0), 21.5));       // in B: to where B begins, cue and all
        }
        // ... and its count-in and announcement in the quiet before a region that starts late (Post Void's In Plain
        // Sight: Whispers' sound ends at 289.6, its guide at 291.86 ends at the region, its tempo starts at 292.29, the
        // region at 294.37): the song begins at the guide. Something while the song before still sounds doesn't count.
        {
            ShowSet set;
            set.tempo.set ({ TempoPoint { 0.0, 140.0, 4, 4 }, TempoPoint { 292.29, 115.0 } });
            TimelineMarker a, b;
            a.region = b.region = true; a.number = 1; b.number = 2; a.name = "Whispers"; b.name = "In Plain Sight";
            a.time = 0.0; a.end = 294.37; b.time = 294.37; b.end = 511.39;
            set.markers = { a, b };
            SetTrack song, guide;
            song.role = Role::Original;
            AudioClip c;
            c.file = "w.wav"; c.position = 3.21; c.length = 286.42;          // Whispers' sound, to 289.63
            song.clips.push_back (c);
            c.file = "i.wav"; c.position = 295.94; c.length = 211.3;
            song.clips.push_back (c);
            guide.role = Role::Cues;
            c.file = "guide.wav"; c.position = 291.86; c.length = 2.52;      // "In Plain Sight", ends at the region
            guide.clips.push_back (c);
            set.tracks = { song, guide };
            APP_CHECK (nearly (set.songEntry (294.37, 0.0), 291.86));
            set.tracks[1].clips.clear();
            APP_CHECK (nearly (set.songEntry (294.37, 0.0), 292.29));        // no guide: the count-in (its tempo)
            set.tracks[0].clips[0].length = 290.0;                           // Whispers sounds to 293.21: past the tempo change
            APP_CHECK (nearly (set.songEntry (294.37, 0.0), 294.37));        // nothing in the quiet: the region
            // after a jump the play head is on a sample, a hair before the region: that's the song, not the one before
            const auto ss = songsOf (set);
            APP_CHECK (songAt (ss, 294.37 - 2.0e-5) == 1 && songAt (ss, 294.37 - 0.05) == 0);
        }
        // A song's own options (go on after it, count-in) move with the song, not the place, and are saved
        {
            auto set = original;
            set.optionsFor (2).goOn = true;                  // B goes on into C
            set.optionsFor (2).countInBars = 1;
            set.optionsFor (2).notTonight = true;            // and is left out tonight
            const auto move = moveSong (set, 1, 0);         // B A C: the places keep their numbers, B is number 1 now
            int bNumber = -1;
            for (const auto& m : set.markers) if (m.region && m.name == "B") bNumber = m.number;
            APP_CHECK (move.moved && bNumber == 1);
            const auto* o = set.findOptions (bNumber);
            APP_CHECK (o != nullptr && o->goOn && o->countInBars == 1 && o->notTonight);
            APP_CHECK (set.findOptions (2) == nullptr || (! set.findOptions (2)->goOn && ! set.findOptions (2)->notTonight));
            const auto file = juce::File::createTempFile ("hedronset");
            juce::String error;
            APP_CHECK (saveSet (set, file, error));
            ShowSet back;
            APP_CHECK (loadSet (file, back, error));
            APP_CHECK (back.findOptions (bNumber) != nullptr && back.findOptions (bNumber)->goOn && back.findOptions (bNumber)->countInBars == 1);
            APP_CHECK (back.findOptions (bNumber)->notTonight && (back.findOptions (2) == nullptr || ! back.findOptions (2)->notTonight));
            file.deleteFile();
            file.getSiblingFile (file.getFileName() + ".bak").deleteFile();
        }
        // A spoken cue (Cues role) that starts at the end of a song and mostly sounds in the next one announces the next
        // one: it moves with it, and nothing is reported
        {
            auto set = original;
            AudioClip cue;
            cue.file = "Bee.wav"; cue.name = "B!";
            cue.position = 21.5; cue.length = 2.4;          // 0.5 s before B, 1.9 s into it
            SetTrack cues;
            cues.name = "Guide";
            cues.role = Role::Cues;
            cues.clips.push_back (cue);
            set.tracks.push_back (cues);
            const auto before = set;
            const auto move = moveSong (set, 1, 0);         // B A C: B is the set's first song
            const auto& c = set.tracks.back().clips[0];
            APP_CHECK (names (set) == "BAC" && c.position == 0.0 && nearly (c.offset, 0.5) && nearly (c.length, 1.9));
            APP_CHECK (soundsLeftBehind (before, move).isEmpty());
            auto back = set;
            moveSong (back, 0, 2);                          // A C B: the cue still opens B
            double bStart = -1.0;
            for (const auto& m : back.markers) if (m.region && m.name == "B") bStart = m.time;
            APP_CHECK (bStart > 0.0 && nearly (back.tracks.back().clips[0].position, bStart));
        }
        // Sounds that run from one song well into the next (a spoken count-in for the next song) are named after a move
        // that parts the two songs: they stay with the song they start in
        {
            auto set = original;
            AudioClip guide;
            guide.file = "count B in.wav";
            guide.name = "Count-in";
            guide.position = 19.5; guide.length = 4.5;      // starts at the end of A, runs 2 s into B
            SetTrack guideTrack;
            guideTrack.name = "Guide";
            guideTrack.clips.push_back (guide);
            guide.file = "ring.wav"; guide.name = "Ring out";
            guide.position = 45.0; guide.length = 4.5;      // B's last sound rings half a second into C: nothing to say
            guideTrack.clips.push_back (guide);
            set.tracks.push_back (guideTrack);
            const auto before = set;
            auto apart = set;
            const auto parted = moveSong (apart, 1, 0);     // B A C: A isn't followed by B any more
            const auto lines = soundsLeftBehind (before, parted);
            APP_CHECK (lines.size() == 1 && lines[0].contains ("Count-in") && lines[0].contains ("Guide") && lines[0].contains ("\"A\"") && lines[0].contains ("\"B\""));
            APP_CHECK (nearly (apart.tracks.back().clips[1].position, 19.5 + 27.0) || nearly (apart.tracks.back().clips[0].position, 19.5 + 27.0));   // it went with A
            auto together = set;
            const auto kept = moveSong (together, 2, 0);    // C A B: A and B still follow each other
            APP_CHECK (soundsLeftBehind (before, kept).isEmpty());
            APP_CHECK (soundsLeftBehind (before, SongMove()).isEmpty());
        }

        // the real sets (HEDRON_RPP_FILES): every song keeps its tempo and bar lines wherever it goes, nothing is lost
        for (const auto& path : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_FILES", {}), ";", {}))
        {
            ShowSet real;
            RppImportReport report;
            juce::String error;
            if (path.trim().isEmpty() || ! importRpp (juce::File (path.trim()), real, report, error)) continue;
            const int n = (int) songsOf (real).size();
            if (n < 3) continue;
            auto count = [] (const ShowSet& set)
            {
                size_t c = set.markers.size();
                for (const auto& t : set.tracks)
                {
                    c += t.clips.size() + t.midiItems.size();
                    for (const auto& it : t.midiItems) c += it.notes.size() + it.ccs.size();
                }
                return c;
            };
            // what belongs to which song, and where in it (to the millisecond): "song|track|name|offset"
            // (a spoken cue that opens the next song is that song's, so far before it; cutFor: the song that came to
            // the front of the set, whose opening cue lost what would lie before the set's start)
            auto belongings = [] (const ShowSet& set, const juce::String& cutFor = {})
            {
                const auto sgs = songsOf (set);
                juce::StringArray all;
                auto add = [&] (const juce::String& track, const juce::String& name, double start, double inside = 0.0)
                {
                    const int k = songOwning (sgs, start);
                    const double offset = (k >= 0 ? std::max (0.0, start - sgs[(size_t) k].start) : start) + inside;   // (a hair before its song counts as on it)
                    all.add ((k >= 0 ? sgs[(size_t) k].name : juce::String ("-")) + "|" + track + "|" + name + "|" + juce::String (std::floor (offset * 1000.0 + 0.5) / 1000.0, 3));
                };
                for (const auto& t : set.tracks)
                {
                    for (const auto& c : t.clips)
                    {
                        const int k = songOwning (sgs, c.position);
                        const bool opens = t.role == Role::Cues && k + 1 < (int) sgs.size() && ShowSet::cueOpens (c.position, c.length, sgs[(size_t) k + 1].start);
                        const auto song = opens ? sgs[(size_t) k + 1].name : k >= 0 ? sgs[(size_t) k].name : juce::String ("-");
                        if (t.role == Role::Cues && song == cutFor && (opens || (c.position < 1.0e-9 && c.offset > 0.0))) continue;
                        if (opens) all.add (song + "|" + t.name + "|" + c.file + "|opens it from " + juce::String (std::floor ((sgs[(size_t) k + 1].start - c.position) * 1000.0 + 0.5) / 1000.0, 3) + " s before");
                        else add (t.name, c.file, c.position);
                    }
                    for (const auto& it : t.midiItems)
                    {
                        add (t.name, it.name, it.start);
                        // an item's events are the item's song's, wherever in it they are (a song's last cue lies on the next song's start)
                        for (const auto& cc : it.ccs) add (t.name, it.name + " cc " + juce::String (cc.number), it.start, std::max (0.0, cc.time - it.start));
                    }
                }
                for (const auto& m : set.markers) if (! m.region) add ("marker", m.name, m.time);
                all.sort (false);
                return all;
            };
            const int moves[][2] = { { 0, n - 1 }, { n - 1, 0 }, { 1, n - 2 }, { n / 2, 0 }, { 2, 1 } };
            for (const auto& m : moves)
            {
                auto set = real;
                const auto move = moveSong (set, m[0], m[1]);
                if (m[0] == m[1]) continue;
                APP_CHECK (move.moved && count (set) == count (real));
                const auto front = m[1] == 0 ? songsOf (set)[0].name : juce::String();
                APP_CHECK (belongings (set, front) == belongings (real, front));   // every clip, item and marker is still in its song, at the same place in it
                if (juce::SystemStats::getEnvironmentVariable ("HEDRON_TEST_VERBOSE", {}).isNotEmpty())
                {
                    const auto was = belongings (real, front), now = belongings (set, front);
                    for (const auto& line : was) if (! now.contains (line)) std::printf ("   %d->%d gone: %s\n", m[0], m[1], line.toRawUTF8());
                    for (const auto& line : now) if (! was.contains (line)) std::printf ("   %d->%d new:  %s\n", m[0], m[1], line.toRawUTF8());
                }
                APP_CHECK (std::abs (set.length() - real.length()) < 30.0);
                int same = 0;
                for (int place = 0; place < n; ++place) if (sameSong (real, move.order[(size_t) place], set, place)) ++same;
                APP_CHECK (same == n);
                if (same != n) std::printf ("  %s: move %d -> %d: %d of %d songs kept their tempo and bars\n", juce::File (path.trim()).getFileName().toRawUTF8(), m[0], m[1], same, n);
                // and back again: where everything was
                const auto back = moveSong (set, m[1], m[0]);
                bool home = back.moved;
                const bool lastToo = m[0] == n - 1 || m[1] == n - 1;   // (the pause after a song that was last for a while isn't known any more)
                for (int i = 0; i < n && home; ++i)
                {
                    home = (lastToo || std::abs (songsOf (set)[(size_t) i].start - songsOf (real)[(size_t) i].start) < 1.0e-6) && sameSong (real, i, set, i);
                    if (! home && juce::SystemStats::getEnvironmentVariable ("HEDRON_TEST_VERBOSE", {}).isNotEmpty())
                        for (int k = 0; k < n; ++k)
                            std::printf ("   back %d->%d: song %d %s start %.6f end %.6f, was %.6f end %.6f\n", m[1], m[0], k, songsOf (set)[(size_t) k].name.toRawUTF8(),
                                         songsOf (set)[(size_t) k].start, songsOf (set)[(size_t) k].end, songsOf (real)[(size_t) k].start, songsOf (real)[(size_t) k].end);
                }
                APP_CHECK (home);
            }
            std::printf ("song moves on %s: %d songs, checked\n", juce::File (path.trim()).getFileName().toRawUTF8(), n);
        }

        // one undo step with the show's side of it (as the app does it)
        {
            SetDocument doc;
            AppPlayer player;
            AppHost host (doc, player);
            doc.replace (original);
            ReaperBridge bridge;
            bridge.attachApp (&host);
            int showAt = 0;   // stands for the setlist: 1 after the move
            doc.edit ("Track volume", [] (ShowSet& s) { s.tracks[1].volume = 0.5f; });
            doc.edit ("Move song", [] (ShowSet& s) { moveSong (s, 1, 0); });
            showAt = 1;
            bridge.appNoteStep ("Move song", [&] { showAt = 0; }, [&] { showAt = 1; });
            APP_CHECK (names (doc.get()) == "BAC");
            APP_CHECK (bridge.undoInOrder (false) == "Move song" && names (doc.get()) == "ABC" && showAt == 0 && doc.get().tracks[1].volume == 0.5f);
            APP_CHECK (sameSong (original, 1, doc.get(), 1));
            APP_CHECK (bridge.undoInOrder (true) == "Move song" && names (doc.get()) == "BAC" && showAt == 1);
            APP_CHECK (bridge.undoInOrder (false) == "Move song" && bridge.undoInOrder (false) == "Track volume" && doc.get().tracks[1].volume == 1.0f);
            APP_CHECK (bridge.undoInOrder (false).isEmpty());
        }

        // A song on its own (the shelf, song files): taken out with everything that is its, put back where it was,
        // into another set's light show with its own look, and into an empty set
        {
            auto makeShow = [] (const ShowSet& s)
            {
                Show sh;
                for (const auto& sg : songsOf (s))
                {
                    Song song;
                    song.name = sg.name;
                    song.region = s.markers[(size_t) sg.marker].number;
                    song.parts.push_back ({ "Intro", 3, sg.start + 4.0, false });
                    sh.songs.push_back (song);
                }
                // B's chorus uses a look of the band's own (My looks)
                auto& look = sh.presets[(size_t) kNumPresets + 2];
                look.name = "B red"; look.values[0] = 200; look.values[1] = 17;
                sh.songs[1].parts.push_back ({ "Chorus", kNumPresets + 2, 30.0, false });
                return sh;
            };
            auto selects = [] (const ShowSet& s)
            {
                juce::String out;
                for (const auto& it : s.tracks[(size_t) s.hedronTrack()].midiItems)
                    for (const auto& cc : it.ccs) if (cc.number == 23) out << cc.value;
                return out;
            };
            auto set = original;
            auto show = makeShow (set);

            const auto alone = songAlone (set, show, 1);
            const auto aloneSongs = songsOf (alone);
            APP_CHECK (aloneSongs.size() == 1 && aloneSongs[0].name == "B" && nearly (aloneSongs[0].start, 0.0) && nearly (aloneSongs[0].end, 24.0));
            APP_CHECK (sameSong (original, 1, alone, 0));
            {
                bool helix = false, chorus = false;
                for (const auto& t : alone.tracks) if (t.name == "Helix") helix = t.midiItems.size() == 1 && nearly (t.midiItems[0].ccs[0].time, 12.0);
                for (const auto& m : alone.markers) chorus = chorus || (! m.region && m.name == "Chorus" && nearly (m.time, 8.0));
                APP_CHECK (helix && chorus && selects (alone) == "0");
                Show light;
                juce::String error;
                APP_CHECK (Show::fromVar (juce::JSON::parse (alone.show), light, error));
                APP_CHECK (light.songs.size() == 1 && light.songs[0].name == "B" && light.songs[0].region == 1 && nearly (light.songs[0].parts[1].seconds, 8.0));
                int myLooks = 0;
                for (int i = kNumPresets; i < kAllPresets; ++i) if (! light.presets[(size_t) i].isEmpty()) ++myLooks;
                APP_CHECK (myLooks == 1 && light.presets[(size_t) kNumPresets + 2].name == "B red");
            }

            // on the shelf: A and C close up, C keeps its own time; the setlist and the part changes follow
            takeOutSong (set, show, 1);
            APP_CHECK (names (set) == "AC" && sameSong (original, 2, set, 1) && selects (set) == "01");
            APP_CHECK (show.songs.size() == 2 && show.songs[0].name == "A" && show.songs[1].name == "C");
            {
                bool helixGone = true, chorusGone = true;
                for (const auto& t : set.tracks) if (t.name == "Helix") helixGone = t.midiItems.empty();
                for (const auto& m : set.markers) chorusGone = chorusGone && m.name != "Chorus";
                APP_CHECK (helixGone && chorusGone);
            }
            // and back between them: as it was
            juce::StringArray notes;
            APP_CHECK (putSong (set, show, alone, 1, &notes) == 1 && notes.isEmpty());
            APP_CHECK (names (set) == "ABC" && sameSong (original, 0, set, 0) && sameSong (original, 1, set, 1) && sameSong (original, 2, set, 2));
            APP_CHECK (selects (set) == "012" && show.songs.size() == 3 && show.songs[1].name == "B" && show.songs[1].parts[1].preset == kNumPresets + 2);
            {
                const auto b = songsOf (set)[1];
                bool helix = false;
                for (const auto& t : set.tracks) if (t.name == "Helix") helix = t.midiItems.size() == 1 && nearly (t.midiItems[0].ccs[0].time - b.start, 12.0);
                APP_CHECK (helix && nearly (show.songs[1].parts[1].seconds - b.start, 8.0));
            }

            // into another set whose My looks slot holds something else: B's look goes to a free slot
            {
                auto other = original;
                auto otherShow = makeShow (other);
                otherShow.presets[(size_t) kNumPresets + 2].name = "Theirs";
                otherShow.presets[(size_t) kNumPresets + 2].values[5] = 9;
                APP_CHECK (putSong (other, otherShow, alone, 99) == 3 && names (other) == "ABCB");
                const auto& part = otherShow.songs.back().parts[1];
                APP_CHECK (part.preset != kNumPresets + 2 && isUserPreset (part.preset) && otherShow.presets[(size_t) part.preset].name == "B red");
                APP_CHECK (otherShow.presets[(size_t) kNumPresets + 2].name == "Theirs" && sameSong (original, 1, other, 3));
                bool newTrack = false;
                for (const auto& t : other.tracks) newTrack = newTrack || t.name == "Helix";
                APP_CHECK (newTrack && selects (other) == "0123");
            }
            // on the shelf in the set file: saved and read back, its media paths as the set's, moved with the set
            {
                auto shelved = set;
                shelved.file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Shelf test").getChildFile ("Set.hedronset");
                auto showCopy = show;
                auto song = songAlone (shelved, showCopy, 1);
                takeOutSong (shelved, showCopy, 1);
                shelved.shelf.push_back (song);
                ShowSet back;
                juce::String error;
                APP_CHECK (setFromText (setToText (shelved), shelved.file, back, error) && error.isEmpty());
                APP_CHECK (back.shelf.size() == 1 && names (back.shelf[0]) == "B" && back.shelf[0].file == shelved.file && names (back) == "AC");
                bool clip = false;
                for (const auto& t : back.shelf[0].tracks) for (const auto& c : t.clips) clip = clip || c.file == "B.wav";
                APP_CHECK (clip && back.shelf[0].show.contains ("B red"));
                moveSetTo (back, shelved.file.getParentDirectory().getSiblingFile ("Elsewhere").getChildFile ("Set.hedronset"));
                bool moved = false;
                for (const auto& t : back.shelf[0].tracks) for (const auto& c : t.clips) moved = moved || c.file.replaceCharacter ('\\', '/').endsWith ("Shelf test/B.wav");
                APP_CHECK (moved && back.shelf[0].file == back.file);
            }
            // into an empty set: it starts the set
            {
                auto empty = emptySet();
                Show emptyShow;
                APP_CHECK (putSong (empty, emptyShow, alone, 0) == 0 && names (empty) == "B" && sameSong (original, 1, empty, 0));
                APP_CHECK (emptyShow.songs.size() == 1 && empty.tracks.size() == 3);
            }
        }
    }
    // The first run: everything on 1/2 until the user says where they are; the mixer's layout is suggested
    {
        const auto layouts = exampleLayouts();
        APP_CHECK (startLayout (layouts, 2) == 2 && startLayout (layouts, 32) == 2 && layouts[2].name.startsWith ("Laptop"));
        auto renamed = layouts;
        renamed[2].name = "At home";
        APP_CHECK (startLayout (renamed, 32) == 2);                          // found by what it does
        renamed.pop_back();
        APP_CHECK (startLayout (renamed, 2) == bestLayoutFor (renamed, 2));  // no such layout: the one that fits
        APP_CHECK (outputsNeeded (layouts[0]) == 6 && outputsNeeded (layouts[1]) == 2 && outputsNeeded (layouts[2]) == 2);
        APP_CHECK (suggestedLayout (layouts, "X32 Compact", 32) == 0 && suggestedLayout (layouts, "X-USB ASIO Driver", 32) == 0);
        APP_CHECK (suggestedLayout (layouts, "XR18", 18) == 0 && suggestedLayout (layouts, "Behringer X18", 18) == 0);
        APP_CHECK (suggestedLayout (layouts, "X32", 2) == -1);               // too few outputs for it
        APP_CHECK (suggestedLayout (layouts, "Scarlett Solo USB", 2) == -1 && suggestedLayout (layouts, "Scarlett 18i20", 20) == -1);
        auto withX18 = layouts;
        withX18.push_back (layouts[0]);
        withX18.back().name = "X18 rehearsal";
        APP_CHECK (suggestedLayout (withX18, "XR18", 18) == 3 && suggestedLayout (withX18, "X32", 32) == 0);
        APP_CHECK (layoutInWords (layouts[0], {}) == "Backing track, Samples: Outputs 5/6.  Click: Output 3.  Cues: Output 4.  Other: Outputs 1/2.");
        APP_CHECK (layoutInWords (layouts[1], {}) == "Backing track, Samples: Output 2.  Click, Cues: Output 1.");
        APP_CHECK (layoutInWords (layouts[2], {}) == "Everything: Outputs 1/2.");

        auto set = emptySet();
        GigInput in;
        in.deviceOpen = true; in.deviceName = "X32"; in.numOutputs = 32; in.sampleRate = 48000.0; in.bufferSize = 256;
        in.lightsMode = 3; in.lightsHealthy = true;
        in.placeChosen = false;
        const auto items = gigCheck (set, layouts[2], {}, in);
        bool said = false;
        for (const auto& i : items) said = said || (i.level == GigItem::Level::Advice && i.text.contains ("No place picked") && i.pick == GigItem::Pick::Place);
        APP_CHECK (said && gigProblems (items) == 0);
        // the lights over the network and the DMX USB Pro: what each line says
        auto lightsLines = [&] (int mode, bool healthy, const juce::String& status)
        {
            auto copy = in;
            copy.lightsMode = mode; copy.lightsHealthy = healthy; copy.lightsStatus = status;
            juce::StringArray t;
            for (const auto& i : gigCheck (set, layouts[2], {}, copy))
                if (i.text.containsIgnoreCase ("art-net") || i.text.containsIgnoreCase ("sacn") || i.text.contains ("USB Pro") || i.text.startsWith ("Lights:"))
                    t.add (juce::String (i.level == GigItem::Level::Problem ? "! " : i.level == GigItem::Level::Advice ? "i " : "ok ") + i.text);
            return t.joinIntoString (" | ");
        };
        APP_CHECK (lightsLines (4, true, "Art-Net to every node, universe 0") == "ok Lights: Art-Net to every node, universe 0. | i Art-Net goes out, but Hedron can't tell whether a node or desk takes it.");
        APP_CHECK (lightsLines (5, false, "\"10.0\" isn't an address (four numbers, like 2.0.0.10)").startsWith ("! The lights' sACN isn't going out: \"10.0\" isn't an address"));
        APP_CHECK (lightsLines (6, true, "DMX out (DMX USB Pro, firmware 1.44)") == "ok Lights: the DMX USB Pro is connected.");
        APP_CHECK (lightsLines (6, true, "DMX out (DMX USB Pro, firmware 1.44). It sends DMX 1-512 only: the lights on 2/... stay dark").contains ("i The DMX USB Pro sends DMX 1-512 only"));
        APP_CHECK (lightsLines (6, false, "It doesn't answer like a DMX USB Pro. An Open DMX cable? Pick Open DMX instead.") == "! The lights' interface doesn't answer like a DMX USB Pro.");
        APP_CHECK (lightsLines (6, false, "\"/dev/cu.usbserial-EN1\" isn't connected.") == "! The DMX USB Pro isn't answering.");
        // the Gig check's own order: problems, then what's worth knowing, then what's fine
        in.deviceOpen = false;
        const auto sorted = gigSorted (gigCheck (set, layouts[2], {}, in));
        APP_CHECK (! sorted.empty() && sorted.front().level == GigItem::Level::Problem && sorted.front().pick == GigItem::Pick::Setup && sorted.back().level == GigItem::Level::Ok);
        APP_CHECK (gigPickText (GigItem::Pick::Setup) == "Open Setup" && gigPickText (GigItem::Pick::None).isEmpty());
        // a place whose own interface isn't the one in use: worth knowing, with the place to pick on the line
        in.deviceOpen = true;
        in.placeChosen = true;
        in.placeInterface = "X-USB";
        in.deviceName = "MacBook Speakers";
        bool away = false;
        for (const auto& i : gigCheck (set, layouts[2], {}, in)) away = away || (i.level == GigItem::Level::Advice && i.text.contains ("\"X-USB\" isn't connected: playing on \"MacBook Speakers\" for now; Hedron switches when it's plugged in") && i.pick == GigItem::Pick::Place);
        APP_CHECK (away);
        in.placeInterface = "MacBook Speakers";
        away = false;
        for (const auto& i : gigCheck (set, layouts[2], {}, in)) away = away || i.text.contains ("for now; Hedron switches");
        APP_CHECK (! away);
    }

    {   // a place remembers its interface; the words under the place's box; what Test says
        auto layouts = exampleLayouts();
        APP_CHECK (placeForInterface (layouts, "Scarlett 2i2") == -1 && placeForInterface (layouts, {}) == -1);
        layouts[1].deviceName = "Scarlett 2i2";
        layouts[1].deviceType = "CoreAudio";
        const auto back = layoutsFromVar (layoutsToVar (layouts));
        APP_CHECK (back.size() == 3 && back[1].deviceName == "Scarlett 2i2" && back[1].deviceType == "CoreAudio" && back[0].deviceName.isEmpty());
        APP_CHECK (placeForInterface (back, "Scarlett 2i2") == 1);
        {   // a place's brightness trims: kept with it, only where set
            auto withTrims = layouts;
            withTrims[2].trims[(size_t) FixtureRole::Front] = 0.7f;
            withTrims[2].trims[(size_t) FixtureRole::Back] = 1.2f;
            withTrims[2].hasTrims = true;
            const auto t = layoutsFromVar (juce::JSON::parse (juce::JSON::toString (layoutsToVar (withTrims))));
            APP_CHECK (t.size() == 3 && ! t[0].hasTrims && t[2].hasTrims);
            APP_CHECK (std::abs (t[2].trims[(size_t) FixtureRole::Front] - 0.7f) < 1.0e-4f && std::abs (t[2].trims[(size_t) FixtureRole::Back] - 1.2f) < 1.0e-4f
                       && t[2].trims[(size_t) FixtureRole::Head] == 1.0f);
            APP_CHECK (! juce::JSON::toString (layoutsToVar (layouts)).contains ("trims"));
        }
        APP_CHECK (back[0].outputs[(size_t) Role::Song].size() == 1 && back[0].outputs[(size_t) Role::Song][0].channel == 4);   // saved under "Song", as before
        APP_CHECK (juce::JSON::toString (layoutsToVar (layouts), true).contains ("\"Song\"") && ! juce::JSON::toString (layoutsToVar (layouts), true).contains ("Backing"));
        APP_CHECK (layoutLine (layouts[0], {}, 32, false) == "click > Output 3    cues > Output 4    song + samples > Outputs 5/6");
        APP_CHECK (layoutLine (layouts[0], {}, 32, true).endsWith ("other > Outputs 1/2"));
        APP_CHECK (layoutLine (layouts[1], {}, 2, false) == "click + cues > Output 1    song + samples > Output 2");
        APP_CHECK (layoutLine (layouts[2], {}, 2, true) == "everything > Outputs 1/2");
        APP_CHECK (juce::String (roleName (Role::Song)) == "Backing track" && juce::String (roleKey (Role::Song)) == "Song" && juce::String (roleWord (Role::Song)) == "song");
        APP_CHECK (juce::String (roleName (Role::Original)) == "Original song" && juce::String (roleKey (Role::Original)) == "Original");
        {   // places saved before the original song: the laptop (everything on 1/2) plays it, the others don't
            auto old = juce::JSON::parse (juce::JSON::toString (layoutsToVar (exampleLayouts())));
            for (auto& e : *old.getArray()) e.getProperty ("roles", {}).getDynamicObject()->removeProperty ("Original");
            const auto back = layoutsFromVar (old);
            APP_CHECK (back.size() == 3 && back[0].outputs[(size_t) Role::Original].empty() && back[1].outputs[(size_t) Role::Original].empty()
                       && back[2].outputs[(size_t) Role::Original].size() == 1 && back[2].outputs[(size_t) Role::Original][0].channel == 0);
            // and one saved with it keeps what it says
            auto withIt = exampleLayouts();
            withIt[0].outputs[(size_t) Role::Original] = { TrackOutput { 0, false, 1.0f } };
            APP_CHECK (layoutsFromVar (layoutsToVar (withIt))[0].outputs[(size_t) Role::Original].size() == 1);
            APP_CHECK (layoutsFromVar (layoutsToVar (exampleLayouts()))[0].outputs[(size_t) Role::Original].empty());
        }
        // plugged in: only what wasn't there, and not the interface in use or the chosen one coming back
        APP_CHECK (newInterfaces ({ "CoreAudio|Speakers" }, { "CoreAudio|Speakers", "CoreAudio|Scarlett 2i2" }, "Speakers", "Speakers") == juce::StringArray ("CoreAudio|Scarlett 2i2"));
        APP_CHECK (newInterfaces ({ "CoreAudio|Speakers" }, { "CoreAudio|Speakers", "CoreAudio|X-USB" }, "Speakers", "X-USB").isEmpty());
        APP_CHECK (newInterfaces ({}, { "ASIO|X-USB", "Windows Audio|X-USB" }, "Speakers", {}).size() == 1);
        APP_CHECK (newInterfaces ({ "CoreAudio|A" }, { "CoreAudio|A" }, {}, {}).isEmpty());

        // Windows: an ASIO driver and the endpoint of the same box
        APP_CHECK (isAsioType ("ASIO") && ! isAsioType ("Windows Audio") && ! isAsioType ("DirectSound") && ! isAsioType ("CoreAudio"));
        APP_CHECK (sameBox ("X-USB ASIO Driver", "Speakers (X-USB Audio)"));
        APP_CHECK (sameBox ("X-USB ASIO Driver", "OUT 1-2 (BEHRINGER X-USB)"));
        APP_CHECK (sameBox ("X-USB ASIO Driver", "Lautsprecher (X32)"));
        APP_CHECK (sameBox ("X32 ASIO", "OUT 3-4 (X-LIVE)"));
        APP_CHECK (sameBox ("X18/XR18 ASIO Driver", "Speakers (XR18)"));
        APP_CHECK (sameBox ("X-AIR ASIO Driver", "OUT 1-2 (X18/XR18)"));
        APP_CHECK (! sameBox ("X-USB ASIO Driver", "Speakers (XR18)"));           // an X32's driver, an X-Air's endpoint
        APP_CHECK (! sameBox ("X18/XR18 ASIO Driver", "Speakers (X-USB Audio)"));
        APP_CHECK (sameBox ("BEHRINGER USB AUDIO", "OUT 1-2 (X-USB)"));           // Behringer's one driver for all
        APP_CHECK (sameBox ("BEHRINGER USB AUDIO", "Speakers (BEHRINGER UMC404HD)"));
        APP_CHECK (sameBox ("Focusrite USB ASIO", "Speakers (Focusrite USB Audio)"));
        APP_CHECK (sameBox ("Focusrite USB ASIO", "Lautsprecher (2- Focusrite Usb Audio)"));
        APP_CHECK (sameBox ("Scarlett 2i2 USB", "Speakers (Scarlett 2i2 USB)"));
        APP_CHECK (sameBox ("Yamaha Steinberg USB ASIO", "Line (Steinberg UR22mkII)"));
        APP_CHECK (sameBox ("ASIO HX Stomp", "Speakers (HX Stomp)"));
        APP_CHECK (! sameBox ("Focusrite USB ASIO", "Speakers (Realtek High Definition Audio)"));
        APP_CHECK (! sameBox ("Focusrite USB ASIO", "Speakers (USB Audio Device)"));   // "USB" and "Audio" say nothing
        APP_CHECK (! sameBox ("ASIO4ALL v2", "Speakers (Realtek High Definition Audio)"));
        APP_CHECK (! sameBox ("Realtek ASIO", "Speakers (Realtek High Definition Audio)"));   // any card's driver
        APP_CHECK (! sameBox ("FlexASIO", "Speakers (Focusrite USB Audio)"));
        APP_CHECK (! sameBox ("Generic Low Latency ASIO Driver", "Speakers (Generic USB Audio)"));
        APP_CHECK (! sameBox ("X-USB ASIO Driver", {}) && ! sameBox ({}, "Speakers (X-USB Audio)"));
        APP_CHECK (asioBoxHasName ("X-USB ASIO Driver") && asioBoxHasName ("Focusrite USB ASIO") && ! asioBoxHasName ("USB Audio ASIO Driver") && ! asioBoxHasName ("ASIO4ALL v2"));

        const juce::StringArray win { "Windows Audio|Speakers (Realtek High Definition Audio)", "DirectSound|Speakers (Realtek High Definition Audio)",
                                      "ASIO|X-USB ASIO Driver", "ASIO|ASIO4ALL v2", "ASIO|USB Audio ASIO Driver" };
        auto withX32 = win;
        withX32.add ("Windows Audio|Speakers (X-USB Audio)");
        withX32.add ("DirectSound|Speakers (X-USB Audio)");
        // the endpoint that arrives is offered as the ASIO driver; one without a driver as itself
        APP_CHECK (offerIdFor ("Windows Audio|Speakers (X-USB Audio)", withX32) == "ASIO|X-USB ASIO Driver");
        APP_CHECK (offerIdFor ("DirectSound|Speakers (X-USB Audio)", withX32) == "ASIO|X-USB ASIO Driver");
        APP_CHECK (offerIdFor ("Windows Audio|Headphones (Jabra Evolve)", withX32) == "Windows Audio|Headphones (Jabra Evolve)");
        APP_CHECK (offerIdFor ("CoreAudio|Scarlett Solo USB", { "CoreAudio|Scarlett Solo USB" }) == "CoreAudio|Scarlett Solo USB");
        APP_CHECK (asioDriverFor ("Speakers (X-USB Audio)", withX32) == "X-USB ASIO Driver" && asioDriverFor ("Speakers (Realtek High Definition Audio)", withX32).isEmpty());
        // connected: an ASIO driver is always listed, its box is there while an endpoint of it is
        APP_CHECK (! interfaceConnected (win, "ASIO", "X-USB ASIO Driver"));
        APP_CHECK (interfaceConnected (withX32, "ASIO", "X-USB ASIO Driver"));
        APP_CHECK (interfaceConnected (withX32, {}, "X-USB ASIO Driver"));
        APP_CHECK (interfaceConnected (win, "ASIO", "USB Audio ASIO Driver"));    // nothing to go by: tried, as before
        APP_CHECK (interfaceConnected (win, "ASIO", "ASIO4ALL v2"));
        APP_CHECK (interfaceConnected (win, "Windows Audio", "Speakers (Realtek High Definition Audio)"));
        APP_CHECK (! interfaceConnected (win, "Windows Audio", "Speakers (X-USB Audio)") && ! interfaceConnected (win, "ASIO", "Not installed") && ! interfaceConnected (win, {}, {}));
        APP_CHECK (interfaceConnected ({ "CoreAudio|Scarlett Solo USB" }, "CoreAudio", "Scarlett Solo USB") && ! interfaceConnected ({ "CoreAudio|Scarlett Solo USB" }, "CoreAudio", "X-USB"));

        // what is worth offering when it's plugged in
        APP_CHECK (worthOffering ("Scarlett 2i2 USB", 2, {}) && worthOffering ("X-USB", 32, { "HX Stomp" }) && worthOffering ("X-USB ASIO Driver", -1, {}));
        APP_CHECK (! worthOffering ("HX Stomp", 2, {}) && ! worthOffering ("Line 6 Helix", 8, {}) && ! worthOffering ("Speakers (2- HX Stomp XL)", 2, {}) && ! worthOffering ("HELIX Floor", 8, {}));
        APP_CHECK (! worthOffering ("USB Microphone", 0, {}) && ! worthOffering ("Mono thing", 1, {}) && ! worthOffering ({}, 2, {}));
        APP_CHECK (! worthOffering ("POD Go", 4, { "POD Go" }) && ! worthOffering ("POD Go", 4, { "2- POD Go" }) && ! worthOffering ("Speakers (POD Go)", 4, { "POD Go" }));
        APP_CHECK (worthOffering ("Scarlett 2i2 USB", 2, { "POD Go", "", "DoReMiDi" }));
        APP_CHECK (worthOffering ("Phoenix Audio", 2, {}));                       // ("hx" inside a word isn't an HX)
        {
            ShowSet withMidi;
            SetTrack helix; helix.kind = SetTrack::Kind::Midi; helix.midiDevice = "Quad Cortex";
            SetTrack audio; audio.midiDevice = "ignored";
            withMidi.tracks = { helix, audio, helix };
            APP_CHECK (midiDevicesOf (withMidi) == juce::StringArray ("Quad Cortex"));
            APP_CHECK (! worthOffering ("Quad Cortex", 8, midiDevicesOf (withMidi)));
        }

        // picking a place: what happens to the interface
        APP_CHECK (placeSwitch ({}, "Scarlett", false, false) == PlaceSwitch::RoutingOnly && placeSwitch ({}, "Scarlett", false, true) == PlaceSwitch::RoutingOnly);
        APP_CHECK (placeSwitch ("Scarlett", "Scarlett", true, true) == PlaceSwitch::RoutingOnly);
        APP_CHECK (placeSwitch ("X-USB", "Scarlett", true, false) == PlaceSwitch::OpenNow);
        APP_CHECK (placeSwitch ("X-USB", "Scarlett", true, true) == PlaceSwitch::Ask);
        APP_CHECK (placeSwitch ("X-USB", "Scarlett", false, false) == PlaceSwitch::Away && placeSwitch ("X-USB", "Scarlett", false, true) == PlaceSwitch::Away);
        APP_CHECK (placeSwitch ("X-USB", {}, true, false) == PlaceSwitch::OpenNow);
        APP_CHECK (placeAwayLine ("X-USB", "Scarlett") == "\"X-USB\" isn't connected: playing on \"Scarlett\" for now; Hedron switches when it's plugged in");
        APP_CHECK (placeAwayLine ("X-USB", "X-USB").isEmpty() && placeAwayLine ({}, "Scarlett").isEmpty() && placeAwayLine ("X-USB", {}).contains ("no sound for now"));
    }

    {   // a new song with its own tempo, roles the user confirmed, its count-in; more files for it; a MIDI track
        ShowSet set = emptySet();
        std::vector<NewFile> files { { juce::File ("/m/Nachtfalter.wav"), 100.0 }, { juce::File ("/m/Nachtfalter click.wav"), 100.0 }, { juce::File ("/m/NF_gtr_bus.wav"), 90.0 } };
        std::vector<bool> unsure;
        guessRoles (files, unsure);
        APP_CHECK (files[1].role == Role::Click && ! unsure[1] && unsure[0] && unsure[2]);   // two files with no telling name: look at both
        files[2].role = Role::Samples;
        files[2].roleGiven = true;
        guessRoles (files, unsure);
        APP_CHECK (! unsure[0] && ! unsure[2] && files[2].role == Role::Samples);            // one left: that's the backing track
        bool sure = false;
        APP_CHECK (guessRole ("Blutmond backing", &sure) == Role::Song && sure);
        APP_CHECK (guessRole ("Blutmond", &sure) == Role::Song && ! sure);
        APP_CHECK (guessRole ("Track", &sure) == Role::Song && ! sure);   // REAPER's name for a track nobody named
        APP_CHECK (guessRole ("Blutmond original", &sure) == Role::Original && sure && guessRole ("Blutmond (master)") == Role::Original);
        APP_CHECK (isUnnamedTrack ("Track") && isUnnamedTrack ("track 3") && isUnnamedTrack ("") && isUnnamedTrack ("Spur 2") && isUnnamedTrack ("Audio 1"));
        APP_CHECK (! isUnnamedTrack ("Track backing") && ! isUnnamedTrack ("Tracks") && ! isUnnamedTrack ("Audio 1b") && ! isUnnamedTrack ("Samples"));

        NewSong how { 150.0, 3, 4, 2 };
        const double first = addSong (set, "Nachtfalter", files, 4.0, &how);
        auto songs = songsOf (set);
        APP_CHECK (nearly (first, 0.0) && songs.size() == 1);
        // 150 bpm 3/4: a bar is 1.2 s, two bars of count-in
        APP_CHECK (nearly (songSoundStart (set, songs[0]), 2.4) && nearly (songs[0].end, 102.4));
        APP_CHECK (nearly (set.tempo.bpmAt (1.0), 150.0));
        APP_CHECK (set.tracks.size() == 4 && juce::String (set.tracks[1].name) == "Backing track" && set.tracks[3].role == Role::Samples);
        APP_CHECK (set.findOptions (1) != nullptr && set.findOptions (1)->countInBars == 2 && ! set.findOptions (1)->goOn);
        auto t = songTempo (set, 0);
        APP_CHECK (nearly (t.bpm, 150.0) && t.num == 3 && t.den == 4 && t.changes.empty() && nearly (t.countIn, 2.0));

        // a second song at another tempo: the first keeps its own
        NewSong slow { 90.0, 4, 4, 1 };
        const double second = addSong (set, "Banshee", { { juce::File ("/m/Banshee.wav"), 60.0 } }, 4.0, &slow);
        songs = songsOf (set);
        APP_CHECK (nearly (second, 106.4) && nearly (set.tempo.bpmAt (50.0), 150.0) && nearly (set.tempo.bpmAt (second + 1.0), 90.0));
        APP_CHECK (nearly (songSoundStart (set, songs[1]), second + 4.0 * 60.0 / 90.0));
        APP_CHECK (barBeatText (set.tempo, songs[1].start, songSoundStart (set, songs[1])) == "Bar 2, beat 1");

        // the first song's tempo corrected to 120: its count-in is still two bars (now 3 s), its sound and the next
        // song move by the difference, the next song keeps its tempo and its bars
        t.bpm = 120.0;
        const double delta = setSongTempo (set, 0, t);
        songs = songsOf (set);
        APP_CHECK (nearly (delta, 0.6) && nearly (songSoundStart (set, songs[0]), 3.0) && nearly (songs[0].start, 0.0) && nearly (songs[0].end, 103.0));
        APP_CHECK (nearly (songs[1].start, second + 0.6) && nearly (set.tempo.bpmAt (songs[1].start + 1.0), 90.0) && nearly (set.tempo.bpmAt (50.0), 120.0));
        APP_CHECK (barBeatText (set.tempo, songs[1].start, songSoundStart (set, songs[1])) == "Bar 2, beat 1");
        APP_CHECK (nearly (songTempo (set, 0).countIn, 2.0) && nearly (songTempo (set, 1).countIn, 1.0));

        // four bars of count-in, and a tempo change at bar 9 of the song (after the count-in: bar 5 of the sound)
        t = songTempo (set, 0);
        t.changes.push_back ({ songQnAt (set, 0, 9, 1.0), 60.0, 4, 4 });
        setSongTempo (set, 0, t, 4);
        songs = songsOf (set);
        t = songTempo (set, 0);
        APP_CHECK (nearly (t.countIn, 4.0) && nearly (songSoundStart (set, songs[0]), 6.0) && set.findOptions (1)->countInBars == 4);
        // (the change went along with the sound: it was at bar 9 with two bars of count-in, so bar 11 now)
        APP_CHECK (t.changes.size() == 1 && t.changes[0].bar == 11 && nearly (t.changes[0].beat, 1.0) && nearly (t.changes[0].bpm, 60.0));
        APP_CHECK (nearly (set.tempo.bpmAt (songs[0].start + 1.5 * 10 + 1.0), 60.0) && nearly (set.tempo.bpmAt (songs[0].start + 1.5 * 10 - 1.0), 120.0));
        APP_CHECK (nearly (set.tempo.bpmAt (songs[1].start + 1.0), 90.0));
        // setting it to what it is changes nothing
        const auto before = setToText (set);
        APP_CHECK (std::abs (setSongTempo (set, 0, songTempo (set, 0))) < 1.0e-9);
        APP_CHECK (std::abs (setSongTempo (set, 1, songTempo (set, 1))) < 1.0e-9);
        songs = songsOf (set);
        APP_CHECK (nearly (songSoundStart (set, songs[0]), 6.0) && nearly (set.tempo.bpmAt (songs[1].start + 1.0), 90.0) && songTempo (set, 0).changes.size() == 1);
        // the change taken out again
        t = songTempo (set, 0);
        t.changes.clear();
        setSongTempo (set, 0, t);
        APP_CHECK (nearly (set.tempo.bpmAt (songsOf (set)[0].end - 1.0), 120.0));

        // A recorded click and a spoken count that lie in the count-in lead up to the song's first beat: they go with
        // its sound when the count-in changes (they stayed, and the count ended bars before the song began), and so
        // does a guide that opens the song from before its region. A MIDI change at the song's start stays.
        {
            ShowSet rec;
            auto region = [] (double a, double b, const char* name, int number) { TimelineMarker m; m.region = true; m.time = a; m.end = b; m.name = name; m.number = number; return m; };
            rec.markers.push_back (region (0.0, 60.0, "One", 1));
            rec.markers.push_back (region (60.0, 120.0, "Two", 2));
            auto clipOn = [&rec] (Role role, const char* name, double at, double length)
            {
                SetTrack tr;
                tr.name = name; tr.role = role;
                AudioClip c; c.file = juce::String (name) + ".wav"; c.position = at; c.length = length;
                tr.clips.push_back (c);
                rec.tracks.push_back (tr);
            };
            clipOn (Role::Song, "Two backing", 64.0, 50.0);           // 120 bpm 4/4: two bars of count-in
            clipOn (Role::Click, "Two click", 60.0, 54.0);            // a click file from the region's start right through
            clipOn (Role::Cues, "Two count", 62.0, 2.0);              // "one, two, three, four" in the bar before the song
            clipOn (Role::Cues, "Two guide", 58.0, 3.9);              // "Two!", from 2 s before the region
            clipOn (Role::Cues, "One outro", 50.0, 2.0);              // the song before's: stays
            SetTrack helix;
            helix.kind = SetTrack::Kind::Midi;
            TimelineItem patch;
            patch.start = 59.9998; patch.end = 61.0;
            patch.ccs.push_back ({ 59.9998, 5, 0, 0xC0 });
            helix.midiItems.push_back (patch);
            rec.tracks.push_back (helix);
            auto tempoTwo = songTempo (rec, 1);
            APP_CHECK (nearly (tempoTwo.countIn, 2.0));
            const double by = setSongTempo (rec, 1, tempoTwo, 4);
            APP_CHECK (nearly (by, 4.0));
            auto at = [&rec] (size_t track) { return rec.tracks[track].clips[0].position; };
            APP_CHECK (nearly (at (0), 68.0) && nearly (at (1), 64.0) && nearly (at (2), 66.0) && nearly (at (3), 62.0) && nearly (at (4), 50.0));
            APP_CHECK (nearly (rec.tracks[5].midiItems[0].ccs[0].time, 59.9998) && nearly (songsOf (rec)[1].start, 60.0));
            // ... and back: everything where it was
            APP_CHECK (nearly (setSongTempo (rec, 1, songTempo (rec, 1), 2), -4.0));
            APP_CHECK (nearly (at (0), 64.0) && nearly (at (1), 60.0) && nearly (at (2), 62.0) && nearly (at (3), 58.0) && nearly (at (4), 50.0));
        }

        // a file more for the first song: on its role's track, where the song's sound starts; a file onto a track
        addFilesToSong (set, 0, { { juce::File ("/m/Nachtfalter guide.wav"), 50.0 } });
        bool placed = false;
        for (const auto& tr : set.tracks)
            if (tr.role == Role::Cues) for (const auto& c : tr.clips) placed = placed || nearly (c.position, 6.0);
        APP_CHECK (placed);
        const auto clipsBefore = set.tracks[1].clips.size();
        APP_CHECK (addFileToTrack (set, 1, 1, { juce::File ("/m/extra.wav"), 10.0 }) && set.tracks[1].clips.size() == clipsBefore + 1);
        APP_CHECK (! addFileToTrack (set, 0, 1, { juce::File ("/m/extra.wav"), 10.0 }));   // Hedron's own track takes no audio
        const int midi = addMidiTrack (set, "Helix Jan");
        APP_CHECK (set.tracks[(size_t) midi].kind == SetTrack::Kind::Midi && set.tracks[(size_t) midi].name == "Helix Jan");
        APP_CHECK (set.tracks[(size_t) addMidiTrack (set, "Helix Jan")].name == "Helix Jan 2");
        // a Helix's changes go out 67 ms early from the start; another device's on time
        APP_CHECK (nearly (set.tracks[(size_t) midi].playOffset, -0.067));
        APP_CHECK (set.tracks[(size_t) addMidiTrack (set, "Amp")].playOffset == 0.0);
        APP_CHECK (midiTimingText (67) == "67 ms early" && midiTimingText (-20) == "20 ms late" && midiTimingText (0) == "On time");
        // a sold build's release notes: the download page from "Get it:", what's new without HTML, Get it or Commit
        {
            const juce::String body = "- Lights: the Enttec DMX USB Pro\n- About Hedron\n\nGet it: https://shop.example/hedron\n\nCommit: abc123\n\n"
                                      "<img src=\"x.png\" alt=\"ASIO Compatible\">\n\nASIO is a registered trademark of Steinberg Media Technologies GmbH.";
            APP_CHECK (releasenotes::getItUrl (body) == "https://shop.example/hedron");
            const auto news = releasenotes::whatsNew (body);
            APP_CHECK (news.startsWith ("- Lights: the Enttec") && news.contains ("ASIO is a registered") && ! news.contains ("Get it")
                       && ! news.contains ("Commit") && ! news.contains ("<img"));
            APP_CHECK (releasenotes::getItUrl ("- Fixes\nCommit: abc") .isEmpty() && releasenotes::getItUrl ("Get it: ftp://x").isEmpty());
        }
        // the demo (Try the demo): the set built into Hedron, its two songs and their light show; its audio comes
        // from where the app hands it over (setDemoMedia), and a demo the user saved isn't written over
        {
            ShowSet demo;
            juce::String error;
            APP_CHECK (demoSetText().isNotEmpty() && setFromText (demoSetText(), juce::File ("/demo/Hedron demo.hedronset"), demo, error));
            {   // every part change in the demo names its own song, and the file is right as it is (nothing to repair)
                int song = 0;
                for (const auto& item : demo.tracks[(size_t) demo.hedronTrack()].midiItems)
                {
                    for (const auto& cc : item.ccs)
                    {
                        if (cc.status == 0xC0) APP_CHECK (cc.number == song);
                        if (cc.status == 0xB0 && cc.number == 23) APP_CHECK (cc.value == song);
                    }
                    ++song;
                }
                APP_CHECK (song == 2);
                auto root = juce::JSON::parse (demoSetText());
                bool right = true;
                for (auto& t : *root.getProperty ("tracks", {}).getArray())
                    if (auto* items = t.getProperty ("midiItems", {}).getArray())
                        for (int i = 0; i < items->size(); ++i)
                            if (auto* ccs = (*items)[i].getProperty ("ccs", {}).getArray())
                                for (int k = 0; k + 3 < ccs->size(); k += 4) right = right && ((int) (*ccs)[k + 3] != 0xC0 || (int) (*ccs)[k + 1] == i);
                APP_CHECK (right);
            }
            const auto songs = songsOf (demo);
            APP_CHECK (songs.size() == 2 && songs[0].name == "Whispers in the Void" && songs[1].name == "MAGA Quark");
            bool relative = true;
            int clips = 0;
            for (const auto& t : demo.tracks) for (const auto& c : t.clips) { relative = relative && c.file.startsWith ("Media/"); ++clips; }
            APP_CHECK (relative && clips == 2 && demo.show.contains ("Whispers in the Void") && demo.show.contains ("MAGA Quark"));
            bool noDevices = true;
            for (const auto& t : demo.tracks) noDevices = noDevices && t.kind != SetTrack::Kind::Midi;
            APP_CHECK (noDevices);

            const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Hedron demo test");
            folder.deleteRecursively();
            setDemoMedia ({});
            APP_CHECK (prepareDemo (folder, error) == juce::File() && error.contains ("isn't in this build"));
            setDemoMedia ([] (const juce::String& name, juce::MemoryBlock& data)
            {
                for (int i = 0; i < DemoData::namedResourceListSize; ++i)
                    if (name == DemoData::originalFilenames[i])
                    {
                        int size = 0;
                        if (const auto* bytes = DemoData::getNamedResource (DemoData::namedResourceList[i], size)) { data.replaceAll (bytes, (size_t) size); return true; }
                    }
                return false;
            });
            error.clear();
            const auto file = prepareDemo (folder, error);
            APP_CHECK (file.existsAsFile() && error.isEmpty() && folder.getChildFile ("Media/MAGA Quark.mp3").getSize() > 1000000
                       && folder.getChildFile ("Media/Whispers in the Void.mp3").getSize() > 1000000);
            file.replaceWithText ("changed");
            APP_CHECK (prepareDemo (folder, error) == file && file.loadFileAsString() == "changed");
            folder.deleteRecursively();
        }
        // the About box: the build, and Steinberg's ASIO notice word for word (its licence asks for it)
        APP_CHECK (aboutText (34).startsWith ("Build 34") && aboutText (0).startsWith ("A build made on this computer"));
        APP_CHECK (aboutText (34).contains ("GNU Affero General Public License") && aboutText (34).contains (kSourceUrl));
        APP_CHECK (aboutText (34).contains ("ASIO is a registered trademark of Steinberg Media Technologies GmbH.")
                   && aboutText (34).contains ("ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries."));
        const auto steps = midiTimingSteps (45);
        APP_CHECK (std::count (steps.begin(), steps.end(), 45) == 1 && std::is_sorted (steps.begin(), steps.end(), std::greater<int>()));
        APP_CHECK (midiTimingSteps (67).size() == midiTimingSteps (0).size());
        juce::ignoreUnused (before);
    }

    {   // the tempo from a click track, and from taps
        std::vector<float> click ((size_t) (22050 * 20), 0.0f);
        const double bpm = 142.0, rate = 22050.0;
        for (double t = 0.3; t < 19.5; t += 60.0 / bpm)
            for (int i = 0; i < 200; ++i) click[(size_t) (t * rate) + (size_t) i] = 0.8f * std::sin ((float) i * 0.6f) * (1.0f - (float) i / 200.0f);
        APP_CHECK (nearly (tempoFromClicks (click, rate), 142.0));
        APP_CHECK (tempoFromClicks (std::vector<float> ((size_t) 22050 * 5, 0.0f), rate) == 0.0);
        APP_CHECK (std::abs (tempoFromTaps ({ 10.0, 10.5, 11.0, 11.5 }) - 120.0) < 0.01);
        APP_CHECK (std::abs (tempoFromTaps ({ 1.0, 1.4, 9.0, 9.6, 10.2 }) - 100.0) < 0.01);   // after a pause: the new run only
        APP_CHECK (tempoFromTaps ({ 3.0 }) == 0.0 && tempoFromTaps ({}) == 0.0);
    }

    {   // the glowing text's halos: a clock that ticks for an hour (a new text every second) never makes the labels
        // that are on screen lose theirs (blurring them all again was a 50 ms stall of the window every two minutes)
        sl::ui::GlowCache cache;
        const juce::Font font (juce::FontOptions (15.0f));
        const juce::Rectangle<int> box (0, 0, 80, 20);
        auto label = [&] (int i) { return cache.halo ("Label " + juce::String (i), font, box, juce::Justification::centredLeft, juce::Colours::orange, 1, 4); };
        std::vector<juce::Image> first;
        for (int i = 0; i < 60; ++i) first.push_back (label (i));
        bool kept = true;
        int most = 0;
        for (int second = 0; second < 3600; ++second)
        {
            cache.halo (juce::String (second / 60) + ":" + juce::String (second % 60).paddedLeft ('0', 2), font, box, juce::Justification::centred, juce::Colours::orange, 1, 4);
            for (int i = 0; i < 60; ++i) kept = kept && label (i).getPixelData() == first[(size_t) i].getPixelData();   // drawn again: the same picture
            most = std::max (most, cache.size());
        }
        APP_CHECK (kept);
        APP_CHECK (most <= sl::ui::GlowCache::kMost);
        // a text that comes back after a long time is simply made again
        APP_CHECK (cache.halo ("0:00", font, box, juce::Justification::centred, juce::Colours::orange, 1, 4).isValid());
    }
}


// Each song's own level per track, and Match loudness: a quiet demo next to a mastered song
static void runSongLevelTests (int& failures)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Hedron song levels test");
    dir.deleteRecursively();
    dir.createDirectory();
    // a stereo 1 kHz sine: BS.1770 reads it as its level in dBFS (0 dBFS on both channels = 0 LUFS)
    auto tone = [&dir] (const juce::String& name, float amplitude, double seconds)
    {
        const auto f = dir.getChildFile (name);
        const int n = (int) (seconds * 48000.0);
        std::vector<float> d ((size_t) n);
        for (int i = 0; i < n; ++i) d[(size_t) i] = amplitude * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 48000.0);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
        if (auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24)))
        {
            const float* ch[] = { d.data(), d.data() };
            w->writeFromFloatArrays (ch, 2, n);
        }
        return f;
    };
    auto set = emptySet();
    set.file = dir.getChildFile ("Set.hedronset");
    SetTrack backing, click;
    backing.name = "Backing track"; backing.role = Role::Song;
    click.name = "Click"; click.role = Role::Click;
    const auto demo = tone ("Demo.wav", 0.1f, 6.0), master = tone ("Master.wav", 0.5f, 6.0), tick = tone ("Click.wav", 0.3f, 6.0);
    const double starts[] = { 0.0, 10.0 };
    const juce::File files[] = { demo, master };
    for (int i = 0; i < 2; ++i)
    {
        TimelineMarker r;
        r.region = true; r.number = i + 1; r.time = starts[i]; r.end = starts[i] + 8.0; r.name = i == 0 ? "Demo" : "Master";
        set.markers.push_back (r);
        AudioClip c;
        c.file = files[i].getFileName(); c.position = starts[i] + 1.0; c.length = 6.0;
        backing.clips.push_back (c);
        AudioClip k = c;
        k.file = "Click.wav";
        click.clips.push_back (k);
    }
    // a second clip of the demo on the backing track, set apart (half as loud)
    AudioClip extra;
    extra.file = "Demo.wav"; extra.position = 4.0; extra.length = 1.0; extra.gain = 0.5f;
    backing.clips.insert (backing.clips.begin() + 1, extra);
    set.tracks.push_back (backing);
    set.tracks.push_back (click);
    (void) tick;

    const auto levels = songTrackLevels (set, 0);
    APP_CHECK (levels.size() == 2 && levels[0].track == 1 && levels[0].clips == 2 && std::abs (levels[0].gain - 1.0f) < 1.0e-6f && levels[1].track == 2);
    // the measured loudness: about the sine's level
    const double quiet = songLoudness (set, 0), loud = songLoudness (set, 1);
    APP_CHECK (std::abs (quiet - (-20.0)) < 0.7 && std::abs (loud - (-6.0)) < 0.7);
    if (std::abs (quiet - (-20.0)) >= 0.7 || std::abs (loud - (-6.0)) >= 0.7) std::printf ("  song loudness: %.2f and %.2f LUFS\n", quiet, loud);
    {   // a looped clip that starts at its file's very end (as REAPER items often do) is the whole file from its start
        auto s = set;
        s.tracks[1].clips = { s.tracks[1].clips[0] };
        s.tracks[1].clips[0].offset = 5.99;
        APP_CHECK (std::abs (songLoudness (s, 0) - quiet) > 3.0);                  // (not looped: nothing there to play)
        s.tracks[1].clips[0].loop = true;
        APP_CHECK (std::abs (songLoudness (s, 0) - quiet) < 0.7);
    }
    // a song's level on a track: its clips there together (the one set apart stays apart), nothing of the other song
    {
        auto s = set;
        APP_CHECK (setSongTrackLevel (s, 0, 1, 2.0f));
        APP_CHECK (std::abs (s.tracks[1].clips[0].gain - 2.0f) < 1.0e-5f && std::abs (s.tracks[1].clips[1].gain - 1.0f) < 1.0e-5f
                   && std::abs (s.tracks[1].clips[2].gain - 1.0f) < 1.0e-6f);
        APP_CHECK (std::abs (songLoudness (s, 0) - (quiet + 6.02)) < 0.3);
        APP_CHECK (! setSongTrackLevel (s, 0, 0, 1.0f));   // Hedron's track: no clips
    }
    // Match loudness: the demo comes up to the master, at most +12 dB; the click keeps its level
    APP_CHECK (std::abs (targetLoudness ({ loud }) - loud) < 1.0e-9 && std::abs (targetLoudness ({}) - (-14.0)) < 1.0e-9);
    APP_CHECK (std::abs (targetLoudness ({ -10.0, -std::numeric_limits<double>::infinity(), -14.0, -12.0 }) - (-12.0)) < 1.0e-9);
    {
        auto s = set;
        const double made = changeSongLoudness (s, 0, loudnessChange (quiet, loud));
        APP_CHECK (std::abs (made - 12.0) < 0.05 && std::abs (s.tracks[1].clips[0].gain - kMaxSongGain) < 1.0e-3f);
        APP_CHECK (std::abs (s.tracks[2].clips[0].gain - 1.0f) < 1.0e-6f && std::abs (s.tracks[1].clips[2].gain - 1.0f) < 1.0e-6f);
        auto t = set;
        APP_CHECK (std::abs (changeSongLoudness (t, 1, -6.0) - (-6.0)) < 1.0e-9 && std::abs (songLoudness (t, 1) - (loud - 6.0)) < 0.3);
    }
    APP_CHECK (loudnessChange (-std::numeric_limits<double>::infinity(), -14.0) == 0.0);
    dir.deleteRecursively();
}

// The Timeline's spectrograms: a tone lands in its own band, silence is nothing, the far view keeps the loudest
static void runSpectrumTests (int& failures)
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-spectrum-test");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto f = dir.getChildFile ("Tone.wav");
    {   // a second of silence, a second of 1 kHz at half scale, a second of silence (stereo)
        juce::AudioBuffer<float> buffer (2, 3 * 48000);
        buffer.clear();
        for (int i = 0; i < 48000; ++i)
            for (int c = 0; c < 2; ++c) buffer.setSample (c, 48000 + i, 0.5f * std::sin ((float) (juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0)));
        juce::WavAudioFormat wav;
        if (auto out = std::unique_ptr<juce::OutputStream> (f.createOutputStream()))
            if (auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (2).withBitsPerSample (24)))
                writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }
    sl::AudioSpectrum s;
    APP_CHECK (sl::makeAudioSpectrum (f, s) && s.columns == 150 && std::abs (s.secondsPerColumn - 0.02) < 1.0e-9 && s.coarseColumns == 19);
    if (s.columns == 150)
    {
        const int tone = sl::AudioSpectrum::bandOf (1000.0);
        int loudest = 0;
        for (int b = 1; b < sl::AudioSpectrum::bands; ++b) if (s.at (75, b) > s.at (75, loudest)) loudest = b;
        APP_CHECK (std::abs (loudest - tone) <= 1);
        // half scale is -6 dB: 255 * (1 - 6 / 84)
        APP_CHECK (std::abs ((int) s.at (75, loudest) - 237) <= 6);
        APP_CHECK (s.at (75, sl::AudioSpectrum::bandOf (100.0)) < 40 && s.at (75, sl::AudioSpectrum::bandOf (8000.0)) < 40);
        for (int b = 0; b < sl::AudioSpectrum::bands; ++b) APP_CHECK (s.at (20, b) == 0);
        // from close and from far; nothing outside the file
        APP_CHECK (s.loudestBetween (1.5, 1.51, loudest) == s.at (75, loudest) && s.loudestBetween (0.0, 3.0, loudest) >= s.at (75, loudest));
        APP_CHECK (s.loudestBetween (0.0, 0.5, loudest) == 0 && s.loudestBetween (5.0, 9.0, loudest) == 0 && s.loudestBetween (-2.0, -1.0, loudest) == 0);
    }
    {   // a looped clip's waveform and spectrogram: the file again after its end (the tone is at 1 to 2 s of 3)
        sl::AudioOverview ov;
        APP_CHECK (sl::makeAudioOverview (f, ov));
        APP_CHECK (ov.peakBetween (4.4, 4.6) == 0.0f && ov.peakBetween (4.4, 4.6, true) > 0.45f && ov.peakBetween (2.99, 3.5, true) == 0.0f);
        APP_CHECK (ov.peakBetween (2.5, 4.5, true) > 0.45f && ov.peakBetween (0.0, 100.0, true) > 0.45f && ov.peakBetween (-1.6, -1.4, true) > 0.45f);
        const int tone = sl::AudioSpectrum::bandOf (1000.0);
        APP_CHECK (s.loudestBetween (4.4, 4.6, tone) == 0 && s.loudestBetween (4.4, 4.6, tone, true) > 150 && s.loudestBetween (5.2, 5.8, tone, true) == 0);
    }
    APP_CHECK (sl::AudioSpectrum::bandOf (1.0) == 0 && sl::AudioSpectrum::bandOf (90000.0) == sl::AudioSpectrum::bands - 1);
    sl::AudioSpectrum none;
    APP_CHECK (! sl::makeAudioSpectrum (dir.getChildFile ("missing.wav"), none) && ! sl::makeAudioSpectrum (f, none, [] { return true; }));
    dir.deleteRecursively();
}
