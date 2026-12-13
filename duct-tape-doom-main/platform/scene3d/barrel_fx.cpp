/* [personal] Epic barrel explosions: purely visual, render side only.
   When an explosive barrel bursts (its death state chain, Game_BlastFrame),
   a staged show plays around the real explosion; the game's own damage,
   timing, states and random numbers are untouched (nothing here calls
   P_Random/M_Random or writes game state; all randomness is an integer hash
   seeded from the barrel's position and the tic it ruptured).
   - Rupture (the barrel's death tic, frame 0): an acid burst. Dozens of green
     globs are flung far on ballistic arcs, traced against the map (walls,
     steps, floors, ceilings; through open portals) and splatter where they
     land: decals on floors, walls and ceilings; a fine green mist; pools
     spread under and beside the barrel. Big globs split and bounce.
   - Blast (A_Explode tic, frame 3): the spilled acid ignites. Flames run
     outward over the pools and splats (by distance), globs still in the air
     near it catch fire, a second wave of burning globs is flung out.
   - Fireball (~0.22 s after the blast): a large secondary fireball blooms
     from the game's own explosion frames scaled up, with HDR bloom, sparks,
     smoke; a strong dynamic fire light (epic_barrels_light, allowed above
     layer_added) follows the fire.
   - Burning patches flicker for a few seconds, embers rising, and die out
     into a scorched dark green crust with fading embers; unburnt splatter
     stays green and slowly dries. Ceiling splats near the blast char.
   Decals stay for the level (capped; the oldest wash away texel by texel).
   They are not saved: a loaded game starts clean. Settings: epic_barrels,
   epic_barrels_amount (0-2), epic_barrels_light. -epicbarrellog: a line per
   explosion and the level's barrels; -epicbarrelprofile: cost per frame;
   -epicbarreltest <tic> [radius] [every]: at that level tic, damage the
   barrel nearest the player (and the next nearest each [every] tics), the
   player made invulnerable and unpushable (CHANGES GAMEPLAY: testing only);
   -statehash: a hash of the game state every second (to compare demo runs). */
#include "internal.h"
#include <chrono>
#include "../../../solid-volume/scene.h"
#include "../../../solid-volume/map_world.h"
extern const lab::Scene *SV_Scene();
extern const lab::MapWorld *SV_MapWorld();
extern "C" int SV_Edited(float x,float y,float z);
extern "C" void P_DamageMobj(mobj_t *target,mobj_t *inflictor,mobj_t *source,int damage);
extern "C" int prndindex,rndindex;

namespace doom3d {
namespace {
constexpr float ticSeconds=1.0f/TICRATE;
constexpr float gravity=820;           // map units/s^2 for the globs
constexpr float flameRun=650;          // how fast the flames run over the spill, units/s
constexpr float fireballDelay=0.22f;   // after the blast tic
constexpr size_t maxFlat=420,maxWall=220,maxParticles=1500,maxGlobs=700;

float unit(uint32_t seed,uint32_t a,uint32_t b=0) {return (hash32(seed^hash32(a*2654435761u^b*0x9e3779b9u+0x7f4a7c15u))&0xffffff)/16777216.0f;}
int sectorAt(float x,float y) {return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);}
float amount() {return std::clamp(settings.epicBarrelsAmount,0.0f,2.0f);}

// ---------------------------------------------------------------------------
// Artwork, generated from the WAD's palette (as acid.cpp's), cached in images
// under keys clear of acid, blood, walls and lumps.
constexpr int fxKeyBase=-0x5D000000;
enum { V_SPLAT=0,V_SPLATS=4,V_POOL=8,V_POOLS=2,V_DRIP=12,V_FLAME=16,V_FLAMES=8,V_COUNT=24 };
// The burnt crust of a splat, pool or drip.
int burntOf(int v) {return v<V_POOL?v+4:v<V_DRIP?v+2:v+1;}
std::unordered_map<uint32_t,byte> nearestCache;
byte paletteIndex(int r,int g,int b) {
    r=std::clamp(r,0,255);g=std::clamp(g,0,255);b=std::clamp(b,0,255);
    uint32_t key=(uint32_t)r<<16|(uint32_t)g<<8|(uint32_t)b;
    auto found=nearestCache.find(key);if(found!=nearestCache.end())return found->second;
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    int best=INT_MAX;byte match=0;
    for(int i=0;i<256;++i) {
        int dr=pal[i*3]-r,dg=pal[i*3+1]-g,db=pal[i*3+2]-b,d=3*dr*dr+4*dg*dg+2*db*db;
        if(d<best){best=d;match=(byte)i;}
    }
    return nearestCache[key]=match;
}
byte green(float t) {t=std::clamp(t,0.0f,1.0f);return paletteIndex(int(10+109*t),int(24+231*t),int(6+105*t));}
byte rgb(int r,int g,int b) {return paletteIndex(r,g,b);}
struct Canvas {
    int w,h;std::vector<byte> px,mask;
    Canvas(int width,int height):w(width),h(height),px((size_t)width*height*2,0),mask((size_t)width*height,0) {}
    void put(int x,int y,byte index,byte glow=0) {
        if(x<0||y<0||x>=w||y>=h)return;
        size_t i=(size_t)y*w+x;px[i*2]=index;px[i*2+1]=255;mask[i]=glow;
    }
};
// City-block distance to the nearest texel on the other side of the edge.
std::vector<int> distanceTo(const std::vector<char> &inside,int w,int h,bool fromOutside) {
    const int far=1<<20;
    std::vector<int> d((size_t)w*h);
    for(size_t i=0;i<d.size();++i)d[i]=(inside[i]!=0)==fromOutside?far:0;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        int &v=d[(size_t)y*w+x];
        if(fromOutside&&(x==0||y==0||x==w-1||y==h-1)&&v)v=std::min(v,1);
        if(x>0)v=std::min(v,d[(size_t)y*w+x-1]+1);
        if(y>0)v=std::min(v,d[(size_t)(y-1)*w+x]+1);
    }
    for(int y=h-1;y>=0;--y)for(int x=w-1;x>=0;--x) {
        int &v=d[(size_t)y*w+x];
        if(x<w-1)v=std::min(v,d[(size_t)y*w+x+1]+1);
        if(y<h-1)v=std::min(v,d[(size_t)(y+1)*w+x]+1);
    }
    return d;
}
// A splat (32) or a pool (64): blobs, and for splats arms flung outward
// ending in droplets, specks beyond. The same shape fresh and burnt.
std::vector<char> splatShape(int size,uint32_t seed,bool pool) {
    struct Blob { float x,y,r; };
    std::vector<Blob> blobs;
    float c=size*0.5f;
    if(pool) {
        int count=5+int(unit(seed,1)*4);
        blobs.push_back({c,c,size*0.2f});
        for(int i=0;i<count;++i) {
            float a=unit(seed,2,i)*2*doomPi,r=size*(0.1f+0.18f*unit(seed,3,i));
            blobs.push_back({c+std::cos(a)*r,c+std::sin(a)*r,size*(0.09f+0.08f*unit(seed,4,i))});
        }
    } else {
        blobs.push_back({c,c,5.5f+2.5f*unit(seed,1)});
        int arms=5+int(unit(seed,2)*5);
        for(int k=0;k<arms;++k) {
            float a=(k+unit(seed,3,k)*0.7f)*2*doomPi/arms,len=6+8*unit(seed,4,k),r=2.2f+1.2f*unit(seed,5,k);
            for(float s=2;s<len;s+=1.5f)blobs.push_back({c+std::cos(a)*s,c+std::sin(a)*s,r*(1-0.6f*s/len)});
            blobs.push_back({c+std::cos(a)*(len+1.5f),c+std::sin(a)*(len+1.5f),0.9f+0.9f*unit(seed,6,k)}); // the droplet at its end
        }
    }
    std::vector<char> inside((size_t)size*size,0);
    for(int y=1;y<size-1;++y)for(int x=1;x<size-1;++x) {
        float px=x+0.5f,py=y+0.5f,field=0;
        for(const Blob &b:blobs){float dx=px-b.x,dy=py-b.y;field+=b.r*b.r/std::max(0.3f,dx*dx+dy*dy);}
        float edge=1.0f+(valueNoise((float)x,(float)y,3,seed^1u)-0.5f)*0.6f;
        inside[(size_t)y*size+x]=field>edge;
    }
    // Loose specks.
    int specks=pool?10:7;
    for(int k=0;k<specks;++k) {
        float a=unit(seed,7,k)*2*doomPi,r=size*(pool?0.36f:0.3f+0.17f*unit(seed,8,k));
        int x=(int)(c+std::cos(a)*r),y=(int)(c+std::sin(a)*r);
        if(x>0&&y>0&&x<size-1&&y<size-1)inside[(size_t)y*size+x]=1;
    }
    return inside;
}
Canvas makeSplat(int size,uint32_t seed,bool pool,bool burnt) {
    Canvas c(size,size);
    auto inside=splatShape(size,seed,pool);
    auto depth=distanceTo(inside,size,size,true),reach=distanceTo(inside,size,size,false);
    for(int y=0;y<size;++y)for(int x=0;x<size;++x) {
        size_t i=(size_t)y*size+x;
        float h=hashUnit(x,y,seed^0x33u),n=valueNoise((float)x,(float)y,pool?6.0f:3.0f,seed^0x44u);
        if(!inside[i]) {
            // Corroded specks round the stain (scorched black when burnt).
            int r=reach[i];
            if(r>=1&&r<=2&&h<0.32f-0.12f*r)c.put(x,y,burnt?(h<0.1f?rgb(11,11,9):rgb(27,25,19)):(h<0.12f?rgb(19,19,15):rgb(35,31,19)));
            continue;
        }
        int d=depth[i];
        if(!burnt) {
            if(d==1) c.put(x,y,h<0.4f?green(0.16f):rgb(43,51,19));
            else if(h<0.035f&&d>=2) c.put(x,y,green(1.0f),255);                      // bright glints that glow
            else if(h<0.1f) c.put(x,y,green(0.72f),120);
            else if(d==2) c.put(x,y,green(0.28f+0.1f*n));
            else c.put(x,y,green(0.34f+0.38f*n+(n>0.72f?0.12f:0)),n>0.8f?60:0);    // the body, brighter where thick
        } else {
            if(d==1) c.put(x,y,h<0.4f?rgb(47,43,23):rgb(35,31,19));                  // dried rim
            else if(h<0.018f&&d>=2) c.put(x,y,h<0.007f?rgb(235,130,35):rgb(167,51,11),255); // embers in the crust
            else if(h<0.06f) c.put(x,y,rgb(87,87,79));                               // grey ash
            else if(n<0.22f) c.put(x,y,h<0.5f?rgb(17,19,11):rgb(27,29,15));           // charred
            else if(n<0.62f) c.put(x,y,h<0.5f?rgb(35,51,17):rgb(43,59,19));          // dark green crust
            else c.put(x,y,h<0.5f?rgb(59,79,23):green(0.26f),h<0.08f?60:0);          // a little acid left
        }
    }
    return c;
}
Canvas makeDrip(uint32_t seed,bool burnt) {
    Canvas c(3,40);
    for(int y=0;y<36;++y)c.put(1,y,burnt?(hashUnit(1,y,seed)<0.5f?rgb(27,35,15):rgb(19,21,13)):green(0.25f+0.2f*valueNoise(0,(float)y,3,seed)));
    for(int y=36;y<40;++y)for(int x=0;x<3;++x)
        if(x==1||(y>36&&y<39))c.put(x,y,burnt?rgb(31,39,17):(x==1&&y==37?green(0.85f):green(0.4f)),!burnt&&x==1&&y==37?200:0);
    return c;
}
// A Doom-ish pixel flame, 16 by 28, eight frames: a tongue of heat whose
// noise climbs, white-yellow at its root to dark red at its tips.
Canvas makeFlame(int frame,uint32_t seed) {
    const int W=16,H=28;
    Canvas c(W,H);
    for(int y=0;y<H;++y)for(int x=0;x<W;++x) {
        float up=(H-1-y)/(float)(H-1);
        float sway=std::sin(up*3.1f+frame*0.785f)*1.6f*up;
        float half=(W*0.5f)*(1-std::pow(up,2.2f))+0.8f;
        float n=valueNoise((float)x*1.3f,(float)y+frame*3.5f,3,seed),m=valueNoise((float)x*2.0f,(float)y*0.7f+frame*5.0f,2,seed^7u);
        float heat=1-std::abs(x+0.5f-W*0.5f-sway)/half;
        heat=heat*(1.15f-up*0.75f)+(n-0.5f)*0.5f+(m-0.5f)*0.3f*up;
        if(up<0.12f)heat+=0.15f;
        if(heat<0.16f)continue;
        byte index=heat>0.92f?rgb(255,255,215):heat>0.72f?rgb(255,231,75):heat>0.52f?rgb(255,159,35):heat>0.34f?rgb(223,83,11):heat>0.24f?rgb(167,35,7):rgb(111,19,3);
        c.put(x,y,index);
    }
    return c;
}
Image &fxImage(int variant) {
    int key=fxKeyBase+variant;
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)variant*0x9e3779b9u+0xe91c0b5au);
    Canvas c(1,1);
    int left=0,top=0;
    if(variant<V_POOL){int v=variant%4;c=makeSplat(32,hash32(v*7919u+0x5eedu),false,variant>=4);}
    else if(variant<V_DRIP){int v=(variant-V_POOL)%2;c=makeSplat(64,hash32(v*104729u+0xb00bu),true,variant>=V_POOL+2);}
    else if(variant<V_FLAME)c=makeDrip(0xd1e5u,variant!=V_DRIP);
    else {c=makeFlame(variant-V_FLAME,0xf1a3e5u);left=8;top=28;}
    bool glowing=std::any_of(c.mask.begin(),c.mask.end(),[](byte m){return m!=0;});
    return images.emplace(key,upload(c.w,c.h,c.px.data(),left,top,glowing?c.mask.data():nullptr)).first->second;
}

