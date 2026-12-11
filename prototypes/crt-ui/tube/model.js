/* Hedron UI, tube prototype: what is shown. A made-up set, a playback clock and the actions the UI can take.
   No real audio, lights or files, and nothing here knows how anything looks. */
(() => {
'use strict';
const M = window.M = {};
const clamp = M.clamp = (v, a, b) => Math.max(a, Math.min(b, v));
const hex = M.hex = h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16));

/* ---- data */
const LOOKS = [
  ['Dark intro', 'dark', '#2a4cff', '#000000', 0.25, 'calm'], ['Silhouette', 'sil', '#ffffff', '#000000', 0.6, 'calm'],
  ['Calm blue', 'solid', '#2a5cff', '#2a5cff', 0.45, 'calm'], ['Calm purple', 'solid', '#8a3cff', '#8a3cff', 0.45, 'calm'],
  ['Verse blue', 'two', '#1f6bff', '#19d3ff', 0.65, 'colour'], ['Verse red', 'two', '#ff2a1f', '#ff7a1a', 0.65, 'colour'],
  ['Two colors', 'two', '#ff2a6a', '#2a7bff', 0.75, 'colour'], ['Breathing', 'breathe', '#19d3ff', '#2a5cff', 0.7, 'calm'],
  ['Build-up', 'build', '#ff7a1a', '#ffd21a', 1, 'hits'], ['Chorus red', 'two', '#ff1a1a', '#ffffff', 0.95, 'hits'],
  ['Chorus hit', 'hit', '#ff3a1a', '#ffb01a', 1, 'hits'], ['Chase', 'chase', '#19ffb0', '#1a6bff', 1, 'hits'],
  ['Big chorus', 'hit', '#ffffff', '#ff1a4a', 1, 'hits'], ['Strobe peak', 'strobe', '#ffffff', '#ffffff', 1, 'strobe'],
  ['Blinder', 'blinder', '#fff0d0', '#fff0d0', 1, 'hits'], ['Blackout', 'off', '#000000', '#000000', 0, 'calm'],
].map((l, i) => ({ id: i, name: l[0], kind: l[1], a: l[2], b: l[3], level: l[4], mood: l[5] }));
const look = n => LOOKS.find(l => l.name === n);

const SHAPE = [ // a song's parts: name, length in bars, look
  ['Count-in', 2, 'Blackout'], ['Intro', 8, 'Dark intro'], ['Verse 1', 16, 'Verse blue'], ['Build', 4, 'Build-up'],
  ['Chorus 1', 8, 'Chorus red'], ['Verse 2', 16, 'Two colors'], ['Chorus 2', 8, 'Chorus hit'], ['Bridge', 8, 'Breathing'],
  ['Breakdown', 8, 'Chase'], ['Blast', 4, 'Strobe peak'], ['Final chorus', 12, 'Big chorus'], ['Outro', 6, 'Silhouette'],
];
const SONGS = [
  ['Whispers in the Void', 92, 'wait'], ['Blutmond', 140, 'go'], ['Nachtfalter', 120, 'wait'],
  ['MAGA Quark', 168, 'wait'], ['Aschewind', 104, 'go'], ['Kaltes Licht', 128, 'wait'],
].map((s, si) => {
  let bar = 0;
  const parts = SHAPE.map((p, i) => {
    const bars = p[1] + (i > 1 && (si + i) % 3 === 0 ? 4 : 0);
    const part = { name: p[0], bar, bars, look: look(si % 2 && p[2] === 'Verse blue' ? 'Verse red' : p[2]) };
    bar += bars; return part;
  });
  return { name: s[0], bpm: s[1], after: s[2], parts, bars: bar, beats: bar * 4, len: bar * 4 * 60 / s[1] };
});

const FIX = [];
const fx = (name, group, x, y) => FIX.push({ id: FIX.length, name, group, x, y });
[0.22, 0.4, 0.6, 0.78].forEach((x, i) => fx('Back ' + (i + 1), 'back', x, 0.13));
fx('Head L', 'head', 0.08, 0.15); fx('Head R', 'head', 0.92, 0.15);
fx('Blinder L', 'blind', 0.31, 0.2); fx('Blinder R', 'blind', 0.69, 0.2);
fx('Drum L', 'drum', 0.43, 0.5); fx('Drum R', 'drum', 0.57, 0.5);
fx('Bar L', 'bar', 0.16, 0.56); fx('Bar R', 'bar', 0.84, 0.56);
[0.2, 0.4, 0.6, 0.8].forEach((x, i) => fx('Front ' + (i + 1), 'front', x, 0.92));

