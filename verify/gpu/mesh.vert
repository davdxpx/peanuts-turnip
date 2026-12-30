#version 450
// SPDX-License-Identifier: GPL-3.0-only
// A grid of small triangles without vertex buffers. SIZE is the part of the screen it covers.
layout(push_constant) uniform P { mat4 m; vec4 tint; float size; };
layout(location = 0) out vec4 v0; layout(location = 1) out vec4 v1; layout(location = 2) out vec4 v2; layout(location = 3) out vec4 v3;
layout(constant_id = 0) const int VARIANT = 0;
void main() {
   const int quad = gl_VertexIndex / 6, corner = gl_VertexIndex % 6;
   vec2 p = vec2(quad % 64, quad / 64 % 64) + vec2(corner == 1 || corner >= 4 ? 1 : 0, corner == 2 || corner == 3 || corner == 5 ? 1 : 0);
   vec4 q = m * vec4(p / 64.0 * size - 1.0, 0.5, 1.0);
   v0 = q * 0.5 + 0.5; v1 = q.yzwx * tint + VARIANT; v2 = normalize(q + tint); v3 = sin(q);
   gl_Position = vec4(q.xy, 0.5 + 0.0001 * gl_InstanceIndex, 1.0);
}
