/* [personal] Infrastructure runs and organic growths: procedural, purely
   visual geometry (no collision, no gameplay effect) built once per level from
   the map and drawn as ordinary map surfaces, so it takes the sector light,
   seams and flow, contact shading, the wall bake of the wall it is mounted on
   (bakeWallCoordinates), the flat bake on its upward and downward faces and
   dynamic lights through the light masks, exactly like walls.

   Runs (tech areas: E1 most, E2 tech parts, wherever tech/computer/metal/pipe
   walls dominate):
   - ventilation ducts at the wall/ceiling joint: seams, straps, grilles and
     now and then a broken end hanging down with loose cables;
   - pipes, one to three stacked, of varied diameter and finish (steel,
     painted, rusty, copper): brackets and wall straps, flanges, elbows at
     corners, hand valves, wall flanges and risers into the ceiling;
   - thin conduits in parallel with junction boxes and clips;
   - cable bundles sagging between clips;
   - perforated cable trays with cables on L brackets and ceiling rods.
   Routing: a run follows the wall surface at one height, walking from wall
   face to wall face round concave and convex corners and across sector
   splits of the same room (the next wall is the first solid face round the
   vertex), parallel to the walls; it ends into the wall (elbow and flange) or
   rises into the ceiling, and ceiling-hugging runs sometimes branch straight
   across the ceiling to the opposite wall. It stops before openings at its
   height, doors, lifts, switches, any line special, secret doors, lights,
   sky, moving sectors and keys, keeps 80 units of headroom over every floor
   it passes and never crosses another run. More in corridors and machine
   rooms.
   Growths (E2 corrupted areas, E3, E4; by the shared corruption gradient,
   sectorCorruption in corruption.cpp): meandering, tapering, branching tendrils of flesh and sinew creeping
   out of the wall/ceiling joint with bulbous nodes, tendrils wrapping round
   pipes and ducts in mixed zones (hell overtaking the base), spilling from
   duct grilles and pipe ends, and hanging from corrupted ceilings.

   Seed: FNV-1a over the map lumps (as autodetail.cpp), integer hashes only,
   keys from the THINGS lump. Geometry stays resident per chunk
   (vertexSections): it is re-uploaded only when its light, bake or light masks
   change. Solid maps: a chunk disappears once a crater reaches its wall anchor.
   Settings: infrastructure, infrastructureAmount, organicGrowth,
   organicGrowthAmount; autoDetailDebug paints them in loud colours (ducts
   orange, pipes light blue, conduits green, cables yellow, trays pink, fittings
   white, growth magenta, nodes red). -infrastructurelog lists every run with a
   -renderview position. */
#include "internal.h"
#include "../../../solid-volume/scene.h"
#include "../../../solid-volume/map_world.h"
extern const lab::Scene *SV_Scene();
extern const lab::MapWorld *SV_MapWorld();
extern "C" int SV_Edited(float x,float y,float z);

namespace doom3d {
namespace {
// ---------------------------------------------------------------------------
// Texture classes (data/texture-classes.json): T tech panel/grate, C computer,
// L light, Z hazard sign, X crate, M metal/support, P pipe, O stone/cement,
// W wood, K marble, R rock, H hell stone, F fire wall, G flesh/skin, S switch,
// D door/lift/key/sign, Y sky, N never visible. Flats also: V lava, B blood,
// Q nukage/water, E teleporter.
struct InfraClass { const char *name; char cls; int flags; };
#include "infrastructure_classes.inc"
struct Prefix { const char *prefix; char cls; };
const Prefix wallPrefixes[]={
    {"SW1",'S'},{"SW2",'S'},{"BIGDOOR",'D'},{"SPCDOOR",'D'},{"DOOR",'D'},{"EXIT",'D'},{"PLAT",'D'},{"STEP",'D'},{"LITE",'L'},
    {"COMP",'C'},{"SPACEW",'C'},{"TEK",'T'},{"SILVER",'T'},{"MODWALL",'T'},{"PANEL",'T'},{"GRAY",'T'},{"STAR",'T'},{"SHAWN",'T'},
    {"BRN",'T'},{"BROWN",'M'},{"METAL",'M'},{"SUPPORT",'M'},{"BRONZE",'M'},{"PIPE",'P'},{"CRAT",'X'},{"BRICK",'O'},{"BSTONE",'O'},
    {"STONE",'O'},{"CEMENT",'O'},{"STUCCO",'O'},{"ZIMMER",'O'},{"WOOD",'W'},{"ROCK",'R'},{"TANROCK",'R'},{"MOSS",'R'},{"ASH",'R'},
    {"MARB",'K'},{"SK",'G'},{"FLESH",'G'},{"BLOD",'G'},{"SP_DUDE",'G'},{"FIRE",'F'},{"GST",'H'},{"SKY",'Y'}};
const Prefix flatPrefixes[]={
    {"F_SKY",'Y'},{"NUKAGE",'Q'},{"FWATER",'Q'},{"SLIME",'Q'},{"LAVA",'V'},{"BLOOD",'B'},{"CEIL",'T'},{"FLOOR0",'T'},{"FLOOR4",'T'},
    {"FLOOR5",'T'},{"COMP",'T'},{"SFLR",'G'},{"DEM",'H'},{"RROCK",'R'},{"GRASS",'O'},{"MFLR",'O'}};
InfraClass lookup(const char *name,bool flat) {
    const InfraClass *table=flat?infraFlats:infraTextures;
    size_t count=flat?sizeof(infraFlats)/sizeof(infraFlats[0]):sizeof(infraTextures)/sizeof(infraTextures[0]);
    const InfraClass *end=table+count;
    const InfraClass *found=std::lower_bound(table,end,name,[](const InfraClass &c,const char *n){return strcmp(c.name,n)<0;});
    if(found!=end&&!strcmp(found->name,name))return *found;
    const Prefix *first=flat?std::begin(flatPrefixes):std::begin(wallPrefixes),*last=flat?std::end(flatPrefixes):std::end(wallPrefixes);
    for(const Prefix *p=first;p!=last;++p)if(!strncmp(name,p->prefix,strlen(p->prefix)))
        return {"",p->cls,flat&&!strncmp(name,"DEM1_",5)?2:0};
    return {"",0,0};
}
char wallClass(int texture) {
    if(texture<=0||texture>=numtextures)return 0;
    char name[9]={};R_TextureName(texture,name);
    return lookup(name,false).cls;
}
InfraClass flatInfo(int pic) {
    if(pic<0||pic>=numflats)return {"",0,0};
    char name[9]={};memcpy(name,lumpinfo[firstflat+pic].name,8);
    for(char &c:name)c=(char)toupper((unsigned char)c);
    return lookup(name,true);
}

// ---------------------------------------------------------------------------
// The map's identity (as autodetail.cpp does it) and small helpers.
uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
int mapLump() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    return W_CheckNumForName(name);
}
uint32_t mapHash(int lump) {
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x3b9ac9ffu);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h;
}
// Deterministic numbers: a stream per decision.
struct Rng {
    uint32_t s;
    uint32_t next() {s=hash32(s+0x9e3779b9u);return s;}
    float unit() {return (next()&0xffffff)/16777216.0f;}
    float range(float a,float b) {return a+(b-a)*unit();}
    int pick(int n) {return n<=1?0:(int)(next()%(uint32_t)n);}
    bool chance(float p) {return unit()<p;}
};
// The one place floor heights are read (the outdoor relief may change them later).
float floorOf(const sector_t *sector) {return floorZ(sector);}
float ceilOf(const sector_t *sector) {return ceilZ(sector);}
int sectorAt(float x,float y) {return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);}
float segmentDistance(Point p,Point a,Point b) {
    float ex=b.x-a.x,ey=b.y-a.y,l=ex*ex+ey*ey;
    float t=l>0?std::clamp(((p.x-a.x)*ex+(p.y-a.y)*ey)/l,0.0f,1.0f):0;
    return std::hypot(p.x-a.x-ex*t,p.y-a.y-ey*t);
}

