# Peanuts Turnip Engineering Brainstorming and Prioritized Roadmap

## 1. Purpose and Baseline

This document captures the root-cause analysis, hardware and disassembly evidence, hard-lock checks, and prioritized engineering roadmap to close every verified performance, UBWC, binary size, frame-pacing, and feature gap between `Peanuts-T13` (`p13`, `a7xx-pgo` on pinned Mesa `37685b9c3e`) and competing Adreno Vulkan drivers (`TurnipZ v0.6.0` / `tz060`, `Turnip-A730-v1.1.17` / `qf1117`, Alliance Turnip, and Qualcomm `V@0676`).

All baseline measurements on AYN Thor (QCS8550, Adreno 740 @ 680 MHz, Android API 33, `dev.peanuts.android.test` only) come from `docs/validation/pn13.md` and staged head-to-head runs:

| Metric | `p13` (`a7xx-pgo`) | Rival Reference | Gap to Close |
| --- | ---: | ---: | --- |
| `draw_bench` `100x8000 depth only` | 3,587.7 us | `tz060`: 1,910.6 us | -1,677.1 us (must keep `1000x200 depth only` lead at 734.6 us vs 1,420.9 us) |
| `draw_bench` `20 full screen layers` | 4,984.8 us | `tz060`: 3,190.8 us | -1,794.0 us |
| `draw_bench` `20 full screen layers, blended` | 4,956.9 us | `tz060`: 3,227.3 us | -1,729.6 us |
| `record_bench` whole-frame CPU | 2,274.8 us / 11.63M insns | `qf1117`: 1,834.4 us / 9.73M insns | -440.4 us / -1.90M insns (targets: `render pass` 454.2 vs 233.5 us, `draw` 657.1 vs 478.2 us) |
| `record_bench` (`draw_bench` `200 passes of 1 draw`) | 642.3 us | `qf1117`: 564.9 us | -77.4 us (without `!43714` multiview bug) |
| MK8D GPU p50/p90 | 9.8 / 10.0 ms | `tz060`: 9.4 / 9.6 ms | -0.4 / -0.4 ms |
| Pokemon Legends: Z-A GPU p50/p90 | 6.1 / 6.1 ms | `tz060`: 5.7 / 5.7 ms | -0.4 / -0.4 ms |
| Super Mario Odyssey GPU p50/p90 | 7.7 / 7.8 ms | `tz060`: 7.5 / 7.6 ms | -0.2 / -0.2 ms |
| Ocarina of Time 1790-draw scene | 32.85 ms | `tz060`: 32.8 ms | -0.05 ms (preserve warm/encoder/cold leads) |
| `ubwc_probe` compressed pairs (`ok / BAD / nc`) | 129 / 0 / 30 | Target: >= 140 / 0 | +11+ `ok` pairs with 0 BAD texels |
| ELF `.text` size (`a7xx-pgo`) | 5,070,168 B | `tz060`: 4,510,108 B | -560,060 B (target `<= 4,510,108 B`) |
| Adreno 840 real-world pacing | Good GPU ms / power | Alliance Turnip | Close 1% low gap via `submit_mutex` scope and CPU slimming (pending physical A840 verification; `"should improve"`) |

Metrics where `p13` already leads (`1000x200 depth only` 734.6 us, `target_bench` 0.210 / 0.455 ms/pass, `kinds.comp` 11/12 kernels, `200 passes + clear`, OoT warm/encoder/cold, and A840 GPU/power) must not regress beyond noise margin.

---

## 2. Hard Driver Locks and Clean-Room Rules

Every proposed optimization must pass these non-negotiable gates before code or patches are accepted:

1. **Blacklisted Mesa commit:** Never use or include `c5ef4bdfab` (blacklisted in `config/mesa.lock.json` and Peanuts Native `KnownDrivers.BAD` on Adreno 7xx).
2. **Fragment scheduler lock:** Never enable `TU_IR3_SCHED_LOWER_LIVE` for fragment shaders (proven 3x GPU regression on Adreno 650).
3. **Adreno 740 UBWC flag hint:** Never hardcode `enable_tp_ubwc_flag_hint=1` on A740 (`V@0676` firmware corruption on Thor; Peanuts Native selects it dynamically).
4. **Adreno 8xx swapchain UBWC:** Never set swapchain UBWC bit `0x10000000` on A8xx (corruption and hangs).
5. **Forbidden compiler flags:** Never pass `-ffast-math`, `-fmerge-all-constants`, `-msve`, `-msve2`, `+sve`, or `+sve2` (`verify/contract_check.py` enforces `-march` safety).
6. **Timer invariant:** Keep `timestampPeriod` at ~52.08 ns (19.2 MHz Qualcomm timer).
7. **Quality invariant:** Never trade away mipmap blending or anisotropic filtering to gain benchmark numbers (verify `lod_probe` passes on every candidate).
8. **Licensing and clean-room boundary:** Keep `GPL-3.0-only` on `peanuts-turnip` packages (`GPL-3.0-or-later` ZSR components are GPL-3.0 compatible). Never copy decompiled closed-source code; derive fixes from hardware RD-dumps, public Adreno/Vulkan principles, and GPL-compatible open sources (`TurnipZ-0.6.0-ZSR-source`, `quickfid/Drivers`, Mesa MRs).
9. **Device and testing safety:** On Thor (`7f4b4626`), touch `dev.peanuts.android.test` only via `devenv/thor/q.sh`, never `dev.nxnative.android.peanuts` or `dev.nxnative.android.evenwake`.

---

## 3. Root-Cause Brainstorming by Area

### 3.1 GPU and Shader Gaps (`p13` vs `tz060`)

#### A. Depth-Only VS/FS Execution When `colorWriteMask=0` (`100x8000 depth only`: 3,587.7 vs 1,910.6 us)
- **Evidence:** In `verify/gpu/draw_bench.c`, depth-only pipelines attach both `verify/gpu/mesh.vert` (115 instructions, 12 full registers, 5 `cat4` SFU ops `rsq` + 4x `sin`, 5 outputs) and `verify/gpu/mesh.frag` (`colorWriteMask = 0`, `depthWriteEnable = 1`, `depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL`).
- **Root cause in `~/pt/a8`:**
  1. `0040-depth-only-varying-strip.patch` (`src/freedreno/vulkan/tu_shader.cc:4600`) only links against `noop_fs` when `!nir[MESA_SHADER_FRAGMENT]`. When an application attaches an FS with `colorWriteMask == 0` (no depth/stencil side effects and no alpha-to-coverage), `nir[MESA_SHADER_FRAGMENT]` is non-NULL, so `mesh.vert` is not stripped.
  2. `tu_pipeline_fs_never_runs()` (`src/freedreno/vulkan/tu_pipeline.cc:3406-3431`) correctly detects this case (`fs_never_runs == true`) and `tu_emit_program_state()` (`tu_pipeline.cc:2544-2545`) emits empty FS VPC state (`dev->empty_fs->variant`). However, `tu_emit_program_state()` (`tu_pipeline.cc:2426-2546`) still runs `tu_pipeline_set_linkage()` and `tu6_emit_program_config()` on the full `variants[MESA_SHADER_VERTEX]` and `variants[MESA_SHADER_FRAGMENT]`, and emits `prog->vs_state` (the full 115-instruction VS with 5 `cat4` ops) and `prog->fs_state` (the full `mesh.frag` including `SP_PS_INITIAL_TEX_LOAD_CNTL` texture prefetch) instead of the binning VS variant (`v->binning` / `prog->vs_binning_state`: 70 instructions, 0 `cat4`, 6 registers) and `dev->empty_fs`.
