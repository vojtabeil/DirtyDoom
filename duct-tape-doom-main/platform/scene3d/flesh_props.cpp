/* [personal] Flesh voxel objects: the late-episode overgrowth (ideas doc 2.11,
   M03/M07/M08/M09/M11). Procedural voxel models built here in code, one per
   instance (every mass, sac and membrane is its own shape: lobes, noise and
   a small shape grammar seeded per instance), drawn through the same voxel
   instance path as Cheello's models and the detail props (VoxelInstance,
   world.vert's local mesh, MODE_VOXEL lighting), so they take the same
   sector light, bake, lamp tint and contact darkening. Purely visual.

   Models (1 voxel = 1 map unit, colours snapped to PLAYPAL in pixel-art
   ramps: dark reds with purple shadows, charred browns in stone/fire hell,
   bone, sparse wet highlights):
   - corner masses: lumpy lobed growths fused into concave wall corners,
     built for the corner's actual angle, climbing a little up both walls;
   - seam masses along the wall/floor joint; some engulf a pipe that comes
     out of the wall and goes back in, or a grey tech box;
   - bone fused into flesh: half-buried rib cages, a skull, long bones;
   - ceiling sacs (one to three, on sinew stalks) and cocoons whose wrapping
     shows a vague human silhouette (now and then a hand or a boot);
   - membranes stretched across upper corners: one-voxel sheets, dithered,
     with sinew edges and veins (the "translucent" look);
   - pustule clusters at wall feet (some burst); viscera piles (gut coils,
     dark organs, bone bits, a blood film) by gore and corpses.
   Large masses and sacs breathe: a slow stepped horizontal swell (about one
   voxel, anchored at the wall) and brightness, deterministic phase.

   Placement (deterministic: FNV-1a over the map's lumps, THINGS lump, never
   live mobjs) by the shared corruption gradient: density follows
   smoothstep(0.4, 0.9, sectorCorruption) (nothing below ~0.4: none in E1),
   flesh-kind sectors far more than stone/fire ones. Concentrated in concave
   corners, by hell textures, around gore, in dead-end rooms. Never in
   liquids, damaging, sky, door, lift, teleporter or moving sectors; at
   least 64 units + reach from lines with specials (switches, doors, lifts,
   teleporters), 64 from items, starts and teleport destinations, 128 from
   keys; no overlap with any other line (masses touch only the walls they
   grow from, and only one-sided walls, so nothing pokes into another room);
   not where they would narrow a passage under ~56 units. Caps per sector
   and per map.

   Settings: fleshProps, fleshPropsAmount (0-2, 1 clearly visible in E3/E4),
   fleshPulseProps. autoDetailDebug paints them in loud colours (a colour
   per kind). -fleshpropsgallery shows every kind in rows before the first
   player start; -fleshpropslog lists every instance; -fleshpropsprofile
   prints the per-frame cost. */
#include "internal.h"
#include "../voxel_model.h"
#include <memory>

