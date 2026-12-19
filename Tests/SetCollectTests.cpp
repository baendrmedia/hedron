// Save as: the set as a folder with every file it plays (Source/SetCollect.h). A made-up set with files in several
// folders; with HEDRON_RPP_FILES naming the band's Post Void project, the real set (600 MB, into HEDRON_COLLECT_DIR
// or the temp folder, removed afterwards).
#include "AppTests.h"
#include "../Source/SetCollect.h"
#include "../Source/RppImport.h"
#include "../Source/AppLogic.h"

using namespace sl;

namespace
{
bool bytesEqual (const juce::File& a, const juce::File& b)
{
    if (! a.existsAsFile() || ! b.existsAsFile() || a.getSize() != b.getSize()) return false;
    juce::FileInputStream x (a), y (b);
    if (x.failedToOpen() || y.failedToOpen()) return false;
    juce::HeapBlock<char> p (1 << 20), q (1 << 20);
    for (;;)
    {
        const int n = x.read (p, 1 << 20), m = y.read (q, 1 << 20);
        if (n != m) return false;
        if (n <= 0) return true;
        if (std::memcmp (p, q, (size_t) n) != 0) return false;
    }
}

void writeBytes (const juce::File& f, int size, int seed)
{
    f.getParentDirectory().createDirectory();
    juce::MemoryBlock m ((size_t) size);
    juce::Random r (seed);
    for (int i = 0; i < size; ++i) static_cast<char*> (m.getData())[i] = (char) r.nextInt (256);
    f.replaceWithData (m.getData(), m.getSize());
}

int filesIn (const juce::File& dir, const juce::String& pattern = "*")
{
    return dir.isDirectory() ? (int) dir.findChildFiles (juce::File::findFiles, true, pattern).size() : 0;
}

AudioClip clip (const juce::String& file, double at)
{
    AudioClip c;
    c.file = file;
    c.name = juce::File (file).getFileNameWithoutExtension();
    c.position = at;
    c.length = 10.0;
    return c;
}

/** Every path of the set, with what it is. */
std::vector<std::pair<juce::String, juce::String>> pathsOf (const ShowSet& s)
{
    std::vector<std::pair<juce::String, juce::String>> out;
    for (const auto& t : s.tracks)
        for (const auto& c : t.clips) out.push_back ({ t.name + "/" + c.name, c.file });
    for (const auto& p : s.samplePads) out.push_back ({ "pad " + p.name, p.file });
    out.push_back ({ "cues", s.cues.folder });
    return out;
}

void madeUpSet (int& failures)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-collect-test");
    root.deleteRecursively();
    root.createDirectory();

