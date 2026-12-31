# Validation: `pn4`

[Back to overview](README.md) | Prev: [pn3](pn3.md) | Next: [pn5](pn5.md)

## What Is New

- **Zip `packageVersion`:** `27.0.0-pn4` (`v4.zip`, `.so` SHA-256 `44820571623cd9a5`, `tuBuildId` `a5a36df3d34348ce`)
- **Commit / patches:** `7faf3fc` (2026-12-29), 46 patches (+26 net vs `pn3`)
- **License:** GPL-3.0-only
- **CPU baseline:** `-march=armv8-a` (changed from `armv8.2-a+fp16+dotprod` in
  commit `a495203` to cover all arm64 phones)
- **ELF sizes:** `.so` 11,206,817 B | `.text` 5,933,312 B | `.rodata` 3,198,516 B
- **Key changes added in `pn4`:**
  - `50-mesa-backports/0001`-`0019` (overflow/budget guards, RA/pipeline memory,
    LRZ, UBWC format lists `!47708`, scheduling `!47680`, early preamble `!46556`,
    SSBO `ldib` `!47716`, `mad32`/`addh` `!47224`)
  - `20-nvn-correctness/0002-stale-draw-states.patch`
  - `30-perf-cpu-mem/0007-trim-oversized-cs.patch`, `0008-lrz-clear-before-draws.patch`
  - `00-android-kgsl/0009-mr44464-snapalloc-ubwc.patch`, `0010-kgsl-host-ptr-accounting.patch`
  - `10-chip-support/0004`-`0006` (Adreno 845/850 support, 8xx LRZ reset and bindless invalidate)

## Lab Results (`turnip-vlab`)

3-round medians from `20261231-153949-2711206-turnip-vlab` (AYN Thor, Adreno
740, `V@0676`):

| Benchmark | `pn4` | vs `pn3` | Qualcomm `vsys` |
| --- | ---: | ---: | ---: |
| `record` whole frame (us / M insns) | 3088.7 / 17.673 | -0.8% / +1.0% | - |
| `record` `render pass begin+end` (us / insns per call) | 838.6 / 11,153 | -1.0% / +0.2% | - |
| `record` `draw` (us / insns per call) | 851.7 / 1,623 | +2.0% / +2.7% | - |
| `record` `submit` (us / insns per call) | 464.2 / 4,739 | -0.4% / +0.8% | - |
| `draw` 1000x200 tris, color (us) | 1673.9 | +0.2% | 2118.3 |
| `draw` 1000x200 tris, depth only (us) | 1359.6 | -0.2% | 1724.9 |
| `draw` 100x8000 tris, color (us) | 4871.4 | 0.0% | 5362.7 |
| `draw` 100x8000 tris, depth only (us) | 3871.6 | 0.0% | 2238.8 |
| `target` RGBA8 any format (ms/pass) | 1.050 | +0.1% | 1.140 |
| `target` RGBA16F any format (ms/pass) | 2.077 | +0.3% | 2.182 |
| `kinds` `32 bit integer` (us) | 13400.4 | +0.6% | 6097.0* |
| `kinds` `float multiply-add` (us) | 16033.7 | -0.1% | 10114.4 |
| `kinds` `independent loads` (us) | 51509.8 | 0.0% | 51460.6 |
| `kinds` `divergent branches` (us) | 13682.9 | +1.2% | 8097.6 |
| `kinds` `lighting math` (us) | **17793.8** | **+10.5%** | 13205.9 |
| `kinds` `branch with some math` (us) | 18475.1 | -2.5% | 16200.6 |
| `kinds` `math on both sides` (us) | 15601.6 | -4.7% | 28396.9 |

\* `vsys` `32 bit integer` at 680 MHz (one 401 MHz round was 10334.1 us).

## Game Benchmarks

Controlled Thor runs (`0.3.0.7-core.1.7`, `DM_LSFG=0`, `DM_VK_GIDENT=0`,
`DM_VK_RAWLOAD=1`, `DM_VK_PSO_PREP=0`):

- **`turnip-reg-v4` (`20261231-154003-2711615-turnip-reg-v4`):**
  - MK8D: 59.8 fps, GPU 5.8/6.2 ms, rec 1.5 ms, cpu 1.3 ms, 176 draws (n=16)
  - SMO: 59.8 fps, GPU 7.7/7.8 ms, rec 2.8 ms, cpu 2.7 ms, 283 draws (n=16; 1
    known `[RED]` primitive restart line)
  - Z-A: 29.9 fps, GPU 5.9/5.9 ms, rec 1.6 ms, cpu 1.6 ms, 115 draws (n=15)
  - Zero hangs, zero crashes, zero pool-out events.
- **Ocarina of Time (`turnip-voot1` `20261231-154001-2711498-turnip-voot1`,
  `turnip-voot2` `20261231-154005-2711755-turnip-voot2`, 680/680 MHz):**

