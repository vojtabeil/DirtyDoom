/* [personal] Acid around explosive barrels: purely visual, placed
   deterministically from the map (seed: FNV-1a over the map lumps, barrels
   read from the THINGS lump, integer hashing only), artwork generated per
   WAD from its own palette at one texel a unit.
   - Spills: under a share of the barrels an irregular puddle that leaked out
     from under it and ran off to one side (toward a near wall, or a hashed
     direction): mostly dark green, a dried crust at the rim, a darker tide
     ring and corroded specks round it, thin runs ending in beads, and a few
     bright texels that glow faintly (the emissive mask: they show in the
     dark but cast no light). Wet: glints only under dynamic lights.
   - Rings: under some of the others a small corroded, darkened ring where
     the barrel has stood leaking.
   - Drips: a few barrels under a low ceiling (not sky) get a corroded spot
     on the ceiling above and a green drop now and then: it swells at the
     spot, falls and splashes on the barrel's top (on the floor once the
     barrel is gone), each barrel on its own timing.
   All stay after the barrel explodes, as darker, dry stains. Never on
   liquid floors or sectors that can move, kept clear of pickups (64), keys
   (128) and special or door walls. Settings: acidSpills, acidAmount,
   acidDrips; autoDetailDebug paints them in loud colours (spills pink,
   rings violet, ceiling spots blue). */
#include "internal.h"
#include <chrono>
#include "../../../solid-volume/scene.h"
#include "../../../solid-volume/map_world.h"
extern const lab::Scene *SV_Scene();
extern const lab::MapWorld *SV_MapWorld();
extern "C" int SV_Edited(float x,float y,float z);

namespace doom3d {
namespace {
// ---------------------------------------------------------------------------
// The map's identity and its THINGS (as autodetail.cpp does it).
uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
int mapLump() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    return W_CheckNumForName(name);
}
uint32_t mapHash(int lump) {
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x0ac1d5e7u);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h;
}
float unit(uint32_t seed,uint32_t a,uint32_t b=0) {return (hash32(seed^hash32(a*2654435761u^b*0x9e3779b9u))&0xffffff)/16777216.0f;}
struct MapThing { int x,y,type,flags; };
std::vector<MapThing> mapThings(int lump) {
    std::vector<MapThing> out;
    if(lump<0)return out;
    int length=W_LumpLength(lump+ML_THINGS);
    const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
    for(int i=0;i+10<=length;i+=10) {
        auto s=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
        out.push_back({s(0),s(2),s(6),s(8)});
    }
    return out;
}
int sectorOf(float x,float y) {return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);}
float segmentDistance(Point p,Point a,Point b) {
    float ex=b.x-a.x,ey=b.y-a.y,l=ex*ex+ey*ey;
    float t=l>0?std::clamp(((p.x-a.x)*ex+(p.y-a.y)*ey)/l,0.0f,1.0f):0;
    return std::hypot(p.x-a.x-ex*t,p.y-a.y-ey*t);
}