struct V3 { float x=0,y=0,z=0; };
V3 operator+(V3 a,V3 b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
V3 operator-(V3 a,V3 b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
V3 operator*(V3 a,float f) {return {a.x*f,a.y*f,a.z*f};}
float dot(V3 a,V3 b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
V3 cross(V3 a,V3 b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
float length(V3 a) {return std::sqrt(dot(a,a));}
V3 normalized(V3 a) {float l=length(a);return l>1e-6f?a*(1/l):V3{0,0,1};}
V3 at(Point p,float z) {return {p.x,p.y,z};}
const V3 worldUp={0,0,1};

// ---------------------------------------------------------------------------
// Materials: textures generated from the WAD's palette at Doom texel scale.
enum Mat { MT_STEEL,MT_GREEN,MT_BLUEGREY,MT_RUST,MT_COPPER,MT_CONDUIT,MT_JBOX,MT_BRACKET,MT_VALVE,
           MT_CABLE0,MT_CABLE1,MT_CABLE2,MT_CABLE3,MT_CABLE4,MT_TRAY,MT_DUCT,MT_GRILLE,MT_DARK,
           MT_FLESH,MT_FLESHDARK,MT_SINEW,MT_NODE,MT_COUNT };
constexpr int keyBase=-0x44000000; // image keys clear of walls, lumps, blood, cards and ragdolls
int materialKey(int mat,bool debug) {return keyBase+mat+(debug?64:0);}
enum Group { G_DUCT,G_PIPE,G_CONDUIT,G_CABLE,G_TRAY,G_FITTING,G_GROWTH,G_NODE };
int groupOf(int mat) {
    switch(mat) {
    case MT_DUCT: case MT_GRILLE: case MT_DARK: return G_DUCT;
    case MT_STEEL: case MT_GREEN: case MT_BLUEGREY: case MT_RUST: case MT_COPPER: return G_PIPE;
    case MT_CONDUIT: return G_CONDUIT;
    case MT_CABLE0: case MT_CABLE1: case MT_CABLE2: case MT_CABLE3: case MT_CABLE4: return G_CABLE;
    case MT_TRAY: return G_TRAY;
    case MT_FLESH: case MT_FLESHDARK: case MT_SINEW: return G_GROWTH;
    case MT_NODE: return G_NODE;
    default: return G_FITTING;
    }
}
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
using Rgb=std::array<float,3>;
Rgb scaled(Rgb c,float f) {return {c[0]*f,c[1]*f,c[2]*f};}
Rgb mixed(Rgb a,Rgb b,float t) {return {a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,a[2]+(b[2]-a[2])*t};}
struct Canvas {
    int w,h;std::vector<byte> px;
    Canvas(int width,int height):w(width),h(height),px((size_t)width*height*2,255) {}
    void put(int x,int y,Rgb c) {x=((x%w)+w)%w;y=((y%h)+h)%h;size_t i=((size_t)y*w+x)*2;px[i]=paletteIndex(int(c[0]),int(c[1]),int(c[2]));px[i+1]=255;}
};
float noise2(int x,int y,uint32_t seed) {return hashUnit(x,y,seed);}
// Smooth value noise that wraps on the texture.
float valueNoise(float x,float y,int cell,int w,int h,uint32_t seed) {
    int cw=std::max(1,w/cell),ch=std::max(1,h/cell);
    float gx=x/cell,gy=y/cell;int ix=(int)std::floor(gx),iy=(int)std::floor(gy);float fx=gx-ix,fy=gy-iy;
    fx=fx*fx*(3-2*fx);fy=fy*fy*(3-2*fy);
    auto v=[&](int a,int b){return hashUnit(((a%cw)+cw)%cw,((b%ch)+ch)%ch,seed);};
    float top=v(ix,iy)+(v(ix+1,iy)-v(ix,iy))*fx,bottom=v(ix,iy+1)+(v(ix+1,iy+1)-v(ix,iy+1))*fx;
    return top+(bottom-top)*fy;
}
Canvas pipeTexture(Rgb base,float rust,uint32_t seed) {
    Canvas c(64,32);
    for(int y=0;y<32;++y)for(int x=0;x<64;++x) {
        float n=noise2(x,y,seed)*0.12f-0.06f;
        Rgb col=scaled(base,1+n+(y==3||y==4?0.14f:0)+(y>=20&&y<=23?-0.12f:0));
        float r=valueNoise((float)x,(float)y,8,64,32,seed^0x51u);
        if(r<rust*0.75f) col=mixed(col,{112,58,26},std::min(1.0f,(rust*0.75f-r)*5));
        // Drip stains running round toward the bottom of the pipe.
        if(rust>0.2f&&(hash32((uint32_t)x*977u^seed)&15u)==0&&y>8&&y<24&&noise2(x,y,seed^7u)<0.8f) col=mixed(col,{86,46,22},0.6f);
        if(x==0)col=scaled(col,0.62f);
        if(x==1)col=scaled(col,1.15f);
        c.put(x,y,col);
    }
    return c;
}
Canvas conduitTexture(uint32_t seed) {
    Canvas c(32,8);
    for(int y=0;y<8;++y)for(int x=0;x<32;++x) {
        Rgb col=scaled(Rgb{150,150,146},0.95f+noise2(x,y,seed)*0.1f+(y==1?0.12f:y>=6?-0.15f:0));
        if(x<3)col=scaled(Rgb{176,174,166},x==0||x==2?0.7f:1.05f);
        c.put(x,y,col);
    }
    return c;
}
Canvas cableTexture(Rgb base,uint32_t seed) {
    Canvas c(16,4);
    for(int y=0;y<4;++y)for(int x=0;x<16;++x) {
        float f=(y==1?1.35f:y==3?0.7f:1.0f)*(((x+y)%8)==0?0.8f:1.0f)*(0.95f+noise2(x,y,seed)*0.1f);
        c.put(x,y,scaled(base,f));
    }
    return c;
}
Canvas boxTexture(Rgb base,bool screws,uint32_t seed) {
    Canvas c(16,16);
    for(int y=0;y<16;++y)for(int x=0;x<16;++x) {
        Rgb col=scaled(base,0.95f+noise2(x,y,seed)*0.1f);
        if(screws&&(x==0||y==0||x==15||y==15))col=scaled(base,0.6f);
        if(screws&&(x==1||y==1))col=scaled(base,1.12f);
        if(screws&&((x==3||x==12)&&(y==3||y==12)))col={60,60,58};
        if(screws&&y>=6&&y<=8&&x>=5&&x<=10)col=scaled(base,0.75f);
        c.put(x,y,col);
    }
    return c;
}
Canvas trayTexture(uint32_t seed) {
    Canvas c(32,16);
    for(int y=0;y<16;++y)for(int x=0;x<32;++x) {
        Rgb col=scaled(Rgb{138,140,140},0.92f+noise2(x,y,seed)*0.14f);
        if(x%4==1&&y%4==1)col={34,34,36};
        if(x==0)col=scaled(col,0.7f);
        c.put(x,y,col);
    }
    return c;
}
Canvas ductTexture(uint32_t seed) {
    Canvas c(64,32);
    for(int y=0;y<32;++y)for(int x=0;x<64;++x) {
        float d=valueNoise((float)x,(float)y,16,64,32,seed);
        Rgb col=scaled(Rgb{128,134,138},0.9f+noise2(x,y,seed)*0.08f+d*0.1f);
        if(y==16)col=scaled(col,1.1f);
        if(x==0)col=scaled(col,0.58f);
        if(x==1||x==63)col=scaled(col,1.12f);
        if((x==3||x==60)&&y%6==2)col={70,72,74};
        // Grime along the lower edge.
        if(y>26)col=scaled(col,0.9f-0.03f*(y-26));
        c.put(x,y,col);
    }
    return c;
}
Canvas grilleTexture(uint32_t seed) {
    Canvas c(16,16);
    for(int y=0;y<16;++y)for(int x=0;x<16;++x) {
        Rgb col={110,114,116};
        if(x==0||y==0||x==15||y==15)col={76,78,80};
        else if(x>1&&x<14&&y>1&&y<14)col=y%3==0?Rgb{150,152,150}:y%3==1?Rgb{24,24,26}:Rgb{46,46,48};
        c.put(x,y,scaled(col,0.95f+noise2(x,y,seed)*0.1f));
    }
    return c;
}
Canvas fleshTexture(Rgb base,Rgb mottle,uint32_t seed) {
    Canvas c(64,64);
    std::vector<float> vein(64*64,0);
    // Veins: wandering walks, wrapped.
    Rng rng{seed};
    for(int v=0;v<7;++v) {
        float x=rng.range(0,64),y=rng.range(0,64),a=rng.range(0,6.283f);
        for(int s=0;s<70;++s) {
            a+=rng.range(-0.5f,0.5f);x+=std::cos(a);y+=std::sin(a);
            int ix=((int)std::floor(x)%64+64)%64,iy=((int)std::floor(y)%64+64)%64;vein[iy*64+ix]=1;
        }
    }
    for(int y=0;y<64;++y)for(int x=0;x<64;++x) {
        float m=valueNoise((float)x,(float)y,16,64,64,seed^3u),f=valueNoise((float)x,(float)y,4,64,64,seed^9u);
        Rgb col=mixed(base,mottle,std::clamp((m-0.45f)*2.5f,0.0f,1.0f));
        col=scaled(col,0.8f+0.4f*f);
        if(vein[y*64+x]>0)col=mixed(col,{150,30,26},0.7f);
        else if(vein[((y+1)%64)*64+x]>0)col=scaled(col,0.7f);
        // Wet glints.
        if(f>0.82f&&noise2(x,y,seed^0x77u)<0.35f)col=mixed(col,{230,170,160},0.65f);
        c.put(x,y,col);
    }
    return c;
}
Canvas sinewTexture(uint32_t seed) {
    Canvas c(32,16);
    for(int y=0;y<16;++y)for(int x=0;x<32;++x) {
        float stripe=std::sin((y+valueNoise((float)x,0,8,32,16,seed)*3)*1.9f)*0.5f+0.5f;
        Rgb col=mixed(Rgb{92,18,16},Rgb{160,70,60},stripe);
        if(noise2(x/4,y,seed^5u)<0.08f)col={190,160,120};
        if(noise2(x,y,seed^11u)<0.03f)col={225,175,165};
        c.put(x,y,scaled(col,0.9f+noise2(x,y,seed)*0.15f));
    }
    return c;
}
Canvas nodeTexture(uint32_t seed) {
    Canvas c(32,32);
    for(int y=0;y<32;++y)for(int x=0;x<32;++x) {
        float m=valueNoise((float)x,(float)y,8,32,32,seed);
        Rgb col=mixed(Rgb{96,22,40},Rgb{140,46,40},m);
        if(valueNoise((float)x,(float)y,4,32,32,seed^4u)<0.18f)col={52,10,18};
        if(noise2(x,y,seed^8u)<0.05f)col={235,190,180};
        c.put(x,y,col);
    }
    return c;
}
Rgb debugColor(int mat) {
    switch(groupOf(mat)) {
    case G_DUCT: return {255,128,0};
    case G_PIPE: return {90,150,255};
    case G_CONDUIT: return {0,255,0};
    case G_CABLE: return {255,255,0};
    case G_TRAY: return {255,150,150};
    case G_GROWTH: return {255,0,255};
    case G_NODE: return {255,0,0};
    default: return {255,255,255};
    }
}
Image &materialImage(int mat,bool debug) {
    int key=materialKey(mat,debug);
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)mat*0x9e3779b9u+0x1f2e3d4cu);
    Canvas c=[&]{
        switch(mat) {
        case MT_STEEL: return pipeTexture({132,132,136},0.1f,seed);
        case MT_GREEN: return pipeTexture({70,96,64},0.25f,seed);
        case MT_BLUEGREY: return pipeTexture({84,96,112},0.2f,seed);
        case MT_RUST: return pipeTexture({110,82,62},0.8f,seed);
        case MT_COPPER: return pipeTexture({150,92,52},0.15f,seed);
        case MT_CONDUIT: return conduitTexture(seed);
        case MT_JBOX: return boxTexture({150,146,124},true,seed);
        case MT_BRACKET: return boxTexture({72,72,74},false,seed);
        case MT_VALVE: return boxTexture({128,34,26},false,seed);
        case MT_CABLE0: return cableTexture({30,30,32},seed);
        case MT_CABLE1: return cableTexture({84,84,82},seed);
        case MT_CABLE2: return cableTexture({110,28,22},seed);
        case MT_CABLE3: return cableTexture({34,46,110},seed);
        case MT_CABLE4: return cableTexture({150,120,30},seed);
        case MT_TRAY: return trayTexture(seed);
        case MT_DUCT: return ductTexture(seed);
        case MT_GRILLE: return grilleTexture(seed);
        case MT_DARK: return boxTexture({16,14,14},false,seed);
        case MT_FLESH: return fleshTexture({104,20,18},{70,24,44},seed);
        case MT_FLESHDARK: return fleshTexture({70,22,20},{60,36,26},seed);
        case MT_SINEW: return sinewTexture(seed);
        default: return nodeTexture(seed);
        }
    }();
    if(debug) {
        const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
        Rgb loud=debugColor(mat);
        for(size_t i=0;i+1<c.px.size();i+=2) {
            int p=c.px[i];float l=(0.299f*pal[p*3]+0.587f*pal[p*3+1]+0.114f*pal[p*3+2])/255.0f;
            float f=std::clamp(0.55f+l*1.2f,0.45f,1.0f);
            c.px[i]=paletteIndex(int(loud[0]*f),int(loud[1]*f),int(loud[2]*f));
        }
    }
    return images.emplace(key,upload(c.w,c.h,c.px.data())).first->second;
}

// ---------------------------------------------------------------------------
// Static geometry: chunks of vertices per material. Vertex light holds the
// face's shade (multiplied by the sector light when drawn); each vertex may
// refer to the wall it is mounted on for the wall bake.
struct BakeRef { int line,side;Point a,d;float length; };
struct Part { int mat;std::vector<Vertex> vertices;std::vector<int> refs; };
enum ChunkKind { CK_DUCT,CK_PIPE,CK_CONDUIT,CK_CABLE,CK_TRAY,CK_GROWTH,CK_KINDS };
struct Chunk {
    int kind=0;float x=0,y=0,z=0,reach=0;
    std::vector<Part> parts;std::vector<int> sectors;
    std::array<std::array<float,3>,4> checks{};int checkCount=0;
    bool hidden=false;uint64_t id=0;
};
std::vector<Chunk> chunks;
std::vector<BakeRef> bakeRefs;
unsigned builtLevel=~0u;int builtKey=-1;unsigned bakeKey=~0u,hiddenRevision=~0u;
// [personal] pipe drips: candidate drip points recorded while building (no
// rng use, so placement is unchanged), read by pipe_drips.cpp.
std::vector<InfraDripPoint> dripPoints;unsigned dripSerial=0;

struct Emitter {
    Chunk chunk;int sector=0,ref=-1;bool open=false;
    void begin(int kind) {chunk=Chunk{};chunk.kind=kind;open=true;}
    Part &part(int mat) {
        for(Part &p:chunk.parts)if(p.mat==mat)return p;
        chunk.parts.push_back({mat,{},{}});return chunk.parts.back();
    }
    void check(V3 p) {if(chunk.checkCount<4)chunk.checks[chunk.checkCount++]={p.x,p.y,p.z};}
    Vertex vertex(V3 p,float u,float v,float shade) const {
        Vertex out{};out.x=p.x;out.y=p.y;out.z=p.z;out.u=u;out.v=v;out.light=shade;
        out.mode=sectorMode(&sectors[sector]);out.sunU=-1;out.statics=0;
        return out;
    }
    // A quad a b c d (any winding: the world is drawn without culling).
    void quad(int mat,V3 a,V3 b,V3 c,V3 d,float ua,float va,float ub,float vb,float uc,float vc,float ud,float vd) {
        V3 n=normalized(cross(b-a,d-a));
        if(length(cross(b-a,d-a))<1e-6f)n=normalized(cross(c-b,a-b));
        float shade=0.84f+0.16f*n.z+0.05f*std::abs(n.x)-0.05f*std::abs(n.y);
        Part &p=part(mat);
        Vertex q[4]={vertex(a,ua,va,shade),vertex(b,ub,vb,shade),vertex(c,uc,vc,shade),vertex(d,ud,vd,shade)};
        doom3d::quad(p.vertices,q[0],q[1],q[2],q[3]);
        for(int k=0;k<6;++k)p.refs.push_back(ref);
    }
    // A straight prism from a to b with a profile in (side, up) coordinates.
    void prism(int mat,V3 a,V3 b,const std::vector<Point> &profile,bool closed,V3 upRef,float u0=0) {
        V3 dir=b-a;float len=length(dir);if(len<0.05f)return;dir=dir*(1/len);
        if(std::abs(dot(dir,upRef))>0.98f)upRef=std::abs(dir.z)<0.9f?worldUp:V3{1,0,0};
        V3 side=normalized(cross(upRef,dir)),up=cross(dir,side);
        float v=0;size_t n=profile.size();
        for(size_t k=0;k+(closed?0:1)<n;++k) {
            Point p=profile[k],q=profile[(k+1)%n];
            V3 op=side*p.x+up*p.y,oq=side*q.x+up*q.y;
            float edge=std::hypot(q.x-p.x,q.y-p.y);
            quad(mat,a+op,b+op,b+oq,a+oq,u0,v,u0+len,v,u0+len,v+edge,u0,v+edge);
            v+=edge;
        }
    }
    void cap(int mat,V3 centre,V3 dir,const std::vector<Point> &profile,V3 upRef) {
        dir=normalized(dir);
        if(std::abs(dot(dir,upRef))>0.98f)upRef=std::abs(dir.z)<0.9f?worldUp:V3{1,0,0};
        V3 side=normalized(cross(upRef,dir)),up=cross(dir,side);
        for(size_t k=1;k+1<profile.size();++k) {
            V3 a=centre+side*profile[0].x+up*profile[0].y,b=centre+side*profile[k].x+up*profile[k].y,c=centre+side*profile[k+1].x+up*profile[k+1].y;
            quad(mat,a,b,c,c,profile[0].x,profile[0].y,profile[k].x,profile[k].y,profile[k+1].x,profile[k+1].y,profile[k+1].x,profile[k+1].y);
        }
    }
    // A box: centre and three half-extent vectors.
    void box(int mat,V3 c,V3 ex,V3 ey,V3 ez) {
        float lx=length(ex)*2,ly=length(ey)*2,lz=length(ez)*2;
        V3 p[8];
        for(int i=0;i<8;++i)p[i]=c+ex*((i&1)?1.0f:-1.0f)+ey*((i&2)?1.0f:-1.0f)+ez*((i&4)?1.0f:-1.0f);
        quad(mat,p[0],p[1],p[3],p[2],0,0,lx,0,lx,ly,0,ly);
        quad(mat,p[4],p[5],p[7],p[6],0,0,lx,0,lx,ly,0,ly);
        quad(mat,p[0],p[1],p[5],p[4],0,0,lx,0,lx,lz,0,lz);
        quad(mat,p[2],p[3],p[7],p[6],0,0,lx,0,lx,lz,0,lz);
        quad(mat,p[0],p[2],p[6],p[4],0,0,ly,0,ly,lz,0,lz);
        quad(mat,p[1],p[3],p[7],p[5],0,0,ly,0,ly,lz,0,lz);
    }
    // A tube along points with radii, rings carried by parallel transport.
    void tube(int mat,const std::vector<V3> &points,const std::vector<float> &radii,int sides,float twist=0) {
        size_t n=points.size();if(n<2)return;
        std::vector<V3> tangents(n);
        for(size_t i=0;i<n;++i)tangents[i]=normalized(points[std::min(n-1,i+1)]-points[i==0?0:i-1]);
        V3 normal=std::abs(tangents[0].z)<0.9f?worldUp:V3{1,0,0};
        normal=normalized(normal-tangents[0]*dot(normal,tangents[0]));
        std::vector<std::vector<V3>> rings(n);float along=0;std::vector<float> us(n,0);
        for(size_t i=0;i<n;++i) {
            if(i>0){normal=normalized(normal-tangents[i]*dot(normal,tangents[i]));along+=length(points[i]-points[i-1]);}
            us[i]=along;
            V3 binormal=cross(tangents[i],normal);
            for(int k=0;k<sides;++k) {
                float a=(k+0.5f)*6.2831853f/sides+twist*along;
                rings[i].push_back(points[i]+(normal*std::cos(a)+binormal*std::sin(a))*radii[i]);
            }
        }
        for(size_t i=0;i+1<n;++i) {
            float e0=2*radii[i]*std::sin(3.14159f/sides),e1=2*radii[i+1]*std::sin(3.14159f/sides);
            for(int k=0;k<sides;++k) {
                int k1=(k+1)%sides;
                quad(mat,rings[i][k],rings[i+1][k],rings[i+1][k1],rings[i][k1],us[i],k*e0,us[i+1],k*e1,us[i+1],(k+1)*e1,us[i],(k+1)*e0);
            }
        }
    }
    // A lumpy low-poly ball, squashed along squash (length 1 keeps it round).
    void blob(int mat,V3 c,float r,uint32_t seed,V3 squash={0,0,1},float flatten=1) {
        const int slices=6,stacks=3;
        auto point=[&](int i,int j) {
            float th=3.14159f*j/stacks,ph=6.2831853f*i/slices;
            V3 d={std::sin(th)*std::cos(ph),std::sin(th)*std::sin(ph),std::cos(th)};
            float k=(j==0||j==stacks)?1.0f:0.8f+0.4f*hashUnit(i%slices,j,seed);
            V3 p=d*(r*k);
            float s=dot(p,squash);p=p-squash*(s*(1-flatten));
            return c+p;
        };
        for(int j=0;j<stacks;++j)for(int i=0;i<slices;++i)
            quad(mat,point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1),i*r,j*r,(i+1)*r,j*r,(i+1)*r,(j+1)*r,i*r,(j+1)*r);
    }
    size_t vertexCount() const {size_t n=0;for(const Part &p:chunk.parts)n+=p.vertices.size();return n;}
    void end() {
        if(!open)return;open=false;
        size_t count=vertexCount();if(!count)return;
        float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f};
        std::set<int> used;
        for(const Part &p:chunk.parts)for(const Vertex &v:p.vertices) {
            lo[0]=std::min(lo[0],v.x);lo[1]=std::min(lo[1],v.y);lo[2]=std::min(lo[2],v.z);
            hi[0]=std::max(hi[0],v.x);hi[1]=std::max(hi[1],v.y);hi[2]=std::max(hi[2],v.z);
            used.insert((int)(v.mode>>MODE_SECTOR_SHIFT)-1);
        }
        chunk.x=(lo[0]+hi[0])*0.5f;chunk.y=(lo[1]+hi[1])*0.5f;chunk.z=(lo[2]+hi[2])*0.5f;
        chunk.reach=std::hypot(hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2])*0.5f+1;
        chunk.sectors.assign(used.begin(),used.end());
        chunk.id=0x1A5F000000000000ull|(uint64_t)chunks.size();
        if(!chunk.checkCount)check({chunk.x,chunk.y,chunk.z});
        chunks.push_back(std::move(chunk));
    }
};

