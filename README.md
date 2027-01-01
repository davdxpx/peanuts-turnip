<p align="center">
  <img src="docs/images/peanuts-turnip.svg" alt="Peanuts Turnip" width="128">
</p>

<h1 align="center">Peanuts Turnip</h1>

<p align="center">
  Custom Mesa Turnip Vulkan driver for Adreno 6xx, 7xx, and 8xx, co-engineered with Peanuts Native.
</p>

<p align="center">
  <img alt="version" src="https://img.shields.io/badge/version-T14-1E5B3A">
  <img alt="patches" src="https://img.shields.io/badge/patches-119-F2B705">
  <img alt="GPUs" src="https://img.shields.io/badge/GPUs-Adreno%206xx%20%7C%207xx%20%7C%208xx-1E5B3A">
  <img alt="license" src="https://img.shields.io/badge/license-GPL--3.0--only-blue">
</p>

<div align="center">
  <a href="https://discord.gg/r6vBWKAqCK"><img src="https://img.shields.io/badge/Discord-5865F2?style=for-the-badge&logo=discord&logoColor=white" alt="Discord"></a>&nbsp;<a href="https://github.com/igawa6/peanuts-native"><img src="https://img.shields.io/badge/Peanuts_Native-1E5B3A?style=for-the-badge&logo=android&logoColor=white" alt="Peanuts Native"></a>&nbsp;<a href="https://github.com/davdxpx/peanuts-kits"><img src="https://img.shields.io/badge/Peanuts_Kits-F2B705?style=for-the-badge&logoColor=3B2A1A" alt="Peanuts Kits"></a>
</div>