// ---------------------------------------------------------------------------
// Artwork, cached in images under keys clear of walls, lumps, blood, detail
// cards and ragdoll cards.
constexpr int acidKeyBase=-0x5C000000;
enum { V_SPILL=0,V_SPILLS=6,V_RING=6,V_RINGS=3,V_CEIL=9,V_CEILS=2,V_COUNT=11 };
constexpr int spillW=72,spillH=48;
constexpr float spillBarrelU=13; // where the barrel stands along a spill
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
// The acid ramp: near black green up to the bright nukage green.
byte green(float t) {
    t=std::clamp(t,0.0f,1.0f);
    return paletteIndex(int(10+109*t),int(24+231*t),int(6+105*t));
}
byte rgb(int r,int g,int b) {return paletteIndex(r,g,b);}
struct Canvas {
    int w,h;std::vector<byte> px,mask;
    Canvas(int width,int height):w(width),h(height),px((size_t)width*height*2,0),mask((size_t)width*height,0) {}
    void put(int x,int y,byte index,byte glow=0) {
        if(x<0||y<0||x>=w||y>=h)return;
        size_t i=(size_t)y*w+x;px[i*2]=index;px[i*2+1]=255;mask[i]=glow;
    }
    bool has(int x,int y) const {return x>=0&&y>=0&&x<w&&y<h&&px[((size_t)y*w+x)*2+1];}
};
// City-block distance of every texel to the nearest texel where inside
// differs from the texel's own: depth inside, reach outside.
std::vector<int> distanceTo(const std::vector<char> &inside,int w,int h,bool fromOutside) {
    const int far=1<<20;
    std::vector<int> d((size_t)w*h);
    for(size_t i=0;i<d.size();++i)d[i]=(inside[i]!=0)==fromOutside?far:0;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        int &v=d[(size_t)y*w+x];
        if(fromOutside&&(x==0||y==0||x==w-1||y==h-1)&&v)v=std::min(v,1); // the edge of the canvas counts as outside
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
// Dark specks of floor eaten by the acid, round a stain.
void corrosionHalo(Canvas &c,const std::vector<int> &reach,uint32_t seed,int widest) {
    for(int y=0;y<c.h;++y)for(int x=0;x<c.w;++x) {
        int r=reach[(size_t)y*c.w+x];
        if(r<1||r>widest)continue;
        float h=hashUnit(x,y,seed^0x51u);
        if(r==widest-1&&h<0.42f) c.put(x,y,h<0.2f?rgb(63,59,27):rgb(47,43,23));   // an old tide line, dried
        else if(r<=2&&h<0.5f-0.15f*r) c.put(x,y,h<0.12f?rgb(19,19,15):rgb(35,31,19));
    }
}
Canvas makeSpill(int v,uint32_t seed) {
    Canvas c(spillW,spillH);
    const float bx=spillBarrelU,by=spillH*0.5f;
    // The body: blobs along a bending run away from the barrel.
    struct Blob { float x,y,r; };
    std::vector<Blob> blobs={{bx,by,12.5f}};
    float length=26+20*hashUnit(v,1,seed),width=8+5*hashUnit(v,2,seed),bend=(hashUnit(v,3,seed)-0.5f)*14;
    int count=4+int(hashUnit(v,4,seed)*3);
    for(int i=1;i<=count;++i) {
        float t=i/(float)count;
        float x=bx+length*t,y=by+bend*t*t+(hashUnit(i,5,seed)-0.5f)*7;
        float r=width*(1.05f-0.45f*t)*(0.75f+0.5f*hashUnit(i,6,seed));
        blobs.push_back({x,y,r});
        if(hashUnit(i,7,seed)<0.45f) { // a side lobe where it pooled
            float side=hashUnit(i,8,seed)<0.5f?-1.0f:1.0f;
            blobs.push_back({x+(hashUnit(i,9,seed)-0.5f)*6,y+side*r*(0.7f+0.4f*hashUnit(i,10,seed)),r*(0.45f+0.3f*hashUnit(i,11,seed))});
        }
    }
    std::vector<char> inside((size_t)spillW*spillH,0);
    for(int y=0;y<spillH;++y)for(int x=0;x<spillW;++x) {
        float px=x+0.5f,py=y+0.5f,field=0;
        for(const Blob &b:blobs){float dx=px-b.x,dy=py-b.y;field+=b.r*b.r/std::max(0.5f,dx*dx+dy*dy);}
        float edge=1.0f+(valueNoise((float)x,(float)y,4,seed^1u)-0.5f)*0.7f+(hashUnit(x,y,seed^2u)-0.5f)*0.12f;
        inside[(size_t)y*spillW+x]=field>edge&&x>0&&y>0&&x<spillW-1&&y<spillH-1;
    }
    auto depth=distanceTo(inside,spillW,spillH,true),reach=distanceTo(inside,spillW,spillH,false);
    corrosionHalo(c,reach,seed,4);
    for(int y=0;y<spillH;++y)for(int x=0;x<spillW;++x) {
        size_t i=(size_t)y*spillW+x;
        if(!inside[i])continue;
        int d=depth[i];float h=hashUnit(x,y,seed^3u),n=valueNoise((float)x,(float)y,5,seed^4u);
        float under=std::hypot(x+0.5f-bx,y+0.5f-by);
        float film=valueNoise((float)x,(float)y,3,seed^9u);
        if(d==1) c.put(x,y,h<0.3f?rgb(75,67,31):h<0.75f?rgb(59,55,23):rgb(35,35,15));  // dried crust
        else if(d==2) c.put(x,y,h<0.5f?rgb(27,39,15):rgb(35,43,19));                     // the darker drying band
        else if(under<10) c.put(x,y,green(0.02f+0.04f*n));                                // eaten floor under the barrel
        else if(d<=5&&film<0.3f&&h>0.1f) continue;                                         // a thin film: the floor shows through
        else if(film<0.16f&&h>0.25f) c.put(x,y,h<0.6f?rgb(43,47,19):rgb(31,35,15));      // dry islands
        else if(h<0.012f&&d>=3) c.put(x,y,green(1.0f),255);                                // glints
        else if(h<0.03f) c.put(x,y,green(0.3f),40);
        else if(d==3) c.put(x,y,h<0.5f?rgb(31,47,15):green(0.06f));
        else c.put(x,y,green(0.04f+0.1f*n+(n>0.75f?0.06f:0)));                            // the pool, a scum in patches
    }
    // Runs beyond the pool, one texel wide, wandering, ending in a bead.
    int runs=2+int(hashUnit(v,12,seed)*3);
    for(int k=0;k<runs;++k) {
        float a=(hashUnit(k,13,seed)-0.5f)*1.4f;            // mostly onward, some to the side
        float sx=bx+length*(0.5f+0.45f*hashUnit(k,14,seed)),sy=by+bend*0.4f+(hashUnit(k,15,seed)-0.5f)*width;
        float x=sx,y=sy,dx=std::cos(a),dy=std::sin(a);
        // Start at the pool's edge.
        for(int s=0;s<40&&inside[(size_t)std::clamp((int)y,0,spillH-1)*spillW+std::clamp((int)x,0,spillW-1)];++s){x+=dx;y+=dy;}
        int run=6+int(hashUnit(k,16,seed)*14);
        for(int s=0;s<run;++s) {
            int ix=(int)std::floor(x),iy=(int)std::floor(y);
            if(ix<1||iy<1||ix>=spillW-2||iy>=spillH-2)break;
            c.put(ix,iy,hashUnit(ix,iy,seed^5u)<0.2f?green(0.32f):green(0.14f));
            if(hashUnit(ix,iy,seed^6u)<0.35f)c.put(ix+(dy>0?-1:1)*(std::abs(dy)>0.5f?1:0),iy+(std::abs(dy)>0.5f?0:1),rgb(47,47,19)); // a dried edge
            x+=dx;y+=dy+(hashUnit(s,k,seed^7u)-0.5f)*0.9f;
            dy*=0.85f;
        }
        int ex=(int)std::floor(x),ey=(int)std::floor(y);
        for(int oy=-1;oy<=1;++oy)for(int ox=-1;ox<=1;++ox)if(std::abs(ox)+std::abs(oy)<=1)c.put(ex+ox,ey+oy,green(0.2f));
        if(hashUnit(k,17,seed)<0.5f)c.put(ex,ey,green(0.85f),200);
    }
    return c;
}
Canvas makeRing(int v,uint32_t seed) {
    Canvas c(40,40);
    const float cx=20,cy=20;
    float outer=14+3*hashUnit(v,1,seed);
    std::vector<char> inside((size_t)40*40,0);
    for(int y=0;y<40;++y)for(int x=0;x<40;++x) {
        float r=std::hypot(x+0.5f-cx,y+0.5f-cy)+(valueNoise((float)x,(float)y,3,seed^1u)-0.5f)*4;
        inside[(size_t)y*40+x]=r<outer;
    }
    // Drops that ran off the rim.
    int drops=1+int(hashUnit(v,2,seed)*3);
    for(int k=0;k<drops;++k) {
        float a=hashUnit(k,3,seed)*2*doomPi,r=outer+1+2.5f*hashUnit(k,4,seed),rad=1+1.2f*hashUnit(k,5,seed);
        float px=cx+std::cos(a)*r,py=cy+std::sin(a)*r;
        for(int y=(int)(py-rad)-1;y<=(int)(py+rad)+1;++y)for(int x=(int)(px-rad)-1;x<=(int)(px+rad)+1;++x)
            if(x>0&&y>0&&x<39&&y<39&&std::hypot(x+0.5f-px,y+0.5f-py)<rad)inside[(size_t)y*40+x]=1;
    }
    auto depth=distanceTo(inside,40,40,true),reach=distanceTo(inside,40,40,false);
    corrosionHalo(c,reach,seed,3);
    for(int y=0;y<40;++y)for(int x=0;x<40;++x) {
        size_t i=(size_t)y*40+x;
        if(!inside[i])continue;
        float r=std::hypot(x+0.5f-cx,y+0.5f-cy),h=hashUnit(x,y,seed^3u),n=valueNoise((float)x,(float)y,4,seed^4u);
        if(r>outer+0.5f) c.put(x,y,h<0.3f?green(0.25f):green(0.12f));                                   // a run-off drop
        else if(depth[i]==1) c.put(x,y,h<0.5f?rgb(55,51,23):rgb(39,35,19));
        else if(r<10) c.put(x,y,h<0.25f?rgb(31,39,15):rgb(23,23,15));                                   // under the barrel
        else if(h<0.01f) c.put(x,y,green(0.9f),255);
        else if(h<0.035f) c.put(x,y,green(0.3f),40);
        else c.put(x,y,n<0.35f?rgb(19,19,15):n<0.65f?rgb(43,39,19):rgb(51,63,23));                        // the corroded ring
    }
    return c;
}
Canvas makeCeiling(int v,uint32_t seed) {
    Canvas c(32,32);
    const float cx=16,cy=16;
    float radius=8+3*hashUnit(v,1,seed);
    // Cracks first, the stain over them.
    int cracks=3+int(hashUnit(v,2,seed)*3);
    for(int k=0;k<cracks;++k) {
        float a=(k+hashUnit(k,3,seed)*0.6f)*2*doomPi/cracks,len=radius+2+4*hashUnit(k,4,seed);
        float x=cx,y=cy;
        for(int s=0;s<(int)len;++s) {
            x+=std::cos(a);y+=std::sin(a);a+=(hashUnit(s,k,seed^5u)-0.5f)*0.6f;
            if(hashUnit((int)x,(int)y,seed^6u)<0.85f)c.put((int)x,(int)y,rgb(23,23,15));
        }
    }
    std::vector<char> inside((size_t)32*32,0);
    for(int y=0;y<32;++y)for(int x=0;x<32;++x) {
        float r=std::hypot(x+0.5f-cx,y+0.5f-cy)+(valueNoise((float)x,(float)y,3,seed^7u)-0.5f)*4;
        inside[(size_t)y*32+x]=r<radius;
    }
    auto depth=distanceTo(inside,32,32,true),reach=distanceTo(inside,32,32,false);
    corrosionHalo(c,reach,seed,3);
    for(int y=0;y<32;++y)for(int x=0;x<32;++x) {
        size_t i=(size_t)y*32+x;
        if(!inside[i])continue;
        float r=std::hypot(x+0.5f-cx,y+0.5f-cy),h=hashUnit(x,y,seed^8u);
        if(depth[i]<=1) c.put(x,y,h<0.5f?rgb(59,43,19):rgb(43,35,15));                // rusty rim
        else if(r<2.2f) c.put(x,y,r<1.2f?green(0.9f):green(0.35f),r<1.2f?200:40);     // the wet spot drops gather at
        else if(h<0.03f) c.put(x,y,green(0.4f),40);
        else c.put(x,y,h<0.55f?green(0.1f+0.1f*h):rgb(39,51,19));
    }
    return c;
}
std::array<int,3> debugColor(int variant) {
    if(variant<V_RING)return {255,0,160};
    if(variant<V_CEIL)return {150,0,255};
    return {0,120,255};
}
Image &acidImage(int variant,bool debug) {
    int key=acidKeyBase+variant+(debug?256:0);
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)variant*0x9e3779b9u+0x0ac1d5e7u);
    Canvas c=variant<V_RING?makeSpill(variant-V_SPILL,seed):variant<V_CEIL?makeRing(variant-V_RING,seed):makeCeiling(variant-V_CEIL,seed);
    if(debug) {
        auto loud=debugColor(variant);byte index=paletteIndex(loud[0],loud[1],loud[2]);
        for(size_t i=0;i+1<c.px.size();i+=2)if(c.px[i+1])c.px[i]=index;
        std::fill(c.mask.begin(),c.mask.end(),0);
    }
    bool glowing=std::any_of(c.mask.begin(),c.mask.end(),[](byte m){return m!=0;});
    return images.emplace(key,upload(c.w,c.h,c.px.data(),0,0,glowing?c.mask.data():nullptr)).first->second;
}

