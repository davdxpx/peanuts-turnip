# Validation Overview (`pn1` to `pn9`)

Measured results for `peanuts-turnip` builds `pn1` through `pn9`, combining the
controlled AYN Thor benchmark series, conformance checks, Ocarina of Time runs,
and separate tester logs.

> **Important visual finding (`pn8` and `pn9`):** In `turnip-voot2`
> (`20261231-154005-2711755-turnip-voot2`), all four screenshots of `pn8`
> (`r2_v8_50s.png`, `r2_v8_85s.png`) and `pn9` (`r2_v9_50s.png`,
> `r2_v9_85s.png`) showed severe bright white diagonal streaks and dotted
> particle/ribbon corruption across Kokiri Forest. All 14 screenshots of
> `pn1`-`pn7` in `turnip-voot2` (`r2_v1`-`r2_v7`, 50s and 85s) were clean, and
> all 4 screenshots of `pn8`/`pn9` in `turnip-voot1` (`r1_v8`, `r1_v9`, 50s and
> 85s) were clean. An ABBA check on `pn9` (`turnip-v9-streak-ab`,
> `20261231-174321-2785906-turnip-v9-streak-ab`) reproduced the corruption with
> default settings (`ab_on1` corrupted in both 50s and 85s, `ab_on2` clean) and
> had no corruption in either run with `FD_DEV_FEATURES=merge_small_workgroups=0`
> (`ab_off1` and `ab_off2` both clean). Across all checked runs, 3 of 6 runs
> with small-workgroup merging enabled were corrupted (`r2_v8`, `r2_v9`,
> `ab_on1`) versus 0 of 2 with it disabled on `pn9` (and 0 of 7 runs, 14
> screenshots, on `pn1`-`pn7` in `turnip-voot2`). This confirms an intermittent visual regression in
> `30-perf-cpu-mem/0025-merge-small-workgroups.patch`. **Fixed in
> [pn10](pn10.md):** `v->shader_options.cs_merge_shift` was not restored from
> the shader disk cache, causing `SP_CS_CNTL_1.SHARED_SIZE` to underflow to
> 2 KB on every warm cache hit. Both cold and warm cache runs on `pn10` are
> clean.

## Test Methodology and Controlled Setup

All controlled lab, conformance, and game numbers in this directory come from
one device and one software stack:

- **Device:** AYN Thor (QCS8550, Adreno 740, Qualcomm system driver `V@0676` /
  `0x802a4035`, kernel 5.15, Android API 33)
- **App:** Peanuts Native `0.3.0.7-core.1.7` (commit `e56428b22a54`)
- **Build target:** `universal` (`vulkan.ad0xxx.so`, pinned Mesa commit
  `37685b9c3e315ed372fd2415a8270c52450d0c0a`, Clang 19.0.1 / NDK r28c, `-O3`,
  Full LTO, release build)
- **License and CPU baseline changes:**
  - `pn1`: **MIT**, `-march=armv8.2-a+fp16+dotprod` (pre-repo build)
  - `pn2`-`pn3`: **GPL-3.0-only**, `-march=armv8.2-a+fp16+dotprod`
  - `pn4`-`pn9`: **GPL-3.0-only**, `-march=armv8-a` (changed in `a495203`)
- **Game env flags:** `DM_LSFG=0` (overrides launcher default),
  `DM_VK_GIDENT=0`, `DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`
- **Controlled job IDs:**
  - Microbenchmarks (`turnip-vlab`): `20261231-153949-2711206-turnip-vlab`
    (3 rounds for `record`, `draw`, `target`, `kinds`; 1 round for `check-*`
    and `ubwc_probe`; includes Qualcomm system driver `vsys` where measured)
  - Game regression and conformance: `turnip-reg-v1`..`turnip-reg-v7`,
    `turnip-reg-u8` (`20261231-032825-2214809-turnip-reg-u8`),
    `turnip-reg-u9` (`20261231-145032-2678558-turnip-reg-u9`). Note that
    `regv8` (`04:01-04:06`) and `regv9` (`14:50-14:55`) ran earlier on
    2026-12-31 than `regv1`-`regv7` (`16:32-17:09`).
  - Ocarina of Time forward order (`v1` -> `v9`):
    `20261231-154001-2711498-turnip-voot1` (`turnip-voot1`)
  - Ocarina of Time reversed order (`v9` -> `v1`):
    `20261231-154005-2711755-turnip-voot2` (`turnip-voot2`)
  - Exact-binary Khronos CTS (`u7.zip` == `v7.zip`):
    `20261230-181857-1770194-cts-u7`

