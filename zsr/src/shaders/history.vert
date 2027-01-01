#version 450
// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 3. A triangle that covers the image. Everything linear on the screen is worked out here and spread by the GPU.
layout(constant_id=0) const int STILL=0;
layout(constant_id=19) const int REPEATS=0; layout(set=0,binding=6,std430) readonly buffer C{ uvec4 block[]; } cu; // day 4. REPEATS: it is the second time the prepass is drawn, and only the quads of those zones are drawn: their list goes behind the blocks
const float MARGIN=.7; // each quad grows this much, in cells, on the sides where the neighbor does not ask for light. The blend spreads the correction half a cell further, and there it has to be judged again too: without this, black stains appeared next to Mario's cap. The part beyond the half is one scene sample, and a bit more
layout(push_constant) uniform P{ mat4 pu; vec4 t; vec4 d; vec4 j; vec4 m; } p;
layout(location=0) out vec4 base;   // the bridge, except for the depth
layout(location=1) out vec4 spot;  // where the scene is read, without jitter: from 0 to 1 (in the part the prepass fills) and in scene samples
layout(location=2) out vec4 place;  // where the depth is read, and the pixel itself
void main(){ gl_Position=vec4(gl_VertexIndex==1?3.:-1.,gl_VertexIndex==2?3.:-1.,0,1); vec2 u=gl_Position.xy*.5+.5; base=p.pu*vec4(u,0,1); spot=vec4((u+p.j.xy)*p.m.xy,(u+p.j.xy)*p.m.zw); place=vec4(u*p.d.xy+p.d.zw,u); if(REPEATS==1){ uvec2 zo=uvec2((p.t.zw+23.)/24.), q=cu.block[zo.x*zo.y*9u+uint(gl_InstanceIndex)].xy; vec2 v=vec2(gl_VertexIndex==1||gl_VertexIndex==2||gl_VertexIndex==4?1:0,gl_VertexIndex==2||gl_VertexIndex==4||gl_VertexIndex==5?1:0); uint w=zo.x*zo.y*10u+zo.x*q.y+q.x; ivec2 d=ivec2(v)*2-1; if(d.x<0?q.x>0u&&cu.block[w-1u].z==0u:q.x+1u<zo.x&&cu.block[w+1u].z==0u) v.x+=MARGIN*float(d.x); if(d.y<0?q.y>0u&&cu.block[w-zo.x].z==0u:q.y+1u<zo.y&&cu.block[w+zo.x].z==0u) v.y+=MARGIN*float(d.y); gl_Position=vec4((vec2(q)+v)*24.*p.t.xy*2.-1.,0,1); } } // two triangles: 0 1 2 and 3 4 5
