#version 450
// SPDX-FileCopyrightText: 2026 AlexSanz0902
// SPDX-License-Identifier: GPL-3.0-or-later
// Day 4: the zones and the light. One cell for every 24 output pixels (80 × 45 at 1080p). It looks at the nine pairs of samples recorded by prepass.frag: what they were like in the history and what they are like now. It reads no image.
// It writes two images. "light": what the history has to be multiplied by to look like the new one, minus 1 (alpha), and how much to add to each color (red, green and blue). Zero if it is not needed, or if that does not explain it: then the light has not changed, something else has come in.
// "score", first channel: how much the zone fails, if it is alive; if it repeats, nothing: what is stored is already good. The error is added with its sign within each pair: on a thin stroke the neighboring errors cancel out; on something that has moved, they do not.
// "score", second channel (day 5): the error of what is stored over how far apart the two samples of each pair are. Above one, a new sample is more accurate than what is stored. With nine pairs it is noisy: the cell remembers half of the previous sums
layout(constant_id=23) const float MUTE=.01; // if the light of the zone changes less than this (in logarithms of its square root), it is not touched: it is noise
layout(constant_id=17) const int LIGHT=0; // 0 = only how much the zone fails
layout(push_constant) uniform P{ highp mat4 pu; highp vec4 t; highp vec4 d; highp vec4 j; highp vec4 m; } p;
layout(constant_id=4) const int STATS=0; layout(set=0,binding=6,std430) buffer C{ highp uvec4 block[]; } q_; // behind the blocks, the list of zones that ask for light, and what each one remembers
layout(set=0,binding=3,std430) buffer B{ highp uint n[16]; } b; // n[5] to n[8]: the draw command of the second prepass; n[6]: how many zones ask for light, which is how many quads are drawn. n[9]: what they fail among all of them, in sixteenths
layout(constant_id=26) const int HITS=0; layout(location=0) out highp vec2 score; layout(location=1) out highp vec4 light;
precision highp float; // in 32 bits: the light calculation subtracts almost equal numbers, and with 16 the consoles lost 1.2 dB against the PC
const float LIVE1=.1,LIVE2=.3; // how much a zone has to change, in times the error it is forgiven, to be considered alive
layout(constant_id=27) const int EIGHT=0; // day 5: the jitter is the game's, of ten spots at most: the number of this frame and after how many they repeat come in the row of the bridge that is not used

#define WAIT (EIGHT!=0?uint(p.pu[1].z)+1u:5u)
 // frames with the camera stopped that are needed to know whether a zone is alive
