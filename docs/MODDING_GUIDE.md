# Modding guide: custom EXTRAS tracks and engine notes

This page covers how LR2 Reloaded loads extra tracks, and what we know about how the engine treats them.
The byte-level format specs are in the other files in this folder:
- `MDL2_NOTES.md`: models and textures
- `TDF_NOTES.md`: terrain
- `TRACK_NOTES.md`: AI and checkpoint data
- `WATER_NOTES.md`: water, lava and kill boxes

No game data and no tracks are included in this repository. Only use models, textures and music you made yourself or
have permission to use.

## 1. The EXTRAS menu

- **Where the button is:** the mod adds an **EXTRAS** button to the world menu (slot 5).
- **Pages:** each page of the track menu shows 4 tracks plus **MORE ...**, which goes to the next page.
- **Track numbering:** EXTRAS track *n* (1-8) = page `(n-1)/4`, slot `(n-1)%4`.
- **Modes:** EXTRAS shows in Single Race, Time Attack and the 2 Player menus (split screen and network).
- **Which slots show:** a slot is selectable only when its world file exists. Missing ones are greyed out.
- **Track names:** read from `mods\extras.ini`. Set `[Tracks] Track1=` to `Track8=`; `-` hides a slot (example below).

Per track *n*, the game loads these from `mods\` (with the usual stock fallbacks):

| Thing | File(s) |
|---|---|
| World (geometry placement, AI line, checkpoints, start grid, pits, creatures, water) | `GAME DATA\SAVED WORLDS\EXTRAS_T<n>.WRL` |
| Models / textures | `GAME DATA\<WORLD>\MODELS\*.MD2`, `GAME DATA\<WORLD>\TEXTURES\*.MIP` |
| Terrain | `GAME DATA\EDITOR GEN\TERRAIN\<WORLD>\` |
| Sky box | `GAME DATA\EXTRASSKY<n>\` |
| Minimap | `GAME DATA\HUD\MAPS\EXTRAS<n>.MIP` |
| Loading screen | `GAME DATA\FRONTEND\FRONTEND BITS\LOADING SCREENS\BACKGROUNDS\PC\LOADING EXTRAS<n> 01-04.MIP`, `LOADING BAR EXTRAS<n>.MIP`, `EQUALISER EXTRAS<n>.MIP` |
| Music | `game data\music\extras<n>.1` – `.4` |

### `mods\extras.ini`

```ini
[Tracks]
; names in the track menu, "-" hides the slot
Track1=MY FIRST TRACK
Track2=-

[Sun]
; direction the sunlight travels on each EXTRAS track (x,y,z, y negative): car shadows fall this way
Track1=-0.60,-0.66,-0.46

