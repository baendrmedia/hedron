#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#ifndef HEDRON_BUILD
 #define HEDRON_BUILD 0   // local builds; CI sets the GitHub run number
#endif

namespace sl
{

/** Checks the public release page for a newer build and installs it over the running plugin (or app).

    Releases live in a public repository (only the built plugin and the manual, no source):
    each release is tagged "build-<n>" and carries Hedron-Windows.zip and Hedron-macOS.zip.
    Installing replaces the files on disk; the host keeps the old code loaded until it restarts. */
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
    /** Downloads and installs the newest build. */
    void install();

    State getState() const;
    juce::String getMessage() const;     // one line for the UI
    juce::String getNotes() const;       // what's new in the newest build
    int getLatestBuild() const { return latestBuild.load(); }
    bool updateAvailable() const { return getState() == State::Available; }

    // listeners (ChangeListener) hear about every state change, on the message thread

    static constexpr const char* releasesApi = "https://api.github.com/repos/baendrmedia/hedron-releases/releases/latest";

private:
    void run() override;
    void doCheck();
    void doInstall();
    void setState (State, const juce::String& message);
    bool installFrom (const juce::File& unzipped, juce::String& error);

    mutable juce::CriticalSection lock;
    State state = State::Idle;
    juce::String message, notes, assetUrl;
    std::atomic<int> latestBuild { 0 };
    std::atomic<bool> wantInstall { false }, quietCheck { false };
    std::atomic<bool> checkedThisSession { false };
};

} // namespace sl