- **Proposed mechanisms:**
  1. **Emit-time state substitution when `fs_never_runs == true`:** In `tu_emit_program_state()`, when `fs_never_runs` holds and `variants[MESA_SHADER_VERTEX]->binning` is valid (no GS/tess/XFB, matching constlen/linkage constraints), substitute `variants[MESA_SHADER_VERTEX]` -> `variants[MESA_SHADER_VERTEX]->binning` (alongside `prog->vs_state = prog->vs_binning_state`) and `variants[MESA_SHADER_FRAGMENT]` -> `dev->empty_fs->variant` (with `prog->fs_state = dev->empty_fs->state`) **before** `tu_pipeline_set_linkage()` and `tu6_emit_program_config()` run so `constlen`, `HLSQ_xS_CNTL`, dynamic offsets, and `shared_consts` match (suppressing `SP_PS_INITIAL_TEX_LOAD_CNTL` and FS state emission), while preserving exact `gl_Position` invariance against later `VK_COMPARE_OP_EQUAL` passes (verified via `gfx.depth_equal`).
  2. **Link-time stripping for complete non-library depth-only pipelines:** When building a non-library complete graphics pipeline (`!is_library`) with `!serialized_nir_out` where `tu_pipeline_fs_never_runs` holds statically from `create_info` (all color write masks/enables static and zero, no alpha-to-coverage, no XFB) AND `nir[MESA_SHADER_FRAGMENT]->info` confirms no depth/stencil/sample-mask outputs, no discard/demote, and no `writes_memory`, link the last geometry stage against `noop_fs` as `0040` already does for `!nir[MESA_SHADER_FRAGMENT]` (while preserving `gl_Position` bit-exactness).
  3. **Attachment load/store when `colorWriteMask=0` + `loadOp=LOAD`:** Check whether `draw_bench` `100x8000 depth only` triggers unnecessary GMEM/SYSMEM color attachment tile loads/stores when `colorWriteMask=0` and `storeOp=STORE` or `loadOp=LOAD`.

#### B. Fragment Shader 64-Thread vs 128-Thread Wave Selection (`20 full screen layers` / `blended`: 4,984.8 / 4,956.9 vs 3,190.8 / 3,227.3 us)
- **Evidence:** `verify/gpu/mesh.frag` compiles to 26 instructions, 6 full registers, 0 half registers, `double_threadsize = 1` (128-thread FS wave), 4 vec4 32-bit varyings (`bary.f` x10), and `@tex(r0.z)`. In `src/freedreno/ir3/ir3.c:196-240`, `ir3_should_double_threadsize()` checks `regs_count * 2 <= compiler->reg_size_vec4 / 4` when `!uses_significant_16bit_alu(v)`. On A740 (`reg_size_vec4 = 48` or `64`), `6 * 2 = 12 <= 16`, so `mesh.frag` gets `double_threadsize = 1` (wave128).
- **Hardware mechanism on A7xx:** At wave128, 32-bit ALU operations execute at 2 cycles/wave, register-file footprint per wave doubles, local-memory/interpolator (`bary.f`) pressure doubles, and TP texture request queues contend with fewer active waves in flight. Switching high-varying / 32-bit-heavy FS shaders to wave64 (`double_threadsize = 0`) doubles wave-level latency hiding and avoids wave128 ALU/interpolator bottlenecks.
- **Proposed mechanisms:**
  1. **FS-only wave64 selector:** In `ir3_should_double_threadsize()` (strictly scoped to `v->type == MESA_SHADER_FRAGMENT` on `A7XX+`), prefer `false` (wave64) when `uses_significant_16bit_alu(v)` is false AND the shader exhibits high interpolator/TP/full-register pressure (benchmark sweep over vec4 varying count >= 4 vs >= 6, `bary.f` count, full-reg count, or texture ops, tunable via an env/debug option for ABBA testing). Keep `TU_IR3_SCHED_LOWER_LIVE` strictly OFF for FS.
  2. **`SP_PS_CNTL_1` and tile/GMEM tuning:** Audit `src/freedreno/vulkan/tu_shader.cc:2707-2714` (`defer_wave_alloc_dis = true`, `evict_buf_mode = 1`) and GMEM vs SYSMEM threshold on full-screen high-overdraw passes (`20 full screen layers`). Test `defer_wave_alloc_dis` and `evict_buf_mode` via controlled ABBA runs on Thor.