// ---------------------------------------------------------------------------
// This level's acid.
struct Barrel { float x,y;int sector;bool alive=true;float top=0,ax=0,ay=0; };
struct Decal {
    int variant=0,sector=0,barrel=-1;bool ceiling=false,hidden=false;
    float x=0,y=0,z=0,reach=0;size_t first=0,count=0;
    std::array<std::array<float,3>,2> checks{};
};
struct Drip { int barrel,sector;float x,y;uint32_t seed; };
std::vector<Barrel> barrels;
std::vector<Decal> decals;
std::vector<Vertex> staticVertices;
std::vector<Drip> drips;
unsigned builtLevel=~0u;int builtKey=-1;unsigned hiddenRevision=~0u;int aliveTic=-1;

int settingsKey() {
    if(!settings.acidSpills&&!settings.acidDrips)return 0;
    return 1+(settings.acidSpills?1:0)+(settings.acidDrips?2:0)+4*(int)std::lround(std::clamp(settings.acidAmount,0.0f,1.5f)*100);
}
// A rotated rectangle on a sector's floor or ceiling, clipped to the
// polygons (as flatBlood does) of its sector and of the neighbours that
// accept it (still, at the same height), one texel a unit.
std::vector<int> leafSector;
void flatDecal(Decal &decal,float cx,float cy,float halfU,float halfV,float angle,bool flip,const Image &image,
               const std::function<bool(int,float)> &accept) {
    const sector_t &home=sectors[decal.sector];
    float c=std::cos(angle),s=std::sin(angle),reach=std::hypot(halfU,halfV);
    Point across={c,s},up={-s,c};
    auto corner=[&](float u,float v){return Point{cx+across.x*u+up.x*v,cy+across.y*u+up.y*v};};
    std::vector<Point> square={corner(-halfU,-halfV),corner(halfU,-halfV),corner(halfU,halfV),corner(-halfU,halfV)};
    float z=decal.ceiling?ceilZ(&home):floorZ(&home);
    decal.first=staticVertices.size();
    for(int leaf=0;leaf<(int)floors.size()&&leaf<(int)leafSector.size();++leaf) {
        int own=leafSector[leaf];
        if(own<0||(own!=decal.sector&&!accept(own,z)))continue;
        const sector_t &sector=sectors[own];
        const auto &b=floorBounds[leaf];
        if(b[2]<cx-reach||b[0]>cx+reach||b[3]<cy-reach||b[1]>cy+reach)continue;
        auto polygon=floors[leaf];
        for(size_t n=0;n<square.size()&&!polygon.empty();++n) {
            Point a=square[n],d=square[(n+1)%square.size()];
            polygon=clip(polygon,a,{d.x-a.x,d.y-a.y},false);
        }
        auto vertex=[&](Point p) {
            float u=(p.x-cx)*across.x+(p.y-cy)*across.y+halfU,v=halfV-((p.x-cx)*up.x+(p.y-cy)*up.y);
            if(flip)v=image.height-v;
            Vertex out{};out.x=p.x;out.y=p.y;out.z=z;out.u=u;out.v=v;out.mode=MODE_BLOOD|sectorMode(&sector);
            return out;
        };
        for(size_t n=1;n+1<polygon.size();++n)
            for(Point p:{polygon[0],polygon[n],polygon[n+1]})staticVertices.push_back(vertex(p));
    }
    decal.count=staticVertices.size()-decal.first;
    decal.x=cx;decal.y=cy;decal.z=z;decal.reach=reach;
    float into=decal.ceiling?1:-1;
    decal.checks={std::array<float,3>{cx,cy,z+into},std::array<float,3>{cx,cy,z-into}};
}

