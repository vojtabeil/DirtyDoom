/* [personal] Dripping pipes: purely visual drops and puddles under a share of
   the procedural infrastructure (infrastructure.cpp hands over its candidate
   drip points: pipe joints, valves, elbows into the wall, duct seams, broken
   duct ends, and in corrupted areas growth nodes and hanging tendril tips).
   Placement and timing are deterministic (seed: FNV-1a over the map lumps,
   integer hashes only; never P_Random, never the simulation).
   - Sources: most drip slowly (a drop swells, falls under gravity and
     splashes), a few leak fast, now and then in a short stream. Wall-mounted
     ones leave a thin streak running down the wall under them.
   - Puddles: under each source an irregular pool at one texel a unit, sized
     by the leak rate, a dried rim and tide line, a few highlight texels, wet
     (glints under dynamic lights) while the source is there, dry and darker
     once a crater takes it. Close sources share one elongated pool.
   - Liquid by the shared corruption gradient (corruption.cpp) and hell kind:
     clean base water, rusty water (more under rusty pipes) and oil; acid where
     hell creeps in; dark orange-tinted ichor (or acid) in stone/fire hell;
     blood, bile and pus in flesh hell and from growths. Each source keeps one.
   Never on doors, lifts, moving sectors, teleporters, liquids or the sky, kept
   64 units from pickups and 128 from keys. Settings: pipeDrips,
   pipeDripsAmount; autoDetailDebug paints them in loud colours per liquid.
   -pipedripslog lists every source with a -renderview position. */
#include "internal.h"
#include "../../../solid-volume/scene.h"
#include "../../../solid-volume/map_world.h"
extern const lab::Scene *SV_Scene();
extern const lab::MapWorld *SV_MapWorld();
extern "C" int SV_Edited(float x,float y,float z);

namespace doom3d {
namespace {
// ---------------------------------------------------------------------------
// The map's identity (as acid.cpp does it) and small helpers.
uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
int mapLump() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    return W_CheckNumForName(name);
}
uint32_t mapHash(int lump) {
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x0d819e55u);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h;
}
float unit(uint32_t seed,uint32_t a,uint32_t b=0) {return (hash32(seed^hash32(a*2654435761u^b*0x9e3779b9u))&0xffffff)/16777216.0f;}
int sectorOf(float x,float y) {return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);}
float segmentDistance(Point p,Point a,Point b) {
    float ex=b.x-a.x,ey=b.y-a.y,l=ex*ex+ey*ey;
    float t=l>0?std::clamp(((p.x-a.x)*ex+(p.y-a.y)*ey)/l,0.0f,1.0f):0;
    return std::hypot(p.x-a.x-ex*t,p.y-a.y-ey*t);
}

// ---------------------------------------------------------------------------
// Liquids: muted pixel-art tones (deep, mid, highlight, dried crust, the dark
// wet stain round the pool), the drop's colour and how much its highlight
// texels glow (acid clearly, the rest a faint sheen that shows in the dark).
enum Liquid { L_WATER,L_RUSTY,L_OIL,L_ACID,L_ICHOR,L_BLOOD,L_BILE,L_PUS,L_COUNT };
const char *liquidNames[L_COUNT]={"water","rusty","oil","acid","ichor","blood","bile","pus"};
struct Tone { int r,g,b; };
struct Look { Tone deep,mid,hi,crust,stain;byte glow;std::array<float,3> drop;float selfLit;Tone loud; };
const Look looks[L_COUNT]={
    {{55,63,75},{83,91,107},{203,211,223},{99,95,87},{35,35,39},70,{0.50f,0.58f,0.66f},0.18f,{0,0,255}},     // water
    {{55,31,15},{91,51,23},{171,111,59},{103,63,31},{43,27,15},30,{0.56f,0.33f,0.16f},0.10f,{255,140,0}},     // rusty water
    {{13,10,7},{27,21,13},{95,87,107},{43,35,23},{21,17,13},40,{0.11f,0.09f,0.07f},0.06f,{120,70,30}},        // oil, a violet sheen
    {{19,41,11},{37,83,19},{119,255,111},{63,59,27},{33,31,19},200,{0.30f,0.90f,0.25f},0.32f,{140,255,0}},  // acid
    {{25,11,7},{59,21,7},{183,87,23},{53,27,15},{29,15,11},50,{0.42f,0.16f,0.05f},0.18f,{255,60,0}},        // ichor
    {{43,0,0},{87,7,7},{167,35,27},{57,11,7},{33,7,7},30,{0.46f,0.04f,0.03f},0.10f,{255,0,40}},               // blood
    {{55,63,11},{107,115,23},{195,191,63},{79,75,27},{43,43,15},30,{0.55f,0.57f,0.14f},0.10f,{255,255,0}},      // bile
    {{99,87,51},{143,131,79},{211,203,147},{95,83,47},{51,47,29},30,{0.72f,0.67f,0.43f},0.10f,{255,255,255}}, // pus
};

