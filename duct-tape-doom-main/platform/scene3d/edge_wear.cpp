/* [personal] Edge wear: the top edges of steps, ledges and big drops in
   hellish (corrupted) areas, and on natural rock, dirt and hell-stone floors
   at any corruption, are worn and rounded instead of razor-sharp. Purely
   visual: collision, things' heights, hitscan and projectiles stay on Doom's
   planes, so walking up and down steps is exactly as before.

   Why drawing and not solid-map carving: a continuous bevel along every
   edge would take thousands of SV_Carve brushes (MapWorld::sample and
   affected() are linear in the cuts, and every cut makes its tile go through
   solid collision and skin clipping), it would replace the floor and riser
   textures by the excavation rock, and the 4-unit field would make a 3-unit
   bevel blobby. Here the floor keeps its flat and the riser its texture.

   Shape: per eligible edge (a two-sided line, floors 8+ units apart; 48+ is
   a big drop) the higher floor drops toward the line by d(t) over a width
   W(t) with a rounded (bullnose) profile -d (1 - s/W)^2, and the riser's top
   follows it down. d grows with the step height (about 2.5 units on an 8
   unit step, 4 at 24, 5 at 48, up to 7.5 on very big drops), with the
   context (corruption, natural floors, stone hell crumbles more than flesh)
   and edge_wear_amount, and varies along the edge: two octaves of 1-D value
   noise, gaps on small steps, deeper and wider bites at random spots and at
   the edge ends. All of it from integer hashes of the map's FNV-1a hash
   (the same lumps as autodetail and demolition), so a map always looks the
   same.

   Mesh: the offsets live on a 4-unit world grid per "floor group" (sectors
   joined by plain two-sided lines at the same height), every grid cell split
   along the same diagonal, and vertices take the linear value of their grid
   triangle, as ground_relief.cpp does with 32-unit cells: leaves of a group
   meet without cracks whatever their own vertices, and the riser is split
   where the line crosses the grid so its top is the same function. The
   4-unit grid refines relief's 32-unit one, so relief is added exactly.
   Every other line touching the group (walls, other steps, doors, specials)
   pins the offset to 0 within 6 units (more than a cell's diagonal), so no
   seam ever opens; near hot lines (specials, tags, secrets, moving sectors),
   pickups and demolition chips it fades out (0 within 64 units). Only grid
   cells with wear (deeper than half a unit) become grid triangles; the rest
   of a leaf stays in plain 4-128 unit regions. Slopes stay under about 48
   degrees so the floor's baked light still applies.

   Cost: leaves are drawn this way only while one of their worn cells is
   within 640 units, in the view cone and visible by Doom's own BSP test
   (the same one the mirror pass uses); otherwise they are drawn as before,
   whose worn cells would be flat anyway, so no seam opens. Near (320) the
   vertices are ready-made and only take the sector's light; between 320
   and 640 the wear fades out. Seams with leaves drawn as usual are hidden
   out of view as ground relief does. -profilegeometry prints the vertices
   and time a frame, -edgewearlog every worn edge, -edgewearcheck walks the
   player up and down every blunted edge with P_TryMove.

   Excluded: doors, lifts, crushers and every tagged, secret or moving
   sector; lines with specials, tags, the secret flag or a middle texture;
   liquids, sky floors, damaging or functional (tech, metal, step) floors and
   metal/tech risers. Settings: edge_wear, edge_wear_amount (0-2, default 1);
   Show generated wear (debug) darkens the bevels. One log line per level. */
#include "internal.h"

extern "C" {
#include "p_local.h"
int SV_MapMode(void);
int SV_CarveCount(void);
int SV_CarveChip(int index,float out[4]);
}

namespace doom3d {
namespace {
constexpr float cell=4;                       // Grid cell in map units.
constexpr float fineBox=4;                    // Worn boxes: one grid cell each.
constexpr int topLevel=5;                     // Regions of 4 << level units: 4 .. 128.
constexpr float minDepth=0.5f;                // Shallower wear is left flat (fewer vertices).
constexpr float pinZero=6,pinRamp=8;          // No offset this close to a pinning line, full past +ramp.
constexpr float hotZero=64,hotRamp=32;        // Hot lines, pickups.
constexpr float fadeStart=320,fadeEnd=640;    // Distance fade (the wear is a few pixels there).
constexpr float lipSkirt=0.5f;                // Riser top stays this much above the lip (closes slivers).

struct WCorner { float h=0,gx=0,gy=0,shade=0; };
struct EVert { float x,y,h,gx,gy,shade,rh,rgx,rgy,rshade; };
// kind 0: fine (4-unit grid triangles of an 8-unit box), 1: plain region of
// up to 32 units split along its diagonal, 2: bigger plain region, drawn as
// one fan (verts) or, where the relief is drawn, cut by relief's grid (reliefVerts).
// Fine boxes keep their box polygon too (flat), drawn while their wear is not.
struct Piece { float cx,cy;int level=0,kind=0;bool relief=false;std::vector<EVert> verts,reliefVerts;std::vector<Point> flat;
               }; // ready: fully worn, unfaded, without relief
struct Box { float cx,cy;uint32_t piece,wornFirst,wornCount,flatFirst,flatCount,relFirst=0,relCount=0,relFlatFirst=0,relFlatCount=0; };
// Per vertex with relief: wear depth, relief height, their sun facing and shade, each scaled by its own fade.
struct Fade { float h,rh,fw,fr,sw,sr; };
// Packed for leaves without relief: every plain region in one array, and per
// fine box its worn (unfaded) and flat vertices, light filled in per frame.
struct Packed { int key=-1;std::vector<Vertex> plain,worn,flat,rel;std::vector<float> depth;std::vector<Fade> relFade;std::vector<Box> boxes; }; // depth: per worn vertex
struct LeafMesh { bool handled=false,relief=false; float worn[4]={1e9f,1e9f,-1e9f,-1e9f}; std::vector<Piece> pieces; Packed packed; }; // worn: bounds of its worn boxes
struct RiserPoint { float t,h,x,y; };
struct Riser { int lowSide=0; float top=0,nx=0,ny=0; std::vector<RiserPoint> points; };
struct Seg { float ax,ay,bx,by; };

unsigned builtLevel=~0u;int builtKey=-1,builtChips=-1;
bool active=false;
std::vector<int> groupOf;            // per sector, -1: no wear
std::vector<float> baseFloor;
std::unordered_map<uint64_t,WCorner> corners;
std::unordered_set<uint64_t> fineBoxes; // per group and level, regions holding worn cells
std::vector<LeafMesh> leafMeshes;
std::vector<char> leafVisible; // this frame (edgeWearCandidates, then the BSP visibility test)
std::unordered_map<int,Riser> risers;
float eye[2]={0,0},ahead[2]={1,0},coneCos=0;bool coneAll=true;
size_t emitted=0,emittedKind[4]={};double emitMs=0;
struct CheckEdge { int line;float ax,ay,ux,uy,nx,ny,len,rise; };
std::vector<CheckEdge> checkEdges; // blunted edges, for -edgewearcheck

uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
uint32_t mapHash() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    int lump=W_CheckNumForName(name);
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x51ed270bu);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h;
}
uint32_t mix(uint32_t seed,uint32_t a,uint32_t b) {return hash32(seed^(a*2654435761u)^(b*0x9e3779b9u));}
float unit(uint32_t h) {return (h&0xffffff)/16777216.0f;}
float smooth01(float t) {t=std::clamp(t,0.0f,1.0f);return t*t*(3-2*t);}
// 1-D value noise, 0..1, smooth (quintic) between integer knots.
float noise1(float x,uint32_t seed) {
    float f=std::floor(x),t=x-f;int i=(int)f;
    t=t*t*t*(t*(t*6-15)+10);
    float a=unit(hash32((uint32_t)i*0x27d4eb2fu^seed)),b=unit(hash32((uint32_t)(i+1)*0x27d4eb2fu^seed));
    return a+(b-a)*t;
}

