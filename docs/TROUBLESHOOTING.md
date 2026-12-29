# Troubleshooting

This guide lists common Android Turnip failure modes observed across A6xx, A7xx,
and A8xx devices and the exact fixes or environment overrides to test.

## Corruption and Visual Glitches

### 8-row staircase corruption on Adreno 7xx
- **Cause:** Divergent indirect fragment-shader UBO loads of less than a vec4 on
  Adreno 7xx. The driver loads the whole vec4 instead since `pn4`.
- **Fix:** Ensure `TU_UBO_SUBVEC4_LDC=1` (default on in `a710-a722`, `a730`,
  `a740`, and `a750` profiles). Set `TU_UBO_SUBVEC4_LDC=0` only when A/B
  testing whether a title is unaffected.

### Adreno 740 corruption or second-screen flicker on `V@0676` firmware (for example AYN Thor Max)
- **Cause:** Forcing `enable_tp_ubwc_flag_hint=1` on devices whose system
  Qualcomm driver is older than `V@0700`.
- **Fix:** Do **not** hardcode `enable_tp_ubwc_flag_hint` in `FD_DEV_FEATURES`
  or driver patches. `peanuts-turnip` ships as `vulkan.ad0xxx.so` so Peanuts
  Native's `vka_driver.c` auto-detects the system driver (`V@ >= 700` -> `1`,
  `V@ < 700` -> `0`).

### Samsung One UI UBWC glitches on A7xx
- **Cause:** System gralloc UBWC metadata mismatch on One UI firmware.
- **Workaround:** Test `FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1` per game
  only if your firmware is `V@ >= 700` and auto-detection does not resolve it.

### Adreno 8xx display corruption or present hang
- **Cause:** Swapchain UBWC flag bit `0x10000000` enabled on Gen8.
- **Fix:** Verify the driver does not set `0x10000000` on A8xx swapchain
  creation (`peanuts-turnip` excludes it).

### Grayscale 2D output or broken texture queries on A845 / A850
- **Cause:** Known A845/A850 microcode quirks around category-4 repeat, 32-bit
  `tex_query` destinations, `mova` / `dp2acc` / `dp4acc` delay slots, and
  tiled compute subgroup dispatch.
- **Status:** Worked around since `pn4`
  (`10-chip-support/0004-a845-a850-support.patch`), not tested on my own device.

### Alpha-test / mask mismatches on A8xx (`A2B10G10R10`)
- **Cause:** KGSL A8xx samples 2-bit alpha in thirds rather than exact
  `0, 1/3, 2/3, 1` steps.
- **Status:** Tracked via upstream Mesa MR `!45973` in `docs/PATCHES.md`.

## Hangs, Crashes, and Memory Issues

### GMEM flicker, tile thrashing, or binning stalls on A610-A619 / A810 / A812 / A829
- **Cause:** Compact GMEM tile memory saturates on multi-target render passes.
- **Fix:** These chips default to `sysmem` (`TU_DEBUG=noconform,sysmem`). To
  test tile rendering on a specific game, override with `TU_DEBUG=noconform,gmem`
  in Peanuts Native's per-game extra environment.

### GPU hang on large fast-cleared LRZ buffers on A8xx
- **Cause:** Missing end-of-pass LRZ control reset on Gen8.
- **Status:** Fixed since `pn4` (`10-chip-support/0005-a8xx-lrz-reset.patch`).

### Driver rejected or blacklisted on Adreno 7xx
- **Cause:** Build based on Mesa commit `c5ef4bdfab` (`KnownDrivers.BAD`).
- **Fix:** Use `peanuts-turnip` (pinned to `37685b9c3e315ed372fd2415a8270c52450d0c0a`).
  `verify/elf_audit.py` automatically rejects `c5ef4bdfab`.

### `dlopen` failure on Android 15+ (16 KB page-size devices)
- **Cause:** `PT_LOAD` segments aligned to less than `0x4000` (16384 bytes) or
  missing `libc++_shared.so`.
- **Fix:** Confirm `verify/elf_audit.py` reports all `PT_LOAD` segments aligned
  `>= 0x4000` and zero `libc++_shared.so` in `DT_NEEDED`.

### `SIGILL` on older Snapdragon SoCs
- **Cause:** An optimized build on a phone with older CPU cores, or `universal`
  up to `pn3` on an Adreno 610, whose Cortex-A73 cores have no LSE atomics.
- **Fix:** Install `universal` from `pn4` or later. It runs on every arm64 CPU.

### Android kills the app (LMKD) or RAM climbs during long sessions
- **Causes:** Oversized command-stream BO retention on reset, uncached heap
  budget allocation overshoot, or missing Android LMKD headroom.
- **Status:** All three are handled since `pn4`. `TU_LMKD_HEADROOM_PCT` (default
  `12`) sets how much memory stays free for the system.

## Performance Issues

### Low clocks or sudden throttling in Peanuts Native
- **Check:** Confirm `00-android-kgsl/0001-kgsl-power-constraint.patch` is
  included so `DM_VK_GPU_FLOOR` sets `KGSL_CONTEXT_PWR_CONSTRAINT`.
- **Check:** Keep **Classic render passes** (`DM_VK_CLASSIC_RP`) **OFF** on
  Turnip.

### Severe GPU busy regression on Adreno 650 (or ~3x slower frame time)
- **Cause:** Fragment-stage `TU_IR3_SCHED_LOWER_LIVE`.
- **Fix:** Never enable it. Only vertex/compute register-pressure ordering
  (`40-ir3-compiler/0001-ir3-fewer-registers-vs-cs.patch`) is permitted.

### GPU-bound low-end Adreno 6xx (for example A619)
- Switch Peanuts Native's upscaler from `SGSR 1` to `Bilinear` or
  `Nearest neighbor`.
- Test `DM_VK_CHUNK_PASS=0`, `DM_VK_CHUNK=600`, or `DM_VK_OCCLUSION=0` in
  per-game extra environment.

### Wrong frame pacing / timer drift
- Run `verify/device_smoke.sh` and confirm `timestampPeriod` reports roughly
  `52.08 ns` (tolerance `+/- 0.10 ns`, matching the 19.2 MHz Qualcomm timer).

## Peanuts Native Integration Checklist

- `meta.json` contains `supportsQueryWaitSkip: true`,
  `supportsHostPtrImport: true`, and `license: "GPL-3.0-only"`.
- `libraryName` and `DT_SONAME` both equal `vulkan.ad0xxx.so`.
- Burnt out scenes with black characters (seen in Ocarina of Time):
  `DM_VK_RAWLOAD=2` reads guest addresses that the GPU does not have. Set
  `DM_VK_GIDENT=0` and `DM_VK_RAWLOAD=1`.
- Always evaluate smoothness from the second launch onward so the shader cache
  is populated.