Every packaged binary SHA-256 matches across `vlab`, `regv`, `voot1`, and
`voot2`. The aliases `t1uni.zip`, `p6u.zip`, `u7.zip`, `u8.zip`, and `u9.zip`
are byte-identical to `v5.zip`, `v6.zip`, `v7.zip`, `v8.zip`, and `v9.zip`.

In `draw_bench`, raw `lab.txt` contains two distinct tests that both print
`the same, depth only`: `1000 draws of 200 triangles, depth only` and
`100 draws of 8000 triangles, depth only`. All tables in this directory keep
those two rows separate rather than pooling them.

## Per-Version Pages

| Version | Zip `packageVersion` | Commit | Patches | License | CPU Baseline | `.so` Size | Status Note |
| --- | --- | --- | ---: | --- | --- | ---: | --- |
| [pn1](pn1.md) | `1` | pre-series | N/A | MIT | `armv8.2-a+fp16+dotprod` | 10,285,025 B | Earliest MIT baseline |
| [pn2](pn2.md) | `27.0.0-pn2` | `be18bca` | 15 | GPL-3.0-only | `armv8.2-a+fp16+dotprod` | 11,141,273 B | First GPL-3.0-only repo build; +18.9% CPU recording |
| [pn3](pn3.md) | `27.0.0-pn3` | `f481ece` | 20 | GPL-3.0-only | `armv8.2-a+fp16+dotprod` | 11,206,809 B | Submit insns halved; 100x8000 tris -29.7% |
| [pn4](pn4.md) | `27.0.0-pn4` | `7faf3fc` | 46 | GPL-3.0-only | `armv8-a` | 11,206,817 B | 5 UBWC float-as-int BAD; `lighting math` +10.5% |
| [pn5](pn5.md) | `27.0.0-pn5-test1` | `37d4451` | 83 | GPL-3.0-only | `armv8-a` | 10,289,313 B | -8.0% CPU recording, -978 KB `.rodata`; 5 UBWC BAD |
| [pn6](pn6.md) | `27.0.0-pn6` | `39c1e61` | 83 | GPL-3.0-only | `armv8-a` | 10,289,313 B | Fixes 5 UBWC float-as-int BAD cases |
| [pn7](pn7.md) | `27.0.0-pn7-test1` | `ae0b2c6` | 84 | GPL-3.0-only | `armv8-a` | 10,354,865 B | UBWC until foreign view (127 ok, 0 BAD); CTS `image` pass |
| [pn8](pn8.md) | `27.0.0-pn8-test1` | `1b35bb0` | 86 | GPL-3.0-only | `armv8-a` | 10,354,865 B | Subgroup scan 81/81; merged workgroups; **white streaks in `voot2`** |
| [pn9](pn9.md) | `27.0.0-pn9-test1` | `ca7babc` | 86 | GPL-3.0-only | `armv8-a` | 10,354,865 B | 2D x/y pairing; `regv9` `mem.leak_10k` FAIL; **white streaks in `voot2`** |
| [pn10](pn10.md) | `27.0.0-pn10` | `b169b8f` | 86 | GPL-3.0-only | `armv8-a` | 10,354,865 B | Fixes `pn8`/`pn9` cache bug; all 4 CTS pass; `0006` empty-block bug found later |
| [pn11](pn11.md) | `27.0.0-pn11` | `b4f9331` | 86 | GPL-3.0-only | `armv8-a` | 10,354,865 B | Fixes `0006` scan-loop exit (`72/72` host); `38/38` Thor; cold+warm OoT clean; 18/18 conf |
| [pn12](pn12.md) | `27.0.0-pn12` | `2239991` | 104 | GPL-3.0-only | `armv8-a` | 10,485,553 B | -12.9% CPU recording (`-18.0%` insns); no `--novs` on `a7xx-opt`; OoT clean; 18/18 conf; all 4 CTS pass |
| [pn13](pn13.md) | `27.0.0-pn13` | `main` | 110 | GPL-3.0-only | `armv8-a` | 10,092,337 B (`a7xx-pgo`: 9,109,297 B) | -23.9% CPU recording vs `pn11` (`p13`), `ubwc_probe` 129/0, depth-only 1.85x, OoT heavy 28.3 fps, 18/18 conf, all 4 CTS pass |
| [pn14](pn14.md) | `T14` | `main` | 119 | GPL-3.0-only | `armv8-a` | 8,121,937 B (`a7xx-pgo`: 7,405,977 B) | `record_bench` 1,823.0 us (-20.1% vs T13), `ubwc_probe` 257/0, all `draw_bench` rows ahead of TurnipZ v0.6.0, `.text` 3.78 MB (`a7xx-pgo`, zero features removed), opt-in ZSR + context recovery, OoT heavy 29.1 fps, 18/18 conf, all 4 CTS pass (27,711) |

