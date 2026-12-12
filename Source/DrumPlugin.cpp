#include "DrumPlugin.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <semaphore.h>
#endif

namespace sl::app
{

//==============================================================================
juce::String SharedSemaphore::newName()
{
    const auto word = "hdr" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64());
   #if JUCE_WINDOWS
    return "Local\\" + word;
   #else
    return "/" + word;   // (macOS: 30 letters at most)
   #endif
}

#if JUCE_WINDOWS
SharedSemaphore::SharedSemaphore (const juce::String& name, bool make)
{
    handle = make ? CreateSemaphoreW (nullptr, 0, 0x7fffffff, name.toWideCharPointer())
                  : OpenSemaphoreW (SEMAPHORE_ALL_ACCESS, FALSE, name.toWideCharPointer());
}
SharedSemaphore::~SharedSemaphore() { if (handle != nullptr) CloseHandle (handle); }
void SharedSemaphore::post() { if (handle != nullptr) ReleaseSemaphore (handle, 1, nullptr); }
void SharedSemaphore::wait() { if (handle != nullptr) WaitForSingleObject (handle, INFINITE); }
#else
SharedSemaphore::SharedSemaphore (const juce::String& name, bool make)
{
    auto* s = make ? sem_open (name.toRawUTF8(), O_CREAT, 0600, 0) : sem_open (name.toRawUTF8(), 0);
    if (s == SEM_FAILED) return;
    handle = s;
    if (make) made = name;
}
SharedSemaphore::~SharedSemaphore()
{
    if (handle != nullptr) sem_close (static_cast<sem_t*> (handle));
    if (made.isNotEmpty()) sem_unlink (made.toRawUTF8());
}
void SharedSemaphore::post() { if (handle != nullptr) sem_post (static_cast<sem_t*> (handle)); }
void SharedSemaphore::wait() { if (handle != nullptr) sem_wait (static_cast<sem_t*> (handle)); }
#endif

//==============================================================================
namespace
{
std::vector<juce::File> pluginFolders()
{
    using F = juce::File;
   #if JUCE_MAC
    return { F ("/Library/Audio/Plug-Ins/VST3"), F::getSpecialLocation (F::userHomeDirectory).getChildFile ("Library/Audio/Plug-Ins/VST3") };
   #elif JUCE_WINDOWS
    return { F::getSpecialLocation (F::globalApplicationsDirectory).getChildFile ("Common Files\\VST3"),
             F::getSpecialLocation (F::windowsLocalAppData).getChildFile ("Programs\\Common\\VST3") };
   #else
    return { F::getSpecialLocation (F::userHomeDirectory).getChildFile (".vst3"), F ("/usr/local/lib/vst3"), F ("/usr/lib/vst3") };
   #endif
}

void collectPlugins (const juce::File& folder, int depth, juce::Array<juce::File>& out)
{
    if (depth > 4) return;
    for (const auto& f : folder.findChildFiles (juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles, false))
    {
        if (f.hasFileExtension ("vst3")) out.add (f);   // (a file, or a folder that counts as one)
        else if (f.isDirectory()) collectPlugins (f, depth + 1, out);
    }
}

/** Drum plugins, and the samplers drum libraries come for. */
bool playsDrums (const juce::String& name)
{
    for (auto* word : { "drum", "kontakt", "addictive", "battery", "krimh", "kvlt", "sitala", "bfd", "ssd", "slate", "ggd", "getgood", "odeholm", "ugritone",
                        "mixwave", "percussion", "sforzando", "sfizz", "decent sampler", "decentsampler", "groove agent", "trigger", "maschine" })
        if (name.containsIgnoreCase (word)) return true;
    return false;
}

juce::var message (const char* what)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("do", what);
    return juce::var (o);
}

void put (const juce::var& m, const char* key, const juce::var& value) { m.getDynamicObject()->setProperty (key, value); }
double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }
} // namespace

juce::File drumPluginLogFile()
{
    const auto tmp = juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT_TMP", {});
    if (tmp.isNotEmpty()) return juce::File (tmp).getChildFile ("Drum plugin.log");
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Logs/Hedron/Drum plugin.log");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Hedron/Drum plugin.log");
   #endif
}

