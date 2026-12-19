#include "Updater.h"
#include "ReleaseNotes.h"
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#if ! JUCE_WINDOWS
 #include <unistd.h>
 #include <cstdlib>
#endif

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shellapi.h>
#endif

namespace sl
{

namespace
{
    juce::String assetName()
    {
       #if JUCE_WINDOWS
        return "Hedron-Windows-update.zip";
       #elif JUCE_MAC
        return "Hedron-macOS-update.zip";
       #else
        return "Hedron-Linux-update.zip";
       #endif
    }

    /** The plugin or app that's running: a .vst3 / .component / .app bundle folder, or Hedron.exe. */
    juce::File runningProduct()
    {
        auto f = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
        for (auto p = f; p.getFullPathName().isNotEmpty() && p != p.getParentDirectory(); p = p.getParentDirectory())
            if (p.isDirectory() && (p.hasFileExtension ("vst3") || p.hasFileExtension ("component") || p.hasFileExtension ("app")))
                return p;
        return f;   // Hedron.exe (the Windows standalone) is a single file
    }

    /** The running code itself (the file Windows keeps locked while it's loaded). */
    juce::File runningBinary()
    {
       #if JUCE_WINDOWS
        wchar_t path[MAX_PATH] = {};
        HMODULE module = nullptr;
        GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR) &runningBinary, &module);
        GetModuleFileNameW (module, path, MAX_PATH);
        return juce::File (juce::String (path));
       #else
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile);
       #endif
    }
}

juce::String Updater::apiUrl()
{
    const auto test = juce::SystemStats::getEnvironmentVariable ("HEDRON_UPDATES_API", {});
    return test.isNotEmpty() ? test : juce::String (releasesApi);
}

bool Updater::relaunchWhenQuit()
{
   #if JUCE_WINDOWS
    return false;
   #else
    const auto product = runningProduct();
    const auto pid = juce::String ((int) getpid());
   #if JUCE_MAC
    const auto start = "open " + product.getFullPathName().quoted ('\'');
   #else
    const auto start = product.getFullPathName().quoted ('\'') + " >/dev/null 2>&1";
   #endif
    // waits (up to a minute) for this process to end, then starts the new one; runs on after we quit
    const auto cmd = "(i=0; while kill -0 " + pid + " 2>/dev/null; do sleep 0.2; i=$((i+1)); [ $i -gt 300 ] && exit 0; done; "
                   + start + ") >/dev/null 2>&1 &";
    return std::system (cmd.toRawUTF8()) == 0;
   #endif
}

juce::String Updater::versionText()
{
    return "Hedron " + juce::String (JucePlugin_VersionString) + (currentBuild() > 0 ? ", build " + juce::String (currentBuild()) : juce::String (", developer build"));
}

Updater::Updater() : juce::Thread ("Hedron updater")
{
    // a previous update on Windows renamed the locked file out of the way; it can go now
    auto old = juce::File (runningBinary().getFullPathName() + ".old");
    if (old.existsAsFile()) old.deleteFile();
}

Updater::~Updater()
{
    stopThread (15000);
}

Updater::State Updater::getState() const   { const juce::ScopedLock sl (lock); return state; }
juce::String Updater::getMessage() const   { const juce::ScopedLock sl (lock); return message; }
juce::String Updater::getNotes() const     { const juce::ScopedLock sl (lock); return notes; }

void Updater::setState (State s, const juce::String& m)
{
    {
        const juce::ScopedLock sl (lock);
        state = s;
        message = m;
    }
    sendChangeMessage();
}

void Updater::check (bool quiet)
{
    if (isThreadRunning()) return;
    if (quiet && checkedThisSession.exchange (true)) return;   // the quiet check runs once per session
    // (a developer build has no number to compare: no quiet check, nothing asked of the network in tests)
    if (quiet && currentBuild() == 0 && juce::SystemStats::getEnvironmentVariable ("HEDRON_UPDATES_API", {}).isEmpty()) return;
    quietCheck = quiet;
    wantInstall = false;
    startThread();
}

