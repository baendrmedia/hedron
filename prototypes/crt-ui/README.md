# Hedron UI: the tube (prototypes)

Clickable prototypes of a new Hedron frontend, to settle the design before any of it is built in the app. Plain
HTML and JS with made-up data: no audio, no lights, no files. Nothing in `Source/` uses them.

**Open `tube/index.html`** in Chrome or Edge, straight from disk. That is the current design. The other files are
earlier rounds, kept for comparison (see the end).

## The tube (`tube/`)

The interface is written for a low-resolution CRT, as software for an Apple II or an Amiga was. That is a hard
rule, not a look put on afterwards:

- **There is one framebuffer**, an array of pixels. Everything is put into it pixel by pixel; nothing is drawn
  smooth, scaled or blurred, and there is no HTML or CSS behind it. `fb.js` has the whole drawing set: fill, dotted
  fill, ordered-dither pattern, box and frame with stepped corners, line, bitmap text.
- **One tube pixel is 2 x 2 screen pixels** at 100% display scaling (3 x 3 at 150%, 4 x 4 at 200%, so the picture
  is the same size everywhere). A 2560 x 1440 screen is a 1280 x 720 tube; a 1920 x 1080 one is 960 x 540.
- **Type is one bitmap font**, Spleen: 6 x 12 a character, and 12 x 24 (exactly two by two cells) for the name
  and the clock only. There are no other sizes and no bold.
- **The grid is 6 pixels.** A text row is 12 high, a button 18. Lines are 1 pixel. Corners are steps: one missing
  pixel on controls, 4 pixels on panes and on the play key. A control is an exact square or at least twice as long as high.
- **Brightness comes in a few levels** of the one phosphor; anything in between is a pattern. The stage light is
  ordered dither in the lights' own colors.
- **Emphasis is brightness, or a half-bright bar under the brightest writing** (the current song, the part that
  plays, a switch that is on). Thin dark writing on a full-bright field does not survive a tube.
- **A button is a sign and a word, the sign first.** The sign is a 9 x 9 picture of what the button does, or a
  lamp where it chooses or switches something (hollow: off, filled: on). A button that does something says so
  with a verb, and only the verb (Save, Add, Edit, Set up): what it works on is said by where it stands. One that
  chooses names what it chooses. Things to do that sit in a pane's frame (Add in Songs, Reset in Monitor) follow
  the same rule; a choice there is a tab. Where only a
  square fits, the sign stands alone: the mixer's - and +, Mute on a narrow strip, and the transport's keys.
  Play is the one larger key, green while it would play and red while it would stop. A switch is the same width
  whether it says On or Off. The states are the same everywhere, selected rows and tabs included: idle is a
  frame, the pointer over it fills it faintly, on is a half-bright bar, on with the pointer over it a brighter
  bar, pressed is full bright. Every control says what it does in the bottom line while the pointer is over it.
- **A slider can have a place it sticks to**, marked above and below its track: 50% on the tube's settings, 0 dB
  on volumes. Shift lets the handle pass.
- **The mouse pointer is drawn by the tube** too, and what a control does is shown in the bottom line while the
  pointer is over it.
- **The picture tube is one shader over the finished picture** (scan lines with a Gaussian beam, a little blend
  along the line, glow, an aperture grille on the color monitor; after Timothy Lottes' public domain shader,
  without the curvature). Each of its parts has its own setting, and with all of them at 0 the picture is the
  same as with the tube off. Off shows the very same pixels, flat.

**Settings (F7)** is three panes that fill the page. *Monitor* runs top to bottom: Type (Color, the default: white
text, color shows meaning; or Monochrome: one phosphor in a few brightness levels), Brightness, Contrast, then
Tube simulation with its switch and, as its children, Scanlines, Grille (color monitor only), Softness, Glow,
Glow size and Flicker; they go dim and stop reacting when the simulation is off. The explanations are written
out where the window has room for them and are the tips in the bottom line otherwise. *Theme* (on the
monochrome monitor: *Phosphor*) has thirteen colors and one of your own; Hue and Strength show only while Custom
is chosen. On the color monitor the chosen color is the accent (what is selected, numbers, titles) and tints the
screen. *Preview* shows the clock, the roles, the buttons, a slider, a meter and the stage in the room that is
left. On the monochrome monitor nothing has a color of its own: blackout, mute and the lights of the stage are
brightness levels of the phosphor; only the swatches you pick a phosphor from keep their colors.

