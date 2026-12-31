# Validation: `pn2`

[Back to overview](README.md) | Prev: [pn1](pn1.md) | Next: [pn3](pn3.md)

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn2` (`v2.zip`, `.so` SHA-256 `30474f22f0e01aee`, `tuBuildId` `72e2f49d018d4129`)
- **Commit / patches:** `be18bca` (2026-12-29), 15 patches in `universal.series`
- **License:** GPL-3.0-only (first packaged GPL-3.0-only build with `LICENSE`, `MESA-LICENSE.txt`, and `NOTICE`)
- **CPU baseline:** `-march=armv8.2-a+fp16+dotprod`
- **ELF sizes:** `.so` 11,141,273 B | `.text` 5,913,192 B (+817,620 B vs `pn1`) | `.rodata` 3,193,444 B
- **Key changes:** Initial repository build pipeline (`build/build.py`) with 15
  patches across `00-android-kgsl/` (`0001`-`0005`), `10-chip-support/`
  (`0001`-`0003`), `20-nvn-correctness/0001`, `30-perf-cpu-mem/` (`0001`-`0004`),
  and `40-ir3-compiler/` (`0001`-`0002`).

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn2` | vs `pn1` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 3376.1 / 18.000 | +18.9% / +8.8% | - |
| `record` `render pass begin+end` (us / insns per call) | 1062.0 / 11,817 | +41.5% / +18.4% | - |
| `record` `draw` (us / insns per call) | 829.0 / 1,580 | +28.4% / +9.6% | - |
| `record` `submit` (us / insns per call) | 539.6 / 9,710 | +2.3% / +1.3% | - |
| `draw` 1000x200 tris, color (us) | 1670.5 | -0.1% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1362.8 | 0.0% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 6928.3 | 0.0% | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3872.7 | 0.0% | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 1.053 | +0.2% | 1.140 |
| `target` RGBA16F any format (ms/pass) | 2.074 | +0.2% | 2.182 |
| `kinds` `32 bit integer` (us) | 13321.7 | 0.0% | 6097.0* |
| `kinds` `float multiply-add` (us) | 16046.7 | 0.0% | 10114.4 |
| `kinds` `independent loads` (us) | 51515.1 | 0.0% | 51460.6 |
| `kinds` `divergent branches` (us) | 13518.4 | 0.0% | 8097.6 |
| `kinds` `lighting math` (us) | 16102.8 | 0.0% | 13205.9 |
| `kinds` `math on both sides` (us) | 16368.9 | 0.0% | 28396.9 |

\* `vsys` `32 bit integer` at 680 MHz (one 401 MHz round was 10334.1 us).

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`):

- **`turnip-reg-v2` (`20261231-154002-2711559-turnip-reg-v2`):**
  - MK8D: 59.8 fps, GPU 5.8/6.1 ms, rec 1.7 ms, cpu 1.4 ms, 176 draws (n=16)
  - SMO: 59.8 fps, GPU 7.6/7.7 ms, rec 3.0 ms, cpu 2.7 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 6.1/6.1 ms, rec 1.7 ms, cpu 1.6 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) |
| --- | --- | :---: | :---: | :---: |
| `voot1` (`r1_v2`) | 10, 26.4, 35.4/36.7 ms, 17.2 ms, 2139 | 33.60 ms / 27.4 (n=4) | 35.80 ms / 26.1 (n=5) | - |
| `voot2` (`r2_v2`) | 10, 26.5, 36.0/37.2 ms, 17.8 ms, 2167 | 34.50 ms / 27.3 (n=3) | 36.05 ms / 26.2 (n=6) | - |

Zero GPU hangs, zero crashes, zero `window 0x0` bounces. All `voot2` screenshots
(`r2_v2`, 50s and 85s) were clean.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` 81/81,
  `sub_16_1_1` 18/81, `sub_32_1_1` 18/81, `sub_64_1_1` 18/81
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 0):** 6 ok / 0 BAD / 153 nc
- **Conformance (`turnip-reg-v2`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS:** No standalone CTS run exists for `v2.zip`.

## Tester Runs

None recorded for `pn2`.

## Known Weaknesses and Regressions

- **Measured regression vs `pn1` (cause unproven):** `record_bench` jumped
  +537.3 us (+18.9%) and +1.453 M insns/frame (+8.8%), driven by
  `render pass begin+end` (+790k insns) and `draw` (+552k insns). At the same
  time `.text` grew +817,620 B (+16.0%) and `.eh_frame` grew +46,292 B (+17.2%).
  Both `pn1` and `pn2` used `-march=armv8.2-a+fp16+dotprod`. Because `pn1` has
  no repo build manifest, I suspect different optimization or LTO flags, but
  that is not proven.
- **Measured:** `100 draws of 8000 triangles` color (6928.3 us) and depth only
  (3872.7 us) remain slower than Qualcomm `vsys` (5362.7 / 2238.8 us).
- **Measured:** Subgroup scans fail 63/81 dispatches in `sub_{16,32,64}_1_1`
  (fixed in `pn8`).
- **Measured:** `target_bench` leaves `any format` images uncompressed
  (1.053 ms RGBA8, 2.074 ms RGBA16F).