std::vector<Point> octagon(float r,int sides=8) {
    std::vector<Point> out;
    for(int k=0;k<sides;++k){float a=(k+0.5f)*6.2831853f/sides;out.push_back({std::cos(a)*r,std::sin(a)*r});}
    return out;
}
std::vector<Point> rectangle(float hw,float hh) {return {{-hw,-hh},{hw,-hh},{hw,hh},{-hw,hh}};}

// ---------------------------------------------------------------------------
// Map analysis: wall faces, sector themes, corruption, keep-clear zones.
struct Face {
    int line=0,side=0,sector=0,va=0,vb=0;Point a,b,d,n;float length=0;
    float floor=0,ceil=0,upperLow=0,lowerHigh=0;bool oneSided=false,movingBack=false,protect=false;
    char upperClass=0,lowerClass=0;
    bool solidAt(float z0,float z1) const {
        if(movingBack)return false;
        if(oneSided)return z0>=floor-0.01f&&z1<=ceil+0.01f;
        return (z0>=upperLow-0.01f&&z1<=ceil+0.01f)||(z1<=lowerHigh+0.01f&&z0>=floor-0.01f);
    }
    char classAt(float z) const {return oneSided||z>=upperLow?upperClass:lowerClass;}
    Point pointAt(float s) const {return {a.x+d.x*s,a.y+d.y*s};}
};
struct Occupied { float s0,s1,z0,z1; };
struct Run { int type;float length;float x,y,z,vx,vy; };

struct Builder {
    uint32_t seed=0;float amount=1,growthAmount=0;bool growth=false;
    std::vector<Face> faces;std::vector<std::vector<int>> outgoing,incoming;
    std::vector<char> moving,usable;
    std::vector<float> tech,corrupt,machine;
    std::vector<std::vector<Occupied>> occupied;
    struct Guard { Point a,b;float low,high; };std::vector<Guard> guarded;
    struct Keep { Point p;float r; };std::vector<Keep> keeps;
    std::vector<Run> runs;
    int counts[8]={},fails[8]={},crossFails[5]={};float lengths[8]={};int crossings=0,tendrils=0,wraps=0,hanging=0,nodes=0,spills=0,broken=0,valves=0,boxes=0;float tendrilLength=0;
    Emitter e;
    // [personal] pipe drips: a candidate drip point in the open chunk; face -1
    // when not mounted on a wall. No rng use.
    void dripPoint(int kind,V3 p,float clearFrom,int face,float size,int finish) {
        InfraDripPoint d{};
        d.x=p.x;d.y=p.y;d.z=p.z;d.clearFrom=clearFrom;d.kind=kind;d.size=size;d.finish=finish;
        d.chunk=(int)chunks.size();d.sector=e.sector;d.face=face;d.line=-1;
        if(face>=0&&face<(int)faces.size()) {
            const Face &f=faces[face];
            d.along=std::clamp((p.x-f.a.x)*f.d.x+(p.y-f.a.y)*f.d.y,0.0f,f.length);
            d.line=f.line;d.side=f.side;d.wallX=f.a.x+f.d.x*d.along;d.wallY=f.a.y+f.d.y*d.along;
        }
        dripPoints.push_back(d);
    }

    // ---- Corruption: the shared gradient (corruption.cpp).
    float corruptionEstimate(int s) const {return sectorCorruption(s);}
    // How much organic growth a sector gets (0-1, before the amount).
    float growthAt(int s) const {
        if(!growth)return 0;
        float g=std::clamp((corrupt[s]-0.22f)/0.45f,0.0f,1.0f);
        if(gamemode!=commercial&&gameepisode==1)g*=0.4f;
        return g;
    }

    void analyse(int lump) {
        // Sectors that may move: tagged by a line special, timed doors, manual door sectors.
        moving.assign(numsectors,0);
        std::unordered_set<int> activeTags;
        for(int i=0;i<numlines;++i)if(lines[i].special&&lines[i].tag)activeTags.insert(lines[i].tag);
        for(int i=0;i<numsectors;++i)
            if((sectors[i].tag&&activeTags.count(sectors[i].tag))||sectors[i].special==10||sectors[i].special==14||sectors[i].specialdata)moving[i]=1;
        for(int i=0;i<numlines;++i) {
            int special=lines[i].special;
            bool manual=special==1||special==26||special==27||special==28||(special>=31&&special<=34)||special==117||special==118;
            if(manual&&lines[i].backsector)moving[lines[i].backsector-sectors]=1;
        }
        usable.assign(numsectors,0);
        for(int i=0;i<numsectors;++i) {
            const sector_t &s=sectors[i];
            usable[i]=!moving[i]&&s.ceilingpic!=skyflatnum&&s.floorpic!=skyflatnum&&ceilOf(&s)-floorOf(&s)>=96;
        }
        // Faces and theme votes.
        std::vector<std::array<float,6>> votes(numsectors,{0,0,0,0,0,0}); // tech, industrial, stone, hell, flesh, pipe/computer
        auto vote=[&](int s,char c,float w) {
            switch(c) {
            case 'T': case 'Z': case 'X': votes[s][0]+=w;break;
            case 'C': votes[s][0]+=w;votes[s][5]+=w;break;
            case 'M': votes[s][1]+=w;break;
            case 'P': votes[s][1]+=w;votes[s][5]+=w*1.5f;break;
            case 'O': case 'W': case 'R': votes[s][2]+=w;break;
            case 'K': votes[s][2]+=w*0.5f;votes[s][3]+=w*0.5f;break;
            case 'H': case 'F': votes[s][3]+=w;break;
            case 'G': votes[s][4]+=w;break;
            default: break;
            }
        };
        outgoing.assign(numvertexes,{});incoming.assign(numvertexes,{});
        for(int i=0;i<numlines;++i) {
            const line_t &line=lines[i];
            for(int side=0;side<2;++side) {
                if(line.sidenum[side]<0)continue;
                const side_t &sd=sides[line.sidenum[side]];
                const sector_t *front=sd.sector,*back=side?line.frontsector:line.backsector;
                if(back==front)back=nullptr;
                Face f;f.line=i;f.side=side;f.sector=int(front-sectors);
                const vertex_t *va=side?line.v2:line.v1,*vb=side?line.v1:line.v2;
                f.va=int(va-vertexes);f.vb=int(vb-vertexes);
                f.a={units(va->x),units(va->y)};f.b={units(vb->x),units(vb->y)};
                float ex=f.b.x-f.a.x,ey=f.b.y-f.a.y;f.length=std::hypot(ex,ey);
                if(f.length<1)continue;
                f.d={ex/f.length,ey/f.length};f.n={f.d.y,-f.d.x}; // the room lies to the right
                f.floor=floorOf(front);f.ceil=ceilOf(front);
                char mid=wallClass(sd.midtexture);
                if(!back){f.oneSided=true;f.upperClass=f.lowerClass=mid;}
                else {
                    float bf=floorOf(back),bc=ceilOf(back);
                    f.movingBack=moving[back-sectors]!=0;
                    if(!f.movingBack&&(bc<=f.floor||bf>=f.ceil)){f.oneSided=true;f.upperClass=f.lowerClass=wallClass(sd.toptexture?sd.toptexture:sd.bottomtexture);}
                    else {
                        f.upperLow=bc<f.ceil&&!(front->ceilingpic==skyflatnum&&back->ceilingpic==skyflatnum)?std::max(bc,f.floor):f.ceil+1;
                        f.lowerHigh=bf>f.floor?std::min(bf,f.ceil):f.floor-1;
                        f.upperClass=wallClass(sd.toptexture);f.lowerClass=wallClass(sd.bottomtexture);
                    }
                }
                auto special=[](char c){return c=='S'||c=='D'||c=='L'||c=='Y'||c=='N';};
                f.protect=line.special!=0||(line.flags&ML_SECRET)||f.movingBack||moving[f.sector]||special(f.upperClass)||special(f.lowerClass)||
                    (back&&special(mid));
                float w=f.length/64;
                if(f.oneSided)vote(f.sector,f.upperClass,w);
                else {if(f.upperLow<=f.ceil)vote(f.sector,f.upperClass,w);if(f.lowerHigh>=f.floor)vote(f.sector,f.lowerClass,w);}
                outgoing[f.va].push_back((int)faces.size());incoming[f.vb].push_back((int)faces.size());
                faces.push_back(f);
            }
        }
        for(int s=0;s<numsectors;++s) {
            InfraClass fl=flatInfo(sectors[s].floorpic),ce=flatInfo(sectors[s].ceilingpic);
            vote(s,fl.cls,2);vote(s,ce.cls,2);
        }
        // Neighbours: smoothing over the sectors sharing a line.
        std::vector<std::vector<int>> neighbours(numsectors);
        for(int i=0;i<numlines;++i)if(lines[i].frontsector&&lines[i].backsector&&lines[i].frontsector!=lines[i].backsector) {
            int a=int(lines[i].frontsector-sectors),b=int(lines[i].backsector-sectors);
            neighbours[a].push_back(b);neighbours[b].push_back(a);
        }
        std::array<float,6> mapTotal{};
        for(const auto &v:votes)for(int k=0;k<6;++k)mapTotal[k]+=v[k];
        tech.assign(numsectors,0);machine.assign(numsectors,0);
        for(int s=0;s<numsectors;++s) {
            std::array<float,6> v=votes[s];
            for(int o:neighbours[s])for(int k=0;k<6;++k)v[k]+=votes[o][k]*0.4f/std::max<size_t>(1,neighbours[s].size()/2);
            float sum=v[0]+v[1]+v[2]+v[3]+v[4],mapSum=mapTotal[0]+mapTotal[1]+mapTotal[2]+mapTotal[3]+mapTotal[4]+1;
            // Pulled a little toward the whole map's mix.
            auto share=[&](float a,float m){return (a+m/mapSum*3)/(sum+3);};
            tech[s]=share(v[0]+v[1],mapTotal[0]+mapTotal[1]);
            machine[s]=std::clamp(v[5]/(sum+2),0.0f,1.0f);
        }
        corrupt.assign(numsectors,0);
        for(int s=0;s<numsectors;++s)corrupt[s]=corruptionEstimate(s);
        occupied.assign(faces.size(),{});
        // Protected walls guard the heights they are protected at.
        for(const Face &f:faces) {
            if(!f.protect)continue;
            auto special=[](char c){return c=='S'||c=='D'||c=='L'||c=='Y'||c=='N';};
            const line_t &line=lines[f.line];
            bool whole=line.special||(line.flags&ML_SECRET)||f.movingBack||moving[f.sector]||f.oneSided;
            float low=f.floor,high=f.ceil;
            if(!whole) {
                bool up=special(f.upperClass)&&f.upperLow<=f.ceil,down=special(f.lowerClass)&&f.lowerHigh>=f.floor;
                if(up&&!down)low=f.upperLow;
                else if(down&&!up)high=f.lowerHigh;
            }
            guarded.push_back({f.a,f.b,low,high});
        }
        // Keep clear: keys, and lighter margins round pickups and starts.
        if(lump>=0) {
            int length=W_LumpLength(lump+ML_THINGS);
            const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
            for(int i=0;i+10<=length;i+=10) {
                auto rd=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
                int type=rd(6);float r=0;
                if(type==5||type==6||type==13||type==38||type==39||type==40)r=96;
                else if(type==14)r=40;
                if(r>0)keeps.push_back({{(float)rd(0),(float)rd(2)},r});
            }
        }
    }
    bool clearAt(Point p,float margin,float z0=-1e9f,float z1=1e9f) const {
        for(const auto &g:guarded)if(z0<g.high+16&&z1>g.low-16&&segmentDistance(p,g.a,g.b)<margin)return false;
        for(const Keep &k:keeps)if(std::hypot(k.p.x-p.x,k.p.y-p.y)<k.r)return false;
        return true;
    }
    // Free space for z0..z1 at a point: a still indoor sector with headroom.
    bool roomAt(Point p,float z0,float z1,float headroom) const {
        int s=sectorAt(p.x,p.y);
        if(s<0||s>=numsectors||!usable[s])return false;
        const sector_t &sec=sectors[s];
        return z0>=floorOf(&sec)+headroom&&z1<=ceilOf(&sec)-0.5f;
    }
    bool freeOn(int face,float s0,float s1,float z0,float z1) const {
        for(const Occupied &o:occupied[face])if(s0<o.s1+2&&o.s0<s1+2&&z0<o.z1+2&&o.z0<z1+2)return false;
        return true;
    }
    // The next wall face after face round its end vertex at z0..z1: the first
    // face going out counter-clockwise from the way back that is solid there;
    // -1 when none, too sharp a turn, or not usable.
    int nextFace(int fi,float z0,float z1,float headroom) const {
        const Face &f=faces[fi];
        Point back={-f.d.x,-f.d.y};int best=-1;float bestAngle=10;
        for(int j:outgoing[f.vb]) {
            if(j==fi)continue;
            const Face &g=faces[j];
            if(!g.solidAt(z0,z1)&&!g.movingBack)continue;
            float angle=std::atan2(back.x*g.d.y-back.y*g.d.x,back.x*g.d.x+back.y*g.d.y);
            if(angle<=0.0001f)angle+=6.2831853f;
            if(angle<bestAngle){bestAngle=angle;best=j;}
        }
        if(best<0||bestAngle<1.0f||bestAngle>5.28f)return -1;
        const Face &g=faces[best];
        if(g.movingBack||g.protect||!usable[g.sector]||z0<g.floor+headroom||z1>g.ceil+0.01f)return -1;
        return best;
    }
    // The wall face before face round its start vertex (the mirror of nextFace).
    int previousFace(int fi,float z0,float z1,float headroom) const {
        const Face &f=faces[fi];int best=-1;float bestAngle=10;
        for(int j:incoming[f.va]) {
            if(j==fi)continue;
            const Face &g=faces[j];
            if(!g.solidAt(z0,z1)&&!g.movingBack)continue;
            Point x={-g.d.x,-g.d.y};
            float angle=std::atan2(x.x*f.d.y-x.y*f.d.x,x.x*f.d.x+x.y*f.d.y);
            if(angle<=0.0001f)angle+=6.2831853f;
            if(angle<bestAngle){bestAngle=angle;best=j;}
        }
        if(best<0||bestAngle<1.0f||bestAngle>5.28f)return -1;
        const Face &g=faces[best];
        if(g.movingBack||g.protect||!usable[g.sector]||z0<g.floor+headroom||z1>g.ceil+0.01f)return -1;
        return best;
    }
    // Where a run through face at s should start: back along the walls by up to back units.
    void backUp(int &face,float &s,float back,float z0,float z1,float headroom) const {
        float remaining=back-s;
        if(remaining<=0){s=std::max(4.0f,s-back);return;}
        int f=face;
        for(int guard=0;guard<16&&remaining>0;++guard) {
            int prev=previousFace(f,z0,z1,headroom);
            if(prev<0)break;
            f=prev;
            if(faces[f].length>=remaining){face=f;s=std::max(4.0f,faces[f].length-remaining);return;}
            remaining-=faces[f].length;
        }
        face=f;s=4;
    }
    BakeRef refFor(const Face &f) const {return {f.line,f.side,f.a,f.d,f.length};}
    int addRef(const Face &f) {bakeRefs.push_back(refFor(f));return (int)bakeRefs.size()-1;}