#### C. Real-Game GPU p50/p90 and Rival Clue Triage (`MK8D`, `Legends Z-A`, `SMO`, `OoT`)
- **Clock and draw count parity:** Thor logs confirm identical clocks (`401/680` MHz in MK8D/Z-A/SMO, `680/680` MHz in OoT) and identical draw counts between `p13` and `tz060`. The 0.2 to 0.4 ms gap in MK8D/Z-A/SMO comes from per-frame GPU execution efficiency and state/LRZ/FS behavior, NOT clock differences.
- **Baseline quality check on `tz060`:** `tz050` previously failed `verify/gpu/lod_probe.c` (dropped mip-level blending and anisotropic filtering). Before accepting any `tz060` numbers as an apples-to-apples reference, run `lod_probe` against `tz060.zip` on Thor to verify whether `tz060` cheats on texture filtering. Regardless, `peanuts-turnip` will never drop mip blend or anisotropy.
- **Investigations from rival rule areas (clean-room evaluation):**
  1. **Default `TU_OQ_WFI=2`:** `src/freedreno/vulkan/tu_device.cc:3192` defaults `TU_OQ_WFI` to `0` unless Peanuts Native sets `TU_OQ_WFI=2` via `supportsQueryWaitSkip`. Audit whether defaulting `TU_OQ_WFI=2` safely (with `TU_OQ_WFI=0` fallback) helps apps or games that do not pass the env var, while keeping `oqBatchWfi` contract semantics intact.
  2. **LRZ re-arm inside render pass (`tu_lrz_after_bv`, `tu_lrz_clear_before_draws`, `lrz_equal`):** Extend `0008-lrz-clear-before-draws.patch` (`tu_lrz.cc:1123`) and `tu_lrz.cc` to re-arm LRZ safely after a full-attachment depth clear mid-renderpass (`vkCmdClearAttachments` covering full renderArea after prior draws), and verify `tu_lrz_after_bv()` (`tu_lrz.cc:685`) ordering and `lrz_equal` behavior so games that clear depth mid-pass keep LRZ enabled.
  3. **Attachment phase tracking, empty CB/draw skip, and `GRAS`/`SP` state:** Audit no-op draws (0 instanceCount / 0 vertexCount / disabled rasterization without queries), attachment store/load tracking (`store_dont_care` / unused attachments), and `prechain draw cs` opportunities in `tu_cmd_buffer.cc`.

---

### 3.2 CPU Recording and Submit Overhead (`p13` vs `qf1117`)

#### A. PGO `.cold` Exile of SYSMEM and Hot Recording Paths (`record_bench`: 2,274.8 vs 1,834.4 us)
- **Disassembly evidence:** Because `turnip-a7xx.profdata` in `pn13` was recorded exclusively on 4 real games (where `tu_cmd_render<7>` ran 830k times in GMEM vs only 42k in SYSMEM), `-fsplit-machine-functions` exiled SYSMEM and synthetic hot paths to `.cold` (`0x50xxxx-0x58xxxx`):
  - `tu_cmd_render<7>` SYSMEM branch, `tu_CmdPushDescriptorSetKHR<7>`, `tu_emit_draw_state<7>`, `tu6_draw_common<7>`, `queue_submit`, and `kgsl_queue_submit` landed in `.cold`.
  - `tu_cs_reserve_space` was de-inlined (`~35 bl` calls in `tu_cmd_render<7>.cold`).
  - By contrast, `qf1117` inlines `tu6_draw_common<7>`, `tu_emit_draw_state<7>`, `tu6_emit_lrz<7>`, and `tu_emit_consts<7>` directly into `tu_CmdDrawIndexed<7>` (0 `bl`/`blr` calls), and inlines `tu_setup_dynamic_render_pass`, `tu_choose_gmem_layout`, `tu_lrz_begin_renderpass`, and `tu_emit_subpass_begin` into `tu_CmdBeginRendering<7>`.
