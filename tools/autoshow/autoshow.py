#!/usr/bin/env python3
"""
Hedron auto show: analyses a song recorded to REAPER's click and writes the light show for it.

    tools/autoshow/run.sh "<full mix>" --drums "<drums only>" --name "Post Void Song 3" --bpm 90

Writes into examples/songs/:
    <slug>.json   the song's parts (Intro, Verse, Chorus...) with the library look for each; make_library.py
                  puts every song listed in examples/setlist.txt into band-show.hedron
    <slug>.mid    the cues for REAPER: drag it onto Hedron's track at bar 1. Program change = this song,
                  notes 0.. = parts at the section changes, notes from C7 (96) = flash pads (hits, stops, builds)
    <slug>.html   a timeline to check what was found and which look goes where

Assumes the mix starts at bar 1 of the project (rendered from the project start), so the cues line up.
Taste lives in ROLE_STYLES and find_hits below: change them and run it again.
"""
import argparse, html, json, pathlib, re, subprocess, sys
import numpy as np
import mido

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import analyse as A

ROOT = pathlib.Path(__file__).resolve().parents[2]
SONGS = ROOT / "examples" / "songs"
SETLIST = ROOT / "examples" / "setlist.txt"
SHOW = ROOT / "examples" / "band-show.hedron"

# ------------------------------------------------------------------------------------------------
# Taste. Every song has a main colour and a second colour (red, blue, orange, purple, teal; white is for accents).
# The lights mostly sit low in the song's colour and the drums punch them up (bump flash pads); each kind of
# section gets a base look, in order for repeats (Chorus 2 takes the second one, so repeats build up).
HIT_COLOURS = ["red", "blue", "orange", "purple", "teal"]
STYLE_BANK = {                     # style -> (bank, first slot); the colour picks the slot (HIT_COLOURS order)
    "dark": ("B", 1), "glow": ("B", 6), "pillars": ("B", 11),
    "gobo": ("C", 1), "sweep": ("C", 6), "wash": ("C", 11),
}
STYLE_CODES = {                    # styles in scattered slots: one code per colour (HIT_COLOURS order)
    "drift": ["E11", "E12", "E13", "E14", "E15"],
    "glowdrift": ["D13", "D14", "D15", "D16", "E16"],
}
STROBE_BY_COLOUR = {"red": "E5", "blue": "E7", "purple": "E8", "teal": "E9", "orange": "E10"}
ROLE_STYLES = {                    # role -> [(style, "main"/"second"), ...]
    "intro":     [("pillars", "second"), ("glow", "second")],
    "riff":      [("dark", "main"), ("sweep", "main")],
    "verse":     [("glow", "second"), ("dark", "second"), ("glow", "second")],
    "chorus":    [("gobo", "main"), ("wash", "main"), ("sweep", "main")],
    "bridge":    [("pillars", "main"), ("gobo", "second")],
    "breakdown": [("dark", "main"), ("pillars", "main")],
    "peak":      [("sweep", "main"), ("gobo", "main"), ("wash", "main")],
    "outro":     [("glow", "second"), ("pillars", "second")],
}
FIXED_LOOKS = {"count-in": ["A15"], "end": ["A15"], "build": ["G9"]}   # Blackout, Build-up white

MAX_STROBE_BARS = 8          # a blast section longer than this gets the peak look instead of a strobe

# flash pads in band-show.hedron (note = 96 + pad); make_library.py defines them (page 1: the drum hits first,
# the blinder and the strobe last, since 2026-12-09; before that pad 0 was the blinder and 2 the kick)
PAD_KICK, PAD_SNARE, PAD_BIG, PAD_BIG_FADE, PAD_SWELL, PAD_BARS = 0, 1, 2, 3, 4, 5
FLASH_BLACKOUT_TO_1, FLASH_BLACKOUT = 6, 7
PAD_SOFT_L, PAD_SOFT_R, PAD_SOFT_FRONT, PAD_SOFT_BACK = 8, 9, 10, 11   # fade out after the hit
PAD_HEADS_HIT, PAD_HEADS_SWELL, PAD_HEADS_FLICKER, PAD_WHITE_FRONT = 12, 13, 14, 15
PAD_WHITE_BACK = 16
PAD_COLOUR_HIT = {"red": 17, "blue": 18, "orange": 19, "purple": 20, "teal": 21}
FLASH_BLINDER, FLASH_STROBE = 22, 23
# the pad numbers before 2026-12-09, old -> new (for MIDI written with the old numbers)
OLD_PADS = {0: 22, 1: 23, 2: 0, 3: 1, 4: 2, 5: 15, 6: 16, 7: 7, 8: 14, 9: 12, 10: 17, 11: 18, 12: 19, 13: 20, 14: 21,
            15: 3, 16: 8, 17: 9, 18: 10, 19: 11, 20: 4, 21: 13, 22: 5}
