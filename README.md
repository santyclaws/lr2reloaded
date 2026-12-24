# LR2 Reloaded

An unofficial mod for the 2001 PC game **LEGO Racers 2**. It brings back online multiplayer and makes the game feel at home on a
modern PC. The mod is a single `dinput8.dll` that sits next to the game's EXE, plus a launcher. The game files are not changed and
are **not** included: you need your own copy of the game.

> LEGO is a trademark of the LEGO Group, which does not sponsor, authorise or endorse this project. This is a free fan project with
> no connection to the LEGO Group or to the game's developers and publishers.

**[Download LR2 Reloaded 1.0.0 (zip)](https://github.com/santyclaws/lr2reloaded/raw/main/download/LR2-Reloaded-1.0.0.zip)** and follow the [install steps](#install). This version has had little testing so far.

## Features
**Online**
- Races by direct IP (UDP port 2302) with a lobby and chat. Every PC runs the same race in lockstep. Played with 2 players so far;
  the game allows up to 8, but more than 2 is untested.
- Computer racers online: the host types `bots 3` in the lobby chat.
- Everyone can pause, reset to a checkpoint and quit back to the lobby together. The host picks the next track without anyone reconnecting.

**Driving**
- Every story character on the character screen, plus The Berg and Riegel's Mars mech. All built-in cars, everything unlocked.
- Car speed, engine and grip settings: `speed:2` in the lobby chat, or `speed2x` in the pause menu in single player.
- `Home` puts you back at the last checkpoint.

**Looks**
- Borderless window at your monitor's resolution, widescreen view, optional wider view and a view that widens with speed.
- Best graphics and sound settings by default, frame rate capped to your monitor, shadows that fall away from each track's sun.
- Optional [ReShade](https://reshade.me) looks, *Atmosphere* and *Clean*, which the launcher fetches for you.

**Modding**
- Files under `mods\` replace the ones in the game's archive, and an EXTRAS menu holds up to 8 extra tracks (none are included).
- Format notes, model and texture tools, and a Blender importer/exporter. See [`docs/MODDING_GUIDE.md`](docs/MODDING_GUIDE.md).

## Install
You need Windows 10 or 11 and the European retail version of the game (EXE of 1,400,832 bytes). With any other EXE the mod switches
itself off and the game runs as before.

1. Download [`LR2-Reloaded-1.0.0.zip`](https://github.com/santyclaws/lr2reloaded/raw/main/download/LR2-Reloaded-1.0.0.zip) and unpack it into the game folder, the one with `LEGO Racers 2.exe`.
2. Recommended: copy the **x32** `d3d8.dll` and `d3d9.dll` from [DXVK](https://github.com/doitsujin/dxvk/releases) into the same folder.
   This needs a graphics card with Vulkan. The ReShade looks only work with DXVK. Delete the two files to go back.
3. Insert the game disc, or mount your disc image. An image at `Disc\Lego_Racers_2.iso` in the game folder is mounted for you.
4. Start `Play.bat`. [`HOW TO PLAY ONLINE.txt`](launcher/HOW%20TO%20PLAY%20ONLINE.txt) explains hosting and joining.

**Updating:** keep your own `lr2online.ini`, it holds your settings. Everyone in an online race needs the same version of the mod.

**Uninstalling:** delete the files from the zip, the folders `mods`, `reshade` and `reshade-shaders`, and the `.log` files the mod and
launcher wrote. Your saves are in `UserData`.
If you played online, also remove the "LEGO Racers 2 Online" rule under Windows Defender Firewall > Inbound Rules.

**Antivirus warnings:** the mod loads as `dinput8.dll` and changes the running game in memory, which some scanners flag. The source is
all here, and you can build the DLL yourself.

## What it does on your PC
- Hosting or joining sets one Windows Firewall rule for the game, limited to the IP addresses you type in (admin prompt).
- Online play needs Windows' own DirectPlay feature. The launcher offers to switch it on (admin prompt).
- While *Host an online game* is selected, the launcher asks `api.ipify.org` for your public IP address, to show it to you.
- The first time you use a graphics look, the launcher downloads ReShade from reshade.me and its shaders from their authors' GitHub
  (about 5 MB). The versions are fixed and checked with SHA-256. Pick *Original* and nothing is downloaded.
- It opens a port on your router only if you set `UPnP=1`, and closes it when the game exits.

Read [`SECURITY.md`](SECURITY.md) before you host for people you do not know.

## Known limits
- The game sometimes crashes when it goes back to the lobby or loads the next race. Restart the launcher and join again.
- A race can drift apart between PCs. The host sees a `DRIFT` message when that happens.
- Players need IPv4, and the host has to forward UDP port 2302 (or use a VPN such as a private mesh network). With 3 or more players
  every PC has to be able to reach every other one, see [`HOW TO PLAY ONLINE.txt`](launcher/HOW%20TO%20PLAY%20ONLINE.txt).

This is a hobby project made for fun, so no promises. If something breaks, open an issue and attach `lr2online.log` from
the game folder. It holds no IP addresses, but it does have your racer name, chat lines the mod sent, and after a crash a small piece
of the game's memory.

## Build
**Windows:** install a 32-bit MinGW-w64 gcc (MSYS2: `pacman -S mingw-w64-i686-gcc`, or the Win32 build from
[WinLibs](https://winlibs.com)), put its `bin` folder on PATH and run `build.bat`.

**Linux / WSL:** `apt install gcc-mingw-w64-i686 zip`, then `sh build.sh`. `sh package.sh` also makes the release zip.

## Layout
| Path | What |
|---|---|
| `src/lr2online.c` | the whole mod; comments give the EXE addresses it hooks |
| `download/` | the zip for players: the built DLL plus everything in `launcher/` |
| `launcher/` | everything players need besides the DLL: launcher, settings, player guide, graphics looks |
| `docs/` | modding guide and byte-level format notes |
| `tools/editor/` | archive unpacker, model / texture / terrain / world tools, Blender import and export |
| `tools/ghidra/` | the Ghidra scripts used to study the EXE |
| `tools/testrunner/` | scripted test races, for developers |

## Licence
[MIT](LICENSE): use it, change it and share it, also in your own projects, as long as you keep the copyright notice. It covers this
mod's code and docs, not the game. Credits and the licences of the tools it uses: [`THIRD-PARTY.md`](THIRD-PARTY.md).
