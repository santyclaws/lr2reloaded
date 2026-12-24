"""Blender scene (made by lr2_blender_import.py) -> LEGO Racers 2 .WRL

Headless: blender -b <WORLD.blend> -P lr2_blender_export.py -- <original WORLD.WRL> <out WORLD.WRL>
(or run inside Blender's Text Editor after setting ORIG / OUT below)

Rules
- every object tagged lr2_index maps back to record #lr2_index of the original file
- moved / rotated objects and edited curve points are written back
- an object deleted in Blender removes its record
- a duplicated object (Shift+D) becomes a new copy of that record, inserted after the original
- anything not shown in Blender (cameras, AI sections, scripts, ...) is copied unchanged
"""
import bpy, sys, os, struct
from mathutils import Vector

argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
ORIG = argv[0] if argv else bpy.context.scene.get('lr2_orig', '')
OUT = argv[1] if len(argv) > 1 else bpy.context.scene.get('lr2_out', '')
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import wrl

def b2g(v): return (v.x, v.z, v.y)
def q2g(q): return (-q.x, -q.z, -q.y, q.w)      # inverse of the importer's mapping

ver, recs = wrl.records(open(ORIG, 'rb').read())
by_idx = {}
for ob in bpy.data.objects:
    if 'lr2_index' in ob:
        by_idx.setdefault(int(ob['lr2_index']), []).append(ob)

def curve_pts(ob):
    sp = ob.data.splines[0]
    return [b2g(ob.matrix_world @ Vector(p.co[:3])) for p in sp.points]

TOL = 1e-3
def changed(a, b): return max(abs(x - y) for x, y in zip(a, b)) > TOL

def write_pts(b, off, stride, pts):
    for k, p in enumerate(pts):
        o = off + k * stride
        if changed(struct.unpack_from('<3f', b, o), p): struct.pack_into('<3f', b, o, *p)

def apply(body, objs, cls):
    """Only fields the user actually changed are rewritten; everything else stays byte-identical."""
    b = bytearray(body)
    for ob in objs:
        role = ob.get('lr2_role', '')
        if role == 'obj' and len(b) >= 0x50:
            loc = ob.matrix_world.to_translation() if ob.parent else ob.location
            g = b2g(loc)
            if changed(struct.unpack_from('<3f', b, 0x34), g): struct.pack_into('<3f', b, 0x34, *g)
            ox, oy, oz, ow = struct.unpack_from('<4f', b, 0x40)
            orig_b = (ow, -ox, -oz, -oy)                       # what the importer put in rotation_quaternion
            q = ob.rotation_quaternion if ob.rotation_mode == 'QUATERNION' else ob.matrix_world.to_quaternion()
            if changed(orig_b, tuple(q)) and changed(orig_b, tuple(-c for c in q)):
                qn = q.normalized(); struct.pack_into('<4f', b, 0x40, *q2g(qn))
        elif role == 'aiquad':
            write_pts(b, 0x34, 12, curve_pts(ob)[:4])
        elif role == 'gate':
            write_pts(b, 0x108, 12, curve_pts(ob)[:4])
        elif role == 'spline':
            pts = curve_pts(ob); n = struct.unpack_from('<I', b, 0x38)[0]
            if len(pts) != n: print('WARNING: %s point count changed %d->%d, keeping original count' % (ob.name, n, len(pts)))
            write_pts(b, 0x44, 32, pts[:n])
    return bytes(b)

out = []; stats = dict(kept=0, edited=0, deleted=0, added=0)
for i, r in enumerate(recs):
    objs = by_idx.get(i)
    if not objs:
        if 'pos' in r:                      # the importer showed it, so it was deleted in Blender
            stats['deleted'] += 1; continue
        out.append(r); stats['kept'] += 1; continue
    # group: the object(s) that came from the import vs. Blender duplicates (name suffix .001 ...)
    roles = {}
    for ob in sorted(objs, key=lambda o: o.name):
        roles.setdefault(ob.get('lr2_role'), []).append(ob)
    copies = max(len(v) for v in roles.values())
    for c in range(copies):
        group = [v[c] for v in roles.values() if c < len(v)]
        nr = dict(r); nr['body'] = apply(r['body'], group, r['cls'])
        out.append(nr)
        if c == 0: stats['edited' if nr['body'] != r['body'] else 'kept'] += 1
        else: stats['added'] += 1
data = wrl.write(ver, out)
os.makedirs(os.path.dirname(os.path.abspath(OUT)), exist_ok=True)
open(OUT, 'wb').write(data)
print('LR2 export:', OUT, len(out), 'records', stats)
