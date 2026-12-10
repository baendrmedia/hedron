# The demo set (Try the demo)

Two songs of the bands Hedron was made for, with their real light shows: "Whispers in the Void" (Post Void) and
"MAGA Quark" (Banshee). The songs are the bands' own, all rights reserved (`Resources/demo/README.md`).

What's built in: `Resources/demo/Hedron demo.hedronset` (into every Hedron) and the two MP3s (into the app only, the
`HedronDemo` binary data in CMakeLists.txt). `Source/DemoSet.cpp` writes them to `~/Documents/Hedron demo` on Try the demo.

How it was made (9 Dec 2026), to make it again after the shows change:

1. Copy the two sets (read only: never write to the SD card) and make the MP3s:
   `ffmpeg -i "<SD>/Post Void Set/Media/Whispers in the Void - FINAL.wav" -codec:a libmp3lame -b:a 160k "Resources/demo/Whispers in the Void.mp3"`
   `ffmpeg -i "<SD>/Banshee Set/Media/MAGA Quark Export_27.mp3" -codec:a libmp3lame -b:a 160k "Resources/demo/MAGA Quark.mp3"`
2. Put the copies' paths and a scratch folder into `tools/demo/build-demo.txt` (the `<...>` places) and run it: it
   opens the Post Void set, starts a new set (which keeps the rig and the looks, not the songs), takes Whispers and
   MAGA Quark with Songs from another set, and saves the set file:
   `HEDRON_APP=<the built app's binary> HEDRON_UI_PREFIX=demo HEDRON_UI_OUT=<scratch2> Tests/ui/run.sh tools/demo/build-demo.txt`
3. `python3 tools/demo/finish.py "<scratch>/Hedron demo.hedronset" "Resources/demo/Hedron demo.hedronset"`: keeps the
   music and the light show, drops the Helix tracks, spoken guides, beeps and drum stem, points at the MP3s.
4. Build; `Tests/ui/demo.txt` and the unit tests check it.
