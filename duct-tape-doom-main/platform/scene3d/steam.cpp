/* [personal] Steam sources in tech areas and glowing, steaming rifts in hell:
   purely visual, placed deterministically from the map (seed: FNV-1a over the
   map lumps, things read from the THINGS lump, integer hashing only; never the
   game's random numbers), artwork generated from the WAD's own palette at one
   texel a unit.
   Tech (scaled down by sectorCorruption):
   - Wall vents: a small grille on a tech wall puffing steam now and then, or
     breathing a thin continuous wisp; some drip condensation.
   - Ceiling exhausts: a square grille on a tech ceiling; puffs drop out of it,
     curl back up and spread under the ceiling; some drip.
   - Floor grates: thin steam rising from the grate flats the map has (FLAT4),
     and from a few small grate decals near walls in machine rooms.
   - Pipe leaks: a pipe run along a wall just under the ceiling (or a pipe
     texture) hissing a short jet from a joint in bursts.
   Near nukage the steam takes a toxic green tint.
   Hell (sectorCorruption >= ~0.4, stone and fire kind): jagged glowing rifts
   in floors (along walls, in corners, by lava) and the foot of walls: orange
   and red cores (emissive, flickering) with charred edges, smoke rising from
   them, heat shimmer, a spark now and then and a faint flickering light.
   Puffs are chunky palette blocks (pixelBlock) on their own cycles, phases
   from hashes; distant sources draw fewer and fade, all puffs are capped.
   Never on liquids or sectors that can move, kept clear of pickups, keys,
   starts and special or door walls. Settings: steam, steamAmount, hellRifts,
   hellRiftsAmount, riftLight; autoDetailDebug paints the artwork and the
   steam in loud colours. -steamlog lists sources with -renderview views,
   -steamprofile prints the cost per frame. */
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
// The map's identity and its THINGS (as acid.cpp does it).
uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
int mapLump() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    return W_CheckNumForName(name);
}
uint32_t mapHash(int lump) {
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x57ea4u);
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
bool prefixed(const char *name,std::initializer_list<const char*> prefixes) {
    for(const char *p:prefixes)if(strncmp(name,p,strlen(p))==0)return true;
    return false;
}
// Wall texture kinds for placement: what a vent may sit on, what makes a
// room "tech", what a rift may break out of.
enum WallKind { W_OTHER=0,W_TECH,W_COMPUTER,W_GRATE,W_PIPE,W_METAL,W_STONE,W_HELL,W_AVOID };
WallKind wallKind(int texture) {
    if(texture<=0||texture>=numtextures)return W_OTHER;
    char name[9]={};R_TextureName(texture,name);
    if(prefixed(name,{"SW1","SW2","DOOR","BIGDOOR","SPCDOOR","EXIT","PLAT","LITE","SKY","STEP"}))return W_AVOID;
    if(prefixed(name,{"BRNBIG","BRNSMAL","MIDGRATE","MIDBRN"}))return W_GRATE;
    if(prefixed(name,{"PIPE","BROWNPIP"}))return W_PIPE;
    if(prefixed(name,{"COMP","PLANET","SPACEW"}))return W_COMPUTER;
    if(prefixed(name,{"TEK","SHAWN","STAR","GRAY","ICKWALL","PANEL","MODWALL","SILVER","BRNPOIS","GRAYPOIS"}))return W_TECH;
    if(prefixed(name,{"METAL","SUPPORT","BROWN","BRONZE","LITEMET"}))return W_METAL;
    if(prefixed(name,{"GST","SP_ROCK","ROCKRED","FIRE","MARB","SKULWAL","SKIN","SP_HOT","CRACKLE","WOODGARG","SP_FACE"}))return W_HELL;
    if(prefixed(name,{"ROCK","TANROCK","ASHWALL","STONE","CEMENT","BRICK","BSTONE","STUCCO","GRAYVINE","MOSS"}))return W_STONE;
    return W_OTHER;
}
std::string flatName(int pic) {
    if(pic<0||pic>=numflats)return "";
    char name[9]={};memcpy(name,lumpinfo[firstflat+flattranslation[pic]].name,8);
    for(char &c:name)c=(char)toupper((unsigned char)c);
    return name;
}
bool techFlat(const std::string &n) {return prefixed(n.c_str(),{"FLOOR0","FLOOR1","FLOOR3","FLOOR4","FLOOR5","CEIL3","CEIL4","CEIL5","COMP","FLAT14","FLAT18","FLAT19","FLAT20","FLAT23","FLAT3","FLAT4","FLAT5","FLAT9","CONS","TLITE"});}
bool grateFlat(const std::string &n) {return n=="FLAT4";}
bool nukageFlat(const std::string &n) {return prefixed(n.c_str(),{"NUKAGE","SLIME"});}
bool lavaFlat(const std::string &n) {return prefixed(n.c_str(),{"LAVA"});}
bool hellFlat(const std::string &n) {return prefixed(n.c_str(),{"FLOOR6","FLOOR1_6","RROCK","MFLR8","FLAT5_6","FLAT5_7","FLAT5_8","DEM1","SFLR","FLAT5_3","GRNROCK","LAVA"});}

