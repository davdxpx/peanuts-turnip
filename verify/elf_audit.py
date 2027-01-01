#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Hard ELF and AdrenoTools ZIP audit gate for peanuts-turnip.

Checks:
  1. Flat ZIP layout (<= 256 entries, no directory prefixes or path traversal).
  2. LICENSE present in ZIP containing GPL-3.0 text.
  3. meta.json valid UTF-8 JSON, < 8192 bytes, schemaVersion == 1, name <= 16 chars,
     license == "GPL-3.0-only", supportsQueryWaitSkip == true,
     supportsHostPtrImport == true, libraryName == expected lib name.
  4. All .so files in ZIP (and standalone --so) are ELF64 little-endian AArch64
     (EM_AARCH64 = 183) with all PT_LOAD segments aligned to >= 0x4000 (16 KB).
  5. DT_SONAME matches expected lib name (vulkan.ad0xxx.so on main ICD, or
     archive filename for companion .so libraries).
  6. DT_NEEDED excludes libc++_shared.so and stays within strict Android system allowlist.
  7. Exports defined global/weak symbol HMI in .dynsym on meta["libraryName"]
     (vulkan.ad0xxx.so), and zsr_wrap_gipa on libturnip_zsr.so.
  8. No blacklisted Mesa commit string (c5ef4bdfab) in meta.json or .rodata/.dynstr.
  9. No LLVM PGO instrumentation markers (__llvm_profile_*) unless --allow-pgo-gen is set.

Uses pure Python stdlib so it runs identically on Linux CI and Windows.
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
import zipfile
from dataclasses import dataclass, field
from pathlib import Path

DEFAULT_LIB_NAME = "vulkan.ad0xxx.so"
EXPECTED_LICENSE = "GPL-3.0-only"
MAX_ZIP_ENTRIES = 256
MAX_META_BYTES = 8192
MAX_NAME_LEN = 16
MIN_PT_LOAD_ALIGN = 0x4000

ELF_MAGIC = b"\x7fELF"
ELFCLASS64 = 2
ELFDATA2LSB = 1
ET_DYN = 3
EM_AARCH64 = 183

PT_LOAD = 1
PT_DYNAMIC = 2

DT_NULL = 0
DT_NEEDED = 1
DT_SONAME = 14

SHT_DYNSYM = 11
SHN_UNDEF = 0
STB_GLOBAL = 1
STB_WEAK = 2

ALLOWED_DT_NEEDED = frozenset(
    {
        "libc.so",
        "libdl.so",
        "libm.so",
        "liblog.so",
        "libnativewindow.so",
        "libsync.so",
        "libvulkan.so",
        "libz.so",
        "libandroid.so",
        "libhardware.so",
        "libvndksupport.so",
    }
)

BLACKLISTED_STRINGS = (b"c5ef4bdfab",)
PGO_GEN_MARKERS = (b"__llvm_profile_runtime", b"__llvm_profile_write_file", b"__llvm_prf_cnts")


@dataclass
class AuditReport:
    target: str
    passed: bool = True
    checks: list[str] = field(default_factory=list)
    errors: list[str] = field(default_factory=list)

    def ok(self, message: str) -> None:
        self.checks.append(f"PASS: {message}")

    def fail(self, message: str) -> None:
        self.passed = False
        self.errors.append(f"FAIL: {message}")


def read_cstr(blob: bytes, offset: int) -> str:
    if offset < 0 or offset >= len(blob):
        return ""
    end = blob.find(b"\x00", offset)
    if end == -1:
        end = len(blob)
    return blob[offset:end].decode("utf-8", errors="replace")