bool Updater::installsItself() const
{
    const juce::ScopedLock sl (lock);
    return assetUrl.isNotEmpty();
}

void Updater::install()
{
    if (isThreadRunning() || getState() != State::Available) return;
    if (! installsItself())
    {
        // a sold build: its download page opens in the browser
        const auto page = [this] { const juce::ScopedLock sl (lock); return pageUrl; }();
        if (page.isNotEmpty()) juce::URL (page).launchInDefaultBrowser();
        return;
    }
    wantInstall = true;
    startThread();
}

void Updater::run()
{
    if (wantInstall) doInstall();
    else doCheck();
}

void Updater::doCheck()
{
    if (! quietCheck) setState (State::Checking, "Looking for updates...");

    int status = 0;
    auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                       .withConnectionTimeoutMs (8000)
                       .withStatusCode (&status)
                       .withExtraHeaders ("User-Agent: Hedron-updater\r\nAccept: application/vnd.github+json");
    std::unique_ptr<juce::InputStream> in (juce::URL (apiUrl()).createInputStream (options));
    if (in == nullptr || status == 0)
    {
        setState (quietCheck ? State::Idle : State::Offline, "Couldn't reach the update server (no internet?).");
        return;
    }
    if (status == 404)
    {
        setState (quietCheck ? State::Idle : State::UpToDate, "No updates published yet.");
        return;
    }

    const auto json = juce::JSON::parse (in->readEntireStreamAsString());
    const int build = json.getProperty ("tag_name", "").toString().retainCharacters ("0123456789").getIntValue();
    juce::String url;
    if (auto* assets = json.getProperty ("assets", {}).getArray())
        for (auto& a : *assets)
            if (a.getProperty ("name", "").toString() == assetName())
                url = a.getProperty ("browser_download_url", "").toString();

    {
        const juce::ScopedLock sl (lock);
        const auto body = json.getProperty ("body", "").toString();
        notes = releasenotes::whatsNew (body);
        pageUrl = releasenotes::getItUrl (body);
        assetUrl = url;
    }
    latestBuild = build;

    if (currentBuild() == 0)
    {
        // a local developer build has no number: it's newer than anything published, never "update" it
        setState (quietCheck ? State::Idle : State::UpToDate,
                  "Developer build: updates are for installed builds (newest published: build " + juce::String (build) + ").");
        return;
    }
    const auto page = [this] { const juce::ScopedLock sl (lock); return pageUrl; }();
    if (build <= currentBuild() || (url.isEmpty() && page.isEmpty()))
        setState (quietCheck ? State::Idle : State::UpToDate,
                  "You have the newest version (build " + juce::String (juce::jmax (build, currentBuild())) + ").");
    else if (url.isEmpty())
        // a sold build: the notes say where it's downloaded
        setState (State::Available, "Build " + juce::String (build) + " is out (you have build " + juce::String (currentBuild())
                                        + "). Get it from the download page.");
    else
        setState (State::Available, "Build " + juce::String (build) + " is ready (you have build " + juce::String (currentBuild()) + ").");
}

