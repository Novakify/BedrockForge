#!/usr/bin/env python3
"""Make a ready-to-play "PvP Lab" Bedrock world (.mcworld): flat, survival, Normal difficulty, cheats on,
Beta APIs on, the PvP Lab behavior pack attached, Hive-ish game rules. No world setup by hand.

The pack itself is NOT copied into the world: the world points at it by UUID, and the game loads it from
development_behavior_packs (where the installer puts it). That way updating the pack updates the world too.

Usage:  python make_world.py <PvPLab_BP folder> <out.mcworld>
EXPERIMENTAL: writes a fresh level.dat; the game fills any field left out with its default.
If the game ever refuses it, make the world by hand (resources/pvplab/README.md).
"""
import io
import json
import struct
import sys
import time
import zipfile
from pathlib import Path

# ---- little-endian NBT ----
END, BYTE, SHORT, INT, LONG, FLOAT, DOUBLE, BARR, STRING, LIST, COMPOUND = range(11)


class B(int): tag = BYTE
class I(int): tag = INT
class L(int): tag = LONG
class F(float): tag = FLOAT
class Lst(list):
    def __init__(self, tag, items): super().__init__(items); self.tag_of = tag


def _tag(v):
    if isinstance(v, (B, I, L)): return v.tag
    if isinstance(v, F): return FLOAT
    if isinstance(v, str): return STRING
    if isinstance(v, Lst): return LIST
    if isinstance(v, dict): return COMPOUND
    if isinstance(v, bool): return BYTE
    if isinstance(v, int): return INT
    raise TypeError(type(v))


def _s(out, s):
    b = s.encode("utf-8"); out.write(struct.pack("<H", len(b))); out.write(b)


def _payload(out, t, v):
    if t == BYTE: out.write(struct.pack("<b", int(v)))
    elif t == INT: out.write(struct.pack("<i", int(v)))
    elif t == LONG: out.write(struct.pack("<q", int(v)))
    elif t == FLOAT: out.write(struct.pack("<f", float(v)))
    elif t == STRING: _s(out, v)
    elif t == LIST:
        out.write(struct.pack("<bi", v.tag_of, len(v)))
        for x in v: _payload(out, v.tag_of, x)
    elif t == COMPOUND:
        for k, x in v.items():
            tt = _tag(x); out.write(struct.pack("<b", tt)); _s(out, k); _payload(out, tt, x)
        out.write(b"\x00")


def nbt_root(d):
    out = io.BytesIO(); out.write(struct.pack("<b", COMPOUND)); _s(out, ""); _payload(out, COMPOUND, d)
    return out.getvalue()


FLAT = {"biome_id": 1, "block_layers": [{"block_name": "minecraft:bedrock", "count": 1}, {"block_name": "minecraft:dirt", "count": 2},
        {"block_name": "minecraft:grass_block", "count": 1}], "encoding_version": 6, "structure_options": None, "world_version": "version.post_1_18"}


def level_dat(name):
    ver = Lst(INT, [I(1), I(26), I(51), I(1), I(0)])
    d = {
        "LevelName": name, "StorageVersion": I(10), "NetworkVersion": I(0),
        "Generator": I(2), "FlatWorldLayers": json.dumps(FLAT, separators=(",", ":")), "RandomSeed": L(20261220),
        "GameType": I(0), "Difficulty": I(2), "ForceGameType": B(0),
        "commandsEnabled": B(1), "hasBeenLoadedInCreative": B(1), "texturePacksRequired": B(0), "isHardcore": B(0),
        "SpawnX": I(0), "SpawnY": I(32767), "SpawnZ": I(0), "SpawnMobs": B(0),
        "lastOpenedWithVersion": ver, "MinimumCompatibleClientVersion": ver,
        "LastPlayed": L(int(time.time())), "Time": L(6000),
        "experiments": {"gametest": B(1), "experiments_ever_used": B(1), "saved_with_toggled_experiments": B(1)},
        # game rules (the lab also sets these itself when it builds)
        "showcoordinates": B(1), "doimmediaterespawn": B(1), "keepinventory": B(1), "dodaylightcycle": B(0),
        "doweathercycle": B(0), "domobspawning": B(0), "doinsomnia": B(0), "falldamage": B(1), "naturalregeneration": B(1),
        "spawnradius": I(0),
    }
    body = nbt_root(d)
    return struct.pack("<ii", 10, len(body)) + body


def main():
    if len(sys.argv) < 3:
        print(__doc__); sys.exit(1)
    bp, out = Path(sys.argv[1]), Path(sys.argv[2])
    man = json.loads((bp / "manifest.json").read_text(encoding="utf-8"))
    ref = [{"pack_id": man["header"]["uuid"], "version": man["header"]["version"]}]
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("level.dat", level_dat("PvP Lab"))
        z.writestr("levelname.txt", "PvP Lab")
        z.writestr("world_behavior_packs.json", json.dumps(ref, indent=2))
    print("Wrote", out)


if __name__ == "__main__":
    main()