// ---------------------------------------------------------------------------
// The map's lines in a grid, for tracing globs cheaply.
constexpr float gridCell=128;
float gridX=0,gridY=0;int gridW=0,gridH=0;
std::vector<std::vector<int>> gridLines;
std::vector<unsigned> lineStamp;unsigned stampNow=0;
std::vector<int> leafSector;
void buildGrid() {
    gridLines.clear();lineStamp.assign(numlines,0);stampNow=0;
    float minX=1e9f,minY=1e9f,maxX=-1e9f,maxY=-1e9f;
    for(int i=0;i<numvertexes;++i){float x=units(vertexes[i].x),y=units(vertexes[i].y);minX=std::min(minX,x);minY=std::min(minY,y);maxX=std::max(maxX,x);maxY=std::max(maxY,y);}
    if(numvertexes<=0){gridW=gridH=0;return;}
    gridX=minX-1;gridY=minY-1;gridW=int((maxX-gridX)/gridCell)+2;gridH=int((maxY-gridY)/gridCell)+2;
    gridLines.assign((size_t)gridW*gridH,{});
    for(int i=0;i<numlines;++i) {
        float ax=units(lines[i].v1->x),ay=units(lines[i].v1->y),bx=units(lines[i].v2->x),by=units(lines[i].v2->y);
        int x0=int((std::min(ax,bx)-gridX)/gridCell),x1=int((std::max(ax,bx)-gridX)/gridCell);
        int y0=int((std::min(ay,by)-gridY)/gridCell),y1=int((std::max(ay,by)-gridY)/gridCell);
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x)gridLines[(size_t)y*gridW+x].push_back(i);
    }
    leafSector.assign(floors.size(),-1);
    for(int s=0;s<numsectors&&s<(int)sectorFloors.size();++s)for(int leaf:sectorFloors[s])if(leaf>=0&&leaf<(int)leafSector.size())leafSector[leaf]=s;
}
// Where a step from a to b first meets the map: a wall (line, side facing
// a, section as in wallSpan), a floor or ceiling, or the sky (gone).
enum { HIT_NONE,HIT_WALL,HIT_FLOOR,HIT_CEILING,HIT_GONE };
struct Hit { int kind=HIT_NONE;float x=0,y=0,z=0;int line=-1,side=0,section=0,sector=-1; };
Hit traceStep(float x0,float y0,float z0,float x1,float y1,float z1,int start) {
    Hit hit;
    float dx=x1-x0,dy=y1-y0,dz=z1-z0;
    struct Crossing { float t;int line; };
    Crossing found[48];int count=0;
    if(gridW>0) {
        int cx0=std::clamp(int((std::min(x0,x1)-gridX)/gridCell),0,gridW-1),cx1=std::clamp(int((std::max(x0,x1)-gridX)/gridCell),0,gridW-1);
        int cy0=std::clamp(int((std::min(y0,y1)-gridY)/gridCell),0,gridH-1),cy1=std::clamp(int((std::max(y0,y1)-gridY)/gridCell),0,gridH-1);
        ++stampNow;
        for(int cy=cy0;cy<=cy1;++cy)for(int cx=cx0;cx<=cx1;++cx)for(int i:gridLines[(size_t)cy*gridW+cx]) {
            if(lineStamp[i]==stampNow)continue;
            lineStamp[i]=stampNow;
            const line_t &line=lines[i];
            float ax=units(line.v1->x),ay=units(line.v1->y),ex=units(line.v2->x)-ax,ey=units(line.v2->y)-ay;
            float det=dx*ey-dy*ex;if(std::abs(det)<1e-9f)continue;
            float ox=ax-x0,oy=ay-y0,t=(ox*ey-oy*ex)/det,u=(ox*dy-oy*dx)/det;
            if(t>0&&t<=1&&u>=0&&u<=1&&count<48)found[count++]={t,i};
        }
    }
    std::sort(found,found+count,[](const Crossing &a,const Crossing &b){return a.t<b.t;});
    int cur=start;float from=0;
    auto planes=[&](float t0,float t1)->bool {
        const sector_t &s=sectors[cur];
        float fl=floorZ(&s),ce=ceilZ(&s),za=z0+dz*t0,zb=z0+dz*t1;
        if(zb<fl&&dz<0) {
            float t=std::clamp((fl-z0)/dz,t0,t1);
            hit.kind=HIT_FLOOR;hit.x=x0+dx*t;hit.y=y0+dy*t;hit.z=fl;hit.sector=cur;return true;
        }
        if(zb>ce&&dz>0) {
            float t=std::clamp((ce-z0)/dz,t0,t1);
            hit.kind=s.ceilingpic==skyflatnum?HIT_GONE:HIT_CEILING;hit.x=x0+dx*t;hit.y=y0+dy*t;hit.z=ce;hit.sector=cur;return true;
        }
        (void)za;return false;
    };
    for(int n=0;n<count;++n) {
        float t=found[n].t;
        if(planes(from,t))return hit;
        const line_t &line=lines[found[n].line];
        float ax=units(line.v1->x),ay=units(line.v1->y),ex=units(line.v2->x)-ax,ey=units(line.v2->y)-ay;
        int side=ex*(y0-ay)-ey*(x0-ax)>=0?1:0;
        const sector_t *front=side?line.backsector:line.frontsector,*back=side?line.frontsector:line.backsector;
        if(!front)continue;
        float at=z0+dz*t;int section=-1;
        if(!back)section=0;
        else if(at>=ceilZ(back)) {
            if(front->ceilingpic==skyflatnum&&back->ceilingpic==skyflatnum){hit.kind=HIT_GONE;return hit;}
            section=1;
        }
        else if(at<=floorZ(back))section=2;
        if(section>=0) {
            hit.kind=HIT_WALL;hit.x=x0+dx*t;hit.y=y0+dy*t;hit.z=at;hit.line=found[n].line;hit.side=side;hit.section=section;hit.sector=int(front-sectors);
            return hit;
        }
        cur=int(back-sectors);from=t;
    }
    planes(from,1);
    return hit;
}