> [!NOTE]
> Current release line is **Peanuts Turnip T14** (built on pinned Mesa 27.0.0-devel, commit `37685b9c3e`), verified on an AYN Thor (Adreno 740, V@0676) and on a Xiaomi `2609BPN61G` (Adreno 845, Android 17). Releases follow clean `Peanuts-T14-{universal,a6xx,a7xx,a7xx-pgo,a8xx}.zip` naming on the [releases page](https://github.com/davdxpx/peanuts-turnip/releases). Adreno 6xx and other 8xx packages are compile- and ELF-audited and need real-device testers.

## Contents

[By the numbers](#by-the-numbers) | [Real-game benchmarks](#real-game-benchmarks) | [Why T14 is smaller (zero features removed)](#why-t14-is-smaller-zero-features-removed) | [Built with Peanuts Native](#built-with-peanuts-native) | [Driver features](#driver-features) | [Targets](#targets) | [Hardware status](#hardware-status) | [Quick start](#quick-start) | [Documentation](#documentation) | [Credits and license](#credits-and-license)

## By the numbers

Every figure below was measured on an AYN Thor (QCS8550, Adreno 740 at 680 MHz, kernel 5.15, Android API 33, Peanuts Native `0.3.0.7-core.1.7`) with full methodology and job logs in [docs/validation/pn14.md](docs/validation/pn14.md).

| Metric | `Peanuts-T14` (`a7xx-pgo`) | `Peanuts-T13` (`a7xx-pgo`) | Known Reference Drivers | Gain vs T13 / Ref |
| --- | ---: | ---: | --- | --- |
| CPU command recording (`record_bench`) | **1,823.0 us / 9.42M insns** | 2,282.8 us / 11.63M | 1,834.4 us (`Turnip-A730-v1.1.17`) / 5,313.6 us (`TurnipZ v0.6.0`) | **-20.1% vs T13, 2.92x vs TurnipZ** |
| 200 passes of 1 draw (`draw_bench`) | **507.9-509.2 us** | 642.6 us | 564.9 us (`Turnip-A730-v1.1.17`) / 710.3 us (`TurnipZ v0.6.0`) / 992.1 us (Qualcomm) | **-20.9% vs T13, -10% vs A730-v1.1.17** |
| 200 passes + clear (`draw_bench`) | **770.4-771.5 us** | 906.8 us | 824.6 us (`Turnip-A730-v1.1.17`) / 18,952.8 us (`TurnipZ v0.6.0`) / 2,015.2 us (Qualcomm) | **-15.0% vs T13, 2.6x vs Qualcomm** |
| Depth-only draws (`draw_bench`, 1000x200) | **601.2-601.3 us** | 734.6 us | 1,360.4 us (`Turnip-A730-v1.1.17`) / 1,420.9 us (`TurnipZ v0.6.0`) / 1,725.0 us (Qualcomm) | **-18.1% vs T13, 2.87x vs Qualcomm** |
| Depth-only draws (`draw_bench`, 100x8000) | **1,851.0-1,858.8 us** | 3,587.5 us | 1,910.6 us (`TurnipZ v0.6.0`) / 2,238.9 us (Qualcomm) / 3,869.3 us (`Turnip-A730-v1.1.17`) | **-48.3% vs T13, 1.21x vs Qualcomm** |
| 20 full-screen layers (`draw_bench`) | **3,108.7-3,165.5 us** | 4,984.8 us | 3,190.8 us (`TurnipZ v0.6.0`) | **-37.1% vs T13, faster than TurnipZ** |
| 20 full-screen layers, blended (`draw_bench`) | **3,192.4-3,207.0 us** | 4,956.9 us | 3,227.3 us (`TurnipZ v0.6.0`) | **-35.4% vs T13, faster than TurnipZ** |
| Mutable RGBA8 render target (`target_bench`) | **0.211 ms/pass** | 0.210 ms | 1.072 ms (`Turnip-A730-v1.1.17`) / 1.170 ms (Qualcomm) | **5.5x faster than Qualcomm** |
| Mutable RGBA16F render target (`target_bench`) | **0.465 ms/pass** | 0.455 ms | 1.983 ms (`Turnip-A730-v1.1.17`) / 2.102 ms (`TurnipZ v0.6.0`) / 2.220 ms (Qualcomm) | **4.8x faster than Qualcomm** |
| UBWC compressed format probe (`ubwc_probe`) | **257 ok / 0 BAD** | 129 ok / 0 BAD | 6/0 in `pn1`-`pn3`, 127/0 in `pn7`-`pn12` | **2x coverage vs T13, 0 wrong texels** |
| Small-workgroup compute (`kinds.comp`, 12 kernels) | **11 of 12 ahead** | 11 of 12 ahead | `32-bit int` 6.69 vs 13.40 ms, `FMA` 9.38 vs 16.03 ms, `loads` 40.30 vs 51.51 ms | **1.2x to 2.0x faster vs A730-v1.1.17** |
| `.text` code size (`a7xx-pgo` / `universal`) | **3.78 MB / 4.16 MB** | 5.07 MB / 6.09 MB | 4.51 MB (`TurnipZ v0.6.0`) | **-25.5% / -31.7% vs T13 (zero features cut)** |
| Peanuts Native Conformance | **18 / 18 PASS** | 18 / 18 PASS | 0 failures | **0 failures** |
| Khronos Vulkan CTS 1.4.7.2 (4 suites) | **27,711 Pass** | 27,711 Pass | 0 crashes, 0 faults, 21 expected ext-absent failures | **0 regressions** |

## Real-game benchmarks

### Ocarina of Time (AYN Thor, Adreno 740 @ 680 MHz)

Direct comparison using identical settings and save state (`T14` cold/warm vs `T13`, `TurnipZ v0.6.0`, `Turnip-A730-v1.1.17`, and earlier `pn11`/`pn12` runs):

| Driver | Cold 3D start | Warm 3D start | Heavy 3D warm (`>=1500` draws) | CPU replay rec |
| --- | ---: | ---: | ---: | ---: |
| **`Peanuts-T14` (`a7xx-pgo`)** | 127 s (~1,785 draws: **28.9 fps, 32.1/33.8 ms**) | **35 s** | **29.1 fps, 32.3/33.3 ms GPU** | **16.5 ms (CPU 16.2)** |
| `Peanuts-T13` (`a7xx-pgo`) | **116 s** | **35 s** | 28.3 fps, 33.4 ms GPU | 17.2 ms |
| `pn12` (`a7xx-opt`) | 122 s | **35 s** | 27.9 fps, 33.5 ms GPU | 19.0 ms |
| `pn11` (`universal`) | 136 s | **35 s** | 27.7 fps, 33.9 ms GPU | 18.1 ms |
| `TurnipZ v0.6.0` | 133 s (~1,790 draws: 32.8 ms) | N/A | 27.1 fps, 34.9 ms GPU | N/A |
| `Turnip-A730-v1.1.17` | 128 s | 27 s | 26.3 fps, 35.1 ms GPU | 21.7 ms |

### Comparison against well-known community Turnip drivers (MrPurple, StevenMXZ, Evenwake, Banners)

For context against drivers most users already know, here are the earlier controlled Thor runs on the same Kokiri Forest scene (Adreno 740 @ 680 MHz, ~2,150 draws, two runs each, recorded during the `pn5` baseline). `Peanuts-T14` has since shaved **another ~2.2-2.5 ms** off the `pn5` baseline on that heavy scene:

| Community Driver | Heavy 3D GPU time (two runs, same scene) | Delta vs `pn5` (same batch) |
| --- | ---: | ---: |
| `Peanuts-T5` (`pn5`, same batch) | **34.8 / 34.5 ms** | baseline |
| StevenMXZ `v27.0.0-R4-patch` | 35.5 / 35.5 ms | +0.7 to +1.0 ms slower |
| Evenwake | 36.2 / 35.9 ms | +1.4 ms slower |
| Banners-Turnip `v27.0.0-20261229-r3` | 37.0 / 37.2 ms | +2.2 to +2.7 ms slower |
| **MrPurple `T31v2`** | **38.1 / 38.1 ms** | **+3.3 to +3.6 ms slower** |

Because those community drivers were tested in the earlier `pn5` batch rather than the `T14` run, treat the delta against `T14` (`32.3 ms` warm heavy 3D) as approximate until a fresh re-run puts them side by side.

### Mario Kart 8 Deluxe, Super Mario Odyssey, Pokemon Legends: Z-A (AYN Thor)

| Game | `Peanuts-T14` (`a7xx-pgo`) | `Peanuts-T13` (`a7xx-pgo`) | `TurnipZ v0.6.0` | Qualcomm `V@0676` |
| --- | --- | --- | --- | --- |
| Mario Kart 8 Deluxe | **59.8 fps**, 9.7/9.9 ms GPU, **12.8/14.0 ms E2E** | 59.9 fps, 9.8/10.0 ms | 9.4/9.6 ms GPU, 13.2/15.9 ms E2E | 51-53 fps, 10.5-10.9 ms |
| Super Mario Odyssey | **59.9 fps**, 7.6/7.7 ms GPU, **2.6 ms CPU rec** | 59.8 fps, 7.7/7.8 ms | 7.5/7.6 ms GPU, 2.7 ms CPU rec | 60 fps, 9.6 ms |
| Pokemon Legends: Z-A | **29.9 fps**, 5.8/5.8 ms GPU, **1.5 ms rec** | 29.9 fps, 6.1/6.1 ms | 5.7/5.7 ms GPU, 2.3 ms rec | 30 fps, 9.0 ms |

Single device and controlled scenes: other games and GPUs can differ. Qualcomm values come from earlier matched runs on the same Thor (`pn5` comparison, 50-56 C starting GPU temperature); Ocarina of Time closed after roughly a minute on Qualcomm with Turnip-tuned settings. In MK8D, Z-A, and SMO, `TurnipZ v0.6.0` still measures 0.1-0.3 ms lower GPU-busy time while `Peanuts-T14` finishes frames faster end-to-end (MK8D -1.9 ms p90) and records faster on CPU (Z-A -35%, SMO -0.1 ms). I keep `enable_tp_ubwc_flag_hint` unlocked instead of hardcoding `1` on Adreno 740 to avoid `V@0676` firmware corruption.

## Why T14 is smaller (zero features removed)

No Vulkan extensions, shader compiler optimizations, or GPU features were removed in `T14`. The driver is smaller (`a7xx-pgo` `.so`: 9.11 MB -> 7.41 MB, `.text`: 5.07 MB -> 3.78 MB; `universal` `.text`: 6.09 MB -> 4.16 MB) purely from cleaner compilation and packaging:

1. **Single-generation chip template pruning (`-Dfreedreno-tu-chips={a6xx,a7xx,a8xx}`):** chip-specific builds no longer carry dead template instantiations for the other two GPU generations. `universal` still keeps all three generations (A6xx + A7xx + A8xx) and still dropped from 6.09 MB to 4.16 MB `.text`.
2. **Cold-library size optimization (`-Dfreedreno-cold-opt=-Oz`):** compile-time and static-table libraries (`libnir`, `libvtn`, `libfreedreno_ir3`, `_libir3decode`, `libfreedreno_perfcntrs`, `libvulkan_util`, and `vk_physical_device_features.c`) build with `-Oz`, while runtime draw/submit/render-pass hot paths stay `-O3` with Full LTO and PGO.
3. **Unused desktop profiler removed (`-Dfreedreno-rmv=false`):** compiles out AMD Radeon Memory Visualizer hooks that are never used on Android release builds.
4. **Unused provisional vendor beta extensions disabled (`-Dvulkan-beta=false`):** drops unused `AMDX` execution-graph and `NV` CUDA/displacement-micromap stubs that do not exist on Adreno.

Smaller `.text` keeps hot recording and draw loops inside the CPU L1 instruction cache, which directly helped push `record_bench`, `Ocarina of Time`, and `MK8D` ahead of `T13`.

## Built with Peanuts Native

Generic Turnip builds are compiled blind against Vulkan conformance suites. `peanuts-turnip` is developed alongside Peanuts Native so the engine and driver use shared contracts instead of filename guesses or unsafe workarounds:

- **Rootless GPU clock floor (`DM_VK_GPU_FLOOR`):** requests `KGSL_CONTEXT_PWR_CONSTRAINT` in context-only mode (`TU_PWR_CONSTRAINT_MODE=2`), letting Peanuts Native stabilize Adreno clocks without root and without per-submit ioctl flags.
- **Zero-copy guest memory import (`DM_VK_GIDENT` / `DM_VK_RAWLOAD`):** implements `VK_EXT_external_memory_host` over KGSL userptr (`0003`, `0010`, `0011`, `0012`) with IO coherence, 64 KiB safe windows on A7xx/A8xx, big GPU page alignment, and heap-budget exclusion. Because KGSL limits identical GPU/CPU addresses to `0x1000000000..0x4000000000`, use `DM_VK_GIDENT=0` and `DM_VK_RAWLOAD=1` outside that window.
- **No-snapshot contexts and opt-in dead-context recovery:** sets `KGSL_CONTEXT_NO_SNAPSHOT` by default to reduce kernel hang-capture stalls, and offers opt-in `TU_CONTEXT_RECOVERY=1` to probe dead contexts safely before reporting device loss.
- **Firmware-aware Adreno 740 UBWC auto-detection:** ships as `vulkan.ad0xxx.so` with no hardcoded `enable_tp_ubwc_flag_hint`, so Peanuts Native chooses the right behavior for `V@ >= 700` versus `V@ < 700` firmware automatically.
- **Batched occlusion queries (`TU_OQ_WFI=2`) and zero-submit present:** one wait per render pass and one copy packet per 32-bit query, plus Android WSI fence export without an empty `QueueSubmit2` round-trip.
- **Switch/NVN shader and subgroup correctness:** preserves helper lanes in fragment shuffles, fixes an upstream Mesa subgroup-scan loop-exit reconvergence bug (keeping `mark_jp()` blocks non-empty), adds A740 VS-spill waits, resends stale dynamic states after baked pipelines, and keeps persistent feedback loops out of tile memory across passes.
- **6-workload PGO trained on Thor:** `a7xx-pgo` uses Full LTO, `-fsplit-machine-functions`, and a weighted profile across Ocarina of Time, Mario Kart 8 Deluxe, Super Mario Odyssey, Pokemon Legends: Z-A, `record_bench`, and `draw_bench` so both game GMEM paths and CPU/SYSMEM hot paths stay warm.
- **HUD-safe naming, versioned capability contract, and LMKD headroom:** clean `Peanuts-T14-*` names fit Peanuts Native's 18-character in-game overlay with zero truncation and keep each target's pipeline cache isolated. `meta.json` and `manifest.json` declare `peanutsContract: 1`, `supportsQueryWaitSkip: true`, `supportsHostPtrImport: true`, and per-target `capabilities`. `TU_LMKD_HEADROOM_PCT=12` reserves RAM headroom to avoid Android LMKD kills during long play sessions. Keep `DM_VK_CLASSIC_RP=0` when using Turnip.

## Driver features

### GPU, tiling, and shader compiler

- **Opt-in in-driver temporal upscaling (`TU_ZSR`):** ships companion `libturnip_zsr.so` (`GPL-3.0-or-later`, lazy-loaded only when `TU_ZSR=1` or `2` is set; zero overhead when off) with a thread-safe 4-arg `zsr_wrap_gipa` ABI.
- **Binning VS and empty FS for depth-only pipelines (`0043`):** substitutes the binning vertex shader and empty fragment shader for depth-only pipelines with no discard, alpha-to-coverage, depth/stencil/sample-mask export, or memory writes.
- **Wave64 selector for high-varying A7xx fragment shaders (`0007`):** defaults on for A7xx (opt-in on A8xx via `TU_FS_WAVE64=1`) with release/acquire atomics and a `TU_DEFER_WAVE_ALLOC_DIS` toggle.
- **Mid-pass LRZ re-arm (`0044`):** safely re-arms LRZ on full-extent primary non-multiview mid-pass depth clears while preserving all existing LRZ guards across clears, stencil-only draws, `EQUAL` tests, and side-effect draws.
- **Expanded UBWC compression (`0024`, `0042`, `0045`):** lazy UBWC-until-foreign-view, compatible mutable swap tiling, and BGRA8/2-bpp demotion on A740 without `MUTABLEEN` (257 ok / 0 BAD texels).
- Small-workgroup compute merging (`0025`, `FD_DEV_FEATURES=merge_small_workgroups=0` to toggle) and 2D tile-aligned dispatch scheduling for compressed textures.
- Loop-priority UBO/global-const constfile promotion (`0006`), structural no-op pass skips in `ir3_optimize_loop()` (`0005`), serialized retained pipeline-library LTO NIR (`0027`), and deferred `safe_const_variant` compilation (`0028`).
- 35 curated upstream Mesa backports and open MR fixes (pipeline memory, sparse images, scheduler false deps, uniform SSBO `ldib`, early preambles, 32-bit KGSL IBs, contiguous liveness bitsets, and more).

### CPU recording and submit fast paths

- `[[gnu::hot]]` annotations, inline `tu_cs_alloc` fast-path, local `tu_cs` `cur` pointer caching, inline `VFD_INDEX_OFFSET` / `VFD_INSTANCE_START_OFFSET` on zero-offset indexed draws, direct 1-set descriptor emission, cached `ubwc_demotable` flags on `tu_image_view`, and reduced sysmem render-pass overhead (`0047`, `0048`).
- Pre-baked device-constant `tu_init_hw()` PM4 prefix replayed via `memcpy()` (`0034`).
- Cached `tu_cs` current BO with power-of-two alignment bitmasks (`0032`), direct `tu_CmdPushDescriptorSetKHR` inline writer (`0033`), 1 KiB relaxed-atomic vertex format LUT (`0030`), and thread-local dynamic tiling cache (`0035`).
- Single `shared_lock` steady-state GMEM/sysmem autotuner with CCU overdraw accounting (`0046`), packed atomic CAS 2-vote debounce, 1-in-64 backoff, 1-in-1024 reap throttle, and inline batch reuse (`0039`).
- KGSL submit fast path (`0014`) skipping syncobj merges when `wait_count == 0`, lock-free retired timestamp cache (`0007`), and primary-CB CCU flush elision (`0038`).

### Safety and binary hygiene (what I leave out)

- Strict IEEE floating-point (no `-ffast-math`, no `-fmerge-all-constants`) and no SVE/SVE2 on A8xx.
- No swapchain UBWC bit `0x10000000` on A8xx (hard-lock/corruption risk) and blacklisted Mesa commit `c5ef4bdfab`.
- Rejects `!43714` (breaks multiview dynamic rendering in Mesa CI), `!37924` (signed-zero FP bug), and `TU_IR3_SCHED_LOWER_LIVE` for fragment shaders (3x GPU time on A650).
- `-ffunction-sections`, `-fdata-sections`, `-fomit-frame-pointer`, `-fno-unwind-tables`, static `libc++`, 16 KB `PT_LOAD` alignment (Android 15+), plus automated `elf_audit.py` and `contract_check.py` gates.

## Targets

| Target | Archive | HUD `meta.name` | GPUs | Min API | CPU Flags / LTO / PGO | `.so` Size (`.text`) | Patches |
| --- | --- | --- | --- | ---: | --- | ---: | ---: |
| `universal` | `Peanuts-T14-universal.zip` | `Peanuts-T14-univ` | Adreno 6xx / 7xx / 8xx | 31 | `-march=armv8-a`, Full LTO | 8,121,937 B (4.16 MB) | 119 |
| `a6xx-opt` | `Peanuts-T14-a6xx.zip` | `Peanuts-T14-a6xx` | Adreno 6xx (612-690) | 31 | `-march=armv8.2-a -mtune=cortex-x1`, Full LTO | 7,209,369 B (3.58 MB) | 119 |
| `a7xx-opt` | `Peanuts-T14-a7xx.zip` | `Peanuts-T14-a7xx` | Adreno 7xx (720-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3`, Full LTO | 7,209,369 B (3.61 MB) | 119 |
| `a7xx-pgo` | `Peanuts-T14-a7xx-pgo.zip` | `Peanuts-T14-7pgo` | Adreno 7xx (725-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3`, Full LTO, 6-workload PGO | 7,405,977 B (3.78 MB) | 119 |
| `a8xx-gen8` | `Peanuts-T14-a8xx.zip` | `Peanuts-T14-a8xx` | Adreno 8xx (810-850) | 34 | `-march=armv8.6-a+fp16+dotprod -mtune=cortex-x4` (no SVE/SVE2), Full LTO | 7,209,369 B (3.61 MB) | 117 |

Every archive also includes optional companion `libturnip_zsr.so` (698,624 B, inactive unless `TU_ZSR=1` or `2`).

## Hardware status

- **Adreno 740 (AYN Thor, V@0676):** fully validated on `a7xx-pgo` (`groups_check` 7/7, `ubwc_probe` 257/0, `lod_probe`, `zsr_probe`, `context_recovery_test`, Ocarina of Time cold/warm with 4/4 clean screenshots, MK8D, SMO, Legends Z-A, Conformance 18/18, and all 4 Khronos CTS suites totaling 27,711 Pass).
- **Adreno 845 (Xiaomi `2609BPN61G`, Android 17):** `Peanuts-T14-a8xx` verified in Breath of the Wild 1.9.0 with a 60 fps cap (6,519 frames, ~3,852 median draws: **46.2-52.0 fps** unthrottled, **9.1-10.3 ms** GPU busy, **~0.70 us/draw** Turnip encoder cost, **0** faults/crashes/device losses, **0.16 s** warm prewarm of 807 pipelines; see [docs/validation/pn14.md](docs/validation/pn14.md)).
- **Adreno 840:** in earlier `pn10` Xenoblade Chronicles: DE tester logs on Xiaomi 17 Ultra, power draw dropped (`5.46 -> 4.47 W`, -18.1%), GPU busy time dropped (`11.50/12.60 -> 9.40/10.30 ms`, -18.3%), and 1% lows improved (`22.73 -> 26.14 fps`, +15.0%), with one 300++ ms spike traced to app-side `vk-enc`/`vk-replay` contention rather than Turnip. `T14` should improve CPU headroom on A840 further and needs a fresh tester run.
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
python3 verify/elf_audit.py dist/Peanuts-T14-a7xx.zip
ANDROID_SERIAL=<serial> bash verify/device_smoke.sh dist/Peanuts-T14-a7xx.zip
```

Pinned toolchain in [`config/mesa.lock.json`](config/mesa.lock.json): Mesa commit `37685b9c3e315ed372fd2415a8270c52450d0c0a` (`27.0.0-devel`), Android NDK `r28c` (`28.2.13676358`), output library and SONAME `vulkan.ad0xxx.so`.

## Documentation

- [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) - Three-layer architecture, build flow, and Peanuts Native contract.
- [`docs/PATCHES.md`](docs/PATCHES.md) - All 119 active patches, their sources, and what I left out.
- [`docs/BRAINSTORMING-ROADMAP.md`](docs/BRAINSTORMING-ROADMAP.md) - Root-cause analysis and engineering roadmap behind `T14`.
- [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md) - Target selection, device profiles, and compatibility matrix.
- [`docs/PGO.md`](docs/PGO.md) - `a7xx-pgo` trace collection, merging, rebuild, and A/B validation.
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) - Known A6xx/A7xx/A8xx issues, env toggles, and fixes.
- [`docs/RELEASE.md`](docs/RELEASE.md) - Pre-release gates, manifest layout, and tagging checklist.
- [`docs/validation/README.md`](docs/validation/README.md) - Per-version measurements, correctness probes, tester logs, and regressions from `pn1` to `pn14` (`T14`).

## Credits and license

`peanuts-turnip` is licensed under the [GNU General Public License v3.0 only](LICENSE) (`GPL-3.0-only`). The optional companion `libturnip_zsr.so` upscaler is licensed under `GPL-3.0-or-later`. Upstream Mesa 3D / Freedreno / Turnip MIT notices and community attributions are preserved in [`NOTICE`](NOTICE) and [`CREDITS.md`](CREDITS.md).
