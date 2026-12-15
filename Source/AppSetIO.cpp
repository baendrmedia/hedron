#include "AppSet.h"

namespace sl
{

/** The .hedronset file: one JSON object,
        { "format": "hedronset", "version": 1, "masterVolume", "masterOutputs", "tempo", "markers", "tracks",
          "metronome", "cues", "samplePads", "drumTriggers", "drumPlugin", "songOptions", "darkBeforeFirstSong", "countIns", "say", "show", "shelf" }
    A song option's "atEnd": "between" (the default, left out), "hold" or "blackout".
    "shelf": the songs put on the shelf, each a set of this kind with one song (without a shelf of its own).
    Paths (clip files, the cue folder) are stored exactly as the set holds them, so relative stays relative.
    Missing fields load as the structs' defaults, so older or hand-written files open.

    Notes are stored compactly, as flat arrays of numbers per MIDI item (thousands of notes stay fast and small):
        "notes": [ start, end, pitch, velocity, muted(0/1),  start, end, pitch, velocity, muted, ... ]
        "ccs":   [ time, number, value, status,  time, number, value, status, ... ]
    The show is embedded as a JSON object when the string parses, else kept as a string. */

namespace
{
constexpr int kFormatVersion = 1;

template <typename T>
T getOr (const juce::var& obj, const char* key, T fallback)
{
    auto v = obj.getProperty (key, juce::var());
    if (v.isVoid()) return fallback;
    if constexpr (std::is_same_v<T, bool>)  return (bool) v;
    else if constexpr (std::is_same_v<T, int>) return (int) v;
    else if constexpr (std::is_same_v<T, float>) return (float) (double) v;
    else if constexpr (std::is_same_v<T, double>) return (double) v;
    else return T (v.toString());
}

juce::var outputsToVar (const std::vector<TrackOutput>& outs)
{
    juce::Array<juce::var> a;
    for (auto& o : outs)
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("channel", o.channel);
        d->setProperty ("mono", o.mono);
        d->setProperty ("gain", (double) o.gain);
        a.add (juce::var (d));
    }
    return a;
}

void outputsFromVar (const juce::var& parent, const char* key, std::vector<TrackOutput>& outs)
{
    auto v = parent.getProperty (key, juce::var());
    auto* a = v.getArray();
    if (a == nullptr) return;                      // absent: keep the default
    outs.clear();
    for (auto& e : *a)
    {
        TrackOutput o;
        o.channel = getOr (e, "channel", 0);
        o.mono = getOr (e, "mono", false);
        o.gain = getOr (e, "gain", 1.0f);
        outs.push_back (o);
    }
}

juce::String kindName (SetTrack::Kind k)
{
    return k == SetTrack::Kind::Midi ? "midi" : k == SetTrack::Kind::Hedron ? "hedron" : "audio";
}

Role roleFromName (const juce::String& s)
{
    for (auto r : kRolesListed)
        if (s.equalsIgnoreCase (roleKey (r)) || s.equalsIgnoreCase (roleName (r))) return r;
    return Role::Song;
}

SetTrack::Kind kindFromName (const juce::String& s)
{
    auto l = s.toLowerCase();
    return l == "midi" ? SetTrack::Kind::Midi : l == "hedron" ? SetTrack::Kind::Hedron : SetTrack::Kind::Audio;
}

juce::var itemToVar (const TimelineItem& it)
{
    auto* d = new juce::DynamicObject();
    d->setProperty ("name", it.name);
    d->setProperty ("start", it.start);
    d->setProperty ("end", it.end);
    juce::Array<juce::var> notes, ccs;
    notes.ensureStorageAllocated ((int) it.notes.size() * 5);
    for (auto& n : it.notes)
    {
        notes.add (n.start); notes.add (n.end); notes.add (n.pitch); notes.add (n.velocity); notes.add (n.muted ? 1 : 0);
    }
    for (auto& c : it.ccs)
    {
        ccs.add (c.time); ccs.add (c.number); ccs.add (c.value); ccs.add (c.status);
    }
    d->setProperty ("notes", notes);
    d->setProperty ("ccs", ccs);
    return juce::var (d);
}

TimelineItem itemFromVar (const juce::var& v)
{
    TimelineItem it;
    it.name = getOr<juce::String> (v, "name", {});
    it.start = getOr (v, "start", 0.0);
    it.end = getOr (v, "end", 0.0);
    if (auto* a = v.getProperty ("notes", juce::var()).getArray())
    {
        it.notes.reserve ((size_t) a->size() / 5);
        for (int i = 0; i + 4 < a->size(); i += 5)
        {
            TimelineNote n;
            n.start = (double) a->getReference (i);
            n.end = (double) a->getReference (i + 1);
            n.pitch = (int) a->getReference (i + 2);
            n.velocity = (int) a->getReference (i + 3);
            n.muted = (int) a->getReference (i + 4) != 0;
            it.notes.push_back (n);
        }
    }
    if (auto* a = v.getProperty ("ccs", juce::var()).getArray())
        for (int i = 0; i + 3 < a->size(); i += 4)
        {
            TimelineCC c;
            c.time = (double) a->getReference (i);
            c.number = (int) a->getReference (i + 1);
            c.value = (int) a->getReference (i + 2);
            c.status = (int) a->getReference (i + 3);
            it.ccs.push_back (c);
        }
    return it;
}

juce::var clipToVar (const AudioClip& c)
{
    auto* d = new juce::DynamicObject();
    d->setProperty ("file", c.file);
    d->setProperty ("name", c.name);
    d->setProperty ("position", c.position);
    d->setProperty ("length", c.length);
    d->setProperty ("offset", c.offset);
    d->setProperty ("rate", c.rate);
    if (! c.keepPitch) d->setProperty ("keepPitch", false);
    d->setProperty ("gain", (double) c.gain);
    d->setProperty ("fadeIn", c.fadeIn);
    d->setProperty ("fadeOut", c.fadeOut);
    d->setProperty ("loop", c.loop);
    d->setProperty ("muted", c.muted);
    return juce::var (d);
}

AudioClip clipFromVar (const juce::var& v)
{
    AudioClip c;
    c.file = getOr<juce::String> (v, "file", {});
    c.name = getOr<juce::String> (v, "name", {});
    c.position = getOr (v, "position", 0.0);
    c.length = getOr (v, "length", 0.0);
    c.offset = getOr (v, "offset", 0.0);
    c.rate = getOr (v, "rate", 1.0);
    c.keepPitch = getOr (v, "keepPitch", true);   // (a set from before: REAPER's own way)
    c.gain = getOr (v, "gain", 1.0f);
    c.fadeIn = getOr (v, "fadeIn", 0.0);
    c.fadeOut = getOr (v, "fadeOut", 0.0);
    c.loop = getOr (v, "loop", false);
    c.muted = getOr (v, "muted", false);
    return c;
}

juce::var trackToVar (const SetTrack& t)
{
    auto* d = new juce::DynamicObject();
    d->setProperty ("name", t.name);
    d->setProperty ("kind", kindName (t.kind));
    d->setProperty ("volume", (double) t.volume);
    d->setProperty ("pan", (double) t.pan);
    d->setProperty ("muted", t.muted);
    d->setProperty ("role", juce::String (roleKey (t.role)));
    d->setProperty ("ownOutputs", t.ownOutputs);
    d->setProperty ("toMaster", t.toMaster);
    d->setProperty ("outputs", outputsToVar (t.outputs));
    d->setProperty ("midiDevice", t.midiDevice);
    d->setProperty ("reaperMidiOut", t.reaperMidiOut);
    d->setProperty ("midiChannel", t.midiChannel);
    if (t.sendClock) d->setProperty ("sendClock", true);
    if (t.playOffset != 0.0) d->setProperty ("playOffset", t.playOffset);
    juce::Array<juce::var> clips, items;
    for (auto& c : t.clips) clips.add (clipToVar (c));
    for (auto& i : t.midiItems) items.add (itemToVar (i));
    d->setProperty ("clips", clips);
    d->setProperty ("midiItems", items);
    return juce::var (d);
}

SetTrack trackFromVar (const juce::var& v)
{
    SetTrack t;
    t.name = getOr<juce::String> (v, "name", {});
    t.kind = kindFromName (getOr<juce::String> (v, "kind", "audio"));
    t.volume = getOr (v, "volume", 1.0f);
    t.pan = getOr (v, "pan", 0.0f);
    t.muted = getOr (v, "muted", false);
    t.role = roleFromName (getOr<juce::String> (v, "role", "Song"));
    t.ownOutputs = getOr (v, "ownOutputs", false);
    t.toMaster = getOr (v, "toMaster", true);
    outputsFromVar (v, "outputs", t.outputs);
    t.midiDevice = getOr<juce::String> (v, "midiDevice", {});
    t.reaperMidiOut = getOr (v, "reaperMidiOut", -1);
    t.midiChannel = getOr (v, "midiChannel", 0);
    t.sendClock = getOr (v, "sendClock", false);
    t.playOffset = getOr (v, "playOffset", 0.0);
    if (auto* a = v.getProperty ("clips", juce::var()).getArray())
        for (auto& c : *a) t.clips.push_back (clipFromVar (c));
    if (auto* a = v.getProperty ("midiItems", juce::var()).getArray())
        for (auto& i : *a) t.midiItems.push_back (itemFromVar (i));
    return t;
}

juce::var markerToVar (const TimelineMarker& m)
{
    auto* d = new juce::DynamicObject();
    d->setProperty ("time", m.time);
    d->setProperty ("end", m.end);
    d->setProperty ("region", m.region);
    d->setProperty ("number", m.number);
    d->setProperty ("name", m.name);
    d->setProperty ("colour", m.colour);
    return juce::var (d);
}

TimelineMarker markerFromVar (const juce::var& v)
{
    TimelineMarker m;
    m.time = getOr (v, "time", 0.0);
    m.end = getOr (v, "end", 0.0);
    m.region = getOr (v, "region", false);
    m.number = getOr (v, "number", 0);
    m.name = getOr<juce::String> (v, "name", {});
    m.colour = getOr (v, "colour", 0);
    return m;
}

juce::var tempoToVar (const TempoMap& tm)
{
    juce::Array<juce::var> a;
    for (auto& p : tm.points())
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("time", p.time);
        d->setProperty ("bpm", p.bpm);
        d->setProperty ("num", p.num);
        d->setProperty ("den", p.den);
        d->setProperty ("linear", p.linear);
        if (p.barPhase >= 0.0) d->setProperty ("barPhase", p.barPhase);
        a.add (juce::var (d));
    }
    return a;
}

