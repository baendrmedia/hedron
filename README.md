# Hedron

*Named after the Shining Trapezohedron from Lovecraft's* The Haunter of the Dark*: the glowing gem that only light can keep the dark away from.*

Hedron plays a band's live set: backing tracks, click, cues, samples, MIDI for the guitar rig and the light show, all
lined up to the song. It runs as its own app (Mac and Windows) or as a plugin in REAPER (VST3, AU). Lights go out as
MIDI to a MIDI-to-DMX box, as DMX through an Enttec Open DMX or DMX USB Pro, or as Art-Net / sACN over the network.

**Using Hedron:** see the [user manual](docs/Hedron%20manual.md) (also `Hedron manual.html` in the download).

## Get it
- **Build it yourself, free:** see [docs/building.md](docs/building.md). Everything needed is in this repository
  (JUCE is fetched by CMake; the ASIO SDK for Windows is in `third_party/ASIOSDK`).
- **Ready-made builds:** for those who'd rather not build it, and to support the project, builds for Mac and
  Windows are on [Gumroad](https://baendr.gumroad.com/l/wzhslk), pay what you want from a few euros. Same code as
  here, nothing extra.

## Licence
Hedron is free software: you can redistribute it and/or modify it under the terms of the **GNU Affero General Public
License, version 3** ([LICENSE](LICENSE)). Anyone who passes on Hedron or a changed version of it, built or as source,
has to pass on its source code under the same licence. It comes with no warranty.

Third-party code, fonts and data and their licences: [THIRD_PARTY.md](THIRD_PARTY.md). The demo's two songs belong to
the bands Post Void and Banshee and are not under the AGPLv3 (all rights reserved, lent to the demo only:
[Resources/demo/NOTICE.txt](Resources/demo/NOTICE.txt)).
ASIO is a registered trademark of Steinberg Media Technologies GmbH.

## Install the plugin
### Windows
1. Unzip the build. Copy the `Hedron.vst3` folder to `C:\Program Files\Common Files\VST3\`.
2. In REAPER: *Options → Preferences → Plug-ins → VST → Re-scan*.
3. For the Open DMX or DMX USB Pro output, install FTDI's **D2XX / CDM driver** from ftdichip.com (it provides `ftd2xx.dll`).

### Mac
The Mac build isn't notarised by Apple: open it once with right-click > Open (or System Settings > Privacy &
Security > Open Anyway). Or build it yourself (`cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSL_COPY_AFTER_BUILD=ON && cmake --build build`).

## Starter project
Every build has a **Hedron starter** folder: an empty REAPER project with Hedron on a track, the band's rig, the 128
looks and the flash pads, but no songs, and a README that walks through putting in your own song, Parts from markers
and flashes. It's what to hand someone who wants to try Hedron. `tools/release/make_starter.py` builds it from
`examples/starter/` (the empty project and the README) and `examples/band-show.hedron`.

## Using it in REAPER
1. Put **Hedron** on a track (it passes audio through untouched).
2. Build your show on the Show tab: a **setlist** of songs, each made of **parts** (Intro, Verse, Chorus...) that point at looks in the **library**. Then drive it with MIDI on that track: a **program change** selects the song, **notes select its parts** (C-1 = part 1, C#-1 = part 2...), and **CC 20 / CC 21** (value ≥ 64) go to the next / previous part, e.g. from a foot switch. On the MIDI tab notes can be set to pick library looks directly instead (C-1 = A1 ... 128 looks in 8 banks of 16).
3. Choose the output at the top of the plugin:
   - **MIDI out of plugin (DoReMiDi via host)**: in the track's routing, send its MIDI hardware output to the DoReMiDi box.
   - **MIDI device (DoReMiDi direct)**: the plugin opens the box itself. Use this in the standalone app.
   - **Open DMX (USB)**: the plugin drives the Open DMX interface directly, with full 0–255 resolution.
4. CC 7 = master dimmer, CC 8 ≥ 64 = blackout (both changeable on the MIDI tab).
5. **Tempo:** effects and note-value fades follow the DAW's tempo and song position. **Tap** (next to the BPM in the header, or CC 22 from a foot switch) switches to your own tempo and lines the effects up with your taps; the display shows HOST or TAP. Switch back to the host on the MIDI tab.

Only one Hedron instance can use an output device at a time.

## Look
An old CRT terminal: amber phosphor on black, terminal fonts (VT323 and Share Tech Mono, SIL Open Font License, in `Resources/fonts`), scanlines and a curved screen edge. **F1 to F5** switch tabs. The CRT effect can be switched off on the Look tab.

## Auto-generated shows
For songs the band plays to REAPER's click. `tools/autoshow` listens to a render of the song, finds its sections on the click grid (count-in, intro, verses, choruses, bridges, breakdown, build, blast beats, outro) and writes the show for it:

```
tools/autoshow/run.sh "Song full mix.mp3" --drums "Song drums only.mp3" --name "Song" --bpm 90
```

- The mix must be rendered from the project start (bar 1), at the project's tempo. The drums-only render is optional but finds hits better.
- `examples/songs/<song>.json`: the song's parts with a library look each, picked by what the section is (loud repeating = chorus, quieter repeating = verse, swelling = build, blast beats = strobe...). A section that comes back gets a stronger look the next time. The looks per kind of section are in `ROLE_LOOKS` at the top of `autoshow.py` (`--colours red` or `blue`).
- `examples/songs/<song>.mid`: the cues. Put it on Hedron's track in REAPER at bar 1: a program change picks the song, notes switch the parts on the section downbeats, and a few flash-pad notes add a blinder on big entries, a strobe at the end of a build and blackouts on full stops.
- `examples/songs/<song>.html`: a timeline of what was found, to check before rehearsal.
- `examples/setlist.txt` lists the songs in show order (program change 0 = the first); `band-show.hedron` is rebuilt with all of them.

Change a look by hand in Hedron any time, or change `ROLE_LOOKS` and run it again.

## Pages
**Sliders** everywhere: hold **Shift** while dragging to move ten times slower (it picks up the value where it is, no jump), or click a slider and use the **arrow keys** (one step; Shift + arrow: ten). The mouse wheel steps evenly, one step per notch with Shift.

- **Show**: the **setlist** (add, rename, reorder songs) and the selected song's **parts** (click to jump, drag to reorder, big **Prev / Next**). **Library** opens the look library as an extra column: click a look to see and edit it, drag it into the parts list to add it to the song. A look's fade can be a time in ms or a note value (1/16 note up to 4 bars) that follows the tempo. Parts point at library looks, so changing a look changes it in every song that uses it. Under the stage view is the **flash bar**: 16 flash (bump) pads. Drag a library look onto a pad; it overrides only its lights (the selected ones when you drop it, or all; change with right-click) while held, with no fade, and lets go straight back to the main look. Right-click a pad to make it **latch** (press on / press off, orange outline), rename or clear it. MIDI notes from C7 (96) upward trigger F1 to F16: note on = flash, note off = release. Then the stage view (click/shift-click/drag to select fixtures), and the channel editor for the selected fixtures: values, colour swatches, and per-channel effects (sine, triangle, saw, square, pulse, random) synced to the song tempo. *Spread phase* turns an effect on several fixtures into a chase. Click a channel row to select it, **shift-click** for a range, **cmd/ctrl-click** to add or remove one (or use **Colours** / **All** / **None**): a change on one selected channel goes to all of them, e.g. select R, G, B, W, set FX to Sine and hi to 255 for a white fade.
- **Patch**: your fixtures (type + DMX address) and fixture types (the channel list from the manual). Per fixture you can also set the beam angle, size, **rotation** (90° = a bar standing upright), **Faces the audience** (drawn as a glowing face instead of a beam) and **On a stand**. *Load demo rig* fills in a made-up example to play with.
- **Look**: a **Selected light** panel (beam angle with Down/Up and mirroring for pairs, per-light beam width, size, rotation, faces audience, on a stand, behind the drum kit) that changes the stage view live, plus visualizer colours, glow, beams, haze, the drum kit, and quick layouts.
- **Calibrate**: per-light corrections. Select lights in the stage view and turn on **Test** (white, red, green, blue, or a pan/tilt position) to see them on the real rig while you adjust. **Colour gains** (and max dimmer) change what the light is sent, so a cheap par that goes blue on "all on" can be balanced to white without touching any look. For moving heads: **pan/tilt range** and the **centres** (facing the audience, straight up) make the stage view move like the real heads; **invert** and **limits** change what's sent. **Copy to all of this type** saves doing it twice. Calibration is saved with the show.
- **MIDI**: input settings, the DoReMiDi encoding, and a **mapping sheet** listing which MIDI note goes to which DMX channel, so the box can be set up to match.
  - **Load box setup** reads the `.txt` the DoReMiDi software exports, and Hedron then sends exactly what the box listens to (channels the box doesn't map are marked `!!`).
  - **Save box setup** writes a DoReMiDi setup for the whole rig, with fixture names on every row. Load it in the DoReMiDi software and upload it to the box. `examples/Hedron box setup.txt` is the one for the band rig (MIDI channel 16, note = DMX channel - 1).
  - Command line: `HedronTests --box-setup show.hedron out.txt` writes the same file.

Shows save as `.hedron` files (older `.slshow` files still open) (Save/Load at the top), and with the REAPER project.

## The band's look library
`examples/band-show.hedron` is the rig plus a ready-made library of 128 looks (8 banks), 16 flash pads and an example song, so a song is mostly clicking parts together:

| Bank | Looks |
|---|---|
| A | Solid colours: red, orange, white, blue, teal, purple, warm white, sunset; low versions; blackout; blinder |
| B | Stands one colour, back (drum backlights, heads, Ignition) another |
| C | Pars vs bars, and stage left vs right |
| D | Focus looks on a few lights: stands, bars, drum silhouette, heads on the drummer, Ignition spot, one side |
| E | Tempo-synced strobes: white 1/4, 1/8, 1/16, colour strobes, left/right, police, fast fixture strobe |
| F | Chases left to right, breathing, hits on the beat, left/right colour swaps |
| G | Moods: fire, ice, ocean, sunset, galaxy, neon, lightning, heartbeat, build-ups, ballad, silhouette, dark intro |
| H | Moving heads: sweeps, ballyhoo, on the drummer, fan out, crowd scan, gobos; heads-only looks for latching flashes |

It's generated by `tools/make_library.py` from `examples/band-rig.hedron`. Change a colour, the moving heads' colour-wheel order (`WHEEL`, still a guess) or their positions there and run `python3 tools/make_library.py` again.

## The band's rig
`examples/band-rig.hedron` contains the fixtures from the manuals: the two bars standing upright on stands, facing the audience, with an RGBW par on top of each; the 7-channel RGB pars and the two moving heads on the floor behind the drum kit, the Ignition par on a truss, and a drum kit in the middle (Look tab: on/off, position, size). On Windows you can also open a `.hedron` file *with* `Hedron.exe`.

| Fixture | Mode | Address |
|---|---|---|
| RGBW Par 14×4in1 (green manual) ×2 | 8 ch | 1, 9 |
| RGB Par (folded sheet) ×2 | 7 ch | 17, 24 |
| LED pixel bar ×2 | 11 ch | 31, 42 |
| Ignition LED Mini Studio PAR One ×1 | 7 ch | 53 |
| Moving head spot (AliExpress) ×2 | 12 ch | 60, 72 |

These addresses are a suggestion. Set them on the fixtures, or change them on the Patch page to whatever the fixtures are set to now. Moving heads: channels 11 and 12 weren't in the manual photo and are guessed (program, reset). Program/function channels must stay at 0 for DMX control (11-channel bar: channel 3 at 0–5 makes channels 9–11 the colour).

## Building
CMake 3.22+, a C++20 compiler; JUCE 9 is fetched automatically.
```
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/HedronTests_artefacts/Release/HedronTests
```

## Credits

The fixture library built into Hedron (`Resources/fixture-library.zip`) is the [Open Fixture Library](https://open-fixture-library.org) (MIT licence, Copyright (c) 2017 Florian & Felix Edelmann; the licence ships inside the zip). Refresh it with `tools/fixture_library/update.sh`.