// ---------------------------------------------------------------------------
// Artwork, cached in images under keys clear of the other generators'.
constexpr int steamKeyBase=-0x5E000000;
enum { V_VENT=0,V_VENTS=3,V_CEIL=3,V_CEILS=2,V_GRATE=5,V_GRATES=2,V_PIPE=7,V_PIPES=2,V_RIFT=9,V_RIFTS=6,V_WRIFT=15,V_WRIFTS=4,V_COUNT=19 };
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
// A wall vent: a metal frame round dark slats, light catching each slat's
// top edge, a rivet in each corner, a little grime below.
Canvas makeVent(int v,uint32_t seed) {
    int w=v==2?16:v==1?24:20,h=v==2?16:12;
    Canvas c(w,h+2);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        float n=hashUnit(x,y,seed);
        bool frame=x==0||y==0||x==w-1||y==h-1;
        bool frame2=x==1||y==1||x==w-2||y==h-2;
        if(frame) c.put(x,y,n<0.5f?rgb(71,71,71):rgb(59,59,59));
        else if(frame2) c.put(x,y,(x==1||y==1)?rgb(115,115,115):rgb(47,47,47));
        else if(v==2) { // round-ish fan grille: a cross and a hub
            float dx=x-(w-1)*0.5f,dy=y-(h-1)*0.5f,r=std::hypot(dx,dy);
            if(r<1.6f) c.put(x,y,rgb(99,99,99));
            else if(std::abs(dx)<0.7f||std::abs(dy)<0.7f) c.put(x,y,rgb(83,83,83));
            else if(r>5.6f) c.put(x,y,rgb(55,55,55));
            else c.put(x,y,n<0.3f?rgb(19,19,19):rgb(11,11,11));
        }
        else if((y-2)%3==0) c.put(x,y,n<0.2f?rgb(99,99,99):rgb(131,131,131));   // slat lip
        else if((y-2)%3==1) c.put(x,y,rgb(63,63,63));
        else c.put(x,y,n<0.25f?rgb(23,23,23):rgb(11,11,11));                   // the dark behind
    }
    for(int cx:{1,w-2})for(int cy:{1,h-2})c.put(cx,cy,rgb(155,155,155));
    // Grime and old condensation stain run down from the bottom edge.
    for(int x=2;x<w-2;++x) {
        float n=hashUnit(x,77,seed);
        if(n<0.55f)c.put(x,h,n<0.2f?rgb(35,35,27):rgb(47,43,35));
        if(n<0.18f)c.put(x,h+1,rgb(43,39,31));
    }
    return c;
}
// A ceiling exhaust: a square frame round a grid of dark holes.
Canvas makeCeiling(int v,uint32_t seed) {
    int s=v==1?24:20;
    Canvas c(s,s);
    for(int y=0;y<s;++y)for(int x=0;x<s;++x) {
        float n=hashUnit(x,y,seed);
        int e=std::min({x,y,s-1-x,s-1-y});
        if(e==0) c.put(x,y,rgb(55,55,55));
        else if(e==1) c.put(x,y,n<0.5f?rgb(103,103,103):rgb(91,91,91));
        else if(e==2) c.put(x,y,rgb(39,39,39));
        else if(v==0&&((x%3)==0||(y%3)==0)) c.put(x,y,rgb(79,79,83));
        else if(v==1&&((x+y)%4==0)) c.put(x,y,rgb(79,79,83));
        else c.put(x,y,n<0.2f?rgb(23,23,23):rgb(7,7,7));
    }
    // Soot streaks round it.
    for(int k=0;k<6;++k){int x=int(hashUnit(k,1,seed)*s),y=hashUnit(k,2,seed)<0.5f?0:s-1;c.put(x,y,rgb(31,31,27));}
    return c;
}
// A floor grate: a heavy frame and bars over the dark.
Canvas makeGrate(int v,uint32_t seed) {
    int w=v==1?32:28,h=v==1?14:18;
    Canvas c(w,h);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        float n=hashUnit(x,y,seed);
        int e=std::min({x,y,w-1-x,h-1-y});
        if(e==0) c.put(x,y,n<0.4f?rgb(51,47,43):rgb(63,59,51));
        else if(e==1) c.put(x,y,rgb(95,91,83));
        else if(x%3==0) c.put(x,y,n<0.15f?rgb(83,63,43):rgb(107,103,95));   // bars, a little rust
        else if(x%3==1) c.put(x,y,rgb(59,55,51));
        else c.put(x,y,n<0.2f?rgb(19,19,15):rgb(7,7,7));
    }
    return c;
}
// A pipe run along a wall: highlight on top, shadow below, a flanged joint
// in the middle where it leaks (rust and a wet streak under it).
Canvas makePipe(int v,uint32_t seed) {
    int w=v==1?96:64,h=10;
    Canvas c(w,h+6);
    int joint=w/2;
    for(int x=0;x<w;++x) {
        bool flange=std::abs(x-joint)<=2||(v==1&&(x==8||x==w-9));
        int top=flange?0:2,bottom=flange?h-1:h-3;
        for(int y=top;y<=bottom;++y) {
            float n=hashUnit(x,y,seed);
            byte col;
            if(y==top) col=rgb(147,143,131);
            else if(y==top+1) col=rgb(115,111,99);
            else if(y==bottom) col=rgb(31,31,27);
            else if(y==bottom-1) col=rgb(55,51,43);
            else col=n<0.08f?rgb(103,71,39):rgb(83,79,71);
            if(flange&&(y==top+1||y==bottom-1)&&std::abs(x-joint)==2)col=rgb(167,163,151); // bolts
            if(std::abs(x-joint)<=4&&n<0.35f&&y>top+1)col=rgb(107,67,35);                   // rust at the leak
            c.put(x,y,col);
        }
        if(x%16==4)c.put(x,h-1,rgb(27,27,23)); // a bracket under it
    }
    for(int y=h;y<h+6;++y)for(int x=joint-1;x<=joint+1;++x)if(hashUnit(x,y,seed^9u)<0.6f-0.08f*(y-h))c.put(x,y,rgb(43,47,47));
    return c;
}
// A rift: a jagged crack along u, glowing core (yellow to orange), red
// rim glowing less, then charred, cracked stone round it; a branch or two.
struct Crack { std::vector<std::array<float,3>> pts; }; // x, y, half width
Canvas makeRift(int v,uint32_t seed,bool wall) {
    int w=wall?22:(v%3==0?96:v%3==1?76:60),h=wall?(v%2?60:46):(v%3==0?30:26);
    Canvas c(w,h);
    std::vector<Crack> cracks;
    // The main crack; on walls it starts wide at the floor (bottom) and
    // runs up, narrowing.
    Crack main;
    int steps=wall?h:w;
    float pos=wall?w*0.5f:h*0.5f,drift=0;
    float widest=wall?3.2f:2.8f+1.2f*hashUnit(v,3,seed);
    for(int s=0;s<steps;++s) {
        float t=s/(float)(steps-1);
        drift+=(hashUnit(s,v,seed^0x11u)-0.5f)*1.3f;drift*=0.8f;
        pos+=drift;
        pos=std::clamp(pos,(wall?w:h)*0.3f,(wall?w:h)*0.7f);
        float width=wall?widest*(1.0f-0.85f*t):widest*std::sin(doomPi*std::clamp(t*1.08f-0.04f,0.0f,1.0f));
        width*=0.75f+0.5f*hashUnit(s,v,seed^0x12u);
        if(wall)main.pts.push_back({pos,(float)(h-1-s),std::max(0.0f,width)});
        else main.pts.push_back({(float)s,pos,std::max(0.0f,width)});
    }
    cracks.push_back(main);
    int branches=2+int(hashUnit(v,4,seed)*2.5f);
    for(int b=0;b<branches;++b) {
        Crack br;
        size_t from=size_t((0.25f+0.5f*hashUnit(b,5,seed))*(main.pts.size()-1));
        float x=main.pts[from][0],y=main.pts[from][1];
        float a=wall?(hashUnit(b,6,seed)<0.5f?2.2f:0.9f)+(hashUnit(b,7,seed)-0.5f)*0.6f:(hashUnit(b,6,seed)<0.5f?1:-1)*(0.7f+0.6f*hashUnit(b,7,seed));
        float dx=wall?std::cos(a):std::cos(a*0.8f),dy=wall?-std::abs(std::sin(a)):std::sin(a);
        int len=6+int(hashUnit(b,8,seed)*(wall?10:16));
        float bw=main.pts[from][2]*0.6f;
        for(int s=0;s<len;++s) {
            br.pts.push_back({x,y,bw*(1-s/(float)len)});
            x+=dx;y+=dy+(hashUnit(s,b,seed^0x13u)-0.5f)*0.6f;
        }
        cracks.push_back(br);
    }
    // Distance and glow per texel.
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        float best=1e9f,width=0;
        for(const Crack &k:cracks)for(const auto &p:k.pts) {
            float d=std::hypot(x+0.5f-p[0],y+0.5f-p[1])-p[2];
            if(d<best){best=d;width=p[2];}
        }
        float n=hashUnit(x,y,seed^0x21u),noise=valueNoise((float)x,(float)y,3,seed^0x22u);
        float d=best+(noise-0.5f)*0.9f;
        if(d<-0.9f&&width>0.9f) c.put(x,y,n<0.4f?rgb(255,231,107):rgb(255,191,63),255);   // white-hot core
        else if(d<-0.2f) c.put(x,y,n<0.5f?rgb(255,147,31):rgb(239,111,15),230);             // orange
        else if(d<0.5f) c.put(x,y,n<0.5f?rgb(199,47,7):rgb(167,27,0),150);                  // red rim
        else if(d<1.3f) c.put(x,y,n<0.4f?rgb(91,15,0):rgb(55,15,7),n<0.3f?60:0);            // embers in the charred lip
        else if(d<2.6f+1.4f*noise) {if(n<0.85f)c.put(x,y,n<0.4f?rgb(19,15,11):rgb(31,23,19));} // charred stone
        else if(d<4.5f&&n<0.25f) c.put(x,y,n<0.1f?rgb(27,23,19):rgb(39,31,27));              // soot specks
    }
    return c;
}
std::array<int,3> debugColor(int variant) {
    if(variant<V_CEIL)return {0,255,255};
    if(variant<V_GRATE)return {0,90,255};
    if(variant<V_PIPE)return {0,255,90};
    if(variant<V_RIFT)return {255,255,0};
    return {255,0,200};
}
Image &steamImage(int variant,bool debug) {
    int key=steamKeyBase+variant+(debug?256:0);
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)variant*0x9e3779b9u+0x57ea4b1du);
    Canvas c=variant<V_CEIL?makeVent(variant-V_VENT,seed):variant<V_GRATE?makeCeiling(variant-V_CEIL,seed):variant<V_PIPE?makeGrate(variant-V_GRATE,seed):
             variant<V_RIFT?makePipe(variant-V_PIPE,seed):variant<V_WRIFT?makeRift(variant-V_RIFT,seed,false):makeRift(variant-V_WRIFT,seed,true);
    if(debug) {
        auto loud=debugColor(variant);byte index=paletteIndex(loud[0],loud[1],loud[2]);
        for(size_t i=0;i+1<c.px.size();i+=2)if(c.px[i+1]&&!c.mask[i/2])c.px[i]=index;
    }
    bool glowing=std::any_of(c.mask.begin(),c.mask.end(),[](byte m){return m!=0;});
    return images.emplace(key,upload(c.w,c.h,c.px.data(),0,0,glowing?c.mask.data():nullptr)).first->second;
}