const PADS = [
  ['Kick', 'B', ['drum', 'front'], null], ['Snare', 'B', ['back'], null], ['Big hit', 'B', null, null],
  ['Big hit fade', 'BF', null, null], ['Swell', 'F', null, '#ffb060'], ['Bars hit', '', ['bar'], '#ffffff'],
  ['Blackout to the 1', 'D', null, '#000000'], ['Blackout', 'L', null, '#000000'],
  ['Soft left', 'F', ['head', 'bar'], '#ffd9a0'], ['Soft right', 'F', ['head', 'bar'], '#ffd9a0'], ['Soft front', 'F', ['front'], '#ffd9a0'],
  ['Soft back', 'F', ['back'], '#ffd9a0'], ['Heads cross', 'P', ['head'], '#ffffff'], ['Heads red', 'C', ['head'], '#ff2010'],
  ['Gobo star', 'G', ['head'], '#ffffff'], ['White front', '', ['front'], '#ffffff'],
  ['White back', '', ['back'], '#ffffff'], ['Color hit', '', null, '#ff2a1f'], ['Accent hit', '', null, '#2a7bff'], ['Orange hit', '', null, '#ff7a1a'],
  ['Purple hit', '', null, '#9a3cff'], ['Teal hit', '', null, '#19d3b0'], ['Blinder', '', ['blind', 'back'], '#fff0d0'], ['Strobe 1/16', 'L', null, '#ffffff'],
].map((p, i) => ({ id: i, name: p[0], flags: p[1], groups: p[2], colour: p[3] }));

const TRACKS = [
  ['Backing track', 'Backing track', 'Main L/R + in-ears', 0.74], ['Samples', 'Samples', 'Main L/R + in-ears', 0.7],
  ['Click', 'Click', 'In-ears only (out 5)', 0.62], ['Guide', 'Cues', 'In-ears only (out 6)', 0.66],
  ['Helix Jan', 'MIDI device', 'Helix Floor (USB)', null], ['Helix Rene', 'MIDI device', 'HX Stomp (USB)', null],
].map((t, i) => ({ id: i, name: t[0], role: t[1], where: t[2], vol: t[3], mute: false }));
const OUTS = ['Main L', 'Main R', 'Sub', 'IEM Jan', 'IEM Rene', 'IEM Tom', 'IEM Kai', 'Click', 'Cues'];
const CHANS = [
  ['Kick', '#ff4a3a'], ['Snare', '#ff4a3a'], ['Tom 1', '#ff4a3a'], ['Tom 2', '#ff4a3a'], ['Floor', '#ff4a3a'], ['OH L', '#ff9a3a'],
  ['OH R', '#ff9a3a'], ['Bass', '#b06cff'], ['Gtr Jan', '#3aa0ff'], ['Gtr Rene', '#3aa0ff'], ['Vox Jan', '#3ae07a'], ['Vox Rene', '#3ae07a'],
  ['Backing L', '#e0e0e0'], ['Backing R', '#e0e0e0'], ['Click', '#ffe03a'], ['Cues', '#ffe03a'],
].map((c, i) => ({ id: i, name: c[0], colour: c[1] }));
const MIXES = ['MAIN', 'IEM Jan', 'IEM Rene', 'IEM Tom', 'IEM Kai'];
const EDIT = [['Dimmer', '#ffffff', 1], ['Red', '#ff3020', 1], ['Green', '#30e050', 0.1], ['Blue', '#3060ff', 0.1], ['White', '#fff4e0', 0.6], ['Strobe', '#aaaaaa', 0]];
const FXS = ['No effect', 'Sine', 'Triangle', 'Saw', 'Square', 'Pulse', 'Random'];
const SAMPLES = ['Intro drone', 'Thunder', 'Reverse cym', 'Sub drop', 'Crowd loop', 'Bell', '', ''];
const ROWS = [ // timeline: groups of pad rows
  ['All lights', ['Big hit', 'Blackout to the 1', 'Blinder', 'Strobe 1/16']], ['Drum', ['Kick', 'Snare']],
  ['Back', ['Bars hit', 'White back', 'Swell']], ['Heads', ['Heads cross', 'Heads red', 'Gobo star']],
];
// the tube's colors: id, the phosphor's name, color, phosphor type, and the name of the color monitor's theme
const PHOS = [
  ['amber', 'Amber', '#ffb000', 'P3', 'Marquee'], ['deep', 'Deep amber', '#ff8a00', 'P134', 'Ember'], ['red', 'Red-orange', '#ff5a2a', 'P27', 'Magma'], ['yellow', 'Yellow-green', '#d8ff5a', 'P28', 'Citron'],
  ['green', 'Green', '#41ff70', 'P1', 'Terminal'], ['soft', 'Soft green', '#8cff7a', 'P39', 'Meadow'], ['sea', 'Blue-green', '#4dffa6', 'P31', 'Lagoon'], ['cyan', 'Cyan', '#4fe6e6', 'P15', 'Glacier'],
  ['blue', 'Blue', '#6fb6ff', 'P11', 'Skyline'], ['violet', 'Violet', '#9d8cff', 'P16', 'Ultraviolet'], ['white', 'Cool white', '#dfe7ff', 'P4', 'Moonlight'], ['neutral', 'Neutral white', '#f2f2ea', 'P45', 'Chalk'], ['paper', 'Paper white', '#ffe6bd', 'P104', 'Parchment']];
