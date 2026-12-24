# LR2 liquids and kill boxes

`cWaterSheet` (water / lava surfaces) and `cKillBox` (respawn zones). All offsets are record-body offsets, f32/u32 little endian.

```

cWaterSheet  (body 468 = 0x1d4 bytes, class descriptor FUN_004f8270, ctor FUN_004f6f70, object size 0x3a8)
  +0x00 u32 flags (layer<<5)   +0x04 name[24]   +0x1c parent[24] ('')
  +0x34 char[128] surface texture path (".tga" name; the loader reads the .MIP)
  +0xb4 char[128] reflection / environment texture path ('' = none -> sheet is plain opaque-ish, alpha scale forced to 1)
  +0x134 f32[3] centre position   +0x140 f32[4] quat xyzw   (NOT at +0x34 like placeables!)
  +0x150 u32 gx, +0x154 u32 gz : mesh resolution exponents, cells = 1<<(n+3) (n=1 -> 16x16, n=2 -> 32x32 quads)
  +0x158 f32 sizeX, +0x15c f32 sizeZ   (local X/Z extent, centred on pos; surface is the local y=0 plane)
  +0x160 f32 tileU, +0x164 f32 tileV   (texture repeats across the whole sheet)
  +0x168 f32 drop strength   +0x16c u32 frames between random ripple drops (0 = none)   +0x170 f32 damping (0.99..0.999)
  +0x184 f32[3] vertex colour R,G,B (0..1, x255)    +0x194 f32[3] second colour (not read by the sheet code)
  +0x1b8 f32 translucency threshold: >= 0.01 -> alpha-sorted pass (water), < 0.01 -> opaque pass (lava)
  +0x1cc f32 opacity scale of the fresnel-ish alpha ramp (only with a reflection texture; < 0.05 disables reflection)
  +0x1d0 f32 wave propagation constant (0.05..0.4)
  other words (+0x1b4 57.6, +0x1bc.., +0x1c4 1.0) are editor leftovers, not read by the runtime.
  The sheet is a purely VISUAL ripple simulation (height field + normals -> vertex alpha); it has no physics.

cKillBox  (body 76 = 0x4c bytes, ctor 0x4b6ea0 -> object 0x84)
  +0x34 f32[3] centre xyz, +0x40 f32[3] FULL size xyz (half-extent = size/2).  Axis aligned, no rotation.
  Registered in the global 'KillSphereSupervisor' (64 box slots, 64 sphere slots, extra boxes are silently ignored).
  Per car per frame: if the car-centre point is strictly inside any box -> car reset (vfunc +0x60 of the car's AI follower).
```
