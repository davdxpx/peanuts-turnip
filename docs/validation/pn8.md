# Validation: `pn8`

[Back to overview](README.md) | Prev: [pn7](pn7.md) | Next: [pn9](pn9.md)

> **Critical measured visual finding:** In `turnip-voot2`
> (`20261231-154005-2711755-turnip-voot2`), both screenshots of `pn8`
> (`r2_v8_50s.png`, `r2_v8_85s.png`) showed severe bright white diagonal streaks
> and dotted particle/ribbon corruption across Kokiri Forest. All 14
> screenshots of `pn1`-`pn7` in `turnip-voot2` were clean, and both `pn8`
> screenshots in `turnip-voot1` (`r1_v8`, 50s and 85s) were clean. This is an
> intermittent visual regression observed on `pn8` and `pn9`. An ABBA check on
> `pn9` (`turnip-v9-streak-ab`, `20261231-174321-2785906-turnip-v9-streak-ab`)
> reproduced the streaks with default settings (`ab_on1` corrupted, `ab_on2`
> clean) and cleared them in both `FD_DEV_FEATURES=merge_small_workgroups=0`
> runs (`ab_off1`, `ab_off2` clean), linking the regression to
> `30-perf-cpu-mem/0025-merge-small-workgroups.patch`. **Fixed in
> [pn10](pn10.md)** (`cs_merge_shift` dropped on shader-cache deserialize).

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn8-test1` (`v8.zip`, alias `u8.zip`, `.so` SHA-256 `dedbbedfa2b5ae40`, `tuBuildId` `40869fb6b3d93af5`)
- **Commit / patches:** `1b35bb0` (2026-12-31), 86 patches (+2 vs `pn7`)
- **License:** GPL-3.0-only
- **CPU baseline:** `-march=armv8-a`
- **ELF sizes:** `.so` 10,354,865 B | `.text` 6,002,624 B | `.rodata` 2,220,556 B
- **Key changes added in `pn8`:**
  - `20-nvn-correctness/0006-scan-loop-exit.patch` (`d8cd1b6`): fixes subgroup
    scans at the end of a branch
  - `30-perf-cpu-mem/0025-merge-small-workgroups.patch` (`1b35bb0`): merges
    small compute workgroups on Adreno 740 so both waves of the 128-thread
    fiber pair stay busy

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn8` | vs `pn7` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 2842.8 / 16.563 | -1.3% / 0.0% | - |
| `record` `render pass begin+end` (us / insns per call) | 637.3 / 9,832 | -0.7% / 0.0% | - |
| `record` `draw` (us / insns per call) | 813.9 / 1,513 | -1.4% / 0.0% | - |
| `record` `submit` (us / insns per call) | 458.7 / 4,791 | -0.2% / 0.0% | - |
| `draw` 1000x200 tris, color (us) | 1671.2 | 0.0% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1359.5 | 0.0% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 4873.5 | -0.1% | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3871.1 | 0.0% | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 0.210 | 0.0% | 1.140 |
| `target` RGBA16F any format (ms/pass) | 0.448 | +1.6% | 2.182 |
| `kinds` `32 bit integer` (us)* | **9858.6*** | -26.4%* | 6097.0* |
| `kinds` `float multiply-add` (us) | 10872.1 | **-32.2%** | 10114.4 |
| `kinds` `special functions` (us) | 16256.7 | **-14.0%** | 16190.5 |
| `kinds` `dependent loads` (us) | 60517.1 | -0.5% | 60591.1 |
| `kinds` `independent loads` (us) | 40404.1 | **-21.6%** | 51460.6 |
| `kinds` `divergent branches` (us) | 7426.7 | **-45.7%** | 8097.6 |
| `kinds` `half precision` (us) | 8732.9 | **-39.9%** | 9199.3 |
| `kinds` `min, max, select` (us) | 13969.9 | **-22.2%** | 14166.7 |
| `kinds` `lighting math` (us) | 14691.6 | **-17.4%** | 13205.9 |
| `kinds` `load with a bounds check` (us) | 8551.1 | **-45.8%** | 12022.8 |
| `kinds` `branch with some math` (us) | 14689.9 | **-20.5%** | 16200.6 |
| `kinds` `math on both sides` (us) | 11232.0 | **-28.0%** | 28396.9 |

