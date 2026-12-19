// Part of the app's session (AppSession.h): the spoken cues' voices, and recording (REC).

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
juce::File AppSession::voiceFolder()
{
    if (set().cues.folder.isNotEmpty()) return set().resolve (set().cues.folder);
    // a saved set keeps its voice next to it (Media/Voice): it goes along with the set, recordings and all
    if (const auto own = setVoiceFolder(); own != juce::File()) return own;
    const auto voice = chosenVoice();
    return AppSettings::voiceFolder().getChildFile (voice.isEmpty() ? juce::String ("Default voice") : juce::File::createLegalFileName (voice));
}

juce::File AppSession::setVoiceFolder()
{
    const auto& s = set();
    if (s.cues.folder.isNotEmpty() || s.file == juce::File()) return {};
    const auto dir = s.file.getParentDirectory();
    if (! dir.isDirectory() || ! dir.hasWriteAccess()) return {};   // (a set on a locked card: the app's own folder)
    return dir.getChildFile ("Media").getChildFile ("Voice");
}

juce::String AppSession::chosenVoice()
{
    const auto picked = settings.voice();
    if (! voiceListRead || voiceInfo.empty()) return picked;
    if (picked.isNotEmpty() && voiceList.contains (picked)) return picked;
    return bestVoice (voiceInfo);   // "Best voice", or the one picked isn't on this computer
}

juce::String AppSession::cueVoice()
{
    // the voice that made the set's files, when this computer has it too: what's added later sounds the same
    if (const auto own = setVoiceFolder(); own != juce::File())
        if (const auto made = own.getChildFile (".voice"); made.existsAsFile())
        {
            const auto name = made.loadFileAsString().trim();
            if (name.isNotEmpty() && (! voiceListRead || voiceList.contains (name))) return name;
        }
    return chosenVoice();
}

void AppSession::chooseVoice (const juce::String& name)
{
    settings.setVoice (name);
    voiceProblem.clear();
    voiceFailed.clear();
    voiceThread.reset();   // (one that is making the old voice's files stops)
    // the set's made files go (they are made again with the new voice); its recordings stay
    if (const auto own = setVoiceFolder(); own.isDirectory())
    {
        for (const auto& f : own.findChildFiles (juce::File::findFiles, false))
            if (f.hasFileExtension ("wav;aiff;aif;mp3;flac;ogg")) f.deleteFile();
        own.getChildFile (".voice").deleteFile();
    }
    pushSet();      // the player looks in the new voice's folder
    makeVoices();   // (on their own thread; "Making the voice files..." shows meanwhile)
}

juce::String AppSession::voiceEngine (const juce::String& name) const
{
    for (const auto& v : voiceInfo) if (v.name == name) return v.engine;
    return {};
}

int AppSession::voicesMissing()
{
    if (! set().cues.on && ! showNeedsVoices (set())) return 0;
    const auto folder = voiceFolder();
    int n = 0;
    for (const auto& w : cueWords (set()))
        if (! VoiceThread::has (folder, w.stem)) ++n;
    return n;
}

