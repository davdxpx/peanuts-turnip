# Validation: `pn7`

[Back to overview](README.md) | Prev: [pn6](pn6.md) | Next: [pn8](pn8.md)

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn7-test1` (`v7.zip`, alias `u7.zip`, `.so` SHA-256 `9f461e08314c175f`, `tuBuildId` `b0ba51a4f5a4caa9`)
- **Commit / patches:** `ae0b2c6` (2026-12-30), 84 patches (+1 vs `pn6`)
- **License:** GPL-3.0-only
- **CPU baseline:** `-march=armv8-a`
- **ELF sizes:** `.so` 10,354,865 B | `.text` 5,960,560 B | `.rodata` 2,220,300 B
- **Key change:** `30-perf-cpu-mem/0024-ubwc-until-foreign-view.patch` keeps
  images with `any format` / mutable view flags compressed on Adreno 740 until
  an incompatible view is actually used.

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn7` | vs `pn6` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 2880.8 / 16.567 | +0.4% / +0.3% | - |
| `record` `render pass begin+end` (us / insns per call) | 642.1 / 9,832 | -0.8% / +1.2% | - |
| `record` `draw` (us / insns per call) | 825.6 / 1,513 | 0.0% / 0.0% | - |
| `record` `submit` (us / insns per call) | 459.5 / 4,789 | +0.1% / +0.5% | - |
| `draw` 1000x200 tris, color (us) | 1671.8 | +0.3% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1359.5 | 0.0% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 4876.6 | +0.1% | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3871.3 | 0.0% | 2238.8 |
| `target` RGBA8 list with R32_UINT (ms/pass) | **0.211** | **-78.6%** | 1.137 |
| `target` RGBA8 list with BGRA8 (ms/pass) | **0.212** | **-79.7%** | 1.143 |
| `target` RGBA8 any format (ms/pass) | **0.210** | **-79.9%** | 1.140 |
| `target` RGBA16F list with RG32_UINT (ms/pass) | **0.450** | **-77.1%** | 2.181 |
| `target` RGBA16F any format (ms/pass) | **0.441** | **-78.7%** | 2.182 |
| `kinds` `32 bit integer` (us) | 13400.4 | 0.0% | 6097.0* |
| `kinds` `float multiply-add` (us) | 16035.1 | 0.0% | 10114.4 |
| `kinds` `independent loads` (us) | 51510.6 | 0.0% | 51460.6 |
| `kinds` `divergent branches` (us) | 13683.7 | 0.0% | 8097.6 |
| `kinds` `lighting math` (us) | 17795.8 | 0.0% | 13205.9 |
| `kinds` `math on both sides` (us) | 15602.3 | 0.0% | 28396.9 |

\* `vsys` `32 bit integer` at 680 MHz (one 401 MHz round was 10334.1 us).

Note: `target_bench` is the best case for mutable images. Peanuts Native
disables compression on those images at the app layer, so game frame times stay
close to `pn6`.

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`):

- **`turnip-reg-v7` (`20261231-154005-2711721-turnip-reg-v7`):**
  - MK8D: 59.8 fps, GPU 5.6/6.0 ms, rec 1.7 ms, cpu 1.5 ms, 176 draws (n=16)
  - SMO: 59.8 fps, GPU 7.6/7.7 ms, rec 2.8 ms, cpu 2.7 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 6.1/6.1 ms, rec 1.7 ms, cpu 1.6 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) |
| --- | --- | :---: | :---: | :---: |
| `voot1` (`r1_v7`) | 11, 27.1, 34.6/35.9 ms, 20.6 ms, 2193 | 33.65 ms / 27.5 (n=4) | 34.65 ms / 27.1 (n=4) | 41.10 ms / 23.5 (n=3) |
| `voot2` (`r2_v7`) | 11, 27.3, 34.6/35.8 ms, 20.0 ms, 2184 | 34.00 ms / 27.8 (n=3) | 34.60 ms / 27.3 (n=3) | 39.80 ms / 24.5 (n=1) |

Zero GPU hangs, zero crashes, zero `VK_ERROR_DEVICE_LOST`. In `voot2`, `r2_v7`
had **3 Android focus/surface `window 0x0` bounces** (log lines `L1087-L1092`,
`L1127-L1132`, and `L1159-L1163`: `oe focus state -> 2` / `oe notification popped
by the game: 15`, `window 0x0`, then screen reopen), not device losses. All
`voot2` screenshots (`r2_v7`, 50s and 85s) were clean.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` 81/81,
  `sub_16_1_1` 18/81, `sub_32_1_1` 18/81, `sub_64_1_1` 18/81
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 0):** **127 ok / 0 BAD / 32 nc**
  (`listed` 45/0/8, `any format` 41/0/12, `view later` 41/0/12)
