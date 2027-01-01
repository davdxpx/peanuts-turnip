#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Package a built Turnip driver (.so) into a flat AdrenoTools ZIP and update dist/manifest.json.

ZIP layout (flat, <= 256 entries):
  - vulkan.ad0xxx.so
  - libturnip_zsr.so (optional companion, packaged when present)
  - meta.json (< 4 KB, schemaVersion: 1, name <= 16 chars)
  - NOTICE
  - LICENSE (or LICENSE-MIT if present)
  - MESA-LICENSE.txt
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import os
import re
import sys
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
CONFIG_DIR = REPO_ROOT / "config"
LOCK_FILE = CONFIG_DIR / "mesa.lock.json"
TARGETS_FILE = CONFIG_DIR / "targets.json"
CAPABILITIES_FILE = CONFIG_DIR / "capabilities.json"
PROFILES_DIR = CONFIG_DIR / "profiles"

MAX_META_BYTES = 4096
MAX_NAME_LEN = 16
DETERMINISTIC_ZIP_TIME = (1980, 1, 1, 0, 0, 0)
DEFAULT_LICENSE = "GPL-3.0-only"
DEFAULT_DRIVER_VERSION = "T14"

TARGET_ALIASES = {
    "a6xx-opt": ("a6xx-opt", "standard-a6xx-a7xx"),
    "standard-a6xx-a7xx": ("standard-a6xx-a7xx", "a6xx-opt"),
    "a8xx-gen8": ("a8xx-gen8", "gen8-a8xx"),
    "gen8-a8xx": ("gen8-a8xx", "a8xx-gen8"),
    "a7xx-pgo": ("a7xx-pgo", "a7xx-opt"),
}


def resolve_target(targets: dict, requested: str) -> dict:
    """Resolve a target key with backwards-compatible alias fallback."""
    candidates = TARGET_ALIASES.get(requested, (requested,))
    for key in candidates:
        if key in targets:
            return targets[key]
    raise KeyError(requested)

FALLBACK_MESA_LICENSE = """Mesa 3D / Freedreno / Turnip License Note
=========================================

This driver package is built from Mesa 3D (Freedreno / Turnip Vulkan ICD, KGSL
backend). Mesa's core Turnip, IR3, and Freedreno sources are distributed under
the MIT License. Supporting components in Mesa use permissive licenses such as
MIT, Apache-2.0, BSD-2-Clause, BSD-3-Clause, and BSL-1.0.

Full upstream license documentation:
  https://gitlab.freedesktop.org/mesa/mesa/-/blob/main/docs/license.rst
"""


def load_json(path: Path) -> dict:
    with path.open("r", encoding="utf-8") as fh:
        return json.load(fh)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def resolve_t_version(version: str) -> str:
    """Normalize version strings such as '27.0.0-pn14' or 'T14' to 'T14'."""
    m = re.search(r"-pn(\d+)(.*)$", version)
    if m:
        return f"T{m.group(1)}{m.group(2)}"
    return version


def build_zip_name(target: dict, version: str, pgo_mode: str, novs: bool) -> str:
    """Create release ZIP filename following docs/RELEASE.md."""
    zip_tags = {
        "universal": "universal",
        "a6xx-opt": "a6xx",
        "a7xx-opt": "a7xx",
        "a7xx-pgo": "a7xx-pgo",
        "a8xx-gen8": "a8xx",
    }
    t_ver = resolve_t_version(version)
    tag = zip_tags.get(target["id"], target["shortName"])
    if novs:
        tag += "-novs"
    if pgo_mode == "gen":
        tag += "-pgo-gen"
    elif pgo_mode == "use" and tag != "a7xx-pgo":
        tag += "-pgo-use"
    return f"Peanuts-{t_ver}-{tag}.zip"


