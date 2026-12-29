# GPU and Target Compatibility

## Release Targets (`config/targets.json`)

| Target | GPUs | Min API | CPU Flags | LTO / PGO | Patch Series |
| --- | --- | --- | --- | --- | --- |
| `universal` | A6xx / A7xx / A8xx | 31 (Android 12+) | `-march=armv8-a` | Full LTO / off | `patches/series/universal.series` |
| `a6xx-opt` | A6xx (612-690) | 31 (Android 12+) | `-march=armv8.2-a -mtune=cortex-x1` | Full LTO / off | `patches/series/a6xx-a7xx.series` |
| `a7xx-opt` | A7xx (720-753) | 31 (Android 12+) | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / off (supports `--novs`) | `patches/series/a7xx.series` |
| `a7xx-pgo` | A7xx (725-753) | 31 (Android 12+) | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / use (supports `--novs`) | `patches/series/a7xx.series` |
| `a8xx-gen8` | A8xx (810-850) | 34 (Android 14+) | `-march=armv8.6-a+fp16+dotprod -mtune=cortex-x4` (no SVE/SVE2) | Full LTO / off | `patches/series/a8xx.series` |

## Which Target Should I Pick?

- **Adreno 610** (Snapdragon 460, 662, 665, 680, 685) **and Adreno 710**
  (Snapdragon 6 Gen 1, 7s Gen 2): use **`universal`**. The CPU cores of these
  phones lack instructions the optimized builds use, and the driver would crash
  with `SIGILL`.
- **Snapdragon 6xx / 7xx / 8xx with Adreno 612-690** (SD 845, 855, 865, 870,
  888, 765G, 778G, Retroid Pocket 5 / Mini, Odin 1): use **`a6xx-opt`** or
  `universal`.
- **Snapdragon 8 Gen 1 / 8+ Gen 1 / 7+ Gen 2 / 7+ Gen 3 / 8 Gen 2 / 8 Gen 3 /
  8s Gen 3** (Adreno 725, 730, 732, 735, 740, 750, 753, AYN Thor, Odin 2,
  POCO F5 Pro): use **`a7xx-pgo`** (when published with a fresh `.profdata`
  profile) or **`a7xx-opt`**.
- **Adreno 720 / 722** (SD 7 Gen 3, 7 Gen 4): use **`a7xx-opt`** or
  `universal`.
- **Snapdragon 8 Elite / 8 Elite Gen 5 / 8s Gen 4 / 7s Gen 3 / 6 Gen 4**
  (Adreno 810, 812, 825, 829, 830, 831, 840, 845, 850): use **`a8xx-gen8`**
  (Android 14 / API 34+ required).
- **Not sure:** use **`universal`**. It runs on every supported GPU and CPU.

`verify/chip_check.py` proves at every build that Mesa has a device entry for
each listed GPU, and `verify/contract_check.py` that no target is compiled for
CPU instructions one of its phones lacks.

I test on an Adreno 740 (AYN Thor). Adreno 845 and 850 support follows Qualcomm's
open Mesa merge request and reports from people with the device; I have not run
it myself. Indirect draws that read the base vertex, base instance or draw index
are still wrong there.

## Device Profiles (`config/profiles/`)

| Profile | Chips | Default `TU_DEBUG` | `IR3_OPT_MAX_ITERS` | `TU_UBO_SUBVEC4_LDC` | Notes |
| --- | --- | --- | --- | --- | --- |
| `a610-a619` | 610, 612, 615, 616, 618, 619 | `noconform,sysmem` | `8` | `0` | Use Bilinear/Nearest upscaler if fill-rate bound |
| `a630-a640` | 620, 630, 640, 642, 642L, 643, 644 | `noconform` | `8` | `0` | GMEM autotuner enabled |
| `a650-a660` | 650, 660, 680, 690 | `noconform` | `10` | `0` | Never enable `TU_IR3_SCHED_LOWER_LIVE` |
| `a6xx` | 610-690 | `noconform` | `8` | `1` | Legacy umbrella fallback |
| `a710-a722` | 710, 720, 722 | `noconform` | `10` | `1` | Autotuner picks GMEM or sysmem |
| `a730` | 710-735 | `noconform` | `10` | `1` | Adreno 7xx gen1 |
| `a740` | 740 | `noconform` | `10` | `1` | Auto-detect UBWC; do not hardcode hint |
| `a750` | 750, 753 | `noconform` | `12` | `1` | Higher IR3 opt budget |
| `a810-a829` | 810, 812, 825, 829 | `noconform,sysmem` | `12` | `0` | Small-GMEM `sysmem` default (810/812/829) |
| `a830-a840` | 830, 830v1, 831, 840, 845, 850 | `noconform` | `12` | `0` | No UBWC bit `0x10000000`, no SVE/SVE2 |
| `a8xx` | 810-850 | `noconform` | `12` | `1` | Legacy umbrella fallback |

## Peanuts Native Compatibility Matrix

All 5 targets package `vulkan.ad0xxx.so` and declare:

- `license: "GPL-3.0-only"`
- `supportsQueryWaitSkip: true`
- `supportsHostPtrImport: true`
- Android 16 KB page-size compatibility (`PT_LOAD` align >= `0x4000`)
- Static `libc++` (zero `libc++_shared.so`)

Tested environment options in Peanuts Native:

- **Classic render passes (`DM_VK_CLASSIC_RP`):** Keep **OFF** (`0`) on Turnip.
- **Host pointer import (`DM_VK_GIDENT`):** works since pn4, checked with
  `verify/host_ptr_test.c` on Adreno 740 and 830. pn1 to pn3 failed every import.
- **Direct raw loads (`DM_VK_RAWLOAD=2`):** only with guest memory between
  `0x1000000000` and `0x4000000000`, otherwise lighting is wrong. Use
  `DM_VK_RAWLOAD=1`.
- **GPU clock floor (`DM_VK_GPU_FLOOR`):** Supported natively without root via
  `KGSL_CONTEXT_PWR_CONSTRAINT`.

## Known Unsupported Configurations

- **Android 11 and older (API <= 30):** Not supported by `minApi: 31` targets.
- **Android 12/13 on `a8xx-gen8`:** `a8xx-gen8` requires API 34 (Android 14+).
- **Adreno 6xx/7xx on `a8xx-gen8`:** Uses `armv8.6-a` instructions that older
  CPUs lack; use `a6xx-opt`, `a7xx-opt`, or `universal`.
- **Adreno 5xx and non-Qualcomm GPUs (Mali, PowerVR, Xclipse):** Turnip only
  supports Qualcomm Adreno 6xx/7xx/8xx over KGSL.