[SunFlare]
; optional: where a stock world's sun sits (0 Sandy, 1 Arctic, 2 Dino, 3 Mars). Built in, only needed to override it
;World0=137.4,97.6,340.7
```

Any other file under `mods\` replaces the file with the same path inside the game's archive.

## 2. World records worth knowing

- **`cGeneralStatic`** is a placed model.
  - Layout: position at body+0x34, quaternion +0x40, surface +0x58, model path +0x5c.
  - If you re-centre a model on export, add the centre offset back when placing it (rotated by the model's yaw). Otherwise the model sinks into the floor.
- **`cKillBox`** is an axis-aligned box: a car whose centre enters it is reset.
  - **Only the first 64 boxes are used**; extra ones are silently ignored.
  - The top of a box under a road must stay below the lowest point of the road above it.
- **`cWaterSheet`** is a visual ripple surface (water, or lava with the opaque pass). It has no physics, so pair lava with a kill box.
- **`cCheckPoint`** is a vertical gate. Missing one invalidates the lap, so:
  - never put a checkpoint on only one branch of a split route;
  - keep checkpoints well away from tunnel mouths (130 units or more), or the AI piles up there.
- **`cAISection`** holds the racing line (8 centre-line points each). The AI follows it closely:
  - Thread it through the **middle** of doorways and gates.
  - Give gates a **straight run-in on their axis**. Entering at an angle makes cars clip the frame.
  - Narrow interiors want narrower sections.
- **`cThePits`** is a pit lane: 4 boxes about 21 units apart, beside a straight and level stretch.
- **Creatures** ("stomper mechs") are three records:
  - `cSpline`: a closed loop.
  - `cSplineSkeleton`: +0x6c start %, +0x70 animation rate.
  - `cLegoStomperMech`: +0x5c scale, +0x60 centre, +0x6c MD2, +0xf0 BSB skeleton.
- Keep a world under about 3000 records. Keep the **model count** moderate: around 740 models crashed the game at racer creation, while ~400 is fine.

## 3. Skeletal animation (BSB / BSA)

- **BSB:** `SKELBIN\0`, version 2.
  - Bones are 0x20 bytes: id, parent, quaternion xyzw, offset.
  - World transform: M = M_parent · T(offset) · R(q).
- **BSA:** `ANIMBIN\0`, version 2.
  - Header: u16 frames, u16 flags, f32 fps, u32 bones, f32 ≈ −fps/30.
  - Each frame: 2 float triples (24 bytes), then one quaternion per bone.
- **With flags = 1 the engine ignores the first triple and moves the creature by the second triple, which is the root velocity in units per second** (see the EXE around 0x4f69dd).
  - Stock files confirm this: e.g. the minifig moves 0.24 per frame × 15 fps = 3.61, which is exactly its second triple.
  - Leave it at zero and the creature runs on the spot, facing a random direction.
- The `cSplineSkeleton` rate scales playback and movement together.
- Creatures are updated in the fixed physics tick (vtable +0x18 with a constant dt), so they are deterministic. LR2 Reloaded gives them dt = 0 until the race manager reaches its racing state, so every PC starts them on the same tick (online races stay in step).
- **Skinning:** models use rigid skinning (`SKN0`: one bone per vertex, bone-local position + bone index).

## 4. Textures (MIP)

- 8-bit palettised (`AIF1`), header 0x26, with a full mip chain. Details in `MDL2_NOTES.md`.
- **Watch out:** most image libraries (PIL included) premultiply alpha when resizing RGBA. A texture whose alpha channel is only a spec mask then comes out black. Resize the RGB and the alpha channels separately.

## 5. Loading screens

- **Layout:** a loading screen is four 256×256 MIP tiles: **01 = top-left, 02 = top-right, 03 = bottom-left, 04 = bottom-right**.
- **Storage:** **each tile is stored upside down on its own.** If you flip the whole picture before cutting it, the top and bottom halves end up swapped.
- **Bar position:** the game draws its loading bar at **x 13–405, y 437–497** (of 512, upright). Put your bar backdrop there.
- **Colours:** the bar and equaliser MIPs can be recoloured, e.g. with a hue shift of the stock ones.

## 6. Tracks through buildings and narrow streets

- **Tunnels:** build your own tunnel models along the route to get through walls. Make them solid inside and render-only outside, and cut away the original faces inside the tunnel's volume. Vary the width and height along the tunnel to make it more interesting.
- **Invisible collision:** use invisible guard walls and **invisible ramps over staircases**, so cars drive smoothly over steps.
- **Removing obstacles:** to take something out (a pillar, debris), drop its faces by bounding box.
- **Finding a drivable line:**
  1. Flood-fill a walkable grid (limit the step height and require head-room).
  2. Run Dijkstra, weighted by 1/clearance², to get a line through the middle of each passage.
  3. Smooth it with a spline and drape it on the floor.
- **Checking for obstacles:** draw a free-space map at car height (0.6–3.2 above the floor). Floor and ceiling tests alone miss walls and columns.

## 7. `lr2online.ini`

| Section | Keys |
|---|---|
| `[Network]` | `Enabled`, `Port` (2302), `JoinIP`, `OtherIPs` (joining with 3 or more players: the other players, used by the launcher's firewall rule), `AllowIPs` (host: who may join, comma list or `*`; used by the launcher's firewall rule), `UPnP` (host: router opens the port itself, default 0), `HostPicksNextTrack` (after a race the host picks the next track with everyone still connected, default 1), `PlayerName`, `LocalPort`, `LastMode` |
| `[Game]` | `UnlockAll`, `CarSpeed`, `ExtrasMixedRacers` (EXTRAS opponents: 1 = regular racers in cars from all worlds, 0 = the Xalax racers), `PortableSaves`, `MaxGraphics`, `StartVolume`, `Language` (2 = English, -1 = ask), `PlayMovies`, `CommandLine`, `ExtraArgs` |
| `[Display]` | `Mode` (borderless/windowed/fullscreen), `Width`, `Height`, `WidescreenFOV`, `FOVExtra`, `SpeedFOV`, `ReShade` (atmosphere/clean/off, used by the launcher), `MaxFPS` (0 = monitor's refresh rate), `WindowX/Y` |
| `[Keys]` | `Player2LetterKeys` |
| `[Debug]` | `QuickRace`, `Laps`, `Bots`, `Autopilot`, `ForceFinishAfter`, `ForceFinishPlayer`, `MaxRunSeconds`, `Overlay`, `VerboseLog` (positions and racer data in the log), `TestHarness`, `AllowMultipleInstances`, `BackgroundRender` |

## 8. Launcher

`Play.bat` → `Launcher.ps1` (window), `Play-Console.bat` → `Play.ps1` (text). Both load `LR2Common.ps1`, which holds
everything they share. All three are pure ASCII, because Windows PowerShell 5 misreads non-ASCII scripts. They handle:
- the DirectPlay check
- mounting the disc image
- host / join / offline
- a firewall rule limited to the other players' IPs
- graphics looks (ReShade, downloaded on first use) and camera options
- optional UPnP port forwarding
- remembering the settings in `lr2online.ini`
