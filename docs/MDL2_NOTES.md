# LEGO Racers 2 (PC) MDL2 / .MD2 format

Little-endian. Reverse-engineered from lr2.exe and checked against all 1021 .MD2 files in the extract
(1003 MDL2, 4 MDL1, 14 MDL0): every file parses with zero leftover and zero overrun bytes, and all 1003 MDL2 files
re-serialise byte-identical. Reader / writer: `tools/editor/mdl2.py`.

## Loader functions (lr2.exe)
- `FUN_004a7d40` outer loader: allocates the 0x48-byte model object (magic 'MDL2' at +0), calls the body loader,
  then loops over trailing chunks `{u32 tag; u32 size; data}` until tag==0 or EOF:
  `SHA0` (-> FUN_004c6e80), `SKN0` (skin/skeleton, -> FUN_004e7f10), `COLD` (collision, -> FUN_004a80c0, only if param_2==1),
  anything else skipped by size (FUN_004a22e0 = skip, FUN_004a2290 = fread, FUN_004a4190 = alloc).
- `FUN_004a8140` body loader (header, textures, materials, GEO chunk, per-mesh reads). `FUN_004a8ec0`/`FUN_004a8e70` are tiny ctors for the 0x14-byte group and 0x3c-byte mesh structs.
- `FUN_004a9710/9810/9830` register textures/materials with the renderer; `FUN_004be020` = index-buffer fill (fread count*2 bytes).
- Versions: 'MDL0' < 'MDL1' < 'MDL2' compared as u32. Differences below.

## File layout (MDL2)
| off | size | field |
|---|---|---|
| 0x00 | 4 | 'MDL2' |
| 0x04 | 4 | `chunk_off` = (offset of first chunk after the header, i.e. 'P2G0' or 'GEO1') - 8. Read and ignored by the loader (MDL1+) |
| 0x08 | 12 | center xyz (floats; not always the bbox centre) |
| 0x14 | 4 | radius (float; median = half bbox diagonal) |
| 0x18 | 4 | flags (0/1 seen; meaning unknown; stored in obj+0x24) |
| 0x1c | 4 | has_bounds. If nonzero: 0x20: bbox min xyz, 0x2c: bbox max xyz, 0x38: 3 floats (usually 0), 0x44: 4 bytes (usually 0x80000000). Loader derives 8 box corners from them |
| 0x48 | 64 | 4x4 float matrix (always zero in the shipped files) |
| 0x88 | 4 | ntex |
| 0x8c | ntex*0x108 | texture entries: `char name[0x100]` (NUL padded, e.g. `GAME DATA\SANDY ISLAND\TEXTURES\BRICKTILE_WHITE.TGA`), u32 kind (0 normal, rare 1/3/4/9), u32 ref (a unique id; loader compares it to own index) |
| .. | 4 | nmat |
| .. | nmat*0x58 | material: 3x (r,g,b,pad) floats = ambient, diffuse, specular (e.g. 0.38/0.94/0.66 grey); rest zero except float[16]=38.4/48.0 (shininess-ish) in many |
| .. | 4 | optional 'P2G0' (u32 size, blob): PS2 geometry ("OBB_FILE_PS2" header), 925 files. PC loader skips it (renderer hook +0x15c returns 0), so ignore it |
| .. | 4+4 | 'GEO1' (MDL1+; MDL0 has none, behaves as GEO0), u32 size = bytes to the end of the GEO data |
| .. | 4 | ngroups |

Group (GEO1, 0x14 bytes): u32 kind (1 = full detail, 2 = lower LOD; loader also searches for kind 3 for a collision/"lowest" pointer, never seen), float lod_dist (switch distance, ~0.1..2x radius), u32 nmesh, u32 has_extra (if nonzero, nmesh*3 floats follow immediately; never seen), u32 runtime pointer (garbage). GEO0 (MDL0) groups are just `u32 nmesh`.
Example: TOWN_HOUSE01 = group kind1 (10 meshes, one per texture) + group kind2 (4 meshes, uses packed atlas texture).

