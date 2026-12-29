# Patches and Ecosystem Findings

This document catalogs the active patch stack in `peanuts-turnip` alongside
verified Turnip driver issues and candidate upstream Mesa merge requests found
across the Android Adreno community.

## Active Patch Stack (`pn3`)

Patches are organized into ordered directories under `patches/`:

### `00-android-kgsl/`

- **`0001-kgsl-power-constraint.patch`** - Adds `KGSL_CONTEXT_PWR_CONSTRAINT`
  (with safe fallback when unsupported by the kernel) in
  `kgsl_submitqueue_new()` so Peanuts Native's `DM_VK_GPU_FLOOR`
  (`KGSL_PROP_PWR_CONSTRAINT`) raises GPU clocks natively without root.
- **`0002-kgsl-zero-submit-present.patch`** - Avoids issuing an empty queue
  submission solely for swapchain present, cutting submit latency and KGSL
  ioctl overhead.
- **`0003-kgsl-host-ptr-import.patch`** - Implements
  `VK_EXT_external_memory_host` over Android KGSL so Peanuts Native can use
  `DM_VK_GIDENT` and `DM_VK_RAWLOAD=2` without extra staging copies.
- **`0004-android-gralloc-ubwc-guard.patch`** - Guards Android gralloc UBWC
  detection without relying solely on the legacy `gmsm` header that newer
  Qualcomm gralloc implementations no longer write, and avoids setting the
  broken A8xx swapchain UBWC bit `0x10000000`.
- **`0005-kgsl-syncobj-merge-fastpath.patch`** - Adds a 0/1-wait fast-path in
  `kgsl_syncobj_merge()` to avoid temporary syncobj allocation on
  single-semaphore submits.
- **`0006-kgsl-context-only-pwr-constraint.patch`** - Adds
  `TU_PWR_CONSTRAINT_MODE` (`0`=off, `1`=context+per-submit,
  `2`=context-only default) and tracks `kgsl_pwr_constraint` on
  `struct tu_queue` so fallback contexts never submit with
  `KGSL_CMDBATCH_PWR_CONSTRAINT`.
- **`0007-kgsl-retired-ts-cache-and-atomic-wait.patch`** - Adds a lock-free
  monotonic `kgsl_retired_ts[64]` cache (skipping redundant
  `READTIMESTAMP_CTXTID` / `WAITTIMESTAMP_CTXTID` ioctls on hit) and makes
  `kgsl_syncobj::state` accesses atomic across wait, merge, and foreach.
- **`0008-kgsl-lmkd-heap-headroom.patch`** - Caches `/proc/meminfo`
  `MemAvailable` for 100 ms with lock-free atomics and replaces the hardcoded
  `0.9f` factor with `TU_LMKD_HEADROOM_PCT` (default `12`, clamped `0..50`).

### `10-chip-support/`

- **`0001-a7xx-br-only-rb-regs.patch`** - A7xx BR-only RB register handling
  (derived from Ocarina Native `ocn-0004` design).
- **`0002-a7xx-divergent-ubo-subvec4-ldc.patch`** - Widens indirect sub-vec4
  fragment-shader UBO loads to vec4 `ldc.offset0.4` on Adreno 7xx (controlled
  by `TU_UBO_SUBVEC4_LDC`) to prevent 8-row staircase corruption.
- **`0003-small-gmem-sysmem-default.patch`** - Sets `disable_gmem` / `sysmem`
  defaults on compact-GMEM parts (`A710`, `A720`, `A722`, `A810`, `A812`,
  `A829`) to prevent GMEM flicker and tile-binning stalls.

### `20-nvn-correctness/`

- **`0001-oq-batch-wfi-and-copy.patch`** - Batches occlusion-query waits and
  copies adjacent query slots in a single block, backing
  `supportsQueryWaitSkip: true` in `meta.json`.

### `30-perf-cpu-mem/`

