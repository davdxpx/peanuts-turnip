#!/bin/bash
# SPDX-FileCopyrightText: 2026 AlexSanz0902
# SPDX-License-Identifier: GPL-3.0-or-later
# Compiles the shaders into the .inc files that the C++ code includes. Usage: build.sh [name…]
cd "$(dirname "$0")"; G=${NDK:-$HOME/turnip_build/android-ndk-r27c}/shader-tools/linux-x86_64/glslc; r=0
for f in ${@:-scene.vert history.vert history.frag prepass.frag zones.frag own.frag reseed.comp}; do
  if [ $f = reseed.comp ]; then "$G" -O --target-env=vulkan1.1 -mfmt=num $f -o reseed.inc || r=1; else "$G" -O --target-env=vulkan1.1 -mfmt=c $f -o ${f/./_}.inc || r=1; fi
done; exit $r
