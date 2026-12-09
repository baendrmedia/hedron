#!/usr/bin/env python3
"""
Hedron cue shows from the band's own markers.

Parts only, by default: the tool writes the song's parts (a look per marker) and the band plays or draws the flashes
themselves. Flash notes already in a song's cue item are kept when it is written again, so hand-made flashes survive
new markers or looks. --flashes adds generated hits from the drum track (the hit styles below) where the item has
none yet; --drop-flashes throws the item's flash notes away.

The band puts named markers into the REAPER set project at the start of every part ("verse 1", "chorus, big and
flowing", "accent", ...). A cue sheet (examples/songs/<slug>.cues.json) says for each marker which look the part
gets and how the lights follow the drums there. This tool reads the markers and the drum track, picks the drum hits,
and writes the song's light cues as a MIDI item onto the Hedron track of the set project.

    tools/autoshow/run_cues.sh examples/songs/jekyll-and-hyde.cues.json --markers <project with the markers> --project <set project>

Look names in the cue sheet: "<style>:<main|second>" with style dark, glow, drift, glowdrift, pillars, gobo, sweep, wash, pulse
(the bars hit every quarter), chase, strobe; or a library code like "A15".
Hit styles: none, sparse, backbeat, drive, full, toms (every hard hit), fade (hard hits that fade down),
snare (snare only), sixteenths (flash every 1/16), fill (every hit plus the heads flickering),
flow (the strong hits as soft fading flashes that roll left/right across the stage, a swell on each bar's 1),
swell (only the swell on each bar's 1, the heads every other bar),
accents (every hit as played: kick+crash stabs in the second colour, kick+snare big, single kicks and snares; for syncopated
parts), snarebars (the snare hits on the LED bars only, e.g. over a strobe look).
Looks can also be given by their library name, e.g. "Purple|orange split". Join styles with "+", e.g. "backbeat+swell".
The song's last hard drum hit gets a white flash and a static look (default "static:main", the plain colour with the heads
still) that holds while the note rings out, until the stop marker; set "last_note" in the sheet to another look or "off".
Drum hits are snapped to the click grid (1/16 or 1/8 triplets): the detector finds them ~15 ms late.
"""
import argparse, html, json, pathlib, re, subprocess, sys, uuid

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import analyse as A
import autoshow as S

ROOT = pathlib.Path(__file__).resolve().parents[2]
SONGS = ROOT / "examples" / "songs"
SETLIST = ROOT / "examples" / "setlist.txt"
SHOW = ROOT / "examples" / "band-show.hedron"

SIX = ["red", "orange", "white", "blue", "teal", "purple"]          # A/F bank order in make_library.py
PULSE_BANK = ["red", "blue", "orange", "purple", "teal"]            # D1-D5
PAD_BIG_FADE = S.PAD_BIG_FADE
SNAP = 0.035                # seconds: a drum hit this close to the grid goes onto it; hits further off are dropped
REST = {"back": 0.06, "centre": 0.06, "front": 0.3, "bar": 0.3}   # hit lights' level between hits, by role
STEADY = {"drive", "full", "toms", "accents", "snare", "flow", "fade", "snarebars"}
TICKS = 960


# ---------------------------------------------------------------------------------------------------------------
# reading the project

def read_rpp(path):
    return pathlib.Path(path).read_text(encoding="utf-8", errors="replace").replace("\r\n", "\n").split("\n")


def markers(lines):
    """(time, name, is_region, id, raw line) for every marker and region start."""
    out = []
    for l in lines:
        m = re.match(r'^  MARKER (\d+) (\S+) ("(?:[^"]*)"|\S+) (\d+)', l)
        if not m:
            continue
        name = m.group(3).strip('"')
        out.append((float(m.group(2)), name, int(m.group(4)) & 1 == 1, int(m.group(1)), l))
    return out


def regions(lines):
    """name -> (start, end)"""
    starts, res = {}, {}
    for t, name, is_region, rid, raw in markers(lines):
        if not is_region:
            continue
        if " R {" in raw or " B {" in raw:
            starts[rid] = (t, name)
        elif rid in starts:
            res[starts[rid][1]] = (starts[rid][0], t)
    return res


