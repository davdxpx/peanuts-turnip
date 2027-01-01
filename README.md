<p align="center">
  <img src="docs/images/peanuts-turnip.svg" alt="Peanuts Turnip" width="128">
</p>

<h1 align="center">Peanuts Turnip</h1>

<p align="center">
  Custom Mesa Turnip Vulkan driver for Adreno 6xx, 7xx, and 8xx, co-engineered with Peanuts Native.
</p>

<p align="center">
  <img alt="version" src="https://img.shields.io/badge/version-T13-1E5B3A">
  <img alt="patches" src="https://img.shields.io/badge/patches-110-F2B705">
  <img alt="GPUs" src="https://img.shields.io/badge/GPUs-Adreno%206xx%20%7C%207xx%20%7C%208xx-1E5B3A">
  <img alt="license" src="https://img.shields.io/badge/license-GPL--3.0--only-blue">
</p>

<div align="center">
  <a href="https://discord.gg/r6vBWKAqCK"><img src="https://img.shields.io/badge/Discord-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Discord"></a>&nbsp;<a href="https://github.com/igawa6/peanuts-native"><img src="https://img.shields.io/badge/Peanuts_Native-1E5B3A?style=for-the-badge&logo=android&logoColor=white" alt="Peanuts Native"></a>&nbsp;<a href="https://github.com/davdxpx/peanuts-kits"><img src="https://img.shields.io/badge/Peanuts_Kits-F2B705?style=for-the-badge&logoColor=3B2A1A" alt="Peanuts Kits"></a>
</div>

