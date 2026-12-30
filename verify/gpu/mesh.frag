#version 450
// SPDX-License-Identifier: GPL-3.0-only
layout(location = 0) in vec4 v0; layout(location = 1) in vec4 v1; layout(location = 2) in vec4 v2; layout(location = 3) in vec4 v3;
layout(set = 0, binding = 0) uniform sampler2D t;
layout(location = 0) out vec4 color;
layout(constant_id = 0) const int VARIANT = 0;
void main() { color = texture(t, v0.xy * 3.0) * v1 + dot(v2, v3) + VARIANT * 0.01; }
