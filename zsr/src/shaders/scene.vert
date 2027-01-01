#version 450
// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// A triangle that covers the image. What does not depend on the depth is worked out here and spread by the GPU: it is exact, because it is linear on the screen.
// It also spreads the spots that have to be read: if they arrive ready-made, the GPU starts the read before the pixel shader begins, and the pass costs up to a third less
layout(constant_id=0) const int HOW=1;
layout(push_constant) uniform P{ mat4 pu; vec4 t; vec4 d; vec4 j; vec4 m; } p; layout(location=0) out vec4 base; layout(location=1) out vec4 spot; layout(location=2) out vec4 far;
void main(){ gl_Position=vec4(gl_VertexIndex==1?3.:-1.,gl_VertexIndex==2?3.:-1.,0,1); vec2 u=gl_Position.xy*.5+.5; base=p.pu*vec4(u,HOW==3?p.j.w:0.,1); spot=vec4(u+p.j.xy,u); vec2 z=u*p.d.xy+p.d.zw; far=vec4(z-p.m.xy,z+p.m.xy); }
