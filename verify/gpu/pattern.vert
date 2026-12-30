#version 460
// SPDX-License-Identifier: GPL-3.0-only
// one triangle over the whole image
void main() { gl_Position = vec4(vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) * 4.0 - 1.0, 0.0, 1.0); }
