#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Collect raw LLVM PGO (.profraw) traces from a PGO-instrumented Turnip driver
# running inside Peanuts Native on a connected Android device.
#
# Windows / adb hygiene rules enforced here:
#   - Never use `adb shell ... < file` (drops trailing bytes on Windows).
#   - Always pull binary .profraw data with `adb exec-out`.
#   - Always pass `< /dev/null` to `adb` inside `while read` loops.
#   - Verify serial explicitly with ANDROID_SERIAL / -s.
#   - Only touch the Peanuts Native test app package (never the release app).

set -euo pipefail

SERIAL="${ANDROID_SERIAL:-}"
PKG="${PEANUTS_TEST_PKG:-dev.peanuts.android.test}"
REMOTE_DIR="${PGO_REMOTE_DIR:-/sdcard/Android/data/dev.peanuts.android.test/files/pgo}"
OUT_DIR="${1:-pgo-raw}"
WAIT_SECS="${PGO_WAIT_SECS:-0}"

usage() {
    cat <<EOF
Usage: $(basename "$0") [out_dir]

Environment variables:
  ANDROID_SERIAL     Target adb device serial (required when >1 device attached)
  PEANUTS_TEST_PKG   Test app package (default: dev.peanuts.android.test)
  PGO_REMOTE_DIR     Device directory storing .profraw files (default: /sdcard/Android/data/dev.peanuts.android.test/files/pgo)
  PGO_WAIT_SECS      Optional seconds to wait before pulling traces (default: 0)

Workflow:
  1. Build instrumented driver with:
       python3 build/build.py --target <target> --pgo-gen
  2. Install the generated zip in the test app (or push via adb).
  3. Launch with LLVM_PROFILE_FILE="${REMOTE_DIR}/turnip-%p.profraw"
     in the test app env.txt and play representative scenes.
  4. Run this script to pull all .profraw files into <out_dir>.
  5. Merge with:
       python3 build/pgo/merge_pgo.py --input <out_dir> --output work/turnip.profdata
  6. Rebuild with:
       python3 build/build.py --target <target> --pgo-use work/turnip.profdata
EOF
}

if [[ "${1:-}" == "-h" || "${1:-}" == "--help" ]]; then
    usage
    exit 0
fi

# Safety guard: refuse to touch the release app package.
if [[ "$PKG" == "dev.nxnative.android.peanuts" || "$PKG" == "dev.nxnative.android.manual.peanuts" ]]; then
    echo "ERROR: Refusing to operate on release package '$PKG'. Use the test app." >&2
    exit 2
fi

ADB=(adb)
if [[ -n "$SERIAL" ]]; then
    ADB=(adb -s "$SERIAL")
else
    DEV_COUNT="$(adb devices | awk 'NR>1 && $2=="device" {c++} END {print c+0}')"
    if [[ "$DEV_COUNT" -ne 1 ]]; then
        echo "ERROR: Expected 1 connected adb device (found $DEV_COUNT). Set ANDROID_SERIAL." >&2
        exit 2
    fi
fi

mkdir -p "$OUT_DIR"

echo "Checking device state for package: $PKG"
"${ADB[@]}" shell "mkdir -p '$REMOTE_DIR' && chmod 0777 '$REMOTE_DIR'" < /dev/null

if [[ "$WAIT_SECS" -gt 0 ]]; then
    echo "Waiting ${WAIT_SECS}s for trace collection..."
    sleep "$WAIT_SECS"
fi

# Check if any remote .profraw files exist.
REMOTE_LIST="$("${ADB[@]}" shell "ls -1 '$REMOTE_DIR'/*.profraw 2>/dev/null || true" < /dev/null | tr -d '\r')"
if [[ -z "$REMOTE_LIST" ]]; then
    echo "WARNING: No .profraw files found in '$REMOTE_DIR'." >&2
    echo "Make sure the driver was built with --pgo-mode gen and launched with:" >&2
    echo "  LLVM_PROFILE_FILE=${REMOTE_DIR}/turnip-%p-%m.profraw" >&2
    exit 1
fi

COUNT=0
while IFS= read -r remote_path; do
    [[ -z "$remote_path" ]] && continue
    base="$(basename "$remote_path")"
    local_path="${OUT_DIR}/${base}"
    echo "Pulling: $remote_path -> $local_path"
    "${ADB[@]}" exec-out "cat '$remote_path'" < /dev/null > "$local_path"
    if [[ ! -s "$local_path" ]]; then
        echo "WARNING: Pulled empty file: $local_path" >&2
        rm -f "$local_path"
        continue
    fi
    # Verify byte count matches device side.
    remote_size="$("${ADB[@]}" shell "wc -c < '$remote_path'" < /dev/null | tr -d ' \r\t')"
    local_size="$(wc -c < "$local_path" | tr -d ' \r\t')"
    if [[ "$remote_size" != "$local_size" ]]; then
        echo "ERROR: Size mismatch for $base (remote=$remote_size, local=$local_size)" >&2
        exit 1
    fi
    COUNT=$((COUNT + 1))
done <<< "$REMOTE_LIST"

echo "Collected $COUNT .profraw file(s) into '$OUT_DIR'."
if [[ "$COUNT" -eq 0 ]]; then
    echo "ERROR: No non-empty .profraw files were collected." >&2
    exit 1
fi