// ---------------------------------------------------------------------------
// Artwork per liquid, cached in images under keys clear of the others.
constexpr int dripKeyBase=-0x5A700000;
enum { S_SMALL,S_MEDIUM,S_LARGE,S_PAIR,S_STREAK,S_STREAKS=2,S_COUNT=S_STREAK+S_STREAKS };
constexpr float pairSpan=26; // the distance between a pair puddle's two centres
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
byte tone(Tone t,float f=1) {return paletteIndex(int(t.r*f),int(t.g*f),int(t.b*f));}
byte between(Tone a,Tone b,float t) {return paletteIndex(int(a.r+(b.r-a.r)*t),int(a.g+(b.g-a.g)*t),int(a.b+(b.b-a.b)*t));}
struct Canvas {
    int w,h;std::vector<byte> px,mask;
    Canvas(int width,int height):w(width),h(height),px((size_t)width*height*2,0),mask((size_t)width*height,0) {}
    void put(int x,int y,byte index,byte glow=0) {
        if(x<0||y<0||x>=w||y>=h)return;
        size_t i=(size_t)y*w+x;px[i*2]=index;px[i*2+1]=255;mask[i]=glow;
    }
};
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
// A puddle: blobs round one centre (or two for a pair), a noisy edge, a dried
// rim, a darker band, the pool (darker where deep), a thin film at the edge
// where the floor shows through, a few highlight texels, splash specks round it.
Canvas makePuddle(int liquid,int shape,uint32_t seed) {
    const Look &look=looks[liquid];
    int w=shape==S_SMALL?22:shape==S_MEDIUM?32:shape==S_LARGE?44:62,h=shape==S_PAIR?34:w;
    float radius=shape==S_SMALL?5.5f:shape==S_MEDIUM?9.0f:shape==S_LARGE?13.5f:9.5f;
    Canvas c(w,h);
    struct Blob { float x,y,r; };
    std::vector<Blob> blobs;
    std::vector<Point> centres;
    if(shape==S_PAIR)centres={{w*0.5f-pairSpan*0.5f,h*0.5f},{w*0.5f+pairSpan*0.5f,h*0.5f}};
    else centres={{w*0.5f,h*0.5f}};
    for(size_t k=0;k<centres.size();++k) {
        Point m=centres[k];
        blobs.push_back({m.x,m.y,radius*(0.85f+0.2f*hashUnit((int)k,1,seed))});
        int lobes=2+int(hashUnit((int)k,2,seed)*3);
        for(int i=0;i<lobes;++i) {
            float a=hashUnit(i,3+(int)k*7,seed)*2*doomPi,out=radius*(0.4f+0.45f*hashUnit(i,4+(int)k*7,seed));
            blobs.push_back({m.x+std::cos(a)*out,m.y+std::sin(a)*out*0.8f,radius*(0.35f+0.3f*hashUnit(i,5+(int)k*7,seed))});
        }
    }
    if(shape==S_PAIR)blobs.push_back({w*0.5f,h*0.5f,radius*0.6f}); // the neck between them
    std::vector<char> inside((size_t)w*h,0);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        float px=x+0.5f,py=y+0.5f,field=0;
        for(const Blob &b:blobs){float dx=px-b.x,dy=py-b.y;field+=b.r*b.r/std::max(0.5f,dx*dx+dy*dy);}
        float edge=1.0f+(valueNoise((float)x,(float)y,3,seed^1u)-0.5f)*0.7f+(hashUnit(x,y,seed^2u)-0.5f)*0.12f;
        inside[(size_t)y*w+x]=field>edge&&x>1&&y>1&&x<w-2&&y<h-2;
    }
    auto depth=distanceTo(inside,w,h,true),reach=distanceTo(inside,w,h,false);
    int deepest=1;for(size_t i=0;i<depth.size();++i)if(inside[i])deepest=std::max(deepest,depth[i]);
    // The wet stain round it, an old tide line, splash specks.
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        int r=reach[(size_t)y*w+x];
        if(r<1||r>3)continue;
        float u=hashUnit(x,y,seed^0x51u);
        if(r==3&&u<0.3f)c.put(x,y,tone(look.crust,0.8f));
        else if(r==1&&u<0.45f)c.put(x,y,tone(look.stain));
        else if(r==2&&u<0.06f)c.put(x,y,tone(look.mid));
    }
    bool clear=liquid==L_WATER; // water: more floor shows through
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        size_t i=(size_t)y*w+x;
        if(!inside[i])continue;
        int d=depth[i];float u=hashUnit(x,y,seed^3u),n=valueNoise((float)x,(float)y,4,seed^4u),film=valueNoise((float)x,(float)y,3,seed^9u);
        float deep=std::clamp((d-2)/(float)std::max(1,deepest-2),0.0f,1.0f);
        if(d==1) c.put(x,y,u<0.35f?tone(look.crust):u<0.8f?tone(look.crust,0.8f):tone(look.stain)); // dried rim
        else if(d==2) c.put(x,y,u<0.5f?tone(look.stain):between(look.stain,look.deep,0.5f));
        else if(d<=4&&film<(clear?0.42f:0.26f)&&u>0.12f) continue;                                   // a thin film
        else if(u<(clear?0.03f:0.018f)&&d>=3) c.put(x,y,tone(look.hi),look.glow);                                    // highlights
        else if(u<0.04f&&d>=3) c.put(x,y,between(look.mid,look.hi,0.4f),look.glow/4);
        else c.put(x,y,between(look.mid,look.deep,std::clamp(deep*0.8f+(n-0.5f)*0.5f,0.0f,1.0f)));
    }
    return c;
}
// A thin run down the wall: a wavy one-texel line (two near the top), a
// darker edge, a bead at the bottom.
Canvas makeStreak(int liquid,int variant,uint32_t seed) {
    const Look &look=looks[liquid];
    const int w=6,h=36;
    Canvas c(w,h);
    float x=2.5f+hashUnit(variant,1,seed);
    int length=h-3-int(hashUnit(variant,2,seed)*10);
    for(int y=0;y<length;++y) {
        int ix=(int)x;
        float u=hashUnit(ix,y,seed^5u);
        c.put(ix,y,y<length-2&&u<0.7f?tone(look.deep):tone(look.mid));
        if(y<6)c.put(ix+1,y,tone(look.stain));
        else if(u<0.25f)c.put(ix+(u<0.12f?1:-1),y,tone(look.stain));
        if(hashUnit(y,variant,seed^6u)<0.18f)x=std::clamp(x+(hashUnit(y,3,seed)<0.5f?-1.0f:1.0f),1.5f,w-2.5f);
    }
    int ix=(int)x;
    c.put(ix,length,tone(look.mid));c.put(ix-1,length,tone(look.deep));c.put(ix+1,length,tone(look.deep));c.put(ix,length+1,tone(look.deep));
    if(look.glow)c.put(ix,length,tone(look.hi),look.glow/2);
    return c;
}
int imageKey(int liquid,int shape,bool debug) {return dripKeyBase+liquid*16+shape+(debug?256:0);}
Image &dripImage(int liquid,int shape,bool debug) {
    int key=imageKey(liquid,shape,debug);
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)(liquid*16+shape)*0x9e3779b9u+0x0d819e55u);
    Canvas c=shape<S_STREAK?makePuddle(liquid,shape,seed):makeStreak(liquid,shape-S_STREAK,seed);
    if(debug) {
        Tone loud=looks[liquid].loud;byte index=paletteIndex(loud.r,loud.g,loud.b);
        for(size_t i=0;i+1<c.px.size();i+=2)if(c.px[i+1])c.px[i]=index;
        std::fill(c.mask.begin(),c.mask.end(),0);
    }
    bool glowing=std::any_of(c.mask.begin(),c.mask.end(),[](byte m){return m!=0;});
    return images.emplace(key,upload(c.w,c.h,c.px.data(),0,0,glowing?c.mask.data():nullptr)).first->second;
}

