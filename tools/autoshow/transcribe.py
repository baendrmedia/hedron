#!/usr/bin/env python3
"""
Hedron shows from a band's old hand-made light shows.

Before Hedron, the bands programmed their lights by hand in REAPER: one MIDI track per light and side ("U1 Ali 1",
"U2 Amazon", ...) whose notes and CCs the DoReMiDi box turned into DMX through the band's old box setup. This tool
plays those tracks back into DMX the way the box did, reads off what every light did, and writes the same show for
Hedron:

    parts        the song's sections (where the lights' main state changes), each with its own look in My looks
                 holding what the lights mostly did there (colour and brightness per light, hard cuts)
    flash notes  everything else (the drum pars flashing on the hits, a light switching colour for a beat, the front
                 going dark, the bars punching up), on the show's flash pads: one pad per light group and colour

Songs the band never programmed get parts only (looks from a song they did, by section), for the band to add the
flashes ("flashes": true in a song's "borrow" loops the source song's flashes instead). Flash notes already in a
song's cue item are always kept when the project is written again.

    tools/autoshow/run_transcribe.sh examples/banshee/banshee.json [--project <new set project>]

The config names the old project, the old box setup, which tracks to read and which songs (regions) to take. The
rig is Hedron's (examples/band-show.hedron): an old DMX channel means the light Hedron has at that address and
universe (U1 = universe 1 = left, U2 = universe 2 = right). Old colours outside the house palette are moved into it
(green -> teal, yellow -> orange). Writes <show>.hedron with the rig, the factory looks, the show's pads, its songs and
its looks, a preview page per song, and with --project the cue items on the project's Hedron track.
"""
import argparse, base64, bisect, collections, html, json, pathlib, re, sys
import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import cues as C
import autoshow as S

ROOT = pathlib.Path(__file__).resolve().parents[2]
BAND_SHOW = ROOT / "examples" / "band-show.hedron"
DT = 0.01                                  # seconds per sample
N_FACTORY = 128

# house palette (names -> rgb direction) and where old colours outside it go
PALETTE = {"red": (1, 0, 0), "white": (1, 1, 1), "blue": (0, 0, 1), "purple": (1, 0, 1), "teal": (0, 1, 1),
           "orange": (1, 0.35, 0), "green": (0, 1, 0), "yellow": (1, 1, 0), "warm": (1, 0.8, 0.5), "pink": (1, 0, 0.5)}
INTO_HOUSE = {"green": "teal", "yellow": "orange", "warm": "white", "pink": "purple"}
A_LOOK = {"red": 0, "orange": 1, "white": 2, "blue": 3, "teal": 4, "purple": 5}       # factory A1-A6
BLACKOUT, BLINDER, STROBE, STROBE_8 = 14, 15, 66, 65
N_PADS = 48


# ---------------------------------------------------------------------------------------------------------------
# REAPER project: tempo map, tracks, MIDI items

def read_rpp(path):
    return pathlib.Path(path).read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n").split("\n")


def tempo_map(lines):
    head = next(l for l in lines if l.startswith("  TEMPO ")).split()
    pts = []
    if "  <TEMPOENVEX" in lines:
        k = lines.index("  <TEMPOENVEX") + 1
        while lines[k].strip() != ">":
            w = lines[k].split()
            if w[0] == "PT":
                pts.append((float(w[1]), float(w[2])))
            k += 1
    if not pts or pts[0][0] > 0:
        pts.insert(0, (0.0, float(head[1])))
    q = [0.0]
    for a, b in zip(pts, pts[1:]):
        q.append(q[-1] + (b[0] - a[0]) * a[1] / 60)       # square tempo steps
    return pts, q


def t2q(tm, t):
    pts, q = tm
    i = max(0, bisect.bisect_right([p[0] for p in pts], t) - 1)
    return q[i] + (t - pts[i][0]) * pts[i][1] / 60


def q2t(tm, qn):
    pts, q = tm
    i = max(0, bisect.bisect_right(q, qn) - 1)
    return pts[i][0] + (qn - q[i]) * 60 / pts[i][1]


def bpm_at(tm, t):
    pts, _ = tm
    return pts[max(0, bisect.bisect_right([p[0] for p in pts], t + 1e-6) - 1)][1]


def tracks(lines):
    out, stack = [], []
    for l in lines:
        s = l.strip()
        if s.startswith("<"):
            tag = s[1:].split()[0]
            stack.append(tag)
            if tag == "TRACK":
                out.append(dict(name="", midiout=None, mute=0, items=[], recv=[]))
            elif tag == "ITEM" and out:
                out[-1]["items"].append(dict(pos=0.0, len=0.0, loop=0, mute=0, soffs=0.0, rate=1.0, ticks=960, srclen=0, ev=[]))
            continue
        if s == ">":
            stack.pop()
            continue
        if not out or not stack:
            continue
        T, top = out[-1], stack[-1]
        w = s.split()
        if top == "TRACK":
            if w[0] == "NAME":
                T["name"] = s[5:].strip('"')
            elif w[0] == "MIDIOUT":
                T["midiout"] = int(w[1])
            elif w[0] == "MUTESOLO":
                T["mute"] = int(w[1])
            elif w[0] == "AUXRECV":
                T["recv"].append(int(w[1]))       # a send from that track (index in the project) into this one
        elif top == "ITEM" and T["items"]:
            I = T["items"][-1]
            if w[0] in ("POSITION", "LENGTH", "SOFFS"):
                I[{"POSITION": "pos", "LENGTH": "len", "SOFFS": "soffs"}[w[0]]] = float(w[1])
            elif w[0] in ("LOOP", "MUTE"):
                I[w[0].lower()] = int(w[1])
            elif w[0] == "PLAYRATE":
                I["rate"] = float(w[1])
        elif top == "SOURCE" and T["items"] and len(stack) > 1 and stack[-2] == "ITEM":
            I = T["items"][-1]
            if w[0] == "HASDATA":
                I["ticks"] = int(w[2])
            elif w[0] in ("E", "e") and len(w) >= 4:
                I["srclen"] += int(w[1])
                I["ev"].append((I["srclen"], int(w[2], 16), int(w[3], 16), int(w[4], 16) if len(w) > 4 else 0))
    return out


