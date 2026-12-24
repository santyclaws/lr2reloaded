# LEGO Racers 2 world / track format notes

## Game archive (GAMEDATA.GTC): solved
- `FileList.Inf`: entries of 0x88 bytes = `name[0x80]`, `u32 voffset`, `u32 size`. The files sit in a 286 MB virtual space.
- `Compress.Inf`: one 20-byte entry per 0x20000-byte block of virtual space: `u32 gtc_offset, u32 packed_len, u32 read_len, u32 ?, u32 ?`.
  - If `read_len >= 0x20000`, the block is stored raw.
  - Otherwise the packed stream is the last `packed_len` bytes of the `read_len` read.
- The compression is an LZ77 variant (lr2.exe `FUN_004e7bb0`):
  - Flags come in 32-bit little-endian words, read least significant bit first. 0 = literal.
  - `10` = short match: 8-bit back offset, length 2 to 5.
  - `11` = long match: 13- or 14-bit offset; the length is 3 to 9, 7-bit, or 16-bit. A length code of 1 means end of stream.
- `gtcx.c` unpacks all 5767 files in about 1 s, with every block decompressing to the exact size.

## Worlds (`GAME DATA/SAVED WORLDS/*.WRL`): solved structure, round-trips byte-exact
- File header: `"RC2W"`, `u32 version (11)`, then records until the end of the file.
- Each record: `"OBMG"`, `class[0x1c]`, `u32 size`, then `size` bytes of body.
- Body layout:
  - `+0x00 u32 flags`; the layer is `(flags>>5)&0xff`. Layer names are in `cLayerManager`, 0x18 bytes each from +0x58.
  - `+0x04 name[0x18]`, `+0x1c parent/owner name[0x18]` (e.g. "AI Supervisor Track 1").
  - Placeable objects: `+0x34 pos xyz`, `+0x40 quat xyzw`, then class data.
- Class data decoded so far:
  - `cGeneralStatic` / `cGeneralMobile`: model path at +0x5c.
  - `cSpline`: +0x38 point count; points at +0x44, 0x20 bytes each (pos, up vector, u32 2000, u32 0).
  - `cAIQuad`: 4 corners at +0x34.
  - `cAISection`: lane points with direction and widths.
  - `cCheckPoint`: model path at +0x5c, gate quad at +0x108.
  - `cRaceStartPos`: pos + quat.
  - `cLegoTerrain`: terrain folder path at +0x5c; patch parameters follow it.
- Tracks are layers: Track 1 to 4, Battle, Bonus, Foyer and so on. A world holds all of its tracks.
- Loader: `FUN_0049af00`-ish; it calls the class factory `FUN_004bd1b0(class, size, body)`.

## Terrain (`EDITOR GEN/TERRAIN/<island>/TERRDATA.TDF`): heights solved
- Header: `"TDF1"`, `u32 11`, `u32 w=513`, `u32 h=513`, `f32 scale`, `u32 lods=4`, `u32 4`, `u32 3`.
- LOD0 is 32x32 patches of 17x17 vertices, 8 bytes each. Patch storage is transposed. The first u16 is the height; the other three are probably a packed normal and texture blend.
- To world coordinates:
  - height `y = u16 * scale * 0.85 + cLegoTerrain.y`;
  - grid row = world X, column = world Z, 2 units apart, centred on index 256.
- Then come LOD1 to LOD3, edge-mip data, a 0x120-byte record per patch, and a texture order table: see `docs/TDF_NOTES.md`.
- The game also contains a TDF writer (`FUN_004cbf30`), left over from the dev editor.

## Models (.MD2)
- Not Quake MD2. Fully decoded: see `docs/MDL2_NOTES.md`; reader, OBJ exporter and writer in `mdl2.py`.

## Workflow
You need your own copy of the game. Python 3 with numpy, and Blender.

1. Unpack the archive: `gcc -O2 -o gtcx gtcx.c`, then `./gtcx "<game folder>/game data" extracted` (the folder that holds `GAMEDATA.GTC`,
   `FileList.Inf` and `Compress.Inf`). On Linux / WSL / MSYS2.
2. Export a world for Blender: `mkdir -p out`, then `python3 export_scene.py "extracted/GAME DATA/SAVED WORLDS/<WORLD>.WRL" extracted out/<WORLD>`
3. Optional, real models instead of boxes: `python3 models_cache.py extracted out mcache` (set `LR2_MODELS` to `mcache` if it is not next to `out`).
4. Import: `blender -b --factory-startup -P lr2_blender_import.py -- out/<WORLD>_scene.json <WORLD>.blend`
5. Edit in Blender. Layers are collections; objects remember which record they came from.
6. Export: `blender -b <WORLD>.blend -P lr2_blender_export.py -- "<original>.WRL" "<game folder>/mods/GAME DATA/SAVED WORLDS/<WORLD>.WRL"`
   Untouched records stay byte-identical. The mod loads files under `mods\` instead of the ones in the archive.

Online, every player needs the same `mods\` files: the race runs on every PC separately and drifts apart if the world differs.
