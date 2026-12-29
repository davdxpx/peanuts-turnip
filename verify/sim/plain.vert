#version 460
// SPDX-License-Identifier: GPL-3.0-only
layout(location=0) flat out uvec3 o;
void main(){ o=uvec3(gl_VertexIndex); gl_Position=vec4(float(gl_VertexIndex),float(gl_InstanceIndex),0,1); }