HIT_PADS = {PAD_KICK, PAD_SNARE, PAD_BIG, PAD_WHITE_FRONT, PAD_WHITE_BACK, PAD_HEADS_FLICKER, PAD_HEADS_HIT, *PAD_COLOUR_HIT.values(),
            PAD_BIG_FADE, PAD_SOFT_L, PAD_SOFT_R, PAD_SOFT_FRONT, PAD_SOFT_BACK, PAD_SWELL, PAD_HEADS_SWELL, PAD_BARS}
FLASH_NOTE0 = 96
HIT_SECONDS = 0.075          # how long a drum hit flashes (the manual Jekyll and Hyde show used 75 ms)

SILENT_DB = -40.0            # bars quieter than this (vs the loudest moment) count as silence
ENTRY_JUMP_DB = 3.0          # a section this much louder than the one before gets a blinder hit on its downbeat


# ------------------------------------------------------------------------------------------------
def code_index(code):
    return (ord(code[0]) - ord("A")) * 16 + int(code[1:]) - 1


def slugify(name):
    return re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")


def find_sections(a, nov):
    """Section start bars: phrase-grid points (every 4 bars from the first sound) where the novelty peaks,
    plus where the sound starts and stops."""
    db = a["bar_db"]
    n = a["n_bars"]
    loud = np.where(db > SILENT_DB)[0]
    first, last = int(loud[0]), int(loud[-1])
    starts = {0, first} if first > 0 else {0}
    if last + 1 < n:
        starts.add(last + 1)

    grid = [g for g in range(first + 4, last + 1, 4)]
    score = {g: max(nov[max(g - 1, 0):g + 2]) for g in grid}
    for g in sorted(grid, key=lambda g: -score[g]):
        if score[g] < 0.3:
            break
        # the novelty peak may sit one bar off the grid; use the grid bar unless the peak is clearly off it
        if all(abs(g - s) >= 4 for s in starts if s >= first):
            starts.add(g)

    # the drums stopping near the end starts the outro, even off the grid
    dens = a["drum_density"]
    active = np.where(dens[:last + 1] >= 1.5)[0]
    if len(active):
        stop = int(active[-1]) + 1
        if first < stop <= last:
            # everything from the stop to the end is one outro; drop grid starts just before it or after it
            starts = {s for s in starts if not (stop - 3 < s < stop or stop < s <= last)}
            starts.add(stop)
    return sorted(starts)


