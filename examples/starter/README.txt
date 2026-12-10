HEDRON STARTER PROJECT
======================

An empty REAPER project to try Hedron with your own songs. Hedron is a lighting plugin: it runs the
light show from REAPER, in time with the song, and shows it on a stage view on screen. You don't need
any lights to try it.

In this folder:
  Hedron starter.RPP           the REAPER project: a "Song audio" track, a "Hedron" track with the plugin,
                               and one empty song region ("Song 1")
  Hedron starter show.hedron   the same show as a file (Hedron's Load button, or the standalone app)
  Hedron note names.txt        names for Hedron's notes in REAPER's MIDI editor (optional)

The show already has a small example rig (2 RGBW pars, 2 RGB pars behind the drums, 2 LED pixel bars,
1 Ignition par, 2 moving heads), 128 ready-made looks for it and flash pads. It has no songs yet:
those are yours.


1. INSTALL HEDRON (once)
------------------------
Download the newest build from https://github.com/baendrmedia/hedron-releases/releases

Windows: unzip Hedron-Windows.zip and copy the "Hedron.vst3" folder to
         C:\Program Files\Common Files\VST3
Mac:     unzip Hedron-macOS.zip and copy "Hedron.vst3" to  ~/Library/Audio/Plug-Ins/VST3
         The Mac build isn't signed: if macOS refuses it, run this once in Terminal:
         xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/Hedron.vst3

Then in REAPER: Options > Preferences > Plug-ins > VST > Re-scan.
Also in REAPER's Options menu, turn OFF "Chase MIDI note-on/CC/PC/pitch in project playback": otherwise
REAPER re-sends old MIDI every time you press play and Hedron jumps to old parts.
It has to be the VST3 in REAPER: the Timeline tab reads the song through REAPER.


2. PUT YOUR SONG IN
-------------------
1. Copy the "Hedron starter" folder somewhere of your own (it's your project from now on) and open
   "Hedron starter.RPP". Save it under a new name if you like.
2. Drag your song (mp3, wav...) onto the "Song audio" track at bar 3, so the region's first two bars
   are a count-in.
3. Set the project tempo to the song's tempo (the BPM box at the bottom of REAPER's window). Hedron's
   effects and the timeline grid follow it. If the song doesn't start on bar 1, move the audio so its
   first downbeat sits on a bar line.
4. Drag the end of the region "Song 1" to the end of your song and rename it to the song's name
   (double-click the region). Hedron's setlist follows: the song gets the region's name.
Open Hedron's window: click the FX button on the "Hedron" track. The Show tab's "Getting started" list
shows what's left to do.
(Another song later: put its audio on the track, select it and press + Song in Hedron's Show tab: Hedron
makes its region.)


3. MAKE THE PARTS (the quick way)
---------------------------------
Mark where the song's parts start, then let Hedron pick looks for them.

Easiest: in Hedron, Timeline tab (F2), press Mark, play the song and press 1 (calm) to 5 (loudest)
on your keyboard where each new part starts. Each press drops a marker on the nearest bar. A part that
comes again (the chorus): press its letter (A, B...) instead. Then Song > Name the marks to give the
parts real words ("Chorus 4 blue") and make them.

Or put REAPER markers yourself (press M while playing, double-click a marker to name it) with a few
words, like:
  Intro 1             a number 1-5 = how loud/intense the part is
  Verse 2 red         colours: red, orange, blue, purple, teal, white, warm
  Chorus 4 blue chase movement: breathe, pulse, chase, strobe, swap, build, still
  Bridge 3 heads sweep moving heads: sweep, circle, nod, up, cross, gobo, prism
  Outro 1 dark slow   dark = dimmer, slow/fast = speed
Markers with the same words are the same part (every "Chorus 4" plays the same look).

Then put REAPER's cursor in the song and choose Song > Parts from markers in the Timeline tab.
Hedron fills the song's parts, gives each one a look and writes the part changes into a MIDI item on
the Hedron track. Press play.

Without markers: double-click the empty parts lane in the Timeline, Add a part here, and type its words
("Intro 2"). Hedron makes the song's parts from that. To add more, double-click a part and choose
Part change at bar ...: a New part (with its words) or one the song already has (a chorus again).

Don't like a look? Double-click the part in the Timeline: Another look, or pick one yourself.
Double-click a marker on the Timeline's ruler to change its words, then press Parts from markers again.


4. ADD FLASHES
--------------
Flashes are short hits on top of the part's look: kick, snare, big hits in the part's colour, blackouts... (page 1)
In the Timeline tab each flash pad has a row:
  D (draw)   click a row to add a hit, drag right to make it longer
  B (paint)  drag along a row for a hit on every grid step
  Rec        record (the red dot): REAPER plays, you hold the pads' names in the timeline or play
             them from a MIDI pad controller (arm the Hedron track and turn on input monitoring)
Or let Hedron find them: Song > Flashes from the drums, from an audio drum track or programmed MIDI drums
(which pads, how many, how long, nudge earlier or later: it's all in that window).
Cmd/Ctrl+Z undoes (also in REAPER), Delete deletes, C / V copy and paste, X cuts.


5. MORE SONGS
-------------
Put the next song's audio after the first one, select it and press + Song in Hedron's Show tab (or add
a region yourself), then do steps 3 and 4 for it. Each song gets its own part list in Hedron's setlist.


6. REAL LIGHTS (optional)
-------------------------
- Patch tab (F3): your own fixtures and their DMX addresses. "Test each light" lights them one by one
  so you can check the addresses. The looks are made for the example rig,
  so with a different rig expect to adjust them (Look tab, Library) or let Parts from markers make new
  ones.
- OUT at the top of Hedron's window: MIDI out (to a DoReMiDi MIDI-to-DMX box through REAPER's MIDI
  output on the Hedron track), a MIDI device, or an Enttec Open DMX USB cable.

The full manual is in Hedron's Help tab (F7).
