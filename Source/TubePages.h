#pragma once

#include "Tube.h"
#include "TubeStageView.h"
#include "Updater.h"
#include "Model.h"
#include "TubeHost.h"

class HedronProcessor;
namespace sl::app { class AppSession; }

namespace sl::tube
{

class Frontend;
class StageWindow;
class SessionSheets;

/** One page of the tube (Set, Show, Timeline...). It is drawn again from the app's state every frame: it keeps
    no copy of that state, only what belongs to the page itself (what is selected, which sub-page is up). It asks
    the session and the lights' processor and calls what the old pages call. Each page is in its own file
    (TubeSet.cpp, TubeShow.cpp...), made by its make...Page function below. */
class Page
{
public:
    explicit Page (Frontend&);
    virtual ~Page() = default;

    /** The page's room: below the header, above the transport. Title text of a pane sits 6 pixels above its y. */
    virtual void draw (Ui&, int x, int y, int w, int h) = 0;
    /** A key the page uses itself (true: used). Text fields and menus have had it before; the tabs' keys (F1 to
        F7), the sheets and the app's keys (Space, Page Up...) come after. */
    virtual bool keyPressed (const juce::KeyPress&) { return false; }
    /** The page is the one on the screen now. */
    virtual void shown() {}
    /** Files dragged onto the window while the page is up: whether it takes them, and them dropped at (x, y), in
        tube pixels. */
    virtual bool wantsFiles (const juce::StringArray&) { return false; }
    virtual void filesDropped (const juce::StringArray&, int, int) {}
    /** What dropping the files here does, said over the page while they are dragged over it. */
    virtual juce::String dropText() const { return {}; }

protected:
    Frontend& front;
    Host& host;                        // the app or the plugin: the transport, the songs, Blackout
    sl::app::AppSession* const app;    // the app's session (nullptr in the plugin)
    HedronProcessor& processor;
    Look& look;
};

/** A sheet: a pane over the page, with everything under it dimmed and out of reach until it is closed (its Close
    in the frame, Esc, or front.closeSheet()). Open one with front.open (std::make_unique<...>()). */
class Sheet
{
public:
    virtual ~Sheet() = default;

    juce::String title;
    int width = 420, height = 240;   // of the pane, in tube pixels; the screen has the last word
    bool closable = true;            // Close in the frame and Esc
    /** A sheet another one is opened over (a question, a sheet it asked for) waits under it and is back when that one
        is closed, instead of going (Setup, as the old interface has it). A sheet that keeps itself so replaces it. */
    bool keepUnder = false;
    /** A question: whatever sheet is up waits under it and is back when it is answered. */
    bool onTop = false;
    /** The inside of the pane. */
    virtual void draw (Ui&, int x, int y, int w, int h) = 0;
    virtual bool keyPressed (const juce::KeyPress&) { return false; }
    /** It is going away (closed by any way). */
    virtual void closed() {}
};

/** One answer to a question (Frontend::ask). */
struct Answer
{
    juce::String label;              // a verb: "Delete", "Keep"
    const char* icon = nullptr;
    std::function<void()> act;
    bool danger = false;             // red: it cannot be taken back
    bool esc = false;                // Esc gives this one (none marked: the last)
};

/** The tube's screen: the header, the page that is on, the transport along the bottom, and a sheet over them when
    one is open. */
class Frontend
{
public:
    Frontend (Host&, HedronProcessor&, Look&);
    ~Frontend();

    enum Tab { tabSet, tabShow, tabTimeline, tabLights, tabMixer, tabHelp, tabSettings, numTabs };
    static const char* tabName (int tab);
    int tab = tabSet;
    void setTab (int);

    void draw (Ui&);
    bool keyPressed (const juce::KeyPress&);