uint64_t cornerKey(int g,int cx,int cy) {
    return ((uint64_t)(uint32_t)g<<42)^((uint64_t)((uint32_t)cx&0x1fffffu)<<21)^(uint64_t)((uint32_t)cy&0x1fffffu);
}
uint64_t boxKey(int g,int level,int kx,int ky) {
    return ((uint64_t)(uint32_t)g<<36)|((uint64_t)level<<32)|((uint64_t)((uint32_t)kx&0xffffu)<<16)|(uint64_t)((uint32_t)ky&0xffffu);
}
bool fineAt(int g,int level,int kx,int ky) {return fineBoxes.count(boxKey(g,level,kx,ky))!=0;}
void markFine(int g,int bx,int by) {for(int level=0;level<=topLevel;++level)fineBoxes.insert(boxKey(g,level,bx>>level,by>>level));}
const WCorner &cornerAt(int g,int cx,int cy) {
    static const WCorner zero;
    auto it=corners.find(cornerKey(g,cx,cy));
    return it==corners.end()?zero:it->second;
}
// Linear value in the grid triangle holding (x, y): lower (0,0),(1,0),(1,1)
// where u >= v, upper (0,0),(1,1),(0,1) (the same split as ground relief).
template<class F> float gridLerp(int g,float x,float y,F get) {
    int cx=(int)std::floor(x/cell),cy=(int)std::floor(y/cell);
    float u=x/cell-cx,v=y/cell-cy;
    float c00=get(cornerAt(g,cx,cy)),c11=get(cornerAt(g,cx+1,cy+1));
    if(u>=v) {float c10=get(cornerAt(g,cx+1,cy));return c00+u*(c10-c00)+v*(c11-c10);}
    float c01=get(cornerAt(g,cx,cy+1));return c00+v*(c01-c00)+u*(c11-c01);
}

std::vector<Point> clipAxis(const std::vector<Point> &poly,int axis,float edge,bool greater) {
    std::vector<Point> out;if(poly.empty())return out;
    Point prev=poly.back();float pv=axis?prev.y:prev.x;bool pin=greater?pv>=edge:pv<=edge;
    for(Point cur:poly) {
        float cv=axis?cur.y:cur.x;bool in=greater?cv>=edge:cv<=edge;
        if(in!=pin){float t=(edge-pv)/(cv-pv);Point q={prev.x+t*(cur.x-prev.x),prev.y+t*(cur.y-prev.y)};if(axis)q.y=edge;else q.x=edge;out.push_back(q);}
        if(in)out.push_back(cur);prev=cur;pv=cv;pin=in;
    }
    return out;
}
// Keeps one side of the diagonal x - y = x0 - y0: lower (x - y >= x0 - y0) or upper.
std::vector<Point> clipDiagonal(const std::vector<Point> &poly,float x0,float y0,bool lower) {
    std::vector<Point> out;if(poly.empty())return out;
    auto side=[&](Point p){float s=(p.x-x0)-(p.y-y0);return lower?s:-s;};
    Point prev=poly.back();float ps=side(prev);
    for(Point cur:poly) {
        float cs=side(cur);
        if((cs>=0)!=(ps>=0)){float t=ps/(ps-cs);out.push_back({prev.x+t*(cur.x-prev.x),prev.y+t*(cur.y-prev.y)});}
        if(cs>=0)out.push_back(cur);prev=cur;ps=cs;
    }
    return out;
}
float area(const std::vector<Point> &p) {
    float a=0;for(size_t n=0;n<p.size();++n){Point q=p[n],r=p[(n+1)%p.size()];a+=q.x*r.y-r.x*q.y;}
    return std::abs(a)*0.5f;
}
float segmentDistance(float px,float py,const Seg &s) {
    float ex=s.bx-s.ax,ey=s.by-s.ay,l=ex*ex+ey*ey;
    float t=l>0?std::clamp(((px-s.ax)*ex+(py-s.ay)*ey)/l,0.0f,1.0f):0;
    return std::hypot(px-s.ax-ex*t,py-s.ay-ey*t);
}
Seg lineSeg(const line_t &l) {return {units(l.v1->x),units(l.v1->y),units(l.v2->x),units(l.v2->y)};}

// Cuts a convex polygon into pieces that are each linear in the grid:
// 128-unit regions, quartered down to 8-unit boxes only where there is wear,
// worn boxes into 4-unit cell triangles. visit(piece, kind, level, centre x,
// y): kind 0 a fine triangle, 1 a plain region of 8-32 units (split along
// its diagonal, which holds relief's 32-unit diagonal), 2 a bigger plain
// region (the caller cuts it by relief's grid if it needs to).
template<class F> void splitRegion(int g,const std::vector<Point> &poly,int level,int kx,int ky,F &visit,bool diagonal) {
    float size=fineBox*(1<<level),x0=kx*size,y0=ky*size;
    auto box=clipAxis(clipAxis(clipAxis(clipAxis(poly,1,y0,true),1,y0+size,false),0,x0,true),0,x0+size,false);
    if(box.size()<3||area(box)<1e-4f)return;
    float mx=x0+size*0.5f,my=y0+size*0.5f;
    if(!fineAt(g,level,kx,ky)) {
        if(size>=64){visit(box,2,level,mx,my);return;}
        if(!diagonal){visit(box,1,level,mx,my);return;} // no relief to follow: one piece
        for(int half=0;half<2;++half) {
            auto piece=clipDiagonal(box,x0,y0,half==0);
            if(piece.size()>=3&&area(piece)>=1e-5f)visit(piece,1,level,mx,my);
        }
        return;
    }
    if(level>0) {
        for(int q=0;q<4;++q)splitRegion(g,box,level-1,kx*2+(q&1),ky*2+(q>>1),visit,diagonal);
        return;
    }
    visit(box,3,0,mx,my); // the whole box, flat
    const int cells=(int)(fineBox/cell);
    for(int cy=0;cy<cells;++cy) {
        auto r=clipAxis(clipAxis(box,1,y0+cy*cell,true),1,y0+(cy+1)*cell,false);
        if(r.size()<3)continue;
        for(int cx=0;cx<cells;++cx) {
            auto c=clipAxis(clipAxis(r,0,x0+cx*cell,true),0,x0+(cx+1)*cell,false);
            if(c.size()<3||area(c)<1e-5f)continue;
            for(int half=0;half<2;++half) {
                auto piece=clipDiagonal(c,x0+cx*cell,y0+cy*cell,half==0);
                if(piece.size()>=3&&area(piece)>=1e-6f)visit(piece,0,0,mx,my);
            }
        }
    }
}
// diagonal: plain regions follow relief's diagonals (false where the floor has no relief).
template<class F> void splitFloor(int g,const std::vector<Point> &poly,const float bounds[4],F visit,bool diagonal=true) {
    float size=fineBox*(1<<topLevel);
    for(int ky=(int)std::floor(bounds[1]/size);ky<=(int)std::floor(bounds[3]/size);++ky)
        for(int kx=(int)std::floor(bounds[0]/size);kx<=(int)std::floor(bounds[2]/size);++kx)splitRegion(g,poly,topLevel,kx,ky,visit,diagonal);
}
bool anyFine(int g,const float b[4]) {
    float size=fineBox*(1<<topLevel);
    for(int ky=(int)std::floor(b[1]/size);ky<=(int)std::floor(b[3]/size);++ky)
        for(int kx=(int)std::floor(b[0]/size);kx<=(int)std::floor(b[2]/size);++kx)if(fineAt(g,topLevel,kx,ky))return true;
    return false;
}
// Relief's 32-unit grid triangles of a polygon (for kind 2 regions).
template<class F> void reliefGrid(const std::vector<Point> &poly,F visit) {
    float lo[2]={1e9f,1e9f},hi[2]={-1e9f,-1e9f};
    for(Point p:poly){lo[0]=std::min(lo[0],p.x);lo[1]=std::min(lo[1],p.y);hi[0]=std::max(hi[0],p.x);hi[1]=std::max(hi[1],p.y);}
    const float c=32;
    for(int cy=(int)std::floor(lo[1]/c);cy<=(int)std::floor(hi[1]/c);++cy) {
        auto row=clipAxis(clipAxis(poly,1,cy*c,true),1,(cy+1)*c,false);
        if(row.size()<3)continue;
        for(int cx=(int)std::floor(lo[0]/c);cx<=(int)std::floor(hi[0]/c);++cx) {
            auto box=clipAxis(clipAxis(row,0,cx*c,true),0,(cx+1)*c,false);
            if(box.size()<3||area(box)<1e-3f)continue;
            for(int half=0;half<2;++half){auto piece=clipDiagonal(box,cx*c,cy*c,half==0);if(piece.size()>=3&&area(piece)>=1e-4f)visit(piece);}
        }
    }
}
// Whether an 8-unit box's wear is drawn this frame: near enough and in the
// view cone with a wide margin (boxes outside are flat, out of the picture).
bool boxShown(float cx,float cy) {
    float dx=cx-eye[0],dy=cy-eye[1],d2=dx*dx+dy*dy;
    if(d2>=(fadeEnd+fineBox)*(fadeEnd+fineBox))return false;
    if(coneAll||d2<=48*48)return true;
    // The cone already has a 20 degree margin, wider than a box seen from 48 units.
    return dx*ahead[0]+dy*ahead[1]>=coneCos*std::sqrt(d2);
}