- **Proposed mechanisms:**
  1. **Hot-path annotations and inlining:** Mark `tu_cmd_render_sysmem`, `tu_CmdDrawIndexed`, `tu_CmdBeginRendering`, `tu_CmdPushDescriptorSetKHR`, `tu6_draw_common`, `tu_emit_draw_state`, `tu6_emit_lrz`, `tu_emit_consts`, `queue_submit`, and `kgsl_queue_submit` with `[[gnu::hot]]` (and `ALWAYS_INLINE` on the small inner helpers inside `tu_CmdDrawIndexed` and `tu_CmdBeginRendering`) so LLVM never splits them into `.cold` regardless of PGO branch ratios.
  2. **Local `cur` pointer caching in `tu_cs`:** Because `meson-android-aarch64.ini.in` compiles with `-fno-strict-aliasing`, every `tu_cs_emit(cs, val)` (`src/freedreno/vulkan/tu_cs.h:436`) reloads `cs->cur`, increments it, and stores `cs->cur` back to memory before the next dword. Adding a local `uint32_t *cur` fast emitter (`tu_cs_emit_begin` / `tu_cs_emit_dword` / `tu_cs_emit_end` or `restrict`-qualified batch emitter) eliminates dependent load-add-store chains across `tu6_draw_common`, `tu_CmdDrawIndexed`, and `tu6_sysmem_render_begin/end`.
  3. **Expanded PGO training corpus:** Add `record_bench` and `draw_bench` workload traces to `turnip-a7xx.profdata` alongside the 4 real games so SYSMEM, push descriptors, and multi-pass recording paths receive representative counts.

#### B. `200 passes of 1 draw` Overhead (`p13`: 642.3 us vs `qf1117`: 564.9 us)
- **Root cause:** `qf1117` gains `-77.5 us` primarily by shipping Mesa `!43714`, which skips `tu6_emit_sysmem_resolves` unconditionally when no resolves exist, breaking dynamic-rendering multiview tests in Mesa CI.
- **Clean-room safe fixes (no `!43714` bug):**
  1. **Safe `tu6_emit_sysmem_resolves` guard:** Scan `subpass->resolve_attachments` inline in `tu_cmd_buffer.cc` and skip `tu6_emit_sysmem_resolves<CHIP>` (`tu_cmd_buffer.cc:3717`, `8435`) only when all slots are `VK_ATTACHMENT_UNUSED` AND `subpass->multiview_mask == 0`. When `subpass->multiview_mask != 0`, keep the full path so Mesa CTS multiview passes cleanly.
  2. **Trim `tu7_emit_concurrent_binning_sysmem` `CP_NOP` blocks (`tu_cmd_buffer.cc:3587, 3618`):** Shrink the `128`-dword and `64`-dword `tu_cs_patchable_start` reservations to exact tight worst-case bounds (halving command-stream padding per sysmem pass).
  3. **Deduplicate `CP_SKIP_IB2_ENABLE_GLOBAL(0)` (`tu_cmd_buffer.cc:3721`):** Remove redundant emission in `tu6_sysmem_render_end` when already emitted in `tu6_sysmem_render_begin` (`3680`) and not altered in between.
  4. **Guard all 4 `GRAS_QUALITY_BUFFER_*` writes (`tu_cmd_buffer.cc:7668-7679`):** Currently `LRZ_Q_CACHE_INVALIDATE` is guarded on `!cmd->prev_fsr_is_null`, but the 4 `GRAS_QUALITY_BUFFER_{INFO,DIMENSION,PITCH,BASE}` register writes above it run unconditionally on every subpass without FSR. Guard all 4 writes inside `if (!cmd->prev_fsr_is_null)`.
  5. **Skip `CP_EVENT_WRITE7` `CLEAR_RENDER_RESOURCE` (`tu_cmd_buffer.cc:3745-3752`):** Track an explicit `bool reslist_emitted` on `tu_cmd_state` set whenever `CP_RESOURCE_LIST` is emitted (`tu_lrz_sysmem_begin` / `tu_lrz_clear`), and skip `CLEAR_RENDER_RESOURCE` only when `renderpass_cb_disabled && !cmd->state.reslist_emitted` (never leaving `TU_ONCHIP_CB_RESLIST_OVERFLOW` armed).
  6. **Fast-skip `tu_ubwc_begin_attachments` (`tu_cmd_buffer.cc:6952`):** Only skip `tu_ubwc_sync(cmd)` when `!cmd->ubwc_writes.size` (or `!cmd->device->physical_device->info->props.ubwc_demotable`), and separately skip the attachment loops when the pass has no demotable attachments (never bypassing pending `ubwc_writes` flushes).
  7. **Optimize `kgsl_queue_submit` allocation:** Use a stack array or queue-owned reusable scratch buffer under `submit_mutex` instead of per-submit heap allocation.