juce::var showToVar (const juce::String& show)
{
    juce::var parsed;
    if (show.trim().isNotEmpty() && juce::JSON::parse (show, parsed).wasOk() && parsed.isObject())
        return parsed;
    return show;
}

bool failWith (juce::String& error, const juce::String& msg) { error = msg; return false; }
} // namespace

bool saveSet (const ShowSet& set, const juce::File& file, juce::String& error)
{
    return writeSetText (setToText (set), file, error);
}

juce::var setToVar (const ShowSet& set);

juce::String setToText (const ShowSet& set)
{
    return juce::JSON::toString (setToVar (set), false);
}

juce::var setToVar (const ShowSet& set)
{
    auto* root = new juce::DynamicObject();
    juce::var rootVar (root);
    root->setProperty ("format", "hedronset");
    root->setProperty ("version", kFormatVersion);
    root->setProperty ("masterVolume", (double) set.masterVolume);
    if (std::abs (set.outputVolume - 1.0f) > 1.0e-6f) root->setProperty ("outputVolume", (double) set.outputVolume);
    root->setProperty ("masterOutputs", outputsToVar (set.masterOutputs));
    root->setProperty ("tempo", tempoToVar (set.tempo));

    juce::Array<juce::var> markers, tracks;
    for (auto& m : set.markers) markers.add (markerToVar (m));
    for (auto& t : set.tracks) tracks.add (trackToVar (t));
    root->setProperty ("markers", markers);
    root->setProperty ("tracks", tracks);

    auto* met = new juce::DynamicObject();
    met->setProperty ("on", set.metronome.on);
    met->setProperty ("countInOnly", set.metronome.countInOnly);
    met->setProperty ("volume", (double) set.metronome.volume);
    met->setProperty ("sound", set.metronome.sound);
    met->setProperty ("accent", set.metronome.accent);
    met->setProperty ("subdivision", set.metronome.subdivision);
    root->setProperty ("metronome", juce::var (met));

    auto* cues = new juce::DynamicObject();
    cues->setProperty ("on", set.cues.on);
    cues->setProperty ("songNames", set.cues.songNames);
    cues->setProperty ("countIn", set.cues.countIn);
    if (set.cues.countBeeps) cues->setProperty ("countInSound", "beeps");
    cues->setProperty ("partNames", set.cues.partNames);
    cues->setProperty ("folder", set.cues.folder);
    cues->setProperty ("leadBeats", set.cues.leadBeats);
    cues->setProperty ("volume", (double) set.cues.volume);
    root->setProperty ("cues", juce::var (cues));

    juce::Array<juce::var> pads;
    for (auto& p : set.samplePads)
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("name", p.name);
        d->setProperty ("file", p.file);
        d->setProperty ("gain", (double) p.gain);
        d->setProperty ("hold", p.hold);
        d->setProperty ("key", p.key);
        d->setProperty ("midiNote", p.midiNote);
        pads.add (juce::var (d));
    }
    root->setProperty ("samplePads", pads);

    if (! set.drums.empty())
    {
        juce::Array<juce::var> drums;
        for (auto& t : set.drums)
        {
            auto* d = new juce::DynamicObject();
            d->setProperty ("id", t.id);
            d->setProperty ("name", t.name);
            d->setProperty ("note", t.note);
            d->setProperty ("channel", t.channel);
            d->setProperty ("file", t.file);
            d->setProperty ("sound", t.sound);
            d->setProperty ("gain", (double) t.gain);
            d->setProperty ("dynamics", (double) t.dynamics);
            d->setProperty ("softest", t.softest);
            d->setProperty ("apartMs", t.apartMs);
            d->setProperty ("muted", t.muted);
            if (t.usePlugin) d->setProperty ("plugin", true);
            if (t.pluginNote >= 0) d->setProperty ("pluginNote", t.pluginNote);
            drums.add (juce::var (d));
        }
        root->setProperty ("drumTriggers", drums);
    }
    if (set.drumPlugin.isSet())
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("file", set.drumPlugin.file);
        d->setProperty ("name", set.drumPlugin.name);
        d->setProperty ("state", set.drumPlugin.state);
        d->setProperty ("gain", (double) set.drumPlugin.gain);
        root->setProperty ("drumPlugin", juce::var (d));
    }

    // (since the Show lanes: older versions of the app leave the key alone, older sets have none)
    if (! set.countIns.empty())
    {
        juce::Array<juce::var> counts;
        for (auto& c : set.countIns)
        {
            auto* d = new juce::DynamicObject();
            d->setProperty ("time", c.time);
            d->setProperty ("beats", c.beats);
            d->setProperty ("sound", c.voice ? "voice" : "beeps");
            counts.add (juce::var (d));
        }
        root->setProperty ("countIns", counts);
    }
    if (! set.spokenWords.empty())
    {
        juce::Array<juce::var> words;
        for (auto& w : set.spokenWords)
        {
            auto* d = new juce::DynamicObject();
            d->setProperty ("time", w.time);
            d->setProperty ("text", w.text);
            words.add (juce::var (d));
        }
        root->setProperty ("say", words);
    }

    juce::Array<juce::var> songOptions;
    for (auto& o : set.songOptions)
    {
        auto* d = new juce::DynamicObject();
        d->setProperty ("region", o.region);
        d->setProperty ("goOn", o.goOn);
        d->setProperty ("countInBars", o.countInBars);
        if (o.notTonight) d->setProperty ("notTonight", true);
        if (o.atEnd != SongEnd::Between) d->setProperty ("atEnd", o.atEnd == SongEnd::Hold ? "hold" : "blackout");
        songOptions.add (juce::var (d));
    }
    if (! songOptions.isEmpty()) root->setProperty ("songOptions", songOptions);
    if (set.darkBeforeFirstSong) root->setProperty ("darkBeforeFirstSong", true);

    root->setProperty ("show", showToVar (set.show));

    if (! set.shelf.empty())
    {
        juce::Array<juce::var> shelf;
        for (const auto& song : set.shelf) shelf.add (setToVar (song));
        root->setProperty ("shelf", shelf);
    }
    return rootVar;
}

