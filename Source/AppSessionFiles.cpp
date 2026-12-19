// Part of the app's session (AppSession.h): the set's changes, opening, saving and the autosave, REAPER projects in and out, Save as's copying, adding files.

#include "FilePick.h"
#include "AppSession.h"
#include "RigChanges.h"
#include "AppAsk.h"
#include "RppExport.h"
#include "RppImport.h"
#include "HostText.h"
#include "LineUp.h"
#include "Timeline.h"
#include "SetCollect.h"
#include "SongLevels.h"
#include <thread>
#include "DemoSet.h"
#include "AppSessionThreads.h"

namespace sl::app
{

//==============================================================================
juce::String AppSession::setName() const
{
    return set().file == juce::File() ? juce::String ("New set") : set().file.getFileNameWithoutExtension();
}

juce::String AppSession::showJson (bool withState) const
{
    if (withState)
    {
        juce::MemoryBlock block;
        processor.getStateInformation (block);
        return juce::MemoryInputStream (block, false).readString();
    }
    return showTextForChanges (processor.readShow ([] (const Show& s) { return s; }));
}

bool AppSession::isDirty()
{
    if (doc.isDirty()) return true;
    if (showBaselinePending) return false;
    showChangedSeen = showJson (false) != savedShow;   // (what's on screen catches up too)
    return showChangedSeen;
}

bool AppSession::looksDirty() const
{
    return doc.isDirty() || (! showBaselinePending && showChangedSeen);
}

void AppSession::setSavedShow (juce::String text)
{
    savedShow = std::move (text);
    ++savedShowRound;
    showChangedSeen = false;
    showBaselinePending = false;
}

void AppSession::checkShowLater()
{
    if (showBaselinePending) return;
    if (dirtyCheck != nullptr) { dirtyCheckAgain = true; return; }   // (one at a time; the next starts when it's done)
    dirtyCheckAgain = false;
    // a copy under the lock here (quick), the text and the comparison on the check's own thread
    dirtyCheck = std::make_unique<DirtyCheck> (processor.readShow ([] (const Show& s) { return s; }), savedShow, savedShowRound, this);
    dirtyCheck->startThread (juce::Thread::Priority::low);
}

void AppSession::dirtyCheckDone()
{
    if (dirtyCheck == nullptr || dirtyCheck->isThreadRunning()) return;
    const bool counts = dirtyCheck->round == savedShowRound, changed = dirtyCheck->changed;
    dirtyCheck.reset();
    if (counts && changed != showChangedSeen)
    {
        showChangedSeen = changed;
        sendChangeMessage();
    }
    if (dirtyCheckAgain) checkShowLater();
}

juce::String AppSession::showChange() const
{
    if (showBaselinePending) return {};
    const auto now = showJson (false);
    if (now == savedShow) return {};
    int i = 0;
    for (auto a = now.getCharPointer(), b = savedShow.getCharPointer(); ! a.isEmpty() && ! b.isEmpty() && *a == *b; ++a, ++b) ++i;
    return "..." + savedShow.substring (juce::jmax (0, i - 70), i) + "[" + savedShow.substring (i, i + 30) + " -> " + now.substring (i, i + 30) + "]";
}

ShowSet AppSession::withShow() const
{
    auto s = set();
    s.show = showJson (true);
    return s;
}

void AppSession::pushSet()
{
    // the player finds the cues' voice files in the set's cue folder, else in this one (the set's Media/Voice, or the
    // app's own folder for the voice): told first, so the set is built once with it (it rebuilds only when it changed)
    pushedVoiceFolder = voiceFolder();
    player.setVoiceFolder (pushedVoiceFolder);
    player.setSet (set());
    engine.setSet (set());
    engine.setDrums (set(), layout());
    if (engine.recorder.armed()) engine.recorder.setSet (set());
    voiceCountdown = 2;
}

void AppSession::replaceSet (ShowSet s, bool loadShow)
{
    const auto show = s.show;
    if (processor.getReaper().isApp()) processor.getReaper().stop();
    importedFrom = juce::File();
    doc.replace (std::move (s));
    if (loadShow && show.isNotEmpty())
    {
        juce::MemoryOutputStream out;
        out.writeString (show);
        processor.setStateInformation (out.getData(), (int) out.getDataSize());
    }
    player.setFirstPadNote (processor.readShow ([] (const Show& sh) { return sh.midiIn.flashFirstNote; }));
    followRig();                  // (the place's own light rig, before the "saved" state is taken)
    followTrims (true);           // (and its trims: the set's own, for a place that has none yet)
    processor.getReaper().seek (0.0);
    // before the first song (the doors are open): the between-songs look, or dark, as the set says
    processor.standStill.set (set().darkBeforeFirstSong ? StandStill::Mode::Dark : StandStill::Mode::Between);
    showBaselinePending = true;   // taken in a moment, once the setlist has followed the set's songs
    ticks = 0;
    loadingTicks = 2;             // a new set: "still reading" shows at once (after an edit only if it takes a while)
    acknowledged.clear();
    voiceFailed.clear();
    sendChangeMessage();
}

void AppSession::newSet()
{
    askToSave ([this]
    {
        lastReport.clear();
        // the light show keeps the rig, the looks and the pads, but not the last set's songs and their parts: they
        // aren't this set's (in REAPER a song may stay without its region; in the app every song is one of the set's)
        processor.editShow ([] (Show& sh) { sh.songs.clear(); });
        processor.setSongPointer (0, -1);
        replaceSet (emptySet(), false);
    });
}

void AppSession::openSet()
{
    askToSave ([this]
    {
        pickFiles (chooser, "Open a set", set().file != juce::File() ? set().file.getParentDirectory()
                                                                        : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.hedronset",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
               [this] (const juce::Array<juce::File>& picked)
        {
            if (picked.getFirst().exists()) openSetFile (picked.getFirst());   // (a set folder too)
        });
    });
}

juce::File AppSession::autosaveFile() const
{
    if (set().file != juce::File()) return juce::File (set().file.getFullPathName() + ".autosave");
    return AppSettings::voiceFolder().getSiblingFile ("Unsaved set.hedronset.autosave");
}

void AppSession::openSetFile (const juce::File& picked)
{
    // a set folder (Save as makes them): the set in it
    auto file = picked;
    if (picked.isDirectory())
    {
        file = setInFolder (picked);
        if (file == juce::File())
        {
            Boxes::say (juce::MessageBoxIconType::WarningIcon, "No set in that folder",
                                                    "\"" + picked.getFileName() + "\" has no Hedron set (.hedronset) in it.");
            return;
        }
    }
    auto load = [this, file] (const juce::File& from, bool restored)
    {
        ShowSet s;
        juce::String error;
        if (! loadSet (from, s, error))
        {
            Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't open the set", error);
            return;
        }
        s.file = file;
        lastReport.clear();
        replaceSet (std::move (s), true);
        if (restored) doc.markUnsaved();   // it still has to be saved
        settings.addRecentSet (file);
    };

    // changes that were never saved (the computer or Hedron went down)?
    const juce::File autosave (file.getFullPathName() + ".autosave");
    if (autosave.existsAsFile() && autosave.getLastModificationTime() > file.getLastModificationTime())
    {
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Changes that weren't saved")
                                          .withMessage ("Hedron kept a copy of \"" + file.getFileNameWithoutExtension() + "\" from "
                                                        + autosave.getLastModificationTime().toString (true, true, false, true)
                                                        + ", newer than the saved set. Open that copy?")
                                          .withButton ("Open the copy", 1).withButton ("Open the saved set", 0),
                                      [load, file, autosave] (int result) { load (result == 1 ? autosave : file, result == 1); });
        return;
    }
    load (file, false);
}

