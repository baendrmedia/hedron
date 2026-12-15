#pragma once

// What the tube asks of whatever it runs in: the transport, the set's songs and parts, the lights' Blackout and Work
// light. The Hedron app answers from its session (it plays the set itself); the plugin answers from REAPER (through
// ReaperBridge) and the lights' processor. The pages that are only about the app's own set (Set, Mixer, places,
// gigs, recording) use the session itself, and aren't there in the plugin.

#include <memory>
#include <vector>
#include "AppLogic.h"
#include "AppControl.h"

class HedronProcessor;
namespace sl::app { class AppSession; }

namespace sl::tube
{

class Frontend;

class Host
{
public:
    virtual ~Host() = default;

    /** The app (its own set, audio and devices) or the plugin (REAPER plays). */
    virtual bool isApp() const = 0;

    // the transport
    virtual bool isPlaying() const = 0;
    virtual double position() const = 0;
    virtual void play() = 0;
    virtual void stop() = 0;
    virtual void togglePlay() = 0;    // Stage mode, the foot switch: stop goes to the song's start
    virtual void togglePause() = 0;   // the window: stop stays where it is
    virtual void seek (double seconds) = 0;

    // the set's songs: the app's regions, REAPER's regions
    virtual std::vector<app::SongInfo> songs() const = 0;
    virtual int currentSong() const = 0;
    virtual void goToSong (int song, bool andPlay = false) = 0;
    virtual void stepSong (int delta) = 0;
    virtual void stepPart (int delta) = 0;
    /** The light show's song (Show::songs) for a song of the set, -1 if it has none. */
    virtual int showSong (int song) const = 0;
    /** A song of the light show with no song in the set (its region is gone). */
    virtual bool isLeftoverSong (int showSong) const = 0;
    virtual bool removeLeftoverSong (int showSong) = 0;
    virtual bool setShowSongColours (int showSong, const SongPalette&) = 0;
    /** A new song: the app's from its audio files (its sheet), the plugin's a REAPER region over the selected audio. */
    virtual void addSong (Frontend&) = 0;
    /** The plugin: a song (a REAPER region) renamed, or taken out with its region (asked first). The app's songs are
        the Set page's; these do nothing there. */
    virtual void renameSong (Frontend&, int) {}
    virtual void deleteSong (Frontend&, int) {}
    /** The tempo at a time (beats a minute); 0 when it isn't known (the plugin). */
    virtual double bpmAt (double seconds) const = 0;
    /** "12.3": the bar and beat at a time, counted from `from` (a song's start); empty when it isn't known. */
    virtual juce::String barAt (double from, double seconds) const = 0;
    /** Where the set is, for the transport and Stage mode. */
    virtual app::StageView stageView() = 0;

    // the lights
    virtual bool blackout() const = 0;
    virtual void setBlackout (bool) = 0;
    virtual bool workLight() const = 0;
    virtual void setWorkLight (bool) = 0;
    /** Stop + blackout (Stage mode's red key). */
    virtual void panic() { stop(); setBlackout (true); }

    // the set
    virtual juce::String setName() const = 0;
    virtual bool looksDirty() const = 0;
    /** The light show alone (looks, pads, parts, rig) to and from a .hedron file: the plugin's show is the project's,
        these move it to another project; the app has them in its File menu (Light show alone). */
    virtual void saveLightShow (Frontend&) = 0;
    virtual void loadLightShow (Frontend&) = 0;
    /** A key went up (or may have): the app's hold pads stop. */
    virtual void keysChanged() {}
    /** A few dozen times a second, from the view (the message thread): what the host keeps up to date itself. */
    virtual void tick() {}

    /** The app's session (nullptr in the plugin). */
    virtual app::AppSession* session() { return nullptr; }
};

/** The Hedron app's: its session. */
std::unique_ptr<Host> makeAppHost (app::AppSession&);
/** The plugin's: REAPER and the lights' processor. */
std::unique_ptr<Host> makePluginHost (HedronProcessor&);

}
