// Part of the app's session (AppSession.h): a song on its own (the shelf, song files, songs from another set), lining up, replacing and copying audio.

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
// A song on its own: the shelf, song files, songs from another set

bool AppSession::changeSongs (const juce::String& name, const std::function<bool (ShowSet&, Show&)>& change)
{
    if (isPlaying()) { tell ("Stop the set first", "Songs go on the shelf, back into the set and in from files while the set stands still.", false); return false; }
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    struct Light { std::vector<Song> songs; std::vector<Preset> presets; std::vector<HandLook> handLooks; };
    auto read = [this] { return processor.readShow ([] (const Show& sh) { return Light { sh.songs, sh.presets, sh.handLooks }; }); };
    auto trialSet = set();
    Show trialShow = processor.readShow ([] (const Show& sh) { return sh; });
    if (! change (trialSet, trialShow)) return false;
    const auto before = read();
    const Light after { trialShow.songs, trialShow.presets, trialShow.handLooks };
    auto put = [this] (const Light& l)
    {
        processor.editShow ([&l] (Show& sh) { sh.songs = l.songs; sh.presets = l.presets; sh.handLooks = l.handLooks; });
        const int n = processor.readShow ([] (const Show& sh) { return (int) sh.songs.size(); });
        if (processor.getCurrentSong() >= n) processor.setSongPointer (juce::jmax (0, n - 1), -1);
        sendChangeMessage();
    };
    doc.edit (name, [&trialSet] (ShowSet& s) { s = trialSet; });
    put (after);
    processor.getReaper().appNoteStep (name, [put, before] { put (before); }, [put, after] { put (after); });
    return true;
}