Pages: **Set, Show, Timeline, Mixer, Settings**, with the header and the transport. Lights and Help are
placeholders. The layout follows the window: columns narrow, labels shorten, low screens drop explanations and
let lists scroll. Smallest window tried: 1280 x 720 (a 640 x 360 tube).

What works: Space (play/stop), F1 to F7 or Ctrl+1 to 7 (pages), Page Up/Down (song), Alt+Left/Right (part),
1 to 8 (flash pads, hold; pads marked L latch). Click songs, parts, the part strip, the timeline. Sliders and
faders: drag (Shift: ten times finer), wheel, double-click for the default, click the track to jump. Click lights
in the stage view (Shift adds). Library, the lights' level (a bar to drag in the header, next to Blackout), Blackout, mutes, mixes,
and everything on the Settings page.

A link can open a state: `tube/index.html#tab=mixer&play=1&pos=150&mode=color&phosphor=green&crt=0&library=1`
(`mode=mono|color`, `scan`, `grille`, `soft`, `glow`, `glowSize`, `flicker`, `contrast`, `bright` from 0 to 1;
`still=1` stops the animation).

**Checked** in headless Chromium on Linux (software GL): 64 mouse and keyboard actions against the state they
should produce; every page at 2560 x 1340, 1920 x 1000, 1440 x 900 and 1280 x 720, at 150% and 200% scaling, for
controls outside the screen, overlapping controls and shapes that are neither square nor twice as long as high;
no script errors. Drawing a frame takes about 3 ms of script (960 x 500 tube).
**Not checked:** Chrome or Edge on Windows, a real GPU, touch. A canvas has no accessibility tree and no keyboard
focus ring; the prototype does not try to add them.