// Flats that are natural ground (worn at any corruption) and flats that
// never wear (functional, metal, tech, liquids).
bool flatNamed(int flat,char name[9]) {
    if(flat<0||flat>=numflats)return false;
    memset(name,0,9);memcpy(name,lumpinfo[firstflat+flat].name,8);return true;
}
bool prefix(const char *name,const char *p) {return strncmp(name,p,strlen(p))==0;}
bool naturalFlat(int flat) {
    char n[9];if(!flatNamed(flat,n))return false;
    static const char *exact[]={"FLAT10","FLOOR7_1","FLAT5_7","FLAT5_8","FLOOR6_1","FLOOR6_2","MFLR8_2","MFLR8_3","MFLR8_4",
                                "FLOOR1_6","FLAT5_6","FLAT5_3","GRNROCK"};
    for(const char *e:exact)if(!strcmp(n,e))return true;
    return prefix(n,"GRASS")||prefix(n,"RROCK")||prefix(n,"SFLR");
}
bool functionalFlat(int flat) {
    char n[9];if(!flatNamed(flat,n))return true;
    static const char *exact[]={"FLAT18","FLAT19","FLAT23","FLAT3","FLAT9","FLOOR4_8","FLOOR5_1","FLAT4","FLAT17","FLAT2",
                                "FLAT22","FLOOR1_7","FLAT20","FLAT5","FLOOR1_1","FLAT14","FLAT5_4","FLAT5_5"};
    for(const char *e:exact)if(!strcmp(n,e))return true;
    static const char *family[]={"CRATOP","CONS1_","COMP01","TLITE","CEIL","FLOOR0_","FLOOR4_","FLOOR5_","GATE","STEP","DEM1_",
                                 "NUKAGE","FWATER","LAVA","BLOOD","SLIME","F_SKY","SWATER"};
    for(const char *f:family)if(prefix(n,f))return true;
    return false;
}
bool metalRiser(int texture) {
    if(texture<=0||texture>=numtextures)return true;
    char n[9];R_TextureName(texture,n);n[8]=0;
    static const char *family[]={"STEP","SUPPORT","METAL","PLAT","DOOR","BIGDOOR","LITE","COMP","SW1","SW2","TEKWALL","EXIT",
                                 "SHAWN","STARTAN","STARG","STARBR","STARGR","SILVER","PIPE","NUKEDGE","SKY","MIDGRATE","CRAT"};
    for(const char *f:family)if(prefix(n,f))return true;
    return false;
}

int settingsKey() {
    if(!settings.edgeWear||settings.edgeWearAmount<=0.001f)return 0;
    return 1+(int)std::lround(std::clamp(settings.edgeWearAmount,0.0f,2.0f)*100)
           +(settings.groundRelief?1000+(int)std::lround(std::clamp(settings.groundReliefAmount,0.0f,2.0f)*100)*1000:0);
}

struct Edge {
    int line,group,lowSide;uint32_t seed;
    float ax,ay,ux,uy,nx,ny,len,zh,rise,d0,irregular,gaps,bites,big;
    std::vector<int> pins,hot;std::vector<std::array<float,3>> items; // nearby pinning and hot lines; pickups (x, y, -), chips (x, y, radius)
};
// Depth and width at t along the edge.
void profileAt(const Edge &e,float t,float &d,float &w) {
    t=std::clamp(t,0.0f,e.len);
    float n1=noise1(t/22+unit(e.seed)*64,e.seed^0x1234567u),n2=noise1(t/7+unit(e.seed>>3)*64,e.seed^0x7654321u);
    float n3=noise1(t/3.5f,e.seed^0x2468aceu),n4=noise1(t/13,e.seed^0x13579bdu),ng=noise1(t/30+5.5f,e.seed^0x5bd1e995u);
    float base=1+e.irregular*((n1-0.5f)*1.3f+(n2-0.5f)*0.6f+(n3-0.5f)*0.18f);
    float gap=1-e.gaps*(1-smooth01((ng-0.22f)/0.22f));
    float bite=0;
    int bin=(int)std::floor(t/20);
    for(int b=bin-1;b<=bin+1;++b) {
        uint32_t h=mix(e.seed,(uint32_t)b,77u);
        if(unit(h)>=e.bites)continue;
        float tc=(b+0.2f+0.6f*unit(h>>5))*20,half=4+6*unit(h>>9)+4*e.big,amp=(0.5f+0.6f*unit(h>>13))*(1+0.5f*e.big);
        float q=(t-tc)/half;
        if(std::abs(q)<1)bite+=amp*(1-q*q)*(1-q*q);
    }
    d=e.d0*std::max(0.0f,base*gap)+e.d0*bite;
    d=std::min({d,1.8f*e.d0,0.6f*e.rise,12.0f});
    w=std::max(1.8f*d,3.0f)*(1+0.3f*n4)+bite*e.d0*0.8f;
    w=std::clamp(w,std::max(1.8f*d,3.0f),24.0f);
}