juce::File AppSession::demoFolder() const
{
    // a test run writes nothing into the user's own folders
    if (const auto tmp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_TMP", {}); tmp.isNotEmpty())
        return juce::File (tmp).getChildFile ("Hedron demo");
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Hedron demo");
}

void AppSession::openDemo()
{
    askToSave ([this]
    {
        juce::String error;
        const auto file = prepareDemo (demoFolder(), error);
        if (file == juce::File()) { tell ("Couldn't open the demo", error, true); return; }
        openSetFile (file);
    });
}

bool AppSession::isLeftoverSong (int showSong) const
{
    const int region = processor.readShow ([showSong] (const Show& sh)
    {
        return juce::isPositiveAndBelow (showSong, (int) sh.songs.size()) ? sh.songs[(size_t) showSong].region : -2;
    });
    if (region == -2) return false;
    for (const auto& m : set().markers) if (m.region && m.number == region) return false;
    return true;
}

bool AppSession::removeLeftoverSong (int showSong)
{
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    if (! isLeftoverSong (showSong)) return false;
    const auto name = processor.readShow ([showSong] (const Show& sh) { return sh.songs[(size_t) showSong].name; });
    return changeSongs ("Remove \"" + name + "\" from the light show", [showSong] (ShowSet& s, Show& sh)
    {
        if (! juce::isPositiveAndBelow (showSong, (int) sh.songs.size())) return false;
        sh.songs.erase (sh.songs.begin() + showSong);
        std::vector<int> map;
        for (int i = 0; i <= (int) sh.songs.size(); ++i) map.push_back (i <= showSong ? juce::jmax (0, i == showSong ? i - 1 : i) : i - 1);
        remapSongSelects (s, sh.midiIn.songCC, map, sh.midiIn.notesSelectParts);
        return true;
    });
}

void AppSession::setSongLevel (int song, int track, float gain, bool first)
{
    dragEdit (first, "Song level", [song, track, gain] (ShowSet& s) { setSongTrackLevel (s, song, track, gain); });
}

void AppSession::measureLoudness (int song, std::function<void (double, double)> done)
{
    // the files are read away from the window (a set of mp3s takes a while)
    std::thread ([copy = set(), song, done = std::move (done), safe = juce::WeakReference<AppSession> (this)]
    {
        const double mine = songLoudness (copy, song);
        std::vector<double> others;
        const int n = (int) songsOf (copy).size();
        for (int k = 0; k < n; ++k) if (k != song) others.push_back (songLoudness (copy, k));
        const double target = targetLoudness (others);
        juce::MessageManager::callAsync ([safe, done, mine, target] { if (safe != nullptr && done) done (mine, target); });
    }).detach();
}

double AppSession::matchLoudness (int song, double songLufs, double target)
{
    const double db = loudnessChange (songLufs, target);
    if (std::abs (db) < 0.05) return 0.0;
    double made = 0.0;
    edit ("Match loudness", [&] (ShowSet& s) { made = changeSongLoudness (s, song, db); });
    return made;
}

bool AppSession::takeSongOut (int song)
{
    if (! juce::isPositiveAndBelow (song, (int) songsOf (set()).size())) return false;
    return changeSongs ("Remove song", [song] (ShowSet& s, Show& sh) { takeOutSong (s, sh, song); return true; });
}

bool AppSession::shelveSong (int song)
{
    const auto songs = songsOf (set());
    if (! juce::isPositiveAndBelow (song, (int) songs.size())) return false;
    const auto name = songs[(size_t) song].name;
    return changeSongs ("Put \"" + name + "\" on the shelf", [song] (ShowSet& s, Show& sh)
    {
        auto alone = songAlone (s, sh, song);
        if (songsOf (alone).empty()) return false;
        takeOutSong (s, sh, song);
        alone.shelf.clear();
        s.shelf.push_back (std::move (alone));
        return true;
    });
}

bool AppSession::putBackFromShelf (int shelfIndex, int place)
{
    if (! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return false;
    const auto shelved = songsOf (set().shelf[(size_t) shelfIndex]);
    const auto name = shelved.empty() ? juce::String ("the song") : shelved[0].name;
    songNotes.clear();
    juce::StringArray notes;
    const bool done = changeSongs ("Put \"" + name + "\" back", [&] (ShowSet& s, Show& sh)
    {
        const auto alone = s.shelf[(size_t) shelfIndex];
        if (putSong (s, sh, alone, place, &notes) < 0) return false;
        s.shelf.erase (s.shelf.begin() + shelfIndex);
        return true;
    });
    songNotes = notes;
    if (done && ! notes.isEmpty()) tell ("\"" + name + "\" is back", notes.joinIntoString ("\n"), false);
    return done;
}

void AppSession::dropFromShelf (int shelfIndex)
{
    if (! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return;
    const auto shelved = songsOf (set().shelf[(size_t) shelfIndex]);
    const auto name = shelved.empty() ? juce::String ("the song") : shelved[0].name;
    Boxes::ask (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Take \"" + name + "\" off the shelf?")
                                      .withMessage ("It goes out of the set for good, with its lights and MIDI changes (its audio files stay on the disk). "
                                                    "Undo brings it back. To keep a copy, export it as a song file first.")
                                      .withButton ("Take it off", 1).withButton ("Cancel", 0),
                                  [this, shelfIndex, name] (int r)
    {
        if (r != 1 || ! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return;
        doc.edit ("Take \"" + name + "\" off the shelf", [shelfIndex] (ShowSet& s) { s.shelf.erase (s.shelf.begin() + shelfIndex); });
    });
}

void AppSession::exportSong (int song, int shelfIndex)
{
    if (collecting()) { tell ("Still saving", "Hedron is still saving: " + collectLine(), false); return; }
    processor.editShow ([this] (Show& sh) { followRegions (sh.songs, set().markers); });
    ShowSet alone;
    if (shelfIndex >= 0)
    {
        if (! juce::isPositiveAndBelow (shelfIndex, (int) set().shelf.size())) return;
        alone = set().shelf[(size_t) shelfIndex];
    }
    else
        alone = songAlone (set(), processor.readShow ([] (const Show& sh) { return sh; }), song);
    const auto songs = songsOf (alone);
    if (songs.empty()) return;
    const auto name = juce::File::createLegalFileName (songs[0].name.isNotEmpty() ? songs[0].name : juce::String ("Song"));
    const auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    pickFiles (chooser, "Export the song", where.getChildFile (name + ".hedronsong"), "*.hedronsong",
               juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
               [this, alone] (const juce::Array<juce::File>& picked)
    {
        auto file = picked.getFirst();
        if (file == juce::File() || collecting()) return;
        if (! file.hasFileExtension ("hedronsong")) file = file.withFileExtension ("hedronsong");
        // a zip like a set's: <name>/<name>.hedronset and <name>/Media/...
        const auto folder = file.getParentDirectory().getChildFile (file.getFileNameWithoutExtension());
        collector = std::make_unique<CollectThread> (alone, folder.getChildFile (folder.getFileName() + ".hedronset"), file);
        collector->song = true;
        collectDone = nullptr;
        collectSaid.clear();
        collector->startThread (juce::Thread::Priority::low);
        collectTimer.startTimer (100);
        sendChangeMessage();
    });
}

juce::File AppSession::songFolderFor (const juce::String& name) const
{
    const auto base = set().file != juce::File() ? set().file.getParentDirectory().getChildFile ("Songs")
                                                 : juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Hedron songs");
    return base.getNonexistentChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : juce::String ("Song")), {}, true);
}

void AppSession::importSongFile()
{
    const auto where = set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    pickFiles (chooser, "Import a song", where, "*.hedronsong",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this] (const juce::Array<juce::File>& picked) { if (picked.getFirst().existsAsFile()) importSongFile (picked.getFirst()); });
}