---

### 3.3 UBWC Coverage Expansion (`ubwc_probe`: 129 ok -> >= 140 ok / 0 BAD)

- **Baseline:** `p13` achieves `129 ok / 0 BAD / 30 nc` (`0024-ubwc-until-foreign-view` + `0042-mutable-swap-tiling`).
- **Gap 1: `B8G8R8A8_UNORM` (14 `nc` cases: 12 cross-format + 2 `BGRA8_UINT` any/view_later):**
  - Currently `tu_image_is_demotable()` (`src/freedreno/vulkan/tu_image.cc:258`) rejects any base format whose linear swap is not `WZYX`, excluding `B8G8R8A8_UNORM` (`ZYXW`).
  - **Fix:** Allow 32-bit swapped formats (`util_format_get_blocksize(format) >= 4`, updating `tu_formats.cc`/`tu_formats.h` and `tu_image.cc`) in `tu_image_is_demotable()` with `is_mutable = true` (`MUTABLEEN = 1` in `fd6_view.cc`). Specify exact bidirectional swap rules (`BGRA8 -> RGBA8_UINT` and `RGBA8 -> BGRA8_UINT`) both while tiled-UBWC (`is_mutable = true`, `MUTABLEEN = 1`, canonical hardware order where `fd6_texture_swap(..., is_mutable=true)` returns `WZYX`, updating `iview->swapped` accurately) and after demotion (`tu_image_decompress`, preserving foreign-view swap tracking via `tu_image_view_swap` / `tu_desc_set_swap`), verified across all 6 `ubwc_probe` modes. Expected gain: **+14 `ok` -> 143 `ok / 0 BAD`**.
- **Gap 2: `R8G8_UNORM <-> R16_UINT` / `R16_UNORM` / `R16_SFLOAT` (16 `nc` cases):**
  - `fdl6_is_r8g8_layout()` (`src/freedreno/fdl/freedreno_layout.h:353-358`) already disables the special `R8G8` tiling layout when `layout->is_mutable` is true, unifying `16x4` block tiling with `R16_*`.
  - **Fix (staged and strictly Thor-verified for 0 BAD texels):** First allow `R8G8_UNORM <-> R16_*` `listed` pairs with `is_mutable = true` and `TILE6_3` (`+2 ok` -> `145 ok`), then test allowing 2-bpp (`blocksize >= 2`) in `tu_image_is_demotable()` (`+14..16 ok` -> `159 ok`). Keep `R16G16B16A16`, `R32G32`, and `R8` at `0 BAD` texels; if any 2-bpp pair shows `> 0 BAD` texels on Thor `ubwc_probe`, reject that pair and retain only verified `0 BAD` pairs.

---

### 3.4 Binary `.text` Size Reduction (`p13`: 5,070,168 B -> `<= 4,510,108 B`)

ELF section breakdown of staged drivers:

| Driver | File Size | `.text` | `.rodata` | `.eh_frame` |
| --- | ---: | ---: | ---: | ---: |
| `p13` (`a7xx-pgo`) | 9,109,297 B | 5,070,168 B | 2,210,052 B | 24,020 B |
| `qf1117` | 8,883,224 B | 4,855,592 B | 2,210,532 B | 230,100 B |
| `tz060` | 11,222,464 B | **4,510,108 B** | 3,148,220 B | 398,640 B |

To push `a7xx-pgo` `.text` well below `4,510,108 B` (targeting ~3.9-4.1 MB) without touching hot-path codegen:

1. **Single-generation `<CHIP>` template pruning (-450 to -505 KB `.text`):**
   - `src/freedreno/vulkan/meson.build:13` generates entrypoints for `<A6XX>`, `<A7XX>`, `<A8XX>`, and ~120 `TU_GENX(...)` / `FD_GENX(...)` definitions instantiate templates for all 3 generations in every binary.
   - Drive single-generation pruning via a Meson build option (`-Dfreedreno-tu-chips=all|a6xx|a7xx|a8xx` in `config/targets.json` `mesonExtraArgs`, keeping `universal` at `all`), guarding explicit `<A7XX>` calls (`tu_image.cc:435-436`, `tu_cmd_buffer.cc:7676`, `tu_query_pool.cc:2408`, `tu_lrz.cc`, `tu_clear_blit.cc`).