def describe_sections(a, starts, S):
    n = a["n_bars"]
    bounds = starts + [n]
    secs = []
    for i, (s, e) in enumerate(zip(bounds[:-1], bounds[1:])):
        db = a["bar_db"][s:e]
        secs.append({
            "start": s, "end": e, "bars": e - s,
            "db": float(np.mean(db)),
            "db_first": float(np.mean(db[: max(1, (e - s) // 2)])),
            "db_last": float(np.mean(db[(e - s) // 2:])),
            "density": float(np.mean(a["drum_density"][s:e])),
            "silent": bool(np.all(db < SILENT_DB)),
        })
    # group sections that sound alike (mean bar-to-bar similarity)
    groups = []
    for i, sec in enumerate(secs):
        if sec["silent"]:
            sec["group"] = -1
            continue
        # similarity relative to how consistent each section is in itself: a busy verse is only ever
        # "0.4 similar" to itself, so it matches another verse at 0.4 as well as a steady chorus does at 0.87
        best, best_sim = None, 0.0
        for gi, members in enumerate(groups):
            sims = [_rel_sim(S, sec, secs[j]) for j in members]
            sim = float(np.mean(sims))
            same_size = abs(secs[members[0]]["db"] - sec["db"]) < 3.0
            if sim > best_sim and same_size:
                best, best_sim = gi, sim
        if best is not None and best_sim > 0.8:
            groups[best].append(i)
            sec["group"] = best
        else:
            groups.append([i])
            sec["group"] = len(groups) - 1
        sec["similarity"] = round(best_sim, 2)
    return secs, groups


def _rel_sim(S, a, b):
    block = lambda x, y: S[x["start"]:x["end"], y["start"]:y["end"]].mean()
    return block(a, b) / np.sqrt(max(block(a, a), 1e-6) * max(block(b, b), 1e-6))


def assign_roles(secs, groups):
    loud = [s for s in secs if not s["silent"]]
    top = max(s["db"] for s in loud)
    first_sound = next(i for i, s in enumerate(secs) if not s["silent"])
    last_sound = max(i for i, s in enumerate(secs) if not s["silent"])

    # the chorus: the loudest group that comes back at least twice
    repeated = [g for g in groups if len(g) >= 2]
    chorus_g = max(repeated, key=lambda g: np.mean([secs[i]["db"] for i in g]), default=None)
    chorus_id = secs[chorus_g[0]]["group"] if chorus_g else None
    verse_g = [g for g in repeated if g is not chorus_g]
    verse_g = max(verse_g, key=len, default=None)
    verse_id = secs[verse_g[0]]["group"] if verse_g else None

    for i, s in enumerate(secs):
        rel = s["db"] - top
        if s["silent"]:
            s["role"] = "count-in" if i < first_sound else "end"
        elif s["density"] >= 5.5:
            s["role"] = "blast"
        elif i == first_sound and rel < -6:
            s["role"] = "intro"
        elif i == last_sound and i > 0 and (s["density"] < 1.5 or rel < -6):
            s["role"] = "outro"
        elif s["group"] == chorus_id:
            s["role"] = "chorus"
        elif s["group"] == verse_id:
            s["role"] = "verse"
        elif rel < -7:
            s["role"] = "breakdown"
        elif s["db_last"] - s["db_first"] > 4 and i + 1 < len(secs) and secs[i + 1]["db"] > s["db"] + 3:
            s["role"] = "build"
        elif rel > -1.5:
            s["role"] = "peak"
        elif i < len(secs) // 3:
            s["role"] = "riff"
        else:
            s["role"] = "bridge"
    # a quiet section that swells into the next one is a build, not a breakdown, in its second half:
    # split it so the build look comes in where it starts rising
    out = []
    for i, s in enumerate(secs):
        rise = s["db_last"] - s["db_first"]
        if s["role"] == "breakdown" and s["bars"] >= 8 and rise > 4 and i + 1 < len(secs) and secs[i + 1]["db"] > s["db"] + 3:
            half = s["start"] + (s["bars"] // 2 // 4) * 4 or s["start"] + s["bars"] // 2
            a_, b_ = dict(s), dict(s)
            a_["end"], a_["bars"] = half, half - s["start"]
            b_["start"], b_["bars"], b_["role"] = half, s["end"] - half, "build"
            out += [a_, b_]
        else:
            out.append(s)
    return out


LABELS = {"count-in": "Count-in", "intro": "Intro", "riff": "Riff", "verse": "Verse", "chorus": "Chorus",
          "bridge": "Bridge", "breakdown": "Breakdown", "build": "Build", "peak": "Peak", "blast": "Blast",
          "outro": "Outro", "end": "End"}


def look_code(style, colour):
    if style in STYLE_CODES:
        return STYLE_CODES[style][HIT_COLOURS.index(colour)]
    bank, first = STYLE_BANK[style]
    return f"{bank}{first + HIT_COLOURS.index(colour)}"


def pick_looks(secs, main, second):
    """A look per section. Strobe budget (a lighting designer's rule): only the song's first short blast section
    strobes (energy 5, once a song); later blasts, and long ones, get the peak look."""
    seen = {}
    names = json.loads(SHOW.read_text())["presets"]
    strobed = False
    for s in secs:
        role = s["role"]
        if role == "blast" and (s["bars"] > MAX_STROBE_BARS or strobed):
            role = "peak"
        strobed = strobed or role == "blast"
        k = seen.get(role, 0)
        seen[role] = k + 1
        if role in FIXED_LOOKS:
            choices = FIXED_LOOKS[role]
            s["look"] = choices[min(k, len(choices) - 1)]
        elif role == "blast":
            s["look"] = STROBE_BY_COLOUR[main]
        else:
            style, which = ROLE_STYLES[role][min(k, len(ROLE_STYLES[role]) - 1)]
            s["look"] = look_code(style, main if which == "main" else second)
        s["look_name"] = names[code_index(s["look"])].get("name", s["look"])
        n = sum(1 for t in secs if t["role"] == s["role"])
        s["label"] = LABELS[s["role"]] + (f" {k + 1}" if n > 1 and s["role"] not in ("count-in", "end") else "")
    return secs


def find_flashes(a, secs):
    """(start_beat, length_beats, pad, why). Kept sparse: the looks do the work, flashes are punctuation."""
    bpb = a["beats_per_bar"]
    out = []
    for i, s in enumerate(secs):
        prev = secs[i - 1] if i else None
        if prev and not s["silent"] and s["role"] not in ("intro", "outro", "end", "breakdown") and s["db"] - prev["db"] >= ENTRY_JUMP_DB:
            out.append((s["start"] * bpb, 0.5, FLASH_BLINDER, f"entry: {s['label']}"))
        # (no strobe at the end of a build any more: the song's one strobe moment is its blast, see pick_looks)

    # stops: whole beats inside loud sections where the band drops out
    beat_db = a["beat_db"]
    for s in secs:
        if s["silent"] or s["role"] in ("intro", "outro", "breakdown", "count-in", "end"):
            continue
        b0, b1 = s["start"] * bpb, s["end"] * bpb
        ref = np.median(beat_db[b0:b1])
        b = b0
        while b < b1:
            if beat_db[b] < ref - 15:
                e = b
                while e < b1 and beat_db[e] < ref - 15:
                    e += 1
                out.append((b, float(e - b), FLASH_BLACKOUT, f"stop in {s['label']}"))
                b = e
            else:
                b += 1
    return sorted(out)


# how each kind of section uses the drums: which hits flash, on which grid
HIT_STYLE = {
    "intro": "accents", "outro": "sparse", "breakdown": "dramatic",
    "verse": "backbeat", "bridge": "backbeat",
    "riff": "drive", "chorus": "drive", "peak": "drive",
}
FIRST_TIME_STYLE = {"riff": "accents"}   # the first riff lets the look carry it, like the hand-made show
FULL_DENSITY = 4.6                        # a peak this busy (hits per beat) gets every kick and snare


def find_hits(a, secs, main, second):
    """The drum-hit layer, like the hand-made Jekyll and Hyde show: short flashes on picked drum hits.
    Kick -> drum backlights, snare -> stands, both hard -> everything; fills -> 1/16 rolls with the heads
    flickering; the last beat before a new section -> the second colour; crashes on phrase starts -> white.
    Returns (beat, length_beats, pad, why) like find_flashes."""
    bpb, bpm, off = a["beats_per_bar"], a["bpm"], a["offset"]
    beat_len = 60.0 / bpm
    hit_beats = HIT_SECONDS / beat_len
    hits = [((t - off) / beat_len, k, sn, c) for t, k, sn, c in a["hits"] if t >= off]
    sec_of = {}
    for i, s in enumerate(secs):
        for b in range(s["start"], s["end"]):
            sec_of[b] = i
    starts = {s["start"] for s in secs if not s["silent"]}

    out = []
    by_bar = {}
    for beat, k, sn, c in hits:
        by_bar.setdefault(int(beat // bpb), []).append((beat, k, sn, c))

    for bar, bh in sorted(by_bar.items()):
        i = sec_of.get(bar)
        if i is None:
            continue
        sec = secs[i]
        style = HIT_STYLE.get(sec["role"])
        if sec["role"] in FIRST_TIME_STYLE and not any(t["role"] == sec["role"] for t in secs[:i]):
            style = FIRST_TIME_STYLE[sec["role"]]
        if sec["role"] == "peak" and sec["density"] >= FULL_DENSITY:
            style = "full"
        if sec["silent"] or style is None:
            continue
        nxt_start = sec["end"] if i + 1 < len(secs) and not secs[i + 1]["silent"] else None
        phrase_end = (bar + 1 - sec["start"]) % 4 == 0 or bar + 1 == sec["end"]

        # a fill: three or more snare/tom hits inside one beat at the end of a phrase
        fill_beats = set()
        if phrase_end:
            for q in range(bpb - 2, bpb):
                inside = [h for h in bh if bar * bpb + q <= h[0] < bar * bpb + q + 1 and h[2] > 0.35]
                if len(inside) >= 3:
                    fill_beats.add(q)

        chosen = []
        for beat, k, sn, c in bh:
            pos = beat - bar * bpb                       # 0 .. bpb within the bar
            q16 = round(pos * 4) / 4
            on_beat, on_8th = abs(pos - round(pos)) < 0.12, abs(pos * 2 - round(pos * 2)) < 0.2
            # every hit has some snare-band energy, so the stronger band decides what it was
            kick = k > 0.6 and k >= sn
            snare = sn > 0.75 and sn > 1.2 * k
            crash = c > 0.9
            in_fill = int(pos) in fill_beats
            pickup = nxt_start is not None and bar == nxt_start - 1 and pos >= bpb - 1
            if in_fill and (snare or kick):
                chosen.append((beat, PAD_SNARE, "fill"))
                continue
            if pickup and (snare or kick):
                chosen.append((beat, PAD_COLOUR_HIT[second], "pickup"))
                continue
            if crash and on_beat and int(round(pos)) % bpb == 0 and (bar - sec["start"]) % 4 == 0 and style in ("drive", "full", "dramatic"):
                chosen.append((beat, PAD_WHITE_FRONT, "crash on the phrase"))
                chosen.append((beat, PAD_WHITE_BACK, "crash on the phrase"))
                continue
            if style == "accents":
                continue
            if style == "sparse":
                if snare and on_beat and int(round(pos)) % 2 == 1 and sn > 0.7:
                    chosen.append((beat, PAD_SNARE, "backbeat"))
            elif style == "dramatic":
                if (kick and snare) or (kick and crash) or max(k, sn) > 0.9:
                    if on_8th:
                        chosen.append((beat, PAD_BIG, "big hit"))
            elif style == "backbeat":
                if snare and on_beat and int(round(pos)) % 2 == 1:
                    chosen.append((beat, PAD_SNARE, "backbeat"))
                elif kick and on_beat and int(round(pos)) % bpb == 0:
                    chosen.append((beat, PAD_KICK, "kick on 1"))
            elif style == "drive":
                if snare and on_8th:
                    chosen.append((beat, PAD_SNARE, "snare"))
                elif kick and on_8th and k > 0.6:
                    chosen.append((beat, PAD_KICK, "kick"))
            elif style == "full":
                if snare:
                    chosen.append((beat, PAD_SNARE, "snare"))
                elif kick:
                    chosen.append((beat, PAD_KICK, "kick"))
        # the heads flicker through a fill
        for q in fill_beats:
            out.append((bar * bpb + q, 1.0, PAD_HEADS_FLICKER, "fill"))
        for beat, pad, why in chosen:
            out.append((beat, hit_beats, pad, why))

    # one note per pad at a time: shorten a hit that runs into the next one on the same pad
    out.sort()
    last = {}
    clean = []
    for beat, length, pad, why in out:
        if pad in last and beat - last[pad][0] < 0.02:
            continue                                     # the same hit found twice
        if pad in last:
            pb, pl, pidx = last[pad]
            if pb + pl > beat - 0.01:
                b0, l0, p0, w0 = clean[pidx]
                clean[pidx] = (b0, max(0.02, beat - b0 - 0.01), p0, w0)
        last[pad] = (beat, length, len(clean))
        clean.append((beat, length, pad, why))
    return clean


# ------------------------------------------------------------------------------------------------
def write_midi(path, a, secs, flashes, song_index, project_bpm=None):
    """project_bpm: the tempo the REAPER project runs at, if it counts the song at a multiple of the analysis
    tempo (e.g. 180 for a 90 BPM song). Every position is scaled so the cues land at the same seconds."""
    tpb = 480
    k = (project_bpm or a["bpm"]) / a["bpm"]
    q = lambda beats: int(round(beats * k * tpb))
    mf = mido.MidiFile(type=0, ticks_per_beat=tpb)
    tr = mido.MidiTrack()
    mf.tracks.append(tr)
    ev = []   # (tick, order, message)
    ev.append((0, 0, mido.MetaMessage("track_name", name="Hedron cues")))
    ev.append((0, 0, mido.MetaMessage("set_tempo", tempo=mido.bpm2tempo(a["bpm"] * k))))
    ev.append((0, 0, mido.MetaMessage("time_signature", numerator=a["beats_per_bar"], denominator=4)))
    ev.append((0, 1, mido.Message("program_change", program=song_index)))
    off = q(a["offset"] * a["bpm"] / 60)
    bpb = a["beats_per_bar"]
    for p, s in enumerate(secs):
        t = off + q(s["start"] * bpb)
        ev.append((t, 2, mido.Message("note_on", note=p, velocity=100)))
        ev.append((t + tpb // 4, 0, mido.Message("note_off", note=p, velocity=0)))
    for beat, length, pad, _ in flashes:
        t = off + q(beat)
        ev.append((t, 3, mido.Message("note_on", note=FLASH_NOTE0 + pad, velocity=100)))
        ev.append((t + q(length) - 1, 0, mido.Message("note_off", note=FLASH_NOTE0 + pad, velocity=0)))
    ev.sort(key=lambda e: (e[0], e[1]))
    last = 0
    for t, _, m in ev:
        tr.append(m.copy(time=t - last))
        last = t
    tr.append(mido.MetaMessage("end_of_track", time=0))
    mf.save(path)


def write_preview(path, name, a, secs, flashes, nov, project_bpm=None):
    """A self-contained HTML timeline: loudness, drum density, sections with their looks, flashes."""
    n = a["n_bars"]
    W, X0 = 1100, 40
    bw = (W - X0 - 10) / n
    x = lambda bar: X0 + bar * bw
    show = json.loads(SHOW.read_text())
    role_col = {"count-in": "#222", "intro": "#3a2a5a", "riff": "#7a3010", "verse": "#5a1a3a", "chorus": "#b02020",
                "bridge": "#3a3a8a", "breakdown": "#203050", "build": "#8a5a10", "peak": "#d04010", "blast": "#ff2050",
                "outro": "#402030", "end": "#111"}
    db = np.clip(a["bar_db"], -60, 0)
    pts = " ".join(f"{x(i + 0.5):.1f},{140 - (v + 60) * 2:.1f}" for i, v in enumerate(db))
    dens = " ".join(f"{x(i + 0.5):.1f},{140 - min(v, 8) * 12:.1f}" for i, v in enumerate(a["drum_density"]))
    novp = " ".join(f"{x(i):.1f},{140 - v * 100:.1f}" for i, v in enumerate(nov))
    svg = [f'<svg viewBox="0 0 {W} 285" width="100%" xmlns="http://www.w3.org/2000/svg" font-family="monospace" font-size="10">']
    for b in range(0, n + 1, 4):
        svg.append(f'<line x1="{x(b):.1f}" y1="20" x2="{x(b):.1f}" y2="250" stroke="#2a2016"/>'
                   f'<text x="{x(b) + 2:.1f}" y="16" fill="#8a6a30">{b + 1}</text>')
    svg.append(f'<polyline points="{pts}" fill="none" stroke="#ffb000" stroke-width="1.5"/>')
    svg.append(f'<polyline points="{dens}" fill="none" stroke="#ff6a1a" stroke-width="1" stroke-dasharray="3 2"/>')
    svg.append(f'<polyline points="{novp}" fill="none" stroke="#7dff8a" stroke-width="0.8" opacity="0.5"/>')
    for s in secs:
        x0, x1 = x(s["start"]), x(s["end"])
        svg.append(f'<rect x="{x0:.1f}" y="150" width="{x1 - x0 - 1:.1f}" height="50" fill="{role_col[s["role"]]}"/>'
                   f'<text x="{x0 + 3:.1f}" y="166" fill="#fff1d6">{html.escape(s["label"])}</text>'
                   f'<text x="{x0 + 3:.1f}" y="180" fill="#ffcc4d">{s["look"]}</text>'
                   f'<text x="{x0 + 3:.1f}" y="193" fill="#b9832d">{html.escape(s["look_name"][:max(3, int((x1 - x0) / 6.2))])}</text>')
    bpb = a["beats_per_bar"]
    for beat, length, pad, why in flashes:
        fx0 = x(beat / bpb)
        if pad in HIT_PADS:
            # drum hits: one thin row per kind, under the big flashes
            row = {PAD_KICK: 0, PAD_SNARE: 1, PAD_BIG: 2, PAD_WHITE_FRONT: 2, PAD_WHITE_BACK: 2,
                   PAD_HEADS_FLICKER: 3, PAD_HEADS_HIT: 3}.get(pad, 2)
            col = {PAD_KICK: "#ff6a1a", PAD_SNARE: "#ffd27d", PAD_HEADS_FLICKER: "#b0b0ff",
                   PAD_WHITE_FRONT: "#ffffff", PAD_WHITE_BACK: "#ffffff", PAD_BIG: "#ff3b30"}.get(pad, "#7dd3ff")
            svg.append(f'<rect x="{fx0:.1f}" y="{230 + row * 7}" width="{max(0.8, length / bpb * bw):.1f}" height="6" fill="{col}"/>')
            continue
        col = {FLASH_BLINDER: "#ffffff", FLASH_STROBE: "#7dd3ff", FLASH_BLACKOUT: "#ff3b30"}.get(pad, "#ffb000")
        svg.append(f'<rect x="{fx0:.1f}" y="210" width="{max(2, length / bpb * bw):.1f}" height="14" fill="{col}">'
                   f'<title>{html.escape(show["flashes"][pad]["name"])}: {html.escape(why)}</title></rect>')
    svg.append('<text x="40" y="275" fill="#b9832d">amber: loudness · orange dashed: drum hits per beat · green: novelty · '
               'row under the parts: flashes (white blinder, blue strobe, red blackout) · thin rows: drum hits '
               '(orange kick, yellow snare, white/red big hits and accents, blue pickups, lilac heads flicker)</text></svg>')
    k = (project_bpm or a["bpm"]) / a["bpm"]   # bars as REAPER counts them when the project runs at a multiple of the tempo
    pb = lambda bar: int(round(bar * k))
    rows = "".join(
        f"<tr><td>{i + 1}</td><td>{html.escape(s['label'])}</td><td>{f"{pb(s['start']) + 1}–{pb(s['end'])}" if s['bars'] else f"after {pb(s['start'])}"}</td><td>{pb(s['bars'])}</td>"
        f"<td>{s['db']:.1f}</td><td>{s['density']:.1f}</td><td>{s['look']} {html.escape(s['look_name'])}</td></tr>"
        for i, s in enumerate(secs))
    flist = "".join(
        f"<tr><td>{int(b * k // bpb) + 1}.{int(b * k % bpb) + 1}</td><td>{html.escape(show['flashes'][p]['name'])}</td>"
        f"<td>{l * k:g} beats</td><td>{html.escape(w)}</td></tr>" for b, l, p, w in flashes if p not in HIT_PADS)
    nhits = sum(1 for f in flashes if f[2] in HIT_PADS)
    page = f"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>{html.escape(name)}: Hedron auto show</title>
<style>body{{background:#0a0704;color:#ffb000;font:14px ui-monospace,monospace;margin:24px}}
h1{{font-size:20px}} table{{border-collapse:collapse;margin:12px 0}} td,th{{border-bottom:1px solid #3a2a10;padding:3px 10px;text-align:left}}
th{{color:#b9832d;font-weight:normal}}</style></head><body>
<h1>{html.escape(name)}</h1>
<p>{(project_bpm or a['bpm']):g} BPM in REAPER, {a['beats_per_bar']}/4, {pb(n)} bars, {a['duration']:.1f} s{f" (analysed at {a['bpm']:g} BPM, the graph counts those bars)" if k != 1 else ""}. Parts change at the section starts; the MIDI file goes on Hedron's track at bar 1.</p>
{''.join(svg)}
<h2>Parts</h2><table><tr><th>#</th><th>Part</th><th>Bars</th><th>Length</th><th>Loudness dB</th><th>Drum hits/beat</th><th>Look</th></tr>{rows}</table>
<h2>Flashes</h2><p>Plus {nhits} drum hits (thin rows in the graph).</p><table><tr><th>Bar.beat</th><th>Pad</th><th>Length</th><th>Why</th></tr>{flist}</table>
</body></html>"""
    path.write_text(page)


# ------------------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mix", help="full mix, rendered from the project start")
    ap.add_argument("--drums", help="drums-only render (better hit detection)")
    ap.add_argument("--name", required=True)
    ap.add_argument("--bpm", type=float, required=True)
    ap.add_argument("--project-bpm", type=float, help="tempo of the REAPER project if it differs (e.g. 180 for a song felt at 90)")
    ap.add_argument("--beats-per-bar", type=int, default=4)
    ap.add_argument("--offset", type=float, default=0.0, help="seconds from the start of the file to bar 1")
    ap.add_argument("--drums-delay", type=float, default=0.0, help="seconds the drum file starts after the mix")
    ap.add_argument("--main", default="red", choices=HIT_COLOURS, help="the song's main colour")
    ap.add_argument("--second", default="blue", choices=HIT_COLOURS, help="the song's second colour (verses, pickups)")
    ap.add_argument("--no-hits", action="store_true", help="only section looks and the few big flashes")
    args = ap.parse_args()

    a = A.analyse(args.mix, args.drums, args.bpm, args.beats_per_bar, args.offset, args.drums_delay)
    _, nov, S = A.segment(a)
    starts = find_sections(a, nov)
    secs, groups = describe_sections(a, starts, S)
    secs = assign_roles(secs, groups)
    if secs[-1]["role"] != "end":   # lights out when the song is over, not the outro look forever
        secs.append({"start": a["n_bars"], "end": a["n_bars"], "bars": 0, "db": -99.0, "db_first": -99.0,
                     "db_last": -99.0, "density": 0.0, "silent": True, "group": -1, "role": "end"})
    secs = pick_looks(secs, args.main, args.second)
    flashes = find_flashes(a, secs)
    if not args.no_hits:
        flashes = sorted(flashes + find_hits(a, secs, args.main, args.second))

    slug = slugify(args.name)
    SONGS.mkdir(parents=True, exist_ok=True)
    setlist = [l.strip() for l in SETLIST.read_text().splitlines() if l.strip() and not l.startswith("#")] if SETLIST.exists() else []
    if slug not in setlist:
        setlist.append(slug)
        SETLIST.write_text("# Songs in band-show.hedron, in this order (program change 0 = the first). One slug per line.\n"
                           + "\n".join(setlist) + "\n")
    song_index = setlist.index(slug)

    song = {"name": args.name, "parts": [{"label": s["label"], "preset": code_index(s["look"])} for s in secs],
            "autoshow": {"bpm": args.bpm, "projectBpm": args.project_bpm or args.bpm, "beatsPerBar": args.beats_per_bar, "offset": args.offset,
                         "colours": [args.main, args.second], "drumsDelay": args.drums_delay, "mix": pathlib.Path(args.mix).name,
                         "drums": pathlib.Path(args.drums).name if args.drums else None,
                         "sections": [{"label": s["label"], "role": s["role"], "startBar": s["start"] + 1,
                                       "bars": s["bars"], "look": s["look"]} for s in secs]}}
    (SONGS / f"{slug}.json").write_text(json.dumps(song, indent=1) + "\n")
    write_midi(SONGS / f"{slug}.mid", a, secs, flashes, song_index, args.project_bpm)
    write_preview(SONGS / f"{slug}.html", args.name, a, secs, flashes, nov, args.project_bpm)

    print(f"{args.name}: {a['n_bars']} bars, {len(secs)} parts, {len(flashes)} flashes, program change {song_index}")
    for i, s in enumerate(secs):
        print(f"  {i:2d} bar {s['start'] + 1:3d}-{s['end']:3d}  {s['label']:<12} {s['db']:6.1f} dB  {s['density']:3.1f} hits/beat  "
              f"{s['look']:<4} {s['look_name']}")
    hits = [f for f in flashes if f[2] in HIT_PADS]
    from collections import Counter
    print("  drum hits:", len(hits), dict(Counter(json.loads(SHOW.read_text())["flashes"][f[2]]["name"] for f in hits)))
    for b, l, p, w in flashes:
        if p in HIT_PADS:
            continue
        print(f"  flash bar {int(b // a['beats_per_bar']) + 1}.{int(b % a['beats_per_bar']) + 1}  {l:g} beats  pad {p + 1}  ({w})")
    subprocess.run([sys.executable, str(ROOT / "tools" / "make_library.py")], check=True)

    # the MIDI file's program change and part notes must point at this song and its parts in the show
    built = json.loads(SHOW.read_text())["songs"]
    assert built[song_index]["name"] == args.name and len(built[song_index]["parts"]) == len(secs), \
        "band-show.hedron doesn't match the cues"
    print(f"wrote examples/songs/{slug}.json, .mid, .html")


if __name__ == "__main__":
    main()
