#!/usr/bin/env python3
"""Writes the emote player into packs/BFCosmetics (see docs/EMOTES.md):
  entity/bf_emote_player.entity.json         bf:emote_player, only the emoting local player is drawn through it
  models/entity/bf_emote.geo.json            slim + wide rubber body: 73 one-pixel slices, one bone each, pivots at 0
  animations/bf_emote.animation.json         every slice's rotation / position / scale = v.bfe<i>rx.. (the DLL writes them)
  render_controllers/bf_emote.render_controllers.json
Slice order = bones.json = the order inside a .bfemote file = the <i> in the variable names.
Bedrock file axes: x = character's left, y = up, front = -z."""
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent
PACK = HERE.parent.parent / "packs" / "BFCosmetics"
ORDER = json.loads((HERE / "bones.json").read_text())
NT = 24  # torso slices (half a pixel each)
# part: base uv (u, v), overlay uv (u, v), width, depth
UV = {"body": ((16, 16), (16, 32), 8, 4), "leg.R": ((0, 16), (0, 32), 4, 4), "leg.L": ((16, 48), (0, 48), 4, 4),
      "arm.R": ((40, 16), (40, 32), 0, 4), "arm.L": ((32, 48), (48, 48), 0, 4), "head": ((0, 0), (32, 0), 8, 8)}
VAR = ("rx", "ry", "rz", "px", "py", "pz", "sx", "sy", "sz")


def split(key):
    if key == "head":
        return "head", -1
    part, row = key.rsplit(".", 1)
    return part, int(row)


def dims(part, arm):
    _, _, w, d = UV[part]
    return (w or arm), d, (8 if part == "head" else 0.5 if part == "body" else 1)


def face(u, v, w, h):
    return {"uv": [u, v], "uv_size": [w, h]}


def cube(part, row, arm, overlay):
    (u, v) = UV[part][1 if overlay else 0]
    w, d, h = dims(part, arm)
    if part == "head":
        r, first, last = v + 8, True, True
    elif part == "body":
        r, first, last = v + d + (NT - 1 - row) * 0.5, row == NT - 1, row == 0
    else:
        r, first, last = v + d + row, row == 0, row == 11
    infl = (0.5 if part == "head" else 0.25) if overlay else 0.0
    # the wide arm grows outwards: the baked centre is the slim arm's
    sx = 0.5 if arm == 4 and part == "arm.L" else -0.5 if arm == 4 and part == "arm.R" else 0.0
    yi = infl if part == "head" else 0.0
    f = {"north": face(u + d, r, w, h), "south": face(u + 2 * d + w, r, w, h), "east": face(u, r, d, h), "west": face(u + d + w, r, d, h)}
    if not overlay or part == "head":
        # a slice's own top / bottom (seen in a bend) continue its front row; the real ends use the skin's end faces
        f["up"] = face(u + d, v, w, d) if first else face(u + d, r, w, h)
        f["down"] = face(u + d + w, v + d, w, -d) if last else face(u + d, r, w, h)
    return {"origin": [-w / 2 - infl + sx, -h / 2 - yi, -d / 2 - infl], "size": [w + 2 * infl, h + 2 * yi, d + 2 * infl], "uv": f}


def geometry(name, arm):
    bones = [{"name": "bfe_root", "pivot": [0, 0, 0]}]
    for i, key in enumerate(ORDER):
        part, row = split(key)
        bones.append({"name": f"bfe_{i}", "parent": "bfe_root", "pivot": [0, 0, 0],
                      "cubes": [cube(part, row, arm, False), cube(part, row, arm, True)]})
    return {"description": {"identifier": name, "texture_width": 64, "texture_height": 64, "visible_bounds_width": 8,
                            "visible_bounds_height": 6, "visible_bounds_offset": [0, 1.5, 0]}, "bones": bones}


def rest(key):
    """centre of the slice on a player standing still (before the DLL's first write reaches the animation)"""
    part, row = split(key)
    if part == "head":
        return 0, 28, 0
    if part == "body":
        return 0, 12.25 + row * 0.5, 0
    side = -1 if part.endswith("R") else 1
    return (side * 2, 11.5 - row, 0) if part.startswith("leg") else (side * 5.5, 23.5 - row, 0)


