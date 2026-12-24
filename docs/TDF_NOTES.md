# LEGO Racers 2 terrain file `TERRDATA.TDF` - byte-level spec

Reverse-engineered from `lr2.exe` and checked numerically against all 9 shipped files
(`ADVENTURERS, ARCTIC/ROBS LOVE CHILD, CAR_CRAZE/TRACK01-05, LOM/OKSES_LOVECHILD, SANDY ISLAND`).
A generator written from this spec (`tdfgen.py`, not part of this repository) regenerates **all 9 files byte-identically** from their own
heights (see Validation). Reader for the heights: `tools/editor/tdf.py`.
Object = `cLegoTerrain`; `this` field names below are offsets into it.

## Functions
| addr | role |
|---|---|
| `FUN_004cc300` | **TDF loader** (reads the sections below in order, then calls `FUN_004c9fa0(buf)` which reads the tail) |
| `FUN_004cbf30` | **TDF writer** (editor side) |
| `FUN_004c84c0` | terrain init. If no TDF exists it *builds one from source art* (HeightMap.tga, Texture<i>.tga, Alpha<i>.tga, newholes.tga, ModData.hmd) via `FUN_004cbb80`(mod data) -> `FUN_004c9260`(normals) -> `FUN_004cbd10`(holes) -> `FUN_004c9370`(alpha stack -> 16 levels) -> `FUN_004c95b0`(patches, slots, order) -> `FUN_004ca6a0`(LODs) -> `FUN_004caeb0`(edge data) -> `FUN_004c9fa0(0)`(far-terrain cache) -> `FUN_004cbf30`(write). **tdfgen.py is a re-implementation of this chain.** |
| `FUN_004cab90/4cace0` | one LOD vertex filter / weighted average |
| `FUN_004cb100/4cae70` | edge-strip builder |
| `FUN_004c9fa0` | builds the 256 far-terrain ("Mip4 accel") vertex buffers; with a non-null arg it reads them from the TDF tail instead of computing them |
| `FUN_004ca850(ix,iy)` | patch record address: `rec_base + (32*ix + iy)*0x120` |
| `FUN_004cb680(x,y)` | patch containing vertex x,y: `((32*x/513)*32 + 32*y/513)*0x120` |
| `FUN_004eb530`, `FUN_004eab..` | patch renderer (uses nibbles, slots, LOD descriptors) |

Terrain constants (`this`): `0x134` = number of texture layers; `0x15c/0x160` = 513/513 (raster size); `0x1bc/0x1c0` = 32 =
**patches per side** (each patch spans 512/32 = 16 cells), `0x1c4` = 1024 patches; `0x1c8/0x1cc` = 17 (vertices per patch side, LOD0);
`0x138/0x140` = world units per vertex in X / Z (`xscale`, `zscale`); `0x13c` = world Y scale = `file_scale * hmul`
(`0x154` keeps `hmul`); `0x4aec` = 4 LODs; `0x1d4` = 4; `0x4ae8` = 3 edge levels; `0x1d8` = hole LOD code.

## Conventions
* Raster **[y, x]**: x = world X axis, y = world Z axis. `world X = (x-256)*xscale`, `world Z = (y-256)*zscale`,
  `world Y = h * scale * hmul` where `scale = 0.0155649` (the f32 constant at `0x5367e8`) and `h` is the u16 height.
* Patch index `p = ix*32 + iy` (ix along X, iy along Z). Patch `(ix,iy)` covers vertices `x = 16*ix..16*ix+16`, `y = 16*iy..16*iy+16`.
  Neighbouring patches duplicate their shared border row/column.
* Inside a patch the vertex array is row-major in *local y* then *local x*: `v[ly*n + lx]` (so `a.reshape(32,32,17,17,4)` in file
  order is `[ix][iy][ly][lx]`; the transposition in `tdf.py` is just this).
* `hmul`/`xscale`/`zscale` are **not in the TDF**, they come from the world definition but are baked into normals, record bounding boxes and the
  tail. Recovered values: Adventurers 0.5/2.0/2.0, Arctic 0.9/2/2, TRACK01,03,04,05 0.5/1.1/1.1, TRACK02 0.6/1.1/1.1, LOM 0.5/1.5/1.5,
  Sandy 0.85/2/2 (`tdfgen.estimate_world()` reads them back out of the patch records exactly). Pick the same values your world uses.