// ---------------------------------------------------------------------------
// This level's drips.
struct Source {
    float x,y,top,land;int sector,chunk,liquid,kind,puddle=-1;
    float rate,period,phase;bool fast;uint32_t seed;
    float nx=0,ny=0; // out of the wall it hangs on (0: none)
    bool hidden=false;
};
struct Decal {
    int liquid=0,shape=0,sector=0;bool hidden=false;
    float x=0,y=0,z=0,reach=0;size_t first=0,count=0;
    std::vector<int> sources;
    std::array<std::array<float,3>,2> checks{};
};
struct Streak { int liquid,variant,line,side,source;float along,x,y,nx,ny,top,bottom; };
std::vector<Source> sources;
std::vector<Decal> puddles;
std::vector<Streak> streaks;
std::vector<Vertex> staticVertices;
std::vector<int> leafSector;
unsigned builtLevel=~0u,builtSerial=~0u,hiddenRevision=~0u;int builtKey=-1;

int settingsKey() {
    if(!settings.pipeDrips)return 0;
    return 1+(int)std::lround(std::clamp(settings.pipeDripsAmount,0.0f,2.0f)*100);
}
// A rotated rectangle on a sector's floor, clipped to the floor polygons of
// its sector and of the neighbours that accept it (as acid.cpp does it).
void flatDecal(Decal &decal,float cx,float cy,float halfU,float halfV,float angle,bool flip,const Image &image,
               const std::function<bool(int,float)> &accept) {
    const sector_t &home=sectors[decal.sector];
    float c=std::cos(angle),s=std::sin(angle),reach=std::hypot(halfU,halfV);
    Point across={c,s},up={-s,c};
    auto corner=[&](float u,float v){return Point{cx+across.x*u+up.x*v,cy+across.y*u+up.y*v};};
    std::vector<Point> square={corner(-halfU,-halfV),corner(halfU,-halfV),corner(halfU,halfV),corner(-halfU,halfV)};
    float z=floorZ(&home);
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
    decal.checks={std::array<float,3>{cx,cy,z-1},std::array<float,3>{cx,cy,z+1}};
}