// ---------------------------------------------------------------------------
// This level's show.
struct Blast {
    float x,y,z;int sector;uint32_t seed;int sprite;
    int ruptureTic,burstTic=-1;
    bool fireSpawned=false,logged=false,lit=false;
    int globs=0,floorSplats=0,wallSplats=0,ceilingSplats=0,pools=0,burning=0;
    float lastFire=0; // when its last flame dies
    double cost=0;
};
struct Glob { int blast;float x,y,z,vx,vy,vz,px,py,pz;float size;int sector;bool burning=false;int generation=0;int born; };
struct Particle { float x,y,z,vx,vy,vz,born,life,size,gravity,alpha,grow;std::array<float,3> color,cool;int kind;int sector=-1; };
enum { P_MIST,P_DROP,P_SPARK,P_SMOKE };
struct FlatSplat {
    int blast,sector,variant;bool ceiling,pool,hidden=false,checked=false;
    float x,y,size,born,grow=0,igniteAt=-1,burnFor=0,fadeStart=-1;
    uint32_t seed;std::vector<Vertex> pieces;
    std::array<std::array<float,3>,2> checks{};
};
struct WallSplat {
    int blast,line,side,section,variant;bool flip,hidden=false,checked=false;
    float along,dz,size,stretch,born,igniteAt=-1,burnFor=0,fadeStart=-1,dripU=0,dripLength=0;
    uint32_t seed;
};
struct Tracked { int ruptureTic,blast;bool seen; };
std::vector<Blast> blasts;
std::vector<Glob> globs;
std::vector<Particle> particles;
std::vector<FlatSplat> flats;
std::vector<WallSplat> walls;
std::unordered_map<const mobj_t*,Tracked> tracked;
unsigned level=~0u;int simTic=-1,detectTic=-1;unsigned hiddenRevision=~0u;
bool logging=false;

void reset() {
    blasts.clear();globs.clear();particles.clear();flats.clear();walls.clear();tracked.clear();
    simTic=-1;detectTic=-1;hiddenRevision=~0u;
}
float now() {return gameSeconds();}
float ticTime(int tic) {return tic/(float)TICRATE;}
float burstTime(const Blast &b) {return b.burstTic>=0?ticTime(b.burstTic):1e9f;}
float burnLevel(float igniteAt,float burnFor,float t) {
    if(igniteAt<0||t<igniteAt||burnFor<=0)return 0;
    float a=(t-igniteAt)/burnFor;if(a>=1)return 0;
    float rise=std::min(1.0f,(t-igniteAt)/0.18f),fall=a<0.5f?1:1-(a-0.5f)/0.5f;
    return rise*fall;
}
bool burntBy(float igniteAt,float burnFor,float t) {return igniteAt>=0&&t>igniteAt+burnFor*0.42f;}

void addParticle(const Particle &p) {
    if(particles.size()>=maxParticles)return;
    particles.push_back(p);
    if(particles.back().sector<0)particles.back().sector=sectorAt(p.x,p.y); // its floor, ceiling and light from here on
}
// Too many: the oldest start to wash away (gone 1.5 s later).
template<class T> void capSplats(std::vector<T> &list,size_t cap,float t) {
    size_t live=0;for(const T &s:list)if(s.fadeStart<0)++live;
    for(T &s:list) {if(live<=cap)break;if(s.fadeStart<0){s.fadeStart=t;--live;}}
    if(list.size()>cap+cap/2)list.erase(list.begin(),list.begin()+(list.size()-cap-cap/2));
}
bool liquidFloor(int s) {return ((size_t)s<sectorMist.size()&&sectorMist[s].liquid)||Game_DamagingFloor(sectors[s].special)||sectors[s].floorpic==skyflatnum;}

