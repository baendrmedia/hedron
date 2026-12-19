**Hedron 1.1, build 44**

The plugin in REAPER has the new interface too, moving heads are set up step by step, and the whole window is drawn by the new interface, the visualizer included.

**The plugin**
- The plugin looks and works like the app now: the same pages along the bottom and the same header. It leaves out only the Set and Mixer pages, because there the REAPER project is the set.
- Add, at the top of the setlist, makes a REAPER region over the selected audio. Right-click a song to rename it or delete it, and its region goes with it.
- The full screen button (four corners, or F11) puts Hedron over the whole screen. Space, Cmd/Ctrl+S and Cmd/Ctrl+Z still go to REAPER.

**Moving heads**
- Lights > Calibrate > Heads sets up each head step by step: find it, how it hangs, straight down, towards the audience, left or right, check the turn, level, where it may move, then aim it at each spot. Hedron shows where it should point, and you steer it until the real beam matches. It takes about two minutes a head.
- The aim pad and the arrow keys steer a head (Shift: ten steps at a time).
- Where it may move: either your looks move the head exactly as they're written, or you give it a range and the looks' movement is spread over that.
- The 3D view draws the heads as they're built, with their gobos and prism.

**MIDI clock**
- Clock, in a device track's MIDI changes sheet, sends the device MIDI clock at the set's tempo, so a Helix's delays and modulation follow the song.

**Timeline**
- Link is on from the start, and Follow comes back on each time you press play.
- Record sits in Mark's right-click menu. While a take runs, a red Recording button shows.
- The Paint options show only while Paint is the tool. The grid step is the Grid box's.
- No undo and redo arrows: Z and Y (or Cmd/Ctrl+Z) do the same.
- Beats in the ruler, Replace the audio, Normal speed, and added files go into the set's Media folder.

**The window**
- The visualizer, its buttons, the light's right-click menu, A light from a photo and About are all drawn by the new interface. The visualizer's buttons sit in one row, with the views in a dropdown, and the views can be changed on the Timeline too.
- Settings > Pixels sets how big the Terminal theme's pixels are. Auto is 3x on a Retina screen, so it no longer looks oversized on a MacBook.
- A tip that's cut off at the bottom shows whole next to the pointer after a moment.
- The setlist rows have no up and down arrows any more: drag a song to move it.

**Changed**
- The strobe limit is off unless you switch it on (Lights > Calibrate > Timing).

**Also new since build 42** (build 43 was never announced)

Build 43 brought light groups at work, help when your rig changes, venue rigs, and the arrow keys as in Stage mode everywhere.

**When your rig changes**
- Changes, over the rig on Lights > Patch, shows up as soon as your lights aren't as they were when you opened the set. It says which lights are gone, new, of another type, at another address or counted as another kind now, which moving head needs aiming again, and which song parts went dark or have fewer lights. Got it starts again from the rig as it is.
- Delete asks first, and says in how many song parts the lights are lit.
- The gig check says when the lights changed since the set was opened.

**Groups at work**
- A flash pad can light a group: right-click it on the Show page, Use the group. It takes the group's lights on whatever rig plays, and changes with the group.
- Your own looks understand your groups and single lights, so more of them follow the rig. Two lights of the same kind and side set differently no longer keep a look to one rig.

**Venues**
- Ours, next to a light's name on Lights > Patch: your own gear, the same light on every rig of the set. A change, a new name or deleting it on one rig does it on all of them.
- New rig > Our gear starts a venue's rig with only your own gear, so you just add the house lights.
- Sheet, over the rig, saves a patch sheet for the venue's light tech: each light's type, channel mode, universe and DMX addresses. Open it in a browser to print it or send it as a PDF.
- Eight DMX universes over Art-Net and sACN (U1 to U8 on the Patch page). The DoReMiDi box sends two, the Open DMX cable and the USB Pro one, and the Patch page says when a light is out of reach. Sets on two universes are saved exactly as before.
- sACN priority, next to the sACN universe: decides whether Hedron or the venue's desk wins when both send the same universe.

**Keys**
- The arrow keys work as in Stage mode on every page: Left and Right go to the song before and the next song, Up and Down to the part before and the next part. Page Up and Page Down still work. On the Timeline, with hits picked, the arrows move the hits.

**Fixed**
- Aiming the moving heads at a head position (Lights > Calibrate) moves them now, on the stage and in the visualizer. Before, they lit up but stayed where they were.