- **`0001-compute-state-dedup.patch`** - Eliminates redundant compute state
  emission across consecutive dispatches.
- **`0002-pcache-and-memory-trims.patch`** - Trims pipeline cache and host
  memory overhead across long game sessions.
- **`0003-cmd-cs-initial-sizing.patch`** - Sizes initial command streams
  conservatively (`cmd->cs` / `draw_cs` to 64 KiB, `sub_cs` to 32 KiB) to
  reduce cold-start BO reallocations without inflating tiny streams.
- **`0004-android-pgo-flush-helper.patch`** - Guarded by
  `#ifdef PEANUTS_TURNIP_PGO_GEN`: adds a `noinline` `tu_pgo_maybe_flush()`
  helper wrapping `QueuePresentKHR`, `QueueSignalReleaseImageANDROID` (Android
  swapchain path), and `tu_DestroyDevice()` (skipping zero-present probe
  devices such as readiness checks). Truncates the profile output before
  repeat flushes so repeated snapshots do not double-count or append. Paired
  in `build/build.py` (`pgo_mode == "gen"` only) with a standalone non-LTO
  `-Wl,--wrap=__llvm_write_binary_ids` stub returning `0`, working around the
  LLVM 19 `p_offset` vs `p_vaddr` crash after `patchelf --set-soname` shifts
  `PT_NOTE` into a trailing `PT_LOAD`.
- **`0005-cache-uuid-env-keying.patch`** - Mixes `FD_DEV_FEATURES`,
  `TU_UBO_SUBVEC4_LDC`, `TU_NOVS_PREAMBLE`, and `TU_PWR_CONSTRAINT_MODE` into
  `tu_device_get_cache_uuid()` via BLAKE3 so env changes invalidate stale
  pipeline caches automatically.
- **`0006-autotune-hysteresis-and-throttle.patch`** - Adds
  `TU_AUTOTUNE_STEADY_DIV` (default `8`) and `TU_AUTOTUNE_HYSTERESIS_PCT`
  (default `5`) deadband throttling to `PROFILED` and `BANDWIDTH` modes, plus
  atomic `locked` and `samples_seen` counters.

### `40-ir3-compiler/`

- **`0001-ir3-fewer-registers-vs-cs.patch`** - Orders vertex and compute
  shaders with more than 8 live registers to free registers earlier without
  touching fragment-stage scheduling.
- **`0002-ir3-opt-max-iters-and-novs.patch`** - Exposes tunable
  `IR3_OPT_MAX_ITERS` and optional `--novs` (`-DPEANUTS_TURNIP_NOVS=1`) which
  sets the default of `TU_NOVS_PREAMBLE` to `true` (still overridable at
  runtime via `TU_NOVS_PREAMBLE=0` or `1`) to skip uniform-math preambles on
  vertex shaders when desired.

## Intentionally Excluded Changes

I explicitly prohibit the following changes in `peanuts-turnip`:

- **Mesa commit `c5ef4bdfab`:** Blacklisted by Peanuts Native
  `KnownDrivers.BAD` on Adreno 7xx.
- **Fragment-stage `TU_IR3_SCHED_LOWER_LIVE`:** Caused a ~3x GPU busy
  regression on Adreno 650 in A/B testing (`Alliance-Sky/turnip-peanuts-native`
  `P1-Fix`).
- **Hardcoded A740 `enable_tp_ubwc_flag_hint`:** Breaks `V@0676` firmware
  devices such as the AYN Thor Max (corruption and second-screen flicker).
  Peanuts Native's `vka_driver.c` auto-detects `V@ >= 700` -> `1`,
  `V@ < 700` -> `0`.
- **Adreno 8xx swapchain UBWC bit `0x10000000`:** Causes display corruption or
  presentation hangs on Gen8 stacks.
- **SVE / SVE2 compiler flags on `a8xx-gen8`:** Rejected by `build.py`.
- **`-ffast-math` and `-fmerge-all-constants`:** Strict IEEE FP is required
  for exact Switch/Vulkan rendering.

