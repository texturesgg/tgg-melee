#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline shader compiler for host/gfx: GLSL 450 -> SPIR-V, MSL, DXIL -> C header.

Enforces SDL3 GPU's resource set layout:
  Vertex:   set 0 = sampled/storage textures + storage buffers, set 1 = uniform buffers
  Fragment: set 2 = sampled/storage textures + storage buffers, set 3 = uniform buffers
"""

import argparse
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path


def run(cmd: list[str], cwd: Path | None = None) -> str:
    res = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    if res.returncode != 0:
        sys.stderr.write(f"command failed ({res.returncode}): {' '.join(cmd)}\n")
        if res.stdout:
            sys.stderr.write(res.stdout + "\n")
        if res.stderr:
            sys.stderr.write(res.stderr + "\n")
        sys.exit(res.returncode)
    return res.stdout


def c_ident(path: Path) -> str:
    return re.sub(r"[^A-Za-z0-9_]", "_", path.name)


def format_bytes(data: bytes) -> str:
    if not data:
        return "0"
    lines = []
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in chunk))
    return ",\n".join(lines)


def reflect_and_validate(spv: Path, stage: str, spirv_cross: str) -> dict:
    raw = run([spirv_cross, str(spv), "--reflect"])
    info = json.loads(raw)

    if stage == "vert":
        res_set, ubo_set = 0, 1
    elif stage == "frag":
        res_set, ubo_set = 2, 3
    else:
        raise ValueError(f"unsupported stage: {stage}")

    textures = info.get("textures", [])
    separate_images = info.get("separate_images", [])
    storage_images = info.get("images", [])
    ssbos = info.get("ssbos", [])
    ubos = info.get("ubos", [])

    if separate_images:
        raise ValueError(f"{spv.name}: use combined sampler2D, not separate images")

    for r in textures + storage_images + ssbos:
        if r.get("set", 0) != res_set:
            raise ValueError(
                f"{spv.name}: resource '{r['name']}' in set {r.get('set', 0)}, expected set {res_set}"
            )
    for r in ubos:
        if r.get("set", 0) != ubo_set:
            raise ValueError(
                f"{spv.name}: uniform buffer '{r['name']}' in set {r.get('set', 0)}, expected set {ubo_set}"
            )
        block_size = r.get("block_size", 0)
        # SDL3 GPU Vulkan backend caps push-uniform range at 4096 bytes
        # (SDL_gpu_vulkan.c UNIFORM_BUFFER_SIZE / push uniform range).
        if block_size <= 0 or block_size > 4096:
            raise ValueError(
                f"{spv.name}: uniform buffer '{r['name']}' block_size={block_size} out of (0, 4096]"
            )

    textures.sort(key=lambda r: r.get("binding", 0))
    storage_images.sort(key=lambda r: r.get("binding", 0))
    ssbos.sort(key=lambda r: r.get("binding", 0))
    ubos.sort(key=lambda r: r.get("binding", 0))

    return {
        "textures": textures,
        "storage_images": storage_images,
        "ssbos": ssbos,
        "ubos": ubos,
    }


def compile_one(
    src: Path,
    tmp: Path,
    glslang: str,
    spirv_cross: str,
    dxc: str,
    name_override: str | None = None,
    defines: list[str] | None = None,
) -> dict:
    ext = src.suffix.lstrip(".")
    if ext not in ("vert", "frag"):
        raise ValueError(f"unsupported shader extension: {src}")

    name = name_override if name_override else c_ident(src)
    spv_path = tmp / f"{name}.spv"
    msl_path = tmp / f"{name}.metal"
    hlsl_path = tmp / f"{name}.hlsl"
    dxil_path = tmp / f"{name}.dxil"

    # 1. GLSL 450 -> SPIR-V (Vulkan 1.0)
    glslang_cmd = [glslang, "-V", "--target-env", "vulkan1.0"]
    for d in (defines or []):
        glslang_cmd.append(f"-D{d}")
    glslang_cmd += ["-o", str(spv_path), str(src)]
    run(glslang_cmd)
    spv_bytes = spv_path.read_bytes()

    # 2. Reflect & validate SDL3 GPU binding rules
    refl = reflect_and_validate(spv_path, ext, spirv_cross)

    # 3. SPIR-V -> MSL (entry point renamed to main0 by spirv-cross)
    run([
        spirv_cross,
        str(spv_path),
        "--msl",
        "--msl-version",
        "20100",
        "--msl-decoration-binding",
        "--output",
        str(msl_path),
    ])
    msl_bytes = msl_path.read_bytes()

    # 4. SPIR-V -> HLSL SM 6.0 -> DXIL
    run([
        spirv_cross,
        str(spv_path),
        "--hlsl",
        "--shader-model",
        "60",
        "--hlsl-enable-compat",
        "--output",
        str(hlsl_path),
    ])
    dxc_profile = "vs_6_0" if ext == "vert" else "ps_6_0"
    run([dxc, "-T", dxc_profile, "-E", "main", "-Fo", str(dxil_path), str(hlsl_path)])
    dxil_bytes = dxil_path.read_bytes()

    return {
        "name": name,
        "source": src.name,
        "stage": ext,
        "spv": spv_bytes,
        "msl": msl_bytes,
        "dxil": dxil_bytes,
        "num_samplers": len(refl["textures"]),
        "num_storage_textures": len(refl["storage_images"]),
        "num_storage_buffers": len(refl["ssbos"]),
        "num_uniform_buffers": len(refl["ubos"]),
        "ubo_sizes": [
            (r.get("binding", 0), r["name"], int(r["block_size"]))
            for r in refl["ubos"]
        ],
    }


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--glslang", default="glslangValidator")
    ap.add_argument("--spirv-cross", default="spirv-cross")
    ap.add_argument("--dxc", default="dxc")
    ap.add_argument(
        "--variant",
        action="append",
        default=[],
        help="Extra shader variant as NAME=PATH:DEF1,DEF2",
    )
    ap.add_argument("shaders", nargs="+", type=Path)
    args = ap.parse_args()

    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        compiled = [
            compile_one(s, tmp, args.glslang, args.spirv_cross, args.dxc)
            for s in sorted(args.shaders)
        ]
        for spec in args.variant:
            vname, rest = spec.split("=", 1)
            vpath, vdefs = rest.split(":", 1)
            defs = [d for d in vdefs.split(",") if d]
            compiled.append(
                compile_one(
                    Path(vpath),
                    tmp,
                    args.glslang,
                    args.spirv_cross,
                    args.dxc,
                    name_override=vname,
                    defines=defs,
                )
            )

    lines = [
        "/* Generated by host/gfx/shaders/compile.py -- do not edit. */",
        "#ifndef TGG_GFX_SHADERS_H",
        "#define TGG_GFX_SHADERS_H",
        "",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        "typedef enum {",
        "    TGG_SHADER_STAGE_VERTEX = 0,",
        "    TGG_SHADER_STAGE_FRAGMENT = 1,",
        "} TggShaderStage;",
        "",
        "typedef struct {",
        "    const char* name;",
        "    TggShaderStage stage;",
        "    const char* entry;",
        "    const char* msl_entry;",
        "    const uint8_t* spv;",
        "    size_t spv_size;",
        "    const uint8_t* msl;",
        "    size_t msl_size;",
        "    const uint8_t* dxil;",
        "    size_t dxil_size;",
        "    uint32_t num_samplers;",
        "    uint32_t num_storage_textures;",
        "    uint32_t num_storage_buffers;",
        "    uint32_t num_uniform_buffers;",
        "} TggShaderBlob;",
        "",
    ]

    for c in compiled:
        n = c["name"]
        stage_enum = (
            "TGG_SHADER_STAGE_VERTEX"
            if c["stage"] == "vert"
            else "TGG_SHADER_STAGE_FRAGMENT"
        )
        lines.append(f"static const uint8_t tgg_shader_{n}_spv[] = {{")
        lines.append(format_bytes(c["spv"]))
        lines.append("};")
        lines.append(f"static const uint8_t tgg_shader_{n}_msl[] = {{")
        lines.append(format_bytes(c["msl"] + b"\x00"))
        lines.append("};")
        lines.append(f"static const uint8_t tgg_shader_{n}_dxil[] = {{")
        lines.append(format_bytes(c["dxil"]))
        lines.append("};")
        lines.append(f"static const TggShaderBlob tgg_shader_{n} = {{")
        lines.append(f'    .name = "{c["source"]}",')
        lines.append(f"    .stage = {stage_enum},")
        lines.append('    .entry = "main",')
        lines.append('    .msl_entry = "main0",')
        lines.append(f"    .spv = tgg_shader_{n}_spv,")
        lines.append(f"    .spv_size = {len(c['spv'])},")
        lines.append(f"    .msl = tgg_shader_{n}_msl,")
        lines.append(f"    .msl_size = {len(c['msl'])},")
        lines.append(f"    .dxil = tgg_shader_{n}_dxil,")
        lines.append(f"    .dxil_size = {len(c['dxil'])},")
        lines.append(f"    .num_samplers = {c['num_samplers']},")
        lines.append(f"    .num_storage_textures = {c['num_storage_textures']},")
        lines.append(f"    .num_storage_buffers = {c['num_storage_buffers']},")
        lines.append(f"    .num_uniform_buffers = {c['num_uniform_buffers']},")
        lines.append("};")
        for _binding, ubo_name, ubo_size in c["ubo_sizes"]:
            macro = re.sub(r"[^A-Za-z0-9_]", "_", f"TGG_UBO_{n}_{ubo_name}_SIZE").upper()
            lines.append(f"#define {macro} {ubo_size}u")
        lines.append("")

    lines.append("#endif /* TGG_GFX_SHADERS_H */")
    lines.append("")

    args.out.parent.mkdir(parents=True, exist_ok=True)
    content = "\n".join(lines)
    if args.out.exists() and args.out.read_text() == content:
        return
    args.out.write_text(content)


if __name__ == "__main__":
    main()