// ---------------------------------------------------------------------------
// This level's sources.
enum Kind { K_VENT,K_WISP,K_CEILING,K_GRATE,K_JET,K_RIFT,K_WALLRIFT };
const char *kindName(int k) {
    static const char *names[]={"wall vent","wall wisp","ceiling exhaust","floor grate","pipe leak","floor rift","wall rift"};
    return names[k];
}
struct Source {
    int kind=0,sector=0;float x=0,y=0,z=0;  // the emitting point
    float dx=0,dy=0,dz=1;                    // outward direction
    float along[2]={0,0};float spread=0;     // rifts: the crack's direction and half length
    uint32_t seed=0;bool toxic=false,drip=false;
    float period=5,burst=1.2f;               // periodic puffing
};
struct Decal {
    int variant=0,sector=0;bool ceiling=false,wall=false,hidden=false,glow=false;
    float x=0,y=0,z=0,reach=0,nx=0,ny=0;size_t first=0,count=0;uint32_t seed=0;
    std::array<std::array<float,3>,2> checks{};
};
std::vector<Source> sources;
std::vector<Decal> decals;
std::vector<Vertex> staticVertices;
std::vector<int> leafSector;
unsigned builtLevel=~0u;int builtKey=-1;unsigned hiddenRevision=~0u;
int countVents=0,countWisps=0,countCeilings=0,countGrates=0,countGrateFlats=0,countJets=0,countDrips=0,countRifts=0,countWallRifts=0;

int settingsKey() {
    if(!settings.steam&&!settings.hellRifts)return 0;
    return 1+(settings.steam?1:0)+(settings.hellRifts?2:0)+4*(int)std::lround(std::clamp(settings.steamAmount,0.0f,2.0f)*50)
           +1024*(int)std::lround(std::clamp(settings.hellRiftsAmount,0.0f,2.0f)*50);
}
// A rotated rectangle on a sector's floor or ceiling clipped to the floor
// polygons of its sector and still neighbours at the same height (acid.cpp).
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
// An image on a wall side (one-sided, section 0): centred at along / zc,
// u across the wall, v down. transpose: the image's u runs up the wall.
bool wallDecal(Decal &decal,int line,int side,float along,float zc,const Image &image,bool flip,bool transpose=false) {
    WallSpan span;if(!wallSpan(lines[line],side,0,span))return false;
    float ex=span.b.x-span.a.x,ey=span.b.y-span.a.y,len=std::hypot(ex,ey);
    if(len<1)return false;
    float iw=transpose?(float)image.height:(float)image.width,ih=transpose?(float)image.width:(float)image.height;
    float hu=iw*0.5f,hz=ih*0.5f;
    float u0=along-hu,u1=along+hu,z0=zc-hz,z1=zc+hz;
    if(u0<0.5f||u1>len-0.5f||z0<span.bottom-0.01f||z1>span.top)return false;
    float tx=ex/len,ty=ey/len;
    const sector_t *front=sides[lines[line].sidenum[side]].sector;
    decal.first=staticVertices.size();
    auto vertex=[&](float u,float z) {
        float s=(u-u0)/(2*hu),t=(z1-z)/(2*hz);
        if(flip)s=1-s;
        Vertex v{};v.x=span.a.x+tx*u;v.y=span.a.y+ty*u;v.z=z;
        if(transpose){v.u=(1-t)*image.width;v.v=s*image.height;}  // image u up the wall (its x = height), v across
        else{v.u=s*image.width;v.v=t*image.height;}
        v.mode=MODE_BLOOD|sectorMode(front);
        bakeWallCoordinates(lines[line],side,u,v);
        return v;
    };
    Vertex a=vertex(u0,z1),b=vertex(u1,z1),c=vertex(u1,z0),d=vertex(u0,z0);
    for(const Vertex &v:{a,b,c,a,c,d})staticVertices.push_back(v);
    decal.count=6;decal.wall=true;decal.sector=int(front-sectors);
    decal.x=span.a.x+tx*along;decal.y=span.a.y+ty*along;decal.z=zc;decal.reach=std::max(hu,hz);
    decal.nx=ty;decal.ny=-tx;
    decal.checks={std::array<float,3>{decal.x-decal.nx,decal.y-decal.ny,zc},std::array<float,3>{decal.x+decal.nx*2,decal.y+decal.ny*2,zc}};
    return true;
}