void AppSession::makeVoices()
{
    if (makingVoices()) return;
    if (voiceThread != nullptr)
    {
        // the last run is done: what it couldn't say isn't tried again and again
        voiceFailed.addArray (voiceThread->failed);
        if (voiceThread->problem.isNotEmpty()) voiceProblem = voiceThread->problem;
        voiceThread.reset();
    }
   #if JUCE_MAC || JUCE_WINDOWS
    // which voice is the best one is known once the computer has listed its voices (a moment after the start)
    if (! voiceListRead) { readVoices(); voiceCountdown = 2; return; }
   #endif
    std::vector<CueWord> todo;
    const auto folder = voiceFolder();
    // the count made before it was said quicker: made again once (only in Hedron's own voice folder, never in yours)
    if (set().cues.folder.isEmpty() && folder.isAChildOf (AppSettings::voiceFolder()) && ! folder.getChildFile (".quick count").existsAsFile())
    {
        if (folder.isDirectory())
            for (const auto& f : folder.findChildFiles (juce::File::findFiles, false))
                if (isCountWord (f.getFileNameWithoutExtension())) f.deleteFile();
        folder.createDirectory();
        folder.getChildFile (".quick count").create();
    }
    for (const auto& w : cueWords (set()))
        if (! VoiceThread::has (folder, w.stem) && ! voiceFailed.contains (w.stem)) todo.push_back (w);
    if (todo.empty()) return;
    voiceProblem.clear();
    const auto voice = cueVoice();
    // the set's own folder says which voice made its files (so another computer adds to them in the same voice)
    if (const auto own = setVoiceFolder(); own != juce::File() && ! own.getChildFile (".voice").existsAsFile())
        if (own.createDirectory()) own.getChildFile (".voice").replaceWithText (voice);
    voiceThread = std::make_unique<VoiceThread> (folder, std::move (todo), voice, voiceEngine (voice));
    voiceThread->startThread();
}

juce::StringArray AppSession::voices() { return voiceList; }

void AppSession::readVoices()
{
    if (voiceListRead || voiceLister != nullptr) return;
    voiceLister = std::make_unique<VoiceListThread> (juce::WeakReference<AppSession> (this));
    voiceLister->startThread (juce::Thread::Priority::low);
}

void AppSession::previewFile (const juce::File& f, Role role)
{
    auto outs = layout().outputs[(size_t) role];
    if (outs.empty()) outs = { TrackOutput {} };   // not in the layout: still hear it, on 1/2
    previewFileTo (f, outs);
}

juce::File AppSession::roleVoiceFolder()
{
    const auto voice = settings.voice();
    return AppSettings::voiceFolder().getChildFile (voice.isEmpty() ? juce::String ("Default voice") : juce::File::createLegalFileName (voice));
}

juce::File AppSession::roleVoiceFile (Role role)
{
    const auto folder = roleVoiceFolder();
    const auto stem = cueStem (roleWord (role));
    for (auto* ext : { ".wav", ".aiff", ".aif", ".mp3", ".flac", ".ogg" })
        if (const auto f = folder.getChildFile (stem + ext); f.existsAsFile()) return f;
    return {};
}

bool AppSession::roleVoicesReady()
{
    for (int r = 0; r < kRoles; ++r) if (roleVoiceFile ((Role) r) == juce::File()) return false;
    return true;
}

void AppSession::makeRoleVoices()
{
    if (roleVoiceThread != nullptr && roleVoiceThread->isThreadRunning()) return;
    std::vector<CueWord> todo;
    for (int r = 0; r < kRoles; ++r)
        if (roleVoiceFile ((Role) r) == juce::File()) todo.push_back ({ roleWord ((Role) r), cueStem (roleWord ((Role) r)) });
    if (todo.empty()) return;
    roleVoiceThread = std::make_unique<VoiceThread> (roleVoiceFolder(), std::move (todo), settings.voice());
    roleVoiceThread->startThread();
}

void AppSession::speakRole (Role role, const std::vector<TrackOutput>& outs)
{
    if (outs.empty()) { lastSpoken = "nothing"; return; }
    if (const auto f = roleVoiceFile (role); f != juce::File())
    {
        lastSpoken = roleWord (role);
        previewFileTo (f, outs);
        return;
    }
    // no voice yet (it's being made), or this computer has none: the tone
    lastSpoken = "tone";
    for (const auto& o : outs) engine.testTone (o);
    makeRoleVoices();
}

void AppSession::previewFileTo (const juce::File& f, std::vector<TrackOutput> outs)
{
    std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (f) };
    if (reader == nullptr) return;
    const int length = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 20.0));
    juce::AudioBuffer<float> buffer (1, juce::jmax (1, length));
    juce::AudioBuffer<float> all ((int) reader->numChannels, juce::jmax (1, length));
    reader->read (&all, 0, length, 0, true, true);
    buffer.clear();
    for (int c = 0; c < all.getNumChannels(); ++c)
        buffer.addFrom (0, 0, all, c, 0, length, 1.0f / (float) all.getNumChannels());
    engine.preview (std::move (buffer), reader->sampleRate, outs);
}