void AppSession::openReaperProject()
{
    askToSave ([this]
    {
        pickFiles (chooser, "Open a REAPER project", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.rpp;*.RPP",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this] (const juce::Array<juce::File>& picked)
        {
            if (picked.getFirst().existsAsFile()) importReaperFile (picked.getFirst());
        });
    });
}

namespace
{
/** A line of the REAPER import's list of what it left out, in words a musician reads: Hedron (not "the app"),
    sounds and changes (not clips and items), an effect or a volume curve said as what it does. */
juce::String importLineInWords (juce::String line)
{
    // "Track 'Click': automation (VOLENV2)" / "Track 'Samples': FX 'VST: ReaLimit (Cockos)'"
    const bool track = line.startsWith ("Track '");
    const auto name = track ? line.fromFirstOccurrenceOf ("'", false, false).upToFirstOccurrenceOf ("': ", false, false) : juce::String();
    const auto what = track ? line.fromFirstOccurrenceOf ("': ", false, false) : line;
    if (track && what.startsWith ("automation ("))
        return name + ": something changed over time in REAPER (" + (what.contains ("VOL") ? "its volume" : what.contains ("PAN") ? "its pan" : what.contains ("MUTE") ? "its mute" : "an automation curve")
               + "). In Hedron it stays as it is set.";
    if (track && what.startsWith ("FX '"))
    {
        auto fx = what.fromFirstOccurrenceOf ("'", false, false).upToLastOccurrenceOf ("'", false, false);
        if (fx.contains (": ")) fx = fx.fromFirstOccurrenceOf (": ", false, false);
        return name + ": REAPER had the effect \"" + fx + "\" on this track. Hedron plays the files as they are: it may sound louder or different.";
    }
    if (line.startsWith ("Master: FX '"))
    {
        auto fx = line.fromFirstOccurrenceOf ("'", false, false).upToLastOccurrenceOf ("'", false, false);
        if (fx.contains (": ")) fx = fx.fromFirstOccurrenceOf (": ", false, false);
        return "The master had the effect \"" + fx + "\" in REAPER. Hedron has none (its limiter only keeps the outputs from clipping).";
    }
    if (track) line = name + ": " + what;
    const char* pairs[][2] = {
        { "the app doesn't", "Hedron changes it with the speed" }, { "the app can't play", "Hedron can't play" }, { "(plays in the app)", "(it plays in Hedron)" },
        { "the app", "Hedron" }, { "clip(s)", "sound(s)" }, { "audio item(s)", "sound(s)" },
        { "MIDI item(s)", "block(s) of MIDI changes" }, { "MIDI items", "MIDI changes" }, { "MIDI event(s)", "MIDI message(s)" },
        { "click-source items", "of REAPER's own clicks" }, { "click-source item(s)", "of REAPER's own clicks" }, { "(click source, video, empty)", "(REAPER's own click, video, empty)" },
        { "item(s)", "sound(s)" }, { "Only in the count-in", "Only to count the song in" } };
    for (auto& p : pairs) line = line.replace (p[0], p[1]);
    return line;
}
}

