# peanuts-turnip

GPL-3.0-only, multi-generation Turnip (Mesa Freedreno Vulkan) build pipeline
and AdrenoTools packager for Android Adreno 6xx, 7xx, and 8xx GPUs, tuned for
Peanuts Native.

## Targets

| Target | GPUs | Min API | CPU Flags | LTO / PGO | Patch Series |
| --- | --- | --- | --- | --- | --- |
| `universal` | Adreno 6xx / 7xx / 8xx, every arm64 CPU | 31 | `-march=armv8-a` | Full LTO / off | `patches/series/universal.series` |
| `a6xx-opt` | Adreno 6xx (612-690) | 31 | `-march=armv8.2-a -mtune=cortex-x1` | Full LTO / off | `patches/series/a6xx-a7xx.series` |
| `a7xx-opt` | Adreno 7xx (720-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / off (`--novs`) | `patches/series/a7xx.series` |
| `a7xx-pgo` | Adreno 7xx (725-753) | 31 | `-march=armv8.4-a+fp16+dotprod+i8mm -mtune=cortex-x3` | Full LTO / use (`a7xx-pgo`, `a7xx-pgo-novs`) | `patches/series/a7xx.series` |
| `a8xx-gen8` | Adreno 8xx (810-850) | 34 | `-march=armv8.6-a+fp16+dotprod -mtune=cortex-x4` (no SVE/SVE2) | Full LTO / off | `patches/series/a8xx.series` |

## State

27.0.0-pn4, 47 patches, checked on an AYN Thor (Adreno 740, system driver
V@0676, kernel 5.15) and a Xiaomi 15 (Adreno 830, kernel 6.6). No release yet.

Ocarina of Time on the Thor, same scene, two runs each, about 2180 draws:

| Driver | GPU time per frame (median) | FPS |
| --- | --- | --- |
| 27.0.0-pn3 | 35.9 / 36.1 ms | 26.3 / 26.2 |
| 27.0.0-pn4 | 35.3 / 35.2 ms | 26.6 / 26.8 |

- Mario Kart 8 Deluxe, Super Mario Odyssey and Legends Z-A run without a GPU
  hang or a crash, and the Peanuts Native conformance app passes 18 of 18 on
  the Thor.
- `verify/host_ptr_test.c` passes on both devices. In pn1 to pn3 every host
  pointer import failed.
- On the Adreno 830 only that test has run so far, no game.
- Adreno 845 and 850 are experimental. The driver starts on a simulated 845 and
  writes correct draw commands (`verify/sim`), but I have no device, and no game
  has run on one with this driver. If you have such a phone, I am looking for
  testers.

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
