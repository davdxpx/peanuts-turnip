#version 460
// SPDX-License-Identifier: GPL-3.0-only
// Columns of flat blocks, a gradient, two colors in a block, and noise: all ways a block can be compressed.
layout(location = 0) out vec4 color;
void main() {
   uvec2 p = uvec2(gl_FragCoord.xy);
   uint h = (p.x * 1973u + p.y * 9277u) * 26699u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
   vec4 noise = vec4(h & 255u, h >> 8 & 255u, h >> 16 & 255u, h >> 24) / 255.0;
   uint block = (p.x >> 4) * 7u + (p.y >> 2) * 13u;
   switch (p.x / 64u % 5u) {
   case 0u: color = vec4(block & 15u, block >> 1 & 15u, block >> 2 & 15u, 15u) / 15.0; break;
   case 1u: color = vec4(p.x % 64u, p.y % 64u, 32u, 63u) / 63.0; break;
   case 2u: color = (p.x + p.y & 4u) != 0u ? vec4(1.0, 0.5, 0.25, 1.0) : vec4(0.125, 0.25, 0.75, 0.5); break;
   case 3u: color = noise; break;
   default: color = vec4(p.y / 144u & 1u); break;   // all zero, all one
   }
}