def build_meta_name(target: dict, version: str, pgo_mode: str, novs: bool) -> str:
    """Create a DriverZip-safe, HUD-safe meta.json name (<= 16 chars)."""
    short_tags = {
        "universal": "univ",
        "a6xx-opt": "a6xx",
        "a7xx-opt": "a7xx",
        "a7xx-pgo": "7pgo",
        "a8xx-gen8": "a8xx",
    }
    t_ver = resolve_t_version(version)
    tid = target["id"]
    if tid == "a7xx-opt" and novs:
        tag = "7nv"
    elif tid == "a7xx-pgo" and pgo_mode == "gen":
        tag = "7pgg"
    elif tid == "a7xx-pgo" and novs:
        tag = "7pgn"
    elif tid == "a7xx-opt" and pgo_mode == "use":
        tag = "7pgo"
    else:
        tag = short_tags.get(tid, target["shortName"])
        if novs:
            tag += "n"
        if pgo_mode == "gen":
            tag += "g"
        elif pgo_mode == "use" and tag != "7pgo":
            tag += "p"
    candidate = f"Peanuts-{t_ver}-{tag}"
    if len(candidate) > MAX_NAME_LEN:
        candidate = candidate[:MAX_NAME_LEN].rstrip("-._")
    return candidate


def collect_recommended_env(target: dict) -> dict[str, dict]:
    """Load recommended env profiles referenced by the target."""
    out: dict[str, dict] = {}
    for prof_name in target.get("profiles", []):
        prof_path = PROFILES_DIR / f"{prof_name}.json"
        if prof_path.is_file():
            data = load_json(prof_path)
            entry: dict = {
                "chips": data.get("chips", []),
                "env": data.get("env", {}),
            }
            if "smallGmemOverrides" in data:
                entry["smallGmemOverrides"] = data["smallGmemOverrides"]
            out[prof_name] = entry
    return out


def load_capabilities(target_id: str, novs: bool) -> tuple[int, dict[str, bool]]:
    """Load peanutsContract version and target capability flags with graceful fallback."""
    if not CAPABILITIES_FILE.is_file():
        return 1, {}
    try:
        data = load_json(CAPABILITIES_FILE)
    except (OSError, json.JSONDecodeError):
        return 1, {}
    contract_ver = int(data.get("peanutsContract", 1))
    target_entry = data.get("targets", {}).get(target_id)
    if not isinstance(target_entry, dict):
        return contract_ver, {}
    raw_caps = target_entry.get("capabilities", {})
    if not isinstance(raw_caps, dict):
        return contract_ver, {}
    caps = {str(k): bool(v) for k, v in raw_caps.items()}
    if "novsDefault" in caps:
        caps["novsDefault"] = bool(novs)
    return contract_ver, caps


def build_meta_json(
    target: dict,
    lock: dict,
    version: str,
    mesa_commit: str,
    tu_build_id: str,
    pgo_mode: str,
    novs: bool,
    driver_version: str = DEFAULT_DRIVER_VERSION,
) -> bytes:
    """Serialize compact meta.json (< 4 KB)."""
    lib_name = lock["libName"]
    meta_name = build_meta_name(target, version, pgo_mode, novs)
    contract_ver, target_caps = load_capabilities(target["id"], novs)
    meta = {
        "schemaVersion": 1,
        "peanutsContract": contract_ver,
        "name": meta_name,
        "description": target["description"][:200],
        "author": "davdxpx (peanuts-turnip)",
        "packageVersion": version,
        "vendor": "Mesa",
        "driverVersion": driver_version,
        "minApi": int(target["minApi"]),
        "libraryName": lib_name,
        "supportsQueryWaitSkip": True,
        "supportsHostPtrImport": True,
        "capabilities": target_caps,
        "tuBuildId": tu_build_id,
        "mesaCommit": mesa_commit,
        "target": target["id"],
        "generations": target["generations"],
        "pgoMode": pgo_mode,
        "novs": novs,
        "license": DEFAULT_LICENSE,
    }
    raw = (json.dumps(meta, indent=2, ensure_ascii=True) + "\n").encode("utf-8")
    if len(raw) >= MAX_META_BYTES:
        raise ValueError(f"meta.json exceeds {MAX_META_BYTES} bytes ({len(raw)} bytes).")
    if len(meta["name"]) > MAX_NAME_LEN:
        raise ValueError(f"meta.json name exceeds {MAX_NAME_LEN} chars: {meta['name']}")
    return raw