Files: `fb.js` (framebuffer, drawing, shader), `font.js` (the two Spleen sizes as bit rows), `model.js` (the
made-up set, the state, the clock), `ui.js` (controls, pages, input). Screenshots: `shots/tube-*.png`.
Sources: [crt-lottes.glsl](https://github.com/libretro/glsl-shaders/blob/master/crt/shaders/crt-lottes.glsl)
(public domain), [Spleen](https://github.com/fcambus/spleen) (BSD 2-Clause, `tube/LICENSE-spleen.txt`).

### Into the app

The app stays native JUCE, and this design maps onto it directly:

- One `juce::Image` of the tube's size (window size / 2). The same small drawing set, written against its pixel
  data: no `Graphics` anti-aliasing, no `Font`; the glyphs are the bit rows in `font.js`.
- The pages are drawn from the state every frame and leave hit regions behind, as in `ui.js`; or the same
  drawing set sits behind ordinary `Component`s whose bounds are in tube pixels.
- The image goes to the window through the fragment shader in `fb.js` (`juce::OpenGLContext`), or, with the CRT
  effect off or without OpenGL, as a nearest-neighbour 2x blit.
- Monitor type, color, contrast and the picture tube's switch, scanlines, grille, softness, glow, glow size and flicker become settings
  next to Terminal / Plain. The signs are the 9 x 9 bit rows in `ui.js`.

---

# Earlier rounds

Superseded by `tube/`; what follows describes them as they were.

| File | Design |
|---|---|
| `p1-console.html` | Console, the HTML version the tube design grew out of: a page laid out in tube pixels with bitmap fonts, photographed and shown through the shader. |
| `p2-slab.html` | Slab: filled slabs, pages on a rail at the left, a band for the playing song. |
| `p3-circuit.html` | Circuit: the song as a track around a rounded rectangle. |
| `v1-phosphor.html` | The first Phosphor prototype (amber, square corners). |

## The tube: one colour or full colour

In Console this is on the **Settings** page (F7); Slab and Circuit still have a Mono / Colour switch and five
swatches in the header.

- **One colour** (the default) is a one-colour tube on a black screen. Console offers thirteen phosphors (amber,
  deep amber, red-orange, yellow-green, three greens, cyan, blue, violet, three whites) and a colour of your own.
  Everything on the screen is that one colour in a few brightness levels. Only real light colours (the stage view,
  look previews, colour swatches) stay in true colour.
- **Full colour** is a colour tube with a shadow mask: text is warm white, and colour carries meaning (amber: what
  is selected, cyan: titles, green: running and levels, orange: the part that plays, red: blackout and mute).
  Parts, flash pads and mixer channels show their own colours.
- **Contrast** (both modes): 100% is a black screen; lower lifts the screen and the fills towards the text.
- **Scanlines** (how dark it gets between two scan lines), **Glow** (how far light spreads).
- **CRT effect**: off shows the same pixels on a flat screen, in the same colours and the same layout.

### The tube's pixels and the CRT pass (Console)

**One tube pixel is 2 x 2 screen pixels, always.** A 2560 x 1440 screen is a 1280 x 720 tube. Console is designed
for those pixels, as pixel art; nothing is drawn smooth and scaled down.

- **Type is bitmap type at the size it was drawn for.** Text is 5 x 11 pixels a letter (Scientifica), headings
  and the big buttons 8 x 16, the clock 12 x 24 (Spleen). There are no other sizes. A line of text is 12 high.
- **Lines are one pixel thick**, and every height, gap and padding is a whole number of pixels. A box that
  centres a line of text leaves an even number of pixels over. Rows are 16 high, buttons 16 (small 14, big 22).
- **Corners are 1 to 5 pixels.** Controls have no glow, blur or gradient of their own.
- Text is as large on the screen as before (about a 15 px font), so the layout holds what it held.
  The stage view and the timeline are drawn at the tube's size too.
- The rules are written out at the top of the stylesheet in `p1-console.html`; every length there is in tube pixels.

Why: text that is drawn smooth and then shown at half size has 4 tube pixels a letter, and no filter makes that
sharp (several were tried). A tube shows what it is given, so it is given letters made of whole pixels.

**The CRT pass** is one shader over the whole screen (`crt.js`). crt-lottes, crt-geom, crt-royale and
cool-retro-term all work the same way: the picture is a low-resolution raster and the shader draws it large. Each
row is one scan line, a beam that is brightest in its middle and falls off above and below. Along the line the
beam blends a little from one pixel to the next. Light blooms around bright things. A colour tube has a mask of
phosphor stripes. Here:

1. The page is laid out in tube pixels and a picture of it is taken at exactly that size.
2. A first shader cleans the picture: a browser smooths the edges of what it draws (a rounded corner, a slanted
   line in the stage view), and where two colours meet each pixel is pushed to the one it is nearer to. Soft
   things, such as the light in the stage view, are left alone.
3. A second shader draws those pixels to the window: Timothy Lottes' public domain CRT shader (scan lines with a
   Gaussian beam, pixel blend along the line, bloom, aperture grille in Full colour), without the screen
   curvature. The beam is tight, so a pixel keeps its edge and dark text on a lit row stays dark.

**In the prototype** the real UI is invisible and still takes the clicks; the picture is an SVG snapshot of the
page, taken whenever something changes. Taking it is slow, so with the CRT effect on, moving things (the clock,
meters, the stage view) update a few times a second here. The app renders its components straight into an image
of the tube's size, which costs nothing extra. Checked in Chromium on Linux with software rendering, at 100% and
150% display scaling; not run in Chrome or Edge on Windows, and not measured on a GPU.

Below about 1400 px of window width (700 tube pixels) the pages stack and scroll instead of sitting side by side.

Sources: [crt-lottes.glsl](https://github.com/libretro/glsl-shaders/blob/master/crt/shaders/crt-lottes.glsl)
(public domain), [libretro shader docs](https://docs.libretro.com/shader/crt/),
[CRT-Royale](https://docs.libretro.com/shader/crt_royale/),
[cool-retro-term](https://github.com/Swordfish90/cool-retro-term) (GPL, looked at for the approach only, no code
taken). Fonts: [Scientifica](https://github.com/oppiliappan/scientifica) (SIL Open Font License),
[Spleen](https://github.com/fcambus/spleen) (BSD 2-Clause).

## Shapes

Everything is a rounded rectangle. Nothing is a circle, a pill or an ellipse, and every control is either an exact
square or a clearly long rectangle, never something in between. In Slab and Circuit the corner radii are three
variables at the top of `phosphor.css` (`--r-s`, `--r`, `--r-l`); Console's are 1 to 5 tube pixels.

## What works

- **Space** plays and stops; the parts, the stage view, the timeline and the meters follow the song.
- **F1 to F6** (or Ctrl/Cmd+1 to 6) switch pages. **Page Up / Down** change the song.
- Click a song or a part to go there (in Circuit: click a stretch of the track). **Next / Previous** step through the parts.
- **Flash pads:** hold one (or keys **1 to 8**); pads marked L latch.
- **Sliders, faders and tiles:** drag (Shift: ten times finer), mouse wheel, arrow keys, double-click for the default.
- Click lights in the stage view (Shift adds). **Library** shows the looks; click one to see it on the stage.
- **BLACKOUT**, the lights' brightness, mutes, the mixer's mixes and pages.
- The windows resize down to a phone's width.

A link can open a state: `p3-circuit.html#tab=mixer&play=1&pos=150&mode=colour` (`tab`, `play`, `pos` in beats,
`library=1`, `mode=mono|colour`, `phosphor=amber|green|cyan|...`, `contrast=0.5`, `scan=0.5`, `glow=0.5`,
`still=1` for no animation).

`shots/` has a few screenshots of each design in both modes.

## Files

- `core.js`: what all designs share: the made-up set, the clock, the stage view and timeline drawing, sliders, keys,
  and the Mono / Colour and phosphor state. It decides nothing about looks.
- `phosphor.css`: what Slab and Circuit share: fonts, the colour roles (in Mono all derived from the one phosphor
  colour), the tube effects, the corner radii.
- `p*.html`: one design each: its page structure, its styling and its own extras.
  `p1-console.html` has its whole stylesheet inside it (the colour roles included), because the CRT pass takes a
  picture of the page and needs every rule at hand.
- `crt.js`: Console's CRT pass: the two shaders, the tube's size and the picture of the page.
- `fonts/`: Console's bitmap fonts, cut down to the Latin characters the UI uses: Scientifica regular and bold
  (5 x 11) and Spleen 8 x 16 and 12 x 24, with their licences. `tube-data.js` is the same four once more as
  data, for the picture. IBM Plex Mono, Departure Mono and VT323 are for Slab, Circuit and the first prototype.

## Into the app

The app stays native JUCE. What the chosen design needs there:

- A retained layout layer (flex/grid instead of hand-placed rectangles) and one set of animated controls (slider,
  fader, button, list row with hover, press and focus states), drawn with rounded rectangles throughout.
- The colour roles from `phosphor.css` as the theme in `UiCommon.h`: Mono computes them from one phosphor colour,
  Colour sets them one by one. The phosphor becomes a setting next to Terminal / Plain.
- The CRT pass: the components render into an offscreen image of half the window's size, laid out in that
  image's pixels, and a fragment shader (`juce::OpenGLContext`) draws it to the window. The two shaders are the
  ones in `crt.js`, as they are; scanline depth, glow and contrast are parameters.
- The pixel grid: the bitmap fonts drawn at their own sizes without smoothing and at whole-pixel positions
  (which makes the first, cleaning shader nearly idle), and every size in the layout a whole number of tube pixels.
- **Console:** the least new drawing; the lit bar on the current row.
- **Slab:** the Show page is rearranged around the band and the dock.
- **Circuit:** the lap (a stroked rounded rectangle cut into stretches) and the value tiles are new components.