bool AppSession::importSongFile (const juce::File& file)
{
    auto fail = [this, &file] (const juce::String& why)
    {
        tell ("Couldn't import \"" + file.getFileName() + "\"", why, true);
        return false;
    };
    juce::ZipFile zip (file);
    // the song's set in it: <name>/<name>.hedronset
    int entry = -1;
    for (int i = 0; i < zip.getNumEntries(); ++i)
        if (zip.getEntry (i)->filename.endsWithIgnoreCase (".hedronset")) { entry = i; break; }
    if (entry < 0) return fail ("It isn't a Hedron song file (there is no song in it).");
    const auto inner = zip.getEntry (entry)->filename.replaceCharacter ('\\', '/');
    const auto top = inner.upToFirstOccurrenceOf ("/", false, false);
    const auto folder = songFolderFor (top.isNotEmpty() && inner.contains ("/") ? top : file.getFileNameWithoutExtension());
    // unpacked in a folder of its own: its set file and its Media
    if (! folder.createDirectory()) return fail ("Hedron couldn't make the folder " + folder.getFullPathName() + ".");
    const auto tmp = folder.getChildFile (".unpacking");
    if (zip.uncompressTo (tmp).failed()) { tmp.deleteRecursively(); folder.deleteRecursively(); return fail ("The file is damaged (it couldn't be unpacked)."); }
    const auto from = inner.contains ("/") ? tmp.getChildFile (top) : tmp;
    for (const auto& f : from.findChildFiles (juce::File::findFilesAndDirectories, false)) f.moveFileTo (folder.getChildFile (f.getFileName()));
    tmp.deleteRecursively();
    ShowSet alone;
    juce::String error;
    const auto setFile = folder.getChildFile (inner.fromLastOccurrenceOf ("/", false, false));
    if (! loadSet (setFile, alone, error) || songsOf (alone).empty()) { folder.deleteRecursively(); return fail (error.isNotEmpty() ? error : juce::String ("There is no song in it.")); }
    const auto name = songsOf (alone)[0].name;
    juce::StringArray notes;
    const bool done = changeSongs ("Import \"" + name + "\"", [&] (ShowSet& s, Show& sh) { return putSong (s, sh, alone, 1 << 20, &notes) >= 0; });
    songNotes = notes;
    if (! done) return false;
    tell ("\"" + name + "\" is in the set", "It's at the end of the set, with its tracks, lights and MIDI changes. Its audio files are in "
          + folder.getFullPathName() + "." + (notes.isEmpty() ? juce::String() : "\n\n" + notes.joinIntoString ("\n")), false);
    return true;
}

