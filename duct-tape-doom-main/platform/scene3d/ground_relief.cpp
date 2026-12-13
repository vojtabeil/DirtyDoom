/* [personal] Ground relief: small, purely visual unevenness of the ground
   under the sky (and, weaker, of natural rock and dirt floors indoors), so
   outdoor floors no longer look perfectly flat. Gameplay never sees it:
   collision, things' heights, hitscan and projectiles stay on Doom's plane.

   The ground is a piecewise-linear height field on a world grid of 32-unit
   cells, each split along the same diagonal: every BSP leaf is clipped to
   the grid triangles and its vertices take the linear height of the grid
   triangle they lie in, so neighbouring leaves (and decals clipped the same
   way) meet without cracks whatever their own vertices. The corners' heights
   are a deterministic noise field (seeded from a hash of the map lumps, as
   autodetail.cpp does) that only goes down, at most a few units: soft hollows
   between undisturbed stretches, and a little grain. Amplitude fades to 0
   towards every "pinning" line: walls, steps, lines with specials, two-sided
   middle textures and the edges of floors that get no relief (liquids,
   damaging floors, doors, lifts and other tagged sectors, teleporters, metal
   and tech plates), so seams with walls and neighbours stay closed.

   Shading: the corners also keep the field's slope and its curvature; the
   vertices carry how much more or less the slope faces the sun (vSun.x,
   scaled in world.frag by the sun's visibility) and a darker-hollow,
   lighter-ridge factor (vSun.y), both under MODE_GROUND_RELIEF. The bake,
   sun shadows and contact shading are looked up by xy and keep working.

   Far away the relief fades out (fadeStart-fadeEnd) and leaves wholly past it
   are drawn as before, as are leaves well outside the view (seams between
   them and relief leaves stay out of the picture), which keeps the
   per-frame cost small. Props, floor
   cards, blood, sprite shadows and things resting on the floor sample the
   same (faded) height so they sit on the ground instead of above hollows.
   Settings: groundRelief, groundReliefAmount; autoDetailDebug exaggerates
   the shading. */
#include "internal.h"