## File layout (total 4,067,360 bytes, all sections fixed size)
| offset | size | section |
|---|---|---|
| 0x000000 | 0x20 | header |
| 0x000020 | 2,367,488 | LOD0: 1024 patches x 17x17 x 8 B |
| 0x242020 | 663,552 | LOD1: 9x9 |
| 0x2e4020 | 204,800 | LOD2: 5x5 |
| 0x316020 | 73,728 | LOD3: 3x3 |
| 0x328020 | 139,264 | edge level 0: 1024 x 34 x 4 B |
| 0x34a020 | 73,728 | edge level 1: 1024 x 18 x 4 B |
| 0x35c020 | 40,960 | edge level 2: 1024 x 10 x 4 B |
| 0x366020 | 294,912 | 1024 patch records x 0x120 |
| 0x3ae020 | 4,096 | texture ordering (1024 x u32) |
| 0x3af020 | **204,800** | far-terrain vertex cache ("tail") = the previously unexplained bytes |
| 0x3e1020 | | end |
The loader sizes: LOD level k = `npatches * ny_k * nx_k * 8`; edge level = `(w/32>>k + h/32>>k + 2) * npatches * 4`
(only levels `1..lods-1` = 3 of them: LOD0..LOD2 each get one edge array; LOD3 none).

