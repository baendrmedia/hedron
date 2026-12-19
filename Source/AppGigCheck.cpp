// Part of the app's logic (AppLogic.h): the gig check.

#include "AppLogic.h"
#include "AudioOverview.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace sl::app
{

//==============================================================================
std::vector<GigItem> gigCheck (const ShowSet& set, const OutputLayout& layout, const OutputNames& names, const GigInput& in)
{
    using L = GigItem::Level;
    std::vector<GigItem> out;
    const auto exists = in.exists ? in.exists : [] (const juce::File& f) { return f.existsAsFile(); };

    // the interface
    if (! in.deviceOpen)
        out.push_back ({ L::Problem, in.deviceError.isNotEmpty() ? "The audio interface doesn't start: " + in.deviceError
                                                                 : juce::String ("No audio interface is open."),
                         in.wantedDevice.isNotEmpty() ? "Is \"" + in.wantedDevice + "\" plugged in and switched on? Hedron opens it by itself when it's there. Or choose another interface in Setup."
                                                      : juce::String ("Open Setup and choose your interface (is it plugged in and switched on?)."),
                         GigItem::Pick::Setup });
    else if (in.wantedDevice.isNotEmpty() && in.wantedDevice != in.deviceName)
        out.push_back ({ L::Problem, "Your interface \"" + in.wantedDevice + "\" isn't connected: the sound comes out of \"" + in.deviceName + "\" for now.",
                         "Plug it in and switch it on: Hedron goes back to it by itself. Playing somewhere else today? Pick the place.",
                         GigItem::Pick::Place });
    else
        out.push_back ({ L::Ok, "Audio interface: " + in.deviceName + ", " + juce::String (in.numOutputs) + (in.numOutputs == 1 ? " output." : " outputs."), {} });
    // the place's own interface isn't the one in use (it wasn't there when the place was picked, or it went away)
    if (in.deviceOpen && in.placeChosen && in.placeInterface.isNotEmpty() && in.placeInterface != in.deviceName && in.placeInterface != in.wantedDevice)
        out.push_back ({ L::Advice, "\"" + layout.name + "\": " + placeAwayLine (in.placeInterface, in.deviceName) + ".",
                         "Plug it in and switch it on (Hedron opens it while the set stands still), or pick the place you're in.", GigItem::Pick::Place });

    // songs and files
    const auto songs = songsOf (set);
    if (songs.empty())
        out.push_back ({ L::Advice, "The set has no songs yet.", "Open your REAPER set, or make a new song from audio files (Set tab)." });

    // (a song that's left out tonight isn't played: its missing files are no problem today)
    auto missing = missingFiles (set, exists);
    juce::StringArray leftOut;
    for (const auto& sg : songs) if (notTonight (set, sg)) leftOut.add (sg.name);
    if (! leftOut.isEmpty())
    {
        missing.erase (std::remove_if (missing.begin(), missing.end(), [&] (const MissingFile& m)
        {
            if (m.track < 0) return false;
            const int song = songOwning (songs, set.tracks[(size_t) m.track].clips[(size_t) m.clip].position);
            return song >= 0 && notTonight (set, songs[(size_t) song]);
        }), missing.end());
        out.push_back ({ L::Ok, "Left out tonight: " + leftOut.joinIntoString (", ") + ".", {} });
    }
    if (! missing.empty())
    {
        juce::StringArray filesMissing;
        for (const auto& m : missing)
            filesMissing.addIfNotAlreadyThere (m.path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false));
        juce::String list;
        for (int i = 0; i < juce::jmin (4, filesMissing.size()); ++i) list << (i > 0 ? ", " : "") << filesMissing[i];
        if (filesMissing.size() > 4) list << " and " << (filesMissing.size() - 4) << " more";
        out.push_back ({ L::Problem, juce::String (filesMissing.size()) + (filesMissing.size() == 1 ? " audio file is missing: " : " audio files are missing: ") + list + ".",
                         juce::String ("Press Find missing files... and show Hedron the folder ") + (filesMissing.size() == 1 ? "it's in." : "they're in."),
                         GigItem::Pick::FindFiles });
    }
    else if (! songs.empty())
        out.push_back ({ L::Ok, "All audio files are there.", {} });
    for (const auto& o : offSpeedSongs (set))
    {
        if (! juce::isPositiveAndBelow (o.song, (int) songs.size()) || notTonight (set, songs[(size_t) o.song])) continue;
        const bool slower = o.slowest < 1.0;
        out.push_back ({ L::Advice, "\"" + songs[(size_t) o.song].name + "\": its audio plays a hair " + (slower ? "slower" : "faster") + " than recorded ("
                                        + offSpeedText (o) + "), so it drifts from the click: " + juce::String (o.drift, 2) + " s by its end.",
                         "Usually by accident in REAPER (items that follow the beats get a new speed when a tempo marker changes). Recorded to this tempo? "
                         "Right-click its audio on the Timeline (Show) and pick Normal speed." });
    }
    if (in.loading)
        out.push_back ({ L::Advice, "Still loading the songs...",
                         "You can play already. Song jumps are instant once this line is gone." });

    // where the sound goes
    if (in.deviceOpen)
    {
        std::array<bool, kRoles> used {};
        for (const auto& t : set.tracks)
        {
            if (t.kind != SetTrack::Kind::Audio || t.muted || t.clips.empty()) continue;
            if (! t.ownOutputs) { used[(size_t) t.role] = true; continue; }
            for (const auto& o : trackOutputs (set, t, layout))
                if (! outputExists (o, in.numOutputs))
                    out.push_back ({ L::Problem, "The track \"" + t.name + "\" goes to " + outputLabel (names, o.channel, o.mono) + ", but this interface has only "
                                                     + juce::String (in.numOutputs) + " outputs.",
                                     "Give the track a role instead of its own outputs, or pick an output that's there." });
        }
        if (set.metronome.on) used[(size_t) Role::Click] = true;
        if (set.cues.on) used[(size_t) Role::Cues] = true;
        if (! set.samplePads.empty()) used[(size_t) Role::Samples] = true;

        bool routesFine = true;
        for (int r = 0; r < kRoles; ++r)
        {
            if (! used[(size_t) r]) continue;
            const auto& outs = layout.outputs[(size_t) r];
            static const char* const subjects[kRoles] = { "The backing track goes", "The samples go", "The click goes", "The cues go", "Other sounds go",
                                                          "The original song goes" };
            const juce::String goes = subjects[r];
            if (outs.empty() && r == (int) Role::Original) continue;   // what it's for: it isn't played at rehearsals and gigs
            if (outs.empty())
            {
                routesFine = false;
                out.push_back ({ L::Advice, goes + " nowhere in \"" + layout.name + "\": you won't hear " + (r == (int) Role::Song || r == (int) Role::Click ? "it." : "them."),
                                 "Fine if that's what you want. If not: say where in the place.", GigItem::Pick::EditPlace });
            }
            for (const auto& o : outs)
                if (! outputExists (o, in.numOutputs))
                {
                    routesFine = false;
                    out.push_back ({ L::Problem, goes + " to " + outputLabel (names, o.channel, o.mono) + " in \"" + layout.name + "\", but this interface has only "
                                                     + juce::String (in.numOutputs) + (in.numOutputs == 1 ? " output." : " outputs."),
                                     "Pick the place you're in (Edit, next to it on the Set tab, changes what goes where).", GigItem::Pick::Place });
                }
        }
        if (! in.placeChosen)
            out.push_back ({ L::Advice, "No place picked: everything plays on outputs 1/2.",
                             "Right for headphones. In the rehearsal room or at a concert: pick the place.", GigItem::Pick::Place });
        else if (routesFine) out.push_back ({ L::Ok, "Every sound has an output (" + layout.name + ").", {} });
    }

    // MIDI devices (the Helix units)
    juce::StringArray twins;
    for (const auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Midi || t.muted || t.midiItems.empty()) continue;
        const int trackIndex = (int) (&t - set.tracks.data());
        if (t.midiDevice.isEmpty())
            out.push_back ({ L::Problem, "\"" + t.name + "\" doesn't know which device to send to: " + (t.name.containsIgnoreCase ("helix") ? "the Helix" : "the device") + " won't switch.",
                             "Pick its device here, or in the track's row on the Set tab.", GigItem::Pick::TrackDevice, trackIndex });
        else if (const int at = matchMidiDevice (in.midiOutputs, t.midiDevice); at < 0)
            out.push_back ({ L::Problem, "\"" + t.midiDevice + "\" isn't connected (MIDI track \"" + t.name + "\").",
                             "Plug it in and switch it on, or pick another device.", GigItem::Pick::TrackDevice, trackIndex });
        else
        {
            out.push_back ({ L::Ok, "MIDI track \"" + t.name + "\": " + in.midiOutputs[at] + " is connected.", {} });
            if (hasNameTwin (in.midiOutputs, at)) twins.addIfNotAlreadyThere (in.midiOutputs[at]);
        }
    }
    // two devices of the same name: only their order tells them apart
    for (const auto& name : twins)
    {
        const auto plain = name.contains (" #") ? name.upToLastOccurrenceOf (" #", false, false) : name;
        out.push_back ({ L::Advice, "Several MIDI devices are called \"" + plain + "\". Hedron tells them apart by the order the computer lists them in "
                                        "(\"" + plain + "\", \"" + plain + " #2\"); the set uses \"" + name + "\".",
                         "Check that the right one answers (Changes > Send now), and again whenever they were plugged in differently. "
                         "Giving the units different names (on the unit, or in the computer's MIDI setup) ends the guessing." });
    }

    // the sample pads' MIDI notes
    {
        bool padNotes = false;
        for (const auto& p : set.samplePads) padNotes = padNotes || (p.midiNote >= 0 && p.file.isNotEmpty());
        if (padNotes)
        {
            if (in.padInputs.isEmpty())
                out.push_back ({ L::Advice, "Sample pads have MIDI notes, but no MIDI input is chosen for them: a note won't fire them.",
                                 "Pick the pad controller or keyboard they listen to. (Clicking a pad and its key work anyway.)", GigItem::Pick::PadInput });
            else
            {
                juce::StringArray there;
                for (const auto& name : in.padInputs)
                {
                    if (const int at = matchMidiDevice (in.midiInputs, name); at >= 0) there.add (in.midiInputs[at]);
                    else
                        out.push_back ({ L::Problem, "The sample pads' MIDI input \"" + name + "\" isn't connected.",
                                         "Plug it in, or pick another input. (Clicking a pad and its key work anyway.)", GigItem::Pick::PadInput });
                }
                if (there.size() == in.padInputs.size())
                    out.push_back ({ L::Ok, "Sample pads: MIDI notes from " + there.joinIntoString (", ") + ".", {} });
            }
        }
    }

    // the lights
    if (set.hedronTrack() < 0)
        out.push_back ({ L::Advice, "The set has no Hedron track, so no light show plays.", "Open a REAPER project with a Hedron track, or start a new set." });
    switch (in.lightsMode)
    {
        case 0:
            out.push_back ({ L::Advice, "The lights are off: no device is picked for them.", "No lights today? Leave it. Else pick the DoReMiDi box or the Open DMX cable here.",
                             GigItem::Pick::LightsDevice });
            break;
        case 1:
            if (in.lightsAppDevice.isEmpty())
                out.push_back ({ L::Problem, "No MIDI device is chosen for the lights.", "Pick the DoReMiDi box here.", GigItem::Pick::LightsDevice });
            else if (const int at = matchMidiDevice (in.midiOutputs, in.lightsAppDevice); at < 0)
                out.push_back ({ L::Problem, "The lights' box \"" + in.lightsAppDevice + "\" isn't connected.", "Plug it in: Hedron finds it by itself. Or pick another device.",
                                 GigItem::Pick::LightsDevice });
            else
            {
                out.push_back ({ L::Ok, "Lights: " + in.midiOutputs[at] + " is connected.", {} });
                if (hasNameTwin (in.midiOutputs, at))
                    out.push_back ({ L::Advice, "Several MIDI devices are called like the lights' box: \"" + in.midiOutputs[at] + "\" is the one in use, by the order the computer lists them in.",
                                     "Check that the lights answer, and again whenever the boxes were plugged in differently." });
            }
            break;
        case 2:
            if (in.lightsDevice.isEmpty())
                out.push_back ({ L::Problem, "No MIDI device is chosen for the lights.", "Pick the DoReMiDi box here.", GigItem::Pick::LightsDevice });
            else if (matchMidiDevice (in.midiOutputs, in.lightsDevice) < 0 || ! in.lightsHealthy)
                out.push_back ({ L::Problem, "The lights' box \"" + in.lightsDevice + "\" isn't connected.", "Plug it in, then pick it here again. Or pick another device.",
                                 GigItem::Pick::LightsDevice });
            else
                out.push_back ({ L::Ok, "Lights: " + in.lightsDevice + " is connected.", {} });
            break;
        case 4:
        case 5:
        {
            const juce::String what = in.lightsMode == 4 ? "Art-Net" : "sACN";
            if (! in.lightsHealthy)
                out.push_back ({ L::Problem, "The lights' " + what + " isn't going out" + (in.lightsStatus.isNotEmpty() ? ": " + in.lightsStatus : juce::String()) + ".",
                                 "Is the computer on the lights' network (cable or Wi-Fi)? Check the address, or pick another output.", GigItem::Pick::LightsDevice });
            else
            {
                out.push_back ({ L::Ok, "Lights: " + in.lightsStatus + ".", {} });
                out.push_back ({ L::Advice, what + " goes out, but Hedron can't tell whether a node or desk takes it.",
                                 "Check the universe with the venue's light tech, and that a light answers before the doors open." });
            }
            break;
        }
        case 6:
            if (! in.lightsHealthy && in.lightsStatus.contains ("doesn't answer like"))
                out.push_back ({ L::Problem, "The lights' interface doesn't answer like a DMX USB Pro.",
                                 "An Enttec Open DMX cable (or a clone) looks the same to the computer: pick Open DMX for it.", GigItem::Pick::LightsDevice });
            else if (! in.lightsHealthy)
                out.push_back ({ L::Problem, "The DMX USB Pro isn't answering.", "Plug it in, then pick it here again. Or pick another device.", GigItem::Pick::LightsDevice });
            else
            {
                out.push_back ({ L::Ok, "Lights: the DMX USB Pro is connected.", {} });
                if (in.lightsStatus.contains ("stay dark"))
                    out.push_back ({ L::Advice, "The DMX USB Pro sends DMX 1-512 only: the lights patched on universe 2 (2/...) stay dark.",
                                     "Patch them on universe 1, or use the DoReMiDi box, Art-Net or sACN for both." });
            }
            break;
        default:
            if (! in.lightsHealthy)
                out.push_back ({ L::Problem, "The DMX cable isn't answering.", "Plug it in, then pick it here again. Or pick another device.", GigItem::Pick::LightsDevice });
            else
                out.push_back ({ L::Ok, "Lights: the DMX cable is connected.", {} });
            break;
    }

    // the light rig (a set can have several: each place plays with its own)
    if (in.placeRigMissing.isNotEmpty())
        out.push_back ({ L::Advice, "\"" + layout.name + "\" plays with the light rig \"" + in.placeRigMissing + "\", which this set doesn't have: the lights play as \""
                                        + in.rigName + "\".",
                         "Pick the rig for this place on the Lights tab (Patch)." });
    else if (in.rigs > 1)
        out.push_back ({ L::Ok, "Light rig: \"" + in.rigName + "\".", {} });
    if (in.lightsMode != 0 && ! in.headsNotSetUp.isEmpty())
    {
        const int n = in.headsNotSetUp.size();
        out.push_back ({ L::Advice, (n == 1 ? "The moving head " + in.headsNotSetUp[0] + " isn't set up"
                                            : "The moving heads " + in.headsNotSetUp.joinIntoString (", ") + " aren't set up") + " yet: "
                                    + (n == 1 ? "it" : "they") + " may point somewhere else than the visualizer shows.",
                         "Lights > Calibrate > Heads: Set up, about two minutes a head, with the lights on." });
    }
    if (! in.looksForOtherRigs.isEmpty())
    {
        const int n = in.looksForOtherRigs.size(), dark = in.looksDarkHere.size();
        juce::String text = juce::String (n) + (n == 1 ? " of My looks is" : " of My looks are") + " made for another rig and kept as made there: "
                          + in.looksForOtherRigs.joinIntoString (", ") + ".";
        text << (dark == 0 ? juce::String (" Here Hedron plays its own version of " + juce::String (n == 1 ? "it." : "them."))
                           : dark == n ? juce::String (n == 1 ? " It stays dark here." : " They stay dark here.")
                                       : " Dark here: " + in.looksDarkHere.joinIntoString (", ") + "; the others are Hedron's own version.");
        out.push_back ({ L::Advice, text, "Look at them on this rig (Show tab, Library) before the gig." });
    }
    if (in.rigChanged)
        // (a line to read, not a warning: changing the lights is what a band does before a gig)
        out.push_back ({ L::Ok, "The lights of \"" + in.rigName + "\" changed since the set was opened.",
                         "Lights page, Patch: Changes says what it does to the songs (parts gone dark, lights no song uses)." });

    // the engine room
    if (in.deviceOpen)
    {
        // the rate most of the files have (the first one): a single odd file (a 24 kHz voice recording) isn't what
        // the interface should be set to, and Setup is only the answer for a rate interfaces have
        const double fileRate = in.fileRates.empty() ? 0.0 : in.fileRates.front();
        auto usual = [] (double rate)
        {
            for (double r : { 44100.0, 48000.0, 88200.0, 96000.0 }) if (std::abs (r - rate) < 1.0) return true;
            return false;
        };
        const juce::String converts = " Hedron converts while it plays: it sounds the same, the computer works a little more.";
        if (fileRate > 0.0 && std::abs (fileRate - in.sampleRate) > 1.0 && in.fileRates.size() == 1)
            out.push_back ({ usual (fileRate) ? L::Advice : L::Ok, "The interface runs at " + juce::String ((int) in.sampleRate) + " Hz, files in the set are " + juce::String ((int) fileRate) + " Hz." + converts,
                             usual (fileRate) ? "If you can, set the interface to " + juce::String ((int) fileRate) + " Hz (Setup, step 1, More settings)." : juce::String() });
        else if (fileRate > 0.0 && std::abs (fileRate - in.sampleRate) > 1.0)
        {
            // files of several rates: say so; the interface's own rate being one of them is as good as it gets
            auto sorted = in.fileRates;
            std::sort (sorted.begin(), sorted.end());
            juce::StringArray rates;
            bool deviceRateToo = false;
            double better = 0.0;
            for (double r : sorted) rates.add (juce::String ((int) r));
            for (double r : in.fileRates)
            {
                deviceRateToo = deviceRateToo || std::abs (r - in.sampleRate) < 1.0;
                if (better == 0.0 && usual (r)) better = r;
            }
            const bool nothingToDo = deviceRateToo || better == 0.0;
            out.push_back ({ nothingToDo ? L::Ok : L::Advice, "The set's files have different sample rates (" + rates.joinIntoString (", ") + " Hz), the interface runs at "
                                            + juce::String ((int) in.sampleRate) + " Hz." + converts,
                             nothingToDo ? juce::String() : "If you can, set the interface to " + juce::String ((int) better) + " Hz (Setup, step 1, More settings)." });
        }
        else
            out.push_back ({ L::Ok, "Sample rate: " + juce::String ((int) in.sampleRate) + " Hz.", {} });

        const double ms = in.sampleRate > 0.0 ? 1000.0 * in.bufferSize / in.sampleRate : 0.0;
        if (in.bufferSize < 128)
            out.push_back ({ L::Advice, "The buffer is small (" + juce::String (in.bufferSize) + " samples): the sound can crackle when the computer is busy.",
                             "For a show 256 or 512 is safe, and nobody feels the difference. Change it in Setup, step 1, More settings." });
        else if (in.bufferSize > 1024)
            out.push_back ({ L::Advice, "The buffer is large (" + juce::String (in.bufferSize) + " samples): PLAY and the sample pads answer late.",
                             "256 or 512 is a good size for a show. Change it in Setup, step 1, More settings." });
        else
            out.push_back ({ L::Ok, "Buffer: " + juce::String (in.bufferSize) + " samples (" + juce::String (ms, 1) + " ms).", {} });

        if (in.cpu > 0.5)
            out.push_back ({ L::Advice, "The computer is busy: " + juce::String (juce::roundToInt (in.cpu * 100.0)) + "% of the time it has for the sound.",
                             "Close other programs, plug in the power supply, or use a bigger buffer." });
        else if (in.dropouts > 0)
            out.push_back ({ L::Advice, juce::String (in.dropouts) + (in.dropouts == 1 ? " dropout" : " dropouts") + " since the interface started.",
                             "If it crackles: a bigger buffer (512), close other programs, power supply in." });
        else
            out.push_back ({ L::Ok, "Computer load: " + juce::String (juce::roundToInt (in.cpu * 100.0)) + "%.", {} });
    }

    if (set.cues.on && in.voicesMissing > 0)
        out.push_back ({ L::Advice, juce::String (in.voicesMissing) + (in.voicesMissing == 1 ? " spoken cue hasn't" : " spoken cues haven't") + " been made yet.",
                         "Hedron makes them by itself in a moment (Spoken cues on the Set tab says how far it is)." });

    // the light show's health, as a touring lighting designer would see it: worth knowing, never a reason not to
    // play. Last, so the songs' groups end the list: the set's line first, then each song's lines under its name
    // (one line per thing, the fix on it).
    for (const auto& line : in.health.set)
        out.push_back ({ L::Advice, line.text, line.fix });
    for (const auto& song : in.health.songs)
        for (const auto& line : song.lines)
        {
            GigItem item { L::Advice, line.text, line.fix };
            item.group = song.song;
            out.push_back (item);
        }
    return out;
}

