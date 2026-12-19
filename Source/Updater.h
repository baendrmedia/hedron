#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#ifndef HEDRON_BUILD
 #define HEDRON_BUILD 0   // local builds; CI sets the GitHub run number
#endif

namespace sl
{

/** Checks the public release page for a newer build and installs it over the running plugin (or app), or, for a
    build that's sold, points to the page where it's downloaded.

    Releases live in a public repository (no source; the source is baendrmedia/hedron): each release is tagged
    "build-<n>". It carries Hedron-Windows-update.zip, Hedron-macOS-update.zip and Hedron-Linux-update.zip (installed
    here: the files on disk are replaced, the host keeps the old code loaded until it restarts), and its notes with a
    "Get it: <address>" line (ReleaseNotes.h): without its zip, "install" opens that page in the browser. (Builds 44
    and older looked for Hedron-<system>.zip and unpacked it without the programs' execute rights: a release has no
    zips by those names, so they get the page instead.) */
class Updater : public juce::ChangeBroadcaster,
                private juce::Thread
{
public:
    Updater();
    ~Updater() override;

    enum class State { Idle, Checking, UpToDate, Available, Downloading, Installed, Failed, Offline };

    static int currentBuild() { return HEDRON_BUILD; }
    static juce::String versionText();

    /** Looks for a newer build in the background. quiet: no "you're up to date" (used when the window opens). */
    void check (bool quiet);
    /** Downloads and installs the newest build, or opens its download page (installsItself() false). */
    void install();
    bool installsItself() const;

    State getState() const;
    juce::String getMessage() const;     // one line for the UI
    juce::String getNotes() const;       // what's new in the newest build
    int getLatestBuild() const { return latestBuild.load(); }
    bool updateAvailable() const { return getState() == State::Available; }

    // listeners (ChangeListener) hear about every state change, on the message thread

    static constexpr const char* releasesApi = "https://api.github.com/repos/baendrmedia/hedron-releases/releases/latest";
    /** releasesApi, or HEDRON_UPDATES_API from the environment (to try an update against a test server). */
    static juce::String apiUrl();

    /** The app, after an update: starts it again as soon as this one has quit (Mac and Linux; gives up after a
        minute, when the quit was cancelled). False where it can't. The caller then asks the app to quit. */
    static bool relaunchWhenQuit();

private:
    void run() override;
    void doCheck();
    void doInstall();
    void setState (State, const juce::String& message);
    bool installFrom (const juce::File& unzipped, juce::String& error);

    mutable juce::CriticalSection lock;
    State state = State::Idle;
    juce::String message, notes, assetUrl, pageUrl;
    std::atomic<int> latestBuild { 0 };
    std::atomic<bool> wantInstall { false }, quietCheck { false };
    std::atomic<bool> checkedThisSession { false };
};

} // namespace sl