namespace doom3d {
namespace {
constexpr float cell=32;          // Grid cell size in map units.
constexpr float baseDepth=2.5f;   // Deepest hollow at amount 1, in units.
constexpr float pinZero=46;       // No relief this close to a pinning line (>= cell diagonal).
constexpr float pinRamp=40;       // Then it grows to full over this distance.
constexpr float fadeStart=384,fadeEnd=704;
constexpr float block=96;         // Pinning line buckets.

struct Corner { float h=0,gx=0,gy=0,shade=0; };
struct RVert { float x,y,h,gx,gy,shade; };
// A leaf's floor in chunks of the world grid (chunkCells cells square),
// each drawn with relief or flat (its own piece of the leaf polygon) as a
// whole, the same for every leaf in it.
constexpr int chunkCells=4;
constexpr float chunkSize=cell*chunkCells;
struct Chunk { int kx,ky; std::vector<Point> flat; std::vector<RVert> verts; };
struct Leaf { bool relief=false; std::vector<Chunk> chunks; };
struct Seg { float ax,ay,bx,by; };

unsigned builtLevel=~0u;int builtKey=-1;
uint32_t seed=0;
std::vector<float> amplitude,baseFloor;
std::vector<Leaf> leaves;
std::unordered_map<uint64_t,Corner> corners;
std::vector<Seg> pins;
std::vector<std::vector<int>> buckets;
float bucketOrigin[2]={0,0};int bucketWidth=0,bucketHeight=0;
size_t emitted=0; // vertices drawn this frame (-profilegeometry)
float eye[2]={0,0},ahead[2]={1,0},coneCos=0,coneAngle=0; // the view's direction and how wide relief is drawn around it

uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
// The map's identity, as autodetail.cpp's mapLump/mapHash.
int mapLump() {
    char name[9];
    if(gamemode==commercial)snprintf(name,sizeof(name),"MAP%02d",gamemap);
    else snprintf(name,sizeof(name),"E%dM%d",gameepisode,gamemap);
    return W_CheckNumForName(name);
}
uint32_t mapHash(int lump) {
    if(lump<0)return hash32((uint32_t)gameepisode*7919u+(uint32_t)gamemap*104729u+0x51ed270bu);
    uint32_t h=2166136261u;
    for(int part:{ML_THINGS,ML_LINEDEFS,ML_SIDEDEFS,ML_VERTEXES,ML_SECTORS}) {
        int length=W_LumpLength(lump+part);
        if(length>0)h=fnv(h,(const unsigned char*)W_CacheLumpNum(lump+part,PU_CACHE),(size_t)length);
    }
    return h;
}

// How much relief a floor flat takes under the sky and indoors, from its
// class in texture-classes.json: natural ground fully (and a little indoors),
// paving and stone less, plates, grates, panels, lifts and liquids not at all.
struct FlatRelief { const char *name; float outdoor,indoor; };
const FlatRelief flatTable[]={
    // dirt, rock, hell stone, grass (DOOM II)
    {"FLAT10",1,0.45f},{"FLOOR7_1",1,0.45f},{"FLAT5_7",1,0.45f},{"FLAT5_8",1,0.45f},{"FLOOR6_2",1,0.45f},
    {"MFLR8_2",1,0.45f},{"MFLR8_4",1,0.45f},{"FLOOR6_1",1,0.45f},{"FLOOR1_6",1,0.45f},{"GRASS1",1,0.45f},
    {"GRASS2",1,0.45f},{"GRNROCK",1,0.45f},{"RROCK",1,0.45f},
    // wood and tech panels used as outdoor ground (E4M1)
    {"FLAT5_1",0.6f,0},{"FLAT5_2",0.6f,0},{"CEIL1_1",0.6f,0},{"CEIL5_2",0.35f,0},{"CEIL5_1",0.35f,0},
    // hard and functional surfaces
    {"FLAT18",0,0},{"FLAT19",0,0},{"FLAT23",0,0},{"FLAT3",0,0},{"FLAT9",0,0},{"FLOOR4_8",0,0},{"FLOOR5_1",0,0},
    {"FLAT4",0,0},{"CRATOP",0,0},{"CONS1_",0,0},{"COMP01",0,0},{"TLITE",0,0},{"FLAT17",0,0},{"FLAT2",0,0},
    {"FLAT22",0,0},{"FLOOR1_7",0,0},{"CEIL1_2",0,0},{"CEIL1_3",0,0},{"CEIL3_",0,0},{"CEIL4_",0,0},{"FLAT20",0,0},
    {"FLAT5",0,0},{"FLOOR0_",0,0},{"FLOOR1_1",0,0},{"FLOOR4_1",0,0},{"FLOOR4_5",0,0},{"FLOOR4_6",0,0},
    {"FLOOR5_2",0,0},{"FLOOR5_3",0,0},{"FLOOR5_4",0,0},{"GATE",0,0},{"STEP",0,0},{"FLAT14",0,0},{"FLAT5_3",0,0},
    {"DEM1_",0,0},{"NUKAGE",0,0},{"FWATER",0,0},{"LAVA",0,0},{"BLOOD",0,0},{"SLIME",0,0},{"F_SKY",0,0},
};
void flatFactors(int flat,float &outdoor,float &indoor) {
    outdoor=0.7f;indoor=0; // stone, marble, flesh, PWAD flats
    if(flat<0||flat>=numflats)return;
    char name[9]={};memcpy(name,lumpinfo[firstflat+flat].name,8);
    // Longest matching entry: FLAT5_1 before FLAT5.
    size_t best=0;
    for(const auto &f:flatTable) {
        size_t n=strlen(f.name);
        bool exact=strcmp(name,f.name)==0,prefix=strncmp(name,f.name,n)==0;
        // Bare names (FLAT5, FLAT2, FLAT3...) match exactly; names ending in _ or a family prefix match as prefixes.
        bool family=f.name[n-1]=='_'||!strcmp(f.name,"CRATOP")||!strcmp(f.name,"TLITE")||!strcmp(f.name,"GATE")||!strcmp(f.name,"STEP")||
                    !strcmp(f.name,"RROCK")||!strcmp(f.name,"NUKAGE")||!strcmp(f.name,"FWATER")||!strcmp(f.name,"LAVA")||
                    !strcmp(f.name,"BLOOD")||!strcmp(f.name,"SLIME")||!strcmp(f.name,"F_SKY");
        if((exact||(family&&prefix))&&n>best) {best=n;outdoor=f.outdoor;indoor=f.indoor;}
    }
}

int settingsKey() {return settings.groundRelief?1+(int)std::lround(std::clamp(settings.groundReliefAmount,0.0f,2.0f)*100):0;}

// Which sectors a line's special can move.
std::vector<char> movableSectors() {
    std::vector<char> moving(numsectors,0);
    std::unordered_set<int> tags;
    for(int i=0;i<numlines;++i)if(lines[i].special&&lines[i].tag)tags.insert(lines[i].tag);
    for(int i=0;i<numsectors;++i)if((sectors[i].tag&&tags.count(sectors[i].tag))||sectors[i].tag==19001)moving[i]=1;
    // Manual doors and lifts move the sector behind the line.
    for(int i=0;i<numlines;++i)if(lines[i].special&&!lines[i].tag&&lines[i].backsector)moving[lines[i].backsector-sectors]=1;
    return moving;
}

float sectorAmplitude(int i,const std::vector<char> &moving) {
    const sector_t &s=sectors[i];
    if(s.floorpic==skyflatnum||moving[i])return 0;
    if((size_t)i<sectorMist.size()&&(sectorMist[i].liquid||sectorMist[i].reflective||sectorMist[i].hot))return 0;
    switch(s.special) {case 0:case 1:case 2:case 3:case 8:case 9:case 12:case 13:case 17:break;default:return 0;}
    float outdoor,indoor;flatFactors(s.floorpic,outdoor,indoor);
    bool sky=s.ceilingpic==skyflatnum;
    if(!sky&&units(s.ceilingheight-s.floorheight)<56)return 0;
    return baseDepth*std::clamp(settings.groundReliefAmount,0.0f,2.0f)*(sky?outdoor:indoor);
}

float segmentDistance(float px,float py,const Seg &s) {
    float ex=s.bx-s.ax,ey=s.by-s.ay,l=ex*ex+ey*ey;
    float t=l>0?std::clamp(((px-s.ax)*ex+(py-s.ay)*ey)/l,0.0f,1.0f):0;
    return std::hypot(px-s.ax-ex*t,py-s.ay-ey*t);
}
float pinDistance(float x,float y) {
    int bx=(int)std::floor((x-bucketOrigin[0])/block),by=(int)std::floor((y-bucketOrigin[1])/block);
    if(bx<0||by<0||bx>=bucketWidth||by>=bucketHeight)return 0;
    float best=pinZero+pinRamp;
    for(int n:buckets[(size_t)by*bucketWidth+bx])best=std::min(best,segmentDistance(x,y,pins[n]));
    return best;
}

float smooth(float t) {t=std::clamp(t,0.0f,1.0f);return t*t*t*(t*(t*6-15)+10);}
float valueNoise(float x,float y,uint32_t s) {
    float fx=std::floor(x),fy=std::floor(y);int ix=(int)fx,iy=(int)fy;
    float u=smooth(x-fx),v=smooth(y-fy);
    float a=hashUnit(ix,iy,s),b=hashUnit(ix+1,iy,s),c=hashUnit(ix,iy+1,s),d=hashUnit(ix+1,iy+1,s);
    return a+(b-a)*u+(c-a)*v+(a-b-c+d)*u*v;
}
// The ground's shape at a point, 0 (undisturbed) to 1 (deepest).
float shapeAt(float x,float y) {
    float low=0.62f*valueNoise(x/120,y/120,seed)+0.38f*valueNoise(x/56+17.3f,y/56-9.1f,seed^0x5bd1e995u);
    float t=std::clamp((low-0.36f)/0.42f,0.0f,1.0f),hollow=t*t*(3-2*t);
    float grain=valueNoise(x/64-3.7f,y/64+5.9f,seed^0x27d4eb2fu);
    return 0.8f*hollow+0.2f*grain;
}
// The full field: downward offset from the floor plane.
float fieldAt(float x,float y) {
    const subsector_t *sub=R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT));
    if(!sub||!sub->sector)return 0;
    float a=amplitude[sub->sector-sectors];if(a<=0)return 0;
    float d=pinDistance(x,y);if(d<=pinZero)return 0;
    float m=std::clamp((d-pinZero)/pinRamp,0.0f,1.0f);m=m*m*(3-2*m);
    return -a*m*shapeAt(x,y);
}
uint64_t cornerKey(int cx,int cy) {return (uint64_t)(uint32_t)cx<<32|(uint32_t)cy;}
const Corner &cornerAt(int cx,int cy) {
    auto it=corners.find(cornerKey(cx,cy));
    if(it!=corners.end())return it->second;
    Corner c;float x=cx*cell,y=cy*cell;
    c.h=fieldAt(x,y);
    const float e=8;
    float east=fieldAt(x+e,y),west=fieldAt(x-e,y),north=fieldAt(x,y+e),south=fieldAt(x,y-e);
    c.gx=(east-west)/(2*e);c.gy=(north-south)/(2*e);
    // Hollows darker, ridges and rims lighter: curvature over a cell, plus depth.
    const float r=32;
    float around=(fieldAt(x+r,y)+fieldAt(x-r,y)+fieldAt(x,y+r)+fieldAt(x,y-r))*0.25f;
    float bend=around-c.h; // > 0 in a bowl
    c.shade=std::clamp(-bend*0.14f,-0.09f,0.09f)+c.h*0.035f;
    return corners.emplace(cornerKey(cx,cy),c).first->second;
}
// Linear interpolation inside the grid triangle holding (x, y): lower
// triangle (0,0),(1,0),(1,1) where u>=v, upper (0,0),(1,1),(0,1).
template<class F> float gridLerp(int cx,int cy,float u,float v,F get) {
    float c00=get(cornerAt(cx,cy)),c11=get(cornerAt(cx+1,cy+1));
    if(u>=v) {float c10=get(cornerAt(cx+1,cy));return c00+u*(c10-c00)+v*(c11-c10);}
    float c01=get(cornerAt(cx,cy+1));return c00+v*(c01-c00)+u*(c11-c01);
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
// Keeps the side of the cell's diagonal: lower (u-v >= 0) or upper.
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
// Splits a convex polygon by the grid triangles; visit(piece, cx, cy) for
// each convex piece inside one grid triangle.
template<class F> void splitByGrid(const std::vector<Point> &poly,F visit) {
    float lo[2]={1e9f,1e9f},hi[2]={-1e9f,-1e9f};
    for(Point p:poly){lo[0]=std::min(lo[0],p.x);lo[1]=std::min(lo[1],p.y);hi[0]=std::max(hi[0],p.x);hi[1]=std::max(hi[1],p.y);}
    int x0=(int)std::floor(lo[0]/cell),x1=(int)std::floor(hi[0]/cell),y0=(int)std::floor(lo[1]/cell),y1=(int)std::floor(hi[1]/cell);
    for(int cy=y0;cy<=y1;++cy) {
        auto row=clipAxis(clipAxis(poly,1,cy*cell,true),1,(cy+1)*cell,false);
        if(row.size()<3)continue;
        for(int cx=x0;cx<=x1;++cx) {
            auto box=clipAxis(clipAxis(row,0,cx*cell,true),0,(cx+1)*cell,false);
            if(box.size()<3||area(box)<1e-3f)continue;
            for(int half=0;half<2;++half) {
                auto piece=clipDiagonal(box,cx*cell,cy*cell,half==0);
                if(piece.size()<3||area(piece)<1e-4f)continue;
                visit(piece,cx,cy);
            }
        }
    }
}

void build() {
    leaves.clear();corners.clear();pins.clear();buckets.clear();amplitude.assign(numsectors,0);baseFloor.assign(numsectors,0);
    for(int i=0;i<numsectors;++i)baseFloor[i]=units(sectors[i].floorheight);
    if(!settings.groundRelief||numsectors<=0||floors.size()<(size_t)numsubsectors)return;
    seed=mapHash(mapLump())^0x9e3779b9u;
    auto moving=movableSectors();
    bool any=false;
    for(int i=0;i<numsectors;++i){amplitude[i]=sectorAmplitude(i,moving);any=any||amplitude[i]>0;}
    if(!any)return;
    // Pinning lines: everything but two-sided, special-free lines between
    // relief floors of the same height and amplitude without a middle texture.
    float lo[2]={1e9f,1e9f},hi[2]={-1e9f,-1e9f};
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        Seg s={units(l.v1->x),units(l.v1->y),units(l.v2->x),units(l.v2->y)};
        lo[0]=std::min({lo[0],s.ax,s.bx});lo[1]=std::min({lo[1],s.ay,s.by});hi[0]=std::max({hi[0],s.ax,s.bx});hi[1]=std::max({hi[1],s.ay,s.by});
        const sector_t *f=l.frontsector,*b=l.backsector;
        bool open=f&&b&&!l.special&&f->floorheight==b->floorheight&&amplitude[f-sectors]>0&&
                  std::abs(amplitude[f-sectors]-amplitude[b-sectors])<1e-3f&&
                  !(l.sidenum[0]>=0&&sides[l.sidenum[0]].midtexture)&&!(l.sidenum[1]>=0&&sides[l.sidenum[1]].midtexture);
        if((!f||amplitude[f-sectors]<=0)&&(!b||amplitude[b-sectors]<=0))continue; // between floors without relief
        if(!open)pins.push_back(s);
    }
    bucketOrigin[0]=lo[0]-block;bucketOrigin[1]=lo[1]-block;
    bucketWidth=(int)std::ceil((hi[0]-lo[0])/block)+3;bucketHeight=(int)std::ceil((hi[1]-lo[1])/block)+3;
    buckets.assign((size_t)bucketWidth*bucketHeight,{});
    const float reach=pinZero+pinRamp;
    for(int n=0;n<(int)pins.size();++n) {
        const Seg &s=pins[n];
        int bx0=(int)std::floor((std::min(s.ax,s.bx)-reach-bucketOrigin[0])/block),bx1=(int)std::floor((std::max(s.ax,s.bx)+reach-bucketOrigin[0])/block);
        int by0=(int)std::floor((std::min(s.ay,s.by)-reach-bucketOrigin[1])/block),by1=(int)std::floor((std::max(s.ay,s.by)+reach-bucketOrigin[1])/block);
        for(int by=std::max(0,by0);by<=std::min(bucketHeight-1,by1);++by)
            for(int bx=std::max(0,bx0);bx<=std::min(bucketWidth-1,bx1);++bx) {
                // Only buckets the line can actually reach.
                float cx=bucketOrigin[0]+(bx+0.5f)*block,cy=bucketOrigin[1]+(by+0.5f)*block;
                if(segmentDistance(cx,cy,s)<=reach+block*0.7072f)buckets[(size_t)by*bucketWidth+bx].push_back(n);
            }
    }
    leaves.resize(numsubsectors);
    for(int i=0;i<numsubsectors;++i) {
        const auto &poly=floors[i];if(poly.size()<3)continue;
        int sector=int(subsectors[i].sector-sectors);
        if(amplitude[sector]<=0)continue;
        Leaf &leaf=leaves[i];bool moved=false;
        const auto &b=floorBounds[i];
        for(int ky=(int)std::floor(b[1]/chunkSize);ky<=(int)std::floor(b[3]/chunkSize);++ky) {
            auto row=clipAxis(clipAxis(poly,1,ky*chunkSize,true),1,(ky+1)*chunkSize,false);
            if(row.size()<3)continue;
            for(int kx=(int)std::floor(b[0]/chunkSize);kx<=(int)std::floor(b[2]/chunkSize);++kx) {
                auto part=clipAxis(clipAxis(row,0,kx*chunkSize,true),0,(kx+1)*chunkSize,false);
                if(part.size()<3||area(part)<1e-3f)continue;
                Chunk chunk{kx,ky,{},{}};bool bumped=false;
                for(size_t n=1;n+1<part.size();++n)chunk.flat.insert(chunk.flat.end(),{part[0],part[n],part[n+1]});
                splitByGrid(part,[&](const std::vector<Point> &piece,int cx,int cy) {
                    auto vert=[&](Point p) {
                        float u=p.x/cell-cx,v=p.y/cell-cy;
                        RVert r{p.x,p.y,gridLerp(cx,cy,u,v,[](const Corner &c){return c.h;}),gridLerp(cx,cy,u,v,[](const Corner &c){return c.gx;}),
                                gridLerp(cx,cy,u,v,[](const Corner &c){return c.gy;}),gridLerp(cx,cy,u,v,[](const Corner &c){return c.shade;})};
                        if(std::abs(r.h)>1e-3f||std::abs(r.shade)>1e-3f)bumped=true;
                        return r;
                    };
                    RVert first=vert(piece[0]),previous=vert(piece[1]);
                    for(size_t n=2;n<piece.size();++n){RVert next=vert(piece[n]);chunk.verts.insert(chunk.verts.end(),{first,previous,next});previous=next;}
                });
                if(!bumped)chunk.verts.clear(); // flat anyway
                moved=moved||bumped;
                leaf.chunks.push_back(std::move(chunk));
            }
        }
        leaf.relief=moved;
        if(!moved)leaf.chunks.clear();
    }
}
float fadeAt(float x,float y) {
    float dx=x-eye[0],dy=y-eye[1],d=std::sqrt(dx*dx+dy*dy);
    return std::clamp((fadeEnd-d)/(fadeEnd-fadeStart),0.0f,1.0f);
}
// Whether chunk (kx, ky) is drawn with relief this frame: near enough and
// within the view cone (with its margin).
bool chunkShown(int kx,int ky) {
    float x0=kx*chunkSize,y0=ky*chunkSize;
    float nx=std::clamp(eye[0],x0,x0+chunkSize),ny=std::clamp(eye[1],y0,y0+chunkSize);
    if(std::hypot(nx-eye[0],ny-eye[1])>=fadeEnd)return false;
    if(coneCos<=-1)return true;
    float cx=x0+chunkSize*0.5f-eye[0],cy=y0+chunkSize*0.5f-eye[1],d=std::hypot(cx,cy),r=chunkSize*0.7072f;
    if(d<=r+cell)return true;
    float along=(cx*ahead[0]+cy*ahead[1])/d,spread=std::asin(std::min(1.0f,r/d));
    return std::acos(std::clamp(along,-1.0f,1.0f))-spread<=coneAngle;
}
bool sectorActive(int sector) {
    if(builtLevel!=r_levelserial||sector<0||(size_t)sector>=amplitude.size()||amplitude[sector]<=0)return false;
    return std::abs(floorZ(&sectors[sector])-baseFloor[sector])<0.01f;
}
} // namespace

