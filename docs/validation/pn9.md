# Validation: `pn9`

[Back to overview](README.md) | Prev: [pn8](pn8.md) | Next: [pn10](pn10.md)

> **Critical measured visual finding:** In `turnip-voot2`
> (`20261231-154005-2711755-turnip-voot2`), both screenshots of `pn9`
> (`r2_v9_50s.png`, `r2_v9_85s.png`) showed severe bright white diagonal streaks
> and dotted particle/ribbon corruption across Kokiri Forest. All 14
> screenshots of `pn1`-`pn7` in `turnip-voot2` were clean, and both `pn9`
> screenshots in `turnip-voot1` (`r1_v9`, 50s and 85s) were clean. This is an
> intermittent visual regression observed on `pn8` and `pn9`. An ABBA check on
> `pn9` (`turnip-v9-streak-ab`, `20261231-174321-2785906-turnip-v9-streak-ab`)
> reproduced the streaks with default settings (`ab_on1` corrupted, `ab_on2`
> clean) and cleared them in both `FD_DEV_FEATURES=merge_small_workgroups=0`
> runs (`ab_off1`, `ab_off2` clean), linking the regression to
> `30-perf-cpu-mem/0025-merge-small-workgroups.patch`. **Fixed in
> [pn10](pn10.md)** (`cs_merge_shift` dropped on shader-cache deserialize).

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn9-test1` (`v9.zip`, alias `u9.zip`, `.so` SHA-256 `81c3bf32efa88492`, `tuBuildId` `a2f3bb560d7bae24`)
- **Commit / patches:** `ca7babc` (2026-12-31), 86 patches (same count as `pn8`)
- **License:** GPL-3.0-only
- **CPU baseline:** `-march=armv8-a`
- **ELF sizes:** `.so` 10,354,865 B | `.text` 6,002,744 B | `.rodata` 2,220,556 B
- **Key change:** Edited `30-perf-cpu-mem/0025-merge-small-workgroups.patch` in
  place to keep x and y paired in merged 2D workgroups.

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn9` | vs `pn8` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 2844.6 / 16.566 | +0.1% / 0.0% | - |
| `record` `render pass begin+end` (us / insns per call) | 633.4 / 9,832 | -0.6% / 0.0% | - |
| `record` `draw` (us / insns per call) | 815.1 / 1,513 | +0.1% / 0.0% | - |
| `record` `submit` (us / insns per call) | 457.8 / 4,795 | -0.2% / +0.1% | - |
| `draw` 1000x200 tris, color (us) | 1670.4 | 0.0% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1359.5 | 0.0% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 4872.8 | 0.0% | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3871.4 | 0.0% | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 0.212 | +1.0% | 1.140 |
| `target` RGBA16F any format (ms/pass) | 0.450 | +0.4% | 2.182 |
| `kinds` `32 bit integer` (us)* | **6690.6*** | **-2.9%*** (at 680 MHz) | 6097.0* |
| `kinds` `float multiply-add` (us) | 9383.6 | **-13.7%** | 10114.4 |
| `kinds` `special functions` (us) | 16257.7 | 0.0% | 16190.5 |
| `kinds` `dependent loads` (us) | 60973.6 | +0.8% | 60591.1 |
| `kinds` `independent loads` (us) | 40300.9 | -0.3% | 51460.6 |
| `kinds` `divergent branches` (us) | 7079.7 | **-4.7%** | 8097.6 |
| `kinds` `half precision` (us) | 8653.9 | -0.9% | 9199.3 |
| `kinds` `min, max, select` (us) | 14044.3 | +0.5% | 14166.7 |
| `kinds` `lighting math` (us) | 14674.0 | -0.1% | 13205.9 |
| `kinds` `load with a bounds check` (us) | 8303.8 | -2.9% | 12022.8 |
| `kinds` `branch with some math` (us) | 14615.9 | -0.5% | 16200.6 |
| `kinds` `math on both sides` (us) | 11280.8 | +0.4% | 28396.9 |