## Ecosystem Research: Known Problems and Next-Wave Patch Candidates

From reviewing `quickfid/Drivers` (GPL-3.0), `MrPurple666/purple-turnip`,
`K11MCH1/AdrenoToolsDrivers`, `Weab-chan/freedreno_turnip-CI`,
`whitebelyash/AdrenoToolsDrivers`, `Alliance-Sky/turnip-peanuts-native`, and
`Royal-Leiru/evenwake`, the following concrete fixes are strong candidates for
future patch waves (each must be verified against our pinned Mesa commit
`37685b9c3e315ed372fd2415a8270c52450d0c0a` and device-tested before landing):

### KGSL, Sync, and Memory Stability

1. **Context-only `KGSL_CONTEXT_PWR_CONSTRAINT` mode (`TU_A730_PWR_CONSTRAINT=2`):**
   Keep the context flag enabled while dropping redundant per-submit
   `KGSL_CMDBATCH_PWR_CONSTRAINT` flags on every submit (saves ~55 redundant
   flag applications per frame in `quickfid/Drivers`).
2. **Lock-free retired GPU timestamp cache + atomic `kgsl_syncobj_wait`:**
   Use `std::atomic<uint64_t>[32]` with CAS invalidation on context
   create/destroy and remove non-atomic `s->state = SIGNALED` writes in
   `kgsl_syncobj_wait()`.
3. **0/1-wait fast-path in `kgsl_syncobj_merge()`:** Avoid temporary syncobj
   allocation on single-semaphore submits.
4. **Release oversized CS BOs on reset (`ARMSX2 Turnip`):** Free kept BOs when
   much larger than the recorded command stream to prevent steady RAM growth
   on recycled command buffers.
5. **Targeted command-stream initial sizing:** Size `cmd->cs` (IB1) and
   `draw_cs` to 64 KiB and `sub_cs` to 32 KiB without inflating tiny streams
   so cold-start BO reallocs drop without thrashing.
6. **Heap budget reservation and Android LMKD headroom:** Backport upstream
   Mesa `6bdce2d3` (reserve Vulkan heap budget before BO allocation), cache
   `/proc/meminfo` `MemAvailable` reads for 100 ms, and keep 1/8 of RAM out of
   the Vulkan heap budget so Android LMKD does not kill long game sessions.
7. **Serialize retained LTO NIR in pipeline libraries:** Avoids exhausting
   Android `vm.max_map_count` during heavy pipeline pre-warm.
8. **Shader cache UUID keying:** Include `FD_DEV_FEATURES` and
   `TU_UBO_SUBVEC4_LDC` in `tu_device_get_cache_uuid()` so toggling env vars
   takes effect without manually wiping the shader cache.
9. **`IMapper5` (`AIMapper`) stable-C gralloc backend:** Supports newer
   Android devices that move past legacy `gralloc` metadata.
10. **Dynamic Rendering Local Read fix:** In
    `vkCmdSetRenderingInputAttachmentIndicesKHR`, eagerly emit input
    attachments and clear `input_attachments_pending` for secondary command
    buffer correctness.
11. **64 KiB cap on `push_set.mapped_ptr` reuse + TLS `kgsl_submit_reset()`:**
    Prevents unbounded per-slot memory retention across multi-hour runs.

### Adreno 7xx (Gen1 / Gen2) & Upstream Mesa MRs

- **MR `!45752` (A7xx gen1 IR3 workarounds):** FS-only descriptor prefetch,
  `QCTDD07073560` early-preamble branch guard, no GPR reuse in `alias.tex`
  groups.
- **MR `!47740` (shared shader constant state):** Shrinks
  `tu_graphics_pipeline` from 11520 B to 2728 B (~4.2x smaller).
- **MR `!47572` (pipeline GPU memory suballocator pool):** Reduces wasted GPU
  allocations and trimming churn.