void drumPluginLog (const juce::String& line)
{
    static juce::CriticalSection lock;
    const juce::ScopedLock sl (lock);
    const auto f = drumPluginLogFile();
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 1024 * 1024) f.deleteFile();   // (the newest is what's read)
    f.appendText (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S  ") + line + "\n", false, false, "\n");
}

std::vector<DrumPluginFile> findDrumPlugins()
{
    juce::Array<juce::File> files;
    for (const auto& f : pluginFolders()) collectPlugins (f, 0, files);
    std::vector<DrumPluginFile> out;
    for (const auto& f : files)
    {
        const auto name = f.getFileNameWithoutExtension();
        if (name.equalsIgnoreCase ("Hedron")) continue;
        out.push_back ({ f, name, playsDrums (name) });
    }
    std::sort (out.begin(), out.end(), [] (const DrumPluginFile& a, const DrumPluginFile& b)
    {
        return a.drums != b.drums ? a.drums : a.name.compareNatural (b.name) < 0;
    });
    return out;
}

juce::File locateDrumPlugin (const juce::String& path)
{
    if (path.isEmpty()) return {};
    if (juce::File::isAbsolutePath (path))
        if (const juce::File f (path); f.exists()) return f;
    const auto name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
    juce::Array<juce::File> files;
    for (const auto& f : pluginFolders()) collectPlugins (f, 0, files);
    for (const auto& f : files) if (f.getFileName().equalsIgnoreCase (name)) return f;
    return {};
}

//==============================================================================
DrumPlugin::DrumPlugin() : juce::Thread ("Hedron drum plugin") {}

DrumPlugin::~DrumPlugin()
{
    masterReference.clear();
    wantReady.store (0);
    stopThread (4000);
    killWorkerProcess();
    link.store (nullptr);
    for (auto& l : links) { l->memory.reset(); l->file.deleteFile(); }
}

void DrumPlugin::use (const DrumKitPlugin& p)
{
    {
        const juce::ScopedLock sl (lock);
        if (wantFile == p.file && (p.file.isEmpty() || p.state == knownState)) return;
        const bool other = wantFile != p.file;
        wantFile = p.file;
        wantState = knownState = p.state;
        if (! other)
        {
            // the same plugin set to something else (Undo, another set with it)
            auto m = message ("state");
            put (m, "state", p.state);
            outbox.push_back (m);
        }
    }
    if (! isThreadRunning()) startThread();
    notify();
}

void DrumPlugin::prepare (double r, int b)
{
    {
        const juce::ScopedLock sl (lock);
        if (std::abs (rate - r) < 0.5 && block == b) return;
        rate = r;
        block = b;
        if (wantFile.isEmpty()) return;
        wantReady.store (++number);
        auto m = message ("prepare");
        put (m, "rate", rate);
        put (m, "block", block);
        put (m, "ready", (int) number);
        outbox.push_back (m);
    }
    notify();
}

void DrumPlugin::showWindow()
{
    const juce::ScopedLock sl (lock);
    outbox.push_back (message ("window"));
    notify();
}

void DrumPlugin::tryAgain() { again.store (true); notify(); }

juce::String DrumPlugin::problem() const { const juce::ScopedLock sl (lock); return why; }

int DrumPlugin::latency() const
{
    auto* l = link.load();
    return l != nullptr && now.load() == Status::Playing ? l->shared->latency.load() : 0;
}

void DrumPlugin::set (Status s)
{
    if (now.exchange (s) == s) return;
    juce::MessageManager::callAsync ([safe = juce::WeakReference<DrumPlugin> (this)] { if (safe != nullptr && safe->onChange) safe->onChange(); });
}

