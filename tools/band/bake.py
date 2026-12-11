# Makes Resources/band.bin, the figures on the 3D stage, from four Mixamo FBX files (Y Bot, "FBX Binary, With Skin, 30 fps"):
#   python3 -I tools/band/bake.py <guitar_a.fbx> <guitar_b.fbx> <drums.fbx> <singing.fbx> <out>
# (Mixamo: Guitar Playing 1 and 2, Playing Drums, Singing.) The FBX files themselves stay out of the repository.
# What's in it, little endian, all of it zlib-compressed (Source/BandFigures.cpp reads it):
#   "HBND", version 1, vertices, triangles, bones, clips (u16 each)
#   per vertex: x y z (i16, 0.01 cm), normal (i8 x 3), part (u8), bones (u8 x 4), weights (u8 x 4)
#   per triangle: u16 x 3;  per bone: name length u8, name, rest position f32 x 3 (cm)
#   per clip: name length u8, name, frames u16, frames per second f32, then per frame and bone:
#     quaternion x y z w (i16, / 32767), translation (i16, 0.02 cm): what turns the rest pose into that frame
import heapq, os, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from rig import Rig

TRIANGLES, FPS = 3600, 20.0
files, out = sys.argv[1:5], sys.argv[5]
clips = ['guitar', 'bass', 'drums', 'sing']
rigs = [Rig(f) for f in files]
r = rigs[0]

def simplify(V, F, W, target):
    """Quadric edge collapse onto one of the edge's ends (so every vertex left keeps its own weights)."""
    V = [tuple(map(float, v)) for v in V]
    F = [list(map(int, f)) for f in F]
    alive = [True] * len(F)
    at = [set() for _ in V]
    for i, f in enumerate(F):
        for v in f: at[v].add(i)
    Q = [[0.0] * 10 for _ in V]
    def normal(a, b, c):
        ux, uy, uz = b[0]-a[0], b[1]-a[1], b[2]-a[2]; wx, wy, wz = c[0]-a[0], c[1]-a[1], c[2]-a[2]
        return uy*wz - uz*wy, uz*wx - ux*wz, ux*wy - uy*wx
    for f in F:
        n = normal(*(V[v] for v in f)); l = (n[0]**2 + n[1]**2 + n[2]**2) ** 0.5
        if l < 1e-9: continue
        a, b, c = n[0]/l, n[1]/l, n[2]/l; d = -(a*V[f[0]][0] + b*V[f[0]][1] + c*V[f[0]][2]); k = l * 0.5
        q = [a*a*k, a*b*k, a*c*k, a*d*k, b*b*k, b*c*k, b*d*k, c*c*k, c*d*k, d*d*k]
        for v in f: Q[v] = [x + y for x, y in zip(Q[v], q)]
    def err(q, p):
        x, y, z = p
        return q[0]*x*x + 2*q[1]*x*y + 2*q[2]*x*z + 2*q[3]*x + q[4]*y*y + 2*q[5]*y*z + 2*q[6]*y + q[7]*z*z + 2*q[8]*z + q[9]
    def cost(u, v):                             # u goes into v
        q = [x + y for x, y in zip(Q[u], Q[v])]
        d = sum((a - b) ** 2 for a, b in zip(V[u], V[v]))
        wu, wv = W[u], W[v]                     # (not across a joint: weights that differ cost)
        dw = sum(abs(wu.get(b, 0) - wv.get(b, 0)) for b in set(wu) | set(wv))
        return max(0.0, err(q, V[v])) + d * (0.002 + 0.02 * dw)
    stamp = [0] * len(V)
    heap = []
    def push(u, v):
        a, b = cost(u, v), cost(v, u)
        if b < a: u, v, a = v, u, b
        heapq.heappush(heap, (a, u, v, stamp[u], stamp[v]))
    edges = {tuple(sorted((f[i], f[(i + 1) % 3]))) for f in F for i in range(3)}
    for u, v in edges: push(u, v)
    left = len(F)
    while left > target and heap:
        _, u, v, su, sv = heapq.heappop(heap)
        if stamp[u] != su or stamp[v] != sv or not at[u] or not at[v]: continue
        bad = False
        for i in at[u]:
            f = F[i]
            if v in f: continue
            p = [V[x] for x in f]; q = [V[v] if x == u else V[x] for x in f]
            n, m = normal(*p), normal(*q)
            ln = (n[0]**2 + n[1]**2 + n[2]**2) ** 0.5; lm = (m[0]**2 + m[1]**2 + m[2]**2) ** 0.5
            if lm < 1e-9 or (n[0]*m[0] + n[1]*m[1] + n[2]*m[2]) < 0.15 * ln * lm: bad = True; break
        if bad: continue
        for i in list(at[u]):
            f = F[i]
            if v in f:
                alive[i] = False; left -= 1
                for x in f: at[x].discard(i)
            else:
                f[f.index(u)] = v
                at[v].add(i)
        at[u] = set()
        Q[v] = [x + y for x, y in zip(Q[u], Q[v])]
        stamp[u] += 1; stamp[v] += 1
        near = {x for i in at[v] for x in F[i]} - {v}
        for x in near: push(x, v)
    faces = [f for f, a in zip(F, alive) if a]
    used = sorted({v for f in faces for v in f})
    new = {v: i for i, v in enumerate(used)}
    return used, [[new[v] for v in f] for f in faces]

