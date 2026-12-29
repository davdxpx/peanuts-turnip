#version 450
// SPDX-License-Identifier: GPL-3.0-only
layout(set = 0, binding = 2) uniform C { vec4 c[64]; };
layout(set = 0, binding = 3, std430) readonly buffer D { vec4 d[]; };
layout(set = 0, binding = 4) uniform sampler2D t[4];
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() { color = texture(t[0], uv) + texture(t[1], uv) * c[1] + texture(t[2], uv) + texture(t[3], uv) * d[2]; }
