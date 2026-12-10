#!/usr/bin/env python3
"""
Builds the band's look library: examples/band-rig.hedron (the rig) -> examples/band-show.hedron
(the rig + 128 looks in 8 banks + 16 flash pads + an example song).

Run again after changing anything below, e.g. once the moving heads' real colour-wheel order is known:
    python3 tools/make_library.py
"""
import base64, json, pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
RIG = ROOT / "examples" / "band-rig.hedron"
OUT = ROOT / "examples" / "band-show.hedron"

# ----------------------------------------------------------------------------------------------
# Colours. (R, G, B, W) for RGBW fixtures; RGB-only fixtures mix white from R+G+B.
COLOURS = {
    "red":       (255,   0,   0,   0),
    "orange":    (255,  70,   0,   0),
    "white":     (255, 255, 255, 255),
    "warm":      (255, 140,  40, 200),   # warm white
    "sunset":    (255,  30,   0,   0),   # deep red-orange
    "blue":      (  0,   0, 255,   0),
    "teal":      (  0, 200, 160,   0),
    "purple":    (150,   0, 255,   0),
}

# Moving heads: colour-wheel DMX value per colour, measured on the real heads at rehearsal 2026-12-01 (the manual's
# 20-wide slots were wrong). 10-wide slots: 0 white, 10 red, 20 orange, 30 yellow (lime), 40 green, 50 blue,
# 60 pink, 70 cyan, then half/half: 80 red/white, 90 red/orange, 100 orange/yellow, 110 green/yellow,
# 120 blue/green, 130 blue/pink, 140 cyan/pink; 150+ automatic change. Values sit 4 into the slot, away from the
# edges (the DoReMiDi box only sends even values).
WHEEL = {"white": 4, "warm": 4, "red": 14, "sunset": 24, "orange": 24, "teal": 74, "blue": 54, "purple": 64}

# Moving heads: positions are guesses for the preview too; adjust once you see them on stage.
PAN_CENTRE, TILT_UP = 128, 170   # tilt 170 = about 45 degrees off vertical with the default calibration

# FX shapes (match FxShape in Model.h)
SINE, TRIANGLE, SAW_UP, SAW_DOWN, SQUARE, PULSE, RANDOM, SMOOTH = 1, 2, 3, 4, 5, 6, 7, 8

# ----------------------------------------------------------------------------------------------
rig = json.loads(RIG.read_text())
TYPES = rig["types"]
FIX = rig["fixtures"]

def find(name):
    return next(i for i, f in enumerate(FIX) if f["name"] == name)

PAR_L, PAR_R = find("RGBW Par L"), find("RGBW Par R")
BAR_L, BAR_R = find("Bar L"), find("Bar R")
DRUM_L, DRUM_R = find("Drum back L"), find("Drum back R")
IGN = find("Ignition")
HEAD_L, HEAD_R = find("Head L"), find("Head R")

ALL = list(range(len(FIX)))

# Roles: what each light is for. Hedron uses them to rebuild the factory looks for any rig (a look says "front left
# red", not "channel 9 = 255"), so these looks work on other people's lights too. Sides come from the stage position.
ROLE = {PAR_L: "front", PAR_R: "front", BAR_L: "bar", BAR_R: "bar", DRUM_L: "back", DRUM_R: "back",
        IGN: "centre", HEAD_L: "head", HEAD_R: "head"}
def side(fi):
    x = FIX[fi].get("x", 0.5)
    return "L" if x < 0.45 else "R" if x > 0.55 else "C"
def sel(fi):
    return {"role": ROLE[fi], "side": side(fi)}
STAGE = "stage"   # a phase that follows the light's place across the stage (left to right), for chases
STANDS = [PAR_L, PAR_R, BAR_L, BAR_R]
PARS_TOP = [PAR_L, PAR_R]
BARS = [BAR_L, BAR_R]
DRUMS = [DRUM_L, DRUM_R]
HEADS = [HEAD_L, HEAD_R]
BACK = DRUMS + HEADS + [IGN]
LEFT = [PAR_L, BAR_L, DRUM_L, HEAD_L]
RIGHT = [PAR_R, BAR_R, DRUM_R, HEAD_R]
CENTRE = [IGN] + DRUMS
PARS = PARS_TOP + DRUMS + [IGN]          # round lights (for pars vs bars splits)
# left to right, for chases
CHASE = [[PAR_L, BAR_L], [HEAD_L], [DRUM_L], [IGN], [DRUM_R], [HEAD_R], [PAR_R, BAR_R]]
CHASE_INDEX = {fi: i for i, group in enumerate(CHASE) for fi in group}