used, tris = simplify(r.V, r.F, r.W, TRIANGLES)
V = r.V[used]; part = r.part[used]; W = [r.W[i] for i in used]
N = np.zeros_like(V)
for a, b, c in tris:
    n = np.cross(V[b] - V[a], V[c] - V[a])
    for v in (a, b, c): N[v] += n
N /= np.maximum(1e-9, np.linalg.norm(N, axis=1))[:, None]

bones = [i for i, b in enumerate(r.bind) if b is not None]
slot = {b: i for i, b in enumerate(bones)}
o = bytearray(b'HBND') + struct.pack('<5H', 1, len(V), len(tris), len(bones), len(clips))
for p, n, k, w in zip(V, N, part, W):
    top = sorted(w.items(), key=lambda x: -x[1])[:4]; s = sum(x[1] for x in top) or 1.0
    ids = [slot[b] for b, _ in top] + [0] * (4 - len(top)); ws = [round(x / s * 255) for _, x in top] + [0] * (4 - len(top)); ws[0] += 255 - sum(ws)
    o += struct.pack('<3h3bB4B4B', *(round(x * 100) for x in p), *(round(x * 127) for x in n), int(k), *ids, *ws)
for t in tris: o += struct.pack('<3H', *t)
for b in bones:
    nm = r.names[b].encode(); o += bytes([len(nm)]) + nm + struct.pack('<3f', *np.linalg.inv(r.bind[b])[:3, 3])

def quat(R):
    t = np.trace(R)
    if t > 0: s = np.sqrt(t + 1) * 2; q = ((R[2,1]-R[1,2])/s, (R[0,2]-R[2,0])/s, (R[1,0]-R[0,1])/s, s/4)
    else:
        i = int(np.argmax(np.diag(R))); j, k = (i + 1) % 3, (i + 2) % 3
        s = np.sqrt(1 + R[i,i] - R[j,j] - R[k,k]) * 2; q = [0.0] * 4
        q[i] = s / 4; q[j] = (R[j,i] + R[i,j]) / s; q[k] = (R[k,i] + R[i,k]) / s; q[3] = (R[k,j] - R[j,k]) / s
    q = np.array(q); return q / np.linalg.norm(q)

worst = 0.0
for nm, rig in zip(clips, rigs):
    n = max(2, round(rig.end * FPS))                              # (they loop: the last frame would be the first again)
    o += bytes([len(nm)]) + nm.encode() + struct.pack('<Hf', n, n / rig.end)
    ix = [rig.names.index(r.names[b]) for b in bones]
    for f in range(n):
        G = rig.globals_at(f / n * rig.end)
        for b, i in zip(bones, ix):
            M = G[i] @ r.bind[b]
            worst = max(worst, abs(np.linalg.det(M[:3,:3]) - 1))
            o += struct.pack('<7h', *(int(round(x * 32767)) for x in quat(M[:3,:3])), *(int(round(x * 50)) for x in M[:3,3]))
z = zlib.compress(bytes(o), 9)
open(out, 'wb').write(z)
print(len(V), 'vertices', len(tris), 'triangles', len(bones), 'bones;', len(o), 'bytes,', len(z), 'compressed; scale off by at most', round(worst, 4))
