#version 450
// SPDX-License-Identifier: GPL-3.0-only
// Reads nothing, so the vertex shader has nothing to write but the position.
layout(location = 0) out vec4 color;
layout(constant_id = 0) const int VARIANT = 0;
void main() { color = vec4(0.5, 0.25, VARIANT, 1.0); }
