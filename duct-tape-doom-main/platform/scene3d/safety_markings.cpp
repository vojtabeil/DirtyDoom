/* [personal] Industrial safety markings in the clean tech areas: purely
   visual, placed deterministically from the map (seed: FNV-1a over the map
   lumps, integer hashing only), artwork generated per WAD from its own
   palette at Doom texel scale.
   - Step tape: a worn yellow and black (sometimes plain yellow) band along
     the top edge of a step (8-47 units) on the higher floor, now and then a
     thin stripe along the top of the riser. Decided per pair of sectors, so
     a jagged or curved edge is taped all along, corners mitred. Staircases
     (runs of narrow step sectors) get the first and last step taped, or
     (some of them) every step. Wear: clean, scuffed, faded, peeling, more
     worn the older and more corrupted the room.
   - Drops (48 units and more: ledges, pits, platforms over nukage): a
     wider, heavier hazard band along the edge (left to detail cards where
     the lower side is a liquid, which already stripes nukage edges), and
     per drop (a pair of sectors) at most one warning sign: a small plate
     on the nearest suitable wall of the upper floor within 96 units of the
     edge at eye height (yellow triangle with a falling figure or an
     exclamation mark, a band of hazard stripes under it; no text, no
     arrows), or a faded floor stencil of the triangle if there is no wall.
   Strength from the corruption gradient: full below about 0.15, none from
   0.45, a faint tail past 0.35 (hell gets none; the edge-erosion pass owns corrupted edges); under
   the sky only on tech flats. Never on doors, lifts, any sector a line
   special can move, teleporter pads, liquids, damaging floors, consoles
   or crates; signs keep away from switches, doors and other special walls
   (40 units) and keys (128). In solid-map mode a piece disappears once a
   crater reaches it. Settings: safetyMarkings, safetyMarkingsAmount (0-2);
   autoDetailDebug paints tape cyan, heavy bands magenta, risers green,
   signs orange. -safetymarkingslog lists views for -renderview. */
#include "internal.h"
#include "../../../solid-volume/scene.h"
#include "../../../solid-volume/map_world.h"
extern const lab::Scene *SV_Scene();
extern const lab::MapWorld *SV_MapWorld();
extern "C" int SV_Edited(float x,float y,float z);

namespace doom3d {
namespace {
// ---------------------------------------------------------------------------
// The map's identity (as detail_cards.cpp does it).
uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
int mapLump() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    return W_CheckNumForName(name);
}
uint32_t mapHash(int lump) {
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x6d2b79f5u);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h;
}
float unit(uint32_t seed,uint32_t a,uint32_t b=0,uint32_t c=0) {
    return (hash32(seed^hash32(a*2654435761u^hash32(b*0x9e3779b9u^c*0x85ebca6bu)))&0xffffff)/16777216.0f;
}
struct Clear { float x,y,radius; };
// Keys (signs keep 128 away) and teleport exits (no tape on the pad).
std::vector<Clear> keepClear(int lump,std::vector<Point> &teleportExits) {
    std::vector<Clear> out;
    if(lump<0)return out;
    int length=W_LumpLength(lump+ML_THINGS);
    const unsigned char *data=(const unsigned char*)W_CacheLumpNum(lump+ML_THINGS,PU_CACHE);
    for(int i=0;i+10<=length;i+=10) {
        auto s=[&](int o){return (int)(short)(data[i+o]|data[i+o+1]<<8);};
        int type=s(6);
        if(type==5||type==6||type==13||type==38||type==39||type==40)out.push_back({(float)s(0),(float)s(2),128});
        else if(type==14)teleportExits.push_back({(float)s(0),(float)s(2)});
    }
    return out;
}

// Texture and flat classes, the few this needs (detail_cards.cpp has the
// full tables): s switch, d door/exit, l lift/step, c computer, x crate,
// h hell, o natural/old, q liquid, t tech.
char wallClass(int texture) {
    if(texture<=0||texture>=numtextures)return 0;
    char name[9]={};R_TextureName(texture,name);
    auto is=[&](const char *p){return strncmp(name,p,strlen(p))==0;};
    if(is("SW1")||is("SW2"))return 's';
    if(is("BIGDOOR")||is("SPCDOOR")||is("DOOR")||is("EXIT")||is("ICKDOOR"))return 'd';
    if(is("PLAT"))return 'l';
    if(is("SK")||is("MARB")||is("FIRE")||is("GST")||is("BLOD")||is("SP_DUDE")||is("SP_FACE")||is("SP_HOT")||is("REDWALL")||is("ROCKRED"))return 'h';
    return 't';
}
char flatClass(int pic) {
    if(pic<0||pic>=numflats)return 0;
    char name[9]={};memcpy(name,lumpinfo[firstflat+pic].name,8);
    auto is=[&](const char *p){return strncmp(name,p,strlen(p))==0;};
    if(is("NUKAGE")||is("FWATER")||is("LAVA")||is("BLOOD")||is("SLIME"))return 'q';
    if(is("CONS")||is("COMP"))return 'c';
    if(is("CRATOP"))return 'x';
    if(is("DEM")||is("SFLR")||is("FLOOR6_1")||is("FLOOR1_6")||is("FLAT5_6")||is("FLAT5_3"))return 'h';
    if(is("GRASS")||is("RROCK")||is("MFLR")||is("FLAT10")||is("FLOOR6_2")||is("FLAT5_7")||is("FLAT5_8"))return 'o';
    if(is("F_SKY"))return 'k';
    return 't';
}