def tempo_at(lines, t):
    pts = []
    for l in lines:
        m = re.match(r"^    PT (\S+) (\S+)", l)
        if m:
            pts.append((float(m.group(1)), float(m.group(2))))
    pts.sort()
    cur = pts[0]
    for p in pts:
        if p[0] <= t + 1e-6:
            cur = p
    return cur          # (time of the tempo point, bpm)


def tempo_map(lines):
    """The project's tempo map as (seconds -> quarter notes, quarter notes -> seconds), square tempo steps: a song's
    count-in usually starts before its own tempo marker, so one tempo per item isn't enough."""
    pts = []
    for l in lines:
        m = re.match(r"^    PT (\S+) (\S+)", l)
        if m:
            pts.append((float(m.group(1)), float(m.group(2))))
    head = next((l.split() for l in lines if l.startswith("  TEMPO ")), None)
    pts.sort()
    if not pts or pts[0][0] > 0:
        pts.insert(0, (0.0, float(head[1]) if head else 120.0))
    qs = [0.0]
    for a, b in zip(pts, pts[1:]):
        qs.append(qs[-1] + (b[0] - a[0]) * a[1] / 60.0)

    def qn(t):
        i = max(k for k in range(len(pts)) if pts[k][0] <= t + 1e-9) if t >= 0 else 0
        return qs[i] + (t - pts[i][0]) * pts[i][1] / 60.0

    def from_qn(q):
        i = max(k for k in range(len(qs)) if qs[k] <= q + 1e-12) if q >= 0 else 0
        return pts[i][0] + (q - qs[i]) * 60.0 / pts[i][1]

    return qn, from_qn


# ---------------------------------------------------------------------------------------------------------------
# looks and hits

