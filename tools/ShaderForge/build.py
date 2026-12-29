#!/usr/bin/env python3
"""ShaderForge - build a Bedrock Forge shaderpack from HLSL + the game's own materials.

  python build.py <game materials dir> <pack dir: shaders/src/<Pack>> -o <out>/<Pack>

A pack source folder contains <Material>/<Pass>.Fragment.hlsl (or <Material>/Fragment.hlsl for every pass).
The HLSL body is written against semantic names (see shaders/src/README.md); ShaderForge:
  1. loads the vanilla <Material>.material.bin (lazurite + 1.26 layout fix, lz.py)
  2. for every variant of that pass, reads the vanilla SM6.0 / SM6.5 fragment's input signature (dxc -dumpbin)
  3. generates the matching input struct (same elements, order, interpolation), compiles with dxc, and keeps the
     result ONLY if the compiled signature (name, index, mask, register) equals vanilla - otherwise that variant
     stays vanilla, so a pack can never break pipeline linkage
  4. packs the material and writes <out>/renderer/materials/<Material>.material.bin
SM4.0 / SM5.0 (D3D11) blobs are left vanilla.
"""
from __future__ import annotations
import argparse, os, re, subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import lz  # noqa: E402

DXC = os.environ.get("DXC", "/opt/dxc/bin/dxc")  # PC device shell: DXC=~/dxc/bin/dxc LD_LIBRARY_PATH=~/dxc/lib
PROFILES = {"Direct3D_SM60": "ps_6_3", "Direct3D_SM65": "ps_6_5"}
WIDTH = {"x": 1, "xy": 2, "xyz": 3, "xyzw": 4, "y": 1, "z": 1, "w": 1, "yz": 2, "zw": 2, "yzw": 3}


def signature(blob: bytes):
    with tempfile.NamedTemporaryFile(suffix=".dxil", delete=False) as f:
        f.write(blob); path = f.name
    out = subprocess.run([DXC, "-dumpbin", path], capture_output=True, text=True).stdout
    rows, interp, sec = [], {}, None
    for line in out.splitlines():
        if line.startswith("; Input signature:"): sec = "in" if sec is None else "in2"
        elif line.startswith("; Output signature:"): sec = "out" if sec == "in" else "out2"
        m = re.match(r";\s+(\w+)\s+(\d+)\s+(\w+)\s+(\d+)\s+(\w+)\s+(\w+)", line)
        if m and sec == "in":
            rows.append((m[1], int(m[2]), m[3], int(m[4]), m[5]))
        m2 = re.match(r";\s+(\w+)\s+(\d+)\s+([a-z]+(?:\s[a-z]+)?)\s*$", line)
        if m2 and sec == "in2":
            interp[(m2[1], int(m2[2]))] = m2[3]
    shader_model = re.search(r'!"ps", i32 (\d), i32 (\d)', out)
    return rows, interp, shader_model and f"{shader_model[1]}_{shader_model[2]}"


def vsignature(blob: bytes):
    """Vertex stage: (input rows, output rows, output interp modes, output element order, shader model)."""
    with tempfile.NamedTemporaryFile(suffix=".dxil", delete=False) as f:
        f.write(blob); path = f.name
    out = subprocess.run([DXC, "-dumpbin", path], capture_output=True, text=True).stdout
    ins, outs, interp, order, sec = [], [], {}, [], 0
    for line in out.splitlines():
        if line.startswith("; Input signature:"): sec += 1; part = "in"
        elif line.startswith("; Output signature:"): part = "out"
        elif line.startswith("; Buffer Definitions") or line.startswith("; Pipeline Runtime"): part = None
        else:
            m = re.match(r";\s+(\w+)\s+(\d+)\s+(\w+)\s+(\d+)\s+(\w+)\s+(\w+)", line)
            if m and sec == 1: (ins if part == "in" else outs).append((m[1], int(m[2]), m[3], int(m[4]), m[5]))
            m2 = re.match(r";\s+(\w+)\s+(\d+)\s+([a-z]+(?:\s[a-z]+)?)?\s*$", line)
            if m2 and sec == 2 and part == "out" and m2[1] not in ("Name",):
                order.append((m2[1], int(m2[2]))); interp[(m2[1], int(m2[2]))] = m2[3] or "linear"
    sm = re.search(r'!"vs", i32 (\d), i32 (\d)', out)
    return ins, outs, interp, order, sm and f"{sm[1]}_{sm[2]}"