namespace doom3d {
namespace {
enum Kind { F_CORNER,F_SEAM,F_ENGULF,F_BONE,F_SAC,F_COCOON,F_MEMBRANE,F_PUSTULES,F_VISCERA,F_COUNT };
const char *kindNames[F_COUNT]={"corner","seam","engulf","bone","sac","cocoon","membrane","pustules","viscera"};
bool hangingKind(int k) {return k==F_SAC||k==F_COCOON||k==F_MEMBRANE;}
bool bigKind(int k) {return k==F_CORNER||k==F_SEAM||k==F_ENGULF||k==F_BONE;}
bool breathing(int k) {return k==F_CORNER||k==F_SEAM||k==F_ENGULF||k==F_SAC||k==F_COCOON;}
// Image and voxel mesh keys: keyBase-n, n counting up for the whole session
// (never reused: the GPU keeps meshes by key).
constexpr int keyBase=-62000000,keySpan=4000000;
int nextKey=0;

enum Mat : uint8_t { M_NONE,M_FLESH,M_VEIN,M_BONE,M_PUS,M_STEEL,M_RUST,M_MEMBRANE,M_BOOT,M_BLOOD,M_SKIN,M_PANEL,M_GUT,M_ORGAN,M_SINEW,M_HOLE };

// ---- Palette ----------------------------------------------------------------------
struct Rgb { float r,g,b; };
Rgb operator*(Rgb a,float f) {return {a.r*f,a.g*f,a.b*f};}
int paletteIndex(Rgb c) {
    static std::unordered_map<uint32_t,int> cache;
    int r=std::clamp((int)std::lround(c.r*255),0,255),g=std::clamp((int)std::lround(c.g*255),0,255),b=std::clamp((int)std::lround(c.b*255),0,255);
    uint32_t key=(uint32_t)(r>>1)<<14|(uint32_t)(g>>1)<<7|(uint32_t)(b>>1);
    auto found=cache.find(key);if(found!=cache.end())return found->second;
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    int best=0,dist=INT_MAX;
    for(int i=0;i<256;++i){int dr=pal[i*3]-r,dg=pal[i*3+1]-g,db=pal[i*3+2]-b;int d=dr*dr*3+dg*dg*4+db*db*2;if(d<dist){dist=d;best=i;}}
    cache[key]=best;return best;
}
Rgb paletteRgb(int index) {
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    return {pal[index*3]/255.0f,pal[index*3+1]/255.0f,pal[index*3+2]/255.0f};
}
// Ramps, darkest first. Flesh tones: 0 red, 1 purple, 2 charred brown.
const Rgb fleshRamps[3][5]={
    {{0.20f,0.04f,0.05f},{0.34f,0.07f,0.07f},{0.48f,0.12f,0.10f},{0.62f,0.21f,0.17f},{0.74f,0.34f,0.28f}},
    {{0.17f,0.05f,0.12f},{0.29f,0.09f,0.18f},{0.42f,0.15f,0.24f},{0.56f,0.24f,0.31f},{0.68f,0.36f,0.41f}},
    {{0.14f,0.07f,0.05f},{0.25f,0.11f,0.07f},{0.36f,0.16f,0.10f},{0.48f,0.23f,0.14f},{0.60f,0.32f,0.22f}}};
const Rgb purpleShadow[2]={{0.13f,0.04f,0.11f},{0.22f,0.07f,0.17f}};
const Rgb wetHighlight={0.86f,0.60f,0.52f};
struct Ramp { const Rgb *c; int n; };
Ramp rampFor(int mat,int tone) {
    static const Rgb vein[3]={{0.16f,0.04f,0.11f},{0.24f,0.05f,0.14f},{0.50f,0.07f,0.09f}};
    static const Rgb bone[4]={{0.50f,0.43f,0.32f},{0.63f,0.56f,0.42f},{0.74f,0.67f,0.52f},{0.83f,0.77f,0.62f}};
    static const Rgb pus[3]={{0.52f,0.42f,0.24f},{0.66f,0.56f,0.34f},{0.78f,0.70f,0.46f}};
    static const Rgb steel[4]={{0.18f,0.18f,0.20f},{0.26f,0.26f,0.28f},{0.34f,0.34f,0.36f},{0.43f,0.43f,0.45f}};
    static const Rgb rust[3]={{0.26f,0.14f,0.08f},{0.36f,0.20f,0.11f},{0.45f,0.26f,0.14f}};
    static const Rgb membrane[4]={{0.30f,0.11f,0.18f},{0.42f,0.18f,0.25f},{0.53f,0.27f,0.32f},{0.64f,0.38f,0.41f}};
    static const Rgb boot[3]={{0.11f,0.10f,0.09f},{0.17f,0.15f,0.13f},{0.24f,0.21f,0.18f}};
    static const Rgb blood[2]={{0.19f,0.01f,0.02f},{0.27f,0.02f,0.03f}};
    static const Rgb skin[3]={{0.48f,0.34f,0.28f},{0.60f,0.45f,0.36f},{0.70f,0.54f,0.44f}};
    static const Rgb panel[3]={{0.12f,0.13f,0.15f},{0.17f,0.19f,0.21f},{0.23f,0.25f,0.27f}};
    static const Rgb gut[4]={{0.42f,0.16f,0.16f},{0.56f,0.25f,0.24f},{0.68f,0.36f,0.34f},{0.78f,0.48f,0.44f}};
    static const Rgb organ[4]={{0.18f,0.04f,0.07f},{0.28f,0.06f,0.11f},{0.38f,0.09f,0.13f},{0.50f,0.17f,0.19f}};
    static const Rgb sinew[3]={{0.30f,0.09f,0.10f},{0.42f,0.16f,0.16f},{0.54f,0.25f,0.23f}};
    static const Rgb hole[2]={{0.07f,0.02f,0.03f},{0.11f,0.03f,0.04f}};
    switch(mat) {
    case M_VEIN: return {vein,3};case M_BONE: return {bone,4};case M_PUS: return {pus,3};case M_STEEL: return {steel,4};
    case M_RUST: return {rust,3};case M_MEMBRANE: return {membrane,4};case M_BOOT: return {boot,3};case M_BLOOD: return {blood,2};
    case M_SKIN: return {skin,3};case M_PANEL: return {panel,3};case M_GUT: return {gut,4};case M_ORGAN: return {organ,4};
    case M_SINEW: return {sinew,3};case M_HOLE: return {hole,2};
    default: return {fleshRamps[std::clamp(tone,0,2)],5};
    }
}

// ---- Noise and the voxel grid ----------------------------------------------------------
struct Rng {
    uint32_t s;
    uint32_t next() {s=hash32(s+0x9e3779b9u);return s;}
    int range(int a,int b) {return b<=a?a:a+(int)(next()%(uint32_t)(b-a+1));}
    float unit() {return (next()&0xffffff)/16777216.0f;}
    float between(float a,float b) {return a+(b-a)*unit();}
    bool chance(float p) {return unit()<p;}
};
float lattice(int x,int y,int z,uint32_t s) {return (hash32((uint32_t)x*73856093u^(uint32_t)y*19349663u^(uint32_t)z*83492791u^s)&0xffff)/65535.0f;}
float vnoise(float x,float y,float z,uint32_t s) {
    int ix=(int)std::floor(x),iy=(int)std::floor(y),iz=(int)std::floor(z);
    float fx=x-ix,fy=y-iy,fz=z-iz;
    fx=fx*fx*(3-2*fx);fy=fy*fy*(3-2*fy);fz=fz*fz*(3-2*fz);
    auto l=[&](int a,int b,int c){return lattice(ix+a,iy+b,iz+c,s);};
    float x00=l(0,0,0)+(l(1,0,0)-l(0,0,0))*fx,x10=l(0,1,0)+(l(1,1,0)-l(0,1,0))*fx;
    float x01=l(0,0,1)+(l(1,0,1)-l(0,0,1))*fx,x11=l(0,1,1)+(l(1,1,1)-l(0,1,1))*fx;
    float y0=x00+(x10-x00)*fy,y1=x01+(x11-x01)*fy;
    return y0+(y1-y0)*fz;
}
float fbm(float x,float y,float z,uint32_t s) {return vnoise(x/7,y/7,z/7,s)*0.65f+vnoise(x/2.6f,y/2.6f,z/2.6f,s^0x68e31da4u)*0.35f;}
float lumps(float x,float y,float z,uint32_t s) {return vnoise(x/6,y/6,z/6,s)*0.8f+vnoise(x/3,y/3,z/3,s^0x68e31da4u)*0.2f;}
float smooth01(float a,float b,float x) {float t=std::clamp((x-a)/(b-a),0.0f,1.0f);return t*t*(3-2*t);}

// Local coordinates: (0,0) is the anchor (a wall corner, a point on a wall,
// the hanging point), z up from the model's bottom. Cells hold a Mat.
struct Grid {
    int x0,y0,w,d,h;std::vector<uint8_t> m;
    Grid(int x0_,int y0_,int w_,int d_,int h_):x0(x0_),y0(y0_),w(std::clamp(w_,1,160)),d(std::clamp(d_,1,160)),h(std::clamp(h_,1,120)),m((size_t)w*d*h,0) {}
    bool in(int x,int y,int z) const {x-=x0;y-=y0;return x>=0&&y>=0&&z>=0&&x<w&&y<d&&z<h;}
    size_t at(int x,int y,int z) const {return ((size_t)(x-x0)*d+(y-y0))*h+z;}
    uint8_t get(int x,int y,int z) const {return in(x,y,z)?m[at(x,y,z)]:0;}
    void set(int x,int y,int z,uint8_t v) {if(in(x,y,z))m[at(x,y,z)]=v;}
    bool surface(int x,int y,int z) const {return get(x,y,z)&&(!get(x-1,y,z)||!get(x+1,y,z)||!get(x,y-1,z)||!get(x,y+1,z)||!get(x,y,z+1)||(z>0&&!get(x,y,z-1)));}
    template<class F> void each(F f) {for(int x=x0;x<x0+w;++x)for(int y=y0;y<y0+d;++y)for(int z=0;z<h;++z)f(x,y,z);}
};
struct Lobe { float x,y,z,rx,ry,rz,ang=0; }; // ang: the lobe's x axis, counter-clockwise from local x
// Metaball-like: overlapping lobes fuse; noise makes the outline lumpy.
template<class Keep> void fillLobes(Grid &g,const std::vector<Lobe> &lobes,uint32_t seed,float noise,uint8_t mat,Keep keep,bool onlyEmpty=false) {
    // Each cell once: the lobes' union box, each lobe's own box to skip it cheaply.
    struct Box { int xa,xb,ya,yb,za,zb;float c,s; };
    std::vector<Box> boxes;int xa=INT_MAX,xb=INT_MIN,ya=INT_MAX,yb=INT_MIN,za=INT_MAX,zb=INT_MIN;
    for(const Lobe &l:lobes) {
        float reach=std::max(l.rx,l.ry);
        Box b{(int)std::floor(l.x-reach-1),(int)std::ceil(l.x+reach+1),(int)std::floor(l.y-reach-1),(int)std::ceil(l.y+reach+1),
              std::max(0,(int)std::floor(l.z-l.rz-1)),std::min(g.h-1,(int)std::ceil(l.z+l.rz+1)),std::cos(l.ang),std::sin(l.ang)};
        boxes.push_back(b);
        xa=std::min(xa,b.xa);xb=std::max(xb,b.xb);ya=std::min(ya,b.ya);yb=std::max(yb,b.yb);za=std::min(za,b.za);zb=std::max(zb,b.zb);
    }
    xa=std::max(xa,g.x0);xb=std::min(xb,g.x0+g.w-1);ya=std::max(ya,g.y0);yb=std::min(yb,g.y0+g.d-1);
    for(int x=xa;x<=xb;++x)for(int y=ya;y<=yb;++y) {
        if(!keep(x+0.5f,y+0.5f))continue;
        for(int z=za;z<=zb;++z) {
            if(onlyEmpty&&g.get(x,y,z))continue;
            float px=x+0.5f,py=y+0.5f,pz=z+0.5f,f=0;
            for(size_t i=0;i<lobes.size();++i) {
                const Box &b=boxes[i];
                if(x<b.xa||x>b.xb||y<b.ya||y>b.yb||z<b.za||z>b.zb)continue;
                const Lobe &o=lobes[i];
                float ox=px-o.x,oy=py-o.y,rx=b.c*ox+b.s*oy,ry=-b.s*ox+b.c*oy;
                float dx=rx/o.rx,dy=ry/o.ry,dz=(pz-o.z)/o.rz,q=dx*dx+dy*dy+dz*dz;
                if(q<1){float t=1-q;f+=t*t;}
            }
            if(f<=0.02f)continue;
            f+=(lumps(px,py,pz,seed)-0.5f)*noise;
            if(f>0.22f)g.set(x,y,z,mat);
        }
    }
}
void sphere(Grid &g,float cx,float cy,float cz,float r,uint8_t mat,bool onlyEmpty=false) {
    for(int x=(int)std::floor(cx-r);x<=(int)std::ceil(cx+r);++x)for(int y=(int)std::floor(cy-r);y<=(int)std::ceil(cy+r);++y)for(int z=(int)std::floor(cz-r);z<=(int)std::ceil(cz+r);++z) {
        float dx=x+0.5f-cx,dy=y+0.5f-cy,dz=z+0.5f-cz;
        if(dx*dx+dy*dy+dz*dz<=r*r&&(!onlyEmpty||!g.get(x,y,z)))g.set(x,y,z,mat);
    }
}
void tube(Grid &g,const std::vector<std::array<float,3>> &pts,float r,uint8_t mat,bool onlyEmpty=false) {
    for(size_t i=0;i+1<pts.size();++i) {
        float len=std::hypot(pts[i+1][0]-pts[i][0],pts[i+1][1]-pts[i][1],pts[i+1][2]-pts[i][2]);
        int steps=std::max(1,(int)std::ceil(len*2));
        for(int s=0;s<=steps;++s){float t=s/(float)steps;sphere(g,pts[i][0]+(pts[i+1][0]-pts[i][0])*t,pts[i][1]+(pts[i+1][1]-pts[i][1])*t,pts[i][2]+(pts[i+1][2]-pts[i][2])*t,r,mat,onlyEmpty);}
    }
}
// Veins over the flesh surface: thin bands of a 3D noise.
void veins(Grid &g,uint32_t seed,float width) {
    g.each([&](int x,int y,int z){
        if(g.get(x,y,z)!=M_FLESH||!g.surface(x,y,z))return;
        float n=vnoise(x/5.0f,y/5.0f,z/5.0f,seed^0x3c6ef372u);
        if(std::abs(n-0.5f)<width)g.set(x,y,z,M_VEIN);
    });
}
// Pustules on exposed flesh: pale caps, flesh rims, some burst.
void pustules(Grid &g,Rng &rng,int count,float rmin,float rmax) {
    std::vector<std::array<int,3>> spots;
    g.each([&](int x,int y,int z){if(g.get(x,y,z)==M_FLESH&&!g.get(x,y,z+1)&&g.surface(x,y,z))spots.push_back({x,y,z});});
    if(spots.empty())return;
    for(int i=0;i<count;++i) {
        auto s=spots[rng.next()%spots.size()];
        float r=rng.between(rmin,rmax),cx=s[0]+0.5f,cy=s[1]+0.5f,cz=s[2]+0.5f+r*0.3f;
        for(int x=(int)std::floor(cx-r);x<=(int)std::ceil(cx+r);++x)for(int y=(int)std::floor(cy-r);y<=(int)std::ceil(cy+r);++y)for(int z=(int)std::floor(cz-r);z<=(int)std::ceil(cz+r);++z) {
            float dx=x+0.5f-cx,dy=y+0.5f-cy,dz=z+0.5f-cz,q=std::sqrt(dx*dx+dy*dy+dz*dz);
            if(q>r)continue;
            g.set(x,y,z,dz>-0.1f*r&&q>r-1.2f&&std::hypot(dx,dy)<r*0.8f?M_PUS:M_FLESH);
        }
        if(rng.chance(0.3f)){int x=(int)cx,y=(int)cy,z=(int)std::floor(cz+r-0.5f);g.set(x,y,z,0);g.set(x,y,z-1,M_HOLE);}
    }
}
void boneLine(Grid &g,float x,float y,float z,float dx,float dy,float dz,int length,float knob) {
    float n=std::sqrt(dx*dx+dy*dy+dz*dz);dx/=n;dy/=n;dz/=n;
    for(int i=0;i<length;++i)g.set((int)std::floor(x+dx*i),(int)std::floor(y+dy*i),(int)std::floor(z+dz*i),M_BONE);
    if(knob>0)for(float e:{0.0f,(float)(length-1)})sphere(g,x+dx*e+0.5f,y+dy*e+0.5f,z+dz*e+0.5f,knob,M_BONE);
}

// The colours: shade from what is above, how deep in a crease, height and
// noise, quantised to the material's ramp (pixel art, no smooth gradients).
std::vector<int16_t> paint(const Grid &g,int tone,uint32_t seed) {
    std::vector<int16_t> out(g.m.size(),-1);
    for(int x=g.x0;x<g.x0+g.w;++x)for(int y=g.y0;y<g.y0+g.d;++y)for(int z=0;z<g.h;++z) {
        int mat=g.get(x,y,z);if(!mat)continue;
        if(!g.surface(x,y,z)){out[g.at(x,y,z)]=(int16_t)paletteIndex(rampFor(mat,tone).c[0]);continue;}
        int filled=0;
        for(int a=-2;a<=2;a+=2)for(int b=-2;b<=2;b+=2)for(int c=-2;c<=2;c+=2)if(g.get(x+a,y+b,z+c))++filled; // a coarse 5x5x5 window
        bool top=!g.get(x,y,z+1);
        float n=vnoise((x+0.5f)/9,(y+0.5f)/9,(z+0.5f)/9,seed^0x1b873593u);
        float crease=mat==M_MEMBRANE||mat==M_SINEW?0.0f:(filled/27.0f-0.38f)*1.1f;
        float shade=0.5f+(top?0.12f:0.0f)-crease+0.12f*((z+0.5f)/g.h-0.5f)+(n-0.5f)*0.55f;
        Ramp r=rampFor(mat,tone);
        int idx=std::clamp((int)(shade*r.n),0,r.n-1);
        Rgb c=r.c[idx];
        bool fleshy=mat==M_FLESH||mat==M_GUT||mat==M_ORGAN;
        if(mat==M_MEMBRANE)idx=std::clamp(1+(int)(n*2.2f),1,2),c=r.c[idx];
        // Purple in the flesh's shadows, as the ideas doc paints it.
        if(mat==M_FLESH&&idx<=1&&tone!=1&&n<0.45f)c=purpleShadow[idx];
        // Sparse wet highlights on top surfaces.
        if(fleshy&&top&&idx==r.n-1&&hashUnit(x*131+z,y,seed^0x5f356495u)<0.05f)c=wetHighlight;
        out[g.at(x,y,z)]=(int16_t)paletteIndex(c);
    }
    return out;
}

// ---- Models ---------------------------------------------------------------------------------
// Corner frame: wall A along +x, the room at +y; wall B leaves the corner at
// angle theta (counter-clockwise from A), the room on its right. Voxels may
// reach `slack` behind both walls (into the void), so the growth looks fused.
Grid cornerMass(Rng &rng,float theta,float R,float H,int &detailOut) {
    const int slack=2;
    float bx=std::cos(theta),by=std::sin(theta),nbx=std::sin(theta),nby=-std::cos(theta);
    float hx=std::cos(theta*0.5f),hy=std::sin(theta*0.5f);
    int xa=(int)std::floor(std::min(-(float)slack,R*bx))-3,xb=(int)std::ceil(R)+3,yb=(int)std::ceil(R)+3;
    int h=(int)std::ceil(H*1.12f)+3;
    Grid g(xa,-slack-1,xb-xa+1,yb+slack+2,h);
    auto keep=[&](float x,float y){return y>=-slack&&x*nbx+y*nby>=-slack&&std::hypot(x,y)<=R+1.5f;};
    std::vector<Lobe> lobes;
    float main=R*rng.between(0.18f,0.26f);
    lobes.push_back({hx*main,hy*main,H*0.22f,R*rng.between(0.36f,0.44f),R*rng.between(0.36f,0.44f),H*rng.between(0.45f,0.6f)});
    lobes.push_back({hx*3,hy*3,H*0.6f,R*rng.between(0.18f,0.26f),R*rng.between(0.18f,0.26f),H*rng.between(0.35f,0.45f)});
    for(int wall=0;wall<2;++wall) {
        float dx=wall?bx:1,dy=wall?by:0,nx=wall?nbx:0,ny=wall?nby:1;
        // A low skin along the wall foot ties the lobes together.
        float along=wall?theta:0.0f;
        lobes.push_back({dx*R*0.45f+nx*2,dy*R*0.45f+ny*2,1.0f,R*0.5f,std::min(7.0f,R*0.3f),std::max(4.0f,H*0.28f),along});
        // Growth spread flat up the wall, like a crust, so the mass looks fused in.
        for(int i=0,k=rng.range(1,2);i<k;++i) {
            float t=R*rng.between(0.15f,0.55f);
            lobes.push_back({dx*t+nx*1.0f,dy*t+ny*1.0f,H*rng.between(0.3f,0.55f),R*rng.between(0.25f,0.45f),rng.between(2.5f,4.0f),H*rng.between(0.35f,0.5f),along});
        }
        int n=rng.range(2,4);
        for(int i=0;i<n;++i) {
            float t=R*rng.between(0.3f,0.82f),off=rng.between(1.5f,4.5f),r=rng.between(3.5f,std::min(9.0f,R*0.32f));
            float rz=rng.between(3.5f,std::max(4.0f,H*0.42f));
            lobes.push_back({dx*t+nx*off,dy*t+ny*off,rz*rng.between(0.2f,0.5f),r,r*rng.between(0.7f,1.0f),rz,along});
        }
        if(rng.chance(0.65f)) { // climbing up the wall
            float t=R*rng.between(0.15f,0.6f),r=rng.between(2.5f,5.5f);
            lobes.push_back({dx*t+nx*1.2f,dy*t+ny*1.2f,H*rng.between(0.55f,0.85f),r,rng.between(1.8f,3.2f),rng.between(4.0f,8.0f),along});
        }
    }
    fillLobes(g,lobes,rng.next(),0.42f,M_FLESH,keep);
    detailOut=0;
    if(rng.chance(0.35f)) { // a bone sticking out
        float a=rng.between(0.2f,theta-0.2f),z=rng.between(2.0f,H*0.4f);
        boneLine(g,std::cos(a)*R*0.15f,std::sin(a)*R*0.15f,z,std::cos(a),std::sin(a),rng.between(-0.1f,0.4f),(int)(R*rng.between(0.55f,0.8f)),1.0f);
        detailOut|=1;
    }
    veins(g,rng.next(),0.03f);
    if(rng.chance(0.6f)){pustules(g,rng,rng.range(2,6),1.3f,2.8f);detailOut|=2;}
    return g;
}
// Seam frame: the wall along x, the room at +y. engulf: 0 none, 1 pipe, 2 tech box, 3 bones.
Grid seamMass(Rng &rng,float L,float H,float D,int engulf) {
    const int slack=2;
    int hx=(int)std::ceil(L*0.5f)+2;
    Grid g(-hx,-slack-1,2*hx+1,(int)std::ceil(D)+slack+4,(int)std::ceil(H*1.12f)+3);
    auto keep=[&](float x,float y){return y>=-slack&&std::abs(x)<=L*0.5f+0.5f&&y<=D+1;};
    uint32_t seed=rng.next();
    if(engulf==1) { // a pipe out of the wall, along it and back in
        float pr=rng.between(1.6f,2.8f),zp=rng.between(pr+2,std::max(pr+3,H*0.45f)),yp=pr+1.5f,xs=L*0.5f-pr-1.5f;
        std::vector<std::array<float,3>> path={{-xs,-2.5f,zp},{-xs,yp,zp},{xs,yp,zp},{xs,-2.5f,zp}};
        tube(g,path,pr,M_STEEL);
        g.each([&](int x,int y,int z){if(g.get(x,y,z)==M_STEEL&&fbm(x*1.7f,y*1.7f,z*1.7f,seed^0x77u)>0.62f)g.set(x,y,z,M_RUST);});
        for(float sx:{-xs,xs})for(int c=-(int)pr-2;c<=(int)pr+2;++c)for(int k=-(int)pr-2;k<=(int)pr+2;++k) // flanges at the wall
            if(std::hypot((float)c,(float)k)<=pr+1.1f)g.set((int)std::floor(sx)+c,0,(int)std::floor(zp)+k,M_STEEL);
    } else if(engulf==2) { // a grey tech box against the wall
        int bw=rng.range(8,12),bd=std::min((int)D,rng.range(5,7)),bh=std::min((int)H-2,rng.range(9,15)),bx=rng.range(-hx+2,hx-2-bw);
        for(int x=bx;x<bx+bw;++x)for(int y=-slack;y<bd;++y)for(int z=0;z<bh;++z) {
            bool frame=x==bx||x==bx+bw-1||z==0||z==bh-1;
            g.set(x,y,z,frame?M_STEEL:M_PANEL);
        }
        for(int x=bx+2;x<bx+bw-2;x+=2)g.set(x,bd-1,bh-3,M_STEEL); // a row of dead buttons
    }
    std::vector<Lobe> lobes;
    int n=3+(int)(L/14);
    float span=engulf?L*0.32f:L*0.42f;
    for(int i=0;i<n;++i) {
        float x=n>1?-span+2*span*i/(float)(n-1)+rng.between(-3,3):0,r=rng.between(4.5f,std::min(10.0f,L*0.3f));
        float ry=rng.between(D*0.5f,D*0.8f),rz=rng.between(4.0f,std::max(5.0f,H*0.6f));
        lobes.push_back({x,rng.between(0.5f,std::max(1.0f,D-ry)),rz*rng.between(0.2f,0.45f),r,ry,rz});
    }
    for(int i=0,climb=rng.range(0,2);i<climb;++i)
        lobes.push_back({rng.between(-span,span),1.2f,H*rng.between(0.5f,0.85f),rng.between(2.5f,5.5f),rng.between(1.8f,3.0f),rng.between(4.0f,8.0f)});
    if(engulf!=3)for(int i=0,k=rng.range(1,2);i<k;++i) // a crust spreading up the wall
        lobes.push_back({rng.between(-span,span),1.0f,H*rng.between(0.35f,0.55f),rng.between(6.0f,std::max(7.0f,L*0.3f)),rng.between(2.5f,4.0f),H*rng.between(0.35f,0.5f)});
    if(engulf==3) {
        // Bone fused into flesh: a low mound first, the bones over it, then flesh straps.
        for(Lobe &l:lobes){l.rz=std::min(l.rz,6.0f);l.z=l.rz*0.2f;}
        fillLobes(g,lobes,seed,0.5f,M_FLESH,keep);
        int v=rng.range(0,2);
        if(v==0) { // half-buried rib cage
            float zc=rng.between(9,std::max(10.0f,H-4)),ry=std::min(D-1,rng.between(5,8)),rz=rng.between(6,std::min(10.0f,zc-1));
            float half=L*rng.between(0.22f,0.32f);
            boneLine(g,-half,0.5f,zc,1,0,0,(int)(2*half),0);boneLine(g,-half,1.5f,zc,1,0,0,(int)(2*half),0);
            for(float x=-half+1;x<half;x+=rng.between(2.6f,3.4f)) {
                float end=rng.chance(0.2f)?rng.between(0.4f,0.8f):1.0f;
                for(float u=0;u<=3.1416f*end;u+=0.12f)g.set((int)std::floor(x),(int)std::floor(1+ry*std::sin(u)),(int)std::floor(zc-rz*(1-std::cos(u))*0.5f),M_BONE);
            }
        } else if(v==1) { // a skull and bones
            float sx=rng.between(-L*0.2f,L*0.2f),sz=rng.between(4,7);
            sphere(g,sx,2.5f,sz,3.4f,M_BONE);
            for(float ex:{-1.2f,1.2f}){g.set((int)std::floor(sx+ex),(int)std::floor(2.5f+3.0f),(int)std::floor(sz+0.6f),M_HOLE);g.set((int)std::floor(sx+ex),(int)std::floor(2.5f+2.4f),(int)std::floor(sz+0.6f),M_HOLE);}
            g.set((int)std::floor(sx),(int)std::floor(5.6f),(int)std::floor(sz-0.8f),M_HOLE);
            for(int i=0,k=rng.range(1,3);i<k;++i)boneLine(g,rng.between(-L*0.4f,L*0.4f),rng.between(1,D-2),1,rng.between(-1,1),rng.between(-0.3f,0.3f),rng.between(0,0.2f),rng.range(6,10),0.9f);
        } else { // long bones out of the mound, up the wall
            for(int i=0,k=rng.range(2,4);i<k;++i)boneLine(g,rng.between(-L*0.35f,L*0.35f),rng.between(0.5f,3),rng.between(1,4),rng.between(-0.6f,0.6f),rng.between(0.3f,1),rng.between(0.2f,1.1f),rng.range(7,13),1.0f);
        }
        std::vector<Lobe> straps;
        for(int i=0,k=rng.range(2,4);i<k;++i)straps.push_back({rng.between(-L*0.35f,L*0.35f),rng.between(1,3),rng.between(3,H*0.6f),rng.between(1.8f,3.2f),rng.between(1.5f,2.5f),rng.between(2,4)});
        fillLobes(g,straps,seed^0x1234u,0.35f,M_FLESH,keep);
    } else {
        fillLobes(g,lobes,seed,0.42f,M_FLESH,keep);
    }
    veins(g,rng.next(),0.03f);
    if(rng.chance(0.55f))pustules(g,rng,rng.range(1,4),1.2f,2.4f);
    return g;
}
// Hanging: the grid's top is the ceiling. One to three sacs on sinew stalks.
Grid sacs(Rng &rng,int length) {
    int n=rng.chance(0.45f)?rng.range(2,3):1;
    float R=rng.between(6.5f,11.0f);
    int half=(int)std::ceil(R)+(n>1?(int)R+5:2);
    Grid g(-half,-half,2*half+1,2*half+1,length);
    int top=length-1;
    uint32_t seed=rng.next();
    for(int i=0;i<n;++i) {
        float cx=i?rng.between(-R-2,R+2):0,cy=i?rng.between(-R-2,R+2):0,r=i?R*rng.between(0.55f,0.85f):R;
        int sacLength=std::clamp((int)(r*rng.between(2.8f,3.6f)),10,length-2);
        int zt=top-rng.range(1,std::clamp(length-sacLength-1,1,i?9:5));
        int zb=zt-sacLength;
        for(int z=std::max(0,zb);z<=zt;++z) {
            float u=(z+0.5f-zb)/sacLength,rr=r*std::sqrt(std::max(0.0f,std::sin(3.1416f*u)))*(1.15f-0.5f*u);
            for(int x=(int)std::floor(cx-rr-2);x<=(int)std::ceil(cx+rr+2);++x)for(int y=(int)std::floor(cy-rr-2);y<=(int)std::ceil(cy+rr+2);++y) {
                float d=std::hypot(x+0.5f-cx,y+0.5f-cy),wob=rr*(1+(fbm(x*1.3f,y*1.3f,z*1.3f,seed+i)-0.5f)*0.45f);
                if(d<=wob)g.set(x,y,z,u<0.18f?M_ORGAN:M_MEMBRANE);
            }
        }
        // The stalk, swaying a little, and its root spread on the ceiling.
        float sway=rng.between(-1.5f,1.5f);
        std::vector<std::array<float,3>> stalk;
        for(int z=zt;z<=top;z+=2)stalk.push_back({cx+sway*std::sin((z-zt)*0.35f),cy,(float)z+0.5f});
        stalk.push_back({cx,cy,(float)top+0.5f});
        tube(g,stalk,0.72f,M_SINEW,true);
        sphere(g,cx,cy,(float)top+0.6f,rng.between(2.0f,3.5f),M_FLESH,true);
    }
    // Veins over the sac skin.
    g.each([&](int x,int y,int z){
        if(g.get(x,y,z)!=M_MEMBRANE||!g.surface(x,y,z))return;
        float v=vnoise(x/3.5f,y/3.5f,z/4.5f,seed^0xabcdu);
        if(std::abs(v-0.5f)<0.045f)g.set(x,y,z,M_VEIN);
    });
    return g;
}
// A cocoon: a wrapped body hanging from the ceiling; the wrapping is thin
// over the body, so its silhouette reads (not anatomy).
float capsule(float px,float py,float pz,float ax,float ay,float az,float bx,float by,float bz,float r) {
    float abx=bx-ax,aby=by-ay,abz=bz-az,apx=px-ax,apy=py-ay,apz=pz-az;
    float t=std::clamp((apx*abx+apy*aby+apz*abz)/std::max(1e-4f,abx*abx+aby*aby+abz*abz),0.0f,1.0f);
    return std::hypot(apx-abx*t,apy-aby*t,apz-abz*t)-r;
}
Grid cocoon(Rng &rng,int length) {
    int body=std::min(length-5,rng.range(38,46));
    Grid g(-12,-8,25,17,length);
    int top=length-1,zt=top-std::max(3,length-body-2);
    float tilt=rng.between(-1.2f,1.2f),armOut=rng.between(5.8f,7.2f),stance=rng.between(1.6f,2.8f);
    float zs=zt-body*0.24f,zh=zt-body*0.55f,zf=zt-body+1.5f;
    auto bodySdf=[&](float x,float y,float z) {
        float d=std::hypot(x-tilt,y,z-(zt-3.8f))-3.6f;                                   // head
        d=std::min(d,capsule(x/1.35f,y,z,0,0,zs,0,0,zh,4.4f));                            // torso, broad shoulders
        for(float s:{-1.0f,1.0f}) {
            d=std::min(d,capsule(x,y,z,s*armOut,0,zs,s*(armOut-0.8f),0.8f,zh-1,2.1f));     // arms
            d=std::min(d,capsule(x,y,z,s*2.6f,0,zh,s*stance,0,zf,2.5f));                   // legs
        }
        return d;
    };
    uint32_t seed=rng.next();
    bool boot=rng.chance(0.4f),hand=rng.chance(0.45f);float bootSide=rng.chance(0.5f)?-1.0f:1.0f,handSide=rng.chance(0.5f)?-1.0f:1.0f;
    g.each([&](int x,int y,int z){
        float px=x+0.5f,py=y+0.5f,pz=z+0.5f;
        if(pz>zt+1) { // the wrapping gathers into a sinew rope to the ceiling
            float rr=1.4f+(pz>top-1.5f?1.6f:0.0f);
            if(std::hypot(px-tilt*0.5f,py)<=rr)g.set(x,y,z,pz>top-1.5f?M_FLESH:M_SINEW);
            return;
        }
        float d=bodySdf(px,py,pz),n=fbm(px*1.2f,py*1.2f,pz*1.2f,seed);
        float env=1.3f+(n-0.5f)*2.4f+(pz<zf+3?1.5f:0.0f);
        if(d>env)return;
        if(boot&&pz<zf+4&&std::abs(px-bootSide*stance)<3.5f)return; // the boot below shows bare
        float twist=std::atan2(py,px)/(2*3.1416f)+pz*0.11f;
        bool strand=twist-std::floor(twist)<0.1f;
        g.set(x,y,z,strand?M_SINEW:env-d<0.9f&&d>0.2f&&n<0.48f?M_MEMBRANE:M_FLESH);
    });
    if(boot)for(int z=0;z<(int)(zf+4);++z)for(int x=-6;x<=6;++x)for(int y=-4;y<=4;++y) {
        float px=x+0.5f,py=y+0.5f,pz=z+0.5f;
        if(std::abs(px-bootSide*stance)<3.5f&&pz>zf-2.5f&&capsule(px,py,pz,bootSide*stance,0,zf+4,bootSide*stance,0.6f,zf-1,2.3f)<=0)g.set(x,y,z,M_BOOT);
    }
    if(hand) { // fingers out of the wrapping at the hip
        float hx=handSide*(armOut+2.4f),hz=zh-1.5f;
        for(int i=0;i<3;++i)for(int k=0;k<3;++k)g.set((int)std::floor(hx),(int)std::floor(-1.0f+i),(int)std::floor(hz-k),M_SKIN);
        g.set((int)std::floor(hx-handSide),0,(int)std::floor(hz+1),M_SKIN);
    }
    return g;
}
// A membrane across an upper corner (corner frame, the grid's top at the
// ceiling): a one-voxel sheet from wall A to wall B, sinew along its edges,
// veins, holes, the rest dithered so it reads as thin and translucent.
Grid membrane(Rng &rng,float theta,float L,float H) {
    const int slack=2;
    float La=L*rng.between(0.8f,1.0f),Lb=L*rng.between(0.8f,1.0f);
    float ax=La,ay=0,bx=Lb*std::cos(theta),by=Lb*std::sin(theta),hx=std::cos(theta*0.5f),hy=std::sin(theta*0.5f);
    float nbx=std::sin(theta),nby=-std::cos(theta);
    int xa=(int)std::floor(std::min(-(float)slack,bx))-3,xb=(int)std::ceil(L)+3,yb=(int)std::ceil(std::max(by,4.0f))+3;
    int h=(int)std::ceil(H)+2;
    Grid g(xa,-slack-1,xb-xa+1,yb+slack+2,h);
    float chord=std::hypot(bx-ax,by-ay),bulge=rng.between(0.0f,4.0f);
    uint32_t seed=rng.next();
    float e=(slack+0.5f)/std::max(1.0f,chord);
    for(float s=-e;s<=1+e;s+=0.3f/chord) {
        float bow=bulge*4*s*(1-s);
        float px=ax+(bx-ax)*s+hx*bow,py=ay+(by-ay)*s+hy*bow;
        if(py<-slack||px*nbx+py*nby<-slack)continue;
        int ix=(int)std::floor(px),iy=(int)std::floor(py);
        float sc=std::clamp(s,0.0f,1.0f),depth=H*(0.35f+0.65f*std::sin(3.1416f*sc))+(fbm(s*chord,0,0,seed)-0.5f)*5;
        int zlow=std::max(0,(int)std::floor(h-1-depth));
        for(int z=zlow;z<h;++z) {
            bool edge=h-1-z<1||s<0.02f||s>0.98f||(z-zlow<1&&hashUnit(ix*5+iy,z,seed^0x3u)<0.6f);
            float v=vnoise(s*chord/4.0f,z/4.0f,0.5f,seed^0x9u);
            bool vein=std::abs(v-0.5f)<0.05f;
            float holeN=fbm(s*chord*1.4f,z*1.4f,3.3f,seed^0x77u);
            if(!edge&&holeN>0.7f)continue; // tears
            float density=0.3f+0.4f*smooth01(4,0,std::min({(float)(h-1-z),(float)(z-zlow),std::min(sc,1-sc)*chord}));
            if(edge)g.set(ix,iy,z,M_SINEW);
            else if(vein)g.set(ix,iy,z,M_VEIN);
            else if(hashUnit(ix*7+iy*131,z,seed)<density)g.set(ix,iy,z,M_MEMBRANE);
        }
    }
    return g;
}
// A pustule cluster at a wall foot (seam frame).
Grid pustuleCluster(Rng &rng) {
    Grid g(-12,-3,25,14,10);
    std::vector<Lobe> base;
    for(int i=0,n=rng.range(2,4);i<n;++i)base.push_back({rng.between(-7,7),rng.between(1,4),0.5f,rng.between(3.5f,6.0f),rng.between(2.5f,4.5f),rng.between(1.5f,3.0f)});
    fillLobes(g,base,rng.next(),0.4f,M_FLESH,[](float x,float y){return y>=-2&&std::abs(x)<=11.5f;});
    int n=rng.range(4,9);
    for(int i=0;i<n;++i) {
        bool wall=rng.chance(0.3f);
        float r=rng.between(1.5f,wall?2.6f:3.8f),cx=rng.between(-9,9),cy=wall?0.8f:rng.between(1.5f,7.5f),cz=wall?rng.between(3,7):rng.between(0.5f,2.0f);
        for(int x=(int)std::floor(cx-r);x<=(int)std::ceil(cx+r);++x)for(int y=(int)std::floor(cy-r);y<=(int)std::ceil(cy+r);++y)for(int z=std::max(0,(int)std::floor(cz-r));z<=(int)std::ceil(cz+r);++z) {
            if(y<-2)continue;
            float dx=x+0.5f-cx,dy=y+0.5f-cy,dz=z+0.5f-cz,q=std::sqrt(dx*dx+dy*dy+dz*dz);
            if(q>r)continue;
            g.set(x,y,z,dz>-0.15f*r&&q>r-1.2f&&std::hypot(dx,dy)<r*0.85f?M_PUS:M_FLESH);
        }
        if(rng.chance(0.3f)){int x=(int)std::floor(cx),y=(int)std::floor(cy),z=(int)std::floor(cz+r-0.5f);g.set(x,y,z,0);g.set(x,y,z-1,M_HOLE);}
    }
    veins(g,rng.next(),0.04f);
    return g;
}
// A viscera pile on the floor (free standing): gut coils, dark organs, bone bits, a blood film.
Grid visceraPile(Rng &rng) {
    Grid g(-12,-12,25,25,8);
    for(int i=0;i<90;++i){float a=rng.between(0,6.2832f),r=std::sqrt(rng.unit())*10.5f;g.set((int)std::floor(std::cos(a)*r),(int)std::floor(std::sin(a)*r),0,M_BLOOD);}
    for(int i=0,n=rng.range(1,2);i<n;++i){float r=rng.between(2.5f,4.0f);std::vector<Lobe> o={{rng.between(-5,5),rng.between(-5,5),r*0.45f,r*rng.between(1,1.4f),r,r*0.7f}};fillLobes(g,o,rng.next(),0.4f,M_ORGAN,[](float,float){return true;});}
    float x=rng.between(-4,4),y=rng.between(-4,4),heading=rng.between(0,6.2832f);
    std::vector<std::array<float,3>> gut;
    for(int i=0,steps=rng.range(30,55);i<steps;++i) {
        heading+=rng.between(-0.55f,0.55f);
        if(std::hypot(x,y)>8)heading=std::atan2(-y,-x)+rng.between(-0.6f,0.6f);
        x+=std::cos(heading)*0.9f;y+=std::sin(heading)*0.9f;
        int zt=0;for(int k=g.h-1;k>=0;--k)if(g.get((int)std::floor(x),(int)std::floor(y),k)&&g.get((int)std::floor(x),(int)std::floor(y),k)!=M_BLOOD){zt=k;break;}
        gut.push_back({x,y,std::min(4.5f,1.3f+(zt>1?zt-0.3f:0.0f))});
    }
    tube(g,gut,1.35f,M_GUT,true);
    for(int i=0,n=rng.range(0,2);i<n;++i){float a=rng.between(0,6.2832f);boneLine(g,rng.between(-7,3),rng.between(-7,3),0,std::cos(a),std::sin(a),0,rng.range(5,8),0.8f);}
    return g;
}

// The grid as a KVX, then doomvoxel::decode (greedy faces + palette atlas).
// Pivot: local (0,0,0) = the anchor; local voxel (x,y) spans [x,x+1]x[y,y+1].
doomvoxel::Model meshGrid(const Grid &g,const std::vector<int16_t> &colors) {
    std::vector<uint8_t> data(28);
    auto put32=[&](size_t at,uint32_t v){for(int i=0;i<4;++i)data[at+i]=uint8_t(v>>(8*i));};
    put32(4,(uint32_t)g.w);put32(8,(uint32_t)g.d);put32(12,(uint32_t)g.h);
    put32(16,(uint32_t)(int32_t)(-g.x0*256));put32(20,(uint32_t)(int32_t)((g.y0+g.d)*256));put32(24,(uint32_t)(g.h*256));
    size_t xoff=data.size();data.resize(xoff+(size_t)(g.w+1)*4);
    size_t xyoff=data.size();data.resize(xyoff+(size_t)g.w*(g.d+1)*2);
    std::vector<uint8_t> slabs;
    // KVX column (gx, gy) holds local x = x0+gx, y = y0+d-1-gy; its z runs down.
    auto cell=[&](int gx,int gy,int z)->int{if(gx<0||gy<0||z<0||gx>=g.w||gy>=g.d||z>=g.h)return -1;return colors[g.at(g.x0+gx,g.y0+g.d-1-gy,z)];};
    for(int gx=0;gx<g.w;++gx) {
        put32(xoff+4*gx,(uint32_t)(xyoff-28+(size_t)g.w*(g.d+1)*2+slabs.size()));
        size_t columnStart=slabs.size();
        for(int gy=0;gy<g.d;++gy) {
            size_t q=xyoff+((size_t)gx*(g.d+1)+gy)*2;uint16_t rel=(uint16_t)(slabs.size()-columnStart);data[q]=uint8_t(rel);data[q+1]=uint8_t(rel>>8);
            for(int kz=0;kz<g.h;++kz) {
                int z=g.h-1-kz,v=cell(gx,gy,z);if(v<0)continue;
                uint8_t vis=0;
                if(cell(gx-1,gy,z)<0)vis|=1;if(cell(gx+1,gy,z)<0)vis|=2;
                if(cell(gx,gy-1,z)<0)vis|=4;if(cell(gx,gy+1,z)<0)vis|=8;
                if(cell(gx,gy,z+1)<0)vis|=16;if(z>0&&cell(gx,gy,z-1)<0)vis|=32;
                if(!vis)continue;
                slabs.push_back((uint8_t)kz);slabs.push_back(1);slabs.push_back(vis);slabs.push_back((uint8_t)(v&255));
            }
        }
        size_t q=xyoff+((size_t)gx*(g.d+1)+g.d)*2;uint16_t rel=(uint16_t)(slabs.size()-columnStart);data[q]=uint8_t(rel);data[q+1]=uint8_t(rel>>8);
    }
    put32(xoff+4*g.w,(uint32_t)(xyoff-28+(size_t)g.w*(g.d+1)*2+slabs.size()));
    data.insert(data.end(),slabs.begin(),slabs.end());
    put32(0,(uint32_t)(data.size()-4));
    const byte *pal=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    for(int i=0;i<768;++i)data.push_back(uint8_t(pal[i]>>2));
    while(data.size()<800)data.insert(data.end()-768,0);
    return doomvoxel::decode(data);
}
Rgb loud(int kind) {
    static const Rgb colors[F_COUNT]={{1,0.15f,0.6f},{1,0.15f,0.6f},{0.3f,0.6f,1},{1,1,1},{0.65f,0.25f,1},{0.9f,0.5f,1},{0.2f,1,0.8f},{1,1,0.3f},{1,0.5f,0.15f}};
    return colors[kind];
}

// A built instance model: mesh, atlas, reach (local bounding sphere).
struct FleshModel {
    int key=0,debugKey=0,kind=0;doomvoxel::Model model;std::unique_ptr<doomvoxel::Model> debug;
    float height=0,cx=0,cy=0,cz=0,radius=0;
};
std::vector<std::unique_ptr<FleshModel>> models;   // this level's
std::unordered_map<int,const doomvoxel::Model*> meshes; // key -> mesh (this level's, normal and debug)
std::vector<int> levelImages;

FleshModel *finish(int kind,const Grid &g,int tone,uint32_t seed,bool debugNow) {
    auto colors=paint(g,tone,seed);
    auto fm=std::make_unique<FleshModel>();
    fm->kind=kind;fm->height=(float)g.h;
    // Bounds of the occupied voxels (local).
    int xa=INT_MAX,xb=INT_MIN,ya=INT_MAX,yb=INT_MIN,za=INT_MAX,zb=INT_MIN;
    for(int x=g.x0;x<g.x0+g.w;++x)for(int y=g.y0;y<g.y0+g.d;++y)for(int z=0;z<g.h;++z)if(g.get(x,y,z)){xa=std::min(xa,x);xb=std::max(xb,x);ya=std::min(ya,y);yb=std::max(yb,y);za=std::min(za,z);zb=std::max(zb,z);}
    if(xa==INT_MAX){xa=xb=ya=yb=za=zb=0;}
    fm->cx=(xa+xb+1)*0.5f;fm->cy=(ya+yb+1)*0.5f;fm->cz=(za+zb+1)*0.5f;
    fm->radius=0.5f*std::sqrt(float((xb-xa+1)*(xb-xa+1)+(yb-ya+1)*(yb-ya+1)+(zb-za+1)*(zb-za+1)));
    fm->model=meshGrid(g,colors);
    fm->key=keyBase-(nextKey++%keySpan);
    if(debugNow) {
        std::vector<int16_t> loudColors=colors;
        for(auto &v:loudColors)if(v>=0){Rgb c=paletteRgb(v);float l=0.299f*c.r+0.587f*c.g+0.114f*c.b;v=(int16_t)paletteIndex(loud(kind)*std::clamp(0.5f+l*1.4f,0.4f,1.0f));}
        fm->debug=std::make_unique<doomvoxel::Model>(meshGrid(g,loudColors));
        fm->debugKey=keyBase-(nextKey++%keySpan);
        meshes[fm->debugKey]=fm->debug.get();
    }
    meshes[fm->key]=&fm->model;
    models.push_back(std::move(fm));
    return models.back().get();
}
void ensureImage(int key,const doomvoxel::Model &m) {
    if(images.count(key))return;
    const auto &t=m.texels;
    std::vector<byte> pixels(t.size()),normals(t.size(),128);
    for(size_t i=0;i+1<t.size();i+=2){pixels[i]=t[i];pixels[i+1]=255;}
    images.emplace(key,upload(m.texWidth,std::max(1,m.texHeight),pixels.data(),0,0,nullptr,normals.data()));
    levelImages.push_back(key);
}

// ---- Placement --------------------------------------------------------------------------
struct Inst { float x,y,yaw; int sector,kind; FleshModel *model; float phase,period,swell; bool hang; };
std::vector<Inst> insts;
unsigned builtLevel=~0u;int builtKey=-1;bool builtDebug=false;
double buildMs=0;

uint32_t fnv(uint32_t h,const unsigned char *p,size_t n) {for(size_t i=0;i<n;++i){h^=p[i];h*=16777619u;}return h;}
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
float unitOf(uint32_t h) {return (h&0xffffff)/16777216.0f;}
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
float segmentDistance(float px,float py,float ax,float ay,float bx,float by) {
    float dx=bx-ax,dy=by-ay,t=std::clamp(((px-ax)*dx+(py-ay)*dy)/std::max(0.001f,dx*dx+dy*dy),0.0f,1.0f);
    return std::hypot(px-ax-t*dx,py-ay-t*dy);
}
bool segmentsCross(float ax,float ay,float bx,float by,float cx,float cy,float dx,float dy) {
    auto side=[](float px,float py,float qx,float qy,float rx,float ry){return (qx-px)*(ry-py)-(qy-py)*(rx-px);};
    float d1=side(cx,cy,dx,dy,ax,ay),d2=side(cx,cy,dx,dy,bx,by),d3=side(ax,ay,bx,by,cx,cy),d4=side(ax,ay,bx,by,dx,dy);
    return ((d1>0)!=(d2>0))&&((d3>0)!=(d4>0));
}
bool keyType(int t) {return t==5||t==6||t==13||t==38||t==39||t==40;}
bool corpseType(int t) {return t==10||t==12||t==15||(t>=18&&t<=22)||t==24;}
bool goreType(int t) {return (t>=25&&t<=28)||(t>=49&&t<=53)||(t>=59&&t<=63);}
bool doorSpecial(int s) {return s==1||s==26||s==27||s==28||(s>=31&&s<=34)||s==117||s==118;}
bool teleportSpecial(int s) {return s==39||s==97||s==125||s==126;}
bool damagingSector(int special) {return special==4||special==5||special==7||special==11||special==16;}
bool prefixed(const char *name,std::initializer_list<const char*> prefixes) {for(const char *p:prefixes)if(!strncmp(name,p,strlen(p)))return true;return false;}
std::string textureName(int texture) {char name[9]={};if(texture>0)R_TextureName(texture,name);return name;}
// The same classes as corruption.cpp: 2 flesh/skin/gore, 1 hell stone/fire, 0 other.
int wallHell(int texture) {
    if(texture<=0)return 0;
    std::string n=textureName(texture);
    if(prefixed(n.c_str(),{"SKIN","SP_FACE","SP_HOT","GSTGARG","SKSNAKE","SKSPINE","SKULWAL","SLOPPY","BFALL","SFALL","FIREBLU"}))return 2;
    if(prefixed(n.c_str(),{"MARB","SP_ROCK","ROCKRED","FIRE","GSTONE","GSTVINE","GSTSATYR","GSTLION","WOODGARG","WOODSKUL","CRACKLE","FIREWALL","FIRELAV","FIREMAG"}))return 1;
    return 0;
}
bool techWall(int texture) {std::string n=textureName(texture);return prefixed(n.c_str(),{"TEK","COMP","PIPE","METAL","SUPPORT","SILVER","STARTAN","STARG","STARBR","SHAWN","SPACE","BROWNPIP","GRAY","ICKWALL","LITEMET","NUKE"});}
bool noPropWall(int texture) {std::string n=textureName(texture);return texture<=0||prefixed(n.c_str(),{"SW1","SW2","DOOR","BIGDOOR","EXIT","LITE","SKY","PLAT","STEP","SUPPORT3","TEKLITE"});}
int settingsKey() {return settings.fleshProps?1+(int)std::lround(std::clamp(settings.fleshPropsAmount,0.0f,2.0f)*100):0;}

struct Keep { float x,y,r; bool overhead; };
struct Builder {
    uint32_t seed=0;float amount=1;
    std::vector<char> eligible;std::vector<float> weight,corr;std::vector<int> fleshKind,perSector,sectorCap,neighbours;
    std::vector<Keep> keeps;std::vector<std::array<float,2>> gore;
    std::array<int,F_COUNT> counts{};int bigCap=0,sacCap=0,cocoonCap=0,membraneCap=0,smallCap=0,totalCap=0;
    std::array<int,6> fails{};