void AppSession::importReaperFile (const juce::File& project)
{
    ShowSet s;
    RppImportReport report;
    juce::String error;
    if (! importRpp (project, s, report, error))
    {
        lastReport = "Hedron couldn't read \"" + project.getFileName() + "\": " + error;
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't open the REAPER project", error);
        sendChangeMessage();
        return;
    }

    // a set from REAPER usually has its cues recorded on a Guide track: then the app's own voice stays quiet
    bool hasGuide = false;
    for (auto& t : s.tracks)
        if (t.kind == SetTrack::Kind::Audio && guessRole (t.name) == Role::Cues && ! t.clips.empty())
        {
            hasGuide = true;
            if (! t.ownOutputs) t.role = Role::Cues;
        }
    if (hasGuide) s.cues.on = false;

    auto plural = [] (int n, const char* one, const char* many) { return juce::String (n) + " " + (n == 1 ? one : many); };
    juce::String text;
    text << "Came over from \"" << project.getFileName() << "\":\n"
         << "  " << plural (report.regions, "song (a region in REAPER)", "songs (the regions in REAPER)") << "\n"
         << "  " << plural (report.tracks, "track", "tracks") << " with " << plural (report.audioClips, "audio file", "audio files")
         << " and " << plural (report.midiItems, "block of MIDI changes", "blocks of MIDI changes") << "\n"
         << "  " << plural (report.markers, "marker", "markers") << ", " << plural (report.tempoPoints, "tempo change", "tempo changes") << "\n"
         << "  " << (report.hasShow ? "the light show from the Hedron track" : "no light show (the project has no Hedron track with a show)") << "\n";
    if (hasGuide) text << "  The Guide track has your recorded cues, so Hedron's own spoken cues are off for this set.\n";
    if (report.goOnSongs > 0)
        text << "  " << plural (report.goOnSongs, "song goes", "songs go") << " on into the next one: the project stops with stop markers, and has none after "
             << (report.goOnSongs == 1 ? "it" : "them") << " (the others wait for PLAY)\n";
    else if (report.stopMarkers > 0)
        text << "  " << plural (report.stopMarkers, "stop marker", "stop markers") << ": after each song Hedron waits for PLAY anyway\n";
    if (! report.missingFiles.empty())
    {
        text << "\nFiles the project names that aren't there (press Find missing files... on the Set tab):\n";
        for (const auto& f : report.missingFiles) text << "  " << f << "\n";
    }
    if (! report.skipped.empty())
    {
        text << "\nDone differently, or left out (Hedron plays the files as they are: listen to these at rehearsal):\n";
        for (const auto& line : report.skipped) text << "  " << importLineInWords (line) << "\n";
    }
    text << "\nThe tracks keep REAPER's names: double-click a name on the Set tab to change it. What each track is (above) decides where it plays."
         << "\nThe REAPER project isn't changed. Save the set to keep it as a Hedron set (the button under this text saves it next to the project): "
            "the audio files stay where they are, the set file is small and only points at them. Save as... makes a folder with the set "
            "and a copy of every file, to take to another computer.";
    lastReport = text;

    replaceSet (std::move (s), true);
    doc.markUnsaved();   // not saved as a set yet
    importedFrom = project;
    if (onShowReport) onShowReport();
}

juce::File AppSession::reaperExportTarget()
{
    const auto base = set().file != juce::File() ? set().file.getParentDirectory()
                                                 : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    return base.getChildFile (juce::File::createLegalFileName (setName()) + " (from Hedron).RPP");
}

bool AppSession::exportReaperProject (const juce::File& project, const juce::String& placeName, juce::String& report)
{
    RppExportOptions opt;
    opt.place = layout();
    for (const auto& l : layouts())
        if (l.name == placeName) opt.place = l;
    opt.voiceFolder = voiceFolder();
    const auto s = withShow();
    RppExportReport r;
    juce::String error;
    if (! exportRpp (s, project, opt, r, error))
    {
        report = "Hedron couldn't write the REAPER project: " + error;
        return false;
    }
    lastExport = project;

    auto plural = [] (int n, const char* one, const char* many) { return juce::String (n) + " " + (n == 1 ? one : many); };
    int waits = 0;
    const auto songs = songsOf (s);
    juce::String text;
    text << "Written: \"" << project.getFileName() << "\" in " << project.getParentDirectory().getFullPathName() << "\n"
         << "Outputs as in the place \"" << opt.place.name << "\". Open it in REAPER (it doesn't change your set).\n\n"
         << "Came over to REAPER:\n"
         << "  " << plural (r.regions, "song (a region)", "songs (the regions)") << ", in the set's order, with " << plural (r.markers, "part marker", "part markers") << "\n"
         << "  the tempo map: " << plural (r.tempoPoints, "tempo point", "tempo points") << ", with the time signatures\n";
    for (size_t i = 0; i + 1 < songs.size(); ++i)
        if (const auto* o = s.findOptions (s.markers[(size_t) songs[i].marker].number); o == nullptr || ! o->goOn) ++waits;
    text << "  Wait for PLAY: a stop marker (\"!1016\", REAPER's Transport: Stop) before the next song, " << plural (waits, "song waits", "songs wait")
         << (r.stopMarkers > waits ? ", and one at the end of the set" : "") << "; songs that go on into the next one have none\n"
         << "  " << plural (r.tracks, "track", "tracks") << " with " << plural (r.audioClips, "audio file", "audio files") << " and "
         << plural (r.midiItems, "block of MIDI changes", "blocks of MIDI changes") << " (Helix changes, the lights' notes), each track with its volume, mute and outputs\n"
         << "  " << (r.hasShow ? "the light show: the Hedron plugin on the Hedron track, with your show in it" : "no light show (the set has none)") << "\n";
    if (r.clickItems > 0)
        text << "  Hedron's metronome: REAPER's click on the track \"Metronome (Hedron)\" (" << (s.metronome.countInOnly ? "only to count the songs in" : "every beat of the set")
             << (s.metronome.accent ? ", the one higher" : ", every beat the same") << "), on the click's output\n";
    if (r.cueItems + r.beepItems > 0)
        text << "  the spoken cues and count-ins: " << plural (r.cueItems + r.beepItems, "sound", "sounds") << " on the track \"Cues\", where Hedron plays them"
             << " (the files are copied to the folder \"" << r.cueFolder.getFileName() << "\" next to the project)\n";
    if (r.padItems > 0) text << "  the sample pads' files: on a muted track at the end, to have them (REAPER has no pads)\n";

    juce::StringArray other;
    for (const auto& n : r.notes) other.add (n);
    for (const auto& l : rppExportLosses (s, opt.place))
        if (! l.startsWith ("the original song") && ! l.startsWith ("which MIDI output") && ! l.contains ("sample pad"))   // (said above)
            other.addIfNotAlreadyThere (l);
    if (! other.isEmpty())
    {
        text << "\nNot in REAPER, or done differently:\n";
        for (const auto& l : other) text << "  " << l << "\n";
    }
    text << "\nTo do in REAPER:\n";
    for (const auto& l : r.todo) text << "  " << l << "\n";
    text << "  pick your audio interface (Preferences > Audio > Device): the outputs are numbered as in \"" << opt.place.name << "\"\n"
         << "  the first time: let REAPER find the Hedron plugin (VST3) if it asks\n";
    if (! r.missingFiles.empty())
    {
        text << "\nFiles the set names that aren't there (REAPER will ask for them):\n";
        for (const auto& f : r.missingFiles) text << "  " << f << "\n";
    }
    report = text;
    return true;
}