void build() {
    sources.clear();decals.clear();staticVertices.clear();
    countVents=countWisps=countCeilings=countGrates=countGrateFlats=countJets=countDrips=countRifts=countWallRifts=0;
    leafSector.assign(floors.size(),-1);
    for(int s=0;s<numsectors;++s)for(int leaf:sectorFloors[s])if(leaf>=0&&leaf<(int)leafSector.size())leafSector[leaf]=s;
    hiddenRevision=~0u;
    if(settingsKey()==0||numsectors<=0)return;
    float steamScale=settings.steam?std::clamp(settings.steamAmount,0.0f,2.0f):0;
    float riftScale=settings.hellRifts?std::clamp(settings.hellRiftsAmount,0.0f,2.0f):0;
    int lump=mapLump();
    uint32_t seed=mapHash(lump)^0x57ea4u;
    // Caps follow the map's size: a small map gets fewer sources.
    float size=std::clamp(numlines/900.0f,0.45f,1.4f);
    steamScale*=size;riftScale*=size;
    auto things=mapThings(lump);
    struct Clear { float x,y,radius; };
    std::vector<Clear> clear;
    for(const MapThing &t:things) {
        float radius=0;
        if(t.type==5||t.type==6||t.type==13||t.type==38||t.type==39||t.type==40)radius=128;                     // keys
        else if((t.type>=2001&&t.type<=2026)||(t.type>=2045&&t.type<=2049)||t.type==8||t.type==17||t.type==83)radius=64; // pickups
        else if((t.type>=1&&t.type<=4)||t.type==11||t.type==14)radius=40;                                         // starts, teleport exits
        else if(t.type==2035)radius=40;                                                                            // barrels (a hazard)
        if(radius>0)clear.push_back({(float)t.x,(float)t.y,radius});
    }
    auto clearOf=[&](float x,float y,float share) {
        for(const Clear &c:clear)if(std::hypot(c.x-x,c.y-y)<c.radius*share)return false;
        return true;
    };
    // Sectors that may move (as acid.cpp tells them).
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
    std::vector<std::string> floorNames(numsectors),ceilNames(numsectors);
    for(int s=0;s<numsectors;++s){floorNames[s]=flatName(sectors[s].floorpic);ceilNames[s]=flatName(sectors[s].ceilingpic);}
    auto liquid=[&](int s){return ((size_t)s<sectorMist.size()&&sectorMist[s].liquid)||Game_DamagingFloor(sectors[s].special)||sectors[s].floorpic==skyflatnum||
                                  nukageFlat(floorNames[s])||lavaFlat(floorNames[s]);};
    auto sky=[&](int s){return sectors[s].ceilingpic==skyflatnum;};
    auto floorAccepts=[&](int s,float z){return !moving[s]&&!liquid(s)&&std::abs(floorZ(&sectors[s])-z)<0.5f;};
    auto ceilingAccepts=[&](int s,float z){return !moving[s]&&!sky(s)&&std::abs(ceilZ(&sectors[s])-z)<0.5f;};
    // Per sector: how tech it is (share of wall length with tech kinds,
    // tech floors and ceilings counting too), its corruption, hell stone
    // share, nukage and lava beside it.
    std::vector<float> techLen(numsectors,0),hellLen(numsectors,0),wallLen(numsectors,0);
    std::vector<char> nearNukage(numsectors,0),nearLava(numsectors,0);
    struct Wall { Point a,b;int line,side,sector;bool solid; };
    std::vector<Wall> walls;std::vector<std::pair<Point,Point>> guarded;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        Point a={units(line.v1->x),units(line.v1->y)},b={units(line.v2->x),units(line.v2->y)};
        float len=std::hypot(b.x-a.x,b.y-a.y);
        const sector_t *front=line.frontsector,*back=line.backsector;
        bool guard=line.special!=0||(front&&moving[front-sectors])||(back&&moving[back-sectors]);
        if(guard)guarded.push_back({a,b});
        for(int side=0;side<2;++side) {
            if(line.sidenum[side]<0)continue;
            const side_t &sd=sides[line.sidenum[side]];
            int s=int(sd.sector-sectors);
            const sector_t *other=side?front:back;
            WallKind k=wallKind(other?(sd.bottomtexture>0?sd.bottomtexture:sd.toptexture):sd.midtexture);
            if(!other||sd.bottomtexture>0||sd.toptexture>0) {
                wallLen[s]+=len;
                if(k==W_TECH||k==W_COMPUTER||k==W_GRATE||k==W_PIPE||k==W_METAL)techLen[s]+=len*(k==W_METAL?0.5f:1.0f);
                if(k==W_HELL)hellLen[s]+=len;
            }
            if(other) {
                int o=int(other-sectors);
                if(nukageFlat(floorNames[o]))nearNukage[s]=1;
                if(lavaFlat(floorNames[o]))nearLava[s]=1;
            }
            if(!other)walls.push_back({side?b:a,side?a:b,i,side,s,true});
            else if(floorZ(other)>floorZ(&sectors[s])+24||ceilZ(other)<=floorZ(&sectors[s])+24)walls.push_back({side?b:a,side?a:b,i,side,s,false});
        }
    }
    std::vector<float> tech(numsectors,0),corrupt(numsectors,0);
    for(int s=0;s<numsectors;++s) {
        float t=wallLen[s]>0?techLen[s]/wallLen[s]:0;
        if(techFlat(floorNames[s]))t+=0.2f;
        if(techFlat(ceilNames[s]))t+=0.2f;
        tech[s]=std::clamp(t,0.0f,1.0f);
        corrupt[s]=sectorCorruption(s);
    }
    auto guardDistance=[&](Point p) {
        float best=1e9f;
        for(const auto &g:guarded)best=std::min(best,segmentDistance(p,g.first,g.second));
        return best;
    };
    // The nearest wall of the sector at a point: for floor decals to keep off them.
    auto wallDistance=[&](Point p,int s) {
        float best=1e9f;
        for(int n=0;n<sectors[s].linecount;++n) {
            const line_t &l=*sectors[s].lines[n];
            best=std::min(best,segmentDistance(p,{units(l.v1->x),units(l.v1->y)},{units(l.v2->x),units(l.v2->y)}));
        }
        return best;
    };
    std::vector<Point> placed;
    auto apart=[&](float x,float y,float d){for(Point p:placed)if(std::hypot(p.x-x,p.y-y)<d)return false;return true;};
    auto inSector=[&](float x,float y,int s){return sectorOf(x,y)==s;};

    // --- Tech steam -------------------------------------------------------
    if(steamScale>0) {
        auto techWeight=[&](int s){
            if(moving[s]||liquid(s))return 0.0f;
            float w=tech[s]*(1.0f-std::clamp(corrupt[s]*1.4f,0.0f,1.0f));
            if(nearNukage[s])w+=0.15f;
            return w;
        };
        // Wall candidates: one-sided tech walls, long and tall enough.
        struct Pick { uint32_t order;int wall;float score; };
        std::vector<Pick> picks;
        for(int w=0;w<(int)walls.size();++w) {
            const Wall &wall=walls[w];
            if(!wall.solid)continue;
            int s=wall.sector;
            float weight=techWeight(s);
            if(weight<0.25f||sky(s))continue;
            const side_t &sd=sides[lines[wall.line].sidenum[wall.side]];
            WallKind k=wallKind(sd.midtexture);
            if(k==W_AVOID||k==W_COMPUTER||lines[wall.line].special)continue;
            float len=std::hypot(wall.b.x-wall.a.x,wall.b.y-wall.a.y);
            if(len<40||ceilZ(&sectors[s])-floorZ(&sectors[s])<64)continue;
            uint32_t h=hash32(seed^(uint32_t)w*0x9e3779b1u^0x1234u);
            float score=weight*(0.4f+unit(h,1))*(k==W_PIPE?1.6f:k==W_GRATE?1.4f:1.0f);
            picks.push_back({h,w,score});
        }
        std::sort(picks.begin(),picks.end(),[](const Pick &a,const Pick &b){return a.score>b.score||(a.score==b.score&&a.order<b.order);});
        int ventCap=(int)std::lround(10*steamScale),jetCap=(int)std::lround(6*steamScale),dripCap=(int)std::lround(5*steamScale);
        for(const Pick &p:picks) {
            if(countVents+countWisps>=ventCap&&countJets>=jetCap)break;
            const Wall &wall=walls[p.wall];int s=wall.sector;
            const side_t &sd=sides[lines[wall.line].sidenum[wall.side]];
            WallKind k=wallKind(sd.midtexture);
            float ex=wall.b.x-wall.a.x,ey=wall.b.y-wall.a.y,len=std::hypot(ex,ey),tx=ex/len,ty=ey/len,nx=ty,ny=-tx;
            float floor=floorZ(&sectors[s]),ceil=ceilZ(&sectors[s]);
            bool jet=countJets<jetCap&&(k==W_PIPE||unit(p.order,2)<0.38f)&&ceil-floor>=72;
            if(!jet&&countVents+countWisps>=ventCap)continue;
            float along=len*(0.25f+0.5f*unit(p.order,3));
            Point at={wall.a.x+tx*along+nx*4,wall.a.y+ty*along+ny*4};
            if(guardDistance(at)<48||!clearOf(at.x,at.y,1)||!apart(at.x,at.y,jet?160:192)||!inSector(at.x,at.y,s))continue;
            Source src;src.sector=s;src.seed=p.order;src.toxic=nearNukage[s]!=0;
            if(jet) {
                float z=ceil-7;
                if(k!=W_PIPE) {
                    int variant=V_PIPE+int(p.order%V_PIPES);
                    const Image &image=steamImage(variant,false);
                    Decal d;d.variant=variant;d.seed=p.order;
                    if(!wallDecal(d,wall.line,wall.side,along,ceil-4-image.height*0.5f,image,false))continue;
                    decals.push_back(d);
                    z=ceil-9; // the joint, at the pipe's middle (its 10 rows from 4 under the ceiling)
                }
                float side=unit(p.order,4)<0.5f?-1.0f:1.0f;
                // Down and along the wall from the joint: a slanting jet reads from every side.
                float dx=nx*0.35f+tx*side*0.7f,dy=ny*0.35f+ty*side*0.7f,dz=-0.62f,l=std::sqrt(dx*dx+dy*dy+dz*dz);
                src.kind=K_JET;src.x=wall.a.x+tx*along+nx*1.5f;src.y=wall.a.y+ty*along+ny*1.5f;src.z=z;
                src.dx=dx/l;src.dy=dy/l;src.dz=dz/l;
                src.period=4.5f+4*unit(p.order,5);src.burst=1.6f+1.6f*unit(p.order,6);
                sources.push_back(src);placed.push_back(at);++countJets;
                continue;
            }
            // A vent: on the wall's own grille texture without a decal.
            float top=std::min(ceil-14,floor+100),bottom=floor+44;
            if(top<bottom)top=bottom;
            float zc=bottom+(top-bottom)*unit(p.order,7);
            if(k!=W_GRATE) {
                int variant=V_VENT+int(p.order%V_VENTS);
                const Image &image=steamImage(variant,false);
                Decal d;d.variant=variant;d.seed=p.order;
                if(!wallDecal(d,wall.line,wall.side,along,zc,image,unit(p.order,8)<0.5f))continue;
                decals.push_back(d);
            }
            bool wisp=unit(p.order,9)<0.3f;
            src.kind=wisp?K_WISP:K_VENT;
            src.x=wall.a.x+tx*along+nx*1.0f;src.y=wall.a.y+ty*along+ny*1.0f;src.z=zc;
            src.dx=nx;src.dy=ny;src.dz=0.05f;
            src.period=3.5f+3.5f*unit(p.order,10);src.burst=0.9f+0.9f*unit(p.order,11);
            src.drip=countDrips<dripCap&&unit(p.order,12)<0.35f;
            if(src.drip)++countDrips;
            sources.push_back(src);placed.push_back(at);
            if(wisp)++countWisps;else ++countVents;
        }
        // Ceiling exhausts and floor grate decals: points inside tech sectors
        // away from walls.
        struct SectorPick { uint32_t order;int sector;float score; };
        std::vector<SectorPick> rooms;
        for(int s=0;s<numsectors;++s) {
            float weight=techWeight(s);
            if(weight<0.3f||sectorFloors[s].empty())continue;
            uint32_t h=hash32(seed^(uint32_t)s*0x85ebca6bu^0x4321u);
            rooms.push_back({h,s,weight*(0.3f+unit(h,1))});
        }
        std::sort(rooms.begin(),rooms.end(),[](const SectorPick &a,const SectorPick &b){return a.score>b.score||(a.score==b.score&&a.order<b.order);});
        int ceilCap=(int)std::lround(6*steamScale),grateCap=(int)std::lround(4*steamScale);
        for(const SectorPick &r:rooms) {
            int s=r.sector;
            const sector_t &sector=sectors[s];
            float height=ceilZ(&sector)-floorZ(&sector);
            for(int attempt=0;attempt<3;++attempt) {
                const auto &leaves=sectorFloors[s];
                int leaf=leaves[hash32(r.order+attempt*7u)%leaves.size()];
                if(leaf<0||leaf>=(int)floors.size()||floors[leaf].size()<3)continue;
                const auto &poly=floors[leaf];
                // A hashed point inside the convex leaf: a weighted blend of its corners.
                float wsum=0,x=0,y=0;
                for(size_t n=0;n<poly.size();++n){float w=0.2f+unit(r.order,10+attempt*16+(uint32_t)n);x+=poly[n].x*w;y+=poly[n].y*w;wsum+=w;}
                x/=wsum;y/=wsum;
                bool ceiling=attempt<2&&!sky(s)&&height>=72&&height<=320&&countCeilings<ceilCap&&unit(r.order,2+attempt)<0.6f;
                bool grate=!ceiling&&countGrates<grateCap&&!grateFlat(floorNames[s])&&unit(r.order,5+attempt)<0.45f;
                if(!ceiling&&!grate)continue;
                float wd=wallDistance({x,y},s);
                if(wd<(ceiling?20:18)||(grate&&wd>96)||guardDistance({x,y})<56||!clearOf(x,y,1.1f)||!apart(x,y,ceiling?176:200)||!inSector(x,y,s))continue;
                int variant=ceiling?V_CEIL+int(r.order%V_CEILS):V_GRATE+int(r.order%V_GRATES);
                const Image &image=steamImage(variant,false);
                Decal d;d.variant=variant;d.sector=s;d.ceiling=ceiling;d.seed=r.order;
                float angle=std::round(unit(r.order,6)*4)*doomPi*0.5f; // square to the map
                flatDecal(d,x,y,image.width*0.5f,image.height*0.5f,angle,false,image,ceiling?std::function<bool(int,float)>(ceilingAccepts):std::function<bool(int,float)>(floorAccepts));
                if(!d.count)continue;
                decals.push_back(d);
                Source src;src.sector=s;src.seed=r.order;src.toxic=nearNukage[s]!=0;src.x=x;src.y=y;
                if(ceiling) {
                    src.kind=K_CEILING;src.z=ceilZ(&sector)-1;src.dx=0;src.dy=0;src.dz=-1;
                    src.period=4+4*unit(r.order,7);src.burst=1.2f+1.2f*unit(r.order,8);
                    src.drip=countDrips<dripCap&&unit(r.order,9)<0.4f;
                    if(src.drip)++countDrips;
                    ++countCeilings;
                } else {
                    src.kind=K_GRATE;src.z=floorZ(&sector)+0.5f;src.spread=std::min(image.width,image.height)*0.4f;
                    src.along[0]=std::cos(angle);src.along[1]=std::sin(angle);
                    ++countGrates;
                }
                sources.push_back(src);placed.push_back({x,y});
                break;
            }
        }
        // The map's own grate floors: up to two plumes a sector.
        int flatCap=(int)std::lround(8*steamScale);
        for(int s=0;s<numsectors&&countGrateFlats<flatCap;++s) {
            if(!grateFlat(floorNames[s])||moving[s]||sectorFloors[s].empty())continue;
            if(corrupt[s]>0.7f)continue;
            uint32_t h=hash32(seed^(uint32_t)s*0x27d4eb2fu^0x6789u);
            int plumes=0;
            for(int k=0;k<6&&plumes<2&&countGrateFlats<flatCap;++k) {
                const auto &leaves=sectorFloors[s];
                int leaf=leaves[hash32(h+k*13u)%leaves.size()];
                if(leaf<0||leaf>=(int)floors.size()||floors[leaf].size()<3)continue;
                const auto &poly=floors[leaf];
                float wsum=0,x=0,y=0;
                for(size_t n=0;n<poly.size();++n){float w=0.2f+unit(h,20+k*16+(uint32_t)n);x+=poly[n].x*w;y+=poly[n].y*w;wsum+=w;}
                x/=wsum;y/=wsum;
                if(wallDistance({x,y},s)<12||guardDistance({x,y})<40||!clearOf(x,y,0.8f)||!apart(x,y,112)||!inSector(x,y,s))continue;
                Source src;src.kind=K_GRATE;src.sector=s;src.seed=h^(uint32_t)k;src.x=x;src.y=y;src.z=floorZ(&sectors[s])+0.5f;
                src.spread=12;src.along[0]=1;src.along[1]=0;src.toxic=nearNukage[s]!=0;
                sources.push_back(src);placed.push_back({x,y});++plumes;++countGrateFlats;
            }
        }
    }

    // --- Hell rifts --------------------------------------------------------
    if(riftScale>0) {
        auto riftWeight=[&](int s){
            if(moving[s]||liquid(s)||sectorHellKind(s)!=0)return 0.0f;
            float c=corrupt[s];
            if(c<0.38f)return 0.0f;
            float w=(c-0.3f)*1.4f;
            if(wallLen[s]>0)w+=0.5f*hellLen[s]/wallLen[s];
            if(hellFlat(floorNames[s]))w+=0.3f;
            if(nearLava[s])w+=0.5f;
            return w;
        };
        struct Pick { uint32_t order;int wall;float score; };
        std::vector<Pick> picks;
        for(int w=0;w<(int)walls.size();++w) {
            const Wall &wall=walls[w];
            float weight=riftWeight(wall.sector);
            if(weight<=0)continue;
            float len=std::hypot(wall.b.x-wall.a.x,wall.b.y-wall.a.y);
            if(len<56)continue;
            if(lines[wall.line].special)continue;
            uint32_t h=hash32(seed^(uint32_t)w*0xc2b2ae35u^0x9abcu);
            picks.push_back({h,w,weight*(0.35f+unit(h,1))});
        }
        // Lava shores: two-sided lines with lava beyond.
        std::vector<Pick> shores;
        for(int i=0;i<numlines;++i) {
            const line_t &line=lines[i];
            if(!line.frontsector||!line.backsector||line.special)continue;
            for(int side=0;side<2;++side) {
                const sector_t *own=side?line.backsector:line.frontsector,*other=side?line.frontsector:line.backsector;
                int s=int(own-sectors);
                if(!lavaFlat(floorNames[other-sectors])||riftWeight(s)<=0)continue;
                uint32_t h=hash32(seed^(uint32_t)i*0x165667b1u^(uint32_t)side^0xdef0u);
                shores.push_back({h,i*2+side,riftWeight(s)*(0.6f+unit(h,1))});
            }
        }
        std::sort(picks.begin(),picks.end(),[](const Pick &a,const Pick &b){return a.score>b.score||(a.score==b.score&&a.order<b.order);});
        std::sort(shores.begin(),shores.end(),[](const Pick &a,const Pick &b){return a.score>b.score||(a.score==b.score&&a.order<b.order);});
        float episode=gamemode==commercial?1.0f:gameepisode>=3?1.0f:gameepisode==2?0.2f:0.1f;
        int floorCap=(int)std::lround(20*riftScale*episode),wallCap=(int)std::lround(10*riftScale*episode);
        auto addFloorRift=[&](Point at,float angle,int s,uint32_t h,bool shore) {
            if(guardDistance(at)<40||!clearOf(at.x,at.y,1)||!apart(at.x,at.y,shore?112:144)||!inSector(at.x,at.y,s))return false;
            int variant=V_RIFT+int(h%V_RIFTS);
            const Image &image=steamImage(variant,false);
            if(wallDistance(at,s)<image.height*0.5f+2)return false;
            Decal d;d.variant=variant;d.sector=s;d.glow=true;d.seed=h;
            flatDecal(d,at.x,at.y,image.width*0.5f,image.height*0.5f,angle,unit(h,9)<0.5f,image,floorAccepts);
            if(!d.count)return false;
            decals.push_back(d);
            Source src;src.kind=K_RIFT;src.sector=s;src.seed=h;src.x=at.x;src.y=at.y;src.z=floorZ(&sectors[s])+0.5f;
            src.along[0]=std::cos(angle);src.along[1]=std::sin(angle);src.spread=image.width*0.36f;
            sources.push_back(src);placed.push_back(at);++countRifts;
            return true;
        };
        for(const Pick &p:shores) {
            if(countRifts>=floorCap/2)break;
            const line_t &line=lines[p.wall/2];int side=p.wall%2;
            const sector_t *own=side?line.backsector:line.frontsector;int s=int(own-sectors);
            Point a={units((side?line.v2:line.v1)->x),units((side?line.v2:line.v1)->y)},b={units((side?line.v1:line.v2)->x),units((side?line.v1:line.v2)->y)};
            float ex=b.x-a.x,ey=b.y-a.y,len=std::hypot(ex,ey);
            if(len<48)continue;
            float tx=ex/len,ty=ey/len,nx=ty,ny=-tx,along=len*(0.3f+0.4f*unit(p.order,2)),off=14+10*unit(p.order,3);
            Point at={a.x+tx*along+nx*off,a.y+ty*along+ny*off};
            // Mostly running away from the lava, as if it had cracked toward it.
            float angle=std::atan2(ny,nx)+(unit(p.order,4)-0.5f)*1.2f;
            addFloorRift(at,angle,s,p.order,true);
        }
        for(const Pick &p:picks) {
            if(countRifts>=floorCap&&countWallRifts>=wallCap)break;
            const Wall &wall=walls[p.wall];int s=wall.sector;
            float ex=wall.b.x-wall.a.x,ey=wall.b.y-wall.a.y,len=std::hypot(ex,ey),tx=ex/len,ty=ey/len,nx=ty,ny=-tx;
            float t=unit(p.order,2);
            // Corners: near either end now and then.
            float along=t<0.25f?20+12*unit(p.order,3):t>0.85f?len-20-12*unit(p.order,3):len*(0.25f+0.5f*unit(p.order,3));
            bool onWall=wall.solid&&countWallRifts<wallCap&&unit(p.order,5)<0.4f;
            if(onWall) {
                Point at={wall.a.x+tx*along+nx*4,wall.a.y+ty*along+ny*4};
                if(guardDistance(at)<48||!clearOf(at.x,at.y,1)||!apart(at.x,at.y,160)||!inSector(at.x,at.y,s))continue;
                const side_t &sd=sides[lines[wall.line].sidenum[wall.side]];
                WallKind k=wallKind(sd.midtexture);
                if(k==W_AVOID||k==W_COMPUTER)continue;
                int variant=V_WRIFT+int(p.order%V_WRIFTS);
                const Image &image=steamImage(variant,false);
                float floor=floorZ(&sectors[s]);
                Decal d;d.variant=variant;d.glow=true;d.seed=p.order;
                if(!wallDecal(d,wall.line,wall.side,along,floor+image.height*0.5f,image,unit(p.order,6)<0.5f))continue;
                decals.push_back(d);
                Source src;src.kind=K_WALLRIFT;src.sector=s;src.seed=p.order;
                src.x=wall.a.x+tx*along+nx*1.5f;src.y=wall.a.y+ty*along+ny*1.5f;src.z=floor+2;
                src.dx=nx;src.dy=ny;src.dz=1;src.along[0]=tx;src.along[1]=ty;src.spread=image.width*0.3f;
                sources.push_back(src);placed.push_back(at);++countWallRifts;
                continue;
            }
            if(countRifts>=floorCap)continue;
            float off=12+18*unit(p.order,7);
            Point at={wall.a.x+tx*along+nx*off,wall.a.y+ty*along+ny*off};
            float angle=std::atan2(ty,tx)+(unit(p.order,8)-0.5f)*0.9f; // roughly along the wall
            addFloorRift(at,angle,s,p.order,false);
        }
    }

    if(M_CheckParm((char*)"-steamlog")) {
        for(const Source &src:sources) {
            // A view for -renderview: eye height, from the first of eight
            // directions with a clear line to it, aimed at it.
            float floor=floorZ(&sectors[src.sector]),dist=src.kind==K_CEILING?120:170,vx=src.x+dist,vy=src.y;
            float aimZ=src.kind==K_RIFT||src.kind==K_GRATE?src.z+12:src.kind==K_CEILING?src.z-16:src.z;
            bool onWall=src.kind==K_VENT||src.kind==K_WISP||src.kind==K_JET||src.kind==K_WALLRIFT;
            float normal=onWall?std::atan2(src.kind==K_JET?src.dy:src.dy,src.kind==K_JET?src.dx:src.dx):0;
            if(onWall&&src.kind==K_JET){float l=std::hypot(src.dx,src.dy);normal=std::atan2(src.dy/l,src.dx/l);}
            static const float turns[]={0,0.45f,-0.45f,0.9f,-0.9f,1.3f,-1.3f};
            for(int k=0;k<(onWall?7:8);++k) {
                float a=onWall?normal+turns[k]:k*doomPi/4,cx=std::cos(a),cy=std::sin(a),x=src.x+cx*dist,y=src.y+cy*dist;
                const sector_t &at=sectors[sectorOf(x,y)];
                if(liquid(int(&at-sectors)))continue;
                WallHit hit;
                float probe=std::max(floor+41,src.z);
                if(std::abs(floorZ(&at)-floor)>32||ceilZ(&at)-floorZ(&at)<56||firstSolidWall(src.x+cx*2,src.y+cy*2,std::min(probe,ceilZ(&at)-4),cx,cy,0,dist,hit)||
                   firstSolidWall(src.x+cx*2,src.y+cy*2,floor+41,cx,cy,0,dist,hit))continue;
                vx=x;vy=y;break;
            }
            float eye=floorZ(&sectors[sectorOf(vx,vy)])+41;
            float angle=std::atan2(src.y-vy,src.x-vx)*180/doomPi,pitch=std::atan2(aimZ-eye,std::hypot(src.x-vx,src.y-vy))*180/doomPi;
            fprintf(stderr,"3D steam: %s sector %d corruption %.2f at %.0f %.0f %.0f view %.0f %.0f %.0f %.0f\n",
                    kindName(src.kind),src.sector,corrupt[src.sector],src.x,src.y,src.z,vx,vy,angle,pitch);
        }
    }
    fprintf(stderr,"3D steam: map hash %08x, vents %d, wisps %d, ceiling exhausts %d, floor grates %d (+%d on grate floors), pipe leaks %d, drips %d, rifts %d floor / %d wall.\n",
            seed,countVents,countWisps,countCeilings,countGrates,countGrateFlats,countJets,countDrips,countRifts,countWallRifts);
}