void build() {
    barrels.clear();decals.clear();staticVertices.clear();drips.clear();
    leafSector.assign(floors.size(),-1);
    for(int s=0;s<numsectors;++s)for(int leaf:sectorFloors[s])if(leaf>=0&&leaf<(int)leafSector.size())leafSector[leaf]=s;
    hiddenRevision=~0u;aliveTic=-1;
    float scale=std::clamp(settings.acidAmount,0.0f,1.5f)/0.5f;
    if(settingsKey()==0||scale<=0||numsectors<=0)return;
    int lump=mapLump();
    uint32_t seed=mapHash(lump);
    auto things=mapThings(lump);
    int skillBit=gameskill<=sk_easy?1:gameskill==sk_medium?2:4;
    struct Clear { float x,y,radius; };
    std::vector<Clear> clear;
    for(const MapThing &t:things) {
        if(t.flags&16)continue;
        float radius=0;
        if(t.type==5||t.type==6||t.type==13||t.type==38||t.type==39||t.type==40)radius=128;                     // keys
        else if((t.type>=2001&&t.type<=2026)||(t.type>=2045&&t.type<=2049)||t.type==8||t.type==17||t.type==83)radius=64; // pickups
        else if((t.type>=1&&t.type<=4)||t.type==11||t.type==14)radius=32;                                         // starts, teleport exits
        if(radius>0)clear.push_back({(float)t.x,(float)t.y,radius});
    }
    auto clearOf=[&](float x,float y,float share) {
        for(const Clear &c:clear)if(std::hypot(c.x-x,c.y-y)<c.radius*share)return false;
        return true;
    };
    // Sectors that may move (as detail_cards.cpp tells them).
    std::vector<char> moving(numsectors,0);
    std::unordered_set<int> activeTags;
    for(int i=0;i<numlines;++i)if(lines[i].special&&lines[i].tag)activeTags.insert(lines[i].tag);
    for(int i=0;i<numsectors;++i)
        if((sectors[i].tag&&activeTags.count(sectors[i].tag))||sectors[i].special==10||sectors[i].special==14)moving[i]=1;
    for(int i=0;i<numlines;++i) {
        int special=lines[i].special;
        bool manual=special==1||special==26||special==27||special==28||(special>=31&&special<=34)||special==117||special==118;
        if(manual&&lines[i].backsector)moving[lines[i].backsector-sectors]=1;
    }
    auto liquid=[&](int s){return ((size_t)s<sectorMist.size()&&sectorMist[s].liquid)||Game_DamagingFloor(sectors[s].special)||sectors[s].floorpic==skyflatnum;};
    auto floorAccepts=[&](int s,float z){return !moving[s]&&!liquid(s)&&std::abs(floorZ(&sectors[s])-z)<0.5f;};
    auto ceilingAccepts=[&](int s,float z){return !moving[s]&&sectors[s].ceilingpic!=skyflatnum&&std::abs(ceilZ(&sectors[s])-z)<0.5f;};
    // Walls: what a spill runs toward; guarded walls (specials, doors and
    // lifts beside) keep it away.
    struct Wall { Point a,b;int sector; };
    std::vector<Wall> walls;std::vector<std::pair<Point,Point>> guarded;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        Point a={units(line.v1->x),units(line.v1->y)},b={units(line.v2->x),units(line.v2->y)};
        const sector_t *front=line.frontsector,*back=line.backsector;
        bool guard=line.special!=0||(front&&moving[front-sectors])||(back&&moving[back-sectors]);
        if(guard)guarded.push_back({a,b});
        for(const sector_t *own:{front,back}) {
            if(!own)continue;
            const sector_t *other=own==front?back:front;
            if(!other||floorZ(other)>floorZ(own)+24||ceilZ(other)<=floorZ(own)+24)walls.push_back({a,b,int(own-sectors)});
        }
    }
    auto guardDistance=[&](Point p) {
        float best=1e9f;
        for(const auto &g:guarded)best=std::min(best,segmentDistance(p,g.first,g.second));
        return best;
    };
    int spills=0,rings=0,ceilingSpots=0;
    std::vector<Point> spillCentres;
    std::vector<char> stained;
    for(int index=0;index<(int)things.size();++index) {
        const MapThing &t=things[index];
        if(t.type!=2035||(t.flags&16)||!(t.flags&skillBit))continue;
        int s=sectorOf((float)t.x,(float)t.y);
        barrels.push_back({(float)t.x,(float)t.y,s});
        stained.push_back(0);
        int b=(int)barrels.size()-1;
        if(!settings.acidSpills||moving[s]||liquid(s))continue;
        uint32_t own=hash32(seed^(uint32_t)index*0x27d4eb2fu^0x61c88647u);
        float roll=unit(own,1);
        float spillChance=std::min(0.85f,0.42f*scale),ringChance=std::min(0.9f,spillChance+0.3f*scale);
        Point at={(float)t.x,(float)t.y};
        if(roll<spillChance) {
            // Which way it ran: toward a near wall, or a hashed direction.
            float angle=unit(own,2)*2*doomPi,nearest=72;
            for(const Wall &w:walls) {
                if(w.sector!=s)continue;
                float d=segmentDistance(at,w.a,w.b);
                if(d<nearest&&d>4) {
                    float ex=w.b.x-w.a.x,ey=w.b.y-w.a.y,l=ex*ex+ey*ey,k=l>0?std::clamp(((at.x-w.a.x)*ex+(at.y-w.a.y)*ey)/l,0.0f,1.0f):0;
                    float px=w.a.x+ex*k,py=w.a.y+ey*k;
                    if(unit(own,3)<0.6f){nearest=d;angle=std::atan2(py-at.y,px-at.x)+(unit(own,4)-0.5f)*0.7f;}
                }
            }
            int variant=V_SPILL+int(hash32(own^0x2c1b3c6du)%V_SPILLS);
            const Image &image=acidImage(variant,false);
            float halfU=image.width*0.5f,halfV=image.height*0.5f,offset=halfU-spillBarrelU;
            bool placed=false;
            for(int attempt=0;attempt<2&&!placed;++attempt) {
                float a=angle+attempt*doomPi;
                float cx=at.x+std::cos(a)*offset,cy=at.y+std::sin(a)*offset;
                // The puddle's reach (its runs aside) must stay clear.
                Point mid={at.x+std::cos(a)*offset*0.9f,at.y+std::sin(a)*offset*0.9f},tip={at.x+std::cos(a)*offset*1.7f,at.y+std::sin(a)*offset*1.7f};
                if(guardDistance(mid)<halfU*0.8f||guardDistance(tip)<12||!clearOf(mid.x,mid.y,1)||!clearOf(tip.x,tip.y,0.8f))continue;
                bool apart=true;
                for(Point p:spillCentres)if(std::hypot(p.x-cx,p.y-cy)<56){apart=false;break;}
                if(!apart)continue;
                Decal decal;decal.variant=variant;decal.sector=s;decal.barrel=b;
                flatDecal(decal,cx,cy,halfU,halfV,a,unit(own,5)<0.5f,image,floorAccepts);
                if(!decal.count)continue;
                decals.push_back(decal);spillCentres.push_back({cx,cy});placed=true;++spills;stained[b]=1;
            }
            if(placed)continue;
        }
        if(roll<ringChance&&clearOf(at.x,at.y,0.5f)&&guardDistance(at)>=20) {
            int variant=V_RING+int(hash32(own^0x7f4a7c15u)%V_RINGS);
            const Image &image=acidImage(variant,false);
            Decal decal;decal.variant=variant;decal.sector=s;decal.barrel=b;
            flatDecal(decal,at.x,at.y,image.width*0.5f,image.height*0.5f,unit(own,6)*2*doomPi,unit(own,7)<0.5f,image,floorAccepts);
            if(decal.count){decals.push_back(decal);++rings;stained[b]=1;}
        }
    }
    // Drips: a few barrels under a low, solid, still ceiling.
    if(settings.acidDrips) {
        struct Pick { uint32_t order;int barrel; };
        std::vector<Pick> picks;
        for(int b=0;b<(int)barrels.size();++b) {
            const Barrel &barrel=barrels[b];
            const sector_t &sector=sectors[barrel.sector];
            float height=ceilZ(&sector)-floorZ(&sector);
            if(moving[barrel.sector]||sector.ceilingpic==skyflatnum||height<56||height>152)continue;
            picks.push_back({hash32(seed^(uint32_t)b*0x165667b1u^0x3c6ef372u),b});
        }
        std::sort(picks.begin(),picks.end(),[](const Pick &a,const Pick &b){return a.order<b.order;});
        int cap=std::clamp((int)std::lround(3*scale),0,6);
        for(const Pick &p:picks) {
            if((int)drips.size()>=cap)break;
            if(unit(p.order,1)>=0.75f)continue;
            const Barrel &barrel=barrels[p.barrel];
            bool apart=true;
            for(const Drip &d:drips)if(std::hypot(d.x-barrel.x,d.y-barrel.y)<128){apart=false;break;}
            if(!apart)continue;
            float x=barrel.x+(unit(p.order,2)-0.5f)*5,y=barrel.y+(unit(p.order,3)-0.5f)*5;
            if(sectorOf(x,y)!=barrel.sector)continue;
            drips.push_back({p.barrel,barrel.sector,x,y,p.order});
            int variant=V_CEIL+int(p.order%V_CEILS);
            const Image &image=acidImage(variant,false);
            Decal spot;spot.variant=variant;spot.sector=barrel.sector;spot.barrel=p.barrel;spot.ceiling=true;
            flatDecal(spot,x,y,image.width*0.5f,image.height*0.5f,unit(p.order,4)*2*doomPi,unit(p.order,5)<0.5f,image,ceilingAccepts);
            if(spot.count){decals.push_back(spot);++ceilingSpots;}
            // What drips on a barrel leaks: at least a ring under it.
            if(settings.acidSpills&&!stained[p.barrel]&&!liquid(barrel.sector)) {
                int ring=V_RING+int((p.order>>8)%V_RINGS);
                const Image &ringImage=acidImage(ring,false);
                Decal decal;decal.variant=ring;decal.sector=barrel.sector;decal.barrel=p.barrel;
                flatDecal(decal,barrel.x,barrel.y,ringImage.width*0.5f,ringImage.height*0.5f,unit(p.order,6)*2*doomPi,false,ringImage,floorAccepts);
                if(decal.count){decals.push_back(decal);++rings;stained[p.barrel]=1;}
            }
        }
    }
    if(M_CheckParm((char*)"-acidlog")) {
        for(const Decal &d:decals) {
            // A view for -renderview: eye height, from the first of eight
            // directions with a clear line to it, aimed at it.
            float floor=floorZ(&sectors[d.sector]),dist=d.ceiling?96:150,vx=d.x+dist,vy=d.y;
            for(int k=0;k<8;++k) {
                float a=k*doomPi/4,cx=std::cos(a),cy=std::sin(a),x=d.x+cx*dist,y=d.y+cy*dist;
                const sector_t &at=sectors[sectorOf(x,y)];
                WallHit hit;
                if(std::abs(floorZ(&at)-floor)>24||ceilZ(&at)-floorZ(&at)<56||firstSolidWall(d.x,d.y,floor+41,cx,cy,0,dist,hit))continue;
                vx=x;vy=y;break;
            }
            float eye=floorZ(&sectors[sectorOf(vx,vy)])+41;
            float angle=std::atan2(d.y-vy,d.x-vx)*180/doomPi,pitch=std::atan2(d.z-eye,std::hypot(d.x-vx,d.y-vy))*180/doomPi;
            fprintf(stderr,"3D acid: %s variant %d sector %d at %.0f %.0f %.0f view %.0f %.0f %.0f %.0f\n",
                    d.ceiling?"ceiling spot":d.variant<V_RING?"spill":"ring",d.variant,d.sector,d.x,d.y,d.z,vx,vy,angle,pitch);
        }
        for(const Drip &d:drips)fprintf(stderr,"3D acid: drip sector %d at %.0f %.0f\n",d.sector,d.x,d.y);
    }
    fprintf(stderr,"3D acid: map hash %08x, barrels %d, spills %d, rings %d, drips %d (ceiling spots %d).\n",
            seed,(int)barrels.size(),spills,rings,(int)drips.size(),ceilingSpots);
}

