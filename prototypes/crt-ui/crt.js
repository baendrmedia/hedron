/* Hedron UI prototypes: Console's CRT pass.

   How CRT shaders work (crt-lottes, crt-geom, crt-royale, cool-retro-term): the picture has few pixels and the
   tube draws it large. Each row of the picture is a scan line: the beam is bright in the middle of the line and
   falls off (a Gaussian) above and below, so lines show as lines. Along a line, neighbouring pixels blend a
   little. Light spreads in the glass (bloom), and a colour tube has a mask of red, green and blue stripes.
   The maths is done in linear light.

   Here one tube pixel is 2 x 2 screen pixels, always, and the UI is designed for those pixels (see the page's
   stylesheet): bitmap type at its own size, lines one pixel thick, whole-pixel sizes.
     1. the tube (the real, clickable UI) is laid out in tube pixels, shown at twice that, and is invisible;
     2. a picture of it is taken at exactly the tube's size whenever it changes (an SVG foreignObject snapshot;
        the app would render its components into an image of that size);
     3. SNAP (first shader) cleans that picture. A browser smooths the edges of everything it draws; a tube has
        no half pixels. Where two colours meet, each pixel is pushed to the one it is nearer to. Soft things
        (the light in the stage view) are left alone.
     4. TUBE (second shader) draws those pixels to the window: Timothy Lottes' public domain CRT shader (scan
        lines with a Gaussian beam, pixel blend along the line, bloom, aperture grille), without the screen
        curvature, with the beam tight enough that a pixel keeps its edge.
   Both shaders port to the app's OpenGL context as they are. */