void AppSession::previewCue (const juce::String& text)
{
    const auto stem = cueStem (text);
    if (const auto f = voiceFileFor (voiceFolder(), stem); f != juce::File()) { previewFile (f, Role::Cues); hearWhenMade.clear(); return; }
    hearWhenMade = stem;   // played once it is made
    voiceFailed.removeString (stem);
    makeVoices();
}

//==============================================================================
// Recording (REC)

namespace
{
/** The folder, or the nearest one above it that is there (to ask the disk how full it is). */
juce::File existingAbove (juce::File f)
{
    while (! f.isDirectory() && f.getParentDirectory() != f) f = f.getParentDirectory();
    return f;
}
}

AppSession::Rec AppSession::recState() const
{
    if (! engine.recorder.armed()) return Rec::Off;
    return engine.recorder.recording() ? Rec::Recording : Rec::Ready;
}

juce::String AppSession::recText() const
{
    switch (recState())
    {
        case Rec::Off:       return "REC";
        case Rec::Ready:     return "REC ready";
        case Rec::Recording: return "REC " + timeText (engine.recorder.takeSeconds());
    }
    return "REC";
}

juce::String AppSession::recDetail() const
{
    if (recState() == Rec::Off) return lastTakeSaid;
    juce::StringArray parts;
    if (const auto e = engine.recorder.writerError(); e.isNotEmpty()) parts.add (e);
    if (secondsLeft >= 0.0) parts.add (TakeRecorder::timeLeftText (secondsLeft) + " left on the disk");
    if (const int d = engine.recorder.dropped(); d > 0) parts.add (juce::String (d) + (d == 1 ? " dropout" : " dropouts") + " (the disk is slow)");
    if (engine.recorder.options().whole) parts.add ("the whole rehearsal");
    return parts.joinIntoString (", ");
}

std::vector<RecordInput> AppSession::recordInputs()
{
    auto ins = layout().record;
    const int n = engine.inputsOfInterface();
    for (int c = 0; c < n; ++c)
        if (std::none_of (ins.begin(), ins.end(), [c] (const RecordInput& r) { return r.channel == c; }))
            ins.push_back ({ c, "Input " + juce::String (c + 1), false });
    std::sort (ins.begin(), ins.end(), [] (const RecordInput& a, const RecordInput& b) { return a.channel < b.channel; });
    for (auto& r : ins) if (r.name.trim().isEmpty()) r.name = "Input " + juce::String (r.channel + 1);
    return ins;
}

void AppSession::setRecordInputs (const std::vector<RecordInput>& ins)
{
    auto all = layouts();
    const int at = layoutIndex();
    if (! juce::isPositiveAndBelow (at, (int) all.size())) return;
    if (all[(size_t) at].record == ins) return;
    all[(size_t) at].record = ins;
    settings.setLayouts (all);
    // (a place that wasn't picked yet is picked by setting up what it records)
    if (! placeChosen()) settings.setLayoutName (all[(size_t) at].name);
    updateInputs();
    sendChangeMessage();
}

void AppSession::setRecordSetupOpen (bool open)
{
    recordSetupOpen = open;
    updateInputs();
}

void AppSession::updateInputs()
{
    const auto place = layout();
    const bool ticked = std::any_of (place.record.begin(), place.record.end(), [] (const RecordInput& r) { return r.on; });
    const bool want = ticked || recordSetupOpen || engine.recorder.armed();
    // (opening the inputs restarts the interface for a moment: not while the set plays; the timer tries again)
    if (want != engine.inputsWanted() && ! isPlaying()) engine.setInputsWanted (want);
}