void AppSession::saveNextToProject (std::function<void (bool)> done)
{
    if (importedFrom == juce::File()) { save (std::move (done)); return; }
    const auto target = importedFrom.getSiblingFile (importedFrom.getFileNameWithoutExtension() + ".hedronset");
    auto go = [this, target, done] { const bool ok = write (target); if (done) done (ok); };
    if (! target.existsAsFile()) { go(); return; }
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("\"" + target.getFileName() + "\" is there already")
                                      .withMessage ("A Hedron set of that name is next to the REAPER project (from an earlier time you brought it over?). "
                                                    "Replace it with this one?")
                                      .withButton ("Replace it", 1).withButton ("Cancel", 0),
                                  [go, done] (int r) { if (r == 1) go(); else if (done) done (false); });
}

bool AppSession::write (const juce::File& file, std::function<void (ShowSet&)> relink)
{
    finishAutosave (true);   // an autosave on its way to the disk first: never two writes at once, and its copy
                             // mustn't land after this save has cleared it away
    // the setlist follows the set's songs (the editor does that about once a second): now, so what is saved is
    // what it will be, and the title's star doesn't come back a moment after saving
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    auto s = withShow();
    const bool moved = file != s.file || relink != nullptr;
    if (! relink) relink = [file] (ShowSet& d) { moveSetTo (d, file); };
    if (moved) relink (s);
    juce::String error;
    if (! saveSet (s, file, error))
    {
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Couldn't save the set", error);
        return false;
    }
    const auto oldAutosave = autosaveFile();
    if (moved) doc.edit ("Save as", relink);
    doc.markSaved();
    importedFrom = juce::File();
    setSavedShow (showJson (false));
    for (const auto& copy : { oldAutosave, autosaveFile() })
    {
        copy.deleteFile();
        copy.getSiblingFile (copy.getFileName() + ".bak").deleteFile();   // (left by Hedron builds that kept one)
    }
    settings.file().removeValue ("lastAutosave");
    settings.addRecentSet (file);
    sendChangeMessage();
    return true;
}

void AppSession::save (std::function<void (bool)> done)
{
    if (set().file == juce::File()) { saveAs (std::move (done)); return; }
    const bool ok = write (set().file);
    if (done) done (ok);
}

void AppSession::saveAs (std::function<void (bool)> done)
{
    if (collecting()) { tell ("Still saving", "Hedron is still saving the set: " + collectLine(), false); if (done) done (false); return; }
    // next to the set's own folder when it is in one (a set folder), else next to the set
    auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    if (set().file != juce::File() && where.getFileName() == set().file.getFileNameWithoutExtension()) where = where.getParentDirectory();
    const auto name = set().file != juce::File() ? set().file.getFileNameWithoutExtension() : juce::String ("My set");
    pickFiles (chooser, "Save the set", where.getChildFile (name + ".hedronset"), "*.hedronset",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
               [this, done] (const juce::Array<juce::File>& picked)
    {
        const auto f = picked.getFirst();
        if (f == juce::File()) { if (done) done (false); return; }
        const auto folder = collectFolderFor (f);
        collectTo (folder.getChildFile (folder.getFileName() + ".hedronset"), {}, done);
    });
}

void AppSession::saveSetFileOnly (std::function<void (bool)> done)
{
    const auto start = set().file != juce::File() ? set().file
                                                  : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("My set.hedronset");
    pickFiles (chooser, "Save the set file only", start, "*.hedronset",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [this, done] (const juce::Array<juce::File>& picked)
    {
        auto f = picked.getFirst();
        if (f == juce::File()) { if (done) done (false); return; }
        if (! f.hasFileExtension ("hedronset")) f = f.withFileExtension ("hedronset");
        const bool ok = write (f);
        if (done) done (ok);
    });
}