// The liquid of a source: by the corruption at it, the hell kind, what it is
// and its finish; dithered a little across the thresholds.
int chooseLiquid(const InfraDripPoint &p,int sector,uint32_t own) {
    float c=std::clamp(pointCorruption(p.x,p.y,sector)+(unit(own,20)-0.5f)*0.12f,0.0f,1.0f);
    int kind=sectorHellKind(sector);
    float wt[L_COUNT]={};
    bool growth=p.kind==DRIP_GROWTH_NODE||p.kind==DRIP_GROWTH_TIP;
    bool duct=p.kind==DRIP_DUCT_SEAM||p.kind==DRIP_DUCT_BROKEN;
    if(growth) {
        if(kind==1){wt[L_BLOOD]=0.5f;wt[L_BILE]=0.3f;wt[L_PUS]=0.2f;}
        else {wt[L_ICHOR]=0.4f;wt[L_BLOOD]=0.4f;wt[L_BILE]=0.2f;}
    } else if(c<0.28f) {
        if(duct){wt[L_WATER]=0.75f;wt[L_RUSTY]=0.2f;wt[L_OIL]=0.05f;}
        else {
            wt[L_WATER]=0.45f;wt[L_RUSTY]=0.3f+(p.finish?0.35f:0)+(gamemode!=commercial&&gameepisode>=2?0.15f:0);
            wt[L_OIL]=0.2f+(p.kind==DRIP_PIPE_VALVE?0.25f:0);
        }
    } else if(c<0.5f) {
        wt[L_ACID]=0.55f;wt[L_RUSTY]=0.2f;wt[L_OIL]=duct?0.05f:0.15f;wt[L_WATER]=0.1f;
    } else if(kind==1) {
        wt[L_BLOOD]=0.45f;wt[L_BILE]=0.35f;wt[L_PUS]=0.2f;
    } else {
        wt[L_ICHOR]=0.5f;wt[L_ACID]=0.3f;wt[L_BLOOD]=0.2f;
    }
    float sum=0;for(float v:wt)sum+=v;
    float u=unit(own,21)*sum;
    for(int l=0;l<L_COUNT;++l){if(u<wt[l]&&wt[l]>0)return l;u-=wt[l];}
    return L_WATER;
}