def vstructs(ins, outs, interp, order):
    fi = [f"    float{WIDTH.get(m, 4) if WIDTH.get(m, 4) > 1 else ''} {n.lower()}{i} : {n}{i};" for n, i, m, _r, _s in ins]
    fo = []
    for n, i, m, _r, _s in sorted(outs, key=lambda r: order.index((r[0], r[1]))):
        if n == "SV_Position": fo.append("    float4 position : SV_Position;"); continue
        q = {"centroid": "centroid ", "nointerpolation": "nointerpolation ", "noperspective": "noperspective "}.get(interp.get((n, i), "linear"), "")
        w = WIDTH.get(m, 4)
        fo.append(f"    {q}float{w if w > 1 else ''} {n.lower()}{i} : {n}{i};")
    return "struct VSIn {\n" + "\n".join(fi) + "\n};\nstruct VSOut {\n" + "\n".join(fo) + "\n};\n"


def compile_vertex(body, blob, profile, defines, workdir: Path):
    ins, outs, interp, order, _ = vsignature(blob)
    src = vstructs(ins, outs, interp, order) + body
    defs = [f"-D{d}" for d in defines] + [f"-DHAS_OUT_{n}{i}=1" for n, i, *_ in outs] + [f"-DHAS_IN_{n}{i}=1" for n, i, *_ in ins]
    vm, vb = layout(blob)
    for packing in ([], ["-pack-optimized"]):
        hl = workdir / "vv.hlsl"; hl.write_text(src)
        out = workdir / "vv.dxil"
        r = subprocess.run([DXC, "-T", profile, "-E", "main", "-O3", *packing, *defs, "-Fo", str(out), str(hl)], capture_output=True, text=True)
        if r.returncode != 0: return None, r.stderr[-600:]
        gi, go, _, _, _ = vsignature(out.read_bytes())
        if [(a, b, c, d) for a, b, c, d, _ in gi] == [(a, b, c, d) for a, b, c, d, _ in ins] and \
           [(a, b, c, d) for a, b, c, d, _ in go] == [(a, b, c, d) for a, b, c, d, _ in outs]:
            mem, bind = layout(out.read_bytes())
            vn = {n: o for n, o in vm}
            bad = {(n, o) for n, o in mem if vn.get(n) != o}
            if bad: return None, f"vertex cbuffer layout differs: {sorted(bad)[:3]}"
            if not bind <= vb: return None, f"vertex bindings differ: {sorted(bind - vb)[:3]}"
            return out.read_bytes(), None
    return None, "vertex signature mismatch"


def struct_for(rows, interp, order):
    fields = []
    for name, idx, mask, _reg, sysv in sorted(rows, key=lambda r: order.index((r[0], r[1]))):
        if name == "SV_Position":
            fields.append("    float4 position : SV_Position;"); continue
        mode = interp.get((name, idx), "linear")
        q = {"centroid": "centroid ", "nointerpolation": "nointerpolation ", "noperspective": "noperspective "}.get(mode, "")
        n = WIDTH.get(mask, 4)
        fields.append(f"    {q}float{n if n > 1 else ''} {name.lower()}{idx} : {name}{idx};")
    return "struct PSIn {\n" + "\n".join(fields) + "\n};\n"


