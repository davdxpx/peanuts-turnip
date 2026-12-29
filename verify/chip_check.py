#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Check that a patched Mesa tree knows every GPU a target claims to support.

Turnip finds a GPU by the chip id the KGSL kernel driver reports. A chip that is
only listed in config/targets.json, but not in Mesa's device table, gets no
Vulkan device at all. This applies Mesa's own matching rule (dev_id_compare() in
src/freedreno/common/freedreno_dev_info.c) to the ids below.

Usage: chip_check.py <mesa source> [target ...]
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent

# Chip ids as KGSL reports them (KGSL_PROP_DEVICE_INFO).
KGSL_IDS = {
    "610": 0x06010000, "612": 0x06010200, "615": 0x06010500, "616": 0x06010600,
    "618": 0x06010800, "619": 0x06010901, "620": 0x06020001, "630": 0x06030001,
    "640": 0x06040001, "642": 0x06060010, "642L": 0x06030500, "643": 0x06030500,
    "644": 0x06060201, "650": 0x06050002, "660": 0x06060001, "680": 0x06080001,
    "690": 0x06090000,
    "710": 0x07010000, "720": 0x43020000, "722": 0x43020100, "725": 0x07030002,
    "730": 0x07030001, "732": 0x43030B00, "735": 0x43030B00, "740": 0x43050A01,
    "750": 0x43051401, "753": 0x43051701,
    "810": 0x44010000, "812": 0x44010200, "825": 0x44030000, "829": 0x44030A20,
    "830": 0x44050001, "830v1": 0x44050000, "831": 0x44050100, "840": 0x44050A31,
    "845": 0x44041430, "850": 0x44051431,
}

ANY_FUSE = 0xFFFF << 32
GPU_ID_RE = re.compile(r'^\s*GPUId\(\s*(?:chip_id\s*=\s*(0x[0-9A-Fa-f]+)|(\d+)(?:\s*,\s*(0x[0-9A-Fa-f]+))?)', re.M)


def device_table(mesa_src: Path) -> list[tuple[int, int]]:
    """Return (gpu_id, chip_id) of every entry, as freedreno_devices.py builds them."""
    text = (mesa_src / "src/freedreno/common/freedreno_devices.py").read_text(encoding="utf-8")
    table = []
    for chip, gpu, gpu_chip in GPU_ID_RE.findall(text):
        if chip:
            table.append((0, int(chip, 16)))
            continue
        gid = int(gpu)
        derived = (gid // 100) << 24 | (gid % 100 // 10) << 16 | (gid % 10) << 8 | 0xFF
        table.append((gid, int(gpu_chip, 16) if gpu_chip else derived))
    return table


def matches(entry: tuple[int, int], chip_id: int) -> bool:
    """dev_id_compare() for an id reported by KGSL."""
    ref_gpu, ref_chip = entry
    gpu_id = (chip_id >> 24 & 0xFF) * 100 + (chip_id >> 16 & 0xFF) * 10 + (chip_id >> 8 & 0xFF)
    if ref_gpu and gpu_id:
        return ref_gpu == gpu_id
    if ref_chip == chip_id:
        return True
    any_patch = ref_chip & 0xFF == 0xFF
    if any_patch and ref_chip & 0xFFFFFF00 == chip_id & 0xFFFFFF00:
        return True
    return ref_chip & ANY_FUSE == ANY_FUSE and ref_chip == chip_id | ANY_FUSE


def main(argv: list[str]) -> int:
    if not argv:
        print(__doc__, file=sys.stderr)
        return 2
    table = device_table(Path(argv[0]))
    targets = json.loads((REPO_ROOT / "config" / "targets.json").read_text(encoding="utf-8"))["targets"]
    missing = []
    for tid in argv[1:] or targets:
        for chip in targets[tid]["chips"]:
            if chip not in KGSL_IDS:
                missing.append(f"{tid}: no KGSL chip id known for Adreno {chip}, add it to KGSL_IDS")
            elif not any(matches(entry, KGSL_IDS[chip]) for entry in table):
                missing.append(f"{tid}: Mesa has no device entry for Adreno {chip} (0x{KGSL_IDS[chip]:08x})")
    if missing:
        print("FAIL: chip_check\n  - " + "\n  - ".join(missing), file=sys.stderr)
        return 1
    print(f"PASS: chip_check OK ({len(table)} Mesa device ids)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