def item_events(tm, I):
    """(time, status, data1, data2) in project seconds; looped items repeat, everything stops at the item's end."""
    if I["mute"] or not I["ev"]:
        return []
    q0, qend = t2q(tm, I["pos"]), t2q(tm, I["pos"] + I["len"])
    loop_q = I["srclen"] / I["ticks"]
    soff_q = t2q(tm, I["pos"] + I["soffs"]) - q0 if I["soffs"] else 0.0
    out, rep = [], 0
    while True:
        base = q0 - soff_q + rep * loop_q
        if base >= qend:
            break
        for tk, st, a, b in I["ev"]:
            qn = base + tk / I["ticks"] / I["rate"]
            if qn < q0 - 1e-9:
                continue
            if qn >= qend - 1e-9:
                break
            if st & 0xF0 in (0x80, 0x90, 0xB0):
                out.append((q2t(tm, qn), st, a, b))
        if not I["loop"] or loop_q <= 0:
            break
        rep += 1
    return out


def regions(lines):
    return C.regions(lines)


# ---------------------------------------------------------------------------------------------------------------
# the old box: MIDI -> DMX

def box_rows(path):
    """{(status, number): dmx channel 1..1024} from a DoReMiDi setup file (see Source/DoremidiSetup.h)."""
    d = pathlib.Path(path).read_bytes()
    i = d.index(b"download request\0")
    table = d[i + 256:i + 256 + 3072 * 8]
    rows = {}
    for r in range(3072):
        b = table[r * 8:r * 8 + 8]
        if b[0]:
            rows.setdefault((b[0], b[1]), (b[2] | ((b[3] & 3) << 8)) + 1)
    return rows


def dmx_changes(cfg, lines, tm):
    """[(time, universe 1/2, channel 1..512, value)] from the old light tracks, sorted by time."""
    rows = box_rows(ROOT / cfg["box_setup"] if not cfg["box_setup"].startswith("/") else cfg["box_setup"])
    out = []
    all_tracks = tracks(lines)
    for T in all_tracks:
        # muted tracks are left out, unless the config says the old show's tracks were muted later ("include_muted")
        if (T["mute"] and not cfg.get("include_muted")) or not T["midiout"] or T["midiout"] < 0 or (T["midiout"] & 31) == 0:
            continue
        if not any(T["name"].startswith(p) for p in cfg["tracks"]):
            continue
        notes = not any(x in T["name"] for x in cfg.get("cc_only_tracks", []))
        ch = (T["midiout"] & 31) - 1                       # the track's MIDI output forces this channel
        # "follow_sends": what other tracks send into this one goes out here too (the old shows mirrored the left
        # side's tracks into the right side's this way: U1 Ali -> U2 Ali)
        items = list(T["items"])
        if cfg.get("follow_sends"):
            for src in T["recv"]:
                if 0 <= src < len(all_tracks):
                    items += all_tracks[src]["items"]
        for I in items:
            for t, st, a, b in item_events(tm, I):
                kind = st & 0xF0
                if kind != 0xB0 and not notes:
                    continue
                d = rows.get(((0xB0 if kind == 0xB0 else 0x90) | ch, a))
                if d is None:
                    continue
                v = 0 if kind == 0x80 or b == 0 else min(255, round(b * 2.01))
                out.append((t, 1 if d <= 512 else 2, (d - 1) % 512 + 1, v))
    out.sort(key=lambda e: e[0])
    return out


def sample(changes, t0, t1):
    """DMX state every DT seconds from t0 to t1: array (n, 3, 513). Everything starts at 0 at the start of the
    project (where the old shows set their master dimmers) and holds its last value, like the box."""
    st = np.zeros((3, 513))
    n = int((t1 - t0) / DT) + 1
    out = np.zeros((n, 3, 513), dtype=np.uint8)
    k = 0
    while k < len(changes) and changes[k][0] < t0:
        _, u, d, v = changes[k]
        st[u][d] = v
        k += 1
    for s in range(n):
        t = t0 + s * DT
        while k < len(changes) and changes[k][0] <= t + 1e-9:
            _, u, d, v = changes[k]
            st[u][d] = v
            k += 1
        out[s] = st
    return out


# ---------------------------------------------------------------------------------------------------------------
# lights: what each one did

def colour_name(rgb):
    m = max(rgb)
    if m < 0.12:                  # a colour left on under a nearly closed dimmer reads as dark on stage
        return "off"
    v = np.asarray(rgb) / m
    best = min(PALETTE, key=lambda k: float(np.sum((v - np.array(PALETTE[k])) ** 2)))
    return INTO_HOUSE.get(best, best)


class Rig:
    def __init__(self, show):
        self.show = show
        self.types = show["types"]
        self.fix = show["fixtures"]
        self.by_name = {f["name"]: i for i, f in enumerate(self.fix)}

    def channels(self, fi, type_override=None):
        f = self.fix[fi]
        kinds = self.types[f["type"] if type_override is None else type_override]["channels"]
        base = (f.get("universe", 1) - 1) * 512 + f["address"] - 1          # 0-based index into the look values
        return {k: base + i for i, k in reversed(list(enumerate(kinds)))}   # first channel of each kind wins


