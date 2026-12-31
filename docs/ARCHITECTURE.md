# Architecture

`peanuts-turnip` is a reproducible, GPL-3.0-only build pipeline and AdrenoTools
packager that compiles Mesa 3D's Freedreno/Turnip Vulkan ICD (`vulkan.ad0xxx.so`)
for Android Adreno 6xx, 7xx, and 8xx GPUs.

## Design Goals

1. **Reproducible builds from a pinned Mesa commit.** Every release locks the
   upstream Mesa commit, NDK revision, and SHA-256 checksums inside
   `config/mesa.lock.json`. I never build from floating branches for releases.
2. **Strict binary hygiene for Android 15+ and Peanuts Native.** Every packaged
   `.so` ships as `vulkan.ad0xxx.so`, exports `HMI`, links `libc++` statically,
   aligns all `PT_LOAD` segments to at least 16 KB (`0x4000`), and passes
   `verify/elf_audit.py`.
3. **Multi-generation optimization without breaking older silicon.** Instead of
   one compromise binary, I publish 5 targets spanning `armv8-a` through
   `armv8.6-a` (explicitly excluding SVE/SVE2 on A8xx), plus a profile-guided
   `a7xx-pgo` build.
4. **Native Peanuts Native integration.** Packages declare capability flags in
   `meta.json` (`supportsQueryWaitSkip: true`, `supportsHostPtrImport: true`,
   `license: "GPL-3.0-only"`) so Peanuts Native enables fast paths safely
   without guessing from driver filenames.

## Repository Layout

```text
peanuts-turnip/
  config/
    mesa.lock.json         # Pinned Mesa commit, NDK r28c, hard invariants
    targets.json           # 5 release targets (ISA, API, LTO, PGO, series)
    profiles/              # Per-generation runtime tuning JSON profiles
      a610-a619.json       # Compact-GMEM A6xx (sysmem default)
      a630-a640.json       # Mid/legacy flagship A6xx
      a650-a660.json       # SD 865/870/888 class A6xx
      a6xx.json            # Baseline A6xx fallback profile
      a710-a722.json       # Small-GMEM A7xx
      a730.json            # SD 8 Gen 1 / 8+ Gen 1 / 7+ Gen 2
      a740.json            # SD 8 Gen 2 (auto-detect UBWC policy)
      a750.json            # SD 8 Gen 3 / A753
      a810-a829.json       # Small-GMEM Gen8 (sysmem default)
      a830-a840.json       # Flagship Gen8 (A830/A831/A840/A845/A850)
      a8xx.json            # Baseline Gen8 fallback profile
  patches/
    00-android-kgsl/       # KGSL power constraint, zero-submit present,
                           # host-ptr import, gralloc UBWC guard
    10-chip-support/       # A7xx BR-only RB regs and UBO loads, A8xx sysmem
                           # default, A845/A850, A8xx LRZ and bindless fixes
    20-nvn-correctness/    # Occlusion query waits and copies, draw state fix
    30-perf-cpu-mem/       # Compute state dedup, command stream memory, LRZ
    40-ir3-compiler/       # Fewer-registers VS/CS, ir3 opt iters & novs
    50-mesa-backports/     # Mesa fixes and merge requests after the pin
    series/                # Target-specific ordered .series files
  build/
    Dockerfile             # Ubuntu 24.04 + NDK r28c + LLVM/BOLT image
    meson-android-aarch64.ini.in
    build.py               # Orchestrator: patch, configure, build, strip, audit
    package.py             # Deterministic flat AdrenoTools ZIP + manifest.json
    pgo/                   # Device trace collector + llvm-profdata merger
  verify/
    chip_check.py          # Every listed GPU has a Mesa device entry
    elf_audit.py           # Pure-stdlib ELF64 + ZIP + metadata hard gate
    device_smoke.sh        # adb push (exec-in + sha256) + 19.2 MHz timer check
  docs/                    # Architecture, patches, compat, PGO,
                           # troubleshooting, validation
    validation/            # Per-version benchmarks, tester runs, regressions
  .github/workflows/
    build-release.yml      # Matrix build, audit, manifest merge, release upload
    mesa-rebase-check.yml  # Weekly git apply --check against Mesa main
    lint-and-audit.yml     # SPDX, JSON, LF, dash, and series integrity checks
```

## Build Pipeline Data Flow

1. `build/build.py` reads `config/mesa.lock.json` and `config/targets.json`.
2. It validates the Mesa commit against `blacklistedCommits` (rejecting
   `c5ef4bdfab`) and checks compiler flags against forbidden options
   (`-ffast-math`, `-msve`, `-msve2`, `+sve`, `+sve2`).