// Solid maps: a decal (and its source) goes once a crater reaches it.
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

// A rift's flicker: a slow breathing and a stepped hash flicker every 3 tics.
float riftFlicker(uint32_t seed) {
    float t=gameSeconds();
    uint32_t h=hash32(seed^(uint32_t)(leveltime/3)*40503u);
    return 0.78f+0.12f*std::sin(t*(1.3f+unit(seed,40))+unit(seed,41)*6.283f)+0.1f*((h&3)/3.0f);
}

// ---------------------------------------------------------------------------
// Puffs.
int puffBudget=0,emberBudget=0;
// The palette snap of images.cpp's paletteColor with the palette looked up
// once a frame (W_CacheLumpName by name is a search through every lump).
const byte *framePalette=nullptr;
std::vector<int16_t> snapCells;
std::array<float,3> snap(const std::array<float,3> &color) {
    if(!framePalette)return paletteColor(color);
    if(snapCells.empty())snapCells.assign(32*32*32,-1);
    int cell[3];for(int c=0;c<3;++c)cell[c]=std::clamp((int)std::lround(color[c]*31),0,31);
    int16_t &index=snapCells[(cell[0]*32+cell[1])*32+cell[2]];
    if(index<0) {
        int best=1<<30;
        for(int i=0;i<256;++i) {
            int d=0;for(int c=0;c<3;++c){int e=framePalette[i*3+c]-cell[c]*255/31;d+=e*e;}
            if(d<best){best=d;index=(int16_t)i;}
        }
    }
    return {framePalette[index*3]/255.0f,framePalette[index*3+1]/255.0f,framePalette[index*3+2]/255.0f};
}
// A chunky puff: a wide and a tall bar crossing (a rounded pixel blob with
// a denser middle), bigger ones with a lump off-centre.
void puff(const Uniforms &camera,float x,float y,float z,float size,const std::array<float,3> &color,float alpha,uint32_t h) {
    if(alpha<0.015f||puffBudget<=0)return;
    --puffBudget;
    // Lit by the flashlight and put in the palette once for all its blocks.
    std::array<float,3> shade=color;
    if(flashlightOn&&flashes.count&&flashes.lights[0].direction[3]>0&&camera.effects[2]==0) {
        const Flash &beam=flashes.lights[0];
        float amount=flashAt(x,y,z,beam);
        if(amount>0)for(int c=0;c<3;++c)shade[c]=std::min(1.0f,shade[c]+0.7f*amount*beam.color[c]);
    }
    shade=snap(shade);
    pixelBlock(particleVertices,camera,x,y,z,size,0.62f,shade,false,nullptr,false,nullptr,alpha);
    pixelBlock(particleVertices,camera,x,y,z,size*0.62f,1/0.62f,shade,false,nullptr,false,nullptr,alpha*0.8f);
    if(size>6) {
        float o=size*0.35f,side=(h&1)?1.0f:-1.0f;
        pixelBlock(particleVertices,camera,x+camera.right[0]*o*side,y+camera.right[1]*o*side,z+size*0.2f,size*0.55f,1,shade,false,nullptr,false,nullptr,alpha*0.7f);
    }
}
// Whether a point is in open air of the map (in some sector, between its
// floor and ceiling); top: that sector's ceiling.
bool openAir(float x,float y,float z,float &top) {
    int cx=(int)std::floor((x-mapOrigin[0])/mapCell),cy=(int)std::floor((y-mapOrigin[1])/mapCell);
    if(cx<0||cy<0||cx>=mapWidth||cy>=mapHeight)return false;
    int at=seamCells[(size_t)cy*mapWidth+cx].own;
    if(at==noSector)return false;
    top=ceilZ(&sectors[at]);
    return z>floorZ(&sectors[at])+0.5f&&z<top+2;
}
// life: seconds a puff lasts; every: seconds between puffs leaving.
struct Motion { float life,speed,tau,buoy,s0,s1,alpha,sway,every; };
Motion motionOf(int kind) {
    switch(kind) {
    case K_VENT:     return {2.0f,46,0.45f,14,3.0f,14,0.5f,4,0.09f};
    case K_WISP:     return {2.8f,12,0.6f,11,2.5f,9,0.3f,3,0.2f};
    case K_CEILING:  return {2.6f,40,0.35f,18,3.5f,14,0.45f,4,0.11f};
    case K_GRATE:    return {2.8f,10,1.0f,10,3.0f,11,0.32f,4,0.2f};
    case K_JET:      return {0.8f,150,0.25f,10,1.2f,6.5f,0.4f,1.5f,0.035f};
    case K_RIFT:     return {3.0f,12,1.0f,10,3.0f,12,0.38f,4,0.2f};
    default:         return {2.8f,14,0.8f,10,3.0f,10,0.38f,3,0.25f}; // K_WALLRIFT
    }
}
void drawSource(const Source &src,const Uniforms &camera,float distance,bool debug) {
    float now=gameSeconds();
    Motion m=motionOf(src.kind);
    bool rift=src.kind==K_RIFT||src.kind==K_WALLRIFT;
    const sector_t &sector=sectors[src.sector];
    float light=std::max(lighting(&sector),rift?0.45f:0.22f);
    // Fading and thinning with distance; LOD drops every other puff far away.
    float far=std::clamp((1400-distance)/500,0.0f,1.0f);
    int step=distance>750?2:1;
    float amount=rift?std::clamp(settings.hellRiftsAmount,0.0f,2.0f):std::clamp(settings.steamAmount,0.0f,2.0f);
    float density=std::clamp(0.6f+0.4f*amount,0.6f,1.2f);
    std::array<float,3> steam={0.78f,0.80f,0.84f};
    if(src.toxic)steam={0.60f,0.80f,0.48f};
    if(debug)steam=rift?std::array<float,3>{1,0.1f,0.8f}:std::array<float,3>{0.1f,1,1};
    float flick=rift?riftFlicker(src.seed):1;
    // A stream of puffs, one every m.every seconds (each a little early or
    // late), drawn while alive; periodic sources only let out those whose
    // time falls in a burst of their cycle.
    bool periodic=src.kind==K_VENT||src.kind==K_CEILING||src.kind==K_JET;
    float lifeMax=m.life*1.2f,shift=unit(src.seed,30)*src.period;
    int first=(int)std::floor((now-lifeMax)/m.every),last=(int)std::floor(now/m.every);
    for(int n=first;n<=last;++n) {
        if(step>1&&(n&1))continue;
        uint32_t own=hash32(src.seed^(uint32_t)n*2654435761u);
        float born=(n+0.8f*unit(own,0))*m.every;
        float life=m.life*(0.8f+0.4f*unit(own,1));
        float age=now-born;
        if(age<0||age>=life)continue;
        float t=age/life;
        if(periodic) {
            float phase=born+shift,within=phase-std::floor(phase/src.period)*src.period;
            if(within>src.burst)continue;
            if(src.kind==K_JET&&unit(own,9)<0.15f)continue; // sputtering
        }
        float jx=0,jy=0,jz=0; // where along the source it leaves
        if(src.kind==K_GRATE||src.kind==K_RIFT) {
            float a=(unit(own,2)-0.5f)*2*src.spread,b=(unit(own,3)-0.5f)*(src.kind==K_GRATE?src.spread*0.8f:2.0f);
            jx=src.along[0]*a-src.along[1]*b;jy=src.along[1]*a+src.along[0]*b;
        } else if(src.kind==K_WALLRIFT) {
            float a=(unit(own,2)-0.5f)*2*src.spread;jx=src.along[0]*a;jy=src.along[1]*a;jz=unit(own,3)*10;
        } else if(src.kind==K_VENT||src.kind==K_WISP) {
            float a=(unit(own,2)-0.5f)*8;jx=src.dy*a;jy=-src.dx*a;jz=(unit(own,3)-0.5f)*4;
        } else if(src.kind==K_CEILING) {
            float a=(unit(own,2)-0.5f)*10,b=(unit(own,3)-0.5f)*10;jx=a;jy=b;
        }
        float speed=m.speed*(0.75f+0.5f*unit(own,4));
        float out=speed*m.tau*(1-std::exp(-age/m.tau));
        float rise=0.5f*m.buoy*age*age*(0.7f+0.6f*unit(own,5));
        if(src.kind==K_JET)rise=std::max(0.0f,age-0.25f)*m.buoy*age;
        float phase=unit(own,6)*6.283f,sway=m.sway*t*(1+age);
        float sx=std::sin(age*2.1f+phase)*sway,sy=std::cos(age*1.7f+phase)*sway;
        float x=src.x+jx+src.dx*out+sx,y=src.y+jy+src.dy*out+sy,z=src.z+jz+src.dz*out+rise;
        if(src.kind==K_CEILING) {
            // Out of the fan downward, then curling back up and spreading under the ceiling.
            float spread=10*t*(0.6f+0.8f*unit(own,7));
            x+=std::cos(phase)*spread;y+=std::sin(phase)*spread;
        }
        float size=m.s0+(m.s1-m.s0)*std::sqrt(t);
        size*=0.8f+0.4f*unit(own,8);
        float top=0;
        if(!openAir(x,y,z,top))continue;
        if(z>top-size*0.4f)z=top-size*0.4f; // it spreads under the ceiling
        float alpha=m.alpha*density*far*std::min(1.0f,t/0.08f)*(1-t*t)*(1-0.5f*t);
        // Keep it off the eye: puffs right in front fade.
        float dx=x-camera.eye[0],dy=y-camera.eye[1],dz=z-camera.eye[2],near=std::sqrt(dx*dx+dy*dy+dz*dz);
        alpha*=std::clamp((near-20)/40,0.0f,1.0f);
        std::array<float,3> color;
        if(rift&&!debug) {
            // Lit from below by the glow while low and young, then grey smoke.
            float hot=std::clamp(1-t*2.2f,0.0f,1.0f)*flick;
            const float ember[3]={1.0f,0.48f,0.16f},smoke[3]={0.42f,0.38f,0.36f};
            for(int c=0;c<3;++c)color[c]=std::min(1.0f,smoke[c]*light+(ember[c]-smoke[c]*light)*hot);
        } else {
            float lit=debug?1:light*0.9f+0.12f;
            for(int c=0;c<3;++c)color[c]=std::min(1.0f,steam[c]*lit);
        }
        puff(camera,x,y,z,size,color,alpha,own);
    }
    // A hissing jet: a thin bright core straight out of the joint while it blows.
    if(src.kind==K_JET&&distance<600) {
        float phase=now+shift,within=phase-std::floor(phase/src.period)*src.period;
        if(within<src.burst&&puffBudget>0) {
            float lit=debug?1:light*0.9f+0.2f;
            std::array<float,3> core=snap({std::min(1.0f,steam[0]*lit*1.1f),std::min(1.0f,steam[1]*lit*1.1f),std::min(1.0f,steam[2]*lit*1.1f)});
            uint32_t tic=hash32(src.seed^(uint32_t)leveltime);
            for(int k=0;k<5;++k) {
                float d=2+3.2f*k+(tic>>(k*3)&3)*0.6f;
                pixelBlock(particleVertices,camera,src.x+src.dx*d,src.y+src.dy*d,src.z+src.dz*d,0.9f+0.25f*k,1,core,false,nullptr,false,nullptr,0.5f-0.07f*k);
            }
        }
    }
    // Rifts: a spark now and then.
    if(rift&&distance<900) {
        for(int n=0;n<2;++n) {
            float life=1.4f+0.8f*hashUnit(n,50,src.seed),clock=now+life*hashUnit(n,51,src.seed);
            int cycle=(int)std::floor(clock/life);
            float age=clock-cycle*life,t=age/life;
            uint32_t own=src.seed^(uint32_t)cycle*0x85ebca6bu^(uint32_t)n;
            if(unit(own,1)>0.55f||emberBudget<=0)continue;
            float a=(unit(own,2)-0.5f)*2*std::max(4.0f,src.spread);
            float x=src.x+src.along[0]*a+std::sin(age*3+n)*2,y=src.y+src.along[1]*a+std::cos(age*2.6f+n)*2;
            float z=src.z+1+(22+10*unit(own,3))*age-5*age*age;
            if(src.kind==K_WALLRIFT){x+=src.dx*age*6;y+=src.dy*age*6;}
            float top=0;if(!openAir(x,y,z,top)||z>top-1)continue;
            --emberBudget;
            std::array<float,3> col={1.0f,0.75f-0.5f*t,0.25f-0.2f*t};
            pixelBlock(particleVertices,camera,x,y,z,0.6f,1,snap(col),false,nullptr,false);
        }
    }
    // Condensation dripping from a vent or exhaust.
    if(src.drip&&distance<700) {
        float floor=floorZ(&sector);
        float topZ=src.kind==K_CEILING?src.z-0.5f:src.z-7;
        float x=src.x+(src.kind==K_CEILING?(unit(src.seed,60)-0.5f)*8:src.dx*1.5f),y=src.y+(src.kind==K_CEILING?(unit(src.seed,61)-0.5f)*8:src.dy*1.5f);
        float fall=std::sqrt(2*std::max(0.0f,topZ-floor)/800);
        float period=2.2f+2.0f*unit(src.seed,62)+fall,clock=now+unit(src.seed,63)*period,age=clock-std::floor(clock/period)*period;
        float hang=period-fall-0.2f;
        std::array<float,3> water={std::min(1.0f,0.5f*light+0.12f),std::min(1.0f,0.58f*light+0.14f),std::min(1.0f,0.68f*light+0.16f)};
        static const std::array<float,3> albedo={0.6f,0.7f,0.8f};
        if(age<hang){if(age>hang*0.5f)pixelBlock(particleVertices,camera,x,y,topZ-0.5f,0.55f,age>hang*0.85f?2.0f:1.0f,water,false,&albedo,true,nullptr,0.7f);}
        else if(age<hang+fall) {
            float tt=age-hang,z=topZ-400*tt*tt,length=std::clamp(tt*800*0.012f,1.0f,4.0f);
            pixelBlock(particleVertices,camera,x,y,z+length*0.5f,0.55f,length/0.55f,water,false,&albedo,true,nullptr,0.7f);
        } else {
            int tic=(int)((age-hang-fall)*TICRATE);
            if(tic<=2)for(int k=0;k<3;++k) {
                float a=(k+0.3f)*2*doomPi/3,o=1.0f+1.2f*tic;
                pixelBlock(particleVertices,camera,x+std::cos(a)*o,y+std::sin(a)*o,floor+(tic==1?1.0f:0.4f),0.5f,1,water,true,&albedo,true,nullptr,0.6f);
            }
        }
    }
}
// Heat shimmer over a near rift: a small box like the flames' (atmosphere.cpp).
void riftHeat(const Source &src,const Uniforms &camera,float distance) {
    if(!settings.heatHaze||distance>1200)return;
    float fade=std::clamp((1200-distance)/400,0.0f,1.0f);
    auto vertex=[&](float x,float y,float z,float heat){return Vertex{x,y,z,0,0,heat*fade,0};};
    float h=std::max(8.0f,src.spread*0.8f),z0=src.z,z1=src.z+30;
    float cx=src.x,cy=src.y;
    if(src.kind==K_WALLRIFT){cx+=src.dx*8;cy+=src.dy*8;h=10;}
    Point c[4]={{cx-h,cy-h},{cx+h,cy-h},{cx+h,cy+h},{cx-h,cy+h}};
    for(int n=0;n<4;++n) {
        Point a=c[n],b=c[(n+1)%4];
        quad(heatVertices,vertex(a.x,a.y,z0,0.7f),vertex(b.x,b.y,z0,0.7f),vertex(b.x,b.y,z1,0),vertex(a.x,a.y,z1,0));
    }
}
} // namespace

