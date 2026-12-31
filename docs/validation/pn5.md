# Validation: `pn5`

[Back to overview](README.md) | Prev: [pn4](pn4.md) | Next: [pn6](pn6.md)

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn5-test1` (`v5.zip`, alias `t1uni.zip`, `.so` SHA-256 `ee77ebd76a2b652c`, `tuBuildId` `fe0fccd873a4cf99`)
- **Commit / patches:** `37d4451` (2026-12-30), 83 patches (+37 vs `pn4`; two loop patches added in `c5d2711` were dropped in `37d4451`)
- **License:** GPL-3.0-only
- **CPU baseline:** `-march=armv8-a`
- **ELF sizes:** `.so` 10,289,313 B | `.text` 5,942,348 B | `.rodata` 2,220,556 B (**-977,960 B / -30.6% vs `pn4`**)
- **Key changes added in `pn5`:**
  - `00-android-kgsl/0011`-`0013` (64K windows, big GPU pages, UBWC version 7)
  - `10-chip-support/0007`-`0008` (A845/A850 draw params, 8xx late Z)
  - `20-nvn-correctness/0003`-`0005` (feedback loop every pass, helper lane shuffle, A740 spill wait)
  - `30-perf-cpu-mem/0009`-`0023` (pipeline cache first, autotune dead band/replay cost, lazy input attachments, draw state gate, one draw state packet, direct push bind, clear descriptors once, keep push memory, EQUAL no depth write, LRZ side effects)
  - `40-ir3-compiler/0003`-`0004` (no unused safe const, 2D dispatch tile height)
  - `50-mesa-backports/0020`-`0031` (early preamble fixes, null variants, UBO range base, load bounds, opt jump, A735 UBWC, A650 long FS, mapper5 UBWC, NIR tables `!46065`, tied dst, sparse images)

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn5` | vs `pn4` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 2841.1 / 16.510 | **-8.0% / -6.6%** | - |
| `record` `render pass begin+end` (us / insns per call) | 630.2 / 9,719 | **-24.9% / -12.9%** | - |
| `record` `draw` (us / insns per call) | 814.6 / 1,513 | -4.4% / -6.8% | - |
| `record` `push descriptors` (us / insns per call) | 478.4 / 1,001 | +2.7% / -2.6% | - |
| `record` `submit` (us / insns per call) | 460.8 / 4,754 | -0.7% / +0.3% | - |
| `draw` 1000x200 tris, color (us) | 1671.5 | -0.1% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1359.4 | 0.0% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 4876.1 | +0.1% | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3871.4 | 0.0% | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 1.041 | -0.9% | 1.140 |
| `target` RGBA16F any format (ms/pass) | 2.068 | -0.4% | 2.182 |
| `kinds` `32 bit integer` (us) | 13400.4 | 0.0% | 6097.0* |
| `kinds` `float multiply-add` (us) | 16034.2 | 0.0% | 10114.4 |
| `kinds` `independent loads` (us) | 51508.6 | 0.0% | 51460.6 |
| `kinds` `divergent branches` (us) | 13685.8 | 0.0% | 8097.6 |
| `kinds` `lighting math` (us) | 17795.2 | 0.0% | 13205.9 |
| `kinds` `math on both sides` (us) | 15602.3 | 0.0% | 28396.9 |

\* `vsys` `32 bit integer` at 680 MHz (one 401 MHz round was 10334.1 us).

The CPU recording drop (`render pass` -617k insns, `draw` -440k insns,
`push descriptors` -94k insns) aligns directly with `30-perf-cpu-mem/0016`-`0021`.
The -978 KB `.rodata` drop is consistent with `50-mesa-backports/0029-mr46065-nir-tables.patch`.

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`):

- **`turnip-reg-v5` (`20261231-154004-2711651-turnip-reg-v5`):**
  - MK8D: 59.8 fps, GPU 5.6/5.9 ms, rec 1.5 ms, cpu 1.4 ms, 176 draws (n=16)
  - SMO: 59.8 fps, GPU 7.7/7.7 ms, rec 2.8 ms, cpu 2.7 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 6.1/6.1 ms, rec 1.6 ms, cpu 1.5 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) |
| --- | --- | :---: | :---: | :---: |
| `voot1` (`r1_v5`) | 10, 27.2, 34.3/35.5 ms, 17.0 ms, 2172 | 33.50 ms / 27.3 (n=3) | 34.40 ms / 27.2 (n=6) | - |
| `voot2` (`r2_v5`) | 12, 26.0, 35.0/37.5 ms, 20.9 ms, 2156 | 34.30 ms / 27.4 (n=3) | 34.70 ms / 26.9 (n=5) | 41.80 ms / 23.0 (n=2) |

Zero GPU hangs, zero crashes, zero `VK_ERROR_DEVICE_LOST`. In `voot2`, `r2_v5`
had **2 Android focus/surface `window 0x0` bounces** (log lines `L1161-L1166`
and `L1271-L1275`: `oe focus state -> 2`, `oe notification popped by the game: 15`,
`window 0x0`, then screen reopen), not device losses. All `voot2` screenshots
(`r2_v5`, 50s and 85s) were clean.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` 81/81,
  `sub_16_1_1` 18/81, `sub_32_1_1` 18/81, `sub_64_1_1` 18/81
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 1):** **9 ok / 5 BAD / 145 nc**
  (same 5 `listed` float-as-int views as `pn4`: `R32_SFLOAT`, `R16G16_SFLOAT`,
  `R16G16B16A16_SFLOAT`, `R16_SFLOAT`, and `R32G32_SFLOAT` read as `UINT`, up to
  626,688 / 921,600 wrong texels)
