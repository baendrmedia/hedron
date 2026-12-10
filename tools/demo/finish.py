#!/usr/bin/env python3
"""The last step of the demo set (tools/demo/README.md): from the set the build script saved, keep what a newcomer
needs (the songs' audio as one backing track, Hedron's light show), drop the band's devices and voices (Helix MIDI
tracks, spoken guides, beeps, the drum stem), point the audio at the demo's MP3s, give Whispers its full name, and
write it compactly as Resources/demo/Hedron demo.hedronset.
    python3 tools/demo/finish.py "<saved Hedron demo.hedronset>" "Resources/demo/Hedron demo.hedronset" """
import json, os, sys

src, dst = sys.argv[1], sys.argv[2]
d = json.load(open(src))
AUDIO = {"Whispers in the Void - FINAL.wav": "Media/Whispers in the Void.mp3",
         "MAGA Quark Export_27.mp3": "Media/MAGA Quark.mp3"}
NAMES = {"Whispers": "Whispers in the Void"}

for m in d["markers"]:
    if m.get("region") and m["name"] in NAMES:
        m["name"] = NAMES[m["name"]]
for s in d["show"]["songs"]:
    if s.get("regionName") in NAMES:
        s["regionName"] = NAMES[s["regionName"]]

tracks = []
for t in d["tracks"]:
    if t.get("kind") == "hedron":
        tracks.append(t)
        continue
    clips = [c for c in t.get("clips", []) if os.path.basename(c["file"]) in AUDIO]
    if t.get("kind", "audio") != "audio" or not clips:
        continue
    for c in clips:
        c["file"] = AUDIO[os.path.basename(c["file"])]
    t["clips"], t["name"], t["role"] = clips, "Song", "Song"   # plays at every place (an "Original" plays only on the laptop)
    tracks.append(t)
d["tracks"] = tracks
d.setdefault("metronome", {})["countInOnly"] = True           # through the computer's speakers: the click only before each song
out = d["show"].setdefault("output", {})                        # the lights off: a newcomer has the band's MIDI box nowhere
out["mode"], out["device"] = 0, ""

json.dump(d, open(dst, "w"), separators=(",", ":"), ensure_ascii=False)
print([(m["name"], round(m["time"], 1)) for m in d["markers"] if m.get("region")],
      [(t.get("name"), [c["file"] for c in t.get("clips", [])]) for t in d["tracks"]])
