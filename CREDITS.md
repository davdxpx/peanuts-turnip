# Credits and Acknowledgments

`peanuts-turnip` is distributed under **GPL-3.0-only** and builds on open-source
graphics engineering and community research across Mesa 3D, Freedreno, Turnip,
and the Android Adreno ecosystem. All upstream Mesa 3D MIT notices are preserved
in `NOTICE` and inside every packaged release archive (`MESA-LICENSE.txt`).

## Upstream Core

- **Mesa 3D / Freedreno / Turnip** (MIT and permissive upstream licenses) - Core
  Vulkan driver, IR3 compiler, KGSL backend, and Adreno hardware enablement.
  - Rob Clark, Connor Abbott, Danylo Piliaiev, Job Noorman, Faith Ekstrand,
    and all Mesa Freedreno/Turnip contributors.
- **Danylo Piliaiev** - Turnip/Freedreno architecture, KGSL backend, and
  ongoing Adreno 7xx/8xx bring-up in upstream Mesa. Pipeline memory pool,
  LRZ, Adreno 725/730 and SSBO load merge requests.
- **Emma Anholt, Connor Abbott, Job Noorman, Rob Clark, Artem Peshkov, Birk
  Skyum, Sangeetha Pokala, Rishav Sanjay, utzcoz, rusmitkov, Hugo223, Ali
  Milhim, Enver Ikromov, Daniel Schürmann, Valentine Burley, Aras Pranckevicius,
  sunshineinabox, Vamsi Chitta, airidosas252** - Authors of the other changes in
  `patches/50-mesa-backports/`.
- **Lakshman Chandu Kondreddy, Tupili Krishna Gowtham Reddy** (Qualcomm) -
  Adreno 845 and 850 device support.
- **bylaws (`libadrenotools`)** - Android custom Adreno Vulkan driver loader
  specification.

## Community Projects and Repositories

- **`quickfid/Drivers` (GPL-3.0)** - Deep A730/A7xx/A8xx Turnip patch series,
  upstream Mesa MR curation (including MR `!37924`, `!43714`, `!45752`,
  `!46556`, `!46706`, `!47185`, `!47224`, `!47371`, `!47479`, `!47572`,
  `!47634`, `!47665`, `!47680`, `!47708`, `!47716`, `!47732`, `!47740`,
  `!47741`, `!47819`, `!47854`, `!47886`),
  lock-free KGSL retired timestamp caching, context-only
  `TU_A730_PWR_CONSTRAINT=2`, targeted 64 KiB command-stream sizing, and
  PGO flush CFG-preservation work, most ideas behind the CPU patches
  `0016` to `0021`, the `pn12` CPU encoder, command-stream, descriptor,
  tiling cache, structural NIR skip, UBO loop priority, and autotune guard
  improvements (also carrying `xlulx`'s serialized retained NIR design from
  DD-Turnip), and the `pn13` CCU flush elision, autotune fast-path/debounce,
  KGSL zero-wait submit fast-path, depth-only varying strip, and mutable swap
  tiling improvements.
- **`MrPurple666/purple-turnip`** - Unified multi-generation A6xx/A7xx/A8xx
  AdrenoTools packaging and broad game compatibility tracking.
- **`K11MCH1/AdrenoToolsDrivers`** - AdrenoTools release conventions, A710/A720
  compatibility notes, One UI UBWC hint documentation, and UE5 / vkd3d-proton
  synchronization and 32-bit SSBO offset fixes.
- **`Weab-chan/freedreno_turnip-CI` (GPL-3.0)** - Automated Android Turnip CI
  build workflow patterns and historical Adreno 7xx workaround patches.
- **`whitebelyash/freedreno_turnip-CI` (`whitebelyash/AdrenoToolsDrivers`,
  GPL-3.0)** - Adreno 8xx (Gen8) bring-up, A710/A720/A722 small-GMEM notes,
  and `u_gralloc` UBWC detection fixes.