- **Conformance (`turnip-reg-v5`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS:** No standalone CTS run exists for `v5.zip`.

## Tester Runs (Different Scenes and Settings)

Scenes, locations, clocks, and settings differ from the controlled Thor series
above. All 6 logs below are raw logs running `0.3.0.7-core.1.7` on BotW
(`01007EF00011E000`) with `DM_VK_NDSR=4` and `DM_FPS_LIMIT=30`.

| Log Basename | Device / GPU | FG | Dur (min / win) | Med FPS | GPU p50/p90 | `2500-9999` dr (fps, gpu, MHz, W) | `>300 ms` (`f\|a`) | `[RED]` |
| --- | --- | :---: | --- | ---: | ---: | --- | ---: | ---: |
| `01007EF00011E000-20261229-221530.log` | AYN Thor / A740 | on | 3.89 / 28 | 22.05 | 27.65/30.20 ms | n=23: 20.3, 29.6/32.0 ms, 220 MHz, 7.80 W | 5 (4) | 6 |
| `01007EF00011E000-20261229-222020.log` | AYN Thor / A740 | off | 2.30 / 27 | 29.70 | 21.10/23.70 ms | n=23: 29.4, 23.7/25.8 ms, 348 MHz, 7.40 W | 1 (0) | 9 |
| `01007EF00011E000-20261229-223245.log` | AYN Thor / A740 | on* | 5.69 / 66 | 29.70 | 20.40/22.00 ms | n=55: 29.7, 22.0/23.1 ms, 475 MHz, 6.50 W | 7 (6) | 24 |
| `01007EF00011E000-20261230-105215.log` | AYN Thor / A740 | on | 1.08 / 13 | 30.00 | 20.70/21.80 ms | n=9: 29.8, 20.9/22.4 ms, 475 MHz, 6.40 W | 7 (7) | 10 |
| `01007EF00011E000-20261230-065147.log` | Xiaomi `2609BPN61G` / A845 | on | 2.08 / 25 | 30.00 | 8.90/9.60 ms | n=21: 30.0, 8.9/9.7 ms, unreadable, 8.70 W | 1 (1) | 6 |
| `01007EF00011E000-20261230-065834.log` | Xiaomi `2609BPN61G` / A845 | off | 1.25 / 15 | 29.80 | 13.50/15.10 ms | n=11: 29.9, 15.1/16.7 ms, unreadable, 4.90 W | 0 (0) | 6 |

Notes:
- `*` Launched with `DM_LSFG=0` and toggled on mid-run.
- Zero `VK_ERROR_DEVICE_LOST`, `gpu fault`, or crashes/ANRs in all 6 logs.
- `[RED]` lines are BotW 1536-byte SSBO binding warnings, except `105215`, which
  also logged 1 `vkAcquireNextImageKHR 2` (`VK_TIMEOUT`) and 4 explicit GPU
  stall dump lines on frame 1165 (slot 13, parts 2-4).
- On Xiaomi `2609BPN61G`, `GPU MHz not readable` in both logs. The higher GPU
  time with FG=off (15.1 ms at 4.90 W vs 8.9 ms at 8.70 W with FG=on) likely
  reflects a lower clock/power state under a 30 fps cap rather than a driver
  slowdown.

## Known Weaknesses and Regressions

- **Measured bug (fixed in `pn6`):** `ubwc_probe` fails 5/159 cases (exit 1)
  due to float-as-int UBWC views from `!47708`.
- **Measured regression carried from `pn4` (cause unproven):**
  `kinds | lighting math` remains at 17795.2 us (+10.5% vs `pn1`-`pn3`).
- **Measured:** `100 draws of 8000 triangles, depth only` (3871.4 us) remains
  1.73x slower than Qualcomm `vsys` (2238.8 us).
- **Measured:** Subgroup scans fail 63/81 dispatches in `sub_{16,32,64}_1_1`
  (fixed in `pn8`).