// A rotated rectangle on a floor or ceiling, clipped to its sector's leaves
// and to neighbours at the same height (as acid.cpp's flatDecal). Pieces
// keep the sector in their mode; their z is read each frame.
void clipFlat(FlatSplat &d,float halfU,float halfV,float angle,bool flip,const Image &image) {
    const sector_t &home=sectors[d.sector];
    float z=d.ceiling?ceilZ(&home):floorZ(&home);
    float c=std::cos(angle),s=std::sin(angle),reach=std::hypot(halfU,halfV);
    Point across={c,s},up={-s,c};
    auto corner=[&](float u,float v){return Point{d.x+across.x*u+up.x*v,d.y+across.y*u+up.y*v};};
    std::vector<Point> square={corner(-halfU,-halfV),corner(halfU,-halfV),corner(halfU,halfV),corner(-halfU,halfV)};
    for(int leaf=0;leaf<(int)floors.size()&&leaf<(int)leafSector.size();++leaf) {
        int own=leafSector[leaf];
        if(own<0)continue;
        const auto &b=floorBounds[leaf];
        if(b[2]<d.x-reach||b[0]>d.x+reach||b[3]<d.y-reach||b[1]>d.y+reach)continue;
        if(own!=d.sector) {
            const sector_t &o=sectors[own];
            if(d.ceiling?(o.ceilingpic==skyflatnum||std::abs(ceilZ(&o)-z)>0.5f):(liquidFloor(own)||std::abs(floorZ(&o)-z)>0.5f))continue;
        }
        auto polygon=floors[leaf];
        for(size_t n=0;n<square.size()&&!polygon.empty();++n) {
            Point a=square[n],e=square[(n+1)%square.size()];
            polygon=clip(polygon,a,{e.x-a.x,e.y-a.y},false);
        }
        auto vertex=[&](Point p) {
            float u=(p.x-d.x)*across.x+(p.y-d.y)*across.y+halfU,v=halfV-((p.x-d.x)*up.x+(p.y-d.y)*up.y);
            u*=image.width/(2*halfU);v*=image.height/(2*halfV);
            if(flip)v=image.height-v;
            Vertex out{};out.x=p.x;out.y=p.y;out.z=0;out.u=u;out.v=v;out.mode=MODE_BLOOD|sectorMode(&sectors[own]);
            return out;
        };
        for(size_t n=1;n+1<polygon.size();++n)
            for(Point p:{polygon[0],polygon[n],polygon[n+1]})d.pieces.push_back(vertex(p));
    }
    float into=d.ceiling?1:-1;
    d.checks={std::array<float,3>{d.x,d.y,z+into},std::array<float,3>{d.x,d.y,z-into}};
}
// When a splat lands: does (and when does) it catch fire.
void planFire(const Blast &b,float x,float y,float landed,bool burningGlob,bool ceiling,bool pool,uint32_t seed,float size,float &igniteAt,float &burnFor) {
    igniteAt=-1;burnFor=0;
    float dist=std::hypot(x-b.x,y-b.y),burst=burstTime(b);
    if(ceiling) {
        // Ceilings only char where the fireball reaches.
        if(dist<150+60*amount()&&burst<1e8f){igniteAt=std::max(landed,burst+fireballDelay+0.1f);burnFor=0.4f;}
        return;
    }
    if(burningGlob){igniteAt=landed+0.03f;burnFor=1.6f+2.2f*unit(seed,41)+size*0.02f;return;}
    float chance=pool?1.0f:0.5f;
    if(unit(seed,42)>=chance||burst>1e8f)return;
    igniteAt=std::max(landed+0.05f,burst+0.06f+dist/flameRun);
    if(igniteAt>burst+3.0f){igniteAt=-1;return;}
    burnFor=(pool?3.6f+2.6f*unit(seed,43):1.4f+2.4f*unit(seed,43))+size*0.012f;
}
void addFlat(int blast,int sector,float x,float y,float size,float stretch,float angle,bool ceiling,bool pool,float born,bool burningGlob,uint32_t seed) {
    if(sector<0||sector>=numsectors)return;
    const sector_t &s=sectors[sector];
    if(ceiling?s.ceilingpic==skyflatnum:liquidFloor(sector))return;
    FlatSplat d;d.blast=blast;d.sector=sector;d.ceiling=ceiling;d.pool=pool;d.x=x;d.y=y;d.size=size;d.born=born;d.seed=seed;
    d.variant=pool?V_POOL+int(seed%V_POOLS):V_SPLAT+int(seed%V_SPLATS);
    d.grow=pool?0.7f:0.08f;
    const Image &image=fxImage(d.variant);
    clipFlat(d,size*0.5f*stretch,size*0.5f,angle,unit(seed,9)<0.5f,image);
    if(d.pieces.empty())return;
    planFire(blasts[blast],x,y,born,burningGlob,ceiling,pool,seed,size,d.igniteAt,d.burnFor);
    Blast &b=blasts[blast];
    (pool?b.pools:ceiling?b.ceilingSplats:b.floorSplats)++;
    if(d.igniteAt>=0&&!ceiling)++b.burning;
    flats.push_back(std::move(d));
    capSplats(flats,maxFlat,born);
}
void addWall(int blast,const Hit &hit,float size,float born,bool burningGlob,uint32_t seed) {
    WallSpan span;if(!wallSpan(lines[hit.line],hit.side,hit.section,span))return;
    if(hit.section==1) {
        const line_t &line=lines[hit.line];
        const sector_t *front=sides[line.sidenum[hit.side]].sector;
        if(front->ceilingpic==skyflatnum)return;
    }
    float ex=span.b.x-span.a.x,ey=span.b.y-span.a.y,len=std::hypot(ex,ey);if(len<2)return;
    if(hit.z<span.bottom-1||hit.z>span.top+1)return;
    WallSplat w;w.blast=blast;w.line=hit.line;w.side=hit.side;w.section=hit.section;w.seed=seed;
    w.along=std::clamp(((hit.x-span.a.x)*ex+(hit.y-span.a.y)*ey)/len,0.0f,len);
    w.dz=std::clamp(hit.z,span.bottom,span.top)-span.anchor;w.size=size;w.stretch=1+0.5f*unit(seed,11);w.born=born;
    w.variant=V_SPLAT+int(seed%V_SPLATS);w.flip=unit(seed,12)<0.5f;
    if(unit(seed,13)<0.55f){w.dripU=(unit(seed,14)-0.5f)*size*0.4f;w.dripLength=10+24*unit(seed,15);}
    float ignite,burn;planFire(blasts[blast],hit.x,hit.y,born,burningGlob,false,false,seed,size,ignite,burn);
    if(ignite>=0&&unit(seed,16)<0.55f){w.igniteAt=ignite;w.burnFor=burn*0.7f;}
    Blast &b=blasts[blast];++b.wallSplats;
    walls.push_back(w);
    capSplats(walls,maxWall,born);
}
// Droplets thrown off a landing glob.
void splash(float x,float y,float z,float nx,float ny,float nz,float born,uint32_t seed,int count,bool burning) {
    for(int k=0;k<count;++k) {
        float a=unit(seed,20,k)*2*doomPi,sp=30+70*unit(seed,21,k);
        Particle p{};p.x=x+nx*1.5f;p.y=y+ny*1.5f;p.z=z+nz*1.5f;
        p.vx=std::cos(a)*sp+nx*60;p.vy=std::sin(a)*sp+ny*60;p.vz=nz*60+50+60*unit(seed,22,k);
        p.born=born;p.life=0.25f+0.3f*unit(seed,23,k);p.size=0.7f+0.5f*unit(seed,24,k);p.gravity=gravity;p.alpha=0.95f;
        p.color=burning?std::array<float,3>{1,0.75f,0.25f}:std::array<float,3>{0.35f,1,0.25f};p.cool=burning?std::array<float,3>{0.6f,0.1f,0.02f}:p.color;
        p.kind=P_DROP;addParticle(p);
    }
}
void launchGlob(int blast,float x,float y,float z,float speed,float angle,float rise,float size,bool burning,int generation,int tic) {
    if(globs.size()>=maxGlobs)return;
    Glob g;g.blast=blast;g.x=g.px=x;g.y=g.py=y;g.z=g.pz=z;g.vx=std::cos(angle)*speed;g.vy=std::sin(angle)*speed;g.vz=rise;
    g.size=size;g.sector=sectorAt(x,y);g.burning=burning;g.generation=generation;g.born=tic;
    globs.push_back(g);++blasts[blast].globs;
}
// The acid burst at the rupture.
void rupture(int index,int tic) {
    Blast &b=blasts[index];
    float a=amount(),t=ticTime(tic);
    int count=(int)std::lround((38+22*unit(b.seed,1))*a);
    for(int i=0;i<count;++i) {
        float heavy=unit(b.seed,2,i)<0.18f;
        float ang=unit(b.seed,3,i)*2*doomPi,u=unit(b.seed,4,i);
        float speed=heavy?90+170*u:140+(520+120*a)*std::pow(u,1.4f);
        float rise=heavy?120+140*unit(b.seed,5,i):90+360*unit(b.seed,5,i);
        float size=heavy?2.8f+1.6f*unit(b.seed,6,i):1.1f+1.8f*unit(b.seed,6,i);
        launchGlob(index,b.x+std::cos(ang)*4,b.y+std::sin(ang)*4,b.z+14+18*unit(b.seed,7,i),speed,ang,rise,size,false,0,tic);
    }
    // Fine mist.
    int mist=(int)std::lround(48*a);
    for(int i=0;i<mist;++i) {
        float ang=unit(b.seed,8,i)*2*doomPi,sp=60+260*unit(b.seed,9,i);
        Particle p{};p.x=b.x;p.y=b.y;p.z=b.z+12+22*unit(b.seed,10,i);
        p.vx=std::cos(ang)*sp;p.vy=std::sin(ang)*sp;p.vz=-40+260*unit(b.seed,11,i);
        p.born=t;p.life=0.35f+0.55f*unit(b.seed,12,i);p.size=0.6f+0.7f*unit(b.seed,13,i);p.gravity=380;p.alpha=0.7f;
        p.color={0.4f,1,0.3f};p.cool={0.15f,0.45f,0.1f};p.kind=P_MIST;addParticle(p);
    }
    // Pools: one spreading under the barrel, a few beside it where the
    // spill can run (a clear line along the floor).
    float floor=floorZ(&sectors[b.sector]);
    addFlat(index,b.sector,b.x,b.y,(64+30*unit(b.seed,14))*std::sqrt(std::max(0.25f,a)),1.0f+0.25f*unit(b.seed,15),unit(b.seed,16)*2*doomPi,false,true,t+0.06f,false,hash32(b.seed^0x9001u));
    int side=(int)std::lround((2+2*unit(b.seed,17))*std::min(1.5f,a));
    for(int k=0;k<side;++k) {
        float ang=unit(b.seed,18,k)*2*doomPi,dist=34+44*unit(b.seed,19,k);
        float x=b.x+std::cos(ang)*dist,y=b.y+std::sin(ang)*dist;
        Hit hit=traceStep(b.x,b.y,floor+4,x,y,floor+4,b.sector);
        if(hit.kind!=HIT_NONE)continue;
        int s=sectorAt(x,y);
        if(std::abs(floorZ(&sectors[s])-floor)>2)continue;
        addFlat(index,s,x,y,32+30*unit(b.seed,20,k),1.0f+0.6f*unit(b.seed,21,k),ang,false,true,t+0.15f+0.25f*unit(b.seed,22,k),false,hash32(b.seed^(0x9100u+k)));
    }
}
// The blast: the spill ignites, globs near it catch, a second wave flies.
void burst(int index,int tic) {
    Blast &b=blasts[index];
    float t=ticTime(tic);
    for(FlatSplat &d:flats) if(d.blast==index&&d.igniteAt<0) {
        planFire(b,d.x,d.y,d.born,false,d.ceiling,d.pool,d.seed,d.size,d.igniteAt,d.burnFor);
        if(d.igniteAt>=0&&!d.ceiling)++b.burning;
    }
    for(WallSplat &w:walls) if(w.blast==index&&w.igniteAt<0&&unit(w.seed,16)<0.55f) {
        WallSpan span;if(!wallSpan(lines[w.line],w.side,w.section,span))continue;
        float len=std::hypot(span.b.x-span.a.x,span.b.y-span.a.y);if(len<1)continue;
        float x=span.a.x+(span.b.x-span.a.x)*w.along/len,y=span.a.y+(span.b.y-span.a.y)*w.along/len;
        float ignite,burn;planFire(b,x,y,w.born,false,false,false,w.seed,w.size,ignite,burn);
        if(ignite>=0){w.igniteAt=ignite;w.burnFor=burn*0.7f;}
    }
    for(Glob &g:globs) if(g.blast==index&&!g.burning&&std::hypot(g.x-b.x,g.y-b.y)<280&&unit(b.seed,30,(uint32_t)(&g-globs.data()))<0.7f)g.burning=true;
    float a=amount();
    int count=(int)std::lround((12+8*unit(b.seed,31))*a);
    for(int i=0;i<count;++i) {
        float ang=unit(b.seed,32,i)*2*doomPi;
        launchGlob(index,b.x+std::cos(ang)*6,b.y+std::sin(ang)*6,b.z+20+16*unit(b.seed,33,i),220+460*unit(b.seed,34,i),ang,140+300*unit(b.seed,35,i),1.2f+1.6f*unit(b.seed,36,i),true,0,tic);
    }
    (void)t;
}
// The fireball's sparks and smoke.
void fireball(int index,float t) {
    Blast &b=blasts[index];
    float a=amount();
    int sparks=(int)std::lround(44*a);
    for(int i=0;i<sparks;++i) {
        float ang=unit(b.seed,50,i)*2*doomPi,sp=100+380*unit(b.seed,51,i);
        Particle p{};p.x=b.x;p.y=b.y;p.z=b.z+30+20*unit(b.seed,52,i);
        p.vx=std::cos(ang)*sp;p.vy=std::sin(ang)*sp;p.vz=60+340*unit(b.seed,53,i);
        p.born=t+0.15f*unit(b.seed,54,i);p.life=0.6f+0.9f*unit(b.seed,55,i);p.size=0.6f+0.5f*unit(b.seed,56,i);p.gravity=520;p.alpha=1;
        p.color={1,0.92f,0.5f};p.cool={0.7f,0.12f,0.02f};p.kind=P_SPARK;addParticle(p);
    }
    int smoke=(int)std::lround(14*a)+4;
    for(int i=0;i<smoke;++i) {
        float ang=unit(b.seed,60,i)*2*doomPi,r=10+40*unit(b.seed,61,i);
        Particle p{};p.x=b.x+std::cos(ang)*r;p.y=b.y+std::sin(ang)*r;p.z=b.z+40+40*unit(b.seed,62,i);
        p.vx=std::cos(ang)*(8+16*unit(b.seed,63,i));p.vy=std::sin(ang)*(8+16*unit(b.seed,63,i));p.vz=22+26*unit(b.seed,64,i);
        p.born=t+0.25f+0.6f*unit(b.seed,65,i);p.life=2.6f+2.2f*unit(b.seed,66,i);p.size=0.8f+0.6f*unit(b.seed,67,i);p.grow=0.25f;p.gravity=0;p.alpha=0.24f;
        float g=0.16f+0.08f*unit(b.seed,68,i);p.color={g,g,g*0.95f};p.cool=p.color;p.kind=P_SMOKE;addParticle(p);
    }
}

// One tic of the globs.
void stepGlobs(int tic) {
    float t=ticTime(tic);
    for(size_t n=0;n<globs.size();) {
        Glob &g=globs[n];
        g.px=g.x;g.py=g.y;g.pz=g.z;
        float nx=g.x+g.vx*ticSeconds,ny=g.y+g.vy*ticSeconds,nz=g.z+g.vz*ticSeconds-0.5f*gravity*ticSeconds*ticSeconds;
        g.vz-=gravity*ticSeconds;
        Hit hit=traceStep(g.x,g.y,g.z,nx,ny,nz,g.sector);
        if(hit.kind==HIT_NONE&&tic-g.born<TICRATE*4) {
            g.x=nx;g.y=ny;g.z=nz;g.sector=sectorAt(nx,ny);
            // Burning globs leave sparks behind.
            if(g.burning&&unit((uint32_t)n*977u+tic,70)<0.5f) {
                Particle p{};p.x=g.x;p.y=g.y;p.z=g.z;p.vx=g.vx*0.1f;p.vy=g.vy*0.1f;p.vz=20;p.born=t;p.life=0.35f;p.size=0.6f;p.gravity=200;p.alpha=1;
                p.color={1,0.8f,0.3f};p.cool={0.5f,0.08f,0.02f};p.kind=P_SPARK;addParticle(p);
            }
            ++n;continue;
        }
        uint32_t seed=hash32(blasts[g.blast].seed^(uint32_t)tic*0x2545f491u^(uint32_t)n*0x9e3779b9u);
        float speed=std::hypot(g.vx,g.vy);
        if(hit.kind==HIT_WALL) {
            addWall(g.blast,hit,g.size*(7+4*unit(seed,1)),t,g.burning,seed);
            const line_t &line=lines[hit.line];
            float ex=units(line.v2->x)-units(line.v1->x),ey=units(line.v2->y)-units(line.v1->y),len=std::max(1e-3f,std::hypot(ex,ey));
            float wx=-ey/len,wy=ex/len;if(hit.side)wx=-wx,wy=-wy; // toward the glob's side
            splash(hit.x,hit.y,hit.z,wx,wy,0,t,seed,3,g.burning);
        } else if(hit.kind==HIT_FLOOR) {
            if(liquidFloor(hit.sector)) splash(hit.x,hit.y,hit.z,0,0,1,t,seed,5,false);
            else {
                float stretch=1+std::min(1.3f,speed/420);
                addFlat(g.blast,hit.sector,hit.x,hit.y,g.size*(7.5f+4*unit(seed,2)),stretch,std::atan2(g.vy,g.vx),false,false,t,g.burning,seed);
                splash(hit.x,hit.y,hit.z,0,0,1,t,seed,g.size>2.4f?4:2,g.burning);
                // Big globs split and bounce on.
                if(g.size>2.4f&&g.generation==0&&speed>120) {
                    for(int k=0;k<2;++k) {
                        float ang=std::atan2(g.vy,g.vx)+(unit(seed,3,k)-0.5f)*1.6f;
                        launchGlob(g.blast,hit.x,hit.y,hit.z+1,speed*(0.3f+0.2f*unit(seed,4,k)),ang,std::abs(g.vz)*0.3f+40,g.size*0.45f,g.burning,1,tic);
                    }
                }
            }
        } else if(hit.kind==HIT_CEILING) {
            addFlat(g.blast,hit.sector,hit.x,hit.y,g.size*(7+4*unit(seed,5)),1+std::min(0.8f,speed/600),std::atan2(g.vy,g.vx),true,false,t,g.burning,seed);
            // Drops fall off it for a while.
            int drops=1+int(unit(seed,6)*3);
            for(int k=0;k<drops;++k) {
                Particle p{};p.x=hit.x+(unit(seed,7,k)-0.5f)*g.size*3;p.y=hit.y+(unit(seed,8,k)-0.5f)*g.size*3;p.z=hit.z-1;
                p.born=t+0.3f+3.5f*unit(seed,9,k);p.life=2.5f;p.size=0.7f;p.gravity=800;p.alpha=1;
                p.color={0.35f,1,0.25f};p.cool=p.color;p.kind=P_DROP;addParticle(p);
            }
        }
        globs[n]=globs.back();globs.pop_back();
    }
}

