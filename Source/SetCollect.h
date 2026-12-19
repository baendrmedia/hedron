#pragma once

#include "AppSet.h"

namespace sl
{

/** Save as: the set as a folder that has everything it plays, to take to another computer.

        <name>/<name>.hedronset
        <name>/Media/<every audio file the set plays: the tracks' clips (muted ones too), the sample pads' files>
        <name>/Media/Cues/<the files of the set's own cue folder, when it has one (and its Recorded folder)>
        <name>/Media/Voice/<the voice Hedron keeps next to a saved set: made files, .voice, Recorded/>

    Every path in the saved set is relative ("Media/Track.wav"), so the folder opens anywhere. A file that is in the
    folder already isn't copied again; a file several clips play is copied once; two files of the same name get two
    names ("Track.wav", "Track (2).wav"). A file the set names that isn't there is listed, and the set keeps pointing
    at it where it was. The light show is inside the set file (the kick drum's logo too, as a picture in the show),
    so nothing else is needed.

    The copying is slow (the band's set is 600 MB) and runs away from the window: copyCollected reports how far it
    is and stops when asked. Each file is written as "<name>.hedronpart" first and named at the very end, so a copy
    that is stopped or fails leaves nothing behind in the folder, and a file that was there isn't touched until
    everything else is in. */
struct CollectPlan
{
    juce::File folder;                             // the set's folder: <where>/<name>
    juce::File setFile;                            // <folder>/<name>.hedronset
    struct Copy
    {
        juce::File from;
        juce::String to;                           // in the folder: "Media/Track.wav", "Media/Cues/one.wav"
        juce::int64 bytes = 0;
    };
    std::vector<Copy> copies;                      // each source once
    std::map<juce::String, juce::String> paths;    // a file's (or the cue folder's) full path -> its path in the saved set
    juce::StringArray missing;                     // what the set names that isn't there (full paths), each once
    juce::int64 totalBytes = 0;                    // of the copies
    int inFolder = 0;                              // files that are in the folder already (not copied)
};

/** The set's folder for a Save as that names `chosen` ("<where>/Post Void", with or without .hedronset). */
juce::File collectFolderFor (const juce::File& chosen);
/** What goes where. setFile: <folder>/<name>.hedronset. onDisk false (the zip): nothing is looked for in the
    target folder (it isn't made). Reads the disk (sizes, the cue folder's files): not on the message thread for a
    big set on a slow card. */
CollectPlan planCollect (const ShowSet&, const juce::File& setFile, bool onDisk = true);
/** The set's paths as they are in the folder: what was copied by the plan, anything else (missing, or added since
    the plan was made) relative when it is inside the folder, whole otherwise. set.file becomes plan.setFile. */
void relinkCollected (ShowSet&, const CollectPlan&);

struct CollectProgress
{
    int file = 0, files = 0;                       // the file being copied (1-based; files when done), of how many
    juce::int64 bytes = 0, total = 0;
};
/** "Copying 12 of 24 files, 310 of 597 MB..." (zip: "Packing ... into the zip..."). */
juce::String collectLine (const CollectProgress&, bool zip = false);
juce::String megabytes (juce::int64 bytes);       // "597 MB", "0.4 MB"

/** Copies the plan's files into its folder (making the folders). shouldGo is asked between pieces of a file: false
    stops it. progress is called from the calling thread as it goes. false: stopped, or failed (error says which
    file and why; empty when stopped); nothing it wrote stays, and folders it made are removed again if empty.
    written: the files it put in the folder (to remove if the set file can't be written after). */
bool copyCollected (const CollectPlan&, const std::function<bool()>& shouldGo,
                    const std::function<void (const CollectProgress&)>& progress, juce::String& error,
                    juce::StringArray* written = nullptr);
/** Removes files copyCollected wrote, and the plan's folders if that leaves them empty. */
void removeCollected (const CollectPlan&, const juce::StringArray& written);

/** The same folder as one .zip: "<name>/<name>.hedronset" and "<name>/Media/...". setText: the set as it is saved
    (relinkCollected, then setToText). The files are stored as they are (no compression: audio doesn't get much
    smaller, and it stays quick). Written as <zip>.hedronpart first, then named; stopped or failed leaves nothing. */
bool writeCollectedZip (const CollectPlan&, const juce::String& setText, const juce::File& zip,
                        const std::function<bool()>& shouldGo, const std::function<void (const CollectProgress&)>& progress,
                        juce::String& error);

/** plan + copy + the set file: what Save as does, in one go (the tests, the command line). false: nothing is left
    in the folder. `saved`: the set as it was saved (its paths in the folder). */
bool collectSet (const ShowSet&, const juce::File& setFile, CollectPlan& plan, ShowSet& saved, juce::String& error,
                 const std::function<bool()>& shouldGo = {}, const std::function<void (const CollectProgress&)>& progress = {});

/** A file added to a saved set (a song's audio, a pad's sound, a recording in place of another) is copied into the
    set's Media folder first, so the folder has everything the set plays and goes to another computer whole. Where it
    goes: the file itself when it is in the set's folder already (or the set isn't saved: no folder yet, its first
    save copies it), else <folder>/Media/<name>, or "<name> (2)" when another file of that name is there (the same
    file there already, as Save as left it: that one, not copied again). copy: it has to be copied there. */
juce::File mediaPlaceFor (const juce::File& setFile, const juce::File& file, bool& copy);

/** Copies file to `to` (as <to>.hedronpart first, named at the end; it gets its source's time, as Save as's copies).
    false: nothing is left behind. */
bool copyIntoMedia (const juce::File& file, const juce::File& to, juce::String& error);

/** The set in a set folder (dropped on the window, picked in Open): <folder>/<folder name>.hedronset, else the
    newest .hedronset in it. File() when it has none. */
juce::File setInFolder (const juce::File& folder);

} // namespace sl