juce::String gigPickText (GigItem::Pick p)
{
    switch (p)
    {
        case GigItem::Pick::TrackDevice:
        case GigItem::Pick::LightsDevice: return "Pick the device...";
        case GigItem::Pick::PadInput:     return "Pick the input...";
        case GigItem::Pick::Place:        return "Pick the place...";
        case GigItem::Pick::EditPlace:    return "Change the place...";
        case GigItem::Pick::Setup:        return "Open Setup";
        case GigItem::Pick::FindFiles:    return "Find missing files...";
        case GigItem::Pick::None:         break;
    }
    return {};
}

std::vector<GigItem> gigSorted (std::vector<GigItem> items)
{
    std::stable_sort (items.begin(), items.end(), [] (const GigItem& a, const GigItem& b) { return (int) a.level > (int) b.level; });
    return items;
}

bool gigAllGood (const std::vector<GigItem>& items)
{
    for (const auto& i : items) if (i.level != GigItem::Level::Ok) return false;
    return true;
}

int gigProblems (const std::vector<GigItem>& items)
{
    int n = 0;
    for (const auto& i : items) if (i.level == GigItem::Level::Problem) ++n;
    return n;
}

juce::String gigFingerprint (const std::vector<GigItem>& items)
{
    juce::String s;
    for (const auto& i : items) if (i.level == GigItem::Level::Problem) s << i.text << "\n";
    return s;
}

} // namespace sl::app
