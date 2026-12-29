#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Merge collected LLVM .profraw traces into a single .profdata profile.

Usage:
    python3 build/pgo/merge_pgo.py --input pgo-raw --output work/turnip.profdata
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path


def find_llvm_profdata(explicit: str | None, ndk_dir: str | None) -> str:
    """Locate llvm-profdata from explicit path, NDK toolchain, or PATH."""
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return str(p)
        raise FileNotFoundError(f"llvm-profdata not found at: {explicit}")

    candidates: list[str] = []
    if ndk_dir:
        ndk_path = Path(ndk_dir)
        for host in ("linux-x86_64", "darwin-x86_64", "windows-x86_64"):
            bin_dir = ndk_path / "toolchains" / "llvm" / "prebuilt" / host / "bin"
            for name in ("llvm-profdata", "llvm-profdata.exe"):
                cand = bin_dir / name
                if cand.is_file():
                    candidates.append(str(cand))

    for tool in ("llvm-profdata", "llvm-profdata-20", "llvm-profdata-19", "llvm-profdata-18"):
        found = shutil.which(tool)
        if found:
            candidates.append(found)

    if not candidates:
        raise FileNotFoundError(
            "Could not find llvm-profdata. Pass --llvm-profdata or --ndk, or install LLVM tools."
        )
    return candidates[0]


def collect_profraw_files(inputs: list[Path]) -> list[Path]:
    """Expand directories and files into a sorted, deduplicated list of .profraw files."""
    files: list[Path] = []
    seen: set[Path] = set()
    for item in inputs:
        if item.is_dir():
            for child in sorted(item.rglob("*.profraw")):
                resolved = child.resolve()
                if resolved not in seen and child.stat().st_size > 0:
                    seen.add(resolved)
                    files.append(child)
        elif item.is_file():
            resolved = item.resolve()
            if resolved not in seen and item.stat().st_size > 0:
                seen.add(resolved)
                files.append(item)
        else:
            print(f"WARNING: Ignoring missing path: {item}", file=sys.stderr)
    return files


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Merge LLVM .profraw traces into a .profdata file for Turnip PGO builds."
    )
    parser.add_argument(
        "--input",
        "-i",
        nargs="+",
        required=True,
        type=Path,
        help="Input .profraw files or directories containing .profraw files.",
    )
    parser.add_argument(
        "--output",
        "-o",
        required=True,
        type=Path,
        help="Output .profdata file path.",
    )
    parser.add_argument(
        "--llvm-profdata",
        default=None,
        help="Explicit path to llvm-profdata binary.",
    )
    parser.add_argument(
        "--ndk",
        default=os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT"),
        help="Optional Android NDK root used to locate llvm-profdata.",
    )
    parser.add_argument(
        "--sparse",
        action="store_true",
        help="Pass --sparse to llvm-profdata merge.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Print the llvm-profdata command without executing it.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    profraw_files = collect_profraw_files(args.input)
    if not profraw_files:
        print("ERROR: No non-empty .profraw files found.", file=sys.stderr)
        return 1

    try:
        profdata_bin = find_llvm_profdata(args.llvm_profdata, args.ndk)
    except FileNotFoundError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    args.output.parent.mkdir(parents=True, exist_ok=True)
    cmd = [profdata_bin, "merge", "-output", str(args.output)]
    if args.sparse:
        cmd.append("--sparse")
    cmd.extend(str(p) for p in profraw_files)

    print(f"Merging {len(profraw_files)} .profraw file(s) -> {args.output}")
    if args.dry_run:
        print("DRY RUN:", " ".join(cmd))
        return 0

    proc = subprocess.run(cmd, check=False)
    if proc.returncode != 0:
        print(f"ERROR: llvm-profdata failed with exit code {proc.returncode}", file=sys.stderr)
        return proc.returncode

    if not args.output.is_file() or args.output.stat().st_size == 0:
        print(f"ERROR: Output profile missing or empty: {args.output}", file=sys.stderr)
        return 1

    print(f"OK: Wrote {args.output} ({args.output.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
