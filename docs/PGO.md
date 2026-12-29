# Profile-Guided Optimization (PGO)

The `a7xx-pgo` target builds an Adreno 7xx Turnip driver with Full LTO plus
LLVM instrumentation profiles (`.profdata`) captured from real Peanuts Native
gameplay workloads on an Adreno 7xx device.

## Why Separate `a7xx-pgo` from `a7xx-opt`?

- `a7xx-opt` works predictably on every A7xx device and game without depending
  on profile freshness or CFG match rates.
- `a7xx-pgo` adds an extra CPU-side boost on hot paths (`vkQueueSubmit`, command
  recording, render-pass transitions, push descriptors) when trained with fresh
  traces matching the exact Mesa commit and patch series.
- Never reuse a `.profdata` file across different CPU targets (for example do
  not feed an A7xx profile into `a8xx-gen8` or `a6xx-opt`).

## Step 1: Build an Instrumented (`gen`) Driver

```bash
python3 build/build.py \
  --target a7xx-opt \
  --pgo-mode gen \
  --mesa-src /opt/mesa-src \
  --ndk /opt/android-ndk-r28c \
  --out dist-pgo-gen
```

Audit the instrumented ZIP with `--allow-pgo-gen` (release builds MUST NOT pass
this flag):

```bash
python3 verify/elf_audit.py dist-pgo-gen/*.zip --allow-pgo-gen
```

Wait until you confirm `elf_audit.py` passes before pushing to a device.

## Step 2: Collect `.profraw` Traces on Device

Install the `gen` ZIP in the **Peanuts Native test app**
(`dev.peanuts.android.test`). Never run PGO collection on the release app.

Set the profile destination in the game's extra environment:

```text
LLVM_PROFILE_FILE=/sdcard/Android/data/dev.peanuts.android.test/files/pgo/turnip-%p.profraw
```

The `0004-android-pgo-flush-helper.patch` helper flushes profile counters
periodically (at present 60 and every 300 presents) and on `tu_DestroyDevice()`
when at least one present occurred, because Android stops `:game` processes
without running `atexit()`. Repeat flushes truncate the target file before
writing so counters are not duplicated.

Run representative multi-game workloads (for example heavy draw-call scenes
and shader compilation transitions) and exit cleanly.

Because Android creates `.profraw` files owned by the app UID (`0660`), pull
them through `run-as`:

```bash
adb exec-out "run-as dev.peanuts.android.test cat /sdcard/Android/data/dev.peanuts.android.test/files/pgo/turnip-<pid>.profraw" > pgo-raw/turnip-<pid>.profraw
```

`build/pgo/collect_pgo.sh` automates collection on a connected device.

## Step 3: Merge with `llvm-profdata`

```bash
python3 build/pgo/merge_pgo.py --input pgo-raw --output work/turnip-a7xx.profdata
```

Sanity checks before rebuilding:

- Confirm non-zero total sample counts across all merged `.profraw` files.
- Confirm hot functions such as `kgsl_queue_submit` have matching CFG hashes
  (keep any Android profile-flush helper marked `noinline` so instrumentation
  does not alter caller CFG hashes).

## Step 4: Build the `use` Driver

Pass the same relative `--mesa-src` path used during the `gen` build so LLVM
IR static-function profile keys match `turnip-a7xx.profdata` exactly:

```bash
python3 build/build.py \
  --target a7xx-pgo \
  --pgo-mode use \
  --pgo-profile work/turnip-a7xx.profdata \
  --mesa-src /opt/mesa-src \
  --ndk /opt/android-ndk-r28c \
  --out dist
```

Add `--novs` to produce the `a7xx-pgo-novs` variant with
`TU_NOVS_PREAMBLE=true` baked in as the runtime default.

Run the strict **release** audit (WITHOUT `--allow-pgo-gen`):

```bash
python3 verify/elf_audit.py dist/peanuts-turnip-a7xx-pgo-*.zip
```

This guarantees no stray `__llvm_profile_*` instrumentation symbols leaked
into the shipped driver.

## Step 5: A/B Validation

Compare `a7xx-pgo` against `a7xx-opt` on the same device, same scene, and same
thermal state (ABBA runs):

- Verify `timestampPeriod` stays near `52.08 ns` (19.2 MHz).
- Check GPU busy, `vkQueueSubmit` CPU time, frame pacing p90/p99, power draw,
  and peak SoC temperature.
- Watch for memory leaks across long sessions (20+ minutes).
- Re-record the `.profdata` whenever `config/mesa.lock.json` bumps the Mesa
  commit or changes hot-path patches.
