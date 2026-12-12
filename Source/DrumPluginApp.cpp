#include "DrumPluginApp.h"
#include "DrumPlugin.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdlib>

#if JUCE_WINDOWS
 #include <io.h>
 #include <fcntl.h>
 #define write _write
#else
 #include <fcntl.h>
 #include <unistd.h>
#endif

namespace sl::app
{

namespace
{

/** The plugin's own program: loads one VST3, plays its blocks when Hedron asks, shows its window. */
class DrumPluginApp final : public juce::JUCEApplication,
                            private juce::ChildProcessWorker,
                            private juce::Timer
{
public:
    const juce::String getApplicationName() override { return "Hedron drum plugin"; }
    const juce::String getApplicationVersion() override { return "1"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
       #if JUCE_MAC
        juce::Process::setDockIconVisible (false);
        stayAwakeInTheBackground();
       #endif
        // a plugin that crashes ends this program and nothing else: no "quit unexpectedly" window over a show. (Set
        // before the plugin is loaded: one that brings its own handlers keeps them.)
        juce::SystemStats::setApplicationCrashHandler ([] (void*) { crashed(); });
        {
            const auto log = drumPluginLogFile();
            log.getParentDirectory().createDirectory();
           #if JUCE_WINDOWS
            crashLog = _wopen (log.getFullPathName().toWideCharPointer(), _O_WRONLY | _O_APPEND | _O_CREAT, 0600);
           #else
            crashLog = ::open (log.getFullPathName().toRawUTF8(), O_WRONLY | O_APPEND | O_CREAT, 0600);
           #endif
        }
        if (! initialiseFromCommandLine (commandLine, kDrumPluginWord, 8000)) quit();
    }

    void shutdown() override
    {
        stopTimer();
        window.reset();
        player.reset();
        plugin.reset();
    }

    void systemRequestedQuit() override { closeWindow(); }   // (Cmd+Q in the plugin's window closes that: Hedron ends the program)

private:
    // ---- from Hedron (the connection's thread)
    void handleConnectionLost() override { std::_Exit (0); }   // Hedron is gone, or done with this one
    void handleMessageFromCoordinator (const juce::MemoryBlock& block) override
    {
        const auto text = block.toString();
        juce::MessageManager::callAsync ([this, text] { take (juce::JSON::parse (text)); });
    }

    void take (const juce::var& m)
    {
        const auto what = m.getProperty ("do", {}).toString();
        if (what == "load") load (m);
        else if (what == "prepare") prepare (m);
        else if (what == "state") setState (m.getProperty ("state", {}).toString());
        else if (what == "window") showWindow();
    }

    void say (const char* what, const char* key, const juce::var& value)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("is", what);
        o->setProperty (key, value);
        const auto text = juce::JSON::toString (juce::var (o), true);
        sendMessageToCoordinator (juce::MemoryBlock (text.toRawUTF8(), text.getNumBytesAsUTF8()));
    }

