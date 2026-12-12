#pragma once

#include "DrumTriggers.h"

#include <juce_events/juce_events.h>
#include <functional>

namespace sl::app
{

/** What Hedron and the drum plugin's own program share, block by block (a small file both have in memory). */
struct DrumShared
{
    static constexpr int kMaxBlock = 4096, kMaxNotes = 64, kChannels = 2 * kPluginPairs;
    std::atomic<juce::uint32> asked, done;     // the block asked for, the block that's done
    std::atomic<juce::uint32> ready;           // the plugin is loaded and prepared: the number it was asked with
    std::atomic<juce::uint32> heart;           // counts up while the program runs
    std::atomic<juce::uint32> mainBeat;        // counts up while its message thread is free (not loading)
    std::atomic<int> windowOpen;               // its window is up: someone is working in it
    std::atomic<int> channels, latency;
    std::atomic<int> maxBlock;                 // the longest block the plugin is prepared for
    int samples, numNotes;
    PluginNote notes[kMaxNotes];
    float audio[kChannels][kMaxBlock];
};

/** A named semaphore two programs share. */
class SharedSemaphore
{
public:
    SharedSemaphore (const juce::String& name, bool make);
    ~SharedSemaphore();
    bool isOpen() const { return handle != nullptr; }
    void post();
    void wait();
    static juce::String newName();
private:
    void* handle = nullptr;
    juce::String made;                          // its name, when it was made here (it goes away with it)
    JUCE_DECLARE_NON_COPYABLE (SharedSemaphore)
};

/** The word the app is started with to be a plugin's own program (DrumPluginApp) instead of Hedron. */
constexpr const char* kDrumPluginWord = "hedrondrums";

/** A line in the drum plugin's log (~/Library/Logs/Hedron/Drum plugin.log on the Mac, Hedron's settings folder
    elsewhere): when it was started, loaded, stopped and why. Any thread, any of the two programs. */
void drumPluginLog (const juce::String& line);
juce::File drumPluginLogFile();

/** The VST3 plugins on this computer (by their files, nothing is loaded), drum plugins and samplers first. */
struct DrumPluginFile { juce::File file; juce::String name; bool drums = false; };
std::vector<DrumPluginFile> findDrumPlugins();
/** The .vst3 a set names, on this computer: there, or of the same name in one of the usual folders. */
juce::File locateDrumPlugin (const juce::String& path);

/** The drum plugin: a VST3 running in a program of its own (a second Hedron without a window), so it can crash without
    taking the set with it. Each audio block is handed over and waited for (about 0.03 ms on top of the plugin's own
    work); a plugin that's loading, gone, stuck or too slow just isn't there for that block, and Hedron's own sounds play.
    One that crashed or hangs is started again. */
class DrumPlugin final : public DrumEngine,
                         private juce::ChildProcessCoordinator,
                         private juce::Thread
{
public:
    DrumPlugin();
    ~DrumPlugin() override;

    /** The plugin from now on, and what it's set to (message thread); an empty one: none. */
    void use (const DrumKitPlugin&);
    /** The interface's rate and block (not while audio runs). */
    void prepare (double rate, int block);
    /** The plugin's own window (its program shows it). */
    void showWindow();
    /** Once more, after it gave up. */
    void tryAgain();

    enum class Status { None, Loading, Playing, Busy, Again, Failed, GaveUp };
    Status status() const { return now.load(); }
    /** Why it failed, in words (Failed). */
    juce::String problem() const;
    /** Pairs of outputs it has (1 to kPluginPairs), and how much later it plays (samples). */
    int pairs() const { return juce::jlimit (1, kPluginPairs, channels() / 2); }
    int latency() const;
    /** How often its program was started (tests). */
    int starts() const { return launches.load(); }

    /** What it's set to changed, in its window (message thread). */
    std::function<void (const juce::String& state)> onState;
    /** Its status changed (message thread). */
    std::function<void()> onChange;

    // audio thread
    bool begin (int samples, const PluginNote*, int count) override;
    bool finish (double untilMs) override;
    int channels() const override;
    const float* channel (int c) const override;

private:
    struct Link
    {
        juce::File file;
        std::unique_ptr<juce::MemoryMappedFile> memory;
        std::unique_ptr<SharedSemaphore> wake;
        DrumShared* shared = nullptr;
    };
    void run() override;
    void handleMessageFromWorker (const juce::MemoryBlock&) override;
    void handleConnectionLost() override { lost.store (true); notify(); }
    bool launch();
    void stop();
    void say (const juce::var&);
    void set (Status);

    juce::CriticalSection lock;
    juce::String wantFile, wantState, why;      // (lock)
    juce::String knownState;                    // what the plugin has, as far as we know (lock)
    double rate = 48000.0;                      // (lock)
    int block = 512;                            // (lock)
    std::vector<juce::var> outbox;              // (lock)
    std::atomic<bool> again { false }, lost { false };

    // its thread
    juce::String runFile;
    bool running = false;
    double launchedMs = 0.0, beatMs = 0.0, busyMs = 0.0, mainMs = 0.0;
    juce::uint32 beatSeen = 0, doneSeen = 0, mainSeen = 0;
    bool saidBusy = false;
    std::vector<double> crashes;
    std::vector<std::unique_ptr<Link>> links;   // kept until the end: the audio thread may be in the last one

    std::atomic<Link*> link { nullptr };
    std::atomic<juce::uint32> wantReady { 0 };  // what `ready` has to say; 0: don't ask
    juce::uint32 number = 0;                    // (lock)
    Link* working = nullptr;                    // (audio thread)
    std::atomic<Status> now { Status::None };
    std::atomic<int> launches { 0 };

    JUCE_DECLARE_WEAK_REFERENCEABLE (DrumPlugin)
};

} // namespace sl::app