    // ---- Routing along walls ----------------------------------------------
    struct Path { std::vector<int> faces;std::vector<float> s0,s1;std::vector<V3> points;float length=0; };
    // The offset polyline of a face path at off from the walls, height z.
    static std::vector<V3> offsetPoints(const std::vector<Face> &all,const Path &p,float off,float z) {
        std::vector<V3> out;
        size_t n=p.faces.size();if(!n)return out;
        const Face &f0=all[p.faces[0]];Point s=f0.pointAt(p.s0[0]);
        out.push_back({s.x+f0.n.x*off,s.y+f0.n.y*off,z});
        for(size_t i=0;i+1<n;++i) {
            const Face &f=all[p.faces[i]],&g=all[p.faces[i+1]];
            float k=1+f.n.x*g.n.x+f.n.y*g.n.y;k=std::max(k,0.3f);
            out.push_back({f.b.x+(f.n.x+g.n.x)/k*off,f.b.y+(f.n.y+g.n.y)/k*off,z});
        }
        const Face &fl=all[p.faces[n-1]];Point e=fl.pointAt(p.s1[n-1]);
        out.push_back({e.x+fl.n.x*off,e.y+fl.n.y*off,z});
        return out;
    }
    // Walks from face at along s along the walls for up to want units at
    // z0..z1 (profile reaching out reach from the wall, centre offset off).
    Path walk(int face,float s,float want,float z0,float z1,float off,float reach,float headroom,float margin) {
        Path path;
        const float zc=(z0+z1)*0.5f;
        int fi=face;float start=s,total=0;
        Point prevPoint{};bool havePrev=false;
        for(int guard=0;guard<64&&total<want;++guard) {
            const Face &f=faces[fi];
            if(f.protect||!f.solidAt(z0,z1)||!usable[f.sector]||z0<f.floor+headroom){++fails[0];break;}
            float room=f.length-start;
            float take=std::min(room,want-total);
            bool last=take<room-0.01f;
            // Stop short where something along this face is not clear.
            float okUntil=start;
            int samples=std::max(1,(int)std::ceil(take/8));
            for(int k=0;k<=samples;++k) {
                float tt=start+take*k/samples;
                Point p=f.pointAt(tt);Point q={p.x+f.n.x*off,p.y+f.n.y*off};
                if(!clearAt(p,margin,z0,z1)){++fails[6];break;}
                if(!roomAt(q,z0,z1,headroom)){++fails[7];break;}
                okUntil=tt;
            }
            if(okUntil<start+take-0.01f){take=std::max(0.0f,okUntil-start-8);last=true;++fails[1];}
            if(take<4)break;
            if(!freeOn(fi,start,start+take,z0,z1)){++fails[2];break;}
            path.faces.push_back(fi);path.s0.push_back(start);path.s1.push_back(start+take);
            total+=take;
            if(last)break;
            int next=nextFace(fi,z0,z1,headroom);
            if(next<0){++fails[3];break;}
            if(std::find(path.faces.begin(),path.faces.end(),next)!=path.faces.end())break; // round a pillar: once is enough
            // The miter at the corner must leave both offset legs positive.
            const Face &g=faces[next];
            float k=1+f.n.x*g.n.x+f.n.y*g.n.y;if(k<0.3f)break;
            Point corner={f.b.x+(f.n.x+g.n.x)/k*off,f.b.y+(f.n.y+g.n.y)/k*off};
            Point legStart=havePrev?prevPoint:Point{f.pointAt(path.s0.back()).x+f.n.x*off,f.pointAt(path.s0.back()).y+f.n.y*off};
            if((corner.x-legStart.x)*f.d.x+(corner.y-legStart.y)*f.d.y<reach+2){++fails[4];break;}
            // Nothing in the way round the corner at this height.
            WallHit hit;
            float dx=corner.x-legStart.x,dy=corner.y-legStart.y,dl=std::hypot(dx,dy);
            if(dl>1&&firstSolidWall(legStart.x,legStart.y,zc,dx/dl,dy/dl,0,dl-0.5f,hit)){++fails[5];break;}
            prevPoint=corner;havePrev=true;
            fi=next;start=0;
        }
        // Trim a dangling last leg too short to hold anything.
        while(!path.faces.empty()&&path.s1.back()-path.s0.back()<reach+4&&path.faces.size()>1){
            path.faces.pop_back();path.s0.pop_back();path.s1.pop_back();
        }
        if(path.faces.empty())return path;
        // The last leg's own walls: the polyline must not run into anything.
        path.points=offsetPoints(faces,path,off,zc);
        for(size_t i=0;i+1<path.points.size();++i) {
            V3 a=path.points[i],b=path.points[i+1];float dl=std::hypot(b.x-a.x,b.y-a.y);
            WallHit hit;
            if(dl>1&&firstSolidWall(a.x,a.y,zc,(b.x-a.x)/dl,(b.y-a.y)/dl,0,dl-0.5f,hit)) {
                path.faces.resize(i+1);path.s0.resize(i+1);path.s1.resize(i+1);
                if(i==0){path.faces.clear();path.points.clear();return path;}
                // End at the corner before.
                path.s1[i]=faces[path.faces[i]].length;
                path.faces.resize(i);path.s0.resize(i);path.s1.resize(i);
                path.points=offsetPoints(faces,path,off,zc);
                break;
            }
        }
        path.length=0;
        for(size_t i=0;i+1<path.points.size();++i)path.length+=std::hypot(path.points[i+1].x-path.points[i].x,path.points[i+1].y-path.points[i].y);
        return path;
    }
    Path walkRun(int face,float s,float want,float z0,float z1,float off,float reach,float headroom,float margin) {
        backUp(face,s,want*0.45f,z0,z1,headroom);
        return walk(face,s,want,z0,z1,off,reach,headroom,margin);
    }
    void occupy(const Path &p,float z0,float z1) {
        for(size_t i=0;i<p.faces.size();++i)occupied[p.faces[i]].push_back({p.s0[i]-6,p.s1[i]+6,z0,z1});
    }
    // The sector a point lies in, kept to the given one when outside the map.
    int lightSector(V3 p,int fallback) const {
        int s=sectorAt(p.x,p.y);
        return s>=0&&s<numsectors&&usable[s]?s:fallback;
    }
    // Sets the emitter's sector and bake reference for leg i of a path.
    void legContext(const Path &p,size_t i) {
        size_t k=std::min(i,p.faces.size()-1);
        const Face &f=faces[p.faces[k]];
        e.sector=f.sector;e.ref=addRef(f);
    }

    // Pieces per straight leg, at most this long each (culling, light, craters).
    static constexpr float pieceLength=160;
    template<class LegFn> void eachPiece(const std::vector<V3> &points,LegFn fn) {
        float u=0;
        for(size_t i=0;i+1<points.size();++i) {
            V3 a=points[i],b=points[i+1];float len=length(b-a);
            int pieces=std::max(1,(int)std::ceil(len/pieceLength));
            for(int k=0;k<pieces;++k) {
                V3 pa=a+(b-a)*(k/(float)pieces),pb=a+(b-a)*((k+1)/(float)pieces);
                fn(i,pa,pb,u,k==0,k==pieces-1);
                u+=len/pieces;
            }
        }
    }
    void addRun(int type,const Path &p,float z) {
        V3 mid=p.points[p.points.size()/2];
        const Face &f=faces[p.faces[std::min(p.faces.size()-1,p.faces.size()/2)]];
        float vx=mid.x+f.n.x*120,vy=mid.y+f.n.y*120;
        runs.push_back({type,p.length,mid.x,mid.y,z,vx,vy});
        counts[type]++;lengths[type]+=p.length;
    }

