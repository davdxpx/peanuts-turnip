#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Build orchestrator for peanuts-turnip AdrenoTools Vulkan driver packages.

Reads config/mesa.lock.json and config/targets.json, validates target and Mesa
commit invariants, applies patch series, renders the Meson cross-file, compiles
and links vulkan.ad0xxx.so (KGSL Vulkan-only, strict IEEE FP, Full LTO, static
libc++), strips and enforces SONAME, computes a deterministic tu-build-id,
packages the flat AdrenoTools ZIP + manifest.json, and runs verify/elf_audit.py.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
CONFIG_DIR = REPO_ROOT / "config"
LOCK_FILE = CONFIG_DIR / "mesa.lock.json"
TARGETS_FILE = CONFIG_DIR / "targets.json"
CROSS_TEMPLATE = REPO_ROOT / "build" / "meson-android-aarch64.ini.in"
PACKAGE_SCRIPT = REPO_ROOT / "build" / "package.py"
AUDIT_SCRIPT = REPO_ROOT / "verify" / "elf_audit.py"
CHIP_SCRIPT = REPO_ROOT / "verify" / "chip_check.py"

FORBIDDEN_FLAGS = ("-ffast-math", "-msve", "-msve2", "+sve", "+sve2")
DEFAULT_DRIVER_VERSION = "T14"
DEFAULT_LLVM_PROFILE_FILE = "/sdcard/Android/data/dev.peanuts.android.test/files/pgo/turnip-%p.profraw"

TARGET_ALIASES = {
    "a6xx-opt": ("a6xx-opt", "standard-a6xx-a7xx"),
    "standard-a6xx-a7xx": ("standard-a6xx-a7xx", "a6xx-opt"),
    "a8xx-gen8": ("a8xx-gen8", "gen8-a8xx"),
    "gen8-a8xx": ("gen8-a8xx", "a8xx-gen8"),
    "a7xx-pgo": ("a7xx-pgo", "a7xx-opt"),
}


def resolve_target(targets: dict, requested: str) -> tuple[str, dict]:
    """Resolve a target key with backwards-compatible alias fallback."""
    candidates = TARGET_ALIASES.get(requested, (requested,))
    for key in candidates:
        if key in targets:
            return key, targets[key]
    raise KeyError(requested)


def locate_profile_runtime(ndk_dir: Path) -> Path | None:
    """Find NDK libclang_rt.profile-aarch64-android.a if present."""
    prebuilt = ndk_dir / "toolchains" / "llvm" / "prebuilt"
    matches = sorted(prebuilt.glob("*/lib/clang/*/lib/linux/libclang_rt.profile-aarch64-android.a"))
    return matches[-1] if matches else None


def load_json(path: Path) -> dict:
    with path.open("r", encoding="utf-8") as fh:
        return json.load(fh)


def run_cmd(cmd: list[str], cwd: Path | None = None, dry_run: bool = False) -> None:
    printable = " ".join(str(c) for c in cmd)
    print(f"+ {printable}")
    if dry_run:
        return
    proc = subprocess.run(cmd, cwd=str(cwd) if cwd else None, check=False)
    if proc.returncode != 0:
        raise RuntimeError(f"Command failed (exit {proc.returncode}): {printable}")