class Look:
    def __init__(self, name, fade_beats=0.5):
        self.name, self.fade_beats = name, fade_beats
        self.values = [0] * 1024   # universe 1 then universe 2
        self.fx = {}
        self.ops = []              # the same look as intent, replayed by Hedron on any rig
        self.quiet = 0             # inside colour(): its channel writes are covered by the colour step

    # channel of a fixture by kind (and which occurrence, for repeated kinds)
    def ch(self, fi, kind, occ=0):
        f = FIX[fi]
        chans = TYPES[f["type"]]["channels"]
        hits = [i for i, k in enumerate(chans) if k == kind]
        if occ >= len(hits):
            return None
        return (f.get("universe", 1) - 1) * 512 + f["address"] - 1 + hits[occ]

    def set(self, fi, kind, v, occ=0):
        c = self.ch(fi, kind, occ)
        if c is not None:
            self.values[c] = max(0, min(255, int(v)))
            if not self.quiet:
                self.ops.append({"op": "set", **sel(fi), "kind": kind, "value": self.values[c]})
        return self

    def effect(self, fi, kind, shape, high, rate, phase=0.0, base=None):
        c = self.ch(fi, kind)
        if c is None:
            return self
        stage = phase == STAGE
        if stage:
            phase = CHASE_INDEX[fi] / len(CHASE)
        if base is not None:
            self.values[c] = base
        self.fx[c] = {"ch": c, "shape": shape, "high": int(high), "rate": rate, "phase": round(phase % 1.0, 4)}
        self.ops.append({"op": "fx", **sel(fi), "kind": kind, "shape": shape, "high": int(high), "rate": rate,
                         "phase": "stage" if stage else round(phase % 1.0, 4), **({"base": base} if base is not None else {})})
        return self

    def colour(self, fixtures, colour, level=255, slot=None):
        """Lights the fixtures in a colour at a dimmer level (0..255). slot ("main", "accent", "neutral"): a song with
        a colour palette shows its colour of that slot instead (the look is about something else than its colour)."""
        r, g, b, w = COLOURS[colour]
        for fi in fixtures:
            self.ops.append({"op": "colour", **sel(fi), "colour": colour, "level": max(0, min(255, int(level))),
                             **({"slot": slot} if slot else {})})
            self.quiet += 1
            self._colour_one(fi, colour, level, r, g, b, w)
            self.quiet -= 1
        return self

    def _colour_one(self, fi, colour, level, r, g, b, w):
        for fi in [fi]:
            chans = TYPES[FIX[fi]["type"]]["channels"]
            self.set(fi, "Dimmer", level)
            if "Colour wheel" in chans:                         # moving head
                self.set(fi, "Colour wheel", WHEEL[colour])
                self.set(fi, "Pan", PAN_CENTRE).set(fi, "Tilt", TILT_UP)
                continue
            has_w = "White" in chans
            if has_w:
                self.set(fi, "Red", r).set(fi, "Green", g).set(fi, "Blue", b).set(fi, "White", w)
            else:
                # RGB-only: whites come from R+G+B
                self.set(fi, "Red", r).set(fi, "Green", g).set(fi, "Blue", b)

    def strobe(self, fixtures, colour, rate, phase=0.0, level=255):
        """Tempo-synced strobe on the dimmer: square for fast rates (always visible at DMX frame rates),
        a short pulse for 1/4 and slower."""
        self.colour(fixtures, colour, level)
        shape = PULSE if rate >= 1.0 else SQUARE
        for fi in fixtures:
            self.effect(fi, "Dimmer", shape, level, rate, phase, base=0)
        return self

    def to_json(self, index):
        return {
            "index": index, "name": self.name, "fadeMs": 0, "fadeBeats": self.fade_beats,
            "values": base64.b64encode(bytes(self.values)).decode(),
            "fx": list(self.fx.values()),
            "spec": self.ops,
        }


looks = [None] * 128

def put(bank, slot, look):
    i = (ord(bank) - ord("A")) * 16 + (slot - 1)
    assert looks[i] is None, f"{bank}{slot} used twice"
    looks[i] = look
    return look

NICE = {"red": "Red", "orange": "Orange", "white": "White", "warm": "Warm white", "sunset": "Sunset",
        "blue": "Blue", "teal": "Teal", "purple": "Purple"}
SIX = ["red", "orange", "white", "blue", "teal", "purple"]

# --- A: solid colours ---------------------------------------------------------------------------
for n, c in enumerate(SIX + ["warm", "sunset"], start=1):
    put("A", n, Look(NICE[c], 0.5).colour(ALL, c))
for n, c in enumerate(SIX, start=9):
    put("A", n, Look(NICE[c] + " low", 1.0).colour(ALL, c, 80))