    // ---- Run types ----------------------------------------------------------
    // Ducts at the ceiling joint.
    bool duct(int face,float s,Rng &rng) {
        const Face &f=faces[face];
        float w=rng.range(14,26),h=rng.range(10,18);
        w=std::round(w/2)*2;h=std::round(h/2)*2;
        float top=f.ceil-1,z0=top-h,z1=top;
        if(z0<f.floor+80)return false;
        Path p=walkRun(face,s,rng.range(160,900),z0,z1,w*0.5f+0.5f,w,80,24);
        if(p.length<96)return false;
        occupy(p,z0-1,z1+1);
        float zc=(z0+z1)*0.5f,off=w*0.5f+0.5f;
        auto profile=rectangle(w*0.5f,h*0.5f);
        std::vector<V3> pts=p.points;
        // Ends: into the wall, or a broken end hanging down.
        bool brokenEnd=false;
        {
            const Face &fl=faces[p.faces.back()];
            V3 e1=pts.back();Point d={e1.x-pts[pts.size()-2].x,e1.y-pts[pts.size()-2].y};float dl=std::hypot(d.x,d.y);
            WallHit hit;
            if(dl>1&&rng.chance(0.3f)&&p.length>150&&!firstSolidWall(e1.x,e1.y,zc,d.x/dl,d.y/dl,0,56,hit)&&
               roomAt({e1.x+d.x/dl*40,e1.y+d.y/dl*40},z0-12,z1,80)&&clearAt({e1.x+d.x/dl*40,e1.y+d.y/dl*40},24))brokenEnd=true;
            (void)fl;
        }
        int legs=(int)p.faces.size();
        eachPiece(pts,[&](size_t leg,V3 a,V3 b,float u,bool first,bool lastPiece) {
            e.begin(CK_DUCT);legContext(p,leg);
            const Face &lf=faces[p.faces[std::min<size_t>(leg,legs-1)]];
            V3 dir=normalized(b-a);
            // Overlap at corners so the boxes meet.
            V3 ea=leg>0&&first?a-dir*(w*0.5f):a,eb=leg+2<pts.size()&&lastPiece?b+dir*(w*0.5f):b;
            if(leg==0&&first)ea=a-dir*0.0f;
            e.prism(MT_DUCT,ea,eb,profile,true,worldUp,u);
            // Straps every 48-64 units.
            float len=length(b-a),gap=rng.range(48,64);
            for(float t=gap*0.5f;t<len;t+=gap) {
                V3 c=a+dir*t;V3 side=normalized(cross(worldUp,dir));
                e.box(MT_BRACKET,c,dir*1.0f,side*(w*0.5f+0.5f),worldUp*(h*0.5f+0.5f));
                dripPoint(DRIP_DUCT_SEAM,{c.x,c.y,z0-0.5f},z0,p.faces[std::min<size_t>(leg,legs-1)],w,0); // [personal] pipe drips
            }
            // A grille on the room side now and then.
            if(len>24&&rng.chance(0.3f)) {
                float t=rng.range(10,len-10),gw=std::min(14.0f,len*0.5f),gh=h-4;
                V3 c=a+dir*t+at(lf.n,0)*(w*0.5f+0.45f);
                V3 side=dir*(gw*0.5f),up=worldUp*(gh*0.5f);
                e.quad(MT_GRILLE,c-side+up,c+side+up,c+side-up,c-side-up,0,0,16,0,16,16,0,16);
                grilles.push_back({c,lf.sector,face});
            }
            if(leg==0&&first) {
                // Start: a closed end with a flange collar.
                e.cap(MT_DUCT,a,dir,profile,worldUp);
                e.box(MT_BRACKET,a+dir*1.0f,dir*1.0f,normalized(cross(worldUp,dir))*(w*0.5f+1.2f),worldUp*(h*0.5f+1.2f));
            }
            e.check(a-at(lf.n,0)*(off+1));
            if(leg+2==pts.size()&&lastPiece) {
                const Face &fl=faces[p.faces.back()];
                if(brokenEnd) {
                    V3 d=dir,down=normalized(d*std::cos(0.3f)-worldUp*std::sin(0.3f));
                    V3 c0=b+d*2,c1=c0+down*40;
                    e.prism(MT_DUCT,c0,c1,profile,true,worldUp);
                    e.cap(MT_DARK,c1,down,rectangle(w*0.5f-0.5f,h*0.5f-0.5f),worldUp);
                    dripPoint(DRIP_DUCT_BROKEN,{c1.x,c1.y,c1.z-h*0.5f},c1.z-h*0.5f,-1,w,0); // [personal] pipe drips
                    // Loose cables hanging from the break.
                    for(int k=0;k<2;++k) {
                        V3 top=c1+at(fl.n,0)*((k-0.5f)*w*0.4f)-worldUp*(h*0.3f);
                        float hang=rng.range(10,22);
                        std::vector<V3> cp={top,top-worldUp*(hang*0.5f)+d*1.5f,top-worldUp*hang+d*rng.range(-2.0f,3.0f)};
                        e.tube(MT_CABLE0+(k?2:0),cp,{0.8f,0.8f,0.7f},4);
                    }
                    ++broken;
                } else {
                    e.cap(MT_DUCT,b,dir,profile,worldUp);
                    e.box(MT_BRACKET,b-dir*1.0f,dir*1.0f,normalized(cross(worldUp,dir))*(w*0.5f+1.2f),worldUp*(h*0.5f+1.2f));
                }
            }
            e.end();
        });
        addRun(CK_DUCT,p,zc);
        branchAcross(CK_DUCT,p,z0,z1,w,h,rng);
        return true;
    }
    struct Grille { V3 c;int sector,face; };
    std::vector<Grille> grilles;
    struct PipeEnd { int face;float s,z;Point p; };
    std::vector<PipeEnd> pipeEnds;
    struct Wrap { V3 a,b;float radius;int sector,ref; };
    std::vector<Wrap> wrapCandidates;

    // A crossing straight under the ceiling from a ceiling-hugging run to the
    // opposite wall (ducts, trays).
    void branchAcross(int type,const Path &p,float z0,float z1,float w,float h,Rng &rng) {
        if(!rng.chance(type==CK_DUCT?0.5f:0.4f))return;
        for(int attempt=0;attempt<5;++attempt) {
            size_t leg=(size_t)rng.pick((int)p.faces.size());
            const Face &f=faces[p.faces[leg]];
            float span=p.s1[leg]-p.s0[leg];if(span<w+24)continue;
            float s=p.s0[leg]+rng.range(w*0.5f+8,span-w*0.5f-8);
            Point base=f.pointAt(s);float zc=(z0+z1)*0.5f;
            WallHit hit;
            if(!firstSolidWall(base.x+f.n.x*0.5f,base.y+f.n.y*0.5f,zc,f.n.x,f.n.y,0,480,hit)||hit.t<64||hit.t>460){++crossFails[0];continue;}
            // The far face, and every point on the way.
            int far=-1;
            for(int j=0;j<(int)faces.size();++j)if(faces[j].line==hit.line&&faces[j].side==hit.side){far=j;break;}
            if(far<0){++crossFails[1];continue;}
            const Face &g=faces[far];
            if(g.protect||!g.solidAt(z0,z1)||std::abs(g.n.x*f.n.x+g.n.y*f.n.y+1)>0.25f){++crossFails[2];continue;}
            Point gp={base.x+f.n.x*(hit.t+0.5f),base.y+f.n.y*(hit.t+0.5f)};
            float gs=(gp.x-g.a.x)*g.d.x+(gp.y-g.a.y)*g.d.y;
            if(gs<w||gs>g.length-w||!freeOn(far,gs-w,gs+w,z0,z1)){++crossFails[3];continue;}
            bool ok=true;
            for(float t=w;t<hit.t-w&&ok;t+=16) {
                Point q={base.x+f.n.x*t,base.y+f.n.y*t};
                ok=roomAt(q,z0,z1,80)&&clearAt(q,24);
                // Over doors only above their top: no moving sector under it at all.
                int sq=sectorAt(q.x,q.y);ok=ok&&sq>=0&&!moving[sq];
            }
            if(!ok){++crossFails[4];continue;}
            occupied[far].push_back({gs-w,gs+w,z0-1,z1+1});
            V3 a=at(base,zc),b=at(gp,zc);
            V3 dir=normalized(b-a);
            int pieces=std::max(1,(int)std::ceil(hit.t/128));
            for(int k=0;k<pieces;++k) {
                V3 pa=a+(b-a)*(k/(float)pieces),pb=a+(b-a)*((k+1)/(float)pieces);
                e.begin(type);
                V3 mid=(pa+pb)*0.5f;
                e.sector=lightSector(mid,f.sector);
                e.ref=addRef(k*2<pieces?f:g);
                if(type==CK_DUCT) {
                    e.prism(MT_DUCT,pa,pb,rectangle(w*0.5f,h*0.5f),true,worldUp,k*hit.t/pieces);
                    for(float t=24;t<length(pb-pa);t+=56)e.box(MT_BRACKET,pa+dir*t,dir*1.0f,normalized(cross(worldUp,dir))*(w*0.5f+0.5f),worldUp*(h*0.5f+0.5f));
                } else {
                    trayPiece(pa,pb,w,f.ceil,rng,k*hit.t/pieces);
                }
                e.check(k==0?at(base,zc)-at(f.n,0)*1.0f:k==pieces-1?at(gp,zc)+at(f.n,0)*1.0f:mid);
                e.end();
            }
            ++crossings;
            return;
        }
    }

