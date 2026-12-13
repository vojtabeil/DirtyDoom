// Wear (scene3d/wear.cpp, scene3d/weather.cpp): what weather and neglect have
// left on the map's surfaces, all on the texel grid of Doom's one-unit texels.
// - FEATURE_WINDOW_STREAKS: rain runs down the wall below a window from its
//   sill, column by column to ragged ends, darkest at the sill; rusty on
//   metal. They darken further while it rains.
// - Under the sky, while it rains (c.up.w), the ground lies wet in steps
//   baked per map cell (weather.cpp bakeWetness, in the floor light's alpha):
//   nearly dry in the lee of walls, soaked at the foot of walls facing the
//   rain, patches damp, wet and soaked between, puddles darkest. Without the
//   bake, patches of puddles. Walls a little, most near their feet. Where rain blew in through a
//   broken pane the sill and floor in front of it are wet. Darkening only:
//   damp, never glossy.
// - Leaks while it rains: a crack in the ceiling, damp round it, and a
//   small puddle on the floor below.
// - Worn plates (Game_WornPlate): plain metal plates marked by use, see
//   plateGrime. Not weather: they stay as they are.
// Records follow the sector entries in sectorInfo from c.right.w: per
// sector (first record, count, -, seed), then two entries a record:
//   1 streak: (1, line*2+side, sill height, amount; negative: rust), (a, b)
//   3 wet patch: (3, depth in, -, amount), (a, b) along the room's side
//   4 ceiling crack: (4, center, reach), (seed, -, -, -)
//   5 puddle: (5, center, radius), (seed, -, -, amount)
// [personal] Autodetail (scene3d/autodetail.cpp):
//   6 grime: (6, amount, wall band height, floor reach), (seed, -, -, -)
//   7 waterline: (7, band height, amount, -), (tint rgb, seed)
//   8 soot: (8, x, y, z), (radius, amount, seed, -)
//   9 blood: (9, x, y, radius), (seed, amount, -, -)
//   10-19 wall marks (scene3d/autodetail_marks.cpp): (kind, line*2+side,
//     left edge in the wall's u, bottom z), (width, height, seed + shape
//     * 65536, amount); 17 tally marks, 18 chipped paint, 19 dents;
//     10 scrapes, 11 claws, 12 scuffs, 13 bullet pocks, 14 cracks (seed
//     bits: 1 from the top, 2 from the right, 4 glowing), 15 rust (amount
//     < 0: water), 16 blood smear (seed bit 1: a drag mark).
// [personal] The sector head's w also carries the flesh layer (fleshContext).
// Part of world.frag, which declares the resources these read.
struct Wear { float wet,streak;bool rust;float crack,grime,soot,blood;vec4 stain; };
float wearHash(ivec2 p,uint seed) {return float(tileHash(p,seed)&0xffffu)/65535.0;}
float wearNoise(vec2 p,float cell,uint seed) {
    vec2 g=p/cell;ivec2 i=ivec2(floor(g));vec2 f=fract(g);f=f*f*(3.0-2.0*f);
    return mix(mix(wearHash(i,seed),wearHash(i+ivec2(1,0),seed),f.x),mix(wearHash(i+ivec2(0,1),seed),wearHash(i+ivec2(1,1),seed),f.x),f.y);
}
// A rain streak's darkness at a wall texel: column (along the wall from
// the window's edge, len wide) and depth below the sill. Columns run in
// groups of three to their own lengths, a few texels missing on the way.
float streakAt(float along,float len,float depth,float below,uint seed) {
    if(along<0.0||along>len||depth<0.0) return 0.0;
    int column=int(floor(along)),row=int(floor(depth));
    float own=wearHash(ivec2(column,0),seed),group=wearHash(ivec2(column/3,1),seed);
    float reach=4.0+below*(0.2+0.8*mix(group,own,0.35)*mix(group,own,0.35));
    if(min(along,len-along)<3.0) reach*=0.5;
    if(depth<2.0) return 0.8; // The drip line just under the sill.
    if(depth>reach||wearHash(ivec2(column,row),seed^0x68bc21ebu)<0.12) return 0.0;
    return pow(1.0-depth/reach,0.7)*(0.55+0.45*own);
}
float segmentDistance(vec2 p,vec2 a,vec2 b) {
    vec2 ab=b-a;float t=clamp(dot(p-a,ab)/max(dot(ab,ab),1e-4),0.0,1.0);
    return length(p-a-ab*t);
}
// A ceiling crack at a texel t: three branches from the center, each four
// steps turning as they go and thinning, about a texel wide; damp in a
// ragged patch round the center. Returns (crack, damp).
vec2 crackAt(vec2 t,vec2 center,float reach,uint seed) {
    float r=length(t-center);
    if(r>reach+2.0) return vec2(0.0);
    float crack=0.0,start=wearHash(ivec2(0,0),seed)*6.2831853;
    for(int branch=0;branch<3;++branch) {
        float angle=start+float(branch)*2.0944+(wearHash(ivec2(branch,1),seed)-0.5)*1.2,width=0.65;
        vec2 p=center;
        for(int step=0;step<4;++step) {
            angle+=(wearHash(ivec2(branch,step+2),seed)-0.5)*1.5;
            vec2 q=p+vec2(cos(angle),sin(angle))*reach*0.25*(0.7+0.6*wearHash(ivec2(branch,step+8),seed));
            if(segmentDistance(t,p,q)<width) crack=max(crack,1.0-0.15*float(step));
            p=q;width*=0.85;
        }
    }
    float limit=reach*0.5*(0.7+0.6*wearNoise(t,6.0,seed^0x9e3779b9u));
    return vec2(crack,r<limit?0.7:0.0);
}
// The baked wetness at a ground texel (-1: none baked), each texel reading
// a cell up to half a cell off, so the steps meet in ragged whole texels.
float bakedWetness(vec2 t) {
    ivec2 size=textureSize(flatLight,0),layer=max(size/ivec2(1,4),ivec2(1));
    vec2 jitter=vec2(wearHash(ivec2(t),0x2545f491u),wearHash(ivec2(t),0x7f4a7c15u))-0.5;
    ivec2 cell=clamp(ivec2(floor((t-c.map.xy)*c.map.z+jitter)),ivec2(0),layer-1);
    float a=texelFetch(flatLight,cell,0).a;
    return a>0.0?(a*255.0-1.0)/254.0:-1.0;
}
// [personal] Autodetail shapes, all in whole texels and thirds like the rest of wear.
float adThirds(float v) {return round(saturate(v)*3.0)/3.0;}
// Soot over a fire: strongest above the flame, fading out and down, ragged.
float adSoot(vec3 t,vec4 a,vec4 b) {
    vec3 d=t-a.yzw;
    if(d.z<-b.x*0.3) return 0.0;
    float r=length(vec3(d.xy,d.z*(d.z>0.0?0.55:1.6)));
    float reach=b.x*(0.75+0.5*wearNoise(t.xy+t.z,6.0,uint(b.z)*0x9e3779b9u+5u));
    return r<reach?adThirds(b.y*pow(1.0-r/reach,0.8)):0.0;
}
// [personal] Wall marks (scene3d/autodetail_marks.cpp), kinds 10-19, each on
// one wall side (line*2+side, from vStatic) at fixed texels: q is the texel
// inside the mark, x along the wall's u (texture) coordinate from its left
// edge, y up from its bottom; w by h texels; v the record's shape and flags.
// What they leave, in thirds; markKind keeps kind*32+shape for the debug view.
float markDark=0.0,markLight=0.0,markGlow=0.0;vec4 markTint=vec4(0.0);uint markKind=0u;
float markHash(int x,int y,uint seed) {return wearHash(ivec2(x,y),seed);}
void markOut(uint tag,float dark,float light,float amount) {
    dark=adThirds(dark*amount);light=adThirds(light*amount);
    if(dark>markDark) {markDark=dark;markKind=tag;}
    if(light>markLight) {markLight=light;markKind=tag;}
}
void markStain(uint tag,vec3 tint,float v) {
    v=adThirds(v);
    if(v>markTint.a) {markTint=vec4(tint,v);markKind=tag;}
}
bool markStroke(vec2 t,vec2 a,vec2 b,float width) {return segmentDistance(t,a,b)<width;}
// 10: scrapes in seven shapes (v & 7): 0 parallel scrapes, 1 one long gouge,
// 2 a chaotic cluster, 3 cross-hatching, 4 door-swing arcs, 5 a zig-zag, 6 a
// tool's bright sheen. Flags: 8 dark (bright for gouges and zig-zags; never
// for sheens), 16
// two texels deep, 32 the rim on the other side. Lines are one texel wide
// with a rim texel beside them, ends fading.
void markScrape(ivec2 q,int w,int h,uint s,uint v,float amount) {
    uint shape=v&7u;
    bool bright=(v&8u)==0u,deep=(v&16u)!=0u,below=(v&32u)!=0u;
    if(shape==1u||shape==5u) bright=!bright;
    if(shape==6u) bright=true; // A sheen is always bare metal.
    vec2 t=vec2(q)+0.5;
    float core=0.0,rim=0.0;
    if(shape==0u||shape==1u||shape==6u) {
        int sp=markHash(1,0,s)<0.6?3:4,n=shape==0u?min(2+int(markHash(0,0,s)*4.99),max((h-1)/sp,1)):1;
        float m=(shape==6u?0.06:0.1+0.3*markHash(2,0,s))*(markHash(3,0,s)<0.5?-1.0:1.0);
        m=sign(m)*min(abs(m),max(float(h-n*sp-1),0.0)/float(w));
        float wave=shape==6u?0.0:markHash(6,0,s)*(shape==1u?1.3:0.6),freq=0.25+0.35*markHash(7,0,s);
        for(int i=0;i<n;++i) {
            int x0=int(markHash(i,3,s)*float(w)*(shape==0u?0.35:0.15)),x1=w-int(markHash(i,4,s)*float(w)*(shape==0u?0.35:0.15));
            if(q.x<x0||q.x>=x1) continue;
            float base=float(h)*0.5+(float(i)-float(n-1)*0.5)*float(sp)-m*float(w)*0.5;
            int y=int(floor(base+m*(float(q.x)+0.5)+wave*sin(float(q.x)*freq+float(i)*2.1)));
            float end=min(float(q.x-x0),float(x1-1-q.x));
            float fade=end<1.0?0.34:end<3.0?0.67:1.0;
            int thick=(deep||shape==1u)&&end>=3.0&&float(q.x-x0)>float(x1-x0)*0.2&&float(q.x-x0)<float(x1-x0)*0.8?2:1;
            if(shape==1u&&!deep) thick=end>=4.0?2:1;
            if(q.y>=y&&q.y<y+thick&&markHash(q.x,q.y,s^0x68bc21ebu)>(shape==6u?0.06:0.12)) core=max(core,fade*(shape==6u||markHash(i,5,s)>0.4?1.0:0.67));
            else if(q.y==(below?y-1:y+thick)) rim=max(rim,fade);
            else if(shape==6u&&q.y==(below?y+thick:y-1)) rim=max(rim,fade*0.67);
        }
    } else if(shape==2u) {
        int n=5+int(markHash(0,0,s)*4.99);
        for(int i=0;i<n;++i) {
            vec2 c=vec2(1.0+markHash(i,1,s)*float(w-2),1.0+markHash(i,2,s)*float(h-2));
            float a=markHash(i,3,s)*3.14159265,l=2.0+markHash(i,4,s)*5.0;
            vec2 d=vec2(cos(a),sin(a))*l*0.5;
            if(markStroke(t,c-d,c+d,0.5)) core=max(core,markHash(i,5,s)<0.5?1.0:0.67);
        }
    } else if(shape==3u) {
        vec2 c=vec2(w,h)*0.5;
        float e=length((t-c)/max(c,vec2(1.0)));
        if(e<1.0-0.3*markHash(q.x,q.y,s^0x2545f491u)) {
            int sp=4+int(markHash(1,0,s)*1.99);
            float k1=0.5+0.5*markHash(2,0,s),k2=-k1*(0.7+0.5*markHash(3,0,s));
            int u1=int(floor(float(q.x)-k1*float(q.y)+markHash(4,0,s)*8.0)),u2=int(floor(float(q.x)-k2*float(q.y)+markHash(5,0,s)*8.0));
            bool on=((u1%sp)+sp)%sp==0||((u2%sp)+sp)%sp==0;
            if(on&&markHash(q.x,q.y,s^0x68bc21ebu)>0.15) core=e<0.6?1.0:0.67;
        }
    } else if(shape==4u) {
        int n=2+int(markHash(0,0,s)*1.99),sp=2+int(markHash(1,0,s)*1.99);
        vec2 c=vec2(float(w)*(0.35+0.3*markHash(2,0,s)),-float(h)*0.35*markHash(3,0,s));
        float r0=float(h)-c.y-1.5,d=length(t-c);
        for(int i=0;i<n;++i) {
            float r=r0-float(i*sp);
            if(abs(d-r)<0.5&&markHash(q.x,q.y,s^0x68bc21ebu)>0.12) core=max(core,i==0?1.0:0.67);
            else if(abs(d-(below?r+1.0:r-1.0))<0.5) rim=max(rim,0.67);
        }
    } else if(shape==5u) {
        int p=3+int(markHash(0,0,s)*3.99),k=q.x/p;
        for(int j=k-1;j<=k+1;++j) {
            vec2 a=vec2(float(j*p),j%2==0?1.5:float(h)-1.5),b=vec2(float((j+1)*p),(j+1)%2==0?1.5:float(h)-1.5);
            a.y+=(markHash(j,1,s)-0.5)*2.0;b.y+=(markHash(j+1,1,s)-0.5)*2.0;
            if(markStroke(t,a,b,0.55)) core=max(core,q.x<2||q.x>w-3?0.67:1.0);
        }
    }
    if(core>0.0) rim=0.0;
    if(bright) markOut(320u+shape,rim*0.34,core,amount);
    else markOut(320u+shape,core,rim*0.34,amount);
}
// 11: claw gouges: v & 3 strokes beyond two, steep and bent, two texels deep
// in the middle; 4 torn out at the lower end, 8 burned (dark halo, hell), 16
// the light rim on the left.
void markClaw(ivec2 q,int w,int h,uint s,uint v,float amount) {
    int n=2+int(v&3u),sp=min(3+int(markHash(1,0,s)*2.99),max((w-4)/max(n-1,1),2));
    bool torn=(v&4u)!=0u,burned=(v&8u)!=0u,left=(v&16u)!=0u;
    float k=(markHash(2,0,s)-0.5)*0.8,bend=(markHash(3,0,s)-0.5)*4.0;
    float dark=0.0,light=0.0;
    for(int i=0;i<n;++i) {
        int y0=int(markHash(i,5,s)*float(h)*0.25),y1=h-int(markHash(i,6,s)*float(h)*0.25);
        if(q.y<y0||q.y>=y1) continue;
        float t=(float(q.y-y0)+0.5)/float(y1-y0);
        float xc=float(w)*0.5+(float(i)-float(n-1)*0.5)*float(sp)+(float(q.y)-float(h)*0.5)*k+bend*(t-0.5)*(t-0.5)*4.0-bend;
        int x=int(floor(xc)),thick=t>0.25&&t<0.7?2:1;
        if(torn&&t<0.18) {thick=3;x-=1;} // The lower end: the claw tore out.
        if(q.x>=x&&q.x<x+thick) dark=max(dark,(t<0.12&&!torn)||t>0.88?0.67:1.0);
        else if(burned&&(q.x==x-1||q.x==x+thick)) dark=max(dark,0.34);
        else if(q.x==(left?x-1:x+thick)) light=max(light,0.34);
    }
    markOut(burned?353u:352u,dark,light,amount);
}
// 12: scuffs: 0 boot dashes along texel rows thinning with height, 1 a
// wavering drag line along the foot of the wall, 2 small heel arcs.
void markScuff(ivec2 q,int w,int h,uint s,uint v,float amount) {
    float dark=0.0;
    if(v==1u) {
        int yc=1+int(wearNoise(vec2(float(q.x),0.0),9.0,s)*2.99);
        float end=min(float(q.x),float(w-1-q.x));
        if(markHash(q.x,0,s^0x1b873593u)>0.1) {
            if(q.y==yc) dark=end<4.0?0.34:0.67;
            else if(abs(q.y-yc)==1&&markHash(q.x,q.y,s)<0.35) dark=0.34;
        }
    } else if(v==2u) {
        int n=3+int(markHash(0,0,s)*2.99);
        vec2 t=vec2(q)+0.5;
        for(int i=0;i<n;++i) {
            vec2 c=vec2(2.0+markHash(i,1,s)*float(w-4),markHash(i,2,s)*float(h)*0.5);
            float r=2.0+markHash(i,3,s)*2.0;
            if(t.y>=c.y&&abs(length(t-c)-r)<0.5) dark=max(dark,markHash(i,4,s)<0.5?0.67:0.34);
        }
    } else {
        float chance=0.5*(1.0-float(q.y)/float(h));
        if(q.x<3||q.x>w-4) chance*=0.5;
        int seg=(q.x+int(markHash(0,q.y,s)*7.0))/(3+int(markHash(1,q.y,s)*4.0));
        if(markHash(seg,q.y,s^0x85ebca6bu)<chance&&markHash(q.x,q.y,s^0xc2b2ae35u)>0.15) dark=markHash(seg,q.y,s^0x27d4eb2fu)<0.3?0.67:0.34;
        int line=2+int(markHash(4,0,s)*3.0);
        if(markHash(5,0,s)<0.5&&q.y==line&&q.x>w/6&&q.x<w-w/5&&markHash(q.x,0,s^0x1b873593u)>0.1) dark=max(dark,0.67);
    }
    markOut(384u+v,dark,0.0,amount);
}
// 13: bullet pocks: small dark pits with a light rim over each and a shadow
// texel under it; 1 a wide spray of single pits, 2 a tight burst.
void markBullets(ivec2 q,int w,int h,uint s,uint v,float amount) {
    int n=v==1u?7+int(markHash(0,0,s)*5.99):v==2u?4+int(markHash(0,0,s)*3.99):3+int(markHash(0,0,s)*5.99);
    float dark=0.0,light=0.0;
    for(int i=0;i<n;++i) {
        ivec2 p=ivec2(1+int(markHash(i,1,s)*float(w-3)),1+int(markHash(i,2,s)*float(h-3)));
        int size=v!=1u&&markHash(i,3,s)<0.3?2:1;
        ivec2 d=q-p;
        if(d.x<0||d.x>=size) {if(d.x==-1&&d.y>=0&&d.y<size) light=max(light,0.34);continue;}
        if(d.y>=0&&d.y<size) dark=1.0;
        else if(d.y==size) light=max(light,v==1u?0.34:0.67);
        else if(d.y==-1) dark=max(dark,0.34);
    }
    markOut(416u+v,dark,light,amount);
}
// 14: a crack from a corner of the wall (bits: 1 top, 2 right), a main run
// of five turning steps thinning out and a fork; 4: it glows like lava.
void markCrack(ivec2 q,int w,int h,uint s,float amount) {
    bool top=(s&1u)!=0u,right=(s&2u)!=0u,glow=(s&4u)!=0u;
    vec2 t=vec2(q)+0.5,start=vec2(right?float(w)-0.5:0.5,top?float(h)-0.5:0.5);
    float angle=(top?-1.0:1.0)*(0.75+0.5*markHash(0,0,s));
    if(right) angle=3.14159265-angle;
    float reach=length(vec2(w,h))*0.85,crack=0.0;
    vec2 p=start,fork=start;float forkAngle=angle;
    for(int step=0;step<5;++step) {
        angle+=(markHash(step,1,s)-0.5)*1.1;
        vec2 next=p+vec2(cos(angle),sin(angle))*reach*0.2*(0.7+0.6*markHash(step,2,s));
        if(segmentDistance(t,p,next)<(step<2?0.7:0.5)) crack=max(crack,1.0-0.12*float(step));
        if(step==1) {fork=next;forkAngle=angle+(markHash(9,0,s)<0.5?-0.8:0.8);}
        p=next;
    }
    p=fork;
    for(int step=0;step<3;++step) {
        forkAngle+=(markHash(step,3,s)-0.5)*1.2;
        vec2 next=p+vec2(cos(forkAngle),sin(forkAngle))*reach*0.14;
        if(segmentDistance(t,p,next)<0.5) crack=max(crack,0.67-0.1*float(step));
        p=next;
    }
    if(crack<=0.0) return;
    if(glow&&crack>0.75) {markGlow=max(markGlow,adThirds(crack*min(amount*1.4,1.0)));markKind=449u;}
    else markOut(448u,crack,0.0,amount);
}
// 15: rust (amount > 0) or water (< 0) running down from the top of the
// mark in columns of their own lengths, a stained line along the top.
void markRust(ivec2 q,int w,int h,uint s,float amount) {
    int depth=h-1-q.y;
    float v=0.0;
    if(depth==0&&markHash(q.x,0,s^0x9e3779b9u)>0.2) v=0.67;
    float own=markHash(q.x,1,s),group=markHash(q.x/2,2,s);
    float run=float(h)*(0.2+0.8*mix(group,own,0.4)*mix(group,own,0.4));
    if(group<0.6&&float(depth)<run&&markHash(q.x,q.y,s^0x68bc21ebu)>0.1) v=max(v,depth<2?1.0:0.9*(1.0-float(depth)/run)+0.1);
    if(v>0.0) markStain(480u,amount<0.0?vec3(0.56,0.56,0.52):vec3(0.74,0.46,0.3),v*abs(amount));
}
// 16: blood (bit 1: a drag mark low along the wall, fading out; else a hand
// smear: a palm with fingers and streaks drawn down from it).
void markBlood(ivec2 q,int w,int h,uint s,float amount) {
    float v=0.0;
    if((s&1u)!=0u) {
        float along=float(q.x)/float(w);
        if((s&2u)!=0u) along=1.0-along;
        float mid=float(h)*0.5+(wearNoise(vec2(float(q.x),0.0),6.0,s)-0.5)*2.0,thick=1.0+1.4*(1.0-along);
        if(abs(float(q.y)+0.5-mid)<thick&&markHash(q.x,q.y,s^0x85ebca6bu)>along*0.6) v=along<0.5?1.0:0.67;
    } else {
        vec2 palm=vec2(float(w)*0.5,float(h)-6.0),d=vec2(q)+0.5-palm;
        if(length(d/vec2(3.2,3.0))<1.0) v=1.0;
        else if(q.y>=int(palm.y)+2&&q.y<h&&(q.x==int(palm.x)-3||q.x==int(palm.x)-1||q.x==int(palm.x)+1||q.x==int(palm.x)+3)&&float(q.y)<palm.y+3.0+markHash(q.x,0,s)*2.5) v=0.67;
        else if(abs(d.x)<3.0&&float(q.y)<palm.y) {
            float run=float(h-6)*(0.3+0.7*markHash(q.x,4,s));
            if(palm.y-float(q.y)<run) v=palm.y-float(q.y)<run*0.5?0.67:0.34;
        }
    }
    if(v>0.0) markStain(512u,vec3(0.5,0.12,0.09),v*amount);
}
// 17: tally marks: v & 3 groups of four strokes struck through, then
// (v >> 2) & 3 strokes more; 16: scratched bright.
void markTally(ivec2 q,int w,int h,uint s,uint v,float amount) {
    int groups=int(v&3u),extra=int((v>>2)&3u);
    float lean=(markHash(0,0,s)-0.5)*0.3;
    vec2 t=vec2(q)+0.5;
    float core=0.0;
    for(int g=0;g<groups;++g) {
        float x0=1.5+float(g*12);
        for(int j=0;j<4;++j) {
            float x=x0+float(j*2)+(markHash(g*4+j,1,s)-0.5);
            if(markStroke(t,vec2(x,1.5),vec2(x+lean*float(h),float(h)-1.5-markHash(g*4+j,2,s)),0.5)) core=1.0;
        }
        if(markStroke(t,vec2(x0-1.0,2.5+markHash(g,3,s)),vec2(x0+7.5,float(h)-2.5-markHash(g,4,s)),0.5)) core=max(core,0.67);
    }
    for(int j=0;j<extra;++j) {
        float x=1.5+float(groups*12+j*2);
        if(markStroke(t,vec2(x,1.5),vec2(x+lean*float(h),float(h)-1.5),0.5)) core=1.0;
    }
    if(core<=0.0||markHash(q.x,q.y,s^0x68bc21ebu)<0.1) return;
    if((v&16u)!=0u) markOut(544u,0.0,core,amount);
    else markOut(544u,core,0.0,amount);
}
// 18: chipped paint: ragged patches showing the layer under it (v & 1:
// lighter, else darker), a shadow texel under each patch's upper edge.
bool markChipAt(vec2 t,vec2 c,uint s) {
    float e=length((t-c)/max(c,vec2(1.0)));
    return 0.6*wearNoise(t,3.5,s)+0.4*wearNoise(t,1.7,s^0x1b873593u)>0.3+0.55*e;
}
void markChip(ivec2 q,int w,int h,uint s,uint v,float amount) {
    vec2 c=vec2(w,h)*0.5,t=vec2(q)+0.5;
    if(!markChipAt(t,c,s)) return;
    bool edge=!markChipAt(t+vec2(0,1),c,s);
    if(edge) markOut(576u+(v&1u),0.67,0.0,amount);
    else if((v&1u)!=0u) markOut(577u,0.0,0.67,amount);
    else markOut(576u,0.67,0.0,amount);
}
// 19: dents: v & 1 0 a round dent (dark core, its upper inside in shadow,
// lower inside lit, a raised lit rim), 1 a star of short gouges round a
// pit; 2 lit from the other side.
void markDent(ivec2 q,int w,int h,uint s,uint v,float amount) {
    vec2 c=vec2(w,h)*0.5,t=vec2(q)+0.5,d=t-c;
    float r=float(w)*0.5-1.0,dist=length(d);
    float dark=0.0,light=0.0;
    if((v&1u)==0u) {
        vec2 lit=normalize(vec2((v&2u)!=0u?0.5:-0.5,-1.0));
        float side=dot(d/max(dist,0.01),lit),rag=markHash(q.x,q.y,s)*0.2;
        if(dist<r*(0.3+rag)) dark=dist<r*0.15?1.0:0.67;
        else if(dist<r*(0.75+rag)) {if(side>0.5) light=0.67;else if(side<-0.5) dark=0.34;}
        else if(dist<r*(1.0+rag)&&side<-0.3) light=0.34;
    } else {
        if(abs(d.x)<1.0&&abs(d.y)<1.0) dark=1.0;
        int n=5+int(markHash(0,0,s)*3.99);
        for(int i=0;i<n;++i) {
            float a=(float(i)+markHash(i,1,s)*0.6)*6.2831853/float(n),l=r*(0.5+0.5*markHash(i,2,s));
            vec2 e=c+vec2(cos(a),sin(a))*l;
            if(markStroke(t,c,e,0.5)) dark=max(dark,length(t-c)<l*0.6?0.67:0.34);
            else if(length(t-e-vec2(cos(a),sin(a)))<0.6) light=max(light,0.34);
        }
    }
    markOut(608u+(v&1u),dark,light,amount);
}
void wallMark(uint kind,ivec2 texel,vec4 a,vec4 b) {
    ivec2 q=texel-ivec2(int(a.z),int(a.w));
    int w=int(b.x),h=int(b.y);
    // Every shape stays inside its record's box (and boxes stay small).
    if(w<1||h<1||w>96||h>96||q.x<0||q.y<0||q.x>=w||q.y>=h) return;
    uint raw=uint(b.z),s=raw&0xffffu,v=raw>>16,mixed=s*0x9e3779b9u+kind;
    if(kind==10u) markScrape(q,w,h,mixed,v,b.w);
    else if(kind==11u) markClaw(q,w,h,mixed,v,b.w);
    else if(kind==12u) markScuff(q,w,h,mixed,v,b.w);
    else if(kind==13u) markBullets(q,w,h,mixed,v,b.w);
    else if(kind==14u) markCrack(q,w,h,(s&7u)|(mixed&~7u),b.w);
    else if(kind==15u) markRust(q,w,h,mixed,b.w);
    else if(kind==16u) markBlood(q,w,h,(s&3u)|(mixed&~3u),b.w);
    else if(kind==17u) markTally(q,w,h,mixed,v,b.w);
    else if(kind==18u) markChip(q,w,h,mixed,v,b.w);
    else if(kind==19u) markDent(q,w,h,mixed,v,b.w);
}
// Debug: a colour per kind, and per shape within it.
vec3 markDebugColor(uint tag) {
    uint kind=tag>>5,shape=tag&31u;
    if(kind==10u) {
        const vec3 scrape[7]=vec3[7](vec3(1,0.55,0),vec3(1,0.2,0),vec3(1,0.85,0.2),vec3(1,0.6,0.6),vec3(0.8,0.55,1),vec3(1,1,0.45),vec3(0.7,1,1));
        return scrape[min(shape,6u)];
    }
    if(kind==11u) return shape==1u?vec3(0.1,0.2,0.85):vec3(0.3,0.8,1);
    if(kind==12u) return shape==1u?vec3(0.3,0.7,0):shape==2u?vec3(0.8,1,0.5):vec3(0.6,1,0);
    if(kind==13u) return shape==1u?vec3(0.75):shape==2u?vec3(1,0.85,0.85):vec3(1);
    if(kind==14u) return shape==1u?vec3(1,0.3,0.7):vec3(0,1,0.3);
    if(kind==15u) return vec3(0,0.45,0.45);
    if(kind==16u) return vec3(1,0,0.5);
    if(kind==17u) return vec3(0.15,0.15,1);
    if(kind==18u) return shape==1u?vec3(0.4,1,0.7):vec3(0.2,0.5,0.35);
    return shape==1u?vec3(0.9,0.2,0.5):vec3(1,0.45,0.85);
}
// [personal] The dirt field (autodetail.cpp autoDetailDirtCode): grime,
// stains and filth over every floor, wall and ceiling texel, no records.
// Features sit on a jittered world cell grid (floors 80, walls 56, ceilings
// 96 texels); each cell's hash, seeded by the map, decides whether it has
// one and generates its shape procedurally (noise blobs, rings, random
// walks, drips, trails, speckle, rays, with sizes, aspect, rotation,
// roughness, steps and turns of its own), so none repeats. The context
// chooses where and what: the sector's theme (tech, corrupted, hell),
// traffic (doors, switches, lifts, teleporters), damp and heat (liquids,
// lava beside it), light level (dark rooms dirtier), open sky, the height
// on the wall (hand height, the foot, under the ceiling), the distance to
// walls and corners on floors, and the surface (drips run down walls).
// Sector code (sector head z): level*100 (8 bits), theme (2), liquid floor,
// damp, hot, traffic (2), map seed (9 bits).
float dirtDark=0.0,dirtLight=0.0;vec4 dirtTint=vec4(0.0);uint dirtFam=0u;
const uint DM_GRIME=0u,DM_OIL=1u,DM_RUST=2u,DM_WATER=3u,DM_MOULD=4u,DM_DUST=5u,DM_SCUFF=6u,DM_CRACK=7u,
           DM_SOOT=8u,DM_ASH=9u,DM_FLESH=10u,DM_GORE=11u,DM_BILE=12u,DM_VEIN=13u,DM_SCORCH=14u,DM_COUNT=15u;