void build() {
    sources.clear();puddles.clear();streaks.clear();staticVertices.clear();
    hiddenRevision=~0u;
    leafSector.assign(floors.size(),-1);
    for(int s=0;s<numsectors;++s)for(int leaf:sectorFloors[s])if(leaf>=0&&leaf<(int)leafSector.size())leafSector[leaf]=s;
    float amount=std::clamp(settings.pipeDripsAmount,0.0f,2.0f);
    unsigned serial=0;
    const std::vector<InfraDripPoint> &points=infrastructureDripPoints(serial);
    if(!settings.pipeDrips||amount<=0||numsectors<=0||points.empty())return;
    int lump=mapLump();
    uint32_t seed=hash32(mapHash(lump)^0x51d2c0deu);
    // Keep-clear zones from the THINGS lump (as acid.cpp).
    struct Clear { float x,y,radius; };
    std::vector<Clear> clear;
    if(lump>=0) {
        int length=W_LumpLength(lump+ML_THINGS);
        const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
        for(int i=0;i+10<=length;i+=10) {
            auto s=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
            int type=s(6),flags=s(8);
            if(flags&16)continue;
            float radius=0;
            if(type==5||type==6||type==13||type==38||type==39||type==40)radius=128;
            else if((type>=2001&&type<=2026)||(type>=2045&&type<=2049)||type==8||type==17||type==83)radius=64;
            else if((type>=1&&type<=4)||type==11||type==14)radius=32;
            if(radius>0)clear.push_back({(float)s(0),(float)s(2),radius});
        }
    }
    auto clearOf=[&](float x,float y,float extra) {
        for(const Clear &c:clear)if(std::hypot(c.x-x,c.y-y)<c.radius+extra)return false;
        return true;
    };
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
    // Guarded walls: line specials (doors, switches, teleporters) and walls
    // of moving sectors.
    std::vector<std::pair<Point,Point>> guarded;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        const sector_t *front=line.frontsector,*back=line.backsector;
        if(line.special!=0||(front&&moving[front-sectors])||(back&&moving[back-sectors]))
            guarded.push_back({{units(line.v1->x),units(line.v1->y)},{units(line.v2->x),units(line.v2->y)}});
    }
    auto guardDistance=[&](Point p) {
        float best=1e9f;
        for(const auto &g:guarded)best=std::min(best,segmentDistance(p,g.first,g.second));
        return best;
    };
    // Candidates that may drip, in hashed order.
    static const float chance[DRIP_KINDS]={0.18f,0.55f,0.30f,0.12f,0.70f,0.10f,0.22f};
    struct Pick { uint32_t order;int index; };
    std::vector<Pick> picks;
    for(int i=0;i<(int)points.size();++i) {
        const InfraDripPoint &p=points[i];
        uint32_t own=hash32(seed^(uint32_t)i*0x27d4eb2fu^(uint32_t)p.kind*0x165667b1u);
        int home=p.sector>=0&&p.sector<numsectors?p.sector:sectorOf(p.x,p.y);
        float c=sectorCorruption(home);
        if(p.kind==DRIP_GROWTH_NODE&&c<0.3f)continue;
        float want=chance[p.kind]*amount*(0.75f+0.5f*c);
        if(unit(own,1)<want)picks.push_back({own,i});
    }
    std::sort(picks.begin(),picks.end(),[](const Pick &a,const Pick &b){return a.order<b.order;});
    int cap=(int)std::lround(8+20*amount);
    int perLiquid[L_COUNT]={},fast=0,merged=0;
    for(const Pick &pick:picks) {
        if((int)sources.size()>=cap)break;
        const InfraDripPoint &p=points[pick.index];
        uint32_t own=pick.order;
        int s=sectorOf(p.x,p.y);
        if(s<0||s>=numsectors||moving[s]||liquid(s))continue;
        if(p.sector>=0&&p.sector<numsectors&&moving[p.sector])continue;
        const sector_t &below=sectors[s];
        float floor=floorZ(&below);
        if(ceilZ(&below)<p.z+0.5f||p.z-floor<32)continue;
        bool apart=true;
        for(const Source &o:sources)if(std::hypot(o.x-p.x,o.y-p.y)<12){apart=false;break;}
        if(!apart)continue;
        Source src{};
        src.x=p.x;src.y=p.y;src.top=p.z;src.land=floor;src.sector=s;src.chunk=p.chunk;src.kind=p.kind;src.seed=own;
        src.liquid=chooseLiquid(p,s,own);
        if(p.line>=0){float dx=p.x-p.wallX,dy=p.y-p.wallY,l=std::hypot(dx,dy);if(l>0.5f){src.nx=dx/l;src.ny=dy/l;}}
        float fastChance=p.kind==DRIP_DUCT_BROKEN||p.kind==DRIP_PIPE_VALVE?0.25f:p.kind==DRIP_GROWTH_TIP?0.08f:0.13f;
        src.fast=unit(own,2)<fastChance;
        src.rate=src.fast?1.6f+0.8f*unit(own,3):0.35f+0.75f*unit(own,3);
        src.period=src.fast?0.42f+0.35f*unit(own,4):std::clamp((2.4f+2.8f*unit(own,4))/(src.rate+0.4f),1.4f,6.5f);
        src.phase=unit(own,5)*src.period;
        // The puddle: grows by the leak, shared with a close one.
        int shape=src.rate<0.6f?S_SMALL:src.rate<1.2f?S_MEDIUM:S_LARGE;
        if(p.kind==DRIP_GROWTH_TIP||p.kind==DRIP_GROWTH_NODE)shape=std::min(shape,(int)S_MEDIUM);
        float radius=shape==S_SMALL?8.0f:shape==S_MEDIUM?13.0f:19.0f;
        if(!clearOf(p.x,p.y,radius)||guardDistance({p.x,p.y})<radius+8)continue;
        int target=-1;
        for(int k=0;k<(int)puddles.size();++k) {
            const Decal &d=puddles[k];
            if(std::abs(d.z-floor)>0.5f)continue;
            float dist=std::hypot(d.x-p.x,d.y-p.y);
            if(dist<d.reach*0.6f+radius*0.6f){target=k;break;}
        }
        sources.push_back(src);
        int si=(int)sources.size()-1;
        if(target>=0) {
            Decal &d=puddles[target];
            const Source &first=sources[d.sources.front()];
            float dist=std::hypot(first.x-p.x,first.y-p.y);
            if(d.shape!=S_PAIR&&d.sources.size()==1&&dist>8&&dist<40) {
                // Two leaks: one elongated pool between them.
                Decal pair;pair.liquid=d.liquid;pair.shape=S_PAIR;pair.sector=d.sector;pair.sources=d.sources;
                const Image &image=dripImage(pair.liquid,S_PAIR,false);
                float angle=std::atan2(p.y-first.y,p.x-first.x),cx=(p.x+first.x)*0.5f,cy=(p.y+first.y)*0.5f;
                flatDecal(pair,cx,cy,image.width*0.5f,image.height*0.5f,angle,unit(own,6)<0.5f,image,floorAccepts);
                if(pair.count){pair.sources.push_back(si);d=pair;}
                else d.sources.push_back(si);
            } else d.sources.push_back(si);
            sources[si].puddle=target;sources[si].liquid=d.liquid;++merged; // one pool, one liquid
        } else {
            Decal decal;decal.liquid=src.liquid;decal.shape=shape;decal.sector=s;
            const Image &image=dripImage(src.liquid,shape,false);
            // Against a wall it spreads out into the room, not into the wall.
            float cx=p.x,cy=p.y;
            if(p.line>=0) {
                float dx=p.x-p.wallX,dy=p.y-p.wallY,dist=std::hypot(dx,dy),shift=std::max(0.0f,radius*0.55f-dist);
                if(dist>0.5f&&sectorOf(cx+dx/dist*shift,cy+dy/dist*shift)==s){cx+=dx/dist*shift;cy+=dy/dist*shift;}
            }
            flatDecal(decal,cx,cy,image.width*0.5f,image.height*0.5f,unit(own,7)*2*doomPi,unit(own,8)<0.5f,image,floorAccepts);
            if(decal.count) {
                decal.sources.push_back(si);puddles.push_back(decal);
                sources[si].puddle=(int)puddles.size()-1;
            }
        }
        ++perLiquid[sources[si].liquid];fast+=src.fast?1:0;
        // A streak down the wall under wall-mounted sources close to it.
        if(p.line>=0&&p.line<numlines&&unit(own,9)<0.75f) {
            float dx=p.wallX-p.x,dy=p.wallY-p.y,dist=std::hypot(dx,dy);
            float top=p.clearFrom-1,length=10+(src.fast?22:14)*unit(own,10),bottom=std::max(floor+8,top-length);
            WallHit hitTop,hitBottom;
            if(dist>0.5f&&dist<18&&top-bottom>=6&&
               firstSolidWall(p.x,p.y,top-1,dx/dist,dy/dist,0,dist+4,hitTop)&&hitTop.line==p.line&&
               firstSolidWall(p.x,p.y,bottom+1,dx/dist,dy/dist,0,dist+4,hitBottom)&&hitBottom.line==p.line) {
                Streak st{};
                st.liquid=sources[si].liquid;st.variant=(int)(own>>12)%S_STREAKS;st.line=p.line;st.side=p.side;st.source=si;
                st.along=p.along;st.x=p.wallX;st.y=p.wallY;st.nx=-dx/dist;st.ny=-dy/dist;st.top=top;st.bottom=bottom;
                streaks.push_back(st);
            }
        }
    }
    // Pair rebuilds leave the replaced pieces in staticVertices unused: fine.
    if(M_CheckParm((char*)"-pipedripslog")) {
        static const char *kinds[DRIP_KINDS]={"flange","valve","elbow","duct seam","broken duct","growth node","tendril tip"};
        for(const Source &d:sources) {
            float floor=d.land,dist=150,vx=d.x+dist,vy=d.y;
            float base=d.nx||d.ny?std::atan2(d.ny,d.nx):0;
            for(int k=0;k<8;++k) {
                float a=base+((k+1)/2)*(k%2?1:-1)*doomPi/8,cx=std::cos(a),cy=std::sin(a),x=d.x+cx*dist,y=d.y+cy*dist;
                const sector_t &at=sectors[sectorOf(x,y)];
                WallHit hit;
                if(std::abs(floorZ(&at)-floor)>24||ceilZ(&at)-floorZ(&at)<56||firstSolidWall(d.x,d.y,floor+41,cx,cy,0,dist,hit))continue;
                vx=x;vy=y;break;
            }
            float eye=floorZ(&sectors[sectorOf(vx,vy)])+41,mid=(d.top+d.land)*0.5f;
            float angle=std::atan2(d.y-vy,d.x-vx)*180/doomPi,pitch=std::atan2(mid-eye,std::hypot(d.x-vx,d.y-vy))*180/doomPi;
            fprintf(stderr,"3D pipe drips: %s %s%s sector %d at %.0f %.0f %.0f (fall %.0f) view %.0f %.0f %.0f %.0f\n",
                    liquidNames[d.liquid],kinds[d.kind],d.fast?" fast":"",d.sector,d.x,d.y,d.top,d.top-d.land,vx,vy,angle,pitch);
        }
    }
    fprintf(stderr,"3D pipe drips: map hash %08x, candidates %d, sources %d (water %d, rusty %d, oil %d, acid %d, ichor %d, blood %d, bile %d, pus %d; fast %d), "
            "puddles %d (%d sources sharing), streaks %d\n",seed,(int)points.size(),(int)sources.size(),perLiquid[L_WATER],perLiquid[L_RUSTY],perLiquid[L_OIL],
            perLiquid[L_ACID],perLiquid[L_ICHOR],perLiquid[L_BLOOD],perLiquid[L_BILE],perLiquid[L_PUS],fast,(int)puddles.size(),merged,(int)streaks.size());
}

