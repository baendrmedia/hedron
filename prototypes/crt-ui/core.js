/* Hedron UI prototypes: the shared engine.
   Fake set data, a playback clock, and the pieces every direction needs (lists, sliders, the stage view, the
   timeline). Each direction (v1, v2, v3) brings its own page structure, styling and extras; nothing here decides
   how anything looks. No real audio, lights or files: this only shows how the interface could look and feel. */
(function () {
'use strict';
const H = window.H = { theme: {}, hooks: {} };
const $$ = (s, r) => Array.from((r || document).querySelectorAll(s));
const clamp = (v, a, b) => Math.max(a, Math.min(b, v));
const esc = s => String(s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const hex = h => [1, 3, 5].map(i => parseInt(h.slice(i, i + 2), 16));

/* ------------------------------------------------------------------ data */
const LOOKS = [
  ['Dark intro', 'dark', '#2a4cff', '#000000', 0.25, 'calm'], ['Silhouette', 'sil', '#ffffff', '#000000', 0.6, 'calm'],
  ['Calm blue', 'solid', '#2a5cff', '#2a5cff', 0.45, 'calm'], ['Calm purple', 'solid', '#8a3cff', '#8a3cff', 0.45, 'calm'],
  ['Verse blue', 'two', '#1f6bff', '#19d3ff', 0.65, 'colour'], ['Verse red', 'two', '#ff2a1f', '#ff7a1a', 0.65, 'colour'],
  ['Two colours', 'two', '#ff2a6a', '#2a7bff', 0.75, 'colour'], ['Breathing', 'breathe', '#19d3ff', '#2a5cff', 0.7, 'calm'],
  ['Build-up', 'build', '#ff7a1a', '#ffd21a', 1, 'hits'], ['Chorus red', 'two', '#ff1a1a', '#ffffff', 0.95, 'hits'],
  ['Chorus hit', 'hit', '#ff3a1a', '#ffb01a', 1, 'hits'], ['Chase', 'chase', '#19ffb0', '#1a6bff', 1, 'hits'],
  ['Big chorus', 'hit', '#ffffff', '#ff1a4a', 1, 'hits'], ['Strobe peak', 'strobe', '#ffffff', '#ffffff', 1, 'strobe'],
  ['Blinder', 'blinder', '#fff0d0', '#fff0d0', 1, 'hits'], ['Blackout', 'off', '#000000', '#000000', 0, 'calm'],
].map((l, i) => ({ id: i, name: l[0], kind: l[1], a: l[2], b: l[3], level: l[4], mood: l[5], slot: 'A' + (i + 1) }));
const look = n => LOOKS.find(l => l.name === n);

const SHAPE = [ // a song's parts: name, length in bars, look
  ['Count-in', 2, 'Blackout'], ['Intro', 8, 'Dark intro'], ['Verse 1', 16, 'Verse blue'], ['Build', 4, 'Build-up'],
  ['Chorus 1', 8, 'Chorus red'], ['Verse 2', 16, 'Two colours'], ['Chorus 2', 8, 'Chorus hit'], ['Bridge', 8, 'Breathing'],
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
  ['White back', '', ['back'], '#ffffff'], ['Colour hit', '', null, '#ff2a1f'], ['Accent hit', '', null, '#2a7bff'], ['Orange hit', '', null, '#ff7a1a'],
  ['Purple hit', '', null, '#9a3cff'], ['Teal hit', '', null, '#19d3b0'], ['Blinder', '', ['blind', 'back'], '#fff0d0'], ['Strobe 1/16', 'L', null, '#ffffff'],
].map((p, i) => ({ id: i, name: p[0], flags: p[1], groups: p[2], colour: p[3], note: ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'][i % 12] + (7 + Math.floor(i / 12)) }));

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
H.data = { LOOKS, SONGS, FIX, PADS, TRACKS, OUTS, CHANS, MIXES, EDIT, FXS, SAMPLES, ROWS, setName: 'Winter tour 2026', place: 'Rehearsal X32' };

function rnd(seed) { let s = seed * 9301 + 49297; return () => (s = (s * 9301 + 49297) % 233280) / 233280; }
function hitsFor(si) { // the flashes drawn on the timeline, made up from the song's shape
  const song = SONGS[si], r = rnd(si + 3), out = [], add = (pad, beat, len) => out.push({ pad, beat, len });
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
  return out;
}
SONGS.forEach((s, i) => s.hits = hitsFor(i));

/* ------------------------------------------------------------------ state */
const S = H.state = {
  tab: 'show', song: 0, playing: false, pos: 0, blackout: false, brightness: 0.8, crt: true, mode: 'mono', phosphor: 'amber', custom: '#ff9d2e', contrast: 1, scan: 0.5, pitch: 0, glow: 0.5,
  library: false, libPage: 'starter', mood: 'all', selLook: -1, padPage: 0, fix: [12, 13, 14, 15], held: {},
  mix: 1, mixPage: 0, master: MIXES.map(() => 0.75), allvol: 0.75, metro: true, metroVol: 0.6, cues: true, cueVol: 0.64, limiter: true,
  editTracks: false, tool: 'select', follow: true, grid: '1/4', zoom: 9, scroll: 0, tlMode: 'lights',
  sends: MIXES.map((m, mi) => CHANS.map((c, ci) => clamp(0.5 + 0.3 * Math.sin(mi * 7 + ci * 1.7), 0.1, 0.9))),
  mutes: MIXES.map(() => ({})), edit: EDIT.map(e => e[2]), fxOf: EDIT.map((e, i) => i === 0 ? 1 : 0),
};
const song = () => SONGS[S.song];
function partIndex() { const bar = S.pos / 4, ps = song().parts; let i = 0; while (i + 1 < ps.length && ps[i + 1].bar <= bar) i++; return i; }
H.song = song; H.partIndex = partIndex;

const dB = v => v < 0.004 ? '-inf' : (v >= 0.75 ? (v - 0.75) * 40 : -60 * Math.pow(1 - v / 0.75, 1.6)).toFixed(1).replace(/^(\d)/, '+$1').replace('+0.0', '0.0');
const mmss = (sec, tenths) => { const m = Math.floor(sec / 60), s = sec - m * 60; return String(m).padStart(2, '0') + ':' + (tenths ? s.toFixed(1).padStart(4, '0') : String(Math.floor(s)).padStart(2, '0')); };
H.fmt = { dB, mmss };

/* sliders: one model for every value that is dragged */
const sliders = {
  brightness: { get: () => S.brightness, set: v => S.brightness = v, text: v => Math.round(v * 100) + '%', def: 1 },
  contrast: { get: () => S.contrast, set: v => S.contrast = v, text: v => Math.round(v * 100) + '%', def: 1 },
  scan: { get: () => S.scan, set: v => S.scan = v, text: v => Math.round(v * 100) + '%', def: 0.5 },
  glow: { get: () => S.glow, set: v => S.glow = v, text: v => Math.round(v * 100) + '%', def: 0.5 },
  allvol: { get: () => S.allvol, set: v => S.allvol = v, text: dB, def: 0.75 },
  master: { get: () => S.master[S.mix], set: v => S.master[S.mix] = v, text: dB, def: 0.75 },
  metroVol: { get: () => S.metroVol, set: v => S.metroVol = v, text: dB, def: 0.75 },
  cueVol: { get: () => S.cueVol, set: v => S.cueVol = v, text: dB, def: 0.75 },
  ch: { get: i => S.sends[S.mix][i], set: (v, i) => S.sends[S.mix][i] = v, text: dB, def: 0.75 },
  track: { get: i => TRACKS[i].vol, set: (v, i) => TRACKS[i].vol = v, text: dB, def: 0.75 },
  edit: { get: i => S.edit[i], set: (v, i) => S.edit[i] = v, text: v => String(Math.round(v * 255)), def: 0 },
};
function sliderOf(el) { const [k, i] = el.dataset.slider.split(':'); return { m: sliders[k], i: +i }; }
function paintSlider(el, flash) {
  const { m, i } = sliderOf(el), v = m.get(i);
  el.style.setProperty('--v', v.toFixed(4));
  el.setAttribute('aria-valuenow', Math.round(v * 100)); el.setAttribute('aria-valuetext', m.text(v));
  const row = el.closest('[data-row]') || el.parentElement, val = row && row.querySelector('[data-val]');
  if (val && val.textContent !== m.text(v)) { val.textContent = m.text(v); if (flash) touch(val); }
  if (H.hooks.slider) H.hooks.slider(el, v);
}
H.paintSliders = () => $$('[data-slider]').forEach(e => paintSlider(e));
function setSlider(el, v, flash) { const { m, i } = sliderOf(el); m.set(clamp(v, 0, 1), i); $$('[data-slider="' + el.dataset.slider + '"]').forEach(e => paintSlider(e, flash)); }
/* "this value just changed": directions style .fresh (phosphor decay, a blue-white flash, ...) */
function touch(el) { el.classList.remove('fresh'); void el.offsetWidth; el.classList.add('fresh'); }
H.touch = touch;

/* ------------------------------------------------------------------ what the lights do (fake) */
function lookAt(l, f, beat, prog) { // -> [r,g,b,level]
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
function fixtureNow(f, beat) {
  const pi = partIndex(), p = song().parts[pi], prog = clamp((S.pos / 4 - p.bar) / p.bars, 0, 1);
  let c = lookAt(S.selLook >= 0 && !S.playing ? LOOKS[S.selLook] : p.look, f, beat, prog);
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
}
H.fixtureNow = fixtureNow; H.lookAt = lookAt;

/* the stage view: true colours, the same in every direction; only its frame and the line colours are themed */
function drawStage(cv, colourOf, o) {
  o = Object.assign({ line: 'rgba(255,255,255,.28)', select: '#ffffff', vector: false, mini: false, floor: true }, H.theme.stage, o);
  const dpr = o.mini ? 1 : H.cvScale || Math.min(2, window.devicePixelRatio || 1), w = cv.clientWidth, h = cv.clientHeight;
  if (!w || !h) return;
  if (cv.width !== Math.round(w * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
  const g = cv.getContext('2d'); g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, h);
  const X = x => w * (0.04 + x * 0.92), Y = y => h * (0.05 + y * 0.9), u = Math.min(w, h * 1.7) / 100;
  g.lineWidth = o.mini ? 0.75 : 1; g.strokeStyle = o.line;
  if (o.floor) { // truss, stage edge, drum riser
    g.beginPath(); g.moveTo(X(0.03), Y(0.13)); g.lineTo(X(0.97), Y(0.13)); g.moveTo(X(0), Y(0.99)); g.lineTo(X(0.1), Y(0.3)); g.lineTo(X(0.9), Y(0.3)); g.lineTo(X(1), Y(0.99)); g.stroke();
    if (!o.mini) {
      g.beginPath(); g.ellipse(X(0.5), Y(0.58), u * 7, u * 3.2, 0, 0, 7); g.stroke();
      [[-4.5, -1.5, 2.2], [0, -2.6, 2.6], [4.5, -1.5, 2.2], [0, 1.4, 3.4]].forEach(d => { g.beginPath(); g.ellipse(X(0.5) + d[0] * u, Y(0.58) + d[1] * u * 0.9, d[2] * u * 0.6, d[2] * u * 0.36, 0, 0, 7); g.stroke(); });
    }
  }
  g.globalCompositeOperation = 'lighter';
  const t = performance.now() / 1000;
  FIX.forEach(f => {
    const c = colourOf(f), v = c[3]; if (v < 0.01) return;
    const x = X(f.x), y = Y(f.y), rgb = c[0] + ',' + c[1] + ',' + c[2], col = a => 'rgba(' + rgb + ',' + (a * v).toFixed(3) + ')';
    if (f.group === 'blind' || f.group === 'drum') {
      const r = u * (f.group === 'blind' ? 13 : 16), gr = g.createRadialGradient(x, y, 0, x, y, r);
      gr.addColorStop(0, col(0.95)); gr.addColorStop(0.25, col(0.45)); gr.addColorStop(1, col(0)); g.fillStyle = gr; g.fillRect(x - r, y - r, r * 2, r * 2); return;
    }
    if (f.group === 'bar') {
      const gr = g.createRadialGradient(x, y, 0, x, y, u * 12); gr.addColorStop(0, col(0.5)); gr.addColorStop(1, col(0));
      g.fillStyle = gr; g.fillRect(x - u * 12, y - u * 12, u * 24, u * 24); g.fillStyle = col(1); g.fillRect(x - u * 0.5, y - u * 6, u, u * 12); return;
    }
    // a beam: down from the back truss, up from the front edge, swinging for the heads
    let ang = f.group === 'front' ? -Math.PI / 2 : Math.PI / 2, len = h * (f.group === 'front' ? 0.5 : 0.62), wd = 0.22;
    if (f.group === 'head') { ang += (f.x < 0.5 ? -1 : 1) * (-0.55 + 0.3 * Math.sin(t * 0.8 + f.x)); len = h * 0.8; wd = 0.1; }
    else ang += (0.5 - f.x) * (f.group === 'front' ? -0.5 : 0.5);
    const ex = x + Math.cos(ang) * len, ey = y + Math.sin(ang) * len, nx = -Math.sin(ang) * len * wd, ny = Math.cos(ang) * len * wd;
    const gr = g.createLinearGradient(x, y, ex, ey); gr.addColorStop(0, col(o.vector ? 0.5 : 0.8)); gr.addColorStop(1, col(0));
    g.fillStyle = gr; g.beginPath(); g.moveTo(x, y); g.lineTo(ex + nx, ey + ny); g.lineTo(ex - nx, ey - ny); g.closePath(); g.fill();
    if (o.vector) { g.strokeStyle = col(0.9); g.beginPath(); g.moveTo(ex + nx, ey + ny); g.lineTo(x, y); g.lineTo(ex - nx, ey - ny); g.stroke(); }
  });
  if (!o.mini) { // light that leaves the picture fades out instead of ending in a hard edge
    g.globalCompositeOperation = 'destination-out';
    [[0, 1], [w, -1]].forEach(([x0, dir]) => { const e = g.createLinearGradient(x0, 0, x0 + dir * w * 0.06, 0); e.addColorStop(0, '#000'); e.addColorStop(1, 'rgba(0,0,0,0)'); g.fillStyle = e; g.fillRect(dir > 0 ? 0 : w * 0.94, 0, w * 0.06, h); });
  }
  g.globalCompositeOperation = 'source-over';
  FIX.forEach(f => { // the lights themselves
    const c = colourOf(f), x = X(f.x), y = Y(f.y), r = u * (o.mini ? 1.6 : 1.5), sel = !o.mini && S.fix.includes(f.id);
    g.fillStyle = c[3] > 0.02 ? 'rgb(' + c.slice(0, 3).map(n => Math.round(n * (0.35 + 0.65 * c[3]))).join(',') + ')' : 'rgba(0,0,0,.6)';
    g.strokeStyle = sel ? o.select : o.line; g.lineWidth = sel ? 2 : 1;
    g.beginPath(); if (f.group === 'bar') g.rect(x - r * 0.5, y - u * 6, r, u * 12); else g.arc(x, y, r, 0, 7); g.fill(); g.stroke();
    if (sel) { g.lineWidth = 1; rr(g, x - r * 2.2, y - (f.group === 'bar' ? u * 7.5 : r * 2.2), r * 4.4, f.group === 'bar' ? u * 15 : r * 4.4, r * 1.2); g.stroke(); }
  });
}
H.drawStage = drawStage;

/* the timeline: ruler, parts, one row per flash pad. Themed through H.theme.tl. */
function tlRows() { const rows = []; ROWS.forEach(g => { rows.push({ group: g[0] }); g[1].forEach(p => rows.push({ pad: p })); }); return rows; }
function drawTimeline(cv) {
  const o = Object.assign({ ink: '#ccc', dim: '#777', grid: 'rgba(255,255,255,.08)', bar: 'rgba(255,255,255,.2)', head: '#0f8', hit: '#ccc', hot: '#f60',
    font: '12px monospace', gutter: 150, rowH: 24, fill: true, trail: 0, partFill: 0.55, glow: 0, k: 1 }, H.theme.tl);
  // k: the size of everything (1 as designed). Under 1 the canvas is a pixel grid: whole pixels, no blur, bitmap type on its baseline.
  const k = o.k, grid = k < 1, R = v => grid ? Math.round(v) : v;
  const dpr = H.cvScale || Math.min(2, window.devicePixelRatio || 1), w = cv.clientWidth, h = cv.clientHeight; if (!w || !h) return;
  if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
  const g = cv.getContext('2d'), s = song(), G = o.gutter, z = S.zoom * k, x = b => G + (b - S.scroll) * z, rh = o.rowH;
  if (S.follow && S.playing) S.scroll = clamp(S.pos - (w - G) * 0.3 / z, 0, Math.max(0, s.beats - (w - G) / z + 8));
  g.setTransform(dpr, 0, 0, dpr, 0, 0); g.clearRect(0, 0, w, h); g.font = o.font; g.textBaseline = grid ? 'alphabetic' : 'middle'; g.shadowBlur = 0;
  const text = (t, X, Y) => grid ? g.fillText(t, Math.round(X), Math.round(Y) + 4) : g.fillText(t, X, Y); // Y: the middle of the line
  const blur = v => { g.shadowBlur = grid ? 0 : v; };
  const b0 = Math.max(0, Math.floor(S.scroll)), b1 = Math.min(s.beats, Math.ceil(S.scroll + (w - G) / z)), top = R(26 * k), pTop = top + R(4 * k), lane = R(28 * k), rTop = pTop + R(34 * k);
  g.save(); g.beginPath(); g.rect(G, 0, w - G, h); g.clip();
  for (let b = b0 - (b0 % 4); b <= b1; b++) { // grid and ruler
    const isBar = b % 4 === 0, X = Math.round(x(b)) + 0.5; if (!isBar && S.zoom < 5) continue;
    g.strokeStyle = isBar ? o.bar : o.grid; g.beginPath(); g.moveTo(X, isBar ? R(14 * k) : rTop); g.lineTo(X, h); g.stroke();
    if (isBar && (S.zoom > 6 || (b / 4) % 4 === 0)) { g.fillStyle = o.dim; text(String(b / 4 + 1), X + R(4 * k), 12 * k); }
  }
  const cur = partIndex();
  s.parts.forEach((p, i) => { // parts lane
    const X0 = R(x(p.bar * 4)), X1 = R(x((p.bar + p.bars) * 4)); if (X1 < G || X0 > w) return;
    const c = p.look.level ? p.look.a : '#444444', gr = g.createLinearGradient(X0, 0, X1, 0);
    gr.addColorStop(0, c); gr.addColorStop(1, p.look.level ? p.look.b : '#444444');
    g.globalAlpha = o.partFill; g.fillStyle = gr; rr(g, X0 + 1, pTop, X1 - X0 - 2, lane, R(8 * k)); g.fill(); g.globalAlpha = 1;
    g.strokeStyle = i === cur ? o.hot : gr; g.lineWidth = i === cur && !grid ? 2 : 1; rr(g, X0 + 1.5, pTop + 0.5, X1 - X0 - 3, lane - 1, R(8 * k)); g.stroke(); g.lineWidth = 1;
    g.save(); g.beginPath(); g.rect(X0, pTop, X1 - X0 - R(4 * k), lane); g.clip(); g.fillStyle = o.partFill > 0.4 ? '#fff' : o.ink; text(p.name, Math.max(X0, G) + R(7 * k), pTop + lane / 2); g.restore();
  });
  const rows = tlRows();
  if (o.trail && S.playing) { // afterglow behind the beam
    const X = x(S.pos), gr = g.createLinearGradient(X - o.trail, 0, X, 0); gr.addColorStop(0, 'transparent'); gr.addColorStop(1, o.trailColour || 'rgba(255,255,255,.12)');
    g.fillStyle = gr; g.fillRect(X - o.trail, 14, o.trail, h);
  }
  s.hits.forEach(hit => { // flashes
    const r = rows.findIndex(q => q.pad === hit.pad), X0 = R(x(hit.beat)), X1 = Math.max(X0 + (grid ? 2 : 3), R(x(hit.beat + hit.len)) - 1); if (r < 0 || X1 < G || X0 > w) return;
    const y = rTop + r * rh + R(4 * k), age = S.pos - hit.beat, live = S.playing && age >= 0 && age < Math.max(hit.len, 0.5), pad = PADS.find(p => p.name === hit.pad);
    const c = live ? (o.live || '#fff') : pad.colour && pad.colour !== '#000000' && pad.colour !== '#ffffff' && o.padColours ? pad.colour : o.hit;
    g.fillStyle = c; g.strokeStyle = c; g.shadowColor = c; blur(live ? 12 : o.glow);
    if (grid) g.fillRect(X0, y, X1 - X0, rh - 2 * R(4 * k) + 1); else { rr(g, X0, y, X1 - X0, rh - 8, 5); if (o.fill || live) g.fill(); else g.stroke(); }
    g.shadowBlur = 0;
  });
  const X = Math.round(x(S.pos)) + 0.5; // playhead
  g.strokeStyle = S.playing ? o.head : o.ink; g.shadowColor = g.strokeStyle; blur(10); g.lineWidth = grid ? 1 : 1.5;
  g.beginPath(); g.moveTo(X, 2); g.lineTo(X, h); g.stroke(); g.fillStyle = g.strokeStyle;
  if (grid) { g.fillRect(X - 3.5, 1, 7, 2); g.fillRect(X - 2.5, 3, 5, 2); g.fillRect(X - 1.5, 5, 3, 2); }
  else { g.beginPath(); g.moveTo(X - 6, 2); g.lineTo(X + 6, 2); g.lineTo(X, 11); g.fill(); }
  g.shadowBlur = 0; g.lineWidth = 1;
  g.restore();
  rows.forEach((r, i) => { // names
    const y = rTop + i * rh; g.strokeStyle = o.grid; g.beginPath(); g.moveTo(r.group ? 0 : G, y + 0.5); g.lineTo(w, y + 0.5); g.stroke();
    g.fillStyle = r.group ? o.ink : o.dim; text(r.group ? r.group : r.pad, r.group ? R(8 * k) : R(20 * k), y + rh / 2);
  });
  g.fillStyle = o.dim; text('Parts', R(8 * k), pTop + lane / 2); g.strokeStyle = o.bar; g.beginPath(); g.moveTo(G + 0.5, 0); g.lineTo(G + 0.5, h); g.stroke();
}

/* ------------------------------------------------------------------ list markup (structure only) */
const T = H.tpl = {
  songs: () => SONGS.map((s, i) => `<li class="song${i === S.song ? ' cur' : ''}${i === S.song && S.playing ? ' playing' : ''}" data-act="song:${i}" title="${esc(s.name)}">
    <button class="go" data-act="playSong:${i}" aria-label="${i === S.song && S.playing ? 'Stop' : 'Play'} ${esc(s.name)}"><i></i></button>
    <span class="n">${String(i + 1).padStart(2, '0')}</span><span class="name">${esc(s.name)}</span><span class="bpm">${s.bpm}</span><span class="len">${mmss(s.len)}</span>
    <span class="after" title="${s.after === 'go' ? 'Goes on into the next song' : 'Waits for PLAY'}">${s.after === 'go' ? 'go on' : 'wait'}</span></li>`).join(''),
  parts: () => { const cur = partIndex(); return song().parts.map((p, i) => `<li class="part${i === cur ? ' cur' : ''}${i === cur + 1 ? ' next' : ''}${i < cur ? ' done' : ''}" data-act="part:${i}" style="--c:${p.look.level ? p.look.a : '#3a3a3a'};--c2:${p.look.level ? p.look.b : '#3a3a3a'};--w:${p.bars}">
    <span class="n">${i + 1}</span><span class="sw"></span><span class="name">${esc(p.name)}</span><span class="look">${esc(p.look.name)}</span><span class="at">bar ${p.bar + 1}</span><span class="bars">${p.bars} bars</span></li>`).join(''); },
  pads: () => PADS.slice(S.padPage * 8, S.padPage * 8 + 8).map(p => `<button class="pad${S.held[p.id] ? ' on' : ''}${p.flags.includes('L') ? ' latch' : ''}" data-pad="${p.id}" style="--c:${!p.colour || p.colour === '#000000' ? 'currentColor' : p.colour}" title="${esc(p.name)}: hold to flash${p.flags.includes('L') ? ' (latches)' : ''}">
    <span class="n">${p.id + 1}</span><span class="name">${esc(p.name)}</span><span class="flags">${p.flags}</span><span class="note">${p.note}</span></button>`).join(''),
  padPages: () => [0, 1, 2].map(i => `<button class="${i === S.padPage ? 'on' : ''}${PADS.some(p => S.held[p.id] && Math.floor(p.id / 8) === i) ? ' lit' : ''}" data-act="set:padPage=${i}" aria-pressed="${i === S.padPage}">${i * 8 + 1}-${i * 8 + 8}</button>`).join(''),
  library: () => LOOKS.map(l => `<button class="look${l.id === S.selLook ? ' cur' : ''}${S.mood !== 'all' && l.mood !== S.mood ? ' dimmed' : ''}${['chase', 'breathe', 'strobe', 'hit', 'build'].includes(l.kind) ? ' moves' : ''}" data-act="look:${l.id}" title="${esc(l.name)} (${l.slot})">
    <canvas data-look="${l.id}"></canvas><span class="name">${esc(l.name)}</span><span class="slot">${S.libPage === 'starter' ? 'G' : S.libPage === 'factory' ? 'A' : 'M'}${l.id + 1}</span></button>`).join(''),
  channels: () => EDIT.map((e, i) => `<div class="chrow" data-row style="--c:${e[1]}"><span class="name">${e[0]}</span>
    <div class="sl" data-slider="edit:${i}" title="${e[0]}: drag, Shift for fine"><i></i></div><span class="val" data-val></span>
    <button class="fx${S.fxOf[i] ? ' on' : ''}" data-act="fx:${i}" title="Effect on this channel: click for the next one">${FXS[S.fxOf[i]]}</button></div>`).join(''),
  selection: () => { const n = S.fix.length; return n === 0 ? 'No lights selected' : n === FIX.length ? 'All ' + n + ' lights' : n <= 2 ? S.fix.map(i => FIX[i].name).join(', ') : n + ' lights: ' + FIX[S.fix[0]].name + ' ...'; },
  tracks: () => TRACKS.map(t => `<div class="track${t.mute ? ' muted' : ''}${t.vol === null ? ' midi' : ''}" data-row><span class="name">${esc(t.name)}</span><span class="role">${t.role}</span><span class="where">${t.where}</span>
    ${t.vol === null ? '<span class="sl none"></span><span class="val">Changes: 14</span>' : `<div class="sl" data-slider="track:${t.id}" title="Volume: drag, Shift for fine, double-click for 0 dB"><i></i></div><span class="val" data-val></span>`}
    <button class="mute${t.mute ? ' on' : ''}" data-act="trackMute:${t.id}" aria-pressed="${t.mute}">${t.mute ? 'MUTED' : 'Mute'}</button></div>`).join(''),
  outputs: () => OUTS.map((o, i) => `<div class="meter" data-meter="${i}"><span class="name">${o}</span><span class="bar"><i></i><b></b></span><span class="db"></span></div>`).join(''),
  // the display's own settings: one colour or full colour, and which phosphor the one colour is
  display: () => `<span class="seg"><button class="${S.mode === 'mono' ? 'on' : ''}" data-act="set:mode=mono" aria-pressed="${S.mode === 'mono'}" title="A one-colour tube">Mono</button><button class="${S.mode === 'colour' ? 'on' : ''}" data-act="set:mode=colour" aria-pressed="${S.mode === 'colour'}" title="A full colour tube">Colour</button></span>
    <span class="phs">${PHOS.filter(p => /^(amber|green|white|paper|blue)$/.test(p[0])).map(p => `<button class="ph${p[0] === S.phosphor ? ' on' : ''}" data-act="set:phosphor=${p[0]}" style="--sw:${p[2]}" title="${p[1]} (${p[3]})" aria-label="${p[1]}" aria-pressed="${p[0] === S.phosphor}"></button>`).join('')}</span>`,
  // the same choice with names, for a settings page
  phosphors: () => PHOS.map(p => `<button class="phos${p[0] === S.phosphor ? ' on' : ''}" data-act="set:phosphor=${p[0]}" style="--sw:${p[2]}" aria-pressed="${p[0] === S.phosphor}"><i></i><span class="name">${p[1]}</span><small>${p[3]}</small></button>`).join('')
    + `<button class="phos${S.phosphor === 'custom' ? ' on' : ''}" data-act="set:phosphor=custom" style="--sw:${S.custom}" aria-pressed="${S.phosphor === 'custom'}"><i></i><span class="name">Custom</span><small>${S.custom}</small></button>`,
  samples: () => SAMPLES.map((s, i) => `<button class="spad${s ? '' : ' empty'}" data-sample="${i}"><span class="n">${i + 1}</span><span class="name">${s || 'Empty'}</span></button>`).join(''),
  mixes: () => MIXES.map((m, i) => `<button class="b ${i === S.mix ? 'on' : ''}" data-act="set:mix=${i}" aria-pressed="${i === S.mix}">${m}</button>`).join(''),
  strips: () => CHANS.map((c, i) => { const m = S.mutes[S.mix][i]; return `<div class="strip${m ? ' muted' : ''}" data-row style="--c:${c.colour}"><span class="chn">${S.mixPage * 16 + i + 1}</span><span class="name">${esc(S.mixPage ? (S.mixPage === 1 ? 'Ch ' + (17 + i) : i < 8 ? 'Aux ' + (i + 1) : 'FX ' + (i - 7)) : c.name)}</span>
    <div class="fwrap"><span class="lvl" data-chmeter="${i}"><i></i></span><div class="fader" data-slider="ch:${i}" data-dir="v" title="Drag (Shift: fine), scroll, double-click for 0 dB"><i></i></div></div>
    <span class="db" data-val></span><button class="mute${m ? ' on' : ''}" data-act="mute:${i}" aria-pressed="${!!m}">${m ? 'MUTED' : 'Mute'}</button>
    <span class="pm"><button data-act="nudge:${i}:-1" aria-label="1 dB down">&minus;</button><button data-act="nudge:${i}:1" aria-label="1 dB up">+</button></span></div>`; }).join(''),
};
const KEYS = { // what each list depends on: it is rebuilt only when this changes
  songs: () => [S.song, S.playing], parts: () => [S.song, partIndex()], pads: () => [S.padPage, Object.keys(S.held)], padPages: () => [S.padPage, Object.keys(S.held)],
  library: () => [S.selLook, S.mood, S.libPage, S.mode, S.phosphor], channels: () => [S.fxOf], selection: () => [S.fix], tracks: () => [TRACKS.map(t => t.mute)], outputs: () => 0, samples: () => 0,
  display: () => [S.mode, S.phosphor], phosphors: () => [S.phosphor, S.custom],
  mixes: () => [S.mix], strips: () => [S.mix, S.mixPage, S.mutes[S.mix]],
};
const BIND = {
  time: () => mmss(S.pos * 60 / song().bpm, true), left: () => '-' + mmss(Math.max(0, song().len - S.pos * 60 / song().bpm)), bar: () => (Math.floor(S.pos / 4) + 1) + '.' + (Math.floor(S.pos % 4) + 1),
  barn: () => String(Math.floor(S.pos / 4) + 1), beat: () => String(Math.floor(S.pos % 4) + 1), bpm: () => String(song().bpm), song: () => song().name, songn: () => String(S.song + 1).padStart(2, '0'),
  part: () => song().parts[partIndex()].name, look: () => song().parts[partIndex()].look.name, partn: () => (partIndex() + 1) + '/' + song().parts.length,
  next: () => { const p = song().parts[partIndex() + 1]; return p ? p.name : (SONGS[S.song + 1] ? SONGS[S.song + 1].name : 'End of the set'); },
  nextlook: () => { const p = song().parts[partIndex() + 1]; return p ? p.look.name : ''; },
  nextin: () => { const p = song().parts[partIndex() + 1]; return p ? Math.max(1, Math.ceil(p.bar - S.pos / 4)) + ' bars' : ''; },
  setName: () => H.data.setName, place: () => H.data.place, total: () => SONGS.length + ' songs, ' + mmss(SONGS.reduce((a, s) => a + s.len, 0)), play: () => S.playing ? 'STOP' : 'PLAY',
  bright: () => Math.round(S.brightness * 100) + '%', lights: () => S.blackout ? 'BLACKOUT' : 'ONLINE', mix: () => MIXES[S.mix], after: () => song().after === 'go' ? 'Goes on into the next song' : 'Waits for PLAY',
  mixKind: () => S.mix === 0 ? 'Main volume' : MIXES[S.mix].replace('IEM ', '') + "'s volume", fixn: () => String(S.fix.length), grid: () => S.grid,
};

/* ------------------------------------------------------------------ refresh */
function refresh() {
  const root = document.documentElement;
  ['playing', 'blackout', 'library', 'follow', 'metro', 'cues', 'limiter', 'editTracks'].forEach(k => root.classList.toggle('is-' + k, !!S[k]));
  root.classList.toggle('crt-off', !S.crt); root.dataset.tab = S.tab;
  const look = [S.mode, S.phosphor, S.crt, S.custom, S.contrast, S.scan, S.pitch, S.glow].join();
  if (root.dataset.look !== look) { // another tube: its colours go to everything, the canvases too
    root.dataset.look = look; root.dataset.mode = S.mode; root.dataset.phosphor = S.phosphor;
    root.style.setProperty('--base', S.phosphor === 'custom' ? S.custom : (PHOS.find(p => p[0] === S.phosphor) || PHOS[0])[2]);
    root.style.setProperty('--contrast', S.contrast); root.style.setProperty('--scan', S.scan); retheme();
    try { localStorage.setItem('hedron-proto', JSON.stringify({ mode: S.mode, phosphor: S.phosphor, crt: S.crt, custom: S.custom, contrast: S.contrast, scan: S.scan, pitch: S.pitch, glow: S.glow })); } catch (e) { }
  }
  $$('[data-slot]').forEach(el => {
    const n = el.dataset.slot, k = JSON.stringify(KEYS[n]());
    if (el._k === k) return; el._k = k;
    const out = T[n](); if (n === 'selection') el.textContent = out; else el.innerHTML = out;
    $$('[data-slider]', el).forEach(initSlider);
    if (n === 'library') requestAnimationFrame(() => $$('canvas[data-look]', el).forEach(c => { const l = LOOKS[+c.dataset.look]; drawStage(c, f => { const q = lookAt(l, f, 0.2, 0.7); if (l.kind === 'chase') q[3] = 0.5; if (l.kind === 'strobe') q[3] = 0.8; return q; }, { mini: true }); }));
  });
  $$('[data-if]').forEach(el => { // .on while the state says so
    const [k, v] = el.dataset.if.split('='), on = v === undefined ? !!S[k] : v === 'true' || v === 'false' ? !!S[k] === (v === 'true') : String(S[k]) === v;
    el.classList.toggle('on', on); if (el.tagName === 'BUTTON') el.setAttribute('aria-pressed', on);
  });
  $$('[data-page]').forEach(el => { const on = el.dataset.page === S.tab; if (on && el.hidden && H.hooks.page) H.hooks.page(el); el.hidden = !on; });
  binds(); if (H.hooks.refresh) H.hooks.refresh();
}
function binds() { $$('[data-bind]').forEach(el => { const v = BIND[el.dataset.bind](); if (el._v !== v) { el._v = v; el.textContent = v; if (el.dataset.fresh !== undefined) touch(el); } }); }
H.refresh = refresh;

function initSlider(el) {
  if (el._init) { paintSlider(el); return; } el._init = true;
  if (H.hooks.sliderInit) H.hooks.sliderInit(el);
  el.tabIndex = 0; el.setAttribute('role', 'slider'); el.setAttribute('aria-valuemin', 0); el.setAttribute('aria-valuemax', 100);
  const isV = () => el.dataset.dir === 'v'; let start = null, vert = false;
  el.addEventListener('pointerdown', e => {
    if (e.button) return; vert = isV(); el.setPointerCapture(e.pointerId); el.classList.add('drag');
    const r = el.getBoundingClientRect(), { m, i } = sliderOf(el);
    // picks the value up where it is: a click on the track jumps, a drag from the handle doesn't
    const at = vert ? 1 - (e.clientY - r.top) / r.height : (e.clientX - r.left) / r.width;
    const travel = +el.dataset.travel; // a knob: no jump, a fixed distance for the whole range
    if (!travel && Math.abs(at - m.get(i)) > 0.06) setSlider(el, at, true);
    start = { x: e.clientX, y: e.clientY, v: m.get(i), size: travel || (vert ? r.height : r.width) };
  });
  el.addEventListener('pointermove', e => {
    if (!start) return; const d = vert ? start.y - e.clientY : e.clientX - start.x;
    setSlider(el, start.v + d / start.size * (e.shiftKey ? 0.1 : 1), true);
  });
  const end = () => { start = null; el.classList.remove('drag'); };
  el.addEventListener('pointerup', end); el.addEventListener('pointercancel', end);
  el.addEventListener('dblclick', () => setSlider(el, sliderOf(el).m.def, true));
  el.addEventListener('wheel', e => { e.preventDefault(); const { m, i } = sliderOf(el); setSlider(el, m.get(i) + (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? 0.004 : 0.02), true); }, { passive: false });
  el.addEventListener('keydown', e => {
    const d = { ArrowUp: 1, ArrowRight: 1, ArrowDown: -1, ArrowLeft: -1 }[e.key]; if (!d) return;
    e.preventDefault(); const { m, i } = sliderOf(el); setSlider(el, m.get(i) + d * (e.shiftKey ? 0.04 : 0.004) * (el.dataset.slider.startsWith('edit') ? 1 : 5), true);
  });
  paintSlider(el);
}

/* ------------------------------------------------------------------ actions */
function jump(beats) { S.pos = clamp(beats, 0, song().beats - 0.01); }
const A = H.act = {
  tab: v => { S.tab = v; }, play: () => { S.playing = !S.playing; if (S.playing) S.selLook = -1; },
  song: i => { if (+i !== S.song) { S.song = +i; S.pos = 0; S.scroll = 0; } }, playSong: i => { if (+i === S.song && S.playing) S.playing = false; else { S.song = +i; S.pos = 0; S.scroll = 0; S.playing = true; S.selLook = -1; } },
  stepSong: d => { const n = clamp(S.song + (+d), 0, SONGS.length - 1); if (+d < 0 && S.pos > song().bpm / 60) S.pos = 0; else if (n !== S.song) { S.song = n; S.pos = 0; } S.scroll = 0; },
  part: i => { jump(song().parts[+i].bar * 4); S.selLook = -1; }, stepPart: d => { const i = clamp(partIndex() + (+d), 0, song().parts.length - 1); jump(song().parts[i].bar * 4); S.selLook = -1; },
  toggle: k => { S[k] = !S[k]; }, set: kv => { const [k, v] = kv.split('='); S[k] = isNaN(+v) ? v : +v; },
  look: i => { S.selLook = S.selLook === +i ? -1 : +i; }, fx: i => { S.fxOf[+i] = (S.fxOf[+i] + 1) % FXS.length; },
  mute: i => { S.mutes[S.mix][+i] = !S.mutes[S.mix][+i]; }, trackMute: i => { TRACKS[+i].mute = !TRACKS[+i].mute; },
  nudge: (i, d) => { const el = document.querySelector('[data-slider="ch:' + i + '"]'); if (el) setSlider(el, S.sends[S.mix][+i] + (+d) * 0.02, true); },
  fixAll: () => { S.fix = S.fix.length === FIX.length ? [] : FIX.map(f => f.id); }, fixGroup: g => { S.fix = FIX.filter(f => f.group === g).map(f => f.id); },
};
function run(str) { const [name, ...args] = str.split(':'); if (A[name]) { A[name](...args); refresh(); } }
H.run = run;

function padDown(id) { const p = PADS[id]; if (p.flags.includes('L')) { if (S.held[id]) delete S.held[id]; else S.held[id] = 1; } else S.held[id] = 1; refresh(); }
function padUp() { let ch = false; for (const id in S.held) if (!PADS[id].flags.includes('L')) { delete S.held[id]; ch = true; } if (ch) refresh(); }

document.addEventListener('click', e => {
  const el = e.target.closest('[data-act]'); if (!el) return;
  // an action inside an action (a song's play button in its row): the inner one only
  run(el.dataset.act); e.stopPropagation();
});
document.addEventListener('pointerdown', e => {
  const pad = e.target.closest('[data-pad]'); if (pad) { padDown(+pad.dataset.pad); return; }
  const sp = e.target.closest('[data-sample]'); if (sp) { sp.classList.add('on'); setTimeout(() => sp.classList.remove('on'), 600); return; }
  const st = e.target.closest('canvas[data-stage]');
  if (st) { // click a light to select it, Shift to add
    const r = st.getBoundingClientRect(), px = ((e.clientX - r.left) / r.width - 0.04) / 0.92, py = ((e.clientY - r.top) / r.height - 0.05) / 0.9;
    let best = null, bd = 0.004; FIX.forEach(f => { const d = (f.x - px) ** 2 + ((f.y - py) * r.height / r.width) ** 2; if (d < bd) { bd = d; best = f; } });
    if (!best) { if (!e.shiftKey) S.fix = []; } else if (e.shiftKey) S.fix = S.fix.includes(best.id) ? S.fix.filter(i => i !== best.id) : S.fix.concat(best.id); else S.fix = [best.id];
    refresh(); return;
  }
  const tl = e.target.closest('canvas[data-timeline]');
  if (tl) { const r = tl.getBoundingClientRect(), G = (H.theme.tl || {}).gutter || 150, k = r.width / tl.clientWidth, zk = (H.theme.tl || {}).k || 1, set = ev => { jump(Math.round((S.scroll + ((ev.clientX - r.left) / k - G) / (S.zoom * zk)) * 4) / 4); binds(); };
    if ((e.clientX - r.left) / k < G) return; set(e); tl.setPointerCapture(e.pointerId); tl.onpointermove = set; tl.onpointerup = () => { tl.onpointermove = null; refresh(); }; }
});
window.addEventListener('pointerup', padUp); window.addEventListener('blur', padUp);
document.addEventListener('wheel', e => {
  const tl = e.target.closest('canvas[data-timeline]'); if (!tl) return; e.preventDefault();
  if (e.ctrlKey || e.metaKey) S.zoom = clamp(S.zoom * (e.deltaY < 0 ? 1.15 : 0.87), 2, 60);
  else { S.follow = false; S.scroll = clamp(S.scroll + (e.deltaX || e.deltaY) / S.zoom, 0, song().beats); refresh(); }
}, { passive: false });
document.addEventListener('keydown', e => {
  if (e.target.matches('input,textarea,[role=slider]') && e.key !== ' ') return;
  const tabs = H.tabs || ['set', 'show', 'timeline', 'lights', 'mixer', 'help'], f = /^F(\d)$/.exec(e.key), n = f ? +f[1] : (e.ctrlKey || e.metaKey) && /^[1-6]$/.test(e.key) ? +e.key : 0;
  if (n && tabs[n - 1]) { e.preventDefault(); run('tab:' + tabs[n - 1]); }
  else if (e.key === ' ' && !e.repeat) { e.preventDefault(); run('play'); }
  else if (e.key === 'PageDown') { e.preventDefault(); run('stepSong:1'); } else if (e.key === 'PageUp') { e.preventDefault(); run('stepSong:-1'); }
  else if (e.key === 'ArrowRight' && e.altKey) run('stepPart:1'); else if (e.key === 'ArrowLeft' && e.altKey) run('stepPart:-1');
  else if (/^[1-8]$/.test(e.key) && !e.repeat && !e.ctrlKey && !e.metaKey && S.tab === 'show') { const id = S.padPage * 8 + (+e.key) - 1; padDown(id); const up = ev => { if (ev.key === e.key) { if (!PADS[id].flags.includes('L')) { delete S.held[id]; refresh(); } document.removeEventListener('keyup', up); } }; document.addEventListener('keyup', up); }
  else if (H.hooks.key) H.hooks.key(e);
});

/* ------------------------------------------------------------------ clock */
let last = performance.now(), lastPart = -1, lv = OUTS.map(() => 0), cl = CHANS.map(() => 0);
function frame(now) {
  const dt = Math.min(0.1, (now - last) / 1000); last = now;
  if (S.playing) {
    S.pos += dt * song().bpm / 60;
    if (S.pos >= song().beats) { // the song's end: go on, or wait for PLAY
      const go = song().after === 'go' && S.song + 1 < SONGS.length;
      if (S.song + 1 < SONGS.length) { S.song++; S.pos = 0; S.scroll = 0; } else S.pos = song().beats - 0.01;
      S.playing = go; refresh();
    }
  }
  const pi = S.song * 100 + partIndex(); if (pi !== lastPart) { lastPart = pi; refresh(); if (H.hooks.part) H.hooks.part(); } else binds();
  const beat = S.pos, ph = 1 - (beat % 1), t = now / 1000, loud = song().parts[partIndex()].look.level;
  root().style.setProperty('--p', (S.pos / song().beats).toFixed(5)); root().style.setProperty('--beat', (S.playing ? ph : 0).toFixed(3));
  root().classList.toggle('downbeat', S.playing && beat % 4 < 0.5);
  $$('canvas[data-stage]').forEach(c => { if (c.offsetParent) drawStage(c, f => fixtureNow(f, beat), {}); });
  $$('canvas[data-timeline]').forEach(c => { if (c.offsetParent) drawTimeline(c); });
  $$('[data-meter]').forEach((el, i) => { // made-up levels that move like music
    if (!el.offsetParent) return;
    const target = S.playing ? (i >= 7 ? 0.75 * ph * ph : (0.45 + 0.4 * loud) * (0.7 + 0.3 * Math.abs(Math.sin(t * (3 + i * 0.7)) * Math.sin(t * 1.3 + i))) * (0.75 + 0.25 * ph)) * (S.allvol / 0.75) : 0;
    lv[i] = target > lv[i] ? target : Math.max(target, lv[i] - dt * 0.9);
    el.style.setProperty('--l', clamp(lv[i], 0, 1).toFixed(3)); el.classList.toggle('limiting', lv[i] > 0.97);
    const d = el.querySelector('.db'), txt = lv[i] < 0.01 ? '-inf' : (-48 + lv[i] * 48).toFixed(0); if (d && d._t !== txt) { d._t = txt; d.textContent = txt; }
  });
  $$('[data-chmeter]').forEach((el, i) => {
    if (!el.offsetParent) return;
    const target = S.playing && !S.mutes[S.mix][i] ? S.sends[S.mix][i] * (i < 5 ? ph * ph * (i % 2 ? 0.7 : 1) : 0.55 + 0.45 * Math.abs(Math.sin(t * (2 + i * 0.9)) * Math.sin(t * 0.7 + i * 2))) : 0;
    cl[i] = target > cl[i] ? target : Math.max(target, cl[i] - dt * 1.2); el.style.setProperty('--l', clamp(cl[i] * 1.15, 0, 1).toFixed(3));
  });
  if (H.hooks.tick) H.hooks.tick(dt, now);
  requestAnimationFrame(frame);
}
const root = () => document.documentElement;

/* the canvases draw in the tube's colours: read them from the page's CSS variables */
function retheme() {
  if (!H._probe) { H._probe = document.createElement('i'); H._probe.style.cssText = 'position:absolute;width:0;height:0;visibility:hidden'; document.body.appendChild(H._probe); }
  const c = v => { H._probe.style.color = 'var(' + v + ')'; return getComputedStyle(H._probe).color; }, x = H.themeExtra || {};
  if (!c('--ink') || !getComputedStyle(root()).getPropertyValue('--ink')) return; // a page without the shared variables keeps its own theme
  H.theme.stage = Object.assign({ line: c('--line'), select: c('--hi') }, x.stage);
  H.theme.tl = Object.assign({ ink: c('--ink'), dim: c('--dim'), grid: c('--faint'), bar: c('--line'), head: c('--run'), hit: c('--acc'), hot: c('--hot'), live: c('--hi'),
    padColours: S.mode === 'colour', partFill: S.mode === 'colour' ? 0.75 : 0.45, glow: 6 }, x.tl);
  $$('[data-slot=library]').forEach(el => el._k = null);
}
H.retheme = retheme;
const rr = (g, x, y, w, h, r) => { w = Math.max(w, 1); g.beginPath(); g.roundRect(x, y, w, h, Math.max(0, Math.min(r, h / 2, w / 2))); };
// one-colour tubes: [id, name, colour, phosphor type]
const PHOS = H.data.PHOS = [
  ['amber', 'Amber', '#ffb000', 'P3'], ['deep', 'Deep amber', '#ff8a00', 'P134'], ['red', 'Red-orange', '#ff5a2a', 'P27'], ['yellow', 'Yellow-green', '#d8ff5a', 'P28'],
  ['green', 'Green', '#41ff70', 'P1'], ['soft', 'Soft green', '#8cff7a', 'P39'], ['sea', 'Blue-green', '#4dffa6', 'P31'], ['cyan', 'Cyan', '#4fe6e6', 'P15'],
  ['blue', 'Blue', '#6fb6ff', 'P11'], ['violet', 'Violet', '#9d8cff', 'P16'], ['white', 'Cool white', '#dfe7ff', 'P4'], ['neutral', 'Neutral white', '#f2f2ea', 'P45'], ['paper', 'Paper white', '#ffe6bd', 'P104']];

H.start = function () {
  try { Object.assign(S, JSON.parse(localStorage.getItem('hedron-proto') || '{}')); } catch (e) { }
  // #tab=mixer&play=1&pos=120&library=1 opens the prototype in that state (for screenshots and links)
  new URLSearchParams(location.hash.slice(1)).forEach((v, k) => { if (k === 'still') root().classList.add('still'); else if (k === 'play') S.playing = v === '1'; else if (k === 'pad') S.held[v] = 1; else S[k] = isNaN(+v) ? v : +v; });
  $$('[data-slider]').forEach(initSlider); refresh(); requestAnimationFrame(frame);
};
})();