void AppSession::saveAsZip()
{
    if (collecting()) { tell ("Still saving", "Hedron is still saving the set: " + collectLine(), false); return; }
    auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    if (set().file != juce::File() && where.getFileName() == set().file.getFileNameWithoutExtension()) where = where.getParentDirectory();
    const auto name = juce::File::createLegalFileName (set().file != juce::File() ? set().file.getFileNameWithoutExtension() : juce::String ("My set"));
    pickFiles (chooser, "Save as a zip to share", where.getChildFile (name + ".zip"), "*.zip",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [this] (const juce::Array<juce::File>& picked)
    {
        auto zip = picked.getFirst();
        if (zip == juce::File()) return;
        if (! zip.hasFileExtension ("zip")) zip = zip.withFileExtension ("zip");
        // the folder in the zip is named like the zip
        const auto folder = zip.getParentDirectory().getChildFile (zip.getFileNameWithoutExtension());
        collectTo (folder.getChildFile (folder.getFileName() + ".hedronset"), zip);
    });
}

void AppSession::collectTo (const juce::File& setFile, const juce::File& zip, std::function<void (bool)> done)
{
    if (collecting()) { if (done) done (false); return; }
    auto go = [safe = juce::WeakReference<AppSession> (this), setFile, zip, done]
    {
        if (safe == nullptr) return;
        auto& self = *safe;
        if (self.collecting()) { if (done) done (false); return; }
        // the setlist follows the set's songs first (as write does): the copy is of the set as it will be saved
        self.processor.editShow ([&self] (Show& sh) { followRegions (sh.songs, self.set().markers); });
        self.collector = std::make_unique<CollectThread> (self.withShow(), setFile, zip);
        self.collectDone = done;
        self.collectSaid.clear();
        self.collector->startThread (juce::Thread::Priority::low);
        self.collectTimer.startTimer (100);
        self.sendChangeMessage();
    };
    // a set of that name in the folder (not the open one): replace it?
    if (zip == juce::File() && setFile.existsAsFile() && setFile != set().file)
    {
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("\"" + setFile.getParentDirectory().getFileName() + "\" has a set already")
                                          .withMessage ("The folder " + setFile.getParentDirectory().getFullPathName() + " has the set \""
                                                        + setFile.getFileName() + "\" in it. Replace it with this set? (The audio files in it stay; "
                                                        "this set's files are copied next to them.)")
                                          .withButton ("Replace it", 1).withButton ("Cancel", 0),
                                      [go, done] (int r) { if (r == 1) go(); else if (done) done (false); });
        return;
    }
    go();
}

juce::String AppSession::collectLine() const
{
    if (collector != nullptr)
    {
        const auto p = collector->progressNow();
        if (p.files == 0 && p.total == 0 && collector->isThreadRunning()) return "Looking at the set's files...";
        return sl::collectLine (p, collector->zip != juce::File());
    }
    return collectSaidAt > 0.0 && juce::Time::getMillisecondCounterHiRes() - collectSaidAt < 8000.0 ? collectSaid : juce::String();
}

void AppSession::stopCollect()
{
    if (collector == nullptr) return;
    collector->signalThreadShouldExit();
    collector->waitForThreadToExit (-1);   // (a piece of a file at most: a moment)
    finishCollect();
}

void AppSession::tell (const juce::String& title, const juce::String& text, bool warning)
{
    if (stageUp) { toldLater.push_back ({ title, text, warning }); return; }   // after Stage mode: never a question over the show
    Boxes::say (warning ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon, title, text);
}

void AppSession::finishCollect()
{
    collectTimer.stopTimer();
    if (collector == nullptr) return;
    collector->waitForThreadToExit (-1);
    const std::unique_ptr<CollectThread> t (std::move (collector));
    auto done = std::move (collectDone);
    collectDone = nullptr;
    const bool zip = t->zip != juce::File();
    const auto& plan = t->plan;
    auto say = [this] (const juce::String& line)
    {
        collectSaid = lastCollect = line;
        collectSaidAt = juce::Time::getMillisecondCounterHiRes();
        notice (line);   // (Stage mode says it too)
    };
    auto files = [] (int n) { return juce::String (n) + (n == 1 ? " file" : " files"); };
    juce::String missingText;
    if (! plan.missing.isEmpty())
    {
        const bool one = plan.missing.size() == 1;
        missingText << "\n\n" << (one ? "This file isn't there, so it isn't in the " : "These files aren't there, so they aren't in the ")
                    << (zip ? "zip" : "folder") << " (the set still points at " << (one ? "it where it was" : "them where they were")
                    << "; the gig check lists missing files):\n";
        for (const auto& m : plan.missing) missingText << "  " << m << "\n";
    }

    if (t->stopped)
    {
        say (zip ? juce::String ("Stopped: no zip was written.") : juce::String ("Stopped: nothing was saved, the set is as it was."));
        sendChangeMessage();
        if (done) done (false);
        return;
    }
    if (! t->ok)
    {
        say ("Couldn't save: " + t->error);
        tell (zip ? "Couldn't write the zip" : "Couldn't save the set as a folder",
              t->error + (zip ? juce::String() : juce::String ("\n\nNothing was saved: the set that's open is as it was.")), true);
        sendChangeMessage();
        if (done) done (false);
        return;
    }
    if (zip)
    {
        say ("Written \"" + t->zip.getFileName() + "\": the " + juce::String (t->song ? "song" : "set") + " and " + files ((int) plan.copies.size()) + ", " + megabytes (plan.totalBytes));
        if (missingText.isNotEmpty())
            tell ("Written, without the missing files", "\"" + t->zip.getFileName() + "\" is written." + missingText, true);
        sendChangeMessage();
        if (done) done (true);
        return;
    }
    // everything is copied: now the set file, and the open set is the one in the folder (edits made meanwhile too)
    const auto collected = plan;
    if (! write (t->setFile, [collected] (ShowSet& s) { relinkCollected (s, collected); }))
    {
        removeCollected (plan, t->written);   // (write said why)
        lastCollect = "Couldn't write the set file";
        if (done) done (false);
        return;
    }
    say ("Saved as the folder \"" + t->setFile.getParentDirectory().getFileName() + "\": the set and " + files ((int) plan.copies.size()) + " copied, "
         + megabytes (plan.totalBytes) + (plan.inFolder > 0 ? " (" + files (plan.inFolder) + " there already)" : juce::String()));
    if (missingText.isNotEmpty())
        tell ("Saved, without the missing files", "The set is saved in " + t->setFile.getParentDirectory().getFullPathName() + "." + missingText, true);
    if (done) done (true);
}

