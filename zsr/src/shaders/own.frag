#version 450
// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 5, piece 4. Where the judge trusted in the previous frame, the sample just drawn; where it doubted, something moves by itself, and the game's blend stays there, since it follows its characters and we do not.
// The game's blend does not jitter and the new sample does: it is read where the sample landed, so that the next pass undoes it equally in both.
// And where the game fades something out in dots (one pixel yes and the next no, because it gets close to the camera), its blend too: it is made to hide them. It is recognized in this very frame: the row goes up and down, always the same.
precision mediump float;
layout(constant_id=0) const float START=.04; layout(constant_id=1) const float UNTIL=.12;
layout(set=0,binding=1) uniform sampler2D own; layout(set=0,binding=2) uniform sampler2D new_one; layout(set=0,binding=4) uniform sampler2D judge;
layout(push_constant) uniform P{ highp mat4 pu; highp vec4 t; highp vec4 d; highp vec4 j; highp vec4 m; } p; // t: 1/width and 1/height; j: the jitter, in samples
layout(location=0) out vec4 leaves;
vec2 zigzag(vec2 a,vec2 b,vec2 c,vec2 d,vec2 e){ vec2 x=b-a,y=b-c,z=d-c,w=d-e; return max(min(min(x,y),min(z,w)),-max(max(x,y),max(z,w)))-max(max(abs(a-c),abs(c-e)),abs(b-d)); } // five consecutive samples of the row: the smallest of the four jumps, if they alternate, minus how far each one is from the one two places away. In the game's textures it hardly ever triggers: they are not that regular
void main(){
 highp vec2 x=gl_FragCoord.xy; vec4 a=textureGather(judge,(x+vec2(-1.5,-1.5))*p.t.xy,3), b=textureGather(judge,(x+vec2(.5,-1.5))*p.t.xy,3), c=textureGather(judge,(x+vec2(-1.5,.5))*p.t.xy,3), d=textureGather(judge,(x+vec2(.5,.5))*p.t.xy,3); a=min(min(a,b),min(c,d));
 float z=0., m=0.; for(int i=0;i<3;i++){ highp float y=x.y+float(i)*2.-1.5; vec4 e=textureGather(new_one,vec2(x.x-1.5,y)*p.t.xy,1), f=textureGather(new_one,vec2(x.x+.5,y)*p.t.xy,1), g=textureGather(new_one,vec2(x.x+2.5,y)*p.t.xy,1);
  vec2 r=max(zigzag(e.wx,e.zy,f.wx,f.zy,g.wx),zigzag(e.zy,f.wx,f.zy,g.wx,g.zy)), h=max(max(e.zy,f.wx),f.zy); z=max(z,max(r.x,r.y)); m=max(m,max(h.x,h.y)); }
 leaves=mix(textureLod(own,(x-p.j.xy)*p.t.xy,0),texelFetch(new_one,ivec2(x),0),smoothstep(.2,.6,min(min(a.x,a.y),min(a.z,a.w)))*(1.-smoothstep(START,UNTIL,z/(m+.02))));
}
