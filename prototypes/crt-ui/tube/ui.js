/* Hedron UI, tube prototype: the interface, written for the tube's pixels.

   The rules of this screen:
     - The unit is 6 pixels. Text is 6 x 12 a character (big text 12 x 24, exactly two by two); boxes start and
       end on multiples of 6 wherever they hold text; a button is 18 high, a list row 12.
     - Lines are 1 pixel. Corners are steps (2 pixels on controls, 4 on panes). Nothing is a circle.
       A control is an exact square or at least twice as wide as high.
     - Brightness is the palette's, a handful of levels; anything in between is a dither pattern.
     - Emphasis is brightness, or a half-bright bar under the brightest writing (thin dark writing on a full-bright
       field does not survive a tube).
     - A button is a sign and a word, the sign first: a 9 x 9 picture of what it does, or a lamp where it switches
       something (hollow: off, filled: on). Where only a square fits, the sign stands alone. Buttons are 18 high,
       all of them. Every state looks the same everywhere: idle is a frame, the pointer over it fills it faintly, on
       is a half-bright bar, on with the pointer over it a brighter bar, pressed is full bright. A button that does
       something says so with a verb; one that chooses names what it chooses. There is no bold, no shadow, and the
       big type is for the title and the clock only. The transport's keys carry a sign alone; play is the one
       key that is larger.
   Every frame the whole screen is drawn again from the state (model.js) and shown through the tube (fb.js). */