void AppSession::askToSave (std::function<void()> then)
{
    // Everything that comes here replaces the set (a new one, another one, a REAPER project; from the menu, Cmd+N,
    // a file dropped on the window, a double click on a set in the Finder). Mid-song that would end the show at
    // once: asked first, as closing the window is. Return keeps playing.
    if (collecting())
    {
        // Save as is still copying: stop it first (what it copied is removed again), or keep it going
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle ("Hedron is still saving the set")
                                          .withMessage (collectLine() + "\nStop it? Nothing of it is kept, and the set stays as it was.")
                                          .withButton ("Keep saving", 0).withButton ("Stop it", 1),
                                      [safe = juce::WeakReference<AppSession> (this), then] (int result)
        {
            if (safe == nullptr || result != 1) return;
            safe->stopCollect();
            safe->askToSave (then);
        });
        return;
    }
    if (isPlaying())
    {
        Boxes::ask (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle ("The set is playing")
                                          .withMessage ("Opening another set stops the sound, the MIDI and the lights.")
                                          .withButton ("Keep playing", 0).withButton ("Stop and open", 1).withButton ("Cancel", 0),
                                      [safe = juce::WeakReference<AppSession> (this), then] (int result)
        {
            if (safe == nullptr || result != 1) return;
            safe->stop();
            safe->askToSave (then);
        });
        return;
    }
    if (! isDirty())
    {
        // nothing to keep: a copy the autosave made of changes that were undone since (or is still writing) would be
        // offered as "newer than the saved set" the next time this set is opened
        discardAutosave();
        then();
        return;
    }
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Save the changes?")
                                      .withMessage ("\"" + setName() + "\" has changes that aren't saved.")
                                      .withButton ("Save", 1).withButton ("Don't save", 2).withButton ("Cancel", 0),
                                  [safe = juce::WeakReference<AppSession> (this), then] (int result)
    {
        if (safe == nullptr) return;
        if (result == 1) safe->save ([then] (bool ok) { if (ok) then(); });
        else if (result == 2) { safe->finishAutosave (true); safe->autosaveFile().deleteFile(); safe->settings.file().removeValue ("lastAutosave"); then(); }
    });
}

void AppSession::discardAutosave()
{
    finishAutosave (true);
    if (set().file == juce::File()) return;   // (a never-saved set's copy from before may still be waiting for its "Later")
    const auto copy = autosaveFile();
    if (! copy.existsAsFile()) return;
    copy.deleteFile();
    if (juce::File (settings.file().getValue ("lastAutosave")) == copy) settings.file().removeValue ("lastAutosave");
}

void AppSession::autosave()
{
    finishAutosave (false);
    if (autosaver != nullptr) return;                  // the last one is still writing: the next round tries again
    if (! isDirty()) { discardAutosave(); return; }    // everything was undone since the last copy: it's stale
    // the set as text here (quick), the file on its own thread
    autosaver = std::make_unique<SaveThread> (autosaveFile(), setToText (withShow()));
    autosaver->startThread (juce::Thread::Priority::low);
}

void AppSession::finishAutosave (bool wait)
{
    if (autosaver == nullptr) return;
    if (! wait && autosaver->isThreadRunning()) return;
    autosaver->waitForThreadToExit (-1);
    if (autosaver->ok)   // (it failed: quietly, the next one tries again)
        settings.file().setValue ("lastAutosave", autosaver->file.getFullPathName());
    autosaver.reset();
}

double AppSession::fileRate (const juce::File& f)
{
    const auto key = f.getFullPathName();
    if (auto it = rates.find (key); it != rates.end()) return it->second;
    double rate = 0.0;
    if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) }) rate = reader->sampleRate;
    return rates[key] = rate;
}

void AppSession::addSongFromFiles()
{
    pickFiles (chooser, "A new song: its audio files (backing track, click, guide...)",
                                                   set().file != juce::File() ? set().file.getParentDirectory()
                                                                              : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   audioWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
               [this] (const juce::Array<juce::File>& picked) { offerFiles (picked); });
}

void AppSession::addFilesToSong (int song)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) { addSongFromFiles(); return; }
    pickFiles (chooser, "Audio files for \"" + songs[(size_t) song].name + "\" (a backing track, samples, a click...)",
               set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
               audioWildcard(),
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems,
               [this, song] (const juce::Array<juce::File>& picked) { if (! picked.isEmpty()) offerFiles (picked, song); });
}