bool writeSetText (const juce::String& text, const juce::File& file, juce::String& error, bool keepBak)
{
    error.clear();
    auto dir = file.getParentDirectory();
    if (! dir.exists() && ! dir.createDirectory().wasOk())
        return failWith (error, "Can't create the folder " + dir.getFullPathName());

    auto tmp = file.getSiblingFile (file.getFileName() + ".tmp");
    juce::String writeError;
    {
        juce::FileOutputStream out (tmp);
        if (out.failedToOpen())
            writeError = out.getStatus().getErrorMessage();
        else
        {
            out.setPosition (0);
            out.truncate();
            if (! out.writeText (text, false, false, "\n"))
                writeError = "disk full?";
            out.flush();
            if (out.getStatus().failed())
                writeError = out.getStatus().getErrorMessage();
        }
    }
    if (writeError.isNotEmpty())
    {
        tmp.deleteFile();
        return failWith (error, "Can't write " + file.getFullPathName() + ": " + writeError);
    }

    if (keepBak && file.existsAsFile())
    {
        auto bak = file.getSiblingFile (file.getFileName() + ".bak");
        bak.deleteFile();
        if (! file.copyFileTo (bak))
        {
            tmp.deleteFile();
            return failWith (error, "Can't keep the previous version as " + bak.getFullPathName());
        }
    }

    if (! tmp.moveFileTo (file))
    {
        tmp.deleteFile();
        return failWith (error, "Can't replace " + file.getFullPathName());
    }
    return true;
}