// Solid maps: a stain goes once a crater reaches it.
void refreshHidden() {
    const lab::MapWorld *world=SV_MapWorld();
    unsigned revision=world?world->revision():0;
    if(revision==hiddenRevision)return;
    hiddenRevision=revision;
    for(Decal &decal:decals) {
        decal.hidden=false;
        if(!world)continue;
        for(const auto &c:decal.checks)decal.hidden=decal.hidden||SV_Edited(c[0],c[1],c[2])!=0;
    }
}
// Once a tic: which barrels still stand (near where the map put them),
// and their tops for the drops.
void refreshAlive() {
    if(aliveTic==gametic)return;
    aliveTic=gametic;
    for(Barrel &barrel:barrels) {
        barrel.alive=false;
        for(mobj_t *thing=sectors[barrel.sector].thinglist;thing;thing=thing->snext) {
            if(thing->type!=MT_BARREL||thing->health<=0)continue;
            float x=units(thing->x),y=units(thing->y);
            if(std::hypot(x-barrel.x,y-barrel.y)>24)continue;
            barrel.alive=true;barrel.ax=x;barrel.ay=y;
            float top=units(thing->info->height)*0.76f; // the sprite stands about 32 of its 42 units
            if(thing->sprite>=0&&thing->sprite<numsprites) {
                const spritedef_t &def=sprites[thing->sprite];
                int frame=thing->frame&FF_FRAMEMASK;
                if(frame<def.numframes)top=units(spritetopoffset[def.spriteframes[frame].lump[0]]);
            }
            barrel.top=units(thing->z)+top;
            break;
        }
    }
}
std::array<float,3> dropColor(const sector_t &sector,float bright) {
    // Faintly self-lit: never darker than a dim room.
    float light=std::max(lighting(&sector),0.32f)*bright;
    return {std::min(1.0f,0.30f*light+0.03f),std::min(1.0f,0.92f*light+0.06f),std::min(1.0f,0.26f*light+0.02f)};
}
void drawDrips(const Uniforms &camera) {
    if(!settings.acidDrips||camera.effects[2]!=0)return;
    float now=gameSeconds();
    static const std::array<float,3> albedo={0.3f,0.9f,0.25f};
    for(const Drip &d:drips) {
        if(std::hypot(d.x-camera.eye[0],d.y-camera.eye[1])>768)continue;
        const sector_t &sector=sectors[d.sector];
        const Barrel &barrel=barrels[d.barrel];
        float top=ceilZ(&sector)-0.5f,floor=floorZ(&sector);
        bool onBarrel=barrel.alive&&std::hypot(barrel.ax-d.x,barrel.ay-d.y)<9&&barrel.top<top-4;
        float land=onBarrel?barrel.top:floor;
        float fall=std::sqrt(2*std::max(0.0f,top-land)/800);
        float period=1.6f+1.8f*hashUnit(3,0,d.seed)+fall,clock=now+hashUnit(4,0,d.seed)*period,age=clock-std::floor(clock/period)*period;
        uint32_t cycle=(uint32_t)(int)std::floor(clock/period);
        float hang=period-fall-0.2f;
        if(age<hang) {
            // The drop swells at the spot: a pixel, then a taller one.
            if(age>hang*0.45f)pixelBlock(particleVertices,camera,d.x,d.y,top-0.5f,0.55f,age>hang*0.8f?2.0f:1.0f,dropColor(sector,1.1f),false,&albedo,true,nullptr,0.75f);
        } else if(age<hang+fall) {
            float t=age-hang,z=top-400*t*t,length=std::clamp(t*800*0.012f,1.0f,4.0f);
            pixelBlock(particleVertices,camera,d.x,d.y,z+length*0.5f,0.55f,length/0.55f,dropColor(sector,1.15f),false,&albedo,true,nullptr,0.75f);
        } else {
            // Splash: specks thrown aside for three tics.
            int tic=(int)((age-hang-fall)*TICRATE);
            if(tic>2)continue;
            uint32_t seed=d.seed^cycle*2654435761u;
            int specks=onBarrel?3:4;
            for(int n=0;n<specks;++n) {
                float a=(n+hashUnit(n,tic,seed)*0.6f)*2*doomPi/specks,out=1.0f+1.3f*tic,up=onBarrel?(tic==1?2.0f:tic==2?1.0f:0.5f):(tic==1?1.2f:0.4f);
                pixelBlock(particleVertices,camera,d.x+std::cos(a)*out,d.y+std::sin(a)*out,land+up,0.5f,1,dropColor(sector,1.0f),true,&albedo,true,nullptr,0.7f);
            }
        }
    }
}
} // namespace