void build() {
    corners.clear();fineBoxes.clear();risers.clear();leafMeshes.clear();active=false;
    groupOf.assign(numsectors,-1);baseFloor.assign(numsectors,0);
    for(int i=0;i<numsectors;++i)baseFloor[i]=floorZ(&sectors[i]);
    if(!settings.edgeWear||settings.edgeWearAmount<=0.001f||numsectors<=0||floors.size()<(size_t)numsubsectors)return;
    float amount=std::clamp(settings.edgeWearAmount,0.0f,2.0f);
    uint32_t seed=mapHash()^0xed6e3a5bu;
    // Moving and protected sectors (as p_demolish.c): tagged (doors, lifts,
    // crushers, teleport targets, light specials), with a thinker, secret,
    // or behind a special line (manual doors), or closed.
    std::vector<char> moving(numsectors,0),wearable(numsectors,0);
    for(int i=0;i<numsectors;++i)
        if(sectors[i].tag||sectors[i].specialdata||sectors[i].special==9||sectors[i].ceilingheight<=sectors[i].floorheight)moving[i]=1;
    for(int i=0;i<numlines;++i)if(lines[i].special&&lines[i].backsector)moving[lines[i].backsector-sectors]=1;
    for(int i=0;i<numsectors;++i) {
        const sector_t &s=sectors[i];
        if(moving[i]||s.floorpic==skyflatnum||functionalFlat(s.floorpic))continue;
        if((size_t)i<sectorMist.size()&&(sectorMist[i].liquid||sectorMist[i].reflective||sectorMist[i].hot))continue;
        switch(s.special){case 0:case 1:case 2:case 3:case 8:case 12:case 13:case 17:break;default:continue;}
        wearable[i]=1;
    }
    auto midtexture=[](const line_t &l){
        return (l.sidenum[0]>=0&&sides[l.sidenum[0]].midtexture)||(l.sidenum[1]>=0&&sides[l.sidenum[1]].midtexture);
    };
    // Floor groups: wearable sectors joined by plain lines at the same height.
    std::vector<int> parent(numsectors);for(int i=0;i<numsectors;++i)parent[i]=i;
    std::function<int(int)> root=[&](int i){while(parent[i]!=i){parent[i]=parent[parent[i]];i=parent[i];}return i;};
    std::vector<char> flatLine(numlines,0);
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        if(!l.backsector||l.frontsector==l.backsector)continue;
        int f=int(l.frontsector-sectors),b=int(l.backsector-sectors);
        if(!wearable[f]||!wearable[b]||l.frontsector->floorheight!=l.backsector->floorheight||l.special||l.tag||
           (l.flags&ML_SECRET)||midtexture(l))continue;
        flatLine[i]=1;parent[root(f)]=root(b);
    }
    for(int i=0;i<numsectors;++i)if(wearable[i])groupOf[i]=root(i);
    // Hot lines, pickups and the demolition's chips.
    std::vector<int> hotLines;
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        if(l.special||l.tag||(l.flags&ML_SECRET)||moving[l.frontsector-sectors]||(l.backsector&&moving[l.backsector-sectors]))hotLines.push_back(i);
    }
    std::vector<std::array<float,3>> pickups;std::vector<std::array<float,4>> chips;
    for(int i=0;i<numsectors;++i)for(const mobj_t *m=sectors[i].thinglist;m;m=m->snext)
        if(m->flags&MF_SPECIAL)pickups.push_back({units(m->x),units(m->y),0});
    int chipCount=SV_MapMode()?SV_CarveCount():0;
    for(int i=0;i<chipCount;++i){float c[4];if(SV_CarveChip(i,c))chips.push_back({c[0],c[1],c[2],c[3]});}
    // Edges.
    std::vector<Edge> edges;std::vector<int> edgeGroup(numlines,-1);
    int steps=0,drops=0;
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        if(!l.backsector||l.frontsector==l.backsector||l.special||l.tag||(l.flags&ML_SECRET)||midtexture(l))continue;
        bool frontHigh=l.frontsector->floorheight>l.backsector->floorheight;
        const sector_t *high=frontHigh?l.frontsector:l.backsector,*low=frontHigh?l.backsector:l.frontsector;
        int hi=int(high-sectors),lo=int(low-sectors);
        float rise=units(high->floorheight-low->floorheight);
        if(rise<8||!wearable[hi]||moving[lo]||low->floorpic==skyflatnum)continue;
        float zh=units(high->floorheight);
        if(units(std::min(high->ceilingheight,low->ceilingheight))-zh<32)continue;
        int lowSide=frontHigh?1:0;
        if(l.sidenum[lowSide]<0||metalRiser(sides[l.sidenum[lowSide]].bottomtexture))continue;
        float c=sectorCorruption(hi),strength=smooth01((c-0.3f)/0.25f);
        bool natural=naturalFlat(high->floorpic);
        if(natural)strength=std::max(strength,0.85f);
        if(strength<0.05f)continue;
        Seg s=lineSeg(l);float dx=s.bx-s.ax,dy=s.by-s.ay,len=std::hypot(dx,dy);
        if(len<8)continue;
        Edge e{};
        e.line=i;e.group=groupOf[hi];e.lowSide=lowSide;e.seed=mix(seed,(uint32_t)i,0xe1u);
        e.ax=s.ax;e.ay=s.ay;e.ux=dx/len;e.uy=dy/len;e.len=len;e.zh=zh;e.rise=rise;
        // Front is right of v1->v2: the right normal (dy, -dx) points into the front.
        e.nx=frontHigh?e.uy:-e.uy;e.ny=frontHigh?-e.ux:e.ux;
        bool stoneHell=c>0.6f&&sectorHellKind(hi)==0,flesh=c>0.6f&&sectorHellKind(hi)==1;
        float d0=rise<24?1.8f+0.09f*rise:rise<48?4.0f+0.045f*(rise-24):5.1f+std::min(0.025f*(rise-48),2.4f);
        d0*=(0.7f+0.3f*strength)*(stoneHell?1.15f:flesh?0.95f:1.0f)*amount;
        e.d0=std::min({d0,10.0f,0.45f*rise});
        e.big=std::clamp((rise-24)/40,0.0f,1.0f);
        e.irregular=(0.45f+0.45f*e.big+(stoneHell?0.15f:0)+(natural?0.1f:0))*(flesh?0.7f:1.0f);
        e.gaps=0.55f*(1-e.big)*(stoneHell?0.7f:1.0f);
        e.bites=0.2f+0.25f*e.big+(stoneHell?0.1f:0);
        edges.push_back(std::move(e));edgeGroup[i]=groupOf[hi];
        (rise>=48?drops:steps)++;
    }
    if(edges.empty()){fprintf(stderr,"Edge wear: no eligible edges\n");return;}
    uint64_t began=SDL_GetTicksNS();
    const float maxWidth=24,reach=maxWidth+8+pinZero+pinRamp;
    auto touches=[&](const line_t &l,int g){
        return groupOf[l.frontsector-sectors]==g||(l.backsector&&groupOf[l.backsector-sectors]==g);
    };
    for(auto &e:edges) {
        float lo[2]={std::min(e.ax,e.ax+e.ux*e.len),std::min(e.ay,e.ay+e.uy*e.len)};
        float hi[2]={std::max(e.ax,e.ax+e.ux*e.len),std::max(e.ay,e.ay+e.uy*e.len)};
        auto near=[&](const Seg &s,float r){
            return std::max(s.ax,s.bx)>=lo[0]-r&&std::min(s.ax,s.bx)<=hi[0]+r&&std::max(s.ay,s.by)>=lo[1]-r&&std::min(s.ay,s.by)<=hi[1]+r;
        };
        for(int i=0;i<numlines;++i) {
            const line_t &l=lines[i];
            if(l.frontsector==l.backsector||!touches(l,e.group)||flatLine[i]||edgeGroup[i]==e.group)continue;
            if(near(lineSeg(l),reach))e.pins.push_back(i);
        }
        for(int i:hotLines)if(near(lineSeg(lines[i]),reach+hotZero+hotRamp))e.hot.push_back(i);
        for(const auto &p:pickups)if(p[0]>=lo[0]-reach-96&&p[0]<=hi[0]+reach+96&&p[1]>=lo[1]-reach-96&&p[1]<=hi[1]+reach+96)e.items.push_back({p[0],p[1],-1});
        for(const auto &c:chips) {
            // Only chips at this edge's floor (the demolition's stair chips), not wall corners above it.
            float r=c[3];
            if(std::abs(c[2]-e.zh)>16)continue;
            if(c[0]>=lo[0]-reach-r&&c[0]<=hi[0]+reach+r&&c[1]>=lo[1]-reach-r&&c[1]<=hi[1]+reach+r)e.items.push_back({c[0],c[1],r});
        }
        // Fades shared by every contribution at a point (pins, hot lines, pickups, chips).
        auto fade=[&](float x,float y){
            float f=1;
            for(int i:e.pins){float d=segmentDistance(x,y,lineSeg(lines[i]));if(d<pinZero+pinRamp)f*=smooth01((d-pinZero)/pinRamp);if(f<=0)return 0.0f;}
            for(int i:e.hot){float d=segmentDistance(x,y,lineSeg(lines[i]));if(d<hotZero+hotRamp)f*=smooth01((d-hotZero)/hotRamp);if(f<=0)return 0.0f;}
            for(const auto &p:e.items) {
                float d=std::hypot(x-p[0],y-p[1]);
                if(p[2]<0){if(d<hotZero+hotRamp)f*=smooth01((d-hotZero)/hotRamp);}
                else if(d<p[2]+12)f*=smooth01((d-p[2]-2)/10);
                if(f<=0)return 0.0f;
            }
            return f;
        };
        // End bites: crumbled corners where the edge ends (pins keep them off walls).
        float endBite[2][4];int endCount=0;
        for(int end=0;end<2;++end) {
            uint32_t h=mix(e.seed,(uint32_t)end,0xb17eu);
            if(unit(h)>=0.35f+0.3f*e.big)continue;
            float t=end?e.len-2:2,inset=1+2*unit(h>>7);
            float r=std::max(5.0f,(2.4f+0.8f*unit(h>>11))*e.d0),depth=e.d0*(0.8f+0.5f*unit(h>>15));
            endBite[endCount][0]=e.ax+e.ux*t+e.nx*inset;endBite[endCount][1]=e.ay+e.uy*t+e.ny*inset;
            endBite[endCount][2]=std::min(r,maxWidth);endBite[endCount][3]=std::min(depth,std::min(0.6f*e.rise,12.0f));++endCount;
        }
        int cx0=(int)std::floor((lo[0]-maxWidth-10)/cell),cx1=(int)std::ceil((hi[0]+maxWidth+10)/cell);
        int cy0=(int)std::floor((lo[1]-maxWidth-10)/cell),cy1=(int)std::ceil((hi[1]+maxWidth+10)/cell);
        for(int cy=cy0;cy<=cy1;++cy)for(int cx=cx0;cx<=cx1;++cx) {
            float x=cx*cell,y=cy*cell,px=x-e.ax,py=y-e.ay;
            float t=px*e.ux+py*e.uy,s=px*e.nx+py*e.ny;
            if(t<-8||t>e.len+8||s<-6||s>maxWidth)continue;
            float d,w;profileAt(e,t,d,w);
            float value=0;
            if(s<w&&d>0.05f) {
                float q=1-std::max(s,0.0f)/w;
                float taper=t<0?smooth01(1+t/8):t>e.len?smooth01(1-(t-e.len)/8):1;
                value=-d*q*q*taper;
            }
            for(int n=0;n<endCount;++n) {
                float r=std::hypot(x-endBite[n][0],y-endBite[n][1])/endBite[n][2];
                if(r<1&&s>-6)value=std::min(value,-endBite[n][3]*(1-r*r)*(1-r*r));
            }
            if(value>-minDepth)continue;
            value*=fade(x,y);
            if(value>-minDepth)continue;
            WCorner &c=corners[cornerKey(e.group,cx,cy)];
            c.h=std::min(c.h,value);
            // Every cell sharing this corner is cut into grid triangles.
            for(int oy=-1;oy<=0;++oy)for(int ox=-1;ox<=0;++ox)
                markFine(e.group,(int)std::floor((cx+ox)*cell/fineBox),(int)std::floor((cy+oy)*cell/fineBox));
        }
    }
    // Slope and shade per corner: slopes darker (less overhead light), and a
    // little grit so the worn band reads at a distance.
    for(auto &[key,c]:corners) {
        int g=(int)(key>>42),cx=(int)((key>>21)&0x1fffffu),cy=(int)(key&0x1fffffu);
        if(cx&0x100000)cx-=0x200000;
        if(cy&0x100000)cy-=0x200000;
        c.gx=(cornerAt(g,cx+1,cy).h-cornerAt(g,cx-1,cy).h)/(2*cell);
        c.gy=(cornerAt(g,cx,cy+1).h-cornerAt(g,cx,cy-1).h)/(2*cell);
        float slope2=c.gx*c.gx+c.gy*c.gy;
        float grit=(unit(mix(seed,(uint32_t)cx,(uint32_t)cy))-0.5f)*0.06f*std::min(1.0f,-c.h/2);
        c.shade=-0.8f*(1-1/std::sqrt(1+slope2))+grit-0.012f*std::min(-c.h,6.0f);
    }
    // Leaves of the groups that have wear near them.
    leafMeshes.assign(numsubsectors,{});
    size_t vertices=0,leaves=0;
    for(int i=0;i<numsubsectors;++i) {
        const auto &poly=floors[i];if(poly.size()<3)continue;
        int sector=int(subsectors[i].sector-sectors),g=groupOf[sector];
        if(g<0)continue;
        const auto &b=floorBounds[i];
        float bounds[4]={b[0],b[1],b[2],b[3]};
        if(!anyFine(g,bounds))continue;
        LeafMesh &mesh=leafMeshes[i];mesh.handled=true;++leaves;
        splitFloor(g,poly,bounds,[&](const std::vector<Point> &piece,int kind,int level,float mx,float my){
            if(kind==3){Piece p;p.cx=mx;p.cy=my;p.level=0;p.kind=0;
                for(size_t n=1;n+1<piece.size();++n)p.flat.insert(p.flat.end(),{piece[0],piece[n],piece[n+1]});
                mesh.pieces.push_back(std::move(p));return;}
            if(mesh.pieces.empty()||mesh.pieces.back().cx!=mx||mesh.pieces.back().cy!=my||mesh.pieces.back().level!=level||mesh.pieces.back().kind!=kind) {
                Piece p;p.cx=mx;p.cy=my;p.level=level;p.kind=kind;mesh.pieces.push_back(std::move(p));
            }
            Piece &out=mesh.pieces.back();
            auto vert=[&](Point p,bool fine){
                EVert v{p.x,p.y,0,0,0,0,0,0,0,0};
                if(fine) {
                    v.h=gridLerp(g,p.x,p.y,[](const WCorner &c){return c.h;});
                    v.gx=gridLerp(g,p.x,p.y,[](const WCorner &c){return c.gx;});
                    v.gy=gridLerp(g,p.x,p.y,[](const WCorner &c){return c.gy;});
                    v.shade=gridLerp(g,p.x,p.y,[](const WCorner &c){return c.shade;});
                }
                float r[4];
                if(groundReliefRaw(p.x,p.y,sector,r)){v.rh=r[0];v.rgx=r[1];v.rgy=r[2];v.rshade=r[3];out.relief=out.relief||std::abs(r[0])>1e-4f||std::abs(r[3])>1e-4f;}
                return v;
            };
            auto fan=[&](const std::vector<Point> &poly,std::vector<EVert> &to,bool fine,bool relief){
                EVert first=vert(poly[0],fine),previous=vert(poly[1],fine);
                if(!relief){first.rh=first.rgx=first.rgy=first.rshade=0;previous.rh=previous.rgx=previous.rgy=previous.rshade=0;}
                for(size_t n=2;n<poly.size();++n) {
                    EVert next=vert(poly[n],fine);
                    if(!relief)next.rh=next.rgx=next.rgy=next.rshade=0;
                    to.insert(to.end(),{first,previous,next});previous=next;
                }
            };
            if(kind<2){fan(piece,out.verts,kind==0,true);return;}
            bool relief=out.relief;out.relief=false;
            fan(piece,out.verts,false,false);
            reliefGrid(piece,[&](const std::vector<Point> &cellPiece){fan(cellPiece,out.reliefVerts,false,true);});
            if(!out.relief)out.reliefVerts.clear();
            out.relief=out.relief||relief;
        },groundReliefSector(sector));
        for(const auto &p:mesh.pieces) {
            mesh.relief=mesh.relief||p.relief;
            vertices+=p.verts.size()+p.reliefVerts.size();
            if(p.kind==0){mesh.worn[0]=std::min(mesh.worn[0],p.cx-fineBox);mesh.worn[1]=std::min(mesh.worn[1],p.cy-fineBox);
                          mesh.worn[2]=std::max(mesh.worn[2],p.cx+fineBox);mesh.worn[3]=std::max(mesh.worn[3],p.cy+fineBox);}
        }
    }
    // Risers: split where the line crosses the grid (x = 4i, y = 4j, x - y = 4k).
    size_t riserPoints=0;
    for(const auto &e:edges) {
        std::vector<float> ts={0,e.len};
        float bx=e.ax+e.ux*e.len,by=e.ay+e.uy*e.len;
        auto crossings=[&](float a,float b){
            if(std::abs(b-a)<1e-6f)return;
            float lo=std::min(a,b),hi=std::max(a,b);
            for(float k=std::ceil(lo/cell)*cell;k<=hi;k+=cell){float t=(k-a)/(b-a)*e.len;if(t>0&&t<e.len)ts.push_back(t);}
        };
        crossings(e.ax,bx);crossings(e.ay,by);crossings(e.ax-e.ay,bx-by);
        std::sort(ts.begin(),ts.end());
        Riser r;r.lowSide=e.lowSide;r.top=e.zh;r.nx=e.nx;r.ny=e.ny;bool any=false;
        float last=-1;
        for(float t:ts) {
            if(t-last<1e-3f&&!r.points.empty())continue;
            last=t;
            float x=e.ax+e.ux*t,y=e.ay+e.uy*t;
            // Evaluate in the grid triangle on the high side (the field is continuous there anyway).
            float h=gridLerp(e.group,x+e.nx*0.01f,y+e.ny*0.01f,[](const WCorner &c){return c.h;});
            if(h<-0.01f)any=true;
            r.points.push_back({t/e.len,h,x,y});
        }
        if(!any)continue;
        riserPoints+=r.points.size();
        risers[e.line]=std::move(r);
    }
    checkEdges.clear();
    for(const auto &e:edges)if(risers.count(e.line))checkEdges.push_back({e.line,e.ax,e.ay,e.ux,e.uy,e.nx,e.ny,e.len,e.rise});
    active=leaves>0||!risers.empty();
    std::unordered_set<int> groups;for(const auto &e:edges)groups.insert(e.group);
    fprintf(stderr,"Edge wear: %zu edges (%d steps, %d drops) in %zu floor groups, %zu worn corners, %zu leaves, %zu vertices, "
            "%zu risers (%zu points), %d demolition chips kept clear, amount %.2f, %.1f ms\n",
            edges.size(),steps,drops,groups.size(),corners.size(),leaves,vertices,risers.size(),riserPoints,(int)chips.size(),amount,
            (SDL_GetTicksNS()-began)/1e6);
    if(M_CheckParm((char*)"-edgewearlog"))
        for(const auto &e:edges)if(risers.count(e.line))
            fprintf(stderr,"Edge wear: line %d %.0f %.0f -> %.0f %.0f rise %.0f d0 %.1f group %d\n",e.line,e.ax,e.ay,
                    e.ax+e.ux*e.len,e.ay+e.uy*e.len,e.rise,e.d0,e.group);
}

