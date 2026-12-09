# Hedron manual

Hedron is the band's light show plugin. It runs on its own track in REAPER, follows the songs and the click, and sends
the lights' DMX values as MIDI to the DoReMiDi box, which drives the lights.

The show is built like a setlist: **songs** are made of **parts** (Intro, Verse, Chorus...). Each part points at a
**look** from the **library** (128 looks, banks A to H). **Flash pads** put short hits on top, like a kick flash or a
strobe. During a show, a MIDI item on the Hedron track picks the song, the parts and the flashes, all in time with the
click.

---

## 1. Setting up at the rehearsal space

**Once per laptop**

1. Copy `Hedron.vst3` to `C:\Program Files\Common Files\VST3` (on a Mac: `~/Library/Audio/Plug-Ins/VST3`).
2. In REAPER, go to *Options > Preferences > Plug-ins > VST* and press *Re-scan*.
3. In REAPER, go to *Options* and turn **off** *Chase MIDI note-on/CC/PC/pitch in project playback*. If it's on, REAPER
   re-sends old MIDI every time you press play: the Helix jumps to another snapshot and lights pick old parts.
4. Copy `Hedron.txt` (the note names) to REAPER's `MIDINoteNames` folder
   (`%APPDATA%\REAPER\MIDINoteNames` on Windows). See [Note names in the MIDI editor](#note-names-in-the-midi-editor).

**The DoReMiDi box**

1. Open the DoReMiDi software and load `Hedron box setup.txt`.
2. Press **Set**. The box only takes the setup after Set. Without it, nothing changes on the lights.
3. Universe 1 (the first DMX output) listens on MIDI channel 16, universe 2 (the second output) on channel 14.

**In the set project**

1. The **Hedron** track has Hedron on it. Its MIDI output goes to the DoReMiDi box.
2. Open Hedron (click the FX button on the track), then press **Load** and pick `band-show.hedron`.
3. Set **OUT** to *MIDI out of plugin*. The dot next to it turns green (ONLINE) when lights are getting data.
   Loading a show keeps your OUT setting, unless the show file has its own output.

---

## 2. The window

**The header** is always there:

| Control | What it does |
|---|---|
| **OUT** | Where the lights' data goes: *MIDI out of plugin* (to the DoReMiDi box through REAPER), a MIDI device, an Enttec Open DMX cable, an *Enttec DMX USB Pro*, *Art-Net* or *sACN* over the network (a venue's lights, see [A venue's own lights](#rigs-other-lights-at-another-place)), or Off. The dot is green when it's working; hover over the status for details. |
| **BPM / TAP** | The tempo. *HOST* means it follows REAPER. Tap **TAP** twice or more on the beat to use your own tempo. |
| **Master** | Overall brightness. |
| **BLACKOUT** | Everything dark, right now. |
| **Save / Load** | Saves or opens a show file (`.hedron`). REAPER also saves the show in the project by itself. |

**The tabs:** F1 Show, F2 Timeline, F3 Patch, F4 Look, F5 Calibrate, F6 MIDI, F7 Help. The F keys on the keyboard switch
between them.

**Full screen:** the **Full** button at the right end of the tabs (or **F11**) puts Hedron over the whole screen it's
on. **Esc**, F11 or the button (now *Back*) brings it back into REAPER's plugin window, which says where Hedron went
meanwhile. While it's full screen REAPER doesn't get the keys, so Hedron passes on the ones that matter: **Space** plays
and stops, **Cmd/Ctrl+Z** undoes (Shift: redo), **Cmd/Ctrl+S** saves the project.

**Help:** this manual is built into Hedron, on the **Help** tab (F7), with the contents on the left. The *Help* buttons
on the Calibrate and Patch tabs open it at the right section.

**Updates:** when there's internet, Hedron looks for a new version when it opens. If there is one, an **Update** button
shows in the header. On the Help tab (under the contents) press **Get build ...**: the download page opens in the
browser; install the new build from there as you did the first time. (Builds that come with their files say
**Install update** instead: it puts the new version in place, on Windows after you allow it, and REAPER uses it once
restarted.) *Check for updates* looks again by hand.

**Source code and builds:** Hedron is free software (GNU AGPLv3); its source code is at
https://github.com/baendrmedia/hedron, free to build yourself. The ready-made builds on the download page (https://baendr.gumroad.com/l/wzhslk) are
what supports the project. **About Hedron** (Mac: the Hedron menu; Windows: File) shows the build, the licence and where
the source is.

**Two themes:** *Terminal* (the amber CRT look) and *Glass* (dark liquid glass: clear rounded panels and buttons, the
system font, easier to read). Switch on the **Look** tab, top right. The choice is saved on the
computer, not in the show.

---

## 3. Show tab: songs, parts, looks and flashes

### Setlist and parts

- **Getting started**: while a song has no parts, the parts area shows the steps from nothing to a show (your lights,
  a song, its parts, flashes, real lights), ticked off as you do them. Click a step to go to its tab; *Hide these
  steps* puts them away for good.
- **Setlist** (top left): the songs. In REAPER a song **is a region**: the setlist follows the project's regions. Each
  song is matched to its region once: the same name, else a name that starts the other ("Whispers" and "Whispers in
  the Void"), else the region in the same place in the set; matching renames nothing. A region with no song shows up as
  a new song (at the end of the list); renaming a region afterwards renames its song, and renaming a song here renames
  its region. *Up/Down* moves a song in the list.
- **+ Song** in REAPER: select the song's audio in REAPER first (or put REAPER's cursor in it). Hedron asks for the
  name (the file's, to start with) and the **count-in**: the region starts that many bars before the bar the audio
  starts in (none, 1, 2 or 4 bars; **2** unless you pick another, and your pick is remembered). Then the region is
  there and the song is in the setlist. If the audio starts too early in the project for the whole count-in, Hedron
  says so: move the audio later and drag the region's start back. Without audio it says how, and can add an
  empty song anyway. *Delete* also removes the song's region (the audio and MIDI stay).
- **Parts** (below): the parts of the selected song. Click a part to go there. Drag parts to reorder them.
- **NEXT >>** and **<< PREV** step through the parts by hand (also MIDI CC 20 and 21, for a foot switch).

### Library (looks)

Press **Library** to open the looks next to the setlist. There are two sets, switched at the top of the library:

- **Factory**: the 128 looks that come with Hedron (and with the generated shows). They're **locked**, because
  regenerating the shows replaces them: you can use them, but not change them.
- **My looks**: 128 slots of your own. Nothing overwrites them: not loading the band show, not regenerating the shows.

Banks A to H hold 16 looks each.

- Click a look to see it; in My looks (or with *Edit factory* on) change it in the **Channels** panel on the right.
- **To change a factory look**, press **Copy to My looks** (or right-click it). The copy opens in My looks, ready to
  change, and the factory look stays as it was.
- An empty My looks slot: click it, select lights and set channels, and it becomes a look. Give it a name.
- **Drag a look into a song's parts** (or onto a flash pad) to use it there; My looks work everywhere a look does.
- Right-click a look for *Copy*, *Paste*, *Duplicate to next pad* and *Clear*.
- **Fade in**: how long the change into this look takes, in milliseconds or as a note value that follows the tempo.
- **Edit factory** unlocks the factory looks, if you really want to change one there. A factory look you change this
  way stays exactly as you made it and no longer follows your rig (see below).

**Factory looks follow your rig.** The factory looks and flash pads aren't stored as fixed channel values but as what
they're meant to do: "front lights red, left side", "heads sway on the drummer", "chase across the stage". Hedron
builds them for the lights you've patched, and builds them again whenever you change the patch. So they work with
different lights too:

- Lights without a dimmer get the brightness through their colours.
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

Each light's **Role** (Patch tab) says what the looks use it as. *Auto* works it out from the type and the place on
stage, which is right most of the time.

**My looks follow the rig too.** When you make or change one of My looks, Hedron reads what it does, light by light:
the colour (exactly the one you set), how bright, the other channels (strobe, program, gobo, prism, where the heads
point) and the effects (a chase that runs across the stage is kept as a chase across the stage). Then it builds the
look again from what it read and compares the two:

- **Follows the rig** (the line under the look's name): it comes out the same, so Hedron can build it for other
  lights too: another place's rig, a light you moved or added. On the lights you made it on nothing changes.
- **Made for this rig:** and why, for example *the two left front lights differ* (two lights of the same kind on the
  same side set differently) or *Bar L has channels only that light knows* (a pixel bar's second segment): Hedron
  can't say that for other lights, so the look stays exactly as you made it, for this rig. On another rig Hedron
  plays the closest version it could read.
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
- Where the heads point comes over as it is: heads in another room need their own calibrating (Calibrate tab).
- Lights the other rig doesn't have: the nearest ones it has (no bars: the front lights; a look only for moving
  heads goes to the lights that stand in for them, as with the factory looks), but never over lights the look
  already lights itself (front red, bars blue, no bars: the front stays red; front off, bars blue: the front goes
  blue).

**Editing a look:** click lights in the stage view (shift-click adds more), then set their channels in the Channels
panel. The colour swatches set a colour in one click; *Full* and *Off* set the selected channels; *FX* makes a channel
move with the tempo (pulse, chase, strobe...; *Fade, then off* fades out over the first half of each cycle and stays
dark for the second: a moving head lit going one way and dark coming back, like the **Heads dive** pad in the band
shows: the heads swing from up to over the audience every 2 beats, fading out on the way down, dark on the way up). *Spread phase* staggers an effect across the selected lights, which turns
it into a chase.

### Flash pads

There are **48 flash pads**, under the stage view, **8 per page**. The page buttons (1-8 ... 41-48) switch pages. A
page button gets an orange dot when a pad on that page is on, so a flash from MIDI on another page is never invisible.

- **Hold** a pad to flash it.
- **Drag a look** from the library onto a pad to set it up. It takes the selected lights, or all of them.
- **Right-click** a pad for:
  - **Use the selected lights / all lights**: which lights the flash takes over.
  - **Latch (L)**: press on, press again off, instead of only while held.
  - **Bump (B)**: only the brightness goes up; the lights keep the colours of the look that's on. Good for drum hits.
    A light with a dimmer only gets brighter in whatever colour it has (a dark light stays dark). Lights without a
    dimmer channel (cheap RGB pars) get their colour pushed up to full instead, and so that the hit shows on them too:
    one that's dark flashes in the pad's own look (white for the drum pads), one that's already at full flashes
    halfway toward the pad's colour (a whiter hit).
  - **Fade out after release (F)**: the flash fades out over some beats instead of cutting off.
  - **Takes from its lights**: everything (default), or only part of them, so pads can be layered on the moving heads:
    **only where they point (P)** (pan/tilt), **colour, brightness and gobo but not where they point (C)**, or
    **only gobo and prism (G)**. Hold *Heads cross* + *Heads red* + *Gobo star* together and you get red stars crossing
    above the drummer. A pad further right wins where two pads take the same channel.
  - **Rename**, **Clear**.
- Each pad shows its number and its MIDI note (pad 1 = C7 = note 96, unless the MIDI tab moves the first pad note: the
  Banshee show starts at G#5 = note 80 so all 48 pads have a note). Hover over a pad to see what it's set to.

---

## 4. Playing a show from REAPER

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

All of these can be changed on the **MIDI** tab.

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

1. On the **MIDI** tab press **Export note names** (or use the `Hedron.txt` that comes with the plugin).
2. In REAPER's MIDI editor: *File > Note/CC names > Load note/CC names from file* and pick it.
3. Set the editor to show names (*View > Mode: named notes*).

### Timeline tab: the song as lights

The **Timeline** tab (F2) shows the song the way the lights see it, read straight from the MIDI items on the Hedron track:

- **Ruler:** REAPER's bars, the song regions (top) and the part markers.
- **Parts:** each part as a block from its note to the next one, named like on the Show tab and coloured by its look.
  The part that's playing has an orange frame.
- **One row per flash pad**, with every flash note as a bar, grouped by the lights they hit: a header per group
  (named after your lights without the side, so *Drum L* and *Drum R* make *Drum*), pads on three or more groups under
  *All lights*. Pads that only change the brightness ("bright") take the colour of the part they're in. Muted notes
  are drawn as outlines. Hover over anything for its name and bar.

**The toolbar** (one row): the tools as icons (select, draw, paint, erase; hover for their keys), the paint pattern
(only while Paint is picked), **Link**, the record button with its menu, **Mark**, the **Song** menu (*Parts from
markers*), undo and redo, and the **Stage** menu. Left of the ruler: the bar the playhead is in, **Follow** and the
**Grid**; above the pad names: which **Pads** have rows. Messages show for a few seconds at the bottom of the timeline.

It follows REAPER's playhead (**Follow**; scrolling or dragging while it plays turns that off). Getting around:

| | |
|---|---|
| **Middle mouse button** | grab the timeline and move it, sideways and up/down (the hand) |
| **Scroll** | the pad rows up and down (sideways when they all fit) |
| **Shift + scroll** / trackpad sideways | along the song |
| **Cmd/Ctrl + scroll**, pinch | zoom in and out along the song |
| **Alt + scroll** | taller or shorter pad rows |
| **Grid** | the grid size (1 bar to 1/32, triplets, or *Adaptive*, which gets finer as you zoom in) |
| **F** | fit the song under the playhead |
| **I** / **O** | in and out: REAPER's time selection starts / ends at the playhead (the edit cursor when stopped), on the grid |
| **H** | Flashes from the drums again with the last settings, on the time selection if there is one |
| **Esc** | let go of the picked hits or parts; with nothing picked, clear the time selection |
| **Right-click the ruler** | whole song, zoom, row height, follow |
| **Pads** | every pad, only the ones the set uses, or one group of lights |

A **click** moves REAPER's cursor there, snapped to the grid (hold Alt for no snapping). While REAPER is stopped the
lights also switch to the part you clicked, so you can see it.

The **Stage** menu shows the stage view next to the timeline (drag the bar between them to share the room), in a
window of its own (for example on a second screen; close that window to dock it back), or not at all. Hedron
remembers it.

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
fires its pad, so you see it on the stage (while REAPER is stopped). A hit's length is how long a pad stays on; a
latching pad switches on and off with each hit.

With hits selected, a small bar shows above them: **Cut**, **Copy**, **Repeat** (the selection again right after
itself, in whole bars) and **To repeats**. **V** pastes what you copied at REAPER's cursor (click the ruler to put it). Hits have to be inside a song's MIDI item; ones outside are
left out (the timeline says how many).

**Undo:** one Undo for both. **Cmd/Ctrl+Z** anywhere in REAPER (or *Edit > Undo*) takes back the newest change in the
project, whether it was made in the timeline or in REAPER, and **Cmd/Ctrl+Shift+Z** redoes. Hedron's undo and redo
arrows, Z and Y do the same. (REAPER keeps no undo steps of its own for what a plugin changes, so Hedron keeps them and
catches REAPER's Undo when its change is the newest.) REAPER's undo history window doesn't list the timeline's
changes. The project is marked as changed after every edit, so REAPER asks to save.

**Parts from markers (the quick start).** Put a REAPER marker where each part of the song starts and name it with a
few words, then put REAPER's cursor in the song and choose **Song > Parts from markers**. Hedron fills the song's part list,
gives every part a look and writes the part notes (your flash notes stay). One click of Undo takes it all back.

| In the marker | What it does | Examples |
|---|---|---|
| a number 1-5 | the energy (also e1-e5) | `Intro 1`, `Chorus 4` |
| colours | red, orange, blue, purple, teal, white, warm (also rot, blau, lila, weiss) | `Verse 2 red`, `Chorus 4 blue white` |
| movement | breathe, pulse, chase, strobe, swap, build-up, still | `Bridge 3 chase` |
| chase direction | left to right, right to left, outside in, inside out | `Drop 5 chase outside in` |
| speed | slow, fast | `Outro 1 slow` |
| lights | drums, front (tops), bars, ignition, heads, no heads | `Break 2 drums red` |
| moving heads | sweep, circle, nod, up, cross, audience, gobo, prism | `Solo 5 heads circle gobo` |
| dark | a dimmer version | `Intro 1 dark` |
| a look's name | that look | `Outro 2 galaxy` |

Everything else is the part's name. Markers with the same words are the same part, so every `Chorus 4` plays one
part (and **Link** works on them).

How it chooses: from the library first, else it makes a look to order (stored in My looks, marked as made
automatically; when My looks is full it reuses automatic looks nothing uses any more, never your own). It prefers
**looks that move**: calm parts breathe a little with the phase spread across the stage, louder ones pulse and chase,
the loudest chase fast or strobe. A static look only when the marker says `still`. Without colours the song gets two
of the band's colours, picked from its name; calm parts lead with the second. Two different parts in a row never get
the same look. Not what you wanted? Double-click the part:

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
  mic, the overheads (in the app: the drum stems from a recording, see section 11). Every hit on its own track is that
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

- **Patterns:** the menu next to the tools picks what **Paint** lays down: a hit on every grid step, or a rhythm
  (the downbeat, 1 and 3, backbeat, quarters, 8ths, offbeat 8ths, 16ths, gallop, push, dotted 8ths). Painting with a
  rhythm lays it bar by bar over where you drag.
- **Link:** while it's on, hits you add, move or take out in a part change the same way every other time that part
  comes in the song, at the same place from the part's start. It works where the song uses the same part more than
  once (make a later chorus play the first chorus's part with *Play another part here*). Undo takes all of it back.
- **To repeats** (on the selection bar): copies the selected hits into every other time their part comes in the song.
- **Every other down** (on the selection bar, or **A**): every other selected hit (the 2nd, 4th, ... in time) moves one
  row down, so a run of hits alternates between two pads (left / right, drums / tops).
- **Record** (the red dot): record the pads while REAPER plays. Press it: from a stop REAPER counts in one bar and plays. Play
  the pads by holding their names in the timeline, or with a MIDI pad controller on Hedron's track (arm the track and
  turn on input monitoring). The take shows in red; press it again (or stop REAPER) and it's written as one step
  you can undo. In its menu (the small triangle): **Quantize** snaps the hits to the grid (*Adaptive* records on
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

It needs Hedron as a **VST3 in REAPER**; in other hosts and the standalone app the tab says so.

### Stage mode: big buttons for the gig

Press **Stage** in the header (or F12). The window turns into a few big controls: the song and part you're on, **PLAY /
STOP**, **<< SONG** and **SONG >>**, **< PART** and **PART >**, **STOP + BLACKOUT**, and the setlist (tap a song to go
there). REAPER keeps playing the tracks as always; Hedron tells it what to do.

- **Lock** makes the buttons ignore stray clicks (hold it for a second to unlock). The foot switch still works.
- **Foot switch / MIDI controller** (value 64 or more): CC 24 play/stop, CC 25 next song, CC 26 previous song, CC 27
  stop + blackout, CC 20/21 next/previous part. Change them on the MIDI tab.
- **Keys:** space = play/stop, left/right = song, up/down = part, Esc = leave stage mode.
- **STOP + BLACKOUT** stops REAPER and darkens the lights; press it again (LIGHTS BACK ON) to bring them back.
- Going to another song stops REAPER first, then moves to the song, ready to play.

**Set up REAPER once (per laptop):**

1. REAPER: *Options > Preferences > Control/OSC/web*, press **Add**.
2. Control surface mode: **OSC (Open Sound Control)**. Device name: *Hedron*. Mode: **Local port [receive only]**.
   Local listen port: **8000** (the port on Hedron's MIDI tab). Pattern config: **Default**. OK, then OK in Preferences.
3. The songs' **regions are numbered in setlist order**: region 1 is song 1, region 2 song 2, ... (REAPER shows the
   numbers in *View > Region/Marker Manager*).

If PLAY does nothing, the stage screen says *REAPER didn't start*: check those settings.

### Recording the gig (multitrack from the mixer)

With a mixer that works as an audio interface (USB), REAPER can record every channel while it plays the set.

**Set up once in the set project:**

1. Connect the mixer by USB and pick it as REAPER's audio device (*Preferences > Audio > Device*), with all its
   channels as inputs.
2. Add one track per mixer channel you want to keep (e.g. put them in a folder called *Recording*). Set each track's
   input to its mixer channel, and **arm** it (the red record button on the track).
3. *Preferences > Recording*: turn off the question after stopping (*prompt to save/delete/rename new files*), so no
   window pops up on stage. Record as WAV, 24 bit.
4. Check there's enough disk space: one hour of 16 channels at 48 kHz/24 bit is about 8 GB.

**On stage:** in stage mode press **Record** (it turns red: *Record: ON*), then **PLAY + REC**. REAPER plays the
song and records the armed tracks; **STOP** ends the take. Every song becomes its own take, under the song. The
status shows **RECORDING** in red while it records. Record can only be switched while REAPER is stopped.

Only armed tracks are recorded: if nothing is armed, REAPER shows its record button but nothing is kept.

The Hedron app records by itself, without REAPER: see *Recording: REC* in section 11 (it also makes the drum stems
for the lights from a take).

---

## 5. Patch tab: the lights and their types

In the Hedron app the Patch section starts with **Light rig**: a set can hold the lights of several rooms, and each
place plays with its own (see [Rigs: other lights at another place](#rigs-other-lights-at-another-place)).

### Fixtures

The list shows every light, its type and its DMX addresses. `2/9` means universe 2 (the box's second output), address 9.

- Select a light to change its name, type, address, universe and how it's drawn (beam angle, size, rotation, *Faces
  the audience*, *On a stand*).
- **Faces the audience** / **Faces the band**: how the stage view draws a light that doesn't shine down onto the stage.
  *Faces the audience* (behind the band, pointing out): a glowing face. *Faces the band* (in front of the stage, a
  front wash on the floor or on stands, pointing back): seen from behind, with its light washing over the band, the
  drum kit and the floor where it aims (*Aim* turns it left or right). Place it low in the stage view, in front.
- **House light**: the light's colour stays a warm white whatever the looks and flashes do; only how bright it is
  follows the show (its dimmer channel, or for a light without one its overall level). No strobe, no colour changes.
  Made for front lights that light the band like house lights.
- **Role**: what the factory looks use the light as: *Front*, *Back (behind the drummer)*, *Bar*, *Moving head* or
  *Centre*. *Auto* picks it from the type and where the light stands, and shows what it picked. The list shows each
  light's role and side (L, R); left and right come from the light's place in the stage view, so drag the lights to
  where they really are.
- **Add fixtures**: pick a type, how many, the start address and a name. Several lights get numbered and placed in a row.
- **Duplicate** copies the selected lights to the next free addresses. **Delete** removes them.
- **Test each light** (above the list): one light after the other goes white for a moment, gets picked in the list and
  is named with its DMX address ("RGBW Par 3 (DMX 9-12)"). Walk the rig and check that the right light comes on.
  Press it again to stop (it also stops when you leave the tab).
- Problems (overlapping addresses, lights past 512) show in red under the list.

### Finding your light in the fixture library

Before typing channels by hand, look the light up: under **Fixture types** press **From library...**. It searches the
Open Fixture Library (open-fixture-library.org), a free collection of over 600 lights made by lighting people.

1. Search for the maker or the model ("stairville par", "moving head").
2. Pick the light, then the **mode** that matches the light's own menu (e.g. *14-channel*).
3. Check the channel list and the notes (e.g. a channel that is dimmer and strobe in one), press **Use this**.
4. The channels land in the editor: compare them with the manual, then **Save as new type**.

The whole library is built into Hedron, so it works without internet (at rehearsal too). With internet, Hedron also
looks for lights added since (every two weeks at most). Cheap lights are often sold under many names, so yours may not
be there: then make the type by hand or from a photo of its DMX chart, below.

### Making your own fixture type

Every light has a DMX chart in its manual (sometimes called *DMX channel table*). Set the light to a channel mode
(e.g. "8CH"), then:

1. Under **Fixture types**, press **New**.
2. Give it a **name**, e.g. *Cheap spot (8ch)*, and pick what it **looks like** in the stage view (par, bar, moving
   head...).
3. Set one row per channel, **in the order of the manual's chart**: channel 1 first. Pick what each channel does from
   the drop-down. *+ Add channel* adds a row; *Up* / *Down* move it; *X* removes it.
4. Anything Hedron doesn't know (macros, gobo rotation, auto programs) is **Generic**: it stays at 0 unless a look
   sets it.
5. **Program / mode** channels must usually be 0 for DMX control. Hedron keeps them at 0.
6. Press **Save as new type**. It now shows up under *Add fixtures*.

To change an existing type, pick it, change it and press **Save type**; every light of that type follows. *As text...*
lets you type or paste the list instead (`Dimmer, Red, Green, Blue, Strobe`).

**From a photo of the DMX chart.** Instead of setting the rows by hand, press **From a photo of its DMX chart...** (or
drop the photo on the Patch tab) and pick a photo of the chart: straight from the phone (HEIC works on the Mac), a
screenshot of the manual, or on the Mac the manual's PDF (Hedron looks for the page with the chart). The computer reads
the text itself: on the Mac with its own text recognition, on Windows with Windows' own, on Linux with the free program
*tesseract*. Nothing is sent anywhere, it works without internet. Hedron then shows the photo beside what it made of it:

- the type's **name** (from the chart's heading) and what it **looks like**;
- the **mode**, if the chart has several (side by side, "3CH | 4CH | 8CH", or one under the other): Hedron picks the one
  with the most channels, pick the one your light is set to;
- one row per channel: the words it read, the values' ranges, and what the channel is in Hedron. Orange rows say
  *Hedron wasn't sure*: a channel number it couldn't read, a word it doesn't know, or two things in one channel (dimmer
  and strobe). On the photo, a frame shows where it read each channel's number; click the photo to zoom in.

Check every row against the chart, change what's wrong, then press **Add the type**. It's then in the type list like
one you made by hand. A colour wheel's slots (white 0-9, red 10-19...) come along, so a look's colour finds its slot;
other ranges (strobe off at 0-10) are shown to check, Hedron doesn't keep them. If Hedron finds no chart, take the photo
again: straight on, close enough that the chart fills the picture, in good light, no shadow across the table.

---

## 6. Look tab: the stage view

- Colours of the background, floor and truss; glow, beam length and width, fixture size, haze.
- Show or hide names, DMX addresses, beams, the truss and the drum kit; the CRT screen effect (Terminal theme only).
- **The drum kit** stands where a right-handed drummer's kit would, seen from the audience: hi-hat and snare on the
  right, floor tom and ride on the left. *Left-handed drummer* turns it round. **Kick logo...** puts your band's logo
  on the kick drum's front head (a PNG or JPG; a transparent PNG looks best). It's saved in the show, so it travels with
  the project; press the button again for another logo or to take it off.
- **Layout**: select lights and press *Line up*, *Arc*, *Two rows* or *Put on floor*; or turn on *Edit layout* and drag
  them. The selected light's panel on the left sets its angle, size and stand.
- **Theme**: *Terminal* or *Glass*, top right. In Glass, *Lights glow through the window* lets the light of the stage
  view spill softly onto the panels around it, in the colours of the lights that are on (white lights, white shine).
  Flashes become a soft pulse, so it never flickers or gets in the way of reading. Turn it off here for a calm window.

---

## 7. Calibrate tab: making the real lights match

Do this once at the rehearsal space with the lights on, after the lights were moved or swapped. It's saved in the show.

### Light timing

If the real lights come a little late against the sound (the box, the cable, slow fixtures), or early, move **Lights**
under *Light timing*: left makes them earlier, right later, up to 250 ms either way (double-click: back to 0). The stage
view stays with the sound; only what goes to the lights moves. The setting is saved with the show's output.

- **Later** is simple: Hedron holds what it sends back by that much.
- **Earlier** works through REAPER's plug-in delay compensation: Hedron tells REAPER it has that much delay, so REAPER
  plays it the song that much ahead and holds the other tracks back to match. Everything played from the project
  stays in time; what you monitor live through REAPER comes that much later too, so keep it small.

To set it: play a part with hard flashes on the kick and watch the drum pars against the kick on the PA; move the
slider until they land together.

**Stage view** (the slider under it) moves only the stage view, the pad buttons and Stage mode's song and part, up to
250 ms either way; the lights don't change. REAPER works ahead of what you hear (up to about 200 ms, its "anticipative
FX processing"), so while REAPER plays, Hedron shows what it worked out for the moment you're hearing. If it still looks
early or late on a computer (a screen or audio interface with its own delay), move it. Stopping or pausing takes the
pads, their fade-outs and the part back to where REAPER stopped, so a flash just after that point doesn't show.

**Strobes and flashes keep an even beat.** The lights get about 40 frames a second, but a light that jumps (a strobe
or flash switching on or off) goes out at once, so a fast strobe look flashes evenly. The stage view shows 60 pictures a
second while the song plays (30 when stopped).

### Aligning the moving heads

The looks are written for heads that point straight up at "centre". Real heads are mounted differently, and one may
be mirrored in its own menu. The alignment makes each real head point where the stage view shows it.

1. On the **Calibrate** tab, under *Align moving heads*, press the head's button (e.g. *Head L*).
2. **Step 1, straight up:** use the **Tilt** buttons (-10, -1, +1, +10) until the real beam points straight up
   (straight down if the head hangs). Press **Next**.
3. **Step 2, towards the audience:** the head leans forward. Use the **Pan** buttons until the beam leans straight
   at the audience, the middle of the room. If it leans backwards, press **Turn round 180**. Press **Next**.
4. **Step 3, left or right:** the head leans to one side. Look at the stage view: does the real beam lean to the same
   side (seen from the audience)? Press **Yes, same side** or **No, the other side**. *No* flips the head's pan
   direction; this is what fixes a head that's mirrored in its own menu. Check again.
5. **Done:** the head sweeps side to side; the real beam and the stage view should move together. Press **Finish**,
   then do the other head.

The offsets show under the buttons (*Pan offset +12, tilt offset -5, pan flipped*).

### Colour and limits (Fine tuning)

Select lights in the stage view, turn on **Test the selected lights** and pick *White*, *Red*, *Green*, *Blue* or
*Position*.

- **Colour out**: if *White* looks blue or pink on a light, lower the channel that's too strong until it looks white.
  *Max dimmer* caps a light that's too bright.
- **Pan / tilt limits** keep a head from pointing somewhere it shouldn't (into the audience's eyes, at the ceiling).
- **Pan / tilt range** (from the head's manual, e.g. 540 and 270 degrees) only changes how the stage view draws the
  beam.
- **Copy to all "type"** copies the selected light's calibration to every light of its type.

---

## 8. MIDI tab

**MIDI in:** which channel Hedron listens on, whether notes pick parts or library looks, and the note and CC numbers
from the table in [section 4](#4-playing-a-show-from-reaper). *Tempo*: follow REAPER, or use the tapped/typed tempo.

**MIDI out (to the DMX box):** how DMX is sent as MIDI. With the band's box: *Note + velocity*, first MIDI channel
16, universe 2 on channel 14.

- **Send DMX as:** *Note + velocity* (each DMX channel a note, the level its velocity) or *Control change* (each a CC,
  the level its value), numbered from the boxes below; or **Own table (per channel)**, for a MIDI-to-DMX box with its
  own layout.
- **Own table** shows, instead of the mapping sheet, a row per patched channel: the light, what the channel does, and
  the message it goes out as, picked in three boxes: *Note*, *CC*, *Aftertouch* or *Off* (not sent; the row turns
  red), the MIDI channel, the number. The first time it starts as the numbering that was on, so you only change the
  rows your box does differently. **Fill with notes** / **Fill with CCs** number every row again from the boxes on the
  left (Hedron asks first). **Save table...** writes it as a text file, one line per channel (`2/9, 14, cc, 20` is
  universe 2's channel 9 as CC 20 on MIDI channel 14; text after `#` is a note), and **Load table...** reads one back,
  also one written by hand from the box's manual (lines it can't read are listed). Picking Note + velocity again
  keeps the table for later.
- **Load box setup** reads a setup the DoReMiDi software exported into the table, and sends DMX exactly the way the
  box is set up.
- **Save box setup** writes a setup for every patched channel, to load into the box (then press *Set* in the DoReMiDi
  software).
- **Mapping sheet**: every DMX channel and the MIDI message it's sent as. *Copy mapping sheet* puts it on the
  clipboard.
- **Export note names**: see [Note names in the MIDI editor](#note-names-in-the-midi-editor).

---

## 9. Generated shows (how the band's shows are made)

Claude makes the **parts** of every song (where each section starts and which look it gets); the **flashes are yours**:

1. In the set project, put a **marker at the start of every part** and name it after the part, with how it should feel:
   *chorus, big and flowing*, *breakdown, dark*. Claude can also guess the markers first, then you correct them.
2. The markers for every song live in `Documents/StageLights/Hedron markers.RPP` (a Mac copy of the set). Correct them
   there and **save**.
3. Claude turns each marker into a part with a look and writes one MIDI item per song onto the Hedron track of the set
   project: the song and the part notes.
4. Add the flashes in that item: draw them in REAPER's MIDI editor (note 96 = flash pad 1, see the note names), or
   record them by playing the pads on a MIDI keyboard while the song runs. In parts where you flash, Claude can make the
   look rest the flashing lights nearly dark, so the flashes hit from dark.
5. When the parts are made again (new markers, other looks), the **flash notes already in the item stay**.

For Banshee, the songs that had hand-made light tracks before Hedron were rebuilt from them, flashes included
(`tools/autoshow/transcribe.py`); the songs that never had a show only got parts.

---

## 10. Troubleshooting

| Problem | Try |
|---|---|
| Lights don't react at all | Is **OUT** set and the dot green? Is the Hedron track's MIDI output going to the DoReMiDi box? Was the box setup loaded and **Set** pressed? |
| The status says OFF after loading a show | Set **OUT** again (*MIDI out of plugin*). |
| Helix switches presets when pressing play | Turn off REAPER's *Chase MIDI note-on/CC/PC* option. |
| Wrong song's looks | The song is picked by CC 23. Start playback before the song's first part so the item sends it. |
| A moving head points the wrong way | Calibrate tab, **Align moving heads**, especially step 3 for a mirrored head. |
| Moving head shows the wrong colour | The head's colour wheel slots differ: tell Claude which DMX value shows which colour. |
| White looks blue on the drum pars | Calibrate tab, select them, Test *White*, lower Blue under *Colour out*. |
| A flash pad seems not to work | It may be on another page: look for the orange dot on the page buttons. Right-click the pad: does it have lights? |
| The window is hard to read | Look tab, theme **Glass**. |
| Stage mode PLAY does nothing | REAPER's OSC isn't set up: see [Stage mode](#stage-mode-big-buttons-for-the-gig). |
| Can't change a look | It's a factory look (locked): press **Copy to My looks** in the Library and change the copy. |

---

## 11. The Hedron app: a show without REAPER

The Hedron app plays the whole set by itself: open the set, press **PLAY**, and the backing tracks, samples, click,
spoken cues, the MIDI for the Helix units and the lights all run from one clock. It's the same Hedron (every tab in
this manual works the same; the plugin's Patch, Look, Calibrate and MIDI tabs are the sections of the app's **Lights**
tab, and Look is called **Layout** there), with one more tab in front, **F1 Set**, a **Mixer** tab for the in-ear
mixes on the X32 or XR18, and a transport bar along the bottom. REAPER isn't needed, and your REAPER projects aren't changed.

The words this section uses, always for the same thing:

| Word | What it is |
|---|---|
| **set** | Everything you play: the songs in order, with their tracks, MIDI changes and light show. One `.hedronset` file; **Save as** puts it in a folder with a copy of every audio file it plays. |
| **songs** | The list of songs of the set, on every screen. |
| **track** | One row of the set: an audio track (its sounds in every song), a track for a device (MIDI), or Hedron's own track for the lights. |
| **role** | What an audio track is: *Backing track*, *Original song*, *Samples*, *Click*, *Cues* or *Other*. The role decides where it plays. |
| **place** | Where you play: which output each role goes to there, and the audio interface you play on there. *Rehearsal X32*, *Concert (2 outputs)*, *Laptop*. |
| **output** | One of the audio interface's outputs. |
| **device** | A MIDI thing: a Helix, the lights' box, a foot switch, a pad controller. |
| **changes** | What a track for a device sends in a song: program changes, control changes, notes. |
| **sample pads** | The eight sounds you fire by hand. (The lights' pads on the Show tab are the *flash pads*.) |
| **spoken cues** | Hedron's voice in the in-ears: the song's name and the count-in. |
| **metronome** | Hedron's own click. |
| **take** | One recording (REC): from PLAY to STOP, or the whole rehearsal; a folder with a file per input. |

### What you see

The app has six tabs, always the same: **F1 Set**, **F2 Show**, **F3 Timeline**, **F4 Lights**, **F5 Mixer** (the
in-ear mixes and the main mix on the desk, see [Mixer](#mixer-in-ear-and-main-mixes)) and **F6 Help**. The
header is the same on every tab and has what matters while playing: the lights' state (**LIGHTS:** *ONLINE* with the
device's name, *OFF*, or *NO DEVICE*; a click on it picks the device), **Lights brightness** (how bright the lights
are, all together; not the sound), **BLACKOUT** and **Stage**. The tempo is in the bar along the bottom, next to the
bar number.

**The Lights tab** is the light show's setup, for whoever builds it. One row runs along its top:

- On the left, its four sections: **Patch** (your lights: which ones, their types and DMX addresses), **Layout**
  (where each light sits in the stage view and how it's drawn: beams, haze, the drum kit, the theme), **Calibrate** (lining
  the real lights up: the moving heads' aim, timing, colour balance, a test) and **MIDI** (MIDI in that plays the
  lights, MIDI out to the DoReMiDi box, the mapping sheet). They are the plugin's Patch, Look, Calibrate and MIDI
  tabs ([sections 5 to 8](#5-patch-tab-the-lights-and-their-types)): what this manual says about those tabs goes for
  the sections. Hover over a section's button and it says what it's for. The Lights tab opens on the section you left
  it on, also the next time Hedron starts.
- On the right, a strip that's there on every section: **Out** (how Hedron reaches the lights: *Lights off*,
  *DoReMiDi box (MIDI)*, *Open DMX*, *Art-Net*, *sACN* or *Enttec DMX USB Pro*, then the device or, for the
  network, where to send it,
  and **SCAN** to look for devices again), the lights' tempo
  (*(set)*: they follow the set's tempo; *(tapped)*: your own, back to the set's in the MIDI section) with **Tap**,
  and **Light show file: Save... / Load...**, the light show alone as a `.hedron` file.

A button anywhere in Hedron that leads to one of these pages (Getting started's *Your lights*) opens the Lights tab
on that section; Getting started's *Real lights* opens the Lights tab, where **Out** is.

**File > Light show alone (.hedron)** has the same as Save... and Load..., as **Export...** and **Import...**, from any
tab: the looks, pads, parts and rig as one file, to take into another set or into the plugin in REAPER. The songs'
sound isn't in it. A set with several rigs exports **the rig that plays right now** (the place's), so pick the place
first; the plugin in REAPER plays one rig.

A few things are named or placed differently in the app than in the plugin: the header's *Master* is called
**Lights brightness**; the Timeline tab has no title and no bar number in its corner (the bar along the bottom says the
song and the bar), a dim line next to the tools says the tool in use in words, and the list starts on **Used pads**
(only the pads with something on them; with nothing on any pad yet it shows them all; **All pads** is in the same
box, and your choice is remembered); the Show tab's song list has no *+ Song*, *Delete*,
*Up* and *Down* (the songs and their order are the set's: **The songs and their order: Set tab** takes you there),
and the Timeline tab's *Stage* menu (the drawing of the rig beside the timeline) is called **View**, so that
*Stage* always means Stage mode.

### Setup: five steps, once per computer

The first time, Hedron opens **Setup** by itself. On every step **Next** goes on and keeps what you picked; nothing
is lost by going on, and a step you leave as it is can be done any time later. **Back** goes back, the five buttons
along the bottom jump to a step (green: nothing open there any more), **Close setup** closes it. **Setup** on the Set
tab opens it again, on the first step that still has something open.

1. **Your audio interface.** Pick the box the sound comes out of. On Windows pick the driver **ASIO®** when your
   interface has one (X32, X18/XR18: install Behringer's USB driver first); on a Mac there is no driver to pick.
   **Test 1**, **Test 2**... play a short quiet tone on one output, so you hear which output is which (the first
   eight; **More outputs...** shows the rest). An interface Hedron opens for the first time starts with a buffer
   of 512 samples when it has that size (safe for a show); after that **every interface keeps its own buffer and
   sample rate**: the X32 comes back with what you set for the X32, also after an evening on the laptop's own
   output. The sample rate and the buffer are behind **Sound problems? More
   settings**: they are right as they are for most interfaces, and the Gig check says when they aren't.
2. **Where are we playing?** Every sound has a **role**: *Backing track*, *Original song* (the song as recorded, to
   program the lights to: it plays at home, never at rehearsals and gigs), *Samples* (speeches, bells, effects, the
   sample pads), *Click*, *Cues* (spoken cues, the guide track) and *Other*. A **place** says which output each role
   goes to there. Hedron comes with three: *Rehearsal X32* (click on 3, cues on 4, backing track and samples on 5/6),
   *Concert (2 outputs)* (click and cues on 1, backing track and samples on 2) and *Laptop* (everything on 1/2, the
   original song too). From a REAPER set, the track nobody named ("Track") comes over as the original song. If it
   sits a little off the click, **Set > Line up the original songs and drums with the click** (or right-click a song) listens
   to its drums and moves the audio by the few milliseconds it's off. Drum recordings (a track or file with "drum" in
   its name, such as "end-of-dawn-drums.wav") are measured and moved the same way, each on its own; the drum stems you
   recorded at rehearsal stay where they were played. The lights stay put, and Undo takes it back. Click
   the place you're in; each one says what goes where. Until you pick one, everything plays on outputs 1/2: right for
   headphones or the computer's speakers, and the Gig check reminds you. With an X32 or X18 / XR18 plugged in, Hedron
   suggests the rehearsal room's place. **Change what goes where...** opens the place editor (below).
3. **Your set.** **Open your REAPER set...** reads your set from REAPER: the songs (the regions), the tracks and their
   audio files, the tempo, the MIDI tracks and the light show on the Hedron track. Then look at **What is each
   track?**: Hedron took each track's role from its name, and says so where it wasn't sure. Under it Hedron lists what
   came over and what it left out (plugins on tracks aren't carried over: the files play as they are). Under the
   list, **Save as "<name>.hedronset" next to the REAPER project** keeps the set right away, in the project's folder
   (**Save somewhere else...** is Save as: a folder with the set and a copy of its audio files, see *Save as* below). Or make a
   **New song from audio files...** (see *A new song* below), **Open a Hedron set...**, or **Start an empty set**.
4. **Your devices.** One row per track for a device: pick the Helix (or amp, or effect board) it sends to, and press
   **Send a test**: the track's first change goes out, and you see the device switch. **+ Track for a device** makes
   such a track if the set has none. **Lights**: *DoReMiDi box (a MIDI device)*, *Open DMX cable*, *Art-Net* or *sACN*
   (the venue's network), *Enttec DMX USB Pro*, and which one;
   green means the lights are getting data. **Foot switch or controller**: pick the MIDI input it's on and press a
   pedal: the line beside it says whether anything arrives (what each pedal does: **Set > Foot switch...**, below). **Sample
   pads**: the pad controller or keyboard that fires them. Every row can stay empty.
5. **Try it.** **Play the first 10 seconds** plays the start of the first song; the list under it says what you
   should hear on which output in the place you picked. **Done: gig check** shows everything a show needs in one list.

Then save the set: **Save set** (Cmd/Ctrl+S). The first time it asks for the set's name and where, and makes a set
folder with the set and a copy of every audio file it plays (as **Save as**, below). After that **Save set** writes
the set file where it is and copies nothing.

### Save as: the whole set in one folder, for another computer

**Save as...** (the **Set: name** menu, the menu bar's **File** menu, Cmd/Ctrl+Shift+S) asks for the set's name and
where, and makes a folder of that name there, with everything the set needs:

- `Post Void/Post Void.hedronset`: the set, with the light show in it (the kick drum's logo too).
- `Post Void/Media/`: a copy of every audio file the set plays: every track's (muted ones too) and the sample pads'.
  Sounds from a REAPER set's `Media` folder and the beeps Hedron made from REAPER's click come along like the rest.
- `Post Void/Media/Cues/`: the set's own cue folder (**Spoken cues > Folder...**), if it has one. The computer's own
  voice files aren't copied: the other computer makes its own.

Copy that folder to the other computer (a USB stick, the SD card, a shared folder) and open it there: **Open set...**
takes the folder itself or the `.hedronset` in it, and so does dropping either on the window. Every path in the set
counts from the folder (`Media/Track.wav`), so it plays wherever the folder ends up, under any name.

- A file several clips play is copied once. Two different files with the same name get two names (`Track.wav`,
  `Track (2).wav`). Files that are in the folder already aren't copied again: Save as into the set's own folder only
  copies what is still outside it.
- Copying a big set takes a while (the band's set is about 600 MB). It runs in the background: the transport bar says
  how far it is (*Copying 12 of 24 files, 310 of 597 MB...*), and you can go on working, or play. **Stop saving**
  next to it stops it: what was copied is removed again, and nothing is changed.
- Only when every file is copied is the set saved in the folder. Then the open set is that one (the title shows its
  name); the set you saved from stays where it was, as it was.
- A set of that name in the folder already: Hedron asks before it replaces it (the audio files there stay; the same
  files aren't copied twice).
- A file that can't be copied (the disk is full, it can't be read): Hedron says which, removes what it copied, and
  the open set stays as it was. A file the set names that isn't there at all is listed after saving: the set keeps
  pointing at it where it was, and the gig check lists it as missing.
- **Save the set file only...** writes just the `.hedronset` wherever you say, pointing at the audio files where they
  are (nothing is copied): quick, for a second version of a set that stays on this computer.
- **Save as a zip to share...** makes the same folder as one `.zip` file, to send or upload. The open set stays as it
  is. On the other computer: unzip it, and open the folder.

### Back to REAPER: Save as a REAPER project

**Set > Save as a REAPER project...** (also in the menu bar's **File** menu) writes the open set as a REAPER project
(`.RPP`) that REAPER opens and plays like your own projects. The set itself isn't changed.

1. **Outputs as in**: the place whose outputs the tracks get (the one in use, unless you pick another). Each track
   goes to its role's outputs there, as hardware outputs in REAPER: on *Rehearsal X32* the click to output 3, the cues
   to 4, the backing track and the samples to 5/6, none of them through REAPER's master. A track with **Own
   outputs** keeps its own. The original song has no output at rehearsals and gigs: in REAPER it goes nowhere either
   (no master send, no hardware output; pick the *Laptop* place to hear it).
2. The list under it says what doesn't go over, or differently (below). If the spoken cues' voice files aren't all
   made yet, Hedron makes them now; the line under the list says how many are still to come.
3. **Save as a REAPER project...** asks where: next to the set, as *<set> (from Hedron).RPP* (never over the REAPER
   project the set came from). Then **What came over to REAPER** lists it all, with what to do in REAPER;
   **Show in Finder** shows the file.

What goes over: the songs as regions (with their colours) and the part markers; the tempo map with every tempo change,
ramp and time signature (a song that starts its bars anew gets a time signature marker that allows a partial measure
before it); every audio track with its files (where each starts, the part of the file, length, speed, volume, fades,
loop, mute; paths relative to the project's folder where the files are inside it), volume, pan and mute; the MIDI
tracks for the Helix units with every change to the tick, their play offset (-0.067 s) and, for a set from REAPER,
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

Opening that project with **Open your REAPER set...** gives the set back: the songs, the tracks and their roles (from
their names), the MIDI, the light show, which songs wait and which go on (a project with Hedron's stop markers: a
song without one before the next song goes on into it).

### Places: the room, the interface, what goes where

A place is one thing: this room, this interface, these cables. It remembers **the interface you play on there**: the
first time you pick a place it takes the interface that's open, and from then on **picking the place opens its
interface**, with the buffer and the sample rate that interface was last used with.

- **At the gig, five minutes to change over:** plug the interface in. A bar across the top of the Set tab says
  *"Scarlett 2i2" was plugged in. Play here as **Concert (2 outputs)*** : one click, and the interface and the routing
  are both right. **Another place...** picks a different one, **Not now** leaves everything as it is. An interface
  no place knows yet asks *Which place is this?* once; **+ New place...** in that menu makes one for it. The bar never
  comes up while the set plays. It only comes up for something you could play a show on: an interface with at least two
  outputs. A **Helix or HX** (they are USB audio interfaces too), and any MIDI device the set, the lights or the
  foot switch use, is never offered; a place can still be pointed at one on purpose (**Use the open interface
  here** in the place editor).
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
- **On the Set tab** the box **Playing at** picks the place. Hover over it to read what goes where there, in words:
  *click > Click (3)    cues > Cues (4)    song + samples > PA (5/6)* (the Tracks panel's *Where it goes* says it
  per track). A note shows under the box only when there is something to say: the place's interface is away, or
  another place waits for the song to end.
- **Edit...** (the box's last entry) opens the place editor, titled with the place's name. Per role: the output it goes to,
  and **Test**, which says the role on that output with the computer's voice: "click", "cues", "song" (the backing
  track), "samples". **Test all in turn** says them one after the other, so the sound engineer hears "click ... cues"
  on one channel and "song ... samples" on the other and knows which line is which. (Until the voice files are made,
  a moment after the very first start, Test plays a short tone.) **+ New place** makes a copy to change, **Delete**
  takes one away. The line at the bottom says which interface the place plays on; **Use the open interface here**
  makes it the one that's open now.
- **Name the outputs...** (in the place editor): give the outputs the names you use, *PA*, *In-ears*, *Click*...
  Hedron shows these names everywhere instead of numbers. Two outputs are a stereo pair unless you tick **two single
  outputs** (a click on 3 and cues on 4, for example). The names are kept for that interface.

If a track should always go to one output, whatever the place, pick **Own outputs...** under *What is it?*.

### Rigs: other lights at another place

A **rig** is the lights of one room or stage: which lights, their types and DMX addresses, where they stand, their
roles and their calibration. One set can hold several rigs, and **each place plays with its own**: the rehearsal
room's lights at the rehearsal place, the club's lights at the club. The looks, the pads, the songs and their parts
are the same for all rigs. A set from before rigs has one, called **Our rig**.

On the **Lights tab, Patch**, the box **Light rig** is the rig the place you're in plays with:

- Pick another rig there: the place you're in plays with it from now on. The place remembers it on this computer,
  like its interface. The line next to the box says which place plays the rig.
- **New rig...**: a name, then **Empty rig** (add the lights there) or **Copy of** the rig you're on (to change a few
  lights). The place you're in plays with the new one.
- **Rename this rig...**: the places that play with it keep it.
- **Delete this rig...** (not the last one): it asks first, and its lights, their types and their calibration go.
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
- **Calibrate the heads in each room**: their calibration is part of the rig (Calibrate tab, once per rig).
- **A venue's own lights:** you plug the box (or the Open DMX cable) into the venue's DMX line instead of yours, or,
  where the venue's lights are on a network, the computer into that network (a cable to their switch is safer than
  Wi-Fi) and **OUT** to *Art-Net* or *sACN* (E1.31), whichever their desk or nodes take. Ask the venue early which
  lights they have, their DMX addresses and modes, and which DMX line or universe you get. Make a rig for them before
  the day (New rig..., add their lights with their types), and pick it for that place.
  - **An Enttec DMX USB Pro** (or a clone that speaks its language, like a DMXking ultraDMX): **OUT** to *Enttec DMX
    USB Pro* and the interface. It makes the DMX itself, so it is steadier than the Open DMX cable on a busy computer.
    It sends DMX 1-512 only (one output; the Pro Mk2's second one needs Enttec's own software): lights patched on
    universe 2 stay dark, and the Gig check says so. To the computer it looks like an Open DMX cable: when it doesn't
    answer like a Pro, the header and the Gig check say so, and it's probably an Open DMX cable (pick that).
  - **Where it goes:** *Every node (broadcast)* / *Every receiver (multicast)*, or type the address of their node or
    desk in the box next to OUT (four numbers, like `2.0.0.10`).
  - **The universe:** Lights tab > MIDI, *Art-Net universe of DMX 1* (counted from 0) or *sACN universe of DMX 1*
    (from 1). DMX 1-512 go out as that universe, 513-1024 as the next one (only when a light is patched there).
  - Hedron sends whole frames at the MIDI section's *Frames per second* (40), and at once when a light jumps. It
    can't tell whether anything takes them: the Gig check says so. Try a light before the doors open, and keep their
    desk from sending the same universe at the same time (most nodes take the last packet, and the lights flicker).
- **The light show alone (.hedron)** has the rig that plays right now. The plugin in REAPER plays one rig: the
  set's rig in use when it was saved.

### The Set tab

With no songs yet the Set tab shows three ways to start: **Open your REAPER set**, **New song from audio files** and
**Open a Hedron set** (or drop a `.RPP`, a `.hedronset`, a set's folder or audio files on the window). The rest appears with the
first song.

| Part | What it does |
|---|---|
| **Set: name** | New set, Open, the five sets you had open last (*Open again*), Save, Save as (a folder with the set and its files), Save the set file only, Save as a zip to share, Open your REAPER set, Save as a REAPER project, Line up the original songs and drums with the click, Record..., Recordings... A star after the name means there are changes that aren't saved. |
| **Save set**, **Undo** | Saves the set. Takes back the last change (its tooltip says which). |
| **Playing at** | Where are we playing? Pick the place when you set up: at the concert *Concert*, in the rehearsal room *Rehearsal X32*. Its tooltip says what goes where there. **Edit...**, the box's last entry, opens the place editor. A note appears under the box when the place's interface is away or another place waits for the song to end. |
| **Setup** | The five steps again. |
| **GIG CHECK** | Green when everything is ready; red with the number of things that won't work. Click it to read them. |
| **Songs** | The songs in order, and under them how many and how long together, and **+ Song**: a new song from audio files. The button in front of a song plays it from its start (the playing song shows a square: stop). Click a song to see its tracks; right-click for **Song settings...**, rename, **Not tonight** and **Put on the shelf** (see below), **Export as a song file...**, move, take out, or say what happens after it (**Wait for PLAY** or **Go on into the next song**, see below). A long name is shown smaller on two lines; the tooltip has it in full. |
| **Tracks** | The tracks of the selected song, and every track for a device. *What is it?* is the track's role, which decides where it goes; *Where it goes* shows the output. Volume and **Mute** per track, **Changes** on a device's track: always there. Double-click a name to rename; right-click it to delete the track. A track is the same in every song. **Edit tracks** (top right of the panel) turns the roles and the devices into boxes to pick from and shows **All tracks** (every track of the set, not only the selected song's) and **+ Track**, which adds audio files to the selected song, or a MIDI track for a Helix, an amp or an effect board. **Done** puts the plain words back; Hedron remembers which you had. A device track with no device yet, or one that isn't connected, keeps its red box also without Edit tracks: one click picks the device. |
| **Sample pads** | Eight pads for sounds you fire by hand. Drop an audio file on a pad, or click an empty one. A new pad gets the key with its number (1 to 8). Right-click a pad for its name, volume, **Hold to play**, a key on the computer's keyboard and a MIDI note (press **Learn a note**, then play it). They sound where the samples go. A **Hold to play** pad sounds while you hold the pad, its key or its note, and stops when you let go. |
| **Metronome** | Hedron's own click, from each song's tempo. The panel shows **On**, the volume, **Only to count the song in** and one line that says what's set (*Click, every beat*). **Edit** opens the rest in place: the sound, every beat or 8ths, triplets, 16ths, **Accent on the one**, and the line that says what you'll hear; **Done** folds it again (remembered; opening it folds the spoken cues). A warning (*The set has a click track too: you'll hear both.*) shows also while folded. **Accent on the one** is off unless you turn it on: the same click on every beat can't land wrong when a song changes time signature. |
| **Spoken cues** | A voice in the in-ears before each song: its name, then "one, two, three, four" over the last bar before the song starts. The panel shows **On**, the volume and one line that says what is said (*Song names, count-in*); **Edit** opens the rest in place (what is said, **Voice...**, **Folder...**, **Listen**), **Done** folds it again. A note about the voice files (being made, missing, a problem) shows also while folded. Hedron makes the voice files itself with the computer's voice (**Voice...** picks another one; the files are made in the background, the panel says *Making the voice files...* and you can go on working). **Folder...** uses your own recordings instead (`blutmond.wav`, `one.wav`, `two.wav`...). **Listen** plays the selected song's name. A set from REAPER with a *Guide* track already has its cues recorded: there the spoken cues start switched off. |
| **Outputs** | A level meter per output, under the names you gave them; the panel takes the room the folded panels leave, so a mixer's many outputs fit (thinner lines when there are many; *+ 3 more* when even those don't fit: make the window taller). With no audio interface open it says so and **Open Setup** takes you to step 1. **Limiter** (on unless you switch it off) keeps every output under -1 dB, however much is summed onto it; a meter shows **LIMITING** while it has to work: that output is too loud, turn its tracks down. Switching it off while the set plays asks first. **Volume (all outputs)** above the meters turns the set's whole sound up or down on every output at once (tracks, metronome, spoken cues, sample pads), before the limiter: from -inf (silent) to +6 dB, 0 dB as the set is (double-click: 0 dB). It is saved with the set and is one step for Undo. It isn't **Lights brightness** in the header: that dims the lights. |

### A new song

**+ Song** (or *New song from audio files*, or audio files dropped on the window) asks for the song's files: the
backing track, a click, a guide, samples. Then one sheet asks everything Hedron can't know:

- **What is it?** per file. Hedron proposes a role from the file's name (*click*, *guide*, *samples*...) and says
  *Hedron wasn't sure about this one* where the name told it nothing. Nothing is guessed silently: what the boxes
  say when you press **Add the song** is what you get.
- **Name.** The spoken cue says it.
- **Tempo.** If one of the files is a click track, Hedron measures it and says so: *142 BPM (from "Nachtfalter
  click.wav")*. Otherwise the box starts with the last song's tempo: type the right one, press **Tap** along with
  the song (four times or more), **Same as the last song**, or **From the click track** after you called a file
  *Click*. The metronome, the spoken count-in and the bars (for the MIDI changes and the Timeline's grid) follow
  the tempo.
- **Time signature** and **Count-in**: how many bars of click before the song's sound starts (none, 1, 2, 3, 4 or 8).
- **Silence at the start.** When the files start with silence (more than a quarter of a second), the sheet says so:
  *Blutmond.wav starts with 4.8 s of silence: the song starts at its first sound.* That silence is left out (the
  same amount from every file, so they stay together), and the count-in leads straight into the music. Tick **Keep
  the silence at the start** to keep the files as they are.

The song goes to the end of the set and waits there for PLAY.

**More files for a song:** **Edit tracks**, then **+ Track** (under the tracks) > **Audio files for “<song>”...**, or right-click the song >
**Add audio files to this song...**, or drop them on the song in the list: the same question, *What is it?*, then **Add
to the song**. Or drop one file on a track's row to put it on that track. They start where the song's sound starts.

### Song settings

Right-click a song, **Song settings...**:

- **Name**, **Tempo at its start** (with **Tap**, and **From the click track** if the song has one), **Time
  signature**, **Count-in**. **Apply** sets them, as one step for Undo.
- **Tempo changes inside the song:** the list shows them (*Bar 17: 150 BPM, 3 / 4*). To add one, fill in **From
  bar** and **Tempo** (and a time signature if it changes too) and press **Add the change**; select a line and press
  **Delete the selected** to take one out. Bars are counted in the song, the count-in included, as everywhere in the
  app.
- **Its tracks:** which tracks have something in this song, and how long it is.

What moves and what doesn't: the song's sounds, its MIDI changes, markers and lights keep their places against each
other; the bar lines and the metronome move under them. The count-in keeps its number of bars, so with a new tempo
(or another count-in) the song's sound starts a little earlier or later, and the songs after it move along by the
same amount. Every other song keeps its own tempo and bars. A recorded click or count that lies in the count-in, and
a spoken cue that opens the song from just before it, lead up to the song's first beat: they move with its sound.
The settings can't be changed while the set plays.

**Changing the order of the songs.** Drag a song up or down in the list, use the two arrows on its row, press
**Alt + Up / Down**, or right-click it (*Move up*, *Move down*, *Move to the start / the end of the set*). The song
moves with everything in it: its audio on every track, the MIDI for the Helix units, its parts and flashes on the
Timeline, its markers, and the pause after it. Every song keeps its own tempo, time signatures and bar lines,
wherever it lands, and the songs on the Show tab and in Stage mode follow. It is one step for **Undo**. Songs
can't be moved while the set plays.

**Not tonight: leaving a song out without taking it out.** Right-click the song, **Not tonight**. It stays in the
set where it is, dim, with *not tonight* where its length was, and the line under the list counts without it
(*5 songs tonight, 21:38 (1 left out)*). Tonight Hedron passes over it:

- **PLAY** in the song before it stops (or goes on) as that song says, and the set is then at **the next song that
  is played**. Standing in the left-out song itself, PLAY starts the next one.
- **Next song / Previous song** (buttons, keys, the foot switch), **Home** and **End** skip it.
- **Stage mode** shows it greyed in the songs, *THEN:* and **SONG >>** name the song after it, the time the set
  still has doesn't count it, and a tap on it does nothing but say so.
- Its own play button on the Set tab still plays it, to hear it without putting it back.
- The **Gig check** doesn't count its missing files, and names the songs that are left out among the things that
  are fine.

**Play it tonight** (the same menu) brings it back. It's one step for Undo, moves with the song, and is saved in the
set: next week it's still left out until you say otherwise.

**The shelf: songs you don't play for now.** Right-click a song, **Put on the shelf**. It goes out of the set with
everything that's its: its audio clips on every track, its tempo and time signatures, its Helix and other MIDI changes,
its count-ins and spoken words, its part markers, its song settings, and its light show parts with the My looks they
use. The songs after it close up. The **Shelf** button under the songs says how many are on it (*Shelf: 2*); its menu
has each song with **Put back at the end of the set**, **Put back after** the selected song, **Put back at the start
of the set**, **Export as a song file...** and **Take it off the shelf...** (for good, after a question). The shelf is
saved in the set file; *Save as* and *Save as a zip* take the shelved songs' audio files along. Putting a song on the
shelf and back are one step each for Undo. Use **Not tonight** for a song you skip at one gig, the shelf for a song
that's out of the set for a while.

**A song as a file, and songs from another set.** Right-click a song (or a song on the shelf), **Export as a song
file...**: a *.hedronsong* file, a zip with the song, its light show parts and looks, and its audio files. **Import a
song file...** (the Shelf button's menu, or the Set menu) puts it at the end of the set: its audio files are unpacked
next to the set (*Songs/<name>/* in the set's folder; *Music/Hedron songs/* for a set that isn't saved yet).
**Songs from another set...** (same menus) opens another set and lists its songs and its shelf's: pick one (or *All
songs*) and it's copied to the end of this set, nothing to export first. Either way the song's tracks go onto this
set's tracks of the same name (a track it needs that isn't there is made), and its own looks go into this show's My
looks: the same look where it's there already, else a free slot (if My looks are full, Hedron says which part uses
the look that's in its slot here). Its factory looks are the same in every set, made for this set's lights.

What belongs to a song is what *starts* in it (a Helix change REAPER put a hair before the song's start counts as
the song's). A spoken cue (a sound on a *Cues* track) that starts in the last four seconds before a song and runs a
second or more into it announces that song: it goes with the song it opens. Any other sound that starts at the end of
one song and runs on into the next goes with the song it starts in. When a move parts two such songs, Hedron names
those sounds afterwards: listen to those places, and move the sound on the Timeline tab if it now plays before the
wrong song. (A song that is opened by such a cue and becomes the first song of the set loses the part of the cue that
would lie before the set's start.)

**Which MIDI device fires the pads.** The pads only listen to the MIDI inputs you choose: right-click a pad,
**Notes from**, and tick the pad controller or keyboard (it goes for all pads, on this computer; Setup's devices
step has the same box). Until you choose, Hedron takes an input that is named like a pad controller (SPD, MPD,
nanoPAD...), else none, so a Helix or a keyboard that happens to send the same note can't set a pad off. **Learn a
note** listens to every input and ticks the one you played on.

**The transport bar** at the bottom is there on every tab (not in Stage mode, which has its own buttons):
**PLAY / STOP**, the song before and after, the time, the song and the bar. While REC is on, a red lamp **REC 12:34**
(or **REC ready**) shows on the right (see *Recording: REC* below). When no sound can come out it says so in red, with the interface's name: **NO SOUND: "X32" isn't
there** (or that the sound comes out of another output for now).

| Key | What it does |
|---|---|
| **Space** | Play / pause: PLAY goes on from where it stopped (in Stage mode Space stops and goes to the song's start, see *Play, stop and the song jumps* below). At the end of the set Hedron stops by itself. |
| **Page Up / Page Down** | To the start of this song, then the song before / the next song. While the set plays it keeps playing from there. On the Set tab the arrow keys do the same while the set is stopped; while it plays they only choose which song's tracks are shown, so a key brushed mid-song can't make the set jump. |
| **Home / End** | The first / the last song (that is played tonight). |
| **Alt + Up / Down** | On the Set tab: the selected song one place up or down in the set. |
| **Cmd/Ctrl+S**, **Cmd/Ctrl+Z** | Save the set (Shift: Save as, a set folder). Undo (Shift: redo): one history for what you change on the Set tab and on the Timeline tab. |
| **F1 to F6**, **F12** | The tabs: Set, Show, Timeline, Lights, Mixer, Help. Stage mode (below). |


**The sound starts later than the file.** When the song's files start with silence, the song's settings say *The sound
starts 4.8 s into the files: the count-in leads up to silence*, with **Start at the first sound** beside it: the
silence is left out of every file by the same amount, and the music starts right after the count-in.
### Play, stop and the song jumps

- **PLAY** plays from where the set is.
- **In the window** (Space, the transport bar's PLAY / STOP, the *Set* menu, a song's play button) STOP **pauses**:
  the set stays where it stopped, and PLAY goes on from there. **<< Song** (Page Up) goes back to the song's start.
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
is sent to the Helix units, the lights stay in the song's last look. Talk to the crowd, tune, change guitars; PLAY
(the button, Space or the foot switch) starts the next song with its count-in.

For songs that belong together, right-click the first one on the Set tab and pick **Go on into the next song**: the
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

### Stage mode in the app

**Stage** in the header, or **F12**. The screen for the gig, made to be read from a step away in the dark. It takes
**the whole screen** by itself (no menu bar, no Dock or taskbar around it) and gives it back when you leave;
**Set > Stage mode takes the whole screen** in the menu bar switches that off, for when you want it in the window.

- **The song** you're in, its part and the next part, the time in the song and how long it still is, a bar that fills
  as the song goes (with a mark where each part starts), and a thick green frame while the set plays. At the top
  the clock and how long the set still is.
- **THEN:** the next song, and whether it *waits for PLAY* or *starts by itself in 0:12*.
- **PLAY** and **STOP** are two buttons, side by side. **STOP needs a hold of one second** with the mouse or a
  finger: the button fills from the left, and a stray tap does nothing. **Space and the foot switch stop at once**
  (nobody hits those by accident). **STOP + BLACKOUT** needs the same hold; then the button says **LIGHTS BACK ON**.
- **<< SONG** and **SONG >>** say where they go (*start of this song*, or the song's name). **< PART** and
  **PART >** move the lights and the set to the part before or after.
- **HELIX AGAIN** sends every device what it should have at this place of the song once more (the preset, the
  snapshot, every control's last value): for the moment a Helix didn't switch. The set doesn't move.
- **The sample pads** that have a sound, each with its key or note. A hold pad plays while you hold it.
- **Songs** on the right: tap one to go there (while it plays, it keeps playing from that song's start). Songs
  that are done are dimmed; a song that's left out tonight is greyed and says *not tonight*.
- **REC** records the band (see *Recording: REC* below): a tap switches it on; while it records, hold it for a second
  to end the take. A red **REC 12:34** at the top says it records, and how long the disk lasts.
- **Lock the mouse** makes every click and touch do nothing, on the whole window, Lights brightness and BLACKOUT in the header
  included. **Keys and the foot switch keep working.** Hold the button for a second, or press **L**, to unlock.
  Hedron reminds you: when Stage mode opens on a set that's playing, and ten seconds after PLAY, the button lights
  up for a while and asks **Lock the mouse? (L)**. It never locks by itself.
- **Rehearsal lights** (top right, or **W**): while the set is stopped, every light shows a full warm white and the
  Ignition a pure white, so you can see each other between songs; the moving heads go dark where they point. PLAY
  brings the show back at once, and BLACKOUT still wins. Hedron remembers it on this computer: switch it off for a gig.
- **MIXES** (top row, or **M**; only where the place has a mixer): the in-ear mixes big, over the stage screen, while
  the set keeps playing. See [Mixer](#mixer-in-ear-and-main-mixes) below.
- The header shows only **Lights brightness** and **BLACKOUT** in Stage mode, and the transport bar is gone: nothing to edit
  by accident during a show.

**When something is wrong** it is written across the top, big:

- **NO SOUND: "X32" ISN'T THERE** (red): the interface is unplugged or off. Plug it back in; Hedron goes on by
  itself, and says **"X32" IS BACK**. The lights keep running meanwhile.
- **"HELIX" ISN'T CONNECTED** (orange): a device a MIDI track sends to is gone. The set plays on.
- PLAY never opens the Gig check in Stage mode (it would be behind the screen): it plays, and the banner says what's
  wrong for a few seconds (*Playing with 2 problems: ...*).

Along the bottom is **a dot for everything the show needs**: the audio interface, each MIDI track's device (the
Helix units), the lights and the foot switch. Green and round is fine; red and square is not there. The foot
switch's dot flashes when it sends something: press the pedal before the first song to see that it's connected.

| Key in Stage mode | What it does |
|---|---|
| **Space** | Play / stop, at once. |
| **Right** or **Page Down** | The next song. |
| **Left** or **Page Up** | The start of this song, then the song before. |
| **Up / Down** | The part before / the next part. |
| **H** | Helix again. |
| **B** | Blackout on / off (the set plays on). |
| **L** | Lock / unlock the mouse. |
| **R** | REC on / off (at once: a key isn't brushed by accident). |
| **M** | MIXES open / closed (where the place has a mixer). While it's open, Up / Down, Left / Right and Tab are its own (below); Esc closes it. |
| a pad's own key | That sample pad (a pad's key comes first: a pad on **B** takes B). |
| **Esc**, **F12** | Leave Stage mode. Only while the set is stopped. (**Exit stage mode** works any time the mouse isn't locked.) |

A presenter's clicker sends Page Up and Page Down: that is a wireless next-song remote.

### Mixer: in-ear and main mixes

The **F5 Mixer** tab sets the band's in-ear mixes and the main mix on a Behringer **X32** (any size: the X32, X32
Compact, X32 Rack, and the Midas M32) or an **X18 / XR18** (and the other X-Air desks), from the laptop, the way
Mixing Station does. **Every change goes to the desk at once and stays there**: nothing of it is saved in the set,
and nothing changes by itself with the songs.

**Connecting.** Hedron talks to the desk over the network:

- **X32:** a network cable from the laptop to the X32's **Ethernet (Remote)** port, or both on the same router. The
  desk's address is on its screen (Setup > Network).
- **XR18 / X18:** join the desk's own **Wi-Fi** (or the router it's on).

Then on the Mixer tab: **Find mixers**. Every X32 and X-Air on the network answers with its name: **Use X32
Compact (X32C, 192.168.1.20)** picks it. Or type its address under **Or type its address** and press **Connect**.
(The first time, the computer may ask whether Hedron may look for devices on the local network: allow it.)

**Each place remembers its mixer** (see [Places](#places-the-room-the-interface-what-goes-where)): the rehearsal room its X32, the other room its XR18.
When you pick another place, Hedron talks to that place's mixer. The strip along the top: **Mixer** (the box: the
place's mixer, others that were found, **Find mixers**, **No mixer here**), a dot (green: *connected*; dim: *looking
for it*; a red square: *not answering*) with the desk's address, the place, and **Mixer settings**.

**The mixes:** **MAIN**, then the in-ear mixes by the names the desk gives its buses (*IEM Jan*, *IEM Rene*...).

- In **MAIN** the faders are the channels' own faders (what goes to the PA), and the volume on the right is the
  main stereo fader.
- In an **in-ear mix** the faders are the channels' **sends** to that bus (what that player hears), and the volume on
  the right (**Its volume**) is the bus's own master.
- **Ch 1-16**, **17-32** and **Aux / FX** are the pages: on the X32 the aux inputs 1-8 and the FX returns 1-8; an
  XR18 has 16 channels, so **Ch 1-16** and **Aux / FX** (its aux return, USB or line in, and the FX returns 1-4).

Each strip has the channel's colour and name from the desk, the fader, the dB, **mute** (red **MUTED** when it is),
and **-** / **+** (1 dB). Drag a fader (hold **Shift** for finer moves), scroll on it (1 dB a notch), or
double-click it for 0 dB. Under -60 dB, **-** goes to -inf; **+** from -inf comes back at -30 dB. Moves on the
desk itself (or in Mixing Station, or on a player's phone) show in Hedron at once.

In an in-ear mix, **mute** switches the channel's send to that bus off (the X32 has an on/off per send). The XR18
has none: there **mute** turns the send down to -inf, and Hedron remembers where it was to bring it back (while
Hedron is open; moving the send also brings it back).

**Mixer settings:** which of the desk's buses are in-ear mixes. Every bus has a button until you untick the ones
that aren't (a wedge, an FX send). **Forget this mixer**: this place has no mixer any more (the desk isn't changed).

**When the mixer doesn't answer** (switched off, the cable out, the laptop on another network): within a few
seconds the dot is a red square and the page says *... isn't answering*. Hedron keeps asking; when the mixer is back
it connects by itself and reads the desk again.

**MIXES in Stage mode.** Where the place has a mixer, Stage mode's top row has **MIXES** (or press **M**): the
in-ear mixes big, over the stage screen. The set keeps playing, and Space and Stage mode's other keys keep working.

- One mix at a time: the in-ear mixes as buttons along the top, **MAIN** last.
- The mix's volume on top (*RENE'S VOLUME*), with **-**, **+** and **MUTE**.
- Then a row per channel: the player's own channels first (for a bus called *IEM Rene*: *Gtr Rene*, *Vox Rene*),
  then the click and the cues (names with click, cue or guide), then the rest in the desk's order, as many as fit
  (all of them: the Mixer tab). Each row: a level bar (the line is 0 dB), the dB, **-** / **+** (1 dB) and **M**.
- Keys: **Up / Down** pick a row (the top one is the mix's volume), **Left / Right** 1 dB, **Tab** the next mix
  (Shift + Tab the one before), **Esc** or **M** closes it.
- **Lock the mouse** covers it too: clicks do nothing, the keys still work.

Hedron sends the desk only what you change, and asks it what it has. Nothing goes to a desk until you pick one.

### The foot switch (or any MIDI controller)

**Set > Foot switch...** in the menu bar. Any MIDI pedal, pad or controller can run the show; it works on every tab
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
  previous song, 27 stop + blackout, 20 / 21 next / previous part. **Back to the usual numbers** restores them.
  Pick the pedal's input under **Input** and they work without learning.
- Only the chosen input's messages are commands. The dot next to **Input** is green when it's connected and flashes
  when something arrives. **None** takes a pedal away from a command.
- **Two kinds of pedal.** One that is *on while held* sends 127 when you step on it and 0 when you let go: stepping
  on it is the press (a control change counts when it goes to 64 or more). A *latching* pedal sends 127 on one
  press and 0 on the next: for it Hedron takes **every change as a press**. Learn sees which it is (a pedal that goes
  on and off again within a moment is on while held; one that stays on, or that starts by going off, latches), and
  the box next to the command shows it: **on while held** or **switches on every press**. If a command only comes
  on every second press, or twice per press, change that box.
- **The same input plays the lights**, as a controller on Hedron's track does in REAPER, with the numbers on the
  Lights tab's MIDI section: the flash pads' notes (C7 up), **Master** (CC 7), **Blackout** (CC 8), **Tap** (CC 22)
  and the part notes. A pedal that's learned for a command is only that command, and a note that fires a sample pad
  only fires the pad. Play / stop, the song and part steps are the commands above (the MIDI section's own numbers
  for those are the plugin's, and aren't shown in the app); program changes from the controller do nothing unless one
  is learned.
- The same command again within a tenth of a second is taken as the same press (a switch that bounces), except
  for the sample pads.
- A Helix can be the foot switch: give one of its footswitches a MIDI command in *Command Center* (CC 24, value 127)
  and choose the Helix's input here.
- The setting belongs to this computer, not to the set.

### Recording: REC

With a mixer that works as an audio interface (the X32 or X18 over USB: 32 or 18 inputs) Hedron records the band
while it plays the set, like REAPER did: one file per channel, a folder per take. The files and a REAPER project of
the take are ready to open afterwards, lined up with the songs.

**Set it up once per place** (the Set menu's **Record...**, or the place editor's **What to record here...**):

1. Every input of the place's interface is listed with a **live level meter**. **Tick** the ones to keep and **name**
   them (*Kick*, *Snare*, *Tom 1*, *OH L*, *Bass DI*...): the name is the file's name. Until you tick, nothing is
   recorded; **Tick all** ticks every input. The place remembers it with its interface: the X32's 32 inputs at the
   rehearsal room, the 2 inputs of the small interface at a gig.
2. **Check levels** listens for 10 seconds: play every ticked input meanwhile (each drum, each instrument, each mic).
   Then it says which ones stayed **silent** (nothing came in: is it on that input, is it up on the mixer?) and which
   **clip** (too loud: turn its gain down on the mixer). A meter turns red and says *CLIPS* whenever an input hits
   full scale.
3. **The takes go to** `~/Music/Hedron recordings` (Windows: *Music\Hedron recordings*), not into the set's folder:
   a rehearsal is gigabytes, and the set folder is what you copy around (Save as, a zip, the SD card). **Folder...**
   picks another one (an external disk).
4. The line at the bottom says how long the disk holds the ticked inputs (*12 inputs ticked, 48000 Hz, 24 bit: 8 h
   40 min fit on the disk*). One hour of 16 inputs at 48 kHz is about 8 GB.

**REC is switched in Stage mode** (the header's **Stage**, F12): its **REC** button (next to HELIX AGAIN) or the
**R** key, or with **the foot switch's Record** from anywhere (it's on the floor on stage anyway). The bar along the
bottom has no REC button: while REC is on it shows a red lamp, **REC ready** or **REC 12:34**, on every tab, so nobody
forgets a take is running; it can't be clicked. To end a take, go back to Stage mode (or use the foot switch).
Outside Stage mode R does nothing. The Set menu's **REC** item works only while Stage mode is up.

**Recording, step by step:**

| You do | What happens |
|---|---|
| **REC** (Stage mode: tap REC or press R; or the foot switch) while the set stands still | **REC ready** (red): nothing is recorded yet. |
| **PLAY** | The set plays and the ticked inputs are recorded. Stage mode's pill and the lamp along the bottom say **REC 12:34** (how long the take is); how long the disk still lasts is next to them. |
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
- **The foot switch**: learn **Record** like the other commands (Set > Foot switch...): one press is REC, on every tab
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
  written from there away from the audio. If the disk can't keep up (a slow USB stick), a moment is **dropped**: the
  transport bar says how many (*3 dropouts*), the file gets silence of the same length (so it stays in time with the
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

**Recordings...** (the Set menu) lists the takes, newest first, with their take.txt; **Show in Finder**
opens the folder.

**Drum stems for the lights.** With the drums on their own channels, the flashes from the drums get much better: the
kick from the kick mic, the snare from the snare mic. After a take: Set > **Recordings...**, pick the take,
**Use these as drum tracks for the light show...**.

1. Say which file is which drum: **Kick**, **Snare**, **Toms**, **Overheads, cymbals** (crashes), **Hi-hat, ride**, or
   **Not a drum**. Hedron guesses from the names (*Kick*, *Snare*, *Tom 2*, *OH L*, *Hi-Hat*).
2. **Add to the set**: a **muted** track per drum (*Kick (drum stem)*, *Snare (drum stem)*, *Toms (drum stem)*,
   *Overheads (drum stem)*, *Hi-hat (drum stem)*), with the files where they were played in the set. Muted, so they
   never sound, at no place, and they need no output; they are there only for the lights. Two toms go on the same
   *Toms* track. A newer take replaces an older one where both were played. It's one step for Undo; Save as copies
   them along with the set.
3. Timeline tab > **Song > Flashes from the drums...**: in **From** each drum picks its own stem (it finds them by
   their names), every hit on it counts as that drum, and toms and hi-hat work from audio too.

### MIDI to the Helix units (and other devices)

A track for a device sends program changes, control changes and notes to it while the song plays. A set from REAPER
brings its MIDI tracks along; **Edit tracks**, then **+ Track** > **A track for a device** (under the tracks; also in Setup) makes a new
one in any set. Such a track shows in every song.

1. In the track's row pick the device (**Pick the device...**, red until one is picked). It's remembered by its name
   and found again on another USB port, also when Windows then calls it "2- HELIX" or "HELIX (2)". With two units of
   the same kind Hedron doesn't guess: pick the right one. Two units with exactly the same name (two HX Stomps on a
   Mac) show as "HX Stomp" and "HX Stomp #2", in the order the computer lists them: that order is all that tells
   them apart, so check with **Send now** which is which, and again when they were plugged in differently (the Gig
   check reminds you).
2. **Changes (3)** on the row says how many changes the track has in the selected song and opens their list, each at
   its bar and beat: *Bar 17, beat 1: Snapshot 3 (control 69 = 2)*. Fill in the boxes under the list and press
   **Add**. Click a line to load it into the boxes, then **Change the selected** or **Delete the selected**.
   **Channel** (there too) sends everything on one MIDI channel, or leaves it as recorded. **Timing** sends the
   track's changes early (or late), so the device has switched when the bar comes: a Helix takes a moment to change
   presets, so a track whose name says Helix or HX starts at **67 ms early**, as the band's REAPER tracks had it. If
   a switch still comes late (a drop in the sound on the beat), pick more; if it comes before the bar, less. The
   changes still show on the bar they're written on. Hedron also waits for the audio interface's own delay by
   itself, so this is only for the device.
3. **Send now** sends what's in the boxes straight away, so you can watch the device react. Double-clicking a line
   sends that line.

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

The Timeline tab has two modes, **Lights** and **Show** (the switch at the left of the toolbar; the app remembers the last
one). Lights is the light show as before. Show puts the show's other lanes under the parts, on the same bars:

- **One lane per MIDI track** (*Helix Jan*, *Helix Rene*), with each change as a mark in the device's words:
  *Preset 02B*, *Snapshot 3*, *Footswitch 2* (or *Program 5*, *Control 69 = 2*, a note's name for other devices).
  Where marks are close the words get shorter (*02B*, *Snap 3*, *FS 2*) and go on a second row; a mark with only a
  dot under it has no room for its words: point at it, the tooltip says it whole.
- **Count-ins**: extra count-ins inside a song, before a break or after a stop. **Beeps** (the beep of the band's
  REAPER sets, every beat the same, clear over the click) or the **Voice** (*one, two, three, four*, the voice files of the spoken count, up to eight).
  They play on the Cues output at the spoken cues' volume, in time with the tempo, also when the metronome is off or
  on count-in only.
- **Say**: a word or two said at a moment of a song (*Break*, *Chorus*, *Stop*), in the computer's voice like the
  songs' names (the file is made once, in the voice folder), on the Cues output.

| To | Do this |
|---|---|
| Add | With the Draw tool click the lane, or double-click it with any tool. A small editor opens there: a change starts as the one before it (type the next snapshot), a count-in as a bar's beats on the nearest bar. **Add**. |
| Hear it on the device | **Send now** in the change's editor sends it straight away (as in the Changes list). |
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

*The song's click doesn't match (the count-in ends and nothing plays for a while):* the file starts with silence.
Right-click its clip > **Start at its first sound** (or the song's settings > **Start at the first sound**). Moves and
cuts are steps for Undo too; the Erase tool and Delete leave audio alone.

Every one of these is a step for **Undo** (Z, the Undo button, Cmd/Ctrl+Z) and puts the star in the title until the
set is saved. The Set tab's **Changes (n)** and the Changes list show the same changes: what you add in one shows in
the other. A track's offset (a Helix track sends 67 ms early) changes when the change goes out, not where it shows:
the lane shows it on the bar where it's written, as REAPER does.

### Gig check

**GIG CHECK** reads everything a show needs and says in plain words what's wrong and how to fix it. The heading says
how it stands (*2 THINGS WON'T WORK IF YOU PLAY NOW*, or *ALL GOOD. READY TO PLAY.*). Then the list, **what's wrong
first**: red lines (marked **!**) are things that won't work, orange ones (**i**) are worth knowing, and what's fine
is folded into one line at the end (*7 things are fine: show them*). **Every line has its fix on the line:**

- audio files that are missing: **Find missing files...** (show Hedron the folder, it finds them by name)
- no audio interface, or not the one you chose: **Open Setup**, or **Pick the place...** when you're playing somewhere
  else today
- a role that goes to an output this interface doesn't have (the wrong place): **Pick the place...**
- a role that goes nowhere in this place: **Change the place...**
- no place picked yet: **Pick the place...**
- a MIDI device that isn't connected (a Helix), or a track for a device that doesn't know its device yet: **Pick the
  device...** chooses it right there
- the lights' device not picked or not answering: **Pick the device...** (the DoReMiDi box, the Open DMX cable, the DMX
  USB Pro, or Art-Net / sACN to everyone on the network)
- sample pads with MIDI notes but no input to listen to: **Pick the input...**
- *Still loading the songs...* after opening a set: you can play already; when the line is gone, a jump to any song
  starts at once
- the buffer (256 or 512 samples is safe for a show; it's in Setup, step 1, More settings) and how busy the computer is
- the place plays a light rig the set doesn't have (the set's first rig plays): pick the rig on the Lights tab, Patch
- looks of mine kept as made on another rig: Hedron's own version of them plays here (or they're dark); look at them
  before the gig

If something won't work when you press PLAY, the check comes up first; **Play anyway** starts the set and doesn't ask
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
  set keeps running, so the lights and the MIDI stay in time), GIG CHECK turns red and says so, and Hedron goes back
  to your interface by itself when it's there again.
- With no audio interface at all (none connected, or one that stopped answering), the sound stops and the transport
  bar (and Stage mode, in a banner across the top) says **NO SOUND**, but the lights keep running: the looks, the
  pads and the master work as they do while the set is stopped. When the interface is back, the sound and the set's
  clock take over again.
- **Light timing** below zero works as in REAPER: the lights lead the sound by that much.
- The lights line up with what you hear whichever way they're connected: with the Open DMX cable, the DMX USB Pro, a
  MIDI device, Art-Net or sACN
  Hedron holds the lights back by the time the sound needs to get out of the interface (in the app only).
- A track with a missing file is red on the Set tab, with **Find missing files...** above the table.
- Recordings (REC) go to their own folder (`~/Music/Hedron recordings` unless you pick another), never into the set's
  folder; the drum stems from a take are on muted tracks and travel with the set when it is saved as a folder.
- The interface, the output names and the places are kept on the computer, not in the set: the same set file plays on
  the rehearsal laptop and on the concert interface, each in its own place. Which rig a place plays is kept with the
  place; the rigs themselves are in the set.

---

ASIO is a registered trademark of Steinberg Media Technologies GmbH.  
ASIO is a trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries.