def light_states(rig, cfg, frames):
    """Per fixture: (names, levels) arrays over the samples. Level-only lights (the bars, whose old mode chose
    colours by program) get "on" with their dimmer level."""
    out = {}
    for fi, f in enumerate(rig.fix):
        u = f.get("universe", 1)
        a = f["address"]
        old_type = cfg.get("old_types", {}).get(f["name"])
        kinds = rig.types[f["type"] if old_type is None else old_type]["channels"]
        get = lambda k: frames[:, u, a + kinds.index(k)].astype(float) / 255 if k in kinds else None
        dim = get("Dimmer")
        if f["name"] in cfg.get("level_only", []) or get("Red") is None:
            lvl = dim if dim is not None else np.zeros(len(frames))
            names = np.where(lvl > 0.06, "on", "off")
            out[fi] = (names, lvl)
            continue
        r, g, b = get("Red"), get("Green"), get("Blue")
        w = get("White")
        if w is not None:
            r, g, b = np.minimum(1, r + w), np.minimum(1, g + w), np.minimum(1, b + w)
        d = dim if dim is not None else 1.0
        rgb = np.stack([r * d, g * d, b * d], axis=1)
        cache, names = {}, []
        for row in rgb:
            key = tuple(np.round(row * 20).astype(int))
            if key not in cache:
                cache[key] = colour_name(row)
            names.append(cache[key])
        out[fi] = (np.array(names), rgb.max(axis=1))
    return out


# ---------------------------------------------------------------------------------------------------------------
# parts and flashes

def dominant(names, levels=None):
    c = collections.Counter(names.tolist())
    return c.most_common(1)[0][0]


def group_state(states, fis):
    """A group follows its first light (the old shows mirror left and right)."""
    return states[fis[0]]


def bar_level_class(names, levels):
    return np.where(names == "off", "off", np.where(levels > 0.6, "full", "low"))


def segment(groups, states, n, spb, min_bars=2, max_parts=40):
    """Part starts (sample indices): bars whose main state matches run together; short runs join the part before."""
    nbars = int(np.ceil(n / spb))
    sig = []
    for b in range(nbars):
        a, z = int(round(b * spb)), min(n, int(round((b + 1) * spb)))
        if z <= a:
            break
        sig.append(tuple(dominant(states[g][0][a:z]) for g in groups))
    while True:
        runs = []                                   # (first bar, length, signature)
        for b, s in enumerate(sig):
            if runs and runs[-1][2] == s:
                runs[-1][1] += 1
            else:
                runs.append([b, 1, s])
        merged = []
        for r in runs:
            if merged and r[1] < min_bars:          # too short for a part of its own: its flashes do it
                merged[-1][1] += r[1]
            elif merged and merged[-1][2] == r[2]:
                merged[-1][1] += r[1]
            else:
                merged.append(list(r))
        if len(merged) <= max_parts:
            return [int(round(b * spb)) for b, _, _ in merged]
        min_bars *= 2


# ---------------------------------------------------------------------------------------------------------------

def look_values(show, colour):
    return bytearray(base64.b64decode(show["presets"][A_LOOK[colour]]["values"]))


def build_song(cfg, rig, song, frames, t0, bpm):
    groups = cfg["groups"]                                  # name -> [fixture names]
    gfix = {g: [rig.by_name[n] for n in fs] for g, fs in groups.items()}
    st = light_states(rig, cfg, frames)
    n = len(frames)
    level_only = set(cfg.get("level_only", []))
    gstate = {}
    for g, fis in gfix.items():
        names, lv = group_state(st, fis)
        if rig.fix[fis[0]]["name"] in level_only:
            names = bar_level_class(names, lv)
        gstate[g] = (names, lv)
    spb = 4 * 60.0 / bpm / DT                               # samples per bar
    main_groups = [g for g in groups if g not in cfg.get("flash_only_groups", [])]
    starts = segment(main_groups, gstate, n, spb, cfg.get("min_part_bars", 2))
    starts.append(n)

    def base_of(a, z):
        b = {g: dominant(gstate[g][0][a:z]) for g in groups}
        for g in cfg.get("flash_only_groups", []):
            b[g] = "off"
        return b

    # neighbouring parts that end up with the same main state are one part
    k = 1
    while k < len(starts) - 1:
        if base_of(starts[k - 1], starts[k]) == base_of(starts[k], starts[k + 1]):
            del starts[k]
        else:
            k += 1

    parts, events = [], []
    accents = "pads" in cfg            # the show's pads are accents (white / bright per light), not colours
    level_groups = {g for g, fs in groups.items() if fs[0] in level_only}
    for pi in range(len(starts) - 1):
        a, z = starts[pi], starts[pi + 1]
        base = {g: dominant(gstate[g][0][a:z]) for g in groups}
        offcol = {}
        if accents:
            # a light that goes dark at all in the part (>10% of the time) sits dark in the look and everything it does
            # there is a flash; a light that's on throughout keeps its colour and only its white hits are flashes
            for g in groups:
                names = gstate[g][0][a:z]
                lit = names != "off"
                coloured = names[lit & (names != "white")] if g not in level_groups else names[lit]
                offcol[g] = dominant(coloured) if len(coloured) else None
                if g in cfg.get("flash_only_groups", []):
                    base[g] = "off"
                elif g in level_groups:
                    base[g] = "low" if lit.mean() >= 0.5 else "off"
                else:
                    base[g] = dominant(names[lit]) if lit.mean() >= 0.9 else "off"
        for g in cfg.get("flash_only_groups", []):
            base[g] = "off"
        # flash notes: wherever a group isn't in its base state
        for g in groups:
            names = gstate[g][0][a:z]
            k = 0
            while k < len(names):
                s = names[k]
                e = k
                while e < len(names) and names[e] == s:
                    e += 1
                if accents:
                    pad = None
                    if s == "off":
                        pass
                    elif g in level_groups:
                        if base[g] == "off" or s == "full":
                            pad = (g, "bright")
                    elif s == "white" and base[g] != "white":
                        pad = (g, "white")
                    elif base[g] == "off":
                        pad = (g, "bright")
                    if pad:
                        events.append((t0 + (a + k) * DT, (e - k) * DT, pad))
                elif s != base[g]:
                    s = cfg.get("pad_colours", {}).get(g, {}).get(s, s)      # pads the show can't spare
                    events.append((t0 + (a + k) * DT, (e - k) * DT, (g, s)))
                k = e
        # the look: base colour per group at the old level
        levels = {}
        for g in groups:
            names, lv = gstate[g][0][a:z], gstate[g][1][a:z]
            sel = names == base[g] if base[g] != "low" else (names != "off")
            levels[g] = float(np.median(lv[sel])) if sel.any() else 0.0
            if base[g] == "low":
                levels[g] = float(np.percentile(lv[sel], 25)) if sel.any() else 0.25
        parts.append((t0 + a * DT, base, levels, offcol))
    return parts, events