    Host& host;
    sl::app::AppSession* const app;   // the app's session; nullptr in the plugin (no Set, Mixer or the app's sheets there)
    HedronProcessor& processor;
    Look& look;
    /** The Lights page on this section the next time it is drawn (0 Patch, 1 Look, 2 Calibrate, 3 MIDI; -1: as left). */
    int lightsSectionAsked = -1;
    /** Is this tab there (the plugin has no Set and no Mixer)? */
    bool hasTab (int t) const { return juce::isPositiveAndBelow (t, (int) numTabs) && pages[t] != nullptr; }

    // sheets (they open and close between two frames, so one can close itself from its own button)
    void open (std::unique_ptr<Sheet>);
    void closeSheet();
    bool sheetOpen() const { return (sheet != nullptr && ! sheetClosing) || nextSheet != nullptr; }
    juce::String sheetTitle() const;
    /** A question with its answers as buttons, left to right; Esc is the last one. */
    void ask (const juce::String& title, const juce::String& text, std::vector<Answer> answers);
    /** The same, for a question that comes from outside the page (the session's "Save the changes?"): a sheet that
        is up waits under it and is back when it is answered. */
    void askOver (const juce::String& title, const juce::String& text, std::vector<Answer> answers);
    /** Something to read, with one button to close it. */
    void say (const juce::String& title, const juce::String& text);
    /** A line of text to give (a name): a field with `value` in it, the verb's button and Cancel. Return keeps it
        (twice while typing: the first ends the typing), Esc doesn't. */
    void prompt (const juce::String& title, const juce::String& text, const juce::String& value, std::function<void (const juce::String&)> done, const juce::String& verb = "Save");

    // what several pages show
    /** A row of the setlist: its play sign, number, name and length; a click goes there. */
    void songRow (Ui&, int song, int x, int y, int w, bool wide);
    /** The stage view (LiveStage), in this box. picked: the lights picked on the page; pick: others were picked on the stage. */
    void stage (Ui&, int x, int y, int w, int h);
    void stage (Ui&, int x, int y, int w, int h, const std::vector<int>& picked, std::function<void (const std::vector<int>&)> pick);
private:
    void stage (Ui&, int x, int y, int w, int h, const std::vector<int>& picked, std::function<void (const std::vector<int>&)> pick, bool picks);
public:
    /** Where the page that is up wants the stage view in this frame. */
    LiveStage::Ask stageAsk;
    /** Draws the stage view there, as the page draws it (TubeView's). */
    std::function<void (Ui&, const LiveStage::Ask&)> drawStage;
    /** The next stage asked for shows the picked light close up in 3D (once: set it before each Frontend::stage). */
    bool stageCloseUp = false;
    /** The visualizer in a window of its own (a second screen): open, and open or close it. It stays open across the
        pages; closing the window puts the visualizer back on the page. */
    bool stageOut() const { return stageWindow != nullptr; }
    void setStageOut (bool out);
    /** The other theme (Terminal, the picture tube, or Plain). */
    std::function<void (bool plain)> onLook;
    /** How big everything is (View > UI size), in percent: the sizes there are on this screen, the one that is on. */
    std::function<std::vector<int>()> uiSizes;
    std::function<int()> uiSize;
    std::function<void (int)> setUiSize;

    // files dragged onto the window: the page that is up takes them (not while a sheet is open)
    bool wantsFiles (const juce::StringArray& files) { return sheet == nullptr && nextSheet == nullptr && pages[tab] != nullptr && pages[tab]->wantsFiles (files); }
    void filesDropped (const juce::StringArray& files, int x, int y) { dropHover = false; if (wantsFiles (files)) pages[tab]->filesDropped (files, x, y); }
    /** Files that this page takes are being dragged over the window: it's outlined, with what a drop does. */
    bool dropHover = false;