def layout(blob: bytes):
    """cbuffer members (name, offset) and resource bindings (name, register) from the reflection dump."""
    with tempfile.NamedTemporaryFile(suffix=".dxil", delete=False) as f:
        f.write(blob); path = f.name
    out = subprocess.run([DXC, "-dumpbin", path], capture_output=True, text=True).stdout
    members, binds = set(), set()
    for line in out.splitlines():
        m = re.match(r";\s+(?:column_major\s+)?[\w]+\s+(\w+)(?:\[\d+\])?;\s*;\s*Offset:\s*(\d+)", line)
        if m: members.add((m[1], int(m[2])))
        b = re.match(r";\s+(\w+)\s+(cbuffer|sampler|texture|UAV)\s+\S+\s+\S+\s+\S+\s+(\w+)\s+\d+", line)
        if b: binds.add((b[1], b[3]))
    return members, binds


def element_order(blob: bytes):
    # element (= loadInput id) order comes from the second, interpolation-mode table
    with tempfile.NamedTemporaryFile(suffix=".dxil", delete=False) as f:
        f.write(blob); path = f.name
    out = subprocess.run([DXC, "-dumpbin", path], capture_output=True, text=True).stdout
    order, sec = [], 0
    for line in out.splitlines():
        if line.startswith("; Input signature:"): sec += 1
        if line.startswith("; Output signature:") and sec == 2: break
        m = re.match(r";\s+(\w+)\s+(\d+)\s+([a-z]+(?:\s[a-z]+)?)\s*$", line)
        if m and sec == 2: order.append((m[1], int(m[2])))
    return order


EXTRA_TYPES = {"vec4": (18, 1), "mat4": (20, 4)}  # bgfx type_bits (|0x10 = fragment) and register count


def cbuffer_size(blob: bytes) -> int:
    with tempfile.NamedTemporaryFile(suffix=".dxil", delete=False) as f:
        f.write(blob); path = f.name
    out = subprocess.run([DXC, "-dumpbin", path], capture_output=True, text=True).stdout
    m = re.search(r"\}\s*FragmentUniforms;\s*;\s*Offset:\s*\d+\s+Size:\s*(\d+)", out)
    return int(m[1]) if m else 0


def add_extra_uniforms(bgfx, blob: bytes, extra: dict) -> list:
    """Uniforms the pack asked for with `// @uniform <Name> vec4|mat4` (material uniforms such as ViewPositionAndTime,
    or bgfx predefined ones such as u_viewTexel / u_invView): bgfx fills any uniform a shader's table lists, so the
    compiled cbuffer members are appended to the fragment shader's uniform table (E-025)."""
    if not extra: return []
    import lazurite.material.shader_pass.bgfx_shader as bs
    mem, _ = layout(blob)
    have = {u.name for u in bgfx.uniforms}
    added = []
    for name, off in sorted(mem, key=lambda x: x[1]):
        if name in extra and name not in have:
            tb, rc = EXTRA_TYPES[extra[name]]
            u = bs.BgfxUniform(); u.name, u.type_bits, u.count, u.reg_index, u.reg_count = name, tb, 0, off, rc
            # samplers must stay last in the table; insert before the first sampler
            idx = next((i for i, x in enumerate(bgfx.uniforms) if x.type_bits & 0x20), len(bgfx.uniforms))
            bgfx.uniforms.insert(idx, u); added.append(name)
    bgfx.size = max(bgfx.size, cbuffer_size(blob))
    return added


def compile_variant(body: str, rows, interp, order, profile, defines, workdir: Path, vanilla_layout=None, extra=None):
    src = struct_for(rows, interp, order) + body
    have = {f"{n}{i}" for n, i, *_ in rows}
    defs = [f"-D{d}" for d in defines] + [f"-DHAS_{h}=1" for h in have]
    for packing in ([], ["-pack-optimized"]):
        hl = workdir / "v.hlsl"; hl.write_text(src)
        out = workdir / "v.dxil"
        if os.environ.get("SF_KEEP"):   # SF_KEEP=<dir>: keep every variant's source and flags (to count instructions, or to look at one in dxc)
            keep = Path(os.environ["SF_KEEP"]); keep.mkdir(parents=True, exist_ok=True)
            n = len(list(keep.glob("*.hlsl")))
            (keep / f"{n:03d}.hlsl").write_text(src); (keep / f"{n:03d}.args").write_text(" ".join(["-T", profile, "-E", "main", "-O3", *packing, *defs]))
        r = subprocess.run([DXC, "-T", profile, "-E", "main", "-O3", *packing, *defs, "-Fo", str(out), str(hl)],
                           capture_output=True, text=True)
        if r.returncode != 0:
            return None, r.stderr[-600:]
        got, _, _ = signature(out.read_bytes())
        if [(n, i, m, g) for n, i, m, g, _ in got] == [(n, i, m, g) for n, i, m, g, _ in rows]:
            if vanilla_layout is not None:
                mem, bind = layout(out.read_bytes())
                vm, vb = vanilla_layout
                extra = extra or {}
                vnames = {n: o for n, o in vm}
                bad = {(n, o) for n, o in mem if n not in extra and vnames.get(n) != o}
                if bad: return None, f"cbuffer layout differs: {sorted(bad)[:3]}"
                okb = vb | ({("FragmentUniforms", "cb1")} if extra else set())
                if not bind <= okb: return None, f"bindings differ: {sorted(bind - okb)[:3]}"
            return out.read_bytes(), None
    return None, "signature mismatch"



