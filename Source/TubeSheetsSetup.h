#pragma once

#include "TubePages.h"
#include "AppLogic.h"

namespace sl::app { class AppSession; }

namespace sl::tube
{

// The sheets of getting ready to play: Setup's five steps (TubeSheetsSetup.cpp), the place's editor and the REAPER
// report (TubeSheetsPlace.cpp), the gig check and the foot switch (TubeSheetsGig.cpp).

/** Setup: the interface, the place, the set, the devices, a try. step < 0: the first step that still has something
    open. */
void openSetup (Frontend&, int step);
/** The gig check: what won't work, each line with its fix. beforePlay: PLAY asked for it (Play is on it). */
void openGigCheck (Frontend&, bool beforePlay);
/** The place in use: what goes where, its name, the outputs' names. */
void openPlace (Frontend&);
/** What came over from REAPER, with each track's role to confirm. */
void openReport (Frontend&);
/** About Hedron: the build, the licence, the ASIO notices with Steinberg's logo (TubeHelp.cpp). */
void openAbout (Frontend&);
/** The foot switch: its input, and per command a Learn ("press the pedal"). */
void openFootSwitch (Frontend&);
/** The MIDI monitor: every message that comes in, newest at the top, and what Hedron did with it (TubeSheetsMonitor.cpp).
    Whatever sheet is up waits under it. */
void openMidiMonitor (Frontend&);
/** Save a report...: asks for a folder, then saves one zip there to send when something goes wrong (AppReport.h). */
void saveReport (Frontend&);

/** While the tube is on, what asks the session for Setup, the gig check (PLAY with a problem, Set > Gig check...)
    and the REAPER report gets the tube's sheets; the ones there were are back when the tube goes. The Frontend makes
    it. */
class SessionSheets
{
public:
    explicit SessionSheets (Frontend&);
    ~SessionSheets();

private:
    sl::app::AppSession& session;
    std::function<void()> setupWas, reportWas;
    std::function<void (bool)> gigWas;
};

/** What the sheets share. */
namespace setup
{
    /** A column of controls taller than its room: the wheel moves it by text rows. Controls are drawn only where they
        are whole on the screen (shows), text is clipped. */
    struct Scroll
    {
        int top = 0, contentH = 0, x0 = 0, y0 = 0, w0 = 0, h0 = 0;
        /** Returns where the content starts (y0 - top). Draw the content, then end with how far down it went. */
        int begin (Ui&, const std::string& id, int x, int y, int w, int h);
        bool shows (int y, int h) const { return y >= y0 && y + h <= y0 + h0; }
        void end (Ui&, int bottom);
        /** The width the content has (less the bar's when it scrolls). */
        int width() const { return contentH > h0 ? w0 - 9 : w0; }
    };

    /** The foot switch's pedal that also comes with the Helix's snapshot or preset changes (its echo), in a plain hint;
        empty when none does (as far as the MIDI monitor's last messages show). */
    juce::String echoHint (sl::app::AppSession&);

    /** Words into lines of whole characters (for a list of them). */
    juce::StringArray wrapLines (const juce::String& text, int chars);

    // what a click on a gig check line or a device box shows: the choices as a menu under (x, y)
    void placeMenu (Ui&, sl::app::AppSession&, int x, int y, int w);
    void trackDeviceMenu (Ui&, sl::app::AppSession&, int track, int x, int y, int w);
    void lightsDeviceMenu (Ui&, sl::app::AppSession&, int x, int y, int w);
    void padInputsMenu (Ui&, sl::app::AppSession&, int x, int y, int w);
    /** Off, the interface's outputs under the user's names (the single outputs after them); picked: where to. */
    void outputMenu (Ui&, const sl::app::OutputNames&, int numChannels, const std::vector<sl::TrackOutput>& current, int x, int y, int w,
                     std::function<void (std::vector<sl::TrackOutput>)> picked);

    /** Where each role goes in a place, its name, new places, the outputs' names (Setup's step 2, the place's sheet). */
    struct PlaceEditor
    {
        explicit PlaceEditor (Frontend& f);
        Frontend& front;
        sl::app::AppSession& session;
        juce::String shown;           // the place shown (its name; empty: the one in use)
        bool names = false;           // the outputs' names instead of the roles
        int turn = -1;                // Test all in turn: the role it is at (-1: not testing)
        double nextAt = 0.0;
        bool intro = true;            // the explanation over it, when there's room

        juce::String placeName();
        void draw (Ui&, int x, int y, int w, int h);

    private:
        int current (const std::vector<sl::OutputLayout>&);
        void save (std::vector<sl::OutputLayout>, int at);
        void speak (int role);
        void drawRoles (Ui&, int x, int y, int w, int h);
        void drawNames (Ui&, int x, int y, int w, int h);
    };

    /** What came over from REAPER: the set now, each audio track's role to confirm, the report, Save next to the
        project (Setup's step 3, the report's sheet). */
    struct Report
    {
        explicit Report (Frontend& f) : front (f), session ((*f.app)) {}
        Frontend& front;
        sl::app::AppSession& session;
        void draw (Ui&, int x, int y, int w, int h);
    };
}

}
