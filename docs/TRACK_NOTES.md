# LEGO Racers 2 - track driving data in .WRL worlds

Sources: constructors / post-load / race code in lr2.exe (decomp.c, a few extra functions decompiled on demand) plus
numeric checks over all 5 worlds (CARCRAZE, SANDY, ARCTIC, DINO, MARS = 25 AI tracks, 259 checkpoints, 273 start slots).
All offsets are body offsets (record body starts after 'OBMG'+class+size); `f32`/`u32` little endian.
Common header: +0 u32 flags (layer = bits 5..12), +4 name[0x18], +0x1c parent[0x18].
Objects have a header delta: engine object offset = body offset + 0x28 for AI classes, body - 0x24 for cCheckPoint
(only matters when reading the decompilation).

Coordinate conventions used below: up = +Y, forward vector f, lateral s = cross(up, f) = (f.z, 0, -f.x).

## How the pieces link
* **By parent name + same layer.** cAIQuad/cAISection have parent `AI Supervisor Track N`; cCheckPoint has parent
  `CP Supervisor Track N`. The constructor/post-load looks the supervisor up by name *restricted to the child's own layer*
  (layer mask built from the child's flags), so child and supervisor must share the layer. The supervisor must come
  EARLIER in the file than its children (true for all 4369 children in all worlds).
* Race code finds supervisors by name: `AI Supervisor Track %d`, `CP Supervisor Track %d` (global name lookup), also
  `AI Supervisor Bonus/Battle/Foyer/Explore` for other modes. Start slots by name `Track %d Pos %d` (also `Battle Pos %d`,
  `Bonus Start`, `Guard Pos %i`). N is the track number used by the game (Track 5 = boss), not the layer index.
* **Sections register into the supervisor by their numeric id** (`supervisor.table[id] = section`; ids 1..N,
  table = 256 slots => max ~250 sections). Neighbours are referenced by those ids (0 = none). File order is irrelevant.
* **Checkpoints register by their number** (body+0xdc) into the CP supervisor table `[number]`; numbers must be exactly
  1..count with no gaps (all worlds satisfy this; table holds <= 49). File order is irrelevant but is 1..n in every world.
* Which layers are loaded for a race is NOT done via the layer name: cLayerManager (body+0x2f8, ten 256-bit masks of 0x20 bytes,
  names at body+0x438 stride 0x18: "Static","Track 1".."Track 5","Battle","Bonus","Explore","Foyer", order differs per world)
  selects the layer set for a group; the game loads the group named `Track %d`. If you move a track into a *new* layer, add that
  layer bit to the group mask. Replacing records inside existing layers needs nothing.
* AI classes live in a separate "Track N AI" layer in CARCRAZE/ARCTIC/MARS; in SANDY/DINO they live in the track layer itself.

## cAISupervisor (body 68 bytes = 0x44)
`+0x34 u32 a, +0x38 u32 b, +0x3c u32 c, +0x40 u32 d`. Observed: a=1 (SANDY Track 2: 29), b = number of quads (largest
quad id), c = 1, d = number of sections (largest section id). Engine copies them to obj (d -> section count slot, b/c/a ->
+0x460/+0x45c/+0x864) but no decompiled code reads a, b, c afterwards; d = section count. Battle/Foyer supervisors are (0,0,1,0).
Writer sets (1, N, 1, N).

## cAISection (body 416 = 0x1a0)  - the actual AI/racing-line data
```
+0x34 u32 id             1..N, unique, = supervisor table slot
+0x38 u32[8] next ids    forward neighbours (0 terminated; 1 normally, 2-3 at forks)
+0x58 u32[8] prev ids    backward neighbours (mirror of next; verified consistent in every track)
+0x78 u16 special        0 / 1 (1 on 159 of 1824: preferred branch at a fork, used by the next-section chooser FUN_004b6450)
+0x7a u16 (0)
+0x7c f32 length         not equal to path length (no correlation found, can even be <0); not read by the AI code seen -> poly length written
+0x80 8 x lane point, stride 0x24 (36):
        +0 f32[3] pos   +0xc f32[3] dir (unit, 3D)   +0x18 f32 w1   +0x1c f32 w2   +0x20 u32 flags
```
* w1/w2: lateral clearance to the two road edges (AI steering picks one by the side of the lateral offset, FUN_00453a60);
  measured w1+w2 ~= 1.12 x quad width.
* flags = (zone << 16) | low16; low16 is 0..100 and often 0; zone (1..26) = **number of the checkpoint most recently passed**
  at that lane point (zone changes ~2-3 lane points after the checkpoint's nearest lane point: matched 179/184 on CARCRAZE T2
  when regenerated). Semantics not located in code; harmless guess = copy the pattern.
* **Geometry of one section k (verified to 0.00 error on CARCRAZE T2, SANDY T2/T3, ...)**: with quad k = (entry edge E[k-1],
  exit edge E[k]), c_k = quad centre, m_k = midpoint of the exit edge, the 8 points are
  `c_k -> m_k` at t = 1/4,2/4,3/4,4/4 (points 0..3, so point 3 == m_k exactly) and `m_k -> c_{k+1}` at t = 1/4..4/4
  (points 4..7, point 7 == centre of next quad exactly). dir = unit vector of the segment (points 0-3 share one, 4-7 the other).
* The runtime uses only these 8 points (nearest-point search FUN_004b6930, forward/backward walk FUN_004b6230,
  forks via FUN_004b6450/4b66f0). A closed loop = ring of next/prev ids (CARCRAZE T2, SANDY T2 have exactly id k -> k+1, N -> 1).
  In branching tracks id order != quad order.

## cAIQuad (body 152 = 0x98)
```
+0x34 f32[12] corners c0,c1,c2,c3
+0x64 f32[3]  centre  (== mean of 4 corners, error 1e-5)
+0x70 u32 id   (1..M)         +0x74 u32 next id (id+1, last -> 1 in rings; jumps at forks)
+0x78.. zero (rest of body; a u16 at +0x96 ==1 is rewritten to 100 by the editor post-load)
```
Corner order: c0 = entry edge, side +s; c1 = exit edge side +s; c2 = exit edge side -s; c3 = entry edge side -s
(s = cross(up, forward); true for 868 of 955 sampled quads; remaining are hand-edited). Neighbouring quads share an edge
(within a few units in the originals; exactly in the generator). Width of quad ~ road width. **No runtime consumer was
found**: the quad post-load only copies fields, nothing registers it anywhere and no code looks the class up. They look
like editor construction geometry the sections were baked from. Keep them (cheap) but the race needs sections.

## cCheckPointSupervisor (body 252 = 0xfc)
`+0x34 u32 finish checkpoint number`, `+0x38 u32 count`; rest zero (runtime state: racer table at obj+0x140).
* finish number = start/finish line: the engine initialises each racer's "last checkpoint" to 0 and for a racer with no
  history tests ONLY this checkpoint (FUN_004bc1c0). Crossing it increments the racer's lap counter
  (FUN_004bcba0: laps starts 0 -> first crossing = lap 1 starts; race ends when laps > total). In every world the finish checkpoint
  is the one with progress 0.0, uses model `start_lights*.MD2`, and sits ~10-16 units in front of start slot 1.
  Usually 1, but 2/7/8/10/11 occur (CARCRAZE T1=2, T3=8; ARCTIC T3=11, T4=7; MARS T1=10).

## cCheckPoint (body 412 = 0x19c)  - a vertical gate
```
+0x34 f32[3] pos           +0x40 f32[4] quat (x,y,z,w) yaw only: (0,sin(th/2),0,cos(th/2)); forward = rot(+Z) = direction of travel
+0x50,+0x54 f32 0.8,0.8   +0x58 u32 0/6/21 (model-kind; copy)   +0x5c char[] model path (e.g. ...\checkpoints\CP_large.MD2, ...\start lights\start_lights.MD2)
+0xdc u32 number           1..count
+0xe0 u32[4] next numbers  [next,0,0,0] (up to 4 = forks; ring: last -> finish cp ... see below)
+0xf0 f32[4] link coef     [1/dist(this,next),0,0,0]   (3D distance between checkpoint pos, exact in 20/25 tracks)
+0x100 f32 progress        cumulative 3D pos-to-pos distance from the finish cp along the ring / ring length; finish = 0.0
+0x104 u32 4               polygon vertex count
+0x108 f32[12] corners     P0 = G - s*w/2 - up*h/2, P1 = G - s*w/2 + up*h/2, P2 = G + s*w/2 + up*h/2, P3 = G + s*w/2 - up*h/2
+0x13c..0x17c             editor junk (uninitialised memory, differs per record): copy from a template
+0x180 f32[3] plane normal = -forward (dot with forward == -1.000 on all 259)
+0x18c f32[3] plane point = mean of corners (== pos within ~1 unit)
+0x198 f32 radius          sqrt((w/2)^2+(h/2)^2): bounding sphere test, then plane-crossing + inside-polygon test
```
flags = 0x2 or 0x200002 | layer<<5 (0x200000 meaning unknown). Gate size comes from the model: large 31.6 x 20.6, medium 23.7,
small 15.8, velodrome 113.8; pos.y is roughly road y (+0..6): gate spans pos.y +-10.3.
Crossing test (FUN_004bbb70): the racer's segment (previous pos -> pos) must cross the gate plane (normal+point), crossing point
inside the polygon, and be within radius. Only the checkpoints in the racer's current "next" list (or the finish cp if none yet)
are tested, so driving backwards never counts.
Ring: the next-list chain is a closed loop through the finish cp, numbering is arbitrary (CARCRAZE T1 finish 2: 2->3->4->5->1->6->2;
T3 finish 8: 8->1->..->7->8). Generator uses finish = 1, i -> i+1, n -> 1.
Race order (FUN_004bc1c0/4bc7a0): per racer = (laps, last checkpoint) -> position = laps + progress, where
progress(cur->next) = prog[cur] + (prog[next]-prog[cur]) * (1 - coef*dist_to_next_gate) and next==finish counts as 1.0; racers
are sorted by (lap, that value). So `progress`/`coef` must be consistent for correct place display (fixed by generator).

## cRaceStartPos (body 84 = 0x54)
`+0x34 f32[3] pos, +0x40 f32[4] quat(x,y,z,w), +0x50 u32 1`, name `Track N Pos k` (k=1..8; DINO bonus 9), parent '', layer = track layer.
The racer with grid index k looks the object up by name (global), takes pos and quat (FUN_00448980).
* **Quaternion verified**: forward = rotation of +Z by (x,y,z,w) (v' = v + 2w(q x v) + 2 q x (q x v)); dot with the AI lane direction
  at the nearest lane point is 0.98-1.00 for 187/192 slots (rest on curves). Slots are pure yaw.
* Grid (measured against the finish checkpoint): odd k on the -s side, even k on the +s side (lateral +-2..6, here +-0.19*width),
  row r = (k-1)//2 at 10..16 + r*5..9 units BEHIND the finish gate (even slot 0..4 further back), y ~= road y (median -0.17).
  Cars start behind the line and must cross the finish cp first (see supervisor).

## cSpline / cSplineLinker
Not involved in driving data (scenery movers, pickups routes). Not touched.

## Needed for a race to work
1. `AI Supervisor Track N` + sections ring (ids 1..N, next/prev, 8 lane points each) - AI cars and respawn/lane tracking.
2. `CP Supervisor Track N` + checkpoints 1..n (finish number, ring, gates, progress) - laps and places.
3. `Track N Pos 1..8`.
4. Quads: no runtime user found (optional), supervisor counts b/d still filled.
Everything must sit in layers that belong to the `Track N` layer-group.

## Can only be verified in game
Quad usage; whether `a`/`c` of the AI supervisor or section `len`/low16 flag bits matter; zone semantic; behaviour with
sections > ~100 or checkpoint counts > ~20 (originals max 150 / 26); gate wider than its model; start-grid y when road is banked.