    int used(std::initializer_list<int> kinds) const {int n=0;for(int k:kinds)n+=counts[k];return n;}
    bool capped(int kind) const {
        if((int)insts.size()>=totalCap)return true;
        if(bigKind(kind))return used({F_CORNER,F_SEAM,F_ENGULF,F_BONE})>=bigCap;
        if(kind==F_COCOON)return counts[F_COCOON]>=cocoonCap||used({F_SAC,F_COCOON})>=sacCap;
        if(kind==F_SAC)return used({F_SAC,F_COCOON})>=sacCap;
        if(kind==F_MEMBRANE)return counts[F_MEMBRANE]>=membraneCap;
        return used({F_PUSTULES,F_VISCERA})>=smallCap;
    }
    float goreNear(float x,float y,float r) const {for(auto &g:gore)if(std::hypot(g[0]-x,g[1]-y)<r)return 1;return 0;}
    // Rules before a model is built: the footprint (cx, cy, r) in the room,
    // the anchor lines it may touch, a probe for narrow passages.
    bool clear(int kind,int sector,float cx,float cy,float r,std::initializer_list<int> anchors,bool probe=false,float px=0,float py=0,float qx=0,float qy=0) {
        if(sector<0||sector>=numsectors||!eligible[sector]||capped(kind)||perSector[sector]>=sectorCap[sector]){++fails[0];return false;}
        bool hang=hangingKind(kind);
        const sector_t &own=sectors[sector];
        for(int i=0;i<numlines;++i) {
            bool anchor=false;for(int a:anchors)if(a==i)anchor=true;
            const line_t &l=lines[i];
            float d=segmentDistance(cx,cy,units(l.v1->x),units(l.v1->y),units(l.v2->x),units(l.v2->y));
            if(l.special&&d<64+r){++fails[1];return false;}
            if(anchor)continue;
            bool level=l.frontsector&&l.backsector&&!l.special&&!(l.flags&ML_BLOCKING)&&eligible[l.frontsector-sectors]&&eligible[l.backsector-sectors]&&
                (hang?l.frontsector->ceilingheight==l.backsector->ceilingheight:l.frontsector->floorheight==l.backsector->floorheight);
            if(!level&&d<r+2){++fails[2];return false;}
            // Narrow passages: a wall within reach plus room for the player.
            if(probe&&!level&&(!l.backsector||l.frontsector->floorheight!=l.backsector->floorheight||(l.flags&ML_BLOCKING))&&
               segmentsCross(px,py,qx,qy,units(l.v1->x),units(l.v1->y),units(l.v2->x),units(l.v2->y))){++fails[3];return false;}
        }
        (void)own;
        for(const Keep &k:keeps)if((!hang||k.overhead)&&std::hypot(k.x-cx,k.y-cy)<k.r+r){++fails[4];return false;}
        for(const Inst &o:insts) {
            if(o.hang!=hang)continue;
            float d=std::hypot(o.x-cx,o.y-cy);
            float need=(bigKind(kind)&&bigKind(o.kind))?72.0f:r+12;
            if(d<need){++fails[5];return false;}
        }
        return true;
    }
    // Flesh tone by context: purple against red surfaces (flesh on flesh
    // would vanish), red on grey and brown tech, charred brown in stone and fire hell.
    int toneFor(int sector,uint32_t h,const std::array<float,3> *surface=nullptr) const {
        float u=unitOf(h);
        if(surface&&(*surface)[0]>0.12f&&(*surface)[0]>1.5f*(*surface)[1]&&(*surface)[0]>1.4f*(*surface)[2])return u<0.75f?1:2;
        return fleshKind[sector]?(u<0.7f?0:1):(u<0.6f?2:0);
    }
    void add(int kind,float x,float y,float yaw,int sector,FleshModel *m,uint32_t h) {
        Inst in{x,y,yaw,sector,kind,m,unitOf(hash32(h^0x2545f491u))*6.2832f,2.4f+unitOf(hash32(h^0x9e3779b9u))*1.0f,0,hangingKind(kind)};
        in.swell=breathing(kind)?std::min(0.06f,1.1f/std::max(6.0f,m->radius)):0;
        insts.push_back(in);++counts[kind];++perSector[sector];
    }
};

void build() {
    uint64_t start=SDL_GetTicksNS();
    insts.clear();models.clear();meshes.clear();
    for(int key:levelImages)images.erase(key);
    levelImages.clear();
    if(numsectors<=0)return;
    Builder b;
    b.amount=settings.fleshProps?std::clamp(settings.fleshPropsAmount,0.0f,2.0f):0.0f;
    if(b.amount<=0)return;
    bool debug=settings.autoDetailDebug!=0;builtDebug=debug;
    int lump=mapLump();
    b.seed=mapHash(lump)^0x3f1e5a5du;
    std::vector<MapThing> things=mapThings(lump);
    auto sectorAt=[](float x,float y){return int(R_PointInSubsector((fixed_t)(x*FRACUNIT),(fixed_t)(y*FRACUNIT))->sector-sectors);};
    // -fleshpropsgallery: every kind in three variants in rows before the first player start.
    if(M_CheckParm((char*)"-fleshpropsgallery")) {
        for(const MapThing &t:things)if(t.type==1) {
            for(int k=0;k<F_COUNT;++k)for(int v=0;v<3;++v) {
                Rng rng{hash32((uint32_t)(k*16+v)*0x9e3779b9u^0x51u)};
                float x=t.x+(k%5-2)*56.0f,y=t.y+90.0f+((k/5)*3+v)*52.0f; // five columns, six rows
                int sector=sectorAt(x,y);
                float room=units(sectors[sector].ceilingheight-sectors[sector].floorheight);
                int len=std::clamp((int)room-8,30,64);
                int detail=0;
                Grid g=k==F_CORNER?cornerMass(rng,1.5708f+(v-1)*0.35f,rng.between(18,28),rng.between(22,40),detail):
                       k==F_SEAM?seamMass(rng,rng.between(24,40),rng.between(14,30),rng.between(9,14),0):
                       k==F_ENGULF?seamMass(rng,rng.between(30,40),rng.between(16,28),rng.between(10,14),1+v%2):
                       k==F_BONE?seamMass(rng,rng.between(28,40),rng.between(16,26),rng.between(9,13),3):
                       k==F_SAC?sacs(rng,std::min(len,40)):
                       k==F_COCOON?cocoon(rng,std::max(len,46)):
                       k==F_MEMBRANE?membrane(rng,1.5708f,rng.between(26,36),rng.between(20,30)):
                       k==F_PUSTULES?pustuleCluster(rng):visceraPile(rng);
                FleshModel *m=finish(k,g,v,rng.next(),true);
                Inst in{x,y,(k==F_CORNER||k==F_MEMBRANE)?-2.356f:(k==F_SEAM||k==F_ENGULF||k==F_BONE||k==F_PUSTULES)?3.1416f:-1.5708f,sector,k,m,v*2.0f,2.8f,breathing(k)?std::min(0.06f,1.1f/std::max(6.0f,m->radius)):0,hangingKind(k)&&room>=m->height+4};
                insts.push_back(in);
            }
            break;
        }
        buildMs=(SDL_GetTicksNS()-start)/1e6;
        fprintf(stderr,"3D flesh props: gallery, %zu models (%.0f ms)\n",insts.size(),buildMs);
        return;
    }
    // Sectors: never in liquids, hazards, teleporters, doors, lifts or anything that moves.
    b.eligible.assign(numsectors,1);
    std::set<int> activeTags;
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        if(!l.special)continue;
        if(l.tag)activeTags.insert(l.tag);
        if(doorSpecial(l.special)&&l.backsector)b.eligible[l.backsector-sectors]=0;
        if(teleportSpecial(l.special)){if(l.frontsector)b.eligible[l.frontsector-sectors]=0;if(l.backsector)b.eligible[l.backsector-sectors]=0;}
    }
    for(int i=0;i<numsectors;++i) {
        const sector_t &s=sectors[i];
        char flat[9]={};memcpy(flat,lumpinfo[firstflat+flattranslation[s.floorpic]].name,8);
        bool liquid=((size_t)i<sectorMist.size()&&sectorMist[i].liquid)||prefixed(flat,{"NUKAGE","FWATER","LAVA","BLOOD","SLIME"});
        if(liquid||s.floorpic==skyflatnum||damagingSector(s.special)||s.specialdata||(s.tag&&activeTags.count(s.tag))||
           s.special==10||s.special==14||units(s.ceilingheight-s.floorheight)<56||prefixed(flat,{"GATE"}))b.eligible[i]=0;
    }
    // The gradient: density by corruption, flesh hell far more than stone and fire.
    b.weight.assign(numsectors,0);b.corr.assign(numsectors,0);b.fleshKind.assign(numsectors,0);b.perSector.assign(numsectors,0);b.sectorCap.assign(numsectors,0);
    std::vector<std::set<int>> next(numsectors);
    std::vector<std::array<float,4>> box(numsectors,{1e9f,1e9f,-1e9f,-1e9f});
    for(int i=0;i<numlines;++i) {
        const line_t &l=lines[i];
        if(l.frontsector&&l.backsector&&l.frontsector!=l.backsector){next[l.frontsector-sectors].insert(int(l.backsector-sectors));next[l.backsector-sectors].insert(int(l.frontsector-sectors));}
        for(const sector_t *s:{l.frontsector,l.backsector})if(s) {
            auto &bb=box[s-sectors];
            for(const vertex_t *v:{l.v1,l.v2}){bb[0]=std::min(bb[0],units(v->x));bb[1]=std::min(bb[1],units(v->y));bb[2]=std::max(bb[2],units(v->x));bb[3]=std::max(bb[3],units(v->y));}
        }
    }
    float maxC=0,sumW=0;
    for(int i=0;i<numsectors;++i) {
        float c=sectorCorruption(i);int fk=sectorHellKind(i);
        b.corr[i]=c;b.fleshKind[i]=fk;maxC=std::max(maxC,c);
        b.weight[i]=smooth01(0.4f,0.9f,c)*(fk?1.0f:0.55f);
        float area=std::max(0.0f,(box[i][2]-box[i][0])*(box[i][3]-box[i][1]));
        b.sectorCap[i]=std::min(10,(int)std::lround((1.5f+area/30000)*(0.5f+b.weight[i])*b.amount));
        if(b.weight[i]<=0)b.eligible[i]=0;
        sumW+=b.weight[i];
    }
    b.bigCap=(int)std::lround(40*b.amount);b.sacCap=(int)std::lround(24*b.amount);b.cocoonCap=std::max(1,(int)std::lround(4*b.amount));
    b.membraneCap=(int)std::lround(24*b.amount);b.smallCap=(int)std::lround(70*b.amount);b.totalCap=(int)std::lround(160*b.amount);
    // Keep-clear zones from the map's things.
    std::unordered_map<int,int> byEd;
    for(int i=0;i<NUMMOBJTYPES;++i)if(mobjinfo[i].doomednum>0)byEd[mobjinfo[i].doomednum]=i;
    for(const MapThing &t:things) {
        float x=(float)t.x,y=(float)t.y;
        if(corpseType(t.type)||goreType(t.type))b.gore.push_back({x,y});
        if(keyType(t.type)){b.keeps.push_back({x,y,128,true});continue;}
        if((t.type>=1&&t.type<=4)||t.type==11||t.type==14){b.keeps.push_back({x,y,64,true});continue;}
        auto found=byEd.find(t.type);if(found==byEd.end())continue;
        const mobjinfo_t &info=mobjinfo[found->second];
        float radius=units(info.radius);
        if(info.flags&MF_SPECIAL)b.keeps.push_back({x,y,64,true});
        else if(info.flags&MF_COUNTKILL)b.keeps.push_back({x,y,radius,false}); // monsters walk off: just not inside one at the start
        else if(info.flags&MF_SOLID)b.keeps.push_back({x,y,radius+8,radius>=20});
        else b.keeps.push_back({x,y,14,false});
    }
    std::vector<std::vector<int>> atVertex(numvertexes);
    for(int i=0;i<numlines;++i){atVertex[lines[i].v1-vertexes].push_back(i);atVertex[lines[i].v2-vertexes].push_back(i);}
    auto lineLength=[](const line_t &l){return std::hypot(units(l.dx),units(l.dy));};
    auto oneSidedWall=[](const line_t &l){return !l.backsector&&l.sidenum[1]<0&&!l.special&&!noPropWall(sides[l.sidenum[0]].midtexture);};
    auto bonusFor=[&](int sector,float x,float y,std::initializer_list<int> walls) {
        float bonus=1;int hellish=0;
        for(int w:walls)hellish=std::max(hellish,wallHell(sides[lines[w].sidenum[0]].midtexture));
        bonus*=hellish==2?1.6f:hellish==1?1.35f:1.0f;
        if(next[sector].size()<=1)bonus*=1.5f;          // the end of a dead-end room
        if(b.goreNear(x,y,192))bonus*=1.3f;
        return bonus;
    };
    // 1. Concave corners of one-sided walls: masses at the foot, membranes at the top.
    struct Corner { int v,a,b;float theta; };
    std::vector<Corner> corners;
    for(int v=0;v<numvertexes;++v) {
        // Exactly one wall of a sector ending here and one starting, and no
        // other line of that sector (an opening) at this vertex.
        int A=-1,B=-1;
        for(int i:atVertex[v]){const line_t &l=lines[i];if(!l.backsector){if(l.v2-vertexes==v)A=A<0?i:-2;else if(l.v1-vertexes==v)B=B<0?i:-2;}}
        if(A<0||B<0||!oneSidedWall(lines[A])||!oneSidedWall(lines[B])||lines[A].frontsector!=lines[B].frontsector)continue;
        bool opening=false;
        for(int i:atVertex[v])if(i!=A&&i!=B&&(lines[i].frontsector==lines[A].frontsector||lines[i].backsector==lines[A].frontsector))opening=true;
        if(opening)continue;
        const line_t &la=lines[A],&lb=lines[B];
        float ax=units(la.v1->x-vertexes[v].x),ay=units(la.v1->y-vertexes[v].y),bx=units(lb.v2->x-vertexes[v].x),by=units(lb.v2->y-vertexes[v].y);
        float theta=std::atan2(ax*by-ay*bx,ax*bx+ay*by);if(theta<0)theta+=2*doomPi;
        if(theta<0.95f||theta>2.7f)continue;
        corners.push_back({v,A,B,theta});
    }
    std::sort(corners.begin(),corners.end(),[&](const Corner &p,const Corner &q){return hash32(b.seed^(uint32_t)p.v*0x9e3779b9u)<hash32(b.seed^(uint32_t)q.v*0x9e3779b9u);});
    for(const Corner &c:corners) {
        const line_t &la=lines[c.a],&lb=lines[c.b];
        int sector=int(la.frontsector-sectors);
        if(!b.eligible[sector])continue;
        float vx=units(vertexes[c.v].x),vy=units(vertexes[c.v].y);
        float yaw=std::atan2(units(la.v1->y)-vy,units(la.v1->x)-vx);
        float hx=std::cos(yaw+c.theta*0.5f),hy=std::sin(yaw+c.theta*0.5f);
        float room=units(sectors[sector].ceilingheight-sectors[sector].floorheight),shortest=std::min(lineLength(la),lineLength(lb));
        float w=b.weight[sector],bonus=bonusFor(sector,vx,vy,{c.a,c.b});
        uint32_t h=hash32(b.seed^(uint32_t)c.v*0x85ebca6bu^0xc0a1u);
        if(unitOf(h)<std::min(0.95f,0.9f*w*bonus*b.amount)) {
            float R=std::min(shortest-8,16+unitOf(h>>8)*(8+16*w)),H=std::min(room-24,18+unitOf(h>>16)*(12+26*w));
            if(R>=13&&H>=12) {
                float foot=R*0.45f,r=R*0.78f;
                float fx=vx+hx*foot,fy=vy+hy*foot;
                if(b.clear(F_CORNER,sector,fx,fy,r,{c.a,c.b},true,vx+hx*2,vy+hy*2,vx+hx*(R*0.8f+56),vy+hy*(R*0.8f+56))) {
                    Rng rng{hash32(h^0x6b43a9b5u)};int detail=0;
                    Grid g=cornerMass(rng,c.theta,R,H,detail);
                    const auto &tint=averageColor(wallImage(texturetranslation[sides[la.sidenum[0]].midtexture]));
                    b.add(F_CORNER,vx,vy,yaw,sector,finish(F_CORNER,g,b.toneFor(sector,h>>3,&tint),rng.next(),debug),h);
                }
            }
        }
        // Membranes over the corner, above head height.
        uint32_t hm=hash32(h^0x4d2u);
        if(sectors[sector].ceilingpic!=skyflatnum&&room>=96&&unitOf(hm)<std::min(0.9f,0.5f*w*bonus*b.amount)) {
            float L=std::min(shortest-6,20+unitOf(hm>>8)*24),H=std::min(room-72,18+unitOf(hm>>16)*30);
            if(L>=16&&H>=10&&b.clear(F_MEMBRANE,sector,vx+hx*L*0.35f,vy+hy*L*0.35f,L*0.6f,{c.a,c.b})) {
                Rng rng{hash32(hm^0x1u)};
                Grid g=membrane(rng,c.theta,L,H);
                const auto &tint=averageColor(wallImage(texturetranslation[sides[la.sidenum[0]].midtexture]));
                b.add(F_MEMBRANE,vx,vy,yaw,sector,finish(F_MEMBRANE,g,b.toneFor(sector,hm>>3,&tint),rng.next(),debug),hm);
            }
        }
    }
    // 2. Wall seams: masses (engulfing pipes and boxes on tech walls, bones in
    // stone hell), pustule clusters by flesh walls.
    struct Slot { int line,k; };
    std::vector<Slot> slots;
    for(int i=0;i<numlines;++i) {
        if(!oneSidedWall(lines[i]))continue;
        float length=lineLength(lines[i]);
        if(length<40)continue;
        for(int k=0;k<std::max(1,(int)(length/72));++k)slots.push_back({i,k});
    }
    auto slotHash=[&](const Slot &s){return hash32(b.seed^(uint32_t)s.line*0x9e3779b9u^(uint32_t)s.k*0x85ebca6bu^0x5ea4u);};
    std::sort(slots.begin(),slots.end(),[&](const Slot &p,const Slot &q){return slotHash(p)<slotHash(q);});
    for(const Slot &s:slots) {
        const line_t &l=lines[s.line];
        int sector=int(l.frontsector-sectors);
        if(!b.eligible[sector])continue;
        float length=lineLength(l),ax=units(l.v1->x),ay=units(l.v1->y),dx=units(l.dx)/length,dy=units(l.dy)/length;
        float nx=dy,ny=-dx; // the room: right of v1 -> v2
        float yaw=std::atan2(-dy,-dx); // local +x along v2 -> v1, so the room is local +y
        int slotsHere=std::max(1,(int)(length/72));
        uint32_t h=slotHash(s);
        float w=b.weight[sector],room=units(sectors[sector].ceilingheight-sectors[sector].floorheight);
        int texture=sides[l.sidenum[0]].midtexture,hell=wallHell(texture);bool tech=techWall(texture);
        float t=(s.k+0.5f)*length/slotsHere+(unitOf(h>>4)-0.5f)*16;
        float bonus=bonusFor(sector,ax+dx*t,ay+dy*t,{s.line});
        float u=unitOf(h);
        float pMass=std::min(0.6f,0.3f*w*bonus*b.amount),pPus=std::min(0.4f,0.09f*w*b.amount*(hell==2?2.0f:1.0f));
        if(u<pMass) {
            float pick=unitOf(h>>9);
            int kind=tech&&pick<0.6f?F_ENGULF:(!b.fleshKind[sector]&&pick<0.5f)||(b.fleshKind[sector]&&pick<0.15f)?F_BONE:F_SEAM;
            float L=std::min(length-20,26+unitOf(h>>13)*(14+20*w)),H=std::min(room-24,16+unitOf(h>>19)*(10+22*w)),D=std::min(16.0f,9+unitOf(h>>23)*7);
            if(kind==F_ENGULF)L=std::max(L,28.0f);
            if(L<20||H<12||L>length-20)continue;
            t=std::clamp(t,L*0.5f+10,length-L*0.5f-10);
            float px=ax+dx*t,py=ay+dy*t;
            float r=std::hypot(L*0.5f,D*0.5f)+1;
            if(!b.clear(kind,sector,px+nx*D*0.5f,py+ny*D*0.5f,r,{s.line},true,px+nx*1,py+ny*1,px+nx*(D+56),py+ny*(D+56)))continue;
            Rng rng{hash32(h^0x2c1b3c6du)};
            int engulf=kind==F_ENGULF?(unitOf(h>>27)<0.6f?1:2):kind==F_BONE?3:0;
            Grid g=seamMass(rng,L,H,D,engulf);
            const auto &tint=averageColor(wallImage(texturetranslation[texture]));
            b.add(kind,px,py,yaw,sector,finish(kind,g,b.toneFor(sector,h>>3,&tint),rng.next(),debug),h);
        } else if(u<pMass+pPus) {
            t=std::clamp(t,22.0f,length-22);
            float px=ax+dx*t,py=ay+dy*t;
            if(length<44||!b.clear(F_PUSTULES,sector,px+nx*5,py+ny*5,13,{s.line}))continue;
            Rng rng{hash32(h^0x7f4a7c15u)};
            Grid g=pustuleCluster(rng);
            const auto &tint=averageColor(wallImage(texturetranslation[texture]));
            b.add(F_PUSTULES,px,py,yaw,sector,finish(F_PUSTULES,g,b.toneFor(sector,h>>3,&tint),rng.next(),debug),h);
        }
    }
    // 3. Ceiling sacs and cocoons, hanging clear of the walls, their bottoms above head height.
    for(int i=0;i<numsectors;++i) {
        if(!b.eligible[i]||sectors[i].ceilingpic==skyflatnum)continue;
        char ceil[9]={};memcpy(ceil,lumpinfo[firstflat+flattranslation[sectors[i].ceilingpic]].name,8);
        if(strstr(ceil,"LITE")||strstr(ceil,"TLITE")||!strncmp(ceil,"CEIL1_2",7)||!strncmp(ceil,"CEIL1_3",7))continue; // keep light fixtures clear
        float room=units(sectors[i].ceilingheight-sectors[i].floorheight);
        if(room<88)continue;
        const auto &bb=box[i];
        for(float gx=bb[0]+24;gx<bb[2]-16;gx+=64)for(float gy=bb[1]+24;gy<bb[3]-16;gy+=64) {
            uint32_t h=hash32(b.seed^(uint32_t)(int)gx*73856093u^(uint32_t)(int)gy*19349663u^0x5ac5u);
            if(unitOf(h)>=std::min(0.6f,0.22f*b.weight[i]*b.amount*(next[i].size()<=1?1.5f:1.0f)))continue;
            float x=gx+(unitOf(h>>8)-0.5f)*40,y=gy+(unitOf(h>>16)-0.5f)*40;
            if(sectorAt(x,y)!=i)continue;
            bool asCocoon=b.corr[i]>0.6f&&room>=110&&unitOf(h>>24)<0.3f;
            int kind=asCocoon?F_COCOON:F_SAC;
            int length=asCocoon?std::min((int)room-64,54):std::min((int)room-64,26+(int)(unitOf(h>>5)*20));
            if(length<(asCocoon?44:20)){if(!asCocoon)continue;kind=F_SAC;length=std::min((int)room-64,34);if(length<20)continue;}
            if(!b.clear(kind,i,x,y,kind==F_COCOON?13.0f:16.0f,{}))continue;
            Rng rng{hash32(h^0x3b9ac9ffu)};
            Grid g=kind==F_COCOON?cocoon(rng,length):sacs(rng,length);
            const auto &tint=averageColor(lumpImage(firstflat+flattranslation[sectors[i].ceilingpic],true));
            b.add(kind,x,y,unitOf(hash32(h^0x27d4eb2fu))*6.2832f,i,finish(kind,g,b.toneFor(i,h>>3,&tint),rng.next(),debug),h);
        }
    }
    // 4. Viscera piles by gore and corpses.
    for(const MapThing &t:things) {
        if((t.flags&16)||!(corpseType(t.type)||goreType(t.type)))continue;
        int sector=sectorAt((float)t.x,(float)t.y);
        if(sector<0||sector>=numsectors||!b.eligible[sector])continue;
        uint32_t h=hash32(b.seed^(uint32_t)(t.x*73856093)^(uint32_t)(t.y*19349663)^0x915cu);
        if(unitOf(h)>=std::min(0.9f,(0.3f+0.7f*b.weight[sector])*b.amount))continue;
        for(int attempt=0;attempt<5;++attempt) {
            uint32_t ha=hash32(h+(uint32_t)attempt*0x632be5abu);
            float a=unitOf(ha)*6.2832f,dist=30+unitOf(ha>>7)*24,x=t.x+std::cos(a)*dist,y=t.y+std::sin(a)*dist;
            int s=sectorAt(x,y);
            if(!b.clear(F_VISCERA,s,x,y,13,{}))continue;
            Rng rng{hash32(ha^0x1d872b41u)};
            Grid g=visceraPile(rng);
            const auto &tint=averageColor(lumpImage(firstflat+flattranslation[sectors[s].floorpic],true));
            b.add(F_VISCERA,x,y,unitOf(hash32(ha^0x27d4eb2fu))*6.2832f,s,finish(F_VISCERA,g,b.toneFor(s,ha>>3,&tint),rng.next(),debug),ha);
            break;
        }
    }
    buildMs=(SDL_GetTicksNS()-start)/1e6;
    std::string summary;
    for(int k=0;k<F_COUNT;++k)if(b.counts[k]){summary+=' ';summary+=kindNames[k];summary+='=';summary+=std::to_string(b.counts[k]);}
    int active=0;for(int i=0;i<numsectors;++i)if(b.weight[i]>0)++active;
    if(M_CheckParm((char*)"-fleshpropslog")) {
        int bins[5]={},flesh=0;for(int i=0;i<numsectors;++i){++bins[std::min(4,(int)(b.corr[i]*5))];flesh+=b.fleshKind[i];}
        fprintf(stderr,"  flesh props corruption histogram (fifths): %d %d %d %d %d, flesh kind %d of %d; %d eligible, %zu corners, %zu wall slots\n",bins[0],bins[1],bins[2],bins[3],bins[4],flesh,numsectors,
            (int)std::count(b.eligible.begin(),b.eligible.end(),1),corners.size(),slots.size());
        fprintf(stderr,"  flesh props rejected: cap/sector %d special %d wall %d narrow %d keep-clear %d spacing %d\n",b.fails[0],b.fails[1],b.fails[2],b.fails[3],b.fails[4],b.fails[5]);
        for(const Inst &p:insts) {
            // A view for -renderview: out into the room from the model, aimed back at it.
            float cs=std::cos(p.yaw),sn=std::sin(p.yaw),cx=p.x+cs*p.model->cx-sn*p.model->cy,cy=p.y+sn*p.model->cx+cs*p.model->cy;
            float best=-1,vx=cx,vy=cy;
            for(int k=0;k<16;++k) {
                float a=std::atan2(cy-p.y,cx-p.x)+(float)((k+1)/2)*doomPi/8*((k&1)?1:-1),dist=40+p.model->radius*2;
                float qx=cx+std::cos(a)*dist,qy=cy+std::sin(a)*dist;bool blocked=sectorAt(qx,qy)<0;
                for(int i=0;i<numlines&&!blocked;++i){const line_t &l=lines[i];if((!l.backsector||(l.flags&ML_BLOCKING)||l.frontsector->floorheight!=l.backsector->floorheight)&&segmentsCross(cx,cy,qx,qy,units(l.v1->x),units(l.v1->y),units(l.v2->x),units(l.v2->y)))blocked=true;}
                if(!blocked){best=a;vx=qx;vy=qy;break;}
            }
            fprintf(stderr,"  flesh %s at %.0f %.0f yaw %.0f sector %d corruption %.2f r %.0f view %.0f %.0f %.0f %d\n",kindNames[p.kind],p.x,p.y,p.yaw*180/doomPi,p.sector,b.corr[p.sector],p.model->radius,
                vx,vy,std::fmod(best*180/doomPi+180+720,360.0f),p.hang?18:-12);
        }
    }
    fprintf(stderr,"3D flesh props: corruption max %.2f, %d of %d sectors corrupted enough, %zu objects:%s (%.0f ms)\n",maxC,active,numsectors,insts.size(),summary.empty()?" none":summary.c_str(),buildMs);
    (void)sumW;
}
} // namespace