float fadeAt(float x,float y) {
    float d=std::hypot(x-eye[0],y-eye[1]);
    return std::clamp((fadeEnd-d)/(fadeEnd-fadeStart),0.0f,1.0f);
}
// Whether any worn box of the bounds can be drawn: near enough and not
// wholly outside the view cone (with its margin).
bool boundsShown(const float b[4]) {
    float nx=std::clamp(eye[0],b[0],b[2]),ny=std::clamp(eye[1],b[1],b[3]);
    if(std::hypot(nx-eye[0],ny-eye[1])>=fadeEnd)return false;
    if(coneAll||(eye[0]>=b[0]-48&&eye[0]<=b[2]+48&&eye[1]>=b[1]-48&&eye[1]<=b[3]+48))return true;
    // Outside when every corner is beyond the same edge of the cone.
    float s=std::sqrt(std::max(0.0f,1-coneCos*coneCos));
    float lx=ahead[0]*coneCos-ahead[1]*s,ly=ahead[1]*coneCos+ahead[0]*s; // left edge
    float rx=ahead[0]*coneCos+ahead[1]*s,ry=ahead[1]*coneCos-ahead[0]*s; // right edge
    int beyondLeft=0,beyondRight=0;
    for(int k=0;k<4;++k) {
        float x=(k&1?b[2]:b[0])-eye[0],y=(k&2?b[3]:b[1])-eye[1];
        if(lx*y-ly*x>0)++beyondLeft;
        if(rx*y-ry*x<0)++beyondRight;
    }
    return beyondLeft<4&&beyondRight<4;
}
bool sectorStatic(int sector) {
    return sector>=0&&(size_t)sector<baseFloor.size()&&std::abs(floorZ(&sectors[sector])-baseFloor[sector])<0.01f;
}
// Sun facing and shade from the combined slope (as ground relief).
void shadeVertex(Vertex &v,float gx,float gy,float shade) {
    bool sun=settings.sun&&sunLevel>0;
    const float *s=sunDirection;float flat=std::max(s[2],0.2f);
    float loud=settings.autoDetailDebug?4.0f:1.0f;
    float facing=0;
    if(sun) {
        float len=std::sqrt(gx*gx+gy*gy+1);
        facing=std::clamp(((-gx*s[0]-gy*s[1]+s[2])/len-s[2])/flat,-0.3f,0.3f)*0.7f;
    }
    v.sunU=facing*loud;v.sunV=std::max(shade*loud,-0.9f);
}
// -edgewearcheck (use with -nomonsters): walk the player up and down across
// the middle of every blunted edge with the game's own P_TryMove (the solid
// map's collision included), settling on the floor after each step, and
// check steps up to 24 units are climbed, higher ones block, and walking off
// always works. Paths crossing other lines, specials or near pickups are
// skipped. The player is put back afterwards.
void movementCheck() {
    player_t &player=players[consoleplayer];mobj_t *mo=player.mo;
    if(!mo)return;
    fixed_t ox=mo->x,oy=mo->y,oz=mo->z;angle_t oa=mo->angle;
    float radius=units(mo->radius);
    int tested=0,climbed=0,blocked=0,descended=0,wrong=0,skipped=0;
    auto crosses=[](float ax,float ay,float bx,float by,const line_t &l){
        Seg s=lineSeg(l);
        auto cross=[](float ax,float ay,float bx,float by,float cx,float cy){return (bx-ax)*(cy-ay)-(by-ay)*(cx-ax);};
        float d1=cross(s.ax,s.ay,s.bx,s.by,ax,ay),d2=cross(s.ax,s.ay,s.bx,s.by,bx,by);
        float d3=cross(ax,ay,bx,by,s.ax,s.ay),d4=cross(ax,ay,bx,by,s.bx,s.by);
        return ((d1>0)!=(d2>0))&&((d3>0)!=(d4>0));
    };
    auto walk=[&](float sx,float sy,float ex,float ey){
        if(!P_TeleportMove(mo,(fixed_t)(sx*FRACUNIT),(fixed_t)(sy*FRACUNIT)))return -1;
        mo->z=mo->floorz;mo->momx=mo->momy=mo->momz=0;
        for(int k=1;k<=16;++k) {
            float x=sx+(ex-sx)*k/16,y=sy+(ey-sy)*k/16;
            if(!P_TryMove(mo,(fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT)))break;
            mo->z=mo->floorz;
        }
        bool reached=std::hypot(units(mo->x)-ex,units(mo->y)-ey)<0.5f;
        if(!reached)fprintf(stderr,"Edge wear check: stopped at %.1f %.1f z %.1f (floor %.1f ceiling %.1f) on the way %.0f %.0f -> %.0f %.0f\n",
                            units(mo->x),units(mo->y),units(mo->z),units(mo->floorz),units(mo->ceilingz),sx,sy,ex,ey);
        return reached?1:0;
    };
    for(const auto &e:checkEdges) {
        float mx=e.ax+e.ux*e.len*0.5f,my=e.ay+e.uy*e.len*0.5f,reach=radius+8;
        float sx=mx-e.nx*reach,sy=my-e.ny*reach,ex=mx+e.nx*reach,ey=my+e.ny*reach;
        bool clean=e.len>=2*radius+8&&!(lines[e.line].flags&ML_BLOCKING); // impassable by the map's own flag
        for(int i=0;i<numlines&&clean;++i) {
            if(i==e.line)continue;
            const line_t &l=lines[i];
            Seg sg=lineSeg(l);
            // Other lines within the player's radius of the path would change the test.
            float d=std::min({segmentDistance(sg.ax,sg.ay,{sx,sy,ex,ey}),segmentDistance(sg.bx,sg.by,{sx,sy,ex,ey}),
                              segmentDistance(sx,sy,sg),segmentDistance(ex,ey,sg),segmentDistance(mx,my,sg)});
            if(!crosses(sx,sy,ex,ey,l)&&d>=radius+2)continue;
            // Climbable plain lines (the next stair) may be on the way; walls, specials and big steps may not.
            if(!l.backsector||l.special||l.tag||(l.flags&ML_BLOCKING)||
               std::abs(units(l.frontsector->floorheight-l.backsector->floorheight))>24||
               units(std::min(l.frontsector->ceilingheight,l.backsector->ceilingheight)-
                     std::max(l.frontsector->floorheight,l.backsector->floorheight))<56)clean=false;
        }
        for(int i=0;i<numsectors&&clean;++i)for(const mobj_t *m=sectors[i].thinglist;m&&clean;m=m->snext)
            if(m!=mo&&(m->flags&(MF_SPECIAL|MF_SOLID|MF_SHOOTABLE))&&segmentDistance(units(m->x),units(m->y),{sx,sy,ex,ey})<64)clean=false;
        // Both ends must have room to stand (a low ceiling blocks for its own reasons).
        for(float px:{0.0f,1.0f}) {
            const sector_t *at=R_PointInSubsector((fixed_t)((px?ex:sx)*FRACUNIT),(fixed_t)((px?ey:sy)*FRACUNIT))->sector;
            if(units(at->ceilingheight-at->floorheight)<57)clean=false;
            if(!px&&e.rise>24&&units(at->ceilingheight)-units(at->floorheight)-e.rise<57)clean=false;
        }
        if(!clean){++skipped;continue;}
        int up=walk(sx,sy,ex,ey),down=walk(ex,ey,sx,sy);
        if(up<0||down<0){++skipped;continue;}
        ++tested;
        bool expectUp=e.rise<=24;
        if(up&&expectUp)++climbed;else if(!up&&!expectUp)++blocked;else ++wrong;
        if(down)++descended;else ++wrong;
        fprintf(stderr,"Edge wear check: line %d rise %.0f up %s down %s%s\n",e.line,e.rise,up?"crossed":"blocked",
                down?"crossed":"blocked",(up!=0)!=expectUp||!down?"  <-- UNEXPECTED":"");
    }
    P_TeleportMove(mo,ox,oy);mo->z=oz;mo->angle=oa;mo->momx=mo->momy=mo->momz=0;
    player.viewz=mo->z+player.viewheight;
    fprintf(stderr,"Edge wear check E%dM%d: %d blunted edges walked (%d skipped): %d climbed (<= 24), %d blocked (> 24), "
            "%d walked off, %d unexpected\n",gameepisode,gamemap,tested,skipped,climbed,blocked,descended,wrong);
}
} // namespace