## Cross-Version Lab Benchmarks (`turnip-vlab`)

All timings are 3-round medians from `20261231-153949-2711206-turnip-vlab`
unless noted. `vsys` is Qualcomm system driver `V@0676` (`0x802a4035`).

### CPU Recording (`record_bench`) and Draw / Target Benchmarks

| Metric | `pn1` | `pn2` | `pn3` | `pn4` | `pn5` | `pn6` | `pn7` | `pn8` | `pn9` | `vsys` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `record` whole frame (us) | 2838.8 | 3376.1 | 3112.9 | 3088.7 | 2841.1 | 2868.9 | 2880.8 | 2842.8 | 2844.6 | - |
| `record` whole frame (M insns) | 16.547 | 18.000 | 17.503 | 17.673 | 16.510 | 16.510 | 16.567 | 16.563 | 16.566 | - |
| `draw` 1000x200 tris, color (us) | 1671.8 | 1670.5 | 1670.6 | 1673.9 | 1671.5 | 1667.5 | 1671.8 | 1671.2 | 1670.4 | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1362.8 | 1362.8 | 1362.6 | 1359.6 | 1359.4 | 1359.5 | 1359.5 | 1359.5 | 1359.5 | 1724.9 |
| `draw` 100x8000 tris, color (us) | 6927.4 | 6928.3 | 4869.4 | 4871.4 | 4876.1 | 4872.0 | 4876.6 | 4873.5 | 4872.8 | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3872.7 | 3872.7 | 3872.6 | 3871.6 | 3871.4 | 3871.4 | 3871.3 | 3871.1 | 3871.4 | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 1.051 | 1.053 | 1.049 | 1.050 | 1.041 | 1.044 | 0.210 | 0.210 | 0.212 | 1.140 |
| `target` RGBA16F any format (ms/pass) | 2.070 | 2.074 | 2.071 | 2.077 | 2.068 | 2.068 | 0.441 | 0.448 | 0.450 | 2.182 |

Note: `record_bench` reported `note: could not pin to that core` on all builds,
but instruction counts varied by less than 0.1% across all 3 rounds.

### Compute Kernels (`kinds.comp`, 8x8 workgroups, us)

