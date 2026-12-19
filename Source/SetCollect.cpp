#include "SetCollect.h"

#include <set>

namespace sl
{

namespace
{
const juce::String kPart = ".hedronpart";

bool isAudioName (const juce::File& f) { return f.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg"); }

/** The same file as the one copied before (a Save as into the same folder again): same size, and the time it was
    last changed within 2 s (an SD card keeps it to 2 s). The copies get their source's time. */
bool sameFile (const juce::File& a, const juce::File& b)
{
    return a.getSize() == b.getSize()
        && std::abs (a.getLastModificationTime().toMilliseconds() - b.getLastModificationTime().toMilliseconds()) <= 2000;
}

/** A folder holds nothing (the Finder's own .DS_Store doesn't count). */
bool emptyFolder (const juce::File& dir)
{
    if (! dir.isDirectory()) return false;
    for (const auto& e : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
        if (e.getFile().getFileName() != ".DS_Store") return false;
    return true;
}

void removeIfEmpty (const juce::File& dir)
{
    if (! emptyFolder (dir)) return;
    dir.getChildFile (".DS_Store").deleteFile();
    dir.deleteFile();
}

juce::String mbNumber (juce::int64 bytes, juce::int64 scale)
{
    const double mb = (double) bytes / 1.0e6;
    return scale < 10'000'000 ? juce::String (mb, 1) : juce::String (juce::roundToInt (mb));
}
} // namespace

juce::File collectFolderFor (const juce::File& chosen)
{
    auto name = (chosen.hasFileExtension ("hedronset") ? chosen.getFileNameWithoutExtension() : chosen.getFileName()).trim();
    if (name.isEmpty()) name = "Set";
    return chosen.getParentDirectory().getChildFile (juce::File::createLegalFileName (name));
}

CollectPlan planCollect (const ShowSet& set, const juce::File& setFile, bool onDisk)
{
    CollectPlan plan;
    plan.setFile = setFile;
    plan.folder = setFile.getParentDirectory();
    std::set<juce::String> taken;   // the names given out in the folder, lower case (the Mac's and Windows' disks
                                    // don't tell "Track.wav" from "track.wav")
    auto relative = [&] (const juce::File& f) { return f.getRelativePathFrom (plan.folder).replaceCharacter ('\\', '/'); };
    auto inside = [&] (const juce::File& f) { return onDisk && f.isAChildOf (plan.folder); };

    // keepName: the cues are found by their names ("one.wav", "<song>.wav"): one of that name in the folder is replaced
    auto add = [&] (const juce::File& file, const juce::String& dir, bool keepName)
    {
        const auto key = file.getFullPathName();
        if (plan.paths.count (key) > 0) return;
        if (! file.existsAsFile()) { plan.missing.addIfNotAlreadyThere (key); return; }
        if (inside (file)) { plan.paths[key] = relative (file); ++plan.inFolder; return; }
        const auto stem = file.getFileNameWithoutExtension(), ext = file.getFileExtension();
        for (int n = 1;; ++n)
        {
            const auto rel = dir + "/" + (n == 1 ? file.getFileName() : stem + " (" + juce::String (n) + ")" + ext);
            if (taken.count (rel.toLowerCase()) > 0) continue;
            if (onDisk)
                if (const auto there = plan.folder.getChildFile (rel); there.exists())
                {
                    if (there.existsAsFile() && sameFile (there, file))
                    {
                        // copied there by an earlier Save as: kept
                        taken.insert (rel.toLowerCase());
                        plan.paths[key] = rel;
                        ++plan.inFolder;
                        return;
                    }
                    if (! keepName || ! there.existsAsFile()) continue;   // another file of that name: never touched
                }
            taken.insert (rel.toLowerCase());
            const auto bytes = file.getSize();
            plan.copies.push_back ({ file, rel, bytes });
            plan.totalBytes += bytes;
            plan.paths[key] = rel;
            return;
        }
    };

    // a voice folder's sounds and its recordings (Recorded), under `to`, each under its own name
    auto addVoiceFolder = [&] (const juce::File& dir, const juce::String& to)
    {
        for (const auto& [from, into] : { std::pair<juce::File, juce::String> { dir, to }, { dir.getChildFile ("Recorded"), to + "/Recorded" } })
        {
            if (! from.isDirectory()) continue;
            juce::Array<juce::File> files;
            for (const auto& e : juce::RangedDirectoryIterator (from, false, "*", juce::File::findFiles | juce::File::ignoreHiddenFiles))
                if (isAudioName (e.getFile())) files.add (e.getFile());
            files.sort();
            for (const auto& f : files) add (f, into, true);
        }
    };

    // the set's own cue folder first (its files keep their names), so a clip that plays one of them shares the copy
    if (set.cues.folder.isNotEmpty() && (set.file != juce::File() || juce::File::isAbsolutePath (set.cues.folder)))
    {
        const auto dir = set.resolve (set.cues.folder);
        if (inside (dir) || (onDisk && dir == plan.folder))
            plan.paths[dir.getFullPathName()] = dir == plan.folder ? juce::String (".") : relative (dir);
        else if (dir.isDirectory())
        {
            plan.paths[dir.getFullPathName()] = "Media/Cues";
            addVoiceFolder (dir, "Media/Cues");
        }
        else
            plan.missing.addIfNotAlreadyThere (dir.getFullPathName());
    }
    // the voice Hedron keeps next to a saved set (Media/Voice): the files the computer's voice made (and which voice
    // that was), and the band's own recordings in its Recorded folder
    if (set.cues.folder.isEmpty() && set.file != juce::File())
        if (const auto voice = set.file.getParentDirectory().getChildFile ("Media").getChildFile ("Voice"); voice.isDirectory() && ! inside (voice))
        {
            addVoiceFolder (voice, "Media/Voice");
            if (const auto made = voice.getChildFile (".voice"); made.existsAsFile()) add (made, "Media/Voice", true);
        }

    auto addPath = [&] (const juce::String& p)
    {
        if (p.isEmpty()) return;
        if (set.file == juce::File() && ! juce::File::isAbsolutePath (p)) { plan.missing.addIfNotAlreadyThere (p); return; }
        add (set.resolve (p), "Media", false);
    };
    for (const auto& t : set.tracks)
        for (const auto& c : t.clips) addPath (c.file);   // every track's, muted ones and muted clips too
    for (const auto& p : set.samplePads) addPath (p.file);
    for (const auto& d : set.drums) addPath (d.file);
    for (const auto& song : set.shelf)                    // the songs on the shelf (their paths are the set's)
        for (const auto& t : song.tracks)
            for (const auto& c : t.clips) addPath (c.file);
    return plan;
}

void relinkCollected (ShowSet& set, const CollectPlan& plan)
{
    auto fix = [&] (juce::String& p)
    {
        if (p.isEmpty()) return;
        if (set.file == juce::File() && ! juce::File::isAbsolutePath (p)) return;   // (nowhere to find it from)
        const auto f = set.resolve (p);
        if (const auto it = plan.paths.find (f.getFullPathName()); it != plan.paths.end()) { p = it->second; return; }
        p = f.isAChildOf (plan.folder) ? f.getRelativePathFrom (plan.folder).replaceCharacter ('\\', '/') : f.getFullPathName();
    };
    for (auto& t : set.tracks)
        for (auto& c : t.clips) fix (c.file);
    for (auto& p : set.samplePads) fix (p.file);
    for (auto& d : set.drums) fix (d.file);
    for (auto& song : set.shelf)
    {
        for (auto& t : song.tracks)
            for (auto& c : t.clips) fix (c.file);
        song.file = plan.setFile;
    }
    fix (set.cues.folder);
    set.file = plan.setFile;
}

juce::String megabytes (juce::int64 bytes) { return mbNumber (bytes, bytes) + " MB"; }

juce::String collectLine (const CollectProgress& p, bool zip)
{
    return juce::String (zip ? "Packing " : "Copying ") + juce::String (juce::jmin (p.file, p.files)) + " of " + juce::String (p.files)
           + (p.files == 1 ? " file, " : " files, ") + mbNumber (p.bytes, p.total) + " of " + mbNumber (p.total, p.total) + " MB"
           + (zip ? " into the zip..." : "...");
}

bool copyCollected (const CollectPlan& plan, const std::function<bool()>& shouldGo,
                    const std::function<void (const CollectProgress&)>& progress, juce::String& error, juce::StringArray* written)
{
    error.clear();
    std::vector<juce::File> madeDirs;              // made here: removed again if this doesn't finish
    juce::StringArray parts, placed;
    auto cleanUp = [&]
    {
        for (const auto& p : parts) juce::File (p).deleteFile();
        for (const auto& p : placed) juce::File (p).deleteFile();
        for (auto it = madeDirs.rbegin(); it != madeDirs.rend(); ++it) removeIfEmpty (*it);
    };
    auto fail = [&] (const juce::String& why) { error = why; cleanUp(); return false; };
    auto makeDir = [&] (const juce::File& dir)
    {
        std::vector<juce::File> chain;
        for (auto d = dir; ! d.isDirectory() && d != d.getParentDirectory(); d = d.getParentDirectory()) chain.push_back (d);
        for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        {
            if (it->exists()) return false;   // a file where the folder goes
            if (it->createDirectory().failed()) return false;
            madeDirs.push_back (*it);
        }
        return true;
    };
    auto stopped = [&] { return shouldGo && ! shouldGo(); };

    if (! makeDir (plan.folder))
        return fail ("Can't make the folder \"" + plan.folder.getFullPathName() + "\" (is the disk write-protected, or is there a file of that name?).");
    // room for it all? (said now, not after 500 MB)
    if (const auto free = plan.folder.getBytesFreeOnVolume(); free > 0 && free < plan.totalBytes + 1'000'000)
        return fail ("Not enough room on the disk: the files need " + megabytes (plan.totalBytes) + ", " + megabytes (free) + " are free.");
    // a file can be written there?
    {
        const auto probe = plan.folder.getNonexistentChildFile ("write test", kPart, false);
        if (! probe.create().wasOk())
            return fail ("Can't write in \"" + plan.folder.getFullPathName() + "\" (is the disk write-protected?).");
        probe.deleteFile();
    }

    CollectProgress pr { 0, (int) plan.copies.size(), 0, plan.totalBytes };
    juce::HeapBlock<char> buffer (1 << 20);
    for (size_t i = 0; i < plan.copies.size(); ++i)
    {
        const auto& c = plan.copies[i];
        pr.file = (int) i + 1;
        if (progress) progress (pr);
        if (stopped()) return fail ({});
        const auto dest = plan.folder.getChildFile (c.to);
        if (! makeDir (dest.getParentDirectory()))
            return fail ("Can't make the folder \"" + dest.getParentDirectory().getFullPathName() + "\".");
        const auto part = dest.getSiblingFile (dest.getFileName() + kPart);
        part.deleteFile();
        // the copy, in its own scope: the files are closed before anything is deleted (Windows can't delete an open file)
        bool halted = false;
        const auto problem = [&]() -> juce::String
        {
            std::unique_ptr<juce::FileInputStream> in (c.from.createInputStream());
            if (in == nullptr || in->failedToOpen())
                return "Can't read \"" + c.from.getFullPathName() + "\"" + (c.from.existsAsFile() ? juce::String() : juce::String (": it isn't there any more")) + ".";
            juce::FileOutputStream out (part);
            if (out.failedToOpen())
                return "Can't write \"" + dest.getFullPathName() + "\": " + out.getStatus().getErrorMessage();
            parts.add (part.getFullPathName());
            for (;;)
            {
                if (stopped()) { halted = true; return {}; }
                const auto n = in->read (buffer, 1 << 20);
                if (n < 0) return "Can't read \"" + c.from.getFullPathName() + "\".";
                if (n == 0) break;
                if (! out.write (buffer, (size_t) n))
                    return "Can't write \"" + dest.getFullPathName() + "\" (is the disk full?).";
                pr.bytes += n;
                if (progress) progress (pr);
            }
            out.flush();
            if (out.getStatus().failed())
                return "Can't write \"" + dest.getFullPathName() + "\": " + out.getStatus().getErrorMessage() + " (is the disk full?)";
            return {};
        }();
        if (halted || problem.isNotEmpty()) return fail (problem);
    }

    // everything is there: the copies get their names (quick: on the same disk)
    for (const auto& c : plan.copies)
    {
        const auto dest = plan.folder.getChildFile (c.to);
        const juce::File part (dest.getFullPathName() + kPart);
        if (! part.moveFileTo (dest))
            return fail ("Can't name the copy \"" + dest.getFullPathName() + "\".");
        parts.removeString (part.getFullPathName());
        placed.add (dest.getFullPathName());
        dest.setLastModificationTime (c.from.getLastModificationTime());   // (so a Save as here again knows it)
    }
    pr.file = pr.files;
    if (progress) progress (pr);
    if (written != nullptr) written->addArray (placed);
    return true;
}

void removeCollected (const CollectPlan& plan, const juce::StringArray& written)
{
    for (const auto& f : written) juce::File (f).deleteFile();
    removeIfEmpty (plan.folder.getChildFile ("Media").getChildFile ("Cues").getChildFile ("Recorded"));
    removeIfEmpty (plan.folder.getChildFile ("Media").getChildFile ("Cues"));
    removeIfEmpty (plan.folder.getChildFile ("Media").getChildFile ("Voice").getChildFile ("Recorded"));
    removeIfEmpty (plan.folder.getChildFile ("Media").getChildFile ("Voice"));
    removeIfEmpty (plan.folder.getChildFile ("Media"));
    removeIfEmpty (plan.folder);
}

namespace
{
/** A file read into the zip, a piece at a time: counts what has been read, and stops (reads fail) when asked. */
struct ZipSource final : juce::InputStream
{
    ZipSource (const juce::File& f, int i, std::function<bool (int index, juce::int64 bytes)> r)
        : file (f), index (i), report (std::move (r)) {}

    juce::int64 getTotalLength() override { return file.getSize(); }
    bool isExhausted() override { return open() == nullptr || in->isExhausted(); }
    juce::int64 getPosition() override { return in != nullptr ? in->getPosition() : 0; }
    bool setPosition (juce::int64 p) override { return open() != nullptr && in->setPosition (p); }
    int read (void* dest, int bytes) override
    {
        if (open() == nullptr) { failed = true; return -1; }
        const int n = in->read (dest, juce::jmin (bytes, 1 << 20));
        if (n < 0) { failed = true; return -1; }
        if (! report (index, n)) { return -1; }   // stopped
        return n;
    }

    juce::FileInputStream* open()
    {
        if (in == nullptr && ! failed)
        {
            in = file.createInputStream();
            if (in == nullptr || in->failedToOpen()) { in.reset(); failed = true; }
        }
        return in.get();
    }

    const juce::File file;
    const int index;
    std::function<bool (int, juce::int64)> report;
    std::unique_ptr<juce::FileInputStream> in;
    bool failed = false;
};
} // namespace

bool writeCollectedZip (const CollectPlan& plan, const juce::String& setText, const juce::File& zip,
                        const std::function<bool()>& shouldGo, const std::function<void (const CollectProgress&)>& progress,
                        juce::String& error)
{
    error.clear();
    if (plan.totalBytes > 4'000'000'000LL)
    {
        error = "The files are " + megabytes (plan.totalBytes) + ", more than a zip holds (4 GB). Use Save as: it makes the same as a folder.";
        return false;
    }
    if (const auto free = zip.getParentDirectory().getBytesFreeOnVolume(); free > 0 && free < plan.totalBytes + 1'000'000)
    {
        error = "Not enough room on the disk: the zip needs " + megabytes (plan.totalBytes) + ", " + megabytes (free) + " are free.";
        return false;
    }
    const auto root = plan.folder.getFileName() + "/";
    juce::ZipFile::Builder builder;
    builder.addEntry (std::make_unique<juce::MemoryInputStream> (setText.toRawUTF8(), setText.getNumBytesAsUTF8(), true), 9,
                      root + plan.setFile.getFileName(), juce::Time::getCurrentTime());
    CollectProgress pr { 0, (int) plan.copies.size(), 0, plan.totalBytes };
    bool stopped = false;
    std::vector<ZipSource*> sources;
    auto report = [&] (int index, juce::int64 bytes)
    {
        if (shouldGo && ! shouldGo()) { stopped = true; return false; }
        pr.file = index + 1;
        pr.bytes += bytes;
        if (progress) progress (pr);
        return true;
    };
    for (size_t i = 0; i < plan.copies.size(); ++i)
    {
        auto source = std::make_unique<ZipSource> (plan.copies[i].from, (int) i, report);
        sources.push_back (source.get());
        builder.addEntry (std::move (source), 0, root + plan.copies[i].to, plan.copies[i].from.getLastModificationTime());
    }

    const juce::File part (zip.getFullPathName() + kPart);
    part.deleteFile();
    bool ok = false;
    {
        juce::FileOutputStream out (part);
        if (out.failedToOpen())
        {
            error = "Can't write \"" + zip.getFullPathName() + "\": " + out.getStatus().getErrorMessage();
            return false;
        }
        ok = builder.writeToStream (out, nullptr);
        out.flush();
        if (ok && out.getStatus().failed())
        {
            ok = false;
            error = "Can't write \"" + zip.getFullPathName() + "\": " + out.getStatus().getErrorMessage() + " (is the disk full?)";
        }
    }
    if (ok && ! part.moveFileTo (zip)) { ok = false; error = "Can't name the zip \"" + zip.getFullPathName() + "\"."; }
    if (! ok)
    {
        part.deleteFile();
        if (error.isEmpty() && ! stopped)
            for (auto* s : sources)
                if (s->failed) { error = "Can't read \"" + s->file.getFullPathName() + "\"."; break; }
        if (error.isEmpty() && ! stopped) error = "Can't write \"" + zip.getFullPathName() + "\".";
        return false;
    }
    pr.file = pr.files;
    if (progress) progress (pr);
    return true;
}

bool collectSet (const ShowSet& set, const juce::File& setFile, CollectPlan& plan, ShowSet& saved, juce::String& error,
                 const std::function<bool()>& shouldGo, const std::function<void (const CollectProgress&)>& progress)
{
    plan = planCollect (set, setFile);
    juce::StringArray written;
    if (! copyCollected (plan, shouldGo, progress, error, &written)) return false;
    saved = set;
    relinkCollected (saved, plan);
    if (! saveSet (saved, setFile, error))
    {
        removeCollected (plan, written);
        return false;
    }
    return true;
}

juce::File setInFolder (const juce::File& folder)
{
    if (! folder.isDirectory()) return {};
    if (const auto own = folder.getChildFile (folder.getFileName() + ".hedronset"); own.existsAsFile()) return own;
    juce::File newest;
    for (const auto& e : juce::RangedDirectoryIterator (folder, false, "*.hedronset", juce::File::findFiles | juce::File::ignoreHiddenFiles))
        if (newest == juce::File() || e.getFile().getLastModificationTime() > newest.getLastModificationTime()) newest = e.getFile();
    return newest;
}

juce::File mediaPlaceFor (const juce::File& setFile, const juce::File& file, bool& copy)
{
    copy = false;
    if (setFile == juce::File() || ! file.existsAsFile()) return file;
    const auto folder = setFile.getParentDirectory();
    if (file.isAChildOf (folder)) return file;
    const auto media = folder.getChildFile ("Media");
    auto to = media.getChildFile (file.getFileName());
    for (int n = 2; to.exists(); ++n)
    {
        if (to.existsAsFile() && sameFile (file, to)) return to;   // copied before
        to = media.getChildFile (file.getFileNameWithoutExtension() + " (" + juce::String (n) + ")" + file.getFileExtension());
    }
    copy = true;
    return to;
}

bool copyIntoMedia (const juce::File& file, const juce::File& to, juce::String& error)
{
    if (! to.getParentDirectory().createDirectory()) { error = "Hedron couldn't make the folder " + to.getParentDirectory().getFullPathName(); return false; }
    const juce::File part (to.getFullPathName() + ".hedronpart");
    part.deleteFile();
    if (! file.copyFileTo (part)) { part.deleteFile(); error = "Hedron couldn't copy " + file.getFileName() + " into " + to.getParentDirectory().getFullPathName(); return false; }
    part.setLastModificationTime (file.getLastModificationTime());
    if (! part.moveFileTo (to)) { part.deleteFile(); error = "Hedron couldn't name the copy " + to.getFileName(); return false; }
    to.setLastModificationTime (file.getLastModificationTime());
    return true;
}

} // namespace sl
