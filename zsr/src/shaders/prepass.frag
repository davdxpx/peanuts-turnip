#version 450
// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 3: the judgment, once per sample just drawn and not per output pixel. It is drawn at the size of the scene.
// The scene comes out already compressed (ready for the GPU to smooth) and, in the fourth channel, how much the history is worth there.
layout(constant_id=0) const int STRETCH=0; // 1 = the game's image is stretched: each sample is read where it landed, not at the points of the image
layout(constant_id=1) const int RANGE=0; layout(constant_id=2) const float DETAIL=.18; layout(constant_id=3) const float FLOOR=.05; // how much the detail of the scene weighs against the error of the history; and the error that is forgiven even if the scene is plain: what the format rounds
layout(constant_id=17) const int LIGHT=0; layout(set=0,binding=5) uniform sampler2D light; // day 4. 1 = second time: only when zones.frag has seen the light change, and with the history already in the current light
layout(constant_id=18) const int RECORD=0; layout(set=0,binding=3,std430) buffer B{ highp uint n[16]; } bl; layout(set=0,binding=6,std430) writeonly buffer C{ highp uvec4 block[]; } cu; // day 4. 1 = nine pairs of samples per zone are recorded for zones.frag. One sample of every sixteen does it, with two more reads that its neighbors have already brought to the fast memory
layout(constant_id=21) const int ZONES=0; layout(set=0,binding=4) uniform sampler2D before; // day 4. 1 = the detail that is forgiven depends on how much its zone failed in the previous frame
layout(constant_id=26) const int HITS=0; // day 5. 1 = if in that cell what is stored failed more than a neighbor, less is forgiven, down to five times less; and what is always forgiven never exceeds three times what the neighbors fail: 3.6 levels hid a moving fog. It comes from the same read of the map, and costs nothing
layout(constant_id=27) const int PATTERN=0; const float SAVES=2.5e-5; // day 7, piece 3. 1 = at 0.75x and with the camera still
const float NEAR=.7; // day 4: how far the light can take a sample, in square roots: neither to half of the darkest of what it was and what is around it now, nor to double the brightest. Detail does not forgive here: next to something very bright it forgave everything, and the grass came out black
precision mediump float;
layout(set=0,binding=0) uniform highp sampler2D depth_n; layout(set=0,binding=1) uniform sampler2D hist; layout(set=0,binding=2) uniform sampler2D cur;
layout(push_constant) uniform P{ highp mat4 pu; highp vec4 t; highp vec4 d; highp vec4 j; highp vec4 m; } p;
layout(location=0) out vec4 leaves;
vec3 does(highp vec3 x){ if(RANGE==0) return sqrt(x); x=min(max(x,vec3(0)),vec3(6e4)); return sqrt(x/(1.+max(x.r,max(x.g,x.b)))); } // a broken value from the game (NaN or infinity) stops here
// When stretching, the GPU mixed each sample with its neighbors. How much depends only on the place: the share of each side, on each axis (0 if that axis was not stretched)
highp vec2 blend(ivec2 i){ highp vec2 s=vec2(i)+.5, x=s/p.m.xy-.5, k=floor(x), t=x-k, w=(k+.5)*p.m.xy, c=(1.-t)*(1.-min(abs(w-s),1.))+t*(1.-min(abs(w+p.m.xy-s),1.)); return .5-.5*c; }
// What the forgiven detail is multiplied by, depending on how much the zone fails: from 5 times to 0.3. With the camera still and the zone failing a lot, something moves by itself, and up to eight times less is forgiven
float pardon(float g,bool still){ return exp2(2.3219-4.0589*smoothstep(.2,.8,g)-(still?3.*smoothstep(1.,2.,g):0.)); }
vec3 pun(ivec2 i){ return does(STRETCH==0?texelFetch(cur,i,0).rgb:textureLod(cur,(vec2(i)+.5)/p.m.zw,0).rgb); }
void main(){
 ivec2 i=ivec2(gl_FragCoord.xy), z=ivec2(p.m.zw)-1; highp vec2 e=gl_FragCoord.xy/p.m.zw; if(STRETCH==1){ i=min(i,z); e=(vec2(i)+.5)/p.m.zw; } // this sample, in the image the game drew
 vec3 c=pun(i); // the detail: what changes with its four neighbors
 vec3 a=pun(min(i+ivec2(1,0),z)), b=pun(max(i-ivec2(1,0),ivec2(0))), f=pun(min(i+ivec2(0,1),z)), g=pun(max(i-ivec2(0,1),ivec2(0))), m=(a+b+f+g+c+c)*(1./6.);
 vec3 pure=c; if(STRETCH==1){ vec2 q=blend(i); q/=1.-2.*q; pure=max(c+q.x*(c+c-a-b)+q.y*(c+c-f-g),vec3(0)); } // and it is undone
 a-=m; b-=m; f-=m; g-=m; vec3 k=c-m; float ef=(dot(a,a)+dot(b,b)+dot(f,f)+dot(g,g)+2.*dot(k,k))*56.9*DETAIL; const float ITS=HITS==1?min(FLOOR,3.*ef+.004):FLOOR; ef+=ITS;
 highp vec2 u=e-p.j.xy; // and where it lands in the output, without the jitter. The depth goes apart: some games (L.A. Noire) draw the scene in part of their image and stretch it later
 highp vec4 h=p.j.z*textureGather(depth_n,u*p.d.xy+p.d.zw,0), w=p.pu*vec4(u,p.j.z*min(min(h.x,h.y),min(h.z,h.w)),1); highp vec2 v=w.xy/w.w;
 highp vec2 dm=(v-u)*p.t.zw; const bool still=dot(dm,dm)<1e-4, outside=any(lessThan(v,vec2(0)))||any(greaterThan(v,vec2(1))); vec3 y=textureLod(hist,v,0).rgb; y=does(y);
 // At 0.75x only one of every nine samples lands right on an output pixel; the rest land between four. Compared with the average of the four, any crisp edge looked like a change, and each pixel kept blurring during the fifteen frames it waits for its turn: in Mario Kart 8, from 0.1 to 5.7 of error. If the sample fits between the brightest and the darkest of the four, nothing has changed. Only where the zone did not fail: next to what moves, the usual judgment, or it forgives too much
 if(PATTERN==1){ highp vec2 o=v*p.t.zw, r=(floor(o)+.5-o)*p.m.zw*p.t.xy; vec3 e=y-pure; float seen_=ZONES>0&&p.j.w>0.?smoothstep(.2,.5,textureLod(before,v,0).r):0.;
  if(seen_<1.&&dot(e,e)>SAVES&&max(abs(r.x),abs(r.y))>=.1255){ highp vec4 R=textureGather(hist,v,0), G=textureGather(hist,v,1), A=textureGather(hist,v,2); vec3 q0=does(vec3(R.x,G.x,A.x)), q1=does(vec3(R.y,G.y,A.y)), q2=does(vec3(R.z,G.z,A.z)), q3=does(vec3(R.w,G.w,A.w)); y=mix(clamp(pure,min(min(q0,q1),min(q2,q3)),max(max(q0,q1),max(q2,q3))),y,seen_); } }
 vec3 was=y; if(LIGHT>0){ highp vec4 lz=textureLod(light,u,0); y=sqrt(max(y*y*(1.+lz.a)+lz.rgb,vec3(0))); }
 if(RECORD>0){ highp vec2 is=8.*p.m.zw*p.t.xy; ivec2 s=ivec2((vec2(i)+1.)/is); int row=3*int((p.t.z+23.)/24.); // one slot for every 8 output pixels, and the block that falls at its center. This sample is the top-left one
  if(i==ivec2((vec2(s)+.5)*is-.5)&&s.x<row){ vec3 n=pun(min(i+1,z)), nm=(c+n)*.5, om=(y+does(textureLod(hist,v+1./p.m.zw,0).rgb))*.5, d=c-nm; // two samples along a diagonal. With four it was 0.05 dB better, for 0.06 Mc on the RP5; the 32.4 and the 2 restore the scale it lost by being fewer
   cu.block[s.y*row+s.x]=uvec4(packUnorm2x16(nm.rg),packUnorm2x16(vec2(nm.b,om.r)),packUnorm2x16(om.gb),outside?0u:floatBitsToUint(dot(d,d)*(32.4*56.9*DETAIL)+2.*FLOOR)); } }
 if(ZONES>0&&p.j.w>0.){ vec3 e1=(y-pure)*4.; vec2 an=textureLod(before,v,0).rg; float k=pardon(an.r,still); ef=(ef-ITS)*mix(k,min(k,1.),min(dot(e1,e1),1.))+ITS; if(HITS==1&&!still) ef*=1.-.8*smoothstep(1.5,3.,an.g); } // only detail is forgiven, not error on plain areas; and if the error is very large, not even that: it is something that has gone (in Zelda, the fireflies left a row of dots)
 y=(y-pure)*16.; float eh=min(dot(y,y)*.333,1e4), n=sqrt(ef/max(ef+eh,1e-4));
 if(LIGHT>0){ vec3 it=min(min(min(min(a,b),min(f,g)),k)+m,was)*NEAR, hi=max(max(max(max(a,b),max(f,g)),k)+m,was)/NEAR, q=y*(1./16.)+pure, x=max(max(it-q,q-hi),vec3(0))*16.; n=min(n,sqrt(FLOOR/(FLOOR+min(dot(x,x)*.333,1e4)))); }
 if(outside) n=0.; leaves=vec4(pure,n-6.*max(0.,.25-n)); // a bad judgment is stored below zero: when the four around a pixel are averaged, one bad one is enough
}