// ---------------------------------------------------------------------------
// Artwork.
constexpr int safetyKeyBase=-0x57A00000; // image keys clear of walls, lumps, blood, cards, acid
enum { V_TAPE=0,V_TAPES=4,V_YELLOW=4,V_YELLOWS=2,V_HEAVY=6,V_HEAVIES=2,V_SIGN=8,V_SIGNS=3,V_STENCIL=11,V_STENCILS=2,V_COUNT=13 };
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
using Color=std::array<int,3>;
Color mix(Color a,Color b,float t) {return {int(a[0]+(b[0]-a[0])*t),int(a[1]+(b[1]-a[1])*t),int(a[2]+(b[2]-a[2])*t)};}
byte idx(Color c) {return paletteIndex(c[0],c[1],c[2]);}
struct Canvas {
    int w,h;std::vector<byte> px;
    Canvas(int width,int height):w(width),h(height),px((size_t)width*height*2,0) {}
    void put(int x,int y,byte index) {if(x<0||y<0||x>=w||y>=h)return;size_t i=((size_t)y*w+x)*2;px[i]=index;px[i+1]=255;}
    void erase(int x,int y) {if(x<0||y<0||x>=w||y>=h)return;px[((size_t)y*w+x)*2+1]=0;}
};
// Value noise in [0,1) on a cell grid, wrapping every period cells in x
// (tape tiles along its length).
float noise(float x,float y,int cell,int period,uint32_t seed) {
    float fx=x/cell,fy=y/cell;int ix=(int)std::floor(fx),iy=(int)std::floor(fy);float tx=fx-ix,ty=fy-iy;
    auto at=[&](int gx,int gy){return hashUnit(((gx%period)+period)%period,gy,seed);};
    tx=tx*tx*(3-2*tx);ty=ty*ty*(3-2*ty);
    float a=at(ix,iy)+(at(ix+1,iy)-at(ix,iy))*tx,b=at(ix,iy+1)+(at(ix+1,iy+1)-at(ix,iy+1))*tx;
    return a+(b-a)*ty;
}
const Color yellowPaint={206,170,30},blackPaint={30,28,26},bareFloor={88,82,70};
// Tape tiles along u (32 texels a repeat); rows run across the band. kind:
// 0 clean, 1 scuffed, 2 faded, 3 peeling.
Canvas makeTape(int kind,bool plain,bool heavy,uint32_t seed) {
    int w=32,h=heavy?12:8,period=heavy?12:8;
    Canvas c(w,h);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        bool yellow=plain||((x+y)%period)<period/2;
        Color color=yellow?yellowPaint:blackPaint;
        if(heavy&&(y==0||y==h-1))color=blackPaint;                     // a dark border on the heavy band
        float grain=hashUnit(x,y,seed);
        color=mix(color,{0,0,0},grain*0.08f);
        float scuff=noise((float)x,y*3.0f,4,8,seed^0x51u);              // streaks along the band: feet
        float hole=grain;
        float fade=kind==2?0.35f:kind==1?0.12f:0.05f;
        color=mix(color,{120,112,96},fade);
        if(kind==1&&scuff>0.62f)color=mix(color,bareFloor,0.55f);
        if(kind==3) {
            float patch=noise((float)x,(float)y,5,7,seed^0x93u);
            if(patch>0.66f)continue;                                    // peeled off: the floor shows
            if(patch>0.6f)color=mix(color,{230,220,180},0.35f);         // a lifted edge catching light
        }
        if(hole<(kind==0?0.03f:kind==2?0.10f:0.07f))continue;            // paint gone
        if(hole<(kind==0?0.07f:0.16f))color=mix(color,bareFloor,0.6f);  // scuffed
        if(!heavy&&!plain&&(y==0||y==h-1)&&hashUnit(x,y,seed^7u)<0.3f)continue; // a ragged edge
        c.put(x,y,idx(color));
    }
    return c;
}
// Pictograms, 16 x 13 cells ('#' ink). A figure stepping off a ledge (the
// ledge at the lower left), tipping forward; drawn mirrored for variety.
const char *fallingFigure[]={
    ".........###....",
    ".........###....",
    "....##...###....",
    ".....##.##......",
    "......####......",
    ".......###.##...",
    ".......###..##..",
    "......##.##.....",
    ".....##...##....",
    "####.#.....##...",
    "...#............",
    "...#............",
    "...#............"};
const char *exclamation[]={
    ".......##.......",
    "......####......",
    "......####......",
    "......####......",
    ".......##.......",
    ".......##.......",
    ".......##.......",
    "................",
    "................",
    ".......##.......",
    "......####......",
    ".......##.......",
    "................"};