- **`Alliance-Sky/turnip-peanuts-native` (MIT)** - Peanuts Native tuning rules
  for `KGSL_CONTEXT_PWR_CONSTRAINT`, Adreno 740 UBWC auto-detection,
  small-GMEM `sysmem` defaults (A710/A720/A722/A810/A812/A829),
  `TU_UBO_SUBVEC4_LDC`, and confirming the Adreno 650 regression from
  fragment-stage `TU_IR3_SCHED_LOWER_LIVE`.
- **Asterwake and `Royal-Leiru/evenwake` (GPL-3.0)** - Turnip optimization ideas
  for AYN Thor (zero-submit present copy, batched occlusion query waits, VS/CS
  fewer-registers scheduling, giving oversized command buffers back). `peanuts-turnip` applies these concepts on top
  of pinned Mesa `27.0.0-devel`, never on blacklisted commit `c5ef4bdfab`.
- **Ocarina Native (MIT)** - KGSL power constraint (`ocn-0002`) and Adreno 7xx
  BR-only RB register (`ocn-0004`) design.
- **ZahakJ** - `VK_EXT_external_memory_host` (`gident` import) work for
  Android KGSL.

- **`chendo24/turnip-adreno722-duo` (MIT)** - Big GPU pages, sparse aliasing
  barriers, helper lanes for shuffles, the pipeline cache lookup order, sync
  objects of a lost device, one vertex shader variant less, and the findings
  behind the feedback loop and stencil LRZ fixes.
- **`steinpdh/ocarina-native` (MIT)** - The Adreno 740 hang between draws that
  spill registers and draws that do not.
- **`Boboetto/TLOU2-ARM-Launcher` (GPL-2.0-or-later)** - Compute instruction
  size written only when it grows.
- **AlexSanz0902 (`TurnipZ-0.6.0-ZSR`, GPL-3.0-or-later)** - TurnipZ Super
  Resolution (ZSR) companion upscaler architecture, twin/mask full-resolution
  UI/HUD separation, camera motion estimator, and temporal scene reconstruction,
  adapted as an optional lazy-loaded companion library (`libturnip_zsr.so`) with
  Vulkan 1.3 dynamic rendering support.

## Additional Contributors and References

- **Brian Degenhardt (`bmdhacks`, ARMSX2 Turnip)** - Command-stream BO
  retention/release on reset, static-to-dynamic draw state re-emission,
  Early-Z without LRZ for safe depth directions, and cached `/proc/meminfo`
  `MemAvailable` reads. The replay cost in the autotuner.
- **kotn3l (Banners-Turnip fork, GPL-3.0)** - Found the Adreno 840 hang with
  stencil test, discard and no depth write.
- **Leb-Sun** - `IMapper5` (`AIMapper`) stable-C gralloc backend and AHB
  UBWC swapchain usage hints.
- **Vauzi-17** - A710/A720/A722 small-GMEM research and A8xx register tuning
  (`RB_RESOLVE_CR_CNTL`, SP hysteresis, `GRAS_LRZ_COLOR_COMP_MASK`).
- **Artem Peshkov** - Adreno 830/831 indexed draw split workaround
  (Mesa issue `#17166`) and driver compatibility engineering.
- **The412Banner** - Adreno 850 half-register sample positions, draw parameter
  fixes and compatibility triage.
- **NarYuki (Droidmony, MIT)** - Test of the Adreno 845 entry on a real phone.
- **DeadmanDog, maxjivi05, misakayuuki** - Adreno 845/850 shader core
  workarounds, found on real devices.
- **Gustash** - LRZ control reset on Adreno 8xx.
- **StevenMXZ** - Automated multi-generation AdrenoTools build patterns.
- **MaxsTechReview** - Bindless descriptor invalidation on Adreno 8xx, driver
  testing and hardware regression reporting.
- **DiskDVD / Droid-Deck / VoltrexKeyva / faux123** - Profiling, KGSL tuning,
  no-VS preamble findings, and community packaging maintenance.

If a credit is missing or inaccurate, please open an issue or pull request.