# ---- Bedrock Forge impact frames (Fancy): the BedrockForgeImpact BP pushes the "bf:impact" fog (#FF00FF) for the
# length of the frame; every fragment that can see FogColor turns white, actors showing the red hurt overlay turn
# black. Ratio test (g ~ 0, r ~ b) so the game's day/night dimming of the fog colour doesn't matter.
IMPACT_WRAP = """
// The game fades fog colours over ~0.5 s, so detect the fog HEADING to magenta: red and blue both clearly above green.
// Normal fog never has that (sky blue: g > r; sunset: b < g; rain grey: r~g~b; End #0B080C: ratio 0.26 < 0.3).
bool bfImpactOn(float3 f) { float hi = max(f.r, f.b); return hi > 0.005 && (min(f.r, f.b) - f.g) > 0.3 * hi; }
float4 main(PSIn i) : SV_Target {
    float4 c = bf_pack_main(i);
    if (bfImpactOn(FogColor.rgb)) {
#ifdef BF_IMPACT_ACTOR
        bool hurt = OverlayColor.a > 0.05 && OverlayColor.r > 0.4 && OverlayColor.g < 0.35 && OverlayColor.b < 0.35;
        c.rgb = hurt ? float3(0.0, 0.0, 0.0) : float3(1.0, 1.0, 1.0);
#else
        c.rgb = float3(1.0, 1.0, 1.0);
#endif
    }
    return c;
}
"""


