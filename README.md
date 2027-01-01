# peanuts-turnip

GPL-3.0-only, multi-generation Turnip (Mesa Freedreno Vulkan) build pipeline
and AdrenoTools packager for Android Adreno 6xx, 7xx, and 8xx GPUs, tuned for
Peanuts Native.

## Targets

| Target | GPUs | Min API | CPU Flags | LTO / PGO | Patch Series |
| --- | --- | --- | --- | --- | --- |
| `universal` | Adreno 6xx / 7xx / 8xx, every arm64 CPU | 31 | `-march=armv8-a` | Full LTO / off | `patches/series/universal.series` |
| `a6xx-opt` | Adreno 6xx (612-690) | 31 | `-march=armv8.2-a -mtune=cortex-x1` | Full LTO / off | `patches/series/a6xx-a7xx.series` |
| `a7xx-opt` | Adreno 7xx (720-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / off | `patches/series/a7xx.series` |
| `a7xx-pgo` | Adreno 7xx (725-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / use (`a7xx-pgo`, `a7xx-pgo-novs`) | `patches/series/a7xx.series` |
| `a8xx-gen8` | Adreno 8xx (810-850) | 34 | `-march=armv8.6-a+fp16+dotprod -mtune=cortex-x4` (no SVE/SVE2) | Full LTO / off | `patches/series/a8xx.series` |

## State

27.0.0-pn12, 104 patches (`a8xx.series`: 102), checked on an AYN Thor (Adreno
740, system driver V@0676, kernel 5.15). No release yet.

In `turnip-voot2`, both `pn8` and `pn9` showed intermittent bright white
diagonal streaks and dotted particle/ribbon corruption across Kokiri Forest;
see [docs/validation/pn9.md](docs/validation/pn9.md). An ABBA check on `pn9`
(`turnip-v9-streak-ab`) reproduced the streaks with default settings
(`ab_on1` corrupted, `ab_on2` clean) and cleared them in both runs with
`FD_DEV_FEATURES=merge_small_workgroups=0` (`ab_off1` and `ab_off2` clean).
`pn10` fixes the cause (`cs_merge_shift` was lost when a compute shader loaded
from the shader cache, shrinking shared memory to 2 KB). Both cold and warm
cache runs on the Thor are clean; see
[docs/validation/pn10.md](docs/validation/pn10.md).

Ocarina of Time on the Thor at 680 MHz, the same scene with about 2150 draws,
two runs each in one session on 2026-12-29:

| Driver | GPU time per frame (median) |
| --- | --- |
| 27.0.0-pn5 | 34.8 / 34.5 ms |
| StevenMXZ v27.0.0-R4-patch | 35.5 / 35.5 ms |
| Evenwake | 36.2 / 35.9 ms |
| Banners-Turnip v27.0.0-20261229-r3 | 37.0 / 37.2 ms |
| MrPurple T31v2 | 38.1 / 38.1 ms |

One game on one device, so other games can look different. pn5 had 72 of its 83
patches then, and later runs are at 34.4 to 34.8 ms. This driver uses ideas and
patches from several of the others, see `CREDITS.md`.

pn6 is pn5 with one fix: images in a float format that are also read as integers
gave wrong texels.

pn7 is pn6 with one new patch, for Adreno 740. Emulators and compatibility layers
often allow views in any format on every image, and before Adreno 750 such an
image was not compressed. Now it is, until a view with an incompatible format is
really used. A 1080p render target that is drawn, blended and read, measured by
`verify/gpu/target_bench.c` on the Thor:

| Image | 27.0.0-pn6 | 27.0.0-pn7 | Qualcomm |
| --- | --- | --- | --- |
| RGBA8, any view format | 1.07 ms | 0.21 ms | 1.17 ms |
| RGBA16F, any view format | 2.13 ms | 0.46 ms | 2.24 ms |

Khronos tests (vulkan-cts-1.4.7.2) on the Thor, 2026-12-30: all 16590 tests of
`image.mutable` and `image.format_reinterpret` give the same as pn6, no failures.
So does a sample of 65501 tests from most other groups. 45 of those fail with
both, nearly all because the test asks for an extension the driver does not
have. `verify/gpu/loader.c` shows how to run them.

The table is the best case. Peanuts Native asks for no compression on such images, so
its games run as fast as with pn6.

pn8 is pn7 with two new patches:

- On Adreno 740 a workgroup of a compute shader takes as long with 16 threads as
  with 128, because each one gets a pair of waves of its own. The usual 8x8 used
  half of the GPU, and the 32 of many console games a quarter. Now several small
  workgroups run as one. `verify/gpu/occupancy.comp` measures this.
- When a scan over a subgroup (`subgroupExclusiveAdd` and the like) was the last
  thing in a branch, some threads never ran again. Mesa has this error too, as of
  2026-12-29. `verify/gpu/subgroup.comp` has the case.

Compute shaders in Ocarina of Time on the Thor, GPU time per frame in the same
scene, 2026-12-31, one run each. The shaders that stay as they were show how much
two runs differ:

| Compute shaders | 27.0.0-pn7 | 27.0.0-pn8 |
| --- | --- | --- |
| All | 14.2 ms | 12.9 ms |
| Those that run several workgroups as one | 9.6 ms | 8.6 ms |
| Those that stay as they were | 4.1 ms | 4.0 ms |
| The longest one, 32 threads | 2.58 ms | 2.18 ms |
| A tile pass, 32 threads | 0.75 ms | 0.49 ms |
| A full screen pass, 8x8 | 0.32 ms | 0.18 ms |

Super Mario Odyssey, Mario Kart 8 Deluxe and the menu of Legends Z-A hardly use
compute shaders and run as fast as with pn7.

pn9 is pn8 with one change: 2D shaders that run several workgroups as one
calculate x and y in pairs again. With pn8 the main shader of the frame
generation in Peanuts Native took 1.49 ms, with pn9 it takes 1.45 ms, as with
pn7. All compute shaders in Ocarina of Time take 13.1 ms with it, in one run.

pn10 is pn9 with one fix in `30-perf-cpu-mem/0025-merge-small-workgroups.patch`:
`v->shader_options.cs_merge_shift` was not restored when a compute shader was
loaded from the shader disk cache, so every cached shader with shared memory ran
with only 2 KB enabled (`SP_CS_CNTL_1.SHARED_SIZE = 1`) and overwrote offset 0.
`pn10` restores `cs_merge_shift` on deserialize, asserts `merge_shift <=
cs_merge_shift`, and hashes `cs_merge_shift` into the ir3 disk cache key. On the
Thor (`turnip-u10-cache`), both a cold run (`0 bytes read`) and a warm cache hit
(`39,290,285 bytes read`, 1439 shaders) rendered cleanly at 33.3 ms GPU time
(median around 2150 draws). `turnip-u10` passed 81 of 81 dispatches on all 13
groups and subgroup cases (plus `thread64`) for both `universal` and `a7xx-opt`,
and `turnip-reg-u10` passed 18 of 18 conformance tests (`mem.leak_10k`: 0 B).

Khronos tests with pn8: 5250 for subgroups in graphics shaders and 3450 for
dispatches pass, no failures, the same as with pn7. Of 8298 for compute shaders,
21 fail, all because they ask for an extension the driver does not have. The tests
for dispatches and compute shaders give the same with pn9. With pn10
(`universal`), all four suites pass with zero crashes and zero GPU faults:
`image` 10734 pass / 0 fail, `disp` 3450 pass / 0 fail, `sgfx` 5250 pass / 0
fail, and `compute` 8277 pass / 21 fail (all `VK_ERROR_EXTENSION_NOT_PRESENT`).

pn11 is pn10 with two fixes: `20-nvn-correctness/0006-scan-loop-exit.patch`
keeps a `nop` when `opt_jump()` removes the sole fallthrough jump of a scan-loop
exit block (so `mark_jp()` never receives an empty block on unmerged shaders
with a subgroup scan at the end of a branch; reproduced across Adreno 730, 740,
750, and 840, and verified 72 of 72 host compiles plus 38 of 38 `groups_check`
cases including `merge_small_workgroups=0` on the Thor), and
`30-perf-cpu-mem/0025-merge-small-workgroups.patch` adds a preventive WFI before
`CP_WAIT_FOR_ME` on Adreno 8xx in `tu_emit_merged_indirect_size()`. On the Thor,
both cold (`0 bytes read`) and warm (`42,958,021 bytes read`, 1530 shaders)
Ocarina of Time cache runs rendered cleanly at 33.3 / 33.1 ms GPU time,
conformance passed 18 of 18 on repeat (`mem.leak_10k`: 0 B after an initial
65,536 B flake), and Khronos `disp` (3450 pass / 0 fail) and `compute` (8277
pass / 21 fail, all `VK_ERROR_EXTENSION_NOT_PRESENT`) matched `pn10`. See
[docs/validation/pn11.md](docs/validation/pn11.md).

pn12 is pn11 with 18 new patches (4 upstream Mesa stability/memory backports,
4 autotuner guards, 9 CPU recording hotpath optimizations preserving UBWC
demotion, and 4 ir3/NIR/cache compile optimizations), short HUD-safe driver
names (`Peanuts-T12-univ` / `Peanuts-T12-a7xx`), unwind-table trimming, and
`a7xx-opt` built without `--novs` (eliminating the `pn11` vertex-bound
regression). On the Thor (`turnip-pn12-lab`), `record_bench` whole-frame time
dropped from 2999.5 us (16.567 M insns) to 2612.3 us (13.589 M insns, -12.9%
time / -18.0% insns vs `pn11`), `ubwc_probe` reported 0 of 921,600 wrong texels
and `groups_check` passed 81/81 on all 10 checked cases for both `universal`
and `a7xx-opt`. Both cold (`0 B`) and warm (`30,338,741 B`, 1423 shaders)
Ocarina of Time cache runs on `a7xx-opt` rendered cleanly with lower
`push descriptors` (0.85 / 0.88 ms vs 1.07 / 1.02 ms on `pn11`), conformance
passed 18 of 18 (`mem.leak_10k`: 0 B), and all four Khronos CTS suites passed
on `universal` (`image` 10734/0, `disp` 3450/0, `sgfx` 5250/0, `compute`
8277/21 `VK_ERROR_EXTENSION_NOT_PRESENT`, 0 crashes). See
[docs/validation/pn12.md](docs/validation/pn12.md).

Against Qualcomm's driver on the Thor (V@0676), 2026-12-30, two runs each, every
start at a GPU temperature of 50 to 56 degrees, pictures compared:

| Game | 27.0.0-pn5 | Qualcomm |
| --- | --- | --- |
| Mario Kart 8 Deluxe, start of a race | 60 fps, 9.8 to 10.1 ms | 51 to 53 fps, 10.5 to 10.9 ms |
| Super Mario Odyssey, first scene | 60 fps, 7.6 ms | 60 fps, 9.6 ms |
| Legends Z-A, language menu | 30 fps, 6.1 ms | 30 fps, 9.0 ms |

The times are GPU time per frame (median). Ocarina of Time is not in the table: it
closed after about a minute with Qualcomm's driver, with settings I made for
Turnip.

What the driver costs the CPU, measured without a game by
`verify/record/record_bench.c` (430 render passes and 4000 draws):

| Driver | CPU time per frame |
| --- | --- |
| 27.0.0-pn5 | 2.88 ms |
| StevenMXZ v27.0.0-R4-patch | 3.05 ms |
| Banners-Turnip v27.0.0-20261229-r3 | 3.09 ms |
| 27.0.0-pn4 | 3.12 ms |
| Evenwake | 3.21 ms |
| MrPurple T31v2 | 3.30 ms |

- Mario Kart 8 Deluxe and Super Mario Odyssey run at 60 fps, Legends Z-A runs at
  30 fps, all without a GPU hang or a crash. The Peanuts Native conformance app
  passes 18 of 18.
- `universal` is as fast as `a7xx-opt` in the game (34.4 and 34.5 ms). It takes
  0.9% more CPU time in the driver. If in doubt, use `universal`.
- **Adreno 845:** Breath of the Wild ran for 11 minutes on a tester's phone with a
  pn4 test build, without a GPU error. Still experimental.
- **Adreno 840:** Xenoblade Chronicles: Definitive Edition ran for 14 minutes on a
  tester's phone with pn7, without a GPU error and as fast as with Turnip Gen8
  V41 (9.2 and 9.3 ms of GPU time per frame). Still experimental.
- **Adreno 830:** only `verify/host_ptr_test.c` has run, no game.
- **Adreno 6xx and the other 8xx:** only checked on simulated GPUs. If you have
  such a phone, I am looking for testers.

## Peanuts Native Integration

- Declares `supportsQueryWaitSkip: true` and `supportsHostPtrImport: true` in
  `meta.json` and `dist/manifest.json`.
- Imports host memory with `VK_EXT_external_memory_host`. The GPU address is the
  CPU address only for memory between `0x1000000000` and `0x4000000000`, a limit
  of the kernel. `DM_VK_RAWLOAD=2` needs that for all guest memory: with a guest
  base outside of it use `DM_VK_GIDENT=0` and `DM_VK_RAWLOAD=1`, or lights and
  shadows are wrong.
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
- [`docs/PATCHES.md`](docs/PATCHES.md) - Every patch, its source, and what I left out.
- [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md) - Target selection, device profiles, and Peanuts Native matrix.
- [`docs/PGO.md`](docs/PGO.md) - `a7xx-pgo` trace collection, merging, rebuild, and A/B validation.
- [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) - Known A6xx/A7xx/A8xx issues, env overrides, and fixes.
- [`docs/RELEASE.md`](docs/RELEASE.md) - Pre-release gates, manifest layout, and tagging checklist.
- [docs/validation/README.md](docs/validation/README.md) - Per-version measurements, correctness checks, tester runs, and open regressions from pn1 to pn12.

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