def write_deterministic_zip(zip_path: Path, entries: list[tuple[str, bytes]]) -> None:
    """Write a flat ZIP with sorted entries and fixed timestamps."""
    zip_path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(zip_path, mode="w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for name, data in sorted(entries, key=lambda pair: pair[0]):
            if "/" in name or "\\" in name:
                raise ValueError(f"ZIP entry must be flat: {name}")
            info = zipfile.ZipInfo(filename=name, date_time=DETERMINISTIC_ZIP_TIME)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            zf.writestr(info, data)


def resolve_mesa_license_text(mesa_src: Path | None) -> bytes:
    if mesa_src is not None:
        lic_rst = mesa_src / "docs" / "license.rst"
        if lic_rst.is_file():
            header = (
                "Upstream Mesa license documentation (copied from docs/license.rst):\n\n"
            ).encode("utf-8")
            content = lic_rst.read_bytes().replace(b"\r\n", b"\n")
            return header + content
    return FALLBACK_MESA_LICENSE.encode("utf-8")


def update_manifest(
    manifest_path: Path,
    lock: dict,
    target: dict,
    zip_path: Path,
    meta: dict,
    mesa_commit: str,
    version: str,
    tu_build_id: str,
    pgo_mode: str,
    novs: bool,
) -> None:
    """Insert or replace this driver entry in dist/manifest.json."""
    if manifest_path.is_file():
        manifest = load_json(manifest_path)
    else:
        manifest = {
            "schemaVersion": 1,
            "project": "peanuts-turnip",
            "license": DEFAULT_LICENSE,
            "vendor": "Mesa",
            "libName": lock["libName"],
            "packageVersion": version,
            "mesaVersion": lock["mesa"]["version"],
            "mesaCommit": mesa_commit,
            "ndk": lock["ndk"]["revision"],
            "drivers": [],
        }

    manifest["license"] = DEFAULT_LICENSE
    manifest["packageVersion"] = version
    manifest["mesaVersion"] = lock["mesa"]["version"]
    manifest["mesaCommit"] = mesa_commit
    manifest["ndk"] = lock["ndk"]["revision"]
    manifest["libName"] = lock["libName"]
    epoch = os.environ.get("SOURCE_DATE_EPOCH")
    if epoch:
        ts = dt.datetime.fromtimestamp(int(epoch), tz=dt.timezone.utc)
    else:
        ts = dt.datetime.now(tz=dt.timezone.utc)
    manifest["generatedAt"] = ts.strftime("%Y-%m-%dT%H:%M:%SZ")

    entry_id = target["id"]
    if novs:
        entry_id += "-novs"
    if pgo_mode != "off":
        entry_id += f"-pgo-{pgo_mode}"

    contract_ver, target_caps = load_capabilities(target["id"], novs)
    manifest_caps = {
        "supportsQueryWaitSkip": True,
        "supportsHostPtrImport": True,
        "pageAligned16k": True,
        "staticLibcxx": True,
        "strictIeeeFp": True,
    }
    manifest_caps.update(target_caps)

    entry = {
        "id": entry_id,
        "target": target["id"],
        "peanutsContract": contract_ver,
        "name": meta["name"],
        "file": zip_path.name,
        "vendor": "Mesa",
        "driverVersion": meta["driverVersion"],
        "packageVersion": version,
        "minApi": int(target["minApi"]),
        "generations": target["generations"],
        "chips": target["chips"],
        "deviceMask": target["deviceMask"],
        "matches": target["matches"],
        "sha256": sha256_file(zip_path),
        "sizeBytes": zip_path.stat().st_size,
        "tuBuildId": tu_build_id,
        "pgoMode": pgo_mode,
        "novs": novs,
        "capabilities": manifest_caps,
        "recommendedEnv": collect_recommended_env(target),
    }

    drivers = [d for d in manifest.get("drivers", []) if d.get("id") != entry_id]
    drivers.append(entry)
    drivers.sort(key=lambda d: d.get("id", ""))
    manifest["drivers"] = drivers

    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Package a Turnip .so into a flat AdrenoTools ZIP and update manifest.json."
    )
    parser.add_argument("--target", required=True, help="Target key in config/targets.json.")
    parser.add_argument("--so", required=True, type=Path, help="Path to built/stripped .so file.")
    parser.add_argument("--out", required=True, type=Path, help="Output directory (e.g. dist/).")
    parser.add_argument("--tu-build-id", required=True, help="Deterministic build identifier.")
    parser.add_argument("--mesa-commit", default=None, help="Mesa commit hash override.")
    parser.add_argument("--version", default=None, help="Package version override.")
    parser.add_argument(
        "--driver-version",
        default=DEFAULT_DRIVER_VERSION,
        help=f"meta.json driverVersion value (default: {DEFAULT_DRIVER_VERSION}).",
    )
    parser.add_argument("--pgo-mode", choices=("off", "gen", "use"), default="off")
    parser.add_argument("--novs", action="store_true")
    parser.add_argument("--mesa-src", type=Path, default=None, help="Optional Mesa source path for docs/license.rst.")
    parser.add_argument(
        "--zsr-so",
        type=Path,
        default=None,
        help="Optional companion libturnip_zsr.so path (defaults to zsr/out/libturnip_zsr.so if present).",
    )
    parser.add_argument(
        "--no-zsr",
        action="store_true",
        help="Do not bundle companion libturnip_zsr.so even if zsr/out/libturnip_zsr.so exists.",
    )
    parser.add_argument("--zip-name", default=None, help="Optional output ZIP filename override.")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    lock = load_json(LOCK_FILE)
    targets = load_json(TARGETS_FILE)["targets"]
    try:
        target = resolve_target(targets, args.target)
    except KeyError:
        print(f"ERROR: Unknown target '{args.target}'", file=sys.stderr)
        return 2
    if not args.so.is_file():
        print(f"ERROR: Shared library not found: {args.so}", file=sys.stderr)
        return 1

    zsr_so: Path | None = None
    if args.zsr_so is not None:
        if not args.zsr_so.is_file():
            print(f"ERROR: Companion ZSR library not found: {args.zsr_so}", file=sys.stderr)
            return 1
        zsr_so = args.zsr_so
    elif not args.no_zsr:
        default_zsr = REPO_ROOT / "zsr" / "out" / "libturnip_zsr.so"
        if default_zsr.is_file():
            zsr_so = default_zsr

    lib_name = lock["libName"]
    mesa_commit = args.mesa_commit or lock["mesa"]["commit"]
    version = args.version or DEFAULT_DRIVER_VERSION

    meta_bytes = build_meta_json(
        target=target,
        lock=lock,
        version=version,
        mesa_commit=mesa_commit,
        tu_build_id=args.tu_build_id,
        pgo_mode=args.pgo_mode,
        novs=args.novs,
        driver_version=args.driver_version,
    )
    meta_obj = json.loads(meta_bytes.decode("utf-8"))

    zip_name = args.zip_name or build_zip_name(target, version, args.pgo_mode, args.novs)
    zip_path = args.out / zip_name

    notice_bytes = (REPO_ROOT / "NOTICE").read_bytes().replace(b"\r\n", b"\n")
    license_file = REPO_ROOT / "LICENSE"
    if not license_file.is_file():
        license_file = REPO_ROOT / "LICENSE-MIT"
    license_bytes = license_file.read_bytes().replace(b"\r\n", b"\n")
    mesa_license_bytes = resolve_mesa_license_text(args.mesa_src)

    entries = [
        (lib_name, args.so.read_bytes()),
        ("meta.json", meta_bytes),
        ("NOTICE", notice_bytes),
        (license_file.name, license_bytes),
        ("MESA-LICENSE.txt", mesa_license_bytes),
    ]
    if zsr_so is not None:
        entries.append(("libturnip_zsr.so", zsr_so.read_bytes()))
    write_deterministic_zip(zip_path, entries)

    manifest_path = args.out / "manifest.json"
    update_manifest(
        manifest_path=manifest_path,
        lock=lock,
        target=target,
        zip_path=zip_path,
        meta=meta_obj,
        mesa_commit=mesa_commit,
        version=version,
        tu_build_id=args.tu_build_id,
        pgo_mode=args.pgo_mode,
        novs=args.novs,
    )

    print(f"Packaged: {zip_path} ({zip_path.stat().st_size} bytes, meta.json={len(meta_bytes)} bytes)")
    print(f"Manifest: {manifest_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
