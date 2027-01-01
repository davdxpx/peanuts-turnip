# Patches

What `peanuts-turnip` changes on top of the pinned Mesa commit
`37685b9c3e315ed372fd2415a8270c52450d0c0a`, why, and what I left out. The order
is the one in `patches/series/*.series`; `patches/registry.json` has the
machine-readable list. Each patch file names its author and source.

## Active in T14 (`pn14`)

### `00-android-kgsl/`

| Patch | What it does |
| --- | --- |
| `0001-kgsl-power-constraint` | Lets Peanuts Native raise GPU clocks without root (`DM_VK_GPU_FLOOR`) |
| `0002-kgsl-zero-submit-present` | Presents without an empty queue submission |
| `0003-kgsl-host-ptr-import` | `VK_EXT_external_memory_host` over KGSL user memory |
| `0004-android-gralloc-ubwc-guard` | Checks the number of file descriptors of a buffer handle |
| `0005-kgsl-syncobj-merge-fastpath` | No temporary sync object when a submit waits for zero or one semaphore |
| `0006-kgsl-context-only-pwr-constraint` | `TU_PWR_CONSTRAINT_MODE`, default `2`: power constraint on the context only |
| `0007-kgsl-retired-ts-cache-and-atomic-wait` | Remembers the last retired GPU timestamp and skips needless ioctls |
| `0008-kgsl-lmkd-heap-headroom` | Reads `MemAvailable` at most every 100 ms and keeps `TU_LMKD_HEADROOM_PCT` (default `12`) free |
| `0009-mr44464-snapalloc-ubwc` | Finds compressed buffers of newer Qualcomm gralloc versions |
| `0010-kgsl-host-ptr-accounting` | Makes the import work: right size, IO coherent, not part of the heap budget, stays mapped, same GPU and CPU address where the kernel allows it |
| `0011-64k-windows` | Starts every buffer at a 64 KiB window on 7xx and 8xx. Partly valid windows can read as zeros there |
| `0012-big-gpu-pages` | Aligns big buffers so the GPU can use big pages |
| `0013-ubwc-7` | Starts on kernels that report UBWC version 7 (Adreno 845 and 850 in Qualcomm's source) |
| `0014-kgsl-submit-fastpath` | Skips `kgsl_syncobj_merge()` when `wait_count == 0` and omits kernel timestamp syncpoints already retired in cache |
| `0015-kgsl-no-snapshot-context-recovery` | Sets `KGSL_CONTEXT_NO_SNAPSHOT` by default and adds opt-in `TU_CONTEXT_RECOVERY=1` with safe recovery probing before `vk_device_set_lost()` |
| `0016-single-gen-chip-pruning-cold-opt-zsr` | Adds `freedreno-tu-chips`, `freedreno-cold-opt`, and `freedreno-rmv` Meson options, splits `vk_physical_device_features` into a cold static lib, guards chip templates for `all`/`a6xx`/`a7xx`/`a8xx`, and adds a thread-safe opt-in `TU_ZSR` lazy-loader (4-arg `zsr_wrap_gipa` ABI) |

### `10-chip-support/`

| Patch | GPUs | What it does |
| --- | --- | --- |
| `0001-a7xx-br-only-rb-regs` | 7xx | Writes render backend registers only on the thread that owns them |
| `0002-a7xx-divergent-ubo-subvec4-ldc` | 7xx | Loads the whole vec4 for divergent partial UBO loads in fragment shaders (`TU_UBO_SUBVEC4_LDC=0` turns it off) |
| `0003-small-gmem-sysmem-default` | 810, 812, 829 | Sysmem rendering unless `TU_DEBUG=gmem` is set |
| `0004-a845-a850-support` | 845, 850 | Device entries and shader core workarounds |
| `0005-a8xx-lrz-reset` | 8xx | Turns LRZ off after the end of pass flush, which can hang otherwise |
| `0006-a8xx-bindless-invalidate` | 8xx | Uses the registers 8xx has for invalidating descriptors |
| `0007-a845-a850-draw-params` | 845, 850 | Base vertex, base instance and draw index from vertex shader registers, which these GPUs use instead of constants |
| `0008-a8xx-late-z` | 8xx | Late Z for stencil tested draws with discard and no depth write, which hung an Adreno 840 |

### `20-nvn-correctness/`

| Patch | What it does |
| --- | --- |
| `0001-oq-batch-wfi-and-copy` | With `TU_OQ_WFI=2`: one wait per render pass for occlusion query results, and one packet per query in copies |
| `0002-stale-draw-states` | Sends a dynamic state again after a pipeline that had it baked in |
| `0003-feedback-loop-every-pass` | A persistent feedback loop mask keeps later passes out of tile memory too |
| `0004-helper-lanes-shuffle` | Shuffles and dynamic lane reads in fragment shaders keep the lanes they read |
| `0005-a740-spill-wait` | Adreno 740: a wait between draws whose vertex shader spills registers and draws whose does not, which could hang the GPU |
| `0006-scan-loop-exit` | A subgroup scan as the last thing in a branch no longer leaves threads behind or leaves an empty reconvergence block for `mark_jp()` |

### `30-perf-cpu-mem/`

| Patch | What it does |
| --- | --- |
| `0001-compute-state-dedup` | Binding the same compute shader twice emits it once |
| `0003-cmd-cs-initial-sizing` | Command streams start at 64 KiB and 32 KiB |
| `0004-android-pgo-flush-helper` | Training builds only: writes the profile on Android |
| `0005-cache-uuid-env-keying` | Shader caches of different driver settings don't mix |
| `0006-autotune-hysteresis-and-throttle` | `TU_AUTOTUNE_STEADY_DIV` and `TU_AUTOTUNE_HYSTERESIS_PCT` |
| `0007-trim-oversized-cs` | Gives an oversized command stream buffer back after 16 small recordings |
| `0008-lrz-clear-before-draws` | A full depth clear before the first draw no longer costs the pass its LRZ |
| `0009-sparse-alias-barriers` | Barriers invalidate the shader cache for sparse aliasing only while aliased resources exist |
| `0010-lrz-stencil-no-depth-write` | A stencil tested draw without depth writes no longer ends LRZ writes for the pass |
| `0011-pipeline-cache-first` | Looks in the pipeline cache before it clones and hashes library shaders |
| `0012-autotune-dead-band` | A render pass changes between GMEM and sysmem for a clear win only |
| `0013-autotune-replay-cost` | Counts that GMEM reads every draw again in each bin (`TU_AUTOTUNE_REPLAY_K`, `0` turns it off) |
| `0014-cs-instrlen-roll` | Fewer register context rolls between dispatches |
| `0015-lost-device-sync` | No crash in sync objects after the GPU was lost |
| `0016-lazy-input-attachments` | Input attachment descriptors only for passes with a shader that reads them |
| `0017-draw-state-gate` | No draw state check for draws that change descriptors, vertex buffers or constants only |
| `0018-one-draw-state-packet` | Descriptor sets in the one draw state packet of a draw |
| `0019-direct-push-bind` | Push descriptors without the common entry point |
| `0020-clear-descriptors-once` | One clear per buffer descriptor instead of two |
| `0021-keep-push-memory` | Push descriptor memory stays over a command buffer reset |
| `0022-equal-no-depth-write` | A depth test with `EQUAL` writes nothing new, so early Z and LRZ writes stay on |
| `0023-lrz-side-effects` | A draw with side effects and no depth write turns LRZ off for itself only |
| `0024-ubwc-until-foreign-view` | Adreno 740: images that formats of any kind may view stay compressed until such a view is used |
| `0025-merge-small-workgroups` | Adreno 740: compute shaders with small workgroups run several of them as one (`FD_DEV_FEATURES=merge_small_workgroups=0` turns it off) |
| `0026-autotune-guards` | Guards preemption sample counts, duration underflows, `adaptive_average::get()` divide-by-zero, and null maps in the autotuner |
| `0027-serialized-retained-nir` | Keeps retained pipeline-library LTO NIR serialized and hashes cached blake3 or raw bytes so libraries deserialize only on cache misses |
| `0028-exact-safe-constlen` | Defers `safe_const_variant` compilation on complete pipelines until `ir3_trim_constlen()` selects stages |
| `0029-fast-gmem-config` | Hoists layout-independent GMEM setup out of the layout loop and adds an O(1) single-subpass fast path |
| `0030-vertex-input-format-lut` | Caches chip-independent `tu6_format_vtx()` lookups for standard `VkFormat` values (`< 256`) in a 1 KiB relaxed-atomic table |
| `0031-dyn-state-copy-fast-skip` | Register-caches `src->set`, exits early when empty, and guards `vk_dynamic_graphics_state_copy()` blocks with half-word masks |
| `0032-cs-cached-bo-fast-align` | Caches `cur_bo` and `cur_bo_map` in `tu_cs`, uses power-of-two alignment bitmasks, inlines sub-stream setup, and splits the cold reserve slow path |
| `0033-direct-push-desc-writer` | Adds direct `tu_CmdPushDescriptorSetKHR` with inline bind and hoists descriptor writer dispatch while keeping UBWC demotion checks |
| `0034-prebaked-init-hw` | Lazily pre-bakes the device-constant `tu_init_hw()` PM4 prefix once per device and replays it via `memcpy()` |
| `0035-dynamic-tiling-cache` | Initializes dynamic framebuffer tiling only for the active `gmem_layout` with a 5.1 KiB thread-local cache |
| `0036-vs-params-pipeline-switch` | Skips redundant VFD-only `TU_DRAW_STATE_VS_PARAMS` emission across pipeline switches when offsets match |
| `0037-cpu-hotpath-elision` | Elides unchanged vertex buffer binds, empty optional stage draw states, inactive `tu6_const_size()` stages, and OFF-to-OFF `fs_params` updates |
| `0038-smart-ccu-flush-elision` | Tracks `ccu_sysmem_dirty` and skips defensive CCU cleans at `tu_EndCommandBuffer()` on primary CBs without dirty sysmem CCU writes |
| `0039-autotune-fastpath-debounce` | Single `shared_lock` steady-state autotune fast-path, packed atomic CAS 2-vote debounce, 1-in-64 backoff, 1-in-1024 reap throttle, and inline batch reuse |
| `0040-depth-only-varying-strip` | Emits empty FS VPC state when the FS never runs and links complete non-XFB depth-only pipelines against a temporary `noop_fs` |
| `0041-early-z-without-lrz` | Allows `EARLY_Z_LATE_Z` without LRZ for depth-writing shaders with a safe declared depth direction |
| `0042-mutable-swap-tiling` | Preserves `TILE6_3` tiling for mutable format lists sharing the base channel swap and single-plane 8/64/128-bit mutables without a format list |
| `0043-depth-only-binning-vs-empty-fs` | Uses the binning vertex shader and an empty fragment shader for depth-only pipelines with no discard, alpha-to-coverage, depth/stencil/sample-mask export, or memory writes |
| `0044-lrz-midpass-rearm-and-rmv-guard` | Re-arms LRZ on safe full-extent primary non-multiview mid-pass depth clears and guards RMV hooks behind `TU_DISABLE_RMV` |
| `0045-ubwc-bgra8-2bpp-demotion` | Enables UBWC demotion on listed BGRA8 and 2-bpp formats on A740 without `MUTABLEEN` while keeping `r8g8_r16` excluded |
| `0046-autotune-ccu-overdraw-and-replay` | Accounts for CCU cache hits during repeated overdraw and keeps `total_draw_call_bandwidth` scoped to the non-area fallback branch |
| `0047-hot-annotations-and-sysmem-rp` | Caches `tu_cs` `cur` pointer during emission, reduces sysmem render-pass PM4/CPU overhead, and preserves the upper 32 bits of `iova` in `tu7_emit_bindless_base_addresses` |
| `0048-cpu-record-hotpaths-inline-vfd-cs-alloc` | Inlines `VFD_INDEX_OFFSET` and `VFD_INSTANCE_START_OFFSET` on zero-offset `tu_CmdDrawIndexed`, inlines `tu_cs_alloc` fast-path, emits 1-set graphics descriptors directly, caches `ubwc_demotable` on `tu_image_view` with a monotonic device flag, and removes dead push/VB duplicates |

### `40-ir3-compiler/`

| Patch | What it does |
| --- | --- |
| `0001-ir3-fewer-registers-vs-cs` | Frees registers earlier once 32 are live. Never in fragment shaders |
| `0002-ir3-opt-max-iters-and-novs` | `IR3_OPT_MAX_ITERS`, `TU_NOVS_PREAMBLE` and the `--novs` build |
| `0003-no-unused-safe-const` | Skips a second compile of vertex shaders that never use it |
| `0004-2d-dispatch-tile-height` | 2D dispatches run in tiles that line up with compressed image blocks |
| `0005-nir-structural-skip` | Skips provably no-op deref, variable, CF, phi, and loop passes in `ir3_optimize_loop()` with identical NIR ops and ISA |
| `0006-ubo-loop-priority` | Promotes global-const and UBO ranges to constfile slots by loop and branch nesting tier |
| `0007-a7xx-fs-wave64-and-defer-alloc` | Selects wave64 for high-input fragment shaders on A7xx by default (opt-in on A8xx via `TU_FS_WAVE64=1`) with release/acquire atomics and adds `TU_DEFER_WAVE_ALLOC_DIS` |

### `50-mesa-backports/`

| Patch | Mesa | What it does |
| --- | --- | --- |
| `0001-fdl-64bit-slice-sizes` | merged | Sizes of very large images no longer overflow |
| `0002-reject-oversized-images` | merged | Fails cleanly on images over the advertised limit |
| `0003-reserve-heap-budget` | merged | Checks the memory budget before the allocation |
| `0004-reject-too-much-pvtmem` | merged | Fails shaders that need more private memory than there is |
| `0005-ubo-range-overflow` | merged | Overflow in the UBO range analysis |
| `0006-mr47634-ra-spill-overlap` | `!47634` | Wrong registers when vector sources and destinations overlap |
| `0007-mr47740-share-const-state` | `!47740` | A graphics pipeline takes 2728 instead of 11520 bytes |
| `0008-mr47572-pipeline-memory` | `!47572` | Returns unused pipeline memory, fixes reservations that were too small |
| `0009-mr47732-memory-type-order` | `!47732` | Memory types in the order the Vulkan spec wants |
| `0010-mr47185-faster-live-after` | `!47185` | Faster shader compiles |
| `0011-mr47665-spill-memory` | `!47665` | Less memory for large shaders while compiling |
| `0012-mr47417-lrz-subpass-attachments` | `!47417` | LRZ correctness, needed by the next one |
| `0013-mr47371-lrz-sparse-mrt` | `!47371` | Keeps LRZ writes with unused color attachment slots |
| `0014-mr47708-ubwc-classes` | `!47708` | More images with a format list keep compression. Without its float formats, see below |
| `0015-mr45752-a7xx-gen1-fixes` | `!45752` | Shader workarounds for Adreno 725 and 730 |
| `0016-mr47680-sched-false-deps` | `!47680` | Better instruction order around texture results |
| `0017-mr46556-early-preamble` | `!46556` | Keeps shader preambles early |
| `0018-mr47716-uniform-ssbo-ldib` | `!47716` | Read-only SSBO loads don't all go through the texture pipe |
| `0019-mr47224-mad32-addh` | `!47224` | Cheaper integer address math |
| `0020-mr47042-early-preamble-constlen` | `!47042` | No early preamble for vertex stages with more than 256 constants |
| `0021-mr42153-early-preamble-reset` | `!42153` | Early preambles start fresh in every render pass |
| `0022-mr47794-null-variants` | `!47794` | Shaders that fail to compile no longer crash the driver |
| `0023-mr47856-ubo-range-base` | `!47856` | Right ranges for uniform global loads |
| `0024-mr45698-load-bounds` | `!45698` | Right bounds for loads that are split |
| `0025-mr47855-opt-jump` | `!47855` | Faster compiles of shaders with many blocks |
| `0026-mr47689-a735-ubwc` | `!47689` | No stale compressed images on Adreno 735 and X1-45 |
| `0027-mr47656-a650-long-fs` | `!47656` | Avoids a hang after long fragment shaders on Adreno 650 |
| `0028-mr47166-mapper5-ubwc` | `!47166` | Compressed buffers of newer Qualcomm gralloc versions |
| `0029-mr46065-nir-tables` | `!46065` | About 0.7 MiB less in the library |
| `0030-mr46706-tied-dst` | `!46706` | Right registers for reused atomic operands |
| `0031-mr47454-sparse-images` | `!47454` | Sparse 2D images before Adreno 750 |
| `0032-mr47819-null-set-layout` | `!47819` | Skips NULL set layouts in `tu_set_descriptor_buffer_offsets()` |
| `0033-mr47886-weak-device-cache` | `!47886` | Uses weak references for the implicit device pipeline cache |
| `0034-mr47741-kgsl-32bit-ib` | `!47741` | Keeps executable command streams below 4 GiB and fixes two sparse BO leaks |
| `0035-mr47854-liveness-bitsets` | `!47854` | Contiguous interleaved liveness bitsets and fast-path sorted `qsort()` skip |

Open merge requests can still change. I read their review threads before taking
them and drop a patch from here once Mesa has it.

## Left out on purpose

- **Mesa commit `c5ef4bdfab`:** Peanuts Native rejects it on Adreno 7xx
  (`KnownDrivers.BAD`).
- **`TU_IR3_SCHED_LOWER_LIVE` for fragment shaders:** about three times the GPU
  time on an Adreno 650.
- **A fixed `enable_tp_ubwc_flag_hint` for Adreno 740:** breaks `V@0676`
  firmware such as the AYN Thor's. Peanuts Native picks the value.
- **Swapchain UBWC bit `0x10000000` on Adreno 8xx:** corruption or hangs.
- **SVE, SVE2, `-ffast-math`, `-fmerge-all-constants`.**
- **`!43714` (skip the sysmem resolve flush):** fails dynamic rendering tests
  with multiview in Mesa's CI.
- **The float formats of `!47708`:** it lets images stay compressed when a float
  format is read as an integer format of the same size. An Adreno 740 reads wrong
  texels then, up to 68% of them in `verify/gpu/ubwc_probe.c`. pn4 and pn5 had
  this error, pn6 has not. Since pn7 `0024-ubwc-until-foreign-view` keeps these
  images compressed until they are read that way.
- **`!37924` (`opt_absneg`):** wrong for signed zeros without its second part,
  and its author measured little gain after the last rebase.
- **A cap on `push_set.mapped_ptr`:** 32 push descriptors can't grow past a few
  KiB, so a 64 KiB cap never applies.
- **Copying dynamic state on every pipeline change** (the ARMSX2 version of the
  draw state fix): `0002-stale-draw-states` sends only the affected slots.
- **Waiving the context loss after a GPU hang** (6xx context recovery in other
  builds): Peanuts Native has to hear about a lost GPU.

## Candidates

- **Shader loops without the scalar ALU:** up to 2.2 times as fast in
  `verify/gpu/kinds.comp` on an Adreno 740, about as fast as the proprietary
  driver. Ocarina of Time gets 2 to 3% slower, so it stays out until I know which
  loops to change.
- **Shader loops with one branch per iteration:** faster in the same test, no
  difference in Ocarina of Time.
- **No varyings in depth only passes:** 1000 draws in
  `verify/gpu/draw_bench.c` take 0.73 instead of 1.36 ms on an Adreno 740. No
  difference in Ocarina of Time, so it stays out until a game gains from it.
- **`0025-merge-small-workgroups` on other Adreno 7xx:** `=1` turns it on. It
  needs a run of `verify/gpu/occupancy.comp` and `verify/gpu/groups_check.c` on
  such a phone first.
- **`!45973` (2-bit alpha on Adreno 8xx):** 500 lines that Mesa enables for DXVK
  only.
