#!/usr/bin/env python3
"""LEGO Racers 2 (PC) MDL2 (.MD2) model parser / OBJ exporter / static writer.
See docs/MDL2_NOTES.md for the format.  Loader: FUN_004a8140 (header+GEO), outer chunk loop FUN_004a8ec0's caller (0x004a8e..)."""
import struct, sys, os

class MDL2Error(Exception):
    pass

PRIM_TRILIST, PRIM_STRIP1, PRIM_STRIP2, PRIM_QUADS_OR_LINES, PRIM_LINESTRIP, PRIM_POINTS = range(6)

class _R:
    def __init__(s, b): s.b = b; s.p = 0
    def take(s, n):
        if n < 0 or s.p + n > len(s.b): raise MDL2Error('overrun at 0x%x (+%d)' % (s.p, n))
        r = s.b[s.p:s.p + n]; s.p += n; return r
    def u32(s): return struct.unpack('<I', s.take(4))[0]
    def i32(s): return struct.unpack('<i', s.take(4))[0]
    def f(s, n): return struct.unpack('<%df' % n, s.take(4 * n))

def _cstr(b):
    return b.split(b'\0', 1)[0].decode('latin1')

def tris_from_indices(idx, prim):
    out = []
    if prim == PRIM_TRILIST:
        for i in range(0, len(idx) - 2, 3): out.append((idx[i], idx[i+1], idx[i+2]))
    elif prim in (PRIM_STRIP1, PRIM_STRIP2):
        for i in range(len(idx) - 2):
            a, b, c = idx[i], idx[i+1], idx[i+2]
            if a == b or b == c or a == c: continue
            out.append((a, c, b) if i & 1 else (a, b, c))
    return out

