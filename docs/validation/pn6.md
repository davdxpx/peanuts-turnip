# Validation: `pn6`

[Back to overview](README.md) | Prev: [pn5](pn5.md) | Next: [pn7](pn7.md)

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn6` (`v6.zip`, alias `p6u.zip`, `.so` SHA-256 `ad6a54bf154fda68`, `tuBuildId` `e5e7df5b887645f6`)
- **Commit / patches:** `39c1e61` (2026-12-30), 83 patches (same count as `pn5`)
- **License:** GPL-3.0-only
- **CPU baseline:** `-march=armv8-a`
- **ELF sizes:** `.so` 10,289,313 B | `.text` 5,942,264 B | `.rodata` 2,220,556 B
- **Key change:** Removed float formats from `50-mesa-backports/0014-mr47708-ubwc-classes.patch`
  so images in a float format that are also viewed as integers are no longer
  compressed on Adreno 740.

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn6` | vs `pn5` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 2868.9 / 16.510 | +1.0% / 0.0% | - |
| `record` `render pass begin+end` (us / insns per call) | 647.2 / 9,719 | +2.7% / 0.0% | - |
| `record` `draw` (us / insns per call) | 825.4 / 1,513 | +1.3% / 0.0% | - |
| `record` `submit` (us / insns per call) | 459.0 / 4,764 | -0.4% / +0.2% | - |
| `draw` 1000x200 tris, color (us) | 1667.5 | -0.2% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1359.5 | 0.0% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 4872.0 | -0.1% | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3871.4 | 0.0% | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 1.044 | +0.3% | 1.140 |
| `target` RGBA16F any format (ms/pass) | 2.068 | 0.0% | 2.182 |
| `kinds` `32 bit integer` (us) | 13400.4 | 0.0% | 6097.0* |
| `kinds` `float multiply-add` (us) | 16034.2 | 0.0% | 10114.4 |
| `kinds` `independent loads` (us) | 51505.8 | 0.0% | 51460.6 |
| `kinds` `divergent branches` (us) | 13683.7 | 0.0% | 8097.6 |
| `kinds` `lighting math` (us) | 17795.8 | 0.0% | 13205.9 |
| `kinds` `math on both sides` (us) | 15602.3 | 0.0% | 28396.9 |

\* `vsys` `32 bit integer` at 680 MHz (one 401 MHz round was 10334.1 us).

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`):

- **`turnip-reg-v6` (`20261231-154004-2711694-turnip-reg-v6`):**
  - MK8D: 59.8 fps, GPU 5.7/6.0 ms, rec 1.6 ms, cpu 1.4 ms, 176 draws (n=16)
  - SMO: 59.8 fps, GPU 7.6/7.7 ms, rec 2.8 ms, cpu 2.7 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 6.1/6.1 ms, rec 1.7 ms, cpu 1.6 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) |
| --- | --- | :---: | :---: | :---: |
| `voot1` (`r1_v6`) | 12, 26.5, 34.7/38.8 ms, 20.4 ms, 2046 | 33.80 ms / 27.5 (n=4) | 34.70 ms / 26.8 (n=2) | 41.35 ms / 22.9 (n=2) |
| `voot2` (`r2_v6`) | 11, 27.1, 34.9/36.0 ms, 21.0 ms, 2187 | 34.00 ms / 27.5 (n=2) | 34.80 ms / 27.2 (n=4) | 41.00 ms / 23.6 (n=3) |

Zero GPU hangs, zero crashes, zero `VK_ERROR_DEVICE_LOST`. In `voot1`, `r1_v6`
had **1 Android focus/surface `window 0x0` bounce** (log lines `L1428-L1449`:
`oe focus state -> 2`, `oe notification popped by the game: 15`, `window 0x0`,
then screen reopen and swapchain recreate), causing a CPU stall around frames
987-998 and shifting 5-second window boundaries (`n=12`, median 2046 draws). It
was not a Vulkan device loss. All `voot2` screenshots (`r2_v6`, 50s and 85s)
were clean.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` 81/81,
  `sub_16_1_1` 18/81, `sub_32_1_1` 18/81, `sub_64_1_1` 18/81
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 0):** **9 ok / 0 BAD / 150 nc**
  (`listed` 9/0/44, `any format` 0/0/53, `view later` 0/0/53). All 5
  float-as-int failures from `pn4`/`pn5` are gone.
- **Conformance (`turnip-reg-v6`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS:** No standalone CTS run exists on the exact `v6.zip` binary.
  A separate pre-release build (`p6a`, not `v6.zip`) ran `image` (10734 Pass,
  5856 NotSupported, 0 Fail) and two broad subsets (`ctsb_p6a`: 7310 Pass, 5 Fail,
  2 ResourceError; `ctsc_p6a`: 24403 Pass, 45 Fail, 1 ResourceError).

## Tester Runs

None recorded for `pn6`.

## Known Weaknesses and Regressions

- **Measured regression carried from `pn4` (cause unproven):**
  `kinds | lighting math` remains at 17795.8 us (+10.5% vs `pn1`-`pn3`).
- **Measured:** `100 draws of 8000 triangles, depth only` (3871.4 us) remains
  1.73x slower than Qualcomm `vsys` (2238.8 us).
- **Measured:** Subgroup scans fail 63/81 dispatches in `sub_{16,32,64}_1_1`
  (fixed in `pn8`).
- **Measured:** `target_bench` still leaves `any format` images uncompressed
  (1.044 ms RGBA8, 2.068 ms RGBA16F; addressed in `pn7`).
- **Coverage gap:** No standalone CTS run on the exact `v6.zip` binary.
