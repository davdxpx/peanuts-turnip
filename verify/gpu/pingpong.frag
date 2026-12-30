#version 460
// SPDX-License-Identifier: GPL-3.0-only
// reads the image of the pass before and adds a little: a render target that is written and then sampled
layout(binding = 0) uniform sampler2D before;
layout(location = 0) out vec4 color;
void main() { color = texelFetch(before, ivec2(gl_FragCoord.xy), 0) * 0.5 + vec4(gl_FragCoord.xy / 4096.0, 0.25, 0.5); }