def part_colour(base, cfg):
    for g in cfg.get("colour_from", []):
        if base.get(g) in A_LOOK:
            return base[g]
    return cfg.get("default_colour", "red")


def make_look(show, rig, cfg, base, levels, offcol=None):
    """Look values for a part: every group in its base colour at the old level, the rest dark (heads at rest). A dark
    light keeps the colour its flashes show (offcol) under a closed dimmer, so a "bright" pad lights it in that colour."""
    vals = bytearray(base64.b64decode(show["presets"][BLACKOUT]["values"]))
    rest = look_values(show, "red")
    for fi, f in enumerate(rig.fix):                         # heads keep a resting position, dark
        ch = rig.channels(fi)
        for k in ("Pan", "Tilt", "Speed"):
            if k in ch:
                vals[ch[k]] = rest[ch[k]]
    colour_of_part = part_colour(base, cfg)
    for g, names in cfg["groups"].items():
        state = base[g]
        dark = state == "off"
        if dark:
            if not offcol or not offcol.get(g) or g in cfg.get("flash_only_groups", []):
                continue
            state = offcol[g]
        colour = state if state in A_LOOK else colour_of_part
        src = look_values(show, colour)
        for name in names:
            fi = rig.by_name[name]
            f = rig.fix[fi]
            kinds = rig.types[f["type"]]["channels"]
            first = (f.get("universe", 1) - 1) * 512 + f["address"] - 1
            for i in range(len(kinds)):
                vals[first + i] = src[first + i]
            ch = rig.channels(fi)
            lvl = 0.0 if dark else max(0.15, min(1.0, levels[g]))
            if "Dimmer" in ch:
                vals[ch["Dimmer"]] = int(round(255 * lvl))
            else:
                for k in ("Red", "Green", "Blue", "White"):
                    if k in ch:
                        vals[ch[k]] = int(round(vals[ch[k]] * lvl))
    return bytes(vals)


def describe(base, cfg):
    """A short part name from its look, e.g. "Red front, red/white drums, bars"."""
    words = []
    lights = cfg.get("describe", {})
    seen = set()
    for g in cfg["groups"]:
        if g in seen or g in cfg.get("flash_only_groups", []):
            continue
        pair = lights.get(g, {}).get("pair")
        s = base[g]
        if pair:
            seen.add(pair)
            s2 = base[pair]
            if s == "off" and s2 == "off":
                continue
            s = s if s == s2 else f"{s}/{s2}"
        elif s == "off":
            continue
        noun = lights.get(g, {}).get("name", g.lower())
        words.append(f"{noun} up" if s == "full" else noun if s in ("on", "low") else f"{s} {noun}")
    text = ", ".join(words) if words else "dark"
    return text[0].upper() + text[1:]


def pads_for(cfg, used):
    """The show's flash pads: Blinder and Strobe first, then one per (group, state) the songs use, in a fixed order."""
    order = cfg.get("colour_order", ["red", "white", "blue", "teal", "purple", "orange"])
    pads = [("Blinder", BLINDER, "all", False), ("Strobe 1/16", STROBE, "all", False)]
    keys = []
    for g in cfg["groups"]:
        for s in order + ["on", "full", "low", "off"]:
            if (g, s) in used:
                keys.append((g, s))
    if len(pads) + len(keys) > 32:
        raise SystemExit(f"{len(keys)} flash pads needed, only {32 - len(pads)} free: " + ", ".join(f"{g} {s}" for g, s in keys))
    return pads, keys


def make_pad(spec, index, show, rig, cfg, my_look):
    """One flash pad from the config: {"name", "look", "lights", "bump", "fade", "only"}. look is a factory look
    (blinder, blackout, strobe16, strobe8 or a colour) or "heads:<name>" from cfg["head_looks"]; lights are group or
    fixture names, or "all"."""
    if spec.get("empty"):
        return {"index": index, "name": "", "preset": -1, "latch": False, "fixtures": []}
    look = spec["look"]
    if look.startswith("heads:"):
        h = cfg["head_looks"][look[6:]]
        vals = bytearray(1024)
        fx = []
        kinds = {"pan": "Pan", "tilt": "Tilt", "dimmer": "Dimmer", "wheel": "Colour wheel", "gobo": "Gobo",
                 "prism": "Prism", "speed": "Speed"}
        shapes = {"sine": 1, "triangle": 2, "sawup": 3, "sawdown": 4, "square": 5, "pulse": 6, "fadehalf": 9}
        for side, name in enumerate(cfg["groups"]["Heads"]):
            ch = rig.channels(rig.by_name[name])
            for kind, v in h.items():
                if kind == "fx":
                    continue
                k = kinds[kind]
                if k in ch:
                    vals[ch[k]] = v[side] if isinstance(v, list) else v
            # effects: {"tilt": {"shape": "triangle", "high": 185, "rate": 2}, ...} (rate in beats per cycle)
            for kind, e in h.get("fx", {}).items():
                k = kinds[kind]
                if k in ch:
                    high = e["high"][side] if isinstance(e["high"], list) else e["high"]
                    fx.append({"ch": ch[k], "shape": shapes[e["shape"]], "high": high, "rate": e.get("rate", 1.0), "phase": e.get("phase", 0.0)})
        preset = my_look(f"Heads {look[6:]}", bytes(vals), fx or None)
    else:
        preset = {"blinder": BLINDER, "blackout": BLACKOUT, "strobe16": STROBE, "strobe8": STROBE_8}.get(look, A_LOOK.get(look))
    lights = spec.get("lights", "all")
    if lights == "all":
        fis = list(range(len(rig.fix)))
    else:
        fis = [rig.by_name[n] for g in lights for n in cfg["groups"].get(g, [g])]
    pad = {"index": index, "name": spec["name"], "preset": preset, "latch": False, "fixtures": fis}
    if spec.get("bump"):
        pad["bump"] = True
    if spec.get("fade"):
        pad["releaseBeats"] = spec["fade"]
    if spec.get("only"):
        pad["only"] = spec["only"]
    return pad