void groundReliefFrame(const Uniforms &camera) {
    eye[0]=camera.eye[0];eye[1]=camera.eye[1];
    static const bool profiling=M_CheckParm((char*)"-profilegeometry")!=0;
    static size_t total=0;static int frames=0;
    if(profiling){total+=emitted;if(++frames==128){fprintf(stderr,"3D ground relief: %zu vertices a frame\n",total/frames);total=0;frames=0;}}
    emitted=0;
    // Leaves out of view (with a wide margin) are drawn flat: the seams
    // between them and relief leaves stay outside the picture.
    float fx=camera.forward[0],fy=camera.forward[1],fl=std::hypot(fx,fy);
    if(fl>1e-4f){ahead[0]=fx/fl;ahead[1]=fy/fl;}
    float half=std::atan(1/std::max(camera.projection[0],0.1f))+20*doomPi/180;
    // Steep looks up or down see around the feet too.
    coneCos=fl<0.5f||half>=doomPi?-2.0f:std::cos(half);coneAngle=half;
    if(gamestate!=GS_LEVEL)return;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()) {
        builtLevel=r_levelserial;builtKey=settingsKey();
        uint64_t began=SDL_GetTicksNS();
        build();
        size_t count=0;for(const Leaf &l:leaves)for(const Chunk &c:l.chunks)count+=c.verts.size();
        if(!leaves.empty())fprintf(stderr,"3D ground relief: %zu vertices, %zu corners, %zu pinning lines in %.1f ms\n",
                                   count,corners.size(),pins.size(),(SDL_GetTicksNS()-began)/1e6);
    }
}

