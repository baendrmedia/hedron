#!/usr/bin/env python3
"""
First guess at a song's part markers, for the band to correct.

Finds the song's mix and drum items in the set project (by region), splits the song into sections on the click grid
(where timbre, harmony, loudness and drums change, preferring 4-bar phrases), groups sections that sound alike
(same letter = same part played again) and writes one named marker per section into a copy of the project.

    tools/autoshow/.venv/bin/python tools/autoshow/automark.py <set project> --region "Whispers" --out <copy.RPP> [--names names.json]

Without --names it prints the sections and their automatic names; --names gives a list of {"bar": n, "name": "..."}
to use instead (bar numbers as printed), so a person (or Claude) can name the parts after listening.
"""
import argparse, json, pathlib, re, sys, uuid
import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import analyse as A
import cues as C


def items(lines, track_name):
    """(position, length, soffs, file) of every audio item on a track."""
    out, track, cur = [], None, {}
    for l in lines:
        s = l.strip()
        if l.startswith("    NAME "):
            track = s[5:].strip('"')
        elif s.startswith("POSITION "):
            cur = {"pos": float(s.split()[1])}
        elif s.startswith("LENGTH ") and cur:
            cur["len"] = float(s.split()[1])
        elif s.startswith("SOFFS ") and cur:
            cur["soffs"] = float(s.split()[1])
        elif s.startswith("FILE ") and cur and track == track_name:
            out.append((cur["pos"], cur["len"], cur.get("soffs", 0.0), s[5:].strip().split('" ')[0].strip('"')))
            cur = {}
    return out


def media(project, f):
    p = pathlib.Path(f.replace("\\", "/"))
    return p if p.is_absolute() else pathlib.Path(project).parent / p


def sections(a, min_bars=4):
    bounds, nov, _ = A.segment(a, min_bars=min_bars)
    f = np.hstack([A._z(a["bar_mfcc"]), A._z(a["bar_chroma"])])
    f = f / (np.linalg.norm(f, axis=1, keepdims=True) + 1e-9)
    S = f @ f.T
    b = sorted(bounds) + [a["n_bars"]]
    segs = list(zip(b[:-1], b[1:]))

    def sim(x, y):
        n = min(x[1] - x[0], y[1] - y[0])
        return float(np.mean([S[x[0] + i, y[0] + i] for i in range(n)]))

    letters, label = {}, []
    for i, x in enumerate(segs):
        same = [j for j in range(i) if sim(x, segs[j]) > 0.65]
        label.append(label[same[0]] if same else chr(ord("A") + len(set(label))))
    loud = np.array([np.median(a["drum_db"][x0:x1]) for x0, x1 in segs])
    out = []
    for i, (x0, x1) in enumerate(segs):
        dens = float(a["drum_density"][x0:x1].mean())
        drums = loud[i]
        if drums < -40:
            feel = "no drums"
        elif drums < -25:
            feel = "soft drums"
        elif drums >= loud.max() - 1.5 and dens > 3:
            feel = "heaviest part"
        elif dens > 3:
            feel = "busy drums"
        else:
            feel = "full band"
        again = label[i] in label[:i]
        out.append({"bar": x0, "bars": x1 - x0, "part": label[i], "again": again,
                    "name": f"part {label[i]}{' again' if again else ''}, {feel}", "drums_db": round(float(drums), 1),
                    "density": round(dens, 1)})
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("project")
    ap.add_argument("--region", required=True)
    ap.add_argument("--mix-track", default="Track")
    ap.add_argument("--drum-track", default="Samples")
    ap.add_argument("--names", help="JSON list of {bar, name} to use instead of the automatic names")
    ap.add_argument("--out", help="copy of the project to write the markers into")
    args = ap.parse_args()

    lines = C.read_rpp(args.project)
    r0, r1 = C.regions(lines)[args.region]
    inside = lambda its: [i for i in its if r0 - 0.5 <= i[0] < r1]
    mix = inside(items(lines, args.mix_track))[0]
    drum = inside(items(lines, args.drum_track))
    point, bpm = C.tempo_at(lines, mix[0] + 0.01)
    bar = 4 * 60.0 / bpm
    mix_t0 = mix[0] - mix[2]                       # project time of the mix file's start
    off = (point - mix_t0) % bar                   # first bar line inside the mix file
    delay = (drum[0][0] - drum[0][2]) - mix_t0 if drum else 0.0
    t_of = lambda b: mix_t0 + off + b * bar
    if args.names:
        secs = [{"bar": n["bar"], "name": n["name"]} for n in json.loads(pathlib.Path(args.names).read_text())]
    else:
        a = A.analyse(str(media(args.project, mix[3])), str(media(args.project, drum[0][3])) if drum else None,
                      bpm=bpm, offset=off, drums_delay=delay)
        secs = sections(a)
    for s in secs:
        print(f"bar {s['bar']:3d}  {t_of(s['bar']):8.2f} s  {s['name']}")
    if args.out:
        src = [f'  MARKER 0 {t_of(s["bar"])!r} "{s["name"]}" 0 0 1 R {{{str(uuid.uuid4()).upper()}}} 0' for s in secs]
        if pathlib.Path(args.out).resolve() != pathlib.Path(args.project).resolve():
            pathlib.Path(args.out).write_bytes(pathlib.Path(args.project).read_bytes())
        n = C.copy_markers(src, args.out, r0, r1)
        print(f"wrote {n} markers into {args.out}")


if __name__ == "__main__":
    main()