Mesh (per mesh, sequential):
1. **Mesh record, 0x3c bytes**: u16 primcount (triangles for trilist), u16 vertex count, +4..0x17 runtime junk (pointers; +0x14 is 1), u16 @0x18 nlayers (1..4), 0x1a/0x1b flags (0x1b = number of UV sets, 1 normally, 2 for 40-byte verts), then 4 layer slots of 8 bytes from 0x1c: `i32 material_index (into material table), u16 texture_index (into texture table; 0xffff unused), u8 flags (&0xf = blend/uv set, 0xf = unused), u8 (0 or 3)`. Unused layers = `ff ff ff ff ff ff 0f 03`. Mesh texture = layer0.texture.
2. **Vertex header, 0x28 bytes** (10 u32): [0] pos offset 0, [1] normal offset 12, [2] runtime ptr, [3] UV offset (24, or 28 when the vertex has a colour), [4] stride, [5] u16 nUV sets (+0x14), [6] u16 @0x18 format flags (0x0b for 32/40 byte verts, 0x0f for 36), u16 @0x1a vertex count, [7..9] runtime junk.
3. **Vertex data**, count*stride bytes. Stride 32: pos xyz, normal xyz, uv. Stride 36: pos, normal, u32 colour (BGRA, at 24), uv at 28. Stride 40: pos, normal, uv0 @24, uv1 @32.
4. **Index header, 12 bytes**: u32 (1), u32 primitive type, u32 index count. Types: 0 trilist (primcount = n/3, the only type in MDL2 files), 1/2 strip/fan (n-2), 3 (n/2), 4 (n-1), 5 points. Then `count` u16 indices.
   MDL0 has only `u32 primtype` and derives count from the mesh record primcount.

Winding: (a,b,c) is counter-clockwise relative to the stored normals (26113 vs 84 faces agree), Y is up; exports to OBJ unchanged. D3D UV origin is top-left, so OBJ export flips V.

MDL1 differs: no material 0x58 (0x1c bytes, layout unknown/ignored here). MDL0: no chunk_off, no flags/bounds/matrix, no GEO tag/size.
Trailing chunks: `COLD` (collision, always present), `SKN0`, `SHA0` (19 / 11 files) kept opaque, then u32 0 terminator.

## Writer (`write_static`)
Emits MDL2, bbox bounds, zero matrix, textures (kind 0, ref = own index), materials, one GEO1 group (kind 1), meshes with a single layer, 32-byte vertices, trilist, terminator, no COLD/P2G0 (append a COLD chunk before the terminator for collision).
Guessed or not-verified-by-game fields: flags=0; center=centroid; radius=half bbox diagonal; lod_dist=1.2*radius (no meaning confirmed); bounds_extra/tail = 0; runtime junk in the mesh record and vertex header (pointers) = 0; vertex-header [6]=0x0b|count<<16 and [7]=0x3f800001 copied from originals; `chunk_off` = header length-8 (confirmed against all files). Output round-trips through parse() (862/862 single-group 32-byte-vertex files). A missing (or size-0) COLD chunk means no collision.

## MIP textures (`mip.py`)
0x26 byte header: byte1/2 type flags, u16 width @0x0c, u16 height @0x0e, u16 bpp @0x10 (8, 24 or 32), 'AIF1' @0x12, u32 mip count @0x16. bpp 8: 256*4 palette (B,G,R,A) at 0x26, then mip chain of indices; bpp 24/32: raw BGR(A) mip chain. Levels halve down to 1; exact file-size match for all 3504 files. Model texture names say .TGA, files are the .MIP of the same name.

## COLD (collision) chunk
Loader `FUN_004a80c0` reads the whole chunk into a buffer (`model+0x40`, size `model+0x44`) and calls `FUN_004b97f0 -> FUN_004f4cc0 -> FUN_004fa8f0`, which only checks `u32 == 0x82` and then rebases pointers in place (the chunk is a memory dump of the physics class: pointer fields are runtime junk, only their non-zero-ness / the stored vertex base matter). Size 0 = no collision (227 originals: animated/decorative). A bad version makes the loader fail and call a "Regenerate Collision" hook that is a `ret` stub in the PC exe, so the result is also no collision. The layout below parses all 1021 originals with zero leftover bytes.

