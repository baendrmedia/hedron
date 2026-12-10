/* Hedron UI, tube prototype: the display.

   The UI is written for a low-resolution CRT. There is one framebuffer, a plain array of pixels, and everything
   on the screen is put into it by the few routines below: single pixels, runs, boxes with stepped corners,
   dither patterns, lines, and characters from a bitmap font. There is no anti-aliasing, no scaling and no
   half pixel anywhere, because there is no way to ask for one.

   The tube then shows that framebuffer: each of its pixels is drawn S x S screen pixels large (S = 2 on an
   ordinary display) through a CRT shader: Timothy Lottes' public domain crt-lottes (scan lines with a Gaussian
   beam, a little blend along the line, bloom, an aperture grille on the colour tube), without screen curvature. */
(() => {
'use strict';
const T = window.Tube = { W: 0, H: 0 };
let W = 0, H = 0, buf = null, cx0 = 0, cy0 = 0, cx1 = 0, cy1 = 0;
const clips = [];

T.size = (w, h) => { W = T.W = w; H = T.H = h; buf = T.buf = new Uint32Array(w * h); T.u8 = new Uint8Array(buf.buffer); cx0 = cy0 = 0; cx1 = w; cy1 = h; clips.length = 0; };
T.rgb = (r, g, b) => (0xff000000 | (b << 16) | (g << 8) | r) >>> 0;
T.hex = h => T.rgb(parseInt(h.slice(1, 3), 16), parseInt(h.slice(3, 5), 16), parseInt(h.slice(5, 7), 16));
T.clip = (x, y, w, h) => { clips.push([cx0, cy0, cx1, cy1]); cx0 = Math.max(cx0, x); cy0 = Math.max(cy0, y); cx1 = Math.min(cx1, x + w); cy1 = Math.min(cy1, y + h); };
T.unclip = () => { [cx0, cy0, cx1, cy1] = clips.pop(); };
T.clear = c => { buf.fill(c); };

T.px = (x, y, c) => { if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) buf[y * W + x] = c; };
T.fill = (x, y, w, h, c) => {
  const x0 = Math.max(x, cx0), x1 = Math.min(x + w, cx1), y0 = Math.max(y, cy0), y1 = Math.min(y + h, cy1);
  if (x1 <= x0) return; for (let r = y0; r < y1; r++) buf.fill(c, r * W + x0, r * W + x1);
};
T.hline = (x, y, w, c) => T.fill(x, y, w, 1, c);
T.vline = (x, y, h, c) => T.fill(x, y, 1, h, c);
// every other pixel: the dotted line and the checker
T.dots = (x, y, w, h, c) => {
  const x0 = Math.max(x, cx0), x1 = Math.min(x + w, cx1), y0 = Math.max(y, cy0), y1 = Math.min(y + h, cy1);
  for (let r = y0; r < y1; r++) for (let q = x0 + ((x0 + r) & 1); q < x1; q += 2) buf[r * W + q] = c;
};
// ordered dither: level 0 (nothing) to 16 (solid)
const BAYER = T.BAYER = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];
T.pat = (x, y, w, h, c, level) => {
  const x0 = Math.max(x, cx0), x1 = Math.min(x + w, cx1), y0 = Math.max(y, cy0), y1 = Math.min(y + h, cy1);
  for (let r = y0; r < y1; r++) for (let q = x0; q < x1; q++) if (BAYER[((r & 3) << 2) | (q & 3)] < level) buf[r * W + q] = c;
};
// corners are steps: how far each of the first rows is set in. Radius 0, 1, 2 or 4.
const INS = { 0: [], 1: [1], 2: [2, 1], 4: [4, 2, 1, 1] };
T.block = (x, y, w, h, c, r = 0) => { // a filled box
  const ins = INS[r]; T.fill(x, y + ins.length, w, h - 2 * ins.length, c);
  ins.forEach((a, i) => { T.fill(x + a, y + i, w - 2 * a, 1, c); T.fill(x + a, y + h - 1 - i, w - 2 * a, 1, c); });
};
T.frame = (x, y, w, h, c, r = 0, dash = 0) => { // an outline, one pixel thick
  const ins = INS[r], n = ins.length, H1 = dash ? (a, b, len) => { for (let q = 0; q < len; q++) if (((a + q) >> 1) & 1) T.px(a + q, b, c); } : (a, b, len) => T.fill(a, b, len, 1, c),
    V1 = dash ? (a, b, len) => { for (let q = 0; q < len; q++) if (((b + q) >> 1) & 1) T.px(a, b + q, c); } : (a, b, len) => T.fill(a, b, 1, len, c);
  const a0 = n ? ins[0] : 0;
  H1(x + a0, y, w - 2 * a0); H1(x + a0, y + h - 1, w - 2 * a0); V1(x, y + n, h - 2 * n); V1(x + w - 1, y + n, h - 2 * n);
  for (let i = 1; i < n; i++) { const a = ins[i], len = Math.max(1, ins[i - 1] - a);
    T.fill(x + a, y + i, len, 1, c); T.fill(x + w - a - len, y + i, len, 1, c); T.fill(x + a, y + h - 1 - i, len, 1, c); T.fill(x + w - a - len, y + h - 1 - i, len, 1, c); }
};
T.line = (x0, y0, x1, y1, c) => { // Bresenham
  const dx = Math.abs(x1 - x0), dy = -Math.abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1; let e = dx + dy;
  for (;;) { T.px(x0, y0, c); if (x0 === x1 && y0 === y1) break; const e2 = 2 * e; if (e2 >= dy) { e += dy; x0 += sx; } if (e2 <= dx) { e += dx; y0 += sy; } }
};