void Updater::doInstall()
{
    const int build = latestBuild.load();
    const auto url = [this] { const juce::ScopedLock sl (lock); return assetUrl; }();
    setState (State::Downloading, "Downloading build " + juce::String (build) + "...");

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Hedron update " + juce::String (build));
    dir.deleteRecursively();
    dir.createDirectory();
    auto zipFile = dir.getChildFile ("update.zip");

    {
        int status = 0;
        auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                           .withConnectionTimeoutMs (15000)
                           .withStatusCode (&status)
                           .withNumRedirectsToFollow (8)
                           .withExtraHeaders ("User-Agent: Hedron-updater");
        std::unique_ptr<juce::InputStream> in (juce::URL (url).createInputStream (options));
        juce::FileOutputStream out (zipFile);
        if (in == nullptr || ! out.openedOk() || status >= 400 || out.writeFromInputStream (*in, -1) <= 0)
        {
            setState (State::Failed, "The download didn't work. Try again later, or use the zip.");
            return;
        }
    }

    auto unzipped = dir.getChildFile ("new");
    {
        juce::ZipFile zip (zipFile);
        if (zip.getNumEntries() == 0 || zip.uncompressTo (unzipped).failed())
        {
            setState (State::Failed, "The download was damaged. Try again.");
            return;
        }
       #if ! JUCE_WINDOWS
        // the zip keeps each file's Unix rights; JUCE unpacks without them: the programs get their execute right back
        for (int i = 0; i < zip.getNumEntries(); ++i)
            if (const auto* e = zip.getEntry (i); e != nullptr && ! e->isSymbolicLink && ((e->externalFileAttributes >> 16) & 0111) != 0)
                if (auto f = unzipped.getChildFile (e->filename); f.existsAsFile())
                    f.setExecutePermission (true);
       #endif
    }

    juce::String error;
    if (installFrom (unzipped, error))
        setState (State::Installed, error.isNotEmpty() ? error
                                    : "Build " + juce::String (build) + " is installed. Start Hedron again (in REAPER: restart REAPER) to use it.");
    else
        setState (State::Failed, error);
}

bool Updater::installFrom (const juce::File& unzipped, juce::String& error)
{
    const auto target = runningProduct();
    juce::File source;
    for (auto& f : unzipped.findChildFiles (juce::File::findFilesAndDirectories, true, target.getFileName()))
        if (f.isDirectory() == target.isDirectory()) { source = f; break; }
    if (! source.exists())
    {
        error = "The update has no " + target.getFileName() + ".";
        return false;
    }

   #if JUCE_WINDOWS
    // Windows keeps the running file locked, but lets us rename it: move it aside, then copy the new files in.
    const auto binary = runningBinary();
    const auto aside = juce::File (binary.getFullPathName() + ".old");
    aside.deleteFile();
    bool ok = binary.moveFileTo (aside);
    if (ok)
    {
        if (target.isDirectory())
            ok = source.copyDirectoryTo (target);
        else
            ok = source.copyFileTo (target);
        if (! ok) aside.moveFileTo (binary);   // put the old one back
    }
    if (ok) return true;

    // the VST3 folder needs admin rights: let Windows ask, and copy with a small script
    auto script = unzipped.getParentDirectory().getChildFile ("install.bat");
    juce::String bat;
    bat << "@echo off\r\n"
        << "move /Y \"" << binary.getFullPathName() << "\" \"" << aside.getFullPathName() << "\"\r\n";
    if (target.isDirectory())
        bat << "xcopy /E /Y /I \"" << source.getFullPathName() << "\" \"" << target.getFullPathName() << "\"\r\n";
    else
        bat << "copy /Y \"" << source.getFullPathName() << "\" \"" << target.getFullPathName() << "\"\r\n";
    script.replaceWithText (bat);
    const auto params = "/c \"" + script.getFullPathName() + "\"";
    const auto result = (INT_PTR) ShellExecuteW (nullptr, L"runas", L"cmd.exe", params.toWideCharPointer(), nullptr, SW_HIDE);
    if (result <= 32)
    {
        error = "Windows didn't allow the update. The new version is in " + source.getParentDirectory().getFullPathName()
              + ": copy " + source.getFileName() + " over the old one.";
        return false;
    }
    error = "Windows asked for permission. If you allowed it, the update is installed: restart REAPER to use it.";
    return true;
   #else
    // macOS: swap the whole bundle (the running code stays loaded until the host restarts)
    auto old = unzipped.getParentDirectory().getChildFile ("old-" + target.getFileName());
    old.deleteRecursively();
    if (! target.moveFileTo (old))
    {
        error = "Couldn't replace " + target.getFullPathName() + ".";
        return false;
    }
    if (! (source.isDirectory() ? source.copyDirectoryTo (target) : source.copyFileTo (target)))
    {
        old.moveFileTo (target);   // put the old one back
        error = "Couldn't copy the new version into " + target.getParentDirectory().getFullPathName() + ".";
        return false;
    }
    return true;
   #endif
}

} // namespace sl