void DrumPlugin::say (const juce::var& m)
{
    const auto text = juce::JSON::toString (m, true);
    sendMessageToWorker (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
}

void DrumPlugin::stop()
{
    wantReady.store (0);
    if (running) killWorkerProcess();
    running = false;
}

bool DrumPlugin::launch()
{
    stop();
    juce::String file, state;
    double r = 0.0;
    int b = 0;
    juce::uint32 n = 0;
    {
        const juce::ScopedLock sl (lock);
        file = wantFile;
        state = wantState;
        r = rate;
        b = block;
        n = ++number;
        outbox.clear();
        why.clear();
    }
    const auto found = locateDrumPlugin (file);
    if (found == juce::File())
    {
        const juce::ScopedLock sl (lock);
        why = juce::File::createFileWithoutCheckingPath (file).getFileName() + " isn't on this computer.";
        drumPluginLog (why);
        set (Status::Failed);
        return false;
    }

    auto l = std::make_unique<Link>();
    l->file = juce::File::createTempFile ("hedrondrums");
    juce::MemoryBlock empty (sizeof (DrumShared), true);
    const auto semaphore = SharedSemaphore::newName();
    if (l->file.replaceWithData (empty.getData(), empty.getSize()))
    {
        l->memory = std::make_unique<juce::MemoryMappedFile> (l->file, juce::MemoryMappedFile::readWrite);
        l->wake = std::make_unique<SharedSemaphore> (semaphore, true);
        if (l->memory->getData() != nullptr && l->memory->getSize() >= sizeof (DrumShared)) l->shared = static_cast<DrumShared*> (l->memory->getData());
    }
    lost.store (false);
    launches.fetch_add (1);
    if (l->shared == nullptr || ! l->wake->isOpen()
        || ! launchWorkerProcess (juce::File::getSpecialLocation (juce::File::currentExecutableFile), kDrumPluginWord, 8000, 0))
    {
        const juce::ScopedLock sl (lock);
        why = "The plugin's own program couldn't be started.";
        drumPluginLog (why);
        set (Status::Failed);
        return false;
    }
    auto m = message ("load");
    put (m, "shared", l->file.getFullPathName());
    put (m, "semaphore", semaphore);
    put (m, "file", found.getFullPathName());
    put (m, "state", state);
    put (m, "rate", r);
    put (m, "block", b);
    put (m, "ready", (int) n);
    drumPluginLog ("starting " + found.getFullPathName() + " (rate " + juce::String (r) + ", block " + juce::String (b) + ")");
    running = true;
    launchedMs = beatMs = busyMs = mainMs = nowMs();
    beatSeen = doneSeen = mainSeen = 0;
    saidBusy = false;
    link.store (l.get());
    links.push_back (std::move (l));
    say (m);
    {
        // (a rate that changed meanwhile has been asked for with a newer number)
        const juce::ScopedLock sl (lock);
        if (number == n) wantReady.store (n);
    }
    return true;
}

void DrumPlugin::run()
{
    while (! threadShouldExit())
    {
        wait (50);
        if (threadShouldExit()) break;
        juce::String file;
        { const juce::ScopedLock sl (lock); file = wantFile; }

        if (file != runFile || again.exchange (false))
        {
            runFile = file;
            crashes.clear();
            if (file.isEmpty()) { if (running) drumPluginLog ("no plugin any more: stopped it"); stop(); set (Status::None); continue; }
            set (Status::Loading);
            launch();
            continue;
        }
        if (! running) continue;

        std::vector<juce::var> out;
        { const juce::ScopedLock sl (lock); out.swap (outbox); }
        for (const auto& m : out) say (m);

        // is it alive? Its program counts up (given a while to start), and a block that was asked for gets done
        auto* shared = link.load()->shared;
        const double t = nowMs();
        if (const auto beat = shared->heart.load(); beat != beatSeen) { beatSeen = beat; beatMs = t; }
        const auto done = shared->done.load();
        if (done == shared->asked.load() || done != doneSeen) busyMs = t;
        doneSeen = done;
        if (const auto beat = shared->mainBeat.load(); beat != mainSeen) { mainSeen = beat; mainMs = t; }
        const bool ready = wantReady.load() != 0 && shared->ready.load() == wantReady.load();
        // Gone: its program stopped counting (it crashed, or was ended). That's the only thing that restarts it at once.
        // A plugin that holds up its sound for a while (an instrument loading, a library being looked for) is waited
        // for: Hedron's own sounds play meanwhile, and starting it again would only throw its loading away. Only when
        // it gives no sound for half a minute, with its window closed, it's taken to be stuck for good.
        const bool dead = lost.load() || t - beatMs > (beatSeen == 0 ? 20000.0 : 5000.0);
        const double silentMs = t - busyMs;
        const bool stuck = ready && silentMs > 30000.0 && shared->windowOpen.load() == 0;
        if (dead || stuck)
        {
            drumPluginLog (dead ? (lost.load() ? "its program lost the connection to Hedron: starting it again"
                                               : "its program stopped (the plugin crashed, or the program was ended): starting it again")
                                : "no sound from it for 30 seconds, its main thread " + juce::String (t - mainMs > 2000.0 ? "busy" : "free")
                                      + ": taken to be stuck, starting it again");
            crashes.push_back (t);
            while (! crashes.empty() && t - crashes.front() > 120000.0) crashes.erase (crashes.begin());
            if (crashes.size() > 3) { drumPluginLog ("stopped too often in two minutes: gave up"); stop(); set (Status::GaveUp); continue; }
            set (Status::Again);
            launch();
            continue;
        }
        const bool busy = ready && silentMs > 500.0;
        if (busy != saidBusy)
        {
            saidBusy = busy;
            drumPluginLog (busy ? "it holds up its sound (main thread " + juce::String (t - mainMs > 2000.0 ? "busy" : "free") + "): Hedron's sounds play meanwhile"
                                : "it plays again");
        }
        if (busy) set (Status::Busy);
        else if (ready) { if (now.load() != Status::Playing) drumPluginLog ("playing"); set (Status::Playing); }
        else if (now.load() == Status::Playing || now.load() == Status::Busy) set (Status::Loading);
    }
}

void DrumPlugin::handleMessageFromWorker (const juce::MemoryBlock& block_)
{
    const auto m = juce::JSON::parse (block_.toString());
    const auto what = m.getProperty ("is", {}).toString();
    if (what == "failed")
    {
        { const juce::ScopedLock sl (lock); why = m.getProperty ("why", {}).toString(); }
        drumPluginLog ("failed: " + m.getProperty ("why", {}).toString());
        wantReady.store (0);
        set (Status::Failed);
    }
    else if (what == "state")
    {
        const auto state = m.getProperty ("state", {}).toString();
        juce::MessageManager::callAsync ([safe = juce::WeakReference<DrumPlugin> (this), state]
        {
            if (safe == nullptr || state.isEmpty()) return;
            {
                const juce::ScopedLock sl (safe->lock);
                if (state == safe->knownState) return;
                safe->wantState = safe->knownState = state;
            }
            if (safe->onState) safe->onState (state);
        });
    }
}

//==============================================================================
bool DrumPlugin::begin (int samples, const PluginNote* notes, int count)
{
    working = nullptr;
    auto* l = link.load (std::memory_order_acquire);
    const auto wanted = wantReady.load (std::memory_order_acquire);
    if (l == nullptr || wanted == 0) return false;
    auto& s = *l->shared;
    if (s.ready.load (std::memory_order_acquire) != wanted || samples > s.maxBlock.load()) return false;
    const auto turn = s.asked.load (std::memory_order_relaxed);
    if (s.done.load (std::memory_order_acquire) != turn) return false;   // (still busy with the block before)
    s.samples = samples;
    s.numNotes = juce::jmin (count, DrumShared::kMaxNotes);
    for (int i = 0; i < s.numNotes; ++i) s.notes[i] = notes[i];
    s.asked.store (turn + 1, std::memory_order_release);
    l->wake->post();
    working = l;
    return true;
}

bool DrumPlugin::finish (double untilMs)
{
    if (working == nullptr) return false;
    auto& s = *working->shared;
    const auto turn = s.asked.load (std::memory_order_relaxed);
    for (;;)
    {
        for (int i = 0; i < 32; ++i)
        {
            if (s.done.load (std::memory_order_acquire) == turn) return true;
           #if JUCE_ARM && ! JUCE_MSVC
            __asm__ volatile ("yield");
           #endif
        }
        if (nowMs() >= untilMs) return false;
    }
}

int DrumPlugin::channels() const
{
    auto* l = working != nullptr ? working : link.load();
    return l != nullptr ? juce::jlimit (0, (int) DrumShared::kChannels, l->shared->channels.load()) : 0;
}

const float* DrumPlugin::channel (int c) const { return working->shared->audio[c]; }

} // namespace sl::app