// ---------------------------------------------------------------------------
// Watching the barrels: once per tic, every barrel in its death chain.
void detect() {
    if(detectTic==leveltime)return;
    detectTic=leveltime;
    for(auto &entry:tracked)entry.second.seen=false;
    for(int i=0;i<numsectors;++i)for(mobj_t *thing=sectors[i].thinglist;thing;thing=thing->snext) {
        int frame=Game_BlastFrame(thing);
        if(frame<0)continue;
        auto found=tracked.find(thing);
        if(found==tracked.end()) {
            Blast b;
            b.x=units(thing->x);b.y=units(thing->y);b.z=units(thing->z);b.sector=i;b.sprite=thing->sprite;
            b.ruptureTic=leveltime;
            b.seed=hash32((uint32_t)thing->x*0x27d4eb2fu^hash32((uint32_t)thing->y*0x165667b1u^(uint32_t)leveltime*0x9e3779b9u));
            if(frame>=GAME_BLAST_BURST)b.burstTic=leveltime;
            blasts.push_back(b);
            int index=(int)blasts.size()-1;
            found=tracked.emplace(thing,Tracked{leveltime,index,true}).first;
            rupture(index,leveltime);
            if(b.burstTic>=0)burst(index,leveltime);
        }
        found->second.seen=true;
        Blast &b=blasts[found->second.blast];
        if(b.burstTic<0&&frame>=GAME_BLAST_BURST){b.burstTic=leveltime;burst(found->second.blast,leveltime);}
    }
    for(auto it=tracked.begin();it!=tracked.end();) {
        if(it->second.seen){++it;continue;}
        Blast &b=blasts[it->second.blast];
        if(b.burstTic<0){b.burstTic=leveltime;burst(it->second.blast,leveltime);}
        it=tracked.erase(it);
    }
}
void logBlasts(float t) {
    for(Blast &b:blasts) {
        if(b.logged||b.burstTic<0||t<burstTime(b)+fireballDelay+1.6f)continue;
        int index=int(&b-blasts.data());
        bool flying=std::any_of(globs.begin(),globs.end(),[&](const Glob &g){return g.blast==index;});
        if(flying)continue;
        float last=burstTime(b)+fireballDelay+1.6f;
        for(const FlatSplat &d:flats)if(d.blast==index&&d.igniteAt>=0)last=std::max(last,d.igniteAt+d.burnFor);
        for(const WallSplat &w:walls)if(w.blast==index&&w.igniteAt>=0)last=std::max(last,w.igniteAt+w.burnFor);
        if(t<last)continue;
        b.logged=true;
        if(logging)fprintf(stderr,"3D epic barrel: at %.0f %.0f %.0f rupture tic %d blast tic %d: globs %d, splats floor %d wall %d ceiling %d, pools %d, burning %d, show %.2f s, sim %.3f ms\n",
                           b.x,b.y,b.z,b.ruptureTic,b.burstTic,b.globs,b.floorSplats,b.wallSplats,b.ceilingSplats,b.pools,b.burning,last-ticTime(b.ruptureTic),b.cost);
    }
}
// -epicbarreltest <tic> [radius] [every]: at that tic, the barrel nearest the
// player takes a deadly hit. Changes gameplay: for testing the show only.
void testTrigger() {
    static int at=-2,radius=1024,every=0;static unsigned fired=~0u;static int next=0;
    if(at==-2) {
        int p=M_CheckParm((char*)"-epicbarreltest");at=p&&p+1<myargc?atoi(myargv[p+1]):-1;
        if(p&&p+2<myargc&&myargv[p+2][0]!='-')radius=atoi(myargv[p+2]);
        if(p&&p+3<myargc&&myargv[p+3][0]!='-')every=atoi(myargv[p+3]);
    }
    if(at<0||leveltime<at)return;
    if(fired!=r_levelserial){fired=r_levelserial;next=at;}
    if(next<0||leveltime<next)return;
    next=every>0?leveltime+every:-1;
    mobj_t *player=players[consoleplayer].mo;if(!player)return;
    players[consoleplayer].cheats|=CF_GODMODE|CF_NOCLIP;player->flags|=MF_NOCLIP; // the watcher is not hurt nor pushed about
    mobj_t *best=nullptr;float bestDistance=(float)radius;
    for(int i=0;i<numsectors;++i)for(mobj_t *thing=sectors[i].thinglist;thing;thing=thing->snext) {
        if(thing->type!=MT_BARREL||thing->health<=0)continue;
        float d=std::hypot(units(thing->x-player->x),units(thing->y-player->y));
        if(d<bestDistance){bestDistance=d;best=thing;}
    }
    if(best){fprintf(stderr,"3D epic barrel test: tic %d, damaging the barrel at %.0f %.0f\n",leveltime,units(best->x),units(best->y));P_DamageMobj(best,player,player,10000);}
    else next=-1;
}
// -statehash: the game state each second, to show the show leaves it alone.
void stateHash() {
    static const bool on=M_CheckParm((char*)"-statehash")!=0;
    static int last=-1;
    if(!on||gamestate!=GS_LEVEL||leveltime==last||leveltime%TICRATE)return;
    last=leveltime;
    uint32_t h=2166136261u;
    auto mix=[&](int v){for(int k=0;k<4;++k){h^=(v>>(8*k))&255;h*=16777619u;}};
    for(int i=0;i<numsectors;++i) {
        mix(sectors[i].floorheight);mix(sectors[i].ceilingheight);
        for(mobj_t *thing=sectors[i].thinglist;thing;thing=thing->snext){mix(thing->x);mix(thing->y);mix(thing->z);mix(thing->health);mix(thing->type);mix(int(thing->state-states));}
    }
    const mobj_t *p=players[consoleplayer].mo;
    fprintf(stderr,"statehash map E%dM%d tic %d hash %08x prnd %d rnd %d player %d %d %d health %d\n",gameepisode,gamemap,leveltime,h,prndindex,rndindex,
            p?p->x>>FRACBITS:0,p?p->y>>FRACBITS:0,p?p->z>>FRACBITS:0,players[consoleplayer].health);
}
// Artwork made at the level's start, not in the middle of an explosion.
void prewarm() {
    for(int v=0;v<V_COUNT;++v)if(v!=14&&v!=15)fxImage(v);
    for(int i=0;i<numsectors;++i)for(mobj_t *thing=sectors[i].thinglist;thing;thing=thing->snext)if(thing->type==MT_BARREL) {
        int sprite=states[thing->info->deathstate].sprite;
        if(sprite>=0&&sprite<numsprites)for(int f=0;f<sprites[sprite].numframes;++f)lumpImage(firstspritelump+sprites[sprite].spriteframes[f].lump[0],false);
        break;
    }
    int smoke=Game_Sprite(GAME_SPRITE_EXPLOSION);
    if(smoke>=0&&smoke<numsprites&&sprites[smoke].numframes>0)lumpImage(firstspritelump+sprites[smoke].spriteframes[sprites[smoke].numframes-1].lump[0],false);
}
void update() {
    if(level!=r_levelserial||leveltime<simTic) {
        reset();level=r_levelserial;buildGrid();
        prewarm();
        if(logging) {
            int count=0;
            for(int i=0;i<numsectors;++i)for(mobj_t *thing=sectors[i].thinglist;thing;thing=thing->snext)if(thing->type==MT_BARREL) {
                // A view for -renderview: from the first of eight directions
                // with a clear line, on a floor near the barrel's.
                float bx=units(thing->x),by=units(thing->y),floor=floorZ(&sectors[i]),vx=bx,vy=by;bool clear=false;
                for(float dist:{320.0f,240.0f,180.0f})for(int k=0;k<8&&!clear;++k) {
                    float a=k*doomPi/4,cx=std::cos(a),cy=std::sin(a),x=bx+cx*dist,y=by+cy*dist;
                    const sector_t &at=sectors[sectorAt(x,y)];
                    WallHit hit;
                    if(std::abs(floorZ(&at)-floor)>24||ceilZ(&at)-floorZ(&at)<72||firstSolidWall(bx,by,floor+40,cx,cy,0,dist+16,hit))continue;
                    vx=x;vy=y;clear=true;
                }
                fprintf(stderr,"3D epic barrel: level barrel at %.0f %.0f %.0f sector %d view %.0f %.0f %.0f\n",bx,by,units(thing->z),i,vx,vy,std::atan2(by-vy,bx-vx)*180/doomPi);++count;
            }
            fprintf(stderr,"3D epic barrel: %d barrels\n",count);
        }
    }
    if(simTic==leveltime)return;
    auto start=std::chrono::steady_clock::now();
    size_t before=blasts.size();
    detect();
    if(simTic<0||leveltime-simTic>TICRATE*2)simTic=leveltime;
    while(simTic<leveltime) {
        ++simTic;stepGlobs(simTic);
        float t=ticTime(simTic);
        for(int i=0;i<(int)blasts.size();++i){Blast &b=blasts[i];if(!b.fireSpawned&&b.burstTic>=0&&t>=burstTime(b)+fireballDelay){b.fireSpawned=true;fireball(i,t);}}
    }
    // Smoke rising from the burning pools.
    float t=ticTime(leveltime);
    if(leveltime%5==0)for(const FlatSplat &d:flats) {
        if(!d.pool||burnLevel(d.igniteAt,d.burnFor,t)<0.3f)continue;
        uint32_t s=hash32(d.seed^(uint32_t)leveltime);
        Particle p{};p.x=d.x+(unit(s,1)-0.5f)*d.size*0.5f;p.y=d.y+(unit(s,2)-0.5f)*d.size*0.5f;p.z=floorZ(&sectors[d.sector])+18;
        p.vx=(unit(s,3)-0.5f)*10;p.vy=(unit(s,4)-0.5f)*10;p.vz=26+14*unit(s,5);p.born=t;p.life=2.2f+1.2f*unit(s,6);p.size=0.6f+0.4f*unit(s,7);p.grow=0.25f;p.alpha=0.18f;
        float g=0.14f+0.06f*unit(s,8);p.color={g,g,g};p.cool=p.color;p.kind=P_SMOKE;addParticle(p);
    }
    particles.erase(std::remove_if(particles.begin(),particles.end(),[&](const Particle &p){return t>p.born+p.life;}),particles.end());
    flats.erase(std::remove_if(flats.begin(),flats.end(),[&](const FlatSplat &d){return d.fadeStart>=0&&t>d.fadeStart+1.5f;}),flats.end());
    walls.erase(std::remove_if(walls.begin(),walls.end(),[&](const WallSplat &d){return d.fadeStart>=0&&t>d.fadeStart+1.5f;}),walls.end());
    logBlasts(t);
    double cost=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    if(blasts.size()>before)blasts.back().cost+=cost;
    else for(Blast &b:blasts)if(!b.logged){b.cost+=cost;break;}
}