juce::Array<juce::File> AppSession::audioFilesIn (const juce::StringArray& paths)
{
    juce::Array<juce::File> files;
    for (const auto& path : paths)
        if (const juce::File f (path); f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) files.add (f);
    return files;
}

void AppSession::offerFiles (const juce::Array<juce::File>& files, int toSong)
{
    if (files.isEmpty()) return;
    SongRequest request;
    request.toSong = toSong;
    juce::StringArray unreadable;
    for (const auto& f : files)
    {
        std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
        if (reader == nullptr || reader->sampleRate <= 0.0) { unreadable.add (f.getFileName()); continue; }
        request.files.push_back ({ f, (double) reader->lengthInSamples / reader->sampleRate });
    }
    if (! unreadable.isEmpty())
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Hedron can't play these",
                                                "Hedron can't play these: " + unreadable.joinIntoString (", ") + ".\nIt plays wav, aiff, flac, mp3 and ogg.");
    if (request.files.empty()) return;
    guessRoles (request.files, request.unsure);

    // the song's name: the longest backing track's, without "click", "guide" and the like
    auto longest = request.files.front();
    for (const auto& f : request.files)
        if (f.role == Role::Song && (f.length > longest.length || longest.role != Role::Song)) longest = f;
    request.name = longest.file.getFileNameWithoutExtension();
    if (onShowSong) onShowSong (request);
}

void AppSession::addNewSong (const juce::String& name, const std::vector<NewFile>& files, const NewSong& how, bool starterShow)
{
    // the files into the set's Media folder first, then the song with them
    juce::Array<juce::File> picked;
    for (const auto& f : files) picked.add (f.file);
    copyIntoSet (picked, [this, name, files, how, starterShow] (const juce::Array<juce::File>& placed)
    {
        auto moved = files;
        for (size_t i = 0; i < moved.size() && (int) i < placed.size(); ++i) moved[i].file = placed[(int) i];
        addNewSongNow (name, moved, how, starterShow);
    });
}

void AppSession::addFilesToSongCopied (int song, const std::vector<NewFile>& files)
{
    juce::Array<juce::File> picked;
    for (const auto& f : files) picked.add (f.file);
    copyIntoSet (picked, [this, song, files] (const juce::Array<juce::File>& placed)
    {
        auto moved = files;
        for (size_t i = 0; i < moved.size() && (int) i < placed.size(); ++i) moved[i].file = placed[(int) i];
        edit ("Add files to the song", [&] (ShowSet& set) { app::addFilesToSong (set, song, moved); });
    });
}

void AppSession::addNewSongNow (const juce::String& name, const std::vector<NewFile>& files, const NewSong& how, bool starterShow)
{
    double at = 0.0;
    edit ("Add song", [&] (ShowSet& s) { at = addSong (s, name.isEmpty() ? juce::String ("Song") : name, files, 4.0, &how); });
    seek (at);
    // its first light show, from its audio (once the timeline has the new song)
    if (starterShow)
        juce::MessageManager::callAsync ([at] { if (auto& f = sl::appStarterShow()) f (at + 1.0e-3); });
}

bool AppSession::applySongSettings (int song, const juce::String& name, const SongTempo& tempo, int countInBars)
{
    const auto songs = songsOf (set());
    if (isPlaying() || ! juce::isPositiveAndBelow (song, (int) songs.size())) return false;
    const auto info = songs[(size_t) song];
    const double from = songSoundStart (set(), info) - 1.0e-3;
    double delta = 0.0;
    doc.edit ("Song settings", [&] (ShowSet& s)
    {
        if (juce::isPositiveAndBelow (info.marker, (int) s.markers.size()) && name.trim().isNotEmpty()) s.markers[(size_t) info.marker].name = name.trim();
        delta = setSongTempo (s, song, tempo, countInBars);
    });
    if (std::abs (delta) < 1.0e-9) return true;
    // what the light show knows about where its parts start goes along with the sound (as when a song is moved).
    // Undo puts back exactly the numbers that were there (shifted forth and back they could differ in the last
    // digit, and the title's star would stay), unless the parts were changed in between: then they are shifted back.
    auto read = [this]
    {
        std::vector<double> all;
        processor.readShow ([&all] (const Show& sh) { for (const auto& sg : sh.songs) for (const auto& part : sg.parts) all.push_back (part.seconds); return 0; });
        return all;
    };
    auto shift = [this] (double after, double by)
    {
        processor.editShow ([&] (Show& sh)
        {
            for (auto& sg : sh.songs)
                for (auto& part : sg.parts)
                    if (part.seconds >= after) part.seconds = std::max (0.0, part.seconds + by);
        });
    };
    const auto was = read();
    shift (from, delta);
    const auto now = read();
    auto put = [this, read, shift] (const std::vector<double>& expected, const std::vector<double>& wanted, double after, double by)
    {
        if (read() == expected && expected.size() == wanted.size())
            processor.editShow ([&wanted] (Show& sh) { size_t i = 0; for (auto& sg : sh.songs) for (auto& part : sg.parts) part.seconds = wanted[i++]; });
        else
            shift (after, by);
        sendChangeMessage();
    };
    sendChangeMessage();
    processor.getReaper().appNoteStep ("Song settings", [put, was, now, from, delta] { put (now, was, from + delta, -delta); },
                                       [put, was, now, from, delta] { put (was, now, from, delta); });
    return true;
}