> [!NOTE]
> Current release line is Peanuts Turnip T13 (built on pinned Mesa 27.0.0-devel, commit `37685b9c3e`), verified on an AYN Thor (Adreno 740, V@0676). Releases are published on the [releases page](https://github.com/davdxpx/peanuts-turnip/releases). Adreno 6xx and 8xx packages are compile- and ELF-audited and need real-device testers.

## Contents

[By the numbers](#by-the-numbers) | [Real-game benchmarks](#real-game-benchmarks) | [Built with Peanuts Native](#built-with-peanuts-native) | [Driver features](#driver-features) | [Targets](#targets) | [Hardware status](#hardware-status) | [Quick start](#quick-start) | [Documentation](#documentation) | [Credits and license](#credits-and-license)

## By the numbers

Every figure below was measured on an AYN Thor (QCS8550, Adreno 740 at 680 MHz, kernel 5.15, Android API 33, Peanuts Native `0.3.0.7-core.1.7`) with full methodology and job logs in [docs/validation/pn13.md](docs/validation/pn13.md).

| Metric | `Peanuts-T13` (`a7xx-pgo`) | Comparison | Gain |
| --- | ---: | ---: | --- |
| Mutable RGBA8 render target (`target_bench`) | **0.210 ms/pass** | 1.072 ms (`Turnip-A730-v1.1.17`) / 1.170 ms (Qualcomm) | **5.1x faster** |
| Mutable RGBA16F render target (`target_bench`) | **0.455 ms/pass** | 1.983 ms (`Turnip-A730-v1.1.17`) / 2.220 ms (Qualcomm) | **4.4x faster** |
| UBWC mutable format probe (`ubwc_probe`) | **129 ok / 0 BAD** | 6/0 in `pn1`-`pn3`, 127/0 in `pn7`-`pn12` | **0 wrong texels** |
| Small-workgroup compute (`kinds.comp`, 12 kernels) | **11 of 12 ahead** | `32-bit int` 6.69 vs 13.40 ms, `branches` 7.08 vs 13.68 ms, `FMA` 9.38 vs 16.03 ms, `loads` 40.30 vs 51.51 ms | **1.2x to 2.0x faster** |
| Depth-only draw batches (`draw_bench`, 1000x200) | **734.6 us** | 1360.4 us (`Turnip-A730-v1.1.17`) / 1725.0 us (Qualcomm) | **1.85x faster** |
| Depth-only draw batches (`draw_bench`, 100x8000) | **3587.5 us** | 3869.3 us (`Turnip-A730-v1.1.17`) | **-281.8 us** |
| CPU command recording (`record_bench`) | **2282.8 us / 11.63M insns** | 2999.5 us / 16.57M insns (`pn11`) | **-23.9% time / -29.8% insns** |
| `.so` footprint (`a7xx-pgo` / `.eh_frame`) | **9.11 MB / 24 KB** | 10.49 MB / 319 KB (`pn12` `universal`) | **-1.38 MB total / -1.06 MB `.text`** |
| Peanuts Native Conformance | **18 / 18 PASS** | `mem.leak_10k`: 0 B, `depth_equal`: 0/918,540, `soak`: 535.7 fps | **0 failures** |
| Khronos Vulkan CTS 1.4.7.2 (`image`/`disp`/`sgfx`/`compute`) | **27,711 Pass** | 0 crashes, 0 GPU faults, 21 expected ext-absent failures | **0 regressions** |

## Real-game benchmarks

### Ocarina of Time (AYN Thor, Adreno 740 @ 680 MHz)

Direct comparison in `turnip-p13-cache` and `turnip-vs-qf-oot` using identical settings and save state:

| Driver | Cold 3D start | All 3D warm (fps / min) | Heavy 3D warm (`>=1500` draws) | GPU p50 / E2E p50 |
| --- | ---: | ---: | --- | ---: |
| **`Peanuts-T13` (`a7xx-pgo`)** | **116 s** | **29.4 / 19.3** | **28.3 fps, 33.4 ms GPU, 17.2 ms rec** | **27.5 / 36.5 ms** |
| `pn12` (`a7xx-opt`) | 122 s | 28.2 / 18.8 | 27.9 fps, 33.5 ms GPU, 19.0 ms rec | 33.1 / 52.8 ms |
| `pn11` (`universal`) | 136 s | 28.5 / 18.8 | 27.7 fps, 33.9 ms GPU, 18.1 ms rec | 27.8 / 38.9 ms |
| `Turnip-A730-v1.1.17` | 128 s | 27.6 / 17.9 | 26.3 fps, 35.1 ms GPU, 21.7 ms rec | 33.8 / 55.3 ms |

Earlier controlled Thor runs (`pn5`, same scene at 680 MHz, ~2150 draws, two runs each) against other community Turnip drivers: `pn5` 34.8 / 34.5 ms vs StevenMXZ `v27.0.0-R4-patch` 35.5 / 35.5 ms, Evenwake 36.2 / 35.9 ms, Banners-Turnip `v27.0.0-20261229-r3` 37.0 / 37.2 ms, and MrPurple `T31v2` 38.1 / 38.1 ms.

### Against Qualcomm System Driver (`V@0676`, Adreno 740)

| Game | `Peanuts-T13` (`a7xx-pgo`) | Qualcomm `V@0676` |
| --- | --- | --- |
| Mario Kart 8 Deluxe (race start) | **59.9 fps**, 9.8 / 10.0 ms (p50/p90) | 51-53 fps, 10.5-10.9 ms |
| Super Mario Odyssey (first scene) | **59.8 fps**, 7.7 / 7.8 ms (p50/p90) | 60 fps, 9.6 ms |
| Pokemon Legends: Z-A (language menu) | **29.9 fps**, 6.1 / 6.1 ms (p50/p90) | 30 fps, 9.0 ms |

Single device and controlled scenes: other games and GPUs can differ. Qualcomm values come from earlier matched runs on the same Thor (`pn5` comparison, 50-56 C starting GPU temperature). Ocarina of Time closed after roughly a minute on Qualcomm with Turnip-tuned settings. In the synthetic CPU-only `record_bench`, `Turnip-A730-v1.1.17` still scores 1834.4 us / 9.73M insns (and 564.9 vs 642.6 us on `200 passes of 1 draw`), partly because it ships patches like `!43714` that break multiview tests in Mesa CI and are left out here on purpose; see [docs/PATCHES.md](docs/PATCHES.md).

## Built with Peanuts Native

Generic Turnip builds are compiled blind against Vulkan conformance suites. `peanuts-turnip` is developed alongside Peanuts Native so the engine and driver use shared contracts instead of filename guesses or unsafe workarounds:

- **Rootless GPU clock floor (`DM_VK_GPU_FLOOR`):** requests `KGSL_CONTEXT_PWR_CONSTRAINT` in context-only mode (`TU_PWR_CONSTRAINT_MODE=2`), letting Peanuts Native stabilize Adreno clocks without root and without per-submit ioctl flags.
- **Zero-copy guest memory import (`DM_VK_GIDENT` / `DM_VK_RAWLOAD`):** implements `VK_EXT_external_memory_host` over KGSL userptr (`0003`, `0010`, `0011`, `0012`) with IO coherence, 64 KiB safe windows on A7xx/A8xx, big GPU page alignment, and heap-budget exclusion. Because KGSL limits identical GPU/CPU addresses to `0x1000000000..0x4000000000`, use `DM_VK_GIDENT=0` and `DM_VK_RAWLOAD=1` outside that window.
- **Firmware-aware Adreno 740 UBWC auto-detection:** ships as `vulkan.ad0xxx.so` with no hardcoded `enable_tp_ubwc_flag_hint`, so Peanuts Native chooses the right behavior for `V@ >= 700` versus `V@ < 700` firmware automatically.
- **Batched occlusion queries (`TU_OQ_WFI=2`) and zero-submit present:** one wait per render pass and one copy packet per 32-bit query, plus Android WSI fence export without an empty `QueueSubmit2` round-trip.
- **Switch/NVN shader and subgroup correctness:** preserves helper lanes in fragment shuffles, fixes an upstream Mesa subgroup-scan loop-exit reconvergence bug (keeping `mark_jp()` blocks non-empty), adds A740 VS-spill waits, resends stale dynamic states after baked pipelines, and keeps persistent feedback loops out of tile memory across passes.
- **4-game PGO trained inside Peanuts Native:** `a7xx-pgo` is compiled with Full LTO and `-fsplit-machine-functions` using a 2.1 MB profile (7,913 functions, 1.19B peak count) recorded on Thor running Ocarina of Time, Mario Kart 8 Deluxe, Super Mario Odyssey, and Pokemon Legends: Z-A.
- **HUD-safe naming, versioned capability contract, and LMKD headroom:** short `Peanuts-T13-*` names fit Peanuts Native's 18-character in-game overlay with zero truncation and keep each target's pipeline cache isolated. `meta.json` and `manifest.json` declare `peanutsContract: 1`, `supportsQueryWaitSkip: true`, `supportsHostPtrImport: true`, and per-target `capabilities`. `TU_LMKD_HEADROOM_PCT=12` reserves RAM headroom to avoid Android LMKD kills during long play sessions. Keep `DM_VK_CLASSIC_RP=0` when using Turnip.

## Driver features

### GPU, tiling, and shader compiler

- Small-workgroup compute merging (`0025`, `FD_DEV_FEATURES=merge_small_workgroups=0` to toggle) and 2D tile-aligned dispatch scheduling for compressed textures.
- Lazy UBWC-until-foreign-view (`0024`) plus compatible mutable swap tiling (`0042`) so images stay compressed until an incompatible view is actually used.
- Depth-only varying stripping and temporary `noop_fs` linking for complete non-XFB depth-only pipelines (`0040`), keeping VS intact for equal-depth invariance.
- Early-Z without LRZ for safe depth-writing shaders (`0041`) plus full LRZ preservation across depth clears, stencil-only draws, `EQUAL` tests, and side-effect draws.
- Loop-priority UBO/global-const constfile promotion (`0006`), structural no-op pass skips in `ir3_optimize_loop()` (`0005`), serialized retained pipeline-library LTO NIR (`0027`), and deferred `safe_const_variant` compilation (`0028`).
- 35 curated upstream Mesa backports and open MR fixes (pipeline memory, sparse images, scheduler false deps, uniform SSBO `ldib`, early preambles, 32-bit KGSL IBs, contiguous liveness bitsets, and more).

### CPU recording and submit fast paths

- Pre-baked device-constant `tu_init_hw()` PM4 prefix replayed via `memcpy()` (`0034`).
- Cached `tu_cs` current BO with power-of-two alignment bitmasks (`0032`), direct `tu_CmdPushDescriptorSetKHR` inline writer (`0033`), 1 KiB relaxed-atomic vertex format LUT (`0030`), and thread-local dynamic tiling cache (`0035`).
- Single `shared_lock` steady-state GMEM/sysmem autotuner with packed atomic CAS 2-vote debounce, 1-in-64 backoff, 1-in-1024 reap throttle, and inline batch reuse (`0039`).
- KGSL submit fast path (`0014`) skipping syncobj merges when `wait_count == 0`, lock-free retired timestamp cache (`0007`), and primary-CB CCU flush elision (`0038`).

### Safety and binary hygiene (what I leave out)

- Strict IEEE floating-point (no `-ffast-math`, no `-fmerge-all-constants`) and no SVE/SVE2 on A8xx.
- No swapchain UBWC bit `0x10000000` on A8xx (hard-lock/corruption risk) and blacklisted Mesa commit `c5ef4bdfab`.
- Rejects `!43714` (breaks multiview dynamic rendering in Mesa CI), `!37924` (signed-zero FP bug), and `TU_IR3_SCHED_LOWER_LIVE` for fragment shaders (3x GPU time on A650).
- `-ffunction-sections`, `-fdata-sections`, `-fomit-frame-pointer`, `-fno-unwind-tables`, static `libc++`, 16 KB `PT_LOAD` alignment (Android 15+), plus automated `elf_audit.py` and `contract_check.py` gates.

## Targets

| Target | HUD `meta.name` | GPUs | Min API | CPU Flags / LTO / PGO | `.so` Size | Patches |
| --- | --- | --- | ---: | --- | ---: | ---: |
| `universal` | `Peanuts-T13-univ` | Adreno 6xx / 7xx / 8xx | 31 | `-march=armv8-a`, Full LTO | 10,092,337 B | 110 |
| `a6xx-opt` | `Peanuts-T13-a6xx` | Adreno 6xx (612-690) | 31 | `-march=armv8.2-a -mtune=cortex-x1`, Full LTO | 9,895,729 B | 110 |
| `a7xx-opt` | `Peanuts-T13-a7xx` | Adreno 7xx (720-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3`, Full LTO (no `--novs`) | 9,895,729 B | 110 |
| `a7xx-pgo` | `Peanuts-T13-7pgo` | Adreno 7xx (725-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3`, Full LTO, 4-game PGO + split functions | 9,109,297 B | 110 |
| `a8xx-gen8` | `Peanuts-T13-a8xx` | Adreno 8xx (810-850) | 34 | `-march=armv8.6-a+fp16+dotprod -mtune=cortex-x4` (no SVE/SVE2), Full LTO | 9,895,729 B | 108 |

## Hardware status

- **Adreno 740 (AYN Thor, V@0676):** fully validated for `universal`, `a7xx-opt`, and `a7xx-pgo` (`groups_check`, `ubwc_probe` 129/0, Ocarina of Time cold/warm, MK8D, SMO, Legends Z-A, Conformance 18/18, and all 4 Khronos CTS suites on `a7xx-pgo`).
- **Adreno 840 / 845:** earlier builds ran 14 minutes of Xenoblade Chronicles: Definitive Edition on Adreno 840 (`pn7`, 9.2-9.3 ms GPU time) and 11 minutes of Breath of the Wild on Adreno 845 (`pn4`) without GPU errors. Still experimental; `pn13` needs device runs.
- **Adreno 830:** `verify/host_ptr_test.c` only, no game test yet.
- **Adreno 6xx and other 8xx:** compile-, ELF-, and host-verified only. If you have one of these devices, testers are welcome.

## Quick start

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

Audit a packaged archive or run a device smoke test:

```bash
python3 verify/elf_audit.py dist/<driver>.zip
ANDROID_SERIAL=<serial> bash verify/device_smoke.sh dist/<driver>.zip
```

Pinned toolchain in [`config/mesa.lock.json`](config/mesa.lock.json): Mesa commit `37685b9c3e315ed372fd2415a8270c52450d0c0a`, Android NDK `r28c` (`28.2.13676358`), output library and SONAME `vulkan.ad0xxx.so`.

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) - Three-layer architecture, build flow, and Peanuts Native contract.
- [`docs/PATCHES.md`](docs/PATCHES.md) - All 110 active patches, their sources, and what I left out.
- [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md) - Target selection, device profiles, and compatibility matrix.
- [`docs/PGO.md`](docs/PGO.md) - `a7xx-pgo` trace collection, merging, rebuild, and A/B validation.
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) - Known A6xx/A7xx/A8xx issues, env toggles, and fixes.
- [`docs/RELEASE.md`](docs/RELEASE.md) - Pre-release gates, manifest layout, and tagging checklist.
- [`docs/validation/README.md`](docs/validation/README.md) - Per-version measurements, correctness probes, tester logs, and regressions from `pn1` to `pn13`.

## Credits and license

`peanuts-turnip` is licensed under the [GNU General Public License v3.0 only](LICENSE) (`GPL-3.0-only`). Upstream Mesa 3D / Freedreno / Turnip MIT notices and community attributions are preserved in [`NOTICE`](NOTICE) and [`CREDITS.md`](CREDITS.md).