\* **Clock skew note:** `pn9`'s 3-round median (6690.6 us) picked 680 MHz
rounds (r1: 9578.2 us @ 401 MHz, r2: 6690.6 us @ 680 MHz, r3: 6690.6 us @ 680
MHz). `pn8`'s raw median (9858.6 us) picked a 401 MHz round; at 680 MHz `pn8`
was 6889.1 us, so the apples-to-apples difference is -2.9%.

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`). Note: `turnip-reg-u9` ran earlier on
2026-12-31 (`14:50-14:55`) than `regv1`-`regv7` (`16:32-17:09`).

- **`turnip-reg-u9` (`20261231-145032-2678558-turnip-reg-u9`):**
  - MK8D: 59.8 fps, GPU 5.7/6.2 ms, rec 1.6 ms, cpu 1.4 ms, 184 draws (n=18)
  - SMO: 59.8 fps, GPU 7.6/7.7 ms, rec 2.9 ms, cpu 2.8 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 6.1/6.1 ms, rec 1.8 ms, cpu 1.7 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) | Screenshots |
| --- | --- | :---: | :---: | :---: | :---: |
| `voot1` (`r1_v9`) | 11, 27.8, 33.5/34.8 ms, 19.8 ms, 2146 | 32.70 ms / 28.3 (n=3) | 33.45 ms / 27.8 (n=4) | 40.10 ms / 23.9 (n=2) | Clean |
| `voot2` (`r2_v9`) | 11, 28.1, 32.5/34.9 ms, 19.6 ms, 2186 | 30.00* ms / 28.8 (n=4) | 33.00 ms / 28.7 (n=3) | 40.20 ms / 23.7 (n=2) | **Corrupted** (both) |

\* `r2_v9`'s `1700-1900` draw median (30.00 ms) includes scene entry/exit
transition windows (`f=977` at 10.80 ms, `f=2362` at 29.00 ms). Excluding those
two, steady `1700-1900` draw windows are 31.60 and 31.00 ms (median 31.30 ms)
vs `r2_v8`'s 31.65 ms. In steady `2100-2250` draws, `pn8` and `pn9` are
effectively tied. Start temperatures were nearly identical (first `hal-adapt`
reading: 94.3 C on `r2_v9` vs 94.7 C on `r2_v8`; 74.2 C on `r2_v9` was a
late-run reading after frame 3000, while 86.0 C on `r2_v8` was mid-run).

Zero GPU hangs, zero crashes, zero `window 0x0` bounces. Both `r2_v9_50s.png`
and `r2_v9_85s.png` showed severe white diagonal streaks and dotted
particle/ribbon corruption.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` **81/81**,
  `sub_16_1_1` **81/81**, `sub_32_1_1` **81/81**, `sub_64_1_1` **81/81**
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 0):** 127 ok / 0 BAD / 32 nc
- **Conformance (`turnip-reg-u9`):** **17/18 PASS, 1 FAIL**
  - Failed test: **`mem.leak_10k`**
  - Detail: `10,000 cycles rss_delta=0.00 MiB (anon=0.00 file=0.00 shmem=0.00) placed_delta=65536 B um_kept=0/0` (`rss_delta_mb=0.004`, `placed_delta_b=65536`, `ms=264.45`)
  - Context: `regv1`-`regv8` passed 18/18 (`placed_delta=0 B`). This test has
    an ~1/8 non-driver flake rate, and the separate `regs9` job
    (`20261231-145033-2678624-turnip-reg-s9`, different zip `s9.zip`) passed
    18/18 with `placed_delta=0 B`. Needs a repeat run on `u9.zip` to confirm.
- **Khronos CTS:** No standalone CTS run exists on the exact `v9.zip` binary.

## Tester Runs

None recorded for `pn9`.

## Known Weaknesses and Regressions

- **Measured visual regression (open):** Severe white diagonal streaks and
  dotted particle/ribbon corruption across Kokiri Forest in both `turnip-voot2`
  screenshots (`r2_v9_50s.png`, `r2_v9_85s.png`). Clean in `turnip-voot1`.
  Confirmed intermittent in `30-perf-cpu-mem/0025-merge-small-workgroups.patch`
  via ABBA on `pn9` (`turnip-v9-streak-ab`: `ab_on1` corrupted, `ab_on2` clean,
  `ab_off1`/`ab_off2` clean with `FD_DEV_FEATURES=merge_small_workgroups=0`).
  **Fixed in [pn10](pn10.md)** (`cs_merge_shift` dropped on shader-cache
  deserialize, shrinking shared memory to 2 KB on warm cache hits).
- **Measured conformance failure (needs repeat run):** `regv9` failed
  `mem.leak_10k` (`placed_delta=65536 B`). Because `mem.leak_10k` flakes ~1/8
  of the time and `regs9` passed 18/18 with 0 B, this should be re-run on
  `u9.zip`.
- **Measured:** `100 draws of 8000 triangles, depth only` (3871.4 us) remains
  1.73x slower than Qualcomm `vsys` (2238.8 us).
- **Measured:** `kinds | lighting math` (14674.0 us) is still 11.1% slower than
  Qualcomm `vsys` (13205.9 us).
- **Coverage gap:** No standalone CTS run on the exact `v9.zip` binary, and
  no tester logs recorded for `pn9`.