def check_mesa_commit(mesa_src: Path, lock: dict, allow_unlocked: bool) -> str:
    """Verify Mesa checkout commit and reject blacklisted commits."""
    pinned = lock["mesa"]["commit"]
    blacklisted = [entry["commit"].lower() for entry in lock.get("blacklistedCommits", [])]

    git_dir = mesa_src / ".git"
    if not git_dir.exists():
        print(f"NOTE: No .git directory under {mesa_src}; assuming pinned commit {pinned[:12]}.")
        return pinned

    proc = subprocess.run(
        ["git", "-C", str(mesa_src), "rev-parse", "HEAD"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"Failed to read git HEAD from {mesa_src}: {proc.stderr.strip()}")
    head = proc.stdout.strip().lower()

    for bad in blacklisted:
        if head.startswith(bad) or bad.startswith(head):
            raise RuntimeError(
                f"Refusing to build blacklisted Mesa commit {head} (matches {bad})."
            )

    if head != pinned.lower() and not allow_unlocked:
        print(
            f"WARNING: Mesa HEAD ({head}) differs from mesa.lock.json ({pinned}).",
            file=sys.stderr,
        )
    return head


def parse_series_file(series_path: Path) -> list[Path]:
    """Parse a quilt-style .series file into ordered patch Paths."""
    if not series_path.is_file():
        raise FileNotFoundError(f"Patch series file not found: {series_path}")
    patches: list[Path] = []
    # Series entries may be relative to series_path.parent or REPO_ROOT/patches.
    for raw in series_path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        cand = series_path.parent / line
        if not cand.is_file():
            alt = REPO_ROOT / "patches" / line
            if alt.is_file():
                cand = alt
            else:
                alt2 = REPO_ROOT / line
                if alt2.is_file():
                    cand = alt2
                else:
                    raise FileNotFoundError(f"Patch listed in {series_path} not found: {line}")
        patches.append(cand)
    return patches


def apply_patch_series(
    mesa_src: Path, series_path: Path, dry_run: bool = False
) -> tuple[list[Path], str]:
    """Apply patch series with exact check, returning (patches, series_sha256)."""
    patches = parse_series_file(series_path)
    hasher = hashlib.sha256()
    hasher.update(series_path.name.encode("utf-8"))
    for p in patches:
        hasher.update(p.name.encode("utf-8"))
        hasher.update(p.read_bytes())

    print(f"Patch series: {series_path} ({len(patches)} patch(es))")
    for patch in patches:
        if dry_run:
            print(f"  [dry-run] would apply {patch}")
            continue
        check_apply = subprocess.run(
            ["git", "-C", str(mesa_src), "apply", "--check", str(patch)],
            capture_output=True,
            text=True,
            check=False,
        )
        if check_apply.returncode == 0:
            run_cmd(["git", "-C", str(mesa_src), "apply", str(patch)])
            continue

        # Check if already applied cleanly (reverse check succeeds).
        check_rev = subprocess.run(
            ["git", "-C", str(mesa_src), "apply", "--reverse", "--check", str(patch)],
            capture_output=True,
            text=True,
            check=False,
        )
        if check_rev.returncode == 0:
            print(f"  [already applied] {patch.name}")
            continue

        raise RuntimeError(
            f"Patch failed to apply cleanly: {patch}\n"
            f"stdout: {check_apply.stdout}\nstderr: {check_apply.stderr}"
        )

    return patches, hasher.hexdigest()


def validate_flags(flags: list[str], target_id: str) -> None:
    for flag in flags:
        for forbidden in FORBIDDEN_FLAGS:
            if forbidden in flag:
                raise ValueError(
                    f"Target '{target_id}' contains forbidden flag '{forbidden}' in '{flag}'."
                )


def format_meson_list_tail(flags: list[str]) -> str:
    if not flags:
        return ""
    return "".join(f",\n  '{f}'" for f in flags)


def render_cross_file(
    template_path: Path,
    dest_path: Path,
    ndk_bin: Path,
    min_api: int,
    cpu_flags: list[str],
    soname: str,
    pgo_mode: str,
    pgo_profile: Path | None,
    pgo_runtime: Path | None,
    pgo_wrap_obj: Path | None,
    novs: bool,
) -> None:
    """Render build/meson-android-aarch64.ini.in for a specific target and PGO mode."""
    extra_c: list[str] = []
    extra_link: list[str] = []

    if novs:
        extra_c.append("-DPEANUTS_TURNIP_NOVS=1")

    if pgo_mode == "gen":
        extra_c.extend(
            [
                "-DPEANUTS_TURNIP_PGO_GEN=1",
                "-fprofile-generate",
                "-fprofile-update=atomic",
            ]
        )
        extra_link.extend(
            [
                "-fprofile-generate",
                "-Wl,-u,__llvm_profile_write_file",
                "-Wl,--wrap=__llvm_write_binary_ids",
            ]
        )
        if pgo_wrap_obj is not None:
            extra_link.append(str(pgo_wrap_obj).replace("\\", "/"))
        if pgo_runtime is not None:
            extra_link.append(str(pgo_runtime).replace("\\", "/"))
    elif pgo_mode == "use":
        if pgo_profile is None:
            raise ValueError("--pgo-use / --pgo-profile is required when PGO mode is 'use'")
        prof = str(pgo_profile.resolve()).replace("\\", "/")
        extra_c.extend(
            [
                f"-fprofile-use={prof}",
                "-Wno-profile-instr-out-of-date",
                "-Wno-profile-instr-unprofiled",
                "-Wno-backend-plugin",
                "-fsplit-machine-functions",
            ]
        )
        extra_link.extend(
            [
                f"-fprofile-use={prof}",
                "-Wl,-mllvm,-split-machine-functions",
            ]
        )

    validate_flags(cpu_flags + extra_c, f"render(minApi={min_api})")

    template = template_path.read_text(encoding="utf-8")
    cpu_items = ",\n  ".join(f"'{f}'" for f in cpu_flags)
    rendered = (
        template.replace("@NDK_TOOLCHAIN_BIN@", str(ndk_bin).replace("\\", "/"))
        .replace("@MIN_API@", str(min_api))
        .replace("@CPU_FLAGS@", cpu_items)
        .replace("@PGO_C_ARGS@", format_meson_list_tail(extra_c))
        .replace("@PGO_LINK_ARGS@", format_meson_list_tail(extra_link))
        .replace("@SONAME@", soname)
    )
    dest_path.parent.mkdir(parents=True, exist_ok=True)
    dest_path.write_text(rendered, encoding="utf-8", newline="\n")


def compute_tu_build_id(
    target_id: str,
    mesa_commit: str,
    ndk_revision: str,
    pgo_mode: str,
    novs: bool,
    series_sha256: str,
    cpu_flags: list[str],
) -> str:
    payload = "|".join(
        [
            "peanuts-turnip",
            target_id,
            mesa_commit.lower(),
            ndk_revision,
            pgo_mode,
            "novs" if novs else "vs",
            series_sha256,
            " ".join(cpu_flags),
        ]
    )
    return hashlib.sha256(payload.encode("utf-8")).hexdigest()[:16]


def build_pgo_binary_id_wrap(work_dir: Path, ndk_bin: Path, min_api: int, dry_run: bool) -> Path:
    """Compile a minimal object wrapping LLVM's __llvm_write_binary_ids to return 0.

    LLVM 19's InstrProfilingPlatformLinux.c reads phdr->p_offset instead of
    phdr->p_vaddr for PT_NOTE segments when p_memsz == p_filesz, faulting with
    SEGV_ACCERR after patchelf --set-soname moves note sections into a trailing
    PT_LOAD segment where p_offset != p_vaddr. Compiling this as a standalone
    non-LTO object ensures both Meson link probes and the final Full-LTO link
    resolve __wrap___llvm_write_binary_ids cleanly.
    """
    wrap_c = work_dir / "pgo_binary_id_wrap.c"
    wrap_o = work_dir / f"pgo_binary_id_wrap-api{min_api}.o"
    src = (
        "/* SPDX-License-Identifier: GPL-3.0-only */\n"
        "__attribute__((visibility(\"hidden\"))) int\n"
        "__wrap___llvm_write_binary_ids(void *writer)\n"
        "{\n"
        "   (void)writer;\n"
        "   return 0;\n"
        "}\n"
    )
    if not dry_run:
        work_dir.mkdir(parents=True, exist_ok=True)
        wrap_c.write_text(src, encoding="utf-8", newline="\n")
    clang_bin = ndk_bin / f"aarch64-linux-android{min_api}-clang"
    run_cmd([str(clang_bin), "-O2", "-fPIC", "-fno-lto", "-c", str(wrap_c), "-o", str(wrap_o)], dry_run=dry_run)
    return wrap_o


def locate_ndk_bin(ndk_dir: Path) -> Path:
    prebuilt = ndk_dir / "toolchains" / "llvm" / "prebuilt"
    for host in ("linux-x86_64", "darwin-x86_64", "windows-x86_64"):
        cand = prebuilt / host / "bin"
        if cand.is_dir():
            return cand
    # Default expected Linux path for dry-run / error reporting.
    return prebuilt / "linux-x86_64" / "bin"


def locate_built_so(build_dir: Path, expected_name: str) -> Path:
    candidates = [
        build_dir / "src" / "freedreno" / "vulkan" / "libvulkan_freedreno.so",
        build_dir / "src" / "freedreno" / "vulkan" / expected_name,
    ]
    for cand in candidates:
        if cand.is_file():
            return cand
    found = list(build_dir.rglob("libvulkan_freedreno.so"))
    if found:
        return found[0]
    raise FileNotFoundError(f"Built Turnip library not found under {build_dir}")


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Build, strip, package, and audit peanuts-turnip AdrenoTools ZIPs."
    )
    parser.add_argument(
        "--target",
        required=True,
        help="Target key from config/targets.json (universal, a6xx-opt, a7xx-opt, a7xx-pgo, a8xx-gen8; aliases supported).",
    )
    parser.add_argument(
        "--mesa-src",
        type=Path,
        default=Path("/opt/mesa-src"),
        help="Path to Mesa source checkout (default: /opt/mesa-src).",
    )
    parser.add_argument(
        "--ndk",
        type=Path,
        default=Path(os.environ.get("ANDROID_NDK_HOME", "/opt/android-ndk-r28c")),
        help="Path to Android NDK r28c root (default: $ANDROID_NDK_HOME or /opt/android-ndk-r28c).",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=REPO_ROOT / "dist",
        help="Output directory for packaged ZIPs and manifest.json (default: dist/).",
    )
    parser.add_argument(
        "--work",
        type=Path,
        default=REPO_ROOT / "work",
        help="Working directory for Meson build trees and cross-files (default: work/).",
    )
    parser.add_argument(
        "--pgo-mode",
        choices=("off", "gen", "use"),
        default="off",
        help="PGO mode: off (default), gen (instrumented), or use (consume --pgo-profile).",
    )
    parser.add_argument(
        "--pgo-gen",
        action="store_true",
        help="Build with LLVM PGO instrumentation (-fprofile-generate, links NDK profile runtime).",
    )
    parser.add_argument(
        "--pgo-use",
        type=Path,
        default=None,
        help="Path to merged .profdata profile (-fprofile-use=<path>).",
    )
    parser.add_argument(
        "--pgo-profile",
        type=Path,
        default=None,
        help="Path to merged .profdata profile (alias for --pgo-use).",
    )
    parser.add_argument(
        "--novs",
        action="store_true",
        help="Enable no-VS variant (supported on targets with supportsNovs=true, e.g. a7xx-opt).",
    )
    parser.add_argument(
        "--skip-patches",
        action="store_true",
        help="Skip applying patches/series/*.series to --mesa-src.",
    )
    parser.add_argument(
        "--version",
        default=None,
        help=f"Optional package version override (default: {DEFAULT_DRIVER_VERSION}).",
    )
    parser.add_argument(
        "--driver-version",
        default=DEFAULT_DRIVER_VERSION,
        help=f"meta.json driverVersion override (default: {DEFAULT_DRIVER_VERSION}).",
    )
    parser.add_argument(
        "--zip-name",
        default=None,
        help="Optional output ZIP filename override.",
    )
    parser.add_argument(
        "--allow-unlocked-mesa",
        action="store_true",
        help="Allow building a non-pinned (still non-blacklisted) Mesa commit.",
    )
    parser.add_argument(
        "--skip-package",
        action="store_true",
        help="Stop after stripping and setting SONAME without running package.py.",
    )
    parser.add_argument(
        "--skip-audit",
        action="store_true",
        help="Skip verify/elf_audit.py after packaging (not recommended).",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Validate configuration, render cross-file, and print planned commands.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    lock = load_json(LOCK_FILE)
    targets_cfg = load_json(TARGETS_FILE)
    targets = targets_cfg["targets"]

    try:
        resolved_key, target = resolve_target(targets, args.target)
    except KeyError:
        valid = ", ".join(sorted(set(targets.keys()) | set(TARGET_ALIASES.keys())))
        print(f"ERROR: Unknown target '{args.target}'. Valid targets: {valid}", file=sys.stderr)
        return 2

    if resolved_key != args.target:
        print(f"NOTE: Target alias '{args.target}' resolved to '{resolved_key}'.")

    pgo_mode = args.pgo_mode
    pgo_profile = args.pgo_use or args.pgo_profile
    if args.pgo_gen and pgo_profile is not None:
        print("ERROR: Cannot combine --pgo-gen with --pgo-use / --pgo-profile.", file=sys.stderr)
        return 2
    if args.pgo_gen:
        pgo_mode = "gen"
    elif args.pgo_use is not None:
        pgo_mode = "use"

    lib_name = lock["libName"]
    soname = lock.get("soname", lib_name)
    ndk_revision = lock["ndk"]["revision"]
    min_api = int(target["minApi"])
    cpu_flags = list(target["cpuFlags"])

    if args.novs and not target.get("supportsNovs", False):
        print(
            f"ERROR: Target '{args.target}' does not support --novs.",
            file=sys.stderr,
        )
        return 2

    if pgo_mode == "use":
        if pgo_profile is None:
            print("ERROR: --pgo-use / --pgo-profile is required when PGO mode is use.", file=sys.stderr)
            return 2
        if not args.dry_run and not pgo_profile.is_file():
            print(f"ERROR: PGO profile not found: {pgo_profile}", file=sys.stderr)
            return 2

    pgo_runtime = locate_profile_runtime(args.ndk) if pgo_mode == "gen" else None
    if pgo_mode == "gen":
        if pgo_runtime is not None:
            print(f"PGO runtime: {pgo_runtime}")
        else:
            print("WARNING: libclang_rt.profile-aarch64-android.a not found under NDK; relying on compiler driver.", file=sys.stderr)
        print(f"PGO env:     LLVM_PROFILE_FILE={DEFAULT_LLVM_PROFILE_FILE}")

    validate_flags(cpu_flags, args.target)

    mesa_commit = lock["mesa"]["commit"]
    if not args.dry_run:
        if not args.mesa_src.is_dir():
            print(f"ERROR: Mesa source directory not found: {args.mesa_src}", file=sys.stderr)
            return 1
        mesa_commit = check_mesa_commit(args.mesa_src, lock, args.allow_unlocked_mesa)

    series_sha256 = "skipped"
    series_rel = target.get("series")
    if not args.skip_patches and series_rel:
        series_path = REPO_ROOT / series_rel
        if not args.dry_run or series_path.is_file():
            _, series_sha256 = apply_patch_series(
                args.mesa_src, series_path, dry_run=args.dry_run
            )
        else:
            print(f"NOTE: [dry-run] patch series not present yet: {series_path}")

    run_cmd([sys.executable, str(CHIP_SCRIPT), str(args.mesa_src), resolved_key], dry_run=args.dry_run)

    tu_build_id = compute_tu_build_id(
        target_id=resolved_key,
        mesa_commit=mesa_commit,
        ndk_revision=ndk_revision,
        pgo_mode=pgo_mode,
        novs=args.novs,
        series_sha256=series_sha256,
        cpu_flags=cpu_flags,
    )

    variant_suffix = ""
    if args.novs:
        variant_suffix += "-novs"
    if pgo_mode != "off":
        variant_suffix += f"-pgo-{pgo_mode}"

    build_dir = args.work / f"build-{args.target}{variant_suffix}"
    cross_file = args.work / f"cross-{args.target}{variant_suffix}.ini"
    ndk_bin = locate_ndk_bin(args.ndk)

    pgo_wrap_obj: Path | None = None
    if pgo_mode == "gen":
        pgo_wrap_obj = build_pgo_binary_id_wrap(args.work, ndk_bin, min_api, args.dry_run)

    render_cross_file(
        template_path=CROSS_TEMPLATE,
        dest_path=cross_file,
        ndk_bin=ndk_bin,
        min_api=min_api,
        cpu_flags=cpu_flags,
        soname=soname,
        pgo_mode=pgo_mode,
        pgo_profile=pgo_profile,
        pgo_runtime=pgo_runtime,
        pgo_wrap_obj=pgo_wrap_obj,
        novs=args.novs,
    )
    print(f"Target:      {args.target} (API {min_api}+)")
    print(f"Mesa commit: {mesa_commit} ({lock['mesa']['version']})")
    print(f"NDK:         {ndk_revision} ({ndk_bin})")
    print(f"PGO mode:    {pgo_mode}")
    print(f"novs:        {args.novs}")
    print(f"tu-build-id: {tu_build_id}")
    print(f"Cross file:  {cross_file}")

    meson_setup = [
        "meson",
        "setup",
        str(build_dir),
        str(args.mesa_src),
        "--cross-file",
        str(cross_file),
        "--buildtype=release",
        "-Db_ndebug=true",
        "-Db_lto=true",
        "-Db_lto_mode=default",
        "-Dallow-broken-lto=true",
        "-Dplatforms=android",
        f"-Dplatform-sdk-version={min_api}",
        "-Dandroid-stub=true",
        "-Dandroid-libbacktrace=disabled",
        "-Dgallium-drivers=",
        "-Dvulkan-drivers=freedreno",
        "-Dfreedreno-kmds=kgsl",
        "-Dfreedreno-rmv=false",
        "-Dvulkan-beta=false",
        "-Degl=disabled",
        "-Dgbm=disabled",
        "-Dglx=disabled",
        "-Dopengl=false",
        "-Dgles1=disabled",
        "-Dgles2=disabled",
        "-Dllvm=disabled",
        "-Dshader-cache=enabled",
        "-Dzlib=enabled",
        "-Dzstd=disabled",
        "-Dlibunwind=disabled",
        "-Dvalgrind=disabled",
        "-Dxmlconfig=disabled",
        "-Dperfetto=false",
        "-Dspirv-tools=disabled",
        "-Dstrip=false",
    ]
    meson_setup.extend(target.get("mesonExtraArgs", []))
    if (build_dir / "meson-private" / "coredata.dat").is_file():
        meson_setup.insert(2, "--reconfigure")

    run_cmd(meson_setup, dry_run=args.dry_run)
    run_cmd(
        ["ninja", "-C", str(build_dir), "src/freedreno/vulkan/libvulkan_freedreno.so"],
        dry_run=args.dry_run,
    )

    staged_dir = args.work / f"stage-{args.target}{variant_suffix}"
    staged_so = staged_dir / lib_name
    if not args.dry_run:
        staged_dir.mkdir(parents=True, exist_ok=True)
        built_so = locate_built_so(build_dir, lib_name)
        shutil.copy2(built_so, staged_so)

    strip_bin = ndk_bin / "llvm-strip"
    if not strip_bin.is_file():
        strip_bin = Path(shutil.which("llvm-strip") or "llvm-strip")
    strip_flag = "--strip-debug" if pgo_mode == "gen" else "--strip-unneeded"
    run_cmd([str(strip_bin), strip_flag, str(staged_so)], dry_run=args.dry_run)

    patchelf_bin = shutil.which("patchelf") or "patchelf"
    run_cmd([patchelf_bin, "--set-soname", soname, str(staged_so)], dry_run=args.dry_run)

    if args.skip_package:
        print(f"Skipping packaging; staged binary: {staged_so}")
        return 0

    version = args.version or args.driver_version
    pkg_cmd = [
        sys.executable,
        str(PACKAGE_SCRIPT),
        "--target",
        resolved_key,
        "--so",
        str(staged_so),
        "--out",
        str(args.out),
        "--tu-build-id",
        tu_build_id,
        "--mesa-commit",
        mesa_commit,
        "--version",
        version,
        "--driver-version",
        args.driver_version,
        "--pgo-mode",
        pgo_mode,
        "--mesa-src",
        str(args.mesa_src),
    ]
    if args.zip_name:
        pkg_cmd.extend(["--zip-name", args.zip_name])
    if args.novs:
        pkg_cmd.append("--novs")
    run_cmd(pkg_cmd, dry_run=args.dry_run)

    if args.zip_name:
        zip_name = args.zip_name
    else:
        build_dir_str = str(REPO_ROOT / "build")
        if build_dir_str not in sys.path:
            sys.path.insert(0, build_dir_str)
        from package import build_zip_name
        zip_name = build_zip_name(target, version, pgo_mode, args.novs)
    zip_path = args.out / zip_name
    if not args.skip_audit:
        audit_cmd = [sys.executable, str(AUDIT_SCRIPT), str(zip_path), "--lib-name", lib_name]
        if pgo_mode == "gen":
            audit_cmd.append("--allow-pgo-gen")
        run_cmd(audit_cmd, dry_run=args.dry_run)

    print(f"DONE: {zip_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