void AppSession::songsFromAnotherSet()
{
    const auto where = set().file != juce::File() ? set().file.getParentDirectory().getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    pickFiles (chooser, "Songs from another set", where, "*.hedronset",
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
               [this] (const juce::Array<juce::File>& picked) { if (picked.getFirst().exists()) songsFromSet (picked.getFirst()); });
}

void AppSession::songsFromSet (const juce::File& picked)
{
    const auto file = picked.isDirectory() ? setInFolder (picked) : picked;
    ShowSet other;
    juce::String error;
    if (file == juce::File() || ! loadSet (file, other, error)) { tell ("Couldn't open that set", error.isNotEmpty() ? error : juce::String ("There's no set in that folder."), true); return; }
    const auto songs = songsOf (other);
    if (songs.empty() && other.shelf.empty()) { tell ("No songs in it", "\"" + file.getFileNameWithoutExtension() + "\" has no songs.", false); return; }
    // which of them: the window asks (a sheet of the tube); with no window to ask, all of its songs
    if (pickSongsOf) { pickSongsOf (other, file.getFileNameWithoutExtension()); return; }
    std::vector<int> all;
    for (int i = 0; i < (int) songs.size(); ++i) all.push_back (i);
    addSongsFrom (other, all, {});
}

bool AppSession::addSongsFrom (const ShowSet& other, const std::vector<int>& songs, const std::vector<int>& shelved)
{
    Show otherShow;
    juce::String error;
    if (other.show.isNotEmpty()) Show::fromVar (juce::JSON::parse (other.show), otherShow, error);
    std::vector<ShowSet> alones;
    for (int k : songs) if (auto a = songAlone (other, otherShow, k); ! songsOf (a).empty()) alones.push_back (std::move (a));
    for (int k : shelved) if (juce::isPositiveAndBelow (k, (int) other.shelf.size())) alones.push_back (other.shelf[(size_t) k]);
    if (alones.empty()) return false;
    // their audio into this set's Media folder first (each file once), then the songs with it
    juce::Array<juce::File> files;
    for (const auto& a : alones)
        for (const auto& t : a.tracks)
            for (const auto& c : t.clips)
                if (c.file.isNotEmpty() && a.resolve (c.file).existsAsFile()) files.addIfNotAlreadyThere (a.resolve (c.file));
    copyIntoSet (files, [this, alones, files] (const juce::Array<juce::File>& placed)
    {
        auto moved = alones;
        for (auto& a : moved)
            for (auto& t : a.tracks)
                for (auto& c : t.clips)
                    if (const int i = files.indexOf (a.resolve (c.file)); i >= 0 && i < placed.size()) c.file = placed[i].getFullPathName();
        putSongsNow (moved);
    });
    return true;
}

bool AppSession::putSongsNow (const std::vector<ShowSet>& alones)
{
    juce::StringArray notes;
    const auto first = songsOf (alones.front())[0].name;
    const bool done = changeSongs (alones.size() == 1 ? "Add \"" + first + "\" from another set" : "Add " + juce::String ((int) alones.size()) + " songs from another set",
                                   [&] (ShowSet& s, Show& sh)
    {
        for (const auto& a : alones) if (putSong (s, sh, a, 1 << 20, &notes) < 0) return false;
        return true;
    });
    songNotes = notes;
    if (done && ! notes.isEmpty()) tell ("Songs added", notes.joinIntoString ("\n"), false);
    return done;
}


bool AppSession::lineUpRunning() const { return lineUpper != nullptr; }


void AppSession::copyIntoSet (const juce::Array<juce::File>& files, std::function<void (const juce::Array<juce::File>&)> then)
{
    std::vector<std::pair<juce::File, juce::File>> copies;
    juce::Array<juce::File> places;
    juce::int64 bytes = 0;
    for (const auto& f : files)
    {
        bool copy = false;
        auto to = mediaPlaceFor (set().file, f, copy);
        // (the same file twice in one go: copied once)
        for (const auto& [a, b] : copies) if (a == f) { to = b; copy = false; }
        if (copy) { copies.push_back ({ f, to }); bytes += f.getSize(); }
        places.add (to);
    }
    if (copies.empty()) { if (then) then (places); return; }
    notice ("Copying " + juce::String ((int) copies.size()) + (copies.size() == 1 ? " file (" : " files (") + megabytes (bytes)
            + ") into the set's Media folder...");
    auto t = std::make_unique<CopyThread> (*this, std::move (copies), std::move (places), std::move (then));
    t->startThread (juce::Thread::Priority::low);
    copiers.push_back (std::move (t));
    sendChangeMessage();
}