def look_code(spec, main, second):
    if re.fullmatch(r"[A-H]\d{1,2}", spec):
        return spec
    if ":" not in spec:                 # a look's name from the library, e.g. "Purple|orange split"
        presets = json.loads(SHOW.read_text())["presets"]
        hit = [p["index"] for p in presets if p["name"].lower() == spec.lower()]
        if not hit:
            raise ValueError(f"no look called {spec!r} in {SHOW.name}")
        return "ABCDEFGH"[hit[0] // 16] + str(hit[0] % 16 + 1)
    style, which = spec.split(":")
    colour = main if which == "main" else second if which == "second" else which
    if style in S.STYLE_BANK or style in S.STYLE_CODES:
        return S.look_code(style, colour)
    if style == "pulse":
        return f"D{1 + PULSE_BANK.index(colour)}"
    if style == "chase":
        return f"F{1 + SIX.index(colour)}"
    if style == "strobe":
        return S.STROBE_BY_COLOUR[colour]
    if style == "static":
        return f"A{1 + SIX.index(colour)}"
    raise ValueError(f"unknown look {spec}")


def snap(t, t0, beat_len):
    """Puts a drum hit onto the nearest 1/16 or 1/8-triplet of the part's grid, if it is close enough."""
    grid = [t0 + round((t - t0) / beat_len * div) * beat_len / div for div in (4, 3)]
    g = min(grid, key=lambda g: abs(g - t))
    return g if abs(g - t) <= SNAP else None


def pick_hits(hits, t0, t1, style, beat_len, second, next_part):
    """Hits for one part, (time, length_s, pad, why). The part's own grid starts at its marker."""
    if "+" in style:            # several styles at once, e.g. "backbeat+swell"
        return [e for st in style.split("+") for e in pick_hits(hits, t0, t1, st, beat_len, second, next_part)]
    out = []
    if style == "none":
        return out
    if style == "sixteenths":
        t = t0
        while t < t1 - 0.01:
            out.append((t, min(S.HIT_SECONDS, beat_len / 4 * 0.6), S.PAD_BIG, "1/16"))
            t += beat_len / 4
        return out
    if style == "fill":
        out.append((t0, t1 - t0, S.PAD_HEADS_FLICKER, "fill"))
    # only hits on the click grid; in grooves, only the slots the drummer plays in most bars of the part (or a
    # really hard hit), so a stray detection doesn't flash in the middle of nowhere
    grid_hits = []
    for t, k, sn, c in hits:
        if t0 - 0.05 <= t < t1 - 0.03:
            g = snap(t, t0, beat_len)
            if g is not None and g >= t0 - 0.001:
                grid_hits.append((g, k, sn, c))
    if style in STEADY and grid_hits:
        bars = max(1, int(round((t1 - t0) / beat_len / 4)))
        slot = lambda t: round(((t - t0) / beat_len % 4) * 12)
        seen = {}
        for t, k, sn, c in grid_hits:
            seen.setdefault(slot(t), set()).add(int((t - t0) / beat_len // 4))
        grid_hits = [h for h in grid_hits if len(seen[slot(h[0])]) >= max(2, 0.4 * bars) or max(h[1], h[2]) > 1.2 or h[3] > 1.5]
    used, side = set(), 0
    for t, k, sn, c in grid_hits:
        if round((t - t0) / beat_len * 12) in used:
            continue
        used.add(round((t - t0) / beat_len * 12))
        pos = (t - t0) / beat_len
        bar, inbar = int(pos // 4), pos % 4
        on_beat = abs(inbar - round(inbar)) < 0.12
        on_8th = abs(inbar * 2 - round(inbar * 2)) < 0.2
        beat_no = int(round(inbar)) % 4
        kick, snare, crash = k > 0.6 and k >= sn, sn > 0.75 and sn > 1.2 * k, c > 0.9
        pickup = next_part is not None and t >= next_part - beat_len and t < next_part
        if style == "fill":
            if k > 0.4 or sn > 0.5:
                out.append((t, S.HIT_SECONDS, S.PAD_SNARE, "fill"))
            continue
        if pickup and (kick or snare):
            out.append((t, S.HIT_SECONDS, S.PAD_COLOUR_HIT[second], "pickup"))
            continue
        if crash and on_beat and beat_no == 0 and bar % 4 == 0 and style in ("drive", "full", "backbeat", "snare"):
            out += [(t, S.HIT_SECONDS, S.PAD_WHITE_FRONT, "crash"), (t, S.HIT_SECONDS, S.PAD_WHITE_BACK, "crash")]
            continue
        if style == "sparse":
            if snare and on_beat and beat_no % 2 == 1 and sn > 0.9:
                out.append((t, S.HIT_SECONDS, S.PAD_SNARE, "backbeat"))
        elif style == "backbeat":
            if snare and on_beat and beat_no % 2 == 1:
                out.append((t, S.HIT_SECONDS, S.PAD_SNARE, "backbeat"))
            elif kick and on_beat and beat_no == 0:
                out.append((t, S.HIT_SECONDS, S.PAD_KICK, "kick on 1"))
        elif style == "snare":
            if snare and on_8th:
                out.append((t, S.HIT_SECONDS, S.PAD_SNARE, "snare"))
        elif style == "drive":
            if snare and on_8th:
                out.append((t, S.HIT_SECONDS, S.PAD_SNARE, "snare"))
            elif kick and on_8th and k > 0.6:
                out.append((t, S.HIT_SECONDS, S.PAD_KICK, "kick"))
        elif style == "full":
            if snare:
                out.append((t, S.HIT_SECONDS, S.PAD_SNARE, "snare"))
            elif kick:
                out.append((t, S.HIT_SECONDS, S.PAD_KICK, "kick"))
        elif style == "toms":
            if max(k, sn) > 0.6:
                out.append((t, S.HIT_SECONDS, S.PAD_BIG, "hit"))
        elif style == "flow":
            if on_beat and beat_no == 0 and (c > 1.5 or k > 0.6 or sn > 0.9):
                out.append((t, S.HIT_SECONDS, S.PAD_SWELL, "swell on the 1"))
                if bar % 2 == 0:
                    out.append((t, S.HIT_SECONDS, S.PAD_HEADS_SWELL, "heads swell"))
            elif on_8th and (k > 0.6 or sn > 0.9):
                out.append((t, S.HIT_SECONDS, (S.PAD_SOFT_L, S.PAD_SOFT_R)[side], "rolls across"))
                side ^= 1
            elif not on_8th and sn > 1.0:
                out.append((t, S.HIT_SECONDS, S.PAD_SOFT_FRONT, "16th"))
        elif style == "swell":
            if on_beat and beat_no == 0 and (c > 0.8 or max(k, sn) > 0.4):
                out.append((t, S.HIT_SECONDS, S.PAD_SWELL, "swell on the 1"))
                if side == 0:
                    out.append((t, S.HIT_SECONDS, S.PAD_HEADS_SWELL, "heads swell"))
                side ^= 1
        elif style == "accents":
            # every hit the drummer plays, as played: crash stabs flash the second colour, kick+snare together a big
            # hit, single kicks and snares their own pads (for syncopated parts where the hits must land exactly)
            if c > 0.9 and k > 0.6:            # kick + crash together (a crash ridden on the snare is not a stab)
                out += [(t, S.HIT_SECONDS, S.PAD_COLOUR_HIT[second], "stab"), (t, S.HIT_SECONDS, S.PAD_HEADS_HIT, "stab")]
            elif k > 0.6 and sn > 0.75:
                out.append((t, S.HIT_SECONDS, S.PAD_BIG, "kick + snare"))
            elif kick:
                out.append((t, S.HIT_SECONDS, S.PAD_KICK, "kick"))
            elif snare or sn > 0.9:
                out.append((t, S.HIT_SECONDS, S.PAD_SNARE, "snare"))
        elif style == "snarebars":
            if sn > 0.9 and sn > k:
                out.append((t, S.HIT_SECONDS, S.PAD_BARS, "snare on the bars"))
        elif style == "fade":
            if max(k, sn) > 0.9 and on_8th:
                out.append((t, S.HIT_SECONDS, PAD_BIG_FADE, "hard hit, fades down"))
        else:
            raise ValueError(f"unknown hit style {style}")
    return out


def tidy(events):
    """One note per pad at a time: drop doubles, shorten a note that runs into the next on the same pad."""
    events.sort()
    clean, last = [], {}
    for t, length, pad, why in events:
        if pad in last and t - clean[last[pad]][0] < 0.02:
            continue
        if pad in last:
            i = last[pad]
            t0, l0, p0, w0 = clean[i]
            if t0 + l0 > t - 0.005:
                clean[i] = (t0, max(0.01, t - t0 - 0.005), p0, w0)
        last[pad] = len(clean)
        clean.append((t, length, pad, why))
    return clean


# ---------------------------------------------------------------------------------------------------------------

def build(sheet, marker_lines, flashes=False, kept=()):
    regs = regions(marker_lines)
    r0, r1 = regs[sheet["region"]]
    mk = [(t, n) for t, n, is_region, _, _ in markers(marker_lines) if not is_region and r0 - 0.01 <= t < r1 and n and not n.startswith("!")]
    stops = [t for t, n, is_region, _, _ in markers(marker_lines) if not is_region and r0 <= t <= r1 and n.startswith("!")]
    mk.sort()
    cues = sheet["cues"]
    if len(cues) != len(mk):
        raise SystemExit(f"{len(mk)} markers in {sheet['region']} but {len(cues)} cues in the sheet:\n" + "\n".join(f"  {t:.2f} {n}" for t, n in mk))
    for (t, n), c in zip(mk, cues):
        if c.get("marker") and c["marker"] != n:
            raise SystemExit(f"marker at {t:.2f} is '{n}', the sheet expects '{c['marker']}'")

    point, bpm = tempo_at(marker_lines, mk[0][0])
    beat_len = 60.0 / bpm
    song_end = max(stops) if stops else r1
    yd = A._load(sheet["drums"]["file"])
    hits = [(sheet["drums"]["start"] + t, k, sn, c) for t, k, sn, c in A.drum_hits(yd)]
    # the drum stem's lag against the click: the detector is ~15-20 ms late, and some stems sit later still in the
    # project (End of Dawn: ~50 ms). Measured on the strong hits and taken off every hit, so snapping puts them on the grid.
    q = beat_len / 4
    offs = sorted(((h[0] - point) / q - round((h[0] - point) / q)) * q for h in hits
                  if r0 <= h[0] < r1 and max(h[1], h[2]) > 0.6)
    lag = offs[len(offs) // 2] if offs else 0.0
    hits = [(t - lag, k, sn, c) for t, k, sn, c in hits]
    print(f"  drum lag against the click: {lag * 1000:+.0f} ms")
    main, second = sheet["main"], sheet["second"]

    # parts (looks) and accents
    parts = []           # (time, label, look code)
    events = []          # (time, length_s, pad, why)
    part_times = [t for (t, n), c in zip(mk, cues) if "accent" not in c] + [song_end]
    for i, ((t, n), c) in enumerate(zip(mk, cues)):
        nxt_marker = mk[i + 1][0] if i + 1 < len(mk) else song_end
        if "accent" in c:
            pads = {"big": [S.PAD_BIG], "white": [S.PAD_WHITE_FRONT, S.PAD_WHITE_BACK], "heads": [S.PAD_HEADS_HIT],
                    "fade": [PAD_BIG_FADE]}[c["accent"]]
            length = (nxt_marker - t) if c.get("hold") else S.HIT_SECONDS * 2
            events += [(t, length, p, f"accent: {n}") for p in pads]
            continue
        nxt_part = min(p for p in part_times if p > t + 1e-6)
        parts.append((t, c["part"], look_code(c["look"], main, second)))
        events += pick_hits(hits, t, nxt_part, c.get("hits", "none"), beat_len, second,
                            nxt_part if nxt_part < song_end else None)
    # the last note: from the last hard drum hit on, one static look (no strobes, no moving heads) while it rings out
    last_spec = sheet.get("last_note", "static:main")
    if last_spec != "off":
        t_last = max((h[0] for h in hits if parts[-1][0] <= h[0] < song_end - 0.1 and max(h[1], h[2]) > 0.6), default=None)
        if t_last is not None:
            t_last = snap(t_last, parts[-1][0], beat_len) or t_last
            events = [(t, min(length, t_last - t) if t < t_last else length, pad, why)
                      for t, length, pad, why in events if t <= t_last + 0.001]
            events += [(t_last, S.HIT_SECONDS * 2, p, "last note") for p in (S.PAD_WHITE_FRONT, S.PAD_WHITE_BACK)]
            parts.append((t_last, "Last note", look_code(last_spec, main, second)))
    if parts[-1][1] != "End":
        parts.append((song_end, "End", "A15"))
    if not flashes:
        events = []
    # the lights a part flashes rest nearly dark in its look, so a flash goes from dark to full instead of from
    # already on to a bit brighter (the heads keep their look; "rest": false in a cue keeps the look as it is)
    pads = json.loads(SHOW.read_text())["flashes"]
    roles = {i: f.get("role") for i, f in enumerate(json.loads(SHOW.read_text())["fixtures"])}
    no_rest = {c["part"] for c in cues if c.get("rest") is False or sheet.get("rest") is False}
    rests = []
    for i, (t, label, code) in enumerate(parts):
        t2 = parts[i + 1][0] if i + 1 < len(parts) else song_end
        fis = sorted({fi for e in list(events) + list(kept) if t - 0.001 <= e[0] < t2 - 0.001 for fi in pads[e[2]]["fixtures"]
                      if roles.get(fi) in REST})
        rests.append({} if label in no_rest or label in ("End", "Last note") else {str(fi): REST[roles[fi]] for fi in fis})
    return {"parts": parts, "rests": rests, "events": tidy(events), "bpm": bpm, "start": point if point >= r0 else r0,
            "region": (r0, r1), "markers": mk, "song_end": song_end}


def midi_item(song, index, name, keep=(), note0=S.FLASH_NOTE0, qn=None, from_qn=None):
    """An in-project MIDI item for the Hedron track: program change, part notes, flash pad notes; keep = flash notes
    (time, raw MIDI) from the item this one replaces. qn / from_qn: the project's tempo map (seconds -> quarter notes
    and back), for a song with tempo changes; without them the song's one tempo."""
    t0, bpm = song["start"], song["bpm"]
    if qn is not None:
        q0 = qn(t0)
        tick = lambda t: int(round((qn(t) - q0) * TICKS))
    else:
        tick = lambda t: int(round((t - t0) * bpm / 60.0 * TICKS))
    ev = [(0, 0, f"c0 {index:02x} 00"), (0, 0, f"b0 17 {index:02x}")]
    ev += [(max(0, tick(t)), 1 if data.startswith("8") else 3, data) for t, data in keep]
    for p, (t, label, code) in enumerate(song["parts"]):
        # the song again before every part, so starting playback anywhere in the set picks the right song
        ev.append((tick(t), 1, f"c0 {index:02x} 00"))
        ev.append((tick(t), 1, f"b0 17 {index:02x}"))      # CC 23 = song: VST3 plugins never see program changes
        ev.append((tick(t), 2, f"90 {p:02x} 64"))
        ev.append((tick(t) + TICKS // 8, 0, f"80 {p:02x} 00"))
    for t, length, pad, why in song["events"]:
        n = note0 + pad
        a = tick(t)
        ev.append((a, 3, f"90 {n:02x} 64"))
        ev.append((max(a + 1, tick(t + length)), 1, f"80 {n:02x} 00"))
    ev.sort()
    end = max(e[0] for e in ev) + TICKS
    lines, last = [], 0
    for t, _, data in ev:
        lines.append(f"        E {t - last} {data}")
        last = t
    lines.append(f"        E {end - last} b0 7b 00")
    g = lambda: "{" + str(uuid.uuid4()).upper() + "}"
    length = (from_qn (qn (t0) + end / TICKS) - t0) if qn is not None else end / TICKS * 60.0 / bpm
    return ["    <ITEM", f"      POSITION {t0!r}", "      SNAPOFFS 0", f"      LENGTH {length!r}", "      LOOP 0", "      ALLTAKES 0",
            "      FADEIN 1 0 0 1 0 0 0", "      FADEOUT 1 0 0 1 0 0 0", "      MUTE 0 0", "      SEL 0", f"      IGUID {g()}",
            f"      NAME \"Hedron cues - {name}\"", "      VOLPAN 1 0 1 -1", "      SOFFS 0", "      PLAYRATE 1 1 0 -1 0 0.0025",
            "      CHANMODE 0", f"      GUID {g()}", "      <SOURCE MIDI", f"        HASDATA 1 {TICKS} QN", "        CCINTERP 32",
            *lines, "        IGNTEMPO 0 120 4 4", f"        GUID {g()}", "      >", "    >"]


def flash_notes(project, name, note0=S.FLASH_NOTE0):
    """The flash pad notes (note 96+) in this song's cue item of the project, as (project time, raw MIDI)."""
    L = read_rpp(project)
    # through the whole tempo map: one tempo (the one at the item's start) put a song whose count-in starts under the
    # previous song's tempo out of time (Jekyll and Hyde: read at 120 instead of 100 BPM, every flash squeezed early)
    qn, from_qn = tempo_map(L)
    out = []
    for i, l in enumerate(L):
        if l not in (f'      NAME "Hedron cues - {name}"', f'      NAME "Hedron parts - {name}"'):   # ours or the marker script's
            continue
        j = i
        while L[j] != "    <ITEM":
            j -= 1
        pos = float(next(x for x in L[j:i] if x.startswith("      POSITION ")).split()[1])
        q0 = qn(pos)
        k, tk = i, 0
        while L[k] != "    >":
            w = L[k].split()
            if w and w[0] in ("E", "e") and len(w) >= 4:
                tk += int(w[1])
                if int(w[2], 16) & 0xF0 in (0x80, 0x90) and int(w[3], 16) >= note0:
                    out.append((from_qn (q0 + tk / TICKS), " ".join(w[2:5])))
            k += 1
    return out


def put_item(project, item, name):
    """Replaces this song's cue item on the Hedron track (or adds it)."""
    raw = pathlib.Path(project).read_bytes().decode("utf-8")
    nl = "\r\n" if "\r\n" in raw else "\n"
    L = raw.split(nl)
    t = [i for i, l in enumerate(L) if l == "    NAME Hedron"]
    if not t:
        raise SystemExit("no Hedron track in the project")
    i = t[0]
    end = i
    while L[end] != "  >":
        if L[end] == "    <ITEM":
            j = end
            while L[j] != "    >":
                j += 1
            if any(l in (f'      NAME "Hedron cues - {name}"', f'      NAME "Hedron parts - {name}"') for l in L[end:j]):
                del L[end:j + 1]
                continue
        end += 1
    L[end:end] = item
    pathlib.Path(project).write_bytes(nl.join(L).encode("utf-8"))


def copy_markers(src_lines, project, r0, r1, replace=False):
    """Puts the band's named markers for this song into the set project too (same time and name).
    replace: the source is the whole truth for this song (a project copy the band corrected): the project's own
    markers inside the song are taken out first, so moved or renamed markers don't pile up."""
    raw = pathlib.Path(project).read_bytes().decode("utf-8")
    nl = "\r\n" if "\r\n" in raw else "\n"
    L = raw.split(nl)
    if replace:
        drop = {raw_l for t, n, is_region, _, raw_l in markers(L) if not is_region and r0 <= t < r1}
        first = next(i for i, l in enumerate(L) if l.startswith("  MARKER "))
        kept = [l for l in L if l not in drop]
        if len(kept) != len(L):
            L = kept
            if not any(l.startswith("  MARKER ") for l in L):
                L.insert(first, "")      # never happens with a song region; keeps the index below valid
    have = {(round(t, 3), n) for t, n, _, _, _ in markers(L)}
    used = {rid for _, _, is_region, rid, _ in markers(L) if not is_region}
    new = []
    for t, n, is_region, rid, rawl in markers(src_lines):
        if is_region or not (r0 <= t < r1) or (round(t, 3), n) in have:
            continue
        nid = max(used | {0}) + 1
        used.add(nid)
        quoted = f'"{n}"' if (" " in n or not n) else n
        new.append((t, f"  MARKER {nid} {t!r} {quoted} 0 0 1 R {{{str(uuid.uuid4()).upper()}}} 0"))
    if not new:
        if replace:
            pathlib.Path(project).write_bytes(nl.join(L).encode("utf-8"))
        return 0
    idx = [i for i, l in enumerate(L) if l.startswith("  MARKER ")]
    block = [(float(L[i].split()[2]), L[i]) for i in idx] + new
    block.sort(key=lambda x: x[0])
    L[idx[0]:idx[-1] + 1] = [b for _, b in block]
    pathlib.Path(project).write_bytes(nl.join(L).encode("utf-8"))
    return len(new)


def preview(path, sheet, song):
    r0 = song["start"]
    t_end = song["song_end"] + 2
    W, X0 = 1100, 10
    x = lambda t: X0 + (t - r0) / (t_end - r0) * (W - 20)
    names = json.loads(SHOW.read_text())
    looks = names["presets"]
    svg = [f'<svg viewBox="0 0 {W} 150" width="100%" xmlns="http://www.w3.org/2000/svg" font-family="monospace" font-size="9">']
    parts = song["parts"]
    for i, (t, label, code) in enumerate(parts):
        t2 = parts[i + 1][0] if i + 1 < len(parts) else t_end
        svg.append(f'<rect x="{x(t):.1f}" y="10" width="{max(1, x(t2) - x(t) - 1):.1f}" height="60" fill="#3a1a10" stroke="#7a3010"/>'
                   f'<text x="{x(t) + 2:.1f}" y="22" fill="#fff1d6">{html.escape(label[:int((x(t2) - x(t)) / 5.5)])}</text>'
                   f'<text x="{x(t) + 2:.1f}" y="34" fill="#ffcc4d">{code}</text>')
    rows = {S.PAD_KICK: 0, S.PAD_SNARE: 1, S.PAD_BIG: 2, PAD_BIG_FADE: 2, S.PAD_WHITE_FRONT: 3, S.PAD_WHITE_BACK: 3, S.PAD_HEADS_FLICKER: 4, S.PAD_HEADS_HIT: 4,
            S.PAD_SOFT_L: 5, S.PAD_SOFT_R: 5, S.PAD_SOFT_FRONT: 5, S.PAD_SOFT_BACK: 5, S.PAD_SWELL: 2, S.PAD_HEADS_SWELL: 4, S.PAD_BARS: 3}
    cols = {S.PAD_KICK: "#ff6a1a", S.PAD_SNARE: "#ffd27d", S.PAD_BIG: "#ff3b30", PAD_BIG_FADE: "#ff3b30", S.PAD_WHITE_FRONT: "#fff",
            S.PAD_WHITE_BACK: "#fff", S.PAD_HEADS_FLICKER: "#b0b0ff", S.PAD_HEADS_HIT: "#b0b0ff"}
    for t, length, pad, why in song["events"]:
        svg.append(f'<rect x="{x(t):.1f}" y="{78 + rows.get(pad, 5) * 11}" width="{max(0.7, x(t + length) - x(t)):.1f}" height="9" fill="{cols.get(pad, "#7dd3ff")}"/>')
    svg.append("</svg>")
    table = "".join(f"<tr><td>{t - r0:6.1f} s</td><td>{html.escape(label)}</td><td>{code} {html.escape(looks[S.code_index(code)]['name'])}</td></tr>"
                    for t, label, code in parts)
    from collections import Counter
    count = Counter(names["flashes"][p]["name"] for _, _, p, _ in song["events"])
    page = f"""<!DOCTYPE html><html><head><meta charset="utf-8"><title>{html.escape(sheet['name'])}: Hedron cues</title>
<style>body{{background:#0a0704;color:#ffb000;font:14px ui-monospace,monospace;margin:24px}} td{{padding:2px 10px;border-bottom:1px solid #3a2a10}}</style></head><body>
<h1>{html.escape(sheet['name'])}</h1><p>{sheet['main']} / {sheet['second']}, {song['bpm']:g} BPM. Rows: kick (orange), snare (yellow), big hits (red), white accents, heads, colour pickups (blue).</p>
{''.join(svg)}<h2>Parts</h2><table>{table}</table><h2>Hits</h2><p>{', '.join(f'{k}: {v}' for k, v in count.most_common())}</p></body></html>"""
    path.write_text(page)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("sheet")
    ap.add_argument("--markers", required=True, help="project file with the band's named markers")
    ap.add_argument("--project", help="set project to write the cue item (and the markers) into")
    ap.add_argument("--flashes", action="store_true", help="generate hit flashes from the drum track (if the item has none)")
    ap.add_argument("--drop-flashes", action="store_true", help="throw away the flash notes in the song's cue item")
    args = ap.parse_args()

    sheet = json.loads(pathlib.Path(args.sheet).read_text())
    slug = S.slugify(sheet["name"])
    src = read_rpp(args.markers)
    keep = flash_notes(args.project, sheet["name"]) if args.project and not args.drop_flashes else []
    kept = [(t, 0, int(d.split()[1], 16) - S.FLASH_NOTE0) for t, d in keep if d.startswith("9") and int(d.split()[2], 16) > 0]
    song = build(sheet, src, flashes=args.flashes and not keep, kept=kept)

    setlist = [l.strip() for l in SETLIST.read_text().splitlines() if l.strip() and not l.startswith("#")]
    index = setlist.index(slug)
    (SONGS / f"{slug}.json").write_text(json.dumps({"name": sheet["name"], "parts": [{"label": l, "preset": S.code_index(c), "seconds": round(t, 4), **({"rest": r} if r else {})}
                                                              for (t, l, c), r in zip(song["parts"], song["rests"])],
                                                    "cues": sheet.get("note", "")}, indent=1) + "\n")
    subprocess.run([sys.executable, str(ROOT / "tools" / "make_library.py")], check=True)
    built = json.loads(SHOW.read_text())["songs"]
    assert built[index]["name"] == sheet["name"] and len(built[index]["parts"]) == len(song["parts"]), "band-show.hedron doesn't match the cues"
    preview(SONGS / f"{slug}.html", sheet, song)

    from collections import Counter
    names = json.loads(SHOW.read_text())["flashes"]
    print(f"{sheet['name']}: program change {index}, {len(song['parts'])} parts, {len(song['events'])} flash notes")
    print("  ", dict(Counter(names[p]["name"] for _, _, p, _ in song["events"])))
    for t, label, code in song["parts"]:
        print(f"  {t - song['start']:7.2f} s  {label:<22} {code:<4} {json.loads(SHOW.read_text())['presets'][S.code_index(code)]['name']}")
    if args.project:
        qn, from_qn = tempo_map(read_rpp(args.project))
        put_item(args.project, midi_item(song, index, sheet["name"], keep, qn=qn, from_qn=from_qn), sheet["name"])
        if keep:
            print(f"  kept {sum(1 for _, d in keep if d.startswith('9'))} flash notes already in the item")
        import plugin_state
        plugin_state.set_show(args.project, json.loads(SHOW.read_text()))       # the plugin needs the same parts
        n = copy_markers(src, args.project, *song["region"], replace=True)
        print(f"wrote the cue item into {args.project} ({n} markers copied)")


if __name__ == "__main__":
    main()