void edgeWearFrame(const Uniforms &camera) {
    eye[0]=camera.eye[0];eye[1]=camera.eye[1];
    float fx=camera.forward[0],fy=camera.forward[1],fl=std::hypot(fx,fy);
    if(fl>1e-4f){ahead[0]=fx/fl;ahead[1]=fy/fl;}
    float half=std::atan(1/std::max(camera.projection[0],0.1f))+20*doomPi/180;
    coneAll=fl<0.5f||half>=doomPi;coneCos=std::cos(half);
    static const bool profiling=M_CheckParm((char*)"-profilegeometry")!=0;
    static size_t total=0;static double totalMs=0;static int frames=0;
    if(profiling&&active){total+=emitted;totalMs+=emitMs;if(++frames==128){fprintf(stderr,"3D edge wear: %zu vertices, %.3f ms a frame (last: worn %zu fine-flat %zu small %zu big %zu)\n",total/frames,totalMs/frames,emittedKind[3],emittedKind[0],emittedKind[1],emittedKind[2]);total=0;totalMs=0;frames=0;}}
    emitted=0;emitMs=0;for(auto &k:emittedKind)k=0;
    if(gamestate!=GS_LEVEL)return;
    int chips=SV_MapMode()?SV_CarveCount():0;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()||builtChips!=chips) {
        builtLevel=r_levelserial;builtKey=settingsKey();builtChips=chips;
        build();
    }
    static unsigned checked=~0u;
    if(checked!=r_levelserial&&leveltime>4&&M_CheckParm((char*)"-edgewearcheck")){checked=r_levelserial;movementCheck();}
}