// ---------------------------------------------------------------------------
// Drawing.
// Solid maps: a splat goes once a crater reaches it.
void refreshHidden() {
    const lab::MapWorld *world=SV_MapWorld();
    unsigned revision=world?world->revision():0;
    // All again when a crater changed the map, new splats once; at most
    // 64 a frame (the test is not cheap), the rest on the next frames.
    if(revision!=hiddenRevision) {
        hiddenRevision=revision;
        for(FlatSplat &d:flats)d.checked=false;
        for(WallSplat &w:walls)w.checked=false;
    }
    int budget=64;
    for(FlatSplat &d:flats) {
        if(d.checked)continue;
        if(--budget<0)return;
        d.checked=true;d.hidden=false;
        if(world)for(const auto &c:d.checks)d.hidden=d.hidden||SV_Edited(c[0],c[1],c[2])!=0;
    }
    for(WallSplat &w:walls) {
        if(w.checked)continue;
        if(--budget<0)return;
        w.checked=true;w.hidden=false;
        if(!world)continue;
        WallSpan span;if(!wallSpan(lines[w.line],w.side,w.section,span))continue;
        float ex=span.b.x-span.a.x,ey=span.b.y-span.a.y,len=std::hypot(ex,ey);if(len<1)continue;
        float x=span.a.x+ex*w.along/len,y=span.a.y+ey*w.along/len,z=span.anchor+w.dz,nx=ey/len,ny=-ex/len;
        w.hidden=SV_Edited(x-nx,y-ny,z)!=0||SV_Edited(x+nx,y+ny,z)!=0;
    }
}
unsigned glowTint(float glow) {return (unsigned)std::lround(std::clamp(glow,0.0f,1.0f)*255)<<24|0xFFFFFFu;}
// The look of a splat now: its image, wetness, darkness, wash, glow.
struct Look { int variant;float wet,dark,wash,glow,light; };
Look look(int variant,float born,float igniteAt,float burnFor,float fadeStart,float t,float baseLight) {
    Look l{};
    float age=t-born,level=burnLevel(igniteAt,burnFor,t);
    if(burntBy(igniteAt,burnFor,t)) {
        l.variant=burntOf(variant);l.wet=0;l.dark=1;
        float since=t-(igniteAt+burnFor*0.42f);
        l.glow=std::clamp(1-since/(burnFor*0.58f+3.5f),0.0f,1.0f); // embers in the crust fade
        l.glow*=0.75f+0.25f*hashUnit((int)(t*TICRATE)/3,(int)(born*100),0x1234u);
    } else {
        l.variant=variant;l.wet=0.5f*std::clamp(1-age/25,0.0f,1.0f);l.dark=1-0.18f*std::clamp(age/40,0.0f,1.0f);
        l.glow=0.4f+0.5f*std::clamp(1-age/20,0.0f,1.0f);
    }
    l.light=std::max(baseLight,level>0?0.45f+0.55f*level:0.0f);
    l.wash=fadeStart>=0?std::clamp((t-fadeStart)/1.5f,0.0f,0.875f):0;
    return l;
}
struct Flame { float x,y,z,scale;uint32_t seed;int sector;float level,distance=0; };
std::vector<Flame> flames;
size_t debugVertices=0,debugCandidates=0;
// Kept only if it may be seen: in front, not too far.
void addFlame(const Uniforms &camera,Flame f) {
    ++debugCandidates;
    float dx=f.x-camera.eye[0],dy=f.y-camera.eye[1],dz=f.z-camera.eye[2];
    if(dx*camera.forward[0]+dy*camera.forward[1]+dz*camera.forward[2]<-48)return;
    f.distance=dx*dx+dy*dy;
    if(f.distance>1800.0f*1800.0f||f.distance<40.0f*40.0f)return; // none in the eye's face
    flames.push_back(f);
}
void drawFlats(const Uniforms &camera,float t) {
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    for(size_t k=0;k<flats.size();++k) {
        FlatSplat &d=flats[k];
        if(d.hidden||t<d.born)continue;
        const sector_t &home=sectors[d.sector];
        float z=d.ceiling?ceilZ(&home):floorZ(&home);
        float dx=d.x-ex,dy=d.y-ey,dz=z-ez,reach=d.size,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        float level=burnLevel(d.igniteAt,d.burnFor,t);
        if(level>0&&!d.ceiling) {
            // Flames over the burning patch.
            int count=d.pool?std::clamp(int(d.size/8),3,14):std::clamp(int(d.size/9),1,4);
            for(int n=0;n<count;++n) {
                float r=d.size*0.36f*std::sqrt(unit(d.seed,80,n)),a=unit(d.seed,81,n)*2*doomPi;
                float local=level*std::clamp((t-d.igniteAt)*6-r/std::max(1.0f,d.size)*2,0.0f,1.0f); // spreads from its middle
                if(local<=0.02f)continue;
                addFlame(camera,{d.x+std::cos(a)*r,d.y+std::sin(a)*r,z,(d.pool?1.35f:0.75f+d.size/30)*(0.7f+0.6f*unit(d.seed,82,n)),hash32(d.seed+n*7919u),d.sector,local});
            }
        }
        if(distance-reach>1600||dx*camera.forward[0]+dy*camera.forward[1]+dz*camera.forward[2]<-reach)continue;
        if(d.ceiling?ez>z:ez<z)continue;
        Look l=look(d.variant,d.born,d.igniteAt,d.burnFor,d.fadeStart,t,0);
        fxImage(l.variant);
        auto &out=batches[fxKeyBase+l.variant];
        unsigned tint=glowTint(l.glow);
        float homeLight=std::max(lighting(&home),l.light);unsigned homeMode=sectorMode(&home)>>MODE_SECTOR_SHIFT;
        float age=t-d.born,grow=d.grow>0?0.3f+0.7f*std::min(1.0f,std::floor(age/d.grow*8)/8):1;
        float lift=decalLift(d.x,d.y,camera)+0.02f*(k%5)+(d.pool?0:0.04f),direction=d.ceiling?-1:1;
        debugVertices+=d.pieces.size();
        for(const Vertex &piece:d.pieces) {
            Vertex v=piece;
            unsigned own=v.mode>>MODE_SECTOR_SHIFT;
            const sector_t *sector=own>0&&own<=(unsigned)numsectors?&sectors[own-1]:&home;
            if(grow<1){v.x=d.x+(v.x-d.x)*grow;v.y=d.y+(v.y-d.y)*grow;}
            v.z=(own==homeMode?z:d.ceiling?ceilZ(sector):floorZ(sector))+direction*lift;
            v.light=own==homeMode?homeLight:std::max(lighting(sector),l.light);v.red=l.wet;v.green=l.dark;v.blue=l.wash;v.lampTint=tint;
            out.push_back(v);
        }
    }
}
void drawWalls(const Uniforms &camera,float t) {
    for(const WallSplat &d:walls) {
        if(d.hidden||t<d.born)continue;
        WallSpan span;if(!wallSpan(lines[d.line],d.side,d.section,span))continue;
        float ex=span.b.x-span.a.x,ey=span.b.y-span.a.y,len=std::hypot(ex,ey);
        if(len<1)continue;
        float tx=ex/len,ty=ey/len,cx=span.a.x+tx*d.along,cy=span.a.y+ty*d.along;
        const line_t &line=lines[d.line];const sector_t *front=sides[line.sidenum[d.side]].sector;
        float zc=span.anchor+d.dz,level=burnLevel(d.igniteAt,d.burnFor,t);
        if(level>0) {
            int count=d.size>18?2:1;
            for(int n=0;n<count;++n) {
                float u=(unit(d.seed,90,n)-0.5f)*d.size*0.5f;
                float base=std::max(span.bottom,zc-d.size*0.3f);
                addFlame(camera,{cx+tx*u+ty*2.5f,cy+ty*u-tx*2.5f,base,(0.7f+d.size/40)*(0.8f+0.4f*unit(d.seed,91,n)),hash32(d.seed+n*31u),int(front-sectors),level});
            }
        }
        if(std::hypot(cx-camera.eye[0],cy-camera.eye[1])>1600)continue;
        if(ex*(camera.eye[1]-span.a.y)-ey*(camera.eye[0]-span.a.x)>0)continue; // the back of the wall
        Look l=look(d.variant,d.born,d.igniteAt,d.burnFor,d.fadeStart,t,lighting(front));
        const Image &image=fxImage(l.variant);
        float h=d.size*0.5f,hu=h*d.stretch*0.8f;
        float u0=std::max(0.0f,d.along-hu),u1=std::min(len,d.along+hu),z0=std::max(span.bottom,zc-h*d.stretch),z1=std::min(span.top,zc+h);
        if(u1<=u0||z1<=z0)continue;
        float light=l.light;
        if(std::abs(ey)<0.01f)light=std::max(0.1f,light-0.04f);
        if(std::abs(ex)<0.01f)light=std::min(1.0f,light+0.04f);
        float lift=decalLift(cx,cy,camera)+0.3f,nx=ty*lift,ny=-tx*lift;
        unsigned mode=MODE_BLOOD|sectorMode(front),tint=glowTint(l.glow);
        auto vertex=[&](float u,float z,float s,float tt) {
            Vertex v={span.a.x+tx*u+nx,span.a.y+ty*u+ny,z,s,tt,light,mode,l.wet*0.5f,l.dark,l.wash};
            bakeWallCoordinates(line,d.side,u,v);
            v.lampTint=tint;
            return v;
        };
        auto texU=[&](float u){float s=(u-(d.along-hu))/(2*hu);return (d.flip?1-s:s)*image.width;};
        auto texV=[&](float z){return ((zc+h)-z)/(h+h*d.stretch)*image.height;};
        quad(batches[fxKeyBase+l.variant],vertex(u0,z1,texU(u0),texV(z1)),vertex(u1,z1,texU(u1),texV(z1)),
             vertex(u1,z0,texU(u1),texV(z0)),vertex(u0,z0,texU(u0),texV(z0)));
        // A run of acid down from it, growing over three seconds in four-tic steps.
        if(d.dripLength>0) {
            int dripVariant=burntBy(d.igniteAt,d.burnFor,t)?burntOf(V_DRIP):V_DRIP;
            const Image &drip=fxImage(dripVariant);
            float age=std::floor((t-d.born-0.2f)*TICRATE/4)*4/TICRATE;
            if(age<=0)continue;
            float grow=std::min(1.0f,age/3),length=std::round(d.dripLength*(1-(1-grow)*(1-grow))),u=d.along+d.dripU;
            float top=zc-h*0.3f,bottom=std::max(span.bottom,top-length);
            if(length<1||top<=bottom||u<0.5f||u>len-1.5f)continue;
            float shown=std::min((float)drip.height,top-bottom);
            quad(batches[fxKeyBase+dripVariant],vertex(u,top,0,drip.height-shown),vertex(u+drip.width,top,(float)drip.width,drip.height-shown),
                 vertex(u+drip.width,bottom,(float)drip.width,(float)drip.height),vertex(u,bottom,0,(float)drip.height));
        }
    }
}
// A fullbright sprite quad facing the view (centered on x,y), its foot at z.
void spriteQuad(int key,const Image &image,float x,float y,float z,float scale,bool flip,int sector,const Uniforms &camera,bool centered=false,bool soft=false) {
    float rx=camera.right[0],ry=camera.right[1],l=std::hypot(rx,ry);if(l<1e-4f)return;rx/=l;ry/=l;
    float w=image.width*scale,h=image.height*scale,left=-w*0.5f,right=w*0.5f,top=centered?z+h*0.5f:z+h,bottom=top-h;
    float u0=flip?(float)image.width:0,u1=flip?0:(float)image.width;
    unsigned mode=MODE_SPRITE|(soft?MODE_SOFT|sectorMode(&sectors[sector]):0u);
    auto &out=batches[key];size_t first=out.size();
    quad(out,{x+rx*left,y+ry*left,top,u0,0,1,mode},{x+rx*right,y+ry*right,top,u1,0,1,mode},
         {x+rx*right,y+ry*right,bottom,u1,(float)image.height,1,mode},{x+rx*left,y+ry*left,bottom,u0,(float)image.height,1,mode});
    for(size_t n=first;n<out.size();++n){out[n].sunU=std::clamp(w*0.5f,8.0f,64.0f);out[n].lampTint=0xFFFFFFFFu;}
}
// An HDR glow square for the bloom (rubbleEmissionVertices: additive,
// depth tested), a little toward the eye so the sprite it backs does not hide it.
// Three nested squares, the inner ones adding up: after the blur, a round
// falloff rather than a box.
void glowQuad(float x,float y,float z,float size,const std::array<float,3> &color,const Uniforms &camera) {
    float dx=camera.eye[0]-x,dy=camera.eye[1]-y,dz=camera.eye[2]-z,d=std::sqrt(dx*dx+dy*dy+dz*dz);
    if(d<size*0.75f)return;
    float pull=std::min(size*0.5f,d*0.4f)/d;x+=dx*pull;y+=dy*pull;z+=dz*pull;
    for(float share:{0.2f,0.42f,0.7f}) {
        float h=size*0.5f*share,k=0.33f;
        auto vertex=[&](float r,float u){Vertex v={x+camera.right[0]*r+camera.up[0]*u,y+camera.right[1]*r+camera.up[1]*u,z+camera.right[2]*r+camera.up[2]*u,0,0,1,0};v.red=color[0]*k;v.green=color[1]*k;v.blue=color[2]*k;return v;};
        quad(rubbleEmissionVertices,vertex(-h,h),vertex(h,h),vertex(h,-h),vertex(-h,-h));
    }
}
void drawFlames(const Uniforms &camera,float t) {
    int frame=(int)std::floor(t*14);
    int glows=0;
    // The nearest 260.
    const size_t cap=260;
    if(flames.size()>cap) {
        std::nth_element(flames.begin(),flames.begin()+cap,flames.end(),[](const Flame &a,const Flame &b){return a.distance<b.distance;});
        flames.resize(cap);
    }
    for(const Flame &f:flames) {
        // Flicker: the height steps every three tics.
        float flicker=0.8f+0.4f*hashUnit((int)(t*TICRATE)/3,0,f.seed);
        float scale=f.scale*std::sqrt(f.level)*flicker;
        if(scale<0.08f)continue;
        int v=V_FLAME+(frame+(int)(f.seed%V_FLAMES))%V_FLAMES;
        const Image &image=fxImage(v);
        spriteQuad(fxKeyBase+v,image,f.x,f.y,f.z,scale,(f.seed>>9)&1,f.sector,camera);
        if(glows<160){++glows;glowQuad(f.x,f.y,f.z+image.height*scale*0.4f,image.height*scale*1.1f,{0.9f*f.level,0.38f*f.level,0.08f*f.level},camera);}
        // Embers off the flame: one on its own cycle.
        float life=1.2f+0.8f*hashUnit(1,0,f.seed),clock=t+life*hashUnit(2,0,f.seed);
        int cycle=(int)std::floor(clock/life);float age=clock-cycle*life,fade=age/life;
        uint32_t own=f.seed^(uint32_t)cycle*2654435761u;
        float ez=f.z+image.height*scale*0.7f+(28+14*hashUnit(3,0,own))*age;
        if(ez<ceilZ(&sectors[f.sector])-1) {
            std::array<float,3> c={1.0f-0.5f*fade,0.75f-0.6f*fade,0.25f-0.22f*fade};
            pixelBlock(particleVertices,camera,f.x+(hashUnit(4,0,own)-0.5f)*10+3*std::sin(age*3),f.y+(hashUnit(5,0,own)-0.5f)*10+3*std::cos(age*2.5f),ez,0.6f,1,c);
        }
    }
}
// The big fireball: the game's own explosion frames, scaled up, blooming.
void drawFireballs(const Uniforms &camera,float t) {
    for(const Blast &b:blasts) {
        if(b.burstTic<0)continue;
        float start=burstTime(b)+fireballDelay;
        if(t<start||t>start+1.8f)continue;
        if(b.sprite<0||b.sprite>=numsprites||sprites[b.sprite].numframes<5)continue;
        const spritedef_t &def=sprites[b.sprite];
        float a=amount();
        int count=4+(int)std::lround(8*std::max(0.3f,a));
        for(int i=0;i<count;++i) {
            float delay=i==0?0:0.38f*unit(b.seed,100,i),life=i==0?0.95f:0.55f+0.4f*unit(b.seed,101,i);
            float age=t-start-delay;if(age<0||age>=life)continue;
            float k=age/life;
            float az=unit(b.seed,102,i)*2*doomPi,el=(unit(b.seed,103,i)-0.3f)*1.2f,r=i==0?0:(16+46*unit(b.seed,104,i))*(0.45f+0.55f*std::sqrt(k))*std::sqrt(std::max(0.4f,a));
            float x=b.x+std::cos(az)*std::cos(el)*r,y=b.y+std::sin(az)*std::cos(el)*r,z=b.z+34+std::sin(el)*r*0.7f+40*age;
            int sector=sectorAt(x,y);
            float ceiling=ceilZ(&sectors[sector]),floor=floorZ(&sectors[sector]);
            float scale=(i==0?3.0f:1.3f+1.4f*unit(b.seed,105,i))*(0.8f+0.35f*k)*std::sqrt(std::max(0.5f,a));
            int frame=2+std::min(2,(int)(k*3));
            int lump=firstspritelump+def.spriteframes[frame].lump[0];
            const Image &image=lumpImage(lump,false);
            float half=image.height*scale*0.5f;
            z=std::clamp(z,floor+half*0.6f,std::max(floor+half*0.6f,ceiling-half*0.8f));
            spriteQuad(-1-lump,image,x,y,z,scale,unit(b.seed,106,i)<0.5f,sector,camera,true,true);
            float bright=std::pow(1-k,1.4f);
            glowQuad(x,y,z,image.height*scale*1.0f,{1.5f*bright,0.7f*bright,0.18f*bright},camera);
        }
    }
}
void drawGlobs(const Uniforms &camera) {
    static const std::array<float,3> albedo={0.3f,0.9f,0.25f};
    for(const Glob &g:globs) {
        float f=renderFraction,x=g.px+(g.x-g.px)*f,y=g.py+(g.y-g.py)*f,z=g.pz+(g.z-g.pz)*f;
        float speed=std::sqrt(g.vx*g.vx+g.vy*g.vy+g.vz*g.vz),tall=std::clamp(speed/380,1.0f,2.4f);
        std::array<float,3> color;
        if(g.burning)color={1.0f,0.62f,0.16f};
        else {float l=std::max(lighting(&sectors[g.sector]),0.42f);color={std::min(1.0f,0.3f*l+0.05f),std::min(1.0f,0.95f*l+0.1f),std::min(1.0f,0.25f*l+0.03f)};}
        pixelBlock(particleVertices,camera,x,y,z,g.size,tall,color,false,&albedo,true,nullptr,1);
        if(g.burning) {
            int v=V_FLAME+(int)(std::floor(gameSeconds()*14)+g.born)%V_FLAMES;
            spriteQuad(fxKeyBase+v,fxImage(v),x,y,z-g.size,0.22f+g.size*0.06f,false,g.sector,camera);
            glowQuad(x,y,z,12,{0.8f,0.35f,0.08f},camera);
        } else glowQuad(x,y,z,g.size*4,{0.06f,0.3f,0.04f},camera);
    }
}
void drawParticles(const Uniforms &camera,float t) {
    for(const Particle &p:particles) {
        float age=t-p.born;if(age<0||age>p.life)continue;
        float k=age/p.life;
        float x=p.x+p.vx*age,y=p.y+p.vy*age,z=p.z+p.vz*age-0.5f*p.gravity*age*age;
        if(p.kind==P_SMOKE){float slow=1/(1+age*0.6f);x=p.x+p.vx*age*slow;y=p.y+p.vy*age*slow;}
        int s=p.sector;
        float floor=floorZ(&sectors[s]),ceiling=ceilZ(&sectors[s]);
        if(p.kind==P_SMOKE&&z>ceiling-6)z=ceiling-6;
        if(z<floor+0.3f){if(p.kind==P_DROP||p.kind==P_MIST)continue;z=floor+0.3f;}
        if(z>ceiling&&p.kind!=P_SMOKE)continue;
        std::array<float,3> c;for(int n=0;n<3;++n)c[n]=p.color[n]+(p.cool[n]-p.color[n])*k;
        if(p.kind==P_SMOKE) {
            // Smoke: a dark silhouette of the explosion's last frame, tinted
            // and fading, growing as it rises.
            float l=std::max(lighting(&sectors[s]),0.25f);
            for(float &v:c)v*=l*1.6f;
            int sprite=Game_Sprite(GAME_SPRITE_EXPLOSION);
            if(sprite<0||sprite>=numsprites||sprites[sprite].numframes<1){pixelBlock(particleVertices,camera,x,y,z,p.size*6,1,c,false,nullptr,true,nullptr,p.alpha*(1-k));continue;}
            const spritedef_t &def=sprites[sprite];
            int lump=firstspritelump+def.spriteframes[def.numframes-1].lump[0];
            const Image &image=lumpImage(lump,false);
            float scale=p.size*(1+p.grow*age*2.5f),w=image.width*scale*0.5f,h=image.height*scale*0.5f;
            float alpha=p.alpha*std::min(1.0f,age*3)*(1-k);
            auto vertex=[&](float r,float u,float s,float tt){Vertex v={x+camera.right[0]*r+camera.up[0]*u,y+camera.right[1]*r+camera.up[1]*u,z+camera.right[2]*r+camera.up[2]*u,s,tt,alpha,0};v.red=c[0];v.green=c[1];v.blue=c[2];return v;};
            quad(effectBatches[lump],vertex(-w,h,0,0),vertex(w,h,(float)image.width,0),vertex(w,-h,(float)image.width,(float)image.height),vertex(-w,-h,0,(float)image.height));
            continue;
        }
        float tall=p.kind==P_SPARK?std::clamp(std::abs(p.vz-p.gravity*age)/200,1.0f,2.0f):1;
        if(p.kind==P_MIST||p.kind==P_DROP){float l=std::max(lighting(&sectors[s]),0.5f);for(float &v:c)v=std::min(1.0f,v*l);}
        pixelBlock(particleVertices,camera,x,y,z,p.size,tall,c,false,nullptr,true,nullptr,p.kind==P_MIST?p.alpha*(1-k):1);
    }
}
} // namespace

