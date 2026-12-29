#version 460
// SPDX-License-Identifier: GPL-3.0-only
layout(location=0) flat out uvec3 o;
void main(){ o=uvec3(gl_BaseVertex,gl_BaseInstance,gl_DrawID); gl_Position=vec4(float(gl_VertexIndex-gl_BaseVertex),float(gl_InstanceIndex),float(gl_DrawID),1); }