static void buildAcidFrame(const Uniforms &camera);
// -acidprofile: the average cost per frame, every 256 frames.
void buildAcid(const Uniforms &camera) {
    static const bool profiling=M_CheckParm((char*)"-acidprofile")!=0;
    if(!profiling){buildAcidFrame(camera);return;}
    static double total=0;static int frames=0;
    auto start=std::chrono::steady_clock::now();
    buildAcidFrame(camera);
    total+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    if(++frames==256){fprintf(stderr,"3D acid: %.4f ms a frame\n",total/frames);total=0;frames=0;}
}
static void buildAcidFrame(const Uniforms &camera) {
    if((!settings.acidSpills&&!settings.acidDrips)||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||floors.empty()||
       sectorFloors.size()<(size_t)numsectors||SV_Scene())return;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()) {builtLevel=r_levelserial;builtKey=settingsKey();build();}
    if(barrels.empty())return;
    refreshHidden();refreshAlive();
    const bool debug=settings.autoDetailDebug!=0;
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    const float fx=camera.forward[0],fy=camera.forward[1],fz=camera.forward[2];
    for(size_t k=0;k<decals.size();++k) {
        const Decal &decal=decals[k];
        if(decal.hidden||!decal.count)continue;
        float dx=decal.x-ex,dy=decal.y-ey,dz=decal.z-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance-decal.reach>1024||dx*fx+dy*fy+dz*fz<-decal.reach)continue;
        if(decal.ceiling?ez>decal.z:ez<decal.z)continue; // the back of the flat
        const sector_t *sector=&sectors[decal.sector];
        acidImage(decal.variant,debug);
        auto &out=batches[acidKeyBase+decal.variant+(debug?256:0)];
        // Wet while its barrel stands (it glints under dynamic lights),
        // dry and darker once it is gone.
        bool alive=decal.barrel<0||barrels[decal.barrel].alive;
        float wet=!debug&&alive&&!decal.ceiling&&decal.variant<V_RING?0.5f:0,dark=debug||alive?1.0f:0.78f;
        float lift=decalLift(decal.x,decal.y,camera)+0.03f*(k%4);
        float direction=decal.ceiling?-1:1;
        for(size_t n=0;n<decal.count;++n) {
            Vertex v=staticVertices[decal.first+n];
            unsigned own=v.mode>>MODE_SECTOR_SHIFT; // lit like the sector under each piece
            v.z+=direction*lift;v.light=debug?1:lighting(own>0&&own<=(unsigned)numsectors?&sectors[own-1]:sector);v.red=wet;v.green=dark;v.blue=0;
            v.lampTint=debug?0xFFFFFFFFu:0x8CFFFFFFu; // the glow mask at a little over half: faint
            out.push_back(v);
        }
    }
    drawDrips(camera);
}
void acidShutdown() {
    barrels.clear();decals.clear();staticVertices.clear();drips.clear();nearestCache.clear();
    builtLevel=~0u;builtKey=-1;hiddenRevision=~0u;aliveTic=-1;
}
} // namespace doom3d