static void buildEpicBarrelsFrame(const Uniforms &camera);
void buildEpicBarrels(const Uniforms &camera) {
    static const bool profiling=M_CheckParm((char*)"-epicbarrelprofile")!=0;
    if(!profiling){buildEpicBarrelsFrame(camera);return;}
    static double total=0,worst=0;static int frames=0;
    auto start=std::chrono::steady_clock::now();
    buildEpicBarrelsFrame(camera);
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    total+=ms;worst=std::max(worst,ms);
    if(++frames==128){fprintf(stderr,"3D epic barrel: %.3f ms a frame (worst %.3f), blasts %d globs %d particles %d splats %d+%d\n",
                              total/frames,worst,(int)blasts.size(),(int)globs.size(),(int)particles.size(),(int)flats.size(),(int)walls.size());total=0;worst=0;frames=0;}
}
static void buildEpicBarrelsFrame(const Uniforms &camera) {
    stateHash();
    if(gamestate!=GS_LEVEL)return;
    testTrigger();
    if(!settings.epicBarrels||levelSerial!=r_levelserial||floors.empty()||sectorFloors.size()<(size_t)numsectors||SV_Scene()) {
        if(!settings.epicBarrels&&!blasts.empty())reset();
        return;
    }
    static const bool logFlag=M_CheckParm((char*)"-epicbarrellog")!=0;logging=logFlag;
    static double parts[8]={};static int partFrames=0;static const bool profiling=M_CheckParm((char*)"-epicbarrelprofile")!=0;
    auto mark=std::chrono::steady_clock::now();
    double one[8]={};
    auto lap=[&](int n){if(!profiling)return;auto t2=std::chrono::steady_clock::now();one[n]=std::chrono::duration<double,std::milli>(t2-mark).count();parts[n]+=one[n];mark=t2;
        if(n==6){double sum=0;for(double v:one)sum+=v;if(sum>3)fprintf(stderr,"3D epic barrel slow frame tic %d: %.2f ms (update %.2f flats %.2f walls %.2f flames %.2f fireballs %.2f globs %.2f particles %.2f)\n",leveltime,sum,one[0],one[1],one[2],one[3],one[4],one[5],one[6]);}};
    update();lap(0);
    if(blasts.empty())return;
    refreshHidden();
    float t=now();
    flames.clear();
    drawFlats(camera,t);lap(1);
    drawWalls(camera,t);lap(2);
    if(camera.effects[2]!=0)return;
    drawFlames(camera,t);lap(3);
    drawFireballs(camera,t);lap(4);
    drawGlobs(camera);lap(5);
    drawParticles(camera,t);lap(6);
    if(profiling&&++partFrames==128) {
        fprintf(stderr,"3D epic barrel parts ms: update %.3f flats %.3f walls %.3f flames %.3f (%d) fireballs %.3f globs %.3f particles %.3f verts %zu cand %zu\n",
                parts[0]/128,parts[1]/128,parts[2]/128,parts[3]/128,(int)flames.size(),parts[4]/128,parts[5]/128,parts[6]/128,debugVertices/128,debugCandidates/128);debugVertices=debugCandidates=0;
        for(double &v:parts)v=0;partFrames=0;
    }
}
// The fire's light: one per show (the four nearest), stronger than other
// added lights (it makes up for a low layer_added, up to four times).
void epicBarrelLights(const Uniforms &camera) {
    if(!settings.epicBarrels||gamestate!=GS_LEVEL||blasts.empty()||level!=r_levelserial||settings.epicBarrelsLight<=0)return;
    float t=now();
    struct Source { float x,y,z,strength,radius,distance;std::array<float,3> color; };
    std::vector<Source> sources;
    for(int i=0;i<(int)blasts.size();++i) {
        const Blast &b=blasts[i];
        float since=t-ticTime(b.ruptureTic);
        float acid=since>=0&&since<0.5f?0.7f*(1-since/0.5f):0;
        float fire=0;
        if(b.burstTic>=0) {
            float f=t-(burstTime(b)+fireballDelay);
            if(f>-0.2f&&f<2.2f)fire=f<0.12f?std::clamp((f+0.2f)/0.32f,0.0f,1.0f):std::exp(-(f-0.12f)*1.7f);
        }
        float burning=0,wx=0,wy=0,wz=0;
        for(const FlatSplat &d:flats) {
            if(d.blast!=i||d.ceiling)continue;
            float level=burnLevel(d.igniteAt,d.burnFor,t)*d.size/90;
            if(level<=0)continue;
            burning+=level;float z=floorZ(&sectors[d.sector])+20;wx+=d.x*level;wy+=d.y*level;wz+=z*level;
        }
        if(fire<0.01f&&burning<0.01f&&acid<0.01f)continue;
        float flicker=1-0.12f*(hash32(b.seed^(uint32_t)(leveltime/2))&3)/3.0f;
        float strength=(std::max(fire*3.4f,std::min(burning,1.4f)*1.5f))*flicker;
        float x=b.x,y=b.y,z=b.z+44;
        if(fire<0.3f&&burning>0.01f){float mix=std::clamp(1-fire/0.3f,0.0f,1.0f);x+=(wx/burning-x)*mix;y+=(wy/burning-y)*mix;z+=(wz/burning-z)*mix;}
        float distance=std::hypot(x-camera.eye[0],y-camera.eye[1]);
        if(strength>0.01f)sources.push_back({x,y,z,strength,300+170*fire,distance,{1.0f,0.56f,0.2f}});
        if(acid>0.01f)sources.push_back({b.x,b.y,b.z+24,acid,220,distance,{0.35f,1.0f,0.25f}});
    }
    std::sort(sources.begin(),sources.end(),[](const Source &a,const Source &b){return a.distance<b.distance;});
    float boost=std::clamp(0.7f/std::max(settings.layerAdded,0.05f),1.0f,4.0f)*std::clamp(settings.epicBarrelsLight,0.0f,3.0f);
    auto previous=lightKind;lightKind=I_RENDER3D_LIGHT_BARREL;
    for(size_t n=0;n<std::min<size_t>(4,sources.size());++n) {
        const Source &s=sources[n];
        appendLight(s.x,s.y,s.z,s.radius,s.strength*boost,s.color,nullptr,0.7f);
    }
    lightKind=previous;
}
void epicBarrelsShutdown() {
    reset();nearestCache.clear();gridLines.clear();lineStamp.clear();leafSector.clear();level=~0u;
}
} // namespace doom3d