| Run | `>= 1500` dr (`n`, `fps`, `gpu50/90`, `rec`, `draws`) | `1700-1900` dr (`gpu50` / `fps`) | `2100-2250` dr (`gpu50` / `fps`) | `>= 2500` dr (`gpu50` / `fps`) |
| --- | --- | :---: | :---: | :---: |
| `voot1` (`r1_v4`) | 11, 26.8, 34.9/36.1 ms, 17.2 ms, 2190 | 34.10 ms / 27.0 (n=4) | 34.90 ms / 26.7 (n=5) | - |
| `voot2` (`r2_v4`) | 11, 26.4, 35.4/36.6 ms, 21.2 ms, 2209 | 34.10 ms / 27.0 (n=3) | 35.40 ms / 26.4 (n=4) | 41.10 ms / 23.3 (n=3) |

Zero GPU hangs, zero crashes, zero `window 0x0` bounces. All `voot2` screenshots
(`r2_v4`, 50s and 85s) were clean.

## Correctness

- **`groups_check` (`turnip-vlab`, 1 round):** `groups_8_8_1` 81/81,
  `sub_16_1_1` 18/81, `sub_32_1_1` 18/81, `sub_64_1_1` 18/81
- **`ubwc_probe` (`turnip-vlab`, 1 round, exit 1):** **9 ok / 5 BAD / 145 nc**
  (`listed` 9/5/39, `any format` 0/0/53, `view later` 0/0/53). Exact wrong-texel
  counts out of 921,600 texels:
  - `R32_SFLOAT` as `R32_UINT`: 85,248 wrong
  - `R16G16_SFLOAT` as `R16G16_UINT`: 79,232 wrong
  - `R16G16B16A16_SFLOAT` as `R16G16B16A16_UINT`: 626,688 wrong
  - `R16_SFLOAT` as `R16_UINT`: 85,248 wrong
  - `R32G32_SFLOAT` as `R32G32_UINT`: 79,232 wrong
- **Conformance (`turnip-reg-v4`):** 18/18 PASS (`mem.leak_10k`
  `placed_delta=0 B`)
- **Khronos CTS:** No standalone CTS run exists for `v4.zip`.

## Tester Runs (Different Scenes and Settings)

Scenes, locations, clocks, and settings differ from the controlled Thor series
above. Tester logs below used the `Peanuts-Turnip-a8xx-gen8-27.0.0-pn4-a845-test1`
test package where known.

| Log Basename | Source | Device / GPU | Game | Dur (min / win) | Med FPS | GPU p50 | Notes |
| --- | --- | --- | --- | --- | ---: | ---: | --- |
| `01007EF00011E000-20261229-220928.log` | Raw | Adreno 845 (model not in log; 360.89 Hz panel) | BotW | 1.58 / 19 | 30.2 | 9.2 ms | `peanuts-native-0.2.3`, FG=on, `DM_VK_NDSR=3`, `GPU MHz not readable`, 0 devlost/fatal, 71 `[RED]` (64 missing shader + 7 SSBO 1536 B), 1 acquire stall 341.9 ms |
| `01008F6008C5E000-20261229-170941.log` | Summary-only (`inv.json`, raw log not available) | AYN Thor / Adreno 740 | Pokemon Violet | 8.92 / 107 | 29.7 | 22.9 ms | App `0.3.0.7-core.1.7`; FG/stalls/errors not available without raw log |
| `01007EF00011E000-20261229-225213.log` | Summary-only (`inv.json`, raw log not available) | Xiaomi `2609BPN61G` / Adreno 845 | BotW | 6.58 / 79 | 45.6 | 9.3 ms | App `0.3.0.7-core.1.7`; FG/stalls/errors not available without raw log |

In the raw Adreno 845 BotW log (`220928`), `2500-9999` draws (n=14) had median
31.6 fps (range 29.1-59.3), GPU 9.4/10.7 ms, rec/cpu 14.75/12.50 ms.

## Known Weaknesses and Regressions

- **Measured bug (fixed in `pn6`):** `ubwc_probe` fails 5/159 cases (exit 1)
  due to float-as-int UBWC views from `!47708`.
- **Measured regression (cause unproven):** `kinds | lighting math` jumped +10.5%
  (16102.9 -> 17793.8 us) at `pn4`. Candidate patches are
  `50-mesa-backports/0016-mr47680-sched-false-deps.patch`, `0017`, and `0019`,
  but ISA disassembly is needed to prove which patch caused it.
- **Measured:** `100 draws of 8000 triangles, depth only` (3871.6 us) remains
  1.73x slower than Qualcomm `vsys` (2238.8 us).
- **Measured:** Subgroup scans fail 63/81 dispatches in `sub_{16,32,64}_1_1`
  (fixed in `pn8`).
- **Measured:** Only `.text` grew +17.8 KB from the `armv8-a` switch; `record`
  `draw` rose +43 insns/call (+172k/frame).