    // Stage mode (TubeStage.cpp): while it is up it has the whole screen, instead of the header, the page and the
    // transport. The app brings it up and takes it away (its rules: AppHooks, EditorContent::showStage) and says so
    // here; Stage mode's own keys come to it through keyPressed.
    bool stageMode() const { return stageOn; }
    void setStageMode (bool);
    /** Stage mode up or away, as F12 does it (it isn't left while the set plays). */
    std::function<void()> onStage;
    /** The header's Full / Back: the window over the whole screen, the page as it is (no Stage mode), and back. */
    std::function<void()> onFullScreen;
    std::function<bool()> isFullScreen;
    void toggleStage() { if (onStage) onStage(); }
    /** The lights' controls of the header, right to left from `right`: Blackout, their level as a bar to drag, the
        output's dot. inert: they don't take the pointer (Stage mode's lock). Returns where they begin. */
    int lightsControls (Ui&, int right, int y, bool narrow, bool inert);

private:
    void header (Ui&);
    void footer (Ui&, int ty, int fy);
    void logo (Ui&, int x, int y);
    void drawSheet (Ui&);

    std::unique_ptr<Page> pages[numTabs];
    std::unique_ptr<Page> stagePage;
    std::unique_ptr<Sheet> sheet, nextSheet;
    std::vector<std::unique_ptr<Sheet>> below;   // sheets waiting under the one that is up
    std::unique_ptr<SessionSheets> sessionSheets;   // the session's Setup, gig check and report open the tube's (TubeSheetsSetup.h)
    bool sheetClosing = false, stageOn = false;
    int W = 0, H = 0, shownTab = -1;
    // the header's Check gig: the count of problems, looked at once a second (the check reads the disk)
    int gigCount = 0, gigState = 0;   // gigState: 0 nothing to check, 1 all good, 2 something to look at, 3 problems
    double gigAt = 0.0;
    juce::SharedResourcePointer<Updater> updater;   // a new version is said in the header
    // the session's calls that open a song's sheets, REC's and Save as a REAPER project: the tube's while it is up,
    // the old interface's again when it goes (last: given back first)
    std::shared_ptr<void> songSheets;
    std::unique_ptr<StageWindow> stageWindow;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);   // (for what is called later, after it may be gone)
};

/** Makes the session's onShowSong, onShowRecord and onShowRppExport open the tube's sheets (TubeSheetsSong.cpp);
    the old ones are put back when what it returns goes. */
std::shared_ptr<void> takeOverSongSheets (Frontend&);

std::unique_ptr<Page> makeSetPage (Frontend&);
std::unique_ptr<Page> makeShowPage (Frontend&);
std::unique_ptr<Page> makeTimelinePage (Frontend&);
std::unique_ptr<Page> makeLightsPage (Frontend&);
std::unique_ptr<Page> makeMixerPage (Frontend&);
// the Lights page's sections
std::unique_ptr<Page> makePatchSection (Frontend&);
std::unique_ptr<Page> makeLookSection (Frontend&);
std::unique_ptr<Page> makeCalibrateSection (Frontend&);
std::unique_ptr<Page> makeMidiSection (Frontend&);
std::unique_ptr<Page> makeHelpPage (Frontend&);
/** The very first start: which theme? (TubeSettings.cpp) */
void openThemeQuestion (Frontend&, std::function<void()> then);
/** The Help page, at a section of the manual: its heading's id, as the HTML manual has it ("head-positions"). */
void showHelp (Frontend&, const juce::String& section);
std::unique_ptr<Page> makeSettingsPage (Frontend&);
/** Stage mode: the whole screen during the gig (TubeStage.cpp). */
std::unique_ptr<Page> makeStagePage (Frontend&);

// the Timeline page for the scripts (AppScript): what "expect tube timeline ..." asks, and where a place on a lane is
juce::String timelineScriptQuery (const juce::StringArray& words);
bool timelineScriptPoint (const juce::String& lane, double seconds, int bar, int beat, int& x, int& y);

// small things every page uses
inline std::string id (const char* base, int i) { return std::string (base) + std::to_string (i); }
inline juce::String two (int n) { return juce::String (n).paddedLeft ('0', 2); }
/** "03:07.4" */
inline juce::String clockText (double seconds)
{
    const int tenths = (int) std::floor (juce::jmax (0.0, seconds) * 10.0);
    return two (tenths / 600) + ":" + two ((tenths / 10) % 60) + "." + juce::String (tenths % 10);
}

}