// The warning triangle with a pictogram (0 figure, 1 mirrored figure, 2
// exclamation mark), symmetric about column cx, top at y0, rows tall.
template<class Put> void triangle(int cx,int y0,int rows,int art,Color fill,Color ink,Put put) {
    for(int y=0;y<rows;++y)for(int x=-rows;x<rows;++x) {
        float half=(y+0.5f)*0.6f,d=std::abs(x+0.5f);
        if(d>half+0.5f)continue;
        bool border=d>half-2.0f||y>=rows-2;
        put(cx+x,y0+y,border?ink:fill);
    }
    const char **grid=art==2?exclamation:fallingFigure;
    int top=y0+rows-15;
    for(int y=0;y<13;++y)for(int x=0;x<16;++x)if(grid[y][art==1?15-x:x]=='#')put(cx-8+x,top+y,ink);
}
constexpr int signW=32,signH=36;
Canvas makeSign(int art,uint32_t seed) {
    Canvas c(signW,signH);
    Color plate={172,170,160},plateDark={96,94,88},rivet={60,58,54};
    for(int y=0;y<signH;++y)for(int x=0;x<signW;++x) {
        Color color=plate;
        if(x==0||y==0)color=mix(plate,{255,255,255},0.2f);
        if(x==signW-1||y==signH-1)color=plateDark;
        if(y>=30&&y<=33&&x>=3&&x<=signW-4)color=((x+y)%8)<4?yellowPaint:blackPaint; // a hazard band, no text
        color=mix(color,{0,0,0},hashUnit(x,y,seed)*0.08f);
        c.put(x,y,idx(color));
    }
    triangle(16,2,26,art,yellowPaint,blackPaint,[&](int x,int y,Color color){c.put(x,y,idx(mix(color,{0,0,0},hashUnit(x,y,seed^3u)*0.06f)));});
    for(int k=0;k<4;++k){int x=k&1?signW-3:2,y=k&2?signH-3:2;c.put(x,y,idx(rivet));}
    // Wear: a few chips and grime toward the bottom, a rust run under a rivet.
    for(int y=0;y<signH;++y)for(int x=0;x<signW;++x) {
        float u=hashUnit(x,y,seed^0x55u);
        if(u<0.012f)c.put(x,y,idx(mix(plateDark,{70,50,30},0.5f)));
        else if(u<0.012f+y*0.0008f)c.put(x,y,idx(mix(plate,{50,44,36},0.4f)));
    }
    int rx=hash32(seed)&1?signW-3:2;
    for(int y=3;y<3+int(hash32(seed^9u)%6);++y)c.put(rx,y,idx({110,60,30}));
    int corner=int(hash32(seed^0x99u)%4);
    if(hash32(seed^0x31u)&1)for(int y=0;y<3;++y)for(int x=0;x<3;++x)if(x+y<2)c.erase(corner&1?signW-1-x:x,corner&2?signH-1-y:y);
    return c;
}
Canvas makeStencil(int art,uint32_t seed) {
    Canvas c(32,28);
    triangle(16,1,26,art,{188,156,40},{36,34,30},[&](int x,int y,Color color) {
        float wear=hashUnit(x,y,seed)*0.6f+noise((float)x,(float)y,4,64,seed^0x21u)*0.6f;
        if(wear<0.28f)return;                                   // spray paint worn through
        c.put(x,y,idx(mix(color,bareFloor,wear<0.4f?0.5f:0.15f)));
    });
    return c;
}
Color debugColor(int variant) {
    if(variant<V_HEAVY)return {0,255,255};
    if(variant<V_SIGN)return {255,0,255};
    return {255,140,0};
}
Image &markImage(int variant,bool debug,bool riser=false) {
    int key=safetyKeyBase+variant+(debug?(riser?512:256):0);
    auto found=images.find(key);if(found!=images.end())return found->second;
    uint32_t seed=hash32((uint32_t)variant*0x9e3779b9u+0x7f4a7c15u);
    Canvas c=variant<V_YELLOW?makeTape(variant-V_TAPE,false,false,seed):variant<V_HEAVY?makeTape(1+2*(variant-V_YELLOW),true,false,seed):
             variant<V_SIGN?makeTape(variant==V_HEAVY?0:1,false,true,seed):variant<V_STENCIL?makeSign(variant-V_SIGN,seed):makeStencil(variant-V_STENCIL==0?2:0,seed);
    if(debug) {
        byte index=idx(riser?Color{0,255,0}:debugColor(variant));
        for(size_t i=0;i+1<c.px.size();i+=2)if(c.px[i+1])c.px[i]=index;
    }
    return images.emplace(key,upload(c.w,c.h,c.px.data())).first->second;
}

// ---------------------------------------------------------------------------
// The marks of this level.
enum Kind { K_TAPE,K_HEAVY,K_RISER,K_SIGN,K_STENCIL };
struct Mark {
    int kind=0,sector=0,variant=0;bool hidden=false;
    float x=0,y=0,z=0,reach=0;
    size_t first=0,count=0;
    float nx=0,ny=0,nz=0;              // the surface normal to lift along
    float hx=0,hy=0;                   // -safetymarkingslog: which way the room lies
    std::array<std::array<float,3>,3> checks{};int checkCount=0;
};
std::vector<Mark> marks;
std::vector<Vertex> vertices;
unsigned builtLevel=~0u;int builtKey=-1;unsigned hiddenRevision=~0u;

float amount() {return settings.safetyMarkings?std::clamp(settings.safetyMarkingsAmount,0.0f,2.0f):0.0f;}
int settingsKey() {return settings.safetyMarkings?1+(int)std::lround(amount()*100):0;}
void addCheck(Mark &mark,float x,float y,float z) {if(mark.checkCount<3)mark.checks[mark.checkCount++]={x,y,z};}
float segmentDistance(Point p,Point a,Point b) {
    float ex=b.x-a.x,ey=b.y-a.y,l=ex*ex+ey*ey;
    float t=l>0?std::clamp(((p.x-a.x)*ex+(p.y-a.y)*ey)/l,0.0f,1.0f):0;
    return std::hypot(p.x-a.x-ex*t,p.y-a.y-ey*t);
}
int sectorOf(float x,float y) {return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);}
// Keeps the part of a polygon on the side of the line (origin, direction) where sample lies.
std::vector<Point> keepSide(const std::vector<Point> &poly,Point origin,Point direction,Point sample) {
    float side=direction.x*(sample.y-origin.y)-direction.y*(sample.x-origin.x);
    return clip(poly,origin,direction,side<0);
}
// floorPolygon clips keeping the left of each edge: shapes go counter-clockwise.
void counterClockwise(std::vector<Point> &shape) {
    float area=0;
    for(size_t i=0;i<shape.size();++i){Point a=shape[i],b=shape[(i+1)%shape.size()];area+=a.x*b.y-b.x*a.y;}
    if(area<0)std::reverse(shape.begin(),shape.end());
}
// A convex polygon on a sector's floor, clipped to its leaves; uv(p) maps a
// point to texels.
template<class UV> void floorPolygon(Mark &mark,const std::vector<Point> &shape,UV uv) {
    const sector_t &sector=sectors[mark.sector];
    float lo[2]={1e9f,1e9f},hi[2]={-1e9f,-1e9f};
    for(Point p:shape){lo[0]=std::min(lo[0],p.x);lo[1]=std::min(lo[1],p.y);hi[0]=std::max(hi[0],p.x);hi[1]=std::max(hi[1],p.y);}
    mark.first=vertices.size();
    for(int leaf:sectorFloors[mark.sector]) {
        const auto &b=floorBounds[leaf];
        if(b[2]<lo[0]||b[0]>hi[0]||b[3]<lo[1]||b[1]>hi[1])continue;
        auto polygon=floors[leaf];
        for(size_t n=0;n<shape.size()&&polygon.size()>=3;++n) {
            Point a=shape[n],d=shape[(n+1)%shape.size()];
            polygon=clip(polygon,a,{d.x-a.x,d.y-a.y},false);
        }
        if(polygon.size()<3)continue;
        auto vertex=[&](Point p) {
            Vertex out{};out.x=p.x;out.y=p.y;out.z=detailFloorZ(&sector,p.x,p.y);
            auto t=uv(p);out.u=t[0];out.v=t[1];out.mode=sectorMode(&sector);
            return out;
        };
        for(size_t n=1;n+1<polygon.size();++n)
            for(Point p:{polygon[0],polygon[n],polygon[n+1]})vertices.push_back(vertex(p));
    }
    mark.count=vertices.size()-mark.first;
    mark.x=(lo[0]+hi[0])*0.5f;mark.y=(lo[1]+hi[1])*0.5f;mark.z=floorZ(&sector);
    mark.reach=std::hypot(hi[0]-lo[0],hi[1]-lo[1])*0.5f;mark.nz=1;
}

