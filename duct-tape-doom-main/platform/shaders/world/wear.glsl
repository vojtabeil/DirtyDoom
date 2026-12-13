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
//   10-16 wall marks (scene3d/autodetail_marks.cpp): (kind, line*2+side,
//     left edge in the wall's u, bottom z), (width, height, seed, amount);
//     10 scrapes, 11 claws, 12 scuffs, 13 bullet pocks, 14 cracks (seed
//     bits: 1 from the top, 2 from the right, 4 glowing), 15 rust (amount
//     < 0: water), 16 blood smear (seed bit 1: a drag mark).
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
// [personal] Wall marks (scene3d/autodetail_marks.cpp), kinds 10-16, each on
// one wall side (line*2+side, from vStatic) at fixed texels: q is the texel
// inside the mark, x along the wall's u (texture) coordinate from its left
// edge, y up from its bottom; w by h texels. What they leave, in thirds:
float markDark=0.0,markLight=0.0,markGlow=0.0;vec4 markTint=vec4(0.0);uint markKind=0u;
float markHash(int x,int y,uint seed) {return wearHash(ivec2(x,y),seed);}
void markOut(uint kind,float dark,float light,float amount) {
    dark=adThirds(dark*amount);light=adThirds(light*amount);
    if(dark>markDark) {markDark=dark;markKind=kind;}
    if(light>markLight) {markLight=light;markKind=kind;}
}
void markStain(uint kind,vec3 tint,float v) {
    v=adThirds(v);
    if(v>markTint.a) {markTint=vec4(tint,v);markKind=kind;}
}
// 10: a few thin parallel scrapes, shallow diagonals, bright bare lines
// with a dark texel under them.
void markScrape(ivec2 q,int w,int h,uint s,float amount) {
    int sp=markHash(1,0,s)<0.7?3:4,n=min(3+int(markHash(0,0,s)*3.99),max((h-1)/sp,1));
    float m=(0.12+0.3*markHash(2,0,s))*(markHash(3,0,s)<0.5?-1.0:1.0);
    m=sign(m)*min(abs(m),max(float(h-n*sp-1),0.0)/float(w));
    float dark=0.0,light=0.0;
    for(int i=0;i<n;++i) {
        int x0=int(markHash(i,3,s)*float(w)*0.35),x1=w-int(markHash(i,4,s)*float(w)*0.35);
        if(q.x<x0||q.x>=x1) continue;
        float base=float(h)*0.5+(float(i)-float(n-1)*0.5)*float(sp)-m*float(w)*0.5;
        int y=int(floor(base+m*(float(q.x)+0.5)));
        bool end=q.x==x0||q.x==x1-1;
        if(q.y==y&&markHash(q.x,q.y,s^0x68bc21ebu)>0.12) light=max(light,end?0.34:(markHash(i,5,s)<0.4?0.67:1.0));
        else if(q.y==y-1) dark=max(dark,0.34);
    }
    markOut(10u,dark,light,amount);
}
// 11: three or four parallel claw gouges, steep and a little bent, two
// texels deep in the middle, a light rim on one side.
void markClaw(ivec2 q,int w,int h,uint s,float amount) {
    int n=markHash(0,0,s)<0.5?3:4,sp=3+int(markHash(1,0,s)*1.99);
    float k=(markHash(2,0,s)-0.5)*0.7,bend=(markHash(3,0,s)-0.5)*4.0;
    float dark=0.0,light=0.0;
    for(int i=0;i<n;++i) {
        int y0=int(markHash(i,5,s)*float(h)*0.25),y1=h-int(markHash(i,6,s)*float(h)*0.25);
        if(q.y<y0||q.y>=y1) continue;
        float t=(float(q.y-y0)+0.5)/float(y1-y0);
        float xc=float(w)*0.5+(float(i)-float(n-1)*0.5)*float(sp)+(float(q.y)-float(h)*0.5)*k+bend*(t-0.5)*(t-0.5)*4.0-bend;
        int x=int(floor(xc)),thick=t>0.25&&t<0.7?2:1;
        if(q.x>=x&&q.x<x+thick) dark=max(dark,t<0.12||t>0.88?0.67:1.0);
        else if(q.x==x+thick) light=max(light,0.34);
    }
    markOut(11u,dark,light,amount);
}
// 12: boot and cart scuffs, short dark dashes along texel rows, thinning
// out with height; now and then one long bumper line.
void markScuff(ivec2 q,int w,int h,uint s,float amount) {
    float chance=0.5*(1.0-float(q.y)/float(h));
    if(q.x<3||q.x>w-4) chance*=0.5;
    int seg=(q.x+int(markHash(0,q.y,s)*7.0))/(3+int(markHash(1,q.y,s)*4.0));
    float dark=0.0;
    if(markHash(seg,q.y,s^0x85ebca6bu)<chance&&markHash(q.x,q.y,s^0xc2b2ae35u)>0.15) dark=markHash(seg,q.y,s^0x27d4eb2fu)<0.3?0.67:0.34;
    int line=2+int(markHash(4,0,s)*3.0);
    if(markHash(5,0,s)<0.5&&q.y==line&&q.x>w/6&&q.x<w-w/5&&markHash(q.x,0,s^0x1b873593u)>0.1) dark=max(dark,0.67);
    markOut(12u,dark,0.0,amount);
}
// 13: bullet pocks: small dark pits, one or two texels, a light rim over
// each and a shadow texel under it.
void markBullets(ivec2 q,int w,int h,uint s,float amount) {
    int n=3+int(markHash(0,0,s)*5.99);
    float dark=0.0,light=0.0;
    for(int i=0;i<n;++i) {
        ivec2 p=ivec2(1+int(markHash(i,1,s)*float(w-3)),1+int(markHash(i,2,s)*float(h-3)));
        int size=markHash(i,3,s)<0.3?2:1;
        ivec2 d=q-p;
        if(d.x<0||d.x>=size) {if(d.x==-1&&d.y>=0&&d.y<size) light=max(light,0.34);continue;}
        if(d.y>=0&&d.y<size) dark=1.0;
        else if(d.y==size) light=max(light,0.67);
        else if(d.y==-1) dark=max(dark,0.34);
    }
    markOut(13u,dark,light,amount);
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
    if(glow&&crack>0.75) {markGlow=max(markGlow,adThirds(crack*min(amount*1.4,1.0)));markKind=14u;}
    else markOut(14u,crack,0.0,amount);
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
    if(v>0.0) markStain(15u,amount<0.0?vec3(0.56,0.56,0.52):vec3(0.74,0.46,0.3),v*abs(amount));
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
    if(v>0.0) markStain(16u,vec3(0.5,0.12,0.09),v*amount);
}
void wallMark(uint kind,ivec2 texel,vec4 a,vec4 b) {
    ivec2 q=texel-ivec2(int(a.z),int(a.w));
    int w=int(b.x),h=int(b.y);
    if(q.x<0||q.y<0||q.x>=w||q.y>=h) return;
    uint s=uint(b.z);
    if(kind==10u) markScrape(q,w,h,s*0x9e3779b9u+10u,b.w);
    else if(kind==11u) markClaw(q,w,h,s*0x9e3779b9u+11u,b.w);
    else if(kind==12u) markScuff(q,w,h,s*0x9e3779b9u+12u,b.w);
    else if(kind==13u) markBullets(q,w,h,s*0x9e3779b9u+13u,b.w);
    else if(kind==14u) markCrack(q,w,h,(s&7u)|((s*0x9e3779b9u+14u)&~7u),b.w);
    else if(kind==15u) markRust(q,w,h,s*0x9e3779b9u+15u,b.w);
    else if(kind==16u) markBlood(q,w,h,(s&3u)|((s*0x9e3779b9u+16u)&~3u),b.w);
}
vec3 markDebugColor(uint kind) {
    if(kind==10u) return vec3(1,0.55,0);
    if(kind==11u) return vec3(0.3,0.8,1);
    if(kind==12u) return vec3(0.6,1,0);
    if(kind==13u) return vec3(1);
    if(kind==14u) return markGlow>0.0?vec3(1,0.3,0.7):vec3(0,1,0.3);
    if(kind==15u) return vec3(0,0.45,0.45);
    return vec3(1,0,0.5);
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
        uint first=uint(head.x),count=uint(head.y),seed=uint(head.w);
        for(uint i=0u;i<count;++i) {
            vec4 a=sectorInfo[first+2u*i],b=sectorInfo[first+2u*i+1u];
            if(uint(a.x)==6u) {
                float d=flatContact(t,sector,false),limit=a.w*(0.4+0.6*wearNoise(t,9.0,uint(b.x)*0x85ebca6bu+7u));
                if(d<limit) w.grime=max(w.grime,adThirds(a.y*(1.0-d/limit)*(wearHash(ivec2(t),uint(b.x)^0x2545f491u)<0.12?0.5:1.0)));
                continue;
            }
            if(uint(a.x)==9u) {
                uint s=uint(b.x)*0x9e3779b9u+11u;float r=length(t-a.yz),edge=a.w*(0.6+0.5*wearNoise(t,5.0,s));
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
    for(uint i=0u;i<count;++i) {
        vec4 a=sectorInfo[first+2u*i];
        uint kind=uint(a.x);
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
        float mark=max(max(markDark,markLight),max(markTint.a,markGlow));
        if(mark>0.0) loud=mix(loud,markDebugColor(markKind),max(mark,0.67));
        return loud;
    }
    if(w.stain.a>0.0) color*=mix(vec3(1),w.stain.rgb,w.stain.a*keep);
    if(w.soot>0.0) color*=1.0-0.62*w.soot*keep;
    if(w.blood>0.0) color*=mix(vec3(1),vec3(0.52,0.13,0.1),w.blood*keep);
    // [personal] Wall marks: dark pits and gouges, bright bare scrapes, stains, glowing cracks.
    if(markDark>0.0) color*=1.0-0.58*markDark*keep;
    if(markLight>0.0) color=mix(color,min(color*1.45+0.04,vec3(1)),markLight*keep);
    if(markTint.a>0.0) color*=mix(vec3(1),markTint.rgb,markTint.a*keep);
    if(markGlow>0.0) color=mix(color,vec3(1.0,0.45,0.12),markGlow*0.85);
    return color;
}