bool edgeWearCandidates(std::vector<char> &candidate) {
    leafVisible.clear();
    if(!active||!settings.edgeWear||leafMeshes.size()!=(size_t)numsubsectors)return false;
    bool any=false;
    candidate.assign(numsubsectors,0);
    for(int i=0;i<numsubsectors;++i)if(leafMeshes[i].handled&&leafMeshes[i].worn[0]<=leafMeshes[i].worn[2]&&boundsShown(leafMeshes[i].worn)){candidate[i]=1;any=true;}
    return any;
}
void edgeWearVisible(const std::vector<char> &visible) {leafVisible=visible;}
void edgeWearTiming(double ms) {emitMs+=ms;}

bool edgeWearFlat(int leaf,int sector,float z,float light,unsigned mode,std::vector<Vertex> &out) {
    if(!active||!settings.edgeWear||(size_t)leaf>=leafMeshes.size()||!leafMeshes[leaf].handled||!sectorStatic(sector))return false;
    // Not near enough, out of the view or hidden: drawn as usual (its worn
    // boxes would all be flat anyway, so the seams stay closed).
    if((size_t)leaf>=leafVisible.size()||!leafVisible[leaf])return false;
    uint64_t start=SDL_GetPerformanceCounter();
    mode|=MODE_GROUND_RELIEF;
    LeafMesh &mesh=leafMeshes[leaf];
    Packed &pk=mesh.packed;
    // Ready-made vertices (light filled in below): per piece its flat
    // vertices, and per fine box its worn (unfaded) ones with their depth.
    int key=(settings.sun&&sunLevel>0?1:0)|(settings.autoDetailDebug?2:0);
    if(pk.key!=key) {
        pk=Packed{};pk.key=key;
        for(uint32_t n=0;n<mesh.pieces.size();++n) {
            const Piece &piece=mesh.pieces[n];
            Box box{piece.cx,piece.cy,n,(uint32_t)pk.worn.size(),0,(uint32_t)pk.flat.size(),0};
            if(piece.kind==0) {
                for(const EVert &r:piece.verts){Vertex v{r.x,r.y,z+r.h,r.x,-r.y,0,mode};shadeVertex(v,r.gx,r.gy,r.shade);pk.worn.push_back(v);pk.depth.push_back(r.h);}
                for(Point p:piece.flat)pk.flat.push_back({p.x,p.y,z,p.x,-p.y,0,mode&~MODE_GROUND_RELIEF});
            } else for(const EVert &r:piece.verts)pk.flat.push_back({r.x,r.y,z,r.x,-r.y,0,mode&~MODE_GROUND_RELIEF});
            box.wornCount=(uint32_t)pk.worn.size()-box.wornFirst;box.flatCount=(uint32_t)pk.flat.size()-box.flatFirst;
            if(piece.relief) {
                box.relFirst=(uint32_t)pk.rel.size();
                for(const EVert &r:piece.kind==2?piece.reliefVerts:piece.verts) {
                    Vertex v{r.x,r.y,z,r.x,-r.y,0,mode},w=v,q=v;
                    shadeVertex(w,r.gx,r.gy,r.shade);shadeVertex(q,r.rgx,r.rgy,r.rshade);
                    pk.rel.push_back(v);pk.relFade.push_back({r.h,r.rh,w.sunU,q.sunU,w.sunV,q.sunV});
                }
                box.relCount=(uint32_t)pk.rel.size()-box.relFirst;
                box.relFlatFirst=box.relFirst;box.relFlatCount=box.relCount;
                if(piece.kind==0) {
                    // Not worn this frame: the box with relief only, split along its diagonal.
                    box.relFlatFirst=(uint32_t)pk.rel.size();
                    std::vector<Point> poly;
                    if(!piece.flat.empty()){poly.push_back(piece.flat[0]);for(size_t k=0;k<piece.flat.size();k+=3)poly.push_back(piece.flat[k+1]);poly.push_back(piece.flat.back());} // the fan back to its polygon
                    float x0=piece.cx-fineBox*0.5f,y0=piece.cy-fineBox*0.5f;
                    for(int half=0;half<2&&poly.size()>=3;++half) {
                        auto part=clipDiagonal(poly,x0,y0,half==0);
                        if(part.size()<3||area(part)<1e-5f)continue;
                        for(size_t k=1;k+1<part.size();++k)for(Point p:{part[0],part[k],part[k+1]}) {
                            float r[4]={0,0,0,0};groundReliefRaw(p.x,p.y,sector,r);
                            Vertex v{p.x,p.y,z,p.x,-p.y,0,mode},q=v;shadeVertex(q,r[1],r[2],r[3]);
                            pk.rel.push_back(v);pk.relFade.push_back({0,r[0],0,q.sunU,0,q.sunV});
                        }
                    }
                    box.relFlatCount=(uint32_t)pk.rel.size()-box.relFlatFirst;
                }
            }
            pk.boxes.push_back(box);
        }
    }
    size_t first=out.size();
    const float nearStart=(fadeStart-fineBox)*(fadeStart-fineBox);
    float reliefStart,reliefEnd;groundReliefFadeRange(reliefStart,reliefEnd);
    int lastRegion[2]={INT_MIN,INT_MIN};bool lastShown=false;
    for(const Box &box:pk.boxes) {
        const Piece &piece=mesh.pieces[box.piece];
        bool relief=false;
        if(piece.relief) {
            int rx=(int)std::floor(piece.cx/128),ry=(int)std::floor(piece.cy/128);
            if(rx!=lastRegion[0]||ry!=lastRegion[1]){lastRegion[0]=rx;lastRegion[1]=ry;lastShown=groundReliefShown(sector,piece.cx,piece.cy);}
            relief=lastShown;
        }
        bool worn=piece.kind==0&&boxShown(box.cx,box.cy);
        if(!relief&&!worn){out.insert(out.end(),pk.flat.begin()+box.flatFirst,pk.flat.begin()+box.flatFirst+box.flatCount);emittedKind[piece.kind]+=box.flatCount;continue;}
        if(!relief) {
            float ex=box.cx-eye[0],ey=box.cy-eye[1];
            size_t at=out.size();
            out.insert(out.end(),pk.worn.begin()+box.wornFirst,pk.worn.begin()+box.wornFirst+box.wornCount);
            emittedKind[3]+=box.wornCount;
            if(ex*ex+ey*ey>=nearStart)
                // Fading: the worn vertices scaled toward the flat floor (shading too, near enough linear).
                for(uint32_t k=0;k<box.wornCount;++k) {
                    Vertex &v=out[at+k];
                    float f=std::clamp((fadeEnd-std::sqrt((v.x-eye[0])*(v.x-eye[0])+(v.y-eye[1])*(v.y-eye[1])))/(fadeEnd-fadeStart),0.0f,1.0f);
                    v.z=z+pk.depth[box.wornFirst+k]*f;v.sunU*=f;v.sunV*=f;
                }
            continue;
        }
        // With relief drawn here: both fades per vertex (shading summed, near enough).
        size_t at=out.size();
        uint32_t relFirst=worn?box.relFirst:box.relFlatFirst,relCount=worn?box.relCount:box.relFlatCount;
        out.insert(out.end(),pk.rel.begin()+relFirst,pk.rel.begin()+relFirst+relCount);
        for(uint32_t k=0;k<relCount;++k) {
            Vertex &v=out[at+k];const Fade &q=pk.relFade[relFirst+k];
            float d=std::sqrt((v.x-eye[0])*(v.x-eye[0])+(v.y-eye[1])*(v.y-eye[1]));
            float f=worn?std::clamp((fadeEnd-d)/(fadeEnd-fadeStart),0.0f,1.0f):0,rf=std::clamp((reliefEnd-d)/(reliefEnd-reliefStart),0.0f,1.0f);
            v.z=z+q.h*f+q.rh*rf;v.sunU=q.fw*f+q.fr*rf;v.sunV=std::max(q.sw*f+q.sr*rf,-0.9f);
        }
        emittedKind[worn?3:piece.kind]+=relCount;
    }
    for(size_t n=first;n<out.size();++n)out[n].light=light;
    emitted+=out.size()-first;
    emitMs+=1000.0*(SDL_GetPerformanceCounter()-start)/SDL_GetPerformanceFrequency();
    return true;
}