### Header (0x20)
`"TDF1"`, u32 **numLayers** (this+0x134; shipped files say 10,10,4x5,7,11 - the field the old notes called "version"; = number of
`TEXTURE<n>.MIP` ground layers), u32 513, u32 513, f32 scale (0.0155649 = `0x5367e8`; TRACK02 stores the 1-ulp-different
`f32(f32(c*hm)/hm)`; the generator just copies the template's value), u32 4 (LOD count), u32 4 (this+0x1d4), u32 3 (edge levels).

### Vertex (8 bytes = 4 x u16), identical format in all four LODs
| bytes | field |
|---|---|
| u16[0] | **height** h (0x1fff = zero level; the editor builds it as `round(box2x2(HeightMap.tga) * 7.1386) + 0x1fff`; ModData.hmd adds a signed delta) |
| u16[1] lo | **nx** signed byte = trunc(127 * normalised normal.x) |
| u16[1] hi | **ny** signed byte (always >= 0) |
| u16[2] lo | **nz** signed byte |
| u16[2] hi | **flags**: bit7 = hole (render), bit0 = hole (collision: `~b & 1` = solid). Holes set both (0x81) at LOD0; LOD1-3 keep bit7 only. **Bits 1-6 are uninitialised heap garbage** (never read; verified by xrefs, and ARCTIC has them all 0) |
| u16[3] | **layer weights**: 4 nibbles, nibble s (bits 4s..4s+3) = weight 0..15 of the patch's layer slot s. Only slots `< rec[0x11f]` are meaningful; nibbles of unused slots are garbage |

Normals (`FUN_004c9260`): with `f2 = f32(scale*hmul)`, central differences (neighbour index clamped at the raster border, so one-sided there):
`px = -(h[x+1]-h[x-1]) * f2 * 2*zscale`, `pz = -(h[y+1]-h[y-1]) * f2 * 2*xscale`, `py = 4*xscale*zscale`; normalise (x87 float10), x127, truncate.
Only LOD0 normals are computed from heights; LOD1-3 are *filtered* (below).

### LOD1..3 = filtered, not subsampled (exact)
Per patch, level k+1 from level k (n -> m=(n-1)/2+1), `FUN_004cab90` + `FUN_004cace0`: output (i,j) averages the 3x3 source
neighbourhood around source (2i,2j) with weights `[1 2 1; 2 4 2; 1 2 1]`, restricted to source samples inside the **same patch**, and:
a patch-border output vertex only uses neighbours on its own border line (1-D `[1 2 1]`), a patch-corner output copies the source vertex.
The weighted sum is divided by the sum of the used weights with C integer division (truncation toward zero). Channels are averaged
independently: h as u16, nx/ny/nz as **signed** bytes, each nibble separately. Flags byte: bit7 of the centre sample, low bits unfilled (garbage).
LOD2 is made from LOD1, LOD3 from LOD2 (chain). Verified bit-exact for h,nx,ny,nz,nibbles,bit7 on all files/levels.

### Edge mip data (3 levels, one array per LOD0/1/2)
Used for crack-hiding between patches of different LOD. For level k (n = 17/9/5 per side, `w=h=n`) each patch owns **2(w+h) u16** (= 4(w+h) bytes):
```
E[0      .. h)      = H_k[row i][col w-1]          right edge column heights (i=0..h-1)
E[h      .. h+w)    = H_k[row h-1][col j]          last row heights
E[w+h    .. w+2h)   = next level's right column, upsampled to h samples:
                      even i: v = H_{k+1}[i/2][m-1], +1 if i!=0 and i+2<h ; odd i: (H[i/2]+H[(i+1)/2])/2 + 1
E[w+2h   .. 2w+2h)  = same for the last row of level k+1
```
(All values u16 heights; the +1 is a deliberate "skirt" bias.) Edge arrays are stored patch after patch (`stride = 4(w+h)` bytes: 136, 72, 40).

### Patch record, 0x120 bytes (1024 of them, index p)
| off | size | field |
|---|---|---|
| 0x00 | 3 f32 | box centre (world x, y, z) = vertex (x0+8, y0+8) with h = (min+max)//2 |
| 0x0c | s16,s16 | **x0 = 16*ix, y0 = 16*iy** (vertex origin of the patch) |
| 0x10,0x20 | 3 f32 each | corner (x0,y0) at h_min / h_max |
| 0x30,0x40 | | corner (x0+16,y0) min / max |
| 0x50,0x60 | | corner (x0,y0+16) min / max |
| 0x70,0x80 | | corner (x0+16,y0+16) min / max |
| 0x1c,0x2c..0x8c | f32 | 4th component of those 8 corners: 1.0 or **heap garbage** (never read; the culler uses xyz only) |
| 0x90+0x20k | LOD descriptor k = 0..3 | see below |
| 0x118..0x11b | 4 x s8 | **layer ids of slots 0..3** (-1 = unused). ascending layer id |
| 0x11c | s8 | runtime: LOD currently chosen by the renderer (garbage in file) |
| 0x11d | | garbage |
| 0x11e | u8 | bit0 = "same layer set as the previous patch in the draw order" (0 for the first); bits1-7 = **max LOD index** (7 normally = `0x0e`; patches containing a hole use `this+0x1d8` = 2 -> `0x04`; any value `&0xfe != 0x0e` also puts the patch in the occlusion system's "invisible grid" list) |
| 0x11f | u8 | number of used layer slots 1..4 |
| 0x100..0x117 | | garbage (zero in Adventurers); not read |

min/max are over the patch's 17x17 raw u16 heights; floats are `f32(f32(x-256)*xscale)`, `f32(f32(h)*f32(scale*hmul))`, `f32(f32(y-256)*zscale)`.

LOD descriptor k at `0x90+0x20k` (stored as file offsets relative to the section start; the loader adds the section's runtime base):
| +off | field |
|---|---|
| +0x00 u32 | data offset in LOD k section = `p * n*n * 8` (n = 17,9,5,3) |
| +0x04,+0x06 s16 | width n, height n |
| +0x08 u32 | edge array offset = `p * 4(w+h)` (0 for LOD3) |
| +0x0c s16 | `(-this + nbX)>>1` : u16-index delta from this patch's edge array to the (ix-1,iy) neighbour's, or -1 if ix==0 |
| +0x0e s16 | `(2h - this + nbY)>>1` for the (ix,iy-1) neighbour (e.g. -51 for n=17), -1 if iy==0 |
| +0x10 s16 | 0 (offset of "right column" strip in the edge array) |
| +0x12 s16 | h (offset of "last row" strip) |
| +0x14 s16 | `(2(w+h) - this + nbX)>>1` (neighbour ix-1), -1 if ix==0 |
| +0x16 s16 | `(2(w+2h) - this + nbY)>>1` (neighbour iy-1), -1 if iy==0 |
| +0x18 s16 | w+h (offset of next-level right column strip) |
| +0x1a s16 | w+2h (offset of next-level last row strip) |
| +0x1c u32 | 0 for LOD0-2 (for LOD3 this word is rec 0x10c = garbage); LOD3's +0x08..+0x1b are all 0 |
where `this`/`nb*` are the edge-array byte offsets of patch p and its neighbour. All of it is a pure function of (p, n) and is generated, not copied.

### Texture ordering (4096 B)
1024 u32 = **record byte offsets** (`idx*0x120`) in draw order. Patches are grouped so that patches with identical `rec[0x118..0x11b]`
are adjacent (saves texture switches). Algorithm (`FUN_004c95b0` tail): `order=[0..1023]`; for i=1..1023: look for the first j>=i with
the same slot ids as `order[i-1]`; if found and j!=i swap `order[i]`<->`order[j]`. Then `rec[order[i]][0x11e] bit0 = (slots equal to previous)`.

### Tail: far-terrain vertex cache (204,800 B)  <- the "unexplained" bytes
256 blocks (`b = bx*16 + by`, each covers 2x2 patches = 32x32 cells), each **25 vertices** (`xi*5 + yi`, xi,yi = 0..4) of 32 bytes:
`pos f32[3], normal f32[3], uv f32[2]`. Vertex = the 5x5 grid of the **LOD3** (3x3 per patch, spacing 8 cells) samples of the block
(x = 32*bx + 8*xi, y = 32*by + 8*yi): pos = `(f32(x-256)*xscale, f32(h)*f32(scale*hmul), f32(y-256)*zscale)`,
normal = `normalize_x87( f32(nx,ny,nz as signed bytes) * 127.0 )`, uv = `(x/513, y/513)`. The loader reads these directly into the blocks'
vertex buffers, so they have to be right (they are what is drawn for distant terrain). Bit-exact incl. the float10 normalisation.

## Ground textures (per-vertex layer weights)
* The terrain has `numLayers` ground textures `TEXTURE1.MIP .. TEXTURE<numLayers>.MIP` in the terrain folder (layer id l -> `TEXTURE<l+1>`; the
  editor source was `Texture<i>.tga` + `Alpha<i>.tga` (paletted alpha, 16 levels)). The TDF only stores weights, not images.
* Source -> data (`FUN_004c9370`): layers are composited as an "over" stack, higher id on top: `a_i = alpha_i`, `w_i = a_i * prod_{j>i}(1-a_j)`; stored level =
  trunc(15*w_i). So per vertex the stored levels are a partition of ~15 (shipped data: sums 14/15 mostly; <15 only because of truncation or dropped layers).
* Slot assignment (`FUN_004c95b0`): for each patch, a layer is *present* if any vertex of the patch's 17x17 box has level >= 2. Present layers, in
  ascending id, fill slots 0..3 (more than 4 -> game only warns "Too many layers in grid box" and keeps the first 4). `rec[0x118+s] = id`,
  `rec[0x11f] = count`, vertex nibble s = level of that layer at the vertex (`u16[3]` bits 4s..4s+3). A layer absent from a patch has weight 0 there even if it is 1 on a shared border vertex.
* Rendering (`FUN_004eb530`, table at 0x54b07c): multi-pass per patch group, pass s draws texture `TEXTURE(id_s+1)` modulated by grey = nibble_s*16
  (alpha = nibble<<28 on the fixed-function path); passes after the first are blended in. => nibbles are per-slot blend weights; keep them summing to 15.
* **Per-cell texture map**: not a native concept; `tdfgen.tex_map_to_layer_w(tex_map[512,512], nlayers)` converts a per-cell id map to
  vertex weights (each vertex mixes the up-to-4 cells meeting at it, largest-remainder rounding so the sum is exactly 15; `soft_blend=False` gives hard edges).
  `build(..., tex_map=..., nlayers=N)` does that and fills slots/nibbles/order/flags consistently.
* `TERRAINMIPPED.MIP` (512x512, 8-bit palettised, 10 mips; same container as other MIPs) is a baked top-down **colour map of the whole terrain**; the tail's uv
  `(x/513,y/513)` and the block material point at it (distant terrain). If you change the ground paint you should bake a new one:
  `tdfgen.bake_terrainmipped(layer_w, folder, template_mip)` (flat average layer colours; not verified in-game). `TERRAIN LAYERS.MIP`
  (513x513, grey ramp i*30) is only the editor's debug image of layers-per-patch (written by `FUN_004c95b0`) - not needed.
* `OCCLUSION DATA` (394,242 B, header `03 00 00 00 | 0x20 | 0x20`) is a separate precomputed visibility file loaded by `FUN_004d2cb0`
  (`FUN_004d5f30`); it is height dependent. If it fails to load the function returns early (occlusion off). Recommend **not shipping the template's
  OCCLUSION DATA with a new heightmap** (stale visibility would cull wrongly). Not generated here.

## Uninitialised ("junk") bytes
The editor allocates with a non-zeroing allocator and never writes these, so the shipped files carry heap leftovers. All are provably unread, and
`tdfgen.build(junk='zero')` writes clean values: vertex flag bits 1-6 (LOD0) / bits 0-6 (LOD1-3); nibbles of unused slots; the 4th float of each of the 8 box corners
(1.0 or garbage); rec 0x100..0x117, 0x11c, 0x11d. Junk volume per original file: 16 KB (ARCTIC) .. 480 KB. `strip_junk()` zeroes them in an original for comparisons.

## Validation
For each of the 9 originals: `decode_sources()` -> heights, hole mask, per-layer weights -> `build()` with the template = the original:
* `junk='template'` (copy the garbage back): **9/9 byte-identical** (all sections: header, LOD0-3, edge0-2, records, order, tail).
* `junk='zero'`: **9/9 identical to `strip_junk(original)`** - the only differences to the originals are the junk bytes listed above.
Synthetic test (hills + height-banded texture map on the Sandy template, plus Adventurers/Arctic/TRACK01/LOM templates): parses back and passes independent
checks (LOD0 heights equal input, stored normals vs float64 finite differences < 0.02, LOD chain re-derivable, patch boxes, order a permutation with correct "same" bit,
edge arrays, tail, `build(decode_sources(out)) == out`).