int AppSession::addDeviceTrack (const juce::String& name)
{
    int at = -1;
    edit ("Add a track for a device", [&] (ShowSet& s) { at = addMidiTrack (s, name); });
    return at;
}

void AppSession::addFileToTrack (const juce::File& f, int track, int song)
{
    std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
    if (reader == nullptr || reader->sampleRate <= 0.0)
    {
        Boxes::say (juce::MessageBoxIconType::WarningIcon, "Hedron can't play this",
                                                "Hedron can't play this: " + f.getFileName() + ".\nIt plays wav, aiff, flac, mp3 and ogg.");
        return;
    }
    const NewFile file { f, (double) reader->lengthInSamples / reader->sampleRate };
    edit ("Add a sound", [&] (ShowSet& s) { app::addFileToTrack (s, track, song, file); });
}

double AppSession::clickTempo (const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
    if (reader == nullptr || reader->sampleRate <= 0.0) return 0.0;
    // every few samples is enough to see a click (about 11 kHz), the first two minutes enough to measure it
    const int step = juce::jmax (1, (int) (reader->sampleRate / 11000.0));
    const auto total = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 120.0));
    if (total < (int) reader->sampleRate) return 0.0;
    juce::AudioBuffer<float> buffer ((int) reader->numChannels, total);
    reader->read (&buffer, 0, total, 0, true, true);
    std::vector<float> mono;
    mono.reserve ((size_t) (total / step) + 1);
    for (int i = 0; i + step <= total; i += step)
    {
        float peak = 0.0f;   // (the loudest of the samples skipped: a click is short)
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int k = 0; k < step; ++k) peak = std::max (peak, std::abs (buffer.getSample (c, i + k)));
        mono.push_back (peak);
    }
    return tempoFromClicks (mono, reader->sampleRate / step);
}

namespace
{
bool sameSetlist (const std::vector<Song>& a, const std::vector<Song>& b)
{
    return a.size() == b.size() && std::equal (a.begin(), a.end(), b.begin(), [] (const Song& x, const Song& y)
    {
        return x.name == y.name && x.region == y.region && x.regionName == y.regionName && x.parts.size() == y.parts.size()
               && std::equal (x.parts.begin(), x.parts.end(), y.parts.begin(), [] (const SongPart& p, const SongPart& q)
                              { return p.label == q.label && p.preset == q.preset && p.seconds == q.seconds && p.keep == q.keep && p.ownColours == q.ownColours && p.sameFades (q); });
    });
}
}

bool AppSession::moveSong (int from, int to)
{
    const auto songs = songsOf (set());
    const int n = (int) songs.size();
    moveCheck.clear();
    if (isPlaying() || ! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to) return false;

    // the setlist first: every region has its song in it (as the editor does about once a second)
    processor.editShow ([this] (Show& s) { followRegions (s.songs, set().markers); });
    std::vector<int> numbers;
    for (const auto& sg : songs) numbers.push_back (set().markers[(size_t) sg.marker].number);
    const auto [songCC, programs] = processor.readShow ([] (const Show& s) { return std::pair (s.midiIn.songCC, s.midiIn.notesSelectParts); });

    // what the move does to the setlist (worked out on copies: the set's change has to be one step)
    auto trial = set();
    const auto move = app::moveSong (trial, from, to);
    if (! move.moved) return false;
    auto showSongs = processor.readShow ([] (const Show& s) { return s.songs; });
    const auto map = moveShowSongs (showSongs, numbers, move);
    moveCheck = soundsLeftBehind (set(), move);

    const auto showBefore = processor.readShow ([] (const Show& s) { return s.songs; });
    // from -> to: the setlist as it was before this step and as it is after. Undo puts back exactly what was there
    // (a part's start time moved forth and back wouldn't be the same to the last digit, and the title's star would
    // stay), unless the setlist was changed in between: then the songs that are still in it follow the move.
    auto apply = [this, numbers] (const SongMove& m, const std::vector<Song>& from, const std::vector<Song>& to)
    {
        std::vector<int> newIndex;
        processor.editShow ([&] (Show& s)
        {
            if (sameSetlist (s.songs, from))
            {
                auto trial2 = s.songs;
                newIndex = moveShowSongs (trial2, numbers, m);
                s.songs = to;
            }
            else
                newIndex = moveShowSongs (s.songs, numbers, m);
        });
        const int current = processor.getCurrentSong();
        if (juce::isPositiveAndBelow (current, (int) newIndex.size()) && newIndex[(size_t) current] != current)
            processor.setSongPointer (newIndex[(size_t) current], processor.getCurrentPart());
        sendChangeMessage();
    };

    doc.edit ("Move song", [&, cc = songCC, pc = programs] (ShowSet& s)
    {
        app::moveSong (s, from, to);
        remapSongSelects (s, cc, map, pc);
    });
    if (! map.empty())
    {
        apply (move, showBefore, showSongs);
        const auto back = move.inverse();
        processor.getReaper().appNoteStep ("Move song", [apply, back, showBefore, showSongs] { apply (back, showSongs, showBefore); },
                                           [apply, move, showBefore, showSongs] { apply (move, showBefore, showSongs); });
    }
    // (where the song begins: with the spoken cue that opens it, as every song jump)
    const auto now = songsOf (set());
    seek (set().songEntry (now[(size_t) to].start, to > 0 ? now[(size_t) to - 1].start : -1.0e18));
    return true;
}

} // namespace sl::app