bool edgeWearWall(std::vector<Vertex> &out,const line_t &line,int side,Point a,Point b,float bottom,float top,
                  float u,float anchor,float light,unsigned mode,unsigned seed) {
    if(!active||!settings.edgeWear||risers.empty())return false;
    auto it=risers.find(int(&line-lines));
    if(it==risers.end()||it->second.lowSide!=side||std::abs(top-it->second.top)>0.01f)return false;
    const sector_t *high=side?line.frontsector:line.backsector;
    if(!high||!sectorStatic(int(high-sectors))||!sectorStatic(int(sides[line.sidenum[side]].sector-sectors)))return false;
    const Riser &riser=it->second;
    const auto &points=riser.points;
    float len=std::hypot(b.x-a.x,b.y-a.y);
    bool shown=false;
    auto corner=[&](const RiserPoint &p,bool upper){
        float frac=side?1-p.t:p.t,h=shown?p.h*fadeAt(p.x,p.y):0;
        float z=upper?top+h+std::min(lipSkirt,-h):bottom;
        z=std::max(z,bottom);
        Vertex v{p.x,p.y,z,u+len*frac,anchor-z,light,mode};
        bakeWallCoordinates(line,side,len*frac,v,true);v.statics=seed;
        return v;
    };
    size_t n=points.size();
    for(size_t k=0;k+1<n;++k) {
        // In the side's own order, from a to b.
        const RiserPoint &p=side?points[n-1-k]:points[k],&q=side?points[n-2-k]:points[k+1];
        // The floor's 8-unit box this piece of the lip belongs to (just inside the high side).
        float mx=(p.x+q.x)*0.5f+riser.nx*0.01f,my=(p.y+q.y)*0.5f+riser.ny*0.01f;
        shown=boxShown((std::floor(mx/fineBox)+0.5f)*fineBox,(std::floor(my/fineBox)+0.5f)*fineBox);
        quad(out,corner(p,true),corner(q,true),corner(q,false),corner(p,false));
    }
    return true;
}

bool edgeWearSplit(int sector,const std::vector<Point> &poly,std::vector<std::array<float,3>> &triangles) {
    if(!active||!settings.edgeWear||poly.size()<3||sector<0||(size_t)sector>=groupOf.size()||groupOf[sector]<0||!sectorStatic(sector))return false;
    int g=groupOf[sector];
    float bounds[4]={1e9f,1e9f,-1e9f,-1e9f};
    for(Point p:poly){bounds[0]=std::min(bounds[0],p.x);bounds[1]=std::min(bounds[1],p.y);bounds[2]=std::max(bounds[2],p.x);bounds[3]=std::max(bounds[3],p.y);}
    float nx=std::clamp(eye[0],bounds[0],bounds[2]),ny=std::clamp(eye[1],bounds[1],bounds[3]);
    if(std::hypot(nx-eye[0],ny-eye[1])>=fadeEnd)return false;
    if(!anyFine(g,bounds))return false;
    splitFloor(g,poly,bounds,[&](const std::vector<Point> &piece,int kind,int level,float mx,float my){
        (void)level;
        if(kind==3)return;
        bool relief=groundReliefShown(sector,mx,my),worn=kind==0&&boxShown(mx,my);
        auto vert=[&](Point p)->std::array<float,3>{
            float h=worn?gridLerp(g,p.x,p.y,[](const WCorner &c){return c.h;})*fadeAt(p.x,p.y):0,r[4];
            if(relief&&groundReliefRaw(p.x,p.y,sector,r))h+=r[0]*groundReliefFade(p.x,p.y);
            return {p.x,p.y,h};
        };
        auto fan=[&](const std::vector<Point> &poly){
            auto first=vert(poly[0]),previous=vert(poly[1]);
            for(size_t n=2;n<poly.size();++n){auto next=vert(poly[n]);triangles.insert(triangles.end(),{first,previous,next});previous=next;}
        };
        if(kind==2&&relief)reliefGrid(piece,fan);else fan(piece);
    });
    return !triangles.empty();
}

void edgeWearShutdown() {
    corners.clear();fineBoxes.clear();risers.clear();leafMeshes.clear();groupOf.clear();baseFloor.clear();
    active=false;builtLevel=~0u;builtKey=-1;builtChips=-1;
}
} // namespace doom3d
