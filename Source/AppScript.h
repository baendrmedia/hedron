#pragma once

#include "AppSession.h"

namespace sl::tube { class TubeView; }

namespace sl::app
{

/** Developer aid: HEDRON_APP_SCRIPT=<file> clicks through the running app from a list of steps, one per line, and
    writes PASS or FAIL per step to a log (HEDRON_APP_SCRIPT_LOG, default <file>.log). The app then quits with exit
    code 0 if every step passed, 1 if not. No mouse or keyboard of the system is used: buttons are clicked
    (triggerClick), combo boxes selected, mouse events made up and handed to the component under the point, keys
    sent to the window the way the system sends them (to whatever has the keyboard focus).

    A control is found by what it says: its text, its title (what a screen reader reads), its name or its tooltip;
    the whole text first, then the start, then anywhere. "#2" after it takes the second one found. It has to be on
    screen, not under a sheet or behind a question, and (to click) not greyed out: as for someone with a mouse.

    Steps (# starts a comment; $TMP is HEDRON_APP_SCRIPT_TMP, the run's own folder, $SCRIPTS the script's; $CMD is
    how the app writes the Cmd key: "⌘" on the Mac, "Ctrl+" on Windows):
        demo                              the made-up five song set, saved in $TMP
        demo newcomer                     the demo a user opens with Try the demo (in $TMP/Hedron demo)
        import <project.RPP>              a REAPER project (a copy!)
        click "<control>"                 a button; anything else gets a mouse click in its middle
        select "<combo box>" = "<item>"
        type "<text box>" = "<text>"
        mouse click|rclick|dblclick|down|up|move "<control>" <x>,<y> [alt] [shift] [cmd]
        mouse drag "<control>" <x>,<y> to <x>,<y>          (x < 0: from the right edge, y < 0: from the bottom)
        mouse click "Timeline" lane "<lane>" <seconds> | bar <bar>[.<beat>]   a place on a Show lane (Show mode; an audio lane by its track):
                                          "Helix Jan", "Count-ins"; drag: ... to <seconds> | to bar <bar>[.<beat>]
        menu "<item>"                     picks from the popup menu that's open (a submenu's name opens it)
        appmenu File > Save as...         an item of the menu bar
        window <width>x<height>           the main window that big (inside its title bar)
        key "<key>"                       "spacebar", "page down", "alt + cursor up", "cmd + z", "b", "F12"...
        keydown "<key>" / keyup "<key>"   a key held (a hold pad)
        files <path> [; <path>...]        what the next file dialog answers (nothing: cancelled)
        copy pace <ms>                    Save as waits that long after each MB it copies (to stop it halfway)
        tone <file.wav> <seconds> [after <s>]   writes a quiet tone, to have a sound file (after: that much silence first)
        music <file.wav> <bpm> [drums <file.wav>]   a made-up song with sections (intro, verse, chorus, verse, chorus,
                                          outro, 8 bars each, 2 bars of silence around them), its drums alone too
        midi out "<name>"                 a made-up MIDI device the app can send to (expect received "<name>" ...;
                                          expect received "<name>" clock: how many MIDI clock ticks it got)
        midi in "<name>"                  a made-up MIDI controller;  midi play "<name>" note 60 [off | vel 90] | cc 1 127 | program 5
        midi unplug "<name>"
        interface plug|unplug "<name>" [n] a made-up audio interface with n outputs (2) shows up in the list; "opening"
                                          it only changes the name Hedron shows, the sound stays on the real one
        drop <file> [; <file>...] on "<control>" [<x>,<y>]     files dropped there
        inputs <n>                        the interface's inputs are n made-up ones (a tone each, the 2nd clips, the
                                          last of 3+ silent; as HEDRON_APP_FAKE_INPUTS): REC without a mixer
        mixer fake x32|xr18               a made-up desk on 127.0.0.1 that answers like the real one (Find mixers finds it,
                                          $DESK is its address "127.0.0.1:<port>"); a run never talks to anything else
        mixer fake off | back             it goes away (as if unplugged) / comes back on its port with what it held
        mixer desk <path> <value>         a move on the desk itself: "mixer desk /ch/08/mix/01/level 0.8" (0.8: a float,
                                          1: an int, else text: "mixer desk /ch/05/config/name "Overhead"")
        seek <seconds>                    the set to a place (as a click in the Timeline tab's ruler)
        rig demo                          the demo rig's lights in the show (the demo set has none): Par 1-4, Head L/R ...
        rig add "<type>" "<name>" <x>     a light of that type on the rig in use (next free address, x 0 left .. 1 right)
        light set "<light>" <channel> <value>   a channel of the look that's on, for one light ("light set "Par 1" Red 10"),
                                          as the Channels panel sets it
        flash lights <n> "<light>, ..."   flash pad n's lights, as "Use the selected lights" sets them (an empty pad gets
                                          the look that's on); "expect flash <n> lights = ..." asks them back
        slider "<slider>" = <value>       a slider (found by its title: "Front brightness") set, as a drag would
        wait <milliseconds>
        theme picker                      the very first start's question (which look?); a script starts without it
        places examples                   three places (Rehearsal X32, Concert, Laptop) instead of a new user's Home
      The tube (the new interface, Tube.h): its controls are found by their id (the name the code gives them:
      "play", "tab1", "song2") or by what is written on the screen.
        tube on                           (nothing: the tube is the app's interface; kept for the scripts that say it)
        tube tab <name>                   Set, Show, Timeline, Lights, Mixer, Help, Settings
        tube click|dblclick|rclick "<control>"
        tube press "<control>" / tube release       the button held (a flash pad)
        tube drag "<control>" to <x>[,<y>]          from its middle (or "from <x>") to a place 0..1 across (and down) it
        tube drag "<control>" by <dx>,<dy> [shift]  by so many tube pixels
        tube wheel "<control>" <notches> [shift] [ctrl] [alt]    up: positive
        tube type "<text>"                the keys of a text, to the field that is typed into
        tube key "<key>"                  a key straight to the tube ("return", "escape", "F2", "spacebar")
        tube shot <name>                  the tube's picture as <name>.png next to the log (twice its pixels; Plain: at
                                          two screen pixels a point; the visualizer in its place)
        tube drop <file> [; <file>...] on "<control>"   files dragged onto the window, let go on the control
      (also: metronome count-in | volume, cues names | count-in | volume, shelf: the shelf's songs)
        tube lane click|dblclick|rclick "<lane>" <place> [alt] [shift]    the Timeline page: a place on a lane ("Ruler",
        tube lane drag "<lane>" <place> to <place> [alt] [shift]          "Markers", "Parts", "Count-ins", "Say", a MIDI lane,
                                          an audio track, a pad's name); a place: seconds, or "bar <bar>[.<beat>]"
        tube lane hover "<lane>" <place>  the pointer there, no button;  a drag with "right" or "middle": that button
      expect tube timeline mode | tool | picked | follow | zoom | start | grid | pads | rows | note | selection |
      rowheight | scroll | stage (its width, "hidden") | recording | take (the hits recorded so far) |
      lane "<lane>" [times | bars] (what is on a lane, in time order: "Parts", "Markers", "Count-ins", "Say", ...)
      expect tube tab | tube text (the whole screen) | tube text "<control>" (what is written in it) |
      tube has "<control>" | tube on "<control>" | tube value "<control>" (a slider, 0 to 100) | tube tip "<control>" |
      tube sheet (the open sheet's title, "none") | tube menu (the open menu's items, "none") | tube typing (yes, no) |
      tube shown (yes: the tube is what the window shows now)
        expect <what> <is> <value>        is: = != contains lacks < > ~ (about, within 0.3). Tried for 2 s.
        snapshot <name>                   <name>.png next to the log (and one per other window that's up)
    What `expect` can ask is listed in AppScript.cpp (query: set file, copying, saved as, clip files, tab, tabs (by their F keys:
    "F1 SET, ..."), tab labels (as shown: "⌘1 SET" on the Mac), appmenu <menu> (its items with the keys shown: "Save (⌘S)"),
    window size, full screen, ui size, button "<text>" ..., song "<name>" parts | markers | flashes: its light show's parts,
    its part markers' words, its flash hits); the Timeline's Show lanes: lane "<lane>" (the marks' words),
    lane "<lane>" bars | times, picked, timeline mode; track "<name>" clip <n> position | length | offset; lights (their output: mode and device), light names (the show's lights),
    light "<name>" (its channels now: "255 120 50 0"), light "<name>" place (where it stands in 3D, in words), flash <n> setup (how a pad is set up), look (the look that's on),
    look "<A5>" name | fade | empty, look "<light>" <channel> (in the look that's on: value, effect, rate, high, phase),
    light "<name>" type | address | xy (its place on the 2D stage, "0.10 0.15") | aim | rotation | size | beam |
    role | faces | stand | house (its patch: "Dim RGB Par (4ch)", "2/9", "0.10 0.15", "45", ...), rehearsal lights, work light, brightness limit (percent), stand still
    (the lights between songs: show, between, dark), stand still shown (how far its fade has come, "1.00"), end of song <n>
    (between, hold, blackout), dark before the first song. The light rigs: rig (the one playing), rigs
    (the set's), place rig (what the place in use names, "none"); my look "<name>" (follows, kept as made, made for this
    rig: <reason>, made for <rig>), my looks ("3 of 4 follow"). Calibrate: value "<slider>" (its value), trims and place trims
    (the brightness trims the show plays with / the place keeps: "front 70, back 120", "none"), head positions (their
    names), aim "<light>" "<position>" ("116 165", "guess 116 165" when that head wasn't aimed there). The mixer: mixer (connected, looking, lost, none),
    mixer name, mixer place, mixer buses (the in-ear mixes), mixer sent (value changes sent so far), mixer channel <ch>,
    mixer fader <ch>, mixer mute <ch>, mixer send <ch> to <bus>, mixer send mute <ch> to <bus>, mixer bus <n>, mixer bus
    mute <n>, mixer main, mixer main mute (levels in dB with one decimal, "-inf"; <ch> is 8, aux1 or fx2); what the made-up
    desk holds: desk <path> (a float with two decimals), desk db <path> ("+2.0"); Stage mode's MIXES: stage mixes (the
    mix it shows, or "closed"), stage mix row ("Gtr Rene +3.0", "volume -4.0"). */
struct ScriptHost
{
    AppSession& session;
    juce::Component& shell;                               // the main window's content
    std::function<void (const juce::File& folder)> loadDemo;
    std::function<void (int failed)> done;
    std::function<sl::tube::TubeView*()> tube;              // the tube: the interface, the whole window
};

class AppScript
{
public:
    AppScript (ScriptHost, const juce::File& script);
    ~AppScript();

    /** The run doesn't take the real keyboard and mouse from whoever sits at the computer, so the app is never
        the one in front. On the Mac its windows would then never have the keyboard focus and its menus would close
        themselves: this makes the app keep its own idea of the focus and believe it is in front. Call it before
        the first window asks for the focus (the script itself calls it too). */
    static void ownKeyboard();

private:
    struct Run;
    std::unique_ptr<Run> run;
};

} // namespace sl::app
