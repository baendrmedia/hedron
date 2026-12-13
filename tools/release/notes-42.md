**Hedron 1.0.1**

Fixes from the first day with 1.0, the 3D view on Windows and Linux, and a bored band.

**Smoother**
- The visualizer shows 60 pictures a second while the lights move, in step with the screen, so fast strobes flash evenly again. In Terminal it also costs about half as much as before.
- No more short stalls about once a second: checking for unsaved changes no longer holds up the screen.
- Terminal uses the computer's own pointer for now. The drawn one lagged behind the hand and sometimes showed twice.
- The lights change smoothly whatever the audio buffer: at 1024 samples too, they're worked out in steps of at most 5 ms, and drawing the visualizer no longer holds them up.

**The 3D view**
- It works on Windows and Linux now too.
- The band waits for the song: in the count-in and the pause after a song it stands ready, and it starts playing with the song's own sound. When the set stops it gets bored: arms crossed and a foot tapping, a look at the watch, a look round.
- Your logo also hangs on a black banner on the back wall. Its place, height and size are on the Lights page (Look, next to the logo).
- In Terminal the 3D view gets the picture tube too. 2D keeps its colours exactly as they are, for programming.

**New**
- The Timeline's visualizer goes all the way down, and Window puts it in a window of its own for a second screen or a projector. It stays open on every page and in Stage mode. Drag the gap between it and the timeline to make it wider or narrower.
- Click or drag along the song's bar, in the bottom line and in Stage mode, to go there. While the set plays it plays on from there. In Stage mode not while the mouse is locked.
- The rehearsal lights can show one of your looks instead of the warm white: Use for the rehearsal lights in a look's menu. It's saved with the show, and right-clicking the Rehearsal lights button goes back.
- Light groups: Lights > Patch has a Groups list. Hedron's own groups (All, Front, Front L, Bars, Heads ...) and your own (New, of the picked lights). Each rig has its own lights in them. Looks and pads don't use groups yet.
- Linux: Setup's buffer menu works with JACK and PipeWire (128 to 2048 samples).

**Fixed**
- After switching the theme, REC's inputs, Setup, Gig check and a song's sheets opened in the old interface. They stay in the new one now.
- In the Timeline's Show view, the audio tracks' edges can be dragged again to make them taller, and the middle mouse button moves the view anywhere, also in the empty room under the tracks.
- The visualizer's own window has the new interface's buttons.