struct DirtCtx { float level,light,above,below,edge,hell;uint surf,traffic;bool damp,hot,outdoor; };
float dirtHash(uint a,uint b,uint seed) {return float(tileHash(ivec2(int(a),int(b)),seed)&0xffffu)/65535.0;}
void dirtPut(uint fam,float v,float strength) {
    v=adThirds(v*strength);
    if(v<=0.0) return;
    // How each material marks the texel: darker, lighter, or its own colour.
    if(fam==DM_GRIME||fam==DM_OIL||fam==DM_SCUFF||fam==DM_CRACK||fam==DM_SOOT||fam==DM_SCORCH) {if(v>dirtDark){dirtDark=v;dirtFam=fam;}return;}
    if(fam==DM_DUST||fam==DM_ASH) {if(v>dirtLight){dirtLight=v;dirtFam=fam;}return;}
    vec3 tint=fam==DM_RUST?vec3(0.74,0.46,0.3):fam==DM_WATER?vec3(0.62,0.6,0.54):fam==DM_MOULD?vec3(0.55,0.64,0.4):
              fam==DM_FLESH?vec3(0.7,0.34,0.32):fam==DM_GORE?vec3(0.42,0.1,0.07):fam==DM_BILE?vec3(0.8,0.84,0.36):vec3(0.55,0.08,0.12);
    if(v>dirtTint.a) {dirtTint=vec4(tint,v);dirtFam=fam;}
}
// Generators, all in texels around a feature centre c of radius r.
float genBlob(vec2 t,vec2 c,float r,uint h,out float e) {
    float a=dirtHash(1u,0u,h)*3.14159265,asp=0.45+0.55*dirtHash(2u,0u,h);
    vec2 d=t-c;d=vec2(d.x*cos(a)+d.y*sin(a),-d.x*sin(a)+d.y*cos(a));
    float freq=max(2.0,r*(0.25+0.35*dirtHash(3u,0u,h))),rough=0.35+0.6*dirtHash(4u,0u,h);
    e=length(d/vec2(r,r*asp))+(wearNoise(t,freq,h)-0.5)*rough+(wearHash(ivec2(t),h^0x2545f491u)-0.5)*0.12;
    return e<1.0?(e<0.5?1.0:0.67):0.0;
}
float genWalk(vec2 t,vec2 c,float r,uint h,float width) {
    int steps=3+int(dirtHash(5u,0u,h)*3.99);
    float a=dirtHash(6u,0u,h)*6.2831853,turn=0.5+1.0*dirtHash(7u,0u,h),len=r*2.0/float(steps);
    vec2 p=c-vec2(cos(a),sin(a))*r*0.8,fork=p;float fa=a,v=0.0;
    for(int i=0;i<steps;++i) {
        a+=(dirtHash(uint(i),8u,h)-0.5)*turn;
        vec2 q=p+vec2(cos(a),sin(a))*len*(0.7+0.6*dirtHash(uint(i),9u,h));
        if(segmentDistance(t,p,q)<width*(1.0-0.1*float(i))) v=max(v,1.0-0.12*float(i));
        if(i==1){fork=q;fa=a+(dirtHash(10u,0u,h)<0.5?-1.0:1.0)*(0.6+0.6*dirtHash(11u,0u,h));}
        p=q;
    }
    if(dirtHash(12u,0u,h)<0.6) for(int i=0;i<2;++i) {
        fa+=(dirtHash(uint(i),13u,h)-0.5)*turn;
        vec2 q=fork+vec2(cos(fa),sin(fa))*len*0.8;
        if(segmentDistance(t,fork,q)<0.5) v=max(v,0.67);
        fork=q;
    }
    return v;
}
// Columns running down (up: a plume) from the top of the feature.
float genDrip(vec2 t,vec2 c,float r,uint h,bool up) {
    vec2 d=t-c;
    float width=r*(0.3+0.5*dirtHash(14u,0u,h));
    if(up) {if(d.y<-2.0||abs(d.x)>width*(0.4+0.6*saturate((d.y+2.0)/r))) return 0.0;}
    else if(abs(d.x)>width) return 0.0;
    int col=int(floor(t.x));
    float own=wearHash(ivec2(col,0),h),group=wearHash(ivec2(col/2,1),h);
    float run=r*(0.4+1.4*mix(group,own,0.4)*mix(group,own,0.4)),top=r*0.3;
    float depth=up?d.y:top-d.y;
    if(group>0.65||depth<0.0||depth>run) return 0.0;
    return depth<2.0?1.0:(1.0-depth/run)*0.9+0.1;
}
float genTrail(vec2 t,vec2 c,float r,uint h) {
    float a=dirtHash(15u,0u,h)*3.14159265;
    vec2 d=t-c;d=vec2(d.x*cos(a)+d.y*sin(a),-d.x*sin(a)+d.y*cos(a));
    if(abs(d.x)>r) return 0.0;
    float wave=sin(d.x*(0.08+0.1*dirtHash(16u,0u,h))+dirtHash(17u,0u,h)*6.0)*r*0.15;
    if(dirtHash(18u,0u,h)<0.5) { // Footprints, left and right.
        float step=5.0+2.0*dirtHash(19u,0u,h),k=floor(d.x/step),m=d.x-k*step;
        float side=mod(k,2.0)<1.0?2.0:-2.0;
        return m<3.0&&abs(d.y-wave-side)<1.2&&wearHash(ivec2(int(k),3),h)>0.15?(abs(d.x)<r*0.6?0.67:0.34):0.0;
    }
    return abs(d.y-wave)<0.8+dirtHash(20u,0u,h)&&wearHash(ivec2(t),h)>0.2?(abs(d.x)<r*0.6?1.0:0.67):0.0; // A drag line.
}
// What a feature here is made of: weights from the context.
uint dirtMaterial(DirtCtx x,uint h) {
    float w[15];
    float hl=x.hell,tech=1.0-hl,damp=x.damp?1.0:0.0,hot=x.hot?1.0:0.0,traffic=float(x.traffic)/3.0,out_=x.outdoor?1.0:0.0;
    if(x.surf==0u) {
        float edge=1.0-saturate(x.edge/32.0);
        w=float[15](3.0,2.0*tech,1.0*tech,0.5+2.0*damp,1.5*damp+0.8*out_,1.0+2.5*edge,1.0+3.0*traffic,1.5+out_,0.4+2.0*hot,1.6*hl+2.0*hot,3.0*hl,2.0*hl,1.5*hl+2.0*damp*hl,1.2*hl,0.6*hl+1.5*hot);
    } else if(x.surf==1u) {
        float foot=1.0-saturate(x.above/40.0),hand=1.0-saturate(abs(x.above-46.0)/16.0),top=1.0-saturate(x.below/40.0);
        w=float[15](2.0+2.5*hand*traffic,0.3*tech,1.2*tech+0.6*top,0.8+2.0*out_+1.5*damp+1.0*top,(2.5*damp+2.0*out_)*foot,0.6*foot,1.2*foot+hand*traffic,1.3,0.5+2.5*hot+1.0*top,0.8*hot,3.0*hl,1.2*hl,1.2*hl+1.0*damp*hl,2.5*hl,0.5*hl+hot);
    } else {
        w=float[15](1.5,0.0,0.4*tech,2.0+2.0*damp,1.0*damp,0.0,0.0,1.5,1.5+3.0*hot,0.0,1.8*hl,0.8*hl,0.6*hl,1.8*hl,0.4*hl+hot);
    }
    float total=0.0;
    for(int i=0;i<15;++i) total+=w[i];
    float pick=dirtHash(21u,0u,h)*total;
    for(int i=0;i<15;++i) {pick-=w[i];if(pick<0.0) return uint(i);}
    return DM_GRIME;
}
void dirtFeature(vec2 t,ivec2 cell,float size,DirtCtx x,uint seed) {
    uint h=tileHash(cell,seed);
    float density=clamp((0.22+0.3*x.level)*(1.0+0.5*(1.0-x.light))*(x.surf==2u?0.7:1.0),0.0,0.95);
    if(float(h&0xffffu)/65535.0>=density) return;
    vec2 c=(vec2(cell)+0.25+0.5*vec2(dirtHash(30u,0u,h),dirtHash(31u,0u,h)))*size;
    float r=size*(0.12+0.38*dirtHash(32u,0u,h)*dirtHash(33u,0u,h)+0.1*dirtHash(34u,0u,h));
    if(length(t-c)>r*1.6) return;
    uint m=dirtMaterial(x,h);
    float strength=min(1.0,0.45+0.35*x.level*dirtHash(35u,0u,h)+0.25*x.hell),e,v=0.0;
    bool wall=x.surf==1u;
    if(m==DM_CRACK) v=genWalk(t,c,r,h,0.5);
    else if(m==DM_VEIN) v=genWalk(t,c,r,h,dirtHash(36u,0u,h)<0.4?0.9:0.55);
    else if(m==DM_SCUFF) v=wall?genWalk(t,c,r*0.6,h,0.5)*0.67:genTrail(t,c,r,h);
    else if(m==DM_GORE&&!wall&&dirtHash(37u,0u,h)<0.4) v=genTrail(t,c,r,h);
    else if(wall&&(m==DM_WATER||m==DM_RUST||m==DM_BILE&&dirtHash(37u,0u,h)<0.5)) v=genDrip(t,c,r,h,false);
    else if(wall&&m==DM_SOOT) v=genDrip(t,c,r,h,true);
    else if(m==DM_WATER||m==DM_BILE||m==DM_RUST&&!wall) { // Tide marks and rings: the edge of a dried spill.
        float b=genBlob(t,c,r,h,e);
        v=abs(e-0.85)*r<0.8?1.0:(e<0.8&&dirtHash(38u,0u,h)<0.5?0.34:0.0);
    } else if(m==DM_ASH||m==DM_MOULD&&dirtHash(37u,0u,h)<0.5) {
        float b=genBlob(t,c,r,h,e);
        v=b>0.0&&wearHash(ivec2(t),h^0x68bc21ebu)<(e<0.5?0.6:0.3)?0.67:0.0;
    } else if(m==DM_SCORCH) {
        vec2 d=t-c;float ang=atan(d.y,d.x),ray=wearHash(ivec2(int(floor((ang+3.15)*3.0)),5),h);
        v=genBlob(t,c,r*(0.6+0.6*ray),h,e);
        if(e<0.35) v=1.0;
    } else v=genBlob(t,c,r,h,e);
    if(v>0.0) dirtPut(m,v,strength);
}
// The field at a texel t of a surface (0 floor, 1 wall, 2 ceiling).
void dirtField(vec2 t,DirtCtx x,uint seed) {
    if(x.level<=0.0) return;
    float size=x.surf==0u?80.0:x.surf==1u?56.0:96.0;
    vec2 g=t/size;ivec2 cell=ivec2(floor(g));ivec2 o=ivec2(fract(g.x)<0.5?-1:1,fract(g.y)<0.5?-1:1);
    dirtFeature(t,cell,size,x,seed);
    dirtFeature(t,cell+ivec2(o.x,0),size,x,seed);
    dirtFeature(t,cell+ivec2(0,o.y),size,x,seed);
    dirtFeature(t,cell+o,size,x,seed);
    // Under it all: broad mottled grime and dark specks, more in hell.
    float mott=0.65*wearNoise(t,20.0+8.0*float(x.surf),seed^0x9e3779b9u)+0.35*wearNoise(t,5.0,seed^0x1b873593u)+(wearHash(ivec2(t),seed^0x27d4eb2fu)-0.5)*0.1;
    if(mott>0.75-0.03*x.level-0.04*x.hell) dirtPut(DM_GRIME,0.5,1.0);
    if(wearHash(ivec2(t),seed^0x85ebca6bu)<0.006*x.level*(1.0+2.0*x.hell)) dirtPut(x.hell>0.6&&wearHash(ivec2(t),seed)<0.5?DM_GORE:DM_GRIME,1.0,0.67);
}
DirtCtx dirtContext(vec4 head,vec4 info,uint surf,out uint seed,out bool liquidFloor) {
    uint code=uint(head.z);
    DirtCtx x;
    x.level=float(code&255u)/100.0;
    uint theme=(code>>8)&3u;
    x.hell=float(theme)*0.5;
    liquidFloor=((code>>10)&1u)!=0u;
    x.damp=((code>>11)&1u)!=0u;x.hot=((code>>12)&1u)!=0u;
    x.traffic=(code>>13)&3u;
    seed=((code>>15)&511u)*0x9e3779b9u+0x7f4a7c15u+surf*0x85ebca6bu;
    x.light=saturate(info.x);x.outdoor=info.w>0.0;x.surf=surf;
    x.above=0.0;x.below=0.0;x.edge=48.0;
    return x;
}
vec3 dirtDebugColor(uint fam) {
    const vec3 colors[16]=vec3[16](vec3(0.35,0.35,0.75),vec3(0.5,0.3,0.1),vec3(0.85,0.4,0.25),vec3(0.2,0.5,1),vec3(0.2,0.8,0.2),vec3(0.9,0.9,0.7),
        vec3(0.7,0.7,0.1),vec3(0,0.55,0),vec3(0.4,0.2,0),vec3(0.75),vec3(1,0.4,0.6),vec3(0.6,0,0.1),vec3(0.75,1,0.2),vec3(0.9,0,0.4),vec3(0.25,0.1,0),vec3(0.5));
    return colors[min(fam,15u)];
}
// [personal] The flesh layer: hell's flesh overgrowing the map where the
// corruption gradient (scene3d/corruption.cpp) is high, in whole texels and
// a small palette of dark reds, browns and bruise purples. The sector head's
// w (wear.cpp fleshCode): |w| & 0xffff the sector's seed, bits 16-22 the
// level (0-2 in 1/63.5 steps: corruption past 0.3, full at 0.85, times the
// flesh_amount setting), bit 23 the pulse setting; negative where hell is
// flesh (sectorHellKind), positive where it is stone and fire, which chars
// and cracks the surfaces instead and grows only a little flesh.
// One growth field over the map (world texels, the map's seed) decides
// where: noise in three octaves, raised at the foot and top of walls, in
// inside corners (the contact map), near gore and along the walls of floors
// and ceilings, lowered by heat and traffic; the level lowers the threshold.
// Above it the surface is tissue (lumps lit from above, creases, bruises,
// pores, a dark rim); round it veins (isolines of a warped noise) thicken
// toward it, and past them run as faint veins under the paint. Walls add
// tendons up from the floor and down from the ceiling, whole panels
// (the relief's tiles) taken over, veins along panel seams, oozing patches
// with drips running down to a glinting drop, and sparse blisters; floors a
// flesh carpet with a ragged fringe, sinew strands across it and organic
// stains; ceilings dark membranes and veins. All deterministic per map.
vec4 fleshPaint=vec4(0.0),fleshMul=vec4(0.0);uint fleshFam=0u;
const uint FL_PATCH=1u,FL_VEIN=2u,FL_TENDON=3u,FL_OOZE=4u,FL_BLISTER=5u,FL_CARPET=6u,FL_SINEW=7u,FL_STAIN=8u,
           FL_MEMBRANE=9u,FL_CHAR=10u,FL_CRACK=11u,FL_FRINGE=12u,FL_PANEL=13u;