put("A", 15, Look("Blackout", 0.25))
put("A", 16, Look("Blinder", 0.0).colour(ALL, "white"))

# --- B and C: bases for hit shows. The lights sit low in the song's colour and the drum hits (bump flash pads)
# punch them up to full in that colour; the moving heads carry the movement. One look per song colour.
HIT_COLOURS = ["red", "blue", "orange", "purple", "teal"]
TILT_PILLAR = 128          # straight up along the head's axis with the default calibration (tilt centre)

def heads(lk, colour, level=255, tilt=TILT_PILLAR, pan=PAN_CENTRE, gobo=0, prism=0):
    lk.colour(HEADS, colour, level)
    for fi in HEADS:
        lk.set(fi, "Pan", pan).set(fi, "Tilt", tilt).set(fi, "Gobo", gobo).set(fi, "Prism", prism)
    return lk

for n, c in enumerate(HIT_COLOURS, start=1):
    put("B", n, heads(Look(f"Dark {c}", 1.0).colour(STANDS + DRUMS + [IGN], c, 12), "white", 0))
for n, c in enumerate(HIT_COLOURS, start=6):
    put("B", n, heads(Look(f"Glow {c}", 1.0).colour(STANDS + DRUMS + [IGN], c, 70), "white", 0))
for n, c in enumerate(HIT_COLOURS, start=11):
    put("B", n, heads(Look(f"{NICE[c]} pillars", 1.0).colour(STANDS + DRUMS + [IGN], c, 40), "white"))
put("B", 16, heads(Look("Pillars only", 1.0), "white"))

def gobo_sway(lk):
    """Heads: gobo (four squares) through the rotating prism, tilt swaying over two bars."""
    for i, fi in enumerate(HEADS):
        lk.set(fi, "Gobo", 24).set(fi, "Prism", 170).set(fi, "Pan", 92 if fi == HEAD_L else 164)
        lk.effect(fi, "Tilt", SINE, 150, 8.0, 0.5 * i, base=96)
    return lk

def strobe_sweep(lk, colour):
    """Heads sweep across while strobing in 1/16."""
    lk.colour(HEADS, colour)
    for i, fi in enumerate(HEADS):
        lk.set(fi, "Tilt", 110)
        lk.effect(fi, "Pan", SINE, 200, 8.0, 0.5 * i, base=56)
        lk.effect(fi, "Dimmer", SQUARE, 255, 0.25, 0.0, base=0)
    return lk

for n, c in enumerate(HIT_COLOURS, start=1):
    put("C", n, gobo_sway(Look(f"{NICE[c]} gobo sway", 1.0).colour(STANDS + DRUMS + [IGN], c, 40).colour(HEADS, "white")))
for n, c in enumerate(HIT_COLOURS, start=6):
    put("C", n, strobe_sweep(Look(f"{NICE[c]} strobe sweep", 0.5).colour(STANDS + DRUMS + [IGN], c, 40), c))
for n, c in enumerate(HIT_COLOURS, start=11):
    put("C", n, heads(Look(f"{NICE[c]} wash + pillars", 1.0).colour(STANDS + DRUMS + [IGN], c, 150), "white"))
put("C", 16, Look("Dark white", 1.0).colour(STANDS + DRUMS + [IGN], "white", 12))

# --- D: focus looks (only some lights; also used by the flash pads) ------------------------------
# D1-D5: the bars hit on every quarter and fade down, the rest low in the same colour (one per song colour)
for n, c in enumerate(["red", "blue", "orange", "purple", "teal"], start=1):
    lk = Look(f"{NICE[c]} bars pulse", 0.5).colour(PARS + HEADS, c, 25).colour(BARS, c)
    for fi in BARS:
        lk.effect(fi, "Dimmer", SAW_DOWN, 255, 1.0, 0.0, base=15)
    put("D", n, lk)
put("D", 6, Look("Silhouette white", 0.5).colour(DRUMS, "white"))
put("D", 7, Look("Silhouette red", 0.5).colour(DRUMS, "red"))
put("D", 8, Look("Silhouette blue", 0.5).colour(DRUMS, "blue"))
on_drummer = Look("Heads on drummer", 0.5).colour(HEADS, "white", slot="neutral")
on_drummer.set(HEAD_L, "Pan", 92).set(HEAD_R, "Pan", 164).set(HEAD_L, "Tilt", 200).set(HEAD_R, "Tilt", 200)
put("D", 9, on_drummer)
crowd = Look("Heads crowd blue", 0.5).colour(HEADS, "blue")
crowd.set(HEAD_L, "Pan", 170).set(HEAD_R, "Pan", 86).set(HEAD_L, "Tilt", 60).set(HEAD_R, "Tilt", 60)
put("D", 10, crowd)
put("D", 11, Look("Ignition white", 0.25).colour([IGN], "white"))
put("D", 12, Look("Ignition orange", 0.25).colour([IGN], "orange"))

