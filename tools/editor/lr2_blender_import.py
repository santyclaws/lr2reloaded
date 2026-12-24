"""LEGO Racers 2 world -> Blender importer (prototype).

Headless:  blender -b --factory-startup -P lr2_blender_import.py -- <scene.json> <out.blend> [preview.png]

scene.json / heights.bin come from tools/editor/export_scene.py.
Game coords: X right, Y up, Z forward.  Blender: Z up, so (x, y, z) -> (x, z, y).
"""
import bpy, bmesh, json, sys, struct, math
from mathutils import Vector, Quaternion

argv = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
scene_path, out_blend = argv[0], argv[1]
png = argv[2] if len(argv) > 2 else None
import os

S = json.load(open(scene_path))
def g2b(p): return Vector((p[0], p[2], p[1]))

bpy.ops.wm.read_factory_settings(use_empty=True)
scn = bpy.context.scene
cols = {}
def col(name):
    if name not in cols:
        c = bpy.data.collections.new(name); scn.collection.children.link(c); cols[name] = c
    return cols[name]
def mat(name, rgba):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.diffuse_color = rgba; m.use_nodes = True
    m.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = rgba
    return m


# --- real LR2 models (cache made by models_cache.py) ---
import re
MDIR = os.environ.get('LR2_MODELS') or os.path.join(os.path.dirname(os.path.abspath(scene_path)), '..', 'mcache')
_mesh_cache = {}; _tex_mats = {}
def tex_mat(png):
    if png in _tex_mats: return _tex_mats[png]
    m = bpy.data.materials.new(png or 'untextured'); m.use_nodes = True
    if png and os.path.exists(os.path.join(MDIR, 'tex', png)):
        nt = m.node_tree; img = bpy.data.images.load(os.path.join(MDIR, 'tex', png), check_existing=True)
        tn = nt.nodes.new('ShaderNodeTexImage'); tn.image = img
        b = nt.nodes['Principled BSDF']; nt.links.new(tn.outputs['Color'], b.inputs['Base Color'])
        nt.links.new(tn.outputs['Alpha'], b.inputs['Alpha'])
    _tex_mats[png] = m; return m