// Solid maps: a puddle goes once a crater reaches it; a source with its run.
void refreshHidden() {
    for(Source &s:sources)s.hidden=infrastructureChunkHidden(s.chunk);
    const lab::MapWorld *world=SV_MapWorld();
    unsigned revision=world?world->revision():0;
    if(revision==hiddenRevision)return;
    hiddenRevision=revision;
    for(Decal &decal:puddles) {
        decal.hidden=false;
        if(!world)continue;
        for(const auto &c:decal.checks)decal.hidden=decal.hidden||SV_Edited(c[0],c[1],c[2])!=0;
    }
}

std::array<float,3> dropColor(const Source &s,float bright,bool debug) {
    const Look &look=looks[s.liquid];
    if(debug)return {look.loud.r/255.0f,look.loud.g/255.0f,look.loud.b/255.0f};
    float light=std::max(lighting(&sectors[s.sector]),look.selfLit)*bright;
    return {std::min(1.0f,look.drop[0]*light+0.01f),std::min(1.0f,look.drop[1]*light+0.01f),std::min(1.0f,look.drop[2]*light+0.01f)};
}
// Drops: the next one swells at the source, falling ones under gravity, a
// splash of specks for three tics. Fast sources now and then run a short
// stream. At most maxDrops blocks a frame; the nearest sources first.
constexpr int maxDrops=72;
void drawDrops(const Uniforms &camera,bool debug) {
    if(camera.effects[2]!=0)return;
    float now=gameSeconds();
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    struct Near { float distance;int index; };
    std::vector<Near> near;
    for(int i=0;i<(int)sources.size();++i) {
        const Source &s=sources[i];
        if(s.hidden)continue;
        float dx=s.x-ex,dy=s.y-ey,dz=(s.top+s.land)*0.5f-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance>900||dx*camera.forward[0]+dy*camera.forward[1]+dz*camera.forward[2]<-(s.top-s.land))continue;
        near.push_back({distance,i});
    }
    std::sort(near.begin(),near.end(),[](const Near &a,const Near &b){return a.distance<b.distance;});
    int budget=maxDrops;
    for(const Near &n:near) {
        if(budget<=0)break;
        const Source &s=sources[n.index];
        const std::array<float,3> &albedo=looks[s.liquid].drop;
        bool detail=n.distance<520;
        float land=s.land+(detail?groundReliefAt(s.x,s.y,s.sector):0);
        float fall=std::sqrt(2*std::max(0.0f,s.top-land)/800);
        float splash=detail?3.0f/TICRATE:0;
        auto falling=[&](float t,uint32_t cycle,bool stream) {
            if(budget<=0)return;
            if(t<fall) {
                float z=s.top-400*t*t,length=std::clamp(t*800*(stream?0.02f:0.012f),1.0f,stream?6.0f:4.0f);
                pixelBlock(particleVertices,camera,s.x,s.y,z-length*0.5f,0.55f,length/0.55f,dropColor(s,1.1f,debug),false,&albedo,true,nullptr,0.8f);
                --budget;
            } else if(t<fall+splash) {
                int tic=(int)((t-fall)*TICRATE);
                uint32_t seed=s.seed^cycle*2654435761u;
                int specks=stream?2:3;
                for(int k=0;k<specks&&budget>0;++k,--budget) {
                    float a=(k+hashUnit(k,tic,seed)*0.6f)*2*doomPi/specks,out=1.0f+1.2f*tic,up=tic==1?1.2f:0.4f;
                    pixelBlock(particleVertices,camera,s.x+std::cos(a)*out,s.y+std::sin(a)*out,land+up,0.5f,1,dropColor(s,1.0f,debug),true,&albedo,true,nullptr,0.7f);
                }
            }
        };
        // The regular drip.
        float clock=now+s.phase;
        int64_t cycle=(int64_t)std::floor(clock/s.period);
        for(int64_t k=cycle;k>=cycle-8&&budget>0;--k) {
            float t=clock-k*s.period;
            if(t>fall+splash)break;
            falling(t,(uint32_t)k,false);
        }
        // The next drop swelling at the source.
        float toNext=(cycle+1)*s.period-clock,swell=std::min(0.9f,s.period*0.6f);
        if(detail&&toNext<swell&&budget>0) {
            pixelBlock(particleVertices,camera,s.x,s.y,s.top-0.3f,0.55f,toNext<swell*0.35f?2.0f:1.0f,dropColor(s,1.05f,debug),false,&albedo,true,nullptr,0.75f);
            --budget;
        }
        // Fast leaks: a short stream in some six-second windows.
        if(s.fast) {
            const float window=6;
            float wclock=now+s.phase*3.1f;
            int64_t w=(int64_t)std::floor(wclock/window);
            for(int64_t k=w;k>=w-1&&budget>0;--k) {
                uint32_t h=s.seed^(uint32_t)k*0x9e3779b9u;
                if(unit(h,30)>=0.35f)continue;
                float start=k*window+unit(h,31)*(window-2.5f),length=1.2f+unit(h,32)*1.0f,step=0.11f;
                float from=std::max(start,wclock-fall-splash),to=std::min(start+length,wclock);
                for(float born=start+std::ceil((from-start)/step)*step;born<=to&&budget>0;born+=step)
                    falling(wclock-born,(uint32_t)k*977u+(uint32_t)std::lround((born-start)/step),true);
            }
        }
    }
}
} // namespace