# --- E: strobes, synced to the tempo (rate in beats: 1 = 1/4 note, 0.5 = 1/8, 0.25 = 1/16) -----
put("E", 1, Look("Strobe 1/4", 0).strobe(ALL, "white", 1.0))
put("E", 2, Look("Strobe 1/8", 0).strobe(ALL, "white", 0.5))
put("E", 3, Look("Strobe 1/16", 0).strobe(ALL, "white", 0.25))
put("E", 5, Look("Red 1/16", 0).strobe(ALL, "red", 0.25))
put("E", 7, Look("Blue 1/16", 0).strobe(ALL, "blue", 0.25))
put("E", 8, Look("Purple 1/8", 0).strobe(ALL, "purple", 0.5))
put("E", 9, Look("Teal 1/8", 0).strobe(ALL, "teal", 0.5))
put("E", 10, Look("Orange 1/8", 0).strobe(ALL, "orange", 0.5))
fast = Look("Fast strobe", 0).colour(ALL, "white")
for fi in ALL:
    fast.set(fi, "Strobe", 240)            # the fixtures' own strobe: fastest, not tempo-synced
police = Look("Red/blue 1/8", 0).strobe(LEFT, "red", 0.5).strobe(RIGHT, "blue", 0.5, phase=0.5).strobe([IGN], "white", 0.5)

# --- F: chases and pulses -------------------------------------------------------------------------
def chase(name, colour, rate=2.0, shape=PULSE):
    lk = Look(name, 0)
    for i, group in enumerate(CHASE):
        lk.colour(group, colour)
        for fi in group:
            lk.effect(fi, "Dimmer", shape, 255, rate, STAGE, base=0)
    return lk

for n, c in enumerate(SIX, start=1):
    put("F", n, chase(f"{NICE[c]} chase", c))

def breathe(name, colour, rate=4.0):
    lk = Look(name, 0.5).colour(ALL, colour)
    for fi in ALL:
        lk.effect(fi, "Dimmer", SINE, 255, rate, 0.0, base=30)
    return lk

for n, c in enumerate(["red", "blue", "purple", "teal", "white"], start=7):
    put("F", n, breathe(f"{NICE[c]} breathe", c))

def beat_hit(name, colour):
    lk = Look(name, 0).colour(ALL, colour)
    for fi in ALL:
        lk.effect(fi, "Dimmer", SAW_DOWN, 255, 1.0, 0.0, base=20)   # bang on the beat, decay
    return lk


def swap(name, a, b):
    """Left and right swap colours every beat (two-beat cycle)."""
    lk = Look(name, 0)
    lk.colour(LEFT, a).colour(RIGHT, b)
    for fi in LEFT:
        lk.effect(fi, "Dimmer", SQUARE, 255, 2.0, 0.0, base=0)
    for fi in RIGHT:
        lk.effect(fi, "Dimmer", SQUARE, 255, 2.0, 0.5, base=0)
    lk.colour([IGN], "white", 120)
    return lk

put("F", 15, swap("L/R swap red/blue", "red", "blue"))
put("F", 16, swap("L/R swap orange/teal", "orange", "teal"))

# --- G: moods -------------------------------------------------------------------------------------
def two_colour_wave(name, a, b, rate=8.0, shape=SINE, fade=2.0):
    """Each light drifts between colour a and b; spread across the stage."""
    lk = Look(name, fade).colour(ALL, a)
    ra, ga, ba, wa = COLOURS[a]
    rb, gb, bb, wb = COLOURS[b]
    for i, group in enumerate(CHASE):
        for fi in group:
            chans = TYPES[FIX[fi]["type"]]["channels"]
            if "Colour wheel" in chans:
                continue
            ph = STAGE
            for kind, va, vb in (("Red", ra, rb), ("Green", ga, gb), ("Blue", ba, bb), ("White", wa, wb)):
                if kind in chans and va != vb:
                    lk.effect(fi, kind, shape, vb, rate, ph, base=va)
    return lk

put("G", 1, two_colour_wave("Fire", "red", "orange", rate=1.0, shape=SMOOTH, fade=1.0))
put("G", 2, two_colour_wave("Ice", "blue", "white", rate=2.0, shape=SMOOTH, fade=1.0))
put("G", 3, two_colour_wave("Ocean", "blue", "teal"))
put("G", 5, two_colour_wave("Galaxy", "purple", "blue"))
put("G", 6, two_colour_wave("Neon", "purple", "teal"))
lightning = Look("Lightning", 1.0).colour(ALL, "blue", 60, slot="main")
for fi in BARS + PARS_TOP:
    lightning.set(fi, "Red", 255).set(fi, "Green", 255).set(fi, "Blue", 255).set(fi, "White", 255)
    lightning.effect(fi, "Dimmer", RANDOM, 255, 0.25, 0.37 * fi, base=0)