def impact_wrap(text: str, material: str) -> str:
    if not re.search(r"\bFogColor\s*;", text): return text
    if material.startswith("Actor") and not re.search(r"\bOverlayColor\s*;", text): return text
    text = re.sub(r"\bfloat4\s+main\s*\(", "float4 bf_pack_main(", text, count=1)
    return ("#define BF_IMPACT_ACTOR 1\n" if material.startswith("Actor") else "") + text + IMPACT_WRAP


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--impact", action="store_true"); ap.add_argument("-D", "--define", action="append", default=[], help="NAME=VALUE, prepended as #define to every shader of the pack"); ap.add_argument("materials", type=Path); ap.add_argument("pack", type=Path); ap.add_argument("-o", "--out", type=Path, required=True)
    a = ap.parse_args(argv)
    outdir = a.out / "renderer" / "materials"; outdir.mkdir(parents=True, exist_ok=True)
    common = (a.pack / "common.hlsli").read_text() if (a.pack / "common.hlsli").exists() else ""
    # -D NAME=VALUE: one source, several packs (e.g. LyricsLight Soft / Extreme)
    common = "".join(f"#define {d.split('=', 1)[0]} {d.split('=', 1)[1] if '=' in d else '1'}\n" for d in a.define) + common
    report = []
    for mat_dir in sorted(p for p in a.pack.iterdir() if p.is_dir()):
        name = mat_dir.name
        vanilla = a.materials / f"{name}.material.bin"
        if not vanilla.exists(): report.append(f"{name}: no vanilla material"); continue
        mat = lz.load(str(vanilla))
        replaced = kept = vreplaced = 0
        with tempfile.TemporaryDirectory() as td:
            for p in mat.passes:
                src = mat_dir / f"{p.name}.Fragment.hlsl"
                if not src.exists(): src = mat_dir / "Fragment.hlsl"
                has_frag = src.exists()
                text = src.read_text() if has_frag else "// @only __no_fragment__=1"
                # `// @include <file>` pastes another file from the material folder (shared bodies for per-pass files)
                text = re.sub(r"//\s*@include\s+(\S+)", lambda m: (mat_dir / m[1]).read_text(), text)
                only = dict(m.split("=", 1) for m in re.findall(r"//\s*@only\s+(\S+=\S+)", text))
                extra = dict(re.findall(r"//\s*@uniform\s+(\w+)\s+(vec4|mat4)", common + text))
                body = common + text
                if a.impact and has_frag: body = impact_wrap(body, name)
                vsrc = mat_dir / f"{p.name}.Vertex.hlsl"
                if not vsrc.exists(): vsrc = mat_dir / "Vertex.hlsl"
                vtext = None
                if vsrc.exists():
                    vtext = re.sub(r"//\s*@include\s+(\S+)", lambda m: (mat_dir / m[1]).read_text(), vsrc.read_text())
                    vonly = dict(m.split("=", 1) for m in re.findall(r"//\s*@only\s+(\S+=\S+)", vtext))
                for v in p.variants:
                    flags = getattr(v, "flags", {}) or {}
                    if vtext is not None and all(str(flags.get(k)) == val for k, val in vonly.items()):
                        vdefs = [f"PASS_{p.name.upper()}=1"] + [f"FLAG_{k.upper()}_{str(val).upper()}=1" for k, val in flags.items()]
                        for s in v.shaders:
                            if s.stage.name != "Vertex" or s.platform.name not in PROFILES: continue
                            vblob = s.bgfx_shader.shader_bytes
                            vsm = vsignature(vblob)[4]
                            vnew, verr = compile_vertex(common + vtext, vblob, f"vs_{vsm}" if vsm else "vs_6_0", vdefs, Path(td))
                            if vnew is None:
                                report.append(f"{name}/{p.name} {flags} {s.platform.name} VERTEX: kept vanilla ({verr.strip().splitlines()[-1] if verr else ''})")
                            else:
                                s.bgfx_shader.shader_bytes = vnew; vreplaced += 1
                    if any(str(flags.get(k)) != v for k, v in only.items()): kept += 1; continue
                    defines = [f"PASS_{p.name.upper()}=1"] + [f"FLAG_{k.upper()}_{str(val).upper()}=1" for k, val in flags.items()]
                    for s in v.shaders:
                        if s.stage.name != "Fragment" or s.platform.name not in PROFILES: continue
                        blob = s.bgfx_shader.shader_bytes
                        rows, interp, sm = signature(blob)
                        order = element_order(blob)
                        new, err = compile_variant(body, rows, interp, order, f"ps_{sm}" if sm else PROFILES[s.platform.name], defines, Path(td), layout(blob), extra)
                        if new is None:
                            kept += 1
                            report.append(f"{name}/{p.name} {flags} {s.platform.name}: kept vanilla ({err.strip().splitlines()[-1] if err else ''})")
                            continue
                        s.bgfx_shader.shader_bytes = new
                        add_extra_uniforms(s.bgfx_shader, new, extra)
                        replaced += 1
        lz.save(mat, str(outdir / f"{name}.material.bin"))
        report.append(f"{name}: {replaced} fragment blobs replaced, {kept} kept vanilla" + (f", {vreplaced} vertex blobs replaced" if vreplaced else ""))
    (a.out / "BUILD_REPORT.txt").write_text("\n".join(report) + "\n")
    print("\n".join(r for r in report if "kept vanilla (" not in r))
    bad = [r for r in report if "kept vanilla (" in r]
    if bad: print(f"{len(bad)} variants kept vanilla, see BUILD_REPORT.txt; first: {bad[0]}")


if __name__ == "__main__":
    main()
