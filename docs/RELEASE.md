# Release Process

This checklist covers building, auditing, validating, and releasing a new
`peanuts-turnip` version (for example the `pn2` series).

## Versioning Convention

Public releases use short `T<N>` tags (for example `T13`; hotfixes `T13.1` or
`T13v2`) with release title `Peanuts Turnip T<N>`. HUD `meta.json` names follow
`Peanuts-T<N>-{univ,a6xx,a7xx,7pgo,a8xx}` (16 characters or fewer so they fit
Peanuts Native's 18-character overlay without truncation). The upstream Mesa
version (for example `Mesa 27.0.0-devel` and its pinned commit) goes into
release notes and technical metadata rather than the tag or title.

Release artifacts follow:

- `Peanuts-T<N>-universal.zip`
- `Peanuts-T<N>-a6xx.zip`
- `Peanuts-T<N>-a7xx.zip`
- `Peanuts-T<N>-a7xx-pgo.zip`
- `Peanuts-T<N>-a8xx.zip`

All 5 targets are tracked in `dist/manifest.json` alongside SHA-256 hashes,
byte sizes, chip lists, capability flags, and recommended runtime profiles.

## Pre-Release Gates

1. **License check:**
   - Repo ships `LICENSE` (full GPL-3.0-only text); `LICENSE-MIT` is removed.
   - `NOTICE` and `CREDITS.md` preserve upstream Mesa MIT notices and credit
     all community sources.
   - Every script and workflow carries `SPDX-License-Identifier: GPL-3.0-only`.
2. **Lint and config check (CI workflow `lint-and-audit.yml`):**
   - All JSON files in `config/` parse cleanly.
   - LF-only line endings (`CR=0`) across scripts, configs, docs, and workflows.
   - Zero em/en dashes in documentation and config files.
   - Zero forbidden compiler flags (`-ffast-math`, `-msve`, `-msve2`, `+sve`,
     `+sve2`) in `config/targets.json`.
   - Every entry referenced in `patches/series/*.series` exists on disk.
3. **Mesa rebase dry-run (`mesa-rebase-check.yml`):**
   - Weekly or pre-bump `git apply --check` confirms patch series readiness.
4. **Hard binary & archive audit (`verify/elf_audit.py`):**
   - Flat ZIP (`<= 256` entries, no nested directories).
   - `LICENSE` present in ZIP (GPL-3.0-only) and `meta.json["license"] == "GPL-3.0-only"`.
   - `meta.json` `< 8192` bytes, `schemaVersion == 1`, `name <= 64` chars.
   - `supportsQueryWaitSkip: true` and `supportsHostPtrImport: true`.
   - `libraryName == DT_SONAME == vulkan.ad0xxx.so`, exports defined `HMI`.
   - All `PT_LOAD` segments aligned `>= 0x4000` (16 KB).
   - Zero `libc++_shared.so` and strict Android `DT_NEEDED` allowlist.
   - Zero `c5ef4bdfab` occurrences in `meta.json`, `.rodata`, or `.dynstr`.
   - Zero `__llvm_profile_*` instrumentation symbols (release builds omit
     `--allow-pgo-gen`).
5. **Real-device smoke test (`verify/device_smoke.sh`):**
   - Tested only on the Peanuts Native test app
     (`dev.peanuts.android.test`).
   - Confirms driver install/selection and `timestampPeriod` within
     `52.08 +/- 0.10 ns` (19.2 MHz).
   - Compare before/after frame times, GPU busy, power, and memory in real
     games (say "should" for any claim not yet proven on real hardware).

## Packaging Checklist (for `build/package.py`)

When releasing under GPL-3.0-only, ensure the packager:

- Bundles `LICENSE` (GPL-3.0-only), `NOTICE`, and `MESA-LICENSE.txt` (not
  `LICENSE-MIT`).
- Writes `"license": "GPL-3.0-only"` in both `meta.json` and
  `dist/manifest.json`.
- Writes `"supportsQueryWaitSkip": true` and `"supportsHostPtrImport": true`
  in `meta.json`.

## Publishing Tags and Releases

Git tags and GitHub releases are created explicitly by the maintainer after all
audit and device smoke checks pass. Do not auto-publish unverified PGO or
experimental `a8xx-gen8` builds without device verification.