static void buildSteamFrame(const Uniforms &camera);
// -steamprofile: the average cost per frame, every 256 frames.
void buildSteam(const Uniforms &camera) {
    static const bool profiling=M_CheckParm((char*)"-steamprofile")!=0;
    if(!profiling){buildSteamFrame(camera);return;}
    static double total=0;static int frames=0;
    auto start=std::chrono::steady_clock::now();
    buildSteamFrame(camera);
    total+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    if(++frames==256){fprintf(stderr,"3D steam: %.4f ms a frame (%zu sources)\n",total/frames,sources.size());total=0;frames=0;}
}
static bool steamReady() {
    return (settings.steam||settings.hellRifts)&&gamestate==GS_LEVEL&&levelSerial==r_levelserial&&!floors.empty()&&
           sectorFloors.size()>=(size_t)numsectors&&!SV_Scene();
}
static void buildSteamFrame(const Uniforms &camera) {
    if(!steamReady())return;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()) {builtLevel=r_levelserial;builtKey=settingsKey();build();}
    if(sources.empty()&&decals.empty())return;
    refreshHidden();
    const bool debug=settings.autoDetailDebug!=0;
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    const float fx=camera.forward[0],fy=camera.forward[1],fz=camera.forward[2];
    for(size_t k=0;k<decals.size();++k) {
        const Decal &decal=decals[k];
        if(decal.hidden||!decal.count)continue;
        float dx=decal.x-ex,dy=decal.y-ey,dz=decal.z-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance-decal.reach>1400||dx*fx+dy*fy+dz*fz<-decal.reach)continue;
        if(decal.wall){if((ex-decal.x)*decal.nx+(ey-decal.y)*decal.ny<0)continue;}
        else if(decal.ceiling?ez>decal.z:ez<decal.z)continue; // the back of the flat
        const sector_t *sector=&sectors[decal.sector];
        steamImage(decal.variant,debug);
        auto &out=batches[steamKeyBase+decal.variant+(debug?256:0)];
        float lift=decalLift(decal.x,decal.y,camera)+0.03f*(k%4)+(decal.wall?0.2f:0);
        float glow=decal.glow?std::clamp(riftFlicker(decal.seed),0.0f,1.0f):0;
        unsigned tint=decal.glow?((unsigned)std::lround(glow*255)<<24)|0xFFFFFFu:0xFFFFFFFFu;
        for(size_t n=0;n<decal.count;++n) {
            Vertex v=staticVertices[decal.first+n];
            unsigned own=v.mode>>MODE_SECTOR_SHIFT;
            if(decal.wall){v.x+=decal.nx*lift;v.y+=decal.ny*lift;}
            else v.z+=(decal.ceiling?-1:1)*lift;
            v.light=debug?1:lighting(own>0&&own<=(unsigned)numsectors?&sectors[own-1]:sector);
            v.red=0;v.green=1;v.blue=0;v.lampTint=debug?0xFFFFFFFFu:tint;
            out.push_back(v);
        }
    }
    if(camera.effects[2]!=0||seamCells.empty())return;
    puffBudget=700;emberBudget=160;
    framePalette=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    for(const Source &src:sources) {
        float dx=src.x-ex,dy=src.y-ey,dz=src.z-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance>1400||dx*fx+dy*fy+dz*fz<-80)continue;
        drawSource(src,camera,distance,debug);
        if(src.kind==K_RIFT||src.kind==K_WALLRIFT)riftHeat(src,camera,distance);
    }
}
// The rifts' faint light: the nearest few, flickering with their glow.
void steamLights(const Uniforms &camera) {
    if(!settings.hellRifts||settings.riftLight<=0||!steamReady()||builtLevel!=r_levelserial||sources.empty())return;
    std::vector<std::pair<float,size_t>> nearby;
    for(size_t i=0;i<sources.size();++i) {
        const Source &s=sources[i];
        if(s.kind!=K_RIFT&&s.kind!=K_WALLRIFT)continue;
        float d=std::hypot(s.x-camera.eye[0],s.y-camera.eye[1]);
        if(d<1100)nearby.emplace_back(d,i);
    }
    std::sort(nearby.begin(),nearby.end());
    auto previous=lightKind;lightKind=I_RENDER3D_LIGHT_SURFACE;
    for(size_t n=0;n<std::min<size_t>(6,nearby.size())&&flashes.count<maxLights;++n) {
        const Source &s=sources[nearby[n].second];
        float fade=std::clamp((1100-nearby[n].first)/300,0.0f,1.0f);
        float x=s.x,y=s.y;
        if(s.kind==K_WALLRIFT){x+=s.dx*10;y+=s.dy*10;}
        appendLight(x,y,s.z+10,128,0.9f*settings.riftLight*riftFlicker(s.seed)*fade,{1.0f,0.42f,0.12f},nullptr,0.5f,true);
    }
    lightKind=previous;
}
void steamShutdown() {
    sources.clear();decals.clear();staticVertices.clear();leafSector.clear();nearestCache.clear();
    builtLevel=~0u;builtKey=-1;hiddenRevision=~0u;
}
} // namespace doom3d