    // files in several folders: two of the same name, one played by two clips, one in the set's own folder, a pad,
    // the set's own cue folder (with a file that isn't a sound), one that isn't there
    const auto a = root.getChildFile ("Drive A/Post Void"), b = root.getChildFile ("Drive B/Banshee");
    writeBytes (a.getChildFile ("Track.wav"), 3'500'000, 1);   // more than one piece (1 MB): the copy is stopped in between
    writeBytes (b.getChildFile ("Track.wav"), 20'000, 2);
    writeBytes (a.getChildFile ("Click.wav"), 12'000, 3);
    writeBytes (root.getChildFile ("Pads/Bell.aiff"), 8'000, 4);
    writeBytes (root.getChildFile ("Voice/one.wav"), 1'000, 5);
    writeBytes (root.getChildFile ("Voice/Post Void.aiff"), 1'500, 6);
    root.getChildFile ("Voice/readme.txt").replaceWithText ("not a sound");
    writeBytes (root.getChildFile ("Sets/Old/Local/Guide.wav"), 4'000, 7);
    writeBytes (root.getChildFile ("Generated/beeps-Guide-1.wav"), 2'000, 8);

    ShowSet set;
    set.file = root.getChildFile ("Sets/Old/Old.hedronset");
    SetTrack song, click, guide, muted, helix;
    song.name = "Backing track";
    song.clips = { clip (a.getChildFile ("Track.wav").getFullPathName(), 0.0), clip (b.getChildFile ("Track.wav").getFullPathName(), 100.0) };
    click.name = "Click";
    click.role = Role::Click;
    click.clips = { clip (a.getChildFile ("Click.wav").getFullPathName(), 0.0), clip (a.getChildFile ("Click.wav").getFullPathName(), 100.0) };
    guide.name = "Guide";
    guide.role = Role::Cues;
    guide.clips = { clip ("Local/Guide.wav", 0.0), clip (root.getChildFile ("Generated/beeps-Guide-1.wav").getFullPathName(), 50.0),
                    clip (root.getChildFile ("Voice/one.wav").getFullPathName(), 60.0) };   // (a file of the cue folder: one copy)
    muted.name = "Muted";
    muted.muted = true;
    muted.clips = { clip (a.getChildFile ("Gone.wav").getFullPathName(), 0.0) };
    muted.clips.back().muted = true;
    helix.name = "Helix";
    helix.kind = SetTrack::Kind::Midi;
    set.tracks = { song, click, guide, muted, helix };
    set.samplePads.push_back ({ "Bell", root.getChildFile ("Pads/Bell.aiff").getFullPathName(), 1.0f, false, 'B', -1 });
    set.samplePads.push_back ({ "Nothing", {}, 1.0f, false, 0, -1 });
    set.cues.folder = root.getChildFile ("Voice").getFullPathName();
    set.show = "{\"songs\":[]}";
    juce::String error;
    APP_CHECK (saveSet (set, set.file, error));
    const auto oldText = set.file.loadFileAsString();
    const auto before = pathsOf (set);

    // the folder: copies, byte for byte, each file once; two names for the two Track.wav; the cues keep theirs
    const auto target = root.getChildFile ("Shared").getChildFile ("Post Void Gig").getChildFile ("Post Void Gig.hedronset");
    APP_CHECK (collectFolderFor (root.getChildFile ("Shared/Post Void Gig")) == target.getParentDirectory());
    APP_CHECK (collectFolderFor (root.getChildFile ("Shared/Post Void Gig.hedronset")) == target.getParentDirectory());
    APP_CHECK (collectFolderFor (root.getChildFile ("Shared/Set v1.2")).getFileName() == "Set v1.2");
    CollectPlan plan;
    ShowSet saved;
    std::vector<CollectProgress> steps;
    APP_CHECK (collectSet (set, target, plan, saved, error, {}, [&] (const CollectProgress& p) { steps.push_back (p); }));
    APP_CHECK (error.isEmpty());
    const auto folder = target.getParentDirectory();
    APP_CHECK (target.existsAsFile());
    APP_CHECK (plan.copies.size() == 8);   // Track x2, Click, Guide, beeps, Bell, and the cue folder's two sounds
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/Track.wav"), a.getChildFile ("Track.wav")));
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/Track (2).wav"), b.getChildFile ("Track.wav")));
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/Click.wav"), a.getChildFile ("Click.wav")));
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/Guide.wav"), root.getChildFile ("Sets/Old/Local/Guide.wav")));
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/beeps-Guide-1.wav"), root.getChildFile ("Generated/beeps-Guide-1.wav")));
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/Bell.aiff"), root.getChildFile ("Pads/Bell.aiff")));
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/Cues/one.wav"), root.getChildFile ("Voice/one.wav")));
    APP_CHECK (bytesEqual (folder.getChildFile ("Media/Cues/Post Void.aiff"), root.getChildFile ("Voice/Post Void.aiff")));
    APP_CHECK (! folder.getChildFile ("Media/Cues/readme.txt").exists());
    APP_CHECK (! folder.getChildFile ("Media/one.wav").exists());   // the clip shares the cue's copy
    APP_CHECK (filesIn (folder) == 9);   // the 8 copies and the set, nothing half-written
    APP_CHECK (filesIn (folder, "*.hedronpart") == 0);
    APP_CHECK (plan.missing.size() == 1 && plan.missing[0] == a.getChildFile ("Gone.wav").getFullPathName());
    // the progress: every file, the bytes up to the total
    APP_CHECK (! steps.empty() && steps.back().file == 8 && steps.back().files == 8 && steps.back().bytes == plan.totalBytes);
    APP_CHECK (collectLine ({ 12, 24, 310'000'000, 597'000'000 }) == "Copying 12 of 24 files, 310 of 597 MB...");
    APP_CHECK (collectLine ({ 1, 3, 400'000, 2'500'000 }) == "Copying 1 of 3 files, 0.4 of 2.5 MB...");

    // the saved set: every path relative, except the file that isn't there (it points where it was)
    ShowSet loaded;
    APP_CHECK (loadSet (target, loaded, error));
    APP_CHECK (loaded.tracks[0].clips[0].file == "Media/Track.wav");
    APP_CHECK (loaded.tracks[0].clips[1].file == "Media/Track (2).wav");
    APP_CHECK (loaded.tracks[1].clips[0].file == "Media/Click.wav" && loaded.tracks[1].clips[1].file == "Media/Click.wav");
    APP_CHECK (loaded.tracks[2].clips[0].file == "Media/Guide.wav");
    APP_CHECK (loaded.tracks[2].clips[2].file == "Media/Cues/one.wav");
    APP_CHECK (loaded.tracks[3].clips[0].file == a.getChildFile ("Gone.wav").getFullPathName());
    APP_CHECK (loaded.samplePads[0].file == "Media/Bell.aiff" && loaded.samplePads[1].file.isEmpty());
    APP_CHECK (loaded.cues.folder == "Media/Cues");
    APP_CHECK (loaded.show.contains ("songs"));
    for (const auto& [what, path] : pathsOf (loaded))
        if (path.isNotEmpty() && ! path.contains ("Gone"))
        {
            if (juce::File::isAbsolutePath (path)) std::printf ("  not relative: %s = %s\n", what.toRawUTF8(), path.toRawUTF8());
            APP_CHECK (! juce::File::isAbsolutePath (path));
        }
    // the set that was open is as it was, and so is its file
    APP_CHECK (pathsOf (set) == before);
    APP_CHECK (set.file.loadFileAsString() == oldText);

    // another computer: the folder somewhere else, under another name. Every file is found
    const auto moved = root.getChildFile ("Other computer/Gig folder");
    moved.getParentDirectory().createDirectory();
    APP_CHECK (folder.moveFileTo (moved));
    const auto movedSet = setInFolder (moved);
    APP_CHECK (movedSet == moved.getChildFile ("Post Void Gig.hedronset"));
    APP_CHECK (loadSet (movedSet, loaded, error));
    int found = 0;
    for (const auto& t : loaded.tracks)
        for (const auto& c : t.clips)
            if (! c.file.contains ("Gone")) { APP_CHECK (loaded.resolve (c.file).existsAsFile()); ++found; }
    APP_CHECK (found == 7);
    APP_CHECK (bytesEqual (loaded.resolve (loaded.tracks[0].clips[1].file), b.getChildFile ("Track.wav")));
    APP_CHECK (loaded.resolve (loaded.samplePads[0].file).existsAsFile());
    APP_CHECK (loaded.resolve (loaded.cues.folder).getChildFile ("one.wav").existsAsFile());
    APP_CHECK (app::missingFiles (loaded, [] (const juce::File& f) { return f.existsAsFile(); }).size() == 1);

    // Save as from there into its own folder: nothing is copied again
    {
        const auto again = planCollect (loaded, movedSet);
        APP_CHECK (again.copies.empty());
        APP_CHECK (again.inFolder == 7);   // (the cue folder is in it as a whole)
    }
    // the first set saved into that folder again (a set is there): the copies made before are kept, not doubled
    {
        const auto over = planCollect (set, movedSet);
        APP_CHECK (over.copies.empty());
        APP_CHECK (over.paths.at (b.getChildFile ("Track.wav").getFullPathName()) == "Media/Track (2).wav");
        // a file of that name that is another file: a new name, the one there isn't touched
        writeBytes (root.getChildFile ("Drive C/Click.wav"), 5'000, 9);
        auto other = set;
        other.tracks[1].clips[0].file = root.getChildFile ("Drive C/Click.wav").getFullPathName();
        const auto plan3 = planCollect (other, movedSet);
        APP_CHECK (plan3.copies.size() == 1 && plan3.copies[0].to == "Media/Click (2).wav");
    }

    // a set folder dropped or picked: the set in it
    APP_CHECK (setInFolder (moved) == movedSet);
    APP_CHECK (setInFolder (root.getChildFile ("Pads")) == juce::File());
    APP_CHECK (setInFolder (root.getChildFile ("Sets/Old")) == set.file);
    {
        const auto own = moved.getChildFile ("Gig folder.hedronset");
        APP_CHECK (saveSet (loaded, own, error));
        APP_CHECK (setInFolder (moved) == own);   // the one named like the folder first
        own.deleteFile();
    }

    // stopped halfway through the big file: nothing of it in the folder, no set file, the set as it was
    {
        const auto t2 = root.getChildFile ("Shared/Stopped/Stopped.hedronset");
        int pieces = 0;
        CollectPlan p2;
        ShowSet s2;
        const bool ok = collectSet (set, t2, p2, s2, error, [&] { return pieces < 2; }, [&] (const CollectProgress& p) { if (p.bytes > 0) ++pieces; });
        APP_CHECK (! ok);
        APP_CHECK (error.isEmpty());   // stopped is no failure to tell
        APP_CHECK (! t2.exists());
        APP_CHECK (! t2.getParentDirectory().exists());   // the folder it made is gone again
        APP_CHECK (pathsOf (set) == before);
        APP_CHECK (set.file.loadFileAsString() == oldText);
    }
    // stopped while saving over a set folder: the set file there and its files stay as they were
    {
        const auto there = movedSet.loadFileAsString();
        const int filesBefore = filesIn (moved);
        auto bigger = set;
        writeBytes (root.getChildFile ("Drive D/Long.wav"), 2'500'000, 10);
        bigger.tracks[0].clips.push_back (clip (root.getChildFile ("Drive D/Long.wav").getFullPathName(), 200.0));
        int pieces = 0;
        CollectPlan p2;
        ShowSet s2;
        APP_CHECK (! collectSet (bigger, movedSet, p2, s2, error, [&] { return pieces < 1; }, [&] (const CollectProgress& p) { if (p.bytes > 0) ++pieces; }));
        APP_CHECK (movedSet.loadFileAsString() == there);
        APP_CHECK (filesIn (moved) == filesBefore);
        APP_CHECK (filesIn (moved, "*.hedronpart") == 0);
    }
    // a folder that can't be written: says so, leaves nothing (not on Windows: it ignores a folder's read-only flag)
    {
        CollectPlan p2;
        ShowSet s2;
       #if ! JUCE_WINDOWS
        const auto locked = root.getChildFile ("Locked");
        locked.createDirectory();
        APP_CHECK (locked.setReadOnly (true));
        APP_CHECK (! collectSet (set, locked.getChildFile ("Set/Set.hedronset"), p2, s2, error));
        APP_CHECK (error.contains ("Can't"));
        APP_CHECK (! locked.getChildFile ("Set").exists());
        locked.setReadOnly (false);
       #endif
        // a file where the folder goes
        root.getChildFile ("Shared/Taken").replaceWithText ("a file");
        APP_CHECK (! collectSet (set, root.getChildFile ("Shared/Taken/Taken.hedronset"), p2, s2, error));
        APP_CHECK (error.contains ("Can't make the folder"));
        APP_CHECK (root.getChildFile ("Shared/Taken").existsAsFile());
    }
    // a file that went away after the plan: which one, and nothing left behind
    {
        const auto t3 = root.getChildFile ("Shared/Vanished/Vanished.hedronset");
        auto p3 = planCollect (set, t3);
        const auto gone = root.getChildFile ("Pads/Bell.aiff");
        const auto keep = root.getChildFile ("Pads/Bell.keep");
        gone.moveFileTo (keep);
        APP_CHECK (! copyCollected (p3, {}, {}, error));
        APP_CHECK (error.contains ("Bell.aiff") && error.contains ("isn't there"));
        APP_CHECK (! t3.getParentDirectory().exists());
        keep.moveFileTo (gone);
    }

    // the zip: the same folder in one file; unpacked anywhere, every file is found
    {
        const auto zipFile = root.getChildFile ("Shared/Post Void Gig.zip");
        const auto zplan = planCollect (set, zipFile.getSiblingFile ("Post Void Gig").getChildFile ("Post Void Gig.hedronset"), false);
        auto zset = set;
        relinkCollected (zset, zplan);
        CollectProgress last;
        APP_CHECK (writeCollectedZip (zplan, setToText (zset), zipFile, {}, [&] (const CollectProgress& p) { last = p; }, error));
        APP_CHECK (zipFile.existsAsFile() && ! juce::File (zipFile.getFullPathName() + ".hedronpart").exists());
        APP_CHECK (last.bytes == zplan.totalBytes && last.file == last.files);
        juce::ZipFile zip (zipFile);
        APP_CHECK (zip.getNumEntries() == 9);
        APP_CHECK (zip.getEntry ("Post Void Gig/Post Void Gig.hedronset") != nullptr);
        APP_CHECK (zip.getEntry ("Post Void Gig/Media/Track (2).wav") != nullptr);
        const auto unpacked = root.getChildFile ("Unzipped");
        APP_CHECK (zip.uncompressTo (unpacked).wasOk());
        const auto zs = setInFolder (unpacked.getChildFile ("Post Void Gig"));
        APP_CHECK (loadSet (zs, loaded, error));
        APP_CHECK (bytesEqual (loaded.resolve (loaded.tracks[0].clips[0].file), a.getChildFile ("Track.wav")));
        APP_CHECK (bytesEqual (loaded.resolve (loaded.tracks[0].clips[1].file), b.getChildFile ("Track.wav")));
        APP_CHECK (loaded.resolve (loaded.cues.folder).getChildFile ("Post Void.aiff").existsAsFile());
        // stopped: no zip
        const auto z2 = root.getChildFile ("Shared/Stopped.zip");
        int n = 0;
        APP_CHECK (! writeCollectedZip (zplan, setToText (zset), z2, [&] { return ++n < 3; }, {}, error));
        APP_CHECK (! z2.exists() && ! juce::File (z2.getFullPathName() + ".hedronpart").exists());
    }

    root.deleteRecursively();
}

/** The band's real set (HEDRON_RPP_FILES): imported, saved as a folder (all of its 600 MB), the folder renamed, opened
    again: every file there and the same as its source, the songs as they were. */
void realSets (int& failures)
{
    for (const auto& path : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("HEDRON_RPP_FILES", {}), ";", {}))
    {
        if (path.trim().isEmpty()) continue;
        const juce::File project (path.trim());
        ShowSet set;
        RppImportReport r;
        juce::String error;
        APP_CHECK (importRpp (project, set, r, error));
        const auto dirName = juce::SystemStats::getEnvironmentVariable ("HEDRON_COLLECT_DIR", {});
        const auto root = (dirName.isNotEmpty() ? juce::File (dirName) : juce::File::getSpecialLocation (juce::File::tempDirectory))
                              .getChildFile ("hedron-collect-real");
        root.deleteRecursively();
        const auto target = root.getChildFile ("Real set/Real set.hedronset");
        CollectPlan plan;
        ShowSet saved;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const bool ok = collectSet (set, target, plan, saved, error);
        APP_CHECK (ok);
        std::printf ("\nCollect %s: %d files, %s, %d missing, %.1f s%s\n", project.getFileName().toRawUTF8(), (int) plan.copies.size(),
                     megabytes (plan.totalBytes).toRawUTF8(), plan.missing.size(), (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0,
                     ok ? "" : (" FAILED: " + error).toRawUTF8());
        if (ok)
        {
            const auto moved = root.getChildFile ("Elsewhere/Renamed");
            moved.getParentDirectory().createDirectory();
            APP_CHECK (target.getParentDirectory().moveFileTo (moved));
            ShowSet back;
            APP_CHECK (loadSet (setInFolder (moved), back, error));
            // the songs, the tempo and everything but the paths: as imported
            auto expect = set;
            relinkCollected (expect, plan);
            expect.file = back.file;
            APP_CHECK (setToText (expect) == setToText (back));
            const auto songsA = app::songsOf (set), songsB = app::songsOf (back);
            APP_CHECK (songsA.size() == songsB.size() && ! songsA.empty());
            for (size_t i = 0; i < juce::jmin (songsA.size(), songsB.size()); ++i)
                APP_CHECK (songsA[i].name == songsB[i].name && songsA[i].start == songsB[i].start && songsA[i].end == songsB[i].end);
            int files = 0, same = 0, relative = 0;
            for (size_t t = 0; t < set.tracks.size(); ++t)
                for (size_t c = 0; c < set.tracks[t].clips.size(); ++c)
                {
                    const auto from = set.resolve (set.tracks[t].clips[c].file);
                    if (! from.existsAsFile()) continue;
                    ++files;
                    const auto& p = back.tracks[t].clips[c].file;
                    if (p.startsWith ("Media/")) ++relative;
                    if (bytesEqual (back.resolve (p), from)) ++same;
                }
            std::printf ("  %d clips with a file: %d relative, %d found byte for byte in the renamed folder; %d songs\n", files, relative, same, (int) songsB.size());
            APP_CHECK (files > 0 && same == files && relative == files);
            auto exists = [] (const juce::File& f) { return f.existsAsFile(); };
            APP_CHECK (app::missingFiles (back, exists).size() == app::missingFiles (set, exists).size());
        }
        root.deleteRecursively();
    }
}
} // namespace

/** A file added to a saved set goes into its Media folder (mediaPlaceFor, copyIntoMedia). */
void addedFiles (int& failures)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-media-tests");
    dir.deleteRecursively();
    const auto setFile = dir.getChildFile ("Gig/Gig.hedronset");
    const auto outside = dir.getChildFile ("Elsewhere/Song.wav"), inside = dir.getChildFile ("Gig/Stems/Kick.wav");
    writeBytes (outside, 5000, 1);
    writeBytes (inside, 3000, 2);
    bool copy = true;
    // not saved yet: linked where it is (its first save copies it)
    APP_CHECK (mediaPlaceFor ({}, outside, copy) == outside && ! copy);
    // in the set's folder already: where it is
    APP_CHECK (mediaPlaceFor (setFile, inside, copy) == inside && ! copy);
    // elsewhere: into Media
    const auto to = mediaPlaceFor (setFile, outside, copy);
    APP_CHECK (to == dir.getChildFile ("Gig/Media/Song.wav") && copy);
    juce::String error;
    APP_CHECK (copyIntoMedia (outside, to, error) && error.isEmpty());
    APP_CHECK (bytesEqual (outside, to) && ! juce::File (to.getFullPathName() + ".hedronpart").exists());
    // the same file again: the copy that's there
    APP_CHECK (mediaPlaceFor (setFile, outside, copy) == to && ! copy);
    // another file of the same name: a name of its own
    const auto other = dir.getChildFile ("Other/Song.wav");
    writeBytes (other, 7000, 3);
    const auto to2 = mediaPlaceFor (setFile, other, copy);
    APP_CHECK (to2 == dir.getChildFile ("Gig/Media/Song (2).wav") && copy);
    APP_CHECK (copyIntoMedia (other, to2, error) && bytesEqual (other, to2) && bytesEqual (outside, to));
    // linked relative to the set
    ShowSet set; set.file = setFile;
    APP_CHECK (app::storedPath (set, to2) == "Media/Song (2).wav");
    // a file that can't be copied: false, nothing left behind
    APP_CHECK (! copyIntoMedia (dir.getChildFile ("nope.wav"), dir.getChildFile ("Gig/Media/nope.wav"), error) && error.isNotEmpty());
    APP_CHECK (! dir.getChildFile ("Gig/Media/nope.wav").exists() && ! dir.getChildFile ("Gig/Media/nope.wav.hedronpart").exists());
    dir.deleteRecursively();
}

/** The voice Hedron keeps next to a saved set (Media/Voice: the made files, which voice made them, the recordings in
    Recorded) goes along with Save as, and into the zip. */
void setVoice (int& failures)
{
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hedron-collect-voice");
    root.deleteRecursively();
    const auto voice = root.getChildFile ("Old/Media/Voice");
    writeBytes (voice.getChildFile ("blutmond.aiff"), 3000, 1);
    writeBytes (voice.getChildFile ("Recorded/blutmond.wav"), 4000, 2);
    voice.getChildFile ("Recorded").getChildFile ("notes.txt").replaceWithText ("not a sound");
    voice.getChildFile (".voice").replaceWithText ("Ava (Premium)");
    ShowSet set;
    set.file = root.getChildFile ("Old/Old.hedronset");
    juce::String error;
    APP_CHECK (saveSet (set, set.file, error));
    CollectPlan plan;
    ShowSet saved;
    const auto target = root.getChildFile ("New/New.hedronset");
    APP_CHECK (collectSet (set, target, plan, saved, error));
    APP_CHECK (plan.copies.size() == 3);
    APP_CHECK (bytesEqual (root.getChildFile ("New/Media/Voice/blutmond.aiff"), voice.getChildFile ("blutmond.aiff")));
    APP_CHECK (bytesEqual (root.getChildFile ("New/Media/Voice/Recorded/blutmond.wav"), voice.getChildFile ("Recorded/blutmond.wav")));
    APP_CHECK (root.getChildFile ("New/Media/Voice/.voice").loadFileAsString() == "Ava (Premium)");
    APP_CHECK (! root.getChildFile ("New/Media/Voice/Recorded/notes.txt").exists());
    APP_CHECK (saved.cues.folder.isEmpty());
    // saved into its own folder again: nothing to copy
    CollectPlan again;
    APP_CHECK (collectSet (saved, target, again, saved, error) && again.copies.empty());
    root.deleteRecursively();
}

void runSetCollectTests (int& failures)
{
    addedFiles (failures);
    setVoice (failures);
    madeUpSet (failures);
    realSets (failures);
}