bool fleshPropKey(int key) {return key<=keyBase&&key>keyBase-keySpan&&meshes.count(key);}
std::vector<Vertex> fleshPropMesh(int key) {
    std::vector<Vertex> result;
    auto found=meshes.find(key);if(found==meshes.end())return result;
    const auto &m=*found->second;
    for(const auto &f:m.faces) {
        int u=(f.axis+1)%3,v=(f.axis+2)%3;Vertex q[4];
        for(int n=0;n<4;++n) {
            auto p=f.p;p[u]+=(n==1||n==2)?f.w:0;p[v]+=n>=2?f.h:0;
            q[n]={float(p[0]),float(p[1]),float(p[2]),float(f.tx+((n==1||n==2)?f.w:0)),float(f.ty+(n>=2?f.h:0)),0,0x80000000u};
            q[n].red=f.axis==0?float(f.sign):0;q[n].green=f.axis==1?float(f.sign):0;q[n].blue=f.axis==2?float(f.sign):0;
            // MODE_GROUNDED (floor kinds only): contact darkening by height above the floor.
            q[n].sunU=0.75f;q[n].sunV=(m.pivot[2]-float(p[2]))*1.6f;
        }
        if(f.sign>0)quad(result,q[0],q[1],q[2],q[3]);else quad(result,q[3],q[2],q[1],q[0]);
    }
    return result;
}
// -fleshpropsprofile: this pass's CPU time, what it drew, and the whole
// frame's period (compare with flesh_props 0) every 200 frames.
static struct FleshProfile { double cpu=0,period=0;uint64_t last=0;int frames=0,drawn=0,quads=0; } fleshProfile;
static void fleshProfileFrame(uint64_t start,int drawn,int quads) {
    FleshProfile &f=fleshProfile;
    uint64_t now=SDL_GetTicksNS();
    f.cpu+=(now-start)/1e6;if(f.last)f.period+=(start-f.last)/1e6;f.last=start;
    f.drawn+=drawn;f.quads+=quads;
    if(++f.frames==200){fprintf(stderr,"3D flesh props profile: %.3f ms/frame CPU, %.1f drawn (%.0f quads) of %zu, frame %.2f ms\n",f.cpu/200,f.drawn/200.0,f.quads/200.0,insts.size(),f.period/199);f=FleshProfile{0,0,f.last,0,0,0};}
}
void fleshPropsDraw(const Uniforms &camera) {
    uint64_t start=SDL_GetTicksNS();
    static bool profiling=M_CheckParm((char*)"-fleshpropsprofile")!=0;
    if(!settings.fleshProps||gamestate!=GS_LEVEL||levelSerial!=r_levelserial||numsectors<=0){if(profiling&&gamestate==GS_LEVEL)fleshProfileFrame(start,0,0);return;}
    bool debug=settings.autoDetailDebug!=0;
    if(builtLevel!=r_levelserial||builtKey!=settingsKey()||(debug&&!builtDebug)) {
        builtLevel=r_levelserial;builtKey=settingsKey();
        try {build();}catch(const std::exception &e){insts.clear();fprintf(stderr,"3D flesh props: %s\n",e.what());}
    }
    if(insts.empty()){if(profiling)fleshProfileFrame(start,0,0);return;}
    float tanH=1/camera.projection[0],tanV=1/camera.projection[1];
    const float far=1536;
    float now=gameSeconds();
    bool pulse=settings.fleshPulseProps!=0;
    int drawn=0,quads=0;
    for(const Inst &p:insts) {
        const FleshModel &fm=*p.model;
        float cs=std::cos(p.yaw),sn=std::sin(p.yaw);
        // The model's bounding centre in the world.
        float wx=p.x+cs*fm.cx-sn*fm.cy,wy=p.y+sn*fm.cx+cs*fm.cy;
        float dx=wx-camera.eye[0],dy=wy-camera.eye[1];
        if(dx*dx+dy*dy>far*far)continue;
        const sector_t *sector=&sectors[p.sector];
        float floor=detailFloorZ(sector,p.x,p.y),ceil=ceilZ(sector);
        if(ceil-floor<fm.height+2&&!p.hang&&!M_CheckParm((char*)"-fleshpropsgallery"))continue;
        float z=p.hang?ceil-fm.height:floor+(bigKind(p.kind)?0:groundReliefAt(p.x,p.y,p.sector));
        float dz=z+fm.cz-camera.eye[2],r=fm.radius+2;
        float ahead=dx*camera.forward[0]+dy*camera.forward[1]+dz*camera.forward[2];
        if(ahead<-r)continue;
        if(std::abs(dx*camera.right[0]+dy*camera.right[1]+dz*camera.right[2])>ahead*tanH+r*1.5f)continue;
        if(std::abs(dx*camera.up[0]+dy*camera.up[1]+dz*camera.up[2])>ahead*tanV+r*1.5f)continue;
        int key=debug&&fm.debug?fm.debugKey:fm.key;
        const doomvoxel::Model &m=debug&&fm.debug?*fm.debug:fm.model;
        ensureImage(key,m);
        // Light as a voxel thing gets it (as detail_props.cpp).
        float light=lighting(sector);
        light=sunLightAt(wx,wy,sector,flowLightAt(wx,wy,sector,seamLightAt(wx,wy,sector,light)));
        StaticSample statics;
        float mid=z+fm.cz;
        std::array<float,3> baked=bakedLightAt(wx,wy,mid,sector,&statics),beam{};
        for(unsigned n=0;n<flashes.count;++n) {
            if(fogOnly[n])continue;
            const Flash &f=flashes.lights[n];
            float contribution=flashAt(wx,wy,mid,f);
            if(contribution<=0)continue;
            if(settings.classicFlashlight&&f.direction[3]>0) {
                float stepped=std::floor(std::min(contribution,1.0f)*8+0.5f)/8;
                for(int c=0;c<3;++c)beam[c]+=stepped*f.color[c];
            } else {
                float dynamic=contribution*(1-(bakedLightsActive?f.baked:0));
                for(int c=0;c<3;++c)baked[c]+=dynamic*f.color[c];
            }
        }
        for(int c=0;c<3;++c)baked[c]+=beam[c]*std::max(0.0f,1.2f-light-baked[c]);
        unsigned packedStatics=0;
        float towards=std::sqrt(statics.towards[0]*statics.towards[0]+statics.towards[1]*statics.towards[1]+statics.towards[2]*statics.towards[2]);
        if(bakeOnlyActive&&statics.amount>0&&towards>1e-6f) {
            for(int c=0;c<3;++c)packedStatics|=(unsigned)std::lround((statics.towards[c]/towards*0.5f+0.5f)*255)<<(8*c);
            packedStatics|=(unsigned)std::lround(std::clamp(towards/statics.amount,0.0f,1.0f)*255)<<24;
        }
        unsigned tint=packedLampTint(statics,light);
        // Breathing: a slow swell in stepped fifths, anchored at the wall
        // (or the stalk), and the flesh flushing darker and lighter with it.
        float scale=1;
        if(pulse&&p.swell>0) {
            float q=std::round(std::sin(now*6.2832f/p.period+p.phase)*2)/2;
            scale=1+p.swell*q;light*=1+0.06f*q;
        }
        unsigned mode=MODE_SPRITE|MODE_VOXEL;
        if(debug){light=1;baked={0,0,0};tint=0xFFFFFFFFu;}
        else {mode|=MODE_RELIT;if(settings.detail&&!p.hang)mode|=MODE_GROUNDED;}
        float ex=camera.eye[0]-p.x,ey=camera.eye[1]-p.y;
        VoxelInstance v={key,key,{p.x,p.y,z,0},{m.pivot[0],m.pivot[1],m.pivot[2],light},{cs*scale,sn*scale,0,0},
            {baked[0],baked[1],baked[2],0},{(cs*ex+sn*ey)/scale+m.pivot[0],(sn*ex-cs*ey)/scale+m.pivot[1],m.pivot[2]-(camera.eye[2]-z),0},{mode,packedStatics,tint,0}};
        voxelDraws.push_back(v);++drawn;quads+=(int)m.faces.size();
    }
    if(profiling)fleshProfileFrame(start,drawn,quads);
}
void fleshPropsShutdown() {
    insts.clear();models.clear();meshes.clear();
    for(int key:levelImages)images.erase(key);
    levelImages.clear();builtLevel=~0u;builtKey=-1;
}
} // namespace doom3d