    // Pipes: one to three stacked along the wall.
    bool pipes(int face,float s,Rng &rng) {
        const Face &f=faces[face];
        int count=rng.chance(0.45f)?1:rng.chance(0.6f)?2:3;
        float r=rng.range(2.0f,count==1?6.5f:4.5f);r=std::round(r*2)/2;
        float spacing=2*r+3;
        float room=f.ceil-f.floor;
        bool high=rng.chance(0.6f)||room<150;
        float top=high?f.ceil-rng.range(3,10):f.floor+rng.range(110.0f,std::max(112.0f,room-24));
        float z1=top,z0=top-spacing*(count-1)-2*r;
        if(z0<f.floor+80||z1>f.ceil-1){z1=f.ceil-3;z0=z1-spacing*(count-1)-2*r;}
        if(z0<f.floor+80)return false;
        float off=2+r;
        Path p=walkRun(face,s,rng.range(128,1100),z0,z1,off,2*r+2,80,24);
        if(p.length<80)return false;
        occupy(p,z0-1,z1+1);
        static const int finishes[]={MT_STEEL,MT_STEEL,MT_GREEN,MT_BLUEGREY,MT_RUST,MT_RUST,MT_COPPER};
        std::vector<int> mats;std::vector<float> radii,heights;
        for(int k=0;k<count;++k) {
            int m=finishes[rng.pick(7)];if(m==MT_COPPER&&r>3.5f)m=MT_STEEL;
            if(gamemode!=commercial&&gameepisode>=2&&rng.chance(0.3f))m=MT_RUST;
            mats.push_back(m);
            float rk=k==0?r:std::max(1.5f,r-rng.range(0.0f,1.5f));
            radii.push_back(rk);heights.push_back(z1-r-k*spacing);
        }
        int sides=r>=3?8:6;
        bool riser=count==1&&f.ceil-z1>6&&rng.chance(0.45f);
        int legs=(int)p.faces.size();
        float flangeGap=rng.range(96,160),strapGap=rng.range(40,64);
        std::vector<std::vector<V3>> lines(count);
        for(int k=0;k<count;++k)lines[k]=offsetPoints(faces,p,2+radii[k],heights[k]);
        // One chunk per piece of the first line; the stack's other lines follow its pieces.
        size_t pieceIndex=0;
        for(size_t leg=0;leg+1<lines[0].size();++leg) {
            V3 a0=lines[0][leg],b0=lines[0][leg+1];float len=length(b0-a0);
            int pieces=std::max(1,(int)std::ceil(len/pieceLength));
            const Face &lf=faces[p.faces[std::min<size_t>(leg,legs-1)]];
            V3 nIn=at(lf.n,0);
            for(int pc=0;pc<pieces;++pc,++pieceIndex) {
                e.begin(CK_PIPE);legContext(p,leg);
                float t0=pc/(float)pieces,t1=(pc+1)/(float)pieces;
                for(int k=0;k<count;++k) {
                    V3 a=lines[k][leg]+(lines[k][leg+1]-lines[k][leg])*t0,b=lines[k][leg]+(lines[k][leg+1]-lines[k][leg])*t1;
                    V3 dir=normalized(b-a);
                    V3 ea=a,eb=b;
                    if(leg>0&&pc==0)ea=a-dir*radii[k];
                    if(leg+2<lines[k].size()&&pc==pieces-1)eb=b+dir*radii[k];
                    e.prism(mats[k],ea,eb,octagon(radii[k],sides),true,nIn,len*t0);
                    // Elbow collar at the corner.
                    if(leg>0&&pc==0)e.prism(MT_BRACKET,a-dir*1.5f,a+dir*1.5f,octagon(radii[k]+0.75f,sides),true,nIn);
                    // Flanges.
                    float plen=length(b-a);
                    for(float t=std::fmod(flangeGap-std::fmod(len*t0,flangeGap),flangeGap);t<plen;t+=flangeGap)
                        if(t>4&&t<plen-4) {
                            e.prism(MT_BRACKET,a+dir*(t-1.2f),a+dir*(t+1.2f),octagon(radii[k]+0.8f,sides),true,nIn);
                            V3 j=a+dir*t; // [personal] pipe drips: joints of the lowest pipe
                            if(k==count-1)dripPoint(DRIP_PIPE_FLANGE,{j.x,j.y,j.z-radii[k]-0.8f},z0,p.faces[std::min<size_t>(leg,legs-1)],radii[k],mats[k]==MT_RUST||mats[k]==MT_COPPER);
                        }
                    // A valve on the top pipe now and then.
                    if(k==0&&plen>40&&rng.chance(0.12f)) {
                        V3 c=a+dir*rng.range(12,plen-12);
                        V3 out=c+nIn*(radii[k]+4);
                        e.box(MT_BRACKET,(c+out)*0.5f,nIn*((radii[k]+4)*0.5f),dir*0.7f,worldUp*0.7f);
                        float ring=3.5f;
                        for(int q=0;q<4;++q) {
                            V3 ax=q<2?dir:worldUp,ay=q<2?worldUp:dir;float sg=(q&1)?1.0f:-1.0f;
                            e.box(MT_VALVE,out+ay*(ring*sg),ax*ring,ay*0.6f,nIn*0.6f);
                        }
                        e.box(MT_VALVE,out,dir*ring,worldUp*0.5f,nIn*0.5f);
                        ++valves;
                        dripPoint(DRIP_PIPE_VALVE,{out.x,out.y,out.z-ring-0.6f},z0,p.faces[std::min<size_t>(leg,legs-1)],radii[k],mats[k]==MT_RUST||mats[k]==MT_COPPER); // [personal] pipe drips
                    }
                }
                // Brackets and a wall strap holding the stack.
                V3 a=a0+(b0-a0)*t0,b=a0+(b0-a0)*t1;V3 dir=normalized(b-a);float plen=length(b-a);
                for(float t=std::fmod(strapGap-std::fmod(len*t0,strapGap),strapGap);t<plen;t+=strapGap) {
                    if(t<3||t>plen-3)continue;
                    V3 wallPoint=a+dir*t-nIn*(2+r);
                    float zt=heights[0]+radii[0]+1,zb=heights[count-1]-radii[count-1]-1;
                    e.box(MT_BRACKET,{wallPoint.x+nIn.x*0.5f,wallPoint.y+nIn.y*0.5f,(zt+zb)*0.5f},dir*2.0f,nIn*0.5f,worldUp*((zt-zb)*0.5f+1));
                    for(int k=0;k<count;++k) {
                        V3 c={wallPoint.x,wallPoint.y,heights[k]-radii[k]-0.5f};
                        e.box(MT_BRACKET,c+nIn*((2+2*radii[k])*0.5f),nIn*((2+2*radii[k])*0.5f),dir*1.0f,worldUp*0.5f);
                    }
                    e.check({wallPoint.x-nIn.x,wallPoint.y-nIn.y,heights[0]});
                }
                wrapCandidates.push_back({a,b,radii[0],lf.sector,e.ref});
                // Ends.
                bool startEnd=leg==0&&pc==0,finish=leg+2==lines[0].size()&&pc==pieces-1;
                for(int which=0;which<2;++which) {
                    if(!(which==0?startEnd:finish))continue;
                    const Face &ef=faces[p.faces[which==0?0:legs-1]];V3 en=at(ef.n,0);
                    for(int k=0;k<count;++k) {
                        V3 end=which==0?lines[k].front():lines[k].back();
                        V3 along=which==0?normalized(lines[k][1]-lines[k][0]):normalized(lines[k].back()-lines[k][lines[k].size()-2]);
                        if(riser&&k==0&&which==1) {
                            V3 topPoint={end.x,end.y,ef.ceil+1};
                            e.prism(mats[k],end-worldUp*radii[k],topPoint,octagon(radii[k],sides),true,en);
                            e.prism(MT_BRACKET,end-worldUp*1.2f,end+worldUp*1.2f,octagon(radii[k]+0.8f,sides),true,en);
                            e.box(MT_BRACKET,{end.x,end.y,ef.ceil-0.5f},along*(radii[k]+2),en*(radii[k]+2),worldUp*0.5f);
                        } else {
                            // Elbow into the wall with a flange on it.
                            V3 outward=which==0?along*-1.0f:along;
                            e.prism(mats[k],end,end+outward*radii[k],octagon(radii[k],sides),true,en);
                            V3 bend=end+outward*radii[k]*0.0f;
                            e.prism(mats[k],bend+en*radii[k],bend-en*(2+radii[k]+1),octagon(radii[k],sides),true,along);
                            e.prism(MT_BRACKET,end-en*(2+radii[k]-0.6f),end-en*(2+radii[k]+0.4f),octagon(radii[k]+1.8f,sides),true,along);
                            if(k==count-1)dripPoint(DRIP_PIPE_ELBOW,{end.x,end.y,end.z-radii[k]},z0,p.faces[which==0?0:legs-1],radii[k],mats[k]==MT_RUST||mats[k]==MT_COPPER); // [personal] pipe drips
                            if(k==0)pipeEnds.push_back({p.faces[which==0?0:legs-1],which==0?p.s0[0]:p.s1[legs-1],heights[k],{end.x-en.x*(2+radii[k]),end.y-en.y*(2+radii[k])}});
                        }
                    }
                }
                e.end();
            }
        }
        addRun(CK_PIPE,p,(z0+z1)*0.5f);
        return true;
    }
    // Thin conduits in parallel with junction boxes.
    bool conduits(int face,float s,Rng &rng) {
        const Face &f=faces[face];
        int count=1+rng.pick(4);float r=1.25f,spacing=3.5f;
        float z1=f.ceil-rng.range(5,22),z0=z1-spacing*(count-1)-2*r;
        if(z0<f.floor+80)return false;
        Path p=walkRun(face,s,rng.range(128,800),z0-3,z1+3,1+r,6,80,24);
        if(p.length<64)return false;
        occupy(p,z0-4,z1+4);
        std::vector<std::vector<V3>> lines(count);
        for(int k=0;k<count;++k)lines[k]=offsetPoints(faces,p,1+r,z1-r-k*spacing);
        float boxGap=rng.range(128,200),clipGap=32;float u=0;
        int legs=(int)p.faces.size();
        for(size_t leg=0;leg+1<lines[0].size();++leg) {
            float len=length(lines[0][leg+1]-lines[0][leg]);
            int pieces=std::max(1,(int)std::ceil(len/pieceLength));
            const Face &lf=faces[p.faces[std::min<size_t>(leg,legs-1)]];V3 nIn=at(lf.n,0);
            for(int pc=0;pc<pieces;++pc) {
                e.begin(CK_CONDUIT);legContext(p,leg);
                float t0=pc/(float)pieces,t1=(pc+1)/(float)pieces;
                for(int k=0;k<count;++k) {
                    V3 a=lines[k][leg]+(lines[k][leg+1]-lines[k][leg])*t0,b=lines[k][leg]+(lines[k][leg+1]-lines[k][leg])*t1;
                    V3 dir=normalized(b-a);
                    V3 ea=leg>0&&pc==0?a-dir*r:a,eb=leg+2<lines[k].size()&&pc==pieces-1?b+dir*r:b;
                    e.prism(MT_CONDUIT,ea,eb,rectangle(r,r),true,worldUp,u+len*t0);
                }
                V3 a=lines[0][leg]+(lines[0][leg+1]-lines[0][leg])*t0,b=lines[0][leg]+(lines[0][leg+1]-lines[0][leg])*t1;
                V3 dir=normalized(b-a);float plen=length(b-a);
                float zt=z1+0.5f,zb=z0-0.5f;
                for(float t=clipGap*0.5f;t<plen;t+=clipGap) {
                    V3 c=a+dir*t;V3 w={c.x-nIn.x*(1+r),c.y-nIn.y*(1+r),(zt+zb)*0.5f};
                    e.box(MT_BRACKET,w+nIn*(r+1.25f),nIn*(r+1.25f),dir*0.75f,worldUp*((zt-zb)*0.5f+0.5f));
                }
                for(float t=std::fmod(boxGap-std::fmod(u+len*t0,boxGap),boxGap);t<plen;t+=boxGap) {
                    if(t<6||t>plen-6)continue;
                    V3 c=a+dir*t;V3 w={c.x-nIn.x*(1+r),c.y-nIn.y*(1+r),(zt+zb)*0.5f};
                    float bh=(zt-zb)*0.5f+3;
                    e.box(MT_JBOX,w+nIn*(r+1.75f),nIn*(r+1.75f),dir*5.0f,worldUp*bh);
                    e.check(w-nIn*1.0f);++boxes;
                }
                // Ends: a junction box on the wall.
                for(int which=0;which<2;++which) {
                    bool here=which==0?(leg==0&&pc==0):(leg+2==lines[0].size()&&pc==pieces-1);
                    if(!here)continue;
                    V3 end=which==0?a:b;const Face &ef=faces[p.faces[which==0?0:legs-1]];V3 en=at(ef.n,0);
                    V3 w={end.x-en.x*(1+r),end.y-en.y*(1+r),(zt+zb)*0.5f};
                    e.box(MT_JBOX,w+en*(r+1.75f),en*(r+1.75f),dir*5.0f,worldUp*((zt-zb)*0.5f+3));++boxes;
                }
                e.end();
            }
            u+=len;
        }
        addRun(CK_CONDUIT,p,(z0+z1)*0.5f);
        return true;
    }
    // Cable bundles sagging between clips.
    bool cables(int face,float s,Rng &rng) {
        const Face &f=faces[face];
        int count=2+rng.pick(3);
        float clip=f.ceil-rng.range(3,9);
        float sagMax=6;
        float z0=clip-sagMax-2,z1=clip+1.5f;
        if(z0<f.floor+80)return false;
        Path p=walkRun(face,s,rng.range(96,512),z0,z1,4,6,80,24);
        if(p.length<64)return false;
        occupy(p,z0-1,z1+1);
        float gap=rng.range(34,48);
        std::vector<int> mats;std::vector<float> sags,offs,radii;
        for(int k=0;k<count;++k) {
            float c=rng.unit();
            mats.push_back(c<0.55f?MT_CABLE0:c<0.75f?MT_CABLE1:c<0.85f?MT_CABLE2:c<0.93f?MT_CABLE3:MT_CABLE4);
            sags.push_back(rng.range(2.0f,sagMax));offs.push_back(1.5f+k*1.7f);radii.push_back(rng.range(0.6f,1.0f));
        }
        int legs=(int)p.faces.size();
        std::vector<std::vector<V3>> lines(count);
        for(int k=0;k<count;++k)lines[k]=offsetPoints(faces,p,offs[k],clip-(k&1)*1.2f);
        for(size_t leg=0;leg+1<lines[0].size();++leg) {
            const Face &lf=faces[p.faces[std::min<size_t>(leg,legs-1)]];V3 nIn=at(lf.n,0);
            float len=length(lines[0][leg+1]-lines[0][leg]);
            int spans=std::max(1,(int)std::round(len/gap));
            int perChunk=std::max(1,(int)(pieceLength/gap));
            for(int s0=0;s0<spans;s0+=perChunk) {
                e.begin(CK_CABLE);legContext(p,leg);
                for(int sp=s0;sp<std::min(spans,s0+perChunk);++sp) {
                    float t0=sp/(float)spans,t1=(sp+1)/(float)spans;
                    for(int k=0;k<count;++k) {
                        V3 a=lines[k][leg]+(lines[k][leg+1]-lines[k][leg])*t0,b=lines[k][leg]+(lines[k][leg+1]-lines[k][leg])*t1;
                        std::vector<V3> pts;std::vector<float> rs;
                        float sag=sags[k]*std::min(1.0f,length(b-a)/40);
                        for(int q=0;q<=4;++q){float t=q/4.0f;pts.push_back(a+(b-a)*t-worldUp*(sag*4*t*(1-t)));rs.push_back(radii[k]);}
                        e.tube(mats[k],pts,rs,4);
                    }
                    // The clip at the span's start.
                    V3 c=lines[0][leg]+(lines[0][leg+1]-lines[0][leg])*t0;V3 dir=normalized(lines[0][leg+1]-lines[0][leg]);
                    float depth=offs[count-1]+1.5f;
                    V3 w={c.x-nIn.x*offs[0],c.y-nIn.y*offs[0],clip-0.6f};
                    e.box(MT_BRACKET,w+nIn*(depth*0.5f),nIn*(depth*0.5f),dir*0.8f,worldUp*2.2f);
                    if(sp==0)e.check(w-nIn*1.0f);
                }
                e.end();
            }
        }
        addRun(CK_CABLE,p,clip);
        return true;
    }
    // A tray piece: perforated U channel, cables in it, L brackets, rods.
    void trayPiece(V3 a,V3 b,float w,float ceil,Rng &rng,float u) {
        V3 dir=normalized(b-a);float len=length(b-a);
        const float lip=3;
        e.prism(MT_TRAY,a,b,{{-w*0.5f,lip},{-w*0.5f,0},{w*0.5f,0},{w*0.5f,lip}},false,worldUp,u);
        V3 side=normalized(cross(worldUp,dir));
        for(int k=0;k<3;++k) {
            V3 o=side*((k-1)*w*0.28f)+worldUp*1.0f;
            e.prism(k==1?MT_CABLE1:MT_CABLE0,a+o,b+o,rectangle(0.9f,0.9f),true,worldUp,u);
        }
        for(float t=20;t<len;t+=48) {
            V3 c=a+dir*t;
            e.box(MT_BRACKET,c-worldUp*0.75f,side*(w*0.5f+1),dir*1.0f,worldUp*0.75f);
            float rod=ceil-c.z;
            if(rod>1&&rod<48) for(float sg:{-1.0f,1.0f}) {
                V3 r0=c+side*(sg*(w*0.5f+0.5f));
                e.box(MT_BRACKET,{r0.x,r0.y,c.z+rod*0.5f},side*0.5f,dir*0.5f,worldUp*(rod*0.5f));
            }
        }
        (void)rng;
    }
    bool tray(int face,float s,Rng &rng) {
        const Face &f=faces[face];
        float w=rng.range(12,16);w=std::round(w);
        float zb=f.ceil-rng.range(10,22),z0=zb-1.5f,z1=zb+3;
        if(z0<f.floor+80)return false;
        float off=1+w*0.5f;
        Path p=walkRun(face,s,rng.range(128,700),z0,z1,off,w+1,80,24);
        if(p.length<96)return false;
        occupy(p,z0-1,z1+1);
        int legs=(int)p.faces.size();
        eachPiece(p.points,[&](size_t leg,V3 a,V3 b,float u,bool first,bool lastPiece) {
            e.begin(CK_TRAY);legContext(p,leg);
            const Face &lf=faces[p.faces[std::min<size_t>(leg,legs-1)]];
            V3 dir=normalized(b-a);
            V3 ea=leg>0&&first?a-dir*(w*0.5f):a,eb=leg+2<p.points.size()&&lastPiece?b+dir*(w*0.5f):b;
            V3 base={0,0,zb-(z0+z1)*0.5f};
            trayPiece(ea+base,eb+base,w,lf.ceil,rng,u);
            // Wall brackets.
            V3 nIn=at(lf.n,0);
            for(float t=10;t<length(b-a);t+=48) {
                V3 c=a+dir*t+base;V3 wp=c-nIn*off;
                e.box(MT_BRACKET,{wp.x+nIn.x*0.5f,wp.y+nIn.y*0.5f,zb-3},nIn*0.5f,dir*1.5f,worldUp*3.0f);
            }
            e.check(a-nIn*(off+1)+base);
            e.end();
        });
        addRun(CK_TRAY,p,zb);
        branchAcross(CK_TRAY,p,z0,z1,w,4,rng);
        return true;
    }