### Layout (all little-endian)
| off | size | field |
|---|---|---|
| 0x00 | 4 | version 0x82 |
| 0x04 | 4 | non-zero = triangle-mesh block present (runtime pointer; file value junk) |
| 0x08 | 4 | non-zero = extra 0x14 block (never used; must be 0) |
| 0x0c,0x10 | 8 | runtime pointers (ignored, write 0) |
| 0x14 | 4 | nsph: number of spheres |
| 0x18 | 4 | nbox: number of boxes |
| 0x1c | 4 | f32 radius = sqrt(sum_axes max(|bmin|,|bmax|)^2) (verified on all) |
| 0x20 / 0x2c | 12+12 | f32 bmin / bmax = union of the AABBs of all primitives (mesh: vertex bbox; box: oriented-box AABB; sphere c+-r) |
| 0x38..0x4f | 24 | zeros. 0x38..0x4b is a child-node header (`FUN_004fa790`: child count at 0x48): never non-zero in any original, so no hierarchy; 0x4c runtime |

Then, in this order (loader `FUN_004fa930`):
1. **Mesh block** (only if 0x04 != 0), 0x100 bytes `P`:
   `+0 ptr(stream) +4 u32 nstream (u16 count) +8 ptr(tris) +0xc ptr(verts) +0x10 u32 nverts +0x14 u32 ntris +0x18 f32[3] centre +0x24 f32[3] half`
   (centre/half = vertex bbox; half min 0.001). Everything else in `P` is recomputed by `FUN_00508ee0` at load (`+0x90` children per node = 1<<ndims, `+0x94` axis mask x=4,y=2,z=1, `+0x98` ndims, `+0x9c/+0xa8` min/max, corner tables) or runtime junk; write zeros there. An axis is split only if `max_half/half < 6.0`; so flat models get a quadtree (2 axes) or binary tree.
2. nsph x **sphere** 0x14: `f32 x,y,z, r, r*r`.
3. nbox x **box** 0x3c: `f32 centre[3], rot[9] (row-major, orthonormal, identity in 99.9% of originals), halfsize[3]`. All in model space.
4. If mesh: **stream** `nstream` x u16 (padded to an even count), then ntris x **triangle** 28 bytes `u32 p0,p1,p2 (= vertbase + 24*index, vertbase = the +0xc value) ; f32 nx,ny,nz,d` (plane n.p=d, n = normalize(cross(b-a,c-a)), same winding as render), then nverts x **vertex** 24 bytes `f32 pos[3], normal[3]` (mean of the unit face normals of incident triangles; exact in the cases checked).
   Pointers in the file only need to be self-consistent: tris base = stream base + 2*nstream, verts base = tris base + 28*ntris (the loader rebases `(p - oldvertbase)/24`).

**Stream = loose octree** (quadtree/bintree when axes are skipped) over centre/half. Node at u16 index p: `u16 mask` (bit i = child i present; 0 = leaf), then `u16 size` = 1 + popcount(mask) for nodes; leaf = `[0, n, tri indices...]`. Node: `[mask, size, off_1..off_{k-1}]` where child 0 (first present) follows directly at `p+size` and the other present children are at `p + off_j` (offsets relative to the node start). Child i: bit0 -> axis0 (+ half), bit1 -> axis1, bit2 -> axis2 where the axes are the used ones in x,y,z order (sign set = positive half). Cell children halve the half-size. Leaves list exactly the triangles overlapping the cell (triangle/box SAT with a ~0.005 margin). Default builder parameters: leaf if <= 7 triangles or depth 5 (root 0); a few originals use other parameters (3/3, 19/3...), the game does not care. Max 65535 triangles.