def parse_elf64_sections(data: bytes) -> tuple[list[tuple], dict[str, bytes], list[tuple]]:
    """Parse ELF64 header, program headers, and section headers."""
    if len(data) < 64:
        raise ValueError(f"ELF too small ({len(data)} bytes)")
    e_ident = data[:16]
    if e_ident[:4] != ELF_MAGIC:
        raise ValueError("Invalid ELF magic")
    if e_ident[4] != ELFCLASS64:
        raise ValueError(f"Expected ELFCLASS64 (2), got {e_ident[4]}")
    if e_ident[5] != ELFDATA2LSB:
        raise ValueError(f"Expected little-endian ELFDATA2LSB (1), got {e_ident[5]}")

    (
        e_type,
        e_machine,
        _e_version,
        _e_entry,
        e_phoff,
        e_shoff,
        _e_flags,
        _e_ehsize,
        e_phentsize,
        e_phnum,
        e_shentsize,
        e_shnum,
        e_shstrndx,
    ) = struct.unpack_from("<HHIQQQIHHHHHH", data, 16)

    if e_type != ET_DYN:
        raise ValueError(f"Expected ET_DYN ({ET_DYN}), got {e_type}")
    if e_machine != EM_AARCH64:
        raise ValueError(f"Expected EM_AARCH64 ({EM_AARCH64}), got {e_machine}")

    phdrs: list[tuple] = []
    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        if off + 56 > len(data):
            raise ValueError(f"Program header {i} out of bounds")
        phdrs.append(struct.unpack_from("<IIQQQQQQ", data, off))

    shdrs: list[tuple] = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        if off + 64 > len(data):
            raise ValueError(f"Section header {i} out of bounds")
        shdrs.append(struct.unpack_from("<IIQQQQIIQQ", data, off))

    section_bytes: dict[str, bytes] = {}
    if shdrs and e_shstrndx < len(shdrs):
        shstr = shdrs[e_shstrndx]
        shstr_off, shstr_size = shstr[4], shstr[5]
        shstr_data = data[shstr_off : shstr_off + shstr_size]
        for sh in shdrs:
            name = read_cstr(shstr_data, sh[0])
            s_off, s_size = sh[4], sh[5]
            if sh[1] != 8:  # skip SHT_NOBITS
                section_bytes[name] = data[s_off : s_off + s_size]

    return phdrs, section_bytes, shdrs


def audit_elf(
    data: bytes,
    expected_soname: str,
    report: AuditReport,
    allow_pgo_gen: bool = False,
    require_hmi: bool = True,
    required_symbols: tuple[str, ...] = (),
    label: str | None = None,
) -> None:
    prefix = f"[{label}] " if label else ""
    try:
        phdrs, sections, shdrs = parse_elf64_sections(data)
    except ValueError as exc:
        report.fail(f"{prefix}ELF header invalid: {exc}")
        return
    report.ok(f"{prefix}ELF64 little-endian ET_DYN EM_AARCH64 header valid")

    load_segments = [ph for ph in phdrs if ph[0] == PT_LOAD]
    if not load_segments:
        report.fail(f"{prefix}No PT_LOAD segments found in ELF")
    else:
        bad_align = [hex(ph[7]) for ph in load_segments if ph[7] < MIN_PT_LOAD_ALIGN]
        if bad_align:
            report.fail(
                f"{prefix}PT_LOAD alignment below 16 KB (0x{MIN_PT_LOAD_ALIGN:x}): {', '.join(bad_align)}"
            )
        else:
            report.ok(
                f"{prefix}All {len(load_segments)} PT_LOAD segment(s) aligned >= 0x{MIN_PT_LOAD_ALIGN:x} (16 KB)"
            )

    # Dynamic section checks (DT_SONAME, DT_NEEDED).
    dynstr = sections.get(".dynstr", b"")
    dynamic = sections.get(".dynamic")
    if dynamic is None:
        dyn_phdrs = [ph for ph in phdrs if ph[0] == PT_DYNAMIC]
        if dyn_phdrs:
            d_off, d_filesz = dyn_phdrs[0][2], dyn_phdrs[0][5]
            dynamic = data[d_off : d_off + d_filesz]

    soname: str | None = None
    needed: list[str] = []
    if dynamic is None or not dynstr:
        report.fail(f"{prefix}Missing .dynamic or .dynstr section")
    else:
        for pos in range(0, len(dynamic) - 15, 16):
            d_tag, d_val = struct.unpack_from("<qQ", dynamic, pos)
            if d_tag == DT_NULL:
                break
            if d_tag == DT_SONAME:
                soname = read_cstr(dynstr, d_val)
            elif d_tag == DT_NEEDED:
                needed.append(read_cstr(dynstr, d_val))

        if soname != expected_soname:
            report.fail(f"{prefix}DT_SONAME mismatch: got {soname!r}, expected {expected_soname!r}")
        else:
            report.ok(f"{prefix}DT_SONAME == {soname}")

        if "libc++_shared.so" in needed:
            report.fail(f"{prefix}Forbidden dependency libc++_shared.so found in DT_NEEDED")
        disallowed = [lib for lib in needed if lib not in ALLOWED_DT_NEEDED]
        if disallowed:
            report.fail(f"{prefix}Disallowed DT_NEEDED libraries: {', '.join(disallowed)}")
        else:
            report.ok(f"{prefix}DT_NEEDED allowlist OK ({', '.join(needed) or 'none'})")

    # Exported symbol checks from .dynsym.
    dynsym_bytes = sections.get(".dynsym")
    if dynsym_bytes is None:
        for sh in shdrs:
            if sh[1] == SHT_DYNSYM:
                dynsym_bytes = data[sh[4] : sh[4] + sh[5]]
                break

    wanted = list(required_symbols)
    if require_hmi and "HMI" not in wanted:
        wanted.insert(0, "HMI")

    if wanted:
        if dynsym_bytes is None or not dynstr:
            report.fail(f"{prefix}Missing .dynsym section; cannot verify exported symbols ({', '.join(wanted)})")
        else:
            defined_syms: set[str] = set()
            for pos in range(0, len(dynsym_bytes) - 23, 24):
                st_name, st_info, _st_other, st_shndx, _st_value, _st_size = struct.unpack_from(
                    "<IBBHQQ", dynsym_bytes, pos
                )
                bind = st_info >> 4
                if st_shndx != SHN_UNDEF and bind in (STB_GLOBAL, STB_WEAK):
                    defined_syms.add(read_cstr(dynstr, st_name))
            for sym in wanted:
                if sym in defined_syms:
                    report.ok(f"{prefix}Exports defined {sym} symbol")
                else:
                    report.fail(f"{prefix}Missing exported {sym} symbol in .dynsym")

    # Blacklisted commit string scan across .rodata and .dynstr.
    blacklisted_hit = False
    for sec_name in (".rodata", ".dynstr"):
        sec = sections.get(sec_name, b"")
        low = sec.lower()
        for bad in BLACKLISTED_STRINGS:
            if bad in low:
                report.fail(
                    f"{prefix}Blacklisted string '{bad.decode('ascii')}' found in ELF section {sec_name}"
                )
                blacklisted_hit = True
    if not blacklisted_hit:
        report.ok(f"{prefix}No blacklisted commit strings found in .rodata or .dynstr")

    # PGO instrumentation marker check.
    pgo_hits: list[str] = []
    for sec_name in (".dynstr", ".strtab", ".rodata", "__llvm_prf_cnts"):
        if sec_name == "__llvm_prf_cnts" and sec_name in sections:
            pgo_hits.append("section:__llvm_prf_cnts")
            continue
        sec = sections.get(sec_name, b"")
        for marker in PGO_GEN_MARKERS:
            if marker in sec:
                pgo_hits.append(f"{sec_name}:{marker.decode('ascii')}")
    if pgo_hits:
        if allow_pgo_gen:
            report.ok(
                f"{prefix}PGO-gen instrumentation detected and allowed ({', '.join(sorted(set(pgo_hits)))})"
            )
        else:
            report.fail(
                f"{prefix}PGO-gen instrumentation found in release build ({', '.join(sorted(set(pgo_hits)))}); pass --allow-pgo-gen only for training builds"
            )
    else:
        report.ok(f"{prefix}No LLVM PGO-gen instrumentation symbols/sections present")