void AppSession::replaceClipAudio (int track, double position, const juce::String& file, std::function<void (juce::String)> done)
{
    if (replacer != nullptr) return;
    int clip = -1;
    if (juce::isPositiveAndBelow (track, (int) set().tracks.size()))
    {
        const auto& clips = set().tracks[(size_t) track].clips;
        for (int i = 0; i < (int) clips.size(); ++i)
            if (clips[(size_t) i].file == file && std::abs (clips[(size_t) i].position - position) < 1.0e-6) clip = i;
    }
    if (clip < 0) return;
    const auto oldFile = set().resolve (file);
    pickFiles (chooser, "The new recording to play instead of \"" + oldFile.getFileName() + "\" (the mix for the demo...)",
               oldFile.getParentDirectory().isDirectory() ? oldFile.getParentDirectory()
                   : set().file != juce::File() ? set().file.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
               audioWildcard(), juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
               [this, track, clip, done] (const juce::Array<juce::File>& picked)
    {
        if (picked.isEmpty() || replacer != nullptr) return;
        copyIntoSet ({ picked[0] }, [this, track, clip, done] (const juce::Array<juce::File>& placed)
        {
            if (replacer != nullptr || placed.isEmpty()) return;
            if (done) done ("Listening to \"" + placed[0].getFileName() + "\" to find where it matches the old recording...");
            replacer = std::make_unique<ReplaceThread> (*this, set(), track, clip, placed[0], done);
            replacer->startThread();
        });
    });
}

bool AppSession::hasOriginalSongs (const std::vector<int>& songs) const { return ! lineUpClips (set(), songs).empty(); }

void AppSession::lineUpWithClick (const std::vector<int>& songs)
{
    if (lineUpper != nullptr) return;
    auto clips = lineUpClips (set(), songs);
    if (clips.empty())
    {
        Boxes::say (juce::MessageBoxIconType::InfoIcon, "No original song",
            "There's no original song or drum recording to line up. A track's role says what it is: right-click it on the Set tab, or look at "
            "\"What is each track?\" in Setup, step 3.");
        return;
    }
    notice ("Listening to " + juce::String (clips.size()) + (clips.size() == 1 ? " recording" : " recordings") + " to line them up with the click...");
    lineUpper = std::make_unique<LineUpThread> (*this, set(), std::move (clips));
    lineUpper->startThread();
}

void AppSession::findMissingFiles()
{
    pickFiles (chooser, "The folder the missing audio files are in",
                                                   set().file != juce::File() ? set().file.getParentDirectory()
                                                                              : juce::File::getSpecialLocation (juce::File::userMusicDirectory), {},
               juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
               [this] (const juce::Array<juce::File>& picked)
    {
        const auto folder = picked.getFirst();
        if (! folder.isDirectory()) return;
        std::map<juce::String, juce::File> found;
        int seen = 0;
        for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
        {
            found.emplace (entry.getFile().getFileName().toLowerCase(), entry.getFile());
            if (++seen > 50000) break;   // someone picked the whole disk
        }
        auto exists = [] (const juce::File& f) { return f.existsAsFile(); };
        const int before = (int) missingFiles (set(), exists).size();
        int n = 0;
        auto copy = set();
        n = relink (copy, found, exists);
        if (n > 0) edit ("Find missing files", [&] (ShowSet& s) { relink (s, found, exists); });
        Boxes::say (n == before ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                n == before ? "All found" : "Not all found",
                                                "Found " + juce::String (n) + " of " + juce::String (before) + " missing files in \"" + folder.getFileName() + "\"."
                                                    + (n == before ? "" : "\nPress Find missing files... again for another folder."));
    });
}

} // namespace sl::app