const D = M.D = { LOOKS, SONGS, FIX, PADS, TRACKS, OUTS, CHANS, MIXES, EDIT, FXS, SAMPLES, ROWS, PHOS, setName: 'Winter tour 2026', place: 'Rehearsal X32' };

function rnd(seed) { let s = seed * 9301 + 49297; return () => (s = (s * 9301 + 49297) % 233280) / 233280; }
SONGS.forEach((song, si) => { // the flashes drawn on the timeline, made up from the song's shape
  const r = rnd(si + 3), out = [], add = (pad, beat, len) => out.push({ pad, beat, len });
  song.parts.forEach((p, pi) => {
    const b0 = p.bar * 4, n = p.bars * 4, k = p.look.kind;
    if (pi > 1) add('Big hit', b0, 1);
    if (k === 'hit' || k === 'two' || k === 'chase') for (let b = 0; b < n; b++) {
      if (b % 2 === 0 && (k !== 'two' || p.look.level > 0.7 || b % 4 === 0)) add('Kick', b0 + b, 0.3);
      if (b % 4 === 2) add('Snare', b0 + b, 0.3);
    }
    if (k === 'build') { for (let b = 0; b < n; b += 0.5) add('Snare', b0 + b, 0.2); add('Swell', b0, n); add('Blackout to the 1', b0 + n - 1, 1); }
    if (k === 'strobe') add('Strobe 1/16', b0, n);
    if (k === 'hit') { add('Blinder', b0, 2); for (let b = 0; b < n; b += 8) add('Bars hit', b0 + b, 1); add('Heads cross', b0, n); }
    if (k === 'breathe') { add('Gobo star', b0, n); add('Heads red', b0 + n / 2, n / 2); }
    if (k === 'chase') for (let b = 0; b < n; b += 4) add('White back', b0 + b + (r() > 0.5 ? 3 : 2), 0.5);
  });
  song.hits = out;
});

/* ---- state */
const DEFAULTS = { mode: 'colour', phosphor: 'amber', crt: true, contrast: 1, bright: 1, scan: 0.5, soft: 0.5, grille: 0.5, glow: 0.5, glowSize: 0.5, flicker: 0.5, hue: 0.08, sat: 0.8 };
const S = M.S = Object.assign({
  tab: 'show', song: 0, playing: false, pos: 0, blackout: false, brightness: 0.8, still: false,
  library: false, libPage: 'starter', mood: 'all', selLook: -1, padPage: 0, fix: [12, 13, 14, 15], held: {},
  mix: 1, mixPage: 0, master: MIXES.map(() => 0.75), allvol: 0.75, metro: true, metroVol: 0.6, cues: true, cueVol: 0.64, limiter: true,
  editTracks: false, tool: 'select', follow: true, grid: '1/4', zoom: 5, scroll: 0, tlMode: 'lights',
  sends: MIXES.map((m, mi) => CHANS.map((c, ci) => clamp(0.5 + 0.3 * Math.sin(mi * 7 + ci * 1.7), 0.1, 0.9))),
  mutes: MIXES.map(() => ({})), edit: EDIT.map(e => e[2]), fxOf: EDIT.map((e, i) => i === 0 ? 1 : 0), sampleHit: {},
}, DEFAULTS);
M.resetLook = () => { Object.assign(S, DEFAULTS); M.save(); };
M.save = () => { try { const o = {}; for (const k in DEFAULTS) o[k] = S[k]; localStorage.setItem('hedron-tube-2', JSON.stringify(o)); } catch (e) { } };
M.load = () => {
  try { Object.assign(S, JSON.parse(localStorage.getItem('hedron-tube-2') || '{}')); } catch (e) { }
  // #tab=mixer&play=1&pos=120&library=1 opens the prototype in that state (for screenshots and links)
  new URLSearchParams(location.hash.slice(1)).forEach((v, k) => { if (k === 'play') S.playing = v === '1'; else if (k === 'pad') S.held[v] = 1; else if (k === 'still' || k === 'library' || k === 'crt') S[k] = v === '1'; else S[k] = isNaN(+v) ? v : +v; });
  if (S.mode === 'color') S.mode = 'colour';
};