put("G", 7, lightning)
heart = Look("Heartbeat", 0).colour(ALL, "red", slot="main")
for fi in ALL:
    heart.effect(fi, "Dimmer", PULSE, 255, 1.0, 0.0 if fi in STANDS else 0.15, base=25)
put("G", 8, heart)
for n, (name, c) in enumerate((("Build-up white", "white"), ("Build-up red", "red")), start=9):
    lk = Look(name, 0).colour(ALL, c)
    for fi in ALL:
        lk.effect(fi, "Dimmer", SAW_UP, 255, 16.0, 0.0, base=0)    # rises over 4 bars, then again
    put("G", n, lk)

def moody(name, colour):
    lk = Look(name, 2.0).colour(ALL, colour, 70).colour(HEADS, colour, 180)
    for fi in HEADS:
        lk.effect(fi, "Pan", SINE, 190, 16.0, 0.0 if fi == HEAD_L else 0.5, base=66)
    return lk

put("G", 11, moody("Moody blue", "blue"))
put("G", 12, moody("Moody purple", "purple"))
spot = Look("Spot drummer", 1.0).colour(ALL, "blue", 40, slot="main").colour(HEADS, "white")
spot.set(HEAD_L, "Pan", 92).set(HEAD_R, "Pan", 164).set(HEAD_L, "Tilt", 200).set(HEAD_R, "Tilt", 200)
put("G", 14, spot)
put("G", 15, Look("Silhouette", 1.0).colour(DRUMS, "white", slot="neutral").colour(HEADS, "white", 0))
put("G", 16, Look("Dark intro", 2.0).colour(ALL, "blue", 35, slot="main"))

# --- H: moving heads -------------------------------------------------------------------------------
def heads_move(lk, colour, mode):
    lk.colour(HEADS, colour)
    for i, fi in enumerate(HEADS):
        ph = 0.5 * i
        if mode == "sweep":
            lk.effect(fi, "Pan", SINE, 196, 8.0, ph, base=60)
        elif mode == "ballyhoo":
            lk.effect(fi, "Pan", SMOOTH, 216, 2.0, ph, base=40)
            lk.effect(fi, "Tilt", SMOOTH, 200, 3.0, ph, base=70)
        elif mode == "circle":
            lk.effect(fi, "Pan", SINE, 176, 4.0, ph, base=80)
            lk.effect(fi, "Tilt", SINE, 176, 4.0, ph + 0.25, base=80)
        elif mode == "drummer":
            lk.set(fi, "Pan", 92 if fi == HEAD_L else 164).set(fi, "Tilt", 200)
        elif mode == "crowd":
            lk.set(fi, "Pan", 170 if fi == HEAD_L else 86).set(fi, "Tilt", 60)
        elif mode == "fan":
            lk.set(fi, "Pan", 40 if fi == HEAD_L else 216).set(fi, "Tilt", 110)
        elif mode == "crowdscan":
            lk.set(fi, "Pan", 170 if fi == HEAD_L else 86)
            lk.effect(fi, "Tilt", TRIANGLE, 120, 8.0, ph, base=40)
    return lk

put("H", 1, heads_move(Look("Sweep on blue", 1.0).colour(ALL, "blue", 120), "white", "sweep"))
put("H", 2, heads_move(Look("Sweep red", 1.0).colour(ALL, "red", 120), "red", "sweep"))
put("H", 3, heads_move(Look("Sweep purple", 1.0).colour(ALL, "purple", 120), "purple", "sweep"))
put("H", 4, heads_move(Look("Ballyhoo white", 0.5).colour(ALL, "white", 140), "white", "ballyhoo"))
put("H", 5, heads_move(Look("Drummer orange", 1.0).colour(ALL, "orange", 140), "white", "drummer"))
put("H", 6, heads_move(Look("Fan out teal", 1.0).colour(ALL, "teal", 140), "white", "fan"))
put("H", 7, heads_move(Look("Crowd scan purple", 1.0).colour(ALL, "purple", 120), "white", "crowdscan"))
gobo = heads_move(Look("Gobos on blue", 1.0).colour(ALL, "blue", 100), "white", "circle")
for fi in HEADS:
    gobo.set(fi, "Gobo", 24)   # measured: 20 four squares, 30 star, 40 flower, 50 cross, 60 split circle, 70 flower 2