// bitmap type: a character is a cell of pixels and is put down as it is
for (const f of Object.values(window.FONTS)) { const d = f.w > 8 ? 4 : 2, m = new Map();
  for (const cp in f.g) { const s = f.g[cp], rows = new Uint16Array(f.h); for (let r = 0; r < f.h; r++) rows[r] = parseInt(s.substr(r * d, d), 16); m.set(+cp, rows); }
  f.map = m; f.none = m.get(63); }
T.text = (f, x, y, s, c) => {
  const fw = f.w, fh = f.h;
  if (y >= cy1 || y + fh <= cy0) return s.length * fw;
  for (let i = 0; i < s.length; i++, x += fw) {
    if (x >= cx1) break; if (x + fw <= cx0) continue;
    const code = s.charCodeAt(i); if (code === 32) continue; const rows = f.map.get(code) || f.none;
    for (let r = 0; r < fh; r++) { const bits = rows[r], yy = y + r; if (!bits || yy < cy0 || yy >= cy1) continue;
      for (let q = 0; q < fw; q++) if (bits & (1 << (fw - 1 - q))) { const xx = x + q; if (xx >= cx0 && xx < cx1) buf[yy * W + xx] = c; } }
  }
  return s.length * fw;
};

/* ---- the tube */
const VERT = 'attribute vec2 p; varying vec2 uv; void main(){ uv = vec2(p.x * .5 + .5, .5 - p.y * .5); gl_Position = vec4(p, 0., 1.); }';
const FRAG = `precision highp float;
varying vec2 uv;
uniform sampler2D src;
uniform vec2 res;        // the framebuffer's size
uniform float plain;     // 1: no tube, the pixels as they are
uniform float hardScan;  // how tight the beam is across a line
uniform float hardPix;   // how tight it is along the line
uniform float scanMix;   // 0: no scan lines, 1: full
uniform float bloomAmount;
uniform float mask;      // 0: one-colour tube, 1: colour tube (aperture grille)
uniform float phase;     // puts a scan line's middle on a screen pixel
uniform float time;
uniform float hum;
vec3 ToLinear(vec3 c) { return mix(c / 12.92, pow((c + .055) / 1.055, vec3(2.4)), step(.04045, c)); }
vec3 ToSrgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(.41666)) - .055, step(.0031308, c)); }
vec3 Fetch(vec2 pos, vec2 off) {
  pos = (floor(pos * res + off) + .5) / res;
  if (pos.x < 0. || pos.x > 1. || pos.y < 0. || pos.y > 1.) return vec3(0.);
  return ToLinear(texture2D(src, pos).rgb);
}
vec2 Dist(vec2 pos) { pos = pos * res; return -((pos - floor(pos)) - .5); }
float Gaus(float pos, float scale) { return exp2(scale * pos * pos); }
vec3 Horz3(vec2 pos, float off, float h) {
  vec3 b = Fetch(pos, vec2(-1., off)), c = Fetch(pos, vec2(0., off)), d = Fetch(pos, vec2(1., off));
  float dst = Dist(pos).x, wb = Gaus(dst - 1., h), wc = Gaus(dst, h), wd = Gaus(dst + 1., h);
  return (b * wb + c * wc + d * wd) / (wb + wc + wd);
}
vec3 Horz5(vec2 pos, float off, float h) {
  vec3 a = Fetch(pos, vec2(-2., off)), b = Fetch(pos, vec2(-1., off)), c = Fetch(pos, vec2(0., off)), d = Fetch(pos, vec2(1., off)), e = Fetch(pos, vec2(2., off));
  float dst = Dist(pos).x, wa = Gaus(dst - 2., h), wb = Gaus(dst - 1., h), wc = Gaus(dst, h), wd = Gaus(dst + 1., h), we = Gaus(dst + 2., h);
  return (a * wa + b * wb + c * wc + d * wd + e * we) / (wa + wb + wc + wd + we);
}
float Scan(vec2 pos, float off, float h) { return Gaus(Dist(pos).y + off, h); }
vec3 Tri(vec2 pos) { // the three nearest scan lines light this point
  vec3 a = Horz3(pos, -1., hardPix), b = Horz3(pos, 0., hardPix), c = Horz3(pos, 1., hardPix);
  float wa = Scan(pos, -1., hardScan), wb = Scan(pos, 0., hardScan), wc = Scan(pos, 1., hardScan);
  vec3 lines = a * wa + b * wb + c * wc;
  return mix(lines / (wa + wb + wc), lines, scanMix);
}
vec3 Bloom(vec2 pos) { // light spreading in the glass
  vec3 a = Horz5(pos, -2., -1.5), b = Horz5(pos, -1., -1.5), c = Horz5(pos, 0., -1.5), d = Horz5(pos, 1., -1.5), e = Horz5(pos, 2., -1.5);
  float wa = Scan(pos, -2., -2.), wb = Scan(pos, -1., -2.), wc = Scan(pos, 0., -2.), wd = Scan(pos, 1., -2.), we = Scan(pos, 2., -2.);
  return (a * wa + b * wb + c * wc + d * wd + e * we) / (wa + wb + wc + wd + we);
}
vec3 Mask(vec2 p) {
  vec3 m = vec3(.72); float x = fract(p.x / 3.);
  if (x < .333) m.r = 1.3; else if (x < .666) m.g = 1.3; else m.b = 1.3;
  return m;
}
void main() {
  if (plain > .5) { gl_FragColor = vec4(texture2D(src, (floor(uv * res) + .5) / res).rgb, 1.); return; }
  vec2 pos = uv + vec2(0., phase / res.y);
  // glow is light that leaks into the dark around something bright; where nearly everything around is lit
  // already (a lit bar with dark writing on it) there is little dark left to leak into, so it fades out there
  vec3 bl = Bloom(pos); float full = max(bl.r, max(bl.g, bl.b));
  vec3 c = Tri(pos) + bl * bloomAmount * (1. - smoothstep(.25, .7, full));
  c *= mix(vec3(1.), Mask(gl_FragCoord.xy), mask);
  float band = smoothstep(.0, .15, fract(uv.y - time * .11)) * smoothstep(.3, .15, fract(uv.y - time * .11));
  c *= 1. + hum * (.03 * band + .01 * sin(time * 47.));
  gl_FragColor = vec4(ToSrgb(clamp(c, 0., 1.)), 1.);
}`;