- **Conformance (`turnip-reg-v7`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS (exact binary match, `u7.zip` == `v7.zip`):**
  `20261230-181857-1770194-cts-u7` (`LIST=image`, `STEP=1`, `exit=0`):
  **10734 Pass, 5856 NotSupported, 0 Fail**.

## Tester Runs (Different Scenes and Settings)

Scenes, locations, clocks, and settings differ from the controlled Thor series
above. All 6 logs below are raw logs running `0.3.0.7-core.1.7`.

| Log Basename | Device / GPU | Game | FG | Dur (min / win) | Med FPS | GPU p50/p90 | `>300 ms` (`f\|a`) | `[RED]` |
| --- | --- | --- | :---: | --- | ---: | ---: | ---: | ---: |
| `01007EF00011E000-20261230-181819.log` | AYN Thor / A740 | BotW | off | 14.43 / 169 | 29.70 | 4.60/4.70 ms* | 5 (3) | 8 |
| `01007EF00011E000-20261230-194219.log` | AYN Thor / A740 | BotW | on** | 27.27 / 327 | 29.70 | 19.60/21.10 ms | 47 (47) | 26 |
| `01008F6008C5E000-20261230-230217.log` | AYN Thor / A740 | Pokemon Violet | off | 5.84 / 70 | 29.70 | 22.20/22.90 ms | 3 (2) | 0 |
| `0100F43008C44000-20261230-231520.log` | AYN Thor / A740 | Legends: Z-A | off | 6.09 / 73 | 29.70 | 20.40/21.60 ms | 5 (5) | 0 |
| `0100FF500E34A000-20261231-124557.log` | Xiaomi `2512BPNDAG` / A840 | Xenoblade DE | off | 15.65 / 169 | 58.30 | 9.20/9.90 ms | 10 (0) | 26 |
| `0100FF500E34A000-20261231-214119.log` | Xiaomi `2512BPNDAG` / A840 | Xenoblade DE | off | 14.01 / 168 | 59.20 | 11.35/12.45 ms | 4 (0) | 32 |

\* Overall median in `181819` is low because 136/169 windows were menu/paused
(`<300` draws). At `2500-9999` draws (n=33, 475 MHz), `181819` ran at 29.7 fps,
GPU 20.8/22.2 ms, 7.00 W. `**` Launched with `DM_LSFG=0` and toggled on mid-run.

**Critical `TU_DEBUG=flushall` note on Xenoblade DE (Adreno 840):**
`0100FF500E34A000-20261231-214119.log` ran with **`DM_VK_TU_FLUSHALL=1` /
`TU_DEBUG=flushall` ON**, unlike `0100FF500E34A000-20261231-124557.log` and the
`Turnip Gen8 V41` comparison log `0100FF500E34A000-20261230-231832.log`
(`flushall` off). Compare only the two `flushall`-off logs directly (`GPU MHz
not readable` on Xiaomi `2512BPNDAG`):

| Log (`flushall`) | Report avg / 1% low / stutters / W / peak SoC | `800-1300` (30 fps) | `1300-1800` (60 fps) | `1800-2500` (60 fps) | `2500-9999` (60 fps) |
| --- | --- | --- | --- | --- | --- |
| `V41` `231832` (off) | 47.7 / 25 / 37 / 5.1 W / 88 C | 8.5 ms, 3.70 W (n=66) | 9.8 ms, 5.40 W (n=23) | 10.4 ms, 6.55 W (n=56) | 9.2 ms, 5.80 W (n=13) |
| `pn7` `124557` (off) | 47.2 / 23 / 47 / 5.3 W / 86 C | 8.7 ms, 3.70 W (n=64) | 9.9 ms, 6.50 W (n=33) | 9.95 ms, 6.65 W (n=54) | 9.6 ms, 6.20 W (n=4) |
| `pn7` `214119` (**ON**) | 47.5 / 23 / 48 / 5.5 W / 77 C | 9.95 ms, 3.40 W (n=64) | 11.3 ms, 6.20 W (n=27) | 12.3 ms, 7.50 W (n=54) | 12.7 ms, 6.70 W (n=10) |

All 6 raw logs had zero `VK_ERROR_DEVICE_LOST`, zero `gpu fault`, and zero
crashes/ANRs. Both Xiaomi `pn7` logs had prior foreground `SIGKILL` entries in
`summary.txt` (Android LMK-related note; same seen on `V41`).

## Known Weaknesses and Regressions

- **Measured regression carried from `pn4` (cause unproven):**
  `kinds | lighting math` remains at 17795.8 us (+10.5% vs `pn1`-`pn3`).
- **Measured:** `100 draws of 8000 triangles, depth only` (3871.3 us) remains
  1.73x slower than Qualcomm `vsys` (2238.8 us).
- **Measured:** Subgroup scans fail 63/81 dispatches in `sub_{16,32,64}_1_1`
  (fixed in `pn8`).
- **Measured tester trade-off (`pn7 124557` vs `V41 231832`, no `flushall`):**
  GPU p50 is essentially tied (-0.5 ms better in `1800-2500`), but report avg
  was 47.2 vs 47.7 fps, 1% low 23 vs 25, stutters 47 vs 37, and power 5.3 vs
  5.1 W.