| Kernel | `pn1` | `pn2` | `pn3` | `pn4` | `pn5` | `pn6` | `pn7` | `pn8` | `pn9` | `vsys` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `32 bit integer`* | 13321.7 | 13321.7 | 13321.7 | 13400.4 | 13400.4 | 13400.4 | 13400.4 | 9858.6* | 6690.6* | 6097.0* |
| `float multiply-add` | 16046.8 | 16046.7 | 16046.7 | 16033.7 | 16034.2 | 16034.2 | 16035.1 | 10872.1 | 9383.6 | 10114.4 |
| `independent loads` | 51516.2 | 51515.1 | 51511.8 | 51509.8 | 51508.6 | 51505.8 | 51510.6 | 40404.1 | 40300.9 | 51460.6 |
| `divergent branches` | 13519.4 | 13518.4 | 13518.4 | 13682.9 | 13685.8 | 13683.7 | 13683.7 | 7426.7 | 7079.7 | 8097.6 |
| `lighting math` | 16103.2 | 16102.8 | 16102.9 | 17793.8 | 17795.2 | 17795.8 | 17795.8 | 14691.6 | 14674.0 | 13205.9 |
| `math on both sides` | 16368.9 | 16368.9 | 16368.9 | 15601.6 | 15602.3 | 15602.3 | 15602.3 | 11232.0 | 11280.8 | 28396.9 |

\* **Clock skew on `32 bit integer`:** `pn8`'s 3-round median (9858.6 us)
picked a 401 MHz round (r1: 6889.1 us @ 680 MHz, r2: 9858.6 us @ 401 MHz,
r3: 9862.3 us @ 401 MHz). `pn9`'s median (6690.6 us) picked 680 MHz rounds
(r1: 9578.2 us @ 401 MHz, r2: 6690.6 us @ 680 MHz, r3: 6690.6 us @ 680 MHz).
At 680 MHz, `pn8` is 6889.1 us vs `pn9` 6690.6 us (-2.9%). `vsys` also saw one
401 MHz round (10334.1 us vs 6097.0 / 6096.8 us @ 680 MHz).

### Correctness Probes (`groups_check` and `ubwc_probe`, 1 round)

| Check | `pn1` | `pn2` | `pn3` | `pn4` | `pn5` | `pn6` | `pn7` | `pn8` | `pn9` |
| --- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `groups_8_8_1` | 81/81 | 81/81 | 81/81 | 81/81 | 81/81 | 81/81 | 81/81 | 81/81 | 81/81 |
| `sub_16_1_1` | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 81/81 | 81/81 |
| `sub_32_1_1` | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 81/81 | 81/81 |
| `sub_64_1_1` | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 18/81 | 81/81 | 81/81 |
| `ubwc_probe` (`ok/BAD/nc`) | 6/0/153 | 6/0/153 | 6/0/153 | 9/5/145 | 9/5/145 | 9/0/150 | 127/0/32 | 127/0/32 | 127/0/32 |

`ubwc_probe` covers 53 format pairs across 3 modes (159 cases). `pn4` and `pn5`
exited with code 1 due to 5 wrong-texel `listed` float-as-int views.

## Cross-Version Game and Conformance Results

### Conformance, MK8D, SMO, and Z-A (`turnip-reg-*`)

| Ver | Job | `conf` | MK8D (`fps`, `g50/90`) | SMO (`fps`, `g50/90`) | Z-A (`fps`, `g50/90`) |
| --- | --- | :---: | :---: | :---: | :---: |
| `pn1` | `turnip-reg-v1` | 18/18 | 59.8, 5.8/6.2 ms | 59.8, 7.6/7.7 ms | 29.9, 6.1/6.1 ms |
| `pn2` | `turnip-reg-v2` | 18/18 | 59.8, 5.8/6.1 ms | 59.8, 7.6/7.7 ms | 29.9, 6.1/6.1 ms |
| `pn3` | `turnip-reg-v3` | 18/18 | 59.8, 5.8/6.2 ms | 59.8, 7.6/7.7 ms | 29.9, 5.9/5.9 ms |
| `pn4` | `turnip-reg-v4` | 18/18 | 59.8, 5.8/6.2 ms | 59.8, 7.7/7.8 ms | 29.9, 5.9/5.9 ms |
| `pn5` | `turnip-reg-v5` | 18/18 | 59.8, 5.6/5.9 ms | 59.8, 7.7/7.7 ms | 29.9, 6.1/6.1 ms |
| `pn6` | `turnip-reg-v6` | 18/18 | 59.8, 5.7/6.0 ms | 59.8, 7.6/7.7 ms | 29.9, 6.1/6.1 ms |
| `pn7` | `turnip-reg-v7` | 18/18 | 59.8, 5.6/6.0 ms | 59.8, 7.6/7.7 ms | 29.9, 6.1/6.1 ms |
| `pn8` | `turnip-reg-u8` | 18/18 | 59.8, 5.6/6.0 ms | 59.8, 7.7/7.8 ms | 29.9, 6.1/6.1 ms |
| `pn9` | `turnip-reg-u9` | **17/18** | 59.8, 5.7/6.2 ms | 59.8, 7.6/7.7 ms | 29.9, 6.1/6.1 ms |