def main():
    def put(rel, data):
        p = PACK / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(json.dumps(data, indent=1) + "\n")

    put("models/entity/bf_emote.geo.json", {"format_version": "1.12.0", "minecraft:geometry": [
        geometry("geometry.bf_emote_slim", 3), geometry("geometry.bf_emote_wide", 4)]})

    bones = {}
    for i, key in enumerate(ORDER):
        r = rest(key)
        bones[f"bfe_{i}"] = {"rotation": [f"v.bfe{i}r{a} ?? 0.0" for a in "xyz"],
                             "position": [f"v.bfe{i}p{a} ?? {float(r[k])}" for k, a in enumerate("xyz")],
                             "scale": [f"v.bfe{i}s{a} ?? 1.0" for a in "xyz"]}
    # the body trails up to 50 degrees behind where you look: turn the dancer by the difference, so it faces the camera
    bones["bfe_root"] = {"rotation": [0.0, "query.target_y_rotation", 0.0]}
    # worn armour, elytra and held items hang on the vanilla bones: shrunk away while the rubber body dances
    for b in ("head", "body", "rightArm", "leftArm", "rightLeg", "leftLeg"):
        bones[b] = {"scale": [0.0, 0.0, 0.0]}
    for b in ("rightItem", "leftItem"):
        bones[b] = {"scale": [0.0, 0.0, 0.0]}
    bones["root"] = {"position": [0.0, -2000.0, 0.0]}   # and out of sight: a shrunk held sword still showed by the feet
    put("animations/bf_emote.animation.json", {"format_version": "1.8.0", "animations": {
        "animation.bf_emote.drive": {"loop": True, "bones": bones}}})

    rc = lambda geo: {"geometry": geo, "materials": [{"*": "Material.default"}], "textures": ["Texture.default"]}
    put("render_controllers/bf_emote.render_controllers.json", {"format_version": "1.8.0", "render_controllers": {
        "controller.render.bf_emote.slim": rc("Geometry.emote_slim"),
        "controller.render.bf_emote.wide": rc("Geometry.emote_wide"),
        # Bedrock only poses a geometry some controller uses: keeps the vanilla bones alive for what hangs on them
        "controller.render.bf_emote.vanilla_bones": {**rc("Geometry.default"), "part_visibility": [{"*": False}]}}})

    zero = ["attack_time", "player_x_rotation", "item_use_normalized", "melee_spear_equipped", "gliding_speed_value",
            "first_person_item_rotation_factor", "is_holding_right", "hand_bob", "tcos0"]
    put("entity/bf_emote_player.entity.json", {"format_version": "1.10.0", "minecraft:client_entity": {"description": {
        "identifier": "bf:emote_player",
        "materials": {"default": "entity_alphatest", "cape": "entity_alphatest", "animated": "player_animated", "spectator": "player_spectator"},
        "textures": {"default": "textures/entity/bf_emote_skin", "cape": "textures/entity/cape_invisible"},   # the DLL paints your skin on it
        "geometry": {"default": "geometry.humanoid.custom", "cape": "geometry.cape",
                     "emote_slim": "geometry.bf_emote_slim", "emote_wide": "geometry.bf_emote_wide"},
        "scripts": {
            "scale": "0.9375",
            "pre_animation": ["variable.is_first_person = 0.0;", "variable.map_face_icon = 0.0;",
                              "variable.helmet_layer_visible = 1.0;", "variable.leg_layer_visible = 1.0;",
                              "variable.boot_layer_visible = 1.0;", "variable.chest_layer_visible = 1.0;"]
                             + [f"variable.{v} = variable.{v} ?? 0.0;" for v in zero],
            "animate": ["drive"]},
        "animations": {"drive": "animation.bf_emote.drive"},
        "render_controllers": [{"controller.render.bf_emote.slim": "(v.bfe_wide ?? 0.0) < 0.5"},
                               {"controller.render.bf_emote.wide": "(v.bfe_wide ?? 0.0) >= 0.5"},
                               "controller.render.bf_emote.vanilla_bones"],
        "enable_attachables": True}}})

    import struct
    import zlib
    side, px = 128, bytes([92, 84, 110, 255])   # the placeholder the DLL paints over (same size = in place)
    raw = b"".join(b"\0" + px * side for _ in range(side))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    tex = PACK / "textures/entity/bf_emote_skin.png"
    tex.parent.mkdir(parents=True, exist_ok=True)
    tex.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", side, side, 8, 6, 0, 0, 0))
                    + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))

    mf = PACK / "manifest.json"
    m = json.loads(mf.read_text())
    m["header"]["version"] = m["modules"][0]["version"] = [0, 2, 0]
    m["header"]["description"] = "Bedrock Forge 3D cosmetics by Novak: Knives and Emotes (switched in the Right Shift menu, Cosmetics tab)"
    mf.write_text(json.dumps(m, indent=2))
    print(len(ORDER), "slices;", len(bones), "animated bones; variables per frame", len(ORDER) * len(VAR))


if __name__ == "__main__":
    main()
