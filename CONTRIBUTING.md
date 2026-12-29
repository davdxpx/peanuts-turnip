# Contributing to peanuts-turnip

Thank you for contributing. Before opening a pull request, read and follow the
hard invariants below so every driver package remains safe, reproducible, and
compatible with Peanuts Native and AdrenoTools loaders.

## Hard Invariants

1. **GPL-3.0-only License**
   - All original scripts, configs, docs, workflows, and patches in this
     repository are licensed under `GPL-3.0-only` (see [`LICENSE`](LICENSE)).
   - Preserve all upstream MIT, BSD, Apache-2.0, and BSL-1.0 notices from
     Mesa 3D and community contributors in [`NOTICE`](NOTICE) and
     [`CREDITS.md`](CREDITS.md).
   - Add `SPDX-License-Identifier: GPL-3.0-only` headers to scripts and
     workflow files.

2. **Library Name and SONAME: `vulkan.ad0xxx.so`**
   - Packaged drivers must ship as `vulkan.ad0xxx.so` with `DT_SONAME` set to
     `vulkan.ad0xxx.so` and export the defined global symbol `HMI`.

3. **No Blacklisted Mesa Commit (`c5ef4bdfab`)**
   - Never base builds on or reference `c5ef4bdfab`, which Peanuts Native's
     `KnownDrivers.BAD` blacklists on Adreno 7xx GPUs.
   - `verify/elf_audit.py` fails if `c5ef4bdfab` appears in `meta.json`,
     `.rodata`, or `.dynstr`.

4. **Peanuts Native Capability Flags**
   - Release `meta.json` must declare `license: "GPL-3.0-only"`,
     `supportsQueryWaitSkip: true`, and `supportsHostPtrImport: true`.
   - `verify/elf_audit.py` enforces all three flags on release archives.

5. **16 KB Page Alignment**
   - Every `PT_LOAD` segment must be aligned to at least `0x4000` (16384 bytes)
     for Android 16 KB page-size compatibility.

6. **Static `libc++` and Strict `DT_NEEDED` Allowlist**
   - Never link `libc++_shared.so`. Use `-static-libstdc++`.
   - Only standard Android system libraries are allowed in `DT_NEEDED`.

7. **Strict IEEE Floating Point (No `-ffast-math`)**
   - Do not enable `-ffast-math`, unsafe math reassociation, or non-standard
     `-fmerge-all-constants`.

8. **No SVE or SVE2 on `a8xx-gen8`**
   - Build `a8xx-gen8` with `-march=armv8.6-a+fp16+dotprod -mtune=cortex-x4`.
   - Do not add `-msve`, `-msve2`, `+sve`, or `+sve2`.

9. **No Hardcoded A740 UBWC Hint**
   - Do not hardcode `enable_tp_ubwc_flag_hint` for Adreno 740 in profiles,
     `FD_DEV_FEATURES`, or patches. Rely on Peanuts Native auto-detection.

10. **No A8xx Swapchain UBWC Bit `0x10000000`**
    - Never enable swapchain UBWC bit `0x10000000` on Adreno 8xx.

11. **No Fragment-Stage `TU_IR3_SCHED_LOWER_LIVE`**
    - Do not enable fragment-stage `TU_IR3_SCHED_LOWER_LIVE` in driver patches
      or default runtime tuning profiles.

12. **PGO Instrumentation Hygiene**
    - Only pass `--allow-pgo-gen` to `verify/elf_audit.py` for temporary PGO
      training builds. Shipped release archives must contain zero
      `__llvm_profile_*` instrumentation symbols.

13. **Hardware Timer Check**
    - Confirm `timestampPeriod` reports roughly `52.08 ns` (19.2 MHz Qualcomm
      timer) on real devices using `verify/device_smoke.sh`.

## Formatting and Hygiene

- Use LF line endings (`\n`) only; never commit CRLF.
- Write code, comments, documentation, and commit messages in plain English.
- Avoid em dashes and en dashes in prose; use hyphens, colons, or commas.
- Keep `meta.json` under 4 KB (audit ceiling is 8 KB) and `name` at most 64
  characters.
- Keep AdrenoTools ZIP archives flat (no nested directories, at most 256
  entries).

## Local Checks Before Submitting

```bash
python3 -m py_compile build/build.py build/package.py build/pgo/merge_pgo.py verify/elf_audit.py
python3 -m json.tool config/mesa.lock.json > /dev/null
python3 -m json.tool config/targets.json > /dev/null
for f in config/profiles/*.json; do python3 -m json.tool "$f" > /dev/null; done
python3 build/build.py --target universal --dry-run
```