void buildPipeDrips(const Uniforms &camera) {
    if(!settings.pipeDrips||(!settings.infrastructure&&!settings.organicGrowth)||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||floors.empty()||
       sectorFloors.size()<(size_t)numsectors||SV_Scene())return;
    unsigned serial=0;infrastructureDripPoints(serial);
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()||builtSerial!=serial) {
        builtLevel=r_levelserial;builtKey=settingsKey();builtSerial=serial;
        try {build();}catch(const std::exception &ex){sources.clear();puddles.clear();streaks.clear();fprintf(stderr,"3D pipe drips: %s\n",ex.what());}
    }
    if(sources.empty())return;
    refreshHidden();
    const bool debug=settings.autoDetailDebug!=0;
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    const float fx=camera.forward[0],fy=camera.forward[1],fz=camera.forward[2];
    for(size_t k=0;k<puddles.size();++k) {
        const Decal &decal=puddles[k];
        if(decal.hidden||!decal.count)continue;
        float dx=decal.x-ex,dy=decal.y-ey,dz=decal.z-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance-decal.reach>1024||dx*fx+dy*fy+dz*fz<-decal.reach||ez<decal.z)continue;
        const sector_t *sector=&sectors[decal.sector];
        dripImage(decal.liquid,decal.shape,debug);
        auto &out=batches[imageKey(decal.liquid,decal.shape,debug)];
        // Wet while a source feeds it (it glints under dynamic lights), dry
        // and darker once its runs are gone.
        bool fed=false;for(int s:decal.sources)fed=fed||!sources[s].hidden;
        float wet=!debug&&fed?(decal.liquid==L_OIL||decal.liquid==L_WATER?0.65f:0.5f):0,dark=debug||fed?1.0f:0.78f;
        float lift=decalLift(decal.x,decal.y,camera)+0.04f+0.03f*(k%4);
        for(size_t n=0;n<decal.count;++n) {
            Vertex v=staticVertices[decal.first+n];
            unsigned own=v.mode>>MODE_SECTOR_SHIFT;
            v.z+=lift;v.light=debug?1:lighting(own>0&&own<=(unsigned)numsectors?&sectors[own-1]:sector);v.red=wet;v.green=dark;v.blue=0;
            v.lampTint=debug?0xFFFFFFFFu:0x8CFFFFFFu; // the glow mask faint
            out.push_back(v);
        }
    }
    for(const Streak &st:streaks) {
        float dx=st.x-ex,dy=st.y-ey,dz=(st.top+st.bottom)*0.5f-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance>900||dx*fx+dy*fy+dz*fz<-32)continue;
        if((ex-st.x)*st.nx+(ey-st.y)*st.ny<0)continue; // behind the wall
        const line_t &line=lines[st.line];
        const sector_t *front=sides[line.sidenum[st.side]].sector;
        const Image &image=dripImage(st.liquid,S_STREAK+st.variant,debug);
        float light=debug?1:lighting(front),dark=debug||!sources[st.source].hidden?1.0f:0.8f;
        float lift=decalLift(st.x,st.y,camera)+0.3f;
        float tx=-st.ny,ty=st.nx,hw=image.width*0.5f; // the face direction
        unsigned mode=MODE_BLOOD|sectorMode(front);
        float shown=std::min((float)image.height,st.top-st.bottom);
        auto vertex=[&](float u,float z,float s,float t) {
            Vertex v{};v.x=st.x+tx*u+st.nx*lift;v.y=st.y+ty*u+st.ny*lift;v.z=z;v.u=s;v.v=t;v.light=light;v.mode=mode;v.green=dark;
            bakeWallCoordinates(line,st.side,std::max(0.0f,st.along+u),v); // along the face (infrastructure.cpp: room on its right)
            v.lampTint=debug?0xFFFFFFFFu:0x8CFFFFFFu;
            return v;
        };
        float top=st.bottom+shown;
        quad(batches[imageKey(st.liquid,S_STREAK+st.variant,debug)],vertex(-hw,top,0,image.height-shown),vertex(hw,top,(float)image.width,image.height-shown),
             vertex(hw,st.bottom,(float)image.width,(float)image.height),vertex(-hw,st.bottom,0,(float)image.height));
    }
    drawDrops(camera,debug);
}
void pipeDripsShutdown() {
    sources.clear();puddles.clear();streaks.clear();staticVertices.clear();nearestCache.clear();
    builtLevel=~0u;builtSerial=~0u;hiddenRevision=~0u;builtKey=-1;
}
} // namespace doom3d