(() => {
'use strict';
const T = Tube, { S, D, act, clamp } = M, F = FONTS.s, B = FONTS.b;
let W = 0, H = 0, now = 0;
const C = {};

/* ---- the palette: a few brightness levels of one phosphor, or the colour tube's sixteen */
const mix = (a, b, t) => a.map((v, i) => Math.round(v + (b[i] - v) * t));
const hsv = (h, s) => { const f = n => { const k = (n + h * 6) % 6; return Math.round(255 * (1 - s * Math.max(0, Math.min(k, 4 - k, 1)))); }; return [f(5), f(3), f(1)]; };
const customRgb = () => hsv(S.hue, S.sat);
const phosRgb = id => id === 'custom' ? customRgb() : M.hex((D.PHOS.find(p => p[0] === id) || D.PHOS[0])[2]);
const tint = (base, l, t) => { const m = Math.max(...base, 1); return base.map(v => Math.round(255 * l * (1 - t + t * v / m))); }; // a gray of brightness l, leaning to base
let PH = [255, 176, 0];
// a color from the real world (a light, a look): the color monitor shows it, the monochrome one shows how bright it is
const real = (r, g, b) => { if (S.mode === 'colour') return T.rgb(r, g, b); const l = Math.pow((0.6 * Math.max(r, g, b) + 0.4 * (0.3 * r + 0.59 * g + 0.11 * b)) / 255, 1.2); return T.rgb(PH[0] * l, PH[1] * l, PH[2] * l); };
function palette() {
  const k = 1 - S.contrast, P = {}, base = phosRgb(S.phosphor), white = [255, 255, 255]; PH = base;
  if (S.mode === 'mono') {
    const lift = k * 0.16, sh = p => base.map(v => Math.round(v * Math.pow(p, 1.36)));
    P.bg = sh(0.015 + lift); P.well = sh(0.07 + lift); P.faint = sh(0.17 + lift); P.line = sh(0.42 + lift * 0.8); P.dim = sh(0.7 + lift * 0.4);
    P.ink = base; P.hi = mix(base, white, 0.55);
    P.acc = P.ink; P.num = P.ink; P.sel = sh(0.5 + lift * 0.6); P.selhi = sh(0.66 + lift * 0.4); P.on = P.hi; P.info = P.dim; P.run = P.hi; P.runhi = mix(base, white, 0.85); P.hot = P.hi; P.ok = P.ink;
  } else { // the color monitor: white writing, and the chosen color as the theme (what is selected, numbers, the tint of the screen)
    const g = (a, b, t) => tint(base, a + (b - a) * k, t);
    P.bg = g(0.012, 0.13, 0.5); P.well = g(0.04, 0.16, 0.5); P.faint = g(0.1, 0.22, 0.5); P.line = g(0.3, 0.4, 0.45); P.dim = g(0.68, 0.72, 0.25);
    P.ink = mix(white, base, 0.06); P.hi = white; P.acc = base; P.num = mix(base, white, 0.3); P.sel = base.map(v => Math.round(v * (0.42 + 0.1 * k))); P.selhi = base.map(v => Math.round(v * (0.6 + 0.06 * k))); P.on = white;
    P.info = mix(base, white, 0.45); P.run = M.hex('#5dff8f'); P.runhi = M.hex('#c4ffd6'); P.hot = M.hex('#ff7a2a'); P.ok = M.hex('#5dff8f');
  }
  if (S.mode === 'mono') { P.bad = P.runhi; P.badsel = P.sel; P.badhi = P.selhi; P.go = P.sel; P.gohi = P.selhi; P.warn = P.hi; P.white = P.runhi; } // one phosphor: no role has a color of its own
  else { P.bad = [255, 74, 54]; P.badsel = [150, 30, 20]; P.badhi = [196, 44, 30]; P.go = [20, 112, 50]; P.gohi = [30, 150, 68]; P.warn = [255, 224, 58]; P.white = white; }
  for (const n in P) C[n] = T.rgb(...P[n]);
  C.black = T.rgb(0, 0, 0);
}

/* ---- input: every control leaves a region behind; the pointer acts on the one it is over */
let regs = [], hover = null, active = null, tip = '';
const mouse = { x: -99, y: -99, on: false };
const scroll = {}, seen = {};
function R(id, x, y, w, h, o) { regs.push(Object.assign({ id, x, y, w, h }, o)); }
const hot = id => hover === id && !active || (active && active.id === id);
const held = id => !!active && active.id === id;
const pick = f => { for (let i = regs.length - 1; i >= 0; i--) { const r = regs[i]; if (mouse.x >= r.x && mouse.x < r.x + r.w && mouse.y >= r.y && mouse.y < r.y + r.h && (!f || r[f])) return r; } return null; };
const live = () => active && (regs.find(r => r.id === active.id) || active);

/* ---- text */
const tx = (x, y, s, c) => T.text(F, x, y, s, c);
const txr = (x, y, s, c) => tx(x - s.length * 6, y, s, c);                     // ends at x
const txc = (x, w, y, s, c) => tx(x + ((w - s.length * 6) >> 1), y, s, c);       // centred in w
const fit = (s, n) => n <= 0 ? '' : s.length > n ? s.slice(0, Math.max(1, n - 1)) + (n > 1 ? '…' : '') : s;
const segs = (x, y, list) => { for (const [s, c] of list) x += tx(x, y, s, c); return x; };
const len = l => typeof l === 'string' ? l.length : l.reduce((a, s) => a + s[0].length, 0);
function wrap(x, y, w, s, c) { // words into lines of whole characters; returns the height used
  const n = Math.max(4, Math.floor(w / 6)); let line = '', rows = 0;
  for (const word of s.split(' ')) { if (line && line.length + 1 + word.length > n) { tx(x, y + rows * 12, line, c); rows++; line = word; } else line = line ? line + ' ' + word : word; }
  if (line) { tx(x, y + rows * 12, line, c); rows++; }
  return rows * 12;
}

const wrapH = (w, s) => { const n = Math.max(4, Math.floor(w / 6)); let line = 0, rows = 0; for (const word of s.split(' ')) { if (line && line + 1 + word.length > n) { rows++; line = word.length; } else line = line ? line + 1 + word.length : word.length; } return (rows + (line ? 1 : 0)) * 12; };

/* ---- controls */
// signs: 9 x 9 pictures
const ICON = {
  play: ['', '..#', '..##', '..###', '..####', '..###', '..##', '..#'],
  stop: ['', '.#######', '.#######', '.#######', '.#######', '.#######', '.#######', '.#######'],
  prevsong: ['', '.#.....#', '.#....##', '.#...###', '.#..####', '.#...###', '.#....##', '.#.....#'],
  nextsong: ['', '.#.....#', '.##....#', '.###...#', '.####..#', '.###...#', '.##....#', '.#.....#'],
  left: ['', '....#', '...#', '..#', '.#######', '..#', '...#', '....#'],
  right: ['', '....#', '.....#', '......#', '.#######', '......#', '.....#', '....#'],
  save: ['#######', '#.#..#.#', '#.#..#..#', '#.####..#', '#.......#', '#.#####.#', '#.#...#.#', '#.#...#.#', '#########'],
  undo: ['', '..#', '.#', '#######', '.#.....#', '..#....#', '.......#', '....###'],
  redo: ['', '......#', '.......#', '..#######', '.#.....#', '.#....#', '.#', '..###'],
  gear: ['...###', '.#.###.#', '.#######', '###...###', '###...###', '###...###', '.#######', '.#.###.#', '...###'],
  plus: ['', '....#', '....#', '....#', '.#######', '....#', '....#', '....#'],
  minus: ['', '', '', '', '.#######'],
  pencil: ['......##', '.....#..#', '....#..#', '...#..#', '..#..#', '.#..#', '.###', '.##'],
  screen: ['#########', '#.......#', '#.......#', '#.......#', '#.......#', '#########', '....#', '..#####'],
  blackout: ['#########', '##.....##', '#.#...#.#', '#..#.#..#', '#...#...#', '#..#.#..#', '#.#...#.#', '##.....##', '#########'],
  check: ['', '', '........#', '.......#', '#.....#', '.#...#', '..#.#', '...#'],
  folder: ['', '.###', '#...####', '#.......#', '#.......#', '#.......#', '#.......#', '#########'],
  pin: ['..#####', '.#.....#', '.#..#..#', '.#.....#', '..#...#', '...#.#', '....#', '', '.#######'],
  mute: ['....#', '...##..#', '.####...#', '.####.#.#', '.####.#.#', '.####.#.#', '.####...#', '...##..#', '....#'],
  link: ['', '.####', '.#..#', '.#.#####', '.#.##..#', '.####..#', '...#...#', '...#####'],
  rec: ['', '..#####', '.#######', '.#######', '.#######', '.#######', '.#######', '..#####'],
  flag: ['.#', '.######', '.######', '.######', '.######', '.#', '.#', '.#', '.#'],
  note: ['...#####', '...#...#', '...#...#', '...#...#', '...#...#', '.###.###', '.###.###'],
  grid: ['', '.#######', '.#..#..#', '.#..#..#', '.#######', '.#..#..#', '.#..#..#', '.#######'],
  follow: ['.......#', '..#....#', '...#...#', '#####..#', '...#...#', '..#....#', '.......#'],
  pointer: ['.#', '.##', '.###', '.####', '.#####', '.######', '.###', '.#..#', '.....#'],
  paint: ['.#######', '.#######', '.#######', '....#', '....#', '...###', '...###', '...###'],
  erase: ['', '....####', '...#...#', '..#...##', '.#...###', '.#..###', '.####', '', '.#######'],
  eye: ['', '..#####', '.#.....#', '#..###..#', '#..###..#', '.#.....#', '..#####'],
  mixer: ['.#..#..#', '.#..#.###', '.#..#..#', '###.#..#', '.#..#..#', '.#.###.#', '.#..#..#', '.#..#..#'],
  wave: ['', '', '..#', '.#.#', '#...#...#', '.....#.#', '......#'],
  // what an effect does to a channel
  fxnone: ['', '', '', '', '#########'],
  fxsine: ['', '', '.##', '#..#', '....#', '.....#..#', '......##'],
  fxtri: ['', '', '...#', '..#.#', '.#...#', '......#.#', '.......#'],
  fxsaw: ['', '', '....#...#', '...##..##', '..#.#.#.#', '.#..##..#', '#...#...#'],
  fxsquare: ['', '', '.####', '.#..#', '.#..#', '.#..#', '##..#####'],
  fxpulse: ['', '', '..##', '..##', '..##', '..##', '#########'],
  fxrandom: ['', '', '..##', '......##', '........#', '##', '....##'],
  sel: ['##.###.##', '#.......#', '', '#.......#', '#.......#', '#.......#', '', '#.......#', '##.###.##'],
};
const FXICON = ['fxnone', 'fxsine', 'fxtri', 'fxsaw', 'fxsquare', 'fxpulse', 'fxrandom'];
function icon(name, x, y, c) {
  if (name === 'lamp') { T.frame(x + 2, y + 2, 5, 5, c); return; }
  if (name === 'lampon') { T.fill(x + 2, y + 2, 5, 5, c); return; }
  const rows = ICON[name]; for (let j = 0; j < rows.length; j++) for (let i = 0; i < rows[j].length; i++) if (rows[j][i] === '#') T.px(x + i, y + j, c);
}
// one button for everything: a sign, then the word. o.icon, or a lamp that shows o.on.
const btnW = label => len(label) ? Math.max(36, 12 + 15 + len(label) * 6) : 18;
function btn(id, x, y, label, o = {}) {
  const h = 18, n = len(label), iw = n ? 15 : 9, w = o.w || btnW(label);
  const over = hot(id), down = held(id), on = !!o.on, ic = o.icon || (on ? 'lampon' : 'lamp');
  if (down) T.block(x, y, w, h, C.hi, 2);
  else if (on) T.block(x, y, w, h, over ? o.fillHi || C.selhi : o.fill || C.sel, 2);
  else { if (over) T.block(x, y, w, h, C.faint, 2); T.frame(x, y, w, h, over ? C.ink : C.line, 2, o.dash); }
  const c = down ? C.black : on ? o.onText || C.on : over ? (o.text ? o.text : C.hi) : o.text || C.ink;
  const x0 = x + ((w - iw - n * 6) >> 1), y0 = y + 3;
  icon(ic, x0, y + 4, down || on ? c : o.iconCol || c);
  if (typeof label === 'string') tx(x0 + iw, y0, label, c);
  else segs(x0 + iw, y0, label.map(([t, col]) => [t, down || on ? c : col]));
  R(id, x, y, w, h, { click: o.act, tip: o.tip, down: o.down, up: o.up });
  return w;
}
const onoff = (id, x, y, on, act, tip) => btn(id, x, y, on ? 'On' : 'Off', { on, w: 45, act, tip });
function row(x, y, items, gap = 6) { for (const it of items) x += btn(it.id, x, y, it.label, it) + gap; return x; } // buttons side by side

// a level: a dotted track, solid up to the value, a 4 x 10 handle. One text row high. o.snap is a value the
// handle sticks to (marked above and below the track); Shift lets it pass.
function slider(id, x, y, w, get, set, o = {}) {
  const v = clamp(get(), 0, 1), over = hot(id), hx = x + Math.round(v * (w - 1)), col = o.col || C.acc, snap = o.snap;
  const stick = (val, e) => snap !== undefined && !(e && e.shiftKey) && Math.abs(val - snap) < 0.035 ? snap : val;
  T.dots(x, y + 5, w, 2, o.off ? C.faint : C.line);
  if (snap !== undefined) { const sx = x + Math.round(snap * (w - 1)); T.fill(sx, y + 1, 2, 3, o.off ? C.faint : C.dim); T.fill(sx, y + 8, 2, 3, o.off ? C.faint : C.dim); }
  if (o.off) { T.fill(hx - 1, y + 1, 4, 10, C.line); return; }
  T.fill(x, y + 5, hx - x, 2, col);
  T.fill(hx - 2, y, 6, 12, C.bg); T.fill(hx - 1, y + 1, 4, 10, over ? C.white : C.hi);
  R(id, x - 3, y, w + 6, 12, { tip: o.tip, cursor: 'ew',
    down: (m, e) => { const a = (m.x - x) / (w - 1); if (Math.abs(a - get()) > 0.06) set(stick(clamp(a, 0, 1), e)); active.v0 = get(); active.x0 = m.x; },
    drag: (m, e) => set(stick(clamp(active.v0 + (m.x - active.x0) / (w - 1) * (e.shiftKey ? 0.1 : 1), 0, 1), e)),
    dbl: () => set(o.def === undefined ? 0.75 : o.def),
    wheel: e => set(clamp(get() + (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? 0.004 : 0.02), 0, 1)) });
}
// a fader: the same, upright, with a mark at 0 dB
function fader(id, x, y, w, h, get, set, o = {}) {
  const v = clamp(get(), 0, 1), over = hot(id), cx = x + (w >> 1) - 1, travel = h - 8, hy = y + h - 4 - Math.round(v * travel), col = o.muted ? C.dim : C.acc;
  T.dots(cx, y, 2, h, C.line); T.fill(cx, hy, 2, y + h - hy, col);
  T.fill(cx - 4, y + h - 4 - Math.round(0.75 * travel), 10, 1, C.dim);
  T.block(cx - 6, hy - 4, 14, 8, over ? C.hi : col, 1); T.fill(cx - 3, hy - 1, 8, 2, C.bg);
  R(id, x, y, w, h, { tip: o.tip, cursor: 'ns',
    down: m => { const at = (y + h - 4 - m.y) / travel; if (Math.abs(at - get()) > 0.06) set(clamp(at, 0, 1)); active.v0 = get(); active.y0 = m.y; },
    drag: (m, e) => set(clamp(active.v0 + (active.y0 - m.y) / travel * (e.shiftKey ? 0.1 : 1), 0, 1)),
    dbl: () => set(0.75), wheel: e => set(clamp(get() + (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? 0.004 : 0.02), 0, 1)) });
}
// a meter is a row of lamps: 3 pixels lit, 1 dark
function meter(x, y, w, h, v) {
  const n = Math.floor((w + 1) / 4), lit = Math.round(clamp(v, 0, 1) * n);
  for (let i = 0; i < n; i++) T.fill(x + i * 4, y, 3, h, i >= lit ? C.faint : i >= n * 0.9 ? C.bad : i >= n * 0.75 ? (S.mode === 'colour' ? C.warn : C.hi) : S.mode === 'colour' ? C.ok : C.acc);
}
function vmeter(x, y, w, h, v) {
  const n = Math.floor((h + 1) / 3), lit = Math.round(clamp(v, 0, 1) * n);
  for (let i = 0; i < n; i++) T.fill(x, y + h - 2 - i * 3, w, 2, i >= lit ? C.faint : i >= n * 0.9 ? C.bad : S.mode === 'colour' ? C.ok : C.hi);
}

// a pane: a frame with stepped corners, its name set into the top line. Returns the room inside.
function pane(x, y, w, h, title, o = {}) {
  T.frame(x, y, w, h, C.line, 4);
  let tx0 = x + 12;
  const tabW = t => t.label.length * 6 + 6 + (t.icon ? 15 : 0), all = list => list.reduce((a, t) => a + tabW(t) + 6, 0);
  const tabs = (list, x0, dir) => { // set into the frame: a choice is a tab, something to do is a sign and a verb
    if (dir < 0) x0 -= all(list) - 6;
    T.fill(x0 - 3, y, all(list), 1, C.bg);
    for (const t of list) { const tw = tabW(t), over = hot(t.id), c = t.on ? C.on : t.lit || over ? C.hi : t.icon ? C.ink : C.dim;
      if (t.on) T.block(x0, y - 6, tw, 12, over ? C.selhi : C.sel, 1); else if (over) T.block(x0, y - 6, tw, 12, C.faint, 1);
      if (t.icon) icon(t.icon, x0 + 3, y - 5, c);
      tx(x0 + 3 + (t.icon ? 15 : 0), y - 6, t.label, c);
      if (t.act) R(t.id, x0, y - 6, tw, 12, { click: t.act, tip: t.tip });
      x0 += tw + 6; }
  };
  if (Array.isArray(title) && title[0] && title[0].label) tabs(title, tx0, 1);
  else if (title) { const list = typeof title === 'string' ? [[title, C.info]] : title; T.fill(tx0 - 3, y, len(list) * 6 + 6, 1, C.bg); segs(tx0, y - 6, list); }
  if (o.tabs) tabs(o.tabs, x + w - 12, -1);
  if (o.note) { T.fill(x + w - 15 - o.note.length * 6, y, o.note.length * 6 + 6, 1, C.bg); txr(x + w - 12, y - 6, o.note, C.dim); }
  return { x: x + 6, y: y + 12, w: w - 12, h: h - 18 };
}

// a list scrolls by whole rows and keeps the current row in sight
function list(id, x, y, w, h, n, rh, draw, cur) {
  const rows = Math.max(1, Math.floor(h / rh)), max = Math.max(0, n - rows); let top = clamp(scroll[id] || 0, 0, max);
  if (cur !== undefined && seen[id] !== cur) { seen[id] = cur; if (cur < top) top = cur; else if (cur >= top + rows) top = cur - rows + 1; top = clamp(top, 0, max); }
  scroll[id] = top;
  R(id, x, y, w, h, { wheel: e => { scroll[id] = clamp(top + (e.deltaY > 0 ? 2 : -2), 0, max); } });
  T.clip(x, y, w, rows * rh);
  for (let i = top; i < Math.min(n, top + rows); i++) draw(i, x, y + (i - top) * rh, max ? w - 6 : w);
  T.unclip();
  if (max) { const th = Math.max(6, Math.round(rows * rh * rows / n)), ty = y + Math.round((rows * rh - th) * top / max); T.dots(x + w - 2, y, 1, rows * rh, C.line); T.fill(x + w - 3, ty, 3, th, C.dim); }
}
// the lit bar: the row that is current is shown in inverse video
function bar(id, x, y, w, cur, o = {}) {
  const over = hot(id);
  if (cur) T.block(x, y, w, 12, over ? C.selhi : C.sel, 1); else if (over) T.block(x, y, w, 12, C.faint, 1);
  R(id, x, y, w, 12, { click: o.act, tip: o.tip });
  return cur ? C.on : null;
}
const playIcon = (x, y, c) => { for (let i = 0; i < 7; i++) T.fill(x, y + i, i < 4 ? i + 1 : 7 - i, 1, c); };
const swatch = (x, y, a, b) => { for (let j = 0; j < 8; j++) { T.fill(x, y + j, 8 - j, 1, a); T.fill(x + 8 - j, y + j, j, 1, b); } };
const light = h => h === '#000000' ? C.faint : real(...M.hex(h));

/* ---- the stage view: light is ordered dither in the lights' own colours */
let lum = new Float32Array(0);
function stage(x0, y0, w, h, colourOf, mini) {
  if (lum.length < w * h * 3) lum = new Float32Array(w * h * 3); lum.fill(0, 0, w * h * 3);
  const X = v => Math.round(w * (0.04 + v * 0.92)), Y = v => Math.round(h * (0.05 + v * 0.9)), u = Math.min(w, h * 1.7) / 100;
  const add = (x, y, r, g, b, a) => { const i = (y * w + x) * 3; lum[i] += r * a; lum[i + 1] += g * a; lum[i + 2] += b * a; };
  const glow = (cx, cy, rad, c, f) => { for (let y = Math.max(0, Math.floor(cy - rad)); y < Math.min(h, cy + rad); y++) for (let x = Math.max(0, Math.floor(cx - rad)); x < Math.min(w, cx + rad); x++) {
    const d = Math.hypot(x - cx, y - cy) / rad; if (d < 1) add(x, y, c[0], c[1], c[2], f(d) * c[3] / 255); } };
  for (const f of D.FIX) {
    const c = colourOf(f), v = c[3]; if (v < 0.01) continue; const x = X(f.x), y = Y(f.y);
    if (f.group === 'blind' || f.group === 'drum') { glow(x, y, u * (f.group === 'blind' ? 13 : 16), c, d => d < 0.25 ? 0.95 - d * 2 : 0.45 * (1 - (d - 0.25) / 0.75)); continue; }
    if (f.group === 'bar') { glow(x, y, u * 12, c, d => 0.5 * (1 - d)); continue; }
    // a beam: down from the back truss, up from the front edge, swinging for the heads
    let ang = f.group === 'front' ? -Math.PI / 2 : Math.PI / 2, ln = h * (f.group === 'front' ? 0.5 : 0.62), wd = 0.22;
    if (f.group === 'head') { ang += (f.x < 0.5 ? -1 : 1) * (-0.55 + 0.3 * Math.sin((S.still ? 0 : now / 1000) * 0.8 + f.x)); ln = h * 0.8; wd = 0.1; }
    else ang += (0.5 - f.x) * (f.group === 'front' ? -0.5 : 0.5);
    const dx = Math.cos(ang), dy = Math.sin(ang), ex = x + dx * ln, ey = y + dy * ln, sp = ln * wd;
    const bx0 = Math.max(0, Math.floor(Math.min(x, ex - sp, ex + sp))), bx1 = Math.min(w, Math.ceil(Math.max(x, ex - sp, ex + sp)) + 1), by0 = Math.max(0, Math.floor(Math.min(y, ey - sp, ey + sp))), by1 = Math.min(h, Math.ceil(Math.max(y, ey - sp, ey + sp)) + 1);
    for (let py = by0; py < by1; py++) for (let px = bx0; px < bx1; px++) {
      const t = ((px - x) * dx + (py - y) * dy) / ln; if (t < 0 || t > 1) continue;
      if (Math.abs((px - x) * -dy + (py - y) * dx) <= t * sp) add(px, py, c[0], c[1], c[2], 0.8 * v * (1 - t) / 255);
    }
  }
  if (!mini) { // the floor: truss, stage edge, drum riser
    T.clip(x0, y0, w, h);
    T.hline(x0 + X(0.03), y0 + Y(0.13), X(0.97) - X(0.03), C.line);
    T.line(x0 + X(0), y0 + Y(0.99), x0 + X(0.1), y0 + Y(0.3), C.line); T.hline(x0 + X(0.1), y0 + Y(0.3), X(0.9) - X(0.1), C.line); T.line(x0 + X(0.9), y0 + Y(0.3), x0 + X(1), y0 + Y(0.99), C.line);
    const rw = Math.round(u * 16), rh = Math.round(u * 7); T.frame(x0 + X(0.5) - (rw >> 1), y0 + Y(0.58) - (rh >> 1), rw, rh, C.line, 4);
    T.unclip();
  }
  const BY = T.BAYER, LV = mini ? 2 : 4; // levels per colour channel; the rest is pattern
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const i = (y * w + x) * 3, r = lum[i] - 0.04, g = lum[i + 1] - 0.04, b = lum[i + 2] - 0.04; if (r <= 0 && g <= 0 && b <= 0) continue;
    const t = (BY[((y & 3) << 2) | (x & 3)] + 0.5) / 16, q = v => v <= 0 ? 0 : Math.min(LV, Math.floor(Math.min(1, v) * LV + t)) * 255 / LV;
    const R1 = q(r), G1 = q(g), B1 = q(b); if (R1 + G1 + B1 > 0) T.px(x0 + x, y0 + y, real(R1, G1, B1));
  }
  if (mini) return;
  for (const f of D.FIX) { // the lights themselves: small stepped squares
    const c = colourOf(f), x = x0 + X(f.x), y = y0 + Y(f.y), r = Math.max(2, Math.round(u * 1.4)), s = 2 * r + 1, sel = S.fix.includes(f.id);
    const body = c[3] > 0.02 ? real(...c.slice(0, 3).map(n => Math.round(n * (0.35 + 0.65 * c[3])))) : C.bg;
    if (f.group === 'bar') { const bh = Math.round(u * 12); T.fill(x - 1, y - (bh >> 1), 3, bh, body); T.frame(x - 2, y - (bh >> 1) - 1, 5, bh + 2, sel ? C.hi : C.line, 1); if (sel) T.frame(x - 5, y - (bh >> 1) - 4, 11, bh + 8, C.hi, 2); continue; }
    T.block(x - r, y - r, s, s, body, 2); T.frame(x - r, y - r, s, s, sel ? C.hi : C.line, 2);
    if (sel) T.frame(x - r - 3, y - r - 3, s + 6, s + 6, C.hi, 2);
  }
  R('stage', x0, y0, w, h, { cursor: 'cross', tip: 'Click a light to select it, Shift-click to add',
    down: (m, e) => { let best = -1, bd = 100; for (const f of D.FIX) { const d = Math.hypot(m.x - x0 - X(f.x), m.y - y0 - Y(f.y)); if (d < bd && d < 9) { bd = d; best = f.id; } } act.fixPick(best, e.shiftKey); } });
}

/* ---- header and footer */
const GEM = (() => { // a gem: an apex above and below a square girdle
  const v = [[0, 1, 0], [0, -1.25, 0]]; for (let i = 0; i < 4; i++) v.push([Math.cos(i * Math.PI / 2), 0.2, Math.sin(i * Math.PI / 2)]);
  const e = []; for (let i = 0; i < 4; i++) e.push([0, 2 + i], [1, 2 + i], [2 + i, 2 + (i + 1) % 4]);
  return { v, e };
})();
function logo(x, y) { // 21 x 23 pixels at x, y
  const a = S.still ? 0.6 : now / 1000 * 0.9, ca = Math.cos(a), sa = Math.sin(a), cb = Math.cos(0.38), sb = Math.sin(0.38), R = 9.4, cx = x + 10, cy = y + 10;
  const pts = GEM.v.map(([vx, vy, vz]) => { const rx = vx * ca + vz * sa, rz = vz * ca - vx * sa; return [cx + Math.round(rx * R), cy - Math.round((vy * cb - rz * sb) * R), vy * sb + rz * cb]; });
  const edges = GEM.e.map(([i, j]) => [pts[i], pts[j], pts[i][2] + pts[j][2]]).sort((p, q) => p[2] - q[2]); // far ones first
  for (const [p, q, z] of edges) T.line(p[0], p[1], q[0], q[1], z < -0.25 ? C.line : z < 0.6 ? C.ink : C.hi);
}
function header() {
  const y = 6, narrow = W < 800; let x = 6;
  logo(x, y + 1); x += 27; T.text(B, x, y, 'HEDRON', C.hi); x += 84;
  let r = W - 6;
  // the lights, right to left: the switch that kills them, their master level as a bar to drag, the output they go to
  const bw = btnW('Blackout'), barW = narrow ? 96 : 132, dev = W >= 1000 ? 'DMX USB Pro' : '', dark = S.blackout;
  r -= bw; btn('blackout', r, y + 3, 'Blackout', { icon: 'blackout', on: dark, fill: C.badsel, fillHi: C.badhi, onText: C.white, text: C.bad, act: () => { S.blackout = !S.blackout; }, tip: dark ? 'Switch the lights back on' : 'Switch every light off, right now' });
  r -= 3 + barW; { const over = hot('bright'), in0 = r + 2, inW = barW - 4, fw = Math.round(inW * clamp(S.brightness, 0, 1)), at = m => clamp((m.x - in0) / (inW - 1), 0, 1);
    T.frame(r, y + 3, barW, 18, over ? C.ink : C.line, 2);
    if (dark) T.dots(in0, y + 5, fw, 14, C.line); else T.fill(in0, y + 5, fw, 14, over ? C.selhi : C.sel);
    tx(r + 6, y + 6, 'Lights', dark ? C.dim : C.on); txr(r + barW - 6, y + 6, dark ? 'dark' : Math.round(S.brightness * 100) + '%', dark ? C.bad : C.on);
    R('bright', r, y + 3, barW, 18, { cursor: 'ew', tip: 'How bright the lights are, all together: drag, wheel, double-click for 100%', down: m => { S.brightness = at(m); }, drag: m => { S.brightness = at(m); }, dbl: () => { S.brightness = 1; },
      wheel: e => { S.brightness = clamp(S.brightness + (e.deltaY < 0 ? 1 : -1) * (e.shiftKey ? 0.004 : 0.02), 0, 1); } }); }
  if (dev) { r -= 6 + dev.length * 6; tx(r, y + 6, dev, C.dim); r -= 12; T.fill(r, y + 9, 6, 6, dark ? C.bad : C.ok); R('dmx', r, y + 3, 18 + dev.length * 6, 18, { tip: 'The lights go out through ' + dev + ': connected' }); }
  const stageL = narrow ? 'Stage' : 'Stage mode', gig = narrow ? 'Check' : 'Check gig';
  r -= 6 + btnW(stageL); btn('stagemode', r, y + 3, stageL, { icon: 'screen', tip: 'Stage mode: big buttons for the gig (F12)' });
  r -= 6 + btnW(gig); btn('gig', r, y + 3, gig, { icon: 'check', tip: 'Check that everything is ready for the gig', text: C.ok });
  const room = Math.floor((r - 6 - x - 27) / 6) - 1; // characters left for the set's name
  if (room >= 3) x += btn('set', x, y + 3, [[fit(D.setName, room), C.hi], ['*', C.ink]], { icon: 'folder', tip: 'New set, Open, Save, Save as' }) + 6;
  if (x + btnW(D.place) <= r - 6) btn('at', x, y + 3, [[D.place, C.hi]], { icon: 'pin', tip: 'Where are we playing?' });
  T.hline(6, 35, W - 12, S.blackout ? C.bad : C.line);
}
const TABS = [['set', 'Set'], ['show', 'Show'], ['timeline', 'Timeline'], ['lights', 'Lights'], ['mixer', 'Mixer'], ['help', 'Help'], ['settings', 'Settings']];
function footer(ty, fy) {
  const s = M.song(), pi = M.partIndex(), p = s.parts[pi];
  T.hline(6, ty - 7, W - 12, C.line);
  let x = 6; const by = ty + 6;
  // the controls are keys with a sign only: play, twice the size of the rest (green: it will play, red: it will
  // stop), then the song before and after, then the part before and after
  { const over = hot('play'), down = held('play'), c = down ? C.black : C.white;
    T.block(x, ty, 30, 30, down ? C.hi : S.playing ? (over ? C.badhi : C.badsel) : over ? C.gohi : C.go, 4);
    if (S.playing) T.fill(x + 8, ty + 8, 14, 14, c); else for (let j = 0; j < 17; j++) T.fill(x + 10, ty + 7 + j, Math.min(j, 16 - j) + 1, 1, c);
    R('play', x, ty, 30, 30, { click: act.play, tip: (S.playing ? 'Stop' : 'Play') + ' (Space)' }); x += 36; }
  const key = (id, ic, a, t, gap) => { x += btn(id, x, by, '', { icon: ic, act: a, tip: t }) + gap; };
  key('songprev', 'prevsong', () => act.stepSong(-1), 'Go to the song before (Page Up)', 3); key('songnext', 'nextsong', () => act.stepSong(1), 'Go to the next song (Page Down)', 6);
  key('prev', 'left', () => act.stepPart(-1), 'Go to the part before (Alt+Left)', 3); key('next', 'right', () => act.stepPart(1), 'Go to the next part (Alt+Right)', 12);
  T.text(B, x, ty + 3, M.text.time(), S.playing ? C.run : C.hi); x += 84 + 12;
  tx(x, ty + 3, 'bar', C.dim); tx(x, ty + 15, M.text.bar(), C.num); x += 36;
  const beat = Math.floor(S.pos % 4); for (let i = 0; i < 4; i++) { if (S.playing && i === beat) T.fill(x + i * 9, ty + 12, 6, 6, i ? C.acc : C.hi); else T.frame(x + i * 9, ty + 12, 6, 6, C.line); } x += 42;
  tx(x, ty + 3, 'BPM', C.dim); tx(x, ty + 15, String(s.bpm), C.num); x += 30;
  const w = W - 6 - x; if (w > 60) { // what plays now, what comes next, and the song as a strip of its parts
    T.clip(x, ty, w, 30);
    segs(x, ty + 3, [[String(S.song + 1).padStart(2, '0') + ' ', C.dim], [s.name + '  ', C.hi], ['now ', C.dim], [p.name + '  ', C.hot], ['then ', C.dim], [M.text.next() + '  ', C.ink], [M.text.nextin(), C.dim]]);
    T.unclip();
    const X = b => x + Math.round(b / s.bars * w);
    s.parts.forEach((q, i) => { const a = X(q.bar), b = X(q.bar + q.bars) - 2; if (b - a < 1) return;
      if (S.mode === 'colour') { if (i < pi) T.dots(a, ty + 20, b - a, 6, light(q.look.a)); else { const h2 = (b - a) >> 1; T.fill(a, ty + 20, h2, 6, light(q.look.a)); T.fill(a + h2, ty + 20, b - a - h2, 6, light(q.look.level ? q.look.b : q.look.a)); } if (i === pi) T.frame(a - 1, ty + 19, b - a + 2, 8, C.white); }
      else if (i < pi) T.fill(a, ty + 20, b - a, 6, C.line); else if (i === pi) T.fill(a, ty + 20, b - a, 6, C.acc); else T.frame(a, ty + 20, b - a, 6, C.line);
      R('strip' + i, a, ty + 17, b - a + 2, 12, { click: () => act.part(i), tip: q.name + ', ' + q.bars + ' bars' }); });
    const hx = x + Math.round(S.pos / s.beats * (w - 2)); T.fill(hx - 1, ty + 17, 4, 12, C.bg); T.fill(hx, ty + 18, 2, 10, S.playing ? C.run : C.hi);
  }
  x = 6;
  TABS.forEach(([id, name], i) => { const on = S.tab === id, key = 'tab' + id, over = hot(key), tw = 6 + 12 + 6 + Math.max(name.length, 6) * 6 + 6;
    T.block(x, fy, tw, 18, on ? (over ? C.selhi : C.sel) : over ? C.line : C.faint, 2); tx(x + 6, fy + 3, 'F' + (i + 1), on ? C.on : C.dim); tx(x + 24, fy + 3, name, on ? C.on : over ? C.hi : C.ink);
    R(key, x, fy, tw, 18, { click: () => act.tab(id) }); x += tw + 6; });
  const hint = tip || 'Space: play / stop   PgUp / PgDn: song   1 to 8: flash pads';
  if (W - 6 - x > 60) txr(W - 6, fy + 3, fit(hint, Math.floor((W - 12 - x) / 6)), tip ? C.ink : C.dim);
}

/* ---- pages */
function songRow(i, x, y, w, wide) {
  const s = D.SONGS[i], cur = i === S.song, on = bar('song' + i, x, y, w, cur, { act: () => act.song(i), tip: s.after === 'go' ? 'Goes on into the next song' : 'Waits for PLAY' });
  const go = 'go' + i, c = on || C.ink, d = on || C.dim;
  if (cur && S.playing) T.fill(x + 4, y + 4, 5, 5, c); else playIcon(x + 5, y + 3, hot(go) ? C.hi : c);
  R(go, x, y, 12, 12, { click: () => act.playSong(i), tip: (cur && S.playing ? 'Stop ' : 'Play ') + s.name });
  tx(x + 15, y, String(i + 1).padStart(2, '0'), d);
  const right = wide ? 18 : 6, n = Math.floor((w - 33) / 6) - right;
  tx(x + 33, y, fit(s.name, n), c);
  if (wide) { txr(x + w - 3 - 14 * 6, y, String(s.bpm), on || C.num); txr(x + w - 3 - 7 * 6, y, M.mmss(s.len), on || C.num); txr(x + w - 3, y, s.after === 'go' ? 'go on' : 'wait', d); }
  else txr(x + w - 3, y, M.mmss(s.len), on || C.num);
}
function pageShow(x, y, w, h) {
  const s = M.song(), pi = M.partIndex(), wide = W >= 1000, Lw = W >= 1200 ? 282 : wide ? 216 : 186, Rw = W >= 1200 ? 258 : 234, cx = x + Lw + 6, cw = w - Lw - Rw - 12;
  // setlist
  let p = pane(x, y, Lw, 96, 'Setlist', { tabs: [{ id: 'editset', icon: 'pencil', label: 'Edit', act: () => act.tab('set'), tip: 'The songs and their order: Set page' }] });
  list('songs', p.x, p.y, p.w, p.h, D.SONGS.length, 12, (i, a, b, c) => songRow(i, a, b, c, false), S.song);
  // parts
  p = pane(x, y + 108, Lw, h - 108, [['Parts of ', C.info], [fit(s.name, Math.floor(Lw / 6) - 20), C.hi]], { note: (pi + 1) + '/' + s.parts.length });
  const low = h < 300, lh = low ? p.h : p.h - 24 - 6;
  list('parts', p.x, p.y, p.w, lh, s.parts.length, 12, (i, a, b, c) => {
    const q = s.parts[i], on = bar('part' + i, a, b, c, i === pi, { act: () => act.part(i) }), col = on || (i < pi ? C.dim : C.ink), d = on || C.dim;
    if (i === pi + 1 && (S.still || now % 1100 < 550)) tx(a, b, '>', C.hot);
    txr(a + 21, b, String(i + 1), d); swatch(a + 27, b + 2, light(q.look.level ? q.look.a : '#000000'), light(q.look.level ? q.look.b : '#000000'));
    const n = Math.floor((c - 39 - 3) / 6), lookN = n - 13 - 8;
    tx(a + 39, b, fit(q.name, lookN >= 5 ? 12 : n - 8), col); if (lookN >= 5) tx(a + 39 + 13 * 6, b, fit(q.look.name, lookN), d);
    txr(a + c - 3, b, q.bars + ' bars', d);
  }, pi);
  const fy = p.y + lh + 6; if (!low) T.dots(p.x, fy - 3, p.w, 1, C.line);
  if (low) { /* no room */ } else if (p.w >= 228) { segs(p.x + 3, fy, [['Fade in ', C.dim], ["Look's own", C.ink], ['  Fade out ', C.dim], ['Cut', C.ink]]); segs(p.x + 3, fy + 12, [['Ramp ', C.dim], ['None', C.ink]]); }
  else { segs(p.x + 3, fy, [['Fade in ', C.dim], ["Look's own", C.ink]]); segs(p.x + 3, fy + 12, [['Out ', C.dim], ['Cut', C.ink], ['  Ramp ', C.dim], ['None', C.ink]]); }
  // flash pads
  const cols = cw >= 420 ? 4 : 2, rows = 8 / cols, ph = 18 + rows * 18 + (rows - 1) * 3;
  p = pane(cx, y + h - ph, cw, ph, 'Flash pads', { tabs: [0, 1, 2].map(i => ({ id: 'padpage' + i, label: (i * 8 + 1) + '-' + (i * 8 + 8), on: i === S.padPage, lit: D.PADS.some(q => S.held[q.id] && (q.id >> 3) === i), act: () => { S.padPage = i; }, tip: 'Show these flash pads' })) });
  const pw = Math.floor((p.w - (cols - 1) * 6) / cols);
  for (let k = 0; k < 8; k++) { const q = D.PADS[S.padPage * 8 + k], px = p.x + (k % cols) * (pw + 6), py = p.y + Math.floor(k / cols) * 21, id = 'pad' + q.id, on = !!S.held[q.id], over = hot(id), latch = q.flags.includes('L');
    if (on) T.block(px, py, pw, 18, C.hi, 2); else { T.block(px, py, pw, 18, C.well, 2); T.frame(px, py, pw, 18, over ? C.ink : C.line, 2, latch); }
    if (!on && S.mode === 'colour' && q.colour && q.colour !== '#000000') T.fill(px + 2, py + 15, pw - 4, 2, T.hex(q.colour));
    tx(px + 6, py + 3, String(k + 1), on ? C.black : C.dim); tx(px + 18, py + 3, fit(q.name, Math.floor((pw - 24) / 6) - (q.flags ? q.flags.length + 1 : 0)), on ? C.black : C.ink); txr(px + pw - 6, py + 3, q.flags, on ? C.black : C.dim);
    R(id, px, py, pw, 18, { down: () => act.padDown(q.id), up: () => act.padUp(q.id), tip: q.name + ': hold to flash' + (latch ? ' (latches)' : '') }); }
  // stage
  p = pane(cx, y, cw, h - ph - 12, [['Stage ', C.info], [p0look(), C.hi]], { note: fit(M.text.selection(), Math.max(0, Math.floor(cw / 6) - 30)) });
  stage(p.x - 3, p.y - 3, p.w + 6, p.h + 6, M.fixtureNow, false);
  // channels or library
  p = pane(x + w - Rw, y, Rw, h, [{ id: 'sidech', label: 'Channels', on: !S.library, act: () => { S.library = false; }, tip: 'The channels of the selected lights' }, { id: 'sidelib', label: 'Library', on: S.library, act: () => { S.library = true; }, tip: 'Looks to choose from' }]);
  if (!S.library) {
    tx(p.x, p.y, fit(M.text.selection(), Math.floor(p.w / 6)), C.hi);
    row(p.x, p.y + 15, [{ id: 'fixall', label: 'All', act: act.fixAll }, { id: 'fixfront', label: 'Front', act: () => act.fixGroup('front') }, { id: 'fixback', label: 'Back', act: () => act.fixGroup('back') }, { id: 'fixhead', label: 'Heads', act: () => act.fixGroup('head') }].map(b => Object.assign(b, { icon: 'sel', tip: 'Select these lights' })), 3);
    T.dots(p.x, p.y + 38, p.w, 1, C.line);
    let cy = p.y + 45; const sw = p.w - 42 - 6 - 6 - 24 - 6 - 78;
    const end = p.y + p.h;
    D.EDIT.forEach((e, i) => { if (cy + 18 > end) return; tx(p.x, cy + 3, e[0], C.ink);
      slider('edit' + i, p.x + 48, cy + 3, sw, () => S.edit[i], v => { S.edit[i] = v; }, { col: S.mode === 'colour' ? T.hex(e[1]) : C.acc, def: 0, tip: e[0] + ': drag, Shift for fine' });
      txr(p.x + 48 + sw + 6 + 24, cy + 3, String(Math.round(S.edit[i] * 255)), C.num);
      btn('fx' + i, p.x + p.w - 78, cy, S.fxOf[i] ? D.FXS[S.fxOf[i]] : 'None', { icon: FXICON[S.fxOf[i]], w: 78, on: !!S.fxOf[i], text: C.dim, act: () => act.fx(i), tip: 'Effect on this channel: click for the next one' }); cy += 21; });
    cy += 6; if (cy + 12 <= end) ['#ff2a1f', '#ff7a1a', '#ffd21a', '#30e050', '#19d3ff', '#2a5cff', '#9a3cff', '#ffffff'].forEach((c, i) => { const id = 'sw' + i; T.block(p.x + i * 18, cy, 12, 12, real(...M.hex(c)), 1); if (hot(id)) T.frame(p.x + i * 18 - 2, cy - 2, 16, 16, C.hi, 2); R(id, p.x + i * 18, cy, 12, 12, { tip: 'Set the selected lights to this color' }); });
    const left = Math.floor((end - cy - 24) / 12) * 12; if (left >= 12) { T.clip(p.x, cy + 24, p.w, left); wrap(p.x, cy + 24, p.w, 'Click a light in the stage view, Shift-click to add. A change on one selected channel goes to all of them.', C.dim); T.unclip(); }
  } else {
    let cy = p.y;
    row(p.x, cy, [['starter', 'Starter'], ['factory', 'Factory'], ['mine', 'My looks']].map(([k, n]) => ({ id: 'lib' + k, label: n, on: S.libPage === k, act: () => { S.libPage = k; }, tip: 'Looks from this shelf' })), 3); cy += 21;
    let mx = p.x; [['all', 'All'], ['calm', 'Calm'], ['colour', 'Color'], ['hits', 'Hits'], ['strobe', 'Strobe']].forEach(([k, n]) => { const bw2 = btnW(n); if (mx + bw2 > p.x + p.w) { mx = p.x; cy += 21; } btn('mood' + k, mx, cy, n, { on: S.mood === k, act: () => { S.mood = k; }, tip: k === 'all' ? 'Show every look' : 'Show only looks of this kind' }); mx += bw2 + 3; }); cy += 24;
    T.dots(p.x, cy - 3, p.w, 1, C.line);
    const slot = S.libPage === 'starter' ? 'G' : S.libPage === 'factory' ? 'A' : 'M';
    list('looks', p.x, cy, p.w, p.y + p.h - cy, D.LOOKS.length, 18, (i, a, b, c) => { const l = D.LOOKS[i], id = 'look' + i, cur = i === S.selLook, off = S.mood !== 'all' && l.mood !== S.mood, over = hot(id);
      if (cur) T.block(a, b, c, 18, over ? C.selhi : C.sel, 2); else if (over) T.block(a, b, c, 18, C.faint, 2);
      T.fill(a + 3, b + 2, 30, 14, C.black); if (!off) stage(a + 3, b + 2, 30, 14, f => { const q = M.lookAt(l, f, 0.2, 0.7); if (l.kind === 'chase') q[3] = 0.5; if (l.kind === 'strobe') q[3] = 0.8; return q; }, true);
      T.frame(a + 2, b + 1, 32, 16, cur ? C.on : C.line);
      tx(a + 39, b + 3, (slot + (i + 1)).padEnd(4), cur ? C.on : C.dim); tx(a + 63, b + 3, fit(l.name, Math.floor((c - 66) / 6)), cur ? C.on : off ? C.line : C.ink);
      R(id, a, b, c, 18, { click: () => act.look(i), tip: l.name + ': click to see it on the stage' }); });
  }
}
const p0look = () => M.song().parts[M.partIndex()].look.name;

function pageSet(x, y, w, h) {
  row(x, y - 6, [{ id: 'saveset', icon: 'save', label: 'Save', tip: 'Save the set (Ctrl+S)' }, { id: 'undo', icon: 'undo', label: 'Undo', tip: 'Undo the last change (Ctrl+Z)' }]);
  const sw = btnW('Set up'); btn('setup', x + w - sw, y - 6, 'Set up', { icon: 'gear', tip: 'Audio, MIDI and DMX devices' }); txr(x + w - sw - 12, y - 3, M.text.total(), C.dim);
  y += 24; h -= 24;
  const Ow = 162, Sw = clamp(Math.round(w * 0.3 / 6) * 6, 174, 330), tx0 = x + Sw + 6, tw = w - Sw - Ow - 12;
  let p = pane(x, y, Sw, h, 'Songs', { tabs: [{ id: 'addsong', icon: 'plus', label: 'Add', act: () => { }, tip: 'Add a song to the set' }] });
  list('setsongs', p.x, p.y, p.w, p.h, D.SONGS.length, 12, (i, a, b, c) => songRow(i, a, b, c, c >= 250), S.song);
  // sample pads, metronome, cues
  const three = tw >= 560, low = h < 260, mh = low ? 39 : 57, eh = three ? 57 : 57 + 12 + mh, ey = y + h - eh;
  const ex = (px, pw, name, on, toggle, get, set, note) => { const q = pane(px, ey + (eh - (three ? 57 : mh)), pw, three ? 57 : mh, name, { tabs: [{ id: 'edit' + name, icon: 'pencil', label: 'Edit', act: () => { }, tip: 'Edit the ' + name.toLowerCase() }] });
    onoff('on' + name, q.x, q.y, on, toggle, 'Switch the ' + name.toLowerCase() + (on ? ' off' : ' on')); slider('vol' + name, q.x + 54, q.y + 3, q.w - 54 - 36, get, set, { snap: 0.75, tip: 'Volume: drag, Shift for fine, double-click for 0 dB' }); txr(q.x + q.w, q.y + 3, M.dB(get()), C.num);
    if (three || !low) tx(q.x, q.y + 24, fit(note, Math.floor(q.w / 6)), C.dim); };
  const mw = three ? Math.floor((tw - 12) * 0.28 / 6) * 6 : (tw - 6) >> 1;
  ex(tx0, mw, 'Metronome', S.metro, () => { S.metro = !S.metro; }, () => S.metroVol, v => { S.metroVol = v; }, 'Click, every beat.');
  ex(tx0 + mw + 6, mw, 'Spoken cues', S.cues, () => { S.cues = !S.cues; }, () => S.cueVol, v => { S.cueVol = v; }, 'Song names, count-in.');
  p = three ? pane(tx0 + 2 * mw + 12, ey, tw - 2 * mw - 12, 57, 'Sample pads') : pane(tx0, ey, tw, 57, 'Sample pads');
  const pw = Math.floor((p.w - 18) / 4);
  D.SAMPLES.forEach((n, i) => { const id = 'smp' + i, px = p.x + (i % 4) * (pw + 6), py = p.y + (i >> 2) * 21, on = held(id);
    if (on && n) T.block(px, py, pw, 18, C.hi, 2); else { if (n) T.block(px, py, pw, 18, C.well, 2); T.frame(px, py, pw, 18, n ? (hot(id) ? C.ink : C.line) : C.faint, 2, !n); }
    tx(px + 6, py + 3, String(i + 1), on && n ? C.black : C.dim); tx(px + 18, py + 3, fit(n || 'Empty', Math.floor((pw - 24) / 6)), on && n ? C.black : n ? C.ink : C.line);
    R(id, px, py, pw, 18, { down: () => { }, tip: n ? 'Play ' + n : 'An empty pad' }); });
  // tracks
  p = pane(tx0, y, tw, h - eh - 12, [['Tracks of ', C.info], [fit(M.song().name, Math.floor(tw / 6) - 30), C.hi]], { tabs: [{ id: 'edittracks', icon: 'pencil', label: 'Edit', on: S.editTracks, act: () => { S.editTracks = !S.editTracks; }, tip: 'Add, remove and route the tracks of this song' }] });
  const full = p.w >= 520, c1 = full ? Math.floor(p.w * 0.2 / 6) * 6 : 84, c2 = full ? Math.floor(p.w * 0.17 / 6) * 6 : 0, c3 = full ? Math.floor(p.w * 0.25 / 6) * 6 : 0, sx = p.x + 3 + c1 + c2 + c3, slw = p.x + p.w - sx - 54 - 6 - 42 - 6;
  const hd = low ? 0 : 18; if (hd) { tx(p.x + 3, p.y, 'Track', C.dim); if (full) { tx(p.x + 3 + c1, p.y, 'What is it?', C.dim); tx(p.x + 3 + c1 + c2, p.y, 'Where it goes', C.dim); } tx(sx, p.y, 'Volume', C.dim); T.hline(p.x, p.y + 14, p.w, C.line); }
  list('tracks', p.x, p.y + hd, p.w, p.h - hd + 3, D.TRACKS.length, 21, (i, a, ry, c) => { const t = D.TRACKS[i], cut = p.w - c;
    tx(p.x + 3, ry + 3, fit(t.name, c1 / 6 - 1), t.mute ? C.dim : C.ink); if (full) { tx(p.x + 3 + c1, ry + 3, fit(t.role, c2 / 6 - 1), C.dim); tx(p.x + 3 + c1 + c2, ry + 3, fit(t.where, c3 / 6 - 1), C.dim); }
    if (t.vol === null) txr(sx + slw + 6 + 42 - cut, ry + 3, 'Changes: 14', C.num);
    else { slider('trk' + i, sx, ry + 3, slw - cut, () => t.vol, v => { t.vol = v; }, { snap: 0.75, tip: 'Volume: drag, Shift for fine, double-click for 0 dB' }); txr(sx + slw + 6 + 42 - cut, ry + 3, M.dB(t.vol), C.num); }
    btn('tmute' + i, a + c - 54, ry, 'Mute', { icon: 'mute', w: 54, tip: (t.mute ? 'Unmute ' : 'Mute ') + t.name, on: t.mute, fill: C.badsel, fillHi: C.badhi, onText: C.white, act: () => act.trackMute(i) });
    T.dots(a, ry + 19, c, 1, C.faint); });
  // outputs
  p = pane(x + w - Ow, y, Ow, h, 'Outputs');
  tx(p.x, p.y, 'All', C.dim); slider('allvol', p.x + 30, p.y, p.w - 30 - 36, () => S.allvol, v => { S.allvol = v; }, { snap: 0.75, tip: 'The volume of all outputs together' }); txr(p.x + p.w, p.y, M.dB(S.allvol), C.num);
  T.dots(p.x, p.y + 16, p.w, 1, C.line);
  D.OUTS.forEach((o, i) => { const ry = p.y + 21 + i * 15, v = M.out[i]; if (ry + 12 > p.y + p.h - 24) return; tx(p.x, ry, o, C.ink); meter(p.x + 54, ry + 3, p.w - 54 - 30, 6, v); txr(p.x + p.w, ry, v < 0.01 ? '-inf' : (-48 + v * 48).toFixed(0), v > 0.97 ? C.bad : C.dim); });
  tx(p.x, p.y + p.h - 15, 'Limiter', C.ink); onoff('limiter', p.x + p.w - 45, p.y + p.h - 18, S.limiter, () => { S.limiter = !S.limiter; }, 'Keep every output under -1 dB');
}

function pageTimeline(x, y, w, h) {
  let bx = x;
  const tool = (k, n, ic) => ({ id: 'tool' + k, icon: ic, label: n, on: S.tool === k, act: () => { S.tool = k; }, tip: n + ' hits on the timeline' });
  bx = row(bx, y - 6, [{ id: 'follow', icon: 'follow', label: 'Follow', on: S.follow, act: () => { S.follow = !S.follow; }, tip: 'Keep the playing position in view' }, { id: 'grid', icon: 'grid', label: [[S.grid, C.hi]], tip: 'Grid size' }], 3) + 3;
  T.vline(bx, y - 6, 18, C.line); bx += 7;
  bx = row(bx, y - 6, [tool('select', 'Select', 'pointer'), tool('draw', 'Draw', 'pencil'), tool('paint', 'Paint', 'paint'), tool('erase', 'Erase', 'erase')], 3) + 3;
  const more = [['Link', 'link', 'Link the selected hits'], ['Record', 'rec', 'Record the flash pads as you play them'], ['Mark', 'flag', 'Mark this place in the song'], ['Song', 'note', 'Edit the tempo, length and parts of the song'], ['Undo', 'undo', 'Undo the last change'], ['Redo', 'redo', 'Redo what was undone']], moreW = more.reduce((a, m) => a + btnW(m[0]) + 3, 7);
  const modes = [['Show', 'show'], ['Lights', 'lights']], modesW = modes.reduce((a, m) => a + btnW(m[0]) + 3, 36);
  if (bx + moreW + 6 <= x + w - modesW) { T.vline(bx, y - 6, 18, C.line); bx += 7; row(bx, y - 6, more.map(([n, ic, t]) => ({ id: 'tl' + n, icon: ic, label: n, tip: t })), 3); }
  let rx = x + w; modes.slice().reverse().forEach(([n, k]) => { rx -= btnW(n); btn('tlm' + n, rx, y - 6, n, { on: S.tlMode === k, act: () => { S.tlMode = k; }, tip: k === 'show' ? 'View the pads this show uses' : 'View every light' }); rx -= 3; }); txr(rx - 3, y - 3, 'View', C.dim);
  y += 24; h -= 24;
  const p = pane(x, y, w, h, [[M.song().name, C.hi]], { note: 'Pads: the ones the set uses' }), s = M.song(), G = 114, z = S.zoom, x0 = p.x + G, vw = p.w - G;
  if (S.follow && S.playing) S.scroll = clamp(S.pos - vw * 0.3 / z, 0, Math.max(0, s.beats - vw / z + 8));
  const X = b => x0 + Math.round((b - S.scroll) * z), cur = M.partIndex(), rows = []; D.ROWS.forEach(g => { rows.push({ group: g[0] }); g[1].forEach(q => rows.push({ pad: q })); });
  const top = p.y + 36, bot = p.y + p.h;
  T.clip(x0, p.y, vw, p.h);
  const b0 = Math.max(0, Math.floor(S.scroll)), b1 = Math.min(s.beats, Math.ceil(S.scroll + vw / z)), every = z * 4 >= 24 ? 1 : z * 4 >= 12 ? 2 : 4;
  for (let b = b0 - (b0 % 4); b <= b1; b++) { const bar = b % 4 === 0, bx2 = X(b);
    if (bar) { const major = (b / 4) % 4 === 0; T.vline(bx2, major ? p.y : top, bot - (major ? p.y : top), major ? C.line : C.faint); if ((b / 4) % every === 0) tx(bx2 + 3, p.y, String(b / 4 + 1), C.dim); }
    else if (z >= 8) T.dots(bx2, top, 1, bot - top, C.faint); }
  s.parts.forEach((q, i) => { const a = X(q.bar * 4), b = X((q.bar + q.bars) * 4); if (b < x0 || a > x0 + vw) return;
    if (S.mode === 'colour') { const h2 = (b - a - 2) >> 1; T.fill(a + 1, p.y + 14, h2, 4, light(q.look.a)); T.fill(a + 1 + h2, p.y + 14, b - a - 2 - h2, 4, light(q.look.level ? q.look.b : q.look.a)); }
    else T.fill(a + 1, p.y + 14, b - a - 2, 4, i === cur ? C.hi : i < cur ? C.line : C.dim);
    T.clip(a, p.y + 18, b - a - 3, 14); tx(Math.max(a, x0) + 3, p.y + 20, q.name, i === cur ? C.hot : C.ink); T.unclip();
    R('tlpart' + i, Math.max(a, x0), p.y + 12, Math.min(b, x0 + vw) - Math.max(a, x0), 22, { click: () => act.part(i), tip: q.name + ': ' + q.look.name }); });
  s.hits.forEach(hit => { const r = rows.findIndex(q => q.pad === hit.pad), a = X(hit.beat), b = Math.max(a + 2, X(hit.beat + hit.len) - 1); if (r < 0 || b < x0 || a > x0 + vw) return;
    const age = S.pos - hit.beat, on = S.playing && age >= 0 && age < Math.max(hit.len, 0.5), pad = D.PADS.find(q => q.name === hit.pad);
    T.fill(a, top + r * 12 + 2, b - a, 8, on ? C.white : S.mode === 'colour' && pad.colour && pad.colour !== '#000000' && pad.colour !== '#ffffff' ? T.hex(pad.colour) : C.acc); });
  const hx = X(S.pos), hc = S.playing ? C.run : C.ink; T.vline(hx, p.y, p.h, hc); for (let i = 0; i < 4; i++) T.fill(hx - 3 + i, p.y + i, 7 - 2 * i, 1, hc);
  T.unclip();
  tx(p.x + 3, p.y + 20, 'Parts', C.dim);
  rows.forEach((r, i) => { const ry = top + i * 12; if (ry + 12 > bot) return; if (r.group) T.dots(p.x, ry, p.w, 1, C.line); tx(p.x + (r.group ? 3 : 12), ry, fit(r.group || r.pad, r.group ? 18 : 16), r.group ? C.ink : C.dim); });
  T.vline(x0 - 1, p.y, p.h, C.line);
  const set = m => M.jump(Math.round((S.scroll + (m.x - x0) / z) * 4) / 4);
  R('tl', x0, p.y, vw, 12, { down: set, drag: set, cursor: 'cross', tip: 'Click to go there' });
  R('tlbody', x0, top, vw, bot - top, { down: set, drag: set, cursor: 'cross', tip: 'Click to go there. Wheel: scroll, Ctrl+wheel: zoom',
    wheel: e => { if (e.ctrlKey || e.metaKey) S.zoom = clamp(Math.round(S.zoom * (e.deltaY < 0 ? 1.25 : 0.8)), 2, 40); else { S.follow = false; S.scroll = clamp(S.scroll + (e.deltaX || e.deltaY) / S.zoom / 2, 0, s.beats); } } });
}

function pageMixer(x, y, w, h) {
  let bx = x + btn('mixdev', x, y - 6, [['X32 Compact', C.hi]], { icon: 'mixer', tip: 'The mixer Hedron talks to' }) + 9; T.fill(bx, y, 6, 6, C.ok); tx(bx + 12, y - 3, 'connected, 192.168.1.20', C.dim);
  const sw0 = btnW('Set up'); btn('mixset', x + w - sw0, y - 6, 'Set up', { icon: 'gear', tip: 'Address, channel names and what goes where' });
  bx = row(x, y + 15, D.MIXES.map((m, i) => ({ id: 'mix' + i, label: m, on: S.mix === i, act: () => { S.mix = i; }, tip: 'Mix what ' + m + ' hears' })), 3) + 15;
  row(bx, y + 15, ['Ch 1-16', '17-32', 'Aux / FX'].map((n, i) => ({ id: 'mixpage' + i, label: n, on: S.mixPage === i, act: () => { S.mixPage = i; }, tip: 'Show these channels' })), 3);
  y += 45; h -= 45;
  const p = pane(x, y, w, h, [['What ', C.info], [D.MIXES[S.mix], C.hi], [' hears', C.info]]);
  const sw = Math.max(30, Math.floor(p.w / 17.5 / 6) * 6), mw = p.w - 16 * sw, pm = sw >= 48;
  const strip = (i, sx, cw, name, num, c, get, set, muted, level) => {
    const mid = sx + (cw >> 1), n = Math.floor((cw - 6) / 6);
    txc(sx, cw, p.y, num, C.dim); T.fill(sx + 3, p.y + 13, cw - 6, 2, c); txc(sx, cw, p.y + 18, fit(name, n), muted ? C.dim : i < 0 ? C.hi : C.ink);
    const fy = p.y + 36, fh = p.h - 36 - 18 - 21 - (pm ? 21 : 0);
    vmeter(mid - 15, fy, 3, fh, level); fader('fd' + i, mid - 9, fy, 18, fh, get, set, { muted, tip: 'Drag (Shift: fine), wheel, double-click for 0 dB' });
    txc(sx, cw, fy + fh + 3, cw < 42 ? String(Math.round(parseFloat(M.dB(get())) || 0)).replace(/^(\d)/, '+$1').replace('+0', '0') : M.dB(get()), muted ? C.dim : C.num);
    const bw = Math.min(cw - 6, 54), short = bw < 54;
    btn('mute' + i, mid - (bw >> 1), fy + fh + 18, short ? '' : 'Mute', { icon: 'mute', w: short ? 18 : bw, on: muted, fill: C.badsel, fillHi: C.badhi, onText: C.white, tip: 'Mute', act: () => { if (i >= 0) act.mute(i); } });
    if (pm) { btn('dn' + i, mid - 20, fy + fh + 39, '', { icon: 'minus', act: () => set(clamp(get() - 0.02, 0, 1)), tip: '1 dB down' }); btn('up' + i, mid + 2, fy + fh + 39, '', { icon: 'plus', act: () => set(clamp(get() + 0.02, 0, 1)), tip: '1 dB up' }); }
    if (i >= 0) T.dots(sx + cw - 1, p.y, 1, p.h, C.faint);
  };
  D.CHANS.forEach((c, i) => strip(i, p.x + i * sw, sw, S.mixPage ? (S.mixPage === 1 ? 'Ch ' + (17 + i) : i < 8 ? 'Aux ' + (i + 1) : 'FX ' + (i - 7)) : c.name, String(S.mixPage * 16 + i + 1),
    S.mode === 'colour' ? T.hex(c.colour) : C.line, () => S.sends[S.mix][i], v => { S.sends[S.mix][i] = v; }, !!S.mutes[S.mix][i], M.chan[i] * 1.15));
  T.vline(p.x + 16 * sw, p.y, p.h, C.line);
  strip(-1, p.x + 16 * sw + 3, mw - 3, D.MIXES[S.mix], fit(M.text.mixKind(), Math.floor((mw - 9) / 6)), C.hi, () => S.master[S.mix], v => { S.master[S.mix] = v; }, false, M.out[0]);
}

function pageSettings(x, y, w, h) {
  const setv = (k, v) => { S[k] = v; M.save(); palette(); }, color = S.mode === 'colour', custom = S.phosphor === 'custom';
  const Lw = clamp(Math.round(w * 0.36 / 6) * 6, 294, 420);
  // the monitor, top to bottom: what kind it is, its two knobs, and the tube it can pretend to be
  let p = pane(x, y, Lw, h, 'Monitor', { tabs: [{ id: 'defaults', icon: 'undo', label: 'Reset', act: () => { M.resetLook(); palette(); }, tip: 'Everything on this page back to how it came' }] });
  const cx = p.x + 102, right = p.x + p.w;
  const KIDS = [['scan', 'Scanlines', 'The dark gaps between scan lines.'], ['grille', 'Grille', color ? 'The upright color stripes.' : 'Color monitors only.', !color], ['soft', 'Softness', 'How far pixels run into each other.'], ['glow', 'Glow', 'Light spilling around bright things.'], ['glowSize', 'Glow size', 'How far the light spills.'], ['flicker', 'Flicker', 'A soft band drifting down the picture.']];
  const TEXT = { type: color ? 'White text; color shows meaning.' : 'One phosphor, a few brightness levels.', bright: 'Dims the whole picture.', contrast: 'Lower lifts the dark screen.', crt: 'Draws the screen the way a tube does.' };
  // the explanations are written out where there is room for them; otherwise they are the tips in the bottom line
  const cost = list => list.reduce((a, t) => a + wrapH(right - cx, t) + 3, 0), base = 3 + 21 + 15 + 15 + 6 + 21 + KIDS.length * 18;
  const notes = base + cost(Object.values(TEXT)) <= p.h, kidNotes = notes && base + cost(Object.values(TEXT)) + cost(KIDS.map(k => k[2])) <= p.h;
  const note = (cy, text, show, c) => show ? wrap(cx, cy, right - cx, text, c || C.dim) + 3 : 0;
  const level = (cy, k, o) => { slider('set' + k, cx, cy, right - cx - 36, () => S[k], v => setv(k, v), o); txr(right, cy, Math.round((o.pct ? o.pct(S[k]) : S[k]) * 100) + '%', o.off ? C.line : C.num); };
  let cy = p.y + 3;
  tx(p.x, cy + 3, 'Type', C.hi); row(cx, cy, [{ id: 'colour', label: 'Color', on: color, act: () => setv('mode', 'colour'), tip: 'A color monitor: white text, color shows meaning' }, { id: 'mono', label: 'Monochrome', on: !color, act: () => setv('mode', 'mono'), tip: 'A monochrome monitor: one phosphor, a few brightness levels' }], 3); cy += 21;
  cy += note(cy, TEXT.type, notes);
  tx(p.x, cy, 'Brightness', C.hi); level(cy, 'bright', { def: 1, tip: 'How bright the whole picture is', pct: v => 0.3 + 0.7 * v }); cy += 15;
  cy += note(cy, TEXT.bright, notes);
  tx(p.x, cy, 'Contrast', C.hi); level(cy, 'contrast', { def: 1, tip: 'How dark the screen is behind the text' }); cy += 15;
  cy += note(cy, TEXT.contrast, notes);
  cy += 6;
  tx(p.x, cy + 3, 'Tube simulation', C.hi); onoff('crt', cx, cy, S.crt, () => setv('crt', !S.crt), 'Draw the screen the way a picture tube does'); cy += 21;
  cy += note(cy, TEXT.crt, notes);
  let from = cy - 3;
  KIDS.forEach(([k, n, text, na]) => { const off = !S.crt || !!na;
    cy += 3; T.vline(p.x + 3, from, cy + 6 - from, C.line); T.hline(p.x + 3, cy + 6, 7, C.line); from = cy + 6; // the branch from the switch above
    tx(p.x + 15, cy, n, off ? C.line : C.hi); level(cy, k, { def: 0.5, snap: 0.5, off, tip: text }); cy += 15;
    if (off && S.crt) R('na' + k, p.x + 15, cy - 15, right - p.x - 15, 12, { tip: text });
    cy += note(cy, text, kidNotes, off ? C.line : C.dim); });
  // the phosphor of the monochrome monitor, the theme of the color one
  const rx = x + Lw + 6, rw = w - Lw - 6, cols = Math.max(1, Math.floor((rw - 12 + 6) / 156)), cw = Math.floor((rw - 12 - (cols - 1) * 6) / cols), n = D.PHOS.length + 1, prow = Math.ceil(n / cols), ph = 18 + prow * 21 - 3 + (custom ? 21 : 0);
  p = pane(rx, y, rw, ph, color ? 'Theme' : 'Phosphor', { note: rw >= 300 ? (color ? 'the accent color of the screen' : 'the color of the tube') : '' });
  for (let i = 0; i < n; i++) { const q = D.PHOS[i] || ['custom', 'Custom', '', '', 'Custom'], id = 'ph' + q[0], on = S.phosphor === q[0], bx = p.x + (i % cols) * (cw + 6), by = p.y + Math.floor(i / cols) * 21, over = hot(id), down = held(id), c = T.rgb(...phosRgb(q[0])), code = color ? '' : q[3], name = color ? q[4] : q[1];
    if (down) T.block(bx, by, cw, 18, C.hi, 2); else if (on) T.block(bx, by, cw, 18, over ? C.selhi : C.sel, 2); else { if (over) T.block(bx, by, cw, 18, C.faint, 2); T.frame(bx, by, cw, 18, over ? C.ink : C.line, 2); }
    T.fill(bx + 6, by + 5, 18, 8, c); if (on || down) T.frame(bx + 5, by + 4, 20, 10, down ? C.black : C.on);
    tx(bx + 30, by + 3, fit(name, Math.floor((cw - 36) / 6) - (code ? 5 : 0)), down ? C.black : on ? C.on : over ? C.hi : C.ink); txr(bx + cw - 6, by + 3, code, down ? C.black : on ? C.on : C.dim);
    R(id, bx, by, cw, 18, { click: () => setv('phosphor', q[0]), tip: 'Use ' + name + (code ? ', phosphor ' + code : '') }); }
  if (custom) { const sy = p.y + prow * 21 + 3, half = (p.w - 12) >> 1, cc = T.rgb(...customRgb()); // its own color: only while Custom is chosen
    tx(p.x, sy, 'Hue', C.hi); slider('hue', p.x + 30, sy, half - 30, () => S.hue, v => setv('hue', v), { def: 0.08, col: cc, tip: 'The color of Custom' });
    tx(p.x + half + 12, sy, 'Strength', C.hi); slider('sat', p.x + half + 12 + 54, sy, half - 54, () => S.sat, v => setv('sat', v), { def: 0.8, col: cc, tip: 'How strong the color of Custom is' }); }
  // a sample of everything the settings change, in the room that is left
  const py = y + ph + 12, qh = h - ph - 12; if (qh < 48) return;
  p = pane(rx, py, rw, qh, 'Preview'); const end = p.y + p.h; let qy = p.y;
  T.clip(p.x, p.y, p.w, p.h);
  T.text(B, p.x, qy, '01:38.2', C.run); tx(p.x + 96, qy, 'Whispers in the Void', C.hi); segs(p.x + 96, qy + 12, [['now ', C.dim], ['Chorus  ', C.hot], ['then ', C.dim], ['Verse 2', C.ink]]); qy += 30;
  if (qy + 12 <= end) { segs(p.x, qy, [['Brightest  ', C.hi], ['Text  ', C.ink], ['Labels  ', C.dim], ['-12.5 dB  ', C.num], ['Titles  ', C.info], ['Playing  ', C.run], ['Next part  ', C.hot], ['Muted', C.bad]]); qy += 18; }
  if (qy + 18 <= end) { row(p.x, qy, [{ id: 'pv1', icon: 'pencil', label: 'Edit' }, { id: 'pv2', label: 'Chosen', on: true }, { id: 'pv3', icon: 'play', label: 'Play', on: true, fill: C.go, fillHi: C.gohi, onText: C.white }, { id: 'pv4', icon: 'mute', label: 'Mute', on: true, fill: C.badsel, fillHi: C.badhi, onText: C.white }]); qy += 24; }
  if (qy + 12 <= end) { const sw = Math.min(150, (p.w - 12) >> 1); slider('pv5', p.x, qy, sw, () => S.pv === undefined ? 0.5 : S.pv, v => { S.pv = v; }, { def: 0.5, snap: 0.5 }); meter(p.x + sw + 12, qy + 3, Math.min(150, p.w - sw - 12), 6, S.playing ? M.out[0] : 0.8); qy += 18; }
  T.unclip();
  if (end - qy >= 54) stage(p.x - 3, qy, p.w + 6, end - qy + 3, M.fixtureNow, false);
}
function pageSoon(x, y, w, h, name, text) {
  const pw = Math.min(w, 420), p = pane(x + ((w - pw) >> 1), y + Math.max(0, (h - 96) >> 1), pw, 96, name);
  const used = wrap(p.x + 6, p.y + 6, p.w - 12, text, C.ink); wrap(p.x + 6, p.y + 12 + used, p.w - 12, 'This prototype covers Set, Show, Timeline, Mixer and Settings.', C.dim);
}

/* ---- the pointer is drawn by the tube too */
const ARROW = ['#', '##', '#o#', '#oo#', '#ooo#', '#oooo#', '#ooooo#', '#oooooo#', '#ooooooo#', '#ooooo###', '#oo#oo#', '#o# #oo#', '##  #oo#', '     #oo#', '      ##'];
const CROSS = ['    #    ', '    #    ', '    #    ', '         ', '###   ###', '         ', '    #    ', '    #    ', '    #    '];
function pointer() {
  if (!mouse.on || S.still) return; const r = active || pick(), k = r && r.cursor;
  if (k === 'cross') { CROSS.forEach((s, j) => { for (let i = 0; i < s.length; i++) if (s[i] === '#') { T.px(mouse.x - 4 + i, mouse.y - 4 + j, C.white); } }); return; }
  ARROW.forEach((s, j) => { for (let i = 0; i < s.length; i++) if (s[i] !== ' ') T.px(mouse.x + i, mouse.y + j, s[i] === '#' ? C.black : C.white); });
}

/* ---- a frame */
let last = 0, lastTab = '';
function frame(t) {
  requestAnimationFrame(frame);
  now = t; const dt = Math.min(0.1, (t - last) / 1000); last = t;
  if (T.fit()) { W = T.W; H = T.H; }
  M.tick(dt, t); palette();
  T.clear(C.bg); regs = [];
  const fy = H - 24, ty = fy - 36, y0 = 48, h = ty - 13 - y0, x0 = 6, w = W - 12;
  header();
  // a page is drawn top to bottom when it is opened, as the beam would
  const since = S.still ? 1e9 : t - (M.tabAt || -1e9), open = Math.min(1, since / 160), reveal = Math.round((h + 12) * open);
  T.clip(0, y0 - 12, W, reveal);
  if (S.tab === 'show') pageShow(x0, y0, w, h); else if (S.tab === 'set') pageSet(x0, y0, w, h); else if (S.tab === 'timeline') pageTimeline(x0, y0, w, h);
  else if (S.tab === 'mixer') pageMixer(x0, y0, w, h); else if (S.tab === 'settings') pageSettings(x0, y0, w, h);
  else pageSoon(x0, y0, w, h, S.tab === 'lights' ? 'Lights' : 'Help', S.tab === 'lights' ? 'Patch, Layout, Calibrate and MIDI follow once this design is settled.' : 'The manual follows once this design is settled.');
  T.unclip();
  if (open < 1) T.hline(0, y0 - 12 + reveal, W, C.hi);
  footer(ty, fy);
  const r = active ? live() : pick(); hover = r ? r.id : null; tip = r && r.tip || '';
  pointer();
  T.present({ crt: S.crt, scan: S.scan, glow: S.glow, glowSize: S.glowSize, gain: 0.3 + 0.7 * S.bright, soft: S.soft, grille: S.grille, flicker: S.flicker, colour: S.mode === 'colour', time: t / 1000, still: S.still });
}

/* ---- pointer and keys */
function start() {
  const cv = document.getElementById('tube'); T.init(cv); M.load(); T.fit(); W = T.W; H = T.H; palette();
  const at = e => { const r = cv.getBoundingClientRect(); mouse.x = Math.floor((e.clientX - r.left) / T.cssPerPixel); mouse.y = Math.floor((e.clientY - r.top) / T.cssPerPixel); mouse.on = true; };
  cv.addEventListener('pointerdown', e => { if (e.button) return; at(e); cv.setPointerCapture(e.pointerId); active = pick(); if (!active) return; if (active.down) active.down(mouse, e); });
  cv.addEventListener('pointermove', e => { at(e); if (active) { const r = live(); if (r.drag) { r.v0 = active.v0; r.x0 = active.x0; r.y0 = active.y0; const keep = active; active = r; r.drag(mouse, e); active = keep; } } });
  const end = e => { if (!active) return; at(e); const r = live(), over = pick(); if (r.up) r.up(); if (over && over.id === active.id && r.click) r.click(e); active = null; };
  cv.addEventListener('pointerup', end); cv.addEventListener('pointercancel', () => { const r = live(); if (r && r.up) r.up(); active = null; });
  cv.addEventListener('pointerleave', () => { if (!active) mouse.on = false; });
  cv.addEventListener('dblclick', e => { at(e); const r = pick('dbl'); if (r) r.dbl(); });
  cv.addEventListener('wheel', e => { at(e); const r = pick('wheel'); if (r) { e.preventDefault(); r.wheel(e); } }, { passive: false });
  addEventListener('blur', () => act.padUp());
  document.addEventListener('keydown', e => {
    const f = /^F(\d)$/.exec(e.key), n = f ? +f[1] : (e.ctrlKey || e.metaKey) && /^[1-7]$/.test(e.key) ? +e.key : 0;
    if (n && TABS[n - 1]) { e.preventDefault(); act.tab(TABS[n - 1][0]); }
    else if (e.key === ' ' && !e.repeat) { e.preventDefault(); act.play(); }
    else if (e.key === 'PageDown') { e.preventDefault(); act.stepSong(1); } else if (e.key === 'PageUp') { e.preventDefault(); act.stepSong(-1); }
    else if (e.key === 'ArrowRight' && e.altKey) act.stepPart(1); else if (e.key === 'ArrowLeft' && e.altKey) act.stepPart(-1);
    else if (/^[1-8]$/.test(e.key) && !e.repeat && !e.ctrlKey && !e.metaKey && S.tab === 'show') { const id = S.padPage * 8 + (+e.key) - 1; act.padDown(id);
      const up = ev => { if (ev.key === e.key) { act.padUp(id); document.removeEventListener('keyup', up); } }; document.addEventListener('keyup', up); }
  });
  window.UI = { regs: () => regs, mouse, info: () => ({ W, H, scale: T.scale, gl: T.gl }) };
  requestAnimationFrame(frame);
}
start();
})();