put("H", 8, gobo)
# heads only: put these on latching flash pads to layer movement over any colour look
flicker = Look("Heads flicker 1/16", 0).colour(HEADS, "white")
for fi in HEADS:
    flicker.effect(fi, "Dimmer", SQUARE, 255, 0.25, 0.0, base=0)
put("H", 16, flicker)

# --- drift: base looks that breathe; the brightness rolls across the stage, the top pars lean towards a
# neighbouring colour, the heads sway softly. In the free slots E11-E15 (drift) and D13-D16 + E16 (glow drift).
NEIGHBOUR = {"red": "purple", "blue": "purple", "orange": "red", "purple": "blue", "teal": "blue"}
def drift(name, colour, low, high):
    lk = Look(name, 1.0).colour(STANDS + DRUMS + [IGN], colour, low)
    for i, group in enumerate(CHASE):
        for fi in group:
            if fi in HEADS:
                continue
            lk.effect(fi, "Dimmer", SINE, high, 8.0, STAGE, base=low)
    r0, g0, b0, w0 = COLOURS[colour]
    r1, g1, b1, w1 = COLOURS[NEIGHBOUR[colour]]
    for fi in PARS_TOP:
        chans = TYPES[FIX[fi]["type"]]["channels"]
        for kind, a, b in (("Red", r0, r1), ("Green", g0, g1), ("Blue", b0, b1), ("White", w0, w1)):
            if kind in chans and a != b:
                lk.effect(fi, kind, SINE, (a + b) // 2, 16.0, 0.0 if fi == PAR_L else 0.5, base=a)
    lk.colour(HEADS, "white", 70)
    for i, fi in enumerate(HEADS):
        lk.set(fi, "Tilt", 110)
        lk.effect(fi, "Pan", SINE, 170, 16.0, 0.5 * i, base=86)
    return lk

DRIFT_CODES = [f"E{n}" for n in range(11, 16)]
GLOW_DRIFT_CODES = ["D13", "D14", "D15", "D16", "E16"]
for c, code in zip(HIT_COLOURS, DRIFT_CODES):
    put(code[0], int(code[1:]), drift(f"{NICE[c]} drift", c, 10, 80))
for c, code in zip(HIT_COLOURS, GLOW_DRIFT_CODES):
    put(code[0], int(code[1:]), drift(f"{NICE[c]} glow drift", c, 40, 150))

# --- splits: two colours on the stage at once (in slots freed from unused looks: E4, E6, F12-F14, G4, G13) ----
def split(name, a, b, level=150, heads_level=200):
    """Left side colour a, right side colour b; each head in its side's colour, fanned out and swaying slowly."""
    lk = Look(name, 1.0).colour([PAR_L, BAR_L, DRUM_L], a, level).colour([PAR_R, BAR_R, DRUM_R], b, level)
    lk.colour([IGN], a, level // 2)
    lk.colour([HEAD_L], a, heads_level).colour([HEAD_R], b, heads_level)
    for i, fi in enumerate(HEADS):
        lk.set(fi, "Tilt", 120)
        lk.effect(fi, "Pan", SINE, 150 if fi == HEAD_L else 210, 16.0, 0.5 * i, base=46 if fi == HEAD_L else 106)
    return lk

put("E", 4, split("Purple|orange split", "purple", "orange"))
put("E", 6, split("Orange|purple split", "orange", "purple"))
put("G", 4, split("Purple|teal split low", "purple", "teal", level=60, heads_level=0))
cross = Look("Purple pars, orange bars", 1.0).colour(PARS_TOP + DRUMS + [IGN], "purple", 150).colour(BARS, "orange", 200)
put("F", 12, heads(cross, "orange", 200))
backfront = Look("Purple back, orange front", 1.0).colour(DRUMS + [IGN], "purple", 200).colour(STANDS, "orange", 110)
put("F", 13, heads(backfront, "purple", 255, tilt=TILT_PILLAR))
heavy = Look("Heavy strobe purple", 0).colour(PARS_TOP, "purple", 40).colour(BARS, "orange", 15)
heavy.strobe(DRUMS + [IGN], "purple", 0.25).strobe(HEADS, "white", 0.25)
for fi in HEADS:
    heavy.set(fi, "Pan", 92 if fi == HEAD_L else 164).set(fi, "Tilt", 150)
put("F", 14, heavy)
put("G", 13, swap("L/R swap purple/orange", "purple", "orange"))

# more splits, for the other songs' colours (H9-H15, freed from unused heads-only looks)
put("H", 9, split("Teal|red split", "teal", "red"))
put("H", 10, split("Red|teal split", "red", "teal"))
put("H", 11, split("Blue|purple split", "blue", "purple"))
put("H", 12, split("Orange|blue split", "orange", "blue"))
put("H", 13, split("Blue|orange split", "blue", "orange"))
tr = Look("Teal pars, red bars", 1.0).colour(PARS_TOP + DRUMS + [IGN], "teal", 150).colour(BARS, "red", 200)
put("H", 14, heads(tr, "red", 200))
bo = Look("Blue back, orange front", 1.0).colour(DRUMS + [IGN], "blue", 200).colour(STANDS, "orange", 110)
put("H", 15, heads(bo, "orange", 255))

assert all(l is not None for l in looks), [i for i, l in enumerate(looks) if l is None]

def idx(code):
    return (ord(code[0]) - ord("A")) * 16 + int(code[1:]) - 1

# The library's Starter page (Source/LookPreview.cpp, starterLooks): 16 of these looks that make a show on any rig, by
# number. Shows refer to looks by number, so looks never move; if one of these changes what it is, change the
# Starter page with it (and Tests/LookPreviewTests.cpp).
STARTER = {"G16": "Dark intro", "G15": "Silhouette", "B7": "Glow blue", "G12": "Moody purple", "A12": "Blue low",
           "A9": "Red low", "E4": "Purple|orange split", "F8": "Blue breathe", "G9": "Build-up white", "A1": "Red",
           "D1": "Red bars pulse", "F1": "Red chase", "C11": "Red wash + pillars", "E2": "Strobe 1/8", "A16": "Blinder",
           "A15": "Blackout"}
for code, name in STARTER.items():
    assert looks[idx(code)].name == name, f"Starter page: {code} is now {looks[idx(code)].name!r}, not {name!r}"

# --- flash pads -------------------------------------------------------------------------------------
# bump = dimmers only: the lights hit full in whatever colour the look underneath has
FRONT, BACK_HIT = PARS_TOP + BARS, DRUMS + [IGN]
NOT_HEADS = STANDS + DRUMS + [IGN]
DRUM_FOCUS = DRUMS + [IGN] + PARS_TOP     # the hits light the drummer; the bars only join the big moments
# Page 1 (pads 1-8) is what a show needs most, as a lighting designer would lay it out: the drum hits in the part's
# own colour first (bump), then the bigger hits, the blackouts; the blinder and the strobe last (page 3).
# Tools that write pad notes (tools/autoshow) take the numbers from PADS below via autoshow.py's constants.
flashes = [
    # page 1: hits in the part's colour, and the blackouts
    ("Kick", "A3", BACK_HIT, False, True),
    ("Snare", "A3", DRUMS + PARS_TOP, False, True),
    ("Big hit", "A3", DRUM_FOCUS, False, True),
    ("Big hit fade", "A3", NOT_HEADS, False, True),   # fades out over 4 beats after the hit
    ("Swell", "A3", NOT_HEADS, False, True),
    ("Bars hit", "A3", BARS, False, True),
    ("Blackout to the 1", "A15", ALL, False, False),  # a hit on the Timeline holds black until the next downbeat
    ("Blackout", "A15", ALL, False, False),
    # page 2: soft hits that fade out, for flowing parts (the hits travel across the stage), the heads, white accents
    ("Soft left", "A3", [PAR_L, DRUM_L], False, True),
    ("Soft right", "A3", [PAR_R, DRUM_R], False, True),
    ("Soft front", "A3", PARS_TOP, False, True),
    ("Soft back", "A3", BACK_HIT, False, True),
    ("Heads hit", "A3", HEADS, False, True),
    ("Heads swell", "A3", HEADS, False, True),
    ("Heads flicker", "H16", HEADS, False, True),
    ("White front", "A3", FRONT, False, False),
    # page 3: white and colour hits that change the colour (the first two in the song's palette), then the blinder and
    # the strobe
    ("White back", "A3", BACK_HIT, False, False),
    ("Colour hit", "A1", NOT_HEADS, False, False),    # the song's main colour (its palette), red in a song without one
    ("Accent hit", "A4", NOT_HEADS, False, False),    # the song's accent colour, blue in a song without one
    ("Orange hit", "A2", NOT_HEADS, False, False),
    ("Purple hit", "A6", NOT_HEADS, False, False),
    ("Teal hit", "A5", NOT_HEADS, False, False),
    ("Blinder", "A16", ALL, False, False),
    ("Strobe 1/16", "E3", ALL, False, False),
]
PADS = {name: i for i, (name, *_rest) in enumerate(flashes)}
TO_DOWNBEAT = {"Blackout to the 1"}
# the blackouts leave where the moving heads point alone: in the dark they don't swing, so they aren't still
# travelling back when the light comes on
ONLY = {"Blackout to the 1": "look", "Blackout": "look"}
# pads that hit in a colour of the playing song's palette (a song without one: the look's own colour)
PALETTE = {"Colour hit": "main", "Accent hit": "accent"}
RELEASE = {"Big hit fade": 4.0, "Soft left": 0.5, "Soft right": 0.5, "Soft front": 0.5, "Soft back": 0.5,
           "Swell": 2.0, "Heads swell": 2.0}
flash_json = [{"index": i, "name": n, "preset": idx(code), "latch": latch, "fixtures": fx, "selectors": [sel(fi) for fi in fx],
               **({"bump": True} if bump else {}),
               **({"releaseBeats": RELEASE[n]} if n in RELEASE else {}),
               **({"toDownbeat": True} if n in TO_DOWNBEAT else {}),
               **({"palette": PALETTE[n]} if n in PALETTE else {}),
               **({"only": ONLY[n]} if n in ONLY else {})}
              for i, (n, code, fx, latch, bump) in enumerate(flashes)]

# --- an example song -----------------------------------------------------------------------------------
example = {"name": "Example song", "parts": [
    {"label": "Intro", "preset": idx("G16")},
    {"label": "Verse", "preset": idx("B7")},
    {"label": "Pre-chorus", "preset": idx("G9")},
    {"label": "Chorus", "preset": idx("C1")},
    {"label": "Verse 2", "preset": idx("H1")},
    {"label": "Chorus 2", "preset": idx("F1")},
    {"label": "Bridge", "preset": idx("G5")},
    {"label": "Final chorus", "preset": idx("E2")},
    {"label": "Outro", "preset": idx("G15")},
]}

# the setlist: songs made by tools/autoshow (examples/songs/<slug>.json), in examples/setlist.txt order.
# Program change n selects the n-th; the example song is only there while the setlist is empty.
SETLIST = ROOT / "examples" / "setlist.txt"
slugs = [l.strip() for l in SETLIST.read_text().splitlines() if l.strip() and not l.startswith("#")] if SETLIST.exists() else []
songs = []
TITLES = {"whispers-in-the-void": "Whispers in the Void", "in-plain-sight": "In Plain Sight", "silent-thoughts": "Silent Thoughts",
          "end-of-dawn": "End of Dawn", "jekyll-and-hyde": "Jekyll and Hyde", "redshift": "Redshift"}
for slug in slugs:
    f = ROOT / "examples" / "songs" / f"{slug}.json"
    if f.exists():
        song = json.loads(f.read_text())
        songs.append({"name": song["name"], "parts": song["parts"]})
    else:
        # no show yet: keep its place so the program change numbers stay put
        songs.append({"name": TITLES.get(slug, slug.replace("-", " ").title()), "parts": [{"label": "Blackout", "preset": idx("A15")}]})

show = dict(rig)
show["fixtures"] = [dict(f, role=ROLE[i]) for i, f in enumerate(rig["fixtures"])]
# the heads' colour wheel, so a look's "red" finds the red slot (other wheels: their own map, or the nearest colour)
show["types"] = [dict(t, wheel=WHEEL) if "Colour wheel" in t["channels"] else t for t in rig["types"]]
show["presets"] = [l.to_json(i) for i, l in enumerate(looks)]

# parts whose hit lights rest nearly dark between the hits (tools/autoshow/cues.py): a copy of the part's look in
# My looks, counted down from the last slot so the band's own My looks (from the first) stay clear
variants = {}
def resting(preset, rest):
    key = (preset, tuple(sorted(rest.items())))
    if key in variants:
        return variants[key]
    src = show["presets"][preset]
    vals = bytearray(base64.b64decode(src["values"]))
    dims = set()
    for fi, level in rest.items():
        c = Look("").ch(int(fi), "Dimmer")
        if c is not None:
            vals[c] = min(vals[c], int(round(255 * level)))
            dims.add(c)
    index = 255 - len(variants)
    variants[key] = index
    show["presets"].append({"index": index, "name": (src["name"] + " (hits)")[:40], "fadeMs": src["fadeMs"],
                            "fadeBeats": src["fadeBeats"], "values": base64.b64encode(bytes(vals)).decode(),
                            "fx": [f for f in src["fx"] if f["ch"] not in dims]})
    return index
for song in songs:
    for part in song["parts"]:
        if part.get("rest"):
            part["preset"] = resting(part["preset"], part.pop("rest"))
show["flashes"] = flash_json
show["songs"] = songs or [example]
OUT.write_text(json.dumps(show, indent=1))
print(f"wrote {OUT.relative_to(ROOT)}: {len(looks)} looks, {len(flash_json)} flashes, "
      f"{len(songs) if songs else 1} song(s): {', '.join(s['name'] for s in show['songs'])}")
