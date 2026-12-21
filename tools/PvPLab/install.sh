#!/usr/bin/env bash
# PvP Lab one-shot install (run on the PC's shell bridge). Backs up everything it replaces; deletes nothing.
#   install.sh <BF mod dir> <com.mojang dir> <BedrockForgeCore.dll> <PvPLab_BP.zip> [PvPLab.mcworld] [RendererFoundation.dll]
# BF mod dir   = ...\versions\1.26.51.01\mods\BedrockForgeCore
# com.mojang   = ...\versions\1.26.51.01\Minecraft Bedrock\Users\Shared\games\com.mojang
#                (LeviLauncher keeps the game's data INSIDE the version folder - not %APPDATA%\Minecraft Bedrock)
# Copies only, never moves or deletes (a connected folder may not allow deleting).
set -euo pipefail
MOD="$1"; MOJ="$2"; DLL="$3"; BPZIP="$4"; WORLD="${5:-}"; RFDLL="${6:-}"
TS=$(date +%Y%m%d-%H%M%S)
LOG="$MOD/../../logs/latest.log"   # the game's own log, in the version folder

# 1) game must be closed: the log must not have been written in the last 60 s
if [ -f "$LOG" ]; then
  age=$(( $(date +%s) - $(stat -c %Y "$LOG") ))
  if [ "$age" -lt 60 ]; then echo "GAME LOOKS OPEN (log written ${age}s ago). Close Minecraft first."; exit 2; fi
fi

# 2) DLL with backup
cp "$MOD/BedrockForgeCore.dll" "$MOD/BedrockForgeCore.dll.bak-$TS"
cp "$DLL" "$MOD/BedrockForgeCore.dll"
echo "DLL installed (backup BedrockForgeCore.dll.bak-$TS)"
if [ -n "$RFDLL" ]; then   # Renderer Foundation sits next to Bedrock Forge: mods/RendererFoundation
  RF="$MOD/../RendererFoundation"
  if [ -f "$RF/RendererFoundation.dll" ]; then
    cp "$RF/RendererFoundation.dll" "$RF/RendererFoundation.dll.bak-$TS"; cp "$RFDLL" "$RF/RendererFoundation.dll"
    echo "Renderer Foundation installed (backup RendererFoundation.dll.bak-$TS)"
  else echo "Renderer Foundation not found next to Bedrock Forge: skipped"; fi
fi

# 3) behavior pack: move the old one into the mod's _backup, unpack the new one
DEV="$MOJ/development_behavior_packs"
mkdir -p "$DEV" "$MOD/_backup"
[ -d "$DEV/PvPLab_BP" ] && cp -r "$DEV/PvPLab_BP" "$MOD/_backup/PvPLab_BP-$TS"
unz() { if command -v unzip >/dev/null; then unzip -q -o "$1" -d "$2"; else python3 -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$1" "$2"; fi; }
TMP="$MOD/_stage_install/bp-$TS"; mkdir -p "$TMP"; unz "$BPZIP" "$TMP"
SRC="$TMP"; [ -d "$TMP/PvPLab_BP" ] && SRC="$TMP/PvPLab_BP"
mkdir -p "$DEV/PvPLab_BP" && cp -r "$SRC/." "$DEV/PvPLab_BP/"
echo "Pack installed: $(grep -o '"version": \[[0-9, ]*\]' "$DEV/PvPLab_BP/manifest.json" | head -1)"

# 4) world (only if there isn't a PvP Lab world yet in any profile)
if [ -n "$WORLD" ]; then
  found=""
  for w in "$MOJ"/../../../*/games/com.mojang/minecraftWorlds/*/levelname.txt "$MOJ"/minecraftWorlds/*/levelname.txt; do
    [ -f "$w" ] && grep -qx "PvP Lab" "$w" && found="$w"
  done
  if [ -n "$found" ]; then echo "PvP Lab world already exists: $(dirname "$found")"
  else
    USERS=$(cd "$MOJ/../../.." && pwd -P)
    for d in "$USERS"/*/games/com.mojang/minecraftWorlds; do
      [ -d "$d" ] || continue
      dst=$(cd "$d" && pwd -P)
      case "$dst" in "$USERS/Shared/"*) continue;; esac
      mkdir -p "$dst/pvplab_world"; unz "$WORLD" "$dst/pvplab_world"; echo "World added: $dst/pvplab_world"
    done
  fi
fi
echo DONE