\* **Clock skew on `32 bit integer`:** `pn8`'s 3-round median (9858.6 us)
picked a 401 MHz round (r1: **6889.1 us @ 680 MHz**, r2: 9858.6 us @ 401 MHz,
r3: 9862.3 us @ 401 MHz). At 680 MHz, `pn8` is 6889.1 us vs `pn9`'s 6690.6 us
(-2.9%) and `vsys`'s 6097.0 us (one `vsys` round at 401 MHz was 10334.1 us).

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`). Note: `turnip-reg-u8` ran earlier on
2026-12-31 (`04:01-04:06`) than `regv1`-`regv7` (`16:32-17:09`).

- **`turnip-reg-u8` (`20261231-032825-2214809-turnip-reg-u8`):**
  - MK8D: 59.8 fps, GPU 5.6/6.0 ms, rec 1.5 ms, cpu 1.4 ms, 176 draws (n=16)
  - SMO: 59.8 fps, GPU 7.7/7.8 ms, rec 2.8 ms, cpu 2.7 ms, 283 draws (n=17; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 6.1/6.1 ms, rec 1.7 ms, cpu 1.6 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) | Screenshots |
| --- | --- | :---: | :---: | :---: | :---: |
| `voot1` (`r1_v8`) | 10, 28.1, 33.3/34.5 ms, 17.6 ms, 2196 | 32.75 ms / 28.5 (n=2) | 33.50 ms / 28.1 (n=5) | 38.60 ms / 24.7 (n=1) | Clean |
| `voot2` (`r2_v8`) | 10, 28.6, 33.0/34.1 ms, 18.2 ms, 2194 | 31.65 ms / 29.3 (n=2) | 33.00 ms / 28.5 (n=5) | 38.50 ms / 24.3 (n=1) | **Corrupted** (both) |

Zero GPU hangs, zero crashes, zero `window 0x0` bounces. Both `r2_v8_50s.png`
and `r2_v8_85s.png` showed severe white diagonal streaks and dotted
particle/ribbon corruption.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` **81/81**,
  `sub_16_1_1` **81/81**, `sub_32_1_1` **81/81**, `sub_64_1_1` **81/81**
  (fixed from 18/81 on `pn1`-`pn7` by `0006-scan-loop-exit.patch`)
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 0):** 127 ok / 0 BAD / 32 nc
- **Conformance (`turnip-reg-u8`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS:** No standalone CTS run exists on the exact `v8.zip` binary.
  Separate pre-release builds (`mg9` and `vc1`) passed `disp` (3450/0), `sgfx`
  (5250/0 on `mg9`), and `compute` (8277 Pass, 21 Fail for unsupported
  extensions).

## Tester Runs (Different Scenes and Settings)

Scenes, locations, clocks, and settings differ from the controlled Thor series
above. Only one summary-only entry exists for `pn8`:

| Log Basename | Source | Device / GPU | Game | Dur (min / win) | Med FPS | GPU p50 | Notes |
| --- | --- | --- | --- | --- | ---: | ---: | --- |
| `01007EF00011E000-20261231-152323.log` | Summary-only (`inv.json`, raw log not available) | Xiaomi `2609BPN61G` / Adreno 845 | BotW | 5.08 / 61 | 30.2 | 6.6 ms | App `0.3.0.7-core.1.7`; FG, power, stalls, and `[RED]` counts not available without raw log |

## Known Weaknesses and Regressions

- **Measured visual regression (open):** Severe white diagonal streaks and
  dotted particle/ribbon corruption across Kokiri Forest in both `turnip-voot2`
  screenshots (`r2_v8_50s.png`, `r2_v8_85s.png`). Clean in `turnip-voot1`.
  Confirmed intermittent in `30-perf-cpu-mem/0025-merge-small-workgroups.patch`
  via ABBA on `pn9` (`turnip-v9-streak-ab`: `ab_on1` corrupted, `ab_on2` clean,
  `ab_off1`/`ab_off2` clean with `FD_DEV_FEATURES=merge_small_workgroups=0`).
  **Fixed in [pn10](pn10.md)** (`cs_merge_shift` dropped on shader-cache
  deserialize, shrinking shared memory to 2 KB on warm cache hits).
- **Measured:** `100 draws of 8000 triangles, depth only` (3871.1 us) remains
  1.73x slower than Qualcomm `vsys` (2238.8 us).
- **Measured:** `kinds | lighting math` (14691.6 us) beats `pn7` (17795.8 us)
  but is still 11.3% slower than Qualcomm `vsys` (13205.9 us).
- **Coverage gap:** No standalone CTS run on the exact `v8.zip` binary, and
  no raw tester log available for `pn8`.