Zero hangs, crashes, or pool-out events occurred in all 9 runs. SMO reported
the same single `[RED]` line on every build (`primitive restart index 0xffffffff`).
`regv9` failed `mem.leak_10k` (`placed_delta=65536 B`, `rss_delta_mb=0.004`);
see [Notable Regressions and Open Questions](#notable-regressions-and-open-questions).

### Ocarina of Time: Both Controlled Runs (`turnip-voot1` and `turnip-voot2`)

All heavy windows (`>= 1500` draws) ran at 680/680 MHz with zero GPU hangs,
zero crashes, and zero `VK_ERROR_DEVICE_LOST`. `turnip-voot1` ran `pn1` -> `pn9`;
`turnip-voot2` ran reversed `pn9` -> `pn1`.

| Ver | `voot1` `>= 1500` dr (`gpu50` / `fps` / `draws`) | `voot2` `>= 1500` dr (`gpu50` / `fps` / `draws`) | `voot1` / `voot2` `1700-1900` dr (`gpu50` / `fps`) | `voot1` / `voot2` `2100-2250` dr (`gpu50` / `fps`) | `voot2` Screenshots |
| --- | :---: | :---: | :---: | :---: | :---: |
| `pn1` | 35.5 ms / 26.2 / 2173 | 35.8 ms / 26.3 / 2170 | 33.70 / 27.4 \| 34.30 / 27.3 | 35.65 / 26.3 \| 36.00 / 26.3 | Clean |
| `pn2` | 35.4 ms / 26.4 / 2139 | 36.0 ms / 26.5 / 2167 | 33.60 / 27.4 \| 34.50 / 27.3 | 35.80 / 26.1 \| 36.05 / 26.2 | Clean |
| `pn3` | 35.5 ms / 26.0 / 2130 | 36.0 ms / 26.0 / 2124 | 33.75 / 27.2 \| 34.00 / 27.4 | 35.90 / 25.9 \| 36.00 / 25.9 | Clean |
| `pn4` | 34.9 ms / 26.8 / 2190 | 35.4 ms / 26.4 / 2209 | 34.10 / 27.0 \| 34.10 / 27.0 | 34.90 / 26.7 \| 35.40 / 26.4 | Clean |
| `pn5` | 34.3 ms / 27.2 / 2172 | 35.0 ms / 26.0 / 2156 | 33.50 / 27.3 \| 34.30 / 27.4 | 34.40 / 27.2 \| 34.70 / 26.9 | Clean |
| `pn6` | 34.7 ms / 26.5 / 2046 | 34.9 ms / 27.1 / 2187 | 33.80 / 27.5 \| 34.00 / 27.5 | 34.70 / 26.8 \| 34.80 / 27.2 | Clean |
| `pn7` | 34.6 ms / 27.1 / 2193 | 34.6 ms / 27.3 / 2184 | 33.65 / 27.5 \| 34.00 / 27.8 | 34.65 / 27.1 \| 34.60 / 27.3 | Clean |
| `pn8` | 33.3 ms / 28.1 / 2196 | 33.0 ms / 28.6 / 2194 | 32.75 / 28.5 \| 31.65 / 29.3 | 33.50 / 28.1 \| 33.00 / 28.5 | **Corrupted** (both) |
| `pn9` | 33.5 ms / 27.8 / 2146 | 32.5 ms / 28.1 / 2186 | 32.70 / 28.3 \| 30.00* / 28.8 | 33.45 / 27.8 \| 33.00 / 28.7 | **Corrupted** (both) |

\* `r2_v9`'s `1700-1900` draw median (30.00 ms) includes scene entry/exit
transition windows (`f=977` at 10.80 ms, `f=2362` at 29.00 ms). Excluding those
two, steady `1700-1900` draw windows are 31.60 and 31.00 ms (median 31.30 ms)
vs `r2_v8`'s 31.65 ms.

In `turnip-voot1`, all 4 screenshots of `pn8` and `pn9` (`r1_v8`, `r1_v9`, 50s
and 85s) were clean. In `turnip-voot2`, all 4 screenshots of `pn8` and `pn9`
showed white diagonal streaks and dotted particle/ribbon corruption across
Kokiri Forest.

## Tester Runs (Separate From Controlled Thor Series)

Scenes, locations, clocks, thermal states, and settings differ across tester
logs, so these numbers are **not** directly comparable to the controlled AYN
Thor series above. In addition, both Xiaomi devices report
`GPU MHz not readable` in pace lines.

Across all builds, there are **16 Peanuts Turnip tester logs**:

- **Versions with 0 tester logs:** `pn1`, `pn2`, `pn3`, `pn6`, `pn9`
- **`pn4` (3 logs):** 1 raw log analyzed directly
  (`01007EF00011E000-20261229-220928.log`, Adreno 845, BotW), plus 2
  summary-only entries from `inv.json` whose raw logs are not available
  (`01008F6008C5E000-20261229-170941.log`,
  `01007EF00011E000-20261229-225213.log`).
- **`pn5` (6 raw logs):** 4 on AYN Thor (Adreno 740, BotW) and 2 on Xiaomi
  `2609BPN61G` (Adreno 845, BotW).
- **`pn7` (6 raw logs):** 2 on AYN Thor (BotW), 1 on AYN Thor (Pokemon Violet),
  1 on AYN Thor (Pokemon Legends: Z-A), and 2 on Xiaomi `2512BPNDAG`
  (Adreno 840, Xenoblade Chronicles: DE). Note that
  `0100FF500E34A000-20261231-214119.log` ran with **`TU_DEBUG=flushall` ON**
  (`DM_VK_TU_FLUSHALL=1`), whereas `0100FF500E34A000-20261231-124557.log` and
  the `Turnip Gen8 V41` comparison log `0100FF500E34A000-20261230-231832.log`
  ran without it.
- **`pn8` (1 log, summary-only):** `01007EF00011E000-20261231-152323.log`
  (Xiaomi `2609BPN61G`, Adreno 845, BotW; raw log not available, `inv.json`
  summary only: 5.08 min, 61 windows, median 30.2 fps, GPU 6.6 ms).

Per-log details live on [pn4.md](pn4.md), [pn5.md](pn5.md), [pn7.md](pn7.md),
and [pn8.md](pn8.md).

**Cross-driver stall check and crash count:** Across all 13 raw Peanuts Turnip
logs, there were **0** `VK_ERROR_DEVICE_LOST`, **0** `gpu fault`, and **0**
crashes/ANRs. The 0.3-0.7 s GPU fence and acquire waits seen in some logs are
not specific to Peanuts Turnip: similar 0.3-0.7 s waits also appear in tester
logs using Samsung Xclipse (`system`), ARM Mali (`system` and `PanVK`), and
other Turnip builds (`Turnip_A8xx_P1-Fix`, `Turnip_A6xx_A7xx_P1-Fix`).

## Notable Regressions and Open Questions

- **`pn8` / `pn9` intermittent OoT visual corruption (open):** Severe bright
  white diagonal streaks and dotted particle/ribbon corruption across Kokiri
  Forest in all 4 `turnip-voot2` screenshots (`r2_v8_50s.png`, `r2_v8_85s.png`,
  `r2_v9_50s.png`, `r2_v9_85s.png`). Clean on `pn1`-`pn7` in `voot2` and clean
  on `pn8`/`pn9` in `voot1`. Confirmed by ABBA on `pn9` (`turnip-v9-streak-ab`,
  `20261231-174321-2785906-turnip-v9-streak-ab`): `ab_on1` corrupted (50s and
  85s), `ab_on2` clean, while both `FD_DEV_FEATURES=merge_small_workgroups=0`
  runs (`ab_off1`, `ab_off2`) were clean. This links the intermittent
  regression to `30-perf-cpu-mem/0025-merge-small-workgroups.patch`. **Fixed in
  [pn10](pn10.md)** (`cs_merge_shift` was dropped on shader-cache deserialize,
  shrinking shared memory to 2 KB on warm cache hits).
- **`pn1` -> `pn2` CPU recording jump (+18.9% / +818 KB `.text`, unproven):**
  `record_bench` went from 2838.8 us (16.547 M insns) on `pn1` to 3376.1 us
  (18.000 M insns) on `pn2`, while `.text` grew +817,620 B (+16.0%). Both used
  `-march=armv8.2-a+fp16+dotprod`. Because `pn1` was built before the repo's
  `build/build.py` manifest existed, I suspect different optimization/LTO flags,
  but that is not proven.
- **`pn4` -> `pn5` CPU recording drop (-8.0% / -978 KB `.rodata`):**
  `record_bench` improved from 3088.7 us (17.673 M insns) to 2841.1 us
  (16.510 M insns) after `30-perf-cpu-mem/0016`-`0021`. `.rodata` dropped by
  977,960 B (-30.6%), consistent with `50-mesa-backports/0029-mr46065-nir-tables.patch`.
- **`pn4`-`pn7` `kinds | lighting math` (+10.5%, root patch unproven):** Jumped
  from 16102.9 us (`pn3`) to 17793.8 us (`pn4`) and stayed near 17.8 ms through
  `pn7` before dropping to 14691.6 / 14674.0 us on `pn8`/`pn9`. Candidate `pn4`
  patches include `0016-mr47680-sched-false-deps.patch`, `0017`, and `0019`,
  but ISA disassembly is still needed to prove which patch caused it.
- **`pn4` / `pn5` UBWC float-as-int (5 BAD cases, fixed in `pn6`):**
  `ubwc_probe` failed 5 `listed` float-as-int views (up to 626,688 / 921,600
  wrong texels on `R16G16B16A16_SFLOAT` as `UINT`). Fixed in `pn6` (`39c1e61`).
- **`regv9` `mem.leak_10k` FAIL (`placed_delta=65536 B`):**
  `turnip-reg-u9` scored 17/18 (`rss_delta_mb=0.004`, `um_kept=0/0`). Earlier
  runs saw a ~1/8 non-driver flake on this test, and the separate `regs9` job
  (`20261231-145033-2678624-turnip-reg-s9`) passed 18/18 with `placed_delta=0 B`.
  Needs a repeat run on `u9.zip` to rule out a real regression.
- **`100 draws of 8000 triangles, depth only` gap vs Qualcomm:** Turnip takes
  3871.1-3872.7 us vs Qualcomm `vsys` 2238.8 us (1.73x slower), while
  `1000 draws of 200 triangles, depth only` is 1359.4-1362.8 us vs `vsys`
  1724.9 us (21% faster).
- **Android focus/surface `window 0x0` bounces (not device losses):** `r1_v6`
  (1 hit), `r2_v5` (2 hits), and `r2_v7` (3 hits) showed `oe focus state -> 2`,
  `oe notification popped by the game: 15`, `window 0x0`, and swapchain
  recreation. None were `VK_ERROR_DEVICE_LOST` or GPU hangs.
- **Khronos CTS coverage gap:** Only `u7.zip` (identical to `v7.zip`) ran a
  standalone CTS job (`20261230-181857-1770194-cts-u7`, `image`: 10734 Pass,
  5856 NotSupported, 0 Fail). No standalone CTS job exists on the exact
  `v6.zip`, `v8.zip`, or `v9.zip` binaries.
