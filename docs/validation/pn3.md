# Validation: `pn3`

[Back to overview](README.md) | Prev: [pn2](pn2.md) | Next: [pn4](pn4.md)

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn3` (`v3.zip`, `.so` SHA-256 `0dcb8927fbea8a7d`, `tuBuildId` `b4859fa2ae15d6a8`)
- **Commit / patches:** `f481ece` (2026-12-29), 20 patches (+5 vs `pn2`)
- **License:** GPL-3.0-only
- **CPU baseline:** `-march=armv8.2-a+fp16+dotprod`
- **ELF sizes:** `.so` 11,206,809 B | `.text` 5,915,520 B | `.rodata` 3,193,188 B
- **Key changes added in `pn3`:**
  - `00-android-kgsl/0006-kgsl-context-only-pwr-constraint.patch`
  - `00-android-kgsl/0007-kgsl-retired-ts-cache-and-atomic-wait.patch`
  - `00-android-kgsl/0008-kgsl-lmkd-heap-headroom.patch`
  - `30-perf-cpu-mem/0005-cache-uuid-env-keying.patch`
  - `30-perf-cpu-mem/0006-autotune-hysteresis-and-throttle.patch`

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn3` | vs `pn2` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 3112.9 / 17.503 | -7.8% / -2.8% | - |
| `record` `render pass begin+end` (us / insns per call) | 847.1 / 11,136 | -20.2% / -5.8% | - |
| `record` `draw` (us / insns per call) | 835.0 / 1,580 | +0.7% / 0.0% | - |
| `record` `submit` (us / insns per call) | 466.1 / 4,701 | -13.6% / -51.6% | - |
| `draw` 1000x200 tris, color (us) | 1670.6 | 0.0% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1362.6 | 0.0% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 4869.4 | **-29.7%** | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3872.6 | 0.0% | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 1.049 | -0.4% | 1.140 |
| `target` RGBA16F any format (ms/pass) | 2.071 | -0.1% | 2.182 |
| `kinds` `32 bit integer` (us) | 13321.7 | 0.0% | 6097.0* |
| `kinds` `float multiply-add` (us) | 16046.7 | 0.0% | 10114.4 |
| `kinds` `independent loads` (us) | 51511.8 | 0.0% | 51460.6 |
| `kinds` `divergent branches` (us) | 13518.4 | 0.0% | 8097.6 |
| `kinds` `lighting math` (us) | 16102.9 | 0.0% | 13205.9 |
| `kinds` `math on both sides` (us) | 16368.9 | 0.0% | 28396.9 |

\* `vsys` `32 bit integer` at 680 MHz (one 401 MHz round was 10334.1 us).

Big wins: `submit` instructions were cut in half (9,710 -> 4,701 per call,
matching the retired-timestamp cache and context-only power constraint patches),
and `100 draws of 8000 triangles` color dropped from 6928.3 us to 4869.4 us,
beating Qualcomm `vsys` (5362.7 us).

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`):

- **`turnip-reg-v3` (`20261231-154003-2711588-turnip-reg-v3`):**
  - MK8D: 59.8 fps, GPU 5.8/6.2 ms, rec 1.6 ms, cpu 1.4 ms, 176 draws (n=16)
  - SMO: 59.8 fps, GPU 7.6/7.7 ms, rec 2.8 ms, cpu 2.7 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 5.9/5.9 ms, rec 1.7 ms, cpu 1.5 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) |
| --- | --- | :---: | :---: | :---: |
| `voot1` (`r1_v3`) | 10, 26.0, 35.5/37.0 ms, 17.1 ms, 2130 | 33.75 ms / 27.2 (n=4) | 35.90 ms / 25.9 (n=3) | - |
| `voot2` (`r2_v3`) | 10, 26.0, 36.0/37.2 ms, 17.3 ms, 2124 | 34.00 ms / 27.4 (n=3) | 36.00 ms / 25.9 (n=3) | - |

Zero GPU hangs, zero crashes, zero `window 0x0` bounces. All `voot2` screenshots
(`r2_v3`, 50s and 85s) were clean.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` 81/81,
  `sub_16_1_1` 18/81, `sub_32_1_1` 18/81, `sub_64_1_1` 18/81
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 0):** 6 ok / 0 BAD / 153 nc
- **Conformance (`turnip-reg-v3`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS:** No standalone CTS run exists for `v3.zip`.

## Tester Runs

None recorded for `pn3`.

## Known Weaknesses and Regressions

- **Measured:** `begin command buffer` rose from 5,850 to 7,425 insns/call
  (+95k insns/frame), partially offsetting the `submit` and `render pass` gains.
- **Measured:** `100 draws of 8000 triangles, depth only` (3872.6 us) remains
  1.73x slower than Qualcomm `vsys` (2238.8 us).
- **Measured:** Subgroup scans fail 63/81 dispatches in `sub_{16,32,64}_1_1`
  (fixed in `pn8`).
- **Measured:** `target_bench` leaves `any format` images uncompressed
  (1.049 ms RGBA8, 2.071 ms RGBA16F).