const float UNKNOWN=.5; // and until then it is not given a failure above this: the usual forgiveness. Nor in the first frame after a cut: what was stored belonged to another scene
const float LITTLE=.9; // with the camera still, a live zone is forgiven no more than if it failed this much: what is stored leaves a trail there
layout(constant_id=24) const float PLAIN=.015; // in a plain zone multiplying cannot be told from adding: the higher, the more it leans towards multiplying
const float CAP=4.; // the error of a block counts no more than this: a small object does not rule the zone
void main(){
 vec3 vn[9],vv[9]; float dd[9]; int cu=0; highp vec3 P=vec3(0),Q=P; highp float pp=0.,qq=0.,pq=0.,x0=0.; score=vec2(0); light=vec4(0); ivec2 e=ivec2(gl_FragCoord.xy)*3; int row=3*int((p.t.z+23.)/24.);
 for(int y=0;y<3;y++) for(int x=0;x<3;x++){ ivec2 s=e+ivec2(x,y); if(any(greaterThanEqual((vec2(s)+.5)*8.,p.t.zw))) continue; highp uvec4 q=q_.block[s.y*row+s.x]; if(q.w==0u) continue; vec2 m=unpackUnorm2x16(q.y); vec3 nm=vec3(unpackUnorm2x16(q.x),m.x), om=vec3(m.y,unpackUnorm2x16(q.z)); dd[cu]=uintBitsToFloat(q.w); vn[cu]=nm; vv[cu]=om; cu++; highp vec3 a=om*om,b1=nm*nm,r=nm-om; P+=a; Q+=b1; pp+=dot(a,a); qq+=dot(b1,b1); pq+=dot(a,b1); x0+=dot(r,r); }
 uvec2 zo=uvec2((p.t.zw+23.)/24.); uint here=zo.x*uint(gl_FragCoord.y)+uint(gl_FragCoord.x), w0=zo.x*zo.y*10u+here; // what the cell remembers: how much it changes, the frames the camera has been stopped and whether it asks for light (history.vert looks at that of its neighbors)
 if(cu<2){ q_.block[w0].z=0u; if(HITS==1) q_.block[w0].w=0u; return; } highp float n=1./float(cu); highp vec4 L=vec4(0); float measure=0.;
 // The light: new = stored × g + b, with one factor for the three colors and one addition for each. The factor comes from comparing the contrast before with the one now, and not from fitting a line: noise ruins it. The addition, from making the averages match
 if(LIGHT>0){ P*=n; Q*=n; highp float s2=PLAIN*dot(P,P), gm=pq/max(pp,1e-6), g=clamp(sqrt((max(qq*n-dot(Q,Q),0.)+s2*gm*gm+1e-9)/(max(pp*n-dot(P,P),0.)+s2+1e-9)),.0625,16.), x1=0.,worst=0.; highp vec3 b=Q-g*P; for(int i=0;i<cu;i++){ highp vec3 r=vn[i]-sqrt(max(vv[i]*vv[i]*g+b,vec3(0))),r0=vn[i]-vv[i]; highp float x=dot(r,r); x1+=x; worst+=step(dot(r0,r0)+1.8e-4,x); }
  // The pairs vote: if the calculation makes more than one of every five worse, it is not the light. Without this, something very bright entering a dark cell decided alone, and the dark part came out black (Mario's cap)
  float trusts=smoothstep(.5,.25,(x1*n+1.15e-5)/(x0*n+1.15e-5))*smoothstep(.4,.2,worst*n); vec3 l=abs(log2((Q+4e-4)/(P+4e-4))); measure=.5*trusts*abs(log2((Q.r+Q.g+Q.b+1e-3)/(P.r+P.g+P.b+1e-3))); if(.5*trusts*max(l.r,max(l.g,l.b))>MUTE) L=vec4(b,g-1.)*trusts; } // 1.15e-5: half a level of 255 of error, in the three channels
 // Is it alive or does it repeat? The jitter returns to the same spot every four frames. What is still looks the same then, no matter how much it flickers in between (a ledge thinner than a sample is hit one time and missed the next); what moves or changes light does not. For each zone and spot four sums of its samples are stored, three with the signs changed, and compared with those of the previous time
 vec4 fi=vec4(0); float md=0.; for(int i=0;i<cu;i++){ float l=vn[i].r+vn[i].g+vn[i].b; fi+=vec4(l,(i&1)==0?l:-l,(i&2)==0?l:-l,((i*5+1)&4)==0?l:-l); md+=dd[i]; }
 uint w=zo.x*zo.y*(11u+(EIGHT!=0?uint(p.pu[0].z):(p.j.x>0.?1u:0u)+(p.j.y>0.?2u:0u)))+here;
 vec4 u=p.pu*vec4(.3,.7,.5,1.); vec2 dq=(u.xy/u.w-vec2(.3,.7))*p.t.zw; highp uint stillness=p.j.w>0.&&dot(dq,dq)<1e-4?min(q_.block[w0].y,99u)+1u:0u; q_.block[w0].y=stillness; // frames the camera has been stopped. Until the fifth there is nothing to compare with: what was stored belonged to another place
 vec4 an=uintBitsToFloat(q_.block[w]); q_.block[w]=floatBitsToUint(fi); float cl=abs(log2(max(fi.x,1e-3)/max(an.x,1e-3))); an=(an-fi)*16.; float gets=dot(an,an)*.0556/md, pr=stillness>(EIGHT!=0?uint(p.pu[1].z):4u)?uintBitsToFloat(q_.block[w0].x)*.7:0.; gets=max(gets,pr>=0.?min(pr,1.5):0.); if(stillness<WAIT) gets=LIVE1; q_.block[w0].x=floatBitsToUint(gets); // and it takes a few frames to consider it still: four sums can match by chance
 float alive=smoothstep(LIVE1,LIVE2,gets); if(LIGHT>0&&cl<.5*measure) L=vec4(0); // if the zone's light has not changed since the previous time, what fails is something else
 highp float t=0.,sp=0.,sn=.003*float(cu);
 for(int i=0;i<cu;i++){ vec3 r=(vn[i]-(LIGHT==0?vv[i]:sqrt(max(vv[i]*vv[i]*(1.+L.a)+L.rgb,vec3(0)))))*16.; float x=dot(r,r); t+=min(x*.667/dd[i],CAP); if(HITS==1){ sp+=min(x,3.); sn+=min((dd[i]-.1)*.771,3.); } }
 q_.block[w0].z=LIGHT>0&&L!=vec4(0)?1u:0u; if(LIGHT>0&&L!=vec4(0)) { highp uint k1=atomicAdd(b.n[6],1u); q_.block[zo.x*zo.y*9u+k1]=uvec4(uvec2(gl_FragCoord.xy),0,0); } if(STATS>0) atomicAdd(b.n[9],uint(t*n*16.)); t*=n; if(stillness<WAIT) { alive=1.; if(stillness>0u||p.j.w<=0.) t=min(t,UNKNOWN); } light=L; score.r=mix(min(t,.2),stillness>=WAIT?max(t,LITTLE):t,alive);
 if(HITS==1){ highp vec2 s=vec2(sp,sn)*n, o=.5*unpackHalf2x16(q_.block[w0].w); if(p.j.w>0.&&o.x<9.&&o.y<9.) s+=o; q_.block[w0].w=packHalf2x16(s); score.g=min(s.x/s.y,16.); } // more than 9 is impossible: it is uninitialized memory, if the piece is turned on with the game open
}
