#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Device smoke check for a packaged peanuts-turnip AdrenoTools ZIP with Peanuts Native.
#
# Safety & Windows/adb hygiene:
#   - Never touches release app (dev.nxnative.android.peanuts / manual).
#   - Never uses `adb shell ... < file`; sends files via `adb exec-in` + sha256 check.
#   - Never runs `adb bugreport`.
#   - Checks hardware timestampPeriod is ~52.08 ns (19.2 MHz Qualcomm timer).

set -euo pipefail

ZIP_PATH="${1:-}"
PKG="${PEANUTS_TEST_PKG:-dev.nxnative.android.test.peanuts}"
SERIAL="${ANDROID_SERIAL:-}"
REMOTE_ZIP="/data/local/tmp/$(basename "${ZIP_PATH:-peanuts-turnip.zip}")"
EXPECTED_TS_NS="52.08"
TS_TOLERANCE_NS="0.10"

usage() {
    cat <<EOF
Usage: $(basename "$0") <driver.zip>

Environment variables:
  ANDROID_SERIAL     Target adb device serial (required when >1 device attached)
  PEANUTS_TEST_PKG   Test app package (default: dev.nxnative.android.test.peanuts)
  SMOKE_TIMEOUT_S    Seconds to wait for driver readiness log (default: 45)
  SMOKE_SKIP_LAUNCH  If set to 1, push and install only without launching MainActivity
EOF
}

if [[ -z "$ZIP_PATH" || "$ZIP_PATH" == "-h" || "$ZIP_PATH" == "--help" ]]; then
    usage
    exit 1
fi

if [[ ! -f "$ZIP_PATH" ]]; then
    echo "ERROR: Driver zip not found: $ZIP_PATH" >&2
    exit 1
fi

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

# Confirm device readiness and refuse if release app is actively running in front.
FRONT="$("${ADB[@]}" shell "dumpsys activity activities | grep -m1 topResumedActivity || true" < /dev/null | tr -d '\r')"
if [[ "$FRONT" == *"dev.nxnative.android.peanuts/"* ]]; then
    echo "ERROR: Release app is currently in the foreground ($FRONT). Aborting smoke test." >&2
    exit 3
fi

# Compute local sha256 and push safely via adb exec-in.
if command -v sha256sum >/dev/null 2>&1; then
    LOCAL_SHA="$(sha256sum "$ZIP_PATH" | awk '{print $1}')"
else
    LOCAL_SHA="$(python3 -c 'import hashlib,sys;print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$ZIP_PATH")"
fi

echo "Pushing $ZIP_PATH -> $REMOTE_ZIP"
"${ADB[@]}" exec-in "cat > '$REMOTE_ZIP'" < "$ZIP_PATH"

REMOTE_SHA="$("${ADB[@]}" shell "sha256sum '$REMOTE_ZIP'" < /dev/null | awk '{print $1}' | tr -d '\r')"
if [[ "$LOCAL_SHA" != "$REMOTE_SHA" ]]; then
    echo "ERROR: SHA-256 mismatch after push (local=$LOCAL_SHA, remote=$REMOTE_SHA)" >&2
    exit 1
fi
echo "Push verified (sha256=$LOCAL_SHA)"

# Check device GPU / Android API / Vulkan info.
SDK_INT="$("${ADB[@]}" shell getprop ro.build.version.sdk < /dev/null | tr -d ' \r\t')"
DEVICE_MODEL="$("${ADB[@]}" shell getprop ro.product.model < /dev/null | tr -d '\r')"
echo "Device: $DEVICE_MODEL (API $SDK_INT)"

if [[ "${SMOKE_SKIP_LAUNCH:-0}" == "1" ]]; then
    echo "SMOKE_SKIP_LAUNCH=1 set; stopping after verified push."
    exit 0
fi

# Clear logcat ring for clean selftest capture, then install/select driver via MainActivity intent.
TIMEOUT_S="${SMOKE_TIMEOUT_S:-45}"
"${ADB[@]}" logcat -c < /dev/null

echo "Requesting driver install in $PKG via intent..."
"${ADB[@]}" shell am start -W -n "${PKG}/dev.nxnative.android.MainActivity" \
    --es gpu_driver_zip "$REMOTE_ZIP" < /dev/null

echo "Checking logcat (up to ${TIMEOUT_S}s) for driver status and timestampPeriod..."
DEADLINE=$(( $(date +%s) + TIMEOUT_S ))
FOUND_DRIVER=""
FOUND_TS=""
while [[ $(date +%s) -lt $DEADLINE ]]; do
    LOG="$("${ADB[@]}" logcat -d < /dev/null | tr -d '\r')"
    if echo "$LOG" | grep -q "GPU driver not installed:"; then
        echo "ERROR: Driver install failed:" >&2
        echo "$LOG" | grep "GPU driver not installed:" >&2
        exit 1
    fi
    if [[ -z "$FOUND_DRIVER" ]]; then
        FOUND_DRIVER="$(echo "$LOG" | grep -E "GPU driver installed and picked:|GPU driver: " | tail -n 1 || true)"
    fi
    if [[ -z "$FOUND_TS" ]]; then
        FOUND_TS="$(echo "$LOG" | grep -Eo "timestampPeriod[^0-9]*[0-9]+(\.[0-9]+)?" | tail -n 1 || true)"
    fi
    if [[ -n "$FOUND_DRIVER" && -n "$FOUND_TS" ]]; then
        break
    fi
    sleep 2
done

if [[ -n "$FOUND_DRIVER" ]]; then
    echo "Driver status: $FOUND_DRIVER"
else
    echo "WARNING: Did not observe driver pick log within ${TIMEOUT_S}s (check test app UI)."
fi

if [[ -n "$FOUND_TS" ]]; then
    TS_VAL="$(echo "$FOUND_TS" | grep -Eo "[0-9]+(\.[0-9]+)?" | tail -n 1)"
    echo "Observed timestampPeriod: ${TS_VAL} ns (expected ${EXPECTED_TS_NS} +/- ${TS_TOLERANCE_NS} ns for 19.2 MHz)"
    python3 - "$TS_VAL" "$EXPECTED_TS_NS" "$TS_TOLERANCE_NS" <<'PY'
import sys
val, exp, tol = map(float, sys.argv[1:4])
if abs(val - exp) > tol:
    print(f"ERROR: timestampPeriod {val} ns outside expected {exp} +/- {tol} ns", file=sys.stderr)
    sys.exit(1)
print("PASS: timestampPeriod matches 19.2 MHz Qualcomm timer.")
PY
else
    echo "NOTE: No timestampPeriod line seen yet (a game session or Vulkan selftest must initialize the device)."
fi

# Clean up temporary zip copy on device.
"${ADB[@]}" shell "rm -f '$REMOTE_ZIP'" < /dev/null
echo "Smoke script complete."