    // ---- Organic growths ----------------------------------------------------
    void tendrilTube(int mat,const std::vector<V3> &pts,const std::vector<float> &rs) {
        e.tube(mat,pts,rs,rs[0]>2.5f?5:4);
        for(size_t i=0;i+1<pts.size();++i)tendrilLength+=length(pts[i+1]-pts[i]);
    }
    // A creeper along the wall/ceiling joint (or lower on the wall), from
    // face at s: meandering, tapering, branching, with nodes.
    bool creeper(int face,float s,float zStart,Rng &rng,float g) {
        const Face &f=faces[face];
        float r0=rng.range(2.0f,4.5f)*(0.7f+0.5f*g);
        float band=rng.range(16,48);
        float z1=std::min(f.ceil-0.5f,zStart+band*0.3f),z0=std::max(f.floor+56,z1-band);
        if(z1-z0<6)return false;
        Path p=walk(face,s,rng.range(64,320)*(0.6f+0.6f*g),z0,z1,r0*0.5f,r0,56,16);
        if(p.length<40)return false;
        occupy(p,z0,z1);
        // Sample the path every 6 units.
        std::vector<V3> pts;std::vector<float> rs;std::vector<int> legOf;
        float ph1=rng.range(0,6.28f),ph2=rng.range(0,6.28f),l1=rng.range(18,40),l2=rng.range(7,13);
        float total=p.length,acc=0;
        for(size_t i=0;i+1<p.points.size();++i) {
            V3 a=p.points[i],b=p.points[i+1];float len=length(b-a);
            int steps=std::max(1,(int)(len/9));
            for(int k=(i==0?0:1);k<=steps;++k) {
                float t=k/(float)steps,sAt=acc+len*t,u=sAt/std::max(1.0f,total);
                V3 q=a+(b-a)*t;
                float zc=(z0+z1)*0.5f+(z1-z0)*0.5f*(0.7f*std::sin(sAt/l1+ph1)+0.3f*std::sin(sAt/l2+ph2));
                float r=r0*std::pow(std::max(0.0f,1-u),0.6f)+0.35f;
                const Face &lf=faces[p.faces[std::min(i,p.faces.size()-1)]];
                float out=r*(0.5f+0.35f*std::sin(sAt/9+ph2))-r0*0.5f;
                q=q+at(lf.n,0)*out;q.z=std::clamp(zc,z0+r,z1-r);
                pts.push_back(q);rs.push_back(r);legOf.push_back((int)i);
            }
            acc+=len;
        }
        if(pts.size()<3)return false;
        int mat=rng.chance(0.6f)?MT_FLESH:rng.chance(0.5f)?MT_FLESHDARK:MT_SINEW;
        // Chunks along the creeper.
        size_t per=24;
        for(size_t c0=0;c0+1<pts.size();c0+=per) {
            size_t c1=std::min(pts.size()-1,c0+per);
            e.begin(CK_GROWTH);legContext(p,(size_t)legOf[c0]);
            std::vector<V3> sub(pts.begin()+c0,pts.begin()+c1+1);std::vector<float> rsub(rs.begin()+c0,rs.begin()+c1+1);
            tendrilTube(mat,sub,rsub);
            if(c0==0){e.blob(MT_NODE,pts[0],r0*1.7f,rng.next(),at(faces[p.faces[0]].n,0),0.6f);++nodes;
                dripPoint(DRIP_GROWTH_NODE,pts[0]-worldUp*(r0*1.2f),pts[0].z-r0*1.7f,p.faces[0],r0,0);} // [personal] pipe drips
            // Nodes and branches along this stretch.
            for(size_t i=c0+2;i<c1;++i) {
                if(rng.chance(0.06f*(0.5f+g))){e.blob(MT_NODE,pts[i],rs[i]*1.6f+1.2f,rng.next(),at(faces[p.faces[std::min<size_t>(legOf[i],p.faces.size()-1)]].n,0),0.7f);++nodes;
                    dripPoint(DRIP_GROWTH_NODE,pts[i]-worldUp*(rs[i]*1.3f+1.0f),pts[i].z-rs[i]*1.6f-1.2f,p.faces[std::min<size_t>(legOf[i],p.faces.size()-1)],rs[i],0);} // [personal] pipe drips
                if(rs[i]>1.2f&&rng.chance(0.05f*(0.5f+g))) {
                    const Face &lf=faces[p.faces[std::min<size_t>(legOf[i],p.faces.size()-1)]];
                    float dirAlong=rng.chance(0.5f)?1.0f:-1.0f,angle=rng.range(0.6f,1.3f),len=rng.range(14,48);
                    std::vector<V3> bp;std::vector<float> br;
                    V3 q=pts[i];float rb=rs[i]*0.7f;
                    bool ok=true;
                    for(float t=0;t<=len&&ok;t+=5) {
                        V3 step=at(lf.d,0)*(dirAlong*std::cos(angle)*5)-worldUp*(std::sin(angle)*5);
                        if(t>0)q=q+step;
                        angle+=rng.range(-0.25f,0.25f);
                        float sAlong=(q.x-lf.a.x)*lf.d.x+(q.y-lf.a.y)*lf.d.y;
                        if(sAlong<2||sAlong>lf.length-2||q.z<lf.floor+48||!lf.solidAt(q.z-rb,q.z+rb))ok=false;
                        else {bp.push_back(q);br.push_back(rb*(1-t/len)+0.3f);}
                    }
                    if(bp.size()>=3){tendrilTube(mat==MT_SINEW?MT_FLESH:MT_SINEW,bp,br);}
                }
            }
            e.check(pts[c0]-at(faces[p.faces[std::min<size_t>(legOf[c0],p.faces.size()-1)]].n,0)*(r0+1));
            e.end();
        }
        ++tendrils;
        {const Face &f0=faces[p.faces[0]];V3 m=pts[pts.size()/2];runs.push_back({CK_GROWTH,p.length,m.x,m.y,m.z,m.x+f0.n.x*110,m.y+f0.n.y*110});}
        return true;
    }
    // Tendrils wrapping round a pipe or duct piece.
    void wrap(const Wrap &w,Rng &rng,float g) {
        V3 axis=w.b-w.a;float len=length(axis);if(len<24)return;
        V3 dir=axis*(1/len);
        float span=std::min(len-4,rng.range(32,140));float start=rng.range(2,len-span-2+0.01f);
        float rt=rng.range(1.0f,2.0f)*(0.7f+0.5f*g),R=w.radius+rt*0.7f,pitch=rng.range(18,34),phase=rng.range(0,6.28f);
        V3 side=normalized(cross(worldUp,dir)),up=cross(dir,side);
        std::vector<V3> pts;std::vector<float> rs;
        for(float t=0;t<=span;t+=3.5f) {
            float a=phase+6.2831853f*t/pitch,u=t/span;
            V3 c=w.a+dir*(start+t);
            pts.push_back(c+side*(std::cos(a)*R)+up*(std::sin(a)*R));
            rs.push_back(rt*std::min(1.0f,std::min(u,1-u)*5)+0.3f);
        }
        e.begin(CK_GROWTH);e.sector=w.sector;e.ref=w.ref;
        tendrilTube(MT_SINEW,pts,rs);
        if(rng.chance(0.6f)){V3 c=pts[pts.size()/2];e.blob(MT_NODE,c,rt*2+1.5f,rng.next());++nodes;}
        e.check(w.a+dir*(start+span*0.5f));
        e.end();
        ++wraps;
    }
    // A tendril hanging from a ceiling point.
    bool hang(V3 top,int sector,Rng &rng,float g) {
        const sector_t &sec=sectors[sector];
        float room=ceilOf(&sec)-floorOf(&sec);
        float len=std::min(rng.range(14,44)*(0.7f+0.5f*g),room-92);
        if(len<8)return false;
        float r0=rng.range(1.6f,3.2f);
        V3 swing={rng.range(-1.0f,1.0f),rng.range(-1.0f,1.0f),0};
        std::vector<V3> pts;std::vector<float> rs;
        for(float t=0;t<=len;t+=6) {
            float u=t/len;
            pts.push_back(top-worldUp*t+swing*(6*u*u));
            rs.push_back(r0*(1-u)+0.3f);
        }
        e.begin(CK_GROWTH);e.sector=sector;e.ref=-1;
        tendrilTube(rng.chance(0.5f)?MT_FLESH:MT_SINEW,pts,rs);
        e.blob(MT_NODE,top,r0*2.2f,rng.next(),worldUp,0.45f);++nodes;
        if(rng.chance(0.4f)){e.blob(MT_NODE,pts.back(),1.4f,rng.next());++nodes;}
        dripPoint(DRIP_GROWTH_TIP,pts.back()-worldUp*(rs.back()+0.5f),pts.back().z,-1,r0,0); // [personal] pipe drips
        e.check(top+worldUp*1.0f);
        e.end();
        ++hanging;
        return true;
    }