3. It applies the target's quilt-style `.series` file onto the Mesa checkout
   via `git apply --check` (or recognizes already-applied patches via
   `--reverse --check`) and hashes the series into `tu-build-id`.
4. It renders `build/meson-android-aarch64.ini.in` with target `minApi`,
   `cpuFlags`, SONAME (`vulkan.ad0xxx.so`), and optional PGO/novs flags.
5. Meson builds only `vulkan_freedreno` with `-Dfreedreno-kmds=kgsl`,
   `-Dandroid-stub=true`, `-Db_lto=true`, `-Dshader-cache=enabled`, and all
   GL/GLES/EGL/GLX/GBM/LLVM frontends disabled.
6. `llvm-strip` strips unneeded symbols (or `--strip-debug` during PGO `gen`),
   and `patchelf --set-soname vulkan.ad0xxx.so` pins the SONAME.
7. `build/package.py` writes a deterministic flat AdrenoTools ZIP containing
   `vulkan.ad0xxx.so`, `meta.json`, `NOTICE`, `LICENSE`, and
   `MESA-LICENSE.txt`, then updates `dist/manifest.json`.
8. `verify/elf_audit.py` gates the final archive before release publication.

## Peanuts Native Integration Contract

`peanuts-turnip` exposes four integration hooks used by Peanuts Native:

- **`supportsQueryWaitSkip: true`** in `meta.json`: tells Peanuts Native the
  driver includes batched occlusion-query WFI and contiguous copy support
  (`20-nvn-correctness/0001-oq-batch-wfi-and-copy.patch`).
- **`supportsHostPtrImport: true`** in `meta.json`: signals support for
  `VK_EXT_external_memory_host` over KGSL
  (`00-android-kgsl/0003-kgsl-host-ptr-import.patch`).
- **`DM_VK_GIDENT`:** imports guest memory in place. The GPU address equals the
  CPU address only between `0x1000000000` and `0x4000000000` (KGSL's SVM window).
- **`DM_VK_RAWLOAD=2`:** lets shaders read guest addresses without a lookup. It
  is only right when all guest memory was imported at the same address. With a
  guest base at `0x4000000000` or above use `DM_VK_GIDENT=0` and
  `DM_VK_RAWLOAD=1`.

Always keep `DM_VK_CLASSIC_RP=0` (classic render passes off) when running
Turnip in Peanuts Native, because Turnip natively accelerates dynamic
rendering.

## Three-Layer Extensible Architecture

To scale driver updates across multiple Adreno generations and Mesa rebases
without silent drift, the repo enforces three distinct layers:

1. **Layer 1: Capability Contract (`config/capabilities.json`).**
   Defines the versioned `peanutsContract: 1` schema mapping each driver
   capability key to its runtime environment toggle, Peanuts Native `core-v2`
   consumer knob, and release origin. `build/package.py` embeds both
   `peanutsContract: 1` and each target's boolean `capabilities` map into
   `meta.json` and `dist/manifest.json` while keeping the top-level
   `schemaVersion: 1`, `supportsQueryWaitSkip: true`,
   `supportsHostPtrImport: true`, and `libraryName: "vulkan.ad0xxx.so"` fields
   unchanged.
2. **Layer 2: Patch Registry and Integrity Gate (`patches/registry.json` +
   `verify/contract_check.py`).**
   Every patch under `patches/` is tracked with its lifecycle status
   (`active` or `candidate`), target `.series` files, runtime `envToggle`,
   `affectsCacheUuid` flag, upstream reference, and risk rating.
   `verify/contract_check.py` runs in CI to guarantee that targets match
   `config/capabilities.json`, active patches match the exact `.series` files
   on disk, no stray `.patch` files exist, forbidden compiler flags are absent,
   and all checked files stay LF-only.
3. **Layer 3: Evidence Gate (`verify/bench_driver.py` + `verify/elf_audit.py`
   + ABBA PGO loop).**
   Before promoting any candidate patch or driver build, `verify/elf_audit.py`
   verifies ELF/ZIP hygiene and `verify/bench_driver.py` compares Peanuts
   Native runtime logs (`pace up to frame`, `pace cost`, `pace work`,
   `pass ends`, `[RED]`, `GPU hang`, `CRASH`/`Fatal signal`, and
   `MemAvailable`) using both matched-draw windows and median aggregation across
   high-draw windows.