const song = M.song = () => SONGS[S.song];
const partIndex = M.partIndex = () => { const bar = S.pos / 4, ps = song().parts; let i = 0; while (i + 1 < ps.length && ps[i + 1].bar <= bar) i++; return i; };
M.dB = v => v < 0.004 ? '-inf' : (v >= 0.75 ? (v - 0.75) * 40 : -60 * Math.pow(1 - v / 0.75, 1.6)).toFixed(1).replace(/^(\d)/, '+$1').replace('+0.0', '0.0');
const mmss = M.mmss = (sec, tenths) => { const m = Math.floor(sec / 60), s = sec - m * 60; return String(m).padStart(2, '0') + ':' + (tenths ? (Math.floor(s * 10) / 10).toFixed(1).padStart(4, '0') : String(Math.floor(s)).padStart(2, '0')); };
M.text = {
  time: () => mmss(S.pos * 60 / song().bpm, true), bar: () => (Math.floor(S.pos / 4) + 1) + '.' + (Math.floor(S.pos % 4) + 1),
  next: () => { const p = song().parts[partIndex() + 1]; return p ? p.name : (SONGS[S.song + 1] ? SONGS[S.song + 1].name : 'End of the set'); },
  nextin: () => { const p = song().parts[partIndex() + 1]; return p ? Math.max(1, Math.ceil(p.bar - S.pos / 4)) + ' bars' : ''; },
  total: () => SONGS.length + ' songs, ' + mmss(SONGS.reduce((a, s) => a + s.len, 0)),
  mixKind: () => S.mix === 0 ? 'Main volume' : MIXES[S.mix].replace('IEM ', '') + "'s volume",
  selection: () => { const n = S.fix.length; return n === 0 ? 'No lights selected' : n === FIX.length ? 'All ' + n + ' lights' : n <= 2 ? S.fix.map(i => FIX[i].name).join(', ') : n + ' lights: ' + FIX[S.fix[0]].name + ' ...'; },
};

/* ---- what the lights do (made up) */
function lookAt(l, f, beat, prog) { // -> [r, g, b, level]
  const front = f.group === 'front' || f.group === 'bar', a = hex(l.a), b = hex(l.b); let c = front ? a : b, v = l.level;
  switch (l.kind) {
    case 'off': v = 0; break;
    case 'dark': v = f.group === 'front' ? 0.22 : f.group === 'back' ? 0.1 : 0; c = a; break;
    case 'sil': v = f.group === 'back' || f.group === 'head' ? 0.7 : 0; c = a; break;
    case 'solid': c = a; if (f.group === 'blind') v = 0; break;
    case 'two': if (f.group === 'blind') v = 0; break;
    case 'breathe': v = (0.3 + 0.55 * (0.5 + 0.5 * Math.sin(beat * Math.PI / 2 + f.x * 3))) * (f.group === 'blind' ? 0 : 1); break;
    case 'build': v = (0.2 + 0.8 * prog) * (f.group === 'blind' ? prog * prog : 1); c = prog > 0.6 ? b : a; break;
    case 'hit': v = (1 - 0.55 * (beat % 1)) * (f.group === 'blind' ? 0.25 : 1); break;
    case 'chase': v = Math.max(0.08, 1 - 3 * Math.abs(((beat * 2 + f.id * 1.0) % 8) / 8 - 0.12)); c = f.id % 2 ? a : b; break;
    case 'strobe': v = (beat * 4) % 1 < 0.35 ? 1 : 0; c = a; break;
    case 'blinder': c = a; v = 1; break;
  }
  return [c[0], c[1], c[2], clamp(v, 0, 1)];
}
M.lookAt = lookAt;
M.fixtureNow = f => {
  const pi = partIndex(), p = song().parts[pi], prog = clamp((S.pos / 4 - p.bar) / p.bars, 0, 1);
  let c = lookAt(S.selLook >= 0 && !S.playing ? LOOKS[S.selLook] : p.look, f, S.pos, prog);
  for (const id in S.held) { // flash pads on top
    const pad = PADS[id];
    if (pad.groups && !pad.groups.includes(f.group)) continue;
    if (pad.colour === '#000000') c = [0, 0, 0, 0];
    else if (pad.name === 'Strobe 1/16') c = [255, 255, 255, (performance.now() / 60) % 2 < 1 ? 1 : 0];
    else if (pad.colour) { const h = hex(pad.colour); c = [h[0], h[1], h[2], 1]; }
    else c = c[3] < 0.05 ? [255, 255, 255, 1] : [c[0], c[1], c[2], 1];
  }
  c[3] *= S.blackout ? 0 : S.brightness;
  return c;
};

