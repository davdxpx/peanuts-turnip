# peanuts-turnip

GPL-3.0-only, multi-generation Turnip (Mesa Freedreno Vulkan) build pipeline
and AdrenoTools packager for Android Adreno 6xx, 7xx, and 8xx GPUs, tuned for
Peanuts Native (`pn3` patch wave; `pn2` baseline verified on device).

## Targets

| Target | GPUs | Min API | CPU Flags | LTO / PGO | Patch Series |
| --- | --- | --- | --- | --- | --- |
| `universal` | Adreno 6xx / 7xx / 8xx | 31 | `-march=armv8.2-a+fp16+dotprod` | Full LTO / off | `patches/series/universal.series` |
| `a6xx-opt` | Adreno 6xx (610-690) | 31 | `-march=armv8.2-a+fp16+dotprod -mtune=cortex-x1` | Full LTO / off | `patches/series/a6xx-a7xx.series` |
| `a7xx-opt` | Adreno 7xx (710-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / off (`--novs`) | `patches/series/a7xx.series` |
| `a7xx-pgo` | Adreno 7xx (725-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / use (`a7xx-pgo`, `a7xx-pgo-novs`) | `patches/series/a7xx.series` |
| `a8xx-gen8` | Adreno 8xx (810-850) | 34 | `-march=armv8.6-a+fp16+dotprod -mtune=cortex-x4` (no SVE/SVE2) | Full LTO / off | `patches/series/a8xx.series` |

## Latest Local Build Lines (`27.0.0-pn3` / `27.0.0-pn2`)

- **`27.0.0-pn3`** adds 5 minimal patches on Mesa `37685b9c3e`:
  `TU_PWR_CONSTRAINT_MODE=2` context-only power constraints, lock-free
  `kgsl_retired_ts[64]` cache with atomic `kgsl_syncobj` waits, 100 ms cached
  `MemAvailable` with `TU_LMKD_HEADROOM_PCT` (default `12`), BLAKE3 env cache
  UUID keying, and `TU_AUTOTUNE_STEADY_DIV`/`TU_AUTOTUNE_HYSTERESIS_PCT`
  deadband throttling. All 4 targets (`a7xx-opt`, `a7xx-pgo`, `universal`,
  `a8xx-gen8`) build cleanly and pass strict `verify/elf_audit.py`. Device A/B
  measurements against `pn2` should be confirmed on Thor before release.
- **`27.0.0-pn2`** tested on AYN Thor (Snapdragon 8 Gen 2 / Adreno 740) with Peanuts Native
  Core v2 `0.1.7` (`5f0ab5e113`) in *The Legend of Zelda: Ocarina of Time*
  remake (`720p-min`, Kokiri Forest): `a7xx-pgo` (trained on merged MK8D + OoT
  Adreno 740 traces, `7,789` functions) reached `28.1 fps`, `33.5/34.8 ms` GPU
  busy p50/p90, and `17.6 ms` replay recording at `1,767` draws with zero hangs
  or crashes.
- All release and PGO ZIPs (`universal`, `a6xx-opt`, `a7xx-opt`, `a7xx-pgo`,
  `a7xx-pgo-novs`, `a8xx-gen8`) pass strict `verify/elf_audit.py` checks
  (16 KB `PT_LOAD`, `DT_SONAME=vulkan.ad0xxx.so`, static `libc++`, no
  `libbacktrace.so`, no stray `__llvm_prf*` symbols).

## Peanuts Native Integration (`pn3`)

- Declares `supportsQueryWaitSkip: true` and `supportsHostPtrImport: true` in
  `meta.json` and `dist/manifest.json`.
- Supports `DM_VK_GIDENT` and `DM_VK_RAWLOAD=2` via KGSL
  `VK_EXT_external_memory_host` import (`00-android-kgsl/0003-kgsl-host-ptr-import.patch`).
- Supports `DM_VK_GPU_FLOOR` natively without root via
  `KGSL_CONTEXT_PWR_CONSTRAINT` (`00-android-kgsl/0001-kgsl-power-constraint.patch`).
- Ships as `vulkan.ad0xxx.so` with no hardcoded Adreno 740 UBWC hint so Peanuts
  Native auto-detects `V@ >= 700` vs `V@ < 700` firmware.
- Keep `DM_VK_CLASSIC_RP=0` (classic render passes off) when using Turnip.

## Pinned Toolchain

See [`config/mesa.lock.json`](config/mesa.lock.json):

- Mesa commit: `37685b9c3e315ed372fd2415a8270c52450d0c0a` (`27.0.0-devel`, newer than blacklisted `c5ef4bdfab`)
- Android NDK: `r28c` (`28.2.13676358`)
- Output library and SONAME: `vulkan.ad0xxx.so`
- Build profile: Vulkan-only KGSL, strict IEEE FP (no `-ffast-math`), Full LTO, static `libc++`, 16 KB `PT_LOAD` alignment

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) - Pipeline layout, build flow, and Peanuts Native contract.
- [`docs/PATCHES.md`](docs/PATCHES.md) - Active `pn3` patch stack and ecosystem research / next-wave MRs.
- [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md) - Target selection, device profiles, and Peanuts Native matrix.
- [`docs/PGO.md`](docs/PGO.md) - `a7xx-pgo` trace collection, merging, rebuild, and A/B validation.
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) - Known A6xx/A7xx/A8xx issues, env overrides, and fixes.
- [`docs/RELEASE.md`](docs/RELEASE.md) - Pre-release gates, manifest layout, and tagging checklist.

## Quick Start

Build the reproducible container image:

```bash
docker build -t peanuts-turnip-builder -f build/Dockerfile .
```

Build and audit a target:

```bash
python3 build/build.py \
  --target a7xx-opt \
  --mesa-src /opt/mesa-src \
  --ndk /opt/android-ndk-r28c \
  --out dist
```

Audit any packaged ZIP directly:

```bash
python3 verify/elf_audit.py dist/<driver>.zip
```

Run a device smoke test against the Peanuts Native test app:

```bash
ANDROID_SERIAL=<serial> bash verify/device_smoke.sh dist/<driver>.zip
```

## License

`peanuts-turnip` is licensed under the
[GNU General Public License v3.0 only](LICENSE) (`GPL-3.0-only`). Upstream
Mesa 3D / Freedreno / Turnip MIT notices and community attributions are
preserved in [`NOTICE`](NOTICE) and [`CREDITS.md`](CREDITS.md).