// 0 deep shadow, 1 dark flesh, 2 flesh, 3 lit flesh, 4 pale tendon, 5 bruise, 6 wet glint.
const vec3 FLESH[7]=vec3[7](vec3(0.24,0.06,0.08),vec3(0.42,0.11,0.11),vec3(0.60,0.19,0.16),vec3(0.76,0.36,0.30),
                            vec3(0.82,0.58,0.48),vec3(0.36,0.13,0.24),vec3(0.94,0.76,0.66));
struct FleshCtx { float level,fl,ch;bool pulse,hot;float traffic;uint seed; };
// Later calls paint over earlier ones (layer order); shades only darken more.
void fleshSet(uint fam,int shade,float a) {fleshPaint=vec4(FLESH[shade],a);fleshFam=fam;}
void fleshShade(uint fam,vec3 tint,float a) {if(a>fleshMul.a){fleshMul=vec4(tint,a);if(fleshPaint.a==0.0) fleshFam=fam;}}
bool fleshContext(vec4 head,uint surf,out FleshCtx x) {
    uint code=uint(abs(head.w)),dirt=uint(head.z);
    x.level=float((code>>16)&127u)/63.5;
    bool flesh=head.w<0.0;
    x.pulse=((code>>23)&1u)!=0u;
    x.hot=((dirt>>12)&1u)!=0u;x.traffic=float((dirt>>13)&3u);
    x.fl=flesh?x.level:x.level*0.3;
    x.ch=flesh?(x.hot?x.level*0.4:0.0):x.level*0.9;
    x.seed=((dirt>>15)&511u)*0x9e3779b9u+0x632be5abu+surf*0x85ebca6bu;
    return x.level>0.0;
}
float fleshGrowth(vec2 p,float cell,uint s) {
    return 0.55*wearNoise(p,cell,s)+0.3*wearNoise(p,cell*0.32,s^0x1b873593u)+0.15*wearNoise(p,4.0,s^0xcc9e2d51u);
}
// Tissue at a texel: folds like the game's own flesh walls, contour bands
// of a warped noise, each a dark crease, a body and a lit crest toward up;
// bruises, rare pores; tone shifts it lighter or darker.
int fleshTissue(vec2 t,vec2 up,uint s,float tone) {
    vec2 warp=vec2(wearNoise(t,9.0,s^0x2f6b1a3du),wearNoise(t,9.0,s^0x6d2b79f5u))*5.0;
    float v=wearNoise(t+warp,15.0,s^0x0b4611a5u)*4.5,f=fract(v),h=wearHash(ivec2(floor(t)),s^0x5bd1e995u);
    float lit=wearNoise(t+warp+up*1.5,15.0,s^0x0b4611a5u)*4.5-v; // the fold rises toward up: its crest catches light
    int shade=f<0.16?0:f<0.42?1:2;
    if(shade==2&&f>0.7&&lit<0.0) shade=3;
    if(shade>=2&&tone>0.04&&f>0.85&&lit<0.0) shade=4;
    if(shade==1&&tone<-0.05) shade=f<0.3?0:1;
    if(shade<=1&&wearNoise(t,21.0,s^0x7f4a7c15u)>0.68+tone) shade=5;
    if(h<0.012) shade=0;
    return shade;
}
// Veins round the flesh: isolines of a warped noise, thicker nearer to it
// (near 0-1), raised by a lit texel on top (over the paint), faint under it.
void fleshVeins(vec2 t,vec2 up,float g,float thr,float L,uint s,bool lit) {
    if(g<thr-0.09) return;
    vec2 warp=vec2(wearNoise(t,23.0,s^0x68e31da4u),wearNoise(t,23.0,s^0xb5297a4du))*10.0-5.0;
    float near=saturate((g-thr)/0.25),w=0.5+0.9*near;
    float vd=abs(wearNoise(t+warp,12.0,s^0x1b56c4e9u)-0.5)*26.0;
    bool vein=vd<w;
    if(!vein&&g>thr+0.05) vein=abs(wearNoise(t+warp*0.5,5.0,s^0x7a3d1c55u)-0.5)*11.0<0.5; // fine branches
    if(vein) {
        if(g<thr) fleshShade(FL_VEIN,vec3(0.55,0.3,0.42),g<thr-0.04?0.34:0.67);
        else fleshSet(FL_VEIN,near>0.5&&wearHash(ivec2(floor(t/6.0)),s)<0.5?1:5,near>0.25||L>0.9?1.0:0.67);
    } else if(lit&&g>thr&&abs(wearNoise(t-up+warp,12.0,s^0x1b56c4e9u)-0.5)*26.0<w) fleshSet(FL_VEIN,3,0.67);
}
// Stone and fire hell: charred patches with ash specks and cracks, the
// deepest with a dull ember-red core (never glowing).
void fleshChar(vec2 t,float g,float L,uint s) {
    float thr=max(1.1-0.45*L,0.45);
    if(g<thr-0.15) return;
    float h=wearHash(ivec2(floor(t)),s^0x3c6ef372u);
    if(g>thr) {
        float d=g-thr;
        if(h<0.03) {fleshPaint=vec4(vec3(0.46,0.44,0.42),0.67);fleshFam=FL_CHAR;}
        fleshShade(FL_CHAR,d<0.05?vec3(0.5,0.42,0.38):vec3(0.24,0.2,0.18),d<0.05||wearNoise(t,5.0,s^0x9b05688cu)<0.4?0.67:1.0);
    }
    float vd=abs(wearNoise(t,10.0,s^0x510e527fu)-0.5)*22.0;
    if(vd<0.55) {
        if(L>0.8&&g>thr+0.04&&vd<0.3) {fleshPaint=vec4(0.42,0.08,0.03,1.0);fleshFam=FL_CRACK;}
        else fleshShade(FL_CRACK,vec3(0.16,0.13,0.12),1.0);
    }
}
float fleshPanel(ivec2 p,out ivec2 anchor) {
    bvec2 free;
    if(!tileAnchor(p,textureSize(relief,0),anchor,free)||all(free)) return -1.0;
    return 1.0;
}
// Walls: gw the wall texel (u along the wall in world-continuous texels, z),
// uv the texture texel, above/below the floor and ceiling, corner 0-1 how
// close an inside corner is, gore the distance to gore.
void fleshWall(vec2 gw,vec2 uv,float above,float below,float corner,float gore,FleshCtx x) {
    uint s=x.seed;float L=x.fl;
    float g=fleshGrowth(gw,40.0,s)+0.32*crease(above,44.0)+0.2*crease(below,28.0)+0.34*corner+0.3*crease(gore,56.0)-(x.hot?0.1:0.0);
    if(x.ch>0.0) fleshChar(gw,g,x.ch,s^0x2545f491u);
    if(L<=0.02) return;
    float thr=max(1.1-0.42*L,0.42),veinThr=thr-0.16-0.04*L;
    const vec2 up=vec2(0,1);
    // Panels (the relief's tiles): whole ones taken over near the flesh, veins along the seams.
    ivec2 p=ivec2(floor(uv)),anchor;
    if(g>veinThr-0.05&&fleshPanel(p,anchor)>0.0) {
        float own=wearHash(anchor,s^0x6a09e667u);
        ivec2 a1,a2;
        bool seam=fleshPanel(p+ivec2(1,0),a1)>0.0&&a1!=anchor||fleshPanel(p+ivec2(0,1),a2)>0.0&&a2!=anchor;
        if(own<0.45*L&&g>thr-0.08) {int sh=fleshTissue(gw,up,s,-0.04);fleshSet(FL_PANEL,seam?0:sh,1.0);}
        else if(seam&&g>veinThr) fleshSet(FL_VEIN,g>thr-0.05?1:5,0.67);
    }
    // The tissue itself, a dark rim round it, half see-through at its edge while young.
    if(g>thr) {
        float d=g-thr;
        fleshSet(FL_PATCH,d<0.025?0:fleshTissue(gw,up,s,0.0),d<0.07&&L<1.0?0.67:1.0);
    }
    fleshVeins(gw,up,g,veinThr,L,s,true);
    // Tendons: strands up from the floor and down from the ceiling out of the
    // flesh, three texels with a pale ridge, swelling into knots, thinning to a point.
    if(g>veinThr-0.04) {
        int bucket=int(floor(gw.x/11.0));
        uint h=tileHash(ivec2(bucket,77),s^0x3243f6a8u);
        if(float(h&0xffffu)/65535.0<0.5*min(L,1.5)) {
            float fromTop=float((h>>16)&1u),len=12.0+wearHash(ivec2(bucket,78),s)*44.0*min(L,1.5);
            float run=fromTop>0.5?below:above;
            if(run<len) {
                float sway=(wearNoise(vec2(float(bucket)*13.1,gw.y),14.0,s^0x85a308d3u)-0.5)*8.0;
                float xc=float(bucket)*11.0+3.0+5.0*wearHash(ivec2(bucket,79),s)+sway;
                int ix=int(floor(gw.x))-int(floor(xc)),row=int(floor(gw.y));
                bool knot=wearHash(ivec2(bucket,row/3),s^0x9e3779b9u)<0.18;
                int wide=run>len-5.0?1:run>len-12.0?2:knot?4:3;
                if(ix==0) fleshSet(FL_TENDON,4,1.0);
                else if(ix>0&&ix<wide) fleshSet(FL_TENDON,ix==wide-1&&wide>2?1:2,1.0);
                else if(ix==-1&&wide>1) fleshSet(FL_TENDON,knot?2:0,1.0);
                else if(ix==wide||ix==-2&&knot) fleshSet(FL_TENDON,0,0.67);
            }
        }
    }
    // Oozing patches: a wet ragged patch with drips running down, one glinting drop each.
    if(L>0.2) {
        ivec2 cell=ivec2(floor(gw/vec2(34.0,56.0)));
        for(int k=0;k<2;++k) {
            ivec2 cc=cell+ivec2(0,k);
            uint h=tileHash(cc,s^0x4d2c8a1fu);
            if(float(h&0xffffu)/65535.0>=0.32*min(L,1.6)) continue;
            vec2 c=(vec2(cc)+vec2(0.2+0.6*dirtHash(1u,0u,h),0.3+0.5*dirtHash(2u,0u,h)))*vec2(34.0,56.0);
            float cAbove=above+c.y-gw.y;
            if(cAbove<6.0||0.55*wearNoise(c,40.0,s)+0.27+0.32*crease(cAbove,44.0)<veinThr-0.05) continue;
            float r=3.0+4.0*dirtHash(3u,0u,h);
            vec2 d=gw-c;
            float e=length(d/vec2(r,r*0.7))+(wearNoise(gw,3.0,h)-0.5)*0.5;
            if(e<1.0) {
                fleshShade(FL_OOZE,vec3(0.5,0.3,0.27),e<0.6?1.0:0.67);
                if(e<0.7&&wearHash(ivec2(floor(gw)),h)<0.05) fleshSet(FL_OOZE,6,0.67);
                continue;
            }
            if(abs(d.x)>r*0.9) continue;
            int col=int(floor(gw.x));
            float own=wearHash(ivec2(col,0),h),group=wearHash(ivec2(col>>1,1),h);
            if(group>0.4) continue;
            float run=min(6.0+(16.0+30.0*min(L,1.5))*own*own,cAbove-2.0),depth=-d.y-r*0.3;
            if(depth<0.0||depth>=run) continue;
            if(depth>=run-1.0) fleshSet(FL_OOZE,1,1.0);
            else if(depth>=run-2.0) fleshSet(FL_OOZE,own>0.35?6:1,1.0);
            else fleshShade(FL_OOZE,vec3(0.46,0.27,0.24),depth<run*0.5?1.0:0.67);
        }
    }
    // Blisters: round, a dark core, a light rim lit from above, a glint, a shadow under.
    if(g>thr-0.04) {
        ivec2 cell=ivec2(floor(gw/22.0));
        uint h=tileHash(cell,s^0x1f83d9abu);
        if(float(h&0xffffu)/65535.0<0.22*min(L,1.5)) {
            vec2 c=vec2(cell)*22.0+5.0+12.0*vec2(dirtHash(1u,0u,h),dirtHash(2u,0u,h));
            float r=1.6+2.0*dirtHash(3u,0u,h);
            vec2 d=floor(gw)+0.5-c;float dist=length(d);
            if(dist<r*0.45) fleshSet(FL_BLISTER,0,1.0);
            else if(dist<r) fleshSet(FL_BLISTER,d.y>0.0?(abs(d.x+r*0.4)<0.7&&abs(d.y-r*0.6)<0.8?6:4):2,1.0);
            else if(dist<r+1.0&&d.y<0.0) fleshSet(FL_BLISTER,0,0.67);
        }
    }
}
// Floors: the carpet creeps from the walls (edge: distance to them) and
// from gore; a fringe of strands round it, sinew across, stains. Kept a
// little lighter than the walls' flesh so monsters stay readable.
void fleshFloor(vec2 t,float edge,float gore,FleshCtx x) {
    uint s=x.seed;float L=x.fl;
    float g=fleshGrowth(t,56.0,s)+0.42*crease(edge,48.0)+0.4*crease(gore,72.0)-0.08*x.traffic-(x.hot?0.1:0.0);
    if(x.ch>0.0) fleshChar(t,g,x.ch,s^0x2545f491u);
    if(L<=0.02) return;
    float thr=max(1.12-0.4*L,0.5),fringe=thr-0.12;
    // Stains: one ragged blob in some cells, reddish brown.
    {
        ivec2 cell=ivec2(floor(t/52.0));
        uint h=tileHash(cell,s^0x9b05688cu);
        if(float(h&0xffffu)/65535.0<0.3*min(L,1.5)) {
            vec2 c=(vec2(cell)+0.35+0.3*vec2(dirtHash(1u,0u,h),dirtHash(2u,0u,h)))*52.0;
            float e,b=genBlob(t,c,6.0+12.0*dirtHash(3u,0u,h),h,e);
            if(b>0.0) fleshShade(FL_STAIN,vec3(0.62,0.38,0.34),b>0.7?0.67:0.34);
        }
    }
    if(g<fringe-0.25) return;
    if(g>thr) {
        float d=g-thr;
        int sh=fleshTissue(t,vec2(0,1),s,0.06);
        fleshSet(FL_CARPET,d<0.02?1:sh==0&&wearHash(ivec2(floor(t)),s)>0.3?1:sh,d<0.06?0.67:1.0);
    } else if(g>fringe) {
        float vd=abs(wearNoise(t,9.0,s^0x6c8e9cf5u)-0.5)*20.0;
        if(vd<0.5+1.2*(g-fringe)/0.12) fleshSet(FL_FRINGE,1,1.0);
    }
    // Sinew: pale strands stretched across the floor near the carpet, a shadow texel beside.
    if(L>0.3) {
        vec2 gc=t/64.0;ivec2 cell=ivec2(floor(gc)),o=ivec2(fract(gc.x)<0.5?-1:1,fract(gc.y)<0.5?-1:1);
        for(int k=0;k<4;++k) {
            ivec2 cc=cell+(k==1?ivec2(o.x,0):k==2?ivec2(0,o.y):k==3?o:ivec2(0));
            uint h=tileHash(cc,s^0x5be0cd19u);
            if(float(h&0xffffu)/65535.0>=0.35*min(L,1.5)) continue;
            vec2 c=(vec2(cc)+0.3+0.4*vec2(dirtHash(1u,0u,h),dirtHash(2u,0u,h)))*64.0;
            if(0.55*wearNoise(c,56.0,s)+0.27<fringe-0.3) continue;
            float a=dirtHash(3u,0u,h)*3.14159265,l=14.0+16.0*dirtHash(4u,0u,h);
            vec2 dir=vec2(cos(a),sin(a)),q=floor(t)+0.5-c;
            float along=dot(q,dir),across=dot(q,vec2(-dir.y,dir.x))-sin(along*0.12+dirtHash(5u,0u,h)*6.0)*1.5;
            if(abs(along)>l) continue;
            if(abs(across)<0.55) fleshSet(FL_SINEW,abs(along)<l-3.0?4:3,1.0);
            else if(across>0.55&&across<1.6) fleshSet(FL_SINEW,0,0.67);
        }
    }
}
// Ceilings: dark mottled membranes from the walls, veins round them and
// branching out from near the walls.
void fleshCeiling(vec2 t,float edge,FleshCtx x) {
    uint s=x.seed;float L=x.fl;
    float g=fleshGrowth(t,48.0,s)+0.45*crease(edge,48.0);
    if(x.ch>0.0) fleshChar(t,g,x.ch,s^0x2545f491u);
    if(L<=0.02) return;
    float thr=max(1.1-0.42*L,0.45),veinThr=thr-0.16-0.04*L;
    if(g>thr) {
        float d=g-thr;
        int sh=fleshTissue(t,vec2(0,1),s,-0.1);
        fleshSet(FL_MEMBRANE,d<0.025?0:sh>=3&&wearHash(ivec2(floor(t)),s)<0.6?2:sh,1.0);
    }
    fleshVeins(t,vec2(0,1),g,veinThr,L,s,false);
    if(edge<40.0) {
        ivec2 cell=ivec2(floor(t/72.0));
        uint h=tileHash(cell,s^0x3c6ef372u);
        if(float(h&0xffffu)/65535.0<0.5*min(L,1.5)) {
            vec2 c=(vec2(cell)+0.3+0.4*vec2(dirtHash(1u,0u,h),dirtHash(2u,0u,h)))*72.0;
            float v=genWalk(floor(t)+0.5,c,26.0,h,0.6);
            if(v>0.0) fleshSet(FL_VEIN,v>0.8?1:5,1.0);
        }
    }
}
// The very slow breathing of heavy flesh: a third of a step brighter or
// darker, in a wave across the map.
void fleshBreathe(vec2 t,FleshCtx x) {
    if(!x.pulse||fleshPaint.a<=0.0||x.fl<0.6||fleshFam==FL_CHAR||fleshFam==FL_CRACK||fleshFam==FL_SINEW) return;
    float p=round(sin(c.fog.w*1.85+(t.x+t.y)*0.015));
    fleshPaint.rgb*=1.0+0.07*p*saturate((x.fl-0.6)*2.0);
}
vec3 fleshDebugColor(uint fam) {
    const vec3 colors[14]=vec3[14](vec3(0.5),vec3(0.9,0.1,0.35),vec3(1,0.6,0),vec3(1),vec3(0.35,0.85,1),vec3(1,1,0.3),vec3(0.6,0.15,0.9),
        vec3(0.95,0.9,0.6),vec3(0.6,0.3,0.15),vec3(0.3,0.1,0.6),vec3(0.2),vec3(1,0.3,0),vec3(0.95,0.5,0.75),vec3(0.55,0,0.2));
    return colors[min(fam,13u)];
}
Wear surfaceWear(vec3 world,vec3 normal,uint sector,uint flags) {
    Wear w=Wear(0.0,0.0,false,0.0,0.0,0.0,0.0,vec4(0.0));
    uint base=uint(c.right.w);
    vec4 info=sectorInfo[sector];
    bool outdoors=info.w>0.0;
    bool ground=normal.z>0.5,wall=abs(normal.z)<=0.5;
    vec2 t=floor(world.xy)+0.5;
    if(normal.z<-0.5) {
        if(base==0u) return w;
        vec4 head=sectorInfo[base+sector];
        uint first=uint(head.x),count=uint(head.y);
        for(uint i=0u;i<count;++i) {
            vec4 a=sectorInfo[first+2u*i];
            if(uint(a.x)==8u) {w.soot=max(w.soot,adSoot(vec3(t,floor(world.z)+0.5),a,sectorInfo[first+2u*i+1u]));continue;}
            if(uint(a.x)!=4u) continue;
            vec2 k=crackAt(t,a.yz,a.w,uint(sectorInfo[first+2u*i+1u].x)*0x9e3779b9u+1u);
            w.crack=max(w.crack,k.x);w.wet=max(w.wet,k.y);
        }
        {uint ds;bool lf;DirtCtx dx=dirtContext(head,info,2u,ds,lf);dirtField(t,dx,ds);} // [personal] dirt
        {FleshCtx fx;if(fleshContext(head,2u,fx)) {fleshCeiling(t,flatContact(t,sector,true),fx);fleshBreathe(t,fx);}} // [personal] flesh
        return w;
    }
    if(ground) {
        if(outdoors&&c.up.w>0.0) {
            float baked=bakedWetness(t);
            if(baked>=0.0) w.wet=c.up.w*baked;
            else w.wet=c.up.w*(0.3+0.7*smoothstep(0.55,0.72,wearNoise(t,44.0,0x3c6ef372u)));
        }
        if(base==0u) return w;
        vec4 head=sectorInfo[base+sector];
        uint first=uint(head.x),count=uint(head.y),seed=uint(abs(head.w))&0xffffu;
        float gore=1e4; // [personal] distance to the nearest gore stain (flesh)
        for(uint i=0u;i<count;++i) {
            vec4 a=sectorInfo[first+2u*i],b=sectorInfo[first+2u*i+1u];
            if(uint(a.x)==6u) {
                float d=flatContact(t,sector,false),limit=a.w*(0.4+0.6*wearNoise(t,9.0,uint(b.x)*0x85ebca6bu+7u));
                if(d<limit) w.grime=max(w.grime,adThirds(a.y*(1.0-d/limit)*(wearHash(ivec2(t),uint(b.x)^0x2545f491u)<0.12?0.5:1.0)));
                continue;
            }
            if(uint(a.x)==9u) {
                uint s=uint(b.x)*0x9e3779b9u+11u;float r=length(t-a.yz),edge=a.w*(0.6+0.5*wearNoise(t,5.0,s));
                gore=min(gore,r-a.w);
                if(r<edge) w.blood=max(w.blood,adThirds(b.y*(r<edge*0.6?1.0:0.67)));
                else if(r<edge*1.9&&wearHash(ivec2(t),s^0x68bc21ebu)<0.06) w.blood=max(w.blood,adThirds(b.y*0.67));
                continue;
            }
            if(uint(a.x)==5u) {
                float r=length(t-a.yz),edge=a.w*(0.75+0.5*wearNoise(t,4.0,uint(b.x)*0x85ebca6bu+3u));
                if(r<edge+2.0) w.wet=max(w.wet,(r<edge?1.0:0.6)*b.w);
                continue;
            }
            if(uint(a.x)!=3u) continue;
            vec2 edge=b.zw-b.xy;float len=length(edge);
            if(len<1.0) continue;
            vec2 dir=edge/len,d=t-b.xy;
            float along=dot(d,dir),across=abs(dot(d,vec2(dir.y,-dir.x)));
            float limit=a.y*(0.5+0.5*wearNoise(vec2(along,0.0),10.0,seed^0x1b873593u));
            if(along<-2.0||along>len+2.0||across>limit) continue;
            float inner=1.0-across/limit;
            if(wearHash(ivec2(t),seed^0x85ebca6bu)*0.5<inner) w.wet=max(w.wet,a.w*(0.55+0.45*inner));
        }
        { // [personal] dirt, gathering against the walls
            uint ds;bool lf;DirtCtx dx=dirtContext(head,info,0u,ds,lf);
            dx.edge=flatContact(t,sector,false);
            if(!lf) dirtField(t,dx,ds);
            FleshCtx fx; // [personal] flesh carpet, never on liquids
            if(!lf&&fleshContext(head,0u,fx)) {fleshFloor(t,dx.edge,gore,fx);fleshBreathe(t,fx);}
        }
        return w;
    }
    if(!wall) return w;
    if(outdoors&&c.up.w>0.0) w.wet=c.up.w*(0.2+0.3*(1.0-saturate((world.z-info.y)/64.0)));
    if(base==0u) return w;
    bool streaks=(flags&FEATURE_WINDOW_STREAKS)!=0u&&vStatic!=0u;
    vec4 head=sectorInfo[base+sector];
    uint first=uint(head.x),count=uint(head.y),key=streaks?((vStatic-1u)>>3)*2u+(((vStatic-1u)>>2)&1u):0xffffffffu;
    // [personal] Along the wall, in whole texels, for the autodetail bands.
    float alongWall=floor(dot(world.xy,vec2(-normal.y,normal.x)))+0.5,height=floor(world.z-info.y)+0.5;
    // [personal] Wall marks: this wall side (not see-through middles) and its texel.
    uint markKey=vStatic!=0u&&((vStatic-1u)&3u)!=3u?((vStatic-1u)>>3)*2u+(((vStatic-1u)>>2)&1u):0xffffffffu;
    ivec2 markTexel=ivec2(floor(vUV.x),floor(world.z));
    bool clean=false;
    float gore=1e4; // [personal] distance to the nearest gore stain (flesh)
    for(uint i=0u;i<count;++i) {
        vec4 a=sectorInfo[first+2u*i];
        uint kind=uint(a.x);
        if(kind==9u) {gore=min(gore,length(world.xy-a.yz)-a.w);continue;}
        if(kind==20u) {if(uint(a.y)==markKey) clean=true;continue;} // [personal] a wall the dirt leaves alone
        if(kind>=10u) {if(uint(a.y)==markKey) wallMark(kind,markTexel,a,sectorInfo[first+2u*i+1u]);continue;}
        if(kind==6u) {
            uint s=uint(sectorInfo[first+2u*i+1u].x)*0x85ebca6bu+3u;
            float limit=a.z*(0.45+0.55*wearNoise(vec2(alongWall,0.0),9.0,s));
            if(height<limit) w.grime=max(w.grime,adThirds(a.y*pow(1.0-height/limit,0.8)*(wearHash(ivec2(alongWall,height),s^0x27d4eb2fu)<0.15?0.5:1.0)));
            continue;
        }
        if(kind==7u) {
            vec4 b=sectorInfo[first+2u*i+1u];uint s=uint(b.w)*0xc2b2ae35u+9u;
            float line=a.y*(0.6+0.4*wearNoise(vec2(alongWall,0.0),7.0,s));
            if(height<line+1.0) {
                float st=abs(height-line)<1.0?a.z:a.z*(0.45+0.4*(1.0-height/max(line,1.0)));
                if(st>w.stain.a) w.stain=vec4(b.rgb,adThirds(st));
            }
            continue;
        }
        if(kind==8u) {w.soot=max(w.soot,adSoot(vec3(floor(world.xy)+0.5,floor(world.z)+0.5),a,sectorInfo[first+2u*i+1u]));continue;}
        if(kind!=1u||uint(a.y)!=key||world.z>=a.z) continue;
        vec4 b=sectorInfo[first+2u*i+1u];
        vec2 edge=b.zw-b.xy;float len=length(edge);
        if(len<1.0) continue;
        float along=dot(world.xy-b.xy,edge/len);
        float streak=streakAt(along,len,a.z-world.z,a.z-info.y,uint(a.y)*0x9e3779b9u)*abs(a.w);
        // Outside they darken while it rains.
        if(outdoors) streak*=1.0+0.4*c.up.w;
        if(streak>w.streak) {w.streak=streak;w.rust=a.w<0.0;}
    }
    if(!clean&&!(vStatic!=0u&&((vStatic-1u)&3u)==3u)) { // [personal] dirt, in the wall's own texels (not see-through middles)
        uint ds;bool lf;DirtCtx dx=dirtContext(head,info,1u,ds,lf);
        dx.above=world.z-info.y;dx.below=info.z-world.z;
        vec2 dt=markKey!=0xffffffffu?vec2(floor(vUV.x),floor(world.z))+0.5:vec2(alongWall,floor(world.z)+0.5);
        if(markKey!=0xffffffffu) ds^=markKey*0x27d4eb2fu;
        dirtField(dt,dx,ds);
        // [personal] Flesh: in the wall's own texels and a seed per wall side, like
        // the dirt (the screen-space normal is too noisy far from the origin to
        // give world-continuous coordinates); inside corners from the contact map.
        FleshCtx fx;
        if(fleshContext(head,1u,fx)) {
            vec2 gw=dt;
            vec2 cuv=(world.xy+normal.xy*32.0-c.map.xy)*c.map.z/vec2(textureSize(contact,0));
            float corner=crease(textureLod(contact,cuv,0.0).r*contactRange,32.0);
            if(markKey!=0xffffffffu) fx.seed^=markKey*0x27d4eb2fu;
            fleshWall(gw,vUV,dx.above,dx.below,corner,gore,fx);
            fleshBreathe(gw,fx);
        }
    }
    if(fleshPaint.a>0.0) markGlow=0.0; // [personal] flesh grows over glowing cracks
    return w;
}
// A worn plate's grime at a texel, in thirds: packed into the painted seams
// (the relief's steep texels) and a ragged texel round them, faint dull
// blotches (a third at most) over the plate, and on walls boot scuffs in the lowest 16 units, short
// dark marks along texel rows that thin out with height. Set per wall
// section (section, vStatic) so repeats and neighbors differ.
float plateGrime(vec2 uv,vec3 world,vec3 normal,uint sector,uint section) {
    ivec2 p=ivec2(floor(uv)),size=textureSize(relief,0);
    uint seed=section*0x9e3779b9u+0x27d4eb2fu;
    float seam=0.0;
    const ivec2 near[5]=ivec2[5](ivec2(0),ivec2(1,0),ivec2(-1,0),ivec2(0,1),ivec2(0,-1));
    for(int i=0;i<5;++i) {
        vec2 slope=(texelFetch(relief,wrapTexel(p+near[i],size),0).rg*255.0-128.0)/127.0;
        seam=max(seam,smoothstep(0.1,0.3,length(slope))*(i==0?1.0:0.7));
    }
    seam*=0.55+0.45*wearHash(p,seed);
    vec2 t=vec2(p)+0.5;
    float blotch=0.6*wearNoise(t,7.0,seed^0x1b873593u)+0.4*wearNoise(t,2.5,seed^0xcc9e2d51u);
    float grime=max(seam*0.8,smoothstep(0.55,0.8,blotch)*0.45);
    if(abs(normal.z)<=0.5) {
        float height=world.z-sectorInfo[sector].y;
        if(height<16.0) {
            int mark=(p.x+int(tileHash(ivec2(0,p.y),seed)&3u))>>2;
            float chance=0.3*(1.0-height/16.0);
            if(wearHash(ivec2(mark,p.y),seed^0x85ebca6bu)<chance&&wearHash(p,seed^0xc2b2ae35u)>0.2) grime=max(grime,0.7);
        }
    }
    return round(saturate(grime)*3.0)/3.0;
}
// The wear on a texel's color, before lighting; glowing texels stay clean.
vec3 applyWear(vec3 color,Wear w,float emission) {
    float keep=1.0-emission;
    if(w.streak>0.0) color*=mix(vec3(1),w.rust?vec3(0.78,0.5,0.32):vec3(0.5,0.52,0.46),min(w.streak,1.0)*keep);
    if(w.wet>0.0) color*=1.0-0.36*min(w.wet,1.0)*keep;
    if(w.crack>0.0) color*=1.0-0.75*w.crack*keep;
    if(w.grime>0.0) color*=mix(vec3(1),vec3(0.6,0.55,0.48),w.grime*keep);
    // [personal] Autodetail; debug (c.layers.w 2) paints it loud to check placement.
    if(c.layers.w>1.5) {
        vec3 loud=color;
        if(w.grime>0.0) loud=mix(loud,vec3(1,0,1),w.grime);
        if(w.stain.a>0.0) loud=mix(loud,vec3(0,1,1),w.stain.a);
        if(w.soot>0.0) loud=mix(loud,vec3(1,1,0),w.soot);
        if(w.blood>0.0) loud=mix(loud,vec3(1,0,0),w.blood);
        if(w.wet>0.0) loud=mix(loud,vec3(0,0.3,1),min(w.wet,1.0));
        float dirt=max(max(dirtDark,dirtLight),dirtTint.a);
        if(dirt>0.0) loud=mix(loud,dirtDebugColor(dirtFam),max(dirt,0.5));
        float mark=max(max(markDark,markLight),max(markTint.a,markGlow));
        if(mark>0.0) loud=mix(loud,markDebugColor(markKind),max(mark,0.67));
        if(max(fleshPaint.a,fleshMul.a)>0.0) loud=mix(loud,fleshDebugColor(fleshFam),0.85); // [personal] flesh
        return loud;
    }
    if(w.stain.a>0.0) color*=mix(vec3(1),w.stain.rgb,w.stain.a*keep);
    if(w.soot>0.0) color*=1.0-0.62*w.soot*keep;
    if(w.blood>0.0) color*=mix(vec3(1),vec3(0.52,0.13,0.1),w.blood*keep);
    // [personal] Dirt: grime, stains and filth.
    if(dirtDark>0.0) color*=1.0-0.5*dirtDark*keep;
    if(dirtLight>0.0) color=mix(color,min(max(color*1.3,color+0.06),vec3(1)),dirtLight*keep);
    if(dirtTint.a>0.0) color*=mix(vec3(1),dirtTint.rgb,dirtTint.a*keep);
    // [personal] Wall marks: dark pits and gouges, bright bare scrapes, stains, glowing cracks.
    if(markDark>0.0) color*=1.0-0.62*markDark*keep;
    if(markLight>0.0) color=mix(color,min(max(color*1.45,color+0.1),vec3(1)),markLight*keep);
    if(markTint.a>0.0) color*=mix(vec3(1),markTint.rgb,markTint.a*keep);
    if(markGlow>0.0) color=mix(color,vec3(1.0,0.45,0.12),markGlow*0.85);
    // [personal] Flesh over it all: darkening (veins under the paint, ooze, char),
    // then tissue, keeping a little of the texel's own light and dark.
    if(fleshMul.a>0.0) color*=mix(vec3(1),fleshMul.rgb,fleshMul.a*keep);
    if(fleshPaint.a>0.0) {
        // Texels already red (flesh, blood, red marble): hell's own, a third only.
        float red=color.r>1.6*color.g&&color.r>1.4*color.b&&color.r>0.12?0.34:1.0;
        float own=clamp(0.88+0.3*(dot(color,vec3(0.299,0.587,0.114))-0.35),0.75,1.1);
        color=mix(color,fleshPaint.rgb*own,fleshPaint.a*keep*red);
    }
    return color;
}