def model_mesh(path):
    if path in _mesh_cache: return _mesh_cache[path]
    k = re.sub(r'[^A-Z0-9_]+', '_', path.upper().replace('GAME DATA\\', ''))[:-4]
    f = os.path.join(MDIR, 'models', k + '.json')
    if not os.path.exists(f): _mesh_cache[path] = None; return None
    M = json.load(open(f)); verts = []; faces = []; uvs = []; mids = []; mats = []
    for me in M['meshes']:
        base = len(verts) // 1; n = len(me['v']) // 3
        verts += [tuple(me['v'][j*3:j*3+3]) for j in range(n)]
        if me['tex'] not in mats: mats.append(me['tex'])
        mi = mats.index(me['tex'])
        for t in range(len(me['f']) // 3):
            a, b2, c = me['f'][t*3:t*3+3]
            faces.append((base + a, base + b2, base + c)); mids.append(mi)
            uvs += [tuple(me['uv'][a*2:a*2+2]), tuple(me['uv'][b2*2:b2*2+2]), tuple(me['uv'][c*2:c*2+2])]
    mesh = bpy.data.meshes.new(os.path.basename(path)[:-4])
    mesh.from_pydata(verts, [], faces); mesh.update()
    for m in mats: mesh.materials.append(tex_mat(m))
    for p, mi in zip(mesh.polygons, mids): p.material_index = mi
    uvl = mesh.uv_layers.new(); uvl.data.foreach_set('uv', [c for uv in uvs for c in uv])
    _mesh_cache[path] = mesh; return mesh

# --- terrains (one per cLegoTerrain; some worlds have one per track layer) ---
layer_names = S['layers']
def lname(l): return layer_names[l] if l < len(layer_names) and layer_names[l] else 'L%d' % l
for k, T in enumerate(S['terrains']):
    n = T['n']; sp = T['spacing']; org = T['origin']
    H = struct.unpack('<%df' % (n * n), open(os.path.join(os.path.dirname(scene_path), T['file']), 'rb').read())
    me = bpy.data.meshes.new('Terrain_%d' % k)
    verts = [(org + r * sp, org + c * sp, H[r * n + c]) for r in range(n) for c in range(n)]
    faces = [(r*n+c, (r+1)*n+c, (r+1)*n+c+1, r*n+c+1) for r in range(n-1) for c in range(n-1)]
    me.from_pydata(verts, [], faces); me.update()
    for p in me.polygons: p.use_smooth = True
    ob = bpy.data.objects.new('Terrain %s' % lname(T['layer']), me); col(lname(T['layer'])).objects.link(ob)
    ob['lr2_terrain'] = T['path']
    me.materials.append(mat('terrain', (0.45, 0.6, 0.3, 1)))
    if k: ob.hide_render = True   # extra track terrains overlap the first; show via collections
org = S['terrains'][0]['origin']

# --- objects ---
LCOL = {'cCheckPoint': (1, .8, 0, 1), 'cRaceStartPos': (0, .6, 1, 1), 'cAIQuad': (1, 0, 1, 1),
        'cWeaponPickup': (1, .2, .2, 1), 'cGeneralStatic': (.8, .8, .8, 1), 'cGeneralMobile': (.6, .6, .9, 1)}
CUR = [0]; ROLE = ['']
def poly(name, pts, closed, collection, rgba, bevel=0.6):
    cu = bpy.data.curves.new(name, 'CURVE'); cu.dimensions = '3D'; cu.bevel_depth = bevel
    s = cu.splines.new('POLY'); s.points.add(len(pts) - 1)
    for i, p in enumerate(pts): s.points[i].co = (*g2b(p), 1)
    s.use_cyclic_u = closed
    o = bpy.data.objects.new(name, cu); collection.objects.link(o); cu.materials.append(mat(name[:20] + 'm', rgba))
    o['lr2_index'] = CUR[0]; o['lr2_role'] = ROLE[0]
    return o

scn['lr2_world'] = os.path.basename(scene_path).replace('_scene.json', '')
for idx, o in enumerate(S['objects']):
    lay = lname(o['layer']); CUR[0] = idx
    c = col(lay)
    if o['cls'] == 'cSpline' and o.get('points'):
        ROLE[0] = 'spline'; poly(o['name'], o['points'], False, c, (0, 1, 1, 1), 1.0); continue
    if o['cls'] == 'cAIQuad':
        ROLE[0] = 'aiquad'; poly(o['name'], o['quad'], True, c, LCOL['cAIQuad'], 0.3); continue
    if o['cls'] == 'cCheckPoint':
        ROLE[0] = 'gate'; poly(o['name'] + ' gate', o['gate'], True, c, LCOL['cCheckPoint'], 0.8)
    if 'pos' not in o: continue
    e = bpy.data.objects.new(o['name'], None)
    e.empty_display_type = 'ARROWS' if o['cls'] == 'cRaceStartPos' else 'CUBE'
    e.empty_display_size = 2
    e.location = g2b(o['pos'])
    q = o['quat']  # game (x,y,z,w)
    e.rotation_mode = 'QUATERNION'; e.rotation_quaternion = Quaternion((q[3], -q[0], -q[2], -q[1]))  # Y/Z swap is a mirror: negate axis
    e['lr2_class'] = o['cls']; e['lr2_parent'] = o['parent']; e['lr2_index'] = idx; e['lr2_role'] = 'obj'
    if o.get('model'): e['lr2_model'] = o['model']
    c.objects.link(e)
    mm = model_mesh(o['model']) if o.get('model') else None
    if mm is not None:
        mo = bpy.data.objects.new(o['name'] + '_model', mm); mo.parent = e; c.objects.link(mo)
        if o['cls'] == 'cSkyBox': mo.hide_viewport = mo.hide_render = True
        continue
    if o['cls'] in LCOL and o['cls'] not in ('cCheckPoint',):
        m = bpy.data.meshes.new(o['name']); bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=3 if o['cls'] != 'cGeneralStatic' else 2); bm.to_mesh(m); bm.free()
        m.materials.append(mat(o['cls'], LCOL[o['cls']]))
        b = bpy.data.objects.new(o['name'] + '_box', m); b.parent = e; c.objects.link(b)

bpy.ops.wm.save_as_mainfile(filepath=out_blend)

if png:
    cam = bpy.data.objects.new('Cam', bpy.data.cameras.new('Cam'))
    scn.collection.objects.link(cam); scn.camera = cam
    cam.data.type = 'ORTHO'; cam.data.ortho_scale = abs(org) * 2.1
    cam.location = (0, 0, 800); cam.rotation_euler = (0, 0, 0); cam.data.clip_end = 5000
    sun = bpy.data.objects.new('Sun', bpy.data.lights.new('Sun', 'SUN'))
    sun.rotation_euler = (math.radians(40), 0, math.radians(30)); scn.collection.objects.link(sun)
    scn.render.engine = 'BLENDER_EEVEE_NEXT' if 'BLENDER_EEVEE_NEXT' in [e.identifier for e in bpy.types.RenderSettings.bl_rna.properties['engine'].enum_items] else 'BLENDER_WORKBENCH'
    scn.render.resolution_x = scn.render.resolution_y = 1400
    scn.render.filepath = png
    bpy.ops.render.render(write_still=True)
    # second shot: perspective view from behind the first start grid, looking at the first checkpoint
    st = [o for o in S['objects'] if o['cls'] == 'cRaceStartPos']
    cp = [o for o in S['objects'] if o['cls'] == 'cCheckPoint' and 'pos' in o]
    if st:
        a = g2b(st[0]['pos']); b = g2b(cp[0]['pos']) if cp else Vector((0, 0, a.z))
        d = (b - a); d.z = 0; d.normalize()
        cam.data.type = 'PERSP'; cam.data.lens = 24
        cam.location = a - d * 25 + Vector((0, 0, 12))
        cam.rotation_mode = 'QUATERNION'; cam.rotation_quaternion = (a + d * 40 - cam.location).to_track_quat('-Z', 'Y')
        scn.render.resolution_x, scn.render.resolution_y = 1600, 900
        scn.render.filepath = png.replace('.png', '_persp.png'); bpy.ops.render.render(write_still=True)