- **MR `!47732` (memory type ordering):** Orders cached non-coherent before
  cached-coherent per Vulkan spec.
- **MR `!43714` (skip sysmem resolve flush):** Skips redundant GPU cache flush
  at the end of dynamic-rendering sysmem passes without resolves.
- **MR `!47371` (LRZ on sparse MRT):** Preserves hardware LRZ depth culling on
  sparse MRT render passes.
- **MR `!47479` (`sparseResidencyImage2D` on A725/A730v3):** Avoids requiring
  `ubwc_all_formats_compatible`.
- **MR `!47708` (UBWC compatibility classes):** Adds missing
  `B8G8R8A8_INT` on A730/gen1 and float/packed classes on A7xx gen2+.
- **MR `!47634` (RA spill partial overlap) and MR `!46706` (`ir3_merge_regs`
  tied dst/src offset):** Prevents shader corruption and RA assertions on
  complex SSBO/image atomics.
- **MR `!37924` (hardened `ir3_opt_absneg`):** Must include `SAT` / `repeat` /
  multi-use guards, `FABS -> FNEG` ordering fix, and `ir3_valid_flags()`.
- **MR `!47224` (`mad32.u16`):** Folds `umul_16x16` into `umad_16x16_ir3`.
- **MR `!47680` (false deps in `ir3_sched`), MR `!47716` (uniform RO SSBO via
  `ldib`), MR `!47185` (binary search in `ir3_def_live_after`), MR `!47665`
  (packed spill next-use), MR `!46556` (keep `early_preamble`).**
- **Wave128 heuristic sync:** Keep `ir3_wave128_preamble` synchronized with
  Wave64 heuristics for small compute workgroups.
- **UE5 / vkd3d-proton fixes (K11MCH1):** Keep 32-bit wrap of SSBO byte
  offsets in `nir_lower_explicit_io` and flush pending cache invalidates before
  suspended dynamic render-pass chains.
- **GMEM autotuner hysteresis (`quickfid/Drivers`):** 15% GMEM/SYSMEM
  hysteresis, bandwidth multiplier `11 -> 10`, small-RP threshold `5 -> 3`,
  1-in-8 steady-state sampling throttle to cut `ZPASS_DONE` stalls.

### Adreno 8xx (Gen8) Bring-Up Fixes

- **LRZ end-of-pass control reset (`patches/lrz/0001`):** Prevents GPU hangs on
  large fast-cleared LRZ buffers on A8xx.
- **A8xx preamble and blend state tuning (Vauzi-17):** `RB_RESOLVE_CR_CNTL=1`,
  VS/PS SP hysteresis, and `GRAS_LRZ_COLOR_COMP_MASK` from per-MRT write masks.
- **MR `!45973` (A2B10G10R10 alpha precision):** Rescales 2-bit alpha sampled
  as thirds under KGSL on A8xx.
- **Mesa issue `#17166` (Artem Peshkov):** Split long indexed triangle-list
  draws into 6144-index chunks on A830/A831 for titles that otherwise hang.
- **A845/A850 microcode quirks (`quickfid/Drivers`, The412Banner, misakayuuki):**
  Disable cat4 repeat (fixes grayscale 2D output), 16-bit dst for
  `getsize`/`getinfo`/`getlod`, 6 delay slots for `mova` and `dp2acc`/`dp4acc`,
  linear compute subgroup dispatch for ballots/elect/shuffles, single-sample
  `interpolateAtSample` center fast path, and hardware draw-param input
  registers (`0xa00a`, `VFD_CNTL_6`).
- **A8xx PGO note:** Keep PGO separate per architecture generation; do not
  reuse an A7xx `.profdata` file for `a8xx-gen8`.

### PGO Flush CFG Preservation

When instrumenting Android builds (`--pgo-mode gen`), put the profile flush
call inside a `noinline` helper so `kgsl_queue_submit` keeps an identical CFG
hash between `gen` and `use` builds (avoiding silent profile mismatch drops).
