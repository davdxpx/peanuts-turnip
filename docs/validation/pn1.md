# Validation: `pn1`

[Back to overview](README.md) | Next: [pn2](pn2.md)

## What Is New

- **Zip `packageVersion`:** `1` (`v1.zip`, `.so` SHA-256 `faec94a1e0b6219f`)
- **Commit / patches:** Pre-`universal.series` build (area `effce3e`-`6478f82`);
  no `tuBuildId` or `peanutsContract` in `meta.json`
- **License:** MIT (only build before the repo switched to GPL-3.0-only)
- **CPU baseline:** `-march=armv8.2-a+fp16+dotprod`
- **ELF sizes:** `.so` 10,285,025 B | `.text` 5,095,572 B | `.rodata` 3,199,972 B
- **Notes:** Earliest packaged build kept for cross-version comparison. It was
  built before `build/build.py` existed in this repository, so its exact Meson
  and Clang flags are not recorded here.

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn1` | Qualcomm `vsys` |
| --- | ---: | ---: |
| `record` whole frame (us / M insns) | 2838.8 / 16.547 | - |
| `record` `render pass begin+end` (us / insns per call) | 750.5 / 9,980 | - |
| `record` `draw` (us / insns per call) | 645.6 / 1,442 | - |
| `record` `submit` (us / insns per call) | 527.5 / 9,586 | - |
| `draw` 1000x200 tris, color (us) | 1671.8 | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1362.8 | 1724.9 |
| `draw` 100x8000 tris, color (us) | 6927.4 | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3872.7 | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 1.051 | 1.140 |
| `target` RGBA16F any format (ms/pass) | 2.070 | 2.182 |
| `kinds` `32 bit integer` (us) | 13321.7 | 6097.0* |
| `kinds` `float multiply-add` (us) | 16046.8 | 10114.4 |
| `kinds` `independent loads` (us) | 51516.2 | 51460.6 |
| `kinds` `divergent branches` (us) | 13519.4 | 8097.6 |
| `kinds` `lighting math` (us) | 16103.2 | 13205.9 |
| `kinds` `math on both sides` (us) | 16368.9 | 28396.9 |

\* `vsys` `32 bit integer` included one 401 MHz round (10334.1 us); 6097.0 us is
at 680 MHz.

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`):

- **`turnip-reg-v1` (`20261231-154002-2711527-turnip-reg-v1`):**
  - MK8D: 59.8 fps, GPU 5.8/6.2 ms, rec 1.6 ms, cpu 1.3 ms, 181 draws (n=17)
  - SMO: 59.8 fps, GPU 7.6/7.7 ms, rec 2.6 ms, cpu 2.5 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 6.1/6.1 ms, rec 1.6 ms, cpu 1.6 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) |
| --- | --- | :---: | :---: | :---: |
| `voot1` (`r1_v1`) | 11, 26.2, 35.5/37.0 ms, 21.1 ms, 2173 | 33.70 ms / 27.4 (n=4) | 35.65 ms / 26.3 (n=2) | 41.70 ms / 22.5 (n=3) |
| `voot2` (`r2_v1`) | 10, 26.3, 35.8/37.1 ms, 17.0 ms, 2170 | 34.30 ms / 27.3 (n=2) | 36.00 ms / 26.3 (n=5) | - |

Zero GPU hangs, zero crashes, zero `window 0x0` bounces. All `voot2` screenshots
(`r2_v1`, 50s and 85s) were clean.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` 81/81,
  `sub_16_1_1` 18/81, `sub_32_1_1` 18/81, `sub_64_1_1` 18/81
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 0):** 6 ok / 0 BAD / 153 nc
  (`listed` 6/0/47, `any format` 0/0/53, `view later` 0/0/53)
- **Conformance (`turnip-reg-v1`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS:** No standalone CTS run exists for `v1.zip`.

## Tester Runs

None recorded for `pn1`.

## Known Weaknesses and Regressions

- **Measured:** Subgroup scans at the end of a branch fail 63/81 dispatches in
  `sub_{16,32,64}_1_1` (fixed in `pn8`).
- **Measured:** `100 draws of 8000 triangles` color (6927.4 us) is slower than
  Qualcomm `vsys` (5362.7 us); `depth only` (3872.7 us) is 1.73x slower than
  `vsys` (2238.8 us).
- **Measured:** `target_bench` leaves `any format` images uncompressed
  (1.051 ms RGBA8, 2.070 ms RGBA16F).
- **Measured:** Small 8x8 compute workgroups leave half of the Adreno 740 wave
  pair idle (improved in `pn8`/`pn9`).
- **Unproven comparison note:** `pn1` has the lowest `.text` size
  (5,095,572 B) and fast `record_bench` (2838.8 us), before the +18.9% jump in
  `pn2`. Because `pn1` has no repo build manifest, the exact cause of the
  `pn1` -> `pn2` jump is not proven.