namespace
{
bool setFromVar (const juce::var& root, const juce::File& file, ShowSet& out, juce::String& error);
}

bool loadSet (const juce::File& file, ShowSet& out, juce::String& error)
{
    error.clear();
    if (! file.existsAsFile())
        return failWith (error, "The set " + file.getFullPathName() + " doesn't exist.");
    return setFromText (file.loadFileAsString(), file, out, error);
}

bool setFromText (const juce::String& text, const juce::File& file, ShowSet& out, juce::String& error)
{
    error.clear();
    juce::var root;
    auto res = juce::JSON::parse (text, root);
    if (res.failed() || ! root.isObject())
        return failWith (error, file.getFileName() + " isn't a Hedron set (not valid JSON).");
    if (getOr<juce::String> (root, "format", {}) != "hedronset")
        return failWith (error, file.getFileName() + " isn't a Hedron set (it is not a hedronset file).");
    auto version = getOr (root, "version", 1);
    if (version > kFormatVersion)
        return failWith (error, file.getFileName() + " was made by a newer Hedron (set version " + juce::String (version)
                                    + ", this Hedron reads up to " + juce::String (kFormatVersion) + "). Update Hedron to open it.");
    return setFromVar (root, file, out, error);
}

bool repairSongSelects (ShowSet& set, int songCC)
{
    bool wrong = false;
    if (songCC < 0) return wrong;
    for (auto& t : set.tracks)
    {
        if (t.kind != SetTrack::Kind::Hedron) continue;
        for (auto& item : t.midiItems)
        {
            int song = -1;
            bool one = true;
            for (const auto& cc : item.ccs)
                if (cc.status == 0xB0 && cc.number == songCC)
                {
                    one = one && (song < 0 || song == cc.value);
                    song = cc.value;
                }
            if (song < 0 || ! one) continue;
            for (auto& cc : item.ccs)
                if (cc.status == 0xC0 && cc.number != song) { cc.number = song; wrong = true; }
        }
    }
    return wrong;
}

