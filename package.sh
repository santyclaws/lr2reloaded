#!/bin/sh
# Builds the mod and packs build/LR2-Reloaded-<version>.zip: unpack it into the game folder. Needs zip.
set -e
cd "$(dirname "$0")"
sh build.sh
V=$(sed -n 's/^#define LR2_VERSION "\(.*\)"/\1/p' src/lr2online.c)
P=build/package; Z="LR2-Reloaded-$V.zip"
rm -rf "$P" "build/$Z"; mkdir -p "$P"
git ls-files launcher | while IFS= read -r f; do      # only files that belong to the repository
  d="$P/${f#launcher/}"; mkdir -p "$(dirname "$d")"; cp "$f" "$d"
  case "$f" in *.bat|*.ps1|*.ini|*.txt) sed -i 's/\r$//; s/$/\r/' "$d";; esac
done
cp build/dinput8.dll "$P/"; cp LICENSE "$P/LR2-Reloaded LICENSE.txt"; cp THIRD-PARTY.md "$P/LR2-Reloaded THIRD-PARTY.txt"
(cd "$P" && zip -q -r -X "../$Z" .)
(cd build && sha256sum "$Z" dinput8.dll | tee SHA256SUMS.txt)