2. **`-Oz` on cold compiler and static-table Meson targets (-450 to -700 KB `.text`):**
   - Apply `-Oz` specifically to cold/compile-time-only static libraries (`libnir.a`, `libvtn.a`, `libfreedreno_ir3.a`, `libir3decode.a`, `libvulkan_util.a`, `libfreedreno_perfcntrs.a`, `vk_physical_device_features*`) while keeping `-O3` on `vulkan_freedreno` runtime/command/queue/WSI/KGSL files (and never using `-ffast-math` or `-fmerge-all-constants`). Zero runtime draw/submit hot-path penalty, plus lower instruction-cache pressure. Also apply this to `a8xx-gen8` to reduce SM8850 CPU L1i/thermal pressure.
3. **Disable unused build options (-20 to -120 KB `.text`):**
   - Set `-Dvulkan-beta=false` in `build/build.py` (verifying all 4 Khronos CTS suites pass with zero regressions) and exclude `tu_rmv.cc` / `layers/tu_rmv_layer.cc` on Android release builds via `#ifdef TU_ENABLE_RMV`. Retain `VK_KHR_ray_query` if `.text` is already comfortably under `4.51 MB` after items 1 and 2.

---

### 3.5 Clean-Room ZSR Integration, `KGSL_CONTEXT_NO_SNAPSHOT`, Dead-Context Recovery, and A840 1% Lows

1. **ZSR Temporal Upscaler (`TurnipZ-0.6.0-ZSR-source`, `GPL-3.0-or-later`):**
   - **Companion-library lazy-dlopen architecture:** Keep `vulkan.ad0xxx.so` as pure Turnip (zero `.text` bloat on `a7xx-pgo`, zero `DT_NEEDED` on `libturnip_zsr.so`, zero overhead when off). Package ZSR (`GPL-3.0-or-later`, compatible with `GPL-3.0-only`, attributed in `CREDITS.md` and `NOTICE`) as a sibling flat-ZIP library `libturnip_zsr.so`.
   - **Zero-overhead default OFF:** Toggleable via `TU_ZSR=1` (or explicit `scaler=1|2` in `scaler.txt` / `Download/TurnipZ/settings.txt`; runtime default `0` = disabled). Only when enabled does `tu_GetInstanceProcAddr` / `HMI->open_pass` resolve sibling `libturnip_zsr.so` via `dladdr()` + `dlopen("<dir>/libturnip_zsr.so", RTLD_NOW | RTLD_LOCAL)` and hand `zsr_wrap_gipa(base_gipa, ...)` the dispatch chain.
   - **Clean-room dynamic rendering support:** Upstream `TurnipZ-0.6.0-ZSR-source` hooks `vkCmdBeginRenderPass` / `vkCmdEndRenderPass` (`scene.cpp`, `entry.cpp`), whereas Peanuts Native uses `DM_VK_CLASSIC_RP=0` (`vkCmdBeginRendering` / `vkCmdEndRendering`). Implement clean-room `vkCmdBeginRendering` / `vkCmdEndRendering` (`VK_KHR_dynamic_rendering` / Vulkan 1.3) interception in the ZSR twin/scene tracker so ZSR works natively with Peanuts Native while preserving full-resolution UI/HUD.
   - **Remove `ANDROID_DLEXT_FORCE_LOAD` hazard:** Replace `another_copy()`'s `ANDROID_DLEXT_FORCE_LOAD` (`entry.cpp:150`) with clean per-device/per-instance state reset on `vkDestroyDevice` / `vkCreateInstance` so Android bionic linker namespaces do not leak or fail on repeated game launches.
   - **ELF & `.text` compliance:** Extend `verify/elf_audit.py` to audit all `.so` files in the flat ZIP (including `libturnip_zsr.so`: 16 KB `PT_LOAD`, `ALLOWED_DT_NEEDED`, no `c5ef4bdfab`, no PGO-gen markers), while requiring exported `HMI` and `DT_SONAME` on `meta["libraryName"]` (`vulkan.ad0xxx.so`, `a7xx-pgo` `.text <= 4,510,108 B`).
