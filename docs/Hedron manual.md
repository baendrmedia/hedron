# Hedron manual

Hedron plays a band's live set with a light show. It runs the songs' backing tracks, the click and the MIDI for your
gear, and it sends DMX to your lights, all from one clock. You build the show like a setlist: **songs** are made of
**parts** (Intro, Verse, Chorus...). Each part plays a **look** from the **library** (128 looks that come with Hedron,
and 128 of your own). **Flash pads** put short hits on top, like a flash on every kick or a strobe in the drop.

There are two ways to use Hedron:

- **The Hedron app** plays the whole set by itself. It's the place to start, and most of this manual is about it.
- **The Hedron plugin** runs on a track in REAPER, for bands whose set already lives in REAPER. See
  [Using Hedron inside REAPER](#10-using-hedron-inside-reaper).

The app and the plugin have the same interface: the pages along the bottom, a header along the top. The plugin inside
REAPER has no Set page and no Mixer page (the REAPER project is the set there). This manual describes the app and, where
the plugin differs, says so in a short **In the plugin (REAPER)** note. [The window](#2-the-window-app-and-plugin) lists
the differences.

New to stage lighting? Start with the [Quick start](#quick-start) and keep the [Glossary](#glossary) at hand.

---

## Quick start

From nothing to a song with a light show. You need the Hedron app, a USB-DMX interface (an Enttec **Open DMX** cable
or an Enttec **DMX USB Pro**, or a clone of either) and a few LED pars. No REAPER, no lighting desk.

**Just looking?** On the empty Set page, press **Try** (the demo). It opens a demo set with two songs and a light show,
so every page has something in it.

**Your lights**

1. Connect them in a chain: the DMX interface into the first light's *DMX IN*, that light's *DMX OUT* into the next
   light's *DMX IN*, and so on.
2. On each light's own display (or its little switches), set it to DMX mode, pick a **channel mode** (for example
   *7CH*) and give it an **address**. Write both down. Two lights must not overlap: a 7-channel light at address 1
   uses 1 to 7, so the next one starts at 8. Easiest: number them one after the other (1, 8, 15, 22 for four
   7-channel lights).
3. Plug the DMX interface into the computer. On Windows Hedron needs the FTDI driver (from ftdichip.com); it tells you
   if it's missing. On a Mac nothing needs installing.

**In Hedron**

4. Open the app. **Setup** opens by itself the first time.
    - Step 1: pick your audio interface, or the computer's own output.
    - Step 2: leave it on **Home** (everything plays on outputs 1/2).
    - Step 3: **Add** a song from its audio files and pick the song's audio. One stereo file is fine (a drum stem as a
      second file gives it flashes too). Check the name and the tempo (type it, or **Tap** along), then **Add**. With
      **Starter light show** ticked (it is, to start with), Hedron listens to the song and gives it its parts and looks
      by itself.
    - Step 4: under **Lights**, pick *Open DMX cable* or *Enttec DMX USB Pro*. Then **Next** and, on the last step,
      **Done**.
5. **F4 Lights > Patch**: tell Hedron which lights you have. Press **Add**, above the list of lights.
    - Under **Types**, pick your light's type if it is there. A cheap LED par? Press the number of its channels
      (3, 4, 5...) and Hedron picks a plain par type with that many.
    - Not in the list? **Library** searches a free collection of lights: search for the maker and model, pick the mode
      that matches the light's channel mode, press **Use**. Or look up the light's DMX chart in its manual: **Photo**
      reads it from a photo, or **New** makes a type by hand, one row per channel in the chart's order.
    - Then say **How many**, the **Address** (the address on the first light's display) and a **Name**, and press
      **Add**. Several lights get addresses one after the other, as in step 2. A light on another address: pick it in
      the list and change its address.
6. On the Lights page's strip, set **Lights out** to your interface (and pick its device). The small square next to
   the **Lights** bar in the header turns green when the lights get data.
7. **Test each** (Patch, under the list). One light after the other goes white, and the list picks it and shows its
   name and address. Walk over and check that the right light comes on. Wrong light, or none? The address on the
   light and in the list differ. Odd colours or flicker? The light's channel mode doesn't match its type.
8. Optional: on **Look**, turn on **Move** and drag each light to where it really stands (left, right, front,
   back). The looks use this to know left from right.

**The show**

9. **F3 Timeline**: the song has a starter light show already: its parts (*Intro*, *Verse*, *Chorus*...) start where
   Hedron heard the music change, each with a look. Change what you like: double-click a part for another look, or
   rename its markers (*Chorus 4 blue*) and press **Song > Parts from markers**. Rather give the parts yourself? Press
   **Mark**, play the song, and press **1** (calm) to **5** (loudest) where each new part starts, then **Song > Parts
   from markers**. (Or double-click the empty parts lane, **Add a part here**, and type words like *Verse 2 red*.)
10. With a drum stem, the starter show flashes on the snares and the big hits already. For more (every kick, or a song
    without a stem): **Song > Flashes from the drums...**, pick the track with the drums (the whole song works roughly,
    a drum stem works better) and press **Find the hits**.
11. Press **PLAY** (or Space). The visualizer and your lights play the show. To change a part's look, double-click the
    part and pick another under **Look**, or open the **Show** page's **Library** tab: its **Starter** button shows 16 looks
    for a whole show, each drawn on your own lights. Right-click one > **Add as a part**.
12. **Save** (Cmd/Ctrl+S). For the gig, press **Stage mode** in the header (or F12, or Cmd+Return / Ctrl+Enter): big buttons you can read from a step away.

Next: [The Hedron app](#1-the-hedron-app) has everything about sets, songs and playing; the Lights page chapters
([Patch](#5-lights-tab-patch-your-lights-and-their-types), [Calibrate](#7-lights-tab-calibrate-making-the-real-lights-match))
help when a light doesn't do what you expect.

---

## Glossary

Hedron uses plain words. Where lighting people say something else, the last column has their word.

| Hedron says | What it is | Lighting people say |
|---|---|---|
| **light** | One lamp you can control: a par, a bar, a moving head. It has its own address. | fixture |
| **DMX** | The signal that tells the lights what to do. One cable runs from the DMX interface through every light, in a chain. It carries 512 numbers from 0 to 255, many times a second. | DMX512 |
| **DMX interface** | What sits between the computer and the first light: an Enttec Open DMX cable, a DMX USB Pro, a MIDI-to-DMX box (for example a DoReMiDi box), or an Art-Net or sACN node on a network. Hedron calls this choice **Out**. | interface, dongle, node |
| **address** | The first DMX number a light listens to. You set it on the light's display, and the same number in Hedron's patch. | start address, DMX address |
| **channel** | One of the DMX numbers, with one job: red, green, blue, dimmer, strobe, pan... A 7-channel light at address 9 uses channels 9 to 15. | channel, attribute |
| **channel mode** | How many channels a light uses, picked in its own menu (*3CH*, *7CH*, *14CH*). The light's type in Hedron must be for the same mode. | DMX mode, personality |
| **fixture type** | Hedron's description of one light model in one channel mode: what each channel does, in order. | fixture profile, personality |
| **universe** | One DMX line of 512 channels. A small rig needs one. In Hedron `2/9` means universe 2, address 9. | universe |
| **patch** | The list of your lights with their types, addresses and universes (Lights page, Patch). To patch a light is to tell Hedron where it is. | patch |
| **rig** | All the lights of one room or stage: the patch, where each light stands, and the calibration. A set can hold several rigs, one per place. | rig |
| **role** (a light) | What the looks use a light as: *Front*, *Back*, *Bar*, *Moving head* or *Centre*. *Auto* picks it for you. | group (roughly) |
| **role** (an audio track) | What a track is: *Backing track*, *Original song*, *Samples*, *Click*, *Cues* or *Other*. It decides which output the track plays on. | (not a lighting word) |
| **look** | One state of all the lights: which are on, their colours, how bright, and how they move. The **library** has 128 factory looks and 128 slots for your own (**My looks**). | cue, scene, preset |
| **song colours** | A song's palette: a main colour, an accent for the loud parts and the hits, and a neutral white. The song's looks keep to them. | colour palette |
| **part** | A section of a song (Intro, Verse, Chorus) and the look that plays during it. When the song reaches a part, its look comes on. | a cue in a cue list |
| **fade in** (a part) | How the part's look comes on: a cut, or a fade over beats and bars (or milliseconds). A part can have its own or use its look's. | cue timing, fade time |
| **dimmer curve** | How a light's brightness goes out to it. *LED* makes an LED fade smoothly to the eye, the way a lamp does. | dimmer curve, dimmer law |
| **flash pad** | A button that puts a short hit on top of the look: a white flash, a strobe, a colour hit. There are 48. A flash in a song is a hit on the Timeline. | flash button, bump button |
| **set** | Everything you play: the songs in order, with their tracks, MIDI changes and light show. One `.hedronset` file. | show file |
| **light show** | The looks, flash pads, parts and rig without the audio: a `.hedron` file. The plugin in REAPER keeps one of these. | show file |
| **song** | One song of the set, with its tempo, its parts and its count-in. | (in REAPER: a region) |
| **track** | One row of the set: an audio track (its sound in every song), a track for a device (MIDI), or the lights' own track. In REAPER, the Hedron track is the one with the plugin on it. | (not a lighting word) |
| **place** | Where you play: which output each role goes to there, and the audio interface, the rig and the mixer you use there. *Home* to start with; add your rehearsal room, your gigs. | venue (roughly) |
| **output** | One of the audio interface's outputs. | (not a lighting word) |
| **device** | A MIDI thing: a guitar modeller like a Helix, the lights' MIDI box, a foot switch, a pad controller. | (not a lighting word) |
| **changes** | What a track for a device sends in a song: program changes, control changes, notes. | (not a lighting word) |
| **sample pads** | Eight sounds you fire by hand. (The lights' pads are the *flash pads*.) | (not a lighting word) |
| **spoken cues** | Hedron's voice in the in-ears: the song's name and the count-in. | (not a lighting word) |
| **metronome** | Hedron's own click. | (not a lighting word) |
| **take** | One recording (REC): a folder with a file per input. | (not a lighting word) |
| **calibrate** | Making the real lights match the visualizer: where the moving heads point, colour balance, timing. | focus, calibration |
| **visualizer** | The picture of your rig in the app, in 2D or 3D: every light where it stands, lit as the show lights it. The plugin has it too. | (not a lighting word) |
| **Stage mode** | The screen for the gig: a few big buttons, nothing to edit by accident. | (not a lighting word) |

---

## 1. The Hedron app

The Hedron app plays the whole set by itself: open the set, press **PLAY**, and the backing tracks, samples, click,
spoken cues, the MIDI for your devices (a Helix, an amp, an effect board) and the lights all run from one clock. You
don't need REAPER. If your set lives in REAPER now, the app can open the REAPER project (it doesn't change it): see
[Setup](#setup-five-steps-once-per-computer), step 3. The words used here are explained in the [Glossary](#glossary).

The examples in this chapter come from the band Hedron was first built for: a Behringer X32 in the rehearsal room,
two Line 6 Helix units, songs called *Blutmond* or *Nachtfalter*. Your gear will differ; Hedron doesn't need any of it.

### What you see

The app has seven pages: **Set** (F1), **Show** (F2), **Timeline** (F3), **Lights** (F4), **Mixer** (F5, the in-ear
mixes and the main mix on the desk, see [Mixer](#mixer-in-ear-and-main-mixes)), **Help** (F6) and **Settings** (F7). Click a
page's name along the bottom, or press its key. On a Mac a laptop's F keys are its brightness and volume unless you
hold fn, so **Cmd+1** to **Cmd+7** switch pages too (on Windows **Ctrl+1** to **Ctrl+7**). The **View** menu lists
the pages as well.

Three strips are on every page:

- **The header, along the top.** On the left the logo, **HEDRON** and the set's name (a star after it means changes
  that aren't saved yet). On the right, from left to right (in a small window the words get shorter, *Stage* and *Check*, and last
  only their signs are left):
    - **Check gig** (see [Gig check](#gig-check)). Green when everything is ready, orange when there is something worth
      knowing, red with a warning sign and the number of things that won't work (*Check gig: 2*). Click it to read the
      list, over whatever page you're on.
    - **Stage mode**, the screen for the gig (F12, see [Stage mode in the app](#stage-mode-in-the-app)).
    - The **half-filled circle** switches between the two themes, Terminal and Plain (more on the Settings page, F7).
    - **Lights**, a bar: how bright the lights are, all together (not the sound). Drag it, scroll over it, or
      double-click it for 100 %. Next to it a small square: green when the lights' output is there, red when it isn't
      or while the blackout is on. Click it for the Lights page, where the lights' output is picked (**Lights out**, below).
    - **Blackout**, on its own at the right end so nothing else gets hit by mistake: every light dark, right now.
      While it's on the button is red, the **Lights** bar says *dark* and the line under the header turns red.
    - Left of these, only when there's something to say: a red **No sound** (or **Other output**, **Place**) when the sound
      can't come out where it should, **REC** while a take records or is ready to, and **Update** when there's a new
      version.
- **The transport, along the bottom.** The big square key is **play**: green when it will play, red when it will
  stop (it shows a stop sign while the set plays). After it come the song before and the next song, the part before and
  the next part, the clock, the bar (with four small boxes that light up beat by beat while it plays) and **BPM**. Then
  the song the set is in, *now* and its part, *then* the next song and *in 4:00*, and under them the song as a strip
  of its parts with a marker moving along. The keys are in the table below.
- **The page names and the hint line, along the very bottom.** The seven pages with their F keys on the left. On
  the right, one line says what is under the mouse: point at anything and it tells you what it is and what a click
  does. With the mouse on nothing it shows the keys for play and the song steps.

Full screen is the button with four corners at the right end of the tabs, **F11** (on a Mac **Ctrl+Cmd+F**) or *View > Enter Full Screen*.
In the plugin the same button (or **F11**) puts Hedron over the screen it is on, with the page as it was; **Esc** or the
button again brings it back into REAPER's window. While it is full screen, **Space**, **Cmd/Ctrl+S** and **Cmd/Ctrl+Z**
still go to REAPER.

**The visualizer** is the picture of your rig: every light where it stands, with its beam, lit the way the show lights
it, in **2D** or **3D** (the two buttons in its corner, see [The stage in 3D](#the-stage-in-3d)). It's on the Show
page, on the Timeline (switched on and off with the eye sign at the top right), and on the Lights page's Patch, Look
and Calibrate sections, where you pick and move lights in it. The plugin has it too.

**The Lights page** is the light show's setup, for whoever builds it. One row runs along its top:

- On the left, its four sections: **Patch** (your lights: which ones, their types and DMX addresses), **Look** (where
  each light sits in the visualizer and how it's drawn: beams, haze, the drum kit; the old *Layout*), **Calibrate**
  (lining the real lights up: the moving heads' aim, timing, colours, brightness) and **MIDI** (MIDI in that plays the
  lights, MIDI out to a MIDI-to-DMX box, the mapping sheet). Each has its own chapter:
  [Patch](#5-lights-tab-patch-your-lights-and-their-types), [Look](#6-lights-tab-layout-the-visualizer),
  [Calibrate](#7-lights-tab-calibrate-making-the-real-lights-match) and [MIDI](#8-lights-tab-midi). Point at a
  section's button and it says what it's for. The Lights page opens on the section you left it on, also the next time
  Hedron starts.
- Next to them, a strip that's there on every section: **Lights out** (how Hedron reaches the lights: *Lights off*,
  *DoReMiDi (MIDI)*, *Open DMX (USB)*, *Art-Net*, *sACN* or *DMX USB Pro*), the box after it (the device or, for the
  network, where to send it; empty means every node) with **Scan** to look for devices again, the lights' tempo (*set*:
  they follow the set's tempo; *tap*: your own, back to the set's in the MIDI section) with **Tap**, and **Save** /
  **Load**, the light show alone as a `.hedron` file. In a narrow window the strip gets a row of its own, or shows
  signs instead of words.

A step in Getting started (Show page) that leads to the Lights page (*Your lights*, *Real lights*) opens it on the section it was last on.

**File > Light show alone (.hedron)** in the menu bar has the same as Save and Load, as **Export...** and
**Import...**, from any page: the looks, pads, parts and rig as one file, to take into another set or into the plugin
in REAPER. The songs' sound isn't in it. A set with several rigs exports **the rig that plays right now** (the place's),
so pick the place first; the plugin in REAPER plays one rig.

How Hedron looks (the theme, the size, the colours) is on the Settings page: see [The window](#2-the-window-app-and-plugin).

**In the plugin (REAPER)** the window is the same, without the Set page and the Mixer page (see
[The window](#2-the-window-app-and-plugin)).

### Setup: five steps, once per computer

The first time, Hedron opens **Setup** by itself. Along the top of it the five steps are listed (*1 Interface*,
*2 Place*, *3 Set*, *4 Devices*, *5 Try it*; green when nothing is open there any more): click one to jump to it. On
every step **Next** goes on and keeps what you picked; nothing is lost by going on, and a step you leave as it is can be
done any time later. **Back** goes back, and **Done** on the last step closes Setup and shows the Gig check. **Set up** on
the Set page opens it again, on the first step that still has something open (also *Set > Setup...* in the menu bar,
or Cmd/Ctrl+,).

1. **Your audio interface.** Pick the box the sound comes out of. On Windows pick the driver **ASIO®** when your
   interface has one (X32, X18/XR18: install Behringer's USB driver first); on a Mac there is no driver to pick.
   Under **Test an output**, the buttons play a short quiet tone on one output, so you hear which output is which (the first
   eight; **All outputs** tests every output). An interface Hedron opens for the first time starts with a buffer
   of 512 samples when it has that size (safe for a show); after that **every interface keeps its own buffer and
   sample rate**: the X32 comes back with what you set for the X32, also after an evening on the laptop's own
   output. The sample rate and the buffer are behind **More
   settings**: they are right as they are for most interfaces, and the Gig check says when they aren't. On Linux with
   **JACK** (Fedora's and Ubuntu's PipeWire offers it) the buffer is the sound server's: Hedron asks it for the size you
   pick and opens the interface again. Under PipeWire that holds while Hedron is open and changes nothing for the other
   programs; if another program wants a smaller one, PipeWire may run at that, and the line under the menu says so.
2. **Where are we playing?** Every sound has a **role**: *Backing track*, *Original song* (the song as recorded, to
   program the lights to: it plays at home, never at rehearsals and gigs), *Samples* (speeches, bells, effects, the
   sample pads), *Click*, *Cues* (spoken cues, the guide track) and *Other*. A **place** says which output each role
   goes to there. Hedron starts with one, *Home*: everything on outputs 1/2. Make more under **Edit** (**New place**): a rehearsal room with the click on 3, the cues on 4 and the backing track on 5/6, say, or a
   concert with click and cues on 1 and the backing track on 2. From a REAPER set, the track nobody named ("Track") comes over as the original song. If it
   sits a little off the click, **File > Line up with click** (or right-click a song) listens
   to its drums and moves the audio by the few milliseconds it's off. Drum recordings (a track or file with "drum" in
   its name, such as "end-of-dawn-drums.wav") are measured and moved the same way, each on its own; the drum stems you
   recorded at rehearsal stay where they were played. The lights stay put, and Undo takes it back. Click
   the place you're in; each one says what goes where. Until you pick one, everything plays on outputs 1/2: right for
   headphones or the computer's speakers, and the Gig check reminds you. With an X32 or X18 / XR18 plugged in, Hedron
   suggests the rehearsal room's place. **Edit** opens the place editor (below).
3. **Your set.** **Try** (the demo) opens the demo set (see [The Set page](#the-set-tab)). **Open** a REAPER project reads your set from REAPER: the songs (the regions), the tracks and their
   audio files, the tempo, the MIDI tracks and the light show on the Hedron track. Then look at **What is each
   track?**: Hedron took each track's role from its name, and says so where it wasn't sure. Under it Hedron lists what
   came over and what it left out (plugins on tracks aren't carried over: the files play as they are). Under the
   list, **Save as "<name>.hedronset" next to the REAPER project** keeps the set right away, in the project's folder
   (**Save somewhere else...** is Save as: a folder with the set and a copy of its audio files, see *Save as* below). Or
   **Add** a song from its audio files (see *A new song* below), **Open** a Hedron set, or start a **New** empty set.
4. **Your devices.** One row per track for a device: pick the Helix (or amp, or effect board) it sends to, and press
   **Test**: the track's first change goes out, and you see the device switch. **Add** makes
   such a track if the set has none. **Lights**: *DoReMiDi box (a MIDI device)*, *Open DMX cable*, *Art-Net* or *sACN*
   (the venue's network), *Enttec DMX USB Pro*, and which one;
   green means the lights are getting data. **Foot switch or controller**: pick the MIDI input it's on and press a
   pedal: the line beside it says whether anything arrives (what each pedal does: **Set > Foot switch...**, below;
   **Monitor** shows every MIDI message that comes in, see *The MIDI monitor* below). **Sample
   pads**: the pad controller or keyboard that fires them. Every row can stay empty.
5. **Try it.** **Play** plays the first 10 seconds of the first song; the list under it says what you
   should hear on which output in the place you picked. **Done** shows the Gig check: everything a show needs in one list.

Then save the set: **Save** (Cmd/Ctrl+S). The first time it asks for the set's name and where, and makes a set
folder with the set and a copy of every audio file it plays (as **Save as**, below). After that **Save** writes
the set file where it is and copies nothing.

### The Set tab

With no songs yet the Set page shows the ways to start: **Try** the demo, **Add** a song, **Open** a Hedron set,
**Import** a REAPER project, copy another set's songs or import a song file (or drop a `.RPP`, a `.hedronset`, a set's folder or audio files on the window). The rest
appears with the first song.

**Try the demo** opens a set with two songs of the bands Hedron was made for, *Whispers in the Void* (Post Void) and
*MAGA Quark* (Banshee), with their real light shows on their rig. Press **PLAY** and watch the **Show** page: no lights,
no files of your own needed. It lives in *Documents/Hedron demo*; change it, save it, and Try the demo opens it as you
left it (delete the folder to start the demo over). The songs are the bands' own (all rights reserved), there only as
Hedron's demo.

Along the top of the page: **File**, **Save**, **Undo**, **Redo**, then at the right **Playing at** and **Set up**.
The rest is in panes:

| Part | What it does |
|---|---|
| **File** | New set, Open..., the five sets you had open last (*Open again*), Save as... (a folder with the set and its files), Save set file only..., Save as zip..., Stop saving (while a copy runs), Open REAPER project..., REAPER report, Save as REAPER project..., Line up with click (the original songs and drums), Record..., Recordings... A star after the set's name in the header means there are changes that aren't saved. |
| **Save**, **Undo**, **Redo** | Saves the set. Takes back the last change (its tooltip says which), or puts it back. |
| **Playing at** | Where are we playing? Pick the place when you set up: at home *Home*, at a gig the place you made for it. Its tooltip says what goes where there. **New place** makes a copy of the one in use, and **Edit...**, the box's last entry, opens the place editor. A note appears under it when the place's interface is away or another place waits for the song to end. |
| **Set up** | The five steps again. |
| **Check gig** | In the header, on every page. Green when everything is ready; red with the number of things that won't work. Click it to read them, over whatever page you're on. |
| **Songs** | The songs in order, and under them how many and how long together. **Add** makes a new song: *From audio files...*, *From a song file...* or *From another set...*. The button in front of a song plays it from its start (the playing song shows a square: stop). Click a song to see its tracks; double-click to play it; drag it to move it. Right-click for **Play**, **Settings...**, **Levels...** (see *A song's own levels*), **Add files...**, **Rename**, **Not tonight** (it then says **Play tonight**) and **Shelve** (see below), **Export...**, **Line up with click**, **Move up**, **Move down**, **Move to start**, **Move to end**, **Take out**, and what happens after it (**Wait for PLAY** or **Go on into next**, see below). **Shelf** (top of the pane) lists the songs on the shelf. A long name is shown smaller; the tooltip has it in full. |
| **Tracks** | The tracks of the selected song, and every track for a device. **All** shows every track of the set, not only the selected song's. **Add** makes a track: *Audio files...* for the selected song, or *Device track...* for a Helix, an amp or an effect board. *What is it?* is the track's role, which decides where it goes; *Goes* shows the output. While no place is picked yet, one line over the table says that every track plays on 1/2 for now. A muted track's name goes dim and its **Mute** lights red. Volume and **Mute** per track. Double-click a name to rename it. Right-click a track for **Rename**, **What is it...**, **Device...** and **Changes...** (a device's track), **Delete...**. A track is the same in every song. A device track with no device yet, or one that isn't connected, is red: one click picks the device. A line over the table says when files are missing, with **Find** to look for them. |
| **Sample pads** | Eight pads for sounds you fire by hand. Click an empty pad (or drop an audio file on it) to give it a sound. A new pad gets the key with its number (1 to 8). Right-click a pad: its sound (**Choose**, **Listen**), name, **Volume**, **Hold to play**, a **Key** on the computer's keyboard and a **MIDI note** (press **Learn**, then play it), **Notes from**, **Clear**. They sound where the samples go. A **Hold to play** pad sounds while you hold the pad, its key or its note, and stops when you let go. **Hide** folds the pads away (the title says how many have a sound); **Show** brings them back. |
| **Drum triggers** | The **Drums** pane, between the spoken cues and the outputs: the drummer's trigger module (a MIDI input) plays sounds through Hedron, at any time. STOP, BLACKOUT and the set's volume don't touch them; the pane's speaker button (mute) does. **Set up drum triggers...** starts with a kick on MIDI note 36 and a snare on 38; after that the pane shows a lamp per drum that lights up with every hit. **Edit** opens the sheet. Per drum: its name, its **Note** (type it, or press **Learn** and hit the drum), its **Sound** (one of Hedron's, your own file or the drum plugin), **Test**, **Mute**, **Remove**; on the second line where it **Goes**, a MIDI channel, its volume (**Vol**), **Dyn** (all the way right it plays as hard as it's hit, all the way left every hit is the same), **Softest** (hits below this velocity don't play) and **Double ms** (two hits closer together than this are one). The lamp in front of a drum lights up when it's hit, with how hard under it. **Add drum** adds one: press it and hit the drum. **Module** is the MIDI input the drums listen to; the line at the bottom says what came in last. A drum's note does nothing else: it fires no pad and no light. The output and the module are kept with the place, the rest with the set. The **Delay** is shown next to the module: live drums want it at 10 ms or less, so set the interface's buffer to 128 samples (**Use 128 samples**, while the set is stopped). **Plugin** lets a VST3 drum plugin or sampler (Kontakt, Superior Drummer and the like) play them instead, with its own sample packs: **Open the plugin** shows its window, where you pick the kit; what you set there is kept with the set. Each drum then has **Plugin's note** instead of where it goes: the note the plugin gets (most have the kick on 36 and the snare on 38). Under **Sound** one drum can have a sound of Hedron's or a file again. **Goes** and **Out 3/4** and up say where the plugin's outputs go, **Vol** is its volume. The plugin runs apart from Hedron: while it loads, or if it crashes, the set plays on and Hedron's own sounds take over until it's back (the pane's title says *Plugin loads* or *Plugin fails* meanwhile; **Try again** starts it again). It has to be installed on the computer you play with. |
| **Metronome** | Hedron's own click, from each song's tempo. The pane shows **On**, the volume and one line that says what's set (*Click, every beat*). **Edit** opens the rest: the sound (*Click*, *Beep*, *Woodblock*, *Cowbell*), every beat, 8ths, triplets or 16ths, **Count-in only**, **Accent** (the first beat of each bar higher). A warning (*A click track plays too: both sound.*) shows in the pane. **Accent** is off unless you turn it on: the same click on every beat can't land wrong when a song changes time signature. |
| **Spoken cues** | A voice in the in-ears: the song's name, then "one, two, three, four" over the last bar before the song starts. The pane shows **On**, the volume and one line that says what is said (*Song names, count-in*). **Edit** opens the rest: **Say** (**Song names**, **Count-in**, **Part names**, which says a part's name a little before it), **Count-in** (**1 2 3 4** counts with the voice, **Beeps** with beeps on the beats), **Volume**, **Voice** (which of the computer's voices, *Best voice* to start with) with **Hear it**, **Files** (*Hedron's files*, or *Your recordings...*) and **Record the voice...**. A note about the voice files (being made, missing, a problem) shows in the pane. See [Spoken cues: the voice](#spoken-cues-the-voice) below. A set from REAPER with a *Guide* track already has its cues recorded: there the spoken cues start switched off. |
| **Outputs** | The right-hand column, on its own. A level meter per output, under the names you gave them; the pane is as tall as the window allows, so a mixer's many outputs fit (*+ 3 more* when even those don't fit: make the window taller). With no audio interface open it says so and **Set up** takes you to step 1. **Limiter** (on unless you switch it off) keeps every output under -1 dB, however much is summed onto it; a meter shows **LIM** while it has to work: that output is too loud, turn its tracks down. Switching it off while the set plays asks first. **All** (the set's volume) turns the set's whole sound up or down on every output at once (tracks, metronome, spoken cues, sample pads), before the limiter: from -inf (silent) to +6 dB, 0 dB as the set is (double-click: 0 dB). It is saved with the set and is one step for Undo. It isn't the **Lights** bar in the header: that dims the lights. |

### Spoken cues: the voice

The words are sound files, made before the show: nothing is worked out while you play, and nothing needs the
internet. Hedron makes a file for each word the moment a song gets its name (or a new name), in the background (the
pane says *Making the voice files...*, and you can go on working).

- **Where they are.** Once the set is saved, next to it: `Media/Voice` in the set's folder, so they go along with
  the set to another computer (Save as copies them too). A set that isn't saved yet keeps them in Hedron's own
  folder until it is. **Files** > **Show the folder** opens it.
- **Voice.** *Best voice* is the most natural English voice the computer has (a better one you add later is used
  by itself), or pick one from the list: the English voices come first, the best at the top. Picking another voice
  makes the set's voice files again with it (your recordings stay). **Hear it** plays the selected song's name as the
  band will hear it. Another computer adds what's missing in the same voice when it has it.
- **A better voice, free.** The voices a Mac starts with sound robotic. In *System Settings > Accessibility >
  Read & Speak*, click the *i* button next to *System voice*, then *Voice*: type *Premium* in its search box and
  download an English voice with the cloud button (Ava, Zoe..., about 100 to 400 MB each, once); *(Enhanced)* voices
  are good too. On older macOS it's *Spoken Content > System voice > Manage Voices...*. Start Hedron again
  afterwards: it picks the new voice up as *Best voice* by itself, and
  the Cues settings say so while the Mac has none. On Windows more voices come from *Settings > Time & language >
  Speech > Add voices*; Windows' newest "natural" Narrator voices can't be used by other programs. On Linux the voice
  is espeak-ng.
- **Your own voice.** **Record the voice...** opens a list of every word the cues say, in the order of the set: the
  song names, then the count's numbers, then part names and the Say lane's words. Pick the **Mic** (the audio
  interface's input it is on: the meter shows it), press **Record all** and say the words one after the other, each
  when it lights up, with a short pause (about a second) between them. Hedron cuts the take at the pauses (a click or
  a breath doesn't count as a word), trims each piece, makes it as loud as the others, and gives it to its word.
  The take stops by itself after the last word (or press **Stop**; **Cancel** keeps nothing). Then each word has
  **Hear** (the play sign), **Again** (records that one word on its own and stops by itself after it) and the bin
  (takes the recording away: the computer's voice says it again). If Hedron heard more or fewer pieces than words, it
  says so: a cough counts as a word, so listen through and record the wrong ones again. The set must be saved first.
  The recordings are in `Media/Voice/Recorded` and always win over the computer's voice; picking another voice
  never touches them.
- **When a name is long.** The name starts where the song's count-in starts (its region), and the count is said on
  the beats of the last bar before the song. A name that is still going when the count should start (a long
  recording, a fast song, a one-bar count-in) is said whole, and the count starts after it: "Blutmond... three,
  four". The last two beats are always counted.
- **Your own folder.** **Files** > *Your recordings...* takes a folder of files you made elsewhere instead:
  `blutmond.wav` (the song's name in small letters), `one.wav`, `two.wav`... wav, aiff, mp3 or flac.

### A new song

**Add** > *From audio files...* (or audio files dropped on the window) asks for the song's files: the
backing track, a click, a guide, samples. Then one sheet asks everything Hedron can't know:

- **What is it?** per file. Hedron proposes a role from the file's name (*click*, *guide*, *samples*...) and says
  *A guess: is it right?* where the name told it little. Nothing is guessed silently: what the boxes
  say when you press **Add** is what you get.
- **Name.** The spoken cue says it.
- **Tempo.** If one of the files is a click track, Hedron measures it and says so: *142 BPM (from "Nachtfalter
  click.wav")*. Otherwise the box starts with the last song's tempo: type the right one, press **Tap** along with
  the song (four times or more), **Copy** (the last song's tempo), or **Measure** (from the click track) after you called a file
  *Click*. The metronome, the spoken count-in and the bars (for the MIDI changes and the Timeline's grid) follow
  the tempo.
- **Signature** and **Count-in**: how many bars of click before the song's sound starts (none, 1, 2, 3, 4 or 8).
- **Starter light show** (ticked to start with): once the song is added, Hedron listens to it, makes its first
  light show (parts with looks, and flashes when one of the files is the drums) and shows it on the Timeline page. See
  *A starter light show* in [Timeline page](#4-timeline-tab-the-song-as-lights). Untick it to give the parts yourself.
- **Silence at the start.** When the files start with silence (more than a quarter of a second), the sheet says so:
  *Blutmond.wav starts with 4.8 s of silence: the song starts at its first sound.* That silence is left out (the
  same amount from every file, so they stay together), and the count-in leads straight into the music. Tick **Keep the silence** to keep the files as they are.

The song goes to the end of the set and waits there for PLAY.

**More files for a song:** **Add** (above the tracks) > **Audio files...**, or right-click the song >
**Add files...**, or drop them on the song in the list: the same question, *What is it?*, then **Add**. Or drop one file on a track's row to put it on that track. They start where the song's sound starts.

### Song settings

Right-click a song, **Settings...**:

- **Name**, **Tempo** (with **Tap**, and **Measure** if the song has a click track), **Signature**, **Count-in**. **Apply** sets them, as one step for Undo.
- **Tempo changes inside the song:** the list shows them (*Bar 17: 150 BPM, 3 / 4*). To add one, fill in **From
  bar** and **Tempo** (and a time signature if it changes too) and press **Add**; select a line and press
  **Delete** to take one out. Bars are counted in the song, the count-in included, as everywhere in the
  app.
- **Colours:** the song's colour palette (see *Song colours* in section 3). Picking one is a step of its own for
  Undo, and can be done while the set plays.
- **Tracks:** which tracks have something in this song, and how long it is. **Mix** beside them opens the
  song's levels (below).
- **At the end:** what the lights do when the song is over and the set waits for PLAY: fade to the between-songs
  look, hold the last look, or blackout. It's set at once (one step for Undo). See *The lights between songs* below.

What moves and what doesn't: the song's sounds, its MIDI changes, markers and lights keep their places against each
other; the bar lines and the metronome move under them. The count-in keeps its number of bars, so with a new tempo
(or another count-in) the song's sound starts a little earlier or later, and the songs after it move along by the
same amount. Every other song keeps its own tempo and bars. A recorded click or count that lies in the count-in, and
a spoken cue that opens the song from just before it, lead up to the song's first beat: they move with its sound.
The settings can't be changed while the set plays.

### A song's own levels

Right-click a song, **Levels...** (or **Levels...** in Song settings). One fader per track the song has sound on, for
**this song only**: a demo next to a mastered song, a backing track that's too hot. The track's own volume on the Set page stays the same for every song; this is on top of it. The faders go from silent to +12 dB, with 0 dB (the files as
they are) marked; double-click a fader for 0 dB. A drag is one step for Undo (with a sheet open: Edit > Undo).

**Match** (match loudness) measures how loud this song is and how loud the set's other songs are (in LUFS, the way streaming
services measure it), then brings this song to the others' level: its backing track, samples, other sounds and
original song together, as far as +12 dB. The click and the cues keep their level: they're for your ears, not the
audience's. It says what it measured and what it changed (*This song: -26.9 LUFS, the set's songs: -23.9 LUFS. Up
3.0 dB.*), and Undo takes it back. Measuring reads the songs' files, so a long set takes a few seconds.

**Changing the order of the songs.** Drag a song up or down in the list, press
**Alt + Up / Down**, or right-click it (*Move up*, *Move down*, *Move to the start / the end of the set*). The song
moves with everything in it: its audio on every track, the MIDI for your devices, its parts and flashes on the
Timeline, its markers, and the pause after it. Every song keeps its own tempo, time signatures and bar lines,
wherever it lands, and the songs on the Show page and in Stage mode follow. It is one step for **Undo**. Songs
can't be moved while the set plays.

**Not tonight: leaving a song out without taking it out.** Right-click the song, **Not tonight**. It stays in the
set where it is, dim, with *out* where its length was, and the line under the list counts without it
(*5 songs tonight, 21:38 (1 left out)*). Tonight Hedron passes over it:

- **PLAY** in the song before it stops (or goes on) as that song says, and the set is then at **the next song that
  is played**. Standing in the left-out song itself, PLAY starts the next one.
- **Next song / Previous song** (buttons, keys, the foot switch), **Home** and **End** skip it.
- **Stage mode** shows it greyed in the songs, *THEN:* and **SONG >>** name the song after it, the time the set
  still has doesn't count it, and a tap on it does nothing but say so.
- Its own play button on the Set page still plays it, to hear it without putting it back.
- The **Gig check** doesn't count its missing files, and names the songs that are left out among the things that
  are fine.

**Play tonight** (the same menu) brings it back. It's one step for Undo, moves with the song, and is saved in the
set: next week it's still left out until you say otherwise.

**The shelf: songs you don't play for now.** Right-click a song, **Shelve**. It goes out of the set with
everything that's its: its audio clips on every track, its tempo and time signatures, its Helix and other MIDI changes,
its count-ins and spoken words, its part markers, its song settings, and its light show parts with the My looks they
use. The songs after it close up. The **Shelf** tab at the top of the Songs pane says how many are on it (*Shelf 2*); its menu
has each song with **Back at the end**, **Back after** the selected song, **Back at the start**, **Export...** and **Take off the shelf...** (for good, after a question). The shelf is
saved in the set file; *Save as* and *Save as a zip* take the shelved songs' audio files along. Putting a song on the
shelf and back are one step each for Undo. Use **Not tonight** for a song you skip at one gig, the shelf for a song
that's out of the set for a while.

**A song as a file, and songs from another set.** Right-click a song (or a song on the shelf), **Export...**: a *.hedronsong* file, a zip with the song, its light show parts and looks, and its audio files. **Add** > **From a song file...** (the Songs pane's Add menu, or *Import a song file...* in the Shelf menu) puts it at the end of the set: its audio files are unpacked
next to the set (*Songs/<name>/* in the set's folder; *Music/Hedron songs/* for a set that isn't saved yet).
**From another set...** (same menus) opens another set and lists its songs and its shelf's: pick one (or *All
songs*) and it's copied to the end of this set, nothing to export first. Either way the song's tracks go onto this
set's tracks of the same name (a track it needs that isn't there is made), and its own looks go into this show's My
looks: the same look where it's there already, else a free slot (if My looks are full, Hedron says which part uses
the look that's in its slot here). Its factory looks are the same in every set, made for this set's lights.

What belongs to a song is what *starts* in it (a Helix change REAPER put a hair before the song's start counts as
the song's). A spoken cue (a sound on a *Cues* track) that starts in the last four seconds before a song and runs a
second or more into it announces that song: it goes with the song it opens. Any other sound that starts at the end of
one song and runs on into the next goes with the song it starts in. When a move parts two such songs, Hedron names
those sounds afterwards: listen to those places, and move the sound on the Timeline page if it now plays before the
wrong song. (A song that is opened by such a cue and becomes the first song of the set loses the part of the cue that
would lie before the set's start.)

**Which MIDI device fires the pads.** The pads only listen to the MIDI inputs you choose: right-click a pad,
**Notes from**, and tick the pad controller or keyboard (it goes for all pads, on this computer; Setup's devices
step has the same box). Until you choose, Hedron takes an input that is named like a pad controller (SPD, MPD,
nanoPAD...), else none, so a Helix or a keyboard that happens to send the same note can't set a pad off. **Learn** listens to every input and ticks the one you played on.

**The transport** at the bottom is there on every page (not in Stage mode, which has its own buttons): the big play
key, the song and part keys, the clock, the bar, **BPM**, and what plays now and next (see *What you see* above). Its keys
are these:

| Key | What it does |
|---|---|
| **Space** | Play / pause: PLAY goes on from where it stopped (in Stage mode Space stops and goes to the song's start, see *Play, stop and the song jumps* below). At the end of the set Hedron stops by itself. |
| **Left / Right** (or **Page Up / Page Down**) | To the start of this song, then the song before / the next song. While the set plays it keeps playing from there. The same keys as in Stage mode, on every page. |
| **Up / Down** | The part before / the next part, as in Stage mode. On the Timeline, with hits picked, the arrows move them instead (Left / Right along the grid, Up / Down to another pad). In a field you type into they move the cursor, and on the Help page Up / Down scroll. |
| **Home / End** | The first / the last song (that is played tonight). |
| **Alt + Up / Down** | On the Set page: the selected song one place up or down in the set. |
| **Cmd/Ctrl+S**, **Cmd/Ctrl+Z** | Save the set (Shift: Save as, a set folder). Undo (Shift: redo): one history for what you change on the Set page and on the Timeline page. |
| **F1 to F7**, **Cmd/Ctrl+1 to 7** | The pages: Set, Show, Timeline, Lights, Mixer, Help, Settings. |
| **F12**, **Cmd+Return** (Ctrl+Enter on Windows) | Stage mode (below). |
| **F11**, **Ctrl+Cmd+F** (on a Mac) | Full screen and back (below). |
| **Cmd/Ctrl+,** | Setup (the Mac's *Hedron > Settings...*, Windows' *File > Settings...*). |

**The menu bar** says each command's key next to it (⌘S on a Mac, Ctrl+S on Windows). The **View** menu has the pages,
Stage mode, **UI size**, **Theme** and full screen:

- **UI size** makes everything bigger or smaller: **90 %**, **100 %**, **115 %**, **130 %** or **150 %** (that one only where the screen has the room). Smaller for a small
  laptop screen, bigger for a big screen a step away. Hedron keeps it for the next start. The first time Hedron starts
  on a screen too small for its window (a Windows laptop at 150 %, say), it starts at 90 %. The Settings page has the
  same as **Size**.
- **Theme**: *Terminal* or *Plain*, the same as on the Settings page (see [The window](#2-the-window-app-and-plugin)).
- **Full screen**: the button with four corners at the right end of the tabs, **F11**, or *View > Enter Full Screen*. On a Mac that's the
  Mac's own full screen (as the window's green button, **Ctrl+Cmd+F**), on Windows Hedron over the whole screen.
  **Esc**, the same key or the menu item (now *Exit Full Screen*) brings the window back.


**The sound starts later than the file.** When the song's files start with silence, the song's settings say *The sound
starts 4.8 s into the files: the count-in leads up to silence*, with **Trim** beside it: the
silence is left out of every file by the same amount, and the music starts right after the count-in.

### Play, stop and the song jumps

- **PLAY** plays from where the set is.
- **In the window** (Space, the transport's play key, the *Set* menu, a song's play button) STOP **pauses**:
  the set stays where it stopped, and PLAY goes on from there. The song-before key (Left or Page Up) goes back to the song's start.
- **In Stage mode and from the foot switch** STOP stops and the set goes to **the start of the song it is in**: PLAY
  then starts that song from its count-in, the restart at a gig. If the song's own sound was already over (you
  stopped in the pause after it), the set goes to the next song's start.
- **Next song** goes to the next song's start. **Previous song** goes to the start of this song first; pressed again
  within the song's first second, to the song before.
- A jump **while the set plays keeps playing**, from the new song's start (its count-in comes first). A jump while
  it's stopped moves the set there and waits for PLAY.
- A key that is held counts once: Space held a moment too long doesn't play and stop again, a song key doesn't run
  through the set.
- A song that's left out for tonight (*Not tonight*, above) is passed over by all of these.

### After a song: wait for PLAY, or go on

When a song is over, Hedron **stops at the next song's start and waits for PLAY**. The click doesn't start, nothing
is sent to your devices, the lights fade to the between-songs look (below). Talk to the crowd, tune, change guitars;
PLAY (the button, Space or the foot switch) starts the next song with its count-in.

For songs that belong together, right-click the first one on the Set page and pick **Go on into next**: the
set then plays straight through into the next song, as it did in REAPER. **Wait for PLAY** switches it back. It is
kept per song, moves with the song when you change the order, and is saved in the set. Stage mode says which it is
(*THEN: 3 Silent Thoughts, waits for PLAY* or *starts by itself in 0:12*).

A set brought over from REAPER waits after every song until you say otherwise (a project with Hedron's stop
markers, `!1016`: the songs without one before the next song go on). The set stops exactly where the next
song begins: where its region starts, or, when a spoken cue opens it (a sound on a *Cues* track that starts up to
four seconds before the region and runs a second or more into it), where that cue starts, so PLAY plays the
announcement whole. Song jumps and STOP go to the same place, and from there on the set is at that song. If a pause
was recorded at the end of a song's region, it plays through that pause first. To start the next song right away,
press Stage mode's **PLAY** in that pause (it then says *now:* and the next song's name), or stop and play (Space
twice). Any other sound that starts at the end of one song and runs on into the next is cut off by the stop: move the
region's start in front of it, or let that song go on.

### The lights between songs

The pause between two songs is where people judge the lights first: the band talks to the crowd, tunes, changes
guitars, and a stage in pitch black or frozen in the last chorus's red looks like a mistake. So when a song is over
and the set waits for PLAY, Hedron fades the lights, in about two and a half seconds, to **the between-songs look**:
a warm, soft front light at about 45 % so the faces can be seen, a low warm back light, the moving heads dark where
they point (nothing swings around in the dark), strobes off, the haze left as it is. It's made from your lights'
roles (front, back: the Patch), so it fits whatever rig is patched, also another rig at another place. PLAY brings
the next song's lights back within a second.

- **Per song:** right-click it, **Settings...**, **At the end**: **Fade to the between-songs look** (the
  default), **Hold the last look** (the song's last look stays, as Hedron did before), or **Blackout** (dark within a
  second, for a song that should end in the dark). A song that goes on into the next one has no pause; there the box
  is greyed. It's kept in the set, moves with the song, and is one step for Undo.
- **Before the first song** (the doors are open, the set was just opened): the between-songs look too, or dark:
  **Set > Lights before the first song** in the menu bar. Kept in the set.
- **STOP** in Stage mode or from the foot switch (the set goes back to the song's start) fades to the between-songs
  look as well, and **a song jump while the set stands still keeps it**: the lights don't jump into the next song's
  first look while you're still talking.
- What you do by hand wins: **Space in the window** pauses and leaves the lights as they are, and **a part or a look
  you pick** (PART > in Stage mode, the Show page, the Timeline page) shows that part. So programming the show works as
  before.
- **Blackout** and the **Lights** bar still rule it. Stage mode's **Rehearsal lights** and **Work light** go over
  it (see *Stage mode in the app*, below).
- In REAPER (the plugin) Hedron doesn't stop the set between songs, so the lights do what the show says there.

### Stage mode in the app

The **Stage mode** button in the header, or **F12** (**Cmd+Return** on a Mac, **Ctrl+Enter** on Windows). The screen for the gig, made to be read from a step away in the dark. It takes
**the whole screen** by itself (no menu bar, no Dock or taskbar around it) and gives it back when you leave;
**Set > Stage mode takes the whole screen** in the menu bar (or **Stage mode** on the Settings page) switches that off, for when you want it in the window. A
window that is full screen already stays as it is.

- **The song** you're in, its part and the next part, the time in the song and how long it still is, a bar that fills
  as the song goes (with a mark where each part starts), and a thick green frame while the set plays. At the top
  the clock and how long the set still is.
- **THEN:** the next song, and whether it *waits for PLAY* or *starts by itself in 0:12*.
- **PLAY** and **STOP** are two buttons, side by side. **STOP needs a hold of one second** with the mouse or a
  finger: the button fills from the left, and a stray tap does nothing. **Space and the foot switch stop at once**
  (nobody hits those by accident). **STOP + BLACKOUT** needs the same hold; then the button says **LIGHTS ON**.
- **<< SONG** and **SONG >>** say where they go (*start of this song*, or the song's name). **< PART** and
  **PART >** move the lights and the set to the part before or after.
- **HELIX AGAIN** sends every device what it should have at this place of the song once more (the preset, the
  snapshot, every control's last value): for the moment a Helix didn't switch. The set doesn't move. (With no Helix in
  any MIDI track's name or device, the button says **SOUNDS AGAIN**.)
- **The sample pads** that have a sound, each with its key or note. A hold pad plays while you hold it.
- **Songs** on the right: tap one to go there (while it plays, it keeps playing from that song's start). Songs
  that are done are dimmed; a song that's left out tonight is greyed and says *not tonight*.
- **REC** records the band (see *Recording: REC* below): a tap switches it on; while it records, hold it for a second
  to end the take. A red **REC 12:34** at the top says it records, and how long the disk lasts.
- **Lock the mouse** makes every click and touch do nothing, on the whole window, the **Lights** bar and **Blackout**
  included. **Keys and the foot switch keep working.** Hold the button for a second, or press **L**, to unlock.
  Hedron reminds you: when Stage mode opens on a set that's playing, and ten seconds after PLAY, the button lights
  up for a while and asks **Lock? (L)**. It never locks by itself.
- **WORK LIGHT** (next to STOP + BLACKOUT, or **Shift + W**): every light a clean white at 80 %, for a broken string,
  a tuning break or a cable on the floor; the moving heads go dark where they point. It stays on, playing or not,
  until you press it again; then the lights are what they would be without it (the show, or the lights between
  songs). BLACKOUT still wins. It's always off when Hedron starts.
- **Rehearsal lights** (bottom right, next to the brightness, or **W**): at rehearsals, while the set is stopped, every light shows a full warm
  white and the Ignition a pure white, so you can see each other; the moving heads go dark where they point. It goes
  over the lights between songs. PLAY brings the show back at once, and BLACKOUT still wins. Hedron remembers it on
  this computer: switch it off for a gig, and the between-songs look does that job there. **They can show a look of
  your own instead:** a look's menu in the Library (Show page) has **Use for the rehearsal lights** (click it again
  for the warm white); it's saved with the show, and right-clicking the button says which one it is or goes back.
- **Brightness** (bottom right): how bright the lights get at this place, at most: **Rehearsal 35 %**, **Club 70 %**
  or **full**. Every light is scaled by it (the work light and the rehearsal lights too), so a quiet verse stays
  quieter than the chorus, only all of it less bright: for a small room, or lights that blind the front row. It's
  kept in the place: pick another place and its own limit comes with it.
- **MIXES** (top row, or **M**; only where the place has a mixer): the in-ear mixes big, over the stage screen, while
  the set keeps playing. See [Mixer](#mixer-in-ear-and-main-mixes) below.
- Along the top Stage mode shows only the **Lights** bar and **Blackout** (no pages), with **Leave stage** and the lock, and the
  transport is gone: nothing to edit by accident during a show.

**When something is wrong** it is written across the top, big:

- **NO SOUND: "X32" ISN'T THERE** (red): the interface is unplugged or off. Plug it back in; Hedron goes on by
  itself, and says **"X32" IS BACK**. The lights keep running meanwhile.
- **"HELIX" ISN'T CONNECTED** (orange): a device a MIDI track sends to is gone. The set plays on.
- PLAY never opens the Gig check in Stage mode (it would be behind the screen): it plays, and the banner says what's
  wrong for a few seconds (*Playing with 2 problems: ...*).

Along the bottom is **a dot for everything the show needs**: the audio interface, each MIDI track's device (a
Helix, say), the lights and the foot switch. A green square is fine, a hollow one isn't in use (*Lights off*, say),
a red warning sign isn't there. The foot
switch's dot flashes when it sends something: press the pedal before the first song to see that it's connected.

| Key in Stage mode | What it does |
|---|---|
| **Space** | Play / stop, at once. |
| **Right** or **Page Down** | The next song. |
| **Left** or **Page Up** | The start of this song, then the song before. |
| **Up / Down** | The part before / the next part. |
| **H** | Helix again. |
| **B** | Blackout on / off (the set plays on). |
| **W** | Rehearsal lights on / off. |
| **Shift + W** | Work light on / off. |
| **L** | Lock / unlock the mouse. |
| **R** | REC on / off (at once: a key isn't brushed by accident). |
| **M** | MIXES open / closed (where the place has a mixer). While it's open, Up / Down, Left / Right and Tab are its own (below); Esc closes it. |
| a pad's own key | That sample pad (a pad's key comes first: a pad on **B** takes B). |
| **Esc**, **F12**, **Cmd+Return** / **Ctrl+Enter** | Leave Stage mode. Only while the set is stopped. (**Leave stage** works any time the mouse isn't locked.) |

A presenter's clicker sends Page Up and Page Down: that is a wireless next-song remote.

### Save as: the whole set in one folder, for another computer

**Save as...** (the Set page's **File** menu, the menu bar's **File** menu, Cmd/Ctrl+Shift+S) asks for the set's name and
where, and makes a folder of that name there, with everything the set needs:

- `Post Void/Post Void.hedronset`: the set, with the light show in it (the kick drum's logo too).
- `Post Void/Media/`: a copy of every audio file the set plays: every track's (muted ones too) and the sample pads'.
  Sounds from a REAPER set's `Media` folder and the beeps Hedron made from REAPER's click come along like the rest.
- `Post Void/Media/Voice/`: the spoken cues' voice files and your recordings (`Recorded`), so the cues sound the
  same on the other computer. `Post Void/Media/Cues/`: the set's own cue folder instead, if it has one
  (**Spoken cues > Files > Your recordings...**).

Copy that folder to the other computer (a USB stick, the SD card, a shared folder) and open it there: **Open set...**
takes the folder itself or the `.hedronset` in it, and so does dropping either on the window. Every path in the set
counts from the folder (`Media/Track.wav`), so it plays wherever the folder ends up, under any name.

- **Files you add later go in too:** once the set is saved, a song's audio files (a new song, *Add files...*, a song
  from another set), a pad's sound, a drum's sound and a recording put in with *Replace the audio* are copied into
  its `Media` folder first and linked there, so you can't forget one when the set goes to another computer. (A set
  that isn't saved yet links them where they are; its first save makes the folder and copies them.) The copy runs in
  the background; the line at the bottom says when it's done.
- A file several clips play is copied once. Two different files with the same name get two names (`Track.wav`,
  `Track (2).wav`). Files that are in the folder already aren't copied again: Save as into the set's own folder only
  copies what is still outside it.
- Copying a big set takes a while (a set with all its audio is often several hundred MB). It runs in the background: the transport bar says
  how far it is (*Copying 12 of 24 files, 310 of 597 MB...*), and you can go on working, or play. **Stop saving**
  next to it stops it: what was copied is removed again, and nothing is changed.
- Only when every file is copied is the set saved in the folder. Then the open set is that one (the title shows its
  name); the set you saved from stays where it was, as it was.
- A set of that name in the folder already: Hedron asks before it replaces it (the audio files there stay; the same
  files aren't copied twice).
- A file that can't be copied (the disk is full, it can't be read): Hedron says which, removes what it copied, and
  the open set stays as it was. A file the set names that isn't there at all is listed after saving: the set keeps
  pointing at it where it was, and the gig check lists it as missing.
- **Save set file only...** writes just the `.hedronset` wherever you say, pointing at the audio files where they
  are (nothing is copied): quick, for a second version of a set that stays on this computer.
- **Save as zip...** makes the same folder as one `.zip` file, to send or upload. The open set stays as it
  is. On the other computer: unzip it, and open the folder.

### Places: the room, the interface, what goes where

A place is one thing: this room, this interface, these cables. It remembers **the interface you play on there**: the
first time you pick a place it takes the interface that's open, and from then on **picking the place opens its
interface**, with the buffer and the sample rate that interface was last used with.

- **At the gig, five minutes to change over:** plug the interface in. A bar across the top of the Set page says
  *"Scarlett 2i2" was plugged in. Play here as **Concert (2 outputs)*** : one click, and the interface and the routing
  are both right (**Switch**). **Pick** picks a different one, **Dismiss** leaves everything as it is. An interface
  no place knows yet asks *Which place is this?* once; **New place** in that menu makes one for it. The bar never
  comes up while the set plays. It only comes up for something you could play a show on: an interface with at least two
  outputs. A **Helix or HX** (they are USB audio interfaces too), and any MIDI device the set, the lights or the
  foot switch use, is never offered; a place can still be pointed at one on purpose (**Use** in the place editor).
- **The place's interface isn't there** (not plugged in yet, not switched on): the interface that's open keeps
  playing, without a gap, with the place's routing where it fits. The line under the Place box, the transport bar
  and the Gig check say *"X-USB" isn't connected: playing on "MacBook Speakers" for now; Hedron switches when it's
  plugged in*. And it does, by itself, as soon as the interface is there and the set stands still (stopped, or
  waiting for PLAY between two songs); never in the middle of a song.
- **Another place while the set plays:** if that place plays on another interface, Hedron asks first, because
  switching the interface stops the sound for a moment: **Switch now**, **After this song** (it switches when the
  set next waits for PLAY or is stopped; the line under the Place box says so until then) or **Cancel**. A place on
  the same interface only changes what goes where, at once and without a question.
- **On Windows with ASIO** the list of interfaces shows the installed drivers, whether or not their box is
  connected. Hedron goes by the box's Windows name instead: when the X32's *Speakers (X-USB Audio)* shows up, the
  bar offers the place with the **ASIO** driver (not the Windows one with its two outputs), and a place on an ASIO
  driver counts as connected while Windows lists its box.
- **On the Set page** the box **Playing at** picks the place. Hover over it to read what goes where there, in words:
  *click > Click (3)    cues > Cues (4)    song + samples > PA (5/6)* (the Tracks panel's *Where it goes* says it
  per track). A note shows under the box only when there is something to say: the place's interface is away, or
  another place waits for the song to end.
- **Edit...** (the box's last entry) opens the place editor, titled with the place's name. Its **Roles** tab says, per role, the output it goes to,
  and **Test**, which says the role on that output with the computer's voice: "click", "cues", "song" (the backing
  track), "samples". The **Test** at the top says them all one after the other, so the sound engineer hears "click ... cues"
  on one channel and "song ... samples" on the other and knows which line is which. (Until the voice files are made,
  a moment after the very first start, Test plays a short tone.) **New** makes a copy to change, **Delete**
  takes one away. The line at the bottom says which interface the place plays on; **Use**
  makes it the one that's open now.
- **Output names** (a tab of the place editor): give the outputs the names you use, *PA*, *In-ears*, *Click*...
  Hedron shows these names everywhere instead of numbers. Two outputs are a stereo pair unless you press **Split** (a click on 3 and cues on 4, for example). The names are kept for that interface.

**The lights' brightness** is kept per place too: Stage mode's **Brightness** button (Rehearsal 35 %, Club 70 %,
full) sets it for the place in use, and picking a place brings its own.

If a track should always go to one output, whatever the place, pick **Own outputs...** under *What is it?*.

### Rigs: other lights at another place

A **rig** is the lights of one room or stage: which lights, their types and DMX addresses, where they stand, their
roles and their calibration. One set can hold several rigs, and **each place plays with its own**: the rehearsal
room's lights at the rehearsal place, the club's lights at the club. The looks, the pads, the songs and their parts
are the same for all rigs. A set from before rigs has one, called **Our rig**.

On the **Lights page, Patch**, the **Rig** pane at the top has the rig the place you're in plays with:

- The box names the rig. Pick another one there: the place you're in plays with it from now on. The place remembers it on
  this computer, like its interface. The line next to the box says which place plays the rig.
- **New**: a name, then **A new rig without lights** (add the lights there) or **Copy** of the rig you're on (to change a
  few lights). The place you're in plays with the new one.
- **Rename**: the places that play with it keep it.
- **Delete** (not the last one): it asks first, and its lights, their types and their calibration go.
  The places that played with it play with the set's first rig. Like the rest of the Patch section, this has no
  Undo.

**Picking a place picks its rig**: the factory looks and the looks of mine that follow the rig are built for its
lights at once (see *My looks follow the rig too* in [Library (looks)](#library-looks)). A place that hasn't picked
a rig plays with the set's first one. A place that names a rig this set doesn't have (it was picked in another set)
also plays with the first one, and the line next to the box and the Gig check say so.

- **Looks kept as made** (and looks that couldn't be read so they come out the same) belong to the rig they were
  made on. On another rig Hedron plays its own version of them, or they stay dark there when there's nothing for
  those lights; the Gig check lists them for the rig that plays.
- **Pads you set up yourself** follow the rig too. On a rig where you haven't set their lights, they take the light
  with the same name, else the lights with the same role on the same side (a pad for the heads: the lights that stand in
  for them), and a pad with all lights takes all lights. They take them again whenever you patch lights there, so a new
  rig can start empty. Set a pad's lights by hand on a rig and it keeps those there.
- **Calibrate the heads in each room**: their calibration is part of the rig (Lights > Calibrate, once per rig), and so
  are their aims for the [head positions](#head-positions). The [brightness trims](#brightness-per-kind-of-light)
  belong to the place.
- **A venue's own lights:** you plug the box (or the Open DMX cable) into the venue's DMX line instead of yours, or,
  where the venue's lights are on a network, the computer into that network (a cable to their switch is safer than
  Wi-Fi) and **OUT** to *Art-Net* or *sACN* (E1.31), whichever their desk or nodes take. Ask the venue early which
  lights they have, their DMX addresses and modes, and which DMX line or universe you get. Make a rig for them before
  the day (New rig..., add their lights with their types), and pick it for that place.
    - **Your own gear:** pick a light you always bring (the drum lights, the bars) and switch **Ours** on (Lights >
      Patch, next to the light's name). It's the same light on every rig of the set: a new address, type or place here
      is the same there, deleting or renaming it does it everywhere. **New rig > Our gear** starts a venue's rig with
      only your own gear, so you add just the house lights.
    - **Sheet** (over the rig) saves a page for the venue's light tech: each light's name, type, channel mode,
      universe and DMX addresses, its groups and whether it's yours. Open it in a browser to print it or send it as a PDF.
    - **Export** (over the rig) saves the rig as a file of its own (`<rig>.hedronrig`): its lights with their types,
      addresses, places on the stage, calibration and the heads' aims, and your groups as they are on it. In another
      set (yours, or one at a venue), **New > From file** brings it in as a new rig: a group of the same name
      gets its lights, a group the set doesn't have is made, and so are head positions it aims at. Looks, pads and
      songs stay the set's own.
    - **Try it before the day:** pick the venue's rig for that place, and the visualizer and the 3D view play the set on
      its lights; **Changes** says which song parts lose light.
    - **An Enttec DMX USB Pro** (or a clone that speaks its language, like a DMXking ultraDMX): **OUT** to *Enttec DMX
      USB Pro* and the interface. It makes the DMX itself, so it is steadier than the Open DMX cable on a busy computer.
      It sends DMX 1-512 only (one output; the Pro Mk2's second one needs Enttec's own software): lights patched on
      universe 2 stay dark, and the Gig check says so. To the computer it looks like an Open DMX cable: when it doesn't
      answer like a Pro, the header and the Gig check say so, and it's probably an Open DMX cable (pick that).
    - **Where it goes:** *Every node (broadcast)* / *Every receiver (multicast)*, or type the address of their node or
      desk in the box next to OUT (four numbers, like `2.0.0.10`).
    - **The universe:** Lights page > MIDI, *Art-Net universe of DMX 1* (counted from 0) or *sACN universe of DMX 1*
      (from 1). Hedron has eight universes (U1-U8 on the Patch page): U1 goes out as that universe, U2 as the next one
      and so on, as far as lights are patched. Only Art-Net and sACN send past U2 (the DoReMiDi box has two outputs,
      the Open DMX cable and the USB Pro one); the Patch page says when a light is out of the output's reach.
    - **sACN priority** (sACN only, next to the universe): when the venue's desk sends the same universe too, the
      receivers take the sender with the higher priority. 100 is the usual: set Hedron above the desk's for the show,
      below it to let the desk take over. Ask the light tech.
    - Hedron sends whole frames at the MIDI section's *Frames per second* (40), and at once when a light jumps. It
      can't tell whether anything takes them: the Gig check says so. Try a light before the doors open, and keep their
      desk from sending the same universe at the same time (most nodes take the last packet, and the lights flicker).
- **The light show alone (.hedron)** has the rig that plays right now. The plugin in REAPER plays one rig: the
  set's rig in use when it was saved.

### Mixer: in-ear and main mixes

The **F5 Mixer** page sets the band's in-ear mixes and the main mix on a Behringer **X32** (any size: the X32, X32
Compact, X32 Rack, and the Midas M32) or an **X18 / XR18** (and the other X-Air desks), from the laptop, the way
Mixing Station does. **Every change goes to the desk at once and stays there**: nothing of it is saved in the set,
and nothing changes by itself with the songs.

**Connecting.** Hedron talks to the desk over the network:

- **X32:** a network cable from the laptop to the X32's **Ethernet (Remote)** port, or both on the same router. The
  desk's address is on its screen (Setup > Network).
- **XR18 / X18:** join the desk's own **Wi-Fi** (or the router it's on).

Then on the Mixer page: **Find**. Every X32 and X-Air on the network answers with its name: **Use X32
Compact (X32C, 192.168.1.20)** picks it. Or type its address under **Or its address** and press **Connect**.
(The first time, the computer may ask whether Hedron may look for devices on the local network: allow it.)

**Each place remembers its mixer** (see [Places](#places-the-room-the-interface-what-goes-where)): the rehearsal room its X32, the other room its XR18.
When you pick another place, Hedron talks to that place's mixer. The strip along the top: **Mixer** (the box: the
place's mixer, others that were found, **Find**, **No mixer here**), a dot (green: *connected*; dim: *looking
for it*; a red warning sign: *not answering*) with the desk's address, the place, and **Set up**.

**The mixes:** **MAIN**, then the in-ear mixes by the names the desk gives its buses (*IEM Jan*, *IEM Rene*...).

- In **MAIN** the faders are the channels' own faders (what goes to the PA), and the volume on the right is the
  main stereo fader.
- In an **in-ear mix** the faders are the channels' **sends** to that bus (what that player hears), and the volume on
  the right (**Its volume**) is the bus's own master.
- **Ch 1-16**, **17-32** and **Aux / FX** are the pages: on the X32 the aux inputs 1-8 and the FX returns 1-8; an
  XR18 has 16 channels, so **Ch 1-16** and **Aux / FX** (its aux return, USB or line in, and the FX returns 1-4).

Each strip has the channel's colour and name from the desk, the fader, the dB, **Mute** (lit red when it's on),
and **-** / **+** (1 dB). Drag a fader (hold **Shift** for finer moves), scroll on it (1 dB a notch), or
double-click it for 0 dB. Under -60 dB, **-** goes to -inf; **+** from -inf comes back at -30 dB. Moves on the
desk itself (or in Mixing Station, or on a player's phone) show in Hedron at once.

In an in-ear mix, **mute** switches the channel's send to that bus off (the X32 has an on/off per send). The XR18
has none: there **mute** turns the send down to -inf, and Hedron remembers where it was to bring it back (while
Hedron is open; moving the send also brings it back).

**Set up** (the mixer's settings): which of the desk's buses are in-ear mixes. Every bus has a button until you untick the ones
that aren't (a wedge, an FX send). **Forget**: this place has no mixer any more (the desk isn't changed).

**When the mixer doesn't answer** (switched off, the cable out, the laptop on another network): within a few
seconds the dot turns into a red warning sign and the page says *... isn't answering*. Hedron keeps asking; when the mixer is back
it connects by itself and reads the desk again.

**MIXES in Stage mode.** Where the place has a mixer, Stage mode's top row has **MIXES** (or press **M**): the
in-ear mixes big, over the stage screen. The set keeps playing, and Space and Stage mode's other keys keep working.

- One mix at a time: the in-ear mixes as buttons along the top, **MAIN** last.
- The mix's volume on top (*RENE'S VOLUME*), with **-**, **+** and **MUTE**.
- Then a row per channel: the player's own channels first (for a bus called *IEM Rene*: *Gtr Rene*, *Vox Rene*),
  then the click and the cues (names with click, cue or guide), then the rest in the desk's order, as many as fit
  (all of them: the Mixer page). Each row: a level bar (the line is 0 dB), the dB, **-** / **+** (1 dB) and **M**.
- Keys: **Up / Down** pick a row (the top one is the mix's volume), **Left / Right** 1 dB, **Tab** the next mix
  (Shift + Tab the one before), **Esc** or **M** closes it.
- **Lock the mouse** covers it too: clicks do nothing, the keys still work.

Hedron sends the desk only what you change, and asks it what it has. Nothing goes to a desk until you pick one.

### The foot switch (or any MIDI controller)

**Set > Foot switch...** in the menu bar (or **Pedals** in Setup's step 4, **Foot switch** in the Lights page's MIDI section). Any MIDI pedal, pad or controller can run the show; it works on every page
and in Stage mode, also while the mouse is locked.

1. Plug it in. Press **Learn** next to a command, then **press the pedal and let go**. Hedron takes whatever the
   pedal sends (a control change, a note or a program change), remembers the input it came from as the foot switch,
   and sees which kind of pedal it is (below).
2. Do the same for the other commands. With two pedals, learn **Play / stop** and **Next song** first. Until an
   input is chosen the numbers are dim and the line next to **Input** says *pick the input first*: nothing listens
   for them yet (Learn picks the input for you).

| Command | What it does |
|---|---|
| **Play / stop** | Plays, or stops at once. |
| **Play**, **Stop** | For a pedal each. |
| **Next song**, **Previous song** | As the buttons: the previous one goes to this song's start first. |
| **Next part**, **Previous part** | The lights and the set go to that part. |
| **Helix again** | Sends this part's sounds again. |
| **Stop + blackout** | **Press twice within a second** (a foot lands on the wrong switch more easily than a finger). Once more: lights back on. |
| **Record** | REC: on (ready, or recording at once while the set plays), or off (the take ends, the set plays on). |
| **Sample pad 1 to 8** | Fires the pad; a hold pad plays while the pedal is down. |

- Until you learn anything the numbers are the ones Hedron listens to in REAPER: CC 24 play / stop, 25 / 26 next /
  previous song, 27 stop + blackout, 20 / 21 next / previous part. **Reset** restores them.
  Pick the pedal's input under **Input** and they work without learning.
- Only the chosen input's messages are commands. The dot next to **Input** is green when it's connected and flashes
  when something arrives. **Clear** takes a pedal away from a command (*No foot switch*, under **Input**, switches them all off).
- **Two kinds of pedal.** One that is *on while held* sends 127 when you step on it and 0 when you let go: stepping
  on it is the press (a control change counts when it goes to 64 or more). A *latching* pedal sends 127 on one
  press and 0 on the next: for it Hedron takes **every message as a press**, so a switch that sends the same value
  every time (a Helix Command Center *MIDI CC* with one value) works too. Learn sees which it is (a pedal that goes
  on and off again within a moment is on while held; one that stays on, or that starts by going off, latches), and
  the box next to the command shows it: **on while held** or **switches on every press**. If a command only comes
  on every second press, or twice per press, change that box.
- **A Helix sends its footswitch commands again when its snapshot or preset changes** (a command whose value the
  snapshots keep), the same message a press sends. So for half a second after Hedron sends a snapshot, preset or
  footswitch change, and after the Helix says it changed snapshot or preset (control 69, a program change), the foot
  switch's control changes aren't presses: a song doesn't stop just after its first Helix change. A command on a
  **note** (Command Center: *MIDI Note*) isn't sent again with snapshots at all.
  If the pedal you learned also arrives right after a snapshot or preset change, the sheet says so under the list:
  *Your Helix also sends this when a snapshot changes. Hedron ignores those echoes; if the set still stops or jumps by
  itself, have the pedal send a MIDI note instead (on the Helix: Command Center).*
- **The same input plays the lights**, as a controller on Hedron's track does in REAPER, with the numbers on the
  Lights page's MIDI section: the flash pads' notes (C7 up), **Master CC** (the lights' brightness, CC 7), **Blackout CC** (CC 8), **Tap** (CC 22)
  and the part notes. A pedal that's learned for a command is only that command, and a note that fires a sample pad
  only fires the pad. Play / stop, the song and part steps are the commands above (the MIDI section's own numbers
  for those are the plugin's, and aren't shown in the app); program changes from the controller do nothing unless one
  is learned.
- The same command again within a tenth of a second is taken as the same press (a switch that bounces), except
  for the sample pads.
- A Helix can be the foot switch: give one of its footswitches a MIDI command in *Command Center* (CC 24, value 127)
  and choose the Helix's input here.
- Not sure what the pedal sends? **MIDI monitor** (bottom right of the sheet) shows every message as it arrives.
- The setting belongs to this computer, not to the set.

### When something goes wrong at rehearsal: the MIDI monitor and Save a report

**The MIDI monitor** shows every MIDI message that comes in, on every input, newest at the top: the last 50. Open it
with **Help > MIDI monitor...** in the menu bar, **Monitor** in Setup's step 4, or **MIDI monitor** on the foot switch's
sheet. Each line says:

| Column | For example |
|---|---|
| **Time** | *18:30:05.12* (to the hundredth of a second: what came right after what) |
| **Message** | *CC 23 = 64*, *CC 69 = 2 (Helix snapshot 3)*, *Note 36 (C1) on, velocity 100*, *Program 5* |
| **Ch** | the MIDI channel, *ch 1* |
| **Input** | the input it came from: *HX Stomp*, *nanoPAD2* |
| **What Hedron did** | an arrow and the command for what it acted on (*Play / stop*, *Sample pad 3*), or why it didn't: *ignored: Helix echo*, *ignored: not the foot switch's input*, *let go*, *for Learn* |

Press the pedal and look: does anything arrive, on which input, and is it the number you learned? **Pause** holds the
list still to read it (what comes in meanwhile is still kept), **Go on** carries on, **Clear** empties it. MIDI clock
and the devices' "I'm still here" messages (active sensing) aren't shown. The sheet you opened it from (Setup, the
foot switch) is back when you close it.

**Save a report...** (**Help > Save a report...**, the button in the MIDI monitor, or **Report** under *Updates* on the
Help page) asks where, then saves one file there, named like *Hedron report 2026-12-19 18-30.zip*. Pick a USB stick or
your Google Drive folder and send the file to whoever helps you. It has:

- the set as it is on screen (unsaved changes too)
- Hedron's settings on this computer, **without anything secret** (licence keys, tokens, passwords are left out)
- Hedron's logs, if there are any (what the stage commands did, the drum plugin's)
- *Report.txt*: Hedron's version and build, the computer, the audio interface, the MIDI inputs and outputs, the foot
  switch's pedals, the lights' way out, the names of the set's audio files (the audio itself stays out: it's too big),
  and the last MIDI monitor lines.

### Recording: REC

With a mixer that works as an audio interface (the X32 or X18 over USB: 32 or 18 inputs) Hedron records the band
while it plays the set, like REAPER did: one file per channel, a folder per take. The files and a REAPER project of
the take are ready to open afterwards, lined up with the songs.

**Set it up once per place** (**File > Record...** on the Set page, or the place editor's **Record** tab):

1. Every input of the place's interface is listed with a **live level meter**. **Tick** the ones to keep and **name**
   them (*Kick*, *Snare*, *Tom 1*, *OH L*, *Bass DI*...): the name is the file's name. Until you tick, nothing is
   recorded; **Tick** at the top ticks every input (**Untick**: none). The place remembers it with its interface: the X32's 32 inputs at the
   rehearsal room, the 2 inputs of the small interface at a gig.
2. **Check** listens for 10 seconds: play every ticked input meanwhile (each drum, each instrument, each mic).
   Then it says which ones stayed **silent** (nothing came in: is it on that input, is it up on the mixer?) and which
   **clip** (too loud: turn its gain down on the mixer). A meter turns red and says *CLIPS* whenever an input hits
   full scale.
3. **The takes go to** `~/Music/Hedron recordings` (Windows: *Music\Hedron recordings*), not into the set's folder:
   a rehearsal is gigabytes, and the set folder is what you copy around (Save as, a zip, the SD card). **Choose**
   picks another one (an external disk).
4. The line at the bottom says how long the disk holds the ticked inputs (*12 inputs ticked, 48000 Hz, 24 bit: 8 h
   40 min fit on the disk*). One hour of 16 inputs at 48 kHz is about 8 GB.

**REC is switched in Stage mode** (its button in the header, F12): its **REC** button (next to HELIX AGAIN) or the
**R** key, or with **the foot switch's Record** from anywhere (it's on the floor on stage anyway). While REC is on, Stage
mode says so with a red **REC ready** or **REC 12:34**. To end a take, go back to Stage mode (or use the foot switch).
Outside Stage mode R does nothing. The Set menu's **REC** item works only while Stage mode is up.

**Recording, step by step:**

| You do | What happens |
|---|---|
| **REC** (Stage mode: tap REC or press R; or the foot switch) while the set stands still | **REC ready** (red): nothing is recorded yet. |
| **PLAY** | The set plays and the ticked inputs are recorded. Stage mode's pill says **REC 12:34** (how long the take is); how long the disk still lasts is next to them. |
| **STOP** (or the set stops by itself at the next song, waiting for PLAY) | The take ends: its files are written out. REC stays **ready**: the next PLAY is the next take. |
| **REC** while the set plays | Records from now on (punch in). |
| **REC** while it records | The take ends; **the set plays on**. REC is off. |

- **At a gig**, after every song the set waits for PLAY, so every song becomes its own take (as in REAPER). To keep
  the talk between the songs too, use the whole rehearsal (below).
- **Record the whole rehearsal** (the record setup, or the Set menu): one take from the first PLAY until
  REC is switched off, **through the stops**: the talk, the tuning, the "once more from the chorus". The inputs keep
  being written while the set stands still. Good for a whole rehearsal or a whole gig.
- **Stage mode's REC button**: a tap switches it on (*REC READY*, or it records at once while the set plays); while it
  records, **hold it for a second** to end the take (a stray tap does nothing). **R** does the same at once. While
  REC is on, a red pill at the top says **REC 12:34** and how long the disk lasts.
- **The foot switch**: learn **Record** like the other commands (Set > Foot switch...): one press is REC, on every page
  and in Stage mode.
- Nothing ticked yet: in Stage mode REC says so on the banner; the foot switch opens the record setup.

**What a take is on the disk:** a folder named by date, time, set and place, e.g.
`2026-12-07 20.31 Post Void (Rehearsal X32)`, with:

- `01 Kick.wav`, `02 Snare.wav`, ... `12 OH L.wav`: one **mono 24-bit WAV per ticked input** at the interface's sample
  rate, numbered by the input. A sample that comes in at 24 bit is stored exactly as it came.
- `2026-12-07 20.31 Post Void (Rehearsal X32).RPP`: **the take as a REAPER project**: one track per file, the set's
  tempo and songs (regions), and the files placed where they were played in the set, so it opens in REAPER lined up
  with the songs and the grid. With the whole rehearsal, what was recorded while the set stood still (*Between songs
  1, 2...*) and a place played a second time (*Played again 1...*, a loop, a song played twice) follow after the end
  of the set, each with a marker.
- `take.txt`: the date, the set, the place, the interface and its rate, the inputs, how long, where in the set it
  started, the songs that were played, the latency it was corrected by, whether anything was dropped, and what was
  played where.

**Safe on stage:**

- The recording never holds up the sound or the lights: the inputs go into a buffer of a few seconds, and the files are
  written from there away from the audio. If the disk can't keep up (a slow USB stick), a moment is **dropped**: Stage mode says how many (*3 dropouts*), the file gets silence of the same length (so it stays in time with the
  songs), and take.txt says so.
- The files are readable after a crash: their headers are brought up to date every two seconds.
- More than 4 GB in one file (about 8 hours of one input at 48 kHz) becomes an RF64 WAV by itself.
- The disk is checked before REC: with less than a minute of room REC doesn't start; under half an hour it says how
  much there is. A take stops when the disk is nearly full, or when the interface changes (unplugged, another sample
  rate).
- **In time with the songs:** the interface's own delays (input and output, and the limiter's 1.5 ms) are taken off,
  so a snare hit lands where it was played against the click. take.txt says by how much.
- Hedron opens the interface's inputs only while a place records something (or the record setup is open); otherwise
  it opens the outputs alone, as before. Opening them restarts the interface for a moment, so it isn't done while the
  set plays. On a Mac, the first time Hedron opens the inputs, macOS asks for the microphone permission (that's how it
  names any audio input): allow it, or the files stay silent.

**Recordings...** (on the Set page's **File** menu) lists the takes, newest first, with their take.txt; **Show**
opens the folder.

**Drum stems for the lights.** With the drums on their own channels, the flashes from the drums get much better: the
kick from the kick mic, the snare from the snare mic. After a take: **File > Recordings...**, pick the take,
**Use** (*Use these as drum tracks for the light show*).

1. Say which file is which drum: **Kick**, **Snare**, **Toms**, **Overheads, cymbals** (crashes), **Hi-hat, ride**, or
   **Not a drum**. Hedron guesses from the names (*Kick*, *Snare*, *Tom 2*, *OH L*, *Hi-Hat*).
2. **Add**: a **muted** track per drum (*Kick (drum stem)*, *Snare (drum stem)*, *Toms (drum stem)*,
   *Overheads (drum stem)*, *Hi-hat (drum stem)*), with the files where they were played in the set. Muted, so they
   never sound, at no place, and they need no output; they are there only for the lights. Two toms go on the same
   *Toms* track. A newer take replaces an older one where both were played. It's one step for Undo; Save as copies
   them along with the set.
3. Timeline page > **Song > Flashes from the drums...**: in **From** each drum picks its own stem (it finds them by
   their names), every hit on it counts as that drum, and toms and hi-hat work from audio too.

### MIDI to your devices (a Helix, an amp, an effect board)

A track for a device sends program changes, control changes and notes to it while the song plays. A set from REAPER
brings its MIDI tracks along; **Add** > **Device track...** (above the tracks; also in Setup) makes a new
one in any set. Such a track shows in every song.

1. In the track's row pick the device (**Pick the device**, red until one is picked). It's remembered by its name
   and found again on another USB port, also when Windows then calls it "2- HELIX" or "HELIX (2)". With two units of
   the same kind Hedron doesn't guess: pick the right one. Two units with exactly the same name (two HX Stomps on a
   Mac) show as "HX Stomp" and "HX Stomp #2", in the order the computer lists them: that order is all that tells
   them apart, so check with **Send** which is which, and again when they were plugged in differently (the Gig
   check reminds you).
2. The row says how many changes the track has in the selected song (*3 changes*); **Edit** (or *Changes...* in the track's right-click menu) opens their list, each at
   its bar and beat: *Bar 17, beat 1: Snapshot 3 (control 69 = 2)*. Fill in the boxes under the list and press
   **Add**. Click a line to load it into the boxes, then **Change** or **Delete**.
   **Channel** (there too) sends everything on one MIDI channel, or leaves it as recorded. **Timing** sends the
   track's changes early (or late), so the device has switched when the bar comes: a Helix takes a moment to change
   presets, so a track whose name says Helix or HX starts at **67 ms early**. If
   a switch still comes late (a drop in the sound on the beat), pick more; if it comes before the bar, less. The
   changes still show on the bar they're written on. Hedron also waits for the audio interface's own delay by
   itself, so this is only for the device.
3. **Send** sends what's in the boxes straight away, so you can watch the device react. Double-clicking a line
   sends that line.
4. **Clock** (there too) sends the device MIDI clock: the set's tempo where it is, playing or stopped, so a Helix's
   delays and modulation follow the song (and have its tempo before it starts). On the Helix, switch on receiving
   MIDI clock (*Global Settings > MIDI/Tempo*). It's off to begin with, and kept in the set. No Start or Stop goes
   out with it, so nothing on the device gets started by it.

**A Helix or HX in its own words.** When the track's device (or the track's name) says it's a Helix or an HX, the
**What** box starts with three more choices, and the list shows them with the plain numbers beside them:

| What | You type | What goes out |
|---|---|---|
| **Preset** | The preset as the device shows it (*02B*), or its program number | A program change. Program 0 is preset 01A. A Helix, Helix LT or Rack, HX Effects and HX Stomp XL have four presets to a bank (01A to 32D: program 5 is 02B); an HX Stomp has three (01A to 42C: program 5 is 02C). A device set to show 000, 001... shows the program number itself. |
| **Snapshot** | 1 to 8 | Control 69 with the value 0 to 7: the snapshot of the preset that's on. |
| **Footswitch** | 1 to 5 | Control 49 to 53: a press on that footswitch (what it does is set on the device). A Helix's switches 7 to 11 are *Control change* 54 to 58. |

Hedron knows which kind it is from the device's name (*HX Stomp*, *HELIX*...). If the Helix hangs on a MIDI
interface, or no device is picked yet, it can't tell how many presets a bank has: the list then shows both names
(*02B on a Helix, 02C on an HX Stomp*) and you type the program number. **Program change**, **Control change** and
**Note** are always there too: the same things as plain numbers, for any device.

### The Timeline in Show mode: Helix changes and count-ins on the grid

The Timeline page has two modes, **Lights** and **Show** (**View: Lights | Show**, the switch at the right of the toolbar; the app remembers the last
one). Lights is the light show as before. Show puts the show's other lanes under the parts, on the same bars:

- **One lane per MIDI track** (*Helix Jan*, *Helix Rene*), with each change as a mark in the device's words:
  *Preset 02B*, *Snapshot 3*, *Footswitch 2* (or *Program 5*, *Control 69 = 2*, a note's name for other devices).
  Where marks are close the words get shorter (*02B*, *Snap 3*, *FS 2*) and go on a second row; a mark with only a
  dot under it has no room for its words: point at it, the tooltip says it whole.
- **Count-ins**: extra count-ins inside a song, before a break or after a stop. **Beeps** (a short beep, every beat
  the same, clear over the click) or the **Voice** (*one, two, three, four*, the voice files of the spoken count, up to eight).
  They play on the Cues output at the spoken cues' volume, in time with the tempo, also when the metronome is off or
  on count-in only.
- **Say**: a word or two said at a moment of a song (*Break*, *Chorus*, *Stop*), in the computer's voice like the
  songs' names (the file is made once, in the voice folder), on the Cues output.

| To | Do this |
|---|---|
| Add | With the Draw tool click the lane, or double-click it with any tool. A small editor opens there: a change starts as the one before it (type the next snapshot), a count-in as a bar's beats on the nearest bar. **Add**. |
| Hear it on the device | **Send** in the change's editor sends it straight away (as in the Changes list). |
| Change | Double-click the mark or the count-in, change the boxes, **Apply** (or **Delete**). |
| Move | Drag it; it snaps to the grid (Alt: free). The arrow keys move the picked ones a grid step. A change or count-in stays in its song. |
| Longer or shorter | Drag a count-in's right end: a beat at a time. |
| Take out | Click it and press Delete, use the Erase tool, or right-click it. |
| Pick several | Shift-click, or drag a box around them with the Select tool. |

**Audio lanes.** Under them, one lane per audio track (its name and what it is, e.g. *Track, Original song*), each
clip a block with its waveform and the file's name. Use them to put a song's sound where it belongs:

- **Move:** drag a clip; it snaps to the grid (Alt: freely, to the sample). The arrow keys move the picked clips a grid
  step, with Alt 10 ms. Shift-click or drag a box around clips to pick several (a song's stems move together).
- **Right-click a clip > Pick all of this song's audio:** every clip that starts in the song, on every track.
- **Right-click > Start at its first sound:** leaves out the silence before the clip's sound (it stays where it is, the
  file starts later in it), so the music starts where the clip starts: right after the count-in. With several clips
  of one song picked, *Start these at their first sound, by the same amount* cuts each by the same amount (the
  earliest sound among them), so the stems stay together; *Start each at its own first sound* cuts each by its own.
  A little room (10 ms) stays before the sound so its attack isn't cut.
- **Right-click > Replace the audio...:** another recording in place of this one, say the mix when the song was
  programmed to the demo. Pick the file: Hedron listens to both, finds where the new one matches the old one (eight
  second pieces all through the song, which must agree, so a chorus that comes again doesn't fool it) and whether it
  runs a little faster or slower, and puts it there at that speed. The lights, the click, the MIDI changes and
  everything else stay where they are; the clip keeps its volume and fades. The message says how alike they are. If
  they don't sound alike enough (another song, a very different arrangement), the new file starts where the clip
  starts: drag it into place, or use **Line up with click**. One step for Undo.
- **Right-click > Normal speed for the song's audio:** there when the song's clips play a hair slower or faster than
  they were recorded (99 % to 101 %, not exactly 100 %). In REAPER that's nearly always by accident: items that follow
  the beats get a new speed when a tempo marker is moved or changed, and the song then drifts from the click (a third
  of a second by the end of a 7-minute song at 99.92 %). It plays them at 100 % again, from where they start. The
  **Gig check** names such songs. Sounds played faster or slower on purpose (more than 1 %) are left alone.

**Taller tracks:** hold **Alt** and scroll, drag the bottom edge of a track in the column of names (double-click it: as
it was), or right-click the ruler > **Taller audio tracks**. All of them change together, and Hedron keeps it. When they
don't all fit, scroll over them.

**Waveform or spectrogram:** the **Spectrogram** tab in the frame above the timeline (**Pitches** when the window is narrow;
it's there while there are audio lanes). The waveform shows how loud the
sound is; the spectrogram shows *which pitches* sound when: low ones at the bottom, high ones at the top, the brighter
the louder. A kick is a streak at the bottom, a cymbal one at the top, so it's easier to see where a part starts. Press the
tab again to get the waveform back.

*The song's click doesn't match (the count-in ends and nothing plays for a while):* the file starts with silence.
Right-click its clip > **Start at its first sound** (or the song's settings > **Start at the first sound**). Moves and
cuts are steps for Undo too; the Erase tool and Delete leave audio alone.

Every one of these is a step for **Undo** (Z, the Undo button, Cmd/Ctrl+Z) and puts the star in the title until the
set is saved. The Set page's **Changes (n)** and the Changes list show the same changes: what you add in one shows in
the other. A track's offset (a Helix track sends 67 ms early) changes when the change goes out, not where it shows:
the lane shows it on the bar where it's written, as REAPER does.

### Gig check

**Check gig** reads everything a show needs and says in plain words what's wrong and how to fix it. The heading says
how it stands (*2 THINGS WON'T WORK IF YOU PLAY NOW*, or *ALL GOOD. READY TO PLAY.*). Then the list, **what's wrong
first**: red lines (marked **!**) are things that won't work, orange ones (**i**) are worth knowing, and what's fine
is folded into one line at the end (**What's fine**, *7 things are fine*: click it to show them). **Every line has its fix on the line** (a button: **Pick**, **Edit**, **Set up** or **Find**):

- audio files that are missing: **Find** (show Hedron the folder, it finds them by name)
- no audio interface, or not the one you chose: **Set up**, or **Pick** when you're playing somewhere
  else today
- a role that goes to an output this interface doesn't have (the wrong place): **Pick**
- a role that goes nowhere in this place: **Edit**
- no place picked yet: **Pick**
- a MIDI device that isn't connected (a Helix), or a track for a device that doesn't know its device yet: **Pick** chooses it right there
- the lights' device not picked or not answering: **Pick** (a MIDI-to-DMX box, the Open DMX cable, the DMX
  USB Pro, or Art-Net / sACN to everyone on the network)
- sample pads with MIDI notes but no input to listen to: **Pick**
- *Still loading the songs...* after opening a set: you can play already; when the line is gone, a jump to any song
  starts at once
- the buffer (256 or 512 samples is safe for a show; it's in Setup, step 1, More settings) and how busy the computer is
- the place plays a light rig the set doesn't have (the set's first rig plays): pick the rig on the Lights page, Patch
- looks of mine kept as made on another rig: Hedron's own version of them plays here (or they're dark); look at them
  before the gig

**The light show's health.** At the end of the list, the check reads the light show as a touring lighting designer would,
and says what will look amateur from the audience (or on the photos). These lines are only worth knowing: they never
stop PLAY. Each song's lines stand under its name, one line per thing, with its fix on the line. Hedron measures the
looks as they come out on the rig you play with (brightness, colours, which lights are lit), not by their names, over
the parts as they play on Hedron's track; songs left out tonight aren't judged.

- **Full on all the way**: most of the rig at full (85 % or more, or every light lit) for 85 % of the song or more.
  *Try dimmer verses*: fewer lights, or the front alone at half, so the choruses hit harder.
- **Too many colours**: more than three colours across the song's parts (white, warm white and amber don't count).
  *Pick one palette*: one or two colours that go together for the whole song.
- **Faces in hard colours**: the front lights red, blue, teal (green) or purple for most of the song (60 % or more,
  counting where they're at 30 % or brighter; a dim coloured wash doesn't light a face): the singer looks ill, on
  photos too. *Warm white or amber on the front lights in the verses*; keep the colour on
  the drums, bars and heads.
- **The same look everywhere**: a song whose parts all play one look (two looks with the same values count as one),
  or a set where most songs play only the same few looks: give the choruses, and each song, looks of their own.
- **Stretches with no part set**: the first part starts more than 10 seconds into the song, a stretch of 30 seconds
  or more has no part of the song's own, or the song has no light parts at all. Meanwhile the look before (the last
  song's) stays on: set a part there on the Timeline, or build the parts from markers again.
- **A lot of strobe**: more than 16 seconds, or in three places or more, counting its parts' looks and its hits on
  strobe pads. Keep it for one big moment: give the other parts a look that doesn't strobe, or take strobe hits out on
  the Timeline.

Don't want this advice (the show is meant to be all red, or full of strobe)? Untick **Light show advice** at the bottom left of the Gig check: these lines go, for this show. What won't work and the lines on the sound, the devices and the files
stay. Tick it again to see them.

If something won't work when you press PLAY, the check comes up first, on whatever page you are; **Play** (play anyway) starts the set and doesn't ask
again for the same things.

### Files and safety

- Hedron keeps a copy of the set every few minutes (`<set>.hedronset.autosave`, next to the set). If the computer goes
  down, opening the set offers that copy. The copy is written in the background, so nothing stutters while it's made.
- A set that was never saved (a new one, or one just opened from REAPER) is kept too: after a crash Hedron offers it
  at the next start.
- **Save as** makes a set folder with a copy of every file the set plays (*Save as: the whole set in one folder*
  above). The copying never holds up the window, the sound or the lights; stopped or failed, it leaves nothing behind
  and the open set is as it was. Each file is copied under a temporary name and named only when all are there, and
  the set file is written last.
- Closing Hedron with unsaved changes asks first. While the set is playing it asks before it stops anything, and
  so does opening another set or a new one (Cmd/Ctrl+N, a set dropped on the window).
  The star behind the set's name means unsaved changes; undo everything back to the saved state and it goes.
  Playing never sets it (where the lights' parts start is learned as their notes go by; that is saved with the
  next save, and isn't a change to ask about).
- If the interface is unplugged or not switched on yet, Hedron plays on the computer's own output for the moment (the
  set keeps running, so the lights and the MIDI stay in time), Check gig turns red and says so, and Hedron goes back
  to your interface by itself when it's there again.
- With no audio interface at all (none connected, or one that stopped answering), the sound stops and Stage mode (in a banner across the top: **NO SOUND**), the Set page and the Gig check say so, but the lights keep running: the looks, the
  pads and the master work as they do while the set is stopped. When the interface is back, the sound and the set's
  clock take over again.
- **Light timing** below zero works as in REAPER: the lights lead the sound by that much.
- The lights line up with what you hear whichever way they're connected: with the Open DMX cable, the DMX USB Pro, a
  MIDI device, Art-Net or sACN
  Hedron holds the lights back by the time the sound needs to get out of the interface (in the app only).
- A track with a missing file is red on the Set page, with **Find** above the table.
- Recordings (REC) go to their own folder (`~/Music/Hedron recordings` unless you pick another), never into the set's
  folder; the drum stems from a take are on muted tracks and travel with the set when it is saved as a folder.
- The interface, the output names and the places are kept on the computer, not in the set: the same set file plays on
  the rehearsal laptop and on the concert interface, each in its own place. Which rig a place plays is kept with the
  place; the rigs themselves are in the set.

### Back to REAPER: Save as a REAPER project

**File > Save as REAPER project...** on the Set page (also in the menu bar's **File** menu) writes the open set as a REAPER project
(`.RPP`) that REAPER opens and plays like your own projects. The set itself isn't changed.

1. **Outputs as in**: the place whose outputs the tracks get (the one in use, unless you pick another). Each track
   goes to its role's outputs there, as hardware outputs in REAPER: on *Rehearsal X32* the click to output 3, the cues
   to 4, the backing track and the samples to 5/6, none of them through REAPER's master. A track with **Own
   outputs** keeps its own. The original song has no output at rehearsals and gigs: in REAPER it goes nowhere either
   (no master send, no hardware output; pick a place that plays it, as *Home* does, to hear it).
2. The list under it says what doesn't go over, or differently (below). If the spoken cues' voice files aren't all
   made yet, Hedron makes them now; the line under the list says how many are still to come.
3. **Save** asks where: next to the set, as *<set> (from Hedron).RPP* (never over the REAPER
   project the set came from). Then **What came over to REAPER** lists it all, with what to do in REAPER;
   **Show** shows the file.

What goes over: the songs as regions (with their colours) and the part markers; the tempo map with every tempo change,
ramp and time signature (a song that starts its bars anew gets a time signature marker that allows a partial measure
before it); every audio track with its files (where each starts, the part of the file, length, speed, volume, fades,
loop, mute; paths relative to the project's folder where the files are inside it), volume, pan and mute; the MIDI
tracks for your devices with every change to the tick, their play offset (-0.067 s) and, for a set from REAPER,
REAPER's MIDI output and channel; the Hedron track with the **Hedron plugin** holding the light show (exactly as
REAPER stores the plugin's state) and its notes. **Wait for PLAY** becomes a stop marker (`!1016`, REAPER's
*Transport: Stop*) a beat before the next song begins (or where the song's sound ends, if that is later); a song
that goes on into the next one gets none, and the set's end gets one. Hedron's **metronome** becomes REAPER's own
click (click-source items on the track *Metronome (Hedron)*, on the click's output, every beat or only the count-ins,
the one higher only with **Accent on the one**). The **spoken cues and count-ins** become sounds on a *Cues* track
where Hedron plays them (a counted number its vowel on the beat); their files, and the beep, are copied into a folder
*<project> cues* next to the project.

What doesn't: the **sample pads** (REAPER has none; their files are on a muted track at the end, to have them),
**Not tonight** (the song is in the project and plays), the metronome's in-between clicks and its own sound (REAPER's
click is a beep at the same pitches), the place's interface, the foot switch and Stage mode. A MIDI track that never
was in REAPER has no MIDI output there yet: pick it on the track in REAPER (the report says which).

A clip made faster or slower in REAPER (a guide or a click stretched to fit the grid) keeps its pitch in Hedron too, as
long as REAPER's *Preserve pitch when changing rate* is on for it.

Opening that project with **Open your REAPER set...** gives the set back: the songs, the tracks and their roles (from
their names), the MIDI, the light show, which songs wait and which go on (a project with Hedron's stop markers: a
song without one before the next song goes on into it).

---

## 2. The window: app and plugin

The app and the plugin have the same window: the pages along the bottom (the F keys switch them), a header along the
top, the transport under the page. The plugin leaves out what REAPER does itself:

| In the app | In the plugin (REAPER) |
|---|---|
| **F1 Set** | (none: the REAPER project is the set; songs are REAPER's regions) |
| **F5 Mixer** | (none) |
| **Check gig** in the header | (none) |
| The tempo follows the set | The tempo follows REAPER: **Tempo** on the Lights page's **MIDI** section says *Follow the host (DAW)* |
| Stage mode drives the app's own player | Stage mode drives REAPER (through its OSC port, see [Stage mode in REAPER](#stage-mode-in-reaper)) and takes the whole screen |
| **File > Light show alone** | **Save** / **Load** on the Lights page's strip (REAPER also saves the show in the project by itself) |

The plugin's window can be made bigger or smaller by its corner; it opens as big as it was last time.

**The header** (app) is always there:

| Control | What it does |
|---|---|
| **Check gig** | Reads everything a show needs and says what's wrong (see [Gig check](#gig-check)). |
| **Stage mode** | Big buttons for the gig (F12). |
| **Lights** | How bright the lights are, all together. Not the sound. The small square next to it is green when the lights' output is there. |
| **Blackout** | Everything dark, right now. |

Where the lights' data goes is set under **Lights out** on the Lights page: an Enttec Open
DMX cable, an *Enttec DMX USB Pro*, *Art-Net* or *sACN* over the network (a venue's lights, see [A venue's own
lights](#rigs-other-lights-at-another-place)), a MIDI-to-DMX box (in REAPER: *MIDI out of plugin*, through the track's MIDI
output), or Off. Point at the small square in the header, or at the **Lights out** box, for the state and details.

The **F keys** switch between the pages.

**Help:** this manual is built into Hedron, on the **Help** page (F6, or Cmd/Ctrl+6 in the app), with the contents
on the left. The **Explain** button in the fixture type sheet on Patch and the help button on Calibrate's Heads tab
open it at the right section.

**Easier to read:** in the **Plain** theme the **Manual** frame on the Help page has three tabs. **Smaller** and **Bigger**
make the manual's letters smaller or bigger (up to twice as big). **Light page** makes it dark letters on a light page,
which most people read more easily, above all in a bright room. To make the whole app bigger, use **Size** on the Settings
page (the same as *View > UI size*). And the two themes: *Plain* is the one that's easier to read.

**Updates:** when there's internet, Hedron looks for a new version when it opens. On the Help page, under the contents,
**Updates** shows the version and what the check found; **Update** in the header says so too. If there is a new one,
press **Update**: Hedron downloads it and puts it in place of the one you have (on Windows, when the plugin's folder
needs it, after you allow it). Then **Restart** starts the app again as the new version (it asks to save first, as
on any quit); in REAPER, restart REAPER. **Check** looks again by hand. Builds older than 45 can't update themselves:
they say **Get**, which opens the download page in the browser; install build 45 or newer from there once, as you
did the first time.

**Source code and builds:** Hedron is free software (GNU AGPLv3); its source code is at
https://github.com/baendrmedia/hedron, free to build yourself. The ready-made builds on the download page (https://baendr.gumroad.com/l/wzhslk) are
what supports the project. **About Hedron** (Mac: the Hedron menu; Windows: File) shows the build, the licence and where
the source is, in a sheet over the page (OK or Esc closes it).

**Two themes.** The first time the app starts it asks which one you'd like. After that, change it on the **Settings**
page (F7) or with **View > Theme**. The choice is saved on the computer, not in the show. Both themes have the same
layout and the same colours for the same things.

- **Terminal** is an old computer's picture tube: the letters are pixels, with scan lines and a glow. Its parts can be
  adjusted on the Settings page. **Type**: *Colour* (white text, colour shows meaning) or *Monochrome* (one phosphor, a few
  brightness levels). **Pixels**: how big the tube's pixels are, so many of the screen's across one (*Auto*: 2 on an
  ordinary screen, 3 on a Retina screen; or 2x to 6x yourself). **Brightness** dims the whole picture, **Contrast** lifts the dark screen. **Tube simulation** switches
  the picture-tube effects on and off together, and under it **Scanlines**, **Grille** (the upright colour stripes, colour
  monitors only), **Softness**, **Glow**, **Glow size** and **Flicker** each have a slider.
- **Plain** has smooth letters and shapes and no effects at all: for daylight rehearsal rooms, outdoor gigs, or if you'd
  rather not have the effects. It has other letters too, bigger and clearer ones (Fira Sans): it's the one that's easier
  to read.

The Settings page also has **Size** (how big everything is, the same as *View > UI size*) and the accent colour: the
**Colour** pane (in Terminal with *Monochrome*, the **Phosphor** pane) has 13 colours and **Custom**, which shows **Hue**
and **Strength** sliders. A **Preview** shows what the settings do, and **Reset** puts the page back as it came. (The
old *Glass* theme is gone: a computer that had it opens in Plain.) Stage mode never has scanlines or glow, in either
theme: it's read from a distance. The theme button in the header (the round, half-filled sign) switches between the two, in the app
and in the plugin.

**Lighter drawing** (Settings page, in both themes) is for slow computers, such as an older laptop: Hedron then draws
fewer pictures a second (30 instead of 60 while the song plays or you work, the visualizer 15, fewer still while
nothing changes), Terminal
has no glow and no flicker and draws the visualizer's 3D view with fewer pixels, and the Hedron sign in the header stands
still. Everything works the same, and the music and the lights are not affected at all: only the screen moves a little
less smoothly.
- **Auto** (as it comes): Hedron watches how fast it can draw. When the computer can't keep up for a while, it turns
  Lighter drawing on by itself, and the first time it does, it says so in a short note (never while a song
  plays). Pointing at **Auto** says whether it's *on now* or *off now*. It looks again each time Hedron starts.
- **On**: always lighter. Pick this on a computer you know is slow, or to save battery.
- **Off**: always everything, as smoothly as the screen allows, even if the computer struggles.

**What the colours say**, in both themes:
- the accent colour (amber to start with): names, numbers, what something is set to; the labels and headings are dimmer. The song the set is in, and
  the time, are the brightest and have a marker (a small triangle).
- cyan: playing (PLAY while the set plays, the playhead, the song that plays).
- red with a warning sign: something is wrong (Check gig lists all of it). A red **Muted** button is just a mute,
  as on a mixing desk.
- a dashed frame: a button you can't use just now.
- device marks: a filled dot is fine, a ring is off, a triangle is a problem.

---

## 3. Show tab: songs, parts, looks and flashes

The Show page is where the light show is made and played by hand: the songs and their parts, the library of looks,
and the flash pads. It has three columns:

- **Left:** the **Setlist** (**Edit** takes you to the Set page, where songs are made and moved) and, under it, the
  **Parts of** the selected song.
- **Middle:** the **Visualizer**, with the **Flash pads** under it.
- **Right:** a frame with three tabs: **Song** (the song's name and colours; the selected part's name and fades),
  **Channels** (the channels of the lights you picked in the visualizer) and **Library** (the looks).

### Setlist and parts

- **Getting started**: while a song has no parts, the parts area shows the steps from nothing to a show (your lights,
  a song, its parts, flashes, real lights), ticked off as you do them. Click a step to go to its page; **Hide** puts
  the steps away for good.
- **Setlist** (top left): the songs. In the app these are the set's songs; you add, remove and move them on the Set
  page (**Edit** takes you there). A song that is in the light show but isn't one of the set's songs is marked *not set*.
- **In REAPER** a song **is a region**: the setlist follows the project's regions. Each
  song is matched to its region once: the same name, else a name that starts the other ("Whispers" and "Whispers in
  the Void"), else the region in the same place in the set; matching renames nothing. A region with no song shows up as
  a new song (at the end of the list); renaming a region afterwards renames its song, and renaming a song here renames
  its region. The songs' order is REAPER's: move a region in REAPER to move its song. **Right-click a song** to
  **Rename...** it (its region too) or **Delete song...** (asked first; its region goes too, REAPER's undo brings it
  back, the audio and MIDI stay).
- **Add** (top of the setlist, REAPER only; *Edit* in the app): select the song's audio in REAPER first (or put REAPER's cursor in it). Hedron asks for the
  name (the file's, to start with) and the **count-in**: the region starts that many bars before the bar the audio
  starts in (none, 1, 2 or 4 bars; **2** unless you pick another, and your pick is remembered). Then the region is
  there and the song is in the setlist. If the audio starts too early in the project for the whole count-in, Hedron
  says so: move the audio later and drag the region's start back. Without audio, or when REAPER isn't answering, it says
  how, and can add an empty song anyway.
- **Colours** (on the **Song** tab, under the song's name): the song's colour palette, see below.
- **Parts of** (left, below the setlist): the parts of the selected song, each with the look it plays. Click a part to
  go there (the lights show it), double-click it to rename it. **Add** puts the look that is on in as a new part, after
  the part that was on (pick looks in the **Library**). Right-click a part for **Rename**, **Fades**, **Move up**, **Move
  down** and **Delete**. Under the list, the part's fades in words (*In 1 bar  Out none  Ramp none*); click them to open
  the **Song** tab.
- **In, Out, Ramp** (the **Song** tab, under the part's name): how the selected part comes in and goes out, for every time it
  comes in the song. Fades in beats and bars follow the tempo.
    - **Fade in**: *Look's own* (the look's own fade, shown in brackets; the way parts always worked), *Cut*, *1/2
      beat*, *1 beat*, *1 bar*, *2 bars*, *4 bars*, or a time in milliseconds. So one look can come up softly over two
      bars in the intro and cut in on the chorus.
    - **Out**: the lights fade to black over that long **before the next part starts** (a verse that dies away
      before the chorus hits). This needs to know when the next part comes: it works while the song plays with its
      parts on the Timeline, not when you step through the parts by hand.
    - **Ramp**: the part's brightness goes from one level to another over the part: a **build-up** (*30-100%*, or
      *0-100%* from black), a fade down (*100-30%*), or a steady *50%*. Over the part as it lies in the song; stepped to by hand, it takes
      8 bars.
    - These only change the look's brightness: flash pads still hit at full on top.
- **Move in black**: when a light is dark as a fade starts (its dimmer at 0, or all its colours for a light without
  one), it takes the new look's colour, gobo and position at once and only its brightness fades up. So a light never
  comes up from black in the old colour smearing into the new one, and a moving head is already where it should point
  before it lights. Lights that are on crossfade as before.
- **The part keys** in the transport (the left and right arrow keys, the part before and the next part) step through the
  parts by hand (also MIDI CC 20 and 21, for a foot switch).

### Song colours (a palette per song)

A lighting designer gives each song one colour identity (a red song, a deep blue one) instead of a new colour on every
part. In Hedron that's the song's **colours**: a **main** colour, an **accent** for the loud parts and the hits, and a
**neutral** white (warm or cold). Pick them on the Show page (**Song** tab, **Colours**, under the song's name) or in the app's **Settings...** sheet (*Colours*):

| Palette | Main | Accent | Neutral |
|---|---|---|---|
| Crimson & amber | crimson | amber | warm white |
| Deep blue & cyan | deep blue | cyan | cold white |
| Teal & amber | teal | amber | warm white |
| Purple & magenta | purple | magenta | warm white |
| Cold white & blue | cold white | blue | white |
| Warm rock | amber | red | warm white |
| Monochrome red | red | deep orange-red | warm white |
| UV & magenta | UV | magenta | cold white |
| Red & blue | red | blue | warm white |
| Orange & teal | orange | teal | warm white |
| Purple & orange | purple | orange | warm white |

**Make your own...** at the end of the list gives the song a palette of its own: pick its main, accent and neutral
colour on the colour field, or type them as `#RRGGBB`, and press **Done** (or click away). The list then says *Own
palette*; *Change your own...* changes it.

What follows the song's colours:

- **Parts from markers** (Timeline page) lights the song in them: a part whose marker names no colour gets the main
  colour when it's calm (energy 1-3, dim at 1-2) and the main colour with the accent when it's loud (4-5). A marker
  that names a colour (`Bridge 3 blue`) still gets that colour. The markers can set the palette too: `palette deep
  blue` in any marker, or a colour word on the song's first part (`Intro 1 red`: Crimson & amber) when the song has
  none yet. *Another look* keeps to the song's colours as well.
- **Every look** plays in the colours of the song that's on. Factory looks that are about something else than their
  colour know where the song's colours go: *Lightning*, *Heartbeat*, *Spot drummer* and *Dark intro* in its main
  colour, *Silhouette* and *Heads on drummer* in its neutral. Every other look (looks named for a colour, **My
  looks**, a band's own looks from an older show) is turned by what's on its lights: its main colour (where most of its
  light is) becomes the song's main, a clearly different colour its accent, at the brightness each light had; white,
  dark, position, gobo and strobe stay as they are. Colour wheels go to their nearest slot. The look itself isn't
  changed: it's only played that way in the song.
- **A part that needs its look's own colours** (the one red song moment in a blue song): right-click the part on the
  Timeline (Lights) and tick **Keep the look's own colours (not the song's)**. Every time that part comes in the song it plays its look
  as it is; the block says *(own colours)*.
- **Flash pads**: **Colour hit** hits in the song's main colour and **Accent hit** in its accent (factory pads 18 and
  19); the bump pads (*Kick*, *Snare*, *Big hit*...) hit in the colour of the part's look, so they follow too.

A song **without** colours (*Own colours*) plays every look as it is: shows from before December 2026 look exactly as
they did until you pick a palette. Hedron makes the looks for each palette once, when the songs' colours (or the
lights) change, not while it plays; going to another song fades over to its colours like a new look.

### Library (looks)

The **Library** tab (right-hand frame) shows the looks. Three buttons at the top switch pages:

- **Starter**: 16 factory looks that make a whole show on any rig, in the order a set uses them, with plain names:
  *Dark intro*, *Silhouette*, *Calm blue*, *Calm purple*, *Verse blue*, *Verse red*, *Two colours*, *Breathing*,
  *Build-up*, *Chorus red*, *Chorus hit*, *Chase*, *Big chorus*, *Strobe peak*, *Blinder* and *Blackout*. Point at
  one to see what it's for. The library opens here until you have looks of your own. They're factory looks (the
  corner says which one, *G16* for Dark intro), so a song that uses one plays it from the factory bank.
- **Factory**: the 128 looks that come with Hedron. They're **locked**, because Hedron builds them for your lights
  (see *Factory looks follow your rig* below): you can use them, but not change them.
- **My looks** (*Mine* in a narrow window): 128 slots of your own. Hedron never overwrites them.

Banks A to H (the lettered buttons) hold 16 looks each.

**Each look shows what it does.** A look's button is a little picture of your own rig: every light where it stands
in the visualizer, lit in the colour and brightness the look gives it, with its beam; the lights it leaves dark are
grey outlines. A look that moves (a chase, a pulse, a strobe, heads that sweep) has a small wave in the corner and
shows its average: a chase lights every light it runs through a little, and a head that sweeps shows the range it
sweeps. The pictures follow your patch and look: add a light or move one and they're drawn again. Point at a look
for its place and the MIDI note that picks it (on a big window the corner shows it too).

**Looks that light nothing here are dimmed**, marked *lights nothing*, and say why when you point at them: "Lights
nothing here: no moving heads" (a look written for lights your rig doesn't have), or "Lights nothing on this rig" (a
look of yours made for other lights). The line under the library says how many there are on the page. A blackout is meant to be dark and isn't marked. Factory
looks are rarely marked: Hedron fills a factory look that would be dark with one for your lights (see below).

**The Mood box** (*All*, *Calm*, *Colour*, *Hits*, *Strobe*) dims the looks on the page that aren't like
that, so the calm or the strobing ones stand out. The looks stay in their slots (each slot is a MIDI note). *Calm*: dim
and still; *Colour*: one colour at a calm to middle level, or two colours; *Hits*: bright, or moving with the beat;
*Strobe*: looks that strobe (use them once a song).

- Click a look to put it on (the lights show it). Right-click a look for **Add as a part** (the look as a new part of the
  song, after the part that is on), **Edit...**, **Copy to My looks**, **Copy**, **Paste**, **Duplicate to the next place** and
  **Clear**.
- **Edit** (above the frame, while the Library tab is open), or right-click > **Edit...**, opens the look that is on: its
  **Name**, **Fade in**, **Copy**, **Paste** and **Clear**, **Keep exactly as made** (see below), and, for a locked factory
  look, **Copy to My looks**. The name and the fade can only be changed for a look you can change (a locked factory look
  shows what it is).
- **To change a factory look**, press **Copy to My looks** (in the Edit sheet, or right-click it). The copy opens in My
  looks, ready to change, and the factory look stays as it was.
- An empty My looks slot: click it, pick lights in the visualizer and set their channels in the **Channels** tab, and it
  becomes a look. Give it a name (**Edit**).
- To use a look in a song, put it on and press **Add** under the parts (or **Add as a part** in its menu). To use it on a
  flash pad, put it on and right-click the pad > **Use the look that is on**. My looks work everywhere a look does.
- **Fade in** (in the Edit sheet): how long the change into this look takes, in milliseconds or as a note value that
  follows the tempo. A song's part can have a fade of its own instead (see **In, Out, Ramp** above).
- **Edit factory looks** (a switch in the Edit sheet) unlocks the factory looks, if you really want to change one there.
  A factory look you change this way stays exactly as you made it and no longer follows your rig (see below).

**Factory looks follow your rig.** The factory looks and flash pads aren't stored as fixed channel values but as what
they're meant to do: "front lights red, left side", "heads sway on the drummer", "chase across the stage". Hedron
builds them for the lights you've patched, and builds them again whenever you change the patch. So they work with
different lights too:

- Lights without a dimmer get the brightness through their colours (and their effects: a breathe or a chase runs on
  the colour).
- Moving heads with a colour wheel get the closest slot (set in the fixture type's wheel, otherwise white).
- Chases run across the stage from left to right, whatever order the lights were patched in.
- A role nobody has falls back to the nearest one: no bars → the front lights; no light behind the drummer → the
  centre or front lights. Only the moving-head moves need moving heads.
- **Looks made for what you have.** A factory look that would light nothing on your rig (one that's only for moving
  heads, on a rig without heads), or that comes out exactly like another look, gets its slot filled with something
  your lights can do: first the same look on the lights that stand in for the heads (bars, else the front pars:
  "Heads flicker 1/16" becomes "Bars flicker 1/16"), else a new look made for your lights (colours, movement and which
  lights, different from every look in the library, like "Teal/blue front+bars strobe"). A slot a song or pad uses
  keeps its look unless it would be dark. Looks whose names are about lights you don't have ("Sweep red", "Ignition
  orange") get a name for what they do here ("Red glow", "Orange drums"). Pads for moving heads move to the stand-in
  lights too ("Heads hit" becomes "Front hit"). A full rig keeps the library exactly as it is, and when lights you
  didn't have are patched, the looks and pads for them come back.

Each light's **Role** (Lights > Patch) says what the looks use it as. *Auto* works it out from the type and the place on
stage, which is right most of the time.

**My looks follow the rig too.** When you make or change one of My looks, Hedron reads what it does, light by light:
the colour (exactly the one you set), how bright, the other channels (strobe, program, gobo, prism, where the heads
point) and the effects (a chase that runs across the stage is kept as a chase across the stage). Then it builds the
look again from what it read and compares the two:

- **Follows the rig** (the line under the look's name): it comes out the same, so Hedron can build it for other
  lights too: another place's rig, a light you moved or added. On the lights you made it on nothing changes.
- Two lights of the same kind on the same side set differently are fine: the one that differs gets a step of its own,
  under its name (or one of your groups gets it, when the group's lights all do the same; see *Groups* under the
  Patch section).
- **Made for this rig:** and why, for example *Bar L has channels only that light knows* (a pixel bar's second
  segment) or *Par 2 shares its name with another light*: Hedron can't say that for other lights, so the look stays
  exactly as you made it, for this rig. On another rig Hedron plays the closest version it could read.
- **Keep exactly as made** (under the line): tick it for a look that must stay exactly as it is on this rig. Hedron
  never builds it again here, not even when you move a light. On another rig Hedron plays its own version of it (the
  line says *Made for Our rig: Hedron's own version here*), or it stays dark there when Hedron found nothing in it
  for those lights.
- Change a look again and it's read again (the tick stays). A set from before this is read once when it's opened.

What carries over to other lights, and what doesn't:

- An exact colour is sent as the same numbers, but another light may show it a little differently (other LEDs,
  another white). A light with a colour wheel takes the closest colour it has.
- Gobos, prisms and channels Hedron doesn't know only go to the same kind of moving head; other heads stay open
  (no gobo, no prism).
- Where the heads point comes over as it is: heads in another room need their own calibrating (Lights > Calibrate).
  Heads standing where they were aimed for a [head position](#head-positions) are read as that position, and land
  where the other rig's heads were aimed for it.
- Lights the other rig doesn't have: the nearest ones it has (no bars: the front lights; a look only for moving
  heads goes to the lights that stand in for them, as with the factory looks), but never over lights the look
  already lights itself (front red, bars blue, no bars: the front stays red; front off, bars blue: the front goes
  blue).

**Editing a look:** click lights in the visualizer (Shift-click adds more, or draw a box around several), then set their channels in the
**Channels** tab. The colour swatches set a colour in one click; *Full* and *Off* set the picked lights' brightness (the dimmer, or for a light without one its colours: Full is full white, Off dark); *Effect* makes a channel
move with the tempo (pulse, chase, strobe...; *Fade, then off* fades out over the first half of each cycle and stays
dark for the second: a moving head lit going one way and dark coming back, like a **Heads dive** pad: the heads swing from up to over the audience every 2 beats, fading out on the way down, dark on the way up). *Spread* staggers an effect across the selected lights, which turns
it into a chase.

### Flash pads

There are **48 flash pads**, under the visualizer, **8 at a time**. The page buttons (1-8 ... 41-48; in a narrow window two arrows with the page
between them) switch pages. A page button lights when a pad on that page is on, so a flash from MIDI on another page is never invisible.

- **Hold** a pad to flash it.
- **Right-click** a pad for:
    - **Use the look that is on**: the pad flashes the look that is on now (pick it in the Library). A new pad takes the
      picked lights, or all of them.
    - **Use the picked lights / Use all lights**: which lights the flash takes over. **Pick its lights** picks them in the
      visualizer.
    - **Latch**: press on, press again off, instead of only while held.
    - **Bump**: only the brightness goes up; the lights keep the colours of the look that's on. Good for drum hits.
      A light with a dimmer only gets brighter in whatever colour it has (a dark light stays dark). Lights without a
      dimmer channel (cheap RGB pars) get their colour pushed up to full instead, and so that the hit shows on them too:
      one that's dark flashes in the pad's own look (white for the drum pads), one that's already at full flashes
      halfway toward the pad's colour (a whiter hit).
    - **Until the next downbeat**: a hit drawn or recorded on the Timeline lasts until the 1 of the next bar, however
      short you draw it. The factory pad **Blackout to the 1** works this way: hit it on the last beat before a break and
      the stage stays black until the next bar starts. The blackout pads leave where the moving heads point alone,
      so they don't swing in the dark.
    - **Set up...** opens the pad's sheet: its **Name**, its **Look**, **Fade in** and **Fade out** (after you let go the
      flash fades out over some beats instead of cutting off), **Latch**, **Bump**, **To the downbeat**, and **Takes**:
      everything (default), or only part of the lights' channels, so pads can be layered on the moving heads: **only where
      the heads point** (pan/tilt), **colour, brightness and gobo but not where they point**, or **only gobo and prism**. Hold
      *Heads cross* + *Heads red* + *Gobo star* together and you get red stars crossing
      above the drummer. A pad further right wins where two pads take the same channel.
    - **Clear**.
- A pad's name has a short tag at its right: **L** (latch), **B** (bump), **P**, **C** or **G** (it takes only part of the lights' channels), **F** (fades), **D** (until the next downbeat).
- **The factory pads**, page 1 (pads 1-8): **Kick**, **Snare**, **Big hit** (bumps: they hit in the colour of the part's
  look), **Big hit fade**, **Swell**, **Bars hit**, **Blackout to the 1**, **Blackout**. Page 2: the soft hits (left,
  right, front, back), the heads' pads and *White front*; page 3: *White back*, **Colour hit** and **Accent hit** (the
  song's main and accent colour; red and blue in a song without colours), the orange, purple and teal hits, then
  **Blinder** and **Strobe 1/16** last. (Until December 2026 page 1 started with Blinder and Strobe and the Kick was pad 3: flash notes
  written for that order hit other pads in a show that has the new one. A show keeps the pads it has.)
- Each pad shows its number on the page and, when you point at it, its MIDI note (pad 1 = C7 = note 96, unless Lights > MIDI moves the first pad note: start
  it at G#5 = note 80 and all 48 pads have a note) and what it's set to.

---

## 4. Timeline tab: the song as lights

The **Timeline** page (F3; in the plugin the F2 tab) shows the song the way the lights see it: its parts and every flash, on
the song's bars. It works the same in the app and in REAPER:

- **In the app** the parts and flashes are the set's own, and the cursor, the markers, the time selection and Undo
  are the app's. Where this chapter says *REAPER's cursor* or *REAPER's markers*, read the app's.
- **In REAPER** the timeline reads and writes the MIDI items on the Hedron track (the part and flash notes), and the
  cursor, markers, time selection and Undo are REAPER's.

In the app the page also has a **Show** mode for the MIDI changes, count-ins and audio clips: see
[The Timeline in Show mode](#the-timeline-in-show-mode-helix-changes-and-count-ins-on-the-grid).

- **Ruler:** the bars, the songs (top; in REAPER the regions) and the part markers. Zoomed in far enough, the beats of
  each bar show between the bar numbers as **2**, **3**, **4** (as REAPER's ruler), a little dimmer, so you see where
  the quarter notes are.
- **Parts:** each part as a block from its note to the next one, named like on the Show page and coloured by its look.
  The part that's playing has an orange frame.
- **One row per flash pad**, with every flash note as a bar, grouped by the lights they hit: a header per group
  (named after your lights without the side, so *Drum L* and *Drum R* make *Drum*), pads on three or more groups under
  *All lights*. Pads that only change the brightness ("bright") take the colour of the part they're in. Muted notes
  are drawn as outlines. Hover over anything for its name and bar.

**The toolbar** (one row): the tools as icons (select, draw, paint, erase; hover for their keys), the arrow next to
Paint while it's the tool (what it lays down), the paint pattern (also in the frame, while Paint is picked), **Link** (on
unless you switch it off), **Mark** (its right-click: **Record** the pads, and Record's options), the red *Recording*
button while a take runs, the **Song** menu (*Parts from markers*), and at the right **View: Lights | Show** and the eye sign for the visualizer. Left of the ruler: the bar the playhead is in, **Follow** and the
**Grid**; above the pad names: which **Pads** have rows. Messages show for a few seconds at the bottom of the timeline.

It follows REAPER's playhead (**Follow**; scrolling or dragging while it plays turns that off until the next time you
press play). Getting around:

| | |
|---|---|
| **Middle mouse button** | grab the timeline and move it, sideways and up/down (the hand) |
| **Scroll** | the pad rows up and down (sideways when they all fit) |
| **Shift + scroll** / trackpad sideways | along the song |
| **Cmd/Ctrl + scroll**, pinch | zoom in and out along the song |
| **Alt + scroll** | taller or shorter pad rows (Show mode: audio tracks) |
| **Grid** | the grid size (1 bar to 1/32, triplets, or *Adaptive*, which gets finer as you zoom in) |
| **F** | fit the song under the playhead |
| **I** / **O** | in and out: REAPER's time selection starts / ends at the playhead (the edit cursor when stopped), on the grid |
| **H** | Flashes from the drums again with the last settings, on the time selection if there is one |
| **Esc** | let go of the picked hits or parts; with nothing picked, clear the time selection |
| **Right-click the ruler** | whole song, zoom, row height, follow |
| **Pads** | every pad, only the ones the set uses, or one group of lights |

A **click** moves REAPER's cursor there, snapped to the grid (hold Alt for no snapping). While REAPER is stopped the
lights also switch to the part you clicked, so you can see it.

The **eye sign** at the top right of the toolbar shows the visualizer next to the timeline, all
the way down (drag the gap between it and the timeline to share the room; its frame has **Window** and **Hide**), or not at all.
**Window** puts it in a window of its own, for a second screen or a projector: it stays open on every page and in Stage
mode, and closing it (or the eye) brings it back next to the timeline. Hedron remembers both, and where the window was.

**Writing the lights.** The hits are the flash notes in the song's MIDI item on the Hedron track; the timeline changes
them for you. Pick a tool (the key in brackets also works):

| Tool | |
|---|---|
| **Select** (S) | click a hit, or drag a box around hits; drag them to move (to another pad too). Cmd/Ctrl while dragging copies. |
| **Draw** (D) | click adds a hit one grid step long; drag right to make it longer. Drag a hit to move it, its end to change its length. |
| **Paint** (B) | drag along a row: a hit on every grid step (half a step long, so they flash instead of melting into one). |
| **Erase** (E) | click or drag over hits to take them out. |

In every tool **right-click erases** and **Alt** turns snapping off. A hit on a pad whose look moves (a pulse,
chase, strobe, a head dive) opens a menu on right-click instead: **Speed** plays that hit's effects slower or faster
(1/4x, 1/2x, 2/3x, normal, 1.5x, 2x, 4x, each shown with the note value the effect becomes, e.g. "2x faster (1/32)")
and **Delete**; with several hits picked, it changes all of them. Dragging with the right button still erases. A hit with
its own speed shows it ("2x") on the hit. A part's menu (double-click or right-click it) has **Speed (this time only)**
the same way, for that one part change. The speed is kept in the note's velocity (1-6 are the speeds, everything else
plays normally), so it stays with the note when it's moved or copied, also in REAPER. Holding a pad's name keeps the pad on for as long as you hold it (a preview, also while REAPER plays), and a new hit
fires its pad, so you see it in the visualizer (while REAPER is stopped). A hit's length is how long a pad stays on; a
latching pad switches on and off with each hit.

With hits selected, a small bar shows above them: **Cut**, **Copy**, **Repeat** (the selection again right after
itself, in whole bars) and **To repeats**. **V** pastes what you copied at REAPER's cursor (click the ruler to put it). Hits have to be inside a song's MIDI item; ones outside are
left out (the timeline says how many).

**Undo:** one Undo for both. **Cmd/Ctrl+Z** anywhere in REAPER (or *Edit > Undo*) takes back the newest change in the
project, whether it was made in the timeline or in REAPER, and **Cmd/Ctrl+Shift+Z** redoes. In the timeline, Z and Y
do the same. (REAPER keeps no undo steps of its own for what a plugin changes, so Hedron keeps them and
catches REAPER's Undo when its change is the newest.) REAPER's undo history window doesn't list the timeline's
changes. The project is marked as changed after every edit, so REAPER asks to save.

**A starter light show (Hedron finds the parts).** **Song > Make a starter light show** (or the tick in a new song's
sheet) does the marking for you. Hedron listens to the song on its bars: where the music changes (how loud it is, how
it sounds, its chords, how busy the drums are), on four-bar phrases from its first sound, and which sections come back.
Then it names them by where they are, whether they come back and how loud they are:

- the loudest part that comes back is the **Chorus**, a quieter one that comes back the **Verse**;
- a quiet start is the **Intro**, a quiet end (or where the drums stop for good) the **Outro**;
- a quiet stretch in between is a **Break**, one that swells into a louder part a **Build**; the rest are a **Riff**
  (early in the song), a **Bridge**, or a **Peak** (as loud as the song gets);
- where the sound stops before the song's end: **End dark**, the lights go out.

Each gets a marker with an energy (*Intro 2*, *Verse 3*, *Chorus 4*) and the parts are made from them as with **Parts
from markers** below, so they're **quiet by default**: a chorus is a 4, and a 5 (the whole rig, maybe the song's one
strobe) only goes where the band is flat out. With a **drum track** (a track or file whose name says *drums*, *kick*,
*snare*, *overheads*...) it also writes flashes on the pads named **Snare** and **Big hit**: the backbeat in middling
parts, every snare in the loud ones, and the big hits (a crash with the kick or snare under it), never every kick;
calm parts only get a big hit where a phrase starts. Without a drum track there are no flashes (add them with
**Flashes from the drums**). It listens to the song's original if it has one, else its backing tracks, never the click,
the cues or the samples, and needs 8 bars of music or more. It says what it found: *Found 7 sections: Intro, Verse,
Chorus, Verse, Chorus, Bridge, Outro. 5 parts with their looks, 112 snare and 9 big-hit flashes from the drums.* **One
Undo takes it all back.** A song that has parts or markers already: it asks first, then replaces them (and the song's
snare and big-hit flashes). It's a start, not the show: rename or move its markers (*Chorus 4 blue chase*) and press
**Parts from markers**, or double-click a part for another look.

**Parts from markers (the quick way).** Put a REAPER marker where each part of the song starts and name it with a
few words, then put REAPER's cursor in the song and choose **Song > Parts from markers**. Hedron fills the song's part list,
gives every part a look and writes the part notes (your flash notes stay). One click of Undo takes it all back.

| In the marker | What it does | Examples |
|---|---|---|
| a number 1-5 | the energy (also e1-e5) | `Intro 1`, `Chorus 4` |
| colours | red, orange, blue, purple, teal, white, warm (also rot, blau, lila, weiss) | `Verse 2 red`, `Chorus 4 blue white` |
| palette | the song's colours (Show page > Colours): `palette` and a palette's name or its first word | `Intro 1 palette crimson`, `Verse 2 palette deep blue` |
| movement | breathe, pulse, chase, strobe, swap, build-up, still | `Bridge 3 chase` |
| chase direction | left to right, right to left, outside in, inside out | `Drop 5 chase outside in` |
| speed | slow, fast | `Outro 1 slow` |
| lights | drums, front (tops), bars, ignition, heads, no heads | `Break 2 drums red` |
| moving heads | sweep, circle, nod, up, cross, audience, gobo, prism | `Solo 5 heads circle gobo` |
| head positions | singer, drummer, floor (and audience, up once aimed: see [Head positions](#head-positions)) | `Verse 2 singer` |
| dim, low | a dimmer version | `Intro 1 dim` |
| silhouette | the drums' backlight only, the front nearly dark: the band as shapes | `Verse 1 silhouette` |
| dark (black, blackout) | **the stage goes to black**, fading out over 2 beats (`slow` 4, `fast` 1); the next part brings the light back | `Stop dark`, `Break dark slow` |
| a look's name | that look | `Outro 2 galaxy` |

**The parts' fades come from the words too:** a calm part (*intro*, *verse*, *bridge*, *outro*, *interlude*,
*breakdown*, *pre-chorus*) fades in softly, over 2 bars at energy 1-2, 1 bar at 3, half a bar above; a loud one
(*chorus*, *refrain*, *drop*, *hit*, *solo*) cuts in at energy 4-5 and fades in over an 1/8 note below that; a
**build-up** (*build*, *build-up*, *rise*) fades in over a beat and ramps from 30 % to full over the part. *slow* and
*fast* make the fade longer or shorter. Other parts keep their look's own fade. A part whose fades you set by hand
keeps them when you build from markers again.

Everything else is the part's name. Markers with the same words are the same part, so every `Chorus 4` plays one
part (and **Link** works on them).

How it chooses: from the library first, else it makes a look to order (stored in My looks, marked as made
automatically; when My looks is full it reuses automatic looks nothing uses any more, never your own). It lights the
song the way a lighting designer would, **quiet by default**, so the big moments have somewhere to go:

- **Energy 1**: two kinds of light, the drums' backlight and one dim front colour, at 30-50 %, standing still.
- **Energy 2**: one kind more (the bars), still a little dim, standing still. A verse may get a **silhouette** (the
  backlight, the front nearly dark).
- **Energy 3**: those three brighter; it may breathe slowly.
- **Energy 4 and 5**: the whole rig, the moving heads too, at full, and moving (pulse, chase).

Movement where the marker asks for it (`chase`, `pulse`, `breathe`...) or the energy is high; the moving heads join at
4 and 5, or where the marker names them. **Strobe** only where the marker says `strobe`, or once a song on an energy 5
part that comes only once; every other part gets a look that doesn't strobe. Without colours a part gets the song's
colours (its palette: the main colour, and the accent on loud parts); a song without a palette gets two colours,
picked from its name (calm parts lead with the second). The first marker's colour, or a `palette` word, gives the
song its palette (see *Song colours* in section 3). Two different parts in a row never get the same
look. Not what you wanted? Double-click the part:

- **Another look** puts in the next best look for the part's words (again for the one after that).
- **Keep this look when building from markers** (a tick; the part says *(kept)*): building again leaves its look alone,
  so you can change the other markers' words and press the button as often as you like.

**Mark mode.** Instead of typing markers: press **Mark**, play the song and press **1** (calm) to **5** (loudest), on
the keyboard or the buttons in the row that appears under the tools, where a new part starts. A marker goes on the
nearest bar: *Part A 3*, *Part B 1* and so on (pressing again on the same bar changes its energy). **A part that comes
again** (the second chorus): press its **letter** (A, B, ...) or its button under *Again*: the marker gets the same
words, so it becomes the same part. **Song > Name the marks** lists the song's parts (A, B, ... and how often each
comes) with their words: type the real ones ("Chorus 4 blue") and every marker of that part changes; *Rename and make
the parts* builds the parts right away. Rename them where you care
("Chorus 4 blue"): double-click a marker on the timeline's ruler. Give repeats the same words, then **Song > Parts from markers**. While Mark is on, the number keys mark
instead of picking tools; adding markers goes into the timeline's Undo too.

**Flashes from the drums.** **Song > Flashes from the drums...** finds the drum hits in a track and writes them as
flash hits. It works with an **audio** drum stem (the whole song works roughly) and with **programmed MIDI drums**
(read note by note, so nothing is missed).

- **Track**: the tracks with audio or MIDI (it picks one called *drums*). A track with both: choose its audio or its MIDI.
- **Drums and pads**: which pad the kicks, snares, crashes, toms and hi-hat/ride go on (*leave out* for none). It picks
  pads named Kick, Snare and Big hit; toms and hi-hat are left out until you pick a pad. Audio finds kicks, snares and
  crashes; MIDI all five. **MIDI notes**: which notes are which drum, General MIDI to start with (kick 35 36, snare
  38 40, crash 49 52 55 57, toms 41-50, hi-hat and ride 42 44 46 51 53 59). Change them for a drum plugin with
  another map.
- **Pads** (one line per drum): click it and tick the flash pads that drum goes on. With **two or more** a second box appears: **Together** flashes all of them on every hit, **Alternate** takes them in turn (A B A B, or A B C A B C), **Random** stays on one pad for a few hits, then switches to another one at random (never the same pad twice in a row). Alternate and Random start over at the start of each **part**, so a chorus never begins in the middle of a pattern. The result is ordinary flashes on those pads.
- **Random runs**: how long Random stays on one pad: *Short* 1 to 3 hits, *Medium* 2 to 6 (the start), *Long* 4 to 12. Each run gets its own length in that range. The pattern is the same every time for the same song and settings, and each part has its own; **Shuffle again** (next to *Find the hits*) writes another one.
- **From** (audio, next to each drum): *the track above*, or the drum's **own track**, a stem: the kick mic, the snare
  mic, the overheads (in the app: the drum stems from a recording, see [Recording: REC](#recording-rec)). Every hit on its own track is that
  drum, so toms and hi-hat work from audio too, and a kick never counts as a snare. Tracks named like a drum (*Kick*,
  *Snare*, *Tom*, *OH*, *Overheads*, *Hat*) are picked by themselves.
- **Which hits**: all of them, the louder half or the loudest quarter (of each drum).
- **Softer hits too**: to the right, quieter hits count too (MIDI: lower velocities; in the middle velocity 55 and up).
- **At most one per**: every hit, or one per 16th, 8th, beat or bar on a pad (a blast beat as every hit is a lot of
  flashing).
- **Hit length**: a blink (1/32), 1/16, 1/8, a beat, or until the pad's next hit.
- **Snap to**: **Automatic** (the start), off (as played), 16ths, 8ths or beats. Automatic works the way a human drummer plays: each drum is judged against its own neighbours, so a double kick under quarter-note snares works. A hit in a fast run (the hit before or after it is closer than about an 8th: double kicks, fills, blast beats) goes to the nearest 16th. A hit that stands alone (the hits on both sides a beat or more away) goes to the beat if it is within a 16th of one, otherwise to the nearest 8th. Any other hit goes to the nearest 8th. Two hits of one drum landing on the same point become one flash. It follows tempo changes.
- **Nudge**: moves every hit earlier or later; lights that react a little late look right at -20 to -40 ms.
- **Where**: the whole song REAPER's cursor is in, the part at the cursor, or REAPER's time selection. With a time
  selection there, it starts on that. Quickest for one stretch: **I** and **O** in the timeline (or drag along the
  ruler) to mark it, then **H**: the same settings again on that stretch, no window (the first time, H opens it).
  **Esc** clears the time selection afterwards.
- **Replace those pads' old hits there**: their earlier hits in that stretch go first, so you can try again with other
  settings. One undo step either way. The settings are kept on the computer for the next time (and for H).

**Messages** at the bottom of the timeline wrap and stay longer the longer they are. Warnings and ones that tell you
what to do next stay until you click them away ([x]).

**Speed tools.**

- **Patterns:** the arrow next to the Paint button (there while Paint is the tool, and the tab in the frame) picks what
  **Paint** lays down: a hit on every grid step, or a rhythm (the downbeat, 1 and 3, backbeat, quarters, 8ths, offbeat
  8ths, 16ths, gallop, push, dotted 8ths). The grid step is the **Grid** box's. Picking a rhythm picks Paint. Painting with a rhythm lays it bar by bar over where you drag.
- **Link** (on from the start; switched off, it stays off on this computer): while it's on, hits you add, move or take out in a part change the same way wherever else that part
  comes in the song, at the same place from the part's start. It works where the song uses the same part more than
  once (make a later chorus play the first chorus's part with *Play another part here*). Undo takes all of it back.
- **To repeats** (on the selection bar): copies the selected hits to wherever else their part comes in the song.
- **Alternate** (on the selection bar, or **A**): every other selected hit (the 2nd, 4th, ... in time) moves one
  row down, so a run of hits alternates between two pads (left / right, drums / tops).
- **Record** (right-click **Mark**, *Record the pads*): record the pads while REAPER plays. From a stop REAPER counts in one bar and plays. Play
  the pads by holding their names in the timeline, or with a MIDI pad controller on Hedron's track (arm the track and
  turn on input monitoring). The take shows in red, and a red **Recording** button stands in the toolbar: press it (or
  stop REAPER) and it's written as one step you can undo. In Mark's right-click menu too: **Quantize** snaps the hits to the grid (*Adaptive* records on
  16ths), **Loop the part** has REAPER loop
  the part the cursor is in while you record. Notes the item already has (it plays along) aren't recorded twice.

**Time selection.** Drag along the ruler to select a stretch of time (REAPER's own time selection: it shows there too),
or press **I** and **O** in the timeline to set where it starts and ends, at the playhead (the edit cursor when
stopped), on the grid. It shows as a band over the timeline; **Esc** (with no hits picked) or right-click the ruler clears it. Flashes from the drums
works on it, and so does copying: with no hits picked, **C** (or **X**) copies every hit that starts inside it, on all
pad rows, and picks them. **V** then pastes them at REAPER's cursor in the same place against it as against the In
point, so set the cursor on the bar where the In point's bar should go.

**Markers on the ruler.** The ruler shows REAPER's markers (and the songs' regions above them). **Double-click a
marker** to change its words or remove it; right-click it for the same. Renaming a marker doesn't change the parts
by itself: press **Song > Parts from markers** again to build them from the new words.

**Parts.** The parts lane is the song's parts in order:

- **No parts yet?** Double-click (or right-click) the empty parts lane where the song is and choose **Add a part
  here**. Type its words like a marker ("Intro 2", "Verse 3 red"): Hedron puts a marker there and builds the song's
  parts from its markers, so the song gets its part list, a look and its MIDI item on the Hedron track in one step.
  The first part starts with the song (its region, or the stretch up to the next song when there's no region).

- **Click a part** to pick it (REAPER's cursor goes there too), **Shift-click** to pick more or let one go, or **drag
  across the parts lane** to pick every part the drag touches. **X** (or Backspace) removes the picked part changes
  in one go: their notes, the song and program changes written with them and the REAPER markers they were built from
  (so building from markers again doesn't bring them back). The part before each one carries on. Esc lets go, Z
  brings them back.
- **Each part shows its fades** the way a DAW shows a clip's: the fade in as a slope up from the block's left edge,
  a fade out as a slope down to the next part, a ramp as a dashed line across (low at the start of a build-up, full at
  the end). **Drag the small handle** at the top of a part to set its fade in: it snaps to the grid (hold **Alt** for
  finer steps), up to 4 bars; all the way left is a cut. The part's menu has **Fade in**, **Fade out before the next
  part** and **Ramp over the part** too. Like the look, they're for every time that part comes in the song.
- **Drag the start of a part** to move where it begins. The part's note moves, and so do the song and program change
  written with it and a REAPER marker within a tenth of a second; stage mode's PART buttons follow too.
- **Double-click** (or right-click) a part for its menu:
    - **Look**: the look for this part, for every time it comes in the song (choose from the looks the song uses, My
      looks or the factory looks). While REAPER is stopped the lights show it right away.
    - **Play another part here**: this change plays another of the song's parts (its marker gets that part's words).
    - **Rename this part**: for every time it comes in the song (its markers get the new name too).
    - **Marker words**: the words of the marker the part came from (rename it here).
    - **Part change at bar ...**: a new part change where you clicked. **New part...** asks for its words, like a
      marker ("Bridge 3 purple sweep"), and picks a look for them; or choose one of the song's parts to bring it back
      there (a chorus again). Either way a marker with the part's words goes there too, so building from markers again
      keeps it.
    - **Remove this part change**: the part before carries on (with several picked: **Remove the picked part
      changes**).

All of these go into the timeline's Undo.

**Keys:** click in the timeline first. Then the usual keys work there (REAPER gets them back as soon as you click in
REAPER): **Delete** or **Backspace** deletes the selected hits (or the picked part changes), the **arrows** move the
selected hits a grid step or a pad row, **Cmd/Ctrl + C / X / V / A / D** copy, cut, paste, select the song's hits,
duplicate, and **Cmd/Ctrl+Z** undoes. The plain letters work too:

| Key | |
|---|---|
| **S D B E** | the tools: Select, Draw, Paint, Erase |
| **C** / **V** | copy the selected hits (none picked: all hits in the time selection) / paste them at REAPER's cursor |
| **X** | cut (copy and delete); with parts picked, remove those part changes |
| **R** | repeat the selection right after itself |
| **F** | fit the song under the playhead |
| **Z** / **Y** (or Shift+Z) | undo / redo |

The buttons' tooltips show the same letters. The space bar stays REAPER's (play and stop).

**In the app** the page has no title and no bar number in its corner (the transport along the bottom says the
song and the bar), a dim line next to the tools says the tool in use in words, the visualizer beside the
timeline is switched with the eye sign (not *Stage*, so that *Stage* always means Stage mode), and the pad list
starts on **Used pads** (only the pads with something on them; with nothing on any pad yet it shows them all; **All
pads**, or one group of lights, is in the same box, and your choice is remembered). The switch between the two modes is
**View: Lights | Show** at the top right.

**In the plugin** the tab needs Hedron as a **VST3 in REAPER**; in other hosts the tab says so.

---

## 5. Lights tab: Patch (your lights and their types)

In the Hedron app the Patch section starts with the **Rig** pane: a set can hold the lights of several rooms, and each
place plays with its own (see [Rigs: other lights at another place](#rigs-other-lights-at-another-place)). Under it, on the
left the list of your lights, in the middle the visualizer, and on the right the settings of the picked light.

### Fixtures

The list shows every light, its type and its DMX addresses. `2/9` means universe 2 (the box's second output), address 9.

- Pick a light (click it in the list or in the visualizer; Shift-click picks more) to change its **Name**, **Type**,
  **Role**, **DMX** (universe and address), **Curve** and how it's drawn (**Aim**, **Beam** angle, **Size**, **Turn**,
  **Faces**, **On stand**, **House**).
- The numbers (DMX address, Beam angle, Size, Turn, and the add form's How many and Address) are
  fields as on a lighting desk: **click and type** a number (Return sets it, Esc leaves it), or **drag** up or right to
  raise it, down or left to lower it (Shift: finer). The arrow keys and the mouse wheel step it.
- **Faces**: how the visualizer draws a light that doesn't shine down onto the stage.
  **Audience** (behind the band, pointing out): a glowing face. **Band** (in front of the stage, a
  front wash on the floor or on stands, pointing back): seen from behind, with its light washing over the band, the
  drum kit and the floor where it aims (**Aim** turns it left or right). Place it low in the visualizer, in front.
- **House**: the light's colour stays a warm white whatever the looks and flashes do; only how bright it is
  follows the show (its dimmer channel, or for a light without one its overall level). No strobe, no colour changes.
  Made for front lights that light the band like house lights.
- **Curve** (the dimmer curve): how the light's brightness goes out to it. *Linear* sends the show's values as they are; *LED
  (square law)* evens out an LED's fades (an LED jumps up at the bottom of a fade and hardly changes at the top: with
  this a fade looks smooth, the way a lamp's does); *S-curve* eases in and out. It works on the dimmer channel, or on
  the colours of a light without one. The visualizer shows the light as the show means it either way. Lights you add
  get *LED* when their type mixes colour (red, green, blue, white, amber) and *Linear* otherwise; lights from before
  stay *Linear*, so an existing show looks as it did. Pick several lights to set them all.
- **Role**: what the factory looks use the light as: *Front*, *Back (behind the drummer)*, *Bar*, *Moving head* or
  *Centre*. *Auto* picks it from the type and where the light stands, and shows what it picked. The list shows each
  light's role and side (L, R); left and right come from the light's place in the visualizer, so drag the lights to
  where they really are (**Move**, on the Look section).
- **Add** (above the list) opens the *Add lights* sheet: pick a type (or find one, see below), say **How many**, the first
  **Address** (the next free one unless you type one) and a **Name**, and press **Add**. Several lights get numbered and
  placed in a row. With no lights yet, **Load** the demo rig puts a small example rig in, to try things out.
- **Duplicate** copies the picked lights to the next free addresses. **Delete** removes them (it asks first). Both show when lights are picked.
- A line under the list says what to set on the light's display, in the display's own words (*Set Par 1's display to d001
  and the light to its 7-channel mode*).
- **Test each** (under the list): one light after the other goes white for a moment, gets picked in the list and
  is named with its DMX address ("RGBW Par 3 (DMX 9-12)"). Walk the rig and check that the right light comes on.
  Press it again to stop (it also stops when you leave the page).
- Problems (overlapping addresses, lights past 512, a light on a universe the output can't reach) show in red under the list.

### Replace a light with another model

Your light is really another model, or a par died and the new one is different: right-click the light (in the list or
in the visualizer) and choose **Replace with another model...**, or press **Another model...** over the light's settings.
Pick the model from your types on the left, or press **Library** to find it in the fixture library, then **Replace**. The
light keeps its name, DMX address, groups, flash pads, aims and calibration, and your looks light it the same way:
Hedron moves them over by what each channel does (the dimmer, the colours, pan and tilt), not by its number. If the new
model has more channels and would run into the next light, the light moves along to the next free address, and Hedron
tells you what to set on its display. Undo takes it back. (The pencil beside **Type** is something else: it changes the
type's channels for every light of that type.)

### Groups

A **group** is a few lights you name together, the way a lighting desk has them: *Singer special*, *Outer bars*.
Over the list, **Lights** and **Groups** switch what it shows.

- Hedron makes groups from the kinds of lights by itself: **All**, then each kind (**Front**, **Drums**, **Bars**,
  **Heads**, **Centre**) and its sides (**Front L**, **Front R** ...). They keep themselves up to date when you add,
  move or change lights, so they can't be changed by hand.
- **Click a group** to pick its lights (in the list and in the visualizer).
- **New** makes a group of your own of the picked lights, in the order they were picked. Start from one of
  Hedron's groups (click it, then New), or pick the lights yourself. The names Hedron's groups use are taken.
- With one of your groups picked: **Take picked** puts the picked lights in it (click the group, Shift-click lights
  in the visualizer to add or take some away, then Take picked). **Left to right** puts them in their order on
  stage. The arrows move the group in the list. **Rename** and **Delete** are over the list (deleting a group
  keeps its lights).
- The picked light's **Groups** line says which groups it's in. A renamed light stays in its groups.
- Your groups belong to the set. **Each rig has its own lights in them**: on a rig where you haven't set a group up,
  it holds the lights with the same names; once you change it there, that rig keeps its own.

**Pads and looks use them.** A flash pad can light a group (right-click it on the Show page: **Use the group ...**):
it takes the group's lights on whatever rig plays, and when the group changes, so does the pad. Picking its lights by
hand ends that. Your own looks find your groups too: when a look lights a group of yours its own way (the two singer
spots blue, the rest red), Hedron keeps it as that group's step, so the blue lands on that group's lights on another
rig. A single light that does something of its own keeps a step under its name: on a rig without a light of that name
the others carry on as their kind and side do.

### When your rig changes

A par dies and the new one is another model, you buy a hazer, the heads move to the front: change the lights here,
and the looks follow by themselves. **Changes** (over the rig, in the Rig pane) shows up as soon as the lights aren't
as they were when you opened the set, and says what your changes do:

- **The lights**: which are **gone** (and in how many song parts they were lit), which are **new** (and whether any
  song part lights them yet), a light whose **type** changed (keep its name: it keeps its place, its groups and its
  aims), one at **another address** (with what to set on its display), one that **counts as another kind** now (moved
  to the other side, say), and a moving head that's **another kind of head**: aim it again for its positions
  (Lights > Calibrate).
- **The songs**: the parts that are **dark now**, and the parts with **fewer lights** than before.

**Got it** makes the lights as they are the new start: Changes goes away until you change them again. **Close** keeps
the list. **Delete** (under the lights) asks first and says in how many song parts the picked lights are lit, because the
Patch section has no Undo.

### Finding your light in the fixture library

Before typing channels by hand, look the light up: in the *Add lights* sheet press **Library**. It searches the
Open Fixture Library (open-fixture-library.org), a free collection of over 600 lights made by lighting people.

1. Search for the maker or the model ("stairville par", "moving head"), then Return.
2. Pick the light, then the **mode** that matches the light's own menu (e.g. *14-channel*).
3. Check the channel list and the notes (e.g. a channel that is dimmer and strobe in one), press **Use**.
4. The type is made: it's the type to add now. Compare its channels with the manual, then **Add** the lights.

The whole library is built into Hedron, so it works without internet (at rehearsal too). With internet, Hedron also
looks for lights added since (every two weeks at most). Cheap lights are often sold under many names, so yours may not
be there: then make the type by hand or from a photo of its DMX chart, below. A plain LED par is quicker still: press the
number of its channels (3, 4, 5...) in the *Add lights* sheet.

### Making your own fixture type

Every light has a DMX chart in its manual (sometimes called *DMX channel table*). Set the light to a channel mode
(e.g. "8CH"), then:

1. In the *Add lights* sheet, press **New** next to *Types*.
2. Give it a **Name**, e.g. *Cheap spot (8ch)*, and pick how it is drawn in the visualizer (the **Looks** box: par, bar, moving
   head...).
3. Set one row per channel, **in the order of the manual's chart**: channel 1 first. Pick what each channel does from
   the drop-down. **Add** adds a row at the end; the arrows move a row up or down; remove takes it away.
4. Anything Hedron doesn't know (macros, gobo rotation, auto programs) is **Generic**: it stays at 0 unless a look
   sets it.
5. **Program / mode** channels must usually be 0 for DMX control. Hedron keeps them at 0.
6. Press **Add**. The type is in the show now and it's the type to add. (**Explain** opens this section of the manual.)

To change an existing type, pick it and press **Edit** next to *Types*, change it and press **Save**; every light of that
type follows. **Delete** removes a type (not while a light uses it). **As text** lets you type or paste the list instead
(`Dimmer, Red, Green, Blue, Strobe`).

**From a photo of the DMX chart.** Instead of setting the rows by hand, press **Photo** in the *Add lights* sheet (or
drop the photo on Patch) and pick a photo of the chart: straight from the phone (HEIC works on the Mac), a
screenshot of the manual, or on the Mac the manual's PDF (Hedron looks for the page with the chart). The computer reads
the text itself: on the Mac with its own text recognition, on Windows with Windows' own, on Linux with the free program
*tesseract*. Nothing is sent anywhere, it works without internet. Hedron then shows the photo beside what it made of it,
in the sheet *A light from a photo*:

- the type's **name** (from the chart's heading) and what it **looks like**;
- the **mode**, if the chart has several (side by side, "3CH | 4CH | 8CH", or one under the other): Hedron picks the one
  with the most channels, pick the one your light is set to;
- one row per channel: the words it read, the values' ranges, and what the channel is in Hedron. Orange rows say
  *Hedron wasn't sure*: a channel number it couldn't read, a word it doesn't know, or two things in one channel (dimmer
  and strobe). On the photo, a frame shows where it read each channel's number (brighter for the row the pointer is
  on); click the photo to zoom in there, drag to look around, click again to see it whole.

Check every row against the chart, change what's wrong, then press **Add the type**. **Another photo...** reads a
better one; **Cancel** (or Esc) adds nothing. It's then in the type list like
one you made by hand. A colour wheel's slots (white 0-9, red 10-19...) come along, so a look's colour finds its slot;
other ranges (strobe off at 0-10) are shown to check, Hedron doesn't keep them. If Hedron finds no chart, take the photo
again: straight on, close enough that the chart fills the picture, in good light, no shadow across the table.

---

## 6. Lights tab: Layout (the visualizer)

This is the **Look** section of the Lights page (the plugin's Look tab). The heading keeps its old name so that links to
it still work. The picture of the rig is **the visualizer**.

The section shows the visualizer, with **Arrange** and **Move** over it, and on the right three tabs: **Light**,
**Drawing** and **Drum kit**.

- **Light**: the lights you picked in the visualizer (click one; Shift-click for more, or draw a box around several):
  **Aim** (where the beam points: 0 straight down, positive to the right; **Mirror** gives the ones on the right of the middle
  the opposite angle, so pairs point in or out together), **Beam** (how wide), **Size**, **Turn** (90 turns a bar to stand
  upright), **Faces** (*Audience* or *Band*, as on Patch), **On stand** and **Behind kit** (drawn behind the drum kit: the
  factory looks treat an Auto light there as a back light).
- **Drawing**: the colours of the **Back**(ground), **Floor** and **Truss** (click one to change it); **Glow**, **Beam
  length**, **Beam width**, **Light size**, **Haze**; **Names**, **Addresses**, **Beams** and **Truss** show or hide each of
  them; **Band** shows figures for the singer, two guitarists and the drummer in the 3D view, and **Stage width** says how wide
  the 3D stage is (right-click it for **Small**, **Club** or **Big**: 5, 8 and 12 m; in a wide window they are buttons beside it; see [The stage in 3D](#the-stage-in-3d)).
- **Drum kit**: **The drum kit** stands where a right-handed drummer's kit would, seen from the audience: hi-hat and snare on the
  right, floor tom and ride on the left. **Left-handed** turns it round. **Place** and **Size** set where it stands and how
  big it is drawn. **Logo** puts your band's logo on the kick drum's front head (a PNG or JPG; a transparent PNG looks best). It's saved in the show, so it travels with
  the project; **Change** it, or **Remove** it (the bin sign). **Banner** (next to them) hangs the same logo on a black banner on the 3D
  stage's back wall; its sheet switches it on or off and has **Place** (left to right), **Height** (its lower edge above
  the floor, in metres) and **Size** (in the plugin: *Banner (3D)* and the three banner sliders).
- **Arrange**: pick lights, open **Arrange** and pick *Line up*, *Arc*, *Two rows* or *Put on the floor* (none picked: all of them); or turn on
  **Move** and drag them.
- **2D / 3D**: the two buttons in the visualizer's corner (next section).
- The theme and the screen effects are on the Settings page now (see [The window](#2-the-window-app-and-plugin)). The visualizer is
  drawn like the rest of the window: in **Terminal** it goes through the picture tube too (a pixel a tube pixel, with
  the scan lines and glow), its buttons, names and handles are the window's own. For the truest colours while
  programming, switch to **Plain** or turn the screen effects down on the Settings page.

### The stage in 3D

**3D** in the corner of any visualizer (Show, Timeline, Patch, Look, Calibrate) shows the same rig as a stage you can look
round; **2D** goes back. On Windows and Linux it needs OpenGL 3.2, which every graphics card of the last ten years has
(with its driver installed); without it the button isn't there. The rig is already standing there: Hedron knows your lights' places from
the flat view and guesses only how deep on the stage each one stands.

- **Look around**: drag anywhere (while lights are moved: the middle button, Alt and drag, or the ball in the corner); two
  fingers on a trackpad turn it, with Shift they push it sideways; a wheel or a pinch comes closer. The view's dropdown
  (next to 2D and 3D) has **Audience**, **Drummer**, **Side** and **Top**, the fixed views (also keys 1, 9, 3 and 7, and
  the ends of the ball), and **Fly**: the camera goes slowly round the stage by itself, until you turn it or pick a view.
- **Move lights** (the same as **Move** on Look) works **as in Blender**, and lights the room so you can see. Three tools:
  - **Move** (key **G**): drag a light, or one of its arrows: red **X** across, green **Y** deeper, blue **Z** up. Lights
    click into place: opposite another light, behind the drums, on a stand. Hold Ctrl to place one freely.
  - **Rotate** (key **R**): the coloured rings turn the beam, the yellow dot swings it.
  - **Point** (key **T**): press where the light should go: the singer, the drums, the floor, the wall. The ring where a
    beam lands can be dragged with any tool.
  - **S** makes the beam wider or narrower. After a key, **X**, **Y** or **Z** keeps to one direction and a number does
    exactly that much (*R Z 45*); a click or Return keeps it, Esc puts it back. **A** picks all the lights, a drag round
    them picks those, **.** goes up close to them.
  - **Mirror**: the light on the other side of the stage does the same, mirrored.
  - A moving head can't be pointed here, the show does that: *Rotate* only changes how it's mounted.
- **The band** plays while a song's own sound plays, in its tempo (in REAPER: while it plays). In a count-in, and in the
  pause after a song, it stands ready; when the set stops it gets bored: arms crossed and a foot tapping, a look at the
  watch, a look round (the drummer stays on his stool). **The drum kit** has your logo on its black front skin
  (**Logo**), and the same logo hangs on a black banner on the back wall (**Banner**, with its place, height and size).
- **Moving heads** are drawn as they're built: a base with its display, the yoke that turns with pan, and the head that
  tilts in it. **Gobos and the prism show**: a head's gobo puts its shape in the beam and on what it lands on (dots, a star,
  a break-up, bars, a ring, triangles, a cross: a cheap spot's wheel, slot by slot from 8 up, shaking from 64, spinning
  from 128), and the prism splits the beam into three, turning when its value is high. The shapes stand for your head's
  real gobos in that order; they show which slot a look picks and how it moves.
- In the **Terminal** theme both views get the picture tube (its scan lines and glow, as set on the Settings page).
- **The buttons** are small, in one row along the top: *Move lights* on the left, the view's dropdown and *2D* and *3D*
  on the right, and the tools down the left while lights are moved.
- **Right-click a light**: how it's mounted (standing, hanging, on its side), on a stand, where to put it (*Put it at
  the back wall*, *behind the drums*... *in front of the stage*), and *Where Hedron would put it* to start again.
- **One rig, two views**: left to right and how high a light is are the same in 2D and 3D, so moving it in one moves it
  in the other.
- **The beams go where the real lights go**: a head's limits and its movement range count in both views.
- On **Look**, in the **Drawing** tab: **Stage width** (a slider in metres; its right-click, or the buttons beside it in a wide window, has **Small**, **Club** and **Big**: 5, 8 and 12
  m) says how wide the 3D stage is, and **Band** shows the figures.

---

## 7. Lights tab: Calibrate (making the real lights match)

Do this once at the rehearsal space with the lights on, after the lights were moved or swapped. It's saved in the show.
The section has four tabs: **Heads**, **Colour**, **Brightness** and **Timing** (in a wide window Heads gets a pane of its
own, beside the other three). The visualizer on the left is where you pick the lights (Shift-click for more, or draw a box
around them). The **Brightness** trims and the **spots** (head positions, on Heads) are the lighting designer's tools for each
room: set them at the soundcheck.

### Light timing

If the real lights come a little late against the sound (the box, the cable, slow fixtures), or early, move the **Lights** slider on the **Timing** tab: left makes them earlier, right later, up to 250 ms either way (double-click: back to 0). The stage
view stays with the sound; only what goes to the lights moves. The setting is saved with the show's output.

- **Later** is simple: Hedron holds what it sends back by that much.
- **Earlier** works through REAPER's plug-in delay compensation: Hedron tells REAPER it has that much delay, so REAPER
  plays it the song that much ahead and holds the other tracks back to match. Everything played from the project
  stays in time; what you monitor live through REAPER comes that much later too, so keep it small.

To set it: play a part with hard flashes on the kick and watch the drum pars against the kick on the PA; move the
slider until they land together.

**Visualizer** (the slider under it) moves only the visualizer, the pad buttons and Stage mode's song and part, up to
250 ms either way; the lights don't change. REAPER works ahead of what you hear (up to about 200 ms, its "anticipative
FX processing"), so while REAPER plays, Hedron shows what it worked out for the moment you're hearing. If it still looks
early or late on a computer (a screen or audio interface with its own delay), move it. Stopping or pausing takes the
pads, their fade-outs and the part back to where REAPER stopped, so a flash just after that point doesn't show.

**Strobes and flashes keep an even beat.** The lights get about 40 frames a second, but a light that jumps (a strobe
or flash switching on or off) goes out at once, so a fast strobe look flashes evenly. The visualizer shows 60 pictures a
second while the song plays or the lights move (30 when nothing moves), each on one of the screen's own pictures.

**Strobe limits** (off unless you switch them on: on **Timing**, **Strobe limit**). Switched on, they hold for every look
and pad, the factory's, yours and the made ones: a light never flashes more than **8
times a second**, whatever the tempo (a 1/16 strobe at 180 BPM is slowed to that), and a strobe (more than 4 flashes a
second) **holds steady** at its average brightness once it has gone on for **8 seconds**, in the same look or the same
pad press. The next look, or the next press, strobes again. Long, fast strobe tires an audience and some people can't
take it; the Gig check also says which songs have a lot of strobe.

The switch is saved with the show (each set's show has its own; a set that never had it switched on has it off), and
Undo takes it back. Off, every strobe flashes as fast and as long as its look or pad says. Know why the limits are
there: fast, long strobe can set off seizures in photosensitive people. Switch them on where that matters, and tell
the venue; many put a strobe warning at the door.

### Setting up the moving heads

The looks are written for heads that point straight up at "centre". Real heads hang or stand, may be mirrored in their
own menu, and turn further or less far than their box says. The **set-up** makes each real head point where the
visualizer shows it, one question at a time, while you look at the real head. Do it once per head in every room, with
the lights on; it takes about two minutes a head.

On **Calibrate > Heads** each head has a row: *not set up yet* or *set up*. Press **Set up** (or **Again**). The head
lights up white and does what the step says; you **steer** it until the real beam matches. Steering:

- **The aim pad**: drag in the box (like a console's trackball: further moves it further; hold **Shift** to move it
  finely), or press its **arrows** (one step each).
- **The arrow keys** (while the pad is on screen): one step; **Shift** and an arrow key: ten.

**The numbers.** Every step says where the head is pointed, in small print: beside the aim pad on the steps that have
one, else under the step's buttons. *Look: pan 128 (at the audience), tilt 173 (45° forwards)* (beside the pad: *As
written: pan 128, tilt 173*) is the head's position as the looks write it: pan 128 faces the audience, tilt 128 points
straight up (straight down when it hangs), and the visualizer shows it so. *Sent to the head: pan 141 (fine 0), tilt 96
(fine 0)* (beside the pad: *Sent: pan 141, tilt 96* and *fine 0, 0*) is what really goes out after the set-up's
corrections (turned round, shifted, the movement range), with the fine channels of a head that has them. Compare it with
the head's own display or a DMX tester; the tip says the words and which channels pan and tilt are on. Aiming at a spot
shows the same numbers for the picked head.

While a head is being set up, the visualizer on the left shows **that head close up in 3D** (whatever you picked, 2D or
3D), moving the way the real one should: base, yoke and head. Compare the two at every step; when the set-up ends the
visualizer goes back to the view you had.

The steps, always in this order (each one changes only its own thing, so a later step never undoes an earlier one):

1. **Find it.** The head nods up and down. *Yes, that one*, or *Another one* (another light moves: the addresses set on
   the lights don't match the patch, and Hedron says which to set on the head; set the light that moved to its own
   address too), or *Nothing moves* (a list of what to check: the lights
   output, the box, the cables, the head's DMX mode and address). If the lights output is off or has a problem, the step
   says so, with a **Lights output** button.
2. **How it hangs.** *Standing* (on the floor or a stand) or *Hanging* (from a truss or a bar). The visualizer draws it
   that way.
3. **Straight up** (*straight down* when it hangs). Steer up and down until the real beam points straight up or down.
4. **Towards the audience.** The head leans forward. Steer sideways until the beam points straight out at the
   audience, parallel to the side walls, as in the picture. Not towards the middle of the room, even for a head at the
   side: it would then point inwards in every look, the more the further out it stands. Leaning backwards, away from the
   audience? **Turn it round**.
5. **Left or right.** The head turns to one side. Does the real beam lean to the same side of the stage as the picture
   (as the audience sees it)? **Same side**, or **Other side**, which turns this head's pan the other way round (what a
   head mirrored in its own menu, or hung the other way, needs); then look again.
6. **Check the turn.** A moving head can point at every spot two ways: turned one way round, or turned the other way
   round with its head flipped over. Every 3 seconds the head now swaps between the two (the step says which: *Now: the
   first way*, *Now: the second way*). The beam should land in the same place both times. The picture stays still, since
   both ways point the same way; only the real head turns. If the spot stays put, press **Next**. If it jumps sideways,
   Hedron has the head's pan range wrong: drag left or right until it stays put. If it jumps nearer or further, drag up
   or down. The **Pan range** under the pad is what the head really turns; you don't need its manual.
7. **Level.** The head should point level, straight out at the audience, parallel to the floor. Steer up or down until
   it does; this finds its real **Tilt range**.
8. **Where it may move.** Pick one of two:
   - **As my looks move it**: no range; the looks move the head exactly as they're written. The step says in degrees what
     they do with this head (*Your looks lean it from 20° forwards to 75° forwards and turn it from 30° left to 30°
     right*). These degrees come from the head's own angles: a head that tilts 180° leans less for the same look than one
     that tilts 270°, as the real one does.
   - **Give it a range**: the range works at once, and its handles appear. **Tilt** (from, to: degrees from straight up,
     more is further forwards, towards the audience) and **Pan** (degrees from facing the audience, to the audience's left
     and right). Hedron reads how far this head's looks move it (every look, their effects, its spots) and spreads that
     over the range: the lowest tilt any look uses becomes your *from*, the highest your *to*, everything else in between.
     So small sways use the whole range, and nothing goes past it. The range is in real degrees, so it's the same on a
     head that tilts 180° or 270°: Hedron sends each the numbers that get it there. The head now moves through the range one way at a time, 5 seconds leaning
   forwards and back, then 5 turning to the sides (the step says which), the real one and the one in the visualizer
   together (with no range: through what your looks do with it); if they don't move alike, click the step that's off
   in the path along the top and do it again. The usual range is fine.
   - **Fit to looks** reads the looks again (after you've made new ones). The first change to the range does it by
     itself.
   - **For all heads** gives the other heads this range, each fitted to its own looks; a head on the other side of the
     stage turns the other way (mirrored), so both turn outwards.
9. **Spots.** The head points at each [spot](#head-positions) in turn (*Spot 1 of 7: Singer*), where it was aimed or at a
   first guess, and a line says what the spot is for. Steer until the beam lands there, then **That's it**; **Skip** the
   spots you don't use. **Back** goes to the spot before. The pad, **That's it** and **Skip** stay in the same place from
   spot to spot (the line about the spot gets the room of the longest one), so you can skip through the spots without
   moving the mouse; a note that the head can't go further shows under them. What the starting spots are for:
   - **Singer**: their face, a little above the mic. **Drummer**: the kit, about at their chest. **Guitar L**, **Guitar
     R**: that player's chest.
   - **Audience**: into the crowd, over their heads (the big moments' sweeps start here), never into their eyes.
   - **Floor**: a spot on the stage floor in front of the band, for looks that put the beams on the floor; the middle at
     the front is fine. A head standing on the floor can't reach it (only the floor right beside itself): skip it.
   - **Up**: straight up into the air, the beams as pillars (it shows with haze). A hanging head can't point straight up:
     aim it as high as it goes, or skip it.
   - A skipped spot keeps its first guess for that head, so looks that use it still do something sensible.
10. **Done.** The head sweeps from side to side; the real beam and the visualizer should move together. **Finish**, or
    **Next: Head R** for the other head.
    - **Work out the turn from the spots**: instead of judging *straight up* and *level* by eye, Hedron works out how the
      head turns from the spots you aimed it at: where pan and tilt start, how far they go (the ranges) and, when the
      spots can tell, which way round the pan goes. It needs at least 3 spots whose place it knows: **Singer** (face
      height), **Drummer** (chest height, at the kit), **Guitar L** and **Guitar R** (chest height, left and right as the
      audience sees it), all where the visualizer draws the band, and **Up** for a head standing up. So the band should
      stand about where the visualizer draws them (set **Stage width** and the drum kit's **Place** on the Look section).
      The head itself is where the visualizer has it, so put it there first (Look section, **Move**). Spots spread out
      (both sides, near and far) tell the most.
    - When it fits (*Worked out from 4 spots: it fits within 2°*, and what changed) it's put in at once, and the spots stay
      where you aimed them: the real head still lands on the singer. **Undo** puts the head back as it was.
    - *The spots don't agree* (it says which spot is furthest off): nothing is changed. Mostly the visualizer has the head
      or the band somewhere else than they really are, or an aim is off.
    - *The spots are too close together* (or in a line from the head): nothing is changed; aim it at spots further apart.
      With too few spots it says which it can use. Spots close together can still tell where pan and tilt start, but not
      the ranges: those then stay as the set-up found them.

**Stop** (top right) ends the set-up at any step; what's done so far is kept, and the head stays *not set up yet* until
a set-up goes through to the end. **Back** goes one step back.

**The path** under the head's name shows all the steps in a row: *Find, Hangs, Up* (*Down* when it hangs)*, Front, Side,
Turn, Level, Range, Spots, Done*. The step you're at is lit; the ones you've been through are underlined (all of them
for a head that was set up before). **Click a step** to go straight there and do just that one again, say only *Level*
after the head was hung again: the other steps keep what they found, and the step starts from what the head has now
(*Check the turn* from its pan range, *Level* from its tilt range, *Spots* at the first spot it wasn't aimed at yet).

**Spots stay where you aimed them.** You aimed them by looking at the real head, so whatever the set-up (or the
fine-tuning, or the movement range) changes later, Hedron moves the aims with it: the real head still lands on the
singer. A spot the head can't reach any more (a smaller movement range) is held at the edge of what it can reach.

While a set-up is at steps 1 to 7 the head's movement range is lifted, so the steps point it at real angles (straight
up, level); from step 8 on, and as soon as you leave the set-up or the Calibrate section, the range works again.

**Fine-tune** (the pencil on a head's row) has the head's own numbers, for those who know them: **Test pan** and **Test
tilt** move the real head, **Pan range** and **Tilt range** in degrees (the set-up finds them), **Invert pan** and **Invert
tilt**, **Pan limits** and **Tilt limits** (the head never goes past these: not into the audience's eyes, not at the
ceiling). Invert and limits change what's sent to the head; the ranges change the visualizer and the movement range.
**Copy** gives every head of the type these numbers but not its alignment (each head hangs its own way); **Reset** puts the
head back to the usual. Spots stay where you aimed them here too.

### Brightness per kind of light

Every room is different: in a small club the front pars are too hot in the singer's face and the drums' backlight
disappears; in a big hall it's the other way round. On the **Brightness** tab each kind of light the rig has gets a slider:
**Front**, **Back (drums)**, **Bars**, **Moving heads**, **Centre**, with its lights listed under it (a hazer has no
brightness and isn't listed). 100 % is what the looks say; lower it to darken that kind of light, raise it (up to
150 %) to brighten it, never past full. Double-click a slider: back to 100 %. The lights change at once.

- It works **after the looks and the pads, before the master**: whatever look or pad is on, the front stays down by the
  same amount, and the master and BLACKOUT still work over it.
- A light with a dimmer gets its dimmer changed. A light without one (a cheap RGB par) gets its colour scaled; turned
  up, only until its brightest colour reaches full, so an orange stays orange.
- **In the app the trims belong to the place**: the title says which (*Brightness at Concert (2 outputs)*), and
  picking another place puts its trims on (a place where you never set any plays everything at 100 %; a new place
  starts at 100 %). Set them once per room, at the soundcheck. They are also saved in the set, so the light show
  alone (and the plugin) gets the trims of the place you were at.
- **In the plugin** they are saved with the show.

### Head positions

Looks that move heads with fixed numbers land somewhere different in every room. **Head positions** are named spots,
*Singer*, *Drummer*, *Guitar L*, *Guitar R*, *Audience*, *Floor* and *Up* to start with, that you aim each moving
head at once per room. Looks and pads that use a position then put the beams on the singer, wherever the singer
stands tonight.

- Each row says how many heads are aimed (*aimed 2/2*, *not aimed yet*). A position a head wasn't aimed at yet uses a
  first guess from its name and the head's side of the stage.
- The spots are listed under the heads on **Calibrate > Heads**. The [set-up](#setting-up-the-moving-heads) aims a head at
  each of them in its step 9; to aim again in a new room, use **Aim**.
- **Aim**: every head points at the spot, lit white, and the panel *Aiming at Singer* opens. Pick a head with its
  button (or click it in the visualizer), then steer it with the **aim pad** (drag, Shift for fine, or its arrows) or the
  **arrow keys** (Shift: ten steps) until its beam lands on the spot. Each move is kept at once. Do the other heads, then
  **Done**.
- **Pad**: a flash pad that points the heads at the position (*Heads: Singer*), with its look in My looks (*Heads at
  Singer*). It takes **only where the heads point**, so it goes under the looks and the colour pads: hold it, or draw it
  on the Timeline, for the bars the singer should be lit. The message under the title says which pad it is.
- **Click a name** to rename it (the looks and pads that use it follow); **Remove** takes one away (asked first; looks
  that used it point at the first guess). **Add** makes another, up to 8.
- A look of yours whose heads stand exactly where they were aimed for a position is read as that position: it follows
  when the heads are aimed again, and on another rig it lands where that rig's heads were aimed.
- **Looks made from markers** use the positions once at least one is aimed: calm parts with heads (energy 1-3) point
  them at the *Singer* (or the *Drummer* if only that was aimed), energy 5 at the *Audience*; `heads audience` and
  `heads up` use those positions; the words `singer`, `drummer` and `floor` in a marker point the heads there. Until a
  position is aimed the made looks are as before.

The positions and the heads' aims are saved in the show (each rig's heads have their own aims).

### Colour and limits (Fine tuning)

On the **Colour** tab, pick lights in the visualizer, turn on **Test** and pick *White*, *Red*, *Green*, *Blue* or
*Position*: the picked lights show it over whatever plays, so you can look at the real lights while you adjust. Pick
the lights again or press **Test** to stop.

- **Colour** tab, **What goes out**: a slider per colour the light has (red, green, blue, white, amber, UV). If *White* looks blue
  or pink on a light, lower the colour that's too strong until it looks white. *Max dimmer* caps a light that's too bright.
- A moving head's own numbers (invert, limits, its ranges): **Fine-tune** on Heads, see
  [Setting up the moving heads](#setting-up-the-moving-heads).
- **Copy to all** (of the picked light's type) copies the picked light's calibration to every light of its type (a head
  keeps its own alignment). **Reset** puts it back to the usual.

---

## 8. Lights tab: MIDI

The section has three parts: **MIDI in**, **MIDI out** and the mapping (**Sheet**, or **Table** when you picked *Own table*). In a
narrow window they are tabs; in a wide one they stand side by side.

**MIDI in** (what plays the lights over MIDI: a controller, a pedal): which **Channel** Hedron listens on, whether **Notes pick**
the parts of the song or the library looks, **Part 1 note** and **Flash F1 note**, and the control change numbers (**Master CC**,
**Blackout CC**, **Tap CC**) and the note and CC numbers from the table in [Playing a show from REAPER](#playing-a-show-from-reaper).
**Tempo**: *Follow the set* (REAPER, in the plugin), or *Tapped / fixed* (the tapped or typed **Fixed BPM**). **Program change**
picks the song (program 1: the first song), or the look when the notes pick looks. Play / stop, next song, next part and the sample pads from a
pedal are on **Set > Foot switch...** (the **Foot switch** button here opens it). In the plugin the section has REAPER's side instead: **REAPER OSC** (the port
Stage mode plays and stops REAPER through), a pedal's **Play/stop CC**, **Next song CC**, **Song back CC** and **Panic CC**
for Stage mode, and **Next part CC**, **Part back CC** and **Song CC** (value 0 the first song: REAPER doesn't pass program
changes to plugins).

**MIDI out (to a MIDI-to-DMX box):** how DMX is sent as MIDI, for a box that turns MIDI into DMX. Only needed with
such a box; a USB-DMX interface or Art-Net doesn't use it. For example, a DoReMiDi box set up with Hedron's
`Hedron box setup.txt` takes *Note + velocity*, first MIDI channel 16, universe 2 on channel 14.

- **Send DMX as:** *Note + velocity* (each DMX channel a note, the level its velocity) or *Control change* (each a CC,
  the level its value), numbered from **First channel** and **DMX 1 is**; or **Own table**, for a MIDI-to-DMX box with its
  own layout. **Universe 2 on** says where the box's second DMX output starts (straight after universe 1, or on a MIDI channel of
  its own). **Frames / s** is how many times a second the lights' data goes out; with Art-Net or sACN the **universe** of DMX 1 is
  here too (Art-Net counts from 0, sACN from 1).
- **Own table** shows, instead of the mapping sheet, a row per patched channel: the light, what the channel does, and
  the message it goes out as, picked in three boxes: *Note*, *CC*, *Aftertouch* or *Off* (not sent; the row turns
  red), the MIDI channel, the number. The first time it starts as the numbering that was on, so you only change the
  rows your box does differently. **Fill** > *Notes* / *Control changes* number every row again from the boxes on the
  left (Hedron asks first). **Save** writes the table as a text file, one line per channel (`2/9, 14, cc, 20` is
  universe 2's channel 9 as CC 20 on MIDI channel 14; text after `#` is a note), and **Load** reads one back,
  also one written by hand from the box's manual (lines it can't read are listed). Picking Note + velocity again
  keeps the table for later.
- **Load** (in the MIDI out pane) reads a setup the DoReMiDi software exported into the table, and sends DMX exactly the way the
  box is set up.
- **Save** (in the MIDI out pane) writes a setup for every patched channel, to load into the box (then press *Set* in the DoReMiDi
  software).
- **Sheet**: every DMX channel and the MIDI message it's sent as. **Copy** puts it on the
  clipboard.
- **Export**: saves a note name file for your DAW; see [Note names in the MIDI editor](#note-names-in-the-midi-editor).

---

## 9. Troubleshooting

| Problem | Try |
|---|---|
| Lights don't react at all | Is **Lights out** (Lights page, the strip along the top) set to your interface? Is the small square next to the **Lights** bar in the header green? Is the DMX cable in the light's *DMX IN* (not *OUT*)? Is the light in DMX mode, not in a sound-to-light or auto program? |
| *NO DEVICE* with an Open DMX cable or DMX USB Pro | Plug it in again and press **Scan** (Lights page's strip; the device box says *None found* until it's there). On Windows, install the FTDI driver from ftdichip.com. A DMX USB Pro that doesn't answer like one is probably an Open DMX cable: pick *Open DMX*. |
| The wrong light comes on, or none | **Test each** (Lights > Patch): the address on the light's display and in the list must be the same. |
| A light shows odd colours, strobes or moves by itself | Its channel mode (on the light's own menu) doesn't match its type in the patch, or two lights' addresses overlap (Patch shows overlaps in red under the list). |
| The first lights work, the ones further down the chain don't | A cable or a light's *DMX OUT* in the chain. Try another cable. On a long chain, a DMX terminator in the last light's *DMX OUT* helps. |
| A moving head points the wrong way | Lights > Calibrate > **Heads**: **Set up** (step 5 for a mirrored head). |
| A moving head shows the wrong colour | Hedron doesn't know the head's colour wheel slots. Make its type again from a photo of its DMX chart (Lights > Patch > **Add** > **Photo**): the wheel's slots come along. Without them the wheel stays on white. |
| White looks blue on some lights | Lights > Calibrate > **Colour**, pick them, **Test** *White*, lower *Blue* under **What goes out**. |
| The lights come a little late against the sound | Lights > Calibrate, [Light timing](#light-timing). |
| The front is too hot (or the back too dim) in this room | Lights > Calibrate, [Brightness](#brightness-per-kind-of-light): the front down, the back up, for this place. |
| The beams miss the singer | Lights > Calibrate, [Head positions](#head-positions): aim each head at *Singer* here. |
| A flash pad seems not to work | It may be on another page: look for the orange dot on the page buttons. Right-click the pad: does it have lights? |
| Can't change a look | It's a factory look (locked): press **Copy to My looks** in the Library and change the copy. |
| No sound in the app | Press **Check gig** in the header: it says what's wrong and has the fix on the line. |
| The window is hard to read | The Settings page (F7), theme **Plain** (no scanlines or glow); in the plugin, Lights > Look and the theme button. |
| A Helix (or other device) switches presets when pressing play in REAPER | Turn off REAPER's *Chase MIDI note-on/CC/PC* option. |
| The lights' output says Off after loading a show | Set **Lights out** (Lights page) again. |
| Wrong song's looks in REAPER | The song is picked by CC 23. Start playback before the song's first part so the item sends it. |
| Stage mode PLAY does nothing in REAPER | REAPER's OSC isn't set up: see [Stage mode in REAPER](#stage-mode-in-reaper). |
| A pedal does nothing, or the song stops by itself | **Help > MIDI monitor...**: press the pedal and see what arrives and what Hedron did with it. *ignored: Helix echo* right after a snapshot change: use a MIDI Note command on the Helix. |
| Someone helps you from far away | **Help > Save a report...**: one zip with the set, the settings, the logs and the last MIDI messages, to send. |

---

## 10. Using Hedron inside REAPER

The Hedron plugin (VST3) runs on a track in REAPER. REAPER plays the songs; Hedron follows its playhead, its
regions and the MIDI on its own track, and sends the lights their DMX. Everything in chapters 3 to 8 works the same
in the plugin; this chapter is what only REAPER has. The app can also open your REAPER project and turn it into a set
([Setup](#setup-five-steps-once-per-computer), step 3), and save a set back as a REAPER project
([Back to REAPER](#back-to-reaper-save-as-a-reaper-project)).

### Setting up REAPER

**Once per computer**

1. Copy `Hedron.vst3` to `C:\Program Files\Common Files\VST3` (on a Mac: `~/Library/Audio/Plug-Ins/VST3`).
2. In REAPER, go to *Options > Preferences > Plug-ins > VST* and press *Re-scan*.
3. In REAPER, go to *Options* and turn **off** *Chase MIDI note-on/CC/PC/pitch in project playback*. If it's on, REAPER
   re-sends old MIDI every time you press play: a guitar modeller such as a Helix jumps to another snapshot, and the
   lights pick old parts.
4. Copy `Hedron.txt` (the note names) to REAPER's `MIDINoteNames` folder
   (`%APPDATA%\REAPER\MIDINoteNames` on Windows). See [Note names in the MIDI editor](#note-names-in-the-midi-editor).

**In your project**

1. Make a track for the lights and put **Hedron** on it (or start from the *Hedron starter* project, below).
2. Open Hedron (click the FX button on the track). Press **Load** on the Lights page's strip to open a light show (`.hedron`), for example
   `band-show.hedron` from the download, or build your own (chapters 3 to 8).
3. Set **Lights out** (the Lights page's strip) to how your lights are connected: an Open DMX cable, a DMX USB Pro, Art-Net or sACN, or *MIDI out of
   plugin* for a MIDI-to-DMX box (then the track's MIDI output goes to that box). The dot next to it turns green
   when the lights are getting data. Loading a show keeps your Lights out setting, unless the show file has its own
   output.

**Example: a DoReMiDi MIDI-to-DMX box** (the original band's setup)

1. Open the DoReMiDi software and load `Hedron box setup.txt`.
2. Press **Set**. The box only takes the setup after Set. Without it, nothing changes on the lights.
3. Universe 1 (the first DMX output) listens on MIDI channel 16, universe 2 (the second output) on channel 14.
4. In Hedron, **Lights out** is *MIDI out of plugin*, and the Hedron track's MIDI output goes to the box.

### Playing a show from REAPER

**Starting from scratch?** The download has a **Hedron starter** folder: an empty REAPER project with Hedron on a
track, the rig, the looks and the flash pads, but no songs. Open `Hedron starter.RPP`, drop a song on its audio track
and follow its `README.txt` (parts from markers, then flashes). It's also the folder to give someone who wants to try
Hedron. Or start in any REAPER project: put Hedron on a track and follow **Getting started** on the Show tab.

Hedron listens to the MIDI on its own track:

| MIDI | What it does |
|---|---|
| CC 23, value *n* | Picks song *n*+1 (value 0 = first song). VST3 plugins don't get program changes in REAPER, so this is the one to use. |
| Program change *n* | Also picks song *n*+1, where the host passes it on. |
| Note 0 (C-1) and up | Part 1, part 2, ... of the current song. |
| Note 96 (C7) and up | Flash pads 1 to 32 (all 48 if the first pad note is 80 or lower), held as long as the note. |
| CC 20 / CC 21 (64+) | Next / previous part. |
| CC 22 (64+) | Tap tempo. |
| CC 7 | Master. CC 8 (64+): blackout. |

All of these can be changed on the Lights page's **MIDI** section.

The generated shows put one MIDI item per song on the Hedron track. It sends the song (CC 23) again before every part,
so starting playback anywhere in the set picks the right song.

### Writing the cues from markers (no MIDI editing)

Instead of drawing the notes by hand, let REAPER write them from markers:

1. **Once:** in REAPER, *Actions > Show action list > New action > Load ReaScript*, pick
   `Hedron - write cues from markers.lua` (it comes with Hedron). Give it a shortcut if you like.
2. In Hedron, give the song its **parts** (Part 1 = Intro look, Part 2 = Verse look, ...).
3. In REAPER the song needs a **region** named like the song in Hedron's setlist. Put a **marker** where each part starts:
    - **unnamed** markers are taken in order: the first is Part 1, the next Part 2, ...
    - a marker named **exactly like a part** ("Chorus 2") uses that part
    - a marker named with a **number** ("3", "#3", "3 back to the riff") uses that part number, to go back to an earlier
      part; the markers after it carry on from there
    - markers starting with **!** are ignored (stop markers)
4. Put the edit cursor inside the song and run the action. It shows which marker gets which part; press OK.

It writes one MIDI item, *Hedron parts - song name*, on the Hedron track: the song select and the part's note at every
marker. Run it again after moving markers: it rewrites the part notes in the song's item (its own or the generated
one), and the **flash notes in it stay**. Flash pads aren't written; add them in the item by hand.

### Note names in the MIDI editor

So the MIDI editor shows *Part 3*, *Flash 5 Big hit* or *Next part* instead of note numbers:

1. On the Lights page's **MIDI** section press **Export** on the note sheet (or use the `Hedron.txt` that comes with the plugin).
2. In REAPER's MIDI editor: *File > Note/CC names > Load note/CC names from file* and pick it.
3. Set the editor to show names (*View > Mode: named notes*).

### Stage mode in REAPER

Press the **Stage mode** button in the header (or F12). The window takes the whole screen and turns into a few big controls: the song and part you're on, **PLAY /
STOP**, **<< SONG** and **SONG >>**, **< PART** and **PART >**, **STOP + BLACKOUT**, and the setlist (tap a song to go
there). REAPER keeps playing the tracks as always; Hedron tells it what to do.

- **Lock** makes the buttons ignore stray clicks (hold it for a second to unlock). The foot switch still works.
- **Foot switch / MIDI controller** (value 64 or more): CC 24 play/stop, CC 25 next song, CC 26 previous song, CC 27
  stop + blackout, CC 20/21 next/previous part. Change them on the Lights page's **MIDI** section.
- **Keys:** space = play/stop, left/right = song, up/down = part, Esc = leave stage mode.
- **STOP + BLACKOUT** stops REAPER and darkens the lights; press it again (LIGHTS ON) to bring them back.
- Going to another song stops REAPER first, then moves to the song, ready to play.

**Set up REAPER once (per laptop):**

1. REAPER: *Options > Preferences > Control/OSC/web*, press **Add**.
2. Control surface mode: **OSC (Open Sound Control)**. Device name: *Hedron*. Mode: **Local port [receive only]**.
   Local listen port: **8000** (the port on Hedron's MIDI section, **REAPER OSC**). Pattern config: **Default**. OK, then OK in Preferences.
3. The songs' **regions are numbered in setlist order**: region 1 is song 1, region 2 song 2, ... (REAPER shows the
   numbers in *View > Region/Marker Manager*).

If PLAY does nothing, the stage screen says *REAPER didn't start*: check those settings.

### Recording the gig in REAPER

With a mixer that works as an audio interface (USB), REAPER can record every channel while it plays the set.

**Set up once in the set project:**

1. Connect the mixer by USB and pick it as REAPER's audio device (*Preferences > Audio > Device*), with all its
   channels as inputs.
2. Add one track per mixer channel you want to keep (e.g. put them in a folder called *Recording*). Set each track's
   input to its mixer channel, and **arm** it (the red record button on the track).
3. *Preferences > Recording*: turn off the question after stopping (*prompt to save/delete/rename new files*), so no
   window pops up on stage. Record as WAV, 24 bit.
4. Check there's enough disk space: one hour of 16 channels at 48 kHz/24 bit is about 8 GB.

**On stage:** in Stage mode press **Record** (it turns red: *Record: on*), then **Play**. REAPER plays the
song and records the armed tracks; **STOP** ends the take. Every song becomes its own take, under the song. The
status shows **RECORDING** in red while it records. Record can only be switched while REAPER is stopped.

Only armed tracks are recorded: if nothing is armed, REAPER shows its record button but nothing is kept.

The Hedron app records by itself, without REAPER: see [Recording: REC](#recording-rec) (it also makes the drum stems
for the lights from a take).

### Example: how the original band's shows were made

This is how the band Hedron was built for makes its shows, with an AI assistant (Claude) and the tools in the
source code (`tools/autoshow`). You don't need any of it: **Make a starter light show** (the same section finding,
built into Hedron), **Parts from markers** and **Flashes from the drums** on the Timeline do the same inside Hedron. The assistant makes the **parts** of every song (where each section starts and
which look it gets); the **flashes are the band's**:

1. In the set project, put a **marker at the start of every part** and name it after the part, with how it should feel:
   *chorus, big and flowing*, *breakdown, dim*. Claude can also guess the markers first, then you correct them.
2. The markers for every song live in one REAPER project (a copy of the set). Correct them there and **save**.
3. Claude turns each marker into a part with a look and writes one MIDI item per song onto the Hedron track of the set
   project: the song and the part notes.
4. Add the flashes in that item: draw them in REAPER's MIDI editor (note 96 = flash pad 1, see the note names), or
   record them by playing the pads on a MIDI keyboard while the song runs. In parts where you flash, Claude can make the
   look rest the flashing lights nearly dark, so the flashes hit from dark.
5. When the parts are made again (new markers, other looks), the **flash notes already in the item stay**.

For the band's first set, the songs that had hand-made light tracks before Hedron were rebuilt from them, flashes included
(`tools/autoshow/transcribe.py`); the songs that never had a show only got parts.

---

ASIO is a registered trademark of Steinberg Media Technologies GmbH.  
ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.