bool groundReliefFlat(int leaf,int sector,float z,float light,unsigned mode,std::vector<Vertex> &out) {
    if(!settings.groundRelief||(size_t)leaf>=leaves.size()||!leaves[leaf].relief||!sectorActive(sector))return false;
    const auto &b=floorBounds[leaf];
    float nx=std::clamp(eye[0],b[0],b[2]),ny=std::clamp(eye[1],b[1],b[3]);
    if(std::hypot(nx-eye[0],ny-eye[1])>=fadeEnd)return false;
    bool sun=settings.sun&&sunLevel>0;
    const float *s=sunDirection;float flat=std::max(s[2],0.2f);
    float loud=settings.autoDetailDebug?5.0f:1.0f;
    mode|=MODE_GROUND_RELIEF;
    for(const Chunk &chunk:leaves[leaf].chunks) {
      if(chunk.verts.empty()||!chunkShown(chunk.kx,chunk.ky)) {
        for(Point p:chunk.flat)out.push_back({p.x,p.y,z,p.x,-p.y,light,mode&~MODE_GROUND_RELIEF});
        continue;
      }
      emitted+=chunk.verts.size();
      for(const RVert &r:chunk.verts) {
        float f=fadeAt(r.x,r.y);
        Vertex v{r.x,r.y,z+r.h*f,r.x,-r.y,light,mode};
        float facing=0;
        if(sun&&f>0) {
            float gx=r.gx*f,gy=r.gy*f,len=std::sqrt(gx*gx+gy*gy+1);
            facing=std::clamp(((-gx*s[0]-gy*s[1]+s[2])/len-s[2])/flat,-0.3f,0.3f)*0.7f;
        }
        v.sunU=facing*loud;v.sunV=r.shade*f*loud;
        out.push_back(v);
      }
    }
    return true;
}