(() => {
  const root = document.documentElement, tube = document.querySelector('.tube'), glass = document.getElementById('glass');
  const gl = glass.getContext('webgl', { antialias: false, alpha: false, preserveDrawingBuffer: true });
  const CRT = window.CRT = { ok: !!gl, W: 0, H: 0 };

  const VERT = 'attribute vec2 p; varying vec2 uv; void main(){ uv = vec2(p.x * .5 + .5, .5 - p.y * .5); gl_Position = vec4(p, 0., 1.); }';
  const FRAG = `precision highp float;
varying vec2 uv;
uniform sampler2D src;
uniform vec2 res;        // the raster: how many pixels the tube has
uniform float hardScan;  // how tight the beam is across a line (-8 normal, lower is tighter)
uniform float hardPix;   // how tight it is along the line (-3 normal)
uniform float scanMix;   // 0: no scan lines, 1: full
uniform float bloomAmount;
uniform float mask;      // 0: one-colour tube (no mask), 1: colour tube
uniform float phase;     // puts a line's middle on a screen pixel when a line is 2 screen pixels tall
uniform float time;
uniform float hum;

vec3 ToLinear(vec3 c) { return mix(c / 12.92, pow((c + .055) / 1.055, vec3(2.4)), step(.04045, c)); }
vec3 ToSrgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(c, vec3(.41666)) - .055, step(.0031308, c)); }
// nearest raster pixel, off screen is black
vec3 Fetch(vec2 pos, vec2 off) {
  pos = (floor(pos * res + off) + .5) / res;
  if (pos.x < 0. || pos.x > 1. || pos.y < 0. || pos.y > 1.) return vec3(0.);
  return ToLinear(texture2D(src, pos).rgb);
}
vec2 Dist(vec2 pos) { pos = pos * res; return -((pos - floor(pos)) - .5); }
float Gaus(float pos, float scale) { return exp2(scale * pos * pos); }
vec3 Horz3(vec2 pos, float off) {
  vec3 b = Fetch(pos, vec2(-1., off)), c = Fetch(pos, vec2(0., off)), d = Fetch(pos, vec2(1., off));
  float dst = Dist(pos).x, wb = Gaus(dst - 1., hardPix), wc = Gaus(dst, hardPix), wd = Gaus(dst + 1., hardPix);
  return (b * wb + c * wc + d * wd) / (wb + wc + wd);
}
vec3 Horz5(vec2 pos, float off, float h) {
  vec3 a = Fetch(pos, vec2(-2., off)), b = Fetch(pos, vec2(-1., off)), c = Fetch(pos, vec2(0., off)), d = Fetch(pos, vec2(1., off)), e = Fetch(pos, vec2(2., off));
  float dst = Dist(pos).x, wa = Gaus(dst - 2., h), wb = Gaus(dst - 1., h), wc = Gaus(dst, h), wd = Gaus(dst + 1., h), we = Gaus(dst + 2., h);
  return (a * wa + b * wb + c * wc + d * wd + e * we) / (wa + wb + wc + wd + we);
}
float Scan(vec2 pos, float off, float h) { return Gaus(Dist(pos).y + off, h); }
// the three nearest scan lines light this point
vec3 Tri(vec2 pos) {
  vec3 a = Horz3(pos, -1.), b = Horz5(pos, 0., hardPix), c = Horz3(pos, 1.);
  float wa = Scan(pos, -1., hardScan), wb = Scan(pos, 0., hardScan), wc = Scan(pos, 1., hardScan);
  vec3 lines = a * wa + b * wb + c * wc;
  return mix(lines / (wa + wb + wc), lines, scanMix);
}
// light spreading in the glass
vec3 Bloom(vec2 pos) {
  vec3 a = Horz5(pos, -2., -1.5), b = Horz5(pos, -1., -1.5), c = Horz5(pos, 0., -1.5), d = Horz5(pos, 1., -1.5), e = Horz5(pos, 2., -1.5);
  float wa = Scan(pos, -2., -2.), wb = Scan(pos, -1., -2.), wc = Scan(pos, 0., -2.), wd = Scan(pos, 1., -2.), we = Scan(pos, 2., -2.);
  return (a * wa + b * wb + c * wc + d * wd + e * we) / (wa + wb + wc + wd + we);
}
// aperture grille: red, green and blue stripes, one screen pixel each
vec3 Mask(vec2 p) {
  vec3 m = vec3(.72); float x = fract(p.x / 3.);
  if (x < .333) m.r = 1.3; else if (x < .666) m.g = 1.3; else m.b = 1.3;
  return m;
}
void main() {
  vec2 pos = uv + vec2(0., phase / res.y);
  vec3 c = Tri(pos) + Bloom(pos) * bloomAmount;
  c *= mix(vec3(1.), Mask(gl_FragCoord.xy), mask);
  float band = smoothstep(.0, .15, fract(uv.y - time * .11)) * smoothstep(.3, .15, fract(uv.y - time * .11));
  c *= 1. + hum * (.035 * band + .012 * sin(time * 47.));
  gl_FragColor = vec4(ToSrgb(clamp(c, 0., 1.)), 1.);
}`;

  const SNAP = `precision highp float;
uniform sampler2D big;   // the picture, one texel per tube pixel
uniform vec2 res;
uniform float edge;      // how hard a pixel is pushed to one of the two colours that meet there (0 not at all .. .5 fully)
vec3 T(vec2 ip) { return texture2D(big, (ip + .5) / res).rgb; }
void main() {
  vec2 b = floor(gl_FragCoord.xy);
  vec3 c = T(b), lo = c, hi = c;
  for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { vec3 v = T(b + vec2(float(i), float(j))); lo = min(lo, v); hi = max(hi, v); }
  vec3 t = smoothstep(vec3(edge), vec3(1. - edge), clamp((c - lo) / max(hi - lo, vec3(.0001)), 0., 1.));
  float hard = smoothstep(.1, .3, max(max(hi.r - lo.r, hi.g - lo.g), hi.b - lo.b)); // only where two colours really meet
  gl_FragColor = vec4(mix(c, lo + (hi - lo) * t, hard), 1.);
}`;
  let prog, U = {}, tex, haveTex = false, prog1, U1 = {}, rtex, fbo;
  if (gl) {
    const sh = (type, text) => { const s = gl.createShader(type); gl.shaderSource(s, text); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s; };
    const build = frag => { const p = gl.createProgram(); gl.attachShader(p, sh(gl.VERTEX_SHADER, VERT)); gl.attachShader(p, sh(gl.FRAGMENT_SHADER, frag)); gl.bindAttribLocation(p, 0, 'p'); gl.linkProgram(p); return p; };
    prog = build(FRAG); prog1 = build(SNAP);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
    ['res', 'hardScan', 'hardPix', 'scanMix', 'bloomAmount', 'mask', 'phase', 'time', 'hum'].forEach(n => U[n] = gl.getUniformLocation(prog, n));
    ['res', 'edge'].forEach(n => U1[n] = gl.getUniformLocation(prog1, n));
    const mk = () => { const t = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, t);
      [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER].forEach(k => gl.texParameteri(gl.TEXTURE_2D, k, gl.NEAREST));
      [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T].forEach(k => gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE)); return t; };
    tex = mk(); rtex = mk(); fbo = gl.createFramebuffer();
  }

  // ---- the raster: one tube pixel is 2 x 2 screen pixels, so the tube has half the window's pixels each way.
  // The page is laid out in tube pixels (CSS px inside .tube) and shown at twice that, with the CRT pass or without.
  const PIXEL = 2;
  CRT.layout = () => {
    const on = !!(gl && H.state.crt), dpr = devicePixelRatio || 1, W = Math.max(1, Math.floor(innerWidth * dpr / PIXEL)), Hh = Math.max(1, Math.floor(innerHeight * dpr / PIXEL));
    if (W === CRT.W && Hh === CRT.H && on === CRT.on) return false;
    Object.assign(CRT, { W, H: Hh, on });
    tube.style.width = W + 'px'; tube.style.height = Hh + 'px'; tube.style.transform = `scale(${PIXEL / dpr})`;
    if (on) { glass.width = W * PIXEL; glass.height = Hh * PIXEL; glass.style.width = W * PIXEL / dpr + 'px'; glass.style.height = Hh * PIXEL / dpr + 'px'; }
    dirty = true; return true;
  };

  // ---- the picture of the tube
  let css = '', dirty = true, busy = false;
  const esc = s => s.replace(/&/g, '&amp;').replace(/</g, '&lt;');
  const buildCss = () => {
    let t = [...document.querySelectorAll('style')].map(s => s.textContent).join('\n');
    t = t.replace(/url\(["']?fonts\/([\w.-]+)["']?\)/g, (m, f) => (window.FONTDATA || {})[f] ? `url(data:font/${f.split('.').pop()};base64,${FONTDATA[f]})` : m);
    t = t.replace(/:root\b/g, 'html').replace(/:hover\b/g, '.is-hover').replace(/(^|[\s,>+~}])canvas(?=[\s,{.:\[])/g, '$1img.cv');
    t += '\n*, *::before, *::after { animation: none !important; transition: none !important; text-shadow: none !important; }' +
      '\n.tube { transform: none !important; opacity: 1 !important; } .tube::before, .tube::after { display: none !important; } #glass { display: none !important; }';
    css = esc(t);
  };
  const shot = () => {
    const clone = root.cloneNode(true);
    clone.querySelectorAll('script, link, style, title, meta, #glass').forEach(n => n.remove());
    const live = tube.querySelectorAll('canvas'), copy = clone.querySelectorAll('.tube canvas');
    live.forEach((c, i) => { // a canvas is carried over as a picture of itself
      const im = document.createElement('img'); for (const a of c.attributes) if (a.name !== 'width' && a.name !== 'height') im.setAttribute(a.name, a.value);
      im.classList.add('cv'); if (c.width && c.height && c.offsetParent) im.src = c.toDataURL(); copy[i].replaceWith(im);
    });
    const fl = tube.querySelectorAll('input'), fc = clone.querySelectorAll('.tube input'); fl.forEach((el, i) => fc[i] && fc[i].setAttribute('value', el.value)); // a field keeps what is in it
    // what has been scrolled stays scrolled
    const a = tube.querySelectorAll('.scroll, .page'), b = clone.querySelectorAll('.tube .scroll, .tube .page');
    a.forEach((el, i) => { if (el.scrollTop && b[i] && b[i].firstElementChild) b[i].firstElementChild.style.marginTop = -el.scrollTop + 'px'; });
    if (tube.scrollTop) { const t = clone.querySelector('.tube'); if (t.firstElementChild) t.firstElementChild.style.marginTop = -tube.scrollTop + 'px'; }
    const xml = new XMLSerializer().serializeToString(clone).replace('<head>', '<head><style>' + css + '</style>').replace(/<head\s*\/>/, '<head><style>' + css + '</style></head>');
    return `<svg xmlns="http://www.w3.org/2000/svg" width="${CRT.W}" height="${CRT.H}"><foreignObject width="100%" height="100%">${xml}</foreignObject></svg>`;
  };
  const take = () => {
    if (busy || !CRT.on) return; busy = true; dirty = false;
    const im = new Image(), W = CRT.W, Hh = CRT.H;
    im.onload = () => {
      try { gl.bindTexture(gl.TEXTURE_2D, tex); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, im); raster(W, Hh); haveTex = true; CRT.shots = (CRT.shots || 0) + 1; CRT.tw = W; CRT.th = Hh; }
      catch (e) { CRT.fail(e); }
      busy = false;
    };
    im.onerror = () => { busy = false; CRT.fail(new Error('the picture of the screen could not be made')); };
    im.src = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(shot());
  };
  CRT.shot = shot;
  CRT.fail = e => { console.error('CRT pass off:', e.message); CRT.ok = false; H.state.crt = false; H.refresh(); };

  // the first shader: the picture is cleaned into the tube's pixels (once per picture, not per frame)
  const raster = (W, Hh) => {
    const O = window.CRTP || {};
    gl.bindTexture(gl.TEXTURE_2D, rtex); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, W, Hh, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    gl.bindFramebuffer(gl.FRAMEBUFFER, fbo); gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, rtex, 0);
    gl.viewport(0, 0, W, Hh); gl.useProgram(prog1); gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.uniform2f(U1.res, W, Hh); gl.uniform1f(U1.edge, O.edge ?? 0.35);
    gl.drawArrays(gl.TRIANGLES, 0, 3); gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  };
  CRT.again = () => { if (haveTex) raster(CRT.tw, CRT.th); };

  const draw = now => {
    requestAnimationFrame(draw);
    if (!CRT.on) return;
    if (dirty || (H.state.playing && !root.classList.contains('still'))) take();
    if (!haveTex) return;
    const S = H.state, still = root.classList.contains('still'), scan = S.scan, O = window.CRTP || {};
    gl.viewport(0, 0, glass.width, glass.height); gl.useProgram(prog); gl.bindTexture(gl.TEXTURE_2D, rtex);
    gl.uniform2f(U.res, CRT.tw, CRT.th);
    gl.uniform1f(U.hardScan, -8 - Math.max(0, scan - 0.5) * 16); gl.uniform1f(U.hardPix, O.pix ?? -12);
    gl.uniform1f(U.scanMix, Math.min(1, scan * 2)); gl.uniform1f(U.bloomAmount, S.glow * (O.bloom ?? 0.2));
    gl.uniform1f(U.mask, S.mode === 'colour' ? 1 : 0); gl.uniform1f(U.phase, 0.25);
    gl.uniform1f(U.time, still ? 0 : now / 1000); gl.uniform1f(U.hum, still ? 0 : 1);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
  };

  // the real UI is invisible while the shader shows it, so what the pointer is over is marked by hand
  let hov = [];
  tube.addEventListener('mouseover', e => { hov.forEach(n => n.classList.remove('is-hover')); hov = [];
    for (let n = e.target; n && n !== tube; n = n.parentElement) { n.classList.add('is-hover'); hov.push(n); } });
  tube.addEventListener('mouseleave', () => { hov.forEach(n => n.classList.remove('is-hover')); hov = []; });

  CRT.update = () => { CRT.layout(); dirty = true; };
  CRT.start = () => {
    if (!gl) H.state.crt = false; // no WebGL: the flat screen
    buildCss(); CRT.layout();
    new MutationObserver(() => { dirty = true; }).observe(root, { subtree: true, childList: true, attributes: true, characterData: true });
    tube.addEventListener('scroll', () => { dirty = true; }, true);
    addEventListener('resize', () => { if (CRT.layout()) H.refresh(); });
    requestAnimationFrame(draw);
  };
})();
