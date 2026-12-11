# A small reader for binary FBX files: the node tree.
import struct, zlib
import numpy as np
class Node:
    __slots__=('name','props','kids')
    def __init__(s,n,p,k): s.name,s.props,s.kids=n,p,k
    def get(s,n): return next((k for k in s.kids if k.name==n),None)
    def all(s,n): return [k for k in s.kids if k.name==n]
def read(path):
    d=open(path,'rb').read(); assert d[:18]==b'Kaydara FBX Binary'
    ver=struct.unpack_from('<I',d,23)[0]; big=ver>=7500
    def prop(o):
        t=chr(d[o]); o+=1
        if t=='Y': return struct.unpack_from('<h',d,o)[0],o+2
        if t=='C': return bool(d[o]),o+1
        if t=='I': return struct.unpack_from('<i',d,o)[0],o+4
        if t=='F': return struct.unpack_from('<f',d,o)[0],o+4
        if t=='D': return struct.unpack_from('<d',d,o)[0],o+8
        if t=='L': return struct.unpack_from('<q',d,o)[0],o+8
        if t in 'fdlib':
            n,enc,cl=struct.unpack_from('<III',d,o); o+=12
            dt={'f':'<f4','d':'<f8','l':'<i8','i':'<i4','b':'u1'}[t]
            raw=d[o:o+cl] if enc else d[o:o+n*np.dtype(dt).itemsize]
            end=o+(cl if enc else n*np.dtype(dt).itemsize)
            if enc: raw=zlib.decompress(raw)
            return np.frombuffer(raw,dt,n),end
        if t in 'SR':
            n=struct.unpack_from('<I',d,o)[0]; o+=4
            v=d[o:o+n]; return (v.decode('utf8','replace') if t=='S' else v),o+n
        raise ValueError(t)
    def node(o):
        if big: end,n,_=struct.unpack_from('<QQQ',d,o); o+=24
        else: end,n,_=struct.unpack_from('<III',d,o); o+=12
        ln=d[o]; name=d[o+1:o+1+ln].decode(); o+=1+ln
        if end==0: return None,o
        ps=[]
        for _ in range(n): v,o=prop(o); ps.append(v)
        kids=[]
        while o<end:
            k,o=node(o)
            if k is None: break
            kids.append(k)
        return Node(name,ps,kids),end
    o=27; top=[]
    while True:
        k,o=node(o)
        if k is None: break
        top.append(k)
    return Node('root',[],top),ver