FEEL_TIER = {"no drums": 0, "soft drums": 0, "full band": 1, "busy drums": 1, "heaviest part": 2}
NEAREST = {"purple": ["blue", "red"], "orange": ["red", "white"], "teal": ["blue", "white"], "blue": ["teal", "purple"],
           "red": ["orange", "purple"], "white": []}


def borrow(sc, src, tm, available):
    """A show for a song the band never programmed, made from one they did: each section loops a part of the
    source song (the first 4 bars of its flashes, on the new song's beat grid), picked by how busy the section is
    (sparse parts for soft sections, the busiest for the heaviest) and kept for repeats of the same section;
    colours swapped by the config so the song gets its own."""
    cfg_b = sc["borrow"]
    _, sparts, sevents, s0, s1, sbpm = src
    sbeat = 60.0 / sbpm
    lib = []
    for i, (t, base, levels, offcol) in enumerate(sparts):
        t_end = sparts[i + 1][0] if i + 1 < len(sparts) else s1
        bars = (t_end - t) / (4 * sbeat)
        if bars < 2:
            continue
        ev = [((e[0] - t) / sbeat, e[1] / sbeat, e[2]) for e in sevents if t <= e[0] < t_end]
        if all(base[g] in ("off",) for g in base) and not ev:
            continue
        # the 4 bars to loop: the window (on the part's 4-bar grid) that's busiest as the part is on average
        wins = [w * 16.0 for w in range(max(1, int(bars // 4)))]
        count = lambda w: sum(1 for e in ev if w <= e[0] < w + 16)
        avg = len(ev) / max(1, bars / 4)
        window = min(wins, key=lambda w: (abs(count(w) - avg), w))
        # parts only: the lights that only flashed in the source stay lit in their colour, except the flash groups
        # ("lit_groups" not listed), which stay dark and ready for the band's flashes
        lit = cfg_b.get("lit_groups", [])
        base = {g: (offcol.get(g) or "off") if s == "off" and g in lit else s for g, s in base.items()}
        levels = {g: (lv if lv > 0.05 else 0.8) for g, lv in levels.items()}
        lib.append({"base": base, "levels": levels, "offcol": offcol, "bars": bars, "ev": ev, "density": len(ev) / bars, "window": window})
    lib.sort(key=lambda x: x["density"])
    tiers = [lib[:max(1, len(lib) // 3)], lib[len(lib) // 3:2 * len(lib) // 3] or lib, lib[2 * len(lib) // 3:]]
    swap = cfg_b.get("colours", {})

    def recolour(s):
        return swap.get(s, s)

    def pad_for(g, s):
        s = recolour(s)
        for c in [s] + NEAREST.get(s, []):
            if (g, c) in available:
                return (g, c)
        return None

    t0 = sc["start"]
    t_end = sc["end"]
    bpm = bpm_at(tm, t0 + 0.01)
    beat = 60.0 / bpm
    secs = sc["sections"] + [[t_end, ""]]
    chosen, used_in_tier = {}, collections.Counter()
    parts, events = [], []
    if secs[0][0] > t0 + 0.05:
        parts.append((t0, {g: "off" for g in sparts[0][1]}, {g: 0.0 for g in sparts[0][1]}, {}))
    for (a, name), (z, _) in zip(secs, secs[1:]):
        m = re.match(r"part (\w+)(?: again)?, (.*)", name)
        letter, feel = (m.group(1), m.group(2)) if m else (name, "full band")
        tier = FEEL_TIER.get(feel, 1)
        if letter not in chosen:
            pool = tiers[tier]
            chosen[letter] = pool[used_in_tier[tier] % len(pool)]
            used_in_tier[tier] += 1
        p = chosen[letter]
        base = {g: recolour(s) for g, s in p["base"].items()}
        parts.append((a, base, p["levels"], {g: recolour(c) if c else c for g, c in p["offcol"].items()}))
        if feel == "no drums" or not cfg_b.get("flashes", False):      # parts only: the band adds the flashes
            continue
        loop = min(16.0, 4 * p["bars"])                      # beats
        k = 0
        while a + k * loop * beat < z - 0.01:
            for b0, blen, (g, s) in p["ev"]:
                b0 -= p["window"]
                if not 0 <= b0 < loop:
                    continue
                t = a + (k * loop + b0) * beat
                if t >= z - 0.01:
                    continue
                pad = pad_for(g, s)
                if pad:
                    events.append((t, min(blen * beat, z - t), pad))
            k += 1
    return (sc, parts, events, t0, t_end, bpm)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("config")
    ap.add_argument("--project", help="set project to write the cue items (and part markers) into")
    ap.add_argument("--merge", action="store_true",
                    help="with --project: add these songs to the set's show instead of replacing it (its other songs and "
                         "looks stay; the pads become this config's), each song's item placed where its region is in the set")
    ap.add_argument("--replace-flashes", action="store_true",
                    help="with --merge: the rebuilt flashes replace flash notes already in the songs' items (else those stay)")
    args = ap.parse_args()
    cfg_path = pathlib.Path(args.config).resolve()
    cfg = json.loads(cfg_path.read_text())
    out_dir = cfg_path.parent

    show = json.loads(BAND_SHOW.read_text())
    rig = Rig(show)
    lines = read_rpp(cfg["old_project"])
    tm = tempo_map(lines)
    regs = regions(lines)
    changes = dmx_changes(cfg, lines, tm)
    print(f"{len(changes)} DMX changes from the old light tracks")

    songs = []           # (cfg song, parts, events, t0, t1, bpm)
    used = set()
    for sc in cfg["songs"]:
        if sc.get("transcribe", True) is False:
            continue
        r0, r1 = regs[sc["region"]]
        t1 = sc.get("end", r1)
        bpm = bpm_at(tm, r0)
        frames = sample(changes, r0, t1)
        parts, events = build_song(cfg, rig, sc, frames, r0, bpm)
        used |= {e[2] for e in events}
        songs.append((sc, parts, events, r0, t1, bpm))
    pads, keys = ([], []) if "pads" in cfg else pads_for(cfg, used)
    pad_index = {k: len(pads) + i for i, k in enumerate(keys)}

    # songs without an old show borrow the band's own patterns from one that has one
    for sc in cfg["songs"]:
        if "borrow" in sc:
            src = next(s for s in songs if s[0]["name"] == sc["borrow"]["from"])
            songs.append(borrow(sc, src, tm, set(keys)))

    # looks: the factory ones stay; every distinct part look goes into My looks (128+)
    presets = [p for p in show["presets"] if p["index"] < N_FACTORY]
    mine = {}          # values -> index

    def my_look(name, values, fx=None):
        key = (values, json.dumps(fx, sort_keys=True) if fx else "")
        if key in mine:
            return mine[key]
        idx = N_FACTORY + len(mine)
        mine[key] = idx
        p = {"index": idx, "name": name[:40], "fadeMs": 0, "fadeBeats": 0.0, "values": base64.b64encode(values).decode()}
        if fx:
            p["fx"] = fx
        presets.append(p)
        return idx

    between = cfg["between_songs"]
    between_look = my_look("Between songs", make_look(show, rig, cfg, between["base"], between["levels"]))

    flashes = []
    if "pads" in cfg:
        # the show's own pad list (accents: white / bright per light, strobes, fades, moving head layers)
        for spec in cfg["pads"]:
            flashes.append(make_pad(spec, len(flashes), show, rig, cfg, my_look))
    else:
        for name, preset, fixtures, bump in pads:
            flashes.append({"index": len(flashes), "name": name, "preset": preset, "latch": False,
                            "fixtures": list(range(len(rig.fix))) if fixtures == "all" else fixtures})
        for g, s in keys:
            fis = [rig.by_name[n] for n in cfg["groups"][g]]
            f = {"index": len(flashes), "latch": False, "fixtures": fis}
            if s == "off":
                f.update(name=f"{g} off", preset=BLACKOUT)
            elif s == "low":
                # dimmers only, at the low level the old shows used (a look that is nothing but that level)
                vals = bytearray(1024)
                for name in cfg["groups"][g]:
                    ch = rig.channels(rig.by_name[name])
                    if "Dimmer" in ch:
                        vals[ch["Dimmer"]] = int(round(255 * cfg.get("low_level", 0.25)))
                f.update(name=f"{g} low", preset=my_look(f"{g} low level", bytes(vals)), bump=True)
            elif s in ("on", "full"):
                f.update(name=f"{g} up", preset=A_LOOK["white"], bump=True)
            else:
                f.update(name=f"{g} {s}", preset=A_LOOK[s])
            flashes.append(f)
    if len(flashes) > N_PADS:
        raise SystemExit(f"{len(flashes)} pads, Hedron has {N_PADS}")
    while len(flashes) < N_PADS:
        flashes.append({"index": len(flashes), "name": "", "preset": -1, "latch": False, "fixtures": []})
    by_name = {f["name"]: f["index"] for f in flashes if f["name"]}

    def pads_of(p):
        """Pad indices for a transcribed flash (group, state)."""
        if "pads" in cfg:
            return [by_name[n] for n in cfg["flash_map"][p[0]][p[1]]]
        return [pad_index[p]]

    song_json = []
    written = []
    setlist = [sc["name"] for sc in cfg["songs"]]
    for sc in cfg["songs"]:
        idx = setlist.index(sc["name"])
        found = [s for s in songs if s[0] is sc]
        if not found:
            # no old show: the between-songs light all through; its cue item only selects the song
            song_json.append({"name": sc["name"], "parts": [{"label": "Lights on", "preset": between_look}]})
            if "start" in sc or "region" in sc:
                t0 = sc["start"] if "start" in sc else regs[sc["region"]][0]
                song = {"parts": [(t0, "Lights on", f"#{between_look}")], "events": [], "start": t0, "bpm": bpm_at(tm, t0)}
                written.append((sc, idx, song, [], [], t0, t0, song["bpm"]))
            continue
        _, parts, events, t0, t1, bpm = found[0]
        plist, hparts = [], []
        for i, (t, base, levels, offcol) in enumerate(parts):
            label = f"{i + 1} {describe(base, cfg)}"[:40]
            look = my_look(f"{sc['name'][:18]} {i + 1}", make_look(show, rig, cfg, base, levels, offcol))
            plist.append({"label": label[:40], "preset": look})
            hparts.append((t, label, look))
        plist.append({"label": "Between songs", "preset": between_look})
        hparts.append((t1, "Between songs", between_look))
        song_json.append({"name": sc["name"], "parts": plist})
        ev = [(t, max(0.02, length - 0.004), pi, f"{p[0]} {p[1]}") for t, length, p in events for pi in pads_of(p)]
        song = {"parts": [(t, l, f"#{k}") for t, l, k in hparts], "events": C.tidy(ev), "start": t0, "bpm": bpm}
        written.append((sc, idx, song, parts, events, t0, t1, bpm))
        cnt = collections.Counter(p for _, _, p in events)
        print(f"{sc['name']}: {len(parts)} parts, {len(events)} flash notes, {len(set(l for _, _, l in hparts))} looks;"
              f" most used: {', '.join(f'{g} {s} x{c}' for (g, s), c in cnt.most_common(5))}")

    if len(presets) - N_FACTORY > 128:
        raise SystemExit(f"{len(presets) - N_FACTORY} looks, only 128 My looks")
    new_show = dict(show)
    new_show.update(presets=presets, flashes=flashes, songs=song_json)
    if "flash_first_note" in cfg:
        new_show["midiIn"] = {**show.get("midiIn", {}), "flashFirstNote": cfg["flash_first_note"]}
    note0 = cfg.get("flash_first_note", S.FLASH_NOTE0)
    show_path = out_dir / cfg["show_file"]
    show_path.write_text(json.dumps(new_show, indent=1) + "\n")
    print(f"wrote {show_path.relative_to(ROOT)}: {len(song_json)} songs, {len(presets) - N_FACTORY} looks, "
          f"{sum(1 for f in flashes if f['preset'] >= 0)} pads")

    shown = [w for w in written if w[3] and "borrow" not in w[0]]        # songs with an old show to compare with
    check = compare(cfg, rig, new_show, shown, changes)
    (out_dir / (pathlib.Path(cfg["show_file"]).stem + ".parts.json")).write_text(json.dumps(
        {w[0]["name"]: [(t, l) for t, l, _ in w[2]["parts"] if l != "Between songs"] for w in written if w[3]},
        indent=1, ensure_ascii=False) + "\n")
    for sc, idx, song, parts, events, t0, t1, bpm in shown:
        preview(out_dir / f"{S.slugify(sc['name'])}.html", sc, song, new_show, check[sc["name"]])

    if args.project and args.merge:
        merge_into(args.project, cfg, new_show, written, regs, note0, args.replace_flashes)
        return
    if args.project:
        import plugin_state
        for sc, idx, song, parts, events, t0, t1, bpm in written:
            # flash notes already in the song's item (the band's own) stay, instead of the transcribed ones
            keep = C.flash_notes(args.project, sc["name"], note0)
            if keep:
                song = dict(song, events=[])
                print(f"  {sc['name']}: kept {sum(1 for _, d in keep if d.startswith('9'))} flash notes already in the item")
            C.put_item(args.project, C.midi_item(song, idx, sc["name"], keep, note0), sc["name"])
        plugin_state.set_show(args.project, new_show)
        print(f"wrote {len(written)} cue items and the show into {args.project}")


def merge_into(project, cfg, new_show, written, old_regs, note0, replace_flashes=False):
    """These songs into a set that has others: their looks into free My looks slots, the pads and the songs' parts
    replaced, each song's cue item moved to where its region is in the set (its "set_region", else its name)."""
    import plugin_state
    target = plugin_state.get_show(project)
    lines = read_rpp(project)
    tm = tempo_map(lines)
    regs = regions(lines)

    # My looks the songs and pads being replaced used, and nothing else does, are free again (a song merged before)
    replaced = {sc["name"] for sc, *_ in written}
    elsewhere = {p.get("preset") for s in target["songs"] if s["name"] not in replaced for p in s.get("parts", [])}
    old_own = {p.get("preset") for s in target["songs"] if s["name"] in replaced for p in s.get("parts", [])}
    old_own |= {f.get("preset") for f in target.get("flashes", [])}
    freed = {i for i in old_own if i is not None and i >= N_FACTORY and i not in elsewhere}
    target = dict(target, presets=[p for p in target["presets"] if p["index"] not in freed])
    if freed:
        print(f"  freed {len(freed)} My looks only the replaced song and pads used")

    # My looks: this show's into slots the set doesn't use
    taken = {p["index"] for p in target["presets"] if p["index"] >= N_FACTORY}
    remap, free = {}, (i for i in range(N_FACTORY, 2 * N_FACTORY) if i not in taken)
    presets = list(target["presets"])
    for p in new_show["presets"]:
        if p["index"] < N_FACTORY:
            continue
        k = next(free, None)
        if k is None:
            raise SystemExit("the set's My looks are full")
        remap[p["index"]] = k
        presets.append(dict(p, index=k))
    look = lambda i: remap.get(i, i)

    merged = dict(target)
    merged["presets"] = presets
    merged["flashes"] = [dict(f, preset=look(f["preset"])) for f in new_show["flashes"]]
    merged["midiIn"] = {**target.get("midiIn", {}), "flashFirstNote": note0}
    songs = list(target["songs"])
    setlist = [s["name"] for s in songs]
    for sc, idx, song, parts, events, t0, t1, bpm in written:
        mine = next(s for s in new_show["songs"] if s["name"] == sc["name"])
        entry = dict(mine, parts=[dict(p, preset=look(p["preset"])) for p in mine["parts"]])
        if sc["name"] in setlist:
            songs[setlist.index(sc["name"])] = {**songs[setlist.index(sc["name"])], **entry}
        else:
            songs.append(entry)
            setlist.append(sc["name"])
        # where the song is in the set: its region there against its region in the old project
        r_old = old_regs[sc["region"]][0]
        r_set = regs[sc.get("set_region", sc["name"])][0]
        d = r_set - r_old
        moved = {"start": song["start"] + d, "bpm": song["bpm"],
                 "parts": [(t + d, l, f"#{look(int(code[1:]))}" if code.startswith("#") else code) for t, l, code in song["parts"]],
                 "events": [(t + d, length, pad, why) for t, length, pad, why in song["events"]]}
        keep = [] if replace_flashes else C.flash_notes(project, sc["name"], note0)
        if keep:
            moved["events"] = []
            print(f"  {sc['name']}: kept {sum(1 for _, x in keep if x.startswith('9'))} flash notes already in the item")
        C.put_item(project, C.midi_item(moved, setlist.index(sc["name"]), sc["name"], keep, note0,
                                        qn=lambda t: t2q(tm, t), from_qn=lambda q: q2t(tm, q)), sc["name"])
        print(f"  {sc['name']}: {len(moved['parts'])} part changes and {len(moved['events'])} flash notes at {r_set:.2f} s in the set "
              f"(moved {d:+.2f} s)")
    merged["songs"] = songs
    plugin_state.set_show(project, merged)
    print(f"merged into {project}: {len(remap)} looks into My looks, {sum(1 for f in merged['flashes'] if f['preset'] >= 0)} pads")


# ---------------------------------------------------------------------------------------------------------------
# checking: play the new show back (look + pads) and compare with the old one, light by light

def render(new_show, rig, song, n, t0):
    """What Hedron puts out over the song, sampled like the old show: array (n, 1024)."""
    presets = {p["index"]: np.frombuffer(base64.b64decode(p["values"]), dtype=np.uint8).astype(float) for p in new_show["presets"]}
    out = np.zeros((n, 1024))
    pts = song["parts"]
    for i, (t, _, code) in enumerate(pts):
        a = max(0, int(round((t - t0) / DT)))
        z = n if i + 1 >= len(pts) else min(n, int(round((pts[i + 1][0] - t0) / DT)))
        if a < z:
            out[a:z] = presets[int(code[1:])]
    for t, length, pad, _ in sorted(song["events"], key=lambda e: e[2]):    # higher pads win, like the engine
        fl = new_show["flashes"][pad]
        a, z = int(round((t - t0) / DT)), int(round((t + length - t0) / DT))
        look = presets[fl["preset"]]
        for fi in fl["fixtures"]:
            ch = rig.channels(fi)
            f = rig.fix[fi]
            first = (f.get("universe", 1) - 1) * 512 + f["address"] - 1
            if fl.get("bump"):
                if "Dimmer" in ch:
                    out[a:z, ch["Dimmer"]] = look[ch["Dimmer"]]
            else:
                k = len(rig.types[f["type"]]["channels"])
                out[a:z, first:first + k] = look[first:first + k]
    return out


def compare(cfg, rig, new_show, written, changes):
    res = {}
    for sc, idx, song, parts, events, t0, t1, bpm in written:
        old = sample(changes, t0, t1)
        n = len(old)
        new = render(new_show, rig, song, n, t0)
        frames = np.zeros((n, 3, 513), dtype=np.uint8)
        frames[:, 1, 1:] = new[:, 0:512]
        frames[:, 2, 1:] = new[:, 512:1024]
        st_old = light_states(rig, cfg, old)
        st_new = light_states(rig, {**cfg, "old_types": {}}, frames)
        agree = {}
        for g, names in cfg["groups"].items():
            fi = rig.by_name[names[0]]
            a, b = st_old[fi][0], st_new[fi][0]
            if names[0] in cfg.get("level_only", []):
                a, b = np.where(a == "off", "off", "on"), np.where(b == "off", "off", "on")
            agree[g] = float(np.mean(a == b))
        res[sc["name"]] = {"agree": agree, "old": st_old, "new": st_new}
        print(f"  {sc['name']}: same as the old show " + ", ".join(f"{g} {v * 100:.0f}%" for g, v in agree.items()))
    return res


def preview(path, sc, song, new_show, check):
    """Old show above, Hedron's below, one strip per light, so the two can be compared by eye."""
    col = {"red": "#e0201a", "white": "#f4f4f4", "blue": "#2040ff", "teal": "#10c0b0", "purple": "#a020e0",
           "orange": "#ff7a10", "on": "#ffb000", "off": "#000"}
    W = 1600
    rows = []
    fixtures = list(check["old"].keys())
    n = len(next(iter(check["old"].values()))[0])
    names = [f["name"] for f in new_show["fixtures"]]
    step = max(1, n // W)
    for label, st in (("old", check["old"]), ("Hedron", check["new"])):
        for fi in fixtures:
            nm, lv = st[fi]
            cells = []
            for x in range(0, n, step):
                c = col.get(nm[x], "#888")
                op = 0.25 + 0.75 * min(1.0, float(lv[x]))
                cells.append(f'<rect x="{x // step}" y="0" width="1" height="10" fill="{c}" opacity="{op:.2f}"/>')
            rows.append(f'<div class="row"><span>{label} {html.escape(names[fi])}</span><svg width="{n // step + 1}" height="10">{"".join(cells)}</svg></div>')
        rows.append("<div style='height:10px'></div>")
    parts = "".join(f"<tr><td>{t - song['start']:7.1f} s</td><td>{html.escape(l)}</td></tr>" for t, l, _ in song["parts"])
    agree = ", ".join(f"{g} {v * 100:.0f}%" for g, v in check["agree"].items())
    path.write_text(f"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>{html.escape(sc['name'])}: old show vs Hedron</title>
<style>body{{background:#0a0704;color:#ffb000;font:13px ui-monospace,monospace;margin:20px}} .row{{display:flex;gap:8px;align-items:center;white-space:nowrap}}
.row span{{width:150px;display:inline-block}} svg{{display:block}} td{{padding:1px 10px}}</style></head><body>
<h1>{html.escape(sc['name'])}</h1><p>Same as the old show (light state every 10 ms): {agree}</p>{''.join(rows)}
<h2>Parts</h2><table>{parts}</table></body></html>""")


if __name__ == "__main__":
    main()
