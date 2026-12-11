# A Mixamo FBX (binary, with skin): its mesh, its skeleton and one animation, as plain arrays.
import numpy as np
import fbx

TICKS = 46186158000.0

def rot(deg):                                   # FBX's XYZ order: Z * Y * X
    x, y, z = np.radians(deg)
    cx, sx, cy, sy, cz, sz = np.cos(x), np.sin(x), np.cos(y), np.sin(y), np.cos(z), np.sin(z)
    X = np.array([[1,0,0],[0,cx,-sx],[0,sx,cx]]); Y = np.array([[cy,0,sy],[0,1,0],[-sy,0,cy]]); Z = np.array([[cz,-sz,0],[sz,cz,0],[0,0,1]])
    return Z @ Y @ X

def m4(R, t):
    M = np.eye(4); M[:3,:3] = R; M[:3,3] = t; return M

class Rig:
    def __init__(self, path):
        root, _ = fbx.read(path)
        ob = {k.props[0]: k for k in root.get('Objects').kids}
        con = [(c.props[0], c.props[1], c.props[2], c.props[3] if len(c.props) > 3 else None) for c in root.get('Connections').kids]
        kids = {}
        for t, a, b, p in con: kids.setdefault(b, []).append((a, p))
        parents = {}
        for t, a, b, p in con: parents.setdefault(a, []).append((b, p))
        name = lambda i: ob[i].props[1].split('\0')[0].replace('mixamorig:', '')
        def props(i):
            return {p.props[0]: p.props[4:] for p in (ob[i].get('Properties70') or fbx.Node('', [], [])).kids}
        models = [i for i, k in ob.items() if k.name == 'Model']
        self.bones = [i for i in models if ob[i].props[2] == 'LimbNode']
        self.names = [name(i) for i in self.bones]
        index = {i: n for n, i in enumerate(self.bones)}
        self.parent = [next((index[b] for b, _ in parents.get(i, []) if b in index), -1) for i in self.bones]
        # (parents first)
        order = sorted(range(len(self.bones)), key=lambda n: self._depth(n))
        self.order = order
        P = [props(i) for i in self.bones]
        get = lambda p, k, d: np.array(p.get(k, d)[:3], float)
        self.T = [get(p, 'Lcl Translation', (0,0,0)) for p in P]
        self.R = [get(p, 'Lcl Rotation', (0,0,0)) for p in P]
        self.S = [get(p, 'Lcl Scaling', (1,1,1)) for p in P]
        self.pre = [rot(get(p, 'PreRotation', (0,0,0))) for p in P]
        # the animation: the stack named mixamo.com
        stack = next(i for i, k in ob.items() if k.name == 'AnimationStack' and 'mixamo' in k.props[1])
        layers = {a for a, _ in kids[stack] if ob[a].name == 'AnimationLayer'}
        self.curves = {}
        self.end = 0.0
        for i, k in ob.items():
            if k.name != 'AnimationCurveNode' or not any(b in layers for b, _ in parents.get(i, [])): continue
            for b, p in parents[i]:
                if b in index and p:
                    for c, cp in kids.get(i, []):
                        if ob[c].name == 'AnimationCurve':
                            t = ob[c].get('KeyTime').props[0] / TICKS
                            v = ob[c].get('KeyValueFloat').props[0]
                            self.curves[(index[b], p, cp)] = (t, v)
                            self.end = max(self.end, t[-1])
        # the mesh, both parts in one, its skin
        V, N, F, W, part = [], [], [], [], []
        base = 0
        self.bind = [None] * len(self.bones)
        for g in [i for i, k in ob.items() if k.name == 'Geometry' and k.props[2] == 'Mesh']:
            v = np.array(ob[g].get('Vertices').props[0]).reshape(-1, 3)
            poly, faces = [], []
            for ix in ob[g].get('PolygonVertexIndex').props[0]:
                if ix < 0:
                    poly.append(-ix - 1)
                    faces += [(poly[0], poly[n], poly[n + 1]) for n in range(1, len(poly) - 1)]
                    poly = []
                else: poly.append(int(ix))
            w = [dict() for _ in range(len(v))]
            for sk, _ in kids.get(g, []):
                if ob[sk].name != 'Deformer' or ob[sk].props[2] != 'Skin': continue
                for cl, _ in kids.get(sk, []):
                    if ob[cl].props[2] != 'Cluster': continue
                    bone = next((index[a] for a, _ in kids.get(cl, []) if a in index), None)
                    if bone is None: continue
                    link = np.array(ob[cl].get('TransformLink').props[0]).reshape(4, 4).T
                    self.bind[bone] = np.linalg.inv(link)
                    if ob[cl].get('Indexes') is None: continue
                    for a, b in zip(ob[cl].get('Indexes').props[0], ob[cl].get('Weights').props[0]):
                        if b > 0.001: w[a][bone] = w[a].get(bone, 0) + float(b)
            V.append(v); F += [(a + base, b + base, c + base) for a, b, c in faces]; W += w
            part += [0 if 'Surface' in ob[g].props[1] else 1] * len(v)
            base += len(v)
        self.V = np.vstack(V); self.F = np.array(F); self.W = W; self.part = np.array(part)

    def _depth(self, n):
        d = 0
        while self.parent[n] >= 0: n = self.parent[n]; d += 1
        return d

    def globals_at(self, t):
        def val(n, kind, rest):
            return np.array([np.interp(t, *self.curves[(n, kind, 'd|' + a)]) if (n, kind, 'd|' + a) in self.curves else rest[k] for k, a in enumerate('XYZ')])
        G = [None] * len(self.bones)
        for n in self.order:
            L = m4(self.pre[n] @ rot(val(n, 'Lcl Rotation', self.R[n])) @ np.diag(self.S[n]), val(n, 'Lcl Translation', self.T[n]))
            G[n] = L if self.parent[n] < 0 else G[self.parent[n]] @ L
        return G