void AppSession::toggleRecord()
{
    auto& rec = engine.recorder;
    if (rec.armed())
    {
        const bool was = rec.recording();
        rec.disarm();
        notice (was ? juce::String ("Recording stopped: the take is written out.") : juce::String ("REC is off."));
        sendChangeMessage();
        return;
    }
    std::vector<TakeRecorder::Input> inputs;
    for (const auto& r : recordInputs())
        if (r.on) inputs.push_back ({ r.channel, r.name });
    if (inputs.empty())
    {
        if (stageUp || ! onShowRecord) notice ("Nothing to record yet: tick the inputs first (Set menu > Record...).");
        else onShowRecord ("record");
        sendChangeMessage();
        return;
    }
    if (engine.numInputs() <= 0)
    {
        updateInputs();
        if (engine.numInputs() <= 0)
        {
            notice (isPlaying() ? juce::String ("The inputs open when the set stands still: press REC again then.")
                                : "\"" + engine.deviceName() + "\" has no inputs open: nothing to record from.");
            sendChangeMessage();
            return;
        }
    }
    const auto root = settings.recordingsFolder();
    const auto free = existingAbove (root).getBytesFreeOnVolume();
    const double left = TakeRecorder::secondsLeft (free, (int) inputs.size(), engine.sampleRate());
    if (left < 60.0)
    {
        notice ("The disk is full: less than a minute of recording fits. Pick another recordings folder (Set menu > Record...).");
        sendChangeMessage();
        return;
    }
    TakeRecorder::Options o;
    o.root = root;
    o.setName = setName();
    o.setFile = set().file;
    o.place = layout().name;
    o.interfaceName = engine.deviceName();
    o.inputs = inputs;
    o.sampleRate = engine.sampleRate();
    o.latencyIn = engine.inputLatency();
    o.latencyOut = engine.outputLatencySamples();
    o.whole = settings.recordWhole();
    rec.setSet (set());
    if (const auto error = rec.arm (o); error.isNotEmpty())
    {
        notice ("REC: " + error);
        sendChangeMessage();
        return;
    }
    secondsLeft = left;
    lastTakeSaid.clear();
    if (left < 30.0 * 60.0) notice ("REC: only " + TakeRecorder::timeLeftText (left) + " of recording fit on the disk.");
    sendChangeMessage();
}

void AppSession::watchRecording()
{
    auto& rec = engine.recorder;
    for (const auto& take : rec.takesDone())
    {
        lastTake = take.folder;
        lastTakeSaid = "Last take: \"" + take.folder.getFileName() + "\", " + timeText (take.seconds)
                     + (take.error.isNotEmpty() ? ". " + take.error : take.droppedBlocks > 0 ? ", " + juce::String (take.droppedBlocks) + " dropouts" : juce::String());
        sendChangeMessage();
    }
    if (rec.armed())
    {
        // the interface changed under it (another rate, unplugged): the take ends here
        if (! engine.soundRunning() || std::abs (engine.sampleRate() - rec.options().sampleRate) > 0.5)
        {
            rec.disarm();
            notice ("Recording stopped: the interface changed (" + (engine.soundRunning() ? juce::String ("another sample rate") : juce::String ("no sound")) + ").");
        }
        // the disk: every few seconds
        if (ticks % 3 == 0)
        {
            const auto free = existingAbove (rec.options().root).getBytesFreeOnVolume();
            secondsLeft = TakeRecorder::secondsLeft (free, (int) rec.options().inputs.size(), rec.options().sampleRate);
            if (secondsLeft < 30.0 && rec.recording()) { rec.disarm(); notice ("Recording stopped: the disk is full."); }
        }
    }
    updateInputs();
}

int AppSession::useAsDrumStems (const TakeRecorder::TakeFolder& take, const std::vector<int>& kinds)
{
    int added = 0;
    edit ("Drum stems from a recording", [&] (ShowSet& s) { added = TakeRecorder::addDrumStems (s, take, kinds); });
    return added;
}

} // namespace sl::app
