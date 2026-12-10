#!/usr/bin/env python3
"""After finish.py: the songs one after the other as Hedron puts them, no gap. Each song's area ends where its audio and
lights end, and the next song starts right there with its count-in (MAGA Quark's two bars) inside it; everything of
the later songs (markers, audio, the light show's items and parts, tempo) moves up with it, and tempo changes left in
the gap go.
    python3 tools/demo/close_gap.py "Resources/demo/Hedron demo.hedronset" """
import json, sys

path = sys.argv[1]
d = json.load(open(path))
eps = 1.0e-6

def shift_from(t0, delta):
    for m in d["markers"]:
        if m["time"] >= t0 - eps:
            m["time"] += delta
            m["end"] += delta
    for t in d["tracks"]:
        for c in t.get("clips", []):
            if c["position"] >= t0 - eps: c["position"] += delta
        for it in t.get("midiItems", []):
            if it["start"] >= t0 - eps:
                it["start"] += delta; it["end"] += delta
                notes, ccs = it.get("notes", []), it.get("ccs", [])   # flat: start, end, pitch, velocity, muted / time, number, value, status
                for i in range(0, len(notes), 5):
                    notes[i] += delta; notes[i + 1] += delta
                for i in range(0, len(ccs), 4):
                    ccs[i] += delta
    for p in d["tempo"]:
        if p["time"] >= t0 - eps: p["time"] += delta
    for s in d["show"]["songs"]:
        for p in s.get("parts", []):
            if p["seconds"] >= t0 - eps: p["seconds"] += delta
    for c in d.get("countIns", []):
        if c["time"] >= t0 - eps: c["time"] += delta

while True:
    regions = sorted((m for m in d["markers"] if m.get("region")), key=lambda m: m["time"])
    moved = False
    for a, b in zip(regions, regions[1:]):
        # where song a really ends: its audio and its light show's items that start in it
        content = [c["position"] + c["length"] for t in d["tracks"] for c in t.get("clips", []) if a["time"] - eps <= c["position"] < b["time"]]
        content += [it["end"] for t in d["tracks"] for it in t.get("midiItems", []) if a["time"] - eps <= it["start"] < b["time"]]
        end = max(content) if content else a["end"]
        if b["time"] - end > 1.0e-3:
            d["tempo"] = [p for p in d["tempo"] if not (end + eps < p["time"] < b["time"] - eps)]   # tempo left in the gap
            delta = end - b["time"]
            a["end"] = end
            shift_from(b["time"], delta)
            moved = True
            break
    if not moved:
        break

json.dump(d, open(path, "w"), separators=(",", ":"), ensure_ascii=False)
print([(m["name"], round(m["time"], 3), round(m["end"], 3)) for m in d["markers"] if m.get("region")])