    // ---- the plugin
    void load (const juce::var& m)
    {
        memory = std::make_unique<juce::MemoryMappedFile> (juce::File (m.getProperty ("shared", {}).toString()), juce::MemoryMappedFile::readWrite);
        wake = std::make_unique<SharedSemaphore> (m.getProperty ("semaphore", {}).toString(), false);
        if (memory->getData() == nullptr || ! wake->isOpen()) { say ("failed", "why", "The plugin's own program couldn't reach Hedron."); return; }
        shared = static_cast<DrumShared*> (memory->getData());
        heart = std::make_unique<Heart> (*shared);
        heart->startThread();

        const juce::File file (m.getProperty ("file", {}).toString());
        const auto called = file.getFileNameWithoutExtension();
        const double loadStart = juce::Time::getMillisecondCounterHiRes();
        juce::VST3PluginFormat vst3;
        juce::OwnedArray<juce::PluginDescription> found;
        vst3.findAllTypesForFile (found, file.getFullPathName());
        const juce::PluginDescription* pick = nullptr;
        for (const auto* d : found) if (pick == nullptr || (d->isInstrument && ! pick->isInstrument)) pick = d;
        if (pick == nullptr) { say ("failed", "why", called + " can't be opened on this computer."); return; }
        if (! pick->isInstrument) { say ("failed", "why", called + " is an effect: it plays no notes."); return; }
        juce::String error;
        juce::AudioPluginFormatManager formats;
        formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
        plugin = formats.createPluginInstance (*pick, rateOf (m), blockOf (m), error);
        if (plugin == nullptr) { say ("failed", "why", called + " can't be opened: " + error); return; }
        drumPluginLog ("loaded " + plugin->getName() + " in " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - loadStart)) + " ms");
        startTimer (250);
        plugin->enableAllBuses();
        setState (m.getProperty ("state", {}).toString());
        prepare (m);
    }

    static double rateOf (const juce::var& m) { return juce::jlimit (8000.0, 384000.0, (double) m.getProperty ("rate", 48000.0)); }
    static int blockOf (const juce::var& m) { return juce::jlimit (16, (int) DrumShared::kMaxBlock, (int) m.getProperty ("block", 512)); }

    void prepare (const juce::var& m)
    {
        if (plugin == nullptr) return;
        player.reset();
        const double rate = rateOf (m);
        const int block = blockOf (m);
        plugin->releaseResources();
        plugin->setRateAndBufferSizeDetails (rate, block);
        plugin->prepareToPlay (rate, block);
        shared->maxBlock.store (block);
        const int outs = plugin->getTotalNumOutputChannels();
        shared->channels.store (juce::jlimit (2, (int) DrumShared::kChannels, outs));
        shared->latency.store (plugin->getLatencySamples());
        player = std::make_unique<Player> (*shared, *wake, *plugin);
        player->startRealtimeThread (juce::Thread::RealtimeOptions {}.withPriority (9).withApproximateAudioProcessingTime (block, rate));
        shared->done.store (shared->asked.load());
        shared->ready.store ((juce::uint32) (int) m.getProperty ("ready", 0));
    }

    void setState (const juce::String& text)
    {
        if (plugin == nullptr || text.isEmpty()) return;
        juce::MemoryBlock state;
        if (state.fromBase64Encoding (text)) plugin->setStateInformation (state.getData(), (int) state.getSize());
        lastState = text;
    }

    void sendState()
    {
        if (plugin == nullptr) return;
        juce::MemoryBlock state;
        plugin->getStateInformation (state);
        const auto text = state.toBase64Encoding();
        if (text == lastState) return;
        lastState = text;
        say ("state", "state", text);
    }

    /** Counts up for Hedron to see, and ends the program when Hedron is gone. */
    struct Heart final : juce::Thread
    {
        explicit Heart (DrumShared& s) : Thread ("heart"), shared (s) {}
        ~Heart() override { stopThread (1000); }
        void run() override
        {
            while (! threadShouldExit())
            {
                shared.heart.fetch_add (1);
               #if ! JUCE_WINDOWS
                if (getppid() == 1) std::_Exit (0);
               #endif
                wait (100);
            }
        }
        DrumShared& shared;
    };

    /** Plays a block whenever Hedron asks for one. */
    struct Player final : juce::Thread
    {
        Player (DrumShared& s, SharedSemaphore& w, juce::AudioPluginInstance& p) : Thread ("drums"), shared (s), wake (w), plugin (p)
        {
            buffer.setSize (juce::jmax (2, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()), DrumShared::kMaxBlock);
            midi.ensureSize (4096);
        }
        ~Player() override
        {
            signalThreadShouldExit();
            wake.post();
            stopThread (2000);
        }
        void run() override
        {
            while (! threadShouldExit())
            {
                wake.wait();
                if (threadShouldExit()) return;
                const auto turn = shared.asked.load (std::memory_order_acquire);
                if (turn == shared.done.load()) continue;
                const int n = juce::jlimit (1, (int) DrumShared::kMaxBlock, shared.samples);
                midi.clear();
                for (int i = 0; i < juce::jmin (shared.numNotes, (int) DrumShared::kMaxNotes); ++i)
                {
                    const auto& e = shared.notes[i];
                    const juce::uint8 data[3] { e.status, e.note, e.velocity };
                    midi.addEvent (data, 3, e.offset);
                }
                juce::AudioBuffer<float> b (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), n);
                b.clear();
                {
                    juce::ScopedNoDenormals noDenormals;
                    const juce::ScopedLock sl (plugin.getCallbackLock());
                    if (! plugin.isSuspended()) plugin.processBlock (b, midi);
                }
                const int outs = plugin.getTotalNumOutputChannels();
                for (int c = 0; c < shared.channels.load(); ++c)
                {
                    if (c < outs) juce::FloatVectorOperations::copy (shared.audio[c], b.getReadPointer (c), n);
                    else if (c == 1 && outs == 1) juce::FloatVectorOperations::copy (shared.audio[1], b.getReadPointer (0), n);
                    else juce::FloatVectorOperations::clear (shared.audio[c], n);
                }
                shared.done.store (turn, std::memory_order_release);
            }
        }
        DrumShared& shared;
        SharedSemaphore& wake;
        juce::AudioPluginInstance& plugin;
        juce::AudioBuffer<float> buffer;
        juce::MidiBuffer midi;
    };

    // ---- its window
    struct Window final : juce::DocumentWindow
    {
        Window (DrumPluginApp& a, const juce::String& title) : DocumentWindow (title, juce::Colours::black, closeButton), app (a)
        {
            setUsingNativeTitleBar (true);
        }
        void closeButtonPressed() override { app.closeWindow(); }
        DrumPluginApp& app;
    };

    void showWindow()
    {
        if (plugin == nullptr) return;
        if (window == nullptr)
        {
            auto* editor = plugin->createEditorIfNeeded();
            if (editor == nullptr) editor = new juce::GenericAudioProcessorEditor (*plugin);
            window = std::make_unique<Window> (*this, plugin->getName() + " (Hedron's drums)");
            const bool sizes = editor->isResizable();
            window->setContentOwned (editor, true);
            window->setResizable (sizes, false);
            window->centreWithSize (window->getWidth(), window->getHeight());
            shared->windowOpen.store (1);
            drumPluginLog ("its window opened");
        }
        window->setVisible (true);
        // (a scripted run never takes the keyboard and mouse from whoever sits at the computer)
        if (juce::SystemStats::getEnvironmentVariable ("HEDRON_APP_SCRIPT", {}).isEmpty())
        {
            juce::Process::makeForegroundProcess();
            window->toFront (true);
        }
    }

    void closeWindow()
    {
        if (window == nullptr) return;
        shared->windowOpen.store (0);
        drumPluginLog ("its window closed");
        sendState();
        juce::MessageManager::callAsync ([this] { window.reset(); });
    }

    void timerCallback() override
    {
        // Hedron sees that this program's message thread is free (a plugin loading holds it up), and gets what was
        // set in the window every three seconds while it's open
        if (shared != nullptr) shared->mainBeat.fetch_add (1);
        if (window != nullptr && ++ticks % 12 == 0) sendState();
    }

    static void crashed()
    {
        // (as little as can be done in a crash: the log line was opened beforehand)
        static const char line[] = "the plugin crashed: its program ends, Hedron starts it again\n";
        if (crashLog >= 0) { [[maybe_unused]] auto n = ::write (crashLog, line, sizeof (line) - 1); }
        std::_Exit (3);
    }
    static inline int crashLog = -1;
    int ticks = 0;

    std::unique_ptr<juce::MemoryMappedFile> memory;
    std::unique_ptr<SharedSemaphore> wake;
    DrumShared* shared = nullptr;
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    std::unique_ptr<Player> player;
    std::unique_ptr<Heart> heart;
    std::unique_ptr<Window> window;
    juce::String lastState;
};

} // namespace

bool startedAsDrumPlugin()
{
    return juce::JUCEApplicationBase::getCommandLineParameters().trim().startsWith ("--" + juce::String (kDrumPluginWord) + ":");
}

juce::JUCEApplicationBase* makeDrumPluginApp() { return new DrumPluginApp(); }

} // namespace sl::app