### Relation to the render mesh
Mesh COLD = the full-detail render geometry of the first kind-1 GEO group: same triangle order (concatenating its meshes), same winding, vertices = render positions welded by position in first-use order (190/190 files: all collision vertices are render positions; 182/190 identical triangle count; the rest have duplicated/extra triangles). 548 single-box files have the box == render bbox (535 within 2%); trees/palms use hand made boxes (PALMTREE: oriented trunk boxes, PLAINS_TREE: trunk+canopy box), small things use 1-4 spheres or boxes. Mesh and primitives can be combined (IGLOO_MID). Distribution: 190 mesh, ~590 boxes only, a dozen sphere files, 227 empty.

### Surface ids, trigger, physics
* **No surface id inside COLD.** The material comes from the world record: `cGeneralStatic` body `+0x58` (u32) is an index into the world's `cSurfaceManager` record (64 entries; names at body+0x534, 24 bytes each, e.g. 2 Brick wall, 7 trees\wood, 8 rock wall, 10 foliage, 14 Wood\plastic modles, 63 magnatrack; entry table at body+0x34, 20 bytes each = `f32 grip(1.0), f32 0, 0, 0, u32 type`). Evidence: PLAINS_TREE_NEW=7, FOREST_CLUMP=10, RES_FOOTBRIDGE=14, HUT_3=2 in the original WRLs.
* **Trigger.** There is no collision flag in the record. `cGeneralStatic` (class factory FUN_004a3e60, ctor FUN_004a3cd0, init vtable[4] = FUN_004a3de0) calls `FUN_004a9880` which loads the model with `FUN_004a7d40(name, param_2=1, ..)`, so COLD is always read for statics (the world-model preload at FUN_004a7d40 callers also passes 1; param_2=0 is used by other loaders). `FUN_004a2f10` then builds the collidable `FUN_004b9810(model+0x40, body)`, which returns 0 (no collision) when the chunk is absent/empty. Record flags (0x2, 0x2002, 0x200002, 0x4000002...) do not correlate with collision (both empty and non-empty COLD models appear under every flag value). The record `+0x50,+0x54` floats (0.8, 0.8; 10.0, 2.0 on 11 Mars plants) are copied into the object but are not collision gates. So: **a static collides iff its model file has a non-empty COLD chunk.** So only the model needs COLD, and `+0x58` should be set to a sensible surface.
* **magnatrack / reverse gravity.** Car Craze loop pieces (olitim_interior_loopde, olitim2_interior_loopde, cc_bondtube_cylinder, cc_stus_trackobject, one cc_ramp_wide_curved) have record `+0x58 = 63`; surface entry 63 has u32 type = 100 (all other surfaces: type 0..14). Wheel contact code (`FUN_0044b3d0`) reads the hit object's surface entry (`FUN_004a6440 -> cSurfaceManager vfunc +0x50 = &table[idx]`), copies it into the wheel contact record when the wheel's current priority (word @+0xf4) <= entry type (type 100 wins), and on type == 100 sets the wheel counter +0x2ac = 5 frames. `FUN_00442f20` (per car, flag +0xd8 bit 4 set by `FUN_0044cbe0` when the contact type is 100) replaces gravity by (-gravity along the average of the wheel contact normals `wheel+0x240` of wheels still in contact, falling back to the stored normal), blended with normal gravity by the factor at car+0xfc. The contact normal is the COLD triangle plane, so the loop meshes have all face planes pointing to the drive side (inward: 97-100% of triangles face the bbox centre in the three loop models). Custom magna road piece = mesh COLD with inward-facing planes + `cGeneralStatic +0x58 = 63` + a world that has the cSurfaceManager entry 63 with type 100 (copy of CARCRAZE). For another world, write entry (1.0,0,0,0,u32 100) at body+0x34+20*idx and use that idx.

### Generating COLD
A COLD chunk generator is not part of this repository. What a working one did: full triangles + octree for terrain-like meshes, rocks and
bridges; one AABB box for boxes, fences and barrels; stacked trunk boxes for trees (foliage cards excluded); one pole box for posts and
lamps; no chunk for bushes. Rebuilding the 190 original mesh COLDs from their own render meshes this way gave identical bounds + radius for 186/190.