struct Edge {
    int line,side,high,low;            // the side facing the higher floor
    Point a,b,d,n;float length,drop;   // a->b with the higher floor on the right (n)
    int va,vb;
};

void build() {
    marks.clear();vertices.clear();hiddenRevision=~0u;
    float scale=amount();
    if(scale<=0||numsectors<=0)return;
    int lump=mapLump();
    uint32_t seed=mapHash(lump)^0x5afe7a9eu;
    std::vector<Point> teleportExits;
    std::vector<Clear> keys=keepClear(lump,teleportExits);
    auto keyClear=[&](float x,float y){for(const Clear &c:keys)if(std::hypot(c.x-x,c.y-y)<c.radius)return false;return true;};
    // Sectors that may move (as detail_cards.cpp), and teleporter pads.
    std::vector<char> moving(numsectors,0),teleport(numsectors,0);
    std::unordered_set<int> activeTags;
    for(int i=0;i<numlines;++i)if(lines[i].special&&lines[i].tag)activeTags.insert(lines[i].tag);
    for(int i=0;i<numsectors;++i)
        if((sectors[i].tag&&activeTags.count(sectors[i].tag))||sectors[i].special==10||sectors[i].special==14)moving[i]=1;
    for(int i=0;i<numlines;++i) {
        int special=lines[i].special;
        bool manual=special==1||special==26||special==27||special==28||(special>=31&&special<=34)||special==117||special==118;
        if(manual&&lines[i].backsector)moving[lines[i].backsector-sectors]=1;
        if(special==39||special==97||special==125||special==126) {
            if(lines[i].frontsector)teleport[lines[i].frontsector-sectors]=1;
            if(lines[i].backsector)teleport[lines[i].backsector-sectors]=1;
        }
    }
    for(Point p:teleportExits)teleport[sectorOf(p.x,p.y)]=1;
    // Sector extents: pillars, lamps and consoles are not floors to tape.
    std::vector<std::array<float,4>> box(numsectors,{1e9f,1e9f,-1e9f,-1e9f});
    for(int i=0;i<numlines;++i)for(int side=0;side<2;++side) {
        if(lines[i].sidenum[side]<0)continue;
        int s=int(sides[lines[i].sidenum[side]].sector-sectors);
        for(const vertex_t *v:{lines[i].v1,lines[i].v2}) {
            auto &b=box[s];float x=units(v->x),y=units(v->y);
            b[0]=std::min(b[0],x);b[1]=std::min(b[1],y);b[2]=std::max(b[2],x);b[3]=std::max(b[3],y);
        }
    }
    auto minExtent=[&](int s){return std::min(box[s][2]-box[s][0],box[s][3]-box[s][1]);};
    // Floor area: a plinth ring round a column is wide but has little floor.
    std::vector<float> area(numsectors,0);
    for(int s=0;s<numsectors;++s)for(int leaf:sectorFloors[s]) {
        const auto &poly=floors[leaf];float twice=0;
        for(size_t i=0;i<poly.size();++i){Point a=poly[i],b=poly[(i+1)%poly.size()];twice+=a.x*b.y-b.x*a.y;}
        area[s]+=std::abs(twice)*0.5f;
    }
    auto liquid=[&](int s){return ((size_t)s<sectorMist.size()&&sectorMist[s].liquid)||Game_DamagingFloor(sectors[s].special)||flatClass(sectors[s].floorpic)=='q';};
    // How much marking a sector takes: the corruption gradient, the sky, its floor.
    std::vector<float> weight(numsectors,0);
    int corrupt=0;
    for(int s=0;s<numsectors;++s) {
        const sector_t &sec=sectors[s];
        char fc=flatClass(sec.floorpic);
        if(moving[s]||teleport[s]||sec.floorpic==skyflatnum||fc=='q'||fc=='h'||fc=='c'||fc=='x'||Game_DamagingFloor(sec.special))continue;
        if(ceilZ(&sec)-floorZ(&sec)<56)continue;
        float c=sectorCorruption(s),w=std::clamp((0.45f-c)/0.30f,0.0f,1.0f);
        if(w<=0){++corrupt;continue;}
        if(sec.ceilingpic==skyflatnum){if(fc!='t')continue;w*=0.5f;}  // outdoors only on concrete
        if(fc=='o')w*=0.6f;
        weight[s]=w;
    }
    // Step edges, from both sides: the side facing the higher floor.
    std::vector<Edge> edges;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        if(!line.frontsector||!line.backsector||line.frontsector==line.backsector||line.special)continue;
        float ff=floorZ(line.frontsector),bf=floorZ(line.backsector);
        float drop=std::abs(ff-bf);
        if(drop<7.5f)continue;
        int side=ff>bf?0:1;
        const sector_t *high=side?line.backsector:line.frontsector,*low=side?line.frontsector:line.backsector;
        if(line.sidenum[side]<0||line.sidenum[side^1]<0)continue;
        int h=int(high-sectors),l=int(low-sectors);
        if(weight[h]<=0||moving[l]||teleport[l]||low->floorpic==skyflatnum)continue;
        if(ceilZ(low)<floorZ(high)+56&&drop<48)continue;                // a ledge into a crawlspace, not a step
        Edge e{};e.line=i;e.side=side;e.high=h;e.low=l;e.drop=drop;
        const vertex_t *va=side?line.v2:line.v1,*vb=side?line.v1:line.v2;
        e.va=int(va-vertexes);e.vb=int(vb-vertexes);
        e.a={units(va->x),units(va->y)};e.b={units(vb->x),units(vb->y)};
        float ex=e.b.x-e.a.x,ey=e.b.y-e.a.y;e.length=std::hypot(ex,ey);
        if(e.length<4)continue;
        e.d={ex/e.length,ey/e.length};e.n={e.d.y,-e.d.x};
        // The riser must not be a switch or door face.
        char riser=wallClass(sides[line.sidenum[side^1]].bottomtexture);
        if(riser=='s'||riser=='d')continue;
        edges.push_back(e);
    }
    // Staircases: narrow sectors with a step up and a step down.
    std::vector<char> stepUp(numsectors,0),stepDown(numsectors,0);
    for(const Edge &e:edges)if(e.drop<=32){stepUp[e.low]=1;stepDown[e.high]=1;}
    std::vector<char> stair(numsectors,0);
    for(int s=0;s<numsectors;++s)stair[s]=stepUp[s]&&stepDown[s]&&minExtent(s)<=96;
    std::vector<int> parent(numsectors);
    for(int s=0;s<numsectors;++s)parent[s]=s;
    std::function<int(int)> root=[&](int s){return parent[s]==s?s:parent[s]=root(parent[s]);};
    for(const Edge &e:edges)if(stair[e.high]&&stair[e.low]&&e.drop<=32)parent[root(e.high)]=root(e.low);
    // Per pair of sectors: their total edge length, and the decision.
    std::map<std::pair<int,int>,float> pairLength;
    for(const Edge &e:edges)pairLength[{e.high,e.low}]+=e.length;
    std::map<std::pair<int,int>,int> pairVariant;   // -1: none
    int stepPairs=0,dropPairs=0;
    for(const auto &[pair,length]:pairLength) {
        int h=pair.first,l=pair.second;
        const Edge *any=nullptr;for(const Edge &e:edges)if(e.high==h&&e.low==l){any=&e;break;}
        bool drop=any->drop>=48;
        uint32_t own=hash32(seed^(uint32_t)h*0x27d4eb2fu^(uint32_t)l*0x165667b1u);
        float chance;
        if(drop)chance=minExtent(h)<64||area[h]<8192?0:0.9f;
        else if(length<24||minExtent(h)<32||area[h]<1536||liquid(l))chance=0;
        else if(stair[h]&&stair[l])chance=unit(hash32(seed^(uint32_t)root(h)*0x9e3779b1u),1)<0.35f?1.0f:0.0f; // whole staircase or none inside
        else if(stair[h]||stair[l])chance=0.8f;                                                          // its first and last step
        else chance=0.6f;
        chance*=weight[h]*scale;
        if(unit(own,1)>=chance){pairVariant[pair]=-1;continue;}
        if(drop&&liquid(l)){pairVariant[pair]=-2;++dropPairs;continue;}  // detail cards stripe liquid edges: a sign only
        // Wear from the room: corrupted and old rooms are dirtier.
        float wear=std::clamp(sectorCorruption(h)*2.2f+(flatClass(sectors[h].floorpic)=='o'?0.3f:0.0f)+unit(own,2)*0.7f,0.0f,1.2f);
        int variant;
        if(drop)variant=V_HEAVY+(wear>0.55f?1:0);
        else if(unit(own,3)<0.18f)variant=V_YELLOW+(wear>0.5f?1:0);
        else variant=V_TAPE+(wear<0.3f?0:wear<0.6f?1:wear<0.85f?2:3);
        pairVariant[pair]=variant;
        ++(drop?dropPairs:stepPairs);
    }
    // Taped edges by higher sector and vertex, to mitre corners.
    std::unordered_map<uint64_t,int> startAt,endAt;
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        if(pairVariant[{e.high,e.low}]<0)continue;
        startAt[(uint64_t)e.high<<32|(uint32_t)e.va]=i;endAt[(uint64_t)e.high<<32|(uint32_t)e.vb]=i;
    }
    int tapeLines=0,heavyLines=0,risers=0;
    for(int i=0;i<(int)edges.size();++i) {
        const Edge &e=edges[i];
        int variant=pairVariant[{e.high,e.low}];
        if(variant<0)continue;
        bool heavy=variant>=V_HEAVY;
        uint32_t own=hash32(seed^(uint32_t)e.line*0x85ebca77u^(uint32_t)e.side);
        float width=heavy?8.0f:6.0f+(hash32(seed^(uint32_t)e.high*0x68e31da4u)%3);  // the same along one edge
        const Image &image=markImage(variant,false);
        float texelsV=image.height/width;
        // Mitre lines at shared vertices with the neighbouring taped edges.
        std::vector<std::pair<Point,Point>> cuts; // origin, direction; keep e's side
        auto found=endAt.find((uint64_t)e.high<<32|(uint32_t)e.va);
        if(found!=endAt.end()&&found->second!=i){const Edge &p=edges[found->second];cuts.push_back({e.a,{e.n.x+p.n.x,e.n.y+p.n.y}});}
        found=startAt.find((uint64_t)e.high<<32|(uint32_t)e.vb);
        if(found!=startAt.end()&&found->second!=i){const Edge &q=edges[found->second];cuts.push_back({e.b,{e.n.x+q.n.x,e.n.y+q.n.y}});}
        // Pieces of at most 64 units: craters take them one by one.
        int pieces=std::max(1,(int)std::ceil(e.length/64));
        for(int k=0;k<pieces;++k) {
            float u0=e.length*k/pieces,u1=e.length*(k+1)/pieces;
            // Extend past the ends by the width so the mitre (or the sector) trims it.
            float e0=k==0?-width:u0,e1=k==pieces-1?e.length+width:u1;
            auto at=[&](float u,float v){return Point{e.a.x+e.d.x*u+e.n.x*v,e.a.y+e.d.y*u+e.n.y*v};};
            std::vector<Point> shape={at(e0,0),at(e0,width),at(e1,width),at(e1,0)};
            counterClockwise(shape);
            Point inside=at((u0+u1)*0.5f,width*0.5f);
            // Without a mitre at an end the band stops square at the line's end.
            bool mitredStart=false,mitredEnd=false;
            for(const auto &cut:cuts) {
                if(std::hypot(cut.second.x,cut.second.y)<1e-3f)continue;
                if(k==0&&cut.first.x==e.a.x&&cut.first.y==e.a.y){shape=keepSide(shape,cut.first,cut.second,inside);mitredStart=true;}
                else if(k==pieces-1&&cut.first.x==e.b.x&&cut.first.y==e.b.y){shape=keepSide(shape,cut.first,cut.second,inside);mitredEnd=true;}
            }
            if(k==0&&!mitredStart)shape=keepSide(shape,e.a,e.n,inside);
            if(k==pieces-1&&!mitredEnd)shape=keepSide(shape,e.b,e.n,inside);
            if(k>0)shape=keepSide(shape,at(u0,0),e.n,inside);
            if(k<pieces-1)shape=keepSide(shape,at(u1,0),e.n,inside);
            if(shape.size()<3)continue;
            Mark mark;mark.kind=heavy?K_HEAVY:K_TAPE;mark.sector=e.high;mark.variant=variant;
            Point d=e.d,n=e.n,a=e.a;
            floorPolygon(mark,shape,[&](Point p) {
                float along=p.x*d.x+p.y*d.y,across=(p.x-a.x)*n.x+(p.y-a.y)*n.y;
                return std::array<float,2>{along,across*texelsV};
            });
            if(!mark.count)continue;
            Point mid=at((u0+u1)*0.5f,width*0.5f);
            mark.x=mid.x;mark.y=mid.y;mark.hx=n.x;mark.hy=n.y;
            float z=floorZ(&sectors[e.high]);
            addCheck(mark,mid.x,mid.y,z-1);
            Point p0=at(u0+1,1),p1=at(u1-1,1);
            addCheck(mark,p0.x,p0.y,z-1);addCheck(mark,p1.x,p1.y,z-1);
            marks.push_back(mark);
        }
        heavy?++heavyLines:++tapeLines;
        // Now and then a thin stripe along the top of the riser too.
        if(unit(own,5)<(heavy?0.5f:0.3f)&&e.length>=16) {
            int lowSide=e.side^1;
            const line_t &line=lines[e.line];
            float top=floorZ(&sectors[e.high]),band=std::min(heavy?4.0f:2.5f,e.drop*0.4f);
            Mark mark;mark.kind=K_RISER;mark.sector=e.low;mark.variant=variant;
            mark.first=vertices.size();
            // The low side runs b->a; along is measured from its own start (b).
            Point la=e.b,ld={-e.d.x,-e.d.y};
            const Image &tape=markImage(variant,false);
            auto vert=[&](float u,float z,float tv) {
                Vertex o{};o.x=la.x+ld.x*u;o.y=la.y+ld.y*u;o.z=z;
                o.u=o.x*ld.x+o.y*ld.y;o.v=tv;o.mode=sectorMode(&sectors[e.low]);o.sunU=-1;
                bakeWallCoordinates(line,lowSide,u,o);
                return o;
            };
            float th=(float)tape.height;
            quad(vertices,vert(0,top,0),vert(e.length,top,0),vert(e.length,top-band,th),vert(0,top-band,th));
            mark.count=vertices.size()-mark.first;
            Point mid={(e.a.x+e.b.x)*0.5f,(e.a.y+e.b.y)*0.5f};
            mark.x=mid.x;mark.y=mid.y;mark.z=top-band*0.5f;mark.reach=e.length*0.5f;
            mark.nx=-e.n.x;mark.ny=-e.n.y;mark.hx=-e.n.x;mark.hy=-e.n.y;
            addCheck(mark,mid.x,mid.y,top-band*0.5f);addCheck(mark,mid.x+e.n.x,mid.y+e.n.y,top-band*0.5f);
            marks.push_back(mark);
            ++risers;
        }
    }
    // Warning signs: per drop pair, on the nearest good wall of the upper
    // floor, else a stencil on it.
    struct Wall { int line,side,sector;Point a,b,d,n;float length; };
    std::vector<Wall> walls;
    std::vector<std::pair<Point,Point>> guarded;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        for(int side=0;side<2;++side) {
            if(line.sidenum[side]<0)continue;
            const side_t &sd=sides[line.sidenum[side]];
            const sector_t *front=sd.sector,*back=side?line.frontsector:line.backsector;
            if(back==front)back=nullptr;
            const vertex_t *va=side?line.v2:line.v1,*vb=side?line.v1:line.v2;
            Point a={units(va->x),units(va->y)},b={units(vb->x),units(vb->y)};
            float length=std::hypot(b.x-a.x,b.y-a.y);
            if(length<1)continue;
            char top=wallClass(sd.toptexture),bottom=wallClass(sd.bottomtexture),mid=wallClass(sd.midtexture);
            auto special=[](char c){return c=='s'||c=='d'||c=='l';};
            bool protect=line.special||special(top)||special(bottom)||(!back&&special(mid))||moving[front-sectors]||(back&&moving[back-sectors]);
            if(protect){guarded.push_back({a,b});continue;}
            int s=int(front-sectors);
            bool solid=!back||floorZ(back)>=floorZ(front)+72;
            if(!solid||(!back?mid:bottom)=='h'||length<36)continue;
            Point d={(b.x-a.x)/length,(b.y-a.y)/length};
            walls.push_back({i,side,s,a,b,d,{d.y,-d.x},length});
        }
    }
    auto guardDistance=[&](Point p){float best=1e9f;for(const auto &g:guarded)best=std::min(best,segmentDistance(p,g.first,g.second));return best;};
    std::vector<Point> signsPlaced;
    int wallSigns=0,floorSigns=0;
    int signCap=(int)std::lround(14*scale);
    for(const auto &[pair,variant]:pairVariant) {
        if((variant<V_HEAVY&&variant!=-2)||wallSigns+floorSigns>=signCap)continue;
        int h=pair.first;
        uint32_t own=hash32(seed^(uint32_t)pair.first*0x1b56c4e9u^(uint32_t)pair.second*0x3c6ef372u);
        if(unit(own,1)>=std::min(1.0f,0.85f*scale))continue;
        std::vector<Point> along;const Edge *longest=nullptr;
        for(const Edge &e:edges) {
            if(e.high!=pair.first||e.low!=pair.second)continue;
            if(!longest||e.length>longest->length)longest=&e;
            for(float u=0;u<=e.length;u+=16)along.push_back({e.a.x+e.d.x*u,e.a.y+e.d.y*u});
        }
        if(!longest)continue;
        Point centre={(longest->a.x+longest->b.x)*0.5f,(longest->a.y+longest->b.y)*0.5f};
        bool apart=true;for(Point p:signsPlaced)apart=apart&&std::hypot(p.x-centre.x,p.y-centre.y)>=256;
        if(!apart)continue;
        float floor=floorZ(&sectors[h]),ceil=ceilZ(&sectors[h]);
        int art=int(own>>8)%3;
        // The best wall point: nearest the drop, within 96 units.
        float best=96;const Wall *bestWall=nullptr;float bestU=0;
        for(const Wall &w:walls) {
            if(w.sector!=h)continue;
            if(ceil-floor<80)break;
            for(float u=18;u<=w.length-18;u+=6) {
                Point p={w.a.x+w.d.x*u,w.a.y+w.d.y*u};
                float dist=1e9f;for(Point q:along)dist=std::min(dist,std::hypot(p.x-q.x,p.y-q.y));
                if(dist>=best||dist<6)continue;
                if(guardDistance(p)<40||!keyClear(p.x,p.y)||sectorOf(p.x+w.n.x*4,p.y+w.n.y*4)!=h)continue;
                best=dist;bestWall=&w;bestU=u;
            }
        }
        if(bestWall) {
            const Wall w=*bestWall;
            int v=V_SIGN+art;
            const Image &image=markImage(v,false);
            float sw=(float)image.width,sh=(float)image.height,zc=std::min(floor+50,ceil-sh*0.5f-6);
            Mark mark;mark.kind=K_SIGN;mark.sector=h;mark.variant=v;
            mark.first=vertices.size();
            const line_t &line=lines[w.line];
            auto vert=[&](float u,float z,float tu,float tv) {
                Vertex o{};o.x=w.a.x+w.d.x*u;o.y=w.a.y+w.d.y*u;o.z=z;o.u=tu;o.v=tv;o.mode=sectorMode(&sectors[h]);o.sunU=-1;
                bakeWallCoordinates(line,w.side,u,o);
                return o;
            };
            float u0=bestU-sw*0.5f,u1=bestU+sw*0.5f,z0=zc-sh*0.5f,z1=zc+sh*0.5f;
            if(u0<1){u1+=1-u0;u0=1;}
            if(u1>w.length-1){u0-=u1-(w.length-1);u1=w.length-1;}
            quad(vertices,vert(u0,z1,0,0),vert(u1,z1,sw,0),vert(u1,z0,sw,sh),vert(u0,z0,0,sh));
            mark.count=vertices.size()-mark.first;
            Point c={w.a.x+w.d.x*bestU,w.a.y+w.d.y*bestU};
            mark.x=c.x;mark.y=c.y;mark.z=zc;mark.reach=sh;mark.nx=w.n.x;mark.ny=w.n.y;mark.hx=w.n.x;mark.hy=w.n.y;
            addCheck(mark,c.x,c.y,zc);addCheck(mark,c.x-w.n.x,c.y-w.n.y,zc);
            marks.push_back(mark);
            signsPlaced.push_back(centre);++wallSigns;
            continue;
        }
        // No wall: a stencil on the floor, its top toward the edge.
        if(unit(own,2)>=0.7f)continue;
        const Edge &e=*longest;
        if(e.length<32)continue;
        Point p={centre.x+e.n.x*24,centre.y+e.n.y*24};
        bool room=true;
        for(Point q:{p,Point{p.x+e.d.x*18,p.y+e.d.y*18},Point{p.x-e.d.x*18,p.y-e.d.y*18},Point{p.x+e.n.x*16,p.y+e.n.y*16}})
            room=room&&sectorOf(q.x,q.y)==h;
        if(!room||!keyClear(p.x,p.y)||guardDistance(p)<24)continue;
        int v=V_STENCIL+int(own>>12)%V_STENCILS;
        const Image &image=markImage(v,false);
        float hu=image.width*0.5f,hv=image.height*0.5f;
        Point across={-e.d.x,-e.d.y},up={-e.n.x,-e.n.y};        // read upright facing the edge
        auto corner=[&](float u,float vv){return Point{p.x+across.x*u+up.x*vv,p.y+across.y*u+up.y*vv};};
        std::vector<Point> shape={corner(-hu,-hv),corner(hu,-hv),corner(hu,hv),corner(-hu,hv)};
        counterClockwise(shape);
        Mark mark;mark.kind=K_STENCIL;mark.sector=h;mark.variant=v;
        floorPolygon(mark,shape,[&](Point q) {
            float u=(q.x-p.x)*across.x+(q.y-p.y)*across.y+hu,vv=hv-((q.x-p.x)*up.x+(q.y-p.y)*up.y);
            return std::array<float,2>{u,vv};
        });
        if(!mark.count)continue;
        mark.hx=e.n.x;mark.hy=e.n.y;
        addCheck(mark,p.x,p.y,floor-1);addCheck(mark,p.x,p.y,floor+1);
        marks.push_back(mark);
        signsPlaced.push_back(centre);++floorSigns;
    }
    if(M_CheckParm((char*)"-safetymarkingslog"))for(const Mark &mark:marks) {
        float hl=std::hypot(mark.hx,mark.hy),dist=mark.kind==K_SIGN?112.0f:96.0f;
        float vx=mark.x+(hl>0?mark.hx/hl:1)*dist,vy=mark.y+(hl>0?mark.hy/hl:0)*dist;
        float eye=floorZ(&sectors[sectorOf(vx,vy)])+41,angle=std::atan2(mark.y-vy,mark.x-vx)*180/doomPi;
        float pitch=std::atan2(mark.z-eye,std::hypot(mark.x-vx,mark.y-vy))*180/doomPi;
        fprintf(stderr,"3D safety mark: kind %d variant %d sector %d at %.0f %.0f %.0f view %.0f %.0f %.0f %.0f\n",mark.kind,mark.variant,mark.sector,mark.x,mark.y,mark.z,vx,vy,angle,pitch);
    }
    fprintf(stderr,"3D safety markings: map hash %08x, step edges %d (%d lines), drop edges %d (%d lines), risers %d, signs %d (wall %d, floor %d), %d sectors too corrupted.\n",
            seed,stepPairs,tapeLines,dropPairs,heavyLines,risers,wallSigns+floorSigns,wallSigns,floorSigns,corrupt);
}
// Solid maps: a mark goes once a crater reaches it.
void refreshHidden() {
    const lab::MapWorld *world=SV_MapWorld();
    unsigned revision=world?world->revision():0;
    if(revision==hiddenRevision)return;
    hiddenRevision=revision;
    for(Mark &mark:marks) {
        mark.hidden=false;
        if(!world)continue;
        for(int k=0;k<mark.checkCount&&!mark.hidden;++k)mark.hidden=SV_Edited(mark.checks[k][0],mark.checks[k][1],mark.checks[k][2])!=0;
    }
}
} // namespace

