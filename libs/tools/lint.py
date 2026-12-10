#!/usr/bin/env python3
import argparse
import pathlib
import re
import sys
import importlib.util

# (run with python -I, which leaves this folder off sys.path)
_spec = importlib.util.spec_from_file_location("deviations", pathlib.Path(__file__).with_name("deviations.py"))
deviations = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(deviations)

RULES = [
    ("no-a64-shims", re.compile(r"\b(fcvtzs|frecpe|frsqrte|frecps|frsqrts)\w*|\ba64::|\ba64_(arith|fused)\b"), "AArch64 shim not allowed"),
    ("no-port-hooks", re.compile(r"\b\w+(Hooks|Delegate)\b|Integration Hooks"), "porting hook/delegate artefact not allowed"),
    ("no-offsetof-pragma", re.compile(r"diagnostic\s+ignored\s+\"-Winvalid-offsetof\""), "-Wno-invalid-offsetof is a build flag (libs/meson.build), not a per-header pragma"),
]

RAW_ADDR_RE = re.compile(r"\b0x8[0-9a-fA-F]{7}\b")
NVN_PROCS_RE = re.compile(r'#include\s+"nvn/nvn_Procs\.h"')
NVN_PROCS_ALLOWED = {"src/gfx/gfx_NvnBackend.cpp", "include/nvn/nvn_Procs.h"}
NVN_BACKEND_RE = re.compile(r'#include\s+"nn/gfx/gfx_NvnBackend\.h"|\bNvnCommandBuffer\b|\bGetNvnBackend\b')
NVN_BACKEND_ALLOWED = {"src/gfx/gfx_NvnBackend.cpp", "include/nn/gfx/gfx_NvnBackend.h"}
NVN_ANY_RE = re.compile(r'#include\s+"nvn/|\bnvn::')
# The standard headers that a header under include/ does not read: thousands of lines each, which every translation
# unit including that header reads too. nn/util/util_MinMax.h, nn/util/util_Math.h and nn/os/os_Atomic.h stand in for
# the first four; a .cpp that needs the rest reads them itself. The headers that still read one, until it moves into
# their .cpp files:
HEAVY_STD_RE = re.compile(r'#\s*include\s*<(algorithm|atomic|bitset|cmath|math\.h|deque|functional|iterator|list|map|memory|'
                          r'mutex|set|string|string_view|unordered_map|vector)>')
HEAVY_STD_ALLOWED = {
    "include/agl/agl_DynamicTexturePlaces.h": {"mutex", "vector"},
    "include/gsys/gsys_VfxModuleFactory.h": {"string_view"},
    "include/nn/vfx/vfx_DrawModule.h": {"string_view"},
    "include/nn/vfx/vfx_EmitterInit.h": {"string_view"},
    "include/nn/vfx/vfx_GpuHeap.h": {"vector"},
    "include/nn/vfx/vfx_ModuleFactory.h": {"string_view"},
    "include/nn/vfx/vfx_Renderer.h": {"string_view"},
    "include/nn/vfx/vfx_Resource.h": {"string_view"},
    "include/nn/vfx/vfx_ResourceFile.h": {"string_view", "unordered_map", "vector"},
    "include/nn/vfx/vfx_System.h": {"string_view"},
    "include/nn/vfx/vfx_TemporaryBuffer.h": {"string_view"},
    "include/nn/vfx/vfx_ValueSource.h": {"string_view"},
}


def lint_sources(root: pathlib.Path) -> list[str]:
    errors: list[str] = []
    scan_dirs = [root / "include", root / "src"]
    for base in scan_dirs:
        if not base.exists():
            continue
        for path in sorted(base.rglob("*")):
            if path.suffix not in (".h", ".hpp", ".cpp"):
                continue
            rel = path.relative_to(root)
            for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
                for name, pattern, msg in RULES:
                    if pattern.search(line):
                        errors.append(f"{rel}:{lineno}: [{name}] {msg}")
                for m in RAW_ADDR_RE.finditer(line):
                    if m.group(0).lower() != "0x80000000":
                        errors.append(f"{rel}:{lineno}: [no-raw-addr] raw guest address {m.group(0)}")
                if rel.as_posix() not in NVN_PROCS_ALLOWED and NVN_PROCS_RE.search(line):
                    errors.append(f"{rel}:{lineno}: [no-direct-nvn-procs] route GPU calls through nn::gfx instead of nvn_Procs.h")
                if rel.as_posix() not in NVN_BACKEND_ALLOWED and NVN_BACKEND_RE.search(line):
                    errors.append(f"{rel}:{lineno}: [no-nvn-backend-in-callers] use backend-agnostic nn::gfx::CommandBuffer")
                in_gfx_or_nvn = rel.parts[1] in ("gfx", "nvn", "ounce") or rel.parts[:3] == ("include", "nn", "gfx")
                if not in_gfx_or_nvn and NVN_ANY_RE.search(line):
                    errors.append(f"{rel}:{lineno}: [no-nvn-outside-gfx] use nn::gfx instead of nvn")
                m = HEAVY_STD_RE.search(line) if rel.parts[0] == "include" else None
                if m and m.group(1) not in HEAVY_STD_ALLOWED.get(rel.as_posix(), set()):
                    errors.append(f"{rel}:{lineno}: [no-heavy-std-in-headers] <{m.group(1)}> in a header: every file that "
                                  "includes it reads it (util_MinMax.h, util_Math.h, os_Atomic.h; or include it in the .cpp)")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=pathlib.Path, required=True)
    parser.add_argument("--repo", type=pathlib.Path, help="the checkout: the deviations registry and its tags (deviations.py)")
    parser.add_argument("--write-stubs", action="store_true", help="rewrite stub_bodies.txt from the sources")
    args = parser.parse_args()

    errors = lint_sources(args.root)
    if args.repo is not None:
        errors += deviations.check(args.repo, write_stubs=args.write_stubs)
        # (the boundary's counts against tools/boundary/counts.tsv: none may grow; the ports map, games/oot/ports.tsv,
        # and its citations; the vtables against the game's image, games/oot/vtable_facts.tsv: docs/ports.md)
        for name in ("census", "ports", "vtables"):
            spec = importlib.util.spec_from_file_location(name, args.repo / f"tools/boundary/{name}.py")
            tool = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(tool)
            errors += tool.check(args.repo)

    if errors:
        for err in errors:
            print(err, file=sys.stderr)
        return 1

    print("lint: ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
