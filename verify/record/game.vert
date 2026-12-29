#version 450
// SPDX-License-Identifier: GPL-3.0-only
layout(set = 0, binding = 0) uniform A { vec4 a[64]; };
layout(set = 0, binding = 1) uniform B { vec4 b[64]; };
layout(location = 0) in vec4 pos;
layout(location = 0) out vec2 uv;
layout(constant_id = 0) const int VARIANT = 0;
void main() { uv = pos.xy * b[VARIANT].xy; gl_Position = pos * a[VARIANT] + b[gl_InstanceIndex & 63]; }