    void build() {
        int lump=mapLump();
        seed=mapHash(lump);
        analyse(lump);
        // Tech runs: faces visited in hashed order.
        std::vector<int> order(faces.size());
        for(size_t i=0;i<faces.size();++i)order[i]=(int)i;
        std::sort(order.begin(),order.end(),[&](int a,int b){return hash32(seed^(uint32_t)a*0x9e3779b9u)<hash32(seed^(uint32_t)b*0x9e3779b9u);});
        int cap=(int)std::lround(10+45*amount);float lengthCap=2500+9000*amount;
        float laid=0;int runCount=0;
        if(amount>0)for(int fi:order) {
            if(runCount>=cap||laid>=lengthCap)break;
            const Face &f=faces[fi];
            if(f.protect||!usable[f.sector]||f.length<32)continue;
            float t=tech[f.sector],c=corrupt[f.sector];
            char cls=f.classAt(f.ceil-8);
            float affinity=cls=='C'||cls=='P'?1.6f:cls=='T'||cls=='M'||cls=='X'?1.2f:cls=='O'||cls=='W'?0.75f:cls=='K'?0.35f:cls=='H'||cls=='G'||cls=='F'||cls=='R'?0.2f:0.8f;
            Rng rng{hash32(seed^(uint32_t)fi*0x85ebca6bu^0x2545f491u)};
            // Narrow passages: across the face, a wall within 160.
            Point mid=f.pointAt(f.length*0.5f);WallHit hit;
            bool narrow=firstSolidWall(mid.x+f.n.x,mid.y+f.n.y,(f.floor+f.ceil)*0.5f,f.n.x,f.n.y,0,176,hit)&&hit.t<160;
            float chance=0.34f*amount*std::clamp((t-0.15f)*2.0f,0.0f,1.0f)*affinity*(narrow?1.6f:1.0f)*(1+machine[f.sector])*(1-0.65f*c)*std::min(1.0f,f.length/128);
            if(!rng.chance(chance))continue;
            float s=rng.range(4.0f,std::max(4.5f,f.length*0.5f));
            float room=f.ceil-f.floor;
            // Type by context.
            float w[5]; // duct, pipe, conduit, cable, tray
            if(narrow){w[0]=0.10f;w[1]=0.28f;w[2]=0.25f;w[3]=0.27f;w[4]=0.10f;}
            else {w[0]=room>=144?0.32f:0.08f;w[1]=0.32f;w[2]=0.12f;w[3]=0.10f;w[4]=0.14f;}
            if(cls=='C'){w[2]*=1.6f;w[3]*=2.0f;w[4]*=1.6f;}
            if(cls=='P'||cls=='M'){w[1]*=1.8f;}
            if(gamemode!=commercial&&gameepisode>=2){w[1]*=1.4f;w[3]*=0.6f;}
            float sum=w[0]+w[1]+w[2]+w[3]+w[4],u=rng.unit()*sum;int type=0;
            for(float acc=w[0];type<4&&u>=acc;acc+=w[++type]){}
            size_t before=runs.size();
            bool ok=false;
            for(int attempt=0;attempt<2&&!ok;++attempt) {
                int tt=attempt==0?type:(type+1+rng.pick(4))%5;
                switch(tt) {
                case 0: ok=duct(fi,s,rng);break;
                case 1: ok=pipes(fi,s,rng);break;
                case 2: ok=conduits(fi,s,rng);break;
                case 3: ok=cables(fi,s,rng);break;
                default: ok=tray(fi,s,rng);break;
                }
            }
            if(ok&&runs.size()>before){++runCount;laid+=runs.back().length;}
        }
        // Organic growth.
        if(growth&&growthAmount>0) {
            int growthCap=(int)std::lround(16+44*growthAmount);
            for(int fi:order) {
                if(tendrils>=growthCap)break;
                const Face &f=faces[fi];
                if(f.protect||!usable[f.sector]||f.length<24)continue;
                float g=growthAt(f.sector);if(g<=0)continue;
                Rng rng{hash32(seed^(uint32_t)fi*0xc2b2ae35u^0x68e31da4u)};
                float chance=0.22f*growthAmount*g*std::min(1.5f,f.length/96);
                if(!rng.chance(chance))continue;
                float s=rng.range(2.0f,std::max(2.5f,f.length-24));
                // Mostly from the ceiling joint; some lower on the wall (cracks).
                float zStart=rng.chance(0.7f)?f.ceil-1:rng.range(f.floor+72,std::max(f.floor+73,f.ceil-16));
                creeper(fi,s,zStart,rng,g);
            }
            // Wrapping round tech in mixed zones.
            for(size_t i=0;i<wrapCandidates.size();++i) {
                const Wrap &w=wrapCandidates[i];float g=growthAt(w.sector);if(g<=0)continue;
                Rng rng{hash32(seed^(uint32_t)i*0x27d4eb2fu^0x165667b1u)};
                if(rng.chance(0.45f*growthAmount*g))wrap(w,rng,g);
            }
            // Spilling out of grilles: tendrils hanging from the vent.
            for(size_t i=0;i<grilles.size();++i) {
                const Grille &gr=grilles[i];float g=growthAt(gr.sector);if(g<=0)continue;
                Rng rng{hash32(seed^(uint32_t)i*0x3c6ef372u)};
                if(!rng.chance(0.6f*growthAmount*g))continue;
                int n=1+rng.pick(3);
                for(int k=0;k<n;++k) {
                    V3 top=gr.c+V3{rng.range(-4.0f,4.0f),rng.range(-4.0f,4.0f),rng.range(-2.0f,2.0f)};
                    if(hang(top,gr.sector,rng,g*0.7f))++spills;
                }
            }
            // Creeping out of pipe ends at the wall.
            for(size_t i=0;i<pipeEnds.size();++i) {
                const PipeEnd &pe=pipeEnds[i];const Face &f=faces[pe.face];float g=growthAt(f.sector);if(g<=0)continue;
                Rng rng{hash32(seed^(uint32_t)i*0x1b873593u^0x7feb352du)};
                if(!rng.chance(0.5f*growthAmount*g))continue;
                if(creeper(pe.face,std::clamp(pe.s,2.0f,f.length-2),pe.z+4,rng,g))++spills;
            }
            // Hanging from corrupted ceilings.
            for(int s=0;s<numsectors;++s) {
                float g=growthAt(s);
                if(g<0.3f||!usable[s]||ceilOf(&sectors[s])-floorOf(&sectors[s])<112||(size_t)s>=sectorFloors.size())continue;
                float area=0;
                for(int leaf:sectorFloors[s]){const auto &b=floorBounds[leaf];area+=(b[2]-b[0])*(b[3]-b[1]);}
                Rng rng{hash32(seed^(uint32_t)s*0x9e3779b1u^0x5bd1e995u)};
                int want=std::min(4,(int)(area/50000*g*growthAmount+rng.unit()));
                for(int k=0,tries=0;k<want&&tries<want*4;++tries) {
                    const auto &b=floorBounds[sectorFloors[s][rng.pick((int)sectorFloors[s].size())]];
                    Point p={rng.range(b[0],b[2]),rng.range(b[1],b[3])};
                    if(sectorAt(p.x,p.y)!=s||!clearAt(p,48))continue;
                    WallHit hit;bool nearWall=false;
                    for(int q=0;q<4&&!nearWall;++q){float a=q*1.5708f;nearWall=firstSolidWall(p.x,p.y,ceilOf(&sectors[s])-4,std::cos(a),std::sin(a),0,12,hit);}
                    if(nearWall)continue;
                    if(hang({p.x,p.y,ceilOf(&sectors[s])+0.5f},s,rng,g))++k;
                }
            }
        }
    }
};

int settingsKey() {
    int a=settings.infrastructure?1+(int)std::lround(std::clamp(settings.infrastructureAmount,0.0f,2.0f)*100):0;
    int b=settings.organicGrowth?1+(int)std::lround(std::clamp(settings.organicGrowthAmount,0.0f,2.0f)*100):0;
    return a*1000+b;
}
void build() {
    chunks.clear();bakeRefs.clear();bakeKey=~0u;hiddenRevision=~0u;
    dripPoints.clear();++dripSerial; // [personal] pipe drips
    if((!settings.infrastructure&&!settings.organicGrowth)||numsectors<=0)return;
    Builder b;
    b.amount=settings.infrastructure?std::clamp(settings.infrastructureAmount,0.0f,2.0f):0;
    b.growth=settings.organicGrowth!=0;b.growthAmount=std::clamp(settings.organicGrowthAmount,0.0f,2.0f);
    uint64_t start=SDL_GetTicksNS();
    b.build();
    // [personal] pipe drips: keep wall-mounted candidates with nothing else
    // on their wall below them (drops would fall through it).
    dripPoints.erase(std::remove_if(dripPoints.begin(),dripPoints.end(),[&](const InfraDripPoint &d) {
        if(d.chunk<0||d.chunk>=(int)chunks.size())return true;
        return d.face>=0&&!b.freeOn(d.face,d.along-4,d.along+4,b.faces[d.face].floor-1,d.clearFrom-5);  // freeOn pads by 2: stay clear of the run itself
    }),dripPoints.end());
    size_t vertices=0;for(const Chunk &c:chunks)for(const Part &p:c.parts)vertices+=p.vertices.size();
    float mapCorrupt=0;for(float c:b.corrupt)mapCorrupt+=c;mapCorrupt/=std::max(1,numsectors);
    if(M_CheckParm((char*)"-infrastructurelog")) {
        fprintf(stderr,"  infrastructure walk stops: face %d clearance %d occupied %d corner %d miter %d blocked %d (guards %d room %d); crossings fail: ray %d face %d facing %d spot %d path %d\n",b.fails[0],b.fails[1],b.fails[2],b.fails[3],b.fails[4],b.fails[5],b.fails[6],b.fails[7],b.crossFails[0],b.crossFails[1],b.crossFails[2],b.crossFails[3],b.crossFails[4]);
        static const char *names[]={"duct","pipe","conduit","cable","tray","creeper"};
        for(const Run &r:b.runs) {
            int s=sectorAt(r.vx,r.vy);float eye=(s>=0&&s<numsectors?floorOf(&sectors[s]):0)+41;
            float angle=std::atan2(r.y-r.vy,r.x-r.vx)*180/doomPi,pitch=std::atan2(r.z-eye,std::hypot(r.x-r.vx,r.y-r.vy))*180/doomPi;
            fprintf(stderr,"  infrastructure %s length %.0f at %.0f %.0f %.0f view %.0f %.0f %.0f %.0f\n",names[r.type],r.length,r.x,r.y,r.z,r.vx,r.vy,angle,pitch);
        }
    }
    fprintf(stderr,"3D infrastructure: map hash %08x, corruption %.2f; ducts %d (%.0f u), pipes %d (%.0f u, %d valves), conduits %d (%.0f u, %d boxes), "
        "cables %d (%.0f u), trays %d (%.0f u), crossings %d, broken %d; growth: creepers %d (%.0f u of tendril), wraps %d, hanging %d, spills %d, nodes %d; "
        "%zu chunks, %zu vertices, %.1f ms\n",
        b.seed,mapCorrupt,b.counts[CK_DUCT],b.lengths[CK_DUCT],b.counts[CK_PIPE],b.lengths[CK_PIPE],b.valves,b.counts[CK_CONDUIT],b.lengths[CK_CONDUIT],b.boxes,
        b.counts[CK_CABLE],b.lengths[CK_CABLE],b.counts[CK_TRAY],b.lengths[CK_TRAY],b.crossings,b.broken,
        b.tendrils,b.tendrilLength,b.wraps,b.hanging,b.spills,b.nodes,chunks.size(),vertices,(SDL_GetTicksNS()-start)/1e6);
}
// Wall bake coordinates follow the bake (re-done when it changes).
void refreshBake() {
    unsigned key=lightBakeSerial*2654435761u^staticSerial^(settings.bakedLights?1u:0u);
    if(key==bakeKey)return;
    bakeKey=key;
    for(Chunk &c:chunks)for(Part &p:c.parts)for(size_t i=0;i<p.vertices.size();++i) {
        int r=p.refs[i];Vertex &v=p.vertices[i];
        v.sunU=-1;v.sunV=0;v.red=v.green=v.blue=0;
        if(r<0)continue;
        const BakeRef &b=bakeRefs[r];
        float along=std::clamp((v.x-b.a.x)*b.d.x+(v.y-b.a.y)*b.d.y,0.0f,b.length);
        bakeWallCoordinates(lines[b.line],b.side,along,v,true);
    }
}
void refreshHidden() {
    const lab::MapWorld *world=SV_MapWorld();
    unsigned revision=world?world->revision():0;
    if(revision==hiddenRevision)return;
    hiddenRevision=revision;
    for(Chunk &c:chunks) {
        c.hidden=false;
        if(!world)continue;
        for(int k=0;k<c.checkCount&&!c.hidden;++k)c.hidden=SV_Edited(c.checks[k][0],c.checks[k][1],c.checks[k][2])!=0;
    }
}
} // namespace

// [personal] pipe drips: read-only queries for pipe_drips.cpp.
const std::vector<InfraDripPoint> &infrastructureDripPoints(unsigned &serial) {serial=dripSerial;return dripPoints;}
bool infrastructureChunkHidden(int chunk) {return chunk<0||chunk>=(int)chunks.size()||chunks[chunk].hidden;}

void buildInfrastructure(const Uniforms &camera) {
    if((!settings.infrastructure&&!settings.organicGrowth)||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||numsectors<=0||SV_Scene())return;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()) {
        builtLevel=r_levelserial;builtKey=settingsKey();
        try {build();}catch(const std::exception &ex){chunks.clear();fprintf(stderr,"3D infrastructure: %s\n",ex.what());}
    }
    if(chunks.empty())return;
    uint64_t profileFrom=M_CheckParm((char*)"-profileinfrastructure")?SDL_GetTicksNS():0;
    refreshBake();refreshHidden();
    const bool debug=settings.autoDetailDebug!=0;
    // Sector light once per frame, as walls take it.
    static std::vector<float> light;static std::vector<unsigned> stamp;static unsigned frame=0;
    if(light.size()!=(size_t)numsectors){light.assign(numsectors,0);stamp.assign(numsectors,0);}
    ++frame;if(!frame)++frame;
    auto lightOf=[&](int s) {
        if(s<0||s>=numsectors)return 1.0f;
        if(stamp[s]!=frame){stamp[s]=frame;light[s]=debug?1.0f:lighting(&sectors[s]);}
        return light[s];
    };
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    const float tanH=1/camera.projection[0],tanV=1/camera.projection[1];
    const float far=2200;
    size_t drawn=0,emitted=0;
    for(const Chunk &c:chunks) {
        if(c.hidden)continue;
        float dx=c.x-ex,dy=c.y-ey,dz=c.z-ez;
        float distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance-c.reach>((c.kind==CK_GROWTH||c.kind==CK_CABLE)?far*0.68f:far))continue;
        float ahead=dx*camera.forward[0]+dy*camera.forward[1]+dz*camera.forward[2];
        if(ahead<-c.reach)continue;
        if(std::abs(dx*camera.right[0]+dy*camera.right[1]+dz*camera.right[2])>ahead*tanH+c.reach*1.5f)continue;
        if(std::abs(dx*camera.up[0]+dy*camera.up[1]+dz*camera.up[2])>ahead*tanV+c.reach*1.5f)continue;
        // The section's revision: its sectors' light, the bake and debug.
        uint32_t revision=hash32(bakeKey^(debug?0x9e3779b9u:0u));
        for(int s:c.sectors)revision=hash32(revision^(uint32_t)std::lround(lightOf(s)*4096)^(uint32_t)s*0x85ebca6bu);
        for(size_t k=0;k<c.parts.size();++k) {
            const Part &p=c.parts[k];
            int key=materialKey(p.mat,debug);
            materialImage(p.mat,debug);
            auto &out=batches[key];
            size_t first=out.size();
            out.insert(out.end(),p.vertices.begin(),p.vertices.end());
            for(size_t i=first;i<out.size();++i) {
                Vertex &v=out[i];
                v.light=std::clamp(v.light*lightOf((int)(v.mode>>MODE_SECTOR_SHIFT)-1),0.0f,1.0f);
            }
            vertexSections[&out].push_back({c.id*32+k,first,p.vertices.size(),revision});
            emitted+=p.vertices.size();
        }
        ++drawn;
    }
    if(profileFrom&&gametic%35==0)fprintf(stderr,"Infrastructure: %zu of %zu chunks, %zu vertices, %.3f ms\n",drawn,chunks.size(),emitted,(SDL_GetTicksNS()-profileFrom)/1e6);
}
void infrastructureShutdown() {
    chunks.clear();bakeRefs.clear();nearestCache.clear();dripPoints.clear();++dripSerial; // [personal] pipe drips
    builtLevel=~0u;builtKey=-1;bakeKey=~0u;hiddenRevision=~0u;
}
} // namespace doom3d