namespace
{
bool setFromVar (const juce::var& root, const juce::File& file, ShowSet& out, juce::String& error)
{
    ShowSet s;
    s.file = file;
    s.masterVolume = getOr (root, "masterVolume", 1.0f);
    s.outputVolume = juce::jlimit (0.0f, 2.0f, getOr (root, "outputVolume", 1.0f));
    outputsFromVar (root, "masterOutputs", s.masterOutputs);

    if (auto* a = root.getProperty ("tempo", juce::var()).getArray())
    {
        std::vector<TempoPoint> pts;
        for (auto& e : *a)
        {
            TempoPoint p;
            p.time = getOr (e, "time", 0.0);
            p.bpm = getOr (e, "bpm", 120.0);
            p.num = getOr (e, "num", 0);
            p.den = getOr (e, "den", 0);
            p.linear = getOr (e, "linear", false);
            p.barPhase = getOr (e, "barPhase", -1.0);
            pts.push_back (p);
        }
        s.tempo.set (std::move (pts));
    }
    if (auto* a = root.getProperty ("markers", juce::var()).getArray())
        for (auto& m : *a) s.markers.push_back (markerFromVar (m));
    if (auto* a = root.getProperty ("tracks", juce::var()).getArray())
        for (auto& t : *a) s.tracks.push_back (trackFromVar (t));

    if (auto* a = root.getProperty ("samplePads", juce::var()).getArray())
        for (auto& e : *a)
        {
            SamplePad p;
            p.name = getOr<juce::String> (e, "name", {});
            p.file = getOr<juce::String> (e, "file", {});
            p.gain = getOr (e, "gain", 1.0f);
            p.hold = getOr (e, "hold", false);
            p.key = getOr (e, "key", 0);
            p.midiNote = getOr (e, "midiNote", -1);
            s.samplePads.push_back (p);
        }

    if (const auto p = root.getProperty ("drumPlugin", juce::var()); p.isObject())
    {
        s.drumPlugin.file = getOr<juce::String> (p, "file", {});
        s.drumPlugin.name = getOr<juce::String> (p, "name", {});
        s.drumPlugin.state = getOr<juce::String> (p, "state", {});
        s.drumPlugin.gain = juce::jlimit (0.0f, 4.0f, getOr (p, "gain", 1.0f));
    }
    if (auto* a = root.getProperty ("drumTriggers", juce::var()).getArray())
        for (auto& e : *a)
        {
            if ((int) s.drums.size() >= kMaxDrums) break;
            DrumTrigger t;
            t.id = getOr<juce::String> (e, "id", {});
            t.name = getOr<juce::String> (e, "name", {});
            t.note = juce::jlimit (-1, 127, getOr (e, "note", -1));
            t.channel = juce::jlimit (0, 16, getOr (e, "channel", 0));
            t.file = getOr<juce::String> (e, "file", {});
            t.sound = juce::jlimit (0, 2, getOr (e, "sound", 0));
            t.gain = juce::jlimit (0.0f, 4.0f, getOr (e, "gain", 1.0f));
            t.dynamics = juce::jlimit (0.0f, 1.0f, getOr (e, "dynamics", 1.0f));
            t.softest = juce::jlimit (1, 127, getOr (e, "softest", 1));
            t.apartMs = juce::jlimit (0, 500, getOr (e, "apartMs", 25));
            t.muted = getOr (e, "muted", false);
            t.usePlugin = getOr (e, "plugin", false);
            t.pluginNote = juce::jlimit (-1, 127, getOr (e, "pluginNote", -1));
            s.drums.push_back (t);
        }

    if (auto* a = root.getProperty ("countIns", juce::var()).getArray())
    {
        for (auto& e : *a)
        {
            CountIn c;
            c.time = juce::jmax (0.0, getOr (e, "time", 0.0));
            c.beats = juce::jlimit (1, 16, getOr (e, "beats", 4));
            c.voice = getOr<juce::String> (e, "sound", "beeps") == "voice";
            s.countIns.push_back (c);
        }
        std::stable_sort (s.countIns.begin(), s.countIns.end(), [] (const CountIn& x, const CountIn& y) { return x.time < y.time; });
    }

    if (auto* a = root.getProperty ("say", juce::var()).getArray())
    {
        for (auto& e : *a)
        {
            SpokenWord w;
            w.time = juce::jmax (0.0, getOr (e, "time", 0.0));
            w.text = getOr<juce::String> (e, "text", {}).trim();
            if (w.text.isNotEmpty()) s.spokenWords.push_back (w);
        }
        std::stable_sort (s.spokenWords.begin(), s.spokenWords.end(), [] (const SpokenWord& x, const SpokenWord& y) { return x.time < y.time; });
    }

    if (auto* a = root.getProperty ("songOptions", juce::var()).getArray())
        for (auto& e : *a)
        {
            SongOptions o;
            o.region = getOr (e, "region", 0);
            o.goOn = getOr (e, "goOn", false);
            o.countInBars = juce::jlimit (0, 16, getOr (e, "countInBars", 2));
            o.notTonight = getOr (e, "notTonight", false);
            const auto end = e.getProperty ("atEnd", {}).toString();
            o.atEnd = end == "hold" ? SongEnd::Hold : end == "blackout" ? SongEnd::Blackout : SongEnd::Between;
            s.songOptions.push_back (o);
        }
    s.darkBeforeFirstSong = getOr (root, "darkBeforeFirstSong", false);

    auto met = root.getProperty ("metronome", juce::var());
    s.metronome.on = getOr (met, "on", s.metronome.on);
    s.metronome.countInOnly = getOr (met, "countInOnly", s.metronome.countInOnly);
    s.metronome.volume = getOr (met, "volume", s.metronome.volume);
    s.metronome.sound = getOr (met, "sound", s.metronome.sound);
    s.metronome.accent = getOr (met, "accent", s.metronome.accent);
    s.metronome.subdivision = getOr (met, "subdivision", s.metronome.subdivision);

    auto cues = root.getProperty ("cues", juce::var());
    s.cues.on = getOr (cues, "on", s.cues.on);
    s.cues.songNames = getOr (cues, "songNames", s.cues.songNames);
    s.cues.countIn = getOr (cues, "countIn", s.cues.countIn);
    s.cues.countBeeps = getOr<juce::String> (cues, "countInSound", {}) == "beeps";
    s.cues.partNames = getOr (cues, "partNames", s.cues.partNames);
    s.cues.folder = getOr<juce::String> (cues, "folder", {});
    s.cues.leadBeats = getOr (cues, "leadBeats", s.cues.leadBeats);
    s.cues.volume = getOr (cues, "volume", s.cues.volume);

    auto show = root.getProperty ("show", juce::var());
    if (show.isObject() || show.isArray()) s.show = juce::JSON::toString (show, true);
    else if (! show.isVoid()) s.show = show.toString();
    if (const auto in = show.getProperty ("midiIn", {}); show.isObject() && getOr (in, "notesSelectParts", true))
        repairSongSelects (s, getOr (in, "songCC", 23));

    if (auto* a = root.getProperty ("shelf", juce::var()).getArray())
        for (auto& e : *a)
        {
            ShowSet song;
            if (e.isObject() && setFromVar (e, file, song, error)) { song.shelf.clear(); s.shelf.push_back (std::move (song)); }
            error.clear();
        }

    out = std::move (s);
    return true;
}
}

} // namespace sl