float groundReliefAt(float x,float y,int sector) {
    if(!settings.groundRelief||!sectorActive(sector))return 0;
    float f=fadeAt(x,y);if(f<=0)return 0;
    int cx=(int)std::floor(x/cell),cy=(int)std::floor(y/cell);
    if(!chunkShown((int)std::floor(x/chunkSize),(int)std::floor(y/chunkSize)))return 0;
    // Only corners near relief leaves exist; elsewhere the ground is flat.
    for(uint64_t k:{cornerKey(cx,cy),cornerKey(cx+1,cy),cornerKey(cx,cy+1),cornerKey(cx+1,cy+1)})if(!corners.count(k))return 0;
    return gridLerp(cx,cy,x/cell-cx,y/cell-cy,[](const Corner &c){return c.h;})*f;
}

// [personal] For edge wear (edge_wear.cpp), which draws the floors along
// blunted edges itself and adds the relief there: the unfaded relief at a
// point (height, slope x and y, shade; false where the ground is flat), its
// fade with distance, and whether the relief is drawn at all around (x, y)
// this frame (the chunk's view test), so both meet without cracks.
bool groundReliefRaw(float x,float y,int sector,float out[4]) {
    if(!settings.groundRelief||!sectorActive(sector))return false;
    int cx=(int)std::floor(x/cell),cy=(int)std::floor(y/cell);
    for(uint64_t k:{cornerKey(cx,cy),cornerKey(cx+1,cy),cornerKey(cx,cy+1),cornerKey(cx+1,cy+1)})if(!corners.count(k))return false;
    float u=x/cell-cx,v=y/cell-cy;
    out[0]=gridLerp(cx,cy,u,v,[](const Corner &c){return c.h;});
    out[1]=gridLerp(cx,cy,u,v,[](const Corner &c){return c.gx;});
    out[2]=gridLerp(cx,cy,u,v,[](const Corner &c){return c.gy;});
    out[3]=gridLerp(cx,cy,u,v,[](const Corner &c){return c.shade;});
    return true;
}
float groundReliefFade(float x,float y) {return fadeAt(x,y);}
bool groundReliefSector(int sector) {return settings.groundRelief&&sectorActive(sector);}
void groundReliefFadeRange(float &start,float &end) {start=fadeStart;end=fadeEnd;}
bool groundReliefShown(int sector,float x,float y) {
    return settings.groundRelief&&sectorActive(sector)&&chunkShown((int)std::floor(x/chunkSize),(int)std::floor(y/chunkSize));
}

