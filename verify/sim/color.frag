#version 460
// SPDX-License-Identifier: GPL-3.0-only
layout(location=0) flat in uvec3 i; layout(location=0) out vec4 c;
void main(){ c=vec4(i,1)/255.0; }