/* ---- actions */
const jump = M.jump = beats => { S.pos = clamp(beats, 0, song().beats - 0.01); };
M.act = {
  tab: v => { if (S.tab !== v) { S.tab = v; M.tabAt = performance.now(); } },
  play: () => { S.playing = !S.playing; if (S.playing) S.selLook = -1; },
  song: i => { if (i !== S.song) { S.song = i; S.pos = 0; S.scroll = 0; } },
  playSong: i => { if (i === S.song && S.playing) S.playing = false; else { S.song = i; S.pos = 0; S.scroll = 0; S.playing = true; S.selLook = -1; } },
  stepSong: d => { const n = clamp(S.song + d, 0, SONGS.length - 1); if (d < 0 && S.pos > song().bpm / 60) S.pos = 0; else if (n !== S.song) { S.song = n; S.pos = 0; } S.scroll = 0; },
  part: i => { jump(song().parts[i].bar * 4); S.selLook = -1; },
  stepPart: d => { const i = clamp(partIndex() + d, 0, song().parts.length - 1); jump(song().parts[i].bar * 4); S.selLook = -1; },
  look: i => { S.selLook = S.selLook === i ? -1 : i; },
  fx: i => { S.fxOf[i] = (S.fxOf[i] + 1) % FXS.length; },
  mute: i => { S.mutes[S.mix][i] = !S.mutes[S.mix][i]; }, trackMute: i => { TRACKS[i].mute = !TRACKS[i].mute; },
  nudge: (i, d) => { S.sends[S.mix][i] = clamp(S.sends[S.mix][i] + d * 0.02, 0, 1); },
  fixAll: () => { S.fix = S.fix.length === FIX.length ? [] : FIX.map(f => f.id); }, fixGroup: g => { S.fix = FIX.filter(f => f.group === g).map(f => f.id); },
  fixPick: (id, add) => { if (id < 0) { if (!add) S.fix = []; } else if (add) S.fix = S.fix.includes(id) ? S.fix.filter(i => i !== id) : S.fix.concat(id); else S.fix = [id]; },
  padDown: id => { const p = PADS[id]; if (p.flags.includes('L')) { if (S.held[id]) delete S.held[id]; else S.held[id] = 1; } else S.held[id] = 1; },
  padUp: id => { for (const k in S.held) if (!PADS[k].flags.includes('L') && (id === undefined || +k === id)) delete S.held[k]; },
};

/* ---- clock, and levels that move like music */
const lv = M.out = OUTS.map(() => 0), cl = M.chan = CHANS.map(() => 0);
M.tick = (dt, now) => {
  if (S.playing) {
    S.pos += dt * song().bpm / 60;
    if (S.pos >= song().beats) { // the song's end: go on, or wait for PLAY
      const go = song().after === 'go' && S.song + 1 < SONGS.length;
      if (S.song + 1 < SONGS.length) { S.song++; S.pos = 0; S.scroll = 0; } else S.pos = song().beats - 0.01;
      S.playing = go;
    }
  }
  const ph = 1 - (S.pos % 1), t = now / 1000, loud = song().parts[partIndex()].look.level;
  OUTS.forEach((o, i) => {
    const target = S.playing ? (i >= 7 ? 0.75 * ph * ph : (0.45 + 0.4 * loud) * (0.7 + 0.3 * Math.abs(Math.sin(t * (3 + i * 0.7)) * Math.sin(t * 1.3 + i))) * (0.75 + 0.25 * ph)) * (S.allvol / 0.75) : 0;
    lv[i] = target > lv[i] ? target : Math.max(target, lv[i] - dt * 0.9);
  });
  CHANS.forEach((c, i) => {
    const target = S.playing && !S.mutes[S.mix][i] ? S.sends[S.mix][i] * (i < 5 ? ph * ph * (i % 2 ? 0.7 : 1) : 0.55 + 0.45 * Math.abs(Math.sin(t * (2 + i * 0.9)) * Math.sin(t * 0.7 + i * 2))) : 0;
    cl[i] = target > cl[i] ? target : Math.max(target, cl[i] - dt * 1.2);
  });
};
})();
