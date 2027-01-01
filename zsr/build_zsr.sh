#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 AlexSanz0902
# SPDX-License-Identifier: GPL-3.0-or-later
# Build clean-room companion library libturnip_zsr.so using Android NDK r28c.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="${SCRIPT_DIR}/src"
OUT_DIR="${1:-${SCRIPT_DIR}/out}"
WORK_DIR="${OUT_DIR}/obj"
NDK="${NDK:-/opt/android-ndk-r28c}"
TOOLCHAIN="${NDK}/toolchains/llvm/prebuilt/linux-x86_64/bin"
CXX="${TOOLCHAIN}/aarch64-linux-android31-clang++"
STRIP="${TOOLCHAIN}/llvm-strip"
OPT="${OPT:--O2}"
EXTRA="${EXTRA:--DCLEAN}"

if [ ! -x "${CXX}" ]; then
    echo "ERROR: Android NDK clang++ not found at ${CXX}" >&2
    exit 1
fi

for forbidden in -ffast-math -fmerge-all-constants -msve -msve2; do
    case " ${OPT} ${EXTRA} " in
        *" ${forbidden} "*)
            echo "ERROR: Forbidden compiler flag detected: ${forbidden}" >&2
            exit 1
            ;;
    esac
done
case " ${OPT} ${EXTRA} " in
    *+sve*|*+sve2*)
        echo "ERROR: Forbidden SVE/SVE2 feature modifier detected in flags" >&2
        exit 1
        ;;
esac

mkdir -p "${OUT_DIR}" "${WORK_DIR}"

cat > "${WORK_DIR}/exports.map" <<'EOF'
{
  global:
    zsr_wrap_gipa;
    HMI;
  local:
    *;
};
EOF

CXXFLAGS=(
    -std=c++20
    ${OPT}
    ${EXTRA}
    -Wall
    -Wextra
    -Wno-missing-field-initializers
    -Wno-cast-function-type
    -Wno-constant-logical-operand
    -fvisibility=hidden
    -ffunction-sections
    -fdata-sections
    -fno-exceptions
    -fno-rtti
    -fPIC
)

LDFLAGS=(
    -shared
    -static-libstdc++
    -Wl,-soname,libturnip_zsr.so
    "-Wl,--version-script=${WORK_DIR}/exports.map"
    -Wl,--exclude-libs,ALL
    -Wl,--gc-sections
    -Wl,-z,max-page-size=16384
    -Wl,--no-undefined
    -llog
    -ldl
)

OBJS=()
PIDS=()
cd "${SRC_DIR}"
for src in *.cpp; do
    obj="${WORK_DIR}/${src%.cpp}.o"
    "${CXX}" "${CXXFLAGS[@]}" -c "${src}" -o "${obj}" &
    PIDS+=($!)
    OBJS+=("${obj}")
done

for pid in "${PIDS[@]}"; do
    wait "${pid}"
done

UNSTRIPPED="${WORK_DIR}/libturnip_zsr.unstripped.so"
TARGET="${OUT_DIR}/libturnip_zsr.so"
"${CXX}" "${LDFLAGS[@]}" -o "${UNSTRIPPED}" "${OBJS[@]}"
cp "${UNSTRIPPED}" "${TARGET}"
if [ -x "${STRIP}" ]; then
    "${STRIP}" --strip-unneeded "${TARGET}"
fi

rm -rf "${WORK_DIR}"
ls -lh "${TARGET}"