2. **`KGSL_CONTEXT_NO_SNAPSHOT` (`0x00040000`) & Dead-Context Recovery (`tu_knl_kgsl.cc`):**
   - Add `KGSL_CONTEXT_NO_SNAPSHOT` (`0x00040000`) to `base_flags` in `kgsl_submitqueue_new()` (`tu_knl_kgsl.cc:67-95`), with safe retry without the flag if an older kernel rejects it and `TU_NO_SNAPSHOT=0` runtime override. Reduces kernel snapshot dump stalls during faults/resets.
   - Keep `vk_device_set_lost()` **mandatory** for guilty GPU hangs (`peanutsContract` requires Peanuts Native to detect and log GPU faults). Add opt-in `TU_CONTEXT_RECOVERY=1` (default `0`): on innocent-only `ENOENT` when `KGSL_PROP_GPU_RESET_STAT == INNOCENT_CONTEXT_RESET_EXT`, rebuild `msm_queue_id` via `kgsl_submitqueue_new()`, invalidate `kgsl_retired_ts` entries for the old `drawctxt_id`, safely fail/retire pending `kgsl_syncobj` waits tied to the old context, and mark queue/device state so initial/preamble hardware state is re-emitted on the next submit.
3. **A840 1% Lows & `submit_mutex` Scoping (`tu_queue.cc`):**
   - `aikibot` (Xiaomi 17 Ultra, Adreno 840, XCDE) showed `pn10` beating Alliance Turnip on GPU ms and power, while trailing on 1% lows (plus an app-side `vk-enc`/`vk-replay` contention livelock).
   - Scope `device->submit_mutex` in `queue_submit()` (`tu_queue.cc:439-613`) tightly around `tu_queue_submit` and shared queue state: move autotune prep, `u_trace` submission prep, and dynamic/UBWC command-buffer list assembly outside the lock where thread-safe, reducing lock hold time between recording/encoder/submit threads. Combine with M2 CPU recording wins and M3 `-Oz` cold compiler slimming on `a8xx-gen8` (real-device A840 1% lows remain `"should improve"` until verified on physical A840 hardware).

---

## 4. Prioritized Implementation Roadmap

| Priority | Workstream | Target Metrics / Deliverables | Risk |
| --- | --- | --- | --- |
| **P0** | **M1: Depth-only VS/FS + FS wave64 + LRZ re-arm + UBWC BGRA8/R8G8** | `100x8000 depth only` < 1,910.6 us; `20 layers` / `blended` < 3,190.8 / 3,227.3 us; real games beat `tz060`; `ubwc_probe` >= 140 ok / 0 BAD; `lod_probe` pass | Medium (test ABBA on Thor + `gfx.depth_equal` + CTS) |
| **P1** | **M2: CPU recording inlining, `.cold` fix, `tu_cs` `cur` caching, `200 passes` trims, `NO_SNAPSHOT`, `submit_mutex` scope** | `record_bench` < 1,834.4 us; `200 passes` < 564.9 us; `submit_mutex` contention cut; `NO_SNAPSHOT` + opt-in recovery | Medium (multiview CTS + Conformance 18/18) |
| **P2** | **M3: `<CHIP>` pruning, cold `-Oz`, unused feature trim, PGO corpus expansion** | `a7xx-pgo` `.text <= 4,510,108 B`; all 5 targets built; `record_bench`/`draw_bench` in PGO corpus | Low-Medium (`chip_check.py`, no hot-path regression) |
| **P3** | **M4: Clean-room ZSR integration (`vkCmdBeginRendering`, default OFF, no `FORCE_LOAD`)** | `TU_ZSR=1` upscales cleanly with full-res UI/HUD; `TU_ZSR=0` zero overhead; `elf_audit.py` PASS | Medium (dynamic rendering twin tracking + memory budget) |
| **P4** | **M5: Patch export, `capabilities.json` (`peanutsContract: 1`), `chk.sh`, Thor full validation + CTS** | Tree identical via `export.py`; `chk.sh` 0 errors; 18/18 Conformance; 4 Khronos CTS suites 0 regressions | Low (strict gates catch drift) |