def audit_zip(
    zip_path: Path,
    expected_lib: str,
    report: AuditReport,
    allow_pgo_gen: bool = False,
) -> None:
    if not zip_path.is_file():
        report.fail(f"ZIP file not found: {zip_path}")
        return
    try:
        zf = zipfile.ZipFile(zip_path, "r")
    except zipfile.BadZipFile as exc:
        report.fail(f"Invalid ZIP archive: {exc}")
        return

    with zf:
        infos = zf.infolist()
        if len(infos) > MAX_ZIP_ENTRIES:
            report.fail(f"ZIP contains {len(infos)} entries (max {MAX_ZIP_ENTRIES})")
        else:
            report.ok(f"ZIP entry count OK ({len(infos)} <= {MAX_ZIP_ENTRIES})")

        non_flat = [i.filename for i in infos if "/" in i.filename or "\\" in i.filename or i.is_dir()]
        if non_flat:
            report.fail(f"ZIP layout must be flat; found nested/dir entries: {', '.join(non_flat)}")
        else:
            report.ok("ZIP layout is flat")

        names = {i.filename for i in infos}

        # License file check (GPL-3.0-only).
        if "LICENSE" not in names:
            report.fail("Missing GPL-3.0-only LICENSE file in ZIP")
        else:
            lic_text = zf.read("LICENSE").decode("utf-8", errors="replace")
            if "GNU GENERAL PUBLIC LICENSE" in lic_text and "Version 3" in lic_text:
                report.ok("ZIP contains GPL-3.0 LICENSE text")
            else:
                report.fail("ZIP LICENSE file does not look like GNU GPL v3.0")

        if "meta.json" not in names:
            report.fail("Missing meta.json in ZIP")
            return

        meta_bytes = zf.read("meta.json")
        if len(meta_bytes) >= MAX_META_BYTES:
            report.fail(f"meta.json too large: {len(meta_bytes)} bytes (must be < {MAX_META_BYTES})")
        else:
            report.ok(f"meta.json size OK ({len(meta_bytes)} < {MAX_META_BYTES} bytes)")

        low_meta = meta_bytes.lower()
        for bad in BLACKLISTED_STRINGS:
            if bad in low_meta:
                report.fail(f"Blacklisted string '{bad.decode('ascii')}' found in meta.json")

        try:
            meta = json.loads(meta_bytes.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            report.fail(f"meta.json is not valid UTF-8 JSON: {exc}")
            return

        if not isinstance(meta, dict):
            report.fail("meta.json root must be a JSON object")
            return

        if meta.get("schemaVersion") != 1:
            report.fail(f"meta.json schemaVersion must be 1, got {meta.get('schemaVersion')!r}")
        else:
            report.ok("meta.json schemaVersion == 1")

        pkg_name = meta.get("name", "")
        if not isinstance(pkg_name, str) or not pkg_name or len(pkg_name) > MAX_NAME_LEN:
            report.fail(f"meta.json name invalid or > {MAX_NAME_LEN} chars: {pkg_name!r}")
        else:
            report.ok(f"meta.json name OK ({len(pkg_name)} chars: {pkg_name})")

        meta_lic = meta.get("license")
        if meta_lic != EXPECTED_LICENSE:
            report.fail(f"meta.json license mismatch: got {meta_lic!r}, expected {EXPECTED_LICENSE!r}")
        else:
            report.ok(f"meta.json license == {EXPECTED_LICENSE}")

        for cap in ("supportsQueryWaitSkip", "supportsHostPtrImport"):
            if meta.get(cap) is not True:
                report.fail(f"meta.json {cap} must be true, got {meta.get(cap)!r}")
            else:
                report.ok(f"meta.json {cap} == true")

        lib_name = meta.get("libraryName")
        if lib_name != expected_lib:
            report.fail(f"meta.json libraryName mismatch: got {lib_name!r}, expected {expected_lib!r}")
        elif lib_name not in names:
            report.fail(f"meta.json libraryName '{lib_name}' not found in ZIP")
        else:
            report.ok(f"meta.json libraryName == {lib_name} (present in ZIP)")
            audit_elf(
                zf.read(lib_name),
                expected_lib,
                report,
                allow_pgo_gen=allow_pgo_gen,
                require_hmi=True,
                label=lib_name,
            )

        for so_name in sorted(n for n in names if n.endswith(".so") and n != lib_name):
            req_syms = ("zsr_wrap_gipa",) if so_name == "libturnip_zsr.so" else ()
            audit_elf(
                zf.read(so_name),
                so_name,
                report,
                allow_pgo_gen=allow_pgo_gen,
                require_hmi=False,
                required_symbols=req_syms,
                label=so_name,
            )


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Audit a peanuts-turnip AdrenoTools ZIP or standalone .so."
    )
    parser.add_argument("path", type=Path, help="Path to AdrenoTools .zip (or .so with --so).")
    parser.add_argument(
        "--so",
        action="store_true",
        help="Treat input path as a standalone ELF .so instead of a ZIP archive.",
    )
    parser.add_argument(
        "--lib-name",
        default=None,
        help=f"Expected library name and SONAME (default: {DEFAULT_LIB_NAME}, or libturnip_zsr.so when auditing libturnip_zsr.so with --so).",
    )
    parser.add_argument(
        "--allow-pgo-gen",
        action="store_true",
        help="Allow LLVM PGO-gen instrumentation symbols/sections (training builds only).",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON report.")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    report = AuditReport(target=str(args.path))

    if args.so:
        if not args.path.is_file():
            report.fail(f"ELF file not found: {args.path}")
        else:
            if args.lib_name is not None:
                expected_soname = args.lib_name
            elif args.path.name == "libturnip_zsr.so":
                expected_soname = "libturnip_zsr.so"
            else:
                expected_soname = DEFAULT_LIB_NAME
            require_hmi = expected_soname == DEFAULT_LIB_NAME
            req_syms = ("zsr_wrap_gipa",) if expected_soname == "libturnip_zsr.so" else ()
            audit_elf(
                args.path.read_bytes(),
                expected_soname,
                report,
                allow_pgo_gen=args.allow_pgo_gen,
                require_hmi=require_hmi,
                required_symbols=req_syms,
                label=args.path.name,
            )
    else:
        audit_zip(args.path, args.lib_name or DEFAULT_LIB_NAME, report, allow_pgo_gen=args.allow_pgo_gen)

    if args.json:
        print(
            json.dumps(
                {
                    "target": report.target,
                    "passed": report.passed,
                    "checks": report.checks,
                    "errors": report.errors,
                },
                indent=2,
            )
        )
    else:
        print(f"Audit: {report.target}")
        for line in report.checks:
            print(f"  {line}")
        for line in report.errors:
            print(f"  {line}", file=sys.stderr)
        print(f"Result: {'PASS' if report.passed else 'FAIL'}")

    return 0 if report.passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