bool groundReliefSplit(int sector,const std::vector<Point> &poly,std::vector<std::array<float,3>> &triangles) {
    triangles.clear();
    if(edgeWearSplit(sector,poly,triangles))return true; // [personal] blunted edges (and the relief beside them)
    if(!settings.groundRelief||poly.size()<3||!sectorActive(sector))return false;
    bool moved=false;
    splitByGrid(poly,[&](const std::vector<Point> &piece,int cx,int cy) {
        bool known=true;
        for(uint64_t k:{cornerKey(cx,cy),cornerKey(cx+1,cy),cornerKey(cx,cy+1),cornerKey(cx+1,cy+1)})known=known&&corners.count(k);
        known=known&&chunkShown((int)std::floor((float)cx/chunkCells),(int)std::floor((float)cy/chunkCells));
        auto vert=[&](Point p)->std::array<float,3> {
            float h=known?gridLerp(cx,cy,p.x/cell-cx,p.y/cell-cy,[](const Corner &c){return c.h;})*fadeAt(p.x,p.y):0;
            if(h!=0)moved=true;
            return {p.x,p.y,h};
        };
        auto first=vert(piece[0]),previous=vert(piece[1]);
        for(size_t n=2;n<piece.size();++n){auto next=vert(piece[n]);triangles.insert(triangles.end(),{first,previous,next});previous=next;}
    });
    if(!moved)triangles.clear();
    return moved;
}

void groundReliefShutdown() {
    leaves.clear();corners.clear();pins.clear();buckets.clear();amplitude.clear();baseFloor.clear();builtLevel=~0u;builtKey=-1;
}
} // namespace doom3d