def parse(data):
    r = _R(bytes(data))
    magic = r.take(4)
    if magic not in (b'MDL0', b'MDL1', b'MDL2'): raise MDL2Error('bad magic %r' % magic)
    ver = int(magic[3:4]); m = {'magic': magic.decode(), 'version': ver}
    m['chunk_off'] = r.u32() if ver >= 1 else 0            # = offset of GEO chunk - 8 (seen); not used by loader
    m['center'] = r.f(3)
    m['radius'] = r.f(1)[0]
    m['flags'] = 0; m['has_bounds'] = 0
    if ver >= 1:
        m['flags'] = r.u32()                  # param_1[9]
        m['has_bounds'] = r.u32()
        if m['has_bounds']:
            m['bbox_min'] = r.f(3); m['bbox_max'] = r.f(3)
            m['bounds_extra'] = r.f(3)
            m['bounds_tail'] = r.take(4)
        m['matrix'] = r.f(16)
    ntex = r.u32()
    if ntex > 4096: raise MDL2Error('texture count %d' % ntex)
    tex = []
    for i in range(ntex):
        name = r.take(0x100); a, b = struct.unpack('<II', r.take(8))
        tex.append({'name': _cstr(name), 'raw_name': name, 'kind': a, 'ref': b})
    m['textures'] = tex
    nmat = r.u32()
    if nmat > 4096: raise MDL2Error('material count %d' % nmat)
    mats = []
    for i in range(nmat):
        raw = r.take(0x58 if ver >= 2 else 0x1c)
        f = struct.unpack('<%df' % (len(raw) // 4), raw)
        if ver >= 2:
            mats.append({'raw': raw, 'ambient': f[0:4], 'diffuse': f[4:8], 'specular': f[8:12], 'rest': f[12:]})
        else:   # MDL0/1 28-byte layout: not reverse engineered (loader converts via FUN_004c11e0)
            mats.append({'raw': raw, 'ambient': (0.5, 0.5, 0.5, 0.0), 'diffuse': (0.9, 0.9, 0.9, 0.0), 'specular': (0.5, 0.5, 0.5, 0.0), 'rest': f[6:]})
    m['materials'] = mats
    m['p2g0'] = None
    tag = r.take(4) if ver >= 1 else b'GEO0'
    if tag == b'P2G0':   # pre-baked platform geometry; the loader skips it if unusable, GEO follows
        sz = r.u32(); m['p2g0'] = r.take(sz)
        tag = r.take(4)
    if tag not in (b'GEO0', b'GEO1'): raise MDL2Error('expected GEO tag, got %r at 0x%x' % (tag, r.p - 4))
    m['geo_tag'] = tag.decode()
    m['geo_size'] = r.u32() if ver >= 1 else 0
    ngroups = r.u32()
    if ngroups > 64: raise MDL2Error('group count %d' % ngroups)
    groups = []
    for gi in range(ngroups):
        g = {}
        if tag == b'GEO1':
            g['kind'], g['lod_dist'], nmesh, g['has_extra'], g['_ptr'] = struct.unpack('<IfIII', r.take(20))
            g['extra'] = [r.f(3) for _ in range(nmesh)] if g['has_extra'] else None
        else:
            nmesh = r.u32(); g['kind'] = 1; g['lod_dist'] = 0.0; g['has_extra'] = 0; g['extra'] = None; g['_ptr'] = 0
        if nmesh > 4096: raise MDL2Error('mesh count %d' % nmesh)
        meshes = []
        for mi in range(nmesh):
            rec = r.take(0x3c)
            mesh = {'rec': rec}
            mesh['id'], mesh['nverts_rec'] = struct.unpack('<HH', rec[:4])
            nl = struct.unpack_from('<H', rec, 0x18)[0]
            if nl > 4: raise MDL2Error('layer count %d' % nl)
            mesh['nlayers'] = nl
            mesh['layers'] = [struct.unpack_from('<iHBB', rec, 0x1c + 8 * k) for k in range(nl)]
            vh = r.take(0x28)
            v = struct.unpack('<10I', vh)
            stride = v[4]; nv = struct.unpack_from('<H', vh, 0x1a)[0]
            mesh['vhdr'] = vh; mesh['stride'] = stride
            vb = r.take(stride * nv)
            mesh['vbuf'] = vb
            if ver >= 1:
                ih = r.take(12)
                _, prim, ni = struct.unpack('<III', ih)
            else:
                ih = r.take(4); prim = struct.unpack('<I', ih)[0]
                n = mesh['id']          # primitive count in record
                ni = {0: n * 3, 1: n + 2, 2: n + 2, 3: n * 2, 4: n + 1, 5: n}[prim]
            mesh['ihdr'] = ih; mesh['prim'] = prim
            ib = r.take(ni * 2)
            idx = list(struct.unpack('<%dH' % ni, ib))
            if stride < 32: raise MDL2Error('stride %d' % stride)
            if len(idx) and max(idx) >= nv: raise MDL2Error('index out of range')
            uvoff = v[3]; nuv = struct.unpack_from('<H', vh, 0x14)[0]
            if uvoff + 8 > stride: raise MDL2Error('uv offset')
            verts = []; colors = []; uv2 = []
            for i in range(nv):
                o = i * stride
                p = struct.unpack_from('<3f', vb, o); n = struct.unpack_from('<3f', vb, o + 12)
                uv = struct.unpack_from('<2f', vb, o + uvoff)
                verts.append((p, n, uv))
                if uvoff == 28: colors.append(struct.unpack_from('<I', vb, o + 24)[0])
                if nuv >= 2: uv2.append(struct.unpack_from('<2f', vb, o + 32))
            mesh['colors'] = colors or None; mesh['uv2'] = uv2 or None
            mesh['verts'] = verts
            mesh['indices'] = idx
            mesh['tris'] = tris_from_indices(idx, prim)
            mesh['material'] = mesh['layers'][0][0] if nl else -1      # index into m['materials']
            mesh['texture'] = mesh['layers'][0][1] if nl else -1        # index into m['textures']
            mesh['primcount'] = mesh['id']
            meshes.append(mesh)
        g['meshes'] = meshes
        groups.append(g)
    m['groups'] = groups
    m['geo_end'] = r.p
    m['trailer'] = []; m['terminated'] = False
    while r.p < len(r.b):
        t = r.take(4)
        if t == b'\0\0\0\0':          # terminator (loader stops on tag == 0)
            m['terminated'] = True
            if r.p != len(r.b): raise MDL2Error('%d bytes after terminator' % (len(r.b) - r.p))
            break
        sz = r.u32()
        m['trailer'].append((t.decode('latin1'), r.take(sz)))
    # convenience
    m['meshes'] = groups[0]['meshes'] if groups else []
    for g in groups:
        if g['kind'] == 1 : m['meshes'] = g['meshes']; break
    return m

def load(path):
    with open(path, 'rb') as f: return parse(f.read())

def _mtlname(mat, tex):
    return 'mat%d_tex%d' % (mat, tex)

def to_obj(m, objname, mtlname, group=None, flip_v=True):
    """Return (obj_text, mtl_text).  group: index of LOD group (default: first)."""
    gi = 0 if group is None else group
    g = m['groups'][gi]
    out = ['# LEGO Racers 2 MDL2 -> OBJ', 'mtllib %s' % mtlname]
    base = 1; used = set()
    for k, me in enumerate(g['meshes']):
        t = (me['material'], me['texture']); used.add(t)
        out.append('o mesh%d' % k)
        out.append('usemtl %s' % _mtlname(*t))
        for p, n, uv in me['verts']:
            out.append('v %.6f %.6f %.6f' % p)
        for p, n, uv in me['verts']:
            out.append('vt %.6f %.6f' % (uv[0], 1 - uv[1] if flip_v else uv[1]))
        for p, n, uv in me['verts']:
            out.append('vn %.6f %.6f %.6f' % n)
        for a, b, c in me['tris']:
            out.append('f ' + ' '.join('%d/%d/%d' % ((x + base,) * 3) for x in (a, b, c)))
        base += len(me['verts'])
    mtl = []
    for t in sorted(used):
        mi, t = t
        mtl.append('newmtl %s' % _mtlname(mi, t))
        mat = m['materials'][mi] if 0 <= mi < len(m['materials']) else None
        if mat:
            mtl.append('Ka %.4f %.4f %.4f' % tuple(mat['ambient'][:3]))
            mtl.append('Kd %.4f %.4f %.4f' % tuple(mat['diffuse'][:3]))
            mtl.append('Ks %.4f %.4f %.4f' % tuple(mat['specular'][:3]))
        if 0 <= t < len(m['textures']):
            nm = m['textures'][t]['name']
            mtl.append('# source: %s' % nm)
            mtl.append('map_Kd %s' % nm.replace('\\', '/'))
        mtl.append('')
    return '\n'.join(out) + '\n', '\n'.join(mtl)

# ---------------------------------------------------------------- writer
def write_static(meshes, textures, materials=None, radius=None):
    """Build a minimal single-group MDL2.
    meshes: list of dict(texture=int index into `textures`, material=0, verts=[(pos,normal,uv)], tris=[(a,b,c)])
    textures: list of str paths (e.g. 'GAME DATA\\X\\TEXTURES\\FOO.TGA').
    materials: optional list of dict(ambient, diffuse, specular) (rgb); default one grey material."""
    allp = [v[0] for me in meshes for v in me['verts']] or [(0, 0, 0)]
    mn = [min(p[i] for p in allp) for i in range(3)]; mx = [max(p[i] for p in allp) for i in range(3)]
    ctr = [sum(p[i] for p in allp) / len(allp) for i in range(3)]      # guess: centroid (original: unknown pivot)
    if radius is None:                                                 # original: ~ half bbox diagonal
        radius = sum(((mx[i] - mn[i]) / 2) ** 2 for i in range(3)) ** 0.5
    o = bytearray()
    o += b'MDL2' + struct.pack('<I', 0)             # chunk_off patched below
    o += struct.pack('<3f', *ctr) + struct.pack('<f', radius)
    o += struct.pack('<II', 0, 1)                   # flags=0, has_bounds=1
    o += struct.pack('<3f', *mn) + struct.pack('<3f', *mx) + struct.pack('<3f', 0, 0, 0) + struct.pack('<I', 0)
    o += struct.pack('<16f', *([0.0] * 16))         # observed all-zero in original files
    o += struct.pack('<I', len(textures))
    for i, t in enumerate(textures):
        nb = t.encode('latin1'); assert len(nb) < 0x100
        o += nb.ljust(0x100, b'\0') + struct.pack('<II', 0, i)   # kind 0 ; ref = own index
    mats = materials or [dict(ambient=(.5, .5, .5), diffuse=(.9, .9, .9), specular=(.6, .6, .6))]
    o += struct.pack('<I', len(mats))
    for mt in mats:
        r = struct.pack('<12f', *(tuple(mt['ambient'][:3]) + (0,) + tuple(mt['diffuse'][:3]) + (0,) + tuple(mt['specular'][:3]) + (0,)))
        o += r + b'\0' * (0x58 - len(r))
    struct.pack_into('<I', o, 4, len(o) - 8)
    geo = bytearray(struct.pack('<I', 1))
    geo += struct.pack('<IfIII', 1, radius * 1.2, len(meshes), 0, 0)
    for me in meshes:
        verts, tris = me['verts'], me['tris']
        assert len(verts) < 65536
        rec = bytearray(0x3c)
        struct.pack_into('<HH', rec, 0, len(tris), len(verts))
        struct.pack_into('<I', rec, 0x14, 1)
        struct.pack_into('<H', rec, 0x18, 1)
        rec[0x1b] = 1
        struct.pack_into('<iHBB', rec, 0x1c, me.get('material', 0), me.get('texture', 0), 0, 0)
        for k in (1, 2, 3):                         # unused layers
            struct.pack_into('<iHBB', rec, 0x1c + 8 * k, -1, 0xffff, 0x0f, 3)
        geo += rec
        vh = struct.pack('<10I', 0, 12, 0, 24, 32, 1, 0x0b | (len(verts) << 16), 0x3f800001, 0, 0)
        geo += vh
        for p, n, uv in verts: geo += struct.pack('<8f', *p, *n, *uv)
        geo += struct.pack('<III', 1, 0, len(tris) * 3)
        for t in tris: geo += struct.pack('<3H', *t)
    o += b'GEO1' + struct.pack('<I', len(geo)) + geo
    o += b'\0\0\0\0'
    return bytes(o)

def serialize(m):
    """Re-serialise a parsed MDL2 (version 2, GEO1) for byte comparison with the original."""
    assert m['version'] == 2 and m['geo_tag'] == 'GEO1'
    o = bytearray(b'MDL2' + struct.pack('<I', m['chunk_off']))
    o += struct.pack('<3f', *m['center']) + struct.pack('<f', m['radius'])
    o += struct.pack('<II', m['flags'], m['has_bounds'])
    if m['has_bounds']:
        o += struct.pack('<3f3f3f', *m['bbox_min'], *m['bbox_max'], *m['bounds_extra']) + m['bounds_tail']
    o += struct.pack('<16f', *m['matrix'])
    o += struct.pack('<I', len(m['textures']))
    for t in m['textures']: o += t['raw_name'] + struct.pack('<II', t['kind'], t['ref'])
    o += struct.pack('<I', len(m['materials']))
    for t in m['materials']: o += t['raw']
    geo = bytearray(struct.pack('<I', len(m['groups'])))
    for g in m['groups']:
        geo += struct.pack('<IfIII', g['kind'], g['lod_dist'], len(g['meshes']), g['has_extra'], g['_ptr'])
        if g['has_extra']:
            for e in g['extra']: geo += struct.pack('<3f', *e)
        for me in g['meshes']:
            geo += me['rec'] + me['vhdr'] + me['vbuf'] + me['ihdr'] + struct.pack('<%dH' % len(me['indices']), *me['indices'])
    if m['p2g0'] is not None: o += b'P2G0' + struct.pack('<I', len(m['p2g0'])) + m['p2g0']
    o += b'GEO1' + struct.pack('<I', len(geo)) + geo
    for t, b in m['trailer']: o += t.encode('latin1') + struct.pack('<I', len(b)) + b
    if m['terminated']: o += b'\0\0\0\0'
    return bytes(o)

def export_textures(m, root, outdir):
    """Convert referenced textures (.TGA name -> .MIP under `root`, case-insensitive) to PNG in outdir.
    Returns {texture index: png basename}."""
    import mip
    res = {}
    for i, t in enumerate(m['textures']):
        rel = t['name'].replace('\\', '/')
        rel = os.path.splitext(rel)[0] + '.MIP'
        cur = root; ok = True
        for part in rel.split('/'):
            if part == 'GAME DATA' or (cur == root and part.lower() == os.path.basename(root).lower()): pass
            try: hit = [e for e in os.listdir(cur) if e.lower() == part.lower()]
            except OSError: hit = []
            if not hit:
                if cur == root: continue          # path begins with 'GAME DATA' which may itself be root
                ok = False; break
            cur = os.path.join(cur, hit[0])
        if ok and os.path.isfile(cur):
            try:
                t2 = mip.parse(open(cur, 'rb').read())
                nm = os.path.splitext(os.path.basename(cur))[0] + '.png'
                open(os.path.join(outdir, nm), 'wb').write(mip.level_png(t2, 0)); res[i] = nm
            except Exception: pass
    return res

if __name__ == '__main__':
    args = sys.argv[1:]
    root = None
    if '--textures' in args:
        k = args.index('--textures'); root = args[k + 1]; del args[k:k + 2]
    if len(args) < 2:
        print('usage: mdl2.py in.MD2 out.obj [group] [--textures "<...>/GAME DATA"]'); sys.exit(1)
    m = load(args[0])
    out = args[1]
    mtl = os.path.splitext(out)[0] + '.mtl'
    obj, mt = to_obj(m, out, os.path.basename(mtl), int(args[2]) if len(args) > 2 else None)
    if root:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        pngs = export_textures(m, root, os.path.dirname(os.path.abspath(out)))
        lines = []
        for ln in mt.split('\n'):
            if ln.startswith('map_Kd '):
                nm = ln[7:]
                for i, t in enumerate(m['textures']):
                    if t['name'].replace('\\', '/') == nm and i in pngs: ln = 'map_Kd ' + pngs[i]
            lines.append(ln)
        mt = '\n'.join(lines)
    open(out, 'w').write(obj); open(mtl, 'w').write(mt)
    print('%s: %d textures, %d groups, %d meshes in group0, wrote %s' % (m['magic'], len(m['textures']), len(m['groups']), len(m['groups'][0]['meshes']), out))