let gl = null, g2 = null, U = {}, cv = null, texW = 0, texH = 0, image = null;
T.scale = 2;
T.init = canvas => {
  cv = canvas;
  gl = cv.getContext('webgl', { antialias: false, alpha: false, preserveDrawingBuffer: true });
  if (!gl) { g2 = cv.getContext('2d'); cv.style.imageRendering = 'pixelated'; T.gl = false; return; }
  T.gl = true;
  const sh = (type, text) => { const s = gl.createShader(type); gl.shaderSource(s, text); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s; };
  const p = gl.createProgram(); gl.attachShader(p, sh(gl.VERTEX_SHADER, VERT)); gl.attachShader(p, sh(gl.FRAGMENT_SHADER, FRAG)); gl.bindAttribLocation(p, 0, 'p'); gl.linkProgram(p); gl.useProgram(p);
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
  gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
  ['res', 'plain', 'hardScan', 'hardPix', 'scanMix', 'bloomAmount', 'mask', 'phase', 'time', 'hum'].forEach(n => U[n] = gl.getUniformLocation(p, n));
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER].forEach(k => gl.texParameteri(gl.TEXTURE_2D, k, gl.NEAREST));
  [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T].forEach(k => gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE));
};
// One tube pixel is S x S screen pixels: 2 on an ordinary display, more where the display itself is finer, so the
// picture is the same size everywhere. Returns true when the framebuffer changed size.
T.fit = () => {
  const dpr = window.devicePixelRatio || 1, S = Math.max(2, Math.round(2 * dpr)), w = Math.max(1, Math.floor(innerWidth * dpr / S)), h = Math.max(1, Math.floor(innerHeight * dpr / S));
  T.scale = S; T.cssPerPixel = S / dpr;
  if (w === W && h === H) return false;
  T.size(w, h);
  if (g2) { cv.width = w; cv.height = h; image = g2.createImageData(w, h); } else { cv.width = w * S; cv.height = h * S; }
  cv.style.width = w * S / dpr + 'px'; cv.style.height = h * S / dpr + 'px';
  return true;
};
T.present = o => {
  if (g2) { image.data.set(T.u8); g2.putImageData(image, 0, 0); return; }
  gl.viewport(0, 0, cv.width, cv.height);
  if (texW !== W || texH !== H) { gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, W, H, 0, gl.RGBA, gl.UNSIGNED_BYTE, T.u8); texW = W; texH = H; }
  else gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, W, H, gl.RGBA, gl.UNSIGNED_BYTE, T.u8);
  gl.uniform2f(U.res, W, H); gl.uniform1f(U.plain, o.crt ? 0 : 1);
  gl.uniform1f(U.hardScan, -8 - Math.max(0, o.scan - 0.5) * 16); gl.uniform1f(U.hardPix, -12);
  gl.uniform1f(U.scanMix, Math.min(1, o.scan * 2)); gl.uniform1f(U.bloomAmount, o.glow * 0.2);
  gl.uniform1f(U.mask, o.colour ? 1 : 0); gl.uniform1f(U.phase, T.scale === 2 ? 0.25 : 0);
  gl.uniform1f(U.time, o.still ? 0 : o.time); gl.uniform1f(U.hum, o.still ? 0 : 1);
  gl.drawArrays(gl.TRIANGLES, 0, 3);
};
})();