void buildSafetyMarkings(const Uniforms &camera) {
    if(!settings.safetyMarkings||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||floors.empty()||sectorFloors.size()<(size_t)numsectors||SV_Scene())return;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()){builtLevel=r_levelserial;builtKey=settingsKey();build();}
    if(marks.empty())return;
    refreshHidden();
    const bool debug=settings.autoDetailDebug!=0;
    const float ex=camera.eye[0],ey=camera.eye[1],ez=camera.eye[2];
    const float fx=camera.forward[0],fy=camera.forward[1],fz=camera.forward[2];
    for(const Mark &mark:marks) {
        if(mark.hidden)continue;
        float dx=mark.x-ex,dy=mark.y-ey,dz=mark.z-ez,distance=std::sqrt(dx*dx+dy*dy+dz*dz);
        if(distance-mark.reach>1280||dx*fx+dy*fy+dz*fz<-mark.reach)continue;
        if(mark.nz>0&&ez<mark.z)continue;                                              // under the floor
        if(mark.nz==0&&mark.nx*(ex-mark.x)+mark.ny*(ey-mark.y)<=0)continue;            // behind the wall
        bool riser=mark.kind==K_RISER;
        markImage(mark.variant,debug,riser);
        auto &out=batches[safetyKeyBase+mark.variant+(debug?(riser?512:256):0)];
        const sector_t *sector=&sectors[mark.sector];
        float light=debug?1:lighting(sector),lift=decalLift(mark.x,mark.y,camera)+(mark.nz>0?0:0.25f);
        if(mark.nz==0&&!debug) {
            if(std::abs(mark.nx)<0.01f)light=std::max(0.1f,light-0.04f);
            if(std::abs(mark.ny)<0.01f)light=std::min(1.0f,light+0.04f);
        }
        for(size_t k=0;k<mark.count;++k) {
            Vertex v=vertices[mark.first+k];
            v.x+=mark.nx*lift;v.y+=mark.ny*lift;v.z+=mark.nz*lift;v.light=light;
            if(mark.nz>0)v.z+=groundReliefAt(v.x,v.y,mark.sector); // sits on the displaced ground
            out.push_back(v);
        }
    }
}
void safetyMarkingsShutdown() {
    marks.clear();vertices.clear();nearestCache.clear();
    builtLevel=~0u;builtKey=-1;hiddenRevision=~0u;
}
} // namespace doom3d
