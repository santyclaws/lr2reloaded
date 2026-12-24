# Credits and third-party licences

LR2 Reloaded's own code and docs are MIT licensed, see [`LICENSE`](LICENSE). Nothing in this repository was written by anyone listed
below: the tools and effects they made are downloaded from their own sites or used to build the mod.

## Downloaded by the launcher
Only when a player picks a graphics look. Each file has a fixed version and is checked with SHA-256; the list is in
`launcher/LR2Common.ps1`.

| What | By | Licence | From |
|---|---|---|---|
| ReShade 6.8.0 (add-on build) | crosire | BSD 3-Clause | [reshade.me](https://reshade.me) |
| SMAA, CAS, Vibrance, Vignette, Curves, LiftGammaGain | CeeJay.dk and contributors; SMAA by Jimenez et al., CAS by AMD | MIT | [SweetFX](https://github.com/CeeJayDK/SweetFX) |
| MagicBloom | luluco250 | MIT | [reshade-shaders](https://github.com/crosire/reshade-shaders) |
| Deband | Niklas Haas, adapted by JPulowski | MIT | [reshade-shaders](https://github.com/crosire/reshade-shaders) |
| DepthHaze | Frans Bouma | MIT | [OtisFX](https://github.com/FransBouma/OtisFX) |
| ReShade.fxh / ReShadeUI.fxh | crosire | CC0 / no licence stated | [reshade-shaders](https://github.com/crosire/reshade-shaders) |
| qUINT: MXAO, SSR, Lightroom | Pascal Gilcher (Marty McFly) | all rights reserved | [qUINT](https://github.com/martymcmodding/qUINT) |

ReShade's site asks people to link to it instead of passing on its files, and qUINT is all rights reserved. So please do not add
either of them to this repository, a fork or a mod pack.

## Installed by the player
[DXVK](https://github.com/doitsujin/dxvk) (zlib licence) is recommended, not included.

## Inside `dinput8.dll`
The DLL is compiled with GCC and contains small parts of its support libraries:
- **libgcc**, GPLv3 with the GCC Runtime Library Exception, which allows this use without conditions on the mod.
- **mingw-w64 runtime**, copyright (c) 2009-2016 the mingw-w64 project, partly in the public domain:

```
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

   1. Redistributions in source code must retain the accompanying
      copyright notice, this list of conditions, and the following
      disclaimer.
   2. Redistributions in binary form must reproduce the accompanying
      copyright notice, this list of conditions, and the following
      disclaimer in the documentation and/or other materials provided
      with the distribution.
   3. Names of the copyright holders must not be used to endorse or
      promote products derived from this software without prior
      written permission from the copyright holders.
   4. The right to distribute this software or to use it for any
      purpose does not give you the right to use Servicemarks (sm) or
      Trademarks (tm) of the copyright holders.  Use of them is
      covered by separate agreement with the copyright holders.
   5. If any files are modified, you must cause the modified files to
      carry prominent notices stating that you changed the files and
      the date of any change.

Disclaimer

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY
EXPRESSED OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## The game
LEGO Racers 2, its name, characters and files belong to their owners. None of its files are here. The addresses and file formats
described in the source and in `docs/` were worked out by studying the game, so that the mod and its tools can work with it.
