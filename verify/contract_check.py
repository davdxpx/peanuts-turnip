#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Validate cross-file contract consistency for peanuts-turnip.

Checks:
  1. Every target in config/targets.json exists in config/capabilities.json and
     references an existing patches/series/*.series file.
  2. config/capabilities.json declares valid contract metadata and all target
     capability flags match the declared capability catalog.
  3. Every patch referenced in any patches/series/*.series exists on disk and is
     registered in patches/registry.json with status == "active".
  4. Every active patch in patches/registry.json exists on disk and appears in
     the exact series files matching its declared targets.
  5. No stray unregistered .patch file exists anywhere under patches/.
  6. No forbidden compiler flags (-ffast-math, -msve, -msve2, +sve, +sve2)
     appear in config/targets.json.
  7. All checked JSON, Markdown, Python, and .series files are LF-only (CR=0).
  8. No target is compiled for CPU instructions that a phone with one of its
     chips lacks.

Uses pure Python stdlib so it runs identically on Linux CI and Windows.
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
CONFIG_DIR = REPO_ROOT / "config"
PATCHES_DIR = REPO_ROOT / "patches"
SERIES_DIR = PATCHES_DIR / "series"
VERIFY_DIR = REPO_ROOT / "verify"
BUILD_DIR = REPO_ROOT / "build"
DOCS_DIR = REPO_ROOT / "docs"

CAPABILITIES_FILE = CONFIG_DIR / "capabilities.json"
TARGETS_FILE = CONFIG_DIR / "targets.json"
LOCK_FILE = CONFIG_DIR / "mesa.lock.json"
REGISTRY_FILE = PATCHES_DIR / "registry.json"

FORBIDDEN_FLAGS = ("-ffast-math", "-msve", "-msve2", "+sve", "+sve2")

# Oldest CPU core sold with these GPUs, where it is older than ARMv8.4. A build
# with a newer -march dies with SIGILL there.
#   610: Snapdragon 460/662/665/680 (Cortex-A73 class, no LSE atomics)
#   615/616/630: Snapdragon 670/710/845 (Cortex-A75, no dot product)
#   others: Cortex-A76 to X1
CHIP_CPU: dict[str, tuple[tuple[int, int], frozenset[str]]] = {
    "610": ((8, 0), frozenset()),
    **{c: ((8, 2), frozenset({"fp16"})) for c in ("615", "616", "630")},
    **{
        c: ((8, 2), frozenset({"fp16", "dotprod"}))
        for c in ("612", "618", "619", "620", "640", "642", "642L", "643", "644",
                  "650", "660", "680", "690", "710")
    },
}
MARCH_RE = re.compile(r"-march=armv(\d+)(?:\.(\d+))?-a((?:\+\w+)*)")

VALID_STATUSES = frozenset({"active", "candidate", "archived"})
VALID_RISKS = frozenset({"low", "medium", "high"})


def rel(path: Path, root: Path) -> str:
    return path.relative_to(root).as_posix()


def load_json(path: Path, errors: list[str]) -> dict | None:
    if not path.is_file():
        errors.append(f"Missing required JSON file: {path}")
        return None
    raw = path.read_bytes()
    if b"\r" in raw:
        errors.append(f"CRLF detected in {path}")
    try:
        data = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        errors.append(f"Invalid JSON in {path}: {exc}")
        return None
    if not isinstance(data, dict):
        errors.append(f"JSON root must be an object in {path}")
        return None
    return data


def check_lf_only(root: Path, errors: list[str]) -> int:
    """Verify LF-only line endings across checked JSON, MD, PY, and series files."""
    checked = 0
    patterns = (
        sorted(CONFIG_DIR.rglob("*.json")) if CONFIG_DIR.is_dir() else [],
        [REGISTRY_FILE] if REGISTRY_FILE.is_file() else [],
        sorted(SERIES_DIR.glob("*.series")) if SERIES_DIR.is_dir() else [],
        sorted(VERIFY_DIR.glob("*.py")) if VERIFY_DIR.is_dir() else [],
        sorted(BUILD_DIR.glob("*.py")) if BUILD_DIR.is_dir() else [],
        sorted(DOCS_DIR.glob("*.md")) if DOCS_DIR.is_dir() else [],
        sorted(root.glob("*.md")),
    )
    seen: set[Path] = set()
    for group in patterns:
        for path in group:
            if path in seen or not path.is_file():
                continue
            seen.add(path)
            checked += 1
            if b"\r" in path.read_bytes():
                errors.append(f"CRLF detected (CR>0): {rel(path, root)}")
    return checked


def check_series_files(root: Path, errors: list[str]) -> dict[str, list[str]]:
    """Parse every patches/series/*.series file into {series_stem: [patch_rel_paths]}."""
    series_map: dict[str, list[str]] = {}
    if not SERIES_DIR.is_dir():
        errors.append(f"Missing series directory: {SERIES_DIR}")
        return series_map

    for series_path in sorted(SERIES_DIR.glob("*.series")):
        stem = series_path.stem
        entries: list[str] = []
        seen_in_series: set[str] = set()
        for lineno, raw_line in enumerate(series_path.read_text(encoding="utf-8").splitlines(), 1):
            line = raw_line.strip()
            if not line or line.startswith("#"):
                continue
            norm = line.replace("\\", "/")
            if norm.startswith("patches/"):
                norm = norm[len("patches/") :]
            if norm in seen_in_series:
                errors.append(f"Duplicate patch entry in {rel(series_path, root)}:{lineno}: {norm}")
                continue
            seen_in_series.add(norm)
            entries.append(norm)
            full_path = PATCHES_DIR / norm
            if not full_path.is_file():
                errors.append(
                    f"Series {rel(series_path, root)}:{lineno} references missing patch: patches/{norm}"
                )
        series_map[stem] = entries
    if not series_map:
        errors.append(f"No .series files found in {rel(SERIES_DIR, root)}")
    return series_map


def check_cpu_baseline(tid: str, chips: list, cpu_flags: list, errors: list[str]) -> None:
    """Reject a -march that a phone with one of the target's chips can't run."""
    marches = [m for m in (MARCH_RE.fullmatch(str(f)) for f in cpu_flags) if m]
    if len(marches) != 1:
        errors.append(f"config/targets.json targets.{tid}.cpuFlags needs exactly one -march=armvX.Y-a")
        return
    major, minor, ext = marches[0].groups()
    version = (int(major), int(minor or 0))
    extensions = set(ext.split("+")) - {""}
    for chip in chips:
        if chip not in CHIP_CPU:
            continue
        best, supported = CHIP_CPU[chip]
        missing = sorted(extensions - supported)
        if version > best or missing:
            errors.append(
                f"config/targets.json targets.{tid} is built with {marches[0].group(0)}, but phones with "
                f"Adreno {chip} only have ARMv{best[0]}.{best[1]} cores"
                + (f" without {', '.join(missing)}" if missing else "")
            )


def check_targets_and_capabilities(
    root: Path,
    targets_doc: dict,
    caps_doc: dict,
    lock_doc: dict,
    errors: list[str],
) -> None:
    targets = targets_doc.get("targets")
    if not isinstance(targets, dict) or not targets:
        errors.append("config/targets.json must define a non-empty 'targets' object")
        return

    if caps_doc.get("peanutsContract") != 1:
        errors.append(
            f"config/capabilities.json peanutsContract must be 1, got {caps_doc.get('peanutsContract')!r}"
        )
    if caps_doc.get("schemaVersion") != 1:
        errors.append(
            f"config/capabilities.json schemaVersion must be 1, got {caps_doc.get('schemaVersion')!r}"
        )
    if caps_doc.get("license") != "GPL-3.0-only":
        errors.append(
            f"config/capabilities.json license must be 'GPL-3.0-only', got {caps_doc.get('license')!r}"
        )

    expected_lib = lock_doc.get("libName")
    if caps_doc.get("libraryName") != expected_lib:
        errors.append(
            f"config/capabilities.json libraryName ({caps_doc.get('libraryName')!r}) "
            f"does not match mesa.lock.json libName ({expected_lib!r})"
        )

    contract = caps_doc.get("contract")
    if not isinstance(contract, dict):
        errors.append("config/capabilities.json must define a 'contract' object")
    else:
        for req_bool in ("supportsQueryWaitSkip", "supportsHostPtrImport"):
            if contract.get(req_bool) is not True:
                errors.append(f"config/capabilities.json contract.{req_bool} must be true")
        if contract.get("libraryName") != expected_lib:
            errors.append(
                f"config/capabilities.json contract.libraryName ({contract.get('libraryName')!r}) "
                f"does not match {expected_lib!r}"
            )
        if contract.get("schemaVersion") != 1:
            errors.append("config/capabilities.json contract.schemaVersion must be 1")

    cap_defs = caps_doc.get("capabilities")
    if not isinstance(cap_defs, dict) or not cap_defs:
        errors.append("config/capabilities.json must define a non-empty 'capabilities' map")
        return
    cap_keys = set(cap_defs.keys())
    for key, meta in cap_defs.items():
        if not isinstance(meta, dict):
            errors.append(f"config/capabilities.json capabilities.{key} must be an object")
            continue
        for field in ("description", "runtimeEnv", "consumerKnob", "introducedIn", "notes"):
            if field not in meta:
                errors.append(f"config/capabilities.json capabilities.{key} missing field '{field}'")

    cap_targets = caps_doc.get("targets")
    if not isinstance(cap_targets, dict):
        errors.append("config/capabilities.json must define a 'targets' object")
        return

    for tid, tcfg in targets.items():
        if not isinstance(tcfg, dict):
            errors.append(f"config/targets.json targets.{tid} must be an object")
            continue
        if tid not in cap_targets:
            errors.append(f"Target '{tid}' in config/targets.json missing from config/capabilities.json")
        else:
            t_caps = cap_targets[tid].get("capabilities")
            if not isinstance(t_caps, dict):
                errors.append(f"config/capabilities.json targets.{tid}.capabilities must be an object")
            else:
                missing_keys = cap_keys - set(t_caps.keys())
                extra_keys = set(t_caps.keys()) - cap_keys
                if missing_keys:
                    errors.append(
                        f"config/capabilities.json targets.{tid} missing capability keys: "
                        f"{sorted(missing_keys)}"
                    )
                if extra_keys:
                    errors.append(
                        f"config/capabilities.json targets.{tid} has unknown capability keys: "
                        f"{sorted(extra_keys)}"
                    )
                for k, v in t_caps.items():
                    if not isinstance(v, bool):
                        errors.append(
                            f"config/capabilities.json targets.{tid}.capabilities.{k} must be boolean, got {v!r}"
                        )

        series_rel = tcfg.get("series")
        if not isinstance(series_rel, str) or not (root / series_rel).is_file():
            errors.append(f"config/targets.json targets.{tid} has missing or invalid series: {series_rel!r}")

        cpu_flags = tcfg.get("cpuFlags", [])
        if not isinstance(cpu_flags, list):
            errors.append(f"config/targets.json targets.{tid}.cpuFlags must be a list")
        else:
            for flag in cpu_flags:
                flag_str = str(flag)
                for bad in FORBIDDEN_FLAGS:
                    if bad in flag_str:
                        errors.append(
                            f"Forbidden compiler flag {bad!r} in config/targets.json targets.{tid}.cpuFlags: {flag_str!r}"
                        )
            check_cpu_baseline(tid, tcfg.get("chips", []), cpu_flags, errors)
        for extra_arg in tcfg.get("mesonExtraArgs", []):
            arg_str = str(extra_arg)
            for bad in FORBIDDEN_FLAGS:
                if bad in arg_str:
                    errors.append(
                        f"Forbidden compiler flag {bad!r} in config/targets.json targets.{tid}.mesonExtraArgs: {arg_str!r}"
                    )

    extra_cap_targets = set(cap_targets.keys()) - set(targets.keys())
    if extra_cap_targets:
        errors.append(
            f"config/capabilities.json declares unknown target(s) absent from config/targets.json: "
            f"{sorted(extra_cap_targets)}"
        )


def check_registry(
    root: Path,
    registry_doc: dict,
    series_map: dict[str, list[str]],
    errors: list[str],
) -> tuple[int, int]:
    patches = registry_doc.get("patches")
    if not isinstance(patches, list):
        errors.append("patches/registry.json must define a 'patches' list")
        return 0, 0

    seen_ids: set[str] = set()
    active_by_path: dict[str, dict] = {}
    registered_paths: set[str] = set()
    active_count = 0
    candidate_count = 0

    required_fields = (
        "id",
        "path",
        "category",
        "status",
        "targets",
        "envToggle",
        "affectsCacheUuid",
        "upstreamRef",
        "risk",
        "summary",
    )

    series_names = set(series_map.keys())
    for idx, entry in enumerate(patches):
        if not isinstance(entry, dict):
            errors.append(f"patches/registry.json patches[{idx}] must be an object")
            continue
        for field in required_fields:
            if field not in entry:
                errors.append(f"patches/registry.json patches[{idx}] missing field '{field}'")

        pid = entry.get("id")
        if not isinstance(pid, str) or not pid:
            errors.append(f"patches/registry.json patches[{idx}] has invalid id: {pid!r}")
            continue
        if pid in seen_ids:
            errors.append(f"Duplicate patch id in patches/registry.json: {pid}")
        seen_ids.add(pid)

        status = entry.get("status")
        if status not in VALID_STATUSES:
            errors.append(f"patches/registry.json[{pid}] invalid status: {status!r}")
        risk = entry.get("risk")
        if risk not in VALID_RISKS:
            errors.append(f"patches/registry.json[{pid}] invalid risk: {risk!r}")
        if not isinstance(entry.get("affectsCacheUuid"), bool):
            errors.append(f"patches/registry.json[{pid}] affectsCacheUuid must be boolean")

        targets = entry.get("targets")
        if not isinstance(targets, list):
            errors.append(f"patches/registry.json[{pid}] targets must be a list")
            targets = []
        else:
            unknown_targets = set(targets) - series_names
            if unknown_targets:
                errors.append(
                    f"patches/registry.json[{pid}] references unknown series target(s): {sorted(unknown_targets)}"
                )

        raw_path = entry.get("path")
        if status == "active":
            active_count += 1
            if not isinstance(raw_path, str) or not raw_path:
                errors.append(f"Active patch '{pid}' must declare a non-empty 'path'")
                continue
            norm_path = raw_path.replace("\\", "/")
            if norm_path.startswith("patches/"):
                norm_path = norm_path[len("patches/") :]
            if norm_path in registered_paths:
                errors.append(f"Duplicate active patch path in patches/registry.json: {norm_path}")
            registered_paths.add(norm_path)
            active_by_path[norm_path] = entry

            disk_path = PATCHES_DIR / norm_path
            if not disk_path.is_file():
                errors.append(f"Active patch '{pid}' missing on disk: patches/{norm_path}")
            else:
                expected_targets = set(targets)
                actual_targets = {
                    s_name for s_name, s_list in series_map.items() if norm_path in s_list
                }
                if actual_targets != expected_targets:
                    errors.append(
                        f"Active patch '{pid}' ({norm_path}) target mismatch: "
                        f"registry={sorted(expected_targets)}, series={sorted(actual_targets)}"
                    )
        else:
            if status == "candidate":
                candidate_count += 1
            if isinstance(raw_path, str) and raw_path:
                norm_path = raw_path.replace("\\", "/")
                if norm_path.startswith("patches/"):
                    norm_path = norm_path[len("patches/") :]
                registered_paths.add(norm_path)

    # Every patch referenced in any series file must be registered as active.
    for s_name, s_list in series_map.items():
        for p_rel in s_list:
            if p_rel not in active_by_path:
                errors.append(
                    f"Series patches/series/{s_name}.series references patch not registered as active: {p_rel}"
                )

    # No stray unregistered .patch files anywhere under patches/.
    for disk_patch in sorted(PATCHES_DIR.rglob("*.patch")):
        p_rel = disk_patch.relative_to(PATCHES_DIR).as_posix()
        if p_rel not in registered_paths:
            errors.append(f"Stray unregistered patch file found on disk: patches/{p_rel}")

    return active_count, candidate_count


def main() -> int:
    errors: list[str] = []

    lock_doc = load_json(LOCK_FILE, errors)
    targets_doc = load_json(TARGETS_FILE, errors)
    caps_doc = load_json(CAPABILITIES_FILE, errors)
    registry_doc = load_json(REGISTRY_FILE, errors)

    lf_count = check_lf_only(REPO_ROOT, errors)
    series_map = check_series_files(REPO_ROOT, errors)

    if lock_doc and targets_doc and caps_doc:
        check_targets_and_capabilities(REPO_ROOT, targets_doc, caps_doc, lock_doc, errors)

    active_count = 0
    candidate_count = 0
    if registry_doc:
        active_count, candidate_count = check_registry(REPO_ROOT, registry_doc, series_map, errors)

    if errors:
        print(f"FAIL: contract_check found {len(errors)} error(s):", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    target_count = len((targets_doc or {}).get("targets", {}))
    print(
        f"PASS: contract_check OK "
        f"(targets={target_count}, series={len(series_map)}, "
        f"active_patches={active_count}, candidates={candidate_count}, lf_checked={lf_count})."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
