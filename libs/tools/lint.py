#!/usr/bin/env python3
import argparse
import pathlib
import re
import sys

RULES = [
    ("no-a64-shims", re.compile(r"\b(fcvtzs|frecpe|frsqrte|frecps|frsqrts)\w*|\ba64::|\ba64_(arith|fused)\b"), "AArch64 shim not allowed"),
    ("no-port-hooks", re.compile(r"\b\w+(Hooks|Delegate)\b|Integration Hooks"), "porting hook/delegate artefact not allowed"),
    ("no-fused-math", re.compile(r"\bstd::fmaf?\s*\(|\bfmaf?\s*\(|__builtin_fmaf?\b"), "fused multiply-add emulation not allowed (plain float math; tests classify the knife edges)"),
    ("no-offsetof-pragma", re.compile(r"diagnostic\s+ignored\s+\"-Winvalid-offsetof\""), "-Wno-invalid-offsetof is a build flag (libs/meson.build), not a per-header pragma"),
]

RAW_ADDR_RE = re.compile(r"\b0x8[0-9a-fA-F]{7}\b")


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
    return errors


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=pathlib.Path, required=True)
    args = parser.parse_args()

    errors = lint_sources(args.root)

    if errors:
        for err in errors:
            print(err, file=sys.stderr)
        return 1

    print("lint: ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
