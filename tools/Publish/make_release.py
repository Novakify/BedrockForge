#!/usr/bin/env python3
"""Put a Bedrock Forge release folder together (and zip it).

  make_release.py --bf <builds commit> --rf <worldfx-rf-builds commit> --shaderpacks <dir> --out <dir> [--name 0.9.0-beta1]

Takes the two published builds from GitHub (the exact commits given - check BUILD_INFO.txt says they come from the
live branches), the built shader packs from a folder (ShaderForge output: mods/BedrockForgeCore/shaderpacks of a
working install, or a fresh build), and writes

  <out>/BedrockForge-<name>/
      Install Bedrock Forge.bat, Install-BedrockForge.ps1, README.txt
      mods/BedrockForgeCore/      DLL, manifest, resources, shaderpacks (no debug packs), loadouts
      mods/RendererFoundation/    DLL, manifest, LICENSE, NOTICE.md
      packs/resource/<pack>, packs/behavior/<pack>

No .pdb, no test or debug packs. Needs only python3 and network access to github.com.
"""
from __future__ import annotations
import argparse, json, shutil, sys, urllib.request, zipfile
from pathlib import Path

REPO = "Novakify/BedrockForge"
SKIP_PACKS = ("Debug", "ImpactOnly")          # shader packs that are tools, not looks
HERE = Path(__file__).resolve().parent


def get(url: str) -> bytes:
    req = urllib.request.Request(url, headers={"User-Agent": "bf-release"})
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read()


_zips: dict[str, zipfile.ZipFile] = {}


def archive(sha: str) -> zipfile.ZipFile:
    """the whole commit as one zip (one download instead of one per file)"""
    if sha not in _zips:
        import io
        _zips[sha] = zipfile.ZipFile(io.BytesIO(get(f"https://github.com/{REPO}/archive/{sha}.zip")))
    return _zips[sha]


def fetch(sha: str, want, dest: Path, strip: str = "") -> int:
    n = 0
    z = archive(sha)
    for e in z.infolist():
        if e.is_dir(): continue
        p = e.filename.split("/", 1)[1]          # drop the archive's top folder
        if not want(p): continue
        out = dest / p[len(strip):]
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(z.read(e)); n += 1
    return n


def pack_kind(folder: Path) -> str:
    man = json.loads((folder / "manifest.json").read_text(encoding="utf-8-sig"))
    kinds = {m.get("type") for m in man.get("modules", [])}
    return "behavior" if kinds & {"data", "script"} else "resource"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bf", required=True); ap.add_argument("--rf", required=True)
    ap.add_argument("--shaderpacks", type=Path, required=True); ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--name", default="beta"); ap.add_argument("--no-zip", action="store_true")
    a = ap.parse_args()
    root = a.out / f"BedrockForge-{a.name}"
    if root.exists(): sys.exit(f"{root} exists: pick another --name or move it away")
    tmp = a.out / f".bf-{a.name}.tmp"; shutil.rmtree(tmp, ignore_errors=True)
    core = root / "mods" / "BedrockForgeCore"; rf = root / "mods" / "RendererFoundation"

    info = {"bf": get(f"https://raw.githubusercontent.com/{REPO}/{a.bf}/BUILD_INFO.txt").decode().strip(),
            "rf": get(f"https://raw.githubusercontent.com/{REPO}/{a.rf}/BUILD_INFO.txt").decode().strip()}
    print("client:  ", info["bf"]); print("renderer:", info["rf"])

    n = fetch(a.bf, lambda p: p.startswith("BedrockForgeCore/") and not p.endswith(".pdb"), root / "mods")
    print(f"  mods/BedrockForgeCore: {n} files")
    n = fetch(a.rf, lambda p: (p.startswith("RendererFoundation/") and not p.endswith(".pdb")), root / "mods")
    fetch(a.rf, lambda p: p in ("LICENSE", "NOTICE.md"), rf)
    print(f"  mods/RendererFoundation: {n} files + licence")

    fetch(a.bf, lambda p: p.startswith("packs/"), tmp)
    for folder in sorted((tmp / "packs").iterdir()):
        kind = pack_kind(folder)
        (root / "packs" / kind).mkdir(parents=True, exist_ok=True)
        shutil.move(str(folder), str(root / "packs" / kind / folder.name))
        print(f"  packs/{kind}/{folder.name}")
    shutil.rmtree(tmp, ignore_errors=True)

    took = []
    for sp in sorted(a.shaderpacks.iterdir()):
        if not sp.is_dir() or sp.name.startswith(SKIP_PACKS) or sp.name.startswith(("_", ".")): continue
        if not any(sp.rglob("*.material.bin")): continue
        shutil.copytree(sp, core / "shaderpacks" / sp.name); took.append(sp.name)
    print("  shader packs:", ", ".join(took) or "none")

    for f in ("Install Bedrock Forge.bat", "Install-BedrockForge.ps1"): shutil.copy2(HERE / f, root / f)
    shutil.copy2(HERE.parent.parent / "CREDITS.md", root / "CREDITS.md")
    (root / "README.txt").write_text(README.format(name=a.name, **info), encoding="utf-8", newline="\r\n")
    (root / "BUILD_INFO.txt").write_text(f"client: {info['bf']}\nrenderer: {info['rf']}\nshader packs: {', '.join(took)}\n")
    size = sum(f.stat().st_size for f in root.rglob("*") if f.is_file())
    print(f"folder: {root}  ({size / 1e6:.0f} MB)")
    if not a.no_zip:
        z = a.out / f"BedrockForge-{a.name}.zip"
        with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
            for f in sorted(root.rglob("*")):
                if f.is_file(): zf.write(f, f.relative_to(a.out))
        print(f"zip:    {z}  ({z.stat().st_size / 1e6:.0f} MB)")


README = """Bedrock Forge {name} (closed beta)

A client mod for Minecraft Bedrock 1.26.51 on Windows, run through LeviLauncher + LeviLamina.

INSTALL
  1. In LeviLauncher, have Minecraft 1.26.51 installed with LeviLamina (Mods page). Do not update the game.
  2. Close the game.
  3. Double-click "Install Bedrock Forge.bat" in this folder and follow it.
     Anything it replaces is moved to <your instance>\\_BedrockForge_backups (nothing is deleted).
  4. Start the game from LeviLauncher. Right Shift opens the Bedrock Forge menu.

REMOVE
  Open a terminal in this folder and run:   "Install Bedrock Forge.bat" -Uninstall

GOOD TO KNOW
  - This is a beta, tested on a small number of PCs. If the game crashes or freezes, send the newest files from
    <instance>\\logs\\crash and <instance>\\mods\\RendererFoundation\\logs (hang, rf_gpu_crash.txt).
  - Some modules change how fights look or feel (hitboxes, reach display, CPS cap). Servers have their own rules about
    client mods: check a server's rules before you turn those on there.
  - Renderer Foundation is a fork of BetterRenderDragon under the GNU AGPL v3: its licence and notice are in
    mods\\RendererFoundation, and its source is in the project repository.

{bf}
{rf}
"""

if __name__ == "__main__":
    main()
