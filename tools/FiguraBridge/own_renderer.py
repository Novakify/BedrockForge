#!/usr/bin/env python3
"""Move an avatar pack from "replaces minecraft:player" to "its own client entity" (pack 0.3, idempotent).

A FiguraBridge pack used to ship entity/player.entity.json with the identifier minecraft:player: ONE definition for
every player in the world. In The Hive's hub (~48 players) that halved the frame rate (150-160 FPS -> 70-76, hitches
of 0.2-1.3 s each time a player came into view): every player carried the avatar's ~160 render controllers and ~90
geometries. From 0.3 the avatar is the client entity bf:figura_player, minecraft:player is not touched, and the
runtime (FiguraBridge_win.cpp, applyRenderer) switches the renderer id of the avatar's own player only.

compile.py writes the 0.3 layout itself; this brings an installed pack (with or without subpacks) over.

usage: own_renderer.py PACK_DIR [BACKUP_DIR]
  the old player.entity.json files are MOVED to BACKUP_DIR (default: PACK_DIR/../_fb_backup/own-renderer), never deleted
"""
import json
import shutil
import sys
from pathlib import Path

ENTITY_ID = "bf:figura_player"
ENTITY_FILE = "figura_player.entity.json"
VERSION = [0, 3, 0]


def convert(pack: Path, backup: Path) -> list:
    done = []
    subs = [d for d in (pack / "subpacks").iterdir() if d.is_dir()] if (pack / "subpacks").is_dir() else []
    for root in [pack] + subs:
        src = root / "entity" / "player.entity.json"
        if not src.is_file():
            continue
        ent = json.loads(src.read_text(encoding="utf-8"))
        desc = ent["minecraft:client_entity"]["description"]
        if desc.get("identifier") != "minecraft:player":
            continue
        # the root copy is carried over too: it is what draws when the subpack choice is not applied (seen on The Hive,
        # 2026-12-25: without it bf:figura_player did not exist there and the avatar's player drew nothing at all)
        desc["identifier"] = ENTITY_ID
        (root / "entity" / ENTITY_FILE).write_text(json.dumps(ent, indent=1), encoding="utf-8")
        done.append(str((root / "entity" / ENTITY_FILE).relative_to(pack)))
        dst = backup / src.relative_to(pack)
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(str(src), str(dst))
    # the armor attachables read v.fbnoarmor on their wearer. Other players are plain minecraft:player now and have no
    # such variable: guard the read (idempotent), or every armored player logs a Molang error each frame
    for f in sorted(pack.rglob("attachables/fb_armor/*.json")):
        t = f.read_text(encoding="utf-8")
        u = t.replace("(c.owning_entity->v.fbnoarmor ?? 0.0)", "\0").replace("c.owning_entity->v.fbnoarmor", "(c.owning_entity->v.fbnoarmor ?? 0.0)").replace("\0", "(c.owning_entity->v.fbnoarmor ?? 0.0)")
        if u != t:
            dst = backup / f.relative_to(pack)
            if not dst.exists():
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(str(f), str(dst))
            json.loads(u)
            f.write_text(u, encoding="utf-8")
            done.append(str(f.relative_to(pack)))
    # the avatar's entity is drawn in third person only, and nothing keeps variable.is_first_person / map_face_icon
    # current on it any more (the game's player renderer did): a stale 1 from the first-person arm pass hid the whole
    # avatar. Constants (idempotent).
    for f in sorted(pack.rglob("entity/" + ENTITY_FILE)):
        t = f.read_text(encoding="utf-8")
        u = t
        for v in ("is_first_person", "map_face_icon"):
            u = u.replace(f"variable.{v} = variable.{v} ?? 0;", f"variable.{v} = 0.0;")
        if u != t:
            dst = backup / f.relative_to(pack)
            if not dst.exists():
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(str(f), str(dst))
            json.loads(u)
            f.write_text(u, encoding="utf-8")
            done.append(str(f.relative_to(pack)))
    # a pack migrated before the root copy was kept: the first subpack in the manifest (the default avatar) fills it
    if subs and not (pack / "entity" / ENTITY_FILE).is_file():
        order = [sp.get("folder_name") for sp in json.loads((pack / "manifest.json").read_text(encoding="utf-8")).get("subpacks", [])]
        for name in order:
            src = pack / "subpacks" / str(name) / "entity" / ENTITY_FILE
            if src.is_file():
                (pack / "entity").mkdir(exist_ok=True)
                shutil.copy2(str(src), str(pack / "entity" / ENTITY_FILE))
                done.append("entity/" + ENTITY_FILE + " (from subpack " + str(name) + ")")
                break
    mf = pack / "manifest.json"
    m = json.loads(mf.read_text(encoding="utf-8"))
    if m["header"].get("version", [0, 0, 0]) < VERSION:
        m["header"]["version"] = VERSION
        for mod in m.get("modules", []):
            mod["version"] = VERSION
        mf.write_text(json.dumps(m, indent=1), encoding="utf-8")
    return done


if __name__ == "__main__":
    pack = Path(sys.argv[1])
    backup = Path(sys.argv[2]) if len(sys.argv) > 2 else pack.parent / "_fb_backup" / "own-renderer"
    out = convert(pack, backup)
    left = [str(p.relative_to(pack)) for p in pack.rglob("player.entity.json")]
    print("wrote", out or "nothing (already 0.3)", "| minecraft:player overrides left:", left or "none", "| old files in", backup)
